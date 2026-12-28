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

#ifndef OHOS_TELEPHONY_MULTISIM_LEGACY_DIAGNOSTICS_H
#define OHOS_TELEPHONY_MULTISIM_LEGACY_DIAGNOSTICS_H

#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "infrastructure/assembly/slot_catalog.h"

namespace OHOS::Telephony::MultiSim {
/** @brief Original SIM_MATCH bit positions. Observing a stage never completes a business operation. */
enum class SimMatchStage : int32_t {
    SIM_HELPER_FAILED = 1, SIM_QUERY_FAILED = 3, OPKEY_HELPER_FAILED = 5, RULE_QUERY_FAILED = 7,
    OPKEY_BLOCKED = 8, OPKEY_VALID = 9, OPKEY_INVALID = 10, RECORDS_LOADED = 11, RECORDS_BLOCKED = 12,
    OPKEY_URI_FAILED = 15,
    OPC_UPDATED = 17, OPC_UPDATE_FAILED = 18, RESET_DATA_SHARE = 19, OPC_SENT = 20, OPC_SEND_FAILED = 21,
    CLOUD_FAILED = 23
};
enum class SimMatchReason { NONE, QUICK, RECORDS, DATA_SHARE, PARAMETER };
enum class SimMatchField { IMSI, ICCID, SPN, GID1, GID2, MCCMNC };

/** @brief Diagnostic projection only. IMSI and ICCID contribute presence bits but never their values. */
struct SimMatchReport {
    int8_t simCardState_ = 0;
    int8_t simMatchState_ = 0;
    std::string simOperatorKey_;
    std::string simOperatorName_;
    uint32_t simStages_ = 0;
    uint32_t simFailures_ = 0;
    uint8_t simFiles_ = 0;
    SimMatchReason simReason_ = SimMatchReason::NONE;
    std::string simSpn_;
    std::string simGid1_;
    std::string simGid2_;
    std::string simMccMnc_;
};

/** @brief Accumulate diagnostic fields per catalog slot. The mutex protects each update or snapshot. */
class SimMatchStatistics final {
public:
    /**
     * @brief Initialize empty masks for the supplied routing identities.
     * @param[in] catalog Borrowed for construction only. No dense slot numbering is assumed.
     */
    explicit SimMatchStatistics(const SimSlotCatalog &catalog);
    SimMatchStatistics(const SimMatchStatistics &) = delete;
    SimMatchStatistics &operator=(const SimMatchStatistics &) = delete;
    /**
     * @brief Test routing membership without creating a report.
     * @param[in] slot Slot to check.
     * @return True for catalog slots.
     */
    bool HasSlot(SimSlotId slot) const;
    /**
     * @brief Begin a new match, discarding previous diagnostic fields.
     * @param[in] slot Slot to reset.
     * @param[in] cardState Original public SIM state at the beginning of the timer.
     */
    void Reset(SimSlotId slot, int8_t cardState);
    /**
     * @brief Record only a result explicitly supplied by the matching Owner.
     * @param[in] slot Slot being matched.
     * @param[in] key Operator key borrowed through the bounded copy.
     * @param[in] name Operator name borrowed through the bounded copy.
     * @param[in] matchState Owner's diagnostic outcome, independent of timeout reporting.
     */
    void RecordResult(SimSlotId slot, std::string_view key, std::string_view name, int8_t matchState);
    /**
     * @brief Accumulate a single-slot stage. OPC sends replace the previous failure mask.
     * @param[in] slot Catalog identity, ignored if absent.
     * @param[in] stage Original bit index. Out-of-range values are ignored.
     */
    void RecordStage(SimSlotId slot, SimMatchStage stage);
    /**
     * @brief Record a Monitor-wide stage without single-slot OPC failure clearing.
     * @param[in] recipients Original Monitor recipients selected by the host, borrowed during the call.
     * @param[in] stage Diagnostic bit to merge into each eligible slot.
     */
    void RecordMonitorStage(const std::vector<SimSlotId> &recipients, SimMatchStage stage);
    /**
     * @brief Preserve the first nonzero cause of the match.
     * @param[in] slot Slot producing the observation.
     * @param[in] reason Cause supplied by its tracker.
     */
    void RecordReason(SimSlotId slot, SimMatchReason reason);
    /**
     * @brief Mark a matched file and copy only fields included in the historical report.
     * @param[in] slot Slot whose file was matched.
     * @param[in] field File bit position, ignored outside the eight-bit mask.
     * @param[in] text Borrowed file bytes, retained only for the four allowed fields.
     */
    void RecordFile(SimSlotId slot, SimMatchField field, std::string_view text);
    /**
     * @brief Snapshot a slot at timeout without consuming state or completing any request.
     * @param[in] slot Slot to report.
     * @return An independent copy, absent for unknown slots.
     */
    std::optional<SimMatchReport> Read(SimSlotId slot) const;

private:
    mutable std::mutex simStatisticsMutex_;
    std::map<SimSlotId, SimMatchReport> simReports_;
};

/** @brief Only the fields exposed by Core dump. Names arrive as UTF-8 from the platform boundary. */
struct SimDumpSlot {
    SimSlotId simSlot_;
    bool simPresent_;
    bool simActive_;
    bool simNrSupported_;
    std::optional<int32_t> simFirstSignal_;
    int32_t simCardType_;
    int32_t simState_;
    std::string simSpn_;
    std::string simOperatorName_;
    int32_t simPsRadioTech_;
    int32_t simCsRadioTech_;
};

/** @brief Three independently measured Core startup values in milliseconds. */
struct SimDumpTiming {
    int64_t simBindMs_;
    int64_t simEndMs_;
    int64_t simSpendMs_;
};

/** @brief Format the original Core diagnostic projection without access to subscriber identifiers. */
class SimLegacyDiagnostics final {
public:
    /**
     * @brief Emit help, service timings and present slots in the supplied platform order.
     * @param[in] timing Borrowed startup measurements.
     * @param[in] slots Borrowed public projections of the host's dump-visible slots.
     * @return Complete replacement text including the trailing blank line.
     */
    static std::string Dump(const SimDumpTiming &timing, const std::vector<SimDumpSlot> &slots);
};
} // namespace OHOS::Telephony::MultiSim
#endif
