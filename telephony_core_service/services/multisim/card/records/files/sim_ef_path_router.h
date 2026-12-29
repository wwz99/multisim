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
 * Card-family aware elementary-file path selection (P2.5-T01). The tables mirror the Legacy
 * file controllers as measured by the RealTransparentIo characterization: the shared GSM/USIM
 * build set reads 3F007F20 under the GSM dedicated file and 3F007FFF over the USIM ADF, the
 * ISIM build loads only the IMPI and IMSI records over the ADF, and the RUIM build adds the
 * DF_CDMA file under 3F007F25. The ICCID always answers from the master file.
 */
#ifndef MULTISIM_CARD_RECORDS_FILES_SIM_EF_PATH_ROUTER_H
#define MULTISIM_CARD_RECORDS_FILES_SIM_EF_PATH_ROUTER_H

#include <string>
#include <utility>
#include <vector>

namespace OHOS::Telephony::MultiSim {
/** @brief Card families whose elementary-file placement the router distinguishes. */
enum class SimEfCardFamily { SIM_GSM, SIM_USIM, SIM_ISIM, SIM_RUIM };

/** @brief Selects elementary-file paths per card family exactly as the Legacy controllers do. */
class SimEfPathRouter {
public:
    SimEfPathRouter() = default;

    /**
     * @brief Returns the path a load of the file would use under the family, or "" when unplaced.
     * @param[in] family Card family that owns the placement table.
     * @param[in] fileId Elementary-file identifier.
     */
    static std::string ResolveEfPath(SimEfCardFamily family, unsigned fileId);

    /**
     * @brief Returns the ordered build-time load set (fileId, path) of the family.
     * @param[in] family Card family whose initial build requests are replayed.
     */
    static std::vector<std::pair<unsigned, std::string>> BuildLoadSet(SimEfCardFamily family);
};
} // namespace OHOS::Telephony::MultiSim
#endif
