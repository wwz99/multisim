// SPDX-License-Identifier: Apache-2.0
/** @file Exercises the real Core Primary setter against the two existing Host replacement configurations. */

#include <iomanip>
#include <sstream>
#include <gtest/gtest.h>

#include "core_service_errors.h"
#include "core_manager_inner.h"
#include "../../internal/replacement/ims_replacement_test_host.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {

/**
 * @brief Captures one complete synchronous Primary operation and its external effects.
 * @param[in,out] host Published fixture exposing the real Core consumer.
 * @param[in,out] trace Ordered Oracle events shared by both replacement executables.
 * @param[in] slot Original slot given to Core.
 * @param[in] expected Expected synchronous public result.
 */
void ObservePrimary(ImsReplacementTestHost &host, std::vector<std::string> &trace, int32_t slot, int32_t expected)
{
    auto &platform = host.RolePlatform();
    trace.push_back("entry:" + std::to_string(slot));
    const auto result = host.SetPrimaryThroughCore(slot);
    EXPECT_EQ(result, expected);
    const auto effects = platform.TakeEffects();
    trace.insert(trace.end(), effects.begin(), effects.end());
    trace.push_back("return:" + std::to_string(result));
    const auto dataSlot = host.InvokeDefaultRole([](auto &cmi) { return cmi.GetDefaultCellularDataSlotId(); });
    trace.push_back("projection:" + std::to_string(host.ReadPrimarySlot()) + ":" + std::to_string(dataSlot));
    trace.push_back("stored:" + platform.simStoredPreference_ + ":" + platform.simStoredPrimary_ + ":" +
        platform.simStoredPrimaryIccid_ + ":" + platform.simStoredData_);
}

/**
 * @brief Records the ordered transcript in the existing GTest XML result stream.
 * @param[in] trace Effects and return values from the completed scenario.
 */
void RecordPrimaryTrace(const std::vector<std::string> &trace)
{
    std::ostringstream json;
    json << "{\"trace\":[";
    const char *separator = "";
    for (const auto &event : trace) {
        json << separator << std::quoted(event);
        separator = ",";
    }
    json << "]}";
    testing::Test::RecordProperty("primary_replacement_observation", json.str());
}
}

// SIM_TEST_FLOW_BEGIN
// id: PrimaryReplacement.ParameterOnlyThroughCore
// business: Parameter-only Primary switching through the real Core consumer
// preconditions: Two active subscriptions and slot 0 routed to the primary modem
// level: service_integration
// entry_type: direct_service
// production_entry: CoreServiceSim::SetPrimarySlotId
// production_source: ../../services/core/src/core_service_sim.cpp
// call_chain: CoreServiceSim::SetPrimarySlotId → ISimManager ⇢ SimModule::SetManualManagerPrimarySlotId → SimAssignmentService::StartPrimarySwitch
// test_doubles: RIL observations, system identity and parameters, and platform notifications
// assertions: Automatic setup, parameter error continuation, repeated selection, invalid position and ordered effects
// breakpoints: ../../services/core/src/core_service_sim.cpp#CoreServiceSim::SetPrimarySlotId | infrastructure/assembly/sim_module_factory.cpp#SimModule::SetManualManagerPrimarySlotId | role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: Linux replacement Host with controlled platform responses, no native IPC or physical device
// binary_target: sim_test_replacement_target_host
// SIM_TEST_FLOW_END
TEST(PrimaryReplacement, ParameterOnlyThroughCore)
{
    auto host = MakeImsReplacementTestHost();
    ASSERT_NO_FATAL_FAILURE(host->StartPrimary(PrimaryRadioTestMode::PARAMETER_ONLY));
    auto &platform = host->RolePlatform();
    EXPECT_EQ(host->SetAutomaticPrimary(0), TELEPHONY_ERR_SUCCESS);
    const auto baseline = platform.TakeEffects();
    EXPECT_EQ(platform.simStoredPreference_, "false");
    for (const auto &effect : baseline) {
        EXPECT_EQ(effect.find(DefaultRoleTestPlatform::PREFERENCE_PARAMETER), std::string::npos);
        EXPECT_NE(effect.find("radio:"), 0u);
    }

    std::vector<std::string> trace;
    platform.simPreferenceResult_ = -1;
    ObservePrimary(*host, trace, 0, TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(platform.simStoredPreference_, "false");
    platform.simPreferenceResult_ = 0;
    ObservePrimary(*host, trace, 0, TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(platform.simStoredPreference_, "true");
    ObservePrimary(*host, trace, -1, TELEPHONY_ERR_NO_SIM_CARD);
    EXPECT_EQ(platform.simStoredPrimary_, "0");
    EXPECT_EQ(platform.simStoredData_, "0");
    RecordPrimaryTrace(trace);
    EXPECT_TRUE(host->Stop());
    EXPECT_TRUE(host->Release());
}

// SIM_TEST_FLOW_BEGIN
// id: PrimaryReplacement.DedicatedRadioThroughCore
// business: User-selected radio switching through the real Core consumer
// preconditions: Two active subscriptions, primary modem on slot 0 and dedicated device support
// level: service_integration
// entry_type: direct_service
// production_entry: CoreServiceSim::SetPrimarySlotId
// production_source: ../../services/core/src/core_service_sim.cpp
// call_chain: CoreServiceSim::SetPrimarySlotId → ISimManager ⇢ SimModule::SetManualManagerPrimarySlotId → SimAssignmentService::StartPrimarySwitch → SimResourceRadioRuntime::SwitchPrimaryRadio
// test_doubles: Dedicated RIL response, system identity and parameters, and platform notifications
// assertions: Failed device result preserves projection; successful device result commits after the reply
// breakpoints: ../../services/core/src/core_service_sim.cpp#CoreServiceSim::SetPrimarySlotId | infrastructure/assembly/sim_module_factory.cpp#SimModule::SetManualManagerPrimarySlotId | role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: Linux replacement Host with controlled platform responses, no native IPC or physical device
// binary_target: sim_test_replacement_target_host
// SIM_TEST_FLOW_END
TEST(PrimaryReplacement, DedicatedRadioThroughCore)
{
    auto host = MakeImsReplacementTestHost();
    ASSERT_NO_FATAL_FAILURE(host->StartPrimary(PrimaryRadioTestMode::DEDICATED));
    auto &platform = host->RolePlatform();
    ASSERT_EQ(host->SetAutomaticPrimary(0), TELEPHONY_ERR_SUCCESS);
    platform.TakeEffects();

    std::vector<std::string> trace;
    platform.simRejectPrimaryRadio_ = true;
    ObservePrimary(*host, trace, 1, TELEPHONY_ERR_LOCAL_PTR_NULL);
    EXPECT_EQ(platform.simStoredPrimary_, "0");
    EXPECT_EQ(platform.simStoredData_, "0");
    platform.simRejectPrimaryRadio_ = false;
    ObservePrimary(*host, trace, 1, TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(platform.simStoredPrimary_, "1");
    EXPECT_EQ(platform.simStoredData_, "1");
    RecordPrimaryTrace(trace);
    EXPECT_TRUE(host->Stop());
    EXPECT_TRUE(host->Release());
}
// SIM_TEST_FLOW_BEGIN
// id: PrimaryReplacement.ProtocolThroughCore
// business: Ordinary CHECK, UPDATE and COMPLETE through the real Core consumer
// preconditions: Two active subscriptions, primary modem on slot 0 and ordinary protocol support
// level: service_integration
// entry_type: direct_service
// production_entry: CoreServiceSim::SetPrimarySlotId
// production_source: ../../services/core/src/core_service_sim.cpp
// call_chain: CoreServiceSim::SetPrimarySlotId → ISimManager ⇢ SimModule::SetManualManagerPrimarySlotId → SimAssignmentService::StartPrimarySwitch → SimResourceRadioRuntime::SwitchPrimaryRadio → SimAssignmentService::FinishProtocolPhase → SimModule::RefreshProtocolCards
// test_doubles: Correlated modem-member and status replies, system identity and parameters, and platform notifications
// assertions: Six correlated commands with frozen capabilities and prewrite/commit ordering, deferred PIN and failed status responses
// breakpoints: ../../services/core/src/core_service_sim.cpp#CoreServiceSim::SetPrimarySlotId | infrastructure/assembly/sim_module_factory.cpp#SimModule::SetManualManagerPrimarySlotId | role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch | infrastructure/assembly/sim_module_factory.cpp#SimModule::RefreshProtocolCards | card/runtime/card_observation_runtime.cpp#SimCardObservationRuntime::PrepareStatusRead
// coverage_boundary: Linux replacement Host with controlled platform responses, no native IPC or physical device
// binary_target: sim_test_replacement_target_host
// SIM_TEST_FLOW_END
TEST(PrimaryReplacement, ProtocolThroughCore)
{
    auto host = MakeImsReplacementTestHost();
    ASSERT_NO_FATAL_FAILURE(host->StartPrimary(PrimaryRadioTestMode::PROTOCOL));
    auto &platform = host->RolePlatform();
    ASSERT_EQ(host->SetAutomaticPrimary(0), TELEPHONY_ERR_SUCCESS);
    platform.TakeEffects();

    std::vector<std::string> trace;
    ObservePrimary(*host, trace, 1, TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(platform.simStoredPreference_, "true");
    EXPECT_EQ(platform.simStoredPrimary_, "1");
    EXPECT_EQ(platform.simStoredData_, "1");
    RecordPrimaryTrace(trace);
    host->VerifyProtocolRefresh();
    EXPECT_TRUE(host->Stop());
    EXPECT_TRUE(host->Release());
}

// SIM_TEST_FLOW_BEGIN
// id: PrimaryReplacement.AbsentPhysicalCardThroughCore
// business: Core rejection for a configured slot with no physical card
// preconditions: Only slot 1 has a verified application and active account
// level: service_integration
// entry_type: direct_service
// production_entry: CoreServiceSim::SetPrimarySlotId
// production_source: ../../services/core/src/core_service_sim.cpp
// call_chain: CoreServiceSim::SetPrimarySlotId → ISimManager ⇢ SimModule::HasManagerSimCard
// test_doubles: Card and account startup evidence and platform permission and parameter boundaries
// assertions: The vacant physical slot cannot cause a preference write or a Primary Radio handoff
// breakpoints: ../../services/core/src/core_service_sim.cpp#CoreServiceSim::SetPrimarySlotId | infrastructure/assembly/sim_module_factory.cpp#SimModule::HasManagerSimCard
// coverage_boundary: Linux replacement Host, no real card or product adapter
// binary_target: sim_test_replacement_target_host
// SIM_TEST_FLOW_END
TEST(PrimaryReplacement, AbsentPhysicalCardThroughCore)
{
    auto host = MakeImsReplacementTestHost();
    ASSERT_NO_FATAL_FAILURE(host->StartPrimary(PrimaryRadioTestMode::PARAMETER_ONLY,
        PrimaryCardsTestMode::SLOT_ONE_PRESENT));
    auto &platform = host->RolePlatform();
    platform.TakeEffects();
    std::vector<std::string> trace;
    ObservePrimary(*host, trace, 0, TELEPHONY_ERR_NO_SIM_CARD);
    EXPECT_EQ(platform.simStoredPreference_, "false");
    RecordPrimaryTrace(trace);
    EXPECT_TRUE(host->Stop());
    EXPECT_TRUE(host->Release());
}

// SIM_TEST_FLOW_BEGIN
// id: PrimaryReplacement.InactivePhysicalCardThroughCore
// business: Core distinguishes an inactive subscription from an absent physical card
// preconditions: Two confirmed physical cards and a persisted inactive subscription in slot 1
// level: service_integration
// entry_type: direct_service
// production_entry: CoreServiceSim::SetPrimarySlotId
// production_source: ../../services/core/src/core_service_sim.cpp
// call_chain: CoreServiceSim::SetPrimarySlotId → ISimManager ⇢ SimModule::HasManagerSimCard → SimModule::IsManagerSimActive
// test_doubles: Confirmed card and Provider startup state, real Core permission and parameter boundaries
// assertions: Card is present, activation veto returns the original error, no preference or business effects follow
// breakpoints: ../../services/core/src/core_service_sim.cpp#CoreServiceSim::SetPrimarySlotId | infrastructure/assembly/sim_module_factory.cpp#SimModule::IsManagerSimActive
// coverage_boundary: Linux replacement Host with two observed cards and inactive account state
// binary_target: sim_test_replacement_target_host
// SIM_TEST_FLOW_END
TEST(PrimaryReplacement, InactivePhysicalCardThroughCore)
{
    auto host = MakeImsReplacementTestHost();
    ASSERT_NO_FATAL_FAILURE(host->StartPrimary(PrimaryRadioTestMode::PARAMETER_ONLY,
        PrimaryCardsTestMode::SLOT_ONE_INACTIVE));
    ASSERT_EQ(host->SetAutomaticPrimary(0), TELEPHONY_ERR_SUCCESS);
    auto &platform = host->RolePlatform();
    platform.TakeEffects();
    const auto [present, active] = host->ReadPrimaryCardFacts(1);
    ASSERT_TRUE(present);
    ASSERT_FALSE(active);
    std::vector<std::string> trace {"card:present", "account:inactive"};
    ObservePrimary(*host, trace, 1, TELEPHONY_ERR_SLOTID_INVALID);
    EXPECT_EQ(platform.simStoredPreference_, "false");
    RecordPrimaryTrace(trace);
    EXPECT_TRUE(host->Stop());
    EXPECT_TRUE(host->Release());
}

// SIM_TEST_FLOW_BEGIN
// id: PrimaryReplacement.BindingLostBeforeAdmissionThroughCore
// business: Recheck a Primary target after the original Core preference write
// preconditions: Two active subscriptions, then slot 1 loses its admitted card identity
// level: service_integration
// entry_type: direct_service
// production_entry: CoreServiceSim::SetPrimarySlotId
// production_source: ../../services/core/src/core_service_sim.cpp
// call_chain: CoreServiceSim::SetPrimarySlotId → ISimManager ⇢ SimModule::SetManualManagerPrimarySlotId → SimLegacyFacade::SetPrimarySlotId
// test_doubles: Original Core parameter callback and card lifecycle observation at the Host boundary
// assertions: Preference write proceeds once, expired subscription cannot cause a Radio handoff, no Primary effects
// breakpoints: ../../services/core/src/core_service_sim.cpp#CoreServiceSim::SetPrimarySlotId | infrastructure/compatibility/api/legacy_primary_entry.cpp#SimLegacyFacade::SetPrimarySlotId
// coverage_boundary: Linux Host, replacement has no verified account at Manager admission
// binary_target: sim_test_replacement_target_host
// SIM_TEST_FLOW_END
TEST(PrimaryReplacement, BindingLostBeforeAdmissionThroughCore)
{
    auto host = MakeImsReplacementTestHost();
    ASSERT_NO_FATAL_FAILURE(host->StartPrimary(PrimaryRadioTestMode::PARAMETER_ONLY));
    ASSERT_EQ(host->SetAutomaticPrimary(0), TELEPHONY_ERR_SUCCESS);
    auto &platform = host->RolePlatform();
    platform.TakeEffects();
    const std::pair<bool, bool> initialCard {true, true};
    ASSERT_EQ(host->ReadPrimaryCardFacts(1), initialCard);
    platform.simAfterPrimaryPreferenceWrite_ = [&] {
        EXPECT_TRUE(host->LosePrimaryCardBinding());
        platform.Record("original_binding:lost");
    };
    std::vector<std::string> trace;
    ObservePrimary(*host, trace, 1, TELEPHONY_ERR_NO_SIM_CARD);
    EXPECT_EQ(platform.simStoredPreference_, "true");
    EXPECT_EQ(platform.simStoredPrimary_, "0");
    EXPECT_EQ(platform.simStoredData_, "0");
    RecordPrimaryTrace(trace);
    EXPECT_TRUE(host->Stop());
    EXPECT_TRUE(host->Release());
}

// SIM_TEST_FLOW_BEGIN
// id: PrimaryReplacement.InFlightDedicatedSwitchThroughCore
// business: Drain a real Primary caller and validate the next graph's device response ownership
// preconditions: Two active subscriptions and a held dedicated Radio reply
// level: service_integration
// entry_type: direct_service
// production_entry: CoreServiceSim::SetPrimarySlotId
// production_source: ../../services/core/src/core_service_sim.cpp
// call_chain: CoreServiceSim::SetPrimarySlotId → ISimManager ⇢ SimModule::SetManualManagerPrimarySlotId → SimResourceRadioRuntime::AcceptDeviceResult
// test_doubles: Original device reply held at the external Radio boundary
// assertions: Close rejects a new caller, pending caller retains the graph, retry releases it, prior Target reply cannot settle a new request
// breakpoints: ../../services/core/src/core_service_sim.cpp#CoreServiceSim::SetPrimarySlotId | device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::AcceptDeviceResult
// coverage_boundary: Linux replacement Host with exact captured device responses
// binary_target: sim_test_replacement_target_host
// SIM_TEST_FLOW_END
TEST(PrimaryReplacement, InFlightDedicatedSwitchThroughCore)
{
    auto host = MakeImsReplacementTestHost();
    ASSERT_NO_FATAL_FAILURE(host->StartPrimary(PrimaryRadioTestMode::DEDICATED));
    auto &first = host->RolePlatform();
    ASSERT_EQ(host->SetAutomaticPrimary(0), TELEPHONY_ERR_SUCCESS);
    first.TakeEffects();
    const auto manager = host->ManagerLifetime();
    const auto generation = host->InstanceGeneration();
    const auto resource = host->SharedExternalResourceIdentity();
    first.simBeforePrimaryRadioReply_ = [&] {
        EXPECT_FALSE(host->TryDrainPrimaryConsumer());
        EXPECT_EQ(host->SetPrimaryOnClosedCore(), TELEPHONY_ERR_LOCAL_PTR_NULL);
        EXPECT_FALSE(host->Release());
        EXPECT_FALSE(manager.expired());
        EXPECT_EQ(host->SharedExternalResourceIdentity(), resource);
        EXPECT_EQ(first.simStoredPreference_, "true");
        EXPECT_EQ(first.simStoredPrimary_, "0");
        EXPECT_EQ(first.simStoredData_, "0");
        first.Record("consumer_drain:pending");
    };
    std::vector<std::string> trace {"entry:1"};
    const auto result = host->SetPrimaryThroughCore(1);
    EXPECT_EQ(result, TELEPHONY_ERR_SUCCESS);
    const auto effects = first.TakeEffects();
    trace.insert(trace.end(), effects.begin(), effects.end());
    trace.push_back("return:" + std::to_string(result));
    EXPECT_EQ(first.simStoredPrimary_, "1");
    EXPECT_EQ(first.simStoredData_, "1");
    ASSERT_TRUE(host->Stop());
    ASSERT_TRUE(host->Release());
    EXPECT_TRUE(manager.expired());

    ASSERT_NO_FATAL_FAILURE(host->StartPrimary(PrimaryRadioTestMode::DEDICATED));
    ASSERT_GT(host->InstanceGeneration(), generation);
    EXPECT_EQ(host->SharedExternalResourceIdentity(), resource);
    EXPECT_TRUE(host->PreviousInstanceExpired());
    ASSERT_EQ(host->SetAutomaticPrimary(0), TELEPHONY_ERR_SUCCESS);
    auto &second = host->RolePlatform();
    second.TakeEffects();
    if (host->UsesTargetBindingPolicy()) {
        second.simBeforePrimaryRadioReply_ = [&] {
            const auto iccid = second.simStoredPrimaryIccid_;
            EXPECT_TRUE(host->PreviousPrimaryReplyRejected());
            EXPECT_TRUE(host->PreviousPrimaryReplyRejected());
            EXPECT_EQ(second.simStoredPreference_, "true");
            EXPECT_EQ(second.simStoredPrimary_, "0");
            EXPECT_EQ(second.simStoredPrimaryIccid_, iccid);
            EXPECT_EQ(second.simStoredData_, "0");
        };
    }
    ObservePrimary(*host, trace, 1, TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(second.simStoredPrimary_, "1");
    EXPECT_EQ(second.simStoredData_, "1");
    RecordPrimaryTrace(trace);
    EXPECT_TRUE(host->Stop());
    EXPECT_TRUE(host->Release());
}

#if defined(SIM_TARGET_REPLACEMENT_HOST)
// SIM_TEST_FLOW_BEGIN
// id: PrimaryReplacement.ManualAdmissionTimeoutThroughCore
// business: Manual Primary priority through the real Core entry
// preconditions: Confirmed dual-card Target graph with an automatic CMI CHECK in flight
// level: service_integration
// entry_type: direct_service
// production_entry: CoreServiceSim::SetPrimarySlotId
// production_source: ../../services/core/src/core_service_sim.cpp
// call_chain: CoreServiceSim::SetPrimarySlotId → ISimManager ⇢ SimModule::SetManualManagerPrimarySlotId → SimModule::AdmitPrimaryCall
// test_doubles: System identity, parameter store, EF transport, Account Store and timed Radio replies
// assertions: 60 second unavailable result leaves original CHECK outstanding and permits a fresh call
// breakpoints: ../../services/core/src/core_service_sim.cpp#CoreServiceSim::SetPrimarySlotId | infrastructure/assembly/sim_module_factory.cpp#SimModule::SetManualManagerPrimarySlotId | infrastructure/assembly/sim_module_factory.cpp#SimModule::WaitForManualPrimaryAdmission
// coverage_boundary: Target-specific Host policy, not a historical Both/Oracle expectation
// binary_target: sim_test_replacement_target_host
// SIM_TEST_FLOW_END
TEST(PrimaryReplacement, ManualAdmissionTimeoutThroughCore)
{
    auto host = MakeImsReplacementTestHost();
    host->ExpectManualPrimaryPriority(ImsReplacementTestHost::ManualPrimaryScenario::TIMEOUT);
}

// SIM_TEST_FLOW_BEGIN
// id: PrimaryReplacement.ManualReplacementBeforeAdmissionThroughCore
// business: Manual Primary priority through the real Core entry
// preconditions: Active slot replaced at Core preference write before Manager admission
// level: service_integration
// entry_type: direct_service
// production_entry: CoreServiceSim::SetPrimarySlotId
// production_source: ../../services/core/src/core_service_sim.cpp
// call_chain: CoreServiceSim::SetPrimarySlotId → ISimManager ⇢ SimModule::SetManualManagerPrimarySlotId → SimModule::AdmitPrimaryCall
// test_doubles: System identity, parameter store, EF transport, Account Store and timed Radio replies
// assertions: Slot-only Core contract selects the active account present at Manager admission
// breakpoints: ../../services/core/src/core_service_sim.cpp#CoreServiceSim::SetPrimarySlotId | infrastructure/assembly/sim_module_factory.cpp#SimModule::SetManualManagerPrimarySlotId | account/topology_service.cpp#SimTopologyService::DiscoverAccount
// coverage_boundary: Target-specific Host policy, not a historical Both/Oracle expectation
// binary_target: sim_test_replacement_target_host
// SIM_TEST_FLOW_END
TEST(PrimaryReplacement, ManualReplacementBeforeAdmissionThroughCore)
{
    auto host = MakeImsReplacementTestHost();
    host->ExpectManualPrimaryPriority(ImsReplacementTestHost::ManualPrimaryScenario::REPLACE_BEFORE_ADMISSION);
}

// SIM_TEST_FLOW_BEGIN
// id: PrimaryReplacement.ManualRejectsReplacementThroughCore
// business: Manual Primary priority through the real Core entry
// preconditions: Confirmed dual-card Target graph with an automatic CMI CHECK in flight
// level: service_integration
// entry_type: direct_service
// production_entry: CoreServiceSim::SetPrimarySlotId
// production_source: ../../services/core/src/core_service_sim.cpp
// call_chain: CoreServiceSim::SetPrimarySlotId → ISimManager ⇢ SimModule::SetManualManagerPrimarySlotId → SimModule::AdmitPrimaryCall
// test_doubles: System identity, parameter store, EF transport, Account Store and timed Radio replies
// assertions: Newly discovered active ICCID cannot inherit a waiting request
// breakpoints: ../../services/core/src/core_service_sim.cpp#CoreServiceSim::SetPrimarySlotId | infrastructure/assembly/sim_module_factory.cpp#SimModule::SetManualManagerPrimarySlotId | account/topology_service.cpp#SimTopologyService::DiscoverAccount
// coverage_boundary: Target-specific Host policy, not a historical Both/Oracle expectation
// binary_target: sim_test_replacement_target_host
// SIM_TEST_FLOW_END
TEST(PrimaryReplacement, ManualRejectsReplacementThroughCore)
{
    auto host = MakeImsReplacementTestHost();
    host->ExpectManualPrimaryPriority(ImsReplacementTestHost::ManualPrimaryScenario::REPLACE_BINDING);
}

// SIM_TEST_FLOW_BEGIN
// id: PrimaryReplacement.ManualDedicatedAfterProtocolThroughCore
// business: Manual Primary priority through the real Core entry
// preconditions: Confirmed dual-card Target graph with an automatic CMI CHECK in flight
// level: service_integration
// entry_type: direct_service
// production_entry: CoreServiceSim::SetPrimarySlotId
// production_source: ../../services/core/src/core_service_sim.cpp
// call_chain: CoreServiceSim::SetPrimarySlotId → ISimManager ⇢ SimModule::SetManualManagerPrimarySlotId → SimModule::AdmitPrimaryCall → SimAssignmentService::FinishProtocolPhase → SimModule::RefreshProtocolCards → SimResourceRadioRuntime::SwitchPrimaryRadio
// test_doubles: System identity, parameter store, EF transport, Account Store and timed Radio replies
// assertions: Independent dedicated ticket after six protocol replies commits the manual destination
// breakpoints: ../../services/core/src/core_service_sim.cpp#CoreServiceSim::SetPrimarySlotId | infrastructure/assembly/sim_module_factory.cpp#SimModule::SetManualManagerPrimarySlotId | infrastructure/assembly/sim_module_factory.cpp#SimModule::RefreshProtocolCards | card/runtime/card_observation_runtime.cpp#SimCardObservationRuntime::PrepareStatusRead | device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::SwitchPrimaryRadio
// coverage_boundary: Target-specific Host policy, not a historical Both/Oracle expectation
// binary_target: sim_test_replacement_target_host
// SIM_TEST_FLOW_END
TEST(PrimaryReplacement, ManualDedicatedAfterProtocolThroughCore)
{
    auto host = MakeImsReplacementTestHost();
    host->ExpectManualPrimaryPriority(ImsReplacementTestHost::ManualPrimaryScenario::DEDICATED_SUCCESS);
}

// SIM_TEST_FLOW_BEGIN
// id: PrimaryReplacement.ManualDedicatedFailureAfterProtocolThroughCore
// business: Manual Primary priority through the real Core entry
// preconditions: Confirmed dual-card Target graph with an automatic CMI CHECK in flight
// level: service_integration
// entry_type: direct_service
// production_entry: CoreServiceSim::SetPrimarySlotId
// production_source: ../../services/core/src/core_service_sim.cpp
// call_chain: CoreServiceSim::SetPrimarySlotId → ISimManager ⇢ SimModule::SetManualManagerPrimarySlotId → SimModule::AdmitPrimaryCall → SimAssignmentService::FinishProtocolPhase → SimModule::RefreshProtocolCards → SimResourceRadioRuntime::SwitchPrimaryRadio
// test_doubles: System identity, parameter store, EF transport, Account Store and timed Radio replies
// assertions: Dedicated rejection preserves automatic state after six protocol replies
// breakpoints: ../../services/core/src/core_service_sim.cpp#CoreServiceSim::SetPrimarySlotId | infrastructure/assembly/sim_module_factory.cpp#SimModule::SetManualManagerPrimarySlotId | infrastructure/assembly/sim_module_factory.cpp#SimModule::RefreshProtocolCards | card/runtime/card_observation_runtime.cpp#SimCardObservationRuntime::PrepareStatusRead | device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::SwitchPrimaryRadio
// coverage_boundary: Target-specific Host policy, not a historical Both/Oracle expectation
// binary_target: sim_test_replacement_target_host
// SIM_TEST_FLOW_END
TEST(PrimaryReplacement, ManualDedicatedFailureAfterProtocolThroughCore)
{
    auto host = MakeImsReplacementTestHost();
    host->ExpectManualPrimaryPriority(ImsReplacementTestHost::ManualPrimaryScenario::DEDICATED_FAILURE);
}

// SIM_TEST_FLOW_BEGIN
// id: PrimaryReplacement.ManualWaitsForAutomaticThroughCore
// business: Manual Primary priority through the real Core entry
// preconditions: Confirmed dual-card Target graph with an automatic CMI CHECK in flight
// level: service_integration
// entry_type: direct_service
// production_entry: CoreServiceSim::SetPrimarySlotId
// production_source: ../../services/core/src/core_service_sim.cpp
// call_chain: CoreServiceSim::SetPrimarySlotId → ISimManager ⇢ SimModule::SetManualManagerPrimarySlotId → SimModule::AdmitPrimaryCall → SimAssignmentService::FinishProtocolPhase → SimModule::RefreshProtocolCards
// test_doubles: System identity, parameter store, and externally timed original Radio replies
// assertions: Manual preference is written once and manual Primary/Data commit after the original CHECK/UPDATE/COMPLETE
// breakpoints: ../../services/core/src/core_service_sim.cpp#CoreServiceSim::SetPrimarySlotId | infrastructure/assembly/sim_module_factory.cpp#SimModule::SetManualManagerPrimarySlotId | infrastructure/assembly/sim_module_factory.cpp#SimModule::RefreshProtocolCards | card/runtime/card_observation_runtime.cpp#SimCardObservationRuntime::PrepareStatusRead
// coverage_boundary: Target-specific Host policy, not a historical Both/Oracle expectation
// binary_target: sim_test_replacement_target_host
// SIM_TEST_FLOW_END
TEST(PrimaryReplacement, ManualWaitsForAutomaticThroughCore)
{
    auto host = MakeImsReplacementTestHost();
    host->ExpectManualPrimaryPriority(ImsReplacementTestHost::ManualPrimaryScenario::KEEP_BINDING);
}

// SIM_TEST_FLOW_BEGIN
// id: PrimaryReplacement.ManualDiscardsLostBindingThroughCore
// business: Manual Primary priority through the real Core entry
// preconditions: Confirmed dual-card Target graph with an automatic CMI CHECK in flight
// level: service_integration
// entry_type: direct_service
// production_entry: CoreServiceSim::SetPrimarySlotId
// production_source: ../../services/core/src/core_service_sim.cpp
// call_chain: CoreServiceSim::SetPrimarySlotId → ISimManager ⇢ SimModule::SetManualManagerPrimarySlotId → SimModule::AdmitPrimaryCall
// test_doubles: System identity, parameter store, and externally timed original Radio replies
// assertions: The queued request cannot commit to an invalidated Binding; automatic results stay intact
// breakpoints: ../../services/core/src/core_service_sim.cpp#CoreServiceSim::SetPrimarySlotId | infrastructure/assembly/sim_module_factory.cpp#SimModule::SetManualManagerPrimarySlotId
// coverage_boundary: Target-specific Host policy, not a historical Both/Oracle expectation
// binary_target: sim_test_replacement_target_host
// SIM_TEST_FLOW_END
TEST(PrimaryReplacement, ManualDiscardsLostBindingThroughCore)
{
    auto host = MakeImsReplacementTestHost();
    host->ExpectManualPrimaryPriority(ImsReplacementTestHost::ManualPrimaryScenario::REMOVE_BINDING);
}

// SIM_TEST_FLOW_BEGIN
// id: PrimaryReplacement.ManualWinsAfterAutomaticRollbackThroughCore
// business: Manual Primary priority through the real Core entry
// preconditions: Confirmed dual-card Target graph with an automatic CMI CHECK in flight
// level: service_integration
// entry_type: direct_service
// production_entry: CoreServiceSim::SetPrimarySlotId
// production_source: ../../services/core/src/core_service_sim.cpp
// call_chain: CoreServiceSim::SetPrimarySlotId → ISimManager ⇢ SimModule::SetManualManagerPrimarySlotId → SimModule::AdmitPrimaryCall
// test_doubles: System identity, parameter store, and externally timed original Radio replies
// assertions: The automatic failure rolls back, no automatic retry overtakes the pending manual request, and manual effects commit
// breakpoints: ../../services/core/src/core_service_sim.cpp#CoreServiceSim::SetPrimarySlotId | infrastructure/assembly/sim_module_factory.cpp#SimModule::SetManualManagerPrimarySlotId
// coverage_boundary: Target-specific Host policy, not a historical Both/Oracle expectation
// binary_target: sim_test_replacement_target_host
// SIM_TEST_FLOW_END
TEST(PrimaryReplacement, ManualWinsAfterAutomaticRollbackThroughCore)
{
    auto host = MakeImsReplacementTestHost();
    host->ExpectManualPrimaryPriority(ImsReplacementTestHost::ManualPrimaryScenario::AUTOMATIC_FAILURE);
}

// SIM_TEST_FLOW_BEGIN
// id: PrimaryReplacement.ManualPriorityCancelsOnStopThroughCore
// business: Manual Primary priority through the real Core entry
// preconditions: Terminal automatic Radio evidence is held while Core/CMI admission seals
// level: service_integration
// entry_type: direct_service
// production_entry: CoreServiceSim::SetPrimarySlotId
// production_source: ../../services/core/src/core_service_sim.cpp
// call_chain: CoreServiceSim::SetPrimarySlotId → ISimManager ⇢ SimModule::SetManualManagerPrimarySlotId → SimModule::AdmitPrimaryCall
// test_doubles: System identity, parameter store, and externally timed original Radio replies
// assertions: The manual waiter returns unavailable before the original automatic Radio attempt releases
// breakpoints: ../../services/core/src/core_service_sim.cpp#CoreServiceSim::SetPrimarySlotId | infrastructure/assembly/sim_module_factory.cpp#SimModule::SetManualManagerPrimarySlotId
// coverage_boundary: Target-specific Host policy, not a historical Both/Oracle expectation
// binary_target: sim_test_replacement_target_host
// SIM_TEST_FLOW_END
TEST(PrimaryReplacement, ManualPriorityCancelsOnStopThroughCore)
{
    auto host = MakeImsReplacementTestHost();
    host->ExpectManualPrimaryPriority(ImsReplacementTestHost::ManualPrimaryScenario::STOP_WHILE_WAITING);
}

// SIM_TEST_FLOW_BEGIN
// id: PrimaryReplacement.ManualWinsBeforeAutomaticSendThroughCore
// business: Manual Primary priority through the real Core entry
// preconditions: The first automatic command is blocked at the external Radio permit
// level: service_integration
// entry_type: direct_service
// production_entry: CoreServiceSim::SetPrimarySlotId
// production_source: ../../services/core/src/core_service_sim.cpp
// call_chain: CoreServiceSim::SetPrimarySlotId → ISimManager ⇢ SimModule::SetManualManagerPrimarySlotId → SimModule::AdmitPrimaryCall
// test_doubles: System identity, parameter store, and externally timed original Radio replies
// assertions: The unstarted automatic request sends nothing and the manual projection commits
// breakpoints: ../../services/core/src/core_service_sim.cpp#CoreServiceSim::SetPrimarySlotId | infrastructure/assembly/sim_module_factory.cpp#SimModule::SetManualManagerPrimarySlotId
// coverage_boundary: Target-specific Host policy, not a historical Both/Oracle expectation
// binary_target: sim_test_replacement_target_host
// SIM_TEST_FLOW_END
TEST(PrimaryReplacement, ManualWinsBeforeAutomaticSendThroughCore)
{
    auto host = MakeImsReplacementTestHost();
    host->ExpectManualPrimaryPriority(ImsReplacementTestHost::ManualPrimaryScenario::BEFORE_SEND);
}

#endif
}
