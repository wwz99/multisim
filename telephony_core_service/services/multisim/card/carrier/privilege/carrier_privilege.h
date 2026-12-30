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

#ifndef OHOS_TELEPHONY_MULTISIM_CARD_CARRIER_PRIVILEGE_H
#define OHOS_TELEPHONY_MULTISIM_CARD_CARRIER_PRIVILEGE_H

#include <string>
#include <string_view>
#include <vector>

namespace OHOS::Telephony::MultiSim {
/** @brief Card availability observed by the session owner after its load or retry decision. */
enum class SimCarrierCardAvailability { UNAVAILABLE, AVAILABLE };

/** @brief Query status. SUCCESS includes a completed lookup with no matching rule. */
enum class SimCarrierPrivilegeStatus { SUCCESS, NO_SIM_CARD };

/** @brief One complete ARA-M entry. The digest retains its wire spelling and the package holds decoded bytes. */
struct SimCarrierPrivilegeRule final {
    std::string simCertificateHash_;
    // An empty effective package permits any package with the same certificate.
    std::string simPackageName_;
    // DB must be present. Its contents do not filter the caller in the existing query contract.
    std::string simAccessLimit_;
};

/**
 * @brief Owns the ordered rules decoded from one Card session response.
 *
 * The session owner supplies the current snapshot and availability together. It retains responsibility for
 * channel operations, retries and discarding snapshots on session replacement. Concurrent queries may share
 * a stable snapshot with separate output variables.
 */
class SimCarrierPrivilegeRules final {
public:
    /**
     * @brief Decodes the FF40 envelope and the complete prefix of its rules.
     * @param[in] response Card text borrowed only for this call.
     * @return An independent snapshot, empty on header failure or when no rule was completed.
     * @see IsEnvelopeAccepted
     */
    static SimCarrierPrivilegeRules Decode(std::string_view response);

    /**
     * @brief Distinguishes a rejected header from an accepted but empty rule list.
     * @return True once FF40 and its length were read, including when a later rule failed.
     */
    bool IsEnvelopeAccepted() const
    {
        return simEnvelopeAccepted_;
    }

    /**
     * @brief Exposes completed entries in card order, including the effective package on each rule.
     * @return Read-only borrow valid while this snapshot remains alive and unchanged.
     */
    const std::vector<SimCarrierPrivilegeRule> &ReadRules() const &
    {
        return simRules_;
    }

    /** @brief Prevents borrowing entries from a temporary snapshot. */
    const std::vector<SimCarrierPrivilegeRule> &ReadRules() const && = delete;

    /**
     * @brief Evaluates the built-in identity used by the existing controller entry.
     * @param[in] availability Current session availability after loading.
     * @param[out] granted Overwritten on every path, false on absence or mismatch.
     * @return Status of the lookup, independent of a successful caller match.
     * @retval NO_SIM_CARD The session reports an unavailable card.
     * @retval SUCCESS The card is available.
     * @warning The built-in identity does not authenticate a product caller.
     */
    SimCarrierPrivilegeStatus HasOperatorPrivileges(SimCarrierCardAvailability availability, bool &granted) const;

    /**
     * @brief Tests a trusted caller identity against this response without retaining the inputs.
     * @param[in] availability Current session availability after loading.
     * @param[in] certificateHash Borrowed digest text, compared case-sensitively after trimming.
     * @param[in] packageName Borrowed package name, trimmed only on the caller side.
     * @param[out] granted Overwritten with the match result, false for an unavailable card.
     * @return Status of the lookup.
     * @retval NO_SIM_CARD Unavailable, even if this snapshot would match.
     * @retval SUCCESS Available, including empty lists and mismatches.
     * @pre The caller supplies identity from the existing permission boundary.
     */
    SimCarrierPrivilegeStatus HasOperatorPrivileges(SimCarrierCardAvailability availability,
        std::string_view certificateHash, std::string_view packageName, bool &granted) const;

private:
    bool simEnvelopeAccepted_ = false;
    std::vector<SimCarrierPrivilegeRule> simRules_;
};
} // namespace OHOS::Telephony::MultiSim
#endif // OHOS_TELEPHONY_MULTISIM_CARD_CARRIER_PRIVILEGE_H
