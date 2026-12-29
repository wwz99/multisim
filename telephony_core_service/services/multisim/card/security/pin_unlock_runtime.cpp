/*
 * Copyright (c) 2026 multisim contributors.
 * Licensed under the Apache License, Version 2.0.
 */
#include "card/security/pin_unlock_runtime.h"

namespace OHOS::Telephony::MultiSim {
SimPinUnlockRuntime::SimPinUnlockRuntime(SimCardObservationRuntime &card, SimCardCommandTransport &transport,
    SimPinIoPort &io, SimPinCompletionPort &completion, SimRetrySchedulerPort &scheduler)
    : simCardObservationRuntime_(card),
      simCommandTransport_(transport),
      simCardIoPort_(io),
      simCompletionPort_(completion),
      simRetrySchedulerPort_(scheduler)
{}

void SimPinUnlockRuntime::BindWaitSink(const std::weak_ptr<SimScheduledRetrySink> &sink)
{
    simWaitSink_ = sink;
}

void SimPinUnlockRuntime::Unlock(SimSlotId slot, const std::u16string &pin, SimCompletionId callback)
{
    // The handoff captures a borrowed `pin` only for the synchronous Submit call.
    UnlockCard(slot, callback, SimCardCommandKind::UnlockPin, pin, [&](const SimCardCommandTicket &ticket) {
        return simCardIoPort_.SubmitUnlockPin(ticket, pin);
    });
}

void SimPinUnlockRuntime::UnlockPuk(
    SimSlotId slot, const std::u16string &newPin, const std::u16string &puk, SimCompletionId callback)
{
    // PUK and replacement PIN are captured only until the handoff copies/submits
    // the command; completion retains the replacement credential by value.
    UnlockCard(slot, callback, SimCardCommandKind::UnlockPuk, newPin, [&](const SimCardCommandTicket &ticket) {
        return simCardIoPort_.SubmitUnlockPuk(ticket, puk, newPin);
    });
}

void SimPinUnlockRuntime::UnlockCard(SimSlotId slot, SimCompletionId callback, SimCardCommandKind kind,
    const std::u16string &credential, const SimCardCommandTransport::Handoff &handoff)
{
    const auto route = simCardIoPort_.ResolvePinRoute(slot);
    const auto *resolved = std::get_if<SimPinIoRoute>(&route);
    if (!resolved) {
        const auto *failure = std::get_if<SimPinRouteFailure>(&route);
        const bool noCard = failure && *failure == SimPinRouteFailure::NoCard;
        simCompletionPort_.CompletePin(callback,
            {noCard ? SimPinReplyStatus::NoCard : SimPinReplyStatus::Unavailable, 0});
        return;
    }
    // Resolve the current session only after the route has proved it belongs to
    // the requested slot. The route itself is not a fresh session authority.
    const auto session = resolved->simApplication_.simSlot_ == slot ?
        simCardObservationRuntime_.ReadCurrentApplication(resolved->simApplication_) : std::nullopt;
    const auto step = session ?
        simCommandTransport_.BeginLocalRequest(*session, {SimCallbackCompletionRoute {callback}, false}) :
        std::nullopt;
    if (!step) {
        simCompletionPort_.CompletePin(callback, {SimPinReplyStatus::Unavailable, 0});
        return;
    }
    // The handler keeps the credential and the original session until the transport has settled the command.
    const auto deliver = [this, step = *step, session = *session, callback, credential](
        const SimCardCommandEvidence &evidence, const SimCardCommandDelivery &delivery) {
        CancelWait(step.simRequest_);
        simCommandTransport_.CloseLocalRequest(step, delivery.simEffect_, delivery.simIsTransportSettled_);
        if (delivery.simIsInitialResultDelivery_) {
            simCompletionPort_.CompletePin(callback, AcceptReply(session, evidence, delivery, credential));
        }
    };
    const auto send = [&](const SimCardCommandTicket &ticket) { return StartWait(ticket) && handoff(ticket); };
    simCommandTransport_.Submit(
        {*step, *session, resolved->simResources_, SimEffectRequirement::VerifyWriteEffect, {}, kind}, send,
        {{}, deliver});
    FinishSubmission(step->simRequest_);
}

bool SimPinUnlockRuntime::StartWait(const SimCardCommandTicket &ticket)
{
    if (simWaitSink_.expired()) {
        return false;
    }
    const auto request = ticket.simStep_.simRequest_;
    {
        // The scheduler may report the end before it returns the task, so the wait has to exist first.
        std::lock_guard<std::mutex> guard(simWaitMutex_);
        simWaits_.emplace(request, Wait {ticket});
    }
    // A request has one wait, so its identity alone tells this event from every other one.
    const auto task = simRetrySchedulerPort_.ScheduleRetry({request, 1, ticket.simStep_.simAttempt_,
        SimScheduledRetryEvent::Purpose::ProtocolDeadline}, LEGACY_PIN_UNLOCK_WAIT_MS, simWaitSink_);
    // Without a task the command is not sent. The transport then delivers NotSent, and that removes the wait as well.
    std::lock_guard<std::mutex> guard(simWaitMutex_);
    simWaits_.at(request).simSchedulerTask_ = task;
    return task.has_value();
}

void SimPinUnlockRuntime::FinishSubmission(SimRequestId request)
{
    Waits::node_type ended;
    {
        std::lock_guard<std::mutex> guard(simWaitMutex_);
        const auto found = simWaits_.find(request);
        if (found == simWaits_.end()) {
            return;
        }
        found->second.simSubmitting_ = false;
        if (!found->second.simExpired_) {
            return;
        }
        ended = simWaits_.extract(found);
    }
    ExpireWait(ended.mapped().simTicket_);
}

void SimPinUnlockRuntime::CancelWait(SimRequestId request)
{
    Waits::node_type ended;
    {
        std::lock_guard<std::mutex> guard(simWaitMutex_);
        ended = simWaits_.extract(request);
    }
    if (ended && ended.mapped().simSchedulerTask_) {
        (void)simRetrySchedulerPort_.CancelRetry(*ended.mapped().simSchedulerTask_);
    }
}

bool SimPinUnlockRuntime::HasWaitingCaller() const
{
    std::lock_guard<std::mutex> guard(simWaitMutex_);
    return !simWaits_.empty();
}

bool SimPinUnlockRuntime::AcceptScheduledProtocolRetry(const SimScheduledRetryEvent &event)
{
    Waits::node_type ended;
    {
        std::lock_guard<std::mutex> guard(simWaitMutex_);
        const auto found = simWaits_.find(event.simRequest_);
        if (found == simWaits_.end()) {
            return false;
        }
        if (found->second.simSubmitting_) {
            // The transport would take this for a second answer that contradicts a reply given during the handoff.
            found->second.simExpired_ = true;
            return true;
        }
        ended = simWaits_.extract(found);
    }
    return ExpireWait(ended.mapped().simTicket_);
}

bool SimPinUnlockRuntime::ExpireWait(const SimCardCommandTicket &ticket)
{
    return simCommandTransport_.AcceptEvidence({ticket, SimEffectKnowledge::Unknown, false, false, false, false,
        SimPinReply {SimPinReplyStatus::TimedOut, 0}});
}

SimPinReply SimPinUnlockRuntime::AcceptReply(const SimSessionRef &session, const SimCardCommandEvidence &evidence,
    const SimCardCommandDelivery &delivery, const std::u16string &credential)
{
    const SimPinReply failed {SimPinReplyStatus::Failed, 0};
    const auto *reply = std::get_if<SimPinReply>(&evidence.simResponse_);
    if (reply && reply->simStatus_ == SimPinReplyStatus::TimedOut) {
        return {SimPinReplyStatus::TimedOut, 0};
    }
    if (!reply || !delivery.simIsTransportSettled_) {
        return failed;
    }
    if (reply->simStatus_ == SimPinReplyStatus::Incorrect) {
        const bool stillValid = delivery.simEffect_ == SimEffectKnowledge::ConfirmedNotApplied &&
            simCardObservationRuntime_.StillCurrent(session);
        return stillValid ? *reply : failed;
    }
    if (reply->simStatus_ != SimPinReplyStatus::Unlocked ||
        delivery.simEffect_ != SimEffectKnowledge::ConfirmedApplied) {
        return failed;
    }
    // Only the card that received the credential can be unlocked by this reply.
    const auto changed = simCardObservationRuntime_.AcceptPinUnlock(session);
    if (!changed) {
        return failed;
    }
    if (*changed) {
        const auto kind = evidence.simTicket_.simKind_ == SimCardCommandKind::UnlockPuk ?
            SimPinCredentialKind::PinAlter : SimPinCredentialKind::PinEnable;
        simCompletionPort_.PublishPinStateChange(session);
        simCompletionPort_.PublishSuccessfulPinCredential(session, kind, credential);
    }
    return *reply;
}
} // namespace OHOS::Telephony::MultiSim
