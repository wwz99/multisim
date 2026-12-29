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
/** @file Correlates eUICC profile operations with one Card session and two independent channel waiters. */
#include "card/esim/profile/euicc_profile.h"

#include <utility>
#include "card/esim/profile/profile_codec.h"

namespace OHOS::Telephony::MultiSim {
namespace {
// Public telephony_errors.h values. The feature-disabled entry precedes any validation of the supplied slot.
constexpr int32_t NOT_SUPPORTED_ESIM = 83886123;
constexpr int32_t LOCAL_PTR_NULL = 83886087;
constexpr int32_t DEFAULT_CARD_ERROR = 10000;
constexpr int32_t PROCESS_ERROR = 10006;
constexpr int32_t WAIT_TIMEOUT = 10007;
constexpr char16_t ISDR_AID[] = u"A0000005591010FFFFFFFF8900000100";

/** @brief Keeps all notification operations on the same low-priority file.
 * @param[in] read Caller operation.
 * @return True only for commands using the notification cache and channel.
 */
bool IsNotification(SimEuiccRead read)
{
    return read == SimEuiccRead::LIST || read == SimEuiccRead::RETRIEVE_LIST ||
        read == SimEuiccRead::RETRIEVE || read == SimEuiccRead::REMOVE;
}

/** @brief Maps a valid file failure while retaining outer success and the operation's empty defaults.
 * @param[in] read Requested result type.
 * @param[in] code Channel or card error.
 * @return Nested code only for operations with an explicit result field.
 */
SimEuiccReadResult FileFailure(SimEuiccRead read, int32_t code)
{
    SimEuiccReadResult output;
    if (read == SimEuiccRead::INVENTORY || read == SimEuiccRead::INFO2 || read == SimEuiccRead::REMOVE) {
        output.simCardCode_ = code;
    }
    return output;
}
} // namespace

SimEuiccProfile::SimEuiccProfile(const SimSessionRef &session, SimEuiccAccess access,
    SimEuiccChannelPort &ordinary, SimEuiccChannelPort &low)
    : simSession_(session), simAccess_(access), simOrdinary_(session, ordinary, access.simSupportsMep_),
      simLow_(session, low, access.simSupportsMep_)
{}

/** @brief Checks support before looking up a file for this exact application.
 * @param[in] session Captured caller generation.
 * @pre The profile mutex is held.
 * @return Zero on admission or the original manager error. No output may be written on error.
 */
int32_t SimEuiccProfile::CheckAccess(const SimSessionRef &session) const
{
    if (!simAccess_.simFeatureEnabled_) {
        return NOT_SUPPORTED_ESIM;
    }
    if (simStopped_ || !simAccess_.simSlotSupported_ || simAccess_.simReserved_ ||
        session.simApplication_.simSlot_.simLegacySlotId_ < 0 || session.simSessionGeneration_ == 0 ||
        !(session == simSession_)) {
        return LOCAL_PTR_NULL;
    }
    return 0;
}

int32_t SimEuiccProfile::GetEsimPortIndex(const SimSessionRef &session, int32_t &port) const
{
    std::lock_guard<std::mutex> guard(simProfileMutex_);
    const auto code = CheckAccess(session);
    if (code == 0) {
        port = simPort_;
    }
    return code;
}

SimEuiccChannel &SimEuiccProfile::Channel(SimEuiccRead read)
{
    return IsNotification(read) ? simLow_ : simOrdinary_;
}

/** @brief Resolves an exact request without relying on callback order across files.
 * @param[in] original Original open association.
 * @pre The profile mutex is held.
 * @return Borrowed registration until unlock or reset, or null for stale callbacks.
 */
std::optional<SimEuiccProfile::Pending> *SimEuiccProfile::Find(const SimEuiccOpenRef &original)
{
    if (simOrdinaryWait_ && simOrdinaryWait_->simOriginal_ == original) {
        return &simOrdinaryWait_;
    }
    return simLowWait_ && simLowWait_->simOriginal_ == original ? &simLowWait_ : nullptr;
}

std::optional<SimEuiccReadResult> SimEuiccProfile::Begin(const SimEuiccOpenRef &original, const SimEuiccQuery &query)
{
    const auto read = query.simRead_;
    {
        std::lock_guard<std::mutex> guard(simProfileMutex_);
        const int32_t code = CheckAccess(original.simSession_);
        if (code != 0) {
            return SimEuiccReadResult {code};
        }
        const auto &id = original.simStep_.simRequest_;
        if (read < SimEuiccRead::EID || read > SimEuiccRead::REMOVE ||
            id.simOwner_ != SimRequestOwner::LocalCard || id.simValue_ == 0 ||
            !(id.simEpoch_ == simSession_.simEpoch_) || Find(original) != nullptr) {
            return SimEuiccReadResult {LOCAL_PTR_NULL};
        }
        if (read == SimEuiccRead::EID && !simEid_.empty()) {
            SimEuiccReadResult output;
            output.simEid_ = simEid_;
            return output;
        }
        // Legacy remembers an ordinary request even when the channel cannot be obtained.
        if (read == SimEuiccRead::INFO2) {
            simPort_ = query.simPort_;
        }
        auto &pending = IsNotification(read) ? simLowWait_ : simOrdinaryWait_;
        if (pending) {
            return FileFailure(read, static_cast<int32_t>(SimEuiccOpenCode::CHANNEL_IN_USE));
        }
        pending = Pending {original, query};
    }
    // OpenExclusive may complete inline. No waiter state may be installed after this handoff.
    if (Channel(read).OpenExclusive(original)) {
        return std::nullopt;
    }
    std::lock_guard<std::mutex> guard(simProfileMutex_);
    auto *pending = Find(original);
    if (pending == nullptr) {
        return std::nullopt;
    }
    pending->reset();
    return FileFailure(read, static_cast<int32_t>(SimEuiccOpenCode::OPEN_FAILED));
}

SimEuiccReadStep SimEuiccProfile::Opened(const SimEuiccOpenRef &original, SimEuiccOpenResult result)
{
    // StartApdu and CloseChannel only prepare actions. The caller performs the actual handoff after unlock.
    std::lock_guard<std::mutex> guard(simProfileMutex_);
    auto *pending = Find(original);
    if (pending == nullptr || (*pending)->simIssued_) {
        return {};
    }
    const auto &query = (*pending)->simQuery_;
    const auto read = query.simRead_;
    if (result.simCode_ != SimEuiccOpenCode::OK) {
        pending->reset();
        return {{}, FileFailure(read, static_cast<int32_t>(result.simCode_))};
    }
    auto &file = Channel(read);
    (*pending)->simIssued_ = true;
    const auto command = EncodeEuiccQuery(query, simAccess_.simSupportsMep_);
    if (simStopped_ || command.empty()) {
        // Stop can win between selection and the unlocked FinishWait callback. Retire the original lease.
        return {file.CloseChannel(original, ISDR_AID)};
    }
    return {file.StartApdu(original, {SimEuiccApduMode::SINGLE, command})};
}

SimEuiccChannelAction SimEuiccProfile::Reply(const SimEuiccCommandRef &command, const SimEuiccApduReply &reply,
    const std::optional<SimSessionRef> &current)
{
    std::lock_guard<std::mutex> guard(simProfileMutex_);
    auto *pending = Find(command.simCaller_);
    if (pending == nullptr || !(*pending)->simIssued_) {
        return {};
    }
    const auto read = (*pending)->simQuery_.simRead_;
    if ((read == SimEuiccRead::EID || read == SimEuiccRead::INVENTORY) &&
        reply.simEvent_ == SimEuiccApduEvent::SUBMISSION_FAILED) {
        // These two senders ignore the immediate RIL return. Keep the original block deadline.
        return {};
    }
    if ((read == SimEuiccRead::EID || read == SimEuiccRead::RETRIEVE_LIST || read == SimEuiccRead::REMOVE) &&
        reply.simEvent_ == SimEuiccApduEvent::RESPONSE) {
        // ParseEvent consumes the first payload directly, without status filtering or GET RESPONSE.
        return Channel(read).CompleteApdu(command, {reply.simEvent_, 0x90, 0, reply.simHex_}, current);
    }
    return Channel(read).CompleteApdu(command, reply, current);
}

/** @brief Applies per-operation wakeup defaults and the two distinct notification list readbacks.
 * @param[in] read Operation that owns this completion.
 * @param[in] response Final channel outcome.
 * @pre The profile mutex is held and the current generation was verified.
 * @return Result for the original caller. Only successful bodies populate file caches.
 */
SimEuiccReadResult SimEuiccProfile::Decode(SimEuiccRead read, const SimEuiccApduResult &response)
{
    if (response.simStatus_ == SimEuiccApduStatus::TIMEOUT || response.simStatus_ == SimEuiccApduStatus::REJECTED) {
        const auto code = response.simStatus_ == SimEuiccApduStatus::TIMEOUT ? WAIT_TIMEOUT : PROCESS_ERROR;
        return FileFailure(read, read == SimEuiccRead::REMOVE ? DEFAULT_CARD_ERROR : code);
    }
    auto output = FileFailure(read, read == SimEuiccRead::INFO2 ? 0 : DEFAULT_CARD_ERROR);
    const bool decoded = response.simStatus_ == SimEuiccApduStatus::COMPLETE &&
        DecodeEuiccBody(read, response.simHex_, output);
    if (read == SimEuiccRead::EID && decoded) {
        simEid_ = output.simEid_;
    }
    if (read == SimEuiccRead::LIST || read == SimEuiccRead::RETRIEVE_LIST) {
        // The bulk handler writes the listing cache. Its caller reads a separate, empty list.
        if (decoded) {
            simListed_ = std::move(output.simNotices_);
        }
        if (read == SimEuiccRead::LIST) {
            output.simNotices_ = simListed_;
        } else {
            output.simNotices_.clear();
        }
    }
    return output;
}

std::optional<SimEuiccReadResult> SimEuiccProfile::Finish(const SimEuiccChannelAction &finish,
    const std::optional<SimSessionRef> &current)
{
    std::lock_guard<std::mutex> guard(simProfileMutex_);
    const auto &ref = finish.simRef_;
    auto *pending = Find(ref.simCaller_);
    if (finish.simAction_ != SimEuiccAction::FINISH || !(ref.simLease_ == ref.simCaller_) ||
        pending == nullptr || !(*pending)->simIssued_) {
        return std::nullopt;
    }
    const auto read = (*pending)->simQuery_.simRead_;
    pending->reset();
    // Recheck at publication even if the card was still current at APDU completion.
    if (simStopped_ || !current || !(*current == simSession_) ||
        finish.simResult_.simStatus_ == SimEuiccApduStatus::INVALIDATED) {
        return SimEuiccReadResult {LOCAL_PTR_NULL};
    }
    return Decode(read, finish.simResult_);
}

void SimEuiccProfile::Stop()
{
    {
        std::lock_guard<std::mutex> guard(simProfileMutex_);
        simStopped_ = true;
    }
    // Each channel may synchronously resume an open waiter. Keep both cleanup paths alive.
    simOrdinary_.Stop();
    simLow_.Stop();
}

bool SimEuiccProfile::IsDrained() const
{
    std::lock_guard<std::mutex> guard(simProfileMutex_);
    return simStopped_ && !simOrdinaryWait_ && !simLowWait_ && simOrdinary_.IsDrained() && simLow_.IsDrained();
}
} // namespace OHOS::Telephony::MultiSim
