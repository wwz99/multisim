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

/** @file Drives the Card session registry with the personalization lock statuses (LD-03). */
#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <optional>
#include <string>

#include "card/state/session_registry.h"
#include "../../shared/personalized_lock_scenario.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
using namespace SimGuard;

/** @brief Oracle sink that records only production-emitted card state/type changes. */
struct RecordingPersonalizedLockUpdates {
    int simStates_ = 0;
    int simTypes_ = 0;
    std::optional<SimPhysicalCardStatus> simLastState_;

    void Accept(const SimPhysicalCardUpdate &update)
    {
        simTypes_ += update.simTypeChanged_;
        if (update.simStateChanged_) {
            simLastState_ = update.simStateChanged_;
            ++simStates_;
        }
    }
};

/** @brief Raw Target status of one personalization lock, ordered as HRilSimState 6..11. */
constexpr SimPhysicalIccStatus RawOf(PersoLock lock)
{
    constexpr SimPhysicalIccStatus raws[] {SimPhysicalIccStatus::PhNetPin, SimPhysicalIccStatus::PhNetPuk,
        SimPhysicalIccStatus::PhNetSubPin, SimPhysicalIccStatus::PhNetSubPuk, SimPhysicalIccStatus::PhSpPin,
        SimPhysicalIccStatus::PhSpPuk};
    return raws[static_cast<int>(lock)];
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP21T01.PersonalizedLockReasonProjection
// business: 个性化锁锁因投影 / Personalization Lock Reason Projection
// preconditions: 已发布应用的 SimSessionRef 与受控原始卡态
// level: component_integration
// entry_type: direct_component
// production_entry: SimSessionRegistry::ObservePhysicalCard
// production_source: card/state/session_registry.cpp
// call_chain: SimSessionRegistry::ObservePhysicalCard
// test_doubles: 无；RecordingPersonalizedLockUpdates 记录生产更新值
// assertions: trace.Check(ph-net-pin/observed) == "1,2,6,2,2,2,2,3" | EXPECT_EQ(status->simReason_, PnPin) | EXPECT_EQ(registry.ReadLockState(source), SimCardLockState::Locked)
// breakpoints: card/state/session_registry.cpp#SimSessionRegistry::ObservePhysicalCard
// coverage_boundary: 产品可信观察、个性化锁解锁入口（P2.3-T02）、查询/通知接线
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP21T01, PersonalizedLockReasonProjection)
{
    constexpr SimRuntimeEpoch epoch {23};
    const SimSessionRef sources[] {{epoch, {SimSlotId {0}, "USIM"}, 1}, {epoch, {SimSlotId {1}, "USIM"}, 1}};
    SimSessionRegistry registry(epoch);
    std::array<RecordingPersonalizedLockUpdates, 2> outputs;
    uint64_t sequence = 0;
    for (const auto &source : sources) {
        ASSERT_TRUE(registry.PublishApplicationSession(source));
        const auto update = registry.ObservePhysicalCard(source.simApplication_.simSlot_, ++sequence,
            SimPhysicalIccStatus::Ready, SimPhysicalCardType::Usim, source);
        ASSERT_TRUE(update);
        outputs.at(source.simApplication_.simSlot_.simLegacySlotId_).Accept(*update);
    }
    ExercisePersonalizedLock(BehaviorSide::Target, [&](const PersoLockStep &step) {
        SCOPED_TRACE(step.simName_);
        const auto &source = sources[1];
        const auto raw = step.simAction_ == PersoLockAction::Ready ? SimPhysicalIccStatus::Ready : RawOf(step.simLock_);
        const auto update = registry.ObservePhysicalCard(source.simApplication_.simSlot_, ++sequence, raw,
            SimPhysicalCardType::Usim, source);
        ASSERT_TRUE(update);
        outputs.at(1).Accept(*update);
    }, [&](int slot) {
        const auto status = registry.ReadPhysicalCard(SimSlotId {slot});
        const auto &output = outputs.at(slot);
        const auto &last = output.simLastState_;
        const auto projected = status.value_or(SimPhysicalCardStatus {SimPhysicalIccStatus::Unknown,
            SimPublicCardState::Unknown, SimPhysicalCardType::Unknown, SimPhysicalLockReason::None});
        return PersoLockRow(status && status->Present(), static_cast<int>(projected.simState_),
            static_cast<int>(projected.simRaw_), static_cast<int>(projected.simType_), output.simStates_,
            last ? static_cast<int>(last->simState_) : -1, last ? static_cast<int>(last->simType_) : -1,
            last ? static_cast<int>(last->simReason_) : -1);
    });
    // [LD-03/mapped] every personalization lock projects Locked with its own reason on the current session.
    for (const auto &fact : kPersoLockFacts) {
        SCOPED_TRACE(fact.simName_);
        const auto update = registry.ObservePhysicalCard(sources[1].simApplication_.simSlot_, ++sequence,
            RawOf(fact.simLock_), SimPhysicalCardType::Usim, sources[1]);
        ASSERT_TRUE(update);
        const auto status = registry.ReadPhysicalCard(SimSlotId {1});
        ASSERT_TRUE(status);
        EXPECT_EQ(static_cast<int>(status->simRaw_), fact.simRaw_);
        EXPECT_EQ(status->simState_, SimPublicCardState::Locked);
        EXPECT_EQ(status->simReason_, static_cast<SimPhysicalLockReason>(fact.simReason_));
        EXPECT_EQ(registry.ReadLockState(sources[1]), SimCardLockState::Locked);
        const auto adjacent = registry.ReadPhysicalCard(SimSlotId {0});
        ASSERT_TRUE(adjacent);
        EXPECT_EQ(adjacent->simState_, SimPublicCardState::Ready);
        EXPECT_EQ(adjacent->simReason_, SimPhysicalLockReason::None);
    }
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP21T01.Pin2RawStatusKeepsUnknownPath
// business: PIN2/PUK2 原始状态保持未知路径 / PIN2 Raw Status Keeps Unknown Path
// preconditions: 已发布应用的 SimSessionRef 与受控原始卡态
// level: component_integration
// entry_type: direct_component
// production_entry: SimSessionRegistry::ObservePhysicalCard
// production_source: card/state/session_registry.cpp
// call_chain: SimSessionRegistry::ObservePhysicalCard
// test_doubles: 无；直接读取 SimSessionRegistry 快照
// assertions: EXPECT_EQ(status->simState_, SimPublicCardState::Unknown) | EXPECT_EQ(registry.ReadLockState(source), SimCardLockState::Unknown) | EXPECT_FALSE(registry.ObservePhysicalCard(slot, 20, static_cast<SimPhysicalIccStatus>(12), SimPhysicalCardType::Usim, source))
// breakpoints: card/state/session_registry.cpp#SimSessionRegistry::ObservePhysicalCard
// coverage_boundary: 产品可信观察、PIN2/PUK2 的解锁入口（P2.3-T01）、查询/通知接线
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP21T01, Pin2RawStatusKeepsUnknownPath)
{
    constexpr SimRuntimeEpoch epoch {24};
    constexpr SimSlotId slot {0};
    const SimSessionRef source {epoch, {slot, "USIM"}, 1};
    SimSessionRegistry registry(epoch);
    ASSERT_TRUE(registry.PublishApplicationSession(source));
    ASSERT_TRUE(registry.ObservePhysicalCard(slot, 1, SimPhysicalIccStatus::Ready, SimPhysicalCardType::Usim, source));
    // [LD-03/unknown] PIN2/PUK2 raw status is accepted without a lock reason, as Legacy sends it down the unknown path.
    for (const auto raw : {SimPhysicalIccStatus::Pin2, SimPhysicalIccStatus::Puk2}) {
        SCOPED_TRACE(static_cast<int>(raw));
        const auto update = registry.ObservePhysicalCard(slot, 10 + static_cast<int>(raw), raw,
            SimPhysicalCardType::Usim, source);
        ASSERT_TRUE(update);
        EXPECT_TRUE(update->simStateChanged_);
        EXPECT_FALSE(update->simTypeChanged_);
        const auto status = registry.ReadPhysicalCard(slot);
        ASSERT_TRUE(status);
        EXPECT_EQ(status->simRaw_, raw);
        EXPECT_EQ(status->simState_, SimPublicCardState::Unknown);
        EXPECT_EQ(status->simReason_, SimPhysicalLockReason::None);
        EXPECT_EQ(registry.ReadLockState(source), SimCardLockState::Unknown);
    }
    // Values outside HRilSimState keep the existing rejection and the last accepted status.
    EXPECT_FALSE(registry.ObservePhysicalCard(slot, 20, static_cast<SimPhysicalIccStatus>(12), SimPhysicalCardType::Usim,
        source));
    EXPECT_FALSE(registry.ObservePhysicalCard(slot, 21, static_cast<SimPhysicalIccStatus>(99), SimPhysicalCardType::Usim,
        source));
    const auto kept = registry.ReadPhysicalCard(slot);
    ASSERT_TRUE(kept);
    EXPECT_EQ(kept->simRaw_, SimPhysicalIccStatus::Puk2);
    EXPECT_EQ(kept->simState_, SimPublicCardState::Unknown);
}
} // namespace
} // namespace OHOS::Telephony::MultiSim
