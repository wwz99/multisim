/*
 * Copyright (c) 2026 multisim contributors.
 * Licensed under the Apache License, Version 2.0.
 */
#ifndef OHOS_TELEPHONY_MULTISIM_PIN_UNLOCK_RUNTIME_H
#define OHOS_TELEPHONY_MULTISIM_PIN_UNLOCK_RUNTIME_H

#include "card/runtime/card_command_transport.h"
#include "infrastructure/request/runtime_operation_store.h"
#include <map>
#include <memory>
#include <mutex>
#include <variant>

namespace OHOS::Telephony::MultiSim {
/** @brief Resolved card application and resource snapshot for a PIN/PUK command. */
struct SimPinIoRoute {
    SimCardApplicationTarget simApplication_;
    std::vector<SimResourceKey> simResources_;
};
/**
 * @brief Route-resolution failures with a stable PIN reply meaning.
 *
 * NoCard is mapped directly to that caller result; Unavailable covers all other
 * route-resolution failure without claiming transport submission.
 */
enum class SimPinRouteFailure { NoCard, Unavailable };
/**
 * @brief Either a usable PIN route or a non-command failure.
 *
 * A route failure is a terminal reply path and must not fabricate transport evidence.
 */
using SimPinRouteResult = std::variant<SimPinIoRoute, SimPinRouteFailure>;

/** @brief Platform bridge for PIN and PUK unlock commands. */
class SimPinIoPort {
public:
    /** @brief Allows polymorphic I/O ports to be destroyed through this interface. */
    virtual ~SimPinIoPort() = default;
    /**
     * @brief Returns resources needed before route resolution.
     * @return Initial physical resource keys.
     */
    virtual std::vector<SimResourceKey> InitialResources() const = 0;
    /**
     * @brief Resolves the current card application and route for one slot.
     * @param[in] slot Requested physical slot.
     * @return Route success or the no-card/unavailable classification.
     */
    virtual SimPinRouteResult ResolvePinRoute(SimSlotId slot) = 0;
    /**
     * @brief Submits PIN verification for the exact transport ticket.
     * @param[in] ticket Original transport correlation.
     * @param[in] pin PIN value for this handoff only.
     * @return `false` only when the bridge proves no command was sent.
     */
    virtual bool SubmitUnlockPin(const SimCardCommandTicket &ticket, const std::u16string &pin) = 0;
    /**
     * @brief Submits PUK recovery and the replacement PIN for the exact ticket.
     * @param[in] ticket Original transport correlation.
     * @param[in] puk PUK value for this handoff only.
     * @param[in] newPin Replacement PIN for this handoff only.
     * @return `false` only when the bridge proves no command was sent.
     * @note Reply evidence must return with the original ticket. The PIN runtime ends the wait of the caller.
     */
    virtual bool SubmitUnlockPuk(
        const SimCardCommandTicket &ticket, const std::u16string &puk, const std::u16string &newPin) = 0;
};

/** @brief Time that a caller of UnlockPin or UnlockPuk waits for the device, in milliseconds, as in Legacy. */
inline constexpr uint64_t LEGACY_PIN_UNLOCK_WAIT_MS = 20000;

/**
 * @brief Reconciles PIN/PUK transport evidence into card state and caller completion.
 *
 * Every command that is handed to the device has a wait. If no reply has arrived when the wait ends, the caller gets
 * TimedOut once. The command itself stays pending in the transport, which keeps its resources until late evidence
 * with the original ticket proves the end. That evidence settles the command only; the caller gets no second reply.
 *
 * Credentials are captured only for the command completion callback and are
 * republished after the original session accepts a confirmed unlock.
 */
class SimPinUnlockRuntime final : public SimScheduledRetrySink {
public:
    /**
     * @brief Borrows the card, transport, I/O, and completion authorities.
     * @param[in] card Current-session authority.
     * @param[in] transport Card command and resource owner.
     * @param[in] io PIN/PUK I/O bridge.
     * @param[in] completion PIN result/state consumer.
     * @param[in] scheduler Host queue that reports the end of a wait.
     */
    SimPinUnlockRuntime(SimCardObservationRuntime &card, SimCardCommandTransport &transport,
        SimPinIoPort &io, SimPinCompletionPort &completion, SimRetrySchedulerPort &scheduler);
    /**
     * @brief Names what the scheduler calls when a wait ends. No command is sent before this.
     * @param[in] sink This runtime, sharing the ownership of the object that contains it and all its dependencies.
     */
    void BindWaitSink(const std::weak_ptr<SimScheduledRetrySink> &sink);
    /**
     * @brief Ends the wait of one command, unless the device has answered.
     * @param[in] event Request whose wait has ended.
     * @return Whether the command was still waiting.
     */
    bool AcceptScheduledProtocolRetry(const SimScheduledRetryEvent &event) override;
    /**
     * @brief Starts a PIN unlock for the resolved application on `slot`.
     * @param[in] slot Physical slot to resolve.
     * @param[in] pin PIN retained through this command.
     * @param[in] callback Original completion identity.
     */
    void Unlock(SimSlotId slot, const std::u16string &pin, SimCompletionId callback);
    /**
     * @brief Starts a PUK unlock and replacement-PIN write for the resolved application.
     * @param[in] slot Physical slot to resolve.
     * @param[in] newPin Replacement PIN retained through completion.
     * @param[in] puk PUK retained through the synchronous handoff.
     * @param[in] callback Original completion identity.
     * @warning Async handlers borrow `this`; the enclosing owner must drain pending commands first.
     */
    void UnlockPuk(SimSlotId slot, const std::u16string &newPin, const std::u16string &puk, SimCompletionId callback);
    /**
     * @brief Tells whether a caller still depends on the scheduler for the end of its wait.
     * @return True from the handoff of a command until its first reply or the end of its wait.
     */
    bool HasWaitingCaller() const;
private:
    /** @brief One caller that waits for the device. It is removed by the first reply or by the end of the wait. */
    struct Wait {
        SimCardCommandTicket simTicket_;
        /** Whether the platform still takes the command. A reply in this time is delivered after the handoff. */
        bool simSubmitting_ {true};
        /** Whether the wait ended during the handoff. */
        bool simExpired_ {false};
        std::optional<uint64_t> simSchedulerTask_ {};
    };
    using Waits = std::map<SimRequestId, Wait>;
    /** @brief Common route, session, transport, and completion reconciliation for PIN/PUK. */
    void UnlockCard(SimSlotId slot, SimCompletionId callback, SimCardCommandKind kind,
        const std::u16string &credential, const SimCardCommandTransport::Handoff &handoff);
    /**
     * @brief Turns the first result of a command into the caller's reply.
     * @param[in] session Card that received the command.
     * @param[in] evidence Device reply with its original ticket.
     * @param[in] delivery Effect and end of the command as settled by the transport.
     * @param[in] credential PIN that is valid after a successful unlock; published once when the lock state changes.
     * @return The device reply when it still applies to the same card, TimedOut, or Failed.
     */
    SimPinReply AcceptReply(const SimSessionRef &session, const SimCardCommandEvidence &evidence,
        const SimCardCommandDelivery &delivery, const std::u16string &credential);
    /**
     * @brief Starts the wait of a command that is about to be sent.
     * @param[in] ticket Original transport correlation.
     * @return `false` when the scheduler refuses; the command must not be sent, because nothing would end the wait.
     */
    bool StartWait(const SimCardCommandTicket &ticket);
    /** @brief Delivers a wait that ended during the handoff. From now on the scheduler ends it directly. */
    void FinishSubmission(SimRequestId request);
    /** @brief Forgets the wait of a request that has its reply. */
    void CancelWait(SimRequestId request);
    /** @brief Tells the transport that the wait has ended. The effect of the command stays unknown. */
    bool ExpireWait(const SimCardCommandTicket &ticket);
    SimCardObservationRuntime &simCardObservationRuntime_;
    SimCardCommandTransport &simCommandTransport_;
    SimPinIoPort &simCardIoPort_;
    /** Borrowed completion owner; it must remain valid through late command evidence. */
    SimPinCompletionPort &simCompletionPort_;
    SimRetrySchedulerPort &simRetrySchedulerPort_;
    std::weak_ptr<SimScheduledRetrySink> simWaitSink_;
    /** Protects simWaits_. It is not held while the scheduler, the transport or the platform is called. */
    mutable std::mutex simWaitMutex_;
    Waits simWaits_;
};
} // namespace OHOS::Telephony::MultiSim
#endif
