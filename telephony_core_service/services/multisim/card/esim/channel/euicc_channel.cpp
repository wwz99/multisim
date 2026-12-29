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
/** @file Serializes Card channel decisions and hands wait results and spare closes to the original route. */

#include "card/esim/channel/euicc_channel.h"

namespace OHOS::Telephony::MultiSim {
namespace {
constexpr uint32_t EXCLUSIVE_WAIT_MILLISECONDS = 8000;
constexpr uint32_t REUSABLE_WAIT_MILLISECONDS = 5000;
constexpr char16_t ISDR_AID[] = u"A0000005591010FFFFFFFF8900000100";
constexpr int32_t MEP_COMMAND_PORT = 0;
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
    const auto &request = original.simStep_.simRequest_;
    if (!(original.simSession_ == simSession_) || simSession_.simSessionGeneration_ == 0 ||
        request.simEpoch_ != simSession_.simEpoch_ || request.simOwner_ != SimRequestOwner::LocalCard ||
        request.simValue_ == 0) {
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
    if (simPhase_ == Phase::IDLE || simPhase_ == Phase::WAITING || !(simOpen_.simOriginal_ == evidence.simOriginal_) ||
        simChannelId_ != evidence.simChannelId_ || !evidence.simCommandEnded_ || !evidence.simResourceReusable_) {
        return false;
    }
    // A timeout or local close acknowledgement alone cannot make the route available again.
    simPhase_ = Phase::IDLE;
    simChannelId_ = 0;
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
} // namespace OHOS::Telephony::MultiSim
