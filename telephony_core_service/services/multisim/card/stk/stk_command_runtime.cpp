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

#include "card/stk/stk_command_runtime.h"

namespace OHOS::Telephony::MultiSim {
namespace {
/**
 * @brief Maps a settled modem reply to the Legacy result of the command kind.
 * @param[in] kind Command that was sent.
 * @param[in] accepted Whether the modem reported success.
 * @return REJECTED only for a declined Call Setup; OK otherwise.
 */
SimStkCommandOutcome SettledOutcome(SimStkCommandKind kind, bool accepted)
{
    // Legacy reports success for Envelope and Terminal Response as soon as the modem answered,
    // even when it reported an error; only Call Setup returns the modem verdict.
    if (kind == SimStkCommandKind::CALL_SETUP && !accepted) {
        return SimStkCommandOutcome::REJECTED;
    }
    return SimStkCommandOutcome::OK;
}
} // namespace

SimStkCommandOutcome SimStkCommandRuntime::Admit(SimSlotId slot, bool reportInvalidSlot) const
{
    // Legacy checks the slot first: Call Setup reports SLOTID_INVALID, the other two commands only
    // see a missing controller for an unusable slot. Card presence is checked afterwards.
    if (!simPort_.IsValidSlot(slot)) {
        return reportInvalidSlot ? SimStkCommandOutcome::INVALID_SLOT : SimStkCommandOutcome::UNAVAILABLE;
    }
    if (!simPort_.HasCard(slot)) {
        return SimStkCommandOutcome::NO_CARD;
    }
    return SimStkCommandOutcome::OK;
}

SimStkCommandSubmission SimStkCommandRuntime::SubmitEnvelope(SimSlotId slot, const std::string &command)
{
    const auto admitted = Admit(slot, false);
    if (admitted != SimStkCommandOutcome::OK) {
        return SimStkCommandSubmission {admitted, std::nullopt};
    }
    return Submit(slot, SimStkCommandKind::ENVELOPE, command, false);
}

SimStkCommandSubmission SimStkCommandRuntime::SubmitTerminalResponse(SimSlotId slot, const std::string &command)
{
    const auto admitted = Admit(slot, false);
    if (admitted != SimStkCommandOutcome::OK) {
        return SimStkCommandSubmission {admitted, std::nullopt};
    }
    // A user confirmation never reaches the modem: Legacy only offers it to the vendor hook,
    // whether or not a hook is registered, and reports success.
    if (command.compare(0, STK_USER_CONFIRMATION_PREFIX_LENGTH, STK_USER_CONFIRMATION_PREFIX) == 0) {
        static_cast<void>(simPort_.ForwardUserConfirmation(slot, command));
        return SimStkCommandSubmission {SimStkCommandOutcome::OK, std::nullopt};
    }
    return Submit(slot, SimStkCommandKind::TERMINAL_RESPONSE, command, false);
}

SimStkCommandSubmission SimStkCommandRuntime::SubmitCallSetup(SimSlotId slot, bool accept)
{
    const auto admitted = Admit(slot, true);
    if (admitted != SimStkCommandOutcome::OK) {
        return SimStkCommandSubmission {admitted, std::nullopt};
    }
    return Submit(slot, SimStkCommandKind::CALL_SETUP, std::string {}, accept);
}

SimStkCommandSubmission SimStkCommandRuntime::Submit(SimSlotId slot, SimStkCommandKind kind,
    const std::string &command, bool accept)
{
    uint64_t sequence = 0;
    {
        std::lock_guard<std::mutex> guard(simInFlightMutex_);
        // Sequences only grow, so a reply for a retired record can never name a later one.
        sequence = simNextSequence_++;
        simInFlight_.emplace(sequence, InFlight {slot, kind, false, false});
    }
    // The port may settle the record synchronously from Send(); the record already exists.
    simPort_.Send(slot, kind, command, accept, sequence);
    return SimStkCommandSubmission {SimStkCommandOutcome::OK, sequence};
}

void SimStkCommandRuntime::Complete(SimSlotId slot, SimStkCommandKind kind, uint64_t sequence, bool accepted)
{
    std::lock_guard<std::mutex> guard(simInFlightMutex_);
    const auto found = simInFlight_.find(sequence);
    // A reply for an unknown, settled, other-kind or other-slot record stays stale.
    if (found == simInFlight_.end() || found->second.simSettled_ || !(found->second.simSlot_ == slot) ||
        found->second.simKind_ != kind) {
        return;
    }
    found->second.simSettled_ = true;
    found->second.simAccepted_ = accepted;
}

SimStkCommandOutcome SimStkCommandRuntime::ReadResult(uint64_t sequence)
{
    std::lock_guard<std::mutex> guard(simInFlightMutex_);
    const auto found = simInFlight_.find(sequence);
    if (found == simInFlight_.end()) {
        return SimStkCommandOutcome::TIMEOUT;
    }
    // Only the reader retires the record; a reply arriving later finds nothing to settle.
    const InFlight record = found->second;
    simInFlight_.erase(found);
    return record.simSettled_ ? SettledOutcome(record.simKind_, record.simAccepted_) : SimStkCommandOutcome::TIMEOUT;
}

bool SimStkCommandRuntime::IsWaiting(uint64_t sequence) const
{
    std::lock_guard<std::mutex> guard(simInFlightMutex_);
    const auto found = simInFlight_.find(sequence);
    return found != simInFlight_.end() && !found->second.simSettled_;
}

bool SimStkCommandRuntime::HasPending() const
{
    std::lock_guard<std::mutex> guard(simInFlightMutex_);
    return !simInFlight_.empty();
}
} // namespace OHOS::Telephony::MultiSim
