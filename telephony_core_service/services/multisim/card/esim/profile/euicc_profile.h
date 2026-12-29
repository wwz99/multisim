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

namespace OHOS::Telephony::MultiSim {
/** @brief The last four commands address the notification file, including the destructive remove primitive. */
enum class SimEuiccRead { EID, INVENTORY, INFO2, LIST, RETRIEVE_LIST, RETRIEVE, REMOVE };

/** @brief Verified host facts for one slot. A reserved route remains unavailable even when advertised. */
struct SimEuiccAccess {
    bool simFeatureEnabled_ = false;
    bool simSlotSupported_ = false;
    bool simReserved_ = false;
    bool simSupportsMep_ = false;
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
    int32_t simPort_ = 0;
    std::string simEid_;
    // Both successful list responses feed this cache. Only ListNotifications directly returns it.
    std::vector<SimEuiccNotice> simListed_;
};
} // namespace OHOS::Telephony::MultiSim
#endif // OHOS_TELEPHONY_MULTISIM_CARD_ESIM_PROFILE_EUICC_PROFILE_H
