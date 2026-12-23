// SPDX-License-Identifier: Apache-2.0
#include "i_core_service.h"
#include "i_sim_manager.h"

#if defined(OHOS_TELEPHONY_MULTISIM_FOUNDATION_SIM_IDENTITY_H) || \
    defined(OHOS_TELEPHONY_MULTISIM_FOUNDATION_REQUEST_REF_H)
#error Public telephony headers must not expose internal MultiSIM identity headers.
#endif

#include <gtest/gtest.h>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <type_traits>

#include "../../shared/identity_slot_compatibility_scenario.h"
#include "../account/discovery/topology_test_ports.h"
#include "account/legacy_entry.h"
#include "card/runtime/card_observation_runtime.h"
#include "infrastructure/assembly/slot_catalog.h"
#include "infrastructure/compatibility/api/real_sim_count_query.h"
#include "infrastructure/request/request_ref.h"
#include "infrastructure/sim_identity.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
template<typename Interface>
using SignedIdentityQuery = int32_t (Interface::*)(int32_t);

static_assert(std::is_same_v<decltype(&ICoreService::GetSlotId), SignedIdentityQuery<ICoreService>>);
static_assert(std::is_same_v<decltype(&ICoreService::GetSimId), SignedIdentityQuery<ICoreService>>);
static_assert(std::is_same_v<decltype(&ISimManager::GetSlotId), SignedIdentityQuery<ISimManager>>);
static_assert(std::is_same_v<decltype(&ISimManager::GetSimId), SignedIdentityQuery<ISimManager>>);
static_assert(std::is_same_v<decltype(IccAccountInfo::simId), int32_t>);
static_assert(std::is_same_v<decltype(IccAccountInfo::slotIndex), int32_t>);
static_assert(!std::is_convertible_v<SimSessionRef, int32_t> && !std::is_convertible_v<SimBindingRef, int32_t> &&
    !std::is_convertible_v<SimRequestId, int32_t>);
static_assert(!std::is_convertible_v<SimSlotId, SimSubscriptionId>);

constexpr SimRuntimeEpoch IDENTITY_TEST_EPOCH {5, 9};
constexpr int32_t CONFIGURED_HOST_SLOTS = 2;

/** @brief Supplies the same two-slot Host count to the caller projection on each placement. */
class StubIdentityRealCountHostPort final : public SimRealCountHostPort {
public:
    /** @return Raw count supplied by the Host configuration for this scenario. */
    int32_t ReadLegacyRealSimCount() override { return CONFIGURED_HOST_SLOTS; }
};

/** @brief Delivers settled physical placements to real Card and Account services backed by a Provider fake. */
class IdentitySlotTestDriver final {
public:
    /** @brief Seeds two Provider identities and assembles both Card endpoints before the first report. */
    IdentitySlotTestDriver()
    {
        auto &store = simFixture_.simAccountStore_;
        store.simPersistRows_ = true;
        store.simRows_.emplace(SimGuard::FIRST_SPARSE_ICCID, SimAccountStorageRow {
            {SimGuard::FIRST_SPARSE_ID}, SimGuard::FIRST_SPARSE_ICCID, std::nullopt, {}, {}, true, {}, {}});
        store.simRows_.emplace(SimGuard::SECOND_SPARSE_ICCID, SimAccountStorageRow {
            {SimGuard::SECOND_SPARSE_ID}, SimGuard::SECOND_SPARSE_ICCID, std::nullopt, {}, {}, false, {}, {}});
        store.simProduceStore_ = [](const SimAccountDiscoveryWritePlan &plan) {
            return plan.simExistingSubscription_ ? Stored(*plan.simExistingSubscription_) :
                SimAccountDiscoveryStoreResult {};
        };
        EXPECT_TRUE(simFixture_.simTopology_.AcceptSlotAssembly({0}, true));
    }

    /**
     * @brief Delivers withdrawals before adding replacements, preserving the unchanged card's session.
     * @param[in] placement Slot of each card, or a negative slot for an absent card.
     * @return True when each delivery settles and every inserted card has a binding.
     */
    bool Place(const SimGuard::IdentitySlotTestScenario &placement)
    {
        const std::array<int32_t, 2> next {placement.simSlotForSeven_, placement.simSlotForOneOhOne_};
        for (std::size_t index = 0; index < next.size(); ++index) {
            if (simSlots_[index] >= 0 && simSlots_[index] != next[index] && !Remove(simSlots_[index])) {
                return false;
            }
        }
        for (std::size_t index = 0; index < next.size(); ++index) {
            if (next[index] >= 0 && simSlots_[index] != next[index] && !Insert(next[index], index == 0)) {
                return false;
            }
        }
        simSlots_ = next;
        return true;
    }

    /** @return Query borrowing Card and Account facts for the lifetime of this driver. */
    const SimLegacyAccountQuery &Query() const { return simQuery_; }

    /** @return Account topology owned by this driver, for checking retained Provider projections. */
    const SimTopologyService &Topology() const { return simFixture_.simTopology_; }

private:
    /**
     * @brief Attaches a verified application and applies the Provider's activation projection.
     * @param[in] slot Legal physical slot for the report.
     * @param[in] firstCard Selects the active Provider account 7 or the inactive Provider account 101.
     * @return True when Card and Account accepted the identity and its activation state.
     */
    bool Insert(int32_t slot, bool firstCard)
    {
        const SimSlotId position {slot};
        const SimSubscriptionId identity {firstCard ? SimGuard::FIRST_SPARSE_ID : SimGuard::SECOND_SPARSE_ID};
        const auto *iccid = firstCard ? SimGuard::FIRST_SPARSE_ICCID : SimGuard::SECOND_SPARSE_ICCID;
        if (!simCard_.ObserveVerifiedCard({position, "USIM"}, ++simGeneration_, iccid)) {
            return false;
        }
        // Deliver the physical report while the verified application is current.
        const auto deliver = simCard_.PrepareStatusRead(position);
        if (!deliver) {
            return false;
        }
        deliver(SimPhysicalIccStatus::Pin, SimPhysicalCardType::Usim);
        auto &topology = simFixture_.simTopology_;
        const auto bound = topology.FindBinding(position);
        const auto account = topology.ReadAccount(identity, SimAccountReadView::Current);
        if (!bound || !(bound->simSubscription_ == identity) || !account) {
            return false;
        }
        return topology.AcceptActivationProjection(identity, SimAccountReadView::Current,
            account->simFields_.simActive_, firstCard) == SimAccountAcceptance::Accepted;
    }

    /**
     * @brief Delivers physical removal to end the original Card session and withdraw its Account binding.
     * @param[in] slot Previously occupied physical slot.
     * @return True when the old binding is gone.
     */
    bool Remove(int32_t slot)
    {
        const SimSlotId position {slot};
        const auto deliver = simCard_.PrepareStatusRead(position);
        if (!deliver) {
            return false;
        }
        deliver(SimPhysicalIccStatus::Absent, SimPhysicalCardType::Unknown);
        return !simFixture_.simTopology_.FindBinding(position);
    }

    TopologyDiscoveryTestFixture simFixture_;
    SimSessionRegistry simSessions_ {IDENTITY_TEST_EPOCH};
    SimCardObservationRuntime simCard_ {simFixture_.simCatalog_, simSessions_, simFixture_.simTopology_,
        IDENTITY_TEST_EPOCH};
    SimLegacyAccountQuery simQuery_ {simFixture_.simTopology_, simFixture_.simCatalog_, [this](SimSlotId slot) {
        const auto state = simCard_.ReadPhysicalState(slot);
        return state && *state != SimPublicCardState::Absent;
    }};
    std::array<int32_t, 2> simSlots_ {-1, -1};
    uint64_t simGeneration_ {0};
};

/** @brief Compares the supported identity queries at the same settled placements as Legacy. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP66T01.PreservesCharacterizedBehavior
// business: Signed identity queries across activation, withdrawal, and cross-slot rebinding
// preconditions: Two real Card sessions and the Provider's existing sparse account identities
// level: component_integration
// entry_type: direct_component
// production_entry: SimLegacyAccountQuery::GetSlotId
// production_source: account/topology_service.cpp
// call_chain: SimLegacyAccountQuery::GetSlotId → SimTopologyService::FindBinding → SimTopologyService::ReadAccount
// test_doubles: FakeDiscoveryAccountStore and configured Host count port
// assertions: Fixed Legacy slot and identity results include inactive 101, invalid slots, and moving account 7
// breakpoints: account/topology_service.cpp#SimLegacyAccountQuery::GetSlotId
// coverage_boundary: Host component with settled physical reports and no vendor EXT
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP66T01, PreservesCharacterizedBehavior)
{
    IdentitySlotTestDriver driver;
    StubIdentityRealCountHostPort source;
    SimRealCountQuery count(source);
    const auto &query = driver.Query();
    SimGuard::ExerciseIdentitySlotCompatibility(SimGuard::BehaviorSide::Target,
        [&](const auto &placement) { return driver.Place(placement); },
        [&](int32_t identity) { return query.GetSlotId(identity); },
        [&](int32_t slot) { return query.GetSimId({slot}); }, [&] { return count.ReadForCaller(false); });
}

/** @brief Verifies the Manager slot accepted above the configured capacity. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP66T01.ConfiguredSlots
// business: Configured capacity versus exact slot membership
// preconditions: The Host advertises capacity two and three legal Manager slot values
// level: component_integration
// entry_type: direct_component
// production_entry: SimSlotCatalog::Find
// production_source: infrastructure/assembly/slot_catalog.cpp
// call_chain: SimSlotCatalog::Find
// test_doubles: Host slot descriptors and capacity snapshot
// assertions: Slot two remains legal at capacity two, while negative and unconfigured slots are rejected
// breakpoints: infrastructure/assembly/slot_catalog.cpp#SimSlotCatalog::Find
// coverage_boundary: The Host fixture has no distributed communication or vendor slot override
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP66T01, ConfiguredSlots)
{
    const SimSlotCatalog catalog({
        {{0}, SimEndpointKind::Physical, 0, {}, SimVisibilityClass::Ordinary, false},
        {{1}, SimEndpointKind::Physical, 1, {}, SimVisibilityClass::Ordinary, false},
        {{2}, SimEndpointKind::Virtual, {}, {}, SimVisibilityClass::Internal, false},
    }, {CONFIGURED_HOST_SLOTS, {}, 3, {}, {}});
    ASSERT_TRUE(catalog.Capacities().simConfigured_.has_value());
    SimGuard::ExerciseConfiguredSlotCompatibility(SimGuard::BehaviorSide::Target,
        [&] { return *catalog.Capacities().simConfigured_; },
        [&](int32_t slot) { return catalog.Find({slot}) != nullptr; });
}

/** @brief Rejects a withdrawn account even while its loaded projection remains readable. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP66T01.TargetResolutionRequiresCurrentBinding
// business: Internal resolution is tied to the current Card binding
// preconditions: Physical withdrawal clears the binding while the loaded account projection can survive
// level: component_integration
// entry_type: direct_component
// production_entry: SimLegacyAccountQuery::GetTargetSimId
// production_source: account/topology_service.cpp
// call_chain: SimLegacyAccountQuery::GetTargetSimId → SimTopologyService::FindBinding
// test_doubles: FakeDiscoveryAccountStore
// assertions: Inactive bound ID resolves, negative and unbound slots return an invalid result with zero output
// breakpoints: account/topology_service.cpp#SimLegacyAccountQuery::GetTargetSimId
// coverage_boundary: The Target contract rejects residual Provider rows after a physical card is gone
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP66T01, TargetResolutionRequiresCurrentBinding)
{
    IdentitySlotTestDriver driver;
    const auto &query = driver.Query();
    ASSERT_TRUE(driver.Place(SimGuard::g_simIdentityPlacements[0]));
    const auto inactive = query.GetTargetSimId({1});
    EXPECT_TRUE(inactive.simValid_);
    EXPECT_EQ(inactive.simSimId_, SimGuard::SECOND_SPARSE_ID);
    for (const int32_t slot : {-1, 99}) {
        const auto rejected = query.GetTargetSimId({slot});
        EXPECT_FALSE(rejected.simValid_);
        EXPECT_EQ(rejected.simSimId_, 0);
    }
    ASSERT_TRUE(driver.Place(SimGuard::g_simIdentityPlacements[1]));
    ASSERT_TRUE(driver.Topology().ReadAccount({SimGuard::FIRST_SPARSE_ID}, SimAccountReadView::Current));
    const auto removed = query.GetTargetSimId({0});
    EXPECT_FALSE(removed.simValid_);
    EXPECT_EQ(removed.simSimId_, 0);
    EXPECT_EQ(query.GetSlotId(SimGuard::FIRST_SPARSE_ID), -1);
}

/** @brief Verifies that generations, revisions, and owners contribute to internal identity equality. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP66T01.PureIdentityPreservesKeysAndRevisions
// business: Signed legacy keys and independent request, session, and binding identities
// preconditions: Host declaration checks for the Manager, Core service, and account payload
// level: test_infrastructure
// entry_type: not_applicable
// production_entry: N/A
// production_source: N/A
// call_chain: N/A
// test_doubles: None
// assertions: Signed public declarations and independent identity revisions in pure values
// breakpoints: N/A
// coverage_boundary: Host source declarations and value semantics only
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP66T01, PureIdentityPreservesKeysAndRevisions)
{
    const SimSlotId negative {-1};
    const SimSubscriptionId sparse {101};
    EXPECT_EQ(negative.simLegacySlotId_, -1);
    EXPECT_EQ(sparse.simLegacySimId_, 101);
    EXPECT_TRUE((SimSubscriptionId {7}) < sparse);
    const SimCardApplicationTarget application {{1}, "USIM"};
    const SimSessionRef original {IDENTITY_TEST_EPOCH, application, 1};
    EXPECT_FALSE(original == (SimSessionRef {IDENTITY_TEST_EPOCH, application, 2}));
    const SimBindingRef first {sparse, {1}, 1};
    EXPECT_FALSE(first == (SimBindingRef {sparse, {1}, 2}));
    const SimRequestId request {7, IDENTITY_TEST_EPOCH, SimRequestOwner::Activation};
    EXPECT_FALSE(request == (SimRequestId {7, IDENTITY_TEST_EPOCH, SimRequestOwner::ShowNumber}));
}
} // namespace
} // namespace OHOS::Telephony::MultiSim::Test
