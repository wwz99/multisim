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
/** @file Coordinates eUICC files, manager-wide events and original-session binding checks. */
#include "card/esim/profile/euicc_profile.h"

#include <algorithm>
#include <limits>
#include <utility>
#include "card/esim/profile/profile_codec.h"

namespace OHOS::Telephony::MultiSim {
namespace {
// Public telephony_errors.h values. The feature-disabled entry precedes any validation of the supplied slot.
constexpr int32_t LEGACY_FAILURE = 83886080;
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

/** @brief Reproduces the two named legacy compatibility outputs without limiting eligible eUICC endpoints.
 * @param[in] original Validated request before the ordinary file is opened.
 * @param[in,out] observer Receiver that resolves the current subscription separately at each hint.
 */
void BeforeDisable(const SimEuiccOpenRef &original, SimProfileRecoveryObserver &observer)
{
    switch (original.simSession_.simApplication_.simSlot_.simLegacySlotId_) {
        case 0:
            observer.OnDisableHint(original, "persist.telephony.last_deactive_profile_slot0", std::nullopt);
            break;
        case 1:
            observer.OnDisableHint(original, "persist.telephony.last_deactive_profile_slot1", std::nullopt);
            break;
        default:
            break;
    }
}

/** @brief Projects an ordinary file result, including the outer failure used only by cancellation and empty DP.
 * @param[in] operation Validated card command.
 * @param[in] code Channel, submission or card code.
 * @return Caller defaults and the existing switch continuation flag, independent of card success.
 */
SimProfileChangeResult FileResult(SimProfileOperation operation, int32_t code)
{
    SimProfileChangeResult result;
    if (operation == SimProfileOperation::GET_SMDP) {
        result.simLegacy_.simOuterLegacyResult_ = LEGACY_FAILURE;
    } else if (operation != SimProfileOperation::GET_SMDS) {
        result.simLegacy_.simCardEnumResult_ = code;
        if (operation == SimProfileOperation::CANCEL_SESSION && code != 0) {
            result.simLegacy_.simOuterLegacyResult_ = LEGACY_FAILURE;
        }
    }
    result.simReachedLegacyPreferenceNode_ = operation == SimProfileOperation::SWITCH;
    return result;
}

/** @brief Emits the unsuffixed hint only after the file has selected its enum output, including failures.
 * @param[in] original Original endpoint for a fresh subscription read.
 * @param[in] operation Command that returned from the ordinary file.
 * @param[in,out] observer Borrowed receiver called after releasing the file lock.
 * @param[in] result Already projected caller values.
 * @return Unchanged result irrespective of any downstream parameter failure.
 */
SimProfileChangeResult AfterFile(const SimEuiccOpenRef &original, SimProfileOperation operation,
    SimProfileRecoveryObserver &observer, SimProfileChangeResult result)
{
    if (operation == SimProfileOperation::DISABLE) {
        observer.OnDisableHint(original, "persist.telephony.last_deactive_profile",
            result.simLegacy_.simCardEnumResult_);
    }
    return result;
}
} // namespace

SimEuiccChannel &SimEuiccProfile::ChangeChannel()
{
    return simOrdinary_;
}

std::optional<SimProfileChangeResult> SimEuiccProfile::BeginChange(const SimEuiccOpenRef &original,
    const SimProfileCommand &command, SimProfileRecoveryObserver &observer)
{
    const auto operation = command.simOperation_;
    const auto port = command.simPort_;
    bool busy = false;
    {
        std::lock_guard<std::mutex> guard(simProfileMutex_);
        const auto access = CheckAccess(original.simSession_);
        if (access != 0) {
            return SimProfileChangeResult {{access, std::nullopt}};
        }
        const auto &id = original.simStep_.simRequest_;
        if (operation < SimProfileOperation::DISABLE || operation > SimProfileOperation::CANCEL_SESSION ||
            id.simOwner_ != SimRequestOwner::LocalCard || id.simValue_ == 0 ||
            !(id.simEpoch_ == simSession_.simEpoch_) || Find(original) ||
            (simChangeWait_ && simChangeWait_->simOriginal_ == original)) {
            return SimProfileChangeResult {{LOCAL_PTR_NULL, std::nullopt}};
        }
        busy = simOrdinaryWait_ || simChangeWait_;
        if (!busy) {
            simChangeWait_.emplace(PendingChange {original, command, observer});
        }
    }
    // Parameter failures never veto open. Reentrant observers see the original registration already installed.
    if (operation == SimProfileOperation::DISABLE) {
        BeforeDisable(original, observer);
    }
    {
        std::lock_guard<std::mutex> guard(simProfileMutex_);
        if (operation == SimProfileOperation::DISABLE || operation == SimProfileOperation::SWITCH ||
            operation == SimProfileOperation::GET_SMDS) {
            simPort_ = port;
        }
    }
    if (busy) {
        return AfterFile(original, operation, observer,
            FileResult(operation, static_cast<int32_t>(SimEuiccOpenCode::CHANNEL_IN_USE)));
    }
    if (simOrdinary_.OpenExclusive(original)) {
        return std::nullopt;
    }
    // A refused handoff has no callback. A concurrent Stop may already have completed this waiter.
    return ChangeOpened(original, {SimEuiccOpenCode::OPEN_FAILED}, original.simSession_).simResult_;
}

SimProfileChangeStep SimEuiccProfile::ChangeOpened(const SimEuiccOpenRef &original, SimEuiccOpenResult result,
    const std::optional<SimSessionRef> &current)
{
    std::unique_lock<std::mutex> lock(simProfileMutex_);
    if (!simChangeWait_ || !(simChangeWait_->simOriginal_ == original) || simChangeWait_->simIssued_) {
        return {};
    }
    auto &pending = *simChangeWait_;
    pending.simInvalidated_ = simStopped_ || !current || !(*current == simSession_);
    if (result.simCode_ != SimEuiccOpenCode::OK) {
        const auto operation = pending.simCommand_.simOperation_;
        auto &observer = pending.simObserver_;
        const bool stale = pending.simInvalidated_;
        simChangeWait_.reset();
        lock.unlock();
        if (stale) {
            return {{}, SimProfileChangeResult {{LOCAL_PTR_NULL, std::nullopt}}};
        }
        const auto failure = FileResult(operation, static_cast<int32_t>(result.simCode_));
        return {{}, AfterFile(original, operation, observer, failure)};
    }
    // A stopped or replaced application must still close an already selected channel.
    pending.simIssued_ = true;
    if (pending.simInvalidated_) {
        return {simOrdinary_.CloseChannel(original, ISDR_AID)};
    }
    const auto body = EncodeProfileCommand(pending.simCommand_, simAccess_);
    const auto action = simOrdinary_.StartApdu(original, {SimEuiccApduMode::SINGLE, body});
    pending.simWire_ = action.simRef_;
    return {action};
}

/** @brief Keeps the timeout, immediate submission failure and completed wakeup contracts separate.
 * @param[in] operation Registered ordinary command.
 * @param[in] response Original channel outcome after cleanup.
 * @pre The file lock protects both same-session address caches and the caller has checked the generation.
 * @return Two-layer result with address or cancellation payload when applicable.
 */
SimProfileChangeResult SimEuiccProfile::DecodeChange(SimProfileOperation operation, const SimEuiccApduResult &response)
{
    const bool cancel = operation == SimProfileOperation::CANCEL_SESSION;
    if (response.simStatus_ == SimEuiccApduStatus::TIMEOUT || response.simStatus_ == SimEuiccApduStatus::REJECTED) {
        const auto failure = response.simStatus_ == SimEuiccApduStatus::TIMEOUT ? WAIT_TIMEOUT : PROCESS_ERROR;
        return FileResult(operation, cancel ? failure : DEFAULT_CARD_ERROR);
    }
    // An event without a body still wakes the waiter. Only cancellation starts with a zero inner code.
    auto output = FileResult(operation, cancel ? 0 : DEFAULT_CARD_ERROR);
    const bool dp = operation == SimProfileOperation::GET_SMDP;
    const bool address = dp || operation == SimProfileOperation::GET_SMDS;
    auto &cache = dp ? simDefaultDpAddress_ : simDsAddress_;
    if (address) {
        output.simResponse_ = cache;
    }
    if (response.simStatus_ == SimEuiccApduStatus::COMPLETE) {
        DecodeProfileResponse(operation, response.simHex_, output);
    }
    if (address) {
        cache = output.simResponse_;
        output.simLegacy_.simOuterLegacyResult_ = dp && cache.empty() ? LEGACY_FAILURE : 0;
    }
    return output;
}

std::optional<SimProfileChangeResult> SimEuiccProfile::FinishChange(const SimEuiccChannelAction &finish,
    const std::optional<SimSessionRef> &current)
{
    std::unique_lock<std::mutex> lock(simProfileMutex_);
    const auto &ref = finish.simRef_;
    // Close and its qualified retry advance the wire sequence while retaining the original channel.
    if (finish.simAction_ != SimEuiccAction::FINISH || !(ref.simLease_ == ref.simCaller_) || !simChangeWait_ ||
        !simChangeWait_->simIssued_ || !(simChangeWait_->simOriginal_ == ref.simCaller_) ||
        (simChangeWait_->simWire_ && (simChangeWait_->simWire_->simChannelId_ != ref.simChannelId_ ||
            simChangeWait_->simWire_->simSequence_ >= ref.simSequence_))) {
        return std::nullopt;
    }
    const auto operation = simChangeWait_->simCommand_.simOperation_;
    auto &observer = simChangeWait_->simObserver_;
    const bool invalidated = simChangeWait_->simInvalidated_;
    simChangeWait_.reset();
    if (simStopped_ || invalidated || !current || !(*current == simSession_) ||
        finish.simResult_.simStatus_ == SimEuiccApduStatus::INVALIDATED) {
        return SimProfileChangeResult {{LOCAL_PTR_NULL, std::nullopt}};
    }
    auto result = DecodeChange(operation, finish.simResult_);
    // Commit exactly once before the unlocked output can synchronously start another operation.
    lock.unlock();
    return AfterFile(ref.simCaller_, operation, observer, std::move(result));
}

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
            !(id.simEpoch_ == simSession_.simEpoch_) ||
            Find(original) != nullptr || (simChangeWait_ && simChangeWait_->simOriginal_ == original)) {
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
        if (pending || (!IsNotification(read) && simChangeWait_)) {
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
    if (simChangeWait_ && simChangeWait_->simWire_ && *simChangeWait_->simWire_ == command) {
        if (reply.simEvent_ == SimEuiccApduEvent::SUBMISSION_FAILED &&
            simChangeWait_->simCommand_.simOperation_ == SimProfileOperation::SET_SMDP) {
            // The address setter ignores immediate RIL failure and still waits for the original deadline.
            return {};
        }
        if (reply.simEvent_ == SimEuiccApduEvent::RESPONSE) {
            // These handlers parse the first raw event even for 61xx. They never issue GET RESPONSE.
            return simOrdinary_.CompleteApdu(command, {reply.simEvent_, 0x90, 0, reply.simHex_}, current);
        }
        return simOrdinary_.CompleteApdu(command, reply, current);
    }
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
    return simStopped_ && !simOrdinaryWait_ && !simLowWait_ && !simChangeWait_ &&
        simOrdinary_.IsDrained() && simLow_.IsDrained();
}

bool SimEuiccProfile::IsSupported(const SimSessionRef &session, bool isEuiccAvailable)
{
    std::lock_guard<std::mutex> guard(simProfileMutex_);
    // The disabled manager historically projected a nonzero error as true. CheckAccess still rejects commands.
    if (!simAccess_.simFeatureEnabled_) {
        return true;
    }
    if (CheckAccess(session) != 0) {
        return false;
    }
    simIsSupported_ = simIsSupported_ || isEuiccAvailable;
    return simIsSupported_;
}

namespace {
// Legacy radio_event.h includes the end marker and the unassigned IDs inside this interval.
constexpr int32_t ENABLING_PROFILE_START = 1121;
constexpr int32_t ENABLED_PROFILE_COUNT_EVENT = 1131;
constexpr int32_t ESIM_END = 1140;
constexpr int32_t SLOT_INVALID = 83886100;
constexpr uint32_t CA_IDLE_DELAY_MS = 25000;

/** @brief Validates the original route against one product-defined set.
 * @param[in] slots Manager or controller routes, independent of installed files.
 * @param[in] slot Caller route.
 * @return True for a nonnegative member, including a reserved file slot when explicitly listed.
 */
bool HasRoute(const std::vector<SimSlotId> &slots, SimSlotId slot)
{
    return slot.simLegacySlotId_ >= 0 && std::find(slots.begin(), slots.end(), slot) != slots.end();
}
} // namespace

SimEsimProfileEvents::SimEsimProfileEvents(const SimEsimRoutes &routes) : simRoutes_(routes) {}

void SimEsimProfileEvents::RegisterCoreNotify(SimSlotId slot,
    const std::shared_ptr<SimProfileEventHandler> &handler, int32_t what)
{
    if (!simRoutes_.simFeatureEnabled_ || !handler || !HasRoute(simRoutes_.simManagerSlots_, slot)) {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(simEventMutex_);
        if (simStopped_) {
            return;
        }
        // Registration and replay are one ordered operation relative to the next publication.
        auto entry = std::find_if(simSubscriptions_.begin(), simSubscriptions_.end(), [&](const auto &item) {
            return item->simWhat_ == what && item->simHandler_ == handler;
        });
        if (entry == simSubscriptions_.end()) {
            entry = simSubscriptions_.insert(entry, std::make_shared<Subscription>(Subscription {what, handler}));
        }
        if (what != ENABLED_PROFILE_COUNT_EVENT) {
            return;
        }
        simPending_.push_back({*entry, simEnabledCount_});
    }
    Dispatch();
}

void SimEsimProfileEvents::UnRegisterCoreNotify(SimSlotId slot,
    const std::shared_ptr<SimProfileEventHandler> &handler, int32_t what)
{
    if (!simRoutes_.simFeatureEnabled_ || !handler || !HasRoute(simRoutes_.simManagerSlots_, slot)) {
        return;
    }
    std::lock_guard<std::mutex> lock(simEventMutex_);
    // The caller retains the handler. A later registration gets a new identity even for the same recipient.
    auto entry = std::find_if(simSubscriptions_.begin(), simSubscriptions_.end(), [&](const auto &item) {
        return item->simWhat_ == what && item->simHandler_ == handler;
    });
    if (entry != simSubscriptions_.end()) {
        simSubscriptions_.erase(entry);
    }
}

void SimEsimProfileEvents::PublishEsimProfileChange(SimSlotId slot, int32_t what, int32_t param)
{
    if (!simRoutes_.simFeatureEnabled_ || !HasRoute(simRoutes_.simManagerSlots_, slot) ||
        what < ENABLING_PROFILE_START || what > ESIM_END) {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(simEventMutex_);
        if (simStopped_) {
            return;
        }
        int32_t value = slot.simLegacySlotId_;
        if (what == ENABLED_PROFILE_COUNT_EVENT) {
            simEnabledCount_ = param;
            value = param;
        }
        for (const auto &entry : simSubscriptions_) {
            if (entry->simWhat_ == what) {
                simPending_.push_back({entry, value});
            }
        }
    }
    Dispatch();
}

/** @brief Serializes posts without locking across the host callback or final release.
 * Reentrant calls append work for the active dispatcher. Withdrawal before entry suppresses a stale target.
 */
void SimEsimProfileEvents::Dispatch()
{
    std::unique_lock<std::mutex> lock(simEventMutex_);
    if (simDispatching_) {
        return;
    }
    simDispatching_ = true;
    while (!simPending_.empty()) {
        std::vector<Delivery> batch;
        batch.swap(simPending_);
        for (const auto &post : batch) {
            const auto &entry = post.simSubscription_;
            const bool active = std::find(simSubscriptions_.begin(), simSubscriptions_.end(), entry) !=
                simSubscriptions_.end();
            lock.unlock();
            if (active) {
                entry->simHandler_->OnProfileEvent(entry->simWhat_, post.simValue_);
            }
            lock.lock();
        }
        lock.unlock();
        batch.clear();
        lock.lock();
    }
    simDispatching_ = false;
}

void SimEsimProfileEvents::Stop()
{
    // Retired handler destructors may reenter. Release their last references after unlocking.
    decltype(simPending_) pending;
    decltype(simSubscriptions_) subscriptions;
    std::lock_guard<std::mutex> lock(simEventMutex_);
    simStopped_ = true;
    pending.swap(simPending_);
    subscriptions.swap(simSubscriptions_);
}

bool SimEsimProfileEvents::IsDrained() const
{
    std::lock_guard<std::mutex> lock(simEventMutex_);
    return simStopped_ && !simDispatching_;
}

SimEsimVerification::SimEsimVerification(const SimEsimRoutes &routes, SimEsimCaPort &port)
    : simRoutes_(routes), simPort_(port)
{}

SimEsimVerification::~SimEsimVerification()
{
    Stop();
}

void SimEsimVerification::ObserveSession(SimSlotId slot, const std::optional<SimSessionRef> &current)
{
    std::lock_guard<std::mutex> lock(simVerificationMutex_);
    if (!simRoutes_.simFeatureEnabled_ || !HasRoute(simRoutes_.simControllerSlots_, slot)) {
        return;
    }
    if (!current) {
        simCards_.erase(slot);
    } else if (current->simApplication_.simSlot_ == slot && current->simSessionGeneration_ != 0 &&
        !IsCurrent(*current)) {
        // Stop seals admission, but replacement must still invalidate already accepted work.
        simCards_.erase(slot);
        if (!simStopped_) {
            simCards_.emplace(slot, Card {*current});
        }
    }
}

/** @brief Checks the original application at admission and again after the external call.
 * @param[in] session Captured epoch, slot, application and generation.
 * @pre The caller holds the verification mutex.
 * @return True only while the same card is present.
 */
bool SimEsimVerification::IsCurrent(const SimSessionRef &session) const
{
    const auto card = simCards_.find(session.simApplication_.simSlot_);
    return card != simCards_.end() && card->second.simSession_ == session;
}

int32_t SimEsimVerification::GetEsimCaVerifyResult(SimSlotId slot, bool &verified) const
{
    if (!simRoutes_.simFeatureEnabled_) {
        return NOT_SUPPORTED_ESIM;
    }
    if (!HasRoute(simRoutes_.simManagerSlots_, slot)) {
        return SLOT_INVALID;
    }
    std::lock_guard<std::mutex> lock(simVerificationMutex_);
    const auto card = simCards_.find(slot);
    verified = card != simCards_.end() && card->second.simVerified_;
    return 0;
}

int32_t SimEsimVerification::SetEsimCaVerifyResult(SimSlotId slot, bool verified)
{
    if (!simRoutes_.simFeatureEnabled_) {
        return NOT_SUPPORTED_ESIM;
    }
    if (!HasRoute(simRoutes_.simManagerSlots_, slot)) {
        return SLOT_INVALID;
    }
    std::lock_guard<std::mutex> lock(simVerificationMutex_);
    auto card = simCards_.find(slot);
    // Removal already cleared the cache. No success may create a result for an absent card.
    if (!simStopped_ && card != simCards_.end()) {
        card->second.simVerified_ = verified;
    }
    return 0;
}

uint64_t SimEsimVerification::Submit(const SimEuiccOpenRef &original, std::string command)
{
    const auto &request = original.simStep_.simRequest_;
    std::unique_lock<std::mutex> lock(simVerificationMutex_);
    if (simStopped_ || request.simOwner_ != SimRequestOwner::LocalCard || request.simValue_ == 0 ||
        request.simEpoch_ != original.simSession_.simEpoch_ || !IsCurrent(original.simSession_) ||
        command.empty() || simNewestTicket_ == std::numeric_limits<uint64_t>::max()) {
        return 0;
    }
    for (const auto &item : simWork_) {
        if (item.second.simOriginal_.simStep_ == original.simStep_) {
            return 0;
        }
    }
    // Even a queued task holds the library. The host may resume the ticket before Post returns.
    const auto ticket = ++simNewestTicket_;
    simWork_.emplace(ticket, Work {original, std::move(command)});
    simIdleDue_ = false;
    lock.unlock();
    if (simPort_.Post(ticket, CA_IDLE_DELAY_MS)) {
        return ticket;
    }
    simPort_.Complete(original, SimCaOutcome::POST_REJECTED);
    lock.lock();
    simWork_.erase(ticket);
    // No timer will arrive for a refused post. A newer admission keeps its own deadline.
    if (ticket == simNewestTicket_) {
        simIdleDue_ = true;
    }
    lock.unlock();
    ProcessReady();
    return 0;
}

void SimEsimVerification::Run(uint64_t ticket)
{
    {
        std::lock_guard<std::mutex> lock(simVerificationMutex_);
        auto item = simWork_.find(ticket);
        if (item == simWork_.end()) {
            return;
        }
        item->second.simReady_ = true;
    }
    ProcessReady();
}

/** @brief Executes one original CA operation with exclusive library use and no lock over host code.
 * @param[in] work Admitted command held through actual return.
 * @return Distinct load, resolution, verification or obsolete-session outcome.
 */
SimCaOutcome SimEsimVerification::Verify(const Work &work)
{
    const auto &session = work.simOriginal_.simSession_;
    {
        std::lock_guard<std::mutex> lock(simVerificationMutex_);
        if (!IsCurrent(session)) {
            return SimCaOutcome::STALE;
        }
    }
    if (!simLibraryReady_) {
        if (!simPort_.Open()) {
            return SimCaOutcome::LOAD_FAILED;
        }
        if (!simPort_.Resolve()) {
            simPort_.Close();
            return SimCaOutcome::SYMBOL_MISSING;
        }
        simLibraryReady_ = true;
        // A first load may have blocked while the Card owner replaced the application.
        std::lock_guard<std::mutex> lock(simVerificationMutex_);
        if (!IsCurrent(session)) {
            return SimCaOutcome::STALE;
        }
    }
    const auto slot = session.simApplication_.simSlot_;
    const bool verified = simPort_.Verify(slot, work.simCommand_);
    std::lock_guard<std::mutex> lock(simVerificationMutex_);
    // Presence alone cannot distinguish a replacement in the same slot.
    if (!IsCurrent(session)) {
        return SimCaOutcome::STALE;
    }
    simCards_.find(slot)->second.simVerified_ = verified;
    return verified ? SimCaOutcome::VERIFIED : SimCaOutcome::DENIED;
}

/** @brief Gives one arriving worker exclusive use of the binding library until no ready work remains.
 * The registry pins queued and running tickets through Complete. Reentrant workers leave their ready bits set.
 * Only the processor calls Open, Resolve, Verify and Close, so no symbol can be used across its retirement.
 */
void SimEsimVerification::ProcessReady()
{
    std::unique_lock<std::mutex> lock(simVerificationMutex_);
    if (simProcessing_) {
        return;
    }
    simProcessing_ = true;
    for (;;) {
        auto item = std::find_if(simWork_.begin(), simWork_.end(), [](const auto &entry) {
            return entry.second.simReady_;
        });
        if (item != simWork_.end()) {
            // Keep the map node registered through callback return. Only this processor erases posted work.
            const auto &work = item->second;
            lock.unlock();
            const auto outcome = Verify(work);
            simPort_.Complete(work.simOriginal_, outcome);
            lock.lock();
            simWork_.erase(item);
        } else if (simWork_.empty() && (simStopped_ || simIdleDue_) && simLibraryReady_) {
            simLibraryReady_ = false;
            lock.unlock();
            simPort_.Close();
            lock.lock();
        } else {
            simProcessing_ = false;
            return;
        }
    }
}

void SimEsimVerification::CheckIdle(uint64_t ticket)
{
    {
        std::lock_guard<std::mutex> lock(simVerificationMutex_);
        if (ticket == 0 || ticket != simNewestTicket_) {
            return;
        }
        simIdleDue_ = true;
    }
    ProcessReady();
}

void SimEsimVerification::Stop()
{
    {
        std::lock_guard<std::mutex> lock(simVerificationMutex_);
        simStopped_ = true;
    }
    ProcessReady();
}

bool SimEsimVerification::IsDrained() const
{
    std::lock_guard<std::mutex> lock(simVerificationMutex_);
    return simStopped_ && simWork_.empty() && !simProcessing_ && !simLibraryReady_;
}
} // namespace OHOS::Telephony::MultiSim
