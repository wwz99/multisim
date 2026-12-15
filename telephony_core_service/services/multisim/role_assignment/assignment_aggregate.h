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

#ifndef OHOS_TELEPHONY_MULTISIM_ASSIGNMENT_DOMAIN_ASSIGNMENT_AGGREGATE_H
#define OHOS_TELEPHONY_MULTISIM_ASSIGNMENT_DOMAIN_ASSIGNMENT_AGGREGATE_H

#include <map>
#include <optional>
#include "infrastructure/assembly/slot_catalog.h"
#include "role_assignment/role_selection.h"

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Internal phase of a Primary/default-role transition.
 *
 * NeedsReconciliation is distinct from a failed phase: it preserves the original
 * ownership and blocks same-domain bypass until the device or Store effect is
 * qualified.
 */
enum class SimTransitionPhase { Admitted, ParametersWritten, DevicePending, Reconciling,
    NeedsReconciliation, Completed, Failed };
/** @brief One admitted transition in a Radio domain, qualified by its request token. */
struct SimAssignmentTransition {
    /** @brief Shared Radio resource domain used for conflict admission. */
    SimRadioDomainId simDomain_;
    /** @brief Requested Primary slot. */
    SimSlotId simTarget_;
    /** @brief Request token that prevents a late result from advancing a replacement transition. */
    uint64_t simTransitionToken_;
    /** @brief Current owner state for this domain. */
    SimTransitionPhase simPhase_;
    /** @return True when the transition no longer keeps its Radio domain from a new one. */
    bool Ended() const
    { return simPhase_ == SimTransitionPhase::Completed || simPhase_ == SimTransitionPhase::Failed; }
};
/** @brief Outcome of admitting a transition into its Radio domain. */
enum class SimTransitionAdmission { Admitted, DomainBusy, UnknownResourceDomain };
/** @brief Bit members used by the aggregate to serialize overlapping role writes. */
enum SimRoleWriteMember : uint32_t {
    kUserPreference = 1u << 0,
    kPrimaryParameters = 1u << 1,
    kPrimaryNotification = 1u << 2,
    kDataParameters = 1u << 3,
    kDataNotification = 1u << 4,
    kVoiceParameters = 1u << 5,
    kSmsParameters = 1u << 6,
};
/** @brief Data slot and notification write members. */
inline constexpr uint32_t kDefaultDataWriteSet = kDataParameters | kDataNotification;
/** @brief Full Primary role write set, including preference and Data projection. */
inline constexpr uint32_t kPrimaryRoleWriteSet = kUserPreference | kPrimaryParameters | kPrimaryNotification |
    kDataParameters | kDataNotification;
/**
 * @brief Assignment owner's in-memory projection, transition, and write-set state.
 *
 * Primary, Data, Voice and SMS selections are stored in shared parameters and account rows, so two requests can
 * overwrite each other even when they set different roles. A request therefore reserves every member it is going to
 * write before the first write, and a conflicting request is refused instead of being interleaved. The reservation
 * outlives the caller when a write or device effect is still unknown.
 *
 * The aggregate is a non-thread-safe value owned behind SimAssignmentService's
 * commit mutex. It admits one live transition per Radio domain, reserves
 * overlapping role write members, and records accepted projections. Tokens and
 * expected phases protect late callbacks from mutating replacement requests.
 */
class SimAssignmentAggregate final {
public:
    /**
     * @brief Accepts a Voice or SMS selection at the expected revision.
     * @return True when the role is supported and revision qualification succeeds.
     */
    bool AcceptRoleSelection(const SimRoleSelection &selection, uint64_t expectedAssignmentRevision);
    /** @brief Reads a role projection; Data is derived from the last accepted Data selection. */
    std::optional<SimRoleSelection> ReadRoleSelection(SimDefaultRole role) const;
    /**
     * @brief Atomically reserves the Radio domain of the target and the role members that the switch will write.
     * @param[in] target Slot that becomes Primary.
     * @param[in] transitionToken Request token; a token that already holds all the members may start its transition.
     * @param[in] members Role write members from SimRoleWriteMember.
     * @return DomainBusy when either part is held by another request. Nothing is reserved in that case.
     */
    SimTransitionAdmission AdmitTransitionWithRoleWriteSet(const SimSlotDescriptor &target, uint64_t transitionToken,
        uint32_t members);
    /** @brief Reserves non-overlapping role write members for an owner token. */
    bool AdmitRoleWriteSet(uint64_t ownerToken, uint32_t members);
    /** @brief Releases exactly the members still owned by a token. */
    bool ReleaseRoleWriteSet(uint64_t ownerToken, uint32_t members);
    /** @brief Returns whether a token owns every requested write member. */
    bool OwnsRoleWriteSet(uint64_t ownerToken, uint32_t members) const;
    /** @brief Advances a token-qualified transition from the expected phase. */
    bool AcceptTransitionPhase(const SimRadioDomainId &domain, uint64_t transitionToken,
        SimTransitionPhase expected, SimTransitionPhase next);
    /** @brief Returns whether a domain has nonterminal in-progress work. */
    bool IsSwitchInProgress(const SimRadioDomainId &domain) const;
    /** @brief Records an accepted Primary parameter projection. */
    void AcceptPrimaryParameterProjection(SimSlotId lastPrimary);
    /** @brief Claims a duplicate-suppressed Primary notification for a slot/subscription pair. */
    bool ClaimPrimaryAnnouncement(SimSlotId slot, SimSubscriptionId subscription);
    /** @brief Records an accepted default-Data projection. */
    void AcceptDataParameterProjection(SimSlotId lastData, std::optional<SimSubscriptionId> subscription);
    /** @brief Reads the last accepted Primary slot, if any. */
    std::optional<SimSlotId> ReadLastPrimary() const { return simLastPrimarySelection_; }
    /** @brief Reads the slot part of the last accepted Data projection, if any. */
    std::optional<SimSlotId> ReadLastData() const
    { return simLastDataSelection_ ? std::make_optional(simLastDataSelection_->first) : std::nullopt; }
    /** @brief Reads a copy of one domain transition, if present. */
    std::optional<SimAssignmentTransition> ReadTransition(const SimRadioDomainId &domain) const
    {
        const auto found = simTransitions_.find(domain);
        return found == simTransitions_.end() ? std::nullopt : std::make_optional(found->second);
    }
    /** @brief Reads the assignment revision incremented by accepted projections/transitions. */
    uint64_t Revision() const { return simAssignmentRevision_; }
private:
    /** @brief Accepted Voice preference/effective projection. */
    std::optional<SimRoleSelection> simVoiceRoleSelection_;
    /** @brief Accepted SMS preference/effective projection. */
    std::optional<SimRoleSelection> simSmsRoleSelection_;
    /** @brief Optimistic concurrency revision for aggregate mutations. */
    uint64_t simAssignmentRevision_ {0};
    /** @brief Live and retained terminal transitions indexed by Radio domain. */
    std::map<SimRadioDomainId, SimAssignmentTransition> simTransitions_;
    /** @brief Write-member bitsets indexed by the unique owner/request token. */
    std::map<uint64_t, uint32_t> simRoleWriteOwners_;
    /** @brief Last accepted Primary parameter slot. */
    std::optional<SimSlotId> simLastPrimarySelection_;
    /** @brief Last slot/subscription pair for which Primary notification was claimed. */
    std::optional<std::pair<SimSlotId, SimSubscriptionId>> simLastPrimaryAnnouncement_;
    /** @brief Last accepted default-Data slot and subscription. */
    std::optional<std::pair<SimSlotId, std::optional<SimSubscriptionId>>> simLastDataSelection_;
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_ASSIGNMENT_DOMAIN_ASSIGNMENT_AGGREGATE_H
