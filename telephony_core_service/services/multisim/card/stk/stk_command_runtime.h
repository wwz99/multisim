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

/**
 * @file Card-side STK command runtime for Envelope, Terminal Response and Call Setup.
 *
 * Keeps the admission and result contract of StkManager/StkController for the three client
 * commands while associating every modem reply with the request that produced it. The runtime
 * owns the in-flight records and never blocks: the caller reads a record's result once the
 * modem replied or its wait budget expired. The modem path, card presence and the vendor
 * confirmation hook stay behind SimStkCommandPort.
 */
#ifndef OHOS_TELEPHONY_MULTISIM_CARD_STK_STK_COMMAND_RUNTIME_H
#define OHOS_TELEPHONY_MULTISIM_CARD_STK_STK_COMMAND_RUNTIME_H

#include <cstddef>
#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <string>

#include "infrastructure/sim_identity.h"

namespace OHOS::Telephony::MultiSim {
/** @brief Client command the card application receives through the modem. */
enum class SimStkCommandKind { ENVELOPE, TERMINAL_RESPONSE, CALL_SETUP };

/**
 * @brief Result of one STK command as the Card owner observed it.
 *
 * OK corresponds to TELEPHONY_SUCCESS. Envelope and Terminal Response keep OK even when the
 * modem reported an error, as Legacy does; only Call Setup reports REJECTED
 * (TELEPHONY_ERR_FAIL). TIMEOUT is TELEPHONY_ERR_RIL_CMD_FAIL for Envelope/Terminal
 * Response and TELEPHONY_ERR_FAIL for Call Setup. NO_CARD, INVALID_SLOT and UNAVAILABLE
 * correspond to TELEPHONY_ERR_NO_SIM_CARD, TELEPHONY_ERR_SLOTID_INVALID and
 * TELEPHONY_ERR_LOCAL_PTR_NULL.
 */
enum class SimStkCommandOutcome { OK, REJECTED, TIMEOUT, NO_CARD, INVALID_SLOT, UNAVAILABLE };

/** @brief Length of the Terminal Response prefix that marks a user confirmation. */
inline constexpr std::size_t STK_USER_CONFIRMATION_PREFIX_LENGTH = 2;
/** @brief Terminal Response prefix (command type "00") that Legacy routes to the vendor hook only. */
inline constexpr char STK_USER_CONFIRMATION_PREFIX[] = "00";

/**
 * @brief Outcome of admitting one command and the handle of its in-flight record.
 *
 * simSequence_ is set only when a record was created, that is when simAdmission_ is OK and the
 * command really went to the modem. A user confirmation reports OK without a record.
 */
struct SimStkCommandSubmission {
    SimStkCommandOutcome simAdmission_;
    std::optional<uint64_t> simSequence_;
};

/**
 * @brief Narrow transport and environment the STK runtime depends on.
 *
 * The implementing port owns the modem request path, card presence and the vendor
 * confirmation hook. The runtime never reaches the RIL or the public card state directly.
 */
class SimStkCommandPort {
public:
    virtual ~SimStkCommandPort() = default;

    /** @brief Returns whether the slot can own STK commands. */
    virtual bool IsValidSlot(SimSlotId slot) const = 0;

    /** @brief Returns whether a card is present in the slot. */
    virtual bool HasCard(SimSlotId slot) const = 0;

    /**
     * @brief Forwards one command to the modem.
     * @param[in] slot Slot that owns the card.
     * @param[in] kind Command kind.
     * @param[in] command Command bytes; empty for Call Setup.
     * @param[in] accept User answer for Call Setup; ignored otherwise.
     * @param[in] sequence Sequence the port must hand back through Complete() with the reply.
     */
    virtual void Send(SimSlotId slot, SimStkCommandKind kind, const std::string &command, bool accept,
        uint64_t sequence) = 0;

    /**
     * @brief Offers a user-confirmation Terminal Response to the vendor hook.
     * @return true when a hook took the command; the result never changes the command outcome.
     */
    virtual bool ForwardUserConfirmation(SimSlotId slot, const std::string &command) = 0;
};

/**
 * @brief Tracks the in-flight STK commands of one slot and maps each reply to the Legacy result.
 *
 * The state mutex protects the in-flight records keyed by sequence. Sequences only grow, so a
 * reply for a retired record can never name a later one; a reply for an unknown, settled,
 * other-kind or other-slot record is dropped and never settles a later command.
 */
class SimStkCommandRuntime final {
public:
    /**
     * @brief Binds the runtime to @p port.
     * @param[in] port Transport and environment; must outlive the runtime.
     */
    explicit SimStkCommandRuntime(SimStkCommandPort &port) : simPort_(port) {}

    /**
     * @brief Admits an Envelope command and forwards it to the modem.
     * @param[in] slot Slot that owns the card.
     * @param[in] command Envelope command bytes.
     * @return The admission failure, or OK with the sequence of the new in-flight record.
     */
    SimStkCommandSubmission SubmitEnvelope(SimSlotId slot, const std::string &command);

    /**
     * @brief Admits a Terminal Response; a user confirmation prefix only reaches the vendor hook.
     * @param[in] slot Slot that owns the card.
     * @param[in] command Terminal Response bytes.
     * @return The admission failure, OK without a record for a user confirmation, or OK with the new record.
     */
    SimStkCommandSubmission SubmitTerminalResponse(SimSlotId slot, const std::string &command);

    /**
     * @brief Admits the user's answer to a Call Setup proactive command and forwards it.
     * @param[in] slot Slot that owns the card.
     * @param[in] accept Whether the user accepted the call setup.
     * @return The admission failure (INVALID_SLOT for an unusable slot), or OK with the new record.
     */
    SimStkCommandSubmission SubmitCallSetup(SimSlotId slot, bool accept);

    /**
     * @brief Settles the in-flight record that carries @p sequence; other replies are dropped.
     * @param[in] slot Slot the reply belongs to.
     * @param[in] kind Command kind the reply belongs to.
     * @param[in] sequence Sequence handed to the port when the command was sent.
     * @param[in] accepted Whether the modem reported success.
     */
    void Complete(SimSlotId slot, SimStkCommandKind kind, uint64_t sequence, bool accepted);

    /**
     * @brief Retires the record @p sequence and returns its outcome.
     * @param[in] sequence Sequence returned by the submission.
     * @return OK or REJECTED when the modem replied, TIMEOUT when the record was still waiting.
     */
    SimStkCommandOutcome ReadResult(uint64_t sequence);

    /** @brief Returns whether the record @p sequence exists and is still waiting for its reply. */
    bool IsWaiting(uint64_t sequence) const;

    /** @brief Returns whether any record has not been read yet. */
    bool HasPending() const;

private:
    /** @brief One admitted command waiting for, or already holding, its modem reply. */
    struct InFlight {
        SimSlotId simSlot_;
        SimStkCommandKind simKind_;
        bool simSettled_;
        bool simAccepted_;
    };

    SimStkCommandOutcome Admit(SimSlotId slot, bool reportInvalidSlot) const;
    SimStkCommandSubmission Submit(SimSlotId slot, SimStkCommandKind kind, const std::string &command, bool accept);

    SimStkCommandPort &simPort_;
    mutable std::mutex simInFlightMutex_;
    std::map<uint64_t, InFlight> simInFlight_;
    uint64_t simNextSequence_ {1};
};
} // namespace OHOS::Telephony::MultiSim
#endif // OHOS_TELEPHONY_MULTISIM_CARD_STK_STK_COMMAND_RUNTIME_H
