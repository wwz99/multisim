// SPDX-License-Identifier: Apache-2.0
/** @file Connects the common CMI scenario to the original Legacy card and Provider fixture. */

#include <algorithm>
#include <future>
#include "ims_replacement_test_host.h"
#include "core_manager_inner.h"
#include "hisysevent.h"
#include "primary_environment.h"
#include "sim_replacement_host_lifecycle.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
/** @brief Publishes an initialized Legacy Manager and exposes its real Provider boundary. */
class LegacyImsReplacementTestHost final : public ImsReplacementTestHost {
public:
    /** @brief Releases only after the coordinated Manager publication and Legacy graph have drained. */
    ~LegacyImsReplacementTestHost() override
    {
        if (simEnvironment_) {
            EXPECT_TRUE(Stop());
            EXPECT_TRUE(Release());
        }
    }

    /** @brief Waits for the real Legacy account before installing query-specific Provider expectations. */
    void Start() override
    {
        using testing::_;
        ASSERT_FALSE(simEnvironment_);
        const bool emptyStart = simRolePlatform_ && simRolePlatform_->simStartWithoutAccounts_;
        const bool dualCard = simRolePlatform_ && !emptyStart &&
            RolePlatform().simPrimaryCards_ != PrimaryCardsTestMode::SLOT_ONE_PRESENT;
        const bool secondCardActive =
            !dualCard || RolePlatform().simPrimaryCards_ != PrimaryCardsTestMode::SLOT_ONE_INACTIVE;
        const bool dedicated = simRolePlatform_ && RolePlatform().simPrimaryMode_ == PrimaryRadioTestMode::DEDICATED;
        simEnvironment_ = std::make_unique<Sim028Host::PrimaryEnvironment>(dedicated, simRil_, dualCard);
        if (simRolePlatform_) {
            simEnvironment_->simRow_.simCells_[SimData::SIM_ID] = int64_t(DefaultRoleTestPlatform::SECOND_SIM);
            simEnvironment_->simRow_.simCells_[SimData::IS_ACTIVE] = int64_t(secondCardActive);
            if (!secondCardActive) {
                EXPECT_CALL(*simRil_, SetActiveSim(1, _, 0, _)).WillOnce([](int slot, int, int, const auto &event) {
                    auto response = std::make_shared<RadioResponseInfo>();
                    response->error = ErrType::NONE;
                    Sim028Host::PrimaryEnvironment::Reply(
                        {slot, event->GetOwner(), event->GetInnerEventId()}, response);
                    return TELEPHONY_ERR_SUCCESS;
                });
            }
            if (dualCard) {
                SeedPersistedRoleColumns(simEnvironment_->simRow_, DefaultRoleTestPlatform::SECOND_SIM);
                SeedPersistedRoleColumns(*simEnvironment_->simCompanionRow_, DefaultRoleTestPlatform::FIRST_SIM);
            }
            simEnvironment_->simParametersDb_[DefaultRoleTestPlatform::DATA_PARAMETER] = RolePlatform().simStoredData_;
            simEnvironment_->simBeforeParameterRead_ = [this](const char *key) {
                const std::string_view parameter(key);
                if (parameter == DefaultRoleTestPlatform::DATA_PARAMETER ||
                    (RolePlatform().simPrimaryMode_ && (parameter == DefaultRoleTestPlatform::PRIMARY_PARAMETER ||
                        parameter == DefaultRoleTestPlatform::PRIMARY_ICCID_PARAMETER))) {
                    RolePlatform().Record("parameter_read:" + std::string(parameter));
                }
            };
            if (RolePlatform().simParameterReadResult_ != 0) {
                EXPECT_CALL(simEnvironment_->simParameters_,
                    Read(testing::StrEq(DefaultRoleTestPlatform::DATA_PARAMETER), _, _, _)).WillOnce(
                    [this](auto key, auto, auto, auto) {
                        RolePlatform().Record("parameter_read:" + std::string(key));
                        return RolePlatform().simParameterReadResult_;
                    });
            }
        }
        if (emptyStart) {
            ASSERT_NO_FATAL_FAILURE(StartWithoutAccounts());
        } else {
            ASSERT_TRUE(simEnvironment_->StartLockedCard(
                Sim028Host::PrimaryEnvironment::PublicationOrder::HostLifecycle, secondCardActive));
        }
        ASSERT_EQ(simEnvironment_->simCompanionRow_.has_value(), dualCard);
        EXPECT_CALL(*simEnvironment_->simRil_, SetPrimarySlot(_, _)).Times(0);
        EXPECT_CALL(*simEnvironment_->simRil_, SetRadioProtocol(_, _, _)).Times(0);
        EXPECT_CALL(*simEnvironment_->simRil_, GetRadioProtocol(_, _)).Times(0);
        EXPECT_CALL(*simEnvironment_->simRil_, SetActiveSim(_, _, _, _)).Times(0);
        EXPECT_CALL(*simEnvironment_->simRil_, GetSimIO(_, _, _)).Times(0);
        EXPECT_CALL(*simEnvironment_->simRil_, GetSimStatus(_, _)).Times(0);
        EXPECT_CALL(*simEnvironment_->simRil_, SimStkIsReady(_, _)).Times(0);
        if (simRolePlatform_) {
            ConfigureRoleBoundaries();
            if (RolePlatform().simPrimaryMode_.has_value()) {
                ConfigurePrimaryRadio();
            }
        } else {
            EXPECT_CALL(*simEnvironment_->simProvider_, Update(_, _, _)).Times(0);
            EXPECT_CALL(simEnvironment_->simIdentity_, WriteParameter(_, _)).Times(0);
            EXPECT_CALL(simEnvironment_->simServices_, Publish(_, _)).Times(0);
        }
        EXPECT_CALL(*simEnvironment_->simProvider_, Query(_, _, _, _)).WillRepeatedly(
            [this](auto &uri, const auto &where, const auto &columns, auto *)
                -> std::shared_ptr<OHOS::DataShare::DataShareResultSet> {
                EXPECT_EQ(uri.ToString(), "datashare:///com.ohos.simability/sim/sim_info");
                EXPECT_TRUE(columns.empty());
                EXPECT_EQ(where.Requests().size(), 1u);
                if (where.Requests().size() != 1u) {
                    return nullptr;
                }
                const auto &predicate = where.Requests().front();
                EXPECT_EQ(predicate.kind, "EqualTo");
                EXPECT_EQ(predicate.field, SimData::ICC_ID);
                const auto [mode, value] =
                    AcceptProviderRead(Sim028Host::ProviderRow::Text(predicate.value.value));
                using Mode = SimGuard::ImsReadMode;
                if (mode == Mode::Failure) {
                    return nullptr;
                }
                if (mode == Mode::NoRow) {
                    return std::make_shared<OHOS::DataShare::DataShareResultSet>(
                        std::vector<std::string> {}, std::vector<OHOS::DataShare::DataShareResultSet::Row> {});
                }
                simEnvironment_->simRow_.simCells_[SimData::IMS_SWITCH] = int64_t(value);
                return simEnvironment_->simRow_.Query(where);
            });
        ++simGeneration_;
        simDrained_ = false;
        ASSERT_TRUE(simLifecycle_.Publish(simEnvironment_->simManager_, simRil_, &simEnvironment_->simCore_));
    }

    /** @see ImsReplacementTestHost::SetPrimaryThroughCore */
    int32_t SetPrimaryThroughCore(int32_t slot) override
    {
        simEnvironment_->Permit();
        return WithPrimaryDiagnostics([&] { return simEnvironment_->simCore_.SetPrimarySlotId(slot); });
    }

    /** @see ImsReplacementTestHost::ReadPrimaryCardFacts */
    std::pair<bool, bool> ReadPrimaryCardFacts(int32_t slot) override
    {
        bool present = false;
        EXPECT_EQ(simEnvironment_->simManager_->HasSimCard(slot, present), TELEPHONY_ERR_SUCCESS);
        return {present, simEnvironment_->simManager_->IsSimActive(slot)};
    }

    /** @see ImsReplacementTestHost::VerifyProtocolRefresh */
    void VerifyProtocolRefresh() override
    {
        using Environment = Sim028Host::PrimaryEnvironment;
        ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(std::chrono::seconds(5)));
        ASSERT_EQ(simStatusReads_.size(), 3u);
        for (const auto &read : simStatusReads_) {
            if (read.simSlot_ == 1) {
                auto failure = std::make_shared<RadioResponseInfo>();
                failure->error = ErrType::ERR_GENERIC_FAILURE;
                Environment::Reply(read, failure);
            } else {
                Environment::Reply(read, Environment::CardStatus(read.simSlot_, true));
            }
        }
        ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(std::chrono::seconds(5)));
        SimState state {};
        EXPECT_EQ(simEnvironment_->simManager_->GetSimState(0, state), TELEPHONY_ERR_SUCCESS);
        EXPECT_EQ(state, SimState::SIM_STATE_LOCKED);
        EXPECT_EQ(RolePlatform().simStoredPrimary_, "1");
        EXPECT_EQ(RolePlatform().simStoredData_, "1");
    }

    /** @see ImsReplacementTestHost::LosePrimaryCardBinding */
    bool LosePrimaryCardBinding() override
    {
        using Environment = Sim028Host::PrimaryEnvironment;
        ConfigureCardRemovalBoundaries();
        EXPECT_CALL(*simRil_, GetSimStatus(1, testing::_)).WillOnce([](int slot, const auto &event) {
            auto status = Environment::CardStatus(slot);
            status->simState = ICC_CARD_ABSENT;
            status->iccid.clear();
            Environment::Reply({slot, event->GetOwner(), event->GetInnerEventId()}, status);
            return 0;
        });
        std::shared_ptr<AppExecFwk::EventHandler> receiver;
        {
            std::lock_guard<std::mutex> lock(simEnvironment_->simMutex_);
            receiver = simEnvironment_->simNotifications_.at({1, RADIO_SIM_STATE_CHANGE}).lock();
        }
        const auto handler = std::dynamic_pointer_cast<TelEventHandler>(receiver);
        return handler && handler->SendEvent(RADIO_SIM_STATE_CHANGE) &&
            SimHost::AwaitSchedulerReadyIdle(std::chrono::seconds(5)) && !ReadPrimaryCardFacts(1).first;
    }

    /**
     * @brief Holds both original device responses for a Legacy automatic and user overlap.
     * @param[in] check Captures the two original CHECK replies as one continuation.
     * @param[in] dedicated Captures the original dedicated reply as one continuation.
     * @param[in] rejectUpdate Whether the device rejects both C1 UPDATE members.
     */
    void HoldOverlappingPrimaryReplies(std::promise<std::function<void()>> &check,
        std::promise<std::function<void()>> &dedicated, bool rejectUpdate)
    {
        simHoldPrimaryCheck_ = [&check](auto deliver) { check.set_value(std::move(deliver)); };
        simHoldPrimaryDedicated_ = [&dedicated](auto deliver) { dedicated.set_value(std::move(deliver)); };
        simRejectProtocolUpdate_ = rejectUpdate;
        ConfigurePrimaryProtocol();
    }

    /** @see ImsReplacementTestHost::TryDrainPrimaryConsumer */
    bool TryDrainPrimaryConsumer() override
    {
        return simLifecycle_.CloseAndWait(std::chrono::milliseconds::zero());
    }

    /** @see ImsReplacementTestHost::SetPrimaryOnClosedCore */
    int32_t SetPrimaryOnClosedCore() override
    {
        return simEnvironment_->simCore_.SetPrimarySlotId(1);
    }

    /** @see ImsReplacementTestHost::SetAutomaticPrimary */
    int32_t SetAutomaticPrimary(int32_t slot) override
    {
        return InvokeDefaultRole([slot](auto &cmi) { return cmi.SetPrimarySlotId(slot, /* isUserSet = */ false); });
    }

    /** @see ImsReplacementTestHost::ReadPrimarySlot */
    int32_t ReadPrimarySlot() override
    {
        int32_t slot = -1;
        EXPECT_EQ(simEnvironment_->simCore_.GetPrimarySlotId(slot), TELEPHONY_ERR_SUCCESS);
        return slot;
    }

    /** @see ImsReplacementTestHost::InvokeDefaultRole */
    int32_t InvokeDefaultRole(const std::function<int32_t(CoreManagerInner &)> &invoke) override
    {
        Sim028Host::ObserveCallingThreadDiagnostics([this](const auto &name) {
            RolePlatform().Record(name);
        });
        const auto result = ImsReplacementTestHost::InvokeDefaultRole(invoke);
        Sim028Host::ObserveCallingThreadDiagnostics({});
        return result;
    }

    /** @brief Closes the published Legacy Manager before the common closed-entry query. */
    bool Stop() override
    {
        std::lock_guard<std::mutex> lock(simStopMutex_);
        if (!simEnvironment_ || !simLifecycle_.Published()) {
            return false;
        }
        if (!simLifecycle_.CloseAndWait(std::chrono::seconds(15))) {
            return false;
        }
        if (!simDrained_) {
            simDrained_ = simEnvironment_->simManager_->Stop();
        }
        return simDrained_;
    }

    /** @brief Revokes the CMI/Core publication before the Legacy environment releases the graph. */
    bool Release() override
    {
        if (!simEnvironment_) {
            return true;
        }
        if (!simDrained_) {
            return false;
        }
        if (!simLifecycle_.Revoke()) {
            return false;
        }
        simPreviousManager_ = simEnvironment_->simManager_;
        simEnvironment_.reset();
        return simPreviousManager_.expired();
    }

    /** @brief The Legacy mock expectations reject side effects while the queries run. */
    void ExpectReadOnly() override {}

    /** @brief Selects the original empty-ICCID Provider behavior. */
    bool UsesTargetBindingPolicy() const override { return false; }
    /** @brief Reports the active Legacy Manager without owning it. */
    std::weak_ptr<ISimManager> ManagerLifetime() const override
    {
        return simEnvironment_ ? std::weak_ptr<ISimManager>(simEnvironment_->simManager_) :
            std::weak_ptr<ISimManager> {};
    }
    /** @brief Returns this Host's monotonic backend generation. */
    uint64_t InstanceGeneration() const override { return simGeneration_; }
    /** @brief Confirms that the prior Legacy manager and its graph were released. */
    bool PreviousInstanceExpired() const override { return simPreviousManager_.expired(); }
    /** @brief Confirms that the Host still owns the shared RIL after SIM graph release. */
    bool SharedExternalResourceAlive() const override { return simRil_ != nullptr; }
    /** @brief Returns the stable Host-owned Legacy RIL object identity. */
    uintptr_t SharedExternalResourceIdentity() const override
    {
        return reinterpret_cast<uintptr_t>(simRil_.get());
    }
    /** @brief Rejects stale release using the previous CMI publication generation. */
    bool PreviousGenerationCannotRevoke() const override
    {
        return simLifecycle_.PreviousPublicationCannotRevoke(simLifecycle_.Manager());
    }
    /** @brief Exposes the CMI close milestone without releasing the Legacy graph. */
    bool WaitForAdmissionClosed(std::chrono::milliseconds timeout) override
    {
        return simLifecycle_.WaitForClose(timeout);
    }
    /** @brief Reports the common Host-only consumer readiness state. */
    bool ConsumerReady() const override { return simLifecycle_.Ready(); }

private:
    /** @brief Accepts the actual independent SIM removal effects while the Core preference call remains open. */
    void ConfigureCardRemovalBoundaries()
    {
        using testing::_;
        constexpr auto accountUri = "datashare:///com.ohos.simability/sim/sim_info";
        const auto accountTable = testing::Truly([accountUri](const auto &uri) {
            return uri.ToString() == accountUri;
        });
        EXPECT_CALL(*simEnvironment_->simProvider_, Update(accountTable, _, _)).WillOnce(
            [this](auto &, const auto &where, const auto &values) {
                std::lock_guard<std::mutex> lock(simEnvironment_->simMutex_);
                EXPECT_TRUE(simEnvironment_->simRow_.Matches(where));
                EXPECT_FALSE(simEnvironment_->simCompanionRow_->Matches(where));
                EXPECT_EQ(Sim028Host::ProviderRow::Text(values.valuesMap.at(SimData::SLOT_INDEX)), "-1");
                for (const auto &[column, value] : values.valuesMap) {
                    simEnvironment_->simRow_.simCells_[column] = value;
                }
                return 0;
            });
        EXPECT_CALL(*simEnvironment_->simProvider_, Query(accountTable, _, _, _)).Times(2).WillRepeatedly(
            [this](auto &, const auto &where, const auto &, auto *) {
                std::lock_guard<std::mutex> lock(simEnvironment_->simMutex_);
                return simEnvironment_->simRow_.Query(where, &*simEnvironment_->simCompanionRow_);
            });
        EXPECT_CALL(simEnvironment_->simIdentity_, WriteParameter("telephony.sim.opkey1", "-1"))
            .WillOnce(testing::Return(0));
        EXPECT_CALL(simEnvironment_->simServices_, Publish(testing::Truly([](const auto &event) {
            return event.GetWant().GetAction() == OHOS::EventFwk::CommonEventSupport::COMMON_EVENT_SIM_STATE_CHANGED;
        }), _)).WillOnce([](const auto &event, const auto &) {
            EXPECT_EQ(event.GetCode(), 2);
            return true;
        });
    }

    /**
     * @brief Supplies this account's persisted Provider columns when the Legacy Controller reloads.
     * @param[in,out] row Real account row returned by the controlled Provider.
     * @param[in] simId Persisted account identity the role flags can refer to.
     */
    void SeedPersistedRoleColumns(Sim028Host::ProviderRow &row, int32_t simId)
    {
        row.simCells_[SimData::IS_VOICE_CARD] = int64_t(RolePlatform().simStoredVoice_ == simId);
        row.simCells_[SimData::IS_MESSAGE_CARD] = int64_t(RolePlatform().simStoredSms_ == simId);
    }

    /** @brief Runs original Manager initialization with absent-card replies and an empty Provider. */
    void StartWithoutAccounts()
    {
        using testing::_;
        EXPECT_CALL(*simRil_, GetSimStatus(_, _)).WillRepeatedly([](int slot, const auto &event) {
            auto response = Sim028Host::PrimaryEnvironment::CardStatus(slot, false);
            response->simState = ICC_CARD_ABSENT;
            response->iccid.clear();
            Sim028Host::PrimaryEnvironment::Reply(
                {slot, event->GetOwner(), event->GetInnerEventId(), 0, event->GetParam()}, response);
            return TELEPHONY_ERR_SUCCESS;
        });
        EXPECT_CALL(*simEnvironment_->simProvider_, Query(_, _, _, _)).WillRepeatedly(
            [](auto &, auto &, auto &, auto *) {
                return std::make_shared<OHOS::DataShare::DataShareResultSet>(
                    std::vector<std::string> {}, std::vector<OHOS::DataShare::DataShareResultSet::Row> {});
            });
        simEnvironment_->simCmiPublicationManagedByHost_ = true;
        simEnvironment_->simManager_ = std::make_shared<SimManager>(simRil_);
        ASSERT_TRUE(simEnvironment_->simManager_->OnInit(SIM_SLOT_COUNT_MD + 1));
        ffrt::wait();
        ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(std::chrono::seconds(5)));
        for (int slot : {0, 1, 2}) {
            // Legacy leaves the out parameter untouched when the card is absent.
            bool present = false;
            EXPECT_EQ(simEnvironment_->simManager_->HasSimCard(slot, present), TELEPHONY_ERR_SUCCESS);
            EXPECT_FALSE(present);
        }
    }

    /** @brief Routes only the real Legacy platform calls to the shared role Scenario's recorders. */
    /**
     * @brief Captures the actual calling thread's Registry and behavior reporting calls.
     * @param[in] invoke Immediate call into the selected original entry.
     * @return Original return code.
     */
    int32_t WithPrimaryDiagnostics(const std::function<int32_t()> &invoke)
    {
        Sim028Host::ObserveCallingThreadDiagnostics([this](const auto &name) { RolePlatform().Record(name); });
        const auto result = invoke();
        Sim028Host::ObserveCallingThreadDiagnostics({});
        return result;
    }

    /** @brief Responds to the original dedicated RIL request at the existing Host device boundary. */
    void ConfigurePrimaryRadio()
    {
        if (RolePlatform().simPrimaryMode_ == PrimaryRadioTestMode::PROTOCOL) {
            ConfigurePrimaryProtocol();
        }
        if (RolePlatform().simPrimaryMode_ != PrimaryRadioTestMode::DEDICATED) {
            return;
        }
        using testing::_;
        EXPECT_CALL(*simRil_, SetPrimarySlot(_, _)).WillRepeatedly([this](int slot, const auto &event) {
            EXPECT_EQ(event->GetInnerEventId(), RADIO_SIM_SET_PRIMARY_SLOT);
            RolePlatform().Record("radio:" + std::to_string(slot));
            if (RolePlatform().simBeforePrimaryRadioReply_) {
                RolePlatform().simBeforePrimaryRadioReply_();
            }
            auto response = std::make_shared<RadioResponseInfo>();
            response->error = RolePlatform().simRejectPrimaryRadio_ ? ErrType::ERR_GENERIC_FAILURE : ErrType::NONE;
            const Sim028Host::PrimaryEnvironment::Pending original {slot, event->GetOwner(), event->GetInnerEventId()};
            auto deliver = [this, original, response] {
                RolePlatform().Record("reply:" + std::to_string(response->error == ErrType::NONE));
                Sim028Host::PrimaryEnvironment::Reply(original, response);
            };
            if (simHoldPrimaryDedicated_) {
                simHoldPrimaryDedicated_(std::move(deliver));
            } else {
                deliver();
            }
            return 0;
        });
    }

    /** @brief Installs the original CHECK, UPDATE notification, and COMPLETE device replies. */
    void ConfigurePrimaryProtocol()
    {
        using testing::_;
        using Environment = Sim028Host::PrimaryEnvironment;
        const bool expectRetry = simRejectProtocolUpdate_;
        // Preserve the real receiver and sequence for delivery after the Core caller returns.
        for (const auto slot : {0, 1, 2}) {
            EXPECT_CALL(*simRil_, GetSimStatus(slot, _)).Times(expectRetry ? 2 : 1)
                .WillRepeatedly([this](int position, const auto &event) {
                    simStatusReads_.push_back({position, event->GetOwner(), event->GetInnerEventId(), 0,
                        event->GetParam()});
                    return TELEPHONY_ERR_SUCCESS;
                });
        }
        const auto failFileRead = [](int slot, const auto &info, const auto &event) {
            EXPECT_EQ(info.command, 0xc0);
            auto request = event->template GetUniqueObject<IccToRilMsg>();
            if (!request) {
                ADD_FAILURE() << "Missing original EF request";
                return TELEPHONY_ERR_LOCAL_PTR_NULL;
            }
            auto response = std::make_shared<IccFromRilMsg>(request->controlHolder);
            auto error = std::make_shared<RadioResponseInfo>();
            error->error = ErrType::ERR_GENERIC_FAILURE;
            response->fileData.exception = error;
            Environment::Reply({slot, event->GetOwner(), event->GetInnerEventId()}, response);
            return TELEPHONY_ERR_SUCCESS;
        };
        const auto phonebookFile = testing::Field(&SimIoRequestInfo::fileId,
            testing::AnyOf(ELEMENTARY_FILE_PBR, ELEMENTARY_FILE_ADN));
        EXPECT_CALL(*simRil_, GetSimIO(testing::AnyOf(0, 1), phonebookFile, _))
            .Times(testing::Between(2, expectRetry ? 8 : 4)).WillRepeatedly(failFileRead);
        if (expectRetry) {
            // A timed C1 retry leaves the original delayed locked-card file reads time to finish.
            const auto bootstrapFile = testing::Field(&SimIoRequestInfo::fileId,
                testing::AnyOf(ELEMENTARY_FILE_ICCID, ELEMENTARY_FILE_LI));
            EXPECT_CALL(*simRil_, GetSimIO(testing::AnyOf(0, 1), bootstrapFile, _))
                .Times(testing::AtMost(4)).WillRepeatedly(failFileRead);
        }
        EXPECT_CALL(*simRil_, SetRadioProtocol(_, _, _)).Times(expectRetry ? 12 : 6).WillRepeatedly(
            [this](int slot, RadioProtocol protocol, const auto &event) {
                auto &replies = simProtocolReplies_;
                const int phase = static_cast<int>(protocol.phase);
                RolePlatform().RecordProtocolCommand(phase, slot, protocol.modemId, protocol.technology,
                    protocol.status == RadioProtocolStatus::RADIO_PROTOCOL_STATUS_SUCCESS);
                Environment::Pending pending {slot, event->GetOwner(), event->GetInnerEventId()};
                if (protocol.phase == RadioProtocolPhase::RADIO_PROTOCOL_PHASE_UPDATE) {
                    std::lock_guard<std::mutex> lock(simEnvironment_->simMutex_);
                    pending = {slot, simEnvironment_->simNotifications_.at({slot, RADIO_SIM_RADIO_PROTOCOL_NOTIFY}),
                        RADIO_SIM_RADIO_PROTOCOL_NOTIFY};
                    protocol.phase = RadioProtocolPhase::RADIO_PROTOCOL_PHASE_NOTIFY;
                    protocol.status = simRejectProtocolUpdate_ ? RadioProtocolStatus::RADIO_PROTOCOL_STATUS_FAIL :
                        RadioProtocolStatus::RADIO_PROTOCOL_STATUS_SUCCESS;
                }
                replies.emplace_back(pending, protocol);
                if (replies.size() != 2) {
                    return 0;
                }
                decltype(simProtocolReplies_) completedRound;
                completedRound.swap(replies);
                if (phase == static_cast<int>(RadioProtocolPhase::RADIO_PROTOCOL_PHASE_UPDATE)) {
                    simRejectProtocolUpdate_ = false;
                }
                auto deliver = [this, phase, round = std::move(completedRound)] {
                    for (const auto &[original, response] : round) {
                        RolePlatform().Record("protocol_reply:" + std::to_string(phase) + ":" +
                            std::to_string(original.simSlot_));
                        Environment::Reply(original, std::make_shared<RadioProtocol>(response));
                    }
                };
                if (simHoldPrimaryCheck_ && phase == static_cast<int>(RadioProtocolPhase::RADIO_PROTOCOL_PHASE_CHECK)) {
                    auto hold = std::move(simHoldPrimaryCheck_);
                    hold(std::move(deliver));
                } else {
                    deliver();
                }
                return 0;
            });
    }

    /** @brief Records parameters, Provider updates and published events at original platform boundaries. */
    void ConfigureRoleBoundaries()
    {
        using testing::_;
        if (!RolePlatform().simStartWithoutAccounts_) {
            if (RolePlatform().simPrimaryCards_ != PrimaryCardsTestMode::SLOT_ONE_PRESENT) {
                EXPECT_EQ(simEnvironment_->simManager_->GetSimId(0), DefaultRoleTestPlatform::FIRST_SIM);
                EXPECT_TRUE(simEnvironment_->simManager_->IsSimActive(0));
            }
            EXPECT_EQ(simEnvironment_->simManager_->GetSimId(1), DefaultRoleTestPlatform::SECOND_SIM);
            EXPECT_EQ(simEnvironment_->simManager_->IsSimActive(1),
                RolePlatform().simPrimaryCards_ != PrimaryCardsTestMode::SLOT_ONE_INACTIVE);
        }
        EXPECT_CALL(simEnvironment_->simIdentity_, WriteParameter(_, _)).WillRepeatedly([this](auto key, auto value) {
            if (!RolePlatform().simPrimaryMode_) {
                EXPECT_EQ(key, DefaultRoleTestPlatform::DATA_PARAMETER);
                return RolePlatform().WriteData(value);
            }
            EXPECT_THAT(key, testing::AnyOf(DefaultRoleTestPlatform::DATA_PARAMETER,
                DefaultRoleTestPlatform::PREFERENCE_PARAMETER, DefaultRoleTestPlatform::PRIMARY_PARAMETER,
                DefaultRoleTestPlatform::PRIMARY_ICCID_PARAMETER));
            const auto result = key == DefaultRoleTestPlatform::DATA_PARAMETER ? RolePlatform().WriteData(value) :
                RolePlatform().WritePrimaryParameter(key, value);
            if (result == 0) {
                std::lock_guard<std::mutex> lock(simEnvironment_->simMutex_);
                simEnvironment_->simParametersDb_.insert_or_assign(key, value);
            }
            return result;
        });
        EXPECT_CALL(*simEnvironment_->simProvider_, Update(_, _, _)).WillRepeatedly(
            [this](auto &uri, const auto &where, const auto &values) {
                EXPECT_EQ(uri.ToString(), DefaultRoleTestPlatform::ROLE_URI);
                EXPECT_TRUE(where.Requests().empty());
                EXPECT_EQ(values.valuesMap.size(), 2u);
                const auto card = values.valuesMap.find(SimData::CARD_TYPE);
                const auto sim = values.valuesMap.find(SimData::SIM_ID);
                if (card == values.valuesMap.end() || sim == values.valuesMap.end()) {
                    ADD_FAILURE() << "Incomplete role Provider values";
                    return -1;
                }
                return RolePlatform().WriteRole(std::stoi(Sim028Host::ProviderRow::Text(card->second)),
                    std::stoi(Sim028Host::ProviderRow::Text(sim->second)));
            });
        EXPECT_CALL(simEnvironment_->simServices_, Publish(_, _)).WillRepeatedly(
            [this](const auto &event, const auto &info) {
                const auto &want = event.GetWant();
                using Events = OHOS::EventFwk::CommonEventSupport;
                if (RolePlatform().simPrimaryMode_ &&
                    want.GetAction() == Events::COMMON_EVENT_SET_PRIMARY_SLOT_STATUS) {
                    RolePlatform().Record("phase:" + std::to_string(want.GetBoolParam("setDone", false)) + ":" +
                        std::to_string(want.GetBoolParam("isUserSet", false)));
                    return true;
                }
                EXPECT_EQ(event.GetCode(), 1);
                EXPECT_FALSE(info.IsOrdered());
                if (RolePlatform().simPrimaryMode_.has_value() &&
                    want.GetAction() == Events::COMMON_EVENT_SIM_CARD_DEFAULT_MAIN_SUBSCRIPTION_CHANGED) {
                    RolePlatform().Record("main:" + std::to_string(want.GetIntParam("slotId", -99)) + ":" +
                        std::to_string(want.GetIntParam("simId", -99)));
                    return true;
                }
                EXPECT_EQ(want.GetIntParam("slotId", -99), -99);
                const auto &dataAction =
                    OHOS::EventFwk::CommonEventSupport::COMMON_EVENT_SIM_CARD_DEFAULT_DATA_SUBSCRIPTION_CHANGED;
                const bool observeEnvelope =
                    RolePlatform().simObservePlaceholderPublication_ && want.GetAction() == dataAction;
                const std::string identity = observeEnvelope ? "unasserted" :
                    std::to_string(want.GetIntParam("simId", -99));
                RolePlatform().Record("broadcast:" + want.GetAction() + ":" + event.GetData() + ":" + identity);
                return RolePlatform().simPublish_;
            });
    }

    const std::shared_ptr<testing::StrictMock<OHOS::Telephony::MockTelRilManager>> simRil_ =
        std::make_shared<testing::StrictMock<OHOS::Telephony::MockTelRilManager>>();
    std::unique_ptr<Sim028Host::PrimaryEnvironment> simEnvironment_;
    // The original protocol serializes commands per phase. Clear the batch before accepting the next phase.
    std::vector<std::pair<Sim028Host::PrimaryEnvironment::Pending, RadioProtocol>> simProtocolReplies_;
    std::function<void(std::function<void()>)> simHoldPrimaryCheck_;
    std::function<void(std::function<void()>)> simHoldPrimaryDedicated_;
    std::vector<Sim028Host::PrimaryEnvironment::Pending> simStatusReads_;
    bool simRejectProtocolUpdate_ {false};
    SimReplacementHostLifecycle simLifecycle_;
    std::weak_ptr<ISimManager> simPreviousManager_;
    uint64_t simGeneration_ {0};
    std::mutex simStopMutex_;
    bool simDrained_ {false};
};

/**
 * @brief Observes both original Legacy waits while choosing exactly one reply order.
 * @param[in] protocolFirst Whether automatic C1 completes before restarting the user caller.
 * @param[in] rejectProtocol Whether to return a device failure to C1 during UPDATE.
 * @param[in] rejectDedicated Whether to return a device failure to the user B request.
 * @param[in] replayDedicated Whether to redeliver the original B result after both operations return.
 */
void ObservePrimaryOverlap(bool protocolFirst, bool rejectProtocol, bool rejectDedicated, bool replayDedicated)
{
    LegacyImsReplacementTestHost host;
    ASSERT_NO_FATAL_FAILURE(host.StartPrimary(PrimaryRadioTestMode::DEDICATED));
    ASSERT_EQ(host.SetAutomaticPrimary(0), TELEPHONY_ERR_SUCCESS);
    auto &platform = host.RolePlatform();
    platform.TakeEffects();
    platform.simRejectPrimaryRadio_ = rejectDedicated;
    std::promise<std::function<void()>> check;
    std::promise<std::function<void()>> dedicated;
    host.HoldOverlappingPrimaryReplies(check, dedicated, rejectProtocol);
    auto checkReply = check.get_future();
    auto dedicatedReply = dedicated.get_future();
    platform.Record("automatic:entry:1");
    auto automatic = std::async(std::launch::async, [&] { return host.SetAutomaticPrimary(1); });
    ASSERT_EQ(checkReply.wait_for(std::chrono::seconds(3)), std::future_status::ready);
    auto releaseCheck = checkReply.get();
    platform.Record("user:entry:0");
    auto user = std::async(std::launch::async, [&] { return host.SetPrimaryThroughCore(0); });
    ASSERT_EQ(dedicatedReply.wait_for(std::chrono::seconds(3)), std::future_status::ready);
    auto releaseDedicated = dedicatedReply.get();
    EXPECT_EQ(platform.simStoredPreference_, "true");
    EXPECT_EQ(platform.simStoredPrimary_, "1");

    const auto finishAutomatic = [&] {
        releaseCheck();
        const auto result = automatic.get();
        platform.Record("automatic:return:" + std::to_string(result));
        EXPECT_EQ(result, rejectProtocol ? TELEPHONY_ERR_LOCAL_PTR_NULL : TELEPHONY_ERR_SUCCESS);
    };
    const auto finishUser = [&] {
        releaseDedicated();
        const auto result = user.get();
        platform.Record("user:return:" + std::to_string(result));
        EXPECT_EQ(result, rejectDedicated ? TELEPHONY_ERR_LOCAL_PTR_NULL : TELEPHONY_ERR_SUCCESS);
    };
    if (protocolFirst) {
        finishAutomatic();
        finishUser();
    } else {
        finishUser();
        finishAutomatic();
    }

    const auto finalPrimary = rejectDedicated ? "1" : "0";
    const auto finalData = !protocolFirst || rejectDedicated ? "1" : "0";
    if (!rejectProtocol) {
        EXPECT_EQ(platform.simStoredPrimary_, finalPrimary);
        EXPECT_EQ(platform.simStoredData_, finalData);
        EXPECT_FALSE(platform.simStoredPrimaryIccid_.empty());
        EXPECT_EQ(host.ReadPrimarySlot(), std::stoi(finalPrimary));
        EXPECT_EQ(host.InvokeDefaultRole([](auto &cmi) { return cmi.GetDefaultCellularDataSlotId(); }),
            std::stoi(finalData));
    }
    EXPECT_EQ(platform.simStoredPreference_, "true");
    const auto effects = platform.TakeEffects();
    const auto firstCheck = std::find(effects.begin(), effects.end(), "protocol_reply:1:0");
    const auto dedicatedResult = std::find(effects.begin(), effects.end(), rejectDedicated ? "reply:0" : "reply:1");
    ASSERT_NE(firstCheck, effects.end());
    ASSERT_NE(dedicatedResult, effects.end());
    EXPECT_EQ(firstCheck < dedicatedResult, protocolFirst);
    EXPECT_EQ(std::count(effects.begin(), effects.end(),
        "parameter:persist.telephony.userPreferPrimarySlot=true"), 1);
    std::string trace;
    for (const auto &event : effects) {
        trace += event + "\n";
    }
    if (replayDedicated) {
        releaseDedicated();
        EXPECT_TRUE(SimHost::AwaitSchedulerReadyIdle(std::chrono::seconds(5)));
        EXPECT_EQ(platform.TakeEffects(), (std::vector<std::string> {"reply:1"}));
        EXPECT_EQ(platform.simStoredPrimary_, finalPrimary);
        EXPECT_EQ(platform.simStoredData_, finalData);
    }
    testing::Test::RecordProperty(protocolFirst ? (rejectDedicated ? "c1_success_b_failure" : "c1_reply_first") :
        (rejectProtocol ? "b_success_c1_failure" : "b_reply_first"), trace);
    EXPECT_TRUE(host.Stop());
    if (rejectProtocol) {
        const auto retry = platform.TakeEffects();
        EXPECT_EQ(std::count(effects.begin(), effects.end(), "protocol_reply:4:1") +
            std::count(retry.begin(), retry.end(), "protocol_reply:4:1"), 2);
        EXPECT_EQ(platform.simStoredPreference_, "true");
        EXPECT_EQ(platform.simStoredPrimary_, "1");
        EXPECT_EQ(platform.simStoredData_, "1");
        std::string retryTrace;
        for (const auto &event : retry) {
            retryTrace += event + "\n";
        }
        testing::Test::RecordProperty("c1_retry_during_drain", retryTrace);
    }
    EXPECT_TRUE(host.Release());
}

TEST(LegacyPrimaryOverlap, DeviceReplyOrderThroughActualManagers)
{
    ASSERT_NO_FATAL_FAILURE(ObservePrimaryOverlap(
        /* protocolFirst = */ true, /* rejectProtocol = */ false, /* rejectDedicated = */ false,
        /* replayDedicated = */ false));
    ASSERT_NO_FATAL_FAILURE(ObservePrimaryOverlap(
        /* protocolFirst = */ false, /* rejectProtocol = */ false, /* rejectDedicated = */ false,
        /* replayDedicated = */ true));
    ASSERT_NO_FATAL_FAILURE(ObservePrimaryOverlap(
        /* protocolFirst = */ true, /* rejectProtocol = */ false, /* rejectDedicated = */ true,
        /* replayDedicated = */ false));
    ASSERT_NO_FATAL_FAILURE(ObservePrimaryOverlap(
        /* protocolFirst = */ false, /* rejectProtocol = */ true, /* rejectDedicated = */ false,
        /* replayDedicated = */ false));
}
}

/** @brief Constructs the original Legacy graph binding for this process. */
std::unique_ptr<ImsReplacementTestHost> MakeImsReplacementTestHost()
{
    return std::make_unique<LegacyImsReplacementTestHost>();
}
}
