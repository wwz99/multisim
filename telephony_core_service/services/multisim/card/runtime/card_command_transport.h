/*
 * Copyright (c) 2026 multisim contributors.
 * Licensed under the Apache License, Version 2.0.
 */
#ifndef OHOS_TELEPHONY_MULTISIM_CARD_COMMAND_TRANSPORT_H
#define OHOS_TELEPHONY_MULTISIM_CARD_COMMAND_TRANSPORT_H

#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <vector>
#include "card/runtime/card_observation_runtime.h"
#include "card/security/pin_requests.h"
#include "device/resource/resource_barrier.h"
#include "infrastructure/request/runtime_operation_store.h"

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Identifies the card-side command family carried by the transport.
 *
 * The kind is part of a ticket identity and distinguishes command-specific
 * evidence rather than selecting resource ownership. Write and unlock kinds use
 * effect-verified paths; EF-read kinds use read completion and decoding evidence.
 */
enum class SimCardCommandKind {
    WriteMsisdn, ReadIccid, UnlockPin, ReadGid1, UnlockPuk, ReadImsi
};

/**
 * @brief Correlates one command submission with its step, session, and resource fence.
 */
struct SimCardCommandTicket {
    /** Original request step that owns admission and completion. */
    SimStepRef simStep_;
    /** Immutable Card application generation for command eligibility. */
    SimSessionRef simSession_;
    /** Resource-barrier fence matching the acquired lease. */
    uint64_t simFence_;
    /** Command family used to interpret the correlated evidence payload. */
    SimCardCommandKind simKind_ {SimCardCommandKind::WriteMsisdn};
    /**
     * @brief Compares the complete request/session/fence/kind ticket identity.
     * @param[in] other Ticket to compare.
     * @return Whether every ticket field matches.
     */
    bool operator==(const SimCardCommandTicket &other) const
    {
        return simStep_ == other.simStep_ && simSession_ == other.simSession_ && simFence_ == other.simFence_ &&
            simKind_ == other.simKind_;
    }
};

/**
 * @brief Reports protocol, transport, and resource evidence for an original command.
 *
 * The response alternatives are an event payload: no payload, a raw hexadecimal
 * EF response, or a PIN/PUK reply. Command end and resource reuse are independent
 * observations; neither alone proves business-effect completion.
 */
struct SimCardCommandEvidence {
    /** Exact ticket accepted at submission. */
    SimCardCommandTicket simTicket_;
    /** Current knowledge of the command's business effect. */
    SimEffectKnowledge simEffect_;
    /** Whether device/platform command processing has ended. */
    bool simCommandEnded_;
    /** Whether the named resources may be reused after this evidence. */
    bool simResourceReusable_;
    /** Whether the compatibility wait completed successfully. */
    bool simLegacyWaitSucceeded_;
    /** Whether recovery/quarantine verified the externally visible state. */
    bool simCurrentStateVerified_ {false};
    /** No-payload, EF text, or PIN/PUK reply alternative. */
    std::variant<std::monostate, std::string, SimPinReply> simResponse_ {};
};

/**
 * @brief Describes one admitted card command and its business-scope predicate.
 *
 * @note The scope predicate may be invoked during submission while the original
 *       session is checked. It must not perform platform I/O or deliver results.
 */
struct SimCardCommandExecution {
    SimStepRef simStep_;
    SimSessionRef simSession_;
    std::vector<SimResourceKey> simResources_;
    SimEffectRequirement simEffectRequirement_;
    /** Optional local-scope recheck performed before registration. */
    std::function<bool()> simScopeCurrent_ {};
    SimCardCommandKind simKind_ {SimCardCommandKind::WriteMsisdn};
};

/**
 * @brief Describes how one evidence item is being delivered to the capability.
 */
struct SimCardCommandDelivery {
    SimEffectKnowledge simEffect_;
    bool simIsInitialResultDelivery_;
    /** True only when business delivery and resource responsibility have settled. */
    bool simIsTransportSettled_;
};

/**
 * @brief Capability callbacks for projection and result settlement.
 *
 * The transport owns these callbacks only for the associated pending command.
 */
struct SimCardCommandHandlers {
    std::function<bool()> simProjectApplied_;
    std::function<bool(const SimCardCommandEvidence &, const SimCardCommandDelivery &)> simDeliver_;
};
/**
 * @brief Classifies the handoff state immediately after platform submission.
 *
 * ConfirmedNotSent permits cancellation. HandoffAccepted records an accepted
 * handoff; HandoffUnknown retains association and awaits concrete evidence.
 */
enum class SimCardCommandHandoffDisposition { ConfirmedNotSent, HandoffAccepted, HandoffUnknown };
/**
 * @brief Compatibility result from a platform handoff.
 */
struct SimCardCommandHandoffResult {
    SimCardCommandHandoffDisposition simDisposition_;
    /**
     * @brief Converts the legacy boolean handoff contract to a disposition.
     * @param[in] accepted Legacy accepted handoff value.
     */
    SimCardCommandHandoffResult(bool accepted)
        : simDisposition_(accepted ? SimCardCommandHandoffDisposition::HandoffAccepted :
            SimCardCommandHandoffDisposition::ConfirmedNotSent) {}
    /**
     * @brief Constructs an explicit handoff disposition.
     * @param[in] value Explicit handoff state.
     */
    explicit SimCardCommandHandoffResult(SimCardCommandHandoffDisposition value) : simDisposition_(value) {}
};

/**
 * @brief Correlates card commands, completion evidence, and resource leases.
 *
 * A single transport owns command-to-request association and the
 * `SimResourceLease` for each admitted command. Capability owners supply only
 * their projection and delivery policy for the original session.
 *
 * A new asynchronous card capability (another EF, another APDU) follows this sequence:
 * 1. BeginLocalRequest issues the step and refuses it after Stop.
 * 2. Submit leases the resources, registers the ticket, and then calls the handoff function that talks to the
 *    platform. Evidence may arrive before that function returns.
 * 3. The host reports the result with the same ticket through AcceptEvidence. The transport calls the handlers once
 *    for the business result and keeps the lease until the device command has really ended.
 * 4. AdvanceLocalRequest continues with a second command of the same request; CloseLocalRequest ends it.
 *
 * @note Pending state is protected by `simStateMutex_`. Asynchronous evidence
 *       must carry an exact ticket; a newer request cannot consume it.
 */
class SimCardCommandTransport final {
public:
    /**
     * @brief Borrows card, resource, and epoch authorities for this transport.
     * @param[in] card Current-application authority.
     * @param[in] resources Resource admission and lease owner.
     * @param[in] epoch Runtime instance identifier retained in local requests.
     */
    SimCardCommandTransport(SimCardObservationRuntime &card, SimResourceBarrier &resources, SimRuntimeEpoch epoch);
    /**
     * @brief Starts a local-card operation step for the supplied current session.
     * @param[in] session Original card application session.
     * @param[in] completion Completion route retained by the operation store.
     * @return The first active step, or `std::nullopt` when local commands are sealed.
     */
    std::optional<SimStepRef> BeginLocalRequest(const SimSessionRef &session,
        SimCompletionPlan completion = {SimInternalCompletionRoute {{0}}, false});
    /**
     * @brief Accepts the current step result and advances its original request.
     * @param[in] original Exact step whose result is being accepted.
     * @return The next step, or `std::nullopt` when admission or the original-step check fails.
     */
    std::optional<SimStepRef> AdvanceLocalRequest(const SimStepRef &original);
    /**
     * @brief Closes the original local operation according to available transport evidence.
     * @param[in] original Exact step being closed.
     * @param[in] evidence Business-effect knowledge for the original step.
     * @param[in] transportEnded Whether the command transport has settled.
     */
    void CloseLocalRequest(const SimStepRef &original, SimEffectKnowledge evidence, bool transportEnded);
    /** @brief Prevents new local-card requests while allowing evidence for existing ones. */
    void SealLocalCommands();
    using Handoff = std::function<SimCardCommandHandoffResult(const SimCardCommandTicket &)>;
    /**
     * @brief Acquires resources, registers the original command, and hands it to the platform.
     *
     * The original session is rechecked in the card observation domain before
     * registration. A confirmed-not-sent handoff releases the lease; unknown
     * handoff state remains associated with subsequent evidence.
     *
     * @param[in] execution Original step/session, resources, scope, and command family.
     * @param[in] handoff Synchronous platform handoff function.
     * @param[in] handlers Projection and delivery callbacks retained by this command.
     * @warning A handler capture of `this` is borrowed; its owner must outlive
     *          the command's pending and drain responsibility.
     */
    void Submit(const SimCardCommandExecution &execution, const Handoff &handoff, SimCardCommandHandlers handlers);
    /**
     * @brief Accepts evidence only when it matches an exact outstanding ticket.
     * @param[in] evidence Original ticket and command/resource observations.
     * @return Whether the evidence was accepted for processing or duplicate tracking.
     */
    bool AcceptEvidence(const SimCardCommandEvidence &evidence);
    /** @brief Reports whether any command lease or result responsibility remains. */
    bool HasPending() const;
    /** @brief Snapshot of retained command associations for shutdown reconciliation. */
    struct CloseEffect {
        SimCardCommandTicket simOriginal_;
        std::vector<SimResourceKey> simResources_;
        SimEffectKnowledge simEffect_;
        bool simSubmitting_;
        bool simDelivering_;
        /** Whether an initial result has already escaped the transport. */
        bool simBusinessResultOffered_;
        /** Whether recovery requires verified current-state evidence. */
        bool simQuarantined_;
    };
    /** @return Current retained command and resource responsibilities, by request. */
    std::vector<CloseEffect> ReadCloseEffects() const;
private:
    /** @brief State retained until business delivery and resource completion both settle. */
    struct Pending {
        SimCardCommandTicket simTicket_;
        /** Resources of this command. The barrier must accept their release or recovery before the entry is removed. */
        SimResourceLease simLease_;
        /** Shared immutable callback bundle retained through drain. */
        std::shared_ptr<const SimCardCommandHandlers> simHandlers_;
        bool simSubmitting_ {true};
        bool simDelivering_ {false};
        bool simDelivered_ {false};
        bool simQuarantined_ {false};
        SimEffectKnowledge simEffect_ {SimEffectKnowledge::Unknown};
        /** Ordered evidence queue consumed outside the mutex and callback domain. */
        std::vector<SimCardCommandEvidence> simEvidence_;
        bool simContradictoryEvidence_ {false};
    };
    /** @brief Drains accepted evidence without holding the transport state mutex across callbacks. */
    void DrainEvidence(SimRequestId request);
    /** Non-null borrowed authority for current-session checks. */
    SimCardObservationRuntime &simCardObservationRuntime_;
    /** Non-null borrowed owner of resource admission and lease completion. */
    SimResourceBarrier &simResourceBarrier_;
    /** Serializes the local operation store and `simPending_`. */
    mutable std::mutex simStateMutex_;
    /** One retained entry per original request; removed only after transport settlement. */
    std::map<SimRequestId, Pending> simPending_;
    /** Local-request process state; Card does not own business retry policy. */
    SimRuntimeOperationStore simLocalCommandOperationStore_;
    /** Admission gate closed by shutdown before draining already registered work. */
    bool simIsAcceptingLocalCommands_ {true};
};
} // namespace OHOS::Telephony::MultiSim
#endif
