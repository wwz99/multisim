#include <gtest/gtest.h>

#include <map>
#include <optional>
#include <string>
#include <vector>
#include "role_assignment/assignment_service.h"
#include "role_assignment/assignment_store_adapter.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
constexpr auto kRawIccid = "8900000000000000001";
constexpr auto kEncodedIccid = "AB2FA72FFEABDAB4E56CB9230C9A119AB236ECE269144D4E335A36E2D26558F2";
constexpr auto kPrimary = "persist.telephony.MainSlotId";
constexpr auto kIccid = "persist.telephony.MainCard.Iccid";
constexpr auto kData = "persist.telephony.MainCellularDataSlotId";
constexpr auto kPreference = "persist.telephony.userPreferPrimarySlot";

/** @brief One controlled parameter call and the exact result returned to the adapter. */
struct ParameterWriteTestRecord { std::string simKey_; std::string simValue_; SimAssignmentParameterResult simResult_; };
/**
 * @brief In-memory parameter Provider fake with per-key completion controls.
 *
 * It can model unfinished or externally applied writes but does not emulate
 * system-parameter persistence, durability, or watchers.
 */
class FakeAssignmentParameterPort final : public SimAssignmentParameterPort {
public:
    std::map<std::string, std::string> simValues_ {{kPrimary, "0"}, {kIccid, "previous"},
        {kData, "0"}, {kPreference, "false"}};
    std::vector<ParameterWriteTestRecord> simCalls_;
    std::map<std::string, SimAssignmentParameterResult> simNext_;
    std::map<std::string, bool> simApplyWhenUnfinished_;
    SimAssignmentParameterResult Read(const std::string &key, const std::string &fallback,
        std::string &value) override
    {
        value = simValues_.count(key) ? simValues_[key] : fallback;
        return {0, true};
    }
    SimAssignmentParameterResult Write(const std::string &key, const std::string &value) override
    {
        SimAssignmentParameterResult result = simNext_.count(key) ? simNext_[key] : SimAssignmentParameterResult {0, true};
        simCalls_.push_back({key, value, result});
        if (result.simCallFinished_ && result.simParameterResult_ == 0 || simApplyWhenUnfinished_[key]) {
            simValues_[key] = value;
        }
        simNext_.erase(key);
        simApplyWhenUnfinished_.erase(key);
        return result;
    }
};
/** @brief Supplies a fixed active target and fails if C0 attempts route mapping. */
class StubPrimaryTopologyPort final : public SimPrimaryTopologyPort {
public:
    std::optional<SimPrimaryTargetFacts> ReadPrimaryTarget(SimSlotId slot) const override
    { return SimPrimaryTargetFacts {{SimSubscriptionId {1}, slot, 4}, kRawIccid, true}; }
    std::optional<SimRequestId> BeginRouteMapping(const SimStepRef &, SimSlotTarget) override
    { ADD_FAILURE(); return {}; }
};
/** @brief Records any unexpected Radio command while returning stable observations. */
class RecordingRadioExecutionPort final : public SimRadioExecutionPort {
public:
    unsigned simSwitches_ {0};
    SimPrimaryRadioObservation ReadPrimaryRadioObservation(SimSlotId slot) const override
    { return {slot, 0, false, false, 9}; }
    SimRadioSubmitDisposition SwitchPrimaryRadio(const SimRadioSwitchRequest &, const SimRadioSendQualification &) override
    { ++simSwitches_; return SimRadioSubmitDisposition::HandoffAccepted; }
    void EndLegacySenseSwitch(const SimStepRef &, const SimRadioDomainId &) override { ++simSwitches_; }
};
/** @brief Records the two C0 notification categories expected by the Oracle. */
class RecordingAssignmentOutputPort final : public SimAssignmentOutputPort {
public:
    std::vector<std::string> simEvents_;
    void PublishPrimaryPhase(SimPrimaryPhaseNotification, bool) override {}
    void PublishMainCardChanged(SimSlotId) override { simEvents_.emplace_back("primary"); }
    void ReportDefaultDataSelection(SimSlotId) override {}
    void PublishDefaultDataChanged(SimSlotId, SimSubscriptionId) override { simEvents_.emplace_back("data"); }
};
/** @brief Records adapter-to-Legacy completion values. */
class RecordingLegacyIntCompletionPort final : public SimLegacyIntCompletionPort {
public:
    std::vector<int32_t> simResults_;
    void CompleteLegacyInt(const SimCompletionPlan &, int32_t result) override { simResults_.push_back(result); }
};
const SimSlotCatalog &Catalog()
{
    static const SimSlotCatalog catalog({
        {SimSlotId {1}, SimEndpointKind::Physical, 0, SimRadioDomainId {"modem-0"}, SimVisibilityClass::Ordinary, false}},
        {1, 1, 1, 1, 1});
    return catalog;
}
SimSwitchPrimaryCommand Command()
{
    return {SimSlotTarget {SimSlotId {1}}, true,
        {SimSynchronousCompletionRoute {SimSynchronousWaitRef {7}}, false}, std::nullopt,
        SimBindingRef {{1}, {1}, 4}};
}
/**
 * @brief Runs the real assignment store adapter between service and fake Provider.
 *
 * The adapter borrows the parameter port for the fixture lifetime; all members
 * are value-owned and synchronous.
 */
struct PrimaryStoreAdapterTestFixture {
    FakeAssignmentParameterPort simParameters_;
    SimAssignmentStoreAdapter simStore_ {simParameters_};
    RecordingRadioExecutionPort simRadio_;
    RecordingAssignmentOutputPort simOutput_;
    StubPrimaryTopologyPort simTopology_;
    RecordingLegacyIntCompletionPort simCompletion_;
    SimAssignmentService simService_ {Catalog(), simStore_, simRadio_, simOutput_, simTopology_, simCompletion_,
        SimRuntimeEpoch {11, 2}, SimAssignmentService::SimPrimarySwitchScope::ExistingBranches};
};
void ExpectCommonSuccess(const PrimaryStoreAdapterTestFixture &f)
{
    ASSERT_EQ(f.simParameters_.simCalls_.size(), 4u);
    EXPECT_EQ(f.simParameters_.simCalls_[0].simKey_, kPreference);
    EXPECT_EQ(f.simParameters_.simCalls_[0].simValue_, "true");
    EXPECT_EQ(f.simParameters_.simCalls_[1].simKey_, kPrimary);
    EXPECT_EQ(f.simParameters_.simCalls_[1].simValue_, "1");
    EXPECT_EQ(f.simParameters_.simCalls_[2].simKey_, kIccid);
    EXPECT_EQ(f.simParameters_.simCalls_[2].simValue_, kEncodedIccid);
    EXPECT_EQ(f.simParameters_.simCalls_[3].simKey_, kData);
    EXPECT_EQ(f.simParameters_.simCalls_[3].simValue_, "1");
    EXPECT_EQ(f.simOutput_.simEvents_, (std::vector<std::string> {"primary", "data"}));
    EXPECT_EQ(f.simRadio_.simSwitches_, 0u);
    EXPECT_EQ(f.simCompletion_.simResults_, (std::vector<int32_t> {0}));
}
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: TargetAdapterIntegration.C0UsesRealAssignmentStoreAdapter
// business: Primary C0 参数适配 / C0 Uses Real Assignment Store Adapter
// preconditions: 受控参数读写结果和完成证据
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: FakeAssignmentParameterPort → SimAssignmentParameterPort；StubPrimaryTopologyPort → SimPrimaryTopologyPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(view.lastPrimary->legacySlotId, 1) | EXPECT_EQ(view.lastData->legacySlotId, 1) | EXPECT_FALSE(view.primarySwitchInProgress)
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实系统参数和 Radio
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetAdapterIntegration, C0UsesRealAssignmentStoreAdapter)
{
    PrimaryStoreAdapterTestFixture f;
    f.simService_.StartPrimarySwitch(Command());
    ExpectCommonSuccess(f);
    EXPECT_EQ(f.simParameters_.simValues_[kPreference], "true");
    EXPECT_EQ(f.simParameters_.simValues_[kPrimary], "1");
    EXPECT_EQ(f.simParameters_.simValues_[kIccid], kEncodedIccid);
    EXPECT_EQ(f.simParameters_.simValues_[kData], "1");
    const auto view = f.simService_.ReadLegacyAssignment();
    ASSERT_TRUE(view.simLastPrimary_.has_value());
    ASSERT_TRUE(view.simLastData_.has_value());
    EXPECT_EQ(view.simLastPrimary_->simLegacySlotId_, 1);
    EXPECT_EQ(view.simLastData_->simLegacySlotId_, 1);
    EXPECT_FALSE(view.simPrimarySwitchInProgress_);
    RecordProperty("validation_level", "adapter_integration");
    RecordProperty("adapter_implementation", "SimAssignmentStoreAdapter");
    RecordProperty("encoded_iccid", f.simParameters_.simValues_[kIccid]);
}

// SIM_TEST_FLOW_BEGIN
// id: TargetAdapterIntegration.C0PreservesLegacySuccessForCompletedParameterFailures
// business: Primary C0 参数适配 / C0 Preserves Legacy Success For Completed Parameter Failures
// preconditions: 受控参数读写结果和完成证据
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: FakeAssignmentParameterPort → SimAssignmentParameterPort；StubPrimaryTopologyPort → SimPrimaryTopologyPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_EQ(data.completion.results, (std::vector<int32_t> {0})) | EXPECT_TRUE(data.service.ReadLegacyAssignment().lastPrimary.has_value()) | EXPECT_TRUE(data.service.ReadLegacyAssignment().lastData.has_value())
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实系统参数和 Radio
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetAdapterIntegration, C0PreservesLegacySuccessForCompletedParameterFailures)
{
    PrimaryStoreAdapterTestFixture f;
    f.simParameters_.simNext_[kIccid] = {73, true};
    f.simService_.StartPrimarySwitch(Command());
    EXPECT_EQ(f.simCompletion_.simResults_, (std::vector<int32_t> {0}));
    EXPECT_EQ(f.simParameters_.simValues_[kPreference], "true");
    EXPECT_EQ(f.simParameters_.simValues_[kPrimary], "1");
    EXPECT_EQ(f.simParameters_.simValues_[kIccid], "previous");
    EXPECT_EQ(f.simOutput_.simEvents_, (std::vector<std::string> {"primary", "data"}));
    EXPECT_EQ(f.simParameters_.simValues_[kData], "1");

    PrimaryStoreAdapterTestFixture data;
    data.simParameters_.simNext_[kData] = {74, true};
    data.simService_.StartPrimarySwitch(Command());
    EXPECT_EQ(data.simCompletion_.simResults_, (std::vector<int32_t> {0}));
    EXPECT_EQ(data.simOutput_.simEvents_, (std::vector<std::string> {"primary", "data"}));
    EXPECT_EQ(data.simParameters_.simValues_[kPrimary], "1");
    EXPECT_EQ(data.simParameters_.simValues_[kIccid], kEncodedIccid);
    EXPECT_EQ(data.simParameters_.simValues_[kData], "0");
    EXPECT_TRUE(data.simService_.ReadLegacyAssignment().simLastPrimary_.has_value());
    EXPECT_TRUE(data.simService_.ReadLegacyAssignment().simLastData_.has_value());
}

// SIM_TEST_FLOW_BEGIN
// id: TargetAdapterIntegration.C0DoesNotCompleteUnconfirmedWrites
// business: Primary C0 参数适配 / C0 Does Not Complete Unconfirmed Writes
// preconditions: 受控参数读写结果和完成证据
// level: service_integration
// entry_type: direct_service
// production_entry: SimAssignmentService::StartPrimarySwitch
// production_source: role_assignment/assignment_service.cpp
// call_chain: SimAssignmentService::StartPrimarySwitch
// test_doubles: FakeAssignmentParameterPort → SimAssignmentParameterPort；StubPrimaryTopologyPort → SimPrimaryTopologyPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: EXPECT_TRUE(data.service.ReadLegacyAssignment().lastPrimary.has_value()) | EXPECT_FALSE(data.service.ReadLegacyAssignment().lastData.has_value()) | EXPECT_TRUE(data.service.ReadLegacyAssignment().primarySwitchInProgress)
// breakpoints: role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch
// coverage_boundary: 完整 SimModule、真实系统参数和 Radio
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetAdapterIntegration, C0DoesNotCompleteUnconfirmedWrites)
{
    PrimaryStoreAdapterTestFixture f;
    f.simParameters_.simNext_[kIccid] = {0, false};
    f.simParameters_.simApplyWhenUnfinished_[kIccid] = true;
    f.simService_.StartPrimarySwitch(Command());
    EXPECT_TRUE(f.simCompletion_.simResults_.empty());
    EXPECT_EQ(f.simParameters_.simValues_[kPrimary], "1");
    EXPECT_EQ(f.simParameters_.simValues_[kIccid], kEncodedIccid);
    EXPECT_TRUE(f.simOutput_.simEvents_.empty());
    EXPECT_TRUE(f.simService_.ReadLegacyAssignment().simPrimarySwitchInProgress_);
    EXPECT_FALSE(f.simService_.ReadLegacyAssignment().simLastPrimary_.has_value());

    PrimaryStoreAdapterTestFixture data;
    data.simParameters_.simNext_[kData] = {0, false};
    data.simParameters_.simApplyWhenUnfinished_[kData] = true;
    data.simService_.StartPrimarySwitch(Command());
    EXPECT_TRUE(data.simCompletion_.simResults_.empty());
    EXPECT_EQ(data.simOutput_.simEvents_, (std::vector<std::string> {"primary"}));
    EXPECT_EQ(data.simParameters_.simValues_[kData], "1");
    EXPECT_TRUE(data.simService_.ReadLegacyAssignment().simLastPrimary_.has_value());
    EXPECT_FALSE(data.simService_.ReadLegacyAssignment().simLastData_.has_value());
    EXPECT_TRUE(data.simService_.ReadLegacyAssignment().simPrimarySwitchInProgress_);
}

// SIM_TEST_FLOW_BEGIN
// id: TargetAdapterIntegration.RestoreKeepsLegacyValidSlotAndConditionalIccidRules
// business: Primary C0 参数适配 / Restore Keeps Legacy Valid Slot And Conditional Iccid Rules
// preconditions: 受控参数读写结果和完成证据
// level: component_integration
// entry_type: direct_component
// production_entry: SimAssignmentStoreAdapter::RestorePrimaryIfLegacyValid
// production_source: role_assignment/assignment_store_adapter.cpp
// call_chain: SimAssignmentStoreAdapter::RestorePrimaryIfLegacyValid
// test_doubles: FakeAssignmentParameterPort → SimAssignmentParameterPort；StubPrimaryTopologyPort → SimPrimaryTopologyPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
// assertions: ASSERT_EQ(adapter.WritePrimaryParameters(SimSlotId {1}, "").parameterResult, 0) | ASSERT_EQ(parameters.calls.size(), writesBefore + 1u) | EXPECT_EQ(parameters.calls.back().key, kPrimary)
// breakpoints: role_assignment/assignment_store_adapter.cpp#SimAssignmentStoreAdapter::RestorePrimaryIfLegacyValid
// coverage_boundary: 完整 SimModule、真实系统参数和 Radio
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetAdapterIntegration, RestoreKeepsLegacyValidSlotAndConditionalIccidRules)
{
    FakeAssignmentParameterPort parameters;
    SimAssignmentStoreAdapter adapter(parameters);
    const auto snapshot = adapter.ReadPrimaryParameters();
    EXPECT_EQ(snapshot.simSlotText_, "0");
    EXPECT_EQ(snapshot.simMainIccidText_, "previous");
    ASSERT_EQ(adapter.RestorePrimaryIfLegacyValid({"0", "old-encoded"}).simParameterResult_, 0);
    EXPECT_EQ(parameters.simValues_[kPrimary], "0");
    EXPECT_EQ(parameters.simValues_[kIccid], "old-encoded");
    const auto invalid = adapter.RestorePrimaryIfLegacyValid({"invalid", "ignored"});
    EXPECT_EQ(invalid.simParameterResult_, 0);
    EXPECT_TRUE(invalid.simCallFinished_);
    EXPECT_EQ(parameters.simValues_[kIccid], "old-encoded");
    const auto writesBefore = parameters.simCalls_.size();
    ASSERT_EQ(adapter.WritePrimaryParameters(SimSlotId {1}, "").simParameterResult_, 0);
    ASSERT_EQ(parameters.simCalls_.size(), writesBefore + 1u);
    EXPECT_EQ(parameters.simCalls_.back().simKey_, kPrimary);
    EXPECT_EQ(parameters.simValues_[kIccid], "old-encoded");
}
} // namespace OHOS::Telephony::MultiSim::Test
