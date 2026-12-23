/*
 * Copyright (c) 2026 multisim contributors.
 * Licensed under the Apache License, Version 2.0.
 */
#include "card/runtime/card_observation_runtime.h"
#include <limits>

namespace OHOS::Telephony::MultiSim {
SimCardObservationRuntime::SimCardObservationRuntime(const SimSlotCatalog &catalog, SimSessionRegistry &sessions,
    SimCardObservationSink &sink, SimRuntimeEpoch epoch)
    : simSlotCatalog_(catalog), simSessionRegistry_(sessions), simResultSink_(sink), simRuntimeEpoch_(epoch) {}

/**
 * @brief Atomically accepts a physical application and retires a verified predecessor.
 *
 * The caller holds `simStateMutex_`. Invalidating the Account observation before
 * registry replacement preserves the ordering needed by consumers of the session.
 */
bool SimCardObservationRuntime::AcceptApplication(const SimSessionRef &session)
{
    const auto &application = session.simApplication_;
    const auto *slot = simSlotCatalog_.Find(application.simSlot_);
    if (!slot || slot->simKind_ != SimEndpointKind::Physical || application.simApplicationKey_.empty() ||
        !simSessionRegistry_.MayPublishVerifiedSession(session) ||
        simSequence_ >= std::numeric_limits<uint64_t>::max() - 1) {
        return false;
    }
    if (simSessionRegistry_.StillCurrent(session)) {
        return true;
    }
    if (const auto previous = simSessionRegistry_.Current(application)) {
        EndSession(*previous);
    }
    return simSessionRegistry_.PublishApplicationSession(session);
}

void SimCardObservationRuntime::EndSession(const SimSessionRef &session)
{
    simResultSink_.AcceptCardSessionInvalidation({session, ++simSequence_});
    simSessionRegistry_.InvalidateForVerifiedReplacement(session);
}

std::optional<SimSessionRef> SimCardObservationRuntime::ObserveCardApplication(
    const SimCardApplicationTarget &application, uint64_t generation)
{
    const SimSessionRef session {simRuntimeEpoch_, application, generation};
    std::lock_guard<std::mutex> guard(simStateMutex_);
    return AcceptApplication(session) ? std::make_optional(session) : std::nullopt;
}

std::optional<SimSessionRef> SimCardObservationRuntime::ObserveVerifiedCard(const SimCardApplicationTarget &application,
    uint64_t generation, const std::string &iccid)
{
    const SimSessionRef session {simRuntimeEpoch_, application, generation};
    if (iccid.empty()) {
        return std::nullopt;
    }
    SimCardDiscoveryObservation observation {session, 0, iccid};
    {
        std::lock_guard<std::mutex> guard(simStateMutex_);
        if (!AcceptApplication(session) || simSessionRegistry_.IdentityPublished(session)) {
            return std::nullopt;
        }
        // Reserve registration and publication sequence in the same serialized
        // domain; Account discovery runs only after the local registry commit.
        observation.simObservationSequence_ = ++simSequence_;
        if (!simResultSink_.RegisterCardDiscoveryObservation(observation)) {
            return std::nullopt;
        }
        if (!simSessionRegistry_.PublishVerifiedSession(session)) {
            return std::nullopt;
        }
    }
    (void)simResultSink_.DiscoverAccount(observation);
    return session;
}

std::optional<SimSessionRef> SimCardObservationRuntime::ReadCurrentApplication(
    const SimCardApplicationTarget &application)
{
    std::lock_guard<std::mutex> guard(simStateMutex_);
    return simSessionRegistry_.Current(application);
}

bool SimCardObservationRuntime::ObservePinLocked(const SimSessionRef &session)
{
    std::lock_guard<std::mutex> guard(simStateMutex_);
    return simSessionRegistry_.ObservePinLocked(session);
}

std::optional<bool> SimCardObservationRuntime::AcceptPinUnlock(const SimSessionRef &session)
{
    std::lock_guard<std::mutex> guard(simStateMutex_);
    return simSessionRegistry_.AcceptPinUnlock(session);
}

std::optional<SimCardLockState> SimCardObservationRuntime::ReadLockState(const SimSessionRef &session)
{
    std::lock_guard<std::mutex> guard(simStateMutex_);
    return simSessionRegistry_.ReadLockState(session);
}

bool SimCardObservationRuntime::StillCurrent(const SimSessionRef &session)
{
    std::lock_guard<std::mutex> guard(simStateMutex_);
    return simSessionRegistry_.StillCurrent(session);
}

bool SimCardObservationRuntime::WithCurrentApplication(const SimSessionRef &session,
    const std::function<bool()> &commit)
{
    // The reference commit executes before the lock can release, providing one
    // authoritative check/use domain for local scope registration and mutation.
    std::lock_guard<std::mutex> guard(simStateMutex_);
    return simSessionRegistry_.StillCurrent(session) && commit();
}

bool SimCardObservationRuntime::PublishRecordIdentity(const SimSessionRef &session, const std::string &full,
    const std::string &decimal,
    const std::function<bool(bool accepted, std::optional<uint64_t> sequence)> &commit)
{
    SimCardDiscoveryObservation observation {session, 0, full};
    {
        std::lock_guard<std::mutex> guard(simStateMutex_);
        if (!simSessionRegistry_.StillCurrent(session)) {
            return false;
        }
        auto matched = simResultSink_.MatchesObservedIdentity(session, full);
        if (matched && !*matched && full != decimal) {
            matched = simResultSink_.MatchesObservedIdentity(session, decimal);
            if (matched.value_or(false)) {
                observation.simIccid_ = decimal;
            }
        }
        if ((matched && !*matched) || full.empty()) {
            return commit(false, std::nullopt);
        }
        if (simSessionRegistry_.IdentityPublished(session)) {
            return commit(matched.value_or(false), std::nullopt);
        }
        if (simSequence_ == std::numeric_limits<uint64_t>::max()) {
            return commit(false, std::nullopt);
        }
        observation.simObservationSequence_ = ++simSequence_;
        if (!commit(true, observation.simObservationSequence_) ||
            !simResultSink_.RegisterCardDiscoveryObservation(observation) ||
            !simSessionRegistry_.PublishVerifiedSession(session)) {
            return false;
        }
    }
    if (!simResultSink_.DiscoverAccount(observation).simObservationAdmitted_) {
        // Another original reservation may own the identity. Revoke only this
        // unadmitted publication so a later Records load can retry.
        std::lock_guard<std::mutex> guard(simStateMutex_);
        if (simSessionRegistry_.StillCurrent(session) &&
            simResultSink_.RevokePendingIdentity(session, observation.simObservationSequence_)) {
            simSessionRegistry_.WithdrawPublishedIdentity(session);
        }
    }
    return true;
}

bool SimCardObservationRuntime::RefreshRecordIdentity(const SimSessionRef &session,
    const std::function<bool(std::optional<uint64_t> &sequence)> &refresh)
{
    std::lock_guard<std::mutex> guard(simStateMutex_);
    std::optional<uint64_t> sequence;
    if (!simSessionRegistry_.StillCurrent(session) || !refresh(sequence)) {
        return false;
    }
    if (sequence && simResultSink_.RevokePendingIdentity(session, *sequence)) {
        simSessionRegistry_.WithdrawPublishedIdentity(session);
    }
    return true;
}

std::function<void(SimPhysicalIccStatus, SimPhysicalCardType)> SimCardObservationRuntime::PrepareStatusRead(
    SimSlotId slot)
{
    std::lock_guard<std::mutex> guard(simStateMutex_);
    const auto source = simSessionRegistry_.PhysicalSource(slot);
    if ((!source && simSessionRegistry_.HasVerifiedSession(slot)) ||
        simSequence_ >= std::numeric_limits<uint64_t>::max() - 1) {
        return {};
    }
    const auto sequence = ++simSequence_;
    return [this, slot, source, sequence](SimPhysicalIccStatus raw, SimPhysicalCardType type) {
        std::lock_guard<std::mutex> lock(simStateMutex_);
        if (!(source == simSessionRegistry_.PhysicalSource(slot))) {
            return;
        }
        if (source && raw == SimPhysicalIccStatus::Absent &&
            simSequence_ == std::numeric_limits<uint64_t>::max()) {
            return;
        }
        const auto accepted = simSessionRegistry_.ObservePhysicalCard(slot, sequence, raw, type, source);
        if (accepted && source && raw == SimPhysicalIccStatus::Absent) {
            EndSession(*source);
        }
    };
}

std::optional<SimPublicCardState> SimCardObservationRuntime::ReadPhysicalState(SimSlotId slot)
{
    std::lock_guard<std::mutex> guard(simStateMutex_);
    const auto state = simSessionRegistry_.ReadPhysicalCard(slot);
    if (state && !state->Present() && simSessionRegistry_.HasVerifiedSession(slot)) {
        return std::nullopt;
    }
    return state ? std::make_optional(state->simState_) : std::nullopt;
}

std::optional<uint64_t> SimCardObservationRuntime::NotifySimSlotsMapping(SimSlotId slot)
{
    std::lock_guard<std::mutex> guard(simStateMutex_);
    const auto source = simSessionRegistry_.PhysicalSource(slot);
    if (!source || simSequence_ >= std::numeric_limits<uint64_t>::max() - 1 ||
        !simSessionRegistry_.ObservePhysicalCard(slot, ++simSequence_, SimPhysicalIccStatus::Absent,
            SimPhysicalCardType::Unknown, source)) {
        return std::nullopt;
    }
    // Publish one ordered event. Neither a late status callback nor another removal may split these effects.
    simResultSink_.AcceptCardSessionInvalidation({*source, ++simSequence_, SimCardInvalidationReason::SlotRemapped});
    simSessionRegistry_.InvalidateForVerifiedReplacement(*source);
    return simSequence_;
}

bool SimCardObservationRuntime::HasVerifiedCard(SimSlotId slot)
{
    std::lock_guard<std::mutex> guard(simStateMutex_);
    return simSessionRegistry_.HasVerifiedSession(slot);
}

bool SimCardObservationRuntime::InvalidateVerifiedCard(const SimSessionRef &session)
{
    std::lock_guard<std::mutex> guard(simStateMutex_);
    if (!simSessionRegistry_.StillCurrent(session) || simSequence_ == std::numeric_limits<uint64_t>::max()) {
        return false;
    }
    EndSession(session);
    return true;
}
} // namespace OHOS::Telephony::MultiSim
