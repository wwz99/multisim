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
 * Linear record chain replay (P2.5-T02). The runtime drives one linear chain per elementary file
 * over a scripted transport: GET_RESPONSE opens the chain, a valid linear-fixed descriptor arms
 * the READ_RECORD loop that stops exactly at the declared record boundary, SEEK-invalid records
 * are skipped without a request, and an invalid descriptor, a malformed reply or a silent
 * transport aborts the chain with no reads. The per-family summary reproduces the Legacy chain
 * digests measured by the RealLinearRecords characterization.
 */
#ifndef MULTISIM_CARD_RECORDS_FILES_SIM_LINEAR_RECORD_RUNTIME_H
#define MULTISIM_CARD_RECORDS_FILES_SIM_LINEAR_RECORD_RUNTIME_H

#include <string>
#include <vector>

#include "card/records/files/sim_ef_path_router.h"

namespace OHOS::Telephony::MultiSim {
/** @brief Scripted modem side of one linear chain: descriptor, invalid list and record payloads. */
class SimLinearChainTransport {
public:
    virtual ~SimLinearChainTransport() = default;

    /**
     * @brief Returns the GET_RESPONSE descriptor payload, or "" when the chain stays unanswered.
     * @param[in] fileId Elementary file the descriptor describes.
     */
    virtual std::string DescriptorReply(unsigned fileId) const = 0;

    /**
     * @brief Returns the SEEK reply: one byte per invalid record number, "" for none.
     * @param[in] fileId Elementary file the invalid list belongs to.
     */
    virtual std::string InvalidReply(unsigned fileId) const = 0;

    /**
     * @brief Returns one READ_RECORD payload for the record number.
     * @param[in] fileId Elementary file being read.
     * @param[in] recordNumber One-based record number inside the declared boundary.
     */
    virtual std::string RecordReply(unsigned fileId, int recordNumber) const = 0;
};

/** @brief Replays linear record chains and summarizes them like the Legacy characterization. */
class SimLinearRecordRuntime {
public:
    SimLinearRecordRuntime() = default;

    /**
     * @brief Runs one chain and returns "<commands>:r<reads>", aborting with "c0:r0" on a missing
     *     or malformed descriptor and skipping SEEK-invalid records inside the boundary.
     * @param[in] fileId Elementary file the chain reads.
     * @param[in] transport Scripted modem side.
     */
    static std::string RunChain(unsigned fileId, const SimLinearChainTransport &transport);

    /**
     * @brief Summarizes the family probe list as "hex=<path>:<commands>:r<reads>" entries joined
     *     by spaces; unplaced files render as "hex=-", and the whole string carries the
     *     "family=<Legacy row name> " prefix used by the shared scenario.
     * @param[in] family Card family that owns the placement table.
     * @param[in] fileIds Probe order identical to the Legacy characterization.
     * @param[in] transport Scripted modem side.
     */
    static std::string BuildFamilyDigest(SimEfCardFamily family, const std::vector<unsigned> &fileIds,
        const SimLinearChainTransport &transport);

    /** @brief Returns true when the build-time load set of the family actually requests the file. */
    static bool FamilyLoads(SimEfCardFamily family, unsigned fileId);

    /**
     * @brief Returns true when the reply is a valid linear-fixed descriptor: 15 bytes, elementary
     *     file type, linear-fixed structure and a nonzero record size.
     * @param[in] descriptor GET_RESPONSE payload bytes.
     * @param[out] recordCount Declared record count (total length over record size).
     */
    static bool ParseDescriptor(const std::string &descriptor, int &recordCount);
};
} // namespace OHOS::Telephony::MultiSim
#endif
