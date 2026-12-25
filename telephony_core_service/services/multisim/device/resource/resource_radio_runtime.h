/*
 * Copyright (c) 2026 multisim contributors.
 * Licensed under the Apache License, Version 2.0 (the "License");
 */
#ifndef OHOS_TELEPHONY_MULTISIM_DEVICE_RESOURCE_RESOURCE_RADIO_RUNTIME_H
#define OHOS_TELEPHONY_MULTISIM_DEVICE_RESOURCE_RESOURCE_RADIO_RUNTIME_H

#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <variant>
#include <vector>
#include "device/resource/resource_barrier.h"
#include "role_assignment/primary/radio_execution_port.h"

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Adapts Role Assignment radio commands to the Device resource and transport boundary.
 *
 * Role Assignment remains the business authority. This runtime acquires the
 * complete physical resource set, associates each platform handoff with a token,
 * records command-end and reuse evidence, and forwards admitted results to the
 * Owner through its asynchronous dispatch port. External platform calls occur
 * outside the runtime lock; platform results may race with Submit return and are
 * therefore correlated under the original token and request identity.
 *
 * A dedicated Primary command is one transmission with its own lease. A three-phase switch (CHECK, UPDATE, COMPLETE)
 * sends one command per modem in every phase. All of them share one lease, because the modems are only reusable after
 * the whole round has ended; the round is kept as a Group until then.
 *
 * @note The assembly object graph owns the runtime. The runtime borrows the
 *       barrier and platform port, weakly references Owner-facing sinks, and
 *       strongly retains only queued delivery receipts until execution is proved.
 *       When both locks are needed, runtime state is acquired before barrier
 *       state; platform and dispatcher calls never run under the runtime mutex.
 */
class SimResourceRadioRuntime final : public SimRadioExecutionPort {
public:
    /**
     * @brief Selects whether the runtime observes platform state or admits commands.
     */
    enum class Mode {
        /** Reads platform state but rejects all radio command submission. */
        ObserveOnly,
        /** Admits qualified radio submissions through the Device lease and transport path. */
        Execute
    };

    /**
     * @brief Constructs a runtime for one assembly graph and one physical resource set.
     * @param[in] barrier Shared Device barrier borrowed for the assembly's lifetime.
     * @param[in] platform Platform transport borrowed for the assembly's lifetime.
     * @param[in] primaryResources Complete set used to check recovery and drain.
     * @param[in] cardPorts Verified card resources by slot, frozen for one module epoch. Slots that share a
     *                      physical domain carry the same key. Empty makes every command reserve primaryResources.
     * @param[in] mode Execute enables submission; ObserveOnly preserves observation without sending.
     * @pre All borrowed dependencies outlive this runtime.
     */
    SimResourceRadioRuntime(SimResourceBarrier &barrier, SimRadioPlatformPort &platform,
        std::vector<SimResourceKey> primaryResources, Mode mode,
        std::map<SimSlotId, SimResourceKey> cardPorts = {});

    /**
     * @brief Binds the business result consumer through weak ownership.
     * @param[in] sink Shared Owner object; expiration makes future Owner delivery unbound.
     * @pre Assembly binds the sink before publishing the runtime for callbacks or queries.
     * @note The runtime copies the control-block reference as weak ownership and never extends sink lifetime.
     */
    void BindResultSink(const std::shared_ptr<SimRadioResultSink> &sink) { simResultSink_ = sink; }

    /**
     * @brief Binds the serialized Owner dispatcher through weak ownership.
     * @param[in] dispatch Dispatcher retained by Assembly; expiration is handled as an unavailable delivery path.
     * @pre Assembly binds the dispatcher before publishing the runtime for command execution.
     * @note The runtime does not own or stop the dispatcher's execution domain.
     */
    void BindOwnerDispatch(const std::shared_ptr<SimRadioOwnerDispatchPort> &dispatch)
    {
        simRadioOwnerDispatchPort_ = dispatch;
    }

    /**
     * @brief Applies startup recovery evidence through the runtime's Device barrier.
     * @param[in] key Registered physical resource key.
     * @param[in] evidence Same-epoch proof that prior execution ended and the resource is reusable.
     * @return True when the barrier accepted the evidence.
     */
    bool Initialize(const SimResourceKey &key, const SimInitialRecoveryEvidence &evidence);

    /**
     * @brief Reads and validates the platform's Primary radio observation.
     * @param[in] slot Legacy route used by the platform observation API.
     * @return The observation with protocol routing removed when native members,
     *         routes, revisions, or the target member are contradictory.
     */
    SimPrimaryRadioObservation ReadPrimaryRadioObservation(SimSlotId slot) const override;

    /**
     * @brief Submits one qualified Primary command or protocol member when admission permits.
     * @param[in] request Original Role Assignment request, binding, protocol phase, member, and target.
     * @param[in] qualify Business gate invoked synchronously at the irreversible platform handoff permit.
     * @return ConfirmedNotSent for strict rejection, HandoffAccepted for registered
     *         transport handoff, or HandoffUnknown when the handoff may have occurred.
     * @note Device lease acquisition and token association happen under the runtime
     *       lock; SubmitPrimaryRadio runs outside it. The callback may re-enter and
     *       therefore also checks the token, group, stop state, and permit under lock.
     */
    SimRadioSubmitDisposition SwitchPrimaryRadio(const SimRadioSwitchRequest &request,
        const SimRadioSendQualification &qualify) override;

    /**
     * @brief Closes further members for the owner's ordinary or protocol round and forwards termination.
     * @param[in] owner Original request/attempt identity whose submissions are ending.
     * @param[in] domain Legacy radio domain forwarded to the platform adapter.
     * @warning ObserveOnly mode forwards no command-ending action.
     */
    void EndLegacySenseSwitch(const SimStepRef &owner, const SimRadioDomainId &domain) override;

    /**
     * @brief Retires a physically ended protocol-round receipt after the Owner acknowledges it.
     * @param[in] original Original CHECK step identity.
     * @param[in] protocolSession Protocol session associated with the completed round.
     */
    void AcknowledgeCompletedProtocolRound(const SimStepRef &original, uint32_t protocolSession) override;

    /**
     * @brief Correlates and accepts a device or transport result for the original command.
     * @param[in] deviceResult Token-correlated result plus command-end, current-state, and reuse evidence.
     * @return True when the result was accepted for the original operation; false
     *         for stale, contradictory, duplicate, or insufficiently evidenced input.
     * @note Classification occurs under lock, while Owner callbacks are dispatched
     *       later through a delivery frame so queue acceptance can be audited.
     */
    bool AcceptDeviceResult(const SimRadioDeviceResult &deviceResult);

    /**
     * @brief Accepts direct recovery evidence for one ordinary, fully settled command group.
     * @param[in] original Original ordinary command step.
     * @param[in] evidence Recovery facts for the quarantined lease.
     * @return True when the matching group had no submission in progress and all evidence released its lease.
     */
    bool Recover(const SimStepRef &original, const SimRecoveryEvidence &evidence);

    /**
     * @brief Reconciles a quarantined or stopped three-phase round as a complete original session.
     * @param[in] evidence Original CHECK identity, full member set, known no-effect
     *        result, old-round end, current-state verification, and resource reuse proof.
     * @return True only when the matching original round was removed and its recovery receipt accepted for delivery.
     */
    bool RecoverProtocolRound(const SimRadioProtocolRoundRecovery &evidence);

    /**
     * @brief Seals new command admission and observes full Device and Owner closure.
     * @return True only when the current close observation proves all local work,
     *         physical resources, queued Owner deliveries, and dispatch callbacks drained.
     * @warning Stop is permanent for this runtime and is distinct from eventual object destruction.
     */
    bool StopAcceptingAndObserveDrained();

    /**
     * @brief Seals admission and distinguishes an observed close gate from unavailable dispatch evidence.
     * @return True when drained, false when work remains, or no value when the
     *         Owner dispatch quiescence audit is unavailable.
     */
    std::optional<bool> StopAcceptingAndObserveCloseGate();

    /**
     * @brief Verifies local and external Owner callback quiescence under a stable activity revision.
     * @param[out] observedActivity Optional activity revision certified by a successful observation.
     * @return True only when no delivery frame, pending delivery, receipt, or external Owner callback remains.
     */
    bool OwnerCallbacksDrained(uint64_t *observedActivity = nullptr) const;

    /**
     * @brief Replays retained Owner deliveries after both the sink and dispatcher prove stable.
     * @return True when dispatch is confirmed or there is no work to post. This does not certify execution.
     *         False when a delivery remains pending, including after an unknown queue outcome.
     * @note After an unknown queue outcome the possibly queued delivery is retained until Owner quiescence.
     */
    bool FlushOwnerDeliveries();

    /**
     * @brief Checks only the Device-side responsibilities tracked by this runtime.
     * @return True when all owned resources are Available and no unended group,
     *         active submission, open transmission, or buffered result remains.
     */
    bool DeviceResourcesDrained() const;

    /**
     * @brief Reports whether a completed protocol-round receipt still awaits Owner acknowledgement.
     * @return True when at least one device-ended round remains in the runtime.
     */
    bool HasCompletedProtocolReceipts() const;

    /**
     * @brief Reads the current synchronized state of one barrier resource.
     * @param[in] key Physical resource key.
     * @return The barrier state, or no value for an unknown key.
     */
    std::optional<SimResourceState> ReadResourceState(const SimResourceKey &key) const;

    /**
     * @brief Returns the number of command handoffs classified as submitted by this runtime.
     * @return Monotonic runtime-local diagnostic count.
     */
    size_t SubmittedCommands() const;

    /**
     * @brief Returns the number of stale, contradictory, duplicate, or invalid results rejected.
     * @return Runtime-local rejection count.
     */
    size_t RejectedStaleResults() const;

    /**
     * @brief Reads the platform serial associated with a transport token.
     * @param[in] token Runtime-local opaque transport token.
     * @return The serial when known, otherwise no value for unknown or not-yet-associated transport.
     */
    std::optional<int32_t> ReadTransportSerial(uint64_t token) const;

    /**
     * @brief Describes an original Device command group that remains relevant to close.
     *
     * The receipt is a diagnostic snapshot, not a transferable execution lease;
     * recovery still uses the original identity and platform evidence.
     */
    struct PendingDeviceWork {
        /** Original complete-set lease retained until device termination or recovery. */
        SimResourceLease simLease_;
        /** Current protocol step whose result is outstanding. */
        SimStepRef simCurrent_;
        /** Protocol session used to reject late or wrong-round evidence. */
        uint32_t simProtocolSession_;
        /** Immutable original member set for the protocol round. */
        std::vector<SimRadioProtocolMember> simMembers_;
        /** Outstanding runtime-local transport tokens for this group. */
        std::vector<uint64_t> simTransmissions_;
        /** Whether normal completion was lost and recovery evidence is required. */
        bool simQuarantined_;
    };

    /**
     * @brief Describes one Owner delivery that is not yet provably consumed.
     */
    struct PendingOwnerWork {
        /** Original Owner request step to which the delivery belongs. */
        SimStepRef simOriginal_;
        /** Member route for a radio step; no route for whole-round recovery. */
        std::optional<SimSlotId> simMember_;
        /** Protocol session used by the original round. */
        uint32_t simProtocolSession_;
        /** Whether this is late reconciliation evidence rather than normal completion. */
        bool simLate_;
    };

    /**
     * @brief Captures the runtime's outstanding Device, receipt, and Owner responsibilities.
     *
     * This immutable observation supports shutdown audit and debugging. It does
     * not prove physical quiescence by itself; external callbacks and actual
     * resource evidence must still be checked through the close methods.
     */
    struct CloseReceipt {
        /** Activity revision covering local Owner delivery transitions. */
        uint64_t simOwnerActivity_;
        /** Number of active delivery frames that span callback submission. */
        size_t simOwnerFrames_;
        /** Device groups whose command-end responsibility has not been fully settled. */
        std::vector<PendingDeviceWork> simDevice_;
        /** Physically ended protocol rounds awaiting Owner acknowledgement. */
        std::vector<SimStepRef> simEndedRounds_;
        /** Pending and queued Owner deliveries not proven executed. */
        std::vector<PendingOwnerWork> simOwner_;
    };

    /**
     * @brief Takes a lock-consistent snapshot of close evidence.
     * @return Current Device groups, completed-round receipts, Owner work, and delivery activity.
     * @warning The snapshot is diagnostic evidence, not a barrier or promise that later activity cannot start.
     */
    CloseReceipt ReadCloseReceipt() const;
private:
    /**
     * @brief Keeps the Device-to-Owner transfer visible across callback preparation and queue acceptance.
     *
     * Begin is called under the runtime lock after the delivery source is
     * classified and before pending state is retired. It also takes the strong
     * sink and dispatcher references for the delivery. The destructor takes the
     * runtime lock and releases its frame on every return path, providing RAII
     * accounting for the interval in which the dispatcher may still accept work.
     */
    class OwnerDeliveryFrame {
    public:
        /**
         * @brief Borrows the runtime only for frame accounting.
         * @param[in] owner Runtime that outlives every active frame.
         */
        explicit OwnerDeliveryFrame(SimResourceRadioRuntime &owner) : simRuntimeOwner_(owner) {}
        /** Releases one active delivery frame by updating runtime state under lock. */
        ~OwnerDeliveryFrame();
        /**
         * @brief Registers the delivery transfer and advances Owner activity.
         * @pre The runtime mutex is held.
         */
        void Begin();
        /** @return Owner of the results, or null before Begin and after the Owner has gone. */
        const std::shared_ptr<SimRadioResultSink> &Sink() const { return simSink_; }
        /** @return Task queue of the Owner, or null before Begin and after the dispatcher has gone. */
        const std::shared_ptr<SimRadioOwnerDispatchPort> &Dispatch() const { return simDispatch_; }
        /** Copying is disabled because one stack frame represents one distinct delivery responsibility. */
        OwnerDeliveryFrame(const OwnerDeliveryFrame &) = delete;
        /** Assignment is disabled because an active frame cannot be re-owned. */
        OwnerDeliveryFrame &operator=(const OwnerDeliveryFrame &) = delete;
    private:
        /** Non-owning runtime reference valid for the frame's stack lifetime. */
        SimResourceRadioRuntime &simRuntimeOwner_;
        /** Whether destruction must return one registered frame. */
        bool simIsActive_ {false};
        std::shared_ptr<SimRadioResultSink> simSink_;
        std::shared_ptr<SimRadioOwnerDispatchPort> simDispatch_;
    };

    /**
     * @brief Tracks one ordinary command or one three-phase protocol round.
     *
     * A Group shares one physical lease across protocol members and records the
     * original request, expected membership, transport tokens, accepted/recovered
     * evidence, phase admission, and receipt-retention state.
     */
    struct Group {
        /** Complete physical lease owned by the group until completion or recovery. */
        SimResourceLease simLease_;
        /** First request, advanced in place when an intermediate protocol phase is admitted. */
        SimRadioSwitchRequest simFirst_;
        /** Required number of protocol/ordinary members. */
        uint32_t simExpected_;
        /** Normal results accepted for the current phase or round. */
        std::vector<SimRadioSwitchResult> simAccepted_ {};
        /** Late recovery results accepted after quarantine. */
        std::vector<SimRadioSwitchResult> simRecovered_ {};
        /** Number of leading entries in simRecovered_ already queued for late Owner delivery. */
        size_t simDeliveredRecovered_ {0};
        /** Routes of the members admitted to the current phase. */
        std::set<SimSlotId> simAdmittedMembers_ {};
        /** Routes of the members whose normal completion was accepted in the current phase. */
        std::set<SimSlotId> simAcceptedMembers_ {};
        /** Tokens whose handoff may have crossed the platform boundary. */
        std::set<uint64_t> simSubmittedTransmissions_ {};
        /** Tokens whose quarantined effects were individually recovered. */
        std::set<uint64_t> simRecoveredTransmissions_ {};
        /** Normal completion is prohibited until recovery evidence closes the group. */
        bool simQuarantined_ {false};
        /** At least one group member crossed the submit boundary. */
        bool simSent_ {false};
        /** An UPDATE permit was granted, so Stop must let the original round reach COMPLETE. */
        bool simUpdatePermitted_ {false};
        /** Submit calls currently inside the runtime-to-platform handoff interval. */
        uint32_t simSubmitting_ {0};
        /** One member was conclusively not sent, preventing a safe mixed group completion. */
        bool simHasNotSentMember_ {false};
        /** No further member or phase admission is allowed. */
        bool simEndRequested_ {false};
        /** UPDATE tokens retained until their error ACK can be correlated. */
        std::vector<uint64_t> simClosedUpdateTransmissions_ {};
        /** An intermediate phase completed and waits for the next protocol phase. */
        bool simAwaitingProtocolPhase_ {false};
        /** COMPLETE ended the physical round, but its receipt still awaits Owner acknowledgement. */
        bool simDeviceEnded_ {false};
    };

    /**
     * @brief Records one runtime token's original request and platform handoff state.
     */
    struct Transmission {
        /** Fence of the owning group. */
        uint64_t simFence_;
        /** Immutable request snapshot retained for result correlation. */
        SimRadioSwitchRequest simRequest_;
        /** Platform serial returned after handoff; absent while unknown or pending. */
        std::optional<int32_t> simTransportSerial_ {};
        /** The business qualification permit ran successfully at irreversible send admission. */
        bool simSendPermitted_ {false};
        /** Legacy UPDATE error retained until its NOTIFY result arrives. */
        std::optional<int32_t> simUpdateError_ {};
        /** UPDATE association is ended and no longer counts as active Device work. */
        bool simUpdateGroupEnded_ {false};
    };

    /**
     * @brief Buffers a callback that re-enters before SubmitPrimaryRadio returns.
     */
    struct BufferedSubmissionEvidence {
        /** First result for its token. Notifications and answers with another serial are kept separately. */
        SimRadioDeviceResult simFirst_;
        /** True when the same result was repeated with different evidence; neither version is trusted then. */
        bool simConflict_ {false};
    };

    /** @brief Answer to a request for a transmission: a token, or the disposition of the rejected request. */
    struct TransmissionAdmission {
        std::optional<uint64_t> simToken_ {};
        SimRadioSubmitDisposition simRejection_ {SimRadioSubmitDisposition::HandoffUnknown};
    };

    /**
     * @brief Encapsulates an ordered normal or late Owner delivery.
     */
    struct OwnerDelivery {
        /** Radio step result or whole-round recovery evidence. */
        std::variant<SimRadioSwitchResult, SimRadioProtocolRoundRecovery> simEvidence_;
        /** True when the result reconciles an earlier unresolved path. */
        bool simLate_ {false};
        /**
         * @brief Delivers the stored variant to the corresponding business sink entry.
         * @param[in,out] sink Owner sink that consumes the result.
         * @note The caller must hold a strong sink reference for the complete call.
         */
        void Deliver(SimRadioResultSink &sink) const;

        /**
         * @brief Converts this delivery into stable close-receipt identity.
         * @return Original request, optional member route, session, and late/normal responsibility.
         */
        PendingOwnerWork ReadReceipt() const;
    };

    /**
     * @brief Retains one delivery until a posted task marks it executed.
     *
     * The shared receipt is held by the runtime and captured strongly by the
     * queued lambda. An unexecuted receipt is replayed only after the dispatcher
     * proves quiescence for QueueStateUnknown.
     */
    struct OwnerDeliveryReceipt {
        /**
         * @brief Copies the delivery identity into the queue receipt.
         * @param[in] value Delivery captured by the queued task.
         */
        explicit OwnerDeliveryReceipt(const OwnerDelivery &value) : simDelivery_(value) {}
        /** Immutable evidence captured by the posted task. */
        OwnerDelivery simDelivery_;
        /** Published after sink delivery so drain audits can safely retire the receipt. */
        std::atomic<bool> simDelivered_ {false};
    };

    /**
     * @brief Finds the group already responsible for an exact phase or protocol round.
     * @param[in] request Submission to correlate.
     * @return Borrowed group pointer, or nullptr when no original group exists.
     * @pre simRuntimeMutex_ is held and remains held through use of the pointer.
     */
    Group *FindGroup(const SimRadioSwitchRequest &request);

    /**
     * @brief Advances an awaiting three-phase group to its next legal phase.
     * @param[in,out] group Original group that keeps the physical lease and fence.
     * @param[in] request First command of the UPDATE or COMPLETE phase, submitted by the Owner.
     * @return True when the group state, the phase and the request step permit it. Members are checked by the caller.
     * @pre simRuntimeMutex_ is held.
     */
    static bool AdvanceProtocolPhase(Group &group, const SimRadioSwitchRequest &request);

    /**
     * @brief Compares the exact request fields that identify one phase group.
     * @param[in] left First original request.
     * @param[in] right Second correlated request.
     * @return True for the same step, session, phase, mode, domain, and member count.
     */
    static bool SameGroup(const SimRadioSwitchRequest &left, const SimRadioSwitchRequest &right);

    /**
     * @brief Correlates a device result with the original command and notification role.
     * @param[in] request Original request associated with the transport token.
     * @param[in] result Candidate radio result.
     * @return True only for the original step, target, Binding, protocol identifiers, and valid notification phase.
     */
    static bool SameCommand(const SimRadioSwitchRequest &request, const SimRadioSwitchResult &result);

    /**
     * @brief Retires group-ended UPDATE transport records for the original request.
     * @param[in] owner Original request and attempt identity.
     * @return First retained UPDATE error, or no value when no error was observed.
     * @pre simRuntimeMutex_ is held.
     */
    std::optional<int32_t> CloseUpdateAssociations(const SimStepRef &owner);

    // Sending a command. Each of these functions requires simRuntimeMutex_, except PermitSend, which takes it.

    /**
     * @brief Checks the runtime and the request before anything is reserved.
     * @param[in] request Command to submit.
     * @param[in] qualify Business gate of the command; it is only checked for presence here.
     * @param[in] group Group that already serves this round, or null.
     */
    bool CanSubmit(const SimRadioSwitchRequest &request, const SimRadioSendQualification &qualify,
        const Group *group) const;
    /**
     * @brief Acquires the complete resource set for a new command or round.
     *
     * With card ports, a round needs the port of every member and an ordinary command that of its target. A domain
     * shared by several members is acquired once and stays held until the whole round ends.
     *
     * @param[in] request First command of the group.
     * @return The new group, or null with nothing reserved when a member has no port or a domain is not available.
     */
    Group *OpenGroup(const SimRadioSwitchRequest &request);
    /** @brief Finds or opens the group of a command and registers its transmission under a new token. */
    TransmissionAdmission AdmitTransmission(const SimRadioSwitchRequest &request,
        const SimRadioSendQualification &qualify);
    /**
     * @brief Decides at the last moment before the irreversible send whether the command may still leave.
     * @param[in] token Transmission that the platform is about to send.
     * @param[in] ownerStopping Atomic Stop state of the Owner, borrowed only during registration.
     * @return True at most once for each token.
     */
    bool PermitSend(uint64_t token, const std::atomic<bool> &ownerStopping);
    /**
     * @brief Classifies the return of the platform submit call and replays results that arrived before it.
     * @param[in] token Transmission of the call.
     * @param[in] handoff What the platform reported about the handoff.
     * @param[in,out] deliveries Receives the Owner deliveries of the replayed results.
     * @return ConfirmedNotSent only when no member of the group can have reached the modem.
     */
    SimRadioSubmitDisposition SettleHandoff(uint64_t token, const SimRadioSubmitResult &handoff,
        std::vector<OwnerDelivery> &deliveries);
    /** @brief Records that a command may have reached the modem; returns whether the platform confirmed it. */
    bool RecordHandoff(Group &group, uint64_t token, Transmission &transmission, const SimRadioSubmitResult &handoff);
    /**
     * @brief Removes early results with another transport serial and reports whether the command has any left.
     * @param[in] token Transmission whose submit call has returned.
     * @param[in] serial Transport serial of the command; without it no result can be excluded.
     */
    bool KeepOwnEarlyResults(uint64_t token, std::optional<int32_t> serial);
    void DropEarlyResults(uint64_t token);
    /** @brief Accepts the buffered results of a group in their arrival order, after its last submit call returned. */
    void ReplayEarlyResults(Group &group, std::vector<OwnerDelivery> &deliveries);

    // Accepting a result. Each of these functions requires simRuntimeMutex_.

    /**
     * @brief Accepts, buffers, reconciles, or quarantines a correlated Device result without calling Owner code.
     * @param[in] deviceResult Candidate token, result, serial, termination, state, and reuse evidence.
     * @param[in,out] deliveries Receives the Owner deliveries in order; the caller sends them after unlocking.
     * @return True when the Device result was accepted for its original responsibility.
     */
    bool AcceptDeviceResultLocked(const SimRadioDeviceResult &deviceResult, std::vector<OwnerDelivery> &deliveries);
    /** @brief Counts a result that is not accepted: stale, repeated, or without the required proof. Returns false. */
    bool RejectStaleResult();
    /** @brief Keeps a result that arrived before its submit call returned. */
    bool BufferEarlyResult(const SimRadioSwitchRequest &request, const Group *group,
        const SimRadioDeviceResult &deviceResult);
    /** @brief Stores the error answer to UPDATE, which the modem sends besides the notification. */
    bool AcceptUpdateErrorAck(Transmission &transmission, Group &group, const SimRadioSwitchResult &errorAck);
    /**
     * @brief Accepts a result for a quarantined group; it needs a verified end and a fresh state.
     * @param[in,out] group Quarantined group, removed when this result proves the end of all its commands.
     * @param[in] request Original command.
     * @param[in] deviceResult Result with its evidence.
     * @param[in,out] deliveries Receives the results as late evidence.
     */
    bool AcceptRecoveredResult(Group &group, const SimRadioSwitchRequest &request,
        const SimRadioDeviceResult &deviceResult, std::vector<OwnerDelivery> &deliveries);
    /** @brief Reports whether every modem proved that CHECK, the only phase so far, had no effect. */
    static bool ProvesCheckChangedNothing(const Group &group, const SimRadioSwitchRequest &request);
    /** @brief Accepts a normal result, or quarantines the group when the result does not prove the command's end. */
    bool AcceptCommandResult(Group &group, const SimRadioSwitchRequest &request,
        const SimRadioDeviceResult &deviceResult, std::vector<OwnerDelivery> &deliveries);
    /** @brief Ends a phase that all members have answered, and returns the lease after the last one. */
    bool CompletePhase(Group &group, const SimRadioSwitchRequest &request, std::vector<OwnerDelivery> &deliveries);
    /** @brief Removes a recovered group together with its transmissions. */
    void EraseGroup(uint64_t fence);

    /**
     * @brief Posts Owner callbacks while retaining every unposted or uncertain delivery responsibility.
     * @param[in] deliveries Ordered normal, late, or whole-round values to deliver.
     * @param[in] frame Active frame with the sink that each queued task captures and the dispatcher that posts it.
     * @return True when delivery was accepted or safely retained; false for an
     *         unavailable dispatcher or uncertain queue transition requiring replay.
     * @note QueueStateUnknown keeps the receipt that may already be executing and
     *       retains only later items as pending; neither path captures a raw pointer.
     */
    bool DeliverOwnerResults(const std::vector<OwnerDelivery> &deliveries, const OwnerDeliveryFrame &frame);

    /**
     * @brief Retires executed receipts and checks local Owner-delivery state.
     * @return True only when no local frame, pending delivery, or undelivered receipt remains.
     * @pre simRuntimeMutex_ is held.
     */
    bool LocalOwnerCallbacksDrained() const;
    /** @return True when no command holds or has lost any of the resources that a Primary command needs. */
    bool PrimaryResourcesAvailable() const;

    /**
     * @brief Audits external Owner quiescence without holding the runtime lock across dispatch.
     * @param[out] observedActivity Successful stable activity revision, if requested.
     * @return True, false, or no value when the dispatcher cannot provide a drain observation.
     * @note A weak dispatcher is promoted for the audit and revalidated with local
     *       activity after the external call.
     */
    std::optional<bool> ObserveOwnerCallbacksDrained(
        uint64_t *observedActivity = nullptr) const;

    /**
     * @brief Makes a group depend on recovery and isolates its original physical lease.
     * @param[in,out] group Group whose normal completion has become unprovable.
     * @pre simRuntimeMutex_ is held.
     */
    void Quarantine(Group &group);

    /** Protects group, transmission, delivery, stop, activity, and token state. */
    mutable std::mutex simRuntimeMutex_;
    /** Borrowed platform transport; it must outlive the runtime and is called outside simRuntimeMutex_. */
    SimRadioPlatformPort &simPlatformPort_;
    /** All domains that Primary commands may use. Drain checks them; without card ports every group acquires them. */
    std::vector<SimResourceKey> simPrimaryResources_;
    /** Physical domain of each slot, or empty when the host gives no per-card ports. Slots may share one domain. */
    const std::map<SimSlotId, SimResourceKey> simCardPorts_;
    /** Borrowed barrier owned by Assembly and shared with Card execution. */
    SimResourceBarrier &simResourceBarrier_;
    /** Immutable runtime admission policy selected at construction. */
    const Mode simRuntimeMode_;
    /** Weak Owner sink binding; a queued task owns a strong reference only for delivery. */
    std::weak_ptr<SimRadioResultSink> simResultSink_;
    /** Weak dispatcher binding; asynchronous posting and quiescence audits require a successful local lock. */
    std::weak_ptr<SimRadioOwnerDispatchPort> simRadioOwnerDispatchPort_;
    /** Permanent close gate; true rejects new command admission. */
    bool simIsStopping_ {false};
    /** Next runtime-local opaque token; exhaustion rejects handoff without wrapping. */
    uint64_t simNextRadioTransportToken_ {1};
    /** Count of handoffs classified as having reached submission. */
    size_t simSubmittedCommands_ {0};
    /** Count of stale, conflicting, duplicate, or otherwise invalid device results. */
    size_t simRejectedStaleResults_ {0};
    /** Active groups indexed by their resource fence. */
    std::map<uint64_t, Group> simGroups_;
    /** Original request associations indexed by opaque runtime transport token. */
    std::map<uint64_t, Transmission> simTransmissions_;
    /** Tokens whose platform Submit call has not yet returned. */
    std::set<uint64_t> simSubmittingTransmissions_;
    /** Early or reentrant results in arrival order, buffered while a token's Submit call is unresolved. */
    std::vector<BufferedSubmissionEvidence> simPendingSubmissionResults_;
    /** Deliveries retained because no sink/dispatcher or no confirmed queue state exists. */
    std::vector<OwnerDelivery> simPendingOwnerDeliveries_;
    /** Shared receipts retained by runtime until posted tasks publish delivery. */
    mutable std::vector<std::shared_ptr<OwnerDeliveryReceipt>> simOwnerDeliveryReceipts_;
    /** Stack-based transfer frames spanning Device classification to queue acceptance. */
    size_t simOwnerDeliveryFrames_ {0};
    /** Stable revision used to detect Owner delivery activity during lock-free dispatch audits. */
    uint64_t simOwnerDeliveryRevision_ {0};
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_DEVICE_RESOURCE_RESOURCE_RADIO_RUNTIME_H
