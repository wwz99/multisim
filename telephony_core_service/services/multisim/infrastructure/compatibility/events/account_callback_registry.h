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

#ifndef OHOS_TELEPHONY_MULTISIM_COMPATIBILITY_ACCOUNT_CALLBACK_REGISTRY_H
#define OHOS_TELEPHONY_MULTISIM_COMPATIBILITY_ACCOUNT_CALLBACK_REGISTRY_H

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>

namespace OHOS::Telephony::MultiSim {
/** @brief Outcome mapped to the original integer codes at the host boundary. */
enum class SimAccountCallbackResult { Success, ArgumentNull, MissingCallback, RecipientAllocationFailed, Stopped };

/** @brief Host callback and the stable remote-object identity shared by wrappers for that callback. */
class SimAccountChangeCallback {
public:
    virtual ~SimAccountChangeCallback() = default;
    /** @return Nonzero remote-object identity valid while this callback is retained. */
    virtual uintptr_t RemoteIdentity() const = 0;
    /** @brief Invokes the original account-change callback. */
    virtual void OnSimAccountChanged() = 0;
};

/** @brief Owns one platform death registration and detaches it on destruction. */
class SimAccountDeathRegistration {
public:
    virtual ~SimAccountDeathRegistration() = default;
    /** @brief Attaches the allocated receiver. Platform rejection leaves the account callback registered. */
    virtual void Attach() = 0;
};

/** @brief Platform operations surrounding account notifications and remote death. */
class SimAccountNotificationHost {
public:
    virtual ~SimAccountNotificationHost() = default;
    /**
     * @brief Allocates a remote-death listener without calling the platform or delivering any callbacks.
     * @param[in] callback Stable callback whose remote object is being tracked.
     * @param[in] onDeath Handler for this specific registration, safe to call synchronously.
     * @return An allocated registration, or null on allocation failure.
     */
    virtual std::unique_ptr<SimAccountDeathRegistration> AllocateDeathRegistration(
        const SimAccountChangeCallback &callback, std::function<void()> onDeath) = 0;
    /** @brief Updates the Registry after all callbacks in the notification snapshot. */
    virtual void UpdateIccAccount() = 0;
};

struct SimAccountCallbackRegistryState;

/**
 * @brief Owns callback registrations, death subscriptions and notification admission for one monitor.
 * @note Account state and Binder transport remain with the Account Owner and platform host.
 */
class SimAccountCallbackRegistry final {
public:
    /** @brief Borrows a notification host that must outlive the registry and its admitted operations. */
    explicit SimAccountCallbackRegistry(SimAccountNotificationHost &host);
    /** @brief Releases the registry and its remaining death registrations after the caller has drained it. */
    ~SimAccountCallbackRegistry();
    SimAccountCallbackRegistry(const SimAccountCallbackRegistry &) = delete;
    SimAccountCallbackRegistry &operator=(const SimAccountCallbackRegistry &) = delete;
    SimAccountCallbackRegistry(SimAccountCallbackRegistry &&) = delete;
    SimAccountCallbackRegistry &operator=(SimAccountCallbackRegistry &&) = delete;

    /**
     * @brief Registers a callback once by its Binder identity.
     * @param[in] token Original caller token saved with this registration.
     * @param[in] callback Retained callback, or null for an argument error.
     * @return Success also covers duplicates and binder attachment failures; allocation failure leaves no record.
     */
    SimAccountCallbackResult Register(int32_t token, const std::shared_ptr<SimAccountChangeCallback> &callback);
    /**
     * @brief Removes a published callback by its Binder identity.
     * @param[in] callback Identity to remove, or null for an argument error.
     * @return Success if removed, MissingCallback if absent, or Stopped after admission closes.
     */
    SimAccountCallbackResult Unregister(const std::shared_ptr<SimAccountChangeCallback> &callback);
    /** @brief Delivers a stable snapshot of callbacks, then updates the Registry. */
    void NotifySimAccountChanged();
    /**
     * @brief Closes admission, detaches registrations and checks whether admitted calls have drained.
     * @return True after all admitted registration and delivery work has left, otherwise retry after it completes.
     * @note Safe to call from a callback because it does not wait for the callback to leave.
     */
    bool StopAcceptingAndDrain();

private:
    SimAccountNotificationHost &simHost_;
    // Late remote-death handlers hold only a weak reference to the registration state.
    const std::shared_ptr<SimAccountCallbackRegistryState> simState_;
};
} // namespace OHOS::Telephony::MultiSim
#endif
