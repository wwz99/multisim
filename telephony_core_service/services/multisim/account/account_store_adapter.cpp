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
// Design: docs/SIM_Target_Architecture_Design_v1.2.md §8.2、§9.2、§13.2。
// Host discovery and metadata use the configured store and Provider ports.

#include "account/account_store_adapter.h"

namespace OHOS::Telephony::MultiSim {
namespace {
/** @brief Provider URI used for original Account metadata field updates. */
constexpr auto kSimInfoUri = "datashare:///com.ohos.simability/sim/sim_info";
/** @brief Produces the explicit unimplemented store outcome without a false success. */
SimAccountStoreWriteResult NotImplemented()
{ return {-1, false, false}; }
}

/** @brief Routes the untracked display-number write through the metadata provider (SetShowNumber). */
SimAccountStoreWriteResult SimAccountStoreAdapter::WriteDisplayNumber(const SimAccountNumberPatch &patch)
{
    if (!simMetadata_) { return NotImplemented(); }
    return simMetadata_->WriteUntrackedField(kSimInfoUri, "sim_id",
        std::to_string(patch.simSubscription_.simLegacySimId_), "phone_number", patch.simNumber_);
}
/** @brief Translates the tracked number patch to the original provider field. */
SimAccountMetadataOutcome SimAccountStoreAdapter::WriteDisplayNumber(const SimAccountMetadataOperation &operation,
    const SimAccountNumberPatch &patch)
{
    if (!simMetadata_) { return {-1, true, SimEffectKnowledge::NotSent}; }
    return simMetadata_->UpdateAccountField(operation, kSimInfoUri, "sim_id",
        std::to_string(patch.simSubscription_.simLegacySimId_), "phone_number", patch.simNumber_);
}

/** @brief Preserves failure for the unimplemented active projection route. */
SimAccountStoreWriteResult SimAccountStoreAdapter::WriteActiveProjection(const SimAccountActivePatch &) { return NotImplemented(); }
/** @brief Routes the untracked display-name write through the metadata provider (SetShowName). */
SimAccountStoreWriteResult SimAccountStoreAdapter::WriteDisplayName(const SimAccountNamePatch &patch)
{
    if (!simMetadata_) { return NotImplemented(); }
    return simMetadata_->WriteUntrackedField(kSimInfoUri, "sim_id",
        std::to_string(patch.simSubscription_.simLegacySimId_), "show_name", patch.simName_);
}
/** @brief Routes the untracked label write through the metadata provider (SetSimLabelIndexByIccId). */
SimAccountStoreWriteResult SimAccountStoreAdapter::WriteLabel(const SimAccountLabelPatch &patch)
{
    if (!simMetadata_) { return NotImplemented(); }
    return simMetadata_->WriteUntrackedField(kSimInfoUri, "icc_id", patch.simIccid_,
        "sim_label_index", patch.simLegacyLabel_);
}
/** @brief Translates the tracked display-name patch to the provider field. */
SimAccountMetadataOutcome SimAccountStoreAdapter::WriteDisplayName(const SimAccountMetadataOperation &operation,
    const SimAccountNamePatch &patch)
{
    if (!simMetadata_) { return {-1, true, SimEffectKnowledge::NotSent}; }
    return simMetadata_->UpdateAccountField(operation, kSimInfoUri, "sim_id",
        std::to_string(patch.simSubscription_.simLegacySimId_), "show_name", patch.simName_);
}

/** @brief Translates a tracked ICCID-selected label patch. */
SimAccountMetadataOutcome SimAccountStoreAdapter::WriteLabel(const SimAccountMetadataOperation &operation,
    const SimAccountLabelPatch &patch)
{
    if (!simMetadata_) { return {-1, true, SimEffectKnowledge::NotSent}; }
    return simMetadata_->UpdateAccountField(operation, kSimInfoUri, "icc_id", patch.simIccid_,
        "sim_label_index", patch.simLegacyLabel_);
}

/** @brief Delegates evidence lookup without deriving evidence from a fresh query. */
std::optional<SimAccountMetadataEvidence> SimAccountStoreAdapter::ReadMetadataEvidence(
    const SimAccountMetadataOperation &operation)
{
    return simMetadata_ ? simMetadata_->ReadMetadataEvidence(operation) : std::nullopt;
}

/** @brief Translates a tracked ICCID-selected IMS preference patch. */
SimAccountMetadataOutcome SimAccountStoreAdapter::WriteImsPreference(const SimAccountMetadataOperation &operation,
    const SimAccountImsPreferencePatch &patch)
{
    if (!simMetadata_) { return {-1, true, SimEffectKnowledge::NotSent}; }
    return simMetadata_->UpdateAccountField(operation, kSimInfoUri, "icc_id", patch.simIccid_, "ims_switch", patch.simPreference_);
}
/** @brief Delegates the exact load while preserving the configured source's result. */
SimAccountLoadResult SimAccountStoreAdapter::LoadAccounts(const SimAccountLoadRequest &request)
{ return simDiscovery_ ? simDiscovery_->LoadAccounts(request) : simLegacy_.simLoad_(*simLegacy_.simStore_, request); }
/** @brief Routes the ForgetAllData removal update through the metadata provider. */
SimAccountStoreWriteResult SimAccountStoreAdapter::WriteRemoval(const SimAccountRemovalPatch &patch)
{
    if (!simMetadata_) { return NotImplemented(); }
    return simMetadata_->WriteRemovalField(kSimInfoUri, patch);
}
/** @brief Routes the full ForgetAllData unbind (Update all SLOT_INDEX=-1, retain rows) through the provider. */
SimAccountStoreWriteResult SimAccountStoreAdapter::WriteRemovalAll()
{
    if (!simMetadata_) { return NotImplemented(); }
    return simMetadata_->WriteRemovalAllField(kSimInfoUri);
}
/** @brief Routes the legacy ClearData delete boundary through the metadata provider. */
SimAccountStoreWriteResult SimAccountStoreAdapter::ClearData()
{
    if (!simMetadata_) { return NotImplemented(); }
    return simMetadata_->ClearData(kSimInfoUri);
}
/** @brief Delegates the ICCID-selected IMS preference query. */
SimImsPreferenceRead SimAccountStoreAdapter::QueryImsPreferenceByIccid(const std::string &iccid)
{
    return simMetadata_ ? simMetadata_->QueryAccountField(kSimInfoUri, "icc_id", iccid, "ims_switch") : SimImsPreferenceRead {};
}

/** @brief Delegates account matching without allocating or accepting an identity. */
SimAccountIdentityMatch SimAccountStoreAdapter::MatchAccountByIccid(const std::string &iccid)
{
    return simDiscovery_ ? simDiscovery_->MatchAccountByIccid(iccid) : simLegacy_.simMatch_(*simLegacy_.simStore_, iccid);
}

/** @brief Delegates one prepared discovery write without selecting new role fields. */
SimAccountDiscoveryStoreResult SimAccountStoreAdapter::WriteDiscoveredAccount(const SimAccountDiscoveryWritePlan &plan)
{
    return simDiscovery_ ? simDiscovery_->WriteDiscoveredAccount(plan) : simLegacy_.simWrite_(*simLegacy_.simStore_, plan);
}

/* MatchAccountByIccid/WriteDiscoveredAccount delegate to the configured discovery source.
 * WriteDisplayNumber/WriteDisplayName/WriteLabel (untracked) route through
 * SimAccountMetadataProviderPort::WriteUntrackedField with the original predicates:
 *   number/name -> EqualTo(SIM_ID, simId) single column PHONE_NUMBER/SHOW_NAME;
 *   label       -> EqualTo(ICC_ID, iccid) single column SIM_LABEL_INDEX.
 * 保留INVALID_VALUE->原DATABASE_WRITE_FAIL，其余返回的旧解释；不宣称CAS。
 * DB返回后交T接纳缓存，Adapter不改localCacheInfo_/allLocalCacheInfo_。
 * WriteRemoval routes WriteRemovalField：原同次解绑置位置-1，并按旧条件写标签/active，
 * 拒绝夹带其他Owner字段；部分效果逐项返回。
 * ClearData routes ClearData：仅 SIM_ID > -1 的 Delete 边界，无生产账户通知验收。
 * LoadAccounts(request)：Current走原QueryAllValidData，Historical走QueryAllData；
 * 每次分别返回原请求view/attempt、结果和T字段片段，同时保留同次查询的storedRoles给A。
 * complete按原Query成功判断；legacyReturn另按result != INVALID_VALUE保留。
 * 一次失败不替换另一投影，空成功与失败分开；不从A当前状态补造旧DB读取的角色行。
 * MatchAccountByIccid沿原QueryDataByIccId，区分查询失败与确知无匹配；不分配新身份。
 * WriteDiscoveredAccount只执行T已准备字段与A已授权角色片段的一次明确原Insert/Update；
 * 新建时回传原分配simId，A初始角色计划不要求先有该simId。Adapter不自行决定初始角色。
 * provider重连/初始化/用户切换不可借Adapter整行回灌A角色或覆盖较新T字段。
 * 实际 DataShare/SimRdbHelper 调用由平台 Provider 实现，产品接入 NOT_RUN。
 */
} // namespace OHOS::Telephony::MultiSim
