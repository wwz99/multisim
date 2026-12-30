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

/*
 * Deprecated seam audit view (P2.7-T01). The card retires a legacy seam only when nothing consumes
 * it any more: the Legacy call sites are zero and the Target already carries the responsibility.
 * The view holds the consumer inventory measured on the audited tree and evaluates the removal
 * precondition per seam; every seam that still has consumers stays as a narrow port. The view
 * reads no build file and calls no grep; the counts are data the audit froze.
 */
#ifndef MULTISIM_CARD_RUNTIME_SIM_SEAM_AUDIT_VIEW_H
#define MULTISIM_CARD_RUNTIME_SIM_SEAM_AUDIT_VIEW_H

#include <cstdint>
#include <string>
#include <vector>

namespace OHOS::Telephony::MultiSim {
/** @brief One legacy seam and its consumer counts on the audited tree. */
struct SimSeamConsumers {
    /** @brief The seam symbol. */
    std::string simSeam_ = "";
    /** @brief Legacy call sites under services/sim. */
    int32_t simLegacyCallSites_ = 0;
    /** @brief Files under card/ that mention the seam name. */
    int32_t simTargetMentions_ = 0;
};

/** @brief The verdict on one seam. */
enum class SimSeamVerdict {
    /** @brief Still consumed: keep the narrow port. */
    SIM_SEAM_STAYS = 0,
    /** @brief No consumers and the Target carries it: removable. */
    SIM_SEAM_REMOVABLE = 1,
};

/** @brief Evaluates the removal precondition over the deprecated seam inventory. */
class SimSeamAuditView {
public:
    SimSeamAuditView() = default;

    /**
     * @brief The frozen consumer inventory of the 24 seams the task names.
     * @return The seams with their Legacy call-site and Target mention counts.
     */
    static std::vector<SimSeamConsumers> Inventory();

    /**
     * @brief The removal precondition: zero Legacy consumers and a Target mention.
     * @param[in] seam The seam with its counts.
     * @return SIM_SEAM_REMOVABLE only when nothing consumes the seam and the Target carries it.
     */
    static SimSeamVerdict Judge(const SimSeamConsumers &seam);
};
} // namespace OHOS::Telephony::MultiSim
#endif
