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
/** @file Preserves Card privilege query timing while the shared channel retains the physical lease. */

#include "card/carrier/privilege/aram_session.h"

#include <utility>

namespace OHOS::Telephony::MultiSim {
namespace {
// Keep the registered provider identifier and the application extension in wire order.
constexpr char16_t ARAM_AID[] = u"A000000151" u"41434C00";
constexpr int32_t FIRST_DATA = 0x40;
constexpr int32_t NEXT_DATA = 0x60;
constexpr uint32_t WAIT_SLICE_MS = 100;
constexpr uint32_t QUERY_MS = 6000;
constexpr uint32_t REOPEN_MS = 16000;
constexpr size_t HEADER_CHARS = 6;
constexpr size_t LENGTH_OFFSET = 4;

/** @brief Compares whole-second thresholds without rounding the two clock readings separately.
 * @param[in] now Monotonic milliseconds sampled outside the lock.
 * @param[in] start Start of the relevant wait, possibly advanced by a concurrent refresh.
 * @param[in] budget First eligible millisecond.
 * @return True when the wait has reached the threshold.
 */
bool HasElapsed(uint64_t now, uint64_t start, uint32_t budget)
{
    return now >= start && now - start >= budget;
}

/** @brief Reproduces the controller's exclusive end pointer at the second length digit.
 * @param[in] text Accumulated response borrowed from this selection.
 * @return True once the header and the byte count from the first digit are present. Invalid digits count as zero.
 */
bool HasEnvelope(std::string_view text)
{
    if (text.size() < HEADER_CHARS) {
        return false;
    }
    constexpr std::string_view digits = "0123456789ABCDEFabcdef";
    const size_t pos = digits.find(text[LENGTH_OFFSET]);
    const size_t bytes = pos == digits.npos ? 0 : (pos < 16 ? pos : pos - 6);
    return (text.size() - HEADER_CHARS) / 2 >= bytes;
}

/** @brief Issues a raw GET DATA on the grant already selected for this step.
 * @param[in,out] channel Session file retaining the original physical route.
 * @param[in] selection Current caller step.
 * @param[in] selector First or extended GET DATA.
 * @return Wire submission for the host.
 */
SimEuiccChannelAction GetData(SimEuiccChannel &channel, const SimEuiccOpenRef &selection, int32_t selector)
{
    const SimEuiccApduHeader header {0x80, 0xCA, 0xFF, selector, 0};
    return channel.StartApdu(selection, {SimEuiccApduMode::RAW, {}, header});
}
} // namespace

SimAramSession::SimAramSession(const SimSessionRef &session, SimEuiccChannelPort &device, SimAramBindings bindings)
    : simSession_(session), simDevice_(device), simBindings_(std::move(bindings)),
      simChannel_(session, *this, /* supportsMep = */ false)
{}

bool SimAramSession::Start()
{
    if (!simBindings_.simSubscribe_ || !simBindings_.simReadState_ || !simBindings_.simNowMilliseconds_ ||
        !simBindings_.simWaitMilliseconds_ || simSession_.simSessionGeneration_ == 0) {
        return false;
    }
    {
        std::lock_guard<std::mutex> guard(simRulesMutex_);
        if (simStopped_ || simUnsubscribe_ || simChangingObserver_) {
            return false;
        }
        simChangingObserver_ = true;
    }
    // Synchronous notifications during registration are covered by the authoritative read after publication.
    auto remove = simBindings_.simSubscribe_();
    const auto now = simBindings_.simNowMilliseconds_();
    {
        std::lock_guard<std::mutex> guard(simRulesMutex_);
        if (!remove) {
            simChangingObserver_ = false;
            return false;
        }
        if (!simStopped_) {
            simOpenedMilliseconds_ = now;
            simUnsubscribe_.swap(remove);
            simChangingObserver_ = false;
        }
    }
    if (remove) {
        // Stop won registration. Keep drain closed until the newly returned token is removed.
        remove();
        std::lock_guard<std::mutex> guard(simRulesMutex_);
        simChangingObserver_ = false;
        return false;
    }
    ObserveState();
    std::lock_guard<std::mutex> guard(simRulesMutex_);
    return !simStopped_;
}

/** @brief Forwards the first selection with the controller's P2 and its distinct whole-second deadline.
 * @see SimEuiccChannelPort::TryOpen
 * @note Only the initial selection can reach this method. Device replies may reenter inline.
 */
bool SimAramSession::TryOpen(const SimEuiccOpenCommand &command)
{
    {
        std::lock_guard<std::mutex> guard(simRulesMutex_);
        if (simStopped_ || !simLoad_ || simLoad_->simDiscard_) {
            return false;
        }
    }
    auto aram = command;
    aram.simP2_ = FIRST_DATA;
    aram.simWaitMilliseconds_ = REOPEN_MS;
    return simDevice_.TryOpen(aram);
}

/** @brief Captures the synchronous grant for the next GET DATA while the caller holds the rules lock.
 * @see SimEuiccChannelPort::FinishWait
 */
void SimAramSession::FinishWait(const SimEuiccOpenRef &original, SimEuiccOpenResult result)
{
    if (simLoad_ && original == simLoad_->simSelection_) {
        simGrant_ = result;
    }
}

/** @brief Defers spare dispatch until CompleteOpen releases the rules lock.
 * @see SimEuiccChannelPort::CloseSpare
 */
void SimAramSession::CloseSpare(const SimEuiccOpenRef &original, int32_t channelId)
{
    if (simLoad_ && original == simLoad_->simSelection_) {
        simSpareChannel_ = channelId;
    }
}

/** @brief Invalidates the in-flight load even if the same slot becomes available before its callback.
 * @pre The rules lock is held.
 */
void SimAramSession::Revoke()
{
    simRules_ = {};
    simAvailability_ = SimCarrierCardAvailability::UNAVAILABLE;
    simTransmitting_ = false;
    simCanOpen_ = true;
    simRefreshPending_ = false;
    if (simLoad_) {
        simLoad_->simDiscard_ = true;
    }
}

/** @brief Applies one ordered observation and reserves the selection before any external call.
 * @param[in] observation Latest state with the original session and a fresh request.
 * @param[in] now Monotonic observation time in milliseconds.
 * @pre The rules lock is held.
 * @return True only for a new physical open attempt.
 */
bool SimAramSession::BeginLoad(const SimAramObservation &observation, uint64_t now)
{
    switch (observation.simState_) {
        case SimAramState::UNKNOWN:
        case SimAramState::NOT_READY:
        case SimAramState::ABSENT:
            Revoke();
            return false;
        case SimAramState::LOADED:
        case SimAramState::READY:
            simAvailability_ = SimCarrierCardAvailability::AVAILABLE;
            break;
        default:
            return false;
    }
    if (!simCanOpen_ && !HasElapsed(now, simOpenedMilliseconds_, REOPEN_MS)) {
        return false;
    }
    // A state-triggered refresh invalidates old rules immediately, even if the domain is still retiring.
    simRules_ = {};
    if (simLoad_) {
        simLoad_->simDiscard_ = true;
        simRefreshPending_ = true;
        return false;
    }
    simCanOpen_ = false;
    simTransmitting_ = true;
    simOpenedMilliseconds_ = now;
    simLoad_ = Load {observation.simRequest_, {}};
    return true;
}

void SimAramSession::ObserveState()
{
    uint64_t serial;
    {
        std::lock_guard<std::mutex> guard(simRulesMutex_);
        if (simStopped_ || !simUnsubscribe_) {
            return;
        }
        serial = ++simObservationSerial_;
    }
    const auto observation = simBindings_.simReadState_();
    const auto now = simBindings_.simNowMilliseconds_();
    const auto &request = observation.simRequest_;
    const bool replaced = !(request.simSession_ == simSession_);
    {
        std::lock_guard<std::mutex> guard(simRulesMutex_);
        if (simStopped_ || serial != simObservationSerial_) {
            return;
        }
        if (!replaced && !BeginLoad(observation, now)) {
            return;
        }
    }
    if (replaced) {
        Stop();
        return;
    }
    // The device may synchronously deliver every reply before OpenForAid returns.
    if (simChannel_.OpenForAid(request, ARAM_AID)) {
        return;
    }
    bool refresh = false;
    {
        std::lock_guard<std::mutex> guard(simRulesMutex_);
        if (simLoad_ && simLoad_->simSelection_ == request) {
            simLoad_.reset();
            simCanOpen_ = true;
            simTransmitting_ = false;
            refresh = std::exchange(simRefreshPending_, false);
        }
    }
    if (refresh) {
        ObserveState();
    }
}

SimEuiccChannelAction SimAramSession::CompleteOpen(const SimEuiccOpenRef &original, std::optional<int32_t> channelId,
    const std::optional<SimSessionRef> &current)
{
    const auto now = simBindings_.simNowMilliseconds_();
    int32_t spare;
    {
        std::lock_guard<std::mutex> guard(simRulesMutex_);
        const bool expired = HasElapsed(now, simOpenedMilliseconds_, REOPEN_MS);
        const bool valid = current && *current == simSession_;
        if (!simLoad_ || !(simLoad_->simSelection_ == original)) {
            return {};
        }
        // Legacy checks the deadline before inspecting the payload. A later positive ID still needs cleanup.
        if (!channelId) {
            if (expired && simChannel_.ExpireWait(original, now - simOpenedMilliseconds_)) {
                simTransmitting_ = false;
                simCanOpen_ = true;
            }
            return {};
        }
        const auto live = expired || simLoad_->simDiscard_ ? std::nullopt : current;
        if (!simChannel_.CompleteOpen(original, channelId, live)) {
            return {};
        }
        if (!valid && !simLoad_->simDiscard_) {
            Revoke();
        }
        if (simGrant_.simCode_ == SimEuiccOpenCode::OK && !simLoad_->simDiscard_ && !simStopped_) {
            return GetData(simChannel_, original, FIRST_DATA);
        }
        // Null and zero keep the caller waiting. A negative number permits the next ready observation.
        if (expired || *channelId < 0) {
            simCanOpen_ = true;
        }
        if (expired) {
            simTransmitting_ = false;
        }
        spare = std::exchange(simSpareChannel_, 0);
    }
    if (spare > 0) {
        simDevice_.CloseSpare(original, spare);
    }
    return {};
}

/** @brief Obtains a fresh same-AID grant on the selected lease without another device open.
 * @pre The rules lock is held after consuming a raw APDU completion on this file.
 * @return Continuation or a close if no distinct step can be issued.
 */
SimEuiccChannelAction SimAramSession::ReadMore()
{
    auto &selection = simLoad_->simSelection_;
    if (selection.simStep_.simStep_ != UINT32_MAX) {
        ++selection.simStep_.simStep_;
        if (simChannel_.OpenForAid(selection, ARAM_AID) && simGrant_.simCode_ == SimEuiccOpenCode::OK) {
            return GetData(simChannel_, selection, NEXT_DATA);
        }
    }
    simTransmitting_ = false;
    return simChannel_.CloseChannel(selection, ARAM_AID);
}

SimEuiccChannelAction SimAramSession::CompleteApdu(const SimEuiccCommandRef &command,
    const SimEuiccApduReply &reply, const std::optional<SimSessionRef> &current)
{
    const auto now = simBindings_.simNowMilliseconds_();
    std::lock_guard<std::mutex> guard(simRulesMutex_);
    if (!simLoad_) {
        return {};
    }
    auto action = simChannel_.CompleteApdu(command, reply, simLoad_->simDiscard_ ? std::nullopt : current);
    if (action.simAction_ == SimEuiccAction::NONE) {
        return {};
    }
    if (!simLoad_->simDiscard_ && (!current || !(*current == simSession_))) {
        Revoke();
    }
    if (action.simAction_ == SimEuiccAction::CLOSE) {
        simTransmitting_ = false;
        return action;
    }
    auto &text = simLoad_->simResponse_;
    const auto &result = action.simResult_;
    if (result.simStatus_ == SimEuiccApduStatus::COMPLETE && !HasElapsed(now, simOpenedMilliseconds_, REOPEN_MS) &&
        result.simHex_.size() <= text.max_size() - text.size()) {
        text += result.simHex_;
        if (!HasEnvelope(text)) {
            return ReadMore();
        }
        simRules_ = SimCarrierPrivilegeRules::Decode(text);
    }
    // Release query waiters at close submission. Device reuse still requires a separate end receipt.
    simTransmitting_ = false;
    return simChannel_.CloseChannel(simLoad_->simSelection_, ARAM_AID);
}

SimEuiccChannelAction SimAramSession::ExpireCommand(const SimEuiccCommandRef &command, uint64_t elapsedMilliseconds)
{
    std::lock_guard<std::mutex> guard(simRulesMutex_);
    auto action = simChannel_.ExpireApdu(command, elapsedMilliseconds);
    if (action.simAction_ == SimEuiccAction::CLOSE) {
        simTransmitting_ = false;
        return action;
    }
    auto close = simChannel_.ExpireClose(command, elapsedMilliseconds, SimEuiccCloseRetry::UNRESOLVED);
    if (close.simAction_ == SimEuiccAction::FINISH) {
        simCanOpen_ = true;
    }
    return {};
}

bool SimAramSession::CompleteClose(const SimEuiccCommandRef &command)
{
    std::lock_guard<std::mutex> guard(simRulesMutex_);
    if (simChannel_.CompleteClose(command).simAction_ != SimEuiccAction::FINISH) {
        return false;
    }
    simCanOpen_ = true;
    return true;
}

bool SimAramSession::ConfirmEnd(const SimEuiccChannelEnd &evidence)
{
    const auto now = simBindings_.simNowMilliseconds_();
    bool refresh;
    {
        std::lock_guard<std::mutex> guard(simRulesMutex_);
        // No payload may have arrived. Only the original expired wait may retire without an open event.
        if (evidence.simChannelId_ == 0 && evidence.simResourceReusable_ && evidence.simCommandEnded_ &&
            HasElapsed(now, simOpenedMilliseconds_, REOPEN_MS)) {
            // A prior rejection already settled the file wait. ConfirmEnd below distinguishes both paths.
            static_cast<void>(simChannel_.ExpireWait(evidence.simOriginal_, now - simOpenedMilliseconds_));
        }
        if (!simChannel_.ConfirmEnd(evidence)) {
            return false;
        }
        simLoad_.reset();
        refresh = std::exchange(simRefreshPending_, false);
    }
    if (refresh) {
        ObserveState();
    }
    return true;
}

/** @brief Preserves the single Legacy wait and optional reread, with no lock across host scheduling.
 * @note An available card can still have no rules after the deadline. The caller tests availability separately.
 */
void SimAramSession::WaitForRules()
{
    {
        std::lock_guard<std::mutex> guard(simRulesMutex_);
        if (!simUnsubscribe_) {
            return;
        }
    }
    const auto start = simBindings_.simNowMilliseconds_();
    auto now = start;
    for (;;) {
        {
            std::lock_guard<std::mutex> guard(simRulesMutex_);
            const bool available = simAvailability_ == SimCarrierCardAvailability::AVAILABLE;
            const bool deadline = HasElapsed(now, start, QUERY_MS);
            if (simStopped_ || !simUnsubscribe_ || (!deadline && available && !simTransmitting_)) {
                return;
            }
            if (deadline || !available) {
                if (!HasElapsed(now, simOpenedMilliseconds_, REOPEN_MS)) {
                    return;
                }
                break;
            }
        }
        simBindings_.simWaitMilliseconds_(WAIT_SLICE_MS);
        now = simBindings_.simNowMilliseconds_();
    }
    ObserveState();
}

SimCarrierPrivilegeStatus SimAramSession::HasOperatorPrivileges(bool &granted)
{
    WaitForRules();
    std::lock_guard<std::mutex> guard(simRulesMutex_);
    return simRules_.HasOperatorPrivileges(simAvailability_, granted);
}

SimCarrierPrivilegeStatus SimAramSession::HasOperatorPrivileges(std::string_view certificateHash,
    std::string_view packageName, bool &granted)
{
    WaitForRules();
    std::lock_guard<std::mutex> guard(simRulesMutex_);
    return simRules_.HasOperatorPrivileges(simAvailability_, certificateHash, packageName, granted);
}

void SimAramSession::Stop()
{
    std::function<void()> remove;
    {
        std::lock_guard<std::mutex> guard(simRulesMutex_);
        if (simStopped_) {
            return;
        }
        simStopped_ = true;
        Revoke();
        simChannel_.Stop();
        if (!simUnsubscribe_) {
            return;
        }
        simChangingObserver_ = true;
        remove.swap(simUnsubscribe_);
    }
    // Unregistration may itself deliver an already queued notification or request another Stop.
    remove();
    std::lock_guard<std::mutex> guard(simRulesMutex_);
    simChangingObserver_ = false;
}

bool SimAramSession::IsDrained() const
{
    std::lock_guard<std::mutex> guard(simRulesMutex_);
    return simStopped_ && !simChangingObserver_ && simChannel_.IsDrained();
}
} // namespace OHOS::Telephony::MultiSim
