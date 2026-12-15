/*
 * Copyright (c) 2026 multisim contributors.
 * Licensed under the Apache License, Version 2.0.
 */
#include "card/runtime/msisdn_runtime.h"

namespace OHOS::Telephony::MultiSim {
SimMsisdnRuntime::SimMsisdnRuntime(SimCardObservationRuntime &card, SimCardCommandTransport &transport,
    SimMsisdnPlatformPort &platform)
    : simCardObservationRuntime_(card),
      simCommandTransport_(transport),
      simPlatformPort_(platform)
{}

std::optional<SimCardNumberView> SimMsisdnRuntime::ReadMsisdnCache(const SimSessionRef &session) const
{
    if (!simCardObservationRuntime_.StillCurrent(session)) {
        return std::nullopt;
    }
    // Recheck after the platform cache read: the session can be replaced between
    // the first check and cache retrieval.
    const auto view = simPlatformPort_.ReadCachedNumber(session);
    return view && view->simSession_ == session && simCardObservationRuntime_.StillCurrent(session) ?
        view : std::nullopt;
}

void SimMsisdnRuntime::WriteMsisdn(const SimMsisdnWriteRequest &request)
{
    std::vector<SimResourceKey> resources;
    if (const auto key = simPlatformPort_.ResourceFor(request.simSession_.simApplication_.simSlot_)) {
        resources.push_back(*key);
    }
    // `written` is an immutable value snapshot. It is never used to revive
    // a superseded session after projection time.
    const SimCardNumberView written {request.simSession_, request.simNumber_, request.simAlphaTag_};
    const auto project = [this, written] {
        if (simCardObservationRuntime_.StillCurrent(written.simSession_)) {
            simPlatformPort_.AcceptWrittenNumber(written);
        }
    };
    // Delivery uses the original ticket and distinguishes first completion
    // from evidence that arrives after an initial unresolved result.
    const auto deliver = [this](const SimCardCommandEvidence &evidence, const SimCardCommandDelivery &delivery) {
        const auto &ticket = evidence.simTicket_;
        const SimMsisdnWriteResult result {ticket.simStep_, ticket.simSession_, delivery.simEffect_,
            delivery.simIsInitialResultDelivery_ && evidence.simLegacyWaitSucceeded_ &&
                delivery.simEffect_ == SimEffectKnowledge::ConfirmedApplied};
        if (delivery.simIsInitialResultDelivery_) {
            simResultSink_->AcceptMsisdnResult(result);
        } else {
            simResultSink_->AcceptLateEvidence(result);
        }
    };
    // The handoff borrows the runtime and the request only for the synchronous Submit call.
    const auto handoff = [&](const SimCardCommandTicket &ticket) {
        return simPlatformPort_.SubmitNumberWrite(ticket, request.simAlphaTag_, request.simNumber_);
    };
    simCommandTransport_.Submit({request.simStep_, request.simSession_, std::move(resources),
        SimEffectRequirement::VerifyWriteEffect}, handoff, {project, deliver});
}
} // namespace OHOS::Telephony::MultiSim
