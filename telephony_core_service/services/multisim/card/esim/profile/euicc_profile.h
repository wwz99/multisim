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
/** @file Card eUICC files, local Profile events and binding verification. Device owns physical termination. */
#ifndef OHOS_TELEPHONY_MULTISIM_CARD_ESIM_PROFILE_EUICC_PROFILE_H
#define OHOS_TELEPHONY_MULTISIM_CARD_ESIM_PROFILE_EUICC_PROFILE_H

#include <cstdint>
#include <map>
#include <memory>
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
    /** @brief Preserves the disabled build's true capability projection without granting file access.
     * @param[in] session Exact caller application and generation.
     * @param[in] isEuiccAvailable File observation from ATR or the fallback EID lookup.
     * @return True for a positive observation cached for this valid file, or for the disabled feature.
     */
    bool IsSupported(const SimSessionRef &session, bool isEuiccAvailable);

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
    // A negative probe may be retried. A positive probe lasts only for this file generation.
    bool simIsSupported_ = false;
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

/** @brief Host event recipient held through registration and any call that already entered. */
class SimProfileEventHandler {
public:
    /** @brief Releases the recipient outside the subscription lock. */
    virtual ~SimProfileEventHandler() = default;
    /** @brief Posts an event through the existing service route. Reentry is supported.
     * @param[in] what Radio event identifier.
     * @param[in] value Global enabled count or publishing slot.
     */
    virtual void OnProfileEvent(int32_t what, int32_t value) = 0;
};

/** @brief Explicit compatibility slot sets. File availability and controller storage are separate capabilities. */
struct SimEsimRoutes {
    bool simFeatureEnabled_ = false;
    std::vector<SimSlotId> simManagerSlots_;
    std::vector<SimSlotId> simControllerSlots_;
};

/** @brief One manager's event registry. Slot guards entry but has no part in the subscription key.
 * @note The host must retain this object through Stop, drain and the exit of all dispatch frames.
 */
class SimEsimProfileEvents final {
public:
    /** @brief Starts with an empty registry and zero enabled profiles.
     * @param[in] routes Initialized manager's product slot snapshot.
     */
    explicit SimEsimProfileEvents(const SimEsimRoutes &routes);
    /** @brief Callback identity belongs to one manager. */
    SimEsimProfileEvents(const SimEsimProfileEvents &) = delete;
    /** @brief A registry cannot acquire another manager's deliveries. */
    SimEsimProfileEvents &operator=(const SimEsimProfileEvents &) = delete;
    /** @brief Dispatch retains a stable address. */
    SimEsimProfileEvents(SimEsimProfileEvents &&) = delete;
    /** @brief Active callback frames cannot migrate. */
    SimEsimProfileEvents &operator=(SimEsimProfileEvents &&) = delete;

    /** @brief Registers once per handler and event, replaying the count on every valid registration.
     * @param[in] slot Manager slot, including slots without a File.
     * @param[in] handler Shared recipient. Null is ignored.
     * @param[in] what Event to observe.
     */
    void RegisterCoreNotify(SimSlotId slot, const std::shared_ptr<SimProfileEventHandler> &handler, int32_t what);
    /** @brief Retires an exact registration across all slots. An entered callback may finish.
     * @param[in] slot Any valid manager slot.
     * @param[in] handler Original recipient. Null is ignored.
     * @param[in] what Only this event is removed.
     */
    void UnRegisterCoreNotify(SimSlotId slot, const std::shared_ptr<SimProfileEventHandler> &handler, int32_t what);
    /** @brief Accepts only legacy Profile events and retains only the enabled count for replay.
     * @param[in] slot Publishing manager slot.
     * @param[in] what Original radio identifier.
     * @param[in] param Signed count for the count event. Ignored for every other event.
     */
    void PublishEsimProfileChange(SimSlotId slot, int32_t what, int32_t param);
    /** @brief Seals delivery, discards pending posts and releases subscriptions outside the lock. */
    void Stop();
    /** @brief Checks the shutdown barrier.
     * @return True once sealed and no dispatcher owns a callback.
     */
    bool IsDrained() const;

private:
    // The identity of this object distinguishes an old subscription from re-registration of the same handler.
    struct Subscription {
        int32_t simWhat_;
        std::shared_ptr<SimProfileEventHandler> simHandler_;
    };
    struct Delivery {
        std::shared_ptr<Subscription> simSubscription_;
        int32_t simValue_;
    };
    void Dispatch();
    const SimEsimRoutes simRoutes_;
    // Orders snapshots with publications. Only one dispatcher may leave the lock with a delivery.
    mutable std::mutex simEventMutex_;
    std::vector<std::shared_ptr<Subscription>> simSubscriptions_;
    std::vector<Delivery> simPending_;
    int32_t simEnabledCount_ = 0;
    bool simDispatching_ = false;
    bool simStopped_ = false;
};

/** @brief Only VERIFIED and DENIED carry a binding result. Other outcomes preserve the current cache. */
enum class SimCaOutcome { POST_REJECTED, LOAD_FAILED, SYMBOL_MISSING, VERIFIED, DENIED, STALE };

/** @brief Host runtime and infrastructure boundary for the single shared binding library.
 * @note The host holds the queue, loader and symbol through all original callbacks and cancels timers before teardown.
 */
class SimEsimCaPort {
public:
    /** @brief The host destroys the port only after Card drain and timer cancellation. */
    virtual ~SimEsimCaPort() = default;
    /** @brief Posts work and an idle check. Inline execution is allowed.
     * @param[in] ticket Return this opaque ticket to Run and CheckIdle on this same owner.
     * @param[in] delayMilliseconds Delay for the idle check measured from submission.
     * @return False only if neither callback will run. Accepted work must reach Run even during shutdown.
     */
    virtual bool Post(uint64_t ticket, uint32_t delayMilliseconds) = 0;
    /** @brief Opens libesim_ca.z.so on first use.
     * @return True if the handle is owned and must be closed.
     */
    virtual bool Open() = 0;
    /** @brief Resolves CAEsimStartEuiccCheckBinding in the open handle.
     * @return True if the required symbol is usable.
     */
    virtual bool Resolve() = 0;
    /** @brief Performs the synchronous legacy binding call with no Card mutex held.
     * @param[in] slot Original controller slot.
     * @param[in] command Original bytes and length borrowed until return.
     * @return Raw CA result at real completion.
     */
    virtual bool Verify(SimSlotId slot, const std::string &command) = 0;
    /** @brief Invalidates the symbol and releases the one open handle. */
    virtual void Close() = 0;
    /** @brief Settles one original request on its host route, including failed submissions.
     * @param[in] original Borrowed request and card generation.
     * @param[in] outcome Terminal diagnostic for this request.
     */
    virtual void Complete(const SimEuiccOpenRef &original, SimCaOutcome outcome) = 0;
};

/** @brief Card owner of the cross-slot binding cache and accepted uses of one host library.
 * @note The host retains this object and port through Stop, drain, timer cancellation and caller-frame exit.
 */
class SimEsimVerification final {
public:
    /** @brief Captures the product's independent public and controller routes.
     * @param[in] routes Stable feature and slot snapshot.
     * @param[in,out] port Borrowed serialized library operations and external runtime.
     */
    SimEsimVerification(const SimEsimRoutes &routes, SimEsimCaPort &port);
    /** @brief Releases an idle library after the host has drained original tasks. */
    ~SimEsimVerification();
    /** @brief Library ownership cannot be duplicated. */
    SimEsimVerification(const SimEsimVerification &) = delete;
    /** @brief Results cannot be shared between graphs. */
    SimEsimVerification &operator=(const SimEsimVerification &) = delete;
    /** @brief Accepted tickets retain the original owner. */
    SimEsimVerification(SimEsimVerification &&) = delete;
    /** @brief The host's callback target has a stable address. */
    SimEsimVerification &operator=(SimEsimVerification &&) = delete;

    /** @brief Applies an ordered observation from the Card session owner. Replacement clears the old result.
     * @param[in] slot Controller storage route.
     * @param[in] current Current session or absence at removal.
     */
    void ObserveSession(SimSlotId slot, const std::optional<SimSessionRef> &current);
    /** @brief Queries the slot cache independently of ordinary File admission.
     * @param[in] slot Manager route.
     * @param[out] verified Unchanged on error. A valid route without controller storage reads false.
     * @return Zero, feature unsupported or invalid slot, in legacy validation order.
     */
    int32_t GetEsimCaVerifyResult(SimSlotId slot, bool &verified) const;
    /** @brief Applies a synchronous manager result. A positive result requires card presence.
     * @param[in] slot Manager route.
     * @param[in] verified Raw verification value.
     * @return Zero even for ignored writes, feature unsupported or invalid slot.
     */
    int32_t SetEsimCaVerifyResult(SimSlotId slot, bool verified);
    /** @brief Registers a fresh local step before submitting an already recognized STK binding command.
     * @param[in] original Local Card step and verified application at admission.
     * @param[in] command Owned bytes retained through actual execution.
     * @return Nonzero ticket on admission. Invalid or stopped calls return zero without posting.
     * A refused post also returns zero and settles the original request with POST_REJECTED.
     */
    uint64_t Submit(const SimEuiccOpenRef &original, std::string command);
    /** @brief Delivers the host work item exactly once, including after Stop.
     * @param[in] ticket Original ticket. Duplicate and unrelated wakeups are ignored.
     */
    void Run(uint64_t ticket);
    /** @brief Requests retirement only for the latest timer and after every accepted use has ended.
     * @param[in] ticket Ticket supplied to the host when arming the timer.
     */
    void CheckIdle(uint64_t ticket);
    /** @brief Refuses new uses while preserving all queued and executing responsibilities. */
    void Stop();
    /** @brief Checks the Card side of shutdown.
     * @return True after Stop, all completions and the final Close. Host frames and timers must also drain.
     */
    bool IsDrained() const;

private:
    struct Card {
        SimSessionRef simSession_;
        bool simVerified_ = false;
    };
    struct Work {
        SimEuiccOpenRef simOriginal_;
        std::string simCommand_;
        bool simReady_ = false;
    };
    bool IsCurrent(const SimSessionRef &session) const;
    SimCaOutcome Verify(const Work &work);
    void ProcessReady();
    const SimEsimRoutes simRoutes_;
    SimEsimCaPort &simPort_;
    // Protects session snapshots, tickets and transfer of the exclusive execution role. No host call holds it.
    mutable std::mutex simVerificationMutex_;
    std::map<SimSlotId, Card> simCards_;
    std::map<uint64_t, Work> simWork_;
    uint64_t simNewestTicket_ = 0;
    bool simStopped_ = false;
    bool simIdleDue_ = false;
    bool simProcessing_ = false;
    // Only the current processor touches this until relinquishing its role under the mutex.
    bool simLibraryReady_ = false;
};
} // namespace OHOS::Telephony::MultiSim
#endif // OHOS_TELEPHONY_MULTISIM_CARD_ESIM_PROFILE_EUICC_PROFILE_H
