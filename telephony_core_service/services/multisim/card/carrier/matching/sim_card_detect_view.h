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
 * Card file detect decision view (P4.5-T02). The view encodes the Legacy save decisions measured
 * by the RealCardDetect characterization: an absent ICCID is rejected before any provider access;
 * otherwise the existence lookup decides between an in-place update of a known card and an insert
 * of a new one, and an unreachable provider counts as "not known" so the save takes the insert
 * path. The view records the write the provider would see; it touches no provider itself.
 */
#ifndef MULTISIM_CARD_CARRIER_MATCHING_SIM_CARD_DETECT_VIEW_H
#define MULTISIM_CARD_CARRIER_MATCHING_SIM_CARD_DETECT_VIEW_H

#include <cstdint>
#include <string>

namespace OHOS::Telephony::MultiSim {
/** @brief Legacy card detect result codes. */
inline constexpr int32_t SIM_DETECT_SUCCESS = 0;
inline constexpr int32_t SIM_DETECT_ERR_ARGUMENT_INVALID = 83886082; // 0x5000002

/** @brief The write path a save takes. */
enum class SimDetectPath {
    /** @brief Rejected before the provider. */
    SIM_DETECT_REJECT = 0,
    /** @brief Insert a new card. */
    SIM_DETECT_INSERT = 1,
    /** @brief Update a known card. */
    SIM_DETECT_UPDATE = 2,
};

/** @brief The card observation the save carries. */
struct SimCardDetectData {
    /** @brief The ICCID; empty observations are rejected. */
    std::string simIccid_ = "";
    /** @brief The physical card index. */
    int32_t simPhyCard_ = 0;
    /** @brief The logical slot index. */
    int32_t simLsi_ = 0;
    /** @brief The MNC length. */
    int32_t simMncLen_ = 0;
};

/** @brief One card detect save decision: the result, the path and the columns written. */
struct SimCardDetectSave {
    /** @brief The caller-visible result code. */
    int32_t simResult_ = SIM_DETECT_ERR_ARGUMENT_INVALID;
    /** @brief The path the save took. */
    SimDetectPath simPath_ = SimDetectPath::SIM_DETECT_REJECT;
    /** @brief The columns the provider receives, as "key=value," in the Legacy order; empty on reject. */
    std::string simWrites_ = "";
};

/** @brief Encodes the Legacy card file detect decisions. */
class SimCardDetectView {
public:
    SimCardDetectView() = default;

    /**
     * @brief Decides one save.
     * @param[in] data The card observation.
     * @param[in] knownOnProvider True when the provider already holds the ICCID.
     * @param[in] providerReachable True when the provider answers the existence lookup.
     * @return The decision: reject, insert or update, with the columns written.
     */
    static SimCardDetectSave Save(const SimCardDetectData &data, bool knownOnProvider, bool providerReachable);
};
} // namespace OHOS::Telephony::MultiSim
#endif
