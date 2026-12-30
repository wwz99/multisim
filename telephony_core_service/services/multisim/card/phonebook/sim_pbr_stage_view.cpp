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

#include "card/phonebook/sim_pbr_stage_view.h"

namespace OHOS::Telephony::MultiSim {
namespace {
/** @brief Reads one hex character; -1 when it is not a hex digit. */
int HexValue(char ch)
{
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'a' && ch <= 'f') {
        return ch - 'a' + 10;
    }
    if (ch >= 'A' && ch <= 'F') {
        return ch - 'A' + 10;
    }
    return -1;
}

/** @brief Decodes hex text to bytes; an odd or non-hex record decodes to nothing. */
std::vector<uint8_t> HexToBytes(const std::string &record)
{
    std::vector<uint8_t> bytes;
    for (std::size_t index = 0; index + 1 < record.size(); index += 2) {
        const int high = HexValue(record[index]);
        const int low = HexValue(record[index + 1]);
        if (high < 0 || low < 0) {
            return {};
        }
        bytes.push_back(static_cast<uint8_t>((high << 4) | low));
    }
    return bytes;
}

/** @brief Stores one elementary file tag value ([efid hi, efid lo, sfi]) into the files. */
void StoreTag(SimPbrFiles &files, uint8_t tag, const std::vector<uint8_t> &value, bool type2)
{
    if (value.size() < 2) {
        return;
    }
    const int32_t efid = (static_cast<int32_t>(value[0]) << 8) | static_cast<int32_t>(value[1]);
    switch (tag) {
        case SIM_PBR_TAG_ADN:
            files.simAdnEf_ = efid;
            break;
        case SIM_PBR_TAG_EXT1:
            files.simExt1Ef_ = efid;
            break;
        case SIM_PBR_TAG_ANR:
            files.simAnrEf_ = efid;
            files.simAnrType2_ = type2;
            break;
        case SIM_PBR_TAG_IAP:
            files.simIapEf_ = efid;
            break;
        default:
            break;
    }
}
} // namespace

SimPbrFiles SimPbrStageView::ParseRecord(const std::string &record)
{
    SimPbrFiles files;
    const std::vector<uint8_t> bytes = HexToBytes(record);
    // The Legacy parser skips a record whose first byte is erased (0xFF) or too short.
    if (bytes.size() < 2 || bytes[0] == 0xFF) {
        return files;
    }
    // Walk the top-level TLV: [tag][len][container...]; each container holds [tag][len][efid, sfi].
    std::size_t position = 0;
    while (position + 1 < bytes.size()) {
        const uint8_t container = bytes[position];
        const uint8_t length = bytes[position + 1];
        position += 2;
        if (position + length > bytes.size()) {
            break;
        }
        const bool type2 = container == SIM_PBR_TYPE2;
        if (container == SIM_PBR_TYPE1 || container == SIM_PBR_TYPE2 || container == SIM_PBR_TYPE3) {
            std::size_t inner = position;
            const std::size_t end = position + length;
            while (inner + 1 < end) {
                const uint8_t tag = bytes[inner];
                const uint8_t tagLength = bytes[inner + 1];
                inner += 2;
                if (inner + tagLength > end) {
                    break;
                }
                StoreTag(files, tag, std::vector<uint8_t>(bytes.begin() + static_cast<long>(inner),
                    bytes.begin() + static_cast<long>(inner + tagLength)), type2);
                inner += tagLength;
            }
        }
        position += length;
    }
    return files;
}

SimPbrStage SimPbrStageView::FirstStage(const SimPbrFiles &files)
{
    // The Legacy loader requires both ADN and EXT1 before it selects the ADN read.
    return (files.simAdnEf_ != 0 && files.simExt1Ef_ != 0) ? SimPbrStage::SIM_PBR_READ_ADN : SimPbrStage::SIM_PBR_SKIP;
}

SimPbrStage SimPbrStageView::NextStage(const SimPbrFiles &files, bool adnStageDone)
{
    if (!adnStageDone || FirstStage(files) == SimPbrStage::SIM_PBR_SKIP) {
        return SimPbrStage::SIM_PBR_SKIP;
    }
    if (files.simAnrEf_ != 0) {
        return SimPbrStage::SIM_PBR_READ_ANR;
    }
    return SimPbrStage::SIM_PBR_DONE;
}

bool SimPbrStageView::LoadSuccess(const SimPbrFiles &files)
{
    return FirstStage(files) == SimPbrStage::SIM_PBR_READ_ADN;
}
} // namespace OHOS::Telephony::MultiSim
