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
// Host-only pure rule checks. No production objects, I/O, or device capability proof.

#include <cassert>
#include <cstdlib>
#include "device/resource/resource_barrier.h"

using namespace OHOS::Telephony::MultiSim;
static SimStepRef Step(uint64_t id, SimRuntimeEpoch epoch, SimRequestOwner owner = SimRequestOwner::ShowNumber)
{
    return {{id, epoch, owner}, 1, 1};
}
int main()
{
    const SimRuntimeEpoch epoch {11, 29};
    const SimRuntimeEpoch otherEpoch {11, 30};
    const SimResourceKey first {"verified-modem"};
    const SimResourceKey second {"verified-euicc"};
    const SimResourceKey missing {"unregistered"};
    SimResourceBarrier barrier(epoch);
    assert(!barrier.ReadState(missing));
    assert(!barrier.RegisterForInitialCheck({""}));
    assert(barrier.RegisterForInitialCheck(first));
    assert(!barrier.RegisterForInitialCheck(first));
    assert(barrier.ReadState(first) == SimResourceState::Checking);
    assert(!barrier.Acquire({first}, Step(1, epoch)));
    assert(!barrier.AcceptInitialRecoveryEvidence(first, {otherEpoch, true, true}));
    assert(!barrier.AcceptInitialRecoveryEvidence(first, {epoch, false, true}));
    assert(barrier.AcceptInitialRecoveryEvidence(first, {epoch, true, true}));
    assert(!barrier.Acquire({first}, Step(0, epoch)));
    assert(!barrier.Acquire({first}, Step(1, epoch, SimRequestOwner::Unspecified)));
    assert(!barrier.Acquire({first, missing}, Step(1, epoch)));
    auto unsent = barrier.Acquire({first}, Step(1, epoch));
    assert(unsent);
    assert(barrier.CancelConfirmedNotSent(*unsent));
    auto write = barrier.Acquire({first}, Step(2, epoch));
    assert(write);
    assert(!barrier.Complete(*write, {write->simHolder_, SimEffectKnowledge::ConfirmedApplied, true, true}));
    assert(barrier.MarkSent(*write));
    assert(!barrier.Complete(*write, {write->simHolder_, SimEffectKnowledge::NotSent, true, true}));
    assert(!barrier.MarkSent(*write));
    assert(!barrier.CancelConfirmedNotSent(*write));
    assert(!barrier.Complete(*write, {write->simHolder_, SimEffectKnowledge::Unknown, true, true}));
    assert(barrier.ReadState(first) == SimResourceState::InFlight);
    assert(barrier.Quarantine(*write));
    assert(!barrier.Acquire({first}, Step(3, epoch)));
    assert(!barrier.AcceptInitialRecoveryEvidence(first, {epoch, true, true}));
    assert(!barrier.AcceptRecoveryEvidence(*write,
        {Step(2, epoch, SimRequestOwner::Assignment), SimEffectKnowledge::ConfirmedApplied, true, true, true}));
    assert(!barrier.AcceptRecoveryEvidence(*write,
        {write->simHolder_, SimEffectKnowledge::ConfirmedApplied, false, true, true}));
    assert(!barrier.AcceptRecoveryEvidence(*write,
        {write->simHolder_, SimEffectKnowledge::Unknown, true, true, true}));
    assert(!barrier.AcceptRecoveryEvidence(*write,
        {write->simHolder_, SimEffectKnowledge::NotSent, true, true, true}));
    assert(!barrier.AcceptRecoveryEvidence(*write,
        {write->simHolder_, SimEffectKnowledge::ConfirmedApplied, true, true, false}));
    assert(barrier.AcceptRecoveryEvidence(*write,
        {write->simHolder_, SimEffectKnowledge::ConfirmedApplied, true, true, true}));
    auto next = barrier.Acquire({first}, Step(3, epoch));
    assert(next && next->simFence_ != write->simFence_);
    assert(!barrier.Complete(*write, {write->simHolder_, SimEffectKnowledge::ConfirmedApplied, true, true}));
    assert(barrier.ReadState(first) == SimResourceState::InFlight);
    assert(barrier.CancelConfirmedNotSent(*next));
    auto read = barrier.Acquire({first}, Step(4, epoch), SimEffectRequirement::NoBusinessWrite);
    assert(read && barrier.MarkSent(*read));
    assert(barrier.Complete(*read, {read->simHolder_, SimEffectKnowledge::Unknown, true, true}));
    auto readLost = barrier.Acquire({first}, Step(7, epoch), SimEffectRequirement::NoBusinessWrite);
    assert(readLost && barrier.MarkSent(*readLost));
    assert(barrier.Quarantine(*readLost));
    assert(barrier.AcceptRecoveryEvidence(*readLost,
        {readLost->simHolder_, SimEffectKnowledge::Unknown, true, true, true}));
    assert(barrier.RegisterForInitialCheck(second));
    assert(barrier.AcceptInitialRecoveryEvidence(second, {epoch, true, true}));
    assert(!barrier.Acquire({first, first}, Step(5, epoch)));
    const std::vector<SimResourceKey> pair {first, second};
    const auto attempted = barrier.Acquire(pair, Step(5, epoch));
    assert(attempted && attempted->simResources_.size() == 2);
    assert(barrier.CancelConfirmedNotSent(*attempted));
    const auto independent = barrier.Acquire({first}, Step(5, epoch));
    assert(independent);
    assert(!barrier.Acquire(pair, Step(6, epoch, SimRequestOwner::Assignment)));
    const auto other = barrier.Acquire({second}, Step(6, epoch, SimRequestOwner::Assignment));
    assert(other && barrier.CancelConfirmedNotSent(*other));
    auto wrong = *independent;
    ++wrong.simFence_;
    assert(!barrier.CancelConfirmedNotSent(wrong));
    wrong = *independent;
    wrong.simHolder_.simRequest_.simOwner_ = SimRequestOwner::Assignment;
    assert(!barrier.CancelConfirmedNotSent(wrong));
    wrong = *independent;
    wrong.simEpoch_ = otherEpoch;
    assert(!barrier.CancelConfirmedNotSent(wrong));
    assert(barrier.CancelConfirmedNotSent(*independent));
    auto combined = barrier.Acquire({first, second}, Step(5, epoch));
    assert(combined);
    auto forged = *combined;
    forged.simResources_ = {first, first};
    assert(!barrier.CancelConfirmedNotSent(forged));
    assert(barrier.ReadState(first) == SimResourceState::InFlight);
    assert(barrier.ReadState(second) == SimResourceState::InFlight);
    assert(barrier.CancelConfirmedNotSent(*combined));
    assert(!barrier.Acquire({first}, Step(6, otherEpoch)));
    SimResourceBarrier rebuilt(otherEpoch);
    assert(rebuilt.RegisterForInitialCheck(first));
    assert(rebuilt.AcceptInitialRecoveryEvidence(first, {otherEpoch, true, true}));
    assert(!rebuilt.MarkSent(*next));
}
