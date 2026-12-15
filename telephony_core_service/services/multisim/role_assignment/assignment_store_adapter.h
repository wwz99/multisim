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

#ifndef OHOS_TELEPHONY_MULTISIM_ASSIGNMENT_ADAPTERS_ASSIGNMENT_STORE_ADAPTER_H
#define OHOS_TELEPHONY_MULTISIM_ASSIGNMENT_ADAPTERS_ASSIGNMENT_STORE_ADAPTER_H

#include <array>
#include <string>
#include <string_view>
#include "role_assignment/assignment_store.h"

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Narrow platform boundary for assignment-owned system-parameter fields.
 *
 * Account database responsibilities remain outside this adapter. Each Read or
 * Write reports call completion separately from a result code so Unknown return
 * is not collapsed into success. Tracked overrides may additionally persist the
 * original operation correlation for asynchronous evidence lookup.
 */
class SimAssignmentParameterPort {
public:
    virtual ~SimAssignmentParameterPort() = default;
    /**
     * @brief Reads one parameter key with a fallback.
     * @param[in] key Legacy parameter key.
     * @param[in] fallback Compatibility fallback used by the platform port.
     * @param[out] value Produced text; validity follows the returned completion/result.
     */
    virtual SimAssignmentParameterResult Read(const std::string &key, const std::string &fallback,
        std::string &value) = 0;
    /**
     * @brief Writes one Legacy parameter key/value pair.
     * @return Platform result and call-completion knowledge; zero alone is not sufficient
     *         when completion is false.
     */
    virtual SimAssignmentParameterResult Write(const std::string &key, const std::string &value) = 0;
    /**
     * @brief Writes a correlated parameter through the host's synchronous parameter port.
     * @param[in] key Original legacy system parameter key.
     * @param[in] value Value encoded by the SIM Store adapter for that key.
     * @return ConfirmedApplied for a completed zero return, otherwise Unknown.
     * @note The inline default lets either ELF construct a host implementation without a SIM implementation symbol.
     */
    virtual SimTrackedParameterOutcome WriteTrackedParameter(const SimTrackedParameterOperation &,
        const std::string &key, const std::string &value)
    {
        const auto call = Write(key, value);
        return {call, call.simCallFinished_ && call.simParameterResult_ == 0 ?
            SimEffectKnowledge::ConfirmedApplied : SimEffectKnowledge::Unknown};
    }
    /** @brief Returns no evidence unless an adapter implements original-operation retention. */
    virtual std::optional<SimTrackedParameterEvidence> ReadTrackedParameterEvidence(
        const SimTrackedParameterOperation &)
    { return std::nullopt; }
};

using SimRoleProviderValues = std::array<std::pair<std::string_view, int32_t>, 2>;
/**
 * @brief Narrow Provider port for Voice/SMS default-card writes.
 *
 * The Provider reports transaction independence, call/effect outcome, and
 * reconciliation evidence. It does not own role selection or retry policy.
 */
class SimAssignmentRoleProviderPort {
public:
    virtual ~SimAssignmentRoleProviderPort() = default;
    /** @brief Returns whether Voice and SMS updates do not conflict in one transaction domain. */
    virtual bool HasIndependentRoleTransactions() const = 0;
    /** @brief Updates the legacy set-card endpoint with the correlated role values. */
    virtual SimRoleProviderOutcome UpdateDefaultCard(const SimRoleProviderOperation &, std::string_view uri,
        const SimRoleProviderValues &values) = 0;
    /** @brief Reads durable outcome evidence for an original role Provider operation. */
    virtual std::optional<SimRoleProviderEvidence> ReadRoleProviderEvidence(const SimRoleProviderOperation &) = 0;
};

/**
 * @brief Adapts assignment-owned semantic writes to Legacy parameter and Provider APIs.
 *
 * The adapter borrows its parameter port for its entire lifetime and may borrow
 * a nullable Provider port. It performs no retry, schedule, or asynchronous
 * retention; the assignment service remains the owner of unresolved effects.
 */
class SimAssignmentStoreAdapter final : public SimAssignmentStore {
public:
    /**
     * @brief Constructs an adapter over borrowed platform ports.
     * @param[in] parameters Non-null parameter port that must outlive this adapter.
     * @param[in] provider Nullable Provider port; absence disables Provider role support.
     */
    explicit SimAssignmentStoreAdapter(SimAssignmentParameterPort &parameters,
        SimAssignmentRoleProviderPort *provider = nullptr)
        : simAssignmentParameterPort_(parameters),
          simRoleProviderPort_(provider)
    {}
    /** @brief Returns whether a Provider port is installed. */
    bool SupportsRoleProvider() const override { return simRoleProviderPort_ != nullptr; }
    /** @brief Returns Provider transaction independence, or false when no Provider exists. */
    bool HasIndependentRoleTransactions() const override
    { return simRoleProviderPort_ && simRoleProviderPort_->HasIndependentRoleTransactions(); }
    /** @brief Writes a correlated role operation through the Provider port. */
    SimRoleProviderOutcome WriteDefaultRole(const SimRoleProviderOperation &operation) override;
    /** @brief Reads reconciliation evidence from the installed Provider port. */
    std::optional<SimRoleProviderEvidence> ReadRoleProviderEvidence(const SimRoleProviderOperation &operation) override;
    /** @brief Reports tracked parameter evidence support for this adapter. */
    bool SupportsTrackedParameterEvidence() const override { return true; }
    /** @brief Maps one tracked semantic parameter to its Legacy key and value. */
    SimTrackedParameterOutcome WriteTrackedParameter(const SimTrackedParameterOperation &operation, SimSlotId slot,
        const std::string &rawIccid, bool userSet) override;
    /** @brief Reads parameter reconciliation evidence from the platform port. */
    std::optional<SimTrackedParameterEvidence> ReadTrackedParameterEvidence(
        const SimTrackedParameterOperation &operation) override;
    /** @brief Restores one tracked Primary key from the original snapshot. */
    SimTrackedParameterOutcome RestorePrimaryParameter(const SimTrackedParameterOperation &operation,
        const SimPrimaryParameterSnapshot &old) override;
    /** @brief Rejects the obsolete untracked role-store overload. */
    SimRoleStoreResult WriteDefaultRole(const SimSetRoleCommand &command) override;
    /** @brief Reads the confirmed Legacy Primary slot and ICCID values. */
    SimPrimaryParameterSnapshot ReadPrimaryParameters() override;
    /** @brief Writes Legacy Primary slot then ICCID, preserving ordered errors. */
    SimAssignmentParameterResult WritePrimaryParameters(SimSlotId slot, const std::string &rawIccid) override;
    /** @brief Restores both Primary keys when the snapshot is valid. */
    SimAssignmentParameterResult RestorePrimaryIfLegacyValid(const SimPrimaryParameterSnapshot &old) override;
    /** @brief Writes the Legacy default-Data slot key. */
    SimAssignmentParameterResult WriteDefaultData(SimSlotId slot) override;
    /** @see SimAssignmentStore::ReadDefaultDataSlot */
    SimSlotId ReadDefaultDataSlot() override;
    /** @brief Writes the Legacy user Primary-preference flag. */
    SimAssignmentParameterResult WriteUserPrimaryPreference(bool userSet) override;
private:
    /** @brief Borrowed parameter boundary; the caller guarantees lifetime for the adapter. */
    SimAssignmentParameterPort &simAssignmentParameterPort_;
    /** @brief Nullable borrowed Provider boundary, never owned or released by this adapter. */
    SimAssignmentRoleProviderPort *simRoleProviderPort_;
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_ASSIGNMENT_ADAPTERS_ASSIGNMENT_STORE_ADAPTER_H
