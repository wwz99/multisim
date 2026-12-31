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

/** @file Account projection of unmounted profiles and display labels. Card still owns device operations. */

#include "account/profile/profile_account.h"

#include <charconv>
#include <system_error>

#include "account/topology_service.h"

namespace OHOS::Telephony::MultiSim {
namespace {
constexpr int32_t UNBOUND = -1;
constexpr int32_t FIRST_ESIM_LABEL = 1;
constexpr std::string_view DISABLE_OUTPUT = "persist.telephony.last_deactive_profile";

/**
 * @brief Identify the two named compatibility parameters independently of supported endpoint count.
 * @param[in] slot Original logical route.
 * @return Empty for endpoints without a defined recovery key.
 */
std::string_view RecoveryKey(SimSlotId slot)
{
    switch (slot.simLegacySlotId_) {
        case 0:
            return "persist.telephony.last_deactive_profile_slot0";
        case 1:
            return "persist.telephony.last_deactive_profile_slot1";
        default:
            return {};
    }
}

/**
 * @brief Preserve the Legacy decimal prefix while rejecting missing, nonpositive and overflowing identities.
 * @param[in] text Value sampled from the slot-specific parameter.
 * @return Positive persistent subscription if one was recorded.
 */
std::optional<SimSubscriptionId> RecoveryIdentity(std::string_view text)
{
    const auto first = text.find_first_not_of(" \t\n\r\f\v");
    if (first == std::string_view::npos) {
        return std::nullopt;
    }
    text.remove_prefix(first);
    if (text.front() == '+') {
        text.remove_prefix(1);
    }
    int32_t identity = 0;
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), identity);
    if (parsed.ec != std::errc {} || identity <= 0) {
        return std::nullopt;
    }
    return SimSubscriptionId {identity};
}
} // namespace

bool WriteProfileDisableHint(const SimLegacyAccountQuery &accounts, SimSlotId slot, std::string_view key,
    std::optional<int32_t> cardCode, const std::function<bool(std::string_view, const std::string &)> &write)
{
    // The post-file compatibility output samples again even after a failed open. It is never a recovery input.
    const auto expected = cardCode ? DISABLE_OUTPUT : RecoveryKey(slot);
    return !expected.empty() && key == expected && write && write(key, std::to_string(accounts.GetSimId(slot)));
}

int32_t SimTopologyService::InsertEsimData(const SimProfileData &profile, SimProfileProvider &provider,
    const std::function<void()> &notify)
{
    {
        std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
        if (!simIsAcceptingDiscovery_ || !simAccountRolePlanningPort_) {
            return -1;
        }
    }
    // This synchronous insertion has no Card discovery ticket. Its only projection comes from a separate reload.
    const auto roles = simAccountRolePlanningPort_->PrepareAccountRoleFragment(
        {std::nullopt, {UNBOUND}, simUseLegacySingleSlotRoles_});
    if (!roles) {
        return -1;
    }
    int32_t status = -1;
    auto effect = SimEffectKnowledge::NotSent;
    if (roles->simIncludeInStorage_ && simAccountRolePlanningPort_->StillOwnsInitialRoleReservation(*roles)) {
        status = provider.InsertProfile({{{UNBOUND}, profile.simIccid_, profile.simLabel_, true, true},
            profile.simIccid_, profile.simOperatorName_, *roles});
        effect = status > 0 ? SimEffectKnowledge::ConfirmedApplied : SimEffectKnowledge::Rejected;
    }
    // Release the ordinary reservation before the independent Historical delivery can accept Provider roles.
    if (!simAccountRolePlanningPort_->FinalizeInitialRoleReservation(*roles, {true, effect, true}) || status <= 0) {
        return -1;
    }
    static_cast<void>(ReloadAccounts(SimAccountReadView::Historical));
    if (notify) {
        notify();
    }
    return 0;
}

int32_t SimTopologyService::UpdateEsimOpName(const std::string &iccid, const std::string &name,
    SimProfileProvider &provider)
{
    {
        std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
        if (!simIsAcceptingDiscovery_) {
            return -1;
        }
    }
    const int32_t result = provider.UpdateOperatorName(iccid, name);
    // Legacy refreshes after any returned update and preserves its status, including failure.
    static_cast<void>(ReloadAccounts(SimAccountReadView::Historical));
    return result;
}

int32_t SimTopologyService::SetSimLabelIndex(SimSubscriptionId subscription, int32_t label,
    const SimCompletionPlan &completion, const SimProfileErrors &errors, const std::function<void()> &notify)
{
    if (!IsLegacyLabelIndex(label)) {
        return errors.simInvalidArgument_;
    }
    const auto result = UpdateMetadata(subscription, MetadataValue::Integer(SimAccountMetadataField::Label, label),
        completion);
    switch (result.simAcceptance_) {
        case SimAccountMetadataResult::Success:
            if (notify) {
                notify();
            }
            return 0;
        case SimAccountMetadataResult::HistoricalMissing:
            return errors.simNoCard_;
        case SimAccountMetadataResult::NoAccount:
        case SimAccountMetadataResult::InvalidLabel:
            return errors.simInvalidArgument_;
        case SimAccountMetadataResult::DatabaseWriteFailed:
            return errors.simDatabaseWriteFailed_;
        case SimAccountMetadataResult::Conflict:
            return errors.simFailed_;
    }
    return errors.simFailed_;
}

std::optional<SimProfileLabel> SimTopologyService::GetSimLabel(SimSlotId slot,
    const SimProfileParameterRead &read) const
{
    {
        std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
        if (!simBindingIndex_.ReadPositionRevision(slot) || !read) {
            return std::nullopt;
        }
    }
    if (read("const.ril.esim_type") == "6" && slot.simLegacySlotId_ == 0) {
        return SimProfileLabel {true, FIRST_ESIM_LABEL};
    }
    const auto facts = simReadLegacySlotFacts_ ? simReadLegacySlotFacts_(slot) : std::nullopt;
    if (!facts) {
        return std::nullopt;
    }
    if (facts->simIsEsim_) {
        const auto current = ReadAccountAtSlot({slot});
        if (current) {
            return SimProfileLabel {true, current->simLegacyLabel_.value_or(-1)};
        }
        // A parameter read may reenter Account. Prefer a binding published during that unlocked read.
        const auto key = RecoveryKey(slot);
        const auto identity = key.empty() ? std::nullopt : RecoveryIdentity(read(key));
        std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
        if (const auto replacement = ReadAccountAtSlot({slot})) {
            return SimProfileLabel {true, replacement->simLegacyLabel_.value_or(-1)};
        }
        const auto row = identity ? simAccounts_.ReadProjection(*identity, SimAccountReadView::Historical) :
            std::nullopt;
        const auto label = row ? row->simLegacyLabel_.value_or(-1) : -1;
        return SimProfileLabel {true, label > 0 ? label : FIRST_ESIM_LABEL};
    }
    if (facts->simSupportsMep_) {
        std::lock_guard<std::recursive_mutex> guard(simCommitMutex_);
        const auto last = simLastIccidBySlot_.find(slot);
        const auto label = last == simLastIccidBySlot_.end() ? std::nullopt :
            simAccounts_.FindLastEsimLabel(last->second);
        if (label) {
            return SimProfileLabel {true, *label};
        }
    }
    const auto physical = ResolveLegacyDiscoveryLabel(*facts, {}, SimLegacyDiscoveryWrite::INSERT);
    return SimProfileLabel {false, physical.value_or(1)};
}
} // namespace OHOS::Telephony::MultiSim
