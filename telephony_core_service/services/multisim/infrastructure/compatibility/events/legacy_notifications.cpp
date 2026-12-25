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

#include "infrastructure/compatibility/events/legacy_notifications.h"

#include <algorithm>
#include <utility>

namespace OHOS::Telephony::MultiSim {
namespace {
constexpr std::string_view SIM_STATE_CHANGED_ACTION = "usual.event.SIM_STATE_CHANGED";
}
SimLegacyNotifications::Activity::Activity(SimLegacyNotifications &owner) : simOwner_(owner)
{
    std::lock_guard<std::mutex> lock(owner.simMutex_);
    if (!owner.simStopped_) {
        ++owner.simActive_;
        simAdmitted_ = true;
    }
}

SimLegacyNotifications::Activity::~Activity()
{
    if (simAdmitted_) {
        std::lock_guard<std::mutex> lock(simOwner_.simMutex_);
        --simOwner_.simActive_;
    }
}

SimLegacyNotifications::SimLegacyNotifications(const SimSlotCatalog &catalog, SimLegacyNotificationHost &host,
    SimLegacyNotificationEvents events, SimLegacyInitialCardOutput initial)
    : simCatalog_(catalog), simHost_(host), simEvents_(std::move(events)), simInitial_(initial)
{
    for (const auto &slot : catalog.Slots()) {
        simSlots_.emplace(slot.simSlot_, std::make_unique<SlotPublication>());
    }
}

SimLegacyNotifications::~SimLegacyNotifications() = default;

bool SimLegacyNotifications::IsEsimSwitchEvent(int32_t what) const
{
    return simEvents_.simEsimSwitchRange_ && what >= simEvents_.simEsimSwitchRange_->first &&
        what <= simEvents_.simEsimSwitchRange_->second;
}

std::optional<SimLegacyNotifications::Route> SimLegacyNotifications::FindRoute(SimSlotId slot, int32_t what) const
{
    if (!simCatalog_.Find(slot)) {
        return std::nullopt;
    }
    if (what == simEvents_.simAccountLoaded_) {
        return Route {what, std::nullopt};
    }
    if (what == simEvents_.simCardTypeChanged_ || what == simEvents_.simStateChanged_ ||
        what == simEvents_.simReady_ || what == simEvents_.simLocked_ || what == simEvents_.simSimLock_ ||
        what == simEvents_.simIccidLoaded_ ||
        std::find(simEvents_.simRecordsEvents_.begin(), simEvents_.simRecordsEvents_.end(), what) !=
            simEvents_.simRecordsEvents_.end()) {
        return Route {what, slot};
    }
    return std::nullopt;
}

bool SimLegacyNotifications::RegisterObserver(
    SimSlotId slot, int32_t what, const std::shared_ptr<SimLegacyEventObserver> &observer)
{
    if (!observer) {
        return false;
    }
    if (IsEsimSwitchEvent(what)) {
        const Activity activity(*this);
        if (activity.simAdmitted_) {
            simHost_.ChangeEsimSwitchObserver(SimLegacyObserverChange::Register, slot, what, observer);
        }
        return activity.simAdmitted_;
    }
    const auto route = FindRoute(slot, what);
    if (!route) {
        return false;
    }
    std::lock_guard<std::mutex> lock(simMutex_);
    if (simStopped_) {
        return false;
    }
    auto &registered = simObservers_[*route];
    if (std::find(registered.begin(), registered.end(), observer) == registered.end()) {
        registered.push_back(observer);
    }
    // Legacy stores one subscription but replays a currently available first frame on every registration call.
    const auto frame = simFirstFrames_.find({slot, what});
    if (frame != simFirstFrames_.end()) {
        simQueue_.push_back(Delivery {observer, what, frame->second});
    } else if (what == simEvents_.simAccountLoaded_ && simCatalog_.Find(slot)->simKind_ == SimEndpointKind::Virtual) {
        simQueue_.push_back(Delivery {observer, what, slot.simLegacySlotId_});
    }
    return true;
}

void SimLegacyNotifications::UnregisterObserver(
    SimSlotId slot, int32_t what, const std::shared_ptr<SimLegacyEventObserver> &observer)
{
    if (IsEsimSwitchEvent(what)) {
        const Activity activity(*this);
        if (activity.simAdmitted_) {
            simHost_.ChangeEsimSwitchObserver(SimLegacyObserverChange::Unregister, slot, what, observer);
        }
        return;
    }
    const auto route = what == simEvents_.simAccountLoaded_ ? std::make_optional(Route {what, std::nullopt}) :
        FindRoute(slot, what);
    if (!route) {
        return;
    }
    std::lock_guard<std::mutex> lock(simMutex_);
    const auto found = simObservers_.find(*route);
    if (found != simObservers_.end()) {
        auto &registered = found->second;
        registered.erase(std::remove(registered.begin(), registered.end(), observer), registered.end());
    }
}

void SimLegacyNotifications::Enqueue(const Route &route, int64_t parameter)
{
    const auto found = simObservers_.find(route);
    if (simStopped_ || found == simObservers_.end()) {
        return;
    }
    for (const auto &observer : found->second) {
        simQueue_.push_back(Delivery {observer, route.first, parameter});
    }
}

bool SimLegacyNotifications::PublishStateTransition(const SimLegacyCardStatusReport &report)
{
    const auto found = simSlots_.find(report.simSlot_);
    if (found == simSlots_.end()) {
        return false;
    }
    const Activity activity(*this);
    if (!activity.simAdmitted_) {
        return false;
    }
    auto &slot = *found->second;
    std::lock_guard<std::mutex> serialized(slot.simMutex_);
    const auto lastType = slot.simReport_ ? slot.simReport_->simCardType_ : simInitial_.simCardType_;
    const auto lastStatus = slot.simReport_ ? slot.simReport_->simRawStatus_ : simInitial_.simRawStatus_;
    const bool typeChanged = lastType != report.simCardType_;
    const bool stateChanged = lastStatus != report.simRawStatus_;
    slot.simReport_ = report;
    {
        std::lock_guard<std::mutex> lock(simMutex_);
        if (!simStopped_ && stateChanged) {
            const auto replay = [&](int32_t what, bool enabled) {
                const auto key = std::make_pair(report.simSlot_, what);
                if (enabled) {
                    simFirstFrames_[key] = report.simSlot_.simLegacySlotId_;
                } else {
                    simFirstFrames_.erase(key);
                }
            };
            replay(simEvents_.simReady_, report.simDedicatedEvent_ == simEvents_.simReady_);
            // SIMLOCK emits its own event while keeping the public Legacy state locked for late subscribers.
            replay(simEvents_.simLocked_, report.simDedicatedEvent_ == simEvents_.simLocked_ ||
                report.simDedicatedEvent_ == simEvents_.simSimLock_);
            replay(simEvents_.simIccidLoaded_, report.simIccidPresent_);
        }
        // Card type and dedicated state precede the CES publication. These observer frames only enqueue here.
        if (typeChanged) {
            Enqueue({simEvents_.simCardTypeChanged_, report.simSlot_}, 0);
        }
        if (stateChanged && report.simDedicatedEvent_) {
            const auto what = *report.simDedicatedEvent_;
            Enqueue({what, report.simSlot_}, what == simEvents_.simSimLock_ ? 0 : report.simSlot_.simLegacySlotId_);
        }
    }
    if (stateChanged) {
        simHost_.PublishSimStateEvent({SIM_STATE_CHANGED_ACTION, report.simEventCode_, "",
            false, true});
        std::lock_guard<std::mutex> lock(simMutex_);
        Enqueue({simEvents_.simStateChanged_, report.simSlot_}, report.simSlot_.simLegacySlotId_);
        if (report.simIccidPresent_) {
            Enqueue({simEvents_.simIccidLoaded_, report.simSlot_}, report.simSlot_.simLegacySlotId_);
        }
    }
    // Unchanged reports can repeat only a Registry update that last failed to connect.
    if (stateChanged || slot.simRegistryRetry_) {
        UpdateRegistry(slot);
    }
    return true;
}

void SimLegacyNotifications::UpdateRegistry(SlotPublication &slot)
{
    slot.simRegistryRetry_ =
        simHost_.UpdateSimState(*slot.simReport_) == SimRegistryPublicationResult::ConnectionFailed;
}

void SimLegacyNotifications::ReportRecordsEvent(
    SimSlotId slot, int32_t what, int64_t parameter, std::optional<int64_t> firstFrame)
{
    if (!simCatalog_.Find(slot) ||
        std::find(simEvents_.simRecordsEvents_.begin(), simEvents_.simRecordsEvents_.end(), what) ==
            simEvents_.simRecordsEvents_.end()) {
        return;
    }
    std::lock_guard<std::mutex> lock(simMutex_);
    if (simStopped_) {
        return;
    }
    if (firstFrame) {
        simFirstFrames_[{slot, what}] = *firstFrame;
    } else {
        simFirstFrames_.erase({slot, what});
    }
    Enqueue({what, slot}, parameter);
}

void SimLegacyNotifications::ReportAccountLoaded(SimSlotId slot, bool loaded)
{
    if (!simCatalog_.Find(slot)) {
        return;
    }
    std::lock_guard<std::mutex> lock(simMutex_);
    if (simStopped_) {
        return;
    }
    if (loaded) {
        simFirstFrames_[{slot, simEvents_.simAccountLoaded_}] = slot.simLegacySlotId_;
        Enqueue({simEvents_.simAccountLoaded_, std::nullopt}, slot.simLegacySlotId_);
    } else {
        simFirstFrames_.erase({slot, simEvents_.simAccountLoaded_});
    }
}

bool SimLegacyNotifications::QueueRegistryReconnect()
{
    std::lock_guard<std::mutex> lock(simMutex_);
    if (simStopped_) {
        return false;
    }
    if (!simReconnectQueued_) {
        simQueue_.push_back(std::monostate {});
        simReconnectQueued_ = true;
    }
    return true;
}

bool SimLegacyNotifications::DispatchNext()
{
    const Activity activity(*this);
    if (!activity.simAdmitted_) {
        return false;
    }
    QueueItem item;
    {
        std::lock_guard<std::mutex> lock(simMutex_);
        if (simQueue_.empty()) {
            return false;
        }
        item = std::move(simQueue_.front());
        simQueue_.erase(simQueue_.begin());
        if (std::holds_alternative<std::monostate>(item)) {
            simReconnectQueued_ = false;
        }
    }
    // The receiver may unregister or initiate Stop while handling this preserved frame.
    if (const auto *delivery = std::get_if<Delivery>(&item)) {
        delivery->simObserver_->OnLegacyEvent(delivery->simWhat_, delivery->simParameter_);
    } else {
        ReplayRegistry();
    }
    return true;
}

void SimLegacyNotifications::ReplayRegistry()
{
    for (const auto &entry : simSlots_) {
        auto &slot = *entry.second;
        std::lock_guard<std::mutex> lock(slot.simMutex_);
        if (slot.simReport_) {
            UpdateRegistry(slot);
        }
    }
}

bool SimLegacyNotifications::StopAcceptingAndDrain()
{
    std::vector<QueueItem> discarded;
    decltype(simObservers_) retired;
    {
        std::lock_guard<std::mutex> lock(simMutex_);
        simStopped_ = true;
        simQueue_.swap(discarded);
        simObservers_.swap(retired);
        simFirstFrames_.clear();
        ++simActive_;
    }
    // Release observer references outside the queue lock because their destructors can reenter the monitor.
    discarded.clear();
    retired.clear();
    std::lock_guard<std::mutex> lock(simMutex_);
    return --simActive_ == 0;
}
} // namespace OHOS::Telephony::MultiSim
