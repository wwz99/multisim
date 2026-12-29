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
/** @file Card-side ES10b fields. Text is UTF-8 at this internal boundary. Payloads stay off diagnostic routes. */

#ifndef OHOS_TELEPHONY_MULTISIM_CARD_ESIM_PROVISIONING_CODEC_H
#define OHOS_TELEPHONY_MULTISIM_CARD_ESIM_PROVISIONING_CODEC_H

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace OHOS::Telephony::MultiSim {
/** @brief Original server fields in Base64 except for the literal matching identifier. */
struct SimAuthenticateConfig {
    std::string simMatchingId_;
    std::string simServerSigned1_;
    std::string simServerSignature1_;
    std::string simEuiccCiPkId_;
    std::string simServerCertificate_;
};

/** @brief The optional confirmation hash is raw Base64 content, unlike the three encoded ASN.1 nodes. */
struct SimPrepareConfig {
    std::string simSmdpSigned2_;
    std::string simSmdpSignature2_;
    std::string simHashCc_;
    std::string simSmdpCertificate_;
};

/** @brief Legacy notification fields are written in order, even on a partial installation response.
 * A complete notification belongs to this exchange only. Profile availability requires separate evidence.
 */
struct SimBppNotification {
    int32_t simSequence_ = 0;
    int32_t simOperation_ = 0;
    std::string simAddress_ {};
    std::string simIccid_ {};
    bool simComplete_ = false;
};

/** @brief Inner result only. The silent split default has code zero and no response. */
struct SimProvisioningBody {
    int32_t simCode_ = 0;
    std::string simResponse_ {};
    // Present only for BPP. Open failure can carry old fields but never confirms a new installation.
    std::optional<SimBppNotification> simNotification_ {};
};

/** @brief Validates the first package root and separates independently numbered STORE DATA sequences.
 * @param[in] package Borrowed Base64 from the local download caller.
 * @return Ordered hexadecimal segments, empty on a decode failure, C9 or missing or empty A3.
 */
std::vector<std::string> EncodeBppSegments(const std::string &package);

/** @brief Projects the last dispatched installation response, preserving spelling and partial metadata.
 * @param[in] hex Accumulated bytes through the last nonempty normal response, borrowed during conversion.
 * @return Raw response with the card error or the notification prefix decoded before the first missing field.
 */
SimProvisioningBody DecodeBppReceipt(const std::string &hex);

/** @brief Encodes BF38 with device capabilities from the verified endpoint.
 * @param[in] config Borrowed server fields.
 * @param[in] imei Validated decimal IMEI or IMEISV from the unique product mapping.
 * @return No value when the device context cannot be built. Otherwise STORE DATA hexadecimal text,
 *         including an empty command if the outer builder fails.
 */
std::optional<std::string> EncodeAuthentication(const SimAuthenticateConfig &config, const std::string &imei);

/** @brief Encodes BF21 in card order, omitting the hash node only for an absent input.
 * @param[in] config Borrowed download fields.
 * @return STORE DATA hexadecimal text or empty on builder failure.
 */
std::string EncodePrepare(const SimPrepareConfig &config);

/** @brief Converts a merged authentication response without exposing the transaction identifier.
 * @param[in] hex Complete borrowed card body.
 * @return Uppercase hex on success, transaction error or the untouched default on malformed input.
 */
SimProvisioningBody DecodeAuthentication(const std::string &hex);

/** @brief Applies the positive-only protocol error rule for Prepare.
 * @param[in] hex Complete borrowed card body.
 * @return Positive error, Base64 response or the untouched default for an unreadable root.
 */
SimProvisioningBody DecodePrepare(const std::string &hex);
} // namespace OHOS::Telephony::MultiSim
#endif // OHOS_TELEPHONY_MULTISIM_CARD_ESIM_PROVISIONING_CODEC_H
