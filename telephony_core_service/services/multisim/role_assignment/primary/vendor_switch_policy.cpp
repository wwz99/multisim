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

/** @file Primary compatibility decisions only. Account owns route execution and Device owns Radio observations. */

#include "role_assignment/primary/vendor_switch_policy.h"
#include <set>
#include <utility>

namespace OHOS::Telephony::MultiSim {
namespace {
// Legacy telephony_errors.h codes exposed by the controller's Primary guards.
constexpr int32_t PRIMARY_VSIM_REJECTED = 83886080;
constexpr int32_t PRIMARY_NO_CARD = 83886104;
constexpr int32_t MISSING_SWAP_HOOK = -1;
constexpr uint64_t VENDOR_READY_WAIT_MS = 10000;
} // namespace

int32_t SimDsdsModeState::SetDsdsMode(int32_t mode)
{
    simStoredMode_.store(mode);
    return 0;
}

int32_t SimDsdsModeState::ReadDsdsMode() const
{
    return simReadMode_ == SimDsdsReadMode::SINGLE_SLOT ? DSDS_V2 : simStoredMode_.load();
}

std::variant<int32_t, SimSlotId> PlanM0M2Swap(SimSlotId slot, SimM0M2Availability availability)
{
    if (availability == SimM0M2Availability::NO_CONTROLLER) {
        return LEGACY_PRIMARY_DEVICE_FAILURE;
    }
    if (availability == SimM0M2Availability::NO_EXTENSION) {
        return MISSING_SWAP_HOOK;
    }
    return slot;
}

std::optional<SimPrimaryGuardResult> PlanGuardedPrimarySwitch(const SimPrimaryDecisionFacts &facts,
    const SimPrimaryGuardFacts &guards)
{
    auto plan = PlanPrimarySwitch(facts);
    if (!plan) {
        return std::nullopt;
    }

    // A vendor swap bypasses both VSIM gates. Only the ordinary gate consults the disable query.
    const bool dedicated = plan->simMode_ == SimPrimarySwitchMode::WithoutModemRestart;
    const bool vendor = plan->simMode_ == SimPrimarySwitchMode::VendorRouteMapping;
    if (!vendor && guards.simHandlingVsim_ &&
        (dedicated || guards.simThreeModemVsim_ || guards.simVsimDisabling_ == false)) {
        return PRIMARY_VSIM_REJECTED;
    }
    if (!guards.simCardPresent_) {
        return PRIMARY_NO_CARD;
    }
    return std::move(*plan);
}

std::optional<SimVendorSwitchPlan> PlanVendorSwitch(const SimPrimarySwitchPlan &plan, std::optional<int32_t> mappedSlot)
{
    if (plan.simMode_ != SimPrimarySwitchMode::VendorRouteMapping) {
        return std::nullopt;
    }
    // SetTargetPrimarySlotId schedules a readiness check even when the wrapper supplies -1.
    return SimVendorSwitchPlan {0, mappedSlot.value_or(MISSING_SWAP_HOOK), VENDOR_READY_WAIT_MS};
}

SimPrimaryRecheckPlan PlanMappedPrimaryCheck(const std::optional<SimVendorSwitchPlan> &pending,
    const SimPrimaryRecheckFacts &facts)
{
    // CheckIfNeedSwitchMainSlotId defers before inspecting either the request origin or the saved target.
    constexpr uint64_t recheckDelayMs = 5000;
    if ((facts.simSatelliteSupported_ && facts.simSatelliteEnabled_) || facts.simSlotMappingInProgress_) {
        return {SimPrimaryRecheckAction::DEFER, recheckDelayMs};
    }
    if (!facts.simUserSet_ && pending && pending->simPendingTarget_ >= 0) {
        return {SimPrimaryRecheckAction::CONSUME_AS_USER_REQUEST, 0};
    }
    return {SimPrimaryRecheckAction::CONTINUE_DEFAULT_SELECTION, 0};
}

std::optional<SimBindingRef> SelectMappedPrimaryTarget(const SimVendorSwitchPlan &pending,
    const SimSlotCatalog &catalog, const SimMappedPrimaryTarget &expected, const SimPrimaryTargetFacts &current,
    const SimPrimaryRadioObservation &radio)
{
    const SimSlotId slot {pending.simPendingTarget_};
    const auto *target = catalog.Find(slot);
    if (pending.simLegacyResult_ != 0 || pending.simPendingTarget_ < 0 || !target || !target->simRadioDomain_ ||
        !current.simActive_ || current.simIccid_.empty() || !(current.simBinding_ == expected.simBinding_) ||
        !(current.simBinding_.simSlot_ == slot) || !(radio.simSlot_ == slot) || radio.simObservationRevision_ == 0 ||
        !radio.simCurrentModemId_ || *radio.simCurrentModemId_ < 0 || !radio.simRouting_ ||
        radio.simVendorMappingRequired_) {
        return std::nullopt;
    }

    // A protocol route can differ from its logical slot. Match the native member and its own revision.
    const auto &routing = *radio.simRouting_;
    std::set<uint32_t> members;
    std::set<SimSlotId> routes;
    bool found = false;
    for (const auto &member : routing.simMembers_) {
        if (member.simRouteRevision_ == 0 || !catalog.Find(member.simRoute_) ||
            !members.insert(member.simNativeMember_).second || !routes.insert(member.simRoute_).second) {
            return std::nullopt;
        }
        if (member.simNativeMember_ != routing.simTargetMember_) {
            continue;
        }
        if (!member.MatchesRoute(expected.simRoute_)) {
            return std::nullopt;
        }
        found = true;
    }
    return found ? std::optional<SimBindingRef> {current.simBinding_} : std::nullopt;
}
} // namespace OHOS::Telephony::MultiSim
