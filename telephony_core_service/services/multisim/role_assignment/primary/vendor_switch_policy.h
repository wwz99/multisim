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

/** @file Role Assignment policy for manager mode reads, EXT projections and deferred Primary routing. */

#ifndef OHOS_TELEPHONY_MULTISIM_ROLE_ASSIGNMENT_VENDOR_SWITCH_POLICY_H
#define OHOS_TELEPHONY_MULTISIM_ROLE_ASSIGNMENT_VENDOR_SWITCH_POLICY_H

#include <atomic>
#include <cstdint>
#include <optional>
#include <variant>

#include "role_assignment/primary/primary_switch_plan.h"
#include "role_assignment/primary/primary_topology_port.h"
#include "role_assignment/primary/radio_execution_port.h"

namespace OHOS::Telephony::MultiSim {
/** @brief Only a Manager initialized with exactly one slot masks reads with DSDS V2. */
enum class SimDsdsReadMode { SINGLE_SLOT, STORED_VALUE };

/**
 * @brief Holds the raw DSDS value for one Manager lifetime, independent of active accounts and Radio.
 * @note Callers own lifecycle admission. No other fact is published with the atomic mode.
 */
class SimDsdsModeState final {
public:
    /**
     * @brief Starts with V2 as the in-memory default.
     * @param[in] mode Read policy derived from the Manager initialization argument.
     */
    explicit SimDsdsModeState(SimDsdsReadMode mode) : simReadMode_(mode) {}
    /** @brief The Manager owns a single mode cell. */
    SimDsdsModeState(const SimDsdsModeState &) = delete;
    /** @brief Prevents replacing the state of a live Manager. */
    SimDsdsModeState &operator=(const SimDsdsModeState &) = delete;
    /** @brief The mode stays bound to its original Manager. */
    SimDsdsModeState(SimDsdsModeState &&) = delete;
    /** @brief Prevents transferring another Manager's mode. */
    SimDsdsModeState &operator=(SimDsdsModeState &&) = delete;

    /**
     * @brief Saves every supplied integer, including unknown vendor values.
     * @param[in] mode Raw DSDS mode from an admitted setter.
     * @return Legacy success after the in-memory store.
     */
    int32_t SetDsdsMode(int32_t mode);

    /**
     * @brief Projects the mode for an admitted reader without changing stored state.
     * @return V2 on a single-slot Manager, otherwise the current raw integer.
     */
    int32_t ReadDsdsMode() const;

private:
    static constexpr int32_t DSDS_V2 = 0;
    const SimDsdsReadMode simReadMode_;
    std::atomic<int32_t> simStoredMode_ {DSDS_V2};
};

/** @brief The standalone M0/M2 call checks the controller before the optional EXT symbol. */
enum class SimM0M2Availability { NO_CONTROLLER, NO_EXTENSION, AVAILABLE };

/**
 * @brief Selects immediate failure or the untouched slot argument to pass to M0/M2 EXT.
 * @param[in] slot Raw caller slot. The standalone operation performs no card or routing check.
 * @param[in] availability Controller and hook availability after Manager admission.
 * @return An immediate Legacy integer, or a slot to forward once with the EXT result returned verbatim.
 * @retval 83886087 Missing controller (LOCAL_PTR_NULL).
 * @retval -1 Missing EXT symbol.
 */
std::variant<int32_t, SimSlotId> PlanM0M2Swap(SimSlotId slot, SimM0M2Availability availability);

/** @brief Presence and product VSIM observations supplied separately from Primary routing. */
struct SimPrimaryGuardFacts {
    bool simCardPresent_;
    bool simHandlingVsim_;
    bool simThreeModemVsim_;
    /** Missing query and a query returning false have different ordinary-switch behavior. */
    std::optional<bool> simVsimDisabling_;
};

/** @brief A Legacy rejection or an ordered branch plan. An accepted plan still requires Owner admission. */
using SimPrimaryGuardResult = std::variant<int32_t, SimPrimarySwitchPlan>;

/**
 * @brief Applies the distinct VSIM and presence checks to the existing Primary branch selection.
 * @param[in] facts Decision facts with vendor mapping resolved by the product boundary.
 * @param[in] guards Card presence and VSIM observations for this request.
 * @return No decision without a Radio domain, otherwise a rejection or the selected switch plan.
 * @retval 83886080 VSIM disallows this branch (ERR_FAIL).
 * @retval 83886104 Presence failed after applicable VSIM checks (NO_SIM_CARD).
 * @warning A plan never authorizes device I/O or a role write by itself.
 */
std::optional<SimPrimaryGuardResult> PlanGuardedPrimarySwitch(const SimPrimaryDecisionFacts &facts,
    const SimPrimaryGuardFacts &guards);

/** @brief Legacy target and replacement readiness timer. The target may be the invalid EXT sentinel. */
struct SimVendorSwitchPlan {
    int32_t simLegacyResult_;
    int32_t simPendingTarget_;
    uint64_t simReadyWaitMs_;
};

/**
 * @brief Projects the two-modem swap result into the deferred target and readiness check.
 * @param[in] plan Presence-checked Primary plan.
 * @param[in] mappedSlot Raw EXT return, or no value when the symbol is missing.
 * @return No projection for other branches. Vendor mapping reports success even for a negative target.
 * @warning The readiness timer replaces the previous one. It neither retries the swap nor confirms device stability.
 */
std::optional<SimVendorSwitchPlan> PlanVendorSwitch(const SimPrimarySwitchPlan &plan,
    std::optional<int32_t> mappedSlot);

/** @brief Facts at a subsequent Primary check, independent of the slot mapping notification flag. */
struct SimPrimaryRecheckFacts {
    bool simSatelliteSupported_;
    bool simSatelliteEnabled_;
    bool simSlotMappingInProgress_;
    bool simUserSet_;
};

/** @brief A deferred check keeps the pending target. Only automatic selection can consume it. */
enum class SimPrimaryRecheckAction { DEFER, CONTINUE_DEFAULT_SELECTION, CONSUME_AS_USER_REQUEST };

/** @brief Delay applies only to DEFER and never counts against the Radio protocol retry budget. */
struct SimPrimaryRecheckPlan {
    SimPrimaryRecheckAction simAction_;
    uint64_t simDelayMs_;
};

/**
 * @brief Decides whether to reschedule the readiness check or use an outstanding vendor target.
 * @param[in] pending Current deferred target, if one remains after earlier checks.
 * @param[in] facts Satellite, mapping and request observations at this check.
 * @return Delay, fall through to ordinary selection, or consume once as a user-marked Primary request.
 * @warning Consumption requires fresh Account and Radio validation before dispatch.
 * @see SelectMappedPrimaryTarget
 */
SimPrimaryRecheckPlan PlanMappedPrimaryCheck(const std::optional<SimVendorSwitchPlan> &pending,
    const SimPrimaryRecheckFacts &facts);

/** @brief Account and Radio identities verified for the mapped destination of the original request. */
struct SimMappedPrimaryTarget {
    SimBindingRef simBinding_;
    SimRadioProtocolMember simRoute_;
};

/**
 * @brief Selects a still-current mapped binding for a subsequent automatic Primary request.
 * @pre The original request is current and neither satellite activity nor slot mapping defers selection.
 * @param[in] pending Readiness intent from the original two-modem swap.
 * @param[in] catalog Product directory of legal slots and Radio domains.
 * @param[in] expected Mapped account and verified route captured for this request.
 * @param[in] current Account's current snapshot for the mapped slot.
 * @param[in] radio Current Radio observation with the native target and route revisions.
 * @return The active binding, or no candidate for a sentinel, stale, incomplete or ambiguous mapping.
 * @note Assignment must revalidate the binding at admission. This function retains no state or device lease.
 */
std::optional<SimBindingRef> SelectMappedPrimaryTarget(const SimVendorSwitchPlan &pending,
    const SimSlotCatalog &catalog, const SimMappedPrimaryTarget &expected, const SimPrimaryTargetFacts &current,
    const SimPrimaryRadioObservation &radio);
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_ROLE_ASSIGNMENT_VENDOR_SWITCH_POLICY_H
