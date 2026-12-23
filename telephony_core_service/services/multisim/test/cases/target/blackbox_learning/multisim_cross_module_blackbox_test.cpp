/*
 * Copyright (c) 2026 multisim contributors.
 * Licensed under the Apache License, Version 2.0.
 */

/** @file Drives the Target SIM object graph through public entries and host evidence ports. */
#include <gtest/gtest.h>

#include <chrono>
#include <condition_variable>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "two_card_discovery_test_ports.h"
#include "infrastructure/assembly/sim_module.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
using namespace std::chrono_literals;

/**
 * @brief Owns the platform ports borrowed by the production Assignment adapter.
 * The module's aliasing shared pointer keeps this entire object alive.
 */
struct BlackBoxAssignmentTestPorts {
    FakeBlackBoxParameterPort simParameters_;
    FakeBlackBoxRoleProviderPort simProvider_;
    SimAssignmentStoreAdapter simAdapter_ {simParameters_, &simProvider_};
};

/**
 * @brief Owns one isolated Target module and its platform replacements.
 * EF and discovery run on the test thread. The original Primary call owns a
 * worker until its future is joined. The Wait mutex publishes preceding writes
 * before the test reads any Radio/host trace, and later reads follow the join.
 */
class MultiSimBlackBoxE2ETestFixture : public testing::Test {
protected:
    /** @brief Assembles the two-slot graph with an empty startup snapshot. */
    void SetUp() override;
    /** @brief Seals admission after an assertion aborts the scenario before its explicit drain. */
    void TearDown() override;
    /** @brief Checks initial and observed application identity through public entries. */
    void ObserveApplications();
    /** @brief Drives two EF handoffs for one observed application.
     * @param[in] card Synthetic input for its slot.
     * @param[in] session Application session returned by the module.
     */
    void ReadIccid(const BlackBoxCardTestRecord &card, const SimSessionRef &session);
    /** @brief Checks one published Account, Binding and Discovery Roles against persisted evidence.
     * @param[in] card Synthetic input and expected subscription.
     * @param[in] index Store transcript index for this card.
     */
    void CheckDiscovery(const BlackBoxCardTestRecord &card, size_t index);
    /** @brief Sends the dedicated Primary request and delivers its original device evidence. */
    void SwitchPrimary();
    /** @brief Verifies interim and final role side effects, including notification order. */
    void CheckRoleEffects();
    /** @brief Seals and verifies module/port quiescence and graph release. */
    void Drain();

    const std::shared_ptr<FakeBlackBoxEfIoPort> simEf_ = std::make_shared<FakeBlackBoxEfIoPort>();
    const std::shared_ptr<FakeBlackBoxAccountStore> simStore_ = std::make_shared<FakeBlackBoxAccountStore>();
    const std::shared_ptr<BlackBoxAssignmentTestPorts> simAssignment_ = std::make_shared<BlackBoxAssignmentTestPorts>();
    const std::shared_ptr<FakeBlackBoxRadioPlatformPort> simRadio_ = std::make_shared<FakeBlackBoxRadioPlatformPort>();
    const std::shared_ptr<FakeBlackBoxLegacyHostPort> simHost_ = std::make_shared<FakeBlackBoxLegacyHostPort>();
    const std::shared_ptr<RecordingBlackBoxCompletionPort> simCompletion_ =
        std::make_shared<RecordingBlackBoxCompletionPort>();
    const std::shared_ptr<FakeBlackBoxWaitPort> simWait_ = std::make_shared<FakeBlackBoxWaitPort>();
    const std::shared_ptr<RecordingBlackBoxOutputPort> simOutput_ = std::make_shared<RecordingBlackBoxOutputPort>();
    const std::shared_ptr<FakeBlackBoxScheduler> simScheduler_ = std::make_shared<FakeBlackBoxScheduler>();
    SimCoreModuleHandle simModule_;
    std::optional<SimSessionRef> simSessionA_;
    std::optional<SimSessionRef> simSessionB_;
};

void MultiSimBlackBoxE2ETestFixture::SetUp()
{
    auto catalog = std::make_shared<SimSlotCatalog>(MakeTwoCardTestSlots(),
        SimLegacyCapacityMeasures {2, 2, 2, 2, 2});
    SimCoreModulePorts ports;
    ports.simPrimaryResources_ = {{"primary-shared"}};
    ports.simAccountStore_ = simStore_;
    ports.simAssignmentStore_ = std::shared_ptr<SimAssignmentStore>(simAssignment_, &simAssignment_->simAdapter_);
    ports.simOutput_ = simOutput_;
    ports.simCompletion_ = simCompletion_;
    ports.simRadio_ = simRadio_;
    ports.simScheduler_ = simScheduler_;
    ports.simOwnerDispatch_ = simScheduler_;
    ports.simInitialEvidence_ = MakeTwoCardTestInitialEvidence;
    ports.simPrimaryHost_ = simHost_;
    ports.simPrimaryWait_ = simWait_;
    ports.simEfIo_ = simEf_;
    auto created = CreateCoreSimModule(std::move(ports), std::move(catalog), {});
    const auto *failure = std::get_if<SimModuleInitFailure>(&created);
    ASSERT_EQ(failure, nullptr);
    simModule_ = std::get<SimCoreModuleHandle>(std::move(created));
    ASSERT_NE(simModule_, nullptr);
    EXPECT_EQ(simModule_->Catalog().Slots().size(), 2u);
    EXPECT_TRUE(simStore_->simRows_.empty());
    for (const auto &card : {CARD_A, CARD_B}) {
        EXPECT_FALSE(simModule_->ReadAccount(card.simSubscription_));
        EXPECT_FALSE(simModule_->FindBinding(card.simSlot_));
    }
}

void MultiSimBlackBoxE2ETestFixture::TearDown()
{
    if (simModule_) {
        // A failed phase may leave original effects unresolved. Stop without fabricating recovery evidence.
        static_cast<void>(simModule_->StopAcceptingAndDrain());
    }
}

void MultiSimBlackBoxE2ETestFixture::ObserveApplications()
{
    simSessionA_ = simModule_->ObserveCardApplication({CARD_A.simSlot_, "USIM"}, 1);
    simSessionB_ = simModule_->ObserveCardApplication({CARD_B.simSlot_, "USIM"}, 1);
    ASSERT_TRUE(simSessionA_ && simSessionB_);
    EXPECT_EQ(*simSessionA_, (SimSessionRef {simModule_->Epoch(), {CARD_A.simSlot_, "USIM"}, 1}));
    EXPECT_EQ(*simSessionB_, (SimSessionRef {simModule_->Epoch(), {CARD_B.simSlot_, "USIM"}, 1}));
    EXPECT_TRUE(simStore_->simMatches_.empty());
    EXPECT_FALSE(simModule_->FindBinding(CARD_A.simSlot_));
    EXPECT_FALSE(simModule_->FindBinding(CARD_B.simSlot_));
}

void MultiSimBlackBoxE2ETestFixture::ReadIccid(const BlackBoxCardTestRecord &card, const SimSessionRef &session)
{
    size_t count = simEf_->simCommands_.size();
    const auto request = simModule_->LoadIccid(session);
    ASSERT_TRUE(request);
    std::optional<SimCardCommandTicket> metadataTicket;
    for (const auto code : {SimEfIoCommand::Code::GetResponse, SimEfIoCommand::Code::ReadBinary}) {
        ASSERT_EQ(simEf_->simCommands_.size(), ++count);
        ASSERT_EQ(simEf_->simPending_, 1u);
        // Copy the captured command before evidence can synchronously append the next command.
        const auto [ticket, route, command] = simEf_->simCommands_.back();
        EXPECT_EQ(ticket.simSession_, session);
        EXPECT_EQ(ticket.simStep_.simRequest_, *request);
        EXPECT_EQ(route.simPath_, "3F00");
        EXPECT_EQ(command.simPath_, route.simPath_);
        EXPECT_EQ(command.simFileId_, 0x2fe2);
        EXPECT_EQ(command.simCode_, code);
        const bool isMetadata = code == SimEfIoCommand::Code::GetResponse;
        EXPECT_EQ(command.simRequestedBytes_, isMetadata ? 15 : 10);
        EXPECT_FALSE(simModule_->ReadIccidRecords(session));
        EXPECT_FALSE(simModule_->FindBinding(card.simSlot_));
        if (metadataTicket) {
            EXPECT_NE(ticket.simFence_, metadataTicket->simFence_);
        } else {
            metadataTicket = ticket;
        }
        // This is the device-end event for the original ticket. The reply may submit READ BINARY inline.
        --simEf_->simPending_;
        const SimCardCommandEvidence reply {ticket, SimEffectKnowledge::ConfirmedApplied, true, true, true, false,
            isMetadata ? ICCID_METADATA : card.simBytes_};
        ASSERT_TRUE(simModule_->AcceptIccidIoEvidence(reply));
    }
    const auto records = simModule_->ReadIccidRecords(session);
    ASSERT_TRUE(records);
    EXPECT_EQ(records->simFull_, card.simFull_);
    EXPECT_EQ(records->simDecimal_, card.simDecimal_);
}

void MultiSimBlackBoxE2ETestFixture::CheckDiscovery(const BlackBoxCardTestRecord &card, size_t index)
{
    ASSERT_LT(index, simStore_->simMatches_.size());
    ASSERT_LT(index, simStore_->simWrites_.size());
    EXPECT_EQ(simStore_->simMatches_[index], card.simFull_);
    const auto &plan = simStore_->simWrites_[index];
    EXPECT_FALSE(plan.simExistingSubscription_);
    EXPECT_EQ(plan.simAccountFields_.simIccid_, card.simFull_);
    EXPECT_EQ(plan.simAccountFields_.simLegacyPosition_, card.simSlot_);
    EXPECT_TRUE(plan.simAccountFields_.simActive_);
    const auto row = simStore_->simRows_.find(card.simFull_);
    ASSERT_NE(row, simStore_->simRows_.end());
    const auto binding = simModule_->FindBinding(card.simSlot_);
    const auto account = simModule_->ReadAccount(card.simSubscription_);
    ASSERT_TRUE(binding && account);
    EXPECT_EQ(account->simSubscription_, card.simSubscription_);
    EXPECT_EQ(binding->simSubscription_, account->simSubscription_);
    EXPECT_EQ(binding->simSubscription_, row->second.simSubscription_);
    EXPECT_EQ(binding->simSlot_, row->second.simLegacyPosition_);
    EXPECT_EQ(account->simActiveProjection_, row->second.simActive_);
    const auto roles = simModule_->ReadConfirmedDiscoveryRoles(card.simSubscription_);
    ASSERT_TRUE(roles);
    EXPECT_EQ(roles->simCall_, plan.simCall_);
    EXPECT_FALSE(roles->simHistoricalOnly_);
    EXPECT_FALSE(simModule_->ReadDiscoveryReceipt(plan.simCall_));
}

void MultiSimBlackBoxE2ETestFixture::SwitchPrimary()
{
    EXPECT_EQ(simModule_->ReadPrimaryResourceState(), SimResourceState::Available);
    // The future joins on scope exit, even on a fatal assertion. The bounded fake wait permits failure cleanup.
    auto caller = std::async(std::launch::async, [module = simModule_] {
        return module->SetPrimarySlotId(CARD_B.simSlot_.simLegacySlotId_, CALLER);
    });
    const auto waiter = simWait_->AwaitEntry();
    ASSERT_TRUE(waiter);
    ASSERT_EQ(simRadio_->simRequests_.size(), 1u);
    EXPECT_EQ(caller.wait_for(0s), std::future_status::timeout);
    EXPECT_EQ(simRadio_->simPending_, 1u);
    EXPECT_EQ(simModule_->ReadPrimaryResourceState(), SimResourceState::InFlight);
    EXPECT_FALSE(simModule_->ReadAssignment().simLastPrimary_);
    EXPECT_TRUE(simOutput_->simEvents_.empty());
    const auto [request, token] = simRadio_->simRequests_.front();
    EXPECT_EQ(request.simMode_, SimPrimarySwitchMode::WithoutModemRestart);
    EXPECT_EQ(request.simStep_.simRequest_.simEpoch_, simModule_->Epoch());
    EXPECT_EQ(request.simTarget_, CARD_B.simSlot_);
    const auto binding = simModule_->FindBinding(CARD_B.simSlot_);
    ASSERT_TRUE(request.simExpectedBinding_ && binding);
    EXPECT_EQ(request.simExpectedBinding_->simSlot_, binding->simSlot_);
    EXPECT_EQ(request.simExpectedBinding_->simSubscription_, binding->simSubscription_);
    EXPECT_EQ(request.simExpectedBinding_->simBindingRevision_, binding->simBindingRevision_);
    EXPECT_EQ(request.simPhase_, 0u);
    EXPECT_NE(request.simProtocolSession_, 0u);
    EXPECT_EQ(request.simMemberCount_, 1u);
    ASSERT_TRUE(request.simMember_);
    EXPECT_EQ(request.simMember_->simNativeMember_, 200u);
    EXPECT_EQ(request.simMember_->simRoute_, CARD_B.simSlot_);
    EXPECT_EQ(request.simMember_->simRouteRevision_, 7u);
    EXPECT_NE(token, 0u);

    // Preserve the complete step (and epoch), binding, protocol session and serial from the handoff.
    const SimRadioDeviceResult reply {token,
        {request.simStep_, request.simMember_->simRoute_, request.simExpectedBinding_, request.simProtocolSession_,
            request.simPhase_, false, SimEffectKnowledge::ConfirmedApplied, TELEPHONY_ERR_SUCCESS},
        true, true, false, static_cast<int32_t>(token)};
    ASSERT_TRUE(simModule_->AcceptRadioDeviceResult(reply));
    --simRadio_->simPending_;
    EXPECT_EQ(caller.get(), TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(simModule_->ReadAssignment().simLastPrimary_, CARD_B.simSlot_);
    EXPECT_EQ(simModule_->ReadAssignment().simDefaultData_, CARD_B.simSubscription_);
    EXPECT_EQ(simModule_->ReadPrimaryResourceState(), SimResourceState::Available);
    EXPECT_FALSE(simModule_->AcceptRadioDeviceResult(reply));
    EXPECT_EQ(simWait_->simWaits_, 1u);
    ASSERT_EQ(simWait_->simWakes_.size(), 1u);
    EXPECT_EQ(simWait_->simWakes_.front().simValue_, waiter->simValue_);
    EXPECT_EQ(simWait_->simWakes_.front().simOrigin_, waiter->simOrigin_);
    EXPECT_EQ(simHost_->simAccountChanges_, 1u);
    ASSERT_EQ(simRadio_->simSenseEnds_.size(), 1u);
    EXPECT_EQ(simRadio_->simSenseEnds_.front().first, request.simStep_);
    EXPECT_EQ(simRadio_->simSenseEnds_.front().second.simKey_, request.simDomain_.simKey_);
}

void MultiSimBlackBoxE2ETestFixture::CheckRoleEffects()
{
    using ParameterWrite = std::pair<std::string, std::string>;
    const auto &parameters = simAssignment_->simParameters_;
    // Dedicated mode needs no rollback snapshot. The ordered writes include Primary's coupled Data write.
    EXPECT_TRUE(parameters.simReads_.empty());
    EXPECT_EQ(parameters.simWrites_, (std::vector<ParameterWrite> {
        {PREFERENCE_KEY, "true"}, {PRIMARY_KEY, "1"},
        {MAIN_ICCID_KEY, "74521530E5A833F07288AC53CF08299C3D4EEBF5AE991E3D0EEB47FE48726F0F"},
        {DATA_KEY, "1"}, {DATA_KEY, "0"}}));

    const auto &updates = simAssignment_->simProvider_.simUpdates_;
    ASSERT_EQ(updates.size(), 2u);
    EXPECT_EQ(updates[0].simOperation_.simRole_, SimDefaultRole::Voice);
    EXPECT_EQ(updates[0].simOperation_.simSubscription_, CARD_B.simSubscription_);
    EXPECT_EQ(updates[0].simValues_, (SimRoleProviderValues {{{"sim_id", 41}, {"card_type", 1}}}));
    EXPECT_EQ(updates[1].simOperation_.simRole_, SimDefaultRole::Sms);
    EXPECT_EQ(updates[1].simOperation_.simSubscription_, CARD_A.simSubscription_);
    EXPECT_EQ(updates[1].simValues_, (SimRoleProviderValues {{{"sim_id", 40}, {"card_type", 2}}}));
    for (const auto &update : updates) {
        EXPECT_EQ(update.simUri_, "datashare:///com.ohos.simability/sim/sim_info/set_card");
        EXPECT_EQ(update.simResult_.simResult_, TELEPHONY_ERR_SUCCESS);
        EXPECT_TRUE(update.simResult_.Settled());
        EXPECT_EQ(update.simResult_.simEffect_, SimRoleProviderEffect::Applied);
    }

    const auto view = simModule_->ReadAssignment();
    EXPECT_EQ(view.simLastPrimary_, CARD_B.simSlot_);
    EXPECT_EQ(view.simLastData_, CARD_A.simSlot_);
    EXPECT_EQ(view.simDefaultData_, CARD_A.simSubscription_);
    EXPECT_EQ(view.simDefaultVoice_, CARD_B.simSubscription_);
    EXPECT_EQ(view.simDefaultSms_, CARD_A.simSubscription_);

    const std::vector<RecordingBlackBoxOutputPort::Event> expected {
        {"primary", view.simLastPrimary_, CARD_B.simSubscription_}, {"data", CARD_B.simSlot_, CARD_B.simSubscription_},
        {"data", view.simLastData_, view.simDefaultData_}, {"voice", std::nullopt, view.simDefaultVoice_},
        {"sms", std::nullopt, view.simDefaultSms_}};
    const auto &events = simOutput_->simEvents_;
    ASSERT_EQ(events.size(), expected.size());
    for (size_t index = 0; index < expected.size(); ++index) {
        EXPECT_EQ(events[index].simKind_, expected[index].simKind_);
        EXPECT_EQ(events[index].simSlot_, expected[index].simSlot_);
        EXPECT_EQ(events[index].simSubscription_, expected[index].simSubscription_);
    }
    EXPECT_EQ(simOutput_->simDataReports_, std::vector<SimSlotId> {CARD_A.simSlot_});
    EXPECT_EQ(simOutput_->simPhases_, (std::vector<std::pair<SimPrimaryPhaseNotification, bool>> {
        {SimPrimaryPhaseNotification::STARTED, true}, {SimPrimaryPhaseNotification::FINISHED, true}}));
}

void MultiSimBlackBoxE2ETestFixture::Drain()
{
    EXPECT_FALSE(simModule_->ReadPrimaryProjectionReceipt());
    EXPECT_FALSE(simModule_->ReadDataParameterReceipt());
    EXPECT_FALSE(simModule_->ReadRoleProviderReceipt(SimDefaultRole::Voice));
    EXPECT_FALSE(simModule_->ReadRoleProviderReceipt(SimDefaultRole::Sms));
    // The normal Radio result has delivered once. Stop posts its own synchronous Owner seal task.
    EXPECT_EQ(simScheduler_->simPosts_, 1u);
    ASSERT_EQ(simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
    const auto close = simModule_->ReadCloseReceipt();
    EXPECT_TRUE(close.simSealed_);
    EXPECT_TRUE(close.simDrained_);
    EXPECT_TRUE(close.simModuleFrames_.empty());
    EXPECT_FALSE(close.simPrimaryFrame_);
    EXPECT_TRUE(close.simCard_.empty());
    EXPECT_TRUE(close.simDiscoveries_.empty());
    EXPECT_TRUE(close.simRadio_.simDevice_.empty());
    EXPECT_TRUE(close.simRadio_.simEndedRounds_.empty());
    EXPECT_TRUE(close.simRadio_.simOwner_.empty());
    EXPECT_EQ(close.simRadio_.simOwnerFrames_, 0u);
    EXPECT_TRUE(close.simAssignment_.simPrimary_.empty());
    EXPECT_FALSE(close.simAssignment_.simParameterWrites_);
    EXPECT_TRUE(close.simAssignment_.simProviderWrites_.empty());
    EXPECT_TRUE(close.simAssignment_.simDiscoveryRoles_.empty());
    EXPECT_EQ(simEf_->simPending_, 0u);
    EXPECT_EQ(simRadio_->simPending_, 0u);
    EXPECT_EQ(simRadio_->simRequests_.size(), 1u);
    EXPECT_EQ(simScheduler_->simPosts_, 2u);
    EXPECT_EQ(simScheduler_->simPosts_, simScheduler_->simFinished_);
    EXPECT_EQ(simScheduler_->RadioOwnerCallbacksDrained(), true);
    const auto audit = simScheduler_->Audit();
    EXPECT_EQ(audit.simRejected_, 0u);
    EXPECT_EQ(audit.simPending_, 0u);
    EXPECT_EQ(audit.simRunning_, 0u);
    const std::weak_ptr<SimModule> graph = simModule_;
    simModule_.reset();
    EXPECT_TRUE(graph.expired());
}

// SIM_TEST_FLOW_BEGIN
// id: MultiSimBlackBoxE2ETestFixture.TwoCardDiscoveryAndRoleAssignment
// business: 双 USIM 原始 EF 发现账户后切主卡，并分别配置 Data、Voice 和 SMS
// preconditions: 两槽应用尚未发现；空账户库；可用共享资源；支持 dedicated Primary 的 Host Radio
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveCardApplication
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveCardApplication → SimCardObservationRuntime::ObserveCardApplication → SimSessionRegistry::PublishApplicationSession ⇢ SimModule::LoadIccid → SimEfRecordsRuntime::Load → SimCardCommandTransport::Submit ⇢ SimModule::AcceptIccidIoEvidence → SimCardCommandTransport::AcceptEvidence → SimEfRecordsRuntime::AcceptRead → SimCardObservationRuntime::PublishRecordIdentity → SimTopologyService::DiscoverAccount → SimAccountStore::MatchDiscoveryAccount → SimAccountStore::WriteDiscoveredAccount → SimTopologyService::ContinueDiscovery → SimAccountRegistry::PublishDiscovery → SimBindingIndex::PublishBinding → SimTopologyService::FinalizeDiscovery ⇢ SimModule::SetPrimarySlotId → SimLegacyFacade::SetPrimarySlotId → SimAssignmentService::StartPrimarySwitch → SimResourceRadioRuntime::SwitchPrimaryRadio ⇢ SimModule::AcceptRadioDeviceResult → SimResourceRadioRuntime::AcceptDeviceResult → SimModule::AcceptRadioStep → SimAssignmentService::AcceptRadioStep → SimAssignmentService::RunTrackedPrimaryParameters → SimLegacyCompletion::CompleteLegacyInt ⇢ SimModule::SetDefaultCellularDataSlotId → SimLegacyFacade::SetDefaultCellularDataSlotId → SimAssignmentService::SetDefaultRole ⇢ SimModule::SetDefaultVoiceSlotId / SimModule::SetDefaultSmsSlotId → SimLegacyFacade::SetDefaultCallMessageRole → SimAssignmentStoreAdapter::WriteDefaultRole ⇢ SimModule::StopAcceptingAndDrain
// test_doubles: FakeBlackBoxEfIoPort → SimEfIoPort；FakeBlackBoxAccountStore → SimAccountStore；FakeBlackBoxParameterPort → SimAssignmentParameterPort；FakeBlackBoxRoleProviderPort → SimAssignmentRoleProviderPort；FakeBlackBoxRadioPlatformPort → SimRadioPlatformPort；FakeBlackBoxLegacyHostPort → SimLegacyPrimaryHostPort；RecordingBlackBoxCompletionPort → SimLegacyIntCompletionPort；FakeBlackBoxWaitPort → SimLegacyPrimaryWaitPort；RecordingBlackBoxOutputPort → SimAssignmentOutputPort；FakeBlackBoxScheduler → SimRetrySchedulerPort / SimRadioOwnerDispatchPort
// assertions: 两份原始 EF 解码与两个 Account/Binding/Discovery Roles；设备原请求关联、重复回执拒绝、单次唤醒、资源恢复；Primary=1、Data=0、Voice=41、SMS=40；参数与 Provider 顺序、通知与 Drain
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveCardApplication | card/records/ef_records_runtime.cpp#SimEfRecordsRuntime::AcceptRead | account/topology_service.cpp#SimTopologyService::DiscoverAccount | role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch | device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::AcceptDeviceResult | infrastructure/compatibility/events/legacy_completion.cpp#SimLegacyCompletion::CompleteLegacyInt | infrastructure/assembly/sim_module_factory.cpp#SimModule::SetDefaultCellularDataSlotId | role_assignment/assignment_store_adapter.cpp#SimAssignmentStoreAdapter::WriteDefaultRole | infrastructure/assembly/sim_module_factory.cpp#SimModule::StopAcceptingAndDrain
// coverage_boundary: Target Host 完整对象图；真实 ICCID 传输、RIL/HDI、SA/IPC、参数服务、DataShare 和广播交付在边界之外
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST_F(MultiSimBlackBoxE2ETestFixture, TwoCardDiscoveryAndRoleAssignment)
{
    // Session creation alone must leave the Account store untouched.
    ASSERT_NO_FATAL_FAILURE(ObserveApplications());
    ASSERT_NO_FATAL_FAILURE(ReadIccid(CARD_A, *simSessionA_));
    ASSERT_NO_FATAL_FAILURE(ReadIccid(CARD_B, *simSessionB_));

    // The second EF reply of each card has already traversed synchronous Discovery and Binding publication.
    ASSERT_EQ(simStore_->simMatches_.size(), 2u);
    ASSERT_EQ(simStore_->simWrites_.size(), 2u);
    ASSERT_EQ(simStore_->simRows_.size(), 2u);
    EXPECT_EQ(simEf_->simCommands_.size(), 4u);
    ASSERT_NO_FATAL_FAILURE(CheckDiscovery(CARD_A, 0));
    ASSERT_NO_FATAL_FAILURE(CheckDiscovery(CARD_B, 1));
    EXPECT_EQ(simModule_->PendingDiscoveryRoles(), 0u);

    ASSERT_NO_FATAL_FAILURE(SwitchPrimary());
    // Primary moves Data to slot 1 first. Explicit Data selection then moves Data back to slot 0.
    ASSERT_EQ(simModule_->SetDefaultCellularDataSlotId(0, CALLER), TELEPHONY_ERR_SUCCESS);
    ASSERT_EQ(simModule_->SetDefaultVoiceSlotId(1, CALLER), TELEPHONY_ERR_SUCCESS);
    ASSERT_EQ(simModule_->SetDefaultSmsSlotId(0, CALLER), TELEPHONY_ERR_SUCCESS);
    ASSERT_NO_FATAL_FAILURE(CheckRoleEffects());

    EXPECT_EQ(simHost_->simChecks_, (std::vector<std::pair<std::string, uint64_t>> {
        {"system", 7}, {"permission", 7}, {"slot", 1}, {"system", 7}, {"permission", 7},
        {"system", 7}, {"permission", 7}, {"slot", 1}, {"system", 7}, {"permission", 7}}));
    EXPECT_EQ(simHost_->simAccountChanges_, 4u);
    EXPECT_TRUE(simCompletion_->simResults_.empty());
    EXPECT_EQ(simModule_->PendingDiscoveryRoles(), 0u);
    EXPECT_NO_FATAL_FAILURE(Drain());
}
} // namespace
} // namespace OHOS::Telephony::MultiSim::Test
