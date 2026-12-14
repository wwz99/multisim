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
// Design: docs/SIM_Target_Architecture_Design_v1.2.md §6.3、§8.2、§9.2、§13.2。
// 未定义的方法有意仅保留声明；不提供伪成功或可执行设备路径。

#ifndef OHOS_TELEPHONY_MULTISIM_TOPOLOGY_API_ACCOUNT_STORE_H
#define OHOS_TELEPHONY_MULTISIM_TOPOLOGY_API_ACCOUNT_STORE_H

#include <optional>
#include <string>
#include <vector>
#include "account/topology_requests.h"
#include "role_assignment/assignment_requests.h"

namespace OHOS::Telephony::MultiSim {
/** @brief Provider patch for one account's display number. */
struct SimAccountNumberPatch { SimSubscriptionId simSubscription_; std::u16string simNumber_; };
/** @brief Provider patch for one account's active projection. */
struct SimAccountActivePatch { SimSubscriptionId simSubscription_; bool simActive_; };
/** @brief Provider patch for one account's display name. */
struct SimAccountNamePatch { SimSubscriptionId simSubscription_; std::u16string simName_; };
/** @brief Provider patch for a label selected by stable ICCID. */
struct SimAccountLabelPatch { SimSubscriptionId simSubscription_; int32_t simLegacyLabel_; std::string simIccid_ {}; };
/** @brief Provider patch for an IMS preference selected by stable ICCID. */
struct SimAccountImsPreferencePatch { SimSubscriptionId simSubscription_; int32_t simPreference_; std::string simIccid_; };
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
    bool simComplete_; // 原Query成功且结果可用于替换；不等于旧bool返回。
    bool simLegacyReturn_; // 原GetList/GetAllList均为result != INVALID_VALUE。
    std::vector<SimAccountStorageRow> simRows_;
    std::vector<SimStoredAccountRoleFragment> simStoredRoles_; // 同次旧读取所得，交A接纳，不能用A当前值补造。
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
 * Role fields are already reserved by Role Assignment. The store adapter executes
 * the complete plan once and must not select different role values.
 */
struct SimAccountDiscoveryWritePlan {
    SimCardDiscoveryObservation simObservation_;
    uint64_t simExpectedBindingRevision_;
    std::optional<SimSubscriptionId> simExistingSubscription_;
    SimAccountDiscoveryFields simAccountFields_;
    SimAccountRoleFragment simRoleFields_; // A规划并预留；T专属Adapter执行一次原Insert/Update，不另定角色。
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
    int32_t simLegacyResult_; // 原 Insert/Update 返回；不由 read-back 改写。
    std::optional<SimSubscriptionId> simAssignedSubscription_; // 原provider的返回身份，不从slot推导。
    bool simWriteConfirmed_;
    bool simCallFinished_;
    SimEffectKnowledge simEffect_; // 错误返回不补造ConfirmedNotApplied。
    std::optional<SimDiscoveryWriteEvidence> simEvidence_ {};
    std::optional<SimStorePosition> simPosition_ {};
};
/** @brief Account-owned fields changed by one logical removal update. */
struct SimAccountRemovalPatch {
    SimSubscriptionId simSubscription_;
    std::optional<int32_t> simLegacyLabel_;
    std::optional<bool> simActive_;
}; // 同一原Update将位置置-1，并按旧条件写标签/active，不夹带角色。
/**
 * @brief Narrow persistence port consumed only by the Account owner.
 *
 * Current and Historical loads retain their original result and retry behavior.
 * Implementations report call completion and storage effects independently and
 * must not claim provider CAS, cross-row atomicity, or ownership of account facts.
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
    virtual SimAccountMetadataOutcome WriteDisplayNumber(const SimAccountMetadataOperation &, const SimAccountNumberPatch &)
    { return {-1, true, SimEffectKnowledge::NotSent}; }
    /** @brief Writes account active @p patch. @param[in] patch Target/value. @return Write outcome. */
    virtual SimAccountStoreWriteResult WriteActiveProjection(const SimAccountActivePatch &patch) = 0;
    /** @brief Writes display-name @p patch. @param[in] patch Target/value. @return Write outcome. */
    virtual SimAccountStoreWriteResult WriteDisplayName(const SimAccountNamePatch &patch) = 0;
    /** @brief Writes account-label @p patch. @param[in] patch Target/value. @return Write outcome. */
    virtual SimAccountStoreWriteResult WriteLabel(const SimAccountLabelPatch &patch) = 0;
    /** @brief Reports whether tracked metadata operations are available. @return Capability. */
    virtual bool SupportsMetadata() const { return false; }
    /** @brief Reports whether metadata fields have independent provider effects. @return Capability. */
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
    virtual SimAccountMetadataOutcome WriteImsPreference(const SimAccountMetadataOperation &, const SimAccountImsPreferencePatch &)
    { return {-1, true, SimEffectKnowledge::NotSent}; }
    /**
     * @brief Loads one exact Current or Historical account request.
     * @param[in] request Correlated view, attempt, and epoch.
     * @return The original result and normalized row fragments.
     */
    virtual SimAccountLoadResult LoadAccounts(const SimAccountLoadRequest &request) = 0;
    /** @brief Matches provider @p iccid without allocating identity. @param[in] iccid Stable identity. @return Match disposition. */
    virtual SimAccountIdentityMatch MatchAccountByIccid(const std::string &iccid) = 0;
    /** @brief Matches a correlated discovery or defaults to ICCID lookup. @return Match/call disposition. */
    virtual SimAccountIdentityMatch MatchDiscoveryAccount(SimDiscoveryCallRef, const std::string &iccid)
    { return MatchAccountByIccid(iccid); }
    // These ports can report the original execution, independently of a fresh query or a matching row.
    /** @brief Reports whether the original discovery-match call returned. @return True when observed. */
    virtual bool DiscoveryMatchReturned(SimDiscoveryCallRef) { return false; }
    /** @brief Reads retained original discovery-write evidence, when available. */
    virtual std::optional<SimAccountDiscoveryStoreResult> ReadDiscoveryEvidence(SimDiscoveryCallRef)
    { return std::nullopt; }
    /** @brief Executes prepared discovery @p plan once. @param[in] plan Complete write plan. @return Original result. */
    virtual SimAccountDiscoveryStoreResult WriteDiscoveredAccount(const SimAccountDiscoveryWritePlan &plan) = 0;
    /** @brief Applies account-owned removal @p patch. @param[in] patch Fields/identity. @return Original write outcome. */
    virtual SimAccountStoreWriteResult WriteRemoval(const SimAccountRemovalPatch &patch) = 0;
    /**
     * @brief Persists the legacy full ForgetAllData unbind.
     *
     * Equivalent to SimRdbHelper::ForgetAllData() (no-arg): Update every row
     * SLOT_INDEX=-1 while retaining the account rows. It is not a Delete and must
     * not remove identity, ICCID, or other account fields.
     * @return Legacy update result and independent call/write-completion facts.
     */
    virtual SimAccountStoreWriteResult WriteRemovalAll() { return {-1, false, false}; }
    /**
     * @brief Clears provider rows with the legacy SIM_ID > -1 delete predicate.
     *
     * This is the ClearData delete boundary; only the original maintenance/test
     * consumer uses it, and no production account notification accepts its result.
     * @return Legacy delete result and independent call/write-completion facts.
     */
    virtual SimAccountStoreWriteResult ClearData() { return {-1, false, false}; }
    /** @brief Reads IMS preference by ICCID. @return Failed, NoRow, or Value with its value. */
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
