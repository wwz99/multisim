// SPDX-License-Identifier: Apache-2.0
#include "account/account_store_adapter.h"
#include "sim_account_platform_adapter.h"
#include "multi_sim_helper.h"
#include "parameters.h"
#include "telephony_ext_wrapper.h"
#include "sim_data.h"
#include "sim_rdb_helper.h"
#include "sim_rdb_info.h"
#include "telephony_errors.h"
#include "telephony_types.h"
#include "string_ex.h"

#include <utility>

namespace OHOS::Telephony::MultiSim {
namespace {
constexpr int32_t kInvalid = -1;
/** @brief Retains the native helper for the adapter that borrows it. */
struct SimNativeAccountStoreOwner {
    /** @brief Constructs a borrowing adapter after retaining its helper. */
    explicit SimNativeAccountStoreOwner(std::shared_ptr<SimRdbHelper> store)
        : simLegacyStore_(std::move(store)), simAdapter_(*simLegacyStore_) {}
    const std::shared_ptr<SimRdbHelper> simLegacyStore_;
    SimAccountStoreAdapter simAdapter_;
};

/**
 * @brief Reads the platform snapshot for a slot already validated against the module catalog.
 * @param[in] slot Native slot ID. The first three positions have explicit Legacy label rules.
 * @return Current facts or no value for an invalid slot or an unsupported switch setting.
 * @note The stateless read uses the existing ATR/LSI resolver. No Manager or controller state is retained.
 */
std::optional<SimLegacyAccountSlotFacts> ReadNativeAccountFacts(SimSlotId slot)
{
    using Facts = SimLegacyAccountSlotFacts;
    const int32_t id = slot.simLegacySlotId_;
    if (id < 0) {
        return std::nullopt;
    }
    Facts facts {};
    switch (system::GetIntParameter("persist.ril.sim_switch", 0)) {
        case 0: facts.simLayout_ = Facts::Layout::PhysicalPair; break;
        case 1: facts.simLayout_ = Facts::Layout::FirstPhysicalAndEsim; break;
        case 2: facts.simLayout_ = Facts::Layout::SecondPhysicalAndEsim; break;
        default: return std::nullopt;
    }
    switch (id) {
        case 0: facts.simLegacyPosition_ = Facts::Position::First; break;
        case 1: facts.simLegacyPosition_ = Facts::Position::Second; break;
        case 2: facts.simLegacyPosition_ = Facts::Position::Third; break;
        default: facts.simLegacyPosition_ = Facts::Position::Other; break;
    }
    facts.simSupportsMep_ = system::GetBoolParameter("const.ril.sim.esim_support_mep", false);
    facts.simTstsMode_ = system::GetIntParameter("persist.telephony.tsts_mode", 0) != 0;
    facts.simIsEsim_ = MultiSimHelper().IsEsim(id);
    if (facts.simSupportsMep_ && facts.simTstsMode_ && !facts.simIsEsim_) {
        int32_t label = 1;
        if (TELEPHONY_EXT_WRAPPER.GetSimLabelIndexFromLsiCfg(id, label)) {
            facts.simVendorLabel_ = label;
        }
    }
    facts.simMappingInProgress_ = system::GetBoolParameter("persist.telephony.is_simslots_mapping", false);
    facts.simPreserveActiveForVsim_ = TELEPHONY_EXT_WRAPPER.isVSimEnabled_ &&
        TELEPHONY_EXT_WRAPPER.isVSimEnabled_() && id != static_cast<int32_t>(SimSlotType::VSIM_SLOT_ID);
    return facts;
}

/** @brief Converts Provider columns to the Account storage representation. */
SimAccountStorageRow FromLegacy(const SimRdbInfo &row)
{
    return {{row.simId}, row.iccId,
        row.slotIndex >= 0 ? std::make_optional<SimSlotId>({row.slotIndex}) : std::nullopt,
        Str8ToStr16(row.showName), Str8ToStr16(row.phoneNumber), row.isActive != 0,
        row.simLabelIndex >= 0 ? std::make_optional(row.simLabelIndex) : std::nullopt,
        std::make_optional(row.imsSwitch), ReloadAllFields, row.isEsim > 0};
}
/** @brief Compares the read-back columns with the original plan without attributing the write to that read. */
bool Confirmed(const SimRdbInfo &row, const SimAccountDiscoveryWritePlan &plan,
    const std::optional<SimSubscriptionId> &identity)
{
    if (!identity || row.simId != identity->simLegacySimId_ || row.iccId != plan.simAccountFields_.simIccid_ ||
        row.slotIndex != plan.simAccountFields_.simLegacyPosition_.simLegacySlotId_ ||
        static_cast<bool>(row.isActive) != plan.simAccountFields_.simActive_ ||
        static_cast<bool>(row.isEsim) != plan.simAccountFields_.simIsEsim_) {
        return false;
    }
    if (plan.simAccountFields_.simLegacyLabel_ && row.simLabelIndex != *plan.simAccountFields_.simLegacyLabel_) {
        return false;
    }
    return !plan.simRoleFields_.simIncludeInStorage_ ||
        (static_cast<bool>(row.isVoiceCard) == plan.simRoleFields_.simVoice_ &&
         static_cast<bool>(row.isMessageCard) == plan.simRoleFields_.simSms_ &&
         static_cast<bool>(row.isMainCard) == plan.simRoleFields_.simMainCardColumn_ &&
         static_cast<bool>(row.isCellularDataCard) == plan.simRoleFields_.simDataCardColumn_);
}
} // namespace

bool BindNativeSimAccountStore(SimCoreModulePorts &ports, std::shared_ptr<SimRdbHelper> store)
{
    if (!store || ports.simAccountStore_) {
        return false;
    }
    if (!ports.simReadLegacyAccountSlotFacts_) {
        ports.simReadLegacyAccountSlotFacts_ = ReadNativeAccountFacts;
    }
    auto owner = std::make_shared<SimNativeAccountStoreOwner>(std::move(store));
    // The alias keeps the borrowing adapter and its database alive together.
    ports.simAccountStore_ = std::shared_ptr<SimAccountStore>(owner, &owner->simAdapter_);
    return true;
}

SimAccountLoadResult LoadLegacyAccounts(SimRdbHelper &store, const SimAccountLoadRequest &request)
{
    std::vector<SimRdbInfo> legacyRows;
    const int32_t result = request.simView_ == SimAccountReadView::Current ?
        store.QueryAllValidData(legacyRows) : store.QueryAllData(legacyRows);
    SimAccountLoadResult loaded {request, result, result == TELEPHONY_ERR_SUCCESS,
        result != kInvalid, {}, {}};
    if (!loaded.simComplete_) { return loaded; }
    for (const auto &row : legacyRows) {
        loaded.simRows_.push_back(FromLegacy(row));
        loaded.simStoredRoles_.push_back({{row.simId}, static_cast<bool>(row.isVoiceCard),
            static_cast<bool>(row.isMessageCard), static_cast<bool>(row.isMainCard),
            static_cast<bool>(row.isCellularDataCard)});
    }
    return loaded;
}

SimAccountIdentityMatch MatchLegacyAccountByIccid(SimRdbHelper &store, const std::string &iccid)
{
    SimRdbInfo row {};
    const int32_t result = store.QueryDataByIccId(iccid, row);
    if (result != TELEPHONY_ERR_SUCCESS) { return {result, false, std::nullopt}; }
    return {result, true, row.iccId.empty() ? std::nullopt : std::make_optional(FromLegacy(row))};
}

SimAccountStoreWriteResult WriteLegacyAccountRemoval(SimRdbHelper &store, const SimAccountRemovalPatch &patch)
{
    if (patch.simSlot_.simLegacySlotId_ < 0 || (patch.simLegacyLabel_ && *patch.simLegacyLabel_ != kInvalid) ||
        (patch.simActive_ && !*patch.simActive_)) {
        return {kInvalid, false, true};
    }
    const int32_t result = store.ForgetAllData(patch.simSlot_.simLegacySlotId_, patch.simLegacyLabel_.has_value(),
        patch.simActive_.has_value());
    return {result, result != kInvalid, true};
}

SimAccountDiscoveryStoreResult WriteLegacyDiscoveredAccount(SimRdbHelper &store,
    const SimAccountDiscoveryWritePlan &plan)
{
    DataShare::DataShareValuesBucket values;
    values.Put(SimData::SLOT_INDEX, DataShare::DataShareValueObject(plan.simAccountFields_.simLegacyPosition_.simLegacySlotId_));
    values.Put(SimData::IS_ACTIVE, DataShare::DataShareValueObject(plan.simAccountFields_.simActive_ ? 1 : 0));
    values.Put(SimData::IS_ESIM, DataShare::DataShareValueObject(plan.simAccountFields_.simIsEsim_));
    if (plan.simAccountFields_.simLegacyLabel_) {
        values.Put(SimData::SIM_LABEL_INDEX, DataShare::DataShareValueObject(*plan.simAccountFields_.simLegacyLabel_));
    }
    if (plan.simRoleFields_.simIncludeInStorage_) {
        values.Put(SimData::IS_MAIN_CARD, DataShare::DataShareValueObject(plan.simRoleFields_.simMainCardColumn_ ? 1 : 0));
        values.Put(SimData::IS_VOICE_CARD, DataShare::DataShareValueObject(plan.simRoleFields_.simVoice_ ? 1 : 0));
        values.Put(SimData::IS_MESSAGE_CARD, DataShare::DataShareValueObject(plan.simRoleFields_.simSms_ ? 1 : 0));
        values.Put(SimData::IS_CELLULAR_DATA_CARD, DataShare::DataShareValueObject(plan.simRoleFields_.simDataCardColumn_ ? 1 : 0));
    }
    int32_t result = kInvalid;
    if (plan.simExistingSubscription_) {
        result = store.UpdateDataByIccId(plan.simAccountFields_.simIccid_, values);
    } else {
        values.Put(SimData::ICC_ID, DataShare::DataShareValueObject(plan.simAccountFields_.simIccid_));
        values.Put(SimData::CARD_ID, DataShare::DataShareValueObject(plan.simAccountFields_.simIccid_));
        int64_t rowId = 0;
        result = store.InsertData(rowId, values);
    }

    SimRdbInfo row {};
    const int32_t readBack = store.QueryDataByIccId(plan.simAccountFields_.simIccid_, row);
    std::optional<SimSubscriptionId> assigned;
    if (readBack == TELEPHONY_ERR_SUCCESS && !row.iccId.empty()) { assigned = {{row.simId}}; }
    if (plan.simExistingSubscription_ && assigned && !(*assigned == *plan.simExistingSubscription_)) {
        assigned.reset();
    }
    const bool stateMatches = Confirmed(row, plan, assigned);
    const bool confirmed = result > 0 && stateMatches;
    // A matching row alone may have come from another writer. Keep it as reconciliation evidence,
    // never as causal confirmation for a failed original Insert/Update.
    return {result, assigned, confirmed, true,
        confirmed ? SimEffectKnowledge::ConfirmedApplied : SimEffectKnowledge::Unknown};
}
} // namespace OHOS::Telephony::MultiSim
