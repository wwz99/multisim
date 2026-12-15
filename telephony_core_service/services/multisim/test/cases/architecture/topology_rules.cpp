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
#include <iostream>
#include "account/account_registry.h"
#include "account/binding_index.h"
#include "account/discovery/discovery_observation_ledger.h"
#include "account/activation/activation_progress.h"
using namespace OHOS::Telephony::MultiSim;

int main()
{
    const SimRuntimeEpoch epoch {7, 8};
    SimSlotCatalog catalog({
        {{0}, SimEndpointKind::Physical, 0, SimRadioDomainId {"shared"}, SimVisibilityClass::Ordinary, false},
        {{1}, SimEndpointKind::Physical, 1, SimRadioDomainId {"shared"}, SimVisibilityClass::Ordinary, false}}, {});
    SimBindingIndex bindings(catalog);
    assert(!bindings.AcceptBinding({0}, {3}, 0)); // 目录存在不代表已装配。
    assert(bindings.AcceptAssemblyState({0}, true));
    assert(bindings.AcceptAssemblyState({1}, true));
    assert(!bindings.AcceptAssemblyState({99}, true));
    assert(bindings.AcceptBinding({0}, {3}, 0));
    auto old = *bindings.Find({0});
    assert(old.simBindingRevision_ == 1);
    assert(!bindings.AcceptBinding({1}, {3}, 0)); // 同一身份不可隐式跨键双绑定。
    assert(bindings.RemoveBinding(old));
    assert(*bindings.ReadPositionRevision({0}) == 2);
    assert(!bindings.AcceptBinding({0}, {3}, 0));
    assert(bindings.AcceptBinding({0}, {3}, 2));
    assert(bindings.Find({0})->simBindingRevision_ == 3);
    assert(!bindings.StillMatches(old));
    assert(!bindings.RemoveBinding(old));
    assert(!bindings.AcceptAssemblyState({0}, false));

    SimAccountRegistry accounts;
    SimAccountRecord account {{3}, "iccid-A", 1, SimAccountProjection {}, SimAccountProjection {}};
    assert(accounts.AcceptDiscoveredAccount(account) == SimAccountAcceptance::Accepted);
    assert(accounts.AcceptDisplayName({3}, SimAccountReadView::Current, 0, u"new-name") == SimAccountAcceptance::Accepted);
    assert(accounts.AcceptLabel({3}, SimAccountReadView::Current, 0, 3) == SimAccountAcceptance::Accepted);
    assert(accounts.AcceptNumberVisibility({3}, SimAccountReadView::Current, 0, u"123") == SimAccountAcceptance::Accepted);
    assert(accounts.ReadProjection({3}, SimAccountReadView::Current)->simDisplayName_ == u"new-name");
    assert(accounts.ReadProjection({3}, SimAccountReadView::Historical)->simDisplayNumber_.empty());
    assert(accounts.AcceptNumberVisibility({3}, SimAccountReadView::Current, 0, u"stale") == SimAccountAcceptance::ChangedInputs);
    SimAccountProjection delayed;
    delayed.simDisplayName_ = u"old-name";
    delayed.simDisplayNumber_ = u"old-number";
    assert(accounts.ConfirmImsPreferenceWrite({3}, SimAccountReadView::Current, 0) == SimAccountAcceptance::Accepted);
    assert(accounts.ConfirmImsPreferenceWrite({3}, SimAccountReadView::Current, 0) == SimAccountAcceptance::ChangedInputs);
    delayed.simImsPreference_ = 17;
    delayed.simActive_ = true;
    delayed.simLegacyLabel_ = 2;
    auto accepted = accounts.AcceptReloadProjection({3}, SimAccountReadView::Current, 1, {}, delayed);
    assert(accepted.simIdentityAccepted_ && !(accepted.simFields_ & ReloadName) && !(accepted.simFields_ & ReloadNumber) && (accepted.simFields_ & ReloadActive));
    assert(!(accepted.simFields_ & ReloadLabel) && !(accepted.simFields_ & ReloadIms));
    assert(!accounts.ReadProjection({3}, SimAccountReadView::Current)->simImsPreference_);
    assert(accounts.ReadProjection({3}, SimAccountReadView::Current)->simRevisions_.simImsPreference_ == 1);
    assert(accounts.ReadProjection({3}, SimAccountReadView::Historical)->simRevisions_.simImsPreference_ == 0);
    assert(accounts.ReadProjection({3}, SimAccountReadView::Current)->simDisplayName_ == u"new-name");
    assert(accounts.ReadProjection({3}, SimAccountReadView::Current)->simLegacyLabel_ == 3);
    assert(accounts.ReadProjection({3}, SimAccountReadView::Current)->simDisplayNumber_ == u"123");
    assert(accounts.ReadProjection({3}, SimAccountReadView::Current)->simActive_);
    assert(!accounts.ReadProjection({3}, SimAccountReadView::Historical)->simActive_);
    assert(!accounts.AcceptReloadProjection({3}, SimAccountReadView::Historical, 99, {}, delayed).simIdentityAccepted_);
    assert(accounts.AcceptNumberVisibility({3}, SimAccountReadView::Historical, 0, u"historical") == SimAccountAcceptance::Accepted);
    assert(accounts.ReadProjection({3}, SimAccountReadView::Current)->simDisplayNumber_ == u"123");

    SimSessionRef sessionA {epoch, {{0}, "USIM"}, 1};
    SimSessionRef sessionB {epoch, {{0}, "USIM"}, 2};
    SimDiscoveryObservationLedger observations(epoch);
    SimCardDiscoveryObservation a {sessionA, 1, "iccid-A"};
    SimCardDiscoveryObservation b {sessionB, 3, "iccid-B"};
    assert(observations.AcceptDiscovery(a));
    assert(!observations.AcceptDiscovery(a));
    assert(observations.AcceptInvalidation({sessionA, 2}));
    assert(!observations.StillCurrent(a));
    assert(observations.AcceptDiscovery(b));
    assert(!observations.AcceptDiscovery(a));
    assert(!observations.StillCurrent(a)); // A发现I/O迟到不能覆盖已接受B。
    assert(!observations.AcceptInvalidation({sessionA, 4}));
    assert(observations.StillCurrent(b));
    auto wrongEpoch = b;
    wrongEpoch.simSession_.simEpoch_ = {9, 9};
    wrongEpoch.simObservationSequence_ = 99;
    assert(!observations.AcceptDiscovery(wrongEpoch));
    SimSessionRef independent {epoch, {{1}, "USIM"}, 1};
    assert(observations.AcceptDiscovery({independent, 1, "iccid-C"}));
    assert(observations.StillCurrent(b));

    // 同值重载只改名称，不撤销在途号码资格。
    auto beforeNameLoad = *accounts.ReadProjection({3}, SimAccountReadView::Current);
    auto nameOnly = beforeNameLoad;
    nameOnly.simDisplayName_ = u"loaded-name";
    assert(accounts.AcceptReloadProjection({3}, SimAccountReadView::Current, 1,
        beforeNameLoad.simRevisions_, nameOnly).simFields_ & ReloadNumber);
    assert(accounts.ReadProjection({3}, SimAccountReadView::Current)->simRevisions_.simNumber_ ==
        beforeNameLoad.simRevisions_.simNumber_);

    SimAccountRegistry lists;
    SimAccountRecord currentRow {{9}, "row-9", 1, SimAccountProjection {}, {}};
    currentRow.simCurrent_->simDisplayNumber_ = u"current";
    SimAccountRecord historyRow {{9}, "row-9", 1, {}, SimAccountProjection {}};
    historyRow.simHistorical_->simDisplayNumber_ = u"history";
    auto currentLoad = lists.BeginReload(SimAccountReadView::Current);
    auto historyLoad = lists.BeginReload(SimAccountReadView::Historical);
    assert(lists.AcceptReload(currentLoad, true, {currentRow}).simAcceptedAttempt_);
    assert(!lists.AcceptReload(historyLoad, false, {}).simAcceptedAttempt_);
    assert(lists.Read({9})->simCurrent_ && !lists.Read({9})->simHistorical_);

    // 同一账户/绑定中，current清空后重载不得复用旧字段资格；historical保持独立。
    auto historyAgain = lists.BeginReload(SimAccountReadView::Historical);
    assert(lists.AcceptReload(historyAgain, true, {historyRow}).simAcceptedAttempt_);
    const auto previousNumber = lists.ReadProjection({9}, SimAccountReadView::Current)->simRevisions_.simNumber_;
    auto removeCurrent = lists.BeginReload(SimAccountReadView::Current);
    assert(lists.AcceptReload(removeCurrent, true, {}).simAcceptedAttempt_);
    assert(!lists.Read({9})->simCurrent_ && lists.Read({9})->simHistorical_);
    auto restoreCurrent = lists.BeginReload(SimAccountReadView::Current);
    assert(lists.AcceptReload(restoreCurrent, true, {currentRow}).simAcceptedAttempt_);
    assert(lists.ReadProjection({9}, SimAccountReadView::Current)->simRevisions_.simNumber_ > previousNumber);
    assert(lists.AcceptNumberVisibility({9}, SimAccountReadView::Current, previousNumber, u"late") ==
        SimAccountAcceptance::ChangedInputs);
    // 全部投影都移除后，再次发现亦不得复用原投影版本。
    const auto restoredNumber = lists.ReadProjection({9}, SimAccountReadView::Current)->simRevisions_.simNumber_;
    assert(lists.AcceptReload(lists.BeginReload(SimAccountReadView::Current), true, {}).simAcceptedAttempt_);
    assert(lists.AcceptReload(lists.BeginReload(SimAccountReadView::Historical), true, {}).simAcceptedAttempt_);
    assert(!lists.Read({9}));
    assert(lists.AcceptDiscoveredAccount(currentRow) == SimAccountAcceptance::Accepted);
    assert(lists.ReadProjection({9}, SimAccountReadView::Current)->simRevisions_.simNumber_ > restoredNumber);
    historyLoad = lists.BeginReload(SimAccountReadView::Historical);
    assert(lists.AcceptReload(historyLoad, true, {historyRow}).simAcceptedAttempt_);
    currentLoad = lists.BeginReload(SimAccountReadView::Current);
    assert(!lists.AcceptReload(currentLoad, false, {}).simAcceptedAttempt_);
    assert(lists.Read({9})->simHistorical_->simDisplayNumber_ == u"history");
    const auto oldList = lists.BeginReload(SimAccountReadView::Current);
    const auto newerList = lists.BeginReload(SimAccountReadView::Current);
    assert(!lists.AcceptReload(oldList, true, {}).simAcceptedAttempt_);
    assert(lists.AcceptReload(newerList, true, {currentRow}).simAcceptedAttempt_);
    assert(!lists.AcceptReload(newerList, true, {}).simAcceptedAttempt_);
    auto removal = lists.BeginReload(SimAccountReadView::Current);
    const auto loadedCurrent = *lists.ReadProjection({9}, SimAccountReadView::Current);
    assert(lists.AcceptDisplayName({9}, SimAccountReadView::Current, loadedCurrent.simRevisions_.simName_,
        u"updated-after-read") == SimAccountAcceptance::Accepted);
    assert(lists.AcceptReload(removal, true, {}).simConflictedFields_ == 1);
    assert(lists.Read({9})->simCurrent_);
    removal = lists.BeginReload(SimAccountReadView::Historical);
    assert(lists.AcceptReload(removal, true, {}).simAcceptedAttempt_);
    assert(lists.Read({9})->simCurrent_ && !lists.Read({9})->simHistorical_);

    // 真实存后纯接纳函数收到已写但过期输入：不可绑定到B；必须交字段核对。
    SimBindingIndex storedBindings(catalog);
    assert(storedBindings.AcceptAssemblyState({0}, true));
    SimDiscoveryObservationLedger storedLedger(epoch);
    assert(storedLedger.AcceptDiscovery(a));
    const auto aTicket = storedLedger.BeginStore(a, storedBindings).value();
    assert(!storedLedger.BeginStore(a, storedBindings));
    assert(storedLedger.AcceptInvalidation({sessionA, 2}));
    assert(storedLedger.AcceptDiscovery(b));
    const auto late = storedLedger.CompleteStored(aTicket, SimEffectKnowledge::ConfirmedApplied,
        SimSubscriptionId {3}, true, storedBindings);
    assert(!late.simBindingAccepted_ && late.simNeedsFieldReconciliation_ && !storedBindings.Find({0}));
    auto bTicket = storedLedger.BeginStore(b, storedBindings).value();
    assert(!storedLedger.CompleteStored(bTicket, SimEffectKnowledge::ConfirmedNotApplied,
        {}, true, storedBindings).simBindingAccepted_);
    const auto retry = storedLedger.RetryAfterKnownNoEffect(bTicket, storedBindings).value();
    assert(!storedLedger.EndPreparationFailure(bTicket, true, storedBindings));
    assert(storedLedger.CompleteStored(retry, SimEffectKnowledge::ConfirmedApplied,
        SimSubscriptionId {4}, true, storedBindings).simBindingAccepted_);
    assert(storedLedger.CompleteStored(retry, SimEffectKnowledge::ConfirmedApplied,
        SimSubscriptionId {4}, true, storedBindings).simDuplicate_);
    assert(storedBindings.RemoveBinding(*storedBindings.Find({0})));
    SimCardDiscoveryObservation third {{epoch, {{0}, "USIM"}, 3}, 5, "iccid-D"};
    assert(storedLedger.AcceptDiscovery(third));
    auto unknown = storedLedger.BeginStore(third, storedBindings).value();
    assert(storedLedger.CompleteStored(unknown, SimEffectKnowledge::Unknown, {}, true,
        storedBindings).simNeedsFieldReconciliation_);
    assert(!storedLedger.RetryAfterKnownNoEffect(unknown, storedBindings));
    SimCardDiscoveryObservation fourth {{epoch, {{0}, "USIM"}, 4}, 6, "iccid-E"};
    assert(storedLedger.AcceptDiscovery(fourth));
    auto preparation = storedLedger.BeginStore(fourth, storedBindings).value();
    assert(!storedLedger.EndPreparationFailure(preparation, false, storedBindings));
    assert(storedLedger.EndPreparationFailure(preparation, true, storedBindings));
    assert(storedLedger.RetryAfterKnownNoEffect(preparation, storedBindings));

    SimActivationProgress progress(epoch);
    SimStepRef first {{1, epoch, SimRequestOwner::Activation}, 0, 1};
    SimStepRef second {{2, epoch, SimRequestOwner::Activation}, 0, 1};
    auto invalidBegin = first;
    invalidBegin.simRequest_.simValue_ = 0;
    assert(!progress.Begin({invalidBegin, {0}, sessionA, SimSubscriptionId {3}, true}));
    invalidBegin = first;
    invalidBegin.simRequest_.simOwner_ = SimRequestOwner::Assignment;
    assert(!progress.Begin({invalidBegin, {0}, sessionA, SimSubscriptionId {3}, true}));
    invalidBegin.simRequest_.simOwner_ = SimRequestOwner::Unspecified;
    assert(!progress.Begin({invalidBegin, {0}, sessionA, SimSubscriptionId {3}, true}));
    const auto preparedFirst = progress.Prepare({first, {0}, sessionA, SimSubscriptionId {3}, true}).value();
    assert(progress.Begin(preparedFirst));
    assert(progress.ReadLegacy({0}));
    assert(progress.Accept(first, sessionA, false));
    assert(!progress.ReadLegacy({0}));
    const auto preparedSecond = progress.Prepare({second, {0}, sessionB, SimSubscriptionId {3}, true}).value();
    assert(progress.Begin(preparedSecond));
    assert(!progress.Accept(first, sessionA, false)); // 旧请求清理不得清新槽操作。
    assert(progress.ReadLegacy({0}));
    auto wrongOwner = second;
    wrongOwner.simRequest_.simOwner_ = SimRequestOwner::ShowNumber;
    assert(!progress.Accept(wrongOwner, sessionB, false));
    assert(!progress.Begin({second, {0}, sessionB, SimSubscriptionId {3}, true}));
    assert(progress.Accept(second, sessionB, false));
    assert(!progress.Accept(second, sessionB, true));
    assert(!progress.Begin(preparedFirst)); // 已清理后旧Begin不能复活。
    assert(!progress.Begin(preparedSecond));
    auto wrongSlot = preparedSecond;
    wrongSlot.simSentSession_.simApplication_.simSlot_ = {1};
    assert(!progress.Accept(second, wrongSlot.simSentSession_, false));
    std::cout << "PASS binding ABA/assembly, independent projections/field reload, discovery replacement, activation cleanup ownership\n";
}
