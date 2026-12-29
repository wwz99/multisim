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

#include <memory>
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
} // namespace
