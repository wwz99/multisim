/*
 * Copyright (c) 2026 multisim contributors.
 * Licensed under the Apache License, Version 2.0.
 */
#include "card/runtime/card_command_transport.h"


namespace OHOS::Telephony::MultiSim {
SimCardCommandTransport::SimCardCommandTransport(SimCardObservationRuntime &card, SimResourceBarrier &resources,
    SimRuntimeEpoch epoch)
    : simCardObservationRuntime_(card),
      simResourceBarrier_(resources),
      simLocalCommandOperationStore_(epoch, SimRequestOwner::LocalCard)
{}

std::optional<SimStepRef> SimCardCommandTransport::BeginLocalRequest(const SimSessionRef &session,
    SimCompletionPlan completion)
{
    std::lock_guard<std::mutex> guard(simStateMutex_);
    // Admission and the first operation step are one serialized registration.
    if (!simIsAcceptingLocalCommands_) {
        return std::nullopt;
    }
    const auto request = simLocalCommandOperationStore_.Begin(session.simApplication_, std::move(completion));
    if (!simLocalCommandOperationStore_.AdvanceStep({request, 0, 0}, 1, 0, std::nullopt)) {
        return std::nullopt;
    }
    return SimStepRef {request, 1, 0};
}

std::optional<SimStepRef> SimCardCommandTransport::AdvanceLocalRequest(const SimStepRef &original)
{
    std::lock_guard<std::mutex> guard(simStateMutex_);
    if (!simIsAcceptingLocalCommands_ ||
        simLocalCommandOperationStore_.AcceptResult(original, SimEffectKnowledge::ConfirmedApplied) !=
            SimRuntimeOperationStore::ResultAdmission::Accepted) {
        return std::nullopt;
    }
    const auto next = original.simStep_ + 1;
    if (!simLocalCommandOperationStore_.AdvanceStep(original, next, original.simAttempt_, std::nullopt)) {
        return std::nullopt;
    }
    return SimStepRef {original.simRequest_, next, original.simAttempt_};
}

void SimCardCommandTransport::CloseLocalRequest(const SimStepRef &original, SimEffectKnowledge evidence,
    bool transportEnded)
{
    std::lock_guard<std::mutex> guard(simStateMutex_);
    // Only the current step may settle the original request; later evidence retains
    // no authority to revive it.
    const auto operation = simLocalCommandOperationStore_.Read(original.simRequest_);
    if (!operation || !(operation->simContext_.simStep_ == original)) {
        return;
    }
    if (operation->simTerminal_ == SimTerminalState::Open) {
        if (simLocalCommandOperationStore_.AcceptResult(original, evidence) !=
            SimRuntimeOperationStore::ResultAdmission::Accepted) {
            return;
        }
        const auto terminal = transportEnded ?
            (evidence == SimEffectKnowledge::ConfirmedApplied ? SimTerminalState::Succeeded :
                                                                SimTerminalState::Failed) :
            SimTerminalState::NeedsReconciliation;
        simLocalCommandOperationStore_.MarkTerminal(original.simRequest_, terminal);
    } else if (!transportEnded) {
        return;
    }
    simLocalCommandOperationStore_.RetireAfterEvidenceRetention(original.simRequest_, transportEnded);
}

void SimCardCommandTransport::SealLocalCommands()
{
    std::lock_guard<std::mutex> guard(simStateMutex_);
    simIsAcceptingLocalCommands_ = false;
}

void SimCardCommandTransport::Submit(const SimCardCommandExecution &execution, const Handoff &handoff,
    SimCardCommandHandlers handlers)
{
    // Rejected or confirmed-not-sent work is delivered once with no synthetic platform success.
    const auto reject = [&](const SimCardCommandHandlers &callbacks) {
        (void)callbacks.simDeliver_({{execution.simStep_, execution.simSession_, 0, execution.simKind_},
            SimEffectKnowledge::NotSent, false, false, false}, {SimEffectKnowledge::NotSent, true, true});
    };
    // Shared ownership keeps the callbacks alive only through this command's
    // pending entry and the synchronous submission tail.
    const auto callbacks = std::make_shared<const SimCardCommandHandlers>(std::move(handlers));
    const auto lease = simResourceBarrier_.Acquire(execution.simResources_, execution.simStep_,
        execution.simEffectRequirement_);
    if (!lease) {
        reject(*callbacks);
        return;
    }
    const SimCardCommandTicket ticket {execution.simStep_, execution.simSession_, lease->simFence_, execution.simKind_};
    bool registered = false;
    bool duplicate = false;
    registered = simCardObservationRuntime_.WithCurrentApplication(execution.simSession_, [&] {
        // Registration runs in the card application commit domain so session
        // validity and duplicate/request-store admission cannot race replacement.
        if (execution.simScopeCurrent_ && !execution.simScopeCurrent_()) {
            return false;
        }
        std::lock_guard<std::mutex> guard(simStateMutex_);
        duplicate = simPending_.count(execution.simStep_.simRequest_) != 0;
        if (duplicate) {
            return false;
        }
        if (execution.simStep_.simRequest_.simOwner_ == SimRequestOwner::LocalCard &&
            (!simIsAcceptingLocalCommands_ ||
                !simLocalCommandOperationStore_.RecordSent(execution.simStep_, execution.simSession_))) {
            return false;
        }
        const auto inserted = simPending_.try_emplace(execution.simStep_.simRequest_,
            Pending {ticket, *lease, callbacks, true, false, false, false, SimEffectKnowledge::Unknown, {}});
        return inserted.second;
    });
    if (!registered) {
        simResourceBarrier_.CancelConfirmedNotSent(*lease);
        if (!duplicate) {
            reject(*callbacks);
        }
        return;
    }

    // The handoff callback executes outside `simStateMutex_`; early evidence can
    // queue and is reconciled against this disposition below.
    const auto submitted = handoff(ticket);
    bool accepted = submitted.simDisposition_ != SimCardCommandHandoffDisposition::ConfirmedNotSent;
    bool drain = false;
    {
        std::lock_guard<std::mutex> guard(simStateMutex_);
        auto &pending = simPending_.at(execution.simStep_.simRequest_);
        const bool contradicted = pending.simContradictoryEvidence_ || (!accepted && !pending.simEvidence_.empty());
        accepted = accepted || contradicted;
        if (accepted) {
            simResourceBarrier_.MarkSent(*lease);
            if (contradicted) {
                pending.simQuarantined_ = simResourceBarrier_.Quarantine(*lease, SimEffectKnowledge::Unknown);
                pending.simEvidence_.clear();
                pending.simEvidence_.push_back({ticket, SimEffectKnowledge::Unknown, false, false, false});
            }
            pending.simSubmitting_ = false;
            pending.simDelivering_ = drain = !pending.simEvidence_.empty();
        } else {
            simResourceBarrier_.CancelConfirmedNotSent(*lease);
            simPending_.erase(execution.simStep_.simRequest_);
        }
    }
    if (!accepted) {
        reject(*callbacks);
    }
    if (drain) {
        DrainEvidence(execution.simStep_.simRequest_);
    }
}

bool SimCardCommandTransport::AcceptEvidence(const SimCardCommandEvidence &evidence)
{
    const auto request = evidence.simTicket_.simStep_.simRequest_;
    {
        std::lock_guard<std::mutex> guard(simStateMutex_);
        const auto found = simPending_.find(request);
        if (found == simPending_.end() || !(found->second.simTicket_ == evidence.simTicket_) ||
            evidence.simEffect_ == SimEffectKnowledge::NotSent) {
            return false;
        }
        auto &pending = found->second;
        // Once an initial result has escaped, only evidence that preserves the
        // settled effect and proves physical end/reuse is admissible.
        if (pending.simDelivered_ && (!evidence.simCommandEnded_ || !evidence.simResourceReusable_ ||
            !evidence.simCurrentStateVerified_ || (evidence.simEffect_ == SimEffectKnowledge::Unknown &&
                pending.simLease_.simEffectRequirement_ != SimEffectRequirement::NoBusinessWrite) ||
            (pending.simEffect_ != SimEffectKnowledge::Unknown && pending.simEffect_ != evidence.simEffect_))) {
            return false;
        }
        if (pending.simSubmitting_ && !pending.simEvidence_.empty()) {
            const auto &first = pending.simEvidence_.front();
            pending.simContradictoryEvidence_ |= first.simEffect_ != evidence.simEffect_ ||
                first.simCommandEnded_ != evidence.simCommandEnded_ ||
                first.simResourceReusable_ != evidence.simResourceReusable_ ||
                first.simLegacyWaitSucceeded_ != evidence.simLegacyWaitSucceeded_ ||
                first.simCurrentStateVerified_ != evidence.simCurrentStateVerified_ ||
                !(first.simResponse_ == evidence.simResponse_);
            return true;
        }
        pending.simEvidence_.push_back(evidence);
        if (pending.simSubmitting_ || pending.simDelivering_) {
            return true;
        }
        pending.simDelivering_ = true;
    }
    DrainEvidence(request);
    return true;
}

void SimCardCommandTransport::DrainEvidence(SimRequestId request)
{
    for (;;) {
        std::optional<SimCardCommandEvidence> next;
        std::shared_ptr<const SimCardCommandHandlers> callbacks;
        bool ready = false;
        {
            std::lock_guard<std::mutex> guard(simStateMutex_);
            const auto found = simPending_.find(request);
            if (found == simPending_.end()) {
                return;
            }
            auto &pending = found->second;
            if (pending.simEvidence_.empty()) {
                pending.simDelivering_ = false;
                return;
            }
            next = std::move(pending.simEvidence_.front());
            pending.simEvidence_.erase(pending.simEvidence_.begin());
            if (pending.simEffect_ != SimEffectKnowledge::Unknown && pending.simEffect_ != next->simEffect_) {
                continue;
            }
            ready = next->simCommandEnded_ && next->simResourceReusable_ &&
                (next->simEffect_ != SimEffectKnowledge::Unknown ||
                    pending.simLease_.simEffectRequirement_ == SimEffectRequirement::NoBusinessWrite) &&
                (!pending.simQuarantined_ || next->simCurrentStateVerified_);
            callbacks = pending.simHandlers_;
        }
        // Projection is performed outside the mutex only when the current evidence
        // proves both command completion and reusable resources.
        if (ready && next->simEffect_ == SimEffectKnowledge::ConfirmedApplied && callbacks->simProjectApplied_) {
            (void)callbacks->simProjectApplied_();
        }

        bool settled;
        bool isInitialResultDelivery;
        {
            std::lock_guard<std::mutex> guard(simStateMutex_);
            const auto found = simPending_.find(request);
            auto &pending = found->second;
            const auto &reply = *next;
            settled = ready && (pending.simQuarantined_ ? simResourceBarrier_.AcceptRecoveryEvidence(pending.simLease_,
                {reply.simTicket_.simStep_, reply.simEffect_, reply.simCommandEnded_, reply.simCurrentStateVerified_,
                    reply.simResourceReusable_}) :
                simResourceBarrier_.Complete(pending.simLease_,
                    {reply.simTicket_.simStep_, reply.simEffect_, reply.simCommandEnded_, reply.simResourceReusable_}));
            isInitialResultDelivery = !pending.simDelivered_;
            if (!isInitialResultDelivery && !settled) {
                continue;
            }
            if (settled) {
                simPending_.erase(found);
            } else {
                pending.simDelivered_ = true;
                pending.simEffect_ = reply.simEffect_;
                if (!pending.simQuarantined_) {
                    pending.simQuarantined_ = simResourceBarrier_.Quarantine(pending.simLease_, reply.simEffect_);
                }
            }
        }
        // Callback delivery is lock-free; an unsettled first result leaves the
        // request quarantined for final reconciliation.
        (void)callbacks->simDeliver_(*next, {settled ? next->simEffect_ : SimEffectKnowledge::Unknown,
            isInitialResultDelivery, settled});
        if (settled) {
            return;
        }
    }
}

bool SimCardCommandTransport::HasPending() const
{
    std::lock_guard<std::mutex> guard(simStateMutex_);
    return !simPending_.empty();
}

std::vector<SimCardCommandTransport::CloseEffect> SimCardCommandTransport::ReadCloseEffects() const
{
    std::lock_guard<std::mutex> guard(simStateMutex_);
    std::vector<CloseEffect> effects;
    effects.reserve(simPending_.size());
    for (const auto &entry : simPending_) {
        const auto &pending = entry.second;
        effects.push_back({pending.simTicket_, pending.simLease_.simResources_, pending.simEffect_,
            pending.simSubmitting_, pending.simDelivering_, pending.simDelivered_, pending.simQuarantined_});
    }
    return effects;
}
} // namespace OHOS::Telephony::MultiSim
