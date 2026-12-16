#include "../../../shared/cellular_selection_scenario.h"
#include <gtest/gtest.h>

#include <functional>
#include <optional>
#include <string>
#include <vector>
#include "role_assignment/assignment_service.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
constexpr auto kRawIccid = "8900000000000000001";
constexpr auto kEncodedIccid = "AB2FA72FFEABDAB4E56CB9230C9A119AB236ECE269144D4E335A36E2D26558F2";
// Component-only sentinels used to prove exact Store error propagation; not Legacy compatibility codes.
constexpr auto kUserWriteFailure = 41;
constexpr auto kPrimaryWriteFailure = 42;
constexpr auto kDataWriteFailure = 43;

/** @brief Records the interleaving of store writes, notifications, and completion. */
struct AssignmentTestTimeline {
    std::vector<std::string> simEvents_;
};

/** @brief Records C0 persistence order and injects controlled parameter outcomes. */
class RecordingAssignmentStore final : public SimAssignmentStore {
public:
    explicit RecordingAssignmentStore(AssignmentTestTimeline &timeline) : simTimeline_(timeline) {}
    int simUserResult_ {0};
    int simPrimaryResult_ {0};
    int simDataResult_ {0};
    bool simUserFinished_ {true};
    bool simPrimaryFinished_ {true};
    bool simDataFinished_ {true};
    bool simUserPreference_ {false};
    int simPrimarySlot_ {0};
    int simDataSlot_ {0};
    std::string simPrimaryIccid_ {"previous"};
    std::string simReceivedRawIccid_;
    unsigned simUserWrites_ {0};
    unsigned simPrimaryWrites_ {0};
    unsigned simDataWrites_ {0};
    unsigned simRoleWrites_ {0};
    bool simHasRoleProvider_ {false};
    std::function<void()> simOnFirstUserWrite_;
    SimAssignmentParameterResult WriteUserPrimaryPreference(bool userSet) override
    {
        ++simUserWrites_;
        simTimeline_.simEvents_.emplace_back("write:user");
        if (simUserResult_ == 0) { simUserPreference_ = userSet; }
        if (simOnFirstUserWrite_ && simUserWrites_ == 1) { auto action = std::move(simOnFirstUserWrite_); action(); }
        return {simUserResult_, simUserFinished_};
    }
    SimAssignmentParameterResult WritePrimaryParameters(SimSlotId slot, const std::string &rawIccid) override
    {
        ++simPrimaryWrites_;
        simReceivedRawIccid_ = rawIccid;
        simTimeline_.simEvents_.emplace_back("write:primary");
        if (simPrimaryResult_ == 0) {
            simPrimarySlot_ = slot.simLegacySlotId_;
            // Persistence adapter boundary: SHA-256/raw encoding belongs here, not SimAssignmentService.
            simPrimaryIccid_ = rawIccid == kRawIccid ? kEncodedIccid : "";
        }
        return {simPrimaryResult_, simPrimaryFinished_};
    }
    SimAssignmentParameterResult WriteDefaultData(SimSlotId slot) override
    {
        ++simDataWrites_;
        simTimeline_.simEvents_.emplace_back("write:data");
        if (simDataResult_ == 0) { simDataSlot_ = slot.simLegacySlotId_; }
        return {simDataResult_, simDataFinished_};
    }
    bool SupportsRoleProvider() const override { return simHasRoleProvider_; }
    bool HasIndependentRoleTransactions() const override { return simHasRoleProvider_; }
    SimRoleProviderOutcome WriteDefaultRole(const SimRoleProviderOperation &) override
    { ++simRoleWrites_; return {-1, true, SimRoleProviderEffect::NotWritten}; }
    SimPrimaryParameterSnapshot ReadPrimaryParameters() override
    { return {std::to_string(simPrimarySlot_), simPrimaryIccid_}; }
    SimAssignmentParameterResult RestorePrimaryIfLegacyValid(const SimPrimaryParameterSnapshot &) override
    { return {-1, true}; }
private:
    AssignmentTestTimeline &simTimeline_;
};

/** @brief Records assignment notifications without replacing service decisions. */
class RecordingAssignmentOutputPort final : public SimAssignmentOutputPort {
public:
    explicit RecordingAssignmentOutputPort(AssignmentTestTimeline &timeline) : simTimeline_(timeline) {}
    std::vector<std::string> simNotifications_;
    void PublishPrimaryPhase(SimPrimaryPhaseNotification, bool) override { simNotifications_.emplace_back("phase"); }
    void PublishMainCardChanged(SimSlotId slot) override
    {
        simTimeline_.simEvents_.emplace_back("notify:primary");
        simNotifications_.emplace_back("primary:" + std::to_string(slot.simLegacySlotId_));
    }
    void ReportDefaultDataSelection(SimSlotId) override {}
    void PublishDefaultDataChanged(SimSlotId slot, SimSubscriptionId subscription) override
    {
        simTimeline_.simEvents_.emplace_back("notify:data");
        simNotifications_.emplace_back("data:" + std::to_string(slot.simLegacySlotId_) + ":" +
            std::to_string(subscription.simLegacySimId_));
    }
private:
    AssignmentTestTimeline &simTimeline_;
};

/** @brief Supplies one active target and rejects route mapping that C0 must not use. */
class StubPrimaryTopologyPort final : public SimPrimaryTopologyPort {
public:
    bool simPresent_ {true};
    bool simActive_ {true};
    SimBindingRef simBinding_ {{1}, {1}, 4};
    std::string simRawIccid_ {kRawIccid};
    std::optional<SimPrimaryTargetFacts> ReadPrimaryTarget(SimSlotId slot) const override
    {
        if (!simPresent_ || !(slot == SimSlotId {1})) { return std::nullopt; }
        return SimPrimaryTargetFacts {simBinding_, simRawIccid_, simActive_};
    }
    std::optional<SimRequestId> BeginRouteMapping(const SimStepRef &, SimSlotTarget) override
    { ADD_FAILURE() << "C0 must not route-map"; return {}; }
};

/** @brief Records that C0 performs no modem switch while exposing radio facts. */
class RecordingRadioExecutionPort final : public SimRadioExecutionPort {
public:
    bool simKnown_ {true};
    bool simStale_ {false};
    int simModem_ {0};
    unsigned simReads_ {0};
    unsigned simSwitches_ {0};
    unsigned simRetries_ {0};
    SimPrimaryRadioObservation ReadPrimaryRadioObservation(SimSlotId slot) const override
    {
        ++const_cast<RecordingRadioExecutionPort *>(this)->simReads_;
        return {slot, simKnown_ ? std::optional<int32_t>{simModem_} : std::nullopt, false, false,
            simStale_ ? 0u : 9u};
    }
    SimRadioSubmitDisposition SwitchPrimaryRadio(const SimRadioSwitchRequest &, const SimRadioSendQualification &) override
    { ++simSwitches_; return SimRadioSubmitDisposition::HandoffAccepted; }
    void EndLegacySenseSwitch(const SimStepRef &, const SimRadioDomainId &) override { ++simSwitches_; }
};

/** @brief Records Legacy integer completion in the shared assignment timeline. */
class RecordingLegacyIntCompletionPort final : public SimLegacyIntCompletionPort {
public:
    explicit RecordingLegacyIntCompletionPort(AssignmentTestTimeline &timeline) : simTimeline_(timeline) {}
    std::vector<int32_t> simResults_;
    void CompleteLegacyInt(const SimCompletionPlan &, int32_t legacyResult) override
    {
        simTimeline_.simEvents_.emplace_back("complete");
        simResults_.push_back(legacyResult);
    }
private:
    AssignmentTestTimeline &simTimeline_;
};

const SimSlotCatalog &Catalog()
{
    static const SimSlotCatalog catalog({
        {SimSlotId {0}, SimEndpointKind::Physical, 1, SimRadioDomainId {"modem-1"}, SimVisibilityClass::Ordinary, false},
        {SimSlotId {1}, SimEndpointKind::Physical, 0, SimRadioDomainId {"modem-0"}, SimVisibilityClass::Ordinary, false}},
        {2, 2, 2, 2, 2});
    return catalog;
}

SimSwitchPrimaryCommand C0Command(SimBindingRef binding = {{1}, {1}, 4})
{
    return {SimSlotTarget {SimSlotId {1}}, true,
        {SimSynchronousCompletionRoute {SimSynchronousWaitRef {17}}, false}, std::nullopt, binding};
}

std::string JsonInt(int value) { return std::to_string(value); }
std::string Observation(const RecordingAssignmentStore &store, const RecordingAssignmentOutputPort &output,
    const RecordingRadioExecutionPort &radio, const RecordingLegacyIntCompletionPort &completion, const SimAssignmentView &view)
{
    const int primaryRole = view.simLastPrimary_ ? view.simLastPrimary_->simLegacySlotId_ : store.simPrimarySlot_;
    const int dataRole = view.simLastData_ ? view.simLastData_->simLegacySlotId_ : store.simDataSlot_;
    std::string notifications = "[";
    for (size_t i = 0; i < output.simNotifications_.size(); ++i) {
        const auto &notification = output.simNotifications_[i];
        notifications += (i ? "," : "") + std::string(notification.compare(0, 7, "primary") == 0 ?
            "\"primary\"" : notification.compare(0, 4, "data") == 0 ? "\"data\"" : "\"phase\"");
    }
    notifications += "]";
    return std::string("{\"api_result\":") + JsonInt(completion.simResults_.empty() ? -99 : completion.simResults_.back()) +
        ",\"primary_role\":" + JsonInt(primaryRole) + ",\"default_data_role\":" + JsonInt(dataRole) +
        ",\"parameters\":{\"user_preference\":" + (store.simUserPreference_ ? "true" : "false") +
        ",\"primary_slot\":" + JsonInt(store.simPrimarySlot_) + ",\"primary_iccid\":\"" + store.simPrimaryIccid_ +
        "\",\"default_data_slot\":" + JsonInt(store.simDataSlot_) + "},\"notifications\":" + notifications +
        ",\"device_switch_commands\":" + JsonInt(radio.simSwitches_) +
        ",\"retry_count\":" + JsonInt(radio.simRetries_) + ",\"switching\":" +
        (view.simPrimarySwitchInProgress_ ? "true" : "false") + "}";
}

/**
 * @brief Assembles the real assignment service with C0-only controlled ports.
 *
 * Members are destroyed in reverse declaration order after each test; no
 * asynchronous worker is owned by this fixture.
 */
struct PrimaryAssignmentTestFixture {
    AssignmentTestTimeline simTimeline_;
    RecordingAssignmentStore simStore_ {simTimeline_};
    RecordingAssignmentOutputPort simOutput_ {simTimeline_};
    StubPrimaryTopologyPort simTopology_;
    RecordingRadioExecutionPort simRadio_;
    RecordingLegacyIntCompletionPort simCompletion_ {simTimeline_};
    SimAssignmentService simService_ {Catalog(), simStore_, simRadio_, simOutput_, simTopology_, simCompletion_,
        SimRuntimeEpoch {8, 3}, SimAssignmentService::SimPrimarySwitchScope::ExistingBranches};
};
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimary.C0AssignmentServiceAlreadyPrimary
// business: Primary C0 操作 / C0 Assignment Service Already Primary
// preconditions: 显式槽、绑定和完成路由
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: RecordingAssignmentStore → SimAssignmentStore；StubPrimaryTopologyPort → SimPrimaryTopologyPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(request.owner, SimRequestOwner::Assignment) | EXPECT_EQ(f.completion.results.size(), 1u) | EXPECT_FALSE(f.service.ReadLegacyAssignment().primarySwitchInProgress)
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Topology 和持久化/Radio
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimary, C0AssignmentServiceAlreadyPrimary)
{
    PrimaryAssignmentTestFixture f;
    SimGuard::ExerciseC0Selection(
        [&](int target) {
            auto command = C0Command();
            command.simTarget_.simSlot_ = SimSlotId {target};
            const auto request = f.simService_.StartPrimarySwitch(command);
            EXPECT_EQ(request.simEpoch_, SimRuntimeEpoch ({8, 3}));
            EXPECT_EQ(request.simOwner_, SimRequestOwner::Assignment);
            EXPECT_EQ(f.simCompletion_.simResults_.size(), 1u);
            return f.simCompletion_.simResults_.empty() ? -1 : f.simCompletion_.simResults_.front();
        },
        [&](int target, const char *identity) {
            const auto view = f.simService_.ReadLegacyAssignment();
            ASSERT_TRUE(view.simLastPrimary_.has_value());
            ASSERT_TRUE(view.simLastData_.has_value());
            EXPECT_EQ(view.simLastPrimary_->simLegacySlotId_, target);
            EXPECT_EQ(view.simLastData_->simLegacySlotId_, target);
            EXPECT_EQ(f.simStore_.simPrimaryIccid_, identity);
        },
        [&] { EXPECT_FALSE(f.simService_.ReadLegacyAssignment().simPrimarySwitchInProgress_); },
        [&](int target) {
            EXPECT_EQ(f.simOutput_.simNotifications_, (std::vector<std::string> {
                "primary:" + std::to_string(target), "data:" + std::to_string(target) + ":1"}));
        });
    const auto view = f.simService_.ReadLegacyAssignment();
    EXPECT_EQ(f.simStore_.simReceivedRawIccid_, kRawIccid);
    EXPECT_EQ(f.simTimeline_.simEvents_, (std::vector<std::string> {
        "write:user", "write:primary", "notify:primary", "write:data", "notify:data", "complete"}));
    EXPECT_EQ(f.simRadio_.simReads_, 1u);
    EXPECT_EQ(f.simRadio_.simSwitches_, 0u);
    RecordProperty("scenario_id", "SIM028-LEGACY-C0-DUAL-PRIMARY0");
    RecordProperty("primary_observation", Observation(f.simStore_, f.simOutput_, f.simRadio_, f.simCompletion_, view));
    RecordProperty("target_business_path", "SimAssignmentService/PlanPrimarySwitch/SimAssignmentAggregate");
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimary.C0RejectsMissingInactiveOrChangedTopologyFacts
// business: Primary C0 操作 / C0 Rejects Missing Inactive Or Changed Topology Facts
// preconditions: 显式槽、绑定和完成路由
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: RecordingAssignmentStore → SimAssignmentStore；StubPrimaryTopologyPort → SimPrimaryTopologyPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(omitted.store.userWrites, 0u) | ASSERT_EQ(omitted.completion.results.size(), 1u) | EXPECT_NE(omitted.completion.results[0], 0)
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Topology 和持久化/Radio
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimary, C0RejectsMissingInactiveOrChangedTopologyFacts)
{
    PrimaryAssignmentTestFixture missing;
    missing.simTopology_.simPresent_ = false;
    missing.simService_.StartPrimarySwitch(C0Command());
    EXPECT_EQ(missing.simStore_.simUserWrites_, 0u);
    ASSERT_EQ(missing.simCompletion_.simResults_.size(), 1u);
    EXPECT_NE(missing.simCompletion_.simResults_[0], 0);

    PrimaryAssignmentTestFixture inactive;
    inactive.simTopology_.simActive_ = false;
    inactive.simService_.StartPrimarySwitch(C0Command());
    EXPECT_EQ(inactive.simStore_.simUserWrites_, 0u);
    ASSERT_EQ(inactive.simCompletion_.simResults_.size(), 1u);
    EXPECT_NE(inactive.simCompletion_.simResults_[0], 0);

    PrimaryAssignmentTestFixture changed;
    changed.simTopology_.simBinding_.simBindingRevision_ = 3; // Identity revision no longer matches the C0 request.
    changed.simService_.StartPrimarySwitch(C0Command({{1}, {1}, 4}));
    EXPECT_EQ(changed.simStore_.simUserWrites_, 0u);
    EXPECT_TRUE(changed.simOutput_.simNotifications_.empty());
    ASSERT_EQ(changed.simCompletion_.simResults_.size(), 1u);
    EXPECT_NE(changed.simCompletion_.simResults_[0], 0);
    EXPECT_EQ(changed.simRadio_.simSwitches_, 0u);

    PrimaryAssignmentTestFixture omitted;
    auto command = C0Command();
    command.simExpectedBinding_.reset();
    omitted.simService_.StartPrimarySwitch(command);
    EXPECT_EQ(omitted.simStore_.simUserWrites_, 0u);
    ASSERT_EQ(omitted.simCompletion_.simResults_.size(), 1u);
    EXPECT_NE(omitted.simCompletion_.simResults_[0], 0);
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimary.C0RejectsUnknownStaleOrDifferentRadioObservation
// business: Primary C0 操作 / C0 Rejects Unknown Stale Or Different Radio Observation
// preconditions: 显式槽、绑定和完成路由
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: RecordingAssignmentStore → SimAssignmentStore；StubPrimaryTopologyPort → SimPrimaryTopologyPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_TRUE(f.output.notifications.empty()) | ASSERT_EQ(f.completion.results.size(), 1u) | EXPECT_NE(f.completion.results[0], 0)
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Topology 和持久化/Radio
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimary, C0RejectsUnknownStaleOrDifferentRadioObservation)
{
    for (int mode = 0; mode < 2; ++mode) {
        PrimaryAssignmentTestFixture f;
        f.simRadio_.simKnown_ = mode != 0;
        f.simRadio_.simStale_ = mode == 1;
        f.simRadio_.simModem_ = 0;
        f.simService_.StartPrimarySwitch(C0Command());
        EXPECT_EQ(f.simStore_.simUserWrites_, 0u);
        EXPECT_TRUE(f.simOutput_.simNotifications_.empty());
        EXPECT_EQ(f.simRadio_.simSwitches_, 0u);
        ASSERT_EQ(f.simCompletion_.simResults_.size(), 1u);
        EXPECT_NE(f.simCompletion_.simResults_[0], 0);
    }
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimary.C0PreservesPartialEffectsWhenStoreWriteFails
// business: Primary C0 操作 / C0 Preserves Partial Effects When Store Write Fails
// preconditions: 显式槽、绑定和完成路由
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: RecordingAssignmentStore → SimAssignmentStore；StubPrimaryTopologyPort → SimPrimaryTopologyPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_TRUE(primary.service.ReadLegacyAssignment().lastData.has_value()) | EXPECT_EQ(data.completion.results, (std::vector<int32_t> {0})) | EXPECT_EQ(data.output.notifications, (std::vector<std::string> {"primary:1", "data:1:1"}))
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Topology 和持久化/Radio
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimary, C0PreservesPartialEffectsWhenStoreWriteFails)
{
    PrimaryAssignmentTestFixture preference;
    preference.simStore_.simUserResult_ = kUserWriteFailure;
    preference.simService_.StartPrimarySwitch(C0Command());
    EXPECT_EQ(preference.simCompletion_.simResults_, (std::vector<int32_t> {0}));
    EXPECT_FALSE(preference.simStore_.simUserPreference_);
    EXPECT_EQ(preference.simStore_.simPrimaryWrites_, 1u);
    EXPECT_TRUE(preference.simService_.ReadLegacyAssignment().simLastPrimary_.has_value());
    EXPECT_TRUE(preference.simService_.ReadLegacyAssignment().simLastData_.has_value());

    PrimaryAssignmentTestFixture primary;
    primary.simStore_.simPrimaryResult_ = kPrimaryWriteFailure;
    primary.simService_.StartPrimarySwitch(C0Command());
    EXPECT_EQ(primary.simCompletion_.simResults_, (std::vector<int32_t> {0}));
    EXPECT_TRUE(primary.simStore_.simUserPreference_);
    EXPECT_EQ(primary.simStore_.simPrimarySlot_, 0); // completed system-parameter failure is ignored by Legacy C0
    EXPECT_EQ(primary.simOutput_.simNotifications_, (std::vector<std::string> {"primary:1", "data:1:1"}));
    EXPECT_EQ(primary.simStore_.simDataWrites_, 1u);
    EXPECT_TRUE(primary.simService_.ReadLegacyAssignment().simLastPrimary_.has_value());
    EXPECT_TRUE(primary.simService_.ReadLegacyAssignment().simLastData_.has_value());

    PrimaryAssignmentTestFixture data;
    data.simStore_.simDataResult_ = kDataWriteFailure;
    data.simService_.StartPrimarySwitch(C0Command());
    EXPECT_EQ(data.simCompletion_.simResults_, (std::vector<int32_t> {0}));
    EXPECT_EQ(data.simStore_.simPrimarySlot_, 1);
    EXPECT_EQ(data.simStore_.simPrimaryIccid_, kEncodedIccid);
    EXPECT_EQ(data.simOutput_.simNotifications_, (std::vector<std::string> {"primary:1", "data:1:1"}));
    EXPECT_EQ(data.simStore_.simDataSlot_, 0); // Legacy in-memory role still advances after void parameter write.
    const auto view = data.simService_.ReadLegacyAssignment();
    ASSERT_TRUE(view.simLastPrimary_.has_value());
    EXPECT_TRUE(view.simLastData_.has_value());
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimary.C0RejectsConflictingRequestAndCanRestartAfterFailure
// business: Primary C0 操作 / C0 Rejects Conflicting Request And Can Restart After Failure
// preconditions: 显式槽、绑定和完成路由
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: RecordingAssignmentStore → SimAssignmentStore；StubPrimaryTopologyPort → SimPrimaryTopologyPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: ASSERT_EQ(retry.completion.results.size(), 2u) | EXPECT_NE(retry.completion.results[0], 0) | EXPECT_EQ(retry.completion.results[1], 0)
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Topology 和持久化/Radio
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimary, C0RejectsConflictingRequestAndCanRestartAfterFailure)
{
    PrimaryAssignmentTestFixture f;
    std::vector<int32_t> nestedResults;
    f.simStore_.simOnFirstUserWrite_ = [&f, &nestedResults] {
        f.simService_.StartPrimarySwitch(C0Command());
        nestedResults = f.simCompletion_.simResults_;
    };
    const SimRequestId first = f.simService_.StartPrimarySwitch(C0Command());
    ASSERT_EQ(f.simCompletion_.simResults_.size(), 2u);
    EXPECT_NE(f.simCompletion_.simResults_[0], 0); // Same-domain conflict cannot inherit outer success.
    EXPECT_EQ(f.simCompletion_.simResults_[1], 0);
    EXPECT_EQ(first.simValue_, 1u);
    EXPECT_EQ(f.simStore_.simPrimaryWrites_, 1u);
    EXPECT_EQ(f.simOutput_.simNotifications_, (std::vector<std::string> {"primary:1", "data:1:1"}));

    PrimaryAssignmentTestFixture retry;
    retry.simRadio_.simKnown_ = false;
    retry.simService_.StartPrimarySwitch(C0Command());
    retry.simRadio_.simKnown_ = true;
    const SimRequestId second = retry.simService_.StartPrimarySwitch(C0Command());
    EXPECT_GT(second.simValue_, 1u);
    ASSERT_EQ(retry.simCompletion_.simResults_.size(), 2u);
    EXPECT_NE(retry.simCompletion_.simResults_[0], 0);
    EXPECT_EQ(retry.simCompletion_.simResults_[1], 0);
    EXPECT_EQ(retry.simStore_.simPrimarySlot_, 1);
    EXPECT_EQ(retry.simStore_.simDataSlot_, 1);
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimary.C0DifferentDomainsRejectNestedSharedRoleWrite
// business: Primary C0 操作 / C0 Different Domains Reject Nested Shared Role Write
// preconditions: 显式槽、绑定和完成路由
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch ⇢ SimAssignmentService::SetDefaultRole
// test_doubles: RecordingAssignmentStore → SimAssignmentStore；StubPrimaryTopologyPort → SimPrimaryTopologyPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(completion.simResults_, (std::vector<int32_t> {-1, -1, storeFailed, storeFailed, 0})) | EXPECT_EQ(store.simRoleWrites_, 2u) | EXPECT_EQ(output.simNotifications_, (std::vector<std::string> {"primary:0", "data:0:1"}))
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Topology 和持久化/Radio
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimary, C0DifferentDomainsRejectNestedSharedRoleWrite)
{
    class StubDualSlotPrimaryTopologyPort final : public SimPrimaryTopologyPort {
    public:
        std::optional<SimPrimaryTargetFacts> ReadPrimaryTarget(SimSlotId slot) const override
        {
            if (slot.simLegacySlotId_ > 1) { return std::nullopt; }
            return SimPrimaryTargetFacts {SimBindingRef {{slot.simLegacySlotId_ + 1}, slot, 4}, kRawIccid, true};
        }
        bool WithCurrentPrimaryTarget(const SimPrimaryTargetFacts &, const std::function<void()> &admit) const override
        { admit(); return true; }
        std::optional<SimRequestId> BeginRouteMapping(const SimStepRef &, SimSlotTarget) override
        { return std::nullopt; }
    };
    AssignmentTestTimeline timeline;
    RecordingAssignmentStore store {timeline};
    RecordingAssignmentOutputPort output {timeline};
    RecordingRadioExecutionPort radio;
    RecordingLegacyIntCompletionPort completion {timeline};
    StubDualSlotPrimaryTopologyPort topology;
    const SimSlotCatalog catalog({
        {SimSlotId {0}, SimEndpointKind::Physical, 0, SimRadioDomainId {"c0-0"}, SimVisibilityClass::Ordinary, false},
        {SimSlotId {1}, SimEndpointKind::Physical, 0, SimRadioDomainId {"c0-1"}, SimVisibilityClass::Ordinary, false}},
        {2, 2, 2, 2, 2});
    store.simHasRoleProvider_ = true;
    SimAssignmentService service(catalog, store, radio, output, topology, completion,
        SimRuntimeEpoch {8, 3}, SimAssignmentService::SimPrimarySwitchScope::ExistingBranches);
    const SimBindingRef otherAccount {{2}, {1}, 4};
    const auto setRole = [&](SimDefaultRole role) {
        service.SetDefaultRole({role, otherAccount.simSubscription_, otherAccount.simSlot_}, otherAccount,
            {SimSynchronousCompletionRoute {SimSynchronousWaitRef {18}}, false});
        return completion.simResults_.back();
    };
    int nestedData {-99}; int nestedVoice {-99}; int nestedSms {-99};
    store.simOnFirstUserWrite_ = [&] {
        service.StartPrimarySwitch(C0Command(otherAccount));
        nestedData = setRole(SimDefaultRole::Data);
        nestedVoice = setRole(SimDefaultRole::Voice);
        nestedSms = setRole(SimDefaultRole::Sms);
    };
    service.StartPrimarySwitch({SimSlotTarget {SimSlotId {0}}, true,
        {SimSynchronousCompletionRoute {SimSynchronousWaitRef {16}}, false}, std::nullopt,
        SimBindingRef {{1}, {0}, 4}});
    constexpr auto storeFailed = static_cast<int32_t>(SimLegacyRoleResult::StoreFailed);
    EXPECT_EQ(completion.simResults_, (std::vector<int32_t> {-1, -1, storeFailed, storeFailed, 0}));
    EXPECT_EQ(nestedData, -1);
    EXPECT_EQ(nestedVoice, storeFailed);
    EXPECT_EQ(nestedSms, storeFailed);
    EXPECT_EQ(store.simRoleWrites_, 2u);
    EXPECT_EQ(store.simPrimarySlot_, 0);
    EXPECT_EQ(store.simDataSlot_, 0);
    EXPECT_EQ(radio.simSwitches_, 0u);
    EXPECT_EQ(output.simNotifications_, (std::vector<std::string> {"primary:0", "data:0:1"}));
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimary.C0KeepsUnfinishedWritesUncommittedAndQualified
// business: Primary C0 操作 / C0 Keeps Unfinished Writes Uncommitted And Qualified
// preconditions: 显式槽、绑定和完成路由
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: RecordingAssignmentStore → SimAssignmentStore；StubPrimaryTopologyPort → SimPrimaryTopologyPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_TRUE(data.service.ReadLegacyAssignment().lastPrimary.has_value()) | EXPECT_FALSE(data.service.ReadLegacyAssignment().lastData.has_value()) | EXPECT_TRUE(data.service.ReadLegacyAssignment().primarySwitchInProgress)
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实 Topology 和持久化/Radio
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimary, C0KeepsUnfinishedWritesUncommittedAndQualified)
{
    PrimaryAssignmentTestFixture preference;
    preference.simStore_.simUserFinished_ = false;
    preference.simService_.StartPrimarySwitch(C0Command());
    EXPECT_TRUE(preference.simCompletion_.simResults_.empty());
    EXPECT_TRUE(preference.simStore_.simUserPreference_);
    EXPECT_EQ(preference.simStore_.simPrimaryWrites_, 0u);
    EXPECT_TRUE(preference.simService_.ReadLegacyAssignment().simPrimarySwitchInProgress_);
    preference.simService_.StartPrimarySwitch(C0Command());
    EXPECT_EQ(preference.simCompletion_.simResults_, (std::vector<int32_t> {-1}));
    EXPECT_EQ(preference.simStore_.simUserWrites_, 1u);

    PrimaryAssignmentTestFixture primary;
    primary.simStore_.simPrimaryFinished_ = false;
    primary.simService_.StartPrimarySwitch(C0Command());
    EXPECT_TRUE(primary.simCompletion_.simResults_.empty());
    EXPECT_EQ(primary.simStore_.simPrimarySlot_, 1);
    EXPECT_TRUE(primary.simOutput_.simNotifications_.empty());
    EXPECT_FALSE(primary.simService_.ReadLegacyAssignment().simLastPrimary_.has_value());
    EXPECT_TRUE(primary.simService_.ReadLegacyAssignment().simPrimarySwitchInProgress_);

    PrimaryAssignmentTestFixture data;
    data.simStore_.simDataFinished_ = false;
    data.simService_.StartPrimarySwitch(C0Command());
    EXPECT_TRUE(data.simCompletion_.simResults_.empty());
    EXPECT_EQ(data.simOutput_.simNotifications_, (std::vector<std::string> {"primary:1"}));
    EXPECT_TRUE(data.simService_.ReadLegacyAssignment().simLastPrimary_.has_value());
    EXPECT_FALSE(data.simService_.ReadLegacyAssignment().simLastData_.has_value());
    EXPECT_TRUE(data.simService_.ReadLegacyAssignment().simPrimarySwitchInProgress_);
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimary.C0OperationAdmissionRejectsOldEpochStepAndDuplicateCompletion
// business: Primary C0 操作 / C0 Operation Admission Rejects Old Epoch Step And Duplicate Completion
// preconditions: 显式槽、绑定和完成路由
// level: component_integration
// entry_type: direct_component
// production_entry: SimRuntimeOperationStore::Begin
// production_source: infrastructure/request/runtime_operation_store.cpp
// call_chain: SimRuntimeOperationStore::Begin ⇢ 后续输入/回执：SimRuntimeOperationStore::AcceptResult → SimRuntimeOperationStore::AcceptLateEvidence
// test_doubles: 无
// assertions: EXPECT_TRUE(store.ClaimCompletion(request)) | EXPECT_FALSE(store.ClaimCompletion(request)) | EXPECT_EQ(operation->terminal, SimTerminalState::Succeeded)
// breakpoints: infrastructure/request/runtime_operation_store.cpp#SimRuntimeOperationStore::Begin
// coverage_boundary: 独立生产组件规则；完整 SimModule 与真实宿主调用
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimary, C0OperationAdmissionRejectsOldEpochStepAndDuplicateCompletion)
{
    SimRuntimeOperationStore store({8, 3}, SimRequestOwner::Assignment);
    const auto plan = SimCompletionPlan {SimSynchronousCompletionRoute {SimSynchronousWaitRef {1}}, false};
    const SimRequestId request = store.Begin(SimSlotTarget {SimSlotId {1}}, plan);
    ASSERT_TRUE(store.AdvanceStep({request, 0, 0}, 1, 0, std::nullopt));
    EXPECT_EQ(store.AcceptResult({request, 0, 0}, SimEffectKnowledge::ConfirmedApplied),
        SimRuntimeOperationStore::ResultAdmission::WrongStep);
    const SimStepRef oldEpoch {{request.simValue_, {8, 2}, SimRequestOwner::Assignment}, 1, 0};
    EXPECT_EQ(store.AcceptResult(oldEpoch, SimEffectKnowledge::ConfirmedApplied),
        SimRuntimeOperationStore::ResultAdmission::UnknownRequest);
    EXPECT_EQ(store.AcceptResult({request, 1, 0}, SimEffectKnowledge::ConfirmedApplied),
        SimRuntimeOperationStore::ResultAdmission::Accepted);
    EXPECT_EQ(store.AcceptResult({request, 1, 0}, SimEffectKnowledge::ConfirmedApplied),
        SimRuntimeOperationStore::ResultAdmission::Duplicate);
    store.MarkTerminal(request, SimTerminalState::Succeeded);
    EXPECT_EQ(store.AcceptResult({request, 1, 0}, SimEffectKnowledge::ConfirmedApplied),
        SimRuntimeOperationStore::ResultAdmission::AlreadyTerminal);
    EXPECT_FALSE(store.TryMarkTerminal(request, SimTerminalState::Failed));
    EXPECT_TRUE(store.ClaimCompletion(request));
    EXPECT_FALSE(store.ClaimCompletion(request));
    EXPECT_FALSE(store.AcceptLateEvidence({request, 1, 0}, SimEffectKnowledge::ConfirmedNotApplied));
    const auto operation = store.Read(request);
    ASSERT_TRUE(operation.has_value());
    EXPECT_EQ(operation->simTerminal_, SimTerminalState::Succeeded);
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimary.RadioStepRegistrationDoesNotRequireACardApplication
// business: Primary C0 操作 / Radio Step Registration Does Not Require A Card Application
// preconditions: 显式槽、绑定和完成路由
// level: component_integration
// entry_type: direct_component
// production_entry: SimRuntimeOperationStore::Begin
// production_source: infrastructure/request/runtime_operation_store.cpp
// call_chain: SimRuntimeOperationStore::Begin
// test_doubles: 无
// assertions: EXPECT_FALSE(record->context.sentSession) | ASSERT_TRUE(store.AdvanceStep(original, 2, 0, std::nullopt)) | EXPECT_TRUE(store.RecordRadioStep({request, 2, 0}))
// breakpoints: infrastructure/request/runtime_operation_store.cpp#SimRuntimeOperationStore::Begin
// coverage_boundary: 独立生产组件规则；完整 SimModule 与真实宿主调用
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimary, RadioStepRegistrationDoesNotRequireACardApplication)
{
    SimRuntimeOperationStore store({8, 3}, SimRequestOwner::Assignment);
    const auto request = store.Begin(SimSlotTarget {{1}},
        {SimSynchronousCompletionRoute {SimSynchronousWaitRef {1}}, false});
    const SimStepRef original {request, 1, 0};
    ASSERT_TRUE(store.AdvanceStep({request, 0, 0}, 1, 0, std::nullopt));
    ASSERT_TRUE(store.RecordRadioStep(original));
    EXPECT_FALSE(store.RecordRadioStep(original));
    const auto record = store.Read(request);
    ASSERT_TRUE(record);
    EXPECT_TRUE(record->simContext_.simDeviceStepRegistered_);
    EXPECT_FALSE(record->simContext_.simSentSession_);
    ASSERT_TRUE(store.AdvanceStep(original, 2, 0, std::nullopt));
    EXPECT_FALSE(store.RecordRadioStep(original));
    EXPECT_TRUE(store.RecordRadioStep({request, 2, 0}));
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimary.C0OperationConsumesNotSentAndKeepsLateEvidenceSeparate
// business: Primary C0 操作 / C0 Operation Consumes Not Sent And Keeps Late Evidence Separate
// preconditions: 显式槽、绑定和完成路由
// level: component_integration
// entry_type: direct_component
// production_entry: SimRuntimeOperationStore::Begin
// production_source: infrastructure/request/runtime_operation_store.cpp
// call_chain: SimRuntimeOperationStore::Begin ⇢ 后续输入/回执：SimRuntimeOperationStore::AcceptResult → SimRuntimeOperationStore::AcceptLateEvidence
// test_doubles: 无
// assertions: ASSERT_TRUE(store.TryMarkTerminal(request, SimTerminalState::NeedsReconciliation)) | EXPECT_FALSE(store.TryMarkTerminal(request, SimTerminalState::Succeeded)) | EXPECT_TRUE(store.ClaimCompletion(request))
// breakpoints: infrastructure/request/runtime_operation_store.cpp#SimRuntimeOperationStore::Begin
// coverage_boundary: 独立生产组件规则；完整 SimModule 与真实宿主调用
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimary, C0OperationConsumesNotSentAndKeepsLateEvidenceSeparate)
{
    SimRuntimeOperationStore store({8, 3}, SimRequestOwner::Assignment);
    const auto plan = SimCompletionPlan {SimSynchronousCompletionRoute {SimSynchronousWaitRef {2}}, false};
    const SimRequestId request = store.Begin(SimSlotTarget {SimSlotId {1}}, plan);
    ASSERT_TRUE(store.AdvanceStep({request, 0, 0}, 1, 0, std::nullopt));
    EXPECT_EQ(store.AcceptResult({request, 1, 0}, SimEffectKnowledge::NotSent),
        SimRuntimeOperationStore::ResultAdmission::Accepted);
    EXPECT_EQ(store.AcceptResult({request, 1, 0}, SimEffectKnowledge::ConfirmedApplied),
        SimRuntimeOperationStore::ResultAdmission::Duplicate);
    ASSERT_TRUE(store.AdvanceStep({request, 1, 0}, 2, 0, std::nullopt));
    EXPECT_EQ(store.AcceptResult({request, 2, 0}, SimEffectKnowledge::ConfirmedNotApplied),
        SimRuntimeOperationStore::ResultAdmission::Accepted);
    EXPECT_FALSE(store.ClaimCompletion(request));
    ASSERT_TRUE(store.TryMarkTerminal(request, SimTerminalState::NeedsReconciliation));
    EXPECT_FALSE(store.TryMarkTerminal(request, SimTerminalState::Succeeded));
    EXPECT_FALSE(store.AcceptLateEvidence({request, 2, 0}, SimEffectKnowledge::Unknown));
    EXPECT_TRUE(store.AcceptLateEvidence({request, 2, 0}, SimEffectKnowledge::ConfirmedApplied));
    EXPECT_EQ(store.ReadLateEvidence(request), SimEffectKnowledge::ConfirmedApplied);
    EXPECT_FALSE(store.AcceptLateEvidence({request, 2, 0}, SimEffectKnowledge::ConfirmedApplied));
    EXPECT_FALSE(store.AcceptLateEvidence({request, 2, 0}, SimEffectKnowledge::ConfirmedNotApplied));
    EXPECT_EQ(store.ReadLateEvidence(request), SimEffectKnowledge::ConfirmedApplied);
    EXPECT_TRUE(store.ClaimCompletion(request));
    EXPECT_FALSE(store.ClaimCompletion(request));
    store.RetireAfterEvidenceRetention(request);
    EXPECT_FALSE(store.Read(request).has_value());
    EXPECT_FALSE(store.ReadLateEvidence(request).has_value());
}

// SIM_TEST_FLOW_BEGIN
// id: TargetPrimary.SharedWriteSetRejectsDifferentDomainButDisjointRoleAdvances
// business: Primary C0 操作 / Shared Write Set Rejects Different Domain But Disjoint Role Advances
// preconditions: 显式槽、绑定和完成路由
// level: component_integration
// entry_type: direct_component
// production_entry: SimAssignmentAggregate::AdmitRoleWriteSet
// production_source: role_assignment/assignment_aggregate.cpp
// call_chain: SimAssignmentAggregate::AdmitRoleWriteSet
// test_doubles: 无
// assertions: EXPECT_TRUE(assignment.ReleaseRoleWriteSet(12, kVoiceParameters | kSmsParameters)) | EXPECT_TRUE(assignment.ReleaseRoleWriteSet(10, kPrimaryRoleWriteSet)) | EXPECT_TRUE(assignment.AdmitRoleWriteSet(11, kDefaultDataWriteSet))
// breakpoints: role_assignment/assignment_aggregate.cpp#SimAssignmentAggregate::AdmitRoleWriteSet
// coverage_boundary: 独立生产组件规则；完整 SimModule 与真实宿主调用
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetPrimary, SharedWriteSetRejectsDifferentDomainButDisjointRoleAdvances)
{
    SimAssignmentAggregate assignment;
    const auto &slots = Catalog().Slots();
    ASSERT_TRUE(assignment.AdmitRoleWriteSet(10, kPrimaryRoleWriteSet));
    ASSERT_EQ(assignment.AdmitTransitionWithRoleWriteSet(slots[0], 10, kPrimaryRoleWriteSet),
        SimTransitionAdmission::Admitted);
    EXPECT_FALSE(assignment.AdmitRoleWriteSet(11, kDefaultDataWriteSet));
    EXPECT_TRUE(assignment.AdmitRoleWriteSet(12, kVoiceParameters | kSmsParameters));
    EXPECT_EQ(assignment.AdmitTransitionWithRoleWriteSet(slots[1], 12, kVoiceParameters | kSmsParameters),
        SimTransitionAdmission::Admitted);
    EXPECT_TRUE(assignment.ReleaseRoleWriteSet(12, kVoiceParameters | kSmsParameters));
    EXPECT_TRUE(assignment.ReleaseRoleWriteSet(10, kPrimaryRoleWriteSet));
    EXPECT_TRUE(assignment.AdmitRoleWriteSet(11, kDefaultDataWriteSet));
}
} // namespace OHOS::Telephony::MultiSim::Test
