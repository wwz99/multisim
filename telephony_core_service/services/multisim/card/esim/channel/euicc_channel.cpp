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
/** @file Serializes Card channel decisions and associates each APDU and close with the original route. */

#include "card/esim/channel/euicc_channel.h"

#include <utility>

namespace OHOS::Telephony::MultiSim {
namespace {
constexpr uint32_t EXCLUSIVE_WAIT_MILLISECONDS = 8000;
constexpr uint32_t REUSABLE_WAIT_MILLISECONDS = 5000;
constexpr char16_t ISDR_AID[] = u"A0000005591010FFFFFFFF8900000100";
constexpr int32_t MEP_COMMAND_PORT = 0;
constexpr uint32_t BLOCK_WAIT_MILLISECONDS = 20000;
constexpr uint32_t CLOSE_WAIT_MILLISECONDS = 4000;
constexpr size_t HEX_DIGITS_PER_BYTE = 2;
constexpr size_t BLOCK_BYTES = 255;
constexpr int32_t STORE_DATA_CLASS = 0x80;
constexpr int32_t STORE_DATA = 0xE2;
constexpr int32_t INTERMEDIATE_BLOCK = 0x11;
constexpr int32_t LAST_BLOCK = 0x91;
constexpr int32_t GET_RESPONSE = 0xC0;
constexpr int32_t MORE_RESPONSE = 0x61;
constexpr int32_t NORMAL_END = 0x90;
constexpr int32_t CLOSE_FAILED = 10004;
constexpr int32_t DATA_PROCESS_ERROR = 10006;
constexpr int32_t WAIT_TIMEOUT = 10007;
} // namespace

SimEuiccChannel::SimEuiccChannel(const SimSessionRef &session, SimEuiccChannelPort &port, bool supportsMep)
    : simSession_(session), simPort_(port),
      simCommandPort_(supportsMep ? std::optional<int32_t>(MEP_COMMAND_PORT) : std::nullopt)
{}

bool SimEuiccChannel::OpenExclusive(const SimEuiccOpenRef &request)
{
    return Submit({request, ISDR_AID, EXCLUSIVE_WAIT_MILLISECONDS, simCommandPort_}, Access::EXCLUSIVE);
}

bool SimEuiccChannel::OpenForAid(const SimEuiccOpenRef &request, const std::u16string &aid)
{
    return Submit({request, aid, REUSABLE_WAIT_MILLISECONDS, simCommandPort_}, Access::ALLOW_SAME_AID);
}

bool SimEuiccChannel::Submit(const SimEuiccOpenCommand &command, Access access)
{
    const auto &original = command.simOriginal_;
    if (!IsLocalRequest(original)) {
        return false;
    }

    std::optional<SimEuiccOpenResult> immediate;
    {
        std::lock_guard<std::mutex> guard(simChannelMutex_);
        if (simStopped_) {
            return false;
        }
        // The APDU entry checks for an empty AID even when the selected channel is busy.
        if (command.simAid_.empty()) {
            immediate = SimEuiccOpenResult {SimEuiccOpenCode::AID_EMPTY};
        } else if (simPhase_ == Phase::OPEN) {
            if (access == Access::EXCLUSIVE) {
                immediate = SimEuiccOpenResult {SimEuiccOpenCode::CHANNEL_IN_USE};
            } else if (command.simAid_ != simOpen_.simAid_) {
                immediate = SimEuiccOpenResult {SimEuiccOpenCode::OTHER_AID};
            } else {
                simGrant_ = original;
                immediate = SimEuiccOpenResult {SimEuiccOpenCode::OK, simChannelId_};
            }
        } else if (simPhase_ != Phase::IDLE) {
            return false;
        } else {
            // Register before handing off. An inline reply can now settle this exact wait.
            simOpen_ = command;
            simPhase_ = Phase::WAITING;
        }
    }
    if (immediate) {
        simPort_.FinishWait(original, *immediate);
        return true;
    }
    if (simPort_.TryOpen(command)) {
        return true;
    }
    // A refused lease has no device effects. Stop or the deadline may already have delivered the failure.
    std::lock_guard<std::mutex> guard(simChannelMutex_);
    const bool settled = simPhase_ == Phase::ABANDONED;
    if (simOpen_.simOriginal_ == original && (settled || simPhase_ == Phase::WAITING)) {
        simOpen_ = {};
        simPhase_ = Phase::IDLE;
    }
    return settled;
}

bool SimEuiccChannel::CompleteOpen(const SimEuiccOpenRef &original, std::optional<int32_t> channelId,
    const std::optional<SimSessionRef> &current)
{
    bool notify = false;
    bool closeSpare = false;
    SimEuiccOpenResult result {SimEuiccOpenCode::OPEN_FAILED};
    {
        std::lock_guard<std::mutex> guard(simChannelMutex_);
        if (!channelId || !(original == simOpen_.simOriginal_) ||
            (simPhase_ != Phase::WAITING && simPhase_ != Phase::ABANDONED)) {
            return false;
        }
        // A received rejection settles a live wait independently of the channel validity check.
        notify = simPhase_ == Phase::WAITING;
        simPhase_ = Phase::RETIRING;
        if (*channelId > 0) {
            simChannelId_ = *channelId;
            if (notify && current && *current == simSession_) {
                simPhase_ = Phase::OPEN;
                simGrant_ = original;
                result = {SimEuiccOpenCode::OK, *channelId};
            } else {
                // Commit retirement before dispatch so a duplicate cannot submit a second close.
                closeSpare = true;
            }
        }
    }
    if (closeSpare) {
        simPort_.CloseSpare(original, *channelId);
    }
    if (notify) {
        simPort_.FinishWait(original, result);
    }
    return true;
}

bool SimEuiccChannel::ExpireWait(const SimEuiccOpenRef &original, uint64_t elapsedMilliseconds)
{
    {
        std::lock_guard<std::mutex> guard(simChannelMutex_);
        if (simPhase_ != Phase::WAITING || !(simOpen_.simOriginal_ == original) ||
            elapsedMilliseconds < simOpen_.simWaitMilliseconds_) {
            return false;
        }
        simPhase_ = Phase::ABANDONED;
    }
    simPort_.FinishWait(original, {SimEuiccOpenCode::OPEN_FAILED});
    return true;
}

bool SimEuiccChannel::ConfirmEnd(const SimEuiccChannelEnd &evidence)
{
    std::lock_guard<std::mutex> guard(simChannelMutex_);
    if ((simPhase_ != Phase::RETIRING && simPhase_ != Phase::ABANDONED && simPhase_ != Phase::OPEN) ||
        !(simOpen_.simOriginal_ == evidence.simOriginal_) ||
        simChannelId_ != evidence.simChannelId_ || !evidence.simCommandEnded_ || !evidence.simResourceReusable_) {
        return false;
    }
    // A timeout or local close acknowledgement alone cannot make the route available again.
    simPhase_ = Phase::IDLE;
    simChannelId_ = 0;
    simGrant_.reset();
    simOpen_ = {};
    return true;
}

void SimEuiccChannel::Stop()
{
    SimEuiccOpenRef original;
    {
        std::lock_guard<std::mutex> guard(simChannelMutex_);
        simStopped_ = true;
        if (simPhase_ != Phase::WAITING) {
            return;
        }
        simPhase_ = Phase::ABANDONED;
        original = simOpen_.simOriginal_;
    }
    simPort_.FinishWait(original, {SimEuiccOpenCode::OPEN_FAILED});
}

bool SimEuiccChannel::IsDrained() const
{
    std::lock_guard<std::mutex> guard(simChannelMutex_);
    return simStopped_ && simPhase_ == Phase::IDLE;
}

/** @brief Verifies the entire immutable session and local request namespace before taking a grant.
 * @param[in] request Candidate open, transfer or close step.
 * @return True for a nonzero local request in this file's generation and epoch.
 */
bool SimEuiccChannel::IsLocalRequest(const SimEuiccOpenRef &request) const
{
    const auto &id = request.simStep_.simRequest_;
    return request.simSession_ == simSession_ && simSession_.simSessionGeneration_ != 0 &&
        id.simEpoch_ == simSession_.simEpoch_ && id.simOwner_ == SimRequestOwner::LocalCard && id.simValue_ != 0;
}

SimEuiccChannelAction SimEuiccChannel::StartApdu(const SimEuiccOpenRef &request, const SimEuiccApdu &apdu)
{
    std::lock_guard<std::mutex> guard(simChannelMutex_);
    if (simStopped_ || simPhase_ != Phase::OPEN || !simGrant_ || !(*simGrant_ == request)) {
        return {};
    }
    // A same-AID caller has its own completion step but must keep the first open's device association.
    simGrant_.reset();
    simTransfer_ = {};
    simTransfer_.simCommand_ = {simOpen_.simOriginal_, request, simChannelId_, 0};
    const bool fileMode = apdu.simMode_ == SimEuiccApduMode::SPLIT || apdu.simMode_ == SimEuiccApduMode::SINGLE;
    if (apdu.simHex_.size() > INT32_MAX || (apdu.simMode_ != SimEuiccApduMode::RAW &&
        (!fileMode || apdu.simOverride_))) {
        simTransfer_.simResult_ = {SimEuiccApduStatus::REJECTED, DATA_PROCESS_ERROR};
        return BeginClose();
    }
    simTransfer_.simApdu_ = apdu;
    simPhase_ = Phase::TRANSMITTING;
    return NextBlock();
}

/** @brief Builds the next STORE DATA block and establishes a fresh timer association.
 * @pre The channel lock is held and the offset lies within the owned encoded command.
 * @return A single submission. Empty data still produces one terminal header.
 */
SimEuiccChannelAction SimEuiccChannel::NextBlock()
{
    auto &transfer = simTransfer_;
    const auto &input = transfer.simApdu_;
    const size_t offset = transfer.simOffset_;
    const size_t remaining = input.simHex_.size() - offset;
    const bool more = remaining / HEX_DIGITS_PER_BYTE > BLOCK_BYTES;
    const size_t length = more ? BLOCK_BYTES * HEX_DIGITS_PER_BYTE : remaining;
    const auto index = static_cast<int32_t>(offset / (BLOCK_BYTES * HEX_DIGITS_PER_BYTE));
    const auto bytes = static_cast<int32_t>(length / HEX_DIGITS_PER_BYTE);
    SimEuiccApduHeader header {STORE_DATA_CLASS, STORE_DATA, more ? INTERMEDIATE_BLOCK : LAST_BLOCK, index, bytes};
    // The raw entry uses just the first command from the codec, even when the caller overrides its header.
    transfer.simOffset_ += length;
    transfer.simCommand_.simSequence_ = ++simWireSequence_;
    transfer.simBlock_ = transfer.simCommand_;
    return {SimEuiccAction::TRANSMIT, transfer.simCommand_, BLOCK_WAIT_MILLISECONDS,
        input.simOverride_.value_or(header), input.simHex_.substr(offset, length)};
}

SimEuiccChannelAction SimEuiccChannel::CompleteApdu(const SimEuiccCommandRef &command,
    const SimEuiccApduReply &reply, const std::optional<SimSessionRef> &current)
{
    std::lock_guard<std::mutex> guard(simChannelMutex_);
    auto &transfer = simTransfer_;
    if (simPhase_ != Phase::TRANSMITTING || !(command == transfer.simCommand_)) {
        return {};
    }
    if (simStopped_ || !current || !(*current == simSession_)) {
        transfer.simResult_ = {SimEuiccApduStatus::INVALIDATED};
        return BeginClose();
    }
    if (reply.simEvent_ == SimEuiccApduEvent::SUBMISSION_FAILED) {
        // Split and GET RESPONSE ignore the immediate RIL return and continue waiting on the block timer.
        if (transfer.simApdu_.simMode_ == SimEuiccApduMode::SPLIT || !(command == transfer.simBlock_)) {
            return {};
        }
        transfer.simResult_ = {SimEuiccApduStatus::REJECTED, DATA_PROCESS_ERROR};
        return BeginClose();
    }
    if (transfer.simApdu_.simMode_ != SimEuiccApduMode::RAW) {
        return MergeReply(reply);
    }
    // Raw APDU returns SW1/SW2 verbatim, including 61xx. It leaves the selected AID reusable.
    SimEuiccChannelAction action {SimEuiccAction::FINISH, command};
    if (reply.simEvent_ == SimEuiccApduEvent::MISSING_PAYLOAD) {
        action.simResult_.simStatus_ = SimEuiccApduStatus::NO_PAYLOAD;
    } else {
        action.simResult_ = {SimEuiccApduStatus::COMPLETE, 0, reply.simSw1_, reply.simSw2_, reply.simHex_};
    }
    simPhase_ = Phase::OPEN;
    simTransfer_ = {};
    return action;
}

/** @brief Merges successful response bytes and consumes one fragment acknowledgement.
 * @param[in] reply Payload for the exact wire command, or a wakeup without a payload.
 * @pre The channel lock is held and the application session has been checked.
 * @return GET RESPONSE under the same timer, the next block or ordinary cleanup.
 */
SimEuiccChannelAction SimEuiccChannel::MergeReply(const SimEuiccApduReply &reply)
{
    auto &transfer = simTransfer_;
    auto &result = transfer.simResult_;
    const bool more = reply.simSw1_ == MORE_RESPONSE && reply.simSw2_ >= 0 && reply.simSw2_ <= UINT8_MAX;
    if (reply.simEvent_ == SimEuiccApduEvent::MISSING_PAYLOAD) {
        result = {SimEuiccApduStatus::NO_PAYLOAD};
    } else if (!more && (reply.simSw1_ != NORMAL_END || reply.simSw2_ != 0)) {
        result = {SimEuiccApduStatus::CARD_ERROR, 0, reply.simSw1_, reply.simSw2_};
    } else if (reply.simHex_.size() > transfer.simMerged_.max_size() - transfer.simMerged_.size()) {
        result = {SimEuiccApduStatus::REJECTED, DATA_PROCESS_ERROR};
        return BeginClose();
    } else {
        transfer.simMerged_ += reply.simHex_;
        if (more) {
            // Register a distinct wire reply without extending the block's original deadline.
            transfer.simCommand_.simSequence_ = ++simWireSequence_;
            return {SimEuiccAction::TRANSMIT, transfer.simCommand_, 0, {0, GET_RESPONSE, 0, 0, reply.simSw2_}};
        }
        // An empty final acknowledgement wakes the split sender without dispatching a response body.
        if (!reply.simHex_.empty()) {
            result = {SimEuiccApduStatus::COMPLETE, 0, reply.simSw1_, reply.simSw2_, transfer.simMerged_};
        }
    }
    // Legacy split sending advances on the wakeup, including an error or a missing payload.
    if (transfer.simApdu_.simMode_ == SimEuiccApduMode::SPLIT &&
        transfer.simOffset_ < transfer.simApdu_.simHex_.size()) {
        return NextBlock();
    }
    return BeginClose();
}

SimEuiccChannelAction SimEuiccChannel::ExpireApdu(const SimEuiccCommandRef &block, uint64_t elapsedMilliseconds)
{
    std::lock_guard<std::mutex> guard(simChannelMutex_);
    if (simPhase_ != Phase::TRANSMITTING || !(simTransfer_.simBlock_ == block) ||
        elapsedMilliseconds < BLOCK_WAIT_MILLISECONDS) {
        return {};
    }
    const auto mode = simTransfer_.simApdu_.simMode_;
    simTransfer_.simResult_ = {SimEuiccApduStatus::TIMEOUT, mode == SimEuiccApduMode::RAW ? WAIT_TIMEOUT : 0};
    return BeginClose();
}

SimEuiccChannelAction SimEuiccChannel::CloseChannel(const SimEuiccOpenRef &request, const std::u16string &aid)
{
    std::lock_guard<std::mutex> guard(simChannelMutex_);
    if (!IsLocalRequest(request) || (simStopped_ && !(request == simOpen_.simOriginal_)) ||
        simPhase_ == Phase::TRANSMITTING || simPhase_ == Phase::CLOSING) {
        return {};
    }
    if (aid.empty() || simPhase_ != Phase::OPEN || simOpen_.simAid_ != aid) {
        SimEuiccChannelAction action {SimEuiccAction::FINISH, {{}, request, 0, 0}};
        const int32_t code = aid.empty() ? static_cast<int32_t>(SimEuiccOpenCode::AID_EMPTY) : CLOSE_FAILED;
        action.simResult_ = {SimEuiccApduStatus::REJECTED, code};
        return action;
    }
    simTransfer_ = {};
    simTransfer_.simCommand_ = {simOpen_.simOriginal_, request, simChannelId_, 0};
    return BeginClose();
}

/** @brief Seals the selection before handing cleanup to the original device route.
 * @pre The channel lock is held with an admitted operation and a positive channel ID.
 * @return First close request, retaining the caller's outcome until settlement.
 */
SimEuiccChannelAction SimEuiccChannel::BeginClose()
{
    simGrant_.reset();
    simPhase_ = Phase::CLOSING;
    simTransfer_.simCommand_.simSequence_ = ++simWireSequence_;
    return {SimEuiccAction::CLOSE, simTransfer_.simCommand_, CLOSE_WAIT_MILLISECONDS};
}

SimEuiccChannelAction SimEuiccChannel::CompleteClose(const SimEuiccCommandRef &command)
{
    std::lock_guard<std::mutex> guard(simChannelMutex_);
    if (simPhase_ != Phase::CLOSING || !(command == simTransfer_.simCommand_)) {
        return {};
    }
    return FinishClose();
}

SimEuiccChannelAction SimEuiccChannel::ExpireClose(const SimEuiccCommandRef &command, uint64_t elapsedMilliseconds,
    SimEuiccCloseRetry retry)
{
    std::lock_guard<std::mutex> guard(simChannelMutex_);
    if (simPhase_ != Phase::CLOSING || !(command == simTransfer_.simCommand_) ||
        elapsedMilliseconds < CLOSE_WAIT_MILLISECONDS) {
        return {};
    }
    if (simTransfer_.simRetried_ || elapsedMilliseconds >= 2 * CLOSE_WAIT_MILLISECONDS) {
        return FinishClose();
    }
    if (retry != SimEuiccCloseRetry::SAFE_ON_ORIGINAL_LEASE) {
        return {};
    }
    // The device qualified this attempt. An earlier acknowledgement cannot settle the retry.
    simTransfer_.simRetried_ = true;
    simTransfer_.simCommand_.simSequence_ = ++simWireSequence_;
    return {SimEuiccAction::CLOSE, simTransfer_.simCommand_, CLOSE_WAIT_MILLISECONDS};
}

/** @brief Clears local AID eligibility while retaining the lease and channel number solely for reconciliation.
 * @pre The channel lock is held in CLOSING.
 * @return The sole completion, taking ownership of any merged response.
 */
SimEuiccChannelAction SimEuiccChannel::FinishClose()
{
    SimEuiccChannelAction action {SimEuiccAction::FINISH, simTransfer_.simCommand_};
    action.simResult_ = std::move(simTransfer_.simResult_);
    simTransfer_ = {};
    simOpen_.simAid_.clear();
    simPhase_ = Phase::RETIRING;
    return action;
}
} // namespace OHOS::Telephony::MultiSim
