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

SimProvisioningAdmission SimEuiccProvisioning::LoadBoundProfilePackage(const SimDownloadRequest &request,
    const std::string &package)
{
    // Decode before entering the file lock. Open failure still takes precedence over an invalid package.
    return Submit(request, Operation::LOAD_BPP, std::string {}, EncodeBppSegments(package));
}

/** @brief Registers one raw STORE DATA block or GET RESPONSE on the current channel grant.
 * @param[in,out] install Cursor advanced only after a fresh grant on the original lease.
 * @pre The download mutex is held and the current segment exists unless this is a continuation.
 * @return One registered handoff. A continuation retains its original block deadline.
 */
SimProvisioningUpdate SimEuiccProvisioning::StartBppCommand(Installation &install)
{
    SimEuiccApdu apdu {SimEuiccApduMode::RAW, {}};
    if (install.simMoreBytes_) {
        apdu.simOverride_ = SimEuiccApduHeader {0, 0xC0, 0, 0, *install.simMoreBytes_};
    } else {
        // Each protocol segment is a separate STORE DATA, even when its last block has spare capacity.
        constexpr size_t BLOCK_HEX_DIGITS = 255 * 2;
        const auto &segment = install.simSegments_[install.simSegment_];
        const auto index = static_cast<int32_t>(install.simHexOffset_ / BLOCK_HEX_DIGITS);
        apdu.simHex_ = segment.substr(install.simHexOffset_, BLOCK_HEX_DIGITS);
        install.simHexOffset_ += apdu.simHex_.size();
        const bool last = install.simHexOffset_ == segment.size();
        apdu.simOverride_ = SimEuiccApduHeader {0x80, 0xE2, last ? 0x91 : 0x11, index,
            static_cast<int32_t>(apdu.simHex_.size() / 2)};
        if (last) {
            ++install.simSegment_;
            install.simHexOffset_ = 0;
        }
    }
    auto action = simChannel_.StartApdu(install.simSelection_, apdu);
    if (action.simAction_ == SimEuiccAction::TRANSMIT) {
        install.simWire_ = action.simRef_;
        if (install.simMoreBytes_) {
            action.simWaitMilliseconds_ = 0;
        } else {
            install.simTimer_ = action.simRef_;
            install.simBlockWaitMilliseconds_ = action.simWaitMilliseconds_;
        }
    }
    return {std::move(action)};
}

/** @brief Consumes only the pending same-AID selection, including Stop or expiry during port reentry.
 * @param[in] original Selection carried by the channel.
 * @param[in] result Original AID grant result.
 * @param[in] current Session observed by the host when forwarding this grant.
 * @pre The download mutex is held and the initial open has already been consumed.
 * @return Next wire command, cleanup on the original lease or no action for an unrelated event.
 */
SimProvisioningUpdate SimEuiccProvisioning::ResumeBpp(const SimEuiccOpenRef &original, SimEuiccOpenResult result,
    const std::optional<SimSessionRef> &current)
{
    auto &pending = *simPending_;
    auto &install = *pending.simInstallation_;
    if (!install.simAwaitingGrant_ || !(install.simSelection_ == original)) {
        return {};
    }
    install.simAwaitingGrant_ = false;
    pending.simDiscard_ = simStopped_ || !current || !(*current == simSession_) ||
        result.simCode_ != SimEuiccOpenCode::OK;
    if (pending.simDiscard_ || install.simLastTransfer_ == SimEuiccApduStatus::TIMEOUT) {
        return {simChannel_.CloseChannel({pending.simRequest_.simContext_.simStep_, simSession_}, ISDR_AID)};
    }
    return StartBppCommand(install);
}

/** @brief Folds a raw APDU wakeup with the original split sender's rules.
 * @param[in,out] install Response prefix and next segment protected by the download mutex.
 * @param[in] transfer Completed raw exchange for the active wire command.
 * @return True if the file owes another command on the same selection.
 */
bool SimEuiccProvisioning::MergeBppReply(Installation &install, const SimEuiccApduResult &transfer)
{
    install.simMoreBytes_.reset();
    install.simLastTransfer_ = transfer.simStatus_;
    if (transfer.simStatus_ == SimEuiccApduStatus::COMPLETE) {
        const bool more = transfer.simSw1_ == 0x61 && transfer.simSw2_ >= 0 && transfer.simSw2_ <= UINT8_MAX;
        if (!more && (transfer.simSw1_ != 0x90 || transfer.simSw2_ != 0)) {
            install.simLastTransfer_ = SimEuiccApduStatus::CARD_ERROR;
        } else if (transfer.simHex_.size() > install.simMerged_.max_size() - install.simMerged_.size()) {
            install.simLastTransfer_ = SimEuiccApduStatus::REJECTED;
            return false;
        } else {
            install.simMerged_ += transfer.simHex_;
            if (more) {
                install.simMoreBytes_ = transfer.simSw2_;
                return true;
            }
            if (!transfer.simHex_.empty()) {
                install.simDispatchedLength_ = install.simMerged_.size();
            }
        }
    }
    // Missing payload and card error wake the split sender just like an empty acknowledgment.
    install.simTimer_.reset();
    return install.simSegment_ < install.simSegments_.size();
}

SimProvisioningUpdate SimEuiccProvisioning::CompleteBppApdu(const SimEuiccCommandRef &command,
    const SimEuiccApduReply &reply, const std::optional<SimSessionRef> &current)
{
    SimEuiccOpenRef next;
    {
        std::lock_guard<std::mutex> guard(simDownloadMutex_);
        if (!simPending_ || !simPending_->simInstallation_) {
            return {};
        }
        auto &install = *simPending_->simInstallation_;
        if (!install.simWire_ || !(*install.simWire_ == command)) {
            return {};
        }
        // Unlike the raw client, a split caller ignores the immediate RIL status and keeps the timer armed.
        if (reply.simEvent_ == SimEuiccApduEvent::SUBMISSION_FAILED && !simStopped_ && current &&
            *current == simSession_) {
            return {};
        }
        auto action = simChannel_.CompleteApdu(command, reply, simStopped_ ? std::nullopt : current);
        if (action.simAction_ == SimEuiccAction::NONE) {
            return {};
        }
        install.simWire_.reset();
        if (action.simAction_ == SimEuiccAction::CLOSE) {
            simPending_->simDiscard_ = true;
            install.simTimer_.reset();
            return {std::move(action)};
        }
        if (!MergeBppReply(install, action.simResult_)) {
            return {simChannel_.CloseChannel(command.simLease_, ISDR_AID)};
        }
        // Reserve the next local step before reentering the port. The parent and lease keep the initial step.
        ++install.simSelection_.simStep_.simStep_;
        install.simAwaitingGrant_ = true;
        next = install.simSelection_;
    }
    // A completed RAW exchange leaves ISD-R selected. FinishWait dispatches OnOpen inline without either lock.
    if (simChannel_.OpenForAid(next, ISDR_AID)) {
        return {};
    }
    // A concurrent Stop may have sealed the channel before the next grant. Only the old lease can close it.
    std::lock_guard<std::mutex> guard(simDownloadMutex_);
    if (!Matches(command.simLease_)) {
        return {};
    }
    simPending_->simInstallation_->simAwaitingGrant_ = false;
    simPending_->simDiscard_ = true;
    return {simChannel_.CloseChannel(command.simLease_, ISDR_AID)};
}

SimProvisioningUpdate SimEuiccProvisioning::ExpireBppApdu(const SimEuiccCommandRef &block,
    uint64_t elapsedMilliseconds)
{
    std::lock_guard<std::mutex> guard(simDownloadMutex_);
    if (!simPending_ || !simPending_->simInstallation_) {
        return {};
    }
    auto &install = *simPending_->simInstallation_;
    if (!install.simTimer_ || !(*install.simTimer_ == block) ||
        elapsedMilliseconds < install.simBlockWaitMilliseconds_) {
        return {};
    }
    // During same-AID reentry there may be no active RAW operation. OnOpen then owes cleanup instead of GET.
    install.simTimer_.reset();
    install.simLastTransfer_ = SimEuiccApduStatus::TIMEOUT;
    if (!install.simWire_) {
        return {};
    }
    auto action = simChannel_.ExpireApdu(*install.simWire_, elapsedMilliseconds);
    install.simWire_.reset();
    return {std::move(action)};
}

/** @brief Registers the caller before device handoff and withdraws only a refused request.
 * @param[in] request Original local step and borrowed source route.
 * @param[in] operation Selects response interpretation for this request only.
 * @param[in] command Owned command or no value for a failed authentication context.
 * @param[in] segments Independently numbered STORE DATA segments for BPP, empty on decode failure.
 * @return ACCEPTED when completion was delivered or is owed. REJECTED leaves no new obligation.
 */
SimProvisioningAdmission SimEuiccProvisioning::Submit(const SimDownloadRequest &request, Operation operation,
    std::optional<std::string> command, std::vector<std::string> segments)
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
        const bool encodingFailed = !command || (operation == Operation::PREPARE && command->empty()) ||
            (operation == Operation::LOAD_BPP && segments.empty());
        simPending_ = Pending {request, operation, std::move(command).value_or(""), encodingFailed};
        if (operation == Operation::LOAD_BPP) {
            auto &install = simPending_->simInstallation_.emplace(Installation{});
            install.simSegments_ = std::move(segments);
            install.simSelection_ = original;
        }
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
    if (simPending_ && simPending_->simInstallation_ && !simPending_->simCommand_) {
        return ResumeBpp(original, result, current);
    }
    if (!Matches(original) || !simPending_->simCommand_) {
        return {};
    }
    auto &pending = *simPending_;
    pending.simDiscard_ = simStopped_ || !current || !(*current == simSession_);
    if (result.simCode_ != SimEuiccOpenCode::OK) {
        SimProvisioningResult outcome {pending.simRequest_, std::nullopt};
        if (!pending.simDiscard_) {
            // The file resets its BPP fields only after obtaining ISD-R. Failed opens retain the old prefix.
            if (pending.simInstallation_) {
                outcome.simBody_ = simLastBpp_;
                outcome.simBody_->simNotification_->simComplete_ = false;
            } else {
                outcome.simBody_.emplace();
            }
            outcome.simBody_->simCode_ = static_cast<int32_t>(result.simCode_);
        }
        simPending_.reset();
        return {{}, std::move(outcome)};
    }

    // Consume the grant once. Only the outer authentication builder may yield an empty STORE DATA.
    auto command = std::move(*pending.simCommand_);
    pending.simCommand_.reset();
    if (pending.simInstallation_) {
        simLastBpp_ = {0, {}, SimBppNotification {}};
    }
    if (pending.simDiscard_ || pending.simEncodingFailed_) {
        return {simChannel_.CloseChannel(original, ISDR_AID)};
    }
    if (pending.simInstallation_) {
        return StartBppCommand(*pending.simInstallation_);
    }
    // StartApdu and CloseChannel return actions without calling the port under either lock.
    return {simChannel_.StartApdu(original, {SimEuiccApduMode::SPLIT, std::move(command)})};
}

/** @brief Allows cleanup for the original lease or the last BPP wire step closed by the channel itself.
 * @param[in] command Captured close association. The channel checks the exact attempt before settlement.
 * @pre The download mutex is held.
 * @return True for a matching caller after the open grant has been consumed.
 */
bool SimEuiccProvisioning::MatchesClose(const SimEuiccCommandRef &command) const
{
    if (!Matches(command.simLease_) || simPending_->simCommand_) {
        return false;
    }
    const auto &install = simPending_->simInstallation_;
    return command.simCaller_ == command.simLease_ || (install && command.simCaller_ == install->simSelection_);
}

SimProvisioningUpdate SimEuiccProvisioning::CompleteClose(const SimEuiccCommandRef &command,
    const std::optional<SimSessionRef> &current)
{
    std::lock_guard<std::mutex> guard(simDownloadMutex_);
    if (!MatchesClose(command)) {
        return {};
    }
    return Finish(simChannel_.CompleteClose(command), current);
}

SimProvisioningUpdate SimEuiccProvisioning::ExpireClose(const SimEuiccCommandRef &command,
    uint64_t elapsedMilliseconds, SimEuiccCloseRetry retry, const std::optional<SimSessionRef> &current)
{
    std::lock_guard<std::mutex> guard(simDownloadMutex_);
    if (!MatchesClose(command)) {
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
    if (pending.simInstallation_) {
        const auto &install = *pending.simInstallation_;
        outcome.simLastBppTransfer_ = install.simLastTransfer_;
        if (pending.simEncodingFailed_) {
            simLastBpp_.simCode_ = DATA_PROCESS_ERROR;
        } else if (install.simDispatchedLength_ != 0) {
            // Parse the same first root that Legacy dispatched, excluding any unfinished trailing GET RESPONSE.
            simLastBpp_ = DecodeBppReceipt(install.simMerged_.substr(0, install.simDispatchedLength_));
        }
        outcome.simBody_ = simLastBpp_;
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
