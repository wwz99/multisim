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

#ifndef OHOS_TELEPHONY_MULTISIM_TOPOLOGY_API_LEGACY_ENTRY_H
#define OHOS_TELEPHONY_MULTISIM_TOPOLOGY_API_LEGACY_ENTRY_H

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>
#include "account/account_store.h"
#include "account/topology_requests.h"
#include "infrastructure/assembly/slot_catalog.h"

namespace OHOS::Telephony::MultiSim {
class SimSetShowNumberUseCase;
class SimShowNumberQuery;
class SimActivateUseCase;
class SimTopologyService;

/** @brief Legacy lookup outcomes distinguishing absent card, invalid slot, and unloaded account. */
enum class SimLegacyAccountLookup {
    /** Account projection is present and bound to the queried slot. */
    SUCCESS,
    /** Card reports no physical card for the requested slot. */
    NO_CARD,
    /** Slot index is not addressable by the active cache. */
    SLOT_INVALID,
    /** Physical card is present, but no current Account binding/projection has been loaded yet. */
    NOT_LOADED,
};

/** @brief Compatibility account snapshot projected from Account-owned state for legacy queries. */
struct SimLegacyAccountInfo {
    /** Provider-assigned sparse legacy subscription identity, or -1 when unbound. */
    int32_t simSimId_ {-1};
    /** Legacy logical slot index associated with this snapshot, or -1 when unbound. */
    int32_t simSlotIndex_ {-1};
    /** Current active projection flag. */
    bool simActive_ {false};
    /** User-visible display name from the Account projection. */
    std::u16string simDisplayName_;
    /** User-visible display number; cleared when caller permission is denied. */
    std::u16string simDisplayNumber_;
    /** Optional legacy slot label stored for this account. */
    std::optional<int32_t> simLegacyLabel_;
    /** Historical list ICCID, populated only for callers allowed to see private fields. */
    std::string simIccid_;
    bool simIsEsim_ {false};
    std::string simOperatorName_ {};
};

/** @brief Result of a legacy per-slot account lookup separating status from payload. */
struct SimLegacyAccountLookupResult {
    /** Legacy lookup disposition. */
    SimLegacyAccountLookup simLookup_ {SimLegacyAccountLookup::NO_CARD};
    /** Account snapshot populated only when @c simLookup_ is SimLegacyAccountLookup::SUCCESS. */
    std::optional<SimLegacyAccountInfo> simAccount_;
};

/**
 * @brief Result of legacy internal target-subscription resolution by slot.
 *
 * Mirrors MultiSimController::GetTargetSimId by initializing @c simSimId_ to 0 before slot
 * validation, keeping out-of-range failures distinct from public GetSimId.
 */
struct SimLegacyTargetSimIdResult {
    /** True when the slot resolved to a loaded bound account. */
    bool simValid_ {false};
    /** Resolved subscription identity on success; always 0 on failure. */
    int32_t simSimId_ {0};
};

/** @brief Policy flags controlling which columns a legacy removal update clears in the store. */
struct SimLegacyAccountRemovalOptions {
    /** Writes -1 to the stored legacy label column when true. */
    bool simUpdateLabel_ {true};
    /** Writes active=true to the stored row when true, preserving legacy ForgetAllData semantics. */
    bool simUpdateActive_ {true};
};

inline constexpr int32_t LEGACY_NO_DEFAULT_LABEL = -1;

/**
 * @brief Validate the user-supplied index for both label setters.
 * @param[in] label Requested display index.
 * @return Whether the index is in the inclusive Legacy range.
 */
inline bool IsLegacyLabelIndex(int32_t label)
{
    return label >= 1 && label <= 10;
}

/** @brief Distinguishes new-row defaults from the column mask used when a known card returns. */
enum class SimLegacyDiscoveryWrite { INSERT, UPDATE };

/**
 * @brief Selects the Provider label column using the original insertion or reactivation rules.
 * @param[in] facts Current host layout and card facts.
 * @param[in] iccid Observed identity, including Legacy placeholders.
 * @param[in] write Which Provider operation the ICCID match selected.
 * @return No value to omit the column, -1 for a placeholder, or the physical label to write.
 */
inline std::optional<int32_t> ResolveLegacyDiscoveryLabel(const SimLegacyAccountSlotFacts &facts,
    const std::string &iccid, SimLegacyDiscoveryWrite write)
{
    constexpr int32_t firstLabel = 1;
    constexpr int32_t secondLabel = 2;
    using Layout = SimLegacyAccountSlotFacts::Layout;
    using Position = SimLegacyAccountSlotFacts::Position;
    if (write == SimLegacyDiscoveryWrite::UPDATE && facts.simLegacyPosition_ == Position::Second &&
        facts.simLayout_ != Layout::PhysicalPair) {
        return std::nullopt;
    }
    if (iccid.compare(0, sizeof("emptyiccid") - 1, "emptyiccid") == 0) {
        return LEGACY_NO_DEFAULT_LABEL;
    }
    if (write == SimLegacyDiscoveryWrite::INSERT && facts.simSupportsMep_) {
        if (facts.simIsEsim_) {
            return firstLabel;
        }
        if (facts.simTstsMode_) {
            return facts.simVendorLabel_.value_or(firstLabel);
        }
        const bool firstPhysical = facts.simLayout_ == Layout::PhysicalPair ?
            facts.simLegacyPosition_ == Position::First : facts.simLayout_ == Layout::FirstPhysicalAndEsim;
        return firstPhysical ? firstLabel : secondLabel;
    }
    const bool secondPhysical = (facts.simLegacyPosition_ == Position::First &&
        facts.simLayout_ == Layout::SecondPhysicalAndEsim) ||
        (facts.simLegacyPosition_ == Position::Second && facts.simLayout_ == Layout::PhysicalPair);
    return secondPhysical ? secondLabel : firstLabel;
}

/** @brief Selects the legacy Provider columns for one physical removal. */
inline SimLegacyAccountRemovalOptions ResolveLegacyRemovalOptions(const SimLegacyAccountSlotFacts &facts,
    SimCardInvalidationReason reason, bool hasStoredEsim)
{
    using Position = SimLegacyAccountSlotFacts::Position;
    const bool preserveEsimLabel = facts.simSupportsMep_ ? hasStoredEsim :
        (facts.simIsEsim_ || (facts.simLegacyPosition_ == Position::Second &&
            facts.simLayout_ != SimLegacyAccountSlotFacts::Layout::PhysicalPair));
    const bool clearLabel = (facts.simTstsMode_ && facts.simLegacyPosition_ == Position::Third) ||
        (!facts.simMappingInProgress_ && !preserveEsimLabel && reason != SimCardInvalidationReason::SlotRemapped);
    const bool updateActive = !facts.simMappingInProgress_ && !facts.simPreserveActiveForVsim_;
    return {clearLabel, updateActive};
}

/** @brief Selects whether the legacy lookup includes private fields while resolving an account. */
enum class SimLegacyAccountPrivacy { INCLUDE_PRIVATE_FIELDS, HIDE_PRIVATE_FIELDS };

/** @brief Business disposition of the Historical list query, before IPC or product filtering. */
enum class SimLegacyAccountListResult { SUCCESS, NO_SIM_CARD };

/**
 * @brief Card-owned physical presence predicate for a legacy slot query.
 *
 * The predicate accepts any queried slot and returns false when Card does not recognize it.
 */
using SimPhysicalCardPresenceQuery = std::function<bool(SimSlotId)>;

/**
 * @brief Read-only compatibility query adapter over Account bindings, projections, and Card presence.
 *
 * All references are borrowed for the lifetime of this query helper. It owns no mutable Account or
 * Card state and delegates all identity facts to SimTopologyService and the injected Card predicate.
 */
class SimLegacyAccountQuery final {
public:
    /**
     * @brief Constructs a compatibility query over borrowed Account, catalog, and Card presence facts.
     * @param[in] topology Borrowed Account topology service providing bindings and projections.
     * @param[in] catalog Borrowed immutable slot catalog defining legal slots and iteration order.
     * @param[in] hasPhysicalCard Card-owned predicate reporting physical card presence per slot.
     */
    SimLegacyAccountQuery(const SimTopologyService &topology, const SimSlotCatalog &catalog,
        SimPhysicalCardPresenceQuery hasPhysicalCard);

    /**
     * @brief Reports whether @p slot is in the catalog and holds a physically present card.
     * @param[in] slot Sparse logical slot identity to check.
     * @return True only when the catalog contains @p slot and the Card predicate reports present.
     */
    bool IsValidData(SimSlotId slot) const;

    /**
     * @brief Resolves the first active bound slot matching @p simId in catalog order.
     * @param[in] simId Sparse legacy subscription identity to look up.
     * @return Matching legacy slot index when active and bound; otherwise -1.
     */
    int32_t GetSlotId(int32_t simId) const;

    /**
     * @brief Resolves the bound subscription identity of @p slot via GetSimAccountInfo.
     * @param[in] slot Sparse logical slot identity to query.
     * @param[in] privacy Legacy lookup projection, defaulting to the controller's restricted view.
     * @return Subscription identity for loaded active or inactive accounts; otherwise -1.
     */
    int32_t GetSimId(SimSlotId slot,
        SimLegacyAccountPrivacy privacy = SimLegacyAccountPrivacy::HIDE_PRIVATE_FIELDS) const;

    /**
     * @brief Resolves the internal target subscription identity for @p slot with pre-zeroed output.
     * @param[in] slot Sparse logical slot identity to resolve.
     * @return Valid flag and subscription identity, or `{false, 0}` when the slot is invalid or unbound.
     */
    SimLegacyTargetSimIdResult GetTargetSimId(SimSlotId slot) const;

    /**
     * @brief Reads the current bound account snapshot for @p slot with legacy error precedence.
     * @param[in] slot Sparse logical slot identity to query.
     * @param[in] privacy Controls display number visibility.
     * @return NO_CARD if Card reports no presence, SLOT_INVALID if Account cannot address a present slot,
     * NOT_LOADED if the current account is unavailable, or SUCCESS with the account snapshot.
     */
    SimLegacyAccountLookupResult GetSimAccountInfo(SimSlotId slot, SimLegacyAccountPrivacy privacy) const;

    /**
     * @brief Lists bound accounts with an active Current projection, in catalog order.
     *
     * The list reflects the Account cache. Card presence is queried separately by the per-slot lookup.
     * @param[in] privacy Controls display number visibility for every returned snapshot.
     * @return Ordered list of active bound account snapshots; empty when no active account is bound.
     */
    std::vector<SimLegacyAccountInfo> GetActiveSimAccountInfoList(SimLegacyAccountPrivacy privacy) const;

    /**
     * @brief Lists the cached Historical rows, ordered by subscription ID, including inactive and unbound rows.
     * @param[in] privacy Controls disclosure of both ICCID and display number.
     * @param[out] accounts Replaced on success and preserved when the Historical cache is empty.
     * @return Legacy business disposition of the Historical list read.
     * @retval SimLegacyAccountListResult::SUCCESS The snapshot contained at least one row.
     * @retval SimLegacyAccountListResult::NO_SIM_CARD The snapshot was empty.
     */
    SimLegacyAccountListResult GetAllSimAccountInfoList(SimLegacyAccountPrivacy privacy,
        std::vector<SimLegacyAccountInfo> &accounts) const;

    /**
     * @brief Reads a sparse Historical account snapshot regardless of current slot binding.
     * @param[in] subscription Sparse provider-assigned subscription identity.
     * @param[in] privacy Controls display number visibility for the historical snapshot.
     * @return Historical account snapshot with active slot index (or -1), or std::nullopt when absent.
     */
    std::optional<SimLegacyAccountInfo> ReadHistoricalAccount(SimSubscriptionId subscription,
        SimLegacyAccountPrivacy privacy) const;

private:
    const SimTopologyService &simTopology_;
    const SimSlotCatalog &simCatalog_;
    SimPhysicalCardPresenceQuery simHasPhysicalCard_;
};

/**
 * @brief Computes the 1-based physical slot ordinal used as default legacy label without dense slot math.
 * @param[in] catalog Immutable host-authored slot catalog.
 * @param[in] slot Logical slot identity being discovered.
 * @return 1-based ordinal among physical/restricted-physical catalog slots, or std::nullopt if not physical.
 */
std::optional<int32_t> DefaultLegacyPhysicalSlotLabel(const SimSlotCatalog &catalog, SimSlotId slot);

/**
 * @brief Persists slot removal to the store, clears the Account binding, and reloads both read views.
 *
 * Mirrors legacy RefreshData -> ForgetAllData -> GetListFromDataBase -> GetAllListFromDataBase so
 * the store row, active binding, and Current/Historical views remain consistent.
 *
 * @param[in,out] topology Account topology service owning bindings and read views.
 * @param[in,out] store Account persistence port executing WriteRemoval.
 * @param[in] slot Logical slot whose stored rows are being cleared, with or without a live binding.
 * @param[in] options Removal column flags (label and active state).
 * @return True when the store accepted removal and both views reloaded successfully.
 */
bool ForgetAllData(SimTopologyService &topology, SimAccountStore &store, SimSlotId slot,
    const SimLegacyAccountRemovalOptions &options = {});

/**
 * @brief Delegates the legacy ordinary-activation entry to the Account use case.
 *
 * Compatibility sees only this seam, while the concrete use-case lifetime is
 * owned by Assembly. The function creates no additional runtime object or state.
 *
 * @param[in,out] entry Borrowed activation use-case owner.
 * @param[in] command Original ordinary activation command.
 * @return The original activation request identity issued by the use case.
 */
SimRequestId StartLegacyOrdinaryActivation(SimActivateUseCase &entry, const SimActivateCommand &command);
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_TOPOLOGY_API_LEGACY_ENTRY_H
