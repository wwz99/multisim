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

/** @file Exercises the Account activation owner with real projections, hooks and controlled external ports. */

#include <gtest/gtest.h>
#include <atomic>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <thread>
#include <vector>
#include "../account/compatibility/account_test_driver.h"
#include "../../shared/behavior_trace.h"
#include "account/activation/activate_sim_use_case.h"
#include "account/activation/activation_hook_adapter.h"
#include "device/resource/activation_capacity_admission.h"
#include "telephony_errors.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
constexpr SimRuntimeEpoch EPOCH {5, 9};
constexpr SimActivationErrors ERRORS {TELEPHONY_ERR_LOCAL_PTR_NULL, TELEPHONY_ERR_NO_SIM_CARD,
    TELEPHONY_ERR_ARGUMENT_INVALID, TELEPHONY_ERR_RIL_CMD_FAIL, TELEPHONY_ERR_DATABASE_WRITE_FAIL,
    TELEPHONY_ERR_ARRAY_OUT_OF_BOUNDS, TELEPHONY_ERR_FAIL};

/** @brief Keeps confirmed Provider patches by subscription independently of the Account caches. */
class FakeSatelliteStore final : public FakeAccountTable {
public:
    /** @brief Seeds Provider allocation at @p first for dense and sparse subscriptions. */
    explicit FakeSatelliteStore(int first) : FakeAccountTable(first) {}

    /** @brief Exposes the pre-write state synchronously. @see SimAccountStore::WriteActiveProjection */
    SimAccountStoreWriteResult WriteActiveProjection(const SimAccountActivePatch &patch) override
    {
        simPatches_.push_back(patch);
        simObserve_(patch);
        if (simOutcome_.simWriteConfirmed_) {
            simCommitted_[patch.simSubscription_.simLegacySimId_] = patch.simActive_;
        }
        return simOutcome_;
    }

    /** @brief Reloads the actual confirmed writes after missing history. @see SimAccountStore::LoadAccounts */
    SimAccountLoadResult LoadAccounts(const SimAccountLoadRequest &request) override
    {
        auto loaded = FakeAccountTable::LoadAccounts(request);
        for (auto &row : loaded.simRows_) {
            row.simActive_ = StoredActive(row.simSubscription_);
        }
        return loaded;
    }

    /**
     * @brief Reads back one seeded row independently of the projection.
     * @param[in] id Original Provider key.
     * @return Last confirmed patch, or the initial active value.
     */
    bool StoredActive(SimSubscriptionId id) const
    {
        const auto entry = simCommitted_.find(id.simLegacySimId_);
        return entry == simCommitted_.end() || entry->second;
    }

    std::vector<SimAccountActivePatch> simPatches_;
    SimAccountStoreWriteResult simOutcome_ {1, true, true};
    std::function<void(const SimAccountActivePatch &)> simObserve_;

private:
    std::map<int32_t, bool> simCommitted_;
};

/**
 * @brief Drives one activation owner through both entries with independent device end proof.
 * @note Synchronous callbacks borrow this graph until the owner drains. Threads join before teardown.
 */
struct RecordingSatellitePorts final : SimActivationAssignmentPort, SimActivationRuntimePort, SimLegacyIntCompletionPort {
    /** @brief Selects the external ports available to this one Account graph. */
    enum class Wiring { FULL, SATELLITE_ONLY, NO_STORE, NO_HOOKS };

    /**
     * @brief Assembles sparse endpoints and a single activation owner.
     * @param[in] first Starting subscription of the Provider.
     * @param[in] wiring Optional external dependencies to omit.
     */
    explicit RecordingSatellitePorts(int first = 1, Wiring wiring = Wiring::FULL)
        : simStore_(first), simOwner_(simTopology_, *this, *this,
            wiring == Wiring::SATELLITE_ONLY || wiring == Wiring::NO_HOOKS ? simAbsentHooks_ : simHooks_,
            *this, EPOCH, Environment(wiring))
    {
        EXPECT_TRUE(simTopology_.AcceptSlotAssembly({0}, true));
        EXPECT_TRUE(simTopology_.AcceptSlotAssembly({17}, true));
        simStore_.simObserve_ = [this](const auto &patch) {
            simTrace_ += "W" + std::to_string(patch.simActive_) + Snapshot();
            simEvents_ += "write ";
            if (simDuringWrite_) {
                simDuringWrite_();
            }
        };
    }

    /**
     * @brief Installs a verified card and independent historical row at the selected slot.
     * @param[in] hasHistory Whether discovery supplied a historical projection.
     * @param[in] generation Distinguishes replacements of the same slot.
     * @return Provider key of this card.
     */
    SimSubscriptionId Insert(bool hasHistory = true, uint64_t generation = 1)
    {
        const auto slot = simSlot_.simLegacySlotId_;
        const auto card = "card-" + std::to_string(slot) + "-" + std::to_string(generation);
        const auto id = simStore_.Seed(card, simSlot_);
        SimAccountProjection current;
        current.simActive_ = true;
        current.simLegacyPosition_ = simSlot_;
        const auto history = hasHistory ? std::make_optional(current) : std::nullopt;
        EXPECT_TRUE(simTopology_.AcceptStoredDiscovery(Discovery(slot, generation, card),
            {id, card, 1, current, history}, Stored(id)));
        return id;
    }

    /**
     * @brief Samples both caches at the current port call.
     * @param[in] includeProgress The missing-history terminal flag has separate backend assertions.
     * @return Current, Historical (dash for absent) and optionally progress.
     */
    std::string Snapshot(bool includeProgress = true) const
    {
        const auto current = simTopology_.ReadAccountAtSlot({simSlot_});
        if (!current) {
            return "absent";
        }
        const auto history = simTopology_.ReadAccount(current->simSubscription_, SimAccountReadView::Historical);
        return std::to_string(current->simActiveProjection_) +
            (history ? std::to_string(history->simActiveProjection_) : "-") +
            (includeProgress ? std::to_string(simTopology_.ReadLegacyActivationProgress(simSlot_)) : "");
    }

    /** @brief Records ordinary waiting separately from admission. @see SimActivationAssignmentPort */
    SimLegacyActivationWaitResult WaitForLegacyPrimaryBeforeActivation(SimSlotId) override
    {
        simEvents_ += "wait ";
        return {false, false};
    }

    /** @brief Issues a conflict token tied to the actual request. @see SimActivationAssignmentPort */
    std::optional<SimActivationConflictLease> AdmitActivationBeforeDevice(
        const SimActivationConflictRequest &request) override
    {
        simEvents_ += "admit ";
        return SimActivationConflictLease {request.simStep_, request.simSentSession_, {"radio"}, 41};
    }

    /** @brief Requires original termination proof for release. @see SimActivationAssignmentPort */
    bool ReleaseActivationConflict(const SimActivationConflictLease &lease,
        const SimActivationConflictEndEvidence &evidence) override
    {
        EXPECT_TRUE(MayReleaseActivationConflict(evidence));
        EXPECT_EQ(lease.simOwner_, simCommands_.back().simStep_);
        ++simReleases_;
        return true;
    }

    /** @brief Records handoff of the unresolved effect. @see SimActivationAssignmentPort */
    bool TransferActivationConflictToReconciliation(const SimActivationConflictLease &lease,
        SimEffectKnowledge effect) override
    {
        EXPECT_EQ(lease.simOwner_, simCommands_.back().simStep_);
        EXPECT_EQ(effect, SimEffectKnowledge::Unknown);
        ++simTransfers_;
        return true;
    }

    /** @brief Detects ordinary-only public preference writes. @see SimActivationAssignmentPort */
    void AcceptEntryPrimaryPreference(bool) override
    {
        simEvents_ += "preference ";
    }

    /** @brief Requires progress to end before role recheck. @see SimActivationAssignmentPort */
    void RecheckPrimaryAfterAccountChange(const SimPrimaryRecheck &cause) override
    {
        EXPECT_EQ(cause.simChangedSlot_, simSlot_);
        EXPECT_TRUE(cause.simCausedByActivation_);
        EXPECT_FALSE(simTopology_.ReadLegacyActivationProgress(simSlot_));
        simEvents_ += "primary ";
    }

    /** @brief Saves the actual step and session for later recovery. @see SimActivationRuntimePort */
    void SetOrdinarySimActive(const SimActivationDeviceRequest &request) override
    {
        if (simBeforeSend_) {
            simBeforeSend_(request);
        }
        simCommands_.push_back(request);
        simEvents_ += "device ";
    }

    /** @brief Checks the original waiter and absence of a second notification. @see SimLegacyIntCompletionPort */
    void CompleteLegacyInt(const SimCompletionPlan &plan, int32_t result) override
    {
        const auto *route = std::get_if<SimSynchronousCompletionRoute>(&plan.simRoute_);
        ASSERT_NE(route, nullptr);
        EXPECT_EQ(route->simWaiter_.simValue_, 73u);
        EXPECT_FALSE(plan.simAccountNotificationOnWholeSuccess_);
        simResults_.push_back(result);
        simEvents_ += "return ";
    }

    /**
     * @brief Builds an original Manager completion plan independent of the activation mode.
     * @param[in] kind Requested legacy mode.
     * @param[in] enable Desired active projection.
     * @return Command retaining the current slot and original waiter.
     */
    SimActivateCommand Command(SimActivationKind kind, bool enable) const
    {
        return {{simSlot_}, enable, kind, true, {SimSynchronousCompletionRoute {{73}}, true}};
    }

    /**
     * @brief Issues a satellite operation through the Account entry.
     * @param[in] enable Desired active projection.
     * @param[in] kind Satellite mode, or a foreign mode for validation.
     * @return Request identity for storage reconciliation.
     */
    SimRequestId Satellite(bool enable, SimActivationKind kind = SimActivationKind::Satellite)
    {
        return simOwner_.StartSatelliteActivation(Command(kind, enable));
    }

    /**
     * @brief Supplies host observations that live as long as the ports.
     * @param[in] wiring Host port availability for this fixture.
     * @return Callbacks that record Manager events separately from the caller result.
     */
    SimActivationEnvironment Environment(Wiring wiring)
    {
        SimActivationEnvironment environment {simCatalog_, &simStore_, ERRORS, [this](SimSlotId) { return simPresence_; },
            [this](const auto &device) {
                EXPECT_EQ(device.simStep_, simCommands_.back().simStep_);
                return SimActivationEndSample {simEnded_.load(), std::cref(simEnded_)};
            },
            [this](SimSlotId) { simEvents_ += "fault "; },
            [this] { simEvents_ += "accounts "; },
            [this](SimSlotId, bool) { simEvents_ += "active "; }};
        if (wiring == Wiring::SATELLITE_ONLY) {
            environment.simNotifyActive_ = {};
            environment.simSampleDeviceEnd_ = {};
        }
        if (wiring == Wiring::NO_STORE) {
            environment.simStore_ = nullptr;
        }
        return environment;
    }

    SimSlotId simSlot_ {0};
    SimSlotCatalog simCatalog_ {{{{0}, SimEndpointKind::Physical, 4, SimRadioDomainId {"radio"},
        SimVisibilityClass::Ordinary, false}, {{17}, SimEndpointKind::EuiccCapable, 7, SimRadioDomainId {"radio"},
        SimVisibilityClass::Ordinary, false}}, {6, 2, 2, 2, 1}};
    FakeSatelliteStore simStore_;
    SimTopologyService simTopology_ {simCatalog_, simStore_, EPOCH};
    SimActivationPresence simPresence_ {true, false};
    std::string simTrace_;
    std::string simEvents_;
    std::vector<SimActivationDeviceRequest> simCommands_;
    std::vector<int32_t> simResults_;
    std::function<void()> simDuringWrite_;
    std::function<void(const SimActivationDeviceRequest &)> simBeforeSend_;
    std::atomic<bool> simEnded_ {true};
    unsigned simReleases_ {0};
    unsigned simTransfers_ {0};
    // Both symbols are synchronous and have the integer ABI of the existing host wrapper.
    SimActivationHookAdapter simHooks_ {
        [this](int32_t slot, int32_t state) {
            EXPECT_EQ(slot, simSlot_.simLegacySlotId_);
            simEvents_ += "sub" + std::to_string(state) + ":" + Snapshot() + " ";
        },
        [this](int32_t slot, int32_t state) {
            EXPECT_EQ(slot, simSlot_.simLegacySlotId_);
            simEvents_ += "complete" + std::to_string(state) + " ";
        }};
    SimActivationHookAdapter simAbsentHooks_;
    SimActivateUseCase simOwner_;
};

// SIM_TEST_FLOW_BEGIN
// id: MigrationP31T02.PreservesCharacterizedBehavior
// business: 账户激活 / 卫星写入双端对照
// preconditions: 活动账户起始缺少历史行
// level: component_integration
// entry_type: direct_component
// production_entry: SimActivateUseCase::StartSatelliteActivation
// production_source: account/activation/satellite_activation.cpp
// call_chain: SimActivateUseCase::StartSatelliteActivation ⇢ SimActivateUseCase::ApplySatellite
// test_doubles: RecordingSatellitePorts 隔离设备、角色和 EXT，FakeSatelliteStore 记录 Provider 补丁
// assertions: 拒写与缺行保留各自已写效果，force 不写库，恢复后双视图更新，卫星零发令
// breakpoints: account/activation/satellite_activation.cpp#SimActivateUseCase::StartSatelliteActivation | account/activation/satellite_activation.cpp#SimActivateUseCase::ApplySatellite
// coverage_boundary: Account Host 组件，产品装配、真实设备与厂商动态库未验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP31T02, PreservesCharacterizedBehavior)
{
    RecordingSatellitePorts ports;
    constexpr bool withoutHistory = false;
    const auto id = ports.Insert(withoutHistory);
    SimGuard::BehaviorTrace trace(SimGuard::BehaviorSide::Target);
    // Each synchronous call must deliver its own answer. Only the known missing-history flag differs.
    auto run = [&](const std::string &row, const std::string &input, int code, const std::string &order) {
        ports.simTrace_.clear();
        const auto replies = ports.simResults_.size();
        const auto kind = input.find("force") == std::string::npos ?
            SimActivationKind::Satellite : SimActivationKind::SatelliteForce;
        ports.Satellite(input.find("on") != std::string::npos, kind);
        ASSERT_EQ(ports.simResults_.size(), replies + 1);
        EXPECT_FALSE(ports.simTopology_.ReadLegacyActivationProgress(ports.simSlot_)) << row;
        const auto actual = std::to_string(ports.simResults_.back()) + " " + ports.simTrace_ + "E" +
            ports.Snapshot(row != "missing") + std::to_string(ports.simStore_.StoredActive(id));
        trace.Check("SetActiveSimSatellite", row, input, std::to_string(code) + " " + order, actual);
    };
    ports.simStore_.simOutcome_ = {-1, false, true};
    run("provider", "off write-fails", TELEPHONY_ERR_DATABASE_WRITE_FAIL, "W01-1E1-01");
    ports.simStore_.simOutcome_ = {1, true, true};
    run("missing", "off no-history", TELEPHONY_ERR_ARRAY_OUT_OF_BOUNDS, "W01-1E0-0");
    run("force", "force on", TELEPHONY_ERR_SUCCESS, "E0-00");
    ASSERT_TRUE(ports.simTopology_.ReloadAccounts(SimAccountReadView::Historical).simLegacyReturn_);
    run("restored", "on restored", TELEPHONY_ERR_SUCCESS, "W1001E1101");
    trace.Publish(0, 10866509582215823913ULL);
    EXPECT_TRUE(ports.simCommands_.empty());
    EXPECT_EQ(ports.simEvents_, "write return write return sub1:0-1 return write sub1:111 primary accounts return ");
    ASSERT_EQ(ports.simStore_.simPatches_.size(), 3u);
    for (const auto &patch : ports.simStore_.simPatches_) {
        EXPECT_EQ(patch.simSubscription_, id);
    }
    EXPECT_TRUE(ports.simOwner_.StopAndDrain());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP31T02.SparseRecovery
// business: 账户激活 / 稀疏身份与邻槽
// preconditions: 槽 17 在位但尚未读到订阅
// level: component_integration
// entry_type: direct_component
// production_entry: SimActivateUseCase::StartSatelliteActivation
// production_source: account/activation/satellite_activation.cpp
// call_chain: SimActivateUseCase::StartSatelliteActivation ⇢ SimActivateUseCase::ApplySatellite
// test_doubles: RecordingSatellitePorts 隔离设备、角色和 EXT，FakeSatelliteStore 记录 Provider 补丁
// assertions: 非法槽、无卡与身份未读分别拒绝，身份恢复后只修改原订阅
// breakpoints: account/activation/satellite_activation.cpp#SimActivateUseCase::StartSatelliteActivation | account/activation/satellite_activation.cpp#SimActivateUseCase::ApplySatellite
// coverage_boundary: Account Host 组件，产品装配、真实设备与厂商动态库未验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP31T02, SparseRecovery)
{
    RecordingSatellitePorts ports(101);
    const auto neighbor = ports.Insert();
    ports.simSlot_ = {4};
    ports.Satellite(false);
    ports.Satellite(false, SimActivationKind::SatelliteForce);
    ports.simSlot_ = {17};
    ports.simPresence_ = {false, true};
    ports.Satellite(false);
    ports.simPresence_ = {true, true};
    ports.Satellite(false);
    ports.Satellite(true, SimActivationKind::SatelliteForce);
    ports.Satellite(true, SimActivationKind::Ordinary);
    ports.Satellite(true, SimActivationKind::Force);
    EXPECT_EQ(ports.simResults_, (std::vector<int32_t> {ERRORS.simUnavailable_, ERRORS.simNoCard_, ERRORS.simNoCard_,
        ERRORS.simInvalidArgument_, ERRORS.simInvalidArgument_, ERRORS.simInvalidArgument_,
        ERRORS.simInvalidArgument_}));
    EXPECT_EQ(ports.simEvents_, "return return return return return return return ");
    EXPECT_TRUE(ports.simStore_.simPatches_.empty());
    EXPECT_FALSE(ports.simTopology_.ReadLegacyActivationProgress(ports.simSlot_));

    const auto recovered = ports.Insert();
    EXPECT_EQ(recovered.simLegacySimId_, 102);
    ports.simEvents_.clear();
    ports.simStore_.simOutcome_ = {0, true, true};
    ports.Satellite(false);
    ASSERT_EQ(ports.simStore_.simPatches_.size(), 1u);
    EXPECT_EQ(ports.simStore_.simPatches_.front().simSubscription_, recovered);
    EXPECT_EQ(ports.simResults_.back(), 0);
    EXPECT_EQ(ports.Snapshot(), "000");
    EXPECT_EQ(ports.simEvents_, "write sub0:001 primary accounts return ");
    EXPECT_TRUE(ports.simCommands_.empty());
    EXPECT_TRUE(ports.simStore_.StoredActive(neighbor));
    ports.simSlot_ = {0};
    EXPECT_EQ(ports.Snapshot(), "110");
    EXPECT_TRUE(ports.simOwner_.StopAndDrain());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP31T02.VendorHooks
// business: 账户激活 / 厂商符号与通知顺序
// preconditions: 普通、强制与 Provider 拒写依次到达
// level: component_integration
// entry_type: direct_component
// production_entry: SimActivateUseCase::StartOrdinaryActivation
// production_source: account/activation/ordinary_activation.cpp
// call_chain: SimActivateUseCase::StartOrdinaryActivation ⇢ SimActivateUseCase::ApplyDeviceSuccess
// test_doubles: RecordingSatellitePorts 隔离设备、角色和 EXT，FakeSatelliteStore 记录 Provider 补丁
// assertions: 普通两次子状态，强制一次，拒写无最终钩子，重复回执无重放
// breakpoints: account/activation/ordinary_activation.cpp#SimActivateUseCase::StartOrdinaryActivation | account/activation/ordinary_activation.cpp#SimActivateUseCase::ApplyDeviceSuccess
// coverage_boundary: Account Host 组件，产品装配、真实设备与厂商动态库未验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP31T02, VendorHooks)
{
    RecordingSatellitePorts ports;
    ports.Insert();
    ports.simOwner_.StartOrdinaryActivation(ports.Command(SimActivationKind::Ordinary, false));
    ASSERT_EQ(ports.simCommands_.size(), 1u);
    const auto command = ports.simCommands_.back();
    const SimActivationDeviceResult reply {
        command.simStep_, command.simSession_, SimEffectKnowledge::ConfirmedApplied, 0};
    ports.simOwner_.AcceptDeviceResult(reply);
    ports.simOwner_.AcceptDeviceResult(reply);
    EXPECT_EQ(ports.simEvents_,
        "preference wait admit device sub0:001 write sub0:000 primary complete0 accounts active return ");
    ports.simEvents_.clear();
    ports.simOwner_.StartForceActivation(ports.Command(SimActivationKind::Force, true));
    ASSERT_EQ(ports.simCommands_.size(), 2u);
    const auto force = ports.simCommands_.back();
    ports.simOwner_.AcceptDeviceResult({force.simStep_, force.simSession_, SimEffectKnowledge::ConfirmedApplied, 0});
    EXPECT_EQ(ports.simEvents_, "wait admit device sub1:001 complete1 return ");
    ports.simEvents_.clear();
    ports.simStore_.simOutcome_ = {-1, false, true};
    ports.simOwner_.StartOrdinaryActivation(ports.Command(SimActivationKind::Ordinary, true));
    ASSERT_EQ(ports.simCommands_.size(), 3u);
    const auto failed = ports.simCommands_.back();
    ports.simOwner_.AcceptDeviceResult({failed.simStep_, failed.simSession_, SimEffectKnowledge::ConfirmedApplied, 0});
    EXPECT_EQ(ports.simEvents_, "preference wait admit device sub1:111 write return ");
    EXPECT_EQ(ports.simResults_, (std::vector<int32_t> {0, 0, ERRORS.simDatabaseFailure_}));
    EXPECT_EQ(ports.Snapshot(), "110");
    EXPECT_EQ(ports.simReleases_, 3u);
    EXPECT_EQ(ports.simStore_.simPatches_.size(), 2u);
    EXPECT_TRUE(ports.simOwner_.StopAndDrain());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP31T02.OptionalPorts
// business: 账户激活 / 可选端口缺失
// preconditions: 两个 EXT 符号和普通激活通知均缺失
// level: component_integration
// entry_type: direct_component
// production_entry: SimActivateUseCase::StartSatelliteActivation
// production_source: account/activation/satellite_activation.cpp
// call_chain: SimActivateUseCase::StartSatelliteActivation ⇢ SimActivateUseCase::ApplySatellite
// test_doubles: RecordingSatellitePorts 隔离设备、角色和 EXT，FakeSatelliteStore 记录 Provider 补丁
// assertions: 不改变结果，按各自通知计划交付一次
// breakpoints: account/activation/satellite_activation.cpp#SimActivateUseCase::StartSatelliteActivation | account/activation/satellite_activation.cpp#SimActivateUseCase::ApplySatellite
// coverage_boundary: Account Host 组件，产品装配、真实设备与厂商动态库未验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP31T02, OptionalPorts)
{
    RecordingSatellitePorts ports(1, RecordingSatellitePorts::Wiring::SATELLITE_ONLY);
    ports.Insert();
    auto off = ports.Command(SimActivationKind::Satellite, false);
    ports.simOwner_.StartSatelliteActivation(off);
    off.simCompletion_.simAccountNotificationOnWholeSuccess_ = false;
    ports.simOwner_.StartSatelliteActivation(off);
    EXPECT_EQ(ports.simEvents_, "write primary accounts return write primary return ");
    EXPECT_EQ(ports.Snapshot(), "000");
    EXPECT_TRUE(ports.simOwner_.StopAndDrain());

    RecordingSatellitePorts ordinary(1, RecordingSatellitePorts::Wiring::NO_HOOKS);
    ordinary.Insert();
    ordinary.simOwner_.StartOrdinaryActivation(ordinary.Command(SimActivationKind::Ordinary, false));
    ASSERT_EQ(ordinary.simCommands_.size(), 1u);
    const auto sent = ordinary.simCommands_.front();
    ordinary.simOwner_.AcceptDeviceResult({sent.simStep_, sent.simSession_, SimEffectKnowledge::ConfirmedApplied, 0});
    EXPECT_EQ(ordinary.simEvents_, "preference wait admit device write primary accounts active return ");
    EXPECT_EQ(ordinary.simResults_, std::vector<int32_t> {0});
    EXPECT_TRUE(ordinary.simOwner_.StopAndDrain());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP31T02.MissingStore
// business: 账户激活 / 空数据库端口
// preconditions: 同一账户的普通卫星和强制卫星请求
// level: component_integration
// entry_type: direct_component
// production_entry: SimActivateUseCase::StartSatelliteActivation
// production_source: account/activation/satellite_activation.cpp
// call_chain: SimActivateUseCase::StartSatelliteActivation ⇢ SimActivateUseCase::ApplySatellite
// test_doubles: RecordingSatellitePorts 隔离设备、角色和 EXT，FakeSatelliteStore 记录 Provider 补丁
// assertions: 拒绝普通写入，强制仍更新子状态，无缓存修改
// breakpoints: account/activation/satellite_activation.cpp#SimActivateUseCase::StartSatelliteActivation | account/activation/satellite_activation.cpp#SimActivateUseCase::ApplySatellite
// coverage_boundary: Account Host 组件，产品装配、真实设备与厂商动态库未验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP31T02, MissingStore)
{
    RecordingSatellitePorts ports(1, RecordingSatellitePorts::Wiring::NO_STORE);
    ports.Insert();
    ports.simOwner_.StartSatelliteActivation(ports.Command(SimActivationKind::Satellite, false));
    EXPECT_EQ(ports.Snapshot(), "110");
    ports.simOwner_.StartSatelliteActivation(ports.Command(SimActivationKind::SatelliteForce, false));
    EXPECT_EQ(ports.Snapshot(), "110");
    EXPECT_EQ(ports.simEvents_, "return sub0:111 return ");
    EXPECT_EQ(ports.simResults_, (std::vector<int32_t> {ERRORS.simUnavailable_, 0}));
    EXPECT_TRUE(ports.simCommands_.empty());
    EXPECT_TRUE(ports.simStore_.simPatches_.empty());
    EXPECT_TRUE(ports.simOwner_.StopAndDrain());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP31T02.ReplacementDuringWrite
// business: 账户激活 / 卫星写入时换卡
// preconditions: Provider 回调中同槽换入新代
// level: component_integration
// entry_type: direct_component
// production_entry: SimActivateUseCase::StartSatelliteActivation
// production_source: account/activation/satellite_activation.cpp
// call_chain: SimActivateUseCase::StartSatelliteActivation ⇢ SimActivateUseCase::ApplySatellite
// test_doubles: RecordingSatellitePorts 隔离设备、角色和 EXT，FakeSatelliteStore 记录 Provider 补丁
// assertions: 保留原订阅持久化结果，不投影至新卡，不通知
// breakpoints: account/activation/satellite_activation.cpp#SimActivateUseCase::StartSatelliteActivation | account/activation/satellite_activation.cpp#SimActivateUseCase::ApplySatellite
// coverage_boundary: Account Host 组件，产品装配、真实设备与厂商动态库未验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP31T02, ReplacementDuringWrite)
{
    RecordingSatellitePorts ports(101);
    const auto original = ports.Insert();
    // Replace the card during synchronous Provider I/O, before the first cache write.
    ports.simDuringWrite_ = [&ports, original] {
        const auto binding = ports.simTopology_.FindBinding(ports.simSlot_);
        ASSERT_TRUE(binding);
        ports.simTopology_.AcceptCardRemoval(*binding);
        EXPECT_FALSE(ports.Insert(true, 2) == original);
    };
    ports.Satellite(false);
    EXPECT_EQ(ports.simResults_, std::vector<int32_t> {ERRORS.simRefused_});
    EXPECT_EQ(ports.simEvents_, "write return ");
    EXPECT_FALSE(ports.simStore_.StoredActive(original));
    EXPECT_EQ(ports.Snapshot(), "110");
    EXPECT_TRUE(ports.simCommands_.empty());
    EXPECT_TRUE(ports.simOwner_.StopAndDrain());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP31T02.UnfinishedWrite
// business: 账户激活 / 未决写入隔离
// preconditions: 写入重入后返回未结束，两个线程并发结清
// level: component_integration
// entry_type: direct_component
// production_entry: SimActivateUseCase::StartSatelliteActivation
// production_source: account/activation/satellite_activation.cpp
// call_chain: SimActivateUseCase::StartSatelliteActivation ⇢ SimActivateUseCase::ApplySatellite
// test_doubles: RecordingSatellitePorts 隔离设备、角色和 EXT，FakeSatelliteStore 记录 Provider 补丁
// assertions: 拒绝重试和错误凭据，仅原步骤一次结清，无重复写入
// breakpoints: account/activation/satellite_activation.cpp#SimActivateUseCase::StartSatelliteActivation | account/activation/satellite_activation.cpp#SimActivateUseCase::ApplySatellite
// coverage_boundary: Account Host 组件，产品装配、真实设备与厂商动态库未验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP31T02, UnfinishedWrite)
{
    RecordingSatellitePorts ports;
    const auto id = ports.Insert();
    ports.simStore_.simOutcome_ = {-1, false, false};
    // Same-slot reentry while writing must not issue another write or clear the outer step.
    ports.simDuringWrite_ = [&ports] {
        ports.Satellite(false);
        EXPECT_EQ(ports.Snapshot(), "111");
    };
    const auto request = ports.Satellite(false);
    EXPECT_EQ(ports.Snapshot(), "110");
    ports.Satellite(true, SimActivationKind::SatelliteForce);
    ports.simOwner_.StartForceActivation(ports.Command(SimActivationKind::Force, false));
    EXPECT_TRUE(ports.simCommands_.empty());
    EXPECT_FALSE(ports.simOwner_.StopAndDrain());
    ports.Satellite(true);
    EXPECT_EQ(ports.simResults_, (std::vector<int32_t> {ERRORS.simRefused_, ERRORS.simDatabaseFailure_,
        ERRORS.simRefused_, ERRORS.simRefused_, ERRORS.simUnavailable_}));
    const SimStepRef step {request, 1, 1};
    EXPECT_FALSE(ports.simOwner_.ConfirmStoreEnd({request, 1, 2}, id));
    EXPECT_FALSE(ports.simOwner_.ConfirmStoreEnd(step, {id.simLegacySimId_ + 1}));
    EXPECT_FALSE(ports.simOwner_.StopAndDrain());
    // Both observers borrow the same immutable evidence. Only one may retire it.
    std::atomic<unsigned> accepted {0};
    auto settle = [&ports, step, id, &accepted] {
        if (ports.simOwner_.ConfirmStoreEnd(step, id)) {
            ++accepted;
        }
    };
    std::thread first(settle);
    std::thread second(settle);
    first.join();
    second.join();
    EXPECT_EQ(accepted.load(), 1u);
    EXPECT_TRUE(ports.simOwner_.StopAndDrain());
    EXPECT_EQ(ports.simEvents_, "write return return return return return ");
    EXPECT_EQ(ports.simStore_.simPatches_.size(), 1u);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP31T02.DeviceRecovery
// business: 账户激活 / 设备超时后切换卫星路径
// preconditions: 同一订阅普通强制结果未知，稍后确认结束
// level: component_integration
// entry_type: direct_component
// production_entry: SimActivateUseCase::StartForceActivation
// production_source: account/activation/ordinary_activation.cpp
// call_chain: SimActivateUseCase::StartForceActivation ⇢ SimActivateUseCase::AcceptDeviceResult
// test_doubles: RecordingSatellitePorts 隔离设备、角色和 EXT，FakeSatelliteStore 记录 Provider 补丁
// assertions: 阻止提前重试，晚回不重复钩子且不清后继进度，排空等待写入完成
// breakpoints: account/activation/ordinary_activation.cpp#SimActivateUseCase::StartForceActivation | account/activation/ordinary_activation.cpp#SimActivateUseCase::AcceptDeviceResult
// coverage_boundary: Account Host 组件，产品装配、真实设备与厂商动态库未验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP31T02, DeviceRecovery)
{
    RecordingSatellitePorts ports;
    ports.Insert();
    ports.Satellite(false);
    ports.simEvents_.clear();
    ports.simEnded_ = false;
    ports.simOwner_.StartForceActivation(ports.Command(SimActivationKind::Force, true));
    ASSERT_EQ(ports.simCommands_.size(), 1u);
    const auto original = ports.simCommands_.front();
    ports.simOwner_.AcceptDeviceResult({original.simStep_, original.simSession_, SimEffectKnowledge::Unknown, 0});
    EXPECT_EQ(ports.simTransfers_, 1u);
    EXPECT_EQ(ports.simReleases_, 0u);
    EXPECT_EQ(ports.Snapshot(), "000");
    ports.Satellite(true);
    EXPECT_EQ(ports.simEvents_, "wait admit device fault return return ");
    EXPECT_EQ(ports.simResults_, (std::vector<int32_t> {0, ERRORS.simRadioFailure_, ERRORS.simRefused_}));
    const SimActivationDeviceResult late {
        original.simStep_, original.simSession_, SimEffectKnowledge::ConfirmedApplied, 0};
    ports.simEnded_ = true;
    ports.simOwner_.AcceptDeviceResult(late);
    EXPECT_EQ(ports.simReleases_, 1u);
    EXPECT_EQ(ports.simEvents_, "wait admit device fault return return ");
    ports.simEvents_.clear();
    // Deliver the old device result during the new satellite write. It must not end the new progress.
    ports.simDuringWrite_ = [&ports, late] {
        ports.simOwner_.AcceptDeviceResult(late);
        EXPECT_EQ(ports.Snapshot(), "001");
        EXPECT_FALSE(ports.simOwner_.StopAndDrain());
    };
    ports.Satellite(true);
    EXPECT_EQ(ports.simEvents_, "write sub1:111 primary accounts return ");
    EXPECT_EQ(ports.simResults_, (std::vector<int32_t> {0, ERRORS.simRadioFailure_, ERRORS.simRefused_, 0}));
    EXPECT_EQ(ports.Snapshot(), "110");
    EXPECT_EQ(ports.simCommands_.size(), 1u);
    EXPECT_EQ(ports.simStore_.simPatches_.size(), 2u);
    EXPECT_EQ(ports.simReleases_, 1u);
    EXPECT_TRUE(ports.simOwner_.StopAndDrain());
}

/**
 * @brief Checks that only the captured occupancy fence can retire an activated endpoint.
 * @param[in,out] barrier Original Device barrier.
 * @param[in,out] admission Admission that receives the new observed activation.
 * @param[in] candidate Original endpoint.
 * @param[in] fence Occupancy from the sent session, saved before replacement.
 */
void CheckOccupancyReplacement(SimResourceBarrier &barrier, SimActivationCapacityAdmission &admission,
    const SimActivationCandidate &candidate, uint64_t fence)
{
    const auto slot = candidate.simEndpoint_;
    EXPECT_EQ(barrier.ReadCapacityOccupant(slot), std::make_optional(fence));
    EXPECT_FALSE(barrier.ReleaseCapacityOccupancy({EPOCH, slot, fence, false}));
    ASSERT_TRUE(barrier.ReleaseCapacityOccupancy({EPOCH, slot, fence, true}));
    const auto replacement = admission.ObserveActiveEndpoint(candidate, EPOCH);
    ASSERT_TRUE(replacement);
    EXPECT_NE(*replacement, fence);
    EXPECT_FALSE(barrier.ReleaseCapacityOccupancy({EPOCH, slot, fence, true}));
    EXPECT_EQ(barrier.ReadCapacityOccupant(slot), replacement);
    EXPECT_TRUE(barrier.ReleaseCapacityOccupancy({EPOCH, slot, *replacement, true}));
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP31T02.CapacityDrain
// business: 账户激活 / 设备容量与排空
// preconditions: 单容量池收到未知效果，恢复后分别确认成功或未生效
// level: component_integration
// entry_type: direct_component
// production_entry: SimActivateUseCase::StartForceActivation
// production_source: account/activation/ordinary_activation.cpp
// call_chain: SimActivateUseCase::StartForceActivation ⇢ SimActivateUseCase::AcceptDeviceResult
// test_doubles: RecordingSatellitePorts 隔离设备、角色和 EXT，FakeSatelliteStore 记录 Provider 补丁
// assertions: 未决期间保留容量，原会话确认后结算一次，旧凭据不释放新占用
// breakpoints: account/activation/ordinary_activation.cpp#SimActivateUseCase::StartForceActivation | account/activation/ordinary_activation.cpp#SimActivateUseCase::AcceptDeviceResult
// coverage_boundary: Account Host 组件，产品装配、真实设备与厂商动态库未验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP31T02, CapacityDrain)
{
    for (const auto effect : {SimEffectKnowledge::ConfirmedApplied, SimEffectKnowledge::ConfirmedNotApplied}) {
        RecordingSatellitePorts ports;
        ports.Insert();
        SimResourceBarrier barrier {EPOCH};
        SimActivationCapability capability {};
        capability.simPools_.push_back({{"active"}, SimActivationPoolKind::ACTIVE_SUBSCRIPTIONS, 1});
        capability.simEndpoints_.push_back({{0}, {{"active"}}, false});
        capability.simEndpoints_.push_back({{17}, {{"active"}}, false});
        SimActivationCapacityAdmission admission(barrier, ports.simCatalog_, capability);
        ASSERT_TRUE(admission.RegisterCapability());
        ASSERT_TRUE(admission.AcceptInitialOccupancy({EPOCH, true, {}}));
        const SimActivationCandidate candidate {ports.simSlot_, std::nullopt};
        std::optional<SimCapacityLease> lease;
        // The Host device port holds the admission from dispatch through final evidence on the sent session.
        ports.simBeforeSend_ = [&](const auto &request) {
            lease = admission.Admit(candidate, request.simStep_).simLease_;
            ASSERT_TRUE(lease);
            ASSERT_TRUE(barrier.MarkCapacitySent(*lease));
        };
        ports.Satellite(false);
        EXPECT_FALSE(lease);
        ports.simEnded_ = false;
        ports.simOwner_.StartForceActivation(ports.Command(SimActivationKind::Force, true));
        ASSERT_TRUE(lease);
        ASSERT_EQ(ports.simCommands_.size(), 1u);
        const auto sent = ports.simCommands_.front();
        EXPECT_EQ(barrier.SettleCapacity(*lease, {sent.simStep_, SimEffectKnowledge::Unknown, false}),
            SimCapacitySettlement::UNRESOLVED);
        ports.simOwner_.AcceptDeviceResult({sent.simStep_, sent.simSession_, SimEffectKnowledge::Unknown, 0});
        EXPECT_TRUE(admission.HasUnsettledAdmissions());
        EXPECT_EQ(admission.Evaluate(candidate).simReason_, SimActivationAdmissionReason::ALREADY_IN_FLIGHT);
        EXPECT_FALSE(ports.simOwner_.StopAndDrain());
        // The Account and Device close conditions are independent. Release requires both facts.
        const bool applied = effect == SimEffectKnowledge::ConfirmedApplied;
        EXPECT_EQ(barrier.SettleCapacity(*lease, {sent.simStep_, effect, true}),
            applied ? SimCapacitySettlement::HELD : SimCapacitySettlement::RELEASED);
        EXPECT_FALSE(admission.HasUnsettledAdmissions());
        EXPECT_FALSE(ports.simOwner_.StopAndDrain());
        ports.simEnded_ = true;
        ports.simOwner_.AcceptDeviceResult({sent.simStep_, sent.simSession_, effect, 0});
        EXPECT_TRUE(ports.simOwner_.StopAndDrain());
        EXPECT_EQ(ports.simResults_, (std::vector<int32_t> {0, ERRORS.simRadioFailure_}));
        EXPECT_EQ(ports.simReleases_, 1u);
        EXPECT_EQ(barrier.ReadCapacityOccupant(ports.simSlot_).has_value(), applied);
        if (applied) {
            CheckOccupancyReplacement(barrier, admission, candidate, lease->simFence_);
        }
    }
}
} // namespace
} // namespace OHOS::Telephony::MultiSim::Test
