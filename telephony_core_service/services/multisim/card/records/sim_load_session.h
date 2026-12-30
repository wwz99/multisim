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
 * Load session replay (P2.6-T01). The runtime reproduces the Legacy load session measured by the
 * RealLoadRefresh characterization: the READY full round anchors the serial baffle, requests the
 * IMSI over the RIL and walks the family load set; an ICC refresh replays the same full round
 * through the default branch while the counted branches only bump the load counter for MBDN, the
 * CPHS mailbox, CSP and MSISDN and leave FDN, CFIS and CFF untouched. Stale replies inside the
 * half-int window are dropped; the no-serial and wraparound paths stay live.
 */
#ifndef MULTISIM_CARD_RECORDS_SIM_LOAD_SESSION_H
#define MULTISIM_CARD_RECORDS_SIM_LOAD_SESSION_H

#include <string>
#include <vector>

#include "card/records/files/sim_ef_path_router.h"

namespace OHOS::Telephony::MultiSim {
/** @brief Scripted modem side of one load chain: descriptor, invalid list and record payloads. */
class SimLoadTransport {
public:
    virtual ~SimLoadTransport() = default;

    /** @brief Returns the GET_RESPONSE descriptor payload, or "" when the chain stays unanswered. */
    virtual std::string DescriptorReply(unsigned fileId) const = 0;

    /** @brief Returns the SEEK reply: one byte per invalid record number, "" for none. */
    virtual std::string InvalidReply(unsigned fileId) const = 0;

    /** @brief Returns one READ_RECORD payload for the record number. */
    virtual std::string RecordReply(unsigned fileId, int recordNumber) const = 0;
};

/** @brief Replays the load session and summarizes it like the Legacy characterization. */
class SimRecordLoadSession {
public:
    SimRecordLoadSession() = default;

    /**
     * @brief Summarizes the family load walk as "imsi=<n> <hex>=<chain> ..." with "-" for files
     *     the family never loads; the whole string carries the "stage=<name> " prefix contract.
     * @param[in] family Card family that owns the placement table.
     * @param[in] fileIds Probe order identical to the Legacy characterization.
     * @param[in] transport Scripted modem side.
     */
    static std::string BuildLoadDigest(const std::string &stage, SimEfCardFamily family,
        const std::vector<unsigned> &fileIds, const SimLoadTransport &transport);

    /**
     * @brief Runs one load chain over the transport: "c0" alone when the descriptor stays
     *     unanswered or malformed, otherwise "c0,b2,..." with one entry per fetched record.
     * @param[in] fileId Elementary file the chain reads.
     * @param[in] transport Scripted modem side.
     */
    static std::string RunLoadChain(unsigned fileId, const SimLoadTransport &transport);

    /**
     * @brief The Legacy serial baffle: true when the reply must drop (stale inside the half-int
     *     window); the no-serial and wraparound paths stay live.
     * @param[in] lastSerialId Anchor captured at the round start.
     * @param[in] serialId Serial carried by the reply.
     */
    static bool StaleSerial(int lastSerialId, int serialId);

    /**
     * @brief The refresh branch counter: 1 for MBDN/CPHS mailbox/CSP/MSISDN, 0 for FDN/CFIS/CFF,
     *     and -1 for the default full-round branch.
     * @param[in] msgId Elementary file id handed to the refresh switch.
     */
    static int RefreshCountDelta(int msgId);
};
} // namespace OHOS::Telephony::MultiSim
#endif
