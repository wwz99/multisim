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
/**
 * @file Device activation capability and the admission that applies it to activation candidates.
 *
 * The host describes which endpoints and eUICC Ports may hold an activation and
 * which counted pools each one consumes. Device validates that description
 * against the slot catalog, turns a candidate into its complete pool demand and
 * asks SimResourceBarrier for one atomic admission. Account keeps eligibility,
 * the original request and the business commit; Role Assignment keeps role
 * conflicts. Neither owns a maximum count or a resource table.
 */

#ifndef OHOS_TELEPHONY_MULTISIM_DEVICE_RESOURCE_ACTIVATION_CAPACITY_ADMISSION_H
#define OHOS_TELEPHONY_MULTISIM_DEVICE_RESOURCE_ACTIVATION_CAPACITY_ADMISSION_H

#include <cstdint>
#include <optional>
#include <string>
#include <vector>
#include "card/esim/profile_requests.h"
#include "device/resource/resource_barrier.h"
#include "infrastructure/assembly/slot_catalog.h"

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Classifies the device limit a capacity pool models.
 *
 * The kind is descriptive: admission counts every pool the same way. Product
 * policy decides which pools exist and how many units each one has.
 */
enum class SimActivationPoolKind {
    ACTIVE_SUBSCRIPTIONS, // Simultaneous active subscriptions across a set of endpoints.
    EUICC_PORT,           // One eUICC Port that can carry one enabled Profile.
    SHARED_INTERFACE,     // A card interface or switch shared by several endpoints.
    RADIO_STACK,          // A modem protocol stack or Radio domain.
    PRODUCT_POLICY,       // Any other product limit expressed as counted units.
};

/** @brief Declares one counted pool and its simultaneous units. */
struct SimActivationPool {
    /** Pool identity used by endpoint and Port demands. */
    SimCapacityPoolKey simPool_;
    /** Device limit this pool models. */
    SimActivationPoolKind simKind_;
    /** Simultaneous activations the pool admits; zero means none. */
    uint32_t simUnits_;
};

/**
 * @brief Declares that one catalog endpoint may hold an activation and which pools it consumes.
 *
 * An endpoint that has no demand cannot be activated, which keeps unknown
 * capability closed instead of assuming an unlimited endpoint. Whether an
 * activation must name an eUICC Port is part of the declared capability, not
 * inferred from the endpoint kind or slot value.
 */
struct SimActivationEndpointDemand {
    /** Catalog endpoint; never derived from a count or an index. */
    SimSlotId simEndpoint_;
    /** Pools every activation on this endpoint consumes. */
    std::vector<SimCapacityPoolKey> simPools_;
    /**
     * True when every activation on this endpoint goes through a declared Port. False lets a
     * candidate without a route consume only the endpoint pools, for an endpoint that may also
     * hold a removable card; a candidate with a route still adds its Port pools.
     */
    bool simRequiresPortRoute_;
};

/**
 * @brief Declares one verified eUICC Port and the endpoints and pools it serves.
 *
 * A candidate that activates through a Port names it with SimVerifiedPortRoute.
 * The Port must list the candidate endpoint and carry the same route revision;
 * its pools are added to the endpoint's pools. Ports serve only eUICC-capable
 * catalog endpoints.
 */
struct SimActivationPortDeclaration {
    /** Verified physical eUICC endpoint domain. */
    std::string simPhysicalEuiccDomain_;
    /** Product-defined Port index within the domain. */
    int32_t simPortIndex_;
    /** Route revision that a candidate route must match. */
    uint64_t simRouteRevision_;
    /** Logical endpoints this Port may serve. */
    std::vector<SimSlotId> simEndpoints_;
    /** Pools an activation through this Port consumes in addition to the endpoint pools. */
    std::vector<SimCapacityPoolKey> simPools_;
};

/**
 * @brief Host-authored activation capability of one device.
 *
 * Capacity, legal combinations and mutual exclusion are all expressed as unit
 * demands on counted pools: a total limit is a pool shared by every endpoint, a
 * mutually exclusive pair shares a one-unit pool, and a different legal
 * combination with the same total is a different pool layout. Requirements that
 * are not packing limits, for example one activation requiring another, are
 * outside this contract and need an architecture change.
 */
struct SimActivationCapability {
    /** Declared pools; names must be unique. */
    std::vector<SimActivationPool> simPools_;
    /** Endpoints that may be activated; each endpoint appears at most once. */
    std::vector<SimActivationEndpointDemand> simEndpoints_;
    /** Verified eUICC Ports; each domain and index pair appears at most once. */
    std::vector<SimActivationPortDeclaration> simPorts_;
};

/** @brief Names one activation attempt in device terms. */
struct SimActivationCandidate {
    /** Logical endpoint that would hold the activation. */
    SimSlotId simEndpoint_;
    /** Verified Port route; required when the endpoint demand requires one, refused where no Port serves. */
    std::optional<SimVerifiedPortRoute> simPortRoute_;
};

/**
 * @brief Explains an activation admission or evaluation.
 *
 * Reasons before CAPACITY_CHECKING are permanent for the current capability and
 * catalog. CAPACITY_CHECKING, ALREADY_IN_FLIGHT and CAPACITY_EXHAUSTED can change
 * once occupancy changes. ALREADY_ACTIVE is a confirmed occupant.
 */
enum class SimActivationAdmissionReason {
    ADMITTED,                 // A lease was reserved, or an evaluation found no refusal.
    INVALID_REQUEST,          // Invalid requester, foreign epoch or exhausted fences.
    CAPABILITY_UNKNOWN,       // No valid capability is installed, so nothing is admitted.
    ENDPOINT_UNKNOWN,         // The endpoint is not in the slot catalog.
    ENDPOINT_NOT_ACTIVATABLE, // The capability declares no demand for the endpoint.
    PORT_ROUTE_REQUIRED,      // The endpoint demand requires a verified Port route and none was given.
    PORT_ROUTE_UNEXPECTED,    // A Port route was supplied for an endpoint that no declared Port serves.
    PORT_ROUTE_UNKNOWN,       // The route names no declared Port serving this endpoint.
    PORT_ROUTE_STALE,         // The route revision differs from the declared Port.
    CAPACITY_CHECKING,        // Startup occupancy is not yet known.
    ALREADY_ACTIVE,           // The endpoint already holds confirmed capacity.
    ALREADY_IN_FLIGHT,        // The endpoint already owns an unsettled admission.
    CAPACITY_EXHAUSTED,       // A pool has no free unit; see the limiting pool.
};

/** @brief Result of one activation admission or evaluation. */
struct SimActivationAdmissionDecision {
    /** Outcome and refusal reason. */
    SimActivationAdmissionReason simReason_;
    /** Exhausted pool for CAPACITY_EXHAUSTED; otherwise empty. */
    std::optional<SimCapacityPoolKey> simLimitingPool_;
    /** Reserved lease; present only when Admit returned ADMITTED. */
    std::optional<SimCapacityLease> simLease_;
};

/**
 * @brief Startup evidence of the endpoints the device keeps active.
 *
 * Each candidate is resolved through the same capability rules as an admission,
 * so startup and later admissions count the same pools.
 */
struct SimActivationInitialEvidence {
    /** Epoch of the runtime that obtained this evidence. */
    SimRuntimeEpoch simEpoch_;
    /** True only when no earlier activation or deactivation command can still change occupancy. */
    bool simNoPriorActivationCanContinue_;
    /** Endpoints the device reports as active, with the Port route when one applies. */
    std::vector<SimActivationCandidate> simActiveCandidates_;
};

/**
 * @brief Applies the device activation capability to activation candidates.
 *
 * Counting active accounts before an activation is not enough: two requests that run in parallel would both see the
 * last free unit, and an activation whose result is still unknown would not be counted at all. Admit therefore checks
 * and reserves under one lock, and the reservation lives until the device result settles it:
 *
 *     Evaluate          answers "could this be activated now" and reserves nothing
 *     Admit             reserves one unit in every pool, or returns the reason for the refusal
 *     MarkCapacitySent  is called just before the activation command leaves the module
 *     SettleCapacity    applied: the endpoint keeps the units; not applied: they return; unknown: they stay reserved
 *     ReleaseCapacityOccupancy  returns the units once the device reports the endpoint inactive
 *
 * Read-only evaluation and atomic admission share one resolution path; only
 * Admit reserves units, through SimResourceBarrier::AcquireCapacity. The
 * settlement of a lease (sent, applied, not applied, unknown, cancelled) and the
 * release of a confirmed occupant are recorded on the barrier by the caller that
 * owns the activation command; no production caller admits yet.
 *
 * @note All counts live in the borrowed barrier, which serializes them. The
 *       capability is written only by RegisterCapability during assembly, before
 *       the module is shared, and is read-only afterwards. Assembly owns this
 *       object, the barrier and the catalog, and destroys them together.
 */
class SimActivationCapacityAdmission final {
public:
    /**
     * @brief Binds the borrowed barrier and catalog to one host capability.
     * @param[in,out] barrier Device barrier that stores pools and admissions; must outlive this object.
     * @param[in] catalog Immutable slot catalog; must outlive this object.
     * @param[in] capability Host description; no value means unknown capability.
     */
    SimActivationCapacityAdmission(SimResourceBarrier &barrier, const SimSlotCatalog &catalog,
        std::optional<SimActivationCapability> capability);
    /**
     * @brief Validates the capability against the catalog and registers its pools.
     * @return True when no capability is installed, or when a consistent capability was registered.
     * @retval false Duplicate or undeclared pools, endpoints outside the catalog, duplicate demands,
     *         Ports serving endpoints without eUICC capability, an endpoint requiring a Port that no
     *         Port serves, or a barrier registration failure.
     * @post On failure the capability is treated as unknown and admits nothing.
     */
    bool RegisterCapability();
    /**
     * @brief Opens admission with the active endpoints reported at startup.
     * @param[in] evidence Same-epoch startup evidence.
     * @return True when every active candidate resolves under the capability and the barrier accepted it.
     */
    bool AcceptInitialOccupancy(const SimActivationInitialEvidence &evidence);
    /**
     * @brief Explains whether a candidate could be admitted now, without reserving anything.
     * @param[in] candidate Endpoint and optional Port route.
     * @return The first refusal, or ADMITTED without a lease.
     * @warning The answer is advisory. A caller must not treat it as permission; only Admit grants units.
     */
    SimActivationAdmissionDecision Evaluate(const SimActivationCandidate &candidate) const;
    /**
     * @brief Atomically reserves the candidate's complete pool demand for one activation command.
     * @param[in] candidate Endpoint and optional Port route.
     * @param[in] requester Original request step that will submit and settle the command.
     * @return ADMITTED with a lease, or the refusal and limiting pool.
     * @post On ADMITTED the caller must mark the lease sent, cancel it as not sent, or settle it.
     */
    SimActivationAdmissionDecision Admit(const SimActivationCandidate &candidate, SimStepRef requester);
    /**
     * @brief Records an activation the device established without a local admission.
     * @param[in] candidate Endpoint and Port route the device reports as active.
     * @param[in] epoch Runtime epoch of the observation.
     * @return The occupancy fence a later release must name, or no value when the candidate does
     *         not resolve or the barrier refused the occupant.
     */
    std::optional<uint64_t> ObserveActiveEndpoint(const SimActivationCandidate &candidate, SimRuntimeEpoch epoch);
    /** @return True while any activation admission is reserved, sent or unresolved. */
    bool HasUnsettledAdmissions() const;
    /** @return True when a capability is installed and was not rejected by RegisterCapability. */
    bool HasCapability() const { return simActivationCapability_.has_value(); }
private:
    /** @brief Complete pool demand of a candidate, or the reason it has none. */
    struct SimActivationDemand {
        /** Sorted, distinct pools; empty when a reason is set. */
        std::vector<SimCapacityPoolKey> simPools_;
        /** Permanent refusal found while resolving the candidate. */
        std::optional<SimActivationAdmissionReason> simRefusal_;
    };
    /**
     * @brief Resolves a candidate to its complete pool demand.
     * @param[in] candidate Endpoint and optional Port route.
     * @return The demand, or the first permanent refusal.
     */
    SimActivationDemand ResolveDemand(const SimActivationCandidate &candidate) const;
    /**
     * @brief Checks every capability rule that depends on the catalog.
     * @return True when the capability is internally consistent and matches the catalog.
     */
    bool IsCapabilityConsistent() const;
    /** Borrowed barrier that serializes every count. */
    SimResourceBarrier &simResourceBarrier_;
    /** Borrowed immutable catalog that defines legal endpoints and their kinds. */
    const SimSlotCatalog &simSlotCatalog_;
    /** Host capability; reset when validation fails so that nothing is admitted. */
    std::optional<SimActivationCapability> simActivationCapability_;
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_DEVICE_RESOURCE_ACTIVATION_CAPACITY_ADMISSION_H
