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
// Host-only protocol checks: actual pure rules, explicit primitive outcomes, no production success stubs.

#include <algorithm>
#include <cassert>
#include <iostream>
#include <variant>
#include "role_assignment/assignment_aggregate.h"
#include "role_assignment/primary/primary_switch_plan.h"
#include "role_assignment/account_role_protocol.h"
#include "infrastructure/compatibility/events/completion_cell.h"
#include "card/esim/legacy_profile_result.h"
using namespace OHOS::Telephony::MultiSim;
namespace {
using Action = SimPrimaryAction;
bool Has(const std::vector<Action> &actions, Action wanted)
{
    return std::find(actions.begin(), actions.end(), wanted) != actions.end();
}
void Before(const std::vector<Action> &actions, Action first, Action second)
{
    const auto a = std::find(actions.begin(), actions.end(), first);
    const auto b = std::find(actions.begin(), actions.end(), second);
    assert(a != actions.end() && b != actions.end() && a < b);
}
void PrimaryModes()
{
    SimSlotDescriptor slot {SimSlotId {1}, SimEndpointKind::Physical, 1, SimRadioDomainId {"shared"},
        SimVisibilityClass::Ordinary, false};
    SimPrimaryDecisionFacts facts {slot, false, false, false, false};
    auto plan = PlanPrimarySwitch(facts).value();
    assert(plan.simMode_ == SimPrimarySwitchMode::ThreePhaseProtocol);
    assert(plan.simParameterWrite_ == SimParameterWritePosition::BeforeDevice);
    Before(plan.simBeforeDevice_, Action::WritePrimaryParameters, Action::ExecuteThreePhase);
    Before(plan.simOnDeviceSuccess_, Action::PublishMainCard, Action::SaveDefaultData);
    Before(plan.simOnDeviceSuccess_, Action::SaveDefaultData, Action::FinishOrdinary);
    Before(plan.simOnDeviceFailure_, Action::RestoreValidOldParameters, Action::FinishOrdinary);
    Before(plan.simOnDeviceFailure_, Action::FinishOrdinary, Action::ScheduleLegacyRetry);
    Before(plan.simOnDeviceFailure_, Action::ScheduleLegacyRetry, Action::ReturnOriginalResult);
    // A missing old controller does not mean M0: the original ordinary path still prewrites then fails.
    assert(Has(plan.simBeforeDevice_, Action::ExecuteThreePhase));
    facts.simAlreadyOnPrimaryModem_ = true;
    plan = PlanPrimarySwitch(facts).value();
    assert(plan.simMode_ == SimPrimarySwitchMode::AlreadyPrimary);
    assert(plan.simParameterWrite_ == SimParameterWritePosition::WithoutDevice);
    assert(!Has(plan.simBeforeDevice_, Action::ExecuteThreePhase));
    assert(!Has(plan.simOnDeviceSuccess_, Action::FinishOrdinary));
    Before(plan.simOnDeviceSuccess_, Action::WritePrimaryParameters, Action::PublishMainCard);
    Before(plan.simOnDeviceSuccess_, Action::PublishMainCard, Action::SaveDefaultData);
    facts.simUserSet_ = true;
    facts.simDedicatedPrimaryRilSupported_ = true;
    plan = PlanPrimarySwitch(facts).value();
    assert(plan.simMode_ == SimPrimarySwitchMode::WithoutModemRestart);
    assert(plan.simParameterWrite_ == SimParameterWritePosition::AfterDevice);
    assert(Has(plan.simBeforeDevice_, Action::ExecuteDedicatedRil));
    assert(!Has(plan.simBeforeDevice_, Action::WritePrimaryParameters));
    Before(plan.simOnDeviceSuccess_, Action::WritePrimaryParameters, Action::SaveDefaultData);
    Before(plan.simOnDeviceSuccess_, Action::SaveDefaultData, Action::FinishDedicated);
    assert(!Has(plan.simOnDeviceFailure_, Action::WritePrimaryParameters));
    assert(!Has(plan.simOnDeviceFailure_, Action::RestoreValidOldParameters));
    assert(!Has(plan.simOnDeviceFailure_, Action::ScheduleLegacyRetry));
    Before(plan.simOnDeviceFailure_, Action::FinishDedicated, Action::ReturnOriginalResult);
    facts.simVendorMappingRequired_ = true;
    plan = PlanPrimarySwitch(facts).value();
    assert(plan.simMode_ == SimPrimarySwitchMode::VendorRouteMapping); // third-card branch has priority.
    assert(plan.simBeforeDevice_ == std::vector<Action> {Action::RequestThirdCardRoute});
    assert(plan.simOnDeviceSuccess_ == std::vector<Action> {Action::ReturnOriginalResult});
    assert(plan.simOnDeviceFailure_ == std::vector<Action> {Action::ReturnOriginalResult});
    facts.simVendorMappingRequired_ = false;
    facts.simUserSet_ = false;
    facts.simAlreadyOnPrimaryModem_ = false;
    assert(PlanPrimarySwitch(facts)->simMode_ == SimPrimarySwitchMode::ThreePhaseProtocol);
    facts.simTarget_.simRadioDomain_.reset();
    assert(!PlanPrimarySwitch(facts));
}
void RequestAndConflictIdentity()
{
    SimRequestId a {1, SimRuntimeEpoch {3,4}, SimRequestOwner::Assignment};
    SimRequestId b {1, SimRuntimeEpoch {3,4}, SimRequestOwner::Activation};
    SimRequestId c {1, SimRuntimeEpoch {3,5}, SimRequestOwner::Assignment};
    assert(!(a == b) && !(a == c));
    assert(!(SimStepRef {a,2,1} == SimStepRef {a,2,2}));
    assert(!(SimStepRef {a,2,1} == SimStepRef {b,2,1}));
    assert((SimStepRef {a,2,1} == SimStepRef {a,2,1}));
    SimSessionRef session {SimRuntimeEpoch {3,4}, SimCardApplicationTarget {SimSlotId {1}, "sim-app"}, 5};
    SimActivationConflictLease lease {SimStepRef {b,1,1}, session, SimRadioDomainId {"shared"}, 7};
    auto wrong = lease;
    wrong.simToken_++; assert(!(lease == wrong));
    wrong = lease; wrong.simOwner_.simRequest_.simOwner_ = SimRequestOwner::Assignment; assert(!(lease == wrong));
    wrong = lease; wrong.simSentSession_.simSessionGeneration_++; assert(!(lease == wrong));
    wrong = lease; wrong.simDomain_.simKey_ = "other"; assert(!(lease == wrong));
    assert(!MayReleaseActivationConflict({SimEffectKnowledge::Unknown, true}));
    assert(!MayReleaseActivationConflict({SimEffectKnowledge::ConfirmedApplied, false}));
    assert(MayReleaseActivationConflict({SimEffectKnowledge::ConfirmedApplied, true}));
    assert(MayReleaseActivationConflict({SimEffectKnowledge::NotSent, true}));
    assert(!MayFinalizeInitialRoles({false, SimEffectKnowledge::ConfirmedApplied, true}));
    assert(!MayFinalizeInitialRoles({true, SimEffectKnowledge::Unknown, true}));
    assert(!MayFinalizeInitialRoles({true, SimEffectKnowledge::ConfirmedApplied, false}));
    assert(MayFinalizeInitialRoles({true, SimEffectKnowledge::ConfirmedApplied, true}));
}
void CompletionBoundaries()
{
    SimCompletionCell early;
    assert(!early.Result());
    assert(early.Deliver(-23)); // result can arrive before the old synchronous adapter starts waiting.
    assert(early.Result() == -23 && early.State() == SimWaitState::Delivered);
    assert(!early.Deliver(0) && !early.EndWait(SimWaitState::TimedOut));
    assert(early.Result() == -23);
    SimCompletionCell waiting;
    assert(waiting.State() == SimWaitState::Waiting && waiting.Deliver(0));
    assert(waiting.Result() == 0);
    for (auto reason : {SimWaitState::TimedOut, SimWaitState::CallerDied, SimWaitState::CancelledWait}) {
        SimCompletionCell ended;
        assert(ended.EndWait(reason));
        assert(!ended.Deliver(0) && !ended.Result());
        assert(!ended.EndWait(SimWaitState::TimedOut));
        assert(ended.State() == reason);
    }
    SimCompletionCell invalid;
    assert(!invalid.EndWait(SimWaitState::Delivered) && invalid.State() == SimWaitState::Waiting);
    SimCompletionRoute route = SimSynchronousCompletionRoute {SimSynchronousWaitRef {4}};
    assert(std::holds_alternative<SimSynchronousCompletionRoute>(route));
    route = SimCallbackCompletionRoute {SimCompletionId {5}};
    assert(std::holds_alternative<SimCallbackCompletionRoute>(route));
    route = SimInternalCompletionRoute {SimInternalReplyRef {6}};
    assert(std::holds_alternative<SimInternalCompletionRoute>(route));
}
/** @brief Offers one reload of an unspecified store position and reports whether the projection accepted it. */
bool AcceptReload(SimAccountRoleProtocol &roles, const std::vector<SimStoredAccountRoleFragment> &rows, uint64_t attempt,
    uint64_t expectedRevision, bool historical)
{
    const SimRoleReloadDelivery delivery {{}, attempt, expectedRevision, historical, {}, rows};
    roles.AcceptReloadSet(delivery);
    return delivery.simReceipt_.load() == SimRoleReloadDisposition::Accepted;
}
void JointRowsAndIndependentRoles()
{
    SimAccountRoleProtocol roles;
    const SimAccountRolePlanningInput singleNew {std::nullopt, {0}, true};
    auto plan = roles.Prepare(singleNew).value();
    assert(!plan.simSubscription_ && plan.simIncludeInStorage_ && plan.simVoice_ && plan.simSms_ &&
        plan.simMainCardColumn_ && plan.simDataCardColumn_);
    assert(!roles.Prepare(singleNew)); // one role conflict reservation covers the store call.
    assert(roles.AcceptDiscovered(plan, {9}));
    assert(!roles.Finalize(plan, {true, SimEffectKnowledge::Unknown, true}));
    assert(!roles.Prepare(singleNew));
    assert(roles.Finalize(plan, {true, SimEffectKnowledge::ConfirmedApplied, true}));
    assert(!roles.Finalize(plan, {true, SimEffectKnowledge::ConfirmedApplied, true}));
    const SimAccountRolePlanningInput singleOld {SimSubscriptionId {9}, {0}, true};
    plan = roles.Prepare(singleOld).value();
    assert(plan.simIncludeInStorage_ && plan.simVoice_ && plan.simSms_ && plan.simMainCardColumn_ && plan.simDataCardColumn_);
    assert(!roles.AcceptDiscovered(plan, {10}));
    assert(roles.Finalize(plan, {true, SimEffectKnowledge::ConfirmedNotApplied, true}));
    const SimAccountRolePlanningInput multiOld {SimSubscriptionId {9}, {1}, false};
    plan = roles.Prepare(multiOld).value();
    assert(!plan.simIncludeInStorage_); // original multi-slot rebind preserves role columns.
    assert(roles.StillOwns(plan));
    roles.NoteLocalRoleMutation();
    assert(!roles.StillOwns(plan) && !roles.AcceptDiscovered(plan, {9}));
    assert(!roles.Finalize(plan, {true, SimEffectKnowledge::ConfirmedApplied, false}));
    assert(roles.Finalize(plan, {true, SimEffectKnowledge::ConfirmedApplied, true})); // reconciled old storage effects.
    auto current = roles.Revision(false);
    auto all = roles.Revision(true);
    assert(AcceptReload(roles, {{{9}, true, false, true, false}}, 1, current, false));
    assert(roles.Projection(false).size() == 1 && roles.Projection(true).empty());
    // Failed historical read does not call acceptance and therefore leaves current usable.
    assert(AcceptReload(roles, {{{9}, false, true, false, true}}, 1, all, true));
    current = roles.Revision(false);
    all = roles.Revision(true);
    assert(!AcceptReload(roles, {}, 1, current, false)); // repeated attempt cannot erase the view.
    assert(AcceptReload(roles, {}, 2, current, false));
    assert(roles.Projection(false).empty() && roles.Projection(true).size() == 1);
    assert(!AcceptReload(roles, {{{9}, true, false, false, false}, {{9}, false, true, false, false}},
        2, all, true)); // malformed duplicate identities leave historical projection unchanged.
    assert(roles.Projection(true).size() == 1);
    roles.NoteLocalRoleMutation();
    assert(!AcceptReload(roles, {}, 3, current, false)); // load predating local role change is stale.
}
/** @brief Recording local-card boundary for profile transition ordering checks. */
struct PrimitiveBoundary final : SimLocalCardPort {
    bool valid = true;
    SimLocalProfileExecutionResult result {{0, 47}, true, SimEffectKnowledge::ConfirmedNotApplied, true};
    std::optional<SimSwitchProfileRequest> received;
    std::vector<int> &trace;
    explicit PrimitiveBoundary(std::vector<int> &events) : trace(events) {}
    void VerifyPin(const SimVerifyPinRequest &) override { assert(false); }
    void ReadElementaryFile(const SimReadEfRequest &) override { assert(false); }
    std::optional<SimLocalProfileTransitionRef> RegisterExpectedProfileTransition(const SimSwitchProfileRequest &request) override
    {
        if (!valid) { return std::nullopt; }
        assert(request.simContext_.simSentSession_);
        trace.push_back(1);
        return SimLocalProfileTransitionRef {request.simContext_.simStep_, *request.simContext_.simSentSession_};
    }
    SimLocalProfileExecutionResult SwitchLocalProfile(const SimSwitchProfileRequest &request) override
    {
        received = request;
        trace.push_back(2);
        if (!valid) { return {{-91, std::nullopt}, false, SimEffectKnowledge::NotSent, true}; }
        return result;
    }
    void EndLocalProfileWait(const SimLocalProfileTransitionRef &transition, SimEffectKnowledge effect) override
    {
        assert(received && transition.simStep_ == received->simContext_.simStep_);
        assert(effect == result.simEffect_);
        trace.push_back(4);
    }
};
/** @brief Recording preference boundary for the accepted profile transition. */
struct PreferenceBoundary final : SimProfilePreferencePort {
    std::vector<int> &trace;
    explicit PreferenceBoundary(std::vector<int> &events) : trace(events) {}
    void AcceptLocalProfilePreference(const SimStepRef &source, SimSlotId slot) override
    {
        assert(source.simRequest_.simOwner_ == SimRequestOwner::LocalCard && slot.simLegacySlotId_ == 1);
        trace.push_back(3);
    }
};
void ProfileParametersAndResults()
{
    std::vector<int> events;
    PrimitiveBoundary primitive(events);
    PreferenceBoundary preference(events);
    SimLocalCardRequests local(primitive, preference);
    SimStepRef step {{7, {3,4}, SimRequestOwner::LocalCard}, 1, 1};
    SimSessionRef session {{3,4}, {{1}, "euicc"}, 6};
    SimRequestContext context {step, std::nullopt, SimSlotTarget {{1}}, session,
        {SimInternalCompletionRoute {SimInternalReplyRef {8}}, false}};
    SimSwitchProfileRequest request {context, {{1}, "euicc"}, "profile-id", -7, true,
        SimVerifiedPortRoute {"physical-euicc", 4, 2}, 200};
    int32_t enumOut = -999;
    auto result = local.SwitchLocalProfile(request);
    assert(AssignLocalProfileLegacyResult(result, enumOut) == 0 && enumOut == 47);
    assert((events == std::vector<int> {1,2,3,4})); // enum failure still reaches original preference node.
    assert(primitive.received->simLegacyPortIndex_ == -7 && primitive.received->simForceDisableProfile_ &&
        primitive.received->simIccid_ == request.simIccid_ && primitive.received->simVerifiedRoute_->simPortIndex_ == 4);
    primitive.valid = false;
    events.clear(); enumOut = 123;
    result = local.SwitchLocalProfile(request);
    assert(AssignLocalProfileLegacyResult(result, enumOut) == -91 && enumOut == 123);
    assert((events == std::vector<int> {2})); // invalid slot/File registers no expectation or preference.
    primitive.valid = true;
    primitive.result = {{0, 58}, true, SimEffectKnowledge::Unknown, false};
    events.clear();
    result = local.SwitchLocalProfile(request);
    assert(AssignLocalProfileLegacyResult(result, enumOut) == 0 && enumOut == 58);
    assert((events == std::vector<int> {1,2,3,4})); // timeout/unknown stays a distinct internal effect.
    primitive.result = {{0, 0}, true, SimEffectKnowledge::ConfirmedApplied, false};
    events.clear();
    result = local.SwitchLocalProfile(request);
    assert(AssignLocalProfileLegacyResult(result, enumOut) == 0 && enumOut == 0);
    assert((events == std::vector<int> {1,2,3,4})); // card success cannot prove the channel closed.
}
}
int main()
{
    PrimaryModes();
    RequestAndConflictIdentity();
    CompletionBoundaries();
    JointRowsAndIndependentRoles();
    ProfileParametersAndResults();
    std::cout << "assignment / completion / Profile protocol scenarios passed\n";
}
