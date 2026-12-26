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

/** @file Drives the Card status protocol over real session, discovery and Account cleanup owners. */
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "../../shared/mapping_compatibility_scenario.h"
#include "../account/compatibility/account_test_driver.h"
#include "account/legacy_entry.h"
#include "card/runtime/card_observation_runtime.h"
#include "card/state/card_status_protocol.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
using Event = SimCardStatusEvent;
using Raw = SimPhysicalIccStatus;
using Kind = SimPhysicalCardType;
using Phase = SimGuard::MappingProtocolStep;
constexpr SimRuntimeEpoch MAPPING_EPOCH {5, 9};
constexpr const char *NEIGHBOR = "dual-neighbor";
constexpr const char *ORIGINAL = "dual-original";

/** @brief Rejects a selected removal and both refresh queries. Only confirmed patches reach the in-memory rows. */
class FaultInjectingMappingTable final : public FakeAccountTable {
public:
    /** @brief Starts allocation at a non-index identity. */
    FaultInjectingMappingTable() : FakeAccountTable(77) {}

    /** @brief Records the actual Provider predicate and write mask. @see SimAccountStore::WriteRemoval */
    SimAccountStoreWriteResult WriteRemoval(const SimAccountRemovalPatch &patch) override
    {
        simPatches_.push_back(patch);
        if (simRejectRemoval_) {
            return {-1, false, true};
        }
        return FakeAccountTable::WriteRemoval(patch);
    }

    /** @brief Keeps both cached views at their last known values. @see SimAccountStore::LoadAccounts */
    SimAccountLoadResult LoadAccounts(const SimAccountLoadRequest &request) override
    {
        simLoads_.push_back(request.simView_);
        return {request, -1, false, false, {}, {}};
    }

    bool simRejectRemoval_ {false};
    std::vector<SimAccountRemovalPatch> simPatches_;
    std::vector<SimAccountReadView> simLoads_;
};

/**
 * @brief Supplies physical-pair layout facts without choosing cleanup columns.
 * @param[in] slot Endpoint in this two-slot fixture.
 * @return The position used by the real Account policy.
 */
std::optional<SimLegacyAccountSlotFacts> PhysicalFacts(SimSlotId slot)
{
    using Position = SimLegacyAccountSlotFacts::Position;
    SimLegacyAccountSlotFacts facts {};
    facts.simLayout_ = SimLegacyAccountSlotFacts::Layout::PhysicalPair;
    facts.simLegacyPosition_ = slot == SimSlotId {0} ? Position::First : Position::Second;
    return facts;
}

/** @brief Keeps all Card events on the test thread, with transport delivery controlled by original ticket. */
class MappingTestDriver final {
public:
    /** @brief Assembles two physical endpoints before any real discovery or cleanup. */
    MappingTestDriver()
    {
        simTopology_.BindRolePlanner(simRoles_);
        for (const auto &endpoint : simCatalog_.Slots()) {
            EXPECT_TRUE(simTopology_.AcceptSlotAssembly(endpoint.simSlot_, true));
        }
    }

    /**
     * @brief Registers the application and publishes its verified identity to Account.
     * @param[in] slot Physical endpoint.
     * @param[in] generation Monotonic generation of this application.
     * @param[in] iccid Test identity supplied by the device.
     * @return True only when the production binding is visible.
     */
    bool Insert(int slot, uint64_t generation, const std::string &iccid)
    {
        return simRuntime_.ObserveVerifiedCard({{slot}, "usim"}, generation, iccid).has_value() &&
            simTopology_.FindBinding({slot}).has_value();
    }

    /**
     * @brief Captures the runtime completion without delivering the reply.
     * @param[in] slot Original request slot.
     * @return The admitted ticket or an invalid ticket after a failed expectation.
     */
    SimCardStatusProtocol::ReadTicket Hold(int slot)
    {
        const auto request = simProtocol_.BeginStatusRead({slot}, [this](SimSlotId endpoint) {
            return simRuntime_.PrepareStatusRead(endpoint);
        });
        EXPECT_TRUE(request);
        return request.value_or(SimCardStatusProtocol::ReadTicket {});
    }

    /**
     * @brief Issues and completes a new device status read in the current generation.
     * @param[in] slot Physical endpoint.
     * @param[in] raw Valid device state.
     * @param[in] iccid Device identity, empty for absence.
     * @return Effects projected by Card.
     */
    SimCardStatusEffects Observe(int slot, Raw raw, const std::string &iccid)
    {
        const auto kind = raw == Raw::Absent ? Kind::Unknown : Kind::Usim;
        return simProtocol_.CompleteStatusRead(Hold(slot), SimCardStatusReply {raw, kind, iccid});
    }

    /**
     * @brief Observes the mark inside the runtime handoff, before synthesized absence.
     * @param[in] slot Slot selected by the mapping input.
     * @return No value on rejected re-entry, otherwise the production effects.
     */
    std::optional<SimCardStatusEffects> Map(int slot)
    {
        const auto source = simSessions_.PhysicalSource({slot});
        return simProtocol_.NotifySimSlotsMapping({slot}, [this, source](SimSlotId endpoint) {
            EXPECT_TRUE(source);
            EXPECT_EQ(simProtocol_.MappingSource(endpoint), source) << "MAPPING_SOURCE_NOT_MARKED";
            EXPECT_TRUE(simRuntime_.HasVerifiedCard(endpoint));
            return simRuntime_.NotifySimSlotsMapping(endpoint);
        });
    }

    /**
     * @brief Verifies that the mark is consumed before Account accesses the Provider.
     * @param[in] slot Slot to address.
     * @param[in] sequence Exact runtime sequence returned by the mapping.
     * @return Outcome and notification request, or no value for an invalid ticket.
     */
    std::optional<SimCardStatusProtocol::CleanupResult> Cleanup(int slot, uint64_t sequence)
    {
        return simProtocol_.ConsumeMapping({slot}, sequence, [this](SimSlotId endpoint, uint64_t ticket) {
            EXPECT_FALSE(simProtocol_.MappingSource(endpoint));
            EXPECT_EQ(simRuntime_.ReadPhysicalState(endpoint), SimPublicCardState::Absent);
            EXPECT_FALSE(simTopology_.FindBinding(endpoint));
            return simTopology_.ForgetRemappedSlot(endpoint, ticket);
        });
    }

    /**
     * @brief Invokes the same sequence of mapping and store operations as the Legacy manager.
     * @param[in] action Shared scenario checkpoint.
     * @return Observed row effects and notification attempts.
     */
    std::string CleanupPhase(SimGuard::MappingCleanupAction action);

    /**
     * @brief Controls the transport order of both slots without a scheduler delay.
     * @param[in] step Shared protocol operation.
     * @return Observed physical projection and notification deltas.
     */
    std::string ProtocolPhase(Phase step);

    FaultInjectingMappingTable simTable_;
    SimAccountStoreAdapter simStore_ {simTable_, simTable_};
    SimSlotCatalog simCatalog_ {{
        {{0}, SimEndpointKind::Physical, 1, SimRadioDomainId {"radio-a"}, SimVisibilityClass::Ordinary, false},
        {{1}, SimEndpointKind::Physical, 0, SimRadioDomainId {"radio-b"}, SimVisibilityClass::Ordinary, false}},
        {2, 2, 2, 2, 2}};
    SimTopologyService simTopology_ {simCatalog_, simStore_, MAPPING_EPOCH, PhysicalFacts};
    SimSessionRegistry simSessions_ {MAPPING_EPOCH};
    SimCardObservationRuntime simRuntime_ {simCatalog_, simSessions_, simTopology_, MAPPING_EPOCH};
    SimCardStatusProtocol simProtocol_ {simCatalog_, simSessions_, MAPPING_EPOCH};

private:
    std::string DeliverCleanup(int slot);
    std::string DeliverPair(Raw raw);
    std::string ReportState(int slot, const SimCardStatusEffects &effects) const;

    FakeAssignmentParameterPort simParameters_;
    SimAssignmentStoreAdapter simRoleStore_ {simParameters_};
    RecordingRadioExecutionPort simRadio_;
    RecordingAssignmentOutputPort simOutput_;
    RecordingLegacyIntCompletionPort simCompletion_;
    SimAssignmentService simRoles_ {simCatalog_, simRoleStore_, simRadio_, simOutput_, simTopology_, simCompletion_,
        MAPPING_EPOCH, SimAssignmentService::SimPrimarySwitchScope::ExistingBranches};
    SimCardStatusProtocol::ReadTicket simHeldNeighbor_ {};
    SimCardStatusProtocol::ReadTicket simHeldOriginal_ {};
    unsigned simAccountAttempts_ {0};
};

/**
 * @brief Compares both Provider rows across the failing and successful writes.
 * @param[in] slot Slot to map. The first attempt fails, the second writes and then fails both reloads.
 * @return Actual changes to the stored position, label and neighbor.
 */
std::string MappingTestDriver::DeliverCleanup(int slot)
{
    const auto *main = simTable_.Find(ORIGINAL);
    const auto *neighbor = simTable_.Find(NEIGHBOR);
    if (!main || !neighbor) {
        return "missing initial rows";
    }
    const auto mainBefore = *main;
    const auto neighborBefore = *neighbor;
    const auto binding = simTopology_.FindBinding({0});
    const auto mapped = Map(slot);
    if (!mapped || !mapped->simCleanupSequence_) {
        return "mapping rejected";
    }
    const auto sequence = *mapped->simCleanupSequence_;
    EXPECT_FALSE(Cleanup(1 - slot, sequence));
    EXPECT_FALSE(Cleanup(slot, sequence + 1));
    simTable_.simRejectRemoval_ = slot == 1;
    const auto result = Cleanup(slot, sequence);
    EXPECT_FALSE(Cleanup(slot, sequence));
    if (!result || simTable_.simPatches_.empty()) {
        return "missing cleanup";
    }
    EXPECT_FALSE(result->simSucceeded_);
    simAccountAttempts_ += result->simNotification_ == Event::ACCOUNT_CHANGED;
    const auto &patch = simTable_.simPatches_.back();
    EXPECT_EQ(patch.simSlot_, SimSlotId {slot}) << "MAPPING_WRONG_SLOT";
    EXPECT_FALSE(patch.simLegacyLabel_);
    EXPECT_EQ(patch.simActive_, true);
    EXPECT_EQ(neighbor->simLegacyLabel_, neighborBefore.simLegacyLabel_);
    EXPECT_EQ(main->simLegacyLabel_, mainBefore.simLegacyLabel_);
    EXPECT_EQ(main->simLegacyPosition_, mainBefore.simLegacyPosition_);
    const auto counts = "writes=" + std::to_string(simTable_.simPatches_.size()) +
        " attempts=" + std::to_string(simAccountAttempts_);
    if (slot == 1) {
        EXPECT_EQ(simTopology_.FindBinding({0}), binding);
        const bool unchanged = main->simLegacyPosition_ == mainBefore.simLegacyPosition_;
        return counts + " row=" + (unchanged ? "untouched" : "changed") +
            " label=" + (main->simLegacyLabel_ == mainBefore.simLegacyLabel_ ? "kept" : "written") +
            " neighbor=" + (neighbor->simLegacyPosition_ == neighborBefore.simLegacyPosition_ &&
                simRuntime_.ReadPhysicalState({0}) == SimPublicCardState::Ready ? "kept" : "cleared");
    }
    return counts + " row=" + (neighbor->simLegacyPosition_ ? "kept" : "cleared") +
        " other=" + (main->simLegacyPosition_ == mainBefore.simLegacyPosition_ ? "untouched" : "changed");
}

std::string MappingTestDriver::CleanupPhase(SimGuard::MappingCleanupAction action)
{
    using Action = SimGuard::MappingCleanupAction;
    switch (action) {
        case Action::LockCard: {
            EXPECT_TRUE(Insert(0, 1, NEIGHBOR));
            EXPECT_TRUE(Insert(1, 1, ORIGINAL));
            Observe(0, Raw::Ready, NEIGHBOR);
            Observe(1, Raw::Pin, ORIGINAL);
            const auto main = simTopology_.FindBinding({1});
            const auto neighbor = simTopology_.FindBinding({0});
            if (!main || !neighbor) {
                return "missing binding";
            }
            return "main-slot=" + std::to_string(main->simSlot_.simLegacySlotId_) +
                " neighbor-slot=" + std::to_string(neighbor->simSlot_.simLegacySlotId_);
        }
        case Action::FailSlot1Write:
            return DeliverCleanup(1);
        case Action::ClearSlot0Write:
            return DeliverCleanup(0);
        case Action::ReenterBoth: {
            const auto writes = simTable_.simPatches_.size();
            const auto attempts = simAccountAttempts_;
            const auto main = Map(1);
            const auto neighbor = Map(0);
            return std::string("reentry=") + (!main && !neighbor ? "no-sim-card" : "accepted") +
                " writes=+" + std::to_string(simTable_.simPatches_.size() - writes) +
                " attempts=+" + std::to_string(simAccountAttempts_ - attempts);
        }
    }
    return {};
}

/**
 * @brief Formats only observations read back from the session registry and emitted effects.
 * @param[in] slot Endpoint that received the operation.
 * @param[in] effects Actual publication requests for this step.
 * @return Physical projection and counts in the shared trace format.
 */
std::string MappingTestDriver::ReportState(int slot, const SimCardStatusEffects &effects) const
{
    const auto status = simSessions_.ReadPhysicalCard({slot});
    if (!status || !effects.simObservation_) {
        return "no physical state";
    }
    const auto count = [&effects](Event event) {
        return std::to_string(std::count(effects.simEvents_.begin(), effects.simEvents_.end(), event));
    };
    const bool ready = status->simState_ == SimPublicCardState::Ready;
    const bool absent = status->simState_ == SimPublicCardState::Absent;
    const auto &iccid = effects.simPublishedIccid_;
    const bool restored = iccid == (slot == 0 ? NEIGHBOR : ORIGINAL);
    return std::string("state=") + (ready ? "READY" : absent ? "ABSENT" : "unexpected") +
        " kind=" + (status->simType_ == Kind::Usim ? "usim" : status->simType_ == Kind::Unknown ? "unknown" : "sim") +
        " iccid=" + (iccid.empty() ? "empty" : restored ? "restored" : "changed") +
        " accepted=" + (status->simRaw_ == Raw::Ready ? "ready" : status->simRaw_ == Raw::Absent ? "absent" : "other") +
        " registry=+" + count(Event::REGISTRY) + " observer=+" + count(Event::STATE_CHANGED) +
        (ready ? " common=+" + count(Event::BROADCAST) : "");
}

/**
 * @brief Delivers the newer pair first, then the original pair. Both must leave both slots absent.
 * @param[in] raw Absence for the new reads, READY for the pre-mapping reads.
 * @return Number of settled tickets, observed slot states and any extra publications.
 */
std::string MappingTestDriver::DeliverPair(Raw raw)
{
    const bool newer = raw == Raw::Absent;
    const auto first = newer ? Hold(0) : simHeldNeighbor_;
    const auto second = newer ? Hold(1) : simHeldOriginal_;
    const auto pending = simProtocol_.PendingReads();
    const auto kind = newer ? Kind::Unknown : Kind::Usim;
    const auto neighbor = simProtocol_.CompleteStatusRead(first, SimCardStatusReply {raw, kind, newer ? "" : NEIGHBOR});
    const auto main = simProtocol_.CompleteStatusRead(second, SimCardStatusReply {raw, kind, newer ? "" : ORIGINAL});
    const bool silent = neighbor.simEvents_.empty() && main.simEvents_.empty();
    EXPECT_EQ(neighbor.simObservation_.has_value(), newer);
    EXPECT_EQ(main.simObservation_.has_value(), newer);
    EXPECT_TRUE(silent);
    const auto kept = [this](int slot) {
        const auto status = simSessions_.ReadPhysicalCard({slot});
        return status && status->simRaw_ == Raw::Absent && status->simType_ == Kind::Unknown &&
            !simTopology_.FindBinding({slot}) ? "kept" : "changed";
    };
    return std::string(newer ? "absent-replies=" : "ready-replies=") +
        std::to_string(pending - simProtocol_.PendingReads()) + " slot0=" + kept(0) + " slot1=" + kept(1) +
        (newer ? "" : silent ? " events=unchanged" : " events=raised");
}

std::string MappingTestDriver::ProtocolPhase(Phase step)
{
    switch (step) {
        case Phase::NewerHeldRequests:
            EXPECT_TRUE(Insert(0, 1, NEIGHBOR));
            EXPECT_TRUE(Insert(1, 1, ORIGINAL));
            Observe(0, Raw::Ready, NEIGHBOR);
            Observe(1, Raw::Ready, ORIGINAL);
            simHeldNeighbor_ = Hold(0);
            simHeldOriginal_ = Hold(1);
            return "requests=" + std::to_string(simProtocol_.PendingReads()) + " replies=0";
        case Phase::NewerSlot0SoftwareAbsent:
        case Phase::NewerSlot1SoftwareAbsent: {
            const int slot = step == Phase::NewerSlot0SoftwareAbsent ? 0 : 1;
            const auto mapped = Map(slot);
            if (!mapped || !mapped->simCleanupSequence_) {
                return "missing transition";
            }
            EXPECT_TRUE(Cleanup(slot, *mapped->simCleanupSequence_));
            return ReportState(slot, *mapped);
        }
        case Phase::NewerDeviceAbsentApplied:
            return DeliverPair(Raw::Absent);
        case Phase::NewerLateReadyIgnored:
            return DeliverPair(Raw::Ready);
        case Phase::LateSlot0ReadyResolves:
        case Phase::LateSlot1ReadyResolves: {
            const int slot = step == Phase::LateSlot0ReadyResolves ? 0 : 1;
            const auto identity = slot == 0 ? NEIGHBOR : ORIGINAL;
            return ReportState(slot, Observe(slot, Raw::Ready, identity));
        }
        default:
            ADD_FAILURE() << "Unexpected operation on the common track";
            return {};
    }
}
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: MigrationP21T02.MappingFlagAndCleanup
// business: 映射来源先置，清理失败和成功时按原槽写入
// preconditions: 两个物理槽各有独立身份，原槽锁定，邻槽就绪
// level: service_integration
// entry_type: direct_service
// production_entry: SimCardStatusProtocol::NotifySimSlotsMapping
// production_source: card/state/card_status_protocol.cpp
// call_chain: SimCardStatusProtocol::NotifySimSlotsMapping → SimCardObservationRuntime::NotifySimSlotsMapping → SimTopologyService::AcceptCardSessionInvalidation ⇢ SimCardStatusProtocol::ConsumeMapping → SimTopologyService::ForgetRemappedSlot
// test_doubles: FaultInjectingMappingTable → SimAccountStore
// assertions: 写前已缺卡且标志已消费，首写失败保留两行，邻槽成功仅清其位置，重入无额外效果
// breakpoints: card/state/card_status_protocol.cpp#SimCardStatusProtocol::NotifySimSlotsMapping | account/topology_service.cpp#SimTopologyService::RemoveSlotAccounts
// coverage_boundary: Host 观察通知请求，不验证真实 Provider 和 IPC
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP21T02, MappingFlagAndCleanup)
{
    MappingTestDriver driver;
    SimGuard::ExerciseMappingCleanupCompatibility(SimGuard::BehaviorSide::Target, driver);
    EXPECT_EQ(driver.simTable_.simLoads_, (std::vector<SimAccountReadView> {
        SimAccountReadView::Current, SimAccountReadView::Historical}));
    for (const auto *iccid : {NEIGHBOR, ORIGINAL}) {
        const auto *stored = driver.simTable_.Find(iccid);
        ASSERT_NE(stored, nullptr);
        ASSERT_TRUE(stored->simLegacyLabel_);
        for (const auto view : {SimAccountReadView::Current, SimAccountReadView::Historical}) {
            const auto cached = driver.simTopology_.ReadAccount(stored->simSubscription_, view);
            ASSERT_TRUE(cached);
            EXPECT_EQ(cached->simLegacyLabel_, stored->simLegacyLabel_);
            EXPECT_EQ(cached->simSubscription_, stored->simSubscription_);
        }
    }
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP21T02.MappingCleanupIsSlotScoped
// business: 双槽映射失败和成功时分别核对 Provider 写入范围
// preconditions: 两槽身份不同，先拒绝槽一写入，再接受槽零写入，两种视图均拒绝重载
// level: service_integration
// entry_type: direct_service
// production_entry: SimTopologyService::ForgetRemappedSlot
// production_source: account/topology_service.cpp
// call_chain: SimTopologyService::ForgetRemappedSlot → SimTopologyService::RemoveSlotAccounts
// test_doubles: FaultInjectingMappingTable → SimAccountStore
// assertions: 两次写入按原槽顺序发生，失败行原位保留，成功行位置清空，均不写标签
// breakpoints: account/topology_service.cpp#SimTopologyService::ForgetRemappedSlot | account/topology_service.cpp#SimTopologyService::RemoveSlotAccounts
// coverage_boundary: 受控 Provider，不含产品数据库和平台投递
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP21T02, MappingCleanupIsSlotScoped)
{
    MappingTestDriver driver;
    SimGuard::ExerciseMappingCleanupCompatibility(SimGuard::BehaviorSide::Target, driver);
    const auto &patches = driver.simTable_.simPatches_;
    ASSERT_EQ(patches.size(), 2u);
    EXPECT_EQ(patches.front().simSlot_, SimSlotId {1});
    EXPECT_EQ(patches.back().simSlot_, SimSlotId {0});
    const auto *original = driver.simTable_.Find(ORIGINAL);
    const auto *neighbor = driver.simTable_.Find(NEIGHBOR);
    ASSERT_NE(original, nullptr);
    ASSERT_NE(neighbor, nullptr);
    EXPECT_TRUE(original->simLegacyPosition_);
    EXPECT_FALSE(neighbor->simLegacyPosition_);
    EXPECT_FALSE(driver.simProtocol_.MappingSource({0}));
    EXPECT_FALSE(driver.simProtocol_.MappingSource({1}));
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP21T02.DualSlotMappingReplies
// business: 双槽软件缺卡后先收新设备缺卡再收旧就绪，最后各自恢复
// preconditions: 两槽都已就绪，按原票持有各自的旧设备回复
// level: service_integration
// entry_type: direct_service
// production_entry: SimCardStatusProtocol::CompleteStatusRead
// production_source: card/state/card_status_protocol.cpp
// call_chain: SimCardStatusProtocol::CompleteStatusRead → SimSessionRegistry::ReadPhysicalCard
// test_doubles: FaultInjectingMappingTable → SimAccountStore
// assertions: 已结清回复数正确，旧票没有状态或通知输出，新观察各恢复一次
// breakpoints: card/state/card_status_protocol.cpp#SimCardStatusProtocol::CompleteStatusRead
// coverage_boundary: 双槽物理卡 Host 时序，不含真实调制解调器和广播投递
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP21T02, DualSlotMappingReplies)
{
    MappingTestDriver driver;
    // The post-mapping device observation carries a new, independently verified application.
    SimGuard::ExerciseDualSlotMappingCompatibility(SimGuard::BehaviorSide::Target, driver, [&driver](int slot) {
        EXPECT_EQ(driver.simProtocol_.PendingReads(), 0u);
        EXPECT_TRUE(driver.Insert(slot, 2, slot == 0 ? NEIGHBOR : ORIGINAL));
    });
    EXPECT_EQ(driver.simProtocol_.PendingReads(), 0u);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP21T02.MappingAloneRetiresHeldReady
// business: 映射本身隔离旧就绪，不依赖后续设备缺卡
// preconditions: 持有两张原槽旧票，邻槽有独立绑定
// level: service_integration
// entry_type: direct_service
// production_entry: SimCardStatusProtocol::NotifySimSlotsMapping
// production_source: card/state/card_status_protocol.cpp
// call_chain: SimCardStatusProtocol::NotifySimSlotsMapping → SimCardObservationRuntime::NotifySimSlotsMapping ⇢ SimCardStatusProtocol::CompleteStatusRead
// test_doubles: FaultInjectingMappingTable → SimAccountStore
// assertions: 新缺卡回包之前和新卡恢复之后旧票只结清，邻槽和后继绑定完整，通知偏序稳定
// breakpoints: card/state/card_status_protocol.cpp#SimCardStatusProtocol::NotifySimSlotsMapping | card/state/card_status_protocol.cpp#SimCardStatusProtocol::CompleteStatusRead
// coverage_boundary: LD-04 的 Target 专项，Legacy 早到旧就绪另行刻画
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP21T02, MappingAloneRetiresHeldReady)
{
    for (const auto *replacement : {ORIGINAL, "different-card"}) {
        MappingTestDriver driver;
        ASSERT_TRUE(driver.Insert(0, 1, NEIGHBOR));
        ASSERT_TRUE(driver.Insert(1, 1, ORIGINAL));
        driver.Observe(0, Raw::Pin, NEIGHBOR);
        driver.Observe(1, Raw::Ready, ORIGINAL);
        const auto neighbor = driver.simTopology_.FindBinding({0});
        const auto original = driver.simSessions_.PhysicalSource({1});
        ASSERT_TRUE(original);
        const auto early = driver.Hold(1);
        const auto late = driver.Hold(1);
        const auto mapped = driver.Map(1);
        ASSERT_TRUE(mapped && mapped->simCleanupSequence_);
        EXPECT_EQ(mapped->simEvents_, (std::vector<Event> {Event::TYPE_CHANGED, Event::BROADCAST,
            Event::RESET_LOADED, Event::STATE_CHANGED, Event::REGISTRY}));
        EXPECT_FALSE(driver.simRuntime_.StillCurrent(*original));
        EXPECT_FALSE(driver.simTopology_.FindBinding({1}));

        // No intervening device reply. The software transition alone must retire the old READY.
        const SimCardStatusReply old {Raw::Ready, Kind::Usim, ORIGINAL};
        const auto retired = driver.simProtocol_.CompleteStatusRead(early, old);
        EXPECT_FALSE(retired.simObservation_);
        EXPECT_TRUE(retired.simEvents_.empty());
        EXPECT_TRUE(driver.simProtocol_.CompleteStatusRead(early, old).simEvents_.empty());
        EXPECT_EQ(driver.simProtocol_.PendingReads(), 1u);
        EXPECT_EQ(driver.simRuntime_.ReadPhysicalState({1}), SimPublicCardState::Absent);
        EXPECT_TRUE(driver.Observe(1, Raw::Ready, ORIGINAL).simEvents_.empty());
        EXPECT_FALSE(driver.Insert(1, 1, ORIGINAL));

        ASSERT_TRUE(driver.Insert(1, 2, replacement));
        const auto current = driver.simTopology_.FindBinding({1});
        ASSERT_TRUE(current);
        EXPECT_FALSE(driver.Cleanup(1, *mapped->simCleanupSequence_));
        EXPECT_TRUE(driver.simTable_.simPatches_.empty());
        const auto fresh = driver.Observe(1, Raw::Ready, replacement);
        EXPECT_EQ(fresh.simPublishedIccid_, replacement);
        EXPECT_EQ(fresh.simEvents_, (std::vector<Event> {Event::TYPE_CHANGED, Event::READY,
            Event::BROADCAST, Event::STATE_CHANGED, Event::ICCID_LOADED, Event::REGISTRY}));
        EXPECT_TRUE(driver.simProtocol_.CompleteStatusRead(late, old).simEvents_.empty());
        EXPECT_EQ(driver.simProtocol_.PendingReads(), 0u);
        EXPECT_EQ(driver.simRuntime_.ReadPhysicalState({1}), SimPublicCardState::Ready);
        EXPECT_EQ(driver.simRuntime_.ReadPhysicalState({0}), SimPublicCardState::Locked);
        EXPECT_EQ(driver.simTopology_.FindBinding({0}), neighbor);
        EXPECT_EQ(driver.simTopology_.FindBinding({1}), current);
        EXPECT_TRUE(driver.Observe(1, Raw::Ready, replacement).simEvents_.empty());
    }
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP21T02.FailedMappingAndFilteredRepliesKeepOriginalAuthority
// business: 映射后置失败、过滤和关闭时的在途责任
// preconditions: 当前卡已就绪，旧请求先发，后续输入含失败与异身份回包
// level: service_integration
// entry_type: direct_service
// production_entry: SimCardStatusProtocol::CompleteStatusRead
// production_source: card/state/card_status_protocol.cpp
// call_chain: SimCardStatusProtocol::CompleteStatusRead → SimSessionRegistry::ReadPhysicalCard ⇢ SimCardStatusProtocol::Stop
// test_doubles: FaultInjectingMappingTable → SimAccountStore
// assertions: 失败保留原标志，过滤不推进序号，重复状态无多发，关闭后原票恰好结清
// breakpoints: card/state/card_status_protocol.cpp#SimCardStatusProtocol::CompleteStatusRead
// coverage_boundary: 测试串行 Card 观察域中的回执，不含真实设备排空
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP21T02, FailedMappingAndFilteredRepliesKeepOriginalAuthority)
{
    MappingTestDriver driver;
    EXPECT_FALSE(driver.Map(-1));
    EXPECT_FALSE(driver.Map(1));
    ASSERT_TRUE(driver.Insert(1, 1, ORIGINAL));
    driver.Observe(1, Raw::Ready, ORIGINAL);
    const auto session = driver.simSessions_.PhysicalSource({1});
    const auto binding = driver.simTopology_.FindBinding({1});
    const auto held = driver.Hold(1);
    const auto failed = driver.simProtocol_.NotifySimSlotsMapping({1}, {});
    ASSERT_TRUE(failed);
    EXPECT_FALSE(failed->simCleanupSequence_);
    EXPECT_TRUE(failed->simEvents_.empty());
    EXPECT_EQ(driver.simProtocol_.MappingSource({1}), session);
    EXPECT_EQ(driver.simRuntime_.ReadPhysicalState({1}), SimPublicCardState::Ready);
    EXPECT_EQ(driver.simTopology_.FindBinding({1}), binding);

    const SimCardStatusReply absent {Raw::Absent, Kind::Unknown, {}};
    EXPECT_TRUE(driver.simProtocol_.CompleteStatusRead(driver.Hold(1), absent, ORIGINAL).simEvents_.empty());
    EXPECT_TRUE(driver.simProtocol_.CompleteStatusRead(driver.Hold(1), std::nullopt).simEvents_.empty());
    const SimCardStatusReply unknown {Raw::Unknown, Kind::Usim, ORIGINAL};
    EXPECT_EQ(driver.simProtocol_.CompleteStatusRead(held, unknown).simEvents_,
        (std::vector<Event> {Event::BROADCAST, Event::STATE_CHANGED, Event::ICCID_LOADED, Event::REGISTRY}));
    EXPECT_EQ(driver.simRuntime_.ReadPhysicalState({1}), SimPublicCardState::Unknown);
    EXPECT_EQ(driver.simTopology_.FindBinding({1}), binding);
    const auto older = driver.Hold(1);
    driver.Observe(1, Raw::Ready, ORIGINAL);
    EXPECT_TRUE(driver.simProtocol_.CompleteStatusRead(older, absent).simEvents_.empty());
    const auto awaiting = driver.Hold(1);
    auto foreign = awaiting;
    ++foreign.simEpoch_[0];
    EXPECT_TRUE(driver.simProtocol_.CompleteStatusRead(foreign, absent).simEvents_.empty());
    EXPECT_EQ(driver.simProtocol_.PendingReads(), 1u);
    driver.simProtocol_.Stop();
    EXPECT_FALSE(driver.Map(1));
    EXPECT_FALSE(driver.simProtocol_.BeginStatusRead({1}, [&driver](SimSlotId slot) {
        return driver.simRuntime_.PrepareStatusRead(slot);
    }));
    EXPECT_TRUE(driver.simProtocol_.CompleteStatusRead(awaiting, absent).simEvents_.empty());
    EXPECT_EQ(driver.simProtocol_.PendingReads(), 0u);
    EXPECT_EQ(driver.simRuntime_.ReadPhysicalState({1}), SimPublicCardState::Ready);
    EXPECT_EQ(driver.simTopology_.FindBinding({1}), binding);
}
} // namespace OHOS::Telephony::MultiSim::Test
