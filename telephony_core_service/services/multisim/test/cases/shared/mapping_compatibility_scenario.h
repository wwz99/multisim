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

/*
 * Shared step order and observations of manual slot mapping (P2.1-T02).
 * The per-slot flag is set before the synthesized ABSENT cleanup consumes it,
 * the cleanup keeps the slot-scoped store row and stays on its own slot after
 * a failed write, and both slots resolve held status replies per slot behind
 * the newer-result guard. Each backend supplies a driver around its real
 * production entry; the scenario owns the order, the observed columns and the
 * values recorded from Legacy. It contains no mapping rule.
 */
#ifndef SIM_TEST_MAPPING_COMPATIBILITY_SCENARIO_H
#define SIM_TEST_MAPPING_COMPATIBILITY_SCENARIO_H

#include <string>

#include "behavior_trace.h"

namespace SimGuard {
/** @brief Operation applied through the real mapping entry before one checkpoint. */
enum class MappingCleanupAction { LockCard, FailSlot1Write, ClearSlot0Write, ReenterBoth };

/** @brief One mapping checkpoint with the Legacy value of the observed effect. */
struct MappingCleanupStep {
    const char *simName_;
    MappingCleanupAction simAction_;
    /** Store writes, probe attempts and the compared row columns of one cleanup. */
    const char *simExpected_;
};

/**
 * @brief Per-slot flag consumption with a failed own write, a successful neighbor write and re-entry.
 *
 * The failed write must leave the mapped identity untouched, the successful
 * cleanup clears only its own software-absent slot row, and re-entering the
 * mapping entry on both software-absent slots is rejected without a new write.
 */
inline constexpr MappingCleanupStep g_simMappingCleanup[] = {
    {"locked-card", MappingCleanupAction::LockCard, "main-slot=1 neighbor-slot=0"},
    {"slot1-software-absent-failed-write", MappingCleanupAction::FailSlot1Write,
        "writes=1 attempts=1 row=untouched label=kept neighbor=kept"},
    {"slot0-cleared-after-own-cleanup", MappingCleanupAction::ClearSlot0Write,
        "writes=2 attempts=2 row=cleared other=untouched"},
    {"reentry-both-rejected", MappingCleanupAction::ReenterBoth,
        "reentry=no-sim-card writes=+0 attempts=+0"},
};

/** @brief Digest of the reviewed mapping operations. */
inline constexpr uint64_t MAPPING_CLEANUP_INPUTS = 2999353182454445864ULL;

/**
 * @brief Runs the mapping flag order through one backend and compares every checkpoint.
 *
 * The driver provides CleanupPhase(action), returning the store writes, probe
 * attempts and compared row columns through the real production entry.
 *
 * @param[in] side Backend that owns @p driver.
 * @param[in,out] driver Backend adapter; keeps its production objects alive for the whole scenario.
 */
template<class Driver>
void ExerciseMappingCleanupCompatibility(BehaviorSide side, Driver &driver)
{
    BehaviorTrace trace(side);
    std::string operations;
    for (const auto &step : g_simMappingCleanup) {
        operations += (operations.empty() ? "" : " > ") + std::string(step.simName_);
        trace.Check("CleanupPhase", std::string(step.simName_) + "/effect", operations, step.simExpected_,
            driver.CleanupPhase(step.simAction_));
    }
    trace.Publish(0, MAPPING_CLEANUP_INPUTS);
}

/** @brief Dual-slot mapping operation applied before one checkpoint. */
enum class MappingProtocolStep {
    LateHeldRequests,
    LateSlot0SoftwareAbsent,
    LateSlot1SoftwareAbsent,
    LateSlot0ReadyResolves,
    LateSlot1ReadyResolves,
    NewerHeldRequests,
    NewerSlot0SoftwareAbsent,
    NewerSlot1SoftwareAbsent,
    NewerDeviceAbsentApplied,
    NewerLateReadyIgnored
};

/** @brief One dual-slot checkpoint with the Legacy value of the observed track. */
struct MappingProtocolObservation {
    const char *simName_;
    MappingProtocolStep simStep_;
    /** Observed card state, accepted ICC status and the notification deltas of one phase. */
    const char *simExpected_;
};

/**
 * @brief Both slots on one manual-mapping track with held older-sequence replies.
 *
 * A per-slot NotifySimSlotsMapping pair is the only Legacy entry, each synthesized
 * ABSENT stays slot-local, a held READY reply resolves only the slot that maps,
 * and after a newer device ABSENT applied, the same held reply is rejected.
 */
inline constexpr MappingProtocolObservation g_simDualSlotMapping[] = {
    {"late-hold-both-slots", MappingProtocolStep::LateHeldRequests, "requests=2 replies=0"},
    {"late-slot0-software-absent", MappingProtocolStep::LateSlot0SoftwareAbsent,
        "state=ABSENT kind=unknown iccid=empty accepted=absent registry=+1 observer=+1"},
    {"late-slot1-software-absent", MappingProtocolStep::LateSlot1SoftwareAbsent,
        "state=ABSENT kind=unknown iccid=empty accepted=absent registry=+1 observer=+1"},
    {"late-slot0-ready-resolves", MappingProtocolStep::LateSlot0ReadyResolves,
        "state=READY kind=usim iccid=restored accepted=ready registry=+1 observer=+1 common=+1"},
    {"late-slot1-ready-resolves", MappingProtocolStep::LateSlot1ReadyResolves,
        "state=READY kind=usim iccid=restored accepted=ready registry=+1 observer=+1 common=+1"},
    {"newer-hold-both-slots", MappingProtocolStep::NewerHeldRequests, "requests=2 replies=0"},
    {"newer-slot0-software-absent", MappingProtocolStep::NewerSlot0SoftwareAbsent,
        "state=ABSENT kind=unknown iccid=empty accepted=absent registry=+1 observer=+1"},
    {"newer-slot1-software-absent", MappingProtocolStep::NewerSlot1SoftwareAbsent,
        "state=ABSENT kind=unknown iccid=empty accepted=absent registry=+1 observer=+1"},
    {"newer-device-absent-applied", MappingProtocolStep::NewerDeviceAbsentApplied,
        "absent-replies=2 slot0=kept slot1=kept"},
    {"newer-late-ready-ignored", MappingProtocolStep::NewerLateReadyIgnored,
        "ready-replies=2 slot0=kept slot1=kept events=unchanged"},
};

/** @brief Digest of the reviewed dual-slot operations. */
inline constexpr uint64_t DUAL_SLOT_MAPPING_INPUTS = 16523655355522755193ULL;

/**
 * @brief Runs the dual-slot mapping track through one backend and compares every checkpoint.
 *
 * The driver provides ProtocolPhase(step), returning the observed card state,
 * accepted ICC status and notification deltas through the real production entry.
 *
 * @param[in] side Backend that owns @p driver.
 * @param[in,out] driver Backend adapter; keeps its production objects alive for the whole scenario.
 */
template<class Driver>
void ExerciseDualSlotMappingCompatibility(BehaviorSide side, Driver &driver)
{
    BehaviorTrace trace(side);
    std::string operations;
    for (const auto &observation : g_simDualSlotMapping) {
        operations += (operations.empty() ? "" : " > ") + std::string(observation.simName_);
        trace.Check("ProtocolPhase", std::string(observation.simName_) + "/track", operations,
            observation.simExpected_, driver.ProtocolPhase(observation.simStep_));
    }
    trace.Publish(0, DUAL_SLOT_MAPPING_INPUTS);
}
} // namespace SimGuard
#endif // SIM_TEST_MAPPING_COMPATIBILITY_SCENARIO_H
