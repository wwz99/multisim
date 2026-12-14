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
// TARGET ARCHITECTURE SKELETON / PROPOSED: 仅接入 testonly 骨架构建，尚未接入生产，未转移写权。
// Design: docs/SIM_Target_Architecture_Design_v1.2.md §6.3、§9.2、§13.1～13.2。
// Match/Write discovery 已定义；其余方法保持显式失败，不提供伪成功或可执行设备路径。

#ifndef OHOS_TELEPHONY_MULTISIM_TOPOLOGY_ADAPTERS_ACCOUNT_STORE_ADAPTER_H
#define OHOS_TELEPHONY_MULTISIM_TOPOLOGY_ADAPTERS_ACCOUNT_STORE_ADAPTER_H

#include <string_view>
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
    /**
     * @brief Writes one field without original-operation correlation (untracked legacy route).
     *
     * This is the raw SetShowName/SetShowNumber/SetSimLabelIndex single-column
     * update; unlike UpdateAccountField it carries no effect-knowledge receipt.
     * @return Legacy result and independent write/call-completion facts.
     */
    virtual SimAccountStoreWriteResult WriteUntrackedField(std::string_view, std::string_view,
        const std::string &, std::string_view, const SimAccountMetadataValue &)
    { return {-1, false, false}; }
    /**
     * @brief Applies the ForgetAllData removal update.
     *
     * The original unbind sets position to INVALID_VALUE and, under the original
     * conditions, writes the label and active columns. It must not carry role columns.
     * @return Legacy result and independent write/call-completion facts.
     */
    virtual SimAccountStoreWriteResult WriteRemovalField(std::string_view, const SimAccountRemovalPatch &)
    { return {-1, false, false}; }
    /**
     * @brief Persists the full ForgetAllData unbind across every provider row.
     *
     * Equivalent to SimRdbHelper::ForgetAllData() (no-arg): Update every row
     * SLOT_INDEX=-1 while retaining identity, ICCID, and other account fields.
     * It is not a Delete.
     * @return Legacy update result and independent call/write-completion facts.
     */
    virtual SimAccountStoreWriteResult WriteRemovalAllField(std::string_view) { return {-1, false, false}; }
    /**
     * @brief Clears provider rows with the legacy SIM_ID > -1 delete predicate.
     *
     * ClearData is the Delete boundary; no production account notification accepts
     * its result and the adapter never applies it to account caches.
     * @return Legacy delete result and independent call-completion facts.
     */
    virtual SimAccountStoreWriteResult ClearData(std::string_view) { return {-1, false, false}; }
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
    /** @brief Builds an adapter around the legacy SimRdbHelper bridge. */
    explicit SimAccountStoreAdapter(SimRdbHelper &legacyStore)
        : simLegacy_ {&legacyStore, LoadLegacyAccounts, MatchLegacyAccountByIccid, WriteLegacyDiscoveredAccount} {}
    /** @brief Builds an adapter around independent discovery and metadata ports. */
    SimAccountStoreAdapter(SimAccountStore &discovery, SimAccountMetadataProviderPort &metadata)
        : simDiscovery_(&discovery), simMetadata_(&metadata) {}
    /** @brief Reports whether a tracked metadata provider is configured. */
    bool SupportsMetadata() const override { return simMetadata_ != nullptr; }
    /** @brief Reports whether configured metadata fields are independent. */
    bool HasIndependentMetadataFields() const override
    { return simMetadata_ && simMetadata_->HasIndependentMetadataFields(); }
    /** @brief Writes a tracked display name through the metadata provider. */
    SimAccountMetadataOutcome WriteDisplayName(const SimAccountMetadataOperation &, const SimAccountNamePatch &) override;
    /** @brief Writes a tracked label through the metadata provider. */
    SimAccountMetadataOutcome WriteLabel(const SimAccountMetadataOperation &, const SimAccountLabelPatch &) override;
    /** @brief Reads evidence from the metadata provider for the original operation. */
    std::optional<SimAccountMetadataEvidence> ReadMetadataEvidence(const SimAccountMetadataOperation &) override;
    /** @brief Rejects the untracked legacy display-number route. */
    SimAccountStoreWriteResult WriteDisplayNumber(const SimAccountNumberPatch &patch) override;
    /** @brief Writes a tracked display number through the metadata provider. */
    SimAccountMetadataOutcome WriteDisplayNumber(const SimAccountMetadataOperation &, const SimAccountNumberPatch &) override;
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
    /** @brief Rejects the not-yet-implemented removal route. */
    SimAccountStoreWriteResult WriteRemoval(const SimAccountRemovalPatch &patch) override;
    /** @brief Persists the full ForgetAllData unbind through the metadata provider. */
    SimAccountStoreWriteResult WriteRemovalAll() override;
    /** @brief Clears provider rows through the legacy Delete boundary. */
    SimAccountStoreWriteResult ClearData() override;
    /** @brief Queries IMS preference by ICCID through the metadata provider. */
    SimImsPreferenceRead QueryImsPreferenceByIccid(const std::string &iccid) override;
private:
    /** @brief Borrowed legacy helper and stateless bridge function pointers. */
    struct LegacyDiscoveryBridge {
        SimRdbHelper *simStore_ {nullptr};
        decltype(&LoadLegacyAccounts) simLoad_ {nullptr};
        decltype(&MatchLegacyAccountByIccid) simMatch_ {nullptr};
        decltype(&WriteLegacyDiscoveredAccount) simWrite_ {nullptr};
    };
    /** @brief Mutually exclusive legacy bridge configuration. */
    LegacyDiscoveryBridge simLegacy_;
    /** @brief Optional borrowed discovery implementation. */
    SimAccountStore *simDiscovery_ {nullptr};
    /** @brief Optional borrowed tracked metadata implementation. */
    SimAccountMetadataProviderPort *simMetadata_ {nullptr};
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_TOPOLOGY_ADAPTERS_ACCOUNT_STORE_ADAPTER_H
