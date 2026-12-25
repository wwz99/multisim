/*
 * Copyright (c) 2026 multisim contributors.
 * Licensed under the Apache License, Version 2.0 (the "License");
 */
#include "device/resource/resource_radio_runtime.h"

#include <algorithm>
#include <limits>

namespace OHOS::Telephony::MultiSim {
namespace {
/** @brief Returns whether this request is the UPDATE phase, the only one whose result arrives as a notification. */
bool IsUpdate(const SimRadioSwitchRequest &request)
{
    return request.UsesThreePhaseProtocol() && request.simPhase_ == PROTOCOL_PHASE_UPDATE;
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

/** @brief Returns whether the round continues after this phase, so that its lease must not be released yet. */
bool IsIntermediateProtocolPhase(const SimRadioSwitchRequest &request)
{
    return request.UsesThreePhaseProtocol() && request.simPhase_ != PROTOCOL_PHASE_COMPLETE;
}

/**
 * @brief Compares the stable identity that binds all phases and members of one protocol round.
 * @param[in] left First protocol request.
 * @param[in] right Second protocol request.
 * @return True for the same mode, original step request/attempt, session, domain, and member count.
 */
bool SameProtocolRound(const SimRadioSwitchRequest &left, const SimRadioSwitchRequest &right)
{
    return left.UsesThreePhaseProtocol() && right.simMode_ == left.simMode_ &&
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

/** @brief Returns the effect of a whole group: applied only if no member rejected or did not apply its command. */
SimEffectKnowledge CombinedEffect(const std::vector<SimRadioSwitchResult> &members)
{
    const auto unapplied = std::find_if(members.begin(), members.end(), [](const auto &member) {
        return member.simEffect_ == SimEffectKnowledge::ConfirmedNotApplied ||
            member.simEffect_ == SimEffectKnowledge::Rejected;
    });
    return unapplied == members.end() ? SimEffectKnowledge::ConfirmedApplied : unapplied->simEffect_;
}

/**
 * @brief Compares everything that the platform states about one command.
 * @return False for contradictory evidence. The two result fields that only this runtime may set are not compared.
 */
bool SameDeviceEvidence(const SimRadioDeviceResult &left, const SimRadioDeviceResult &right)
{
    const auto &first = left.simResult_;
    const auto &second = right.simResult_;
    return left.simTransportToken_ == right.simTransportToken_ &&
        left.simTransportSerial_ == right.simTransportSerial_ &&
        left.simCommandEnded_ == right.simCommandEnded_ &&
        left.simResourceReusable_ == right.simResourceReusable_ &&
        left.simCurrentStateVerified_ == right.simCurrentStateVerified_ && first.simStep_ == second.simStep_ &&
        first.simMemberSlot_ == second.simMemberSlot_ && first.simExpectedBinding_ == second.simExpectedBinding_ &&
        first.simProtocolSession_ == second.simProtocolSession_ && first.simPhase_ == second.simPhase_ &&
        first.simNotify_ == second.simNotify_ && first.simEffect_ == second.simEffect_ &&
        first.simLegacyResult_ == second.simLegacyResult_;
}
} // namespace

SimResourceRadioRuntime::SimResourceRadioRuntime(SimResourceBarrier &barrier, SimRadioPlatformPort &platform,
    std::vector<SimResourceKey> primaryResources, Mode mode, std::map<SimSlotId, SimResourceKey> cardPorts)
    : simPlatformPort_(platform),
      simPrimaryResources_(std::move(primaryResources)),
      simCardPorts_(std::move(cardPorts)),
      simResourceBarrier_(barrier),
      simRuntimeMode_(mode)
{}

bool SimResourceRadioRuntime::Initialize(const SimResourceKey &key, const SimInitialRecoveryEvidence &evidence)
{
    std::lock_guard<std::mutex> guard(simRuntimeMutex_);
    return simResourceBarrier_.AcceptInitialRecoveryEvidence(key, evidence);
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
    simSink_ = simRuntimeOwner_.simResultSink_.lock();
    simDispatch_ = simRuntimeOwner_.simRadioOwnerDispatchPort_.lock();
}

SimResourceRadioRuntime::OwnerDeliveryFrame::~OwnerDeliveryFrame()
{
    if (!simIsActive_) {
        return;
    }
    // The strong references end first. A close audit that sees no frame may then rely on this runtime no longer
    // keeping the Owner alive.
    simSink_.reset();
    simDispatch_.reset();
    std::lock_guard<std::mutex> guard(simRuntimeOwner_.simRuntimeMutex_);
    --simRuntimeOwner_.simOwnerDeliveryFrames_;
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

bool SimResourceRadioRuntime::SameCommand(const SimRadioSwitchRequest &request, const SimRadioSwitchResult &result)
{
    return result.simStep_ == request.simStep_ && result.simMemberSlot_ == request.simTarget_ &&
        result.simExpectedBinding_ == request.simExpectedBinding_ &&
        result.simProtocolSession_ == request.simProtocolSession_ && result.simPhase_ == request.simPhase_ &&
        (result.simNotify_ == IsUpdate(request) || IsUpdateErrorAck(request, result));
}

SimResourceRadioRuntime::Group *SimResourceRadioRuntime::FindGroup(const SimRadioSwitchRequest &request)
{
    // Group lookup accepts the exact phase or another phase of the same protocol
    // round so duplicate/misordered member submissions cannot acquire a second lease.
    for (auto &entry : simGroups_) {
        auto &group = entry.second;
        if (SameGroup(group.simFirst_, request) || SameProtocolRound(group.simFirst_, request)) {
            return &group;
        }
    }
    return nullptr;
}

bool SimResourceRadioRuntime::AdvanceProtocolPhase(Group &group, const SimRadioSwitchRequest &request)
{
    const auto &previous = group.simFirst_;
    // UPDATE may be skipped after a failed CHECK, but COMPLETE always ends the round.
    const bool nextPhase = request.simPhase_ > previous.simPhase_ &&
        (request.simPhase_ == PROTOCOL_PHASE_UPDATE || request.simPhase_ == PROTOCOL_PHASE_COMPLETE);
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
    TransmissionAdmission admission;
    {
        std::lock_guard<std::mutex> guard(simRuntimeMutex_);
        admission = AdmitTransmission(request, qualify);
    }
    if (!admission.simToken_) {
        return admission.simRejection_;
    }

    // The platform call is deliberately outside simRuntimeMutex_. The token is
    // already associated and marked submitting, so a reentrant result can be
    // buffered until this call's disposition is known. qualify must remain a short
    // synchronous gate and cannot be retained as an asynchronous callback.
    const uint64_t token = *admission.simToken_;
    const auto handoff = simPlatformPort_.SubmitPrimaryRadio(request, token, [&] {
        return qualify([&](const std::atomic<bool> &ownerStopping) { return PermitSend(token, ownerStopping); });
    });

    std::vector<OwnerDelivery> deliveries;
    OwnerDeliveryFrame delivery(*this);
    auto disposition = SimRadioSubmitDisposition::HandoffUnknown;
    {
        std::lock_guard<std::mutex> guard(simRuntimeMutex_);
        disposition = SettleHandoff(token, handoff, deliveries);
        if (!deliveries.empty()) {
            delivery.Begin();
        }
    }
    if (!deliveries.empty()) {
        (void)DeliverOwnerResults(deliveries, delivery);
    }
    return disposition;
}

bool SimResourceRadioRuntime::CanSubmit(const SimRadioSwitchRequest &request,
    const SimRadioSendQualification &qualify, const Group *group) const
{
    if (simRuntimeMode_ != Mode::Execute || (simIsStopping_ && (!group || !group->simUpdatePermitted_)) ||
        !qualify || simResultSink_.expired() ||
        simRadioOwnerDispatchPort_.expired() ||
        simNextRadioTransportToken_ == std::numeric_limits<uint64_t>::max()) {
        return false;
    }
    if (request.simMember_ && !(request.simMember_->simRoute_ == request.simTarget_)) {
        return false;
    }
    return !request.UsesThreePhaseProtocol() || (HasValidProtocolMemberSet(request) &&
        (!group || request.simRoundMembers_ == group->simFirst_.simRoundMembers_));
}

SimResourceRadioRuntime::Group *SimResourceRadioRuntime::OpenGroup(const SimRadioSwitchRequest &request)
{
    if (request.UsesThreePhaseProtocol() && request.simPhase_ != PROTOCOL_PHASE_CHECK) {
        return nullptr;
    }
    std::vector<SimResourceKey> keys;
    if (simCardPorts_.empty()) {
        keys = simPrimaryResources_;
    } else if (request.UsesThreePhaseProtocol()) {
        // Freeze all affected cards before CHECK. A later phase must never borrow a neighbor's port.
        std::set<SimResourceKey> roundPorts;
        for (const auto &member : request.simRoundMembers_) {
            const auto port = simCardPorts_.find(member.simRoute_);
            if (port == simCardPorts_.end()) {
                return nullptr;
            }
            // Members may share one physical domain. The round then needs that domain once, and the barrier would
            // refuse a repeated key even while the domain is free.
            roundPorts.insert(port->second);
        }
        keys.assign(roundPorts.begin(), roundPorts.end());
    } else {
        const auto port = simCardPorts_.find(request.simTarget_);
        if (port == simCardPorts_.end()) {
            return nullptr;
        }
        keys.push_back(port->second);
    }
    const auto lease = simResourceBarrier_.Acquire(keys, request.simStep_);
    if (!lease) {
        return nullptr;
    }
    const uint32_t expectedMembers = std::max(request.simMemberCount_, 1u);
    return &simGroups_.emplace(lease->simFence_, Group {*lease, request, expectedMembers}).first->second;
}

SimResourceRadioRuntime::TransmissionAdmission SimResourceRadioRuntime::AdmitTransmission(
    const SimRadioSwitchRequest &request, const SimRadioSendQualification &qualify)
{
    const TransmissionAdmission notSent {std::nullopt, SimRadioSubmitDisposition::ConfirmedNotSent};
    // Other members of an existing group may already have been sent, so a rejection says nothing about the group.
    const TransmissionAdmission unknown {std::nullopt, SimRadioSubmitDisposition::HandoffUnknown};
    Group *group = FindGroup(request);
    if (!CanSubmit(request, qualify, group)) {
        return group ? unknown : notSent;
    }
    if (!group) {
        group = OpenGroup(request);
        if (!group) {
            return notSent;
        }
    } else if (group->simDeviceEnded_ ||
        (!SameGroup(group->simFirst_, request) && !AdvanceProtocolPhase(*group, request))) {
        return unknown;
    }
    if (group->simEndRequested_ || group->simQuarantined_ ||
        group->simAdmittedMembers_.size() >= group->simExpected_ ||
        group->simAdmittedMembers_.count(request.simTarget_)) {
        return unknown;
    }
    group->simAdmittedMembers_.insert(request.simTarget_);
    const uint64_t token = simNextRadioTransportToken_++;
    simTransmissions_.emplace(token, Transmission {group->simLease_.simFence_, request});
    simSubmittingTransmissions_.insert(token);
    ++group->simSubmitting_;
    return {token};
}

bool SimResourceRadioRuntime::PermitSend(uint64_t token, const std::atomic<bool> &ownerStopping)
{
    std::lock_guard<std::mutex> guard(simRuntimeMutex_);
    const auto original = simTransmissions_.find(token);
    if (original == simTransmissions_.end() || original->second.simSendPermitted_ ||
        !simSubmittingTransmissions_.count(token)) {
        return false;
    }
    const auto group = simGroups_.find(original->second.simFence_);
    if (group == simGroups_.end() || (simIsStopping_ && !group->second.simUpdatePermitted_) ||
        group->second.simEndRequested_ || group->second.simQuarantined_ ||
        group->second.simHasNotSentMember_ ||
        (!group->second.simUpdatePermitted_ && ownerStopping.load(std::memory_order_acquire))) {
        return false;
    }
    original->second.simSendPermitted_ = true;
    if (original->second.simRequest_.simPhase_ == PROTOCOL_PHASE_UPDATE) {
        group->second.simUpdatePermitted_ = true;
    }
    return true;
}

SimRadioSubmitDisposition SimResourceRadioRuntime::SettleHandoff(uint64_t token, const SimRadioSubmitResult &handoff,
    std::vector<OwnerDelivery> &deliveries)
{
    simSubmittingTransmissions_.erase(token);
    const auto original = simTransmissions_.find(token);
    const auto found = original == simTransmissions_.end() ? simGroups_.end() :
        simGroups_.find(original->second.simFence_);
    if (found == simGroups_.end()) {
        simTransmissions_.erase(token);
        return SimRadioSubmitDisposition::HandoffUnknown;
    }
    Group &group = found->second;
    --group.simSubmitting_;
    const bool answered = KeepOwnEarlyResults(token, handoff.simTransportSerial_);
    const bool reportedNotSent = handoff.simDisposition_ == SimRadioSubmitDisposition::ConfirmedNotSent;
    bool accepted = false;
    if (reportedNotSent && !answered) {
        simTransmissions_.erase(original);
        group.simHasNotSentMember_ = true;
        if (group.simSent_) {
            Quarantine(group);
        } else if (group.simSubmitting_ == 0 && simResourceBarrier_.CancelConfirmedNotSent(group.simLease_)) {
            simGroups_.erase(found);
            return SimRadioSubmitDisposition::ConfirmedNotSent;
        }
    } else {
        // The command may have reached the modem. A platform that reports "not sent" although the modem has answered
        // contradicts itself; neither statement is used then, and the group needs recovery evidence.
        accepted = RecordHandoff(group, token, original->second, handoff);
        if (reportedNotSent) {
            DropEarlyResults(token);
        }
    }
    if (group.simSubmitting_ == 0) {
        ReplayEarlyResults(group, deliveries);
    }
    return accepted ? SimRadioSubmitDisposition::HandoffAccepted : SimRadioSubmitDisposition::HandoffUnknown;
}

bool SimResourceRadioRuntime::RecordHandoff(Group &group, uint64_t token, Transmission &transmission,
    const SimRadioSubmitResult &handoff)
{
    if (!group.simSent_) {
        if (!simResourceBarrier_.MarkSent(group.simLease_)) {
            Quarantine(group);
        }
        group.simSent_ = true;
    }
    ++simSubmittedCommands_;
    transmission.simTransportSerial_ = handoff.simTransportSerial_;
    group.simSubmittedTransmissions_.insert(token);
    const bool accepted = handoff.simDisposition_ == SimRadioSubmitDisposition::HandoffAccepted &&
        transmission.simSendPermitted_ && handoff.simTransportSerial_.has_value();
    if (!accepted || group.simEndRequested_ || group.simHasNotSentMember_) {
        Quarantine(group);
    }
    return accepted;
}

bool SimResourceRadioRuntime::KeepOwnEarlyResults(uint64_t token, std::optional<int32_t> serial)
{
    const auto isOwn = [&](const BufferedSubmissionEvidence &early) {
        return early.simFirst_.simTransportToken_ == token;
    };
    const auto firstForeign = std::remove_if(simPendingSubmissionResults_.begin(), simPendingSubmissionResults_.end(),
        [&](const auto &early) {
            return isOwn(early) && !early.simFirst_.simResult_.simNotify_ && serial &&
                early.simFirst_.simTransportSerial_ != serial;
        });
    simRejectedStaleResults_ += static_cast<size_t>(simPendingSubmissionResults_.end() - firstForeign);
    simPendingSubmissionResults_.erase(firstForeign, simPendingSubmissionResults_.end());
    return std::any_of(simPendingSubmissionResults_.begin(), simPendingSubmissionResults_.end(), isOwn);
}

void SimResourceRadioRuntime::DropEarlyResults(uint64_t token)
{
    simPendingSubmissionResults_.erase(
        std::remove_if(simPendingSubmissionResults_.begin(), simPendingSubmissionResults_.end(),
            [&](const auto &early) { return early.simFirst_.simTransportToken_ == token; }),
        simPendingSubmissionResults_.end());
}

void SimResourceRadioRuntime::ReplayEarlyResults(Group &group, std::vector<OwnerDelivery> &deliveries)
{
    std::vector<SimRadioDeviceResult> results;
    for (auto early = simPendingSubmissionResults_.begin(); early != simPendingSubmissionResults_.end();) {
        if (!group.simSubmittedTransmissions_.count(early->simFirst_.simTransportToken_)) {
            ++early;
            continue;
        }
        if (early->simConflict_) {
            Quarantine(group);
        } else {
            results.push_back(early->simFirst_);
        }
        early = simPendingSubmissionResults_.erase(early);
    }
    // The runtime lock is still held, so no live result can overtake the buffered ones. Accepting the last one may
    // remove the group.
    for (const auto &result : results) {
        (void)AcceptDeviceResultLocked(result, deliveries);
    }
}

void SimResourceRadioRuntime::EndLegacySenseSwitch(const SimStepRef &owner, const SimRadioDomainId &domain)
{
    if (simRuntimeMode_ == Mode::ObserveOnly) {
        return;
    }
    {
        std::lock_guard<std::mutex> guard(simRuntimeMutex_);
        (void)CloseUpdateAssociations(owner);
        for (auto &entry : simGroups_) {
            auto &group = entry.second;
            const auto &step = group.simFirst_.simStep_;
            const bool sameRound = group.simFirst_.UsesThreePhaseProtocol() &&
                step.simRequest_ == owner.simRequest_ && step.simAttempt_ == owner.simAttempt_;
            if (!sameRound && !(group.simLease_.simHolder_ == owner)) {
                continue;
            }
            // Close further admission immediately. While the original Submit is
            // still being classified, a lease with no issued member must remain
            // cancellable if all of its handoffs prove ConfirmedNotSent.
            group.simEndRequested_ = true;
            if (!group.simDeviceEnded_ && group.simSent_ && !group.simQuarantined_) {
                Quarantine(group);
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

void SimResourceRadioRuntime::Quarantine(Group &group)
{
    // Quarantine preserves the original lease/fence so late evidence can settle
    // the old command. It does not authorize replacement work or imply retry safety.
    group.simQuarantined_ = true;
    (void)simResourceBarrier_.Quarantine(group.simLease_);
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
    std::vector<OwnerDelivery> deliveries;
    OwnerDeliveryFrame delivery(*this);
    bool accepted = false;
    {
        std::lock_guard<std::mutex> guard(simRuntimeMutex_);
        accepted = AcceptDeviceResultLocked(deviceResult, deliveries);
        if (!deliveries.empty()) {
            delivery.Begin();
        }
    }
    return (deliveries.empty() || DeliverOwnerResults(deliveries, delivery)) && accepted;
}

bool SimResourceRadioRuntime::RejectStaleResult()
{
    ++simRejectedStaleResults_;
    return false;
}

bool SimResourceRadioRuntime::AcceptDeviceResultLocked(const SimRadioDeviceResult &deviceResult,
    std::vector<OwnerDelivery> &deliveries)
{
    const auto original = simTransmissions_.find(deviceResult.simTransportToken_);
    if (original == simTransmissions_.end()) {
        return RejectStaleResult();
    }
    auto &transmission = original->second;
    const auto found = simGroups_.find(transmission.simFence_);
    Group *group = found == simGroups_.end() ? nullptr : &found->second;
    // A result can arrive before the platform submit call has returned. Whether the command was sent at all is still
    // open then, so the result waits for SettleHandoff.
    if (simSubmittingTransmissions_.count(deviceResult.simTransportToken_) ||
        (group && group->simQuarantined_ && group->simSubmitting_ != 0 && !transmission.simUpdateGroupEnded_)) {
        return BufferEarlyResult(transmission.simRequest_, group, deviceResult);
    }

    const auto request = transmission.simRequest_; // Copied, because the transmission may end below.
    auto checked = deviceResult;
    auto &result = checked.simResult_;
    // Only this runtime certifies a recovery or the end of a round.
    result.simRecoveryVerified_ = false;
    result.simCompletedProtocolCheck_.reset();
    const bool wrongSerial = !result.simNotify_ && transmission.simTransportSerial_ &&
        deviceResult.simTransportSerial_ != transmission.simTransportSerial_;
    if (wrongSerial || !SameCommand(request, result)) {
        return RejectStaleResult();
    }
    if (transmission.simUpdateGroupEnded_) {
        // Once UPDATE is group-ended, only its single retained error ACK may arrive.
        if (!IsUpdateErrorAck(request, result) || transmission.simUpdateError_) {
            return RejectStaleResult();
        }
        transmission.simUpdateError_ = result.simLegacyResult_;
        return true;
    }
    if (!group) {
        simTransmissions_.erase(original);
        return RejectStaleResult();
    }
    if (IsUpdateErrorAck(request, result)) {
        return AcceptUpdateErrorAck(transmission, *group, result);
    }
    if (group->simAcceptedMembers_.count(result.simMemberSlot_)) {
        return RejectStaleResult();
    }
    if (transmission.simUpdateError_ && result.simLegacyResult_ == 0) {
        result.simLegacyResult_ = *transmission.simUpdateError_;
    }
    return group->simQuarantined_ ? AcceptRecoveredResult(*group, request, checked, deliveries) :
        AcceptCommandResult(*group, request, checked, deliveries);
}

bool SimResourceRadioRuntime::BufferEarlyResult(const SimRadioSwitchRequest &request, const Group *group,
    const SimRadioDeviceResult &deviceResult)
{
    const auto &result = deviceResult.simResult_;
    if (!SameCommand(request, result) || (group && group->simAcceptedMembers_.count(result.simMemberSlot_))) {
        return RejectStaleResult();
    }
    // A command has at most one notification, but it may have several answers while its own serial is still unknown.
    const auto repeated = std::find_if(simPendingSubmissionResults_.begin(), simPendingSubmissionResults_.end(),
        [&](const auto &early) {
            const auto &first = early.simFirst_;
            return first.simTransportToken_ == deviceResult.simTransportToken_ &&
                first.simResult_.simNotify_ == result.simNotify_ &&
                (result.simNotify_ || first.simTransportSerial_ == deviceResult.simTransportSerial_);
        });
    if (repeated == simPendingSubmissionResults_.end()) {
        simPendingSubmissionResults_.push_back({deviceResult});
    } else if (!SameDeviceEvidence(repeated->simFirst_, deviceResult)) {
        repeated->simConflict_ = true;
    }
    return true;
}

bool SimResourceRadioRuntime::AcceptUpdateErrorAck(Transmission &transmission, Group &group,
    const SimRadioSwitchResult &errorAck)
{
    if (transmission.simUpdateError_ || group.simQuarantined_) {
        return RejectStaleResult();
    }
    transmission.simUpdateError_ = errorAck.simLegacyResult_;
    // An error ACK is part of the original round's result. Only the member's
    // NOTIFY certifies completion and consumes its command.
    const auto notified = std::find_if(group.simAccepted_.begin(), group.simAccepted_.end(), [&](const auto &item) {
        return item.simMemberSlot_ == errorAck.simMemberSlot_;
    });
    if (notified != group.simAccepted_.end() && notified->simLegacyResult_ == 0) {
        notified->simLegacyResult_ = errorAck.simLegacyResult_;
    }
    return true;
}

bool SimResourceRadioRuntime::AcceptRecoveredResult(Group &group, const SimRadioSwitchRequest &request,
    const SimRadioDeviceResult &deviceResult, std::vector<OwnerDelivery> &deliveries)
{
    const auto token = deviceResult.simTransportToken_;
    auto result = deviceResult.simResult_;
    if (!group.simSubmittedTransmissions_.count(token) || group.simRecoveredTransmissions_.count(token) ||
        !deviceResult.simCommandEnded_ || !deviceResult.simResourceReusable_ ||
        !deviceResult.simCurrentStateVerified_ || result.simEffect_ == SimEffectKnowledge::Unknown) {
        return RejectStaleResult();
    }
    group.simRecoveredTransmissions_.insert(token);
    result.simRecoveryVerified_ = true;
    group.simRecovered_.push_back(result);
    simTransmissions_.erase(token);
    if (request.UsesThreePhaseProtocol() && !ProvesCheckChangedNothing(group, request)) {
        // Settling a command cannot certify the end of a three-phase session.
        // Member results stay as late evidence until the whole round is reconciled.
        deliveries.push_back({result, true});
        group.simDeliveredRecovered_ = group.simRecovered_.size();
        return true;
    }
    if (group.simRecoveredTransmissions_.size() < group.simSubmittedTransmissions_.size()) {
        return true;
    }
    const SimRecoveryEvidence evidence {group.simLease_.simHolder_, CombinedEffect(group.simRecovered_),
        /* simOldCommandEnded_ = */ true, /* simCurrentStateVerified_ = */ true, /* simResourceReusable_ = */ true};
    if (!simResourceBarrier_.AcceptRecoveryEvidence(group.simLease_, evidence)) {
        return false;
    }
    for (const auto &member : group.simAccepted_) {
        deliveries.push_back({member, true});
    }
    for (size_t idx = group.simDeliveredRecovered_; idx < group.simRecovered_.size(); ++idx) {
        deliveries.push_back({group.simRecovered_[idx], true});
    }
    const auto fence = group.simLease_.simFence_;
    simGroups_.erase(fence);
    return true;
}

bool SimResourceRadioRuntime::ProvesCheckChangedNothing(const Group &group, const SimRadioSwitchRequest &request)
{
    const auto noEffect = [](const SimRadioSwitchResult &member) {
        return member.simRecoveryVerified_ && member.simEffect_ == SimEffectKnowledge::ConfirmedNotApplied;
    };
    return request.simPhase_ == PROTOCOL_PHASE_CHECK &&
        group.simAccepted_.size() + group.simRecovered_.size() == group.simExpected_ &&
        std::all_of(group.simAccepted_.begin(), group.simAccepted_.end(), noEffect) &&
        std::all_of(group.simRecovered_.begin(), group.simRecovered_.end(), noEffect);
}

bool SimResourceRadioRuntime::AcceptCommandResult(Group &group, const SimRadioSwitchRequest &request,
    const SimRadioDeviceResult &deviceResult, std::vector<OwnerDelivery> &deliveries)
{
    const auto token = deviceResult.simTransportToken_;
    auto result = deviceResult.simResult_;
    if (!deviceResult.simCommandEnded_ || !deviceResult.simResourceReusable_ ||
        result.simEffect_ == SimEffectKnowledge::Unknown) {
        // Without proof that the command ended, the modem may still act on it. The Owner learns that the effect is
        // unknown, and the lease stays until recovery.
        Quarantine(group);
        result.simEffect_ = SimEffectKnowledge::Unknown;
        deliveries.push_back({result});
        return RejectStaleResult();
    }
    if (IsUpdate(request)) {
        group.simClosedUpdateTransmissions_.push_back(token); // Its error ACK may still follow the notification.
    } else {
        simTransmissions_.erase(token);
    }
    group.simSubmittedTransmissions_.erase(token);
    group.simAcceptedMembers_.insert(result.simMemberSlot_);
    result.simRecoveryVerified_ = deviceResult.simCurrentStateVerified_;
    group.simAccepted_.push_back(result);
    return group.simAcceptedMembers_.size() < group.simExpected_ || CompletePhase(group, request, deliveries);
}

bool SimResourceRadioRuntime::CompletePhase(Group &group, const SimRadioSwitchRequest &request,
    std::vector<OwnerDelivery> &deliveries)
{
    const auto effect = CombinedEffect(group.simAccepted_);
    const bool roundContinues = IsIntermediateProtocolPhase(request);
    // Only the final phase releases the physical lease. CHECK and
    // UPDATE retain it while waiting for the same protocol round's next phase.
    if (!roundContinues && !simResourceBarrier_.Complete(group.simLease_,
        {group.simLease_.simHolder_, effect, /* simCommandEnded_ = */ true, /* simResourceReusable_ = */ true})) {
        Quarantine(group);
        return false;
    }
    for (const auto token : group.simClosedUpdateTransmissions_) {
        simTransmissions_.at(token).simUpdateGroupEnded_ = true;
    }
    auto results = group.simAccepted_;
    if (roundContinues) {
        group.simAwaitingProtocolPhase_ = true;
        if (simIsStopping_ && !group.simUpdatePermitted_) {
            group.simEndRequested_ = true;
            Quarantine(group);
        }
    } else if (request.UsesThreePhaseProtocol()) {
        // The physical lease is available, but the original round
        // identity remains until the Owner acknowledges COMPLETE or
        // supplies whole-round recovery. Device end is not business completion.
        group.simDeviceEnded_ = true;
        auto &last = results.back();
        last.simCompletedProtocolCheck_ = group.simLease_.simHolder_;
        const auto updateError = CloseUpdateAssociations(request.simStep_);
        if (updateError && last.simLegacyResult_ == 0) {
            last.simLegacyResult_ = *updateError;
        }
    } else {
        const auto fence = group.simLease_.simFence_;
        simGroups_.erase(fence);
    }
    for (const auto &result : results) {
        deliveries.push_back({result});
    }
    return true;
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

bool SimResourceRadioRuntime::DeliverOwnerResults(const std::vector<OwnerDelivery> &deliveries,
    const OwnerDeliveryFrame &frame)
{
    const auto &sink = frame.Sink();
    const auto &dispatch = frame.Dispatch();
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
    std::vector<OwnerDelivery> deliveries;
    // Declared before the lock: the last reference to the Owner must never be released while the lock is held.
    std::shared_ptr<SimRadioResultSink> sink;
    std::shared_ptr<SimRadioOwnerDispatchPort> dispatch;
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
        simPendingOwnerDeliveries_.clear();
        if (deliveries.empty()) {
            return true;
        }
        delivery.Begin();
    }
    return DeliverOwnerResults(deliveries, delivery);
}

void SimResourceRadioRuntime::EraseGroup(uint64_t fence)
{
    for (auto transmission = simTransmissions_.begin(); transmission != simTransmissions_.end();) {
        transmission = transmission->second.simFence_ == fence ? simTransmissions_.erase(transmission) :
            std::next(transmission);
    }
    simGroups_.erase(fence);
}

bool SimResourceRadioRuntime::Recover(const SimStepRef &original, const SimRecoveryEvidence &evidence)
{
    std::lock_guard<std::mutex> guard(simRuntimeMutex_);
    // A three-phase round is recovered as a whole, see RecoverProtocolRound.
    const auto found = std::find_if(simGroups_.begin(), simGroups_.end(), [&](const auto &entry) {
        const auto &group = entry.second;
        return !group.simFirst_.UsesThreePhaseProtocol() && group.simLease_.simHolder_ == original &&
            group.simSubmitting_ == 0 && group.simSubmittedTransmissions_.empty();
    });
    if (found == simGroups_.end() || !(original == evidence.simOriginal_) ||
        !simResourceBarrier_.AcceptRecoveryEvidence(found->second.simLease_, evidence)) {
        return false;
    }
    EraseGroup(found->first);
    return true;
}

bool SimResourceRadioRuntime::RecoverProtocolRound(const SimRadioProtocolRoundRecovery &evidence)
{
    if (evidence.simEffect_ != SimEffectKnowledge::ConfirmedNotApplied || !evidence.simOldRoundEnded_ ||
        !evidence.simCurrentStateVerified_ || !evidence.simResourcesReusable_) {
        return false;
    }
    OwnerDeliveryFrame delivery(*this);
    {
        std::lock_guard<std::mutex> guard(simRuntimeMutex_);
        // The complete original member set is part of the round identity. A partial
        // or permuted-but-incomplete recovery cannot release a physically shared lease.
        const auto found = std::find_if(simGroups_.begin(), simGroups_.end(), [&](const auto &entry) {
            const auto &group = entry.second;
            return group.simFirst_.UsesThreePhaseProtocol() &&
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
            !std::is_permutation(members.begin(), members.end(), evidence.simMembers_.begin())) {
            return false;
        }
        // A round that the device ended has returned its lease already.
        if (!group.simDeviceEnded_ && !simResourceBarrier_.AcceptRecoveryEvidence(group.simLease_,
            {evidence.simOriginalCheck_, evidence.simEffect_, evidence.simOldRoundEnded_,
                evidence.simCurrentStateVerified_, evidence.simResourcesReusable_})) {
            return false;
        }
        delivery.Begin();
        EraseGroup(found->first);
    }
    (void)DeliverOwnerResults({{evidence}}, delivery);
    return true;
}

bool SimResourceRadioRuntime::StopAcceptingAndObserveDrained()
{
    return StopAcceptingAndObserveCloseGate().value_or(false);
}

std::optional<bool> SimResourceRadioRuntime::StopAcceptingAndObserveCloseGate()
{
    // Stop seals new admission. A group that started UPDATE still owns its lease
    // and must finish that UPDATE and COMPLETE on the original modem members.
    std::unique_lock<std::mutex> guard(simRuntimeMutex_);
    simIsStopping_ = true;
    for (auto &entry : simGroups_) {
        auto &group = entry.second;
        if (!group.simDeviceEnded_ && !group.simUpdatePermitted_ &&
            (group.simAwaitingProtocolPhase_ || group.simAdmittedMembers_.size() < group.simExpected_)) {
            // No remaining member can cross the gate. Already admitted transmissions
            // keep their original responsibility, including calls still in Submit.
            group.simHasNotSentMember_ = true;
            if (group.simSent_) {
                Quarantine(group);
            }
        }
    }
    if (!simGroups_.empty() || !simTransmissions_.empty() || !simSubmittingTransmissions_.empty() ||
        !simPendingSubmissionResults_.empty() || !LocalOwnerCallbacksDrained() || !PrimaryResourcesAvailable()) {
        return false;
    }
    // All lock-protected local gates and barrier states passed. Unlock before
    // consulting the Owner execution domain; a second stable audit is required
    // because activity can enter while this check is external.
    guard.unlock();
    return ObserveOwnerCallbacksDrained();
}

bool SimResourceRadioRuntime::PrimaryResourcesAvailable() const
{
    return simResourceBarrier_.ReadGroupState(simPrimaryResources_) == SimResourceState::Available;
}

bool SimResourceRadioRuntime::DeviceResourcesDrained() const
{
    // This predicate intentionally excludes business delivery. Device drain
    // requires every borrowed barrier key Available and every active submission,
    // command, buffer, or non-receipted group settled.
    std::lock_guard<std::mutex> guard(simRuntimeMutex_);
    const bool active = std::any_of(simGroups_.begin(), simGroups_.end(),
        [](const auto &entry) { return !entry.second.simDeviceEnded_; });
    return PrimaryResourcesAvailable() && !active && simSubmittingTransmissions_.empty() &&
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
    return simResourceBarrier_.ReadState(key);
}
} // namespace OHOS::Telephony::MultiSim
