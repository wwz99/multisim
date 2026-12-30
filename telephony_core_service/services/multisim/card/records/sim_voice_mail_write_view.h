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
 * Voice mail write decision view (P2.6-T03). The view encodes the Legacy voice mail and call
 * forwarding write decisions measured by the RealVoiceMailWrite characterization: an available
 * read cache lets the update reach the card carrying the original cached record (the modified
 * byte array never reaches the card) while the caller sees success, and an absent or unusable
 * cache produces no update and a false result. The modification is an explicit input so the
 * view records what the card receives, not what the caller intended.
 */
#ifndef MULTISIM_CARD_RECORDS_SIM_VOICE_MAIL_WRITE_VIEW_H
#define MULTISIM_CARD_RECORDS_SIM_VOICE_MAIL_WRITE_VIEW_H

#include <string>

namespace OHOS::Telephony::MultiSim {
/** @brief One voice mail write decision: whether the caller sees success and what the card gets. */
struct SimVoiceMailWrite {
    /** @brief True when the caller sees success. */
    bool simDone_ = false;
    /** @brief Number of update commands that reach the card (0 or 1). */
    int simWrites_ = 0;
    /** @brief The payload the card receives; empty when nothing reaches it. */
    std::string simWritten_;
};

/** @brief Encodes the Legacy voice mail write decision and the cache availability rule. */
class SimVoiceMailWriteView {
public:
    SimVoiceMailWriteView() = default;

    /**
     * @brief Decides one voice mail update: an available cache reaches the card as the original
     *     cached record with a success result, an absent cache produces no write and a false result.
     * @param[in] cachedRecord The read cache the Legacy write carries to the card.
     * @param[in] cacheAvailable True when the delivered read cache is usable for the update.
     */
    static SimVoiceMailWrite WritePayload(const std::string &cachedRecord, bool cacheAvailable);

    /**
     * @brief The CFIS usability rule: the cache must hold more than one byte and not be all 0xFF.
     * @param[in] cachedRecord The CFIS read cache.
     * @return True when the forwarding write may proceed.
     */
    static bool CfisAvailable(const std::string &cachedRecord);
};
} // namespace OHOS::Telephony::MultiSim
#endif
