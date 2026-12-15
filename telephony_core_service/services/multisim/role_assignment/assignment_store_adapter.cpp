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
#include "role_assignment/assignment_store_adapter.h"

#include <array>
#include <cstdint>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

namespace OHOS::Telephony::MultiSim {
namespace {
constexpr auto kPrimarySlot = "persist.telephony.MainSlotId";
constexpr auto kPrimaryIccid = "persist.telephony.MainCard.Iccid";
constexpr auto kDefaultDataSlot = "persist.telephony.MainCellularDataSlotId";
constexpr auto kUserPreference = "persist.telephony.userPreferPrimarySlot";
constexpr std::array<uint32_t, 64> SHA256_ROUND_CONSTANTS {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
/** @brief Rotates a 32-bit SHA-256 word right by the requested bit count. */
uint32_t Rotr(uint32_t x, uint32_t n) { return (x >> n) | (x << (32 - n)); }
/** @brief Hashes raw ICCID input with SHA-256 and returns uppercase hexadecimal Legacy encoding. */
std::string Sha256Hex(const std::string &input)
{
    std::vector<uint8_t> data(input.begin(), input.end());
    const uint64_t bitLength = static_cast<uint64_t>(data.size()) * 8;
    data.push_back(0x80);
    while (data.size() % 64 != 56) {
        data.push_back(0);
    }
    for (int shift = 56; shift >= 0; shift -= 8) {
        data.push_back(static_cast<uint8_t>((bitLength >> shift) & 0xff));
    }
    std::array<uint32_t, 8> h {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
        0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    for (size_t offset = 0; offset < data.size(); offset += 64) {
        uint32_t w[64] {};
        for (size_t i = 0; i < 16; ++i) {
            w[i] = (static_cast<uint32_t>(data[offset + 4 * i]) << 24) |
                (static_cast<uint32_t>(data[offset + 4 * i + 1]) << 16) |
                (static_cast<uint32_t>(data[offset + 4 * i + 2]) << 8) |
                static_cast<uint32_t>(data[offset + 4 * i + 3]);
        }
        for (size_t i = 16; i < 64; ++i) {
            const uint32_t s0 = Rotr(w[i - 15], 7) ^ Rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const uint32_t s1 = Rotr(w[i - 2], 17) ^ Rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a=h[0], b=h[1], c=h[2], d=h[3], e=h[4], f=h[5], g=h[6], hh=h[7];
        for (size_t i = 0; i < 64; ++i) {
            const uint32_t s1 = Rotr(e, 6) ^ Rotr(e, 11) ^ Rotr(e, 25);
            const uint32_t ch = (e & f) ^ ((~e) & g);
            const uint32_t t1 = hh + s1 + ch + SHA256_ROUND_CONSTANTS[i] + w[i];
            const uint32_t s0 = Rotr(a, 2) ^ Rotr(a, 13) ^ Rotr(a, 22);
            const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            const uint32_t t2 = s0 + maj;
            hh = g;
            g = f;
            f = e;
            e = d + t1;
            d = c;
            c = b;
            b = a;
            a = t1 + t2;
        }
        h[0] += a;
        h[1] += b;
        h[2] += c;
        h[3] += d;
        h[4] += e;
        h[5] += f;
        h[6] += g;
        h[7] += hh;
    }
    std::ostringstream out;
    out << std::uppercase << std::hex << std::setfill('0');
    for (uint32_t part : h) {
        out << std::setw(8) << part;
    }
    return out.str();
}
} // namespace

SimTrackedParameterOutcome SimAssignmentStoreAdapter::WriteTrackedParameter(
    const SimTrackedParameterOperation &operation, SimSlotId slot, const std::string &rawIccid, bool userSet)
{
    switch (operation.simKey_) {
        case SimTrackedParameterKey::Preference:
            return simAssignmentParameterPort_.WriteTrackedParameter(operation, kUserPreference,
                userSet ? "true" : "false");
        case SimTrackedParameterKey::PrimarySlot:
            return simAssignmentParameterPort_.WriteTrackedParameter(operation, kPrimarySlot,
                std::to_string(slot.simLegacySlotId_));
        case SimTrackedParameterKey::PrimaryIccid:
            return simAssignmentParameterPort_.WriteTrackedParameter(operation, kPrimaryIccid, Sha256Hex(rawIccid));
        case SimTrackedParameterKey::DefaultData:
            return simAssignmentParameterPort_.WriteTrackedParameter(operation, kDefaultDataSlot,
                std::to_string(slot.simLegacySlotId_));
        case SimTrackedParameterKey::Count:
            return {};
    }
    return {};
}

std::optional<SimTrackedParameterEvidence> SimAssignmentStoreAdapter::ReadTrackedParameterEvidence(
    const SimTrackedParameterOperation &operation)
{
    return simAssignmentParameterPort_.ReadTrackedParameterEvidence(operation);
}

SimTrackedParameterOutcome SimAssignmentStoreAdapter::RestorePrimaryParameter(
    const SimTrackedParameterOperation &operation, const SimPrimaryParameterSnapshot &old)
{
    if (!old.CanRestore()) {
        return {{0, true}, SimEffectKnowledge::ConfirmedNotApplied};
    }
    if (operation.simKey_ == SimTrackedParameterKey::PrimarySlot) {
        return simAssignmentParameterPort_.WriteTrackedParameter(operation, kPrimarySlot, old.simSlotText_);
    }
    if (operation.simKey_ == SimTrackedParameterKey::PrimaryIccid) {
        return simAssignmentParameterPort_.WriteTrackedParameter(operation, kPrimaryIccid, old.simMainIccidText_);
    }
    return {{-1, true}, SimEffectKnowledge::ConfirmedNotApplied};
}

SimRoleProviderOutcome SimAssignmentStoreAdapter::WriteDefaultRole(const SimRoleProviderOperation &operation)
{
    if (!simRoleProviderPort_ || operation.simRole_ == SimDefaultRole::Data) {
        return {-1, true, SimRoleProviderEffect::NotWritten};
    }
    constexpr auto uri = "datashare:///com.ohos.simability/sim/sim_info/set_card";
    const int32_t cardType = operation.simRole_ == SimDefaultRole::Voice ? 1 : 2;
    const int32_t simId = operation.simSubscription_ ? operation.simSubscription_->simLegacySimId_ : 0;
    return simRoleProviderPort_->UpdateDefaultCard(operation, uri, {{{"sim_id", simId}, {"card_type", cardType}}});
}

std::optional<SimRoleProviderEvidence> SimAssignmentStoreAdapter::ReadRoleProviderEvidence(
    const SimRoleProviderOperation &operation)
{
    return simRoleProviderPort_ ? simRoleProviderPort_->ReadRoleProviderEvidence(operation) : std::nullopt;
}

SimRoleStoreResult SimAssignmentStoreAdapter::WriteDefaultRole(const SimSetRoleCommand &)
{ return {-1, false, true}; }

/**
 * @brief Captures the original parameters before protocol CHECK, reading ICCID before slot as in Legacy.
 * @return Both original values. The snapshot is unconfirmed if either backend call fails or is unfinished.
 */
SimPrimaryParameterSnapshot SimAssignmentStoreAdapter::ReadPrimaryParameters()
{
    SimPrimaryParameterSnapshot result;
    const auto iccid = simAssignmentParameterPort_.Read(kPrimaryIccid, "", result.simMainIccidText_);
    const auto slot = simAssignmentParameterPort_.Read(kPrimarySlot, "", result.simSlotText_);
    if (!slot.simCallFinished_ || !iccid.simCallFinished_ || slot.simParameterResult_ != 0 ||
        iccid.simParameterResult_ != 0) {
        result = {{}, {}, false};
    }
    return result;
}

SimAssignmentParameterResult SimAssignmentStoreAdapter::WritePrimaryParameters(SimSlotId slot,
    const std::string &rawIccid)
{
    const auto slotWrite = simAssignmentParameterPort_.Write(kPrimarySlot, std::to_string(slot.simLegacySlotId_));
    if (!slotWrite.simCallFinished_ || rawIccid.empty()) {
        return slotWrite;
    }
    const auto iccidWrite = simAssignmentParameterPort_.Write(kPrimaryIccid, Sha256Hex(rawIccid));
    if (!iccidWrite.simCallFinished_) {
        return iccidWrite;
    }
    // Preserve both Legacy writes. The completed parameter errors are intentionally
    // observable to Role Assignment, but the legacy return value of this route does not report them.
    return iccidWrite.simParameterResult_ != 0 ? iccidWrite : slotWrite;
}

SimAssignmentParameterResult SimAssignmentStoreAdapter::RestorePrimaryIfLegacyValid(
    const SimPrimaryParameterSnapshot &old)
{
    if (!old.CanRestore()) {
        return {0, true};
    }
    const auto slot = simAssignmentParameterPort_.Write(kPrimarySlot, old.simSlotText_);
    if (!slot.simCallFinished_) {
        return slot;
    }
    const auto iccid = simAssignmentParameterPort_.Write(kPrimaryIccid, old.simMainIccidText_);
    if (!iccid.simCallFinished_) {
        return iccid;
    }
    return iccid.simParameterResult_ != 0 ? iccid : slot;
}

SimAssignmentParameterResult SimAssignmentStoreAdapter::WriteDefaultData(SimSlotId slot)
{ return simAssignmentParameterPort_.Write(kDefaultDataSlot, std::to_string(slot.simLegacySlotId_)); }

/** @brief Retains the legacy default of zero and interprets a signed decimal prefix. */
SimSlotId SimAssignmentStoreAdapter::ReadDefaultDataSlot()
{
    std::string slotText;
    const auto read = simAssignmentParameterPort_.Read(kDefaultDataSlot, "0", slotText);
    if (!read.simCallFinished_) {
        return {0};
    }
    std::istringstream slotValue(slotText);
    int32_t slot = 0;
    return {slotValue >> slot ? slot : 0};
}

SimAssignmentParameterResult SimAssignmentStoreAdapter::WriteUserPrimaryPreference(bool userSet)
{ return simAssignmentParameterPort_.Write(kUserPreference, userSet ? "true" : "false"); }
} // namespace OHOS::Telephony::MultiSim
