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

#include "infrastructure/compatibility/events/account_callback_registry.h"

#include <algorithm>
#include <mutex>
#include <utility>
#include <vector>

namespace OHOS::Telephony::MultiSim {
/** @brief Registration records and activity counters guarded by the same admission mutex. */
struct SimAccountCallbackRegistryState {
    struct Record {
        uintptr_t simIdentity_;
        int32_t simToken_;
        std::shared_ptr<SimAccountChangeCallback> simCallback_;
        std::unique_ptr<SimAccountDeathRegistration> simDeath_;
        bool simPending_ {true};
    };
    using Records = std::vector<std::shared_ptr<Record>>;

    /** @brief Finds the reserved or published record for an identity with the mutex held. */
    Records::iterator Find(uintptr_t identity)
    {
        return std::find_if(simRecords_.begin(), simRecords_.end(),
            [identity](const auto &record) { return record->simIdentity_ == identity; });
    }

    /** @brief Counts a platform attachment, detachment or snapshot delivery until it leaves. */
    struct Activity {
        SimAccountCallbackRegistryState &simState_;
        ~Activity()
        {
            std::lock_guard<std::mutex> lock(simState_.simMutex_);
            --simState_.simActive_;
        }
    };

    std::mutex simMutex_;
    Records simRecords_; // Preserves published callback order across registrations and snapshot copies.
    unsigned simActive_ {0};
    bool simStopped_ {false};
};

SimAccountCallbackRegistry::SimAccountCallbackRegistry(SimAccountNotificationHost &host)
    : simHost_(host), simState_(std::make_shared<SimAccountCallbackRegistryState>())
{}

SimAccountCallbackRegistry::~SimAccountCallbackRegistry() = default;

SimAccountCallbackResult SimAccountCallbackRegistry::Register(
    int32_t token, const std::shared_ptr<SimAccountChangeCallback> &callback)
{
    using State = SimAccountCallbackRegistryState;
    const auto identity = callback ? callback->RemoteIdentity() : 0;
    auto &state = *simState_;
    std::shared_ptr<State::Record> record;
    std::unique_ptr<SimAccountDeathRegistration> death;
    {
        std::lock_guard<std::mutex> lock(state.simMutex_);
        if (state.simStopped_) {
            return SimAccountCallbackResult::Stopped;
        }
        if (!identity) {
            return SimAccountCallbackResult::ArgumentNull;
        }
        if (state.Find(identity) != state.simRecords_.end()) {
            return SimAccountCallbackResult::Success;
        }
        record = std::make_shared<State::Record>(State::Record {identity, token, callback, nullptr});
        // Only local allocation happens under the mutex. A failure leaves the identity available for retry.
        death = simHost_.AllocateDeathRegistration(*callback,
            [weakState = std::weak_ptr<State>(simState_), weakRecord = std::weak_ptr<State::Record>(record)] {
                auto owner = weakState.lock();
                if (!owner) {
                    return;
                }
                std::shared_ptr<State::Record> original;
                {
                    std::lock_guard<std::mutex> lock(owner->simMutex_);
                    if (owner->simStopped_) {
                        return;
                    }
                    original = weakRecord.lock();
                    if (!original) {
                        return;
                    }
                    const auto found = owner->Find(original->simIdentity_);
                    if (found == owner->simRecords_.end() || *found != original) {
                        return;
                    }
                    owner->simRecords_.erase(found);
                    ++owner->simActive_;
                }
                // Remote death can detach the original platform handle, so account for that work during drain.
                const State::Activity removal {*owner};
                original.reset();
            });
        if (!death) {
            return SimAccountCallbackResult::RecipientAllocationFailed;
        }
        state.simRecords_.push_back(record);
        ++state.simActive_;
    }
    // Binder can synchronously deliver death while attaching. Use the record's identity to fence later registrations.
    const State::Activity attachment {state};
    auto attached = std::move(death);
    attached->Attach();
    std::lock_guard<std::mutex> lock(state.simMutex_);
    if (state.simStopped_) {
        return SimAccountCallbackResult::Stopped;
    }
    const auto current = state.Find(identity);
    if (current != state.simRecords_.end() && *current == record) {
        record->simDeath_ = std::move(attached);
        record->simPending_ = false;
    }
    return SimAccountCallbackResult::Success;
}

SimAccountCallbackResult SimAccountCallbackRegistry::Unregister(
    const std::shared_ptr<SimAccountChangeCallback> &callback)
{
    const auto identity = callback ? callback->RemoteIdentity() : 0;
    using State = SimAccountCallbackRegistryState;
    auto &state = *simState_;
    std::shared_ptr<State::Record> retired;
    {
        std::lock_guard<std::mutex> lock(state.simMutex_);
        if (state.simStopped_) {
            return SimAccountCallbackResult::Stopped;
        }
        if (!identity) {
            return SimAccountCallbackResult::ArgumentNull;
        }
        const auto found = state.Find(identity);
        if (found == state.simRecords_.end() || (*found)->simPending_) {
            return SimAccountCallbackResult::MissingCallback;
        }
        retired = std::move(*found);
        state.simRecords_.erase(found);
        ++state.simActive_;
    }
    // Detaching the recipient may reenter the registry. Release it after dropping the mutex.
    const State::Activity detachment {state};
    retired.reset();
    return SimAccountCallbackResult::Success;
}

void SimAccountCallbackRegistry::NotifySimAccountChanged()
{
    auto &state = *simState_;
    std::vector<std::shared_ptr<SimAccountChangeCallback>> snapshot;
    {
        std::lock_guard<std::mutex> lock(state.simMutex_);
        if (state.simStopped_) {
            return;
        }
        for (const auto &record : state.simRecords_) {
            if (!record->simPending_) {
                snapshot.push_back(record->simCallback_);
            }
        }
        ++state.simActive_;
    }
    const SimAccountCallbackRegistryState::Activity delivery {state};
    // Reentrant unregister can change the next round without affecting this snapshot.
    for (const auto &callback : snapshot) {
        callback->OnSimAccountChanged();
    }
    simHost_.UpdateIccAccount();
    snapshot.clear();
}

bool SimAccountCallbackRegistry::StopAcceptingAndDrain()
{
    auto &state = *simState_;
    SimAccountCallbackRegistryState::Records retired;
    {
        std::lock_guard<std::mutex> lock(state.simMutex_);
        state.simStopped_ = true;
        retired.swap(state.simRecords_);
        ++state.simActive_;
    }
    // Destroy the platform handles outside the lock and count their release as work during concurrent Stop calls.
    {
        const SimAccountCallbackRegistryState::Activity detachment {state};
        retired.clear();
    }
    std::lock_guard<std::mutex> lock(state.simMutex_);
    return state.simActive_ == 0;
}
} // namespace OHOS::Telephony::MultiSim
