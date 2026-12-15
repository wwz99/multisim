/*
 * Copyright (c) 2026 multisim contributors.
 * Licensed under the Apache License, Version 2.0 (the "License");
 */
#include "device/resource/resource_radio_runtime.h"

#include <algorithm>
#include <limits>

namespace OHOS::Telephony::MultiSim {
namespace {
/**
 * @brief Returns whether this request is the device-changing UPDATE phase.
 * @param[in] request Candidate radio switch request.
 * @return True for phase 2 of the three-phase protocol.
 */
bool IsUpdate(const SimRadioSwitchRequest &request)
{
    return request.simMode_ == SimPrimarySwitchMode::ThreePhaseProtocol && request.simPhase_ == 2;
}

/**
 * @brief Recognizes the distinct UPDATE error ACK that precedes its NOTIFY completion.
 * @param[in] request Original UPDATE request.
 * @param[in] result Candidate result for that request.
 * @return True only for a non-NOTIFY, non-zero legacy UPDATE result.
 */
bool IsUpdateErrorAck(const SimRadioSwitchRequest &request, const SimRadioSwitchResult &result)
{
    return IsUpdate(request) && !result.simNotify_ && result.simLegacyResult_ != 0;
}

/**
 * @brief Identifies phases that retain the physical lease for the next protocol submission.
 * @param[in] request Candidate protocol request.
 * @return True for three-phase CHECK or UPDATE.
 */
bool IsIntermediateProtocolPhase(const SimRadioSwitchRequest &request)
{
    return request.simMode_ == SimPrimarySwitchMode::ThreePhaseProtocol &&
        (request.simPhase_ == 1 || request.simPhase_ == 2);
}

/**
 * @brief Compares the stable identity that binds all phases and members of one protocol round.
 * @param[in] left First protocol request.
 * @param[in] right Second protocol request.
 * @return True for the same mode, original step request/attempt, session, domain, and member count.
 */
bool SameProtocolRound(const SimRadioSwitchRequest &left, const SimRadioSwitchRequest &right)
{
    return left.simMode_ == SimPrimarySwitchMode::ThreePhaseProtocol && right.simMode_ == left.simMode_ &&
        left.simStep_.simRequest_ == right.simStep_.simRequest_ &&
        left.simStep_.simAttempt_ == right.simStep_.simAttempt_ &&
        left.simProtocolSession_ == right.simProtocolSession_ && left.simDomain_.simKey_ == right.simDomain_.simKey_ &&
        left.simMemberCount_ == right.simMemberCount_;
}

/**
 * @brief Validates that a request contains one complete, unambiguous protocol member set.
 *
 * Native member IDs and routes are both unique, the request names an actual
 * target member, and the declared member count matches the supplied vector.
 *
 * @param[in] request Candidate complete protocol-round request.
 * @return True only for a self-consistent member vector containing the target.
 */
bool HasValidProtocolMemberSet(const SimRadioSwitchRequest &request)
{
    if (request.simRoundMembers_.size() != request.simMemberCount_ || !request.simMember_) {
        return false;
    }
    std::set<uint32_t> nativeIds;
    std::set<SimSlotId> routes;
    for (const auto &member : request.simRoundMembers_) {
        if (!nativeIds.insert(member.simNativeMember_).second || !routes.insert(member.simRoute_).second) {
            return false;
        }
    }
    return std::find(request.simRoundMembers_.begin(), request.simRoundMembers_.end(), *request.simMember_) !=
        request.simRoundMembers_.end();
}
} // namespace

SimResourceRadioRuntime::SimResourceRadioRuntime(SimResourceBarrier &barrier, SimRadioPlatformPort &platform,
    std::vector<SimResourceKey> primaryResources, Mode mode)
    : simPlatformPort_(platform),
      simResourceBarrier_(std::move(primaryResources)),
      simRadioResourceBarrier_(barrier),
      simRuntimeMode_(mode)
{}

bool SimResourceRadioRuntime::Initialize(const SimResourceKey &key, const SimInitialRecoveryEvidence &evidence)
{
    std::lock_guard<std::mutex> guard(simRuntimeMutex_);
    return simRadioResourceBarrier_.AcceptInitialRecoveryEvidence(key, evidence);
}

void SimResourceRadioRuntime::OwnerDeliveryFrame::Begin()
{
    // Begin is called while simRuntimeMutex_ is held. The revision makes a later
    // stop audit retry if delivery activity changed after it unlocked.
    ++simRuntimeOwner_.simOwnerDeliveryFrames_;
    if (simRuntimeOwner_.simOwnerDeliveryRevision_ != std::numeric_limits<uint64_t>::max()) {
        ++simRuntimeOwner_.simOwnerDeliveryRevision_;
    }
    simIsActive_ = true;
}

SimResourceRadioRuntime::OwnerDeliveryFrame::~OwnerDeliveryFrame()
{
    if (simIsActive_) {
        // Returning the frame by RAII covers every Submit/accept/delivery return
        // path and keeps close auditing on the same runtime lock.
        std::lock_guard<std::mutex> guard(simRuntimeOwner_.simRuntimeMutex_);
        --simRuntimeOwner_.simOwnerDeliveryFrames_;
    }
}

bool SimResourceRadioRuntime::LocalOwnerCallbacksDrained() const
{
    // This function requires simRuntimeMutex_. Delivered queue receipts may be
    // retired, while an undelivered shared receipt remains close responsibility.
    simOwnerDeliveryReceipts_.erase(std::remove_if(simOwnerDeliveryReceipts_.begin(), simOwnerDeliveryReceipts_.end(),
        [](const auto &receipt) { return receipt->simDelivered_.load(std::memory_order_acquire); }),
        simOwnerDeliveryReceipts_.end());
    return simOwnerDeliveryFrames_ == 0 && simPendingOwnerDeliveries_.empty() && simOwnerDeliveryReceipts_.empty();
}

bool SimResourceRadioRuntime::OwnerCallbacksDrained(uint64_t *observedActivity) const
{
    return ObserveOwnerCallbacksDrained(observedActivity).value_or(false);
}

std::optional<bool> SimResourceRadioRuntime::ObserveOwnerCallbacksDrained(uint64_t *observedActivity) const
{
    std::unique_lock<std::mutex> guard(simRuntimeMutex_);
    if (simOwnerDeliveryRevision_ == std::numeric_limits<uint64_t>::max() || !LocalOwnerCallbacksDrained()) {
        return false;
    }
    // Locking the weak dispatcher creates only a local strong reference for this
    // audit. The dispatcher is consulted outside simRuntimeMutex_ to avoid holding
    // runtime state across an external callback-domain call.
    const auto dispatch = simRadioOwnerDispatchPort_.lock();
    const auto activity = simOwnerDeliveryRevision_;
    guard.unlock();
    const auto ownerDrained = dispatch ? dispatch->RadioOwnerCallbacksDrained() : std::optional<bool> {};
    if (!ownerDrained) {
        return std::nullopt;
    }
    if (!*ownerDrained) {
        return false;
    }
    // Recheck binding identity, local activity, and the generation captured above.
    // Any delivery transition invalidates this observation rather than being
    // mistaken for a stable close point.
    guard.lock();
    if (simRadioOwnerDispatchPort_.lock() != dispatch || activity != simOwnerDeliveryRevision_ ||
        !LocalOwnerCallbacksDrained()) {
        return false;
    }
    if (observedActivity) {
        *observedActivity = activity;
    }
    return true;
}

SimResourceRadioRuntime::CloseReceipt SimResourceRadioRuntime::ReadCloseReceipt() const
{
    // The receipt is a synchronized snapshot of unresolved Device and Owner
    // responsibility. It records ended protocol rounds separately because their
    // physical lease is already released but business receipt acknowledgement is not.
    std::lock_guard<std::mutex> guard(simRuntimeMutex_);
    CloseReceipt receipt {simOwnerDeliveryRevision_, simOwnerDeliveryFrames_, {}, {}, {}};
    for (const auto &[fence, group] : simGroups_) {
        if (group.simDeviceEnded_) {
            receipt.simEndedRounds_.push_back(group.simLease_.simHolder_);
            continue;
        }
        PendingDeviceWork work {group.simLease_, group.simFirst_.simStep_, group.simFirst_.simProtocolSession_,
            group.simFirst_.simRoundMembers_, {}, group.simQuarantined_};
        for (const auto &[token, command] : simTransmissions_) {
            if (command.simFence_ == fence && !command.simUpdateGroupEnded_) {
                work.simTransmissions_.push_back(token);
            }
        }
        receipt.simDevice_.push_back(std::move(work));
    }
    for (const auto &delivery : simPendingOwnerDeliveries_) {
        receipt.simOwner_.push_back(delivery.ReadReceipt());
    }
    for (const auto &delivery : simOwnerDeliveryReceipts_) {
        if (!delivery->simDelivered_.load(std::memory_order_acquire)) {
            receipt.simOwner_.push_back(delivery->simDelivery_.ReadReceipt());
        }
    }
    return receipt;
}

SimPrimaryRadioObservation SimResourceRadioRuntime::ReadPrimaryRadioObservation(SimSlotId slot) const
{
    // The platform observation is authoritative input, but ambiguous duplicate
    // native members, routes, revisions, or a missing target are removed here
    // rather than interpreted as a valid executable routing fact.
    auto observed = simPlatformPort_.ReadPrimaryRadioObservation(slot);
    if (!observed.simRouting_) {
        return observed;
    }
    std::map<uint32_t, SimRadioProtocolMember> byNativeMember;
    std::set<SimSlotId> routes;
    std::vector<SimRadioProtocolMember> unique;
    for (const auto &member : observed.simRouting_->simMembers_) {
        const auto [existing, inserted] = byNativeMember.emplace(member.simNativeMember_, member);
        if (member.simRouteRevision_ == 0 || member.simRoute_.simLegacySlotId_ < 0 ||
            (inserted && !routes.insert(member.simRoute_).second) || !(existing->second == member)) {
            observed.simRouting_.reset();
            return observed;
        }
        if (inserted) {
            unique.push_back(member);
        }
    }
    if (!byNativeMember.count(observed.simRouting_->simTargetMember_)) {
        observed.simRouting_.reset();
    } else {
        observed.simRouting_->simMembers_ = std::move(unique);
    }
    return observed;
}

bool SimResourceRadioRuntime::SameGroup(const SimRadioSwitchRequest &left, const SimRadioSwitchRequest &right)
{
    return left.simStep_ == right.simStep_ && left.simProtocolSession_ == right.simProtocolSession_ &&
        left.simPhase_ == right.simPhase_ && left.simMode_ == right.simMode_ &&
        left.simDomain_.simKey_ == right.simDomain_.simKey_ && left.simMemberCount_ == right.simMemberCount_;
}

bool SimResourceRadioRuntime::SameBinding(const SimRadioSwitchRequest &request, const SimRadioSwitchResult &result)
{
    return (!request.simExpectedBinding_ && !result.simExpectedBinding_) ||
        (request.simExpectedBinding_ && result.simExpectedBinding_ &&
         request.simExpectedBinding_->simSubscription_ == result.simExpectedBinding_->simSubscription_ &&
         request.simExpectedBinding_->simSlot_ == result.simExpectedBinding_->simSlot_ &&
         request.simExpectedBinding_->simBindingRevision_ == result.simExpectedBinding_->simBindingRevision_);
}

bool SimResourceRadioRuntime::SameCommand(const SimRadioSwitchRequest &request, const SimRadioSwitchResult &result)
{
    return result.simStep_ == request.simStep_ && result.simMemberSlot_ == request.simTarget_ &&
        SameBinding(request, result) && result.simProtocolSession_ == request.simProtocolSession_ &&
        result.simPhase_ == request.simPhase_ &&
        (result.simNotify_ == IsUpdate(request) || IsUpdateErrorAck(request, result));
}

SimResourceRadioRuntime::Group *SimResourceRadioRuntime::FindGroup(const SimRadioSwitchRequest &request)
{
    // Group lookup accepts the exact phase or another phase of the same protocol
    // round so duplicate/misordered member submissions cannot acquire a second lease.
    for (auto &[fence, group] : simGroups_) {
        if (SameGroup(group.simFirst_, request) || SameProtocolRound(group.simFirst_, request)) {
            return &group;
        }
        (void)fence;
    }
    return nullptr;
}

bool SimResourceRadioRuntime::AdvanceProtocolPhase(Group &group, const SimRadioSwitchRequest &request)
{
    const auto &previous = group.simFirst_;
    const bool nextPhase = (previous.simPhase_ == 1 && (request.simPhase_ == 2 || request.simPhase_ == 4)) ||
        (previous.simPhase_ == 2 && request.simPhase_ == 4);
    if (!group.simAwaitingProtocolPhase_ || group.simQuarantined_ || group.simEndRequested_ ||
        !nextPhase || request.simStep_.simStep_ != previous.simStep_.simStep_ + 1) {
        return false;
    }
    // Only an already-completed CHECK/UPDATE phase may advance. Resetting these
    // sets advances the protocol phase while preserving the original fence and lease.
    group.simFirst_ = request;
    group.simAwaitingProtocolPhase_ = false;
    group.simAdmittedMembers_.clear();
    group.simAcceptedMembers_.clear();
    group.simAccepted_.clear();
    group.simClosedUpdateTransmissions_.clear();
    return true;
}

SimRadioSubmitDisposition SimResourceRadioRuntime::SwitchPrimaryRadio(const SimRadioSwitchRequest &request,
    const SimRadioSendQualification &qualify)
{
    uint64_t fence = 0;
    uint64_t transport = 0;
    {
        // Validate business gates and reserve the complete physical set while
        // holding the one runtime state lock. No platform call occurs here.
        std::lock_guard<std::mutex> guard(simRuntimeMutex_);
        Group *group = FindGroup(request);
        const bool usesThreePhaseProtocol = request.simMode_ == SimPrimarySwitchMode::ThreePhaseProtocol;
        if (simRuntimeMode_ != Mode::Execute || simIsStopping_ || !qualify || simResultSink_.expired() ||
            simRadioOwnerDispatchPort_.expired() ||
            simNextRadioTransportToken_ == std::numeric_limits<uint64_t>::max() ||
            (request.simMember_ && !(request.simMember_->simRoute_ == request.simTarget_)) ||
            (usesThreePhaseProtocol &&
                (!HasValidProtocolMemberSet(request) ||
                    (group && request.simRoundMembers_ != group->simFirst_.simRoundMembers_)))) {
            return group ? SimRadioSubmitDisposition::HandoffUnknown : SimRadioSubmitDisposition::ConfirmedNotSent;
        }
        if (!group) {
            if (usesThreePhaseProtocol && request.simPhase_ != 1) {
                return SimRadioSubmitDisposition::ConfirmedNotSent;
            }
            const auto lease = simRadioResourceBarrier_.Acquire(simResourceBarrier_, request.simStep_);
            if (!lease) {
                return SimRadioSubmitDisposition::ConfirmedNotSent;
            }
            auto inserted = simGroups_.emplace(lease->simFence_,
                Group {*lease, request, request.simMemberCount_ == 0 ? 1u : request.simMemberCount_,
                    {}, {}, {}, {}, {}, {}, false, false});
            group = &inserted.first->second;
        } else if (group->simDeviceEnded_ ||
            (!SameGroup(group->simFirst_, request) && !AdvanceProtocolPhase(*group, request))) {
            return SimRadioSubmitDisposition::HandoffUnknown;
        }
        if (group->simEndRequested_ || group->simQuarantined_ ||
            group->simAdmittedMembers_.size() >= group->simExpected_ ||
            group->simAdmittedMembers_.find(request.simTarget_.simLegacySlotId_) != group->simAdmittedMembers_.end()) {
            return SimRadioSubmitDisposition::HandoffUnknown;
        }
        fence = group->simLease_.simFence_;
        transport = simNextRadioTransportToken_++;
        simTransmissions_[transport] = {fence, request, std::nullopt};
        simSubmittingTransmissions_.insert(transport);
        group->simAdmittedMembers_.insert(request.simTarget_.simLegacySlotId_);
        ++group->simSubmitting_;
    }

    // The platform call is deliberately outside simRuntimeMutex_. The token is
    // already associated and marked submitting, so a reentrant result can be
    // buffered until this call's disposition is known. The permit captures only
    // the original local token/fence; qualify must remain a short synchronous
    // gate and cannot be retained as an asynchronous callback.
    //
    // HandoffUnknown does not prove the original handoff was never entered.
    const auto handoff = simPlatformPort_.SubmitPrimaryRadio(request, transport, [&] {
        return qualify([&](const SimRadioSendPermit &stillAccepting) {
            std::lock_guard<std::mutex> guard(simRuntimeMutex_);
            const auto original = simTransmissions_.find(transport);
            const auto group = simGroups_.find(fence);
            if (simIsStopping_ || original == simTransmissions_.end() || group == simGroups_.end() ||
                !simSubmittingTransmissions_.count(transport) || original->second.simSendPermitted_ ||
                group->second.simEndRequested_ || group->second.simQuarantined_ || group->second.simHasNotSentMember_ ||
                !stillAccepting()) {
                return false;
            }
            original->second.simSendPermitted_ = true;
            return true;
        });
    });

    bool accepted = false;
    std::vector<SimRadioSwitchResult> normal;
    std::vector<SimRadioSwitchResult> late;
    OwnerDeliveryFrame delivery(*this);
    std::shared_ptr<SimRadioResultSink> sink;
    std::shared_ptr<SimRadioOwnerDispatchPort> dispatch;
    {
        // Classify the Submit disposition before retiring the submitting marker.
        // Callbacks observed during Submit stay buffered until handoff serial and
        // state uncertainty have been resolved.
        std::lock_guard<std::mutex> guard(simRuntimeMutex_);
        simSubmittingTransmissions_.erase(transport);
        const auto found = simGroups_.find(fence);
        if (found == simGroups_.end()) {
            simTransmissions_.erase(transport);
            return SimRadioSubmitDisposition::HandoffUnknown;
        }
        Group &group = found->second;
        --group.simSubmitting_;
        bool callbackSeen = false;
        auto buffered = simPendingSubmissionResults_.lower_bound({transport, false, std::nullopt});
        while (buffered != simPendingSubmissionResults_.end() && std::get<0>(buffered->first) == transport) {
            const auto &result = buffered->second.simFirst_;
            if (!result.simResult_.simNotify_ && handoff.simTransportSerial_ &&
                result.simTransportSerial_ != handoff.simTransportSerial_) {
                ++simRejectedStaleResults_;
                buffered = simPendingSubmissionResults_.erase(buffered);
            } else {
                callbackSeen = true;
                ++buffered;
            }
        }
        if (handoff.simDisposition_ == SimRadioSubmitDisposition::ConfirmedNotSent && !callbackSeen) {
            simTransmissions_.erase(transport);
            group.simHasNotSentMember_ = true;
            if (group.simSent_) {
                Quarantine(group, SimEffectKnowledge::Unknown);
            } else if (group.simSubmitting_ == 0 && simRadioResourceBarrier_.CancelConfirmedNotSent(group.simLease_)) {
                simGroups_.erase(found);
                return SimRadioSubmitDisposition::ConfirmedNotSent;
            }
        } else {
            if (!group.simSent_) {
                if (!simRadioResourceBarrier_.MarkSent(group.simLease_)) {
                    Quarantine(group, SimEffectKnowledge::Unknown);
                }
                group.simSent_ = true;
            }
            ++simSubmittedCommands_;
            auto &transmission = simTransmissions_.at(transport);
            transmission.simTransportSerial_ = handoff.simTransportSerial_;
            group.simSubmittedTransmissions_.insert(transport);
            accepted = handoff.simDisposition_ == SimRadioSubmitDisposition::HandoffAccepted &&
                transmission.simSendPermitted_ && handoff.simTransportSerial_.has_value();
            if (group.simEndRequested_ || group.simHasNotSentMember_ || !accepted) {
                Quarantine(group, SimEffectKnowledge::Unknown);
            }
            if (callbackSeen && handoff.simDisposition_ == SimRadioSubmitDisposition::ConfirmedNotSent) {
                Quarantine(group, SimEffectKnowledge::Unknown);
                simPendingSubmissionResults_.erase(
                    simPendingSubmissionResults_.lower_bound({transport, false, std::nullopt}), buffered);
            }
        }
        if (group.simSubmitting_ == 0) {
            std::vector<BufferedSubmissionEvidence> pending;
            for (const auto token : group.simSubmittedTransmissions_) {
                auto evidence = simPendingSubmissionResults_.lower_bound({token, false, std::nullopt});
                while (evidence != simPendingSubmissionResults_.end() && std::get<0>(evidence->first) == token) {
                    if (evidence->second.simConflict_) {
                        Quarantine(group, SimEffectKnowledge::Unknown);
                    } else {
                        pending.push_back(evidence->second);
                    }
                    evidence = simPendingSubmissionResults_.erase(evidence);
                }
            }
            std::sort(pending.begin(), pending.end(), [](const auto &left, const auto &right) {
                return left.simOrder_ < right.simOrder_;
            });
            // Classify original buffered callbacks before any live callback can
            // overtake them. Owner delivery occurs only after the lock is released.
            for (const auto &evidence : pending) {
                (void)AcceptDeviceResultLocked(evidence.simFirst_, normal, late);
            }
        }
        if (!normal.empty() || !late.empty()) {
            delivery.Begin();
            sink = simResultSink_.lock();
            dispatch = simRadioOwnerDispatchPort_.lock();
        }
    }
    if (!normal.empty() || !late.empty()) {
        (void)DeliverDeviceResults(normal, late, sink, dispatch);
    }
    return accepted ? SimRadioSubmitDisposition::HandoffAccepted : SimRadioSubmitDisposition::HandoffUnknown;
}

void SimResourceRadioRuntime::EndLegacySenseSwitch(const SimStepRef &owner, const SimRadioDomainId &domain)
{
    if (simRuntimeMode_ == Mode::ObserveOnly) {
        return;
    }
    {
        std::lock_guard<std::mutex> guard(simRuntimeMutex_);
        (void)CloseUpdateAssociations(owner);
        for (auto &[fence, group] : simGroups_) {
            (void)fence;
            const bool protocolRound = group.simFirst_.simMode_ == SimPrimarySwitchMode::ThreePhaseProtocol &&
                group.simFirst_.simStep_.simRequest_ == owner.simRequest_ &&
                group.simFirst_.simStep_.simAttempt_ == owner.simAttempt_;
            if (!protocolRound && !(group.simLease_.simHolder_ == owner)) {
                continue;
            }
            // Close further admission immediately. While the original Submit is
            // still being classified, a lease with no issued member must remain
            // cancellable if all of its handoffs prove ConfirmedNotSent.
            group.simEndRequested_ = true;
            if (!group.simDeviceEnded_ && group.simSent_ && !group.simQuarantined_) {
                Quarantine(group, SimEffectKnowledge::Unknown);
            }
        }
    }
    simPlatformPort_.EndLegacySenseSwitch(owner, domain);
}

void SimResourceRadioRuntime::AcknowledgeCompletedProtocolRound(const SimStepRef &original, uint32_t protocolSession)
{
    std::lock_guard<std::mutex> guard(simRuntimeMutex_);
    const auto found = std::find_if(simGroups_.begin(), simGroups_.end(), [&](const auto &entry) {
        const auto &group = entry.second;
        return group.simDeviceEnded_ && !group.simEndRequested_ && group.simLease_.simHolder_ == original &&
            group.simFirst_.simProtocolSession_ == protocolSession;
    });
    if (found != simGroups_.end()) {
        simGroups_.erase(found);
    }
}

void SimResourceRadioRuntime::Quarantine(Group &group, SimEffectKnowledge effect)
{
    // Quarantine preserves the original lease/fence so late evidence can settle
    // the old command. It does not authorize replacement work or imply retry safety.
    group.simQuarantined_ = true;
    (void)simRadioResourceBarrier_.Quarantine(group.simLease_, effect);
}

std::optional<int32_t> SimResourceRadioRuntime::CloseUpdateAssociations(const SimStepRef &owner)
{
    // UPDATE's ended association may outlive its last notification while its
    // error ACK is retained. Remove only associations belonging to the original
    // request and attempt, preserving the resulting legacy error for the Owner.
    std::optional<int32_t> error;
    for (auto entry = simTransmissions_.begin(); entry != simTransmissions_.end();) {
        const auto &transmission = entry->second;
        if (!transmission.simUpdateGroupEnded_ ||
            !(transmission.simRequest_.simStep_.simRequest_ == owner.simRequest_) ||
            transmission.simRequest_.simStep_.simAttempt_ != owner.simAttempt_) {
            ++entry;
            continue;
        }
        if (!error && transmission.simUpdateError_) {
            error = transmission.simUpdateError_;
        }
        entry = simTransmissions_.erase(entry);
    }
    return error;
}

bool SimResourceRadioRuntime::AcceptDeviceResult(const SimRadioDeviceResult &deviceResult)
{
    std::vector<SimRadioSwitchResult> normal;
    std::vector<SimRadioSwitchResult> late;
    bool accepted = false;
    OwnerDeliveryFrame delivery(*this);
    std::shared_ptr<SimRadioResultSink> sink;
    std::shared_ptr<SimRadioOwnerDispatchPort> dispatch;
    {
        std::lock_guard<std::mutex> guard(simRuntimeMutex_);
        accepted = AcceptDeviceResultLocked(deviceResult, normal, late);
        if (!normal.empty() || !late.empty()) {
            delivery.Begin();
        }
        sink = simResultSink_.lock();
        dispatch = simRadioOwnerDispatchPort_.lock();
    }
    if (normal.empty() && late.empty()) {
        return accepted;
    }
    return DeliverDeviceResults(normal, late, sink, dispatch) && accepted;
}

bool SimResourceRadioRuntime::AcceptDeviceResultLocked(const SimRadioDeviceResult &deviceResult,
    std::vector<SimRadioSwitchResult> &normal, std::vector<SimRadioSwitchResult> &late)
{
    bool accepted = false;
    const auto original = simTransmissions_.find(deviceResult.simTransportToken_);
    const auto originalGroup = original == simTransmissions_.end() ? simGroups_.end() :
        simGroups_.find(original->second.simFence_);
    // A callback can race the platform Submit return. In that interval, correlate
    // the original command but defer state mutation; duplicate buffering uses an
    // exact key so materially conflicting evidence marks the original group unsafe.
    if (simSubmittingTransmissions_.count(deviceResult.simTransportToken_) ||
        (originalGroup != simGroups_.end() && !original->second.simUpdateGroupEnded_ &&
         originalGroup->second.simQuarantined_ && originalGroup->second.simSubmitting_)) {
        if (original == simTransmissions_.end() ||
            !SameCommand(original->second.simRequest_, deviceResult.simResult_) ||
            (originalGroup != simGroups_.end() &&
                originalGroup->second.simAcceptedMembers_.count(
                    deviceResult.simResult_.simMemberSlot_.simLegacySlotId_))) {
            ++simRejectedStaleResults_;
            return false;
        }
        const BufferedKey key {deviceResult.simTransportToken_, deviceResult.simResult_.simNotify_,
            deviceResult.simResult_.simNotify_ ? std::nullopt : deviceResult.simTransportSerial_};
        auto found = simPendingSubmissionResults_.find(key);
        if (found == simPendingSubmissionResults_.end()) {
            simPendingSubmissionResults_[key] = {deviceResult, simNextBufferedOrder_++, false};
            return true;
        }
        const auto &old = found->second.simFirst_;
        const bool bindingEqual = (!old.simResult_.simExpectedBinding_ &&
                                      !deviceResult.simResult_.simExpectedBinding_) ||
            (old.simResult_.simExpectedBinding_ && deviceResult.simResult_.simExpectedBinding_ &&
                old.simResult_.simExpectedBinding_->simSubscription_ ==
                    deviceResult.simResult_.simExpectedBinding_->simSubscription_ &&
                old.simResult_.simExpectedBinding_->simSlot_ == deviceResult.simResult_.simExpectedBinding_->simSlot_ &&
                old.simResult_.simExpectedBinding_->simBindingRevision_ ==
                    deviceResult.simResult_.simExpectedBinding_->simBindingRevision_);
        const bool identical = old.simTransportToken_ == deviceResult.simTransportToken_ &&
            old.simTransportSerial_ == deviceResult.simTransportSerial_ &&
            old.simResult_.simStep_ == deviceResult.simResult_.simStep_ &&
            old.simResult_.simMemberSlot_ == deviceResult.simResult_.simMemberSlot_ && bindingEqual &&
            old.simResult_.simProtocolSession_ == deviceResult.simResult_.simProtocolSession_ &&
            old.simResult_.simPhase_ == deviceResult.simResult_.simPhase_ &&
            old.simResult_.simNotify_ == deviceResult.simResult_.simNotify_ &&
            old.simResult_.simEffect_ == deviceResult.simResult_.simEffect_ &&
            old.simResult_.simLegacyResult_ == deviceResult.simResult_.simLegacyResult_ &&
            old.simCommandEnded_ == deviceResult.simCommandEnded_ &&
            old.simResourceReusable_ == deviceResult.simResourceReusable_ &&
            old.simCurrentStateVerified_ == deviceResult.simCurrentStateVerified_;
        if (!identical) {
            found->second.simConflict_ = true;
        }
        return true;
    }
    const auto transmission = simTransmissions_.find(deviceResult.simTransportToken_);
    if (transmission == simTransmissions_.end()) {
        ++simRejectedStaleResults_;
        return false;
    }
    const SimRadioSwitchRequest request = transmission->second.simRequest_;
    if (!deviceResult.simResult_.simNotify_ && transmission->second.simTransportSerial_ &&
        (!deviceResult.simTransportSerial_ ||
         *deviceResult.simTransportSerial_ != *transmission->second.simTransportSerial_)) {
        ++simRejectedStaleResults_;
        return false;
    }
    auto result = deviceResult.simResult_;
    result.simRecoveryVerified_ = false;
    result.simCompletedProtocolCheck_.reset();
    if (!SameCommand(request, result)) {
        ++simRejectedStaleResults_;
        return false;
    }
    auto &updateError = transmission->second.simUpdateError_;
    if (transmission->second.simUpdateGroupEnded_) {
        // Once UPDATE is group-ended, only its single retained error ACK may arrive.
        if (!IsUpdateErrorAck(request, result) || updateError) {
            ++simRejectedStaleResults_;
            return false;
        }
        updateError = result.simLegacyResult_;
        return true;
    }
    const uint64_t fence = transmission->second.simFence_;
    const auto groupFound = simGroups_.find(fence);
    if (groupFound == simGroups_.end()) {
        simTransmissions_.erase(transmission);
        ++simRejectedStaleResults_;
        return false;
    }
    Group &group = groupFound->second;
    if (IsUpdateErrorAck(request, result)) {
        if (updateError || group.simQuarantined_) {
            ++simRejectedStaleResults_;
            return false;
        }
        updateError = result.simLegacyResult_;
        // An error ACK is part of the original round's result. Only the member's
        // NOTIFY certifies completion and consumes its command.
        const auto notified = std::find_if(group.simAccepted_.begin(), group.simAccepted_.end(), [&](const auto &item) {
            return item.simMemberSlot_ == request.simTarget_;
        });
        if (notified != group.simAccepted_.end() && notified->simLegacyResult_ == 0) {
            notified->simLegacyResult_ = *updateError;
        }
        return true;
    }
    if (group.simAcceptedMembers_.count(result.simMemberSlot_.simLegacySlotId_)) {
        ++simRejectedStaleResults_;
        return false;
    }
    if (updateError && result.simLegacyResult_ == 0) {
        result.simLegacyResult_ = *updateError;
    }
    if (group.simQuarantined_) {
        if (group.simSubmitting_ != 0) {
            return false;
        }
        if (!group.simSubmittedTransmissions_.count(deviceResult.simTransportToken_) ||
            group.simRecoveredTransmissions_.find(deviceResult.simTransportToken_) !=
                group.simRecoveredTransmissions_.end() ||
            !deviceResult.simCommandEnded_ || !deviceResult.simResourceReusable_ ||
            !deviceResult.simCurrentStateVerified_ || result.simEffect_ == SimEffectKnowledge::Unknown) {
            ++simRejectedStaleResults_;
            return false;
        }
        group.simRecoveredTransmissions_.insert(deviceResult.simTransportToken_);
        result.simRecoveryVerified_ = true;
        group.simRecovered_.push_back(result);
        simTransmissions_.erase(transmission);
        if (request.simMode_ == SimPrimarySwitchMode::ThreePhaseProtocol) {
            const bool allMembersSettled = group.simAccepted_.size() + group.simRecovered_.size() == group.simExpected_;
            const auto noEffect = [](const auto &member) {
                return member.simRecoveryVerified_ &&
                    member.simEffect_ == SimEffectKnowledge::ConfirmedNotApplied;
            };
            const bool provenCheckAbort = request.simPhase_ == 1 && allMembersSettled &&
                std::all_of(group.simAccepted_.begin(), group.simAccepted_.end(), noEffect) &&
                std::all_of(group.simRecovered_.begin(), group.simRecovered_.end(), noEffect);
            if (!provenCheckAbort) {
                // Settling a command cannot certify the end of a three-phase session.
                // Member results stay as late evidence until the whole round is reconciled.
                late.push_back(result);
                return true;
            }
        }
        if (group.simRecoveredTransmissions_.size() < group.simSubmittedTransmissions_.size()) {
            return true;
        }
        SimEffectKnowledge effect = SimEffectKnowledge::ConfirmedApplied;
        for (const auto &row : group.simRecovered_) {
            if (row.simEffect_ == SimEffectKnowledge::ConfirmedNotApplied ||
                row.simEffect_ == SimEffectKnowledge::Rejected) {
                effect = row.simEffect_;
                break;
            }
        }
        if (!simRadioResourceBarrier_.AcceptRecoveryEvidence(group.simLease_,
            {group.simLease_.simHolder_, effect, true, true, true})) {
            return false;
        }
        late.insert(late.end(), group.simAccepted_.begin(), group.simAccepted_.end());
        late.insert(late.end(), group.simRecovered_.begin(), group.simRecovered_.end());
        for (const auto token : group.simClosedUpdateTransmissions_) {
            simTransmissions_.erase(token);
        }
        if (request.simMode_ == SimPrimarySwitchMode::ThreePhaseProtocol && request.simPhase_ == 4) {
            (void)CloseUpdateAssociations(request.simStep_);
        }
        simGroups_.erase(groupFound);
        accepted = true;
    } else {
        if (!deviceResult.simCommandEnded_ || !deviceResult.simResourceReusable_ ||
            result.simEffect_ == SimEffectKnowledge::Unknown) {
            ++simRejectedStaleResults_;
            Quarantine(group, result.simEffect_);
            auto unresolved = result;
            unresolved.simEffect_ = SimEffectKnowledge::Unknown;
            normal.push_back(unresolved);
            accepted = false;
        } else {
            if (IsUpdate(request)) {
                group.simClosedUpdateTransmissions_.push_back(deviceResult.simTransportToken_);
            } else {
                simTransmissions_.erase(transmission);
            }
            group.simSubmittedTransmissions_.erase(deviceResult.simTransportToken_);
            group.simAcceptedMembers_.insert(result.simMemberSlot_.simLegacySlotId_);
            result.simRecoveryVerified_ = deviceResult.simCurrentStateVerified_;
            group.simAccepted_.push_back(result);
            if (group.simAcceptedMembers_.size() < group.simExpected_) {
                accepted = true;
            } else {
                SimEffectKnowledge effect = SimEffectKnowledge::ConfirmedApplied;
                for (const auto &row : group.simAccepted_) {
                    if (row.simEffect_ == SimEffectKnowledge::ConfirmedNotApplied ||
                        row.simEffect_ == SimEffectKnowledge::Rejected) {
                        effect = row.simEffect_;
                        break;
                    }
                }
                const bool isIntermediateProtocolPhase = IsIntermediateProtocolPhase(request);
                // Only the final phase releases the physical lease. CHECK and
                // UPDATE retain it while waiting for the same protocol round's next phase.
                if (!isIntermediateProtocolPhase &&
                    !simRadioResourceBarrier_.Complete(group.simLease_,
                        {group.simLease_.simHolder_, effect, true, true})) {
                    Quarantine(group, effect);
                    return false;
                }
                normal.assign(group.simAccepted_.begin(), group.simAccepted_.end());
                for (const auto token : group.simClosedUpdateTransmissions_) {
                    simTransmissions_.at(token).simUpdateGroupEnded_ = true;
                }
                if (request.simMode_ == SimPrimarySwitchMode::ThreePhaseProtocol && request.simPhase_ == 4) {
                    // The physical lease is available, but the original round
                    // identity remains until the Owner acknowledges COMPLETE or
                    // supplies whole-round recovery. Device end is not business completion.
                    group.simDeviceEnded_ = true;
                    normal.back().simCompletedProtocolCheck_ = group.simLease_.simHolder_;
                    const auto updateFailure = CloseUpdateAssociations(request.simStep_);
                    if (updateFailure && normal.back().simLegacyResult_ == 0) {
                        normal.back().simLegacyResult_ = *updateFailure;
                    }
                }
                if (isIntermediateProtocolPhase) {
                    group.simAwaitingProtocolPhase_ = true;
                    if (simIsStopping_) {
                        group.simEndRequested_ = true;
                        Quarantine(group, SimEffectKnowledge::Unknown);
                    }
                } else if (!group.simDeviceEnded_) {
                    simGroups_.erase(groupFound);
                }
                accepted = true;
            }
        }
    }
    return accepted;
}

void SimResourceRadioRuntime::OwnerDelivery::Deliver(SimRadioResultSink &sink) const
{
    // Variant type and simLate_ select the Owner contract. No new business state
    // is created inside Device; the sink remains the Role Assignment authority.
    if (const auto *round = std::get_if<SimRadioProtocolRoundRecovery>(&simEvidence_)) {
        sink.ForwardRadioProtocolRoundRecovery(*round);
    } else if (const auto *result = std::get_if<SimRadioSwitchResult>(&simEvidence_)) {
        if (simLate_) {
            sink.AcceptLateRadioEvidence(*result);
        } else {
            sink.AcceptRadioStep(*result);
        }
    }
}

SimResourceRadioRuntime::PendingOwnerWork SimResourceRadioRuntime::OwnerDelivery::ReadReceipt() const
{
    if (const auto *round = std::get_if<SimRadioProtocolRoundRecovery>(&simEvidence_)) {
        return {round->simOriginalCheck_, std::nullopt, round->simProtocolSession_, true};
    }
    const auto *result = std::get_if<SimRadioSwitchResult>(&simEvidence_);
    return result ? PendingOwnerWork {result->simStep_, result->simMemberSlot_, result->simProtocolSession_, simLate_} :
        PendingOwnerWork {};
}

bool SimResourceRadioRuntime::DeliverDeviceResults(const std::vector<SimRadioSwitchResult> &normal,
    const std::vector<SimRadioSwitchResult> &late, const std::shared_ptr<SimRadioResultSink> &sink,
    const std::shared_ptr<SimRadioOwnerDispatchPort> &dispatch)
{
    std::vector<OwnerDelivery> deliveries;
    deliveries.reserve(normal.size() + late.size());
    for (const auto &result : normal) {
        deliveries.push_back({result});
    }
    for (const auto &result : late) {
        deliveries.push_back({result, true});
    }
    return DeliverOwnerResults(deliveries, sink, dispatch);
}

bool SimResourceRadioRuntime::DeliverOwnerResults(const std::vector<OwnerDelivery> &deliveries,
    const std::shared_ptr<SimRadioResultSink> &sink, const std::shared_ptr<SimRadioOwnerDispatchPort> &dispatch)
{
    if (!sink || !dispatch) {
        // Weak references may expire independently. Retaining undelivered values
        // (rather than borrowing a pointer) is safe but keeps their original
        // identity pending until bindings and quiescence allow replay.
        std::lock_guard<std::mutex> guard(simRuntimeMutex_);
        simPendingOwnerDeliveries_.insert(simPendingOwnerDeliveries_.end(), deliveries.begin(), deliveries.end());
        return !sink;
    }
    for (auto item = deliveries.begin(); item != deliveries.end(); ++item) {
        // The runtime receipt and queued lambda share one control block. The
        // lambda's strong captures keep the sink and receipt alive only for the
        // queued task; the weak runtime bindings do not own the Owner graph.
        auto receipt = std::make_shared<OwnerDeliveryReceipt>(*item);
        {
            std::lock_guard<std::mutex> guard(simRuntimeMutex_);
            simOwnerDeliveryReceipts_.push_back(receipt);
        }
        const auto post = dispatch->PostRadioOwnerTask([sink, receipt] {
            // The atomic publication happens after the sink has consumed the
            // original delivery, allowing drain audits to retire the receipt.
            receipt->simDelivery_.Deliver(*sink);
            receipt->simDelivered_.store(true, std::memory_order_release);
        });
        if (post.simDisposition_ == SimRadioOwnerTaskDisposition::QueueStateUnknown) {
            // QueueStateUnknown means this task may be queued. Retain its receipt
            // and do not replay later evidence until Owner quiescence proves the
            // uncertain interval empty.
            std::lock_guard<std::mutex> guard(simRuntimeMutex_);
            simPendingOwnerDeliveries_.insert(simPendingOwnerDeliveries_.end(), item + 1, deliveries.end());
            return false;
        }
        if (!post.ConfirmedQueued()) {
            std::lock_guard<std::mutex> guard(simRuntimeMutex_);
            simOwnerDeliveryReceipts_.erase(std::remove(simOwnerDeliveryReceipts_.begin(),
                simOwnerDeliveryReceipts_.end(), receipt), simOwnerDeliveryReceipts_.end());
            simPendingOwnerDeliveries_.insert(simPendingOwnerDeliveries_.end(), item, deliveries.end());
            return false;
        }
    }
    return true;
}

bool SimResourceRadioRuntime::FlushOwnerDeliveries()
{
    OwnerDeliveryFrame delivery(*this);
    std::shared_ptr<SimRadioResultSink> sink;
    std::shared_ptr<SimRadioOwnerDispatchPort> dispatch;
    std::vector<OwnerDelivery> deliveries;
    {
        // Only replay after the Owner dispatcher reports quiescence for a stable
        // binding revision. Pending receipts are copied out before the external
        // queue call, under an active delivery frame.
        std::unique_lock<std::mutex> guard(simRuntimeMutex_);
        sink = simResultSink_.lock();
        dispatch = simRadioOwnerDispatchPort_.lock();
        if (!sink || !dispatch || simOwnerDeliveryFrames_ ||
            simOwnerDeliveryRevision_ == std::numeric_limits<uint64_t>::max()) {
            return false;
        }
        const auto revision = simOwnerDeliveryRevision_;
        guard.unlock();
        const auto ownerDrained = dispatch->RadioOwnerCallbacksDrained();
        if (!ownerDrained || !*ownerDrained) {
            return false;
        }
        guard.lock();
        if (simResultSink_.lock() != sink || simRadioOwnerDispatchPort_.lock() != dispatch ||
            simOwnerDeliveryFrames_ || simOwnerDeliveryRevision_ != revision) {
            return false;
        }
        for (const auto &receipt : simOwnerDeliveryReceipts_) {
            if (!receipt->simDelivered_.load(std::memory_order_acquire)) {
                deliveries.push_back(receipt->simDelivery_);
            }
        }
        simOwnerDeliveryReceipts_.clear();
        deliveries.insert(deliveries.end(), simPendingOwnerDeliveries_.begin(), simPendingOwnerDeliveries_.end());
        if (!deliveries.empty()) {
            delivery.Begin();
        }
        simPendingOwnerDeliveries_.clear();
    }
    return DeliverOwnerResults(deliveries, sink, dispatch);
}

bool SimResourceRadioRuntime::Recover(const SimStepRef &original, const SimRecoveryEvidence &evidence)
{
    std::lock_guard<std::mutex> guard(simRuntimeMutex_);
    if (!(original == evidence.simOriginal_)) {
        return false;
    }
    for (auto found = simGroups_.begin(); found != simGroups_.end();) {
        if (found->second.simFirst_.simMode_ != SimPrimarySwitchMode::ThreePhaseProtocol &&
            found->second.simLease_.simHolder_ == original && found->second.simSubmitting_ == 0 &&
            found->second.simSubmittedTransmissions_.empty() &&
            simRadioResourceBarrier_.AcceptRecoveryEvidence(found->second.simLease_, evidence)) {
            for (auto tx = simTransmissions_.begin(); tx != simTransmissions_.end();) {
                if (tx->second.simFence_ == found->first) {
                    tx = simTransmissions_.erase(tx);
                } else {
                    ++tx;
                }
            }
            found = simGroups_.erase(found);
            return true;
        }
        ++found;
    }
    return false;
}

bool SimResourceRadioRuntime::RecoverProtocolRound(const SimRadioProtocolRoundRecovery &evidence)
{
    if (evidence.simEffect_ != SimEffectKnowledge::ConfirmedNotApplied || !evidence.simOldRoundEnded_ ||
        !evidence.simCurrentStateVerified_ || !evidence.simResourcesReusable_) {
        return false;
    }
    OwnerDeliveryFrame delivery(*this);
    std::shared_ptr<SimRadioResultSink> sink;
    std::shared_ptr<SimRadioOwnerDispatchPort> dispatch;
    {
        std::lock_guard<std::mutex> guard(simRuntimeMutex_);
        // The complete original member set is part of the round identity. A partial
        // or permuted-but-incomplete recovery cannot release a physically shared lease.
        const auto found = std::find_if(simGroups_.begin(), simGroups_.end(), [&](const auto &entry) {
            const auto &group = entry.second;
            return group.simFirst_.simMode_ == SimPrimarySwitchMode::ThreePhaseProtocol &&
                (group.simQuarantined_ || (group.simDeviceEnded_ && group.simEndRequested_)) &&
                group.simLease_.simHolder_ == evidence.simOriginalCheck_ &&
                group.simFirst_.simProtocolSession_ == evidence.simProtocolSession_;
        });
        if (found == simGroups_.end()) {
            return false;
        }
        const auto &group = found->second;
        const auto &members = group.simFirst_.simRoundMembers_;
        if (group.simSubmitting_ || evidence.simMembers_.size() != members.size() ||
            !std::is_permutation(members.begin(), members.end(), evidence.simMembers_.begin()) ||
            (!group.simDeviceEnded_ &&
                !simRadioResourceBarrier_.AcceptRecoveryEvidence(group.simLease_,
                    {evidence.simOriginalCheck_, evidence.simEffect_, evidence.simOldRoundEnded_,
                        evidence.simCurrentStateVerified_, evidence.simResourcesReusable_}))) {
            return false;
        }
        delivery.Begin();
        sink = simResultSink_.lock();
        dispatch = simRadioOwnerDispatchPort_.lock();
        for (auto tx = simTransmissions_.begin(); tx != simTransmissions_.end();) {
            if (tx->second.simFence_ == found->first) {
                tx = simTransmissions_.erase(tx);
            } else {
                ++tx;
            }
        }
        simGroups_.erase(found);
    }
    (void)DeliverOwnerResults({{evidence}}, sink, dispatch);
    return true;
}

bool SimResourceRadioRuntime::StopAcceptingAndObserveDrained()
{
    return StopAcceptingAndObserveCloseGate().value_or(false);
}

std::optional<bool> SimResourceRadioRuntime::StopAcceptingAndObserveCloseGate()
{
    // Stop first seals new admission. It marks incomplete groups unavailable to
    // later members while preserving admitted Submit calls and already-sent
    // commands for their original completion or quarantine path.
    std::unique_lock<std::mutex> guard(simRuntimeMutex_);
    simIsStopping_ = true;
    for (auto &[fence, group] : simGroups_) {
        (void)fence;
        if (!group.simDeviceEnded_ &&
            (group.simAwaitingProtocolPhase_ || group.simAdmittedMembers_.size() < group.simExpected_)) {
            // No remaining member can cross the gate. Already admitted transmissions
            // keep their original responsibility, including calls still in Submit.
            group.simHasNotSentMember_ = true;
            if (group.simSent_) {
                Quarantine(group, SimEffectKnowledge::Unknown);
            }
        }
    }
    if (!simGroups_.empty() || !simTransmissions_.empty() || !simSubmittingTransmissions_.empty() ||
        !simPendingSubmissionResults_.empty() || !LocalOwnerCallbacksDrained()) {
        return false;
    }
    for (const auto &resource : simResourceBarrier_) {
        const auto state = simRadioResourceBarrier_.ReadState(resource);
        if (!state || *state != SimResourceState::Available) {
            return false;
        }
    }
    // All lock-protected local gates and barrier states passed. Unlock before
    // consulting the Owner execution domain; a second stable audit is required
    // because activity can enter while this check is external.
    guard.unlock();
    return ObserveOwnerCallbacksDrained();
}

bool SimResourceRadioRuntime::DeviceResourcesDrained() const
{
    // This predicate intentionally excludes business delivery. Device drain
    // requires every borrowed barrier key Available and every active submission,
    // command, buffer, or non-receipted group settled.
    std::lock_guard<std::mutex> guard(simRuntimeMutex_);
    for (const auto &resource : simResourceBarrier_) {
        const auto state = simRadioResourceBarrier_.ReadState(resource);
        if (!state || *state != SimResourceState::Available) {
            return false;
        }
    }
    const bool active = std::any_of(simGroups_.begin(), simGroups_.end(),
        [](const auto &entry) { return !entry.second.simDeviceEnded_; });
    return !active && simSubmittingTransmissions_.empty() &&
        std::all_of(simTransmissions_.begin(), simTransmissions_.end(),
            [](const auto &entry) { return entry.second.simUpdateGroupEnded_; }) &&
        simPendingSubmissionResults_.empty();
}

size_t SimResourceRadioRuntime::SubmittedCommands() const
{
    std::lock_guard<std::mutex> guard(simRuntimeMutex_);
    return simSubmittedCommands_;
}

bool SimResourceRadioRuntime::HasCompletedProtocolReceipts() const
{
    std::lock_guard<std::mutex> guard(simRuntimeMutex_);
    return std::any_of(simGroups_.begin(), simGroups_.end(),
        [](const auto &entry) { return entry.second.simDeviceEnded_; });
}

size_t SimResourceRadioRuntime::RejectedStaleResults() const
{
    std::lock_guard<std::mutex> guard(simRuntimeMutex_);
    return simRejectedStaleResults_;
}

std::optional<int32_t> SimResourceRadioRuntime::ReadTransportSerial(uint64_t token) const
{
    std::lock_guard<std::mutex> guard(simRuntimeMutex_);
    const auto found = simTransmissions_.find(token);
    return found == simTransmissions_.end() ? std::nullopt : found->second.simTransportSerial_;
}

std::optional<SimResourceState> SimResourceRadioRuntime::ReadResourceState(const SimResourceKey &key) const
{
    std::lock_guard<std::mutex> guard(simRuntimeMutex_);
    return simRadioResourceBarrier_.ReadState(key);
}
} // namespace OHOS::Telephony::MultiSim
