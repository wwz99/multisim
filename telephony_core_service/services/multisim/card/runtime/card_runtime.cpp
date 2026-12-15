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
/** @file Publishes verified Card observations and invalidates the old session before exposing its replacement. */

#include "card/runtime/card_runtime.h"
#include <utility>

namespace OHOS::Telephony::MultiSim {
SimCardRuntime::SimCardRuntime(const SimSlotCatalog &catalog, SimRuntimeEpoch epoch,
    std::vector<SimProductionSlotBindings> slots, RadioProtocolController &radio, ITelRilManager &sharedRil,
    EsimManager *euicc)
    : simSlotCatalog_(catalog),
      simSlots_(std::move(slots)),
      simRadioPort_(radio),
      simSharedRil_(sharedRil),
      simEuicc_(euicc),
      simSessionRegistry_(epoch)
{}

void SimCardRuntime::BindResultSinks(SimMsisdnResultSink &numbers, SimActivationResultSink &activation,
    SimRadioResultSink &assignment, SimCardObservationSink &observations)
{
    // The optional is an embedded set of borrowed references; it does not own the
    // consumers or create a callback cycle.
    simResultSinks_.emplace(SimRuntimeResultSinks {numbers, activation, assignment, observations});
}

void SimCardRuntime::InvalidateVerifiedCardSession(const SimSessionRef &oldSession)
{
    if (!simResultSinks_ || !simSessionRegistry_.StillCurrent(oldSession)) {
        return;
    }
    const auto key = std::make_pair(oldSession.simApplication_.simSlot_.simLegacySlotId_,
        oldSession.simApplication_.simApplicationKey_);
    const auto sequence = ++simObservationSequences_[key];
    // Synchronously withdraw Account eligibility before removing Card exposure;
    // a stale discovery I/O must not be allowed to re-order this invalidation.
    simResultSinks_->simObservations_.AcceptCardSessionInvalidation({oldSession, sequence});
    simSessionRegistry_.InvalidateForVerifiedReplacement(oldSession);
}

void SimCardRuntime::PublishAcceptedCardDiscovery(const SimSessionRef &session, const std::string &iccid)
{
    if (!simResultSinks_ || iccid.empty() || !simSessionRegistry_.MayPublishVerifiedSession(session)) {
        return;
    }
    const auto old = simSessionRegistry_.Current(session.simApplication_);
    if (old && (old->simEpoch_ != session.simEpoch_ ||
        old->simSessionGeneration_ != session.simSessionGeneration_)) {
        InvalidateVerifiedCardSession(*old); // Account invalidation precedes new Card exposure.
    }
    if (!simSessionRegistry_.PublishVerifiedSession(session)) {
        return;
    }
    const auto key = std::make_pair(session.simApplication_.simSlot_.simLegacySlotId_,
        session.simApplication_.simApplicationKey_);
    simResultSinks_->simObservations_.AcceptCardDiscoveryObservation(
        {session, ++simObservationSequences_[key], iccid});
}

void SimCardRuntime::EndLocalProfileWait(const SimLocalProfileTransitionRef &transition, SimEffectKnowledge effect)
{
    // The originating step identifies the runtime instance and request owner.
    // Ending its wait does not release a device or revive old completion authority.
    if (transition.simStep_.simRequest_.simEpoch_ == transition.simOriginalSession_.simEpoch_) {
        simSessionRegistry_.EndExpectedWait(transition.simStep_, effect);
    }
}
} // namespace OHOS::Telephony::MultiSim
