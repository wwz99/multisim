#include "../../../framework/internal/common/primary_observation.h"
#include "../../../framework/sim_test.h"
#include <gtest/gtest.h>
#include "telephony_errors.h"
#include "../../shared/account_metadata_scenario.h"
#include "../../shared/default_call_message_scenario.h"
#include "../../shared/ims_preference_scenario.h"
#include "../../shared/cellular_selection_scenario.h"
#include "../../shared/show_number_scenario.h"
#include "../../shared/account_reload_scenario.h"
#include "../../shared/primary_b_c1_iccid_scenario.h"
#include "../../shared/unlock_pin_scenario.h"
#include "../../shared/unlock_puk_scenario.h"
#include "../card/records/ef_module_fixture.h"
#include "../account/discovery/topology_test_ports.h"
#include "core_service_errors.h"

#include <algorithm>
#include <atomic>
#include <tuple>
#include <condition_variable>
#include <deque>
#include <future>
#include <map>
#include <optional>
#include <string>
#include <vector>
#include "account/account_store_adapter.h"
#include "account/topology_service.h"
#include "card/runtime/card_observation_runtime.h"
#include "infrastructure/assembly/sim_module.h"
#include "role_assignment/assignment_service.h"
#include "role_assignment/assignment_store_adapter.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
/**
 * @brief Radio platform fake for formal module integration tests.
 *
 * It validates controlled routes and records accepted handoffs; it cannot prove
 * real RIL delivery, modem completion, or hardware resource release.
 */
class FakeRadioPlatformPort final : public SimRadioPlatformPort {
public:
    bool simRequiresDevice_ {false};
    SimSlotId simPrimaryEndpoint_ {1};
    unsigned simCommands_ {0};
    SimRadioSubmitDisposition simDisposition_ {SimRadioSubmitDisposition::HandoffAccepted};
    std::optional<SimPrimaryProtocolRouting> simRouting_;
    std::optional<std::pair<SimRadioSwitchRequest, uint64_t>> simSent_;
    std::vector<std::pair<SimRadioSwitchRequest, uint64_t>> simHistory_;
    std::function<void(const SimRadioSwitchRequest &)> simBeforeSendPermit_;
    std::function<void()> simBeforeSubmitReturn_;
    SimPrimaryRadioObservation ReadPrimaryRadioObservation(SimSlotId slot) const override
    { return {slot, slot == simPrimaryEndpoint_ ? 0 : 1, simRequiresDevice_, false, 7, true, simRouting_}; }
    SimRadioSubmitResult SubmitPrimaryRadio(const SimRadioSwitchRequest &request, uint64_t token,
        const SimRadioSendPermit &permit) override
    {
        if (simBeforeSendPermit_) { simBeforeSendPermit_(request); }
        if (!simRouting_ || !request.simMember_ || std::none_of(simRouting_->simMembers_.begin(), simRouting_->simMembers_.end(),
            [&](const auto &member) { return member.MatchesRoute(*request.simMember_); }) || !permit()) {
            return {SimRadioSubmitDisposition::ConfirmedNotSent, std::nullopt};
        }
        ++simCommands_;
        simSent_.emplace(request, token);
        simHistory_.emplace_back(request, token);
        if (simBeforeSubmitReturn_) { simBeforeSubmitReturn_(); }
        return {simDisposition_, static_cast<int32_t>(token)};
    }
    void EndLegacySenseSwitch(const SimStepRef &, const SimRadioDomainId &) override { ++simCommands_; }
};

/**
 * @brief Inline/deferred scheduler fake with explicit retry and owner-seal faults.
 *
 * Scheduled retry delivery is advanced synchronously by the test. Deferred owner
 * tasks remain test-owned until RunOwnerTasks executes them, so the fixture must
 * drain them before discarding captured module references.
 */
class FakeModuleOwnerScheduler final : public SimRetrySchedulerPort, public SimRadioOwnerDispatchPort {
public:
    bool simDefer_ {false};
    bool simRejectOwnerPost_ {false};
    bool simRejectRetryRegistration_ {false};
    bool simFailNextOwnerCancel_ {false};
    bool simFailNextOwnerPost_ {false};
    bool simFailNextOwnerPostAfterEnqueue_ {false};
    bool simFailNextSeal_ {false};
    mutable bool simFailNextOwnerAudit_ {false};
    std::function<void()> simAfterAudit_;
    unsigned simSeals_ {0};
    unsigned simCancels_ {0};
    std::optional<uint64_t> ScheduleRetry(const SimScheduledRetryEvent &event, uint64_t delay,
        const std::weak_ptr<SimScheduledRetrySink> &sink) override
    {
        std::lock_guard<std::mutex> guard(simRuntimeMutex_);
        if (!simAudit_.simAccepting_ || (simRejectRetryRegistration_ && event.simPurpose_ == SimScheduledRetryEvent::Purpose::Retry)) {
            return std::nullopt;
        }
        const auto id = simNextTask_++;
        simScheduled_.push_back({id, simClock_ + delay, event, sink});
        ++simAudit_.simScheduled_;
        return id;
    }
    bool CancelRetry(uint64_t id) override
    {
        std::lock_guard<std::mutex> guard(simRuntimeMutex_);
        const auto found = std::find_if(simScheduled_.begin(), simScheduled_.end(), [id](const auto &task) {
            return task.simId_ == id;
        });
        if (found == simScheduled_.end()) { return false; }
        simScheduled_.erase(found);
        ++simAudit_.simCancelled_;
        return true;
    }
    bool CancelAllForOwner(SimRuntimeEpoch epoch, SimRequestOwner owner) override
    {
        std::lock_guard<std::mutex> guard(simRuntimeMutex_);
        if (std::exchange(simFailNextOwnerCancel_, false)) {
            return false;
        }
        ++simCancels_;
        const auto old = simScheduled_.size();
        simScheduled_.erase(std::remove_if(simScheduled_.begin(), simScheduled_.end(), [&](const auto &task) {
            return task.simEvent_.simRequest_.simEpoch_ == epoch &&
                task.simEvent_.simRequest_.simOwner_ == owner;
        }), simScheduled_.end());
        simAudit_.simCancelled_ += old - simScheduled_.size();
        return true;
    }
    bool StopAcceptingAndCancel() override
    {
        std::lock_guard<std::mutex> guard(simRuntimeMutex_);
        if (std::exchange(simFailNextSeal_, false)) { return false; }
        ++simSeals_;
        simAudit_.simAccepting_ = false;
        simAudit_.simCancelled_ += simScheduled_.size();
        simScheduled_.clear();
        return true;
    }
    SimRetrySchedulerAudit Audit() const override
    {
        SimRetrySchedulerAudit audit;
        {
            std::lock_guard<std::mutex> guard(simRuntimeMutex_);
            audit = simAudit_;
            audit.simPending_ = simScheduled_.size();
        }
        if (simAfterAudit_) { simAfterAudit_(); }
        return audit;
    }
    void Advance(uint64_t milliseconds)
    {
        std::unique_lock<std::mutex> guard(simRuntimeMutex_);
        simClock_ += milliseconds;
        for (;;) {
            const auto due = std::find_if(simScheduled_.begin(), simScheduled_.end(), [&](const auto &task) {
                return task.simDue_ <= simClock_;
            });
            if (due == simScheduled_.end()) { return; }
            const auto task = *due;
            simScheduled_.erase(due);
            ++simAudit_.simRunning_;
            guard.unlock();
            const auto sink = task.simSink_.lock();
            const bool delivered = sink && sink->AcceptScheduledProtocolRetry(task.simEvent_);
            guard.lock();
            --simAudit_.simRunning_;
            if (delivered) { ++simAudit_.simDelivered_; } else { ++simAudit_.simRejected_; }
        }
    }
    SimRadioOwnerTaskPost PostRadioOwnerTask(std::function<void()> task) override
    {
        if (std::exchange(simFailNextOwnerPost_, false)) {
            return {SimRadioOwnerTaskDisposition::ConfirmedNotQueued};
        }
        if (simRejectOwnerPost_) { return {SimRadioOwnerTaskDisposition::ConfirmedNotQueued}; }
        if (simDefer_) { simOwnerTasks_.push_back(std::move(task)); } else { task(); }
        if (std::exchange(simFailNextOwnerPostAfterEnqueue_, false)) {
            return {SimRadioOwnerTaskDisposition::QueueStateUnknown};
        }
        return {SimRadioOwnerTaskDisposition::Queued};
    }
    std::optional<bool> RadioOwnerCallbacksDrained() const override
    {
        if (std::exchange(simFailNextOwnerAudit_, false)) { return std::nullopt; }
        return simOwnerTasks_.empty() && simOwnerRunning_ == 0;
    }
    size_t PendingOwnerTasks() const { return simOwnerTasks_.size(); }
    void RunOwnerTasks()
    {
        while (!simOwnerTasks_.empty()) {
            auto task = std::move(simOwnerTasks_.front());
            simOwnerTasks_.pop_front();
            ++simOwnerRunning_;
            task();
            --simOwnerRunning_;
        }
    }
private:
    struct Task {
        uint64_t simId_;
        uint64_t simDue_;
        SimScheduledRetryEvent simEvent_;
        std::weak_ptr<SimScheduledRetrySink> simSink_;
    };
    mutable std::mutex simRuntimeMutex_;
    std::vector<Task> simScheduled_;
    SimRetrySchedulerAudit simAudit_;
    uint64_t simNextTask_ {1};
    uint64_t simClock_ {0};
    std::deque<std::function<void()>> simOwnerTasks_;
    size_t simOwnerRunning_ {0};
};

/**
 * @brief Shared-port bundle for constructing the real SimModule object graph.
 *
 * Ports returned by Ports may contain aliased shared ownership so the real
 * adapter remains alive with its borrowed parameter Provider. The owner is the
 * test/module port graph, not this test bundle after transfer.
 */
struct ModuleTestPorts {
    std::shared_ptr<SimSlotCatalog> simCatalog_ = std::make_shared<SimSlotCatalog>(std::vector<SimSlotDescriptor> {
        {{0}, SimEndpointKind::Physical, 1, SimRadioDomainId {"m1"}, SimVisibilityClass::Ordinary, false},
        {{1}, SimEndpointKind::Physical, 0, SimRadioDomainId {"m0"}, SimVisibilityClass::Ordinary, false}},
        SimLegacyCapacityMeasures {2, 2, 2, 2, 2});
    std::shared_ptr<FakeAssignmentParameterPort> simParameters_ = std::make_shared<FakeAssignmentParameterPort>();
    std::shared_ptr<FakeRadioPlatformPort> simRadio_ = std::make_shared<FakeRadioPlatformPort>();
    std::shared_ptr<RecordingAssignmentOutputPort> simOutput_ = std::make_shared<RecordingAssignmentOutputPort>();
    std::shared_ptr<RecordingLegacyIntCompletionPort> simCompletion_ = std::make_shared<RecordingLegacyIntCompletionPort>();
    std::shared_ptr<FakeModuleOwnerScheduler> simDispatch_ = std::make_shared<FakeModuleOwnerScheduler>();
    std::shared_ptr<SimAccountStore> simAccountStore_ = std::make_shared<StubRejectingAccountStore>();
    SimCoreModulePorts Ports(std::shared_ptr<FakeAssignmentRoleProviderPort> provider = {})
    {
        // The adapter borrows the parameter port; keep the pair in one shared control block.
        struct AssignmentStoreTestPorts {
            AssignmentStoreTestPorts(std::shared_ptr<FakeAssignmentParameterPort> port, std::shared_ptr<FakeAssignmentRoleProviderPort> database)
                : simParameters_(std::move(port)), simProvider_(std::move(database)),
                  simStore_(*simParameters_, simProvider_.get()) {}
            std::shared_ptr<FakeAssignmentParameterPort> simParameters_;
            std::shared_ptr<FakeAssignmentRoleProviderPort> simProvider_;
            SimAssignmentStoreAdapter simStore_;
        };
        const auto adapter = std::make_shared<AssignmentStoreTestPorts>(simParameters_, std::move(provider));
        SimCoreModulePorts ports {simAccountStore_, std::shared_ptr<SimAssignmentStore>(adapter, &adapter->simStore_),
            simOutput_, simCompletion_, simRadio_, simDispatch_, simDispatch_, [](const SimResourceKey &key, SimRuntimeEpoch epoch) {
                EXPECT_EQ(key.simVerifiedPhysicalDomain_, "primary-shared");
                return SimInitialRecoveryEvidence {epoch, true, true};
            }};
        ports.simPrimaryResources_ = {{"primary-shared"}};
        return ports;
    }
    const std::vector<SimConfirmedSlotAccount> simAccounts_ {
        {{{0}, "USIM"}, 1, Account({40}, kRaw0), Stored({40})},
        {{{1}, "USIM"}, 1, Account({41}, kRaw1), Stored({41})}};
};
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: AF2Module.FactoryPublishesRealTopologyAndRunsC0
// business: Host 装配与生命周期 / Factory Publishes Real Topology And Runs C0
// preconditions: 通过 Factory 注入双槽目录和可控端口
// level: object_graph_integration
// entry_type: host_factory
// production_entry: CreateCoreSimModule
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: CreateCoreSimModule ⇢ 后续输入/回执：SimModule::StartPrimarySwitch → SimModule::StopAcceptingAndDrain
// test_doubles: StubRejectingAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(module->ReadAssignment().lastData, SimSlotId {1}) | EXPECT_EQ(input.simCompletion_->simResults_, std::vector<int32_t> {0}) | EXPECT_EQ(input.simRadio_->simCommands_, 0u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#CreateCoreSimModule
// coverage_boundary: 产品 Core/SA 组装、真实调度/存储/RIL
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Module, FactoryPublishesRealTopologyAndRunsC0)
{
    ModuleTestPorts input;
    auto result = CreateCoreSimModule(input.Ports(), input.simCatalog_, input.simAccounts_);
    ASSERT_TRUE(std::holds_alternative<SimCoreModuleHandle>(result));
    auto module = std::get<SimCoreModuleHandle>(std::move(result));
    const auto binding = module->FindBinding({1});
    ASSERT_TRUE(binding);
    EXPECT_EQ(binding->simSubscription_.simLegacySimId_, 41);
    ASSERT_TRUE(module->ReadAccount({41}));
    EXPECT_EQ(module->Catalog().Slots().size(), 2u);
    EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Available);
    const auto request = module->StartPrimarySwitch(Command(*binding));
    ASSERT_TRUE(request);
    EXPECT_EQ(request->simEpoch_, module->Epoch());
    EXPECT_EQ(module->ReadAssignment().simLastPrimary_, SimSlotId {1});
    EXPECT_EQ(module->ReadAssignment().simLastData_, SimSlotId {1});
    EXPECT_EQ(input.simParameters_->simValues_.at(kIccid), kEncoded1);
    EXPECT_EQ(input.simOutput_->simEvents_, (std::vector<std::string> {"primary", "data"}));
    EXPECT_EQ(input.simCompletion_->simResults_, std::vector<int32_t> {0});
    EXPECT_EQ(input.simRadio_->simCommands_, 0u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
    const std::weak_ptr<SimModule> weak = module;
    module.reset();
    EXPECT_TRUE(weak.expired());
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Module.AlreadyPrimaryUsesLiveModemMappingAfterEndpointRemap
// business: Host 装配与生命周期 / Already Primary Uses Live Modem Mapping After Endpoint Remap
// preconditions: 通过 Factory 注入双槽目录和可控端口
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::StartPrimarySwitch
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::StartPrimarySwitch → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
// test_doubles: StubRejectingAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(input.simCompletion_->simResults_, (std::vector<int32_t> {0, -1})) | EXPECT_EQ(input.simRadio_->simCommands_, 0u) | EXPECT_EQ(module->ReadAssignment().lastPrimary, SimSlotId {0})
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::StartPrimarySwitch
// coverage_boundary: 产品 Core/SA 组装、真实调度/存储/RIL
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Module, AlreadyPrimaryUsesLiveModemMappingAfterEndpointRemap)
{
    ModuleTestPorts input;
    input.simRadio_->simPrimaryEndpoint_ = {0};
    auto module = std::get<SimCoreModuleHandle>(CreateCoreSimModule(input.Ports(), input.simCatalog_, input.simAccounts_));
    const auto current = module->FindBinding({0});
    const auto previous = module->FindBinding({1});
    ASSERT_TRUE(current && previous);
    ASSERT_EQ(module->Catalog().Find({0})->simRilInstance_, 1);
    ASSERT_EQ(module->Catalog().Find({1})->simRilInstance_, 0);

    ASSERT_TRUE(module->StartPrimarySwitch(Command(*current)));
    ASSERT_TRUE(module->StartPrimarySwitch(Command(*previous)));

    EXPECT_EQ(input.simCompletion_->simResults_, (std::vector<int32_t> {0, -1}));
    EXPECT_EQ(input.simRadio_->simCommands_, 0u);
    EXPECT_EQ(module->ReadAssignment().simLastPrimary_, SimSlotId {0});
    EXPECT_EQ(input.simParameters_->simValues_.at(kPrimary), "0");
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Module.StopRetriesAReportedSchedulerSealFailureBeforePostingOwnerClose
// business: Host 装配与生命周期 / Stop Retries A Reported Scheduler Seal Failure Before Posting Owner Close
// preconditions: 通过 Factory 注入双槽目录和可控端口
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::StopAcceptingAndDrain
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::StopAcceptingAndDrain ⇢ 后续输入/回执：SimModule::StartPrimarySwitch
// test_doubles: StubRejectingAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(input.simDispatch_->PendingOwnerTasks(), 1u) | EXPECT_EQ(module->StopAcceptingAndDrain(), Drain::Drained) | EXPECT_EQ(input.simDispatch_->cancels, 1u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::StopAcceptingAndDrain
// coverage_boundary: 产品 Core/SA 组装、真实调度/存储/RIL
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Module, StopRetriesAReportedSchedulerSealFailureBeforePostingOwnerClose)
{
    ModuleTestPorts input;
    input.simDispatch_->simFailNextSeal_ = true;
    input.simDispatch_->simDefer_ = true;
    auto module = std::get<SimCoreModuleHandle>(CreateCoreSimModule(input.Ports(), input.simCatalog_, input.simAccounts_));
    using Drain = SimModule::DrainResult;

    EXPECT_EQ(module->StopAcceptingAndDrain(), Drain::CallbacksStillInFlight);
    EXPECT_FALSE(module->StartPrimarySwitch(Command(*module->FindBinding({1}))));
    EXPECT_EQ(input.simDispatch_->simSeals_, 0u);
    EXPECT_EQ(input.simDispatch_->PendingOwnerTasks(), 0u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), Drain::CallbacksStillInFlight);
    EXPECT_EQ(input.simDispatch_->simSeals_, 1u);
    EXPECT_EQ(input.simDispatch_->PendingOwnerTasks(), 1u);
    input.simDispatch_->RunOwnerTasks();
    EXPECT_EQ(module->StopAcceptingAndDrain(), Drain::Drained);
    EXPECT_EQ(module->StopAcceptingAndDrain(), Drain::Drained);
    EXPECT_EQ(input.simDispatch_->simSeals_, 1u);
    EXPECT_EQ(input.simDispatch_->simCancels_, 1u);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Module.StopRetainsAcknowledgedSchedulerSealWhenRadioAuditFails
// business: Host 装配与生命周期 / Stop Retains Acknowledged Scheduler Seal When Radio Audit Fails
// preconditions: 通过 Factory 注入双槽目录和可控端口
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::StopAcceptingAndDrain
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::StopAcceptingAndDrain
// test_doubles: StubRejectingAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(input.simDispatch_->cancels, 0u) | EXPECT_EQ(module->StopAcceptingAndDrain(), Drain::Drained) | EXPECT_EQ(input.simDispatch_->cancels, 1u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::StopAcceptingAndDrain
// coverage_boundary: 产品 Core/SA 组装、真实调度/存储/RIL
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Module, StopRetainsAcknowledgedSchedulerSealWhenRadioAuditFails)
{
    ModuleTestPorts input;
    auto module = std::get<SimCoreModuleHandle>(CreateCoreSimModule(input.Ports(), input.simCatalog_, input.simAccounts_));
    input.simDispatch_->simFailNextOwnerAudit_ = true;
    using Drain = SimModule::DrainResult;

    EXPECT_EQ(module->StopAcceptingAndDrain(), Drain::CallbacksStillInFlight);
    EXPECT_EQ(input.simDispatch_->simSeals_, 1u);
    EXPECT_EQ(input.simDispatch_->simCancels_, 0u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), Drain::Drained);
    EXPECT_EQ(module->StopAcceptingAndDrain(), Drain::Drained);
    EXPECT_EQ(input.simDispatch_->simSeals_, 1u);
    EXPECT_EQ(input.simDispatch_->simCancels_, 1u);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Module.StopRetriesUnpostedOwnerSealAfterDispatchException
// business: Host 装配与生命周期 / Stop Retries Unposted Owner Seal After Dispatch Exception
// preconditions: 通过 Factory 注入双槽目录和可控端口
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::StopAcceptingAndDrain
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::StopAcceptingAndDrain
// test_doubles: StubRejectingAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(input.simDispatch_->cancels, 0u) | EXPECT_EQ(module->StopAcceptingAndDrain(), Drain::Drained) | EXPECT_EQ(input.simDispatch_->cancels, 1u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::StopAcceptingAndDrain
// coverage_boundary: 产品 Core/SA 组装、真实调度/存储/RIL
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Module, StopRetriesUnpostedOwnerSealAfterDispatchException)
{
    ModuleTestPorts input;
    auto module = std::get<SimCoreModuleHandle>(CreateCoreSimModule(input.Ports(), input.simCatalog_, input.simAccounts_));
    input.simDispatch_->simFailNextOwnerPost_ = true;
    using Drain = SimModule::DrainResult;

    EXPECT_EQ(module->StopAcceptingAndDrain(), Drain::CallbacksStillInFlight);
    EXPECT_EQ(input.simDispatch_->simSeals_, 1u);
    EXPECT_EQ(input.simDispatch_->simCancels_, 0u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), Drain::Drained);
    EXPECT_EQ(module->StopAcceptingAndDrain(), Drain::Drained);
    EXPECT_EQ(input.simDispatch_->simSeals_, 1u);
    EXPECT_EQ(input.simDispatch_->simCancels_, 1u);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Module.StopRetriesFailedCancellationFromDeferredOwnerSeal
// business: Host 装配与生命周期 / Stop Retries Failed Cancellation From Deferred Owner Seal
// preconditions: 通过 Factory 注入双槽目录和可控端口
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::StopAcceptingAndDrain
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::StopAcceptingAndDrain
// test_doubles: StubRejectingAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(input.simDispatch_->PendingOwnerTasks(), 1u) | EXPECT_EQ(module->StopAcceptingAndDrain(), Drain::Drained) | EXPECT_EQ(input.simDispatch_->cancels, 1u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::StopAcceptingAndDrain
// coverage_boundary: 产品 Core/SA 组装、真实调度/存储/RIL
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Module, StopRetriesFailedCancellationFromDeferredOwnerSeal)
{
    ModuleTestPorts input;
    auto module = std::get<SimCoreModuleHandle>(CreateCoreSimModule(input.Ports(), input.simCatalog_, input.simAccounts_));
    input.simDispatch_->simDefer_ = true;
    input.simDispatch_->simFailNextOwnerCancel_ = true;
    using Drain = SimModule::DrainResult;

    ASSERT_EQ(module->StopAcceptingAndDrain(), Drain::CallbacksStillInFlight);
    ASSERT_EQ(input.simDispatch_->PendingOwnerTasks(), 1u);
    EXPECT_NO_THROW(input.simDispatch_->RunOwnerTasks());
    EXPECT_EQ(input.simDispatch_->simSeals_, 1u);
    EXPECT_EQ(input.simDispatch_->simCancels_, 0u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), Drain::CallbacksStillInFlight);
    EXPECT_EQ(input.simDispatch_->PendingOwnerTasks(), 1u);
    input.simDispatch_->RunOwnerTasks();
    EXPECT_EQ(module->StopAcceptingAndDrain(), Drain::Drained);
    EXPECT_EQ(module->StopAcceptingAndDrain(), Drain::Drained);
    EXPECT_EQ(input.simDispatch_->simSeals_, 1u);
    EXPECT_EQ(input.simDispatch_->simCancels_, 1u);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Module.StopClaimsOwnerSealOnceWhenAcceptedPostThrows
// business: Host 装配与生命周期 / Stop Claims Owner Seal Once When Accepted Post Throws
// preconditions: 通过 Factory 注入双槽目录和可控端口
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::StopAcceptingAndDrain
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::StopAcceptingAndDrain
// test_doubles: StubRejectingAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(module->StopAcceptingAndDrain(), Drain::Drained) | EXPECT_EQ(input.simDispatch_->seals, 1u) | EXPECT_EQ(input.simDispatch_->cancels, 1u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::StopAcceptingAndDrain
// coverage_boundary: 产品 Core/SA 组装、真实调度/存储/RIL
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Module, StopClaimsOwnerSealOnceWhenAcceptedPostThrows)
{
    ModuleTestPorts input;
    auto module = std::get<SimCoreModuleHandle>(CreateCoreSimModule(input.Ports(), input.simCatalog_, input.simAccounts_));
    input.simDispatch_->simDefer_ = true;
    input.simDispatch_->simFailNextOwnerPostAfterEnqueue_ = true;
    using Drain = SimModule::DrainResult;

    ASSERT_EQ(module->StopAcceptingAndDrain(), Drain::CallbacksStillInFlight);
    ASSERT_EQ(input.simDispatch_->PendingOwnerTasks(), 1u);
    ASSERT_EQ(module->StopAcceptingAndDrain(), Drain::CallbacksStillInFlight);
    ASSERT_EQ(input.simDispatch_->PendingOwnerTasks(), 2u);
    input.simDispatch_->RunOwnerTasks();
    EXPECT_EQ(module->StopAcceptingAndDrain(), Drain::Drained);
    EXPECT_EQ(module->StopAcceptingAndDrain(), Drain::Drained);
    EXPECT_EQ(input.simDispatch_->simSeals_, 1u);
    EXPECT_EQ(input.simDispatch_->simCancels_, 1u);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Module.MissingPortAndBadEvidenceNeverPublishAndReleasePartialGraph
// business: Host 装配与生命周期 / Missing Port And Bad Evidence Never Publish And Release Partial Graph
// preconditions: 通过 Factory 注入双槽目录和可控端口
// level: component_integration
// entry_type: host_factory
// production_entry: CreateCoreSimModule
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: CreateCoreSimModule
// test_doubles: StubRejectingAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(std::get<SimModuleInitFailure>(CreateCoreSimModule(std::move(ports), input.catalog, {})).stage, Stage::InitializeResources) | EXPECT_EQ(std::get<SimModuleInitFailure>(CreateCoreSimModule(std::move(ports), input.catalog, accounts)).stage, Stage::SeedAccount) | EXPECT_TRUE(input.simParameters_->simWrites_.empty())
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#CreateCoreSimModule
// coverage_boundary: Factory 失败路径无可用 SimModule；产品 Core/SA 组装及真实依赖不可用
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Module, MissingPortAndBadEvidenceNeverPublishAndReleasePartialGraph)
{
    using Stage = SimModuleInitFailure::Stage;
    ModuleTestPorts input;
    auto ports = input.Ports();
    ports.simOutput_.reset();
    EXPECT_EQ(std::get<SimModuleInitFailure>(CreateCoreSimModule(std::move(ports), input.simCatalog_, {})).simStage_,
        Stage::BindHostPorts);
    ports = input.Ports();
    ports.simAccountStore_ = std::make_shared<StubRejectingAccountStore>();
    const std::weak_ptr<SimAccountStore> released = ports.simAccountStore_;
    ports.simInitialEvidence_ = [](const SimResourceKey &, SimRuntimeEpoch epoch) {
        ++epoch[1];
        return SimInitialRecoveryEvidence {epoch, true, true};
    };
    EXPECT_EQ(std::get<SimModuleInitFailure>(CreateCoreSimModule(std::move(ports), input.simCatalog_, {})).simStage_,
        Stage::InitializeResources);
    for (const auto &keys : std::vector<std::vector<SimResourceKey>> {
        {}, {{""}}, {{"modem-a"}, {"modem-a"}}, {{"modem-a"}, {"modem-b"}}}) {
        auto unverified = input.Ports();
        unverified.simPrimaryResources_ = keys;
        unverified.simInitialEvidence_ = [](const SimResourceKey &key, SimRuntimeEpoch epoch) {
            return SimInitialRecoveryEvidence {epoch, true, key.simVerifiedPhysicalDomain_ == "modem-a"};
        };
        const auto result = CreateCoreSimModule(std::move(unverified), input.simCatalog_, {});
        ASSERT_TRUE(std::holds_alternative<SimModuleInitFailure>(result));
        EXPECT_EQ(std::get<SimModuleInitFailure>(result).simStage_, Stage::InitializeResources);
    }
    for (const int32_t slot : {1, 99}) {
        auto invalid = input.Ports();
        invalid.simPrimaryResources_.clear();
        invalid.simCardPorts_ = {{{0}, {"card-a"}}, {{slot}, {slot == 1 ? "card-a" : "card-b"}}};
        invalid.simInitialEvidence_ = [](const SimResourceKey &, SimRuntimeEpoch epoch) {
            return SimInitialRecoveryEvidence {epoch, true, true};
        };
        const auto result = CreateCoreSimModule(std::move(invalid), input.simCatalog_, {});
        ASSERT_TRUE(std::holds_alternative<SimModuleInitFailure>(result));
        EXPECT_EQ(std::get<SimModuleInitFailure>(result).simStage_, Stage::InitializeResources);
    }
    EXPECT_TRUE(released.expired());

    ports = input.Ports();
    ports.simAccountStore_ = std::make_shared<StubRejectingAccountStore>();
    const std::weak_ptr<SimAccountStore> seedFailed = ports.simAccountStore_;
    auto accounts = input.simAccounts_;
    accounts.back().simStored_.simWriteConfirmed_ = false;
    EXPECT_EQ(std::get<SimModuleInitFailure>(CreateCoreSimModule(std::move(ports), input.simCatalog_, accounts)).simStage_,
        Stage::SeedAccount);
    EXPECT_TRUE(seedFailed.expired());
    EXPECT_TRUE(input.simParameters_->simWrites_.empty());
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Module.DeviceBranchesAreRejectedBeforeAnyWriteOrCommand
// business: Host 装配与生命周期 / Device Branches Are Rejected Before Any Write Or Command
// preconditions: 通过 Factory 注入双槽目录和可控端口
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::StartPrimarySwitch
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::StartPrimarySwitch → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
// test_doubles: StubRejectingAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_TRUE(input.simParameters_->simWrites_.empty()) | EXPECT_EQ(input.simRadio_->simCommands_, 0u) | EXPECT_EQ(input.simCompletion_->simResults_, std::vector<int32_t> {-1})
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::StartPrimarySwitch
// coverage_boundary: 产品 Core/SA 组装、真实调度/存储/RIL
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Module, DeviceBranchesAreRejectedBeforeAnyWriteOrCommand)
{
    ModuleTestPorts input;
    input.simRadio_->simRequiresDevice_ = true;
    auto module = std::get<SimCoreModuleHandle>(CreateCoreSimModule(input.Ports(), input.simCatalog_, input.simAccounts_));
    const auto binding = module->FindBinding({1});
    ASSERT_TRUE(binding);
    ASSERT_TRUE(module->StartPrimarySwitch(Command(*binding)));
    EXPECT_TRUE(input.simParameters_->simWrites_.empty());
    EXPECT_TRUE(input.simOutput_->simEvents_.empty());
    EXPECT_EQ(input.simRadio_->simCommands_, 0u);
    EXPECT_EQ(input.simCompletion_->simResults_, std::vector<int32_t> {-1});
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
    ModuleTestPorts nextInput;
    auto next = std::get<SimCoreModuleHandle>(CreateCoreSimModule(nextInput.Ports(), nextInput.simCatalog_, {}));
    EXPECT_NE(next->Epoch(), module->Epoch());
    EXPECT_EQ(next->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Module.ConcurrentStopDuringCompletionSealsOldEntryAndKeepsOriginalFrame
// business: Host 装配与生命周期 / Concurrent Stop During Completion Seals Old Entry And Keeps Original Frame
// preconditions: 通过 Factory 注入双槽目录和可控端口
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::StartPrimarySwitch
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::StartPrimarySwitch → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
// test_doubles: StubRejectingAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_FALSE(module->StartPrimarySwitch(command)) | EXPECT_FALSE(module->ReadPrimaryProjectionReceipt()) | EXPECT_EQ(input.simCompletion_->simResults_, std::vector<int32_t> {0})
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::StartPrimarySwitch
// coverage_boundary: 产品 Core/SA 组装、真实调度/存储/RIL
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Module, ConcurrentStopDuringCompletionSealsOldEntryAndKeepsOriginalFrame)
{
    ModuleTestPorts input;
    auto module = std::get<SimCoreModuleHandle>(CreateCoreSimModule(input.Ports(), input.simCatalog_, input.simAccounts_));
    const auto binding = module->FindBinding({1});
    ASSERT_TRUE(binding);
    const auto command = Command(*binding);
    std::promise<void> entered;
    auto notification = entered.get_future();
    std::promise<void> release;
    auto released = release.get_future();
    input.simCompletion_->simCallback_ = [&] {
        EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::CallbacksStillInFlight);
        const auto receipt = module->ReadPrimaryProjectionReceipt();
        EXPECT_TRUE(receipt && receipt->simOutstanding_ == SimAssignmentService::SimPrimaryProjectionStage::Completion);
        entered.set_value();
        released.wait();
    };
    auto running = std::async(std::launch::async, [&] { return module->StartPrimarySwitch(command); });
    notification.wait();
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::CallbacksStillInFlight);
    EXPECT_FALSE(module->StartPrimarySwitch(command));
    EXPECT_EQ(input.simDispatch_->simSeals_, 0u);
    release.set_value();
    EXPECT_TRUE(running.get());
    EXPECT_FALSE(module->ReadPrimaryProjectionReceipt());
    input.simDispatch_->simDefer_ = true;
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::CallbacksStillInFlight);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::CallbacksStillInFlight);
    ASSERT_EQ(input.simDispatch_->PendingOwnerTasks(), 1u);
    input.simDispatch_->RunOwnerTasks();
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
    EXPECT_EQ(input.simDispatch_->simSeals_, 1u);
    EXPECT_EQ(input.simDispatch_->simCancels_, 1u);
    EXPECT_EQ(input.simCompletion_->simResults_, std::vector<int32_t> {0});
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Module.UnknownParameterEffectRetainsOriginalResponsibility
// business: Host 装配与生命周期 / Unknown Parameter Effect Retains Original Responsibility
// preconditions: 通过 Factory 注入双槽目录和可控端口
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::StartPrimarySwitch
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::StartPrimarySwitch → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
// test_doubles: StubRejectingAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_TRUE(input.simCompletion_->simResults_.empty()) | EXPECT_FALSE(module->StartPrimarySwitch(Command(*binding))) | EXPECT_TRUE(*retained)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::StartPrimarySwitch
// coverage_boundary: 产品 Core/SA 组装、真实调度/存储/RIL
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Module, UnknownParameterEffectRetainsOriginalResponsibility)
{
    ModuleTestPorts input;
    input.simParameters_->simWriteResult_ = [](const std::string &key) {
        return key == kData ? SimAssignmentParameterResult {-1, false} : SimAssignmentParameterResult {0, true};
    };
    auto module = std::get<SimCoreModuleHandle>(CreateCoreSimModule(input.Ports(), input.simCatalog_, input.simAccounts_));
    const auto binding = module->FindBinding({1});
    ASSERT_TRUE(binding);
    const auto request = module->StartPrimarySwitch(Command(*binding));
    ASSERT_TRUE(request);
    const auto receipt = module->ReadPrimaryProjectionReceipt();
    ASSERT_TRUE(receipt);
    EXPECT_EQ(receipt->simRequest_, *request);
    EXPECT_EQ(receipt->simOutstanding_, SimAssignmentService::SimPrimaryProjectionStage::DataParameters);
    EXPECT_TRUE(input.simCompletion_->simResults_.empty());
    EXPECT_EQ(input.simOutput_->simEvents_, std::vector<std::string> {"primary"});
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::BusinessEffectsUnresolved);
    EXPECT_FALSE(module->StartPrimarySwitch(Command(*binding)));
    const std::weak_ptr<SimModule> weak = module;
    module.reset();
    EXPECT_FALSE(weak.expired());
    // A process-lifetime host holds the deliberately unresolved graph for the test process.
    static const auto *const retained = new SimCoreModuleHandle(weak.lock());
    EXPECT_TRUE(*retained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Module.SharedResourceAllowsOnlyOneCompetingOwner
// business: Host 装配与生命周期 / Shared Resource Allows Only One Competing Owner
// preconditions: 通过 Factory 注入双槽目录和可控端口
// level: component_integration
// entry_type: direct_component
// production_entry: SimResourceBarrier::Acquire
// production_source: device/resource/resource_barrier.cpp
// call_chain: SimResourceBarrier::Acquire ⇢ 后续输入/回执：SimResourceBarrier::AcceptInitialRecoveryEvidence
// test_doubles: 无
// assertions: ASSERT_TRUE(other) | EXPECT_TRUE(barrier.CancelConfirmedNotSent(*other)) | EXPECT_TRUE(barrier.CancelConfirmedNotSent(radioLease ? *radioLease : *cardLease))
// breakpoints: device/resource/resource_barrier.cpp#SimResourceBarrier::Acquire
// coverage_boundary: 独立生产组件规则；完整 SimModule 与真实宿主调用
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Module, SharedResourceAllowsOnlyOneCompetingOwner)
{
    const SimRuntimeEpoch epoch {9, 3};
    const SimResourceKey shared {"shared"};
    const SimResourceKey independent {"independent"};
    SimResourceBarrier barrier(epoch);
    ASSERT_TRUE(barrier.RegisterForInitialCheck(shared));
    ASSERT_TRUE(barrier.RegisterForInitialCheck(independent));
    ASSERT_TRUE(barrier.AcceptInitialRecoveryEvidence(shared, {epoch, true, true}));
    ASSERT_TRUE(barrier.AcceptInitialRecoveryEvidence(independent, {epoch, true, true}));
    const SimStepRef first {{1, epoch, SimRequestOwner::Assignment}, 1, 0};
    const SimStepRef second {{1, epoch, SimRequestOwner::ShowNumber}, 1, 0};
    std::promise<void> start;
    auto begin = start.get_future().share();
    auto caller = [&](SimStepRef owner) {
        begin.wait();
        return barrier.Acquire({shared}, owner);
    };
    auto radio = std::async(std::launch::async, caller, first);
    auto card = std::async(std::launch::async, caller, second);
    start.set_value();
    auto radioLease = radio.get();
    auto cardLease = card.get();
    ASSERT_NE(radioLease.has_value(), cardLease.has_value());
    const auto other = barrier.Acquire({independent}, radioLease ? second : first);
    ASSERT_TRUE(other);
    EXPECT_TRUE(barrier.CancelConfirmedNotSent(*other));
    EXPECT_TRUE(barrier.CancelConfirmedNotSent(radioLease ? *radioLease : *cardLease));
}

namespace {
/**
 * @brief Thread-safe in-memory account metadata Provider fake.
 *
 * It records writes/reads and can inject original evidence or read outcomes, but
 * does not model DataShare transactions, URI authorization, or crash durability.
 */
class FakeAccountMetadataProviderPort final : public SimAccountMetadataProviderPort {
public:
    struct Write {
        SimAccountMetadataOperation simOperation_;
        std::string simSelector_;
        std::string simPredicate_;
        std::string simField_;
        SimAccountMetadataValue simValue_;
    };

    bool simIndependent_ {true};
    std::function<SimAccountMetadataOutcome(const Write &)> simRespond_;
    std::optional<SimAccountMetadataEvidence> simEvidence_;
    std::function<SimImsPreferenceRead(const std::string &)> simReadIms_;

    bool HasIndependentMetadataFields() const override { return simIndependent_; }
    SimAccountMetadataOutcome UpdateAccountField(const SimAccountMetadataOperation &operation, std::string_view uri,
        std::string_view selector, const std::string &predicate, std::string_view field,
        const SimAccountMetadataValue &value) override
    {
        EXPECT_EQ(uri, "datashare:///com.ohos.simability/sim/sim_info");
        Write write {operation, std::string(selector), predicate, std::string(field), value};
        {
            std::lock_guard<std::mutex> guard(simRuntimeMutex_);
            simWrites_.push_back(write);
        }
        const auto outcome = simRespond_ ? simRespond_(write) :
            SimAccountMetadataOutcome {0, true, SimEffectKnowledge::ConfirmedApplied};
        if (field == "ims_switch" && outcome.simCallFinished_ && outcome.simEffect_ == SimEffectKnowledge::ConfirmedApplied) {
            SetImsValue(predicate, std::get<int32_t>(value));
        }
        return outcome;
    }
    SimImsPreferenceRead QueryAccountField(std::string_view uri, std::string_view selector,
        const std::string &predicate, std::string_view field) override
    {
        EXPECT_EQ(uri, "datashare:///com.ohos.simability/sim/sim_info");
        EXPECT_EQ(selector, "icc_id");
        EXPECT_EQ(field, "ims_switch");
        {
            std::lock_guard<std::mutex> guard(simRuntimeMutex_);
            simReads_.push_back(predicate);
        }
        return simReadIms_ ? simReadIms_(predicate) : StoredImsValue(predicate);
    }
    SimImsPreferenceRead StoredImsValue(const std::string &iccid)
    {
        std::lock_guard<std::mutex> guard(simRuntimeMutex_);
        const auto row = simIms_.find(iccid);
        return row == simIms_.end() ? SimImsPreferenceRead {SimImsPreferenceReadStatus::NoRow} :
            SimImsPreferenceRead {SimImsPreferenceReadStatus::Value, row->second};
    }
    void SetImsValue(const std::string &iccid, int32_t value)
    {
        std::lock_guard<std::mutex> guard(simRuntimeMutex_);
        simIms_.insert_or_assign(iccid, value);
    }
    std::vector<std::string> Reads()
    {
        std::lock_guard<std::mutex> guard(simRuntimeMutex_);
        return simReads_;
    }
    std::optional<SimAccountMetadataEvidence> ReadMetadataEvidence(const SimAccountMetadataOperation &) override
    { return simEvidence_; }
    std::vector<Write> Writes()
    {
        std::lock_guard<std::mutex> guard(simRuntimeMutex_);
        return simWrites_;
    }
private:
    std::mutex simRuntimeMutex_;
    std::vector<Write> simWrites_;
    std::vector<std::string> simReads_;
    std::map<std::string, int32_t> simIms_;
};

/** @brief Keeps the discovery fake alive while the real account adapter borrows it. */
struct MetadataStoreTestPorts {
    MetadataStoreTestPorts(std::shared_ptr<FakeDiscoveryAccountStore> discoveryStore,
        std::shared_ptr<FakeAccountMetadataProviderPort> metadataProvider)
        : simDiscovery_(std::move(discoveryStore)), simProvider_(std::move(metadataProvider)),
          simAdapter_(*simDiscovery_, *simProvider_) {}

    std::shared_ptr<FakeDiscoveryAccountStore> simDiscovery_;
    std::shared_ptr<FakeAccountMetadataProviderPort> simProvider_;
    SimAccountStoreAdapter simAdapter_;
};

/**
 * @brief Creates a real module with live discovery and replaceable external ports.
 *
 * The constructor assembles the production object graph. Tests should call
 * StopAcceptingAndDrain before releasing a module that still owns work.
 */
struct LiveCardDiscoveryTestFixture {
    ModuleTestPorts simInput_;
    std::shared_ptr<FakeDiscoveryAccountStore> simStore_ = std::make_shared<FakeDiscoveryAccountStore>();
    SimCoreModuleHandle simModule_;

    explicit LiveCardDiscoveryTestFixture(std::shared_ptr<SimLegacyPrimaryHostPort> primaryHost = {},
        std::shared_ptr<SimSlotCatalog> catalog = {}, std::shared_ptr<FakeAssignmentRoleProviderPort> provider = {},
        std::shared_ptr<FakeAccountMetadataProviderPort> metadata = {},
        std::shared_ptr<SimLegacyNumberHostPort> numberHost = {}, std::shared_ptr<SimMsisdnPlatformPort> msisdn = {},
        std::shared_ptr<SimEfIoPort> efIo = {}, std::shared_ptr<SimPinIoPort> pinIo = {},
        std::shared_ptr<SimLegacyPinHostPort> pinHost = {})
    {
        if (catalog) { simInput_.simCatalog_ = std::move(catalog); }
        simStore_->simPersistRows_ = true;
        simInput_.simAccountStore_ = simStore_;
        if (metadata) {
            auto owner = std::make_shared<MetadataStoreTestPorts>(simStore_, metadata);
            simInput_.simAccountStore_ = std::shared_ptr<SimAccountStore>(owner, &owner->simAdapter_);
        }
        auto ports = simInput_.Ports(std::move(provider));
        ports.simPrimaryHost_ = std::move(primaryHost);
        ports.simNumberHost_ = std::move(numberHost);
        ports.simMsisdn_ = std::move(msisdn);
        ports.simEfIo_ = std::move(efIo);
        ports.simPinIo_ = std::move(pinIo);
        ports.simPinHost_ = std::move(pinHost);
        if (ports.simEfIo_ || ports.simPinIo_) {
            ports.simInitialEvidence_ = [](const SimResourceKey &key, SimRuntimeEpoch epoch) {
                EXPECT_TRUE(key.simVerifiedPhysicalDomain_ == "primary-shared" ||
                    key.simVerifiedPhysicalDomain_ == "other-card-ef" ||
                    key.simVerifiedPhysicalDomain_ == "same-card-gid1");
                return SimInitialRecoveryEvidence {epoch, true, true};
            };
        }
        simModule_ = std::get<SimCoreModuleHandle>(CreateCoreSimModule(std::move(ports), simInput_.simCatalog_, {}));
    }
};

/**
 * @brief Delegating role planner that injects selected reservation/finalization faults.
 *
 * Production planning remains owned by the real assignment service; the wrapper
 * changes only the configured test observation at the port boundary.
 */
class FaultInjectingAccountRolePlanningPort final : public SimAccountRolePlanningPort {
public:
    explicit FaultInjectingAccountRolePlanningPort(SimAssignmentService &owner) : simRuntimeOwner_(owner) {}
    bool simRefuseFirstProjection_ {false};
    unsigned simProjectionAttempts_ {0};
    unsigned simFinalizations_ {0};

    std::optional<SimAccountRoleFragment> PrepareAccountRoleFragment(const SimAccountRolePlanningInput &input) override
    { return simRuntimeOwner_.PrepareAccountRoleFragment(input); }
    bool StillOwnsInitialRoleReservation(const SimAccountRoleFragment &plan) const override
    { return simRuntimeOwner_.StillOwnsInitialRoleReservation(plan); }
    bool AcceptDiscoveredRoleProjection(const SimAccountRoleFragment &plan, SimSubscriptionId assigned) override
    {
        ++simProjectionAttempts_;
        if (std::exchange(simRefuseFirstProjection_, false)) { return false; }
        return simRuntimeOwner_.AcceptDiscoveredRoleProjection(plan, assigned);
    }
    bool FinalizeInitialRoleReservation(const SimAccountRoleFragment &plan,
        const SimInitialRoleFinalizationEvidence &evidence) override
    {
        const bool applied = simRuntimeOwner_.FinalizeInitialRoleReservation(plan, evidence);
        return ++simFinalizations_ > 1 && applied;
    }
    void ConfirmInitialRoleReceipt(const SimAccountRoleFragment &plan,
        const SimInitialRoleFinalizationEvidence &evidence) override
    { simRuntimeOwner_.ConfirmInitialRoleReceipt(plan, evidence); }
    uint64_t ReadRoleProjectionRevision(bool historical) const override
    { return simRuntimeOwner_.ReadRoleProjectionRevision(historical); }
    void AcceptReloadedRoleProjectionSet(const SimRoleReloadDelivery &delivery) override
    { simRuntimeOwner_.AcceptReloadedRoleProjectionSet(delivery); }
private:
    SimAssignmentService &simRuntimeOwner_;
};
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: AF2Discovery.ApplicationPrecedesIdentityAndStalePromotionCannotCreateBinding
// business: 账户发现及原回执核销 / Application Precedes Identity And Stale Promotion Cannot Create Binding
// preconditions: 受控卡应用代次、可信 ICCID 和发现回执
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveVerifiedCard
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimSessionRegistry::PublishVerifiedSession → SimTopologyService::DiscoverAccount → SimAssignmentService::PrepareAccountRoleFragment → SimTopologyService::ContinueDiscovery ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
// test_doubles: FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: ASSERT_TRUE(f.simModule_->FindBinding({1})) | EXPECT_EQ(f.simModule_->FindBinding({1})->subscription, SimSubscriptionId {41}) | EXPECT_EQ(f.store->simWrites_, 1u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveVerifiedCard
// coverage_boundary: EF 读卡、真实 Provider 与产品观察接线
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Discovery, ApplicationPrecedesIdentityAndStalePromotionCannotCreateBinding)
{
    LiveCardDiscoveryTestFixture f;
    const SimCardApplicationTarget application {{1}, "USIM"};
    const auto first = f.simModule_->ObserveCardApplication(application, 1);
    ASSERT_TRUE(first);
    EXPECT_EQ(f.simModule_->ObserveCardApplication(application, 1), first);
    EXPECT_FALSE(f.simModule_->ReadAccount({41}));
    EXPECT_FALSE(f.simModule_->FindBinding({1}));
    EXPECT_EQ(f.simStore_->simWrites_, 0u);

    const auto replacement = f.simModule_->ObserveCardApplication(application, 2);
    ASSERT_TRUE(replacement);
    EXPECT_FALSE(f.simModule_->ObserveVerifiedCard(application, 1, kRaw1));
    EXPECT_FALSE(f.simModule_->FindBinding({1}));
    EXPECT_EQ(f.simStore_->simWrites_, 0u);

    EXPECT_EQ(f.simModule_->ObserveVerifiedCard(application, 2, kRaw1), replacement);
    ASSERT_TRUE(f.simModule_->FindBinding({1}));
    EXPECT_EQ(f.simModule_->FindBinding({1})->simSubscription_, SimSubscriptionId {41});
    EXPECT_EQ(f.simStore_->simWrites_, 1u);
    EXPECT_FALSE(f.simModule_->ObserveVerifiedCard(application, 2, kRaw1));
    EXPECT_EQ(f.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
    EXPECT_FALSE(f.simModule_->ObserveCardApplication(application, 3));
}

namespace {

/** @brief Live module fixture specialized for controlled ICCID EF replies. */
struct IccidRecordsTestFixture {
    std::shared_ptr<FakeEfIoPort> simIo_ = std::make_shared<FakeEfIoPort>();
    LiveCardDiscoveryTestFixture simLive_ {{}, {}, {}, {}, {}, {}, simIo_};
};
} // namespace

EfModuleTestFixture MakeEfModule(const std::shared_ptr<SimEfIoPort> &device)
{
    LiveCardDiscoveryTestFixture fixture {{}, {}, {}, {}, {}, {}, device};
    return {fixture.simModule_, [store = fixture.simStore_] {
        return std::pair {store->simMatches_, store->simWrites_};
    }};
}

// SIM_TEST_FLOW_BEGIN
// id: AF2SharedIccid.IccidFullDecimalContract
// business: ICCID 完整值和十进制投影 / Iccid Full Decimal Contract
// preconditions: 受控 GET RESPONSE 及 READ BINARY
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveCardApplication
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveCardApplication → SimCardObservationRuntime::ObserveCardApplication → SimSessionRegistry::PublishApplicationSession ⇢ 后续输入/回执：SimModule::LoadIccid → SimEfRecordsRuntime::Load → SimLoadSession::AddMember → SimEfRecordsRuntime::Submit → SimCardCommandTransport::Submit → SimModule::AcceptIccidIoEvidence → SimModule::AcceptEfEvidence → SimCardCommandTransport::AcceptEvidence → SimEfRecordsRuntime::AcceptRead → DecodeIccid → SimCardObservationRuntime::PublishRecordIdentity → SimLoadSession::TryConsumeRead
// test_doubles: FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore
// assertions: ASSERT_TRUE(records) | EXPECT_EQ(records->full, full) | EXPECT_EQ(records->decimal, decimal)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveCardApplication
// coverage_boundary: 真实 EF 传输和 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2SharedIccid, IccidFullDecimalContract)
{
    SimGuard::ExerciseIccidEfContract([&](const char *raw, const char *full, const char *decimal) {
        IccidRecordsTestFixture fixture;
        const auto &module = fixture.simLive_.simModule_;
        const auto session = module->ObserveCardApplication({{1}, "USIM"}, 1);
        ASSERT_TRUE(session);
        ASSERT_TRUE(module->LoadIccid(*session));
        ASSERT_TRUE(module->AcceptIccidIoEvidence(fixture.simIo_->Reply(0, kIccidMetadata)));
        ASSERT_TRUE(module->AcceptIccidIoEvidence(fixture.simIo_->Reply(1, raw)));
        const auto records = module->ReadIccidRecords(*session);
        ASSERT_TRUE(records);
        EXPECT_EQ(records->simFull_, full);
        EXPECT_EQ(records->simDecimal_, decimal);
        EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
    });
}

// SIM_TEST_FLOW_BEGIN
// id: AF2EfRecords.RefreshIccidLeavesSameCardGid1AndNeighbourInFlight
// business: EF Records 隔离与加载 / Refresh Iccid Leaves Same Card Gid1 And Neighbour In Flight
// preconditions: 受控卡应用、EF 命令和带路由代次的回复
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveCardApplication
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveCardApplication → SimCardObservationRuntime::ObserveCardApplication → SimSessionRegistry::PublishApplicationSession ⇢ 后续输入/回执：SimModule::LoadIccid → SimEfRecordsRuntime::Load → SimLoadSession::AddMember → SimEfRecordsRuntime::Submit → SimCardCommandTransport::Submit → SimModule::AcceptIccidIoEvidence → SimModule::AcceptEfEvidence → SimCardCommandTransport::AcceptEvidence → SimEfRecordsRuntime::AcceptRead → DecodeIccid → SimCardObservationRuntime::PublishRecordIdentity → SimLoadSession::TryConsumeRead
// test_doubles: FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore
// assertions: EXPECT_FALSE(module->ReadGid1Records(*current)) | EXPECT_TRUE(module->ReadIccidRecords(*current)) | EXPECT_TRUE(module->ReadIccidRecords(*neighbour))
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveCardApplication
// coverage_boundary: 真实 EF 传输和 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2EfRecords, RefreshIccidLeavesSameCardGid1AndNeighbourInFlight)
{
    const auto io = std::make_shared<FakeEfIoPort>(true);
    LiveCardDiscoveryTestFixture fixture {{}, {}, {}, {}, {}, {}, io};
    const auto module = fixture.simModule_;
    const auto current = module->ObserveCardApplication({{1}, "USIM"}, 1);
    const auto neighbour = module->ObserveCardApplication({{0}, "SIM"}, 1);
    ASSERT_TRUE(current && neighbour);
    fixture.simStore_->simProduceStore_ = [](const auto &plan) {
        return Stored({plan.simAccountFields_.simLegacyPosition_.simLegacySlotId_ == 0 ? 40 : 41});
    };
    ASSERT_TRUE(module->LoadIccid(*current));
    ASSERT_TRUE(module->AcceptIccidIoEvidence(io->Reply(0, kIccidMetadata)));
    ASSERT_TRUE(module->LoadGid1(*current));
    ASSERT_TRUE(module->AcceptGid1IoEvidence(io->Reply(2, kGid1Metadata)));
    ASSERT_TRUE(module->LoadIccid(*neighbour));
    ASSERT_TRUE(module->AcceptIccidIoEvidence(io->Reply(4, kIccidMetadata)));
    ASSERT_EQ(io->simCommands_.size(), 6u);
    EXPECT_EQ(io->simCommands_[1].first.simSession_, *current);
    EXPECT_EQ(io->simCommands_[3].first.simSession_, *current);
    EXPECT_EQ(io->simCommands_[5].first.simSession_, *neighbour);
    EXPECT_EQ(io->simCommands_[3].second.simCode_, SimEfIoCommand::Code::ReadBinary);
    EXPECT_EQ(io->simCommands_[3].second.simFileId_, 0x6f3e);
    EXPECT_EQ(io->simCommands_[3].second.simPath_, "3F007FFF");
    EXPECT_EQ(io->simCommands_[3].second.simRequestedBytes_, 2u);
    EXPECT_EQ(fixture.simStore_->simWrites_, 0u);

    ASSERT_TRUE(module->RefreshIccid(*current));
    const auto gid = io->Reply(3, "A0fe");
    EXPECT_FALSE(module->AcceptIccidIoEvidence(gid));
    EXPECT_TRUE(module->AcceptGid1IoEvidence(gid));
    EXPECT_EQ(module->ReadGid1Records(*current), "A0fe");
    EXPECT_FALSE(module->ReadGid1Records(*neighbour));
    EXPECT_EQ(fixture.simStore_->simWrites_, 0u);

    EXPECT_TRUE(module->AcceptIccidIoEvidence(io->Reply(5, "980000000000000000F2")));
    ASSERT_TRUE(module->ReadIccidRecords(*neighbour));
    EXPECT_EQ(module->ReadIccidRecords(*neighbour)->simDecimal_, "8900000000000000002");
    EXPECT_TRUE(module->FindBinding({0}));
    const auto obsolete = io->Reply(1, kFirstRawIccid);
    EXPECT_TRUE(module->AcceptIccidIoEvidence(obsolete));
    EXPECT_FALSE(module->AcceptIccidIoEvidence(obsolete));
    EXPECT_FALSE(module->ReadIccidRecords(*current));
    EXPECT_FALSE(module->FindBinding({1}));

    ASSERT_TRUE(module->LoadIccid(*current));
    ASSERT_TRUE(module->AcceptIccidIoEvidence(io->Reply(6, kIccidMetadata)));
    const auto malformed = io->Reply(7, "ZZ");
    EXPECT_TRUE(module->AcceptIccidIoEvidence(malformed));
    EXPECT_FALSE(module->AcceptIccidIoEvidence(malformed));
    EXPECT_FALSE(module->ReadIccidRecords(*current));
    EXPECT_FALSE(module->FindBinding({1}));
    EXPECT_EQ(module->ReadGid1Records(*current), "A0fe");

    ASSERT_TRUE(module->LoadIccid(*current));
    ASSERT_TRUE(module->AcceptIccidIoEvidence(io->Reply(8, kIccidMetadata)));
    ASSERT_TRUE(module->AcceptIccidIoEvidence(io->Reply(9, kFirstRawIccid)));
    EXPECT_EQ(fixture.simStore_->simWrites_, 2u);
    EXPECT_TRUE(module->FindBinding({1}));
    EXPECT_EQ(module->ReadGid1Records(*current), "A0fe");
    EXPECT_TRUE(module->RefreshGid1(*current));
    EXPECT_FALSE(module->ReadGid1Records(*current));
    EXPECT_TRUE(module->ReadIccidRecords(*current));
    EXPECT_TRUE(module->ReadIccidRecords(*neighbour));
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2EfRecords.OriginalRouteRevisionGatesReadBinaryAndGid1FailureClearsItsField
// business: EF Records 隔离与加载 / Original Route Revision Gates Read Binary And Gid1 Failure Clears Its Field
// preconditions: 受控卡应用、EF 命令和带路由代次的回复
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveCardApplication
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveCardApplication → SimCardObservationRuntime::ObserveCardApplication → SimSessionRegistry::PublishApplicationSession ⇢ 后续输入/回执：SimModule::LoadGid1 → SimEfRecordsRuntime::Load → SimLoadSession::AddMember → SimEfRecordsRuntime::Submit → SimCardCommandTransport::Submit → SimModule::AcceptGid1IoEvidence → SimModule::AcceptEfEvidence → SimCardCommandTransport::AcceptEvidence → SimEfRecordsRuntime::AcceptRead → SimLoadSession::TryConsumeRead
// test_doubles: FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore
// assertions: EXPECT_EQ(module->ReadGid1Records(*session), "ABc0") | EXPECT_FALSE(module->FindBinding({1})) | EXPECT_EQ(fixture.store->simWrites_, 0u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveCardApplication
// coverage_boundary: 真实 EF 传输和 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2EfRecords, OriginalRouteRevisionGatesReadBinaryAndGid1FailureClearsItsField)
{
    const auto io = std::make_shared<FakeEfIoPort>(true);
    LiveCardDiscoveryTestFixture fixture {{}, {}, {}, {}, {}, {}, io};
    const auto module = fixture.simModule_;
    const auto session = module->ObserveCardApplication({{1}, "SIM"}, 1);
    ASSERT_TRUE(session);
    ASSERT_TRUE(module->LoadGid1(*session));
    ASSERT_EQ(io->simCommands_.size(), 1u);
    EXPECT_EQ(io->simCommands_.front().second.simPath_, "3F007F20");
    ++io->simRouteRevision_;
    EXPECT_TRUE(module->AcceptGid1IoEvidence(io->Reply(0, kGid1Metadata)));
    EXPECT_EQ(io->simCommands_.size(), 1u);
    EXPECT_FALSE(module->ReadGid1Records(*session));

    ASSERT_TRUE(module->LoadGid1(*session));
    ASSERT_TRUE(module->AcceptGid1IoEvidence(io->Reply(1, kGid1Metadata)));
    ASSERT_TRUE(module->AcceptGid1IoEvidence(io->Reply(2, "ABc0")));
    EXPECT_EQ(module->ReadGid1Records(*session), "ABc0");
    ASSERT_TRUE(module->LoadGid1(*session));
    ASSERT_TRUE(module->AcceptGid1IoEvidence(io->Reply(3, kGid1Metadata)));
    auto failure = io->Reply(4, "");
    failure.simEffect_ = SimEffectKnowledge::ConfirmedNotApplied;
    failure.simLegacyWaitSucceeded_ = false;
    EXPECT_TRUE(module->AcceptGid1IoEvidence(failure));
    EXPECT_FALSE(module->AcceptGid1IoEvidence(failure));
    EXPECT_FALSE(module->ReadGid1Records(*session));
    EXPECT_FALSE(module->FindBinding({1}));
    EXPECT_EQ(fixture.simStore_->simWrites_, 0u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Iccid.PreIdentityApplicationReadsRawEfAndDiscoversOneAccount
// business: ICCID 会话、加载与账户发现 / Pre Identity Application Reads Raw Ef And Discovers One Account
// preconditions: 只观察卡应用，不提供可信 ICCID；交付两阶段 EF 响应
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveCardApplication
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveCardApplication → SimCardObservationRuntime::ObserveCardApplication → SimSessionRegistry::PublishApplicationSession ⇢ 后续输入/回执：SimModule::LoadIccid → SimEfRecordsRuntime::Load → SimLoadSession::AddMember → SimEfRecordsRuntime::Submit → SimCardCommandTransport::Submit → SimModule::AcceptIccidIoEvidence → SimModule::AcceptEfEvidence → SimCardCommandTransport::AcceptEvidence → SimEfRecordsRuntime::AcceptRead → DecodeIccid → SimCardObservationRuntime::PublishRecordIdentity → SimLoadSession::TryConsumeRead → SimTopologyService::RegisterCardDiscoveryObservation → SimSessionRegistry::PublishVerifiedSession → SimTopologyService::DiscoverAccount
// test_doubles: FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore
// assertions: 校验 GET RESPONSE/READ BINARY 的原请求关联、解码 ICCID、生产 Records 与 Binding、一次 Store 写入
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveCardApplication | card/records/ef_records_runtime.cpp#SimEfRecordsRuntime::Load | card/records/load_session.cpp#SimLoadSession::AddMember | card/records/ef_records_runtime.cpp#SimEfRecordsRuntime::AcceptRead | card/records/load_session.cpp#SimLoadSession::TryConsumeRead
// coverage_boundary: 真实 ICCID EF 传输、外部卡状态源和 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Iccid, PreIdentityApplicationReadsRawEfAndDiscoversOneAccount)
{
    IccidRecordsTestFixture fixture;
    auto &module = fixture.simLive_.simModule_;
    const auto session = module->ObserveCardApplication({{1}, "USIM"}, 1);
    ASSERT_TRUE(session);
    ASSERT_FALSE(module->FindBinding({1}));
    const auto request = module->LoadIccid(*session);
    ASSERT_TRUE(request);
    ASSERT_EQ(fixture.simIo_->simCommands_.size(), 1u);
    const auto [getTicket, getCommand] = fixture.simIo_->simCommands_.front();
    EXPECT_EQ(getTicket.simStep_.simRequest_, *request);
    EXPECT_EQ(getTicket.simSession_, *session);
    EXPECT_EQ(getCommand.simCode_, SimEfIoCommand::Code::GetResponse);
    EXPECT_EQ(getCommand.simFileId_, 0x2fe2);
    EXPECT_EQ(getCommand.simPath_, "3F00");
    EXPECT_EQ(getCommand.simRequestedBytes_, 15);

    const auto metadata = fixture.simIo_->Reply(0, kIccidMetadata);
    ASSERT_TRUE(module->AcceptIccidIoEvidence(metadata));
    ASSERT_EQ(fixture.simIo_->simCommands_.size(), 2u);
    const auto [readTicket, readCommand] = fixture.simIo_->simCommands_.back();
    EXPECT_EQ(readTicket.simStep_.simRequest_, *request);
    EXPECT_NE(readTicket.simFence_, getTicket.simFence_);
    EXPECT_EQ(readCommand.simCode_, SimEfIoCommand::Code::ReadBinary);
    EXPECT_EQ(readCommand.simRequestedBytes_, 10);
    EXPECT_FALSE(module->ReadIccidRecords(*session));
    EXPECT_FALSE(module->AcceptIccidIoEvidence(metadata));

    const auto reply = fixture.simIo_->Reply(1, kFirstRawIccid);
    ASSERT_TRUE(module->AcceptIccidIoEvidence(reply));
    ASSERT_FALSE(module->AcceptIccidIoEvidence(reply));
    const auto record = module->ReadIccidRecords(*session);
    ASSERT_TRUE(record);
    EXPECT_EQ(record->simFull_, "8900000000000000001F");
    EXPECT_EQ(record->simDecimal_, "8900000000000000001");
    const auto binding = module->FindBinding({1});
    ASSERT_TRUE(binding);
    EXPECT_EQ(binding->simSubscription_, SimSubscriptionId {41});
    EXPECT_EQ(fixture.simLive_.simStore_->simRows_.count(record->simFull_), 1u);
    EXPECT_EQ(fixture.simLive_.simStore_->simWrites_, 1u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Iccid.InlineRepliesRetainEachOriginalIoStep
// business: ICCID 会话、加载与账户发现 / Inline Replies Retain Each Original Io Step
// preconditions: 受控应用代次及 EF 命令证据
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveCardApplication
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveCardApplication → SimCardObservationRuntime::ObserveCardApplication → SimSessionRegistry::PublishApplicationSession ⇢ 后续输入/回执：SimModule::LoadIccid → SimEfRecordsRuntime::Load → SimLoadSession::AddMember → SimEfRecordsRuntime::Submit → SimCardCommandTransport::Submit → SimModule::AcceptIccidIoEvidence → SimModule::AcceptEfEvidence → SimCardCommandTransport::AcceptEvidence → SimEfRecordsRuntime::AcceptRead → DecodeIccid → SimCardObservationRuntime::PublishRecordIdentity → SimLoadSession::TryConsumeRead
// test_doubles: FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore
// assertions: EXPECT_EQ(fixture.simIo_->simCommands_[1].first.step.request, *request) | EXPECT_TRUE(module->ReadIccidRecords(*session)) | EXPECT_EQ(fixture.simLive_.simStore_->simWrites_, 1u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveCardApplication
// coverage_boundary: 真实 ICCID EF 传输、外部卡状态源和 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Iccid, InlineRepliesRetainEachOriginalIoStep)
{
    IccidRecordsTestFixture fixture;
    auto &module = fixture.simLive_.simModule_;
    const auto session = module->ObserveCardApplication({{1}, "SIM"}, 1);
    ASSERT_TRUE(session);
    fixture.simIo_->simReplyInline_ = [&](const SimCardCommandEvidence &reply) {
        EXPECT_TRUE(module->AcceptIccidIoEvidence(reply));
    };
    const auto request = module->LoadIccid(*session);
    ASSERT_TRUE(request);
    ASSERT_EQ(fixture.simIo_->simCommands_.size(), 2u);
    EXPECT_EQ(fixture.simIo_->simCommands_[0].first.simStep_.simRequest_, *request);
    EXPECT_EQ(fixture.simIo_->simCommands_[1].first.simStep_.simRequest_, *request);
    EXPECT_TRUE(module->ReadIccidRecords(*session));
    EXPECT_EQ(fixture.simLive_.simStore_->simWrites_, 1u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Iccid.FailedAndMalformedRepliesCannotCreateBinding
// business: ICCID 会话、加载与账户发现 / Failed And Malformed Replies Cannot Create Binding
// preconditions: 受控应用代次及 EF 命令证据
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveCardApplication
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveCardApplication → SimCardObservationRuntime::ObserveCardApplication → SimSessionRegistry::PublishApplicationSession ⇢ 后续输入/回执：SimModule::LoadIccid → SimEfRecordsRuntime::Load → SimLoadSession::AddMember → SimEfRecordsRuntime::Submit → SimCardCommandTransport::Submit → SimModule::AcceptIccidIoEvidence → SimModule::AcceptEfEvidence → SimCardCommandTransport::AcceptEvidence → SimEfRecordsRuntime::AcceptRead → SimLoadSession::TryConsumeRead
// test_doubles: FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore
// assertions: EXPECT_FALSE(module->ReadIccidRecords(*session)) | EXPECT_FALSE(module->FindBinding({1})) | EXPECT_EQ(fixture.simLive_.simStore_->simWrites_, 0u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveCardApplication
// coverage_boundary: 真实 ICCID EF 传输、外部卡状态源和 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Iccid, FailedAndMalformedRepliesCannotCreateBinding)
{
    IccidRecordsTestFixture fixture;
    auto &module = fixture.simLive_.simModule_;
    const auto session = module->ObserveCardApplication({{1}, "USIM"}, 1);
    ASSERT_TRUE(session);

    ASSERT_TRUE(module->LoadIccid(*session));
    auto failed = fixture.simIo_->Reply(0, kIccidMetadata);
    failed.simEffect_ = SimEffectKnowledge::ConfirmedNotApplied;
    failed.simLegacyWaitSucceeded_ = false;
    EXPECT_TRUE(module->AcceptIccidIoEvidence(failed));
    EXPECT_FALSE(module->AcceptIccidIoEvidence(fixture.simIo_->Reply(0, kIccidMetadata)));
    ASSERT_EQ(fixture.simIo_->simCommands_.size(), 1u);

    ASSERT_TRUE(module->LoadIccid(*session));
    ASSERT_TRUE(module->AcceptIccidIoEvidence(fixture.simIo_->Reply(1, kIccidMetadata)));
    EXPECT_TRUE(module->AcceptIccidIoEvidence(fixture.simIo_->Reply(2, "980")));
    EXPECT_FALSE(module->ReadIccidRecords(*session));

    ASSERT_TRUE(module->LoadIccid(*session));
    ASSERT_TRUE(module->AcceptIccidIoEvidence(fixture.simIo_->Reply(3, kIccidMetadata)));
    EXPECT_TRUE(module->AcceptIccidIoEvidence(fixture.simIo_->Reply(4, std::string(20, 'F'))));
    EXPECT_FALSE(module->ReadIccidRecords(*session));
    EXPECT_FALSE(module->FindBinding({1}));
    EXPECT_EQ(fixture.simLive_.simStore_->simWrites_, 0u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Iccid.RefreshRejectsOldReadAndLeavesNeighbourRunning
// business: ICCID 会话、加载与账户发现 / Refresh Rejects Old Read And Leaves Neighbour Running
// preconditions: 两个独立卡应用会话各接收 GET RESPONSE，刷新槽 1 后交付原 READ BINARY
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveCardApplication
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveCardApplication → SimCardObservationRuntime::ObserveCardApplication → SimSessionRegistry::PublishApplicationSession ⇢ 后续输入/回执：SimModule::LoadIccid → SimEfRecordsRuntime::Load → SimLoadSession::AddMember → SimEfRecordsRuntime::Submit → SimCardCommandTransport::Submit ⇢ 刷新使用 SimModule::RefreshIccid → SimEfRecordsRuntime::Refresh → SimLoadSession::InvalidateAffectedReadMembers ⇢ 原/邻槽/重载回执：SimModule::AcceptIccidIoEvidence → SimModule::AcceptEfEvidence → SimCardCommandTransport::AcceptEvidence → SimEfRecordsRuntime::AcceptRead → DecodeIccid → SimCardObservationRuntime::PublishRecordIdentity → SimLoadSession::TryConsumeRead → SimTopologyService::RegisterCardDiscoveryObservation → SimSessionRegistry::PublishVerifiedSession → SimTopologyService::DiscoverAccount
// test_doubles: FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore
// assertions: 旧回执不发布 Records/Binding，邻槽完成，槽 1 重载后建立 Binding，Store 共写两次，Drain 完成
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveCardApplication | card/records/ef_records_runtime.cpp#SimEfRecordsRuntime::Load | card/records/load_session.cpp#SimLoadSession::AddMember | card/records/ef_records_runtime.cpp#SimEfRecordsRuntime::AcceptRead | card/records/load_session.cpp#SimLoadSession::TryConsumeRead
// coverage_boundary: 真实 ICCID EF 传输、外部卡状态源和 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Iccid, RefreshRejectsOldReadAndLeavesNeighbourRunning)
{
    IccidRecordsTestFixture fixture;
    auto &module = fixture.simLive_.simModule_;
    const auto old = module->ObserveCardApplication({{1}, "USIM"}, 1);
    const auto peer = module->ObserveCardApplication({{0}, "SIM"}, 1);
    ASSERT_TRUE(old && peer);
    fixture.simLive_.simStore_->simProduceStore_ = [](const auto &plan) {
        return Stored({plan.simAccountFields_.simLegacyPosition_.simLegacySlotId_ == 0 ? 40 : 41});
    };
    ASSERT_TRUE(module->LoadIccid(*old));
    ASSERT_TRUE(module->AcceptIccidIoEvidence(fixture.simIo_->Reply(0, kIccidMetadata)));
    ASSERT_TRUE(module->LoadIccid(*peer));
    ASSERT_TRUE(module->AcceptIccidIoEvidence(fixture.simIo_->Reply(2, kIccidMetadata)));
    ASSERT_TRUE(module->RefreshIccid(*old));

    ASSERT_TRUE(module->AcceptIccidIoEvidence(fixture.simIo_->Reply(1, kFirstRawIccid)));
    EXPECT_FALSE(module->ReadIccidRecords(*old));
    EXPECT_FALSE(module->FindBinding({1}));
    ASSERT_TRUE(module->AcceptIccidIoEvidence(fixture.simIo_->Reply(3, "980000000000000000F2")));
    ASSERT_TRUE(module->ReadIccidRecords(*peer));
    EXPECT_EQ(module->ReadIccidRecords(*peer)->simDecimal_, "8900000000000000002");

    ASSERT_TRUE(module->LoadIccid(*old));
    ASSERT_TRUE(module->AcceptIccidIoEvidence(fixture.simIo_->Reply(4, kIccidMetadata)));
    ASSERT_TRUE(module->AcceptIccidIoEvidence(fixture.simIo_->Reply(5, kFirstRawIccid)));
    EXPECT_TRUE(module->FindBinding({1}));
    EXPECT_EQ(fixture.simLive_.simStore_->simWrites_, 2u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Iccid.RefreshAfterGetResponseHandoffPreventsOldReadBinary
// business: ICCID 会话、加载与账户发现 / Refresh After Get Response Handoff Prevents Old Read Binary
// preconditions: 受控应用代次及 EF 命令证据
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveCardApplication
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveCardApplication → SimCardObservationRuntime::ObserveCardApplication → SimSessionRegistry::PublishApplicationSession ⇢ 后续输入/回执：SimModule::LoadIccid → SimEfRecordsRuntime::Load → SimLoadSession::AddMember → SimEfRecordsRuntime::Submit → SimCardCommandTransport::Submit → SimModule::AcceptIccidIoEvidence → SimModule::AcceptEfEvidence → SimCardCommandTransport::AcceptEvidence
// test_doubles: FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore
// assertions: EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Available) | EXPECT_FALSE(module->ReadIccidRecords(*session)) | EXPECT_EQ(fixture.simLive_.simStore_->simWrites_, 0u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveCardApplication
// coverage_boundary: 真实 ICCID EF 传输、外部卡状态源和 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Iccid, RefreshAfterGetResponseHandoffPreventsOldReadBinary)
{
    IccidRecordsTestFixture fixture;
    auto &module = fixture.simLive_.simModule_;
    const auto session = module->ObserveCardApplication({{1}, "USIM"}, 1);
    ASSERT_TRUE(session);
    ASSERT_TRUE(module->LoadIccid(*session));
    ASSERT_TRUE(module->RefreshIccid(*session));
    ASSERT_TRUE(module->AcceptIccidIoEvidence(fixture.simIo_->Reply(0, kIccidMetadata)));
    EXPECT_EQ(fixture.simIo_->simCommands_.size(), 1u);
    EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Available);
    EXPECT_FALSE(module->ReadIccidRecords(*session));
    EXPECT_EQ(fixture.simLive_.simStore_->simWrites_, 0u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Iccid.RefreshRevokesOriginalProviderMatchBeforeItsWrite
// business: ICCID 会话、加载与账户发现 / Refresh Revokes Original Provider Match Before Its Write
// preconditions: 受控应用代次及 EF 命令证据
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveCardApplication
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveCardApplication → SimCardObservationRuntime::ObserveCardApplication → SimSessionRegistry::PublishApplicationSession ⇢ 后续输入/回执：SimModule::LoadIccid → SimEfRecordsRuntime::Load → SimLoadSession::AddMember → SimEfRecordsRuntime::Submit → SimCardCommandTransport::Submit → SimModule::AcceptIccidIoEvidence → SimModule::AcceptEfEvidence → SimCardCommandTransport::AcceptEvidence → SimEfRecordsRuntime::AcceptRead → DecodeIccid → SimCardObservationRuntime::PublishRecordIdentity → SimLoadSession::TryConsumeRead
// test_doubles: FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore
// assertions: EXPECT_EQ(fixture.simLive_.simStore_->simWrites_, 0u) | EXPECT_TRUE(module->FindBinding({1})) | EXPECT_EQ(fixture.simLive_.simStore_->simWrites_, 1u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveCardApplication
// coverage_boundary: 真实 ICCID EF 传输、外部卡状态源和 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Iccid, RefreshRevokesOriginalProviderMatchBeforeItsWrite)
{
    IccidRecordsTestFixture fixture;
    auto &module = fixture.simLive_.simModule_;
    const auto session = module->ObserveCardApplication({{1}, "USIM"}, 1);
    ASSERT_TRUE(session);
    fixture.simLive_.simStore_->simBeforeMatchReturn_ = [&](SimDiscoveryCallRef) {
        EXPECT_TRUE(module->RefreshIccid(*session));
    };

    ASSERT_TRUE(module->LoadIccid(*session));
    ASSERT_TRUE(module->AcceptIccidIoEvidence(fixture.simIo_->Reply(0, kIccidMetadata)));
    ASSERT_TRUE(module->AcceptIccidIoEvidence(fixture.simIo_->Reply(1, kFirstRawIccid)));
    EXPECT_FALSE(module->ReadIccidRecords(*session));
    EXPECT_FALSE(module->FindBinding({1}));
    EXPECT_EQ(fixture.simLive_.simStore_->simWrites_, 0u);

    fixture.simLive_.simStore_->simBeforeMatchReturn_ = {};
    ASSERT_TRUE(module->LoadIccid(*session));
    ASSERT_TRUE(module->AcceptIccidIoEvidence(fixture.simIo_->Reply(2, kIccidMetadata)));
    ASSERT_TRUE(module->AcceptIccidIoEvidence(fixture.simIo_->Reply(3, kFirstRawIccid)));
    EXPECT_TRUE(module->FindBinding({1}));
    EXPECT_EQ(fixture.simLive_.simStore_->simWrites_, 1u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Iccid.FreshReadCanDiscoverAfterPriorMatchReleasesSameIdentity
// business: ICCID 会话、加载与账户发现 / Fresh Read Can Discover After Prior Match Releases Same Identity
// preconditions: 受控应用代次及 EF 命令证据
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveCardApplication
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveCardApplication → SimCardObservationRuntime::ObserveCardApplication → SimSessionRegistry::PublishApplicationSession ⇢ 后续输入/回执：SimModule::LoadIccid → SimEfRecordsRuntime::Load → SimLoadSession::AddMember → SimEfRecordsRuntime::Submit → SimCardCommandTransport::Submit → SimModule::AcceptIccidIoEvidence → SimModule::AcceptEfEvidence → SimCardCommandTransport::AcceptEvidence → SimEfRecordsRuntime::AcceptRead → DecodeIccid → SimCardObservationRuntime::PublishRecordIdentity → SimLoadSession::TryConsumeRead
// test_doubles: FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore
// assertions: EXPECT_FALSE(module->FindBinding({1})) | EXPECT_TRUE(module->FindBinding({1})) | EXPECT_EQ(fixture.simLive_.simStore_->simWrites_, 1u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveCardApplication
// coverage_boundary: 真实 ICCID EF 传输、外部卡状态源和 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Iccid, FreshReadCanDiscoverAfterPriorMatchReleasesSameIdentity)
{
    IccidRecordsTestFixture fixture;
    auto &module = fixture.simLive_.simModule_;
    const auto session = module->ObserveCardApplication({{1}, "USIM"}, 1);
    ASSERT_TRUE(session);
    bool reloadedDuringMatch = false;
    fixture.simLive_.simStore_->simBeforeMatchReturn_ = [&](SimDiscoveryCallRef) {
        if (reloadedDuringMatch) { return; }
        reloadedDuringMatch = true;
        ASSERT_TRUE(module->RefreshIccid(*session));
        ASSERT_TRUE(module->LoadIccid(*session));
        ASSERT_TRUE(module->AcceptIccidIoEvidence(fixture.simIo_->Reply(2, kIccidMetadata)));
        ASSERT_TRUE(module->AcceptIccidIoEvidence(fixture.simIo_->Reply(3, kFirstRawIccid)));
        EXPECT_FALSE(module->FindBinding({1}));
    };

    ASSERT_TRUE(module->LoadIccid(*session));
    ASSERT_TRUE(module->AcceptIccidIoEvidence(fixture.simIo_->Reply(0, kIccidMetadata)));
    ASSERT_TRUE(module->AcceptIccidIoEvidence(fixture.simIo_->Reply(1, kFirstRawIccid)));
    EXPECT_TRUE(reloadedDuringMatch);
    EXPECT_FALSE(module->FindBinding({1}));

    fixture.simLive_.simStore_->simBeforeMatchReturn_ = {};
    ASSERT_TRUE(module->LoadIccid(*session));
    ASSERT_TRUE(module->AcceptIccidIoEvidence(fixture.simIo_->Reply(4, kIccidMetadata)));
    ASSERT_TRUE(module->AcceptIccidIoEvidence(fixture.simIo_->Reply(5, kFirstRawIccid)));
    EXPECT_TRUE(module->FindBinding({1}));
    EXPECT_EQ(fixture.simLive_.simStore_->simWrites_, 1u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Iccid.PaddedEfRetainsIdentityAlreadyReadFromCardState
// business: ICCID 会话、加载与账户发现 / Padded Ef Retains Identity Already Read From Card State
// preconditions: 受控应用代次及 EF 命令证据
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveVerifiedCard
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimSessionRegistry::PublishVerifiedSession → SimTopologyService::DiscoverAccount → SimAssignmentService::PrepareAccountRoleFragment → SimTopologyService::ContinueDiscovery ⇢ 后续输入/回执：SimModule::LoadIccid → SimEfRecordsRuntime::Load → SimLoadSession::AddMember → SimEfRecordsRuntime::Submit → SimCardCommandTransport::Submit → SimModule::AcceptIccidIoEvidence → SimModule::AcceptEfEvidence → SimCardCommandTransport::AcceptEvidence → SimEfRecordsRuntime::AcceptRead → DecodeIccid → SimCardObservationRuntime::PublishRecordIdentity → SimLoadSession::TryConsumeRead
// test_doubles: FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore
// assertions: EXPECT_EQ(module->FindBinding({1})->subscription, bound->subscription) | EXPECT_EQ(module->FindBinding({1})->bindingRevision, bound->bindingRevision) | EXPECT_EQ(fixture.simLive_.simStore_->simWrites_, 1u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveVerifiedCard
// coverage_boundary: 真实 ICCID EF 传输、外部卡状态源和 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Iccid, PaddedEfRetainsIdentityAlreadyReadFromCardState)
{
    IccidRecordsTestFixture fixture;
    auto &module = fixture.simLive_.simModule_;
    const auto session = module->ObserveVerifiedCard({{1}, "USIM"}, 1, kRaw1);
    ASSERT_TRUE(session);
    const auto bound = module->FindBinding({1});
    ASSERT_TRUE(bound);
    ASSERT_TRUE(module->LoadIccid(*session));
    ASSERT_TRUE(module->AcceptIccidIoEvidence(fixture.simIo_->Reply(0, kIccidMetadata)));
    ASSERT_TRUE(module->AcceptIccidIoEvidence(fixture.simIo_->Reply(1, kFirstRawIccid)));
    const auto records = module->ReadIccidRecords(*session);
    ASSERT_TRUE(records);
    EXPECT_EQ(records->simFull_, "8900000000000000001F");
    EXPECT_EQ(records->simDecimal_, kRaw1);
    EXPECT_EQ(module->FindBinding({1})->simSubscription_, bound->simSubscription_);
    EXPECT_EQ(module->FindBinding({1})->simBindingRevision_, bound->simBindingRevision_);
    EXPECT_EQ(fixture.simLive_.simStore_->simWrites_, 1u);
    EXPECT_EQ(fixture.simLive_.simStore_->simRows_.count(kRaw1), 1u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Iccid.ConflictingIdentityInOneApplicationCannotReplaceRecordsOrBinding
// business: ICCID 会话、加载与账户发现 / Conflicting Identity In One Application Cannot Replace Records Or Binding
// preconditions: 受控应用代次及 EF 命令证据
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveCardApplication
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveCardApplication → SimCardObservationRuntime::ObserveCardApplication → SimSessionRegistry::PublishApplicationSession ⇢ 后续输入/回执：SimModule::LoadIccid → SimEfRecordsRuntime::Load → SimLoadSession::AddMember → SimEfRecordsRuntime::Submit → SimCardCommandTransport::Submit → SimModule::AcceptIccidIoEvidence → SimModule::AcceptEfEvidence → SimCardCommandTransport::AcceptEvidence → SimEfRecordsRuntime::AcceptRead → DecodeIccid → SimCardObservationRuntime::PublishRecordIdentity → SimLoadSession::TryConsumeRead
// test_doubles: FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore
// assertions: EXPECT_EQ(module->FindBinding({1})->subscription, bound->subscription) | EXPECT_EQ(module->FindBinding({1})->bindingRevision, bound->bindingRevision) | EXPECT_EQ(fixture.simLive_.simStore_->simWrites_, 1u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveCardApplication
// coverage_boundary: 真实 ICCID EF 传输、外部卡状态源和 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Iccid, ConflictingIdentityInOneApplicationCannotReplaceRecordsOrBinding)
{
    IccidRecordsTestFixture fixture;
    auto &module = fixture.simLive_.simModule_;
    const auto session = module->ObserveCardApplication({{1}, "USIM"}, 1);
    ASSERT_TRUE(session);
    ASSERT_TRUE(module->LoadIccid(*session));
    ASSERT_TRUE(module->AcceptIccidIoEvidence(fixture.simIo_->Reply(0, kIccidMetadata)));
    ASSERT_TRUE(module->AcceptIccidIoEvidence(fixture.simIo_->Reply(1, kFirstRawIccid)));
    const auto bound = module->FindBinding({1});
    ASSERT_TRUE(bound);
    ASSERT_TRUE(module->RefreshIccid(*session));

    ASSERT_TRUE(module->LoadIccid(*session));
    ASSERT_TRUE(module->AcceptIccidIoEvidence(fixture.simIo_->Reply(2, kIccidMetadata)));
    ASSERT_TRUE(module->AcceptIccidIoEvidence(fixture.simIo_->Reply(3, "980000000000000000F2")));
    EXPECT_FALSE(module->ReadIccidRecords(*session));
    ASSERT_TRUE(module->FindBinding({1}));
    EXPECT_EQ(module->FindBinding({1})->simSubscription_, bound->simSubscription_);
    EXPECT_EQ(module->FindBinding({1})->simBindingRevision_, bound->simBindingRevision_);
    EXPECT_EQ(fixture.simLive_.simStore_->simWrites_, 1u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Iccid.ContradictoryEarlyReplyKeepsOriginalDeviceResponsibility
// business: ICCID 会话、加载与账户发现 / Contradictory Early Reply Keeps Original Device Responsibility
// preconditions: 受控应用代次及 EF 命令证据
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveCardApplication
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveCardApplication → SimCardObservationRuntime::ObserveCardApplication → SimSessionRegistry::PublishApplicationSession ⇢ 后续输入/回执：SimModule::LoadIccid → SimEfRecordsRuntime::Load → SimLoadSession::AddMember → SimEfRecordsRuntime::Submit → SimCardCommandTransport::Submit → SimModule::AcceptIccidIoEvidence → SimModule::AcceptEfEvidence → SimCardCommandTransport::AcceptEvidence
// test_doubles: FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore
// assertions: EXPECT_EQ(fixture.simIo_->simCommands_.size(), 1u) | EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Quarantined)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveCardApplication
// coverage_boundary: 真实 ICCID EF 传输、外部卡状态源和 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Iccid, ContradictoryEarlyReplyKeepsOriginalDeviceResponsibility)
{
    IccidRecordsTestFixture fixture;
    auto &module = fixture.simLive_.simModule_;
    const auto session = module->ObserveCardApplication({{1}, "USIM"}, 1);
    ASSERT_TRUE(session);
    fixture.simIo_->simHandoffAccepted_ = false;
    fixture.simIo_->simReplyInline_ = [&](const SimCardCommandEvidence &reply) {
        EXPECT_TRUE(module->AcceptIccidIoEvidence(reply));
    };

    ASSERT_TRUE(module->LoadIccid(*session));
    EXPECT_EQ(fixture.simIo_->simCommands_.size(), 1u);
    EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Quarantined);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::DeviceEffectsUnresolved);
    auto proof = fixture.simIo_->Reply(0, kIccidMetadata);
    proof.simCurrentStateVerified_ = true;
    EXPECT_TRUE(module->AcceptIccidIoEvidence(proof));
    EXPECT_EQ(fixture.simIo_->simCommands_.size(), 1u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Iccid.ReplacedApplicationCannotPublishOldIdentity
// business: ICCID 会话、加载与账户发现 / Replaced Application Cannot Publish Old Identity
// preconditions: 受控应用代次及 EF 命令证据
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveCardApplication
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveCardApplication → SimCardObservationRuntime::ObserveCardApplication → SimSessionRegistry::PublishApplicationSession ⇢ 后续输入/回执：SimModule::LoadIccid → SimEfRecordsRuntime::Load → SimLoadSession::AddMember → SimEfRecordsRuntime::Submit → SimCardCommandTransport::Submit → SimModule::AcceptIccidIoEvidence → SimModule::AcceptEfEvidence → SimCardCommandTransport::AcceptEvidence → SimEfRecordsRuntime::AcceptRead → DecodeIccid → SimCardObservationRuntime::PublishRecordIdentity → SimLoadSession::TryConsumeRead
// test_doubles: FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore
// assertions: EXPECT_EQ(module->ReadIccidRecords(*replaced)->decimal, "8900000000000000002") | EXPECT_TRUE(module->FindBinding({1})) | EXPECT_EQ(fixture.simLive_.simStore_->simWrites_, 1u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveCardApplication
// coverage_boundary: 真实 ICCID EF 传输、外部卡状态源和 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Iccid, ReplacedApplicationCannotPublishOldIdentity)
{
    IccidRecordsTestFixture fixture;
    auto &module = fixture.simLive_.simModule_;
    const auto original = module->ObserveCardApplication({{1}, "USIM"}, 1);
    ASSERT_TRUE(original);
    ASSERT_TRUE(module->LoadIccid(*original));
    ASSERT_TRUE(module->AcceptIccidIoEvidence(fixture.simIo_->Reply(0, kIccidMetadata)));
    const auto replaced = module->ObserveCardApplication({{1}, "USIM"}, 2);
    ASSERT_TRUE(replaced);

    ASSERT_TRUE(module->AcceptIccidIoEvidence(fixture.simIo_->Reply(1, kFirstRawIccid)));
    EXPECT_FALSE(module->ReadIccidRecords(*original));
    EXPECT_FALSE(module->ReadIccidRecords(*replaced));
    EXPECT_FALSE(module->FindBinding({1}));
    EXPECT_EQ(fixture.simLive_.simStore_->simWrites_, 0u);

    ASSERT_TRUE(module->LoadIccid(*replaced));
    ASSERT_TRUE(module->AcceptIccidIoEvidence(fixture.simIo_->Reply(2, kIccidMetadata)));
    ASSERT_TRUE(module->AcceptIccidIoEvidence(fixture.simIo_->Reply(3, "980000000000000000F2")));
    ASSERT_TRUE(module->ReadIccidRecords(*replaced));
    EXPECT_EQ(module->ReadIccidRecords(*replaced)->simDecimal_, "8900000000000000002");
    EXPECT_TRUE(module->FindBinding({1}));
    EXPECT_EQ(fixture.simLive_.simStore_->simWrites_, 1u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Iccid.LateProofAfterUnknownReadClosesResourceWithoutPublishing
// business: ICCID 会话、加载与账户发现 / Late Proof After Unknown Read Closes Resource Without Publishing
// preconditions: 受控应用代次及 EF 命令证据
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveCardApplication
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveCardApplication → SimCardObservationRuntime::ObserveCardApplication → SimSessionRegistry::PublishApplicationSession ⇢ 后续输入/回执：SimModule::LoadIccid → SimEfRecordsRuntime::Load → SimLoadSession::AddMember → SimEfRecordsRuntime::Submit → SimCardCommandTransport::Submit → SimModule::AcceptIccidIoEvidence → SimModule::AcceptEfEvidence → SimCardCommandTransport::AcceptEvidence → SimEfRecordsRuntime::AcceptRead → SimLoadSession::TryConsumeRead
// test_doubles: FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore
// assertions: EXPECT_FALSE(module->ReadIccidRecords(*session)) | EXPECT_FALSE(module->FindBinding({1})) | EXPECT_EQ(fixture.simLive_.simStore_->simWrites_, 0u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveCardApplication
// coverage_boundary: 真实 ICCID EF 传输、外部卡状态源和 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Iccid, LateProofAfterUnknownReadClosesResourceWithoutPublishing)
{
    IccidRecordsTestFixture fixture;
    auto &module = fixture.simLive_.simModule_;
    const auto session = module->ObserveCardApplication({{1}, "USIM"}, 1);
    ASSERT_TRUE(session);
    ASSERT_TRUE(module->LoadIccid(*session));
    ASSERT_TRUE(module->AcceptIccidIoEvidence(fixture.simIo_->Reply(0, kIccidMetadata)));
    auto early = fixture.simIo_->Reply(1, "");
    early.simEffect_ = SimEffectKnowledge::Unknown;
    early.simCommandEnded_ = false;
    early.simResourceReusable_ = false;
    early.simLegacyWaitSucceeded_ = false;
    ASSERT_TRUE(module->AcceptIccidIoEvidence(early));
    EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Quarantined);
    EXPECT_FALSE(module->ReadIccidRecords(*session));
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::DeviceEffectsUnresolved);

    auto late = fixture.simIo_->Reply(1, kFirstRawIccid);
    EXPECT_FALSE(module->AcceptIccidIoEvidence(late));
    late.simCurrentStateVerified_ = true;
    EXPECT_TRUE(module->AcceptIccidIoEvidence(late));
    EXPECT_FALSE(module->FindBinding({1}));
    EXPECT_EQ(fixture.simLive_.simStore_->simWrites_, 0u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Iccid.StopRetainsOriginalGetResponseAndRejectsContinuation
// business: ICCID 会话、加载与账户发现 / Stop Retains Original Get Response And Rejects Continuation
// preconditions: 受控应用代次及 EF 命令证据
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveCardApplication
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveCardApplication → SimCardObservationRuntime::ObserveCardApplication → SimSessionRegistry::PublishApplicationSession ⇢ 后续输入/回执：SimModule::LoadIccid → SimEfRecordsRuntime::Load → SimLoadSession::AddMember → SimEfRecordsRuntime::Submit → SimCardCommandTransport::Submit → SimModule::AcceptIccidIoEvidence → SimModule::AcceptEfEvidence → SimCardCommandTransport::AcceptEvidence
// test_doubles: FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore
// assertions: EXPECT_EQ(fixture.simIo_->simCommands_.size(), 1u) | EXPECT_EQ(fixture.simLive_.simStore_->simWrites_, 0u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveCardApplication
// coverage_boundary: 真实 ICCID EF 传输、外部卡状态源和 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Iccid, StopRetainsOriginalGetResponseAndRejectsContinuation)
{
    IccidRecordsTestFixture fixture;
    auto &module = fixture.simLive_.simModule_;
    const auto session = module->ObserveCardApplication({{1}, "USIM"}, 1);
    ASSERT_TRUE(session);
    ASSERT_TRUE(module->LoadIccid(*session));
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::DeviceEffectsUnresolved);
    EXPECT_FALSE(module->LoadIccid(*session));
    EXPECT_TRUE(module->AcceptIccidIoEvidence(fixture.simIo_->Reply(0, kIccidMetadata)));
    EXPECT_EQ(fixture.simIo_->simCommands_.size(), 1u);
    EXPECT_EQ(fixture.simLive_.simStore_->simWrites_, 0u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Discovery.LiveCardDiscoveryCreatesAccountAndBinding
// business: 账户发现及原回执核销 / Live Card Discovery Creates Account And Binding
// preconditions: 空账户图，槽 1 的 USIM 上传已确认 ICCID，Store 分配稀疏订阅 41
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveVerifiedCard
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimTopologyService::RegisterCardDiscoveryObservation → SimSessionRegistry::PublishVerifiedSession → SimTopologyService::DiscoverAccount → SimAssignmentService::PrepareAccountRoleFragment → SimTopologyService::ContinueDiscovery → SimAssignmentService::AcceptDiscoveredRoleProjection → SimBindingIndex::PrepareBinding → SimAccountRegistry::PublishDiscovery → SimBindingIndex::PublishBinding
// test_doubles: FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: Store 插入一次，生产当前/历史 Account 与 Binding 指向 41，角色回执完成，Drain 成功
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveVerifiedCard | account/topology_service.cpp#SimTopologyService::DiscoverAccount | account/topology_service.cpp#SimTopologyService::ContinueDiscovery
// coverage_boundary: EF 读卡、真实 Provider 与产品观察接线
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Discovery, LiveCardDiscoveryCreatesAccountAndBinding)
{
    LiveCardDiscoveryTestFixture f;
    ASSERT_FALSE(f.simModule_->FindBinding({1}));
    ASSERT_TRUE(f.simModule_->ObserveVerifiedCard({{1}, "USIM"}, 1, kRaw1));
    EXPECT_EQ(f.simStore_->simWrites_, 1u);
    EXPECT_EQ(f.simStore_->simRows_.at(kRaw1).simSubscription_.simLegacySimId_, 41);
    EXPECT_EQ(f.simStore_->simInserts_, 1u);
    ASSERT_TRUE(f.simModule_->ReadAccount({41}));
    ASSERT_TRUE(f.simModule_->ReadAccount({41}, SimAccountReadView::Historical));
    ASSERT_TRUE(f.simModule_->FindBinding({1}));
    EXPECT_EQ(f.simModule_->FindBinding({1})->simSubscription_.simLegacySimId_, 41);
    EXPECT_EQ(f.simModule_->PendingDiscoveryRoles(), 0u);
    const auto roles = f.simModule_->ReadConfirmedDiscoveryRoles({41});
    ASSERT_TRUE(roles);
    EXPECT_TRUE(roles->simCall_ == f.simStore_->simLastPlan_->simCall_);
    EXPECT_FALSE(roles->simStored_.simMainCardColumn_);
    EXPECT_FALSE(roles->simHistoricalOnly_);
    EXPECT_FALSE(f.simModule_->ReadDiscoveryReceipt(f.simStore_->simLastPlan_->simCall_));
    EXPECT_EQ(f.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Discovery.CompleteColumnEvidenceStillNeedsOriginalSubscriptionAfterStop
// business: 账户发现及原回执核销 / Complete Column Evidence Still Needs Original Subscription After Stop
// preconditions: 受控卡应用代次、可信 ICCID 和发现回执
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveVerifiedCard
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimSessionRegistry::PublishVerifiedSession → SimTopologyService::DiscoverAccount → SimAssignmentService::PrepareAccountRoleFragment → SimTopologyService::ContinueDiscovery ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain → SimModule::ReconcileDiscovery
// test_doubles: FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: ASSERT_TRUE(f.simModule_->FindBinding({1})) | EXPECT_EQ(f.simModule_->FindBinding({1})->subscription, SimSubscriptionId {41}) | EXPECT_EQ(f.store->simWrites_, 1u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveVerifiedCard
// coverage_boundary: EF 读卡、真实 Provider 与产品观察接线
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Discovery, CompleteColumnEvidenceStillNeedsOriginalSubscriptionAfterStop)
{
    LiveCardDiscoveryTestFixture f;
    f.simStore_->simStored_ = {0, {}, true, true, SimEffectKnowledge::ConfirmedApplied};
    ASSERT_TRUE(f.simModule_->ObserveVerifiedCard({{1}, "USIM"}, 1, kRaw1));
    ASSERT_TRUE(f.simStore_->simLastPlan_);
    const auto original = *f.simStore_->simLastPlan_;
    const auto receipt = f.simModule_->ReadDiscoveryReceipt(original.simCall_);
    ASSERT_TRUE(receipt);
    EXPECT_EQ(receipt->simApplied_, original.Columns());
    EXPECT_FALSE(f.simModule_->FindBinding({1}));
    EXPECT_EQ(f.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::BusinessEffectsUnresolved);

    f.simStore_->simOriginalEvidence_[original.simCall_.simAdmission_] = {0, SimSubscriptionId {41}, true, true,
        SimEffectKnowledge::ConfirmedApplied, SimDiscoveryWriteEvidence {original.simCall_, original.Columns(), 0}};
    EXPECT_TRUE(f.simModule_->ReconcileDiscovery(original.simCall_));
    ASSERT_TRUE(f.simModule_->FindBinding({1}));
    EXPECT_EQ(f.simModule_->FindBinding({1})->simSubscription_, SimSubscriptionId {41});
    EXPECT_EQ(f.simStore_->simWrites_, 1u);
    EXPECT_FALSE(f.simModule_->ReconcileDiscovery(original.simCall_));
    EXPECT_EQ(f.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Discovery.KnownCardReinsertKeepsIdentityAndRejectsDuplicateAndOldSource
// business: 账户发现及原回执核销 / Known Card Reinsert Keeps Identity And Rejects Duplicate And Old Source
// preconditions: 受控卡应用代次、可信 ICCID 和发现回执
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveVerifiedCard
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimSessionRegistry::PublishVerifiedSession → SimTopologyService::DiscoverAccount → SimAssignmentService::PrepareAccountRoleFragment → SimTopologyService::ContinueDiscovery ⇢ 后续输入/回执：SimModule::InvalidateVerifiedCard → SimModule::StopAcceptingAndDrain
// test_doubles: FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(f.simModule_->FindBinding({1})->subscription.legacySimId, 77) | EXPECT_EQ(f.store->simWrites_, 2u) | EXPECT_FALSE(f.store->simLastPlan_->roleFields.includeInStorage)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveVerifiedCard
// coverage_boundary: EF 读卡、真实 Provider 与产品观察接线
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Discovery, KnownCardReinsertKeepsIdentityAndRejectsDuplicateAndOldSource)
{
    LiveCardDiscoveryTestFixture f;
    f.simStore_->simRows_.emplace(kRaw1, SimAccountStorageRow {{77}, kRaw1, SimSlotId {1}, u"known", u"22", true, 3, {}});
    f.simStore_->simStored_.simAssignedSubscription_ = SimSubscriptionId {77};
    auto first = f.simModule_->ObserveVerifiedCard({{1}, "USIM"}, 1, kRaw1);
    ASSERT_TRUE(first);
    const auto old = f.simModule_->FindBinding({1});
    ASSERT_TRUE(old);
    EXPECT_TRUE(f.simModule_->ReadAccount({77})->simDisplayName_ == u"known");
    EXPECT_FALSE(f.simModule_->ObserveVerifiedCard({{1}, "USIM"}, 1, kRaw1));
    EXPECT_FALSE(f.simModule_->ObserveVerifiedCard({{1}, "ISIM"}, 1, "other-application"));
    EXPECT_TRUE(f.simModule_->InvalidateVerifiedCard({f.simModule_->Epoch(), {{1}, "ISIM"}, 1}));
    EXPECT_EQ(f.simModule_->FindBinding({1})->simBindingRevision_, old->simBindingRevision_);
    EXPECT_TRUE(f.simModule_->InvalidateVerifiedCard(*first));
    EXPECT_FALSE(f.simModule_->FindBinding({1}));
    EXPECT_TRUE(f.simModule_->ReadAccount({77}, SimAccountReadView::Historical));
    ASSERT_TRUE(f.simModule_->ObserveVerifiedCard({{1}, "USIM"}, 2, kRaw1));
    ASSERT_TRUE(f.simModule_->FindBinding({1}));
    EXPECT_EQ(f.simModule_->FindBinding({1})->simBindingRevision_, old->simBindingRevision_ + 2);
    EXPECT_FALSE(f.simModule_->InvalidateVerifiedCard(*first));
    EXPECT_EQ(f.simModule_->FindBinding({1})->simSubscription_.simLegacySimId_, 77);
    EXPECT_EQ(f.simStore_->simWrites_, 2u);
    EXPECT_EQ(f.simStore_->simInserts_, 0u);
    EXPECT_FALSE(f.simStore_->simLastPlan_->simRoleFields_.simIncludeInStorage_);
    EXPECT_EQ(f.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Discovery.WrongProofAndPartialEvidenceKeepOriginalUntilAllColumnsAreProven
// business: 账户发现及原回执核销 / Wrong Proof And Partial Evidence Keep Original Until All Columns Are Proven
// preconditions: 受控卡应用代次、可信 ICCID 和发现回执
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveVerifiedCard
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimSessionRegistry::PublishVerifiedSession → SimTopologyService::DiscoverAccount → SimAssignmentService::PrepareAccountRoleFragment → SimTopologyService::ContinueDiscovery ⇢ 后续输入/回执：SimModule::ReconcileDiscovery → SimModule::StopAcceptingAndDrain
// test_doubles: FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_FALSE(f.simModule_->ReadDiscoveryReceipt(original.call)) | EXPECT_EQ(f.store->simWrites_, 1u) | EXPECT_EQ(f.simModule_->PendingDiscoveryRoles(), 0u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveVerifiedCard
// coverage_boundary: EF 读卡、真实 Provider 与产品观察接线
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Discovery, WrongProofAndPartialEvidenceKeepOriginalUntilAllColumnsAreProven)
{
    LiveCardDiscoveryTestFixture f;
    f.simStore_->simStored_ = {-1, {}, false, true, SimEffectKnowledge::Unknown};
    ASSERT_TRUE(f.simModule_->ObserveVerifiedCard({{1}, "USIM"}, 1, kRaw1));
    const auto original = *f.simStore_->simLastPlan_;
    ASSERT_TRUE(f.simModule_->ReadDiscoveryReceipt(original.simCall_));
    EXPECT_EQ(f.simModule_->PendingDiscoveryRoles(), 1u);
    f.simStore_->simRows_.emplace(kRaw1, SimAccountStorageRow {{41}, kRaw1, SimSlotId {1}, u"", u"", true, {}, {}});
    EXPECT_FALSE(f.simModule_->ReconcileDiscovery(original.simCall_)); // Same-value row does not attribute.
    auto wrong = original.simCall_;
    ++wrong.simEpoch_[1];
    f.simStore_->simOriginalEvidence_[original.simCall_.simAdmission_] = {0, SimSubscriptionId {41}, true, true,
        SimEffectKnowledge::ConfirmedApplied, SimDiscoveryWriteEvidence {wrong, original.Columns(), 0}};
    EXPECT_FALSE(f.simModule_->ReconcileDiscovery(original.simCall_));
    f.simStore_->simOriginalEvidence_[original.simCall_.simAdmission_] = {0, SimSubscriptionId {41}, false, true,
        SimEffectKnowledge::Unknown, SimDiscoveryWriteEvidence {original.simCall_, DiscoveryIccid, 0}};
    EXPECT_FALSE(f.simModule_->ReconcileDiscovery(original.simCall_));
    ASSERT_TRUE(f.simModule_->ReadDiscoveryReceipt(original.simCall_));
    EXPECT_EQ(f.simModule_->ReadDiscoveryReceipt(original.simCall_)->simApplied_, DiscoveryIccid);
    EXPECT_FALSE(f.simModule_->ReadAccount({41}));
    EXPECT_FALSE(f.simModule_->FindBinding({1}));
    const auto remaining = static_cast<uint16_t>(original.Columns() & ~DiscoveryIccid);
    f.simStore_->simOriginalEvidence_[original.simCall_.simAdmission_] = {0, SimSubscriptionId {41}, true, true,
        SimEffectKnowledge::ConfirmedApplied, SimDiscoveryWriteEvidence {original.simCall_, remaining, 0}};
    EXPECT_TRUE(f.simModule_->ReconcileDiscovery(original.simCall_));
    ASSERT_TRUE(f.simModule_->FindBinding({1}));
    EXPECT_EQ(f.simModule_->FindBinding({1})->simBindingRevision_, 1u);
    EXPECT_TRUE(f.simModule_->ReadAccount({41}));
    EXPECT_FALSE(f.simModule_->ReadDiscoveryReceipt(original.simCall_));
    EXPECT_FALSE(f.simModule_->ReconcileDiscovery(original.simCall_));
    EXPECT_EQ(f.simStore_->simWrites_, 1u);
    EXPECT_EQ(f.simModule_->PendingDiscoveryRoles(), 0u);
    EXPECT_EQ(f.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Discovery.SameSlotOriginalsRecoverIndependentlyInBothResultOrders
// business: 账户发现及原回执核销 / Same Slot Originals Recover Independently In Both Result Orders
// preconditions: 受控卡应用代次、可信 ICCID 和发现回执
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveVerifiedCard
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimSessionRegistry::PublishVerifiedSession → SimTopologyService::DiscoverAccount → SimAssignmentService::PrepareAccountRoleFragment → SimTopologyService::ContinueDiscovery ⇢ 后续输入/回执：SimModule::InvalidateVerifiedCard → SimModule::StopAcceptingAndDrain → SimModule::ReconcileDiscovery
// test_doubles: FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_TRUE(oldRoles->call == first.call) | EXPECT_EQ(f.simModule_->PendingDiscoveryRoles(), 0u) | EXPECT_EQ(f.store->simWrites_, 2u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveVerifiedCard
// coverage_boundary: EF 读卡、真实 Provider 与产品观察接线
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Discovery, SameSlotOriginalsRecoverIndependentlyInBothResultOrders)
{
    for (const bool newerFirst : {false, true}) {
        LiveCardDiscoveryTestFixture f;
        f.simStore_->simStored_ = {-1, {}, false, true, SimEffectKnowledge::Unknown};
        const auto old = f.simModule_->ObserveVerifiedCard({{1}, "USIM"}, 1, kRaw0);
        ASSERT_TRUE(old);
        const auto first = *f.simStore_->simLastPlan_;
        ASSERT_TRUE(f.simModule_->ObserveVerifiedCard({{1}, "USIM"}, 2, kRaw1));
        const auto second = *f.simStore_->simLastPlan_;
        EXPECT_FALSE(first.simCall_ == second.simCall_);
        EXPECT_EQ(f.simModule_->PendingDiscoveryRoles(), 2u);
        EXPECT_FALSE(f.simModule_->InvalidateVerifiedCard(*old));
        EXPECT_EQ(f.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::BusinessEffectsUnresolved);
        EXPECT_FALSE(f.simModule_->ObserveVerifiedCard({{1}, "USIM"}, 3, "third-card"));
        f.simStore_->ProveApplied(first, {40});
        f.simStore_->ProveApplied(second, {41});
        if (newerFirst) {
            EXPECT_TRUE(f.simModule_->ReconcileDiscovery(second.simCall_));
            ASSERT_TRUE(f.simModule_->FindBinding({1}));
            EXPECT_EQ(f.simModule_->FindBinding({1})->simSubscription_.simLegacySimId_, 41);
            EXPECT_TRUE(f.simModule_->ReadDiscoveryReceipt(first.simCall_));
            EXPECT_TRUE(f.simModule_->ReconcileDiscovery(first.simCall_));
        } else {
            EXPECT_TRUE(f.simModule_->ReconcileDiscovery(first.simCall_));
            EXPECT_FALSE(f.simModule_->FindBinding({1}));
            EXPECT_TRUE(f.simModule_->ReadDiscoveryReceipt(second.simCall_));
            EXPECT_TRUE(f.simModule_->ReconcileDiscovery(second.simCall_));
        }
        ASSERT_TRUE(f.simModule_->FindBinding({1}));
        EXPECT_EQ(f.simModule_->FindBinding({1})->simSubscription_.simLegacySimId_, 41);
        EXPECT_FALSE(f.simModule_->ReadAccount({40}));
        EXPECT_TRUE(f.simModule_->ReadAccount({40}, SimAccountReadView::Historical));
        const auto oldRoles = f.simModule_->ReadConfirmedDiscoveryRoles({40});
        ASSERT_TRUE(oldRoles);
        EXPECT_TRUE(oldRoles->simHistoricalOnly_);
        EXPECT_TRUE(oldRoles->simCall_ == first.simCall_);
        EXPECT_EQ(f.simModule_->PendingDiscoveryRoles(), 0u);
        EXPECT_EQ(f.simStore_->simWrites_, 2u);
        EXPECT_EQ(f.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
        const std::weak_ptr<SimModule> remained = f.simModule_;
        f.simModule_.reset();
        EXPECT_TRUE(remained.expired());
    }
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Discovery.UnreturnedMatchKeepsOriginalAndNeverAuthorizesWrite
// business: 账户发现及原回执核销 / Unreturned Match Keeps Original And Never Authorizes Write
// preconditions: 受控卡应用代次、可信 ICCID 和发现回执
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveVerifiedCard
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimSessionRegistry::PublishVerifiedSession → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain → SimModule::ReconcileDiscovery
// test_doubles: FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(f.store->simWrites_, 0u) | EXPECT_EQ(f.simModule_->PendingDiscoveryRoles(), 0u) | EXPECT_FALSE(f.simModule_->FindBinding({1}))
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveVerifiedCard
// coverage_boundary: EF 读卡、真实 Provider 与产品观察接线
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Discovery, UnreturnedMatchKeepsOriginalAndNeverAuthorizesWrite)
{
    LiveCardDiscoveryTestFixture f;
    f.simStore_->simMatchFinished_ = false;
    f.simStore_->simMatchResult_ = -1;
    ASSERT_TRUE(f.simModule_->ObserveVerifiedCard({{1}, "USIM"}, 1, kRaw1));
    const auto original = *f.simStore_->simLastMatchCall_;
    ASSERT_TRUE(f.simModule_->ReadDiscoveryReceipt(original));
    EXPECT_EQ(f.simModule_->ReadDiscoveryReceipt(original)->simPhase_, SimTopologyService::DiscoveryPhase::WaitingMatch);
    EXPECT_EQ(f.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::BusinessEffectsUnresolved);
    EXPECT_FALSE(f.simModule_->ReconcileDiscovery(original));
    f.simStore_->simReturnedMatch_ = original;
    EXPECT_TRUE(f.simModule_->ReconcileDiscovery(original));
    EXPECT_EQ(f.simStore_->simWrites_, 0u);
    EXPECT_EQ(f.simModule_->PendingDiscoveryRoles(), 0u);
    EXPECT_FALSE(f.simModule_->FindBinding({1}));
    EXPECT_EQ(f.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Discovery.StopBeforeSendGrantSealsNewWork
// business: 账户发现及原回执核销 / Stop Before Send Grant Seals New Work
// preconditions: 受控卡应用代次、可信 ICCID 和发现回执
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveVerifiedCard
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimSessionRegistry::PublishVerifiedSession → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
// test_doubles: FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(f.store->simWrites_, 0u) | EXPECT_EQ(f.simModule_->PendingDiscoveryRoles(), 0u) | EXPECT_FALSE(f.simModule_->FindBinding({1}))
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveVerifiedCard
// coverage_boundary: EF 读卡、真实 Provider 与产品观察接线
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Discovery, StopBeforeSendGrantSealsNewWork)
{
    LiveCardDiscoveryTestFixture f;
    f.simStore_->simBeforeMatchReturn_ = [&](SimDiscoveryCallRef) {
        EXPECT_EQ(f.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::CallbacksStillInFlight);
    };
    ASSERT_TRUE(f.simModule_->ObserveVerifiedCard({{1}, "USIM"}, 1, kRaw1));
    EXPECT_EQ(f.simStore_->simWrites_, 0u);
    EXPECT_EQ(f.simModule_->PendingDiscoveryRoles(), 0u);
    EXPECT_FALSE(f.simModule_->FindBinding({1}));
    EXPECT_EQ(f.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Discovery.StopWhileWriteExecutesWaitsForRealReturnAndAllowsOriginalDisposition
// business: 账户发现及原回执核销 / Stop While Write Executes Waits For Real Return And Allows Original Disposition
// preconditions: 受控卡应用代次、可信 ICCID 和发现回执
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveVerifiedCard
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimSessionRegistry::PublishVerifiedSession → SimTopologyService::DiscoverAccount → SimAssignmentService::PrepareAccountRoleFragment → SimTopologyService::ContinueDiscovery ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain → SimModule::ReconcileDiscovery
// test_doubles: FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_TRUE(f.simModule_->FindBinding({1})) | EXPECT_EQ(f.store->simWrites_, 1u) | EXPECT_EQ(f.simModule_->PendingDiscoveryRoles(), 0u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveVerifiedCard
// coverage_boundary: EF 读卡、真实 Provider 与产品观察接线
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Discovery, StopWhileWriteExecutesWaitsForRealReturnAndAllowsOriginalDisposition)
{
    LiveCardDiscoveryTestFixture f;
    std::promise<void> entered, release;
    auto enteredSignal = entered.get_future();
    auto resume = release.get_future();
    f.simStore_->simBeforeStoreReturn_ = [&](const SimAccountDiscoveryWritePlan &) { entered.set_value(); resume.wait(); };
    auto writing = std::async(std::launch::async, [&] { return f.simModule_->ObserveVerifiedCard({{1}, "USIM"}, 1, kRaw1); });
    if (enteredSignal.wait_for(std::chrono::seconds(3)) != std::future_status::ready) {
        release.set_value();
        FAIL() << "Store call did not enter";
    }
    EXPECT_EQ(f.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::CallbacksStillInFlight);
    EXPECT_EQ(f.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::CallbacksStillInFlight);
    EXPECT_FALSE(f.simModule_->ReconcileDiscovery(f.simStore_->simLastPlan_->simCall_));
    EXPECT_FALSE(f.simModule_->FindBinding({1}));
    EXPECT_FALSE(f.simModule_->ObserveVerifiedCard({{0}, "USIM"}, 1, kRaw0));
    release.set_value();
    EXPECT_TRUE(writing.get());
    EXPECT_TRUE(f.simModule_->FindBinding({1}));
    EXPECT_EQ(f.simStore_->simWrites_, 1u);
    EXPECT_EQ(f.simModule_->PendingDiscoveryRoles(), 0u);
    EXPECT_EQ(f.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Discovery.LostRoleReceiptIsReReadWithoutReplayingPublishOrWrite
// business: 账户发现及原回执核销 / Lost Role Receipt Is Re Read Without Replaying Publish Or Write
// preconditions: 受控卡应用代次、可信 ICCID 和发现回执
// level: service_integration
// entry_type: direct_service
// production_entry: SimTopologyService::DiscoverAccount
// production_source: account/topology_service.cpp
// call_chain: SimTopologyService::DiscoverAccount → SimAssignmentService::PrepareAccountRoleFragment → SimTopologyService::ContinueDiscovery ⇢ 后续输入/回执：SimTopologyService::ReconcileDiscovery
// test_doubles: FakeDiscoveryAccountStore → SimAccountStore；FaultInjectingAccountRolePlanningPort → SimAccountRolePlanningPort（委托真实 SimAssignmentService）
// assertions: EXPECT_EQ(f.simAccountStore_.simWrites_, 1u) | EXPECT_EQ(f.topology.FindBinding({1})->bindingRevision, receipt.simPublished_->bindingRevision) | EXPECT_EQ(f.service.PendingDiscoveryRoles(), 0u)
// breakpoints: account/topology_service.cpp#SimTopologyService::DiscoverAccount
// coverage_boundary: 直接装配的服务与故障注入回执；SimModule、真实 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Discovery, LostRoleReceiptIsReReadWithoutReplayingPublishOrWrite)
{
    TopologyDiscoveryTestFixture f;
    FaultInjectingAccountRolePlanningPort port(f.simService_);
    f.simTopology_.BindRolePlanner(port);
    ASSERT_TRUE(f.simTopology_.DiscoverAccount(Discovery(1, 1, kRaw1)).simBindingAccepted_);
    const auto ticket = f.simAccountStore_.simLastPlan_->simCall_;
    ASSERT_TRUE(f.simTopology_.ReadDiscoveryReceipt(ticket));
    const auto receipt = *f.simTopology_.ReadDiscoveryReceipt(ticket);
    EXPECT_EQ(receipt.simPhase_, SimTopologyService::DiscoveryPhase::Finalizing);
    ASSERT_TRUE(receipt.simPublished_);
    EXPECT_EQ(f.simService_.PendingDiscoveryRoles(), 1u);
    EXPECT_TRUE(f.simTopology_.ReconcileDiscovery(ticket));
    EXPECT_EQ(port.simFinalizations_, 2u);
    EXPECT_EQ(f.simAccountStore_.simWrites_, 1u);
    EXPECT_EQ(f.simTopology_.FindBinding({1})->simBindingRevision_, receipt.simPublished_->simBindingRevision_);
    EXPECT_FALSE(f.simTopology_.ReconcileDiscovery(ticket));
    EXPECT_EQ(f.simService_.PendingDiscoveryRoles(), 0u);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Discovery.ReconcileUsesOriginalConfirmedStoreProofAfterRoleDeferral
// business: 账户发现及原回执核销 / Reconcile Uses Original Confirmed Store Proof After Role Deferral
// preconditions: 受控卡应用代次、可信 ICCID 和发现回执
// level: service_integration
// entry_type: direct_service
// production_entry: SimTopologyService::DiscoverAccount
// production_source: account/topology_service.cpp
// call_chain: SimTopologyService::DiscoverAccount → SimAssignmentService::PrepareAccountRoleFragment → SimTopologyService::ContinueDiscovery ⇢ 后续输入/回执：SimTopologyService::ReconcileDiscovery
// test_doubles: FakeDiscoveryAccountStore → SimAccountStore；FaultInjectingAccountRolePlanningPort → SimAccountRolePlanningPort（委托真实 SimAssignmentService）
// assertions: EXPECT_EQ(f.simAccountStore_.simWrites_, 1u) | EXPECT_EQ(f.service.PendingDiscoveryRoles(), 0u) | EXPECT_FALSE(f.topology.ReadDiscoveryReceipt(original))
// breakpoints: account/topology_service.cpp#SimTopologyService::DiscoverAccount
// coverage_boundary: 直接装配的服务与故障注入回执；SimModule、真实 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Discovery, ReconcileUsesOriginalConfirmedStoreProofAfterRoleDeferral)
{
    TopologyDiscoveryTestFixture f;
    FaultInjectingAccountRolePlanningPort port(f.simService_);
    port.simRefuseFirstProjection_ = true;
    f.simTopology_.BindRolePlanner(port);

    EXPECT_FALSE(f.simTopology_.DiscoverAccount(Discovery(1, 1, kRaw1)).simBindingAccepted_);
    ASSERT_TRUE(f.simAccountStore_.simLastPlan_);
    const auto original = f.simAccountStore_.simLastPlan_->simCall_;
    const auto receipt = f.simTopology_.ReadDiscoveryReceipt(original);
    ASSERT_TRUE(receipt);
    EXPECT_EQ(receipt->simPhase_, SimTopologyService::DiscoveryPhase::WaitingEvidence);
    EXPECT_EQ(receipt->simApplied_, f.simAccountStore_.simLastPlan_->Columns());
    EXPECT_EQ(port.simProjectionAttempts_, 1u);
    EXPECT_EQ(f.simService_.PendingDiscoveryRoles(), 1u);
    EXPECT_FALSE(f.simTopology_.FindBinding({1}));

    EXPECT_FALSE(f.simTopology_.ReconcileDiscovery(original)); // The first role finalization receipt is dropped.
    EXPECT_EQ(port.simProjectionAttempts_, 2u);
    ASSERT_TRUE(f.simTopology_.FindBinding({1}));
    EXPECT_TRUE(f.simTopology_.ReconcileDiscovery(original));
    EXPECT_EQ(port.simProjectionAttempts_, 2u);
    EXPECT_EQ(f.simAccountStore_.simWrites_, 1u);
    EXPECT_EQ(f.simService_.PendingDiscoveryRoles(), 0u);
    EXPECT_FALSE(f.simTopology_.ReadDiscoveryReceipt(original));
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Discovery.LiveBindingsFeedExistingC0AndStaleTargetCannotAdvance
// business: 账户发现及原回执核销 / Live Bindings Feed Existing C0 And Stale Target Cannot Advance
// preconditions: 受控卡应用代次、可信 ICCID 和发现回执
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveVerifiedCard
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimSessionRegistry::PublishVerifiedSession → SimTopologyService::DiscoverAccount → SimAssignmentService::PrepareAccountRoleFragment → SimTopologyService::ContinueDiscovery ⇢ 后续输入/回执：SimModule::StartPrimarySwitch → SimModule::InvalidateVerifiedCard → SimModule::StopAcceptingAndDrain
// test_doubles: FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(f.simInput_.simParameters_->simWrites_.size(), before + 1) | EXPECT_FALSE(f.simModule_->FindBinding({1})) | EXPECT_EQ(f.simInput_.simCompletion_->simResults_, (std::vector<int32_t> {0, -1}))
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveVerifiedCard
// coverage_boundary: EF 读卡、真实 Provider 与产品观察接线
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Discovery, LiveBindingsFeedExistingC0AndStaleTargetCannotAdvance)
{
    LiveCardDiscoveryTestFixture f;
    f.simStore_->simProduceStore_ = [](const SimAccountDiscoveryWritePlan &plan) {
        return Stored({plan.simAccountFields_.simLegacyPosition_.simLegacySlotId_ == 0 ? 40 : 41});
    };
    ASSERT_TRUE(f.simModule_->ObserveVerifiedCard({{0}, "USIM"}, 1, kRaw0));
    auto second = f.simModule_->ObserveVerifiedCard({{1}, "USIM"}, 1, kRaw1);
    ASSERT_TRUE(second);
    ASSERT_TRUE(f.simModule_->FindBinding({0}));
    const auto binding = f.simModule_->FindBinding({1});
    ASSERT_TRUE(binding);
    ASSERT_TRUE(f.simModule_->StartPrimarySwitch(Command(*binding)));
    EXPECT_EQ(f.simModule_->ReadAssignment().simLastPrimary_, SimSlotId {1});
    EXPECT_EQ(f.simModule_->ReadAssignment().simLastData_, SimSlotId {1});
    EXPECT_TRUE(f.simModule_->ReadAccount({40}));
    EXPECT_TRUE(f.simModule_->ReadAccount({41}));
    EXPECT_EQ(f.simInput_.simRadio_->simCommands_, 0u);
    const auto before = f.simInput_.simParameters_->simWrites_.size();
    f.simInput_.simParameters_->simWriteResult_ = [&](const std::string &key) {
        if (key == kPreference) { EXPECT_TRUE(f.simModule_->InvalidateVerifiedCard(*second)); }
        return SimAssignmentParameterResult {0, true};
    };
    ASSERT_TRUE(f.simModule_->StartPrimarySwitch(Command(*binding)));
    EXPECT_EQ(f.simInput_.simParameters_->simWrites_.size(), before + 1); // Only the original admitted preference.
    EXPECT_FALSE(f.simModule_->FindBinding({1}));
    EXPECT_EQ(f.simInput_.simCompletion_->simResults_, (std::vector<int32_t> {0, -1}));
    EXPECT_EQ(f.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

namespace {
/**
 * @brief Records Legacy Primary compatibility checks, errors, and notifications.
 *
 * It supplies host decisions and error translation only; Primary business and
 * radio/store effects remain in the real module.
 */
class RecordingLegacyPrimaryHostPort final : public SimLegacyPrimaryHostPort {
public:
    bool simSystem_ {true};
    bool simPermitted_ {true};
    bool simSlotSupported_ {true};
    bool simReadable_ {true};
    unsigned simAccountsChanged_ {0};
    std::vector<std::string> simCalls_;
    std::function<void()> simOnAccountChanged_;

    bool IsSystemCaller(SimLegacyCallerRef) override { simCalls_.emplace_back("system"); return simSystem_; }
    bool CanSetTelephonyState(SimLegacyCallerRef) override { simCalls_.emplace_back("permission"); return simPermitted_; }
    bool CanGetTelephonyState(SimLegacyCallerRef) override { simCalls_.emplace_back("read-permission"); return simReadable_; }
    bool SupportsPrimarySlot(SimSlotId) override { simCalls_.emplace_back("slot"); return simSlotSupported_; }
    void NotifyOriginalAccountChanged() override
    {
        ++simAccountsChanged_;
        if (simOnAccountChanged_) { simOnAccountChanged_(); }
    }
    int32_t PrimaryError(SimLegacyPrimaryError error) const override
    {
        using namespace OHOS::Telephony;
        switch (error) {
            case SimLegacyPrimaryError::Unavailable: return TELEPHONY_ERR_LOCAL_PTR_NULL;
            case SimLegacyPrimaryError::NonSystemCaller: return TELEPHONY_ERR_ILLEGAL_USE_OF_SYSTEM_API;
            case SimLegacyPrimaryError::PermissionDenied: return TELEPHONY_ERR_PERMISSION_ERR;
            case SimLegacyPrimaryError::InvalidSlot: return TELEPHONY_ERR_SLOTID_INVALID;
            case SimLegacyPrimaryError::NoCard: return TELEPHONY_ERR_NO_SIM_CARD;
            case SimLegacyPrimaryError::Failed: return TELEPHONY_ERR_FAIL;
            case SimLegacyPrimaryError::InactiveCard: return CORE_SERVICE_SIM_CARD_IS_NOT_ACTIVE;
            case SimLegacyPrimaryError::DatabaseWriteFailed: return TELEPHONY_ERR_DATABASE_WRITE_FAIL;
            case SimLegacyPrimaryError::InvalidArgument: return TELEPHONY_ERR_ARGUMENT_INVALID;
            case SimLegacyPrimaryError::HistoricalMissing: return TELEPHONY_ERR_ARRAY_OUT_OF_BOUNDS;
            case SimLegacyPrimaryError::BroadcastFailed: return TELEPHONY_ERR_PUBLISH_BROADCAST_FAIL;
        }
        return TELEPHONY_ERR_FAIL;
    }
};

/**
 * @brief Deterministic synchronous Legacy wait port with an explicit deadline gate.
 *
 * It waits for the original completion or a test-triggered expiry and never
 * simulates a successful business result itself.
 */
class FakeLegacyPrimaryWaitPort final : public SimLegacyPrimaryWaitPort {
public:
    uint64_t simExpectedBudget_ {LEGACY_DEDICATED_PRIMARY_WAIT_MS};
    bool AwaitPrimaryResult(SimSynchronousWaitRef waiter, std::optional<uint64_t> budget,
        const std::function<bool()> &ready) override
    {
        std::unique_lock<std::mutex> lock(simRuntimeMutex_);
        if (budget) {
            EXPECT_EQ(*budget, simExpectedBudget_);
            simAwaiting_ = waiter;
            simChanged_.notify_all();
        }
        const bool signalled = simChanged_.wait_for(lock, std::chrono::seconds(5),
            [&] { return ready() || (budget && simExpired_); });
        EXPECT_TRUE(signalled) << "Host wait received neither the original completion nor the controlled deadline";
        return ready();
    }
    void NotifyPrimaryResult(SimSynchronousWaitRef waiter) override
    {
        std::lock_guard<std::mutex> lock(simRuntimeMutex_);
        if (simAwaiting_) { EXPECT_EQ(waiter.simValue_, simAwaiting_->simValue_); }
        simChanged_.notify_all();
    }
    bool WaitUntilCallerIsWaiting()
    {
        std::unique_lock<std::mutex> lock(simRuntimeMutex_);
        return simChanged_.wait_for(lock, std::chrono::seconds(3), [&] { return simAwaiting_.has_value(); });
    }
    void Expire()
    {
        std::lock_guard<std::mutex> lock(simRuntimeMutex_);
        simExpired_ = true;
        simChanged_.notify_all();
    }
private:
    std::mutex simRuntimeMutex_;
    std::condition_variable simChanged_;
    std::optional<SimSynchronousWaitRef> simAwaiting_;
    bool simExpired_ {false};
};

/**
 * @brief Formal Legacy Primary-entry fixture with controllable wait and radio ports.
 *
 * The module owns real assignment and resource runtimes. Its tests must complete
 * asynchronous sends or hold explicit recovery evidence before module teardown.
 */
struct DedicatedPrimaryTestFixture {
    ModuleTestPorts simInput_;
    std::shared_ptr<RecordingLegacyPrimaryHostPort> simHost_ = std::make_shared<RecordingLegacyPrimaryHostPort>();
    std::shared_ptr<FakeLegacyPrimaryWaitPort> simWait_ = std::make_shared<FakeLegacyPrimaryWaitPort>();
    std::shared_ptr<FakeAssignmentRoleProviderPort> simRoles_ = std::make_shared<FakeAssignmentRoleProviderPort>();
    SimCoreModuleHandle simModule_;

    explicit DedicatedPrimaryTestFixture(bool threePhase = false, const std::shared_ptr<FakeEfIoPort> &iccid = {},
        const std::function<void(SimCoreModulePorts &)> &configure = {})
    {
        simInput_.simRadio_->simRequiresDevice_ = !threePhase;
        simInput_.simRadio_->simRouting_ = SimPrimaryProtocolRouting {200,
            {{100, {0}, 7, SimRadioProtocolCapability {0, 0x11}},
             {200, {1}, 7, SimRadioProtocolCapability {1, 0x22}}}};
        if (threePhase) {
            simInput_.simRadio_->simPrimaryEndpoint_ = {0};
            simWait_->simExpectedBudget_ = 60000;
            simInput_.simCatalog_ = std::make_shared<SimSlotCatalog>(std::vector<SimSlotDescriptor> {
                {{0}, SimEndpointKind::Physical, 0, SimRadioDomainId {"m0"}, SimVisibilityClass::Ordinary, false},
                {{1}, SimEndpointKind::Physical, 1, SimRadioDomainId {"m1"}, SimVisibilityClass::Ordinary, false},
                {{2}, SimEndpointKind::Physical, 0, SimRadioDomainId {"m0"}, SimVisibilityClass::Ordinary, false},
                {{3}, SimEndpointKind::Physical, 1, SimRadioDomainId {"m1"}, SimVisibilityClass::Ordinary, false}},
                SimLegacyCapacityMeasures {2, 2, 2, 2, 2});
        }
        auto ports = simInput_.Ports(simRoles_);
        ports.simPrimaryHost_ = simHost_;
        ports.simPrimaryWait_ = simWait_;
        if (iccid) {
            ports.simEfIo_ = iccid;
            ports.simInitialEvidence_ = [](const SimResourceKey &key, SimRuntimeEpoch epoch) -> std::optional<SimInitialRecoveryEvidence> {
                if (key.simVerifiedPhysicalDomain_ != "primary-shared" && key.simVerifiedPhysicalDomain_ != "other-card-ef") {
                    return std::nullopt;
                }
                return SimInitialRecoveryEvidence {epoch, true, true};
            };
        }
        if (configure) { configure(ports); }
        simModule_ = std::get<SimCoreModuleHandle>(CreateCoreSimModule(std::move(ports), simInput_.simCatalog_, simInput_.simAccounts_));
    }
    SimRadioDeviceResult Reply(SimEffectKnowledge effect, int32_t result, bool currentStateVerified = false) const
    {
        const auto &[request, token] = simInput_.simRadio_->simSent_.value();
        return {token, {request.simStep_, request.simTarget_, request.simExpectedBinding_, request.simProtocolSession_,
            request.simPhase_, false, effect, result}, true, true, currentStateVerified, static_cast<int32_t>(token)};
    }
    SimRadioDeviceResult ReplyAt(size_t index, bool notify = false) const
    {
        const auto &[request, token] = simInput_.simRadio_->simHistory_.at(index);
        return {token, {request.simStep_, request.simTarget_, request.simExpectedBinding_, request.simProtocolSession_,
            request.simPhase_, notify, SimEffectKnowledge::ConfirmedApplied, 0}, true, true, false, static_cast<int32_t>(token)};
    }
    SimRadioProtocolRoundRecovery VerifyAbortedRound() const
    {
        // The controlled platform verifies the original CHECK command set
        // ended, the original effect is absent and its physical domains are reusable.
        const auto &first = simInput_.simRadio_->simHistory_.at(0).first;
        EXPECT_EQ(first.simPhase_, 1u);
        EXPECT_EQ(first.simRoundMembers_, simInput_.simRadio_->simRouting_->simMembers_);
        return {first.simStep_, first.simProtocolSession_, simInput_.simRadio_->simRouting_->simMembers_,
            SimEffectKnowledge::ConfirmedNotApplied, true, true, true};
    }
    void FinishFailedCheck()
    {
        ASSERT_EQ(simInput_.simRadio_->simHistory_.size(), 2u);
        for (size_t index = 0; index < 2; ++index) {
            auto reply = ReplyAt(index);
            reply.simResult_.simEffect_ = SimEffectKnowledge::ConfirmedNotApplied;
            reply.simResult_.simLegacyResult_ = OHOS::Telephony::TELEPHONY_ERR_LOCAL_PTR_NULL;
            EXPECT_TRUE(simModule_->AcceptRadioDeviceResult(reply));
        }
        ASSERT_EQ(simInput_.simRadio_->simHistory_.size(), 4u);
        for (size_t index = 2; index < 4; ++index) {
            const auto &request = simInput_.simRadio_->simHistory_[index].first;
            ASSERT_TRUE(request.simPayload_);
            EXPECT_EQ(request.simPayload_->simStatus_, SimRadioProtocolStatus::Fail);
            EXPECT_TRUE(simModule_->AcceptRadioDeviceResult(ReplyAt(index)));
        }
    }
};

/** @brief Live discovery plus formal Legacy Primary entry with two real bindings. */
struct LivePrimaryTestFixture {
    std::shared_ptr<RecordingLegacyPrimaryHostPort> simHost_ = std::make_shared<RecordingLegacyPrimaryHostPort>();
    explicit LivePrimaryTestFixture(std::shared_ptr<SimSlotCatalog> catalog = {}, std::shared_ptr<FakeAssignmentRoleProviderPort> provider = {},
        std::shared_ptr<FakeAccountMetadataProviderPort> metadata = {})
        : simLive_(simHost_, std::move(catalog), std::move(provider), std::move(metadata)) {}
    LiveCardDiscoveryTestFixture simLive_;

    void DiscoverBoth()
    {
        simLive_.simStore_->simProduceStore_ = [](const SimAccountDiscoveryWritePlan &plan) {
            return Stored({plan.simAccountFields_.simLegacyPosition_.simLegacySlotId_ == 0 ? 40 : 41});
        };
        ASSERT_TRUE(simLive_.simModule_->ObserveVerifiedCard({{0}, "USIM"}, 1, kRaw0));
        ASSERT_TRUE(simLive_.simModule_->ObserveVerifiedCard({{1}, "USIM"}, 1, kRaw1));
    }
};
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: AF2Primary.FormalThreePhaseUsesTwoNativeMembersAndOriginalWait
// business: Primary 兼容入口与原请求完成 / Formal Three Phase Uses Two Native Members And Original Wait
// preconditions: 双槽绑定和可控 Radio/参数/调用者条件
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetPrimarySlotId
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetPrimarySlotId → SimLegacyFacade::SetPrimarySlotId → SimTopologyService::ReadPrimaryTarget → SimAssignmentService::StartPrimarySwitch → PlanPrimarySwitch → SimAssignmentService::SubmitRadioOutsideCommit → SimResourceRadioRuntime::SwitchPrimaryRadio ⇢ 后续输入/回执：SimModule::AcceptRadioDeviceResult → SimResourceRadioRuntime::AcceptDeviceResult → SimAssignmentService::AcceptRadioStep
// test_doubles: RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeLegacyPrimaryWaitPort → SimLegacyPrimaryWaitPort（同步调用）
// assertions: EXPECT_EQ(module->ReadAssignment().lastPrimary, SimSlotId {1}) | EXPECT_EQ(module->ReadAssignment().lastData, SimSlotId {1}) | EXPECT_FALSE(module->ReadPrimaryProjectionReceipt())
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetPrimarySlotId | role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch | device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::SwitchPrimaryRadio | device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::AcceptDeviceResult | role_assignment/assignment_service.cpp#SimAssignmentService::AcceptRadioStep
// coverage_boundary: 产品 IPC/权限、真实 Radio/参数和系统通知交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Primary, FormalThreePhaseUsesTwoNativeMembersAndOriginalWait)
{
    const auto iccid = std::make_shared<FakeEfIoPort>();
    DedicatedPrimaryTestFixture fixture(true, iccid, [](SimCoreModulePorts &ports) {
        ports.simPrimaryResources_.clear();
        ports.simCardPorts_ = {{{0}, {"other-card-ef"}}, {{1}, {"primary-shared"}}};
    });
    const auto module = fixture.simModule_;
    auto caller = std::async(std::launch::async, [&] { return module->SetPrimarySlotId(1, {7}); });
    if (!fixture.simWait_->WaitUntilCallerIsWaiting()) {
        fixture.simWait_->Expire();
        FAIL() << "The formal C1 entry did not retain its compatibility waiter";
    }
    EXPECT_EQ(module->Catalog().Slots().size(), 4u);
    const auto &commands = fixture.simInput_.simRadio_->simHistory_;
    ASSERT_EQ(commands.size(), 2u);
    const auto original = commands.front().first.simStep_.simRequest_;
    const auto session = commands.front().first.simProtocolSession_;
    auto stale = fixture.ReplyAt(0);
    ++stale.simResult_.simProtocolSession_;
    EXPECT_FALSE(module->AcceptRadioDeviceResult(stale));
    EXPECT_EQ(commands.size(), 2u);
    EXPECT_EQ(fixture.simInput_.simDispatch_->Audit().simPending_, 1u);

    for (const uint32_t phase : {1u, 2u, 4u}) {
        const size_t first = phase == 1 ? 0u : phase == 2 ? 2u : 4u;
        EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::InFlight);
        ASSERT_EQ(commands.size(), first + 2);
        for (size_t member = 0; member < 2; ++member) {
            const auto request = commands[first + member].first;
            EXPECT_EQ(request.simStep_.simRequest_, original);
            EXPECT_EQ(request.simProtocolSession_, session);
            EXPECT_EQ(request.simMode_, SimPrimarySwitchMode::ThreePhaseProtocol);
            EXPECT_EQ(request.simPhase_, phase);
            ASSERT_TRUE(request.simMember_);
            EXPECT_EQ(request.simMember_->simNativeMember_, member == 0 ? 100u : 200u);
            ASSERT_TRUE(request.simPayload_);
            EXPECT_EQ(request.simPayload_->simStatus_, phase == 4 ? SimRadioProtocolStatus::Success : SimRadioProtocolStatus::None);
            const int32_t modem = static_cast<int32_t>(phase == 1 ? member : 1 - member);
            EXPECT_EQ(request.simPayload_->simCapability_, (SimRadioProtocolCapability {modem, modem == 0 ? 0x11 : 0x22}));
            EXPECT_TRUE(module->AcceptRadioDeviceResult(fixture.ReplyAt(first + member, phase == 2)));
        }
    }
    EXPECT_EQ(caller.get(), 0);
    EXPECT_EQ(commands.size(), 6u);
    EXPECT_EQ(fixture.simInput_.simDispatch_->Audit().simCancelled_, 1u);
    EXPECT_EQ(fixture.simInput_.simDispatch_->Audit().simPending_, 0u);
    EXPECT_EQ(fixture.simHost_->simAccountsChanged_, 1u);
    EXPECT_EQ(module->ReadAssignment().simLastPrimary_, SimSlotId {1});
    EXPECT_EQ(module->ReadAssignment().simLastData_, SimSlotId {1});
    EXPECT_FALSE(module->ReadPrimaryProjectionReceipt());
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Module.RemapRetiresOnlyTheNotifiedCard
// business: 外部换槽通知只撤销原卡在位状态和绑定，重复通知返回无卡
// preconditions: 两卡已绑定，宿主接受 Manager 调用
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::NotifySimSlotsMapping
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::NotifySimSlotsMapping → SimCardObservationRuntime::NotifySimSlotsMapping → SimTopologyService::AcceptCardSessionInvalidation ⇢ SimTopologyService::ForgetRemappedSlot
// test_doubles: RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；StubRejectingAccountStore → SimAccountStore
// assertions: 通知成功、缺卡状态、邻槽绑定、重复通知及无效槽错误
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::NotifySimSlotsMapping
// coverage_boundary: 不验证设备实际换槽、跨进程广播与真实写库
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Module, RemapRetiresOnlyTheNotifiedCard)
{
    size_t reads = 0;
    DedicatedPrimaryTestFixture fixture(false, {}, [&](SimCoreModulePorts &ports) {
        ports.simReadLegacyAccountSlotFacts_ = [&](SimSlotId slot) {
            EXPECT_EQ(slot, SimSlotId {0});
            ++reads;
            return SimLegacyAccountSlotFacts {};
        };
    });
    const auto module = fixture.simModule_;
    ASSERT_TRUE(module->FindBinding({0}));
    ASSERT_EQ(module->NotifySimSlotsMapping(0), 0);
    EXPECT_EQ(module->ReadPhysicalState({0}), SimPublicCardState::Absent);
    EXPECT_FALSE(module->FindBinding({0}));
    EXPECT_TRUE(module->FindBinding({1}));
    EXPECT_EQ(module->NotifySimSlotsMapping(0), TELEPHONY_ERR_NO_SIM_CARD);
    EXPECT_EQ(module->NotifySimSlotsMapping(-1), TELEPHONY_ERR_NO_SIM_CARD);
    EXPECT_EQ(reads, 1u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Primary.HostDomainsControlRadioAndCardContention
// business: 单卡主卡切换只占用对应卡的端口，邻卡可同时读 ICCID
// preconditions: 两张卡对应独立物理端口，启动时逐卡提供恢复证据
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::StartPrimarySwitch
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::StartPrimarySwitch → SimAssignmentService::StartPrimarySwitch → SimResourceRadioRuntime::SwitchPrimaryRadio → SimResourceBarrier::Acquire
// test_doubles: FakeEfIoPort → SimEfIoPort；FakeRadioPlatformPort → SimRadioPlatformPort
// assertions: 目标卡被拦截，邻卡读命令发出，收到原命令结束证据后两卡均可用
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::StartPrimarySwitch | device/resource/resource_barrier.cpp#SimResourceBarrier::Acquire
// coverage_boundary: Host 提供物理域配置，未验证产品 RIL 和 HDI 路由
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Primary, HostDomainsControlRadioAndCardContention)
{
    const auto iccid = std::make_shared<FakeEfIoPort>();
    DedicatedPrimaryTestFixture fixture(false, iccid, [](SimCoreModulePorts &ports) {
        ports.simPrimaryResources_.clear();
        ports.simCardPorts_ = {{{0}, {"other-card-ef"}}, {{1}, {"primary-shared"}}};
    });
    const auto module = fixture.simModule_;
    const auto binding = module->FindBinding({1});
    ASSERT_TRUE(binding);
    const auto first = module->ObserveCardApplication({{0}, "USIM"}, 1);
    const auto second = module->ObserveCardApplication({{1}, "USIM"}, 1);
    ASSERT_TRUE(first && second);
    ASSERT_TRUE(module->StartPrimarySwitch(Command(*binding)));
    EXPECT_FALSE(module->ReadPrimaryResourceState());
    EXPECT_TRUE(module->LoadIccid(*second));
    EXPECT_TRUE(iccid->simCommands_.empty());
    EXPECT_TRUE(module->LoadIccid(*first));
    ASSERT_EQ(iccid->simCommands_.size(), 1u);
    EXPECT_TRUE(module->RefreshIccid(*first));
    EXPECT_TRUE(module->AcceptIccidIoEvidence(iccid->Reply(0, kIccidMetadata)));
    EXPECT_TRUE(module->AcceptRadioDeviceResult(fixture.Reply(SimEffectKnowledge::ConfirmedApplied, 0)));
    EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Available);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Primary.FormalC1RetainsSharedCardResourceAcrossOwnerStageGaps
// business: Primary 兼容入口与原请求完成 / Formal C1 Retains Shared Card Resource Across Owner Stage Gaps
// preconditions: 双槽绑定和可控 Radio/参数/调用者条件
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetPrimarySlotId
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetPrimarySlotId → SimLegacyFacade::SetPrimarySlotId → SimTopologyService::ReadPrimaryTarget → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::RefreshIccid → SimModule::AcceptIccidIoEvidence → SimModule::AcceptRadioDeviceResult → SimModule::StopAcceptingAndDrain
// test_doubles: RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeLegacyPrimaryWaitPort → SimLegacyPrimaryWaitPort（同步调用）
// assertions: EXPECT_EQ(module->ReadPrimaryResourceState(), phase == 4 ? SimResourceState::Available : SimResourceState::InFlight) | EXPECT_EQ(iccid->simCommands_.size(), before + (phase == 4 ? 1 : 0)) | ASSERT_EQ(iccid->simCommands_.size(), independentBefore + 1)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetPrimarySlotId
// coverage_boundary: 产品 IPC/权限、真实 Radio/参数和系统通知交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Primary, FormalC1RetainsSharedCardResourceAcrossOwnerStageGaps)
{
    const auto iccid = std::make_shared<FakeEfIoPort>();
    DedicatedPrimaryTestFixture fixture(true, iccid);
    const auto module = fixture.simModule_;
    const auto shared = module->ObserveCardApplication({{1}, "USIM"}, 1);
    const auto independent = module->ObserveCardApplication({{0}, "USIM"}, 1);
    ASSERT_TRUE(shared && independent);
    auto caller = std::async(std::launch::async, [&] { return module->SetPrimarySlotId(1, {7}); });
    if (!fixture.simWait_->WaitUntilCallerIsWaiting()) {
        fixture.simWait_->Expire();
        FAIL() << "The formal C1 entry did not retain its compatibility waiter";
    }
    fixture.simInput_.simDispatch_->simDefer_ = true;
    auto releaseEf = [&](const SimSessionRef &session, size_t index) {
        EXPECT_TRUE(module->RefreshIccid(session));
        EXPECT_TRUE(module->AcceptIccidIoEvidence(iccid->Reply(index, kIccidMetadata)));
    };
    for (const uint32_t phase : {1u, 2u, 4u}) {
        SCOPED_TRACE(phase);
        const size_t first = phase == 1 ? 0u : phase == 2 ? 2u : 4u;
        ASSERT_EQ(fixture.simInput_.simRadio_->simHistory_.size(), first + 2);
        EXPECT_TRUE(module->AcceptRadioDeviceResult(fixture.ReplyAt(first, phase == 2)));
        EXPECT_TRUE(module->AcceptRadioDeviceResult(fixture.ReplyAt(first + 1, phase == 2)));
        EXPECT_EQ(fixture.simInput_.simDispatch_->PendingOwnerTasks(), 2u);
        EXPECT_EQ(fixture.simInput_.simRadio_->simHistory_.size(), first + 2);
        EXPECT_EQ(module->ReadPrimaryResourceState(), phase == 4 ? SimResourceState::Available : SimResourceState::InFlight);

        const auto before = iccid->simCommands_.size();
        EXPECT_TRUE(module->LoadIccid(*shared));
        EXPECT_EQ(iccid->simCommands_.size(), before + (phase == 4 ? 1 : 0));
        if (iccid->simCommands_.size() == before + 1) { releaseEf(*shared, before); }
        if (phase == 1) {
            const auto independentBefore = iccid->simCommands_.size();
            EXPECT_TRUE(module->LoadIccid(*independent));
            ASSERT_EQ(iccid->simCommands_.size(), independentBefore + 1);
            releaseEf(*independent, independentBefore);
        }
        fixture.simInput_.simDispatch_->RunOwnerTasks();
    }
    fixture.simInput_.simDispatch_->simDefer_ = false;
    EXPECT_EQ(caller.get(), 0);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Primary.FormalC1StopBeforeCheckOwnerConsumptionRequiresOriginalWholeRoundEvidence
// business: Primary 兼容入口与原请求完成 / Formal C1 Stop Before Check Owner Consumption Requires Original Whole Round Evidence
// preconditions: 双槽绑定和可控 Radio/参数/调用者条件
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::StartPrimarySwitch
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::StartPrimarySwitch → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::AcceptRadioDeviceResult → SimModule::StopAcceptingAndDrain → SimModule::AcceptRadioProtocolRoundRecovery
// test_doubles: RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeLegacyPrimaryWaitPort → SimLegacyPrimaryWaitPort（同步调用）
// assertions: EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Available) | EXPECT_TRUE(input.simCompletion_->simResults_.empty()) | EXPECT_EQ(input.simCompletion_->simResults_, std::vector<int32_t> {OHOS::Telephony::TELEPHONY_ERR_LOCAL_PTR_NULL})
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::StartPrimarySwitch
// coverage_boundary: 产品 IPC/权限、真实 Radio/参数和系统通知交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Primary, FormalC1StopBeforeCheckOwnerConsumptionRequiresOriginalWholeRoundEvidence)
{
    DedicatedPrimaryTestFixture fixture(true);
    const auto &module = fixture.simModule_;
    const auto &input = fixture.simInput_;
    const auto oldSlot = input.simParameters_->simValues_.at(kPrimary);
    const auto oldIccid = input.simParameters_->simValues_.at(kIccid);
    const auto binding = module->FindBinding({1});
    ASSERT_TRUE(binding);
    input.simDispatch_->simDefer_ = true;
    ASSERT_TRUE(module->StartPrimarySwitch(Command(*binding)));
    ASSERT_EQ(input.simRadio_->simHistory_.size(), 2u);
    ASSERT_TRUE(module->AcceptRadioDeviceResult(fixture.ReplyAt(0)));
    ASSERT_TRUE(module->AcceptRadioDeviceResult(fixture.ReplyAt(1)));
    ASSERT_EQ(input.simDispatch_->PendingOwnerTasks(), 2u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::CallbacksStillInFlight);
    EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Quarantined);
    auto evidence = fixture.VerifyAbortedRound();
    auto invalid = evidence;
    ++invalid.simProtocolSession_;
    EXPECT_FALSE(module->AcceptRadioProtocolRoundRecovery(invalid));
    invalid = evidence;
    ++invalid.simOriginalCheck_.simRequest_.simEpoch_[1];
    EXPECT_FALSE(module->AcceptRadioProtocolRoundRecovery(invalid));
    invalid = evidence;
    invalid.simMembers_[1] = invalid.simMembers_[0];
    EXPECT_FALSE(module->AcceptRadioProtocolRoundRecovery(invalid));
    invalid = evidence;
    invalid.simResourcesReusable_ = false;
    EXPECT_FALSE(module->AcceptRadioProtocolRoundRecovery(invalid));
    EXPECT_FALSE(module->AcceptRadioDeviceResult(fixture.ReplyAt(1)));
    ASSERT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Quarantined);

    ASSERT_TRUE(module->AcceptRadioProtocolRoundRecovery(evidence));
    EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Available);
    EXPECT_TRUE(input.simCompletion_->simResults_.empty());
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::CallbacksStillInFlight);
    input.simDispatch_->RunOwnerTasks();
    EXPECT_EQ(input.simRadio_->simHistory_.size(), 2u);
    EXPECT_EQ(input.simParameters_->simValues_.at(kPrimary), oldSlot);
    EXPECT_EQ(input.simParameters_->simValues_.at(kIccid), oldIccid);
    EXPECT_EQ(input.simCompletion_->simResults_, std::vector<int32_t> {OHOS::Telephony::TELEPHONY_ERR_LOCAL_PTR_NULL});
    EXPECT_FALSE(module->AcceptRadioProtocolRoundRecovery(evidence));
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Primary.FormalC1StopAfterUpdateStillCompletesOriginalRound
// business: 主卡切换在 UPDATE 完成后停止，原轮仍向全部 modem 发送 COMPLETE
// preconditions: 双槽已绑定，两条 UPDATE 已收到设备回包但 Assignment 尚未消费
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::StartPrimarySwitch
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::StartPrimarySwitch → SimAssignmentService::StartPrimarySwitch ⇢ SimModule::AcceptRadioDeviceResult → SimModule::StopAcceptingAndDrain → SimModule::AcceptRadioDeviceResult
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRadioOwnerDispatchPort
// assertions: Stop 后不接收新业务；保持原会话与成员完成 COMPLETE；最后一条回执后才归还资源
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::StartPrimarySwitch | role_assignment/assignment_service.cpp#SimAssignmentService::ConsumeProtocolPhaseResult | device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::CompletePhase
// coverage_boundary: Host 真实 Assignment 与 Device 链路，整轮设备结束凭据由平台替身提供
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Primary, FormalC1StopAfterUpdateStillCompletesOriginalRound)
{
    DedicatedPrimaryTestFixture fixture(true);
    const auto &module = fixture.simModule_;
    const auto &input = fixture.simInput_;
    const auto binding = module->FindBinding({1});
    ASSERT_TRUE(binding);
    ASSERT_TRUE(module->StartPrimarySwitch(Command(*binding)));
    ASSERT_EQ(input.simRadio_->simHistory_.size(), 2u);
    ASSERT_TRUE(module->AcceptRadioDeviceResult(fixture.ReplyAt(0)));
    ASSERT_TRUE(module->AcceptRadioDeviceResult(fixture.ReplyAt(1)));
    ASSERT_EQ(input.simRadio_->simHistory_.size(), 4u);

    input.simDispatch_->simDefer_ = true;
    ASSERT_TRUE(module->AcceptRadioDeviceResult(fixture.ReplyAt(2, true)));
    ASSERT_TRUE(module->AcceptRadioDeviceResult(fixture.ReplyAt(3, true)));
    ASSERT_EQ(input.simDispatch_->PendingOwnerTasks(), 2u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::CallbacksStillInFlight);
    EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::InFlight);
    EXPECT_FALSE(module->StartPrimarySwitch(Command(*binding)));
    EXPECT_EQ(input.simRadio_->simHistory_.size(), 4u);

    input.simDispatch_->RunOwnerTasks();
    ASSERT_EQ(input.simRadio_->simHistory_.size(), 6u);
    const auto original = input.simRadio_->simHistory_.front().first;
    for (size_t index = 4; index < 6; ++index) {
        const auto &sent = input.simRadio_->simHistory_[index].first;
        EXPECT_EQ(sent.simPhase_, 4u);
        EXPECT_EQ(sent.simProtocolSession_, original.simProtocolSession_);
        EXPECT_EQ(sent.simStep_.simRequest_, original.simStep_.simRequest_);
        EXPECT_EQ(sent.simRoundMembers_, original.simRoundMembers_);
        ASSERT_TRUE(sent.simPayload_);
        EXPECT_EQ(sent.simPayload_->simStatus_, SimRadioProtocolStatus::Success);
    }
    EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::InFlight);
    ASSERT_TRUE(module->AcceptRadioDeviceResult(fixture.ReplyAt(4)));
    EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::InFlight);
    EXPECT_TRUE(input.simCompletion_->simResults_.empty());
    ASSERT_TRUE(module->AcceptRadioDeviceResult(fixture.ReplyAt(5)));
    input.simDispatch_->RunOwnerTasks();
    EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Available);
    EXPECT_EQ(input.simParameters_->simValues_.at(kPrimary), "1");
    EXPECT_EQ(input.simCompletion_->simResults_, std::vector<int32_t> {0});
    EXPECT_FALSE(module->AcceptRadioDeviceResult(fixture.ReplyAt(5)));
    EXPECT_EQ(input.simRadio_->simHistory_.size(), 6u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Primary.FormalC1TimeoutAfterUpdateStillCompletesOriginalRound
// business: 主卡切换 UPDATE 已发后调用者等待超时，原 Radio 轮仍完整执行
// preconditions: 双槽已绑定，已发两条 UPDATE，底层尚未返回 UPDATE NOTIFY
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::AcceptPrimarySwitchTimeout
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::AcceptPrimarySwitchTimeout → SimAssignmentService::ExpirePrimarySwitch ⇢ SimModule::AcceptRadioDeviceResult → SimAssignmentService::ConsumeProtocolPhaseResult → SimModule::StopAcceptingAndDrain
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort
// assertions: 超时立即返回且只返回一次；原轮收到两个 UPDATE 回包后继续发同会话 COMPLETE，并等待最后设备回执
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::AcceptPrimarySwitchTimeout | role_assignment/assignment_service.cpp#SimAssignmentService::ExpirePrimarySwitch | role_assignment/assignment_service.cpp#SimAssignmentService::ConsumeProtocolPhaseResult
// coverage_boundary: Host 使用真实 Assignment 和 Device 资源逻辑，设备回包由平台替身提供
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Primary, FormalC1TimeoutAfterUpdateStillCompletesOriginalRound)
{
    DedicatedPrimaryTestFixture fixture(true);
    const auto &module = fixture.simModule_;
    const auto &input = fixture.simInput_;
    const auto binding = module->FindBinding({1});
    ASSERT_TRUE(binding);
    const auto request = module->StartPrimarySwitch(Command(*binding));
    ASSERT_TRUE(request);
    ASSERT_TRUE(module->AcceptRadioDeviceResult(fixture.ReplyAt(0)));
    ASSERT_TRUE(module->AcceptRadioDeviceResult(fixture.ReplyAt(1)));
    ASSERT_EQ(input.simRadio_->simHistory_.size(), 4u);
    ASSERT_TRUE(module->AcceptPrimarySwitchTimeout(*request, 60000));
    EXPECT_FALSE(module->AcceptPrimarySwitchTimeout(*request, 60000));
    const std::vector<int32_t> timeoutResult {OHOS::Telephony::TELEPHONY_ERR_LOCAL_PTR_NULL};
    EXPECT_EQ(input.simCompletion_->simResults_, timeoutResult);
    EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::InFlight);

    ASSERT_TRUE(module->AcceptRadioDeviceResult(fixture.ReplyAt(2, true)));
    ASSERT_TRUE(module->AcceptRadioDeviceResult(fixture.ReplyAt(3, true)));
    ASSERT_EQ(input.simRadio_->simHistory_.size(), 6u);
    EXPECT_EQ(input.simRadio_->simHistory_[4].first.simStep_.simRequest_, *request);
    EXPECT_EQ(input.simRadio_->simHistory_[5].first.simStep_.simRequest_, *request);
    EXPECT_EQ(input.simRadio_->simHistory_[5].first.simPhase_, 4u);
    ASSERT_TRUE(module->AcceptRadioDeviceResult(fixture.ReplyAt(4)));
    EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::InFlight);
    ASSERT_TRUE(module->AcceptRadioDeviceResult(fixture.ReplyAt(5)));
    EXPECT_EQ(input.simCompletion_->simResults_, timeoutResult);
    EXPECT_EQ(input.simParameters_->simValues_.at(kPrimary), "1");
    EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Available);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Primary.FormalC1StopBeforeFirstUpdatePermitRecoversTheOriginalCheck
// business: Primary 兼容入口与原请求完成 / Formal C1 Stop Before First Update Permit Recovers The Original Check
// preconditions: 双槽绑定和可控 Radio/参数/调用者条件
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::StartPrimarySwitch
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::StartPrimarySwitch → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain → SimModule::AcceptRadioProtocolRoundRecovery → SimModule::AcceptRadioDeviceResult
// test_doubles: RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeLegacyPrimaryWaitPort → SimLegacyPrimaryWaitPort（同步调用）
// assertions: ASSERT_TRUE(module->AcceptRadioDeviceResult(fixture.ReplyAt(0))) | ASSERT_TRUE(module->AcceptRadioDeviceResult(fixture.ReplyAt(1))) | EXPECT_EQ(input.simCompletion_->simResults_, std::vector<int32_t> {OHOS::Telephony::TELEPHONY_ERR_LOCAL_PTR_NULL})
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::StartPrimarySwitch
// coverage_boundary: 产品 IPC/权限、真实 Radio/参数和系统通知交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Primary, FormalC1StopBeforeFirstUpdatePermitRecoversTheOriginalCheck)
{
    DedicatedPrimaryTestFixture fixture(true);
    const auto &module = fixture.simModule_;
    const auto &input = fixture.simInput_;
    const auto oldSlot = input.simParameters_->simValues_.at(kPrimary);
    const auto oldIccid = input.simParameters_->simValues_.at(kIccid);
    const auto binding = module->FindBinding({1});
    ASSERT_TRUE(binding);
    ASSERT_TRUE(module->StartPrimarySwitch(Command(*binding)));
    ASSERT_EQ(input.simRadio_->simHistory_.size(), 2u);
    const auto evidence = fixture.VerifyAbortedRound();
    bool paused = false;
    input.simRadio_->simBeforeSendPermit_ = [&](const SimRadioSwitchRequest &request) {
        if (request.simPhase_ == 2) {
            paused = true;
            EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::CallbacksStillInFlight);
            EXPECT_FALSE(module->AcceptRadioProtocolRoundRecovery(evidence));
        }
    };
    ASSERT_TRUE(module->AcceptRadioDeviceResult(fixture.ReplyAt(0)));
    ASSERT_TRUE(module->AcceptRadioDeviceResult(fixture.ReplyAt(1)));
    ASSERT_TRUE(paused);
    ASSERT_EQ(input.simRadio_->simHistory_.size(), 2u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::DeviceEffectsUnresolved);
    auto updateStep = evidence;
    ++updateStep.simOriginalCheck_.simStep_;
    EXPECT_FALSE(module->AcceptRadioProtocolRoundRecovery(updateStep));
    ASSERT_TRUE(module->AcceptRadioProtocolRoundRecovery(evidence));
    EXPECT_EQ(input.simRadio_->simHistory_.size(), 2u);
    EXPECT_EQ(input.simParameters_->simValues_.at(kPrimary), oldSlot);
    EXPECT_EQ(input.simParameters_->simValues_.at(kIccid), oldIccid);
    EXPECT_EQ(input.simCompletion_->simResults_, std::vector<int32_t> {OHOS::Telephony::TELEPHONY_ERR_LOCAL_PTR_NULL});
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Primary.FormalC1PartialUpdateAfterStopRetainsWholeRoundAndRepublishesOriginalReceipt
// business: Primary 兼容入口与原请求完成 / Formal C1 Partial Update After Stop Retains Whole Round And Republishes Original Receipt
// preconditions: 双槽绑定和可控 Radio/参数/调用者条件
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::StartPrimarySwitch
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::StartPrimarySwitch → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain → SimModule::AcceptRadioProtocolRoundRecovery → SimModule::AcceptRadioDeviceResult
// test_doubles: RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeLegacyPrimaryWaitPort → SimLegacyPrimaryWaitPort（同步调用）
// assertions: EXPECT_TRUE(input.simCompletion_->simResults_.empty()) | EXPECT_EQ(input.simCompletion_->simResults_, std::vector<int32_t> {OHOS::Telephony::TELEPHONY_ERR_LOCAL_PTR_NULL}) | EXPECT_FALSE(module->AcceptRadioDeviceResult(update))
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::StartPrimarySwitch
// coverage_boundary: 产品 IPC/权限、真实 Radio/参数和系统通知交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Primary, FormalC1PartialUpdateAfterStopRetainsWholeRoundAndRepublishesOriginalReceipt)
{
    DedicatedPrimaryTestFixture fixture(true);
    const auto &module = fixture.simModule_;
    const auto &input = fixture.simInput_;
    const auto oldSlot = input.simParameters_->simValues_.at(kPrimary);
    const auto oldIccid = input.simParameters_->simValues_.at(kIccid);
    const auto binding = module->FindBinding({1});
    ASSERT_TRUE(binding);
    ASSERT_TRUE(module->StartPrimarySwitch(Command(*binding)));
    ASSERT_EQ(input.simRadio_->simHistory_.size(), 2u);
    const auto evidence = fixture.VerifyAbortedRound();
    bool paused = false;
    input.simRadio_->simBeforeSendPermit_ = [&](const SimRadioSwitchRequest &request) {
        if (request.simPhase_ == 2 && request.simTarget_ == SimSlotId {1}) {
            paused = true;
            EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::CallbacksStillInFlight);
            EXPECT_FALSE(module->AcceptRadioProtocolRoundRecovery(evidence));
            // An independent route loss can still prevent a member from reaching the modem.
            input.simRadio_->simRouting_.reset();
        }
    };
    ASSERT_TRUE(module->AcceptRadioDeviceResult(fixture.ReplyAt(0)));
    ASSERT_TRUE(module->AcceptRadioDeviceResult(fixture.ReplyAt(1)));
    ASSERT_TRUE(paused);
    ASSERT_EQ(input.simRadio_->simHistory_.size(), 3u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::DeviceEffectsUnresolved);
    auto update = fixture.ReplyAt(2, true);
    update.simCurrentStateVerified_ = true;
    ASSERT_TRUE(module->AcceptRadioDeviceResult(update));
    EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Quarantined);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::DeviceEffectsUnresolved);

    input.simDispatch_->simRejectOwnerPost_ = true;
    ASSERT_TRUE(module->AcceptRadioProtocolRoundRecovery(evidence));
    EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Available);
    EXPECT_TRUE(input.simCompletion_->simResults_.empty());
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::CallbacksStillInFlight);
    input.simDispatch_->simRejectOwnerPost_ = false;
    ASSERT_TRUE(module->FlushRadioOwnerDeliveries());
    EXPECT_EQ(input.simParameters_->simValues_.at(kPrimary), oldSlot);
    EXPECT_EQ(input.simParameters_->simValues_.at(kIccid), oldIccid);
    EXPECT_EQ(input.simCompletion_->simResults_, std::vector<int32_t> {OHOS::Telephony::TELEPHONY_ERR_LOCAL_PTR_NULL});
    EXPECT_FALSE(module->AcceptRadioDeviceResult(update));
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
    EXPECT_EQ(input.simRadio_->simHistory_.size(), 3u);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Primary.FormalC1SynchronousFirstCheckTimeoutRetainsFrozenUnsentMembers
// business: Primary 兼容入口与原请求完成 / Formal C1 Synchronous First Check Timeout Retains Frozen Unsent Members
// preconditions: 双槽绑定和可控 Radio/参数/调用者条件
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::StartPrimarySwitch
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::StartPrimarySwitch → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::AcceptPrimarySwitchTimeout → SimModule::StopAcceptingAndDrain → SimModule::AcceptRadioDeviceResult → SimModule::AcceptRadioProtocolRoundRecovery
// test_doubles: RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeLegacyPrimaryWaitPort → SimLegacyPrimaryWaitPort（同步调用）
// assertions: ASSERT_TRUE(module->AcceptRadioDeviceResult(check)) | EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Quarantined) | EXPECT_EQ(input.simCompletion_->simResults_, std::vector<int32_t> {OHOS::Telephony::TELEPHONY_ERR_LOCAL_PTR_NULL})
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::StartPrimarySwitch
// coverage_boundary: 产品 IPC/权限、真实 Radio/参数和系统通知交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Primary, FormalC1SynchronousFirstCheckTimeoutRetainsFrozenUnsentMembers)
{
    DedicatedPrimaryTestFixture fixture(true);
    const auto &module = fixture.simModule_;
    const auto &input = fixture.simInput_;
    const auto oldSlot = input.simParameters_->simValues_.at(kPrimary);
    const auto oldIccid = input.simParameters_->simValues_.at(kIccid);
    const auto binding = module->FindBinding({1});
    ASSERT_TRUE(binding);
    input.simRadio_->simBeforeSubmitReturn_ = [&] {
        if (input.simRadio_->simHistory_.size() == 1) {
            EXPECT_TRUE(module->AcceptPrimarySwitchTimeout(input.simRadio_->simHistory_[0].first.simStep_.simRequest_, 60000));
        }
    };
    ASSERT_TRUE(module->StartPrimarySwitch(Command(*binding)));
    ASSERT_EQ(input.simRadio_->simHistory_.size(), 1u);
    ASSERT_EQ(input.simRadio_->simHistory_[0].first.simRoundMembers_.size(), 2u);
    ASSERT_EQ(input.simCompletion_->simResults_.size(), 1u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::DeviceEffectsUnresolved);

    auto check = fixture.ReplyAt(0);
    check.simCurrentStateVerified_ = true;
    ASSERT_TRUE(module->AcceptRadioDeviceResult(check));
    EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Quarantined);
    auto evidence = fixture.VerifyAbortedRound();
    std::reverse(evidence.simMembers_.begin(), evidence.simMembers_.end());
    ASSERT_TRUE(module->AcceptRadioProtocolRoundRecovery(evidence));
    EXPECT_EQ(input.simParameters_->simValues_.at(kPrimary), oldSlot);
    EXPECT_EQ(input.simParameters_->simValues_.at(kIccid), oldIccid);
    EXPECT_EQ(input.simCompletion_->simResults_, std::vector<int32_t> {OHOS::Telephony::TELEPHONY_ERR_LOCAL_PTR_NULL});
    EXPECT_EQ(input.simRadio_->simHistory_.size(), 1u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Primary.FormalC1RecoveryProtectsOriginalStoreReceiptUntilCompletion
// business: Primary 兼容入口与原请求完成 / Formal C1 Recovery Protects Original Store Receipt Until Completion
// preconditions: 双槽绑定和可控 Radio/参数/调用者条件
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::StartPrimarySwitch
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::StartPrimarySwitch → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain → SimModule::AcceptRadioDeviceResult → SimModule::ReconcilePrimaryParameter → SimModule::AcceptRadioProtocolRoundRecovery
// test_doubles: RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeLegacyPrimaryWaitPort → SimLegacyPrimaryWaitPort（同步调用）
// assertions: EXPECT_EQ(input.simCompletion_->simResults_, std::vector<int32_t> {OHOS::Telephony::TELEPHONY_ERR_LOCAL_PTR_NULL}) | EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Available) | EXPECT_EQ(input.simCompletion_->simResults_.size(), 1u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::StartPrimarySwitch
// coverage_boundary: 产品 IPC/权限、真实 Radio/参数和系统通知交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Primary, FormalC1RecoveryProtectsOriginalStoreReceiptUntilCompletion)
{
    DedicatedPrimaryTestFixture fixture(true);
    const auto &module = fixture.simModule_;
    const auto &input = fixture.simInput_;
    auto &parameters = *input.simParameters_;
    const auto oldSlot = parameters.simValues_.at(kPrimary);
    const auto oldIccid = parameters.simValues_.at(kIccid);
    const auto binding = module->FindBinding({1});
    ASSERT_TRUE(binding);
    ASSERT_TRUE(module->StartPrimarySwitch(Command(*binding)));
    input.simRadio_->simBeforeSendPermit_ = [&](const SimRadioSwitchRequest &request) {
        if (request.simPhase_ == 2) {
            EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::CallbacksStillInFlight);
        }
    };
    ASSERT_TRUE(module->AcceptRadioDeviceResult(fixture.ReplyAt(0)));
    ASSERT_TRUE(module->AcceptRadioDeviceResult(fixture.ReplyAt(1)));
    ASSERT_EQ(input.simRadio_->simHistory_.size(), 2u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::DeviceEffectsUnresolved);
    parameters.simWriteResult_ = [](const std::string &key) {
        return key == kPrimary ? SimAssignmentParameterResult {-1, false} : SimAssignmentParameterResult {0, true};
    };
    std::optional<SimTrackedParameterOperation> originalWrite;
    input.simOutput_->simOnPrimaryPhaseDone_ = [&] {
        const auto receipt = module->ReadPrimaryProjectionReceipt();
        ASSERT_TRUE(receipt && receipt->simWrites_[1]);
        originalWrite = receipt->simWrites_[1]->simOperation_;
        parameters.simValues_[kPrimary] = oldSlot;
        parameters.simEvidence_ = SimTrackedParameterEvidence {*originalWrite, {{0, true}, SimEffectKnowledge::ConfirmedApplied}};
        EXPECT_FALSE(module->ReconcilePrimaryParameter(*originalWrite));
        EXPECT_TRUE(input.simCompletion_->simResults_.empty());
    };

    ASSERT_TRUE(module->AcceptRadioProtocolRoundRecovery(fixture.VerifyAbortedRound()));
    ASSERT_TRUE(originalWrite);
    EXPECT_EQ(parameters.simEvidenceReads_, 0u);
    EXPECT_EQ(input.simCompletion_->simResults_, std::vector<int32_t> {OHOS::Telephony::TELEPHONY_ERR_LOCAL_PTR_NULL});
    EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Available);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::BusinessEffectsUnresolved);
    EXPECT_TRUE(module->ReconcilePrimaryParameter(*originalWrite));
    EXPECT_EQ(parameters.simValues_.at(kPrimary), oldSlot);
    EXPECT_EQ(parameters.simValues_.at(kIccid), oldIccid);
    EXPECT_EQ(input.simCompletion_->simResults_.size(), 1u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Primary.FormalC1LateFailedCompleteDoesNotConsumeWholeRoundRecovery
// business: Primary 兼容入口与原请求完成 / Formal C1 Late Failed Complete Does Not Consume Whole Round Recovery
// preconditions: 双槽绑定和可控 Radio/参数/调用者条件
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::StartPrimarySwitch
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::StartPrimarySwitch → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::AcceptRadioDeviceResult → SimModule::AcceptPrimarySwitchTimeout → SimModule::StopAcceptingAndDrain → SimModule::AcceptRadioProtocolRoundRecovery
// test_doubles: RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeLegacyPrimaryWaitPort → SimLegacyPrimaryWaitPort（同步调用）
// assertions: ASSERT_EQ(sent.phase, 4u) | EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Quarantined) | EXPECT_EQ(input.simCompletion_->simResults_, std::vector<int32_t> {OHOS::Telephony::TELEPHONY_ERR_LOCAL_PTR_NULL})
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::StartPrimarySwitch
// coverage_boundary: 产品 IPC/权限、真实 Radio/参数和系统通知交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Primary, FormalC1LateFailedCompleteDoesNotConsumeWholeRoundRecovery)
{
    DedicatedPrimaryTestFixture fixture(true);
    const auto &module = fixture.simModule_;
    const auto &input = fixture.simInput_;
    const auto oldSlot = input.simParameters_->simValues_.at(kPrimary);
    const auto oldIccid = input.simParameters_->simValues_.at(kIccid);
    const auto binding = module->FindBinding({1});
    ASSERT_TRUE(binding);
    const auto request = module->StartPrimarySwitch(Command(*binding));
    ASSERT_TRUE(request);
    for (size_t index = 0; index < 2; ++index) {
        auto response = fixture.ReplyAt(index);
        response.simResult_.simEffect_ = SimEffectKnowledge::ConfirmedNotApplied;
        response.simResult_.simLegacyResult_ = OHOS::Telephony::TELEPHONY_ERR_LOCAL_PTR_NULL;
        ASSERT_TRUE(module->AcceptRadioDeviceResult(response));
    }
    ASSERT_EQ(input.simRadio_->simHistory_.size(), 4u);
    ASSERT_TRUE(module->AcceptPrimarySwitchTimeout(*request, 60000));
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::DeviceEffectsUnresolved);
    for (size_t index = 2; index < 4; ++index) {
        const auto &sent = input.simRadio_->simHistory_[index].first;
        ASSERT_EQ(sent.simPhase_, 4u);
        ASSERT_TRUE(sent.simPayload_);
        EXPECT_EQ(sent.simPayload_->simStatus_, SimRadioProtocolStatus::Fail);
        auto response = fixture.ReplyAt(index);
        response.simCurrentStateVerified_ = true;
        ASSERT_TRUE(module->AcceptRadioDeviceResult(response));
    }
    EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Quarantined);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::DeviceEffectsUnresolved);
    ASSERT_TRUE(module->AcceptRadioProtocolRoundRecovery(fixture.VerifyAbortedRound()));
    EXPECT_EQ(input.simParameters_->simValues_.at(kPrimary), oldSlot);
    EXPECT_EQ(input.simParameters_->simValues_.at(kIccid), oldIccid);
    EXPECT_EQ(input.simCompletion_->simResults_, std::vector<int32_t> {OHOS::Telephony::TELEPHONY_ERR_LOCAL_PTR_NULL});
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}


// SIM_TEST_FLOW_BEGIN
// id: AF2Primary.FormalC1CompleteReceiptedBeforeTimeoutStillAcceptsOriginalWholeRoundProof
// business: Primary 兼容入口与原请求完成 / Formal C1 Complete Receipted Before Timeout Still Accepts Original Whole Round Proof
// preconditions: 双槽绑定和可控 Radio/参数/调用者条件
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::StartPrimarySwitch
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::StartPrimarySwitch → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::AcceptRadioDeviceResult → SimModule::AcceptPrimarySwitchTimeout → SimModule::StopAcceptingAndDrain → SimModule::AcceptRadioProtocolRoundRecovery
// test_doubles: RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeLegacyPrimaryWaitPort → SimLegacyPrimaryWaitPort（同步调用）
// assertions: EXPECT_TRUE(pending.simAssignment_.primary.front().deviceEnded) | EXPECT_EQ(input.simCompletion_->simResults_, std::vector<int32_t> {OHOS::Telephony::TELEPHONY_ERR_LOCAL_PTR_NULL}) | EXPECT_TRUE(module->ReadCloseReceipt().simRadio_.endedRounds.empty())
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::StartPrimarySwitch
// coverage_boundary: 产品 IPC/权限、真实 Radio/参数和系统通知交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Primary, FormalC1CompleteReceiptedBeforeTimeoutStillAcceptsOriginalWholeRoundProof)
{
    DedicatedPrimaryTestFixture fixture(true);
    const auto &module = fixture.simModule_;
    const auto &input = fixture.simInput_;
    const auto oldSlot = input.simParameters_->simValues_.at(kPrimary);
    const auto oldIccid = input.simParameters_->simValues_.at(kIccid);
    const auto binding = module->FindBinding({1});
    ASSERT_TRUE(binding);
    const auto request = module->StartPrimarySwitch(Command(*binding));
    ASSERT_TRUE(request);
    for (size_t index = 0; index < 2; ++index) {
        auto response = fixture.ReplyAt(index);
        response.simResult_.simEffect_ = SimEffectKnowledge::ConfirmedNotApplied;
        response.simResult_.simLegacyResult_ = OHOS::Telephony::TELEPHONY_ERR_LOCAL_PTR_NULL;
        ASSERT_TRUE(module->AcceptRadioDeviceResult(response));
    }
    ASSERT_EQ(input.simRadio_->simHistory_.size(), 4u);
    input.simDispatch_->simDefer_ = true;
    ASSERT_TRUE(module->AcceptRadioDeviceResult(fixture.ReplyAt(2)));
    ASSERT_TRUE(module->AcceptRadioDeviceResult(fixture.ReplyAt(3)));
    EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Available);
    const auto check = input.simRadio_->simHistory_.front().first.simStep_;
    const auto receipted = module->ReadCloseReceipt();
    EXPECT_TRUE(receipted.simRadio_.simDevice_.empty());
    EXPECT_EQ(receipted.simRadio_.simEndedRounds_, std::vector<SimStepRef> {check});
    ASSERT_EQ(input.simDispatch_->PendingOwnerTasks(), 2u);
    ASSERT_TRUE(module->AcceptPrimarySwitchTimeout(*request, 60000));
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::CallbacksStillInFlight);
    input.simDispatch_->RunOwnerTasks();

    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::BusinessEffectsUnresolved);
    const auto pending = module->ReadCloseReceipt();
    ASSERT_EQ(pending.simAssignment_.simPrimary_.size(), 1u);
    EXPECT_TRUE(pending.simAssignment_.simPrimary_.front().simDeviceEnded_);
    auto incomplete = fixture.VerifyAbortedRound();
    incomplete.simResourcesReusable_ = false;
    EXPECT_FALSE(module->AcceptRadioProtocolRoundRecovery(incomplete));
    ASSERT_TRUE(module->AcceptRadioProtocolRoundRecovery(fixture.VerifyAbortedRound()));
    input.simDispatch_->RunOwnerTasks();
    EXPECT_EQ(input.simParameters_->simValues_.at(kPrimary), oldSlot);
    EXPECT_EQ(input.simParameters_->simValues_.at(kIccid), oldIccid);
    EXPECT_EQ(input.simCompletion_->simResults_, std::vector<int32_t> {OHOS::Telephony::TELEPHONY_ERR_LOCAL_PTR_NULL});
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
    EXPECT_TRUE(module->ReadCloseReceipt().simRadio_.simEndedRounds_.empty());
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Primary.FormalThreePhaseDeadlineAndLegacyWaitDenyAPausedOriginalSend
// business: Primary 兼容入口与原请求完成 / Formal Three Phase Deadline And Legacy Wait Deny A Paused Original Send
// preconditions: 双槽绑定和可控 Radio/参数/调用者条件
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetPrimarySlotId
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetPrimarySlotId → SimLegacyFacade::SetPrimarySlotId → SimTopologyService::ReadPrimaryTarget → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::AcceptPrimarySwitchTimeout → SimModule::StopAcceptingAndDrain
// test_doubles: RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeLegacyPrimaryWaitPort → SimLegacyPrimaryWaitPort（同步调用）
// assertions: EXPECT_EQ(fixture.simHost_->simAccountsChanged_, 0u) | EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Available)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetPrimarySlotId
// coverage_boundary: 产品 IPC/权限、真实 Radio/参数和系统通知交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Primary, FormalThreePhaseDeadlineAndLegacyWaitDenyAPausedOriginalSend)
{
    for (const bool protocol : {true, false}) {
        SCOPED_TRACE(protocol);
        DedicatedPrimaryTestFixture fixture(true);
        const auto module = fixture.simModule_;
        const auto previous = fixture.simInput_.simParameters_->simValues_;
        std::promise<SimRequestId> reached;
        auto original = reached.get_future();
        std::promise<void> release;
        auto permitCanRun = release.get_future();
        fixture.simInput_.simRadio_->simBeforeSendPermit_ = [&](const SimRadioSwitchRequest &request) {
            reached.set_value(request.simStep_.simRequest_);
            permitCanRun.wait();
        };
        auto caller = std::async(std::launch::async, [&] { return module->SetPrimarySlotId(1, {7}); });
        if (original.wait_for(std::chrono::seconds(3)) != std::future_status::ready) {
            release.set_value();
            FAIL() << "The first C1 CHECK never reached the original platform permission boundary";
        }
        const auto request = original.get();
        EXPECT_FALSE(module->AcceptPrimarySwitchTimeout(request, 45000));
        EXPECT_FALSE(module->AcceptPrimarySwitchTimeout(request, 59999));
        if (protocol) {
            fixture.simInput_.simDispatch_->Advance(44999);
            EXPECT_EQ(fixture.simInput_.simDispatch_->Audit().simDelivered_, 0u);
            EXPECT_EQ(fixture.simInput_.simDispatch_->Audit().simPending_, 1u);
            fixture.simInput_.simDispatch_->Advance(1);
            EXPECT_EQ(fixture.simInput_.simDispatch_->Audit().simDelivered_, 1u);
        } else {
            EXPECT_TRUE(module->AcceptPrimarySwitchTimeout(request, 60000));
            EXPECT_EQ(fixture.simInput_.simDispatch_->Audit().simCancelled_, 1u);
        }
        EXPECT_FALSE(module->AcceptPrimarySwitchTimeout(request, 60000));
        release.set_value();
        EXPECT_EQ(caller.get(), OHOS::Telephony::TELEPHONY_ERR_LOCAL_PTR_NULL);
        EXPECT_TRUE(fixture.simInput_.simRadio_->simHistory_.empty());
        EXPECT_EQ(fixture.simInput_.simParameters_->simValues_.at(kPrimary), previous.at(kPrimary));
        EXPECT_EQ(fixture.simInput_.simParameters_->simValues_.at(kIccid), previous.at(kIccid));
        EXPECT_EQ(fixture.simInput_.simParameters_->simValues_.at(kData), previous.at(kData));
        EXPECT_EQ(fixture.simHost_->simAccountsChanged_, 0u);
        EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Available);
        EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
    }
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Primary.FormalC1WaitFallbackKeepsOriginalCheckGroupUntilRecoveryAfterStop
// business: Primary 兼容入口与原请求完成 / Formal C1 Wait Fallback Keeps Original Check Group Until Recovery After Stop
// preconditions: 双槽绑定和可控 Radio/参数/调用者条件
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetPrimarySlotId
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetPrimarySlotId → SimLegacyFacade::SetPrimarySlotId → SimTopologyService::ReadPrimaryTarget → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain → SimModule::AcceptRadioDeviceResult
// test_doubles: RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeLegacyPrimaryWaitPort → SimLegacyPrimaryWaitPort（同步调用）
// assertions: EXPECT_FALSE(module->AcceptRadioDeviceResult(reply)) | EXPECT_TRUE(module->AcceptRadioDeviceResult(reply)) | EXPECT_EQ(fixture.simHost_->simAccountsChanged_, 0u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetPrimarySlotId
// coverage_boundary: 产品 IPC/权限、真实 Radio/参数和系统通知交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Primary, FormalC1WaitFallbackKeepsOriginalCheckGroupUntilRecoveryAfterStop)
{
    DedicatedPrimaryTestFixture fixture(true);
    const auto module = fixture.simModule_;
    const auto previous = fixture.simInput_.simParameters_->simValues_;
    auto caller = std::async(std::launch::async, [&] { return module->SetPrimarySlotId(1, {7}); });
    if (!fixture.simWait_->WaitUntilCallerIsWaiting()) {
        fixture.simWait_->Expire();
        FAIL() << "The formal C1 caller did not enter its original wait";
    }
    ASSERT_EQ(fixture.simInput_.simRadio_->simHistory_.size(), 2u);
    fixture.simWait_->Expire();
    EXPECT_EQ(caller.get(), OHOS::Telephony::TELEPHONY_ERR_LOCAL_PTR_NULL);
    EXPECT_EQ(fixture.simInput_.simDispatch_->Audit().simCancelled_, 1u);
    EXPECT_EQ(fixture.simInput_.simDispatch_->Audit().simDelivered_, 0u);
    EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Quarantined);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::DeviceEffectsUnresolved);
    for (size_t index = 0; index < 2; ++index) {
        auto reply = fixture.ReplyAt(index);
        reply.simResult_.simEffect_ = SimEffectKnowledge::ConfirmedNotApplied;
        reply.simResult_.simLegacyResult_ = OHOS::Telephony::TELEPHONY_ERR_LOCAL_PTR_NULL;
        EXPECT_FALSE(module->AcceptRadioDeviceResult(reply));
        reply.simCurrentStateVerified_ = true;
        EXPECT_TRUE(module->AcceptRadioDeviceResult(reply));
        EXPECT_FALSE(module->AcceptRadioDeviceResult(reply));
        if (index == 0) {
            EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::DeviceEffectsUnresolved);
            EXPECT_EQ(fixture.simInput_.simParameters_->simValues_.at(kPrimary), "1");
        }
    }
    EXPECT_EQ(fixture.simInput_.simParameters_->simValues_.at(kPrimary), previous.at(kPrimary));
    EXPECT_EQ(fixture.simInput_.simParameters_->simValues_.at(kIccid), previous.at(kIccid));
    EXPECT_EQ(fixture.simInput_.simRadio_->simHistory_.size(), 2u);
    EXPECT_EQ(fixture.simHost_->simAccountsChanged_, 0u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Primary.FormalC1BackgroundSuccessNotifiesOnceAfterOriginalCallerFails
// business: Primary 兼容入口与原请求完成 / Formal C1 Background Success Notifies Once After Original Caller Fails
// preconditions: 双槽绑定和可控 Radio/参数/调用者条件
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetPrimarySlotId
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetPrimarySlotId → SimLegacyFacade::SetPrimarySlotId → SimTopologyService::ReadPrimaryTarget → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::AcceptRadioDeviceResult → SimModule::StopAcceptingAndDrain
// test_doubles: RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeLegacyPrimaryWaitPort → SimLegacyPrimaryWaitPort（同步调用）
// assertions: EXPECT_EQ(fixture.simHost_->simAccountsChanged_, 1u) | EXPECT_EQ(module->ReadAssignment().lastPrimary, SimSlotId {1}) | EXPECT_EQ(module->ReadAssignment().lastData, SimSlotId {1})
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetPrimarySlotId
// coverage_boundary: 产品 IPC/权限、真实 Radio/参数和系统通知交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Primary, FormalC1BackgroundSuccessNotifiesOnceAfterOriginalCallerFails)
{
    DedicatedPrimaryTestFixture fixture(true);
    const auto module = fixture.simModule_;
    auto caller = std::async(std::launch::async, [&] { return module->SetPrimarySlotId(1, {7}); });
    if (!fixture.simWait_->WaitUntilCallerIsWaiting()) {
        fixture.simWait_->Expire();
        FAIL() << "The formal C1 caller did not enter its original wait";
    }
    ASSERT_NO_FATAL_FAILURE(fixture.FinishFailedCheck());
    EXPECT_EQ(caller.get(), OHOS::Telephony::TELEPHONY_ERR_LOCAL_PTR_NULL);
    EXPECT_EQ(fixture.simHost_->simAccountsChanged_, 0u);
    EXPECT_EQ(fixture.simInput_.simDispatch_->Audit().simPending_, 1u);
    fixture.simInput_.simRadio_->simRequiresDevice_ = true;
    fixture.simInput_.simDispatch_->Advance(999);
    const auto &commands = fixture.simInput_.simRadio_->simHistory_;
    ASSERT_EQ(commands.size(), 4u);
    const auto initial = commands.front().first;
    fixture.simInput_.simDispatch_->Advance(1);
    for (const uint32_t phase : {1u, 2u, 4u}) {
        const size_t first = phase == 1 ? 4u : phase == 2 ? 6u : 8u;
        ASSERT_EQ(commands.size(), first + 2);
        for (size_t member = 0; member < 2; ++member) {
            const auto request = commands[first + member].first;
            EXPECT_EQ(request.simMode_, SimPrimarySwitchMode::ThreePhaseProtocol);
            EXPECT_EQ(request.simPhase_, phase);
            EXPECT_EQ(request.simStep_.simRequest_, initial.simStep_.simRequest_);
            EXPECT_EQ(request.simStep_.simAttempt_, 1u);
            EXPECT_NE(request.simProtocolSession_, initial.simProtocolSession_);
            EXPECT_TRUE(module->AcceptRadioDeviceResult(fixture.ReplyAt(first + member, phase == 2)));
        }
    }
    EXPECT_EQ(fixture.simHost_->simAccountsChanged_, 1u);
    EXPECT_EQ(module->ReadAssignment().simLastPrimary_, SimSlotId {1});
    EXPECT_EQ(module->ReadAssignment().simLastData_, SimSlotId {1});
    EXPECT_EQ(fixture.simInput_.simDispatch_->Audit().simPending_, 0u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Primary.FormalC1RejectedRetryLeavesConfirmedOriginalRoundDrained
// business: Primary 兼容入口与原请求完成 / Formal C1 Rejected Retry Leaves Confirmed Original Round Drained
// preconditions: 双槽绑定和可控 Radio/参数/调用者条件
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetPrimarySlotId
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetPrimarySlotId → SimLegacyFacade::SetPrimarySlotId → SimTopologyService::ReadPrimaryTarget → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
// test_doubles: RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeLegacyPrimaryWaitPort → SimLegacyPrimaryWaitPort（同步调用）
// assertions: EXPECT_EQ(fixture.simInput_.simDispatch_->Audit().scheduled, 1u) | EXPECT_EQ(fixture.simInput_.simRadio_->simHistory_.size(), 4u) | EXPECT_EQ(fixture.simHost_->simAccountsChanged_, 0u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetPrimarySlotId
// coverage_boundary: 产品 IPC/权限、真实 Radio/参数和系统通知交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Primary, FormalC1RejectedRetryLeavesConfirmedOriginalRoundDrained)
{
    DedicatedPrimaryTestFixture fixture(true);
    fixture.simInput_.simDispatch_->simRejectRetryRegistration_ = true;
    const auto module = fixture.simModule_;
    auto caller = std::async(std::launch::async, [&] { return module->SetPrimarySlotId(1, {7}); });
    if (!fixture.simWait_->WaitUntilCallerIsWaiting()) {
        fixture.simWait_->Expire();
        FAIL() << "The formal C1 caller did not enter its original wait";
    }
    ASSERT_NO_FATAL_FAILURE(fixture.FinishFailedCheck());
    EXPECT_EQ(caller.get(), OHOS::Telephony::TELEPHONY_ERR_LOCAL_PTR_NULL);
    EXPECT_EQ(fixture.simInput_.simDispatch_->Audit().simPending_, 0u);
    EXPECT_EQ(fixture.simInput_.simDispatch_->Audit().simScheduled_, 1u);
    fixture.simInput_.simDispatch_->Advance(60000);
    EXPECT_EQ(fixture.simInput_.simRadio_->simHistory_.size(), 4u);
    EXPECT_EQ(fixture.simHost_->simAccountsChanged_, 0u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Primary.FormalC1ProtocolDeadlineCannotConsumeTheOriginalStoreRestore
// business: Primary 兼容入口与原请求完成 / Formal C1 Protocol Deadline Cannot Consume The Original Store Restore
// preconditions: 双槽绑定和可控 Radio/参数/调用者条件
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetPrimarySlotId
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetPrimarySlotId → SimLegacyFacade::SetPrimarySlotId → SimTopologyService::ReadPrimaryTarget → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::AcceptRadioDeviceResult → SimModule::StopAcceptingAndDrain
// test_doubles: RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeLegacyPrimaryWaitPort → SimLegacyPrimaryWaitPort（同步调用）
// assertions: EXPECT_TRUE(module->AcceptRadioDeviceResult(reply)) | EXPECT_TRUE(module->AcceptRadioDeviceResult(fixture.ReplyAt(6))) | EXPECT_EQ(fixture.simHost_->simAccountsChanged_, 0u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetPrimarySlotId
// coverage_boundary: 产品 IPC/权限、真实 Radio/参数和系统通知交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Primary, FormalC1ProtocolDeadlineCannotConsumeTheOriginalStoreRestore)
{
    DedicatedPrimaryTestFixture fixture(true);
    const auto module = fixture.simModule_;
    auto caller = std::async(std::launch::async, [&] { return module->SetPrimarySlotId(1, {7}); });
    if (!fixture.simWait_->WaitUntilCallerIsWaiting()) {
        fixture.simWait_->Expire();
        FAIL() << "The formal C1 caller did not enter its original wait";
    }
    ASSERT_NO_FATAL_FAILURE(fixture.FinishFailedCheck());
    EXPECT_EQ(caller.get(), OHOS::Telephony::TELEPHONY_ERR_LOCAL_PTR_NULL);
    fixture.simInput_.simDispatch_->Advance(1000);
    ASSERT_EQ(fixture.simInput_.simRadio_->simHistory_.size(), 6u);
    for (size_t index = 4; index < 6; ++index) {
        auto reply = fixture.ReplyAt(index);
        reply.simResult_.simEffect_ = SimEffectKnowledge::ConfirmedNotApplied;
        reply.simResult_.simLegacyResult_ = OHOS::Telephony::TELEPHONY_ERR_LOCAL_PTR_NULL;
        EXPECT_TRUE(module->AcceptRadioDeviceResult(reply));
    }
    ASSERT_EQ(fixture.simInput_.simRadio_->simHistory_.size(), 8u);
    EXPECT_TRUE(module->AcceptRadioDeviceResult(fixture.ReplyAt(6)));

    std::promise<void> entered;
    auto restoring = entered.get_future();
    std::promise<void> release;
    auto writeCanReturn = release.get_future();
    bool blocked = false;
    fixture.simInput_.simParameters_->simWriteResult_ = [&](const std::string &key) {
        if (key == kPrimary && !blocked) {
            blocked = true;
            entered.set_value();
            writeCanReturn.wait();
        }
        return SimAssignmentParameterResult {0, true};
    };
    const auto end = fixture.ReplyAt(7);
    auto response = std::async(std::launch::async, [&] { return module->AcceptRadioDeviceResult(end); });
    if (restoring.wait_for(std::chrono::seconds(3)) != std::future_status::ready) {
        release.set_value();
        FAIL() << "The final C1 response never reached the original Store restoration";
    }
    EXPECT_EQ(fixture.simInput_.simDispatch_->Audit().simPending_, 0u);
    fixture.simInput_.simDispatch_->Advance(45000);
    EXPECT_EQ(fixture.simInput_.simDispatch_->Audit().simDelivered_, 1u);
    release.set_value();
    EXPECT_TRUE(response.get());
    EXPECT_EQ(fixture.simInput_.simRadio_->simHistory_.size(), 8u);
    EXPECT_EQ(fixture.simInput_.simParameters_->simValues_.at(kPrimary), "0");
    EXPECT_EQ(fixture.simInput_.simDispatch_->Audit().simPending_, 1u);
    EXPECT_EQ(fixture.simHost_->simAccountsChanged_, 0u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Primary.DedicatedSwitchAwaitsOriginalCompletionThroughFormalModule
// business: Primary 兼容入口与原请求完成 / Dedicated Switch Awaits Original Completion Through Formal Module
// preconditions: 双槽绑定和可控 Radio/参数/调用者条件
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetPrimarySlotId
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetPrimarySlotId → SimLegacyFacade::SetPrimarySlotId → SimTopologyService::ReadPrimaryTarget → SimAssignmentService::StartPrimarySwitch → PlanPrimarySwitch → SimAssignmentService::SubmitRadioOutsideCommit → SimResourceRadioRuntime::SwitchPrimaryRadio ⇢ 后续输入/回执：SimModule::AcceptRadioDeviceResult → SimResourceRadioRuntime::AcceptDeviceResult → SimAssignmentService::AcceptRadioStep
// test_doubles: RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeLegacyPrimaryWaitPort → SimLegacyPrimaryWaitPort（同步调用）
// assertions: EXPECT_EQ(module->ReadAssignment().lastPrimary, SimSlotId {1}) | EXPECT_EQ(module->ReadAssignment().lastData, SimSlotId {1}) | EXPECT_FALSE(module->AcceptRadioDeviceResult(reply))
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetPrimarySlotId | role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch | device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::SwitchPrimaryRadio | device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::AcceptDeviceResult | role_assignment/assignment_service.cpp#SimAssignmentService::AcceptRadioStep
// coverage_boundary: 产品 IPC/权限、真实 Radio/参数和系统通知交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Primary, DedicatedSwitchAwaitsOriginalCompletionThroughFormalModule)
{
    DedicatedPrimaryTestFixture fixture;
    const auto module = fixture.simModule_;
    auto caller = std::async(std::launch::async, [&] { return module->SetPrimarySlotId(1, {7}); });
    if (!fixture.simWait_->WaitUntilCallerIsWaiting()) {
        fixture.simWait_->Expire();
        FAIL() << "The formal compatible Primary entry never awaited its original device result";
    }
    ASSERT_TRUE(fixture.simInput_.simRadio_->simSent_);
    const auto &request = fixture.simInput_.simRadio_->simSent_->first;
    EXPECT_EQ(request.simMode_, SimPrimarySwitchMode::WithoutModemRestart);
    EXPECT_EQ(request.simStep_.simRequest_.simEpoch_, module->Epoch());
    ASSERT_TRUE(request.simMember_);
    EXPECT_EQ(request.simMember_->simNativeMember_, 200u);
    EXPECT_EQ(request.simTarget_, SimSlotId {1});
    EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::InFlight);
    EXPECT_FALSE(module->ReadAssignment().simLastPrimary_);
    EXPECT_EQ(module->SetDefaultCellularDataSlotId(1, {7}), OHOS::Telephony::TELEPHONY_ERR_FAIL);
    EXPECT_EQ(module->SetDefaultVoiceSlotId(0, {7}), 0);
    EXPECT_EQ(module->ReadAssignment().simDefaultVoice_, SimSubscriptionId {40});
    const auto reply = fixture.Reply(SimEffectKnowledge::ConfirmedApplied, 0);
    EXPECT_TRUE(module->AcceptRadioDeviceResult(reply));
    EXPECT_EQ(caller.get(), 0);

    EXPECT_EQ(fixture.simHost_->simAccountsChanged_, 2u);
    EXPECT_EQ(module->ReadAssignment().simLastPrimary_, SimSlotId {1});
    EXPECT_EQ(module->ReadAssignment().simLastData_, SimSlotId {1});
    EXPECT_EQ(fixture.simInput_.simParameters_->simWrites_, (std::vector<std::pair<std::string, std::string>> {
        {kPreference, "true"}, {kPrimary, "1"}, {kIccid, kEncoded1}, {kData, "1"}}));
    EXPECT_FALSE(module->AcceptRadioDeviceResult(reply));
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Primary.FormalDedicatedSwitchRetainsStoreReceiptDiscoveredAfterStartReturns
// business: Primary 兼容入口与原请求完成 / Formal Dedicated Switch Retains Store Receipt Discovered After Start Returns
// preconditions: 双槽绑定和可控 Radio/参数/调用者条件
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::StartPrimarySwitch
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::StartPrimarySwitch → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::AcceptRadioDeviceResult → SimModule::StopAcceptingAndDrain → SimModule::ReconcilePrimaryParameter
// test_doubles: RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeLegacyPrimaryWaitPort → SimLegacyPrimaryWaitPort（同步调用）
// assertions: EXPECT_EQ(receipt->request, *original) | EXPECT_EQ(receipt->outstanding, SimAssignmentService::SimPrimaryProjectionStage::PrimaryParameters) | EXPECT_FALSE(module->StartPrimarySwitch(Command(*binding)))
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::StartPrimarySwitch
// coverage_boundary: 产品 IPC/权限、真实 Radio/参数和系统通知交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Primary, FormalDedicatedSwitchRetainsStoreReceiptDiscoveredAfterStartReturns)
{
    DedicatedPrimaryTestFixture fixture;
    const auto module = fixture.simModule_;
    const auto binding = module->FindBinding({1});
    ASSERT_TRUE(binding);
    fixture.simInput_.simParameters_->simWriteResult_ = [](const std::string &key) {
        return key == kIccid ? SimAssignmentParameterResult {-1, false} : SimAssignmentParameterResult {0, true};
    };
    const auto original = module->StartPrimarySwitch(Command(*binding));
    ASSERT_TRUE(original);
    EXPECT_FALSE(module->ReadPrimaryProjectionReceipt());
    ASSERT_TRUE(fixture.simInput_.simRadio_->simSent_);
    EXPECT_TRUE(module->AcceptRadioDeviceResult(fixture.Reply(SimEffectKnowledge::ConfirmedApplied, 0)));
    EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Available);

    const auto receipt = module->ReadPrimaryProjectionReceipt();
    ASSERT_TRUE(receipt);
    EXPECT_EQ(receipt->simRequest_, *original);
    EXPECT_EQ(receipt->simOutstanding_, SimAssignmentService::SimPrimaryProjectionStage::PrimaryParameters);
    const auto write = receipt->simWrites_[static_cast<size_t>(SimTrackedParameterKey::PrimaryIccid)];
    ASSERT_TRUE(write);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::BusinessEffectsUnresolved);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::BusinessEffectsUnresolved);
    EXPECT_FALSE(module->StartPrimarySwitch(Command(*binding)));
    EXPECT_FALSE(module->ReconcilePrimaryParameter(write->simOperation_));

    fixture.simInput_.simParameters_->simValues_[kIccid] = kEncoded1;
    fixture.simInput_.simParameters_->simEvidence_ = SimTrackedParameterEvidence {write->simOperation_,
        {{0, true}, SimEffectKnowledge::ConfirmedApplied}};
    EXPECT_TRUE(module->ReconcilePrimaryParameter(write->simOperation_));
    EXPECT_FALSE(module->ReadPrimaryProjectionReceipt());
    EXPECT_TRUE(fixture.simInput_.simOutput_->simEvents_.empty());
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Primary.FormalDedicatedSwitchHandlesReplyBeforeSubmitReturns
// business: Primary 兼容入口与原请求完成 / Formal Dedicated Switch Handles Reply Before Submit Returns
// preconditions: 双槽绑定和可控 Radio/参数/调用者条件
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetPrimarySlotId
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetPrimarySlotId → SimLegacyFacade::SetPrimarySlotId → SimTopologyService::ReadPrimaryTarget → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::AcceptRadioDeviceResult → SimModule::StopAcceptingAndDrain
// test_doubles: RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeLegacyPrimaryWaitPort → SimLegacyPrimaryWaitPort（同步调用）
// assertions: EXPECT_EQ(fixture.simHost_->simAccountsChanged_, 1u) | EXPECT_EQ(module->ReadAssignment().lastPrimary, SimSlotId {1}) | EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Available)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetPrimarySlotId
// coverage_boundary: 产品 IPC/权限、真实 Radio/参数和系统通知交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Primary, FormalDedicatedSwitchHandlesReplyBeforeSubmitReturns)
{
    DedicatedPrimaryTestFixture fixture;
    const auto module = fixture.simModule_;
    fixture.simInput_.simRadio_->simBeforeSubmitReturn_ = [&] {
        EXPECT_TRUE(module->AcceptRadioDeviceResult(fixture.Reply(SimEffectKnowledge::ConfirmedApplied, 0)));
        EXPECT_EQ(fixture.simInput_.simParameters_->simWrites_.size(), 1u);
        EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::InFlight);
    };

    EXPECT_EQ(module->SetPrimarySlotId(1, {7}), 0);
    EXPECT_EQ(fixture.simHost_->simAccountsChanged_, 1u);
    EXPECT_EQ(module->ReadAssignment().simLastPrimary_, SimSlotId {1});
    EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Available);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Primary.FormalDedicatedTimeoutClosesOnlyAfterOriginalDeviceRecovery
// business: Primary 兼容入口与原请求完成 / Formal Dedicated Timeout Closes Only After Original Device Recovery
// preconditions: 双槽绑定和可控 Radio/参数/调用者条件
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetPrimarySlotId
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetPrimarySlotId → SimLegacyFacade::SetPrimarySlotId → SimTopologyService::ReadPrimaryTarget → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain → SimModule::AcceptRadioDeviceResult
// test_doubles: RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeLegacyPrimaryWaitPort → SimLegacyPrimaryWaitPort（同步调用）
// assertions: EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Available) | EXPECT_EQ(fixture.simHost_->simAccountsChanged_, 0u) | EXPECT_EQ(fixture.simInput_.simParameters_->simWrites_.size(), 1u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetPrimarySlotId
// coverage_boundary: 产品 IPC/权限、真实 Radio/参数和系统通知交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Primary, FormalDedicatedTimeoutClosesOnlyAfterOriginalDeviceRecovery)
{
    DedicatedPrimaryTestFixture fixture;
    fixture.simInput_.simRadio_->simDisposition_ = SimRadioSubmitDisposition::HandoffUnknown;
    const auto module = fixture.simModule_;
    auto caller = std::async(std::launch::async, [&] { return module->SetPrimarySlotId(1, {7}); });
    if (!fixture.simWait_->WaitUntilCallerIsWaiting()) {
        fixture.simWait_->Expire();
        FAIL() << "The formal Primary entry never awaited the still unclassified device effect";
    }
    EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Quarantined);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::CallbacksStillInFlight);
    fixture.simWait_->Expire();
    EXPECT_EQ(caller.get(), OHOS::Telephony::TELEPHONY_ERR_LOCAL_PTR_NULL);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::DeviceEffectsUnresolved);

    ASSERT_TRUE(fixture.simInput_.simRadio_->simSent_);
    const auto status = OHOS::Telephony::TELEPHONY_ERR_LOCAL_PTR_NULL;
    EXPECT_FALSE(module->AcceptRadioDeviceResult(fixture.Reply(SimEffectKnowledge::ConfirmedNotApplied, status)));
    EXPECT_TRUE(module->AcceptRadioDeviceResult(fixture.Reply(SimEffectKnowledge::ConfirmedNotApplied, status, true)));
    EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Available);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
    EXPECT_EQ(fixture.simHost_->simAccountsChanged_, 0u);
    EXPECT_EQ(fixture.simInput_.simParameters_->simWrites_.size(), 1u);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Primary.OriginalRadioDeliverySurvivesUnacknowledgedOwnerPost
// business: Primary 兼容入口与原请求完成 / Original Radio Delivery Survives Unacknowledged Owner Post
// preconditions: 双槽绑定和可控 Radio/参数/调用者条件
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::StartPrimarySwitch
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::StartPrimarySwitch → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::AcceptRadioDeviceResult → SimModule::StopAcceptingAndDrain
// test_doubles: RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_TRUE(fixture.simInput_.simCompletion_->simResults_.empty()) | EXPECT_EQ(fixture.simInput_.simCompletion_->simResults_, std::vector<int32_t> {0}) | EXPECT_EQ(module->ReadAssignment().lastPrimary, SimSlotId {1})
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::StartPrimarySwitch
// coverage_boundary: 产品 IPC/权限、真实 Radio/参数和系统通知交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Primary, OriginalRadioDeliverySurvivesUnacknowledgedOwnerPost)
{
    for (const bool accepted : {false, true}) {
        SCOPED_TRACE(accepted);
        DedicatedPrimaryTestFixture fixture;
        const auto &module = fixture.simModule_;
        const auto binding = module->FindBinding({1});
        ASSERT_TRUE(binding);
        ASSERT_TRUE(module->StartPrimarySwitch(Command(*binding)));
        auto &dispatch = *fixture.simInput_.simDispatch_;
        dispatch.simDefer_ = true;
        dispatch.simFailNextOwnerPost_ = !accepted;
        dispatch.simFailNextOwnerPostAfterEnqueue_ = accepted;
        const auto original = fixture.Reply(SimEffectKnowledge::ConfirmedApplied, 0);

        EXPECT_FALSE(module->AcceptRadioDeviceResult(original)); // Owner post was not acknowledged.
        EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Available);
        EXPECT_TRUE(fixture.simInput_.simCompletion_->simResults_.empty());
        EXPECT_EQ(module->FlushRadioOwnerDeliveries(), !accepted);
        EXPECT_EQ(dispatch.PendingOwnerTasks(), 1u);
        dispatch.RunOwnerTasks();
        EXPECT_TRUE(module->FlushRadioOwnerDeliveries());
        EXPECT_EQ(dispatch.PendingOwnerTasks(), 0u);
        EXPECT_EQ(fixture.simInput_.simCompletion_->simResults_, std::vector<int32_t> {0});
        EXPECT_EQ(module->ReadAssignment().simLastPrimary_, SimSlotId {1});
        EXPECT_FALSE(module->AcceptRadioDeviceResult(original));
        dispatch.simDefer_ = false;
        EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
    }
}

namespace {
/**
 * @brief Legacy PIN host recorder with manually executed asynchronous tasks.
 *
 * It retains callback tokens, task closures, result transfers, and credential
 * observations but never decides PIN policy or generates device evidence.
 */
class RecordingLegacyPinHostPort final : public SimLegacyPinHostPort {
public:
    struct Result {
        uint64_t simCallback_;
        int32_t simStatus_;
        std::optional<int32_t> simUnlockResult_;
        int32_t simRemaining_;
    };
    std::optional<SimCompletionId> RetainPinCallback(SimLegacyCallbackRef callback) override
    {
        return callback.simToken_ == 0 ? std::nullopt : std::optional<SimCompletionId> {{callback.simToken_}};
    }
    void ReleasePinCallback(SimCompletionId) override { ++simReleased_; }
    bool PostPinTask(std::function<void()> task) override
    {
        if (!simAcceptTasks_) { return false; }
        simTasks_.push_back(std::move(task));
        return true;
    }
    int32_t PinError(SimLegacyPinError error) const override
    {
        using namespace OHOS::Telephony;
        switch (error) {
            case SimLegacyPinError::Unavailable: return TELEPHONY_ERR_LOCAL_PTR_NULL;
            case SimLegacyPinError::RilFailure: return TELEPHONY_ERR_RIL_CMD_FAIL;
            case SimLegacyPinError::WaitExpired: return CORE_ERR_SIM_CARD_UPDATE_FAILED;
            case SimLegacyPinError::NoCard: return TELEPHONY_ERR_NO_SIM_CARD;
        }
        return TELEPHONY_ERR_FAIL;
    }
    void TransferOriginalPinResult(SimCompletionId callback, int32_t status,
        std::optional<int32_t> unlockResult, int32_t remaining) override
    { simResults_.push_back({callback.simValue_, status, unlockResult, remaining}); }
    void CacheSuccessfulPinCredential(
        const SimSessionRef &session, SimPinCredentialKind kind, const std::u16string &credential) override
    { simCredentials_.push_back({session, kind, credential}); }
    void NotifyPinStateChanged(const SimSessionRef &session) override { simChanged_.push_back(session); }
    void RunNext()
    {
        ASSERT_FALSE(simTasks_.empty());
        auto task = std::move(simTasks_.front());
        simTasks_.erase(simTasks_.begin());
        task();
    }

    bool simAcceptTasks_ {true};
    size_t simReleased_ {0};
    std::vector<std::function<void()>> simTasks_;
    std::vector<Result> simResults_;
    std::vector<SimSessionRef> simChanged_;
    struct Credential {
        SimSessionRef simSession_;
        SimPinCredentialKind simKind_;
        std::u16string simCredential_;
    };
    std::vector<Credential> simCredentials_;
};

/**
 * @brief Deterministic PIN/PUK transport fake with controllable device evidence.
 *
 * It records original credentials and routes. Reply helpers describe a test
 * receipt only and do not prove a real card accepted or finished the command.
 */
class FakePinIoPort final : public SimPinIoPort {
public:
    struct PukCommand {
        SimCardCommandTicket simTicket_;
        std::u16string simPuk_;
        std::u16string simNewPin_;
    };
    explicit FakePinIoPort(std::optional<SimResourceKey> resource = std::nullopt)
        : simResource_(std::move(resource)) {}
    std::vector<SimResourceKey> InitialResources() const override
    {
        if (simResource_) { return {*simResource_}; }
        return {{"primary-shared"}, {"other-card-ef"}};
    }
    SimPinRouteResult ResolvePinRoute(SimSlotId slot) override
    {
        if (simRouteFailure_) { return *simRouteFailure_; }
        const auto resource = simResource_.value_or(SimResourceKey {
            slot == SimSlotId {1} ? "primary-shared" : "other-card-ef"});
        return SimPinIoRoute {{slot, "USIM"}, {resource}};
    }
    bool SubmitUnlockPin(const SimCardCommandTicket &ticket, const std::u16string &pin) override
    {
        simCommands_.emplace_back(ticket, pin);
        if (simOnSubmit_) {
            simOnSubmit_(Reply(simCommands_.size() - 1, SimPinReplyStatus::Unlocked, 3));
        }
        return true;
    }
    bool SubmitUnlockPuk(const SimCardCommandTicket &ticket, const std::u16string &puk,
        const std::u16string &newPin) override
    {
        simPukCommands_.push_back({ticket, puk, newPin});
        return simAcceptPukCommands_;
    }
    SimCardCommandEvidence Reply(size_t index, SimPinReplyStatus status, int32_t remaining) const
    {
        return ReplyFor(simCommands_.at(index).first, status, remaining);
    }
    SimCardCommandEvidence PukReply(size_t index, SimPinReplyStatus status, int32_t remaining) const
    {
        return ReplyFor(simPukCommands_.at(index).simTicket_, status, remaining);
    }
    std::vector<std::pair<SimCardCommandTicket, std::u16string>> simCommands_;
    std::vector<PukCommand> simPukCommands_;
    bool simAcceptPukCommands_ {true};
    std::optional<SimPinRouteFailure> simRouteFailure_;
    std::function<void(const SimCardCommandEvidence &)> simOnSubmit_;
private:
    static SimCardCommandEvidence ReplyFor(const SimCardCommandTicket &ticket, SimPinReplyStatus status, int32_t remaining)
    {
        auto effect = status == SimPinReplyStatus::Unlocked ? SimEffectKnowledge::ConfirmedApplied :
            status == SimPinReplyStatus::TimedOut ? SimEffectKnowledge::Unknown : SimEffectKnowledge::ConfirmedNotApplied;
        const bool ended = status != SimPinReplyStatus::TimedOut;
        return {ticket, effect, ended, ended, ended, false, SimPinReply {status, remaining}};
    }
    const std::optional<SimResourceKey> simResource_;
};

/** @brief Live module fixture for formal PIN/PUK entry and manually delivered replies. */
struct PinIoTestFixture {
    std::shared_ptr<RecordingLegacyPrimaryHostPort> simPermission_ = std::make_shared<RecordingLegacyPrimaryHostPort>();
    std::shared_ptr<RecordingLegacyPinHostPort> simHost_ = std::make_shared<RecordingLegacyPinHostPort>();
    std::shared_ptr<FakePinIoPort> simIo_ = std::make_shared<FakePinIoPort>();
    LiveCardDiscoveryTestFixture simLive_;

    explicit PinIoTestFixture(std::shared_ptr<SimEfIoPort> iccid = {})
        : simLive_(simPermission_, {}, {}, {}, {}, {}, std::move(iccid), simIo_, simHost_) {}

    std::optional<SimSessionRef> ObserveLocked(SimSlotId slot, uint64_t generation = 1)
    {
        auto session = simLive_.simModule_->ObserveCardApplication({slot, "USIM"}, generation);
        EXPECT_TRUE(session && simLive_.simModule_->ObservePinLocked(*session));
        return session;
    }
};
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: AF2UnlockPin.WrongThenSuccessfulUsesOriginalApiContract
// business: PIN 解锁和兼容回执 / Wrong Then Successful Uses Original Api Contract
// preconditions: 受控会话、锁状态和 PIN 设备回执
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::UnlockPin
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::UnlockPin → SimModule::QueuePinEntry → SimPinUnlockRuntime::Unlock → SimPinUnlockRuntime::UnlockCard ⇢ 后续输入/回执：SimModule::AcceptPinIoEvidence → SimModule::StopAcceptingAndDrain
// test_doubles: FakePinIoPort → SimPinIoPort；RecordingLegacyPinHostPort → SimLegacyPinHostPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort
// assertions: EXPECT_EQ(module->ReadLockState(*session), SimCardLockState::Locked) | EXPECT_EQ(module->ReadLockState(*session), SimCardLockState::NotReady)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::UnlockPin
// coverage_boundary: 真实 SIM PIN 和产品回调传输
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2UnlockPin, WrongThenSuccessfulUsesOriginalApiContract)
{
    using namespace SimGuard;
    PinIoTestFixture fixture;
    auto &module = fixture.simLive_.simModule_;
    const auto session = fixture.ObserveLocked({0});
    ASSERT_TRUE(session);
    size_t call = 0;
    ExerciseWrongThenSuccessfulPin([&](const char *pin) {
        const std::string value(pin);
        EXPECT_EQ(module->UnlockPin(0, std::u16string(value.begin(), value.end()), {7}, {40 + call}), 0);
        fixture.simHost_->RunNext();
        const auto status = call == 0 ? SimPinReplyStatus::Incorrect : SimPinReplyStatus::Unlocked;
        EXPECT_TRUE(module->AcceptPinIoEvidence(fixture.simIo_->Reply(call, status, call == 0 ? 2 : 3)));
        const auto &result = fixture.simHost_->simResults_.at(call++);
        const auto legacy = !result.simUnlockResult_ ? Unlock::Failure :
            *result.simUnlockResult_ == 0 ? Unlock::Ok : Unlock::Incorrect;
        return UnlockResult {result.simStatus_, legacy, result.simRemaining_};
    }, [&] { EXPECT_EQ(module->ReadLockState(*session), SimCardLockState::Locked); });
    EXPECT_EQ(module->ReadLockState(*session), SimCardLockState::NotReady);
    ASSERT_EQ(fixture.simHost_->simCredentials_.size(), 1u);
    EXPECT_EQ(fixture.simHost_->simCredentials_.front().simSession_, *session);
    EXPECT_EQ(fixture.simHost_->simCredentials_.front().simKind_, SimPinCredentialKind::PinEnable);
    EXPECT_EQ(fixture.simHost_->simCredentials_.front().simCredential_, u"1234");
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2UnlockPuk.WrongThenSuccessfulUsesOriginalApiContract
// business: PUK 解锁和原设备请求 / Wrong Then Successful Uses Original Api Contract
// preconditions: 受控会话、锁状态和 PUK 设备回执
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::UnlockPuk
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::UnlockPuk → SimModule::QueuePinEntry → SimPinUnlockRuntime::UnlockPuk → SimPinUnlockRuntime::UnlockCard ⇢ 后续输入/回执：SimModule::AcceptPinIoEvidence → SimModule::StopAcceptingAndDrain
// test_doubles: FakePinIoPort → SimPinIoPort；RecordingLegacyPinHostPort → SimLegacyPinHostPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort
// assertions: EXPECT_EQ(fixture.simHost_->simResults_.size(), 2u) | EXPECT_TRUE(fixture.simIo_->simCommands_.empty()) | EXPECT_FALSE(module->FindBinding({0}))
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::UnlockPuk
// coverage_boundary: 真实 SIM PUK 和产品回调传输
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2UnlockPuk, WrongThenSuccessfulUsesOriginalApiContract)
{
    using namespace SimGuard;
    PinIoTestFixture fixture;
    const auto &module = fixture.simLive_.simModule_;
    const auto session = fixture.ObserveLocked({0});
    ASSERT_TRUE(session);
    ASSERT_FALSE(module->FindBinding({0}));
    size_t call = 0;

    ExerciseWrongThenSuccessfulPuk([&](const char *newPin, const char *puk) {
        const std::string pinValue(newPin);
        const std::string pukValue(puk);
        const std::u16string expectedPin(pinValue.begin(), pinValue.end());
        const std::u16string expectedPuk(pukValue.begin(), pukValue.end());
        EXPECT_EQ(module->UnlockPuk(0, expectedPin, expectedPuk, {7}, {40 + call}), 0);
        EXPECT_EQ(fixture.simIo_->simPukCommands_.size(), call);
        fixture.simHost_->RunNext();
        const auto &sent = fixture.simIo_->simPukCommands_.at(call);
        EXPECT_EQ(sent.simTicket_.simKind_, SimCardCommandKind::UnlockPuk);
        EXPECT_EQ(sent.simTicket_.simSession_, *session);
        EXPECT_EQ(sent.simPuk_, expectedPuk);
        EXPECT_EQ(sent.simNewPin_, expectedPin);
        const auto status = sent.simPuk_ == u"12345678" ?
            SimPinReplyStatus::Unlocked : SimPinReplyStatus::Incorrect;
        EXPECT_TRUE(module->AcceptPinIoEvidence(fixture.simIo_->PukReply(call, status, 7)));
        const auto &result = fixture.simHost_->simResults_.at(call);
        EXPECT_EQ(result.simCallback_, 40u + call);
        ++call;
        const auto legacy = result.simUnlockResult_ == 0 ? Unlock::Ok :
            result.simUnlockResult_ == -1 ? Unlock::Incorrect : Unlock::Failure;
        return UnlockResult {result.simStatus_, legacy, result.simRemaining_};
    }, [&] {
        EXPECT_EQ(module->ReadLockState(*session), SimCardLockState::Locked);
        EXPECT_TRUE(fixture.simHost_->simChanged_.empty());
    });
    EXPECT_EQ(module->ReadLockState(*session), SimCardLockState::NotReady);
    EXPECT_EQ(fixture.simHost_->simChanged_, std::vector<SimSessionRef> {*session});
    EXPECT_EQ(fixture.simHost_->simResults_.size(), 2u);
    ASSERT_EQ(fixture.simHost_->simCredentials_.size(), 1u);
    EXPECT_EQ(fixture.simHost_->simCredentials_.front().simSession_, *session);
    EXPECT_EQ(fixture.simHost_->simCredentials_.front().simKind_, SimPinCredentialKind::PinAlter);
    EXPECT_EQ(fixture.simHost_->simCredentials_.front().simCredential_, u"2468");
    EXPECT_TRUE(fixture.simIo_->simCommands_.empty());
    EXPECT_FALSE(module->FindBinding({0}));
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2UnlockPuk.ConfirmsOnlyOriginalCommandAndRetainsSharedResourceUntilDeviceEnd
// business: PUK 解锁和原设备请求 / Confirms Only Original Command And Retains Shared Resource Until Device End
// preconditions: 受控会话、锁状态和 PUK 设备回执
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::UnlockPuk
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::UnlockPuk → SimModule::QueuePinEntry → SimPinUnlockRuntime::UnlockPuk → SimPinUnlockRuntime::UnlockCard ⇢ 后续输入/回执：SimModule::AcceptPinIoEvidence → SimModule::StopAcceptingAndDrain
// test_doubles: FakePinIoPort → SimPinIoPort；RecordingLegacyPinHostPort → SimLegacyPinHostPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort
// assertions: EXPECT_EQ(fixture.simHost_->simResults_[2].simStatus_, TELEPHONY_ERR_RIL_CMD_FAIL) | EXPECT_EQ(module->ReadLockState(*session), SimCardLockState::Locked) | EXPECT_EQ(fixture.simHost_->simResults_.size(), 3u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::UnlockPuk
// coverage_boundary: 真实 SIM PUK 和产品回调传输
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2UnlockPuk, ConfirmsOnlyOriginalCommandAndRetainsSharedResourceUntilDeviceEnd)
{
    using namespace OHOS::Telephony;
    PinIoTestFixture fixture;
    const auto &module = fixture.simLive_.simModule_;
    const auto session = fixture.ObserveLocked({1});
    ASSERT_TRUE(session);
    ASSERT_EQ(module->UnlockPuk(1, u"2468", u"00000000", {7}, {31}), 0);
    fixture.simHost_->RunNext();
    ASSERT_TRUE(module->AcceptPinIoEvidence(fixture.simIo_->PukReply(0, SimPinReplyStatus::Failed, 7)));
    ASSERT_EQ(fixture.simHost_->simResults_.size(), 1u);
    EXPECT_EQ(fixture.simHost_->simResults_[0].simCallback_, 31u);
    EXPECT_EQ(fixture.simHost_->simResults_[0].simStatus_, TELEPHONY_ERR_RIL_CMD_FAIL);
    EXPECT_FALSE(fixture.simHost_->simResults_[0].simUnlockResult_);

    ASSERT_EQ(module->UnlockPuk(1, u"2468", u"12345678", {7}, {32}), 0);
    fixture.simHost_->RunNext();
    ASSERT_EQ(fixture.simIo_->simPukCommands_.size(), 2u);
    const auto timeout = fixture.simIo_->PukReply(1, SimPinReplyStatus::TimedOut, 0);
    auto wrongKind = timeout;
    wrongKind.simTicket_.simKind_ = SimCardCommandKind::UnlockPin;
    EXPECT_FALSE(module->AcceptPinIoEvidence(wrongKind));
    EXPECT_EQ(fixture.simHost_->simResults_.size(), 1u);
    ASSERT_TRUE(module->AcceptPinIoEvidence(timeout));
    ASSERT_EQ(fixture.simHost_->simResults_.size(), 2u);
    EXPECT_EQ(fixture.simHost_->simResults_[1].simCallback_, 32u);
    EXPECT_EQ(fixture.simHost_->simResults_[1].simStatus_, CORE_ERR_SIM_CARD_UPDATE_FAILED);
    EXPECT_FALSE(fixture.simHost_->simResults_[1].simUnlockResult_);

    ASSERT_EQ(module->UnlockPin(1, u"1234", {7}, {33}), 0);
    fixture.simHost_->RunNext();
    EXPECT_TRUE(fixture.simIo_->simCommands_.empty());
    ASSERT_EQ(fixture.simHost_->simResults_.size(), 3u);
    EXPECT_EQ(fixture.simHost_->simResults_[2].simCallback_, 33u);
    EXPECT_EQ(fixture.simHost_->simResults_[2].simStatus_, TELEPHONY_ERR_RIL_CMD_FAIL);
    EXPECT_EQ(module->ReadLockState(*session), SimCardLockState::Locked);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::DeviceEffectsUnresolved);
    const auto close = module->ReadCloseReceipt();
    ASSERT_EQ(close.simCard_.size(), 1u);
    EXPECT_EQ(close.simCard_[0].simOriginal_, timeout.simTicket_);
    EXPECT_TRUE(close.simCard_[0].simQuarantined_);

    auto late = fixture.simIo_->PukReply(1, SimPinReplyStatus::Unlocked, 7);
    EXPECT_FALSE(module->AcceptPinIoEvidence(late));
    late.simCurrentStateVerified_ = true;
    EXPECT_TRUE(module->AcceptPinIoEvidence(late));
    EXPECT_FALSE(module->AcceptPinIoEvidence(late));
    EXPECT_EQ(fixture.simHost_->simResults_.size(), 3u);
    EXPECT_TRUE(fixture.simHost_->simChanged_.empty());
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2UnlockPuk.CharacterizesUnobservedRemovedAndUnavailableDevice
// business: PUK 解锁和原设备请求 / Characterizes Unobserved Removed And Unavailable Device
// preconditions: 受控会话、锁状态和 PUK 设备回执
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::UnlockPuk
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::UnlockPuk → SimModule::QueuePinEntry → SimPinUnlockRuntime::UnlockPuk → SimPinUnlockRuntime::UnlockCard ⇢ 后续输入/回执：SimModule::InvalidateVerifiedCard → SimModule::StopAcceptingAndDrain
// test_doubles: FakePinIoPort → SimPinIoPort；RecordingLegacyPinHostPort → SimLegacyPinHostPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort
// assertions: EXPECT_EQ(fixture.simIo_->simPukCommands_.front().simTicket_.simSession_, *application) | EXPECT_FALSE(module->ReadLockState(*application)) | EXPECT_EQ(fixture.simIo_->simPukCommands_.size(), 1u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::UnlockPuk
// coverage_boundary: 真实 SIM PUK 和产品回调传输
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2UnlockPuk, CharacterizesUnobservedRemovedAndUnavailableDevice)
{
    using namespace OHOS::Telephony;
    PinIoTestFixture fixture;
    const auto &module = fixture.simLive_.simModule_;
    const auto request = [&](uint64_t callback) {
        EXPECT_EQ(module->UnlockPuk(1, u"2468", u"12345678", {7}, {callback}), 0);
        fixture.simHost_->RunNext();
        const auto &result = fixture.simHost_->simResults_.at(callback - 41);
        EXPECT_EQ(result.simCallback_, callback);
        EXPECT_FALSE(result.simUnlockResult_);
        return result.simStatus_;
    };

    fixture.simIo_->simRouteFailure_ = SimPinRouteFailure::NoCard;
    const auto unobserved = request(41);
    EXPECT_EQ(unobserved, TELEPHONY_ERR_NO_SIM_CARD);
    EXPECT_TRUE(fixture.simIo_->simPukCommands_.empty());
    fixture.simIo_->simRouteFailure_.reset();
    const auto application = fixture.ObserveLocked({1});
    ASSERT_TRUE(application);

    fixture.simIo_->simAcceptPukCommands_ = false;
    const auto unavailable = request(42);
    EXPECT_EQ(unavailable, TELEPHONY_ERR_RIL_CMD_FAIL);
    ASSERT_EQ(fixture.simIo_->simPukCommands_.size(), 1u);
    EXPECT_EQ(fixture.simIo_->simPukCommands_.front().simTicket_.simSession_, *application);

    ASSERT_TRUE(module->InvalidateVerifiedCard(*application));
    EXPECT_FALSE(module->ReadLockState(*application));
    const auto removed = request(43);
    EXPECT_EQ(removed, TELEPHONY_ERR_LOCAL_PTR_NULL);
    EXPECT_EQ(fixture.simIo_->simPukCommands_.size(), 1u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
    RecordProperty("unobserved", unobserved);
    RecordProperty("removed", removed);
    RecordProperty("device_unavailable", unavailable);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2CardComposition.PinAndEfUseSharedResourceAndOriginalRequestNamespace
// business: 卡侧跨操作资源与装配生命周期 / Pin And Ef Use Shared Resource And Original Request Namespace
// preconditions: 受控 Card/Radio/Store 边界的未结请求
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::UnlockPin
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::UnlockPin → SimModule::QueuePinEntry → SimPinUnlockRuntime::Unlock → SimPinUnlockRuntime::UnlockCard ⇢ 后续输入/回执：SimModule::AcceptIccidIoEvidence → SimModule::AcceptPinIoEvidence → SimModule::RefreshIccid → SimModule::StopAcceptingAndDrain
// test_doubles: FakePinIoPort → SimPinIoPort；FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore
// assertions: EXPECT_EQ(module->ReadLockState(*locked), SimCardLockState::NotReady) | ASSERT_EQ(iccid->simCommands_.size(), 2u) | EXPECT_TRUE(module->FindBinding({1}))
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::UnlockPin
// coverage_boundary: 真实共享硬件、Provider 与重建上层接线
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2CardComposition, PinAndEfUseSharedResourceAndOriginalRequestNamespace)
{
    auto iccid = std::make_shared<FakeEfIoPort>();
    PinIoTestFixture fixture(iccid);
    auto &module = fixture.simLive_.simModule_;
    const auto locked = fixture.ObserveLocked({1});
    const auto peer = module->ObserveCardApplication({{0}, "USIM"}, 1);
    ASSERT_TRUE(locked && peer);
    ASSERT_EQ(module->UnlockPin(1, u"1234", {7}, {31}), 0);
    fixture.simHost_->RunNext();
    ASSERT_EQ(fixture.simIo_->simCommands_.size(), 1u);
    const auto pinReply = fixture.simIo_->Reply(0, SimPinReplyStatus::Unlocked, 3);
    ASSERT_TRUE(module->LoadIccid(*locked));
    EXPECT_TRUE(iccid->simCommands_.empty());
    const auto peerRequest = module->LoadIccid(*peer);
    ASSERT_TRUE(peerRequest);
    ASSERT_EQ(iccid->simCommands_.size(), 1u);
    EXPECT_NE(pinReply.simTicket_.simStep_.simRequest_.simValue_, peerRequest->simValue_);
    EXPECT_FALSE(module->AcceptIccidIoEvidence(pinReply));
    EXPECT_FALSE(module->AcceptPinIoEvidence(iccid->Reply(0, kIccidMetadata)));

    EXPECT_TRUE(module->RefreshIccid(*peer));
    EXPECT_TRUE(module->AcceptIccidIoEvidence(iccid->Reply(0, kIccidMetadata)));
    EXPECT_EQ(iccid->simCommands_.size(), 1u);
    EXPECT_TRUE(fixture.simHost_->simResults_.empty());
    EXPECT_TRUE(module->AcceptPinIoEvidence(pinReply));
    ASSERT_EQ(fixture.simHost_->simResults_.size(), 1u);
    EXPECT_EQ(module->ReadLockState(*locked), SimCardLockState::NotReady);

    ASSERT_TRUE(module->LoadIccid(*locked));
    ASSERT_EQ(iccid->simCommands_.size(), 2u);
    ASSERT_TRUE(module->AcceptIccidIoEvidence(iccid->Reply(1, kIccidMetadata)));
    ASSERT_TRUE(module->AcceptIccidIoEvidence(iccid->Reply(2, kFirstRawIccid)));
    EXPECT_TRUE(module->FindBinding({1}));
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2CardComposition.StopSeparatesPinDeviceAndIccidStoreEffects
// business: 卡侧跨操作资源与装配生命周期 / Stop Separates Pin Device And Iccid Store Effects
// preconditions: 受控 Card/Radio/Store 边界的未结请求
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::UnlockPin
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::UnlockPin → SimModule::QueuePinEntry → SimPinUnlockRuntime::Unlock → SimPinUnlockRuntime::UnlockCard ⇢ 后续输入/回执：SimModule::AcceptIccidIoEvidence → SimModule::StopAcceptingAndDrain → SimModule::AcceptPinIoEvidence → SimModule::ReconcileDiscovery
// test_doubles: FakePinIoPort → SimPinIoPort；FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore
// assertions: ASSERT_EQ(fixture.simIo_->simCommands_.size(), 1u) | EXPECT_FALSE(module->FindBinding({0})) | EXPECT_EQ(fixture.simHost_->simResults_.size(), 1u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::UnlockPin
// coverage_boundary: 真实共享硬件、Provider 与重建上层接线
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2CardComposition, StopSeparatesPinDeviceAndIccidStoreEffects)
{
    auto iccid = std::make_shared<FakeEfIoPort>();
    PinIoTestFixture fixture(iccid);
    auto &module = fixture.simLive_.simModule_;
    const auto locked = fixture.ObserveLocked({1});
    const auto peer = module->ObserveCardApplication({{0}, "USIM"}, 1);
    ASSERT_TRUE(locked && peer);
    fixture.simLive_.simStore_->simStored_ = {-1, {}, false, true, SimEffectKnowledge::Unknown};

    ASSERT_EQ(module->UnlockPin(1, u"1234", {7}, {31}), 0);
    fixture.simHost_->RunNext();
    ASSERT_EQ(fixture.simIo_->simCommands_.size(), 1u);
    ASSERT_TRUE(module->LoadIccid(*peer));
    ASSERT_TRUE(module->AcceptIccidIoEvidence(iccid->Reply(0, kIccidMetadata)));
    ASSERT_TRUE(module->AcceptIccidIoEvidence(iccid->Reply(1, kFirstRawIccid)));
    ASSERT_TRUE(fixture.simLive_.simStore_->simLastPlan_);
    const auto original = *fixture.simLive_.simStore_->simLastPlan_;
    EXPECT_FALSE(module->FindBinding({0}));
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::DeviceEffectsUnresolved);

    ASSERT_TRUE(module->AcceptPinIoEvidence(fixture.simIo_->Reply(0, SimPinReplyStatus::Unlocked, 3)));
    EXPECT_EQ(fixture.simHost_->simResults_.size(), 1u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::BusinessEffectsUnresolved);
    fixture.simLive_.simStore_->ProveApplied(original, {41});
    EXPECT_TRUE(module->ReconcileDiscovery(original.simCall_));
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2CardComposition.OriginalPinCompletionDuringCloseInvalidatesFirstReceipt
// business: 卡侧跨操作资源与装配生命周期 / Original Pin Completion During Close Invalidates First Receipt
// preconditions: 受控 Card/Radio/Store 边界的未结请求
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::UnlockPin
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::UnlockPin → SimModule::QueuePinEntry → SimPinUnlockRuntime::Unlock → SimPinUnlockRuntime::UnlockCard ⇢ 后续输入/回执：SimModule::AcceptPinIoEvidence → SimModule::StopAcceptingAndDrain
// test_doubles: FakePinIoPort → SimPinIoPort；FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore
// assertions: ASSERT_EQ(fixture.simHost_->simResults_.size(), 1u) | EXPECT_EQ(fixture.simHost_->simResults_.front().simCallback_, 31u) | EXPECT_EQ(fixture.simHost_->simResults_.size(), 1u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::UnlockPin
// coverage_boundary: 真实共享硬件、Provider 与重建上层接线
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2CardComposition, OriginalPinCompletionDuringCloseInvalidatesFirstReceipt)
{
    PinIoTestFixture fixture;
    auto &module = fixture.simLive_.simModule_;
    const auto &dispatch = fixture.simLive_.simInput_.simDispatch_;
    ASSERT_TRUE(fixture.ObserveLocked({1}));
    ASSERT_EQ(module->UnlockPin(1, u"1234", {7}, {31}), 0);
    fixture.simHost_->RunNext();
    ASSERT_EQ(fixture.simIo_->simCommands_.size(), 1u);
    const auto reply = fixture.simIo_->Reply(0, SimPinReplyStatus::Unlocked, 3);
    unsigned audits = 0;
    dispatch->simAfterAudit_ = [&] {
        if (++audits == 1) {
            EXPECT_TRUE(module->AcceptPinIoEvidence(reply));
            EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::CallbacksStillInFlight);
        }
    };

    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::CallbacksStillInFlight);
    EXPECT_FALSE(module->AcceptPinIoEvidence(reply));
    ASSERT_EQ(fixture.simHost_->simResults_.size(), 1u);
    EXPECT_EQ(fixture.simHost_->simResults_.front().simCallback_, 31u);
    const auto auditsBeforeSecondClose = audits;
    bool duplicateReachedSecondObservation = false;
    dispatch->simAfterAudit_ = [&] {
        if (++audits == auditsBeforeSecondClose + 2) {
            duplicateReachedSecondObservation = true;
            EXPECT_FALSE(module->AcceptPinIoEvidence(reply));
        }
    };
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::CallbacksStillInFlight);
    EXPECT_TRUE(duplicateReachedSecondObservation);
    EXPECT_EQ(fixture.simHost_->simResults_.size(), 1u);

    const auto auditsBeforeRetry = audits;
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
    EXPECT_GE(audits - auditsBeforeRetry, 2u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
    EXPECT_EQ(dispatch->simSeals_, 1u);
    EXPECT_EQ(dispatch->simCancels_, 1u);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2CardComposition.RebuildRequiresPredecessorProofAndRejectsItsOldEfEvidence
// business: 卡侧跨操作资源与装配生命周期 / Rebuild Requires Predecessor Proof And Rejects Its Old Ef Evidence
// preconditions: 受控 Card/Radio/Store 边界的未结请求
// level: object_graph_integration
// entry_type: host_factory
// production_entry: CreateCoreSimModule
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: CreateCoreSimModule ⇢ 后续输入/回执：SimModule::AcceptIccidIoEvidence → SimModule::StopAcceptingAndDrain
// test_doubles: FakePinIoPort → SimPinIoPort；FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore
// assertions: EXPECT_FALSE(current->ReadIccidRecords(*currentSession)) | EXPECT_FALSE(current->FindBinding({1})) | EXPECT_TRUE(current->FindBinding({1}))
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#CreateCoreSimModule
// coverage_boundary: 真实共享硬件、Provider 与重建上层接线
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2CardComposition, RebuildRequiresPredecessorProofAndRejectsItsOldEfEvidence)
{
    IccidRecordsTestFixture previous;
    auto &old = previous.simLive_.simModule_;
    const auto oldSession = old->ObserveCardApplication({{1}, "USIM"}, 1);
    ASSERT_TRUE(oldSession);
    ASSERT_TRUE(old->LoadIccid(*oldSession));
    ASSERT_TRUE(old->AcceptIccidIoEvidence(previous.simIo_->Reply(0, kIccidMetadata)));
    const auto oldReply = previous.simIo_->Reply(1, kFirstRawIccid);
    ASSERT_EQ(old->StopAcceptingAndDrain(), SimModule::DrainResult::DeviceEffectsUnresolved);

    const auto io = std::make_shared<FakeEfIoPort>();
    const auto rebuild = [&] {
        auto ports = previous.simLive_.simInput_.Ports();
        ports.simEfIo_ = io;
        ports.simInitialEvidence_ = [&](const SimResourceKey &, SimRuntimeEpoch epoch) {
            const bool predecessorEnded = old->StopAcceptingAndDrain() == SimModule::DrainResult::Drained;
            return SimInitialRecoveryEvidence {epoch, predecessorEnded, predecessorEnded};
        };
        return CreateCoreSimModule(std::move(ports), previous.simLive_.simInput_.simCatalog_, {});
    };

    const auto blocked = rebuild();
    ASSERT_TRUE(std::holds_alternative<SimModuleInitFailure>(blocked));
    EXPECT_EQ(std::get<SimModuleInitFailure>(blocked).simStage_, SimModuleInitFailure::Stage::InitializeResources);
    EXPECT_TRUE(io->simCommands_.empty());
    EXPECT_EQ(old->StopAcceptingAndDrain(), SimModule::DrainResult::DeviceEffectsUnresolved);
    ASSERT_TRUE(old->AcceptIccidIoEvidence(oldReply));
    ASSERT_EQ(old->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);

    auto created = rebuild();
    ASSERT_TRUE(std::holds_alternative<SimCoreModuleHandle>(created));
    auto current = std::get<SimCoreModuleHandle>(std::move(created));
    ASSERT_NE(current->Epoch(), old->Epoch());
    const auto currentSession = current->ObserveCardApplication({{1}, "USIM"}, 1);
    ASSERT_TRUE(currentSession);
    ASSERT_TRUE(current->LoadIccid(*currentSession));
    ASSERT_TRUE(current->AcceptIccidIoEvidence(io->Reply(0, kIccidMetadata)));
    const auto reply = io->Reply(1, "980000000000000000F2");
    EXPECT_EQ(reply.simTicket_.simFence_, oldReply.simTicket_.simFence_);
    EXPECT_EQ(reply.simTicket_.simStep_.simRequest_.simValue_, oldReply.simTicket_.simStep_.simRequest_.simValue_);
    EXPECT_FALSE(current->AcceptIccidIoEvidence(oldReply));
    EXPECT_EQ(current->ReadPrimaryResourceState(), SimResourceState::InFlight);
    EXPECT_FALSE(current->ReadIccidRecords(*currentSession));
    EXPECT_FALSE(current->FindBinding({1}));

    ASSERT_TRUE(current->AcceptIccidIoEvidence(reply));
    const auto record = current->ReadIccidRecords(*currentSession);
    ASSERT_TRUE(record);
    EXPECT_EQ(record->simDecimal_, "8900000000000000002");
    EXPECT_TRUE(current->FindBinding({1}));
    EXPECT_EQ(current->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2UnlockPin.PreIdentityApplicationCompletesInlineAndMovesOnlyToNotReady
// business: PIN 解锁和兼容回执 / Pre Identity Application Completes Inline And Moves Only To Not Ready
// preconditions: 受控会话、锁状态和 PIN 设备回执
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::UnlockPin
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::UnlockPin → SimModule::QueuePinEntry → SimPinUnlockRuntime::Unlock → SimPinUnlockRuntime::UnlockCard ⇢ 后续输入/回执：SimModule::AcceptPinIoEvidence → SimModule::StopAcceptingAndDrain
// test_doubles: FakePinIoPort → SimPinIoPort；RecordingLegacyPinHostPort → SimLegacyPinHostPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort
// assertions: EXPECT_EQ(fixture.simHost_->simResults_[0].simRemaining_, 3) | EXPECT_EQ(module->ReadLockState(*session), SimCardLockState::NotReady) | EXPECT_FALSE(module->FindBinding({1}))
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::UnlockPin
// coverage_boundary: 真实 SIM PIN 和产品回调传输
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2UnlockPin, PreIdentityApplicationCompletesInlineAndMovesOnlyToNotReady)
{
    PinIoTestFixture fixture;
    auto &module = fixture.simLive_.simModule_;
    const auto session = fixture.ObserveLocked({1});
    ASSERT_TRUE(session);
    ASSERT_FALSE(module->FindBinding({1}));
    fixture.simIo_->simOnSubmit_ = [&](const SimCardCommandEvidence &reply) {
        EXPECT_TRUE(module->AcceptPinIoEvidence(reply));
    };

    ASSERT_EQ(module->UnlockPin(1, u"1234", {7}, {30}), 0);
    EXPECT_TRUE(fixture.simIo_->simCommands_.empty());
    fixture.simHost_->RunNext();
    ASSERT_EQ(fixture.simIo_->simCommands_.size(), 1u);
    EXPECT_EQ(fixture.simIo_->simCommands_.front().first.simSession_, *session);
    EXPECT_EQ(fixture.simIo_->simCommands_.front().first.simKind_, SimCardCommandKind::UnlockPin);
    EXPECT_EQ(fixture.simIo_->simCommands_.front().second, u"1234");

    ASSERT_EQ(fixture.simHost_->simResults_.size(), 1u);
    EXPECT_EQ(fixture.simHost_->simResults_[0].simCallback_, 30u);
    EXPECT_EQ(fixture.simHost_->simResults_[0].simStatus_, 0);
    EXPECT_EQ(fixture.simHost_->simResults_[0].simUnlockResult_, 0);
    EXPECT_EQ(fixture.simHost_->simResults_[0].simRemaining_, 3);
    EXPECT_EQ(fixture.simHost_->simChanged_, std::vector<SimSessionRef> {*session});
    EXPECT_EQ(module->ReadLockState(*session), SimCardLockState::NotReady);
    EXPECT_FALSE(module->FindBinding({1}));
    EXPECT_FALSE(module->AcceptPinIoEvidence(fixture.simIo_->Reply(0, SimPinReplyStatus::Unlocked, 3)));
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2UnlockPin.WrongPasswordPreservesSuccessfulApiAndRemainingAttemptsAcrossTwoCards
// business: PIN 解锁和兼容回执 / Wrong Password Preserves Successful Api And Remaining Attempts Across Two Cards
// preconditions: 受控会话、锁状态和 PIN 设备回执
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::UnlockPin
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::UnlockPin → SimModule::QueuePinEntry → SimPinUnlockRuntime::Unlock → SimPinUnlockRuntime::UnlockCard ⇢ 后续输入/回执：SimModule::AcceptPinIoEvidence → SimModule::StopAcceptingAndDrain
// test_doubles: FakePinIoPort → SimPinIoPort；RecordingLegacyPinHostPort → SimLegacyPinHostPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort
// assertions: EXPECT_EQ(wrong.simUnlockResult_, -1) | EXPECT_EQ(module->ReadLockState(*first), SimCardLockState::Locked) | EXPECT_EQ(module->ReadLockState(*second), SimCardLockState::NotReady)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::UnlockPin
// coverage_boundary: 真实 SIM PIN 和产品回调传输
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2UnlockPin, WrongPasswordPreservesSuccessfulApiAndRemainingAttemptsAcrossTwoCards)
{
    PinIoTestFixture fixture;
    auto &module = fixture.simLive_.simModule_;
    const auto first = fixture.ObserveLocked({0});
    const auto second = fixture.ObserveLocked({1});
    ASSERT_TRUE(first && second);
    ASSERT_EQ(module->UnlockPin(0, u"5678", {7}, {31}), 0);
    ASSERT_EQ(module->UnlockPin(1, u"1234", {7}, {32}), 0);
    fixture.simHost_->RunNext();
    fixture.simHost_->RunNext();
    ASSERT_EQ(fixture.simIo_->simCommands_.size(), 2u);

    ASSERT_TRUE(module->AcceptPinIoEvidence(fixture.simIo_->Reply(1, SimPinReplyStatus::Unlocked, 3)));
    ASSERT_TRUE(module->AcceptPinIoEvidence(fixture.simIo_->Reply(0, SimPinReplyStatus::Incorrect, 2)));
    ASSERT_EQ(fixture.simHost_->simResults_.size(), 2u);
    const auto wrong = fixture.simHost_->simResults_[1];
    EXPECT_EQ(wrong.simCallback_, 31u);
    EXPECT_EQ(wrong.simStatus_, 0);
    EXPECT_EQ(wrong.simUnlockResult_, -1);
    EXPECT_EQ(wrong.simRemaining_, 2);
    EXPECT_EQ(module->ReadLockState(*first), SimCardLockState::Locked);
    EXPECT_EQ(module->ReadLockState(*second), SimCardLockState::NotReady);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2UnlockPin.TransportFailureAndWaitExpirationUseDistinctOriginalErrors
// business: PIN 解锁和兼容回执 / Transport Failure And Wait Expiration Use Distinct Original Errors
// preconditions: 受控会话、锁状态和 PIN 设备回执
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::UnlockPin
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::UnlockPin → SimModule::QueuePinEntry → SimPinUnlockRuntime::Unlock → SimPinUnlockRuntime::UnlockCard ⇢ 后续输入/回执：SimModule::AcceptPinIoEvidence → SimModule::StopAcceptingAndDrain
// test_doubles: FakePinIoPort → SimPinIoPort；RecordingLegacyPinHostPort → SimLegacyPinHostPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort
// assertions: EXPECT_EQ(fixture.simHost_->simResults_[1].simStatus_, CORE_ERR_SIM_CARD_UPDATE_FAILED) | EXPECT_FALSE(fixture.simHost_->simResults_[1].simUnlockResult_) | EXPECT_EQ(fixture.simHost_->simResults_.size(), 2u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::UnlockPin
// coverage_boundary: 真实 SIM PIN 和产品回调传输
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2UnlockPin, TransportFailureAndWaitExpirationUseDistinctOriginalErrors)
{
    using namespace OHOS::Telephony;
    PinIoTestFixture fixture;
    auto &module = fixture.simLive_.simModule_;
    const auto session = fixture.ObserveLocked({1});
    ASSERT_TRUE(session);
    ASSERT_EQ(module->UnlockPin(1, u"1234", {7}, {31}), 0);
    fixture.simHost_->RunNext();
    ASSERT_TRUE(module->AcceptPinIoEvidence(fixture.simIo_->Reply(0, SimPinReplyStatus::Failed, 0)));
    ASSERT_EQ(fixture.simHost_->simResults_.size(), 1u);
    EXPECT_EQ(fixture.simHost_->simResults_[0].simStatus_, TELEPHONY_ERR_RIL_CMD_FAIL);
    EXPECT_FALSE(fixture.simHost_->simResults_[0].simUnlockResult_);

    ASSERT_EQ(module->UnlockPin(1, u"1234", {7}, {32}), 0);
    fixture.simHost_->RunNext();
    ASSERT_TRUE(module->AcceptPinIoEvidence(fixture.simIo_->Reply(1, SimPinReplyStatus::TimedOut, 0)));
    ASSERT_EQ(fixture.simHost_->simResults_.size(), 2u);
    EXPECT_EQ(fixture.simHost_->simResults_[1].simStatus_, CORE_ERR_SIM_CARD_UPDATE_FAILED);
    EXPECT_FALSE(fixture.simHost_->simResults_[1].simUnlockResult_);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::DeviceEffectsUnresolved);
    auto late = fixture.simIo_->Reply(1, SimPinReplyStatus::Unlocked, 3);
    EXPECT_FALSE(module->AcceptPinIoEvidence(late));
    late.simCurrentStateVerified_ = true;
    EXPECT_TRUE(module->AcceptPinIoEvidence(late));
    EXPECT_EQ(fixture.simHost_->simResults_.size(), 2u);
    EXPECT_TRUE(fixture.simHost_->simChanged_.empty());
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2UnlockPin.ReplacedApplicationKeepsItsOwnLockedState
// business: PIN 解锁和兼容回执 / Replaced Application Keeps Its Own Locked State
// preconditions: 受控会话、锁状态和 PIN 设备回执
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::UnlockPin
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::UnlockPin → SimModule::QueuePinEntry → SimPinUnlockRuntime::Unlock → SimPinUnlockRuntime::UnlockCard ⇢ 后续输入/回执：SimModule::AcceptPinIoEvidence → SimModule::StopAcceptingAndDrain
// test_doubles: FakePinIoPort → SimPinIoPort；RecordingLegacyPinHostPort → SimLegacyPinHostPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort
// assertions: ASSERT_EQ(fixture.simHost_->simResults_.size(), 1u) | EXPECT_EQ(fixture.simHost_->simResults_[0].simStatus_, TELEPHONY_ERR_RIL_CMD_FAIL) | EXPECT_EQ(module->ReadLockState(*replacement), SimCardLockState::Locked)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::UnlockPin
// coverage_boundary: 真实 SIM PIN 和产品回调传输
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2UnlockPin, ReplacedApplicationKeepsItsOwnLockedState)
{
    using namespace OHOS::Telephony;
    PinIoTestFixture fixture;
    auto &module = fixture.simLive_.simModule_;
    ASSERT_TRUE(fixture.ObserveLocked({1}));
    ASSERT_EQ(module->UnlockPin(1, u"1234", {7}, {31}), 0);
    fixture.simHost_->RunNext();
    const auto replacement = fixture.ObserveLocked({1}, 2);
    ASSERT_TRUE(replacement);

    ASSERT_TRUE(module->AcceptPinIoEvidence(fixture.simIo_->Reply(0, SimPinReplyStatus::Unlocked, 3)));
    ASSERT_EQ(fixture.simHost_->simResults_.size(), 1u);
    EXPECT_EQ(fixture.simHost_->simResults_[0].simStatus_, TELEPHONY_ERR_RIL_CMD_FAIL);
    EXPECT_EQ(module->ReadLockState(*replacement), SimCardLockState::Locked);
    EXPECT_TRUE(fixture.simHost_->simChanged_.empty());
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2UnlockPin.ReplacedApplicationDoesNotReceiveOldIncorrectPinResult
// business: 换卡后，旧 PIN 错误回执只用通用失败结束原请求
// preconditions: 发送解锁命令后替换同槽的 USIM 应用，再交付旧会话的密码错误回执
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::UnlockPin
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::UnlockPin → SimPinUnlockRuntime::UnlockCard → SimModule::AcceptPinIoEvidence → SimPinUnlockRuntime::AcceptReply
// test_doubles: FakePinIoPort → SimPinIoPort；RecordingLegacyPinHostPort → SimLegacyPinHostPort
// assertions: 旧请求以通用失败结束且不返回密码错误专用结果；替换应用仍 Locked；宿主可排空
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::UnlockPin
// coverage_boundary: 仅覆盖 Host 真实 Card 与兼容回执路径，设备回执由测试端口提供
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2UnlockPin, ReplacedApplicationDoesNotReceiveOldIncorrectPinResult)
{
    using namespace OHOS::Telephony;
    PinIoTestFixture fixture;
    auto &module = fixture.simLive_.simModule_;
    ASSERT_TRUE(fixture.ObserveLocked({1}));
    ASSERT_EQ(module->UnlockPin(1, u"1234", {7}, {31}), 0);
    fixture.simHost_->RunNext();
    const auto replacement = fixture.ObserveLocked({1}, 2);
    ASSERT_TRUE(replacement);

    ASSERT_TRUE(module->AcceptPinIoEvidence(fixture.simIo_->Reply(0, SimPinReplyStatus::Incorrect, 2)));
    ASSERT_EQ(fixture.simHost_->simResults_.size(), 1u);
    EXPECT_EQ(fixture.simHost_->simResults_[0].simStatus_, TELEPHONY_ERR_RIL_CMD_FAIL);
    EXPECT_FALSE(fixture.simHost_->simResults_[0].simUnlockResult_);
    EXPECT_EQ(module->ReadLockState(*replacement), SimCardLockState::Locked);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2UnlockPin.DuplicateReplyDoesNotCompleteNextRequestOnSameCard
// business: 同一张卡上，已完成 PIN 请求的重复回执不会结清下一条 PIN 请求
// preconditions: 第一条 PIN 请求已收到密码错误回执，同一卡会话已提交第二条请求
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::UnlockPin
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::UnlockPin → SimPinUnlockRuntime::UnlockCard → SimModule::AcceptPinIoEvidence → SimPinUnlockRuntime::AcceptReply
// test_doubles: FakePinIoPort → SimPinIoPort；RecordingLegacyPinHostPort → SimLegacyPinHostPort
// assertions: 同会话不同请求的旧回执被拒，卡仍 Locked 且未交付新回调，第二次请求只由自身回执结清
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::UnlockPin | infrastructure/assembly/sim_module_factory.cpp#SimModule::AcceptPinIoEvidence
// coverage_boundary: Target Host 真实入口及原请求关联，卡回执由测试端口提供；按 LD-20 验证隔离
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2UnlockPin, DuplicateReplyDoesNotCompleteNextRequestOnSameCard)
{
    PinIoTestFixture fixture;
    auto &module = fixture.simLive_.simModule_;
    const auto session = fixture.ObserveLocked({1});
    ASSERT_TRUE(session);

    ASSERT_EQ(module->UnlockPin(1, u"1234", {7}, {31}), 0);
    fixture.simHost_->RunNext();
    ASSERT_EQ(fixture.simIo_->simCommands_.size(), 1u);
    const auto oldReply = fixture.simIo_->Reply(0, SimPinReplyStatus::Incorrect, 2);
    ASSERT_TRUE(module->AcceptPinIoEvidence(oldReply));
    ASSERT_EQ(fixture.simHost_->simResults_.size(), 1u);
    EXPECT_EQ(fixture.simHost_->simResults_[0].simUnlockResult_, -1);

    ASSERT_EQ(module->UnlockPin(1, u"1234", {7}, {32}), 0);
    fixture.simHost_->RunNext();
    ASSERT_EQ(fixture.simIo_->simCommands_.size(), 2u);
    const auto newReply = fixture.simIo_->Reply(1, SimPinReplyStatus::Unlocked, 3);
    EXPECT_EQ(oldReply.simTicket_.simSession_, newReply.simTicket_.simSession_);
    EXPECT_FALSE(module->AcceptPinIoEvidence(oldReply));
    EXPECT_EQ(fixture.simHost_->simResults_.size(), 1u);
    EXPECT_EQ(module->ReadLockState(*session), SimCardLockState::Locked);

    ASSERT_TRUE(module->AcceptPinIoEvidence(newReply));
    ASSERT_EQ(fixture.simHost_->simResults_.size(), 2u);
    EXPECT_EQ(fixture.simHost_->simResults_[1].simUnlockResult_, 0);
    EXPECT_EQ(module->ReadLockState(*session), SimCardLockState::NotReady);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP21T01.SameRawReplacementPublishesOnlyItsOwnPinCredential
// business: 物理卡状态及会话投影 / Same Raw Replacement Publishes Only Its Own Pin Credential
// preconditions: 独立装配 SimCardObservationRuntime、SimSessionRegistry 和 SimPinUnlockRuntime；USIM 同 raw PIN 状态换代
// level: component_integration
// entry_type: direct_component
// production_entry: SimPinUnlockRuntime::Unlock
// production_source: card/security/pin_unlock_runtime.cpp
// call_chain: SimPinUnlockRuntime::Unlock → SimPinUnlockRuntime::UnlockCard → SimCardCommandTransport::Submit ⇢ 原回执：SimCardCommandTransport::AcceptEvidence
// test_doubles: FakePinIoPort → SimPinIoPort；RecordingLegacyPinHostPort → SimLegacyPinHostPort
// assertions: 上一会话的迟到响应只完成原调用错误，替换会话仍 Locked；仅当前会话自己的成功回执进入 NotReady 并发布凭据
// breakpoints: card/security/pin_unlock_runtime.cpp#SimPinUnlockRuntime::Unlock
// coverage_boundary: 产品可信观察、查询/通知接线
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP21T01, SameRawReplacementPublishesOnlyItsOwnPinCredential)
{
    TopologyDiscoveryTestFixture fixture;
    constexpr SimRuntimeEpoch epoch {5, 9};
    constexpr SimSlotId slot {1};
    const SimCardApplicationTarget application {slot, "USIM"};
    SimSessionRegistry sessions(epoch);
    SimCardObservationRuntime card(fixture.simCatalog_, sessions, fixture.simTopology_, epoch);
    FakePinIoPort io;
    RecordingLegacyPinHostPort host;
    SimLegacyCompletion completion(fixture.simCompletion_, nullptr, nullptr, &host);
    SimResourceBarrier resources(epoch);
    for (const auto &resource : io.InitialResources()) {
        ASSERT_TRUE(resources.RegisterForInitialCheck(resource));
        ASSERT_TRUE(resources.AcceptInitialRecoveryEvidence(resource, {epoch, true, true}));
    }
    SimCardCommandTransport transport(card, resources, epoch);
    FakeModuleOwnerScheduler scheduler;
    const auto runtime = std::make_shared<SimPinUnlockRuntime>(card, transport, io, completion, scheduler);
    runtime->BindWaitSink(runtime);
    auto &pin = *runtime;
    const auto original = card.ObserveCardApplication(application, 1);
    ASSERT_TRUE(original);
    ASSERT_TRUE(sessions.ObservePhysicalCard(slot, 1, SimPhysicalIccStatus::Pin, SimPhysicalCardType::Usim, original));
    pin.Unlock(slot, u"1234", {31});
    ASSERT_EQ(io.simCommands_.size(), 1u);
    ASSERT_TRUE(transport.AcceptEvidence(io.Reply(0, SimPinReplyStatus::Unlocked, 3)));
    ASSERT_EQ(host.simCredentials_.size(), 1u);
    EXPECT_EQ(host.simCredentials_[0].simSession_, *original);
    EXPECT_EQ(card.ReadLockState(*original), SimCardLockState::NotReady);

    pin.Unlock(slot, u"1234", {32});
    ASSERT_EQ(io.simCommands_.size(), 2u);
    const auto late = io.Reply(1, SimPinReplyStatus::Unlocked, 3);
    EXPECT_EQ(late.simTicket_.simSession_, *original);
    const auto replacement = card.ObserveCardApplication(application, 2);
    ASSERT_TRUE(replacement);
    ASSERT_TRUE(sessions.ObservePhysicalCard(slot, 2, SimPhysicalIccStatus::Pin, SimPhysicalCardType::Usim, replacement));
    ASSERT_TRUE(transport.AcceptEvidence(late));
    ASSERT_EQ(host.simResults_.size(), 2u);
    EXPECT_EQ(host.simResults_[1].simCallback_, 32u);
    EXPECT_EQ(host.simResults_[1].simStatus_, OHOS::Telephony::TELEPHONY_ERR_RIL_CMD_FAIL);
    EXPECT_EQ(host.simChanged_, std::vector<SimSessionRef> {*original});
    EXPECT_EQ(host.simCredentials_.size(), 1u);
    EXPECT_EQ(card.ReadLockState(*replacement), SimCardLockState::Locked);

    pin.Unlock(slot, u"5678", {33});
    ASSERT_EQ(io.simCommands_.size(), 3u);
    const auto current = io.Reply(2, SimPinReplyStatus::Unlocked, 3);
    EXPECT_EQ(current.simTicket_.simSession_, *replacement);
    ASSERT_TRUE(transport.AcceptEvidence(current));
    ASSERT_EQ(host.simResults_.size(), 3u);
    EXPECT_EQ(host.simResults_[2].simCallback_, 33u);
    EXPECT_EQ(host.simResults_[2].simStatus_, OHOS::Telephony::TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(host.simResults_[2].simUnlockResult_, 0);
    EXPECT_EQ(card.ReadLockState(*replacement), SimCardLockState::NotReady);
    EXPECT_FALSE(transport.AcceptEvidence(current));
    EXPECT_FALSE(transport.HasPending());
    EXPECT_EQ(host.simChanged_, (std::vector<SimSessionRef> {*original, *replacement}));
    ASSERT_EQ(host.simCredentials_.size(), 2u);
    EXPECT_EQ(host.simCredentials_[1].simSession_, *replacement);
    EXPECT_EQ(host.simCredentials_[1].simKind_, SimPinCredentialKind::PinEnable);
    EXPECT_EQ(host.simCredentials_[1].simCredential_, u"5678");
}

// SIM_TEST_FLOW_BEGIN
// id: AF2UnlockPin.PermissionsAndQueueRejectionPrecedeTransport
// business: PIN 解锁和兼容回执 / Permissions And Queue Rejection Precede Transport
// preconditions: 受控会话、锁状态和 PIN 设备回执
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::UnlockPin
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::UnlockPin → SimModule::QueuePinEntry ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
// test_doubles: FakePinIoPort → SimPinIoPort；RecordingLegacyPinHostPort → SimLegacyPinHostPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort
// assertions: 权限错误、投递拒绝和 Stop 后的新 PIN 请求均不进入设备；只有被拒绝的投递需要释放已保留的回调
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::UnlockPin
// coverage_boundary: 真实 SIM PIN 和产品回调传输
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2UnlockPin, PermissionsAndQueueRejectionPrecedeTransport)
{
    using namespace OHOS::Telephony;
    PinIoTestFixture fixture;
    auto &module = fixture.simLive_.simModule_;
    fixture.simPermission_->simSystem_ = false;
    EXPECT_EQ(module->UnlockPin(-1, u"1234", {7}, {0}), TELEPHONY_ERR_ILLEGAL_USE_OF_SYSTEM_API);
    fixture.simPermission_->simSystem_ = true;
    fixture.simPermission_->simPermitted_ = false;
    EXPECT_EQ(module->UnlockPin(-1, u"1234", {7}, {0}), TELEPHONY_ERR_PERMISSION_ERR);
    fixture.simPermission_->simPermitted_ = true;
    EXPECT_EQ(module->UnlockPin(-1, u"1234", {7}, {0}), TELEPHONY_ERR_LOCAL_PTR_NULL);
    EXPECT_EQ(module->UnlockPin(-1, u"1234", {7}, {31}), TELEPHONY_ERR_SLOTID_INVALID);
    fixture.simHost_->simAcceptTasks_ = false;
    EXPECT_EQ(module->UnlockPin(1, u"1234", {7}, {31}), TELEPHONY_ERR_LOCAL_PTR_NULL);
    EXPECT_EQ(fixture.simHost_->simReleased_, 1u);
    EXPECT_TRUE(fixture.simIo_->simCommands_.empty());
    EXPECT_TRUE(fixture.simHost_->simResults_.empty());
    ASSERT_TRUE(fixture.ObserveLocked({1}));
    fixture.simHost_->simAcceptTasks_ = true;
    ASSERT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
    EXPECT_EQ(module->UnlockPin(1, u"1234", {7}, {32}), TELEPHONY_ERR_LOCAL_PTR_NULL);
    EXPECT_EQ(fixture.simHost_->simReleased_, 1u);
    EXPECT_TRUE(fixture.simIo_->simCommands_.empty());
    EXPECT_TRUE(fixture.simHost_->simResults_.empty());
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Primary.LiveDualSimSetPrimaryThroughLegacyEntry
// business: Primary 兼容入口与原请求完成 / Live Dual Sim Set Primary Through Legacy Entry
// preconditions: 两张可信 USIM 已发现，槽 1 已映射到 Radio 已主卡端点，调用者可写
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetPrimarySlotId
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetPrimarySlotId → SimLegacyFacade::SetPrimarySlotId → SimTopologyService::ReadPrimaryTarget → SimAssignmentService::StartPrimarySwitch → PlanPrimarySwitch → SimAssignmentService::RunTrackedPrimaryParameters → SimAssignmentService::WriteTrackedParameter → SimAssignmentStoreAdapter::WriteTrackedParameter → SimAssignmentService::CompleteOnce → SimLegacyCompletion::CompleteLegacyInt → SimLegacyCompletion::TakeRoleResult ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
// test_doubles: RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: 返回成功，Primary/Data 都是槽 1，四个参数写入，primary/data 在账户通知前发出，Radio 命令与外部异步结果均为零，Drain 后释放
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetPrimarySlotId | infrastructure/compatibility/api/legacy_primary_entry.cpp#SimLegacyFacade::SetPrimarySlotId | account/topology_service.cpp#SimTopologyService::ReadPrimaryTarget | role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch | role_assignment/assignment_service.cpp#SimAssignmentService::RunTrackedPrimaryParameters
// coverage_boundary: C0 已主卡路径。B/C1 Radio 发送和回执、产品 IPC、系统参数和真实通知交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Primary, LiveDualSimSetPrimaryThroughLegacyEntry)
{
    LivePrimaryTestFixture f;
    ASSERT_NO_FATAL_FAILURE(f.DiscoverBoth());
    ASSERT_TRUE(f.simLive_.simModule_->ReadAccount({40}));
    ASSERT_TRUE(f.simLive_.simModule_->ReadAccount({41}));
    const auto binding = f.simLive_.simModule_->FindBinding({1});
    ASSERT_TRUE(binding);
    EXPECT_EQ(binding->simSubscription_.simLegacySimId_, 41);
    f.simHost_->simOnAccountChanged_ = [&] {
        EXPECT_EQ(f.simLive_.simInput_.simOutput_->simEvents_, (std::vector<std::string> {"primary", "data"}));
    };
    EXPECT_EQ(f.simLive_.simModule_->SetPrimarySlotId(1, {7}), OHOS::Telephony::TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(f.simLive_.simModule_->ReadAssignment().simLastPrimary_, SimSlotId {1});
    EXPECT_EQ(f.simLive_.simModule_->ReadAssignment().simLastData_, SimSlotId {1});
    EXPECT_EQ(f.simLive_.simInput_.simParameters_->simWrites_, (std::vector<std::pair<std::string, std::string>> {
        {kPreference, "true"}, {kPrimary, "1"}, {kIccid, kEncoded1}, {kData, "1"}}));
    const std::vector<std::pair<SimSlotId, SimSubscriptionId>> change {{{1}, {41}}};
    EXPECT_EQ(f.simLive_.simInput_.simOutput_->simMainChanges_, change);
    EXPECT_EQ(f.simLive_.simInput_.simOutput_->simDataChanges_, change);
    EXPECT_EQ(f.simHost_->simAccountsChanged_, 1u);
    EXPECT_TRUE(f.simLive_.simInput_.simCompletion_->simResults_.empty());
    EXPECT_EQ(f.simLive_.simInput_.simRadio_->simCommands_, 0u);
    EXPECT_EQ(f.simLive_.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
    std::weak_ptr<SimModule> weak = f.simLive_.simModule_;
    f.simLive_.simModule_.reset();
    EXPECT_TRUE(weak.expired());
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Primary.EntryPreservesPermissionSlotAndMissingBindingOrder
// business: Primary 兼容入口与原请求完成 / Entry Preserves Permission Slot And Missing Binding Order
// preconditions: 双槽绑定和可控 Radio/参数/调用者条件
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetPrimarySlotId
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetPrimarySlotId → SimLegacyFacade::SetPrimarySlotId ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
// test_doubles: RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_TRUE(f.simLive_.simInput_.simParameters_->simWrites_.empty()) | EXPECT_EQ(f.simHost_->simAccountsChanged_, 0u) | EXPECT_TRUE(f.simHost_->simCalls_.empty())
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetPrimarySlotId
// coverage_boundary: 产品 IPC/权限、真实 Radio/参数和系统通知交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Primary, EntryPreservesPermissionSlotAndMissingBindingOrder)
{
    using namespace OHOS::Telephony;
    LivePrimaryTestFixture f;
    f.simHost_->simSystem_ = false;
    f.simHost_->simPermitted_ = false;
    f.simHost_->simSlotSupported_ = false;
    EXPECT_EQ(f.simLive_.simModule_->SetPrimarySlotId(-1, {7}), TELEPHONY_ERR_ILLEGAL_USE_OF_SYSTEM_API);
    EXPECT_EQ(f.simHost_->simCalls_, std::vector<std::string> {"system"});
    f.simHost_->simCalls_.clear();
    f.simHost_->simSystem_ = true;
    EXPECT_EQ(f.simLive_.simModule_->SetPrimarySlotId(-1, {7}), TELEPHONY_ERR_PERMISSION_ERR);
    EXPECT_EQ(f.simHost_->simCalls_, (std::vector<std::string> {"system", "permission"}));
    f.simHost_->simPermitted_ = true;
    EXPECT_EQ(f.simLive_.simModule_->SetPrimarySlotId(1, {7}), TELEPHONY_ERR_SLOTID_INVALID);
    f.simHost_->simSlotSupported_ = true;
    EXPECT_EQ(f.simLive_.simModule_->SetPrimarySlotId(1, {7}), TELEPHONY_ERR_NO_SIM_CARD);
    EXPECT_TRUE(f.simLive_.simInput_.simParameters_->simWrites_.empty());
    EXPECT_EQ(f.simHost_->simAccountsChanged_, 0u);
    EXPECT_EQ(f.simLive_.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
    f.simHost_->simCalls_.clear();
    EXPECT_EQ(f.simLive_.simModule_->SetPrimarySlotId(1, {7}), TELEPHONY_ERR_LOCAL_PTR_NULL);
    EXPECT_TRUE(f.simHost_->simCalls_.empty());
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Primary.ReplacementDuringPrimarySlotWriteRevokesRemainingKeys
// business: Primary 兼容入口与原请求完成 / Replacement During Primary Slot Write Revokes Remaining Keys
// preconditions: 双槽绑定和可控 Radio/参数/调用者条件
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetPrimarySlotId
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetPrimarySlotId → SimLegacyFacade::SetPrimarySlotId → SimTopologyService::ReadPrimaryTarget → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
// test_doubles: RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_FALSE(f.simLive_.simModule_->ReadAssignment().lastPrimary) | EXPECT_FALSE(f.simLive_.simModule_->ReadAssignment().lastData) | EXPECT_EQ(f.simHost_->simAccountsChanged_, 0u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetPrimarySlotId
// coverage_boundary: 产品 IPC/权限、真实 Radio/参数和系统通知交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Primary, ReplacementDuringPrimarySlotWriteRevokesRemainingKeys)
{
    LivePrimaryTestFixture f;
    ASSERT_NO_FATAL_FAILURE(f.DiscoverBoth());
    const auto old = f.simLive_.simModule_->FindBinding({1});
    ASSERT_TRUE(old);
    f.simLive_.simInput_.simParameters_->simWriteResult_ = [&](const std::string &key) {
        if (key == kPrimary) {
            f.simLive_.simStore_->simProduceStore_ = [](const SimAccountDiscoveryWritePlan &) { return Stored({56}); };
            EXPECT_TRUE(f.simLive_.simModule_->ObserveVerifiedCard({{1}, "USIM"}, 2, "89000000000000000056"));
        }
        return SimAssignmentParameterResult {0, true};
    };
    EXPECT_EQ(f.simLive_.simModule_->SetPrimarySlotId(1, {7}), OHOS::Telephony::TELEPHONY_ERR_FAIL);
    const auto replacement = f.simLive_.simModule_->FindBinding({1});
    ASSERT_TRUE(replacement);
    EXPECT_EQ(replacement->simSubscription_.simLegacySimId_, 56);
    EXPECT_NE(old->simBindingRevision_, replacement->simBindingRevision_);
    EXPECT_EQ(f.simLive_.simInput_.simParameters_->simWrites_, (std::vector<std::pair<std::string, std::string>> {
        {kPreference, "true"}, {kPrimary, "1"}}));
    EXPECT_FALSE(f.simLive_.simModule_->ReadAssignment().simLastPrimary_);
    EXPECT_FALSE(f.simLive_.simModule_->ReadAssignment().simLastData_);
    EXPECT_TRUE(f.simLive_.simInput_.simOutput_->simEvents_.empty());
    EXPECT_EQ(f.simHost_->simAccountsChanged_, 0u);
    EXPECT_EQ(f.simLive_.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Primary.InterruptedIccidWriteRetainsPrefixAndOnlyAcceptsOriginalEvidenceAfterStop
// business: Primary 兼容入口与原请求完成 / Interrupted Iccid Write Retains Prefix And Only Accepts Original Evidence After Stop
// preconditions: 双槽绑定和可控 Radio/参数/调用者条件
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetPrimarySlotId
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetPrimarySlotId → SimLegacyFacade::SetPrimarySlotId → SimTopologyService::ReadPrimaryTarget → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain → SimModule::ReconcilePrimaryParameter
// test_doubles: RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_FALSE(f.simLive_.simModule_->ReadPrimaryProjectionReceipt()) | EXPECT_EQ(parameters.simWrites_.size(), 3u) | EXPECT_EQ(f.simHost_->simAccountsChanged_, 0u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetPrimarySlotId
// coverage_boundary: 产品 IPC/权限、真实 Radio/参数和系统通知交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Primary, InterruptedIccidWriteRetainsPrefixAndOnlyAcceptsOriginalEvidenceAfterStop)
{
    LivePrimaryTestFixture f;
    ASSERT_NO_FATAL_FAILURE(f.DiscoverBoth());
    auto &parameters = *f.simLive_.simInput_.simParameters_;
    parameters.simWriteResult_ = [](const std::string &key) {
        return key == kIccid ? SimAssignmentParameterResult {-1, false} : SimAssignmentParameterResult {0, true};
    };
    EXPECT_EQ(f.simLive_.simModule_->SetPrimarySlotId(1, {7}), OHOS::Telephony::TELEPHONY_ERR_FAIL);
    const auto receipt = f.simLive_.simModule_->ReadPrimaryProjectionReceipt();
    ASSERT_TRUE(receipt);
    ASSERT_TRUE(receipt->simWrites_[0] && receipt->simWrites_[1] && receipt->simWrites_[2]);
    EXPECT_EQ(receipt->simWrites_[0]->simOutcome_.simEffect_, SimEffectKnowledge::ConfirmedApplied);
    EXPECT_EQ(receipt->simWrites_[1]->simOutcome_.simEffect_, SimEffectKnowledge::ConfirmedApplied);
    EXPECT_EQ(receipt->simWrites_[2]->simOutcome_.simEffect_, SimEffectKnowledge::Unknown);
    EXPECT_FALSE(receipt->simWrites_[2]->simOutcome_.simCall_.simCallFinished_);
    EXPECT_FALSE(receipt->simWrites_[3]);
    EXPECT_FALSE(f.simLive_.simModule_->ReadAssignment().simLastPrimary_);
    EXPECT_EQ(f.simLive_.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::BusinessEffectsUnresolved);
    EXPECT_EQ(f.simLive_.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::BusinessEffectsUnresolved);
    const auto original = receipt->simWrites_[2]->simOperation_;
    auto wrong = original;
    ++wrong.simOriginal_.simAttempt_;
    EXPECT_FALSE(f.simLive_.simModule_->ReconcilePrimaryParameter(wrong));
    EXPECT_EQ(parameters.simEvidenceReads_, 0u);
    auto wrongEpoch = original;
    wrongEpoch.simOriginal_.simRequest_.simEpoch_ = {0, 0};
    EXPECT_FALSE(f.simLive_.simModule_->ReconcilePrimaryParameter(wrongEpoch));
    auto wrongOwner = original;
    wrongOwner.simOriginal_.simRequest_.simOwner_ = SimRequestOwner::LocalCard;
    EXPECT_FALSE(f.simLive_.simModule_->ReconcilePrimaryParameter(wrongOwner));
    parameters.simValues_[kIccid] = kEncoded1;
    EXPECT_FALSE(f.simLive_.simModule_->ReconcilePrimaryParameter(original));
    parameters.simEvidence_ = SimTrackedParameterEvidence {wrong, {{0, true}, SimEffectKnowledge::ConfirmedApplied}};
    EXPECT_FALSE(f.simLive_.simModule_->ReconcilePrimaryParameter(original));
    parameters.simEvidence_ = SimTrackedParameterEvidence {original, {{0, true}, SimEffectKnowledge::ConfirmedApplied}};
    EXPECT_TRUE(f.simLive_.simModule_->ReconcilePrimaryParameter(original));
    EXPECT_FALSE(f.simLive_.simModule_->ReconcilePrimaryParameter(original));
    EXPECT_FALSE(f.simLive_.simModule_->ReadPrimaryProjectionReceipt());
    EXPECT_EQ(parameters.simWrites_.size(), 3u);
    EXPECT_TRUE(f.simLive_.simInput_.simOutput_->simEvents_.empty());
    EXPECT_EQ(f.simHost_->simAccountsChanged_, 0u);
    EXPECT_EQ(f.simLive_.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Primary.OriginalStoreReceiptCanBeReconciledDuringCloseObservation
// business: Primary 兼容入口与原请求完成 / Original Store Receipt Can Be Reconciled During Close Observation
// preconditions: 双槽绑定和可控 Radio/参数/调用者条件
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetPrimarySlotId
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetPrimarySlotId → SimLegacyFacade::SetPrimarySlotId → SimTopologyService::ReadPrimaryTarget → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::ReconcilePrimaryParameter → SimModule::StopAcceptingAndDrain
// test_doubles: RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: ASSERT_TRUE(receipt && receipt->simWrites_[2]) | EXPECT_FALSE(module->ReadPrimaryProjectionReceipt())
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetPrimarySlotId
// coverage_boundary: 产品 IPC/权限、真实 Radio/参数和系统通知交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Primary, OriginalStoreReceiptCanBeReconciledDuringCloseObservation)
{
    LivePrimaryTestFixture f;
    ASSERT_NO_FATAL_FAILURE(f.DiscoverBoth());
    auto &module = f.simLive_.simModule_;
    auto &parameters = *f.simLive_.simInput_.simParameters_;
    parameters.simWriteResult_ = [](const std::string &key) {
        return key == kIccid ? SimAssignmentParameterResult {-1, false} : SimAssignmentParameterResult {0, true};
    };
    EXPECT_EQ(module->SetPrimarySlotId(1, {7}), OHOS::Telephony::TELEPHONY_ERR_FAIL);
    const auto receipt = module->ReadPrimaryProjectionReceipt();
    ASSERT_TRUE(receipt && receipt->simWrites_[2]);
    const auto original = receipt->simWrites_[2]->simOperation_;
    parameters.simEvidence_ = SimTrackedParameterEvidence {original, {{0, true}, SimEffectKnowledge::ConfirmedApplied}};
    bool called = false;
    f.simLive_.simInput_.simDispatch_->simAfterAudit_ = [&] {
        if (!std::exchange(called, true)) { EXPECT_TRUE(module->ReconcilePrimaryParameter(original)); }
    };

    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::CallbacksStillInFlight);
    EXPECT_TRUE(called);
    EXPECT_FALSE(module->ReadPrimaryProjectionReceipt());
    EXPECT_FALSE(module->ReconcilePrimaryParameter(original));
    EXPECT_TRUE(f.simLive_.simInput_.simOutput_->simEvents_.empty());
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Primary.CompletedLegacyParameterErrorsReturnSuccessAndRetainOnlyIndeterminateEffects
// business: Primary 兼容入口与原请求完成 / Completed Legacy Parameter Errors Return Success And Retain Only Indeterminate Effects
// preconditions: 双槽绑定和可控 Radio/参数/调用者条件
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetPrimarySlotId
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetPrimarySlotId → SimLegacyFacade::SetPrimarySlotId → SimTopologyService::ReadPrimaryTarget → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::InvalidateVerifiedCard → SimModule::StopAcceptingAndDrain → SimModule::ReconcilePrimaryParameter
// test_doubles: RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_FALSE(f.simLive_.simModule_->ReadPrimaryProjectionReceipt()) | EXPECT_EQ(parameters.simWrites_.size(), 4u) | EXPECT_EQ(f.simHost_->simAccountsChanged_, 1u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetPrimarySlotId
// coverage_boundary: 产品 IPC/权限、真实 Radio/参数和系统通知交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Primary, CompletedLegacyParameterErrorsReturnSuccessAndRetainOnlyIndeterminateEffects)
{
    LivePrimaryTestFixture f;
    ASSERT_NO_FATAL_FAILURE(f.DiscoverBoth());
    auto &parameters = *f.simLive_.simInput_.simParameters_;
    parameters.simWriteResult_ = [](const std::string &key) {
        return key == kPrimary || key == kIccid || key == kData ? SimAssignmentParameterResult {-1, true} :
            SimAssignmentParameterResult {0, true};
    };
    parameters.simClassify_ = [](const SimTrackedParameterOperation &operation, SimAssignmentParameterResult call) {
        if (operation.simKey_ == SimTrackedParameterKey::PrimarySlot) {
            return SimTrackedParameterOutcome {call, SimEffectKnowledge::ConfirmedNotApplied};
        }
        return SimTrackedParameterOutcome {call, call.simParameterResult_ == 0 ?
            SimEffectKnowledge::ConfirmedApplied : SimEffectKnowledge::Unknown};
    };
    EXPECT_EQ(f.simLive_.simModule_->SetPrimarySlotId(1, {7}), OHOS::Telephony::TELEPHONY_ERR_SUCCESS);
    const auto receipt = f.simLive_.simModule_->ReadPrimaryProjectionReceipt();
    ASSERT_TRUE(receipt && receipt->simWrites_[1] && receipt->simWrites_[2] && receipt->simWrites_[3]);
    EXPECT_TRUE(receipt->simBusinessSucceeded_);
    EXPECT_EQ(receipt->simWrites_[1]->simOutcome_.simEffect_, SimEffectKnowledge::ConfirmedNotApplied);
    EXPECT_EQ(receipt->simWrites_[2]->simOutcome_.simEffect_, SimEffectKnowledge::Unknown);
    EXPECT_TRUE(receipt->simWrites_[2]->simOutcome_.simCall_.simCallFinished_);
    EXPECT_EQ(f.simLive_.simModule_->ReadAssignment().simLastPrimary_, SimSlotId {1});
    EXPECT_EQ(f.simLive_.simModule_->ReadAssignment().simLastData_, SimSlotId {1});
    EXPECT_TRUE(f.simLive_.simModule_->InvalidateVerifiedCard({f.simLive_.simModule_->Epoch(), {{1}, "USIM"}, 1}));
    EXPECT_EQ(f.simLive_.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::BusinessEffectsUnresolved);
    EXPECT_FALSE(f.simLive_.simModule_->ReconcilePrimaryParameter(receipt->simWrites_[1]->simOperation_));
    const auto iccid = receipt->simWrites_[2]->simOperation_;
    const auto data = receipt->simWrites_[3]->simOperation_;
    parameters.simEvidence_ = SimTrackedParameterEvidence {data, {{-1, true}, SimEffectKnowledge::ConfirmedNotApplied}};
    EXPECT_FALSE(f.simLive_.simModule_->ReconcilePrimaryParameter(iccid));
    EXPECT_TRUE(f.simLive_.simModule_->ReconcilePrimaryParameter(data));
    EXPECT_FALSE(f.simLive_.simModule_->ReconcilePrimaryParameter(data));
    EXPECT_EQ(f.simLive_.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::BusinessEffectsUnresolved);
    parameters.simEvidence_ = SimTrackedParameterEvidence {iccid, {{0, true}, SimEffectKnowledge::ConfirmedApplied}};
    EXPECT_TRUE(f.simLive_.simModule_->ReconcilePrimaryParameter(iccid));
    EXPECT_FALSE(f.simLive_.simModule_->ReadPrimaryProjectionReceipt());
    EXPECT_EQ(parameters.simWrites_.size(), 4u);
    EXPECT_EQ(f.simLive_.simInput_.simOutput_->simEvents_, (std::vector<std::string> {"primary", "data"}));
    EXPECT_EQ(f.simHost_->simAccountsChanged_, 1u);
    EXPECT_EQ(f.simLive_.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Primary.StopInFlightAndDuringOriginalNotificationRetainsCallUntilReturn
// business: Primary 兼容入口与原请求完成 / Stop In Flight And During Original Notification Retains Call Until Return
// preconditions: 双槽绑定和可控 Radio/参数/调用者条件
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetPrimarySlotId
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetPrimarySlotId → SimLegacyFacade::SetPrimarySlotId → SimTopologyService::ReadPrimaryTarget → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
// test_doubles: RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(f.simHost_->simAccountsChanged_, 1u) | EXPECT_EQ(f.simLive_.simModule_->StopAcceptingAndDrain(), Drain::Drained) | EXPECT_EQ(f.simLive_.simInput_.simDispatch_->seals, 1u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetPrimarySlotId
// coverage_boundary: 产品 IPC/权限、真实 Radio/参数和系统通知交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Primary, StopInFlightAndDuringOriginalNotificationRetainsCallUntilReturn)
{
    using Drain = SimModule::DrainResult;
    LivePrimaryTestFixture f;
    ASSERT_NO_FATAL_FAILURE(f.DiscoverBoth());
    std::promise<void> inStore;
    std::promise<void> release;
    auto continueStore = release.get_future();
    f.simLive_.simInput_.simParameters_->simWriteResult_ = [&](const std::string &key) {
        if (key == kPrimary) {
            inStore.set_value();
            continueStore.wait();
        }
        return SimAssignmentParameterResult {0, true};
    };
    f.simHost_->simOnAccountChanged_ = [&] {
        EXPECT_EQ(f.simLive_.simModule_->StopAcceptingAndDrain(), Drain::CallbacksStillInFlight);
    };
    auto running = std::async(std::launch::async, [&] { return f.simLive_.simModule_->SetPrimarySlotId(1, {7}); });
    inStore.get_future().wait();
    EXPECT_EQ(f.simLive_.simModule_->StopAcceptingAndDrain(), Drain::CallbacksStillInFlight);
    EXPECT_EQ(f.simLive_.simModule_->SetPrimarySlotId(1, {7}), OHOS::Telephony::TELEPHONY_ERR_LOCAL_PTR_NULL);
    release.set_value();
    EXPECT_EQ(running.get(), OHOS::Telephony::TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(f.simHost_->simAccountsChanged_, 1u);
    EXPECT_EQ(f.simLive_.simModule_->StopAcceptingAndDrain(), Drain::Drained);
    EXPECT_EQ(f.simLive_.simInput_.simDispatch_->simSeals_, 1u);
}


// SIM_TEST_FLOW_BEGIN
// id: AF2Primary.IndependentRepeatedSelectionPreservesLegacyMainAnnouncementDeduplication
// business: Primary 兼容入口与原请求完成 / Independent Repeated Selection Preserves Legacy Main Announcement Deduplication
// preconditions: 双槽绑定和可控 Radio/参数/调用者条件
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetPrimarySlotId
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetPrimarySlotId → SimLegacyFacade::SetPrimarySlotId → SimTopologyService::ReadPrimaryTarget → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
// test_doubles: RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(f.simLive_.simInput_.simParameters_->simWrites_.size(), 8u) | EXPECT_EQ(f.simHost_->simAccountsChanged_, 2u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetPrimarySlotId
// coverage_boundary: 产品 IPC/权限、真实 Radio/参数和系统通知交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Primary, IndependentRepeatedSelectionPreservesLegacyMainAnnouncementDeduplication)
{
    LivePrimaryTestFixture f;
    ASSERT_NO_FATAL_FAILURE(f.DiscoverBoth());
    EXPECT_EQ(f.simLive_.simModule_->SetPrimarySlotId(1, {7}), OHOS::Telephony::TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(f.simLive_.simModule_->SetPrimarySlotId(1, {7}), OHOS::Telephony::TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(f.simLive_.simInput_.simParameters_->simWrites_.size(), 8u);
    EXPECT_EQ(f.simLive_.simInput_.simOutput_->simEvents_, (std::vector<std::string> {"primary", "data", "data"}));
    EXPECT_EQ(f.simHost_->simAccountsChanged_, 2u);
    EXPECT_EQ(f.simLive_.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

namespace {
std::shared_ptr<SimSlotCatalog> PrimaryZeroCatalog()
{
    return std::make_shared<SimSlotCatalog>(std::vector<SimSlotDescriptor> {
        {{0}, SimEndpointKind::Physical, 0, SimRadioDomainId {"m0"}, SimVisibilityClass::Ordinary, false},
        {{1}, SimEndpointKind::Physical, 1, SimRadioDomainId {"m1"}, SimVisibilityClass::Ordinary, false}},
        SimLegacyCapacityMeasures {2, 2, 2, 2, 2});
}
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: AF2Data.LiveDualSimSetDefaultDataThroughLegacyEntry
// business: 默认 Data 与共享写集 / Live Dual Sim Set Default Data Through Legacy Entry
// preconditions: 受控双槽拓扑及参数结果
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetDefaultCellularDataSlotId
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetDefaultCellularDataSlotId → SimLegacyFacade::SetDefaultCellularDataSlotId → SimTopologyService::ReadPrimaryTarget → SetLegacyDefaultData → SimAssignmentService::SetDefaultRole ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
// test_doubles: FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；RecordingAssignmentOutputPort → SimAssignmentOutputPort；FakeDiscoveryAccountStore → SimAccountStore
// assertions: EXPECT_EQ(f.simHost_->simAccountsChanged_, 2u) | EXPECT_TRUE(f.simLive_.simInput_.simCompletion_->simResults_.empty()) | EXPECT_EQ(f.simLive_.simInput_.simRadio_->simCommands_, 0u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetDefaultCellularDataSlotId
// coverage_boundary: 产品权限、系统参数及广播交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Data, LiveDualSimSetDefaultDataThroughLegacyEntry)
{
    using namespace OHOS::Telephony;
    LivePrimaryTestFixture f(PrimaryZeroCatalog());
    f.simLive_.simInput_.simRadio_->simPrimaryEndpoint_ = {0};
    ASSERT_NO_FATAL_FAILURE(f.DiscoverBoth());
    auto &module = f.simLive_.simModule_;
    const auto binding = module->FindBinding({1});
    ASSERT_TRUE(binding);
    ASSERT_TRUE(module->ReadAccount(binding->simSubscription_));
    EXPECT_EQ(binding->simSubscription_, SimSubscriptionId {41});
    ASSERT_EQ(module->SetPrimarySlotId(0, {7}), TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(module->ReadAssignment().simDefaultData_, SimSubscriptionId {40});

    auto &parameters = *f.simLive_.simInput_.simParameters_;
    auto &output = *f.simLive_.simInput_.simOutput_;
    const auto previous = parameters.simValues_;
    parameters.simWrites_.clear();
    output.simEvents_.clear();
    output.simDataChanges_.clear();
    SimGuard::Primary::Observation observation;
    observation.Begin();
    parameters.simWriteResult_ = [&](const std::string &key) {
        observation.Add("parameter_write", {{"key", key}, {"value", parameters.simWrites_.back().second}});
        return SimAssignmentParameterResult {0, true};
    };
    output.simOnDataChanged_ = [&](SimSubscriptionId subscription) {
        observation.Add("publication", {{"action", "usual.event.SIM.DEFAULT_DATA_SUBSCRIPTION_CHANGED"},
            {"sim", std::to_string(subscription.simLegacySimId_)}});
    };
    output.simOnDataBehavior_ = [&](SimSlotId slot) {
        observation.Add("diagnostic", {{"name", "SET_DEFAULT_CELLULAR_DATA"},
            {"slot", std::to_string(slot.simLegacySlotId_)}});
    };
    f.simHost_->simOnAccountChanged_ = [&] {
        observation.Add("diagnostic", {{"name", "ACCOUNT_NOTIFY"}});
        EXPECT_EQ(output.simEvents_, (std::vector<std::string> {"data", "data-behavior"}));
        EXPECT_EQ(module->ReadAssignment().simDefaultData_, binding->simSubscription_);
    };
    int result = -1;
    int selectedSlot = -1;
    int selectedSim = -1;
    SimGuard::ExerciseIndependentDataSelection(
        [&](int slot) { return module->SetDefaultCellularDataSlotId(slot, {7}); },
        [&] { return module->ReadAssignment().simLastData_.value_or(SimSlotId {-1}).simLegacySlotId_; },
        [&](int &sim) {
            const auto subscription = module->ReadAssignment().simDefaultData_;
            if (!subscription) { return TELEPHONY_ERR_FAIL; }
            sim = subscription->simLegacySimId_;
            return TELEPHONY_ERR_SUCCESS;
        }, binding->simSubscription_.simLegacySimId_, result, selectedSlot, selectedSim);
    EXPECT_EQ(module->ReadAssignment().simLastPrimary_, SimSlotId {0});
    EXPECT_EQ(parameters.simWrites_, (std::vector<std::pair<std::string, std::string>> {{kData, "1"}}));
    auto expected = previous;
    expected[kData] = "1";
    EXPECT_EQ(parameters.simValues_, expected);
    EXPECT_EQ(output.simDataChanges_, (std::vector<std::pair<SimSlotId, SimSubscriptionId>> {{{1}, {41}}}));
    EXPECT_EQ(output.simDataBehavior_, (std::vector<SimSlotId> {{1}}));
    EXPECT_EQ(output.simMainChanges_.size(), 1u);
    EXPECT_EQ(f.simHost_->simAccountsChanged_, 2u);
    observation.Add("api_return", {{"result", std::to_string(result)}});
    const auto view = module->ReadAssignment();
    ASSERT_TRUE(view.simLastPrimary_ && view.simLastData_ && view.simDefaultData_);
    RecordProperty("default_data_observation", observation.Snapshot(parameters.simValues_,
        {{"primary", std::to_string(view.simLastPrimary_->simLegacySlotId_)}, {"data", std::to_string(selectedSlot)},
            {"subscription", std::to_string(selectedSim)}}));
    EXPECT_TRUE(f.simLive_.simInput_.simCompletion_->simResults_.empty());
    EXPECT_EQ(f.simLive_.simInput_.simRadio_->simCommands_, 0u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
    std::weak_ptr<SimModule> weak = module;
    module.reset();
    EXPECT_TRUE(weak.expired());
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Data.RepeatedSelectionAndMoveBackEachPublish
// business: 默认 Data 与共享写集 / Repeated Selection And Move Back Each Publish
// preconditions: 受控双槽拓扑及参数结果
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetDefaultCellularDataSlotId
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetDefaultCellularDataSlotId → SimLegacyFacade::SetDefaultCellularDataSlotId → SimTopologyService::ReadPrimaryTarget → SetLegacyDefaultData → SimAssignmentService::SetDefaultRole ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
// test_doubles: FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；RecordingAssignmentOutputPort → SimAssignmentOutputPort；FakeDiscoveryAccountStore → SimAccountStore
// assertions: EXPECT_EQ(input.simParameters_->simWrites_, (std::vector<std::pair<std::string, std::string>> { {kData, "1"}, {kData, "1"}, {kData, "0"}})) | EXPECT_EQ(f.simHost_->simAccountsChanged_, 3u) | EXPECT_EQ(f.simLive_.simModule_->ReadAssignment().defaultData, SimSubscriptionId {40})
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetDefaultCellularDataSlotId
// coverage_boundary: 产品权限、系统参数及广播交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Data, RepeatedSelectionAndMoveBackEachPublish)
{
    using namespace OHOS::Telephony;
    LivePrimaryTestFixture f(PrimaryZeroCatalog());
    ASSERT_NO_FATAL_FAILURE(f.DiscoverBoth());
    for (const int slot : {1, 1, 0}) {
        EXPECT_EQ(f.simLive_.simModule_->SetDefaultCellularDataSlotId(slot, {7}), TELEPHONY_ERR_SUCCESS);
    }
    const auto &input = f.simLive_.simInput_;
    EXPECT_EQ(input.simParameters_->simWrites_, (std::vector<std::pair<std::string, std::string>> {
        {kData, "1"}, {kData, "1"}, {kData, "0"}}));
    EXPECT_EQ(input.simOutput_->simDataChanges_, (std::vector<std::pair<SimSlotId, SimSubscriptionId>> {
        {{1}, {41}}, {{1}, {41}}, {{0}, {40}}}));
    EXPECT_EQ(input.simOutput_->simDataBehavior_, (std::vector<SimSlotId> {{1}, {1}, {0}}));
    EXPECT_EQ(f.simHost_->simAccountsChanged_, 3u);
    EXPECT_EQ(f.simLive_.simModule_->ReadAssignment().simDefaultData_, SimSubscriptionId {40});
    EXPECT_EQ(f.simLive_.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Data.AuthorizationPrecedesMissingCardAndMissingBinding
// business: 默认 Data 与共享写集 / Authorization Precedes Missing Card And Missing Binding
// preconditions: 受控双槽拓扑及参数结果
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetDefaultCellularDataSlotId
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetDefaultCellularDataSlotId → SimLegacyFacade::SetDefaultCellularDataSlotId ⇢ 后续输入/回执：SimModule::ReconcileDiscovery → SimModule::InvalidateVerifiedCard → SimModule::StopAcceptingAndDrain
// test_doubles: FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；RecordingAssignmentOutputPort → SimAssignmentOutputPort；FakeDiscoveryAccountStore → SimAccountStore
// assertions: EXPECT_FALSE(f.simLive_.simModule_->FindBinding({1})) | EXPECT_TRUE(f.simLive_.simInput_.simParameters_->simWrites_.empty()) | EXPECT_EQ(f.simHost_->simAccountsChanged_, 0u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetDefaultCellularDataSlotId
// coverage_boundary: 产品权限、系统参数及广播交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Data, AuthorizationPrecedesMissingCardAndMissingBinding)
{
    using namespace OHOS::Telephony;
    LivePrimaryTestFixture f;
    f.simHost_->simSystem_ = false;
    f.simHost_->simPermitted_ = false;
    EXPECT_EQ(f.simLive_.simModule_->SetDefaultCellularDataSlotId(-1, {7}), TELEPHONY_ERR_ILLEGAL_USE_OF_SYSTEM_API);
    EXPECT_EQ(f.simHost_->simCalls_, std::vector<std::string> {"system"});
    f.simHost_->simSystem_ = true;
    EXPECT_EQ(f.simLive_.simModule_->SetDefaultCellularDataSlotId(-1, {7}), TELEPHONY_ERR_PERMISSION_ERR);
    f.simHost_->simPermitted_ = true;
    EXPECT_EQ(f.simLive_.simModule_->SetDefaultCellularDataSlotId(2, {7}), TELEPHONY_ERR_NO_SIM_CARD);
    EXPECT_EQ(f.simLive_.simModule_->SetDefaultCellularDataSlotId(1, {7}), TELEPHONY_ERR_NO_SIM_CARD);
    f.simLive_.simStore_->simStored_ = {-1, {}, false, true, SimEffectKnowledge::Unknown};
    ASSERT_TRUE(f.simLive_.simModule_->ObserveVerifiedCard({{1}, "USIM"}, 1, kRaw1));
    EXPECT_FALSE(f.simLive_.simModule_->FindBinding({1}));
    EXPECT_EQ(f.simLive_.simModule_->SetDefaultCellularDataSlotId(1, {7}), TELEPHONY_ERR_SLOTID_INVALID);
    EXPECT_TRUE(f.simLive_.simInput_.simParameters_->simWrites_.empty());
    EXPECT_TRUE(f.simLive_.simInput_.simOutput_->simEvents_.empty());
    EXPECT_EQ(f.simHost_->simAccountsChanged_, 0u);
    const auto plan = *f.simLive_.simStore_->simLastPlan_;
    f.simLive_.simStore_->ProveApplied(plan, {41});
    ASSERT_TRUE(f.simLive_.simModule_->ReconcileDiscovery(plan.simCall_));
    ASSERT_TRUE(f.simLive_.simModule_->InvalidateVerifiedCard({f.simLive_.simModule_->Epoch(), {{1}, "USIM"}, 1}));
    EXPECT_EQ(f.simLive_.simModule_->SetDefaultCellularDataSlotId(1, {7}), TELEPHONY_ERR_NO_SIM_CARD);
    EXPECT_TRUE(f.simLive_.simInput_.simParameters_->simWrites_.empty());
    EXPECT_EQ(f.simLive_.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Data.PrimaryAndDataRejectCompetingSharedWriteInBothOrders
// business: 默认 Data 与共享写集 / Primary And Data Reject Competing Shared Write In Both Orders
// preconditions: 受控双槽拓扑及参数结果
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetDefaultCellularDataSlotId
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetDefaultCellularDataSlotId → SimLegacyFacade::SetDefaultCellularDataSlotId → SimTopologyService::ReadPrimaryTarget → SetLegacyDefaultData → SimAssignmentService::SetDefaultRole ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
// test_doubles: FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；RecordingAssignmentOutputPort → SimAssignmentOutputPort；FakeDiscoveryAccountStore → SimAccountStore
// assertions: EXPECT_EQ(module->ReadAssignment().defaultData, SimSubscriptionId {primaryFirst ? 40 : 41}) | EXPECT_EQ(f.simHost_->simAccountsChanged_, 1u) | EXPECT_EQ(f.simLive_.simInput_.simRadio_->simCommands_, 0u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetDefaultCellularDataSlotId
// coverage_boundary: 产品权限、系统参数及广播交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Data, PrimaryAndDataRejectCompetingSharedWriteInBothOrders)
{
    using namespace OHOS::Telephony;
    for (const bool primaryFirst : {true, false}) {
        LivePrimaryTestFixture f(PrimaryZeroCatalog());
        f.simLive_.simInput_.simRadio_->simPrimaryEndpoint_ = {0};
        ASSERT_NO_FATAL_FAILURE(f.DiscoverBoth());
        auto &module = f.simLive_.simModule_;
        auto &parameters = *f.simLive_.simInput_.simParameters_;
        std::promise<void> entered;
        std::promise<void> release;
        auto resume = release.get_future();
        parameters.simWriteResult_ = [&](const std::string &key) {
            if (key == (primaryFirst ? kPrimary : kData)) {
                entered.set_value();
                resume.wait();
            }
            return SimAssignmentParameterResult {0, true};
        };
        auto active = std::async(std::launch::async, [&] {
            return primaryFirst ? module->SetPrimarySlotId(0, {7}) : module->SetDefaultCellularDataSlotId(1, {7});
        });
        if (entered.get_future().wait_for(std::chrono::seconds(3)) != std::future_status::ready) {
            release.set_value();
            FAIL() << "Original parameter call did not start";
        }
        const auto writes = parameters.simWrites_.size();
        const auto competing = primaryFirst ? module->SetDefaultCellularDataSlotId(1, {7}) :
            module->SetPrimarySlotId(0, {7});
        EXPECT_EQ(competing, TELEPHONY_ERR_FAIL);
        EXPECT_EQ(parameters.simWrites_.size(), writes);
        release.set_value();
        EXPECT_EQ(active.get(), TELEPHONY_ERR_SUCCESS);
        EXPECT_EQ(module->ReadAssignment().simDefaultData_, SimSubscriptionId {primaryFirst ? 40 : 41});
        EXPECT_EQ(f.simHost_->simAccountsChanged_, 1u);
        EXPECT_EQ(f.simLive_.simInput_.simRadio_->simCommands_, 0u);
        EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
    }
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Data.CompletedParameterFailurePreservesLegacyResultAndKnownDisposition
// business: 默认 Data 与共享写集 / Completed Parameter Failure Preserves Legacy Result And Known Disposition
// preconditions: 受控双槽拓扑及参数结果
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetDefaultCellularDataSlotId
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetDefaultCellularDataSlotId → SimLegacyFacade::SetDefaultCellularDataSlotId → SimTopologyService::ReadPrimaryTarget → SetLegacyDefaultData → SimAssignmentService::SetDefaultRole ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
// test_doubles: FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；RecordingAssignmentOutputPort → SimAssignmentOutputPort；FakeDiscoveryAccountStore → SimAccountStore
// assertions: EXPECT_EQ(f.simLive_.simModule_->ReadAssignment().defaultData, SimSubscriptionId {41}) | EXPECT_FALSE(f.simLive_.simModule_->ReadDataParameterReceipt()) | EXPECT_EQ(f.simHost_->simAccountsChanged_, 1u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetDefaultCellularDataSlotId
// coverage_boundary: 产品权限、系统参数及广播交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Data, CompletedParameterFailurePreservesLegacyResultAndKnownDisposition)
{
    using namespace OHOS::Telephony;
    LivePrimaryTestFixture f(PrimaryZeroCatalog());
    ASSERT_NO_FATAL_FAILURE(f.DiscoverBoth());
    auto &parameters = *f.simLive_.simInput_.simParameters_;
    parameters.simWriteResult_ = [](const std::string &) { return SimAssignmentParameterResult {-9, true}; };
    parameters.simClassify_ = [](const SimTrackedParameterOperation &, SimAssignmentParameterResult call) {
        return SimTrackedParameterOutcome {call, SimEffectKnowledge::ConfirmedNotApplied};
    };
    EXPECT_EQ(f.simLive_.simModule_->SetDefaultCellularDataSlotId(1, {7}), TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(parameters.simValues_[kData], "0");
    EXPECT_EQ(f.simLive_.simModule_->ReadAssignment().simDefaultData_, SimSubscriptionId {41});
    EXPECT_FALSE(f.simLive_.simModule_->ReadDataParameterReceipt());
    EXPECT_EQ(f.simLive_.simInput_.simOutput_->simEvents_, (std::vector<std::string> {"data", "data-behavior"}));
    EXPECT_EQ(f.simHost_->simAccountsChanged_, 1u);
    EXPECT_EQ(f.simLive_.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Data.UnknownRetainsSharedWriteUntilOriginalEvidenceAfterStop
// business: 默认 Data 与共享写集 / Unknown Retains Shared Write Until Original Evidence After Stop
// preconditions: 受控双槽拓扑及参数结果
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetDefaultCellularDataSlotId
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetDefaultCellularDataSlotId → SimLegacyFacade::SetDefaultCellularDataSlotId → SimTopologyService::ReadPrimaryTarget → SetLegacyDefaultData → SimAssignmentService::SetDefaultRole ⇢ 后续输入/回执：SimModule::InvalidateVerifiedCard → SimModule::StopAcceptingAndDrain → SimModule::ReconcileDataParameter
// test_doubles: FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；RecordingAssignmentOutputPort → SimAssignmentOutputPort；FakeDiscoveryAccountStore → SimAccountStore
// assertions: EXPECT_EQ(parameters.simWrites_.size(), 1u) | EXPECT_EQ(module->ReadAssignment().defaultData, returned ? std::optional<SimSubscriptionId>(SimSubscriptionId {41}) : std::nullopt) | EXPECT_EQ(f.simHost_->simAccountsChanged_, returned ? 1u : 0u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetDefaultCellularDataSlotId
// coverage_boundary: 产品权限、系统参数及广播交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Data, UnknownRetainsSharedWriteUntilOriginalEvidenceAfterStop)
{
    using namespace OHOS::Telephony;
    using Drain = SimModule::DrainResult;
    for (const bool returned : {false, true}) {
        LivePrimaryTestFixture f(PrimaryZeroCatalog());
        ASSERT_NO_FATAL_FAILURE(f.DiscoverBoth());
        auto &module = f.simLive_.simModule_;
        auto &parameters = *f.simLive_.simInput_.simParameters_;
        parameters.simWriteResult_ = [=](const std::string &) { return SimAssignmentParameterResult {-9, returned}; };
        EXPECT_EQ(module->SetDefaultCellularDataSlotId(1, {7}),
            returned ? TELEPHONY_ERR_SUCCESS : TELEPHONY_ERR_FAIL);
        const auto receipt = module->ReadDataParameterReceipt();
        ASSERT_TRUE(receipt);
        EXPECT_EQ(receipt->simOutcome_.simEffect_, SimEffectKnowledge::Unknown);
        EXPECT_EQ(receipt->simOutcome_.simCall_.simCallFinished_, returned);
        EXPECT_EQ(module->SetPrimarySlotId(0, {7}), TELEPHONY_ERR_FAIL);
        EXPECT_EQ(module->SetDefaultCellularDataSlotId(0, {7}), TELEPHONY_ERR_FAIL);
        EXPECT_TRUE(module->InvalidateVerifiedCard({module->Epoch(), {{1}, "USIM"}, 1}));
        EXPECT_EQ(module->StopAcceptingAndDrain(), Drain::BusinessEffectsUnresolved);
        EXPECT_EQ(module->SetDefaultCellularDataSlotId(0, {7}), TELEPHONY_ERR_LOCAL_PTR_NULL);
        const auto original = receipt->simOperation_;
        auto wrong = original;
        ++wrong.simOriginal_.simAttempt_;
        EXPECT_FALSE(module->ReconcileDataParameter(wrong));
        EXPECT_EQ(parameters.simEvidenceReads_, 0u);
        parameters.simValues_[kData] = "1";
        EXPECT_FALSE(module->ReconcileDataParameter(original));
        parameters.simEvidence_ = SimTrackedParameterEvidence {wrong, {{0, true}, SimEffectKnowledge::ConfirmedApplied}};
        EXPECT_FALSE(module->ReconcileDataParameter(original));
        parameters.simEvidence_ = SimTrackedParameterEvidence {original, {{0, true}, SimEffectKnowledge::ConfirmedApplied}};
        EXPECT_TRUE(module->ReconcileDataParameter(original));
        EXPECT_FALSE(module->ReconcileDataParameter(original));
        EXPECT_FALSE(module->ReadDataParameterReceipt());
        EXPECT_EQ(parameters.simWrites_.size(), 1u);
        EXPECT_EQ(module->ReadAssignment().simDefaultData_, returned ? std::optional<SimSubscriptionId>(SimSubscriptionId {41}) : std::nullopt);
        EXPECT_EQ(f.simLive_.simInput_.simOutput_->simEvents_.size(), returned ? 2u : 0u);
        EXPECT_EQ(f.simHost_->simAccountsChanged_, returned ? 1u : 0u);
        EXPECT_EQ(module->StopAcceptingAndDrain(), Drain::Drained);
    }
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Data.ReplacementDuringOriginalWritePreventsProjectionToNewBinding
// business: 默认 Data 与共享写集 / Replacement During Original Write Prevents Projection To New Binding
// preconditions: 受控双槽拓扑及参数结果
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetDefaultCellularDataSlotId
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetDefaultCellularDataSlotId → SimLegacyFacade::SetDefaultCellularDataSlotId → SimTopologyService::ReadPrimaryTarget → SetLegacyDefaultData → SimAssignmentService::SetDefaultRole ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
// test_doubles: FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；RecordingAssignmentOutputPort → SimAssignmentOutputPort；FakeDiscoveryAccountStore → SimAccountStore
// assertions: EXPECT_EQ(f.simHost_->simAccountsChanged_, 0u) | EXPECT_FALSE(module->ReadDataParameterReceipt()) | EXPECT_EQ(module->ReadAssignment().defaultData, replacement->subscription)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetDefaultCellularDataSlotId
// coverage_boundary: 产品权限、系统参数及广播交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Data, ReplacementDuringOriginalWritePreventsProjectionToNewBinding)
{
    using namespace OHOS::Telephony;
    LivePrimaryTestFixture f(PrimaryZeroCatalog());
    ASSERT_NO_FATAL_FAILURE(f.DiscoverBoth());
    auto &module = f.simLive_.simModule_;
    const auto old = module->FindBinding({1});
    ASSERT_TRUE(old);
    f.simLive_.simInput_.simParameters_->simWriteResult_ = [&](const std::string &) {
        f.simLive_.simStore_->simProduceStore_ = [](const SimAccountDiscoveryWritePlan &) { return Stored({56}); };
        EXPECT_TRUE(module->ObserveVerifiedCard({{1}, "USIM"}, 2, "89000000000000000056"));
        return SimAssignmentParameterResult {0, true};
    };
    EXPECT_EQ(module->SetDefaultCellularDataSlotId(1, {7}), TELEPHONY_ERR_FAIL);
    const auto replacement = module->FindBinding({1});
    ASSERT_TRUE(replacement);
    EXPECT_NE(old->simBindingRevision_, replacement->simBindingRevision_);
    EXPECT_EQ(replacement->simSubscription_, SimSubscriptionId {56});
    EXPECT_EQ(f.simLive_.simInput_.simParameters_->simValues_[kData], "1");
    EXPECT_FALSE(module->ReadAssignment().simDefaultData_);
    EXPECT_TRUE(f.simLive_.simInput_.simOutput_->simEvents_.empty());
    EXPECT_EQ(f.simHost_->simAccountsChanged_, 0u);
    EXPECT_FALSE(module->ReadDataParameterReceipt());
    f.simLive_.simInput_.simParameters_->simWriteResult_ = {};
    EXPECT_EQ(module->SetDefaultCellularDataSlotId(1, {7}), TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(module->ReadAssignment().simDefaultData_, replacement->simSubscription_);
    EXPECT_EQ(f.simLive_.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Data.StopWaitsForParameterAndAccountNotification
// business: 默认 Data 与共享写集 / Stop Waits For Parameter And Account Notification
// preconditions: 受控双槽拓扑及参数结果
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetDefaultCellularDataSlotId
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetDefaultCellularDataSlotId → SimLegacyFacade::SetDefaultCellularDataSlotId → SimTopologyService::ReadPrimaryTarget → SetLegacyDefaultData → SimAssignmentService::SetDefaultRole ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain → SimModule::ReconcileDataParameter
// test_doubles: FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；RecordingAssignmentOutputPort → SimAssignmentOutputPort；FakeDiscoveryAccountStore → SimAccountStore
// assertions: EXPECT_TRUE(receipt) | EXPECT_FALSE(module->ReconcileDataParameter(receipt->operation)) | EXPECT_EQ(f.simHost_->simAccountsChanged_, 1u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetDefaultCellularDataSlotId
// coverage_boundary: 产品权限、系统参数及广播交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Data, StopWaitsForParameterAndAccountNotification)
{
    using namespace OHOS::Telephony;
    using Drain = SimModule::DrainResult;
    LivePrimaryTestFixture f;
    ASSERT_NO_FATAL_FAILURE(f.DiscoverBoth());
    auto &module = f.simLive_.simModule_;
    std::promise<void> entered;
    std::promise<void> release;
    auto resume = release.get_future();
    f.simLive_.simInput_.simParameters_->simWriteResult_ = [&](const std::string &) {
        entered.set_value();
        resume.wait();
        return SimAssignmentParameterResult {0, true};
    };
    f.simHost_->simOnAccountChanged_ = [&] { EXPECT_EQ(module->StopAcceptingAndDrain(), Drain::CallbacksStillInFlight); };
    auto active = std::async(std::launch::async, [&] { return module->SetDefaultCellularDataSlotId(1, {7}); });
    if (entered.get_future().wait_for(std::chrono::seconds(3)) != std::future_status::ready) {
        release.set_value();
        FAIL() << "Original parameter call did not start";
    }
    EXPECT_EQ(module->StopAcceptingAndDrain(), Drain::CallbacksStillInFlight);
    EXPECT_EQ(module->SetDefaultCellularDataSlotId(0, {7}), TELEPHONY_ERR_LOCAL_PTR_NULL);
    const auto receipt = module->ReadDataParameterReceipt();
    EXPECT_TRUE(receipt);
    if (receipt) { EXPECT_FALSE(module->ReconcileDataParameter(receipt->simOperation_)); }
    release.set_value();
    EXPECT_EQ(active.get(), TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(f.simHost_->simAccountsChanged_, 1u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), Drain::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2VoiceSms.LiveDualSimSelectsFourRolesThroughLegacyEntries
// business: 默认 Voice/SMS 分配和回执 / Live Dual Sim Selects Four Roles Through Legacy Entries
// preconditions: 受控双槽拓扑及角色 Provider 事务结果
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetDefaultVoiceSlotId
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetDefaultVoiceSlotId → SimModule::SetDefaultCallMessageRole → SimLegacyFacade::SetDefaultCallMessageRole → SetLegacyDefaultCallMessage → SimAssignmentService::SetDefaultRole ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
// test_doubles: FakeAssignmentRoleProviderPort → SimAssignmentRoleProviderPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；RecordingAssignmentOutputPort → SimAssignmentOutputPort
// assertions: EXPECT_EQ(provider->simPersisted_[SimDefaultRole::Sms], 40) | EXPECT_EQ(f.simHost_->simAccountsChanged_, 4u) | EXPECT_EQ(f.simLive_.simInput_.simRadio_->simCommands_, 0u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetDefaultVoiceSlotId
// coverage_boundary: 真实 Provider、产品权限及广播交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2VoiceSms, LiveDualSimSelectsFourRolesThroughLegacyEntries)
{
    using namespace OHOS::Telephony;
    auto provider = std::make_shared<FakeAssignmentRoleProviderPort>();
    LivePrimaryTestFixture f(PrimaryZeroCatalog(), provider);
    f.simLive_.simInput_.simRadio_->simPrimaryEndpoint_ = {0};
    ASSERT_NO_FATAL_FAILURE(f.DiscoverBoth());
    auto &module = f.simLive_.simModule_;
    ASSERT_EQ(module->SetPrimarySlotId(0, {7}), TELEPHONY_ERR_SUCCESS);
    ASSERT_EQ(module->SetDefaultCellularDataSlotId(1, {7}), TELEPHONY_ERR_SUCCESS);
    const auto parameters = f.simLive_.simInput_.simParameters_->simValues_;
    ASSERT_EQ(module->SetDefaultVoiceSlotId(1, {7}), TELEPHONY_ERR_SUCCESS);
    ASSERT_EQ(module->SetDefaultSmsSlotId(0, {7}), TELEPHONY_ERR_SUCCESS);
    const auto first = module->FindBinding({0});
    const auto second = module->FindBinding({1});
    ASSERT_TRUE(first && second && module->ReadAccount(first->simSubscription_) && module->ReadAccount(second->simSubscription_));
    const auto roles = module->ReadAssignment();
    EXPECT_EQ(roles.simLastPrimary_, SimSlotId {0});
    EXPECT_EQ(roles.simDefaultData_, second->simSubscription_);
    EXPECT_EQ(roles.simDefaultVoice_, second->simSubscription_);
    EXPECT_EQ(roles.simDefaultSms_, first->simSubscription_);
    EXPECT_EQ(provider->simPersisted_[SimDefaultRole::Voice], 41);
    EXPECT_EQ(provider->simPersisted_[SimDefaultRole::Sms], 40);
    EXPECT_EQ(f.simLive_.simInput_.simParameters_->simValues_, parameters);
    EXPECT_EQ(f.simLive_.simInput_.simOutput_->simEvents_,
        (std::vector<std::string> {"primary", "data", "data", "data-behavior", "voice", "sms"}));
    EXPECT_EQ(f.simHost_->simAccountsChanged_, 4u);
    EXPECT_EQ(f.simLive_.simInput_.simRadio_->simCommands_, 0u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
    const std::weak_ptr<SimModule> weak = module;
    module.reset();
    EXPECT_TRUE(weak.expired());
}

namespace {
void VerifyTargetCallMessageRole(SimDefaultRole role)
{
    using namespace OHOS::Telephony;
    auto provider = std::make_shared<FakeAssignmentRoleProviderPort>();
    LivePrimaryTestFixture f(PrimaryZeroCatalog(), provider);
    ASSERT_NO_FATAL_FAILURE(f.DiscoverBoth());
    auto &module = f.simLive_.simModule_;
    const bool voice = role == SimDefaultRole::Voice;
    const auto setRole = [&](int slot) {
        return voice ? module->SetDefaultVoiceSlotId(slot, {7}) : module->SetDefaultSmsSlotId(slot, {7});
    };
    const auto getSlot = [&] {
        const auto assignment = module->ReadAssignment();
        const auto identity = voice ? assignment.simDefaultVoice_ : assignment.simDefaultSms_;
        for (const int slot : {0, 1}) {
            const auto binding = module->FindBinding({slot});
            if (binding && identity == binding->simSubscription_) { return slot; }
        }
        return -1;
    };
    const auto [selected, cleared, clearResult] = SimGuard::ExerciseDefaultCallMessage(setRole, getSlot,
        [&](bool fail) {
            if (fail) {
                provider->simControl_ = [](const auto &) {
                    return SimRoleProviderOutcome {-1, true, SimRoleProviderEffect::NotWritten};
                };
            } else {
                provider->simControl_ = {};
            }
        }, [&] { f.simLive_.simInput_.simOutput_->simPublishRole_ = false; }, voice ? -1 : 0);
    const auto assignment = module->ReadAssignment();
    EXPECT_FALSE(voice ? assignment.simVoicePreference_ : assignment.simSmsPreference_);
    const auto &events = f.simLive_.simInput_.simOutput_->simRoleChanges_;
    std::vector<std::pair<SimDefaultRole, int32_t>> expected;
    for (const auto simId : SimGuard::DefaultCallMessageWrites(41)) { expected.emplace_back(role, simId); }
    EXPECT_EQ(provider->simWrites_, expected);
    EXPECT_EQ(provider->simPersisted_[role], 0);
    EXPECT_EQ(events, (std::vector<std::pair<SimDefaultRole, std::optional<SimSubscriptionId>>> {
        {role, SimSubscriptionId {41}}, {role, std::nullopt}}));
    EXPECT_EQ(f.simHost_->simAccountsChanged_, 3u);
    EXPECT_TRUE(f.simLive_.simInput_.simParameters_->simWrites_.empty());
    using SimGuard::Primary::Json;
    testing::Test::RecordProperty("default_call_message_observation", Json({
        {"selected", std::to_string(selected)}, {"cleared", std::to_string(cleared)},
        {"clearResult", std::to_string(clearResult)}, {"writes", std::to_string(provider->simWrites_.size())},
        {"announcements", std::to_string(events.size())},
        {"accountNotifications", std::to_string(f.simHost_->simAccountsChanged_)},
        {"identity", provider->simWrites_ == expected ? "true" : "false"}
    }));
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: AF2VoiceSms.DefaultVoiceProviderAndNotificationContract
// business: 默认 Voice/SMS 分配和回执 / Default Voice Provider And Notification Contract
// preconditions: 两张已发现卡；选择与清除角色，模拟一次 Provider 拒绝及通知失败
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetDefaultVoiceSlotId
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetDefaultVoiceSlotId → SimModule::SetDefaultCallMessageRole → SimLegacyFacade::SetDefaultCallMessageRole → SetLegacyDefaultCallMessage → SimAssignmentService::SetDefaultRole
// test_doubles: FakeAssignmentRoleProviderPort → SimAssignmentRoleProviderPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；RecordingAssignmentOutputPort → SimAssignmentOutputPort
// assertions: 角色选择/清除返回值，按 simId 的 Provider 写入序列，最终清除偏好，角色及账户通知，参数写入为零
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetDefaultVoiceSlotId
// coverage_boundary: 真实 Provider、产品权限及广播交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2VoiceSms, DefaultVoiceProviderAndNotificationContract)
{
    VerifyTargetCallMessageRole(SimDefaultRole::Voice);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2VoiceSms.DefaultSmsProviderAndNotificationContract
// business: 默认 Voice/SMS 分配和回执 / Default Sms Provider And Notification Contract
// preconditions: 两张已发现卡；选择与清除角色，模拟一次 Provider 拒绝及通知失败
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetDefaultSmsSlotId
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetDefaultSmsSlotId → SimModule::SetDefaultCallMessageRole → SimLegacyFacade::SetDefaultCallMessageRole → SetLegacyDefaultCallMessage → SimAssignmentService::SetDefaultRole
// test_doubles: FakeAssignmentRoleProviderPort → SimAssignmentRoleProviderPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；RecordingAssignmentOutputPort → SimAssignmentOutputPort
// assertions: 角色选择/清除返回值，按 simId 的 Provider 写入序列，最终清除偏好，角色及账户通知，参数写入为零
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetDefaultSmsSlotId
// coverage_boundary: 真实 Provider、产品权限及广播交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2VoiceSms, DefaultSmsProviderAndNotificationContract)
{
    VerifyTargetCallMessageRole(SimDefaultRole::Sms);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2VoiceSms.InFlightVoiceOrdersOnlyIntersectingWriters
// business: 默认 Voice/SMS 分配和回执 / In Flight Voice Orders Only Intersecting Writers
// preconditions: 受控双槽拓扑及角色 Provider 事务结果
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetDefaultVoiceSlotId
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetDefaultVoiceSlotId → SimModule::SetDefaultCallMessageRole → SimLegacyFacade::SetDefaultCallMessageRole → SetLegacyDefaultCallMessage → SimAssignmentService::SetDefaultRole ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain → SimModule::ReconcileRoleProvider
// test_doubles: FakeAssignmentRoleProviderPort → SimAssignmentRoleProviderPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；RecordingAssignmentOutputPort → SimAssignmentOutputPort
// assertions: EXPECT_FALSE(module->ReconcileRoleProvider(pending->operation)) | EXPECT_EQ(provider->simWrites_.size(), independent ? 2u : 1u) | EXPECT_EQ(module->ReadAssignment().defaultVoice, SimSubscriptionId {41})
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetDefaultVoiceSlotId
// coverage_boundary: 真实 Provider、产品权限及广播交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2VoiceSms, InFlightVoiceOrdersOnlyIntersectingWriters)
{
    using namespace OHOS::Telephony;
    for (const bool independent : {true, false}) {
        auto provider = std::make_shared<FakeAssignmentRoleProviderPort>();
        provider->simIndependent_ = independent;
        LivePrimaryTestFixture f(PrimaryZeroCatalog(), provider);
        f.simLive_.simInput_.simRadio_->simPrimaryEndpoint_ = {0};
        ASSERT_NO_FATAL_FAILURE(f.DiscoverBoth());
        auto &module = f.simLive_.simModule_;
        std::promise<void> entered;
        std::promise<void> release;
        auto resume = release.get_future();
        provider->simControl_ = [&](const SimRoleProviderOperation &operation) {
            if (operation.simRole_ == SimDefaultRole::Voice) { entered.set_value(); resume.wait(); }
            return SimRoleProviderOutcome {0, true, SimRoleProviderEffect::Applied};
        };
        auto voice = std::async(std::launch::async, [&] { return module->SetDefaultVoiceSlotId(1, {7}); });
        if (entered.get_future().wait_for(std::chrono::seconds(3)) != std::future_status::ready) {
            release.set_value();
            FAIL() << "Voice Provider call did not start";
        }
        EXPECT_EQ(module->SetDefaultVoiceSlotId(0, {7}), TELEPHONY_ERR_FAIL);
        EXPECT_EQ(module->SetDefaultSmsSlotId(0, {7}), independent ? TELEPHONY_ERR_SUCCESS : TELEPHONY_ERR_FAIL);
        EXPECT_EQ(module->SetPrimarySlotId(0, {7}), TELEPHONY_ERR_SUCCESS);
        EXPECT_EQ(module->SetDefaultCellularDataSlotId(1, {7}), TELEPHONY_ERR_SUCCESS);
        EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::CallbacksStillInFlight);
        EXPECT_EQ(module->SetDefaultSmsSlotId(0, {7}), TELEPHONY_ERR_LOCAL_PTR_NULL);
        const auto pending = module->ReadRoleProviderReceipt(SimDefaultRole::Voice);
        EXPECT_TRUE(pending);
        if (pending) { EXPECT_FALSE(module->ReconcileRoleProvider(pending->simOperation_)); }
        release.set_value();
        EXPECT_EQ(voice.get(), TELEPHONY_ERR_SUCCESS);
        EXPECT_EQ(provider->simWrites_.size(), independent ? 2u : 1u);
        EXPECT_EQ(module->ReadAssignment().simDefaultVoice_, SimSubscriptionId {41});
        EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
    }
}

// SIM_TEST_FLOW_BEGIN
// id: AF2VoiceSms.StaleUnknownVoiceEffectRetainsOnlyItsOriginalWriteSet
// business: 默认 Voice/SMS 分配和回执 / Stale Unknown Voice Effect Retains Only Its Original Write Set
// preconditions: 受控双槽拓扑及角色 Provider 事务结果
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetDefaultVoiceSlotId
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetDefaultVoiceSlotId → SimModule::SetDefaultCallMessageRole → SimLegacyFacade::SetDefaultCallMessageRole → SetLegacyDefaultCallMessage → SimAssignmentService::SetDefaultRole ⇢ 后续输入/回执：SimModule::InvalidateVerifiedCard → SimModule::ReconcileRoleProvider → SimModule::StopAcceptingAndDrain
// test_doubles: FakeAssignmentRoleProviderPort → SimAssignmentRoleProviderPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；RecordingAssignmentOutputPort → SimAssignmentOutputPort
// assertions: EXPECT_EQ(provider->simWrites_.size(), 2u) | EXPECT_EQ(f.simLive_.simInput_.simOutput_->roleChanges.size(), 1u) | EXPECT_EQ(f.simHost_->simAccountsChanged_, 2u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetDefaultVoiceSlotId
// coverage_boundary: 真实 Provider、产品权限及广播交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2VoiceSms, StaleUnknownVoiceEffectRetainsOnlyItsOriginalWriteSet)
{
    using namespace OHOS::Telephony;
    auto provider = std::make_shared<FakeAssignmentRoleProviderPort>();
    LivePrimaryTestFixture f(PrimaryZeroCatalog(), provider);
    ASSERT_NO_FATAL_FAILURE(f.DiscoverBoth());
    auto &module = f.simLive_.simModule_;
    const auto prior = module->FindBinding({1});
    ASSERT_TRUE(prior);
    provider->simControl_ = [&](const SimRoleProviderOperation &operation) {
        if (operation.simRole_ == SimDefaultRole::Voice) {
            EXPECT_TRUE(module->InvalidateVerifiedCard({module->Epoch(), {{1}, "USIM"}, 1}));
            return SimRoleProviderOutcome {0, false, SimRoleProviderEffect::Unknown};
        }
        return SimRoleProviderOutcome {0, true, SimRoleProviderEffect::Applied};
    };
    EXPECT_EQ(module->SetDefaultVoiceSlotId(1, {7}), TELEPHONY_ERR_DATABASE_WRITE_FAIL);
    const auto receipt = module->ReadRoleProviderReceipt(SimDefaultRole::Voice);
    ASSERT_TRUE(receipt);
    EXPECT_EQ(receipt->simOperation_.simSubscription_, prior->simSubscription_);
    EXPECT_EQ(module->SetDefaultVoiceSlotId(0, {7}), TELEPHONY_ERR_FAIL);
    EXPECT_EQ(module->SetDefaultSmsSlotId(0, {7}), TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(module->SetDefaultCellularDataSlotId(0, {7}), TELEPHONY_ERR_SUCCESS);
    provider->simPersisted_[SimDefaultRole::Voice] = prior->simSubscription_.simLegacySimId_;
    EXPECT_FALSE(module->ReconcileRoleProvider(receipt->simOperation_)); // a plausible current value is not original evidence
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::BusinessEffectsUnresolved);
    auto wrong = receipt->simOperation_;
    ++wrong.simOriginal_.simAttempt_;
    provider->simOriginalEvidence_ = {wrong, {0, true, SimRoleProviderEffect::Applied}};
    EXPECT_FALSE(module->ReconcileRoleProvider(receipt->simOperation_));
    provider->simOriginalEvidence_ = {receipt->simOperation_, {0, true, SimRoleProviderEffect::Applied}};
    EXPECT_TRUE(module->ReconcileRoleProvider(receipt->simOperation_));
    EXPECT_FALSE(module->ReconcileRoleProvider(receipt->simOperation_));
    EXPECT_FALSE(module->ReadAssignment().simDefaultVoice_);
    EXPECT_EQ(provider->simWrites_.size(), 2u);
    EXPECT_EQ(f.simLive_.simInput_.simOutput_->simRoleChanges_.size(), 1u);
    EXPECT_EQ(f.simHost_->simAccountsChanged_, 2u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2VoiceSms.KnownPartialAndStaleAppliedNeverCommitCurrentRoles
// business: 默认 Voice/SMS 分配和回执 / Known Partial And Stale Applied Never Commit Current Roles
// preconditions: 受控双槽拓扑及角色 Provider 事务结果
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetDefaultSmsSlotId
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetDefaultSmsSlotId → SimModule::SetDefaultCallMessageRole → SimLegacyFacade::SetDefaultCallMessageRole → SetLegacyDefaultCallMessage → SimAssignmentService::SetDefaultRole ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
// test_doubles: FakeAssignmentRoleProviderPort → SimAssignmentRoleProviderPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；RecordingAssignmentOutputPort → SimAssignmentOutputPort
// assertions: EXPECT_FALSE(module->ReadAssignment().defaultVoice) | EXPECT_TRUE(f.simLive_.simInput_.simOutput_->roleChanges.empty()) | EXPECT_EQ(f.simHost_->simAccountsChanged_, 0u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetDefaultSmsSlotId
// coverage_boundary: 真实 Provider、产品权限及广播交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2VoiceSms, KnownPartialAndStaleAppliedNeverCommitCurrentRoles)
{
    using namespace OHOS::Telephony;
    auto provider = std::make_shared<FakeAssignmentRoleProviderPort>();
    LivePrimaryTestFixture f(PrimaryZeroCatalog(), provider);
    ASSERT_NO_FATAL_FAILURE(f.DiscoverBoth());
    auto &module = f.simLive_.simModule_;
    provider->simControl_ = [](const auto &) { return SimRoleProviderOutcome {0, true, SimRoleProviderEffect::Partial}; };
    EXPECT_EQ(module->SetDefaultSmsSlotId(1, {7}), TELEPHONY_ERR_DATABASE_WRITE_FAIL);
    EXPECT_FALSE(module->ReadRoleProviderReceipt(SimDefaultRole::Sms));
    EXPECT_FALSE(module->ReadAssignment().simSmsPreference_);
    EXPECT_EQ(module->ReadAssignment().simDefaultSms_, SimSubscriptionId {40});
    const auto old = module->FindBinding({1});
    ASSERT_TRUE(old);
    provider->simControl_ = [&](const auto &) {
        EXPECT_TRUE(module->ObserveVerifiedCard({{1}, "USIM"}, 2, kRaw0));
        return SimRoleProviderOutcome {0, true, SimRoleProviderEffect::Applied};
    };
    EXPECT_EQ(module->SetDefaultVoiceSlotId(1, {7}), TELEPHONY_ERR_FAIL);
    EXPECT_FALSE(module->ReadAssignment().simDefaultVoice_);
    EXPECT_TRUE(f.simLive_.simInput_.simOutput_->simRoleChanges_.empty());
    EXPECT_EQ(f.simHost_->simAccountsChanged_, 0u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2VoiceSms.PermissionsAndBindingRejectBeforeProvider
// business: 默认 Voice/SMS 分配和回执 / Permissions And Binding Reject Before Provider
// preconditions: 受控双槽拓扑及角色 Provider 事务结果
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetDefaultVoiceSlotId
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetDefaultVoiceSlotId → SimModule::SetDefaultCallMessageRole → SimLegacyFacade::SetDefaultCallMessageRole ⇢ 后续输入/回执：SimModule::ReconcileDiscovery → SimModule::StopAcceptingAndDrain
// test_doubles: FakeAssignmentRoleProviderPort → SimAssignmentRoleProviderPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；RecordingAssignmentOutputPort → SimAssignmentOutputPort
// assertions: EXPECT_EQ(f.simLive_.simModule_->SetDefaultSmsSlotId(-1, {7}), TELEPHONY_ERR_FAIL) | EXPECT_TRUE(provider->simWrites_.empty()) | EXPECT_TRUE(f.simLive_.simModule_->ReconcileDiscovery(plan.call))
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetDefaultVoiceSlotId
// coverage_boundary: 真实 Provider、产品权限及广播交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2VoiceSms, PermissionsAndBindingRejectBeforeProvider)
{
    using namespace OHOS::Telephony;
    auto provider = std::make_shared<FakeAssignmentRoleProviderPort>();
    LivePrimaryTestFixture f(PrimaryZeroCatalog(), provider);
    f.simHost_->simSystem_ = false;
    EXPECT_EQ(f.simLive_.simModule_->SetDefaultVoiceSlotId(-1, {7}), TELEPHONY_ERR_ILLEGAL_USE_OF_SYSTEM_API);
    f.simHost_->simSystem_ = true;
    f.simHost_->simPermitted_ = false;
    EXPECT_EQ(f.simLive_.simModule_->SetDefaultSmsSlotId(-1, {7}), TELEPHONY_ERR_PERMISSION_ERR);
    f.simHost_->simPermitted_ = true;
    EXPECT_EQ(f.simLive_.simModule_->SetDefaultSmsSlotId(1, {7}), TELEPHONY_ERR_NO_SIM_CARD);
    f.simLive_.simStore_->simStored_ = {-1, {}, false, true, SimEffectKnowledge::Unknown};
    ASSERT_TRUE(f.simLive_.simModule_->ObserveVerifiedCard({{1}, "USIM"}, 1, kRaw1));
    EXPECT_EQ(f.simLive_.simModule_->SetDefaultVoiceSlotId(1, {7}), CORE_SERVICE_SIM_CARD_IS_NOT_ACTIVE);
    EXPECT_EQ(f.simLive_.simModule_->SetDefaultSmsSlotId(-1, {7}), TELEPHONY_ERR_FAIL); // shared discovery columns
    EXPECT_TRUE(provider->simWrites_.empty());
    const auto plan = *f.simLive_.simStore_->simLastPlan_;
    f.simLive_.simStore_->ProveApplied(plan, {41});
    EXPECT_TRUE(f.simLive_.simModule_->ReconcileDiscovery(plan.simCall_));
    EXPECT_EQ(f.simLive_.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2VoiceSms.CurrentRoleVersionRejectsPreMutationReload
// business: 默认 Voice/SMS 分配和回执 / Current Role Version Rejects Pre Mutation Reload
// preconditions: 受控双槽拓扑及角色 Provider 事务结果
// level: component_integration
// entry_type: direct_component
// production_entry: SimAccountRoleProtocol::AcceptReloadSet
// production_source: role_assignment/account_role_protocol.h
// call_chain: SimAccountRoleProtocol::AcceptReloadSet ⇢ 后续输入/回执：SimAccountRoleProtocol::NoteLocalRoleMutation
// test_doubles: 无
// assertions: EXPECT_FALSE(protocol.Projection(false).at({40}).voice) | EXPECT_TRUE(protocol.Projection(true).at({40}).voice)
// breakpoints: role_assignment/account_role_protocol.h#SimAccountRoleProtocol::AcceptReloadSet
// coverage_boundary: 独立生产组件规则；完整 SimModule 与真实宿主调用
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2VoiceSms, CurrentRoleVersionRejectsPreMutationReload)
{
    SimAccountRoleProtocol protocol;
    const SimStoredAccountRoleFragment old {{40}, true, false, false, false};
    const auto acceptReload = [&](uint64_t attempt, uint64_t expectedRevision, bool historical) {
        const SimRoleReloadDelivery delivery {{}, attempt, expectedRevision, historical, {}, {old}};
        protocol.AcceptReloadSet(delivery);
        return delivery.simReceipt_.load() == SimRoleReloadDisposition::Accepted;
    };
    ASSERT_TRUE(acceptReload(1, 0, false));
    ASSERT_TRUE(acceptReload(1, 0, true));
    const auto previousCurrent = protocol.Revision(false);
    const auto previousHistorical = protocol.Revision(true);
    protocol.NoteLocalRoleMutation(SimDefaultRole::Voice, std::nullopt);
    EXPECT_EQ(protocol.Revision(false), previousCurrent + 1);
    EXPECT_FALSE(acceptReload(2, previousCurrent, false));
    EXPECT_FALSE(protocol.Projection(false).at({40}).simVoice_);
    EXPECT_EQ(protocol.Revision(true), previousHistorical);
    EXPECT_TRUE(protocol.Projection(true).at({40}).simVoice_);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2AccountMetadata.LiveDualSimMetadataAndFourRoles
// business: 账户显示名称及标签 / Live Dual Sim Metadata And Four Roles
// preconditions: 受控账户和资料 Provider 反馈
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetShowName
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetShowName → SimLegacyFacade::SetShowName → SimTopologyService::SetDisplayName → SimTopologyService::UpdateMetadata ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
// test_doubles: FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort；FakeDiscoveryAccountStore → SimAccountStore；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort
// assertions: EXPECT_EQ(historical->legacyLabel, account.legacyLabel) | EXPECT_EQ(f.simHost_->simAccountsChanged_, 8u) | EXPECT_EQ(f.simLive_.simInput_.simRadio_->simCommands_, 0u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetShowName
// coverage_boundary: 真实产品数据库、权限和通知交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2AccountMetadata, LiveDualSimMetadataAndFourRoles)
{
    using namespace OHOS::Telephony;
    auto provider = std::make_shared<FakeAccountMetadataProviderPort>();
    auto roleProvider = std::make_shared<FakeAssignmentRoleProviderPort>();
    LivePrimaryTestFixture f(PrimaryZeroCatalog(), roleProvider, provider);
    f.simLive_.simInput_.simRadio_->simPrimaryEndpoint_ = {0};
    auto &module = f.simLive_.simModule_;
    ASSERT_FALSE(module->FindBinding({0}));
    ASSERT_NO_FATAL_FAILURE(f.DiscoverBoth());
    const auto first = module->FindBinding({0});
    const auto second = module->FindBinding({1});
    ASSERT_TRUE(first && second);
    ASSERT_EQ(first->simSubscription_.simLegacySimId_, 40);
    ASSERT_EQ(second->simSubscription_.simLegacySimId_, 41);
    const auto before = module->ReadAssignment();
    ASSERT_EQ(module->SetShowName(0, u"个人", {7}), TELEPHONY_ERR_SUCCESS);
    ASSERT_EQ(module->SetShowName(1, u"Work", {7}), TELEPHONY_ERR_SUCCESS);
    ASSERT_EQ(module->SetSimLabelIndexByIccId(kRaw0, 3), TELEPHONY_ERR_SUCCESS);
    ASSERT_EQ(module->SetSimLabelIndexByIccId(kRaw1, 4), TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(module->ReadAssignment().simLastPrimary_, before.simLastPrimary_);
    EXPECT_EQ(module->ReadAssignment().simDefaultData_, before.simDefaultData_);
    EXPECT_EQ(module->ReadAssignment().simDefaultVoice_, before.simDefaultVoice_);
    EXPECT_EQ(module->ReadAssignment().simDefaultSms_, before.simDefaultSms_);
    const auto left = module->ReadAccount(first->simSubscription_);
    const auto right = module->ReadAccount(second->simSubscription_);
    ASSERT_TRUE(left && right);
    std::u16string name;
    EXPECT_EQ(module->GetShowName(0, name, {7}), TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(name, u"个人");
    EXPECT_EQ(module->GetShowName(1, name, {7}), TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(name, u"Work");
    EXPECT_EQ(left->simLegacyLabel_, 3);
    EXPECT_EQ(right->simLegacyLabel_, 4);
    const auto writes = provider->Writes();
    ASSERT_EQ(writes.size(), 4u);
    EXPECT_EQ(writes[0].simSelector_, "sim_id");
    EXPECT_EQ(writes[0].simPredicate_, "40");
    EXPECT_EQ(writes[0].simField_, "show_name");
    EXPECT_EQ(std::get<std::u16string>(writes[0].simValue_), u"个人");
    EXPECT_EQ(writes[3].simSelector_, "icc_id");
    EXPECT_EQ(writes[3].simPredicate_, kRaw1);
    EXPECT_EQ(writes[3].simField_, "sim_label_index");
    EXPECT_EQ(std::get<int32_t>(writes[3].simValue_), 4);
    ASSERT_EQ(module->SetPrimarySlotId(0, {7}), TELEPHONY_ERR_SUCCESS);
    ASSERT_EQ(module->SetDefaultCellularDataSlotId(1, {7}), TELEPHONY_ERR_SUCCESS);
    ASSERT_EQ(module->SetDefaultVoiceSlotId(1, {7}), TELEPHONY_ERR_SUCCESS);
    ASSERT_EQ(module->SetDefaultSmsSlotId(0, {7}), TELEPHONY_ERR_SUCCESS);
    const auto roles = module->ReadAssignment();
    EXPECT_EQ(roles.simLastPrimary_, SimSlotId {0});
    EXPECT_EQ(roles.simDefaultData_, second->simSubscription_);
    EXPECT_EQ(roles.simDefaultVoice_, second->simSubscription_);
    EXPECT_EQ(roles.simDefaultSms_, first->simSubscription_);
    for (const auto &account : {*left, *right}) {
        const auto after = module->ReadAccount(account.simSubscription_);
        const auto historical = module->ReadAccount(account.simSubscription_, SimAccountReadView::Historical);
        ASSERT_TRUE(after && historical);
        EXPECT_EQ(after->simDisplayName_, account.simDisplayName_);
        EXPECT_EQ(after->simLegacyLabel_, account.simLegacyLabel_);
        EXPECT_EQ(after->simFields_.simName_, account.simFields_.simName_);
        EXPECT_EQ(after->simFields_.simLabel_, account.simFields_.simLabel_);
        EXPECT_EQ(historical->simDisplayName_, account.simDisplayName_);
        EXPECT_EQ(historical->simLegacyLabel_, account.simLegacyLabel_);
    }
    EXPECT_EQ(f.simHost_->simAccountsChanged_, 8u);
    EXPECT_EQ(f.simLive_.simInput_.simRadio_->simCommands_, 0u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
    const std::weak_ptr<SimModule> weak = module;
    module.reset();
    EXPECT_TRUE(weak.expired());
}

// SIM_TEST_FLOW_BEGIN
// id: AF2AccountMetadata.LegacyFieldContract
// business: 账户显示名称及标签 / Legacy Field Contract
// preconditions: 受控账户和资料 Provider 反馈
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetShowName
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetShowName → SimLegacyFacade::SetShowName → SimTopologyService::SetDisplayName → SimTopologyService::UpdateMetadata ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
// test_doubles: FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort；FakeDiscoveryAccountStore → SimAccountStore；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort
// assertions: EXPECT_EQ(*account->legacyLabel, 3) | EXPECT_EQ(f.simHost_->simAccountsChanged_, 5u) | EXPECT_EQ(provider->Writes().size(), 7u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetShowName
// coverage_boundary: 真实产品数据库、权限和通知交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2AccountMetadata, LegacyFieldContract)
{
    using namespace OHOS::Telephony;
    auto provider = std::make_shared<FakeAccountMetadataProviderPort>();
    LivePrimaryTestFixture f(PrimaryZeroCatalog(), {}, provider);
    ASSERT_NO_FATAL_FAILURE(f.DiscoverBoth());
    auto &module = f.simLive_.simModule_;
    std::optional<uint64_t> namedRevision;
    std::optional<uint64_t> labeledRevision;
    std::u16string observedName;
    SimGuard::ExerciseAccountMetadata(
        [&](const std::u16string &name) {
            const auto result = module->SetShowName(0, name, {7});
            if (name == u"Host account") {
                const auto account = module->ReadAccount({40});
                EXPECT_TRUE(account);
                if (account) {
                    if (namedRevision) { EXPECT_EQ(account->simFields_.simName_, namedRevision); }
                    else { namedRevision = account->simFields_.simName_; }
                }
            }
            return result;
        },
        [&](std::u16string &name) {
            const auto result = module->GetShowName(0, name, {7});
            observedName = name;
            return result;
        },
        [&](int32_t label) {
            const auto result = module->SetSimLabelIndexByIccId(kRaw0, label);
            if (label == 3) {
                const auto account = module->ReadAccount({40});
                EXPECT_TRUE(account);
                if (account) {
                    if (labeledRevision) { EXPECT_EQ(account->simFields_.simLabel_, labeledRevision); }
                    else { labeledRevision = account->simFields_.simLabel_; }
                }
            }
            return result;
        },
        [&] { provider->simRespond_ = [](const auto &) {
            return SimAccountMetadataOutcome {-1, true, SimEffectKnowledge::Rejected};
        }; });
    const auto account = module->ReadAccount({40});
    ASSERT_TRUE(account && account->simLegacyLabel_);
    EXPECT_TRUE(observedName.empty());
    EXPECT_EQ(*account->simLegacyLabel_, 3);
    EXPECT_EQ(f.simHost_->simAccountsChanged_, 5u);
    EXPECT_EQ(provider->Writes().size(), 7u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
    const std::string observation = "{\"accountNotifications\":\"" + std::to_string(f.simHost_->simAccountsChanged_) +
        "\",\"emptyName\":\"" + (observedName.empty() ? "true" : "false") + "\",\"identity\":\"" +
        (account->simSubscription_.simLegacySimId_ == 40 ? "true" : "false") + "\",\"label\":\"" +
        std::to_string(*account->simLegacyLabel_) + "\",\"providerCalls\":\"" +
        std::to_string(provider->Writes().size()) + "\"}";
    RecordProperty("account_metadata_observation", observation);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2AccountMetadata.PermissionAndHistoricalIdentityWithoutBinding
// business: 账户显示名称及标签 / Permission And Historical Identity Without Binding
// preconditions: 受控账户和资料 Provider 反馈
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetShowName
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetShowName → SimLegacyFacade::SetShowName → SimTopologyService::SetDisplayName → SimTopologyService::UpdateMetadata ⇢ 后续输入/回执：SimModule::InvalidateVerifiedCard → SimModule::StopAcceptingAndDrain
// test_doubles: FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort；FakeDiscoveryAccountStore → SimAccountStore；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort
// assertions: ASSERT_EQ(provider->Writes().size(), 1u) | EXPECT_EQ(provider->Writes()[0].simOperation_.subscription.legacySimId, 41) | EXPECT_EQ(f.simHost_->simAccountsChanged_, 1u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetShowName
// coverage_boundary: 真实产品数据库、权限和通知交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2AccountMetadata, PermissionAndHistoricalIdentityWithoutBinding)
{
    using namespace OHOS::Telephony;
    auto provider = std::make_shared<FakeAccountMetadataProviderPort>();
    LivePrimaryTestFixture f(PrimaryZeroCatalog(), {}, provider);
    auto &module = f.simLive_.simModule_;
    auto session = module->ObserveVerifiedCard({{1}, "USIM"}, 1, kRaw1);
    ASSERT_TRUE(session);
    std::u16string name = u"unmodified";
    f.simHost_->simSystem_ = false;
    f.simHost_->simPermitted_ = false;
    f.simHost_->simReadable_ = false;
    EXPECT_EQ(module->SetShowName(-1, u"name", {7}), TELEPHONY_ERR_ILLEGAL_USE_OF_SYSTEM_API);
    EXPECT_EQ(module->GetShowName(-1, name, {7}), TELEPHONY_ERR_ILLEGAL_USE_OF_SYSTEM_API);
    f.simHost_->simSystem_ = true;
    EXPECT_EQ(module->GetShowName(1, name, {7}), TELEPHONY_ERR_PERMISSION_ERR);
    EXPECT_EQ(module->SetShowName(1, u"name", {7}), TELEPHONY_ERR_PERMISSION_ERR);
    f.simHost_->simReadable_ = true;
    f.simHost_->simPermitted_ = true;
    f.simHost_->simSlotSupported_ = false;
    EXPECT_EQ(module->GetShowName(1, name, {7}), TELEPHONY_ERR_SLOTID_INVALID);
    f.simHost_->simSlotSupported_ = true;
    EXPECT_EQ(module->SetShowName(3, u"name", {7}), TELEPHONY_ERR_LOCAL_PTR_NULL);
    ASSERT_TRUE(module->InvalidateVerifiedCard(*session));
    EXPECT_FALSE(module->FindBinding({1}));
    EXPECT_EQ(module->SetShowName(1, u"name", {7}), TELEPHONY_ERR_NO_SIM_CARD);
    EXPECT_EQ(module->GetShowName(1, name, {7}), TELEPHONY_ERR_NO_SIM_CARD);
    EXPECT_EQ(name, u"unmodified");
    EXPECT_EQ(module->SetSimLabelIndexByIccId("", 3), TELEPHONY_ERR_ARGUMENT_INVALID);
    EXPECT_EQ(module->SetSimLabelIndexByIccId("unseen", 3), TELEPHONY_ERR_ARGUMENT_INVALID);
    EXPECT_EQ(module->SetSimLabelIndexByIccId(kRaw1, 8), TELEPHONY_ERR_SUCCESS);
    const auto old = module->ReadAccount({41}, SimAccountReadView::Historical);
    ASSERT_TRUE(old);
    EXPECT_EQ(old->simLegacyLabel_, 8);
    EXPECT_TRUE(old->simDisplayName_.empty());
    ASSERT_EQ(provider->Writes().size(), 1u);
    EXPECT_EQ(provider->Writes()[0].simOperation_.simSubscription_.simLegacySimId_, 41);
    EXPECT_EQ(f.simHost_->simAccountsChanged_, 1u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2AccountMetadata.FieldAndRowIsolationWhileOriginalWriteIsInFlight
// business: 账户显示名称及标签 / Field And Row Isolation While Original Write Is In Flight
// preconditions: 受控账户和资料 Provider 反馈
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetShowName
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetShowName → SimLegacyFacade::SetShowName → SimTopologyService::SetDisplayName → SimTopologyService::UpdateMetadata ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
// test_doubles: FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort；FakeDiscoveryAccountStore → SimAccountStore；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort
// assertions: EXPECT_EQ(module->ReadAccount({41})->displayName, u"independent account") | EXPECT_EQ(module->ReadAccount({40})->legacyLabel, 8) | EXPECT_EQ(provider->Writes().size(), independent ? 3u : 2u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetShowName
// coverage_boundary: 真实产品数据库、权限和通知交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2AccountMetadata, FieldAndRowIsolationWhileOriginalWriteIsInFlight)
{
    using namespace OHOS::Telephony;
    for (const bool independent : {true, false}) {
        auto provider = std::make_shared<FakeAccountMetadataProviderPort>();
        provider->simIndependent_ = independent;
        LivePrimaryTestFixture f(PrimaryZeroCatalog(), std::make_shared<FakeAssignmentRoleProviderPort>(), provider);
        ASSERT_NO_FATAL_FAILURE(f.DiscoverBoth());
        auto &module = f.simLive_.simModule_;
        std::promise<void> entered;
        std::promise<void> release;
        auto enteredWait = entered.get_future();
        auto releaseWait = release.get_future();
        provider->simRespond_ = [&](const auto &write) {
            if (write.simValue_ == SimAccountMetadataValue {u"first"}) {
                entered.set_value();
                releaseWait.wait();
            }
            return SimAccountMetadataOutcome {0, true, SimEffectKnowledge::ConfirmedApplied};
        };
        auto running = std::async(std::launch::async, [&] { return module->SetShowName(0, u"first", {7}); });
        enteredWait.wait();
        EXPECT_EQ(module->SetShowName(0, u"conflict", {7}), TELEPHONY_ERR_FAIL);
        EXPECT_EQ(module->SetShowName(1, u"independent account", {7}), TELEPHONY_ERR_SUCCESS);
        EXPECT_EQ(module->SetSimLabelIndexByIccId(kRaw0, 8), independent ? TELEPHONY_ERR_SUCCESS : TELEPHONY_ERR_FAIL);
        EXPECT_EQ(module->SetDefaultCellularDataSlotId(1, {7}), TELEPHONY_ERR_SUCCESS);
        EXPECT_EQ(module->SetDefaultVoiceSlotId(1, {7}), TELEPHONY_ERR_SUCCESS);
        EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::CallbacksStillInFlight);
        EXPECT_EQ(module->SetShowName(1, u"closed", {7}), TELEPHONY_ERR_LOCAL_PTR_NULL);
        release.set_value();
        EXPECT_EQ(running.get(), TELEPHONY_ERR_SUCCESS);
        EXPECT_EQ(module->ReadAccount({40})->simDisplayName_, u"first");
        EXPECT_EQ(module->ReadAccount({41})->simDisplayName_, u"independent account");
        if (independent) { EXPECT_EQ(module->ReadAccount({40})->simLegacyLabel_, 8); }
        EXPECT_EQ(provider->Writes().size(), independent ? 3u : 2u);
        EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
    }
}

// SIM_TEST_FLOW_BEGIN
// id: AF2AccountMetadata.UnknownRequiresExactOriginalEvidenceAfterStop
// business: 账户显示名称及标签 / Unknown Requires Exact Original Evidence After Stop
// preconditions: 受控账户和资料 Provider 反馈
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetSimLabelIndexByIccId
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetSimLabelIndexByIccId → SimLegacyFacade::SetSimLabelIndexByIccId → SimTopologyService::SetSimLabel → SimTopologyService::UpdateMetadata ⇢ 后续输入/回执：SimModule::ReconcileAccountMetadata → SimModule::StopAcceptingAndDrain
// test_doubles: FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort；FakeDiscoveryAccountStore → SimAccountStore；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort
// assertions: EXPECT_EQ(module->ReadAccount({41})->displayName, u"independent") | EXPECT_EQ(f.simHost_->simAccountsChanged_, 1u) | EXPECT_EQ(provider->Writes().size(), 2u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetSimLabelIndexByIccId
// coverage_boundary: 真实产品数据库、权限和通知交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2AccountMetadata, UnknownRequiresExactOriginalEvidenceAfterStop)
{
    using namespace OHOS::Telephony;
    auto provider = std::make_shared<FakeAccountMetadataProviderPort>();
    LivePrimaryTestFixture f(PrimaryZeroCatalog(), {}, provider);
    ASSERT_NO_FATAL_FAILURE(f.DiscoverBoth());
    auto &module = f.simLive_.simModule_;
    provider->simRespond_ = [](const auto &write) {
        return write.simField_ == "sim_label_index" ? SimAccountMetadataOutcome {0, false, SimEffectKnowledge::Unknown} :
            SimAccountMetadataOutcome {0, true, SimEffectKnowledge::ConfirmedApplied};
    };
    EXPECT_EQ(module->SetSimLabelIndexByIccId(kRaw1, 8), TELEPHONY_ERR_DATABASE_WRITE_FAIL);
    ASSERT_EQ(provider->Writes().size(), 1u);
    const auto original = provider->Writes()[0].simOperation_;
    EXPECT_EQ(module->SetSimLabelIndexByIccId(kRaw1, 8), TELEPHONY_ERR_FAIL);
    EXPECT_EQ(module->SetShowName(1, u"independent", {7}), TELEPHONY_ERR_SUCCESS);
    EXPECT_FALSE(module->ReconcileAccountMetadata(original)); // Reading the same value supplies no original evidence.
    auto wrong = original;
    ++wrong.simOriginal_.simAttempt_;
    provider->simEvidence_ = SimAccountMetadataEvidence {wrong, {0, true, SimEffectKnowledge::ConfirmedApplied}};
    EXPECT_FALSE(module->ReconcileAccountMetadata(original));
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::BusinessEffectsUnresolved);
    EXPECT_EQ(module->SetSimLabelIndexByIccId(kRaw1, 9), TELEPHONY_ERR_LOCAL_PTR_NULL);
    provider->simEvidence_ = SimAccountMetadataEvidence {original, {0, true, SimEffectKnowledge::ConfirmedApplied}};
    EXPECT_TRUE(module->ReconcileAccountMetadata(original));
    EXPECT_FALSE(module->ReconcileAccountMetadata(original));
    EXPECT_NE(module->ReadAccount({41})->simLegacyLabel_, 8);
    EXPECT_EQ(module->ReadAccount({41})->simDisplayName_, u"independent");
    EXPECT_EQ(f.simHost_->simAccountsChanged_, 1u);
    EXPECT_EQ(provider->Writes().size(), 2u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2AccountMetadata.ReplacementDoesNotReceiveTheOriginalSlotWrite
// business: 账户显示名称及标签 / Replacement Does Not Receive The Original Slot Write
// preconditions: 受控账户和资料 Provider 反馈
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetShowName
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetShowName → SimLegacyFacade::SetShowName → SimTopologyService::SetDisplayName → SimTopologyService::UpdateMetadata ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
// test_doubles: FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort；FakeDiscoveryAccountStore → SimAccountStore；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort
// assertions: EXPECT_TRUE(module->ReadAccount({41}, SimAccountReadView::Historical)->displayName.empty()) | EXPECT_EQ(f.simHost_->simAccountsChanged_, 0u) | EXPECT_EQ(provider->Writes().size(), 1u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetShowName
// coverage_boundary: 真实产品数据库、权限和通知交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2AccountMetadata, ReplacementDoesNotReceiveTheOriginalSlotWrite)
{
    using namespace OHOS::Telephony;
    auto provider = std::make_shared<FakeAccountMetadataProviderPort>();
    LivePrimaryTestFixture f(PrimaryZeroCatalog(), {}, provider);
    ASSERT_NO_FATAL_FAILURE(f.DiscoverBoth());
    auto &module = f.simLive_.simModule_;
    provider->simRespond_ = [&](const auto &write) {
        EXPECT_EQ(write.simOperation_.simSubscription_.simLegacySimId_, 41);
        EXPECT_EQ(write.simPredicate_, "41");
        f.simLive_.simStore_->simProduceStore_ = [](const SimAccountDiscoveryWritePlan &) { return Stored({56}); };
        EXPECT_TRUE(module->ObserveVerifiedCard({{1}, "USIM"}, 2, "89000000000000000056"));
        return SimAccountMetadataOutcome {0, true, SimEffectKnowledge::ConfirmedApplied};
    };
    EXPECT_EQ(module->SetShowName(1, u"issued for old identity", {7}), TELEPHONY_ERR_FAIL);
    ASSERT_TRUE(module->FindBinding({1}));
    EXPECT_EQ(module->FindBinding({1})->simSubscription_.simLegacySimId_, 56);
    std::u16string name;
    EXPECT_EQ(module->GetShowName(1, name, {7}), TELEPHONY_ERR_SUCCESS);
    EXPECT_TRUE(name.empty());
    EXPECT_TRUE(module->ReadAccount({41}, SimAccountReadView::Historical)->simDisplayName_.empty());
    EXPECT_EQ(f.simHost_->simAccountsChanged_, 0u);
    EXPECT_EQ(provider->Writes().size(), 1u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2ImsPreference.LiveDualSimSavesAndQueriesProviderPreference
// business: IMS 偏好读写 / Live Dual Sim Saves And Queries Provider Preference
// preconditions: 受控账户绑定及 Provider 反馈
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SaveImsSwitch
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SaveImsSwitch → SimLegacyFacade::SaveImsSwitch → SimTopologyService::SaveImsPreference → SimTopologyService::UpdateMetadata ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
// test_doubles: FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort；FakeDiscoveryAccountStore → SimAccountStore
// assertions: EXPECT_TRUE(f.simHost_->simCalls_.empty()) | EXPECT_EQ(f.simHost_->simAccountsChanged_, 0u) | EXPECT_EQ(f.simLive_.simInput_.simRadio_->simCommands_, 0u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SaveImsSwitch
// coverage_boundary: IMS 服务和真实产品 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2ImsPreference, LiveDualSimSavesAndQueriesProviderPreference)
{
    auto provider = std::make_shared<FakeAccountMetadataProviderPort>();
    LivePrimaryTestFixture f(PrimaryZeroCatalog(), {}, provider);
    ASSERT_NO_FATAL_FAILURE(f.DiscoverBoth());
    auto &module = f.simLive_.simModule_;
    const auto a = module->FindBinding({0});
    const auto b = module->FindBinding({1});
    ASSERT_TRUE(a && b);
    ASSERT_EQ(a->simSubscription_.simLegacySimId_, 40);
    ASSERT_EQ(b->simSubscription_.simLegacySimId_, 41);
    const auto before = module->ReadAccount(a->simSubscription_);
    ASSERT_TRUE(before);
    f.simHost_->simSystem_ = false;
    f.simHost_->simPermitted_ = false;
    f.simHost_->simReadable_ = false;

    ASSERT_EQ(module->SaveImsSwitch(0, 21), 0);
    ASSERT_EQ(module->SaveImsSwitch(1, -7), 0);
    ASSERT_EQ(module->SaveImsSwitch(0, 21), 0);
    int32_t output = 99;
    ASSERT_EQ(module->QueryImsSwitch(0, output), 0);
    EXPECT_EQ(output, 21);
    ASSERT_EQ(module->QueryImsSwitch(1, output), 0);
    EXPECT_EQ(output, -7);
    EXPECT_EQ(provider->Reads(), (std::vector<std::string> {kRaw0, kRaw1}));
    const auto writes = provider->Writes();
    ASSERT_EQ(writes.size(), 3u);
    EXPECT_EQ(writes[0].simOperation_.simSubscription_, a->simSubscription_);
    EXPECT_EQ(writes[1].simOperation_.simSubscription_, b->simSubscription_);
    EXPECT_EQ(writes[0].simOperation_.simField_, SimAccountMetadataField::ImsPreference);
    EXPECT_EQ(writes[0].simField_, "ims_switch");
    EXPECT_EQ(writes[0].simSelector_, "icc_id");
    EXPECT_EQ(writes[0].simPredicate_, kRaw0);
    EXPECT_EQ(writes[1].simPredicate_, kRaw1);
    EXPECT_EQ(std::get<int32_t>(writes[1].simValue_), -7);
    const auto after = module->ReadAccount(a->simSubscription_);
    const auto historical = module->ReadAccount(a->simSubscription_, SimAccountReadView::Historical);
    ASSERT_TRUE(after && historical);
    EXPECT_EQ(after->simFields_.simImsPreference_, before->simFields_.simImsPreference_ + 2);
    EXPECT_EQ(historical->simFields_.simImsPreference_, after->simFields_.simImsPreference_);
    EXPECT_EQ(after->simFields_.simName_, before->simFields_.simName_);
    EXPECT_EQ(after->simFields_.simLabel_, before->simFields_.simLabel_);
    EXPECT_EQ(after->simDisplayName_, before->simDisplayName_);
    EXPECT_EQ(after->simLegacyLabel_, before->simLegacyLabel_);
    EXPECT_TRUE(f.simHost_->simCalls_.empty());
    EXPECT_EQ(f.simHost_->simAccountsChanged_, 0u);
    EXPECT_EQ(f.simLive_.simInput_.simRadio_->simCommands_, 0u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
    const std::weak_ptr<SimModule> weak = module;
    module.reset();
    EXPECT_TRUE(weak.expired());
}

// SIM_TEST_FLOW_BEGIN
// id: AF2ImsPreference.LegacyProviderContract
// business: IMS 偏好读写 / Legacy Provider Contract
// preconditions: 受控账户绑定及 Provider 反馈
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SaveImsSwitch
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SaveImsSwitch → SimLegacyFacade::SaveImsSwitch → SimTopologyService::SaveImsPreference → SimTopologyService::UpdateMetadata ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
// test_doubles: FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort；FakeDiscoveryAccountStore → SimAccountStore
// assertions: EXPECT_EQ(std::get<int32_t>(writes[3].simValue_), 123) | EXPECT_EQ(module->ReadAccount({41})->fields.imsPreference, 3u) | EXPECT_EQ(f.simHost_->simAccountsChanged_, 0u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SaveImsSwitch
// coverage_boundary: IMS 服务和真实产品 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2ImsPreference, LegacyProviderContract)
{
    using namespace OHOS::Telephony;
    auto provider = std::make_shared<FakeAccountMetadataProviderPort>();
    LivePrimaryTestFixture f(PrimaryZeroCatalog(), {}, provider);
    ASSERT_NO_FATAL_FAILURE(f.DiscoverBoth());
    auto &module = f.simLive_.simModule_;
    int32_t rawWrite = 0;
    provider->simRespond_ = [&](const auto &write) {
        EXPECT_EQ(write.simPredicate_, kRaw1);
        EXPECT_EQ(write.simField_, "ims_switch");
        return SimAccountMetadataOutcome {rawWrite, true,
            rawWrite >= 0 ? SimEffectKnowledge::ConfirmedApplied : SimEffectKnowledge::Rejected};
    };
    const auto [first, repeat, positive, failure, external, empty, failedRead, value] =
        SimGuard::ExerciseBoundImsPreference(
            [&](int slot, int setting) { return module->SaveImsSwitch(slot, setting); },
            [&](int slot, int &setting) { return module->QueryImsSwitch(slot, setting); },
            [&](int result) { rawWrite = result; },
            [&](int setting) { provider->SetImsValue(kRaw1, setting); },
            [&](SimGuard::ImsReadMode mode) {
                provider->simReadIms_ = [mode](const auto &) {
                    return mode == SimGuard::ImsReadMode::NoRow ?
                        SimImsPreferenceRead {SimImsPreferenceReadStatus::NoRow, 77} :
                        SimImsPreferenceRead {SimImsPreferenceReadStatus::Failed, 88};
                };
            });
    const auto writes = provider->Writes();
    const auto reads = provider->Reads();
    ASSERT_EQ(writes.size(), 4u);
    EXPECT_EQ(std::get<int32_t>(writes[0].simValue_), 17);
    EXPECT_EQ(std::get<int32_t>(writes[1].simValue_), 17);
    EXPECT_EQ(std::get<int32_t>(writes[2].simValue_), -9);
    EXPECT_EQ(std::get<int32_t>(writes[3].simValue_), 123);
    EXPECT_EQ(reads, std::vector<std::string>(6, kRaw1));
    EXPECT_EQ(module->ReadAccount({41})->simFields_.simImsPreference_, 3u);
    EXPECT_EQ(f.simHost_->simAccountsChanged_, 0u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
    RecordProperty("ims_preference_observation", SimGuard::Primary::Json({
        {"first", std::to_string(first)}, {"repeat", std::to_string(repeat)},
        {"positive", std::to_string(positive)}, {"failure", std::to_string(failure)},
        {"externalValue", std::to_string(external)}, {"noRow", std::to_string(empty)},
        {"failedRead", std::to_string(failedRead)}, {"unknown", std::to_string(value)},
        {"writes", std::to_string(writes.size())}, {"reads", std::to_string(reads.size())},
        {"notifications", std::to_string(f.simHost_->simAccountsChanged_)}
    }));
}

// SIM_TEST_FLOW_BEGIN
// id: AF2ImsPreference.MissingBindingDoesNotAddressEmptyIccid
// business: IMS 偏好读写 / Missing Binding Does Not Address Empty Iccid
// preconditions: 受控账户绑定及 Provider 反馈
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SaveImsSwitch
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SaveImsSwitch → SimLegacyFacade::SaveImsSwitch → SimTopologyService::SaveImsPreference → SimTopologyService::UpdateMetadata ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
// test_doubles: FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort；FakeDiscoveryAccountStore → SimAccountStore
// assertions: ASSERT_FALSE(module->FindBinding({0})) | EXPECT_TRUE(provider->Writes().empty())
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SaveImsSwitch
// coverage_boundary: IMS 服务和真实产品 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2ImsPreference, MissingBindingDoesNotAddressEmptyIccid)
{
    auto provider = std::make_shared<FakeAccountMetadataProviderPort>();
    LivePrimaryTestFixture f(PrimaryZeroCatalog(), {}, provider);
    auto &module = f.simLive_.simModule_;
    ASSERT_TRUE(module->ObserveVerifiedCard({{1}, "USIM"}, 1, kRaw1));
    ASSERT_FALSE(module->FindBinding({0}));
    int32_t output = 99;
    const auto save = module->SaveImsSwitch(0, 7);
    const auto read = module->QueryImsSwitch(0, output);
    EXPECT_EQ(save, -1);
    EXPECT_EQ(read, -1);
    EXPECT_EQ(output, -1);
    EXPECT_TRUE(provider->Writes().empty());
    EXPECT_TRUE(provider->Reads().empty());
    RecordProperty("ims_preference_empty_binding", SimGuard::Primary::Json({
        {"save", std::to_string(save)}, {"read", std::to_string(read)}, {"output", std::to_string(output)},
        {"writes", std::to_string(provider->Writes().size())}, {"reads", std::to_string(provider->Reads().size())}
    }));
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2ImsPreference.FieldIsolationAndStopDuringOriginalWrite
// business: IMS 偏好读写 / Field Isolation And Stop During Original Write
// preconditions: 受控账户绑定及 Provider 反馈
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SaveImsSwitch
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SaveImsSwitch → SimLegacyFacade::SaveImsSwitch → SimTopologyService::SaveImsPreference → SimTopologyService::UpdateMetadata ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
// test_doubles: FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort；FakeDiscoveryAccountStore → SimAccountStore
// assertions: EXPECT_EQ(provider->Writes().size(), independent ? 4u : 2u) | EXPECT_EQ(f.simHost_->simAccountsChanged_, independent ? 2u : 0u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SaveImsSwitch
// coverage_boundary: IMS 服务和真实产品 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2ImsPreference, FieldIsolationAndStopDuringOriginalWrite)
{
    using namespace OHOS::Telephony;
    for (const bool independent : {true, false}) {
        auto provider = std::make_shared<FakeAccountMetadataProviderPort>();
        provider->simIndependent_ = independent;
        LivePrimaryTestFixture f(PrimaryZeroCatalog(), {}, provider);
        ASSERT_NO_FATAL_FAILURE(f.DiscoverBoth());
        auto &module = f.simLive_.simModule_;
        std::promise<void> entered;
        std::promise<void> release;
        auto enteredWait = entered.get_future();
        auto releaseWait = release.get_future();
        provider->simRespond_ = [&](const auto &write) {
            if (write.simField_ == "ims_switch" && write.simPredicate_ == kRaw0) {
                entered.set_value();
                releaseWait.wait();
            }
            return SimAccountMetadataOutcome {0, true, SimEffectKnowledge::ConfirmedApplied};
        };
        auto running = std::async(std::launch::async, [&] { return module->SaveImsSwitch(0, 23); });
        enteredWait.wait();
        EXPECT_EQ(module->SaveImsSwitch(0, 24), -1);
        EXPECT_EQ(module->SaveImsSwitch(1, 25), 0);
        EXPECT_EQ(module->SetShowName(0, u"same row", {7}), independent ? TELEPHONY_ERR_SUCCESS : TELEPHONY_ERR_FAIL);
        EXPECT_EQ(module->SetSimLabelIndexByIccId(kRaw0, 8), independent ? TELEPHONY_ERR_SUCCESS : TELEPHONY_ERR_FAIL);
        int32_t output = 99;
        EXPECT_EQ(module->QueryImsSwitch(0, output), 0);
        EXPECT_EQ(output, -1);
        EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::CallbacksStillInFlight);
        EXPECT_EQ(module->SaveImsSwitch(0, 26), TELEPHONY_ERR_LOCAL_PTR_NULL);
        release.set_value();
        EXPECT_EQ(running.get(), 0);
        EXPECT_EQ(provider->StoredImsValue(kRaw0).simValue_, 23);
        EXPECT_EQ(provider->StoredImsValue(kRaw1).simValue_, 25);
        EXPECT_EQ(provider->Writes().size(), independent ? 4u : 2u);
        EXPECT_EQ(f.simHost_->simAccountsChanged_, independent ? 2u : 0u);
        EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
    }
}

// SIM_TEST_FLOW_BEGIN
// id: AF2ImsPreference.ReplacementDuringQueryKeepsOriginalIccidAndOpenCall
// business: IMS 偏好读写 / Replacement During Query Keeps Original Iccid And Open Call
// preconditions: 受控账户绑定及 Provider 反馈
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SaveImsSwitch
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SaveImsSwitch → SimLegacyFacade::SaveImsSwitch → SimTopologyService::SaveImsPreference → SimTopologyService::UpdateMetadata ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
// test_doubles: FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort；FakeDiscoveryAccountStore → SimAccountStore
// assertions: EXPECT_EQ(running.get(), std::make_pair(0, 23)) | EXPECT_EQ(provider->Reads(), (std::vector<std::string> {kRaw1, replacementIccid})) | EXPECT_EQ(f.simHost_->simAccountsChanged_, 0u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SaveImsSwitch
// coverage_boundary: IMS 服务和真实产品 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2ImsPreference, ReplacementDuringQueryKeepsOriginalIccidAndOpenCall)
{
    using namespace OHOS::Telephony;
    auto provider = std::make_shared<FakeAccountMetadataProviderPort>();
    LivePrimaryTestFixture f(PrimaryZeroCatalog(), {}, provider);
    ASSERT_NO_FATAL_FAILURE(f.DiscoverBoth());
    auto &module = f.simLive_.simModule_;
    ASSERT_EQ(module->SaveImsSwitch(1, 23), 0);
    constexpr auto replacementIccid = "89000000000000000056";
    std::promise<void> entered;
    std::promise<void> release;
    auto enteredWait = entered.get_future();
    auto releaseWait = release.get_future();
    provider->simReadIms_ = [&](const auto &iccid) {
        const auto value = provider->StoredImsValue(iccid);
        if (iccid == kRaw1) {
            entered.set_value();
            releaseWait.wait();
        }
        return value;
    };
    auto running = std::async(std::launch::async, [&] {
        int32_t output = 99;
        const auto result = module->QueryImsSwitch(1, output);
        return std::make_pair(result, output);
    });
    enteredWait.wait();
    f.simLive_.simStore_->simProduceStore_ = [](const SimAccountDiscoveryWritePlan &) { return Stored({56}); };
    EXPECT_TRUE(module->ObserveVerifiedCard({{1}, "USIM"}, 2, replacementIccid));
    EXPECT_EQ(module->SaveImsSwitch(1, 24), 0);
    int32_t output = 99;
    EXPECT_EQ(module->QueryImsSwitch(1, output), 0);
    EXPECT_EQ(output, 24);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::CallbacksStillInFlight);
    EXPECT_EQ(module->QueryImsSwitch(1, output), TELEPHONY_ERR_LOCAL_PTR_NULL);
    EXPECT_EQ(output, 24);
    release.set_value();
    EXPECT_EQ(running.get(), std::make_pair(0, 23));
    EXPECT_EQ(provider->Reads(), (std::vector<std::string> {kRaw1, replacementIccid}));
    EXPECT_EQ(f.simHost_->simAccountsChanged_, 0u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2ImsPreference.UnknownKeepsTheExactOriginalWriteUntilEvidenceAfterStop
// business: IMS 偏好读写 / Unknown Keeps The Exact Original Write Until Evidence After Stop
// preconditions: 受控账户绑定及 Provider 反馈
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SaveImsSwitch
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SaveImsSwitch → SimLegacyFacade::SaveImsSwitch → SimTopologyService::SaveImsPreference → SimTopologyService::UpdateMetadata ⇢ 后续输入/回执：SimModule::ReconcileAccountMetadata → SimModule::StopAcceptingAndDrain
// test_doubles: FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort；FakeDiscoveryAccountStore → SimAccountStore
// assertions: EXPECT_EQ(module->ReadAccount({41})->fields.imsPreference, 0u) | EXPECT_EQ(module->ReadAccount({56})->fields.imsPreference, 0u) | EXPECT_EQ(f.simHost_->simAccountsChanged_, 0u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SaveImsSwitch
// coverage_boundary: IMS 服务和真实产品 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2ImsPreference, UnknownKeepsTheExactOriginalWriteUntilEvidenceAfterStop)
{
    auto provider = std::make_shared<FakeAccountMetadataProviderPort>();
    LivePrimaryTestFixture f(PrimaryZeroCatalog(), {}, provider);
    ASSERT_NO_FATAL_FAILURE(f.DiscoverBoth());
    auto &module = f.simLive_.simModule_;
    provider->simRespond_ = [](const auto &) { return SimAccountMetadataOutcome {6, true, SimEffectKnowledge::Unknown}; };
    EXPECT_EQ(module->SaveImsSwitch(1, 29), 6);
    ASSERT_EQ(provider->Writes().size(), 1u);
    const auto original = provider->Writes()[0].simOperation_;
    provider->SetImsValue(kRaw1, 29);
    int32_t output = 99;
    EXPECT_EQ(module->QueryImsSwitch(1, output), 0);
    EXPECT_EQ(output, 29);
    EXPECT_FALSE(module->ReconcileAccountMetadata(original));
    EXPECT_EQ(module->SaveImsSwitch(1, 29), -1);
    f.simLive_.simStore_->simProduceStore_ = [](const SimAccountDiscoveryWritePlan &) { return Stored({56}); };
    EXPECT_TRUE(module->ObserveVerifiedCard({{1}, "USIM"}, 2, "89000000000000000056"));
    EXPECT_EQ(module->QueryImsSwitch(1, output), 0);
    EXPECT_EQ(output, -1);
    auto other = original;
    ++other.simOriginal_.simAttempt_;
    provider->simEvidence_ = SimAccountMetadataEvidence {other, {6, true, SimEffectKnowledge::ConfirmedApplied}};
    EXPECT_FALSE(module->ReconcileAccountMetadata(original));
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::BusinessEffectsUnresolved);
    provider->simEvidence_ = SimAccountMetadataEvidence {original, {6, true, SimEffectKnowledge::ConfirmedApplied}};
    EXPECT_TRUE(module->ReconcileAccountMetadata(original));
    EXPECT_FALSE(module->ReconcileAccountMetadata(original));
    EXPECT_EQ(provider->Writes().size(), 1u);
    EXPECT_EQ(module->ReadAccount({41})->simFields_.simImsPreference_, 0u);
    EXPECT_EQ(module->ReadAccount({56})->simFields_.simImsPreference_, 0u);
    EXPECT_EQ(f.simHost_->simAccountsChanged_, 0u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2ImsPreference.ConfirmedWriteAfterReplacementKeepsRawReturnWithoutAdvancingVersions
// business: IMS 偏好读写 / Confirmed Write After Replacement Keeps Raw Return Without Advancing Versions
// preconditions: 受控账户绑定及 Provider 反馈
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SaveImsSwitch
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SaveImsSwitch → SimLegacyFacade::SaveImsSwitch → SimTopologyService::SaveImsPreference → SimTopologyService::UpdateMetadata ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
// test_doubles: FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort；FakeDiscoveryAccountStore → SimAccountStore
// assertions: EXPECT_EQ(module->ReadAccount({41})->fields.imsPreference, 0u) | EXPECT_EQ(module->ReadAccount({56})->fields.imsPreference, 0u) | EXPECT_EQ(f.simHost_->simAccountsChanged_, 0u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SaveImsSwitch
// coverage_boundary: IMS 服务和真实产品 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2ImsPreference, ConfirmedWriteAfterReplacementKeepsRawReturnWithoutAdvancingVersions)
{
    auto provider = std::make_shared<FakeAccountMetadataProviderPort>();
    LivePrimaryTestFixture f(PrimaryZeroCatalog(), {}, provider);
    ASSERT_NO_FATAL_FAILURE(f.DiscoverBoth());
    auto &module = f.simLive_.simModule_;
    provider->simRespond_ = [&](const auto &write) {
        EXPECT_EQ(write.simOperation_.simSubscription_.simLegacySimId_, 41);
        EXPECT_EQ(write.simPredicate_, kRaw1);
        f.simLive_.simStore_->simProduceStore_ = [](const SimAccountDiscoveryWritePlan &) { return Stored({56}); };
        EXPECT_TRUE(module->ObserveVerifiedCard({{1}, "USIM"}, 2, "89000000000000000056"));
        return SimAccountMetadataOutcome {2, true, SimEffectKnowledge::ConfirmedApplied};
    };
    EXPECT_EQ(module->SaveImsSwitch(1, 31), 2);
    EXPECT_EQ(module->ReadAccount({41})->simFields_.simImsPreference_, 0u);
    EXPECT_EQ(module->ReadAccount({56})->simFields_.simImsPreference_, 0u);
    EXPECT_EQ(provider->StoredImsValue(kRaw1).simValue_, 31);
    EXPECT_EQ(f.simHost_->simAccountsChanged_, 0u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

namespace {
/**
 * @brief Legacy number host fake with manually scheduled entry tasks and callbacks.
 *
 * It records retained callback identities and transfers; caller code remains
 * responsible for running queued tasks and closing all retained completions.
 */
class FakeLegacyNumberHostPort final : public SimLegacyNumberHostPort {
public:
    std::vector<std::function<void()>> simQueue_;
    std::set<uint64_t> simRetained_;
    std::vector<std::pair<uint64_t, int32_t>> simWrites_;
    std::vector<std::pair<uint64_t, SimShowNumberRead>> simReads_;
    std::vector<std::string> simEvents_;
    SimImpuNumberResult simImpu_ {0, {}};
    std::function<void()> simOnReadTransfer_;
    bool simAcceptingTasks_ {true};
    unsigned simImpuReads_ {};

    std::optional<SimCompletionId> RetainNumberCallback(SimLegacyCallbackRef callback) override
    {
        if (!simRetained_.insert(callback.simToken_).second) { return std::nullopt; }
        return SimCompletionId {callback.simToken_};
    }
    void ReleaseNumberCallback(SimCompletionId callback) override { EXPECT_EQ(simRetained_.erase(callback.simValue_), 1u); }
    bool PostNumberTask(std::function<void()> task) override
    {
        if (!simAcceptingTasks_) { return false; }
        simQueue_.push_back(std::move(task));
        return true;
    }
    void RunNext()
    {
        ASSERT_FALSE(simQueue_.empty());
        auto task = std::move(simQueue_.front());
        simQueue_.erase(simQueue_.begin());
        task();
    }
    /** @brief Runs the first closure where it is stored, so that a hook can destroy it during the run. */
    void RunNextInQueue()
    {
        ASSERT_FALSE(simQueue_.empty());
        simQueue_.front()();
    }
    SimImpuNumberResult ReadImpuNumber(SimSlotId) override { ++simImpuReads_; return simImpu_; }
    void NotifyOriginalAccountChanged() override { simEvents_.push_back("notify"); }
    void TransferOriginalShowNumberResult(SimCompletionId completion, int32_t result) override
    {
        ReleaseNumberCallback(completion);
        simWrites_.emplace_back(completion.simValue_, result);
        simEvents_.push_back("callback");
    }
    void TransferOriginalNumberRead(SimCompletionId completion, const SimShowNumberRead &result) override
    {
        ReleaseNumberCallback(completion);
        simReads_.emplace_back(completion.simValue_, result);
        if (simOnReadTransfer_) { simOnReadTransfer_(); }
    }
    void DeliverOriginalInt(const SimCompletionRoute &, int32_t) override { ADD_FAILURE(); }
};

/**
 * @brief In-memory MSISDN platform fake with per-session cached records.
 *
 * It records original transport tickets and optional inline hooks, but it does
 * not model SIM file persistence or physical completion by itself.
 */
class FakeMsisdnPlatformPort final : public SimMsisdnPlatformPort {
public:
    explicit FakeMsisdnPlatformPort(std::string resource = "primary-shared") : simResource_(std::move(resource)) {}
    struct Command {
        SimMsisdnTransportTicket simTicket_;
        std::u16string simTag_;
        std::u16string simNumber_;
    };
    std::function<void(SimSlotId)> simOnRouteLookup_;
    std::optional<SimResourceKey> ResourceFor(SimSlotId slot) const override
    {
        if (simOnRouteLookup_) { simOnRouteLookup_(slot); }
        return SimResourceKey {simResource_};
    }
    std::optional<SimCardNumberView> ReadCachedNumber(const SimSessionRef &session) const override
    {
        auto it = std::find_if(simRecords_.begin(), simRecords_.end(),
            [&](const auto &view) { return view.simSession_ == session; });
        return it != simRecords_.end() ? *it : SimCardNumberView {session, {}, u"line"};
    }
    void AcceptWrittenNumber(const SimCardNumberView &view) override
    {
        auto it = std::find_if(simRecords_.begin(), simRecords_.end(),
            [&](const auto &item) { return item.simSession_ == view.simSession_; });
        if (it == simRecords_.end()) { simRecords_.push_back(view); }
        else { *it = view; }
    }
    bool SubmitNumberWrite(const SimMsisdnTransportTicket &ticket, const std::u16string &alphaTag,
        const std::u16string &number) override
    {
        simCommands_.push_back({ticket, alphaTag, number});
        if (simOnSubmit_) { simOnSubmit_(simCommands_.back()); }
        return true;
    }
    SimMsisdnTransportEvidence Applied(size_t index)
    {
        const auto &command = simCommands_.at(index);
        return {command.simTicket_, SimEffectKnowledge::ConfirmedApplied, true, true, true, true};
    }

    std::vector<SimCardNumberView> simRecords_;
    std::vector<Command> simCommands_;
    std::function<void(const Command &)> simOnSubmit_;
private:
    const std::string simResource_;
};

/** @brief Live module fixture for account/show-number read, write, and fallback flows. */
struct ShowNumberTestFixture {
    std::shared_ptr<FakeLegacyNumberHostPort> simHost_ = std::make_shared<FakeLegacyNumberHostPort>();
    std::shared_ptr<RecordingLegacyPrimaryHostPort> simPermissions_ = std::make_shared<RecordingLegacyPrimaryHostPort>();
    std::shared_ptr<FakeMsisdnPlatformPort> simDevice_ = std::make_shared<FakeMsisdnPlatformPort>();
    std::shared_ptr<FakeAccountMetadataProviderPort> simDb_ = std::make_shared<FakeAccountMetadataProviderPort>();
    LiveCardDiscoveryTestFixture simLive_ {
        simPermissions_, PrimaryZeroCatalog(), {}, simDb_, simHost_, simDevice_};

    void DiscoverBoth()
    {
        simLive_.simStore_->simProduceStore_ = [](const SimAccountDiscoveryWritePlan &plan) {
            return Stored({plan.simAccountFields_.simLegacyPosition_.simLegacySlotId_ == 0 ? 40 : 41});
        };
        ASSERT_TRUE(simLive_.simModule_->ObserveVerifiedCard({{0}, "USIM"}, 1, kRaw0));
        ASSERT_TRUE(simLive_.simModule_->ObserveVerifiedCard({{1}, "USIM"}, 1, kRaw1));
    }
    void ReplaceSecond()
    {
        simLive_.simStore_->simProduceStore_ =
            [](const SimAccountDiscoveryWritePlan &) { return Stored({56}); };
        EXPECT_TRUE(simLive_.simModule_->ObserveVerifiedCard({{1}, "USIM"}, 2, "89000000000000000056"));
    }
};
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: AF2ShowNumber.ReplacementBeforeCardSendPermissionDoesNotIssueOriginalCommand
// business: 卡号码 EF 与账户更新/查询 / Replacement Before Card Send Permission Does Not Issue Original Command
// preconditions: 受控号码回调、账户及 MSISDN 设备状态
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetShowNumber
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetShowNumber → SimLegacyFacade::CheckCallbackEntry → SimSetShowNumberUseCase::StartAtExecutionPoint ⇢ 后续输入/回执：SimModule::AcceptMsisdnEvidence → SimModule::StopAcceptingAndDrain
// test_doubles: FakeLegacyNumberHostPort → SimLegacyNumberHostPort；FakeMsisdnPlatformPort → SimMsisdnPlatformPort；FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort
// assertions: EXPECT_EQ(fixture.simDevice_->simCommands_.front().simTicket_.simSession_.simSession_Generation, 2u) | ASSERT_EQ(fixture.db->Writes().size(), 1u) | EXPECT_EQ(fixture.db->Writes().front().simOperation_.subscription, SimSubscriptionId {56})
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetShowNumber
// coverage_boundary: 产品调用权限、真实号码 EF 及 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2ShowNumber, ReplacementBeforeCardSendPermissionDoesNotIssueOriginalCommand)
{
    using namespace OHOS::Telephony;
    ShowNumberTestFixture fixture;
    ASSERT_NO_FATAL_FAILURE(fixture.DiscoverBoth());
    auto &module = fixture.simLive_.simModule_;
    fixture.simDevice_->simOnRouteLookup_ = [&](SimSlotId slot) {
        EXPECT_EQ(slot, SimSlotId {1});
        fixture.ReplaceSecond();
    };

    ASSERT_EQ(module->SetShowNumber(1, u"111", {7}, {31}), TELEPHONY_ERR_SUCCESS);
    fixture.simHost_->RunNext();
    if (!fixture.simDevice_->simCommands_.empty()) {
        ADD_FAILURE() << "Revoked application issued an MSISDN command";
        EXPECT_TRUE(module->AcceptMsisdnEvidence(fixture.simDevice_->Applied(0)));
        EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
        return;
    }
    EXPECT_TRUE(fixture.simDb_->Writes().empty());
    EXPECT_EQ(fixture.simHost_->simWrites_,
        (std::vector<std::pair<uint64_t, int32_t>> {{31, TELEPHONY_ERR_FAIL}}));
    EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Available);
    const auto replacement = module->FindBinding({1});
    ASSERT_TRUE(replacement);
    EXPECT_EQ(replacement->simSubscription_, SimSubscriptionId {56});

    fixture.simDevice_->simOnRouteLookup_ = {};
    ASSERT_EQ(module->SetShowNumber(1, u"222", {7}, {32}), TELEPHONY_ERR_SUCCESS);
    fixture.simHost_->RunNext();
    ASSERT_EQ(fixture.simDevice_->simCommands_.size(), 1u);
    EXPECT_EQ(fixture.simDevice_->simCommands_.front().simTicket_.simSession_.simSessionGeneration_, 2u);
    EXPECT_TRUE(module->AcceptMsisdnEvidence(fixture.simDevice_->Applied(0)));
    ASSERT_EQ(fixture.simDb_->Writes().size(), 1u);
    EXPECT_EQ(fixture.simDb_->Writes().front().simOperation_.simSubscription_, SimSubscriptionId {56});
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2ShowNumber.LiveCardNumberWriteUpdatesAccountAndCompletes
// business: 卡号码 EF 与账户更新/查询 / Live Card Number Write Updates Account And Completes
// preconditions: 受控号码回调、账户及 MSISDN 设备状态
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetShowNumber
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetShowNumber → SimLegacyFacade::CheckCallbackEntry → SimSetShowNumberUseCase::StartAtExecutionPoint ⇢ 后续输入/回执：SimModule::AcceptMsisdnEvidence → SimModule::StopAcceptingAndDrain
// test_doubles: FakeLegacyNumberHostPort → SimLegacyNumberHostPort；FakeMsisdnPlatformPort → SimMsisdnPlatformPort；FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort
// assertions: EXPECT_EQ(f.simHost_->simEvents_, (std::vector<std::string> {"notify", "callback"})) | EXPECT_EQ(f.simHost_->simWrites_, (std::vector<std::pair<uint64_t, int32_t>> {{31, 0}})) | EXPECT_TRUE(f.simHost_->simRetained_.empty())
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetShowNumber
// coverage_boundary: 产品调用权限、真实号码 EF 及 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2ShowNumber, LiveCardNumberWriteUpdatesAccountAndCompletes)
{
    ShowNumberTestFixture f;
    ASSERT_NO_FATAL_FAILURE(f.DiscoverBoth());
    auto &module = f.simLive_.simModule_;
    ASSERT_EQ(module->SetShowNumber(1, u"123+456", {7}, {31}), 0);
    EXPECT_TRUE(f.simDevice_->simCommands_.empty());
    EXPECT_TRUE(f.simHost_->simWrites_.empty());
    f.simHost_->RunNext();
    ASSERT_EQ(f.simDevice_->simCommands_.size(), 1u);
    const auto &command = f.simDevice_->simCommands_.front();
    EXPECT_EQ(command.simTag_, u"line");
    EXPECT_EQ(command.simNumber_, u"123+456");
    EXPECT_EQ(command.simTicket_.simSession_.simApplication_.simSlot_, SimSlotId {1});
    EXPECT_EQ(command.simTicket_.simStep_.simRequest_.simOwner_, SimRequestOwner::ShowNumber);
    EXPECT_GT(command.simTicket_.simFence_, 0u);
    EXPECT_TRUE(f.simDb_->Writes().empty());
    const auto reply = f.simDevice_->Applied(0);
    auto wrongFence = reply;
    ++wrongFence.simTicket_.simFence_;
    EXPECT_FALSE(module->AcceptMsisdnEvidence(wrongFence));
    auto wrongApplication = reply;
    ++wrongApplication.simTicket_.simSession_.simSessionGeneration_;
    EXPECT_FALSE(module->AcceptMsisdnEvidence(wrongApplication));
    EXPECT_TRUE(f.simHost_->simWrites_.empty());
    EXPECT_TRUE(f.simDb_->Writes().empty());
    EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::InFlight);
    EXPECT_TRUE(module->AcceptMsisdnEvidence(reply));
    EXPECT_FALSE(module->AcceptMsisdnEvidence(reply));
    ASSERT_EQ(f.simDb_->Writes().size(), 1u);
    const auto write = f.simDb_->Writes().front();
    EXPECT_EQ(write.simOperation_.simSubscription_.simLegacySimId_, 41);
    EXPECT_EQ(write.simSelector_, "sim_id");
    EXPECT_EQ(write.simPredicate_, "41");
    EXPECT_EQ(write.simField_, "phone_number");
    EXPECT_EQ(std::get<std::u16string>(write.simValue_), u"123+456");
    EXPECT_EQ(module->ReadAccount({41})->simDisplayNumber_, u"123+456");
    EXPECT_EQ(module->ReadAccount({41}, SimAccountReadView::Historical)->simDisplayNumber_, u"123+456");
    EXPECT_EQ(f.simHost_->simEvents_, (std::vector<std::string> {"notify", "callback"}));
    EXPECT_EQ(f.simHost_->simWrites_, (std::vector<std::pair<uint64_t, int32_t>> {{31, 0}}));
    ASSERT_EQ(module->GetShowNumber(1, {7}, {32}), 0);
    f.simHost_->RunNext();
    ASSERT_EQ(f.simHost_->simReads_.size(), 1u);
    EXPECT_EQ(f.simHost_->simReads_.front().second.simNumber_, u"123+456");
    EXPECT_EQ(f.simHost_->simReads_.front().second.simSource_, SimNumberSource::CardMsisdnCache);
    EXPECT_TRUE(f.simHost_->simQueue_.empty());
    EXPECT_TRUE(f.simHost_->simRetained_.empty());
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
    std::weak_ptr<SimModule> weak = module;
    module.reset();
    EXPECT_TRUE(weak.expired());
}

// SIM_TEST_FLOW_BEGIN
// id: AF2ShowNumber.QueryUsesRealSourcesAndBackwritePinsOriginalAccount
// business: 卡号码 EF 与账户更新/查询 / Query Uses Real Sources And Backwrite Pins Original Account
// preconditions: 受控号码回调、账户及 MSISDN 设备状态
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::GetShowNumber
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::GetShowNumber → SimLegacyFacade::CheckCallbackEntry → SimShowNumberQuery::QueryWithConditionalBackwrite ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
// test_doubles: FakeLegacyNumberHostPort → SimLegacyNumberHostPort；FakeMsisdnPlatformPort → SimMsisdnPlatformPort；FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort
// assertions: EXPECT_EQ(f.simDb_->Writes().size(), 1u) | EXPECT_TRUE(module->ReadAccount({56})->displayNumber.empty()) | EXPECT_TRUE(f.simDevice_->simCommands_.empty())
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::GetShowNumber
// coverage_boundary: 产品调用权限、真实号码 EF 及 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2ShowNumber, QueryUsesRealSourcesAndBackwritePinsOriginalAccount)
{
    ShowNumberTestFixture f;
    ASSERT_NO_FATAL_FAILURE(f.DiscoverBoth());
    auto &module = f.simLive_.simModule_;
    f.simHost_->simImpu_ = {0, {}, false};
    ASSERT_EQ(module->GetShowNumber(1, {7}, {30}), 0);
    f.simHost_->RunNext();
    ASSERT_EQ(f.simHost_->simReads_.size(), 1u);
    EXPECT_EQ(f.simHost_->simReads_[0].second.simSource_, SimNumberSource::Empty);
    EXPECT_NE(f.simHost_->simReads_[0].second.simLegacyResult_, 0);
    EXPECT_TRUE(f.simHost_->simQueue_.empty());
    f.simHost_->simReads_.clear();
    f.simHost_->simImpu_ = {0, u"555123", true};
    ASSERT_EQ(module->GetShowNumber(1, {7}, {31}), 0);
    f.simHost_->RunNext();
    EXPECT_TRUE(f.simDb_->Writes().empty());
    ASSERT_EQ(f.simHost_->simReads_.size(), 1u);
    EXPECT_EQ(f.simHost_->simReads_[0].second.simSource_, SimNumberSource::ImsImpu);
    EXPECT_EQ(f.simHost_->simReads_[0].second.simNumber_, u"555123");
    ASSERT_EQ(f.simHost_->simQueue_.size(), 1u);
    f.simHost_->RunNext();
    ASSERT_EQ(f.simDb_->Writes().size(), 1u);
    ASSERT_EQ(module->GetShowNumber(1, {7}, {32}), 0);
    f.simHost_->RunNext();
    EXPECT_EQ(f.simHost_->simImpuReads_, 2u);
    ASSERT_EQ(f.simHost_->simReads_.size(), 2u);
    EXPECT_EQ(f.simHost_->simReads_[1].second.simSource_, SimNumberSource::AccountDisplay);
    EXPECT_EQ(f.simHost_->simReads_[1].second.simNumber_, u"555123");
    const auto old = f.simLive_.simStore_->simLastPlan_->simObservation_.simSession_;
    f.simDevice_->simRecords_.push_back({old, u"666", u"line"});
    ASSERT_EQ(module->GetShowNumber(1, {7}, {33}), 0);
    f.simHost_->RunNext();
    ASSERT_EQ(f.simHost_->simReads_.size(), 3u);
    EXPECT_EQ(f.simHost_->simReads_[2].second.simSource_, SimNumberSource::CardMsisdnCache);
    EXPECT_EQ(f.simHost_->simReads_[2].second.simNumber_, u"666");
    ASSERT_EQ(f.simHost_->simQueue_.size(), 1u);
    f.ReplaceSecond();
    f.simHost_->RunNext();
    EXPECT_EQ(f.simDb_->Writes().size(), 1u);
    EXPECT_TRUE(module->ReadAccount({56})->simDisplayNumber_.empty());
    EXPECT_TRUE(f.simDevice_->simCommands_.empty());
    EXPECT_TRUE(f.simHost_->simEvents_.empty());
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2ShowNumber.EarlyReplyAndStoreFailurePreserveSeparateEffects
// business: 卡号码 EF 与账户更新/查询 / Early Reply And Store Failure Preserve Separate Effects
// preconditions: 受控号码回调、账户及 MSISDN 设备状态
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetShowNumber
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetShowNumber → SimLegacyFacade::CheckCallbackEntry → SimSetShowNumberUseCase::StartAtExecutionPoint ⇢ 后续输入/回执：SimModule::AcceptMsisdnEvidence → SimModule::StopAcceptingAndDrain
// test_doubles: FakeLegacyNumberHostPort → SimLegacyNumberHostPort；FakeMsisdnPlatformPort → SimMsisdnPlatformPort；FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort
// assertions: EXPECT_EQ(f.simDevice_->simRecords_.back().simNumber_, u"555") | EXPECT_EQ(f.simDevice_->simCommands_.size(), 1u) | EXPECT_EQ(f.simDb_->Writes().size(), 1u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetShowNumber
// coverage_boundary: 产品调用权限、真实号码 EF 及 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2ShowNumber, EarlyReplyAndStoreFailurePreserveSeparateEffects)
{
    using namespace OHOS::Telephony;
    ShowNumberTestFixture f;
    ASSERT_NO_FATAL_FAILURE(f.DiscoverBoth());
    auto &module = f.simLive_.simModule_;
    f.simDb_->simRespond_ = [](const auto &) {
        return SimAccountMetadataOutcome {-1, true, SimEffectKnowledge::ConfirmedNotApplied};
    };
    f.simDevice_->simOnSubmit_ = [&](const auto &) {
        EXPECT_TRUE(module->AcceptMsisdnEvidence(f.simDevice_->Applied(0)));
        EXPECT_TRUE(f.simHost_->simWrites_.empty());
        EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::InFlight);
    };
    ASSERT_EQ(module->SetShowNumber(1, u"555", {7}, {31}), 0);
    f.simHost_->RunNext();
    ASSERT_EQ(f.simHost_->simWrites_.size(), 1u);
    EXPECT_EQ(f.simHost_->simWrites_[0].second, TELEPHONY_ERR_DATABASE_WRITE_FAIL);
    EXPECT_EQ(f.simHost_->simEvents_, std::vector<std::string> {"callback"});
    EXPECT_TRUE(module->ReadAccount({41})->simDisplayNumber_.empty());
    EXPECT_EQ(f.simDevice_->simRecords_.back().simNumber_, u"555");
    EXPECT_EQ(f.simDevice_->simCommands_.size(), 1u);
    EXPECT_EQ(f.simDb_->Writes().size(), 1u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2ShowNumber.TimeoutQuarantinesOriginalResourcesUntilCorrelatedProofAfterStop
// business: 卡号码 EF 与账户更新/查询 / Timeout Quarantines Original Resources Until Correlated Proof After Stop
// preconditions: 受控号码回调、账户及 MSISDN 设备状态
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetShowNumber
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetShowNumber → SimLegacyFacade::CheckCallbackEntry → SimSetShowNumberUseCase::StartAtExecutionPoint ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain → SimModule::AcceptMsisdnEvidence
// test_doubles: FakeLegacyNumberHostPort → SimLegacyNumberHostPort；FakeMsisdnPlatformPort → SimMsisdnPlatformPort；FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort
// assertions: EXPECT_EQ(f.simHost_->simWrites_.size(), 1u) | EXPECT_TRUE(f.simDb_->Writes().empty()) | EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Available)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetShowNumber
// coverage_boundary: 产品调用权限、真实号码 EF 及 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2ShowNumber, TimeoutQuarantinesOriginalResourcesUntilCorrelatedProofAfterStop)
{
    using namespace OHOS::Telephony;
    ShowNumberTestFixture f;
    ASSERT_NO_FATAL_FAILURE(f.DiscoverBoth());
    auto &module = f.simLive_.simModule_;
    ASSERT_EQ(module->SetShowNumber(1, u"777", {7}, {31}), 0);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::CallbacksStillInFlight);
    f.simHost_->RunNext();
    ASSERT_EQ(f.simDevice_->simCommands_.size(), 1u);
    const auto ticket = f.simDevice_->simCommands_[0].simTicket_;
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::DeviceEffectsUnresolved);
    EXPECT_EQ(module->SetShowNumber(0, u"8", {7}, {32}), TELEPHONY_ERR_LOCAL_PTR_NULL);
    EXPECT_TRUE(module->AcceptMsisdnEvidence({ticket, SimEffectKnowledge::Unknown, false, false, false}));
    EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Quarantined);
    EXPECT_EQ(f.simHost_->simWrites_, (std::vector<std::pair<uint64_t, int32_t>> {{31, TELEPHONY_ERR_FAIL}}));
    auto proof = f.simDevice_->Applied(0);
    ++proof.simTicket_.simFence_;
    EXPECT_FALSE(module->AcceptMsisdnEvidence(proof));
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::DeviceEffectsUnresolved);
    --proof.simTicket_.simFence_;
    proof.simCurrentStateVerified_ = false;
    EXPECT_FALSE(module->AcceptMsisdnEvidence(proof));
    proof.simCurrentStateVerified_ = true;
    EXPECT_TRUE(module->AcceptMsisdnEvidence(proof));
    EXPECT_FALSE(module->AcceptMsisdnEvidence(proof));
    EXPECT_EQ(f.simHost_->simWrites_.size(), 1u);
    EXPECT_TRUE(f.simDb_->Writes().empty());
    EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Available);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2ShowNumber.CardFailureAndReplacementDoNotPersist
// business: 卡号码 EF 与账户更新/查询 / Card Failure And Replacement Do Not Persist
// preconditions: 受控号码回调、账户及 MSISDN 设备状态
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetShowNumber
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetShowNumber → SimLegacyFacade::CheckCallbackEntry → SimSetShowNumberUseCase::StartAtExecutionPoint ⇢ 后续输入/回执：SimModule::AcceptMsisdnEvidence → SimModule::StopAcceptingAndDrain
// test_doubles: FakeLegacyNumberHostPort → SimLegacyNumberHostPort；FakeMsisdnPlatformPort → SimMsisdnPlatformPort；FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort
// assertions: EXPECT_TRUE(module->ReadAccount({56})->displayNumber.empty()) | EXPECT_TRUE(module->ReadAccount({41})->displayNumber.empty()) | EXPECT_EQ(f.simHost_->simWrites_, (std::vector<std::pair<uint64_t, int32_t>> {{31, TELEPHONY_ERR_FAIL}, {32, TELEPHONY_ERR_FAIL}}))
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetShowNumber
// coverage_boundary: 产品调用权限、真实号码 EF 及 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2ShowNumber, CardFailureAndReplacementDoNotPersist)
{
    using namespace OHOS::Telephony;
    ShowNumberTestFixture f;
    ASSERT_NO_FATAL_FAILURE(f.DiscoverBoth());
    auto &module = f.simLive_.simModule_;
    ASSERT_EQ(module->SetShowNumber(1, u"7", {7}, {31}), 0);
    f.simHost_->RunNext();
    ASSERT_EQ(f.simDevice_->simCommands_.size(), 1u);
    ASSERT_TRUE(module->AcceptMsisdnEvidence({f.simDevice_->simCommands_[0].simTicket_,
        SimEffectKnowledge::ConfirmedNotApplied, true, true, false}));
    ASSERT_EQ(module->SetShowNumber(1, u"8", {7}, {32}), 0);
    f.simHost_->RunNext();
    ASSERT_EQ(f.simDevice_->simCommands_.size(), 2u);
    f.ReplaceSecond();
    EXPECT_TRUE(module->AcceptMsisdnEvidence(f.simDevice_->Applied(1)));
    EXPECT_TRUE(f.simDb_->Writes().empty());
    EXPECT_TRUE(module->ReadAccount({56})->simDisplayNumber_.empty());
    EXPECT_TRUE(module->ReadAccount({41})->simDisplayNumber_.empty());
    EXPECT_EQ(f.simHost_->simWrites_, (std::vector<std::pair<uint64_t, int32_t>> {{31, TELEPHONY_ERR_FAIL},
        {32, TELEPHONY_ERR_FAIL}}));
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2ShowNumber.UnresolvedStoreRetainsNumberFieldAndUsesOriginalEvidence
// business: 卡号码 EF 与账户更新/查询 / Unresolved Store Retains Number Field And Uses Original Evidence
// preconditions: 受控号码回调、账户及 MSISDN 设备状态
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetShowNumber
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetShowNumber → SimLegacyFacade::CheckCallbackEntry → SimSetShowNumberUseCase::StartAtExecutionPoint ⇢ 后续输入/回执：SimModule::AcceptMsisdnEvidence → SimModule::ReconcileAccountMetadata → SimModule::StopAcceptingAndDrain
// test_doubles: FakeLegacyNumberHostPort → SimLegacyNumberHostPort；FakeMsisdnPlatformPort → SimMsisdnPlatformPort；FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort
// assertions: EXPECT_TRUE(module->ReconcileAccountMetadata(original)) | EXPECT_EQ(f.simHost_->simWrites_.size(), 1u) | EXPECT_TRUE(module->ReadAccount({41})->displayNumber.empty())
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetShowNumber
// coverage_boundary: 产品调用权限、真实号码 EF 及 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2ShowNumber, UnresolvedStoreRetainsNumberFieldAndUsesOriginalEvidence)
{
    using namespace OHOS::Telephony;
    ShowNumberTestFixture f;
    ASSERT_NO_FATAL_FAILURE(f.DiscoverBoth());
    auto &module = f.simLive_.simModule_;
    f.simDb_->simRespond_ = [](const auto &write) {
        return write.simField_ == "phone_number" ? SimAccountMetadataOutcome {-1, true, SimEffectKnowledge::Unknown} :
            SimAccountMetadataOutcome {0, true, SimEffectKnowledge::ConfirmedApplied};
    };
    ASSERT_EQ(module->SetShowNumber(1, u"333", {7}, {31}), 0);
    f.simHost_->RunNext();
    ASSERT_TRUE(module->AcceptMsisdnEvidence(f.simDevice_->Applied(0)));
    ASSERT_EQ(f.simDb_->Writes().size(), 1u);
    EXPECT_EQ(f.simHost_->simWrites_[0].second, TELEPHONY_ERR_DATABASE_WRITE_FAIL);
    const auto original = f.simDb_->Writes()[0].simOperation_;
    ASSERT_EQ(module->GetShowNumber(1, {7}, {32}), 0);
    f.simHost_->RunNext();
    EXPECT_EQ(f.simHost_->simReads_[0].second.simNumber_, u"333");
    f.simHost_->RunNext();
    EXPECT_EQ(f.simDb_->Writes().size(), 1u);
    EXPECT_FALSE(module->ReconcileAccountMetadata(original));
    EXPECT_EQ(module->SetShowName(1, u"disjoint", {7}), 0);
    EXPECT_EQ(f.simDb_->Writes().size(), 2u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::BusinessEffectsUnresolved);
    f.simDb_->simEvidence_ = SimAccountMetadataEvidence {original, {0, true, SimEffectKnowledge::ConfirmedApplied}};
    EXPECT_TRUE(module->ReconcileAccountMetadata(original));
    EXPECT_FALSE(module->ReconcileAccountMetadata(original));
    EXPECT_EQ(f.simHost_->simWrites_.size(), 1u);
    EXPECT_TRUE(module->ReadAccount({41})->simDisplayNumber_.empty());
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2ShowNumber.QueueAdmissionAndExecutionPointUseLegacyOrder
// business: 卡号码 EF 与账户更新/查询 / Queue Admission And Execution Point Use Legacy Order
// preconditions: 受控号码回调、账户及 MSISDN 设备状态
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetShowNumber
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetShowNumber → SimLegacyFacade::CheckCallbackEntry → SimSetShowNumberUseCase::StartAtExecutionPoint ⇢ 后续输入/回执：SimModule::AcceptMsisdnEvidence → SimModule::StopAcceptingAndDrain
// test_doubles: FakeLegacyNumberHostPort → SimLegacyNumberHostPort；FakeMsisdnPlatformPort → SimMsisdnPlatformPort；FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort
// assertions: EXPECT_EQ(f.simDevice_->simCommands_[0].simTicket_.simSession_.simSession_Generation, 2u) | ASSERT_EQ(f.simDb_->Writes().size(), 1u) | EXPECT_EQ(f.simDb_->Writes()[0].simOperation_.subscription.legacySimId, 56)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetShowNumber
// coverage_boundary: 产品调用权限、真实号码 EF 及 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2ShowNumber, QueueAdmissionAndExecutionPointUseLegacyOrder)
{
    using namespace OHOS::Telephony;
    ShowNumberTestFixture f;
    ASSERT_NO_FATAL_FAILURE(f.DiscoverBoth());
    auto &module = f.simLive_.simModule_;
    f.simPermissions_->simSystem_ = false;
    EXPECT_EQ(module->SetShowNumber(-1, u"111", {7}, {0}), TELEPHONY_ERR_ILLEGAL_USE_OF_SYSTEM_API);
    f.simPermissions_->simSystem_ = true;
    f.simPermissions_->simPermitted_ = false;
    EXPECT_EQ(module->SetShowNumber(-1, u"111", {7}, {0}), TELEPHONY_ERR_PERMISSION_ERR);
    f.simPermissions_->simPermitted_ = true;
    f.simHost_->simAcceptingTasks_ = false;
    EXPECT_EQ(module->SetShowNumber(1, u"111", {7}, {31}), TELEPHONY_ERR_LOCAL_PTR_NULL);
    EXPECT_TRUE(f.simHost_->simRetained_.empty());
    f.simHost_->simAcceptingTasks_ = true;
    ASSERT_EQ(module->SetShowNumber(1, u"111", {7}, {31}), 0);
    f.ReplaceSecond();
    f.simHost_->RunNext();
    ASSERT_EQ(f.simDevice_->simCommands_.size(), 1u);
    EXPECT_EQ(f.simDevice_->simCommands_[0].simTicket_.simSession_.simSessionGeneration_, 2u);
    EXPECT_TRUE(module->AcceptMsisdnEvidence(f.simDevice_->Applied(0)));
    ASSERT_EQ(f.simDb_->Writes().size(), 1u);
    EXPECT_EQ(f.simDb_->Writes()[0].simOperation_.simSubscription_.simLegacySimId_, 56);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2ShowNumber.RunningTaskKeepsItsCallWhenTheHostDropsTheClosure
// business: 卡号码 EF 与账户更新/查询 / Running Task Keeps Its Call When The Host Drops The Closure
// preconditions: 受控号码回调、账户及 MSISDN 设备状态；宿主在任务执行期间清空队列
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::GetShowNumber
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::GetShowNumber → SimLegacyFacade::CheckCallbackEntry → SimShowNumberQuery::QueryWithConditionalBackwrite ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
// test_doubles: FakeLegacyNumberHostPort → SimLegacyNumberHostPort；FakeMsisdnPlatformPort → SimMsisdnPlatformPort；FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort
// assertions: EXPECT_NE(duringTask, SimModule::DrainResult::Drained) | EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::GetShowNumber | infrastructure/assembly/sim_module_factory.cpp#SimModule::QueueModuleTask
// coverage_boundary: 产品调用权限、真实号码 EF 及 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2ShowNumber, RunningTaskKeepsItsCallWhenTheHostDropsTheClosure)
{
    ShowNumberTestFixture f;
    ASSERT_NO_FATAL_FAILURE(f.DiscoverBoth());
    auto &module = f.simLive_.simModule_;
    std::optional<SimModule::DrainResult> duringTask;
    f.simHost_->simOnReadTransfer_ = [&] {
        f.simHost_->simQueue_.clear();
        duringTask = module->StopAcceptingAndDrain();
    };
    ASSERT_EQ(module->GetShowNumber(1, {7}, {31}), 0);
    f.simHost_->RunNextInQueue();
    ASSERT_TRUE(duringTask);
    EXPECT_NE(*duringTask, SimModule::DrainResult::Drained);
    EXPECT_EQ(f.simHost_->simReads_.size(), 1u);
    EXPECT_TRUE(f.simHost_->simRetained_.empty());
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2ShowNumber.ProviderAccountFallbackAfterOriginalCardFailure
// business: 卡号码 EF 与账户更新/查询 / Provider Account Fallback After Original Card Failure
// preconditions: 受控号码回调、账户及 MSISDN 设备状态
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetShowNumber
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetShowNumber → SimLegacyFacade::CheckCallbackEntry → SimSetShowNumberUseCase::StartAtExecutionPoint ⇢ 后续输入/回执：SimModule::AcceptMsisdnEvidence → SimModule::StopAcceptingAndDrain
// test_doubles: FakeLegacyNumberHostPort → SimLegacyNumberHostPort；FakeMsisdnPlatformPort → SimMsisdnPlatformPort；FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort
// assertions: ASSERT_EQ(f.simHost_->simWrites_.size(), 1u) | EXPECT_TRUE(f.simDb_->Writes().empty()) | EXPECT_EQ(read.simSource_, SimNumberSource::AccountDisplay)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetShowNumber
// coverage_boundary: 产品调用权限、真实号码 EF 及 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2ShowNumber, ProviderAccountFallbackAfterOriginalCardFailure)
{
    using namespace OHOS::Telephony;
    ShowNumberTestFixture f;
    f.simLive_.simStore_->simRows_.emplace(kRaw1, SimAccountStorageRow {{41}, kRaw1, SimSlotId {1}, {}, SimGuard::kStoredDisplayNumber, true, {}, {}});
    ASSERT_NO_FATAL_FAILURE(f.DiscoverBoth());
    auto &module = f.simLive_.simModule_;
    SimGuard::FailedShowNumberResult observed {};
    ASSERT_NO_FATAL_FAILURE(SimGuard::ExerciseFailedShowNumber(
        [&](int slot, const auto &number, int &result) {
            ASSERT_EQ(module->SetShowNumber(slot, number, {7}, {31}), 0);
            f.simHost_->RunNext();
            ASSERT_EQ(f.simDevice_->simCommands_.size(), 1u);
            ASSERT_TRUE(module->AcceptMsisdnEvidence({f.simDevice_->simCommands_[0].simTicket_,
                SimEffectKnowledge::ConfirmedNotApplied, true, true, false}));
            ASSERT_EQ(f.simHost_->simWrites_.size(), 1u);
            result = f.simHost_->simWrites_[0].second;
            EXPECT_TRUE(f.simDb_->Writes().empty());
        },
        [&](int slot, auto &number, int &result) {
            ASSERT_EQ(module->GetShowNumber(slot, {7}, {32}), 0);
            f.simHost_->RunNext();
            ASSERT_EQ(f.simHost_->simReads_.size(), 1u);
            const auto &read = f.simHost_->simReads_[0].second;
            EXPECT_EQ(read.simSource_, SimNumberSource::AccountDisplay);
            number = read.simNumber_;
            result = read.simLegacyResult_;
        }, [&] { return f.simDevice_->simCommands_.size(); }, observed));
    RecordProperty("show_number_observation", SimGuard::Primary::Json({
        {"cachedNumber", observed.simNumber_ == SimGuard::kStoredDisplayNumber ?
            SimGuard::kStoredPhoneNumber : "unexpected"},
        {"readResult", std::to_string(observed.simReadResult_)},
        {"failed", observed.simWriteResult_ == TELEPHONY_ERR_FAIL ? "true" : "false"},
        {"commands", std::to_string(observed.simCommands_)}
    }));
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2ShowNumber.BackwriteRejectsStaleNumberRevisionOnSameBinding
// business: 卡号码 EF 与账户更新/查询 / Backwrite Rejects Stale Number Revision On Same Binding
// preconditions: 受控号码回调、账户及 MSISDN 设备状态
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::GetShowNumber
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::GetShowNumber → SimLegacyFacade::CheckCallbackEntry → SimShowNumberQuery::QueryWithConditionalBackwrite ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
// test_doubles: FakeLegacyNumberHostPort → SimLegacyNumberHostPort；FakeMsisdnPlatformPort → SimMsisdnPlatformPort；FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort
// assertions: EXPECT_EQ(current->bindingRevision, binding->bindingRevision) | EXPECT_EQ(module->ReadAccount({41})->displayNumber, u"111") | EXPECT_EQ(module->ReadAccount({41}, SimAccountReadView::Historical)->displayNumber, u"111")
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::GetShowNumber
// coverage_boundary: 产品调用权限、真实号码 EF 及 Provider
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2ShowNumber, BackwriteRejectsStaleNumberRevisionOnSameBinding)
{
    ShowNumberTestFixture f;
    ASSERT_NO_FATAL_FAILURE(f.DiscoverBoth());
    auto &module = f.simLive_.simModule_;
    const auto session = f.simLive_.simStore_->simLastPlan_->simObservation_.simSession_;
    const auto binding = module->FindBinding({1});
    ASSERT_TRUE(binding);
    f.simDevice_->simRecords_.push_back({session, u"111", u"line"});
    ASSERT_EQ(module->GetShowNumber(1, {7}, {31}), 0);
    ASSERT_EQ(module->GetShowNumber(1, {7}, {32}), 0);
    f.simHost_->RunNext();
    f.simDevice_->simRecords_.front().simNumber_ = u"222";
    f.simHost_->RunNext();
    ASSERT_EQ(f.simHost_->simReads_.size(), 2u);
    EXPECT_EQ(f.simHost_->simReads_[0].second.simNumber_, u"111");
    EXPECT_EQ(f.simHost_->simReads_[1].second.simNumber_, u"222");
    ASSERT_EQ(f.simHost_->simQueue_.size(), 2u);
    ASSERT_TRUE(f.simDb_->Writes().empty());

    f.simHost_->RunNext();
    f.simHost_->RunNext();
    ASSERT_EQ(f.simDb_->Writes().size(), 1u);
    EXPECT_EQ(std::get<std::u16string>(f.simDb_->Writes().front().simValue_), u"111");
    const auto current = module->FindBinding({1});
    ASSERT_TRUE(current);
    EXPECT_EQ(current->simBindingRevision_, binding->simBindingRevision_);
    EXPECT_EQ(module->ReadAccount({41})->simDisplayNumber_, u"111");
    EXPECT_EQ(module->ReadAccount({41}, SimAccountReadView::Historical)->simDisplayNumber_, u"111");
    EXPECT_TRUE(f.simHost_->simEvents_.empty());
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

namespace {
SimAccountStorageRow ReloadRow(SimSubscriptionId id, const std::string &iccid, int32_t position, std::u16string name)
{
    return {id, iccid, SimSlotId {position}, std::move(name), u"100", true, 2, 0};
}

SimAccountLoadResult ReloadImage(const SimAccountLoadRequest &request, uint64_t position,
    std::vector<SimAccountStorageRow> rows, std::vector<SimStoredAccountRoleFragment> roles,
    uint8_t fields = ReloadAllFields, bool membership = true, bool roleColumns = true)
{
    return {request, 0, true, true, std::move(rows), std::move(roles),
        SimAccountLoadImage {request, {8, position}, fields, membership, roleColumns}};
}
} // namespace

namespace {
void CheckAccountReload(bool sparse)
{
    using namespace SimGuard;
    LiveCardDiscoveryTestFixture f;
    std::u16string currentName;
    std::u16string historicalName;
    bool reverse = false;
    bool includeHistorical = true;
    const int currentId = sparse ? kSparseCurrentAccount : kCurrentAccount;
    const int historicalId = sparse ? kSparseHistoricalAccount : kHistoricalAccount;
    uint64_t readPosition = 0;
    f.simStore_->simLoad_ = [&](const SimAccountLoadRequest &request) {
        std::vector<SimAccountStorageRow> rows {
            ReloadRow({currentId}, kCurrentReloadIccid, 1, currentName)};
        std::vector<SimStoredAccountRoleFragment> roles {{{currentId}, false, false, false, false}};
        if (request.simView_ == SimAccountReadView::Historical && includeHistorical) {
            auto older = ReloadRow({historicalId}, kHistoricalReloadIccid, -1, historicalName);
            older.simActive_ = false;
            rows.push_back(older);
            roles.push_back({{historicalId}, false, false, false, false});
        }
        if (reverse) {
            std::reverse(rows.begin(), rows.end());
            std::reverse(roles.begin(), roles.end());
        }
        return ReloadImage(request, ++readPosition, std::move(rows), std::move(roles));
    };
    const auto viewFor = [](ReloadView view) {
        return view == ReloadView::Current ? SimAccountReadView::Current : SimAccountReadView::Historical;
    };
    const auto setStorage = [&](const char16_t *current, const char16_t *historical) {
        currentName = current;
        historicalName = historical;
    };
    const auto reload = [&](ReloadView view) {
        return f.simModule_->ReloadAccounts(viewFor(view)).simAccounts_.simAcceptedAttempt_;
    };
    const auto readName = [&](ReloadView view, int id) {
        const auto account = f.simModule_->ReadAccount({id}, viewFor(view));
        return account ? account->simDisplayName_ : std::u16string{};
    };
    if (sparse) {
        ExerciseSparseAccountReload(
            [&](const char16_t *current, const char16_t *historical, bool order, bool include) {
                reverse = order;
                includeHistorical = include;
                setStorage(current, historical);
            }, reload, readName, true);
    } else {
        ExerciseFreshAccountReload(setStorage, reload, readName);
    }
    EXPECT_FALSE(f.simModule_->FindBinding({1}));
    EXPECT_EQ(f.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: AF2Reload.FreshAccountReloadKeepsViewsIndependent
// business: 账户与角色重载 / Fresh Account Reload Keeps Views Independent
// preconditions: 独立视图及可控加载回执
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ReloadAccounts
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ReloadAccounts → SimTopologyService::ReloadAccounts → SimTopologyService::PrepareAccountReload → SimTopologyService::AcceptAccountReload
// test_doubles: FakeDiscoveryAccountStore → SimAccountStore（有装配时）
// assertions: 共享场景核对当前/历史视图独立及最终名称；稀疏场景另检查重排行和缺行仍按原订阅识别。重载未建 Binding，Drain 完成
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ReloadAccounts
// coverage_boundary: 真实产品 Provider、后台触发及启动接线
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Reload, FreshAccountReloadKeepsViewsIndependent)
{
    CheckAccountReload(false);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Reload.SparseAccountReloadKeepsPersistedIdentity
// business: 账户与角色重载 / Sparse Account Reload Keeps Persisted Identity
// preconditions: 独立视图及可控加载回执
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ReloadAccounts
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ReloadAccounts → SimTopologyService::ReloadAccounts → SimTopologyService::PrepareAccountReload → SimTopologyService::AcceptAccountReload
// test_doubles: FakeDiscoveryAccountStore → SimAccountStore（有装配时）
// assertions: 共享场景核对当前/历史视图独立及最终名称；稀疏场景另检查重排行和缺行仍按原订阅识别。重载未建 Binding，Drain 完成
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ReloadAccounts
// coverage_boundary: 真实产品 Provider、后台触发及启动接线
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Reload, SparseAccountReloadKeepsPersistedIdentity)
{
    CheckAccountReload(true);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Reload.SparseAccountsRebindToTheObservedApplications
// business: 账户与角色重载 / Sparse Accounts Rebind To The Observed Applications
// preconditions: 独立视图及可控加载回执
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ReloadAccounts
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ReloadAccounts → SimTopologyService::ReloadAccounts → SimTopologyService::PrepareAccountReload → SimTopologyService::AcceptAccountReload ⇢ 后续输入/回执：SimModule::InvalidateVerifiedCard → SimModule::StopAcceptingAndDrain
// test_doubles: FakeDiscoveryAccountStore → SimAccountStore（有装配时）
// assertions: EXPECT_EQ(store.rows.at(kHistoricalReloadIccid).subscription, SimSubscriptionId {49}) | EXPECT_EQ(store.rows.at(kCurrentReloadIccid).legacyPosition, SimSlotId {1}) | EXPECT_EQ(store.rows.at(kHistoricalReloadIccid).legacyPosition, SimSlotId {0})
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ReloadAccounts
// coverage_boundary: 真实产品 Provider、后台触发及启动接线
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Reload, SparseAccountsRebindToTheObservedApplications)
{
    using namespace SimGuard;
    LiveCardDiscoveryTestFixture fixture;
    const auto &module = fixture.simModule_;
    auto &store = *fixture.simStore_;
    store.simProduceStore_ = [](const SimAccountDiscoveryWritePlan &plan) {
        EXPECT_TRUE(plan.simExistingSubscription_);
        return plan.simExistingSubscription_ ? Stored(*plan.simExistingSubscription_) :
            SimAccountDiscoveryStoreResult {-1, {}, false, true, SimEffectKnowledge::Rejected};
    };
    std::vector<std::string> providerOrder;
    std::vector<SimSessionRef> applications;
    uint64_t generation = 0;
    const auto setPlacement = [&](const std::array<SparseCardPlacement, 2> &placement) {
        for (const auto &session : applications) {
            if (!module->InvalidateVerifiedCard(session)) { return false; }
        }
        applications.clear();
        providerOrder.clear();
        ++generation;
        for (const auto &card : placement) {
            store.simRows_.try_emplace(card.simIccid_, ReloadRow({card.simId}, card.simIccid_, -1, card.simName_));
            providerOrder.emplace_back(card.simIccid_);
            const auto session = module->ObserveVerifiedCard({{card.simSlot_}, "USIM"}, generation, card.simIccid_);
            if (!session) { return false; }
            applications.push_back(*session);
        }
        return true;
    };
    uint64_t readPosition = 0;
    store.simLoad_ = [&](const SimAccountLoadRequest &request) {
        std::vector<SimAccountStorageRow> rows;
        std::vector<SimStoredAccountRoleFragment> roles;
        for (const auto &iccid : providerOrder) {
            const auto &row = store.simRows_.at(iccid);
            rows.push_back(row);
            roles.push_back({row.simSubscription_, false, false, false, false});
        }
        return ReloadImage(request, ++readPosition, std::move(rows), std::move(roles));
    };
    const auto viewFor = [](ReloadView view) {
        return view == ReloadView::Current ? SimAccountReadView::Current : SimAccountReadView::Historical;
    };
    ExerciseSparseCardRebind(setPlacement, [&](ReloadView view) {
        return module->ReloadAccounts(viewFor(view)).simAccounts_.simAcceptedAttempt_;
    }, [&](int id) {
        for (const auto &entry : module->Catalog().Slots()) {
            const auto binding = module->FindBinding(entry.simSlot_);
            if (binding && binding->simSubscription_ == SimSubscriptionId {id}) { return entry.simSlot_.simLegacySlotId_; }
        }
        return -1;
    }, [&](ReloadView view, int id) {
        const auto account = module->ReadAccount({id}, viewFor(view));
        return account ? account->simDisplayName_ : std::u16string {};
    }, true);
    EXPECT_EQ(store.simRows_.size(), 2u);
    EXPECT_EQ(store.simInserts_, 0u);
    EXPECT_EQ(store.simRows_.at(kCurrentReloadIccid).simSubscription_, SimSubscriptionId {41});
    EXPECT_EQ(store.simRows_.at(kHistoricalReloadIccid).simSubscription_, SimSubscriptionId {49});
    EXPECT_EQ(store.simRows_.at(kCurrentReloadIccid).simLegacyPosition_, SimSlotId {1});
    EXPECT_EQ(store.simRows_.at(kHistoricalReloadIccid).simLegacyPosition_, SimSlotId {0});
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Reload.LiveAccountsAndRolesSurviveStaleReload
// business: 账户与角色重载 / Live Accounts And Roles Survive Stale Reload
// preconditions: 独立视图及可控加载回执
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ReloadAccounts
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ReloadAccounts → SimTopologyService::ReloadAccounts → SimTopologyService::PrepareAccountReload → SimTopologyService::AcceptAccountReload ⇢ 后续输入/回执：SimModule::InvalidateVerifiedCard → SimModule::StopAcceptingAndDrain
// test_doubles: FakeDiscoveryAccountStore → SimAccountStore（有装配时）
// assertions: EXPECT_EQ(module->FindBinding({0})->subscription, binding->subscription) | EXPECT_EQ(module->ReadAssignment().lastPrimary, assignment.lastPrimary) | EXPECT_EQ(module->ReadAssignment().defaultData, assignment.defaultData)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ReloadAccounts
// coverage_boundary: 真实产品 Provider、后台触发及启动接线
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Reload, LiveAccountsAndRolesSurviveStaleReload)
{
    using namespace OHOS::Telephony;
    const auto metadata = std::make_shared<FakeAccountMetadataProviderPort>();
    const auto provider = std::make_shared<FakeAssignmentRoleProviderPort>();
    LivePrimaryTestFixture f(PrimaryZeroCatalog(), provider, metadata);
    f.simLive_.simInput_.simRadio_->simPrimaryEndpoint_ = {0};
    auto &module = f.simLive_.simModule_;
    auto first = ReloadRow({40}, kRaw0, 0, u"Stored A");
    auto second = ReloadRow({41}, kRaw1, 1, u"Stored B");
    uint64_t visibleThrough = 5;
    std::vector<SimStoredAccountRoleFragment> roles {{{40}, false, true, false, true},
        {{41}, true, false, true, false}};
    f.simLive_.simStore_->simLoad_ = [&](const auto &request) { return ReloadImage(request, visibleThrough, {first, second}, roles); };
    for (const auto view : {SimAccountReadView::Current, SimAccountReadView::Historical}) {
        const auto loaded = module->ReloadAccounts(view);
        EXPECT_TRUE(loaded.simAdmitted_);
        EXPECT_TRUE(loaded.simAccounts_.simAcceptedAttempt_);
        EXPECT_EQ(loaded.simRoles_, SimRoleReloadDisposition::Accepted);
        EXPECT_EQ(module->ReadAccount({40}, view)->simDisplayName_, u"Stored A");
    }
    EXPECT_FALSE(module->FindBinding({0}));
    EXPECT_FALSE(module->FindBinding({1}));
    f.simLive_.simStore_->simRows_.emplace(kRaw0, first);
    f.simLive_.simStore_->simRows_.emplace(kRaw1, second);
    f.simLive_.simStore_->simProduceStore_ = [](const SimAccountDiscoveryWritePlan &plan) {
        auto stored = Stored({plan.simAccountFields_.simLegacyPosition_.simLegacySlotId_ == 0 ? 40 : 41});
        stored.simPosition_ = SimStorePosition {8, 7};
        return stored;
    };
    const auto sessionA = module->ObserveVerifiedCard({{0}, "USIM"}, 1, kRaw0);
    const auto sessionB = module->ObserveVerifiedCard({{1}, "USIM"}, 1, kRaw1);
    ASSERT_TRUE(sessionA && sessionB);
    const auto binding = module->FindBinding({0});
    ASSERT_TRUE(binding);
    metadata->simRespond_ = [](const auto &) {
        return SimAccountMetadataOutcome {0, true, SimEffectKnowledge::ConfirmedApplied, SimStorePosition {8, 11}};
    };
    unsigned roleReadsDuringWrite = 0;
    provider->simControl_ = [&](const auto &operation) {
        const auto during = module->ReloadAccounts(SimAccountReadView::Current);
        EXPECT_TRUE(during.simAccounts_.simRoleMembershipEligible_);
        EXPECT_EQ(during.simRoles_, SimRoleReloadDisposition::Rejected);
        ++roleReadsDuringWrite;
        const uint64_t committedAt = operation.simRole_ == SimDefaultRole::Voice ? 12 : 13;
        return SimRoleProviderOutcome {0, true, SimRoleProviderEffect::Applied, SimStorePosition {8, committedAt}};
    };
    ASSERT_EQ(module->SetShowName(0, u"New A", {7}), TELEPHONY_ERR_SUCCESS);
    ASSERT_EQ(module->SetPrimarySlotId(0, {7}), TELEPHONY_ERR_SUCCESS);
    ASSERT_EQ(module->SetDefaultCellularDataSlotId(1, {7}), TELEPHONY_ERR_SUCCESS);
    visibleThrough = 8;
    ASSERT_EQ(module->SetDefaultVoiceSlotId(0, {7}), TELEPHONY_ERR_SUCCESS);
    ASSERT_EQ(module->SetDefaultSmsSlotId(1, {7}), TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(roleReadsDuringWrite, 2u);
    const auto assignment = module->ReadAssignment();
    const auto parameters = f.simLive_.simInput_.simParameters_->simValues_;
    ASSERT_EQ(assignment.simLastPrimary_, SimSlotId {0});
    ASSERT_EQ(assignment.simDefaultData_, SimSubscriptionId {41});

    visibleThrough = 10;
    first.simNumber_ = u"200";
    for (const auto view : {SimAccountReadView::Current, SimAccountReadView::Historical}) {
        const auto stale = module->ReloadAccounts(view);
        EXPECT_TRUE(stale.simAccounts_.simAcceptedAttempt_);
        EXPECT_NE(stale.simAccounts_.simConflictedFields_, 0u);
        ASSERT_EQ(stale.simAccounts_.simRows_.count({40}), 1u);
        EXPECT_EQ(stale.simAccounts_.simRows_.at({40}).simUncovered_ & ReloadName, ReloadName);
        EXPECT_EQ(stale.simAccounts_.simRows_.at({40}).simAccepted_ & ReloadNumber, ReloadNumber);
        EXPECT_EQ(stale.simRoles_, SimRoleReloadDisposition::InsufficientCoverage);
        EXPECT_EQ(module->ReadAccount({40}, view)->simDisplayName_, u"New A");
        EXPECT_EQ(module->ReadAccount({40}, view)->simDisplayNumber_, u"200");
    }
    EXPECT_TRUE(module->ReadStoredAccountRoles({40}, SimAccountReadView::Current)->simVoice_);
    visibleThrough = 14;
    first.simName_ = u"Later A";
    roles[0].simVoice_ = true;
    roles[0].simSms_ = false;
    roles[1].simVoice_ = false;
    roles[1].simSms_ = true;
    for (const auto view : {SimAccountReadView::Current, SimAccountReadView::Historical}) {
        const auto fresh = module->ReloadAccounts(view);
        EXPECT_EQ(fresh.simRoles_, SimRoleReloadDisposition::Accepted);
        EXPECT_EQ(module->ReadAccount({40}, view)->simDisplayName_, u"Later A");
        EXPECT_TRUE(module->ReadStoredAccountRoles({40}, view)->simVoice_);
        EXPECT_TRUE(module->ReadStoredAccountRoles({41}, view)->simSms_);
    }
    visibleThrough = 13; // Covers the setters but not the already accepted later image.
    first.simName_ = u"New A";
    EXPECT_EQ(module->ReloadAccounts(SimAccountReadView::Current).simRoles_, SimRoleReloadDisposition::Rejected);
    EXPECT_EQ(module->ReadAccount({40})->simDisplayName_, u"Later A");
    EXPECT_EQ(module->FindBinding({0})->simBindingRevision_, binding->simBindingRevision_);
    EXPECT_EQ(module->FindBinding({0})->simSubscription_, binding->simSubscription_);
    EXPECT_EQ(module->ReadAssignment().simLastPrimary_, assignment.simLastPrimary_);
    EXPECT_EQ(module->ReadAssignment().simDefaultData_, assignment.simDefaultData_);
    EXPECT_EQ(f.simLive_.simInput_.simParameters_->simValues_, parameters);
    EXPECT_TRUE(module->InvalidateVerifiedCard(*sessionA));
    EXPECT_TRUE(module->InvalidateVerifiedCard(*sessionB));
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
    const std::weak_ptr<SimModule> weak = module;
    module.reset();
    EXPECT_TRUE(weak.expired());
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Reload.IndependentViewsValidateCompleteMembershipAndExactRoleIdentity
// business: 账户与角色重载 / Independent Views Validate Complete Membership And Exact Role Identity
// preconditions: 独立视图及可控加载回执
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ReloadAccounts
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ReloadAccounts → SimTopologyService::ReloadAccounts → SimTopologyService::PrepareAccountReload → SimTopologyService::AcceptAccountReload ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
// test_doubles: FakeDiscoveryAccountStore → SimAccountStore（有装配时）
// assertions: EXPECT_FALSE(f.simModule_->ReloadAccounts(SimAccountReadView::Current).accounts.acceptedAttempt) | EXPECT_TRUE(f.simModule_->ReadAccount({40})) | EXPECT_FALSE(f.simModule_->FindBinding({0}))
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ReloadAccounts
// coverage_boundary: 真实产品 Provider、后台触发及启动接线
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Reload, IndependentViewsValidateCompleteMembershipAndExactRoleIdentity)
{
    LiveCardDiscoveryTestFixture f;
    const auto row = ReloadRow({40}, kRaw0, 0, u"Account");
    const std::vector<SimStoredAccountRoleFragment> roles {{{40}, true, true, true, true}};
    f.simStore_->simLoad_ = [&](const auto &request) {
        if (request.simView_ == SimAccountReadView::Current) {
            return SimAccountLoadResult {request, -2, false, true, {row}, roles};
        }
        return ReloadImage(request, 1, {row}, roles);
    };
    const auto current = f.simModule_->ReloadAccounts(SimAccountReadView::Current);
    EXPECT_EQ(current.simLegacyResult_, -2);
    EXPECT_TRUE(current.simLegacyReturn_);
    EXPECT_FALSE(current.simAccounts_.simAcceptedAttempt_);
    EXPECT_FALSE(f.simModule_->ReadAccount({40}));
    EXPECT_EQ(f.simModule_->ReloadAccounts(SimAccountReadView::Historical).simRoles_, SimRoleReloadDisposition::Accepted);
    ASSERT_TRUE(f.simModule_->ReadAccount({40}, SimAccountReadView::Historical));
    f.simStore_->simLoad_ = [&](const auto &request) { return ReloadImage(request, 2, {row}, roles); };
    ASSERT_EQ(f.simModule_->ReloadAccounts(SimAccountReadView::Current).simRoles_, SimRoleReloadDisposition::Accepted);
    f.simStore_->simLoad_ = [&](const auto &request) {
        return ReloadImage(request, 3, {row}, {{{41}, false, false, false, false}});
    };
    EXPECT_EQ(f.simModule_->ReloadAccounts(SimAccountReadView::Current).simRoles_, SimRoleReloadDisposition::Rejected);
    EXPECT_TRUE(f.simModule_->ReadStoredAccountRoles({40}, SimAccountReadView::Current)->simVoice_);
    EXPECT_FALSE(f.simModule_->ReadStoredAccountRoles({41}, SimAccountReadView::Current));
    f.simStore_->simLoad_ = [&](const auto &request) { return ReloadImage(request, 4, {row}, roles, ReloadAllFields, true, false); };
    EXPECT_EQ(f.simModule_->ReloadAccounts(SimAccountReadView::Current).simRoles_, SimRoleReloadDisposition::InsufficientCoverage);
    f.simStore_->simLoad_ = [&](const auto &request) {
        auto image = ReloadImage(request, 5, {row}, roles);
        image.simImage_->simSample_.simView_ = SimAccountReadView::Historical;
        return image;
    };
    EXPECT_FALSE(f.simModule_->ReloadAccounts(SimAccountReadView::Current).simAccounts_.simAcceptedAttempt_);
    EXPECT_TRUE(f.simModule_->ReadAccount({40}));
    EXPECT_FALSE(f.simModule_->FindBinding({0}));
    EXPECT_EQ(f.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Reload.AbsentMembershipRequiresCoverageAndTombstoneRejectsReappearance
// business: 账户与角色重载 / Absent Membership Requires Coverage And Tombstone Rejects Reappearance
// preconditions: 独立视图及可控加载回执
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ReloadAccounts
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ReloadAccounts → SimTopologyService::ReloadAccounts → SimTopologyService::PrepareAccountReload → SimTopologyService::AcceptAccountReload ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
// test_doubles: FakeDiscoveryAccountStore → SimAccountStore（有装配时）
// assertions: EXPECT_TRUE(f.simModule_->ReadAccount({40}, SimAccountReadView::Historical)) | EXPECT_GT(f.simModule_->ReadAccount({40})->fields.simNumber_, original.simNumber_) | EXPECT_FALSE(f.simModule_->FindBinding({0}))
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ReloadAccounts
// coverage_boundary: 真实产品 Provider、后台触发及启动接线
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Reload, AbsentMembershipRequiresCoverageAndTombstoneRejectsReappearance)
{
    LiveCardDiscoveryTestFixture f;
    const auto row = ReloadRow({40}, kRaw0, 0, u"Original");
    const std::vector<SimStoredAccountRoleFragment> roles {{{40}, true, true, true, true}};
    uint64_t visibleThrough = 10;
    bool present = true;
    f.simStore_->simLoad_ = [&](const auto &request) {
        return present ? ReloadImage(request, visibleThrough, {row}, roles) :
            ReloadImage(request, visibleThrough, {}, {});
    };
    ASSERT_EQ(f.simModule_->ReloadAccounts(SimAccountReadView::Current).simRoles_, SimRoleReloadDisposition::Accepted);
    ASSERT_EQ(f.simModule_->ReloadAccounts(SimAccountReadView::Historical).simRoles_, SimRoleReloadDisposition::Accepted);
    present = false;
    visibleThrough = 9;
    EXPECT_EQ(f.simModule_->ReloadAccounts(SimAccountReadView::Current).simRoles_, SimRoleReloadDisposition::Rejected);
    ASSERT_TRUE(f.simModule_->ReadAccount({40}));
    const auto original = f.simModule_->ReadAccount({40})->simFields_;
    visibleThrough = 11;
    EXPECT_EQ(f.simModule_->ReloadAccounts(SimAccountReadView::Current).simRoles_, SimRoleReloadDisposition::Accepted);
    EXPECT_FALSE(f.simModule_->ReadAccount({40}));
    EXPECT_FALSE(f.simModule_->ReadStoredAccountRoles({40}, SimAccountReadView::Current));
    EXPECT_TRUE(f.simModule_->ReadAccount({40}, SimAccountReadView::Historical));
    present = true;
    visibleThrough = 10;
    EXPECT_EQ(f.simModule_->ReloadAccounts(SimAccountReadView::Current).simRoles_, SimRoleReloadDisposition::Rejected);
    EXPECT_FALSE(f.simModule_->ReadAccount({40}));
    visibleThrough = 12;
    EXPECT_EQ(f.simModule_->ReloadAccounts(SimAccountReadView::Current).simRoles_, SimRoleReloadDisposition::Accepted);
    ASSERT_TRUE(f.simModule_->ReadAccount({40}));
    EXPECT_GT(f.simModule_->ReadAccount({40})->simFields_.simNumber_, original.simNumber_);
    EXPECT_FALSE(f.simModule_->FindBinding({0}));
    EXPECT_EQ(f.simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Reload.LaterAttemptAndStopPreventAnInFlightReadFromPublishing
// business: 账户与角色重载 / Later Attempt And Stop Prevent An In Flight Read From Publishing
// preconditions: 独立视图及可控加载回执
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ReloadAccounts
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ReloadAccounts → SimTopologyService::ReloadAccounts → SimTopologyService::PrepareAccountReload → SimTopologyService::AcceptAccountReload ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
// test_doubles: FakeDiscoveryAccountStore → SimAccountStore（有装配时）
// assertions: EXPECT_FALSE(module->ReloadAccounts(SimAccountReadView::Historical).admitted) | EXPECT_EQ(inFlight.get().simRole_s, SimRoleReloadDisposition::Revoked) | EXPECT_TRUE(module->ReadAccount({40}))
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ReloadAccounts
// coverage_boundary: 真实产品 Provider、后台触发及启动接线
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Reload, LaterAttemptAndStopPreventAnInFlightReadFromPublishing)
{
    LiveCardDiscoveryTestFixture f;
    auto &module = f.simModule_;
    std::promise<void> entered, release;
    auto ready = entered.get_future();
    auto resume = release.get_future().share();
    f.simStore_->simLoad_ = [&](const auto &request) {
        if (request.simLoadAttempt_ == 1) { entered.set_value(); resume.wait(); }
        const auto name = request.simLoadAttempt_ == 1 ? u"Old" : u"New";
        return ReloadImage(request, request.simLoadAttempt_, {ReloadRow({40}, kRaw0, 0, name)},
            {{{40}, true, false, false, true}});
    };
    auto old = std::async(std::launch::async, [&] { return module->ReloadAccounts(SimAccountReadView::Current); });
    ready.wait();
    EXPECT_EQ(module->ReloadAccounts(SimAccountReadView::Current).simRoles_, SimRoleReloadDisposition::Accepted);
    release.set_value();
    EXPECT_FALSE(old.get().simAccounts_.simAcceptedAttempt_);
    ASSERT_EQ(module->ReadAccount({40})->simDisplayName_, u"New");

    std::promise<void> enteredStop, releaseStop;
    auto stopReady = enteredStop.get_future();
    auto stopResume = releaseStop.get_future().share();
    f.simStore_->simLoad_ = [&](const auto &request) {
        enteredStop.set_value();
        stopResume.wait();
        return ReloadImage(request, 12, {}, {});
    };
    auto inFlight = std::async(std::launch::async, [&] { return module->ReloadAccounts(SimAccountReadView::Current); });
    stopReady.wait();
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::CallbacksStillInFlight);
    EXPECT_FALSE(module->ReloadAccounts(SimAccountReadView::Historical).simAdmitted_);
    releaseStop.set_value();
    EXPECT_EQ(inFlight.get().simRoles_, SimRoleReloadDisposition::Revoked);
    EXPECT_TRUE(module->ReadAccount({40}));
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Reload.RoleReceiptCanBeReadAgainWithoutReapplying
// business: 账户与角色重载 / Role Receipt Can Be Read Again Without Reapplying
// preconditions: 独立视图及可控加载回执
// level: component_integration
// entry_type: direct_component
// production_entry: SimAccountRoleProtocol::AcceptReloadSet
// production_source: role_assignment/account_role_protocol.h
// call_chain: SimAccountRoleProtocol::AcceptReloadSet
// test_doubles: 无
// assertions: EXPECT_EQ(batch.receipt.load(), SimRoleReloadDisposition::Accepted) | EXPECT_EQ(revoked.receipt.load(), SimRoleReloadDisposition::Revoked) | EXPECT_TRUE(owner.Projection(false).at({40}).sms)
// breakpoints: role_assignment/account_role_protocol.h#SimAccountRoleProtocol::AcceptReloadSet
// coverage_boundary: 独立生产组件规则；完整 SimModule 与真实宿主调用
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Reload, RoleReceiptCanBeReadAgainWithoutReapplying)
{
    SimAccountRoleProtocol owner;
    const SimRoleReloadDelivery batch {{1, 2}, 1, 0, false, SimStorePosition {8, 4},
        {{{40}, false, true, false, true}}};
    owner.AcceptReloadSet(batch);
    ASSERT_EQ(batch.simReceipt_.load(), SimRoleReloadDisposition::Accepted);
    const auto revision = owner.Revision(false);
    owner.AcceptReloadSet(batch);
    EXPECT_EQ(batch.simReceipt_.load(), SimRoleReloadDisposition::Accepted);
    EXPECT_EQ(owner.Revision(false), revision);

    const SimRoleReloadDelivery revoked {{1, 2}, 2, revision, false, SimStorePosition {8, 5}, {}};
    revoked.Revoke();
    owner.AcceptReloadSet(revoked);
    EXPECT_EQ(revoked.simReceipt_.load(), SimRoleReloadDisposition::Revoked);
    EXPECT_EQ(owner.Revision(false), revision);
    EXPECT_TRUE(owner.Projection(false).at({40}).simSms_);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Reload.ReadWhileMetadataWriteIsUnresolved
// business: 账户与角色重载 / Read While Metadata Write Is Unresolved
// preconditions: 独立视图及可控加载回执
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ReloadAccounts
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ReloadAccounts → SimTopologyService::ReloadAccounts → SimTopologyService::PrepareAccountReload → SimTopologyService::AcceptAccountReload ⇢ 后续输入/回执：SimModule::ReconcileAccountMetadata → SimModule::StopAcceptingAndDrain
// test_doubles: FakeDiscoveryAccountStore → SimAccountStore（有装配时）
// assertions: EXPECT_FALSE(module->ReconcileAccountMetadata(operation)) | EXPECT_TRUE(module->ReloadAccounts(SimAccountReadView::Current).accounts.acceptedAttempt) | EXPECT_EQ(metadata->Writes().size(), 1u)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ReloadAccounts
// coverage_boundary: 真实产品 Provider、后台触发及启动接线
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Reload, ReadWhileMetadataWriteIsUnresolved)
{
    const auto metadata = std::make_shared<FakeAccountMetadataProviderPort>();
    const auto provider = std::make_shared<FakeAssignmentRoleProviderPort>();
    LivePrimaryTestFixture f(PrimaryZeroCatalog(), provider, metadata);
    ASSERT_NO_FATAL_FAILURE(f.DiscoverBoth());
    auto &module = f.simLive_.simModule_;
    auto first = ReloadRow({40}, kRaw0, 0, u"Stored");
    auto second = ReloadRow({41}, kRaw1, 1, u"Other");
    f.simLive_.simStore_->simLoad_ = [&](const auto &request) {
        // The discovery port provides no comparable membership evidence in this fixture.
        return ReloadImage(request, 9, {first, second},
            {{{40}, true, false, false, false}, {{41}, false, true, false, false}});
    };
    metadata->simRespond_ = [](const auto &) {
        return SimAccountMetadataOutcome {0, true, SimEffectKnowledge::Unknown};
    };
    const auto before = module->ReadAccount({40})->simDisplayName_;
    (void)module->SetShowName(0, u"Unconfirmed", {7});
    ASSERT_EQ(metadata->Writes().size(), 1u);
    const auto operation = metadata->Writes().front().simOperation_;
    const auto read = module->ReloadAccounts(SimAccountReadView::Current);
    EXPECT_TRUE(read.simAccounts_.simAcceptedAttempt_);
    ASSERT_EQ(read.simAccounts_.simRows_.count({40}), 1u);
    EXPECT_EQ(read.simAccounts_.simRows_.at({40}).simUnresolved_ & ReloadName, ReloadName);
    EXPECT_EQ(module->ReadAccount({40})->simDisplayName_, before);
    EXPECT_EQ(module->ReadAccount({40})->simDisplayNumber_, u"100");

    metadata->simEvidence_ = SimAccountMetadataEvidence {operation,
        {0, true, SimEffectKnowledge::ConfirmedApplied, SimStorePosition {8, 10}}};
    EXPECT_TRUE(module->ReconcileAccountMetadata(operation));
    EXPECT_FALSE(module->ReconcileAccountMetadata(operation));
    EXPECT_TRUE(module->ReloadAccounts(SimAccountReadView::Current).simAccounts_.simAcceptedAttempt_);
    EXPECT_EQ(module->ReadAccount({40})->simDisplayName_, before);
    EXPECT_EQ(metadata->Writes().size(), 1u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2CardComposition.MixedGraphDrainsOriginalOwnersBeforeConflictingRebuild
// business: 卡侧跨操作资源与装配生命周期 / Mixed Graph Drains Original Owners Before Conflicting Rebuild
// preconditions: 受控 Card/Radio/Store 边界的未结请求
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::UnlockPin
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::UnlockPin → SimModule::QueuePinEntry → SimPinUnlockRuntime::Unlock → SimPinUnlockRuntime::UnlockCard ⇢ 后续输入/回执：SimModule::ReloadAccounts → SimModule::StartPrimarySwitch → SimModule::AcceptIccidIoEvidence → SimModule::RefreshIccid
// test_doubles: FakePinIoPort → SimPinIoPort；FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore
// assertions: ASSERT_TRUE(newRecords) | EXPECT_EQ(newRecords->decimal, kRaw0) | EXPECT_EQ(current->ReadAssignment().lastPrimary, SimSlotId {0})
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::UnlockPin
// coverage_boundary: 真实共享硬件、Provider 与重建上层接线
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2CardComposition, MixedGraphDrainsOriginalOwnersBeforeConflictingRebuild)
{
    using Drain = SimModule::DrainResult;
    const auto store = std::make_shared<FakeDiscoveryAccountStore>();
    const auto ef = std::make_shared<FakeEfIoPort>();
    const auto pin = std::make_shared<FakePinIoPort>(SimResourceKey {"pin-domain"});
    const auto pinHost = std::make_shared<RecordingLegacyPinHostPort>();
    const auto number = std::make_shared<FakeMsisdnPlatformPort>("number-domain");
    const auto numberHost = std::make_shared<FakeLegacyNumberHostPort>();
    DedicatedPrimaryTestFixture original(true, ef, [&](SimCoreModulePorts &ports) {
        ports.simAccountStore_ = store;
        ports.simPinIo_ = pin;
        ports.simPinHost_ = pinHost;
        ports.simMsisdn_ = number;
        ports.simNumberHost_ = numberHost;
        ports.simInitialEvidence_ = [](const SimResourceKey &, SimRuntimeEpoch epoch) {
            return SimInitialRecoveryEvidence {epoch, true, true};
        };
    });
    auto &module = original.simModule_;
    const auto primary = module->FindBinding({1});
    const auto efSession = module->ObserveCardApplication({{0}, "USIM"}, 1);
    const auto pinSession = module->ObserveCardApplication({{2}, "USIM"}, 1);
    ASSERT_TRUE(primary && efSession && pinSession);
    ASSERT_TRUE(module->ObservePinLocked(*pinSession));

    store->simStored_ = {-1, {}, false, true, SimEffectKnowledge::Unknown};
    ASSERT_TRUE(module->ObserveVerifiedCard({{3}, "USIM"}, 1, "89000000000000000043"));
    ASSERT_TRUE(store->simLastPlan_);
    const auto originalWrite = *store->simLastPlan_;
    ASSERT_TRUE(module->ReadDiscoveryReceipt(originalWrite.simCall_));
    store->simLoad_ = [&](const auto &request) {
        return ReloadImage(request, 1, {ReloadRow({40}, kRaw0, 0, u"History"),
            ReloadRow({41}, kRaw1, 1, u"Target")}, {});
    };
    EXPECT_TRUE(module->ReloadAccounts(SimAccountReadView::Historical).simAccounts_.simAcceptedAttempt_);
    EXPECT_TRUE(module->ReadAccount({40}, SimAccountReadView::Historical));

    std::optional<uint64_t> primaryFrame;
    original.simInput_.simRadio_->simBeforeSubmitReturn_ = [&] {
        const auto observed = module->ReadCloseReceipt();
        ASSERT_TRUE(observed.simPrimaryFrame_);
        if (primaryFrame) { EXPECT_EQ(observed.simPrimaryFrame_, primaryFrame); }
        primaryFrame = observed.simPrimaryFrame_;
    };
    ASSERT_TRUE(module->StartPrimarySwitch(Command(*primary)));
    ASSERT_TRUE(primaryFrame);
    EXPECT_FALSE(module->ReadCloseReceipt().simPrimaryFrame_);
    ASSERT_EQ(original.simInput_.simRadio_->simHistory_.size(), 2u);
    ASSERT_EQ(module->UnlockPin(2, u"1234", {7}, {29}), 0);
    ASSERT_EQ(module->ReadCloseReceipt().simModuleFrames_.size(), 1u);
    pinHost->RunNext();
    EXPECT_TRUE(module->ReadCloseReceipt().simModuleFrames_.empty());
    ASSERT_EQ(pin->simCommands_.size(), 1u);
    ASSERT_EQ(module->SetShowNumber(1, u"111", {7}, {30}), 0);
    numberHost->RunNext();
    ASSERT_EQ(number->simCommands_.size(), 1u);
    ASSERT_TRUE(module->LoadIccid(*efSession));
    ASSERT_TRUE(module->AcceptIccidIoEvidence(ef->Reply(0, kIccidMetadata)));
    ASSERT_EQ(ef->simCommands_.size(), 2u);
    const auto oldEf = ef->Reply(1, kFirstRawIccid);
    const auto oldPin = pin->Reply(0, SimPinReplyStatus::Unlocked, 3);
    const auto oldNumber = number->Applied(0);
    const auto inFlight = module->ReadCloseReceipt();
    EXPECT_EQ(inFlight.simEpoch_, module->Epoch());
    EXPECT_FALSE(inFlight.simSealed_);
    ASSERT_EQ(inFlight.simRadio_.simDevice_.size(), 1u);
    ASSERT_EQ(inFlight.simAssignment_.simPrimary_.size(), 1u);
    const auto &check = original.simInput_.simRadio_->simHistory_.front().first;
    EXPECT_EQ(inFlight.simRadio_.simDevice_.front().simLease_.simHolder_, check.simStep_);
    EXPECT_EQ(inFlight.simRadio_.simDevice_.front().simMembers_, check.simRoundMembers_);
    EXPECT_EQ(inFlight.simRadio_.simDevice_.front().simTransmissions_.size(), 2u);
    EXPECT_EQ(inFlight.simAssignment_.simPrimary_.front().simOriginalCheck_, check.simStep_);
    EXPECT_TRUE(inFlight.simAssignment_.simPrimary_.front().simProtocolDeadline_);
    ASSERT_EQ(inFlight.simCard_.size(), 3u);
    for (const auto &ticket : {oldEf.simTicket_, oldPin.simTicket_, oldNumber.simTicket_}) {
        EXPECT_TRUE(std::any_of(inFlight.simCard_.begin(), inFlight.simCard_.end(), [&](const auto &entry) {
            return entry.simOriginal_ == ticket && entry.simResources_.size() == 1 && !entry.simBusinessResultOffered_;
        }));
    }
    ASSERT_TRUE(module->RefreshIccid(*efSession));
    ASSERT_TRUE(module->ObserveCardApplication({{2}, "USIM"}, 2));
    ASSERT_TRUE(module->ObserveCardApplication({{3}, "USIM"}, 2));

    ModuleTestPorts successor;
    successor.simRadio_->simRequiresDevice_ = false;
    successor.simRadio_->simPrimaryEndpoint_ = {1};
    successor.simRadio_->simRouting_ = original.simInput_.simRadio_->simRouting_;
    successor.simRadio_->simRouting_->simTargetMember_ = 100;
    successor.simRadio_->simRouting_->simMembers_[0].simCapability_->simModemId_ = 1;
    successor.simRadio_->simRouting_->simMembers_[1].simCapability_->simModemId_ = 0;
    auto nextEf = std::make_shared<FakeEfIoPort>();
    const auto createSuccessor = [&] {
        auto ports = successor.Ports();
        ports.simPrimaryHost_ = std::make_shared<RecordingLegacyPrimaryHostPort>();
        ports.simPrimaryWait_ = std::make_shared<FakeLegacyPrimaryWaitPort>();
        ports.simEfIo_ = nextEf;
        ports.simInitialEvidence_ = [&](const SimResourceKey &, SimRuntimeEpoch epoch) {
            const bool ended = module->StopAcceptingAndDrain() == Drain::Drained;
            return SimInitialRecoveryEvidence {epoch, ended, ended};
        };
        return CreateCoreSimModule(
            std::move(ports), original.simInput_.simCatalog_, successor.simAccounts_);
    };
    original.simInput_.simDispatch_->simDefer_ = true;
    EXPECT_EQ(module->StopAcceptingAndDrain(), Drain::CallbacksStillInFlight);
    EXPECT_TRUE(std::holds_alternative<SimModuleInitFailure>(createSuccessor()));
    ASSERT_TRUE(module->AcceptRadioDeviceResult(original.ReplyAt(0)));
    ASSERT_TRUE(module->AcceptRadioDeviceResult(original.ReplyAt(1)));
    original.simInput_.simDispatch_->RunOwnerTasks();
    EXPECT_EQ(module->StopAcceptingAndDrain(), Drain::DeviceEffectsUnresolved);
    EXPECT_FALSE(module->LoadIccid(*efSession));
    EXPECT_FALSE(module->ReloadAccounts(SimAccountReadView::Historical).simAdmitted_);
    EXPECT_FALSE(module->ObserveCardApplication({{2}, "USIM"}, 3));

    ASSERT_TRUE(module->AcceptIccidIoEvidence(oldEf));
    EXPECT_FALSE(module->AcceptIccidIoEvidence(oldEf));
    ASSERT_TRUE(module->AcceptPinIoEvidence(oldPin));
    ASSERT_EQ(pinHost->simResults_.size(), 1u);
    EXPECT_NE(pinHost->simResults_[0].simStatus_, 0);
    ASSERT_TRUE(module->AcceptMsisdnEvidence(oldNumber));
    ASSERT_EQ(numberHost->simWrites_.size(), 1u);
    EXPECT_EQ(numberHost->simWrites_[0].first, 30u);
    EXPECT_EQ(numberHost->simWrites_[0].second, OHOS::Telephony::TELEPHONY_ERR_DATABASE_WRITE_FAIL);
    EXPECT_EQ(module->StopAcceptingAndDrain(), Drain::DeviceEffectsUnresolved);
    ASSERT_TRUE(module->AcceptRadioProtocolRoundRecovery(original.VerifyAbortedRound()));
    const auto ownerPending = module->ReadCloseReceipt();
    EXPECT_TRUE(ownerPending.simSealed_);
    EXPECT_TRUE(ownerPending.simRadio_.simDevice_.empty());
    ASSERT_EQ(ownerPending.simRadio_.simOwner_.size(), 1u);
    EXPECT_EQ(ownerPending.simRadio_.simOwner_.front().simOriginal_, check.simStep_);
    EXPECT_EQ(ownerPending.simRadio_.simOwner_.front().simProtocolSession_, check.simProtocolSession_);
    EXPECT_FALSE(ownerPending.simRadio_.simOwner_.front().simMember_);
    EXPECT_EQ(module->StopAcceptingAndDrain(), Drain::CallbacksStillInFlight);
    original.simInput_.simDispatch_->RunOwnerTasks();
    EXPECT_EQ(module->StopAcceptingAndDrain(), Drain::BusinessEffectsUnresolved);
    const auto storePending = module->ReadCloseReceipt();
    ASSERT_EQ(storePending.simDiscoveries_.size(), 1u);
    EXPECT_EQ(storePending.simDiscoveries_.front().simCall_, originalWrite.simCall_);
    EXPECT_TRUE(storePending.simRadio_.simOwner_.empty());
    EXPECT_TRUE(storePending.simCard_.empty());
    ASSERT_EQ(storePending.simAssignment_.simDiscoveryRoles_.size(), 1u);
    EXPECT_EQ(storePending.simAssignment_.simDiscoveryRoles_.front().simDiscoveryCall_,
        originalWrite.simCall_);
    EXPECT_TRUE(std::holds_alternative<SimModuleInitFailure>(createSuccessor()));

    store->ProveApplied(originalWrite, {43});
    ASSERT_TRUE(module->ReconcileDiscovery(originalWrite.simCall_));
    EXPECT_FALSE(module->FindBinding({3}));
    ASSERT_EQ(module->StopAcceptingAndDrain(), Drain::Drained);
    const auto drained = module->ReadCloseReceipt();
    EXPECT_TRUE(drained.simDrained_);
    EXPECT_EQ(drained.simEpoch_, inFlight.simEpoch_);
    EXPECT_TRUE(drained.simDiscoveries_.empty());
    EXPECT_TRUE(drained.simAssignment_.simDiscoveryRoles_.empty());
    EXPECT_EQ(original.simInput_.simCompletion_->simResults_.size(), 1u);

    auto created = createSuccessor();
    ASSERT_TRUE(std::holds_alternative<SimCoreModuleHandle>(created));
    auto current = std::get<SimCoreModuleHandle>(std::move(created));
    ASSERT_NE(current->Epoch(), module->Epoch());
    const auto nextBinding = current->FindBinding({0});
    const auto nextSession = current->ObserveCardApplication({{0}, "USIM"}, 1);
    ASSERT_TRUE(nextBinding && nextSession);
    ASSERT_TRUE(current->StartPrimarySwitch(Command(*nextBinding)));
    ASSERT_EQ(successor.simRadio_->simHistory_.size(), 2u);
    ASSERT_TRUE(current->LoadIccid(*nextSession));
    ASSERT_TRUE(current->AcceptIccidIoEvidence(nextEf->Reply(0, kIccidMetadata)));
    const auto assignmentBeforeOldEvidence = current->ReadAssignment();
    EXPECT_FALSE(current->AcceptRadioDeviceResult(original.ReplyAt(1)));
    EXPECT_FALSE(current->AcceptRadioProtocolRoundRecovery(original.VerifyAbortedRound()));
    EXPECT_FALSE(current->AcceptIccidIoEvidence(oldEf));
    EXPECT_FALSE(current->ReadIccidRecords(*nextSession));
    EXPECT_EQ(current->ReadPrimaryResourceState(), SimResourceState::InFlight);
    EXPECT_EQ(current->ReadAssignment().simLastPrimary_, assignmentBeforeOldEvidence.simLastPrimary_);
    EXPECT_EQ(current->ReadAssignment().simLastData_, assignmentBeforeOldEvidence.simLastData_);
    ASSERT_TRUE(current->AcceptIccidIoEvidence(nextEf->Reply(1, "980000000000000000F0")));
    const auto newRecords = current->ReadIccidRecords(*nextSession);
    ASSERT_TRUE(newRecords);
    EXPECT_EQ(newRecords->simDecimal_, kRaw0);
    for (size_t index = 0; index < 6; ++index) {
        ASSERT_LT(index, successor.simRadio_->simHistory_.size());
        const auto [request, token] = successor.simRadio_->simHistory_[index];
        ASSERT_TRUE(current->AcceptRadioDeviceResult({token,
            {request.simStep_, request.simTarget_, request.simExpectedBinding_,
                request.simProtocolSession_, request.simPhase_, request.simPhase_ == 2,
                SimEffectKnowledge::ConfirmedApplied, 0}, true, true, false,
            static_cast<int32_t>(token)}));
    }
    EXPECT_EQ(current->ReadAssignment().simLastPrimary_, SimSlotId {0});
    EXPECT_EQ(current->StopAcceptingAndDrain(), Drain::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Data.ManagerRoleKeepsOriginalUnsettledParameterAcrossStop
// business: Internal Manager role validation and unsettled Data parameter evidence
// preconditions: Confirmed sparse accounts, inactive second card, and a failed startup parameter read
// level: object_graph_integration
// entry_type: formal_host_entry
// production_entry: SimModule::SetManagerDefaultRole
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::SetManagerDefaultRole → SimAssignmentService::SetDefaultRole ⇢ SimModule::ReconcileDataParameter
// test_doubles: Assignment parameter and role Provider ports, platform notifications and Radio
// assertions: Data accepts inactive account, Voice/SMS reject it, no publication for unsettled I/O, exact ticket drains
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::SetManagerDefaultRole | infrastructure/assembly/sim_module_factory.cpp#SimModule::ReconcileDataParameter
// coverage_boundary: Target role Owner and original parameter evidence; CMI boundary covered by separate replacement test
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Data, ManagerRoleKeepsOriginalUnsettledParameterAcrossStop)
{
    using namespace OHOS::Telephony;
    ModuleTestPorts input;
    auto host = std::make_shared<RecordingLegacyPrimaryHostPort>();
    auto provider = std::make_shared<FakeAssignmentRoleProviderPort>();
    auto ports = input.Ports(provider);
    ports.simPrimaryHost_ = host;
    ports.simManagerRolePreferences_ = SimManagerRolePreferences {{SimSubscriptionId {40}}, {SimSubscriptionId {41}}};
    auto accounts = input.simAccounts_;
    accounts.back().simAccount_.simCurrent_->simActive_ = false;
    auto &parameters = *input.simParameters_;
    parameters.simReadResult_ = [](const auto &key, std::string &output) {
        EXPECT_EQ(key, kData);
        output.clear();
        return SimAssignmentParameterResult {-1, true};
    };
    auto created = CreateCoreSimModule(std::move(ports), input.simCatalog_, accounts);
    ASSERT_TRUE(std::holds_alternative<SimCoreModuleHandle>(created));
    const auto &module = std::get<SimCoreModuleHandle>(created);
    EXPECT_EQ(module->GetManagerDefaultRoleSlot(SimDefaultRole::Data), 0);
    EXPECT_EQ(module->GetManagerDefaultRoleSlot(SimDefaultRole::Voice), 0);
    EXPECT_EQ(module->GetManagerDefaultRoleSlot(SimDefaultRole::Sms), 0);
    EXPECT_EQ(module->SetManagerDefaultRole(SimDefaultRole::Voice, 1), CORE_SERVICE_SIM_CARD_IS_NOT_ACTIVE);
    EXPECT_EQ(module->SetManagerDefaultRole(SimDefaultRole::Sms, 1), CORE_SERVICE_SIM_CARD_IS_NOT_ACTIVE);
    EXPECT_TRUE(provider->simWrites_.empty());
    EXPECT_TRUE(host->simCalls_.empty());

    parameters.simWriteResult_ = [](const auto &) { return SimAssignmentParameterResult {-9, false}; };
    EXPECT_EQ(module->SetManagerDefaultRole(SimDefaultRole::Data, 1), TELEPHONY_ERR_FAIL);
    EXPECT_EQ(module->GetManagerDefaultRoleSlot(SimDefaultRole::Data), 0);
    EXPECT_EQ(parameters.simOriginals_.size(), 1u);
    EXPECT_TRUE(input.simOutput_->simEvents_.empty());
    EXPECT_EQ(host->simAccountsChanged_, 0u);
    const auto receipt = module->ReadDataParameterReceipt();
    ASSERT_TRUE(receipt);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::BusinessEffectsUnresolved);
    auto foreign = receipt->simOperation_;
    ++foreign.simOriginal_.simAttempt_;
    EXPECT_FALSE(module->ReconcileDataParameter(foreign));
    parameters.simEvidence_ = SimTrackedParameterEvidence {
        receipt->simOperation_, {{-9, true}, SimEffectKnowledge::ConfirmedNotApplied}};
    EXPECT_TRUE(module->ReconcileDataParameter(receipt->simOperation_));
    EXPECT_FALSE(module->ReconcileDataParameter(receipt->simOperation_));
    EXPECT_TRUE(input.simOutput_->simEvents_.empty());
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}
// SIM_TEST_FLOW_BEGIN
// id: AF2VoiceSms.ManagerReloadUsesCurrentProviderRoleColumns
// business: Apply covered Provider role columns to Manager reads without persisting SMS fallback
// preconditions: Active sparse accounts, certified current snapshots, and an independent Voice/SMS Provider
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ReloadAccounts
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ReloadAccounts → SimTopologyService::ReloadAccounts → SimAssignmentService::AcceptReloadedRoleProjectionSet
// test_doubles: Provider role transactions and correlated account loads
// assertions: Actual writes populate the input row flags; covered reload imports each role, and cleared SMS only falls back at read
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ReloadAccounts | role_assignment/assignment_service.cpp#SimAssignmentService::AcceptReloadedRoleProjectionSet
// coverage_boundary: Production in-place current reload with controlled Provider transport
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2VoiceSms, ManagerReloadUsesCurrentProviderRoleColumns)
{
    ModuleTestPorts input;
    auto store = std::make_shared<FakeDiscoveryAccountStore>();
    input.simAccountStore_ = store;
    auto host = std::make_shared<RecordingLegacyPrimaryHostPort>();
    auto provider = std::make_shared<FakeAssignmentRoleProviderPort>();
    auto ports = input.Ports(provider);
    ports.simPrimaryHost_ = host;
    ports.simManagerRolePreferences_ = SimManagerRolePreferences {};
    auto accounts = input.simAccounts_;
    for (auto &account : accounts) {
        account.simStored_.simPosition_ = SimStorePosition {8, 1};
        account.simAccount_.simCurrent_->simLegacyPosition_ = account.simApplication_.simSlot_;
    }
    auto built = CreateCoreSimModule(std::move(ports), input.simCatalog_, accounts);
    ASSERT_TRUE(std::holds_alternative<SimCoreModuleHandle>(built));
    const auto &module = std::get<SimCoreModuleHandle>(built);
    EXPECT_EQ(module->GetManagerDefaultRoleSlot(SimDefaultRole::Voice), -1);
    EXPECT_EQ(module->GetManagerDefaultRoleSlot(SimDefaultRole::Sms), 0);
    uint64_t position = 1;
    bool active = true;
    provider->simControl_ = [&](const auto &) {
        return SimRoleProviderOutcome {0, true, SimRoleProviderEffect::Applied, SimStorePosition {8, ++position}};
    };
    // Reload reads both role columns from the same certified snapshot of the Provider's retained rows.
    store->simLoad_ = [&](const auto &request) {
        return ReloadImage(request, position,
            {{{40}, kRaw0, SimSlotId {0}, u"A", u"", active, {}, {}},
             {{41}, kRaw1, SimSlotId {1}, u"B", u"", active, {}, {}}},
            {{{40}, provider->simPersisted_[SimDefaultRole::Voice] == 40,
                    provider->simPersisted_[SimDefaultRole::Sms] == 40, false, false},
             {{41}, provider->simPersisted_[SimDefaultRole::Voice] == 41,
                    provider->simPersisted_[SimDefaultRole::Sms] == 41, false, false}});
    };
    ASSERT_EQ(module->SetManagerDefaultRole(SimDefaultRole::Voice, 0), 0);
    ASSERT_EQ(module->SetManagerDefaultRole(SimDefaultRole::Sms, 1), 0);
    // A later external Provider selection proves that the in-place load changes the Manager read.
    provider->simPersisted_[SimDefaultRole::Voice] = 41;
    ++position;
    ASSERT_EQ(module->ReloadAccounts(SimAccountReadView::Current).simRoles_, SimRoleReloadDisposition::Accepted);
    EXPECT_EQ(module->GetManagerDefaultRoleSlot(SimDefaultRole::Voice), 1);
    EXPECT_EQ(module->GetManagerDefaultRoleSlot(SimDefaultRole::Sms), 1);
    ASSERT_EQ(module->SetManagerDefaultRole(SimDefaultRole::Voice, -1), 0);
    ASSERT_EQ(module->SetManagerDefaultRole(SimDefaultRole::Sms, -1), 0);
    ASSERT_EQ(module->ReloadAccounts(SimAccountReadView::Current).simRoles_, SimRoleReloadDisposition::Accepted);
    EXPECT_EQ(module->GetManagerDefaultRoleSlot(SimDefaultRole::Voice), -1);
    EXPECT_EQ(module->GetManagerDefaultRoleSlot(SimDefaultRole::Sms), 0);
    EXPECT_FALSE(module->ReadStoredAccountRoles({40}, SimAccountReadView::Current)->simSms_);
    active = false;
    ++position;
    ASSERT_EQ(module->ReloadAccounts(SimAccountReadView::Current).simRoles_, SimRoleReloadDisposition::Accepted);
    EXPECT_EQ(module->GetManagerDefaultRoleSlot(SimDefaultRole::Sms), -1);
    EXPECT_EQ(provider->simWrites_.size(), 4u);
    EXPECT_EQ(input.simOutput_->simRoleChanges_.size(), 4u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// Multi-card evolution: the production object graph from CreateCoreSimModule carries more endpoints, sparse slots
// and SIM IDs, eUICC-capable endpoints, and separate configured, active and capacity facts. Only external ports
// (store, parameters, Radio platform, scheduler, host caller policy) are replaced. No case writes an active state
// in place of an activation flow; activation capacity is read through the Device admission only.
namespace {
/**
 * @brief Builds one logical-endpoint catalog for multi-card cases.
 *
 * Each endpoint maps to a Radio domain by its slot value, so a slot keeps the same
 * descriptor whatever its catalog position. The configured measure is supplied
 * separately so that cases can prove it bounds nothing.
 *
 * @param[in] slots Sparse logical slot identifiers, in catalog order.
 * @param[in] kinds Endpoint kind for each slot; must have the same length as @p slots.
 * @param[in] configured Value supplied as the Legacy configured measure.
 * @param[in] domains Number of shared Radio domains (modem stacks); must be positive.
 * @return Immutable catalog shared with the module under test.
 */
std::shared_ptr<SimSlotCatalog> MakeEvolutionCatalog(const std::vector<int32_t> &slots,
    const std::vector<SimEndpointKind> &kinds, uint32_t configured, uint32_t domains)
{
    std::vector<SimSlotDescriptor> descriptors;
    for (size_t index = 0; index < slots.size(); ++index) {
        const auto domain = static_cast<int32_t>(static_cast<uint32_t>(slots[index]) % domains);
        descriptors.push_back({{slots[index]}, kinds[index], domain, SimRadioDomainId {"m" + std::to_string(domain)},
            SimVisibilityClass::Ordinary, false});
    }
    const auto count = static_cast<uint32_t>(slots.size());
    return std::make_shared<SimSlotCatalog>(std::move(descriptors),
        SimLegacyCapacityMeasures {configured, count, count, count, domains});
}

/**
 * @brief Builds a synthetic 19-digit ICCID that differs only in its last two digits.
 * @param[in] index Distinguishing value in [0, 99].
 * @return Decimal ICCID text accepted by the discovery path.
 */
std::string EvolutionIccid(int32_t index)
{
    std::string digits = std::to_string(index);
    if (digits.size() < 2) {
        digits.insert(0, 1, '0');
    }
    return "89000000000000000" + digits;
}

/**
 * @brief Assembles a live module and discovers cards through SimModule::ObserveVerifiedCard.
 *
 * The fake account store returns the sparse SIM ID registered for each ICCID, so
 * cases can check that no dense identity is derived from slot order. The Manager
 * role preference port is wired with no startup preference so CMI-style role
 * entries are reachable. Tests must call StopAcceptingAndDrain before the driver
 * is destroyed.
 */
struct MultiCardDiscoveryTestDriver {
    ModuleTestPorts simInput_;
    std::shared_ptr<FakeDiscoveryAccountStore> simStore_ = std::make_shared<FakeDiscoveryAccountStore>();
    std::shared_ptr<FakeAssignmentRoleProviderPort> simProvider_ = std::make_shared<FakeAssignmentRoleProviderPort>();
    std::shared_ptr<RecordingLegacyPrimaryHostPort> simHost_ = std::make_shared<RecordingLegacyPrimaryHostPort>();
    std::shared_ptr<std::map<std::string, int32_t>> simIdsByIccid_ = std::make_shared<std::map<std::string, int32_t>>();
    SimCoreModuleHandle simModule_;

    /**
     * @brief Creates the live module and registers default slot-derived ICCIDs.
     * @param[in] catalog Endpoint catalog under test.
     * @param[in] idsBySlot Sparse SIM ID for the default ICCID of each slot.
     * @param[in] seeded Startup-confirmed accounts seeded through the factory.
     * @param[in] adjustPorts Optional hook that installs further host ports before creation.
     */
    MultiCardDiscoveryTestDriver(std::shared_ptr<SimSlotCatalog> catalog, const std::map<int32_t, int32_t> &idsBySlot,
        const std::vector<SimConfirmedSlotAccount> &seeded = {},
        const std::function<void(SimCoreModulePorts &)> &adjustPorts = {})
    {
        for (const auto &[slot, id] : idsBySlot) {
            simIdsByIccid_->insert_or_assign(EvolutionIccid(slot), id);
        }
        simStore_->simPersistRows_ = true;
        simStore_->simProduceStore_ = [ids = simIdsByIccid_](const SimAccountDiscoveryWritePlan &plan) {
            const auto found = ids->find(plan.simAccountFields_.simIccid_);
            return found == ids->end() ? SimAccountDiscoveryStoreResult {-1, std::nullopt, false, true,
                SimEffectKnowledge::Rejected} : Stored({found->second});
        };
        simInput_.simCatalog_ = std::move(catalog);
        simInput_.simAccountStore_ = simStore_;
        auto ports = simInput_.Ports(simProvider_);
        ports.simPrimaryHost_ = simHost_;
        ports.simManagerRolePreferences_ = SimManagerRolePreferences {};
        if (adjustPorts) {
            adjustPorts(ports);
        }
        auto created = CreateCoreSimModule(std::move(ports), simInput_.simCatalog_, seeded);
        if (std::holds_alternative<SimCoreModuleHandle>(created)) {
            simModule_ = std::get<SimCoreModuleHandle>(std::move(created));
        }
    }
    /**
     * @brief Publishes one verified USIM application.
     * @param[in] slot Logical slot of the card.
     * @param[in] generation Card session generation.
     * @param[in] iccid ICCID text; empty selects the slot-derived default.
     * @return Whether the module accepted the observation.
     */
    bool Discover(int32_t slot, uint64_t generation = 1, const std::string &iccid = {})
    {
        return simModule_->ObserveVerifiedCard({{slot}, "USIM"}, generation,
            iccid.empty() ? EvolutionIccid(slot) : iccid).has_value();
    }
    /** @return The production module under test; empty when creation failed. */
    const SimCoreModuleHandle &Module() const { return simModule_; }
};

/**
 * @brief Compares two optional bindings field by field.
 * @param[in] left First binding, or no binding.
 * @param[in] right Second binding, or no binding.
 * @return Whether both are absent or carry the same subscription, slot and revision.
 */
bool SameBinding(const std::optional<SimBindingRef> &left, const std::optional<SimBindingRef> &right)
{
    if (!left || !right) {
        return !left && !right;
    }
    return left->simSubscription_ == right->simSubscription_ && left->simSlot_ == right->simSlot_ &&
        left->simBindingRevision_ == right->simBindingRevision_;
}

/** @brief Binding and role outcome compared between equivalent multi-card topologies. */
struct MultiCardRoleTestRecord {
    std::map<int32_t, int32_t> simSubscriptionsBySlot_;
    std::optional<SimSubscriptionId> simVoice_;
    std::optional<SimSubscriptionId> simSms_;
    std::optional<SimSlotId> simData_;
    std::optional<SimSlotId> simPrimary_;
    /**
     * @brief Compares two outcomes.
     * @param[in] other Outcome of another topology.
     * @return Whether bindings and every role agree.
     */
    bool operator==(const MultiCardRoleTestRecord &other) const
    {
        return simSubscriptionsBySlot_ == other.simSubscriptionsBySlot_ && simVoice_ == other.simVoice_ &&
            simSms_ == other.simSms_ && simData_ == other.simData_ && simPrimary_ == other.simPrimary_;
    }
};

/**
 * @brief Runs discovery and role selection for a four-endpoint topology and returns its outcome.
 * @param[in] catalogOrder Slot order used to build the catalog.
 * @param[in] discoveryOrder Order in which cards are published.
 * @param[in] unrelatedSlot Optional slot whose card is published after roles were chosen.
 * @return Bindings and role projection observed after the scenario.
 */
MultiCardRoleTestRecord RunFourEndpointRoleScenario(const std::vector<int32_t> &catalogOrder,
    const std::vector<int32_t> &discoveryOrder, std::optional<int32_t> unrelatedSlot)
{
    MultiCardDiscoveryTestDriver driver(MakeEvolutionCatalog(catalogOrder,
        std::vector<SimEndpointKind>(catalogOrder.size(), SimEndpointKind::Physical), 4, 2),
        {{0, 40}, {1, 41}, {2, 57}, {3, 93}});
    const auto &module = driver.Module();
    if (!module) {
        ADD_FAILURE() << "module creation failed";
        return {};
    }
    for (const auto slot : discoveryOrder) {
        EXPECT_TRUE(driver.Discover(slot)) << "slot " << slot;
    }
    EXPECT_EQ(module->SetDefaultVoiceSlotId(3, {7}), 0);
    EXPECT_EQ(module->SetDefaultSmsSlotId(1, {7}), 0);
    EXPECT_EQ(module->SetDefaultCellularDataSlotId(3, {7}), 0);
    driver.simInput_.simRadio_->simPrimaryEndpoint_ = {3};
    EXPECT_EQ(module->SetPrimarySlotId(3, {7}), OHOS::Telephony::TELEPHONY_ERR_SUCCESS);
    if (unrelatedSlot) {
        EXPECT_TRUE(driver.Discover(*unrelatedSlot));
    }
    MultiCardRoleTestRecord snapshot;
    for (const auto slot : catalogOrder) {
        if (const auto binding = module->FindBinding({slot})) {
            snapshot.simSubscriptionsBySlot_[slot] = binding->simSubscription_.simLegacySimId_;
        }
    }
    const auto view = module->ReadAssignment();
    snapshot.simVoice_ = view.simDefaultVoice_;
    snapshot.simSms_ = view.simDefaultSms_;
    snapshot.simData_ = view.simLastData_;
    snapshot.simPrimary_ = view.simLastPrimary_;
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
    return snapshot;
}

/**
 * @brief Four seeded accounts on endpoints that share fewer modem stacks.
 *
 * The Radio fake exposes one protocol member per modem stack, so the size of a
 * CHECK/UPDATE/COMPLETE round is set by device routing, not by the SIM count.
 * Callers must finish or expire the original waiter before teardown.
 */
struct SharedModemPrimaryTestFixture {
    ModuleTestPorts simInput_;
    std::shared_ptr<RecordingLegacyPrimaryHostPort> simHost_ = std::make_shared<RecordingLegacyPrimaryHostPort>();
    std::shared_ptr<FakeLegacyPrimaryWaitPort> simWait_ = std::make_shared<FakeLegacyPrimaryWaitPort>();
    std::shared_ptr<FakeAssignmentRoleProviderPort> simRoles_ = std::make_shared<FakeAssignmentRoleProviderPort>();
    SimCoreModuleHandle simModule_;

    /**
     * @brief Assembles the module with one protocol member per modem stack.
     * @param[in] modemStacks Number of modem stacks reported by the Radio fake; at least two.
     */
    explicit SharedModemPrimaryTestFixture(uint32_t modemStacks)
    {
        std::vector<SimRadioProtocolMember> members;
        for (uint32_t modem = 0; modem < modemStacks; ++modem) {
            members.push_back({100 * (modem + 1), {static_cast<int32_t>(modem)}, 7,
                SimRadioProtocolCapability {static_cast<int32_t>(modem), static_cast<int32_t>(0x11 * (modem + 1))}});
        }
        simInput_.simRadio_->simRequiresDevice_ = false;
        simInput_.simRadio_->simRouting_ = SimPrimaryProtocolRouting {200, members};
        simInput_.simRadio_->simPrimaryEndpoint_ = {0};
        simWait_->simExpectedBudget_ = 60000;
        simInput_.simCatalog_ = MakeEvolutionCatalog({0, 1, 2, 3},
            std::vector<SimEndpointKind>(4, SimEndpointKind::Physical), 4, modemStacks);
        auto ports = simInput_.Ports(simRoles_);
        ports.simPrimaryHost_ = simHost_;
        ports.simPrimaryWait_ = simWait_;
        const std::vector<SimConfirmedSlotAccount> accounts {
            {{{0}, "USIM"}, 1, Account({40}, kRaw0), Stored({40})},
            {{{1}, "USIM"}, 1, Account({41}, kRaw1), Stored({41})},
            {{{2}, "USIM"}, 1, Account({57}, EvolutionIccid(2)), Stored({57})},
            {{{3}, "USIM"}, 1, Account({93}, EvolutionIccid(3)), Stored({93})}};
        simModule_ = std::get<SimCoreModuleHandle>(
            CreateCoreSimModule(std::move(ports), simInput_.simCatalog_, accounts));
    }
    /**
     * @brief Builds a positive device result for one captured command.
     * @param[in] index Position in the Radio fake history.
     * @return Result carrying the original token, step and protocol session.
     */
    SimRadioDeviceResult ReplyAt(size_t index) const
    {
        const auto &[request, token] = simInput_.simRadio_->simHistory_.at(index);
        return {token, {request.simStep_, request.simTarget_, request.simExpectedBinding_, request.simProtocolSession_,
            request.simPhase_, request.simPhase_ == 2, SimEffectKnowledge::ConfirmedApplied, 0}, true, true, false,
            static_cast<int32_t>(token)};
    }
};

/**
 * @brief Declares a host activation capability with one shared limit and one Port per eUICC-capable endpoint.
 * @param[in] physical Physical endpoint slots.
 * @param[in] euicc eUICC-capable endpoint slots; Port i of "euicc-a" serves the i-th one.
 * @param[in] units Units of the shared "active" pool.
 * @return Capability installed through SimCoreModulePorts.
 */
SimActivationCapability ModuleActivationCapability(const std::vector<int32_t> &physical,
    const std::vector<int32_t> &euicc, uint32_t units)
{
    SimActivationCapability capability {{{{"active"}, SimActivationPoolKind::ACTIVE_SUBSCRIPTIONS, units}}, {}, {}};
    for (const auto slot : physical) {
        capability.simEndpoints_.push_back({{slot}, {{"active"}}, false});
    }
    for (size_t index = 0; index < euicc.size(); ++index) {
        const SimCapacityPoolKey port {"port-" + std::to_string(index)};
        capability.simPools_.push_back({port, SimActivationPoolKind::EUICC_PORT, 1});
        capability.simEndpoints_.push_back({{euicc[index]}, {{"active"}}, true});
        capability.simPorts_.push_back({"euicc-a", static_cast<int32_t>(index), 7, {{euicc[index]}}, {port}});
    }
    return capability;
}
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: MultiCardEvolution.FourEndpointsCarryFourConcurrentActiveAccountsAndRoles
// business: 多卡演进 / Four Endpoints Carry Four Concurrent Active Accounts And Roles
// preconditions: 四个物理端点、稀疏 SIM ID 40/41/57/93，四张卡依次发现
// level: object_graph_integration
// entry_type: host_factory
// production_entry: CreateCoreSimModule
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: CreateCoreSimModule ⇢ 后续输入/回执：SimModule::ObserveVerifiedCard → SimModule::SetDefaultVoiceSlotId → SimModule::SetPrimarySlotId → SimModule::StopAcceptingAndDrain
// test_doubles: FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentRoleProviderPort / FakeAssignmentParameterPort → Assignment Store；FakeRadioPlatformPort → SimRadioPlatformPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort
// assertions: EXPECT_EQ(binding->simSubscription_, SimSubscriptionId {id}) | EXPECT_EQ(voiceSimId, 93) | EXPECT_EQ(view.simLastPrimary_, SimSlotId {3})
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#CreateCoreSimModule | infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveVerifiedCard | role_assignment/assignment_service.cpp#SimAssignmentService::FindEffectiveCallMessageBindings
// coverage_boundary: 真实 Modem/RIL、激活业务（P3.1）及产品四卡能力
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MultiCardEvolution, FourEndpointsCarryFourConcurrentActiveAccountsAndRoles)
{
    const std::vector<int32_t> slots {0, 1, 2, 3};
    MultiCardDiscoveryTestDriver driver(MakeEvolutionCatalog(slots,
        std::vector<SimEndpointKind>(slots.size(), SimEndpointKind::Physical), 4, 2),
        {{0, 40}, {1, 41}, {2, 57}, {3, 93}});
    const auto &module = driver.Module();
    ASSERT_TRUE(module);
    for (const auto slot : slots) {
        ASSERT_TRUE(driver.Discover(slot)) << "slot " << slot;
    }
    const std::map<int32_t, int32_t> expected {{0, 40}, {1, 41}, {2, 57}, {3, 93}};
    for (const auto &[slot, id] : expected) {
        const auto binding = module->FindBinding({slot});
        ASSERT_TRUE(binding) << "slot " << slot;
        EXPECT_EQ(binding->simSubscription_, SimSubscriptionId {id});
        EXPECT_TRUE(module->IsManagerSimActive(slot)) << "slot " << slot;
    }
    EXPECT_EQ(module->SetDefaultVoiceSlotId(3, {7}), 0);
    EXPECT_EQ(module->SetDefaultSmsSlotId(2, {7}), 0);
    EXPECT_EQ(module->SetDefaultCellularDataSlotId(3, {7}), 0);
    auto view = module->ReadAssignment();
    EXPECT_EQ(view.simDefaultVoice_, SimSubscriptionId {93});
    EXPECT_EQ(view.simDefaultSms_, SimSubscriptionId {57});
    EXPECT_EQ(view.simLastData_, SimSlotId {3});
    int32_t voiceSimId = -1;
    EXPECT_EQ(module->GetManagerDefaultRoleSimId(SimDefaultRole::Voice, voiceSimId), 0);
    EXPECT_EQ(voiceSimId, 93);
    driver.simInput_.simRadio_->simPrimaryEndpoint_ = {3};
    EXPECT_EQ(module->SetPrimarySlotId(3, {7}), OHOS::Telephony::TELEPHONY_ERR_SUCCESS);
    view = module->ReadAssignment();
    EXPECT_EQ(view.simLastPrimary_, SimSlotId {3});
    EXPECT_EQ(driver.simStore_->simWrites_, 4u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: MultiCardEvolution.SparseSlotsAreLegalByCatalogMembershipNotConfiguredCount
// business: 多卡演进 / Sparse Slots Are Legal By Catalog Membership Not Configured Count
// preconditions: 五个连续端点与六个稀疏端点 {0,1,3,4,7,9}，配置数取小于、等于与大于端点数的值
// level: object_graph_integration
// entry_type: host_factory
// production_entry: CreateCoreSimModule
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: CreateCoreSimModule ⇢ 后续输入/回执：SimModule::ObserveVerifiedCard → SimModule::SetManagerDefaultRole → SimLegacyFacade::SetManagerDefaultRole → SimModule::GetManagerDefaultRoleSimId
// test_doubles: FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentRoleProviderPort → Assignment Store；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort
// assertions: EXPECT_EQ(module->SetManagerDefaultRole(SimDefaultRole::Sms, highest), 0) | EXPECT_EQ(module->SetManagerDefaultRole(role, absent), TELEPHONY_ERR_SLOTID_INVALID) | EXPECT_EQ(smsSimId, ids[highest])
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#CreateCoreSimModule | infrastructure/compatibility/api/legacy_primary_entry.cpp#SimLegacyFacade::SetManagerDefaultRole | infrastructure/assembly/slot_catalog.cpp#SimSlotCatalog::Find
// coverage_boundary: 产品主机目录生成与真实 Provider；公开调用者可见性另由 real_sim_count 用例覆盖
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MultiCardEvolution, SparseSlotsAreLegalByCatalogMembershipNotConfiguredCount)
{
    struct SparseSlotLayoutTestRecord {
        std::vector<int32_t> simSlots_;
        std::vector<uint32_t> simConfiguredValues_;
        std::vector<int32_t> simAbsentSlots_;
    };
    const std::vector<SparseSlotLayoutTestRecord> layouts {{{0, 1, 2, 3, 4}, {3, 4, 5}, {5, 6}},
        {{0, 1, 3, 4, 7, 9}, {6, 10}, {2, 5, 6, 8, 10}}};
    const std::vector<int32_t> sparseIds {40, 41, 57, 93, 120, 255};
    for (const auto &layout : layouts) {
        for (const auto configured : layout.simConfiguredValues_) {
            SCOPED_TRACE("endpoints=" + std::to_string(layout.simSlots_.size()) + " configured=" +
                std::to_string(configured));
            std::map<int32_t, int32_t> ids;
            for (size_t index = 0; index < layout.simSlots_.size(); ++index) {
                ids[layout.simSlots_[index]] = sparseIds[index];
            }
            MultiCardDiscoveryTestDriver driver(MakeEvolutionCatalog(layout.simSlots_,
                std::vector<SimEndpointKind>(layout.simSlots_.size(), SimEndpointKind::Physical), configured, 2), ids);
            const auto &module = driver.Module();
            ASSERT_TRUE(module);
            for (const auto slot : layout.simSlots_) {
                ASSERT_TRUE(driver.Discover(slot)) << "slot " << slot;
            }
            for (const auto &[slot, id] : ids) {
                const auto binding = module->FindBinding({slot});
                ASSERT_TRUE(binding) << "slot " << slot;
                // The sparse SIM ID comes from the store, never from the slot value or catalog position.
                EXPECT_EQ(binding->simSubscription_, SimSubscriptionId {id});
                EXPECT_TRUE(module->IsManagerSimActive(slot)) << "slot " << slot;
            }
            const auto highest = layout.simSlots_.back();
            EXPECT_EQ(module->SetDefaultVoiceSlotId(highest, {7}), 0);
            EXPECT_EQ(module->ReadAssignment().simDefaultVoice_, SimSubscriptionId {ids[highest]});
            // The trusted Manager entry accepts every catalog member, whatever the configured measure says.
            EXPECT_EQ(module->SetManagerDefaultRole(SimDefaultRole::Sms, highest), 0);
            EXPECT_EQ(module->SetManagerDefaultRole(SimDefaultRole::Data, highest), 0);
            int32_t smsSimId = -1;
            EXPECT_EQ(module->GetManagerDefaultRoleSimId(SimDefaultRole::Sms, smsSimId), 0);
            EXPECT_EQ(smsSimId, ids[highest]);
            for (const auto absent : layout.simAbsentSlots_) {
                for (const auto role : {SimDefaultRole::Data, SimDefaultRole::Voice, SimDefaultRole::Sms}) {
                    EXPECT_EQ(module->SetManagerDefaultRole(role, absent),
                        OHOS::Telephony::TELEPHONY_ERR_SLOTID_INVALID)
                        << "slot " << absent;
                }
            }
            // The Legacy clear value stays Voice/SMS-only and keeps its error order.
            EXPECT_EQ(module->SetManagerDefaultRole(SimDefaultRole::Data, -1),
                OHOS::Telephony::TELEPHONY_ERR_SLOTID_INVALID);
            EXPECT_EQ(module->SetManagerDefaultRole(SimDefaultRole::Voice, -2),
                OHOS::Telephony::TELEPHONY_ERR_SLOTID_INVALID);
            EXPECT_EQ(module->ReadAssignment().simDefaultSms_, SimSubscriptionId {ids[highest]});
            EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
        }
    }
}

// SIM_TEST_FLOW_BEGIN
// id: MultiCardEvolution.ThreePhaseRoundSizeFollowsModemMembersNotCards
// business: 多卡演进 / Three Phase Round Size Follows Modem Members Not Cards
// preconditions: 四个已确认账户共享两个或三个 Modem 协议成员，Primary 切换在途时请求其他角色
// level: object_graph_integration
// entry_type: host_factory
// production_entry: CreateCoreSimModule
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: CreateCoreSimModule ⇢ 后续输入/回执：SimModule::SetPrimarySlotId → SimModule::AcceptRadioDeviceResult → SimModule::StopAcceptingAndDrain
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeLegacyPrimaryWaitPort → SimLegacyPrimaryWaitPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort
// assertions: EXPECT_EQ(commands.size(), 3u * modemStacks) | EXPECT_FALSE(module->AcceptRadioDeviceResult(stale)) | EXPECT_EQ(module->ReadAssignment().simLastPrimary_, SimSlotId {3})
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#CreateCoreSimModule | infrastructure/assembly/sim_module_factory.cpp#SimModule::AcceptRadioDeviceResult
// coverage_boundary: 真实 Modem 三阶段协议与 RIL 时序
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MultiCardEvolution, ThreePhaseRoundSizeFollowsModemMembersNotCards)
{
    for (const uint32_t modemStacks : {2u, 3u}) {
        SCOPED_TRACE("modemStacks=" + std::to_string(modemStacks));
        SharedModemPrimaryTestFixture fixture(modemStacks);
        const auto module = fixture.simModule_;
        auto caller = std::async(std::launch::async, [&] { return module->SetPrimarySlotId(3, {7}); });
        if (!fixture.simWait_->WaitUntilCallerIsWaiting()) {
            fixture.simWait_->Expire();
            FAIL() << "The four-card Primary entry did not retain its compatibility waiter";
        }
        const auto &commands = fixture.simInput_.simRadio_->simHistory_;
        if (commands.size() != modemStacks) {
            // Release the waiting caller before failing so the pending call cannot hold the test.
            fixture.simWait_->Expire();
            FAIL() << "The first phase sent " << commands.size() << " commands for " << modemStacks << " members";
        }
        // Data follows the Primary round; Voice for another card is independent of it.
        EXPECT_NE(module->SetDefaultCellularDataSlotId(2, {7}), 0);
        EXPECT_EQ(module->SetDefaultVoiceSlotId(2, {7}), 0);
        auto stale = fixture.ReplyAt(0);
        ++stale.simResult_.simProtocolSession_;
        EXPECT_FALSE(module->AcceptRadioDeviceResult(stale));
        size_t replied = 0;
        while (replied < commands.size() && replied < 64) {
            EXPECT_TRUE(module->AcceptRadioDeviceResult(fixture.ReplyAt(replied)));
            ++replied;
        }
        EXPECT_EQ(caller.get(), 0);
        EXPECT_EQ(commands.size(), 3u * modemStacks);
        EXPECT_EQ(module->ReadAssignment().simLastPrimary_, SimSlotId {3});
        EXPECT_EQ(module->ReadAssignment().simDefaultVoice_, SimSubscriptionId {57});
        EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
    }
}

// SIM_TEST_FLOW_BEGIN
// id: MultiCardEvolution.EuiccCapableEndpointsBeyondTwoAreRetainedAndPlaceable
// business: 多卡演进 / Euicc Capable Endpoints Beyond Two Are Retained And Placeable
// preconditions: 两个物理端点与四个 eUICC 端点使用稀疏槽 {0,2,3,5,6,9}，主机声明激活能力与启动占用
// level: object_graph_integration
// entry_type: host_factory
// production_entry: CreateCoreSimModule
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: CreateCoreSimModule → SimModule::InitializeResources ⇢ 后续输入/回执：SimModule::ObserveVerifiedCard → SimModule::EvaluateActivationCapacity → SimModule::ReadActivationCapacity
// test_doubles: FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentRoleProviderPort → Assignment Store；主机能力与启动占用以生产端口结构注入
// assertions: EXPECT_EQ(descriptor->simKind_, SimEndpointKind::EuiccCapable) | EXPECT_EQ(module->EvaluateActivationCapacity(candidate).simReason_, SimActivationAdmissionReason::ADMITTED) | EXPECT_EQ(module->ReadAssignment().simDefaultVoice_, SimSubscriptionId {57})
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#CreateCoreSimModule | infrastructure/assembly/sim_module_factory.cpp#SimModule::InitializeResources | device/resource/activation_capacity_admission.cpp#SimActivationCapacityAdmission::Evaluate
// coverage_boundary: eSIM Profile/Port 业务（P5.x）、eUICC 会话发布与真实设备能力上报
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MultiCardEvolution, EuiccCapableEndpointsBeyondTwoAreRetainedAndPlaceable)
{
    const std::vector<int32_t> physical {0, 2};
    const std::vector<int32_t> euicc {3, 5, 6, 9};
    const auto catalog = MakeEvolutionCatalog({0, 2, 3, 5, 6, 9}, {SimEndpointKind::Physical, SimEndpointKind::Physical,
        SimEndpointKind::EuiccCapable, SimEndpointKind::EuiccCapable, SimEndpointKind::EuiccCapable,
        SimEndpointKind::EuiccCapable}, 6, 2);
    MultiCardDiscoveryTestDriver driver(catalog, {{0, 40}, {2, 57}}, {}, [&](SimCoreModulePorts &ports) {
        ports.simActivationCapability_ = ModuleActivationCapability(physical, euicc, 4);
        ports.simActivationOccupancy_ = [](SimRuntimeEpoch epoch) {
            return std::make_optional(
                SimActivationInitialEvidence {epoch, true, {{{0}, std::nullopt}, {{2}, std::nullopt}}});
        };
    });
    const auto &module = driver.Module();
    ASSERT_TRUE(module);
    for (const auto slot : euicc) {
        const auto *descriptor = module->Catalog().Find({slot});
        ASSERT_NE(descriptor, nullptr) << "slot " << slot;
        EXPECT_EQ(descriptor->simKind_, SimEndpointKind::EuiccCapable);
    }
    // Physical cards are discovered next to four eUICC-capable endpoints without dense identities.
    ASSERT_TRUE(driver.Discover(0));
    ASSERT_TRUE(driver.Discover(2));
    EXPECT_EQ(module->FindBinding({2})->simSubscription_, SimSubscriptionId {57});
    EXPECT_EQ(module->SetDefaultVoiceSlotId(2, {7}), 0);
    EXPECT_EQ(module->ReadAssignment().simDefaultVoice_, SimSubscriptionId {57});
    // Every eUICC endpoint is placeable through its own Port; the shared limit counts the two active pSIMs.
    for (size_t index = 0; index < euicc.size(); ++index) {
        const SimActivationCandidate candidate {{euicc[index]},
            SimVerifiedPortRoute {"euicc-a", static_cast<int32_t>(index), 7}};
        EXPECT_EQ(module->EvaluateActivationCapacity(candidate).simReason_, SimActivationAdmissionReason::ADMITTED)
            << "slot " << euicc[index];
    }
    const auto usage = module->ReadActivationCapacity({"active"});
    ASSERT_TRUE(usage);
    EXPECT_EQ(usage->simUnits_, 4u);
    EXPECT_EQ(usage->simHeld_, 2u);
    EXPECT_EQ(usage->simInFlight_, 0u);
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: MultiCardEvolution.CatalogPermutationAndUnrelatedCardKeepAccountsAndRoles
// business: 多卡演进 / Catalog Permutation And Unrelated Card Keep Accounts And Roles
// preconditions: 同一四端点拓扑的三种目录顺序和两种发现顺序，角色确定后再插入无关卡
// level: object_graph_integration
// entry_type: host_factory
// production_entry: CreateCoreSimModule
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: CreateCoreSimModule ⇢ 后续输入/回执：SimModule::ObserveVerifiedCard → SimModule::SetDefaultVoiceSlotId → SimModule::SetPrimarySlotId → SimModule::StopAcceptingAndDrain
// test_doubles: FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentRoleProviderPort → Assignment Store；FakeRadioPlatformPort → SimRadioPlatformPort
// assertions: EXPECT_EQ(base.simVoice_, SimSubscriptionId {93}) | EXPECT_TRUE(RunFourEndpointRoleScenario({3, 2, 1, 0}, {0, 1, 3}, std::nullopt) == base) | EXPECT_TRUE(withUnrelated == base)
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#CreateCoreSimModule | account/binding_index.cpp#SimBindingIndex::PrepareBinding
// coverage_boundary: 真实 Modem/RIL 与产品目录生成
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MultiCardEvolution, CatalogPermutationAndUnrelatedCardKeepAccountsAndRoles)
{
    const auto base = RunFourEndpointRoleScenario({0, 1, 2, 3}, {0, 1, 3}, std::nullopt);
    EXPECT_EQ(base.simSubscriptionsBySlot_.size(), 3u);
    EXPECT_EQ(base.simVoice_, SimSubscriptionId {93});
    EXPECT_EQ(base.simPrimary_, SimSlotId {3});
    EXPECT_TRUE(RunFourEndpointRoleScenario({3, 2, 1, 0}, {0, 1, 3}, std::nullopt) == base);
    EXPECT_TRUE(RunFourEndpointRoleScenario({2, 0, 3, 1}, {3, 1, 0}, std::nullopt) == base);
    auto withUnrelated = RunFourEndpointRoleScenario({0, 1, 2, 3}, {0, 1, 3}, 2);
    EXPECT_EQ(withUnrelated.simSubscriptionsBySlot_.erase(2), 1u);
    EXPECT_TRUE(withUnrelated == base);
}

// SIM_TEST_FLOW_BEGIN
// id: MultiCardEvolution.ReplacingOneOfFourCardsKeepsOthersAndRejectsStaleSession
// business: 多卡演进 / Replacing One Of Four Cards Keeps Others And Rejects Stale Session
// preconditions: 四张卡已发现，其中一张换卡，旧代次观察迟到，模块停止后再次观察
// level: object_graph_integration
// entry_type: host_factory
// production_entry: CreateCoreSimModule
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: CreateCoreSimModule ⇢ 后续输入/回执：SimModule::ObserveVerifiedCard → SimModule::FindBinding → SimModule::StopAcceptingAndDrain
// test_doubles: FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentRoleProviderPort → Assignment Store
// assertions: EXPECT_EQ(replaced->simSubscription_, SimSubscriptionId {77}) | EXPECT_FALSE(driver.Discover(2, 1, EvolutionIccid(2))) | EXPECT_TRUE(SameBinding(module->FindBinding({0}), before0))
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#CreateCoreSimModule | card/runtime/card_observation_runtime.cpp#SimCardObservationRuntime::ObserveVerifiedCard
// coverage_boundary: 真实卡热插拔时序与 RIL 事件
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MultiCardEvolution, ReplacingOneOfFourCardsKeepsOthersAndRejectsStaleSession)
{
    MultiCardDiscoveryTestDriver driver(MakeEvolutionCatalog({0, 1, 2, 3},
        std::vector<SimEndpointKind>(4, SimEndpointKind::Physical), 4, 2), {{0, 40}, {1, 41}, {2, 57}, {3, 93}});
    const auto &module = driver.Module();
    ASSERT_TRUE(module);
    for (const auto slot : {0, 1, 2, 3}) {
        ASSERT_TRUE(driver.Discover(slot));
    }
    const auto before0 = module->FindBinding({0});
    const auto before1 = module->FindBinding({1});
    const auto before3 = module->FindBinding({3});
    ASSERT_TRUE(before0 && before1 && before3);
    driver.simIdsByIccid_->insert_or_assign(EvolutionIccid(52), 77);
    EXPECT_TRUE(driver.Discover(2, 2, EvolutionIccid(52)));
    const auto replaced = module->FindBinding({2});
    ASSERT_TRUE(replaced);
    EXPECT_EQ(replaced->simSubscription_, SimSubscriptionId {77});
    EXPECT_FALSE(driver.Discover(2, 1, EvolutionIccid(2)));
    EXPECT_EQ(module->FindBinding({2})->simSubscription_, SimSubscriptionId {77});
    EXPECT_TRUE(SameBinding(module->FindBinding({0}), before0));
    EXPECT_TRUE(SameBinding(module->FindBinding({1}), before1));
    EXPECT_TRUE(SameBinding(module->FindBinding({3}), before3));
    EXPECT_TRUE(module->IsManagerSimActive(2));
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
    EXPECT_FALSE(driver.Discover(3, 2, EvolutionIccid(3)));
}

// SIM_TEST_FLOW_BEGIN
// id: MultiCardEvolution.ConfiguredInactiveAccountsStayQueryableButTakeNoRoles
// business: 多卡演进 / Configured Inactive Accounts Stay Queryable But Take No Roles
// preconditions: 四个已配置账户中两个激活、两个未激活，随后重载新增一个未激活历史账户
// level: object_graph_integration
// entry_type: host_factory
// production_entry: CreateCoreSimModule
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: CreateCoreSimModule ⇢ 后续输入/回执：SimModule::IsManagerSimActive → SimModule::SetManagerDefaultRole → SimModule::SetPrimarySlotId → SimModule::ReloadAccounts
// test_doubles: FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentRoleProviderPort → Assignment Store；FakeRadioPlatformPort → SimRadioPlatformPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort
// assertions: EXPECT_FALSE(module->IsManagerSimActive(1)) | EXPECT_EQ(module->SetManagerDefaultRole(SimDefaultRole::Voice, 3), CORE_SERVICE_SIM_CARD_IS_NOT_ACTIVE) | EXPECT_EQ(module->ReadAssignment().simDefaultVoice_, SimSubscriptionId {57})
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#CreateCoreSimModule | infrastructure/assembly/sim_module_factory.cpp#SimModule::IsManagerSimActive | infrastructure/compatibility/api/legacy_primary_entry.cpp#SimLegacyFacade::SetManagerDefaultRole
// coverage_boundary: 激活与去激活业务（P3.1）及真实 Provider 历史行
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MultiCardEvolution, ConfiguredInactiveAccountsStayQueryableButTakeNoRoles)
{
    const std::map<int32_t, std::pair<int32_t, bool>> accountsBySlot {
        {0, {40, true}}, {1, {41, false}}, {2, {57, true}}, {3, {93, false}}};
    std::vector<SimConfirmedSlotAccount> seeded;
    for (const auto &[slot, account] : accountsBySlot) {
        seeded.push_back({{{slot}, "USIM"}, 1, Account({account.first}, EvolutionIccid(slot), account.second),
            Stored({account.first})});
        seeded.back().simStored_.simPosition_ = SimStorePosition {8, 1};
        seeded.back().simAccount_.simCurrent_->simLegacyPosition_ = SimSlotId {slot};
    }
    MultiCardDiscoveryTestDriver driver(MakeEvolutionCatalog({0, 1, 2, 3},
        std::vector<SimEndpointKind>(4, SimEndpointKind::Physical), 4, 2), {}, seeded);
    const auto &module = driver.Module();
    ASSERT_TRUE(module);
    // Configured accounts stay bound and readable; only the active projection separates them.
    for (const auto &[slot, account] : accountsBySlot) {
        const auto binding = module->FindBinding({slot});
        ASSERT_TRUE(binding) << "slot " << slot;
        EXPECT_EQ(binding->simSubscription_, SimSubscriptionId {account.first});
        const auto stored = module->ReadAccount({account.first});
        ASSERT_TRUE(stored) << "slot " << slot;
        EXPECT_EQ(stored->simActiveProjection_, account.second);
        EXPECT_EQ(module->IsManagerSimActive(slot), account.second) << "slot " << slot;
    }
    // Role candidates are the active accounts only, for public, Manager and Primary entries alike.
    using OHOS::Telephony::CORE_SERVICE_SIM_CARD_IS_NOT_ACTIVE;
    EXPECT_EQ(module->SetDefaultVoiceSlotId(1, {7}), CORE_SERVICE_SIM_CARD_IS_NOT_ACTIVE);
    EXPECT_EQ(module->SetManagerDefaultRole(SimDefaultRole::Voice, 3), CORE_SERVICE_SIM_CARD_IS_NOT_ACTIVE);
    EXPECT_EQ(module->SetManagerDefaultRole(SimDefaultRole::Sms, 1), CORE_SERVICE_SIM_CARD_IS_NOT_ACTIVE);
    EXPECT_EQ(module->SetDefaultVoiceSlotId(2, {7}), 0);
    EXPECT_EQ(module->SetManagerDefaultRole(SimDefaultRole::Sms, 2), 0);
    driver.simInput_.simRadio_->simPrimaryEndpoint_ = {2};
    EXPECT_EQ(module->SetPrimarySlotId(2, {7}), OHOS::Telephony::TELEPHONY_ERR_SUCCESS);
    driver.simInput_.simRadio_->simPrimaryEndpoint_ = {3};
    EXPECT_NE(module->SetPrimarySlotId(3, {7}), OHOS::Telephony::TELEPHONY_ERR_SUCCESS);
    const auto before = module->ReadAssignment();
    EXPECT_EQ(before.simDefaultVoice_, SimSubscriptionId {57});
    EXPECT_EQ(before.simDefaultSms_, SimSubscriptionId {57});
    EXPECT_EQ(before.simLastPrimary_, SimSlotId {2});
    // A newly loaded inactive historical account is queryable and changes no role.
    uint64_t readPosition = 1;
    driver.simStore_->simLoad_ = [&](const SimAccountLoadRequest &request) {
        std::vector<SimAccountStorageRow> rows;
        std::vector<SimStoredAccountRoleFragment> roles;
        for (const auto &[slot, account] : accountsBySlot) {
            auto row = ReloadRow({account.first}, EvolutionIccid(slot), slot, u"");
            row.simActive_ = account.second;
            rows.push_back(row);
            const bool selected = account.first == 57;
            roles.push_back({{account.first}, selected, selected, false, false});
        }
        if (request.simView_ == SimAccountReadView::Historical) {
            auto added = ReloadRow({120}, EvolutionIccid(20), -1, u"");
            added.simActive_ = false;
            rows.push_back(added);
            roles.push_back({{120}, false, false, false, false});
        }
        return ReloadImage(request, ++readPosition, std::move(rows), std::move(roles));
    };
    module->ReloadAccounts(SimAccountReadView::Historical);
    const auto added = module->ReadAccount({120}, SimAccountReadView::Historical);
    ASSERT_TRUE(added);
    EXPECT_FALSE(added->simActiveProjection_);
    const auto after = module->ReadAssignment();
    EXPECT_EQ(after.simDefaultVoice_, before.simDefaultVoice_);
    EXPECT_EQ(after.simDefaultSms_, before.simDefaultSms_);
    EXPECT_EQ(after.simLastData_, before.simLastData_);
    EXPECT_EQ(after.simLastPrimary_, before.simLastPrimary_);
    for (const auto &[slot, account] : accountsBySlot) {
        EXPECT_EQ(module->IsManagerSimActive(slot), account.second) << "slot " << slot;
    }
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: MultiCardEvolution.HostActivationCapabilityIsAssembledFailClosed
// business: 多卡演进 / Host Activation Capability Is Assembled Fail Closed
// preconditions: 主机能力缺失、能力与启动占用齐备、缺少启动占用、能力与目录不一致四种装配
// level: object_graph_integration
// entry_type: host_factory
// production_entry: CreateCoreSimModule
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: CreateCoreSimModule → SimModule::InitializeResources → SimActivationCapacityAdmission::RegisterCapability → SimActivationCapacityAdmission::AcceptInitialOccupancy ⇢ 后续输入/回执：SimModule::EvaluateActivationCapacity → SimModule::ReadActivationCapacity
// test_doubles: FakeDiscoveryAccountStore → SimAccountStore；主机能力与启动占用以生产端口结构注入
// assertions: EXPECT_EQ(unknown.Module()->EvaluateActivationCapacity(physicalZero).simReason_, SimActivationAdmissionReason::CAPABILITY_UNKNOWN) | EXPECT_EQ(usage->simHeld_, 1u) | EXPECT_FALSE(withoutOccupancy.Module())
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#CreateCoreSimModule | infrastructure/assembly/sim_module_factory.cpp#SimModule::InitializeResources | device/resource/activation_capacity_admission.cpp#SimActivationCapacityAdmission::RegisterCapability
// coverage_boundary: P3.1 激活命令执行、Card 激活运行时借用与真实设备占用上报
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MultiCardEvolution, HostActivationCapabilityIsAssembledFailClosed)
{
    const auto catalog = MakeEvolutionCatalog({0, 1, 2, 3}, {SimEndpointKind::Physical, SimEndpointKind::Physical,
        SimEndpointKind::EuiccCapable, SimEndpointKind::EuiccCapable}, 4, 2);
    const SimActivationCandidate physicalZero {{0}, std::nullopt};
    // Without a host capability, Device admits nothing and asks for no occupancy.
    MultiCardDiscoveryTestDriver unknown(catalog, {}, {}, [](SimCoreModulePorts &ports) {
        ports.simActivationOccupancy_ = [](SimRuntimeEpoch) -> std::optional<SimActivationInitialEvidence> {
            ADD_FAILURE() << "occupancy requested without a capability";
            return std::nullopt;
        };
    });
    ASSERT_TRUE(unknown.Module());
    EXPECT_EQ(unknown.Module()->EvaluateActivationCapacity(physicalZero).simReason_,
        SimActivationAdmissionReason::CAPABILITY_UNKNOWN);
    EXPECT_FALSE(unknown.Module()->ReadActivationCapacity({"active"}));
    EXPECT_EQ(unknown.Module()->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
    // A capability with same-epoch startup occupancy opens admission with the reported active endpoint held.
    MultiCardDiscoveryTestDriver assembled(catalog, {}, {}, [](SimCoreModulePorts &ports) {
        ports.simActivationCapability_ = ModuleActivationCapability({0, 1}, {2, 3}, 3);
        ports.simActivationOccupancy_ = [](SimRuntimeEpoch epoch) {
            return std::make_optional(
                SimActivationInitialEvidence {epoch, true, {{{2}, SimVerifiedPortRoute {"euicc-a", 0, 7}}}});
        };
    });
    const auto &module = assembled.Module();
    ASSERT_TRUE(module);
    const auto usage = module->ReadActivationCapacity({"active"});
    ASSERT_TRUE(usage);
    EXPECT_EQ(usage->simUnits_, 3u);
    EXPECT_EQ(usage->simHeld_, 1u);
    EXPECT_TRUE(usage->simAvailable_);
    EXPECT_EQ(module->EvaluateActivationCapacity({{2}, SimVerifiedPortRoute {"euicc-a", 0, 7}}).simReason_,
        SimActivationAdmissionReason::ALREADY_ACTIVE);
    EXPECT_EQ(module->EvaluateActivationCapacity({{3}, SimVerifiedPortRoute {"euicc-a", 1, 7}}).simReason_,
        SimActivationAdmissionReason::ADMITTED);
    EXPECT_EQ(module->EvaluateActivationCapacity(physicalZero).simReason_, SimActivationAdmissionReason::ADMITTED);
    EXPECT_EQ(module->EvaluateActivationCapacity({{9}, std::nullopt}).simReason_,
        SimActivationAdmissionReason::ENDPOINT_UNKNOWN);
    // Confirmed occupancy is a device fact, not an unsettled effect, so it does not block Drain.
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
    // A declared capability without startup occupancy, or one that contradicts the catalog, fails creation.
    MultiCardDiscoveryTestDriver withoutOccupancy(catalog, {}, {}, [](SimCoreModulePorts &ports) {
        ports.simActivationCapability_ = ModuleActivationCapability({0, 1}, {2, 3}, 3);
    });
    EXPECT_FALSE(withoutOccupancy.Module());
    MultiCardDiscoveryTestDriver inconsistent(catalog, {}, {}, [](SimCoreModulePorts &ports) {
        ports.simActivationCapability_ = ModuleActivationCapability({0, 1, 2}, {}, 3);
        ports.simActivationCapability_->simPorts_.push_back({"euicc-a", 0, 7, {{1}}, {}});
        ports.simActivationOccupancy_ = [](SimRuntimeEpoch epoch) {
            return std::make_optional(SimActivationInitialEvidence {epoch, true, {}});
        };
    });
    EXPECT_FALSE(inconsistent.Module());
}
} // namespace OHOS::Telephony::MultiSim::Test
