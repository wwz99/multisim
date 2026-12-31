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

#ifndef OHOS_TELEPHONY_MULTISIM_TOPOLOGY_API_TOPOLOGY_REQUESTS_H
#define OHOS_TELEPHONY_MULTISIM_TOPOLOGY_API_TOPOLOGY_REQUESTS_H

#include <string>
#include <utility>
#include "infrastructure/request/request_context.h"
#include "account/account_types.h"

namespace OHOS::Telephony::MultiSim {
/** @brief Legacy show-number command interpreted at its original execution point. */
struct SimSetShowNumberCommand {
    SimSlotTarget simOrigin_;
    std::u16string simNumber_;
    SimCompletionPlan simCompletion_;
};
/** @brief Legacy result values retained for each failure branch of number flows. */
struct SimNumberLegacyErrors {
    int32_t simNoCard_;
    int32_t simUnavailable_;
    int32_t simInvalidArgument_;
    int32_t simFailed_;
    int32_t simDatabaseWriteFailed_;
    int32_t simHistoricalMissing_;
};
/** @brief Identifies the source selected by the legacy-priority number query. */
enum class SimNumberSource { CardMsisdnCache, AccountDisplay, ImsImpu, Empty };
/** @brief Value, source, and legacy result of a show-number read. */
struct SimShowNumberRead {
    std::u16string simNumber_;
    SimNumberSource simSource_;
    int32_t simLegacyResult_;
};
/** @brief Selects the four legacy activation paths, which are not interchangeable. */
enum class SimActivationKind { Ordinary, Force, Satellite, SatelliteForce };
/** @brief Command for an activation path, including compatibility routing. */
struct SimActivateCommand {
    SimSlotTarget simOrigin_;
    bool simEnable_;
    SimActivationKind simKind_;
    bool simFromPublicEntry_;
    SimCompletionPlan simCompletion_;
};
/** @brief Read-only snapshot of one Current or Historical account projection. */
struct SimAccountView {
    SimSubscriptionId simSubscription_;
    SimAccountReadView simView_;
    std::u16string simDisplayName_;
    std::u16string simDisplayNumber_;
    bool simActiveProjection_;
    uint64_t simIdentityRevision_;
    SimAccountFieldRevisions simFields_;
    std::optional<int32_t> simLegacyLabel_ {};
    bool simIsEsim_ {false};
    std::string simOperatorName_ {};
};
/** @brief Independently writable Account metadata fields. */
enum class SimAccountMetadataField { DisplayName, Label, ImsPreference, DisplayNumber };
/** @brief Distinguishes provider failure, no row, and an actual IMS preference. */
enum class SimImsPreferenceReadStatus { Failed, NoRow, Value };
/** @brief IMS preference query result; @c simValue_ is valid only for Value. */
struct SimImsPreferenceRead {
    SimImsPreferenceReadStatus simStatus_ {SimImsPreferenceReadStatus::Failed};
    int32_t simValue_ {-1};
};
/** @brief Account metadata acceptance result returned to compatibility callers. */
enum class SimAccountMetadataResult {
    Success,
    NoAccount,
    InvalidLabel,
    Conflict,
    DatabaseWriteFailed,
    HistoricalMissing
};
/** @brief Original operation, account, and field identity for one metadata write. */
struct SimAccountMetadataOperation {
    SimStepRef simOriginal_;
    SimSubscriptionId simSubscription_;
    SimAccountMetadataField simField_;
    /** @brief Compares complete operation correlation, including the original step. */
    bool operator==(const SimAccountMetadataOperation &other) const
    {
        return simOriginal_ == other.simOriginal_ && simSubscription_ == other.simSubscription_ &&
            simField_ == other.simField_;
    }
};
/**
 * @brief Separates the legacy call result, call return, and storage effect.
 *
 * Unknown effects remain unsettled even if the call returned.
 */
struct SimAccountMetadataOutcome {
    int32_t simLegacyResult_ {-1};
    bool simCallFinished_ {false};
    SimEffectKnowledge simEffect_ {SimEffectKnowledge::Unknown};
    std::optional<SimStorePosition> simPosition_ {};
    /** @brief Returns whether call return and a non-unknown effect are both known. */
    bool Settled() const { return simCallFinished_ && simEffect_ != SimEffectKnowledge::Unknown; }
};
/** @brief Evidence returned later for the exact original metadata operation. */
struct SimAccountMetadataEvidence {
    SimAccountMetadataOperation simOperation_;
    SimAccountMetadataOutcome simOutcome_;
};
/** @brief Legacy result plus independent confirmation and call-return facts. */
struct SimAccountStoreWriteResult {
    int32_t simLegacyResult_;
    bool simWriteConfirmed_;
    bool simCallFinished_; // False keeps the account reserved; the write is never repeated blindly.
};
/** @brief Expected number revisions for whichever account projections exist. */
struct SimNumberFieldRevisions {
    std::optional<uint64_t> simCurrent_;
    std::optional<uint64_t> simHistorical_;
    /** @brief Compares the complete optional revision snapshot. */
    bool operator==(const SimNumberFieldRevisions &other) const
    { return simCurrent_ == other.simCurrent_ && simHistorical_ == other.simHistorical_; }
};
/**
 * @brief Pins the binding, source session, identity, and number revisions.
 *
 * Late number results must match all captured dimensions; unrelated metadata
 * revisions do not invalidate this target.
 */
struct SimNumberExecutionTarget {
    SimBindingRef simBinding_;
    SimSessionRef simSession_;
    uint64_t simIdentityRevision_;
    SimNumberFieldRevisions simNumberRevisions_;
};
/** @brief Account acceptance and per-view cache outcomes after a card write. */
struct SimNumberAcceptance {
    SimAccountMetadataResult simAcceptance_;
    SimAccountMetadataOutcome simStorage_;
    bool simCurrentCacheAccepted_;
    bool simHistoricalCacheAccepted_;
};
/**
 * @brief Ordered identity observation from one Card application session.
 *
 * Card validation does not replace Account's final sequence, session, and
 * binding checks after lock-external I/O.
 */
struct SimCardDiscoveryObservation {
    /** @brief Captures the source session, sequence, and ICCID by value. */
    SimCardDiscoveryObservation(SimSessionRef source, uint64_t sequence, std::string identifier)
        : simSession_(std::move(source)), simObservationSequence_(sequence), simIccid_(std::move(identifier)) {}
    SimSessionRef simSession_;
    uint64_t simObservationSequence_;
    std::string simIccid_;
    std::optional<int32_t> simLegacyLabel_;
    bool simActive_ {true};
    bool simIsEsim_ {false};
};

/** @brief Device-observed inputs used by the Legacy-compatible Account label and removal rules. */
struct SimLegacyAccountSlotFacts {
    /** Logical layouts reported by the device's SIM switch setting. */
    enum class Layout { PhysicalPair, FirstPhysicalAndEsim, SecondPhysicalAndEsim };
    /** Position in the host's Legacy layout, independent of the Target slot catalog order. */
    enum class Position { First, Second, Third, Other };
    Layout simLayout_;
    Position simLegacyPosition_;
    bool simSupportsMep_;
    bool simIsEsim_;
    bool simTstsMode_;
    std::optional<int32_t> simVendorLabel_;
    bool simMappingInProgress_;
    bool simPreserveActiveForVsim_;
};
/** @brief An external mapping notification suppresses label clearing on the next slot cleanup only. */
enum class SimCardInvalidationReason { SessionEnded, SlotRemapped };
/** @brief Invalidates an exact source session at an ordered observation sequence. */
struct SimCardSessionInvalidation {
    SimSessionRef simInvalidatedSession_;
    uint64_t simObservationSequence_;
    SimCardInvalidationReason simReason_ {SimCardInvalidationReason::SessionEnded};
};
/** @brief Compatibility-visible and state-observation result of discovery. */
struct SimDiscoveryAcceptance {
    int32_t simLegacyResult_;
    bool simBindingAccepted_;
    std::optional<SimSubscriptionId> simStoredSubscription_;
    SimAccountStoreWriteResult simStorage_;
    bool simObservationAdmitted_ {false};
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_TOPOLOGY_API_TOPOLOGY_REQUESTS_H
