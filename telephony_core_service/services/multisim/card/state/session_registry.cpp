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
/** @file Tracks Card sessions and pending effects within a caller-serialized execution domain. */
#include "card/state/session_registry.h"
#include <algorithm>

namespace OHOS::Telephony::MultiSim {
namespace {
/** @brief Compares the complete original request/step/attempt identity. */
bool SameStep(const SimStepRef &left, const SimStepRef &right)
{
    return left == right;
}
/** @brief Compares slot and application key without substituting slot identity for an account. */
bool SameApplication(const SimCardApplicationTarget &left, const SimCardApplicationTarget &right)
{
    return left.simSlot_ == right.simSlot_ && left.simApplicationKey_ == right.simApplicationKey_;
}
/** @brief Compares the runtime epoch, application, and exact session generation. */
bool SameSession(const SimSessionRef &left, const SimSessionRef &right)
{
    return left.simEpoch_ == right.simEpoch_ && SameApplication(left.simApplication_, right.simApplication_) &&
        left.simSessionGeneration_ == right.simSessionGeneration_;
}
}

std::optional<SimSessionRef> SimSessionRegistry::Current(SimCardApplicationTarget target) const
{
    const auto found = simSessionsByApplication_.find({target.simSlot_, target.simApplicationKey_});
    return found == simSessionsByApplication_.end() ? std::nullopt :
                                                      std::optional<SimSessionRef>(found->second.simSession_);
}

std::optional<SimSessionRef> SimSessionRegistry::PhysicalSource(SimSlotId slot) const
{
    auto entry = simSessionsByApplication_.lower_bound({slot, {}});
    if (entry == simSessionsByApplication_.end() || !(entry->first.simSlot_ == slot)) {
        return std::nullopt;
    }
    const auto source = entry->second.simSession_;
    ++entry;
    if (entry != simSessionsByApplication_.end() && entry->first.simSlot_ == slot) {
        return std::nullopt;
    }
    return source;
}

bool SimSessionRegistry::HasVerifiedSession(SimSlotId slot) const
{
    const auto first = simSessionsByApplication_.lower_bound({slot, {}});
    return first != simSessionsByApplication_.end() && first->first.simSlot_ == slot;
}

bool SimSessionRegistry::StillCurrent(const SimSessionRef &session) const
{
    const auto current = Current(session.simApplication_);
    return session.simEpoch_ == simRuntimeEpoch_ && current && SameSession(*current, session);
}

bool SimSessionRegistry::MayPublishVerifiedSession(const SimSessionRef &session) const
{
    if (session.simEpoch_ != simRuntimeEpoch_ || session.simSessionGeneration_ == 0) {
        return false;
    }
    const ApplicationKey key {session.simApplication_.simSlot_, session.simApplication_.simApplicationKey_};
    const auto generation = simGenerations_.find(key);
    if (generation != simGenerations_.end() && session.simSessionGeneration_ <= generation->second) {
        return StillCurrent(session); // Only the exact current session may be idempotently republished.
    }
    return true;
}

bool SimSessionRegistry::PublishApplicationSession(const SimSessionRef &session)
{
    return PublishSession(session, false);
}

bool SimSessionRegistry::IdentityPublished(const SimSessionRef &session) const
{
    const auto found = simSessionsByApplication_.find(
        {session.simApplication_.simSlot_, session.simApplication_.simApplicationKey_});
    return found != simSessionsByApplication_.end() && found->second.simSession_ == session &&
        found->second.simIdentityPublished_;
}

void SimSessionRegistry::WithdrawPublishedIdentity(const SimSessionRef &session)
{
    if (StillCurrent(session)) {
        simSessionsByApplication_.at({session.simApplication_.simSlot_, session.simApplication_.simApplicationKey_})
            .simIdentityPublished_ = false;
    }
}

std::optional<SimPhysicalCardUpdate> SimSessionRegistry::ObservePhysicalCard(SimSlotId slot, uint64_t sequence,
    SimPhysicalIccStatus raw, SimPhysicalCardType type, const std::optional<SimSessionRef> &source)
{
    // A source session binds a physical observation to the exact current
    // application. Source-free observations are accepted only for a verified
    // empty-slot absence path.
    if (slot.simLegacySlotId_ < 0 || sequence == 0) {
        return std::nullopt;
    }
    if (source) {
        if (!(source->simApplication_.simSlot_ == slot) || !StillCurrent(*source)) {
            return std::nullopt;
        }
    } else if (raw != SimPhysicalIccStatus::Absent || type != SimPhysicalCardType::Unknown ||
        HasVerifiedSession(slot)) {
        return std::nullopt;
    }
    const auto found = simPhysicalCards_.find(slot);
    const auto *prior = found == simPhysicalCards_.end() ? nullptr : &found->second;
    // Sequence regression, or a still-current different source, cannot replace
    // the ordered physical observation.
    if (prior && (sequence <= prior->simSequence_ ||
        (prior->simSource_ && !(prior->simSource_ == source) && StillCurrent(*prior->simSource_)))) {
        return std::nullopt;
    }
    if (type != SimPhysicalCardType::Unknown && type != SimPhysicalCardType::Sim &&
        type != SimPhysicalCardType::Usim) {
        return std::nullopt;
    }

    SimPhysicalCardStatus status {raw, SimPublicCardState::Unknown, type, SimPhysicalLockReason::None};
    switch (raw) {
        case SimPhysicalIccStatus::Unknown: break;
        case SimPhysicalIccStatus::Absent: status.simState_ = SimPublicCardState::Absent; break;
        case SimPhysicalIccStatus::Ready: status.simState_ = SimPublicCardState::Ready; break;
        case SimPhysicalIccStatus::Pin:
            status.simState_ = SimPublicCardState::Locked;
            status.simReason_ = SimPhysicalLockReason::Pin;
            break;
        case SimPhysicalIccStatus::Puk:
            status.simState_ = SimPublicCardState::Locked;
            status.simReason_ = SimPhysicalLockReason::Puk;
            break;
        default: return std::nullopt;
    }
    const bool rawChanged = prior ? prior->simStatus_.simRaw_ != raw : raw != SimPhysicalIccStatus::Unknown;
    const bool typeChanged = prior ? prior->simStatus_.simType_ != type :
        type != SimPhysicalCardType::Unknown;
    if (prior && prior->simSource_ == source && !rawChanged) {
        // Preserve an intervening PIN/PUK result only within its source session.
        status.simState_ = prior->simStatus_.simState_;
    }
    const auto internalLock = status.simState_ == SimPublicCardState::Locked ? SimCardLockState::Locked :
        status.simState_ == SimPublicCardState::NotReady ? SimCardLockState::NotReady : SimCardLockState::Unknown;
    auto *session = source ?
        &simSessionsByApplication_.at({source->simApplication_.simSlot_, source->simApplication_.simApplicationKey_}) :
        nullptr;
    simPhysicalCards_.insert_or_assign(slot, ObservedSlot {source, sequence, status});
    if (session) {
        session->simLockState_ = internalLock;
    }
    return SimPhysicalCardUpdate {typeChanged, rawChanged ? std::make_optional(status) : std::nullopt};
}

std::optional<SimPhysicalCardStatus> SimSessionRegistry::ReadPhysicalCard(SimSlotId slot) const
{
    const auto found = simPhysicalCards_.find(slot);
    if (found == simPhysicalCards_.end()) {
        return std::nullopt;
    }
    const auto &observed = found->second;
    if (observed.simStatus_.Present() && (!observed.simSource_ || !StillCurrent(*observed.simSource_))) {
        return std::nullopt;
    }
    return found->second.simStatus_;
}

bool SimSessionRegistry::ObservePinLocked(const SimSessionRef &session)
{
    if (!StillCurrent(session)) {
        return false;
    }
    simSessionsByApplication_.at({session.simApplication_.simSlot_, session.simApplication_.simApplicationKey_})
        .simLockState_ = SimCardLockState::Locked;
    return true;
}

std::optional<bool> SimSessionRegistry::AcceptPinUnlock(const SimSessionRef &session)
{
    if (!StillCurrent(session)) {
        return std::nullopt;
    }
    auto &state = simSessionsByApplication_
                      .at({session.simApplication_.simSlot_, session.simApplication_.simApplicationKey_})
                      .simLockState_;
    if (state != SimCardLockState::Locked) {
        return false;
    }
    // A successful unlock moves the internal state away from Locked. Public card
    // state stays paired with the original physical source when that source remains.
    state = SimCardLockState::NotReady;
    const auto physical = simPhysicalCards_.find(session.simApplication_.simSlot_);
    if (physical != simPhysicalCards_.end() && physical->second.simSource_ == session &&
        physical->second.simStatus_.simState_ == SimPublicCardState::Locked) {
        physical->second.simStatus_.simState_ = SimPublicCardState::NotReady;
    }
    return true;
}

std::optional<SimCardLockState> SimSessionRegistry::ReadLockState(const SimSessionRef &session) const
{
    if (!StillCurrent(session)) {
        return std::nullopt;
    }
    return simSessionsByApplication_.at({session.simApplication_.simSlot_, session.simApplication_.simApplicationKey_})
        .simLockState_;
}

bool SimSessionRegistry::PublishVerifiedSession(const SimSessionRef &session)
{
    return PublishSession(session, true);
}

bool SimSessionRegistry::PublishSession(const SimSessionRef &session, bool identityPublished)
{
    if (!MayPublishVerifiedSession(session)) {
        return false;
    }
    const ApplicationKey key {session.simApplication_.simSlot_, session.simApplication_.simApplicationKey_};
    if (StillCurrent(session)) {
        if (identityPublished) {
            simSessionsByApplication_.at(key).simIdentityPublished_ = true;
        }
        return true;
    }
    // Publication and terminal generation replacement are one registry-domain
    // operation; invalidation retains the generation map entry.
    const SessionEntry candidate {session, identityPublished};
    simGenerations_.try_emplace(key, 0);
    simSessionsByApplication_.insert_or_assign(key, candidate);
    simGenerations_.at(key) = session.simSessionGeneration_;
    return true;
}

void SimSessionRegistry::InvalidateForVerifiedReplacement(const SimSessionRef &oldSession)
{
    if (StillCurrent(oldSession)) {
        simSessionsByApplication_.erase(
            {oldSession.simApplication_.simSlot_, oldSession.simApplication_.simApplicationKey_});
    }
}

bool SimSessionRegistry::RegisterExpectedTransition(const SimExpectedTransition &expected)
{
    if (!StillCurrent(expected.simOldSession_) || expected.simConsumed_ || expected.simMonotonicDeadline_ == 0 ||
        expected.simWaitEnded_ || expected.simStep_.simRequest_.simEpoch_ != simRuntimeEpoch_ ||
        expected.simStep_.simRequest_.simOwner_ == SimRequestOwner::Unspecified ||
        expected.simStep_.simRequest_.simValue_ == 0 || expected.simAffected_.empty()) {
        return false;
    }
    // A duplicate cannot extend the budget or reopen advancement eligibility.
    const auto duplicate = std::find_if(simExpected_.begin(), simExpected_.end(), [&](const auto &item) {
        return SameStep(item.simStep_, expected.simStep_);
    });
    if (duplicate != simExpected_.end()) {
        return false;
    }
    auto registered = expected;
    registered.simWaitEnded_ = false;
    simExpected_.push_back(registered);
    return true;
}

bool SimSessionRegistry::CancelExpectedConfirmedNotSent(const SimStepRef &origin)
{
    const auto found = std::find_if(simExpected_.begin(), simExpected_.end(), [&](const auto &item) {
        return SameStep(item.simStep_, origin);
    });
    if (found == simExpected_.end() || found->simEffect_ != SimEffectKnowledge::NotSent) {
        return false;
    }
    simExpected_.erase(found);
    return true;
}

void SimSessionRegistry::EndExpectedWait(const SimStepRef &origin, SimEffectKnowledge effect)
{
    const auto found = std::find_if(simExpected_.begin(), simExpected_.end(), [&](const auto &item) {
        return SameStep(item.simStep_, origin);
    });
    if (found == simExpected_.end()) {
        return;
    }
    if (effect == SimEffectKnowledge::NotSent || effect == SimEffectKnowledge::Rejected ||
        effect == SimEffectKnowledge::ConfirmedNotApplied) {
        simExpected_.erase(found);
    } else {
        // Unknown or retained effects end only the wait. Bounded reconciliation
        // remains available without restoring old request advancement authority.
        found->simWaitEnded_ = true;
        found->simEffect_ = effect;
    }
}

size_t SimSessionRegistry::ExpireExpectedTransitions(uint64_t monotonicNow)
{
    const auto previous = simExpected_.size();
    simExpected_.erase(std::remove_if(simExpected_.begin(), simExpected_.end(), [&](const auto &item) {
        return item.simMonotonicDeadline_ <= monotonicNow;
    }), simExpected_.end());
    return previous - simExpected_.size();
}

std::optional<SimExpectedContinuation> SimSessionRegistry::AcceptExpectedContinuation(
    const SimTransitionEvidence &evidence)
{
    const auto found = std::find_if(simExpected_.begin(), simExpected_.end(), [&](const auto &item) {
        return SameStep(item.simStep_, evidence.simOrigin_);
    });
    if (found == simExpected_.end()) {
        return std::nullopt;
    }
    if (evidence.simObservedAt_ >= found->simMonotonicDeadline_) {
        simExpected_.erase(found);
        return std::nullopt;
    }
    if (!evidence.simProtocolOrCorrelatedRequeryProvesCause_ || evidence.simCause_ != found->simAllowedCause_ ||
        !evidence.simObservedSession_ || evidence.simObservedSession_->simEpoch_ != simRuntimeEpoch_ ||
        (found->simExpectedIdentity_ && found->simExpectedIdentity_ != evidence.simVerifiedIdentity_) ||
        (SameApplication(evidence.simObservedSession_->simApplication_, found->simOldSession_.simApplication_) &&
         evidence.simObservedSession_->simSessionGeneration_ <= found->simOldSession_.simSessionGeneration_)) {
        return std::nullopt;
    }
    const auto affected = std::find_if(
        found->simAffected_.begin(), found->simAffected_.end(), [&](const auto &application) {
        return SameApplication(application, evidence.simObservedSession_->simApplication_);
    });
    if (affected == found->simAffected_.end() || !StillCurrent(*evidence.simObservedSession_)) {
        return std::nullopt;
    }
    SimExpectedContinuation accepted {*evidence.simObservedSession_, !found->simWaitEnded_};
    // Expectations are single-use: consuming one cannot reopen old EF records or
    // repeat the original request continuation.
    simExpected_.erase(found);
    return accepted;
}
} // namespace OHOS::Telephony::MultiSim
