#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <future>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>
#include "../../../shared/primary_b_c1_iccid_scenario.h"
#include "account/topology_service.h"
#include "device/resource/resource_radio_runtime.h"
#include "infrastructure/assembly/primary_host_lifecycle.h"
#include "role_assignment/assignment_service.h"
#include "role_assignment/assignment_store_adapter.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
constexpr int32_t kLegacyLocalPointerNull = 83886087;
constexpr auto kRaw1 = "8900000000000000001";
constexpr auto kEncoded0 = "5BC332BC693934EB3D0DEAED37C106D2DEFD6F9767721BFE2B1AC6E209D6B67D";
constexpr auto kEncoded1 = "AB2FA72FFEABDAB4E56CB9230C9A119AB236ECE269144D4E335A36E2D26558F2";
constexpr auto kPrimary = "persist.telephony.MainSlotId";
constexpr auto kIccid = "persist.telephony.MainCard.Iccid";
constexpr auto kData = "persist.telephony.MainCellularDataSlotId";
constexpr auto kPreference = "persist.telephony.userPreferPrimarySlot";

/** @brief Account-store stub that rejects writes and never supplies a stored row. */
class StubRejectingAccountStore final : public SimAccountStore {
public:
    SimAccountStoreWriteResult WriteDisplayNumber(const SimAccountNumberPatch &) override { return {-1,false,true}; }
    SimAccountStoreWriteResult WriteActiveProjection(const SimAccountActivePatch &) override { return {-1,false,true}; }
    SimAccountStoreWriteResult WriteDisplayName(const SimAccountNamePatch &) override { return {-1,false,true}; }
    SimAccountStoreWriteResult WriteLabel(const SimAccountLabelPatch &) override { return {-1,false,true}; }
    SimAccountLoadResult LoadAccounts(const SimAccountLoadRequest &r) override { return {r,-1,false,false,{}, {}}; }
    SimAccountIdentityMatch MatchAccountByIccid(const std::string &) override { return {-1,true,std::nullopt}; }
    SimAccountDiscoveryStoreResult WriteDiscoveredAccount(const SimAccountDiscoveryWritePlan &) override
    { return {-1,std::nullopt,false,true,SimEffectKnowledge::Rejected}; }
    SimAccountStoreWriteResult WriteRemoval(const SimAccountRemovalPatch &) override { return {-1,false,true}; }
};
/**
 * @brief Parameter fake for Primary write, restore, and uncertain-effect cases.
 *
 * It records exact tracked operations and can hold evidence, but it does not
 * model Provider durability, watcher delivery, or system-parameter races.
 */
class FakeAssignmentParameterPort final : public SimAssignmentParameterPort {
public:
    std::map<std::string,std::string> simValues_ {{kPrimary,"0"},{kData,"0"},{kIccid,kEncoded0},{kPreference,"false"}};
    std::vector<std::pair<std::string,std::string>> simWrites_;
    std::optional<SimTrackedParameterKey> simUncertainKey_;
    std::optional<SimTrackedParameterOperation> simUncertainWrite_;
    std::optional<SimTrackedParameterEvidence> simParameterEvidence_;
    std::function<void(const std::string &)> simBeforeRead_;
    std::function<void(const SimTrackedParameterOperation &)> simBeforeTrackedWriteReturns_;
    std::optional<std::string> simUnreadableKey_;
    SimTrackedParameterOutcome simUncertainOutcome_ {{-1, false}, SimEffectKnowledge::Unknown};
    SimAssignmentParameterResult Read(const std::string &key,const std::string &fallback,std::string &value) override
    {
        if (simBeforeRead_) { simBeforeRead_(key); }
        if (key == simUnreadableKey_) { return {-1, false}; }
        value=simValues_.count(key)?simValues_[key]:fallback;
        return {0,true};
    }
    SimAssignmentParameterResult Write(const std::string &key,const std::string &value) override
    { simWrites_.emplace_back(key,value); simValues_[key]=value; return {0,true}; }
    SimTrackedParameterOutcome WriteTrackedParameter(const SimTrackedParameterOperation &operation, const std::string &key,
        const std::string &value) override
    {
        if (operation.simKey_ == simUncertainKey_) {
            simUncertainWrite_ = operation;
            simWrites_.emplace_back(key, value);
            if (simBeforeTrackedWriteReturns_) { simBeforeTrackedWriteReturns_(operation); }
            return simUncertainOutcome_;
        }
        const auto outcome = SimAssignmentParameterPort::WriteTrackedParameter(operation, key, value);
        if (simBeforeTrackedWriteReturns_) { simBeforeTrackedWriteReturns_(operation); }
        return outcome;
    }
    std::optional<SimTrackedParameterEvidence> ReadTrackedParameterEvidence(const SimTrackedParameterOperation &) override
    {
        return simParameterEvidence_;
    }
};
const std::vector<SimRadioProtocolMember> kControlledProtocolMembers {
    {100, {0}, 8, SimRadioProtocolCapability {0, 0x11}}, {200, {1}, 9, SimRadioProtocolCapability {1, 0x22}}
};
const SimRadioSendQualification kOnlyRadioQualification = [](const SimRadioPermissionRegistration &permit) {
    const std::atomic<bool> ownerStopping {false};
    return permit(ownerStopping);
};

/** @brief Records qualified Primary radio submissions without device I/O. */
class RecordingRadioExecutionPort final : public SimRadioExecutionPort {
public:
    bool simDirectSupported_ {true};
    SimPrimaryRadioObservation ReadPrimaryRadioObservation(SimSlotId slot) const override
    {
        return {slot, slot.simLegacySlotId_ == 0 ? 0 : 1, simDirectSupported_, false, 9, true,
            SimPrimaryProtocolRouting {slot.simLegacySlotId_ == 0 ? 100u : 200u, kControlledProtocolMembers}};
    }
    SimRadioSubmitDisposition SwitchPrimaryRadio(const SimRadioSwitchRequest &request,
        const SimRadioSendQualification &qualify) override
    {
        if (!qualify([](const std::atomic<bool> &ownerStopping) {
            return !ownerStopping.load(std::memory_order_acquire);
        })) {
            return SimRadioSubmitDisposition::ConfirmedNotSent;
        }
        simRequests_.push_back(request);
        return SimRadioSubmitDisposition::HandoffAccepted;
    }
    void EndLegacySenseSwitch(const SimStepRef &, const SimRadioDomainId &) override { ++simEnded_; }
    std::vector<SimRadioSwitchRequest> simRequests_;
    unsigned simEnded_ {0};
};
/** @brief Records Primary/data notifications and exposes deterministic reentry hooks. */
class RecordingAssignmentOutputPort final : public SimAssignmentOutputPort {
public:
    std::vector<std::pair<std::string,bool>> simPhases_;
    std::vector<std::string> simRoles_;
    std::function<void()> simOnPrimaryRole_;
    std::function<void(const char *)> simOnEvent_;
    void PublishPrimaryPhase(SimPrimaryPhaseNotification phase, bool user) override
    {
        const auto *event = phase == SimPrimaryPhaseNotification::FINISHED ? "done" : "start";
        simPhases_.emplace_back(event,user);
        if (simOnEvent_) { simOnEvent_(event); }
    }
    void PublishMainCardChanged(SimSlotId) override
    {
        simRoles_.emplace_back("primary");
        if (simOnEvent_) { simOnEvent_("main"); }
        if (simOnPrimaryRole_) { auto action = std::move(simOnPrimaryRole_); action(); }
    }
    void ReportDefaultDataSelection(SimSlotId) override
    {
        if (simOnEvent_) { simOnEvent_("report-data"); }
    }
    void PublishDefaultDataChanged(SimSlotId,SimSubscriptionId) override
    {
        simRoles_.emplace_back("data");
        if (simOnEvent_) { simOnEvent_("data"); }
    }
};
/** @brief Records Legacy results and permits completion-time reentry. */
class RecordingLegacyIntCompletionPort final : public SimLegacyIntCompletionPort {
public:
    std::vector<int32_t> simResults_;
    std::function<void()> simOnComplete_;
    void CompleteLegacyInt(const SimCompletionPlan &,int32_t result) override
    {
        simResults_.push_back(result);
        if (simOnComplete_) { simOnComplete_(); }
    }
};

SimAccountRecord Account(SimSubscriptionId id,const std::string &iccid,SimSlotId slot)
{
    SimAccountProjection current; current.simActive_=true; current.simLegacyPosition_=slot;
    return {id,iccid,1,current,current};
}
SimCardDiscoveryObservation Discovery(int slot,uint64_t generation,const std::string &iccid)
{ return {{SimRuntimeEpoch {6,2},SimCardApplicationTarget {SimSlotId {slot},"USIM"},generation},generation,iccid}; }
SimAccountDiscoveryStoreResult Stored(SimSubscriptionId id)
{ return {0,id,true,true,SimEffectKnowledge::ConfirmedApplied}; }

/**
 * @brief Single-worker deterministic retry and owner-dispatch scheduler.
 *
 * Tests control logical time and queue gates. The worker protects scheduler
 * state with its mutex and is canceled and joined before destruction, so no task
 * may retain the service or fixture after teardown.
 *
 * @warning This proves scheduling contracts, not the production FFRT executor.
 */
class FakeRetryScheduler final : public SimRetrySchedulerPort, public SimRadioOwnerDispatchPort {
public:
    FakeRetryScheduler() { simWorker_ = std::thread([this] { Worker(); }); }
    ~FakeRetryScheduler() { StopAndJoin(); }
    std::function<void()> simBeforeSchedule_;

    std::optional<uint64_t> ScheduleRetry(const SimScheduledRetryEvent &event, uint64_t delayMilliseconds,
        const std::weak_ptr<SimScheduledRetrySink> &sink) override
    {
        if (simBeforeSchedule_) { simBeforeSchedule_(); }
        std::lock_guard<std::mutex> guard(simRuntimeMutex_);
        if (!simAccepting_) { ++simAudit_.simRejected_; return std::nullopt; }
        const uint64_t id = simNextTask_++;
        simTasks_.push_back({id, simClock_ + delayMilliseconds, event, sink});
        ++simAudit_.simScheduled_;
        ++simAudit_.simPending_;
        simChanged_.notify_all();
        return id;
    }
    bool CancelRetry(uint64_t schedulerTask) override
    {
        std::lock_guard<std::mutex> guard(simRuntimeMutex_);
        for (auto found = simTasks_.begin(); found != simTasks_.end(); ++found) {
            if (found->simId_ != schedulerTask) { continue; }
            simTasks_.erase(found);
            --simAudit_.simPending_;
            ++simAudit_.simCancelled_;
            return true;
        }
        return false;
    }
    bool CancelAllForOwner(SimRuntimeEpoch epoch, SimRequestOwner owner) override
    {
        std::lock_guard<std::mutex> guard(simRuntimeMutex_);
        size_t cancelled = 0;
        for (auto found = simTasks_.begin(); found != simTasks_.end();) {
            if (found->simEvent_.simRequest_.simEpoch_ == epoch &&
                found->simEvent_.simRequest_.simOwner_ == owner) {
                found = simTasks_.erase(found);
                --simAudit_.simPending_;
                ++cancelled;
            } else {
                ++found;
            }
        }
        simAudit_.simCancelled_ += cancelled;
        simChanged_.notify_all();
        return true;
    }
    bool StopAcceptingAndCancel() override
    {
        std::unique_lock<std::mutex> guard(simRuntimeMutex_);
        if (simBlockStop_) {
            simStopEntered_ = true;
            simChanged_.notify_all();
            simChanged_.wait(guard, [&] { return !simBlockStop_; });
        }
        if (!simAccepting_) { return true; }
        simAccepting_ = false;
        simAudit_.simAccepting_ = false;
        simAudit_.simCancelled_ += simTasks_.size();
        simAudit_.simPending_ -= simTasks_.size();
        simTasks_.clear();
        simChanged_.notify_all();
        return true;
    }
    SimRetrySchedulerAudit Audit() const override
    {
        std::lock_guard<std::mutex> guard(simRuntimeMutex_);
        return simAudit_;
    }
    bool simRejectOwnerDispatch_ {false};
    void BlockStopGate()
    {
        std::lock_guard<std::mutex> guard(simRuntimeMutex_);
        simBlockStop_ = true;
    }
    bool WaitStopEntered(std::chrono::milliseconds timeout=std::chrono::seconds(3))
    {
        std::unique_lock<std::mutex> guard(simRuntimeMutex_);
        return simChanged_.wait_for(guard,timeout,[&] { return simStopEntered_; });
    }
    void ReleaseStopGate()
    {
        std::lock_guard<std::mutex> guard(simRuntimeMutex_);
        simBlockStop_ = false;
        simChanged_.notify_all();
    }
    void BlockOwnerQueue()
    {
        std::lock_guard<std::mutex> guard(simRuntimeMutex_);
        simBlockOwner_=true;
    }
    void ReleaseOwnerQueue()
    {
        std::lock_guard<std::mutex> guard(simRuntimeMutex_);
        simBlockOwner_=false;
        simChanged_.notify_all();
    }
    SimRadioOwnerTaskPost PostRadioOwnerTask(std::function<void()> task) override
    {
        if (simRejectOwnerDispatch_) { return {SimRadioOwnerTaskDisposition::ConfirmedNotQueued}; }
        std::lock_guard<std::mutex> guard(simRuntimeMutex_);
        if (simIsStopping_) { return {SimRadioOwnerTaskDisposition::ConfirmedNotQueued}; }
        simOwnerTasks_.push_back(std::move(task));
        ++simAudit_.simPending_;
        simChanged_.notify_all();
        return {SimRadioOwnerTaskDisposition::Queued};
    }
    std::optional<bool> RadioOwnerCallbacksDrained() const override
    {
        std::lock_guard<std::mutex> guard(simRuntimeMutex_);
        return simOwnerTasks_.empty() && simRunningOwner_ == 0;
    }
    bool PostOwner(std::function<void()> action)
    {
        std::lock_guard<std::mutex> guard(simRuntimeMutex_);
        if (!simAccepting_) { return false; }
        simOwnerTasks_.push_back(std::move(action));
        ++simAudit_.simPending_;
        simChanged_.notify_all();
        return true;
    }
    template<class F> auto OwnerCall(F action) -> decltype(action())
    {
        std::promise<decltype(action())> ready;
        auto future = ready.get_future();
        if (!PostOwner([&] {
            if constexpr (std::is_void_v<decltype(action())>) {
                action(); ready.set_value();
            } else {
                ready.set_value(action());
            }
        })) {
            throw std::runtime_error("scheduler stopped");
        }
        return future.get();
    }
    void Advance(uint64_t milliseconds)
    {
        std::lock_guard<std::mutex> guard(simRuntimeMutex_);
        simClock_ += milliseconds;
        simChanged_.notify_all();
    }
    bool WaitUntil(size_t delivered, uint64_t executedAtLeast,
        std::chrono::milliseconds timeout = std::chrono::seconds(3))
    {
        std::unique_lock<std::mutex> guard(simRuntimeMutex_);
        return simChanged_.wait_for(guard, timeout, [&] {
            return simAudit_.simDelivered_ >= delivered && simAudit_.simScheduled_ >= executedAtLeast;
        });
    }
    bool WaitIdle(std::chrono::milliseconds timeout = std::chrono::seconds(3))
    {
        std::unique_lock<std::mutex> guard(simRuntimeMutex_);
        return simChanged_.wait_for(guard, timeout, [&] {
            return simAudit_.simPending_ == 0 && simAudit_.simRunning_ == 0;
        });
    }
    bool WaitForReadyTasks(std::chrono::milliseconds timeout = std::chrono::seconds(3))
    {
        std::unique_lock<std::mutex> guard(simRuntimeMutex_);
        return simChanged_.wait_for(guard, timeout, [&] {
            return simAudit_.simRunning_ == 0 && simOwnerTasks_.empty() &&
                std::none_of(simTasks_.begin(), simTasks_.end(), [&](const Task &task) { return task.simDue_ <= simClock_; });
        });
    }
    bool WaitOwnerIdle(std::chrono::milliseconds timeout = std::chrono::seconds(3))
    {
        std::unique_lock<std::mutex> guard(simRuntimeMutex_);
        return simChanged_.wait_for(guard, timeout, [&] {
            return simOwnerTasks_.empty() && simRunningOwner_ == 0;
        });
    }
    void StopAndJoin()
    {
        StopAcceptingAndCancel();
        std::thread worker;
        {
            std::lock_guard<std::mutex> guard(simRuntimeMutex_);
            simIsStopping_ = true;
            worker.swap(simWorker_);
            simChanged_.notify_all();
        }
        if (worker.joinable()) { worker.join(); }
    }
    bool RedeliverLastOnOwner(const std::shared_ptr<SimAssignmentService> &service)
    {
        SimScheduledRetryEvent event;
        {
            std::lock_guard<std::mutex> guard(simRuntimeMutex_);
            if (!simLastDelivered_) { return false; }
            event = *simLastDelivered_;
        }
        return OwnerCall([service, event] { return service->AcceptScheduledProtocolRetry(event); });
    }
private:
    struct Task {
        uint64_t simId_;
        uint64_t simDue_;
        SimScheduledRetryEvent simEvent_;
        std::weak_ptr<SimScheduledRetrySink> simSink_;
    };
    void Worker()
    {
        std::unique_lock<std::mutex> guard(simRuntimeMutex_);
        for (;;) {
            simChanged_.wait(guard, [&] {
                if (simIsStopping_) { return true; }
                if (!simBlockOwner_ && !simOwnerTasks_.empty()) { return true; }
                return std::any_of(simTasks_.begin(), simTasks_.end(), [&](const Task &task) {
                    return task.simDue_ <= simClock_;
                });
            });
            if (simIsStopping_) { return; }
            std::function<void()> owner;
            if (!simOwnerTasks_.empty()) {
                owner = std::move(simOwnerTasks_.front()); simOwnerTasks_.pop_front(); --simAudit_.simPending_;
                ++simAudit_.simRunning_; ++simRunningOwner_; simChanged_.notify_all(); guard.unlock();
                owner(); guard.lock(); --simAudit_.simRunning_; --simRunningOwner_; simChanged_.notify_all(); continue;
            }
            auto found = std::find_if(simTasks_.begin(), simTasks_.end(), [&](const Task &task) {
                return task.simDue_ <= simClock_;
            });
            Task task = *found; simTasks_.erase(found); --simAudit_.simPending_; ++simAudit_.simRunning_;
            simChanged_.notify_all(); guard.unlock();
            bool accepted = false;
            if (auto sink = task.simSink_.lock()) { accepted = sink->AcceptScheduledProtocolRetry(task.simEvent_); }
            guard.lock(); --simAudit_.simRunning_;
            if (accepted) { ++simAudit_.simDelivered_; simLastDelivered_ = task.simEvent_; }
            else { ++simAudit_.simRejected_; }
            simChanged_.notify_all();
        }
    }
    mutable std::mutex simRuntimeMutex_;
    std::condition_variable simChanged_;
    std::thread simWorker_;
    std::deque<Task> simTasks_;
    std::deque<std::function<void()>> simOwnerTasks_;
    uint64_t simClock_ {0};
    uint64_t simNextTask_ {1};
    bool simAccepting_ {true};
    bool simIsStopping_ {false};
    bool simBlockOwner_ {false};
    bool simBlockStop_ {false};
    bool simStopEntered_ {false};
    size_t simRunningOwner_ {0};
    SimRetrySchedulerAudit simAudit_;
    std::optional<SimScheduledRetryEvent> simLastDelivered_;
};

/** @brief Value-owned real Primary service fixture for synchronous service tests. */
struct PrimaryServiceTestFixture {
    SimSlotCatalog simCatalog_ {{
        {SimSlotId{0},SimEndpointKind::Physical,0,SimRadioDomainId{"m0"},SimVisibilityClass::Ordinary,false},
        {SimSlotId{1},SimEndpointKind::Physical,1,SimRadioDomainId{"m1"},SimVisibilityClass::Ordinary,false}}, {2,2,2,2,2}};
    StubRejectingAccountStore simAccountStore_;
    SimTopologyService simTopology_ {simCatalog_,simAccountStore_,SimRuntimeEpoch{6,2}};
    FakeAssignmentParameterPort simParameters_;
    SimAssignmentStoreAdapter simStore_ {simParameters_};
    RecordingRadioExecutionPort simRadio_;
    RecordingAssignmentOutputPort simOutput_;
    RecordingLegacyIntCompletionPort simCompletion_;
    SimAssignmentService simService_ {simCatalog_, simStore_, simRadio_, simOutput_, simTopology_, simCompletion_,
        SimRuntimeEpoch {6, 2}, SimAssignmentService::SimPrimarySwitchScope::ExistingBranches};
    SimBindingRef simTarget_;
    SimBindingRef Seed()
    {
        EXPECT_TRUE(simTopology_.AcceptSlotAssembly({0},true));
        EXPECT_TRUE(simTopology_.AcceptSlotAssembly({1},true));
        EXPECT_TRUE(simTopology_.AcceptStoredDiscovery(Discovery(0,1,"8900000000000000000"),
            Account({2},"8900000000000000000",{0}),Stored({2})).has_value());
        auto targetValue=simTopology_.AcceptStoredDiscovery(Discovery(1,2,kRaw1),
            Account({1},kRaw1,{1}),Stored({1}));
        EXPECT_TRUE(targetValue.has_value());
        return targetValue.value_or(SimBindingRef{});
    }
    SimRequestId Start(bool threePhase = false)
    {
        if (threePhase) { simRadio_.simDirectSupported_ = false; }
        simTarget_=Seed();
        return simService_.StartPrimarySwitch({SimSlotTarget{SimSlotId{1}},true,
            {SimSynchronousCompletionRoute{SimSynchronousWaitRef{44}},false},std::nullopt,simTarget_});
    }
};

SimRadioSwitchResult Result(const SimRadioSwitchRequest &request, SimEffectKnowledge effect, int32_t legacyResult,
    bool notify = false);

/**
 * @brief Radio platform fake with route, handoff, and synchronous-reply controls.
 *
 * It records original requests and can produce unknown or rejected handoff
 * outcomes; it does not prove modem acceptance or physical command completion.
 */
class FakeRadioPlatformPort final : public SimRadioPlatformPort {
public:
    bool simSubmitAllowed_ {true};
    bool simOmitSerial_ {false};
    bool simDirectSupported_ {true};
    bool simAlreadyPrimary_ {false};
    std::vector<std::pair<uint64_t, SimRadioSwitchRequest>> simRequests_;
    unsigned simUnrelatedRilRequests_ {0};
    bool SubmitUnrelatedRilRequest() { ++simUnrelatedRilRequests_; return true; }
    std::vector<SimRadioProtocolMember> simProtocolMembers_ = kControlledProtocolMembers;
    SimPrimaryRadioObservation ReadPrimaryRadioObservation(SimSlotId slot) const override
    {
        return {slot, simAlreadyPrimary_ || slot.simLegacySlotId_ == 0 ? 0 : 1, simDirectSupported_, false, 9, true,
            SimPrimaryProtocolRouting {slot.simLegacySlotId_ == 0 ? 100u : 200u, simProtocolMembers_}};
    }
    SimRadioSubmitDisposition simDisposition_ {SimRadioSubmitDisposition::HandoffAccepted};
    std::function<void(const SimRadioSwitchRequest &)> simBeforeSendPermission_;
    std::function<void(uint64_t,const SimRadioSwitchRequest &)> simOnSynchronousResponse_;
    std::function<void()> simBeforeEnd_;
    SimRadioSubmitResult SubmitPrimaryRadio(const SimRadioSwitchRequest &request, uint64_t token,
        const SimRadioSendPermit &permit) override
    {
        if (simBeforeSendPermission_) { simBeforeSendPermission_(request); }
        if ((request.simMember_ && std::none_of(simProtocolMembers_.begin(), simProtocolMembers_.end(), [&](const auto &simMember_) {
            return simMember_.MatchesRoute(*request.simMember_);
        })) || !permit()) {
            return {SimRadioSubmitDisposition::ConfirmedNotSent, std::nullopt};
        }
        if (simOnSynchronousResponse_) { simOnSynchronousResponse_(token, request); }
        if (simDisposition_ == SimRadioSubmitDisposition::ConfirmedNotSent) {
            return {SimRadioSubmitDisposition::ConfirmedNotSent, std::nullopt};
        }
        if (!simSubmitAllowed_) { return {SimRadioSubmitDisposition::HandoffUnknown, std::nullopt}; }
        simRequests_.emplace_back(token, request);
        return {simDisposition_, simOmitSerial_ ? std::nullopt :
            std::make_optional(static_cast<int32_t>(token))};
    }
    void EndLegacySenseSwitch(const SimStepRef &, const SimRadioDomainId &) override
    {
        ++simEnded_;
        if (simBeforeEnd_) { simBeforeEnd_(); }
    }
    unsigned simEnded_ {0};
};

/**
 * @brief Real radio-resource/runtime fixture with an owned deterministic scheduler.
 *
 * Construction registers and initializes the shared resource. Destruction joins
 * the scheduler; tests must deliver or explicitly quarantine all admitted device
 * work before expecting the resource to drain.
 */
struct RadioResourceTestFixture {
    SimSlotCatalog simCatalog_;
    StubRejectingAccountStore simAccountStore_;
    SimTopologyService simTopology_ {simCatalog_,simAccountStore_,SimRuntimeEpoch{6,2}};
    FakeAssignmentParameterPort simParameters_;
    SimAssignmentStoreAdapter simStore_ {simParameters_};
    FakeRadioPlatformPort simPlatform_;
    RecordingAssignmentOutputPort simOutput_;
    RecordingLegacyIntCompletionPort simCompletion_;
    const SimResourceKey simKey_ {"host-primary-radio:conservative-shared"};
    SimResourceBarrier simBarrier_ {{6,2}};
    SimResourceRadioRuntime simRadio_ {simBarrier_, simPlatform_, {simKey_}, SimResourceRadioRuntime::Mode::Execute};
    std::shared_ptr<SimAssignmentService> simService_ = std::make_shared<SimAssignmentService>(
        simCatalog_, simStore_, simRadio_, simOutput_,
        simTopology_, simCompletion_, SimRuntimeEpoch {6, 2},
        SimAssignmentService::SimPrimarySwitchScope::ExistingBranches);
    std::shared_ptr<FakeRetryScheduler> simSchedulerOwner_=std::make_shared<FakeRetryScheduler>();
    FakeRetryScheduler &simScheduler_=*simSchedulerOwner_;
    SimBindingRef simTarget_;
    explicit RadioResourceTestFixture(std::vector<SimSlotDescriptor> endpoints = {
        {{0}, SimEndpointKind::Physical, 0, SimRadioDomainId {"m0"}, SimVisibilityClass::Ordinary, false},
        {{1}, SimEndpointKind::Physical, 1, SimRadioDomainId {"m1"}, SimVisibilityClass::Ordinary, false}})
        : simCatalog_(std::move(endpoints), {2, 2, 2, 2, 2})
    {
        EXPECT_TRUE(simBarrier_.RegisterForInitialCheck(simKey_));
        EXPECT_TRUE(simRadio_.Initialize(simKey_, {{6,2}, true, true}));
        simRadio_.BindResultSink(simService_);
        simRadio_.BindOwnerDispatch(simSchedulerOwner_);
        simService_->BindRetryScheduler(simSchedulerOwner_);
    }
    ~RadioResourceTestFixture() { simScheduler_.StopAndJoin(); }
    SimBindingRef Seed()
    {
        EXPECT_TRUE(simTopology_.AcceptSlotAssembly({0},true));
        EXPECT_TRUE(simTopology_.AcceptSlotAssembly({1},true));
        EXPECT_TRUE(simTopology_.AcceptStoredDiscovery(Discovery(0,1,"8900000000000000000"),
            Account({2},"8900000000000000000",{0}),Stored({2})).has_value());
        auto found=simTopology_.AcceptStoredDiscovery(Discovery(1,2,kRaw1),Account({1},kRaw1,{1}),Stored({1}));
        EXPECT_TRUE(found.has_value());
        return found.value_or(SimBindingRef{});
    }
    SimRequestId Start(bool threePhase)
    {
        if (!simPlatform_.simAlreadyPrimary_) { simPlatform_.simDirectSupported_=!threePhase; }
        simTarget_=Seed();
        return simScheduler_.OwnerCall([this, service=simService_] { return service->StartPrimarySwitch(
            {SimSlotTarget{{1}},true,{SimSynchronousCompletionRoute{SimSynchronousWaitRef{61}},false},
             std::nullopt,simTarget_}); });
    }
    SimRequestId StartC0()
    {
        simTarget_=Seed();
        simPlatform_.simDirectSupported_=false;
        const auto slot0=simTopology_.ReadPrimaryTarget({0});
        EXPECT_TRUE(slot0.has_value());
        return simScheduler_.OwnerCall([this, service=simService_, slot0] { return service->StartPrimarySwitch(
            {SimSlotTarget{{0}},true,{SimSynchronousCompletionRoute{SimSynchronousWaitRef{63}},false},
             std::nullopt,slot0 ? std::optional<SimBindingRef>{slot0->simBinding_} : std::nullopt}); });
    }
    void DeliverRound(size_t begin, bool failCheck=true)
    {
        for (size_t i=begin;i<begin+2;++i) {
            EXPECT_TRUE(ResultAt(i, failCheck ? SimEffectKnowledge::ConfirmedNotApplied :
                SimEffectKnowledge::ConfirmedApplied, failCheck ? kLegacyLocalPointerNull : 0));
        }
        for (size_t i=begin+2;i<begin+4;++i) {
            EXPECT_TRUE(ResultAt(i,SimEffectKnowledge::ConfirmedApplied,0));
        }
    }
    void DeliverSuccessfulCheckAndUpdate()
    {
        ASSERT_EQ(simPlatform_.simRequests_.size(), 2u);
        EXPECT_TRUE(ResultAt(0, SimEffectKnowledge::ConfirmedApplied, 0));
        EXPECT_TRUE(ResultAt(1, SimEffectKnowledge::ConfirmedApplied, 0));
        ASSERT_EQ(simPlatform_.simRequests_.size(), 4u);
        EXPECT_TRUE(ResultAt(2, SimEffectKnowledge::ConfirmedApplied, 0, true));
        EXPECT_TRUE(ResultAt(3, SimEffectKnowledge::ConfirmedApplied, 0, true));
        ASSERT_EQ(simPlatform_.simRequests_.size(), 6u);
    }
    bool ResultAt(size_t index, SimEffectKnowledge effect, int32_t legacyResult, bool notify=false,
        bool ended=true, bool reusable=true, bool verified=false)
    {
        const auto &sent=simPlatform_.simRequests_[index];
        const bool accepted=simRadio_.AcceptDeviceResult({sent.first,
            Result(sent.second,effect,legacyResult,notify),ended,reusable,verified,
            std::make_optional(static_cast<int32_t>(sent.first))});
        EXPECT_TRUE(simScheduler_.WaitOwnerIdle());
        return accepted;
    }
};

/**
 * @brief Asynchronous assignment fixture with a service-scoped retry scheduler.
 *
 * Teardown stops and joins the scheduler before releasing the shared service
 * so queued callbacks cannot access a destroyed sink.
 */
struct AsyncPrimaryTestFixture {
    SimSlotCatalog simCatalog_ {{
        {SimSlotId{0},SimEndpointKind::Physical,0,SimRadioDomainId{"m0"},SimVisibilityClass::Ordinary,false},
        {SimSlotId{1},SimEndpointKind::Physical,1,SimRadioDomainId{"m1"},SimVisibilityClass::Ordinary,false}}, {2,2,2,2,2}};
    StubRejectingAccountStore simAccountStore_;
    SimTopologyService simTopology_ {simCatalog_,simAccountStore_,SimRuntimeEpoch{6,2}};
    FakeAssignmentParameterPort simParameters_;
    SimAssignmentStoreAdapter simStore_ {simParameters_};
    RecordingRadioExecutionPort simRadio_;
    RecordingAssignmentOutputPort simOutput_;
    RecordingLegacyIntCompletionPort simCompletion_;
    std::shared_ptr<SimAssignmentService> simService_ = std::make_shared<SimAssignmentService>(
        simCatalog_, simStore_, simRadio_, simOutput_,
        simTopology_, simCompletion_, SimRuntimeEpoch {6, 2},
        SimAssignmentService::SimPrimarySwitchScope::ExistingBranches);
    std::shared_ptr<FakeRetryScheduler> simSchedulerOwner_=std::make_shared<FakeRetryScheduler>();
    FakeRetryScheduler &simScheduler_=*simSchedulerOwner_;
    SimBindingRef simTarget_;
    AsyncPrimaryTestFixture() { simService_->BindRetryScheduler(simSchedulerOwner_); }
    ~AsyncPrimaryTestFixture()
    {
        simScheduler_.StopAndJoin();
        simService_.reset();
    }
    bool StopAndDrain()
    {
        simScheduler_.StopAndJoin();
        return simService_ && simService_->StopAcceptingAndCancelScheduledRetries();
    }
    void Seed()
    {
        EXPECT_TRUE(simTopology_.AcceptSlotAssembly({0},true));
        EXPECT_TRUE(simTopology_.AcceptSlotAssembly({1},true));
        EXPECT_TRUE(simTopology_.AcceptStoredDiscovery(Discovery(0,1,"8900000000000000000"),
            Account({2},"8900000000000000000",{0}),Stored({2})).has_value());
        const auto found=simTopology_.AcceptStoredDiscovery(Discovery(1,2,kRaw1),
            Account({1},kRaw1,{1}),Stored({1}));
        ASSERT_TRUE(found.has_value());
        simTarget_=found.value_or(SimBindingRef{});
    }
    SimRequestId StartC1()
    {
        simRadio_.simDirectSupported_=false;
        Seed();
        return simScheduler_.OwnerCall([this, service=simService_] {
            return service->StartPrimarySwitch({SimSlotTarget{{1}},true,
                {SimSynchronousCompletionRoute{SimSynchronousWaitRef{51}},false},std::nullopt,simTarget_});
        });
    }
    void DeliverRound(size_t begin, bool failCheck=true)
    {
        for (size_t i=begin;i<begin+2;++i) {
            simScheduler_.OwnerCall([this, request=simRadio_.simRequests_[i], failCheck, service=simService_] {
                service->AcceptRadioStep(Result(request,
                    failCheck ? SimEffectKnowledge::ConfirmedNotApplied : SimEffectKnowledge::ConfirmedApplied,
                    failCheck ? kLegacyLocalPointerNull : 0));
            });
        }
        for (size_t i=begin+2;i<begin+4;++i) {
            simScheduler_.OwnerCall([this, request=simRadio_.simRequests_[i], service=simService_] {
                service->AcceptRadioStep(Result(request,SimEffectKnowledge::ConfirmedApplied,0));
            });
        }
    }
};

SimRadioSwitchResult Result(const SimRadioSwitchRequest &request, SimEffectKnowledge effect, int32_t legacyResult,
    bool notify)
{ return {request.simStep_,request.simTarget_,request.simExpectedBinding_,request.simProtocolSession_,request.simPhase_,notify,effect,legacyResult}; }
std::string Observation(const PrimaryServiceTestFixture &f,int api)
{
    std::set<uint32_t> sessions;
    for (const auto &request : f.simRadio_.simRequests_) { sessions.insert(request.simProtocolSession_); }
    const int retries = std::max(0, static_cast<int>(sessions.size()) - 1);
    std::string roles="[";
    for(size_t i=0;i<f.simOutput_.simRoles_.size();++i){roles+=(i?",":"");roles+="\""+f.simOutput_.simRoles_[i]+"\"";}
    roles+="]";
    return "{\"api_result\":"+std::to_string(api)+
        ",\"primary_role\":"+f.simParameters_.simValues_.at(kPrimary)+
        ",\"default_data_role\":"+f.simParameters_.simValues_.at(kData)+
        ",\"parameters\":{\"user_preference\":"+(f.simParameters_.simValues_.at(kPreference)=="true"?"true":"false")+
        ",\"primary_slot\":"+f.simParameters_.simValues_.at(kPrimary)+",\"primary_iccid\":\""+f.simParameters_.simValues_.at(kIccid)+
        "\",\"default_data_slot\":"+f.simParameters_.simValues_.at(kData)+"},\"notifications\":"+roles+
        ",\"device_switch_commands\":"+std::to_string(f.simRadio_.simRequests_.size())+
        ",\"retry_count\":"+std::to_string(retries)+
        ",\"switching\":"+(f.simService_.ReadLegacyAssignment().simPrimarySwitchInProgress_?"true":"false")+"}";
}
void VerifyBRequest(const PrimaryServiceTestFixture &f)
{
    ASSERT_EQ(f.simRadio_.simRequests_.size(),1u);
    EXPECT_EQ(f.simRadio_.simRequests_[0].simMode_,SimPrimarySwitchMode::WithoutModemRestart);
    EXPECT_EQ(f.simRadio_.simRequests_[0].simTarget_.simLegacySlotId_,1);
    EXPECT_TRUE(f.simOutput_.simRoles_.empty());
    EXPECT_EQ(f.simOutput_.simPhases_.front(),std::make_pair(std::string("start"),true));
    EXPECT_EQ(f.simParameters_.simValues_.at(kPrimary),"0");
    EXPECT_TRUE(f.simCompletion_.simResults_.empty());
}
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.BSuccessCommitsOnlyAfterMatchingReply
// business: Primary B/C1 协议及设备资源 / B Success Commits Only After Matching Reply
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::AcceptRadioStep → SimAssignmentService::AcceptPrimarySwitchTimeout
// test_doubles: RecordingRadioExecutionPort → SimRadioExecutionPort 或 FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(f.simOutput_.simPhases_.back(),std::make_pair(std::string("done"),true)) | EXPECT_EQ(roleVisible, true) | EXPECT_FALSE(f.simService_.ReadLegacyAssignment().primarySwitchInProgress)
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,BSuccessCommitsOnlyAfterMatchingReply)
{
    PrimaryServiceTestFixture f; const auto request=f.Start(); VerifyBRequest(f);
    SimGuard::ExercisePrimaryAsyncReplyGate([&](bool replyVisible, bool roleVisible) {
        if (!replyVisible) {
            EXPECT_TRUE(f.simCompletion_.simResults_.empty());
            EXPECT_TRUE(f.simOutput_.simRoles_.empty());
            EXPECT_EQ(f.simParameters_.simValues_.at(kPrimary),"0");
        } else {
            f.simService_.AcceptRadioStep(Result(f.simRadio_.simRequests_[0],SimEffectKnowledge::ConfirmedApplied,0));
            EXPECT_FALSE(f.simService_.AcceptPrimarySwitchTimeout(request,90000));
            EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{0}));
            EXPECT_EQ(f.simParameters_.simValues_.at(kPrimary),"1");
            EXPECT_EQ(f.simParameters_.simValues_.at(kData),"1");
            EXPECT_EQ(f.simParameters_.simValues_.at(kIccid),kEncoded1);
            EXPECT_EQ(f.simOutput_.simRoles_,(std::vector<std::string>{"primary","data"}));
            EXPECT_EQ(f.simOutput_.simPhases_.back(),std::make_pair(std::string("done"),true));
            EXPECT_EQ(f.simRadio_.simEnded_,1u);
            EXPECT_EQ(roleVisible, true);
        }
    });
    EXPECT_FALSE(f.simService_.ReadLegacyAssignment().simPrimarySwitchInProgress_);
    RecordProperty("scenario_id","SIM028-LEGACY-B-SUCCESS-DUAL-PRIMARY0");
    RecordProperty("primary_observation",Observation(f,0));
    RecordProperty("validation_level","async_business");
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.ResourceBarrierCheckingBlocksSendUntilInitialRecovery
// business: Primary B/C1 协议及设备资源 / Resource Barrier Checking Blocks Send Until Initial Recovery
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: component_integration
// entry_type: direct_component
// production_entry: SimResourceRadioRuntime::SwitchPrimaryRadio
// production_source: device/resource/resource_radio_runtime.cpp
// call_chain: SimResourceRadioRuntime::SwitchPrimaryRadio
// test_doubles: RecordingRadioExecutionPort → SimRadioExecutionPort 或 FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(radio.ReadResourceState(key),SimResourceState::Checking) | EXPECT_EQ(radio.ReadResourceState(key),SimResourceState::Available)
// breakpoints: device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::SwitchPrimaryRadio
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,ResourceBarrierCheckingBlocksSendUntilInitialRecovery)
{
    SimSlotCatalog catalog {{
        {SimSlotId{0},SimEndpointKind::Physical,0,SimRadioDomainId{"m0"},SimVisibilityClass::Ordinary,false},
        {SimSlotId{1},SimEndpointKind::Physical,1,SimRadioDomainId{"m1"},SimVisibilityClass::Ordinary,false}}, {2,2,2,2,2}};
    FakeRadioPlatformPort platform;
    const SimResourceKey key {"host-primary-radio:checking"};
    SimResourceBarrier barrier({6,2});
    ASSERT_TRUE(barrier.RegisterForInitialCheck(key));
    SimResourceRadioRuntime radio(barrier,platform,{key},SimResourceRadioRuntime::Mode::Execute);
    class RecordingRadioResultSink final : public SimRadioResultSink {
    public:
        void AcceptRadioStep(const SimRadioSwitchResult &) override {}
        void AcceptLateRadioEvidence(const SimRadioSwitchResult &) override {}
    };
    auto sink=std::make_shared<RecordingRadioResultSink>();
    radio.BindResultSink(sink);
    const SimRadioSwitchRequest request {{SimRequestId{1,{6,2},SimRequestOwner::Assignment},2,0},
        {1},{"m1"},SimPrimarySwitchMode::WithoutModemRestart,std::nullopt,1,0,1};
    EXPECT_EQ(radio.ReadResourceState(key),SimResourceState::Checking);
    radio.SwitchPrimaryRadio(request, kOnlyRadioQualification);
    EXPECT_TRUE(platform.simRequests_.empty());
    EXPECT_FALSE(radio.Initialize(key,{{6,2},false,true}));
    EXPECT_TRUE(radio.Initialize(key,{{6,2},true,true}));
    EXPECT_EQ(radio.ReadResourceState(key),SimResourceState::Available);
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.HostLifecycleOldHandleRejectedAndAcceptedRequestCompletes
// business: Primary B/C1 协议及设备资源 / Host Lifecycle Old Handle Rejected And Accepted Request Completes
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: component_integration
// entry_type: direct_component
// production_entry: SimPrimaryHostLifecycle::StopAcceptingAndDrain
// production_source: infrastructure/assembly/primary_host_lifecycle.cpp
// call_chain: SimPrimaryHostLifecycle::StopAcceptingAndDrain ⇢ 后续输入/回执：SimAssignmentService::StartPrimarySwitch
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_TRUE(f.ResultAt(0,SimEffectKnowledge::ConfirmedApplied,0)) | EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{-1,0})) | EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Available)
// breakpoints: infrastructure/assembly/primary_host_lifecycle.cpp#SimPrimaryHostLifecycle::StopAcceptingAndDrain
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,HostLifecycleOldHandleRejectedAndAcceptedRequestCompletes)
{
    RadioResourceTestFixture f;
    const auto request=f.Start(false);
    ASSERT_EQ(f.simPlatform_.simRequests_.size(),1u);
    SimPrimaryHostLifecycle lifecycle(f.simService_,f.simRadio_,f.simScheduler_,f.simSchedulerOwner_);
    f.simScheduler_.BlockOwnerQueue();
    EXPECT_EQ(lifecycle.StopAcceptingAndDrain(),
        SimPrimaryHostLifecycle::DrainResult::CallbacksStillInFlight);
    f.simScheduler_.ReleaseOwnerQueue();
    EXPECT_TRUE(f.simScheduler_.WaitOwnerIdle());
    EXPECT_TRUE(f.simService_->IsStoppingPrimaryRequests());
    f.simService_->StartPrimarySwitch({SimSlotTarget{{1}},true,
        {SimSynchronousCompletionRoute{SimSynchronousWaitRef{65}},false},std::nullopt,f.simTarget_});
    EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{-1}));
    EXPECT_TRUE(f.ResultAt(0,SimEffectKnowledge::ConfirmedApplied,0));
    ASSERT_TRUE(f.simScheduler_.WaitOwnerIdle());
    EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{-1,0}));
    EXPECT_EQ(lifecycle.StopAcceptingAndDrain(),SimPrimaryHostLifecycle::DrainResult::Drained);
    EXPECT_TRUE(lifecycle.IsStopped());
    EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Available);
    EXPECT_EQ(f.simPlatform_.simRequests_.front().second.simStep_.simRequest_,request);
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.HostLifecycleCloseIntentRejectsStartBeforeOwnerSeal
// business: Primary B/C1 协议及设备资源 / Host Lifecycle Close Intent Rejects Start Before Owner Seal
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: component_integration
// entry_type: direct_component
// production_entry: SimPrimaryHostLifecycle::StopAcceptingAndDrain
// production_source: infrastructure/assembly/primary_host_lifecycle.cpp
// call_chain: SimPrimaryHostLifecycle::StopAcceptingAndDrain ⇢ 后续输入/回执：SimAssignmentService::StartPrimarySwitch → SimResourceRadioRuntime::AcceptDeviceResult
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{-1})) | EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{-1,0}))
// breakpoints: infrastructure/assembly/primary_host_lifecycle.cpp#SimPrimaryHostLifecycle::StopAcceptingAndDrain
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,HostLifecycleCloseIntentRejectsStartBeforeOwnerSeal)
{
    RadioResourceTestFixture f;
    const auto request=f.Start(false);
    f.simScheduler_.BlockOwnerQueue();
    SimPrimaryHostLifecycle lifecycle(f.simService_,f.simRadio_,f.simScheduler_,f.simSchedulerOwner_);
    auto close=std::async(std::launch::async,[&] { return lifecycle.StopAcceptingAndDrain(); });
    EXPECT_EQ(close.get(),SimPrimaryHostLifecycle::DrainResult::CallbacksStillInFlight);
    EXPECT_TRUE(f.simService_->IsStoppingPrimaryRequests());
    const auto rejected=f.simService_->StartPrimarySwitch({SimSlotTarget{{1}},true,
        {SimSynchronousCompletionRoute{SimSynchronousWaitRef{71}},false},std::nullopt,f.simTarget_});
    EXPECT_NE(rejected.simValue_,request.simValue_);
    EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{-1}));
    const auto &sent=f.simPlatform_.simRequests_[0];
    EXPECT_TRUE(f.simRadio_.AcceptDeviceResult({sent.first,
        Result(sent.second,SimEffectKnowledge::ConfirmedApplied,0),true,true,false,
        std::make_optional(static_cast<int32_t>(sent.first))}));
    f.simScheduler_.ReleaseOwnerQueue();
    ASSERT_TRUE(f.simScheduler_.WaitOwnerIdle());
    EXPECT_EQ(lifecycle.StopAcceptingAndDrain(),SimPrimaryHostLifecycle::DrainResult::Drained);
    EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{-1,0}));
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.HostLifecyclePostedSealOutlivesCoordinator
// business: Primary B/C1 协议及设备资源 / Host Lifecycle Posted Seal Outlives Coordinator
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: component_integration
// entry_type: direct_component
// production_entry: SimPrimaryHostLifecycle::StopAcceptingAndDrain
// production_source: infrastructure/assembly/primary_host_lifecycle.cpp
// call_chain: SimPrimaryHostLifecycle::StopAcceptingAndDrain
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: ASSERT_TRUE(f.simScheduler_.WaitOwnerIdle()) | EXPECT_TRUE(f.simService_->IsStoppingPrimaryRequests())
// breakpoints: infrastructure/assembly/primary_host_lifecycle.cpp#SimPrimaryHostLifecycle::StopAcceptingAndDrain
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,HostLifecyclePostedSealOutlivesCoordinator)
{
    RadioResourceTestFixture f;
    f.simScheduler_.BlockOwnerQueue();
    auto lifecycle=std::make_unique<SimPrimaryHostLifecycle>(f.simService_,f.simRadio_,
        f.simScheduler_,f.simSchedulerOwner_);
    EXPECT_EQ(lifecycle->StopAcceptingAndDrain(),
        SimPrimaryHostLifecycle::DrainResult::CallbacksStillInFlight);
    lifecycle.reset();
    f.simScheduler_.ReleaseOwnerQueue();
    ASSERT_TRUE(f.simScheduler_.WaitOwnerIdle());
    EXPECT_TRUE(f.simService_->IsStoppingPrimaryRequests());
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.HostLifecycleConcurrentStopCannotDrainBeforeSeals
// business: Primary B/C1 协议及设备资源 / Host Lifecycle Concurrent Stop Cannot Drain Before Seals
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: component_integration
// entry_type: direct_component
// production_entry: SimPrimaryHostLifecycle::StopAcceptingAndDrain
// production_source: infrastructure/assembly/primary_host_lifecycle.cpp
// call_chain: SimPrimaryHostLifecycle::StopAcceptingAndDrain
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: ASSERT_TRUE(f.simScheduler_.WaitStopEntered()) | ASSERT_TRUE(f.simScheduler_.WaitOwnerIdle())
// breakpoints: infrastructure/assembly/primary_host_lifecycle.cpp#SimPrimaryHostLifecycle::StopAcceptingAndDrain
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,HostLifecycleConcurrentStopCannotDrainBeforeSeals)
{
    RadioResourceTestFixture f;
    SimPrimaryHostLifecycle lifecycle(f.simService_,f.simRadio_,f.simScheduler_,f.simSchedulerOwner_);
    // Hold the posted Owner seal even after the external scheduler gate opens.
    f.simScheduler_.BlockOwnerQueue();
    f.simScheduler_.BlockStopGate();
    auto first=std::async(std::launch::async,[&] { return lifecycle.StopAcceptingAndDrain(); });
    ASSERT_TRUE(f.simScheduler_.WaitStopEntered());
    auto second=std::async(std::launch::async,[&] { return lifecycle.StopAcceptingAndDrain(); });
    EXPECT_EQ(second.get(),SimPrimaryHostLifecycle::DrainResult::CallbacksStillInFlight);
    f.simScheduler_.ReleaseStopGate();
    EXPECT_EQ(first.get(),SimPrimaryHostLifecycle::DrainResult::CallbacksStillInFlight);
    f.simScheduler_.ReleaseOwnerQueue();
    ASSERT_TRUE(f.simScheduler_.WaitOwnerIdle());
    EXPECT_EQ(lifecycle.StopAcceptingAndDrain(),SimPrimaryHostLifecycle::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.HostLifecycleConcurrentStopHasOneCleaner
// business: Primary B/C1 协议及设备资源 / Host Lifecycle Concurrent Stop Has One Cleaner
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: component_integration
// entry_type: direct_component
// production_entry: SimPrimaryHostLifecycle::StopAcceptingAndDrain
// production_source: infrastructure/assembly/primary_host_lifecycle.cpp
// call_chain: SimPrimaryHostLifecycle::StopAcceptingAndDrain
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_TRUE(f.simService_->IsStoppingPrimaryRequests()) | ASSERT_TRUE(f.simScheduler_.WaitOwnerIdle()) | EXPECT_TRUE(f.ResultAt(0,SimEffectKnowledge::ConfirmedApplied,0))
// breakpoints: infrastructure/assembly/primary_host_lifecycle.cpp#SimPrimaryHostLifecycle::StopAcceptingAndDrain
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,HostLifecycleConcurrentStopHasOneCleaner)
{
    RadioResourceTestFixture f;
    f.Start(false);
    SimPrimaryHostLifecycle lifecycle(f.simService_,f.simRadio_,f.simScheduler_,f.simSchedulerOwner_);
    f.simScheduler_.BlockOwnerQueue();
    auto first=std::async(std::launch::async,[&] { return lifecycle.StopAcceptingAndDrain(); });
    auto second=std::async(std::launch::async,[&] { return lifecycle.StopAcceptingAndDrain(); });
    EXPECT_EQ(first.get(),SimPrimaryHostLifecycle::DrainResult::CallbacksStillInFlight);
    EXPECT_EQ(second.get(),SimPrimaryHostLifecycle::DrainResult::CallbacksStillInFlight);
    EXPECT_TRUE(f.simService_->IsStoppingPrimaryRequests());
    f.simScheduler_.ReleaseOwnerQueue();
    ASSERT_TRUE(f.simScheduler_.WaitOwnerIdle());
    EXPECT_TRUE(f.simService_->IsStoppingPrimaryRequests());
    EXPECT_TRUE(f.ResultAt(0,SimEffectKnowledge::ConfirmedApplied,0));
    ASSERT_TRUE(f.simScheduler_.WaitOwnerIdle());
    EXPECT_EQ(lifecycle.StopAcceptingAndDrain(),SimPrimaryHostLifecycle::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.HostLifecycleOwnerDispatchFailureIsNotDeviceDrain
// business: Primary B/C1 协议及设备资源 / Host Lifecycle Owner Dispatch Failure Is Not Device Drain
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: component_integration
// entry_type: direct_component
// production_entry: SimPrimaryHostLifecycle::StopAcceptingAndDrain
// production_source: infrastructure/assembly/primary_host_lifecycle.cpp
// call_chain: SimPrimaryHostLifecycle::StopAcceptingAndDrain
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_FALSE(f.ResultAt(0,SimEffectKnowledge::ConfirmedApplied,0)) | EXPECT_TRUE(f.simRadio_.DeviceResourcesDrained())
// breakpoints: infrastructure/assembly/primary_host_lifecycle.cpp#SimPrimaryHostLifecycle::StopAcceptingAndDrain
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,HostLifecycleOwnerDispatchFailureIsNotDeviceDrain)
{
    RadioResourceTestFixture f;
    f.Start(false);
    SimPrimaryHostLifecycle lifecycle(f.simService_,f.simRadio_,f.simScheduler_,f.simSchedulerOwner_);
    f.simScheduler_.simRejectOwnerDispatch_=true;
    EXPECT_FALSE(f.ResultAt(0,SimEffectKnowledge::ConfirmedApplied,0));
    EXPECT_TRUE(f.simRadio_.DeviceResourcesDrained());
    f.simScheduler_.simRejectOwnerDispatch_=false;
    EXPECT_EQ(lifecycle.StopAcceptingAndDrain(),
        SimPrimaryHostLifecycle::DrainResult::CallbacksStillInFlight);
    ASSERT_TRUE(f.simScheduler_.WaitOwnerIdle());
    f.simScheduler_.simRejectOwnerDispatch_=false;
    EXPECT_TRUE(f.simRadio_.FlushOwnerDeliveries());
    ASSERT_TRUE(f.simScheduler_.WaitOwnerIdle());
    EXPECT_TRUE(f.simRadio_.OwnerCallbacksDrained());
    EXPECT_EQ(f.simScheduler_.Audit().simPending_,0u);
    EXPECT_EQ(f.simScheduler_.Audit().simRunning_,0u);
    EXPECT_EQ(lifecycle.StopAcceptingAndDrain(),SimPrimaryHostLifecycle::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.HostLifecycleStopOnEmptyHostIsIdempotent
// business: Primary B/C1 协议及设备资源 / Host Lifecycle Stop On Empty Host Is Idempotent
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: component_integration
// entry_type: direct_component
// production_entry: SimPrimaryHostLifecycle::StopAcceptingAndDrain
// production_source: infrastructure/assembly/primary_host_lifecycle.cpp
// call_chain: SimPrimaryHostLifecycle::StopAcceptingAndDrain
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: ASSERT_TRUE(f.simScheduler_.WaitOwnerIdle()) | EXPECT_TRUE(lifecycle.IsStopped()) | EXPECT_TRUE(f.simRadio_.DeviceResourcesDrained())
// breakpoints: infrastructure/assembly/primary_host_lifecycle.cpp#SimPrimaryHostLifecycle::StopAcceptingAndDrain
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,HostLifecycleStopOnEmptyHostIsIdempotent)
{
    RadioResourceTestFixture f;
    SimPrimaryHostLifecycle lifecycle(f.simService_,f.simRadio_,f.simScheduler_,f.simSchedulerOwner_);
    f.simScheduler_.BlockOwnerQueue();
    EXPECT_EQ(lifecycle.StopAcceptingAndDrain(),SimPrimaryHostLifecycle::DrainResult::CallbacksStillInFlight);
    f.simScheduler_.ReleaseOwnerQueue();
    ASSERT_TRUE(f.simScheduler_.WaitOwnerIdle());
    EXPECT_EQ(lifecycle.StopAcceptingAndDrain(),SimPrimaryHostLifecycle::DrainResult::Drained);
    EXPECT_EQ(lifecycle.StopAcceptingAndDrain(),SimPrimaryHostLifecycle::DrainResult::Drained);
    EXPECT_TRUE(lifecycle.IsStopped());
    EXPECT_TRUE(f.simRadio_.DeviceResourcesDrained());
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.HostLifecycleCancelsQueuedRetryAndOldEpochCannotRun
// business: Primary B/C1 协议及设备资源 / Host Lifecycle Cancels Queued Retry And Old Epoch Cannot Run
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: component_integration
// entry_type: direct_component
// production_entry: SimPrimaryHostLifecycle::StopAcceptingAndDrain
// production_source: infrastructure/assembly/primary_host_lifecycle.cpp
// call_chain: SimPrimaryHostLifecycle::StopAcceptingAndDrain
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_FALSE(f.simScheduler_.PostOwner([&] { ADD_FAILURE(); })) | EXPECT_FALSE(f.simService_->AcceptScheduledProtocolRetry({request,1,1})) | EXPECT_EQ(f.simPlatform_.simRequests_.size(),4u)
// breakpoints: infrastructure/assembly/primary_host_lifecycle.cpp#SimPrimaryHostLifecycle::StopAcceptingAndDrain
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,HostLifecycleCancelsQueuedRetryAndOldEpochCannotRun)
{
    RadioResourceTestFixture f;
    const auto request=f.Start(true);
    f.DeliverRound(0);
    EXPECT_EQ(f.simScheduler_.Audit().simScheduled_,1u);
    SimPrimaryHostLifecycle lifecycle(f.simService_,f.simRadio_,f.simScheduler_,f.simSchedulerOwner_);
    f.simScheduler_.BlockOwnerQueue();
    EXPECT_EQ(lifecycle.StopAcceptingAndDrain(),SimPrimaryHostLifecycle::DrainResult::CallbacksStillInFlight);
    f.simScheduler_.ReleaseOwnerQueue();
    ASSERT_TRUE(f.simScheduler_.WaitOwnerIdle());
    EXPECT_EQ(lifecycle.StopAcceptingAndDrain(),SimPrimaryHostLifecycle::DrainResult::Drained);
    EXPECT_FALSE(f.simScheduler_.PostOwner([&] { ADD_FAILURE(); }));
    EXPECT_FALSE(f.simService_->AcceptScheduledProtocolRetry({request,1,1}));
    EXPECT_EQ(f.simPlatform_.simRequests_.size(),4u);
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.HostLifecycleStopRequestedFromOwnerCallbackDoesNotJoinSelf
// business: Primary B/C1 协议及设备资源 / Host Lifecycle Stop Requested From Owner Callback Does Not Join Self
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: component_integration
// entry_type: direct_component
// production_entry: SimPrimaryHostLifecycle::StopAcceptingAndDrain
// production_source: infrastructure/assembly/primary_host_lifecycle.cpp
// call_chain: SimPrimaryHostLifecycle::StopAcceptingAndDrain
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: ASSERT_TRUE(f.simScheduler_.PostRadioOwnerTask([&] { result.set_value(lifecycle.StopAcceptingAndDrain()); })) | EXPECT_TRUE(f.ResultAt(0,SimEffectKnowledge::ConfirmedApplied,0))
// breakpoints: infrastructure/assembly/primary_host_lifecycle.cpp#SimPrimaryHostLifecycle::StopAcceptingAndDrain
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,HostLifecycleStopRequestedFromOwnerCallbackDoesNotJoinSelf)
{
    RadioResourceTestFixture f;
    f.Start(false);
    SimPrimaryHostLifecycle lifecycle(f.simService_,f.simRadio_,f.simScheduler_,f.simSchedulerOwner_);
    std::promise<SimPrimaryHostLifecycle::DrainResult> result;
    ASSERT_TRUE(f.simScheduler_.PostRadioOwnerTask([&] {
        result.set_value(lifecycle.StopAcceptingAndDrain());
    }).ConfirmedQueued());
    auto future=result.get_future();
    ASSERT_EQ(future.wait_for(std::chrono::seconds(3)),std::future_status::ready);
    EXPECT_EQ(future.get(),SimPrimaryHostLifecycle::DrainResult::CallbacksStillInFlight);
    ASSERT_TRUE(f.simScheduler_.WaitOwnerIdle());
    EXPECT_TRUE(f.simService_->IsStoppingPrimaryRequests());
    EXPECT_TRUE(f.ResultAt(0,SimEffectKnowledge::ConfirmedApplied,0));
    EXPECT_EQ(lifecycle.StopAcceptingAndDrain(),SimPrimaryHostLifecycle::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.HostLifecycleDoesNotStopUnrelatedSharedRilConsumer
// business: Primary B/C1 协议及设备资源 / Host Lifecycle Does Not Stop Unrelated Shared Ril Consumer
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: component_integration
// entry_type: direct_component
// production_entry: SimPrimaryHostLifecycle::StopAcceptingAndDrain
// production_source: infrastructure/assembly/primary_host_lifecycle.cpp
// call_chain: SimPrimaryHostLifecycle::StopAcceptingAndDrain
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(f.simPlatform_.unrelatedRilRequests,1u) | EXPECT_EQ(request.epoch,SimRuntimeEpoch({6,2})) | EXPECT_EQ(f.simPlatform_.simRequests_.size(),1u)
// breakpoints: infrastructure/assembly/primary_host_lifecycle.cpp#SimPrimaryHostLifecycle::StopAcceptingAndDrain
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,HostLifecycleDoesNotStopUnrelatedSharedRilConsumer)
{
    RadioResourceTestFixture f;
    const auto request=f.Start(false);
    SimPrimaryHostLifecycle lifecycle(f.simService_,f.simRadio_,f.simScheduler_,f.simSchedulerOwner_);
    f.simScheduler_.BlockOwnerQueue();
    EXPECT_EQ(lifecycle.StopAcceptingAndDrain(),
        SimPrimaryHostLifecycle::DrainResult::CallbacksStillInFlight);
    f.simScheduler_.ReleaseOwnerQueue();
    ASSERT_TRUE(f.simScheduler_.WaitOwnerIdle());
    EXPECT_EQ(lifecycle.StopAcceptingAndDrain(),
        SimPrimaryHostLifecycle::DrainResult::DeviceEffectsUnresolved);
    f.simPlatform_.simOnSynchronousResponse_={};
    EXPECT_TRUE(f.simPlatform_.SubmitUnrelatedRilRequest());
    EXPECT_EQ(f.simPlatform_.simUnrelatedRilRequests_,1u);
    EXPECT_EQ(request.simEpoch_,SimRuntimeEpoch({6,2}));
    EXPECT_EQ(f.simPlatform_.simRequests_.size(),1u);
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.HostLifecycleOldAndNewInstancesRemainIsolated
// business: Primary B/C1 协议及设备资源 / Host Lifecycle Old And New Instances Remain Isolated
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: component_integration
// entry_type: direct_component
// production_entry: SimPrimaryHostLifecycle::StopAcceptingAndDrain
// production_source: infrastructure/assembly/primary_host_lifecycle.cpp
// call_chain: SimPrimaryHostLifecycle::StopAcceptingAndDrain
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_TRUE(oldHost.ResultAt(0,SimEffectKnowledge::ConfirmedApplied,0)) | EXPECT_TRUE(newHost.ResultAt(0,SimEffectKnowledge::ConfirmedApplied,0)) | EXPECT_EQ(newHost.completion.results,(std::vector<int32_t>{0}))
// breakpoints: infrastructure/assembly/primary_host_lifecycle.cpp#SimPrimaryHostLifecycle::StopAcceptingAndDrain
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,HostLifecycleOldAndNewInstancesRemainIsolated)
{
    RadioResourceTestFixture oldHost;
    oldHost.Start(false);
    SimPrimaryHostLifecycle oldLifecycle(oldHost.simService_,oldHost.simRadio_,
        oldHost.simScheduler_,oldHost.simSchedulerOwner_);
    oldHost.simScheduler_.BlockOwnerQueue();
    EXPECT_EQ(oldLifecycle.StopAcceptingAndDrain(),
        SimPrimaryHostLifecycle::DrainResult::CallbacksStillInFlight);
    oldHost.simScheduler_.ReleaseOwnerQueue();
    ASSERT_TRUE(oldHost.simScheduler_.WaitOwnerIdle());
    EXPECT_TRUE(oldHost.ResultAt(0,SimEffectKnowledge::ConfirmedApplied,0));
    EXPECT_EQ(oldLifecycle.StopAcceptingAndDrain(),SimPrimaryHostLifecycle::DrainResult::Drained);

    RadioResourceTestFixture newHost;
    newHost.Start(false);
    ASSERT_EQ(newHost.simPlatform_.simRequests_.size(),1u);
    EXPECT_TRUE(newHost.ResultAt(0,SimEffectKnowledge::ConfirmedApplied,0));
    EXPECT_EQ(newHost.simCompletion_.simResults_,(std::vector<int32_t>{0}));
    EXPECT_FALSE(newHost.simService_->IsStoppingPrimaryRequests());
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.HostLifecycleStopDuringC1CheckPreservesMemberResponsibility
// business: Primary B/C1 协议及设备资源 / Host Lifecycle Stop During C1 Check Preserves Member Responsibility
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: component_integration
// entry_type: direct_component
// production_entry: SimPrimaryHostLifecycle::StopAcceptingAndDrain
// production_source: infrastructure/assembly/primary_host_lifecycle.cpp
// call_chain: SimPrimaryHostLifecycle::StopAcceptingAndDrain
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_TRUE(f.ResultAt(0,SimEffectKnowledge::ConfirmedApplied,0)) | EXPECT_TRUE(f.ResultAt(1,SimEffectKnowledge::ConfirmedApplied,0))
// breakpoints: infrastructure/assembly/primary_host_lifecycle.cpp#SimPrimaryHostLifecycle::StopAcceptingAndDrain
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,HostLifecycleStopDuringC1CheckPreservesMemberResponsibility)
{
    RadioResourceTestFixture f;
    f.Start(true);
    ASSERT_EQ(f.simPlatform_.simRequests_.size(),2u);
    SimPrimaryHostLifecycle lifecycle(f.simService_,f.simRadio_,f.simScheduler_,f.simSchedulerOwner_);
    f.simScheduler_.BlockOwnerQueue();
    EXPECT_EQ(lifecycle.StopAcceptingAndDrain(),
        SimPrimaryHostLifecycle::DrainResult::CallbacksStillInFlight);
    f.simScheduler_.ReleaseOwnerQueue();
    ASSERT_TRUE(f.simScheduler_.WaitOwnerIdle());
    EXPECT_TRUE(f.ResultAt(0,SimEffectKnowledge::ConfirmedApplied,0));
    EXPECT_EQ(lifecycle.StopAcceptingAndDrain(),
        SimPrimaryHostLifecycle::DrainResult::DeviceEffectsUnresolved);
    EXPECT_TRUE(f.ResultAt(1,SimEffectKnowledge::ConfirmedApplied,0));
    EXPECT_TRUE(f.simService_->HasPendingDeviceEffects());
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.HostLifecycleStopAndExternalResultRaceCompletesOnce
// business: Primary B/C1 协议及设备资源 / Host Lifecycle Stop And External Result Race Completes Once
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: component_integration
// entry_type: direct_component
// production_entry: SimPrimaryHostLifecycle::StopAcceptingAndDrain
// production_source: infrastructure/assembly/primary_host_lifecycle.cpp
// call_chain: SimPrimaryHostLifecycle::StopAcceptingAndDrain ⇢ 后续输入/回执：SimAssignmentService::AcceptRadioStep → SimAssignmentService::AcceptPrimarySwitchTimeout
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_FALSE(service->AcceptPrimarySwitchTimeout(result.step.request,0)) | EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{0}))
// breakpoints: infrastructure/assembly/primary_host_lifecycle.cpp#SimPrimaryHostLifecycle::StopAcceptingAndDrain
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,HostLifecycleStopAndExternalResultRaceCompletesOnce)
{
    RadioResourceTestFixture f;
    f.Start(false);
    SimPrimaryHostLifecycle lifecycle(f.simService_,f.simRadio_,f.simScheduler_,f.simSchedulerOwner_);
    f.simScheduler_.BlockStopGate();
    auto stop=std::async(std::launch::async,[&] { return lifecycle.StopAcceptingAndDrain(); });
    ASSERT_TRUE(f.simScheduler_.WaitStopEntered());
    ASSERT_TRUE(f.simService_->IsStoppingPrimaryRequests());
    const auto result=Result(f.simPlatform_.simRequests_[0].second,
        SimEffectKnowledge::ConfirmedApplied,0);
    auto ownerResult=std::async(std::launch::async,[&, service=f.simService_] {
        service->AcceptRadioStep(result);
        service->AcceptRadioStep(result);
    });
    auto timeout=std::async(std::launch::async,[&, service=f.simService_] {
        EXPECT_FALSE(service->AcceptPrimarySwitchTimeout(result.simStep_.simRequest_,0));
    });
    ownerResult.get(); timeout.get();
    f.simScheduler_.BlockOwnerQueue();
    f.simScheduler_.ReleaseStopGate();
    EXPECT_EQ(stop.get(),SimPrimaryHostLifecycle::DrainResult::CallbacksStillInFlight);
    f.simScheduler_.ReleaseOwnerQueue();
    ASSERT_TRUE(f.simScheduler_.WaitOwnerIdle());
    EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{0}));
    EXPECT_FALSE(f.simService_->HasPendingDeviceEffects());
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.HostLifecycleStopAndLateEvidencePreserveOriginalCompletion
// business: Primary B/C1 协议及设备资源 / Host Lifecycle Stop And Late Evidence Preserve Original Completion
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: component_integration
// entry_type: direct_component
// production_entry: SimPrimaryHostLifecycle::StopAcceptingAndDrain
// production_source: infrastructure/assembly/primary_host_lifecycle.cpp
// call_chain: SimPrimaryHostLifecycle::StopAcceptingAndDrain ⇢ 后续输入/回执：SimAssignmentService::AcceptRadioStep → SimAssignmentService::AcceptLateRadioEvidence
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: ASSERT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{83886087})) | EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{83886087}))
// breakpoints: infrastructure/assembly/primary_host_lifecycle.cpp#SimPrimaryHostLifecycle::StopAcceptingAndDrain
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,HostLifecycleStopAndLateEvidencePreserveOriginalCompletion)
{
    RadioResourceTestFixture f;
    f.Start(false);
    const auto unknown=Result(f.simPlatform_.simRequests_[0].second,SimEffectKnowledge::Unknown,83886087);
    f.simService_->AcceptRadioStep(unknown);
    ASSERT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{83886087}));
    SimPrimaryHostLifecycle lifecycle(f.simService_,f.simRadio_,f.simScheduler_,f.simSchedulerOwner_);
    f.simScheduler_.BlockStopGate();
    auto stop=std::async(std::launch::async,[&] { return lifecycle.StopAcceptingAndDrain(); });
    ASSERT_TRUE(f.simScheduler_.WaitStopEntered());
    auto late=std::async(std::launch::async,[&, service=f.simService_] {
        service->AcceptLateRadioEvidence(Result(f.simPlatform_.simRequests_[0].second,
            SimEffectKnowledge::ConfirmedApplied,0));
    });
    late.get();
    f.simScheduler_.BlockOwnerQueue();
    f.simScheduler_.ReleaseStopGate();
    EXPECT_EQ(stop.get(),SimPrimaryHostLifecycle::DrainResult::CallbacksStillInFlight);
    f.simScheduler_.ReleaseOwnerQueue();
    ASSERT_TRUE(f.simScheduler_.WaitOwnerIdle());
    EXPECT_EQ(lifecycle.StopAcceptingAndDrain(),
        SimPrimaryHostLifecycle::DrainResult::DeviceEffectsUnresolved);
    EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{83886087}));
    EXPECT_TRUE(f.simService_->HasPendingDeviceEffects());
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.HostLifecycleHandoffUnknownKeepsDeviceResponsibility
// business: Primary B/C1 协议及设备资源 / Host Lifecycle Handoff Unknown Keeps Device Responsibility
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: component_integration
// entry_type: direct_component
// production_entry: SimPrimaryHostLifecycle::StopAcceptingAndDrain
// production_source: infrastructure/assembly/primary_host_lifecycle.cpp
// call_chain: SimPrimaryHostLifecycle::StopAcceptingAndDrain
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Quarantined) | EXPECT_TRUE(f.simRadio_.ReadResourceState(f.simKey_))
// breakpoints: infrastructure/assembly/primary_host_lifecycle.cpp#SimPrimaryHostLifecycle::StopAcceptingAndDrain
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,HostLifecycleHandoffUnknownKeepsDeviceResponsibility)
{
    RadioResourceTestFixture f;
    f.simPlatform_.simSubmitAllowed_=false;
    f.Start(false);
    EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Quarantined);
    SimPrimaryHostLifecycle lifecycle(f.simService_,f.simRadio_,f.simScheduler_,f.simSchedulerOwner_);
    f.simScheduler_.BlockOwnerQueue();
    EXPECT_EQ(lifecycle.StopAcceptingAndDrain(),
        SimPrimaryHostLifecycle::DrainResult::CallbacksStillInFlight);
    f.simScheduler_.ReleaseOwnerQueue();
    ASSERT_TRUE(f.simScheduler_.WaitOwnerIdle());
    EXPECT_EQ(lifecycle.StopAcceptingAndDrain(),
        SimPrimaryHostLifecycle::DrainResult::DeviceEffectsUnresolved);
    EXPECT_TRUE(f.simService_->HasPendingDeviceEffects());
    EXPECT_TRUE(f.simRadio_.ReadResourceState(f.simKey_));
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.HostLifecycleQuarantinedResultIsNotDrained
// business: Primary B/C1 协议及设备资源 / Host Lifecycle Quarantined Result Is Not Drained
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: component_integration
// entry_type: direct_component
// production_entry: SimPrimaryHostLifecycle::StopAcceptingAndDrain
// production_source: infrastructure/assembly/primary_host_lifecycle.cpp
// call_chain: SimPrimaryHostLifecycle::StopAcceptingAndDrain
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_FALSE(f.ResultAt(0,SimEffectKnowledge::ConfirmedApplied,0,false,false,false)) | EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Quarantined)
// breakpoints: infrastructure/assembly/primary_host_lifecycle.cpp#SimPrimaryHostLifecycle::StopAcceptingAndDrain
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,HostLifecycleQuarantinedResultIsNotDrained)
{
    RadioResourceTestFixture f;
    f.Start(false);
    SimPrimaryHostLifecycle lifecycle(f.simService_,f.simRadio_,f.simScheduler_,f.simSchedulerOwner_);
    f.simScheduler_.BlockOwnerQueue();
    EXPECT_EQ(lifecycle.StopAcceptingAndDrain(),
        SimPrimaryHostLifecycle::DrainResult::CallbacksStillInFlight);
    f.simScheduler_.ReleaseOwnerQueue();
    ASSERT_TRUE(f.simScheduler_.WaitOwnerIdle());
    EXPECT_FALSE(f.ResultAt(0,SimEffectKnowledge::ConfirmedApplied,0,false,false,false));
    EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Quarantined);
    EXPECT_EQ(lifecycle.StopAcceptingAndDrain(),
        SimPrimaryHostLifecycle::DrainResult::DeviceEffectsUnresolved);
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.ResourceHandoffAcceptedRequiresExpectedSerial
// business: Primary B/C1 协议及设备资源 / Resource Handoff Accepted Requires Expected Serial
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: component_integration
// entry_type: direct_component
// production_entry: SimResourceRadioRuntime::SwitchPrimaryRadio
// production_source: device/resource/resource_radio_runtime.cpp
// call_chain: SimResourceRadioRuntime::SwitchPrimaryRadio
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(f.simRadio_.SwitchPrimaryRadio(request, kOnlyRadioQualification), SimRadioSubmitDisposition::HandoffUnknown) | EXPECT_EQ(f.simPlatform_.simRequests_.size(),1u) | EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Quarantined)
// breakpoints: device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::SwitchPrimaryRadio
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,ResourceHandoffAcceptedRequiresExpectedSerial)
{
    RadioResourceTestFixture f;
    f.simPlatform_.simOmitSerial_=true;
    const SimRadioSwitchRequest request {{SimRequestId{1,{6,2},SimRequestOwner::Assignment},2,0},
        {0},{"m1"},SimPrimarySwitchMode::WithoutModemRestart,std::nullopt,1,0,1};
    EXPECT_EQ(f.simRadio_.SwitchPrimaryRadio(request, kOnlyRadioQualification), SimRadioSubmitDisposition::HandoffUnknown);
    EXPECT_EQ(f.simPlatform_.simRequests_.size(),1u);
    EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Quarantined);
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.ResourceSubmitUnknownQuarantinesInsteadOfConfirmedCancel
// business: Primary B/C1 协议及设备资源 / Resource Submit Unknown Quarantines Instead Of Confirmed Cancel
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::AcceptPrimarySwitchTimeout
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_TRUE(f.simCompletion_.simResults_.empty()) | EXPECT_EQ(f.simCompletion_.simResults_, (std::vector<int32_t> {kLegacyLocalPointerNull})) | EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_), SimResourceState::Quarantined)
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,ResourceSubmitUnknownQuarantinesInsteadOfConfirmedCancel)
{
    RadioResourceTestFixture f;
    f.simPlatform_.simSubmitAllowed_=false;
    const auto request = f.Start(false);
    EXPECT_EQ(f.simPlatform_.simRequests_.size(),0u);
    EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Quarantined);
    EXPECT_TRUE(f.simCompletion_.simResults_.empty());
    EXPECT_TRUE(f.simService_->AcceptPrimarySwitchTimeout(request, 45000));
    EXPECT_FALSE(f.simService_->AcceptPrimarySwitchTimeout(request, 45000));
    EXPECT_EQ(f.simCompletion_.simResults_, (std::vector<int32_t> {kLegacyLocalPointerNull}));
    EXPECT_TRUE(f.simService_->HasPendingDeviceEffects());
    EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_), SimResourceState::Quarantined);
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.ResourceSubmitResponseBeforeReturnIsBufferedUntilHandoffClassified
// business: Primary B/C1 协议及设备资源 / Resource Submit Response Before Return Is Buffered Until Handoff Classified
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimResourceRadioRuntime::AcceptDeviceResult
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Available) | EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{0}))
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,ResourceSubmitResponseBeforeReturnIsBufferedUntilHandoffClassified)
{
    RadioResourceTestFixture f;
    f.simPlatform_.simOnSynchronousResponse_=[&](uint64_t token,const SimRadioSwitchRequest &request) {
        EXPECT_TRUE(f.simRadio_.AcceptDeviceResult({token,
            Result(request,SimEffectKnowledge::ConfirmedApplied,0),true,true,false,
            std::make_optional(static_cast<int32_t>(token))}));
    };
    f.Start(false);
    ASSERT_TRUE(f.simScheduler_.WaitOwnerIdle());
    EXPECT_EQ(f.simPlatform_.simRequests_.size(),1u);
    EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Available);
    EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{0}));
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.C1InlineRepliesFinishWithoutAccessingRetiredRound
// business: Primary B/C1 协议及设备资源 / C1 Inline Replies Finish Without Accessing Retired Round
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimResourceRadioRuntime::AcceptDeviceResult
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(phases, (std::vector<uint32_t>{1, 1, 2, 2, 4, 4})) | EXPECT_EQ(f.simCompletion_.simResults_, (std::vector<int32_t>{0})) | EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_), SimResourceState::Available)
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,C1InlineRepliesFinishWithoutAccessingRetiredRound)
{
    struct FakeInlineRadioOwnerDispatchPort : SimRadioOwnerDispatchPort {
        SimRadioOwnerTaskPost PostRadioOwnerTask(std::function<void()> task) override
        {
            task();
            return {SimRadioOwnerTaskDisposition::Queued};
        }
        std::optional<bool> RadioOwnerCallbacksDrained() const override { return true; }
    };
    RadioResourceTestFixture f;
    auto owner = std::make_shared<FakeInlineRadioOwnerDispatchPort>();
    f.simRadio_.BindOwnerDispatch(owner);
    f.simPlatform_.simOnSynchronousResponse_ = [&](uint64_t token, const SimRadioSwitchRequest &request) {
        EXPECT_TRUE(f.simRadio_.AcceptDeviceResult({token,
            Result(request, SimEffectKnowledge::ConfirmedApplied, 0, request.simPhase_ == 2),
            true, true, false, static_cast<int32_t>(token)}));
    };
    f.Start(true);

    std::vector<uint32_t> phases;
    for (const auto &entry : f.simPlatform_.simRequests_) { phases.push_back(entry.second.simPhase_); }
    EXPECT_EQ(phases, (std::vector<uint32_t>{1, 1, 2, 2, 4, 4}));
    EXPECT_EQ(f.simCompletion_.simResults_, (std::vector<int32_t>{0}));
    EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_), SimResourceState::Available);
    EXPECT_FALSE(f.simService_->HasPendingDeviceEffects());
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.RadioProtocolsUseNativeMembersInsteadOfEndpointCount
// business: Primary B/C1 协议及设备资源 / Radio Protocols Use Native Members Instead Of Endpoint Count
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(fixture.simCompletion_.simResults_, std::vector<int32_t> {0}) | EXPECT_EQ(fixture.simRadio_.SubmittedCommands(), 6u) | EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained())
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,RadioProtocolsUseNativeMembersInsteadOfEndpointCount)
{
    RadioResourceTestFixture fixture({
        {{0}, SimEndpointKind::Physical, 0, SimRadioDomainId {"m0"}, SimVisibilityClass::Ordinary, false},
        {{1}, SimEndpointKind::Physical, 1, SimRadioDomainId {"m1"}, SimVisibilityClass::Ordinary, false},
        {{2}, SimEndpointKind::Physical, 0, SimRadioDomainId {"m0"}, SimVisibilityClass::Ordinary, false},
        {{3}, SimEndpointKind::Physical, 1, SimRadioDomainId {"m1"}, SimVisibilityClass::Ordinary, false}});
    fixture.simPlatform_.simProtocolMembers_.push_back(kControlledProtocolMembers.back());

    fixture.Start(true);
    for (const uint32_t phase : {1u, 2u, 4u}) {
        const size_t begin = phase == 1 ? 0u : phase == 2 ? 2u : 4u;
        ASSERT_EQ(fixture.simPlatform_.simRequests_.size(), begin + 2);
        if (phase == 1) {
            // UPDATE and COMPLETE must carry capabilities selected from the frozen CHECK observation.
            fixture.simPlatform_.simProtocolMembers_.front().simCapability_->simTechnology_ = 0x80;
        }
        for (size_t member = 0; member < kControlledProtocolMembers.size(); ++member) {
            const auto request = fixture.simPlatform_.simRequests_[begin + member].second;
            EXPECT_EQ(request.simPhase_, phase);
            EXPECT_EQ(request.simMember_, kControlledProtocolMembers[member]);
            EXPECT_EQ(request.simMemberCount_, 2u);
            ASSERT_TRUE(request.simPayload_);
            EXPECT_EQ(request.simPayload_->simCapability_, *kControlledProtocolMembers[phase == 1 ? member : 1 - member].simCapability_);
            EXPECT_EQ(request.simPayload_->simStatus_, phase == 4 ? SimRadioProtocolStatus::Success : SimRadioProtocolStatus::None);
            ASSERT_TRUE(fixture.ResultAt(begin + member, SimEffectKnowledge::ConfirmedApplied, 0, phase == 2));
        }
        ASSERT_TRUE(fixture.simScheduler_.WaitOwnerIdle());
    }
    EXPECT_EQ(fixture.simCompletion_.simResults_, std::vector<int32_t> {0});
    EXPECT_EQ(fixture.simRadio_.SubmittedCommands(), 6u);
    EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained());
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.C1MissingNativeCapabilityDoesNotPrepareParameters
// business: Primary B/C1 协议及设备资源 / C1 Missing Native Capability Does Not Prepare Parameters
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_TRUE(fixture.simParameters_.simWrites_.empty()) | EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained()) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {-1}))
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,C1MissingNativeCapabilityDoesNotPrepareParameters)
{
    RadioResourceTestFixture fixture;
    fixture.simPlatform_.simProtocolMembers_.front().simCapability_.reset();
    fixture.Start(true);
    EXPECT_TRUE(fixture.simParameters_.simWrites_.empty());
    EXPECT_TRUE(fixture.simPlatform_.simRequests_.empty());
    EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained());
    EXPECT_FALSE(fixture.simService_->HasPendingDeviceEffects());
    EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {-1}));
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.C1UpdateErrorAckAndNotifyHaveIndependentResponsibilities
// business: Primary B/C1 协议及设备资源 / C1 Update Error Ack And Notify Have Independent Responsibilities
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimResourceRadioRuntime::AcceptDeviceResult
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_TRUE(fixture.simOutput_.simRoles_.empty()) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t>{kLegacyLocalPointerNull})) | EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained())
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,C1UpdateErrorAckAndNotifyHaveIndependentResponsibilities)
{
    for (const bool errorAfterNotify : {false, true}) {
        SCOPED_TRACE(errorAfterNotify);
        RadioResourceTestFixture fixture;
        fixture.Start(true);
        ASSERT_EQ(fixture.simPlatform_.simRequests_.size(), 2u);
        EXPECT_TRUE(fixture.ResultAt(0, SimEffectKnowledge::ConfirmedApplied, 0));
        EXPECT_TRUE(fixture.ResultAt(1, SimEffectKnowledge::ConfirmedApplied, 0));
        ASSERT_EQ(fixture.simPlatform_.simRequests_.size(), 4u);
        if (errorAfterNotify) {
            EXPECT_TRUE(fixture.ResultAt(2, SimEffectKnowledge::ConfirmedApplied, 0, true));
            EXPECT_FALSE(fixture.ResultAt(2, SimEffectKnowledge::Unknown, 0, true, false, false));
            EXPECT_EQ(fixture.simRadio_.ReadResourceState(fixture.simKey_), SimResourceState::InFlight);
        }
        const auto update = fixture.simPlatform_.simRequests_[2];
        const auto ack = Result(update.second, SimEffectKnowledge::ConfirmedNotApplied, kLegacyLocalPointerNull);
        EXPECT_FALSE(fixture.simRadio_.AcceptDeviceResult({update.first, ack, true, true, false, -1}));
        EXPECT_FALSE(fixture.ResultAt(2, SimEffectKnowledge::ConfirmedApplied, 0));
        EXPECT_TRUE(fixture.ResultAt(2, SimEffectKnowledge::ConfirmedNotApplied, kLegacyLocalPointerNull));
        EXPECT_FALSE(fixture.ResultAt(2, SimEffectKnowledge::ConfirmedNotApplied, kLegacyLocalPointerNull));
        EXPECT_EQ(fixture.simPlatform_.simRequests_.size(), 4u);
        EXPECT_TRUE(fixture.simCompletion_.simResults_.empty());
        EXPECT_EQ(fixture.simRadio_.ReadResourceState(fixture.simKey_), SimResourceState::InFlight);
        if (!errorAfterNotify) { EXPECT_TRUE(fixture.ResultAt(2, SimEffectKnowledge::ConfirmedApplied, 0, true)); }
        EXPECT_TRUE(fixture.ResultAt(3, SimEffectKnowledge::ConfirmedApplied, 0, true));
        EXPECT_FALSE(fixture.ResultAt(2, SimEffectKnowledge::ConfirmedNotApplied, kLegacyLocalPointerNull));
        ASSERT_EQ(fixture.simPlatform_.simRequests_.size(), 6u);
        for (size_t member = 0; member < 2; ++member) {
            const auto complete = fixture.simPlatform_.simRequests_[4 + member].second;
            EXPECT_EQ(complete.simPhase_, 4u);
            ASSERT_TRUE(complete.simPayload_);
            EXPECT_EQ(complete.simPayload_->simStatus_, SimRadioProtocolStatus::Fail);
            EXPECT_EQ(complete.simPayload_->simCapability_, *kControlledProtocolMembers[member].simCapability_);
            EXPECT_TRUE(fixture.ResultAt(4 + member, SimEffectKnowledge::ConfirmedApplied, 0));
        }
        EXPECT_EQ(fixture.simParameters_.simValues_.at(kPrimary), "0");
        EXPECT_EQ(fixture.simParameters_.simValues_.at(kIccid), kEncoded0);
        EXPECT_TRUE(fixture.simOutput_.simRoles_.empty());
        EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t>{kLegacyLocalPointerNull}));
        EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained());
    }
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.C1BuffersSynchronousUpdateErrorAndNotifySeparately
// business: Primary B/C1 协议及设备资源 / C1 Buffers Synchronous Update Error And Notify Separately
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimResourceRadioRuntime::AcceptDeviceResult
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_TRUE(fixture.ResultAt(4 + member, SimEffectKnowledge::ConfirmedApplied, 0)) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t>{kLegacyLocalPointerNull})) | EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained())
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,C1BuffersSynchronousUpdateErrorAndNotifySeparately)
{
    RadioResourceTestFixture fixture;
    fixture.simPlatform_.simOnSynchronousResponse_ = [&](uint64_t token, const SimRadioSwitchRequest &request) {
        if (request.simPhase_ != 2 || !(request.simTarget_ == SimSlotId {0})) { return; }
        const auto serial = static_cast<int32_t>(token);
        EXPECT_TRUE(fixture.simRadio_.AcceptDeviceResult({token,
            Result(request, SimEffectKnowledge::Rejected, -1), true, true, false, -1}));
        EXPECT_TRUE(fixture.simRadio_.AcceptDeviceResult({token,
            Result(request, SimEffectKnowledge::ConfirmedApplied, 0, true), true, true, false, serial}));
        EXPECT_TRUE(fixture.simRadio_.AcceptDeviceResult({token,
            Result(request, SimEffectKnowledge::ConfirmedNotApplied, kLegacyLocalPointerNull), true, true, false, serial}));
    };
    fixture.Start(true);
    ASSERT_EQ(fixture.simPlatform_.simRequests_.size(), 2u);
    EXPECT_TRUE(fixture.ResultAt(0, SimEffectKnowledge::ConfirmedApplied, 0));
    EXPECT_TRUE(fixture.ResultAt(1, SimEffectKnowledge::ConfirmedApplied, 0));
    ASSERT_EQ(fixture.simPlatform_.simRequests_.size(), 4u);
    EXPECT_EQ(fixture.simRadio_.ReadResourceState(fixture.simKey_), SimResourceState::InFlight);
    EXPECT_TRUE(fixture.ResultAt(3, SimEffectKnowledge::ConfirmedApplied, 0, true));
    ASSERT_EQ(fixture.simPlatform_.simRequests_.size(), 6u);
    for (size_t member = 0; member < 2; ++member) {
        const auto complete = fixture.simPlatform_.simRequests_[4 + member].second;
        ASSERT_TRUE(complete.simPayload_);
        EXPECT_EQ(complete.simPayload_->simStatus_, SimRadioProtocolStatus::Fail);
        EXPECT_TRUE(fixture.ResultAt(4 + member, SimEffectKnowledge::ConfirmedApplied, 0));
    }
    EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t>{kLegacyLocalPointerNull}));
    EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained());
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.C1LateUpdateErrorDoesNotRewriteSentComplete
// business: Primary B/C1 协议及设备资源 / C1 Late Update Error Does Not Rewrite Sent Complete
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimResourceRadioRuntime::AcceptDeviceResult
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_FALSE(fixture.ResultAt(2, SimEffectKnowledge::ConfirmedNotApplied, kLegacyLocalPointerNull)) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t>{kLegacyLocalPointerNull})) | EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained())
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,C1LateUpdateErrorDoesNotRewriteSentComplete)
{
    for (const bool synchronous : {false, true}) {
        SCOPED_TRACE(synchronous);
        RadioResourceTestFixture fixture;
        if (synchronous) {
            fixture.simPlatform_.simOnSynchronousResponse_ = [&](uint64_t token, const SimRadioSwitchRequest &request) {
                if (request.simPhase_ != 2) { return; }
                const auto serial = static_cast<int32_t>(token);
                EXPECT_TRUE(fixture.simRadio_.AcceptDeviceResult({token,
                    Result(request, SimEffectKnowledge::ConfirmedApplied, 0, true), true, true, false, serial}));
                if (request.simTarget_ == SimSlotId {1}) {
                    EXPECT_TRUE(fixture.simRadio_.AcceptDeviceResult({token,
                        Result(request, SimEffectKnowledge::ConfirmedNotApplied, kLegacyLocalPointerNull),
                        true, true, false, serial}));
                }
            };
        }
        fixture.Start(true);
        ASSERT_EQ(fixture.simPlatform_.simRequests_.size(), 2u);
        EXPECT_TRUE(fixture.ResultAt(0, SimEffectKnowledge::ConfirmedApplied, 0));
        EXPECT_TRUE(fixture.ResultAt(1, SimEffectKnowledge::ConfirmedApplied, 0));
        if (!synchronous) {
            ASSERT_EQ(fixture.simPlatform_.simRequests_.size(), 4u);
            EXPECT_TRUE(fixture.ResultAt(2, SimEffectKnowledge::ConfirmedApplied, 0, true));
            EXPECT_TRUE(fixture.ResultAt(3, SimEffectKnowledge::ConfirmedApplied, 0, true));
            ASSERT_EQ(fixture.simPlatform_.simRequests_.size(), 6u);
            EXPECT_TRUE(fixture.ResultAt(3, SimEffectKnowledge::ConfirmedNotApplied, kLegacyLocalPointerNull));
        }
        ASSERT_EQ(fixture.simPlatform_.simRequests_.size(), 6u);
        for (size_t member = 0; member < 2; ++member) {
            const auto complete = fixture.simPlatform_.simRequests_[4 + member].second;
            ASSERT_TRUE(complete.simPayload_);
            EXPECT_EQ(complete.simPayload_->simStatus_, SimRadioProtocolStatus::Success);
            EXPECT_EQ(complete.simPayload_->simCapability_, *kControlledProtocolMembers[1 - member].simCapability_);
            EXPECT_TRUE(fixture.ResultAt(4 + member, SimEffectKnowledge::ConfirmedApplied, 0));
        }
        EXPECT_FALSE(fixture.ResultAt(2, SimEffectKnowledge::ConfirmedNotApplied, kLegacyLocalPointerNull));
        EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t>{kLegacyLocalPointerNull}));
        EXPECT_EQ(fixture.simParameters_.simValues_.at(kPrimary), "0");
        EXPECT_EQ(fixture.simParameters_.simValues_.at(kIccid), kEncoded0);
        EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained());
    }
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.C1RetainedUpdateAckCannotReplaceMissingMemberRecovery
// business: Primary B/C1 协议及设备资源 / C1 Retained Update Ack Cannot Replace Missing Member Recovery
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::AcceptPrimarySwitchTimeout
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: 重复 UPDATE 回包不能替代缺少的成员；原轮继续发 COMPLETE，全部回执到达才排空；调用者只收到一次超时结果
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,C1RetainedUpdateAckCannotReplaceMissingMemberRecovery)
{
    RadioResourceTestFixture fixture;
    const auto request = fixture.Start(true);
    ASSERT_EQ(fixture.simPlatform_.simRequests_.size(), 2u);
    EXPECT_TRUE(fixture.ResultAt(0, SimEffectKnowledge::ConfirmedApplied, 0));
    EXPECT_TRUE(fixture.ResultAt(1, SimEffectKnowledge::ConfirmedApplied, 0));
    ASSERT_EQ(fixture.simPlatform_.simRequests_.size(), 4u);
    EXPECT_TRUE(fixture.ResultAt(2, SimEffectKnowledge::ConfirmedApplied, 0, true));

    EXPECT_TRUE(fixture.simService_->AcceptPrimarySwitchTimeout(request, 45000));
    EXPECT_FALSE(fixture.ResultAt(2, SimEffectKnowledge::ConfirmedApplied, 0, true, true, true, true));
    EXPECT_FALSE(fixture.simRadio_.DeviceResourcesDrained());
    EXPECT_TRUE(fixture.ResultAt(3, SimEffectKnowledge::ConfirmedApplied, 0, true, true, true, true));
    EXPECT_FALSE(fixture.simRadio_.DeviceResourcesDrained());
    ASSERT_EQ(fixture.simPlatform_.simRequests_.size(), 6u);
    const auto &first = fixture.simPlatform_.simRequests_[0].second;
    const auto &second = fixture.simPlatform_.simRequests_[1].second;
    EXPECT_FALSE(fixture.simRadio_.RecoverProtocolRound({first.simStep_, first.simProtocolSession_, {*first.simMember_, *second.simMember_},
        SimEffectKnowledge::ConfirmedNotApplied, true, true, true}));
    EXPECT_TRUE(fixture.ResultAt(4, SimEffectKnowledge::ConfirmedApplied, 0));
    EXPECT_FALSE(fixture.simRadio_.DeviceResourcesDrained());
    EXPECT_TRUE(fixture.ResultAt(5, SimEffectKnowledge::ConfirmedApplied, 0));
    EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained());
    EXPECT_EQ(fixture.simPlatform_.simRequests_.size(), 6u);
    EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t>{kLegacyLocalPointerNull}));
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.C1FinalStoreFollowsOriginalPublicationOrder
// business: Primary B/C1 协议及设备资源 / C1 Final Store Follows Original Publication Order
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(fixture.simService_->ReadLegacyAssignment().lastPrimary, SimSlotId {1}) | EXPECT_EQ(fixture.simService_->ReadLegacyAssignment().lastData, SimSlotId {1}) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {0}))
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,C1FinalStoreFollowsOriginalPublicationOrder)
{
    RadioResourceTestFixture fixture;
    std::vector<std::string> events;
    fixture.simOutput_.simOnEvent_ = [&](const char *event) { events.emplace_back(event); };
    fixture.simParameters_.simBeforeTrackedWriteReturns_ = [&](const SimTrackedParameterOperation &operation) {
        if (operation.simKey_ == SimTrackedParameterKey::DefaultData) { events.emplace_back("write-data"); }
    };
    fixture.simPlatform_.simBeforeEnd_ = [&] { events.emplace_back("end-sense"); };
    fixture.simCompletion_.simOnComplete_ = [&] { events.emplace_back("complete"); };
    fixture.Start(true);
    ASSERT_NO_FATAL_FAILURE(fixture.DeliverSuccessfulCheckAndUpdate());
    EXPECT_TRUE(fixture.ResultAt(4, SimEffectKnowledge::ConfirmedApplied, 0));
    EXPECT_EQ(events, (std::vector<std::string> {"start"}));
    EXPECT_TRUE(fixture.ResultAt(5, SimEffectKnowledge::ConfirmedApplied, 0));

    EXPECT_EQ(events, (std::vector<std::string> {
        "start", "main", "write-data", "data", "report-data", "done", "end-sense", "complete"}));
    EXPECT_EQ(fixture.simParameters_.simWrites_, (std::vector<std::pair<std::string, std::string>> {
        {kPreference, "true"}, {kPrimary, "1"}, {kIccid, kEncoded1}, {kData, "1"}}));
    EXPECT_EQ(fixture.simService_->ReadLegacyAssignment().simLastPrimary_, SimSlotId {1});
    EXPECT_EQ(fixture.simService_->ReadLegacyAssignment().simLastData_, SimSlotId {1});
    EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {0}));
    EXPECT_FALSE(fixture.simService_->HasPendingDeviceEffects());
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.C1FinalUnknownDataRetainsOriginalStoreResponsibility
// business: Primary B/C1 协议及设备资源 / C1 Final Unknown Data Retains Original Store Responsibility
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimPrimaryHostLifecycle::StopAcceptingAndDrain → SimAssignmentService::ReconcileTrackedParameter
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained()) | EXPECT_EQ(fixture.simOutput_.simRoles_, (std::vector<std::string> {"primary"})) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {kLegacyLocalPointerNull}))
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,C1FinalUnknownDataRetainsOriginalStoreResponsibility)
{
    for (const bool callFinished : {false, true}) {
        SCOPED_TRACE(callFinished);
        RadioResourceTestFixture fixture;
        fixture.simParameters_.simUncertainKey_ = SimTrackedParameterKey::DefaultData;
        fixture.simParameters_.simUncertainOutcome_ = {{-1, callFinished}, SimEffectKnowledge::Unknown};
        const auto request = fixture.Start(true);
        ASSERT_NO_FATAL_FAILURE(fixture.DeliverSuccessfulCheckAndUpdate());
        EXPECT_TRUE(fixture.ResultAt(4, SimEffectKnowledge::ConfirmedApplied, 0));
        EXPECT_TRUE(fixture.ResultAt(5, SimEffectKnowledge::ConfirmedApplied, 0));
        ASSERT_TRUE(fixture.simParameters_.simUncertainWrite_);
        const auto original = *fixture.simParameters_.simUncertainWrite_;
        EXPECT_EQ(original.simOriginal_.simRequest_, request);
        EXPECT_TRUE(fixture.simService_->ReadPrimaryProjectionReceipt());
        EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained());
        const auto effects = fixture.simService_->ReadPrimaryCloseEffects();
        EXPECT_FALSE(effects.simDevice_);
        EXPECT_TRUE(effects.simStore_);
        EXPECT_EQ(fixture.simOutput_.simRoles_, (std::vector<std::string> {"primary"}));
        EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {kLegacyLocalPointerNull}));

        SimPrimaryHostLifecycle lifecycle(fixture.simService_, fixture.simRadio_, fixture.simScheduler_, fixture.simSchedulerOwner_);
        fixture.simScheduler_.BlockOwnerQueue();
        EXPECT_EQ(lifecycle.StopAcceptingAndDrain(), SimPrimaryHostLifecycle::DrainResult::CallbacksStillInFlight);
        fixture.simScheduler_.ReleaseOwnerQueue();
        ASSERT_TRUE(fixture.simScheduler_.WaitOwnerIdle());
        EXPECT_EQ(lifecycle.StopAcceptingAndDrain(), SimPrimaryHostLifecycle::DrainResult::BusinessEffectsUnresolved);
        fixture.simParameters_.simParameterEvidence_ = SimTrackedParameterEvidence {original, {{0, true}, SimEffectKnowledge::ConfirmedApplied}};
        EXPECT_TRUE(fixture.simService_->ReconcileTrackedParameter(original));
        EXPECT_EQ(lifecycle.StopAcceptingAndDrain(), SimPrimaryHostLifecycle::DrainResult::Drained);
        EXPECT_EQ(fixture.simOutput_.simRoles_, (std::vector<std::string> {"primary"}));
        EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {kLegacyLocalPointerNull}));
    }
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.C1DataReportUsesTheAlreadyAdmittedPublication
// business: Primary B/C1 协议及设备资源 / C1 Data Report Uses The Already Admitted Publication
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_TRUE(fixture.ResultAt(5, SimEffectKnowledge::ConfirmedApplied, 0)) | EXPECT_FALSE(fixture.topology.FindBinding({1})) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {0}))
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,C1DataReportUsesTheAlreadyAdmittedPublication)
{
    RadioResourceTestFixture fixture;
    std::vector<std::string> events;
    fixture.simOutput_.simOnEvent_ = [&](const char *event) {
        events.emplace_back(event);
        if (events.back() == "data") { fixture.simTopology_.AcceptCardRemoval(fixture.simTarget_); }
    };
    fixture.Start(true);
    ASSERT_NO_FATAL_FAILURE(fixture.DeliverSuccessfulCheckAndUpdate());
    EXPECT_TRUE(fixture.ResultAt(4, SimEffectKnowledge::ConfirmedApplied, 0));
    EXPECT_TRUE(fixture.ResultAt(5, SimEffectKnowledge::ConfirmedApplied, 0));
    EXPECT_FALSE(fixture.simTopology_.FindBinding({1}));
    EXPECT_EQ(events, (std::vector<std::string> {"start", "main", "data", "report-data", "done"}));
    EXPECT_EQ(fixture.simParameters_.simValues_.at(kData), "1");
    EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {0}));
    const auto effects = fixture.simService_->ReadPrimaryCloseEffects();
    EXPECT_FALSE(effects.simDevice_);
    EXPECT_FALSE(effects.simStore_);
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.C1RevokedBindingCannotAcceptSuccessfulCompleteAsBusinessSuccess
// business: Primary B/C1 协议及设备资源 / C1 Revoked Binding Cannot Accept Successful Complete As Business Success
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_TRUE(fixture.simOutput_.simRoles_.empty()) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {kLegacyLocalPointerNull})) | EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained())
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,C1RevokedBindingCannotAcceptSuccessfulCompleteAsBusinessSuccess)
{
    RadioResourceTestFixture fixture;
    fixture.Start(true);
    ASSERT_NO_FATAL_FAILURE(fixture.DeliverSuccessfulCheckAndUpdate());
    EXPECT_TRUE(fixture.ResultAt(4, SimEffectKnowledge::ConfirmedApplied, 0));
    fixture.simTopology_.AcceptCardRemoval(fixture.simTarget_);
    const std::string replacement = "8900000000000000002";
    const auto rebound = fixture.simTopology_.AcceptStoredDiscovery(Discovery(1, 3, replacement),
        Account({22}, replacement, {1}), Stored({22}));
    ASSERT_TRUE(rebound);
    EXPECT_TRUE(fixture.ResultAt(5, SimEffectKnowledge::ConfirmedApplied, 0));

    ASSERT_TRUE(fixture.simTopology_.FindBinding({1}));
    EXPECT_EQ(fixture.simTopology_.FindBinding({1})->simSubscription_, SimSubscriptionId {22});
    EXPECT_EQ(fixture.simParameters_.simValues_.at(kPrimary), "0");
    EXPECT_EQ(fixture.simParameters_.simValues_.at(kIccid), kEncoded0);
    EXPECT_EQ(fixture.simParameters_.simValues_.at(kData), "0");
    EXPECT_TRUE(fixture.simOutput_.simRoles_.empty());
    EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {kLegacyLocalPointerNull}));
    EXPECT_FALSE(fixture.simService_->HasPendingDeviceEffects());
    EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained());
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.C1CompletedPrewriteErrorKeepsLegacyReturnSemantics
// business: Primary B/C1 协议及设备资源 / C1 Completed Prewrite Error Keeps Legacy Return Semantics
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_TRUE(fixture.ResultAt(5, SimEffectKnowledge::ConfirmedApplied, 0)) | EXPECT_EQ(fixture.simService_->ReadLegacyAssignment().lastPrimary, SimSlotId {1}) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {0}))
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,C1CompletedPrewriteErrorKeepsLegacyReturnSemantics)
{
    RadioResourceTestFixture fixture;
    fixture.simParameters_.simUncertainKey_ = SimTrackedParameterKey::PrimarySlot;
    fixture.simParameters_.simUncertainOutcome_ = {{-1, true}, SimEffectKnowledge::ConfirmedNotApplied};
    fixture.Start(true);
    ASSERT_NO_FATAL_FAILURE(fixture.DeliverSuccessfulCheckAndUpdate());
    EXPECT_TRUE(fixture.ResultAt(4, SimEffectKnowledge::ConfirmedApplied, 0));
    EXPECT_TRUE(fixture.ResultAt(5, SimEffectKnowledge::ConfirmedApplied, 0));
    EXPECT_EQ(fixture.simParameters_.simValues_.at(kPrimary), "0");
    EXPECT_EQ(fixture.simParameters_.simValues_.at(kIccid), kEncoded1);
    EXPECT_EQ(fixture.simParameters_.simValues_.at(kData), "1");
    EXPECT_EQ(fixture.simService_->ReadLegacyAssignment().simLastPrimary_, SimSlotId {1});
    EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {0}));
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.ConflictingNativeMemberRoutesRejectBeforeStoreAndSubmit
// business: Primary B/C1 协议及设备资源 / Conflicting Native Member Routes Reject Before Store And Submit
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_TRUE(fixture.simParameters_.simWrites_.empty()) | EXPECT_EQ(fixture.simCompletion_.simResults_, std::vector<int32_t> {-1}) | EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained())
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,ConflictingNativeMemberRoutesRejectBeforeStoreAndSubmit)
{
    RadioResourceTestFixture fixture;
    fixture.simPlatform_.simProtocolMembers_.push_back({200, {2}, 11});
    fixture.Start(true);

    EXPECT_TRUE(fixture.simPlatform_.simRequests_.empty());
    EXPECT_TRUE(fixture.simParameters_.simWrites_.empty());
    EXPECT_EQ(fixture.simCompletion_.simResults_, std::vector<int32_t> {-1});
    EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained());
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.RouteRevocationStopsUnsentMemberAndKeepsOriginalRound
// business: Primary B/C1 协议及设备资源 / Route Revocation Stops Unsent Member And Keeps Original Round
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_TRUE(fixture.simCompletion_.simResults_.empty()) | EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained()) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {kLegacyLocalPointerNull}))
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,RouteRevocationStopsUnsentMemberAndKeepsOriginalRound)
{
    RadioResourceTestFixture fixture;
    fixture.simPlatform_.simBeforeSendPermission_ = [&](const SimRadioSwitchRequest &request) {
        if (request.simTarget_ == SimSlotId {1}) { ++fixture.simPlatform_.simProtocolMembers_.back().simRouteRevision_; }
    };

    fixture.Start(true);

    ASSERT_EQ(fixture.simPlatform_.simRequests_.size(), 1u);
    EXPECT_EQ(fixture.simPlatform_.simRequests_.front().second.simPhase_, 1u);
    EXPECT_EQ(fixture.simPlatform_.simRequests_.front().second.simMember_, kControlledProtocolMembers.front());
    EXPECT_EQ(fixture.simRadio_.ReadResourceState(fixture.simKey_), SimResourceState::Quarantined);
    EXPECT_FALSE(fixture.ResultAt(0, SimEffectKnowledge::ConfirmedApplied, 0, false, true, true, false));
    EXPECT_TRUE(fixture.ResultAt(0, SimEffectKnowledge::ConfirmedApplied, 0, false, true, true, true));
    EXPECT_FALSE(fixture.simRadio_.DeviceResourcesDrained());
    EXPECT_TRUE(fixture.simCompletion_.simResults_.empty());
    const auto &first = fixture.simPlatform_.simRequests_.front().second;
    ASSERT_TRUE(fixture.simRadio_.RecoverProtocolRound({first.simStep_, first.simProtocolSession_, first.simRoundMembers_,
        SimEffectKnowledge::ConfirmedNotApplied, true, true, true}));
    EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained());
    EXPECT_EQ(fixture.simPlatform_.simRequests_.size(), 1u);
    ASSERT_TRUE(fixture.simScheduler_.WaitOwnerIdle());
    EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {kLegacyLocalPointerNull}));
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.RemovedBindingDeniesSendEvenWhenNativeRoutesStayCurrent
// business: Primary B/C1 协议及设备资源 / Removed Binding Denies Send Even When Native Routes Stay Current
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained()) | EXPECT_EQ(fixture.simRadio_.ReadResourceState(fixture.simKey_), SimResourceState::Available) | EXPECT_TRUE(fixture.simOutput_.simRoles_.empty())
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,RemovedBindingDeniesSendEvenWhenNativeRoutesStayCurrent)
{
    for (bool threePhase : {false, true}) {
        SCOPED_TRACE(threePhase);
        RadioResourceTestFixture fixture;
        unsigned attempted = 0;
        fixture.simPlatform_.simBeforeSendPermission_ = [&](const SimRadioSwitchRequest &) {
            ++attempted;
            EXPECT_EQ(fixture.simRadio_.ReadResourceState(fixture.simKey_), SimResourceState::InFlight);
            fixture.simTopology_.AcceptCardRemoval(fixture.simTarget_);
        };

        fixture.Start(threePhase);

        EXPECT_EQ(attempted, 1u);
        EXPECT_EQ(fixture.simPlatform_.simProtocolMembers_, kControlledProtocolMembers);
        EXPECT_TRUE(fixture.simPlatform_.simRequests_.empty());
        EXPECT_EQ(fixture.simRadio_.SubmittedCommands(), 0u);
        EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained());
        EXPECT_EQ(fixture.simRadio_.ReadResourceState(fixture.simKey_), SimResourceState::Available);
        EXPECT_TRUE(fixture.simOutput_.simRoles_.empty());
    }
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.RevocationAfterPermissionKeepsFirstMemberAndDeniesRemainingMembers
// business: Primary B/C1 协议及设备资源 / Revocation After Permission Keeps First Member And Denies Remaining Members
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_TRUE(fixture.ResultAt(0, SimEffectKnowledge::ConfirmedApplied, 0, false, true, true, true)) | EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained()) | EXPECT_TRUE(fixture.simOutput_.simRoles_.empty())
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,RevocationAfterPermissionKeepsFirstMemberAndDeniesRemainingMembers)
{
    RadioResourceTestFixture fixture;
    fixture.simPlatform_.simOnSynchronousResponse_ = [&](uint64_t, const SimRadioSwitchRequest &request) {
        EXPECT_EQ(request.simTarget_, SimSlotId {0});
        fixture.simTopology_.AcceptCardRemoval(fixture.simTarget_);
    };

    fixture.Start(true);

    ASSERT_EQ(fixture.simPlatform_.simRequests_.size(), 1u);
    EXPECT_EQ(fixture.simRadio_.ReadResourceState(fixture.simKey_), SimResourceState::Quarantined);
    EXPECT_FALSE(fixture.simRadio_.DeviceResourcesDrained());
    EXPECT_TRUE(fixture.ResultAt(0, SimEffectKnowledge::ConfirmedApplied, 0, false, true, true, true));
    EXPECT_EQ(fixture.simPlatform_.simRequests_.size(), 1u);
    EXPECT_FALSE(fixture.simRadio_.DeviceResourcesDrained());
    const auto &first = fixture.simPlatform_.simRequests_.front().second;
    ASSERT_TRUE(fixture.simRadio_.RecoverProtocolRound({first.simStep_, first.simProtocolSession_, first.simRoundMembers_,
        SimEffectKnowledge::ConfirmedNotApplied, true, true, true}));
    EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained());
    EXPECT_TRUE(fixture.simOutput_.simRoles_.empty());
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.C1StopWithCheckInFlightDoesNotAuthorizeAnotherPhase
// business: Primary B/C1 协议及设备资源 / C1 Stop With Check In Flight Does Not Authorize Another Phase
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_TRUE(fixture.ResultAt(member, SimEffectKnowledge::ConfirmedApplied, 0)) | EXPECT_TRUE(fixture.simOutput_.simRoles_.empty())
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,C1StopWithCheckInFlightDoesNotAuthorizeAnotherPhase)
{
    RadioResourceTestFixture fixture;
    fixture.Start(true);
    ASSERT_EQ(fixture.simPlatform_.simRequests_.size(), 2u);

    EXPECT_FALSE(fixture.simService_->StopAcceptingAndCancelScheduledRetries());
    for (size_t member = 0; member < 2; ++member) {
        EXPECT_TRUE(fixture.ResultAt(member, SimEffectKnowledge::ConfirmedApplied, 0));
    }

    EXPECT_EQ(fixture.simPlatform_.simRequests_.size(), 2u);
    EXPECT_TRUE(fixture.simService_->HasPendingDeviceEffects());
    EXPECT_FALSE(fixture.simService_->StopAcceptingAndCancelScheduledRetries());
    EXPECT_TRUE(fixture.simOutput_.simRoles_.empty());
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.StopDuringTopologyQualificationDeniesFinalPermission
// business: Primary B/C1 协议及设备资源 / Stop During Topology Qualification Denies Final Permission
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: RecordingRadioExecutionPort → SimRadioExecutionPort 或 FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(fixture.simParameters_.simWrites_.size(), usesThreePhaseProtocol ? 0u : 1u) | EXPECT_EQ(fixture.simRadio_.SubmittedCommands(), 0u) | EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained())
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,StopDuringTopologyQualificationDeniesFinalPermission)
{
    class FakePausingPrimaryTopologyPort final : public SimPrimaryTopologyPort {
    public:
        explicit FakePausingPrimaryTopologyPort(SimTopologyService &source)
            : simSource_(source), simResume_(simRelease_.get_future()) {}
        std::optional<SimPrimaryTargetFacts> ReadPrimaryTarget(SimSlotId slot) const override
        {
            return simSource_.ReadPrimaryTarget(slot);
        }
        bool WithCurrentPrimaryTarget(const SimPrimaryTargetFacts &facts,
            const std::function<void()> &admit) const override
        {
            // The second check owns the B send grant or the C1 first Store write.
            if (++simQualifications_ == 1) { return simSource_.WithCurrentPrimaryTarget(facts, admit); }
            return simSource_.WithCurrentPrimaryTarget(facts, [&] {
                simEntered_.set_value();
                simResume_.wait();
                admit();
            });
        }
        std::optional<SimRequestId> BeginRouteMapping(const SimStepRef &parent, SimSlotTarget target) override
        {
            return simSource_.BeginRouteMapping(parent, target);
        }
        mutable std::promise<void> simEntered_;
        std::promise<void> simRelease_;
    private:
        SimTopologyService &simSource_;
        std::future<void> simResume_;
        mutable unsigned simQualifications_ {0};
    };
    for (const bool usesThreePhaseProtocol : {false, true}) {
        SCOPED_TRACE(usesThreePhaseProtocol);
        RadioResourceTestFixture fixture;
        FakePausingPrimaryTopologyPort topology(fixture.simTopology_);
        auto entered = topology.simEntered_.get_future();
        fixture.simService_ = std::make_shared<SimAssignmentService>(
            fixture.simCatalog_, fixture.simStore_, fixture.simRadio_, fixture.simOutput_,
            topology, fixture.simCompletion_, SimRuntimeEpoch {6, 2},
            SimAssignmentService::SimPrimarySwitchScope::ExistingBranches);
        fixture.simRadio_.BindResultSink(fixture.simService_);
        fixture.simService_->BindRetryScheduler(fixture.simSchedulerOwner_);
        auto start = std::async(std::launch::async, [&] { return fixture.Start(usesThreePhaseProtocol); });
        if (entered.wait_for(std::chrono::seconds(3)) != std::future_status::ready) {
            topology.simRelease_.set_value();
            FAIL() << "The original write or send did not reach the T qualification boundary";
        }
        fixture.simService_->RequestStopAccepting();
        topology.simRelease_.set_value();
        start.get();
        fixture.simService_.reset();
        EXPECT_EQ(fixture.simParameters_.simWrites_.size(), usesThreePhaseProtocol ? 0u : 1u);
        EXPECT_TRUE(fixture.simPlatform_.simRequests_.empty());
        EXPECT_EQ(fixture.simRadio_.SubmittedCommands(), 0u);
        EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained());
    }
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.TimeoutSealsPermissionBeforeBlockingInPlatformEnd
// business: Primary B/C1 协议及设备资源 / Timeout Seals Permission Before Blocking In Platform End
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::AcceptPrimarySwitchTimeout
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {-1, kLegacyLocalPointerNull})) | EXPECT_TRUE(fixture.ResultAt(0, SimEffectKnowledge::ConfirmedApplied, 0)) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {-1, kLegacyLocalPointerNull, 0}))
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,TimeoutSealsPermissionBeforeBlockingInPlatformEnd)
{
    RadioResourceTestFixture fixture;
    std::promise<SimRequestId> platformEntered;
    auto entered = platformEntered.get_future();
    std::promise<void> releasePermission;
    auto permission = releasePermission.get_future();
    std::promise<void> endEntered;
    auto ending = endEntered.get_future();
    std::promise<void> releaseEnd;
    auto mayEnd = releaseEnd.get_future();
    bool firstSubmit = true;
    fixture.simPlatform_.simBeforeSendPermission_ = [&](const SimRadioSwitchRequest &request) {
        if (!firstSubmit) { return; }
        firstSubmit = false;
        platformEntered.set_value(request.simStep_.simRequest_);
        permission.wait();
    };
    fixture.simPlatform_.simBeforeEnd_ = [&] {
        endEntered.set_value();
        mayEnd.wait();
    };
    auto start = std::async(std::launch::async, [&] { return fixture.Start(false); });
    if (entered.wait_for(std::chrono::seconds(3)) != std::future_status::ready) {
        releasePermission.set_value();
        releaseEnd.set_value();
        FAIL() << "Submit did not reach the send permission boundary";
    }
    const auto original = entered.get();
    auto timeout = std::async(std::launch::async,
        [&] { return fixture.simService_->AcceptPrimarySwitchTimeout(original, 45000); });
    const auto reachedEnd = ending.wait_for(std::chrono::seconds(3));
    releasePermission.set_value();
    const auto classified = start.wait_for(std::chrono::seconds(3));
    const auto next = [&] {
        return fixture.simService_->StartPrimarySwitch({SimSlotTarget{{1}}, true,
            {SimSynchronousCompletionRoute{SimSynchronousWaitRef{62}}, false}, std::nullopt, fixture.simTarget_});
    };
    if (reachedEnd == std::future_status::ready && classified == std::future_status::ready) {
        EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained());
        EXPECT_TRUE(fixture.simService_->HasPendingDeviceEffects()) << "Original timeout delivery is still active";
        const auto writes = fixture.simParameters_.simWrites_.size();
        next();
        EXPECT_EQ(fixture.simParameters_.simWrites_.size(), writes) <<
            "A released shared simWrites_ before original timeout delivery";
        EXPECT_TRUE(fixture.simPlatform_.simRequests_.empty());
    }
    releaseEnd.set_value();

    EXPECT_EQ(reachedEnd, std::future_status::ready);
    EXPECT_EQ(classified, std::future_status::ready)
        << "Platform end held the Assignment commit lock needed by send permission";
    EXPECT_EQ(start.get(), original);
    EXPECT_TRUE(timeout.get());
    EXPECT_TRUE(fixture.simPlatform_.simRequests_.empty());
    EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained());
    EXPECT_FALSE(fixture.simService_->HasPendingDeviceEffects());
    EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {-1, kLegacyLocalPointerNull}));

    fixture.simPlatform_.simBeforeEnd_ = {};
    next();
    ASSERT_EQ(fixture.simPlatform_.simRequests_.size(), 1u);
    EXPECT_TRUE(fixture.ResultAt(0, SimEffectKnowledge::ConfirmedApplied, 0));
    EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {-1, kLegacyLocalPointerNull, 0}));
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.PlatformHandoffDoesNotHoldAssignmentCommitLock
// business: Primary B/C1 协议及设备资源 / Platform Handoff Does Not Hold Assignment Commit Lock
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(readyWhileBlocked, std::future_status::ready) | EXPECT_TRUE(inspect.get())
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,PlatformHandoffDoesNotHoldAssignmentCommitLock)
{
    for (bool threePhase : {false, true}) {
        SCOPED_TRACE(threePhase ? "C1 CHECK" : "B");
        RadioResourceTestFixture fixture;
        std::promise<void> entered;
        auto platformEntered = entered.get_future();
        std::promise<void> release;
        auto releasePlatform = release.get_future();
        fixture.simPlatform_.simOnSynchronousResponse_ = [&](uint64_t, const SimRadioSwitchRequest &request) {
            if (!(request.simTarget_ == SimSlotId {1})) { return; }
            entered.set_value();
            releasePlatform.wait();
        };
        auto start = std::async(std::launch::async, [&] { return fixture.Start(threePhase); });
        platformEntered.wait();

        auto inspect = std::async(std::launch::async, [&] {
            return fixture.simService_->HasPendingDeviceEffects();
        });
        const auto readyWhileBlocked = inspect.wait_for(std::chrono::seconds(2));
        release.set_value();
        (void)start.get();
        EXPECT_EQ(readyWhileBlocked, std::future_status::ready);
        EXPECT_TRUE(inspect.get());
    }
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.ResourceSubmitDuplicatesDeduplicateAndConflictsQuarantine
// business: Primary B/C1 协议及设备资源 / Resource Submit Duplicates Deduplicate And Conflicts Quarantine
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimResourceRadioRuntime::AcceptDeviceResult
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(duplicate.radio.ReadResourceState(duplicate.key),SimResourceState::Available) | EXPECT_EQ(conflict.radio.ReadResourceState(conflict.key),SimResourceState::Quarantined) | EXPECT_TRUE(conflict.completion.results.empty())
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,ResourceSubmitDuplicatesDeduplicateAndConflictsQuarantine)
{
    RadioResourceTestFixture duplicate;
    duplicate.simPlatform_.simOnSynchronousResponse_=[&](uint64_t token,const SimRadioSwitchRequest &request) {
        const SimRadioDeviceResult evidence {token,Result(request,SimEffectKnowledge::ConfirmedApplied,0),true,true,
            false,std::make_optional(static_cast<int32_t>(token))};
        EXPECT_TRUE(duplicate.simRadio_.AcceptDeviceResult(evidence));
        EXPECT_TRUE(duplicate.simRadio_.AcceptDeviceResult(evidence));
    };
    duplicate.Start(false);
    ASSERT_TRUE(duplicate.simScheduler_.WaitOwnerIdle());
    EXPECT_EQ(duplicate.simCompletion_.simResults_,(std::vector<int32_t>{0}));
    EXPECT_EQ(duplicate.simRadio_.ReadResourceState(duplicate.simKey_),SimResourceState::Available);

    RadioResourceTestFixture conflict;
    conflict.simPlatform_.simOnSynchronousResponse_=[&](uint64_t token,const SimRadioSwitchRequest &request) {
        EXPECT_TRUE(conflict.simRadio_.AcceptDeviceResult({token,
            Result(request,SimEffectKnowledge::ConfirmedApplied,0),true,true,false,
            std::make_optional(static_cast<int32_t>(token))}));
        EXPECT_TRUE(conflict.simRadio_.AcceptDeviceResult({token,
            Result(request,SimEffectKnowledge::ConfirmedNotApplied,kLegacyLocalPointerNull),true,true,false,
            std::make_optional(static_cast<int32_t>(token))}));
    };
    conflict.Start(false);
    EXPECT_EQ(conflict.simRadio_.ReadResourceState(conflict.simKey_),SimResourceState::Quarantined);
    EXPECT_TRUE(conflict.simCompletion_.simResults_.empty());
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.ResourceSubmitConfirmedNotSentRejectsContradictoryCallback
// business: Primary B/C1 协议及设备资源 / Resource Submit Confirmed Not Sent Rejects Contradictory Callback
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimResourceRadioRuntime::AcceptDeviceResult
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Quarantined) | EXPECT_TRUE(f.simCompletion_.simResults_.empty())
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,ResourceSubmitConfirmedNotSentRejectsContradictoryCallback)
{
    RadioResourceTestFixture f;
    f.simPlatform_.simDisposition_=SimRadioSubmitDisposition::ConfirmedNotSent;
    f.simPlatform_.simOnSynchronousResponse_=[&](uint64_t token,const SimRadioSwitchRequest &request) {
        EXPECT_TRUE(f.simRadio_.AcceptDeviceResult({token,
            Result(request,SimEffectKnowledge::ConfirmedApplied,0),true,true,false,
            std::make_optional(static_cast<int32_t>(token))}));
    };
    f.Start(false);
    EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Quarantined);
    EXPECT_TRUE(f.simCompletion_.simResults_.empty());
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.ResourceSubmitMemberCannotDuplicateOrReleaseAnotherInSubmit
// business: Primary B/C1 协议及设备资源 / Resource Submit Member Cannot Duplicate Or Release Another In Submit
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: component_integration
// entry_type: direct_component
// production_entry: SimResourceRadioRuntime::SwitchPrimaryRadio
// production_source: device/resource/resource_radio_runtime.cpp
// call_chain: SimResourceRadioRuntime::SwitchPrimaryRadio ⇢ 后续输入/回执：SimResourceRadioRuntime::AcceptDeviceResult
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(rivalCalls, 0u) | EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_), SimResourceState::Quarantined) | EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_), SimResourceState::Available)
// breakpoints: device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::SwitchPrimaryRadio
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,ResourceSubmitMemberCannotDuplicateOrReleaseAnotherInSubmit)
{
    RadioResourceTestFixture f;
    const SimRadioSwitchRequest first {{SimRequestId{1,{6,2},SimRequestOwner::Assignment},2,0},
        {0},{"m1"},SimPrimarySwitchMode::ThreePhaseProtocol,std::nullopt,1,1,2,
        f.simPlatform_.simProtocolMembers_.front(), std::nullopt, f.simPlatform_.simProtocolMembers_};
    auto second = first;
    second.simTarget_ = {1};
    second.simMember_ = f.simPlatform_.simProtocolMembers_.back();
    auto rival = first;
    rival.simStep_.simRequest_.simValue_ = 2;
    unsigned firstCalls = 0;
    unsigned secondCalls = 0;
    unsigned rivalCalls = 0;
    f.simPlatform_.simOnSynchronousResponse_ = [&](uint64_t, const SimRadioSwitchRequest &request) {
        if (request.simStep_ == rival.simStep_) { ++rivalCalls; return; }
        if (request.simTarget_ == second.simTarget_) { ++secondCalls; return; }
        if (++firstCalls != 1) { return; }

        f.simRadio_.SwitchPrimaryRadio(first, kOnlyRadioQualification);
        f.simPlatform_.simDisposition_ = SimRadioSubmitDisposition::ConfirmedNotSent;
        f.simRadio_.SwitchPrimaryRadio(second, kOnlyRadioQualification);
        EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_), SimResourceState::InFlight);
        EXPECT_FALSE(f.simRadio_.Recover(first.simStep_, {first.simStep_, SimEffectKnowledge::ConfirmedNotApplied,
            true, true, true}));
        f.simRadio_.SwitchPrimaryRadio(rival, kOnlyRadioQualification);
        f.simPlatform_.simDisposition_ = SimRadioSubmitDisposition::HandoffAccepted;
    };
    f.simRadio_.SwitchPrimaryRadio(first, kOnlyRadioQualification);
    EXPECT_EQ(firstCalls, 1u);
    EXPECT_EQ(secondCalls, 1u);
    EXPECT_EQ(rivalCalls, 0u);
    EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_), SimResourceState::Quarantined);
    ASSERT_EQ(f.simPlatform_.simRequests_.size(), 1u);
    const auto token = f.simPlatform_.simRequests_.front().first;
    EXPECT_EQ(f.simRadio_.ReadTransportSerial(token), static_cast<int32_t>(token));
    EXPECT_TRUE(f.simRadio_.AcceptDeviceResult({token, Result(first, SimEffectKnowledge::ConfirmedApplied, 0),
        true, true, true, static_cast<int32_t>(token)}));
    EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_), SimResourceState::Quarantined);
    ASSERT_TRUE(f.simRadio_.RecoverProtocolRound({first.simStep_, first.simProtocolSession_, first.simRoundMembers_,
        SimEffectKnowledge::ConfirmedNotApplied, true, true, true}));
    EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_), SimResourceState::Available);
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.ResourceStopSealsUnsubmittedMembersAndRetainsOriginalTransmission
// business: Primary B/C1 协议及设备资源 / Resource Stop Seals Unsubmitted Members And Retains Original Transmission
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: component_integration
// entry_type: direct_component
// production_entry: SimResourceRadioRuntime::SwitchPrimaryRadio
// production_source: device/resource/resource_radio_runtime.cpp
// call_chain: SimResourceRadioRuntime::SwitchPrimaryRadio ⇢ 后续输入/回执：SimResourceRadioRuntime::AcceptDeviceResult
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_FALSE(fixture.simRadio_.DeviceResourcesDrained()) | EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained()) | EXPECT_EQ(fixture.simRadio_.ReadResourceState(fixture.simKey_), SimResourceState::Available)
// breakpoints: device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::SwitchPrimaryRadio
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,ResourceStopSealsUnsubmittedMembersAndRetainsOriginalTransmission)
{
    RadioResourceTestFixture fixture;
    const SimRadioSwitchRequest original {{SimRequestId {1, {6, 2}, SimRequestOwner::Assignment}, 2, 0},
        {0}, {"m1"}, SimPrimarySwitchMode::ThreePhaseProtocol, std::nullopt, 1, 1, 2,
        fixture.simPlatform_.simProtocolMembers_.front(), std::nullopt, fixture.simPlatform_.simProtocolMembers_};
    auto unsubmitted = original;
    unsubmitted.simTarget_ = {1};
    unsubmitted.simMember_ = fixture.simPlatform_.simProtocolMembers_.back();

    fixture.simPlatform_.simOnSynchronousResponse_ = [&](uint64_t, const SimRadioSwitchRequest &) {
        EXPECT_FALSE(fixture.simRadio_.StopAcceptingAndObserveDrained());
        EXPECT_EQ(fixture.simRadio_.SwitchPrimaryRadio(unsubmitted, kOnlyRadioQualification),
            SimRadioSubmitDisposition::HandoffUnknown);
        EXPECT_EQ(fixture.simRadio_.ReadResourceState(fixture.simKey_), SimResourceState::InFlight);
    };
    ASSERT_EQ(fixture.simRadio_.SwitchPrimaryRadio(original, kOnlyRadioQualification),
        SimRadioSubmitDisposition::HandoffAccepted);
    ASSERT_EQ(fixture.simPlatform_.simRequests_.size(), 1u);
    EXPECT_EQ(fixture.simRadio_.ReadResourceState(fixture.simKey_), SimResourceState::Quarantined);
    const auto token = fixture.simPlatform_.simRequests_.front().first;
    const auto result = Result(original, SimEffectKnowledge::ConfirmedApplied, 0);
    EXPECT_FALSE(fixture.simRadio_.AcceptDeviceResult({token, result, true, true, false, static_cast<int32_t>(token)}));
    EXPECT_TRUE(fixture.simRadio_.AcceptDeviceResult({token, result, true, true, true, static_cast<int32_t>(token)}));
    EXPECT_FALSE(fixture.simRadio_.DeviceResourcesDrained());
    ASSERT_TRUE(fixture.simRadio_.RecoverProtocolRound({original.simStep_, original.simProtocolSession_, original.simRoundMembers_,
        SimEffectKnowledge::ConfirmedNotApplied, true, true, true}));
    EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained());
    EXPECT_EQ(fixture.simRadio_.ReadResourceState(fixture.simKey_), SimResourceState::Available);
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.ResourceBarrierIsNotAcquiredForC0
// business: Primary B/C1 协议及设备资源 / Resource Barrier Is Not Acquired For C0
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Available) | EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{0}))
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,ResourceBarrierIsNotAcquiredForC0)
{
    RadioResourceTestFixture f;
    f.simPlatform_.simAlreadyPrimary_=true;
    f.StartC0();
    EXPECT_TRUE(f.simPlatform_.simRequests_.empty());
    EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Available);
    EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{0}));
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.ResourceBarrierConfirmedNotSentReturnsAvailable
// business: Primary B/C1 协议及设备资源 / Resource Barrier Confirmed Not Sent Returns Available
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(f.simCompletion_.simResults_, (std::vector<int32_t> {kLegacyLocalPointerNull})) | EXPECT_TRUE(f.ResultAt(0, SimEffectKnowledge::ConfirmedApplied, 0)) | EXPECT_EQ(f.simCompletion_.simResults_, (std::vector<int32_t> {kLegacyLocalPointerNull, 0}))
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,ResourceBarrierConfirmedNotSentReturnsAvailable)
{
    RadioResourceTestFixture f;
    f.simPlatform_.simDisposition_=SimRadioSubmitDisposition::ConfirmedNotSent;
    f.Start(false);
    EXPECT_TRUE(f.simPlatform_.simRequests_.empty());
    EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Available);
    EXPECT_FALSE(f.simService_->HasPendingDeviceEffects());
    EXPECT_EQ(f.simCompletion_.simResults_, (std::vector<int32_t> {kLegacyLocalPointerNull}));

    f.simPlatform_.simDisposition_ = SimRadioSubmitDisposition::HandoffAccepted;
    f.simService_->StartPrimarySwitch({SimSlotTarget{{1}}, true,
        {SimSynchronousCompletionRoute{SimSynchronousWaitRef{62}}, false}, std::nullopt, f.simTarget_});
    ASSERT_EQ(f.simPlatform_.simRequests_.size(), 1u);
    EXPECT_TRUE(f.ResultAt(0, SimEffectKnowledge::ConfirmedApplied, 0));
    EXPECT_EQ(f.simCompletion_.simResults_, (std::vector<int32_t> {kLegacyLocalPointerNull, 0}));
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.UncertainPreferenceRetainsOriginalStoreReceiptWithoutRadioCommand
// business: Primary B/C1 协议及设备资源 / Uncertain Preference Retains Original Store Receipt Without Radio Command
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::ReconcileTrackedParameter
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {kLegacyLocalPointerNull, -1})) | EXPECT_TRUE(fixture.ResultAt(0, SimEffectKnowledge::ConfirmedApplied, 0)) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {kLegacyLocalPointerNull, -1, 0}))
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,UncertainPreferenceRetainsOriginalStoreReceiptWithoutRadioCommand)
{
    RadioResourceTestFixture fixture;
    fixture.simParameters_.simUncertainKey_ = SimTrackedParameterKey::Preference;
    const auto original = fixture.Start(false);
    ASSERT_TRUE(fixture.simParameters_.simUncertainWrite_);
    const auto write = *fixture.simParameters_.simUncertainWrite_;
    EXPECT_EQ(write.simOriginal_.simRequest_, original);
    EXPECT_EQ(write.simKey_, SimTrackedParameterKey::Preference);
    EXPECT_TRUE(fixture.simPlatform_.simRequests_.empty());
    EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained());
    EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {kLegacyLocalPointerNull}));
    EXPECT_TRUE(fixture.simService_->ReadPrimaryProjectionReceipt());

    const auto next = [&] {
        fixture.simService_->StartPrimarySwitch({SimSlotTarget{{1}}, true,
            {SimSynchronousCompletionRoute{SimSynchronousWaitRef{62}}, false}, std::nullopt, fixture.simTarget_});
    };
    next();
    EXPECT_EQ(fixture.simParameters_.simWrites_.size(), 1u);
    EXPECT_TRUE(fixture.simPlatform_.simRequests_.empty());

    auto wrong = write;
    ++wrong.simOriginal_.simStep_;
    fixture.simParameters_.simParameterEvidence_ = SimTrackedParameterEvidence {wrong, {{0, true}, SimEffectKnowledge::ConfirmedApplied}};
    EXPECT_FALSE(fixture.simService_->ReconcileTrackedParameter(write));
    EXPECT_TRUE(fixture.simService_->ReadPrimaryProjectionReceipt());

    fixture.simParameters_.simValues_[kPreference] = "true";
    fixture.simParameters_.simParameterEvidence_ = SimTrackedParameterEvidence {write, {{0, true}, SimEffectKnowledge::ConfirmedApplied}};
    EXPECT_TRUE(fixture.simService_->ReconcileTrackedParameter(write));
    EXPECT_FALSE(fixture.simService_->ReadPrimaryProjectionReceipt());
    EXPECT_TRUE(fixture.simOutput_.simRoles_.empty());
    EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {kLegacyLocalPointerNull, -1}));

    fixture.simParameters_.simUncertainKey_.reset();
    next();
    ASSERT_EQ(fixture.simPlatform_.simRequests_.size(), 1u);
    EXPECT_TRUE(fixture.ResultAt(0, SimEffectKnowledge::ConfirmedApplied, 0));
    EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {kLegacyLocalPointerNull, -1, 0}));
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.DeviceSuccessDoesNotRetireUncertainPrimaryParameter
// business: Primary B/C1 协议及设备资源 / Device Success Does Not Retire Uncertain Primary Parameter
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::ReconcileTrackedParameter
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {kLegacyLocalPointerNull})) | EXPECT_FALSE(fixture.simService_->ReadPrimaryProjectionReceipt()) | EXPECT_FALSE(fixture.simService_->ReadLegacyAssignment().lastPrimary)
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,DeviceSuccessDoesNotRetireUncertainPrimaryParameter)
{
    RadioResourceTestFixture fixture;
    fixture.simParameters_.simUncertainKey_ = SimTrackedParameterKey::PrimaryIccid;
    const auto request = fixture.Start(false);
    ASSERT_EQ(fixture.simPlatform_.simRequests_.size(), 1u);
    EXPECT_TRUE(fixture.ResultAt(0, SimEffectKnowledge::ConfirmedApplied, 0));

    ASSERT_TRUE(fixture.simParameters_.simUncertainWrite_);
    const auto write = *fixture.simParameters_.simUncertainWrite_;
    EXPECT_EQ(write.simOriginal_.simRequest_, request);
    EXPECT_GT(write.simOriginal_.simStep_, fixture.simPlatform_.simRequests_.front().second.simStep_.simStep_);
    ASSERT_TRUE(fixture.simService_->ReadPrimaryProjectionReceipt());
    EXPECT_EQ(fixture.simService_->ReadPrimaryProjectionReceipt()->simOutstanding_, SimAssignmentService::SimPrimaryProjectionStage::PrimaryParameters);
    EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained());
    EXPECT_FALSE(fixture.simService_->HasPendingDeviceEffects());
    EXPECT_TRUE(fixture.simOutput_.simRoles_.empty());
    EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {kLegacyLocalPointerNull}));
    EXPECT_EQ(fixture.simParameters_.simValues_[kData], "0");

    fixture.simService_->RequestStopAccepting();
    fixture.simTopology_.AcceptCardRemoval(fixture.simTarget_);
    EXPECT_FALSE(fixture.simService_->ReconcileTrackedParameter(write));
    fixture.simParameters_.simValues_[kIccid] = kEncoded1;
    fixture.simParameters_.simParameterEvidence_ = SimTrackedParameterEvidence {write, {{0, true}, SimEffectKnowledge::ConfirmedApplied}};
    EXPECT_TRUE(fixture.simService_->ReconcileTrackedParameter(write));
    EXPECT_FALSE(fixture.simService_->ReadPrimaryProjectionReceipt());
    EXPECT_FALSE(fixture.simService_->ReadLegacyAssignment().simLastPrimary_);
    EXPECT_TRUE(fixture.simOutput_.simRoles_.empty());
    EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {kLegacyLocalPointerNull}));
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.SuccessfulDeviceEndAfterBindingRemovalCannotReportBusinessSuccess
// business: Primary B/C1 协议及设备资源 / Successful Device End After Binding Removal Cannot Report Business Success
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_FALSE(fixture.simService_->ReadLegacyAssignment().lastPrimary) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {kLegacyLocalPointerNull})) | EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained())
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,SuccessfulDeviceEndAfterBindingRemovalCannotReportBusinessSuccess)
{
    RadioResourceTestFixture fixture;
    fixture.Start(false);
    ASSERT_EQ(fixture.simPlatform_.simRequests_.size(), 1u);
    const auto original = fixture.simPlatform_.simRequests_.front().second.simStep_;
    fixture.simPlatform_.simBeforeEnd_ = [&] {
        fixture.simTopology_.AcceptCardRemoval(fixture.simTarget_);
        const auto replacement = fixture.simTopology_.AcceptStoredDiscovery(Discovery(1, 3, "replacement-card"),
            Account({9}, "replacement-card", {1}), Stored({9}));
        EXPECT_TRUE(replacement);
    };

    EXPECT_TRUE(fixture.ResultAt(0, SimEffectKnowledge::ConfirmedApplied, 0));

    ASSERT_EQ(fixture.simParameters_.simWrites_.size(), 1u);
    EXPECT_EQ(fixture.simParameters_.simWrites_.front().first, kPreference);
    EXPECT_TRUE(fixture.simOutput_.simRoles_.empty());
    EXPECT_FALSE(fixture.simService_->ReadLegacyAssignment().simLastPrimary_);
    EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {kLegacyLocalPointerNull}));
    EXPECT_EQ(fixture.simService_->ReadPrimaryDeviceEvidence(original), SimEffectKnowledge::ConfirmedApplied);
    EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained());
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.ResourceBarrierBEndsBeforeResultIsDelivered
// business: Primary B/C1 协议及设备资源 / Resource Barrier B Ends Before Result Is Delivered
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Available) | EXPECT_FALSE(f.ResultAt(0,SimEffectKnowledge::ConfirmedApplied,0)) | EXPECT_EQ(f.simRadio_.RejectedStaleResults(),1u)
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,ResourceBarrierBEndsBeforeResultIsDelivered)
{
    RadioResourceTestFixture f;
    f.Start(false);
    ASSERT_EQ(f.simPlatform_.simRequests_.size(),1u);
    EXPECT_EQ(f.simRadio_.ReadTransportSerial(f.simPlatform_.simRequests_[0].first),
        std::make_optional(static_cast<int32_t>(f.simPlatform_.simRequests_[0].first)));
    EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::InFlight);
    EXPECT_TRUE(f.simCompletion_.simResults_.empty());
    EXPECT_TRUE(f.ResultAt(0,SimEffectKnowledge::ConfirmedApplied,0));
    EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{0}));
    EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Available);
    EXPECT_FALSE(f.ResultAt(0,SimEffectKnowledge::ConfirmedApplied,0));
    EXPECT_EQ(f.simRadio_.RejectedStaleResults(),1u);
    EXPECT_EQ(f.simParameters_.simValues_.at(kPrimary),"1");
    EXPECT_EQ(f.simParameters_.simValues_.at(kData),"1");
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.ResourceBarrierRejectsWrongBindingWithoutReleasingLease
// business: Primary B/C1 协议及设备资源 / Resource Barrier Rejects Wrong Binding Without Releasing Lease
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimResourceRadioRuntime::AcceptDeviceResult
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_TRUE(f.ResultAt(0,SimEffectKnowledge::ConfirmedApplied,0)) | EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Available) | EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{0}))
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,ResourceBarrierRejectsWrongBindingWithoutReleasingLease)
{
    RadioResourceTestFixture f;
    f.Start(false);
    ASSERT_EQ(f.simPlatform_.simRequests_.size(),1u);
    auto wrong=Result(f.simPlatform_.simRequests_[0].second,SimEffectKnowledge::ConfirmedApplied,0);
    wrong.simExpectedBinding_=SimBindingRef{{9},{1},9};
    EXPECT_FALSE(f.simRadio_.AcceptDeviceResult({f.simPlatform_.simRequests_[0].first,wrong,true,true,false,
        std::make_optional(static_cast<int32_t>(f.simPlatform_.simRequests_[0].first))}));
    EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::InFlight);
    EXPECT_TRUE(f.simCompletion_.simResults_.empty());
    EXPECT_TRUE(f.ResultAt(0,SimEffectKnowledge::ConfirmedApplied,0));
    EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Available);
    EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{0}));
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.ResourceRejectsOldSerialOnCurrentTransportToken
// business: Primary B/C1 协议及设备资源 / Resource Rejects Old Serial On Current Transport Token
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimResourceRadioRuntime::AcceptDeviceResult
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_FALSE(f.simRadio_.AcceptDeviceResult({sent.first,response,true,true})) | EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::InFlight) | EXPECT_EQ(f.simRadio_.RejectedStaleResults(),2u)
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,ResourceRejectsOldSerialOnCurrentTransportToken)
{
    RadioResourceTestFixture f;
    f.Start(true);
    ASSERT_EQ(f.simPlatform_.simRequests_.size(),2u);
    const auto &sent=f.simPlatform_.simRequests_[1];
    auto response=Result(sent.second,SimEffectKnowledge::ConfirmedApplied,0);
    EXPECT_FALSE(f.simRadio_.AcceptDeviceResult({sent.first,response,true,true}));
    EXPECT_FALSE(f.simRadio_.AcceptDeviceResult({sent.first,response,true,true,false,
        std::make_optional(static_cast<int32_t>(f.simPlatform_.simRequests_[0].first))}));
    EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::InFlight);
    EXPECT_EQ(f.simRadio_.RejectedStaleResults(),2u);
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.ResourceBarrierRejectsDuplicateMemberSubmission
// business: Primary B/C1 协议及设备资源 / Resource Barrier Rejects Duplicate Member Submission
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: component_integration
// entry_type: direct_component
// production_entry: SimResourceRadioRuntime::SwitchPrimaryRadio
// production_source: device/resource/resource_radio_runtime.cpp
// call_chain: SimResourceRadioRuntime::SwitchPrimaryRadio
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(f.simRadio_.SwitchPrimaryRadio(duplicate, kOnlyRadioQualification), SimRadioSubmitDisposition::HandoffUnknown) | EXPECT_EQ(f.simPlatform_.simRequests_.size(),2u) | EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::InFlight)
// breakpoints: device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::SwitchPrimaryRadio
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,ResourceBarrierRejectsDuplicateMemberSubmission)
{
    RadioResourceTestFixture f;
    f.Start(true);
    ASSERT_EQ(f.simPlatform_.simRequests_.size(),2u);
    const auto duplicate=f.simPlatform_.simRequests_[0].second;
    EXPECT_EQ(f.simRadio_.SwitchPrimaryRadio(duplicate, kOnlyRadioQualification), SimRadioSubmitDisposition::HandoffUnknown);
    EXPECT_EQ(f.simPlatform_.simRequests_.size(),2u);
    EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::InFlight);
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.ResourceBarrierBTimeoutQuarantinesUntilRealRecovery
// business: Primary B/C1 协议及设备资源 / Resource Barrier B Timeout Quarantines Until Real Recovery
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::AcceptPrimarySwitchTimeout
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Quarantined) | EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{kLegacyLocalPointerNull}))
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,ResourceBarrierBTimeoutQuarantinesUntilRealRecovery)
{
    RadioResourceTestFixture f;
    const auto request=f.Start(false);
    ASSERT_EQ(f.simPlatform_.simRequests_.size(),1u);
    EXPECT_TRUE(f.simService_->AcceptPrimarySwitchTimeout(request,45000));
    EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Quarantined);
    EXPECT_FALSE(f.simService_->AcceptProtocolRetryDue(request));
    EXPECT_FALSE(f.simRadio_.Recover(f.simPlatform_.simRequests_[0].second.simStep_,
        {f.simPlatform_.simRequests_[0].second.simStep_,SimEffectKnowledge::Unknown,false,true,true}));
    EXPECT_FALSE(f.simRadio_.Recover(f.simPlatform_.simRequests_[0].second.simStep_,
        {f.simPlatform_.simRequests_[0].second.simStep_,SimEffectKnowledge::ConfirmedNotApplied,true,true,true}));
    EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Quarantined);
    EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{kLegacyLocalPointerNull}));
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.ResourceTimeoutDuringSubmitReleasesOnlyAfterConfirmedNotSent
// business: Primary B/C1 协议及设备资源 / Resource Timeout During Submit Releases Only After Confirmed Not Sent
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::AcceptPrimarySwitchTimeout → SimResourceRadioRuntime::AcceptDeviceResult
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(fixture.simRadio_.ReadResourceState(fixture.simKey_), SimResourceState::Available) | EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained()) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {kLegacyLocalPointerNull}))
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,ResourceTimeoutDuringSubmitReleasesOnlyAfterConfirmedNotSent)
{
    for (bool stopAfterTimeout : {false, true}) {
        SCOPED_TRACE(stopAfterTimeout);
        RadioResourceTestFixture fixture;
        fixture.simPlatform_.simDisposition_ = SimRadioSubmitDisposition::ConfirmedNotSent;
        std::optional<std::pair<uint64_t, SimRadioSwitchRequest>> original;
        fixture.simPlatform_.simOnSynchronousResponse_ = [&](uint64_t token, const auto &request) {
            original.emplace(token, request);
            EXPECT_TRUE(fixture.simService_->AcceptPrimarySwitchTimeout(request.simStep_.simRequest_, 45000));
            EXPECT_EQ(fixture.simRadio_.ReadResourceState(fixture.simKey_), SimResourceState::InFlight);
            EXPECT_FALSE(fixture.simRadio_.DeviceResourcesDrained());
            if (stopAfterTimeout) { EXPECT_FALSE(fixture.simRadio_.StopAcceptingAndObserveDrained()); }
        };

        const auto request = fixture.Start(false);

        ASSERT_TRUE(original);
        EXPECT_EQ(fixture.simPlatform_.simEnded_, 1u);
        EXPECT_TRUE(fixture.simPlatform_.simRequests_.empty());
        EXPECT_EQ(fixture.simRadio_.SubmittedCommands(), 0u);
        EXPECT_EQ(fixture.simRadio_.ReadResourceState(fixture.simKey_), SimResourceState::Available);
        EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained());
        EXPECT_FALSE(fixture.simService_->HasPendingDeviceEffects());
        EXPECT_FALSE(fixture.simService_->AcceptPrimarySwitchTimeout(request, 45000));
        EXPECT_FALSE(fixture.simRadio_.AcceptDeviceResult({original->first,
            Result(original->second, SimEffectKnowledge::ConfirmedApplied, 0), true, true, true,
            static_cast<int32_t>(original->first)}));
        EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {kLegacyLocalPointerNull}));
    }
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.ResourceTimeoutDuringSubmitRetainsAcceptedOrUnknownHandoff
// business: Primary B/C1 协议及设备资源 / Resource Timeout During Submit Retains Accepted Or Unknown Handoff
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::AcceptPrimarySwitchTimeout
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_TRUE(fixture.ResultAt(0, SimEffectKnowledge::ConfirmedNotApplied, kLegacyLocalPointerNull, false, true, true, true)) | EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained()) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {kLegacyLocalPointerNull}))
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,ResourceTimeoutDuringSubmitRetainsAcceptedOrUnknownHandoff)
{
    for (auto disposition : {SimRadioSubmitDisposition::HandoffAccepted, SimRadioSubmitDisposition::HandoffUnknown}) {
        SCOPED_TRACE(static_cast<int>(disposition));
        RadioResourceTestFixture fixture;
        fixture.simPlatform_.simDisposition_ = disposition;
        fixture.simPlatform_.simOnSynchronousResponse_ = [&](uint64_t, const auto &request) {
            EXPECT_FALSE(fixture.simRadio_.StopAcceptingAndObserveDrained());
            EXPECT_TRUE(fixture.simService_->AcceptPrimarySwitchTimeout(request.simStep_.simRequest_, 45000));
            EXPECT_EQ(fixture.simRadio_.ReadResourceState(fixture.simKey_), SimResourceState::InFlight);
        };

        fixture.Start(false);

        ASSERT_EQ(fixture.simPlatform_.simRequests_.size(), 1u);
        EXPECT_EQ(fixture.simRadio_.SubmittedCommands(), 1u);
        EXPECT_EQ(fixture.simRadio_.ReadResourceState(fixture.simKey_), SimResourceState::Quarantined);
        EXPECT_FALSE(fixture.ResultAt(0, SimEffectKnowledge::ConfirmedNotApplied, kLegacyLocalPointerNull));
        EXPECT_TRUE(fixture.ResultAt(0, SimEffectKnowledge::ConfirmedNotApplied, kLegacyLocalPointerNull,
            false, true, true, true));
        EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained());
        EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {kLegacyLocalPointerNull}));
    }
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.ResourceBarrierLateBResultRecoversOnlyWithCurrentStateProof
// business: Primary B/C1 协议及设备资源 / Resource Barrier Late B Result Recovers Only With Current State Proof
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::AcceptPrimarySwitchTimeout
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Available) | EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{kLegacyLocalPointerNull})) | EXPECT_FALSE(f.simService_->ReadLegacyAssignment().lastPrimary.has_value())
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,ResourceBarrierLateBResultRecoversOnlyWithCurrentStateProof)
{
    RadioResourceTestFixture f;
    const auto request=f.Start(false);
    ASSERT_EQ(f.simPlatform_.simRequests_.size(),1u);
    ASSERT_TRUE(f.simService_->AcceptPrimarySwitchTimeout(request,45000));
    EXPECT_FALSE(f.ResultAt(0,SimEffectKnowledge::ConfirmedNotApplied,kLegacyLocalPointerNull,
        false,true,true,false));
    EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Quarantined);
    EXPECT_TRUE(f.ResultAt(0,SimEffectKnowledge::ConfirmedNotApplied,kLegacyLocalPointerNull,
        false,true,true,true));
    EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Available);
    EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{kLegacyLocalPointerNull}));
    EXPECT_FALSE(f.simService_->ReadLegacyAssignment().simLastPrimary_.has_value());
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.BQueuedNormalEvidenceRemainsAttributableWhenTimeoutWins
// business: Primary B/C1 协议及设备资源 / B Queued Normal Evidence Remains Attributable When Timeout Wins
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimResourceRadioRuntime::AcceptDeviceResult → SimAssignmentService::AcceptPrimarySwitchTimeout
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {kLegacyLocalPointerNull})) | EXPECT_TRUE(fixture.simOutput_.simRoles_.empty()) | EXPECT_FALSE(fixture.simService_->ReadLegacyAssignment().lastPrimary)
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,BQueuedNormalEvidenceRemainsAttributableWhenTimeoutWins)
{
    RadioResourceTestFixture fixture;
    const auto request = fixture.Start(false);
    ASSERT_EQ(fixture.simPlatform_.simRequests_.size(), 1u);
    const auto &[token, original] = fixture.simPlatform_.simRequests_.front();
    const auto effect = Result(original, SimEffectKnowledge::ConfirmedApplied, 0);
    fixture.simScheduler_.BlockOwnerQueue();
    EXPECT_TRUE(fixture.simRadio_.AcceptDeviceResult({token, effect, true, true, false, static_cast<int32_t>(token)}));
    EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained());
    EXPECT_FALSE(fixture.simRadio_.OwnerCallbacksDrained());
    EXPECT_TRUE(fixture.simService_->AcceptPrimarySwitchTimeout(request, 45000));
    EXPECT_FALSE(fixture.simService_->ReadPrimaryDeviceEvidence(original.simStep_));
    fixture.simScheduler_.ReleaseOwnerQueue();
    ASSERT_TRUE(fixture.simScheduler_.WaitOwnerIdle());

    EXPECT_EQ(fixture.simService_->ReadPrimaryDeviceEvidence(original.simStep_), SimEffectKnowledge::ConfirmedApplied);
    EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {kLegacyLocalPointerNull}));
    EXPECT_TRUE(fixture.simOutput_.simRoles_.empty());
    EXPECT_FALSE(fixture.simService_->ReadLegacyAssignment().simLastPrimary_);
    EXPECT_TRUE(fixture.simRadio_.OwnerCallbacksDrained());
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.BSynchronousRecoveryBeforeUnknownHandoffReturnsPreservesEvidence
// business: Primary B/C1 协议及设备资源 / B Synchronous Recovery Before Unknown Handoff Returns Preserves Evidence
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimResourceRadioRuntime::AcceptDeviceResult
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained()) | EXPECT_TRUE(fixture.simOutput_.simRoles_.empty()) | EXPECT_TRUE(fixture.simCompletion_.simResults_.empty())
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,BSynchronousRecoveryBeforeUnknownHandoffReturnsPreservesEvidence)
{
    struct FakeInlineRadioOwnerDispatchPort final : SimRadioOwnerDispatchPort {
        SimRadioOwnerTaskPost PostRadioOwnerTask(std::function<void()> task) override
        {
            task();
            return {SimRadioOwnerTaskDisposition::Queued};
        }
        std::optional<bool> RadioOwnerCallbacksDrained() const override { return true; }
    };
    RadioResourceTestFixture fixture;
    auto owner = std::make_shared<FakeInlineRadioOwnerDispatchPort>();
    fixture.simRadio_.BindOwnerDispatch(owner);
    fixture.simPlatform_.simDisposition_ = SimRadioSubmitDisposition::HandoffUnknown;
    fixture.simPlatform_.simOnSynchronousResponse_ = [&](uint64_t token, const SimRadioSwitchRequest &original) {
        const auto evidence = Result(original, SimEffectKnowledge::ConfirmedNotApplied, kLegacyLocalPointerNull);
        EXPECT_TRUE(fixture.simRadio_.AcceptDeviceResult({token, evidence, true, true, true, static_cast<int32_t>(token)}));
    };
    fixture.Start(false);
    ASSERT_EQ(fixture.simPlatform_.simRequests_.size(), 1u);
    const auto step = fixture.simPlatform_.simRequests_.front().second.simStep_;

    EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained());
    EXPECT_EQ(fixture.simService_->ReadPrimaryDeviceEvidence(step), SimEffectKnowledge::ConfirmedNotApplied);
    EXPECT_FALSE(fixture.simService_->ReadPrimaryDeviceEvidence(
        {step.simRequest_, step.simStep_ + 1, step.simAttempt_}));
    EXPECT_TRUE(fixture.simOutput_.simRoles_.empty());
    EXPECT_TRUE(fixture.simService_->HasPendingDeviceEffects());
    EXPECT_TRUE(fixture.simCompletion_.simResults_.empty());
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.ResourceRetainsOwnerDeliveryWhenDispatchIsStopped
// business: Primary B/C1 协议及设备资源 / Resource Retains Owner Delivery When Dispatch Is Stopped
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Available) | EXPECT_TRUE(f.simService_->ReadLegacyAssignment().primarySwitchInProgress) | EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{0}))
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,ResourceRetainsOwnerDeliveryWhenDispatchIsStopped)
{
    RadioResourceTestFixture f;
    f.Start(false);
    f.simScheduler_.simRejectOwnerDispatch_=true;
    EXPECT_FALSE(f.ResultAt(0,SimEffectKnowledge::ConfirmedApplied,0));
    EXPECT_EQ(f.simCompletion_.simResults_.size(),0u);
    EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Available);
    EXPECT_TRUE(f.simService_->ReadLegacyAssignment().simPrimarySwitchInProgress_);
    EXPECT_FALSE(f.simRadio_.OwnerCallbacksDrained());
    f.simScheduler_.simRejectOwnerDispatch_=false;
    EXPECT_TRUE(f.simRadio_.FlushOwnerDeliveries());
    ASSERT_TRUE(f.simScheduler_.WaitOwnerIdle());
    EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{0}));
    EXPECT_TRUE(f.simRadio_.OwnerCallbacksDrained());
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.ResourceRequiresDispatcherBeforeProductSubmit
// business: Primary B/C1 协议及设备资源 / Resource Requires Dispatcher Before Product Submit
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(f.simPlatform_.simRequests_.size(),0u)
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,ResourceRequiresDispatcherBeforeProductSubmit)
{
    RadioResourceTestFixture f;
    f.simRadio_.BindOwnerDispatch(nullptr);
    EXPECT_EQ(f.simPlatform_.simRequests_.size(),0u);
    f.simTarget_=f.Seed();
    f.simService_->StartPrimarySwitch({SimSlotTarget{{1}},true,
        {SimSynchronousCompletionRoute{SimSynchronousWaitRef{64}},false},std::nullopt,f.simTarget_});
    EXPECT_EQ(f.simPlatform_.simRequests_.size(),0u);
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.ResourceC1ConcurrentMemberCallbacksStayOwnerSerialized
// business: Primary B/C1 协议及设备资源 / Resource C1 Concurrent Member Callbacks Stay Owner Serialized
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimResourceRadioRuntime::AcceptDeviceResult
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: ASSERT_TRUE(f.simScheduler_.WaitOwnerIdle()) | EXPECT_EQ(f.simPlatform_.simRequests_.size(),4u) | EXPECT_TRUE(f.simRadio_.ReadResourceState(f.simKey_)==SimResourceState::InFlight)
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,ResourceC1ConcurrentMemberCallbacksStayOwnerSerialized)
{
    RadioResourceTestFixture f;
    f.Start(true);
    ASSERT_EQ(f.simPlatform_.simRequests_.size(),2u);
    auto first=std::async(std::launch::async,[&] {
        const auto &sent=f.simPlatform_.simRequests_[0];
        return f.simRadio_.AcceptDeviceResult({sent.first,
            Result(sent.second,SimEffectKnowledge::ConfirmedApplied,0),true,true,false,
            std::make_optional(static_cast<int32_t>(sent.first))});
    });
    auto second=std::async(std::launch::async,[&] {
        const auto &sent=f.simPlatform_.simRequests_[1];
        return f.simRadio_.AcceptDeviceResult({sent.first,
            Result(sent.second,SimEffectKnowledge::ConfirmedApplied,0),true,true,false,
            std::make_optional(static_cast<int32_t>(sent.first))});
    });
    EXPECT_TRUE(first.get()); EXPECT_TRUE(second.get());
    ASSERT_TRUE(f.simScheduler_.WaitOwnerIdle());
    EXPECT_EQ(f.simPlatform_.simRequests_.size(),4u);
    EXPECT_TRUE(f.simRadio_.ReadResourceState(f.simKey_)==SimResourceState::InFlight);
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.ResourceBarrierC1AutomaticallyRetriesOnlyAfterEachPhaseEnded
// business: Primary B/C1 协议及设备资源 / Resource Barrier C1 Automatically Retries Only After Each Phase Ended
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{kLegacyLocalPointerNull})) | EXPECT_EQ(f.simOutput_.simPhases_.size(),12u) | EXPECT_TRUE(f.simRadio_.DeviceResourcesDrained())
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,ResourceBarrierC1AutomaticallyRetriesOnlyAfterEachPhaseEnded)
{
    RadioResourceTestFixture f;
    const auto request=f.Start(true);
    ASSERT_EQ(f.simPlatform_.simRequests_.size(),2u);
    for (uint32_t round=0;round<6;++round) {
        const size_t begin=round*4;
        ASSERT_EQ(f.simPlatform_.simRequests_.size(),begin+2u);
        EXPECT_TRUE(f.ResultAt(begin,SimEffectKnowledge::ConfirmedNotApplied,kLegacyLocalPointerNull));
        EXPECT_EQ(f.simPlatform_.simRequests_.size(),begin+2u);
        EXPECT_TRUE(f.ResultAt(begin+1,SimEffectKnowledge::ConfirmedNotApplied,kLegacyLocalPointerNull));
        ASSERT_EQ(f.simPlatform_.simRequests_.size(),begin+4u);
        EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::InFlight);
        EXPECT_TRUE(f.ResultAt(begin+2,SimEffectKnowledge::ConfirmedApplied,0));
        EXPECT_TRUE(f.ResultAt(begin+3,SimEffectKnowledge::ConfirmedApplied,0));
        EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Available);
        EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{kLegacyLocalPointerNull}));
        if (round<5) {
            f.simScheduler_.Advance(1000);
            ASSERT_TRUE(f.simScheduler_.WaitUntil(round+1,round+1));
            ASSERT_TRUE(f.simScheduler_.WaitIdle());
            ASSERT_EQ(f.simPlatform_.simRequests_.size(),begin+6u);
            EXPECT_EQ(f.simPlatform_.simRequests_.back().second.simStep_.simRequest_,request);
        }
    }
    EXPECT_EQ(f.simPlatform_.simRequests_.size(),24u);
    EXPECT_EQ(f.simScheduler_.Audit().simDelivered_,5u);
    EXPECT_EQ(f.simOutput_.simPhases_.size(),12u);
    EXPECT_EQ(f.simParameters_.simValues_.at(kPrimary),"0");
    EXPECT_EQ(f.simParameters_.simValues_.at(kIccid),kEncoded0);
    EXPECT_EQ(f.simParameters_.simValues_.at(kData),"0");
    EXPECT_TRUE(f.simRadio_.DeviceResourcesDrained());
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.ResourceBarrierC1UpdateNotifyCannotCompleteWithoutReuseEvidence
// business: Primary B/C1 协议及设备资源 / Resource Barrier C1 Update Notify Cannot Complete Without Reuse Evidence
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_TRUE(f.ResultAt(2,SimEffectKnowledge::ConfirmedApplied,0,true,true,true,true)) | EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Available) | EXPECT_EQ(f.simCompletion_.simResults_.size(),1u)
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,ResourceBarrierC1UpdateNotifyCannotCompleteWithoutReuseEvidence)
{
    RadioResourceTestFixture f;
    f.Start(true);
    EXPECT_TRUE(f.ResultAt(0,SimEffectKnowledge::ConfirmedApplied,0));
    EXPECT_TRUE(f.ResultAt(1,SimEffectKnowledge::ConfirmedApplied,0));
    ASSERT_EQ(f.simPlatform_.simRequests_.size(),4u);
    EXPECT_FALSE(f.ResultAt(2,SimEffectKnowledge::ConfirmedApplied,0,false,true,true));
    EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::InFlight);
    EXPECT_FALSE(f.ResultAt(2,SimEffectKnowledge::ConfirmedApplied,0,true,true,false));
    EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Quarantined);
    EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{kLegacyLocalPointerNull}));
    EXPECT_TRUE(f.ResultAt(3,SimEffectKnowledge::ConfirmedApplied,0,true,true,true,true));
    EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Quarantined);
    EXPECT_TRUE(f.ResultAt(2,SimEffectKnowledge::ConfirmedApplied,0,true,true,true,true));
    EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Quarantined);
    const auto &first = f.simPlatform_.simRequests_.front().second;
    ASSERT_TRUE(f.simRadio_.RecoverProtocolRound({first.simStep_, first.simProtocolSession_, first.simRoundMembers_,
        SimEffectKnowledge::ConfirmedNotApplied, true, true, true}));
    EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Available);
    EXPECT_EQ(f.simPlatform_.simRequests_.size(),4u);
    EXPECT_EQ(f.simCompletion_.simResults_.size(),1u);
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.ResourceBarrierDoesNotScheduleRetryBeforeCompleteMembersEnd
// business: Primary B/C1 协议及设备资源 / Resource Barrier Does Not Schedule Retry Before Complete Members End
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_TRUE(f.ResultAt(2,SimEffectKnowledge::ConfirmedApplied,0)) | EXPECT_TRUE(f.ResultAt(3,SimEffectKnowledge::ConfirmedApplied,0)) | EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Available)
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,ResourceBarrierDoesNotScheduleRetryBeforeCompleteMembersEnd)
{
    RadioResourceTestFixture f;
    const auto request=f.Start(true);
    EXPECT_TRUE(f.ResultAt(0,SimEffectKnowledge::ConfirmedNotApplied,kLegacyLocalPointerNull));
    EXPECT_TRUE(f.ResultAt(1,SimEffectKnowledge::ConfirmedNotApplied,kLegacyLocalPointerNull));
    ASSERT_EQ(f.simPlatform_.simRequests_.size(),4u);
    EXPECT_TRUE(f.ResultAt(2,SimEffectKnowledge::ConfirmedApplied,0));
    EXPECT_EQ(f.simScheduler_.Audit().simScheduled_,0u);
    EXPECT_FALSE(f.simScheduler_.OwnerCall([&] { return f.simService_->AcceptProtocolRetryDue(request); }));
    EXPECT_TRUE(f.ResultAt(3,SimEffectKnowledge::ConfirmedApplied,0));
    EXPECT_EQ(f.simScheduler_.Audit().simScheduled_,1u);
    EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Available);
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.ResourceCallbackAfterOwnerDestructionCannotAccessDanglingSink
// business: Primary B/C1 协议及设备资源 / Resource Callback After Owner Destruction Cannot Access Dangling Sink
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_TRUE(f.ResultAt(0,SimEffectKnowledge::ConfirmedApplied,0)) | EXPECT_EQ(f.simCompletion_.simResults_.size(),0u) | EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Available)
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,ResourceCallbackAfterOwnerDestructionCannotAccessDanglingSink)
{
    RadioResourceTestFixture f;
    f.Start(false);
    ASSERT_EQ(f.simPlatform_.simRequests_.size(),1u);
    const auto weak=std::weak_ptr<SimAssignmentService>(f.simService_);
    f.simService_.reset();
    EXPECT_TRUE(weak.expired());
    EXPECT_TRUE(f.ResultAt(0,SimEffectKnowledge::ConfirmedApplied,0));
    EXPECT_EQ(f.simCompletion_.simResults_.size(),0u);
    EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Available);
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.ResourceBarrierStopSeparatesOwnerAndDeviceDrain
// business: Primary B/C1 协议及设备资源 / Resource Barrier Stop Separates Owner And Device Drain
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_TRUE(f.ResultAt(0,SimEffectKnowledge::ConfirmedApplied,0)) | EXPECT_TRUE(f.simRadio_.DeviceResourcesDrained()) | EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{0}))
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,ResourceBarrierStopSeparatesOwnerAndDeviceDrain)
{
    RadioResourceTestFixture f;
    f.Start(false);
    EXPECT_FALSE(f.simRadio_.StopAcceptingAndObserveDrained());
    EXPECT_FALSE(f.simRadio_.DeviceResourcesDrained());
    EXPECT_TRUE(f.ResultAt(0,SimEffectKnowledge::ConfirmedApplied,0));
    EXPECT_TRUE(f.simRadio_.DeviceResourcesDrained());
    EXPECT_TRUE(f.simRadio_.OwnerCallbacksDrained());
    EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{0}));
    EXPECT_FALSE(f.simService_->StartPrimarySwitch({SimSlotTarget{{1}},true,
        {SimSynchronousCompletionRoute{SimSynchronousWaitRef{62}},false},std::nullopt,f.simTarget_}) == SimRequestId{});
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.BErrorKeepsPreviousRolesAndCompletesOriginalFailure
// business: Primary B/C1 协议及设备资源 / B Error Keeps Previous Roles And Completes Original Failure
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::AcceptRadioStep
// test_doubles: RecordingRadioExecutionPort → SimRadioExecutionPort 或 FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_TRUE(f.simOutput_.simRoles_.empty()) | EXPECT_EQ(f.simOutput_.simPhases_.back(),std::make_pair(std::string("done"),true)) | EXPECT_FALSE(f.simService_.ReadLegacyAssignment().primarySwitchInProgress)
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,BErrorKeepsPreviousRolesAndCompletesOriginalFailure)
{
    PrimaryServiceTestFixture f; const auto request=f.Start(); VerifyBRequest(f);
    f.simService_.AcceptRadioStep(Result(f.simRadio_.simRequests_[0],SimEffectKnowledge::ConfirmedNotApplied,
        kLegacyLocalPointerNull));
    EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{kLegacyLocalPointerNull}));
    EXPECT_EQ(f.simParameters_.simValues_.at(kPrimary),"0");
    EXPECT_EQ(f.simParameters_.simValues_.at(kData),"0");
    EXPECT_TRUE(f.simOutput_.simRoles_.empty());
    EXPECT_EQ(f.simOutput_.simPhases_.back(),std::make_pair(std::string("done"),true));
    EXPECT_FALSE(f.simService_.ReadLegacyAssignment().simPrimarySwitchInProgress_);
    RecordProperty("scenario_id","SIM028-LEGACY-B-ERROR-DUAL-PRIMARY0");
    RecordProperty("primary_observation",Observation(f,kLegacyLocalPointerNull));
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.BTimeoutAt45000KeepsRolesAndRejectsLateReply
// business: Primary B/C1 协议及设备资源 / B Timeout At45000 Keeps Roles And Rejects Late Reply
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::AcceptPrimarySwitchTimeout → SimAssignmentService::AcceptRadioStep → SimAssignmentService::AcceptLateRadioEvidence
// test_doubles: RecordingRadioExecutionPort → SimRadioExecutionPort 或 FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_FALSE(f.simService_.ReadLegacyAssignment().primarySwitchInProgress) | EXPECT_EQ(f.simCompletion_.simResults_.size(),2u) | EXPECT_NE(f.simCompletion_.simResults_.back(),0)
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,BTimeoutAt45000KeepsRolesAndRejectsLateReply)
{
    PrimaryServiceTestFixture f; const auto request=f.Start(); VerifyBRequest(f);
    EXPECT_FALSE(f.simService_.AcceptPrimarySwitchTimeout(request,44999));
    EXPECT_TRUE(f.simService_.AcceptPrimarySwitchTimeout(request,45000));
    EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{kLegacyLocalPointerNull}));
    EXPECT_EQ(f.simParameters_.simValues_.at(kPrimary),"0");
    EXPECT_EQ(f.simParameters_.simValues_.at(kData),"0");
    EXPECT_TRUE(f.simOutput_.simRoles_.empty());
    const auto late=Result(f.simRadio_.simRequests_[0],SimEffectKnowledge::ConfirmedApplied,0);
    f.simService_.AcceptRadioStep(late);
    f.simService_.AcceptLateRadioEvidence(late);
    EXPECT_EQ(f.simCompletion_.simResults_.size(),1u);
    EXPECT_EQ(f.simParameters_.simValues_.at(kPrimary),"0");
    EXPECT_FALSE(f.simService_.ReadLegacyAssignment().simPrimarySwitchInProgress_);
    RecordProperty("scenario_id","SIM028-LEGACY-B-TIMEOUT-DUAL-PRIMARY0");
    RecordProperty("primary_observation", Observation(f,kLegacyLocalPointerNull));
    RecordProperty("timeout_clock","controlled_ms; production deadline=45000");
    f.simService_.StartPrimarySwitch({SimSlotTarget{{1}},true,
        {SimSynchronousCompletionRoute{SimSynchronousWaitRef{46}},false},std::nullopt,f.simTarget_});
    EXPECT_EQ(f.simCompletion_.simResults_.size(),2u);
    EXPECT_NE(f.simCompletion_.simResults_.back(),0);
    EXPECT_EQ(f.simRadio_.simRequests_.size(),1u);
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.BindingChangeAndUnknownEffectsPreserveIsolation
// business: Primary B/C1 协议及设备资源 / Binding Change And Unknown Effects Preserve Isolation
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::AcceptRadioStep → SimAssignmentService::AcceptLateRadioEvidence
// test_doubles: RecordingRadioExecutionPort → SimRadioExecutionPort 或 FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_TRUE(conflict.output.roles.empty()) | ASSERT_EQ(conflict.completion.results.size(),2u) | EXPECT_EQ(conflict.completion.results.size(),2u)
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,BindingChangeAndUnknownEffectsPreserveIsolation)
{
    PrimaryServiceTestFixture changed; const auto request=changed.Start(); ASSERT_EQ(changed.simRadio_.simRequests_.size(),1u);
    changed.simTopology_.AcceptCardRemoval(changed.simTarget_);
    EXPECT_FALSE(changed.simTopology_.ReadPrimaryTarget({1}).has_value());
    const auto replacement=changed.simTopology_.AcceptStoredDiscovery(Discovery(1,3,"replacement-card"),
        Account({9},"replacement-card",{1}),Stored({9}));
    ASSERT_TRUE(replacement.has_value());
    changed.simService_.AcceptRadioStep(Result(changed.simRadio_.simRequests_[0],SimEffectKnowledge::ConfirmedApplied,0));
    EXPECT_EQ(changed.simCompletion_.simResults_,
        (std::vector<int32_t>{kLegacyLocalPointerNull}));
    EXPECT_EQ(changed.simParameters_.simValues_.at(kPrimary),"0");
    EXPECT_EQ(changed.simParameters_.simValues_.at(kData),"0");
    EXPECT_TRUE(changed.simOutput_.simRoles_.empty());
    changed.simService_.StartPrimarySwitch({SimSlotTarget{{1}},true,
        {SimSynchronousCompletionRoute{SimSynchronousWaitRef{47}},false},std::nullopt,*replacement});
    EXPECT_EQ(changed.simRadio_.simRequests_.size(),1u);

    PrimaryServiceTestFixture unknown; unknown.Start(); ASSERT_EQ(unknown.simRadio_.simRequests_.size(),1u);
    unknown.simService_.AcceptRadioStep(Result(unknown.simRadio_.simRequests_[0],SimEffectKnowledge::Unknown,-1));
    EXPECT_TRUE(unknown.simOutput_.simRoles_.empty());
    EXPECT_EQ(unknown.simParameters_.simValues_.at(kPrimary),"0");
    EXPECT_EQ(unknown.simCompletion_.simResults_.size(),1u);
    unknown.simService_.StartPrimarySwitch({SimSlotTarget{{1}},true,
        {SimSynchronousCompletionRoute{SimSynchronousWaitRef{48}},false},std::nullopt,unknown.simTarget_});
    EXPECT_EQ(unknown.simRadio_.simRequests_.size(),1u);

    PrimaryServiceTestFixture conflict; conflict.Start();
    conflict.simService_.AcceptRadioStep(Result(conflict.simRadio_.simRequests_[0],SimEffectKnowledge::ConfirmedApplied,
        kLegacyLocalPointerNull));
    EXPECT_EQ(conflict.simParameters_.simValues_.at(kPrimary),"0");
    EXPECT_TRUE(conflict.simOutput_.simRoles_.empty());
    conflict.simService_.StartPrimarySwitch({SimSlotTarget{{1}},true,
        {SimSynchronousCompletionRoute{SimSynchronousWaitRef{49}},false},std::nullopt,conflict.simTarget_});
    EXPECT_EQ(conflict.simRadio_.simRequests_.size(),1u);
    ASSERT_EQ(conflict.simCompletion_.simResults_.size(),2u);
    conflict.simService_.AcceptLateRadioEvidence(Result(conflict.simRadio_.simRequests_[0],
        SimEffectKnowledge::ConfirmedNotApplied,kLegacyLocalPointerNull));
    EXPECT_EQ(conflict.simCompletion_.simResults_.size(),2u);
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.C1ThreePhaseSuccessRejectsStaleSession
// business: Primary B/C1 协议及设备资源 / C1 Three Phase Success Rejects Stale Session
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::AcceptRadioStep
// test_doubles: RecordingRadioExecutionPort → SimRadioExecutionPort 或 FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{0})) | EXPECT_EQ(f.simOutput_.simRoles_,(std::vector<std::string>{"primary","data"})) | EXPECT_EQ(f.simOutput_.simPhases_,(std::vector<std::pair<std::string,bool>>{{"start",false},{"done",false}}))
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,C1ThreePhaseSuccessRejectsStaleSession)
{
    PrimaryServiceTestFixture f; f.Start(true);
    ASSERT_EQ(f.simRadio_.simRequests_.size(),2u);
    EXPECT_EQ(f.simRadio_.simRequests_[0].simMode_,SimPrimarySwitchMode::ThreePhaseProtocol);
    EXPECT_EQ(f.simRadio_.simRequests_[0].simPhase_,1u);
    EXPECT_EQ(f.simParameters_.simValues_.at(kPrimary),"1");
    EXPECT_TRUE(f.simOutput_.simRoles_.empty());

    auto stale=Result(f.simRadio_.simRequests_[0],SimEffectKnowledge::ConfirmedApplied,0); ++stale.simProtocolSession_;
    f.simService_.AcceptRadioStep(stale);
    EXPECT_TRUE(f.simCompletion_.simResults_.empty());
    const auto check = f.simRadio_.simRequests_;
    for (const auto &request : check) {
        f.simService_.AcceptRadioStep(Result(request,SimEffectKnowledge::ConfirmedApplied,0));
    }
    ASSERT_EQ(f.simRadio_.simRequests_.size(),4u);
    EXPECT_EQ(f.simRadio_.simRequests_[2].simPhase_,2u);
    ASSERT_EQ(f.simRadio_.simRequests_.size(),4u);
    // Legacy UPDATE completion is driven by each RIL NOTIFY, not by RadioResponseInfo ACKs.
    for (size_t i=2;i<4;++i) {
        auto notify=Result(f.simRadio_.simRequests_[i],SimEffectKnowledge::ConfirmedApplied,0,true);
        f.simService_.AcceptRadioStep(notify);
    }
    ASSERT_EQ(f.simRadio_.simRequests_.size(),6u);
    EXPECT_EQ(f.simRadio_.simRequests_[4].simPhase_,4u);
    for (size_t i=4;i<6;++i) {
        f.simService_.AcceptRadioStep(Result(f.simRadio_.simRequests_[i],SimEffectKnowledge::ConfirmedApplied,0));
    }
    EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{0}));
    EXPECT_EQ(f.simParameters_.simValues_.at(kPrimary),"1");
    EXPECT_EQ(f.simParameters_.simValues_.at(kData),"1");
    EXPECT_EQ(f.simOutput_.simRoles_,(std::vector<std::string>{"primary","data"}));
    EXPECT_EQ(f.simOutput_.simPhases_,(std::vector<std::pair<std::string,bool>>{{"start",false},{"done",false}}));
    SimGuard::ExerciseC1PhaseOrder([&](uint32_t phase) {
        EXPECT_TRUE(std::any_of(f.simRadio_.simRequests_.begin(), f.simRadio_.simRequests_.end(),
            [&](const SimRadioSwitchRequest &request) { return request.simPhase_ == phase; }));
    });
    EXPECT_EQ(f.simRadio_.simEnded_,1u);
    RecordProperty("scenario_id","SIM028-LEGACY-C1-SUCCESS-STALE-DUAL-PRIMARY0");
    RecordProperty("validation_level","three_phase_business");
    RecordProperty("primary_observation",Observation(f,0));
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.C1SharedWriteQualificationBlocksC0InDifferentDomainUntilRelease
// business: Primary B/C1 协议及设备资源 / C1 Shared Write Qualification Blocks C0 In Different Domain Until Release
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::AcceptRadioStep
// test_doubles: RecordingRadioExecutionPort → SimRadioExecutionPort 或 FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{-1})) | EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{-1,0})) | EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{-1,0,0}))
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,C1SharedWriteQualificationBlocksC0InDifferentDomainUntilRelease)
{
    PrimaryServiceTestFixture f; f.Start(true);
    ASSERT_EQ(f.simRadio_.simRequests_.size(),2u);
    const auto slot0=f.simTopology_.ReadPrimaryTarget({0}); ASSERT_TRUE(slot0.has_value());
    const auto command=SimSwitchPrimaryCommand{SimSlotTarget{{0}},true,
        {SimSynchronousCompletionRoute{SimSynchronousWaitRef{45}},false},std::nullopt,slot0->simBinding_};
    f.simService_.StartPrimarySwitch(command);
    EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{-1}));
    EXPECT_EQ(f.simRadio_.simRequests_.size(),2u);
    EXPECT_EQ(f.simParameters_.simValues_.at(kPrimary),"1");

    for (size_t i=0;i<2;++i) { f.simService_.AcceptRadioStep(Result(f.simRadio_.simRequests_[i],
        SimEffectKnowledge::ConfirmedApplied,0)); }
    for (size_t i=2;i<4;++i) { f.simService_.AcceptRadioStep(Result(f.simRadio_.simRequests_[i],
        SimEffectKnowledge::ConfirmedApplied,0,true)); }
    for (size_t i=4;i<6;++i) { f.simService_.AcceptRadioStep(Result(f.simRadio_.simRequests_[i],
        SimEffectKnowledge::ConfirmedApplied,0)); }
    EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{-1,0}));

    f.simService_.StartPrimarySwitch(command);
    EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{-1,0,0}));
    EXPECT_EQ(f.simParameters_.simValues_.at(kPrimary),"0");
    EXPECT_EQ(f.simParameters_.simValues_.at(kData),"0");
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.C0ReentrantPrimaryNotificationCannotAdmitConflictingRequest
// business: Primary B/C1 协议及设备资源 / C0 Reentrant Primary Notification Cannot Admit Conflicting Request
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: RecordingRadioExecutionPort → SimRadioExecutionPort 或 FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{-1,0})) | EXPECT_EQ(f.simOutput_.simRoles_,(std::vector<std::string>{"primary","data"}))
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,C0ReentrantPrimaryNotificationCannotAdmitConflictingRequest)
{
    PrimaryServiceTestFixture f; f.simTarget_=f.Seed(); f.simRadio_.simDirectSupported_=false;
    const auto slot0=f.simTopology_.ReadPrimaryTarget({0}); ASSERT_TRUE(slot0.has_value());
    f.simOutput_.simOnPrimaryRole_=[&] {
        f.simService_.StartPrimarySwitch({SimSlotTarget{{1}},true,
            {SimSynchronousCompletionRoute{SimSynchronousWaitRef{46}},false},std::nullopt,f.simTarget_});
    };
    f.simService_.StartPrimarySwitch({SimSlotTarget{{0}},true,
        {SimSynchronousCompletionRoute{SimSynchronousWaitRef{47}},false},std::nullopt,slot0->simBinding_});
    EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{-1,0}));
    EXPECT_EQ(f.simRadio_.simRequests_.size(),0u);
    EXPECT_EQ(f.simParameters_.simValues_.at(kPrimary),"0");
    EXPECT_EQ(f.simParameters_.simValues_.at(kData),"0");
    EXPECT_EQ(f.simOutput_.simRoles_,(std::vector<std::string>{"primary","data"}));
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.C1BindingChangeRestoresPrewrittenPrimaryParameters
// business: Primary B/C1 协议及设备资源 / C1 Binding Change Restores Prewritten Primary Parameters
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::AcceptRadioStep
// test_doubles: RecordingRadioExecutionPort → SimRadioExecutionPort 或 FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{kLegacyLocalPointerNull})) | EXPECT_FALSE(f.simService_.ReadLegacyAssignment().primarySwitchInProgress) | EXPECT_TRUE(f.simOutput_.simRoles_.empty())
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,C1BindingChangeRestoresPrewrittenPrimaryParameters)
{
    PrimaryServiceTestFixture f; f.Start(true);
    ASSERT_EQ(f.simRadio_.simRequests_.size(),2u);
    EXPECT_EQ(f.simParameters_.simValues_.at(kPrimary),"1");
    for (size_t i=0;i<2;++i) { f.simService_.AcceptRadioStep(Result(f.simRadio_.simRequests_[i],
        SimEffectKnowledge::ConfirmedApplied,0)); }
    ASSERT_EQ(f.simRadio_.simRequests_.size(),4u);
    for (size_t i=2;i<4;++i) { f.simService_.AcceptRadioStep(Result(f.simRadio_.simRequests_[i],
        SimEffectKnowledge::ConfirmedApplied,0,true)); }
    ASSERT_EQ(f.simRadio_.simRequests_.size(),6u);
    f.simTopology_.AcceptCardRemoval(f.simTarget_);
    for (size_t i=4;i<6;++i) { f.simService_.AcceptRadioStep(Result(f.simRadio_.simRequests_[i],
        SimEffectKnowledge::ConfirmedApplied,0)); }
    EXPECT_EQ(f.simParameters_.simValues_.at(kPrimary),"0");
    EXPECT_EQ(f.simParameters_.simValues_.at(kIccid),kEncoded0);
    EXPECT_EQ(f.simParameters_.simValues_.at(kData),"0");
    EXPECT_EQ(f.simService_.ReadLegacyAssignment().simLastPrimary_, std::make_optional(SimSlotId {0}));
    EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{kLegacyLocalPointerNull}));
    EXPECT_FALSE(f.simService_.ReadLegacyAssignment().simPrimarySwitchInProgress_);
    EXPECT_TRUE(f.simOutput_.simRoles_.empty());
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.C1UncertainRollbackRetainsOriginalKeyAfterComplete
// business: Primary B/C1 协议及设备资源 / C1 Uncertain Rollback Retains Original Key After Complete
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::ReconcileTrackedParameter
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(fixture.simOutput_.simPhases_, (std::vector<std::pair<std::string, bool>> {{"start", false}, {"done", false}})) | EXPECT_FALSE(fixture.simService_->ReadPrimaryProjectionReceipt()) | EXPECT_TRUE(fixture.simOutput_.simRoles_.empty())
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,C1UncertainRollbackRetainsOriginalKeyAfterComplete)
{
    RadioResourceTestFixture fixture;
    const auto request = fixture.Start(true);
    ASSERT_EQ(fixture.simPlatform_.simRequests_.size(), 2u);
    ASSERT_EQ(fixture.simParameters_.simValues_[kIccid], kEncoded1);
    fixture.simParameters_.simUncertainKey_ = SimTrackedParameterKey::PrimaryIccid;

    fixture.DeliverRound(0);

    ASSERT_EQ(fixture.simPlatform_.simRequests_.size(), 4u);
    EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained());
    ASSERT_TRUE(fixture.simParameters_.simUncertainWrite_);
    const auto restore = *fixture.simParameters_.simUncertainWrite_;
    EXPECT_EQ(restore.simOriginal_.simRequest_, request);
    EXPECT_GT(restore.simOriginal_.simStep_, fixture.simPlatform_.simRequests_.back().second.simStep_.simStep_);
    EXPECT_EQ(restore.simKey_, SimTrackedParameterKey::PrimaryIccid);
    EXPECT_EQ(fixture.simParameters_.simWrites_.back(), (std::pair<std::string, std::string>{kIccid, kEncoded0}));
    EXPECT_EQ(fixture.simParameters_.simValues_[kIccid], kEncoded1);
    EXPECT_EQ(fixture.simScheduler_.Audit().simScheduled_, 0u);
    ASSERT_TRUE(fixture.simService_->ReadPrimaryProjectionReceipt());
    EXPECT_EQ(fixture.simService_->ReadPrimaryProjectionReceipt()->simOutstanding_, SimAssignmentService::SimPrimaryProjectionStage::PrimaryParameters);
    EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t>{kLegacyLocalPointerNull}));
    EXPECT_EQ(fixture.simOutput_.simPhases_,
        (std::vector<std::pair<std::string, bool>> {{"start", false}, {"done", false}}));
    EXPECT_FALSE(fixture.simService_->ReconcileTrackedParameter(restore));

    fixture.simParameters_.simValues_[kIccid] = kEncoded0;
    fixture.simParameters_.simParameterEvidence_ =
        SimTrackedParameterEvidence {restore, {{0, true}, SimEffectKnowledge::ConfirmedApplied}};
    EXPECT_TRUE(fixture.simService_->ReconcileTrackedParameter(restore));
    EXPECT_FALSE(fixture.simService_->ReadPrimaryProjectionReceipt());
    EXPECT_TRUE(fixture.simOutput_.simRoles_.empty());
    EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t>{kLegacyLocalPointerNull}));
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.C1RecoveryOfFirstRestoreKeyContinuesOriginalIccidBeforeReleasing
// business: Primary B/C1 协议及设备资源 / C1 Recovery Of First Restore Key Continues Original Iccid Before Releasing
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::ReconcileTrackedParameter
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_FALSE(fixture.simService_->ReadPrimaryProjectionReceipt()) | EXPECT_EQ(fixture.simService_->ReadLegacyAssignment().lastPrimary, SimSlotId {0}) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t>{kLegacyLocalPointerNull}))
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,C1RecoveryOfFirstRestoreKeyContinuesOriginalIccidBeforeReleasing)
{
    RadioResourceTestFixture fixture;
    const auto request = fixture.Start(true);
    ASSERT_EQ(fixture.simPlatform_.simRequests_.size(), 2u);
    fixture.simParameters_.simUncertainKey_ = SimTrackedParameterKey::PrimarySlot;
    fixture.DeliverRound(0);
    ASSERT_TRUE(fixture.simParameters_.simUncertainWrite_);
    const auto restore = *fixture.simParameters_.simUncertainWrite_;
    EXPECT_EQ(restore.simOriginal_.simRequest_, request);
    EXPECT_EQ(restore.simKey_, SimTrackedParameterKey::PrimarySlot);
    EXPECT_EQ(fixture.simParameters_.simValues_[kIccid], kEncoded1);
    ASSERT_TRUE(fixture.simService_->ReadPrimaryProjectionReceipt());
    EXPECT_FALSE(fixture.simService_->ReadPrimaryProjectionReceipt()->simWrites_[static_cast<size_t>(SimTrackedParameterKey::PrimaryIccid)]);
    EXPECT_EQ(fixture.simParameters_.simWrites_.back(), (std::pair<std::string, std::string>{kPrimary, "0"}));

    fixture.simParameters_.simValues_[kPrimary] = "0";
    fixture.simParameters_.simParameterEvidence_ =
        SimTrackedParameterEvidence {restore, {{0, true}, SimEffectKnowledge::ConfirmedApplied}};
    fixture.simParameters_.simUncertainKey_ = SimTrackedParameterKey::PrimaryIccid;
    std::promise<SimTrackedParameterOperation> entered;
    auto writingIccid = entered.get_future();
    std::promise<void> release;
    auto mayReturn = release.get_future();
    fixture.simParameters_.simBeforeTrackedWriteReturns_ = [&](const SimTrackedParameterOperation &operation) {
        entered.set_value(operation);
        mayReturn.wait();
    };
    auto first = std::async(std::launch::async, [&] { return fixture.simService_->ReconcileTrackedParameter(restore); });
    if (writingIccid.wait_for(std::chrono::seconds(3)) != std::future_status::ready) {
        release.set_value();
        FAIL() << "Recovery of the first key did not enter the original ICCID write";
    }
    const auto inFlight = writingIccid.get();
    fixture.simParameters_.simParameterEvidence_ =
        SimTrackedParameterEvidence {inFlight, {{0, true}, SimEffectKnowledge::ConfirmedApplied}};
    EXPECT_FALSE(fixture.simService_->ReconcileTrackedParameter(inFlight));
    const auto duringWrite = fixture.simService_->ReadPrimaryProjectionReceipt();
    EXPECT_TRUE(duringWrite && duringWrite->simStoreCallInFlight_);
    release.set_value();
    EXPECT_TRUE(first.get());
    ASSERT_TRUE(fixture.simParameters_.simUncertainWrite_);
    const auto restoreIccid = *fixture.simParameters_.simUncertainWrite_;
    EXPECT_EQ(restoreIccid.simOriginal_.simRequest_, request);
    EXPECT_GT(restoreIccid.simOriginal_.simStep_, restore.simOriginal_.simStep_);
    EXPECT_EQ(restoreIccid.simKey_, SimTrackedParameterKey::PrimaryIccid);
    EXPECT_EQ(fixture.simParameters_.simWrites_.back(), (std::pair<std::string, std::string>{kIccid, kEncoded0}));
    EXPECT_TRUE(fixture.simService_->ReadPrimaryProjectionReceipt());

    fixture.simParameters_.simValues_[kIccid] = kEncoded0;
    fixture.simParameters_.simParameterEvidence_ =
        SimTrackedParameterEvidence {restoreIccid, {{0, true}, SimEffectKnowledge::ConfirmedApplied}};
    EXPECT_TRUE(fixture.simService_->ReconcileTrackedParameter(restoreIccid));
    EXPECT_FALSE(fixture.simService_->ReadPrimaryProjectionReceipt());
    EXPECT_EQ(fixture.simService_->ReadLegacyAssignment().simLastPrimary_, SimSlotId {0});
    EXPECT_EQ(fixture.simScheduler_.Audit().simScheduled_, 0u);
    EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t>{kLegacyLocalPointerNull}));
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.C1KnownUnappliedRestoreDoesNotProjectOldSlotOrRetry
// business: Primary B/C1 协议及设备资源 / C1 Known Unapplied Restore Does Not Project Old Slot Or Retry
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: ASSERT_TRUE(fixture.simService_->ReadPrimaryProjectionReceipt()) | EXPECT_EQ(fixture.simService_->ReadLegacyAssignment().lastPrimary, SimSlotId {1}) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t>{kLegacyLocalPointerNull}))
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,C1KnownUnappliedRestoreDoesNotProjectOldSlotOrRetry)
{
    RadioResourceTestFixture fixture;
    fixture.Start(true);
    ASSERT_EQ(fixture.simPlatform_.simRequests_.size(), 2u);
    fixture.simParameters_.simUncertainKey_ = SimTrackedParameterKey::PrimarySlot;
    fixture.simParameters_.simUncertainOutcome_ = {{-1, true}, SimEffectKnowledge::ConfirmedNotApplied};
    fixture.DeliverRound(0);

    ASSERT_TRUE(fixture.simService_->ReadPrimaryProjectionReceipt());
    EXPECT_EQ(fixture.simService_->ReadLegacyAssignment().simLastPrimary_, SimSlotId {1});
    EXPECT_EQ(fixture.simParameters_.simValues_[kPrimary], "1");
    EXPECT_EQ(fixture.simParameters_.simValues_[kIccid], kEncoded1);
    EXPECT_EQ(fixture.simScheduler_.Audit().simScheduled_, 0u);
    EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t>{kLegacyLocalPointerNull}));
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.C1FailedSnapshotReadNeverActsLikeConfirmedEmptyOldValue
// business: Primary B/C1 协议及设备资源 / C1 Failed Snapshot Read Never Acts Like Confirmed Empty Old Value
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_TRUE(fixture.simParameters_.simWrites_.empty()) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t>{-1}))
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,C1FailedSnapshotReadNeverActsLikeConfirmedEmptyOldValue)
{
    RadioResourceTestFixture fixture;
    fixture.simParameters_.simUnreadableKey_ = kPrimary;
    fixture.Start(true);

    EXPECT_TRUE(fixture.simParameters_.simWrites_.empty());
    EXPECT_TRUE(fixture.simPlatform_.simRequests_.empty());
    EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t>{-1}));
    EXPECT_FALSE(fixture.simService_->HasPendingDeviceEffects());
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.C1UncertainPrewriteRetainsOriginalPrefixAndRestoresItAfterProof
// business: Primary B/C1 协议及设备资源 / C1 Uncertain Prewrite Retains Original Prefix And Restores It After Proof
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::ReconcileTrackedParameter
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t>{kLegacyLocalPointerNull})) | EXPECT_FALSE(fixture.simService_->ReadPrimaryProjectionReceipt()) | EXPECT_EQ(fixture.simService_->ReadLegacyAssignment().lastPrimary, SimSlotId {0})
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,C1UncertainPrewriteRetainsOriginalPrefixAndRestoresItAfterProof)
{
    RadioResourceTestFixture fixture;
    fixture.simParameters_.simUncertainKey_ = SimTrackedParameterKey::PrimaryIccid;
    const auto request = fixture.Start(true);
    EXPECT_TRUE(fixture.simPlatform_.simRequests_.empty());
    EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained());
    EXPECT_TRUE(fixture.simOutput_.simPhases_.empty());
    ASSERT_TRUE(fixture.simParameters_.simUncertainWrite_);
    const auto first = *fixture.simParameters_.simUncertainWrite_;
    EXPECT_EQ(first.simOriginal_.simRequest_, request);
    const auto receipt = fixture.simService_->ReadPrimaryProjectionReceipt();
    ASSERT_TRUE(receipt && receipt->simRestore_ && receipt->simRestoreAfterPrewrite_);
    EXPECT_EQ(receipt->simRestore_->simMainIccidText_, kEncoded0);
    EXPECT_EQ(fixture.simParameters_.simValues_[kPrimary], "1");
    EXPECT_FALSE(fixture.simService_->ReadLegacyAssignment().simLastPrimary_);
    EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t>{kLegacyLocalPointerNull}));

    fixture.simParameters_.simUncertainKey_.reset();
    fixture.simParameters_.simValues_[kIccid] = kEncoded1;
    fixture.simParameters_.simParameterEvidence_ =
        SimTrackedParameterEvidence {first, {{0, true}, SimEffectKnowledge::ConfirmedApplied}};
    EXPECT_TRUE(fixture.simService_->ReconcileTrackedParameter(first));
    EXPECT_FALSE(fixture.simService_->ReadPrimaryProjectionReceipt());
    EXPECT_EQ(fixture.simParameters_.simValues_[kPrimary], "0");
    EXPECT_EQ(fixture.simParameters_.simValues_[kIccid], kEncoded0);
    EXPECT_EQ(fixture.simService_->ReadLegacyAssignment().simLastPrimary_, SimSlotId {0});
    EXPECT_TRUE(fixture.simPlatform_.simRequests_.empty());
    EXPECT_EQ(fixture.simScheduler_.Audit().simScheduled_, 0u);
    EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t>{kLegacyLocalPointerNull}));
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.C1BindingRevocationAfterSlotPrewriteRestoresOriginalKeysWithoutCheck
// business: Primary B/C1 协议及设备资源 / C1 Binding Revocation After Slot Prewrite Restores Original Keys Without Check
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_TRUE(fixture.simOutput_.simRoles_.empty()) | EXPECT_FALSE(fixture.simService_->ReadPrimaryProjectionReceipt()) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t>{kLegacyLocalPointerNull}))
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,C1BindingRevocationAfterSlotPrewriteRestoresOriginalKeysWithoutCheck)
{
    RadioResourceTestFixture fixture;
    bool revoked = false;
    fixture.simParameters_.simBeforeTrackedWriteReturns_ = [&](const SimTrackedParameterOperation &operation) {
        if (operation.simKey_ == SimTrackedParameterKey::PrimarySlot && !revoked) {
            revoked = true;
            fixture.simTopology_.AcceptCardRemoval(fixture.simTarget_);
        }
    };

    fixture.Start(true);

    EXPECT_TRUE(revoked);
    EXPECT_TRUE(fixture.simPlatform_.simRequests_.empty());
    EXPECT_TRUE(fixture.simOutput_.simPhases_.empty());
    EXPECT_TRUE(fixture.simOutput_.simRoles_.empty());
    EXPECT_FALSE(fixture.simService_->ReadPrimaryProjectionReceipt());
    EXPECT_EQ(fixture.simParameters_.simWrites_, (std::vector<std::pair<std::string, std::string>> {
        {kPreference, "true"}, {kPrimary, "1"}, {kPrimary, "0"}, {kIccid, kEncoded0}}));
    EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t>{kLegacyLocalPointerNull}));
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.C1ConfirmedUnsentFirstCheckRestoresOriginalPrewrite
// business: Primary B/C1 协议及设备资源 / C1 Confirmed Unsent First Check Restores Original Prewrite
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(fixture.simService_->ReadLegacyAssignment().lastPrimary, SimSlotId {0}) | EXPECT_EQ(fixture.simOutput_.simPhases_, (std::vector<std::pair<std::string, bool>> {{"start", false}, {"done", false}})) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t>{kLegacyLocalPointerNull}))
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,C1ConfirmedUnsentFirstCheckRestoresOriginalPrewrite)
{
    RadioResourceTestFixture fixture;
    fixture.simPlatform_.simDisposition_ = SimRadioSubmitDisposition::ConfirmedNotSent;
    fixture.Start(true);

    EXPECT_TRUE(fixture.simPlatform_.simRequests_.empty());
    EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained());
    EXPECT_FALSE(fixture.simService_->HasPendingDeviceEffects());
    EXPECT_FALSE(fixture.simService_->ReadPrimaryProjectionReceipt());
    EXPECT_EQ(fixture.simParameters_.simValues_.at(kPrimary), "0");
    EXPECT_EQ(fixture.simParameters_.simValues_.at(kIccid), kEncoded0);
    EXPECT_EQ(fixture.simService_->ReadLegacyAssignment().simLastPrimary_, SimSlotId {0});
    EXPECT_EQ(fixture.simOutput_.simPhases_,
        (std::vector<std::pair<std::string, bool>> {{"start", false}, {"done", false}}));
    EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t>{kLegacyLocalPointerNull}));
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.C1SnapshotDoesNotHoldAssignmentLockAndRechecksBinding
// business: Primary B/C1 协议及设备资源 / C1 Snapshot Does Not Hold Assignment Lock And Rechecks Binding
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_TRUE(fixture.simParameters_.simWrites_.empty()) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t>{-1}))
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,C1SnapshotDoesNotHoldAssignmentLockAndRechecksBinding)
{
    RadioResourceTestFixture fixture;
    std::promise<void> entered;
    auto reading = entered.get_future();
    std::promise<void> release;
    auto mayReturn = release.get_future();
    fixture.simParameters_.simBeforeRead_ = [&](const std::string &key) {
        if (key == kPrimary) {
            entered.set_value();
            mayReturn.wait();
        }
    };
    auto start = std::async(std::launch::async, [&] { return fixture.Start(true); });
    if (reading.wait_for(std::chrono::seconds(3)) != std::future_status::ready) {
        release.set_value();
        FAIL() << "C1 did not reach the original parameter snapshot";
    }
    auto inspect = std::async(std::launch::async, [&] { return fixture.simService_->ReadLegacyAssignment(); });
    const auto readable = inspect.wait_for(std::chrono::seconds(3));
    fixture.simTopology_.AcceptCardRemoval(fixture.simTarget_);
    release.set_value();
    start.get();
    inspect.get();

    EXPECT_EQ(readable, std::future_status::ready) << "The original Store read held Assignment's commit lock";
    EXPECT_TRUE(fixture.simParameters_.simWrites_.empty());
    EXPECT_TRUE(fixture.simPlatform_.simRequests_.empty());
    EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t>{-1}));
    EXPECT_FALSE(fixture.simService_->HasPendingDeviceEffects());
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.C1BackgroundRetryUsesControlledAsyncScheduler
// business: Primary B/C1 协议及设备资源 / C1 Background Retry Uses Controlled Async Scheduler
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: RecordingRadioExecutionPort → SimRadioExecutionPort 或 FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{kLegacyLocalPointerNull})) | EXPECT_EQ(f.simOutput_.simPhases_.size(),12u) | EXPECT_EQ(f.simCompletion_.simResults_.size(),1u)
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,C1BackgroundRetryUsesControlledAsyncScheduler)
{
    AsyncPrimaryTestFixture f;
    const auto request=f.StartC1();
    ASSERT_EQ(f.simRadio_.simRequests_.size(),2u);
    for (uint32_t round=0;round<6;++round) {
        const size_t begin=round*4;
        ASSERT_EQ(f.simRadio_.simRequests_.size(),begin+2u);
        f.DeliverRound(begin);
        ASSERT_EQ(f.simRadio_.simRequests_.size(),begin+4u);
        EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{kLegacyLocalPointerNull}));
        if (round<5) {
            const auto scheduled=f.simScheduler_.Audit().simScheduled_;
            EXPECT_EQ(scheduled, static_cast<uint64_t>(round + 1));
            f.simScheduler_.Advance(999);
            ASSERT_TRUE(f.simScheduler_.WaitForReadyTasks());
            ASSERT_EQ(f.simRadio_.simRequests_.size(), begin + 4);
            f.simScheduler_.Advance(1);
            ASSERT_TRUE(f.simScheduler_.WaitUntil(round+1, round+1));
            ASSERT_TRUE(f.simScheduler_.WaitIdle());
            ASSERT_EQ(f.simRadio_.simRequests_.size(),begin+6u);
            EXPECT_EQ(f.simRadio_.simRequests_.back().simStep_.simRequest_, request);
            EXPECT_EQ(f.simRadio_.simRequests_.back().simStep_.simAttempt_, round+1);
        }
    }
    EXPECT_EQ(f.simRadio_.simRequests_.size(),24u);
    std::set<uint32_t> sessions;
    for (const auto &radio : f.simRadio_.simRequests_) { sessions.insert(radio.simProtocolSession_); }
    EXPECT_EQ(sessions.size(),6u);
    EXPECT_EQ(f.simOutput_.simPhases_.size(),12u);
    EXPECT_EQ(f.simCompletion_.simResults_.size(),1u);
    EXPECT_EQ(f.simParameters_.simValues_.at(kPrimary),"0");
    EXPECT_EQ(f.simParameters_.simValues_.at(kIccid),kEncoded0);
    EXPECT_EQ(f.simParameters_.simValues_.at(kData),"0");
    const auto audit=f.simScheduler_.Audit();
    EXPECT_EQ(audit.simScheduled_,5u);
    EXPECT_EQ(audit.simDelivered_,5u);
    EXPECT_TRUE(f.simScheduler_.RedeliverLastOnOwner(f.simService_)==false);
    EXPECT_EQ(audit.simPending_,0u);
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.C1RetrySchedulerRejectsDuplicateAndBindingChange
// business: Primary B/C1 协议及设备资源 / C1 Retry Scheduler Rejects Duplicate And Binding Change
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: RecordingRadioExecutionPort → SimRadioExecutionPort 或 FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(f.simCompletion_.simResults_.size(),1u) | EXPECT_FALSE(f.simService_->HasPendingDeviceEffects()) | EXPECT_FALSE(f.simScheduler_.RedeliverLastOnOwner(f.simService_))
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,C1RetrySchedulerRejectsDuplicateAndBindingChange)
{
    AsyncPrimaryTestFixture f;
    f.StartC1();
    f.DeliverRound(0);
    EXPECT_EQ(f.simScheduler_.Audit().simScheduled_,1u);
    f.simTopology_.AcceptCardRemoval(f.simTarget_);
    f.simScheduler_.Advance(1000);
    ASSERT_TRUE(f.simScheduler_.WaitUntil(0,1));
    EXPECT_TRUE(f.simScheduler_.WaitIdle());
    EXPECT_EQ(f.simRadio_.simRequests_.size(),4u);
    EXPECT_EQ(f.simCompletion_.simResults_.size(),1u);
    EXPECT_FALSE(f.simService_->HasPendingDeviceEffects());
    EXPECT_FALSE(f.simScheduler_.RedeliverLastOnOwner(f.simService_));
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.C1RetryFreezesFreshNativeRoutesOnlyForNewAttempt
// business: Primary B/C1 协议及设备资源 / C1 Retry Freezes Fresh Native Routes Only For New Attempt
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_TRUE(fixture.ResultAt(9, SimEffectKnowledge::ConfirmedApplied, 0)) | EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained()) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t>{kLegacyLocalPointerNull}))
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,C1RetryFreezesFreshNativeRoutesOnlyForNewAttempt)
{
    RadioResourceTestFixture fixture;
    const auto request = fixture.Start(true);
    ASSERT_EQ(fixture.simPlatform_.simRequests_.size(), 2u);
    fixture.DeliverRound(0);
    ASSERT_EQ(fixture.simPlatform_.simRequests_.size(), 4u);
    ASSERT_EQ(fixture.simScheduler_.Audit().simScheduled_, 1u);
    const auto firstSession = fixture.simPlatform_.simRequests_.front().second.simProtocolSession_;

    auto renewed = kControlledProtocolMembers;
    ++renewed[0].simRouteRevision_;
    ++renewed[1].simRouteRevision_;
    fixture.simPlatform_.simProtocolMembers_ = renewed;
    fixture.simScheduler_.Advance(1000);
    ASSERT_TRUE(fixture.simScheduler_.WaitIdle());

    ASSERT_EQ(fixture.simPlatform_.simRequests_.size(), 6u);
    for (size_t member = 0; member < renewed.size(); ++member) {
        const auto &frozen = fixture.simPlatform_.simRequests_[member].second;
        const auto &next = fixture.simPlatform_.simRequests_[4 + member].second;
        EXPECT_EQ(frozen.simMember_, kControlledProtocolMembers[member]);
        EXPECT_EQ(next.simMember_, renewed[member]);
        EXPECT_EQ(next.simStep_.simRequest_, request);
        EXPECT_EQ(next.simStep_.simAttempt_, 1u);
        EXPECT_NE(next.simProtocolSession_, firstSession);
        EXPECT_TRUE(fixture.ResultAt(4 + member, SimEffectKnowledge::ConfirmedApplied, 0));
    }
    ASSERT_EQ(fixture.simPlatform_.simRequests_.size(), 8u);
    EXPECT_TRUE(fixture.ResultAt(6, SimEffectKnowledge::ConfirmedApplied, 0, true));
    EXPECT_TRUE(fixture.ResultAt(7, SimEffectKnowledge::ConfirmedApplied, 0, true));
    ASSERT_EQ(fixture.simPlatform_.simRequests_.size(), 10u);
    EXPECT_TRUE(fixture.ResultAt(8, SimEffectKnowledge::ConfirmedApplied, 0));
    EXPECT_TRUE(fixture.ResultAt(9, SimEffectKnowledge::ConfirmedApplied, 0));
    EXPECT_FALSE(fixture.simService_->HasPendingDeviceEffects());
    EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained());
    EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t>{kLegacyLocalPointerNull}));
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.C1SchedulingTheOriginalRetryDoesNotHoldAssignmentCommitLock
// business: Primary B/C1 协议及设备资源 / C1 Scheduling The Original Retry Does Not Hold Assignment Commit Lock
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_TRUE(fixture.ResultAt(2, SimEffectKnowledge::ConfirmedApplied, 0)) | EXPECT_TRUE(completion.get()) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t>{kLegacyLocalPointerNull}))
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,C1SchedulingTheOriginalRetryDoesNotHoldAssignmentCommitLock)
{
    for (const bool stop : {false, true}) {
        SCOPED_TRACE(stop);
        RadioResourceTestFixture fixture;
        fixture.Start(true);
        ASSERT_EQ(fixture.simPlatform_.simRequests_.size(), 2u);
        EXPECT_TRUE(fixture.ResultAt(0, SimEffectKnowledge::ConfirmedNotApplied, kLegacyLocalPointerNull));
        EXPECT_TRUE(fixture.ResultAt(1, SimEffectKnowledge::ConfirmedNotApplied, kLegacyLocalPointerNull));
        ASSERT_EQ(fixture.simPlatform_.simRequests_.size(), 4u);
        EXPECT_TRUE(fixture.ResultAt(2, SimEffectKnowledge::ConfirmedApplied, 0));
        std::promise<void> entered;
        auto scheduling = entered.get_future();
        std::promise<void> release;
        auto mayReturn = release.get_future();
        fixture.simScheduler_.simBeforeSchedule_ = [&] {
            entered.set_value();
            mayReturn.wait();
        };
        auto completion = std::async(std::launch::async,
            [&] { return fixture.ResultAt(3, SimEffectKnowledge::ConfirmedApplied, 0); });
        if (scheduling.wait_for(std::chrono::seconds(3)) != std::future_status::ready) {
            release.set_value();
            FAIL() << "The platform scheduler did not receive the original retry";
        }
        auto inspect = std::async(std::launch::async, [&] { return fixture.simService_->ReadLegacyAssignment(); });
        const auto available = inspect.wait_for(std::chrono::seconds(3));
        if (stop && available == std::future_status::ready) {
            EXPECT_TRUE(fixture.simService_->StopAcceptingAndCancelScheduledRetries());
        }
        release.set_value();
        EXPECT_TRUE(completion.get());
        (void)inspect.get();
        EXPECT_EQ(available, std::future_status::ready);
        const auto audit = fixture.simScheduler_.Audit();
        EXPECT_EQ(audit.simScheduled_, 1u);
        EXPECT_EQ(audit.simPending_, stop ? 0u : 1u);
        EXPECT_EQ(audit.simCancelled_, stop ? 1u : 0u);
        EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t>{kLegacyLocalPointerNull}));
    }
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.C1RetrySchedulerStopCancelsAndOldEpochCannotRun
// business: Primary B/C1 协议及设备资源 / C1 Retry Scheduler Stop Cancels And Old Epoch Cannot Run
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: RecordingRadioExecutionPort → SimRadioExecutionPort 或 FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(f.simCompletion_.simResults_.size(),1u) | EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{kLegacyLocalPointerNull,-1}))
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,C1RetrySchedulerStopCancelsAndOldEpochCannotRun)
{
    AsyncPrimaryTestFixture f;
    f.StartC1();
    f.DeliverRound(0);
    EXPECT_EQ(f.simScheduler_.Audit().simScheduled_,1u);
    EXPECT_TRUE(f.StopAndDrain());
    EXPECT_FALSE(f.simService_->HasPendingDeviceEffects());
    EXPECT_FALSE(f.simScheduler_.PostOwner([&] { ADD_FAILURE(); }));
    f.simScheduler_.Advance(10000);
    EXPECT_EQ(f.simRadio_.simRequests_.size(),4u);
    EXPECT_EQ(f.simCompletion_.simResults_.size(),1u);
    EXPECT_FALSE(f.simScheduler_.Audit().simAccepting_);
    EXPECT_EQ(f.simScheduler_.Audit().simCancelled_,1u);
    f.simService_->StartPrimarySwitch({SimSlotTarget{{1}},true,
        {SimSynchronousCompletionRoute{SimSynchronousWaitRef{52}},false},std::nullopt,f.simTarget_});
    EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{kLegacyLocalPointerNull,-1}));
    EXPECT_EQ(f.simRadio_.simRequests_.size(),4u);
    const auto oldRequest=f.simRadio_.simRequests_.front().simStep_.simRequest_;
    EXPECT_FALSE(f.simService_->AcceptScheduledProtocolRetry({oldRequest,1,1}));
    const SimRequestId staleEpoch {oldRequest.simValue_, {6,1}, SimRequestOwner::Assignment};
    EXPECT_FALSE(f.simService_->AcceptScheduledProtocolRetry({staleEpoch,1,1}));
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.C1RetryDueAndStopRaceDrainsCallbackBeforeResultDecision
// business: Primary B/C1 协议及设备资源 / C1 Retry Due And Stop Race Drains Callback Before Result Decision
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: RecordingRadioExecutionPort → SimRadioExecutionPort 或 FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{kLegacyLocalPointerNull})) | EXPECT_EQ(f.simService_->HasPendingDeviceEffects(),activeRound) | EXPECT_TRUE(f.simService_->StopAcceptingAndCancelScheduledRetries() == drained)
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,C1RetryDueAndStopRaceDrainsCallbackBeforeResultDecision)
{
    AsyncPrimaryTestFixture f;
    f.StartC1();
    f.DeliverRound(0);
    f.simScheduler_.Advance(1000);
    const bool drained=f.StopAndDrain();
    const bool activeRound=f.simRadio_.simRequests_.size()==6u;
    EXPECT_TRUE(f.simRadio_.simRequests_.size()==4u || activeRound);
    EXPECT_EQ(drained,!activeRound);
    EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{kLegacyLocalPointerNull}));
    EXPECT_EQ(f.simService_->HasPendingDeviceEffects(),activeRound);
    EXPECT_TRUE(f.simService_->StopAcceptingAndCancelScheduledRetries() == drained);
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.C1DestroyedOwnerRejectsQueuedRetryWithoutUaf
// business: Primary B/C1 协议及设备资源 / C1 Destroyed Owner Rejects Queued Retry Without Uaf
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: RecordingRadioExecutionPort → SimRadioExecutionPort 或 FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(f.simRadio_.simRequests_.size(),4u) | EXPECT_EQ(f.simCompletion_.simResults_.size(),1u) | EXPECT_EQ(f.simScheduler_.Audit().rejected,1u)
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,C1DestroyedOwnerRejectsQueuedRetryWithoutUaf)
{
    AsyncPrimaryTestFixture f;
    f.StartC1();
    f.DeliverRound(0);
    ASSERT_EQ(f.simScheduler_.Audit().simScheduled_,1u);
    const std::weak_ptr<SimAssignmentService> expired=f.simService_;
    f.simService_.reset();
    EXPECT_TRUE(expired.expired());
    f.simScheduler_.Advance(1000);
    EXPECT_TRUE(f.simScheduler_.WaitIdle());
    EXPECT_EQ(f.simRadio_.simRequests_.size(),4u);
    EXPECT_EQ(f.simCompletion_.simResults_.size(),1u);
    EXPECT_EQ(f.simScheduler_.Audit().simRejected_,1u);
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.C1StopReportsDrainFailureUntilActiveDeviceResultEnds
// business: Primary B/C1 协议及设备资源 / C1 Stop Reports Drain Failure Until Active Device Result Ends
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::AcceptRadioStep
// test_doubles: RecordingRadioExecutionPort → SimRadioExecutionPort 或 FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_TRUE(f.simService_->StopAcceptingAndCancelScheduledRetries()) | EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{0})) | EXPECT_FALSE(f.simScheduler_.PostOwner([&] { ADD_FAILURE(); }))
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,C1StopReportsDrainFailureUntilActiveDeviceResultEnds)
{
    AsyncPrimaryTestFixture f;
    f.StartC1();
    for (size_t i=0;i<2;++i) { f.simService_->AcceptRadioStep(Result(f.simRadio_.simRequests_[i],
        SimEffectKnowledge::ConfirmedApplied,0)); }
    ASSERT_EQ(f.simRadio_.simRequests_.size(),4u);
    for (size_t i=2;i<4;++i) { f.simService_->AcceptRadioStep(Result(f.simRadio_.simRequests_[i],
        SimEffectKnowledge::ConfirmedApplied,0,true)); }
    ASSERT_EQ(f.simRadio_.simRequests_.size(),6u);
    EXPECT_FALSE(f.StopAndDrain());
    EXPECT_TRUE(f.simService_->HasPendingDeviceEffects());
    for (size_t i=4;i<6;++i) { f.simService_->AcceptRadioStep(Result(f.simRadio_.simRequests_[i],
        SimEffectKnowledge::ConfirmedApplied,0)); }
    EXPECT_FALSE(f.simService_->HasPendingDeviceEffects());
    EXPECT_TRUE(f.simService_->StopAcceptingAndCancelScheduledRetries());
    EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{0}));
    EXPECT_FALSE(f.simScheduler_.PostOwner([&] { ADD_FAILURE(); }));
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.C1StopDuringActiveRoundCancelsRetryAfterConfirmedComplete
// business: Primary B/C1 协议及设备资源 / C1 Stop During Active Round Cancels Retry After Confirmed Complete
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::AcceptRadioStep
// test_doubles: RecordingRadioExecutionPort → SimRadioExecutionPort 或 FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_FALSE(f.simService_->HasPendingDeviceEffects()) | EXPECT_TRUE(f.simService_->StopAcceptingAndCancelScheduledRetries()) | EXPECT_EQ(f.simRadio_.simRequests_.size(),4u)
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,C1StopDuringActiveRoundCancelsRetryAfterConfirmedComplete)
{
    AsyncPrimaryTestFixture f;
    f.StartC1();
    for (size_t i=0;i<2;++i) { f.simService_->AcceptRadioStep(Result(f.simRadio_.simRequests_[i],
        SimEffectKnowledge::ConfirmedNotApplied,kLegacyLocalPointerNull)); }
    ASSERT_EQ(f.simRadio_.simRequests_.size(),4u);
    EXPECT_FALSE(f.simService_->StopAcceptingAndCancelScheduledRetries());
    for (size_t i=2;i<4;++i) { f.simService_->AcceptRadioStep(Result(f.simRadio_.simRequests_[i],
        SimEffectKnowledge::ConfirmedApplied,0)); }
    EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{kLegacyLocalPointerNull}));
    EXPECT_EQ(f.simScheduler_.Audit().simScheduled_,0u);
    EXPECT_FALSE(f.simService_->HasPendingDeviceEffects());
    EXPECT_TRUE(f.simService_->StopAcceptingAndCancelScheduledRetries());
    EXPECT_EQ(f.simRadio_.simRequests_.size(),4u);
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.C1StopAndQueuedRadioCallbacksRemainOwnerSerialized
// business: Primary B/C1 协议及设备资源 / C1 Stop And Queued Radio Callbacks Remain Owner Serialized
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::AcceptRadioStep
// test_doubles: RecordingRadioExecutionPort → SimRadioExecutionPort 或 FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_FALSE(service->StopAcceptingAndCancelScheduledRetries()) | EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{0})) | EXPECT_FALSE(f.simService_->HasPendingDeviceEffects())
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,C1StopAndQueuedRadioCallbacksRemainOwnerSerialized)
{
    AsyncPrimaryTestFixture f;
    f.StartC1();
    for (size_t i=0;i<2;++i) {
        ASSERT_TRUE(f.simScheduler_.PostOwner([&, request=f.simRadio_.simRequests_[i], service=f.simService_] {
            service->AcceptRadioStep(Result(request,SimEffectKnowledge::ConfirmedApplied,0));
        }));
    }
    ASSERT_TRUE(f.simScheduler_.WaitIdle());
    ASSERT_EQ(f.simRadio_.simRequests_.size(),4u);
    for (size_t i=2;i<4;++i) {
        f.simScheduler_.OwnerCall([&, request=f.simRadio_.simRequests_[i], service=f.simService_] {
            service->AcceptRadioStep(Result(request,SimEffectKnowledge::ConfirmedApplied,0,true));
        });
    }
    ASSERT_EQ(f.simRadio_.simRequests_.size(),6u);
    ASSERT_TRUE(f.simScheduler_.PostOwner([service=f.simService_] {
        EXPECT_FALSE(service->StopAcceptingAndCancelScheduledRetries());
    }));
    for (size_t i=4;i<6;++i) {
        ASSERT_TRUE(f.simScheduler_.PostOwner([&, request=f.simRadio_.simRequests_[i], service=f.simService_] {
            service->AcceptRadioStep(Result(request,SimEffectKnowledge::ConfirmedApplied,0));
        }));
    }
    ASSERT_TRUE(f.simScheduler_.WaitIdle());
    EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{0}));
    EXPECT_FALSE(f.simService_->HasPendingDeviceEffects());
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.C1UnknownDoesNotScheduleRetry
// business: Primary B/C1 协议及设备资源 / C1 Unknown Does Not Schedule Retry
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::AcceptRadioStep → SimAssignmentService::AcceptLateRadioEvidence
// test_doubles: RecordingRadioExecutionPort → SimRadioExecutionPort 或 FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{kLegacyLocalPointerNull})) | EXPECT_EQ(f.simCompletion_.simResults_.size(),1u)
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,C1UnknownDoesNotScheduleRetry)
{
    AsyncPrimaryTestFixture f;
    f.StartC1();
    ASSERT_EQ(f.simRadio_.simRequests_.size(),2u);
    f.simScheduler_.OwnerCall([&] {
        f.simService_->AcceptRadioStep(Result(f.simRadio_.simRequests_[0],SimEffectKnowledge::Unknown,-1));
    });
    EXPECT_EQ(f.simScheduler_.Audit().simScheduled_,0u);
    EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{kLegacyLocalPointerNull}));
    f.simScheduler_.OwnerCall([&] {
        f.simService_->AcceptLateRadioEvidence(Result(f.simRadio_.simRequests_[0],
            SimEffectKnowledge::ConfirmedApplied,0));
    });
    EXPECT_EQ(f.simCompletion_.simResults_.size(),1u);
    EXPECT_TRUE(f.simService_->HasPendingDeviceEffects());
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.C1CheckFailureRestoresAndExhaustsFiveRetries
// business: Primary B/C1 协议及设备资源 / C1 Check Failure Restores And Exhausts Five Retries
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::AcceptRadioStep
// test_doubles: RecordingRadioExecutionPort → SimRadioExecutionPort 或 FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(f.simOutput_.simPhases_.size(),12u) | EXPECT_FALSE(phase.second) | EXPECT_TRUE(f.simOutput_.simRoles_.empty())
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,C1CheckFailureRestoresAndExhaustsFiveRetries)
{
    PrimaryServiceTestFixture f; const auto request=f.Start(true);
    ASSERT_EQ(f.simRadio_.simRequests_.size(),2u);
    const auto originalIccid=kEncoded0;
    for (uint32_t round=0; round<6; ++round) {
        const size_t begin=round*4;
        ASSERT_EQ(f.simRadio_.simRequests_.size(),begin+2);
        EXPECT_EQ(f.simRadio_.simRequests_[begin].simPhase_,1u);
        for (size_t i=begin;i<begin+2;++i) {
            f.simService_.AcceptRadioStep(Result(f.simRadio_.simRequests_[i],
                SimEffectKnowledge::ConfirmedNotApplied, kLegacyLocalPointerNull));
        }
        ASSERT_EQ(f.simRadio_.simRequests_.size(),begin+4);
        EXPECT_EQ(f.simRadio_.simRequests_[begin+2].simPhase_,4u);
        for (size_t i=begin+2;i<begin+4;++i) {
            ASSERT_TRUE(f.simRadio_.simRequests_[i].simPayload_);
            EXPECT_EQ(f.simRadio_.simRequests_[i].simPayload_->simStatus_, SimRadioProtocolStatus::Fail);
            EXPECT_EQ(f.simRadio_.simRequests_[i].simPayload_->simCapability_, *kControlledProtocolMembers[i - begin - 2].simCapability_);
            f.simService_.AcceptRadioStep(Result(f.simRadio_.simRequests_[i],SimEffectKnowledge::ConfirmedApplied,0));
        }
        EXPECT_EQ(f.simParameters_.simValues_.at(kPrimary),"0");
        EXPECT_EQ(f.simParameters_.simValues_.at(kData),"0");
        EXPECT_EQ(f.simParameters_.simValues_.at(kIccid),originalIccid);
        if (round==0) {
            EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{kLegacyLocalPointerNull}));
        }
        if (round<5) { ASSERT_TRUE(f.simService_.AcceptProtocolRetryDue(request)) << "round=" << round; }
    }
    EXPECT_FALSE(f.simService_.AcceptProtocolRetryDue(request));
    EXPECT_EQ(f.simRadio_.simRequests_.size(),24u);
    std::set<uint32_t> sessions;
    for (const auto &request : f.simRadio_.simRequests_) { sessions.insert(request.simProtocolSession_); }
    EXPECT_EQ(sessions.size(), 6u);
    EXPECT_EQ(f.simService_.ReadLegacyAssignment().simLastPrimary_, std::make_optional(SimSlotId {0}));
    EXPECT_EQ(f.simOutput_.simPhases_.size(),12u);
    for (const auto &phase : f.simOutput_.simPhases_) { EXPECT_FALSE(phase.second); }
    EXPECT_TRUE(f.simOutput_.simRoles_.empty());
    EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{kLegacyLocalPointerNull}));
    RecordProperty("scenario_id","SIM028-LEGACY-C1-CHECK-ERROR-RETRY-DUAL-PRIMARY0");
    RecordProperty("primary_observation",Observation(f,kLegacyLocalPointerNull));
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimaryB.RejectsWrongAssociationAndDoesNotAdvanceNewRequest
// business: Primary B/C1 协议及设备资源 / Rejects Wrong Association And Does Not Advance New Request
// preconditions: 受控 Radio 能力、请求代次和同一请求的回执/时序
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::AcceptRadioStep
// test_doubles: RecordingRadioExecutionPort → SimRadioExecutionPort 或 FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{kLegacyLocalPointerNull})) | EXPECT_EQ(f.simCompletion_.simResults_.size(),1u) | EXPECT_EQ(f.simCompletion_.simResults_.back(),0)
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Radio/RIL、系统参数和设备时间
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimaryB,RejectsWrongAssociationAndDoesNotAdvanceNewRequest)
{
    PrimaryServiceTestFixture f; const auto first=f.Start(); ASSERT_EQ(f.simRadio_.simRequests_.size(),1u);
    auto wrong=f.simRadio_.simRequests_[0]; wrong.simStep_.simStep_++;
    f.simService_.AcceptRadioStep(Result(wrong,SimEffectKnowledge::ConfirmedApplied,0));
    auto old=f.simRadio_.simRequests_[0];
    f.simService_.AcceptRadioStep(Result(old,SimEffectKnowledge::ConfirmedNotApplied,kLegacyLocalPointerNull));
    EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{kLegacyLocalPointerNull}));
    const auto second=f.simService_.StartPrimarySwitch({SimSlotTarget{{1}},true,
        {SimSynchronousCompletionRoute{SimSynchronousWaitRef{45}},false},std::nullopt,f.simTarget_});
    ASSERT_EQ(f.simRadio_.simRequests_.size(),2u);
    f.simService_.AcceptRadioStep(Result(old,SimEffectKnowledge::ConfirmedApplied,0));
    EXPECT_EQ(f.simCompletion_.simResults_.size(),1u);
    EXPECT_EQ(f.simParameters_.simValues_.at(kPrimary),"0");
    auto wrongBinding=f.simRadio_.simRequests_[1]; wrongBinding.simExpectedBinding_=SimBindingRef{{9},{1},1};
    f.simService_.AcceptRadioStep(Result(wrongBinding,SimEffectKnowledge::ConfirmedApplied,0));
    EXPECT_EQ(f.simCompletion_.simResults_.size(),1u);
    auto wrongSession=Result(f.simRadio_.simRequests_[1],SimEffectKnowledge::ConfirmedApplied,0);
    ++wrongSession.simProtocolSession_;
    f.simService_.AcceptRadioStep(wrongSession);
    EXPECT_EQ(f.simCompletion_.simResults_.size(),1u);
    f.simService_.AcceptRadioStep(Result(f.simRadio_.simRequests_[1],SimEffectKnowledge::ConfirmedApplied,0));
    EXPECT_EQ(f.simCompletion_.simResults_.back(),0);
    EXPECT_NE(first.simValue_,second.simValue_);
}
} // namespace OHOS::Telephony::MultiSim::Test
