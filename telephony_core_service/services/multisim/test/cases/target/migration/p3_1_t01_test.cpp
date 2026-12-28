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

/** @file Drives Account activation through original session, Assignment, runtime and Provider boundaries. */

#include <gtest/gtest.h>
#include <atomic>
#include <functional>
#include <optional>
#include <thread>
#include <utility>
#include <vector>
#include "../account/compatibility/account_test_driver.h"
#include "../../shared/behavior_trace.h"
#include "account/activation/activate_sim_use_case.h"
#include "device/resource/activation_capacity_admission.h"
#include "telephony_errors.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
constexpr SimRuntimeEpoch EPOCH {5, 9};
constexpr SimActivationErrors ERRORS {TELEPHONY_ERR_LOCAL_PTR_NULL, TELEPHONY_ERR_NO_SIM_CARD,
    TELEPHONY_ERR_ARGUMENT_INVALID, TELEPHONY_ERR_RIL_CMD_FAIL, TELEPHONY_ERR_DATABASE_WRITE_FAIL,
    TELEPHONY_ERR_ARRAY_OUT_OF_BOUNDS, TELEPHONY_ERR_FAIL};

/** @brief Records actual active patches independently of the cache and controls the original call outcome. */
class FakeActivationStore final : public FakeAccountTable {
public:
    /** @brief Seeds the first Provider key for sparse and dense scenarios. @param[in] first First valid ID. */
    explicit FakeActivationStore(int first) : FakeAccountTable(first) {}

    /** @brief Samples both views inside the Provider call. @see SimAccountStore::WriteActiveProjection */
    SimAccountStoreWriteResult WriteActiveProjection(const SimAccountActivePatch &patch) override
    {
        simPatches_.push_back(patch);
        simOnWrite_(patch);
        if (simWrite_.simWriteConfirmed_) {
            simStoredActive_ = patch.simActive_;
        }
        return simWrite_;
    }

    /** @brief Can model a completed historical reload that no longer contains the original row.
     * @see SimAccountStore::LoadAccounts
     */
    SimAccountLoadResult LoadAccounts(const SimAccountLoadRequest &request) override
    {
        auto result = FakeAccountTable::LoadAccounts(request);
        if (request.simView_ == SimAccountReadView::Historical && simEmptyHistory_) {
            result.simRows_.clear();
        }
        return result;
    }

    bool simEmptyHistory_ {false};
    std::function<void(const SimAccountActivePatch &)> simOnWrite_;
    std::vector<SimAccountActivePatch> simPatches_;
    SimAccountStoreWriteResult simWrite_ {1, true, true};
    bool simStoredActive_ {true};
};

/**
 * @brief Records external effects from a single real Account owner.
 *
 * The driver owns the graph until all test threads join. Runtime dispatch records
 * the actual command before any optional inline callback is allowed to run.
 */
struct RecordingActivationPorts final : SimActivationAssignmentPort, SimActivationRuntimePort,
    SimActivationHookPort, SimLegacyIntCompletionPort {
    /** @brief Assembles sparse endpoints with an independent configured count.
     * @param[in] first First subscription allocated by the Provider.
     * @param[in] domain Original slot routing domain, absent when assembly supplied no route.
     */
    explicit RecordingActivationPorts(int first = 1,
        std::optional<SimRadioDomainId> domain = SimRadioDomainId {"radio"})
        : simCatalog_({{{0}, SimEndpointKind::Physical, 4, domain, SimVisibilityClass::Ordinary, false},
            {{17}, SimEndpointKind::EuiccCapable, 7, SimRadioDomainId {"radio"}, SimVisibilityClass::Ordinary, false}},
            {6, 2, 2, 2, 1}), simStore_(first)
    {
        EXPECT_TRUE(simTopology_.AcceptSlotAssembly({0}, true));
        EXPECT_TRUE(simTopology_.AcceptSlotAssembly({17}, true));
        // All callbacks borrow this fixture and are synchronous with the respective port call.
        simStore_.simOnWrite_ = [this](const auto &patch) {
            simEvents_ += "write ";
            simTrace_ += "W" + std::to_string(patch.simActive_) + Snapshot();
            if (simDuringStore_) {
                simDuringStore_();
            }
        };
    }

    /**
     * @brief Publishes verified discovery with independently selectable Historical presence.
     * @param[in] slot Sparse catalog position.
     * @param[in] hasHistory Whether both caches exist.
     * @param[in] generation New session generation and test card discriminator.
     * @return Issued subscription.
     */
    SimSubscriptionId Insert(int slot = 0, bool hasHistory = true, uint64_t generation = 1)
    {
        const auto card = "card-" + std::to_string(slot) + "-" + std::to_string(generation);
        const auto id = simStore_.Seed(card, {slot});
        SimAccountProjection current;
        current.simActive_ = true;
        current.simLegacyPosition_ = SimSlotId {slot};
        const auto history = hasHistory ? std::make_optional(current) : std::nullopt;
        EXPECT_TRUE(simTopology_.AcceptStoredDiscovery(Discovery(slot, generation, card),
            {id, card, 1, current, history}, Stored(id)));
        return id;
    }

    /** @brief Reads Current, Historical and progress at the exact port call.
     * @return One digit per fact, with a dash for missing Historical.
     */
    std::string Snapshot() const
    {
        const auto current = simTopology_.ReadAccountAtSlot({simSlot_});
        if (!current) {
            return "absent";
        }
        const auto history = simTopology_.ReadAccount(current->simSubscription_, SimAccountReadView::Historical);
        return std::to_string(current->simActiveProjection_) +
            (history ? std::to_string(history->simActiveProjection_) : "-") +
            std::to_string(simTopology_.ReadLegacyActivationProgress(simSlot_));
    }

    /** @brief Records visible progress before conflict admission. @see SimActivationAssignmentPort */
    SimLegacyActivationWaitResult WaitForLegacyPrimaryBeforeActivation(SimSlotId slot) override
    {
        EXPECT_TRUE(simTopology_.ReadLegacyActivationProgress(slot));
        simEvents_ += "wait ";
        return simWait_;
    }

    /** @brief Issues a lease only under the controlled Host policy. @see SimActivationAssignmentPort */
    std::optional<SimActivationConflictLease> AdmitActivationBeforeDevice(
        const SimActivationConflictRequest &request) override
    {
        simEvents_ += "admit ";
        if (!simAdmit_) {
            return std::nullopt;
        }
        simLease_ = {request.simStep_, request.simSentSession_, {"radio"}, 41};
        if (simOnAdmit_) {
            simOnAdmit_(simLease_);
        }
        return simLease_;
    }

    /** @brief Requires matching ownership and end proof. @see SimActivationAssignmentPort */
    bool ReleaseActivationConflict(const SimActivationConflictLease &lease,
        const SimActivationConflictEndEvidence &evidence) override
    {
        EXPECT_EQ(lease, simLease_);
        EXPECT_TRUE(MayReleaseActivationConflict(evidence));
        simReleaseEvidence_.push_back(evidence);
        if (!simReleaseAccepted_) {
            return false;
        }
        ++simReleases_;
        return true;
    }

    /** @brief Records unresolved original ownership. @see SimActivationAssignmentPort */
    bool TransferActivationConflictToReconciliation(const SimActivationConflictLease &lease,
        SimEffectKnowledge effect) override
    {
        EXPECT_EQ(lease, simLease_);
        simTransferEffects_.push_back(effect);
        ++simTransfers_;
        return simTransferAccepted_;
    }

    /** @brief Captures the entry preference before card validation. @see SimActivationAssignmentPort */
    void AcceptEntryPrimaryPreference(bool userSet) override
    {
        EXPECT_TRUE(userSet);
        simEvents_ += "preference ";
    }

    /** @brief Records only the activation recheck. @see SimActivationAssignmentPort */
    void RecheckPrimaryAfterAccountChange(const SimPrimaryRecheck &cause) override
    {
        EXPECT_EQ(cause.simChangedSlot_, simSlot_);
        EXPECT_TRUE(cause.simCausedByActivation_);
        simEvents_ += "primary ";
    }

    /** @brief Retains the original command for controlled delivery. @see SimActivationRuntimePort */
    void SetOrdinarySimActive(const SimActivationDeviceRequest &device) override
    {
        EXPECT_EQ(device.simStep_, simLease_.simOwner_);
        EXPECT_EQ(device.simSession_, simLease_.simSentSession_);
        simCommands_.push_back(device);
        simEvents_ += "device ";
        simTrace_ += std::string(1, 'R') + std::to_string(device.simEnable_) + Snapshot();
        if (simOnSend_) {
            simOnSend_(device);
        }
    }

    /** @brief Samples progress before the legacy clear. @see SimActivationHookPort */
    void ApplyLegacySubStateHook(SimSlotId slot, bool enable) override
    {
        EXPECT_EQ(slot, simSlot_);
        EXPECT_EQ(enable, simCommands_.back().simEnable_);
        simEvents_ += simTopology_.ReadLegacyActivationProgress(slot) ? "sub-busy " : "sub-idle ";
        if (simOnSubState_) {
            simOnSubState_();
        }
    }

    /** @brief Records Controller success before Manager publication. @see SimActivationHookPort */
    void ApplyLegacyActiveCompleteHook(SimSlotId slot, bool enable) override
    {
        EXPECT_EQ(slot, simSlot_);
        EXPECT_EQ(enable, simCommands_.back().simEnable_);
        simEvents_ += "hook ";
    }

    /** @brief Captures delivery to the original waiter. @see SimLegacyIntCompletionPort */
    void CompleteLegacyInt(const SimCompletionPlan &plan, int32_t result) override
    {
        EXPECT_FALSE(plan.simAccountNotificationOnWholeSuccess_);
        const auto *route = std::get_if<SimSynchronousCompletionRoute>(&plan.simRoute_);
        ASSERT_NE(route, nullptr);
        EXPECT_EQ(route->simWaiter_.simValue_, 73u);
        simResults_.push_back(result);
        simEvents_ += "return ";
    }

    /**
     * @brief Issues one activation at the ordinary entry or the internal force entry.
     * @param[in] enable Desired active state.
     * @param[in] kind Ordinary or force selection.
     * @return Actual Account operation ID.
     */
    SimRequestId Start(bool enable, SimActivationKind kind = SimActivationKind::Ordinary)
    {
        const SimActivateCommand command {{simSlot_}, enable, kind, kind == SimActivationKind::Ordinary,
            {SimSynchronousCompletionRoute {{73}}, true}};
        return kind == SimActivationKind::Force ? simUseCase_.StartForceActivation(command) :
            simUseCase_.StartOrdinaryActivation(command);
    }

    /** @brief Constructs evidence from the last actual request.
     * @param[in] effect Device outcome, independent of the caller code.
     * @param[in] code Legacy result at the runtime boundary.
     * @return Reply retaining the actual sent session and step.
     */
    SimActivationDeviceResult Reply(SimEffectKnowledge effect = SimEffectKnowledge::ConfirmedApplied,
        int32_t code = 0) const
    {
        const auto &sent = simCommands_.back();
        return {sent.simStep_, sent.simSession_, effect, code};
    }

    SimSlotId simSlot_ {0};
    SimSlotCatalog simCatalog_;
    FakeActivationStore simStore_;
    SimTopologyService simTopology_ {simCatalog_, simStore_, EPOCH};
    SimActivationPresence simPresence_ {true, false};
    SimLegacyActivationWaitResult simWait_ {false, false};
    bool simAdmit_ {true};
    // The fixture holds one device step at a time. Publish before delivery on either thread.
    std::atomic<bool> simEnded_ {true};
    bool simReleaseAccepted_ {true};
    bool simTransferAccepted_ {true};
    std::vector<SimActivationConflictEndEvidence> simReleaseEvidence_;
    std::vector<SimEffectKnowledge> simTransferEffects_;
    std::function<void(SimActivationConflictLease &)> simOnAdmit_;
    std::function<void()> simAfterEndSample_;
    SimActivationConflictLease simLease_ {};
    unsigned simReleases_ {0};
    unsigned simTransfers_ {0};
    std::string simTrace_;
    std::string simEvents_;
    std::vector<int32_t> simResults_;
    std::vector<SimActivationDeviceRequest> simCommands_;
    std::function<void()> simOnSubState_;
    std::function<void()> simDuringStore_;
    std::function<void(const SimActivationDeviceRequest &)> simOnSend_;
    // The use case is destroyed first. All borrowed ports and synchronous captures outlive it.
    SimActivateUseCase simUseCase_ {simTopology_, *this, *this, *this, *this, EPOCH,
        {simCatalog_, &simStore_, ERRORS, [this](SimSlotId) { return simPresence_; },
        [this](const auto &device) {
            EXPECT_EQ(device.simStep_, simLease_.simOwner_);
            EXPECT_EQ(device.simSession_, simLease_.simSentSession_);
            const bool ended = simEnded_.load(std::memory_order_acquire);
            if (simAfterEndSample_) {
                simAfterEndSample_();
            }
            return SimActivationEndSample {ended, std::cref(simEnded_)};
        },
        [this](SimSlotId) { simEvents_ += "fault "; },
        [this] { simEvents_ += "accounts "; },
        [this](SimSlotId slot, bool active) {
            EXPECT_EQ(slot, simSlot_);
            EXPECT_EQ(active, simCommands_.back().simEnable_);
            simEvents_ += "active ";
        }}};
};

// SIM_TEST_FLOW_BEGIN
// id: MigrationP31T01.ActivationEffects
// business: 账户激活 / 普通与强制路径逐步对照
// preconditions: 已绑定活动账户，起始无 Historical
// level: component_integration
// entry_type: direct_component
// production_entry: SimActivateUseCase::StartOrdinaryActivation
// production_source: account/activation/ordinary_activation.cpp
// call_chain: SimActivateUseCase::StartOrdinaryActivation ⇢ SimActivateUseCase::AcceptDeviceResult
// test_doubles: RecordingActivationPorts 记录冲突、发令、钩子和返回，FakeActivationStore 记录 Provider 补丁
// assertions: 真实设备端口参数、缓存、进度、写库与返回五行相同
// breakpoints: account/activation/ordinary_activation.cpp#SimActivateUseCase::StartOrdinaryActivation | account/activation/ordinary_activation.cpp#SimActivateUseCase::AcceptDeviceResult
// coverage_boundary: Account Host 端口，未接真实设备、Provider 或厂商库
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP31T01, ActivationEffects)
{
    RecordingActivationPorts ports;
    constexpr bool withoutHistory = false;
    const auto subscription = ports.Insert(0, withoutHistory);
    SimGuard::BehaviorTrace trace(SimGuard::BehaviorSide::Target);
    auto run = [&](const std::string &id, const std::string &input, int code, const std::string &order) {
        ports.simTrace_.clear();
        const auto count = ports.simCommands_.size();
        const auto mode = input.find("force") == std::string::npos ?
            SimActivationKind::Ordinary : SimActivationKind::Force;
        const auto request = ports.Start(input.find("on") != std::string::npos, mode);
        ASSERT_EQ(ports.simCommands_.size(), count + 1);
        EXPECT_EQ(ports.simCommands_.back().simStep_.simRequest_, request);
        const bool radioError = input.find("ril-fails") != std::string::npos;
        ports.simUseCase_.AcceptDeviceResult(radioError ?
            ports.Reply(SimEffectKnowledge::ConfirmedNotApplied, TELEPHONY_ERR_RIL_CMD_FAIL) : ports.Reply());
        ASSERT_EQ(ports.simResults_.size(), count + 1);
        const auto actual = std::to_string(ports.simResults_.back()) + " " + ports.simTrace_ + "E" +
            ports.Snapshot() + std::to_string(ports.simStore_.simStoredActive_);
        trace.Check("SetActiveSim", id, input, std::to_string(code) + " " + order, actual);
    };
    run("missing", "off no-history", TELEPHONY_ERR_ARRAY_OUT_OF_BOUNDS, "R01-1E0-01");
    ASSERT_TRUE(ports.simTopology_.ReloadAccounts(SimAccountReadView::Historical).simLegacyReturn_);
    run("ordinary", "off restored", TELEPHONY_ERR_SUCCESS, "R0011W0000E0000");
    run("force", "force on", TELEPHONY_ERR_SUCCESS, "R1001E0000");
    ports.simStore_.simWrite_ = {-1, false, true};
    run("provider", "on update-fails", TELEPHONY_ERR_DATABASE_WRITE_FAIL, "R1001W1110E1100");
    run("radio", "off ril-fails", TELEPHONY_ERR_RIL_CMD_FAIL, "R0111E1100");
    trace.Publish(0, 8725745175127775817ULL);
    ASSERT_EQ(ports.simStore_.simPatches_.size(), 2u);
    EXPECT_EQ(ports.simStore_.simPatches_.front().simSubscription_, subscription);
    EXPECT_EQ(ports.simStore_.simPatches_.back().simSubscription_, subscription);
    EXPECT_EQ(ports.simReleases_, 5u);
    EXPECT_TRUE(ports.simUseCase_.StopAndDrain());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP31T01.SparseIdentityAndHooks
// business: 账户激活 / 身份恢复、稀疏邻槽和钩子顺序
// preconditions: 两个非连续槽，目标初始有卡未读，恢复后订阅从 101 起
// level: component_integration
// entry_type: direct_component
// production_entry: SimActivateUseCase::StartOrdinaryActivation
// production_source: account/activation/ordinary_activation.cpp
// call_chain: SimActivateUseCase::StartOrdinaryActivation ⇢ SimActivateUseCase::AcceptDeviceResult
// test_doubles: RecordingActivationPorts 记录冲突、发令、钩子和返回，FakeActivationStore 记录 Provider 补丁
// assertions: 无卡和未读错误分流，恢复后只更新原订阅，force 无额外写入
// breakpoints: account/activation/ordinary_activation.cpp#SimActivateUseCase::StartOrdinaryActivation | account/activation/ordinary_activation.cpp#SimActivateUseCase::AcceptDeviceResult
// coverage_boundary: Account Host 端口，未接真实设备、Provider 或厂商库
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP31T01, SparseIdentityAndHooks)
{
    RecordingActivationPorts ports(101);
    const auto neighbor = ports.Insert();
    ports.simSlot_ = {17};
    ports.simPresence_ = {false, false};
    ports.Start(false);
    ports.simPresence_ = {true, false};
    ports.Start(false);
    ports.simPresence_ = {false, true};
    ports.Start(false);
    EXPECT_EQ(ports.simResults_, (std::vector<int32_t> {ERRORS.simNoCard_, ERRORS.simInvalidArgument_,
        ERRORS.simInvalidArgument_}));
    EXPECT_TRUE(ports.simCommands_.empty());
    const auto target = ports.Insert(17);
    EXPECT_EQ(target.simLegacySimId_, 102);
    const auto before = ports.simTopology_.ReadAccount(target)->simFields_.simActive_;
    const auto other = ports.simTopology_.ReadAccount(neighbor)->simFields_.simActive_;
    ports.simEvents_.clear();
    ports.Start(false);
    ASSERT_EQ(ports.simCommands_.size(), 1u);
    EXPECT_EQ(ports.simCommands_.front().simSession_.simApplication_.simSlot_, ports.simSlot_);
    ports.simUseCase_.AcceptDeviceResult(ports.Reply());
    EXPECT_EQ(ports.simEvents_,
        "preference wait admit device sub-busy write sub-idle primary hook accounts active return ");
    ASSERT_EQ(ports.simStore_.simPatches_.size(), 1u);
    EXPECT_EQ(ports.simStore_.simPatches_[0].simSubscription_, target);
    EXPECT_FALSE(ports.simStore_.simPatches_[0].simActive_);
    EXPECT_EQ(ports.Snapshot(), "000");
    const auto history = SimAccountReadView::Historical;
    const auto revision = ports.simTopology_.ReadAccount(target, history)->simFields_.simActive_;
    ports.simEvents_.clear();
    ports.Start(true, SimActivationKind::Force);
    ASSERT_EQ(ports.simCommands_.size(), 2u);
    ports.simUseCase_.AcceptDeviceResult(ports.Reply());
    EXPECT_EQ(ports.simEvents_, "wait admit device sub-busy hook return ");
    EXPECT_EQ(ports.Snapshot(), "000");
    EXPECT_EQ(ports.simStore_.simPatches_.size(), 1u);
    EXPECT_EQ(ports.simTopology_.ReadAccount(target)->simFields_.simActive_, before + 2);
    EXPECT_EQ(ports.simTopology_.ReadAccount(target, history)->simFields_.simActive_, revision);
    EXPECT_EQ(ports.simTopology_.ReadAccount(neighbor)->simFields_.simActive_, other);
    EXPECT_TRUE(ports.simTopology_.ReadAccount(neighbor, history)->simActiveProjection_);
    EXPECT_TRUE(ports.simUseCase_.StopAndDrain());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP31T01.RejectsConflict
// business: 账户激活 / 主卡等待和独立冲突资格
// preconditions: 先有主卡冲突，再注入超时、拒绝和真实 Assignment 服务
// level: component_integration
// entry_type: direct_component
// production_entry: SimActivateUseCase::StartOrdinaryActivation
// production_source: account/activation/ordinary_activation.cpp
// call_chain: SimActivateUseCase::StartOrdinaryActivation ⇢ SimActivateUseCase::Dispatch
// test_doubles: RecordingActivationPorts 记录冲突、发令、钩子和返回，FakeActivationStore 记录 Provider 补丁
// assertions: 等待不能替代租约，拒绝时清进度且不发设备命令
// breakpoints: account/activation/ordinary_activation.cpp#SimActivateUseCase::StartOrdinaryActivation | account/activation/ordinary_activation.cpp#SimActivateUseCase::Dispatch
// coverage_boundary: Account Host 端口，未接真实设备、Provider 或厂商库
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP31T01, RejectsConflict)
{
    RecordingActivationPorts ports;
    ports.Insert();
    ports.simWait_ = {true, true};
    ports.Start(false);
    EXPECT_EQ(ports.simEvents_, "preference wait return ");
    ports.simWait_ = {false, true};
    ports.simAdmit_ = false;
    ports.Start(false);
    EXPECT_EQ(ports.Snapshot(), "110");
    FakeAssignmentParameterPort parameters;
    SimAssignmentStoreAdapter store(parameters);
    RecordingRadioExecutionPort radio;
    RecordingAssignmentOutputPort output;
    SimAssignmentService assignment(ports.simCatalog_, store, radio, output, ports.simTopology_, ports, EPOCH,
        SimAssignmentService::SimPrimarySwitchScope::ExistingBranches);
    SimActivateUseCase entry(ports.simTopology_, assignment, ports, ports, ports, EPOCH,
        {ports.simCatalog_, &ports.simStore_, ERRORS, [](SimSlotId) { return SimActivationPresence {true, false}; },
        [&ports](const auto &) { return SimActivationEndSample {true, std::cref(ports.simEnded_)}; }, {}, {}, {}});
    entry.StartOrdinaryActivation({{{0}}, false, SimActivationKind::Ordinary, false,
        {SimSynchronousCompletionRoute {{73}}, false}});
    EXPECT_TRUE(entry.StopAndDrain());
    EXPECT_EQ(ports.simResults_, std::vector<int32_t>(3, ERRORS.simRefused_));
    EXPECT_TRUE(ports.simCommands_.empty());
    EXPECT_EQ(ports.Snapshot(), "110");
    ports.simAdmit_ = true;
    ports.Start(false);
    ASSERT_EQ(ports.simCommands_.size(), 1u);
    ports.simUseCase_.AcceptDeviceResult(ports.Reply(SimEffectKnowledge::Rejected, ERRORS.simRadioFailure_));
    EXPECT_EQ(ports.simResults_.back(), ERRORS.simRadioFailure_);
    EXPECT_TRUE(ports.simStore_.simPatches_.empty());
    EXPECT_EQ(ports.simReleases_, 1u);
    EXPECT_TRUE(ports.simUseCase_.StopAndDrain());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP31T01.LateAndForeignResults
// business: 账户激活 / 晚回与原票核对
// preconditions: 设备超时，原会话未结束
// level: component_integration
// entry_type: direct_component
// production_entry: SimActivateUseCase::AcceptDeviceResult
// production_source: account/activation/ordinary_activation.cpp
// call_chain: SimActivateUseCase::AcceptDeviceResult ⇢ SimActivateUseCase::StopAndDrain
// test_doubles: RecordingActivationPorts 记录冲突、发令、钩子和返回，FakeActivationStore 记录 Provider 补丁
// assertions: 拒绝伪回执和重入，晚回只结算原租约
// breakpoints: account/activation/ordinary_activation.cpp#SimActivateUseCase::AcceptDeviceResult | account/activation/ordinary_activation.cpp#SimActivateUseCase::StopAndDrain
// coverage_boundary: Account Host 端口，未接真实设备、Provider 或厂商库
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP31T01, LateAndForeignResults)
{
    RecordingActivationPorts ports;
    ports.Insert();
    ports.Start(false);
    ASSERT_EQ(ports.simCommands_.size(), 1u);
    const auto applied = ports.Reply();
    auto foreign = applied;
    ++foreign.simStep_.simAttempt_;
    ports.simUseCase_.AcceptDeviceResult(foreign);
    foreign = applied;
    ++foreign.simSentSession_.simSessionGeneration_;
    ports.simUseCase_.AcceptDeviceResult(foreign);
    foreign = applied;
    foreign.simStep_.simRequest_.simEpoch_ = {5, 8};
    ports.simUseCase_.AcceptDeviceResult(foreign);
    EXPECT_TRUE(ports.simResults_.empty());
    EXPECT_EQ(ports.Snapshot(), "111");
    ports.simEnded_ = false;
    ports.simUseCase_.AcceptDeviceResult(ports.Reply(SimEffectKnowledge::Unknown));
    EXPECT_EQ(ports.simEvents_, "preference wait admit device fault return ");
    EXPECT_EQ(ports.Snapshot(), "110");
    EXPECT_EQ(ports.simTransfers_, 1u);
    ports.Start(false);
    EXPECT_EQ(ports.simCommands_.size(), 1u);
    EXPECT_FALSE(ports.simUseCase_.StopAndDrain());
    ports.simUseCase_.AcceptDeviceResult(applied);
    EXPECT_EQ(ports.simReleases_, 0u);
    ports.simEnded_ = true;
    ports.simUseCase_.AcceptDeviceResult(ports.Reply(SimEffectKnowledge::ConfirmedNotApplied));
    EXPECT_FALSE(ports.simUseCase_.StopAndDrain());
    ports.simUseCase_.AcceptDeviceResult(applied);
    ports.simUseCase_.AcceptDeviceResult(applied);
    ports.Start(true);
    EXPECT_EQ(ports.simReleases_, 1u);
    EXPECT_EQ(ports.simTransfers_, 1u);
    EXPECT_TRUE(ports.simStore_.simPatches_.empty());
    EXPECT_EQ(ports.simResults_, (std::vector<int32_t> {ERRORS.simRadioFailure_, ERRORS.simRefused_,
        ERRORS.simUnavailable_}));
    EXPECT_TRUE(ports.simUseCase_.StopAndDrain());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP31T01.StoreEndAndReentry
// business: 账户激活 / 写库未结束及重入
// preconditions: 写库过程中进度已清，Provider 未证明调用已结束
// level: component_integration
// entry_type: direct_component
// production_entry: SimActivateUseCase::AcceptDeviceResult
// production_source: account/activation/ordinary_activation.cpp
// call_chain: SimActivateUseCase::AcceptDeviceResult ⇢ SimActivateUseCase::ConfirmStoreEnd
// test_doubles: RecordingActivationPorts 记录冲突、发令、钩子和返回，FakeActivationStore 记录 Provider 补丁
// assertions: 同一订阅拒绝重入，原票单次写入，原订阅和原步骤均匹配才允许排空
// breakpoints: account/activation/ordinary_activation.cpp#SimActivateUseCase::AcceptDeviceResult | account/activation/ordinary_activation.cpp#SimActivateUseCase::ConfirmStoreEnd
// coverage_boundary: Account Host 端口，未接真实设备、Provider 或厂商库
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP31T01, StoreEndAndReentry)
{
    RecordingActivationPorts ports;
    const auto id = ports.Insert();
    ports.simStore_.simWrite_ = {-1, false, false};
    ports.simDuringStore_ = [&ports] {
        EXPECT_EQ(ports.Snapshot(), "000");
        ports.Start(true, SimActivationKind::Force);
    };
    ports.Start(false);
    ASSERT_EQ(ports.simCommands_.size(), 1u);
    const auto result = ports.Reply();
    ports.simUseCase_.AcceptDeviceResult(result);
    ports.simUseCase_.AcceptDeviceResult(result);
    EXPECT_EQ(ports.simResults_, (std::vector<int32_t> {ERRORS.simRefused_, ERRORS.simDatabaseFailure_}));
    EXPECT_EQ(ports.simEvents_, "preference wait admit device sub-busy write return return ");
    EXPECT_EQ(ports.simReleases_, 1u);
    EXPECT_EQ(ports.simStore_.simPatches_.size(), 1u);
    EXPECT_FALSE(ports.simUseCase_.StopAndDrain());
    auto step = result.simStep_;
    ++step.simStep_;
    EXPECT_FALSE(ports.simUseCase_.ConfirmStoreEnd(step, id));
    EXPECT_FALSE(ports.simUseCase_.ConfirmStoreEnd(result.simStep_, {id.simLegacySimId_ + 1}));
    EXPECT_TRUE(ports.simUseCase_.ConfirmStoreEnd(result.simStep_, id));
    EXPECT_FALSE(ports.simUseCase_.ConfirmStoreEnd(result.simStep_, id));
    EXPECT_TRUE(ports.simUseCase_.StopAndDrain());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP31T01.ReplacementBeforeWrite
// business: 账户激活 / 回执及钩子期间换卡
// preconditions: 分别在发令后、钩子中换入同槽新代
// level: component_integration
// entry_type: direct_component
// production_entry: SimActivateUseCase::StartOrdinaryActivation
// production_source: account/activation/ordinary_activation.cpp
// call_chain: SimActivateUseCase::StartOrdinaryActivation ⇢ SimActivateUseCase::AcceptDeviceResult
// test_doubles: RecordingActivationPorts 记录冲突、发令、钩子和返回，FakeActivationStore 记录 Provider 补丁
// assertions: 旧请求不触及新卡，清原进度，不写库、不复查和通知
// breakpoints: account/activation/ordinary_activation.cpp#SimActivateUseCase::StartOrdinaryActivation | account/activation/ordinary_activation.cpp#SimActivateUseCase::AcceptDeviceResult
// coverage_boundary: Account Host 端口，未接真实设备、Provider 或厂商库
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP31T01, ReplacementBeforeWrite)
{
    for (bool duringHook : {false, true}) {
        RecordingActivationPorts ports;
        const auto original = ports.Insert();
        const auto replace = [&ports, original] {
            const auto binding = ports.simTopology_.FindBinding(ports.simSlot_);
            ASSERT_TRUE(binding);
            ports.simTopology_.AcceptCardRemoval(*binding);
            EXPECT_FALSE(ports.Insert(0, true, 2) == original);
        };
        ports.Start(false);
        ASSERT_EQ(ports.simCommands_.size(), 1u);
        if (duringHook) {
            ports.simOnSubState_ = replace;
        } else {
            replace();
        }
        ports.simUseCase_.AcceptDeviceResult(ports.Reply());
        EXPECT_EQ(ports.Snapshot(), "110");
        EXPECT_EQ(ports.simEvents_, duringHook ? "preference wait admit device sub-busy return " :
            "preference wait admit device return ");
        EXPECT_EQ(ports.simResults_, std::vector<int32_t> {ERRORS.simRefused_});
        EXPECT_TRUE(ports.simStore_.simPatches_.empty());
        EXPECT_TRUE(ports.simUseCase_.StopAndDrain());
    }
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP31T01.ProtectedHistoryDuringWrite
// business: 账户激活 / 库写入期间的重载保护
// preconditions: 写库时收到无覆盖证据的空 Historical 重载
// level: component_integration
// entry_type: direct_component
// production_entry: SimActivateUseCase::AcceptDeviceResult
// production_source: account/activation/ordinary_activation.cpp
// call_chain: SimActivateUseCase::AcceptDeviceResult ⇢ SimActivateUseCase::Project
// test_doubles: RecordingActivationPorts 记录冲突、发令、钩子和返回，FakeActivationStore 记录 Provider 补丁
// assertions: 保护新改的历史行，不让无覆盖证据的空重载删除它，两轮顺序不变
// breakpoints: account/activation/ordinary_activation.cpp#SimActivateUseCase::AcceptDeviceResult | account/activation/ordinary_activation.cpp#SimActivateUseCase::Project
// coverage_boundary: Account Host 端口，未接真实设备、Provider 或厂商库
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP31T01, ProtectedHistoryDuringWrite)
{
    RecordingActivationPorts ports;
    ports.Insert();
    ports.simDuringStore_ = [&ports] {
        ports.simStore_.simEmptyHistory_ = true;
        const auto loaded = ports.simTopology_.ReloadAccounts(SimAccountReadView::Historical);
        EXPECT_TRUE(loaded.simLegacyReturn_);
        EXPECT_TRUE(loaded.simAccounts_.simAcceptedAttempt_);
        EXPECT_GT(loaded.simAccounts_.simConflictedFields_, 0u);
        EXPECT_EQ(ports.Snapshot(), "000");
    };
    ports.Start(false);
    ASSERT_EQ(ports.simCommands_.size(), 1u);
    ports.simUseCase_.AcceptDeviceResult(ports.Reply());
    EXPECT_EQ(ports.Snapshot(), "000");
    EXPECT_EQ(ports.simResults_, std::vector<int32_t> {0});
    EXPECT_EQ(ports.simEvents_,
        "preference wait admit device sub-busy write sub-idle primary hook accounts active return ");
    EXPECT_EQ(ports.simStore_.simPatches_.size(), 1u);
    EXPECT_FALSE(ports.simStore_.simStoredActive_);
    EXPECT_TRUE(ports.simUseCase_.StopAndDrain());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP31T01.DuplicateDelivery
// business: 账户激活 / 并发回执与后继请求
// preconditions: 两个线程提交相同设备成功，随后新请求收到前一回执
// level: component_integration
// entry_type: direct_component
// production_entry: SimActivateUseCase::StartOrdinaryActivation
// production_source: account/activation/ordinary_activation.cpp
// call_chain: SimActivateUseCase::StartOrdinaryActivation ⇢ SimActivateUseCase::AcceptDeviceResult
// test_doubles: RecordingActivationPorts 记录冲突、发令、钩子和返回，FakeActivationStore 记录 Provider 补丁
// assertions: 只首个回执写入和通知，旧代不清后继进度，库返回零且确证成功时按成功处理
// breakpoints: account/activation/ordinary_activation.cpp#SimActivateUseCase::StartOrdinaryActivation | account/activation/ordinary_activation.cpp#SimActivateUseCase::AcceptDeviceResult
// coverage_boundary: Account Host 端口，未接真实设备、Provider 或厂商库
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP31T01, DuplicateDelivery)
{
    RecordingActivationPorts ports;
    ports.Insert();
    ports.Start(false);
    ASSERT_EQ(ports.simCommands_.size(), 1u);
    const auto result = ports.Reply();
    // Both threads borrow the owner and immutable reply only until joined below.
    const auto deliver = [&ports, &result] {
        ports.simTopology_.ReadLegacyActivationProgress(ports.simSlot_);
        ports.simUseCase_.AcceptDeviceResult(result);
    };
    std::thread first(deliver);
    std::thread second(deliver);
    first.join();
    second.join();
    EXPECT_EQ(ports.simResults_, std::vector<int32_t> {0});
    EXPECT_EQ(ports.simStore_.simPatches_.size(), 1u);
    ports.simStore_.simWrite_ = {0, true, true};
    ports.Start(true);
    ASSERT_EQ(ports.simCommands_.size(), 2u);
    ports.simUseCase_.AcceptDeviceResult(result);
    EXPECT_EQ(ports.Snapshot(), "001");
    ports.simUseCase_.AcceptDeviceResult(ports.Reply());
    EXPECT_EQ(ports.simResults_, std::vector<int32_t>(2, 0));
    EXPECT_EQ(ports.Snapshot(), "110");
    EXPECT_EQ(ports.simStore_.simPatches_.size(), 2u);
    EXPECT_EQ(ports.simReleases_, 2u);
    EXPECT_TRUE(ports.simUseCase_.StopAndDrain());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP31T01.InlineFailureAndDrain
// business: 账户激活 / 内联回执及停机
// preconditions: 设备已应用但原调用报错且步骤尚未结束
// level: component_integration
// entry_type: direct_component
// production_entry: SimActivateUseCase::AcceptDeviceResult
// production_source: account/activation/ordinary_activation.cpp
// call_chain: SimActivateUseCase::AcceptDeviceResult ⇢ SimActivateUseCase::StopAndDrain
// test_doubles: RecordingActivationPorts 记录冲突、发令、钩子和返回，FakeActivationStore 记录 Provider 补丁
// assertions: 保留原错且不写入，发令栈退出和真实结束前不可排空
// breakpoints: account/activation/ordinary_activation.cpp#SimActivateUseCase::AcceptDeviceResult | account/activation/ordinary_activation.cpp#SimActivateUseCase::StopAndDrain
// coverage_boundary: Account Host 端口，未接真实设备、Provider 或厂商库
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP31T01, InlineFailureAndDrain)
{
    RecordingActivationPorts ports;
    ports.Insert();
    ports.simEnded_ = false;
    ports.simOnSend_ = [&ports](const auto &) {
        const auto reply = ports.Reply(SimEffectKnowledge::ConfirmedApplied, ERRORS.simRadioFailure_);
        ports.simUseCase_.AcceptDeviceResult(reply);
        EXPECT_EQ(ports.simTransfers_, 1u);
        EXPECT_FALSE(ports.simUseCase_.StopAndDrain());
        ports.simEnded_ = true;
        ports.simUseCase_.AcceptDeviceResult(reply);
        EXPECT_EQ(ports.simReleases_, 1u);
        EXPECT_FALSE(ports.simUseCase_.StopAndDrain());
    };
    ports.Start(false, SimActivationKind::Force);
    EXPECT_EQ(ports.simEvents_, "wait admit device fault return ");
    EXPECT_EQ(ports.simResults_, std::vector<int32_t> {ERRORS.simRadioFailure_});
    EXPECT_EQ(ports.Snapshot(), "110");
    EXPECT_TRUE(ports.simStore_.simPatches_.empty());
    EXPECT_TRUE(ports.simUseCase_.StopAndDrain());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP31T01.RuntimeCapacityContract
// business: 账户激活 / 运行时端口的容量责任
// preconditions: 单份设备容量，force 命令超时后收到已应用证据
// level: component_integration
// entry_type: direct_component
// production_entry: SimActivateUseCase::StartForceActivation
// production_source: account/activation/ordinary_activation.cpp
// call_chain: SimActivateUseCase::StartForceActivation ⇢ SimActivateUseCase::AcceptDeviceResult
// test_doubles: RecordingActivationPorts 记录冲突、发令、钩子和返回，FakeActivationStore 记录 Provider 补丁
// assertions: 发令前准入，效果未知占用不释放，晚回恢复后设备已占用但账户没有补写
// breakpoints: account/activation/ordinary_activation.cpp#SimActivateUseCase::StartForceActivation | account/activation/ordinary_activation.cpp#SimActivateUseCase::AcceptDeviceResult
// coverage_boundary: Account Host 端口，未接真实设备、Provider 或厂商库
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP31T01, RuntimeCapacityContract)
{
    RecordingActivationPorts ports;
    ports.Insert();
    ports.Start(false);
    ASSERT_EQ(ports.simCommands_.size(), 1u);
    ports.simUseCase_.AcceptDeviceResult(ports.Reply());
    SimResourceBarrier barrier {EPOCH};
    SimActivationCapability capability {};
    capability.simPools_.push_back({{"active"}, SimActivationPoolKind::ACTIVE_SUBSCRIPTIONS, 1});
    capability.simEndpoints_.push_back({{0}, {{"active"}}, false});
    capability.simEndpoints_.push_back({{17}, {{"active"}}, false});
    SimActivationCapacityAdmission admission(barrier, ports.simCatalog_, capability);
    ASSERT_TRUE(admission.RegisterCapability());
    ASSERT_TRUE(admission.AcceptInitialOccupancy({EPOCH, true, {}}));
    // Simulate the runtime port only. Account has no access to capacity or settlement tokens.
    ports.simOnSend_ = [&](const auto &device) {
        const auto step = device.simStep_;
        const SimActivationCandidate candidate {device.simSession_.simApplication_.simSlot_, std::nullopt};
        const auto lease = admission.Admit(candidate, step).simLease_;
        ASSERT_TRUE(lease);
        ASSERT_TRUE(barrier.MarkCapacitySent(*lease));
        EXPECT_EQ(barrier.SettleCapacity(*lease, {step, SimEffectKnowledge::Unknown, false}),
            SimCapacitySettlement::UNRESOLVED);
        ports.simEnded_ = false;
        ports.simUseCase_.AcceptDeviceResult(ports.Reply(SimEffectKnowledge::Unknown));
        EXPECT_TRUE(admission.HasUnsettledAdmissions());
        EXPECT_EQ(admission.Evaluate(candidate).simReason_, SimActivationAdmissionReason::ALREADY_IN_FLIGHT);
        EXPECT_EQ(barrier.SettleCapacity(*lease, {step, SimEffectKnowledge::ConfirmedApplied, true}),
            SimCapacitySettlement::HELD);
        ports.simEnded_ = true;
        ports.simUseCase_.AcceptDeviceResult(ports.Reply());
        EXPECT_EQ(admission.Evaluate(candidate).simReason_, SimActivationAdmissionReason::ALREADY_ACTIVE);
        EXPECT_FALSE(admission.HasUnsettledAdmissions());
    };
    ports.Start(true, SimActivationKind::Force);
    EXPECT_EQ(ports.simResults_, (std::vector<int32_t> {0, ERRORS.simRadioFailure_}));
    EXPECT_EQ(ports.simStore_.simPatches_.size(), 1u);
    EXPECT_EQ(ports.Snapshot(), "000");
    EXPECT_TRUE(ports.simUseCase_.StopAndDrain());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP31T01.MissingStoreAfterProjection
// business: 账户激活 / 无数据库 Helper
// preconditions: 原卡在位且设备成功，数据库 Helper 缺失
// level: component_integration
// entry_type: direct_component
// production_entry: SimActivateUseCase::AcceptDeviceResult
// production_source: account/activation/ordinary_activation.cpp
// call_chain: SimActivateUseCase::AcceptDeviceResult ⇢ SimActivateUseCase::PersistActive
// test_doubles: RecordingActivationPorts 记录冲突、发令、钩子和返回，FakeActivationStore 记录 Provider 补丁
// assertions: 首次投影和子状态保留，普通请求报空指针，force 无需数据库
// breakpoints: account/activation/ordinary_activation.cpp#SimActivateUseCase::AcceptDeviceResult | account/activation/ordinary_activation.cpp#SimActivateUseCase::PersistActive
// coverage_boundary: Account Host 端口，未接真实设备、Provider 或厂商库
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP31T01, MissingStoreAfterProjection)
{
    RecordingActivationPorts ports;
    ports.Insert();
    SimActivateUseCase entry(ports.simTopology_, ports, ports, ports, ports, EPOCH,
        {ports.simCatalog_, nullptr, ERRORS, [](SimSlotId) { return SimActivationPresence {true, false}; },
        [&ports](const auto &) { return SimActivationEndSample {true, std::cref(ports.simEnded_)}; }, {}, {}, {}});
    const SimActivateCommand command {{{0}}, false, SimActivationKind::Ordinary, true,
        {SimSynchronousCompletionRoute {{73}}, true}};
    entry.StartOrdinaryActivation(command);
    ASSERT_EQ(ports.simCommands_.size(), 1u);
    entry.AcceptDeviceResult(ports.Reply());
    EXPECT_EQ(ports.simEvents_, "preference wait admit device sub-busy return ");
    EXPECT_EQ(ports.Snapshot(), "000");
    ports.simEvents_.clear();
    entry.StartForceActivation(command);
    ASSERT_EQ(ports.simCommands_.size(), 2u);
    entry.AcceptDeviceResult(ports.Reply());
    EXPECT_EQ(ports.simEvents_, "wait admit device sub-busy hook return ");
    EXPECT_EQ(ports.simResults_, (std::vector<int32_t> {ERRORS.simUnavailable_, 0}));
    EXPECT_TRUE(ports.simStore_.simPatches_.empty());
    EXPECT_TRUE(entry.StopAndDrain());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP31T01.IneligibleCommands
// business: 账户激活 / 非法槽、卫星和发送前拒绝
// preconditions: 目录含稀疏合法槽，设备拒绝未发送的合法原请求
// level: component_integration
// entry_type: direct_component
// production_entry: SimActivateUseCase::StartOrdinaryActivation
// production_source: account/activation/ordinary_activation.cpp
// call_chain: SimActivateUseCase::StartOrdinaryActivation ⇢ SimActivateUseCase::AcceptDeviceResult
// test_doubles: RecordingActivationPorts 记录冲突、发令、钩子和返回，FakeActivationStore 记录 Provider 补丁
// assertions: 普通非法槽均报空指针且仅公共预写偏好，内部 force 报无卡，未发送保留原返回，无额外写入和通知
// breakpoints: account/activation/ordinary_activation.cpp#SimActivateUseCase::StartOrdinaryActivation | account/activation/ordinary_activation.cpp#SimActivateUseCase::AcceptDeviceResult
// coverage_boundary: Account Host 端口，未接真实设备、Provider 或厂商库
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP31T01, IneligibleCommands)
{
    RecordingActivationPorts ports;
    ports.Insert();
    ports.simSlot_ = {4};
    const SimActivateCommand internal {{ports.simSlot_}, true, SimActivationKind::Ordinary, false,
        {SimSynchronousCompletionRoute {{73}}, true}};
    ports.simUseCase_.StartOrdinaryActivation(internal);
    EXPECT_EQ(ports.simResults_, std::vector<int32_t> {TELEPHONY_ERR_LOCAL_PTR_NULL});
    EXPECT_EQ(ports.simEvents_, "return ");
    EXPECT_TRUE(ports.simCommands_.empty());
    EXPECT_TRUE(ports.simStore_.simPatches_.empty());
    EXPECT_TRUE(ports.simReleaseEvidence_.empty());
    EXPECT_TRUE(ports.simTransferEffects_.empty());
    EXPECT_FALSE(ports.simTopology_.ReadLegacyActivationProgress(ports.simSlot_));
    ports.Start(true);
    ports.Start(true, SimActivationKind::Force);
    ports.simSlot_ = {0};
    ports.Start(true, SimActivationKind::Satellite);
    ports.Start(true, SimActivationKind::SatelliteForce);
    EXPECT_TRUE(ports.simCommands_.empty());
    ports.simEnded_ = false;
    ports.Start(false);
    ASSERT_EQ(ports.simCommands_.size(), 1u);
    ports.simUseCase_.AcceptDeviceResult(ports.Reply(SimEffectKnowledge::NotSent, ERRORS.simRefused_));
    EXPECT_EQ(ports.simResults_, (std::vector<int32_t> {ERRORS.simUnavailable_, ERRORS.simUnavailable_,
        ERRORS.simNoCard_, ERRORS.simInvalidArgument_, ERRORS.simInvalidArgument_, ERRORS.simRefused_}));
    EXPECT_EQ(ports.simEvents_, "return preference return return return return preference wait admit device return ");
    EXPECT_EQ(ports.simReleases_, 1u);
    EXPECT_EQ(ports.Snapshot(), "110");
    EXPECT_TRUE(ports.simStore_.simPatches_.empty());
    EXPECT_TRUE(ports.simUseCase_.StopAndDrain());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP31T01.SecondPassStaleHistory
// business: 账户激活 / 第二轮历史行版本变化
// preconditions: 在写库时，另一条已确认的更新改变同一历史行
// level: component_integration
// entry_type: direct_component
// production_entry: SimActivateUseCase::AcceptDeviceResult
// production_source: account/activation/ordinary_activation.cpp
// call_chain: SimActivateUseCase::AcceptDeviceResult ⇢ SimActivateUseCase::Project
// test_doubles: RecordingActivationPorts 记录冲突、发令、钩子和返回，FakeActivationStore 记录 Provider 补丁
// assertions: 不覆盖新历史值，保留 Provider 写入和第二次 Current 投影，停止复查和通知
// breakpoints: account/activation/ordinary_activation.cpp#SimActivateUseCase::AcceptDeviceResult | account/activation/ordinary_activation.cpp#SimActivateUseCase::Project
// coverage_boundary: Account Host 端口，未接真实设备、Provider 或厂商库
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP31T01, SecondPassStaleHistory)
{
    RecordingActivationPorts ports;
    const auto id = ports.Insert();
    const auto before = ports.simTopology_.ReadAccount(id)->simFields_.simActive_;
    ports.simDuringStore_ = [&ports, id] {
        const auto view = SimAccountReadView::Historical;
        const auto history = ports.simTopology_.ReadAccount(id, view);
        ASSERT_TRUE(history);
        EXPECT_EQ(ports.simTopology_.AcceptActivationProjection(id, view, history->simFields_.simActive_, true),
            SimAccountAcceptance::Accepted);
    };
    ports.Start(false);
    ASSERT_EQ(ports.simCommands_.size(), 1u);
    ports.simUseCase_.AcceptDeviceResult(ports.Reply());
    EXPECT_EQ(ports.Snapshot(), "010");
    EXPECT_EQ(ports.simResults_, std::vector<int32_t> {ERRORS.simRefused_});
    EXPECT_EQ(ports.simEvents_, "preference wait admit device sub-busy write return ");
    EXPECT_EQ(ports.simTopology_.ReadAccount(id)->simFields_.simActive_, before + 2);
    EXPECT_EQ(ports.simStore_.simPatches_.size(), 1u);
    EXPECT_FALSE(ports.simStore_.simStoredActive_);
    EXPECT_TRUE(ports.simUseCase_.StopAndDrain());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP31T01.ManagerNotificationPlan
// business: 账户激活 / CMI 和公共入口的成功通知
// preconditions: 同一 Manager 计划分别从公共和内部入口发起，逐次开关通知
// level: component_integration
// entry_type: direct_component
// production_entry: SimActivateUseCase::StartOrdinaryActivation
// production_source: account/activation/ordinary_activation.cpp
// call_chain: SimActivateUseCase::StartOrdinaryActivation ⇢ SimActivateUseCase::Complete
// test_doubles: RecordingActivationPorts 记录冲突、发令、钩子和返回，FakeActivationStore 记录 Provider 补丁
// assertions: 仅公共入口预写偏好，成功时依计划先通知账户再通知激活状态，原等待者只收到一次结果
// breakpoints: account/activation/ordinary_activation.cpp#SimActivateUseCase::StartOrdinaryActivation | account/activation/ordinary_activation.cpp#SimActivateUseCase::Complete
// coverage_boundary: Account Host 端口，未接真实设备、Provider 或厂商库
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP31T01, ManagerNotificationPlan)
{
    for (bool fromPublic : {false, true}) {
        for (bool notify : {false, true}) {
            RecordingActivationPorts ports;
            ports.Insert();
            const SimActivateCommand command {{ports.simSlot_}, false, SimActivationKind::Ordinary, fromPublic,
                {SimSynchronousCompletionRoute {{73}}, notify}};
            ports.simUseCase_.StartOrdinaryActivation(command);
            ASSERT_EQ(ports.simCommands_.size(), 1u);
            ports.simUseCase_.AcceptDeviceResult(ports.Reply());
            ports.simUseCase_.AcceptDeviceResult(ports.Reply());
            std::string expected = fromPublic ? "preference " : "";
            expected += "wait admit device sub-busy write sub-idle primary hook ";
            expected += notify ? "accounts active return " : "return ";
            EXPECT_EQ(ports.simEvents_, expected);
            EXPECT_EQ(ports.simResults_, std::vector<int32_t> {0});
            EXPECT_EQ(ports.simStore_.simPatches_.size(), 1u);
            EXPECT_TRUE(ports.simUseCase_.StopAndDrain());
        }
    }
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP31T01.MissingRadioDomain
// business: 账户激活 / 缺少设备冲突域
// preconditions: 目录存在目标槽和订阅但域缺失或为空
// level: component_integration
// entry_type: direct_component
// production_entry: SimActivateUseCase::StartOrdinaryActivation
// production_source: account/activation/ordinary_activation.cpp
// call_chain: SimActivateUseCase::StartOrdinaryActivation ⇢ SimActivateUseCase::Dispatch
// test_doubles: RecordingActivationPorts 记录冲突、发令、钩子和返回，FakeActivationStore 记录 Provider 补丁
// assertions: 申请前拒绝，不取得租约，不发设备指令，不滞留进度
// breakpoints: account/activation/ordinary_activation.cpp#SimActivateUseCase::StartOrdinaryActivation | account/activation/ordinary_activation.cpp#SimActivateUseCase::Dispatch
// coverage_boundary: Account Host 端口，未接真实设备、Provider 或厂商库
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP31T01, MissingRadioDomain)
{
    for (const auto &domain : std::vector<std::optional<SimRadioDomainId>> {std::nullopt, SimRadioDomainId {""}}) {
        RecordingActivationPorts ports(1, domain);
        ports.Insert();
        ports.Start(false);
        EXPECT_EQ(ports.simEvents_.find("admit "), std::string::npos);
        EXPECT_TRUE(ports.simCommands_.empty());
        EXPECT_TRUE(ports.simReleaseEvidence_.empty());
        EXPECT_TRUE(ports.simTransferEffects_.empty());
        EXPECT_EQ(ports.simResults_, std::vector<int32_t> {ERRORS.simRefused_});
        EXPECT_EQ(ports.Snapshot(), "110");
        EXPECT_TRUE(ports.simUseCase_.StopAndDrain());
    }
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP31T01.MalformedOwnedLease
// business: 账户激活 / 本步骤收到异常租约
// preconditions: Assignment 返回原步骤对应的错误域、零令牌或错误会话
// level: component_integration
// entry_type: direct_component
// production_entry: SimActivateUseCase::StartOrdinaryActivation
// production_source: account/activation/ordinary_activation.cpp
// call_chain: SimActivateUseCase::StartOrdinaryActivation ⇢ SimActivateUseCase::SettleConflict
// test_doubles: RecordingActivationPorts 记录冲突、发令、钩子和返回，FakeActivationStore 记录 Provider 补丁
// assertions: 原租约按确知未发结算一次，禁止发令和写库
// breakpoints: account/activation/ordinary_activation.cpp#SimActivateUseCase::StartOrdinaryActivation | account/activation/ordinary_activation.cpp#SimActivateUseCase::SettleConflict
// coverage_boundary: Account Host 端口，未接真实设备、Provider 或厂商库
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP31T01, MalformedOwnedLease)
{
    const std::vector<std::function<void(SimActivationConflictLease &)>> faults {
        [](auto &lease) { lease.simDomain_ = {"other"}; },
        [](auto &lease) { lease.simToken_ = 0; },
        [](auto &lease) { ++lease.simSentSession_.simSessionGeneration_; }};
    for (const auto &fault : faults) {
        RecordingActivationPorts ports;
        ports.Insert();
        ports.simOnAdmit_ = fault;
        ports.simEnded_ = false;
        ports.Start(false);
        EXPECT_EQ(ports.simEvents_, "preference wait admit return ");
        EXPECT_EQ(ports.simResults_, std::vector<int32_t> {ERRORS.simRefused_});
        EXPECT_TRUE(ports.simCommands_.empty());
        EXPECT_TRUE(ports.simStore_.simPatches_.empty());
        EXPECT_EQ(ports.Snapshot(), "110");
        ASSERT_EQ(ports.simReleaseEvidence_.size(), 1u);
        EXPECT_EQ(ports.simReleaseEvidence_[0].simEffect_, SimEffectKnowledge::NotSent);
        EXPECT_TRUE(ports.simReleaseEvidence_[0].simDeviceStepEnded_);
        EXPECT_EQ(ports.simReleases_, 1u);
        EXPECT_EQ(ports.simTransfers_, 0u);
        EXPECT_TRUE(ports.simUseCase_.StopAndDrain());
    }
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP31T01.UnsettledNotSentLease
// business: 账户激活 / 未发租约释放被拒
// preconditions: 原租约域不符且首次释放、转交均未获确认
// level: component_integration
// entry_type: direct_component
// production_entry: SimActivateUseCase::StartOrdinaryActivation
// production_source: account/activation/ordinary_activation.cpp
// call_chain: SimActivateUseCase::StartOrdinaryActivation ⇢ SimActivateUseCase::Finish
// test_doubles: RecordingActivationPorts 记录冲突、发令、钩子和返回，FakeActivationStore 记录 Provider 补丁
// assertions: 保持隔离并拒绝排空，异票无效，原票补证只结算租约
// breakpoints: account/activation/ordinary_activation.cpp#SimActivateUseCase::StartOrdinaryActivation | account/activation/ordinary_activation.cpp#SimActivateUseCase::Finish
// coverage_boundary: Account Host 端口，未接真实设备、Provider 或厂商库
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP31T01, UnsettledNotSentLease)
{
    RecordingActivationPorts ports;
    ports.Insert();
    ports.simOnAdmit_ = [](auto &lease) { lease.simDomain_ = {"unroutable"}; };
    ports.simReleaseAccepted_ = false;
    ports.simTransferAccepted_ = false;
    ports.Start(false);
    const auto held = ports.simLease_;
    EXPECT_EQ(ports.simTransferEffects_, std::vector<SimEffectKnowledge> {SimEffectKnowledge::NotSent});
    ports.Start(true, SimActivationKind::Force);
    EXPECT_EQ(ports.simEvents_, "preference wait admit return return ");
    EXPECT_FALSE(ports.simUseCase_.StopAndDrain());
    ports.simReleaseAccepted_ = true;
    const SimActivationDeviceResult original {held.simOwner_, held.simSentSession_, SimEffectKnowledge::NotSent,
        ERRORS.simRefused_};
    auto foreign = original;
    ++foreign.simStep_.simAttempt_;
    ports.simUseCase_.AcceptDeviceResult(foreign);
    EXPECT_FALSE(ports.simUseCase_.StopAndDrain());
    ports.simUseCase_.AcceptDeviceResult(original);
    EXPECT_EQ(ports.simReleases_, 1u);
    EXPECT_EQ(ports.simReleaseEvidence_.size(), 2u);
    EXPECT_EQ(ports.simResults_, std::vector<int32_t>(2, ERRORS.simRefused_));
    EXPECT_TRUE(ports.simCommands_.empty());
    EXPECT_TRUE(ports.simUseCase_.StopAndDrain());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP31T01.ForeignLease
// business: 账户激活 / 其他步骤的租约
// preconditions: Assignment 回传另一尝试的所有权
// level: component_integration
// entry_type: direct_component
// production_entry: SimActivateUseCase::StartOrdinaryActivation
// production_source: account/activation/ordinary_activation.cpp
// call_chain: SimActivateUseCase::StartOrdinaryActivation ⇢ SimActivateUseCase::Dispatch
// test_doubles: RecordingActivationPorts 记录冲突、发令、钩子和返回，FakeActivationStore 记录 Provider 补丁
// assertions: 不可使用、释放或转交其他步骤的租约，原请求正常拒绝
// breakpoints: account/activation/ordinary_activation.cpp#SimActivateUseCase::StartOrdinaryActivation | account/activation/ordinary_activation.cpp#SimActivateUseCase::Dispatch
// coverage_boundary: Account Host 端口，未接真实设备、Provider 或厂商库
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP31T01, ForeignLease)
{
    RecordingActivationPorts ports;
    ports.Insert();
    ports.simOnAdmit_ = [](auto &lease) { ++lease.simOwner_.simAttempt_; };
    ports.Start(false);
    EXPECT_EQ(ports.simResults_, std::vector<int32_t> {ERRORS.simRefused_});
    EXPECT_EQ(ports.Snapshot(), "110");
    EXPECT_TRUE(ports.simCommands_.empty());
    EXPECT_TRUE(ports.simReleaseEvidence_.empty());
    EXPECT_TRUE(ports.simTransferEffects_.empty());
    EXPECT_TRUE(ports.simUseCase_.StopAndDrain());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP31T01.EndDuringSecondSettlement
// business: 账户激活 / 第二轮结算期间到达结束回执
// preconditions: 首次效果未知，首轮取样后收到确定效果，第二轮取样后另一个线程送达结束信号
// level: component_integration
// entry_type: direct_component
// production_entry: SimActivateUseCase::AcceptDeviceResult
// production_source: account/activation/ordinary_activation.cpp
// call_chain: SimActivateUseCase::AcceptDeviceResult ⇢ SimActivateUseCase::Finish
// test_doubles: RecordingActivationPorts 记录冲突、发令、钩子和返回，FakeActivationStore 记录 Provider 补丁
// assertions: 不依赖第三次外部回执即可释放一次并排空，调用方仍收到原失败，缓存和库不补写
// breakpoints: account/activation/ordinary_activation.cpp#SimActivateUseCase::AcceptDeviceResult | account/activation/ordinary_activation.cpp#SimActivateUseCase::Finish
// coverage_boundary: Account Host 端口，未接真实设备、Provider 或厂商库
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP31T01, EndDuringSecondSettlement)
{
    RecordingActivationPorts ports;
    ports.Insert();
    ports.Start(false);
    ASSERT_EQ(ports.simCommands_.size(), 1u);
    ports.simEnded_ = false;
    const auto applied = ports.Reply();
    unsigned samples = 0;
    // Each observation has already copied its answer. Join the competing callback before returning
    // that stale answer, so no sleeps or scheduler ordering determine the interleaving.
    ports.simAfterEndSample_ = [&ports, &samples, applied] {
        ++samples;
        if (samples == 1) {
            ports.simUseCase_.AcceptDeviceResult(applied);
        } else if (samples == 2) {
            EXPECT_FALSE(ports.simUseCase_.StopAndDrain());
            ports.simEnded_ = true;
            std::thread completion([&ports, applied] { ports.simUseCase_.AcceptDeviceResult(applied); });
            completion.join();
        }
    };
    ports.simUseCase_.AcceptDeviceResult(ports.Reply(SimEffectKnowledge::Unknown, ERRORS.simRadioFailure_));
    EXPECT_GE(samples, 2u);
    EXPECT_EQ(ports.simReleases_, 1u);
    EXPECT_EQ(ports.simTransfers_, 1u);
    EXPECT_EQ(ports.simResults_, std::vector<int32_t> {ERRORS.simRadioFailure_});
    EXPECT_TRUE(ports.simStore_.simPatches_.empty());
    EXPECT_EQ(ports.Snapshot(), "110");
    EXPECT_TRUE(ports.simUseCase_.StopAndDrain());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP31T01.RetainsEndProof
// business: 账户激活 / 已确认结束后释放失败
// preconditions: 设备已结束，Assignment 首次不接收释放，后续不再提供结束快照
// level: component_integration
// entry_type: direct_component
// production_entry: SimActivateUseCase::AcceptDeviceResult
// production_source: account/activation/ordinary_activation.cpp
// call_chain: SimActivateUseCase::AcceptDeviceResult ⇢ SimActivateUseCase::SettleConflict
// test_doubles: RecordingActivationPorts 记录冲突、发令、钩子和返回，FakeActivationStore 记录 Provider 补丁
// assertions: 已确认的原步骤结束事实不回退，不重放写入或交付
// breakpoints: account/activation/ordinary_activation.cpp#SimActivateUseCase::AcceptDeviceResult | account/activation/ordinary_activation.cpp#SimActivateUseCase::SettleConflict
// coverage_boundary: Account Host 端口，未接真实设备、Provider 或厂商库
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP31T01, RetainsEndProof)
{
    RecordingActivationPorts ports;
    ports.Insert();
    ports.Start(false);
    ASSERT_EQ(ports.simCommands_.size(), 1u);
    ports.simReleaseAccepted_ = false;
    const auto applied = ports.Reply();
    ports.simUseCase_.AcceptDeviceResult(applied);
    EXPECT_FALSE(ports.simUseCase_.StopAndDrain());
    ports.simEnded_ = false;
    ports.simReleaseAccepted_ = true;
    ports.simUseCase_.AcceptDeviceResult(applied);
    EXPECT_EQ(ports.simReleases_, 1u);
    EXPECT_EQ(ports.simTransfers_, 1u);
    EXPECT_EQ(ports.simReleaseEvidence_.size(), 2u);
    EXPECT_EQ(ports.simResults_, std::vector<int32_t> {0});
    EXPECT_EQ(ports.simStore_.simPatches_.size(), 1u);
    EXPECT_TRUE(ports.simUseCase_.StopAndDrain());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP31T01.ReentrantEndSampling
// business: 账户激活 / 设备未结束时连续重入
// preconditions: 每次取样均返回未结束并内联重复原回执，注入上限防止回归挂起
// level: component_integration
// entry_type: direct_component
// production_entry: SimActivateUseCase::AcceptDeviceResult
// production_source: account/activation/ordinary_activation.cpp
// call_chain: SimActivateUseCase::AcceptDeviceResult ⇢ SimActivateUseCase::Finish
// test_doubles: RecordingActivationPorts 在结束快照取样后重入，FakeActivationStore 记录 Provider 补丁
// assertions: 重复信号不会无限取样，未结束仍隔离，后续原票确证结束后只释放一次并排空
// breakpoints: account/activation/ordinary_activation.cpp#SimActivateUseCase::AcceptDeviceResult | account/activation/ordinary_activation.cpp#SimActivateUseCase::Finish
// coverage_boundary: Account Host 端口，未接真实设备、Provider 或厂商库
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP31T01, ReentrantEndSampling)
{
    for (const auto effect : {SimEffectKnowledge::Unknown, SimEffectKnowledge::ConfirmedApplied}) {
        RecordingActivationPorts ports;
        ports.Insert();
        ports.Start(false);
        ASSERT_EQ(ports.simCommands_.size(), 1u);
        ports.simEnded_ = false;
        const auto reply = ports.Reply(effect, ERRORS.simRadioFailure_);
        unsigned samples = 0;
        // Stop injecting after eight echoes so a broken driver fails instead of hanging the process.
        ports.simAfterEndSample_ = [&ports, &samples, reply] {
            if (++samples <= 8) {
                ports.simUseCase_.AcceptDeviceResult(reply);
            }
        };
        ports.simUseCase_.AcceptDeviceResult(reply);
        EXPECT_GT(samples, 0u);
        EXPECT_LE(samples, 3u);
        EXPECT_EQ(ports.simTransfers_, 1u);
        EXPECT_TRUE(ports.simReleaseEvidence_.empty());
        ports.Start(true, SimActivationKind::Force);
        EXPECT_EQ(ports.simCommands_.size(), 1u);
        EXPECT_EQ(ports.simResults_, (std::vector<int32_t> {ERRORS.simRadioFailure_, ERRORS.simRefused_}));
        EXPECT_FALSE(ports.simUseCase_.StopAndDrain());
        ports.simAfterEndSample_ = {};
        ports.simEnded_ = true;
        const auto ended = ports.Reply(SimEffectKnowledge::ConfirmedApplied, ERRORS.simRadioFailure_);
        ports.simUseCase_.AcceptDeviceResult(ended);
        ports.simUseCase_.AcceptDeviceResult(ended);
        EXPECT_EQ(ports.simReleases_, 1u);
        EXPECT_EQ(ports.simTransfers_, 1u);
        EXPECT_EQ(ports.simEvents_, "preference wait admit device fault return return ");
        EXPECT_TRUE(ports.simStore_.simPatches_.empty());
        EXPECT_EQ(ports.Snapshot(), "110");
        EXPECT_TRUE(ports.simUseCase_.StopAndDrain());
    }
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP31T01.EndWithUnchangedEffect
// business: 账户激活 / 相同设备效果下的结束信号
// preconditions: 相同效果的回执连续内联重入，第二或第三次取样后另一个线程确认原设备结束
// level: component_integration
// entry_type: direct_component
// production_entry: SimActivateUseCase::AcceptDeviceResult
// production_source: account/activation/ordinary_activation.cpp
// call_chain: SimActivateUseCase::AcceptDeviceResult ⇢ SimActivateUseCase::Finish
// test_doubles: RecordingActivationPorts 在结束快照取样后重入，FakeActivationStore 记录 Provider 补丁
// assertions: 即使正在复核同效果回执也能捕获并发结束信号，原成功通知、写入和租约释放均只有一次
// breakpoints: account/activation/ordinary_activation.cpp#SimActivateUseCase::AcceptDeviceResult | account/activation/ordinary_activation.cpp#SimActivateUseCase::Finish
// coverage_boundary: Account Host 端口，未接真实设备、Provider 或厂商库
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP31T01, EndWithUnchangedEffect)
{
    for (const unsigned endSample : {2u, 3u}) {
        RecordingActivationPorts ports;
        ports.Insert();
        ports.Start(false);
        ASSERT_EQ(ports.simCommands_.size(), 1u);
        ports.simEnded_ = false;
        const auto reply = ports.Reply();
        unsigned samples = 0;
        ports.simAfterEndSample_ = [&ports, &samples, reply, endSample] {
            if (++samples < endSample) {
                ports.simUseCase_.AcceptDeviceResult(reply);
            } else if (samples == endSample) {
                // The outer observation is stale. The racing receipt carries the same effect.
                ports.simEnded_ = true;
                std::thread completion([&ports, reply] { ports.simUseCase_.AcceptDeviceResult(reply); });
                completion.join();
                // A later echo on this stack must not mask the concurrent signal.
                ports.simUseCase_.AcceptDeviceResult(reply);
            }
        };
        ports.simUseCase_.AcceptDeviceResult(reply);
        EXPECT_GT(samples, endSample);
        EXPECT_EQ(ports.simReleases_, 1u);
        EXPECT_EQ(ports.simTransfers_, 1u);
        EXPECT_EQ(ports.simResults_, std::vector<int32_t> {0});
        EXPECT_EQ(ports.simEvents_,
            "preference wait admit device sub-busy write sub-idle primary hook accounts active return ");
        EXPECT_EQ(ports.simStore_.simPatches_.size(), 1u);
        EXPECT_TRUE(ports.simUseCase_.StopAndDrain());
    }
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP31T01.FinalInlineEnd
// business: 账户激活 / 第三次取样后的同线程结束
// preconditions: 已确认应用，前两次取样重入，第三次复制未结束快照后原线程报告真实结束
// level: component_integration
// entry_type: direct_component
// production_entry: SimActivateUseCase::AcceptDeviceResult
// production_source: account/activation/ordinary_activation.cpp
// call_chain: SimActivateUseCase::AcceptDeviceResult ⇢ SimActivateUseCase::Finish
// test_doubles: RecordingActivationPorts 在结束取样后送达回执，FakeActivationStore 记录 Provider 补丁
// assertions: 无需第四次外来回执即可排空，原成功写入、通知和租约释放均只有一次
// breakpoints: account/activation/ordinary_activation.cpp#SimActivateUseCase::AcceptDeviceResult | account/activation/ordinary_activation.cpp#SimActivateUseCase::Finish
// coverage_boundary: Account Host 端口，未接真实设备、Provider 或厂商库
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP31T01, FinalInlineEnd)
{
    RecordingActivationPorts ports;
    ports.Insert();
    ports.Start(false);
    ASSERT_EQ(ports.simCommands_.size(), 1u);
    ports.simEnded_ = false;
    const auto reply = ports.Reply();
    unsigned samples = 0;
    ports.simAfterEndSample_ = [&ports, &samples, reply] {
        // The third snapshot still says false. Publish the end before repeating the original reply.
        if (++samples == 3) {
            ports.simEnded_ = true;
        }
        if (samples <= 3) {
            ports.simUseCase_.AcceptDeviceResult(reply);
        }
    };
    ports.simUseCase_.AcceptDeviceResult(reply);
    EXPECT_GE(samples, 3u);
    EXPECT_TRUE(ports.simEnded_);
    EXPECT_EQ(ports.simReleases_, 1u);
    EXPECT_EQ(ports.simTransfers_, 1u);
    EXPECT_TRUE(ports.simUseCase_.StopAndDrain());
    ports.simUseCase_.AcceptDeviceResult(reply);
    ASSERT_EQ(ports.simReleaseEvidence_.size(), 1u);
    EXPECT_TRUE(ports.simReleaseEvidence_.front().simDeviceStepEnded_);
    EXPECT_EQ(ports.simReleaseEvidence_.front().simEffect_, SimEffectKnowledge::ConfirmedApplied);
    EXPECT_EQ(ports.simResults_, std::vector<int32_t> {0});
    EXPECT_EQ(ports.simEvents_,
        "preference wait admit device sub-busy write sub-idle primary hook accounts active return ");
    EXPECT_EQ(ports.simStore_.simPatches_.size(), 1u);
    EXPECT_EQ(ports.Snapshot(), "000");
    EXPECT_TRUE(ports.simUseCase_.StopAndDrain());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP31T01.ConcurrentEndEchoes
// business: 账户激活 / 不同线程无进展回执
// preconditions: 每次读取未结束快照后由其他线程提交原回执，注入最多八次
// level: component_integration
// entry_type: direct_component
// production_entry: SimActivateUseCase::AcceptDeviceResult
// production_source: account/activation/ordinary_activation.cpp
// call_chain: SimActivateUseCase::AcceptDeviceResult ⇢ SimActivateUseCase::Finish
// test_doubles: RecordingActivationPorts 在结束取样后送达回执，FakeActivationStore 记录 Provider 补丁
// assertions: 重复不引起无限取样，确证结束前保持隔离，结束后仅释放一次，不重放业务效果
// breakpoints: account/activation/ordinary_activation.cpp#SimActivateUseCase::AcceptDeviceResult | account/activation/ordinary_activation.cpp#SimActivateUseCase::Finish
// coverage_boundary: Account Host 端口，未接真实设备、Provider 或厂商库
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP31T01, ConcurrentEndEchoes)
{
    RecordingActivationPorts ports;
    ports.Insert();
    ports.Start(false);
    ASSERT_EQ(ports.simCommands_.size(), 1u);
    ports.simEnded_ = false;
    const auto reply = ports.Reply();
    unsigned samples = 0;
    ports.simAfterEndSample_ = [&ports, &samples, reply] {
        // Each new thread finishes before the stale sample returns. Limit injection to expose a spin.
        if (++samples <= 8) {
            std::thread echo([&ports, reply] { ports.simUseCase_.AcceptDeviceResult(reply); });
            echo.join();
        }
    };
    ports.simUseCase_.AcceptDeviceResult(reply);
    EXPECT_GT(samples, 0u);
    EXPECT_LE(samples, 3u);
    EXPECT_TRUE(ports.simReleaseEvidence_.empty());
    EXPECT_EQ(ports.simTransfers_, 1u);
    ports.Start(true, SimActivationKind::Force);
    EXPECT_EQ(ports.simCommands_.size(), 1u);
    EXPECT_FALSE(ports.simUseCase_.StopAndDrain());
    ports.simAfterEndSample_ = {};
    ports.simEnded_ = true;
    ports.simUseCase_.AcceptDeviceResult(reply);
    ports.simUseCase_.AcceptDeviceResult(reply);
    EXPECT_EQ(ports.simReleases_, 1u);
    EXPECT_EQ(ports.simReleaseEvidence_.size(), 1u);
    EXPECT_EQ(ports.simTransfers_, 1u);
    EXPECT_EQ(ports.simResults_, (std::vector<int32_t> {0, ERRORS.simRefused_}));
    EXPECT_EQ(ports.simEvents_,
        "preference wait admit device sub-busy write sub-idle primary hook accounts active return return ");
    EXPECT_EQ(ports.simStore_.simPatches_.size(), 1u);
    EXPECT_EQ(ports.Snapshot(), "000");
    EXPECT_TRUE(ports.simUseCase_.StopAndDrain());
}
} // namespace
} // namespace OHOS::Telephony::MultiSim::Test
