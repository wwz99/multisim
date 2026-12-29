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
/** @file Card's per-file open protocol. Device retains the shared physical lease across wait expiry and cleanup. */

#ifndef OHOS_TELEPHONY_MULTISIM_CARD_ESIM_CHANNEL_EUICC_CHANNEL_H
#define OHOS_TELEPHONY_MULTISIM_CARD_ESIM_CHANNEL_EUICC_CHANNEL_H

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
 * objects alive through outstanding calls and device drain. APDU execution and normal close belong to the user.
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

    /** @brief Retires local ownership only on exact device evidence, including normal or spare close.
     * @param[in] evidence Device-confirmed termination and reuse for the lease. Zero ID denotes no open channel.
     * @return True when the original responsibility was cleared.
     */
    bool ConfirmEnd(const SimEuiccChannelEnd &evidence);

    /** @brief Seals new calls and abandons a pending wait. Previously delivered channels still need normal close. */
    void Stop();

    /** @brief Checks the Card obligations after sealing.
     * @return True once stopped and settled. Host call frames must also drain before destruction.
     */
    bool IsDrained() const;

private:
    /** @brief Only OPEN grants reuse. ABANDONED still awaits a device result and RETIRING awaits end evidence. */
    enum class Phase { IDLE, WAITING, ABANDONED, OPEN, RETIRING };
    /** @brief Exclusive access must reject even an identical selected AID. */
    enum class Access { EXCLUSIVE, ALLOW_SAME_AID };

    /** @brief Selects the completion or registers a wait before invoking the unlocked port.
     * @param[in] command Owned snapshot retained through potentially reentrant submission.
     * @param[in] access Whether the caller explicitly requested AID reuse.
     * @return Whether the request owns a completion.
     */
    bool Submit(const SimEuiccOpenCommand &command, Access access);

    const SimSessionRef simSession_;
    SimEuiccChannelPort &simPort_;
    const std::optional<int32_t> simCommandPort_;
    // Every guard protects the fields below until block exit. Device, timer and waiter calls run unlocked.
    mutable std::mutex simChannelMutex_;
    bool simStopped_ = false;
    Phase simPhase_ = Phase::IDLE;
    // Meaningful from registration until original end evidence, even after the waiter has left.
    SimEuiccOpenCommand simOpen_ {};
    int32_t simChannelId_ = 0;
};
} // namespace OHOS::Telephony::MultiSim
#endif // OHOS_TELEPHONY_MULTISIM_CARD_ESIM_CHANNEL_EUICC_CHANNEL_H
