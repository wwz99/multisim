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

#ifndef OHOS_TELEPHONY_MULTISIM_SERVICE_EVENTS_H
#define OHOS_TELEPHONY_MULTISIM_SERVICE_EVENTS_H

#include <array>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "account/account_store.h"
#include "infrastructure/compatibility/events/legacy_diagnostics.h"

namespace OHOS::Telephony::MultiSim {
/** @brief Platform transitions after the system ability manager has matched the listener. */
enum class SimServiceChange { CES_ADDED, CES_REMOVED, REGISTRY_ADDED, REGISTRY_REMOVED };
/** @brief Trusted Hub permission check on the publisher of DATA_SHARE_READY. */
enum class SimReadyPublisher { DENIED, SYSTEM };
/** @brief Host operations in issue order. Registry replay goes through SimLegacyNotifications. */
enum class SimServiceAction {
    WATCH_CES, WATCH_REGISTRY, CHECK_OPC_VERSION, SUBSCRIBE_READY, SUBSCRIBE_SWITCH, SCHEDULE_OPKEY_CHECK,
    UNSUBSCRIBE_READY, UNSUBSCRIBE_SWITCH, UNWATCH_CES, UNWATCH_REGISTRY, REPLAY_REGISTRY,
    CHECK_DATA_SHARE_ERROR, CANCEL_REGISTRATION_RETRY, REGISTER_NOTIFICATIONS, CHECK_REBOOT_PRESENCE,
    RESET_OPKEY, RETRY_REGISTRATION, CANCEL_OPKEY_CHECK, UPDATE_ALL_OPKEY_CONFIGS, RECORD_DATA_SHARE_RESET
};
using SimServiceActions = std::vector<SimServiceAction>;

/** @brief Identity of a delayed registration within one Monitor lifetime. Zero schedules nothing. */
struct SimRegistrationRetry {
    uint64_t simSequence_ = 0;
};

/** @brief Bind the source at dispatch to the Account Owner's original view, attempt and runtime. */
struct SimUserReadTicket {
    SimAccountLoadRequest simRequest_;
    uint64_t simUserGeneration_;
};

enum class SimNormalUserChange { UNCHANGED, CHANGED };
enum class SimProviderTable { SIM, OPKEY };
/** @brief Only helper creation addresses the fixed service user. Queries use the business table. */
struct SimProviderRoute {
    std::string_view simCreateUri_;
    std::string_view simQueryUri_;
    int32_t simWaitSeconds_;
};

enum class SimConfigEvent { RECORDS_LOADED, OPKEY_LOADED, CONFIG_UPDATE };
enum class SimConfigLoad { NONE, LOADED, UPDATE };
enum class SimConfigRoute { LOADER, CACHE };

/** @brief Facts sampled by a live file Owner during UPDATE_ALL_OPKEY_CONFIGS, before tracker dispatch. */
struct SimFileResetInput {
    SimSlotId simSlot_;
    bool simObserverAvailable_;
    bool simOpKeyLoaded_;
    bool simRecordsLoaded_;
    bool simBlocked_;
};

/**
 * @brief Notify the existing observers or finish the reset locally on the supplied slot.
 *
 * For a local reset, write the update parameter first (false is an explicit write), then release
 * the block if requested and reset the DataShare error. No cache invalidation or load occurs here.
 */
struct SimFileResetEffects {
    bool simNotifyTracker_ = false;
    std::optional<bool> simWriteUpdate_ {};
    bool simClearBlock_ = false;
    bool simResetDataShareError_ = false;
};

/** @brief Owned pair passed to the file manager together. Two empty fields clear the previous match. */
struct SimOperatorMatch {
    std::string simKey_;
    std::string simName_;
};
/** @brief Slot-local parameter observations. The Owner supplies the live flags at event delivery. */
struct SimConfigInput {
    SimSlotId simTrackerSlot_;
    SimSlotId simEventSlot_;
    SimConfigEvent simEvent_;
    bool simBlocked_;
    bool simUpdatePending_;
    // A decoded three-field OpKey event contains both strings, even if one is empty.
    SimOperatorMatch simMatch_ {};
    bool simCardPresent_ = false;
    bool simCacheAvailable_ = true;
    bool simLoaderAvailable_ = true;
};
/**
 * @brief Instructions for the original file and configuration Owners on the validated slot.
 *
 * Apply the optional pair to a live file manager even when no load follows. Clear a block before
 * dispatch and clear the update parameter only after the selected loader or cache was invoked.
 */
struct SimConfigEffects {
    SimConfigLoad simLoad_ = SimConfigLoad::NONE;
    bool simClearBlockBeforeLoad_ = false;
    bool simClearUpdateAfterLoad_ = false;
    bool simResetCacheAndError_ = false;
    SimConfigRoute simRoute_ = SimConfigRoute::LOADER;
    std::optional<SimOperatorMatch> simWriteMatch_ {};
};

/**
 * @brief Projects one Monitor lifetime to ordered host actions, without writing card or account state.
 *
 * The mutex protects only admission and compatibility history. The host owns queued work and executes
 * effects in event order outside the lock. It serializes user changes with Account result delivery.
 * Provider I/O is outside that delivery domain and may complete in either order.
 */
class SimServiceEvents final {
public:
    /** @brief Starts with no live system subscriptions or accepted user. */
    SimServiceEvents() = default;
    SimServiceEvents(const SimServiceEvents &) = delete;
    SimServiceEvents &operator=(const SimServiceEvents &) = delete;

    /**
     * @brief Request boot registration, the two system listeners and the initial OPC version check once.
     * @return Ordered requests, empty after initialization or Stop.
     */
    SimServiceActions Init();
    /**
     * @brief Translate an SA callback while its listener is installed.
     * @param[in] change Platform transition delivered to this Monitor.
     * @return Subscription or replay requests. CES removal also retires both SA listeners.
     */
    SimServiceActions OnAbility(SimServiceChange change);
    /**
     * @brief Admit the trusted data-ready event independently of whether a user is known.
     * @param[in] userId Active user sampled at callback time, or -1 when unavailable.
     * @param[in] publisher Permission verdict from the trusted event hub.
     * @return Empty if denied or stopped. A trusted ready skips rechecks only when both the current
     *     and previous user IDs are -1. Otherwise it returns the rechecks in Legacy order.
     */
    SimServiceActions OnDataShareReady(int32_t userId, SimReadyPublisher publisher);
    /**
     * @brief Advance the read source and separately evaluate rechecks and user-record rotation.
     * @param[in] userId Supplied user, including the Legacy zero and negative sentinels.
     * @param[in] normalChange Explicit normal-user reset eligibility, separate from a radio record clear.
     * @return Rechecks followed by an optional OpKey reset, independent of Provider completion.
     */
    SimServiceActions OnUserSwitched(int32_t userId, SimNormalUserChange normalChange = SimNormalUserChange::UNCHANGED);
    /** @brief Clear remembered non-primary users on the radio state event, preserving the ring cursor. */
    void ClearUserRecords();
    /**
     * @brief Consume the result of the sole outstanding registration attempt.
     * @param[in] succeeded True once the Owner has completed boot cleanup.
     * @param[out] retry New timer identity on a retry request, otherwise cleared.
     * @return A one-second retry on failure while budget remains, empty otherwise.
     * @pre The host runs registration and its result synchronously in the event domain.
     */
    SimServiceActions FinishRegistration(bool succeeded, SimRegistrationRetry &retry);
    /**
     * @brief Run one pending delayed retry, without replenishing its budget.
     * @param[in] retry Original ticket captured when scheduling the one-second timer.
     * @return Registration request, empty if replaced, cancelled, consumed or stopped.
     * @pre Timer delivery and cancellation share the host's ordered registration domain.
     */
    SimServiceActions OnRegistrationRetry(SimRegistrationRetry retry);
    /**
     * @brief Deliver the single three-minute check scheduled with the ready subscription.
     * @return Cancellation and rechecks even before ready, empty after reset, consumption or Stop.
     * @pre The scheduler binds the timer to this instance and drains it before releasing the Monitor.
     */
    SimServiceActions OnDelayedOpKeyCheck();
    /**
     * @brief Dispatch a queued RESET_OPKEY from a user switch or the OPC version check.
     * @return Cancel the pending check, update live files and then record the monitor stage, unless stopped.
     * @note For each live file the host calls OnFileReset before delivering any tracker notification.
     */
    SimServiceActions OnOpKeyReset();
    /**
     * @brief Resolve a file reset before either the file or the tracker applies its effects.
     * @param[in] input Live file flags and block parameter sampled in the ordered reset dispatch.
     * @param[in] statistics Borrowed catalog membership for this Monitor. No tracker stage is recorded.
     * @return Notify for either loaded flag, otherwise write parameters and clear the error locally.
     *     A missing observer list, foreign slot or stopped Monitor yields no instructions.
     */
    SimFileResetEffects OnFileReset(const SimFileResetInput &input, const SimMatchStatistics &statistics);
    /**
     * @brief Stamp an Account request before the Provider reads either view.
     * @param[in] request Owner-issued Store ticket copied into the source stamp.
     * @return A ticket for this source, absent after Stop or for a rejected Owner request.
     */
    std::optional<SimUserReadTicket> BeginRead(const SimAccountLoadRequest &request) const;
    /**
     * @brief Suppress stale rows before handing the result back to Account for ticket consumption.
     * @param[in] ticket Original source stamp from this Monitor lifetime.
     * @param[in,out] result Provider reply. A stale reply becomes incomplete without changing its return code.
     * @pre Call immediately before AcceptAccountReload in the same serialized delivery as user changes.
     * @note Account still checks view, attempt, image, membership and roles.
     */
    void FilterRead(const SimUserReadTicket &ticket, SimAccountLoadResult &result) const;
    /**
     * @brief Seal ingress, leaving the host responsible for draining previously issued work.
     * @return Outstanding unsubscribe operations once, then an empty list.
     */
    SimServiceActions Stop();
    /**
     * @brief Select distinct connection and table addresses.
     * @param[in] table Requested Provider table.
     * @param[in] waitSeconds Creator wait in seconds, defaulting to the SIM helper's two seconds.
     * @return Addresses with static storage and the original wait.
     */
    static SimProviderRoute ProviderRoute(SimProviderTable table, int32_t waitSeconds = 2);
    /**
     * @brief Record a null Creator result after SA and token resolution.
     * @param[in] table Failed helper. Only OpKey failures set the sticky reload indication.
     */
    void OnCreatorFailure(SimProviderTable table);
    /**
     * @brief Read the sticky OpKey indication.
     * @return True after an OpKey Creator failure until an unloaded file reset or a tracker update clears it.
     */
    bool HasProviderError() const;
    /**
     * @brief Evaluate the Monitor recovery check using facts supplied by the configuration Owner.
     * @param[in] blocked Whether any slot has the operator configuration block parameter set.
     * @param[in] missingReadyKey Whether a ready or loaded card lacks its operator key.
     * @return True when the caller must run the OPC check with forced OpKey reset.
     */
    bool NeedsOpKeyRecovery(bool blocked, bool missingReadyKey) const;
    /**
     * @brief Project tracker dispatch and parameter side effects before calling the configuration Owner.
     * @param[in] input Borrowed slot and parameter snapshot for a decoded event.
     * @param[in,out] statistics Diagnostic writer for the same catalog, borrowed only for this call.
     * @return Loader mode and ordered clears, empty for a foreign slot or sealed Monitor.
     */
    SimConfigEffects OnConfigEvent(const SimConfigInput &input, SimMatchStatistics &statistics);

private:
    SimServiceActions Unsubscribe();
    void AppendRechecks(SimServiceActions &actions);
    bool RememberUser(int32_t userId);

    // No external callback executes under this mutex. Stop is terminal for this object graph.
    mutable std::mutex simEventMutex_;
    bool simStopped_ = false;
    bool simInitialized_ = false;
    bool simWatching_ = false;
    bool simSubscribed_ = false;
    bool simReady_ = false;
    bool simProviderError_ = false;
    // CES removal also retires its own ability listener, so this lifetime schedules at most one check.
    bool simOpKeyCheckPending_ = false;
    bool simRetryPending_ = false;
    uint64_t simRetrySequence_ = 0;
    bool simRegistered_ = false;
    bool simRegistering_ = false;
    int32_t simRetriesLeft_ = 0;
    int32_t simLastUser_ = -1;
    // A zero-filled two-entry history is the Monitor's eviction policy, unrelated to slot capacity.
    std::array<int32_t, 2> simUsers_ {};
    size_t simNextUser_ = 1;
    uint64_t simUserGeneration_ = 0;
};
} // namespace OHOS::Telephony::MultiSim
#endif
