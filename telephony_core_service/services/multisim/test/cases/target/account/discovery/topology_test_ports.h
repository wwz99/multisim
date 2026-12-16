// SPDX-License-Identifier: Apache-2.0
#ifndef OHOS_TELEPHONY_MULTISIM_TEST_TOPOLOGY_TEST_PORTS_H
#define OHOS_TELEPHONY_MULTISIM_TEST_TOPOLOGY_TEST_PORTS_H

#include <gtest/gtest.h>

#include <atomic>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "account/topology_service.h"
#include "role_assignment/assignment_service.h"
#include "role_assignment/assignment_store_adapter.h"

namespace OHOS::Telephony::MultiSim::Test {
inline constexpr auto kRaw0 = "8900000000000000000";
inline constexpr auto kRaw1 = "8900000000000000001";
inline constexpr auto kEncoded1 = "AB2FA72FFEABDAB4E56CB9230C9A119AB236ECE269144D4E335A36E2D26558F2";
inline constexpr auto kPrimary = "persist.telephony.MainSlotId";
inline constexpr auto kIccid = "persist.telephony.MainCard.Iccid";
inline constexpr auto kData = "persist.telephony.MainCellularDataSlotId";
inline constexpr auto kPreference = "persist.telephony.userPreferPrimarySlot";

/** @brief Store stub that reports supported calls as rejected without persistence. */
class StubRejectingAccountStore final : public SimAccountStore {
public:
    SimAccountStoreWriteResult WriteDisplayNumber(const SimAccountNumberPatch &) override { return {-1, false, true}; }
    SimAccountStoreWriteResult WriteActiveProjection(const SimAccountActivePatch &) override { return {-1, false, true}; }
    SimAccountStoreWriteResult WriteDisplayName(const SimAccountNamePatch &) override { return {-1, false, true}; }
    SimAccountStoreWriteResult WriteLabel(const SimAccountLabelPatch &) override { return {-1, false, true}; }
    SimAccountLoadResult LoadAccounts(const SimAccountLoadRequest &r) override { return {r, -1, false, false, {}, {},}; }
    SimAccountIdentityMatch MatchAccountByIccid(const std::string &) override { return {-1, true, std::nullopt}; }
    SimAccountDiscoveryStoreResult WriteDiscoveredAccount(const SimAccountDiscoveryWritePlan &) override
    { return {-1, std::nullopt, false, true, SimEffectKnowledge::Rejected}; }
    SimAccountStoreWriteResult WriteRemoval(const SimAccountRemovalPatch &) override { return {-1, false, true}; }
};

/**
 * @brief Controllable account discovery/store boundary for topology tests.
 *
 * It retains plans, match/write counts, optional persisted rows, and original
 * evidence; it does not implement production account policy or row ownership.
 */
class FakeDiscoveryAccountStore final : public SimAccountStore {
public:
    std::optional<SimAccountStorageRow> simMatched_;
    int32_t simMatchResult_ {0};
    bool simMatchFinished_ {true};
    SimAccountDiscoveryStoreResult simStored_ {0, SimSubscriptionId{41}, true, true, SimEffectKnowledge::ConfirmedApplied};
    std::function<void(const SimAccountDiscoveryWritePlan &)> simBeforeStoreReturn_;
    std::function<SimAccountDiscoveryStoreResult(const SimAccountDiscoveryWritePlan &)> simProduceStore_;
    unsigned simMatches_ {0};
    unsigned simWrites_ {0};
    std::atomic<unsigned> simOtherWrites_ {0};
    std::function<SimAccountLoadResult(const SimAccountLoadRequest &)> simLoad_;
    std::atomic<unsigned> simLoads_ {0};
    std::optional<SimAccountDiscoveryWritePlan> simLastPlan_;
    std::optional<SimDiscoveryCallRef> simLastMatchCall_;
    std::optional<SimDiscoveryCallRef> simReturnedMatch_;
    std::map<uint64_t, SimAccountDiscoveryStoreResult> simOriginalEvidence_;
    std::mutex simCallsMutex_;
    bool simPersistRows_ {false};
    size_t simInserts_ {0};
    std::map<std::string, SimAccountStorageRow> simRows_;
    std::function<void(SimDiscoveryCallRef)> simBeforeMatchReturn_;

    void RecordWrite(const SimAccountDiscoveryWritePlan &plan, SimSubscriptionId assigned)
    {
        if (!simPersistRows_) { return; }
        std::lock_guard<std::mutex> guard(simCallsMutex_);
        if (!plan.simExistingSubscription_) { ++simInserts_; }
        auto &row = simRows_[plan.simAccountFields_.simIccid_];
        row.simSubscription_ = assigned;
        row.simIccid_ = plan.simAccountFields_.simIccid_;
        row.simLegacyPosition_ = plan.simAccountFields_.simLegacyPosition_;
        row.simActive_ = plan.simAccountFields_.simActive_;
        if (plan.simAccountFields_.simLegacyLabel_) { row.simLegacyLabel_ = plan.simAccountFields_.simLegacyLabel_; }
    }
    SimAccountIdentityMatch MatchDiscoveryAccount(SimDiscoveryCallRef call, const std::string &iccid) override
    {
        {
            std::lock_guard<std::mutex> guard(simCallsMutex_);
            simLastMatchCall_ = call;
        }
        const auto match = MatchAccountByIccid(iccid);
        if (simBeforeMatchReturn_) { simBeforeMatchReturn_(call); }
        return match;
    }
    bool DiscoveryMatchReturned(SimDiscoveryCallRef call) override { return simReturnedMatch_ == call; }
    std::optional<SimAccountDiscoveryStoreResult> ReadDiscoveryEvidence(SimDiscoveryCallRef call) override
    {
        const auto found = simOriginalEvidence_.find(call.simAdmission_);
        return found == simOriginalEvidence_.end() ? std::nullopt : std::make_optional(found->second);
    }
    void ProveApplied(const SimAccountDiscoveryWritePlan &plan, SimSubscriptionId assigned)
    {
        RecordWrite(plan, assigned);
        simOriginalEvidence_.insert_or_assign(plan.simCall_.simAdmission_, SimAccountDiscoveryStoreResult {
            0, assigned, true, true, SimEffectKnowledge::ConfirmedApplied, SimDiscoveryWriteEvidence {plan.simCall_, plan.Columns(), 0}});
    }
    SimAccountStoreWriteResult WriteDisplayNumber(const SimAccountNumberPatch &) override { return CountUnsupportedWrite(); }
    SimAccountStoreWriteResult WriteActiveProjection(const SimAccountActivePatch &) override { return CountUnsupportedWrite(); }
    SimAccountStoreWriteResult WriteDisplayName(const SimAccountNamePatch &) override { return CountUnsupportedWrite(); }
    SimAccountStoreWriteResult WriteLabel(const SimAccountLabelPatch &) override { return CountUnsupportedWrite(); }
    SimAccountLoadResult LoadAccounts(const SimAccountLoadRequest &r) override
    {
        ++simLoads_;
        return simLoad_ ? simLoad_(r) : SimAccountLoadResult{r,-1,false,false,{}, {}};
    }
    SimAccountIdentityMatch MatchAccountByIccid(const std::string &iccid) override
    {
        std::lock_guard<std::mutex> guard(simCallsMutex_);
        ++simMatches_;
        const auto row = simRows_.find(iccid);
        return {simMatchResult_, simMatchFinished_, row == simRows_.end() ? simMatched_ : std::make_optional(row->second)};
    }
    SimAccountDiscoveryStoreResult WriteDiscoveredAccount(const SimAccountDiscoveryWritePlan &plan) override
    {
        auto result = simStored_;
        const auto produce = simProduceStore_;
        const auto beforeReturn = simBeforeStoreReturn_;
        {
            std::lock_guard<std::mutex> guard(simCallsMutex_);
            ++simWrites_;
            simLastPlan_ = plan;
        }
        if (beforeReturn) { beforeReturn(plan); }
        if (produce) { result = produce(plan); }
        if (!result.simEvidence_ && result.simWriteConfirmed_ && result.simEffect_ == SimEffectKnowledge::ConfirmedApplied) {
            if (result.simAssignedSubscription_) { RecordWrite(plan, *result.simAssignedSubscription_); }
            result.simEvidence_ = SimDiscoveryWriteEvidence {plan.simCall_, plan.Columns(), 0};
        }
        if (!result.simEvidence_ && result.simEffect_ == SimEffectKnowledge::ConfirmedNotApplied) {
            result.simEvidence_ = SimDiscoveryWriteEvidence {plan.simCall_, 0, plan.Columns()};
        }
        return result;
    }
    SimAccountStoreWriteResult WriteRemoval(const SimAccountRemovalPatch &) override { return CountUnsupportedWrite(); }
private:
    SimAccountStoreWriteResult CountUnsupportedWrite()
    {
        ++simOtherWrites_;
        return {-1, false, true};
    }
};

/**
 * @brief In-memory assignment parameter port with controllable completion proof.
 *
 * It records writes and can inject tracked evidence, but does not model the real
 * provider, system parameters, or persistence durability.
 */
class FakeAssignmentParameterPort final : public SimAssignmentParameterPort {
public:
    std::map<std::string, std::string> simValues_ {{kPrimary, "0"}, {kData, "0"},
        {kIccid, "previous"}, {kPreference, "false"}};
    std::vector<std::pair<std::string, std::string>> simWrites_;
    std::function<SimAssignmentParameterResult(const std::string &, std::string &)> simReadResult_;
    std::function<SimAssignmentParameterResult(const std::string &)> simWriteResult_;
    std::vector<SimTrackedParameterOperation> simOriginals_;
    std::optional<SimTrackedParameterEvidence> simEvidence_;
    std::function<SimTrackedParameterOutcome(const SimTrackedParameterOperation &, SimAssignmentParameterResult)> simClassify_;
    size_t simEvidenceReads_ {0};
    SimTrackedParameterOutcome WriteTrackedParameter(const SimTrackedParameterOperation &operation, const std::string &key,
        const std::string &value) override
    {
        simOriginals_.push_back(operation);
        if (simClassify_) { return simClassify_(operation, Write(key, value)); }
        return SimAssignmentParameterPort::WriteTrackedParameter(operation, key, value);
    }
    std::optional<SimTrackedParameterEvidence> ReadTrackedParameterEvidence(const SimTrackedParameterOperation &) override
    {
        ++simEvidenceReads_;
        return simEvidence_;
    }
    /** @see SimAssignmentParameterPort::Read */
    SimAssignmentParameterResult Read(const std::string &key, const std::string &fallback,
        std::string &value) override
    {
        if (simReadResult_) {
            return simReadResult_(key, value);
        }
        const auto found = simValues_.find(key);
        value = found == simValues_.end() ? fallback : found->second;
        return {0, true};
    }
    SimAssignmentParameterResult Write(const std::string &key, const std::string &value) override
    {
        simWrites_.emplace_back(key, value);
        const auto result = simWriteResult_ ? simWriteResult_(key) : SimAssignmentParameterResult {0, true};
        if (result.simCallFinished_ && result.simParameterResult_ == 0) { simValues_[key] = value; }
        return result;
    }
};
/** @brief Recording radio port that accepts switch handoff without real hardware. */
class RecordingRadioExecutionPort final : public SimRadioExecutionPort {
public:
    unsigned simSwitches_ {0};
    mutable std::function<void()> simBeforeRead_;
    SimPrimaryRadioObservation ReadPrimaryRadioObservation(SimSlotId slot) const override
    {
        if (simBeforeRead_) { const_cast<RecordingRadioExecutionPort *>(this)->simBeforeRead_(); simBeforeRead_ = {}; }
        return {slot, slot == SimSlotId {1} ? 0 : 1, false, false, 9, true,
            SimPrimaryProtocolRouting {slot == SimSlotId {0} ? 100u : 200u,
                {{100, {0}, 8, SimRadioProtocolCapability {1, 0x22}},
                 {200, {1}, 9, SimRadioProtocolCapability {0, 0x11}}}}};
    }
    SimRadioSubmitDisposition SwitchPrimaryRadio(const SimRadioSwitchRequest &, const SimRadioSendQualification &) override
    { ++simSwitches_; return SimRadioSubmitDisposition::HandoffAccepted; }
    void EndLegacySenseSwitch(const SimStepRef &, const SimRadioDomainId &) override { ++simSwitches_; }
};
/**
 * @brief Controllable role Provider port for role-planning tests.
 *
 * It records operations and can return original evidence; cross-process Provider
 * persistence and notification delivery remain outside this fake.
 */
class FakeAssignmentRoleProviderPort final : public SimAssignmentRoleProviderPort {
public:
    bool simIndependent_ {true};
    std::function<SimRoleProviderOutcome(const SimRoleProviderOperation &)> simControl_;
    std::optional<SimRoleProviderEvidence> simOriginalEvidence_;
    std::mutex simMutex_;
    std::vector<std::pair<SimDefaultRole, int32_t>> simWrites_;
    std::map<SimDefaultRole, int32_t> simPersisted_;

    bool HasIndependentRoleTransactions() const override { return simIndependent_; }
    SimRoleProviderOutcome UpdateDefaultCard(const SimRoleProviderOperation &operation, std::string_view uri,
        const SimRoleProviderValues &values) override
    {
        EXPECT_EQ(uri, "datashare:///com.ohos.simability/sim/sim_info/set_card");
        EXPECT_EQ(values[0].first, "sim_id");
        EXPECT_EQ(values[1].first, "card_type");
        EXPECT_EQ(values[1].second, operation.simRole_ == SimDefaultRole::Voice ? 1 : 2);
        {
            std::lock_guard<std::mutex> lock(simMutex_);
            simWrites_.emplace_back(operation.simRole_, values[0].second);
        }
        const auto outcome = simControl_ ? simControl_(operation) : SimRoleProviderOutcome {0, true, SimRoleProviderEffect::Applied};
        if (outcome.simEffect_ == SimRoleProviderEffect::Applied) {
            std::lock_guard<std::mutex> lock(simMutex_);
            simPersisted_[operation.simRole_] = values[0].second;
        }
        return outcome;
    }
    std::optional<SimRoleProviderEvidence> ReadRoleProviderEvidence(const SimRoleProviderOperation &) override
    {
        std::lock_guard<std::mutex> lock(simMutex_);
        return simOriginalEvidence_;
    }
};
/** @brief Records production output intents and exposes synchronous test hooks. */
class RecordingAssignmentOutputPort final : public SimAssignmentOutputPort {
public:
    std::vector<std::string> simEvents_;
    std::vector<std::pair<SimSlotId, SimSubscriptionId>> simMainChanges_;
    std::vector<std::pair<SimSlotId, SimSubscriptionId>> simDataChanges_;
    std::function<void()> simOnPrimaryPhaseDone_;
    void PublishPrimaryPhase(SimPrimaryPhaseNotification phase, bool) override
    {
        if (phase == SimPrimaryPhaseNotification::FINISHED && simOnPrimaryPhaseDone_) { simOnPrimaryPhaseDone_(); }
    }
    void PublishMainCardChanged(SimSlotId) override { simEvents_.emplace_back("primary"); }
    void PublishMainCardChanged(SimSlotId slot, SimSubscriptionId subscription) override
    {
        simMainChanges_.emplace_back(slot, subscription);
        PublishMainCardChanged(slot);
    }
    std::vector<std::pair<SimDefaultRole, std::optional<SimSubscriptionId>>> simRoleChanges_;
    bool simPublishRole_ {true};
    bool PublishDefaultRoleChanged(SimDefaultRole role, std::optional<SimSubscriptionId> subscription) override
    {
        simRoleChanges_.emplace_back(role, subscription);
        simEvents_.emplace_back(role == SimDefaultRole::Voice ? "voice" : "sms");
        return simPublishRole_;
    }
    std::function<void(SimSubscriptionId)> simOnDataChanged_;
    std::function<void(SimSlotId)> simOnDataBehavior_;
    void ReportDefaultDataSelection(SimSlotId slot) override
    {
        simEvents_.emplace_back("data-behavior");
        simDataBehavior_.push_back(slot);
        if (simOnDataBehavior_) { simOnDataBehavior_(slot); }
    }
    std::vector<SimSlotId> simDataBehavior_;
    void PublishDefaultDataChanged(SimSlotId slot, SimSubscriptionId subscription) override
    {
        simDataChanges_.emplace_back(slot, subscription);
        simEvents_.emplace_back("data");
        if (simOnDataChanged_) { simOnDataChanged_(subscription); }
    }
};
/** @brief Records the integer results routed to a Legacy caller. */
class RecordingLegacyIntCompletionPort final : public SimLegacyIntCompletionPort {
public:
    std::vector<int32_t> simResults_;
    std::function<void()> simCallback_;
    void CompleteLegacyInt(const SimCompletionPlan &, int32_t result) override
    {
        simResults_.push_back(result);
        if (simCallback_) { simCallback_(); }
    }
};

inline SimAccountRecord Account(SimSubscriptionId subscription, const std::string &iccid, bool active = true)
{
    SimAccountProjection current;
    current.simActive_ = active;
    current.simLegacyPosition_ = SimSlotId {subscription.simLegacySimId_};
    SimAccountProjection historical = current;
    return {subscription, iccid, 1, current, historical};
}
inline SimCardDiscoveryObservation Discovery(int slot, uint64_t generation, const std::string &iccid)
{ return {{SimRuntimeEpoch {5, 9}, SimCardApplicationTarget {SimSlotId {slot}, "USIM"}, generation},
          generation + 10, iccid}; }
inline SimAccountDiscoveryStoreResult Stored(SimSubscriptionId subscription)
{ return {0, subscription, true, true, SimEffectKnowledge::ConfirmedApplied}; }

/**
 * @brief Assembles real topology and assignment services with controlled ports.
 *
 * The fixture binds the assignment planner but contains no test-owned business
 * state; teardown relies on value-member destruction after each test.
 */
struct TopologyDiscoveryTestFixture {
    SimSlotCatalog simCatalog_ {{
        {SimSlotId {0}, SimEndpointKind::Physical, 1, SimRadioDomainId {"modem-1"}, SimVisibilityClass::Ordinary, false},
        {SimSlotId {1}, SimEndpointKind::Physical, 0, SimRadioDomainId {"modem-0"}, SimVisibilityClass::Ordinary, false}},
        {2, 2, 2, 2, 2}};
    FakeDiscoveryAccountStore simAccountStore_;
    SimTopologyService simTopology_ {simCatalog_, simAccountStore_, SimRuntimeEpoch {5, 9}};
    FakeAssignmentParameterPort simParameters_;
    SimAssignmentStoreAdapter simStore_ {simParameters_};
    RecordingRadioExecutionPort simRadio_;
    RecordingAssignmentOutputPort simOutput_;
    RecordingLegacyIntCompletionPort simCompletion_;
    SimAssignmentService simService_ {simCatalog_, simStore_, simRadio_, simOutput_, simTopology_, simCompletion_,
        SimRuntimeEpoch {5, 9}, SimAssignmentService::SimPrimarySwitchScope::ExistingBranches};
    TopologyDiscoveryTestFixture()
    {
        simTopology_.BindRolePlanner(simService_);
        EXPECT_TRUE(simTopology_.AcceptSlotAssembly({1},true));
    }
};

/**
 * @brief Seeds real bindings for Primary service tests without a Provider write.
 *
 * The rejecting store prevents discovery I/O; tests use the accepted stored
 * discovery path and own the resulting role-operation lifecycle.
 */
struct PrimaryTopologyTestFixture {
    SimSlotCatalog simCatalog_ {{
        {SimSlotId {0}, SimEndpointKind::Physical, 1, SimRadioDomainId {"modem-1"}, SimVisibilityClass::Ordinary, false},
        {SimSlotId {1}, SimEndpointKind::Physical, 0, SimRadioDomainId {"modem-0"}, SimVisibilityClass::Ordinary, false}},
        {2, 2, 2, 2, 2}};
    StubRejectingAccountStore simAccountStore_;
    SimTopologyService simTopology_ {simCatalog_, simAccountStore_, SimRuntimeEpoch {5, 9}};
    FakeAssignmentParameterPort simParameters_;
    SimAssignmentStoreAdapter simStore_ {simParameters_};
    RecordingRadioExecutionPort simRadio_;
    RecordingAssignmentOutputPort simOutput_;
    RecordingLegacyIntCompletionPort simCompletion_;
    SimAssignmentService simService_ {simCatalog_, simStore_, simRadio_, simOutput_, simTopology_, simCompletion_,
        SimRuntimeEpoch {5, 9}, SimAssignmentService::SimPrimarySwitchScope::ExistingBranches};
    uint64_t simDiscoveryGeneration_ {0};
    SimBindingRef seed(int slot, SimSubscriptionId subscription, const std::string &iccid, bool active = true)
    {
        EXPECT_TRUE(simTopology_.AcceptSlotAssembly(SimSlotId {slot}, true));
        auto binding = simTopology_.AcceptStoredDiscovery(Discovery(slot, ++simDiscoveryGeneration_, iccid),
            Account(subscription, iccid, active), Stored(subscription));
        EXPECT_TRUE(binding.has_value());
        return binding.value_or(SimBindingRef {});
    }
};

inline SimSwitchPrimaryCommand Command(const SimBindingRef &binding, bool withBinding = true)
{
    return {SimSlotTarget {binding.simSlot_}, true,
        {SimSynchronousCompletionRoute {SimSynchronousWaitRef {31}}, false}, std::nullopt,
        withBinding ? std::optional<SimBindingRef>{binding} : std::nullopt};
}
} // namespace OHOS::Telephony::MultiSim::Test
#endif
