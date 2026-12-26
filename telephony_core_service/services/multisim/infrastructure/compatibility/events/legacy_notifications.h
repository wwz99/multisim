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

#ifndef OHOS_TELEPHONY_MULTISIM_COMPATIBILITY_LEGACY_NOTIFICATIONS_H
#define OHOS_TELEPHONY_MULTISIM_COMPATIBILITY_LEGACY_NOTIFICATIONS_H

#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "infrastructure/assembly/slot_catalog.h"

namespace OHOS::Telephony::MultiSim {
/** @brief The original RadioEvent numbers supplied by the host, grouped by the Legacy route. */
struct SimLegacyNotificationEvents {
    int32_t simCardTypeChanged_;
    int32_t simStateChanged_;
    int32_t simReady_;
    int32_t simLocked_;
    int32_t simSimLock_;
    int32_t simIccidLoaded_;
    int32_t simAccountLoaded_;
    std::vector<int32_t> simRecordsEvents_;
    std::optional<std::pair<int32_t, int32_t>> simEsimSwitchRange_;
};

/** @brief Card Owner status projected to the original Registry and CES fields. */
struct SimLegacyCardStatusReport {
    SimSlotId simSlot_;
    int32_t simRawStatus_;
    int32_t simCardType_;
    int32_t simPublicState_;
    int32_t simLockReason_;
    int32_t simEventCode_;
    std::optional<int32_t> simDedicatedEvent_;
    bool simIccidPresent_;
};

/** @brief The original unobserved raw status and projected type for a newly initialized slot. */
struct SimLegacyInitialCardOutput {
    int32_t simRawStatus_;
    int32_t simCardType_;
};

/** @brief Receives a legacy event with the original code and integer argument. */
class SimLegacyEventObserver {
public:
    virtual ~SimLegacyEventObserver() = default;
    /** @brief Dispatches the queued legacy event to this observer. */
    virtual void OnLegacyEvent(int32_t what, int64_t parameter) = 0;
};

/** @brief Distinguishes Registry connection failures from other failed replies. */
enum class SimRegistryPublicationResult { Delivered, ConnectionFailed, Rejected };
enum class SimLegacyObserverChange { Register, Unregister };

/** @brief State-event envelope passed to the host as it was published by Legacy. */
struct SimLegacyStateBroadcast {
    std::string_view simAction_;
    int32_t simCode_;
    std::string_view simData_;
    bool simOrdered_;
    bool simSticky_;
};

/** @brief Delivers original Registry, CES and EXT effects using the host's platform permissions and transport. */
class SimLegacyNotificationHost {
public:
    virtual ~SimLegacyNotificationHost() = default;
    /**
     * @brief Sends the slot, card type, state and lock reason to Registry.
     * @param[in] report Latest output projection for that slot.
     * @return Platform update result, including whether a connection retry is eligible.
     */
    virtual SimRegistryPublicationResult UpdateSimState(const SimLegacyCardStatusReport &report) = 0;
    /**
     * @brief Publishes the supplied CES envelope with no extra publisher-specified receiver permissions.
     * @param[in] event Original action, state code, data and delivery policy, borrowed for this call.
     */
    virtual void PublishSimStateEvent(const SimLegacyStateBroadcast &event) = 0;
    /**
     * @brief Forwards the original eSIM-switch registration operation to EXT.
     * @param[in] change Registration or removal.
     * @param[in] slot Original eSIM slot passed to the extension.
     * @param[in] what Original eSIM-switch event number.
     * @param[in] observer Observer whose external registration is owned by EXT.
     */
    virtual void ChangeEsimSwitchObserver(SimLegacyObserverChange change, SimSlotId slot, int32_t what,
        const std::shared_ptr<SimLegacyEventObserver> &observer) = 0;
};

/**
 * @brief Preserves Legacy state output ordering, subscription replay and Registry retries.
 *
 * Remembers only the last reported output and the accepted output queue. Card and Account retain authority over
 * observations and reloads. The platform host and slot catalog must outlive admitted work.
 */
class SimLegacyNotifications final {
public:
    /**
     * @brief Initializes the notification adapter for the host's defined slot catalog.
     * @param[in] catalog Immutable slot catalog borrowed for the adapter lifetime.
     * @param[in] host Output host borrowed until all admitted operations drain.
     * @param[in] events Original RadioEvent numbers, retained by value.
     * @param[in] initial Legacy status and type before the first card observation.
     */
    SimLegacyNotifications(const SimSlotCatalog &catalog, SimLegacyNotificationHost &host,
        SimLegacyNotificationEvents events, SimLegacyInitialCardOutput initial);
    /** @brief Releases notification state after the caller has drained all admitted work. */
    ~SimLegacyNotifications();

    /**
     * @brief Delivers the ordered output effects of one card status report.
     * @param[in] report Owner-supplied current status, public projection and dedicated observer code.
     * @return True for an admitted report on a known slot, including an unchanged state.
     * @note Registry and CES writes serialize per slot. The host must not reenter state publication on that slot.
     */
    bool PublishStateTransition(const SimLegacyCardStatusReport &report);
    /**
     * @brief Registers an observer by event route and sends any currently available first frame.
     * @param[in] slot Slot supplying the first frame and per-slot events.
     * @param[in] what Original RadioEvent ID used to select a route.
     * @param[in] observer Receiver retained by the subscription. Null is refused.
     * @return True if the route, slot and observer were accepted.
     */
    bool RegisterObserver(SimSlotId slot, int32_t what, const std::shared_ptr<SimLegacyEventObserver> &observer);
    /**
     * @brief Removes an observer from future delivery on the original route.
     * @param[in] slot Original subscription slot for per-slot events. Ignored for global account-loaded removal.
     * @param[in] what Original RadioEvent ID.
     * @param[in] observer Receiver identity. Enqueued frames retain their copied receiver references.
     */
    void UnregisterObserver(SimSlotId slot, int32_t what, const std::shared_ptr<SimLegacyEventObserver> &observer);
    /**
     * @brief Enqueues a Records event and records its first-frame value when the Owner supplies one.
     * @param[in] slot Slot whose records have changed.
     * @param[in] what Original Records event number.
     * @param[in] parameter Original event payload.
     * @param[in] firstFrame Value to replay for future registrations, or no replay for this observation.
     */
    void ReportRecordsEvent(SimSlotId slot, int32_t what, int64_t parameter, std::optional<int64_t> firstFrame);
    /**
     * @brief Sets the Account Owner's loaded state and broadcasts the slot on a loaded observation.
     * @param[in] slot Account source slot.
     * @param[in] loaded Whether the Owner has loaded the account and offers an initial frame on registration.
     */
    void ReportAccountLoaded(SimSlotId slot, bool loaded);
    /**
     * @brief Coalesces a pending Registry reconnect replay while admission is open.
     * @return True when the replay is queued or already pending, false after closing admission.
     */
    bool QueueRegistryReconnect();
    /**
     * @brief Dispatches one accepted observer delivery or Registry replay, returning false when none remains.
     * @note The host invokes this from its serial notification dispatcher to preserve FIFO delivery.
     */
    bool DispatchNext();
    /** @brief Seals admission, discards pending work and returns true after all admitted calls have drained. */
    bool StopAcceptingAndDrain();

private:
    /** @brief The most recent output projection and its retry marker for one serialized slot. */
    struct SlotPublication {
        std::mutex simMutex_;
        std::optional<SimLegacyCardStatusReport> simReport_;
        bool simRegistryRetry_ {false};
    };
    /** @brief Counts an admitted operation so reentrant Stop can observe its drain state. */
    struct Activity {
        /** @brief Attempts admission and retains an activity count when accepted. */
        explicit Activity(SimLegacyNotifications &owner);
        /** @brief Releases an admitted operation's activity count. */
        ~Activity();
        SimLegacyNotifications &simOwner_;
        bool simAdmitted_ {false};
    };
    struct Delivery {
        std::shared_ptr<SimLegacyEventObserver> simObserver_;
        int32_t simWhat_;
        int64_t simParameter_;
    };
    // A queue item without an observer refreshes Registry from the latest output projections.
    using QueueItem = std::variant<Delivery, std::monostate>;
    using Route = std::pair<int32_t, std::optional<SimSlotId>>;

    /** @brief Returns whether the original event belongs to the EXT eSIM-switch range. */
    bool IsEsimSwitchEvent(int32_t what) const;
    /** @brief Resolves a supported event to its per-slot or global registration key. */
    std::optional<Route> FindRoute(SimSlotId slot, int32_t what) const;
    /** @brief Queues one event for the current registration snapshot with the queue mutex held. */
    void Enqueue(const Route &route, int64_t parameter);
    /** @brief Sends or retries the latest Registry projection while the slot's publication mutex is held. */
    void UpdateRegistry(SlotPublication &slot);
    /** @brief Applies the current Registry projection for each observed slot on reconnect. */
    void ReplayRegistry();

    const SimSlotCatalog &simCatalog_;
    SimLegacyNotificationHost &simHost_;
    const SimLegacyNotificationEvents simEvents_;
    const SimLegacyInitialCardOutput simInitial_;
    // This map is populated once. Each publication owns the serialization lock for its slot.
    std::map<SimSlotId, std::unique_ptr<SlotPublication>> simSlots_;
    std::mutex simMutex_; // Guards registration, first frames, queue items and admission state.
    std::map<Route, std::vector<std::shared_ptr<SimLegacyEventObserver>>> simObservers_;
    std::map<std::pair<SimSlotId, int32_t>, int64_t> simFirstFrames_;
    std::vector<QueueItem> simQueue_;
    unsigned simActive_ {0};
    bool simReconnectQueued_ {false};
    bool simStopped_ {false};
};
} // namespace OHOS::Telephony::MultiSim
#endif
