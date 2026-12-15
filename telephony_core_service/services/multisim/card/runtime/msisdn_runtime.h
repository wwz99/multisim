/*
 * Copyright (c) 2026 multisim contributors.
 * Licensed under the Apache License, Version 2.0.
 */
#ifndef OHOS_TELEPHONY_MULTISIM_MSISDN_RUNTIME_H
#define OHOS_TELEPHONY_MULTISIM_MSISDN_RUNTIME_H

#include "account/number/show_number_runtime_port.h"
#include "card/runtime/card_command_transport.h"

namespace OHOS::Telephony::MultiSim {
using SimMsisdnTransportTicket = SimCardCommandTicket;
using SimMsisdnTransportEvidence = SimCardCommandEvidence;

/**
 * @brief Platform bridge for one-session MSISDN reads, writes, and cache publication.
 */
class SimMsisdnPlatformPort {
public:
    /** @brief Allows polymorphic port implementations to be destroyed through this interface. */
    virtual ~SimMsisdnPlatformPort() = default;
    /**
     * @brief Returns the physical resource for the slot, if the bridge can resolve it.
     * @param[in] slot Physical slot used by the installed bridge.
     * @return The physical resource key, or no value when unresolved.
     */
    virtual std::optional<SimResourceKey> ResourceFor(SimSlotId slot) const = 0;
    /**
     * @brief Reads the installed records cache for the exact requested session.
     * @param[in] session Exact card session to read.
     * @return A session-tagged number view, or no cached value.
     */
    virtual std::optional<SimCardNumberView> ReadCachedNumber(const SimSessionRef &session) const = 0;
    /**
     * @brief Publishes a number into the installed cache for its original session.
     * @param[in] view Number/tag snapshot with its original session.
     * @note The bridge must reject an invalidated session at the actual commit point.
     */
    virtual void AcceptWrittenNumber(const SimCardNumberView &view) = 0;
    /**
     * @brief Hands an original ticket to the records write path.
     *
     * The first, unnamed declaration input is the exact original transport
     * ticket to preserve through submission, completion, and late evidence.
     *
     * @param[in] alphaTag Alpha text accepted by the installed records path.
     * @param[in] number Telephone number accepted by the installed records path.
     * @return `false` only when the bridge proves the command was not sent.
     * @note Completion and timeout evidence must return through the module ingress
     *       with the original transport ticket.
     */
    virtual bool SubmitNumberWrite(const SimMsisdnTransportTicket &, const std::u16string &alphaTag,
        const std::u16string &number) = 0;
};
/**
 * @brief Card-owned MSISDN cache and write slice of the SIM runtime.
 *
 * Session validity is checked by Card and physical execution is handed to the
 * installed records bridge through `SimCardCommandTransport`.
 */
class SimMsisdnRuntime final : public SimShowNumberRuntimePort {
public:
    /**
     * @brief Borrows the session, transport, and platform authorities.
     * @param[in] card Current-session authority.
     * @param[in] transport Card command and resource owner.
     * @param[in] platform Installed MSISDN I/O bridge.
     */
    SimMsisdnRuntime(SimCardObservationRuntime &card, SimCardCommandTransport &transport,
        SimMsisdnPlatformPort &platform);
    /**
     * @brief Binds the non-owning result consumer used for write completions.
     * @param[in] sink Result owner that remains valid through callback delivery.
     */
    void BindNumberSink(SimMsisdnResultSink &sink) { simResultSink_ = &sink; }
    /**
     * @brief Reads a cached number only while its session remains current.
     * @param[in] session Exact card session to read.
     * @return A current session-matching number view, or no value.
     */
    std::optional<SimCardNumberView> ReadMsisdnCache(const SimSessionRef &session) const override;
    /**
     * @brief Submits an MSISDN write associated with the request's original session.
     * @param[in] request Original step, session, tag, and number snapshot.
     * @warning Async handlers capture this runtime by reference. Its module owner
     *          must keep it alive until command drain completes.
     */
    void WriteMsisdn(const SimMsisdnWriteRequest &request) override;
private:
    SimCardObservationRuntime &simCardObservationRuntime_;
    SimCardCommandTransport &simCommandTransport_;
    SimMsisdnPlatformPort &simPlatformPort_;
    /** Borrowed consumer; it must remain valid while this runtime can deliver results. */
    SimMsisdnResultSink *simResultSink_ {nullptr};
};
} // namespace OHOS::Telephony::MultiSim
#endif
