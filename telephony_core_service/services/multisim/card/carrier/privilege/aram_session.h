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
/** @file Card's ARA-M rule loader. The existing logical channel owns selection and wire correlation. */

#ifndef OHOS_TELEPHONY_MULTISIM_CARD_CARRIER_ARAM_SESSION_H
#define OHOS_TELEPHONY_MULTISIM_CARD_CARRIER_ARAM_SESSION_H

#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

#include "card/carrier/privilege/carrier_privilege.h"
#include "card/esim/channel/euicc_channel.h"

namespace OHOS::Telephony::MultiSim {
/** @brief State notifications consumed by the privilege controller. LOCKED preserves the last observation. */
enum class SimAramState { UNKNOWN, NOT_READY, ABSENT, LOCKED, READY, LOADED };

/** @brief Current application and a fresh LocalCard request reserved for this read and its consecutive steps. */
struct SimAramObservation {
    SimEuiccOpenRef simRequest_;
    SimAramState simState_;
};

/**
 * @brief Per-session Card bindings owned by the host through Stop, device drain and the last call frame.
 * The host routes state notifications to ObserveState and pins the session for every call, including queued ones.
 * Clocks are monotonic milliseconds. The interruptible wait returns on notification or after the requested slice.
 */
struct SimAramBindings {
    // Install the original observer before reading state. An empty removal function means registration failed.
    std::function<std::function<void()>()> simSubscribe_;
    std::function<SimAramObservation()> simReadState_;
    std::function<uint64_t()> simNowMilliseconds_;
    std::function<void(uint32_t)> simWaitMilliseconds_;
};

/**
 * @brief Owns one generation's rule snapshot and the controller's query wait.
 * The private port supplies ARA-M parameters to the same device admission route as other channel users.
 * The host executes returned TRANSMIT and CLOSE actions once on the captured lease, outside the session lock.
 * @note Stop on replacement. Keep the session and bindings alive until IsDrained and all host calls have exited.
 */
class SimAramSession final : private SimEuiccChannelPort {
public:
    /** @brief Binds an application generation without publishing a state observer.
     * @param[in] session Verified card identity including generation and host epoch.
     * @param[in,out] device Borrowed physical admission and spare cleanup route, valid through drain.
     * @param[in] bindings Host observation and scheduling operations, retained by value.
     */
    SimAramSession(const SimSessionRef &session, SimEuiccChannelPort &device, SimAramBindings bindings);
    /** @brief The subscription has a single owner. */
    SimAramSession(const SimAramSession &) = delete;
    /** @brief Live channel obligations cannot be overwritten. */
    SimAramSession &operator=(const SimAramSession &) = delete;
    /** @brief The file retains its original callback address. */
    SimAramSession(SimAramSession &&) = delete;
    /** @brief The registration cannot migrate between sessions. */
    SimAramSession &operator=(SimAramSession &&) = delete;

    /** @brief Registers once and immediately reads the authoritative state.
     * @return False on duplicate start, failed registration, missing bindings or shutdown during registration.
     * @note A failed registration can be retried before Stop. A racing Stop removes a successful registration.
     */
    bool Start();

    /** @brief Rereads state on a notification and starts an eligible load, possibly completing inline.
     * @note Superseded reads are ignored. A replacement application seals this session.
     */
    void ObserveState();

    /** @brief Applies an open event to its exact generation and wait.
     * @param[in] original Device association copied at dispatch.
     * @param[in] channelId Missing payload keeps the wait pending. Nonpositive IDs never transmit.
     * @param[in] current Live application at dispatch, absent after removal.
     * @return First GET DATA or NONE. Late positive channels go to the spare cleanup route.
     */
    SimEuiccChannelAction CompleteOpen(const SimEuiccOpenRef &original, std::optional<int32_t> channelId,
        const std::optional<SimSessionRef> &current);

    /** @brief Consumes one GET DATA event and publishes only a complete current response.
     * @param[in] command Original channel, step and wire sequence.
     * @param[in] reply Borrowed raw event. Status words do not gate rule decoding.
     * @param[in] current Live application at dispatch, absent after removal.
     * @return Continuation, close on the original route, or NONE for stale events.
     */
    SimEuiccChannelAction CompleteApdu(const SimEuiccCommandRef &command, const SimEuiccApduReply &reply,
        const std::optional<SimSessionRef> &current);

    /** @brief Settles the channel's wire deadline without releasing its physical domain.
     * @param[in] command Exact pending APDU or close.
     * @param[in] elapsedMilliseconds Time since dispatch of that command.
     * @return Original cleanup on APDU expiration or NONE. Close is never retried by this reader.
     */
    SimEuiccChannelAction ExpireCommand(const SimEuiccCommandRef &command, uint64_t elapsedMilliseconds);

    /** @brief Consumes a close acknowledgement separately from physical release.
     * @param[in] command Exact closing command.
     * @return True only for the first matching acknowledgement.
     */
    bool CompleteClose(const SimEuiccCommandRef &command);

    /** @brief Accepts device proof for the original lease and rechecks any deferred ready notification.
     * @param[in] evidence Device-confirmed end and reuse eligibility, including channel identity.
     * @return False for unrelated, insufficient or premature evidence.
     */
    bool ConfirmEnd(const SimEuiccChannelEnd &evidence);

    /** @brief Waits for this load, then checks the existing controller's built-in caller.
     * @param[out] granted Always overwritten, false when unavailable.
     * @return NO_SIM_CARD on absence, SUCCESS even for an available card with no matching rule.
     */
    SimCarrierPrivilegeStatus HasOperatorPrivileges(bool &granted);

    /** @brief Checks a trusted caller after the same bounded wait and at most one state reread.
     * @param[in] certificateHash Digest borrowed from the existing permission boundary for this call.
     * @param[in] packageName Caller package borrowed for this call.
     * @param[out] granted Always overwritten, false on absence or mismatch.
     * @return NO_SIM_CARD on absence, SUCCESS for a completed lookup.
     */
    SimCarrierPrivilegeStatus HasOperatorPrivileges(std::string_view certificateHash, std::string_view packageName,
        bool &granted);

    /** @brief Seals new work, revokes rules and removes the original observer once outside the lock. */
    void Stop();
    /** @brief Checks observer removal and physical retirement.
     * @return True only after Stop and final cleanup. The host separately joins outstanding frames.
     */
    bool IsDrained() const;

private:
    /** @brief Business progress on one lease. Discard survives a same-slot ready event until device end. */
    struct Load {
        SimEuiccOpenRef simSelection_;
        std::string simResponse_;
        bool simDiscard_ = false;
    };

    bool TryOpen(const SimEuiccOpenCommand &command) override;
    void FinishWait(const SimEuiccOpenRef &original, SimEuiccOpenResult result) override;
    void CloseSpare(const SimEuiccOpenRef &original, int32_t channelId) override;
    void Revoke();
    bool BeginLoad(const SimAramObservation &observation, uint64_t now);
    void WaitForRules();
    SimEuiccChannelAction ReadMore();

    const SimSessionRef simSession_;
    SimEuiccChannelPort &simDevice_;
    const SimAramBindings simBindings_;
    SimEuiccChannel simChannel_;

    // Protects all fields below. The channel calls FinishWait and CloseSpare synchronously under this lock.
    // Initial physical submission, host calls and spare dispatch run unlocked.
    mutable std::mutex simRulesMutex_;
    bool simStopped_ = false;
    bool simChangingObserver_ = false;
    std::function<void()> simUnsubscribe_;
    uint64_t simObservationSerial_ = 0;
    SimCarrierCardAvailability simAvailability_ = SimCarrierCardAvailability::UNAVAILABLE;
    SimCarrierPrivilegeRules simRules_;
    // Query waiting outlives a failed open and ends before close acknowledgement on a completed transfer.
    uint64_t simOpenedMilliseconds_ = 0;
    bool simTransmitting_ = false;
    bool simCanOpen_ = true;
    bool simRefreshPending_ = false;
    std::optional<Load> simLoad_;
    SimEuiccOpenResult simGrant_ {SimEuiccOpenCode::OPEN_FAILED};
    int32_t simSpareChannel_ = 0;
};
} // namespace OHOS::Telephony::MultiSim
#endif // OHOS_TELEPHONY_MULTISIM_CARD_CARRIER_ARAM_SESSION_H
