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

#ifndef OHOS_TELEPHONY_MULTISIM_TOPOLOGY_API_ACCOUNT_STORE_H
#define OHOS_TELEPHONY_MULTISIM_TOPOLOGY_API_ACCOUNT_STORE_H

#include <optional>
#include <string>
#include <vector>
#include "account/topology_requests.h"
#include "role_assignment/assignment_requests.h"

namespace OHOS::Telephony::MultiSim {
/** @brief Provider patch for one account's display number. */
struct SimAccountNumberPatch {
    SimSubscriptionId simSubscription_;
    std::u16string simNumber_;
};
/** @brief Provider patch for one account's active projection. */
struct SimAccountActivePatch {
    SimSubscriptionId simSubscription_;
    bool simActive_;
};
/** @brief Provider patch for one account's display name. */
struct SimAccountNamePatch {
    SimSubscriptionId simSubscription_;
    std::u16string simName_;
};
/** @brief Provider patch for a label selected by stable ICCID. */
struct SimAccountLabelPatch { SimSubscriptionId simSubscription_; int32_t simLegacyLabel_; std::string simIccid_ {}; };
/** @brief Provider patch for an IMS preference selected by stable ICCID. */
struct SimAccountImsPreferencePatch {
    SimSubscriptionId simSubscription_;
    int32_t simPreference_;
    std::string simIccid_;
};
/** @brief One provider row normalized for the Account reload owner. */
struct SimAccountStorageRow {
    SimSubscriptionId simSubscription_;
    std::string simIccid_;
    std::optional<SimSlotId> simLegacyPosition_;
    std::u16string simName_;
    std::u16string simNumber_;
    bool simActive_;
    std::optional<int32_t> simLegacyLabel_;
    std::optional<int32_t> simImsPreference_;
    uint8_t simValidReloadFields_ {ReloadAllFields};
    bool simIsEsim_ {false}; // Read together with the Provider position, including after the card disappears.
    std::string simOperatorName_ {}; // Provider data independent of the user display name.
};
/**
 * @brief Result of one exact Current or Historical provider load.
 *
 * Completion, the legacy boolean interpretation, and row completeness remain
 * distinct. Role rows came from the same read and cannot be reconstructed from
 * current Role Assignment state.
 */
struct SimAccountLoadResult {
    SimAccountLoadRequest simRequest_;
    int32_t simLegacyResult_;
    bool simComplete_; // The query succeeded and its rows may replace the cache.
    /** Legacy boolean of GetList/GetAllList: result != INVALID_VALUE, also true for some failures. */
    bool simLegacyReturn_;
    std::vector<SimAccountStorageRow> simRows_;
    std::vector<SimStoredAccountRoleFragment> simStoredRoles_; // Role columns of the same query, for Role Assignment.
    std::optional<SimAccountLoadImage> simImage_ {};
    bool simRoleColumnsValid_ {true};
};
/** @brief Distinguishes an exact ICCID match from call failure or no row. */
struct SimAccountIdentityMatch {
    int32_t simLegacyResult_;
    bool simCallFinished_;
    std::optional<SimAccountStorageRow> simExisting_;
};
/** @brief Non-role account fields prepared for one discovery write. */
struct SimAccountDiscoveryFields {
    SimSlotId simLegacyPosition_;
    std::string simIccid_;
    std::optional<int32_t> simLegacyLabel_;
    bool simActive_;
    bool simIsEsim_;
};
/** @brief Columns written by the original discovery Insert/Update operation. */
enum SimDiscoveryColumn : uint16_t {
    DiscoveryIccid = 1 << 0, DiscoveryPosition = 1 << 1, DiscoveryActive = 1 << 2, DiscoveryType = 1 << 3,
    DiscoveryLabel = 1 << 4, DiscoveryVoice = 1 << 5, DiscoverySms = 1 << 6, DiscoveryMain = 1 << 7,
    DiscoveryData = 1 << 8, DiscoveryCardId = 1 << 9
};
/**
 * @brief Account-local plan for one original discovery storage operation.
 *
 * Legacy writes account and role columns of a new card in a single Insert or Update. Role Assignment has therefore
 * already chosen and reserved the role fields here. The store adapter executes the complete plan once and must not
 * select different role values.
 */
struct SimAccountDiscoveryWritePlan {
    SimCardDiscoveryObservation simObservation_;
    uint64_t simExpectedBindingRevision_;
    std::optional<SimSubscriptionId> simExistingSubscription_;
    SimAccountDiscoveryFields simAccountFields_;
    SimAccountRoleFragment simRoleFields_;
    SimDiscoveryCallRef simCall_ {};
    /** @brief Returns the exact column mask represented by this plan. */
    uint16_t Columns() const
    {
        return DiscoveryPosition | DiscoveryActive | DiscoveryType |
            (simExistingSubscription_ ? 0 : DiscoveryIccid | DiscoveryCardId) |
            (simAccountFields_.simLegacyLabel_ ? DiscoveryLabel : 0) |
            (simRoleFields_.simIncludeInStorage_ ? DiscoveryVoice | DiscoverySms | DiscoveryMain | DiscoveryData : 0);
    }
};
/** @brief Per-call evidence for columns known applied and not applied. */
struct SimDiscoveryWriteEvidence {
    SimDiscoveryCallRef simCall_;
    uint16_t simApplied_;
    uint16_t simNotApplied_;
};
/**
 * @brief Original discovery storage result plus independently observed effects.
 *
 * @note A provider error does not imply ConfirmedNotApplied; absent evidence
 *       remains distinct from a confirmed successful or unsuccessful write.
 */
struct SimAccountDiscoveryStoreResult {
    int32_t simLegacyResult_; // Return value of the original Insert/Update; a later read-back never changes it.
    /** Identity assigned by the Provider, never derived from the slot. */
    std::optional<SimSubscriptionId> simAssignedSubscription_;
    bool simWriteConfirmed_;
    bool simCallFinished_;
    SimEffectKnowledge simEffect_;
    std::optional<SimDiscoveryWriteEvidence> simEvidence_ {};
    std::optional<SimStorePosition> simPosition_ {};
};
/**
 * @brief Account-owned fields changed in every stored row belonging to a removed slot.
 *
 * The same legacy Update sets the stored slot position to -1. It never carries role fields.
 */
struct SimAccountRemovalPatch {
    SimSlotId simSlot_;
    std::optional<int32_t> simLegacyLabel_;
    std::optional<bool> simActive_;
};
/**
 * @brief Narrow persistence port consumed only by the Account owner.
 *
 * Writing a row and accepting the new value into the account are two separate steps. The store reports what happened
 * to the row; the Account owner then checks that the card and the field revisions are still the ones it started with.
 * A row can thus be written while the account refuses the value, and an error can leave the row changed.
 * Implementations report call completion and storage effects independently for this reason, and must not claim
 * provider CAS, cross-row atomicity, or ownership of account facts.
 *
 * @note Current and Historical loads retain their original result and retry behavior.
 */
class SimAccountStore {
public:
    /** @brief Destroys the polymorphic store without owning its provider. */
    virtual ~SimAccountStore() = default;
    /**
     * @brief Writes a display-number patch through the legacy store contract.
     * @param[in] patch Target subscription and display number.
     * @return Legacy result and independent write/call completion facts.
     */
    virtual SimAccountStoreWriteResult WriteDisplayNumber(const SimAccountNumberPatch &patch) = 0;
    /** @brief Writes a tracked display number when metadata evidence is supported. */
    virtual SimAccountMetadataOutcome WriteDisplayNumber(const SimAccountMetadataOperation &,
        const SimAccountNumberPatch &)
    { return {-1, true, SimEffectKnowledge::NotSent}; }
    /** @brief Writes the active flag of one account row. */
    virtual SimAccountStoreWriteResult WriteActiveProjection(const SimAccountActivePatch &patch) = 0;
    /** @brief Writes the display name of one account row. */
    virtual SimAccountStoreWriteResult WriteDisplayName(const SimAccountNamePatch &patch) = 0;
    /** @brief Writes the label of one account row. */
    virtual SimAccountStoreWriteResult WriteLabel(const SimAccountLabelPatch &patch) = 0;
    /** @brief Reports whether the overloads that take an operation identity are implemented. */
    virtual bool SupportsMetadata() const { return false; }
    /** @brief Reports whether a pending write to one field leaves the other fields of the row writable. */
    virtual bool HasIndependentMetadataFields() const { return false; }
    /** @brief Writes a tracked display-name field when supported. */
    virtual SimAccountMetadataOutcome WriteDisplayName(const SimAccountMetadataOperation &, const SimAccountNamePatch &)
    { return {-1, true, SimEffectKnowledge::NotSent}; }
    /** @brief Writes a tracked label when supported. */
    virtual SimAccountMetadataOutcome WriteLabel(const SimAccountMetadataOperation &, const SimAccountLabelPatch &)
    { return {-1, true, SimEffectKnowledge::NotSent}; }
    /** @brief Reads retained evidence for an original metadata operation. */
    virtual std::optional<SimAccountMetadataEvidence> ReadMetadataEvidence(const SimAccountMetadataOperation &)
    { return std::nullopt; }
    /** @brief Writes a tracked IMS preference when supported. */
    virtual SimAccountMetadataOutcome WriteImsPreference(const SimAccountMetadataOperation &,
        const SimAccountImsPreferencePatch &)
    { return {-1, true, SimEffectKnowledge::NotSent}; }
    /**
     * @brief Loads one exact Current or Historical account request.
     * @param[in] request Correlated view, attempt, and epoch.
     * @return The original result and normalized row fragments.
     */
    virtual SimAccountLoadResult LoadAccounts(const SimAccountLoadRequest &request) = 0;
    /**
     * @brief Looks up the subscription that the provider already assigned to an ICCID. Never creates a row.
     * @param[in] iccid Stable card identity.
     * @return Result and completion of the query, with the stored row when one exists.
     */
    virtual SimAccountIdentityMatch MatchAccountByIccid(const std::string &iccid) = 0;
    /**
     * @brief Looks up an ICCID for one discovery call; by default the call identity is not recorded.
     * @return Same result as MatchAccountByIccid.
     */
    virtual SimAccountIdentityMatch MatchDiscoveryAccount(SimDiscoveryCallRef, const std::string &iccid)
    { return MatchAccountByIccid(iccid); }
    // These ports can report the original execution, independently of a fresh query or a matching row.
    /** @brief Reports whether the lookup issued for a discovery call has returned. */
    virtual bool DiscoveryMatchReturned(SimDiscoveryCallRef) { return false; }
    /** @brief Reads retained original discovery-write evidence, when available. */
    virtual std::optional<SimAccountDiscoveryStoreResult> ReadDiscoveryEvidence(SimDiscoveryCallRef)
    { return std::nullopt; }
    /**
     * @brief Inserts or updates the row of a discovered account once.
     * @param[in] plan Account and role fields to write together.
     * @return Provider result with the fields known to be written or not written.
     */
    virtual SimAccountDiscoveryStoreResult WriteDiscoveredAccount(const SimAccountDiscoveryWritePlan &plan) = 0;
    /** @brief Writes the fields that mark an account as removed. */
    virtual SimAccountStoreWriteResult WriteRemoval(const SimAccountRemovalPatch &patch) = 0;
    /** @brief Reads the IMS preference by ICCID and distinguishes a failed query, a missing row and a stored value. */
    virtual SimImsPreferenceRead QueryImsPreferenceByIccid(const std::string &) { return {}; }
protected:
    SimAccountStore() = default;
private:
    SimAccountStore(const SimAccountStore &) = delete;
    SimAccountStore &operator=(const SimAccountStore &) = delete;
    SimAccountStore(SimAccountStore &&) = delete;
    SimAccountStore &operator=(SimAccountStore &&) = delete;
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_TOPOLOGY_API_ACCOUNT_STORE_H
