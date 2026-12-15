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

#ifndef OHOS_TELEPHONY_MULTISIM_COMPATIBILITY_API_LEGACY_BOUNDARY_PORTS_H
#define OHOS_TELEPHONY_MULTISIM_COMPATIBILITY_API_LEGACY_BOUNDARY_PORTS_H

#include "account/number/number_query_host_port.h"
#include "card/security/pin_requests.h"
#include <functional>

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Opaque caller token retained by the original Core ingress before asynchronous dispatch.
 *
 * Core keeps the real caller context behind the token. A worker thread must not read the calling identity again: there
 * it is the service's own identity, not the caller's.
 */
struct SimLegacyCallerRef { uint64_t simToken_; };
/** @brief Opaque original callback token resolved only by the Core host. */
struct SimLegacyCallbackRef { uint64_t simToken_; };
/** @brief Records legacy entry admission and the corresponding original error result. */
struct SimEntryCheck {
    bool simAccepted_;
    int32_t simLegacyResult_;
};
/** @brief Identifies the original synchronous call form whose waiter the host must retain. */
enum class SimLegacySynchronousCall { PrimarySwitch, SimActivation };
/** @brief Entry checks and queueing that the Core host performs for show-number writes; not a public InnerKit API. */
class SimLegacyIngressPort {
public:
    virtual ~SimLegacyIngressPort() = default;
    /**
     * @brief Applies the legacy show-number entry checks at the original ingress boundary.
     * @return Admission and legacy result captured in the original order.
     */
    virtual SimEntryCheck CheckSetShowNumberEntry(SimLegacyCallerRef caller, SimSlotId slot,
        SimLegacyCallbackRef callback) = 0;
    /** @brief Queues the accepted show-number command on the original host execution domain. */
    virtual void QueueSetShowNumberTask(const SimSetShowNumberCommand &command) = 0;
};
/** @brief Failure categories of the legacy synchronous entries; the host maps each one to its original error code. */
enum class SimLegacyPrimaryError {
    Unavailable, NonSystemCaller, PermissionDenied, InvalidSlot, NoCard, Failed,
    InactiveCard, DatabaseWriteFailed, BroadcastFailed, InvalidArgument, HistoricalMissing
};
/** @brief Permission checks, error codes and account notification that Core provides to the legacy entries. */
class SimLegacyPrimaryHostPort {
public:
    virtual ~SimLegacyPrimaryHostPort() = default;
    /** @return True when the retained caller identity is a system caller. */
    virtual bool IsSystemCaller(SimLegacyCallerRef caller) = 0;
    /** @return True when the retained caller may modify telephony state. */
    virtual bool CanSetTelephonyState(SimLegacyCallerRef caller) = 0;
    /** @return True when the retained caller may read telephony state; default host policy denies it. */
    virtual bool CanGetTelephonyState(SimLegacyCallerRef) { return false; }
    /** @return True when the legacy Primary API supports the supplied slot. */
    virtual bool SupportsPrimarySlot(SimSlotId slot) = 0;
    /** @return Original platform error code corresponding to the legacy failure category. */
    virtual int32_t PrimaryError(SimLegacyPrimaryError error) const = 0;
    /** @brief Publishes the original account-changed notification without changing business state. */
    virtual void NotifyOriginalAccountChanged() = 0;
};
/** @brief Blocks a synchronous caller on its completion cell; the host owns the clock but no result or request. */
class SimLegacyPrimaryWaitPort {
public:
    virtual ~SimLegacyPrimaryWaitPort() = default;
    /**
     * @brief Waits for the original completion cell under the host's original clock and thread policy.
     * @param[in] waiter Synchronous waiter retained before operation submission.
     * @param[in] budgetMilliseconds Original deadline budget, or no value for an unbounded reconciliation wait.
     * @param[in] ready Predicate that observes the one-time completion cell.
     * @return True when completion became ready before the applicable deadline.
     * @warning A false budgeted wait means the deadline elapsed; it does not prove the operation was not applied.
     */
    virtual bool AwaitPrimaryResult(SimSynchronousWaitRef waiter, std::optional<uint64_t> budgetMilliseconds,
        const std::function<bool()> &ready) = 0;
    /** @brief Wakes a host waiter after its completion cell becomes ready. */
    virtual void NotifyPrimaryResult(SimSynchronousWaitRef waiter) = 0;
};
/**
 * @brief Host-owned adapter for retaining and delivering original legacy callbacks and waits.
 *
 * Retain the callback or waiter before submitting the request, because completion may arrive before the wait starts.
 * The host keeps each method's original wait budget and thread, and never blocks an Owner's commit domain. A result
 * that arrives after a timeout or the caller's death only settles the request; it is not delivered a second time.
 */
class SimCallbackHostPort {
public:
    virtual ~SimCallbackHostPort() = default;
    /** @return Stable completion identity for the retained callback, as long as the host honors the callback token. */
    virtual SimCompletionId RetainCallback(SimLegacyCallbackRef callback) = 0;
    /** @brief Delivers an original integer result to a retained callback identity. */
    virtual void TransferOriginalIntResult(SimCompletionId completion, int32_t legacyResult) = 0;
    /** @brief Retains a waiter for the original synchronous call before dispatch. */
    virtual SimSynchronousWaitRef RetainSynchronousWaiter(SimLegacySynchronousCall call) = 0;
    /** @return Original integer result stored for the retained synchronous waiter. */
    virtual int32_t AwaitOriginalIntResult(SimSynchronousWaitRef waiter) = 0;
    /** @brief Delivers an integer through an original callback, synchronous, or internal route. */
    virtual void DeliverOriginalInt(const SimCompletionRoute &route, int32_t legacyResult) = 0;
};
/** @brief Sends results and notifications in the original legacy format; holds no account or role state. */
class SimLegacyOutputPort {
public:
    virtual ~SimLegacyOutputPort() = default;
    /** @brief Publishes the original account-changed notification. */
    virtual void NotifyOriginalAccountChanged() = 0;
    /** @brief Publishes the original IMSI-loaded notification for the completed session. */
    virtual void NotifyOriginalImsiLoaded(const SimSessionRef &) {}
    /** @brief Transfers the original show-number result to its retained callback. */
    virtual void TransferOriginalShowNumberResult(SimCompletionId completion, int32_t legacyResult) = 0;
    /** @brief Delivers an original integer through the supplied compatibility route. */
    virtual void DeliverOriginalInt(const SimCompletionRoute &route, int32_t legacyResult) = 0;
};
/** @brief Legacy PIN failure categories interpreted by the host. */
enum class SimLegacyPinError { Unavailable, RilFailure, WaitExpired, NoCard };
/** @brief Host contract for PIN callbacks, scheduling, credentials, and state notifications. */
class SimLegacyPinHostPort {
public:
    virtual ~SimLegacyPinHostPort() = default;
    /** @return Retained callback identity, or no value when the original callback cannot be retained. */
    virtual std::optional<SimCompletionId> RetainPinCallback(SimLegacyCallbackRef callback) = 0;
    /** @brief Releases a retained PIN callback when task admission fails. */
    virtual void ReleasePinCallback(SimCompletionId callback) = 0;
    /**
     * @brief Posts one accepted PIN task to the installed host queue.
     * @param[in] task Execution closure owned by the queue after successful admission.
     * @return True when the host accepted the task; a rejected closure remains the caller's responsibility.
     */
    virtual bool PostPinTask(std::function<void()> task) = 0;
    /** @return Legacy result corresponding to the PIN failure category. */
    virtual int32_t PinError(SimLegacyPinError error) const = 0;
    /** @brief Transfers the original PIN/PUK result and remaining-attempt data. */
    virtual void TransferOriginalPinResult(SimCompletionId callback, int32_t status,
        std::optional<int32_t> unlockResult, int32_t remaining) = 0;
    /**
     * @brief Caches a successfully used PIN/PUK credential under the original host policy.
     * @note The compatibility layer does not reinterpret or persist the credential.
     */
    virtual void CacheSuccessfulPinCredential(
        const SimSessionRef &session, SimPinCredentialKind kind, const std::u16string &credential) = 0;
    /** @brief Publishes the legacy PIN state change for a session. */
    virtual void NotifyPinStateChanged(const SimSessionRef &session) = 0;
};
/** @brief Host contract for original number callback retention, queueing, and read delivery. */
class SimLegacyNumberHostPort : public SimNumberQueryHostPort, public SimLegacyOutputPort {
public:
    /** @return Retained number callback identity, or no value when retention fails. */
    virtual std::optional<SimCompletionId> RetainNumberCallback(SimLegacyCallbackRef callback) = 0;
    /** @brief Releases a callback retained for a task that the host rejected. */
    virtual void ReleaseNumberCallback(SimCompletionId completion) = 0;
    /**
     * @brief Posts one accepted task to the number host queue.
     * @param[in] task Closure transferred to the host only after confirmed queue admission.
     * @return True when accepted; accepted tasks execute asynchronously exactly once.
     */
    virtual bool PostNumberTask(std::function<void()> task) = 0;
    /** @brief Transfers the original show-number read result to the retained callback. */
    virtual void TransferOriginalNumberRead(SimCompletionId completion, const SimShowNumberRead &result) = 0;
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_COMPATIBILITY_API_LEGACY_BOUNDARY_PORTS_H
