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
// TARGET ARCHITECTURE SKELETON / PROPOSED: 仅接入 testonly 骨架构建，尚未接入生产，未转移写权。
// Design: docs/SIM_Target_Architecture_Design_v1.2.md §9.3、§14.4、§15。
// 未定义的方法有意仅保留声明；不提供伪成功或可执行设备路径。

#ifndef OHOS_TELEPHONY_MULTISIM_COMPATIBILITY_OUTPUT_LEGACY_OUTPUT_ADAPTER_H
#define OHOS_TELEPHONY_MULTISIM_COMPATIBILITY_OUTPUT_LEGACY_OUTPUT_ADAPTER_H

#include <cstddef>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

#include "infrastructure/compatibility/api/legacy_boundary_ports.h"

namespace OHOS::Telephony { class MultiSimMonitor; }
namespace OHOS::Telephony::MultiSim {
/**
 * @brief Bridges legacy compatibility output to the original monitor and callback host.
 *
 * It holds borrowed host objects and no business cache. Output errors do not trigger Target business/device retries.
 */
class SimLegacyOutputAdapter final : public SimLegacyOutputPort {
public:
    /** @brief Borrows the original monitor and callback host for this adapter's lifetime. */
    SimLegacyOutputAdapter(MultiSimMonitor &monitor, SimCallbackHostPort &callbacks)
        : simMonitor_(monitor), simCallbacks_(callbacks) {}
    /** @brief Requests the original account-changed monitor notification. */
    void NotifyOriginalAccountChanged() override;
    /** @brief Transfers a show-number result through the original retained callback route. */
    void TransferOriginalShowNumberResult(SimCompletionId completion, int32_t legacyResult) override;
    /** @brief Delivers a legacy integer through the host's original route semantics. */
    void DeliverOriginalInt(const SimCompletionRoute &route, int32_t legacyResult) override;
private:
    MultiSimMonitor &simMonitor_;
    SimCallbackHostPort &simCallbacks_;
};

/**
 * @brief Classifies the six public notification outputs preserved from Legacy.
 *
 * The enumeration mirrors the six outputs emitted by
 * `SimStateHandle::ProcessIccCardState` in call/enqueue order. It gives the
 * compatibility layer a typed domain-event shape to preserve counts, payloads,
 * and ordering; it does not replace the Legacy RadioEvent integer mechanism nor
 * the Registry/CES/ObserverHandler transport.
 */
enum class SimPublicNotificationKind {
    CardTypeChanged, // RADIO_CARD_TYPE_CHANGE, enqueued before state dispatch.
    DedicatedState,  // READY/LOCKED/SIMLOCK dedicated observer, enqueued before the public event.
    SimStateEvent,   // COMMON_EVENT_SIM_STATE_CHANGED, published synchronously.
    StateChanged,    // RADIO_SIM_STATE_CHANGE, enqueued after the public event.
    IccidLoaded,     // RADIO_SIM_ICCID_LOADED, enqueued only when the ICCID is non-empty.
    RegistryUpdate,  // Registry UpdateSimState, last and synchronous.
};

/**
 * @brief Selects which dedicated state observer publishes a state change.
 */
enum class SimDedicatedStateKind { Ready, Locked, SimLock };

/**
 * @brief One ordered public notification with its slot and minimal payload.
 *
 * The dedicated-state discriminator is present only for
 * `SimPublicNotificationKind::DedicatedState`; other kinds carry no payload
 * beyond the slot, matching the Legacy per-kind payload rules.
 */
struct SimPublicNotification {
    SimPublicNotificationKind simKind_;
    SimSlotId simSlot_;
    std::optional<SimDedicatedStateKind> simDedicated_;
};

/**
 * @brief Sink that consumes one delivered public notification.
 */
class SimPublicNotificationSink {
public:
    virtual ~SimPublicNotificationSink() = default;
    /**
     * @brief Receives one public notification in call or enqueue order.
     * @param[in] notification Public notification to observe.
     */
    virtual void AcceptPublicNotification(const SimPublicNotification &notification) = 0;
};

/**
 * @brief FIFO queue that models the Legacy ObserverHandler enqueue path.
 *
 * Observer-based notifications are enqueued here the way
 * `ObserverHandler::NotifyObserver` hands them to `TelEventHandler::SendTelEvent`;
 * dispatch delivers them later in enqueue order. Synchronous public-event and
 * Registry outputs are not routed through this queue.
 */
class SimPublicNotificationQueue {
public:
    /** @brief Enqueues one observer-based notification for later delivery. */
    void Enqueue(SimPublicNotification notification) { simPending_.push_back(std::move(notification)); }
    /**
     * @brief Delivers the oldest enqueued notification to the sink.
     * @param[in] sink Consumer of the delivered notification.
     * @return True when a notification was delivered; false when the queue is empty.
     */
    bool DispatchNext(SimPublicNotificationSink &sink)
    {
        if (simPending_.empty()) { return false; }
        sink.AcceptPublicNotification(simPending_.front());
        simPending_.erase(simPending_.begin());
        return true;
    }
    /** @return True when at least one notification is still pending delivery. */
    bool HasPending() const { return !simPending_.empty(); }
    /** @return Number of notifications still pending delivery. */
    std::size_t PendingCount() const { return simPending_.size(); }
private:
    std::vector<SimPublicNotification> simPending_;
};

/**
 * @brief Facts that drive the six public notification outputs for one slot.
 *
 * `simDedicatedState_` and `simIccidPresent_` only apply when
 * `simStateChanged_` is true; they mirror the conditional branches inside
 * `SimStateEscape` and the ICCID-loaded observer.
 */
struct SimStateTransitionFacts {
    SimSlotId simSlot_;
    bool simCardTypeChanged_ {false};
    bool simStateChanged_ {false};
    std::optional<SimDedicatedStateKind> simDedicatedState_;
    bool simIccidPresent_ {false};
};

/**
 * @brief Emits the six public notifications in the characterized Legacy order.
 *
 * Card type change precedes state dispatch. Within a state change, the dedicated
 * observer is enqueued before the public event, then the general state observer,
 * the conditional ICCID-loaded observer, and finally the synchronous Registry
 * update. The enqueue/synchronous split matches the Legacy call sites without
 * introducing a new global event bus.
 */
class SimPublicNotificationTimeline {
public:
    /**
     * @brief Publishes the public notifications for one state transition.
     * @param[in] facts State-change facts for the slot.
     * @param[in] sink Consumer of the synchronous public-event and Registry outputs.
     */
    void PublishStateTransition(const SimStateTransitionFacts &facts, SimPublicNotificationSink &sink)
    {
        // Card type change precedes the state-dispatch block in ProcessIccCardState.
        if (facts.simCardTypeChanged_) {
            simQueue_.Enqueue({SimPublicNotificationKind::CardTypeChanged, facts.simSlot_, std::nullopt});
        }
        // The remaining outputs are published only when the card state actually changed.
        if (!facts.simStateChanged_) { return; }
        // The dedicated observer is enqueued before the public event inside SimStateEscape.
        if (facts.simDedicatedState_) {
            simQueue_.Enqueue({SimPublicNotificationKind::DedicatedState, facts.simSlot_, facts.simDedicatedState_});
        }
        // The public SIM state event is published synchronously.
        sink.AcceptPublicNotification({SimPublicNotificationKind::SimStateEvent, facts.simSlot_, std::nullopt});
        // The general state observer is enqueued after the public event.
        simQueue_.Enqueue({SimPublicNotificationKind::StateChanged, facts.simSlot_, std::nullopt});
        // The ICCID-loaded observer is enqueued only when an ICCID is present.
        if (facts.simIccidPresent_) {
            simQueue_.Enqueue({SimPublicNotificationKind::IccidLoaded, facts.simSlot_, std::nullopt});
        }
        // The Registry update is the final, synchronous output.
        sink.AcceptPublicNotification({SimPublicNotificationKind::RegistryUpdate, facts.simSlot_, std::nullopt});
    }
    /**
     * @brief Delivers the oldest enqueued observer-based notification.
     * @param[in] sink Consumer of the delivered notification.
     * @return True when a notification was delivered; false when the queue is empty.
     */
    bool DispatchNext(SimPublicNotificationSink &sink) { return simQueue_.DispatchNext(sink); }
    /** @return True when observer-based notifications are still pending delivery. */
    bool HasPending() const { return simQueue_.HasPending(); }
    /** @return Number of observer-based notifications still pending delivery. */
    std::size_t PendingCount() const { return simQueue_.PendingCount(); }
private:
    SimPublicNotificationQueue simQueue_;
};

/**
 * @brief Component-level account-callback outcome mirroring the Legacy codes.
 *
 * The values name the Legacy semantics without importing the Legacy error header:
 * Success maps to TELEPHONY_SUCCESS, ArgumentNull to TELEPHONY_ERR_ARGUMENT_NULL,
 * MissingCallback to TELEPHONY_ERROR for a missing unregister, and
 * DeathRecipientAllocationFailed to TELEPHONY_ERR_STRCPY_FAIL.
 */
enum class SimAccountCallbackResult {
    Success,
    ArgumentNull,
    MissingCallback,
    DeathRecipientAllocationFailed,
};

/**
 * @brief Account-changed callback contract with its deduplication identity.
 *
 * The product implementation wraps the real SimAccountCallback whose Binder
 * object supplies `AsObject().GetRefPtr()`; the Host test injects a fake whose
 * stable address plays the same deduplication role.
 */
class SimAccountCallbackPort {
public:
    virtual ~SimAccountCallbackPort() = default;
    /** @brief Invokes the original account-changed callback. */
    virtual void OnSimAccountChanged() = 0;
    /** @return Opaque identity used to deduplicate registrations by Binder object. */
    virtual const void *Identity() const = 0;
};

/**
 * @brief Host port for death-recipient allocation/attachment and account update.
 *
 * AllocateDeathRecipient mirrors `new (std::nothrow) SimAccountCallbackDeathRecipient`;
 * AttachDeathRecipient mirrors `IRemoteObject::AddDeathRecipient`; UpdateIccAccount
 * mirrors `TelephonyStateRegistryClient::UpdateIccAccount`.
 */
class SimAccountCallbackHostPort {
public:
    virtual ~SimAccountCallbackHostPort() = default;
    /**
     * @brief Allocates a death recipient for the callback.
     * @param[in] callback Callback the recipient will observe.
     * @return False when allocation fails (Legacy early-return path).
     */
    virtual bool AllocateDeathRecipient(const SimAccountCallbackPort &callback) = 0;
    /**
     * @brief Attaches the allocated recipient to the callback's Binder object.
     * @return False when AddDeathRecipient fails (Legacy logs and still registers).
     */
    virtual bool AttachDeathRecipient() = 0;
    /** @brief Publishes the account update to the Registry after all callbacks. */
    virtual void UpdateIccAccount() = 0;
};

/**
 * @brief Component-level account callback registry preserving Legacy semantics.
 *
 * Register rejects a null callback, deduplicates by callback identity, returns
 * early when the death recipient cannot be allocated, and still registers when
 * attachment fails (log-only). Unregister reports MissingCallback for an absent
 * record. Notify copies the record list under the lock, invokes each callback
 * outside the lock, then calls UpdateIccAccount. OnRemoteDied silently removes
 * the dead callback through the same unregister path.
 */
class SimAccountCallbackRegistry {
public:
    /**
     * @brief Registers one account callback with the Legacy dedup/death semantics.
     * @param[in] tokenId Original caller token retained with the record.
     * @param[in] callback Callback to register; null yields ArgumentNull.
     * @param[in,out] host Host that allocates/attaches the death recipient and updates the Registry.
     * @return The corresponding outcome, including duplicate registration (Success).
     */
    SimAccountCallbackResult Register(int32_t tokenId, const std::shared_ptr<SimAccountCallbackPort> &callback,
        SimAccountCallbackHostPort &host)
    {
        if (callback == nullptr) { return SimAccountCallbackResult::ArgumentNull; }
        std::lock_guard<std::mutex> guard(simMutex_);
        for (const auto &record : simRecords_) {
            if (record.simCallback_ && record.simCallback_->Identity() == callback->Identity()) {
                return SimAccountCallbackResult::Success;
            }
        }
        // Death-recipient allocation precedes registration; failure returns early.
        if (!host.AllocateDeathRecipient(*callback)) {
            return SimAccountCallbackResult::DeathRecipientAllocationFailed;
        }
        // AddDeathRecipient failure is log-only in Legacy; the record is still kept.
        if (!host.AttachDeathRecipient()) {
            // No business effect: the Legacy path logs and continues to register.
        }
        simRecords_.push_back(Record {tokenId, callback});
        return SimAccountCallbackResult::Success;
    }

    /**
     * @brief Removes one callback by identity, matching the Legacy erase-on-match.
     * @param[in] callback Callback to remove; null yields ArgumentNull.
     * @return Success after removing one record, MissingCallback when absent, ArgumentNull for null.
     */
    SimAccountCallbackResult Unregister(const std::shared_ptr<SimAccountCallbackPort> &callback)
    {
        if (callback == nullptr) { return SimAccountCallbackResult::ArgumentNull; }
        std::lock_guard<std::mutex> guard(simMutex_);
        for (auto record = simRecords_.begin(); record != simRecords_.end(); ++record) {
            if (record->simCallback_ && record->simCallback_->Identity() == callback->Identity()) {
                simRecords_.erase(record);
                return SimAccountCallbackResult::Success;
            }
        }
        return SimAccountCallbackResult::MissingCallback;
    }

    /**
     * @brief Notifies every registered callback, then updates the account Registry.
     * @param[in,out] host Host whose UpdateIccAccount runs after the last callback.
     * @note The record list is copied under the lock, so callbacks run outside the
     *       lock and a callback that unregisters another callback does not change
     *       this notification round.
     */
    void Notify(SimAccountCallbackHostPort &host)
    {
        std::vector<Record> snapshot;
        {
            std::lock_guard<std::mutex> guard(simMutex_);
            snapshot = simRecords_;
        }
        for (const auto &record : snapshot) {
            if (record.simCallback_) { record.simCallback_->OnSimAccountChanged(); }
        }
        host.UpdateIccAccount();
    }

    /**
     * @brief Silently removes a dead callback, mirroring DeathRecipient::OnRemoteDied.
     * @param[in] callback Callback whose remote object died.
     */
    void OnRemoteDied(const std::shared_ptr<SimAccountCallbackPort> &callback)
    {
        (void)Unregister(callback);
    }

    /** @return Number of currently registered callbacks (test observation). */
    std::size_t RecordCount() const
    {
        std::lock_guard<std::mutex> guard(simMutex_);
        return simRecords_.size();
    }

private:
    /** @brief One registered callback with its original caller token. */
    struct Record {
        int32_t simTokenId_;
        std::shared_ptr<SimAccountCallbackPort> simCallback_;
    };
    mutable std::mutex simMutex_;
    std::vector<Record> simRecords_;
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_COMPATIBILITY_OUTPUT_LEGACY_OUTPUT_ADAPTER_H
