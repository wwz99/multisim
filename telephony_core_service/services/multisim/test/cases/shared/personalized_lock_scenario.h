#ifndef MULTISIM_TEST_PERSONALIZED_LOCK_SCENARIO_H
#define MULTISIM_TEST_PERSONALIZED_LOCK_SCENARIO_H

#include <cstdint>
#include <string>

#include "behavior_trace.h"

namespace SimGuard {
/** @brief Personalization lock raw status ordered as HRilSimState 6..11 (LD-03). */
enum class PersoLock { NetPin, NetPuk, NetSubPin, NetSubPuk, SpPin, SpPuk };
/** @brief Driver action at one personalization-lock checkpoint. */
enum class PersoLockAction { Observe, Repeat, Ready };

/**
 * @brief One named personalization-lock step with the Legacy-measured observed slot.
 *
 * simExpectedObserved_ is the row recorded from SimStateHandle::SimLockStateEscape on the
 * real Legacy entry: presence, public state, raw ICC, card kind, Registry delivery count
 * and the last Registry state/kind/reason (TelephonyLockReason 3..8 for the locks).
 */
struct PersoLockStep {
    const char *simName_;
    PersoLockAction simAction_;
    PersoLock simLock_;
    const char *simExpectedObserved_;
};

/** @brief Legacy-measured facts: network, network subset and service provider PIN/PUK locks. */
inline constexpr PersoLockStep kPersoLockSteps[] = {
    {"ph-net-pin", PersoLockAction::Observe, PersoLock::NetPin, "1,2,6,2,2,2,2,3"},
    {"ph-net-puk", PersoLockAction::Observe, PersoLock::NetPuk, "1,2,7,2,3,2,2,4"},
    {"ph-net-sub-pin", PersoLockAction::Observe, PersoLock::NetSubPin, "1,2,8,2,4,2,2,5"},
    {"ph-net-sub-puk", PersoLockAction::Observe, PersoLock::NetSubPuk, "1,2,9,2,5,2,2,6"},
    {"ph-sp-pin", PersoLockAction::Observe, PersoLock::SpPin, "1,2,10,2,6,2,2,7"},
    {"ph-sp-puk", PersoLockAction::Observe, PersoLock::SpPuk, "1,2,11,2,7,2,2,8"},
    {"repeat-ph-sp-puk", PersoLockAction::Repeat, PersoLock::SpPuk, "1,2,11,2,7,2,2,8"},
    {"ph-ready", PersoLockAction::Ready, PersoLock::SpPuk, "1,4,1,2,8,4,2,0"},
};

/** @brief Raw ICC status and public lock reason of each personalization lock (HRilSimState, TelephonyLockReason). */
struct PersoLockFact {
    const char *simName_;
    PersoLock simLock_;
    int simRaw_;
    int simReason_;
};

inline constexpr PersoLockFact kPersoLockFacts[] = {
    {"ph-net-pin", PersoLock::NetPin, 6, 3},
    {"ph-net-puk", PersoLock::NetPuk, 7, 4},
    {"ph-net-sub-pin", PersoLock::NetSubPin, 8, 5},
    {"ph-net-sub-puk", PersoLock::NetSubPuk, 9, 6},
    {"ph-sp-pin", PersoLock::SpPin, 10, 7},
    {"ph-sp-puk", PersoLock::SpPuk, 11, 8},
};

/** @brief Expected READY neighbour row: untouched throughout the trace. */
inline constexpr const char *PERSO_NEIGHBOR_EXPECTED = "1,4,1,2,1,4,2,0";
/** @brief Observed-slot identity used by both backends. */
inline constexpr const char *PERSO_CURRENT = "perso-current";
/** @brief Neighbour-slot identity that must stay untouched throughout the trace. */
inline constexpr const char *PERSO_NEIGHBOR = "perso-neighbor";
/** @brief Source label of every row; backend_capabilities.json row_sources binds it to this scenario. */
inline constexpr const char *PERSO_ROW_SOURCE = "ObservePersonalizedLock";
/** @brief Digest of the reviewed personalization-lock operations (row names, inputs and states). */
inline constexpr uint64_t PERSO_LOCK_INPUTS = 0x37A84931A7439295ULL;

/**
 * @brief Runs the shared personalization-lock trace for Legacy and Target.
 *
 * Both slots start READY (USIM; slot 1 observed, slot 0 neighbour). The observed
 * slot then walks every personalization lock in table order, repeats the last one
 * (no new Registry output) and returns to READY. Every row is checked against the
 * Legacy-measured expectation on both backends, so a dropped reason on either side
 * fails the same row. Only synchronous projections are captured; fixture observer
 * counters are delivered asynchronously.
 *
 * @param[in] side Backend that owns the driver callbacks.
 * @param[in] act Applies one scheduled step on the observed slot.
 * @param[in] read Returns "presence,state,raw,kind,registryCount,lastState,lastKind,lastReason" for one slot.
 */
template<class Act, class Read>
void ExercisePersonalizedLock(BehaviorSide side, Act act, Read read)
{
    BehaviorTrace trace(side);
    std::string operations;
    for (const auto &step : kPersoLockSteps) {
        act(step);
        operations += std::string(operations.empty() ? "" : " > ") + step.simName_;
        trace.Check(PERSO_ROW_SOURCE, std::string(step.simName_) + "/neighbor", operations,
            PERSO_NEIGHBOR_EXPECTED, read(0));
        trace.Check(PERSO_ROW_SOURCE, std::string(step.simName_) + "/observed", operations,
            step.simExpectedObserved_, read(1));
    }
    trace.Publish(0, PERSO_LOCK_INPUTS);
}

/** @brief Formats one slot snapshot as the comparable row text. */
inline std::string PersoLockRow(int present, int state, int raw, int kind, int registry, int lastState, int lastKind,
    int lastReason)
{
    return std::to_string(present) + "," + std::to_string(state) + "," + std::to_string(raw) + "," +
        std::to_string(kind) + "," + std::to_string(registry) + "," + std::to_string(lastState) + "," +
        std::to_string(lastKind) + "," + std::to_string(lastReason);
}
} // namespace SimGuard
#endif
