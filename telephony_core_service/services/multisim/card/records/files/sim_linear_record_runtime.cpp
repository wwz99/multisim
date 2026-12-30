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

#include "card/records/files/sim_linear_record_runtime.h"

#include <string>

namespace OHOS::Telephony::MultiSim {
namespace {
/** @brief Converts one hexadecimal nibble to its lowercase character. */
char HexDigit(unsigned value)
{
    static const char *digits = "0123456789abcdef";
    return digits[value & 0xF];
}

/** @brief Formats a file id as four lowercase hex digits. */
std::string HexFileId(unsigned fileId)
{
    std::string out;
    out += HexDigit(fileId >> 12);
    out += HexDigit(fileId >> 8);
    out += HexDigit(fileId >> 4);
    out += HexDigit(fileId);
    return out;
}

/** @brief Parses a hexadecimal payload into bytes; returns false on odd length or bad digits. */
bool HexToBytes(const std::string &payload, std::string &bytes)
{
    if (payload.size() % 2 != 0) {
        return false;
    }
    bytes.clear();
    bytes.reserve(payload.size() / 2);
    for (size_t i = 0; i < payload.size(); i += 2) {
        const auto nibble = [](char c) -> int {
            if (c >= '0' && c <= '9') {
                return c - '0';
            }
            if (c >= 'a' && c <= 'f') {
                return c - 'a' + 10;
            }
            if (c >= 'A' && c <= 'F') {
                return c - 'A' + 10;
            }
            return -1;
        };
        const int high = nibble(payload[i]);
        const int low = nibble(payload[i + 1]);
        if (high < 0 || low < 0) {
            return false;
        }
        bytes += static_cast<char>((high << 4) | low);
    }
    return true;
}
} // namespace

bool SimLinearRecordRuntime::ParseDescriptor(const std::string &descriptor, int &recordCount)
{
    std::string bytes;
    if (!HexToBytes(descriptor, bytes) || bytes.size() < 15) {
        return false;
    }
    const unsigned char type = static_cast<unsigned char>(bytes[6]);
    const unsigned char structure = static_cast<unsigned char>(bytes[13]);
    const unsigned char recordSize = static_cast<unsigned char>(bytes[14]);
    if (type != 0x04 || structure != 0x01 || recordSize == 0) {
        return false;
    }
    const int total = (static_cast<unsigned char>(bytes[2]) << 8) | static_cast<unsigned char>(bytes[3]);
    recordCount = total / recordSize;
    return recordCount > 0;
}

std::string SimLinearRecordRuntime::RunChain(unsigned fileId, const SimLinearChainTransport &transport)
{
    std::string commands = "c0";
    int reads = 0;
    int recordCount = 0;
    if (!ParseDescriptor(transport.DescriptorReply(fileId), recordCount)) {
        return commands + ":r" + std::to_string(reads);
    }
    std::string invalidBytes;
    if (!HexToBytes(transport.InvalidReply(fileId), invalidBytes)) {
        invalidBytes.clear();
    }
    for (int record = 1; record <= recordCount; ++record) {
        bool invalid = false;
        for (const char marked : invalidBytes) {
            if (static_cast<unsigned char>(marked) == static_cast<unsigned char>(record)) {
                invalid = true;
                break;
            }
        }
        if (invalid) {
            continue;
        }
        (void)transport.RecordReply(fileId, record);
        commands += ",b2";
        ++reads;
    }
    return commands + ":r" + std::to_string(reads);
}

std::string SimLinearRecordRuntime::BuildFamilyDigest(SimEfCardFamily family,
    const std::vector<unsigned> &fileIds, const SimLinearChainTransport &transport)
{
    std::string prefix;
    switch (family) {
        case SimEfCardFamily::SIM_USIM:
            prefix = "family-usim";
            break;
        case SimEfCardFamily::SIM_ISIM:
            prefix = "family-isim";
            break;
        case SimEfCardFamily::SIM_RUIM:
            prefix = "family-ruim";
            break;
        default:
            prefix = "family-sim";
            break;
    }
    std::string digest = "family=" + prefix;
    for (const unsigned fileId : fileIds) {
        digest += " " + HexFileId(fileId) + "=";
        if (!FamilyLoads(family, fileId)) {
            digest += "-";
            continue;
        }
        digest += SimEfPathRouter::ResolveEfPath(family, fileId) + ":" + RunChain(fileId, transport);
    }
    return digest;
}

bool SimLinearRecordRuntime::FamilyLoads(SimEfCardFamily family, unsigned fileId)
{
    for (const auto &entry : SimEfPathRouter::BuildLoadSet(family)) {
        if (entry.first == fileId) {
            return true;
        }
    }
    return false;
}
} // namespace OHOS::Telephony::MultiSim
