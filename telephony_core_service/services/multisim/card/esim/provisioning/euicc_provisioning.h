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
/** @file Local eUICC authentication and Prepare steps. The external service owns the download and network exchange. */

#ifndef OHOS_TELEPHONY_MULTISIM_CARD_ESIM_EUICC_PROVISIONING_H
#define OHOS_TELEPHONY_MULTISIM_CARD_ESIM_EUICC_PROVISIONING_H

#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "card/esim/channel/euicc_channel.h"
#include "card/esim/profile_requests.h"
#include "card/esim/provisioning/provisioning_codec.h"
#include "infrastructure/request/request_context.h"

namespace OHOS::Telephony::MultiSim {
/** @brief The host supplies a resolved Card session and preserves the original port independently of MEP routing. */
struct SimDownloadRequest {
    SimRequestContext simContext_;
    int32_t simPortIndex_;
};

/** @brief One product observation. The mapping is valid only for this endpoint, route revision and card generation. */
struct SimEuiccImei {
    SimSessionRef simSession_;
    SimVerifiedPortRoute simRoute_;
    std::string simImei_;
};

/** @brief Only ACCEPTED owns a result. UNMAPPED blocks submission pending product policy. */
enum class SimProvisioningAdmission { ACCEPTED, UNMAPPED, REJECTED };

/** @brief A completed local call has the original route. An absent body retires an invalidated request only. */
struct SimProvisioningResult {
    SimDownloadRequest simOriginal_;
    std::optional<SimProvisioningBody> simBody_;
};

/** @brief An open or close transition yields one device action, one caller outcome, or neither for a stale event. */
struct SimProvisioningUpdate {
    SimEuiccChannelAction simAction_ {};
    std::optional<SimProvisioningResult> simCompletion_ {};
};

/**
 * @brief Tracks one ordinary file's download step across exclusive open, split transfer and close.
 *
 * The host supplies the enabled file after slot validation. Register a fresh step for every invocation.
 * Route the channel port's FinishWait here, transmit through SimEuiccChannel and return close events here.
 * Keep this object, the borrowed channel and its port alive until stopped, drained and free of call frames.
 */
class SimEuiccProvisioning final {
public:
    /** @brief Binds the file to one verified session and optional product endpoint.
     * @param[in,out] channel Borrowed ordinary channel for the lifetime of the file.
     * @param[in] session Card generation of that channel.
     * @param[in] route Product-verified route, absent when authentication cannot be mapped.
     */
    SimEuiccProvisioning(SimEuiccChannel &channel, const SimSessionRef &session,
        std::optional<SimVerifiedPortRoute> route);
    /** @brief Only one owner may consume an open wait. */
    SimEuiccProvisioning(const SimEuiccProvisioning &) = delete;
    /** @brief Pending completion routes cannot be overwritten. */
    SimEuiccProvisioning &operator=(const SimEuiccProvisioning &) = delete;
    /** @brief Reply routing requires a stable address. */
    SimEuiccProvisioning(SimEuiccProvisioning &&) = delete;
    /** @brief The bound file cannot be replaced. */
    SimEuiccProvisioning &operator=(SimEuiccProvisioning &&) = delete;

    /** @brief Starts a local authentication only for one matching product identity.
     * A failed device context closes a granted channel without transmitting and returns 10006 after close.
     * @param[in] request Original download step and source.
     * @param[in] config Borrowed server inputs.
     * @param[in] mappings Borrowed product snapshot for the current endpoints.
     * @return Admission outcome. Only an accepted call may complete inline or later.
     * @retval UNMAPPED No unique usable identity. No device command is issued.
     */
    SimProvisioningAdmission AuthenticateServer(const SimDownloadRequest &request,
        const SimAuthenticateConfig &config, const std::vector<SimEuiccImei> &mappings);

    /** @brief Starts Prepare on the original card session without an IMEI lookup.
     * @param[in] request Original download step and source.
     * @param[in] config Borrowed download parameters.
     * @return ACCEPTED for an inline or outstanding wait, REJECTED for no admission.
     */
    SimProvisioningAdmission PrepareDownload(const SimDownloadRequest &request, const SimPrepareConfig &config);

    /** @brief Consumes the channel's original open wait once, including reentrant completion.
     * @param[in] original Registered association from FinishWait.
     * @param[in] result Channel grant or file error.
     * @param[in] current Live generation at dispatch, absent after removal.
     * @return First block, cleanup or the original open failure. Unrelated waits have no effect.
     */
    SimProvisioningUpdate OnOpen(const SimEuiccOpenRef &original, SimEuiccOpenResult result,
        const std::optional<SimSessionRef> &current);

    /** @brief Settles the caller after a matching normal close.
     * @param[in] command Original close attempt.
     * @param[in] current Live session or absence after replacement.
     * @return Original result once. Device end evidence still goes to SimEuiccChannel.
     */
    SimProvisioningUpdate CompleteClose(const SimEuiccCommandRef &command,
        const std::optional<SimSessionRef> &current);

    /** @brief Applies the existing close deadline without treating it as release evidence.
     * @param[in] command Original close attempt.
     * @param[in] elapsedMilliseconds Monotonic time since that attempt.
     * @param[in] retry Device permission for this exact attempt.
     * @param[in] current Live session at settlement.
     * @return Authorized retry, original outcome or no change.
     */
    SimProvisioningUpdate ExpireClose(const SimEuiccCommandRef &command, uint64_t elapsedMilliseconds,
        SimEuiccCloseRetry retry, const std::optional<SimSessionRef> &current);

    /** @brief Seals the file on shutdown or route replacement. Keep cleanup open through device confirmation. */
    void Stop();
    /** @brief Checks local wait retirement and channel drain after Stop.
     * @return True when no download or physical obligation remains. The host separately joins all call frames.
     */
    bool IsDrained() const;

private:
    enum class Operation { AUTHENTICATE, PREPARE };
    /** @brief An engaged command marks a pending open, including requests that must close without sending. */
    struct Pending {
        SimDownloadRequest simRequest_;
        Operation simOperation_;
        std::optional<std::string> simCommand_;
        bool simEncodingFailed_ = false;
        bool simDiscard_ = false;
    };

    SimProvisioningAdmission Submit(const SimDownloadRequest &request, Operation operation,
        std::optional<std::string> command);
    bool Matches(const SimEuiccOpenRef &original) const;
    SimProvisioningUpdate Finish(SimEuiccChannelAction action, const std::optional<SimSessionRef> &current);

    SimEuiccChannel &simChannel_;
    const SimSessionRef simSession_;
    const std::optional<SimVerifiedPortRoute> simRoute_;
    // Protects admission, the open handoff and one-time completion. Port callbacks always run unlocked.
    mutable std::mutex simDownloadMutex_;
    bool simStopped_ = false;
    std::optional<Pending> simPending_;
};
} // namespace OHOS::Telephony::MultiSim
#endif // OHOS_TELEPHONY_MULTISIM_CARD_ESIM_EUICC_PROVISIONING_H
