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

#include "device/resource/resource_barrier.h"
#include <algorithm>
#include <limits>

namespace OHOS::Telephony::MultiSim {
namespace {
/**
 * @brief Checks whether the lease policy permits release with the supplied effect knowledge.
 * @param[in] requirement Effect obligation selected when the resource set was acquired.
 * @param[in] effect Settled or recovered business effect for the original command.
 * @return True for a no-business-write lease regardless of an unknown read payload,
 *         or for a write lease once effect knowledge is no longer Unknown.
 */
bool EffectAllowsRelease(SimEffectRequirement requirement, SimEffectKnowledge effect)
{
    // A read-only command may release after real termination and reuse evidence even
    // when its query payload is unavailable. A business write still needs its effect
    // reconciled before release.
    return requirement == SimEffectRequirement::NoBusinessWrite || effect != SimEffectKnowledge::Unknown;
}

/** @brief Sorts a pool set; returns an empty set when it is empty or names a pool twice. */
std::vector<SimCapacityPoolKey> OrderPools(std::vector<SimCapacityPoolKey> pools)
{
    std::sort(pools.begin(), pools.end());
    return std::adjacent_find(pools.begin(), pools.end()) == pools.end() ? pools :
        std::vector<SimCapacityPoolKey> {};
}
} // namespace

bool SimResourceBarrier::RegisterForInitialCheck(const SimResourceKey &key)
{
    // Registration and the initial state are one barrier operation, so a concurrent
    // acquisition cannot observe the key before its Checking record exists.
    std::lock_guard<std::mutex> guard(simStateMutex_);
    if (key.simVerifiedPhysicalDomain_.empty()) {
        return false;
    }
    return simRecordsByResource_.emplace(key, SimResourceRecord {SimResourceState::Checking, nullptr, false}).second;
}

bool SimResourceBarrier::AcceptInitialRecoveryEvidence(const SimResourceKey &key,
    const SimInitialRecoveryEvidence &evidence)
{
    // The guard protects the Checking-to-Available transition. Evidence from an old
    // runtime cannot enable a rebuilt barrier, and timeout alone never reaches here.
    std::lock_guard<std::mutex> guard(simStateMutex_);
    auto record = simRecordsByResource_.find(key);
    if (record == simRecordsByResource_.end() || record->second.simState_ != SimResourceState::Checking ||
        evidence.simEpoch_ != simRuntimeEpoch_ || !evidence.simNoPriorExecutionCanContinue_ ||
        !evidence.simResourceReusable_) {
        return false;
    }
    record->second.simState_ = SimResourceState::Available;
    return true;
}

bool SimResourceBarrier::MayReserve(const SimStepRef &requester) const
{
    const auto &request = requester.simRequest_;
    return request.simValue_ != 0 && request.simOwner_ != SimRequestOwner::Unspecified &&
        request.simEpoch_ == simRuntimeEpoch_ && simNextResourceFence_ != std::numeric_limits<uint64_t>::max();
}

std::optional<SimResourceLease> SimResourceBarrier::Acquire(const std::vector<SimResourceKey> &keys,
    SimStepRef requester, SimEffectRequirement requirement)
{
    // Admission stays inside this short critical section: validation, ordering,
    // complete-set availability, and publication form one atomic decision.
    std::lock_guard<std::mutex> guard(simStateMutex_);
    if (keys.empty() || !MayReserve(requester)) {
        return std::nullopt;
    }
    SimResourceLease lease {simRuntimeEpoch_, keys, requester, simNextResourceFence_, requirement};
    auto &ordered = lease.simResources_;
    std::sort(ordered.begin(), ordered.end());
    const bool distinct = std::adjacent_find(ordered.begin(), ordered.end()) == ordered.end();
    const bool available = std::all_of(ordered.begin(), ordered.end(), [this](const SimResourceKey &key) {
        const auto record = simRecordsByResource_.find(key);
        return record != simRecordsByResource_.end() && record->second.simState_ == SimResourceState::Available;
    });
    if (!distinct || !available) {
        return std::nullopt;
    }
    // Every resource shares this lease record, so one fence and holder identify the
    // complete acquisition rather than unrelated per-key leases.
    const auto registration = std::make_shared<const SimResourceLease>(lease);
    for (const auto &key : ordered) {
        simRecordsByResource_.at(key) = {SimResourceState::InFlight, registration, false};
    }
    ++simNextResourceFence_;
    return lease;
}

bool SimResourceBarrier::MatchesAll(const SimResourceLease &lease, SimResourceState state) const
{
    if (lease.simEpoch_ != simRuntimeEpoch_ || lease.simResources_.empty()) {
        return false;
    }
    return std::all_of(lease.simResources_.begin(), lease.simResources_.end(), [&](const SimResourceKey &key) {
        const auto record = simRecordsByResource_.find(key);
        if (record == simRecordsByResource_.end() || record->second.simState_ != state || !record->second.simLease_) {
            return false;
        }
        // The resource set must be the registered one as a whole. Otherwise a list that omits or repeats a key could
        // release only a part of this lease.
        const auto &registered = *record->second.simLease_;
        return registered.simFence_ == lease.simFence_ && registered.simHolder_ == lease.simHolder_ &&
            registered.simEffectRequirement_ == lease.simEffectRequirement_ &&
            registered.simResources_ == lease.simResources_;
    });
}

bool SimResourceBarrier::WasSent(const SimResourceLease &lease) const
{
    return simRecordsByResource_.at(lease.simResources_.front()).simSent_;
}

bool SimResourceBarrier::MarkSent(const SimResourceLease &lease)
{
    // Mark the whole lease sent atomically. A partial transition would allow one
    // caller to cancel a member while another record correctly requires recovery.
    std::lock_guard<std::mutex> guard(simStateMutex_);
    if (!MatchesAll(lease, SimResourceState::InFlight) || WasSent(lease)) {
        return false;
    }
    for (const auto &key : lease.simResources_) {
        simRecordsByResource_.at(key).simSent_ = true;
    }
    return true;
}

void SimResourceBarrier::Release(const SimResourceLease &lease)
{
    // This helper is called only after the caller has validated the complete
    // lease under simStateMutex_. Dropping shared lease ownership on every key
    // is the barrier's final release of that acquisition identity.
    for (const auto &key : lease.simResources_) {
        simRecordsByResource_.at(key) = {SimResourceState::Available, nullptr, false};
    }
}

bool SimResourceBarrier::CancelConfirmedNotSent(const SimResourceLease &lease)
{
    std::lock_guard<std::mutex> guard(simStateMutex_);
    // Cancellation is safe only while every member still proves NotSent. Once
    // MarkSent publishes, the old command must be settled by completion or recovery.
    if (!MatchesAll(lease, SimResourceState::InFlight) || WasSent(lease)) {
        return false;
    }
    Release(lease);
    return true;
}

bool SimResourceBarrier::Complete(const SimResourceLease &lease, const SimCompletionEvidence &evidence)
{
    std::lock_guard<std::mutex> guard(simStateMutex_);
    if (!MatchesAll(lease, SimResourceState::InFlight) || !WasSent(lease) ||
        !(evidence.simOriginal_ == lease.simHolder_) || !evidence.simCommandEnded_ ||
        !evidence.simResourceReusable_ || evidence.simEffect_ == SimEffectKnowledge::NotSent ||
        !EffectAllowsRelease(lease.simEffectRequirement_, evidence.simEffect_)) {
        return false;
    }
    Release(lease);
    return true;
}

bool SimResourceBarrier::Quarantine(const SimResourceLease &lease)
{
    std::lock_guard<std::mutex> guard(simStateMutex_);
    if (!MatchesAll(lease, SimResourceState::InFlight)) {
        return false;
    }
    // Keep the shared lease and fence owned by all records. A later recovery
    // must resolve the original command rather than admit a replacement lease.
    for (const auto &key : lease.simResources_) {
        simRecordsByResource_.at(key).simState_ = SimResourceState::Quarantined;
    }
    return true;
}

bool SimResourceBarrier::AcceptRecoveryEvidence(const SimResourceLease &lease, const SimRecoveryEvidence &evidence)
{
    std::lock_guard<std::mutex> guard(simStateMutex_);
    if (!MatchesAll(lease, SimResourceState::Quarantined) || !(evidence.simOriginal_ == lease.simHolder_) ||
        !evidence.simOldCommandEnded_ || !evidence.simCurrentStateVerified_ || !evidence.simResourceReusable_ ||
        !EffectAllowsRelease(lease.simEffectRequirement_, evidence.simEffect_)) {
        return false;
    }
    if (WasSent(lease) && evidence.simEffect_ == SimEffectKnowledge::NotSent) {
        // A sent command cannot be rewritten as NotSent during recovery;
        // recovery must establish a concrete applied/not-applied/rejected effect.
        return false;
    }
    Release(lease);
    return true;
}

std::optional<SimResourceState> SimResourceBarrier::ReadState(const SimResourceKey &key) const
{
    std::lock_guard<std::mutex> guard(simStateMutex_);
    auto record = simRecordsByResource_.find(key);
    return record == simRecordsByResource_.end() ? std::nullopt :
        std::optional<SimResourceState>(record->second.simState_);
}

std::optional<SimResourceState> SimResourceBarrier::ReadGroupState(const std::vector<SimResourceKey> &keys) const
{
    std::lock_guard<std::mutex> guard(simStateMutex_);
    std::optional<SimResourceState> common;
    for (const auto &key : keys) {
        const auto record = simRecordsByResource_.find(key);
        if (record == simRecordsByResource_.end() || (common && *common != record->second.simState_)) {
            return std::nullopt;
        }
        common = record->second.simState_;
    }
    return common;
}

bool SimResourceBarrier::RegisterCapacityPool(const SimCapacityPoolKey &pool, uint32_t units)
{
    // Pools are fixed before occupancy is accepted, so no admission can observe a
    // pool whose limit or occupants are still being assembled.
    std::lock_guard<std::mutex> guard(simStateMutex_);
    if (pool.simPoolName_.empty() || simCapacityOccupancyKnown_) {
        return false;
    }
    return simCapacityUnitsByPool_.emplace(pool, units).second;
}

bool SimResourceBarrier::KnowsPools(const std::vector<SimCapacityPoolKey> &pools) const
{
    return std::all_of(pools.begin(), pools.end(),
        [this](const SimCapacityPoolKey &pool) { return simCapacityUnitsByPool_.count(pool) != 0; });
}

bool SimResourceBarrier::IsCapacityInFlight(SimSlotId occupant) const
{
    return std::any_of(simCapacityAdmissionsByFence_.begin(), simCapacityAdmissionsByFence_.end(),
        [occupant](const auto &entry) { return entry.second.simLease_.simOccupant_ == occupant; });
}

bool SimResourceBarrier::AcceptInitialCapacityOccupancy(const SimInitialCapacityEvidence &evidence)
{
    std::lock_guard<std::mutex> guard(simStateMutex_);
    const auto &occupants = evidence.simConfirmedOccupants_;
    if (simCapacityOccupancyKnown_ || evidence.simEpoch_ != simRuntimeEpoch_ ||
        !evidence.simNoPriorActivationCanContinue_ ||
        occupants.size() >= std::numeric_limits<uint64_t>::max() - simNextResourceFence_) {
        return false;
    }
    // Startup usage is a device fact and may exceed the declared units; admission
    // then stays closed for the affected pools until releases bring usage down.
    std::map<SimSlotId, SimCapacityOccupancyRecord> occupancy;
    auto fence = simNextResourceFence_;
    for (const auto &[occupant, pools] : occupants) {
        auto ordered = OrderPools(pools);
        if (ordered.empty() || !KnowsPools(ordered)) {
            return false;
        }
        occupancy.emplace(occupant, SimCapacityOccupancyRecord {fence++, std::move(ordered)});
    }
    simCapacityOccupancyByOccupant_ = std::move(occupancy);
    simNextResourceFence_ = fence;
    simCapacityOccupancyKnown_ = true;
    return true;
}

SimCapacityUsage SimResourceBarrier::CountCapacity(const SimCapacityPoolKey &pool) const
{
    const auto units = simCapacityUnitsByPool_.find(pool);
    SimCapacityUsage usage {units == simCapacityUnitsByPool_.end() ? 0 : units->second, 0, 0, 0,
        simCapacityOccupancyKnown_};
    for (const auto &[occupant, held] : simCapacityOccupancyByOccupant_) {
        usage.simHeld_ += std::binary_search(held.simPools_.begin(), held.simPools_.end(), pool) ? 1 : 0;
    }
    for (const auto &[fence, admission] : simCapacityAdmissionsByFence_) {
        const auto &pools = admission.simLease_.simPools_;
        if (std::binary_search(pools.begin(), pools.end(), pool)) {
            ++usage.simInFlight_;
            usage.simUnresolved_ += admission.simStage_ == SimCapacityAdmissionStage::UNRESOLVED ? 1 : 0;
        }
    }
    return usage;
}

SimCapacityAdmission SimResourceBarrier::CheckCapacity(const std::vector<SimCapacityPoolKey> &pools,
    SimSlotId occupant) const
{
    if (!KnowsPools(pools)) {
        return {std::nullopt, SimCapacityRefusal::UNKNOWN_POOL, std::nullopt};
    }
    if (!simCapacityOccupancyKnown_) {
        return {std::nullopt, SimCapacityRefusal::CAPACITY_CHECKING, std::nullopt};
    }
    if (simCapacityOccupancyByOccupant_.count(occupant) != 0) {
        return {std::nullopt, SimCapacityRefusal::OCCUPANT_HELD, std::nullopt};
    }
    if (IsCapacityInFlight(occupant)) {
        return {std::nullopt, SimCapacityRefusal::OCCUPANT_IN_FLIGHT, std::nullopt};
    }
    // Held and unsettled units both count: an admission whose effect is not yet
    // known may still apply, so its unit cannot be lent to another endpoint.
    for (const auto &pool : pools) {
        const auto usage = CountCapacity(pool);
        if (static_cast<uint64_t>(usage.simHeld_) + usage.simInFlight_ >= usage.simUnits_) {
            return {std::nullopt, SimCapacityRefusal::POOL_EXHAUSTED, pool};
        }
    }
    return {};
}

SimCapacityAdmission SimResourceBarrier::EvaluateCapacity(const std::vector<SimCapacityPoolKey> &pools,
    SimSlotId occupant) const
{
    const auto ordered = OrderPools(pools);
    if (ordered.empty()) {
        return {std::nullopt, SimCapacityRefusal::INVALID_REQUEST, std::nullopt};
    }
    std::lock_guard<std::mutex> guard(simStateMutex_);
    return CheckCapacity(ordered, occupant);
}

SimCapacityAdmission SimResourceBarrier::AcquireCapacity(const std::vector<SimCapacityPoolKey> &pools,
    SimSlotId occupant, SimStepRef requester)
{
    auto ordered = OrderPools(pools);
    // Validation, the capacity check and publication of the reservation form one
    // decision under the barrier lock; a separately queried remaining capacity
    // never grants a unit.
    std::lock_guard<std::mutex> guard(simStateMutex_);
    if (ordered.empty() || !MayReserve(requester)) {
        return {std::nullopt, SimCapacityRefusal::INVALID_REQUEST, std::nullopt};
    }
    auto admission = CheckCapacity(ordered, occupant);
    if (admission.simRefusal_) {
        return admission;
    }
    SimCapacityLease lease {simRuntimeEpoch_, std::move(ordered), occupant, requester, simNextResourceFence_};
    simCapacityAdmissionsByFence_.emplace(lease.simFence_,
        SimCapacityAdmissionRecord {lease, SimCapacityAdmissionStage::RESERVED});
    ++simNextResourceFence_;
    admission.simLease_ = std::move(lease);
    return admission;
}

SimResourceBarrier::SimCapacityAdmissionRecord *SimResourceBarrier::FindCapacityAdmission(
    const SimCapacityLease &lease)
{
    auto found = simCapacityAdmissionsByFence_.find(lease.simFence_);
    if (found == simCapacityAdmissionsByFence_.end() || lease.simEpoch_ != simRuntimeEpoch_) {
        return nullptr;
    }
    const auto &registered = found->second.simLease_;
    // Every field must match so a copied fence cannot settle another endpoint or pool set.
    if (!(registered.simOccupant_ == lease.simOccupant_) || !(registered.simHolder_ == lease.simHolder_) ||
        registered.simPools_ != lease.simPools_) {
        return nullptr;
    }
    return &found->second;
}

bool SimResourceBarrier::MarkCapacitySent(const SimCapacityLease &lease)
{
    std::lock_guard<std::mutex> guard(simStateMutex_);
    auto *admission = FindCapacityAdmission(lease);
    if (admission == nullptr || admission->simStage_ != SimCapacityAdmissionStage::RESERVED) {
        return false;
    }
    admission->simStage_ = SimCapacityAdmissionStage::SENT;
    return true;
}

bool SimResourceBarrier::CancelCapacityNotSent(const SimCapacityLease &lease)
{
    std::lock_guard<std::mutex> guard(simStateMutex_);
    auto *admission = FindCapacityAdmission(lease);
    if (admission == nullptr || admission->simStage_ != SimCapacityAdmissionStage::RESERVED) {
        return false;
    }
    simCapacityAdmissionsByFence_.erase(lease.simFence_);
    return true;
}

std::optional<SimCapacitySettlement> SimResourceBarrier::SettleCapacity(const SimCapacityLease &lease,
    const SimCapacityEvidence &evidence)
{
    std::lock_guard<std::mutex> guard(simStateMutex_);
    auto *admission = FindCapacityAdmission(lease);
    if (admission == nullptr || admission->simStage_ == SimCapacityAdmissionStage::RESERVED ||
        !(evidence.simOriginal_ == lease.simHolder_) || evidence.simEffect_ == SimEffectKnowledge::NotSent) {
        return std::nullopt;
    }
    switch (evidence.simEffect_) {
        case SimEffectKnowledge::ConfirmedApplied:
            // The activation is in effect, so its units move from the admission to the occupant;
            // the lease fence keeps identifying this occupancy until a release names it.
            simCapacityOccupancyByOccupant_.emplace(lease.simOccupant_,
                SimCapacityOccupancyRecord {lease.simFence_, admission->simLease_.simPools_});
            simCapacityAdmissionsByFence_.erase(lease.simFence_);
            return SimCapacitySettlement::HELD;
        case SimEffectKnowledge::ConfirmedNotApplied:
        case SimEffectKnowledge::Rejected:
            // A command that may still run could apply later; keep its units until it ended.
            if (!evidence.simCommandEnded_) {
                return std::nullopt;
            }
            simCapacityAdmissionsByFence_.erase(lease.simFence_);
            return SimCapacitySettlement::RELEASED;
        case SimEffectKnowledge::Unknown:
            admission->simStage_ = SimCapacityAdmissionStage::UNRESOLVED;
            return SimCapacitySettlement::UNRESOLVED;
        case SimEffectKnowledge::NotSent:
            break;
    }
    return std::nullopt;
}

std::optional<uint64_t> SimResourceBarrier::ObserveCapacityOccupancy(SimSlotId occupant,
    const std::vector<SimCapacityPoolKey> &pools, SimRuntimeEpoch epoch)
{
    auto ordered = OrderPools(pools);
    std::lock_guard<std::mutex> guard(simStateMutex_);
    if (epoch != simRuntimeEpoch_ || !simCapacityOccupancyKnown_ || ordered.empty() || !KnowsPools(ordered) ||
        simCapacityOccupancyByOccupant_.count(occupant) != 0 ||
        simNextResourceFence_ == std::numeric_limits<uint64_t>::max()) {
        return std::nullopt;
    }
    if (IsCapacityInFlight(occupant)) {
        // The original admission owns this endpoint's outcome; settle it instead.
        return std::nullopt;
    }
    const auto fence = simNextResourceFence_++;
    simCapacityOccupancyByOccupant_.emplace(occupant, SimCapacityOccupancyRecord {fence, std::move(ordered)});
    return fence;
}

std::optional<uint64_t> SimResourceBarrier::ReadCapacityOccupant(SimSlotId occupant) const
{
    std::lock_guard<std::mutex> guard(simStateMutex_);
    const auto held = simCapacityOccupancyByOccupant_.find(occupant);
    if (held == simCapacityOccupancyByOccupant_.end()) {
        return std::nullopt;
    }
    return held->second.simFence_;
}

bool SimResourceBarrier::ReleaseCapacityOccupancy(const SimCapacityReleaseEvidence &evidence)
{
    std::lock_guard<std::mutex> guard(simStateMutex_);
    const auto held = simCapacityOccupancyByOccupant_.find(evidence.simOccupant_);
    // Only the named occupancy ends: a report about an earlier activation of the same
    // endpoint carries an older fence and leaves the current occupancy in place.
    if (evidence.simEpoch_ != simRuntimeEpoch_ || !evidence.simDeviceInactiveConfirmed_ ||
        held == simCapacityOccupancyByOccupant_.end() || held->second.simFence_ != evidence.simOccupancyFence_) {
        return false;
    }
    simCapacityOccupancyByOccupant_.erase(held);
    return true;
}

std::optional<SimCapacityUsage> SimResourceBarrier::ReadCapacity(const SimCapacityPoolKey &pool) const
{
    std::lock_guard<std::mutex> guard(simStateMutex_);
    if (simCapacityUnitsByPool_.count(pool) == 0) {
        return std::nullopt;
    }
    return CountCapacity(pool);
}

bool SimResourceBarrier::HasUnsettledCapacity() const
{
    std::lock_guard<std::mutex> guard(simStateMutex_);
    return !simCapacityAdmissionsByFence_.empty();
}
} // namespace OHOS::Telephony::MultiSim
