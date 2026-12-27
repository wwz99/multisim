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

/** @file Account decisions for SIM display rows and direct card-file data, independent of live card sessions. */

#include "account/discovery/discovery_projection.h"

#include <limits>

namespace OHOS::Telephony::MultiSim {
namespace {
constexpr int32_t INVALID_VALUE = -1;

/**
 * @brief Preserve a stored string when the card supplies no replacement.
 * @param[in] text Optional protocol field.
 * @return The write value or nullopt to omit this column.
 */
std::optional<std::string> NonEmptyColumn(const std::string &text)
{
    return text.empty() ? std::nullopt : std::make_optional(text);
}
} // namespace

SimDiscoveryProjection::SimDiscoveryProjection(const SimSlotCatalog &catalog, SimAccountStore &accounts,
    SimDiscoveryProvider &provider, SimDiscoveryErrors errors)
    : simCatalog_(catalog), simAccounts_(accounts), simProvider_(provider), simErrors_(errors)
{}

int32_t SimDiscoveryProjection::SaveCardFileDetectData(const SimCardFileObservation &observation) const
{
    if (observation.simIccid_.empty()) {
        return simErrors_.simInvalidArgument_;
    }
    const auto lookup = simProvider_.QueryDetectionByIccid(observation.simIccid_);
    const auto &match = lookup.simMatch_;
    if (lookup.simCompletion_ != SimDetectionCompletion::RETURNED ||
        (match.simLegacyResult_ == 0 && !match.simCallFinished_)) {
        // A provisional result or an incomplete successful match cannot authorize either write.
        return simErrors_.simDatabaseWriteFailed_;
    }
    // A returned query error selects insert even when the account adapter clears simCallFinished_.
    const bool existing = match.simLegacyResult_ == 0 && match.simExisting_ &&
        match.simExisting_->simIccid_ == observation.simIccid_;
    const int32_t physicalCode = observation.simPhysicalCard_;
    const bool physical = physicalCode == 0 || physicalCode == 1;
    std::optional<int32_t> label;
    if (physical) {
        label = physicalCode + 1;
    } else if (!existing) {
        label = INVALID_VALUE;
    }

    // An eSIM update omits the label entirely so it cannot overwrite a concurrent user edit.
    const SimDetectionPatch patch {existing ? SimDetectionWrite::UPDATE : SimDetectionWrite::INSERT,
        observation.simIccid_, observation.simIccid_, physicalCode, observation.simLsi_, !physical, label,
        observation.simMncLength_ == 0 ? std::nullopt : std::make_optional(observation.simMncLength_),
        NonEmptyColumn(observation.simEfust_), NonEmptyColumn(observation.simImsi_),
        NonEmptyColumn(observation.simGid1_), NonEmptyColumn(observation.simGid2_),
        NonEmptyColumn(observation.simSpn_), NonEmptyColumn(observation.simEhplmn_)};
    // Direct readers can see the write now. Account views advance only through a later independent reload.
    return simProvider_.WriteDetection(patch) == INVALID_VALUE ? simErrors_.simDatabaseWriteFailed_ : 0;
}

int32_t SimDiscoveryProjection::GetAllSimCardInfo(std::vector<SimDetectedCard> &cards) const
{
    std::vector<SimDetectedCard> loaded;
    const auto result = simProvider_.ReadDetectedCards(loaded);
    if (result == 0) {
        // SaveDataToBeanEx never materializes EFUST even if the Provider stored it.
        for (auto &card : loaded) {
            card.simEfust_.clear();
        }
        cards.insert(cards.end(), loaded.begin(), loaded.end());
    }
    return result;
}

int32_t SimDiscoveryProjection::UpdateSimPresent(SimSlotId slot, SimDisplayAction action,
    SimDisplayEffects &effects) const
{
    const auto index = slot.simLegacySlotId_;
    if (index < 0 || !simCatalog_.Find(slot) ||
        (action != SimDisplayAction::SHOW && action != SimDisplayAction::HIDE) ||
        (action == SimDisplayAction::SHOW && index == std::numeric_limits<int32_t>::max())) {
        return simErrors_.simInvalidArgument_;
    }
    const std::string key = SIM_PRESENT_KEY + std::to_string(index);
    SimDisplayPatch patch {SimDisplayWrite::LABEL_CONTAINS, SIM_PRESENT_KEY, INVALID_VALUE, std::nullopt};
    if (action == SimDisplayAction::SHOW) {
        const auto match = simAccounts_.MatchAccountByIccid(key);
        if (match.simLegacyResult_ == INVALID_VALUE || !match.simCallFinished_) {
            return INVALID_VALUE;
        }
        // Only the display label uses the one-based slot encoding. No physical slot is assigned on insert.
        const int32_t label = index + 1;
        patch = {SimDisplayWrite::LABEL_EXACT, key, label, std::nullopt};
        if (!match.simExisting_) {
            patch.simWrite_ = SimDisplayWrite::INSERT;
            patch.simInsert_ = SimDisplayInsert {{{INVALID_VALUE}, key, label, true, false}, key};
        }
    }
    auto result = simProvider_.WriteDisplay(patch);
    if (patch.simWrite_ == SimDisplayWrite::INSERT) {
        result = result > 0 ? 0 : INVALID_VALUE;
    }

    // Even rejected writes trigger both reads. Neither the reload nor the diagnostic lookup replaces the result.
    effects.ReloadHistorical();
    static_cast<void>(simAccounts_.MatchAccountByIccid(key));
    if (result == 0) {
        effects.NotifyAccountChanged();
    }
    return result;
}
} // namespace OHOS::Telephony::MultiSim
