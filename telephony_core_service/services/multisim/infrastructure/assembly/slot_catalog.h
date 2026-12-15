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

#ifndef OHOS_TELEPHONY_MULTISIM_FOUNDATION_SLOT_CATALOG_H
#define OHOS_TELEPHONY_MULTISIM_FOUNDATION_SLOT_CATALOG_H

#include <optional>
#include <vector>
#include "infrastructure/sim_identity.h"

namespace OHOS::Telephony::MultiSim {
/** @brief Describes the physical, eSIM, virtual, restricted, or distributed nature of a slot endpoint. */
enum class SimEndpointKind { Physical, EuiccCapable, Virtual, RestrictedPhysical, Distributed, Unknown };
/** @brief Describes the legacy caller visibility policy for a slot. */
enum class SimVisibilityClass { Ordinary, CallerCapabilityRequired, Internal, Unknown };
/**
 * @brief Immutable host-authored routing, capability, radio-domain, and visibility facts for one slot.
 */
struct SimSlotDescriptor {
    SimSlotId simSlot_;
    SimEndpointKind simKind_;
    std::optional<int32_t> simRilInstance_;
    std::optional<SimRadioDomainId> simRadioDomain_;
    SimVisibilityClass simVisibility_;
    bool simMayJoinAtRuntime_;
};
/**
 * @brief Preserves distinct legacy capacity interpretations supplied by the host.
 *
 * Each optional value has an independent contract; callers must not silently collapse product-specific notions of
 * configured, routable, assembled, visible, or radio-stack capacity.
 */
struct SimLegacyCapacityMeasures {
    std::optional<uint32_t> simConfigured_;
    std::optional<uint32_t> simRoutable_;
    std::optional<uint32_t> simAssembled_;
    std::optional<uint32_t> simExternallyVisible_;
    std::optional<uint32_t> simRadioStackSlots_;
};
/**
 * @brief Immutable slot and capacity view assembled once by the host and borrowed by all Target Owners.
 *
 * It contains endpoint capability, not current card/account binding. It is not a manager and must not be updated to
 * reflect live radio allocation or a card-session generation. The host lists every slot a Legacy caller may address,
 * including virtual endpoints, because membership in this catalog is what makes a slot value legal.
 */
class SimSlotCatalog final {
public:
    /**
     * @brief Takes ownership of the host-authored slot and capacity value snapshots.
     * @param[in] slots Slot descriptors; moved into the catalog at construction.
     * @param[in] capacities Independent legacy capacity measures; moved into the catalog.
     */
    SimSlotCatalog(std::vector<SimSlotDescriptor> slots, SimLegacyCapacityMeasures capacities);
    /**
     * @brief Finds an exact slot identity without inferring dense array indexing.
     * @return Borrowed descriptor owned by the catalog, or nullptr when the slot is absent.
     * @note The returned pointer is stable for the catalog's immutable lifetime.
     */
    const SimSlotDescriptor *Find(SimSlotId slot) const;
    /** @return Immutable descriptor list in host-provided order. */
    const std::vector<SimSlotDescriptor> &Slots() const { return simSlots_; }
    /** @return Immutable set of host-authored legacy capacity measures. */
    const SimLegacyCapacityMeasures &Capacities() const { return simCapacities_; }
    /**
     * @brief Reports whether the host configured the Legacy single-slot product mode.
     *
     * Legacy treats one configured slot as a mode switch: default-role queries then answer slot 0 and discovery keeps
     * single-slot role behavior. This is a mode predicate only. Slot legality is catalog membership through Find, and
     * no configured, active or capacity count bounds slot values.
     *
     * @return True only when the configured measure is present and equals one.
     */
    bool IsLegacySingleSlotConfiguration() const;
private:
    const std::vector<SimSlotDescriptor> simSlots_;
    const SimLegacyCapacityMeasures simCapacities_;
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_FOUNDATION_SLOT_CATALOG_H
