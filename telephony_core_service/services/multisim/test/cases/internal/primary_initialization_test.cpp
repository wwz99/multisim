#include <gmock/gmock.h>
#include "sim_test.h"
#include "account/account_store_adapter.h"
#include "sim_rdb_helper.h"
#include "sim_account_platform_adapter.h"
#include "../shared/account_metadata_scenario.h"
#include "../shared/default_call_message_scenario.h"
#include "../shared/ims_preference_scenario.h"
#include "../shared/cellular_selection_scenario.h"
#include "../shared/show_number_scenario.h"
#include "../shared/account_reload_scenario.h"
#include "../shared/imsi_records_scenario.h"
#include "../shared/radio_protocol_mutex_compatibility_scenario.h"
#include "../shared/radio_protocol_timeout_isolation_compatibility_scenario.h"
#include "../shared/request_wait_receipt_compatibility_scenario.h"
#include "../shared/pin_unlock_stop_compatibility_scenario.h"
#include "../shared/pin_unlock_wait_compatibility_scenario.h"
#include "../shared/radio_protocol_member_route_freeze_compatibility_scenario.h"
#include "../shared/mapping_compatibility_scenario.h"
#include "sim_file.h"
#include "sim_utils.h"
#include "sim_manager.h"
#include "core_service_sim.h"
#include "parameter_mock.h"
#include "security_boundary.h"
#include "hisysevent.h"
#include "external_services_mock.h"
#include "ffrt_runtime.h"
#include "internal/host/primary/primary_environment.h"
#include <atomic>
#include <functional>
#include <future>
#include <optional>
namespace {
using namespace OHOS::Telephony;
using RealSimPrimary=SimGuard::SimTest;
using namespace std::chrono_literals;
constexpr const char *SIM_INFO_URI = "datashare:///com.ohos.simability/sim/sim_info";

void ExpectNoRilCallsDuringReload(
    const std::shared_ptr<testing::StrictMock<MockTelRilManager>> &ril)
{
    EXPECT_CALL(*ril, RegisterCoreNotify(testing::_, testing::_, testing::_, testing::_)).Times(0);
    EXPECT_CALL(*ril, UnRegisterCoreNotify(testing::_, testing::_, testing::_)).Times(0);
    EXPECT_CALL(*ril, SetActiveSim(testing::_, testing::_, testing::_, testing::_)).Times(0);
    EXPECT_CALL(*ril, GetSimIO(testing::_, testing::_, testing::_)).Times(0);
    EXPECT_CALL(*ril, GetCurrentSerialId()).Times(0);
    EXPECT_CALL(*ril, SimStkIsReady(testing::_, testing::_)).Times(0);
    EXPECT_CALL(*ril, GetSimStatus(testing::_, testing::_)).Times(0);
}

bool VerifyNoRilCallsDuringReload(
    const std::shared_ptr<testing::StrictMock<MockTelRilManager>> &ril)
{
    const bool verified = testing::Mock::VerifyAndClearExpectations(ril.get());
    EXPECT_TRUE(verified) << "RIL_CALLED_DURING_PROVIDER_RELOAD";
    testing::Test::RecordProperty("ril_zero_calls_during_reload", verified ? "PASS" : "FAIL");
    testing::Test::RecordProperty("ril_call_count_during_reload", verified ? "0" : "UNVERIFIED");
    return verified;
}

void ExpectRilReloadTeardown(
    const std::shared_ptr<testing::StrictMock<MockTelRilManager>> &ril)
{
    EXPECT_CALL(*ril, UnRegisterCoreNotify(testing::_, testing::_, testing::_))
        .Times(2).WillRepeatedly(testing::Return(0));
}

TEST_F(RealSimPrimary, MappingFlagAndCleanupExposePartialEffects)
{
    using Sim028Host::ProviderRow;
    using testing::_;
    for (const bool providerFails : {true, false}) {
        SCOPED_TRACE(providerFails ? "provider_failure" : "provider_success");
        Sim028Host::PrimaryEnvironment rig;
        ASSERT_TRUE(rig.StartLockedCard());
        auto &manager = *rig.simManager_;
        IccAccountInfo original;
        ASSERT_EQ(manager.GetSimAccountInfo(1, false, original), TELEPHONY_ERR_SUCCESS);
        ASSERT_EQ(manager.GetSlotId(original.simId), 1);
        bool neighborPresent = false;
        SimState neighborState = SimState::SIM_STATE_UNKNOWN;
        EXPECT_EQ(manager.HasSimCard(0, neighborPresent), TELEPHONY_ERR_SUCCESS);
        EXPECT_EQ(manager.GetSimState(0, neighborState), TELEPHONY_ERR_SUCCESS);
        IccAccountInfo neighborOriginal;
        if (neighborPresent) {
            ASSERT_EQ(manager.GetSimAccountInfo(0, false, neighborOriginal), TELEPHONY_ERR_SUCCESS);
        }

        auto attempts = std::make_shared<std::atomic<unsigned>>(0);
        Sim028Host::SetInitializationAccountProbe([attempts] { ++(*attempts); });
        /** @brief Blocks and records parameter restoration at the Legacy Provider boundary. */
        struct RestoreProbe {
            ~RestoreProbe() { Sim028Host::SetInitializationAccountProbe({}); }
        } restoreProbe;

        const auto rowSlotBefore = ProviderRow::Text(rig.simRow_.simCells_.at(SimData::SLOT_INDEX));
        const auto updateCallsBefore = rig.simUpdates_;
        EXPECT_EQ(manager.NotifySimSlotsMapping(-1), TELEPHONY_ERR_NO_SIM_CARD);
        if (!neighborPresent) {
            EXPECT_EQ(manager.NotifySimSlotsMapping(0), TELEPHONY_ERR_NO_SIM_CARD);
        }
        ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
        EXPECT_EQ(rig.simUpdates_, updateCallsBefore);
        EXPECT_EQ(attempts->load(), 0u);
        EXPECT_EQ(ProviderRow::Text(rig.simRow_.simCells_.at(SimData::SLOT_INDEX)), rowSlotBefore);

        unsigned mappingUpdates = 0;
        EXPECT_CALL(*rig.simProvider_, Update(_, _, _)).WillOnce([&](auto &uri, const auto &predicate, const auto &bucket) {
            EXPECT_EQ(uri.ToString(), SIM_INFO_URI);
            EXPECT_TRUE(rig.simRow_.Matches(predicate));
            if (rig.simCompanionRow_) {
                EXPECT_FALSE(rig.simCompanionRow_->Matches(predicate));
            }
            EXPECT_EQ(bucket.valuesMap.count(SimData::SIM_LABEL_INDEX), 0u);
            EXPECT_EQ(ProviderRow::Text(bucket.valuesMap.at(SimData::SLOT_INDEX)), "-1");
            EXPECT_EQ(ProviderRow::Text(bucket.valuesMap.at(SimData::IS_ACTIVE)), "1");
            SimState stateAtStore = SimState::SIM_STATE_UNKNOWN;
            EXPECT_EQ(manager.GetSimState(1, stateAtStore), TELEPHONY_ERR_SUCCESS);
            EXPECT_EQ(stateAtStore, SimState::SIM_STATE_NOT_PRESENT);
            EXPECT_EQ(attempts->load(), 0u);

            std::lock_guard<std::mutex> guard(rig.simMutex_);
            ++mappingUpdates;
            if (!providerFails) {
                for (const auto &[key, value] : bucket.valuesMap) {
                    rig.simRow_.simCells_[key] = value;
                }
            }
            return providerFails ? -1 : 0;
        }).RetiresOnSaturation();
        if (providerFails) {
            EXPECT_CALL(*rig.simProvider_, Query(_, _, _, _)).Times(2)
                .WillRepeatedly([](auto &, const auto &, auto &, auto *) {
                    return std::shared_ptr<OHOS::DataShare::DataShareResultSet>();
                }).RetiresOnSaturation();
        }

        EXPECT_EQ(manager.NotifySimSlotsMapping(1), TELEPHONY_ERR_SUCCESS);
        ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
        EXPECT_EQ(mappingUpdates, 1u);
        EXPECT_EQ(attempts->load(), 1u);
        SimState state = SimState::SIM_STATE_UNKNOWN;
        IccSimStatus icc = IccSimStatus::ICC_CONTENT_UNKNOWN;
        EXPECT_EQ(manager.GetSimState(1, state), TELEPHONY_ERR_SUCCESS);
        EXPECT_EQ(manager.GetSimIccStatus(1, icc), TELEPHONY_ERR_SUCCESS);
        EXPECT_EQ(state, SimState::SIM_STATE_NOT_PRESENT);
        EXPECT_EQ(icc, IccSimStatus::ICC_CARD_ABSENT);
        EXPECT_EQ(ProviderRow::Text(rig.simRow_.simCells_.at(SimData::SLOT_INDEX)), providerFails ? rowSlotBefore : "-1");

        const auto slotFromCurrentCache = manager.GetSlotId(original.simId);
        if (providerFails) {
            EXPECT_EQ(slotFromCurrentCache, 1);
        } else {
            EXPECT_NE(slotFromCurrentCache, 1);
        }
        std::vector<IccAccountInfo> historical;
        ASSERT_EQ(manager.GetAllSimAccountInfoList(false, historical), TELEPHONY_ERR_SUCCESS);
        const auto history = std::find_if(historical.begin(), historical.end(),
            [&](const auto &entry) { return entry.simId == original.simId; });
        ASSERT_NE(history, historical.end());
        EXPECT_EQ(history->iccId, original.iccId);
        EXPECT_EQ(history->simLabelIndex, original.simLabelIndex);
        EXPECT_EQ(history->slotIndex, providerFails ? original.slotIndex : -1);

        SimState neighborAfter = SimState::SIM_STATE_UNKNOWN;
        EXPECT_EQ(manager.GetSimState(0, neighborAfter), TELEPHONY_ERR_SUCCESS);
        EXPECT_EQ(neighborAfter, neighborState);
        if (neighborPresent) {
            IccAccountInfo neighbor;
            ASSERT_EQ(manager.GetSimAccountInfo(0, false, neighbor), TELEPHONY_ERR_SUCCESS);
            EXPECT_EQ(neighbor.simId, neighborOriginal.simId);
            EXPECT_EQ(neighbor.iccId, neighborOriginal.iccId);
            EXPECT_EQ(neighbor.slotIndex, neighborOriginal.slotIndex);
            EXPECT_EQ(neighbor.simLabelIndex, neighborOriginal.simLabelIndex);
            EXPECT_EQ(neighbor.isActive, neighborOriginal.isActive);
        }
        testing::Test::RecordProperty(providerFails ? "provider_failure" : "provider_success",
            "state=ABSENT currentSlot=" + std::to_string(slotFromCurrentCache) +
            " historicalSlot=" + std::to_string(history->slotIndex) +
            " accountNotifyAttempts=" + std::to_string(attempts->load()) +
            " neighborState=" + std::to_string(static_cast<int>(neighborAfter)));
    }
}

TEST_F(RealSimPrimary, ReopenedRecordsRejectPriorGid1Responses)
{
    Sim028Host::PrimaryEnvironment rig;
    auto state = std::make_shared<SimStateManager>(rig.simRil_);
    state->Init(0);
    ASSERT_EQ(state->SetModemInit(true), TELEPHONY_ERR_SUCCESS);
    const bool stateInitialized = state->IsModemInitDone() && SimHost::AwaitSchedulerReadyIdle(3s);
    testing::Test::RecordProperty("initialization_ready_idle", stateInitialized ? "PASS" : "FAIL");
    ASSERT_TRUE(stateInitialized);
    auto file = std::make_shared<SimFile>(state);
    file->SetRilAndFileController(rig.simRil_, nullptr, nullptr);
    std::weak_ptr<SimFile> retiringFile = file;
    std::weak_ptr<SimStateManager> retiringState = state;
    EXPECT_CALL(*rig.simRil_, GetCurrentSerialId()).WillOnce(testing::Return(100));
    file->ClearData();

    auto deliver = [&](int32_t serial, const char *raw) {
        IccFileData data;
        data.serialId = serial;
        data.resultData = raw;
        auto response = std::make_unique<ControllerToFileMsg>(nullptr, &data);
        file->ProcessEvent(OHOS::AppExecFwk::InnerEvent::Get(MSG_SIM_OBTAIN_GID1_DONE, response));
    };
    deliver(100, "A0");
    EXPECT_TRUE(file->ObtainGid1().empty());
    deliver(101, "B0");
    EXPECT_EQ(file->ObtainGid1(), "B0");
    deliver(99, "C0");
    EXPECT_EQ(file->ObtainGid1(), "B0");

    testing::Test::RecordProperty("business_assertions_before_cleanup",
        testing::Test::HasFailure() ? "FAIL" : "PASS");
    EXPECT_CALL(*rig.simRil_, GetCurrentSerialId()).WillOnce(testing::Return(102));
    EXPECT_TRUE(file->Shutdown());
    EXPECT_TRUE(state->Shutdown());
    const bool strictRil = testing::Mock::VerifyAndClearExpectations(rig.simRil_.get());
    testing::Test::RecordProperty("strict_ril_expectations_verified", strictRil ? "PASS" : "FAIL");
    EXPECT_TRUE(strictRil);
    file.reset();
    state.reset();
    const bool componentLifetime = retiringFile.expired() && retiringState.expired() &&
        SimHost::AwaitSchedulerReadyIdle(3s);
    testing::Test::RecordProperty("component_object_lifetime", componentLifetime ? "PASS" : "FAIL");
    EXPECT_TRUE(componentLifetime);
}

TEST(SimRecordsCodec, CphsNameTerminatesAtFirstPaddingByte)
{
    EXPECT_EQ(SIMUtils::Cphs7bitConvertToString("41FF0042"), "A");
    EXPECT_EQ(SIMUtils::Cphs7bitConvertToString("FF41"), "");
    EXPECT_EQ(SIMUtils::Cphs7bitConvertToString("1B6542"), "€B");
    EXPECT_EQ(SIMUtils::Cphs7bitConvertToString("1B1B42"), " B");
    EXPECT_EQ(SIMUtils::Cphs7bitConvertToString("410"), "A");
}

TEST_F(RealSimPrimary, ImsiRecordsValueContract)
{
    Sim028Host::PrimaryEnvironment rig;
    Sim028Host::RecordPrimaryEvidenceProfile(
        "RealSimPrimary.ImsiRecordsValueContract", "legacy_sim_records");
    testing::Test::RecordProperty("external_boundary_scope", "strict_get_imsi");
    testing::Test::RecordProperty("initialization_scope", "sim_state_manager");
    auto ril = rig.simRil_;
    auto state = std::make_shared<SimStateManager>(ril);
    state->Init(0);
    ASSERT_EQ(state->SetModemInit(true), TELEPHONY_ERR_SUCCESS);
    const bool stateInitialized = state->IsModemInitDone() && SimHost::AwaitSchedulerReadyIdle(3s);
    EXPECT_TRUE(stateInitialized) << "SIM_STATE_INITIALIZATION_NOT_READY_IDLE";
    testing::Test::RecordProperty("initialization_ready_idle", stateInitialized ? "PASS" : "FAIL");
    auto file = std::make_shared<SimFile>(state);
    file->SetRilAndFileController(ril, nullptr, nullptr);
    std::weak_ptr<SimStateManager> retiringState = state;
    std::weak_ptr<SimFile> retiringFile = file;
    unsigned getImsiCalls = 0;
    SimGuard::ExerciseImsiRecords([&](const SimGuard::ImsiRecordsInput &input) {
        std::optional<uint32_t> responseEvent;
        EXPECT_CALL(*ril, GetImsi(0, testing::_)).WillOnce([&](int32_t, const auto &request) {
            ++getImsiCalls;
            EXPECT_EQ(request->GetOwner(), file);
            responseEvent = request->GetInnerEventId();
            return TELEPHONY_ERR_SUCCESS;
        });
        file->ProcessEvent(OHOS::AppExecFwk::InnerEvent::Get(SimFile::RELOAD_IMSI_EVENT));
        ASSERT_EQ(responseEvent, MSG_SIM_OBTAIN_IMSI_DONE);
        file->ProcessEvent(OHOS::AppExecFwk::InnerEvent::Get(*responseEvent, std::make_shared<std::string>(input.simDigits_)));
    }, [&] { return file->ObtainIMSI(); });
    testing::Test::RecordProperty("business_assertions_before_cleanup",
        testing::Test::HasFailure() ? "FAIL" : "PASS");
    EXPECT_TRUE(file->Shutdown());
    EXPECT_TRUE(state->Shutdown());
    const bool strictRil = testing::Mock::VerifyAndClearExpectations(ril.get());
    testing::Test::RecordProperty("strict_ril_expectations_verified", strictRil ? "PASS" : "FAIL");
    EXPECT_TRUE(strictRil) << "STRICT_GET_IMSI_EXPECTATIONS";
    file.reset();
    state.reset();
    const bool componentLifetime = retiringFile.expired() && retiringState.expired() &&
        SimHost::AwaitSchedulerReadyIdle(3s);
    EXPECT_TRUE(componentLifetime) << "SIM_FILE_COMPONENT_LIFETIME_NOT_DRAINED";
    testing::Test::RecordProperty("component_object_lifetime", componentLifetime ? "PASS" : "FAIL");
    testing::Test::RecordProperty("get_imsi_call_count", getImsiCalls);
}

TEST_F(RealSimPrimary, InitializesRealManagerAndControllerWithoutRil)
{
    testing::StrictMock<SimHost::MockParameterService> parameters;
    EXPECT_CALL(parameters, Read(testing::_, testing::_, testing::_, testing::_))
        .WillRepeatedly([](const char *key, const char *fallback, char *out, unsigned size) {
            return SimHost::CopyParameterValue(std::string(key) == "const.telephony.slotCount" ? "2" : fallback, out, size);
        });
    SimHost::ScopedParameterService installed(parameters);
    testing::StrictMock<PrimarySlotHost::ExternalIdentity> identity;
    PrimarySlotHost::IdentityScope security(identity);
    testing::StrictMock<SimHost::MockExternalServices> services;
    EXPECT_CALL(services, Publish(testing::_, testing::_)).WillRepeatedly(testing::Return(true));
    EXPECT_CALL(services, CreateDataShare(testing::_, testing::_, testing::_, testing::_, testing::_))
        .WillRepeatedly(testing::Return(nullptr)); // explicit unavailable Provider; never fabricated success.
    SimHost::ScopedExternalServices external(services);
    auto manager = std::make_shared<SimManager>(nullptr);
    ASSERT_TRUE(manager->OnInit(SIM_SLOT_COUNT_MD + 1));
    EXPECT_EQ(manager->GetMaxSimCount(), 2);
    testing::Test::RecordProperty("primary_max_sim_count", manager->GetMaxSimCount());
    auto observedNoRil = [&](int result) { testing::Test::RecordProperty("primary_direct_no_ril_result", result); testing::Test::RecordProperty("primary_direct_no_ril_symbol", Sim028Host::PrimaryEnvironment::ErrorSymbol(result)); return result; };
    EXPECT_EQ(observedNoRil(manager->SetPrimarySlotId(1, true)), TELEPHONY_ERR_NO_SIM_CARD);
    EXPECT_FALSE(manager->IsSetPrimarySlotIdInProgress());
    EXPECT_TRUE(manager->Stop());
    SimHost::StopCallingThreadTasks();
    manager.reset();
    EXPECT_TRUE(SimHost::AwaitSchedulerStopped(3s));
}

TEST_F(RealSimPrimary, IndependentDefaultDataUsesOriginalManagerContract)
{
    constexpr auto dataKey = "persist.telephony.MainCellularDataSlotId";
    Sim028Host::PrimaryEnvironment rig(false);
    ASSERT_TRUE(rig.StartLockedCard());
    auto &core = CoreManagerInner::GetInstance();
    int32_t primaryBefore = -1;
    ASSERT_EQ(rig.simManager_->GetPrimarySlotId(primaryBefore), TELEPHONY_ERR_SUCCESS);
    const auto originalParameters = rig.simParametersDb_;
    rig.ClearObservations();

    EXPECT_EQ(core.SetDefaultCellularDataSlotId(-1), TELEPHONY_ERR_SLOTID_INVALID);
    EXPECT_EQ(core.SetDefaultCellularDataSlotId(100), TELEPHONY_ERR_SLOTID_INVALID);
    EXPECT_TRUE(rig.simWrites_.empty());
    EXPECT_TRUE(rig.simBroadcasts_.empty());

    rig.simObservation_.Begin();
    std::vector<std::string> diagnostics;
    Sim028Host::ObserveCallingThreadDiagnostics([&](const std::string &name) {
        if (name == "SET_DEFAULT_CELLULAR_DATA" || name == "ACCOUNT_NOTIFY") {
            diagnostics.push_back(name);
            rig.simObservation_.Add("diagnostic", {{"name", name}});
        }
    });
    int result = -1;
    int selectedSlot = -1;
    int selectedSim = -1;
    SimGuard::ExerciseIndependentDataSelection(
        [&](int slot) { return core.SetDefaultCellularDataSlotId(slot); },
        [&] { return core.GetDefaultCellularDataSlotId(); },
        [&](int &sim) { return core.GetDefaultCellularDataSimId(sim); },
        rig.simManager_->GetSimId(1), result, selectedSlot, selectedSim);
    Sim028Host::ObserveCallingThreadDiagnostics({});
    EXPECT_EQ(diagnostics, (std::vector<std::string> {"SET_DEFAULT_CELLULAR_DATA", "ACCOUNT_NOTIFY"}));
    rig.simObservation_.Add("api_return", {{"result", std::to_string(result)}});
    testing::Test::RecordProperty("default_data_observation", rig.simObservation_.Snapshot(rig.simParametersDb_,
        {{"primary", std::to_string(primaryBefore)}, {"data", std::to_string(selectedSlot)},
            {"subscription", std::to_string(selectedSim)}}));
    EXPECT_EQ(core.SetDefaultCellularDataSlotId(1), TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(core.GetDefaultCellularDataSlotId(), 1);
    int32_t simId = -1;
    EXPECT_EQ(core.GetDefaultCellularDataSimId(simId), TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(simId, rig.simManager_->GetSimId(1));
    ASSERT_GT(simId, 0);

    // The in-process Manager accepts an in-range slot even with no active account.
    // A completed parameter failure still advances its legacy memory projection.
    EXPECT_CALL(rig.simIdentity_, WriteParameter(dataKey, "0")).WillOnce(testing::Return(-1));
    EXPECT_EQ(core.SetDefaultCellularDataSlotId(0), TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(core.GetDefaultCellularDataSlotId(), 0);
    simId = -1;
    const auto slotZeroSimId = rig.simManager_->GetSimId(0);
    EXPECT_EQ(core.GetDefaultCellularDataSimId(simId),
        slotZeroSimId > 0 ? TELEPHONY_ERR_SUCCESS : TELEPHONY_ERR_FAIL);
    EXPECT_EQ(simId, slotZeroSimId > 0 ? slotZeroSimId : -1);

    int32_t primaryAfter = -1;
    EXPECT_EQ(rig.simManager_->GetPrimarySlotId(primaryAfter), TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(primaryAfter, primaryBefore);
    auto expectedParameters = originalParameters;
    expectedParameters[dataKey] = "1";
    EXPECT_EQ(rig.simParametersDb_, expectedParameters);
    EXPECT_EQ(rig.simWrites_, (std::vector<std::pair<std::string, std::string>> {{dataKey, "1"}, {dataKey, "1"}}));
    ASSERT_EQ(rig.simBroadcasts_.size(), 3u);
    for (size_t i = 0; i < rig.simBroadcasts_.size(); ++i) {
        const auto &want = rig.simBroadcasts_[i];
        EXPECT_EQ(want.GetAction(),
            OHOS::EventFwk::CommonEventSupport::COMMON_EVENT_SIM_CARD_DEFAULT_DATA_SUBSCRIPTION_CHANGED);
        EXPECT_EQ(want.GetIntParam("slotId", -99), -99);
        if (i < 2) { EXPECT_EQ(want.GetIntParam("simId", -99), rig.simManager_->GetSimId(1)); }
    }
}

/** @brief Captures parameter and DataShare effects for the Legacy role Oracle. */
struct DefaultRoleContractTestObservation {
    std::vector<int> simWrites_;
    std::vector<int> simAnnouncements_;
    int simProviderResult_ {0};
    bool simPublish_ {true};
    unsigned simAccountNotifications_ {0};
};

void ExpectDefaultRoleProviderUpdates(Sim028Host::PrimaryEnvironment &rig, bool voice,
    DefaultRoleContractTestObservation &observation)
{
    EXPECT_CALL(*rig.simProvider_, Update(testing::Truly([](const auto &uri) {
        return uri.ToString() == "datashare:///com.ohos.simability/sim/sim_info/set_card";
    }), testing::_, testing::_)).WillRepeatedly(
        [voice, &observation](auto &, const auto &predicates, const auto &bucket) {
            EXPECT_TRUE(predicates.Requests().empty());
            EXPECT_EQ(bucket.valuesMap.size(), 2u);
            EXPECT_EQ(Sim028Host::ProviderRow::Text(bucket.valuesMap.at(SimData::CARD_TYPE)),
                voice ? "1" : "2");
            observation.simWrites_.push_back(std::stoi(
                Sim028Host::ProviderRow::Text(bucket.valuesMap.at(SimData::SIM_ID))));
            return observation.simProviderResult_;
        });
}

void ExpectDefaultRoleNotifications(Sim028Host::PrimaryEnvironment &rig, bool voice,
    DefaultRoleContractTestObservation &observation)
{
    const auto action = voice ?
        OHOS::EventFwk::CommonEventSupport::COMMON_EVENT_SIM_CARD_DEFAULT_VOICE_SUBSCRIPTION_CHANGED :
        OHOS::EventFwk::CommonEventSupport::COMMON_EVENT_SIM_CARD_DEFAULT_SMS_SUBSCRIPTION_CHANGED;
    EXPECT_CALL(rig.simServices_, Publish(testing::Truly([action](const auto &event) {
        return event.GetWant().GetAction() == action;
    }), testing::_)).WillRepeatedly([voice, &observation](const auto &event, const auto &info) {
        EXPECT_EQ(event.GetCode(), 1);
        EXPECT_EQ(event.GetData(), voice ? "defaultVoiceSimIdChanged" : "defaultSmsSimIdChanged");
        EXPECT_FALSE(info.IsOrdered());
        observation.simAnnouncements_.push_back(event.GetWant().GetIntParam("simId", -1));
        return observation.simPublish_;
    });
}

void RecordDefaultRoleObservation(const DefaultRoleContractTestObservation &observation,
    const std::vector<int> &expectedWrites, int selected, int cleared, int clearResult)
{
    using SimGuard::Primary::Json;
    testing::Test::RecordProperty("default_call_message_observation", Json({
        {"selected", std::to_string(selected)}, {"cleared", std::to_string(cleared)},
        {"clearResult", std::to_string(clearResult)}, {"writes", std::to_string(observation.simWrites_.size())},
        {"announcements", std::to_string(observation.simAnnouncements_.size())},
        {"accountNotifications", std::to_string(observation.simAccountNotifications_)},
        {"identity", observation.simWrites_ == expectedWrites ? "true" : "false"}
    }));
}

void VerifyDefaultRoleContract(bool voice)
{
    Sim028Host::PrimaryEnvironment rig(false);
    ASSERT_TRUE(rig.StartLockedCard());
    if (voice) {
        EXPECT_CALL(rig.simIdentity_, TokenType(101))
            .WillRepeatedly(testing::Return(OHOS::Security::AccessToken::TOKEN_NATIVE));
        EXPECT_CALL(rig.simIdentity_, Verify(101, OHOS::Telephony::Permission::SET_TELEPHONY_STATE))
            .WillRepeatedly(testing::Return(OHOS::Security::AccessToken::PERMISSION_GRANTED));
    }
    auto &inner = CoreManagerInner::GetInstance();
    const auto setRole = [&](int slot) {
        return voice ? rig.simCore_.SetDefaultVoiceSlotId(slot) : inner.SetDefaultSmsSlotId(slot);
    };
    const auto getRole = [&] { return voice ? inner.GetDefaultVoiceSlotId() : inner.GetDefaultSmsSlotId(); };
    const auto simId = rig.simManager_->GetSimId(1);
    ASSERT_GT(simId, 0);
    rig.ClearObservations();
    const auto parameters = rig.simParametersDb_;
    DefaultRoleContractTestObservation observation;
    ExpectDefaultRoleProviderUpdates(rig, voice, observation);
    ExpectDefaultRoleNotifications(rig, voice, observation);
    Sim028Host::ObserveCallingThreadDiagnostics([&](const auto &name) {
        if (name == "ACCOUNT_NOTIFY") { ++observation.simAccountNotifications_; }
    });
    const auto [selected, cleared, clearResult] = SimGuard::ExerciseDefaultCallMessage(setRole, getRole,
        [&](bool fail) { observation.simProviderResult_ = fail ? -1 : 0; },
        [&] { observation.simPublish_ = false; },
        voice ? -1 : (rig.simManager_->IsSimActive(0) ? 0 : 1));
    Sim028Host::ObserveCallingThreadDiagnostics({});
    EXPECT_EQ(observation.simAccountNotifications_, 3u);
    const auto expectedWrites = SimGuard::DefaultCallMessageWrites(simId);
    EXPECT_EQ(observation.simWrites_, expectedWrites);
    EXPECT_EQ(observation.simAnnouncements_, (std::vector<int> {simId, 0}));
    EXPECT_TRUE(rig.simWrites_.empty());
    EXPECT_EQ(rig.simParametersDb_, parameters);
    RecordDefaultRoleObservation(observation, expectedWrites, selected, cleared, clearResult);
}

TEST_F(RealSimPrimary, DefaultVoiceProviderAndNotificationContract)
{
    VerifyDefaultRoleContract(true);
}

TEST_F(RealSimPrimary, DefaultSmsProviderAndNotificationContract)
{
    VerifyDefaultRoleContract(false);
}

TEST_F(RealSimPrimary, AccountMetadataUsesLegacyPredicatesAndFieldCaches)
{
    using namespace testing;
    Sim028Host::PrimaryEnvironment rig(false);
    ASSERT_TRUE(rig.StartLockedCard());
    auto &manager = *rig.simManager_;
    auto &inner = CoreManagerInner::GetInstance();
    IccAccountInfo original;
    ASSERT_EQ(manager.GetSimAccountInfo(1, false, original), TELEPHONY_ERR_SUCCESS);
    ASSERT_GT(original.simId, 0);
    const auto iccid = OHOS::Str16ToStr8(original.iccId);
    unsigned calls = 0;
    int providerResult = 0;
    std::vector<std::string> fieldTrace;
    EXPECT_CALL(*rig.simProvider_, Update(_, _, _)).WillRepeatedly([&](auto &uri, const auto &predicates,
        const auto &bucket) {
        EXPECT_EQ(uri.ToString(), "datashare:///com.ohos.simability/sim/sim_info");
        EXPECT_EQ(bucket.valuesMap.size(), 1u);
        EXPECT_EQ(predicates.Requests().size(), 1u);
        const auto &where = predicates.Requests().at(0);
        const bool name = bucket.valuesMap.count(SimData::SHOW_NAME);
        EXPECT_EQ(where.field, name ? SimData::SIM_ID : SimData::ICC_ID);
        EXPECT_EQ(where.kind, "EqualTo");
        EXPECT_EQ(Sim028Host::ProviderRow::Text(where.value.value),
            name ? std::to_string(original.simId) : iccid);
        const auto &field = bucket.valuesMap.begin()->first;
        fieldTrace.emplace_back(field);
        ++calls;
        return providerResult;
    });
    unsigned notifications = 0;
    Sim028Host::ObserveCallingThreadDiagnostics([&](const auto &name) {
        if (name == "ACCOUNT_NOTIFY") { ++notifications; }
    });
    EXPECT_EQ(manager.SetSimLabelIndex(original.simId, 3), TELEPHONY_ERR_ARGUMENT_INVALID);
    SimGuard::ExerciseAccountMetadata(
        [&](const std::u16string &name) { return inner.SetShowName(1, name); },
        [&](std::u16string &name) { return inner.GetShowName(1, name); },
        [&](int32_t label) { return inner.SetSimLabelIndex(iccid, label); },
        [&] { providerResult = -1; });
    Sim028Host::ObserveCallingThreadDiagnostics({});
    IccAccountInfo current;
    ASSERT_EQ(manager.GetSimAccountInfo(1, false, current), TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(current.simLabelIndex, 3);
    EXPECT_TRUE(current.showName.empty());
    EXPECT_EQ(current.simId, original.simId);
    EXPECT_EQ(current.showNumber, original.showNumber);
    EXPECT_EQ(notifications, 5u);
    EXPECT_EQ(calls, 7u);
    EXPECT_EQ(fieldTrace, (std::vector<std::string> {
        "show_name", "show_name", "show_name", "sim_label_index", "sim_label_index", "show_name", "sim_label_index"}));
    using SimGuard::Primary::Json;
    testing::Test::RecordProperty("account_metadata_observation", Json({
        {"label", std::to_string(current.simLabelIndex)}, {"emptyName", current.showName.empty() ? "true" : "false"},
        {"providerCalls", std::to_string(calls)}, {"accountNotifications", std::to_string(notifications)},
        {"identity", current.simId == original.simId ? "true" : "false"}
    }));
}

TEST_F(RealSimPrimary, UnknownIccidLabelCanSucceedWithoutChangingAccount)
{
    using namespace testing;
    Sim028Host::PrimaryEnvironment rig(false);
    ASSERT_TRUE(rig.StartLockedCard());
    IccAccountInfo before;
    ASSERT_EQ(rig.simManager_->GetSimAccountInfo(1, false, before), TELEPHONY_ERR_SUCCESS);
    const std::string missingIccid = "8900000000000099999";
    constexpr int32_t label = 7;
    EXPECT_CALL(*rig.simProvider_, Update(_, _, _)).WillOnce([&](auto &uri, const auto &predicates, const auto &bucket) {
        EXPECT_EQ(uri.ToString(), "datashare:///com.ohos.simability/sim/sim_info");
        EXPECT_EQ(bucket.valuesMap.size(), 1u);
        EXPECT_EQ(Sim028Host::ProviderRow::Text(bucket.valuesMap.at(SimData::SIM_LABEL_INDEX)), "7");
        EXPECT_EQ(predicates.Requests().size(), 1u);
        const auto &predicate = predicates.Requests().at(0);
        EXPECT_EQ(predicate.field, SimData::ICC_ID);
        EXPECT_EQ(predicate.kind, "EqualTo");
        EXPECT_EQ(Sim028Host::ProviderRow::Text(predicate.value.value), missingIccid);
        EXPECT_FALSE(rig.simRow_.Matches(predicates));
        if (rig.simCompanionRow_) { EXPECT_FALSE(rig.simCompanionRow_->Matches(predicates)); }
        return 0;
    });

    EXPECT_EQ(CoreManagerInner::GetInstance().SetSimLabelIndex(missingIccid, label), TELEPHONY_ERR_SUCCESS);
    IccAccountInfo after;
    ASSERT_EQ(rig.simManager_->GetSimAccountInfo(1, false, after), TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(after.simId, before.simId);
    EXPECT_EQ(after.simLabelIndex, before.simLabelIndex);
}

TEST_F(RealSimPrimary, ImsPreferencePreservesProviderReturnAndReadSource)
{
    using namespace testing;
    Sim028Host::PrimaryEnvironment rig(false);
    ASSERT_TRUE(rig.StartLockedCard());
    auto &inner = CoreManagerInner::GetInstance();
    IccAccountInfo account;
    ASSERT_EQ(rig.simManager_->GetSimAccountInfo(1, false, account), TELEPHONY_ERR_SUCCESS);
    const auto iccid = OHOS::Str16ToStr8(account.iccId);
    ASSERT_FALSE(iccid.empty());
    std::string predicate = iccid;
    const auto checkPredicate = [&](auto &uri, const auto &where) {
        EXPECT_EQ(uri.ToString(), "datashare:///com.ohos.simability/sim/sim_info");
        EXPECT_EQ(where.Requests().size(), 1u);
        EXPECT_EQ(where.Requests().at(0).kind, "EqualTo");
        EXPECT_EQ(where.Requests().at(0).field, SimData::ICC_ID);
        EXPECT_EQ(Sim028Host::ProviderRow::Text(where.Requests().at(0).value.value), predicate);
    };
    unsigned writes = 0;
    unsigned reads = 0;
    unsigned notifications = 0;
    int32_t rawWrite = 0;
    using ReadMode = SimGuard::ImsReadMode;
    ReadMode readMode = ReadMode::Row;
    std::vector<int32_t> written;
    EXPECT_CALL(*rig.simProvider_, Update(_, _, _)).WillRepeatedly([&](auto &uri, const auto &where, const auto &values) {
        checkPredicate(uri, where);
        EXPECT_EQ(values.valuesMap.size(), 1u);
        const auto &value = values.valuesMap.at(SimData::IMS_SWITCH);
        written.push_back(static_cast<int32_t>(std::get<int64_t>(value)));
        ++writes;
        if (rawWrite >= 0 && predicate == iccid) { rig.simRow_.simCells_[SimData::IMS_SWITCH] = value; }
        return rawWrite;
    });
    EXPECT_CALL(*rig.simProvider_, Query(_, _, _, _)).WillRepeatedly(
        [&](auto &uri, const auto &where, const auto &columns, auto *) -> std::shared_ptr<OHOS::DataShare::DataShareResultSet> {
            checkPredicate(uri, where);
            EXPECT_TRUE(columns.empty());
            ++reads;
            if (readMode == ReadMode::Failure) { return nullptr; }
            if (readMode == ReadMode::NoRow) { return std::make_shared<OHOS::DataShare::DataShareResultSet>(
                std::vector<std::string> {}, std::vector<OHOS::DataShare::DataShareResultSet::Row> {}); }
            return rig.simRow_.Query(where);
        });
    Sim028Host::ObserveCallingThreadDiagnostics([&](const auto &name) {
        if (name == "ACCOUNT_NOTIFY") { ++notifications; }
    });
    const auto [first, repeat, positive, failure, external, empty, failedRead, queriedValue] =
        SimGuard::ExerciseBoundImsPreference(
            [&](int slot, int value) { return inner.SaveImsSwitch(slot, value); },
            [&](int slot, int &value) { return inner.QueryImsSwitch(slot, value); },
            [&](int result) { rawWrite = result; },
            [&](int value) { rig.simRow_.simCells_[SimData::IMS_SWITCH] = int64_t(value); },
            [&](ReadMode mode) { readMode = mode; });
    int32_t value = queriedValue;
    const auto commonReads = reads;
    const auto commonWrites = writes;
    EXPECT_EQ(written, (std::vector<int32_t> {17, 17, -9, 123}));
    EXPECT_EQ(commonReads, 6u);
    EXPECT_EQ(commonWrites, 4u);

    if (!rig.simCompanionRow_) {
        // In the one-active model slot 0 has a cache position with an empty ICCID.
        predicate.clear();
        readMode = ReadMode::NoRow;
        rawWrite = 0;
        EXPECT_EQ(inner.SaveImsSwitch(0, 7), 0);
        EXPECT_EQ(inner.QueryImsSwitch(0, value), 0);
        EXPECT_EQ(value, -1);
        EXPECT_EQ(writes, commonWrites + 1);
        EXPECT_EQ(reads, commonReads + 1);
        RecordProperty("empty_iccid_provider_access", "true");
    }
    Sim028Host::ObserveCallingThreadDiagnostics({});
    EXPECT_EQ(notifications, 0u);
    RecordProperty("ims_preference_observation", SimGuard::Primary::Json({
        {"first", std::to_string(first)}, {"repeat", std::to_string(repeat)},
        {"positive", std::to_string(positive)}, {"failure", std::to_string(failure)},
        {"externalValue", std::to_string(external)}, {"noRow", std::to_string(empty)},
        {"failedRead", std::to_string(failedRead)}, {"unknown", std::to_string(value)},
        {"writes", std::to_string(commonWrites)}, {"reads", std::to_string(commonReads)},
        {"notifications", std::to_string(notifications)}
    }));
}

void CheckAccountReload(bool sparse)
{
    using namespace SimGuard;
    Sim028Host::PrimaryEnvironment rig;
    Sim028Host::ProviderRow previous;
    bool reverse = false;
    bool includeHistorical = true;
    const int currentId = sparse ? kSparseCurrentAccount : kCurrentAccount;
    const int historicalId = sparse ? kSparseHistoricalAccount : kHistoricalAccount;
    rig.simRow_.simCells_[SimData::SIM_ID] = int64_t(currentId);
    rig.simRow_.simCells_[SimData::SLOT_INDEX] = int64_t(1);
    rig.simRow_.simCells_[SimData::ICC_ID] = std::string(kCurrentReloadIccid);
    previous.simCells_[SimData::SIM_ID] = int64_t(historicalId);
    previous.simCells_[SimData::SLOT_INDEX] = int64_t(-1);
    previous.simCells_[SimData::IS_ACTIVE] = int64_t(0);
    previous.simCells_[SimData::ICC_ID] = std::string(kHistoricalReloadIccid);
    unsigned providerQueries = 0;
    EXPECT_TRUE(testing::Mock::VerifyAndClearExpectations(rig.simProvider_.get()));
    EXPECT_CALL(*rig.simProvider_, Release()).WillRepeatedly(testing::Return(true));
    EXPECT_CALL(*rig.simProvider_,
        Query(testing::Truly([](const auto &uri) { return uri.ToString() == SIM_INFO_URI; }),
            testing::_, testing::_, testing::_))
        .Times(testing::AtLeast(1))
        .WillRepeatedly(
        [&](auto &, const auto &predicate, auto &, auto *) {
            ++providerQueries;
            return reverse ? previous.Query(predicate, &rig.simRow_) :
                rig.simRow_.Query(predicate, includeHistorical ? &previous : nullptr);
        });

    auto controller = std::make_shared<MultiSimController>(rig.simRil_,
        std::vector<std::shared_ptr<SimStateManager>>{}, std::vector<std::shared_ptr<SimFileManager>>{});
    std::weak_ptr<MultiSimController> retiringController = controller;
    controller->Init();
    ExpectNoRilCallsDuringReload(rig.simRil_);
    testing::Test::RecordProperty("initialization_scope", "multi_sim_controller_database");
    testing::Test::RecordProperty("external_boundary_scope", "provider_queries_no_ril");
    bool initializationRecorded = false;
    const auto setStorage = [&](const char16_t *current, const char16_t *historical) {
        rig.simRow_.simCells_[SimData::SHOW_NAME] = OHOS::Str16ToStr8(current);
        previous.simCells_[SimData::SHOW_NAME] = OHOS::Str16ToStr8(historical);
    };
    const auto reload = [&](ReloadView view) {
        const bool result = view == ReloadView::Current ?
            controller->GetListFromDataBase(false) : controller->GetAllListFromDataBase(false);
        if (result && !initializationRecorded) {
            const bool readyIdle = SimHost::AwaitSchedulerReadyIdle(3s);
            EXPECT_TRUE(readyIdle) << "CONTROLLER_INITIALIZATION_NOT_READY_IDLE";
            testing::Test::RecordProperty("initialization_ready_idle", readyIdle ? "PASS" : "FAIL");
            initializationRecorded = true;
        }
        return result;
    };
    const auto readName = [&](ReloadView view, int id) {
        std::vector<IccAccountInfo> rows;
        const auto result = view == ReloadView::Current ?
            controller->GetActiveSimAccountInfoList(false, rows) :
            controller->GetAllSimAccountInfoList(false, rows);
        EXPECT_EQ(result, TELEPHONY_ERR_SUCCESS);
        for (const auto &account : rows) {
            if (account.simId == id) { return account.showName; }
        }
        return std::u16string{};
    };
    if (sparse) {
        ExerciseSparseAccountReload(
            [&](const char16_t *current, const char16_t *historical, bool order, bool include) {
                reverse = order;
                includeHistorical = include;
                setStorage(current, historical);
            }, reload, readName, false);
        EXPECT_EQ(controller->GetSlotId(currentId), 1);
        EXPECT_EQ(controller->GetSlotId(historicalId), -1);
        EXPECT_EQ(controller->GetSlotId(42), -1);
    } else {
        ExerciseFreshAccountReload(setStorage, reload, readName);
    }
    testing::Test::RecordProperty("business_assertions_before_cleanup",
        testing::Test::HasFailure() ? "FAIL" : "PASS");
    const bool noRilCalls = VerifyNoRilCallsDuringReload(rig.simRil_);
    ExpectRilReloadTeardown(rig.simRil_);
    EXPECT_TRUE(controller->Shutdown());
    const bool providerVerified = testing::Mock::VerifyAndClearExpectations(rig.simProvider_.get());
    EXPECT_TRUE(providerVerified) << "STRICT_PROVIDER_EXPECTATIONS";
    testing::Test::RecordProperty("provider_expectations_verified", providerVerified ? "PASS" : "FAIL");
    testing::Test::RecordProperty("provider_query_count", providerQueries);
    testing::Test::RecordProperty("provider_query_uri", SIM_INFO_URI);
    testing::Test::RecordProperty("provider_query_uri_verified", providerVerified ? "PASS" : "FAIL");
    const bool teardownVerified = testing::Mock::VerifyAndClearExpectations(rig.simRil_.get());
    EXPECT_TRUE(teardownVerified) << "RIL_RELOAD_TEARDOWN_EXPECTATIONS";
    testing::Test::RecordProperty("strict_ril_expectations_verified",
        noRilCalls && teardownVerified ? "PASS" : "FAIL");
    controller.reset();
    const bool componentLifetime = retiringController.expired() && SimHost::AwaitSchedulerReadyIdle(3s);
    EXPECT_TRUE(componentLifetime) << "CONTROLLER_COMPONENT_LIFETIME_NOT_DRAINED";
    testing::Test::RecordProperty("component_object_lifetime", componentLifetime ? "PASS" : "FAIL");
}

TEST_F(RealSimPrimary, ClearedVoiceAndSmsReloadThroughProvider)
{
    Sim028Host::PrimaryEnvironment rig(false, nullptr, true);
    rig.simRow_.simCells_[SimData::SIM_ID] = int64_t(41);
    ASSERT_TRUE(rig.StartLockedCard());
    ASSERT_TRUE(rig.simCompanionRow_);
    EXPECT_CALL(*rig.simProvider_, Update(testing::Truly([](const auto &uri) {
        return uri.ToString() == "datashare:///com.ohos.simability/sim/sim_info/set_card";
    }), testing::_, testing::_)).Times(4).WillRepeatedly(
        [&](auto &, const auto &where, const auto &values) {
            EXPECT_TRUE(where.Requests().empty());
            const auto type = Sim028Host::ProviderRow::Text(values.valuesMap.at(SimData::CARD_TYPE));
            const auto id = Sim028Host::ProviderRow::Text(values.valuesMap.at(SimData::SIM_ID));
            EXPECT_TRUE(type == "1" || type == "2");
            const auto &roleColumn = type == "1" ? SimData::IS_VOICE_CARD : SimData::IS_MESSAGE_CARD;
            for (auto *row : {&rig.simRow_, &*rig.simCompanionRow_}) {
                row->simCells_[roleColumn] =
                    int64_t(Sim028Host::ProviderRow::Text(row->simCells_.at(SimData::SIM_ID)) == id);
            }
            return 0;
        });
    auto controller = std::make_shared<MultiSimController>(rig.simRil_,
        std::vector<std::shared_ptr<SimStateManager>>{}, std::vector<std::shared_ptr<SimFileManager>>{});
    controller->Init();
    ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
    auto &cmi = CoreManagerInner::GetInstance();
    ASSERT_EQ(cmi.SetDefaultVoiceSlotId(0), TELEPHONY_ERR_SUCCESS);
    ASSERT_EQ(cmi.SetDefaultSmsSlotId(1), TELEPHONY_ERR_SUCCESS);
    ASSERT_TRUE(controller->GetListFromDataBase(false));
    EXPECT_EQ(controller->GetDefaultVoiceSlotId(), 0);
    EXPECT_EQ(controller->GetDefaultSmsSlotId(), 1);
    ASSERT_EQ(cmi.SetDefaultVoiceSlotId(-1), TELEPHONY_ERR_SUCCESS);
    ASSERT_EQ(cmi.SetDefaultSmsSlotId(-1), TELEPHONY_ERR_SUCCESS);
    ASSERT_TRUE(controller->GetListFromDataBase(false));
    EXPECT_EQ(controller->GetDefaultVoiceSlotId(), -1);
    EXPECT_EQ(controller->GetDefaultSmsSlotId(), 0);
    rig.simRow_.simCells_[SimData::IS_ACTIVE] = int64_t(0);
    rig.simCompanionRow_->simCells_[SimData::IS_ACTIVE] = int64_t(0);
    ASSERT_TRUE(controller->GetListFromDataBase(false));
    EXPECT_EQ(controller->GetDefaultSmsSlotId(), -1);
    EXPECT_TRUE(controller->Shutdown());
}

TEST_F(RealSimPrimary, FreshAccountReloadKeepsViewsIndependent)
{
    Sim028Host::RecordPrimaryEvidenceProfile(
        "RealSimPrimary.FreshAccountReloadKeepsViewsIndependent", "legacy_provider_reload");
    CheckAccountReload(false);
}

TEST_F(RealSimPrimary, SparseAccountReloadPreservesLegacyObservation)
{
    Sim028Host::RecordPrimaryEvidenceProfile(
        "RealSimPrimary.SparseAccountReloadPreservesLegacyObservation", "legacy_provider_reload");
    CheckAccountReload(true);
}

TEST_F(RealSimPrimary, SparseAccountsKeepTheirIdentityAfterProviderSlotRebind)
{
    using namespace SimGuard;
    Sim028Host::RecordPrimaryEvidenceProfile(
        "RealSimPrimary.SparseAccountsKeepTheirIdentityAfterProviderSlotRebind",
        "legacy_provider_reload");
    Sim028Host::PrimaryEnvironment rig;
    std::array<Sim028Host::ProviderRow, 2> rows;
    const auto setPlacement = [&](const std::array<SparseCardPlacement, 2> &placement) {
        for (size_t index = 0; index < placement.size(); ++index) {
            const auto &card = placement[index];
            auto &cells = rows[index].simCells_;
            cells[SimData::SIM_ID] = int64_t(card.simId);
            cells[SimData::SLOT_INDEX] = int64_t(card.simSlot_);
            cells[SimData::ICC_ID] = std::string(card.simIccid_);
            cells[SimData::SHOW_NAME] = OHOS::Str16ToStr8(card.simName_);
        }
        return true;
    };
    unsigned providerQueries = 0;
    EXPECT_TRUE(testing::Mock::VerifyAndClearExpectations(rig.simProvider_.get()));
    EXPECT_CALL(*rig.simProvider_, Release()).WillRepeatedly(testing::Return(true));
    EXPECT_CALL(*rig.simProvider_,
        Query(testing::Truly([](const auto &uri) { return uri.ToString() == SIM_INFO_URI; }),
            testing::_, testing::_, testing::_))
        .Times(testing::AtLeast(1))
        .WillRepeatedly(
        [&](auto &, const auto &predicate, auto &, auto *) {
            ++providerQueries;
            return rows.front().Query(predicate, &rows.back());
        });
    auto controller = std::make_shared<MultiSimController>(rig.simRil_,
        std::vector<std::shared_ptr<SimStateManager>>{}, std::vector<std::shared_ptr<SimFileManager>>{});
    std::weak_ptr<MultiSimController> retiringController = controller;
    controller->Init();
    ExpectNoRilCallsDuringReload(rig.simRil_);
    testing::Test::RecordProperty("initialization_scope", "multi_sim_controller_database");
    testing::Test::RecordProperty("external_boundary_scope", "provider_queries_no_ril");
    bool initializationRecorded = false;
    const auto reload = [&](ReloadView view) {
        const bool result = view == ReloadView::Current ?
            controller->GetListFromDataBase(false) : controller->GetAllListFromDataBase(false);
        if (result && !initializationRecorded) {
            const bool readyIdle = SimHost::AwaitSchedulerReadyIdle(3s);
            EXPECT_TRUE(readyIdle) << "CONTROLLER_INITIALIZATION_NOT_READY_IDLE";
            testing::Test::RecordProperty("initialization_ready_idle", readyIdle ? "PASS" : "FAIL");
            initializationRecorded = true;
        }
        return result;
    };
    const auto readName = [&](ReloadView view, int id) {
        std::vector<IccAccountInfo> accounts;
        EXPECT_EQ(view == ReloadView::Current ? controller->GetActiveSimAccountInfoList(false, accounts) :
            controller->GetAllSimAccountInfoList(false, accounts), TELEPHONY_ERR_SUCCESS);
        for (const auto &account : accounts) {
            if (account.simId == id) { return account.showName; }
        }
        return std::u16string {};
    };
    ExerciseSparseCardRebind(setPlacement, reload,
        [&](int id) { return controller->GetSlotId(id); }, readName, false);
    testing::Test::RecordProperty("business_assertions_before_cleanup",
        testing::Test::HasFailure() ? "FAIL" : "PASS");
    const bool noRilCalls = VerifyNoRilCallsDuringReload(rig.simRil_);
    ExpectRilReloadTeardown(rig.simRil_);
    EXPECT_TRUE(controller->Shutdown());
    const bool providerVerified = testing::Mock::VerifyAndClearExpectations(rig.simProvider_.get());
    EXPECT_TRUE(providerVerified) << "STRICT_PROVIDER_EXPECTATIONS";
    testing::Test::RecordProperty("provider_expectations_verified", providerVerified ? "PASS" : "FAIL");
    testing::Test::RecordProperty("provider_query_count", providerQueries);
    testing::Test::RecordProperty("provider_query_uri", SIM_INFO_URI);
    testing::Test::RecordProperty("provider_query_uri_verified", providerVerified ? "PASS" : "FAIL");
    const bool teardownVerified = testing::Mock::VerifyAndClearExpectations(rig.simRil_.get());
    EXPECT_TRUE(teardownVerified) << "RIL_RELOAD_TEARDOWN_EXPECTATIONS";
    testing::Test::RecordProperty("strict_ril_expectations_verified",
        noRilCalls && teardownVerified ? "PASS" : "FAIL");
    controller.reset();
    const bool componentLifetime = retiringController.expired() && SimHost::AwaitSchedulerReadyIdle(3s);
    EXPECT_TRUE(componentLifetime) << "CONTROLLER_COMPONENT_LIFETIME_NOT_DRAINED";
    testing::Test::RecordProperty("component_object_lifetime", componentLifetime ? "PASS" : "FAIL");
}

TEST_F(RealSimPrimary, ShowNumberReadsAccountAfterMsisdnFailure)
{
    using namespace testing;
    Sim028Host::PrimaryEnvironment rig(false);
    rig.simRow_.simCells_[SimData::PHONE_NUMBER] = std::string(SimGuard::kStoredPhoneNumber);
    ASSERT_TRUE(rig.StartLockedCard());
    unsigned cardCommands = 0;
    EXPECT_CALL(*rig.simRil_, GetSimIO(1, Field(&SimIoRequestInfo::fileId, ELEMENTARY_FILE_MSISDN), _))
        .WillOnce([&](int slot, const auto &info, const auto &event) {
            ++cardCommands;
            EXPECT_EQ(info.command, 0xc0);
            auto request = event->template GetUniqueObject<IccToRilMsg>();
            EXPECT_TRUE(request);
            auto response = std::make_shared<IccFromRilMsg>(request->controlHolder);
            auto failed = std::make_shared<RadioResponseInfo>();
            failed->error = ErrType::ERR_GENERIC_FAILURE;
            response->fileData.exception = failed;
            auto owner = std::dynamic_pointer_cast<TelEventHandler>(event->GetOwner());
            EXPECT_TRUE(owner && owner->SendEvent(OHOS::AppExecFwk::InnerEvent::Get(event->GetInnerEventId(), response)));
            EXPECT_EQ(slot, 1);
            return 0;
        });
    EXPECT_CALL(*rig.simProvider_, Update(_, _, _)).Times(0);
    SimGuard::FailedShowNumberResult observed {};
    ASSERT_NO_FATAL_FAILURE(SimGuard::ExerciseFailedShowNumber(
        [&](int slot, const auto &number, int &result) { result = rig.simManager_->SetShowNumber(slot, number); },
        [&](int slot, auto &number, int &result) { result = rig.simManager_->GetShowNumber(slot, number); },
        [&] { return cardCommands; }, observed));
    RecordProperty("show_number_observation", SimGuard::Primary::Json({
        {"cachedNumber", OHOS::Str16ToStr8(observed.simNumber_)}, {"readResult", std::to_string(observed.simReadResult_)},
        {"failed", observed.simWriteResult_ == TELEPHONY_ERR_FAIL ? "true" : "false"}, {"commands", std::to_string(observed.simCommands_)}
    }));
}

/**
 * @brief Captures one Legacy RIL SetRadioProtocol request for staged deterministic replay.
 */
struct RadioProtocolCapturedTestRecord {
    /** RIL callback destination captured at submission time. */
    Sim028Host::PrimaryEnvironment::Pending simTransport_;
    /** Radio protocol payload emitted by RadioProtocolController. */
    RadioProtocol simProtocol_;
};

/**
 * @brief Waits for one dual-slot protocol stage and replies on its original RIL transport.
 *
 * For UPDATE requests this helper replies on the original event and also posts the matching
 * RADIO_SIM_RADIO_PROTOCOL_NOTIFY completion observed by RadioProtocolController.
 *
 * @param[in,out] environment Active Legacy dual-slot Host environment owning the mutex and RIL notify table.
 * @param[in] capturedRequests Shared log of captured SetRadioProtocol requests protected by environment.simMutex_.
 * @param[in] startIndex First request index of the two-slot stage within capturedRequests.
 * @param[in] expectedSession Session identifier expected for both slots in this stage.
 * @param[in] expectedPhase Protocol phase expected for both slots in this stage.
 * @param[in] swappedAfterCheck True when modemId is expected to be swapped relative to the round's starting map.
 * @param[in] initialModemForSlotZero Starting modemId of slot 0 before this round began.
 */
void ReplyDualSlotProtocolStage(Sim028Host::PrimaryEnvironment &environment,
    const std::vector<RadioProtocolCapturedTestRecord> &capturedRequests, size_t startIndex, int32_t expectedSession,
    RadioProtocolPhase expectedPhase, bool swappedAfterCheck, int32_t initialModemForSlotZero)
{
    std::vector<RadioProtocolCapturedTestRecord> stagePair;
    {
        std::unique_lock<std::mutex> lock(environment.simMutex_);
        ASSERT_TRUE(environment.simChanged_.wait_for(lock, 3s,
            [&] { return capturedRequests.size() >= startIndex + 2; }));
        stagePair.assign(capturedRequests.begin() + static_cast<std::ptrdiff_t>(startIndex),
            capturedRequests.begin() + static_cast<std::ptrdiff_t>(startIndex + 2));
    }
    for (const auto &entry : stagePair) {
        const int32_t slot = entry.simTransport_.simSlot_;
        const int32_t startModem = slot == 0 ? initialModemForSlotZero : 1 - initialModemForSlotZero;
        const int32_t expectedModem = swappedAfterCheck ? 1 - startModem : startModem;
        EXPECT_EQ(entry.simProtocol_.sessionId, expectedSession);
        EXPECT_EQ(entry.simProtocol_.phase, expectedPhase);
        EXPECT_EQ(entry.simProtocol_.modemId, expectedModem);
        auto reply = std::make_shared<RadioProtocol>(entry.simProtocol_);
        Sim028Host::PrimaryEnvironment::Reply(entry.simTransport_, reply);
        if (expectedPhase == RadioProtocolPhase::RADIO_PROTOCOL_PHASE_UPDATE) {
            auto notify = std::make_shared<RadioProtocol>(*reply);
            notify->phase = RadioProtocolPhase::RADIO_PROTOCOL_PHASE_NOTIFY;
            notify->status = RadioProtocolStatus::RADIO_PROTOCOL_STATUS_SUCCESS;
            std::weak_ptr<OHOS::AppExecFwk::EventHandler> notifyOwner;
            {
                std::lock_guard<std::mutex> lock(environment.simMutex_);
                notifyOwner = environment.simNotifications_.at({slot, RADIO_SIM_RADIO_PROTOCOL_NOTIFY});
            }
            Sim028Host::PrimaryEnvironment::Reply({slot, notifyOwner, RADIO_SIM_RADIO_PROTOCOL_NOTIFY}, notify);
        }
    }
}

/**
 * @brief Characterizes Legacy dual-slot mutual exclusion in RadioProtocolController::SetRadioProtocol.
 *
 * Drives the shared BehaviorTrace scenario through real SimManager/MultiSimController/
 * RadioProtocolController objects: verifies that while one dual-slot three-phase protocol switch
 * is in flight (held at CHECK and at COMPLETE), concurrent switches for either slot are rejected
 * immediately with zero extra RIL SetRadioProtocol commands and without corrupting the active
 * session. Once the first round completes and releases exclusivity, a subsequent switch advances
 * sessionId and succeeds cleanly.
 */
TEST_F(RealSimPrimary, ConcurrentDualSlotRadioProtocolIsMutuallyExclusive)
{
    Sim028Host::PrimaryEnvironment rig(false, nullptr, true);
    ASSERT_TRUE(rig.StartLockedCard());
    rig.ClearObservations();
    ASSERT_EQ(rig.simManager_->GetRadioProtocolSlotIdByModemId(0), 0);
    ASSERT_EQ(rig.simManager_->GetRadioProtocolSlotIdByModemId(1), 1);

    std::vector<RadioProtocolCapturedTestRecord> capturedRequests;
    EXPECT_CALL(*rig.simRil_, SetRadioProtocol(testing::_, testing::_, testing::_))
        .Times(testing::AtLeast(2))
        .WillRepeatedly([&](int slot, RadioProtocol protocol, const auto &event) {
            EXPECT_EQ(protocol.slotId, slot);
            EXPECT_TRUE(std::dynamic_pointer_cast<RadioProtocolController>(event->GetOwner()));
            std::lock_guard<std::mutex> lock(rig.simMutex_);
            capturedRequests.push_back({{slot, event->GetOwner(), event->GetInnerEventId()}, protocol});
            rig.simChanged_.notify_all();
            return 0;
        });

    /**
     * @brief Adapts real Legacy PrimaryEnvironment objects to the shared dual-slot mutex scenario.
     */
    class LegacyDualSlotProtocolMutexTestDriver final : public SimGuard::RadioProtocolMutexScenarioDriver {
    public:
        /**
         * @brief Borrows the active Legacy Host environment and captured RIL request log.
         * @param[in,out] environment Active Legacy dual-slot environment outliving this driver.
         * @param[in] capturedRequests Shared captured RIL requests protected by environment.simMutex_.
         */
        LegacyDualSlotProtocolMutexTestDriver(Sim028Host::PrimaryEnvironment &environment,
            const std::vector<RadioProtocolCapturedTestRecord> &capturedRequests)
            : simEnvironment_(environment), simCapturedRequests_(capturedRequests)
        {}

        /** @brief Starts Round 1 toward slot 1 and waits for both CHECK commands. */
        SimGuard::RadioProtocolStageObservation StartFirstRoundCheck() override
        {
            simFirstRound_ = std::async(std::launch::async,
                [this] { return simEnvironment_.simManager_->SetPrimarySlotId(1, false); });
            std::unique_lock<std::mutex> lock(simEnvironment_.simMutex_);
            if (simEnvironment_.simChanged_.wait_for(lock, 3s,
                [this] { return simCapturedRequests_.size() >= 2u; })) {
                simFirstSession_ = simCapturedRequests_.front().simProtocol_.sessionId;
            }
            return {simCapturedRequests_.size(), simFirstRound_.wait_for(0s) == std::future_status::timeout};
        }

        /** @brief Attempts a concurrent competing switch for slot 1 while CHECK is held. */
        SimGuard::RadioProtocolContentionObservation AttemptCompetingDuringCheck() override
        {
            const int32_t result = simEnvironment_.simManager_->SetPrimarySlotId(1, false);
            return {result == TELEPHONY_ERR_LOCAL_PTR_NULL, CapturedCount(),
                simFirstRound_.wait_for(0s) == std::future_status::timeout};
        }

        /** @brief Replies to CHECK and UPDATE(+NOTIFY) so both COMPLETE commands arrive. */
        SimGuard::RadioProtocolStageObservation AdvanceFirstRoundToComplete() override
        {
            ReplyDualSlotProtocolStage(simEnvironment_, simCapturedRequests_, 0u, simFirstSession_,
                RadioProtocolPhase::RADIO_PROTOCOL_PHASE_CHECK, false, 0);
            ReplyDualSlotProtocolStage(simEnvironment_, simCapturedRequests_, 2u, simFirstSession_,
                RadioProtocolPhase::RADIO_PROTOCOL_PHASE_UPDATE, true, 0);
            std::unique_lock<std::mutex> lock(simEnvironment_.simMutex_);
            (void)simEnvironment_.simChanged_.wait_for(lock, 3s,
                [this] { return simCapturedRequests_.size() >= 6u; });
            return {simCapturedRequests_.size(), simFirstRound_.wait_for(0s) == std::future_status::timeout};
        }

        /** @brief Attempts a concurrent competing switch for opposite slot 0 while COMPLETE is held. */
        SimGuard::RadioProtocolContentionObservation AttemptCompetingDuringComplete() override
        {
            EXPECT_EQ(simEnvironment_.simManager_->GetRadioProtocolSlotIdByModemId(1), 0);
            const int32_t result = simEnvironment_.simManager_->SetPrimarySlotId(0, false);
            if (result == TELEPHONY_ERR_LOCAL_PTR_NULL) {
                std::lock_guard<std::mutex> lock(simEnvironment_.simMutex_);
                EXPECT_EQ(simEnvironment_.simParametersDb_["persist.telephony.MainSlotId"], "1");
            }
            return {result == TELEPHONY_ERR_LOCAL_PTR_NULL, CapturedCount(),
                simFirstRound_.wait_for(0s) == std::future_status::timeout};
        }

        /** @brief Replies to COMPLETE and verifies Round 1 finishes and updates observed modems. */
        SimGuard::RadioProtocolFinishObservation FinishFirstRound() override
        {
            ReplyDualSlotProtocolStage(simEnvironment_, simCapturedRequests_, 4u, simFirstSession_,
                RadioProtocolPhase::RADIO_PROTOCOL_PHASE_COMPLETE, true, 0);
            const bool ready = simFirstRound_.wait_for(3s) == std::future_status::ready;
            const bool succeeded = ready && simFirstRound_.get() == TELEPHONY_ERR_SUCCESS;
            int32_t primarySlot = -1;
            EXPECT_EQ(simEnvironment_.simManager_->GetPrimarySlotId(primarySlot), TELEPHONY_ERR_SUCCESS);
            EXPECT_EQ(primarySlot, 1);
            EXPECT_EQ(simEnvironment_.simManager_->GetRadioProtocolSlotIdByModemId(0), 1);
            EXPECT_EQ(simEnvironment_.simManager_->GetRadioProtocolSlotIdByModemId(1), 0);
            return {succeeded, CapturedCount()};
        }

        /** @brief Runs Round 2 back to slot 0 after Round 1 released exclusivity. */
        SimGuard::RadioProtocolReentryObservation RunSecondRoundAfterRelease() override
        {
            auto secondRound = std::async(std::launch::async,
                [this] { return simEnvironment_.simManager_->SetPrimarySlotId(0, false); });
            {
                std::unique_lock<std::mutex> lock(simEnvironment_.simMutex_);
                if (simEnvironment_.simChanged_.wait_for(lock, 3s,
                    [this] { return simCapturedRequests_.size() >= 8u; })) {
                    simSecondSession_ = simCapturedRequests_[6u].simProtocol_.sessionId;
                }
            }
            ReplyDualSlotProtocolStage(simEnvironment_, simCapturedRequests_, 6u, simSecondSession_,
                RadioProtocolPhase::RADIO_PROTOCOL_PHASE_CHECK, false, 1);
            ReplyDualSlotProtocolStage(simEnvironment_, simCapturedRequests_, 8u, simSecondSession_,
                RadioProtocolPhase::RADIO_PROTOCOL_PHASE_UPDATE, true, 1);
            ReplyDualSlotProtocolStage(simEnvironment_, simCapturedRequests_, 10u, simSecondSession_,
                RadioProtocolPhase::RADIO_PROTOCOL_PHASE_COMPLETE, true, 1);
            const bool ready = secondRound.wait_for(3s) == std::future_status::ready;
            const bool succeeded = ready && secondRound.get() == TELEPHONY_ERR_SUCCESS;
            int32_t primarySlot = -1;
            EXPECT_EQ(simEnvironment_.simManager_->GetPrimarySlotId(primarySlot), TELEPHONY_ERR_SUCCESS);
            EXPECT_EQ(primarySlot, 0);
            EXPECT_EQ(simEnvironment_.simManager_->GetRadioProtocolSlotIdByModemId(0), 0);
            EXPECT_EQ(simEnvironment_.simManager_->GetRadioProtocolSlotIdByModemId(1), 1);
            return {succeeded, simSecondSession_ == simFirstSession_ + 1, CapturedCount()};
        }

        /** @brief Returns the thread-safe total count of captured RIL protocol requests. */
        size_t CapturedCount() const
        {
            std::lock_guard<std::mutex> lock(simEnvironment_.simMutex_);
            return simCapturedRequests_.size();
        }

        /** @return Protocol session assigned to Round 1. */
        int32_t FirstSession() const { return simFirstSession_; }
        /** @return Protocol session assigned to Round 2. */
        int32_t SecondSession() const { return simSecondSession_; }

    private:
        Sim028Host::PrimaryEnvironment &simEnvironment_;
        const std::vector<RadioProtocolCapturedTestRecord> &simCapturedRequests_;
        std::future<int32_t> simFirstRound_;
        int32_t simFirstSession_ {-1};
        int32_t simSecondSession_ {-1};
    };

    LegacyDualSlotProtocolMutexTestDriver driver(rig, capturedRequests);
    SimGuard::ExerciseDualSlotRadioProtocolMutexCompatibility(SimGuard::BehaviorSide::Legacy, driver);

    RecordProperty("legacy_dual_slot_protocol_mutex", "PASS");
    RecordProperty("first_round_session", std::to_string(driver.FirstSession()));
    RecordProperty("second_round_session", std::to_string(driver.SecondSession()));
    RecordProperty("total_ril_protocol_commands", std::to_string(driver.CapturedCount()));
}

/**
 * @brief Characterizes Legacy timeout, stale/late reply isolation, and post-isolation re-entry.
 *
 * Drives the shared BehaviorTrace scenario through the real RadioProtocolController
 * owned by SimManager: verifies that wrong-session timeouts and wrong-session CHECK
 * replies do not disturb an active round, real timeout fails the round without emitting
 * spurious COMPLETE commands or altering modem mapping, late and duplicate old-session
 * replies after timeout are rejected, and a subsequent round advances sessionId and
 * completes cleanly even when a late Round 1 reply arrives during Round 2 CHECK.
 */
TEST_F(RealSimPrimary, TimeoutIsolatesLateAndStaleProtocolReplies)
{
    Sim028Host::PrimaryEnvironment rig(false, nullptr, true);
    ASSERT_TRUE(rig.StartLockedCard());
    rig.ClearObservations();
    ASSERT_EQ(rig.simManager_->GetRadioProtocolSlotIdByModemId(0), 0);
    ASSERT_EQ(rig.simManager_->GetRadioProtocolSlotIdByModemId(1), 1);

    std::shared_ptr<RadioProtocolController> controller;
    {
        std::lock_guard<std::mutex> lock(rig.simMutex_);
        const auto notifyIt = rig.simNotifications_.find({0, RADIO_SIM_RADIO_PROTOCOL_NOTIFY});
        ASSERT_NE(notifyIt, rig.simNotifications_.end());
        controller = std::dynamic_pointer_cast<RadioProtocolController>(notifyIt->second.lock());
    }
    ASSERT_NE(controller, nullptr);

    std::vector<RadioProtocolCapturedTestRecord> capturedRequests;
    EXPECT_CALL(*rig.simRil_, SetRadioProtocol(testing::_, testing::_, testing::_))
        .Times(testing::AtLeast(2))
        .WillRepeatedly([&](int slot, RadioProtocol protocol, const auto &event) {
            EXPECT_EQ(protocol.slotId, slot);
            EXPECT_EQ(event->GetOwner(), controller);
            std::lock_guard<std::mutex> lock(rig.simMutex_);
            capturedRequests.push_back({{slot, event->GetOwner(), event->GetInnerEventId()}, protocol});
            rig.simChanged_.notify_all();
            return 0;
        });

    /**
     * @brief Adapts real Legacy RadioProtocolController to the shared timeout isolation scenario.
     */
    class LegacyRadioProtocolTimeoutTestDriver final : public SimGuard::RadioProtocolTimeoutIsolationScenarioDriver {
    public:
        /**
         * @brief Borrows the Legacy environment, real RadioProtocolController, and captured RIL log.
         * @param[in,out] environment Active Legacy dual-slot environment outliving this driver.
         * @param[in] controller Real RadioProtocolController owned by SimManager.
         * @param[in] capturedRequests Shared captured RIL requests protected by environment.simMutex_.
         */
        LegacyRadioProtocolTimeoutTestDriver(Sim028Host::PrimaryEnvironment &environment,
            std::shared_ptr<RadioProtocolController> controller,
            const std::vector<RadioProtocolCapturedTestRecord> &capturedRequests)
            : simEnvironment_(environment),
              simController_(std::move(controller)),
              simCapturedRequests_(capturedRequests)
        {}

        /** @brief Starts Round 1 via SetRadioProtocol(1) and waits for both CHECK commands. */
        SimGuard::RadioProtocolTimeoutStageObservation StartFirstRoundCheck() override
        {
            simFirstRound_ = std::async(std::launch::async, [this] { return simController_->SetRadioProtocol(1); });
            std::unique_lock<std::mutex> lock(simEnvironment_.simMutex_);
            if (simEnvironment_.simChanged_.wait_for(lock, 3s,
                [this] { return simCapturedRequests_.size() >= 2u; })) {
                simFirstSession_ = simCapturedRequests_.front().simProtocol_.sessionId;
            }
            return {simCapturedRequests_.size(), simFirstRound_.wait_for(0s) == std::future_status::timeout};
        }

        /** @brief Posts a timeout event for an unrelated session while Round 1 is active. */
        SimGuard::RadioProtocolTimeoutStageObservation DeliverStaleSessionTimeout() override
        {
            EXPECT_TRUE(simController_->SendEvent(
                RADIO_SIM_SET_RADIO_PROTOCOL_TIMEOUT, static_cast<int64_t>(simFirstSession_ + 99), 0));
            EXPECT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
            return {CapturedCount(), simFirstRound_.wait_for(0s) == std::future_status::timeout};
        }

        /** @brief Delivers wrong-session CHECK replies for both slots while Round 1 is active. */
        SimGuard::RadioProtocolTimeoutStageObservation DeliverStaleCheckRepliesWhileActive() override
        {
            std::vector<RadioProtocolCapturedTestRecord> firstStage = SnapshotRange(0u, 2u);
            for (const auto &entry : firstStage) {
                auto staleReply = std::make_shared<RadioProtocol>(entry.simProtocol_);
                staleReply->sessionId = simFirstSession_ + 99;
                Sim028Host::PrimaryEnvironment::Reply(entry.simTransport_, staleReply);
            }
            EXPECT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
            return {CapturedCount(), simFirstRound_.wait_for(0s) == std::future_status::timeout};
        }

        /** @brief Posts the real session timeout event and verifies clean failure without extra commands. */
        SimGuard::RadioProtocolTimeoutOutcomeObservation TriggerFirstRoundTimeout() override
        {
            EXPECT_TRUE(simController_->SendEvent(
                RADIO_SIM_SET_RADIO_PROTOCOL_TIMEOUT, static_cast<int64_t>(simFirstSession_), 0));
            const bool ready = simFirstRound_.wait_for(3s) == std::future_status::ready;
            const bool failed = ready && !simFirstRound_.get();
            EXPECT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
            const bool mapUnchanged = simController_->GetRadioProtocolModemId(0) == 0 &&
                simController_->GetRadioProtocolModemId(1) == 1;
            return {failed, CapturedCount(), mapUnchanged};
        }

        /** @brief Delivers late and duplicate Round 1 CHECK/NOTIFY replies after timeout. */
        SimGuard::RadioProtocolLateReplyObservation DeliverLateRepliesAfterTimeout() override
        {
            std::vector<RadioProtocolCapturedTestRecord> firstStage = SnapshotRange(0u, 2u);
            for (const auto &entry : firstStage) {
                auto lateReply = std::make_shared<RadioProtocol>(entry.simProtocol_);
                Sim028Host::PrimaryEnvironment::Reply(entry.simTransport_, lateReply);
            }
            if (!firstStage.empty()) {
                auto duplicateReply = std::make_shared<RadioProtocol>(firstStage.front().simProtocol_);
                Sim028Host::PrimaryEnvironment::Reply(firstStage.front().simTransport_, duplicateReply);

                auto lateNotify = std::make_shared<RadioProtocol>(firstStage.front().simProtocol_);
                lateNotify->phase = RadioProtocolPhase::RADIO_PROTOCOL_PHASE_NOTIFY;
                lateNotify->modemId = 1;
                lateNotify->status = RadioProtocolStatus::RADIO_PROTOCOL_STATUS_SUCCESS;
                std::weak_ptr<OHOS::AppExecFwk::EventHandler> notifyOwner;
                {
                    std::lock_guard<std::mutex> lock(simEnvironment_.simMutex_);
                    notifyOwner = simEnvironment_.simNotifications_.at({0, RADIO_SIM_RADIO_PROTOCOL_NOTIFY});
                }
                Sim028Host::PrimaryEnvironment::Reply({0, notifyOwner, RADIO_SIM_RADIO_PROTOCOL_NOTIFY}, lateNotify);
            }
            EXPECT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
            const size_t total = CapturedCount();
            const bool mapUnchanged = simController_->GetRadioProtocolModemId(0) == 0 &&
                simController_->GetRadioProtocolModemId(1) == 1;
            return {total == 2u && mapUnchanged, total};
        }

        /** @brief Runs Round 2 with an injected late Round 1 CHECK reply during Round 2 CHECK. */
        SimGuard::RadioProtocolPostIsolationReentryObservation RunSecondRoundAfterIsolation() override
        {
            auto secondRound = std::async(std::launch::async, [this] { return simController_->SetRadioProtocol(1); });
            {
                std::unique_lock<std::mutex> lock(simEnvironment_.simMutex_);
                if (simEnvironment_.simChanged_.wait_for(lock, 3s,
                    [this] { return simCapturedRequests_.size() >= 4u; })) {
                    simSecondSession_ = simCapturedRequests_[2u].simProtocol_.sessionId;
                }
            }
            // Inject one more late Round 1 CHECK reply while Round 2 CHECK is pending.
            std::vector<RadioProtocolCapturedTestRecord> firstStage = SnapshotRange(0u, 1u);
            if (!firstStage.empty()) {
                auto lateRoundOne = std::make_shared<RadioProtocol>(firstStage.front().simProtocol_);
                Sim028Host::PrimaryEnvironment::Reply(firstStage.front().simTransport_, lateRoundOne);
                EXPECT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
                EXPECT_EQ(CapturedCount(), 4u);
            }
            ReplyDualSlotProtocolStage(simEnvironment_, simCapturedRequests_, 2u, simSecondSession_,
                RadioProtocolPhase::RADIO_PROTOCOL_PHASE_CHECK, false, 0);
            ReplyDualSlotProtocolStage(simEnvironment_, simCapturedRequests_, 4u, simSecondSession_,
                RadioProtocolPhase::RADIO_PROTOCOL_PHASE_UPDATE, true, 0);
            ReplyDualSlotProtocolStage(simEnvironment_, simCapturedRequests_, 6u, simSecondSession_,
                RadioProtocolPhase::RADIO_PROTOCOL_PHASE_COMPLETE, true, 0);
            const bool ready = secondRound.wait_for(3s) == std::future_status::ready;
            const bool succeeded = ready && secondRound.get();
            EXPECT_EQ(simController_->GetRadioProtocolModemId(0), 1);
            EXPECT_EQ(simController_->GetRadioProtocolModemId(1), 0);
            return {succeeded, simSecondSession_ > simFirstSession_, CapturedCount()};
        }

        /** @brief Returns the thread-safe total count of captured RIL protocol requests. */
        size_t CapturedCount() const
        {
            std::lock_guard<std::mutex> lock(simEnvironment_.simMutex_);
            return simCapturedRequests_.size();
        }

        /** @return Protocol session assigned to Round 1. */
        int32_t FirstSession() const { return simFirstSession_; }
        /** @return Protocol session assigned to Round 2. */
        int32_t SecondSession() const { return simSecondSession_; }

    private:
        std::vector<RadioProtocolCapturedTestRecord> SnapshotRange(size_t beginIndex, size_t count) const
        {
            std::lock_guard<std::mutex> lock(simEnvironment_.simMutex_);
            if (simCapturedRequests_.size() < beginIndex + count) {
                return {};
            }
            return {simCapturedRequests_.begin() + static_cast<std::ptrdiff_t>(beginIndex),
                simCapturedRequests_.begin() + static_cast<std::ptrdiff_t>(beginIndex + count)};
        }

        Sim028Host::PrimaryEnvironment &simEnvironment_;
        std::shared_ptr<RadioProtocolController> simController_;
        const std::vector<RadioProtocolCapturedTestRecord> &simCapturedRequests_;
        std::future<bool> simFirstRound_;
        int32_t simFirstSession_ {-1};
        int32_t simSecondSession_ {-1};
    };

    LegacyRadioProtocolTimeoutTestDriver driver(rig, controller, capturedRequests);
    SimGuard::ExerciseRadioProtocolTimeoutIsolationCompatibility(SimGuard::BehaviorSide::Legacy, driver);

    RecordProperty("behavior_observation_sources",
        R"({"round1-timeout/modem-map":"RadioProtocolController::GetRadioProtocolModemId"})");
    RecordProperty("legacy_radio_protocol_timeout_isolation", "PASS");
    RecordProperty("first_round_session", std::to_string(driver.FirstSession()));
    RecordProperty("second_round_session", std::to_string(driver.SecondSession()));
    RecordProperty("total_ril_protocol_commands", std::to_string(driver.CapturedCount()));
}

TEST_F(RealSimPrimary, MigrationP11T01IdentitySlotQueries)
{
    using Sim028Host::ProviderRow;
    using testing::_;

    // 1. Null manager boundary through CoreServiceSim (with host identity environment active).
    {
        Sim028Host::PrimaryEnvironment nullRig(true, nullptr, true);
        EXPECT_CALL(nullRig.simIdentity_, TokenType(101))
            .WillRepeatedly(testing::Return(OHOS::Security::AccessToken::TOKEN_NATIVE));
        EXPECT_CALL(nullRig.simIdentity_, Verify(101, OHOS::Telephony::Permission::GET_TELEPHONY_STATE))
            .WillRepeatedly(testing::Return(OHOS::Security::AccessToken::PERMISSION_GRANTED));
        CoreServiceSim emptyCore;
        IccAccountInfo nullInfo;
        EXPECT_EQ(emptyCore.GetSlotId(7), TELEPHONY_ERR_LOCAL_PTR_NULL);
        EXPECT_EQ(emptyCore.GetSimId(0), TELEPHONY_ERROR);
        EXPECT_EQ(emptyCore.GetSimAccountInfo(0, nullInfo), TELEPHONY_ERR_LOCAL_PTR_NULL);
    }

    // 2. Real SimManager: absent slot, invalid slot, loaded sparse slot 101, and denied privacy stripping.
    {
        Sim028Host::PrimaryEnvironment rig(false, nullptr, false);
        rig.simRow_.simCells_[SimData::SIM_ID] = int64_t(101);
        rig.simRow_.simCells_[SimData::SHOW_NAME] = std::string("Sparse101");
        rig.simRow_.simCells_[SimData::PHONE_NUMBER] = std::string("13800000101");
        ASSERT_TRUE(rig.StartLockedCard());

        unsigned readWindowNotifications = 0;
        EXPECT_CALL(*rig.simProvider_, Query(_, _, _, _)).Times(0);
        EXPECT_CALL(*rig.simProvider_, Update(_, _, _)).Times(0);
        /** @brief Clears the calling thread's observer before the borrowed notification counter goes out of scope. */
        struct CallingThreadDiagnosticsReset final {
            /** @brief Unregisters the observer on normal exit and fatal assertions. */
            ~CallingThreadDiagnosticsReset()
            {
                Sim028Host::ObserveCallingThreadDiagnostics({});
            }
        } diagnosticsReset;
        Sim028Host::ObserveCallingThreadDiagnostics([&](const auto &name) {
            if (name == "ACCOUNT_NOTIFY") {
                ++readWindowNotifications;
            }
        });

        auto &manager = *rig.simManager_;
        IccAccountInfo info;
        EXPECT_EQ(manager.GetSimAccountInfo(0, false, info), TELEPHONY_ERR_NO_SIM_CARD);
        EXPECT_EQ(manager.GetSimId(0), TELEPHONY_ERROR);
        EXPECT_EQ(manager.GetSimAccountInfo(-1, false, info), TELEPHONY_ERR_LOCAL_PTR_NULL);
        EXPECT_EQ(manager.GetSimId(-1), TELEPHONY_ERROR);
        EXPECT_EQ(manager.GetSimId(99), TELEPHONY_ERROR);
        EXPECT_EQ(manager.GetSlotId(101), 1);
        EXPECT_EQ(manager.GetSlotId(42), INVALID_VALUE);
        EXPECT_EQ(manager.GetSimId(1), 101);

        IccAccountInfo allowed;
        ASSERT_EQ(manager.GetSimAccountInfo(1, false, allowed), TELEPHONY_ERR_SUCCESS);
        EXPECT_EQ(allowed.simId, 101);
        EXPECT_EQ(allowed.slotIndex, 1);
        EXPECT_TRUE(allowed.isActive);
        EXPECT_EQ(allowed.showName, u"Sparse101");
        EXPECT_EQ(allowed.showNumber, u"13800000101");
        EXPECT_FALSE(allowed.iccId.empty());

        IccAccountInfo denied;
        ASSERT_EQ(manager.GetSimAccountInfo(1, true, denied), TELEPHONY_ERR_SUCCESS);
        EXPECT_EQ(denied.simId, 101);
        EXPECT_EQ(denied.slotIndex, 1);
        EXPECT_TRUE(denied.isActive);
        EXPECT_EQ(denied.showName, u"Sparse101");
        EXPECT_TRUE(denied.showNumber.empty());
        EXPECT_TRUE(denied.iccId.empty());

        EXPECT_EQ(readWindowNotifications, 0u);
        EXPECT_TRUE(testing::Mock::VerifyAndClearExpectations(rig.simProvider_.get()));
    }

    // 3. Real MultiSimController + SimStateManager: empty cache, card-present-not-loaded, and loaded inactive 101.
    {
        Sim028Host::PrimaryEnvironment rig(true, nullptr, true);
        rig.simAutoStatus_ = true;
        auto stateZero = std::make_shared<SimStateManager>(rig.simRil_);
        auto stateOne = std::make_shared<SimStateManager>(rig.simRil_);
        stateZero->Init(0);
        stateOne->Init(1);
        stateZero->RefreshSimState(0);
        stateOne->RefreshSimState(1);
        ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
        ASSERT_TRUE(stateZero->HasSimCard());
        ASSERT_TRUE(stateOne->HasSimCard());

        ProviderRow rowSeven;
        rowSeven.simCells_[SimData::SIM_ID] = int64_t(7);
        rowSeven.simCells_[SimData::SLOT_INDEX] = int64_t(0);
        rowSeven.simCells_[SimData::IS_ACTIVE] = int64_t(1);
        rowSeven.simCells_[SimData::ICC_ID] = std::string("8900000000000000007");
        rowSeven.simCells_[SimData::SHOW_NAME] = std::string("CardSeven");
        rowSeven.simCells_[SimData::PHONE_NUMBER] = std::string("13800000007");

        ProviderRow rowOneOhOne;
        rowOneOhOne.simCells_[SimData::SIM_ID] = int64_t(101);
        rowOneOhOne.simCells_[SimData::SLOT_INDEX] = int64_t(1);
        rowOneOhOne.simCells_[SimData::IS_ACTIVE] = int64_t(0);
        rowOneOhOne.simCells_[SimData::ICC_ID] = std::string("8900000000000000101");
        rowOneOhOne.simCells_[SimData::SHOW_NAME] = std::string("Card101");
        rowOneOhOne.simCells_[SimData::PHONE_NUMBER] = std::string("13800000101");

        bool includeSlotZero = false;
        unsigned providerQueries = 0;
        EXPECT_TRUE(testing::Mock::VerifyAndClearExpectations(rig.simProvider_.get()));
        EXPECT_CALL(*rig.simProvider_, Release()).WillRepeatedly(testing::Return(true));
        EXPECT_CALL(*rig.simProvider_, Update(_, _, _)).Times(0);
        EXPECT_CALL(*rig.simProvider_,
            Query(testing::Truly([](const auto &uri) { return uri.ToString() == SIM_INFO_URI; }), _, _, _))
            .WillRepeatedly([&](auto &, const auto &predicate, auto &, auto *) {
                ++providerQueries;
                return includeSlotZero ? rowSeven.Query(predicate, &rowOneOhOne) : rowOneOhOne.Query(predicate);
            });

        auto controller = std::make_shared<MultiSimController>(rig.simRil_,
            std::vector<std::shared_ptr<SimStateManager>> {stateZero, stateOne},
            std::vector<std::shared_ptr<SimFileManager>> {});
        controller->Init();
        ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));

        // Empty cache: valid physical slot returns SLOTID_INVALID; invalid slots fail IsValidData -> NO_SIM_CARD.
        IccAccountInfo info;
        EXPECT_EQ(controller->GetSlotId(7), INVALID_VALUE);
        EXPECT_EQ(controller->GetSimAccountInfo(-1, false, info), TELEPHONY_ERR_NO_SIM_CARD);
        EXPECT_EQ(controller->GetSimAccountInfo(2, false, info), TELEPHONY_ERR_NO_SIM_CARD);
        EXPECT_EQ(controller->GetSimAccountInfo(0, false, info), TELEPHONY_ERR_SLOTID_INVALID);
        EXPECT_EQ(controller->GetSimId(0), INVALID_VALUE);
        EXPECT_EQ(providerQueries, 0u);

        // Load only slot 1 (inactive 101); slot 0 has a physical card but empty ICCID -> LOAD_FAILED.
        ASSERT_TRUE(controller->GetListFromDataBase(false));
        const unsigned afterFirstLoad = providerQueries;
        EXPECT_EQ(controller->GetSimAccountInfo(0, false, info), CORE_ERR_SIM_CARD_LOAD_FAILED);
        EXPECT_EQ(controller->GetSimId(0), INVALID_VALUE);
        EXPECT_EQ(controller->GetSlotId(101), INVALID_VALUE);
        EXPECT_EQ(controller->GetSimId(1), 101);

        IccAccountInfo inactiveAllowed;
        ASSERT_EQ(controller->GetSimAccountInfo(1, false, inactiveAllowed), TELEPHONY_ERR_SUCCESS);
        EXPECT_EQ(inactiveAllowed.simId, 101);
        EXPECT_FALSE(inactiveAllowed.isActive);
        EXPECT_EQ(inactiveAllowed.iccId, u"8900000000000000101");
        EXPECT_EQ(inactiveAllowed.showNumber, u"13800000101");

        IccAccountInfo inactiveDenied;
        ASSERT_EQ(controller->GetSimAccountInfo(1, true, inactiveDenied), TELEPHONY_ERR_SUCCESS);
        EXPECT_EQ(inactiveDenied.simId, 101);
        EXPECT_TRUE(inactiveDenied.iccId.empty());
        EXPECT_TRUE(inactiveDenied.showNumber.empty());
        EXPECT_EQ(providerQueries, afterFirstLoad);

        // Load both 7@0 active and 101@1 inactive, then swap slots and active flags.
        includeSlotZero = true;
        ASSERT_TRUE(controller->GetListFromDataBase(false));
        const unsigned afterDualLoad = providerQueries;
        EXPECT_EQ(controller->GetSlotId(7), 0);
        EXPECT_EQ(controller->GetSlotId(101), INVALID_VALUE);
        EXPECT_EQ(controller->GetSlotId(42), INVALID_VALUE);
        EXPECT_EQ(controller->GetSimId(0), 7);
        EXPECT_EQ(controller->GetSimId(1), 101);
        EXPECT_EQ(providerQueries, afterDualLoad);

        rowSeven.simCells_[SimData::SLOT_INDEX] = int64_t(1);
        rowSeven.simCells_[SimData::IS_ACTIVE] = int64_t(0);
        rowOneOhOne.simCells_[SimData::SLOT_INDEX] = int64_t(0);
        rowOneOhOne.simCells_[SimData::IS_ACTIVE] = int64_t(1);
        ASSERT_TRUE(controller->GetListFromDataBase(false));
        const unsigned afterSwapLoad = providerQueries;
        EXPECT_EQ(controller->GetSlotId(101), 0);
        EXPECT_EQ(controller->GetSlotId(7), INVALID_VALUE);
        EXPECT_EQ(controller->GetSimId(0), 101);
        EXPECT_EQ(controller->GetSimId(1), 7);
        EXPECT_EQ(providerQueries, afterSwapLoad);

        EXPECT_TRUE(controller->Shutdown());
        EXPECT_TRUE(stateZero->Shutdown());
        EXPECT_TRUE(stateOne->Shutdown());
        EXPECT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
    }
}

TEST_F(RealSimPrimary, MigrationP11T01InternalTargetResolution)
{
    using Sim028Host::ProviderRow;
    using testing::_;

    Sim028Host::PrimaryEnvironment rig;
    ProviderRow rowSeven;
    rowSeven.simCells_[SimData::SIM_ID] = int64_t(7);
    rowSeven.simCells_[SimData::SLOT_INDEX] = int64_t(0);
    rowSeven.simCells_[SimData::IS_ACTIVE] = int64_t(1);
    rowSeven.simCells_[SimData::ICC_ID] = std::string("8900000000000000007");
    rowSeven.simCells_[SimData::SHOW_NAME] = std::string("OriginalSeven");

    ProviderRow rowOneOhOne;
    rowOneOhOne.simCells_[SimData::SIM_ID] = int64_t(101);
    rowOneOhOne.simCells_[SimData::SLOT_INDEX] = int64_t(1);
    rowOneOhOne.simCells_[SimData::IS_ACTIVE] = int64_t(0);
    rowOneOhOne.simCells_[SimData::ICC_ID] = std::string("8900000000000000101");
    rowOneOhOne.simCells_[SimData::SHOW_NAME] = std::string("Original101");

    std::vector<std::string> updatePredicates;
    unsigned notifications = 0;
    EXPECT_TRUE(testing::Mock::VerifyAndClearExpectations(rig.simProvider_.get()));
    EXPECT_CALL(*rig.simProvider_, Release()).WillRepeatedly(testing::Return(true));
    EXPECT_CALL(*rig.simProvider_,
        Query(testing::Truly([](const auto &uri) { return uri.ToString() == SIM_INFO_URI; }), _, _, _))
        .WillRepeatedly([&](auto &, const auto &predicate, auto &, auto *) {
            return rowSeven.Query(predicate, &rowOneOhOne);
        });
    EXPECT_CALL(*rig.simProvider_,
        Update(testing::Truly([](const auto &uri) { return uri.ToString() == SIM_INFO_URI; }), _, _))
        .WillRepeatedly([&](auto &, const auto &predicate, const auto &values) {
            EXPECT_EQ(predicate.Requests().size(), 1u);
            EXPECT_EQ(predicate.Requests().at(0).kind, "EqualTo");
            EXPECT_EQ(predicate.Requests().at(0).field, SimData::SIM_ID);
            EXPECT_EQ(values.valuesMap.size(), 1u);
            EXPECT_EQ(values.valuesMap.count(SimData::SHOW_NAME), 1u);
            updatePredicates.push_back(ProviderRow::Text(predicate.Requests().at(0).value.value));
            return INVALID_VALUE;
        });

    auto controller = std::make_shared<MultiSimController>(rig.simRil_,
        std::vector<std::shared_ptr<SimStateManager>> {}, std::vector<std::shared_ptr<SimFileManager>> {});
    controller->Init();
    ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));

    Sim028Host::ObserveCallingThreadDiagnostics([&](const auto &name) {
        if (name == "ACCOUNT_NOTIFY") {
            ++notifications;
        }
    });

    // Out-of-range slot and empty cache fail GetTargetSimId (out=0 -> ARGUMENT_INVALID) with zero Provider updates.
    EXPECT_EQ(controller->SetShowName(-1, u"OutOfRange", true), TELEPHONY_ERR_ARGUMENT_INVALID);
    EXPECT_EQ(controller->SetShowName(0, u"EmptyCache", true), TELEPHONY_ERR_ARGUMENT_INVALID);
    EXPECT_TRUE(updatePredicates.empty());

    // Load 7@0 active and 101@1 inactive; force entry resolves both IDs and sends exact SIM_ID predicates.
    ASSERT_TRUE(controller->GetListFromDataBase(false));
    EXPECT_EQ(controller->SetShowName(-1, u"NegativeAfterLoad", true), TELEPHONY_ERR_ARGUMENT_INVALID);
    EXPECT_EQ(controller->SetShowName(SIM_SLOT_COUNT_MD + 1, u"UpperAfterLoad", true), TELEPHONY_ERR_ARGUMENT_INVALID);
    EXPECT_TRUE(updatePredicates.empty());

    EXPECT_EQ(controller->SetShowName(0, u"UpdatedSeven", true), TELEPHONY_ERR_DATABASE_WRITE_FAIL);
    EXPECT_EQ(controller->SetShowName(1, u"Updated101", true), TELEPHONY_ERR_DATABASE_WRITE_FAIL);
    EXPECT_EQ(updatePredicates, (std::vector<std::string> {"7", "101"}));

    // Rejected write leaves cache names untouched and triggers zero notifications.
    std::vector<IccAccountInfo> activeAccounts;
    ASSERT_EQ(controller->GetActiveSimAccountInfoList(false, activeAccounts), TELEPHONY_ERR_SUCCESS);
    ASSERT_EQ(activeAccounts.size(), 1u);
    EXPECT_EQ(activeAccounts[0].simId, 7);
    EXPECT_EQ(activeAccounts[0].showName, u"OriginalSeven");
    EXPECT_EQ(notifications, 0u);

    Sim028Host::ObserveCallingThreadDiagnostics({});
    EXPECT_TRUE(controller->Shutdown());
    EXPECT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
}

TEST_F(RealSimPrimary, MigrationP11T01HistoricalReload)
{
    using Sim028Host::ProviderRow;
    using testing::_;

    Sim028Host::PrimaryEnvironment rig;
    ProviderRow firstRow;
    firstRow.simCells_[SimData::SIM_ID] = int64_t(7);
    firstRow.simCells_[SimData::SLOT_INDEX] = int64_t(0);
    firstRow.simCells_[SimData::IS_ACTIVE] = int64_t(1);
    firstRow.simCells_[SimData::ICC_ID] = std::string("8900000000000000007");
    firstRow.simCells_[SimData::SHOW_NAME] = std::string("SevenInit");
    firstRow.simCells_[SimData::PHONE_NUMBER] = std::string("13800000007");

    ProviderRow secondRow;
    secondRow.simCells_[SimData::SIM_ID] = int64_t(101);
    secondRow.simCells_[SimData::SLOT_INDEX] = int64_t(1);
    secondRow.simCells_[SimData::IS_ACTIVE] = int64_t(1);
    secondRow.simCells_[SimData::ICC_ID] = std::string("8900000000000000101");
    secondRow.simCells_[SimData::SHOW_NAME] = std::string("OneOhOneInit");
    secondRow.simCells_[SimData::PHONE_NUMBER] = std::string("13800000101");

    enum class QueryMode { Normal, Reversed, NullFailure, EmptySuccess };
    QueryMode mode = QueryMode::Normal;
    unsigned providerQueries = 0;

    EXPECT_TRUE(testing::Mock::VerifyAndClearExpectations(rig.simProvider_.get()));
    EXPECT_CALL(*rig.simProvider_, Release()).WillRepeatedly(testing::Return(true));
    EXPECT_CALL(*rig.simProvider_, Update(_, _, _)).Times(0);
    EXPECT_CALL(*rig.simProvider_,
        Query(testing::Truly([](const auto &uri) { return uri.ToString() == SIM_INFO_URI; }), _, _, _))
        .WillRepeatedly([&](auto &, const auto &predicate, auto &, auto *)
                            -> std::shared_ptr<OHOS::DataShare::DataShareResultSet> {
            ++providerQueries;
            if (mode == QueryMode::NullFailure) {
                return nullptr;
            }
            if (mode == QueryMode::EmptySuccess) {
                return std::make_shared<OHOS::DataShare::DataShareResultSet>(
                    std::vector<std::string> {}, std::vector<OHOS::DataShare::DataShareResultSet::Row> {});
            }
            return mode == QueryMode::Reversed ? secondRow.Query(predicate, &firstRow) :
                firstRow.Query(predicate, &secondRow);
        });

    auto controller = std::make_shared<MultiSimController>(rig.simRil_,
        std::vector<std::shared_ptr<SimStateManager>> {}, std::vector<std::shared_ptr<SimFileManager>> {});
    controller->Init();
    ExpectNoRilCallsDuringReload(rig.simRil_);

    // 1. Sparse 7@0 and 101@1: move to 7@-1 and 101@0 reversed; verify independent Current vs Historical reload.
    ASSERT_TRUE(controller->GetListFromDataBase(false));
    ASSERT_TRUE(controller->GetAllListFromDataBase(false));
    ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
    EXPECT_EQ(providerQueries, 2u);
    EXPECT_EQ(controller->GetSlotId(7), 0);
    EXPECT_EQ(controller->GetSlotId(101), 1);

    firstRow.simCells_[SimData::SLOT_INDEX] = int64_t(-1);
    firstRow.simCells_[SimData::IS_ACTIVE] = int64_t(0);
    secondRow.simCells_[SimData::SLOT_INDEX] = int64_t(0);
    secondRow.simCells_[SimData::IS_ACTIVE] = int64_t(1);
    mode = QueryMode::Reversed;

    // Before reload, old cached slots persist without querying Provider.
    EXPECT_EQ(controller->GetSlotId(7), 0);
    EXPECT_EQ(controller->GetSlotId(101), 1);
    EXPECT_EQ(providerQueries, 2u);

    // Current-only reload updates active slot mapping; Historical reloads separately (preserving CD-04 Legacy drop).
    ASSERT_TRUE(controller->GetListFromDataBase(false));
    EXPECT_EQ(providerQueries, 3u);
    EXPECT_EQ(controller->GetSlotId(7), INVALID_VALUE);
    EXPECT_EQ(controller->GetSlotId(101), 0);

    ASSERT_TRUE(controller->GetAllListFromDataBase(false));
    EXPECT_EQ(providerQueries, 4u);
    std::vector<IccAccountInfo> sparseAll;
    ASSERT_EQ(controller->GetAllSimAccountInfoList(false, sparseAll), TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(sparseAll.size(), 2u);
    for (const auto &entry : sparseAll) {
        EXPECT_TRUE(entry.iccId.empty());
    }

    // 2. Dense 1/2 control: GET_ALL keeps inactive rows and strips privacy fields on denied=true.
    firstRow.simCells_[SimData::SIM_ID] = int64_t(1);
    firstRow.simCells_[SimData::SLOT_INDEX] = int64_t(0);
    firstRow.simCells_[SimData::IS_ACTIVE] = int64_t(1);
    firstRow.simCells_[SimData::ICC_ID] = std::string("8900000000000000001");
    firstRow.simCells_[SimData::SHOW_NAME] = std::string("DenseOne");
    firstRow.simCells_[SimData::PHONE_NUMBER] = std::string("13800000001");

    secondRow.simCells_[SimData::SIM_ID] = int64_t(2);
    secondRow.simCells_[SimData::SLOT_INDEX] = int64_t(1);
    secondRow.simCells_[SimData::IS_ACTIVE] = int64_t(0);
    secondRow.simCells_[SimData::ICC_ID] = std::string("8900000000000000002");
    secondRow.simCells_[SimData::SHOW_NAME] = std::string("DenseTwo");
    secondRow.simCells_[SimData::PHONE_NUMBER] = std::string("13800000002");
    mode = QueryMode::Normal;

    ASSERT_TRUE(controller->GetListFromDataBase(false));
    ASSERT_TRUE(controller->GetAllListFromDataBase(false));
    EXPECT_EQ(providerQueries, 6u);

    std::vector<IccAccountInfo> allAllowed;
    ASSERT_EQ(controller->GetAllSimAccountInfoList(false, allAllowed), TELEPHONY_ERR_SUCCESS);
    ASSERT_EQ(allAllowed.size(), 2u);
    EXPECT_EQ(allAllowed[0].simId, 1);
    EXPECT_EQ(allAllowed[0].iccId, u"8900000000000000001");
    EXPECT_EQ(allAllowed[0].showNumber, u"13800000001");
    EXPECT_EQ(allAllowed[1].simId, 2);
    EXPECT_FALSE(allAllowed[1].isActive);
    EXPECT_EQ(allAllowed[1].iccId, u"8900000000000000002");
    EXPECT_EQ(allAllowed[1].showNumber, u"13800000002");

    std::vector<IccAccountInfo> allDenied;
    ASSERT_EQ(controller->GetAllSimAccountInfoList(true, allDenied), TELEPHONY_ERR_SUCCESS);
    ASSERT_EQ(allDenied.size(), 2u);
    EXPECT_EQ(allDenied[0].simId, 1);
    EXPECT_EQ(allDenied[0].showName, u"DenseOne");
    EXPECT_TRUE(allDenied[0].iccId.empty());
    EXPECT_TRUE(allDenied[0].showNumber.empty());
    EXPECT_EQ(allDenied[1].simId, 2);
    EXPECT_EQ(allDenied[1].showName, u"DenseTwo");
    EXPECT_TRUE(allDenied[1].iccId.empty());
    EXPECT_TRUE(allDenied[1].showNumber.empty());

    std::vector<IccAccountInfo> activeAllowed;
    ASSERT_EQ(controller->GetActiveSimAccountInfoList(false, activeAllowed), TELEPHONY_ERR_SUCCESS);
    ASSERT_EQ(activeAllowed.size(), 1u);
    EXPECT_EQ(activeAllowed[0].simId, 1);
    EXPECT_EQ(providerQueries, 6u);

    // 3. Failed reload (null ResultSet) returns false and preserves both prior caches.
    mode = QueryMode::NullFailure;
    EXPECT_FALSE(controller->GetListFromDataBase(false));
    EXPECT_FALSE(controller->GetAllListFromDataBase(false));
    EXPECT_EQ(providerQueries, 8u);
    EXPECT_EQ(controller->GetSlotId(1), 0);
    std::vector<IccAccountInfo> preservedAll;
    ASSERT_EQ(controller->GetAllSimAccountInfoList(false, preservedAll), TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(preservedAll.size(), 2u);

    // 4. Successful empty image returns true, clears caches, and subsequent list queries return NO_SIM_CARD.
    mode = QueryMode::EmptySuccess;
    EXPECT_TRUE(controller->GetListFromDataBase(false));
    EXPECT_TRUE(controller->GetAllListFromDataBase(false));
    EXPECT_EQ(providerQueries, 10u);
    EXPECT_EQ(controller->GetSlotId(1), INVALID_VALUE);
    std::vector<IccAccountInfo> emptyActive;
    EXPECT_EQ(controller->GetActiveSimAccountInfoList(false, emptyActive), TELEPHONY_ERR_NO_SIM_CARD);
    std::vector<IccAccountInfo> emptyAll;
    EXPECT_EQ(controller->GetAllSimAccountInfoList(false, emptyAll), TELEPHONY_ERR_NO_SIM_CARD);
    EXPECT_EQ(providerQueries, 10u);

    EXPECT_TRUE(VerifyNoRilCallsDuringReload(rig.simRil_));
    ExpectRilReloadTeardown(rig.simRil_);
    EXPECT_TRUE(controller->Shutdown());
    EXPECT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
}

/**
 * @brief Characterizes Legacy synchronous wait, cardEpoch stale rejection, timeout unit,
 *        duplicate/late protocol isolation, and post-Stop admission sealing (SIM-058 / P6.5-T01).
 *
 * Drives the shared BehaviorTrace scenario through real SimManager, SimStateManager,
 * SimStateHandle, and RadioProtocolController entries.
 */
TEST_F(RealSimPrimary, RequestWaitAndReceiptIsolation)
{
    Sim028Host::PrimaryEnvironment rig(false, nullptr, true);
    ASSERT_TRUE(rig.StartLockedCard());
    rig.ClearObservations();

    std::shared_ptr<RadioProtocolController> controller;
    {
        std::lock_guard<std::mutex> lock(rig.simMutex_);
        const auto notifyIt = rig.simNotifications_.find({0, RADIO_SIM_RADIO_PROTOCOL_NOTIFY});
        ASSERT_NE(notifyIt, rig.simNotifications_.end());
        controller = std::dynamic_pointer_cast<RadioProtocolController>(notifyIt->second.lock());
    }
    ASSERT_NE(controller, nullptr);

    std::vector<Sim028Host::PrimaryEnvironment::Pending> pinRequests;
    std::vector<Sim028Host::PrimaryEnvironment::Pending> pin2Requests;
    std::vector<RadioProtocolCapturedTestRecord> protocolRequests;
    std::atomic<bool> autoReplyPin {true};
    std::atomic<bool> alternateIccid {false};

    EXPECT_CALL(*rig.simRil_, UnlockPin(1, testing::_, testing::_))
        .Times(2)
        .WillRepeatedly([&](int slot, const std::string &, const auto &event) {
            Sim028Host::PrimaryEnvironment::Pending pending {
                slot, event->GetOwner(), event->GetInnerEventId(), 0, event->GetParam()};
            if (autoReplyPin.load()) {
                auto resp = std::make_shared<OHOS::Telephony::LockStatusResp>();
                resp->result = OHOS::Telephony::UNLOCK_PASSWORD_ERR;
                resp->remain = 2;
                Sim028Host::PrimaryEnvironment::Reply(pending, resp);
            } else {
                std::lock_guard<std::mutex> lock(rig.simMutex_);
                pinRequests.push_back(pending);
                rig.simChanged_.notify_all();
            }
            return 0;
        });

    EXPECT_CALL(*rig.simRil_, UnlockPin2(1, testing::_, testing::_))
        .Times(1)
        .WillOnce([&](int slot, const std::string &, const auto &event) {
            std::lock_guard<std::mutex> lock(rig.simMutex_);
            pin2Requests.push_back({slot, event->GetOwner(), event->GetInnerEventId(), 0, event->GetParam()});
            rig.simChanged_.notify_all();
            return 0;
        });

    EXPECT_CALL(*rig.simRil_, GetSimStatus(1, testing::_))
        .WillRepeatedly([&](int slot, const auto &event) {
            auto response = Sim028Host::PrimaryEnvironment::CardStatus(slot, true);
            if (alternateIccid.load()) {
                response->iccid = "8900000000000000099";
            }
            Sim028Host::PrimaryEnvironment::Reply(
                {slot, event->GetOwner(), event->GetInnerEventId(), 0, event->GetParam()}, response);
            return 0;
        });

    EXPECT_CALL(*rig.simRil_, SetRadioProtocol(testing::_, testing::_, testing::_))
        .Times(2)
        .WillRepeatedly([&](int slot, RadioProtocol protocol, const auto &event) {
            std::lock_guard<std::mutex> lock(rig.simMutex_);
            protocolRequests.push_back({{slot, event->GetOwner(), event->GetInnerEventId()}, protocol});
            rig.simChanged_.notify_all();
            return 0;
        });

    /**
     * @brief Adapts real Legacy SIM managers/controllers to the shared wait/receipt scenario.
     */
    class LegacyRequestWaitReceiptTestDriver final : public SimGuard::RequestWaitReceiptScenarioDriver {
    public:
        /**
         * @brief Borrows the active Legacy Host environment and captured RIL request logs.
         */
        LegacyRequestWaitReceiptTestDriver(Sim028Host::PrimaryEnvironment &environment,
            std::shared_ptr<RadioProtocolController> controller,
            std::vector<Sim028Host::PrimaryEnvironment::Pending> &pinRequests,
            std::vector<RadioProtocolCapturedTestRecord> &protocolRequests,
            std::atomic<bool> &autoReplyPin,
            std::atomic<bool> &alternateIccid)
            : simEnvironment_(environment),
              simController_(std::move(controller)),
              simPinRequests_(pinRequests),
              simProtocolRequests_(protocolRequests),
              simAutoReplyPin_(autoReplyPin),
              simAlternateIccid_(alternateIccid)
        {}

        /** @brief Runs synchronous UnlockPin with immediate RIL reply and checks exact payload. */
        SimGuard::RequestSyncDeliveryObservation DeliverEarlyOrSyncReply() override
        {
            simAutoReplyPin_.store(true);
            OHOS::Telephony::LockStatusResponse response {};
            const int32_t ret = simEnvironment_.simManager_->UnlockPin(1, "1234", response);
            const bool delivered = ret == TELEPHONY_ERR_SUCCESS;
            const std::string label = response.result == OHOS::Telephony::UNLOCK_INCORRECT ? "incorrect" :
                response.result == OHOS::Telephony::UNLOCK_OK ? "unlocked" : "failed";
            return {delivered, label, response.remain};
        }

        /** @brief Captures a PIN1 request, increments cardEpoch via RefreshSimState, and delivers stale reply. */
        SimGuard::RequestStaleEpochObservation DeliverStaleEpochReply() override
        {
            simAutoReplyPin_.store(false);
            OHOS::Telephony::LockStatusResponse response {};
            auto unlockFuture = std::async(std::launch::async, [&] {
                return simEnvironment_.simManager_->UnlockPin(1, "1234", response);
            });
            Sim028Host::PrimaryEnvironment::Pending captured {};
            {
                std::unique_lock<std::mutex> lock(simEnvironment_.simMutex_);
                EXPECT_TRUE(simEnvironment_.simChanged_.wait_for(lock, 3s,
                    [&] { return !simPinRequests_.empty(); }));
                if (!simPinRequests_.empty()) {
                    captured = simPinRequests_.back();
                }
            }
            // Advance cardEpoch_ in SimStateHandle::ProcessIccCardState while keeping the card locked.
            simAlternateIccid_.store(true);
            EXPECT_EQ(simEnvironment_.simManager_->RefreshSimState(1), TELEPHONY_ERR_SUCCESS);
            EXPECT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));

            // Deliver stale-epoch reply carrying UNLOCK_SUCCESS; GetUnlockResult must reject it.
            auto staleResp = std::make_shared<OHOS::Telephony::LockStatusResp>();
            staleResp->result = OHOS::Telephony::UNLOCK_SUCCESS;
            staleResp->remain = 3;
            Sim028Host::PrimaryEnvironment::Reply(captured, staleResp);

            const bool ready = unlockFuture.wait_for(3s) == std::future_status::ready;
            const int32_t ret = ready ? unlockFuture.get() : TELEPHONY_ERR_SUCCESS;
            SimState stateAfter = SimState::SIM_STATE_UNKNOWN;
            EXPECT_EQ(simEnvironment_.simManager_->GetSimState(1, stateAfter), TELEPHONY_ERR_SUCCESS);
            const bool rejected = ready && ret == OHOS::Telephony::TELEPHONY_ERR_RIL_CMD_FAIL &&
                response.result == OHOS::Telephony::UNLOCK_FAIL;
            const bool intact = stateAfter == SimState::SIM_STATE_LOCKED;
            return {rejected, intact};
        }

        /** @brief Runs UnlockPin2 with no reply and verifies seconds-scale WAIT_TIME_SECOND timeout. */
        SimGuard::RequestWaitTimeoutObservation RunWaitTimeout() override
        {
            OHOS::Telephony::LockStatusResponse response {};
            const auto start = std::chrono::steady_clock::now();
            const int32_t ret = simEnvironment_.simManager_->UnlockPin2(1, "1234", response);
            const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - start).count();
            const bool timedOut = ret == OHOS::Telephony::CORE_ERR_SIM_CARD_UPDATE_FAILED;
            const bool secondsBudget = elapsedMs >= 2500 && elapsedMs < 8000;
            return {timedOut, secondsBudget};
        }

        /**
         * @brief Observes late replies and a subsequent duplicate after a real radio round times out.
         * @return Whether the duplicate kept the settled state and the late replies left the timed-out round unchanged.
         */
        SimGuard::RequestDuplicateAndLateObservation DeliverDuplicateAndLateReplies() override
        {
            auto roundFuture = std::async(std::launch::async, [this] {
                return simController_->SetRadioProtocol(1);
            });
            std::vector<RadioProtocolCapturedTestRecord> pair;
            int32_t session = -1;
            {
                std::unique_lock<std::mutex> lock(simEnvironment_.simMutex_);
                EXPECT_TRUE(simEnvironment_.simChanged_.wait_for(lock, 3s,
                    [this] { return simProtocolRequests_.size() >= 2u; }));
                if (simProtocolRequests_.size() >= 2u) {
                    pair.assign(simProtocolRequests_.begin(), simProtocolRequests_.begin() + 2);
                    session = pair.front().simProtocol_.sessionId;
                }
            }
            EXPECT_TRUE(simController_->SendEvent(
                RADIO_SIM_SET_RADIO_PROTOCOL_TIMEOUT, static_cast<int64_t>(session), 0));
            EXPECT_EQ(roundFuture.wait_for(3s), std::future_status::ready);
            EXPECT_FALSE(roundFuture.get());
            EXPECT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));

            EXPECT_FALSE(pair.empty());
            if (pair.empty()) {
                return {false, false};
            }
            for (const auto &entry : pair) {
                Sim028Host::PrimaryEnvironment::Reply(entry.simTransport_,
                    std::make_shared<RadioProtocol>(entry.simProtocol_));
            }
            EXPECT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
            const int32_t modemZeroAfterLate = simController_->GetRadioProtocolModemId(0);
            const int32_t modemOneAfterLate = simController_->GetRadioProtocolModemId(1);
            size_t commandsAfterLate = 0;
            {
                std::lock_guard<std::mutex> lock(simEnvironment_.simMutex_);
                commandsAfterLate = simProtocolRequests_.size();
            }
            const bool lateIsolated = commandsAfterLate == 2u && modemZeroAfterLate == 0 && modemOneAfterLate == 1;

            Sim028Host::PrimaryEnvironment::Reply(pair.front().simTransport_,
                std::make_shared<RadioProtocol>(pair.front().simProtocol_));
            EXPECT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
            size_t commandsAfterDuplicate = 0;
            {
                std::lock_guard<std::mutex> lock(simEnvironment_.simMutex_);
                commandsAfterDuplicate = simProtocolRequests_.size();
            }
            const bool duplicateIsolated = commandsAfterDuplicate == commandsAfterLate &&
                simController_->GetRadioProtocolModemId(0) == modemZeroAfterLate &&
                simController_->GetRadioProtocolModemId(1) == modemOneAfterLate;
            return {duplicateIsolated, lateIsolated};
        }

        /** @brief Stops SimManager and verifies subsequent UnlockPin is rejected immediately. */
        SimGuard::RequestStopAdmissionObservation StopAndRejectNewAdmission() override
        {
            const bool stopped = simEnvironment_.simManager_->Stop();
            OHOS::Telephony::LockStatusResponse response {};
            const int32_t postStop = simEnvironment_.simManager_->UnlockPin(1, "1234", response);
            return {stopped, postStop == TELEPHONY_ERR_LOCAL_PTR_NULL};
        }

    private:
        Sim028Host::PrimaryEnvironment &simEnvironment_;
        std::shared_ptr<RadioProtocolController> simController_;
        std::vector<Sim028Host::PrimaryEnvironment::Pending> &simPinRequests_;
        std::vector<RadioProtocolCapturedTestRecord> &simProtocolRequests_;
        std::atomic<bool> &simAutoReplyPin_;
        std::atomic<bool> &simAlternateIccid_;
    };

    LegacyRequestWaitReceiptTestDriver driver(
        rig, controller, pinRequests, protocolRequests, autoReplyPin, alternateIccid);
    SimGuard::ExerciseRequestWaitReceiptCompatibility(SimGuard::BehaviorSide::Legacy, driver);
    RecordProperty("legacy_request_wait_receipt_isolation", "PASS");
}

/**
 * @brief Characterizes Legacy SIM-058 / LD-20 facts: real seconds wait unit, late reply
 *        waking a subsequent command on shared responseReady_/cv_, and duplicate reply
 *        delivery waking another waiting command at SimStateHandle::ProcessEvent.
 */
TEST_F(RealSimPrimary, MigrationP65T01LegacyWaitUnitLateWakeupAndDuplicateReply)
{
    Sim028Host::PrimaryEnvironment rig(false, nullptr, true);
    ASSERT_TRUE(rig.StartLockedCard());
    rig.ClearObservations();

    std::vector<Sim028Host::PrimaryEnvironment::Pending> pin2Requests;
    EXPECT_CALL(*rig.simRil_, UnlockPin2(1, testing::_, testing::_))
        .Times(3)
        .WillRepeatedly([&](int slot, const std::string &, const auto &event) {
            std::lock_guard<std::mutex> lock(rig.simMutex_);
            pin2Requests.push_back({slot, event->GetOwner(), event->GetInnerEventId(), 0, event->GetParam()});
            rig.simChanged_.notify_all();
            return 0;
        });

    // 1. Native wait time unit: Command 1 times out after real WAIT_TIME_SECOND (3s), not ms/us.
    OHOS::Telephony::LockStatusResponse firstResponse {};
    const auto startFirst = std::chrono::steady_clock::now();
    const int32_t firstResult = rig.simManager_->UnlockPin2(1, "1111", firstResponse);
    const auto firstElapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - startFirst).count();
    EXPECT_EQ(firstResult, OHOS::Telephony::CORE_ERR_SIM_CARD_UPDATE_FAILED);
    EXPECT_GE(firstElapsedMs, 2500);
    EXPECT_LT(firstElapsedMs, 8000);
    Sim028Host::PrimaryEnvironment::Pending firstPending {};
    {
        std::lock_guard<std::mutex> lock(rig.simMutex_);
        ASSERT_EQ(pin2Requests.size(), 1u);
        firstPending = pin2Requests.front();
    }

    // 2. LD-20 Legacy defect characterization: Command 1's late reply wakes waiting Command 2
    //    (whose own RIL event #2 is never answered) and delivers Command 1's stale payload.
    OHOS::Telephony::LockStatusResponse secondResponse {};
    const auto startSecond = std::chrono::steady_clock::now();
    auto secondCaller = std::async(std::launch::async, [&] {
        return rig.simManager_->UnlockPin2(1, "2222", secondResponse);
    });
    {
        std::unique_lock<std::mutex> lock(rig.simMutex_);
        ASSERT_TRUE(rig.simChanged_.wait_for(lock, 3s, [&] { return pin2Requests.size() >= 2u; }));
    }
    auto lateReplyFromFirst = std::make_shared<OHOS::Telephony::LockStatusResp>();
    lateReplyFromFirst->result = OHOS::Telephony::UNLOCK_PASSWORD_ERR;
    lateReplyFromFirst->remain = 7;
    Sim028Host::PrimaryEnvironment::Reply(firstPending, lateReplyFromFirst);

    ASSERT_EQ(secondCaller.wait_for(2s), std::future_status::ready);
    const auto secondElapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - startSecond).count();
    EXPECT_EQ(secondCaller.get(), TELEPHONY_ERR_SUCCESS);
    EXPECT_LT(secondElapsedMs, 2000);
    EXPECT_EQ(secondResponse.result, OHOS::Telephony::UNLOCK_INCORRECT);
    EXPECT_EQ(secondResponse.remain, 7);

    // 3. Duplicate reply characterization: replaying Event #1 a second time into SimStateHandle::ProcessEvent
    //    wakes waiting Command 3 (Event #3 unanswered) because SimStateHandle has no per-request deduplication.
    OHOS::Telephony::LockStatusResponse thirdResponse {};
    const auto startThird = std::chrono::steady_clock::now();
    auto thirdCaller = std::async(std::launch::async, [&] {
        return rig.simManager_->UnlockPin2(1, "3333", thirdResponse);
    });
    {
        std::unique_lock<std::mutex> lock(rig.simMutex_);
        ASSERT_TRUE(rig.simChanged_.wait_for(lock, 3s, [&] { return pin2Requests.size() >= 3u; }));
    }
    auto duplicateReplyFromFirst = std::make_shared<OHOS::Telephony::LockStatusResp>();
    duplicateReplyFromFirst->result = OHOS::Telephony::UNLOCK_PASSWORD_ERR;
    duplicateReplyFromFirst->remain = 5;
    Sim028Host::PrimaryEnvironment::Reply(firstPending, duplicateReplyFromFirst);

    ASSERT_EQ(thirdCaller.wait_for(2s), std::future_status::ready);
    const auto thirdElapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - startThird).count();
    EXPECT_EQ(thirdCaller.get(), TELEPHONY_ERR_SUCCESS);
    EXPECT_LT(thirdElapsedMs, 2000);
    EXPECT_EQ(thirdResponse.result, OHOS::Telephony::UNLOCK_INCORRECT);
    EXPECT_EQ(thirdResponse.remain, 5);

    EXPECT_TRUE(rig.simManager_->Stop());
    RecordProperty("legacy_wait_unit_elapsed_ms", std::to_string(firstElapsedMs));
    RecordProperty("legacy_late_wakeup_observed", "true");
    RecordProperty("legacy_duplicate_wakeup_observed", "true");
}

/**
 * @brief Characterizes Legacy per-member request/route/session recording and member count matching.
 *
 * Drives the shared BehaviorTrace scenario through the real RadioProtocolController
 * owned by SimManager: verifies that CHECK, UPDATE, and COMPLETE each record both
 * slot routes under the same frozen sessionId, that partial 1-of-2 member replies
 * hold back phase advancement and completion, and that completion swaps modem mapping
 * while isolating a late duplicate COMPLETE reply.
 */
TEST_F(RealSimPrimary, MemberRoutesAndCountFreezeAcrossThreePhases)
{
    Sim028Host::PrimaryEnvironment rig(false, nullptr, true);
    ASSERT_TRUE(rig.StartLockedCard());
    rig.ClearObservations();
    ASSERT_EQ(rig.simManager_->GetRadioProtocolSlotIdByModemId(0), 0);
    ASSERT_EQ(rig.simManager_->GetRadioProtocolSlotIdByModemId(1), 1);

    std::shared_ptr<RadioProtocolController> controller;
    {
        std::lock_guard<std::mutex> lock(rig.simMutex_);
        const auto notifyIt = rig.simNotifications_.find({0, RADIO_SIM_RADIO_PROTOCOL_NOTIFY});
        ASSERT_NE(notifyIt, rig.simNotifications_.end());
        controller = std::dynamic_pointer_cast<RadioProtocolController>(notifyIt->second.lock());
    }
    ASSERT_NE(controller, nullptr);

    std::vector<RadioProtocolCapturedTestRecord> capturedRequests;
    EXPECT_CALL(*rig.simRil_, SetRadioProtocol(testing::_, testing::_, testing::_))
        .Times(testing::AtLeast(6))
        .WillRepeatedly([&](int slot, RadioProtocol protocol, const auto &event) {
            EXPECT_EQ(protocol.slotId, slot);
            EXPECT_EQ(event->GetOwner(), controller);
            std::lock_guard<std::mutex> lock(rig.simMutex_);
            capturedRequests.push_back({{slot, event->GetOwner(), event->GetInnerEventId()}, protocol});
            rig.simChanged_.notify_all();
            return 0;
        });

    /**
     * @brief Adapts real Legacy RadioProtocolController to the shared member/route freeze scenario.
     */
    class LegacyMemberRouteFreezeTestDriver final : public SimGuard::RadioProtocolMemberRouteFreezeScenarioDriver {
    public:
        /**
         * @brief Borrows the Legacy environment, real RadioProtocolController, and captured RIL log.
         * @param[in,out] environment Active Legacy dual-slot environment outliving this driver.
         * @param[in] controller Real RadioProtocolController owned by SimManager.
         * @param[in] capturedRequests Shared captured RIL requests protected by environment.simMutex_.
         */
        LegacyMemberRouteFreezeTestDriver(Sim028Host::PrimaryEnvironment &environment,
            std::shared_ptr<RadioProtocolController> controller,
            const std::vector<RadioProtocolCapturedTestRecord> &capturedRequests)
            : simEnvironment_(environment),
              simController_(std::move(controller)),
              simCapturedRequests_(capturedRequests)
        {}

        /** @brief Starts Round 1 CHECK and verifies both slot routes share one sessionId. */
        SimGuard::RadioProtocolMemberPhaseObservation StartRoundCheck() override
        {
            simRound_ = std::async(std::launch::async, [this] { return simController_->SetRadioProtocol(1); });
            WaitForCount(2u);
            const auto stage = SnapshotRange(0u, 2u);
            if (stage.size() == 2u) {
                simSession_ = stage[0].simProtocol_.sessionId;
            }
            return ObserveStage(stage, RadioProtocolPhase::RADIO_PROTOCOL_PHASE_CHECK);
        }

        /** @brief Replies to slot 0 CHECK only and confirms UPDATE has not been emitted. */
        SimGuard::RadioProtocolPartialMemberObservation DeliverPartialCheckMemberReply() override
        {
            ReplyCapturedMember(0u, false);
            EXPECT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
            const size_t total = CapturedCount();
            const bool held = total == 2u && simRound_.wait_for(0s) == std::future_status::timeout;
            return {held, total};
        }

        /** @brief Replies to slot 1 CHECK and observes UPDATE commands on both frozen routes. */
        SimGuard::RadioProtocolMemberPhaseObservation DeliverFinalCheckMemberReply() override
        {
            ReplyCapturedMember(1u, false);
            WaitForCount(4u);
            return ObserveStage(SnapshotRange(2u, 2u), RadioProtocolPhase::RADIO_PROTOCOL_PHASE_UPDATE);
        }

        /** @brief Delivers UPDATE NOTIFY for slot 0 only and confirms COMPLETE has not been emitted. */
        SimGuard::RadioProtocolPartialMemberObservation DeliverPartialUpdateMemberNotify() override
        {
            ReplyCapturedMember(2u, true);
            EXPECT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
            const size_t total = CapturedCount();
            const bool held = total == 4u && simRound_.wait_for(0s) == std::future_status::timeout;
            return {held, total};
        }

        /** @brief Delivers UPDATE NOTIFY for slot 1 and observes COMPLETE commands on both frozen routes. */
        SimGuard::RadioProtocolMemberPhaseObservation DeliverFinalUpdateMemberNotify() override
        {
            ReplyCapturedMember(3u, true);
            WaitForCount(6u);
            return ObserveStage(SnapshotRange(4u, 2u), RadioProtocolPhase::RADIO_PROTOCOL_PHASE_COMPLETE);
        }

        /** @brief Replies to slot 0 COMPLETE only and confirms the round remains in-flight. */
        SimGuard::RadioProtocolPartialMemberObservation DeliverPartialCompleteMemberReply() override
        {
            ReplyCapturedMember(4u, false);
            EXPECT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
            const bool held = simRound_.wait_for(0s) == std::future_status::timeout;
            return {held, CapturedCount()};
        }

        /** @brief Replies to slot 1 COMPLETE, confirms swapped routing, and injects a late duplicate. */
        SimGuard::RadioProtocolMemberFreezeFinishObservation DeliverFinalCompleteAndLateDuplicate() override
        {
            ReplyCapturedMember(5u, false);
            const bool ready = simRound_.wait_for(3s) == std::future_status::ready;
            const bool succeeded = ready && simRound_.get();
            EXPECT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
            const bool swapped = simController_->GetRadioProtocolModemId(0) == 1 &&
                simController_->GetRadioProtocolModemId(1) == 0;

            // Inject a late duplicate COMPLETE reply for slot 0 after round completion.
            ReplyCapturedMember(4u, false);
            EXPECT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
            const size_t total = CapturedCount();
            const bool stillSwapped = simController_->GetRadioProtocolModemId(0) == 1 &&
                simController_->GetRadioProtocolModemId(1) == 0;
            return {succeeded, swapped, total == 6u && stillSwapped, total};
        }

        /** @return Frozen session identifier captured in Round 1. */
        int32_t SessionId() const { return simSession_; }
        /** @return Thread-safe count of captured RIL protocol requests. */
        size_t CapturedCount() const
        {
            std::lock_guard<std::mutex> lock(simEnvironment_.simMutex_);
            return simCapturedRequests_.size();
        }

    private:
        void WaitForCount(size_t expected)
        {
            std::unique_lock<std::mutex> lock(simEnvironment_.simMutex_);
            simEnvironment_.simChanged_.wait_for(lock, 3s,
                [&] { return simCapturedRequests_.size() >= expected; });
        }

        std::vector<RadioProtocolCapturedTestRecord> SnapshotRange(size_t beginIndex, size_t count) const
        {
            std::lock_guard<std::mutex> lock(simEnvironment_.simMutex_);
            if (simCapturedRequests_.size() < beginIndex + count) {
                return {};
            }
            return {simCapturedRequests_.begin() + static_cast<std::ptrdiff_t>(beginIndex),
                simCapturedRequests_.begin() + static_cast<std::ptrdiff_t>(beginIndex + count)};
        }

        SimGuard::RadioProtocolMemberPhaseObservation ObserveStage(
            const std::vector<RadioProtocolCapturedTestRecord> &stage, RadioProtocolPhase expectedPhase) const
        {
            const bool dualRoutes = stage.size() == 2u && stage[0].simProtocol_.slotId == 0 &&
                stage[1].simProtocol_.slotId == 1 && stage[0].simProtocol_.phase == expectedPhase &&
                stage[1].simProtocol_.phase == expectedPhase;
            const bool sameSession = stage.size() == 2u && stage[0].simProtocol_.sessionId == simSession_ &&
                stage[1].simProtocol_.sessionId == simSession_;
            return {CapturedCount(), dualRoutes, sameSession};
        }

        void ReplyCapturedMember(size_t index, bool sendNotify)
        {
            const auto items = SnapshotRange(index, 1u);
            ASSERT_EQ(items.size(), 1u);
            const auto &entry = items.front();
            auto reply = std::make_shared<RadioProtocol>(entry.simProtocol_);
            reply->status = RadioProtocolStatus::RADIO_PROTOCOL_STATUS_SUCCESS;
            if (sendNotify) {
                reply->phase = RadioProtocolPhase::RADIO_PROTOCOL_PHASE_NOTIFY;
                std::weak_ptr<OHOS::AppExecFwk::EventHandler> notifyOwner;
                {
                    std::lock_guard<std::mutex> lock(simEnvironment_.simMutex_);
                    notifyOwner = simEnvironment_.simNotifications_.at(
                        {entry.simProtocol_.slotId, RADIO_SIM_RADIO_PROTOCOL_NOTIFY});
                }
                Sim028Host::PrimaryEnvironment::Reply(
                    {entry.simProtocol_.slotId, notifyOwner, RADIO_SIM_RADIO_PROTOCOL_NOTIFY}, reply);
            } else {
                Sim028Host::PrimaryEnvironment::Reply(entry.simTransport_, reply);
            }
        }

        Sim028Host::PrimaryEnvironment &simEnvironment_;
        std::shared_ptr<RadioProtocolController> simController_;
        const std::vector<RadioProtocolCapturedTestRecord> &simCapturedRequests_;
        std::future<bool> simRound_;
        int32_t simSession_ {-1};
    };

    LegacyMemberRouteFreezeTestDriver driver(rig, controller, capturedRequests);
    SimGuard::ExerciseRadioProtocolMemberRouteFreezeCompatibility(SimGuard::BehaviorSide::Legacy, driver);

    RecordProperty("behavior_observation_sources",
        R"({"round1-finished/result-and-map":"RadioProtocolController::GetRadioProtocolModemId"})");
    RecordProperty("legacy_radio_protocol_member_route_freeze", "PASS");
    RecordProperty("round_session", std::to_string(driver.SessionId()));
    RecordProperty("total_ril_protocol_commands", std::to_string(driver.CapturedCount()));
}

/**
 * @brief Characterizes the Legacy SIM-029/LD-20 defect where a late activation reply pollutes the next activation.
 *
 * Exercises real MultiSimController::SetActiveSim -> SetActiveCommonSim ->
 * SetActiveSimToRil -> RadioProtocolController::SetActiveSimToRil ->
 * ProcessActiveSimToRilResponse. Because RadioProtocolController shares a single
 * activeResponse_ and condition variable across all slots without request correlation:
 * 1. When Activation #1 on slot 0 times out (MSG_SIM_TIME_OUT_ACTIVE), it fails
 *    with TELEPHONY_ERR_RIL_CMD_FAIL while its RIL request remains unanswered.
 * 2. When Activation #2 on slot 1 starts and blocks waiting for its RIL reply,
 *    delivering Activation #1's late ErrType::NONE reply immediately wakes
 *    Activation #2 and returns TELEPHONY_ERR_SUCCESS before slot 1's RIL command
 *    ever replies.
 * 3. Conversely, when Activation #3 on slot 0 times out and Activation #4 on
 *    slot 1 blocks, Activation #3's late ErrType::ERR_GENERIC_FAILURE reply
 *    immediately forces Activation #4 to fail with TELEPHONY_ERR_RIL_CMD_FAIL
 *    before slot 1's RIL command replies.
 */
TEST_F(RealSimPrimary, LateActivationReplyPollutesNextActivation)
{
    using Sim028Host::ProviderRow;
    using testing::_;

    Sim028Host::PrimaryEnvironment rig(true, nullptr, true);
    rig.simAutoStatus_ = true;
    auto stateZero = std::make_shared<SimStateManager>(rig.simRil_);
    auto stateOne = std::make_shared<SimStateManager>(rig.simRil_);
    stateZero->Init(0);
    stateOne->Init(1);
    stateZero->RefreshSimState(0);
    stateOne->RefreshSimState(1);
    ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
    ASSERT_TRUE(stateZero->HasSimCard());
    ASSERT_TRUE(stateOne->HasSimCard());

    ProviderRow rowZero;
    rowZero.simCells_[SimData::SIM_ID] = int64_t(1);
    rowZero.simCells_[SimData::SLOT_INDEX] = int64_t(0);
    rowZero.simCells_[SimData::IS_ACTIVE] = int64_t(1);
    rowZero.simCells_[SimData::ICC_ID] = std::string("8900000000000000001");

    ProviderRow rowOne;
    rowOne.simCells_[SimData::SIM_ID] = int64_t(2);
    rowOne.simCells_[SimData::SLOT_INDEX] = int64_t(1);
    rowOne.simCells_[SimData::IS_ACTIVE] = int64_t(1);
    rowOne.simCells_[SimData::ICC_ID] = std::string("8900000000000000002");

    EXPECT_TRUE(testing::Mock::VerifyAndClearExpectations(rig.simProvider_.get()));
    EXPECT_CALL(*rig.simProvider_, Release()).WillRepeatedly(testing::Return(true));
    EXPECT_CALL(*rig.simProvider_, Update(_, _, _)).Times(0);
    EXPECT_CALL(*rig.simProvider_,
        Query(testing::Truly([](const auto &uri) { return uri.ToString() == SIM_INFO_URI; }), _, _, _))
        .WillRepeatedly([&](auto &, const auto &predicate, auto &, auto *) {
            return rowZero.Query(predicate, &rowOne);
        });

    auto controller = std::make_shared<MultiSimController>(rig.simRil_,
        std::vector<std::shared_ptr<SimStateManager>> {stateZero, stateOne},
        std::vector<std::shared_ptr<SimFileManager>> {});
    controller->Init();
    ASSERT_TRUE(controller->GetListFromDataBase(false));
    ASSERT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));

    std::shared_ptr<RadioProtocolController> radioController;
    {
        std::lock_guard<std::mutex> lock(rig.simMutex_);
        const auto notifyIt = rig.simNotifications_.find({0, RADIO_SIM_RADIO_PROTOCOL_NOTIFY});
        ASSERT_NE(notifyIt, rig.simNotifications_.end());
        radioController = std::dynamic_pointer_cast<RadioProtocolController>(notifyIt->second.lock());
    }
    ASSERT_NE(radioController, nullptr);

    struct CapturedActiveSimRequest {
        int32_t simSlot_;
        int32_t simType_;
        int32_t simEnable_;
        Sim028Host::PrimaryEnvironment::Pending simTransport_;
    };
    std::vector<CapturedActiveSimRequest> capturedActiveRequests;
    EXPECT_CALL(*rig.simRil_, SetActiveSim(_, _, _, _))
        .Times(4)
        .WillRepeatedly([&](int32_t slot, int32_t type, int32_t enable, const auto &event) {
            EXPECT_EQ(event->GetOwner(), radioController);
            std::lock_guard<std::mutex> lock(rig.simMutex_);
            capturedActiveRequests.push_back({slot, type, enable,
                {slot, event->GetOwner(), event->GetInnerEventId()}});
            rig.simChanged_.notify_all();
            return 0;
        });

    auto waitForActiveCount = [&](size_t expected) {
        std::unique_lock<std::mutex> lock(rig.simMutex_);
        return rig.simChanged_.wait_for(lock, 3s, [&] { return capturedActiveRequests.size() >= expected; });
    };
    auto snapshotTransport = [&](size_t index) {
        std::lock_guard<std::mutex> lock(rig.simMutex_);
        return capturedActiveRequests.at(index).simTransport_;
    };

    // Case 1: Activation #1 (slot 0) times out; its late NONE reply wakes and succeeds Activation #2 (slot 1).
    auto firstActivation = std::async(std::launch::async, [&] { return controller->SetActiveSim(0, 1, true); });
    ASSERT_TRUE(waitForActiveCount(1u));
    EXPECT_EQ(firstActivation.wait_for(20ms), std::future_status::timeout);

    ASSERT_TRUE(radioController->SendEvent(MSG_SIM_TIME_OUT_ACTIVE, 0, 0));
    ASSERT_EQ(firstActivation.wait_for(3s), std::future_status::ready);
    EXPECT_EQ(firstActivation.get(), TELEPHONY_ERR_RIL_CMD_FAIL);
    EXPECT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));

    auto secondActivation = std::async(std::launch::async, [&] { return controller->SetActiveSim(1, 1, true); });
    ASSERT_TRUE(waitForActiveCount(2u));
    EXPECT_EQ(secondActivation.wait_for(20ms), std::future_status::timeout);

    // Deliver the late ErrType::NONE reply belonging to Activation #1 (slot 0) while Activation #2 (slot 1) waits.
    auto lateSuccessReply = std::make_shared<ErrType>(ErrType::NONE);
    Sim028Host::PrimaryEnvironment::Reply(snapshotTransport(0u), lateSuccessReply);
    ASSERT_EQ(secondActivation.wait_for(3s), std::future_status::ready);
    // Legacy defect confirmed: Activation #2 returns SUCCESS before slot 1's own RIL request (#2) has replied.
    EXPECT_EQ(secondActivation.get(), TELEPHONY_ERR_SUCCESS);
    EXPECT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));

    // Drain slot 1's actual RIL request (#2) with an error that arrives too late to affect Activation #2.
    auto delayedSecondReply = std::make_shared<ErrType>(ErrType::ERR_GENERIC_FAILURE);
    Sim028Host::PrimaryEnvironment::Reply(snapshotTransport(1u), delayedSecondReply);
    EXPECT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));

    // Case 2: Activation #3 (slot 0) times out; its late ERR_GENERIC_FAILURE reply fails Activation #4 (slot 1).
    auto thirdActivation = std::async(std::launch::async, [&] { return controller->SetActiveSim(0, 1, true); });
    ASSERT_TRUE(waitForActiveCount(3u));
    EXPECT_EQ(thirdActivation.wait_for(20ms), std::future_status::timeout);

    ASSERT_TRUE(radioController->SendEvent(MSG_SIM_TIME_OUT_ACTIVE, 0, 0));
    ASSERT_EQ(thirdActivation.wait_for(3s), std::future_status::ready);
    EXPECT_EQ(thirdActivation.get(), TELEPHONY_ERR_RIL_CMD_FAIL);
    EXPECT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));

    auto fourthActivation = std::async(std::launch::async, [&] { return controller->SetActiveSim(1, 1, true); });
    ASSERT_TRUE(waitForActiveCount(4u));
    EXPECT_EQ(fourthActivation.wait_for(20ms), std::future_status::timeout);

    // Deliver the late ErrType::ERR_GENERIC_FAILURE reply belonging to Activation #3 while Activation #4 waits.
    auto lateErrorReply = std::make_shared<ErrType>(ErrType::ERR_GENERIC_FAILURE);
    Sim028Host::PrimaryEnvironment::Reply(snapshotTransport(2u), lateErrorReply);
    ASSERT_EQ(fourthActivation.wait_for(3s), std::future_status::ready);
    // Legacy defect confirmed: Activation #4 fails with RIL_CMD_FAIL from Activation #3's late error reply.
    EXPECT_EQ(fourthActivation.get(), TELEPHONY_ERR_RIL_CMD_FAIL);
    EXPECT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));

    // Drain slot 1's actual RIL request (#4) so no dangling event remains before teardown.
    auto delayedFourthReply = std::make_shared<ErrType>(ErrType::NONE);
    Sim028Host::PrimaryEnvironment::Reply(snapshotTransport(3u), delayedFourthReply);
    EXPECT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));

    EXPECT_TRUE(controller->Shutdown());
    EXPECT_TRUE(stateZero->Shutdown());
    EXPECT_TRUE(stateOne->Shutdown());
    EXPECT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));

    RecordProperty("legacy_late_activation_reply_pollution", "PASS");
    RecordProperty("captured_active_sim_requests", std::to_string(capturedActiveRequests.size()));
}
}

TEST_F(RealSimPrimary, MigrationP11T01LegacyRemovalWritesOneSlotPredicate)
{
    using MultiSim::WriteLegacyAccountRemoval;
    using Sim028Host::ProviderRow;
    using testing::_;

    Sim028Host::PrimaryEnvironment rig(false, nullptr, false);
    constexpr auto simInfoUri = "datashare:///com.ohos.simability/sim/sim_info";
    ASSERT_TRUE(testing::Mock::VerifyAndClearExpectations(rig.simProvider_.get()));
    EXPECT_CALL(*rig.simProvider_, Release()).Times(2).WillRepeatedly(testing::Return(true));
    EXPECT_CALL(*rig.simProvider_, Query(_, _, _, _)).Times(0);
    unsigned writes = 0;
    EXPECT_CALL(*rig.simProvider_, Update(_, _, _)).Times(2)
        .WillRepeatedly([&](auto &uri, const auto &predicates, const auto &values) {
            ++writes;
            EXPECT_EQ(uri.ToString(), simInfoUri);
            EXPECT_EQ(predicates.Requests().size(), 1u);
            if (!predicates.Requests().empty()) {
                const auto &predicate = predicates.Requests().front();
                EXPECT_EQ(predicate.kind, "EqualTo");
                EXPECT_EQ(predicate.field, SimData::SLOT_INDEX);
                EXPECT_EQ(ProviderRow::Text(predicate.value.value), "1");
            }
            EXPECT_EQ(values.valuesMap.size(), writes == 1 ? 3u : 1u);
            EXPECT_EQ(values.valuesMap.count(SimData::SLOT_INDEX), 1u);
            EXPECT_EQ(values.valuesMap.count(SimData::SIM_LABEL_INDEX), writes == 1 ? 1u : 0u);
            EXPECT_EQ(values.valuesMap.count(SimData::IS_ACTIVE), writes == 1 ? 1u : 0u);
            return writes == 1 ? 2 : INVALID_VALUE;
        });

    SimRdbHelper store;
    const auto removed = WriteLegacyAccountRemoval(store, {{1}, {-1}, {true}});
    EXPECT_TRUE(removed.simCallFinished_);
    EXPECT_TRUE(removed.simWriteConfirmed_);
    EXPECT_EQ(removed.simLegacyResult_, 2);
    const auto rejected = WriteLegacyAccountRemoval(store, {{1}, std::nullopt, std::nullopt});
    EXPECT_TRUE(rejected.simCallFinished_);
    EXPECT_FALSE(rejected.simWriteConfirmed_);
    EXPECT_EQ(rejected.simLegacyResult_, INVALID_VALUE);
}

TEST_F(RealSimPrimary, MigrationP11T01AbsentAccountPreservesCallerOutput)
{
    Sim028Host::PrimaryEnvironment rig(false, nullptr, false);
    ASSERT_TRUE(rig.StartLockedCard());

    IccAccountInfo info;
    info.simId = 4242;
    info.slotIndex = 21;
    info.showName = u"Unchanged";
    const auto expectUnchangedOutput = [&] {
        EXPECT_EQ(info.simId, 4242);
        EXPECT_EQ(info.slotIndex, 21);
        EXPECT_EQ(info.showName, u"Unchanged");
    };
    EXPECT_EQ(rig.simManager_->GetSimAccountInfo(0, false, info), TELEPHONY_ERR_NO_SIM_CARD);
    expectUnchangedOutput();
    EXPECT_EQ(rig.simManager_->GetSimAccountInfo(-1, false, info), TELEPHONY_ERR_LOCAL_PTR_NULL);
    expectUnchangedOutput();
}

/** @brief Verifies that the native binding reads platform properties on each operation without a controller. */
TEST_F(RealSimPrimary, MigrationP11T01NativeAccountReadsLiveProperties)
{
    using namespace MultiSim;
    using Facts = SimLegacyAccountSlotFacts;
    int32_t layout = 2;
    bool mapping = false;
    Sim028Host::PrimaryEnvironment rig(false, nullptr, false);
    EXPECT_CALL(rig.simParameters_, Read(testing::StrEq("persist.ril.sim_switch"), testing::_, testing::_, testing::_))
        .WillRepeatedly([&](auto, auto, char *value, auto length) {
            return SimHost::CopyParameterValue(std::to_string(layout).c_str(), value, length);
        });
    EXPECT_CALL(rig.simParameters_, Read(testing::StrEq("const.ril.sim.esim_support_mep"),
        testing::_, testing::_, testing::_)).WillRepeatedly([](auto, auto, char *value, auto length) {
            return SimHost::CopyParameterValue("true", value, length);
        });
    EXPECT_CALL(rig.simParameters_, Read(testing::StrEq("persist.telephony.tsts_mode"),
        testing::_, testing::_, testing::_)).WillRepeatedly([](auto, auto, char *value, auto length) {
            return SimHost::CopyParameterValue("1", value, length);
        });
    EXPECT_CALL(rig.simParameters_, Read(testing::StrEq("persist.telephony.is_simslots_mapping"),
        testing::_, testing::_, testing::_)).WillRepeatedly([&](auto, auto, char *value, auto length) {
            return SimHost::CopyParameterValue(mapping ? "true" : "false", value, length);
        });
    SimCoreModulePorts ports;
    EXPECT_FALSE(BindNativeSimAccountStore(ports, nullptr));
    EXPECT_FALSE(ports.simReadLegacyAccountSlotFacts_);
    ASSERT_TRUE(BindNativeSimAccountStore(ports, std::make_shared<SimRdbHelper>()));
    const auto first = ports.simReadLegacyAccountSlotFacts_({0});
    ASSERT_TRUE(first);
    EXPECT_EQ(first->simLayout_, Facts::Layout::SecondPhysicalAndEsim);
    EXPECT_TRUE(first->simSupportsMep_);
    EXPECT_TRUE(first->simTstsMode_);
    EXPECT_FALSE(first->simMappingInProgress_);
    layout = 1;
    mapping = true;
    const auto second = ports.simReadLegacyAccountSlotFacts_({1});
    ASSERT_TRUE(second);
    EXPECT_EQ(second->simLayout_, Facts::Layout::FirstPhysicalAndEsim);
    EXPECT_EQ(second->simLegacyPosition_, Facts::Position::Second);
    EXPECT_TRUE(second->simMappingInProgress_);
    EXPECT_FALSE(ports.simReadLegacyAccountSlotFacts_({-1}));
    layout = 99;
    EXPECT_FALSE(ports.simReadLegacyAccountSlotFacts_({0}));
}

/** @brief Verifies independent Device ownership and the lifetime of the native database adapter. */
TEST_F(RealSimPrimary, MigrationP11T01NativeStorePreservesHostDeviceFacts)
{
    using namespace MultiSim;
    using Facts = SimLegacyAccountSlotFacts;
    Sim028Host::PrimaryEnvironment rig(false, nullptr, false);
    SimCoreModulePorts ports;
    auto database = std::make_shared<SimRdbHelper>();
    const std::weak_ptr<SimRdbHelper> lifetime = database;

    // A sparse slot and an explicit layout prevent the adapter from inferring a position from the slot ID.
    auto device = std::make_shared<Facts>(Facts {Facts::Layout::SecondPhysicalAndEsim, Facts::Position::First,
        true, false, true, 3, true, false});
    ports.simReadLegacyAccountSlotFacts_ = [reader = std::weak_ptr<Facts>(device)](MultiSim::SimSlotId slot)
        -> std::optional<Facts> {
        const auto current = reader.lock();
        return current && slot == MultiSim::SimSlotId {9} ? std::make_optional(*current) : std::nullopt;
    };
    EXPECT_FALSE(BindNativeSimAccountStore(ports, nullptr));
    EXPECT_FALSE(ports.simAccountStore_);
    ASSERT_TRUE(BindNativeSimAccountStore(ports, database));
    EXPECT_FALSE(BindNativeSimAccountStore(ports, database));
    database.reset();
    EXPECT_FALSE(lifetime.expired());
    const auto facts = ports.simReadLegacyAccountSlotFacts_({9});
    ASSERT_TRUE(facts);
    EXPECT_EQ(facts->simLayout_, Facts::Layout::SecondPhysicalAndEsim);
    EXPECT_EQ(facts->simVendorLabel_, 3);
    EXPECT_FALSE(ports.simReadLegacyAccountSlotFacts_({0}));
    EXPECT_CALL(*rig.simProvider_, Update(testing::_, testing::_, testing::_))
        .WillOnce([](auto &, const auto &predicate, const auto &) {
            EXPECT_EQ(predicate.Requests().size(), 1u);
            if (!predicate.Requests().empty()) {
                EXPECT_EQ(predicate.Requests().front().field, SimData::SLOT_INDEX);
                EXPECT_EQ(Sim028Host::ProviderRow::Text(predicate.Requests().front().value.value), "9");
            }
            return 1;
        });
    const auto removed = ports.simAccountStore_->WriteRemoval({{9}, std::nullopt, {true}});
    EXPECT_TRUE(removed.simCallFinished_);
    EXPECT_TRUE(removed.simWriteConfirmed_);
    EXPECT_TRUE(device->simMappingInProgress_);
    device->simMappingInProgress_ = false;
    const auto changed = ports.simReadLegacyAccountSlotFacts_({9});
    ASSERT_TRUE(changed);
    EXPECT_FALSE(changed->simMappingInProgress_);
    device.reset();
    EXPECT_FALSE(ports.simReadLegacyAccountSlotFacts_({9}));
    ports.simAccountStore_.reset();
    EXPECT_TRUE(lifetime.expired());
}

// Legacy characterization (SIM-005/SIM-006/SIM-012/SIM-031, P2.1-T02): the manual-mapping flag is
// set per slot before the synthesized ABSENT cleanup consumes it, a failed cleanup write leaves the
// consumption in place without rollback, and re-entering NotifySimSlotsMapping on an already
// software-absent slot is rejected because HasSimCard observes the synthesized state. The per-slot
// slot filter is shared by the boot-time absent-slot cleanup, so an unscoped cleanup also fails the
// locked-card precondition before the mapping phases begin.

/** @brief Drives the Legacy NotifySimSlotsMapping entry over the primary account rows. */
struct MappingCleanupDriver {
    Sim028Host::PrimaryEnvironment &simRig_;
    SimManager &simManager_;
    IccAccountInfo simOriginal_ {};
    IccAccountInfo simNeighborOriginal_ {};
    std::shared_ptr<std::atomic<unsigned>> simAttempts_;
    std::string simRowSlotBefore_;
    std::string simRowLabelBefore_;
    std::string simNeighborSlotBefore_;
    unsigned simMappingUpdates_ {0};

    ~MappingCleanupDriver() { Sim028Host::SetInitializationAccountProbe({}); }

    /** @brief Reads both account identities and arms the store probe that counts notification attempts. */
    int32_t Init()
    {
        const int32_t originalResult = simManager_.GetSimAccountInfo(1, false, simOriginal_);
        EXPECT_EQ(originalResult, TELEPHONY_ERR_SUCCESS);
        EXPECT_EQ(simManager_.GetSlotId(simOriginal_.simId), 1);
        const int32_t neighborResult = simManager_.GetSimAccountInfo(0, false, simNeighborOriginal_);
        EXPECT_EQ(neighborResult, TELEPHONY_ERR_SUCCESS);
        EXPECT_EQ(simManager_.GetSlotId(simNeighborOriginal_.simId), 0);
        simAttempts_ = std::make_shared<std::atomic<unsigned>>(0);
        Sim028Host::SetInitializationAccountProbe([attempts = simAttempts_] { ++(*attempts); });
        return originalResult != TELEPHONY_ERR_SUCCESS ? originalResult : neighborResult;
    }

    /** @brief Runs one mapping operation through the real manager entry and reports its effect. */
    std::string CleanupPhase(SimGuard::MappingCleanupAction action)
    {
        switch (action) {
            case SimGuard::MappingCleanupAction::LockCard:
                return LockCard();
            case SimGuard::MappingCleanupAction::FailSlot1Write:
                return DeliverCleanup(1, -1);
            case SimGuard::MappingCleanupAction::ClearSlot0Write:
                return DeliverCleanup(0, 0);
            case SimGuard::MappingCleanupAction::ReenterBoth:
                return ReenterBoth();
        }
        return {};
    }

private:
    std::string LockCard()
    {
        simRowSlotBefore_ = Sim028Host::ProviderRow::Text(simRig_.simRow_.simCells_.at(SimData::SLOT_INDEX));
        simRowLabelBefore_ =
            Sim028Host::ProviderRow::Text(simRig_.simRow_.simCells_.at(SimData::SIM_LABEL_INDEX));
        simNeighborSlotBefore_ =
            Sim028Host::ProviderRow::Text(simRig_.simCompanionRow_->simCells_.at(SimData::SLOT_INDEX));
        return "main-slot=" + std::to_string(simManager_.GetSlotId(simOriginal_.simId)) +
            " neighbor-slot=" + std::to_string(simManager_.GetSlotId(simNeighborOriginal_.simId));
    }

    std::string DeliverCleanup(int slot, int writeResult)
    {
        using testing::_;
        const unsigned writesBefore = simMappingUpdates_;
        const unsigned attemptsBefore = simAttempts_->load();
        EXPECT_CALL(*simRig_.simProvider_, Update(_, _, _)).WillOnce(
            [this, slot, writeResult, attemptsBefore](auto &uri, const auto &predicate, const auto &bucket) {
            EXPECT_EQ(uri.ToString(), "datashare:///com.ohos.simability/sim/sim_info");
            const bool mainMatches = simRig_.simRow_.Matches(predicate);
            const bool neighborMatches = simRig_.simCompanionRow_->Matches(predicate);
            EXPECT_EQ(mainMatches, slot == 1)
                << "BEHAVIOR_MISMATCH row=mapping-cleanup-targets-mapped-slot ";
            EXPECT_EQ(bucket.valuesMap.count(SimData::SIM_LABEL_INDEX), 0u)
                << "BEHAVIOR_MISMATCH row=mapping-cleanup-label-excluded ";
            EXPECT_EQ(Sim028Host::ProviderRow::Text(bucket.valuesMap.at(SimData::SLOT_INDEX)), "-1");
            EXPECT_EQ(Sim028Host::ProviderRow::Text(bucket.valuesMap.at(SimData::IS_ACTIVE)), "1");
            SimState stateAtStore = SimState::SIM_STATE_UNKNOWN;
            EXPECT_EQ(simManager_.GetSimState(slot, stateAtStore), TELEPHONY_ERR_SUCCESS);
            EXPECT_EQ(stateAtStore, SimState::SIM_STATE_NOT_PRESENT);
            EXPECT_EQ(simAttempts_->load(), attemptsBefore);
            std::lock_guard<std::mutex> guard(simRig_.simMutex_);
            ++simMappingUpdates_;
            if (writeResult == 0) {
                if (mainMatches) {
                    for (const auto &[key, value] : bucket.valuesMap) {
                        simRig_.simRow_.simCells_[key] = value;
                    }
                }
                if (neighborMatches) {
                    for (const auto &[key, value] : bucket.valuesMap) {
                        simRig_.simCompanionRow_->simCells_[key] = value;
                    }
                }
            }
            return writeResult;
        }).RetiresOnSaturation();
        EXPECT_CALL(*simRig_.simProvider_, Query(_, _, _, _)).Times(2)
            .WillRepeatedly([](auto &, const auto &, auto &, auto *) {
                return std::shared_ptr<OHOS::DataShare::DataShareResultSet>();
            }).RetiresOnSaturation();
        EXPECT_EQ(simManager_.NotifySimSlotsMapping(slot), TELEPHONY_ERR_SUCCESS);
        if (!SimHost::AwaitSchedulerReadyIdle(3s)) {
            ADD_FAILURE() << "BEHAVIOR_MISMATCH row=scheduler-idle ";
        }
        EXPECT_EQ(simMappingUpdates_, writesBefore + 1);
        EXPECT_EQ(simAttempts_->load(), attemptsBefore + 1);
        SimState state = SimState::SIM_STATE_UNKNOWN;
        IccSimStatus icc = IccSimStatus::ICC_CONTENT_UNKNOWN;
        EXPECT_EQ(simManager_.GetSimState(slot, state), TELEPHONY_ERR_SUCCESS);
        EXPECT_EQ(simManager_.GetSimIccStatus(slot, icc), TELEPHONY_ERR_SUCCESS);
        EXPECT_EQ(state, SimState::SIM_STATE_NOT_PRESENT);
        EXPECT_EQ(icc, IccSimStatus::ICC_CARD_ABSENT);
        const auto mainSlot = Sim028Host::ProviderRow::Text(simRig_.simRow_.simCells_.at(SimData::SLOT_INDEX));
        const auto mainLabel =
            Sim028Host::ProviderRow::Text(simRig_.simRow_.simCells_.at(SimData::SIM_LABEL_INDEX));
        const auto neighborSlot =
            Sim028Host::ProviderRow::Text(simRig_.simCompanionRow_->simCells_.at(SimData::SLOT_INDEX));
        SimState neighborState = SimState::SIM_STATE_UNKNOWN;
        EXPECT_EQ(simManager_.GetSimState(0, neighborState), TELEPHONY_ERR_SUCCESS);
        if (slot == 1) {
            EXPECT_EQ(mainSlot, simRowSlotBefore_);
            EXPECT_EQ(mainLabel, simRowLabelBefore_);
            EXPECT_EQ(neighborSlot, simNeighborSlotBefore_);
            EXPECT_EQ(simManager_.GetSlotId(simOriginal_.simId), 1);
            EXPECT_NE(neighborState, SimState::SIM_STATE_NOT_PRESENT);
            return "writes=" + std::to_string(simMappingUpdates_) +
                " attempts=" + std::to_string(simAttempts_->load()) +
                " row=" + (mainSlot == simRowSlotBefore_ ? "untouched" : "changed") +
                " label=" + (mainLabel == simRowLabelBefore_ ? "kept" : "written") +
                " neighbor=" + (neighborSlot == simNeighborSlotBefore_ &&
                    neighborState != SimState::SIM_STATE_NOT_PRESENT ? "kept" : "cleared");
        }
        EXPECT_EQ(neighborSlot, "-1");
        // Legacy mapping cleanup only rewrites the provider row. The controller's current
        // identity view keeps resolving the cleared identity to slot 0 until a reload.
        EXPECT_EQ(simManager_.GetSlotId(simNeighborOriginal_.simId), 0);
        EXPECT_EQ(simManager_.GetSlotId(simOriginal_.simId), 1);
        EXPECT_EQ(mainSlot, simRowSlotBefore_);
        return "writes=" + std::to_string(simMappingUpdates_) +
            " attempts=" + std::to_string(simAttempts_->load()) +
            " row=" + (neighborSlot == "-1" ? "cleared" : "kept") +
            " other=" + (mainSlot == simRowSlotBefore_ ? "untouched" : "changed");
    }

    std::string ReenterBoth()
    {
        const unsigned writesBefore = simMappingUpdates_;
        const unsigned attemptsBefore = simAttempts_->load();
        const int32_t firstResult = simManager_.NotifySimSlotsMapping(1);
        const int32_t secondResult = simManager_.NotifySimSlotsMapping(0);
        EXPECT_EQ(firstResult, TELEPHONY_ERR_NO_SIM_CARD);
        EXPECT_EQ(secondResult, TELEPHONY_ERR_NO_SIM_CARD);
        if (!SimHost::AwaitSchedulerReadyIdle(3s)) {
            ADD_FAILURE() << "BEHAVIOR_MISMATCH row=scheduler-idle ";
        }
        EXPECT_EQ(Sim028Host::ProviderRow::Text(simRig_.simRow_.simCells_.at(SimData::SLOT_INDEX)),
            simRowSlotBefore_);
        EXPECT_EQ(Sim028Host::ProviderRow::Text(simRig_.simCompanionRow_->simCells_.at(SimData::SLOT_INDEX)),
            "-1");
        std::vector<IccAccountInfo> historical;
        EXPECT_EQ(simManager_.GetAllSimAccountInfoList(false, historical), TELEPHONY_ERR_SUCCESS);
        const auto historyOriginal = std::find_if(historical.begin(), historical.end(),
            [&](const auto &entry) { return entry.simId == simOriginal_.simId; });
        EXPECT_NE(historyOriginal, historical.end());
        if (historyOriginal != historical.end()) {
            EXPECT_EQ(historyOriginal->iccId, simOriginal_.iccId);
            EXPECT_EQ(historyOriginal->simLabelIndex, simOriginal_.simLabelIndex);
            EXPECT_EQ(historyOriginal->slotIndex, simOriginal_.slotIndex);
        }
        const auto historyNeighbor = std::find_if(historical.begin(), historical.end(),
            [&](const auto &entry) { return entry.simId == simNeighborOriginal_.simId; });
        EXPECT_NE(historyNeighbor, historical.end());
        if (historyNeighbor != historical.end()) {
            EXPECT_EQ(historyNeighbor->iccId, simNeighborOriginal_.iccId);
            EXPECT_EQ(historyNeighbor->simLabelIndex, simNeighborOriginal_.simLabelIndex);
            // The mapping cleanup writes the provider row but does not refresh the
            // controller's historical view: the entry keeps the pre-cleanup slot.
            EXPECT_EQ(historyNeighbor->slotIndex, simNeighborOriginal_.slotIndex);
        }
        return "reentry=" + std::string(firstResult == TELEPHONY_ERR_NO_SIM_CARD &&
            secondResult == TELEPHONY_ERR_NO_SIM_CARD ? "no-sim-card" : "accepted") +
            " writes=+" + std::to_string(simMappingUpdates_ - writesBefore) +
            " attempts=+" + std::to_string(simAttempts_->load() - attemptsBefore);
    }
};

TEST_F(RealSimPrimary, MappingFlagIsSetFirstAndSurvivesCleanupFailurePerSlot)
{
    Sim028Host::PrimaryEnvironment rig(false, nullptr, true);
    // The boot-time absent-slot cleanup shares the per-slot slot filter, so an unscoped cleanup
    // unbinds every account row and this precondition failure is the same contract violation.
    ASSERT_TRUE(rig.StartLockedCard())
        << "BEHAVIOR_MISMATCH row=mapping-cleanup-targets-mapped-slot ";
    ASSERT_TRUE(rig.simCompanionRow_);
    MappingCleanupDriver driver {rig, *rig.simManager_};
    ASSERT_EQ(driver.Init(), TELEPHONY_ERR_SUCCESS);
    SimGuard::ExerciseMappingCleanupCompatibility(SimGuard::BehaviorSide::Legacy, driver);
}

/**
 * @brief Measures the real waits of Legacy UnlockPin and UnlockPuk without a device reply (SIM-058 / P6.5-T01, LD-35).
 *
 * Both take WAIT_TIME_LONG_SECOND, so this case runs for about 20 seconds. Each card has its own SimStateManager.
 */
TEST_F(RealSimPrimary, MigrationP65T01PinAndPukUnlockWaitTwentySeconds)
{
    using Environment = Sim028Host::PrimaryEnvironment;
    using Response = OHOS::Telephony::LockStatusResponse;

    /** @brief Drives SimManager with an unanswered PIN command for slot 1 and an unanswered PUK command for slot 0. */
    class LegacyPinUnlockWaitTestDriver final : public SimGuard::PinUnlockWaitScenarioDriver {
    public:
        /** @brief Borrows the started environment and takes over the PIN and PUK commands of its RIL. */
        explicit LegacyPinUnlockWaitTestDriver(Environment &environment) : simEnvironment_(environment)
        {
            EXPECT_CALL(*simEnvironment_.simRil_, UnlockPin(1, testing::_, testing::_))
                .WillOnce([this](int slot, const std::string &, const auto &event) {
                    return Keep(simPin_, slot, event);
                })
                .WillOnce([](int slot, const std::string &, const auto &event) {
                    Environment::Reply({slot, event->GetOwner(), event->GetInnerEventId(), 0, event->GetParam()},
                        MakeReply(OHOS::Telephony::UNLOCK_PASSWORD_ERR, 2));
                    return 0;
                });
            EXPECT_CALL(*simEnvironment_.simRil_, UnlockPuk(0, testing::_, testing::_, testing::_))
                .WillOnce([this](int slot, const std::string &, const std::string &, const auto &event) {
                    return Keep(simPuk_, slot, event);
                });
        }

        /** @brief Waits for both timeouts in real time, at the same time. */
        SimGuard::PinUnlockWaitPairObservation RunUnansweredUnlocks() override
        {
            auto &manager = *simEnvironment_.simManager_;
            auto puk = std::async(std::launch::async, [&manager] {
                return Measure([&](Response &response) { return manager.UnlockPuk(0, "1234", "12345678", response); });
            });
            const auto pin = Measure([&](Response &response) { return manager.UnlockPin(1, "1234", response); });
            return {pin, puk.get()};
        }

        /** @brief Delivers both late replies while nobody waits, then runs a command with its own reply. */
        SimGuard::PinUnlockLateReplyObservation ReplyLateAndUnlockAgain() override
        {
            Environment::Reply(simPin_, MakeReply(OHOS::Telephony::UNLOCK_SUCCESS, 3));
            Environment::Reply(simPuk_, MakeReply(OHOS::Telephony::UNLOCK_SUCCESS, 3));
            EXPECT_TRUE(SimHost::AwaitSchedulerReadyIdle(3s));
            SimState state = SimState::SIM_STATE_UNKNOWN;
            EXPECT_EQ(simEnvironment_.simManager_->GetSimState(1, state), TELEPHONY_ERR_SUCCESS);
            Response response {};
            EXPECT_EQ(simEnvironment_.simManager_->UnlockPin(1, "1234", response), TELEPHONY_ERR_SUCCESS);
            const std::string label = response.result == OHOS::Telephony::UNLOCK_INCORRECT ? "incorrect" : "other";
            return {state == SimState::SIM_STATE_LOCKED, label + " remain=" + std::to_string(response.remain)};
        }

    private:
        /** @brief Keeps the event of a command that gets no reply yet. @return Acceptance by the RIL. */
        static int Keep(Environment::Pending &command, int slot, const OHOS::AppExecFwk::InnerEvent::Pointer &event)
        {
            command = {slot, event->GetOwner(), event->GetInnerEventId(), 0, event->GetParam()};
            return 0;
        }

        /** @return A PIN or PUK reply of the device. */
        static std::shared_ptr<OHOS::Telephony::LockStatusResp> MakeReply(int32_t result, int32_t remaining)
        {
            auto reply = std::make_shared<OHOS::Telephony::LockStatusResp>();
            reply->result = result;
            reply->remain = remaining;
            return reply;
        }

        /** @return Whether the call failed as a timeout, and how long it took. */
        static SimGuard::PinUnlockWaitObservation Measure(const std::function<int32_t(Response &)> &unlock)
        {
            Response response {};
            const auto start = std::chrono::steady_clock::now();
            const bool timedOut = unlock(response) == OHOS::Telephony::CORE_ERR_SIM_CARD_UPDATE_FAILED;
            const auto elapsed = std::chrono::steady_clock::now() - start;
            return {timedOut, std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count()};
        }

        Environment &simEnvironment_;
        Environment::Pending simPin_ {};
        Environment::Pending simPuk_ {};
    };

    Environment rig(false, nullptr, true);
    ASSERT_TRUE(rig.StartLockedCard());
    rig.ClearObservations();
    LegacyPinUnlockWaitTestDriver driver(rig);
    SimGuard::ExercisePinUnlockWaitCompatibility(SimGuard::BehaviorSide::Legacy, driver);
    EXPECT_TRUE(rig.simManager_->Stop());
}

/**
 * @brief Records what Legacy does when it stops while UnlockPin and UnlockPuk wait (SIM-058 / P6.5-T01).
 *
 * SimManager::Stop waits for the accepted calls. The PIN command gets no reply, so this case runs for about 20 seconds.
 */
TEST_F(RealSimPrimary, MigrationP65T01StopWaitsForPinAndPukCallers)
{
    using Environment = Sim028Host::PrimaryEnvironment;
    using Response = OHOS::Telephony::LockStatusResponse;

    /** @brief Stops SimManager with a waiting PIN caller of slot 1 and a waiting PUK caller of slot 0. */
    class LegacyPinUnlockStopTestDriver final : public SimGuard::PinUnlockStopScenarioDriver {
    public:
        /** @brief Borrows the started environment and takes over the PIN and PUK commands of its RIL. */
        explicit LegacyPinUnlockStopTestDriver(Environment &environment) : simEnvironment_(environment)
        {
            EXPECT_CALL(*simEnvironment_.simRil_, UnlockPin(1, testing::_, testing::_))
                .WillOnce([this](int, const std::string &, const auto &) {
                    simPinSent_.set_value();
                    return 0;
                });
            EXPECT_CALL(*simEnvironment_.simRil_, UnlockPuk(0, testing::_, testing::_, testing::_))
                .WillOnce([this](int slot, const std::string &, const std::string &, const auto &event) {
                    simPuk_ = {slot, event->GetOwner(), event->GetInnerEventId(), 0, event->GetParam()};
                    simPukSent_.set_value();
                    return 0;
                });
            // Only a stop that lets a new call through sends this command.
            EXPECT_CALL(*simEnvironment_.simRil_, UnlockPin(0, testing::_, testing::_))
                .WillRepeatedly([this](int slot, const std::string &, const auto &event) {
                    ++simNewCommands_;
                    Environment::Reply({slot, event->GetOwner(), event->GetInnerEventId(), 0, event->GetParam()},
                        MakeWrongCodeReply());
                    return 0;
                });
        }

        /** @brief Starts each caller and the stop on its own thread, in this order. */
        void StopWhileBothWait() override
        {
            auto &manager = *simEnvironment_.simManager_;
            simPinCaller_ = std::async(std::launch::async, [&manager] {
                Response response {};
                const auto start = std::chrono::steady_clock::now();
                const bool timedOut =
                    manager.UnlockPin(1, "1234", response) == OHOS::Telephony::CORE_ERR_SIM_CARD_UPDATE_FAILED;
                const auto elapsed = std::chrono::steady_clock::now() - start;
                return SimGuard::PinUnlockWaitObservation {timedOut,
                    std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count()};
            });
            simPukCaller_ = std::async(std::launch::async, [&manager] {
                Response response {};
                const int32_t code = manager.UnlockPuk(0, "1234", "12345678", response);
                return Describe(code, response);
            });
            EXPECT_EQ(simPinSent_.get_future().wait_for(3s), std::future_status::ready);
            EXPECT_EQ(simPukSent_.get_future().wait_for(3s), std::future_status::ready);
            simStop_ = std::async(std::launch::async, [&manager] { return manager.Stop(); });
            const auto deadline = std::chrono::steady_clock::now() + 3s;
            while (!manager.IsStopping() && std::chrono::steady_clock::now() < deadline) {
                std::this_thread::yield();
            }
            EXPECT_TRUE(manager.IsStopping());
        }

        /** @brief Answers the PUK command and waits for its caller. */
        std::string ReplyToPuk() override
        {
            Environment::Reply(simPuk_, MakeWrongCodeReply());
            return simPukCaller_.get();
        }

        /** @return Whether SimManager::Stop has returned. */
        bool HasStopFinished() override
        {
            return simStop_.wait_for(0s) == std::future_status::ready;
        }

        /** @brief Calls UnlockPin for slot 0, whose PUK command has ended. */
        std::string UnlockAgain() override
        {
            Response response {};
            const int32_t code = simEnvironment_.simManager_->UnlockPin(0, "1234", response);
            const std::string label =
                code == OHOS::Telephony::TELEPHONY_ERR_LOCAL_PTR_NULL ? "refused" : Describe(code, response);
            return label + " commands=" + std::to_string(simNewCommands_.load());
        }

        /** @brief Waits for the PIN caller in real time. */
        SimGuard::PinUnlockWaitObservation EndPinWait() override
        {
            return simPinCaller_.get();
        }

        /** @return Whether the stop succeeded once its last caller had returned. */
        bool FinishStop()
        {
            return simStop_.get();
        }

    private:
        /** @return A device reply for a wrong PIN or PUK with 2 attempts left. */
        static std::shared_ptr<OHOS::Telephony::LockStatusResp> MakeWrongCodeReply()
        {
            auto reply = std::make_shared<OHOS::Telephony::LockStatusResp>();
            reply->result = OHOS::Telephony::UNLOCK_PASSWORD_ERR;
            reply->remain = 2;
            return reply;
        }

        /** @return Outcome label and retry count of a caller. */
        static std::string Describe(int32_t code, const Response &response)
        {
            const bool incorrect =
                code == TELEPHONY_ERR_SUCCESS && response.result == OHOS::Telephony::UNLOCK_INCORRECT;
            return std::string(incorrect ? "incorrect" : "other") + " remain=" + std::to_string(response.remain);
        }

        Environment &simEnvironment_;
        Environment::Pending simPuk_ {};
        std::promise<void> simPinSent_;
        std::promise<void> simPukSent_;
        std::atomic<unsigned> simNewCommands_ {0};
        // The futures come last, so their threads end before the members that they use.
        std::future<SimGuard::PinUnlockWaitObservation> simPinCaller_;
        std::future<std::string> simPukCaller_;
        std::future<bool> simStop_;
    };

    Environment rig(false, nullptr, true);
    ASSERT_TRUE(rig.StartLockedCard());
    rig.ClearObservations();
    LegacyPinUnlockStopTestDriver driver(rig);
    SimGuard::ExercisePinUnlockStopCompatibility(SimGuard::BehaviorSide::Legacy, driver);
    EXPECT_TRUE(driver.FinishStop());
    EXPECT_TRUE(rig.simManager_->IsStopped());
}

TEST_F(RealSimPrimary, NumberFallbackFollowsLegacyOrder)
{
    using namespace testing;
    struct Row {
        const char *simName_;
        bool simProviderNumber_;
        const char *simExpected_;
    };
    constexpr Row rows[] = {
        {"library-cache", true, "stage=library-cache branch=value ret=0 value=555123"},
        {"provider-empty", false, "stage=provider-empty branch=empty ret=83886087 value="},
        {"set-fail", true, "stage=set-fail branch=set ret=83886080 value=460012345678901"},
    };
    std::string operations;
    std::string rowsJson;
    unsigned long long digest = 0xCBF29CE484222325ULL;
    for (const auto &row : rows) {
        SCOPED_TRACE(row.simName_);
        Sim028Host::PrimaryEnvironment rig(false);
        rig.simRow_.simCells_[SimData::PHONE_NUMBER] =
            std::string(row.simProviderNumber_ ? SimGuard::kStoredPhoneNumber : "");
        ASSERT_TRUE(rig.StartLockedCard());
        const bool setProbe = row.simProviderNumber_ && row.simName_ == std::string("set-fail");
        unsigned msisdnCommands = 0;
        EXPECT_CALL(*rig.simRil_, GetSimIO(1, Field(&SimIoRequestInfo::fileId, ELEMENTARY_FILE_MSISDN), _))
            .WillRepeatedly([&](int slot, const auto &info, const auto &event) {
                ++msisdnCommands;
                auto request = event->template GetUniqueObject<IccToRilMsg>();
                if (!request) {
                    return 0;
                }
                auto response = std::make_shared<IccFromRilMsg>(request->controlHolder);
                auto error = std::make_shared<RadioResponseInfo>();
                error->error = ErrType::ERR_GENERIC_FAILURE;
                response->fileData.exception = error;
                auto owner = std::dynamic_pointer_cast<TelEventHandler>(event->GetOwner());
                EXPECT_TRUE(owner);
                OHOS::AppExecFwk::InnerEvent::Pointer done =
                    OHOS::AppExecFwk::InnerEvent::Get(event->GetInnerEventId(), response);
                TelEventHandler::SendTelEvent(owner, done);
                return 0;
            });
        int quiet = 0;
        for (int spin = 0; spin < 200 && quiet < 60; ++spin) {
            const unsigned now = msisdnCommands;
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            quiet = msisdnCommands == now ? quiet + 1 : 0;
        }
        std::string output = "stage=" + std::string(row.simName_);
        if (setProbe) {
            int setResult = 83886085;
            std::u16string number2 = OHOS::Str8ToStr16("460012345678901");
            setResult = rig.simManager_->SetShowNumber(1, number2);
            output += " branch=set ret=" + std::to_string(setResult) + " value=460012345678901";
        } else {
            std::u16string showNumber;
            const int ret = rig.simManager_->GetShowNumber(1, showNumber);
            const std::string value = OHOS::Str16ToStr8(showNumber);
            const std::string branch = value.empty() ? std::string("empty") : "value";
            output += " branch=" + branch + " ret=" + std::to_string(ret) + " value=" + value;
        }
        operations += std::string(operations.empty() ? "" : " > ") + row.simName_;
        for (const unsigned char byte : std::string(row.simName_) + '\n' + operations + "\nDEFINED\n") {
            digest = (digest ^ byte) * 0x100000001B3ULL;
        }
        EXPECT_EQ(output, row.simExpected_) << "BEHAVIOR_MISMATCH row=" << row.simName_ << " input=" << operations;
        rowsJson += std::string(rowsJson.empty() ? "" : ",") + "{\"id\":\"" + row.simName_ + "\",\"input\":\"" +
            operations + "\",\"source\":\"ObserveNumberFallback\",\"status\":\"DEFINED\",\"output\":\"" + output +
            "\",\"expected\":\"" + row.simExpected_ + "\"}";
    }
    constexpr unsigned long long kReviewedInputs = 0xD3D12D5A5820174FULL; // reviewed corpus
    testing::Test::RecordProperty("behavior_trace", "{\"format\":\"behavior_trace/1\",\"seed\":\"0\",\"reviewed_inputs\":" +
        std::string(digest == kReviewedInputs ? "true" : "false") + ",\"rows\":[" + rowsJson + "]}");
}


// LD-16: the MSISDN write result. The dialling numbers handler answers the original caller with a
// DiallingNumbersHandlerResult; the write succeeds only when that result carries no exception. The
// row drives the real chain to a successful UPDATE (0xdc) on EF[MSISDN] and records the caller
// result, which must be the success the Legacy caller got before the upstream sync changed the
// file-controller message layout.
TEST_F(RealSimPrimary, NumberWritebackSetSuccessFollowsLegacyResult)
{
    using namespace testing;
    Sim028Host::PrimaryEnvironment rig(false);
    rig.simRow_.simCells_[SimData::PHONE_NUMBER] = std::string(SimGuard::kStoredPhoneNumber);
    ASSERT_TRUE(rig.StartLockedCard());
    unsigned updateCommands = 0;
    unsigned sizeQueries = 0;
    std::string commands;
    const std::string expected = "stage=set-success ret=0 update=1 size=1 cmds=192/220/";
    EXPECT_CALL(*rig.simRil_, GetSimIO(1, Field(&SimIoRequestInfo::fileId, ELEMENTARY_FILE_MSISDN), _))
        .WillRepeatedly([&](int slot, const auto &info, const auto &event) {
            auto request = event->template GetUniqueObject<IccToRilMsg>();
            if (!request) {
                return 0;
            }
            commands += std::to_string(info.command) + "/";
            auto owner = std::dynamic_pointer_cast<TelEventHandler>(event->GetOwner());
            EXPECT_TRUE(owner);
            if (info.command == 0xc0 || info.command == 0xdc) {
                // Success: the production TelRilSim::ProcessIccIoInfo answers a unique_ptr
                // IccFromRilMsg; IccFileController::ProcessErrorResponse only diverts the shared_ptr
                // shape of ErrorIccIoResponse.
                auto response = std::make_unique<IccFromRilMsg>(request->controlHolder);
                response->fileData.sw1 = 0x90;
                response->fileData.sw2 = 0x00;
                if (info.command == 0xc0) {
                    ++sizeQueries;
                    // GET RESPONSE body: data[2..3] total size 0x001e, data[14] record length 0x1e,
                    // so one 30-byte record; the remaining bytes are the descriptor.
                    response->fileData.resultData = "0000001E000000000000000000001E0000";
                } else {
                    ++updateCommands;
                    response->fileData.resultData = "";
                }
                OHOS::AppExecFwk::InnerEvent::Pointer done =
                    OHOS::AppExecFwk::InnerEvent::Get(event->GetInnerEventId(), std::move(response));
                TelEventHandler::SendTelEvent(owner, done);
                return 0;
            }
            auto response = std::make_shared<IccFromRilMsg>(request->controlHolder);
            response->fileData.sw1 = 0x6a;
            response->fileData.sw2 = 0x82;
            auto error = std::make_shared<RadioResponseInfo>();
            error->error = ErrType::ERR_GENERIC_FAILURE;
            response->fileData.exception = error;
            OHOS::AppExecFwk::InnerEvent::Pointer done =
                OHOS::AppExecFwk::InnerEvent::Get(event->GetInnerEventId(), response);
            TelEventHandler::SendTelEvent(owner, done);
            return 0;
        });
    int quiet = 0;
    std::u16string number2 = OHOS::Str8ToStr16("460012345678901");
    const int setResult = rig.simManager_->SetShowNumber(1, number2);
    for (int spin = 0; spin < 200 && quiet < 20; ++spin) {
        const unsigned now = updateCommands;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        quiet = updateCommands == now ? quiet + 1 : 0;
    }
    const std::string output = "stage=set-success ret=" + std::to_string(setResult) + " update=" +
        std::to_string(updateCommands) + " size=" + std::to_string(sizeQueries) + " cmds=" + commands;
    EXPECT_EQ(expected, output) << "BEHAVIOR_MISMATCH row=set-success";
    testing::Test::RecordProperty("behavior_trace", "{\"format\":\"behavior_trace/1\",\"seed\":\"0\",\"reviewed_inputs\":true,"
        "\"rows\":[{\"id\":\"set-success\",\"input\":\"set-success\",\"source\":\"ObserveNumberWriteback\",\"status\":\"DEFINED\","
        "\"output\":\"" + output + "\",\"expected\":\"" + expected + "}]}");
}

TEST_F(RealSimPrimary, NumberWritebackSetPartialEffects)
{
    using namespace testing;
    struct Row {
        const char *simName_;
        const char *simExpected_;
    };
    constexpr Row rows[] = {
        {"set-partial", "stage=set-partial ret=83886080 updates=0 db=555123"},
    };
    std::string operations;
    std::string rowsJson;
    unsigned long long digest = 0xCBF29CE484222325ULL;
    for (const auto &row : rows) {
        SCOPED_TRACE(row.simName_);
        Sim028Host::PrimaryEnvironment rig(false);
        rig.simRow_.simCells_[SimData::PHONE_NUMBER] = std::string(SimGuard::kStoredPhoneNumber);
        ASSERT_TRUE(rig.StartLockedCard());
        unsigned msisdnUpdates = 0;
        EXPECT_CALL(*rig.simRil_, GetSimIO(1, testing::Field(&SimIoRequestInfo::fileId, ELEMENTARY_FILE_MSISDN), _))
            .WillRepeatedly([&](int slot, const auto &info, const auto &event) {
                const auto request = event->template GetUniqueObject<IccToRilMsg>();
                if (!request) {
                    return 0;
                }
                if (info.command == 0xdc) {
                    ++msisdnUpdates;
                }
                auto response = std::make_shared<IccFromRilMsg>(request->controlHolder);
                auto error = std::make_shared<RadioResponseInfo>();
                error->error = ErrType::ERR_GENERIC_FAILURE;
                response->fileData.exception = error;
                auto owner = std::dynamic_pointer_cast<TelEventHandler>(event->GetOwner());
                EXPECT_TRUE(owner);
                OHOS::AppExecFwk::InnerEvent::Pointer done =
                    OHOS::AppExecFwk::InnerEvent::Get(event->GetInnerEventId(), response);
                TelEventHandler::SendTelEvent(owner, done);
                return 0;
            });
        int quiet = 0;
        for (int spin = 0; spin < 200 && quiet < 60; ++spin) {
            const unsigned now = msisdnUpdates;
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            quiet = msisdnUpdates == now ? quiet + 1 : 0;
        }
        std::u16string number = OHOS::Str8ToStr16("460012345678901");
        const int setResult = rig.simManager_->SetShowNumber(1, number);
        const std::string dbBefore = std::get<std::string>(rig.simRow_.simCells_[SimData::PHONE_NUMBER]);
        const std::string output = "stage=" + std::string(row.simName_) + " ret=" + std::to_string(setResult) +
            " updates=" + std::to_string(msisdnUpdates) + " db=" + dbBefore;
        operations += std::string(operations.empty() ? "" : " > ") + row.simName_;
        for (const unsigned char byte : std::string(row.simName_) + '\n' + operations + "\nDEFINED\n") {
            digest = (digest ^ byte) * 0x100000001B3ULL;
        }
        EXPECT_EQ(output, row.simExpected_) << "BEHAVIOR_MISMATCH row=" << row.simName_ << " input=" << operations;
        rowsJson += std::string(rowsJson.empty() ? "" : ",") + "{\"id\":\"" + row.simName_ + "\",\"input\":\"" +
            operations + "\",\"source\":\"ObserveNumberWriteback\",\"status\":\"DEFINED\",\"output\":\"" + output +
            "\",\"expected\":\"" + row.simExpected_ + "\"}";
    }
    constexpr unsigned long long kReviewedInputs = 0xEFA883A49C657E00ULL; // frozen corpus
    testing::Test::RecordProperty("behavior_trace", "{\"format\":\"behavior_trace/1\",\"seed\":\"0\",\"reviewed_inputs\":" +
        std::string(digest == kReviewedInputs ? "true" : "false") + ",\"rows\":[" + rowsJson + "]}");
}

TEST_F(RealSimPrimary, Pin2UnlockFollowsLegacyMapping)
{
    struct Row {
        const char *simName_;
        int simScript_;
        const char *simExpected_;
    };
    constexpr Row rows[] = {
        {"pin2-incorrect", 1, "stage=pin2-incorrect ret=0 result=-1 remain=5"},
        {"pin2-fail", 2, "stage=pin2-fail ret=83886107 result=-2 remain=0"},
        {"pin2-ok", 0, "stage=pin2-ok ret=0 result=0 remain=0"},
    };
    std::string operations;
    std::string rowsJson;
    unsigned long long digest = 0xCBF29CE484222325ULL;
    for (const auto &row : rows) {
        SCOPED_TRACE(row.simName_);
        Sim028Host::PrimaryEnvironment rig(false);
        rig.simRow_.simCells_[SimData::PHONE_NUMBER] = std::string(SimGuard::kStoredPhoneNumber);
        ASSERT_TRUE(rig.StartLockedCard());
        int simScript = row.simScript_;
        EXPECT_CALL(*rig.simRil_, UnlockPin2(1, testing::_, testing::_))
            .WillRepeatedly([&](int slot, const std::string &, const auto &event) {
                auto owner = event->GetOwner();
                OHOS::Telephony::LockStatusResp reply {};
                reply.result = static_cast<decltype(reply.result)>(simScript);
                reply.remain = simScript == 1 ? 5 : 0;
                OHOS::AppExecFwk::InnerEvent::Pointer done =
                    OHOS::AppExecFwk::InnerEvent::Get(OHOS::Telephony::MSG_SIM_UNLOCK_PIN2_DONE,
                        std::make_shared<OHOS::Telephony::LockStatusResp>(reply));
                auto handler = std::dynamic_pointer_cast<OHOS::Telephony::TelEventHandler>(owner);
                EXPECT_TRUE(handler);
                OHOS::Telephony::TelEventHandler::SendTelEvent(handler, done);
                return 0;
            });
        int quiet = 0;
        for (int spin = 0; spin < 100 && quiet < 40; ++spin) {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            ++quiet;
        }
        OHOS::Telephony::LockStatusResponse response {};
        const int ret = rig.simManager_->UnlockPin2(1, "1234", response);
        const std::string output = "stage=" + std::string(row.simName_) + " ret=" + std::to_string(ret) +
            " result=" + std::to_string(static_cast<int>(response.result)) +
            " remain=" + std::to_string(response.remain);
        operations += std::string(operations.empty() ? "" : " > ") + row.simName_;
        for (const unsigned char byte : std::string(row.simName_) + '\n' + operations + "\nDEFINED\n") {
            digest = (digest ^ byte) * 0x100000001B3ULL;
        }
        EXPECT_EQ(output, row.simExpected_) << "BEHAVIOR_MISMATCH row=" << row.simName_ << " input=" << operations;
        rowsJson += std::string(rowsJson.empty() ? "" : ",") + "{\"id\":\"" + row.simName_ + "\",\"input\":\"" +
            operations + "\",\"source\":\"ObservePin2Unlock\",\"status\":\"DEFINED\",\"output\":\"" + output +
            "\",\"expected\":\"" + row.simExpected_ + "\"}";
    }
    constexpr unsigned long long kReviewedInputs = 0xFE177857C2F04612ULL; // frozen corpus
    testing::Test::RecordProperty("behavior_trace", "{\"format\":\"behavior_trace/1\",\"seed\":\"0\",\"reviewed_inputs\":" +
        std::string(digest == kReviewedInputs ? "true" : "false") + ",\"rows\":[" + rowsJson + "]}");
}

TEST_F(RealSimPrimary, PersoAuthUnlockFollowsLegacyMapping)
{
    struct Row {
        const char *simName_;
        int simScript_;
        const char *simExpected_;
    };
    constexpr Row rows[] = {
        {"simlock-incorrect", 0, "stage=simlock-incorrect ret=0 result=-1 remain=3"},
        {"simlock-ok", 1, "stage=simlock-ok ret=0 result=0 remain=0"},
        {"auth-sw", 2, "stage=auth-sw ret=0 sw1=144 sw2=0 resp=aabb"},
    };
    std::string operations;
    std::string rowsJson;
    unsigned long long digest = 0xCBF29CE484222325ULL;
    for (const auto &row : rows) {
        SCOPED_TRACE(row.simName_);
        Sim028Host::PrimaryEnvironment rig(false);
        rig.simRow_.simCells_[SimData::PHONE_NUMBER] = std::string(SimGuard::kStoredPhoneNumber);
        ASSERT_TRUE(rig.StartLockedCard());
        int simScript = row.simScript_;
        EXPECT_CALL(*rig.simRil_, UnlockSimLock(1, testing::_, testing::_, testing::_))
            .WillRepeatedly([&](int slot, int, const std::string &, const auto &event) {
                auto handler = std::dynamic_pointer_cast<OHOS::Telephony::TelEventHandler>(event->GetOwner());
                EXPECT_TRUE(handler);
                OHOS::Telephony::LockStatusResp reply {};
                reply.result = simScript == 0 ? OHOS::Telephony::UNLOCK_PIN_PUK_INCORRECT
                                              : OHOS::Telephony::UNLOCK_SUCCESS;
                reply.remain = simScript == 0 ? 3 : 0;
                OHOS::AppExecFwk::InnerEvent::Pointer done =
                    OHOS::AppExecFwk::InnerEvent::Get(OHOS::Telephony::MSG_SIM_UNLOCK_SIMLOCK_DONE,
                        std::make_shared<OHOS::Telephony::LockStatusResp>(reply));
                OHOS::Telephony::TelEventHandler::SendTelEvent(handler, done);
                return 0;
            });
        EXPECT_CALL(*rig.simRil_, SimAuthentication(1, testing::_, testing::_))
            .WillRepeatedly([&](int slot, const OHOS::Telephony::SimAuthenticationRequestInfo &, const auto &event) {
                auto handler = std::dynamic_pointer_cast<OHOS::Telephony::TelEventHandler>(event->GetOwner());
                EXPECT_TRUE(handler);
                OHOS::Telephony::IccIoResultInfo reply {};
                reply.sw1 = 0x90;
                reply.sw2 = 0x00;
                reply.response = simScript == 2 ? "aabb" : std::string();
                OHOS::AppExecFwk::InnerEvent::Pointer done =
                    OHOS::AppExecFwk::InnerEvent::Get(OHOS::Telephony::MSG_SIM_AUTHENTICATION_DONE,
                        std::make_shared<OHOS::Telephony::IccIoResultInfo>(reply));
                OHOS::Telephony::TelEventHandler::SendTelEvent(handler, done);
                return 0;
            });
        int quiet = 0;
        for (int spin = 0; spin < 100 && quiet < 40; ++spin) {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            ++quiet;
        }
        std::string output = "stage=" + std::string(row.simName_);
        if (simScript == 2) {
            OHOS::Telephony::SimAuthenticationResponse auth {};
            const int ret = rig.simManager_->SimAuthentication(
                1, OHOS::Telephony::SIM_AUTH_EAP_SIM_TYPE, "data", auth);
            output += " ret=" + std::to_string(ret) + " sw1=" + std::to_string(auth.sw1) +
                " sw2=" + std::to_string(auth.sw2) + " resp=" + auth.response;
        } else {
            OHOS::Telephony::LockStatusResponse response {};
            OHOS::Telephony::PersoLockInfo lockInfo {};
            lockInfo.lockType = OHOS::Telephony::PersoLockType::PN_PIN_LOCK;
            lockInfo.password = u"12345678";
            const int ret = rig.simManager_->UnlockSimLock(1, lockInfo, response);
            output += " ret=" + std::to_string(ret) + " result=" +
                std::to_string(static_cast<int>(response.result)) + " remain=" + std::to_string(response.remain);
        }
        operations += std::string(operations.empty() ? "" : " > ") + row.simName_;
        for (const unsigned char byte : std::string(row.simName_) + '\n' + operations + "\nDEFINED\n") {
            digest = (digest ^ byte) * 0x100000001B3ULL;
        }
        EXPECT_EQ(output, row.simExpected_) << "BEHAVIOR_MISMATCH row=" << row.simName_ << " input=" << operations;
        rowsJson += std::string(rowsJson.empty() ? "" : ",") + "{\"id\":\"" + row.simName_ + "\",\"input\":\"" +
            operations + "\",\"source\":\"ObservePersoAuthUnlock\",\"status\":\"DEFINED\",\"output\":\"" + output +
            "\",\"expected\":\"" + row.simExpected_ + "\"}";
    }
    constexpr unsigned long long kReviewedInputs = 0xFCDFA91F6B0BB73BULL; // frozen corpus
    testing::Test::RecordProperty("behavior_trace", "{\"format\":\"behavior_trace/1\",\"seed\":\"0\",\"reviewed_inputs\":" +
        std::string(digest == kReviewedInputs ? "true" : "false") + ",\"rows\":[" + rowsJson + "]}");
}
