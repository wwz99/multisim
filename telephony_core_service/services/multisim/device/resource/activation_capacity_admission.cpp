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
#include "device/resource/activation_capacity_admission.h"
#include <algorithm>
#include <set>
#include <utility>

namespace OHOS::Telephony::MultiSim {
namespace {
/**
 * @brief Maps a barrier refusal to the activation reason reported to callers.
 * @param[in] refusal Barrier refusal for a resolved pool demand.
 * @return The matching activation reason.
 */
SimActivationAdmissionReason ToActivationReason(SimCapacityRefusal refusal)
{
    switch (refusal) {
        case SimCapacityRefusal::INVALID_REQUEST: return SimActivationAdmissionReason::INVALID_REQUEST;
        // Validation guarantees every demanded pool was registered, so an unknown pool
        // can only mean that registration failed and the capability is not usable.
        case SimCapacityRefusal::UNKNOWN_POOL: return SimActivationAdmissionReason::CAPABILITY_UNKNOWN;
        case SimCapacityRefusal::CAPACITY_CHECKING: return SimActivationAdmissionReason::CAPACITY_CHECKING;
        case SimCapacityRefusal::OCCUPANT_HELD: return SimActivationAdmissionReason::ALREADY_ACTIVE;
        case SimCapacityRefusal::OCCUPANT_IN_FLIGHT: return SimActivationAdmissionReason::ALREADY_IN_FLIGHT;
        case SimCapacityRefusal::POOL_EXHAUSTED: return SimActivationAdmissionReason::CAPACITY_EXHAUSTED;
    }
    return SimActivationAdmissionReason::INVALID_REQUEST;
}

/**
 * @brief Builds the decision reported for one barrier answer.
 * @param[in] admission Barrier admission or evaluation.
 * @return ADMITTED with the optional lease, or the mapped refusal and limiting pool.
 */
SimActivationAdmissionDecision ToDecision(SimCapacityAdmission admission)
{
    if (admission.simRefusal_) {
        return {ToActivationReason(*admission.simRefusal_), std::move(admission.simLimitingPool_), std::nullopt};
    }
    return {SimActivationAdmissionReason::ADMITTED, std::nullopt, std::move(admission.simLease_)};
}
} // namespace

SimActivationCapacityAdmission::SimActivationCapacityAdmission(SimResourceBarrier &barrier,
    const SimSlotCatalog &catalog, std::optional<SimActivationCapability> capability)
    : simResourceBarrier_(barrier), simSlotCatalog_(catalog), simActivationCapability_(std::move(capability))
{
}

/**
 * @brief Checks pool, endpoint and Port declarations against each other and the catalog.
 *
 * Every referenced pool must be declared once, every endpoint must exist in the
 * catalog and appear once, every Port must serve only eUICC-capable catalog
 * endpoints, and an endpoint that requires a Port must be served by one.
 * Endpoint kinds are not otherwise restricted: whether a physical, virtual or
 * restricted endpoint may be activated is product policy, expressed by
 * declaring or omitting its demand.
 */
bool SimActivationCapacityAdmission::IsCapabilityConsistent() const
{
    const auto &capability = *simActivationCapability_;
    std::set<SimCapacityPoolKey> declared;
    for (const auto &pool : capability.simPools_) {
        if (pool.simPool_.simPoolName_.empty() || !declared.insert(pool.simPool_).second) {
            return false;
        }
    }
    const auto knownPools = [&declared](const std::vector<SimCapacityPoolKey> &pools) {
        const std::set<SimCapacityPoolKey> distinct(pools.begin(), pools.end());
        return distinct.size() == pools.size() && std::all_of(pools.begin(), pools.end(),
            [&declared](const SimCapacityPoolKey &pool) { return declared.count(pool) != 0; });
    };
    std::set<SimSlotId> endpoints;
    for (const auto &demand : capability.simEndpoints_) {
        if (simSlotCatalog_.Find(demand.simEndpoint_) == nullptr || !endpoints.insert(demand.simEndpoint_).second ||
            demand.simPools_.empty() || !knownPools(demand.simPools_)) {
            return false;
        }
    }
    std::set<std::pair<std::string, int32_t>> ports;
    std::set<SimSlotId> served;
    for (const auto &port : capability.simPorts_) {
        if (port.simPhysicalEuiccDomain_.empty() || port.simEndpoints_.empty() || !knownPools(port.simPools_) ||
            !ports.emplace(port.simPhysicalEuiccDomain_, port.simPortIndex_).second) {
            return false;
        }
        for (const auto endpoint : port.simEndpoints_) {
            const auto *descriptor = simSlotCatalog_.Find(endpoint);
            if (descriptor == nullptr || descriptor->simKind_ != SimEndpointKind::EuiccCapable) {
                return false;
            }
            served.insert(endpoint);
        }
    }
    return std::none_of(capability.simEndpoints_.begin(), capability.simEndpoints_.end(),
        [&served](const SimActivationEndpointDemand &demand) {
            return demand.simRequiresPortRoute_ && served.count(demand.simEndpoint_) == 0;
        });
}

bool SimActivationCapacityAdmission::RegisterCapability()
{
    if (!simActivationCapability_) {
        return true;
    }
    if (!IsCapabilityConsistent()) {
        // An inconsistent description must not be guessed into a usable one.
        simActivationCapability_.reset();
        return false;
    }
    for (const auto &pool : simActivationCapability_->simPools_) {
        if (!simResourceBarrier_.RegisterCapacityPool(pool.simPool_, pool.simUnits_)) {
            simActivationCapability_.reset();
            return false;
        }
    }
    return true;
}

/**
 * @brief Resolves endpoint membership, Port route and the complete pool demand.
 *
 * The declared endpoint demand decides whether a Port route is required. A
 * supplied route must name a declared Port that serves the endpoint with the
 * same route revision; its Port pools join the endpoint pools.
 */
SimActivationCapacityAdmission::SimActivationDemand SimActivationCapacityAdmission::ResolveDemand(
    const SimActivationCandidate &candidate) const
{
    if (!simActivationCapability_) {
        return {{}, SimActivationAdmissionReason::CAPABILITY_UNKNOWN};
    }
    if (simSlotCatalog_.Find(candidate.simEndpoint_) == nullptr) {
        return {{}, SimActivationAdmissionReason::ENDPOINT_UNKNOWN};
    }
    const auto &endpoints = simActivationCapability_->simEndpoints_;
    const auto demand = std::find_if(endpoints.begin(), endpoints.end(),
        [&candidate](const SimActivationEndpointDemand &entry) {
            return entry.simEndpoint_ == candidate.simEndpoint_;
        });
    if (demand == endpoints.end()) {
        return {{}, SimActivationAdmissionReason::ENDPOINT_NOT_ACTIVATABLE};
    }
    std::set<SimCapacityPoolKey> pools(demand->simPools_.begin(), demand->simPools_.end());
    if (!candidate.simPortRoute_ && demand->simRequiresPortRoute_) {
        return {{}, SimActivationAdmissionReason::PORT_ROUTE_REQUIRED};
    }
    if (candidate.simPortRoute_) {
        const auto &route = *candidate.simPortRoute_;
        const auto &ports = simActivationCapability_->simPorts_;
        const auto serves = [&candidate](const SimActivationPortDeclaration &entry) {
            return std::find(entry.simEndpoints_.begin(), entry.simEndpoints_.end(), candidate.simEndpoint_) !=
                entry.simEndpoints_.end();
        };
        if (std::none_of(ports.begin(), ports.end(), serves)) {
            return {{}, SimActivationAdmissionReason::PORT_ROUTE_UNEXPECTED};
        }
        const auto port = std::find_if(ports.begin(), ports.end(), [&route, &serves](const auto &entry) {
            return entry.simPhysicalEuiccDomain_ == route.simPhysicalEuiccDomain_ &&
                entry.simPortIndex_ == route.simPortIndex_ && serves(entry);
        });
        if (port == ports.end()) {
            return {{}, SimActivationAdmissionReason::PORT_ROUTE_UNKNOWN};
        }
        if (port->simRouteRevision_ != route.simRouteRevision_) {
            return {{}, SimActivationAdmissionReason::PORT_ROUTE_STALE};
        }
        pools.insert(port->simPools_.begin(), port->simPools_.end());
    }
    return {{pools.begin(), pools.end()}, std::nullopt};
}

bool SimActivationCapacityAdmission::AcceptInitialOccupancy(const SimActivationInitialEvidence &evidence)
{
    SimInitialCapacityEvidence occupancy {evidence.simEpoch_, evidence.simNoPriorActivationCanContinue_, {}};
    for (const auto &candidate : evidence.simActiveCandidates_) {
        auto demand = ResolveDemand(candidate);
        // An active endpoint the capability cannot place would make every count wrong,
        // so startup fails closed instead of ignoring it.
        if (demand.simRefusal_ || !occupancy.simConfirmedOccupants_.emplace(candidate.simEndpoint_,
            std::move(demand.simPools_)).second) {
            return false;
        }
    }
    return simResourceBarrier_.AcceptInitialCapacityOccupancy(occupancy);
}

SimActivationAdmissionDecision SimActivationCapacityAdmission::Evaluate(const SimActivationCandidate &candidate) const
{
    const auto demand = ResolveDemand(candidate);
    if (demand.simRefusal_) {
        return {*demand.simRefusal_, std::nullopt, std::nullopt};
    }
    return ToDecision(simResourceBarrier_.EvaluateCapacity(demand.simPools_, candidate.simEndpoint_));
}

SimActivationAdmissionDecision SimActivationCapacityAdmission::Admit(const SimActivationCandidate &candidate,
    SimStepRef requester)
{
    const auto demand = ResolveDemand(candidate);
    if (demand.simRefusal_) {
        return {*demand.simRefusal_, std::nullopt, std::nullopt};
    }
    // Resolution uses only immutable capability and catalog facts; the count check
    // and the reservation happen together inside the barrier.
    return ToDecision(simResourceBarrier_.AcquireCapacity(demand.simPools_, candidate.simEndpoint_, requester));
}

std::optional<uint64_t> SimActivationCapacityAdmission::ObserveActiveEndpoint(const SimActivationCandidate &candidate,
    SimRuntimeEpoch epoch)
{
    const auto demand = ResolveDemand(candidate);
    if (demand.simRefusal_) {
        return std::nullopt;
    }
    return simResourceBarrier_.ObserveCapacityOccupancy(candidate.simEndpoint_, demand.simPools_, epoch);
}

bool SimActivationCapacityAdmission::HasUnsettledAdmissions() const
{
    return simResourceBarrier_.HasUnsettledCapacity();
}
} // namespace OHOS::Telephony::MultiSim
