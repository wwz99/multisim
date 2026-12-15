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

/** @brief Answers a command that certainly never left; it has no device evidence and holds no resource. */
void SimCardCommandTransport::DeliverNotSent(const SimCardCommandExecution &execution,
    const SimCardCommandHandlers &handlers)
{
    handlers.simDeliver_({{execution.simStep_, execution.simSession_, 0, execution.simKind_},
        SimEffectKnowledge::NotSent, false, false, false}, {SimEffectKnowledge::NotSent, true, true});
}

SimCardCommandTransport::Registration SimCardCommandTransport::Register(const SimCardCommandExecution &execution,
    const SimCardCommandTicket &ticket, const SimResourceLease &lease,
    const std::shared_ptr<const SimCardCommandHandlers> &handlers)
{
    auto registration = Registration::Refused;
    // Registration runs in the card application commit domain, so that the card cannot be replaced between the
    // check of its session and the registration.
    simCardObservationRuntime_.WithCurrentApplication(execution.simSession_, [&] {
        if (execution.simScopeCurrent_ && !execution.simScopeCurrent_()) {
            return false;
        }
        std::lock_guard<std::mutex> guard(simStateMutex_);
        const auto request = execution.simStep_.simRequest_;
        if (simPending_.count(request)) {
            registration = Registration::Duplicate;
            return false;
        }
        if (request.simOwner_ == SimRequestOwner::LocalCard && (!simIsAcceptingLocalCommands_ ||
            !simLocalCommandOperationStore_.RecordSent(execution.simStep_, execution.simSession_))) {
            return false;
        }
        simPending_.emplace(request, Pending {ticket, lease, handlers});
        registration = Registration::Registered;
        return true;
    });
    return registration;
}

void SimCardCommandTransport::Submit(const SimCardCommandExecution &execution, const Handoff &handoff,
    SimCardCommandHandlers handlers)
{
    // Shared ownership keeps the callbacks alive only through this command's
    // pending entry and the synchronous submission tail.
    const auto callbacks = std::make_shared<const SimCardCommandHandlers>(std::move(handlers));
    const auto lease = simResourceBarrier_.Acquire(execution.simResources_, execution.simStep_,
        execution.simEffectRequirement_);
    if (!lease) {
        DeliverNotSent(execution, *callbacks);
        return;
    }
    const SimCardCommandTicket ticket {execution.simStep_, execution.simSession_, lease->simFence_, execution.simKind_};
    const auto registration = Register(execution, ticket, *lease, callbacks);
    if (registration != Registration::Registered) {
        simResourceBarrier_.CancelConfirmedNotSent(*lease);
        if (registration == Registration::Refused) { // The command that is already pending answers for a duplicate.
            DeliverNotSent(execution, *callbacks);
        }
        return;
    }

    // The platform is called without a lock. Evidence that arrives before it returns waits in the pending entry.
    switch (SettleHandoff(ticket, handoff(ticket))) {
        case HandoffOutcome::NotSent:
            DeliverNotSent(execution, *callbacks);
            break;
        case HandoffOutcome::EvidenceReady:
            DrainEvidence(execution.simStep_.simRequest_);
            break;
        case HandoffOutcome::WaitingForEvidence:
            break;
    }
}

SimCardCommandTransport::HandoffOutcome SimCardCommandTransport::SettleHandoff(const SimCardCommandTicket &ticket,
    bool maybeSent)
{
    const auto request = ticket.simStep_.simRequest_;
    std::lock_guard<std::mutex> guard(simStateMutex_);
    auto &pending = simPending_.at(request);
    if (!maybeSent && pending.simEvidence_.empty()) {
        simResourceBarrier_.CancelConfirmedNotSent(pending.simLease_);
        simPending_.erase(request);
        return HandoffOutcome::NotSent;
    }
    simResourceBarrier_.MarkSent(pending.simLease_);
    if (!maybeSent || pending.simContradictoryEvidence_) {
        // The platform denies a command that has an answer, or two answers differ. No statement can be trusted, so
        // the business result is Unknown and the resources stay locked until the state of the device is verified.
        pending.simQuarantined_ = simResourceBarrier_.Quarantine(pending.simLease_, SimEffectKnowledge::Unknown);
        pending.simEvidence_ = {{ticket, SimEffectKnowledge::Unknown, false, false, false}};
    }
    pending.simSubmitting_ = false;
    pending.simDelivering_ = !pending.simEvidence_.empty();
    return pending.simDelivering_ ? HandoffOutcome::EvidenceReady : HandoffOutcome::WaitingForEvidence;
}

bool SimCardCommandTransport::Pending::AgreesWithEffect(const SimCardCommandEvidence &evidence) const
{
    return simEffect_ == SimEffectKnowledge::Unknown || simEffect_ == evidence.simEffect_;
}

bool SimCardCommandTransport::Pending::EndsCommand(const SimCardCommandEvidence &evidence) const
{
    const bool effectKnown = evidence.simEffect_ != SimEffectKnowledge::Unknown ||
        simLease_.simEffectRequirement_ == SimEffectRequirement::NoBusinessWrite;
    return evidence.simCommandEnded_ && evidence.simResourceReusable_ && effectKnown &&
        (!simQuarantined_ || evidence.simCurrentStateVerified_);
}

bool SimCardCommandTransport::Pending::AcceptsAfterResult(const SimCardCommandEvidence &evidence) const
{
    return EndsCommand(evidence) && evidence.simCurrentStateVerified_ && AgreesWithEffect(evidence);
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
        if (pending.simDelivered_ && !pending.AcceptsAfterResult(evidence)) {
            return false;
        }
        if (pending.simSubmitting_ && !pending.simEvidence_.empty()) {
            pending.simContradictoryEvidence_ |= !(pending.simEvidence_.front() == evidence);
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

std::optional<SimCardCommandTransport::EvidenceDelivery> SimCardCommandTransport::TakeEvidence(SimRequestId request)
{
    std::lock_guard<std::mutex> guard(simStateMutex_);
    const auto found = simPending_.find(request);
    if (found == simPending_.end()) {
        return std::nullopt;
    }
    auto &pending = found->second;
    while (!pending.simEvidence_.empty()) {
        const auto evidence = pending.simEvidence_.front();
        pending.simEvidence_.erase(pending.simEvidence_.begin());
        if (pending.AgreesWithEffect(evidence)) {
            return EvidenceDelivery {evidence, pending.simHandlers_, pending.EndsCommand(evidence)};
        }
    }
    pending.simDelivering_ = false;
    return std::nullopt;
}

std::optional<SimCardCommandDelivery> SimCardCommandTransport::SettleEvidence(SimRequestId request,
    const EvidenceDelivery &next)
{
    const auto &evidence = next.simEvidence_;
    const auto step = evidence.simTicket_.simStep_;
    std::lock_guard<std::mutex> guard(simStateMutex_);
    const auto found = simPending_.find(request);
    auto &pending = found->second;
    bool settled = false;
    if (next.simEndsCommand_ && pending.simQuarantined_) {
        settled = simResourceBarrier_.AcceptRecoveryEvidence(pending.simLease_, {step, evidence.simEffect_,
            evidence.simCommandEnded_, evidence.simCurrentStateVerified_, evidence.simResourceReusable_});
    } else if (next.simEndsCommand_) {
        settled = simResourceBarrier_.Complete(pending.simLease_,
            {step, evidence.simEffect_, evidence.simCommandEnded_, evidence.simResourceReusable_});
    }
    const bool isInitialResult = !pending.simDelivered_;
    if (settled) {
        simPending_.erase(found);
        return SimCardCommandDelivery {evidence.simEffect_, isInitialResult, true};
    }
    if (!isInitialResult) {
        return std::nullopt;
    }
    pending.simDelivered_ = true;
    pending.simEffect_ = evidence.simEffect_;
    if (!pending.simQuarantined_) {
        pending.simQuarantined_ = simResourceBarrier_.Quarantine(pending.simLease_, evidence.simEffect_);
    }
    return SimCardCommandDelivery {SimEffectKnowledge::Unknown, true, false};
}

/**
 * @brief Passes the queued evidence of one command to its handlers, one item at a time and without a lock.
 *
 * The first item is the business result. If it does not prove the end of the command, the request gets Unknown, its
 * resources are quarantined, and a later item can only settle the command. It cannot change the result.
 */
void SimCardCommandTransport::DrainEvidence(SimRequestId request)
{
    while (const auto next = TakeEvidence(request)) {
        const auto &evidence = next->simEvidence_;
        const auto &handlers = *next->simHandlers_;
        if (next->simEndsCommand_ && evidence.simEffect_ == SimEffectKnowledge::ConfirmedApplied &&
            handlers.simProjectApplied_) {
            handlers.simProjectApplied_();
        }
        const auto delivery = SettleEvidence(request, *next);
        if (!delivery) {
            continue;
        }
        handlers.simDeliver_(evidence, *delivery);
        if (delivery->simIsTransportSettled_) {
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
