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

#include "infrastructure/compatibility/events/service_events.h"

#include <algorithm>

namespace OHOS::Telephony::MultiSim {
SimServiceActions SimServiceEvents::Init()
{
    std::lock_guard<std::mutex> lock(simEventMutex_);
    if (simStopped_ || simInitialized_) {
        return {};
    }
    simInitialized_ = true;
    simWatching_ = true;
    SimServiceActions actions;
    if (!simRegistered_ && !simRegistering_ && !simRetryPending_) {
        simRetriesLeft_ = 3;
        simRegistering_ = true;
        actions.push_back(SimServiceAction::REGISTER_NOTIFICATIONS);
    }
    actions.push_back(SimServiceAction::WATCH_CES);
    actions.push_back(SimServiceAction::WATCH_REGISTRY);
    actions.push_back(SimServiceAction::CHECK_OPC_VERSION);
    return actions;
}

/**
 * @brief Retire common events before removing both ability listeners under the event mutex.
 * @return Only the subscriptions this instance still holds.
 */
SimServiceActions SimServiceEvents::Unsubscribe()
{
    SimServiceActions actions;
    if (simSubscribed_) {
        actions = {SimServiceAction::UNSUBSCRIBE_READY, SimServiceAction::UNSUBSCRIBE_SWITCH};
        simSubscribed_ = false;
    }
    if (simWatching_) {
        actions.push_back(SimServiceAction::UNWATCH_CES);
        actions.push_back(SimServiceAction::UNWATCH_REGISTRY);
        simWatching_ = false;
    }
    return actions;
}

SimServiceActions SimServiceEvents::OnAbility(SimServiceChange change)
{
    std::lock_guard<std::mutex> lock(simEventMutex_);
    if (!simWatching_) {
        return {};
    }
    switch (change) {
        case SimServiceChange::CES_ADDED:
            if (simSubscribed_) {
                return {};
            }
            simSubscribed_ = true;
            simOpKeyCheckPending_ = true;
            return {SimServiceAction::SUBSCRIBE_READY, SimServiceAction::SCHEDULE_OPKEY_CHECK,
                SimServiceAction::SUBSCRIBE_SWITCH};
        case SimServiceChange::CES_REMOVED:
            return Unsubscribe();
        case SimServiceChange::REGISTRY_ADDED:
            return {SimServiceAction::REPLAY_REGISTRY};
        case SimServiceChange::REGISTRY_REMOVED:
            return {};
    }
    return {};
}

/**
 * @brief Replace the queued boot retry before requesting an immediate registration under the event mutex.
 * @param[in,out] actions Ordered requests for this callback. Completed cleanup is never repeated.
 */
void SimServiceEvents::AppendRechecks(SimServiceActions &actions)
{
    actions.push_back(SimServiceAction::CHECK_DATA_SHARE_ERROR);
    actions.push_back(SimServiceAction::CANCEL_REGISTRATION_RETRY);
    simRetryPending_ = false;
    simRetriesLeft_ = 3;
    if (!simRegistered_ && !simRegistering_) {
        actions.push_back(SimServiceAction::REGISTER_NOTIFICATIONS);
        simRegistering_ = true;
    }
}

SimServiceActions SimServiceEvents::FinishRegistration(bool succeeded, SimRegistrationRetry &retry)
{
    retry = {};
    std::lock_guard<std::mutex> lock(simEventMutex_);
    if (!simRegistering_ || simStopped_) {
        return {};
    }
    simRegistered_ = succeeded;
    simRegistering_ = false;
    if (!succeeded && simRetriesLeft_ > 0) {
        simRetryPending_ = true;
        retry.simSequence_ = ++simRetrySequence_;
        --simRetriesLeft_;
        return {SimServiceAction::RETRY_REGISTRATION};
    }
    return {};
}

SimServiceActions SimServiceEvents::OnRegistrationRetry(SimRegistrationRetry retry)
{
    std::lock_guard<std::mutex> lock(simEventMutex_);
    if (simStopped_ || !simRetryPending_ || retry.simSequence_ != simRetrySequence_) {
        return {};
    }
    simRetryPending_ = false;
    simRegistering_ = true;
    return {SimServiceAction::REGISTER_NOTIFICATIONS};
}

SimServiceActions SimServiceEvents::OnDelayedOpKeyCheck()
{
    std::lock_guard<std::mutex> lock(simEventMutex_);
    if (simStopped_ || !simOpKeyCheckPending_) {
        return {};
    }
    simOpKeyCheckPending_ = false;
    SimServiceActions actions {SimServiceAction::CANCEL_OPKEY_CHECK};
    AppendRechecks(actions);
    return actions;
}

SimServiceActions SimServiceEvents::OnOpKeyReset()
{
    std::lock_guard<std::mutex> lock(simEventMutex_);
    if (simStopped_) {
        return {};
    }
    // Legacy cancels on delivery of RESET_OPKEY_CONFIG, not when its sender enqueues it.
    simOpKeyCheckPending_ = false;
    return {SimServiceAction::CANCEL_OPKEY_CHECK, SimServiceAction::UPDATE_ALL_OPKEY_CONFIGS,
        SimServiceAction::RECORD_DATA_SHARE_RESET};
}

SimFileResetEffects SimServiceEvents::OnFileReset(
    const SimFileResetInput &input, const SimMatchStatistics &statistics)
{
    std::lock_guard<std::mutex> lock(simEventMutex_);
    if (simStopped_ || !input.simObserverAvailable_ || !statistics.HasSlot(input.simSlot_)) {
        return {};
    }
    SimFileResetEffects effects;
    if (input.simOpKeyLoaded_ || input.simRecordsLoaded_) {
        effects.simNotifyTracker_ = true;
        return effects;
    }
    // No tracker event follows this branch. Only a previously blocked file owes an update on load.
    effects.simWriteUpdate_ = input.simBlocked_;
    effects.simClearBlock_ = input.simBlocked_;
    effects.simResetDataShareError_ = true;
    simProviderError_ = false;
    return effects;
}

SimServiceActions SimServiceEvents::OnDataShareReady(int32_t userId, SimReadyPublisher publisher)
{
    std::lock_guard<std::mutex> lock(simEventMutex_);
    if (simStopped_ || publisher != SimReadyPublisher::SYSTEM) {
        return {};
    }
    simReady_ = true;
    SimServiceActions actions;
    if (simLastUser_ != -1 || userId != -1) {
        AppendRechecks(actions);
        actions.push_back(SimServiceAction::CHECK_REBOOT_PRESENCE);
    }
    return actions;
}

/**
 * @brief Remember one non-primary user at the ring cursor while holding the event mutex.
 * @param[in] userId Nonzero user from the independent UpdateAllSimData branch.
 * @return True only when a new record requires an OpKey reset.
 */
bool SimServiceEvents::RememberUser(int32_t userId)
{
    if (std::find(simUsers_.begin(), simUsers_.end(), userId) != simUsers_.end()) {
        return false;
    }
    simUsers_[simNextUser_] = userId;
    simNextUser_ = (simNextUser_ + 1) % simUsers_.size();
    return true;
}

SimServiceActions SimServiceEvents::OnUserSwitched(int32_t userId, SimNormalUserChange normalChange)
{
    std::lock_guard<std::mutex> lock(simEventMutex_);
    if (simStopped_) {
        return {};
    }
    SimServiceActions actions;
    if (userId != -1 && userId != simLastUser_) {
        ++simUserGeneration_;
    }
    if (simReady_ && userId != -1) {
        AppendRechecks(actions);
    }
    // The second Legacy predicate skips zero, even though the earlier check skips -1.
    if (simReady_ && userId != 0) {
        const bool reset = userId == 100 ? normalChange == SimNormalUserChange::CHANGED : RememberUser(userId);
        if (reset) {
            actions.push_back(SimServiceAction::RESET_OPKEY);
        }
    }
    simLastUser_ = userId;
    return actions;
}

void SimServiceEvents::ClearUserRecords()
{
    std::lock_guard<std::mutex> lock(simEventMutex_);
    if (!simStopped_) {
        simUsers_.fill(0);
    }
}

std::optional<SimUserReadTicket> SimServiceEvents::BeginRead(const SimAccountLoadRequest &request) const
{
    std::lock_guard<std::mutex> lock(simEventMutex_);
    if (simStopped_ || !request.simLoadAttempt_) {
        return std::nullopt;
    }
    return SimUserReadTicket {request, simUserGeneration_};
}

void SimServiceEvents::FilterRead(const SimUserReadTicket &ticket, SimAccountLoadResult &result) const
{
    std::lock_guard<std::mutex> lock(simEventMutex_);
    if (simStopped_ || ticket.simUserGeneration_ != simUserGeneration_ || !(ticket.simRequest_ == result.simRequest_)) {
        result.simComplete_ = false;
        result.simRoleColumnsValid_ = false;
        result.simRows_.clear();
        result.simStoredRoles_.clear();
        result.simImage_.reset();
    }
}

SimServiceActions SimServiceEvents::Stop()
{
    std::lock_guard<std::mutex> lock(simEventMutex_);
    simStopped_ = true;
    simOpKeyCheckPending_ = false;
    simRetryPending_ = false;
    return Unsubscribe();
}

SimProviderRoute SimServiceEvents::ProviderRoute(SimProviderTable table, int32_t waitSeconds)
{
    if (table == SimProviderTable::OPKEY) {
        return {"datashare:///com.ohos.opkeyability?user=100",
            "datashare:///com.ohos.opkeyability/opkey/opkey_info", waitSeconds};
    }
    return {"datashare:///com.ohos.simability?user=100",
        "datashare:///com.ohos.simability/sim/sim_info", waitSeconds};
}

void SimServiceEvents::OnCreatorFailure(SimProviderTable table)
{
    std::lock_guard<std::mutex> lock(simEventMutex_);
    if (!simStopped_ && table == SimProviderTable::OPKEY) {
        simProviderError_ = true;
    }
}

bool SimServiceEvents::HasProviderError() const
{
    std::lock_guard<std::mutex> lock(simEventMutex_);
    return simProviderError_;
}

bool SimServiceEvents::NeedsOpKeyRecovery(bool blocked, bool missingReadyKey) const
{
    std::lock_guard<std::mutex> lock(simEventMutex_);
    return !simStopped_ && (simProviderError_ || blocked || missingReadyKey);
}

SimConfigEffects SimServiceEvents::OnConfigEvent(const SimConfigInput &input, SimMatchStatistics &statistics)
{
    std::lock_guard<std::mutex> lock(simEventMutex_);
    const auto slot = input.simEventSlot_;
    if (simStopped_ || !(slot == input.simTrackerSlot_) || !statistics.HasSlot(slot)) {
        return {};
    }
    // The diagnostic writer is a local leaf with no callbacks and never takes the event mutex.
    switch (input.simEvent_) {
        case SimConfigEvent::RECORDS_LOADED:
            statistics.RecordStage(slot, SimMatchStage::RECORDS_LOADED);
            if (input.simBlocked_) {
                statistics.RecordStage(slot, SimMatchStage::RECORDS_BLOCKED);
            } else if (input.simLoaderAvailable_) {
                statistics.RecordReason(slot, SimMatchReason::RECORDS);
                return {input.simUpdatePending_ ? SimConfigLoad::UPDATE : SimConfigLoad::LOADED, false,
                    input.simUpdatePending_, false};
            }
            return {};
        case SimConfigEvent::OPKEY_LOADED: {
            if (input.simBlocked_) {
                statistics.RecordStage(slot, SimMatchStage::OPKEY_BLOCKED);
                return {};
            }
            statistics.RecordReason(slot, SimMatchReason::QUICK);
            const bool valid = !input.simMatch_.simKey_.empty() && !input.simMatch_.simName_.empty();
            SimConfigEffects effects;
            effects.simWriteMatch_ = valid ? input.simMatch_ : SimOperatorMatch {};
            // An incomplete match clears both fields even when the card has disappeared.
            if (!valid && !input.simCardPresent_) {
                return effects;
            }
            statistics.RecordStage(slot, valid ? SimMatchStage::OPKEY_VALID : SimMatchStage::OPKEY_INVALID);
            if (valid ? !input.simCacheAvailable_ : !input.simLoaderAvailable_) {
                return effects;
            }
            effects.simRoute_ = valid ? SimConfigRoute::CACHE : SimConfigRoute::LOADER;
            effects.simLoad_ = input.simUpdatePending_ ? SimConfigLoad::UPDATE : SimConfigLoad::LOADED;
            effects.simClearUpdateAfterLoad_ = input.simUpdatePending_;
            return effects;
        }
        case SimConfigEvent::CONFIG_UPDATE:
            if (!input.simCacheAvailable_ || !input.simLoaderAvailable_) {
                return {};
            }
            simProviderError_ = false;
            statistics.RecordReason(slot, SimMatchReason::DATA_SHARE);
            return {input.simBlocked_ ? SimConfigLoad::UPDATE : SimConfigLoad::LOADED, input.simBlocked_, false, true};
    }
    return {};
}
} // namespace OHOS::Telephony::MultiSim
