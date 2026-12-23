// SPDX-License-Identifier: Apache-2.0
#ifndef SIM_TEST_IDENTITY_SLOT_COMPATIBILITY_SCENARIO_H
#define SIM_TEST_IDENTITY_SLOT_COMPATIBILITY_SCENARIO_H

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

#include "behavior_trace.h"

namespace SimGuard {
/** @brief Physical placement and activation supplied at the card and Provider boundaries. */
struct IdentitySlotTestScenario {
    const char *simName_;
    int32_t simSlotForSeven_;
    int32_t simSlotForOneOhOne_;
    std::array<int32_t, 3> simExpectedSlots_;
    std::array<int32_t, 4> simExpectedIdentities_;
};

inline constexpr int32_t FIRST_SPARSE_ID = 7;
inline constexpr int32_t SECOND_SPARSE_ID = 101;
inline constexpr const char *FIRST_SPARSE_ICCID = "8900000000000000007";
inline constexpr const char *SECOND_SPARSE_ICCID = "8900000000000000101";
// These results were captured from the production Legacy queries in the Host fixture.
inline constexpr IdentitySlotTestScenario g_simIdentityPlacements[] = {
    {"active-and-inactive", 0, 1, {0, -1, -1}, {7, 101, -1, -1}},
    {"active-card-removed", -1, 1, {-1, -1, -1}, {-1, 101, -1, -1}},
    {"active-card-rebound", 1, -1, {1, -1, -1}, {-1, 7, -1, -1}},
};

/**
 * @brief Records signed identity and slot queries after each physical placement.
 * @param[in] side Backend producing the trace.
 * @param[in] place Applies card placement and waits until the backend can be queried.
 * @param[in] getSlot Resolves a legacy subscription ID through the production query.
 * @param[in] getIdentity Resolves a legacy slot through the production query.
 * @param[in] realCount Reads the backend's caller-visible SIM count.
 */
template<typename Place, typename GetSlot, typename GetIdentity, typename RealCount>
void ExerciseIdentitySlotCompatibility(BehaviorSide side, Place place, GetSlot getSlot, GetIdentity getIdentity,
    RealCount realCount)
{
    BehaviorTrace trace(side);
    constexpr std::array<int32_t, 3> identities {FIRST_SPARSE_ID, SECOND_SPARSE_ID, 42};
    constexpr std::array<int32_t, 4> slots {0, 1, -1, 99};
    for (const auto &placement : g_simIdentityPlacements) {
        ASSERT_TRUE(place(placement)) << placement.simName_;
        const std::string row = placement.simName_;
        const std::string input = "active7@" + std::to_string(placement.simSlotForSeven_) + ",inactive101@" +
            std::to_string(placement.simSlotForOneOhOne_);
        for (std::size_t index = 0; index < identities.size(); ++index) {
            const int32_t identity = identities[index];
            const std::string key = "/GetSlotId(" + std::to_string(identity) + ")";
            trace.Check(row + key, input + key, std::to_string(placement.simExpectedSlots_[index]),
                std::to_string(getSlot(identity)));
        }
        for (std::size_t index = 0; index < slots.size(); ++index) {
            const int32_t slot = slots[index];
            const std::string key = "/GetSimId(" + std::to_string(slot) + ")";
            trace.Check(row + key, input + key, std::to_string(placement.simExpectedIdentities_[index]),
                std::to_string(getIdentity(slot)));
        }
        trace.Check(row + "/GetRealSimCount", input + "/GetRealSimCount", "2", std::to_string(realCount()));
    }
    trace.Publish(0, 0xCFD0D1583C71F92BULL);
}

/**
 * @brief Observes configured capacity separately from the slots accepted by the initialized backend.
 * @param[in] side Backend producing the trace.
 * @param[in] maxCount Reads maximum SIM capacity for the two-slot Host configuration.
 * @param[in] acceptsSlot Reports whether the backend accepts the signed slot argument.
 */
template<typename MaxCount, typename AcceptsSlot>
void ExerciseConfiguredSlotCompatibility(BehaviorSide side, MaxCount maxCount, AcceptsSlot acceptsSlot)
{
    BehaviorTrace trace(side);
    constexpr std::array<int32_t, 6> slots {-1, 0, 1, 2, 3, 99};
    constexpr std::array<bool, 6> accepted {false, true, true, true, false, false};
    trace.Check("configured-count", "configured=2,manager-slots=0|1|2", "2", std::to_string(maxCount()));
    for (std::size_t index = 0; index < slots.size(); ++index) {
        const auto input = "slot=" + std::to_string(slots[index]);
        trace.Check("accepts-" + input, "configured=2,manager-slots=0|1|2," + input,
            std::to_string(accepted[index]), std::to_string(acceptsSlot(slots[index])));
    }
    trace.Publish(0, 0xBEA54606C4CBC0A4ULL);
}
} // namespace SimGuard
#endif
