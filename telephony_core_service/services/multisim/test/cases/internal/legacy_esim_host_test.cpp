/*
 * Copyright (c) 2026 multisim contributors.
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include <chrono>
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <type_traits>

#include "gmock/gmock.h"
#include "gtest/gtest.h"

// Include the angle form first so the production guard cannot hide a split header search path.
#include <esim_service.h>
#include "core_service_sim.h"
#include "esim_manager.h"
#include "mock_tel_ril_manager.h"
#include "parameter_mock.h"
#include "security_boundary.h"
#include "sim_constant.h"
#include "tel_ril_sim_parcel.h"
#include "telephony_errors.h"
#include "../shared/euicc_channel_compatibility_scenario.h"
#include "../shared/euicc_apdu_compatibility_scenario.h"
#include "../shared/euicc_profile_compatibility_scenario.h"

namespace {
using namespace OHOS::Telephony;
using OHOS::AppExecFwk::InnerEvent;
using testing::_;
using testing::StrEq;
using testing::StrictMock;

static_assert(std::is_same_v<decltype(EsimProfile::portIndex), int32_t>,
    "Legacy Host must see the adapted portIndex before esim_file.h includes the quoted header");

/**
 * @brief Exercises the real file through the enabled manager with a rejected RIL channel.
 * @note The synchronous reply completes the open request before the manager and scoped services are destroyed.
 */
TEST(LegacyEsimHost, SwitchToProfileReportsChannelOpenFailure)
{
    StrictMock<SimHost::MockParameterService> parameters;
    SimHost::ScopedParameterService parameterScope(parameters);
    StrictMock<PrimarySlotHost::ExternalIdentity> identity;
    PrimarySlotHost::IdentityScope identityScope(identity);
    auto ril = std::make_shared<StrictMock<MockTelRilManager>>();
    EXPECT_CALL(parameters, Read(StrEq("sim.host.esim.supported.0"), _, _, _))
        .WillOnce([](const char *, const char *, char *value, unsigned int length) {
            return SimHost::CopyParameterValue("true", value, length);
        });
    EsimManager manager(ril);
    ASSERT_TRUE(manager.OnInit(1));

    bool verified = true;
    ASSERT_EQ(manager.GetEsimCaVerifyResult(0, verified), TELEPHONY_ERR_SUCCESS);
    EXPECT_FALSE(verified);
    EXPECT_CALL(parameters, Read(StrEq("const.ril.sim.esim_support_mep"), _, _, _))
        .WillOnce([](const char *, const char *fallback, char *value, unsigned int length) {
            return SimHost::CopyParameterValue(fallback, value, length);
        });
    EXPECT_CALL(*ril, SimOpenLogicalChannel(0, ISDR_AID, -1, _))
        .WillOnce([](int32_t, const std::string &, int32_t, const InnerEvent::Pointer &request) {
            // Dispatch a rejected channel to the requesting EsimFile without starting a worker or waiting for timeout.
            EXPECT_EQ(request->GetInnerEventId(), MSG_ESIM_OPEN_CHANNEL_DONE);
            auto owner = request->GetOwner();
            if (!owner) {
                ADD_FAILURE() << "Missing logical channel request owner";
                return TELEPHONY_ERR_RIL_CMD_FAIL;
            }
            auto response = std::make_shared<OpenLogicalChannelResponse>();
            response->channelId = 0;
            owner->ProcessEvent(InnerEvent::Get(request->GetInnerEventId(), response));
            return TELEPHONY_ERR_SUCCESS;
        });
    EXPECT_CALL(identity, WriteParameter(USER_PREFER_PRIMARY_SLOT, "true")).WillOnce(testing::Return(0));

    constexpr int32_t portIndex = 3;
    constexpr bool forceDisableProfile = false;
    int32_t result = 0;
    ASSERT_EQ(manager.SwitchToProfile(0, portIndex, u"1234", forceDisableProfile, result), TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(result, static_cast<int32_t>(ResultInnerCode::RESULT_EUICC_CARD_CHANNEL_OPEN_FAILED));
    int32_t observedPort = -1;
    ASSERT_EQ(manager.GetEsimPortIndex(0, observedPort), TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(observedPort, portIndex);
}

/** @brief Delivers the actual logical-channel payload to the original file, including after timeout.
 * @param[in] owner Strong reference held through dispatch and spare-close submission.
 * @param[in] channelId Raw modem value, including rejected identifiers.
 */
void ReplyToOpen(const std::shared_ptr<OHOS::AppExecFwk::EventHandler> &owner, int32_t channelId)
{
    ASSERT_NE(owner, nullptr);
    auto response = std::make_shared<OpenLogicalChannelResponse>();
    response->channelId = channelId;
    owner->ProcessEvent(InnerEvent::Get(MSG_ESIM_OPEN_CHANNEL_DONE, response));
}

/** @brief Keeps one scoped parameter service, manager and pair of independent files for the trace.
 * Inline mock actions borrow the fixture only during manager calls. Each asynchronous APDU is joined in Run.
 */
class EuiccChannelTestFixture : public testing::Test {
protected:
    /** @brief Enables one real pair of ordinary and notification files with the non-MEP route. */
    void SetUp() override;
    /** @brief Captures the selected channel from each transmitted APDU and replies on a separate thread. */
    void ExpectTransmissions();
    /** @brief Controls open replies and records which file submits the deferred spare close. */
    void ExpectOpenRequests();
    /** @brief Exercises the current row and waits for its APDU response before reusing the file.
     * @param[in] step Original client operation and modem outcome.
     * @return Actual result code, open count and channel observations.
     */
    std::string Run(const SimGuard::ChannelOpenCase &step);

    StrictMock<SimHost::MockParameterService> simParameters_;
    SimHost::ScopedParameterService simParameterScope_ {simParameters_};
    std::shared_ptr<StrictMock<MockTelRilManager>> simRil_ = std::make_shared<StrictMock<MockTelRilManager>>();
    EsimManager simManager_ {simRil_};
    int simOpenCount_ = 0;
    int simApduChannel_ = 0;
    int simSpareChannel_ = 0;
    int32_t simReplyId_ = 0;
    bool simDelayOpen_ = false;
    std::shared_ptr<OHOS::AppExecFwk::EventHandler> simHeldFile_;
    std::shared_ptr<OHOS::AppExecFwk::EventHandler> simOrdinaryFile_;
    std::future<void> simApduReply_;
};

void EuiccChannelTestFixture::SetUp()
{
    EXPECT_CALL(simParameters_, Read(StrEq("sim.host.esim.supported.0"), _, _, _))
        .WillOnce([](const char *, const char *, char *value, unsigned int length) {
            return SimHost::CopyParameterValue("true", value, length);
        });
    ASSERT_TRUE(simManager_.OnInit(1));

    EXPECT_CALL(simParameters_, Read(StrEq("const.ril.sim.esim_support_mep"), _, _, _))
        .Times(5).WillRepeatedly([](const char *, const char *fallback, char *value, unsigned int length) {
            return SimHost::CopyParameterValue(fallback, value, length);
        });
}

void EuiccChannelTestFixture::ExpectTransmissions()
{
    // The file waits with its APDU mutex held until wait_for releases it. Reply on another thread and
    // join before advancing the scenario. Only the original owner and event ID cross that boundary.
    EXPECT_CALL(*simRil_, SimTransmitApduLogicalChannel(0, _, _)).Times(3)
        .WillRepeatedly([this](int32_t, const ApduSimIORequestInfo &info,
            const InnerEvent::Pointer &request) {
            simApduChannel_ = info.channelId;
            EXPECT_EQ(request->GetInnerEventId(), MSG_ESIM_SEND_APUD_DATA);
            auto sendReply = [owner = request->GetOwner(), id = request->GetInnerEventId()] {
                ASSERT_NE(owner, nullptr);
                std::shared_ptr<IccControllerHolder> holder;
                auto reply = std::make_unique<IccFromRilMsg>(holder);
                reply->fileData.sw1 = 0x90;
                reply->fileData.sw2 = 0;
                owner->ProcessEvent(InnerEvent::Get(id, reply));
            };
            simApduReply_ = std::async(std::launch::async, sendReply);
            return TELEPHONY_ERR_SUCCESS;
        });
}

void EuiccChannelTestFixture::ExpectOpenRequests()
{
    EXPECT_CALL(*simRil_, SimCloseLogicalChannel(0, 13, _))
        .WillOnce([this](int32_t, int32_t channel, const InnerEvent::Pointer &request) {
            EXPECT_EQ(request->GetOwner(), simHeldFile_);
            EXPECT_EQ(request->GetInnerEventId(), MSG_ESIM_CLOSE_SPARE_CHANNEL_DONE);
            simSpareChannel_ = channel;
            return TELEPHONY_ERR_SUCCESS;
        });
    // The Host uses pthread_mutex_trylock. Inline responses encounter the waiting caller's occupied mutex.
    EXPECT_CALL(*simRil_, SimOpenLogicalChannel(0, _, -1, _)).Times(4)
        .WillRepeatedly([this](int32_t, const std::string &aid,
            int32_t, const InnerEvent::Pointer &request) {
            EXPECT_EQ(request->GetInnerEventId(), MSG_ESIM_OPEN_CHANNEL_DONE);
            EXPECT_EQ(aid, simOpenCount_ == 0 ? ISDR_AID : "A000");
            ++simOpenCount_;
            simOrdinaryFile_ = request->GetOwner();
            if (simDelayOpen_) {
                simHeldFile_ = simOrdinaryFile_;
            } else {
                ReplyToOpen(simOrdinaryFile_, simReplyId_);
            }
            return TELEPHONY_ERR_SUCCESS;
        });
}

std::string EuiccChannelTestFixture::Run(const SimGuard::ChannelOpenCase &step)
{
    using Clock = std::chrono::steady_clock;
    using SimGuard::ChannelOperation;
    EsimApduData data;
    data.data_ = u"0102";
    simDelayOpen_ = step.simOperation_ == ChannelOperation::LATE;
    simReplyId_ = step.simReplyId_;
    simApduChannel_ = 0;
    simSpareChannel_ = 0;
    int32_t result = -1;
    const auto start = Clock::now();
    if (step.simOperation_ == ChannelOperation::EXCLUSIVE) {
        GetEuiccProfileInfoListInnerResult profiles;
        EXPECT_EQ(simManager_.GetEuiccProfileInfoList(0, profiles), TELEPHONY_ERR_SUCCESS);
        result = profiles.result_;
    } else {
        ResponseEsimInnerResult response;
        EXPECT_EQ(simManager_.SendApduData(0, step.simAid_, data, response), TELEPHONY_ERR_SUCCESS);
        result = response.resultCode_;
        if (simApduReply_.valid()) {
            simApduReply_.get();
            EXPECT_EQ(response.sw1_, 0x90);
        }
    }
    if (simDelayOpen_) {
        EXPECT_GE(Clock::now() - start, std::chrono::seconds(5));
        EXPECT_EQ(simSpareChannel_, 0);
        ReplyToOpen(simHeldFile_, simReplyId_);
        if (simHeldFile_) {
            simHeldFile_->ProcessEvent(InnerEvent::Get(MSG_ESIM_CLOSE_SPARE_CHANNEL_DONE));
        }
    } else {
        EXPECT_LT(Clock::now() - start, std::chrono::seconds(4)) << "OPEN_REPLY_DID_NOT_WAKE";
    }
    return std::to_string(result) + " " + std::to_string(simOpenCount_) + " " + std::to_string(simApduChannel_) +
        " " + std::to_string(simSpareChannel_);
}

/** @brief Drives real manager and file entry points and observes independent notification routing. */
TEST_F(EuiccChannelTestFixture, OpenAndReuseChannel)
{
    ExpectTransmissions();
    ExpectOpenRequests();
    SimGuard::ExerciseChannelOpen(SimGuard::BehaviorSide::Legacy,
        [this](const SimGuard::ChannelOpenCase &step) { return Run(step); });
    EsimApduData data;
    // A low-priority notification has a separate file even while the ordinary AID is still selected.
    EXPECT_CALL(*simRil_, SimOpenLogicalChannel(0, ISDR_AID, -1, _))
        .WillOnce([this](int32_t, const std::string &, int32_t, const InnerEvent::Pointer &request) {
            EXPECT_NE(request->GetOwner(), simOrdinaryFile_);
            ReplyToOpen(request->GetOwner(), 0);
            return TELEPHONY_ERR_SUCCESS;
        });
    EuiccNotificationList notifications;
    notifications.euiccNotification_.push_back({});
    EXPECT_EQ(simManager_.ListNotifications(0, 3, EsimEvent::EVENT_ALL, notifications), TELEPHONY_ERR_SUCCESS);
    EXPECT_TRUE(notifications.euiccNotification_.empty());

    data.closeChannelFlag_ = true;
    ResponseEsimInnerResult response;
    EXPECT_EQ(simManager_.SendApduData(0, u"B000", data, response), TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(response.resultCode_, static_cast<int32_t>(ResultInnerCode::RESULT_EUICC_CARD_CHANNEL_CLOSE_FAILED));
    EXPECT_CALL(*simRil_, SimCloseLogicalChannel(0, 7, _))
        .WillOnce([](int32_t, int32_t, const InnerEvent::Pointer &request) {
            EXPECT_EQ(request->GetInnerEventId(), MSG_ESIM_CLOSE_CHANNEL_DONE);
            request->GetOwner()->ProcessEvent(InnerEvent::Get(MSG_ESIM_CLOSE_CHANNEL_DONE));
            return TELEPHONY_ERR_SUCCESS;
        });
    EXPECT_EQ(simManager_.SendApduData(0, u"A000", data, response), TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(response.resultCode_, static_cast<int32_t>(ResultInnerCode::RESULT_EUICC_CARD_OK));
}

/** @brief Exercises the original file, including two real close deadlines and a silent split sender.
 * @note Each invocation owns its RIL and joins its reply tasks before releasing the file.
 */
TEST(LegacyEsimHost, ApduAndClose)
{
    using SimGuard::ApduOperation;
    using Clock = std::chrono::steady_clock;
    StrictMock<SimHost::MockParameterService> parameters;
    SimHost::ScopedParameterService parameterScope(parameters);
    EXPECT_CALL(parameters, Read(StrEq("const.ril.sim.esim_support_mep"), _, _, _))
        .Times(5).WillRepeatedly([](const char *, const char *fallback, char *value, unsigned int length) {
            return SimHost::CopyParameterValue(fallback, value, length);
        });

    /** @brief Each row owns a fresh file and joins every asynchronous reply before leaving Run. */
    struct ApduTestDriver {
        ApduOperation simOperation_;
        bool simRaw_ = simOperation_ == ApduOperation::RAW;
        bool simDirect_ = simRaw_ || simOperation_ == ApduOperation::REJECT;
        std::shared_ptr<StrictMock<MockTelRilManager>> simRil_ = std::make_shared<StrictMock<MockTelRilManager>>();
        std::shared_ptr<EsimFile> simFile_ = std::make_shared<EsimFile>(simRil_);
        SimGuard::ApduObservation simObserved_;
        std::shared_ptr<OHOS::AppExecFwk::EventHandler> simDelayedClose_;
        std::future<void> simReplies_[3];
        size_t simSends_ = 0;

        /** @brief Binds all actions to this row. The final acknowledgement on the raw route stays pending. */
        void ExpectCommands()
        {
            EXPECT_CALL(*simRil_, SimOpenLogicalChannel(0, simDirect_ ? "A000" : ISDR_AID, -1, _))
                .WillOnce([](int32_t, const std::string &, int32_t, const InnerEvent::Pointer &request) {
                    ReplyToOpen(request->GetOwner(), 7);
                    return TELEPHONY_ERR_SUCCESS;
                });
            EXPECT_CALL(*simRil_, SimCloseLogicalChannel(0, 7, _)).Times(simRaw_ ? 2 : 1)
                .WillRepeatedly([this](int32_t, int32_t, const InnerEvent::Pointer &request) {
                    EXPECT_EQ(request->GetInnerEventId(), MSG_ESIM_CLOSE_CHANNEL_DONE);
                    ++simObserved_.simCloses_;
                    if (simRaw_ && simObserved_.simCloses_ == 2) {
                        simDelayedClose_ = request->GetOwner();
                    }
                    if (!simRaw_) {
                        request->GetOwner()->ProcessEvent(InnerEvent::Get(MSG_ESIM_CLOSE_CHANNEL_DONE));
                    }
                    return simRaw_ && simObserved_.simCloses_ == 1 ? TELEPHONY_ERR_FAIL : TELEPHONY_ERR_SUCCESS;
                });
            EXPECT_CALL(*simRil_, SimTransmitApduLogicalChannel(0, _, _)).Times(testing::AtLeast(1))
                .WillRepeatedly([this](int32_t, const ApduSimIORequestInfo &info, const InnerEvent::Pointer &request) {
                    return Respond(info, request);
                });
        }

        /** @brief Records wire values and hands each reply to the original event owner.
         * @param[in] info Borrowed command, read only during submission.
         * @param[in] request Original event whose owner is retained through asynchronous dispatch.
         * @return Immediate rejection only on the explicit failure row.
         */
        int32_t Respond(const ApduSimIORequestInfo &info, const InnerEvent::Pointer &request)
        {
            EXPECT_EQ(info.channelId, 7);
            EXPECT_EQ(request->GetInnerEventId(),
                simDirect_ ? MSG_ESIM_SEND_APUD_DATA : MSG_ESIM_PREPARE_DOWNLOAD_DONE);
            simObserved_.Record(info.instruction, info.p1, info.p2, info.p3);
            if (simOperation_ == ApduOperation::REJECT) {
                return TELEPHONY_ERR_FAIL;
            }
            if (simOperation_ == ApduOperation::SILENT || simSends_ >= 3) {
                return TELEPHONY_ERR_SUCCESS;
            }
            const size_t index = simSends_++;
            EXPECT_EQ(info.type, simRaw_ ? 0x81 : (index == 2 ? 0 : 0x80));
            if (index == 2) {
                EXPECT_TRUE(info.data.empty());
            } else {
                EXPECT_EQ(info.data.size(), static_cast<size_t>(info.p3) * 2);
            }
            // The waiting caller holds its completion mutex during submission. Dispatch on another thread.
            simReplies_[index] = std::async(std::launch::async,
                [owner = request->GetOwner(), id = request->GetInnerEventId(), index, this] {
                    ASSERT_NE(owner, nullptr);
                    std::shared_ptr<IccControllerHolder> holder;
                    auto reply = std::make_unique<IccFromRilMsg>(holder);
                    const bool error = index == 1 && simOperation_ == ApduOperation::ERROR;
                    const bool more = simRaw_ || (index == 1 && !error);
                    reply->fileData.sw1 = more ? 0x61 : 0x90;
                    reply->fileData.sw2 = more ? 3 : (error ? 1 : 0);
                    reply->fileData.resultData = simRaw_ || error ? "AB" : (index == 0 ? "" :
                        (index == 1 ? "BF2103" : "020101"));
                    owner->ProcessEvent(InnerEvent::Get(id, reply));
                });
            return TELEPHONY_ERR_SUCCESS;
        }

        /** @brief Observes the file through real wait deadlines, then delivers the delayed close.
         * @return Actual commands, card result and caller-visible output.
         */
        std::string Run()
        {
            ExpectCommands();
            EsimApduData data;
            data.data_ = u"0102";
            data.unusedDefaultReqHeadFlag_ = simRaw_;
            data.instructionType_ = 0x81;
            data.instruction_ = 0xCA;
            data.p1_ = 4;
            data.p2_ = 5;
            data.p3_ = 2;
            // Three integer nodes and a 258-byte OCTET STRING produce two real STORE DATA packets.
            DownLoadConfigInfo download;
            download.smdpSigned2_ = u"AgEB";
            download.smdpSignature2_ = u"AgEB";
            download.smdpCertificate_ = u"AgEB";
            download.hashCc_ = std::u16string(344, u'A');
            const auto start = Clock::now();
            const auto result = simDirect_ ? simFile_->SendApduData(u"A000", data) :
                simFile_->ObtainPrepareDownload(download);
            for (auto &reply : simReplies_) {
                if (reply.valid()) {
                    reply.get();
                }
            }
            simObserved_.simCode_ = result.resultCode_;
            if (simOperation_ == ApduOperation::SILENT) {
                EXPECT_GE(Clock::now() - start, std::chrono::seconds(20));
            }
            if (!simDirect_) {
                EXPECT_TRUE(result.response_.empty() || result.response_ == u"vyEDAgEB");
                simObserved_.simDetails_ = " merged=" + std::to_string(!result.response_.empty());
            } else if (simRaw_) {
                EXPECT_EQ(result.response_, u"AB");
                data.closeChannelFlag_ = true;
                const auto wrong = simFile_->SendApduData(u"B000", data);
                const auto closing = Clock::now();
                const auto closed = simFile_->SendApduData(u"A000", data);
                EXPECT_GE(Clock::now() - closing, std::chrono::seconds(8));
                const auto again = simFile_->SendApduData(u"A000", data);
                EXPECT_NE(simDelayedClose_, nullptr);
                if (simDelayedClose_) {
                    simDelayedClose_->ProcessEvent(InnerEvent::Get(MSG_ESIM_CLOSE_CHANNEL_DONE));
                }
                simObserved_.simDetails_ = " sw=" + std::to_string(result.sw1_) + "/" + std::to_string(result.sw2_) +
                    " bytes=" + std::to_string(result.response_.size()) + " wrong=" +
                    std::to_string(wrong.resultCode_) +
                    " close=" + std::to_string(closed.resultCode_) + " again=" + std::to_string(again.resultCode_);
            }
            return simObserved_.Text();
        }
    };
    SimGuard::ExerciseApdu(SimGuard::BehaviorSide::Legacy, [](ApduOperation operation) {
        return ApduTestDriver {operation}.Run();
    });
}
} // namespace

#include "internal/host/primary_entry_fixture.h"
#include "../shared/behavior_trace.h"

namespace {
/** @brief Observes both orders on the same parameter service, including a failed File call and rejected writes.
 * The complete sequence stays in one case so all three writes share one parameter boundary and File outcome.
 * @note Inline actions borrow local values only during synchronous calls. No work survives the scoped managers.
 */
TEST(LegacyEsimHost, CoreAndProfilePreferenceOrder)
{
    SimGuard::BehaviorTrace trace(SimGuard::BehaviorSide::Legacy);
    StrictMock<SimHost::MockParameterService> parameters;
    SimHost::ScopedParameterService parameterScope(parameters);
    StrictMock<PrimarySlotHost::ExternalIdentity> identity;
    PrimarySlotHost::IdentityScope identityScope(identity);
    auto manager = std::make_shared<StrictMock<PrimarySlotHost::ManagerSeam>>();
    CoreServiceSim core;
    core.SetSimManager(manager);
    auto ril = std::make_shared<StrictMock<MockTelRilManager>>();
    EXPECT_CALL(parameters, Read(StrEq("sim.host.esim.supported.0"), _, _, _))
        .WillOnce([](const char *, const char *, char *value, unsigned int length) {
            return SimHost::CopyParameterValue("true", value, length);
        });
    EsimManager esim(ril);
    ASSERT_TRUE(esim.OnInit(1));
    std::string writes;
    int32_t result = -1;
    // Check the value already copied out by EsimManager at the exact parameter call.
    const auto channelFailure = static_cast<int32_t>(ResultInnerCode::RESULT_EUICC_CARD_CHANNEL_OPEN_FAILED);
    EXPECT_CALL(identity, WriteParameter(USER_PREFER_PRIMARY_SLOT, _)).Times(3)
        .WillRepeatedly([&](const std::string &, const std::string &value) {
            if (writes == "true") {
                EXPECT_EQ(result, channelFailure);
            }
            const bool firstWrite = writes.empty();
            writes += value;
            return firstWrite ? 0 : -1;
        });
    EXPECT_CALL(identity, TokenType(101)).Times(4).WillRepeatedly(testing::Return(PrimarySlotHost::TOKEN_NATIVE));
    EXPECT_CALL(identity, Verify(101, Permission::SET_TELEPHONY_STATE)).Times(2)
        .WillRepeatedly(testing::Return(PrimarySlotHost::PERMISSION_GRANTED));
    EXPECT_CALL(*manager, HasSimCard(0, _)).Times(2)
        .WillRepeatedly(testing::DoAll(testing::SetArgReferee<1>(true), testing::Return(TELEPHONY_ERR_SUCCESS)));
    EXPECT_CALL(*manager, IsSimActive(0)).Times(2).WillRepeatedly(testing::Return(true));
    EXPECT_CALL(*manager, SetPrimarySlotId(0, true)).Times(2).WillRepeatedly([&](int32_t, bool) {
        EXPECT_EQ(writes, result == -1 ? "true" : "truetruetrue");
        return TELEPHONY_ERR_RIL_CMD_FAIL;
    });
    EXPECT_EQ(core.SetPrimarySlotId(0), TELEPHONY_ERR_RIL_CMD_FAIL);
    trace.Check("Core", "core-first", "Core(true),write=0", "true", writes);

    // Deliver a channel rejection to the original file before the synchronous call returns.
    EXPECT_CALL(parameters, Read(StrEq("const.ril.sim.esim_support_mep"), _, _, _))
        .WillOnce([](const char *, const char *fallback, char *value, unsigned int length) {
            return SimHost::CopyParameterValue(fallback, value, length);
        });
    EXPECT_CALL(*ril, SimOpenLogicalChannel(0, ISDR_AID, -1, _))
        .WillOnce([](int32_t, const std::string &, int32_t, const InnerEvent::Pointer &request) {
            auto owner = request->GetOwner();
            if (!owner) {
                ADD_FAILURE() << "Missing File owner";
                return TELEPHONY_ERR_RIL_CMD_FAIL;
            }
            auto response = std::make_shared<OpenLogicalChannelResponse>();
            response->channelId = 0;
            owner->ProcessEvent(InnerEvent::Get(MSG_ESIM_OPEN_CHANNEL_DONE, response));
            return TELEPHONY_ERR_SUCCESS;
        });
    EXPECT_EQ(esim.SwitchToProfile(0, 3, u"1234", /* forceDisableProfile = */ false, result), TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(result, channelFailure);
    trace.Check("Profile", "profile", "File returned channel failure,write=-1", "truetrue", writes);
    EXPECT_EQ(core.SetPrimarySlotId(0), TELEPHONY_ERR_RIL_CMD_FAIL);
    trace.Check("Core", "core-last", "Core(true),write=-1", "truetruetrue", writes);
    trace.Publish(0, 0x1F29F8AC397EB4A1ULL);
}

/** @brief A missing File or rejected Core caller returns before any preference side effect. */
TEST(LegacyEsimHost, PreferenceRequiresEntryChecks)
{
    StrictMock<PrimarySlotHost::ExternalIdentity> identity;
    PrimarySlotHost::IdentityScope identityScope(identity);
    auto ril = std::make_shared<StrictMock<MockTelRilManager>>();
    EsimManager esim(ril);
    int32_t result = 81;
    EXPECT_EQ(esim.SwitchToProfile(-1, 3, u"1234", /* forceDisableProfile = */ false, result),
        TELEPHONY_ERR_LOCAL_PTR_NULL);
    EXPECT_EQ(result, 81);
    CoreServiceSim core;
    EXPECT_CALL(identity, TokenType(101)).Times(2).WillRepeatedly(testing::Return(PrimarySlotHost::TOKEN_NATIVE));
    EXPECT_CALL(identity, Verify(101, Permission::SET_TELEPHONY_STATE))
        .WillOnce(testing::Return(PrimarySlotHost::PERMISSION_DENIED));
    EXPECT_EQ(core.SetPrimarySlotId(0), TELEPHONY_ERR_PERMISSION_ERR);
}

/** @brief Unsupported service and reserved slot both keep caller outputs and issue no modem work. */
TEST(LegacyEsimHost, ProfileAvailability)
{
    StrictMock<SimHost::MockParameterService> parameters;
    SimHost::ScopedParameterService scope(parameters);
    EXPECT_CALL(parameters, Read(_, _, _, _)).Times(3)
        .WillRepeatedly([](const char *key, const char *, char *value, unsigned int size) {
            return SimHost::CopyParameterValue(std::string(key) == "sim.host.esim.supported.2" ?
                "true" : "false", value, size);
        });
    auto ril = std::make_shared<StrictMock<MockTelRilManager>>();
    EsimManager manager(ril);
    ASSERT_TRUE(manager.OnInit(3));
    for (const int slot : {-1, 0, 2, 3}) {
        std::u16string eid = u"seed";
        int32_t port = 71;
        EuiccNotification item;
        item.seq_ = 88;
        GetEuiccProfileInfoListInnerResult inventory;
        inventory.result_ = 55;
        EXPECT_EQ(manager.GetEid(slot, eid), TELEPHONY_ERR_LOCAL_PTR_NULL);
        EXPECT_EQ(manager.GetEsimPortIndex(slot, port), TELEPHONY_ERR_LOCAL_PTR_NULL);
        EXPECT_EQ(manager.GetEuiccProfileInfoList(slot, inventory), TELEPHONY_ERR_LOCAL_PTR_NULL);
        EXPECT_EQ(manager.RetrieveNotification(slot, 3, 37, item), TELEPHONY_ERR_LOCAL_PTR_NULL);
        EXPECT_EQ(eid, u"seed");
        EXPECT_EQ(port, 71);
        EXPECT_EQ(inventory.result_, 55);
        EXPECT_EQ(item.seq_, 88);
    }
}

/** @brief Drives the same manager across inventory replacement, port changes and notification errors.
 * @note The local driver keeps mock actions and both files alive through all synchronous calls and worker joins.
 */
TEST(LegacyEsimHost, ProfileReads)
{
    using SimGuard::ProfileRead;
    using SimGuard::ProfileReadTestScenario;
    /** @brief One manager owns both files. Each row observes the real APDU and joins its reply before returning. */
    struct ProfileReadTestDriver {
        StrictMock<SimHost::MockParameterService> simParameters_;
        SimHost::ScopedParameterService simScope_ {simParameters_};
        std::shared_ptr<StrictMock<MockTelRilManager>> simRil_ = std::make_shared<StrictMock<MockTelRilManager>>();
        EsimManager simManager_ {simRil_};
        std::shared_ptr<OHOS::AppExecFwk::EventHandler> simOrdinary_;
        std::shared_ptr<OHOS::AppExecFwk::EventHandler> simLow_;
        std::future<void> simReply_;

        /** @brief Enables one non-MEP slot for this invocation. */
        void Start()
        {
            EXPECT_CALL(simParameters_, Read(StrEq("sim.host.esim.supported.0"), _, _, _))
                .WillOnce([](const char *, const char *, char *value, unsigned int size) {
                    return SimHost::CopyParameterValue("true", value, size);
                });
            ASSERT_TRUE(simManager_.OnInit(1));
            EXPECT_CALL(simParameters_, Read(StrEq("const.ril.sim.esim_support_mep"), _, _, _))
                .Times(testing::AtLeast(1)).WillRepeatedly([](const char *, const char *, char *value, unsigned size) {
                    return SimHost::CopyParameterValue("false", value, size);
                });
        }

        /** @brief Installs only the expected wire actions. A cache hit has no RIL expectations.
         * @param[in] row Current command and external reply, copied for delayed dispatch.
         */
        void ExpectWire(const ProfileReadTestScenario &row)
        {
            const bool refused = row.simResponse_ == "refused";
            if (row.simCommand_.empty() && !refused) {
                return;
            }
            const bool ordinary = row.simRead_ == ProfileRead::EID || row.simRead_ == ProfileRead::INVENTORY ||
                row.simRead_ == ProfileRead::INFO;
            EXPECT_CALL(*simRil_, SimOpenLogicalChannel(0, ISDR_AID, -1, _))
                .WillOnce([this, ordinary, refused](int32_t, const std::string &, int32_t,
                    const InnerEvent::Pointer &request) {
                    auto &file = ordinary ? simOrdinary_ : simLow_;
                    if (!file) {
                        file = request->GetOwner();
                    }
                    EXPECT_EQ(file, request->GetOwner());
                    EXPECT_NE(simOrdinary_, simLow_);
                    ReplyToOpen(file, refused ? 0 : 7);
                    return TELEPHONY_ERR_SUCCESS;
                });
            if (refused) {
                return;
            }
            EXPECT_CALL(*simRil_, SimTransmitApduLogicalChannel(0, _, _))
                .WillOnce([this, row](int32_t, const ApduSimIORequestInfo &info, const InnerEvent::Pointer &request) {
                    EXPECT_EQ(info.data, row.simCommand_);
                    EXPECT_EQ(info.channelId, 7);
                    // Legacy arms its flag after submission. Deliver a normal deferred modem reply on the original file.
                    simReply_ = std::async(std::launch::async,
                        [owner = request->GetOwner(), id = request->GetInnerEventId(), bytes = row.simResponse_] {
                            std::this_thread::sleep_for(std::chrono::milliseconds(20));
                            std::shared_ptr<IccControllerHolder> holder;
                            auto reply = std::make_unique<IccFromRilMsg>(holder);
                            reply->fileData.sw1 = 0x90;
                            reply->fileData.sw2 = 0;
                            reply->fileData.resultData = bytes;
                            owner->ProcessEvent(InnerEvent::Get(id, reply));
                        });
                    return TELEPHONY_ERR_SUCCESS;
                });
            EXPECT_CALL(*simRil_, SimCloseLogicalChannel(0, 7, _))
                .WillOnce([](int32_t, int32_t, const InnerEvent::Pointer &request) {
                    request->GetOwner()->ProcessEvent(InnerEvent::Get(MSG_ESIM_CLOSE_CHANNEL_DONE));
                    return TELEPHONY_ERR_SUCCESS;
                });
        }

        /** @brief Reads only synthetic notification fields from the production result.
         * @param[in] item Card metadata or cleared error result.
         * @return Sequence, address, event and complete signed node.
         */
        std::string Text(const EuiccNotification &item)
        {
            return std::to_string(item.seq_) + "/" + std::string(item.targetAddr_.begin(), item.targetAddr_.end()) +
                "/" + std::to_string(item.event_) + "/" + std::string(item.data_.begin(), item.data_.end());
        }

        /** @brief Runs the low-priority operation and records both result layers.
         * @param[in] row Requested port and event mask or sequence.
         * @return Manager status and returned body.
         */
        std::string Notify(const ProfileReadTestScenario &row)
        {
            const auto port = row.simPort_;
            const auto arg = row.simArgument_;
            if (row.simRead_ == ProfileRead::REMOVE) {
                int32_t result = -1;
                const auto code = simManager_.RemoveNotificationFromList(0, port, arg, result);
                return std::to_string(code) + " " + std::to_string(result);
            }
            if (row.simRead_ == ProfileRead::RETRIEVE) {
                EuiccNotification item;
                const auto code = simManager_.RetrieveNotification(0, port, arg, item);
                return std::to_string(code) + " " + Text(item);
            }
            EuiccNotificationList list;
            const auto events = static_cast<EsimEvent>(arg);
            const auto code = row.simRead_ == ProfileRead::LIST ? simManager_.ListNotifications(0, port, events, list) :
                simManager_.RetrieveNotificationList(0, port, events, list);
            auto output = std::to_string(code) + " " + std::to_string(list.euiccNotification_.size());
            for (const auto &item : list.euiccNotification_) {
                output += " " + Text(item);
            }
            return output;
        }

        /** @brief Observes the caller output before reading back the ordinary file's port.
         * @param[in] row Synthetic command and response.
         * @return Public and nested results plus the cached port after the operation.
         */
        std::string Run(const ProfileReadTestScenario &row)
        {
            ExpectWire(row);
            std::string output;
            if (row.simRead_ == ProfileRead::EID) {
                std::u16string eid;
                const auto code = simManager_.GetEid(0, eid);
                output = std::to_string(code) + " " + std::string(eid.begin(), eid.end());
            } else if (row.simRead_ == ProfileRead::INFO) {
                EuiccInfo2 info;
                const auto code = simManager_.GetEuiccInfo2(0, row.simPort_, info);
                output = std::to_string(code) + " " + std::to_string(info.resultCode_) + " " + info.response_;
            } else if (row.simRead_ == ProfileRead::INVENTORY) {
                GetEuiccProfileInfoListInnerResult inventory;
                const auto code = simManager_.GetEuiccProfileInfoList(0, inventory);
                output = std::to_string(code) + " " + std::to_string(inventory.result_) + " " +
                    std::to_string(inventory.profiles_.size());
                for (const auto &profile : inventory.profiles_) {
                    output += " " + std::string(profile.iccId_.begin(), profile.iccId_.end()) + "/" +
                        std::to_string(profile.portIndex);
                }
            } else {
                output = Notify(row);
            }
            if (simReply_.valid()) {
                simReply_.get();
            }
            int32_t port = -1;
            EXPECT_EQ(simManager_.GetEsimPortIndex(0, port), TELEPHONY_ERR_SUCCESS);
            return output + " " + std::to_string(port);
        }
    };
    ProfileReadTestDriver driver;
    ASSERT_NO_FATAL_FAILURE(driver.Start());
    SimGuard::ExerciseProfileReads(SimGuard::BehaviorSide::Legacy,
        [&driver](const ProfileReadTestScenario &row) { return driver.Run(row); });
}

/** @brief Silent ordinary and notification APDUs each consume their real deadline and close the original channel. */
TEST(LegacyEsimHost, ProfileReadTimeouts)
{
    StrictMock<SimHost::MockParameterService> parameters;
    SimHost::ScopedParameterService scope(parameters);
    EXPECT_CALL(parameters, Read(_, _, _, _)).Times(4)
        .WillRepeatedly([](const char *key, const char *, char *value, unsigned int size) {
            return SimHost::CopyParameterValue(std::string(key) == "sim.host.esim.supported.0" ?
                "true" : "false", value, size);
        });
    auto ril = std::make_shared<StrictMock<MockTelRilManager>>();
    EsimManager manager(ril);
    ASSERT_TRUE(manager.OnInit(1));
    EXPECT_CALL(*ril, SimOpenLogicalChannel(0, ISDR_AID, -1, _))
        .Times(2).WillRepeatedly([](int32_t, const std::string &, int32_t, const InnerEvent::Pointer &request) {
            ReplyToOpen(request->GetOwner(), 7);
            return TELEPHONY_ERR_SUCCESS;
        });
    EXPECT_CALL(*ril, SimTransmitApduLogicalChannel(0, _, _)).Times(2)
        .WillRepeatedly(testing::Return(TELEPHONY_ERR_SUCCESS));
    EXPECT_CALL(*ril, SimCloseLogicalChannel(0, 7, _)).Times(2)
        .WillRepeatedly([](int32_t, int32_t, const InnerEvent::Pointer &request) {
            request->GetOwner()->ProcessEvent(InnerEvent::Get(MSG_ESIM_CLOSE_CHANNEL_DONE));
            return TELEPHONY_ERR_SUCCESS;
        });
    using Clock = std::chrono::steady_clock;
    GetEuiccProfileInfoListInnerResult profiles;
    profiles.profiles_.push_back({});
    const auto start = Clock::now();
    ASSERT_EQ(manager.GetEuiccProfileInfoList(0, profiles), TELEPHONY_ERR_SUCCESS);
    EXPECT_GE(Clock::now() - start, std::chrono::seconds(20));
    EXPECT_TRUE(profiles.profiles_.empty());
    EXPECT_EQ(profiles.result_, static_cast<int32_t>(ResultInnerCode::RESULT_EUICC_CARD_WAIT_TIMEOUT));
    EuiccNotificationList list;
    list.euiccNotification_.push_back({});
    const auto next = Clock::now();
    ASSERT_EQ(manager.ListNotifications(0, 4, EsimEvent::EVENT_ALL, list), TELEPHONY_ERR_SUCCESS);
    EXPECT_GE(Clock::now() - next, std::chrono::seconds(20));
    EXPECT_TRUE(list.euiccNotification_.empty());
}
} // namespace

#include "core_manager_inner.h"
#include "../../../../../test/mock/mock_i_network_search_manager.h"
#include "../shared/euicc_provisioning_scenario.h"

namespace {
/** @brief Drives both real manager entries with one synthetic identifier and the original asynchronous file handler. */
TEST(LegacyEsimHost, AuthenticateAndPrepare)
{
    using Row = SimGuard::ProvisioningTestScenario;
    StrictMock<SimHost::MockParameterService> parameters;
    SimHost::ScopedParameterService scope(parameters);
    EXPECT_CALL(parameters, Read(StrEq("sim.host.esim.supported.0"), _, _, _))
        .WillOnce([](const char *, const char *, char *value, unsigned int length) {
            return SimHost::CopyParameterValue("true", value, length);
        });
    EXPECT_CALL(parameters, Read(StrEq("const.ril.sim.esim_support_mep"), _, _, _))
        .Times(17).WillRepeatedly([](const char *, const char *fallback, char *value, unsigned int length) {
            return SimHost::CopyParameterValue(fallback, value, length);
        });

    /** @brief Retains one callback until the file returns and its dispatcher has joined. */
    struct ProvisioningTestDriver {
        const Row &simRow_;
        SimGuard::ProvisioningObservation simObserved_ {};
        std::future<void> simReply_ {};

        /** @brief Supplies a reply on the registered route after the file releases its wait mutex.
         * @param[in] info Wire command borrowed for the submission.
         * @param[in] request Event whose owner is retained by the reply worker.
         * @return The modem accepts submission even when the event never arrives.
         */
        int32_t Respond(const ApduSimIORequestInfo &info, const InnerEvent::Pointer &request)
        {
            ++simObserved_.simSends_;
            EXPECT_EQ(request->GetInnerEventId(), simRow_.simOperation_ == Row::Operation::AUTH ?
                MSG_ESIM_AUTHENTICATE_SERVER : MSG_ESIM_PREPARE_DOWNLOAD_DONE);
            simObserved_.simWireMatches_ = info.channelId == 7 && info.instruction == 0xE2 &&
                info.p1 == 0x91 && info.p2 == 0 && simRow_.MatchesCommand(info.data);
            if (simRow_.simReply_ != Row::Reply::SILENT) {
                // Copy the synthetic body and route. No test driver is borrowed across the wait.
                simReply_ = std::async(std::launch::async,
                    [owner = request->GetOwner(), id = request->GetInnerEventId(), row = simRow_] {
                        ASSERT_NE(owner, nullptr);
                        std::shared_ptr<IccControllerHolder> holder;
                        auto reply = std::make_unique<IccFromRilMsg>(holder);
                        reply->fileData.sw1 = 0x90;
                        reply->fileData.sw2 = row.simReply_ == Row::Reply::BAD_STATUS ? 1 : 0;
                        reply->fileData.resultData = row.simBody_;
                        owner->ProcessEvent(InnerEvent::Get(id, reply));
                    });
            }
            return TELEPHONY_ERR_SUCCESS;
        }

        /** @brief Checks the channel, call order and the two independent result layers.
         * @param[in,out] manager Real initialized manager reused to detect stale caller output.
         * @param[in,out] ril Scoped modem mock with one set of expectations per row.
         * @return Observed result with all reply workers joined.
         */
        SimGuard::ProvisioningObservation Run(EsimManager &manager, MockTelRilManager &ril)
        {
            const bool rejected = simRow_.simReply_ == Row::Reply::REJECT_OPEN;
            EXPECT_CALL(ril, SimOpenLogicalChannel(0, ISDR_AID, -1, _))
                .WillOnce([rejected](int32_t, const std::string &, int32_t, const InnerEvent::Pointer &request) {
                    ReplyToOpen(request->GetOwner(), rejected ? 0 : 7);
                    return TELEPHONY_ERR_SUCCESS;
                });
            if (rejected) {
                EXPECT_CALL(ril, SimTransmitApduLogicalChannel(_, _, _)).Times(0);
                EXPECT_CALL(ril, SimCloseLogicalChannel(_, _, _)).Times(0);
            } else {
                // Submission and close run synchronously inside the manager call.
                EXPECT_CALL(ril, SimTransmitApduLogicalChannel(0, _, _))
                    .WillOnce([this](int32_t, const auto &info, const InnerEvent::Pointer &request) {
                        return Respond(info, request);
                    });
                EXPECT_CALL(ril, SimCloseLogicalChannel(0, 7, _))
                    .WillOnce([this](int32_t, int32_t, const InnerEvent::Pointer &request) {
                        ++simObserved_.simCloses_;
                        request->GetOwner()->ProcessEvent(InnerEvent::Get(MSG_ESIM_CLOSE_CHANNEL_DONE));
                        return TELEPHONY_ERR_SUCCESS;
                    });
            }

            ResponseEsimInnerResult result {89, u"prior", 2, 3};
            const auto start = std::chrono::steady_clock::now();
            if (simRow_.simOperation_ == Row::Operation::AUTH) {
                AuthenticateConfigInfo auth {3, u"m", u"AgEB", u"AgEC", u"AgED", u"AgEE"};
                EXPECT_EQ(manager.AuthenticateServer(0, auth, result), TELEPHONY_ERR_SUCCESS);
            } else {
                DownLoadConfigInfo prepare {3, simRow_.simOperation_ == Row::Operation::WITH_HASH ? u"qrs=" : u"",
                    u"AgEB", u"AgEC", u"AgEE"};
                EXPECT_EQ(manager.PrepareDownload(0, prepare, result), TELEPHONY_ERR_SUCCESS);
            }
            if (simReply_.valid()) {
                simReply_.get();
            } else if (!rejected) {
                EXPECT_GE(std::chrono::steady_clock::now() - start, std::chrono::seconds(20));
            }
            EXPECT_TRUE(testing::Mock::VerifyAndClearExpectations(&ril));
            simObserved_.simCode_ = result.resultCode_;
            const auto &expected = simRow_.simResponse_;
            simObserved_.simResponseMatches_ = result.response_ == std::u16string(expected.begin(), expected.end()) &&
                result.sw1_ == 0 && result.sw2_ == 0;
            return simObserved_;
        }
    };

    auto ril = std::make_shared<StrictMock<MockTelRilManager>>();
    EsimManager manager(ril);
    ASSERT_TRUE(manager.OnInit(1));
    auto network = std::make_shared<StrictMock<MockINetworkSearch>>();
    EXPECT_CALL(*network, GetImei(1, _)).Times(9).WillRepeatedly(testing::DoAll(
        testing::SetArgReferee<1>(std::u16string(u"123456789012345")), testing::Return(TELEPHONY_ERR_SUCCESS)));
    // The isolated Host process has no network service. Release the mock after all manager calls and workers.
    CoreManagerInner::GetInstance().OnInit(network, nullptr, nullptr);
    SimGuard::ExerciseProvisioning(SimGuard::BehaviorSide::Legacy, [&](const Row &row) {
        return ProvisioningTestDriver {row}.Run(manager, *ril);
    });
    CoreManagerInner::GetInstance().OnInit(nullptr, nullptr, nullptr);
}

/** @brief An invalid route returns before the file can overwrite any caller fields or send a command. */
TEST(LegacyEsimHost, ProvisioningNeedsFile)
{
    auto ril = std::make_shared<StrictMock<MockTelRilManager>>();
    EsimManager manager(ril);
    ResponseEsimInnerResult result {89, u"prior", 2, 3};
    for (int32_t slot : {-1, 0, 2}) {
        EXPECT_EQ(manager.AuthenticateServer(slot, {}, result), TELEPHONY_ERR_LOCAL_PTR_NULL);
        EXPECT_EQ(manager.PrepareDownload(slot, {}, result), TELEPHONY_ERR_LOCAL_PTR_NULL);
        EXPECT_TRUE(result.resultCode_ == 89 && result.response_ == u"prior" && result.sw1_ == 2 && result.sw2_ == 3);
    }
}
} // namespace

#include "../shared/euicc_bpp_scenario.h"

namespace {
/** @brief Captures the real file's ordered APDUs, asynchronous wakeups and partially updated installation output. */
TEST(LegacyEsimHost, LoadBoundProfilePackage)
{
    using Row = SimGuard::BppTestScenario;
    StrictMock<SimHost::MockParameterService> parameters;
    SimHost::ScopedParameterService scope(parameters);
    EXPECT_CALL(parameters, Read(StrEq("sim.host.esim.supported.0"), _, _, _))
        .WillOnce([](const char *, const char *, char *value, unsigned int length) {
            return SimHost::CopyParameterValue("true", value, length);
        });
    const auto rows = SimGuard::BppRows();
    EXPECT_CALL(parameters, Read(StrEq("const.ril.sim.esim_support_mep"), _, _, _))
        .Times(rows.size()).WillRepeatedly([](const char *, const char *fallback, char *value, unsigned int length) {
            return SimHost::CopyParameterValue(fallback, value, length);
        });

    /** @brief Keeps one set of expectations and reply workers until the manager returns and all events have left. */
    struct BppTestDriver {
        const Row &simRow_;
        SimGuard::BppObservation simObserved_ {};
        std::vector<std::future<void>> simReplies_ {};

        /** @brief Supplies synthetic events via the real file dispatcher, including reentrant GET RESPONSE.
         * @param[in] info Command borrowed from the synchronous RIL call.
         * @param[in] request Event whose original owner stays alive through dispatch.
         * @return Immediate RIL status. A rejected split submission still waits for its deadline.
         */
        int32_t Respond(const ApduSimIORequestInfo &info, const InnerEvent::Pointer &request)
        {
            EXPECT_EQ(info.channelId, 7);
            EXPECT_EQ(request->GetInnerEventId(), MSG_ESIM_LOAD_BOUND_PROFILE_PACKAGE);
            const size_t index = simObserved_.simSends_;
            simObserved_.Record(simRow_, {info.type, info.instruction, info.p1, info.p2, info.p3}, info.data);
            if (index == 1 && simRow_.simReply_ == Row::Reply::TIMEOUT) {
                return TELEPHONY_ERR_FAIL;
            }
            const bool missing = index == 0 && simRow_.simReply_ == Row::Reply::MISSING;
            // Each worker owns the reply and event route. Only GET RESPONSE can nest on a worker, so deliver
            // that event inline after the original submission has released the file wait mutex.
            auto dispatch = [owner = request->GetOwner(), id = request->GetInnerEventId(),
                                response = simRow_.Respond(index), missing] {
                ASSERT_NE(owner, nullptr);
                if (missing) {
                    owner->ProcessEvent(InnerEvent::Get(id));
                    return;
                }
                std::shared_ptr<IccControllerHolder> holder;
                auto reply = std::make_unique<IccFromRilMsg>(holder);
                reply->fileData.sw1 = response.simSw1_;
                reply->fileData.sw2 = response.simSw2_;
                reply->fileData.resultData = response.simBody_;
                owner->ProcessEvent(InnerEvent::Get(id, reply));
            };
            if (info.instruction == 0xC0) {
                dispatch();
            } else {
                simReplies_.push_back(std::async(std::launch::async, dispatch));
            }
            return TELEPHONY_ERR_SUCCESS;
        }

        /** @brief Reuses the manager across rows to distinguish failed opens from a newly cleared file result.
         * @param[in,out] manager Initialized Legacy manager borrowed through the call.
         * @param[in,out] ril Scoped modem mock cleared after all workers have joined.
         */
        void Run(EsimManager &manager, MockTelRilManager &ril)
        {
            const bool refused = simRow_.simReply_ == Row::Reply::OPEN_FAILURE;
            EXPECT_CALL(ril, SimOpenLogicalChannel(0, ISDR_AID, -1, _))
                .WillOnce([refused](int32_t, const std::string &, int32_t, const InnerEvent::Pointer &request) {
                    ReplyToOpen(request->GetOwner(), refused ? 0 : 7);
                    return TELEPHONY_ERR_SUCCESS;
                });
            // Expect all sends including continuations. The trace checks their exact count and order.
            EXPECT_CALL(ril, SimTransmitApduLogicalChannel(0, _, _)).Times(testing::AnyNumber())
                .WillRepeatedly([this](int32_t, const ApduSimIORequestInfo &info, const InnerEvent::Pointer &request) {
                    return Respond(info, request);
                });
            if (refused) {
                EXPECT_CALL(ril, SimCloseLogicalChannel(_, _, _)).Times(0);
            } else {
                EXPECT_CALL(ril, SimCloseLogicalChannel(0, 7, _))
                    .WillOnce([this](int32_t, int32_t, const InnerEvent::Pointer &request) {
                        ++simObserved_.simCloses_;
                        request->GetOwner()->ProcessEvent(InnerEvent::Get(MSG_ESIM_CLOSE_CHANNEL_DONE));
                        return TELEPHONY_ERR_SUCCESS;
                    });
            }

            const std::u16string package(simRow_.simPackage_.begin(), simRow_.simPackage_.end());
            ResponseEsimBppResult result {89, u"prior", 2, 3, u"before", u"old"};
            const auto start = std::chrono::steady_clock::now();
            EXPECT_EQ(manager.LoadBoundProfilePackage(0, 3, package, result), TELEPHONY_ERR_SUCCESS);
            if (simRow_.simReply_ == Row::Reply::TIMEOUT) {
                EXPECT_GE(std::chrono::steady_clock::now() - start, std::chrono::seconds(20));
            }
            for (auto &reply : simReplies_) {
                reply.get();
            }
            EXPECT_TRUE(testing::Mock::VerifyAndClearExpectations(&ril));
            simObserved_.simOutput_ = {result.resultCode_, {result.response_.begin(), result.response_.end()},
                result.seqNumber_, result.profileManagementOperation_,
                {result.notificationAddress_.begin(), result.notificationAddress_.end()},
                {result.iccId_.begin(), result.iccId_.end()}};
        }
    };

    auto ril = std::make_shared<StrictMock<MockTelRilManager>>();
    EsimManager manager(ril);
    ASSERT_TRUE(manager.OnInit(1));
    SimGuard::BehaviorTrace trace(SimGuard::BehaviorSide::Legacy);
    for (const auto &row : rows) {
        BppTestDriver driver {row};
        driver.Run(manager, *ril);
        driver.simObserved_.Check(row, trace);
    }
    trace.Publish(0, SimGuard::BPP_INPUT_DIGEST);
}

/** @brief A missing file or invalid slot leaves the entire public response untouched. */
TEST(LegacyEsimHost, BppRequiresFile)
{
    auto ril = std::make_shared<StrictMock<MockTelRilManager>>();
    EsimManager manager(ril);
    ResponseEsimBppResult result {89, u"prior", 2, 3, u"before", u"old"};
    for (int32_t slot : {-1, 0, 2}) {
        EXPECT_EQ(manager.LoadBoundProfilePackage(slot, 3, u"!", result), TELEPHONY_ERR_LOCAL_PTR_NULL);
        EXPECT_TRUE(result.resultCode_ == 89 && result.response_ == u"prior" && result.seqNumber_ == 2 &&
            result.profileManagementOperation_ == 3 && result.notificationAddress_ == u"before" &&
            result.iccId_ == u"old");
    }
}
} // namespace

namespace {
/** @brief Observes both parameter nodes through the real manager and file with a changing subscription view. */
TEST(LegacyEsimHost, ProfileChanges)
{
    /** @brief Supplies the subscription currently visible at each read, independently of the profile port. */
    struct StubProfileIdentity final : PrimarySlotHost::UnscriptedSimManager {
        int32_t simBase_ = 401;

        /** @brief Reads the current synthetic subscription.
         * @param[in] slot Requested endpoint.
         * @return Sparse identifier from the current view.
         */
        int32_t GetSimId(int32_t slot) override
        {
            return simBase_ + slot;
        }
    };

    /** @brief Isolates parameter services and joins the deferred card reply before advancing to another row. */
    struct ProfileChangeTestDriver {
        StrictMock<SimHost::MockParameterService> simParameters_;
        SimHost::ScopedParameterService simScope_ {simParameters_};
        StrictMock<PrimarySlotHost::ExternalIdentity> simIdentity_;
        PrimarySlotHost::IdentityScope simIdentityScope_ {simIdentity_};
        std::shared_ptr<StubProfileIdentity> simView_ = std::make_shared<StubProfileIdentity>();
        std::shared_ptr<StrictMock<MockTelRilManager>> simRil_ = std::make_shared<StrictMock<MockTelRilManager>>();
        EsimManager simManager_ {simRil_};
        std::string simEvents_;
        std::string simResponse_;
        std::future<void> simReply_;
        int32_t simEnum_ = 89;
        bool simMep_ = false;

        /** @brief Restores the isolated process after the last synchronous entry and joined reply. */
        ~ProfileChangeTestDriver()
        {
            CoreManagerInner::GetInstance().OnInit(nullptr, nullptr, nullptr);
        }

        /** @brief Enables both ordinary files and captures the output value already visible at each write. */
        void Start()
        {
            CoreManagerInner::GetInstance().OnInit(nullptr, simView_, nullptr);
            EXPECT_CALL(simParameters_, Read(_, _, _, _)).WillRepeatedly(
                [this](const char *key, const char *, char *value, unsigned size) {
                    const std::string name(key);
                    const bool supported = name == "sim.host.esim.supported.0" || name == "sim.host.esim.supported.1";
                    const bool mep = name == "const.ril.sim.esim_support_mep" && simMep_;
                    return SimHost::CopyParameterValue(supported || mep ? "true" : "false", value, size);
                });
            ASSERT_TRUE(simManager_.OnInit(2));
            EXPECT_CALL(simIdentity_, WriteParameter(_, _)).Times(9)
                .WillRepeatedly([this](const std::string &key, const std::string &value) {
                    if (simEvents_.empty()) {
                        EXPECT_EQ(simEnum_, 89);
                    } else {
                        EXPECT_NE(simEnum_, 89);
                        simEvents_ += " ";
                    }
                    simEvents_ += key + "=" + value;
                    return -1;
                });
            ExpectWire();
        }

        /** @brief Changes the subscription between the two manager observations even when open fails.
         * @param[in] event Original file event.
         * @return RIL submission succeeds independently of the channel identifier.
         */
        int32_t Open(const InnerEvent::Pointer &event)
        {
            simEvents_ += simEvents_.empty() ? "open" : " open";
            simView_->simBase_ = 901;
            ReplyToOpen(event->GetOwner(), simResponse_ == "refused" ? 0 : 7);
            return TELEPHONY_ERR_SUCCESS;
        }

        /** @brief Records the real command and dispatches a delayed response on its original file.
         * @param[in] info APDU copied into the trace during submission.
         * @param[in] event Owner retained until dispatch finishes.
         * @return Immediate RIL result for this row.
         */
        int32_t Transmit(const ApduSimIORequestInfo &info, const InnerEvent::Pointer &event)
        {
            EXPECT_EQ(info.channelId, 7);
            EXPECT_EQ(info.instruction, 0xE2);
            simEvents_ += " " + info.data;
            if (simResponse_ == "rejected") {
                return TELEPHONY_ERR_FAIL;
            }
            // Legacy clears readiness after submission. Deliver through the original owner after that window.
            simReply_ = std::async(std::launch::async,
                [owner = event->GetOwner(), id = event->GetInnerEventId(), body = simResponse_] {
                    std::this_thread::sleep_for(std::chrono::milliseconds(20));
                    std::shared_ptr<IccControllerHolder> holder;
                    auto reply = std::make_unique<IccFromRilMsg>(holder);
                    reply->fileData.sw1 = 0x61;
                    reply->fileData.sw2 = 1;
                    reply->fileData.resultData = body;
                    owner->ProcessEvent(InnerEvent::Get(id, reply));
                });
            return TELEPHONY_ERR_SUCCESS;
        }

        /** @brief Verifies the MEP command port separately from the requested profile port. */
        void ExpectWire()
        {
            EXPECT_CALL(*simRil_, SimOpenLogicalChannel(0, ISDR_AID, -1, _))
                .WillRepeatedly([this](int32_t, const std::string &, int32_t, const InnerEvent::Pointer &event) {
                    return Open(event);
                });
            EXPECT_CALL(*simRil_, SimOpenLogicalChannelWithPort(1, ISDR_AID, -1, 0, _))
                .WillRepeatedly([this](int32_t, const std::string &, int32_t, int32_t,
                    const InnerEvent::Pointer &event) {
                    return Open(event);
                });
            EXPECT_CALL(*simRil_, SimTransmitApduLogicalChannel(_, _, _))
                .WillRepeatedly([this](int32_t slot, const ApduSimIORequestInfo &info,
                    const InnerEvent::Pointer &event) {
                    EXPECT_EQ(slot, simMep_ ? 1 : 0);
                    return Transmit(info, event);
                });
            EXPECT_CALL(*simRil_, SimCloseLogicalChannel(_, 7, _))
                .WillRepeatedly([this](int32_t slot, int32_t, const InnerEvent::Pointer &event) {
                    EXPECT_EQ(slot, simMep_ ? 1 : 0);
                    simEvents_ += " close";
                    event->GetOwner()->ProcessEvent(InnerEvent::Get(MSG_ESIM_CLOSE_CHANNEL_DONE));
                    return TELEPHONY_ERR_SUCCESS;
                });
        }

        /** @brief Exercises each real caller output including sentinel preservation on rejected access.
         * @param[in] operation Manager operation.
         * @param[in] slot Synthetic destination.
         * @return Outer and inner values before reading the file port.
         */
        std::string Invoke(const std::string &operation, int32_t slot)
        {
            int32_t outer = -1;
            if (operation == "disable") {
                outer = simManager_.DisableProfile(slot, 3, u"1234", /* refresh = */ simMep_, simEnum_);
            } else if (operation == "switch") {
                outer = simManager_.SwitchToProfile(slot, 3, u"1234", /* forceDisableProfile = */ simMep_, simEnum_);
            } else if (operation == "delete") {
                outer = simManager_.DeleteProfile(slot, u"1234", simEnum_);
            } else if (operation == "nickname") {
                outer = simManager_.SetProfileNickname(slot, u"1234", u"A", simEnum_);
            } else if (operation == "reset") {
                outer = simManager_.ResetMemory(slot, ResetOption::RESET_DEFAULT_SMDP_ADDRESS, simEnum_);
            } else if (operation == "set") {
                outer = simManager_.SetDefaultSmdpAddress(slot, u"B", simEnum_);
            } else if (operation == "cancel") {
                ResponseEsimInnerResult result {89, u"prior", 2, 3};
                outer = simManager_.CancelSession(slot, u"ABCD", CancelReason::CANCEL_REASON_TIMEOUT, result);
                EXPECT_EQ(result.sw1_, 0);
                EXPECT_EQ(result.sw2_, 0);
                return std::to_string(outer) + " " + std::to_string(result.resultCode_) + "/" +
                    std::string(result.response_.begin(), result.response_.end());
            } else {
                std::u16string address = u"prior";
                outer = operation == "dp" ? simManager_.GetDefaultSmdpAddress(slot, address) :
                    simManager_.GetSmdsAddress(slot, 9, address);
                return std::to_string(outer) + " " + std::string(address.begin(), address.end());
            }
            return std::to_string(outer) + " " + std::to_string(simEnum_);
        }

        /** @brief Executes a single row with the same manager caches as the preceding row.
         * @param[in] operation Requested entry.
         * @param[in] slot Host slot, with MEP enabled on the second file.
         * @param[in] reply Synthetic card response or refusal.
         * @return Caller values, cached port and actual ordered side effects.
         */
        std::string Run(const std::string &operation, int32_t slot, const std::string &reply)
        {
            simMep_ = slot == 1;
            simView_->simBase_ = 401;
            simResponse_ = reply;
            simEvents_.clear();
            simEnum_ = 89;
            const auto values = Invoke(operation, slot);
            if (simReply_.valid()) {
                simReply_.get();
            }
            int32_t port = -1;
            EXPECT_EQ(simManager_.GetEsimPortIndex(slot, port), slot == 2 ? TELEPHONY_ERR_LOCAL_PTR_NULL : 0);
            return values + " " + std::to_string(port) + " " + simEvents_;
        }
    };

    ProfileChangeTestDriver driver;
    driver.Start();
    SimGuard::BehaviorTrace trace(SimGuard::BehaviorSide::Legacy);
    auto check = [&](const char *id, const std::string &operation, int32_t slot, const std::string &reply,
        const std::string &arguments, const std::string &expected) {
        const auto input = operation + " " + std::to_string(slot) + " " + reply + " " + arguments;
        trace.Check("ProfileChange", id, input, expected, driver.Run(operation, slot, reply));
    };
    check("disabled0", "disable", 0, "BF3203800107", "1234/3 plain false",
        "0 7 3 persist.telephony.last_deactive_profile_slot0=401 open BF3209A0045A0221438101FF close "
        "persist.telephony.last_deactive_profile=901");
    check("disabled1", "disable", 1, "refused", "1234/3 mep true",
        "0 10002 3 persist.telephony.last_deactive_profile_slot1=402 open "
        "persist.telephony.last_deactive_profile=902");
    check("mep-disable", "disable", 1, "BF3203800100", "1234/3 mep true",
        "0 0 3 persist.telephony.last_deactive_profile_slot1=402 open BF3209A0045A022143810100 close "
        "persist.telephony.last_deactive_profile=902");
    check("switch", "switch", 1, "BF3103800104", "1234/3 mep true",
        "0 4 3 open BF310CA0045A022143810100820103 close "
        "persist.telephony.userPreferPrimarySlot=true");
    check("switch-open", "switch", 0, "refused", "1234/3 plain false",
        "0 10002 3 open persist.telephony.userPreferPrimarySlot=true");
    check("switch-ok", "switch", 0, "BF3103800100", "1234/3 plain false",
        "0 0 3 open BF3109A0045A0221438101FF close persist.telephony.userPreferPrimarySlot=true");
    check("delete", "delete", 0, "BF3303800102", "1234 plain",
        "0 2 3 open BF33045A022143 close");
    check("nickname", "nickname", 0, "BF2903800100", "1234/A plain",
        "0 0 3 open BF29075A022143900141 close");
    check("nickname-missing", "nickname", 0, "BF2903810101", "1234/A plain",
        "0 10000 3 open BF29075A022143900141 close");
    check("reset", "reset", 0, "BF3403800105", "4 plain",
        "0 5 3 open BF3404820205A0 close");
    check("set", "set", 0, "BF3F03800103", "B plain",
        "0 3 3 open BF3F030C0142 close");
    check("empty", "dp", 0, "BF3C00", "- plain",
        "83886080  3 open BF3C00 close");
    check("dp", "dp", 0, "BF3C06800141810142", "- plain",
        "0 41 3 open BF3C00 close");
    check("dp-retain", "dp", 0, "BF3C03810142", "- plain",
        "0 41 3 open BF3C00 close");
    check("ds", "ds", 0, "BF3C06800141810142", "9 plain",
        "0 B 9 open BF3C00 close");
    check("ds-open", "ds", 0, "refused", "9 plain",
        "0  9 open");
    check("cancel", "cancel", 0, "BF4103800103", "ABCD/2 plain",
        "0 0/BF4103800103 9 open BF41078002ABCD810102 close");
    check("cancel-refused", "cancel", 0, "refused", "ABCD/2 plain",
        "83886080 10002/ 9 open");
    check("cancel-send", "cancel", 0, "rejected", "ABCD/2 plain",
        "83886080 10006/ 9 open BF41078002ABCD810102 close");
    check("invalid", "disable", 2, "absent", "1234/3 plain false",
        "83886087 89 -1 ");
    trace.Publish(0, 0xe75d7e69ceb640f7ULL);
}


/** @brief Leaves six independent ordinary files unanswered through their real 20-second deadlines. */
TEST(LegacyEsimHost, ProfileChangeTimeouts)
{
    StrictMock<SimHost::MockParameterService> parameters;
    SimHost::ScopedParameterService parameterScope(parameters);
    StrictMock<PrimarySlotHost::ExternalIdentity> identity;
    PrimarySlotHost::IdentityScope identityScope(identity);
    EXPECT_CALL(parameters, Read(_, _, _, _)).WillRepeatedly(
        [](const char *key, const char *, char *value, unsigned size) {
            return SimHost::CopyParameterValue(std::string(key) == "sim.host.esim.supported.0" ?
                "true" : "false", value, size);
        });
    EXPECT_CALL(identity, WriteParameter("persist.telephony.last_deactive_profile_slot0", _));
    EXPECT_CALL(identity, WriteParameter("persist.telephony.last_deactive_profile", _));
    EXPECT_CALL(identity, WriteParameter(USER_PREFER_PRIMARY_SLOT, "true"));
    auto ril = std::make_shared<StrictMock<MockTelRilManager>>();
    EXPECT_CALL(*ril, SimOpenLogicalChannel(0, ISDR_AID, -1, _)).Times(6)
        .WillRepeatedly([](int32_t, const std::string &, int32_t, const InnerEvent::Pointer &event) {
            ReplyToOpen(event->GetOwner(), 7);
            return TELEPHONY_ERR_SUCCESS;
        });
    EXPECT_CALL(*ril, SimTransmitApduLogicalChannel(0, _, _)).Times(6)
        .WillRepeatedly(testing::Return(TELEPHONY_ERR_SUCCESS));
    EXPECT_CALL(*ril, SimCloseLogicalChannel(0, 7, _)).Times(6)
        .WillRepeatedly([](int32_t, int32_t, const InnerEvent::Pointer &event) {
            event->GetOwner()->ProcessEvent(InnerEvent::Get(MSG_ESIM_CLOSE_CHANNEL_DONE));
            return TELEPHONY_ERR_SUCCESS;
        });

    // Each worker owns its manager. Join all of them before the scoped external services can disappear.
    std::vector<std::future<void>> waits;
    auto start = [&](const auto &invoke) {
        waits.push_back(std::async(std::launch::async, [ril, invoke] {
            EsimManager manager(ril);
            ASSERT_TRUE(manager.OnInit(1));
            int32_t code = 89;
            const auto before = std::chrono::steady_clock::now();
            invoke(manager, code);
            EXPECT_GE(std::chrono::steady_clock::now() - before, std::chrono::seconds(20));
        }));
    };
    start([](EsimManager &manager, int32_t &code) {
        EXPECT_EQ(manager.DisableProfile(0, 3, u"1234", /* refresh = */ false, code), TELEPHONY_ERR_SUCCESS);
        EXPECT_EQ(code, 10000);
    });
    start([](EsimManager &manager, int32_t &code) {
        EXPECT_EQ(manager.SwitchToProfile(0, 3, u"1234", /* forceDisableProfile = */ true, code),
            TELEPHONY_ERR_SUCCESS);
        EXPECT_EQ(code, 10000);
    });
    start([](EsimManager &manager, int32_t &code) {
        EXPECT_EQ(manager.DeleteProfile(0, u"1234", code), TELEPHONY_ERR_SUCCESS);
        EXPECT_EQ(code, 10000);
    });
    start([](EsimManager &manager, int32_t &code) {
        EXPECT_EQ(manager.SetProfileNickname(0, u"1234", u"A", code), TELEPHONY_ERR_SUCCESS);
        EXPECT_EQ(code, 10000);
    });
    start([](EsimManager &manager, int32_t &code) {
        EXPECT_EQ(manager.ResetMemory(0, ResetOption::DELETE_OPERATIONAL_PROFILES, code), TELEPHONY_ERR_SUCCESS);
        EXPECT_EQ(code, 10000);
    });
    start([](EsimManager &manager, int32_t &) {
        ResponseEsimInnerResult result {89, u"prior", 2, 3};
        EXPECT_EQ(manager.CancelSession(0, u"ABCD", CancelReason::CANCEL_REASON_TIMEOUT, result), TELEPHONY_ERR_FAIL);
        EXPECT_EQ(result.resultCode_, 10007);
        EXPECT_TRUE(result.response_.empty());
    });
    for (auto &wait : waits) {
        wait.get();
    }
}
} // namespace

#include "icc_operator_privilege_controller.h"
#include "radio_event.h"
#include "../shared/carrier_privilege_compatibility_scenario.h"

namespace {
/** @brief Reads the ordered, possibly partial Legacy result after replacing a nonempty rule list. */
TEST(LegacyEsimHost, CarrierRules)
{
    SimGuard::ExerciseCarrierRules(SimGuard::BehaviorSide::Legacy, [](const std::string &tlv) {
        std::vector<IccOperatorRule> rules(1);
        std::string output = IccOperatorRule::CreateFromTLV(tlv, rules) ? "ok" : "reject";
        for (const auto &rule : rules) {
            std::string certificate;
            std::string package;
            rule.GetCertificate(certificate);
            rule.GetPackageName(package);
            output += " " + certificate + "/" + SimGuard::BehaviorHex(package);
        }
        return output;
    });
}

/**
 * @brief Loads synthetic card responses into the real controller before querying both overloads.
 * @note RIL replies run inline on the initiating thread. Each controller unregisters before the next row.
 */
TEST(LegacyEsimHost, CarrierPrivileges)
{
    using Caller = SimGuard::PrivilegeCaller;
    auto ril = std::make_shared<StrictMock<MockTelRilManager>>();
    EXPECT_CALL(*ril, RegisterCoreNotify(0, _, _, _)).Times(2).WillRepeatedly(testing::Return(0));
    EXPECT_CALL(*ril, UnRegisterCoreNotify(0, _, _)).Times(2).WillRepeatedly(testing::Return(0));
    auto state = std::make_shared<SimStateManager>(ril);
    state->Init(0);
    SimGuard::ExerciseCarrierPrivileges(SimGuard::BehaviorSide::Legacy,
        [&](const std::string &tlv, Caller caller, const std::string &hash, const std::string &package) {
            const bool available = caller == Caller::CALLER || caller == Caller::DEFAULT_CALLER;
            state->SetSimState(available ? SimState::SIM_STATE_READY : SimState::SIM_STATE_NOT_PRESENT);
            auto controller = std::make_shared<IccOperatorPrivilegeController>(ril, state);
            if (available) {
                EXPECT_CALL(*ril, SimOpenLogicalChannel(0, "A00000015141434C00", 0x40, _))
                    .WillOnce([](int32_t, const std::string &, int32_t, const InnerEvent::Pointer &event) {
                        auto channel = std::make_shared<OpenLogicalChannelResponse>();
                        channel->channelId = 7;
                        event->GetOwner()->ProcessEvent(InnerEvent::Get(event->GetInnerEventId(), channel));
                        return TELEPHONY_ERR_SUCCESS;
                    });
                EXPECT_CALL(*ril, SimTransmitApduLogicalChannel(0, _, _))
                    .WillOnce([tlv](int32_t, const ApduSimIORequestInfo &apdu, const InnerEvent::Pointer &event) {
                        EXPECT_EQ(apdu.channelId, 7);
                        auto reply = std::make_shared<IccIoResultInfo>();
                        reply->response = tlv;
                        event->GetOwner()->ProcessEvent(InnerEvent::Get(event->GetInnerEventId(), reply));
                        return TELEPHONY_ERR_SUCCESS;
                    });
                EXPECT_CALL(*ril, SimCloseLogicalChannel(0, 7, _))
                    .WillOnce([](int32_t, int32_t, const InnerEvent::Pointer &event) {
                        event->GetOwner()->ProcessEvent(InnerEvent::Get(event->GetInnerEventId()));
                        return TELEPHONY_ERR_SUCCESS;
                    });
            }
            controller->Init(0);
            const bool useDefault = caller == Caller::DEFAULT_CALLER || caller == Caller::ABSENT_DEFAULT;
            bool granted = true;
            auto code = useDefault ? controller->HasOperatorPrivileges(granted) :
                controller->HasOperatorPrivileges(hash, package, granted);
            bool initiallyDenied = false;
            EXPECT_EQ(useDefault ? controller->HasOperatorPrivileges(initiallyDenied) :
                controller->HasOperatorPrivileges(hash, package, initiallyDenied), code);
            EXPECT_EQ(initiallyDenied, granted);
            state->UnRegisterCoreNotify(controller, RadioEvent::RADIO_SIM_STATE_CHANGE);
            EXPECT_EQ(code, available ? TELEPHONY_ERR_SUCCESS : TELEPHONY_ERR_NO_SIM_CARD);
            return std::string(code == TELEPHONY_ERR_SUCCESS ? "ok/" : "no-card/") + std::to_string(granted);
        });
    EXPECT_TRUE(state->Shutdown());
}
} // namespace

#include "../shared/esim_local_compatibility_scenario.h"
#include "radio_event.h"

namespace {
/** @brief Exercises the enabled manager and drains each real observer queue before comparing the next input. */
TEST(LegacyEsimHost, LocalProfileEvents)
{
    /** @brief A marker on the same queue observes all earlier deliveries, including unexpected duplicates. */
    struct RecordingProfileHandler final : TelEventHandler {
        std::string simEvents_;
        /** @brief Owns an independent queue until StopEvents joins the last marker. */
        RecordingProfileHandler() : TelEventHandler("esim-profile") {}

        /** @brief Records callbacks in dispatch order. Only this queue touches the accumulated text.
         * @param[in] event Real observer notification or a test marker carrying the result promise.
         */
        void ProcessEvent(const InnerEvent::Pointer &event) override
        {
            if (event->GetInnerEventId() == 9000) {
                event->GetSharedObject<std::promise<std::string>>()->set_value(std::exchange(simEvents_, ""));
                return;
            }
            simEvents_ += std::to_string(event->GetInnerEventId()) + "=" + std::to_string(event->GetParam());
        }

        /** @brief Waits for an ordered marker without assuming any worker latency.
         * @return All events since the last marker or a distinct failure string.
         */
        std::string TakeEvents()
        {
            auto marker = std::make_shared<std::promise<std::string>>();
            auto result = marker->get_future();
            if (!SendEvent(9000, marker) || result.wait_for(std::chrono::seconds(3)) != std::future_status::ready) {
                return "queue failure";
            }
            return result.get();
        }
    };
    StrictMock<SimHost::MockParameterService> parameters;
    SimHost::ScopedParameterService scope(parameters);
    EXPECT_CALL(parameters, Read(_, _, _, _)).WillRepeatedly(
        [](const char *key, const char *, char *value, unsigned int size) {
            if (std::string(key) == TEL_ESIM_SUPPORT) {
                return SimHost::CopyParameterValue("3B9F96803F47A28031E073FE211B6759868828681011C4", value, size);
            }
            return SimHost::CopyParameterValue(std::string(key) == "sim.host.esim.supported.0" ?
                "true" : "false", value, size);
        });
    auto ril = std::make_shared<StrictMock<MockTelRilManager>>();
    EXPECT_CALL(*ril, SimOpenLogicalChannel(0, ISDR_AID, -1, _))
        .WillOnce([](int32_t, const std::string &, int32_t, const InnerEvent::Pointer &event) {
            ReplyToOpen(event->GetOwner(), 0);
            return TELEPHONY_ERR_SUCCESS;
        });
    StrictMock<PrimarySlotHost::ExternalIdentity> identity;
    PrimarySlotHost::IdentityScope binding(identity);
    int writes = 0;
    EXPECT_CALL(identity, WriteParameter(USER_PREFER_PRIMARY_SLOT, "true"))
        .WillOnce([&writes](const auto &, const auto &) { ++writes; return -1; });
    auto presence = std::make_shared<StrictMock<PrimarySlotHost::ManagerSeam>>();
    EXPECT_CALL(*presence, HasSimCard(_, _)).Times(3).WillRepeatedly([](int32_t slot, bool &present) {
        present = slot == 0;
        return TELEPHONY_ERR_SUCCESS;
    });
    EsimManager manager(ril);
    auto first = std::make_shared<RecordingProfileHandler>();
    auto second = std::make_shared<RecordingProfileHandler>();
    EXPECT_FALSE(manager.OnInit(-1));
    EXPECT_FALSE(manager.OnInit(ESIM_MAX_SLOT_COUNT + 1));
    manager.RegisterCoreNotify(0, first, RADIO_ESIM_ENABLED_PROFILE_NUM);
    manager.PublishEsimProfileChange(0, RADIO_ESIM_ENABLED_PROFILE_NUM, 11);
    ASSERT_TRUE(manager.OnInit(1));
    CoreManagerInner::GetInstance().OnInit(nullptr, presence, nullptr);
    // All manager calls are synchronous. Only the handler queues outlive an individual row.
    SimGuard::ExerciseEsimLocal(SimGuard::BehaviorSide::Legacy, [&](const SimGuard::EsimLocalTestScenario &row) {
        const auto &operation = row.simOperation_;
        const auto slot = row.simSlot_;
        auto handler = row.simObserver_ < 0 ? nullptr : (row.simObserver_ == 0 ? first : second);
        std::string result;
        if (operation == "add") {
            manager.RegisterCoreNotify(slot, handler, row.simWhat_);
        } else if (operation == "remove") {
            manager.UnRegisterCoreNotify(slot, handler, row.simWhat_);
        } else if (operation == "send") {
            manager.PublishEsimProfileChange(slot, row.simWhat_, row.simValue_);
        } else if (operation == "support") {
            result = std::to_string(manager.IsSupported(slot));
        } else if (operation == "switch") {
            int32_t code = 77;
            const auto outer = manager.SwitchToProfile(slot, 4, u"1234", /* forceDisableProfile = */ false, code);
            result = std::to_string(outer) + "/" + std::to_string(code) + "/" + std::to_string(writes);
        } else {
            if (operation == "ca") {
                result = std::to_string(manager.SetEsimCaVerifyResult(slot, row.simValue_ != 0)) + "/";
            }
            bool verified = true;
            const auto outer = manager.GetEsimCaVerifyResult(slot, verified);
            result += std::to_string(outer) + "/" + std::to_string(verified);
        }
        return result + first->TakeEvents() + "|" + second->TakeEvents();
    });
    CoreManagerInner::GetInstance().OnInit(nullptr, nullptr, nullptr);
    EXPECT_TRUE(first->StopEvents());
    EXPECT_TRUE(second->StopEvents());
}
} // namespace

#include <map>
#include <sstream>

namespace {
/**
 * @brief Drives the real controller through one ordered sequence of SIM notifications and RIL callbacks.
 * @note The local lambdas borrow only this test's state. Delivery is synchronous, including the first notification.
 * The longer body keeps the entire wire trace and observer lifetime inside the authorized isolated test.
 */
TEST(LegacyEsimHost, AramLifecycle)
{
    using Controller = IccOperatorPrivilegeController;
    using State = SimState;
    auto ril = std::make_shared<StrictMock<MockTelRilManager>>();
    EXPECT_CALL(*ril, RegisterCoreNotify(0, _, _, _)).Times(2).WillRepeatedly(testing::Return(0));
    EXPECT_CALL(*ril, UnRegisterCoreNotify(0, _, _)).Times(2).WillRepeatedly(testing::Return(0));
    auto state = std::make_shared<SimStateManager>(ril);
    state->Init(0);
    state->SetSimState(State::SIM_STATE_UNKNOWN);
    auto controller = std::make_shared<Controller>(ril, state);
    std::shared_ptr<OHOS::AppExecFwk::EventHandler> receiver = controller;
    std::string wire;
    EXPECT_CALL(*ril, SimOpenLogicalChannel(0, "A00000015141434C00", 0x40, _))
        .WillRepeatedly([&](int32_t, const std::string &, int32_t, const InnerEvent::Pointer &event) {
            EXPECT_EQ(event->GetOwner(), receiver);
            EXPECT_EQ(event->GetInnerEventId(), Controller::MSG_OPEN_LOGICAL_CHANNEL_DONE);
            wire += 'O';
            return TELEPHONY_ERR_SUCCESS;
        });
    EXPECT_CALL(*ril, SimTransmitApduLogicalChannel(0, _, _))
        .WillRepeatedly([&](int32_t, const ApduSimIORequestInfo &apdu, const InnerEvent::Pointer &event) {
            EXPECT_EQ(event->GetOwner(), receiver);
            EXPECT_EQ(event->GetInnerEventId(), Controller::MSG_TRANSMIT_LOGICAL_CHANNEL_DONE);
            EXPECT_EQ(apdu.channelId, 7);
            EXPECT_EQ(apdu.type, 0x80);
            EXPECT_EQ(apdu.instruction, 0xCA);
            EXPECT_EQ(apdu.p1, 0xFF);
            EXPECT_EQ(apdu.p2, !wire.empty() && wire.back() == 'T' ? 0x60 : 0x40);
            EXPECT_EQ(apdu.p3, 0);
            EXPECT_TRUE(apdu.data.empty());
            wire += 'T';
            return TELEPHONY_ERR_SUCCESS;
        });
    EXPECT_CALL(*ril, SimCloseLogicalChannel(0, 7, _))
        .WillRepeatedly([&](int32_t, int32_t, const InnerEvent::Pointer &event) {
            EXPECT_EQ(event->GetOwner(), receiver);
            EXPECT_EQ(event->GetInnerEventId(), Controller::MSG_CLOSE_LOGICAL_CHANNEL_DONE);
            wire += 'C';
            return TELEPHONY_ERR_SUCCESS;
        });
    controller->Init(0);
    auto notify = [&](State next) {
        state->SetSimState(next);
        receiver->ProcessEvent(InnerEvent::Get(RadioEvent::RADIO_SIM_STATE_CHANGE));
    };
    auto deliver = [&](const std::string &input) {
        if (input == "no-open-payload") {
            receiver->ProcessEvent(InnerEvent::Get(Controller::MSG_OPEN_LOGICAL_CHANNEL_DONE));
        } else if (input.find("open=") == 0) {
            auto opened = std::make_shared<OpenLogicalChannelResponse>();
            opened->channelId = input == "open=-1" ? -1 : (input == "open=0" ? 0 : 7);
            receiver->ProcessEvent(InnerEvent::Get(Controller::MSG_OPEN_LOGICAL_CHANNEL_DONE, opened));
        } else if (input == "no-payload") {
            receiver->ProcessEvent(InnerEvent::Get(Controller::MSG_TRANSMIT_LOGICAL_CHANNEL_DONE));
        } else {
            auto reply = std::make_shared<IccIoResultInfo>();
            reply->sw1 = 0x6A;
            reply->response = input == "default-rule" ?
                "E21DE116C114ABCD92CBB156B280FA4E1429A6ECEEB6E5C1BFE4E303DB0101" : input;
            receiver->ProcessEvent(InnerEvent::Get(Controller::MSG_TRANSMIT_LOGICAL_CHANNEL_DONE, reply));
        }
    };
    const std::map<std::string, State> states {
        {"unknown", State::SIM_STATE_UNKNOWN}, {"absent", State::SIM_STATE_NOT_PRESENT},
        {"not-ready", State::SIM_STATE_NOT_READY}, {"ready", State::SIM_STATE_READY},
        {"loaded", State::SIM_STATE_LOADED}, {"locked", State::SIM_STATE_LOCKED}
    };
    SimGuard::BehaviorTrace trace(SimGuard::BehaviorSide::Legacy);
    auto check = [&](const char *id, const std::string &sequence, const char *expected) {
        wire.clear();
        std::istringstream events(sequence);
        std::string input;
        while (std::getline(events, input, ',')) {
            const auto it = states.find(input);
            if (it != states.end()) {
                notify(it->second);
            } else if (input != "wait") {
                deliver(input);
            }
        }
        bool granted = true;
        const auto start = std::chrono::steady_clock::now();
        const auto code = controller->HasOperatorPrivileges(granted);
        if (sequence.find("wait") != std::string::npos) {
            EXPECT_GE(std::chrono::steady_clock::now() - start, std::chrono::seconds(6));
        }
        EXPECT_TRUE(code == TELEPHONY_ERR_SUCCESS || code == TELEPHONY_ERR_NO_SIM_CARD);
        trace.Check("AramLifecycle", id, sequence, expected,
            wire + (code == TELEPHONY_ERR_SUCCESS ? "/ok/" : "/absent/") + std::to_string(granted));
        // Delay the close acknowledgment through the query and any reentrant state event.
        if (wire.find('C') != std::string::npos) {
            receiver->ProcessEvent(InnerEvent::Get(Controller::MSG_CLOSE_LOGICAL_CHANNEL_DONE));
        }
    };
    check("reentry", "ready,loaded,open=7,FF40,1F,default-rule,ready", "OTTTC/ok/1");
    check("locked", "locked", "/ok/1");
    check("removed", "absent", "/absent/0");
    check("bad-header", "loaded,open=7,FFFF00", "OTC/ok/0");
    check("missing", "ready,open=7,no-payload", "OTC/ok/0");
    check("early-end", "ready,open=7,FF400C", "OTC/ok/0");
    check("unknown", "unknown", "/absent/0");
    check("negative", "ready,open=-1,ready,open=7,FF40,1F,default-rule", "OOTTTC/ok/1");
    check("unready", "not-ready", "/absent/0");
    check("zero", "ready,open=0,loaded,absent", "O/absent/0");
    check("null", "ready,no-open-payload,ready,wait", "O/ok/0");
    trace.Publish(0, 0xfd58beb7fd981bbULL);
    state->UnRegisterCoreNotify(controller, RadioEvent::RADIO_SIM_STATE_CHANGE);
    EXPECT_TRUE(state->Shutdown());
}
} // namespace

namespace {
/** @brief Proves that an expired failed selection causes one state reread without a second query wait. */
TEST(LegacyEsimHost, AramRetryAfterDeadline)
{
    auto ril = std::make_shared<StrictMock<MockTelRilManager>>();
    EXPECT_CALL(*ril, RegisterCoreNotify(0, _, _, _)).Times(2).WillRepeatedly(testing::Return(0));
    EXPECT_CALL(*ril, UnRegisterCoreNotify(0, _, _)).Times(2).WillRepeatedly(testing::Return(0));
    auto state = std::make_shared<SimStateManager>(ril);
    state->Init(0);
    state->SetSimState(SimState::SIM_STATE_READY);
    auto controller = std::make_shared<IccOperatorPrivilegeController>(ril, state);
    EXPECT_CALL(*ril, SimOpenLogicalChannel(0, "A00000015141434C00", 0x40, _)).Times(2)
        .WillRepeatedly([](int32_t, const std::string &, int32_t, const InnerEvent::Pointer &event) {
            auto rejected = std::make_shared<OpenLogicalChannelResponse>();
            rejected->channelId = 0;
            event->GetOwner()->ProcessEvent(InnerEvent::Get(event->GetInnerEventId(), rejected));
            return TELEPHONY_ERR_SUCCESS;
        });
    controller->Init(0);
    // The private Legacy clock has no seam. Six whole seconds of query waiting cross the reopen threshold.
    std::this_thread::sleep_for(std::chrono::seconds(10));
    bool granted = true;
    const auto start = std::chrono::steady_clock::now();
    EXPECT_EQ(controller->HasOperatorPrivileges(granted), TELEPHONY_ERR_SUCCESS);
    EXPECT_FALSE(granted);
    const auto elapsed = std::chrono::steady_clock::now() - start;
    EXPECT_GE(elapsed, std::chrono::seconds(6));
    EXPECT_LT(elapsed, std::chrono::seconds(12));
    state->UnRegisterCoreNotify(controller, RadioEvent::RADIO_SIM_STATE_CHANGE);
    EXPECT_TRUE(state->Shutdown());
}
} // namespace

namespace {
/** @brief Compares both real manager files after one successful, one unavailable and one virtual service reply.
 * @note Scoped services outlive the manager. Inline modem rejections end both opens before teardown.
 */
TEST(LegacyEsimHost, ExternalServiceReplies)
{
    StrictMock<SimHost::MockParameterService> parameters;
    SimHost::ScopedParameterService scope(parameters);
    std::string probes;
    EXPECT_CALL(parameters, Read(_, _, _, _)).WillRepeatedly(
        [&probes](const char *key, const char *fallback, char *value, unsigned int size) {
            const std::string name(key);
            if (name.find("sim.host.esim.supported.") == 0) {
                probes += name.back();
                return SimHost::CopyParameterValue(name.back() == '1' ? "false" : "true", value, size);
            }
            return SimHost::CopyParameterValue(fallback, value, size);
        });
    StrictMock<PrimarySlotHost::ExternalIdentity> identity;
    PrimarySlotHost::IdentityScope binding(identity);
    auto ril = std::make_shared<StrictMock<MockTelRilManager>>();
    std::string calls;
    EXPECT_CALL(*ril, SimOpenLogicalChannel(0, ISDR_AID, -1, _)).Times(2).WillRepeatedly(
        [&calls](int32_t, const std::string &, int32_t, const InnerEvent::Pointer &event) {
            calls += "open/";
            ReplyToOpen(event->GetOwner(), 0);
            return TELEPHONY_ERR_SUCCESS;
        });
    EXPECT_CALL(identity, WriteParameter(USER_PREFER_PRIMARY_SLOT, "true"))
        .WillOnce([&calls](const auto &, const auto &) { calls += "prefer/"; return -1; });
    EsimManager manager(ril);
    ASSERT_TRUE(manager.OnInit(3));
    EXPECT_EQ(probes, "012");
    SimGuard::BehaviorTrace trace(SimGuard::BehaviorSide::Legacy);
    // The same sentinel distinguishes early manager rejection from a failed card operation.
    auto check = [&](const char *id, int32_t slot, const char *expected) {
        int32_t code = 77;
        const auto outer = manager.SwitchToProfile(slot, 4, u"1234", /* forceDisableProfile = */ false, code);
        EuiccNotificationList list;
        list.euiccNotification_.push_back({});
        const auto low = manager.ListNotifications(slot, 4, EsimEvent::EVENT_ALL, list);
        trace.Check("EsimExternal", id, "switch/list slot=" + std::to_string(slot) + " port=4", expected,
            std::to_string(outer) + "/" + std::to_string(code) + "/" + std::to_string(low) + "/" +
            std::to_string(list.euiccNotification_.size()) + "/" + std::exchange(calls, ""));
    };
    check("unavailable", 1, "83886087/77/83886087/1/");
    check("virtual", 2, "83886087/77/83886087/1/");
    check("eligible", 0, "0/10002/0/0/open/prefer/open/");
    trace.Publish(0, 0x39a9460ad3073fbfULL);
    EXPECT_EQ(probes, "012");
}
} // namespace

namespace {
/** @brief Observes service-owned start and end around one real failed switch, including invalid withdrawal. */
TEST(LegacyEsimHost, ExternalProfileNotifications)
{
    /** @brief A marker drains the same event queue as the profile posts without timing assumptions. */
    struct RecordingServiceEvents final : TelEventHandler {
        std::string simPosts_;

        /** @brief Creates a queue joined by the test after the final marker. */
        RecordingServiceEvents() : TelEventHandler("external-profile") {}

        /** @brief Serializes observations on the queue and transfers each batch through a promise.
         * @param[in] event Observer post or test marker holding its own promise until delivery.
         */
        void ProcessEvent(const InnerEvent::Pointer &event) override
        {
            if (event->GetInnerEventId() == 9000) {
                event->GetSharedObject<std::promise<std::string>>()->set_value(std::exchange(simPosts_, ""));
                return;
            }
            simPosts_ += std::to_string(event->GetInnerEventId()) + "/" + std::to_string(event->GetParam());
        }

        /** @brief Waits for all prior posts, including any spurious replays.
         * @return Ordered events since the last marker or an explicit queue error.
         */
        std::string TakePosts()
        {
            auto marker = std::make_shared<std::promise<std::string>>();
            auto posts = marker->get_future();
            if (!SendEvent(9000, marker) || posts.wait_for(std::chrono::seconds(3)) != std::future_status::ready) {
                return "queue failure";
            }
            return posts.get();
        }
    };
    StrictMock<SimHost::MockParameterService> parameters;
    SimHost::ScopedParameterService scope(parameters);
    EXPECT_CALL(parameters, Read(_, _, _, _)).WillRepeatedly(
        [](const char *key, const char *fallback, char *value, unsigned int size) {
            const bool support = std::string(key) == "sim.host.esim.supported.0";
            return SimHost::CopyParameterValue(support ? "true" : fallback, value, size);
        });
    StrictMock<PrimarySlotHost::ExternalIdentity> identity;
    PrimarySlotHost::IdentityScope binding(identity);
    auto ril = std::make_shared<StrictMock<MockTelRilManager>>();
    EXPECT_CALL(*ril, SimOpenLogicalChannel(0, ISDR_AID, -1, _))
        .WillOnce([](int32_t, const std::string &, int32_t, const InnerEvent::Pointer &event) {
            ReplyToOpen(event->GetOwner(), 0);
            return TELEPHONY_ERR_SUCCESS;
        });
    EXPECT_CALL(identity, WriteParameter(USER_PREFER_PRIMARY_SLOT, "true")).WillOnce(testing::Return(-1));
    EsimManager manager(ril);
    ASSERT_TRUE(manager.OnInit(1));
    auto observer = std::make_shared<RecordingServiceEvents>();
    constexpr int32_t start = RADIO_ESIM_ENABLING_PROFLIE_START;
    constexpr int32_t end = RADIO_ESIM_ENABLING_PROFLIE_END;
    manager.RegisterCoreNotify(0, observer, start);
    manager.RegisterCoreNotify(0, observer, end);
    manager.UnRegisterCoreNotify(-1, observer, end);
    manager.PublishEsimProfileChange(0, start, 51);
    EXPECT_EQ(observer->TakePosts(), "1121/0");
    int32_t code = 77;
    EXPECT_EQ(manager.SwitchToProfile(0, 4, u"1234", /* forceDisableProfile = */ false, code), 0);
    EXPECT_EQ(code, 10002);
    EXPECT_EQ(observer->TakePosts(), "");
    manager.PublishEsimProfileChange(0, end, code);
    EXPECT_EQ(observer->TakePosts(), "1122/0");
    manager.UnRegisterCoreNotify(0, observer, start);
    manager.UnRegisterCoreNotify(0, observer, end);
    manager.PublishEsimProfileChange(0, end, code);
    EXPECT_EQ(observer->TakePosts(), "");
    EXPECT_TRUE(observer->StopEvents());
}
} // namespace
