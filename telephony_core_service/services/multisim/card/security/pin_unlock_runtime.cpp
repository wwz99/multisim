/*
 * Copyright (c) 2026 multisim contributors.
 * Licensed under the Apache License, Version 2.0.
 */
#include "card/security/pin_unlock_runtime.h"


namespace OHOS::Telephony::MultiSim {
SimPinUnlockRuntime::SimPinUnlockRuntime(SimCardObservationRuntime &card, SimCardCommandTransport &transport,
    SimPinIoPort &io, SimPinCompletionPort &completion)
    : simCardObservationRuntime_(card),
      simCommandTransport_(transport),
      simCardIoPort_(io),
      simCompletionPort_(completion)
{}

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
        simCommandTransport_.CloseLocalRequest(step, delivery.simEffect_, delivery.simIsTransportSettled_);
        if (delivery.simIsInitialResultDelivery_) {
            simCompletionPort_.CompletePin(callback, AcceptReply(session, evidence, delivery, credential));
        }
    };
    simCommandTransport_.Submit(
        {*step, *session, resolved->simResources_, SimEffectRequirement::VerifyWriteEffect, {}, kind}, handoff,
        {{}, deliver});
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
