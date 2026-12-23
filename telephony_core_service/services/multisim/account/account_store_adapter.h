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

/** @file Adapts discovery and supported metadata fields to the original Provider operations. */

#ifndef OHOS_TELEPHONY_MULTISIM_TOPOLOGY_ADAPTERS_ACCOUNT_STORE_ADAPTER_H
#define OHOS_TELEPHONY_MULTISIM_TOPOLOGY_ADAPTERS_ACCOUNT_STORE_ADAPTER_H

#include <functional>
#include <string_view>
#include <utility>
#include "account/account_store.h"

namespace OHOS::Telephony { class SimRdbHelper; }
namespace OHOS::Telephony::MultiSim {
/**
 * @brief Loads provider rows through the legacy SimRdbHelper implementation.
 * @return The exact request correlation, legacy result, and normalized rows.
 */
SimAccountLoadResult LoadLegacyAccounts(OHOS::Telephony::SimRdbHelper &store,
    const SimAccountLoadRequest &request);
/** @brief Matches an existing provider row by ICCID through the legacy helper. */
SimAccountIdentityMatch MatchLegacyAccountByIccid(OHOS::Telephony::SimRdbHelper &store,
    const std::string &iccid);
/** @brief Executes the prepared discovery plan through the legacy helper. */
SimAccountDiscoveryStoreResult WriteLegacyDiscoveredAccount(OHOS::Telephony::SimRdbHelper &store,
    const SimAccountDiscoveryWritePlan &plan);
/** @brief Applies the prepared Account removal columns through the Legacy slot update. */
SimAccountStoreWriteResult WriteLegacyAccountRemoval(OHOS::Telephony::SimRdbHelper &store,
    const SimAccountRemovalPatch &patch);
/** @brief Type-safe values accepted by the metadata provider boundary. */
using SimAccountMetadataValue = std::variant<std::u16string, int32_t>;
/**
 * @brief Narrow provider port for tracked Account metadata writes and queries.
 *
 * Implementations preserve original operation correlation and do not infer a
 * successful write from a later matching query.
 */
class SimAccountMetadataProviderPort {
public:
    /** @brief Destroys the borrowed provider port. */
    virtual ~SimAccountMetadataProviderPort() = default;
    /** @brief Reports whether separate metadata fields can be observed independently. */
    virtual bool HasIndependentMetadataFields() const = 0;
    /**
     * @brief Updates one provider field under the original operation identity.
     *
     * The first, unnamed declaration input is the operation identity retained
     * by the provider implementation for correlation and later evidence lookup.
     *
     * @param[in] uri Provider URI selected by the adapter.
     * @param[in] predicateColumn Provider column used to select the original row.
     * @param[in] predicateValue Value that identifies the row in the predicate column.
     * @param[in] field Provider field to replace.
     * @param[in] value Typed replacement value encoded for that field.
     * @return The provider outcome with its actual effect knowledge preserved.
     */
    virtual SimAccountMetadataOutcome UpdateAccountField(const SimAccountMetadataOperation &, std::string_view uri,
        std::string_view predicateColumn, const std::string &predicateValue, std::string_view field,
        const SimAccountMetadataValue &value) = 0;
    // A found row can carry the original UNKNOWN value. Query results never attribute a write.
    /** @brief Queries one metadata field while preserving failure and no-row states. */
    virtual SimImsPreferenceRead QueryAccountField(std::string_view, std::string_view,
        const std::string &, std::string_view) { return {}; }
    /** @brief Reads retained evidence for the exact operation, if available. */
    virtual std::optional<SimAccountMetadataEvidence> ReadMetadataEvidence(const SimAccountMetadataOperation &) = 0;
};
// The platform port encodes the typed value in the original DataShare values bucket.

/**
 * @brief Adapts legacy discovery and metadata provider ports to SimAccountStore.
 *
 * All pointers are borrowed for the adapter's lifetime. The adapter translates
 * prepared requests; it owns no account state and does not decide binding or
 * role outcomes.
 */
class SimAccountStoreAdapter final : public SimAccountStore {
public:
    /**
     * @brief Builds an adapter around the native database helper and optional native removal preparation.
     * @param[in] legacyStore Helper borrowed for the adapter's lifetime.
     * @param[in] prepareRemoval Consumes native slot-remapping state before the original write, or rejects it.
     */
    explicit SimAccountStoreAdapter(SimRdbHelper &legacyStore,
        std::function<bool(SimSlotId)> prepareRemoval = {})
        : simLegacy_ {&legacyStore, LoadLegacyAccounts, MatchLegacyAccountByIccid, WriteLegacyDiscoveredAccount,
            WriteLegacyAccountRemoval}, simPrepareRemoval_(std::move(prepareRemoval)) {}
    /** @brief Builds an adapter around independent discovery and metadata ports. */
    SimAccountStoreAdapter(SimAccountStore &discovery, SimAccountMetadataProviderPort &metadata)
        : simDiscovery_(&discovery), simMetadata_(&metadata) {}
    /** @brief Reports whether a tracked metadata provider is configured. */
    bool SupportsMetadata() const override { return simMetadata_ != nullptr; }
    /** @brief Reports whether configured metadata fields are independent. */
    bool HasIndependentMetadataFields() const override
    { return simMetadata_ && simMetadata_->HasIndependentMetadataFields(); }
    /** @brief Writes a tracked display name through the metadata provider. */
    SimAccountMetadataOutcome WriteDisplayName(const SimAccountMetadataOperation &,
        const SimAccountNamePatch &) override;
    /** @brief Writes a tracked label through the metadata provider. */
    SimAccountMetadataOutcome WriteLabel(const SimAccountMetadataOperation &, const SimAccountLabelPatch &) override;
    /** @brief Reads evidence from the metadata provider for the original operation. */
    std::optional<SimAccountMetadataEvidence> ReadMetadataEvidence(const SimAccountMetadataOperation &) override;
    /** @brief Rejects the untracked legacy display-number route. */
    SimAccountStoreWriteResult WriteDisplayNumber(const SimAccountNumberPatch &patch) override;
    /** @brief Writes a tracked display number through the metadata provider. */
    SimAccountMetadataOutcome WriteDisplayNumber(const SimAccountMetadataOperation &,
        const SimAccountNumberPatch &) override;
    /** @brief Rejects the not-yet-implemented active projection route. */
    SimAccountStoreWriteResult WriteActiveProjection(const SimAccountActivePatch &patch) override;
    /** @brief Rejects the untracked legacy display-name route. */
    SimAccountStoreWriteResult WriteDisplayName(const SimAccountNamePatch &patch) override;
    /** @brief Rejects the untracked legacy label route. */
    SimAccountStoreWriteResult WriteLabel(const SimAccountLabelPatch &patch) override;
    /** @brief Writes a tracked IMS preference through the metadata provider. */
    SimAccountMetadataOutcome WriteImsPreference(const SimAccountMetadataOperation &operation,
        const SimAccountImsPreferencePatch &patch) override;
    /** @brief Delegates the exact account load to the configured source. */
    SimAccountLoadResult LoadAccounts(const SimAccountLoadRequest &request) override;
    /** @brief Delegates an ICCID match to the configured discovery source. */
    SimAccountIdentityMatch MatchAccountByIccid(const std::string &iccid) override;
    /** @brief Delegates a correlated discovery match when the source supports it. */
    SimAccountIdentityMatch MatchDiscoveryAccount(SimDiscoveryCallRef call, const std::string &iccid) override
    { return simDiscovery_ ? simDiscovery_->MatchDiscoveryAccount(call, iccid) : MatchAccountByIccid(iccid); }
    /** @brief Reports whether the configured source observed the match return. */
    bool DiscoveryMatchReturned(SimDiscoveryCallRef call) override
    { return simDiscovery_ && simDiscovery_->DiscoveryMatchReturned(call); }
    /** @brief Returns retained discovery evidence from the configured source. */
    std::optional<SimAccountDiscoveryStoreResult> ReadDiscoveryEvidence(SimDiscoveryCallRef call) override
    { return simDiscovery_ ? simDiscovery_->ReadDiscoveryEvidence(call) : std::nullopt; }
    /** @brief Executes the prepared discovery plan through the configured source. */
    SimAccountDiscoveryStoreResult WriteDiscoveredAccount(const SimAccountDiscoveryWritePlan &plan) override;
    /**
     * @brief Delegates the complete removal patch to the configured row store.
     * @param[in] patch Original slot and optional columns to update.
     * @return The configured store's outcome for the slot update.
     */
    SimAccountStoreWriteResult WriteRemoval(const SimAccountRemovalPatch &patch) override;
    /** @brief Queries IMS preference by ICCID through the metadata provider. */
    SimImsPreferenceRead QueryImsPreferenceByIccid(const std::string &iccid) override;
private:
    /** @brief Borrowed legacy helper and stateless bridge function pointers. */
    struct LegacyDiscoveryBridge {
        SimRdbHelper *simStore_ {nullptr};
        decltype(&LoadLegacyAccounts) simLoad_ {nullptr};
        decltype(&MatchLegacyAccountByIccid) simMatch_ {nullptr};
        decltype(&WriteLegacyDiscoveredAccount) simWrite_ {nullptr};
        decltype(&WriteLegacyAccountRemoval) simRemove_ {nullptr};
    };
    /** @brief Mutually exclusive legacy bridge configuration. */
    LegacyDiscoveryBridge simLegacy_;
    /** Native Owner preparation called outside Account locks before its database removal. */
    const std::function<bool(SimSlotId)> simPrepareRemoval_;
    /** @brief Optional borrowed discovery implementation. */
    SimAccountStore *simDiscovery_ {nullptr};
    /** @brief Optional borrowed tracked metadata implementation. */
    SimAccountMetadataProviderPort *simMetadata_ {nullptr};
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_TOPOLOGY_ADAPTERS_ACCOUNT_STORE_ADAPTER_H
