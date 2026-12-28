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

#include "infrastructure/compatibility/events/legacy_diagnostics.h"

#include <algorithm>
#include <array>

namespace OHOS::Telephony::MultiSim {
namespace {
/**
 * @brief Apply the original 32-byte C field limit including its terminator.
 * @param[in] text Borrowed input, possibly containing an embedded NUL.
 * @return Prefix borrowed from the same input for immediate copying.
 */
std::string_view MatchText(std::string_view text)
{
    return text.substr(0, std::min<size_t>(31, text.find('\0')));
}

/**
 * @brief Merge a validated stage into the tracker and the Legacy subset of failure bits.
 * @param[in] stage Original stage, ignored when outside the 32-bit mask.
 * @param[in,out] report Slot record protected by the caller's statistics lock.
 */
void MergeStage(SimMatchStage stage, SimMatchReport &report)
{
    const auto index = static_cast<int32_t>(stage);
    if (index < 0 || index >= 32) {
        return;
    }
    const uint32_t bit = 1U << index;
    report.simStages_ |= bit;
    switch (stage) {
        case SimMatchStage::OPC_SEND_FAILED:
        case SimMatchStage::CLOUD_FAILED:
        case SimMatchStage::OPKEY_URI_FAILED:
        case SimMatchStage::SIM_HELPER_FAILED:
        case SimMatchStage::SIM_QUERY_FAILED:
        case SimMatchStage::OPKEY_HELPER_FAILED:
        case SimMatchStage::RULE_QUERY_FAILED:
            report.simFailures_ |= bit;
            break;
        default:
            break;
    }
}

/**
 * @brief Map the original sparse card-type values to Core dump labels.
 * @param[in] type Raw CardType from the service.
 * @return The Legacy label or empty text for an unrecognized value.
 */
const char *CardLabel(int32_t type)
{
    switch (type) {
        case -1:
            return "UNKNOWN_CARD";
        case 10:
            return "SINGLE_MODE_SIM_CARD";
        case 20:
            return "SINGLE_MODE_USIM_CARD";
        case 30:
            return "SINGLE_MODE_RUIM_CARD";
        case 40:
            return "DUAL_MODE_CG_CARD";
        case 41:
            return "CT_NATIONAL_ROAMING_CARD";
        case 42:
            return "CU_DUAL_MODE_CARD";
        case 43:
            return "DUAL_MODE_TELECOM_LTE_CARD";
        case 50:
            return "DUAL_MODE_UG_CARD";
        case 60:
            return "SINGLE_MODE_ISIM_CARD";
        default:
            return "";
    }
}

/**
 * @brief Convert public state codes with the original enum converter's empty fallback.
 * @param[in] state Raw public state code.
 * @return Static state label or empty text.
 */
const char *StateLabel(int32_t state)
{
    constexpr std::array labels {"SIM_STATE_UNKNOWN", "SIM_STATE_NOT_PRESENT", "SIM_STATE_LOCKED",
        "SIM_STATE_NOT_READY", "SIM_STATE_READY", "SIM_STATE_LOADED"};
    return state >= 0 && static_cast<size_t>(state) < labels.size() ? labels[state] : "";
}

/**
 * @brief Convert either radio service's network type to the original dump spelling.
 * @param[in] technology Public radio technology code.
 * @return Static label or empty text outside the Legacy range.
 */
const char *RadioLabel(int32_t technology)
{
    constexpr std::array labels {"RADIO_TECHNOLOGY_UNKNOWN", "RADIO_TECHNOLOGY_GSM", "RADIO_TECHNOLOGY_1XRTT",
        "RADIO_TECHNOLOGY_WCDMA", "RADIO_TECHNOLOGY_HSPA", "RADIO_TECHNOLOGY_HSPAP", "RADIO_TECHNOLOGY_TD_SCDMA",
        "RADIO_TECHNOLOGY_EVDO", "RADIO_TECHNOLOGY_EHRPD", "RADIO_TECHNOLOGY_LTE", "RADIO_TECHNOLOGY_LTE_CA",
        "RADIO_TECHNOLOGY_IWLAN", "RADIO_TECHNOLOGY_NR"};
    return technology >= 0 && static_cast<size_t>(technology) < labels.size() ? labels[technology] : "";
}
} // namespace

SimMatchStatistics::SimMatchStatistics(const SimSlotCatalog &catalog)
{
    for (const auto &descriptor : catalog.Slots()) {
        simReports_.try_emplace(descriptor.simSlot_);
    }
}

bool SimMatchStatistics::HasSlot(SimSlotId slot) const
{
    std::lock_guard<std::mutex> lock(simStatisticsMutex_);
    return simReports_.count(slot) != 0;
}

void SimMatchStatistics::Reset(SimSlotId slot, int8_t cardState)
{
    std::lock_guard<std::mutex> lock(simStatisticsMutex_);
    if (auto row = simReports_.find(slot); row != simReports_.end()) {
        row->second = {};
        row->second.simCardState_ = cardState;
    }
}

void SimMatchStatistics::RecordResult(SimSlotId slot, std::string_view key, std::string_view name, int8_t matchState)
{
    std::lock_guard<std::mutex> lock(simStatisticsMutex_);
    if (auto row = simReports_.find(slot); row != simReports_.end()) {
        row->second.simOperatorKey_ = MatchText(key);
        row->second.simOperatorName_ = MatchText(name);
        row->second.simMatchState_ = matchState;
    }
}

void SimMatchStatistics::RecordStage(SimSlotId slot, SimMatchStage stage)
{
    std::lock_guard<std::mutex> lock(simStatisticsMutex_);
    const auto row = simReports_.find(slot);
    if (row == simReports_.end()) {
        return;
    }
    // A failed send contributes its own bit after removing earlier failures.
    if (stage == SimMatchStage::OPC_SENT || stage == SimMatchStage::OPC_SEND_FAILED) {
        row->second.simFailures_ = 0;
    }
    MergeStage(stage, row->second);
}

void SimMatchStatistics::RecordMonitorStage(const std::vector<SimSlotId> &recipients, SimMatchStage stage)
{
    std::lock_guard<std::mutex> lock(simStatisticsMutex_);
    for (const auto slot : recipients) {
        if (auto row = simReports_.find(slot); row != simReports_.end()) {
            MergeStage(stage, row->second);
        }
    }
}

void SimMatchStatistics::RecordReason(SimSlotId slot, SimMatchReason reason)
{
    std::lock_guard<std::mutex> lock(simStatisticsMutex_);
    const auto row = simReports_.find(slot);
    if (row != simReports_.end() && row->second.simReason_ == SimMatchReason::NONE) {
        row->second.simReason_ = reason;
    }
}

void SimMatchStatistics::RecordFile(SimSlotId slot, SimMatchField field, std::string_view text)
{
    std::lock_guard<std::mutex> lock(simStatisticsMutex_);
    const auto row = simReports_.find(slot);
    const auto index = static_cast<int32_t>(field);
    if (row == simReports_.end() || index < 0 || index >= 8) {
        return;
    }
    auto &report = row->second;
    report.simFiles_ |= static_cast<uint8_t>(1U << index);
    const auto bounded = MatchText(text);
    switch (field) {
        case SimMatchField::SPN:
            report.simSpn_ = bounded;
            break;
        case SimMatchField::GID1:
            report.simGid1_ = bounded;
            break;
        case SimMatchField::GID2:
            report.simGid2_ = bounded;
            break;
        case SimMatchField::MCCMNC:
            report.simMccMnc_ = bounded;
            break;
        default:
            break;
    }
}

std::optional<SimMatchReport> SimMatchStatistics::Read(SimSlotId slot) const
{
    std::lock_guard<std::mutex> lock(simStatisticsMutex_);
    const auto row = simReports_.find(slot);
    return row == simReports_.end() ? std::nullopt : std::make_optional(row->second);
}

std::string SimLegacyDiagnostics::Dump(const SimDumpTiming &timing, const std::vector<SimDumpSlot> &slots)
{
    std::string result = "CoreService:\nUsage:dump <command> [options]\nDescription:\n"
        "-core_service_info          dump all core_service information in the system\n"
        "-input_simulate <event>    simulate event from ohos core_service, "
        "supported events: login/logout/token_invalid\n"
        "-output_simulate <event>    simulate event output\n"
        "-show_log_level        show core_service SA's log level\n"
        "-set_log_level <level>     set core_service SA's log level\n"
        "-perf_dump         dump performance statistics\nOhos core_service service:\n";
    result += "BindTime = " + std::to_string(timing.simBindMs_) + "\nEndTime = " + std::to_string(timing.simEndMs_);
    result += "\nSpendTime = " + std::to_string(timing.simSpendMs_) + "\n";
    for (const auto &slot : slots) {
        if (!slot.simPresent_) {
            continue;
        }
        result += "SlotId = " + std::to_string(slot.simSlot_.simLegacySlotId_);
        result += slot.simActive_ ? "\nIsSimActive = TRUE" : "\nIsSimActive = FALSE";
        result += slot.simNrSupported_ ? "\nIsNrSupported = TRUE" : "\nIsNrSupported = FALSE";
        result += "\nSignalLevel = ";
        if (slot.simFirstSignal_) {
            result += std::to_string(*slot.simFirstSignal_);
        }
        result.append("\nCardType = ").append(CardLabel(slot.simCardType_));
        result.append("\nSimState = ").append(StateLabel(slot.simState_));
        result += "\nSpn = " + slot.simSpn_ + "\nOperatorName = " + slot.simOperatorName_;
        result.append("\nPsRadioTech = ").append(RadioLabel(slot.simPsRadioTech_));
        result.append("\nCsRadioTech = ").append(RadioLabel(slot.simCsRadioTech_)).append("\n");
    }
    return result + "\n";
}
} // namespace OHOS::Telephony::MultiSim
