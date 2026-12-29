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
/** @file Card download correlation. Device ownership, block timers and close retries remain with the channel. */

#include "card/esim/provisioning/euicc_provisioning.h"

#include <utility>

namespace OHOS::Telephony::MultiSim {
namespace {
constexpr int32_t DATA_PROCESS_ERROR = 10006;
constexpr char16_t ISDR_AID[] = u"A0000005591010FFFFFFFF8900000100";

/** @brief Accepts decimal IMEI and IMEISV representations supported by the card encoder.
 * @param[in] digits Borrowed product identifier.
 * @return True for an encodable identifier.
 */
bool IsDeviceIdentity(const std::string &digits)
{
    return (digits.size() == 15 || digits.size() == 16) && digits.find_first_not_of("0123456789") == std::string::npos;
}
} // namespace

SimEuiccProvisioning::SimEuiccProvisioning(SimEuiccChannel &channel, const SimSessionRef &session,
    std::optional<SimVerifiedPortRoute> route)
    : simChannel_(channel), simSession_(session), simRoute_(std::move(route))
{}

SimProvisioningAdmission SimEuiccProvisioning::AuthenticateServer(const SimDownloadRequest &request,
    const SimAuthenticateConfig &config, const std::vector<SimEuiccImei> &mappings)
{
    if (!simRoute_ || simRoute_->simPhysicalEuiccDomain_.empty() || simRoute_->simRouteRevision_ == 0 ||
        simRoute_->simPortIndex_ < 0 || request.simPortIndex_ != simRoute_->simPortIndex_) {
        return SimProvisioningAdmission::UNMAPPED;
    }
    // Borrow only through encoding. A second matching row is ambiguous even when its value happens to agree.
    const std::string *imei = nullptr;
    for (const auto &mapping : mappings) {
        const auto &route = mapping.simRoute_;
        if (!(mapping.simSession_ == simSession_) ||
            route.simPhysicalEuiccDomain_ != simRoute_->simPhysicalEuiccDomain_ ||
            route.simPortIndex_ != simRoute_->simPortIndex_ ||
            route.simRouteRevision_ != simRoute_->simRouteRevision_) {
            continue;
        }
        if (imei || !IsDeviceIdentity(mapping.simImei_)) {
            return SimProvisioningAdmission::UNMAPPED;
        }
        imei = &mapping.simImei_;
    }
    if (!imei) {
        return SimProvisioningAdmission::UNMAPPED;
    }
    return Submit(request, Operation::AUTHENTICATE, EncodeAuthentication(config, *imei));
}

SimProvisioningAdmission SimEuiccProvisioning::PrepareDownload(const SimDownloadRequest &request,
    const SimPrepareConfig &config)
{
    return Submit(request, Operation::PREPARE, EncodePrepare(config));
}

/** @brief Registers the caller before device handoff and withdraws only a refused request.
 * @param[in] request Original local step and borrowed source route.
 * @param[in] operation Selects response interpretation for this request only.
 * @param[in] command Owned command or no value for a failed authentication context.
 * @return ACCEPTED when completion was delivered or is owed. REJECTED leaves no new obligation.
 */
SimProvisioningAdmission SimEuiccProvisioning::Submit(const SimDownloadRequest &request, Operation operation,
    std::optional<std::string> command)
{
    const auto &context = request.simContext_;
    const auto *target = std::get_if<SimCardApplicationTarget>(&context.simOriginTarget_);
    if (!target || !(*target == simSession_.simApplication_) || !context.simSentSession_ ||
        !(*context.simSentSession_ == simSession_) ||
        context.simStep_.simRequest_.simOwner_ != SimRequestOwner::LocalCard) {
        return SimProvisioningAdmission::REJECTED;
    }
    const SimEuiccOpenRef original {context.simStep_, simSession_};
    {
        std::lock_guard<std::mutex> guard(simDownloadMutex_);
        if (simStopped_ || simPending_) {
            return SimProvisioningAdmission::REJECTED;
        }
        // Preserve open error precedence. Even an encoding failure needs an engaged command until OnOpen.
        const bool encodingFailed = !command || (operation == Operation::PREPARE && command->empty());
        simPending_ = Pending {request, operation, std::move(command).value_or(""), encodingFailed};
    }
    // OpenExclusive may invoke FinishWait inline, including for an already occupied file.
    if (simChannel_.OpenExclusive(original)) {
        return SimProvisioningAdmission::ACCEPTED;
    }
    std::lock_guard<std::mutex> guard(simDownloadMutex_);
    if (Matches(original)) {
        simPending_.reset();
    }
    return SimProvisioningAdmission::REJECTED;
}

/** @brief Rejects cross-file and stale step or attempt events.
 * @param[in] original Association captured before device handoff.
 * @pre The download mutex is held.
 * @return True only for the pending request on this generation.
 */
bool SimEuiccProvisioning::Matches(const SimEuiccOpenRef &original) const
{
    return simPending_ && simSession_ == original.simSession_ &&
        simPending_->simRequest_.simContext_.simStep_ == original.simStep_;
}

SimProvisioningUpdate SimEuiccProvisioning::OnOpen(const SimEuiccOpenRef &original, SimEuiccOpenResult result,
    const std::optional<SimSessionRef> &current)
{
    std::lock_guard<std::mutex> guard(simDownloadMutex_);
    if (!Matches(original) || !simPending_->simCommand_) {
        return {};
    }
    auto &pending = *simPending_;
    pending.simDiscard_ = simStopped_ || !current || !(*current == simSession_);
    if (result.simCode_ != SimEuiccOpenCode::OK) {
        SimProvisioningResult outcome {pending.simRequest_, std::nullopt};
        if (!pending.simDiscard_) {
            outcome.simBody_ = SimProvisioningBody {static_cast<int32_t>(result.simCode_)};
        }
        simPending_.reset();
        return {{}, std::move(outcome)};
    }

    // Consume the grant once. Only the outer authentication builder may yield an empty STORE DATA.
    auto command = std::move(*pending.simCommand_);
    pending.simCommand_.reset();
    if (pending.simDiscard_ || pending.simEncodingFailed_) {
        return {simChannel_.CloseChannel(original, ISDR_AID)};
    }
    // StartApdu and CloseChannel return actions without calling the port under either lock.
    return {simChannel_.StartApdu(original, {SimEuiccApduMode::SPLIT, std::move(command)})};
}

SimProvisioningUpdate SimEuiccProvisioning::CompleteClose(const SimEuiccCommandRef &command,
    const std::optional<SimSessionRef> &current)
{
    std::lock_guard<std::mutex> guard(simDownloadMutex_);
    if (!Matches(command.simCaller_) || simPending_->simCommand_ || !(command.simLease_ == command.simCaller_)) {
        return {};
    }
    return Finish(simChannel_.CompleteClose(command), current);
}

SimProvisioningUpdate SimEuiccProvisioning::ExpireClose(const SimEuiccCommandRef &command,
    uint64_t elapsedMilliseconds, SimEuiccCloseRetry retry, const std::optional<SimSessionRef> &current)
{
    std::lock_guard<std::mutex> guard(simDownloadMutex_);
    if (!Matches(command.simCaller_) || simPending_->simCommand_ || !(command.simLease_ == command.simCaller_)) {
        return {};
    }
    return Finish(simChannel_.ExpireClose(command, elapsedMilliseconds, retry), current);
}

/** @brief Consumes only a channel-confirmed finish and rechecks the live card at delivery.
 * @param[in] action Close transition returned by the original channel.
 * @param[in] current Live session or absence after removal.
 * @pre The download mutex is held and the command matches the pending caller.
 * @return Retry or no action while pending, otherwise one result on the original route.
 */
SimProvisioningUpdate SimEuiccProvisioning::Finish(SimEuiccChannelAction action,
    const std::optional<SimSessionRef> &current)
{
    if (action.simAction_ != SimEuiccAction::FINISH) {
        return {std::move(action)};
    }
    auto pending = std::move(*simPending_);
    simPending_.reset();
    const auto &transfer = action.simResult_;
    SimProvisioningResult outcome {std::move(pending.simRequest_), std::nullopt};
    if (simStopped_ || pending.simDiscard_ || !current || !(*current == simSession_) ||
        transfer.simStatus_ == SimEuiccApduStatus::INVALIDATED) {
        return {{}, std::move(outcome)};
    }
    // An empty, missing, rejected-by-card or timed-out split response leaves the default inner result.
    SimProvisioningBody body;
    if (pending.simEncodingFailed_ || transfer.simStatus_ == SimEuiccApduStatus::REJECTED) {
        body.simCode_ = DATA_PROCESS_ERROR;
    } else if (transfer.simStatus_ == SimEuiccApduStatus::COMPLETE) {
        body = pending.simOperation_ == Operation::AUTHENTICATE ?
            DecodeAuthentication(transfer.simHex_) : DecodePrepare(transfer.simHex_);
    }
    outcome.simBody_ = std::move(body);
    return {{}, std::move(outcome)};
}

void SimEuiccProvisioning::Stop()
{
    {
        std::lock_guard<std::mutex> guard(simDownloadMutex_);
        simStopped_ = true;
    }
    // Stop may synchronously retire a pending open. Keep the original route alive through device drain.
    simChannel_.Stop();
}

bool SimEuiccProvisioning::IsDrained() const
{
    std::lock_guard<std::mutex> guard(simDownloadMutex_);
    return simStopped_ && !simPending_ && simChannel_.IsDrained();
}
} // namespace OHOS::Telephony::MultiSim
