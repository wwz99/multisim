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
/** @file Card-side eUICC reads. Device owns admission and physical termination on both file routes. */
#ifndef OHOS_TELEPHONY_MULTISIM_CARD_ESIM_PROFILE_EUICC_PROFILE_H
#define OHOS_TELEPHONY_MULTISIM_CARD_ESIM_PROFILE_EUICC_PROFILE_H

#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <vector>
#include "card/esim/channel/euicc_channel.h"
#include "card/esim/profile_requests.h"

namespace OHOS::Telephony::MultiSim {
/** @brief The last four commands address the notification file, including the destructive remove primitive. */
enum class SimEuiccRead { EID, INVENTORY, INFO2, LIST, RETRIEVE_LIST, RETRIEVE, REMOVE };

/** @brief Verified host facts for one slot. A reserved route remains unavailable even when advertised. */
struct SimEuiccAccess {
    bool simFeatureEnabled_ = false;
    bool simSlotSupported_ = false;
    bool simReserved_ = false;
    bool simSupportsMep_ = false;
    bool simMepRefresh_ = false;
    // A missing product key defaults to true only when constructing the switch body.
    bool simMepParameterAbsent_ = false;
};

/** @brief Caller port is retained for compatibility only. It never qualifies a physical route or a binding. */
struct SimEuiccQuery {
    SimEuiccRead simRead_;
    int32_t simPort_ = 0;
    // Event mask for both lists, signed sequence for retrieve and remove.
    int32_t simArgument_ = 0;
};

/** @brief A profile reported by the card, independent of subscription and cached request identities. */
struct SimEuiccInventoryItem {
    std::string simIccid_;
    std::string simNickname_;
    std::string simProvider_;
    std::string simName_;
    std::string simMcc_;
    std::string simMnc_;
    std::string simGid1_;
    std::string simGid2_;
    int32_t simState_ = 0;
    int32_t simClass_ = 2; // Operational when omitted.
    int32_t simPolicy_ = 0;
    int32_t simPort_ = 0;
};

/** @brief Notification metadata and the complete encoded card node for forwarding to the original consumer. */
struct SimEuiccNotice {
    int32_t simSequence_ = 0;
    std::string simAddress_;
    int32_t simEvent_ = 0;
    std::string simData_;
};

/** @brief Outer failure leaves caller outputs untouched. Card codes apply only to inventory, Info2 and removal. */
struct SimEuiccReadResult {
    int32_t simOuter_ = 0;
    std::optional<int32_t> simCardCode_ {};
    std::string simEid_ {};
    std::string simInfo2_ {};
    std::vector<SimEuiccInventoryItem> simInventory_ {};
    std::vector<SimEuiccNotice> simNotices_ {};
    SimEuiccNotice simNotice_ {};
};

/** @brief Only an engaged result completes the caller. An empty action issues no modem command. */
struct SimEuiccReadStep {
    SimEuiccChannelAction simAction_ {};
    std::optional<SimEuiccReadResult> simResult_ {};
};

/** @brief Card commands sharing the ordinary file. CANCEL_SESSION is an ISD-R operation with its own response. */
enum class SimProfileOperation {
    DISABLE, SWITCH, DELETE_PROFILE, NICKNAME, RESET_MEMORY, GET_SMDP, GET_SMDS, SET_SMDP, CANCEL_SESSION
};

/** @brief Caller values retained until command encoding. The requested port never authorizes device access. */
struct SimProfileCommand {
    SimProfileOperation simOperation_;
    int32_t simPort_ = 0;
    std::string simIccid_ {};
    // UTF-8 nickname or address, or the transaction ID in hex for cancellation.
    std::string simText_ {};
    // Cancel reason or reset option. Reset uses the installed fixed bit string for every option.
    int32_t simOption_ = 0;
    // These legacy flags are accepted independently of the product's MEP refresh policy.
    bool simRefresh_ = false;
    bool simForceDisableProfile_ = false;
};

/** @brief Card observations at the two disable nodes. The receiver resolves the current subscription at each node.
 * @note This observer owns no parameter store. Its owner must keep it alive through all original completion frames.
 */
class SimProfileRecoveryObserver {
public:
    /** @brief The caller retains ownership through drain. */
    virtual ~SimProfileRecoveryObserver() = default;
    /** @brief Observes the original output point without feeding a write result back into the card operation.
     * @param[in] original Request and endpoint, borrowed during the unlocked call.
     * @param[in] key Exact legacy parameter name with static lifetime.
     * @param[in] cardCode Absent before open, present after file return including channel failure and timeout.
     */
    virtual void OnDisableHint(const SimEuiccOpenRef &original, const char *key, std::optional<int32_t> cardCode) = 0;

protected:
    /** @brief Only concrete receivers can be created. */
    SimProfileRecoveryObserver() = default;
    /** @brief The registered observer keeps a stable address. */
    SimProfileRecoveryObserver(const SimProfileRecoveryObserver &) = delete;
    /** @brief A registration cannot be replaced. */
    SimProfileRecoveryObserver &operator=(const SimProfileRecoveryObserver &) = delete;
    /** @brief Outstanding callbacks retain their original destination. */
    SimProfileRecoveryObserver(SimProfileRecoveryObserver &&) = delete;
    /** @brief Outstanding callbacks cannot be transferred. */
    SimProfileRecoveryObserver &operator=(SimProfileRecoveryObserver &&) = delete;
};

/** @brief Original caller projection. Only a valid switch return reaches the existing preference continuation. */
struct SimProfileChangeResult {
    SimEuiccPrimitiveResult simLegacy_ {0, std::nullopt};
    // Address or unmodified cancellation body. An empty address can still have outer success on SM-DS.
    std::string simResponse_ {};
    bool simReachedLegacyPreferenceNode_ = false;
};

/** @brief A command to submit after unlocking, or the file's one terminal result for this caller. */
struct SimProfileChangeStep {
    SimEuiccChannelAction simAction_ {};
    std::optional<SimProfileChangeResult> simResult_ {};
};

/** @brief Owns ordinary and low-priority files for one application generation.
 * @note The host keeps both device routes and this object alive through Stop, device end and call-frame drain.
 * Every admitted operation must use a fresh LocalCard step. Route timers and replies back to this same instance.
 */
class SimEuiccProfile final {
public:
    /** @brief Creates two independent files using one generation and product access snapshot.
     * @param[in] session Verified original application.
     * @param[in] access Feature, support, reservation and MEP facts for its slot.
     * @param[in] ordinary Borrowed device route for chip and inventory requests.
     * @param[in] low Borrowed notification route. Shared physical domains require the same Device barrier key.
     */
    SimEuiccProfile(const SimSessionRef &session, SimEuiccAccess access, SimEuiccChannelPort &ordinary,
        SimEuiccChannelPort &low);
    /** @brief The file owner has a unique completion route. */
    SimEuiccProfile(const SimEuiccProfile &) = delete;
    /** @brief Live device associations cannot be overwritten. */
    SimEuiccProfile &operator=(const SimEuiccProfile &) = delete;
    /** @brief The completion route needs a stable address. */
    SimEuiccProfile(SimEuiccProfile &&) = delete;
    /** @brief Pending callers cannot change owners. */
    SimEuiccProfile &operator=(SimEuiccProfile &&) = delete;

    /** @brief Reads only the ordinary request cache without opening a channel.
     * @param[in] session Caller application and generation.
     * @param[out] port Last requested ordinary port, initially zero. Unchanged on rejection.
     * @return Legacy status, with feature rejection preceding the slot check.
     */
    int32_t GetEsimPortIndex(const SimSessionRef &session, int32_t &port) const;

    /** @brief Registers the waiter before exclusive submission. Info2 updates the port even on open failure.
     * @param[in] original Fresh request for this application.
     * @param[in] query Card operation and its parameters.
     * @return Immediate failure or cache hit, otherwise no value while FinishWait owns the next step.
     * @note FinishWait may run inline before this method returns.
     */
    std::optional<SimEuiccReadResult> Begin(const SimEuiccOpenRef &original, const SimEuiccQuery &query);

    /** @brief Borrows the selected channel for device open replies, deadlines, close and end evidence.
     * @param[in] read Operation from the original registration.
     * @return File route valid for the lifetime of this profile owner.
     * @warning Only this owner selects the command and starts the transfer. Pass APDU responses through Reply.
     */
    SimEuiccChannel &Channel(SimEuiccRead read);

    /** @brief Continues the original channel's FinishWait callback exactly once.
     * @param[in] original Captured request identity.
     * @param[in] result Real open or timeout outcome.
     * @return Encoded transmit action, cleanup, immediate error or an empty step for an obsolete callback.
     */
    SimEuiccReadStep Opened(const SimEuiccOpenRef &original, SimEuiccOpenResult result);

    /** @brief Dispatches one modem response using the operation's status and continuation rules.
     * @param[in] command Original wire association.
     * @param[in] reply Raw modem reply or submission result.
     * @param[in] current Current application, absent on removal.
     * @return Continuation, close or no new command for a pending or stale reply.
     */
    SimEuiccChannelAction Reply(const SimEuiccCommandRef &command, const SimEuiccApduReply &reply,
        const std::optional<SimSessionRef> &current);

    /** @brief Accepts a FINISH from the original channel's close acknowledgement or deadline.
     * @param[in] finish Unmodified channel result with the original association.
     * @param[in] current Current application at publication, absent on removal.
     * @return Caller result once, or no value for obsolete or incomplete steps.
     * @note Device reuse still requires ConfirmEnd, even after the caller was released.
     */
    std::optional<SimEuiccReadResult> Finish(const SimEuiccChannelAction &finish,
        const std::optional<SimSessionRef> &current);

    /** @brief Registers an ordinary-file operation before the disable hint and exclusive open.
     * @param[in] original Fresh local step on this session. Device admission belongs to the original route.
     * @pre Use the verified device route and original capacity reservation for switch and disable.
     * @note Only Device can settle a write effect. A returned enum or local timeout cannot release capacity.
     * @param[in] command Caller command copied before the first external handoff.
     * @param[in,out] observer Borrowed until the last completion returns. Callbacks run without the file lock.
     * @return Immediate refusal or failure, or no value when the grant callback owns delivery, possibly inline.
     */
    std::optional<SimProfileChangeResult> BeginChange(const SimEuiccOpenRef &original,
        const SimProfileCommand &command, SimProfileRecoveryObserver &observer);

    /** @brief Borrows the ordinary file for open, deadlines, close and final device evidence.
     * @return The same channel used by inventory reads. Route APDU responses through Reply.
     */
    SimEuiccChannel &ChangeChannel();

    /** @brief Consumes the original grant and prepares a single STORE DATA submission or cleanup.
     * @param[in] original Original waiter from FinishWait.
     * @param[in] result Device channel outcome.
     * @param[in] current Current session, absent after removal.
     * @return Empty for stale or duplicate grants, otherwise an action or immediate file failure.
     */
    SimProfileChangeStep ChangeOpened(const SimEuiccOpenRef &original, SimEuiccOpenResult result,
        const std::optional<SimSessionRef> &current);

    /** @brief Projects a closed operation once and emits the second disable hint after selecting its result.
     * @param[in] finish Unmodified FINISH from this file's channel.
     * @param[in] current Current session at publication, absent after removal.
     * @return Original caller output or no value for an unrelated or repeated completion.
     * @note Stop and stale sessions suppress new effects. Device release still requires separate evidence.
     */
    std::optional<SimProfileChangeResult> FinishChange(const SimEuiccChannelAction &finish,
        const std::optional<SimSessionRef> &current);

    /** @brief Seals admission. Original callbacks, deadlines and cleanup must still be routed until drain. */
    void Stop();
    /** @brief Checks both file obligations after Stop.
     * @return True when no registered caller or channel remains. Host frames must also exit before destruction.
     */
    bool IsDrained() const;

private:
    /** @brief An open waiter becomes a transfer once. The file stays occupied until the caller is settled. */
    struct Pending {
        SimEuiccOpenRef simOriginal_;
        SimEuiccQuery simQuery_;
        bool simIssued_ = false;
    };

    /** @brief At most one ordinary read or change can own the file. The observer is borrowed through drain. */
    struct PendingChange {
        SimEuiccOpenRef simOriginal_;
        SimProfileCommand simCommand_;
        SimProfileRecoveryObserver &simObserver_;
        bool simIssued_ = false;
        bool simInvalidated_ = false;
        std::optional<SimEuiccCommandRef> simWire_ {};
    };

    SimProfileChangeResult DecodeChange(SimProfileOperation operation, const SimEuiccApduResult &response);
    int32_t CheckAccess(const SimSessionRef &session) const;
    std::optional<Pending> *Find(const SimEuiccOpenRef &original);
    SimEuiccReadResult Decode(SimEuiccRead read, const SimEuiccApduResult &response);

    const SimSessionRef simSession_;
    const SimEuiccAccess simAccess_;
    SimEuiccChannel simOrdinary_;
    SimEuiccChannel simLow_;
    // Guards admission and both per-file caches below. Never hold it over a port callback.
    mutable std::mutex simProfileMutex_;
    bool simStopped_ = false;
    std::optional<Pending> simOrdinaryWait_;
    std::optional<Pending> simLowWait_;
    std::optional<PendingChange> simChangeWait_;
    // Parse failures after a wakeup can expose these values within this file generation only.
    std::string simDefaultDpAddress_;
    std::string simDsAddress_;
    int32_t simPort_ = 0;
    std::string simEid_;
    // Both successful list responses feed this cache. Only ListNotifications directly returns it.
    std::vector<SimEuiccNotice> simListed_;
};
} // namespace OHOS::Telephony::MultiSim
#endif // OHOS_TELEPHONY_MULTISIM_CARD_ESIM_PROFILE_EUICC_PROFILE_H
