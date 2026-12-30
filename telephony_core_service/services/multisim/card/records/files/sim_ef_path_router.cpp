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
 * Implementation of the card-family elementary-file tables. Every value is a Legacy-measured
 * request path from the P2.5-T01 characterization; unplaced files answer with an empty path
 * exactly as the Legacy controllers do when their switches have no entry.
 */
#include "sim_ef_path_router.h"

namespace OHOS::Telephony::MultiSim {
namespace {
/** @brief The shared build set measured under the GSM dedicated file and the USIM ADF. */
constexpr unsigned SHARED_BUILD_SET[] = {0x6FAD, 0x6F38, 0x6F3E, 0x6F3F, 0x6FCB, 0x6F13, 0x6F11};

/** @brief Appends one entry to the load set under construction. */
void AppendLoad(std::vector<std::pair<unsigned, std::string>> &set, unsigned fileId, const std::string &path)
{
    set.emplace_back(fileId, path);
}
} // namespace

std::string SimEfPathRouter::ResolveEfPath(SimEfCardFamily family, unsigned fileId)
{
    constexpr unsigned FILE_ICCID = 0x2FE2;
    constexpr unsigned FILE_IMPI = 0x6F02;
    constexpr unsigned FILE_IMSI = 0x6F07;
    constexpr unsigned FILE_CDMA_DIR = 0x6F41;
    constexpr unsigned FILE_ADN = 0x6F3A;
    constexpr unsigned FILE_FDN = 0x6F3B;
    if (fileId == FILE_ICCID) {
        return "3F00";
    }
    switch (family) {
        case SimEfCardFamily::SIM_GSM:
            for (unsigned shared : SHARED_BUILD_SET) {
                if (shared == fileId) {
                    return "3F007F20";
                }
            }
            break;
        case SimEfCardFamily::SIM_USIM:
            for (unsigned shared : SHARED_BUILD_SET) {
                if (shared == fileId) {
                    return "3F007FFF";
                }
            }
            if (fileId == FILE_IMPI || fileId == FILE_IMSI) {
                return "3F007FFF";
            }
            break;
        case SimEfCardFamily::SIM_ISIM:
            if (fileId == FILE_IMPI || fileId == FILE_IMSI) {
                return "3F007FFF";
            }
            break;
        case SimEfCardFamily::SIM_RUIM:
            if (fileId == FILE_CDMA_DIR) {
                return "3F007F25";
            }
            break;
    }
    if (fileId == FILE_ADN || fileId == FILE_FDN) {
        return "3F007F10";
    }
    return "";
}

std::vector<std::pair<unsigned, std::string>> SimEfPathRouter::BuildLoadSet(SimEfCardFamily family)
{
    std::vector<std::pair<unsigned, std::string>> set;
    AppendLoad(set, 0x2FE2, "3F00");
    switch (family) {
        case SimEfCardFamily::SIM_GSM:
            for (unsigned shared : SHARED_BUILD_SET) {
                AppendLoad(set, shared, "3F007F20");
            }
            break;
        case SimEfCardFamily::SIM_USIM:
            for (unsigned shared : SHARED_BUILD_SET) {
                AppendLoad(set, shared, "3F007FFF");
            }
            break;
        case SimEfCardFamily::SIM_ISIM:
            // The ISIM build requests only the IMPI and IMSI records over the ADF.
            set.clear();
            AppendLoad(set, 0x6F02, "3F007FFF");
            AppendLoad(set, 0x6F07, "3F007FFF");
            break;
        case SimEfCardFamily::SIM_RUIM:
            set.clear();
            AppendLoad(set, 0x2FE2, "3F00");
            AppendLoad(set, 0x6F41, "3F007F25");
            break;
    }
    return set;
}
} // namespace OHOS::Telephony::MultiSim
