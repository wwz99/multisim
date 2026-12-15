/*
 * Copyright (c) 2026 multisim contributors.
 * Licensed under the Apache License, Version 2.0.
 */
#ifndef OHOS_TELEPHONY_MULTISIM_PIN_UNLOCK_RUNTIME_H
#define OHOS_TELEPHONY_MULTISIM_PIN_UNLOCK_RUNTIME_H

#include "card/runtime/card_command_transport.h"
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
     * @note Reply evidence, including wait expiration, must return with the original ticket.
     */
    virtual bool SubmitUnlockPuk(
        const SimCardCommandTicket &ticket, const std::u16string &puk, const std::u16string &newPin) = 0;
};

/**
 * @brief Reconciles PIN/PUK transport evidence into card state and caller completion.
 *
 * Credentials are captured only for the command completion callback and are
 * republished after the original session accepts a confirmed unlock.
 */
class SimPinUnlockRuntime final {
public:
    /**
     * @brief Borrows the card, transport, I/O, and completion authorities.
     * @param[in] card Current-session authority.
     * @param[in] transport Card command and resource owner.
     * @param[in] io PIN/PUK I/O bridge.
     * @param[in] completion PIN result/state consumer.
     */
    SimPinUnlockRuntime(SimCardObservationRuntime &card, SimCardCommandTransport &transport,
        SimPinIoPort &io, SimPinCompletionPort &completion);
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
private:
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
    SimCardObservationRuntime &simCardObservationRuntime_;
    SimCardCommandTransport &simCommandTransport_;
    SimPinIoPort &simCardIoPort_;
    /** Borrowed completion owner; it must remain valid through late command evidence. */
    SimPinCompletionPort &simCompletionPort_;
};
} // namespace OHOS::Telephony::MultiSim
#endif
