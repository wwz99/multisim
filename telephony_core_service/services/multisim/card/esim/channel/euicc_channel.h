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
/** @file Card's per-file eUICC protocol. Device retains the shared physical lease across wait expiry and cleanup. */

#ifndef OHOS_TELEPHONY_MULTISIM_CARD_ESIM_CHANNEL_EUICC_CHANNEL_H
#define OHOS_TELEPHONY_MULTISIM_CARD_ESIM_CHANNEL_EUICC_CHANNEL_H

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>

#include "infrastructure/request/request_ref.h"

namespace OHOS::Telephony::MultiSim {
/** @brief Card result values shared with the original eUICC caller. Only OK grants an APDU channel. */
enum class SimEuiccOpenCode : int32_t {
    OK = 0,
    CHANNEL_IN_USE = 10001,
    OPEN_FAILED = 10002,
    OTHER_AID = 10003,
    AID_EMPTY = 10005
};

/** @brief Original local request and card generation, preserved even on the spare close path. */
struct SimEuiccOpenRef {
    SimStepRef simStep_;
    SimSessionRef simSession_;

    /** @brief Matches the full request, attempt and card identity.
     * @param[in] other Candidate device or timer association.
     * @return True only for the same operation.
     */
    bool operator==(const SimEuiccOpenRef &other) const
    {
        return simStep_ == other.simStep_ && simSession_ == other.simSession_;
    }
};

/** @brief Immutable submission snapshot. The MEP parameter selects the port-bearing RIL method. */
struct SimEuiccOpenCommand {
    SimEuiccOpenRef simOriginal_;
    std::u16string simAid_;
    uint32_t simWaitMilliseconds_;
    // Absent selects the ordinary RIL method. The MEP command port is independent of the profile port.
    std::optional<int32_t> simCommandPort_;
    int32_t simP2_ = -1;
};

/** @brief One wait outcome. A failed wait never exposes a late channel to the APDU caller. */
struct SimEuiccOpenResult {
    SimEuiccOpenCode simCode_;
    int32_t simChannelId_ = 0;
};

/** @brief Device evidence for the original channel lease, independently of the client wait outcome. */
struct SimEuiccChannelEnd {
    SimEuiccOpenRef simOriginal_;
    int32_t simChannelId_;
    bool simCommandEnded_;
    bool simResourceReusable_;
};

/** @brief RAW returns the first response unchanged. SPLIT waits per block. SINGLE merges a file read first. */
enum class SimEuiccApduMode { RAW, SPLIT, SINGLE };

/** @brief The original wire values are signed RIL parameters, including explicit client overrides. */
struct SimEuiccApduHeader {
    int32_t simType_ = 0;
    int32_t simInstruction_ = 0;
    int32_t simP1_ = 0;
    int32_t simP2_ = 0;
    int32_t simP3_ = 0;
};

/** @brief Card supplies encoded STORE DATA hex. Only RAW may replace the default instruction header. */
struct SimEuiccApdu {
    SimEuiccApduMode simMode_;
    std::string simHex_;
    std::optional<SimEuiccApduHeader> simOverride_ {};
};

/** @brief Correlates the client's step with the original open lease and a single wire submission. */
struct SimEuiccCommandRef {
    SimEuiccOpenRef simLease_ {};
    SimEuiccOpenRef simCaller_ {};
    int32_t simChannelId_ = 0;
    uint64_t simSequence_ = 0;

    /** @brief Separates duplicate replies, reused channel numbers and session replacements.
     * @param[in] other Captured association to compare.
     * @return True only for the same wire operation.
     */
    bool operator==(const SimEuiccCommandRef &other) const
    {
        return simLease_ == other.simLease_ && simCaller_ == other.simCaller_ &&
            simChannelId_ == other.simChannelId_ && simSequence_ == other.simSequence_;
    }
};

/** @brief Submission failure denotes the exact legacy FAIL return. Unknown handoff stays pending. */
enum class SimEuiccApduEvent { RESPONSE, MISSING_PAYLOAD, SUBMISSION_FAILED };

/** @brief Decoded RIL fields. An absent payload wakes a different path from a missing event. */
struct SimEuiccApduReply {
    SimEuiccApduEvent simEvent_;
    int32_t simSw1_ = 0;
    int32_t simSw2_ = 0;
    std::string simHex_ {};
};

/** @brief Local outcomes separate silent file failures from the numeric result returned by the raw interface. */
enum class SimEuiccApduStatus { COMPLETE, CARD_ERROR, NO_PAYLOAD, TIMEOUT, INVALIDATED, REJECTED };

/** @brief Only a completed raw exchange or a fully merged file response exposes data. */
struct SimEuiccApduResult {
    SimEuiccApduStatus simStatus_ = SimEuiccApduStatus::COMPLETE;
    int32_t simCode_ = 0;
    int32_t simSw1_ = 0;
    int32_t simSw2_ = 0;
    std::string simHex_ {};
};

/** @brief NONE rejects a stale input or busy admission. FINISH delivers one wait outcome, independent of release. */
enum class SimEuiccAction { NONE, TRANSMIT, CLOSE, FINISH };

/** @brief Owned handoff to the original route after the channel lock is released.
 * @note The host submits each command once. A zero transmit budget continues the current block's timer.
 * Only FINISH carries a client result. The lease survives close until ConfirmEnd accepts device evidence.
 */
struct SimEuiccChannelAction {
    SimEuiccAction simAction_ = SimEuiccAction::NONE;
    SimEuiccCommandRef simRef_ {};
    uint32_t simWaitMilliseconds_ = 0;
    SimEuiccApduHeader simHeader_ {};
    std::string simHex_ {};
    SimEuiccApduResult simResult_ {};
};

/** @brief Device may authorize one retry only after proving the previous close ended without effect. */
enum class SimEuiccCloseRetry { UNRESOLVED, SAFE_ON_ORIGINAL_LEASE };

/** @brief Binds one file to its original device route and caller completions. The host owns all call leases. */
class SimEuiccChannelPort {
public:
    /** @brief Allows disposal once all calls and device obligations have drained. */
    virtual ~SimEuiccChannelPort() = default;

    /** @brief Acquires the verified physical domain through SimResourceBarrier before submission.
     * @param[in] command Borrowed snapshot. Copy the association for the reply and deadline.
     * @return False only for refused admission with no device work or callbacks. Unknown handoff retains the lease.
     * @note Inline replies are allowed. Both file priorities must use the same key for a shared domain.
     */
    virtual bool TryOpen(const SimEuiccOpenCommand &command) = 0;

    /** @brief Wakes only the original waiter, including on a negative or zero ID.
     * @param[in] original Request whose completion route was registered before submission.
     * @param[in] result Outcome copied to that route.
     */
    virtual void FinishWait(const SimEuiccOpenRef &original, SimEuiccOpenResult result) = 0;

    /** @brief Submits cleanup on the original device route and retains unresolved effects for reconciliation.
     * @param[in] original Timed-out or invalidated open, still holding its original lease.
     * @param[in] channelId Positive ID returned by the late reply.
     */
    virtual void CloseSpare(const SimEuiccOpenRef &original, int32_t channelId) = 0;

protected:
    SimEuiccChannelPort() = default;
    SimEuiccChannelPort(const SimEuiccChannelPort &) = delete;
    SimEuiccChannelPort &operator=(const SimEuiccChannelPort &) = delete;
    SimEuiccChannelPort(SimEuiccChannelPort &&) = delete;
    SimEuiccChannelPort &operator=(SimEuiccChannelPort &&) = delete;
};

/**
 * @brief Owns one session's ordinary or notification file. Other files arbitrate through the device port.
 * @note The host registers a fresh local step before each call, seals a replaced session with Stop and keeps both
 * objects alive through outstanding calls and device drain. The host executes returned commands on that lease.
 * Serialize each file's selection through StartApdu, as the next grant supersedes an unused selection.
 */
class SimEuiccChannel final {
public:
    /** @brief Binds the channel to one verified session and borrows its device route until drain.
     * @param[in] session Original application, slot and generation.
     * @param[in] port Device admission, cleanup and completion route.
     * @param[in] supportsMep Verified feature setting for this route.
     */
    SimEuiccChannel(const SimSessionRef &session, SimEuiccChannelPort &port, bool supportsMep);
    /** @brief A lease and its waiter have exactly one file owner. */
    SimEuiccChannel(const SimEuiccChannel &) = delete;
    /** @brief Outstanding obligations cannot be overwritten. */
    SimEuiccChannel &operator=(const SimEuiccChannel &) = delete;
    /** @brief Reply routing requires a stable owner address. */
    SimEuiccChannel(SimEuiccChannel &&) = delete;
    /** @brief A live route cannot be replaced. */
    SimEuiccChannel &operator=(SimEuiccChannel &&) = delete;

    /** @brief Requests exclusive ISD-R access with the eight-second open budget.
     * @param[in] request Fresh local step in the current session.
     * @return True if a wait result was delivered or is owed. False means no admission.
     */
    bool OpenExclusive(const SimEuiccOpenRef &request);

    /** @brief Reuses the selected AID or starts a five-second open when no AID is selected.
     * @param[in] request Fresh local step in the current session.
     * @param[in] aid Exact client AID, compared before any device submission.
     * @return True if a wait result was delivered or is owed. False means no admission.
     */
    bool OpenForAid(const SimEuiccOpenRef &request, const std::u16string &aid);

    /** @brief Consumes one original reply. A missing payload leaves the deadline active.
     * @param[in] original Original device association.
     * @param[in] channelId Returned ID, absent for a malformed event.
     * @param[in] current Current Card observation at dispatch, absent for a removed card.
     * @return True for a consumed reply, including a rejection or a late cleanup.
     */
    bool CompleteOpen(const SimEuiccOpenRef &original, std::optional<int32_t> channelId,
        const std::optional<SimSessionRef> &current);

    /** @brief Ends the client wait without releasing physical ownership or authorizing a retry.
     * @param[in] original Timer association captured at submission.
     * @param[in] elapsedMilliseconds Monotonic duration from submission.
     * @return True only when this timer won the race to settle the wait.
     */
    bool ExpireWait(const SimEuiccOpenRef &original, uint64_t elapsedMilliseconds);

    /** @brief Consumes the selected open or reuse step and registers its first APDU before handoff.
     * @param[in] request Freshly granted LocalCard step. File operation identity stays with this caller.
     * @param[in] apdu Encoded bytes and optional raw header borrowed for the call.
     * @return TRANSMIT on admission, NONE for a stale grant, busy channel or sealed file.
     * @pre The host retains this channel and its original route through device drain.
     */
    SimEuiccChannelAction StartApdu(const SimEuiccOpenRef &request, const SimEuiccApdu &apdu);

    /** @brief Accepts one original RIL result and reserves any continuation before returning.
     * @param[in] command Association copied from the submitted APDU.
     * @param[in] reply Decoded payload, missing payload indication or explicit submission failure.
     * @param[in] current Current application session, absent after removal.
     * @return Next command or completion. NONE leaves a stale or unacknowledged step without a new handoff.
     * @note A replaced session can only clean up the old route. The host must not publish invalidated data.
     */
    SimEuiccChannelAction CompleteApdu(const SimEuiccCommandRef &command, const SimEuiccApduReply &reply,
        const std::optional<SimSessionRef> &current);

    /** @brief Stops a block after its original twenty-second wait, including all GET RESPONSE calls.
     * @param[in] block Timer association from the initial TRANSMIT of this block.
     * @param[in] elapsedMilliseconds Monotonic time since the block began.
     * @return CLOSE for a winning deadline, NONE otherwise. Only RAW exposes WAIT_TIMEOUT to the caller.
     */
    SimEuiccChannelAction ExpireApdu(const SimEuiccCommandRef &block, uint64_t elapsedMilliseconds);

    /** @brief Checks the requested AID before closing the current selection.
     * @param[in] request Fresh close step. After Stop only the original lease may initiate cleanup.
     * @param[in] aid Exact selected application identifier.
     * @return CLOSE on admission, FINISH for AID errors or NONE for stale, busy or stopped requests.
     */
    SimEuiccChannelAction CloseChannel(const SimEuiccOpenRef &request, const std::u16string &aid);

    /** @brief Settles local selection when the original close is acknowledged, regardless of response payload.
     * @param[in] command Original close attempt.
     * @return FINISH with the pending result, NONE for a stale or already settled attempt.
     * @see ConfirmEnd
     */
    SimEuiccChannelAction CompleteClose(const SimEuiccCommandRef &command);

    /** @brief Bounds normal close to two four-second waits while keeping unknown device effects isolated.
     * @param[in] command Timer association for the current close attempt.
     * @param[in] elapsedMilliseconds Monotonic duration since that attempt began.
     * @param[in] retry Device qualification for this exact command. A timeout cannot supply it.
     * @return CLOSE for a permitted retry or FINISH once the local wait ends. NONE leaves the wait pending.
     * @note Without retry clearance keep the first timer through the entire eight-second budget.
     */
    SimEuiccChannelAction ExpireClose(const SimEuiccCommandRef &command, uint64_t elapsedMilliseconds,
        SimEuiccCloseRetry retry);

    /** @brief Retires local ownership only on exact device evidence, including normal or spare close.
     * @param[in] evidence Device-confirmed termination and reuse for the lease. Zero ID denotes no open channel.
     * @return True when the original responsibility was cleared.
     */
    bool ConfirmEnd(const SimEuiccChannelEnd &evidence);

    /** @brief Seals admission and abandons a pending open. A delivered idle channel still needs normal close.
     * @note Continue routing admitted APDU deadlines, replies, close attempts and device end evidence until drain.
     */
    void Stop();

    /** @brief Checks the Card obligations after sealing.
     * @return True once stopped and settled. Host call frames must also drain before destruction.
     */
    bool IsDrained() const;

private:
    /** @brief Only OPEN grants reuse. ABANDONED still awaits a device result and RETIRING awaits end evidence. */
    enum class Phase { IDLE, WAITING, ABANDONED, OPEN, TRANSMITTING, CLOSING, RETIRING };
    /** @brief Exclusive access must reject even an identical selected AID. */
    enum class Access { EXCLUSIVE, ALLOW_SAME_AID };

    /** @brief Selects the completion or registers a wait before invoking the unlocked port.
     * @param[in] command Owned snapshot retained through potentially reentrant submission.
     * @param[in] access Whether the caller explicitly requested AID reuse.
     * @return Whether the request owns a completion.
     */
    bool Submit(const SimEuiccOpenCommand &command, Access access);

    bool IsLocalRequest(const SimEuiccOpenRef &request) const;
    SimEuiccChannelAction NextBlock();
    SimEuiccChannelAction BeginClose();
    SimEuiccChannelAction FinishClose();
    SimEuiccChannelAction MergeReply(const SimEuiccApduReply &reply);

    // One admitted transfer under simChannelMutex_. A continuation advances the wire ID but keeps the block timer.
    struct Transfer {
        SimEuiccCommandRef simCommand_ {};
        SimEuiccCommandRef simBlock_ {};
        SimEuiccApdu simApdu_ {};
        size_t simOffset_ = 0;
        std::string simMerged_;
        SimEuiccApduResult simResult_ {};
        bool simRetried_ = false;
    };

    const SimSessionRef simSession_;
    SimEuiccChannelPort &simPort_;
    const std::optional<int32_t> simCommandPort_;
    // Every guard protects the fields below until block exit. Device, timer and waiter calls run unlocked.
    mutable std::mutex simChannelMutex_;
    bool simStopped_ = false;
    Phase simPhase_ = Phase::IDLE;
    // Meaningful from registration until original end evidence, even after the waiter has left.
    SimEuiccOpenCommand simOpen_ {};
    // Only OPEN grants use. During retirement this ID is solely a key for physical end evidence.
    int32_t simChannelId_ = 0;
    // Never restart numbering on raw reuse or shutdown cleanup under the same lease.
    uint64_t simWireSequence_ = 0;
    // The most recent successful open or reuse grants one APDU. The underlying lease remains unchanged.
    std::optional<SimEuiccOpenRef> simGrant_;
    Transfer simTransfer_ {};
};
} // namespace OHOS::Telephony::MultiSim
#endif // OHOS_TELEPHONY_MULTISIM_CARD_ESIM_CHANNEL_EUICC_CHANNEL_H
