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

/** @file Derives ordered Card notifications without taking over Account or Registry delivery. */
#include "card/state/card_status_protocol.h"

#include <limits>
#include <utility>

namespace OHOS::Telephony::MultiSim {
SimCardStatusEffects SimCardStatusProtocol::ProjectChanges(SimSlotId slot,
    const SimPhysicalCardStatus &after, const std::string &iccid)
{
    // A direct replacement hides the expired snapshot but does not reset slot notification history.
    const auto before = std::exchange(simPublished_[slot], Published {after.simRaw_, after.simType_});
    using Event = SimCardStatusEvent;
    SimCardStatusEffects effects;
    effects.simObservation_ = after;
    auto &events = effects.simEvents_;
    if (after.simType_ != before.simType_) {
        events.push_back(Event::TYPE_CHANGED);
    }
    if (after.simRaw_ == before.simRaw_) {
        return effects;
    }
    if (after.simState_ == SimPublicCardState::Ready) {
        events.push_back(Event::READY);
    } else if (after.simState_ == SimPublicCardState::Locked) {
        events.push_back(Event::LOCKED);
    }
    events.push_back(Event::BROADCAST);
    if (!after.Present()) {
        events.push_back(Event::RESET_LOADED);
    }
    events.push_back(Event::STATE_CHANGED);
    if (!iccid.empty()) {
        effects.simPublishedIccid_ = iccid;
        events.push_back(Event::ICCID_LOADED);
    }
    events.push_back(Event::REGISTRY);
    return effects;
}

SimCardStatusProtocol::SimCardStatusProtocol(const SimSlotCatalog &catalog, const SimSessionRegistry &sessions,
    SimRuntimeEpoch epoch, SenseSwitch senseSwitch)
    : simCatalog_(catalog), simSessions_(sessions), simEpoch_(epoch), simSenseSwitch_(std::move(senseSwitch))
{}

std::optional<SimCardStatusProtocol::ReadTicket> SimCardStatusProtocol::BeginStatusRead(
    SimSlotId slot, const Prepare &prepare)
{
    const auto *endpoint = simCatalog_.Find(slot);
    if (simStopped_ || !endpoint || endpoint->simKind_ != SimEndpointKind::Physical || !prepare ||
        !simSenseSwitch_ || simSenseSwitch_(slot) || simLastRequest_ == std::numeric_limits<uint64_t>::max()) {
        return std::nullopt;
    }
    const auto source = simSessions_.PhysicalSource(slot);
    auto delivery = prepare(slot);
    if (!delivery) {
        return std::nullopt;
    }
    const ReadTicket request {simEpoch_, ++simLastRequest_};
    simReads_.emplace(request.simValue_, Read {slot, source, std::move(delivery)});
    return request;
}

SimCardStatusEffects SimCardStatusProtocol::CompleteStatusRead(ReadTicket request,
    const std::optional<SimCardStatusReply> &reply, const std::string &specifiedIccid)
{
    // Retire exactly one transport responsibility, even after Stop or replacement.
    if (request.simEpoch_ != simEpoch_) {
        return {};
    }
    auto pending = simReads_.extract(request.simValue_);
    if (pending.empty() || simStopped_) {
        return {};
    }
    const auto &read = pending.mapped();
    const auto slot = read.simSlot_;
    auto &applied = simApplied_[slot];
    // Mapping retires the original session even when no newer device result has arrived.
    if (request.simValue_ <= applied || !(read.simSource_ == simSessions_.PhysicalSource(slot))) {
        return {};
    }
    if (simSenseSwitch_(slot) || !reply || (!specifiedIccid.empty() && specifiedIccid != reply->simIccid_) ||
        (!read.simSource_ && (reply->simRaw_ != SimPhysicalIccStatus::Absent ||
            reply->simType_ != SimPhysicalCardType::Unknown || simSessions_.HasVerifiedSession(slot)))) {
        return {};
    }

    // The runtime owns the accepted projection. A filtered reply must not advance the device watermark.
    read.simDeliver_(reply->simRaw_, reply->simType_);
    const auto after = simSessions_.ReadPhysicalCard(slot);
    if (!after || after->simRaw_ != reply->simRaw_ || after->simType_ != reply->simType_) {
        return {};
    }
    applied = request.simValue_;
    return ProjectChanges(slot, *after, reply->simIccid_);
}

std::optional<SimCardStatusEffects> SimCardStatusProtocol::NotifySimSlotsMapping(SimSlotId slot, const Remap &remap)
{
    const auto source = simSessions_.PhysicalSource(slot);
    if (simStopped_ || !source || !simCatalog_.Find(slot)) {
        return std::nullopt;
    }
    // Mark the source before software absence. A missing downstream handler leaves the mark intact.
    simMappings_.insert_or_assign(slot, Mapping {*source, std::nullopt});
    const auto sequence = remap ? remap(slot) : std::nullopt;
    const auto after = simSessions_.ReadPhysicalCard(slot);
    if (!sequence || !after || after->Present() || simSessions_.StillCurrent(*source)) {
        return SimCardStatusEffects {};
    }
    auto effects = ProjectChanges(slot, *after, {});
    auto mapping = simMappings_.find(slot);
    if (mapping != simMappings_.end() && mapping->second.simSource_ == *source) {
        mapping->second.simSequence_ = sequence;
        effects.simCleanupSequence_ = sequence;
    }
    return effects;
}

std::optional<SimSessionRef> SimCardStatusProtocol::MappingSource(SimSlotId slot) const
{
    const auto mapping = simMappings_.find(slot);
    return mapping == simMappings_.end() ? std::nullopt : std::make_optional(mapping->second.simSource_);
}

std::optional<SimCardStatusProtocol::CleanupResult> SimCardStatusProtocol::ConsumeMapping(
    SimSlotId slot, uint64_t sequence, const Cleanup &cleanup)
{
    const auto mapping = simMappings_.find(slot);
    if (!cleanup.simForget_ || !cleanup.simReloadCurrent_ || !cleanup.simReloadHistorical_ ||
        mapping == simMappings_.end() || mapping->second.simSequence_ != sequence) {
        return std::nullopt;
    }
    // Consume before Provider I/O. Failure cannot roll back absence or rearm this ticket.
    const auto originalSlot = mapping->second.simSource_.simApplication_.simSlot_;
    simMappings_.erase(mapping);
    if (simSessions_.HasVerifiedSession(originalSlot)) {
        return std::nullopt;
    }
    const auto removal = cleanup.simForget_(originalSlot, sequence);
    // A replacement can retire the Account ticket and then leave the slot empty again.
    // Without a completed Provider attempt there is no cleanup to refresh or announce.
    if (removal.simWrite_ == RemovalWrite::UNCONFIRMED) {
        return std::nullopt;
    }
    CleanupResult result {removal.simSucceeded_, SimCardStatusEvent::ACCOUNT_CHANGED, removal.simWrite_, {}, {}};
    if (removal.simWrite_ == RemovalWrite::REJECTED) {
        // A failed refresh after a confirmed write shares the same false return but must never be retried here.
        result.simSucceeded_ = false;
        result.simCurrentReload_ = cleanup.simReloadCurrent_();
        result.simHistoricalReload_ = cleanup.simReloadHistorical_();
    }
    return result;
}
} // namespace OHOS::Telephony::MultiSim
