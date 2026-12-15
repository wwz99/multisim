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
    UnlockCard(slot, callback, SimCardCommandKind::UnlockPin, SimPinCredentialKind::PinEnable, pin,
        [&](const SimCardCommandTicket &ticket) {
        return simCardIoPort_.SubmitUnlockPin(ticket, pin);
    });
}

void SimPinUnlockRuntime::UnlockPuk(
    SimSlotId slot, const std::u16string &newPin, const std::u16string &puk, SimCompletionId callback)
{
    // PUK and replacement PIN are captured only until the handoff copies/submits
    // the command; completion retains the replacement credential by value.
    UnlockCard(slot, callback, SimCardCommandKind::UnlockPuk, SimPinCredentialKind::PinAlter, newPin,
        [&](const SimCardCommandTicket &ticket) {
        return simCardIoPort_.SubmitUnlockPuk(ticket, puk, newPin);
    });
}

void SimPinUnlockRuntime::UnlockCard(SimSlotId slot, SimCompletionId callback, SimCardCommandKind kind,
    SimPinCredentialKind credentialKind, const std::u16string &credential,
    const SimCardCommandTransport::Handoff &handoff)
{
    const auto route = simCardIoPort_.ResolvePinRoute(slot);
    const auto *failure = std::get_if<SimPinRouteFailure>(&route);
    if (failure) {
        simCompletionPort_.CompletePin(callback,
            {*failure == SimPinRouteFailure::NoCard ? SimPinReplyStatus::NoCard : SimPinReplyStatus::Unavailable, 0});
        return;
    }
    const auto *resolvedRoute = std::get_if<SimPinIoRoute>(&route);
    if (!resolvedRoute) {
        simCompletionPort_.CompletePin(callback, {SimPinReplyStatus::Unavailable, 0});
        return;
    }
    const auto &resolved = *resolvedRoute;
    if (!(resolved.simApplication_.simSlot_ == slot)) {
        simCompletionPort_.CompletePin(callback, {SimPinReplyStatus::Unavailable, 0});
        return;
    }
    // Resolve the current session only after the route has proved it belongs to
    // the requested slot. The route itself is not a fresh session authority.
    const auto session = simCardObservationRuntime_.ReadCurrentApplication(resolved.simApplication_);
    const auto step = session ?
        simCommandTransport_.BeginLocalRequest(*session, {SimCallbackCompletionRoute {callback}, false}) :
        std::nullopt;
    if (!step) {
        simCompletionPort_.CompletePin(callback, {SimPinReplyStatus::Unavailable, 0});
        return;
    }
    simCommandTransport_.Submit({*step, *session, std::move(resolved.simResources_),
                                    SimEffectRequirement::VerifyWriteEffect, {}, kind},
        handoff,
        {{},
            [this, step = *step, session = *session, callback, credentialKind,
                credential](const SimCardCommandEvidence &reply, const SimCardCommandDelivery &delivery) {
                // The completion lambda retains credential and original session snapshots
                // for exactly the transport-owned callback lifetime.
                simCommandTransport_.CloseLocalRequest(step, delivery.simEffect_, delivery.simIsTransportSettled_);
                if (!delivery.simIsInitialResultDelivery_) {
                    return true;
                }
                SimPinReply result {SimPinReplyStatus::Failed, 0};
                const auto *device = std::get_if<SimPinReply>(&reply.simResponse_);
                if (device && device->simStatus_ == SimPinReplyStatus::TimedOut) {
                    result.simStatus_ = SimPinReplyStatus::TimedOut;
                } else if (delivery.simIsTransportSettled_ && device) {
                    if (device->simStatus_ == SimPinReplyStatus::Unlocked &&
                        delivery.simEffect_ == SimEffectKnowledge::ConfirmedApplied) {
                        // Accept state change and credential publication together only
                        // for the original session that remains current and locked.
                        if (const auto changed = simCardObservationRuntime_.AcceptPinUnlock(session)) {
                            result = *device;
                            if (*changed) {
                                simCompletionPort_.PublishPinStateChange(session);
                                simCompletionPort_.PublishSuccessfulPinCredential(session, credentialKind, credential);
                            }
                        }
                    } else if (device->simStatus_ == SimPinReplyStatus::Incorrect &&
                        delivery.simEffect_ == SimEffectKnowledge::ConfirmedNotApplied &&
                        simCardObservationRuntime_.StillCurrent(session)) {
                        result = *device;
                    }
                }
                simCompletionPort_.CompletePin(callback, result);
                return true;
            }});
}
} // namespace OHOS::Telephony::MultiSim
