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

#include "account/binding_index.h"
#include <limits>

namespace OHOS::Telephony::MultiSim {
SimBindingIndex::SimBindingIndex(const SimSlotCatalog &catalog) : simSlotCatalog_(catalog)
{
    for (const auto &descriptor : simSlotCatalog_.Slots()) {
        simSlots_.emplace(descriptor.simSlot_, SimSlotRuntimeEntry {descriptor.simSlot_, false, 0, std::nullopt});
    }
}

std::optional<SimBindingRef> SimBindingIndex::Find(SimSlotId slot) const
{
    auto entry = simSlots_.find(slot);
    return entry == simSlots_.end() ? std::nullopt : entry->second.simAcceptedBinding_;
}

std::optional<uint64_t> SimBindingIndex::ReadPositionRevision(SimSlotId slot) const
{
    auto entry = simSlots_.find(slot);
    return entry == simSlots_.end() ? std::nullopt : std::optional<uint64_t>(entry->second.simBindingRevision_);
}

std::optional<SimSessionRef> SimBindingIndex::Source(SimSlotId slot) const
{
    const auto entry = simSlots_.find(slot);
    return entry != simSlots_.end() && entry->second.simAcceptedBinding_ ? entry->second.simSource_ : std::nullopt;
}

bool SimBindingIndex::StillMatches(const SimBindingRef &expected) const
{
    auto current = Find(expected.simSlot_);
    return current && current->simSubscription_ == expected.simSubscription_ &&
        current->simBindingRevision_ == expected.simBindingRevision_;
}

bool SimBindingIndex::AcceptAssemblyState(SimSlotId slot, bool assembled)
{
    auto entry = simSlots_.find(slot);
    if (entry == simSlots_.end() || (!assembled && entry->second.simAcceptedBinding_)) {
        return false; // Account must unbind first; tearing down a slot object never erases a binding.
    }
    entry->second.simInstanceAssembled_ = assembled;
    return true;
}

std::optional<SimBindingRef> SimBindingIndex::PrepareBinding(SimSlotId slot, SimSubscriptionId subscription,
    uint64_t expectedRevision) const
{
    auto entry = simSlots_.find(slot);
    if (entry == simSlots_.end() || !entry->second.simInstanceAssembled_ ||
        entry->second.simBindingRevision_ != expectedRevision) {
        return std::nullopt;
    }
    if (entry->second.simAcceptedBinding_) {
        return entry->second.simAcceptedBinding_->simSubscription_ == subscription ?
            entry->second.simAcceptedBinding_ : std::nullopt;
    }
    for (const auto &[otherSlot, other] : simSlots_) {
        if (!(otherSlot == slot) && other.simAcceptedBinding_ &&
            other.simAcceptedBinding_->simSubscription_ == subscription) {
            return std::nullopt;
        }
    }
    if (expectedRevision == std::numeric_limits<uint64_t>::max()) {
        return std::nullopt;
    }
    return SimBindingRef {subscription, slot, expectedRevision + 1};
}

void SimBindingIndex::PublishBinding(const SimBindingRef &binding, std::optional<SimSessionRef> source) noexcept
{
    auto &entry = simSlots_.find(binding.simSlot_)->second;
    entry.simBindingRevision_ = binding.simBindingRevision_;
    entry.simAcceptedBinding_ = binding;
    if (source) {
        entry.simSource_ = std::move(source);
    }
}

bool SimBindingIndex::CanObserve(const SimCardApplicationTarget &application) const
{
    const auto entry = simSlots_.find(application.simSlot_);
    return entry != simSlots_.end() && (!entry->second.simSource_ ||
        entry->second.simSource_->simApplication_.simApplicationKey_ == application.simApplicationKey_);
}

void SimBindingIndex::InvalidateSource(const SimSessionRef &session)
{
    const auto entry = simSlots_.find(session.simApplication_.simSlot_);
    if (entry == simSlots_.end() || !entry->second.simSource_ || !entry->second.simAcceptedBinding_) {
        return;
    }
    const auto &source = *entry->second.simSource_;
    if (source.simEpoch_ == session.simEpoch_ && source.simSessionGeneration_ == session.simSessionGeneration_ &&
        source.simApplication_.simApplicationKey_ == session.simApplication_.simApplicationKey_) {
        (void)RemoveBinding(*entry->second.simAcceptedBinding_);
    }
}

bool SimBindingIndex::AcceptBinding(SimSlotId slot, SimSubscriptionId subscription, uint64_t expectedRevision)
{
    const auto binding = PrepareBinding(slot, subscription, expectedRevision);
    if (!binding) {
        return false;
    }
    PublishBinding(*binding, std::nullopt);
    return true;
}

bool SimBindingIndex::RemoveBinding(const SimBindingRef &expected)
{
    if (!StillMatches(expected)) {
        return false;
    }
    auto &entry = simSlots_.find(expected.simSlot_)->second;
    if (entry.simBindingRevision_ == std::numeric_limits<uint64_t>::max()) {
        return false;
    }
    ++entry.simBindingRevision_;
    entry.simSource_.reset();
    entry.simAcceptedBinding_.reset();
    return true;
}

std::vector<SimSlotRuntimeEntry> SimBindingIndex::ReadRuntimeSlots() const
{
    std::vector<SimSlotRuntimeEntry> result;
    for (const auto &[slot, entry] : simSlots_) {
        (void)slot;
        result.push_back(entry);
    }
    return result;
}
} // namespace OHOS::Telephony::MultiSim
