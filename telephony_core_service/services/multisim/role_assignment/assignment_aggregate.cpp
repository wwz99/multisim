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
// Parameter and projection admission is implemented here; Radio switching and business retry are owned elsewhere.

#include "role_assignment/assignment_aggregate.h"

namespace OHOS::Telephony::MultiSim {
bool SimAssignmentAggregate::AcceptRoleSelection(const SimRoleSelection &selection, uint64_t expectedAssignmentRevision)
{
    if (selection.simRole_ == SimDefaultRole::Data || expectedAssignmentRevision != simAssignmentRevision_) {
        return false;
    }
    (selection.simRole_ == SimDefaultRole::Voice ? simVoiceRoleSelection_ : simSmsRoleSelection_) = selection;
    ++simAssignmentRevision_;
    return true;
}

std::optional<SimRoleSelection> SimAssignmentAggregate::ReadRoleSelection(SimDefaultRole role) const
{
    if (role == SimDefaultRole::Data) {
        if (!simLastDataSelection_) {
            return std::nullopt;
        }
        return SimRoleSelection {role, simLastDataSelection_->second, simLastDataSelection_->second};
    }
    return role == SimDefaultRole::Voice ? simVoiceRoleSelection_ : simSmsRoleSelection_;
}

bool SimAssignmentAggregate::AdmitRoleWriteSet(uint64_t ownerToken, uint32_t members)
{
    if (members == 0) {
        return false;
    }
    for (const auto &[owner, held] : simRoleWriteOwners_) {
        if (owner != ownerToken && (held & members) != 0) {
            return false;
        }
    }
    auto found = simRoleWriteOwners_.find(ownerToken);
    if (found != simRoleWriteOwners_.end() && (found->second & members) != members) {
        return false;
    }
    simRoleWriteOwners_[ownerToken] = members;
    return true;
}

bool SimAssignmentAggregate::ReleaseRoleWriteSet(uint64_t ownerToken, uint32_t members)
{
    const auto found = simRoleWriteOwners_.find(ownerToken);
    if (found == simRoleWriteOwners_.end() || (found->second & members) != members) {
        return false;
    }
    found->second &= ~members;
    if (found->second == 0) {
        simRoleWriteOwners_.erase(found);
    }
    return true;
}

bool SimAssignmentAggregate::OwnsRoleWriteSet(uint64_t ownerToken, uint32_t members) const
{
    const auto found = simRoleWriteOwners_.find(ownerToken);
    return found != simRoleWriteOwners_.end() && (found->second & members) == members;
}

SimTransitionAdmission SimAssignmentAggregate::AdmitTransitionWithRoleWriteSet(const SimSlotDescriptor &target,
    uint64_t transitionToken, uint32_t members)
{
    if (!target.simRadioDomain_) {
        return SimTransitionAdmission::UnknownResourceDomain;
    }
    const auto found = simTransitions_.find(*target.simRadioDomain_);
    if (found != simTransitions_.end() && found->second.simPhase_ != SimTransitionPhase::Completed &&
        found->second.simPhase_ != SimTransitionPhase::Failed) {
        return SimTransitionAdmission::DomainBusy;
    }
    if (!AdmitRoleWriteSet(transitionToken, members)) {
        return SimTransitionAdmission::DomainBusy;
    }
    simTransitions_[*target.simRadioDomain_] = SimAssignmentTransition {*target.simRadioDomain_, target.simSlot_,
        transitionToken, SimTransitionPhase::Admitted, 0};
    ++simAssignmentRevision_;
    return SimTransitionAdmission::Admitted;
}

SimTransitionAdmission SimAssignmentAggregate::AdmitTransition(const SimSlotDescriptor &target,
    uint64_t transitionToken)
{
    if (!target.simRadioDomain_) {
        return SimTransitionAdmission::UnknownResourceDomain;
    }
    const auto found = simTransitions_.find(*target.simRadioDomain_);
    if (found != simTransitions_.end() && found->second.simPhase_ != SimTransitionPhase::Completed &&
        found->second.simPhase_ != SimTransitionPhase::Failed) {
        return SimTransitionAdmission::DomainBusy;
    }
    simTransitions_[*target.simRadioDomain_] = SimAssignmentTransition {*target.simRadioDomain_, target.simSlot_,
        transitionToken, SimTransitionPhase::Admitted, 0};
    ++simAssignmentRevision_;
    return SimTransitionAdmission::Admitted;
}

bool SimAssignmentAggregate::AcceptTransitionPhase(const SimRadioDomainId &domain, uint64_t transitionToken,
    SimTransitionPhase expected, SimTransitionPhase next)
{
    auto found = simTransitions_.find(domain);
    if (found == simTransitions_.end() || found->second.simTransitionToken_ != transitionToken ||
        found->second.simPhase_ != expected) {
        return false;
    }
    found->second.simPhase_ = next;
    ++simAssignmentRevision_;
    return true;
}

bool SimAssignmentAggregate::IsSwitchInProgress(const SimRadioDomainId &domain) const
{
    const auto found = simTransitions_.find(domain);
    return found != simTransitions_.end() && found->second.simPhase_ != SimTransitionPhase::Completed &&
        found->second.simPhase_ != SimTransitionPhase::Failed &&
        found->second.simPhase_ != SimTransitionPhase::NeedsReconciliation;
}

void SimAssignmentAggregate::AcceptPrimaryParameterProjection(SimSlotId lastPrimary)
{
    simLastPrimarySelection_ = lastPrimary;
    ++simAssignmentRevision_;
}

bool SimAssignmentAggregate::ClaimPrimaryAnnouncement(SimSlotId slot, SimSubscriptionId subscription)
{
    const auto target = std::make_pair(slot, subscription);
    if (simLastPrimaryAnnouncement_ == target) {
        return false;
    }
    simLastPrimaryAnnouncement_ = target;
    return true;
}

/**
 * @brief Records the Data parameter slot independently of whether its account is bound.
 * @param[in] lastData Slot represented by the accepted parameter projection.
 * @param[in] subscription Confirmed subscription for that slot, if known.
 */
void SimAssignmentAggregate::AcceptDataParameterProjection(SimSlotId lastData,
    std::optional<SimSubscriptionId> subscription)
{
    simLastDataSelection_.emplace(lastData, subscription);
    ++simAssignmentRevision_;
}
} // namespace OHOS::Telephony::MultiSim
