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
#ifndef OHOS_TELEPHONY_MULTISIM_RUNTIME_SESSION_SESSION_REGISTRY_H
#define OHOS_TELEPHONY_MULTISIM_RUNTIME_SESSION_SESSION_REGISTRY_H

#include <map>
#include <optional>
#include <vector>
#include "infrastructure/request/request_ref.h"

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Card-internal lock state associated with one current session.
 *
 * Unknown means no accepted internal lock fact, Locked blocks normal access, and
 * NotReady records the post-unlock interval before a later readiness observation.
 */
enum class SimCardLockState { Unknown, Locked, NotReady };

/**
 * @brief Raw physical ICC state reported by the device.
 *
 * Unknown is a device result and may still correspond to a present card; absence
 * of any accepted observation is represented by an unset optional status.
 *
 * Values follow HRilSimState (services/sim/include/icc_state.h). The
 * personalization lock statuses 6..11 project their Legacy lock reason; PIN2/PUK2
 * (4, 5) carry no public lock reason in Legacy and keep the unknown path.
 */
enum class SimPhysicalIccStatus {
    Unknown = -1,
    Absent = 0,
    Ready = 1,
    Pin = 2,
    Puk = 3,
    Pin2 = 4,
    Puk2 = 5,
    PhNetPin = 6,
    PhNetPuk = 7,
    PhNetSubPin = 8,
    PhNetSubPuk = 9,
    PhSpPin = 10,
    PhSpPuk = 11
};
/**
 * @brief Physical card type supplied by observation or retained as unknown.
 *
 * Sim and Usim are accepted concrete types; Unknown is retained rather than
 * inferred from a slot or public state.
 */
enum class SimPhysicalCardType { Unknown, Sim, Usim };
/**
 * @brief Public compatibility state derived from an accepted physical observation.
 *
 * Unknown/Absent/Ready directly project raw observation; Locked records PIN/PUK
 * and the personalization locks; NotReady preserves an accepted transient after
 * successful unlock.
 */
enum class SimPublicCardState { Unknown, Absent, Locked, NotReady, Ready };
/**
 * @brief Physical reason for a locked public state.
 *
 * Pin and Puk are lock causes; the Pn/Pu/Pp pairs are the network, network subset
 * and service provider personalization locks, ordered as TelephonyLockReason 3..8
 * to match SimStateHandle::SimLockStateEscape. None applies to all other public states.
 */
enum class SimPhysicalLockReason { None, Pin, Puk, PnPin, PnPuk, PuPin, PuPuk, PpPin, PpPuk };

/** @brief Atomic snapshot of raw ICC, public state, card type, and lock reason. */
struct SimPhysicalCardStatus {
    /** Raw device result retained without recasting Unknown as absence. */
    SimPhysicalIccStatus simRaw_;
    /** Public compatibility projection of the raw state. */
    SimPublicCardState simState_;
    /** Physical card type; Unknown is a valid device fact. */
    SimPhysicalCardType simType_;
    /** Lock reason when the public state is Locked; None otherwise. */
    SimPhysicalLockReason simReason_;

    /**
     * @brief Returns whether the raw state does not prove absence.
     * @return `true` unless the raw state is explicitly Absent.
     */
    bool Present() const { return simRaw_ != SimPhysicalIccStatus::Absent; }
};

/** @brief Type and state change outputs from one accepted physical observation. */
struct SimPhysicalCardUpdate {
    /** Whether accepted type changed relative to the previous slot observation. */
    bool simTypeChanged_;
    /** State output is present only when the raw ICC value changes. */
    std::optional<SimPhysicalCardStatus> simStateChanged_;
};

/**
 * @brief Device operation class allowed to explain an expected session transition.
 *
 * The cause must match correlated protocol evidence; the generic names do not
 * make unrelated slot or READY observations sufficient.
 */
enum class SimTransitionCause { OrdinaryActivation, ProfileSwitch, RadioSwitch, VerifiedRouteChange };
/** @brief Bounded expectation retained by the original request until matching evidence arrives. */
struct SimExpectedTransition {
    /** Exact request step allowed to consume the transition. */
    SimStepRef simStep_;
    /** Session that supplied pre-command authority. */
    SimSessionRef simOldSession_;
    /** Applications the original operation may legitimately affect. */
    std::vector<SimCardApplicationTarget> simAffected_;
    /** Optional verified identity expected after the operation. */
    std::optional<std::string> simExpectedIdentity_;
    /** Only this operation class may explain the observation. */
    SimTransitionCause simAllowedCause_;
    /** Monotonic deadline in the initiating owner's clock domain. */
    uint64_t simMonotonicDeadline_;
    /** Input must be false; registered expectations are consumed by erasing them. */
    bool simConsumed_;
    /** Whether the caller-facing wait has already ended. */
    bool simWaitEnded_ {false};
    /** Retained effect for reconciliation after the wait ends. */
    SimEffectKnowledge simEffect_ {SimEffectKnowledge::NotSent};
};
/** @brief Correlated device/observation evidence offered for one expected transition. */
struct SimTransitionEvidence {
    /** Exact original step whose expectation is being offered evidence. */
    SimStepRef simOrigin_;
    /** Protocol/operation class that produced the observation. */
    SimTransitionCause simCause_;
    /** Observation timestamp in the initiating monotonic clock domain. */
    uint64_t simObservedAt_;
    /** Identity independently verified with the new observation. */
    std::optional<std::string> simVerifiedIdentity_;
    /** Source evidence proves causality; generic readiness is insufficient. */
    bool simProtocolOrCorrelatedRequeryProvesCause_;
    /** Verified and published new observation; expectations never synthesize a session. */
    std::optional<SimSessionRef> simObservedSession_;
};
/** @brief Accepted new session plus whether the original request may still advance. */
struct SimExpectedContinuation {
    /** Verified replacement session accepted by the registry. */
    SimSessionRef simSession_;
    /** False when the original wait already ended; evidence remains valid without advancement. */
    bool simMayAdvanceRequest_;
};
/**
 * @brief Owns Card application-session generations and bounded transition expectations.
 *
 * Card reads, PIN results and account discovery all finish some time after they started, and the card can be pulled
 * and replaced in between. The registry answers the one question each of them must ask first: is the session that I
 * captured still the current one (StillCurrent)? It only records facts. It sends no command and frees no device
 * resource.
 *
 * Card alone advances session generations; card/application replacement retires
 * old write eligibility while profile data edits do not synthesize a new session.
 * Same-slot or arbitrary READY observations do not by themselves satisfy an
 * expectation, which is only a correlation aid and not device-effect evidence.
 *
 * @note Callers serialize access in the Card observation/execution domain.
 */
class SimSessionRegistry final {
public:
    /**
     * @brief Binds this registry to one runtime epoch.
     * @param[in] epoch Runtime identity that valid sessions must match.
     */
    explicit SimSessionRegistry(SimRuntimeEpoch epoch) : simRuntimeEpoch_(epoch) {}
    /**
     * @brief Returns the published current session for an application.
     * @param[in] target Stable card application target.
     * @return Current session, or no value if the application is not published.
     */
    std::optional<SimSessionRef> Current(SimCardApplicationTarget target) const;
    /**
     * @brief Reports whether a card session is published for a slot.
     * @param[in] slot Slot whose published applications are inspected.
     * @return True even if the identity of the card has not been read yet.
     */
    bool HasVerifiedSession(SimSlotId slot) const;
    /**
     * @brief Checks both runtime epoch and exact current generation.
     * @param[in] session Candidate session.
     * @return Whether the candidate is the registry's current session.
     */
    bool StillCurrent(const SimSessionRef &session) const;
    /**
     * @brief Checks publication monotonicity without withdrawing the old session.
     * @param[in] session Candidate replacement session.
     * @return Whether publication may proceed or the exact session is idempotent.
     */
    bool MayPublishVerifiedSession(const SimSessionRef &session) const;
    /**
     * @brief Publishes or refreshes a session whose identity is not yet verified.
     * @param[in] session Exact application session/generation to publish.
     * @return Whether the application session is now published.
     */
    bool PublishApplicationSession(const SimSessionRef &session);
    /**
     * @brief Reports whether this current session's identity has been published.
     * @param[in] session Exact session candidate.
     * @return Whether the exact current entry carries a published identity marker.
     */
    bool IdentityPublished(const SimSessionRef &session) const;
    /**
     * @brief Accepts one ordered physical-card observation.
     * @param[in] slot Physical slot being observed.
     * @param[in] sequence Slot-local monotonic observation sequence.
     * @param[in] raw Raw ICC observation.
     * @param[in] type Observed physical card type.
     * @param[in] source Current session source, or no value for verified empty-slot absence.
     * @return Type/state change outputs, or no value for rejected input.
     * @note Must be called in the existing serialized Card observation domain.
     *       The source supplies a slot-local monotonic sequence at request time.
     *       A verified empty slot may be observed before any application exists.
     */
    std::optional<SimPhysicalCardUpdate> ObservePhysicalCard(SimSlotId slot, uint64_t sequence,
        SimPhysicalIccStatus raw, SimPhysicalCardType type, const std::optional<SimSessionRef> &source);
    /**
     * @brief Reads a physical status only while its source session remains valid.
     * @param[in] slot Physical slot to query.
     * @return Current status, or no value for absent/unbound current evidence.
     */
    std::optional<SimPhysicalCardStatus> ReadPhysicalCard(SimSlotId slot) const;
    /**
     * @brief Marks a current session locked by PIN/PUK observation.
     * @param[in] session Exact current session.
     * @return Whether the exact current session accepted the lock state.
     */
    bool ObservePinLocked(const SimSessionRef &session);
    /**
     * @brief Reconciles a successful unlock for a current locked session.
     * @param[in] session Original session that completed unlock.
     * @return `std::nullopt` for a stale session, `false` for no locked state,
     *         and `true` when the state changes.
     */
    std::optional<bool> AcceptPinUnlock(const SimSessionRef &session);
    /**
     * @brief Reads the lock state of the exact current session.
     * @param[in] session Exact session to query.
     * @return Lock state, or no value for a stale session.
     */
    std::optional<SimCardLockState> ReadLockState(const SimSessionRef &session) const;
    /**
     * @brief Withdraws a pending identity marker without changing the session generation.
     * @param[in] session Exact current session whose marker is withdrawn.
     */
    void WithdrawPublishedIdentity(const SimSessionRef &session);
    /**
     * @brief Publishes a session as identity-verified after prior invalidation ordering.
     * @param[in] session Exact session to mark verified.
     * @return Whether the verified session is now published.
     */
    bool PublishVerifiedSession(const SimSessionRef &session);
    /**
     * @brief Erases only the exact old session, retaining its terminal generation.
     * @param[in] oldSession Exact session allowed to be invalidated.
     */
    void InvalidateForVerifiedReplacement(const SimSessionRef &oldSession);
    /**
     * @brief Registers a unique, bounded expectation for an original step.
     * @param[in] expected Original step/session, affected applications, cause, and deadline.
     * @return Whether the expectation was registered.
     */
    bool RegisterExpectedTransition(const SimExpectedTransition &expected);
    /**
     * @brief Consumes evidence for an exact, current, in-budget expectation.
     * @param[in] evidence Original step correlation and verified observed session.
     * @return The accepted session and remaining advancement authority, or no value.
     */
    std::optional<SimExpectedContinuation> AcceptExpectedContinuation(const SimTransitionEvidence &evidence);
    /**
     * @brief Removes expectations whose monotonic deadlines have elapsed.
     * @param[in] monotonicNow Current monotonic timestamp in the owner clock domain.
     * @return Number of expectations removed.
     */
    size_t ExpireExpectedTransitions(uint64_t monotonicNow);
    /**
     * @brief Cancels an expectation only when the original command was confirmed not sent.
     * @param[in] origin Exact original request step.
     * @return Whether a matching NotSent expectation was erased.
     */
    bool CancelExpectedConfirmedNotSent(const SimStepRef &origin);
    /**
     * @brief Ends the original wait while retaining unknown effects for reconciliation.
     *
     * The end of a wait does not prove that the device is idle, and it never revives the original completion route.
     *
     * @param[in] origin Exact original request step.
     * @param[in] effect Reconciled command effect.
     */
    void EndExpectedWait(const SimStepRef &origin, SimEffectKnowledge effect);
    /** @brief Selects the sole physical application for a status read.
     * @param[in] slot Physical destination.
     * @return No identity for a vacant or ambiguous slot.
     */
    std::optional<SimSessionRef> PhysicalSource(SimSlotId slot) const;
private:
    SimRuntimeEpoch simRuntimeEpoch_;
    struct SessionEntry {
        /** Exact published application session. */
        SimSessionRef simSession_;
        /** Whether verified identity has been admitted to discovery. */
        bool simIdentityPublished_;
        /** Card-internal lock state for this session. */
        SimCardLockState simLockState_ {SimCardLockState::Unknown};
    };
    /**
     * @brief Finds the entry of a session only while that session is current.
     * @return Null when the application has no session or another one has taken its place.
     */
    const SessionEntry *FindCurrentEntry(const SimSessionRef &session) const;
    SessionEntry *FindCurrentEntry(const SimSessionRef &session);
    /** @brief Finds the expectation registered by exactly this request step, or the end of the list. */
    std::vector<SimExpectedTransition>::iterator FindExpectedTransition(const SimStepRef &origin);
    /** @brief Publishes a session and sets its identity marker atomically in this registry. */
    bool PublishSession(const SimSessionRef &session, bool identityPublished);
    /** Current session of each application; an invalidated session is erased. */
    std::map<SimCardApplicationTarget, SessionEntry> simSessionsByApplication_;
    struct ObservedSlot {
        /** Current session source, if the physical observation is session-bound. */
        std::optional<SimSessionRef> simSource_;
        /** Last accepted slot-local observation sequence. */
        uint64_t simSequence_;
        /** Current public/raw/type snapshot. */
        SimPhysicalCardStatus simStatus_;
    };
    std::map<SimSlotId, ObservedSlot> simPhysicalCards_;
    /** Last published generation per application, retained across invalidation. */
    std::map<SimCardApplicationTarget, uint64_t> simGenerations_;
    /** One-shot expectations retained until consumed, cancelled, or expired. */
    std::vector<SimExpectedTransition> simExpected_;
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_RUNTIME_SESSION_SESSION_REGISTRY_H
