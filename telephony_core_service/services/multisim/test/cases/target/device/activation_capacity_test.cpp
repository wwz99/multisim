/*
 * Copyright (c) 2026 multisim contributors.
 * Licensed under the Apache License, Version 2.0.
 */
// Device activation capacity: host capability, catalog membership and the shared barrier decide every admission.
// The cases drive SimActivationCapacityAdmission and SimResourceBarrier directly; no test double decides capacity.
#include <atomic>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#include <gtest/gtest.h>
#include "device/resource/activation_capacity_admission.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
constexpr SimRuntimeEpoch CAPACITY_TEST_EPOCH {11, 3};
constexpr uint64_t PORT_ROUTE_REVISION = 7;
const std::string EUICC_DOMAIN = "euicc-a";

/** @brief One catalog endpoint used by a capacity scenario. */
struct CapacityEndpointTestRecord {
    int32_t simSlot_;
    SimEndpointKind simKind_;
};

/**
 * @brief Builds an immutable catalog whose configured measure is chosen independently of its endpoints.
 * @param[in] endpoints Sparse endpoints and their kinds, in catalog order.
 * @param[in] configured Value stored as the Legacy configured measure; it must not influence admission.
 * @return Catalog shared with the admission under test.
 */
std::shared_ptr<SimSlotCatalog> MakeCapacityCatalog(const std::vector<CapacityEndpointTestRecord> &endpoints,
    uint32_t configured)
{
    std::vector<SimSlotDescriptor> descriptors;
    for (const auto &endpoint : endpoints) {
        descriptors.push_back({{endpoint.simSlot_}, endpoint.simKind_, endpoint.simSlot_,
            SimRadioDomainId {"modem-" + std::to_string(endpoint.simSlot_ % 2)}, SimVisibilityClass::Ordinary, false});
    }
    const auto count = static_cast<uint32_t>(endpoints.size());
    return std::make_shared<SimSlotCatalog>(std::move(descriptors),
        SimLegacyCapacityMeasures {configured, count, count, count, 2});
}

/**
 * @brief Builds a host activation capability one declaration at a time.
 *
 * The builder only records declarations; validation and every count stay in production code.
 */
struct ActivationCapabilityTestDataBuilder {
    SimActivationCapability simCapability_ {{}, {}, {}};

    /**
     * @brief Declares a counted pool.
     * @param[in] name Pool identity.
     * @param[in] kind Device limit the pool models.
     * @param[in] units Simultaneous activations the pool admits.
     * @return This builder.
     */
    ActivationCapabilityTestDataBuilder &Pool(const std::string &name, SimActivationPoolKind kind, uint32_t units)
    {
        simCapability_.simPools_.push_back({{name}, kind, units});
        return *this;
    }
    /**
     * @brief Declares that an endpoint may be activated without a Port route and the pools it consumes.
     * @param[in] slot Catalog endpoint.
     * @param[in] pools Pool names consumed by every activation on the endpoint.
     * @return This builder.
     */
    ActivationCapabilityTestDataBuilder &Endpoint(int32_t slot, const std::vector<std::string> &pools)
    {
        simCapability_.simEndpoints_.push_back({{slot}, Keys(pools), false});
        return *this;
    }
    /**
     * @brief Declares an endpoint whose every activation goes through a declared Port.
     * @param[in] slot Catalog endpoint.
     * @param[in] pools Pool names consumed in addition to the Port pools.
     * @return This builder.
     */
    ActivationCapabilityTestDataBuilder &PortEndpoint(int32_t slot, const std::vector<std::string> &pools)
    {
        simCapability_.simEndpoints_.push_back({{slot}, Keys(pools), true});
        return *this;
    }
    /**
     * @brief Declares one verified eUICC Port of EUICC_DOMAIN.
     * @param[in] index Port index.
     * @param[in] slots Endpoints the Port may serve.
     * @param[in] pools Pool names consumed in addition to the endpoint pools.
     * @return This builder.
     */
    ActivationCapabilityTestDataBuilder &Port(int32_t index, const std::vector<int32_t> &slots,
        const std::vector<std::string> &pools)
    {
        std::vector<SimSlotId> endpoints;
        for (const auto slot : slots) {
            endpoints.push_back({slot});
        }
        simCapability_.simPorts_.push_back({EUICC_DOMAIN, index, PORT_ROUTE_REVISION, endpoints, Keys(pools)});
        return *this;
    }
    /** @return The declared capability. */
    SimActivationCapability Build() const { return simCapability_; }

    /**
     * @brief Converts pool names to keys.
     * @param[in] pools Pool names.
     * @return Pool keys in the same order.
     */
    static std::vector<SimCapacityPoolKey> Keys(const std::vector<std::string> &pools)
    {
        std::vector<SimCapacityPoolKey> keys;
        for (const auto &pool : pools) {
            keys.push_back({pool});
        }
        return keys;
    }
};

/**
 * @brief Names a candidate without a Port route, such as a removable card.
 * @param[in] slot Catalog endpoint.
 * @return Candidate without a Port route.
 */
SimActivationCandidate PhysicalCandidate(int32_t slot)
{
    return {{slot}, std::nullopt};
}

/**
 * @brief Names a candidate that activates through one eUICC Port route.
 * @param[in] slot Catalog endpoint.
 * @param[in] port Port index in EUICC_DOMAIN.
 * @param[in] revision Route revision; PORT_ROUTE_REVISION matches the declared Ports.
 * @return Candidate carrying a verified Port route.
 */
SimActivationCandidate EuiccCandidate(int32_t slot, int32_t port, uint64_t revision = PORT_ROUTE_REVISION)
{
    return {{slot}, SimVerifiedPortRoute {EUICC_DOMAIN, port, revision}};
}

/**
 * @brief Owns one production barrier and admission for a catalog and capability.
 *
 * The fixture registers the capability and, when requested, accepts startup
 * occupancy through the same production calls the module assembly uses.
 */
struct ActivationCapacityTestFixture {
    std::shared_ptr<SimSlotCatalog> simCatalog_;
    SimResourceBarrier simBarrier_ {CAPACITY_TEST_EPOCH};
    SimActivationCapacityAdmission simAdmission_;
    bool simCapabilityRegistered_ {false};
    std::atomic<uint64_t> simNextRequest_ {1};

    /**
     * @brief Assembles the admission and optionally opens it with startup occupancy.
     * @param[in] catalog Endpoint catalog.
     * @param[in] capability Host capability, or no value for unknown capability.
     * @param[in] startupActive Active candidates at startup; no value leaves occupancy unknown.
     */
    ActivationCapacityTestFixture(std::shared_ptr<SimSlotCatalog> catalog,
        std::optional<SimActivationCapability> capability,
        std::optional<std::vector<SimActivationCandidate>> startupActive = std::vector<SimActivationCandidate> {})
        : simCatalog_(std::move(catalog)), simAdmission_(simBarrier_, *simCatalog_, std::move(capability))
    {
        simCapabilityRegistered_ = simAdmission_.RegisterCapability();
        if (simCapabilityRegistered_ && startupActive) {
            EXPECT_TRUE(simAdmission_.AcceptInitialOccupancy({CAPACITY_TEST_EPOCH, true, *startupActive}));
        }
    }
    /** @return A new original activation step in the fixture epoch. */
    SimStepRef NextStep() { return {{simNextRequest_++, CAPACITY_TEST_EPOCH, SimRequestOwner::Activation}, 1, 1}; }
    /**
     * @brief Admits, sends and confirms one activation.
     * @param[in] candidate Candidate to activate.
     * @return The admission decision; on ADMITTED the endpoint now holds its pools.
     */
    SimActivationAdmissionDecision ActivateAndConfirm(const SimActivationCandidate &candidate)
    {
        const auto step = NextStep();
        auto decision = simAdmission_.Admit(candidate, step);
        if (decision.simLease_) {
            EXPECT_TRUE(simBarrier_.MarkCapacitySent(*decision.simLease_));
            EXPECT_EQ(simBarrier_.SettleCapacity(*decision.simLease_,
                {step, SimEffectKnowledge::ConfirmedApplied, true}), SimCapacitySettlement::HELD);
        }
        return decision;
    }
    /**
     * @brief Reads one pool or fails the test when it is unknown.
     * @param[in] pool Pool name.
     * @return Usage snapshot.
     */
    SimCapacityUsage Usage(const std::string &pool) const
    {
        const auto usage = simBarrier_.ReadCapacity({pool});
        EXPECT_TRUE(usage) << pool;
        return usage.value_or(SimCapacityUsage {0, 0, 0, 0, false});
    }
};

/** @brief One activation attempt and the decision production must reach. */
struct CapacityAttemptTestRecord {
    SimActivationCandidate simCandidate_;
    SimActivationAdmissionReason simExpected_;
    std::string simLimitingPool_;
};

/** @brief One row of the parameterized capability table. */
struct ActivationCapacityTestScenario {
    std::string simName_;
    std::vector<CapacityEndpointTestRecord> simEndpoints_;
    uint32_t simConfigured_;
    std::optional<SimActivationCapability> simCapability_;
    std::vector<CapacityAttemptTestRecord> simAttempts_;
};

constexpr auto ADMITTED = SimActivationAdmissionReason::ADMITTED;
constexpr auto EXHAUSTED = SimActivationAdmissionReason::CAPACITY_EXHAUSTED;
constexpr auto PHYSICAL = SimEndpointKind::Physical;
constexpr auto EUICC = SimEndpointKind::EuiccCapable;
constexpr auto ACTIVE_SUBSCRIPTIONS = SimActivationPoolKind::ACTIVE_SUBSCRIPTIONS;
constexpr auto EUICC_PORT = SimActivationPoolKind::EUICC_PORT;

/**
 * @brief Declares pSIM and eSIM endpoints that share one active-subscription pool and one Port per eSIM endpoint.
 * @param[in] physical Physical endpoint slots.
 * @param[in] euicc eUICC-capable endpoint slots; Port i serves the i-th one.
 * @param[in] units Units of the shared active-subscription pool.
 * @return Capability for the layout.
 */
SimActivationCapability SharedLimitCapability(const std::vector<int32_t> &physical, const std::vector<int32_t> &euicc,
    uint32_t units)
{
    ActivationCapabilityTestDataBuilder builder;
    builder.Pool("active", ACTIVE_SUBSCRIPTIONS, units);
    for (const auto slot : physical) {
        builder.Endpoint(slot, {"active"});
    }
    for (size_t index = 0; index < euicc.size(); ++index) {
        const auto port = "port-" + std::to_string(index);
        builder.Pool(port, EUICC_PORT, 1).PortEndpoint(euicc[index], {"active"});
        builder.Port(static_cast<int32_t>(index), {euicc[index]}, {port});
    }
    return builder.Build();
}

/**
 * @brief Expects each candidate in order to reach the same decision.
 * @param[in] candidates Candidates attempted in order.
 * @param[in] expected Decision for every candidate.
 * @param[in] pool Limiting pool expected for every candidate.
 * @return Attempts for a scenario row.
 */
std::vector<CapacityAttemptTestRecord> Expect(const std::vector<SimActivationCandidate> &candidates,
    SimActivationAdmissionReason expected, const std::string &pool = {})
{
    std::vector<CapacityAttemptTestRecord> attempts;
    for (const auto &candidate : candidates) {
        attempts.push_back({candidate, expected, pool});
    }
    return attempts;
}

/**
 * @brief Concatenates attempt lists.
 * @param[in] lists Attempt lists in execution order.
 * @return One ordered attempt list.
 */
std::vector<CapacityAttemptTestRecord> Then(std::initializer_list<std::vector<CapacityAttemptTestRecord>> lists)
{
    std::vector<CapacityAttemptTestRecord> attempts;
    for (const auto &list : lists) {
        attempts.insert(attempts.end(), list.begin(), list.end());
    }
    return attempts;
}

/** @return The acceptance table: capacity, combinations, Port routes and unknown capability. */
std::vector<ActivationCapacityTestScenario> ActivationCapacityScenarios()
{
    const std::vector<CapacityEndpointTestRecord> twoPhysicalTwoEuicc {{0, PHYSICAL}, {1, PHYSICAL}, {2, EUICC},
        {3, EUICC}};
    const std::vector<CapacityEndpointTestRecord> twoPhysicalThreeEuicc {{0, PHYSICAL}, {1, PHYSICAL}, {2, EUICC},
        {3, EUICC}, {4, EUICC}};
    const std::vector<SimActivationCandidate> fourCards {PhysicalCandidate(0), PhysicalCandidate(1),
        EuiccCandidate(2, 0), EuiccCandidate(3, 1)};
    const std::vector<SimActivationCandidate> fiveCards {PhysicalCandidate(0), PhysicalCandidate(1),
        EuiccCandidate(2, 0), EuiccCandidate(3, 1), EuiccCandidate(4, 2)};
    std::vector<ActivationCapacityTestScenario> scenarios {
        {"TwoPhysicalTwoEuiccLimitThree", twoPhysicalTwoEuicc, 4, SharedLimitCapability({0, 1}, {2, 3}, 3),
            Then({Expect({fourCards[0], fourCards[1], fourCards[2]}, ADMITTED),
                Expect({fourCards[3]}, EXHAUSTED, "active")})},
        {"TwoPhysicalTwoEuiccLimitFour", twoPhysicalTwoEuicc, 4, SharedLimitCapability({0, 1}, {2, 3}, 4),
            Expect(fourCards, ADMITTED)},
    };
    for (const uint32_t units : {3u, 4u, 5u}) {
        const std::vector<SimActivationCandidate> admitted(fiveCards.begin(), fiveCards.begin() + units);
        const std::vector<SimActivationCandidate> refused(fiveCards.begin() + units, fiveCards.end());
        scenarios.push_back({"TwoPhysicalThreeEuiccLimit" + std::to_string(units), twoPhysicalThreeEuicc, 5,
            SharedLimitCapability({0, 1}, {2, 3, 4}, units),
            Then({Expect(admitted, ADMITTED), Expect(refused, EXHAUSTED, "active")})});
    }
    // One eUICC exposes two Ports for three eUICC endpoints, so a third enabled Profile has no free Port.
    scenarios.push_back({"ProfilesOutnumberPorts", {{0, PHYSICAL}, {2, EUICC}, {3, EUICC}, {4, EUICC}}, 4,
        ActivationCapabilityTestDataBuilder {}.Pool("active", ACTIVE_SUBSCRIPTIONS, 4).Pool("port-0", EUICC_PORT, 1)
            .Pool("port-1", EUICC_PORT, 1).PortEndpoint(2, {"active"}).PortEndpoint(3, {"active"})
            .PortEndpoint(4, {"active"}).Port(0, {2, 4}, {"port-0"}).Port(1, {3}, {"port-1"}).Build(),
        {{EuiccCandidate(2, 0), ADMITTED, ""}, {EuiccCandidate(3, 1), ADMITTED, ""},
         {EuiccCandidate(4, 0), EXHAUSTED, "port-0"},
         {EuiccCandidate(2, 1), SimActivationAdmissionReason::PORT_ROUTE_UNKNOWN, ""},
         {EuiccCandidate(2, 0), SimActivationAdmissionReason::ALREADY_ACTIVE, ""}}});
    // Both layouts allow three active subscriptions; they differ in how many may be eSIM.
    for (const uint32_t euiccUnits : {1u, 2u}) {
        auto capability = SharedLimitCapability({0, 1}, {2, 3}, 3);
        capability.simPools_.push_back({{"any-euicc"}, SimActivationPoolKind::PRODUCT_POLICY, euiccUnits});
        capability.simPorts_[0].simPools_.push_back({"any-euicc"});
        capability.simPorts_[1].simPools_.push_back({"any-euicc"});
        scenarios.push_back({"SameLimitAtMost" + std::to_string(euiccUnits) + "Euicc", twoPhysicalTwoEuicc, 4,
            capability,
            euiccUnits == 1 ? Then({Expect({fourCards[2]}, ADMITTED), Expect({fourCards[3]}, EXHAUSTED, "any-euicc"),
                Expect({fourCards[0], fourCards[1]}, ADMITTED)}) :
                Then({Expect({fourCards[2], fourCards[3], fourCards[0]}, ADMITTED),
                    Expect({fourCards[1]}, EXHAUSTED, "active")})});
    }
    // Physical endpoint 1 and eUICC Port 1 share one card interface, so they exclude each other.
    auto exclusive = SharedLimitCapability({0, 1}, {2, 3}, 4);
    exclusive.simPools_.push_back({{"shared-interface"}, SimActivationPoolKind::SHARED_INTERFACE, 1});
    exclusive.simEndpoints_[1].simPools_.push_back({"shared-interface"});
    exclusive.simPorts_[1].simPools_.push_back({"shared-interface"});
    scenarios.push_back({"MutuallyExclusiveInterface", twoPhysicalTwoEuicc, 4, exclusive,
        Then({Expect({fourCards[1]}, ADMITTED), Expect({fourCards[3]}, EXHAUSTED, "shared-interface"),
            Expect({fourCards[0], fourCards[2]}, ADMITTED)})});
    // The Legacy configured measure says two, the capability says four: only the capability limits admission.
    scenarios.push_back({"ConfiguredMeasureIsNotTheLimit",
        {{0, PHYSICAL}, {1, PHYSICAL}, {3, PHYSICAL}, {7, PHYSICAL}}, 2,
        SharedLimitCapability({0, 1, 3, 7}, {}, 4),
        Expect({PhysicalCandidate(0), PhysicalCandidate(1), PhysicalCandidate(3), PhysicalCandidate(7)}, ADMITTED)});
    scenarios.push_back({"UnknownCapabilityAdmitsNothing", twoPhysicalTwoEuicc, 4, std::nullopt,
        Expect({fourCards[0], fourCards[2]}, SimActivationAdmissionReason::CAPABILITY_UNKNOWN)});
    scenarios.push_back({"UndeclaredEndpointsStayClosed",
        {{0, PHYSICAL}, {1, PHYSICAL}, {5, SimEndpointKind::Virtual}}, 3,
        SharedLimitCapability({0}, {}, 3),
        {{PhysicalCandidate(1), SimActivationAdmissionReason::ENDPOINT_NOT_ACTIVATABLE, ""},
         {PhysicalCandidate(5), SimActivationAdmissionReason::ENDPOINT_NOT_ACTIVATABLE, ""},
         {PhysicalCandidate(9), SimActivationAdmissionReason::ENDPOINT_UNKNOWN, ""},
         {PhysicalCandidate(0), ADMITTED, ""}}});
    scenarios.push_back({"PortRouteMustMatchTheDeclaration", twoPhysicalTwoEuicc, 4,
        SharedLimitCapability({0, 1}, {2, 3}, 4),
        {{PhysicalCandidate(2), SimActivationAdmissionReason::PORT_ROUTE_REQUIRED, ""},
         {{{0}, SimVerifiedPortRoute {EUICC_DOMAIN, 0, PORT_ROUTE_REVISION}},
             SimActivationAdmissionReason::PORT_ROUTE_UNEXPECTED, ""},
         {EuiccCandidate(2, 0, PORT_ROUTE_REVISION - 1), SimActivationAdmissionReason::PORT_ROUTE_STALE, ""},
         {EuiccCandidate(2, 5), SimActivationAdmissionReason::PORT_ROUTE_UNKNOWN, ""},
         {EuiccCandidate(2, 1), SimActivationAdmissionReason::PORT_ROUTE_UNKNOWN, ""},
         {EuiccCandidate(2, 0), ADMITTED, ""}}});
    // The capability, not the endpoint kind, says whether a route is needed: endpoints 2 and 3 may hold a
    // removable card or an eUICC Profile, endpoint 4 only Profiles, and all three share one Port.
    scenarios.push_back({"RouteRequirementComesFromTheCapability",
        {{0, PHYSICAL}, {2, EUICC}, {3, EUICC}, {4, EUICC}}, 4,
        ActivationCapabilityTestDataBuilder {}.Pool("active", ACTIVE_SUBSCRIPTIONS, 4).Pool("port-0", EUICC_PORT, 1)
            .Endpoint(2, {"active"}).Endpoint(3, {"active"}).PortEndpoint(4, {"active"})
            .Port(0, {2, 3, 4}, {"port-0"}).Build(),
        {{PhysicalCandidate(2), ADMITTED, ""},
         {PhysicalCandidate(4), SimActivationAdmissionReason::PORT_ROUTE_REQUIRED, ""},
         {EuiccCandidate(3, 0), ADMITTED, ""},
         {EuiccCandidate(4, 0), EXHAUSTED, "port-0"}}});
    return scenarios;
}

/** @brief Parameterized acceptance table for host-declared activation capability. */
class ActivationCapacityTableTestFixture : public ::testing::TestWithParam<ActivationCapacityTestScenario> {};
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: ActivationCapacityTableTestFixture.CapabilityDecidesEveryAdmission
// business: 设备激活能力与合法组合准入 / Capability Decides Every Admission
// preconditions: 表驱动的 pSIM/eSIM 端点目录、主机能力声明与逐次激活请求
// level: component_integration
// entry_type: direct_component
// production_entry: SimActivationCapacityAdmission::Admit
// production_source: device/resource/activation_capacity_admission.cpp
// call_chain: SimActivationCapacityAdmission::Admit → SimActivationCapacityAdmission::ResolveDemand → SimResourceBarrier::AcquireCapacity → SimResourceBarrier::CheckCapacity ⇢ 后续输入/回执：SimResourceBarrier::SettleCapacity
// test_doubles: 无；ActivationCapabilityTestDataBuilder 仅构造主机能力声明
// assertions: EXPECT_EQ(evaluation.simReason_, attempt.simExpected_) | EXPECT_EQ(decision.simReason_, attempt.simExpected_) | EXPECT_EQ(limitingPool, attempt.simLimitingPool_)
// breakpoints: device/resource/activation_capacity_admission.cpp#SimActivationCapacityAdmission::Admit | device/resource/activation_capacity_admission.cpp#SimActivationCapacityAdmission::ResolveDemand | device/resource/resource_barrier.cpp#SimResourceBarrier::AcquireCapacity
// coverage_boundary: P3.1 激活用例、真实 Modem/eUICC 能力上报和产品组合策略
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST_P(ActivationCapacityTableTestFixture, CapabilityDecidesEveryAdmission)
{
    const auto &scenario = GetParam();
    ActivationCapacityTestFixture fixture(MakeCapacityCatalog(scenario.simEndpoints_, scenario.simConfigured_),
        scenario.simCapability_);
    EXPECT_EQ(fixture.simCapabilityRegistered_, true);
    for (size_t index = 0; index < scenario.simAttempts_.size(); ++index) {
        const auto &attempt = scenario.simAttempts_[index];
        SCOPED_TRACE(scenario.simName_ + " attempt " + std::to_string(index));
        // The read-only evaluation must agree with the admission that follows and must reserve nothing.
        const auto evaluation = fixture.simAdmission_.Evaluate(attempt.simCandidate_);
        EXPECT_EQ(evaluation.simReason_, attempt.simExpected_);
        EXPECT_FALSE(evaluation.simLease_);
        EXPECT_FALSE(fixture.simAdmission_.HasUnsettledAdmissions());
        const auto decision = fixture.ActivateAndConfirm(attempt.simCandidate_);
        EXPECT_EQ(decision.simReason_, attempt.simExpected_);
        EXPECT_EQ(decision.simLease_.has_value(), attempt.simExpected_ == ADMITTED);
        const auto limitingPool = decision.simLimitingPool_ ? decision.simLimitingPool_->simPoolName_ : std::string {};
        EXPECT_EQ(limitingPool, attempt.simLimitingPool_);
    }
    EXPECT_FALSE(fixture.simAdmission_.HasUnsettledAdmissions());
}

INSTANTIATE_TEST_SUITE_P(ActivationCapacity, ActivationCapacityTableTestFixture,
    ::testing::ValuesIn(ActivationCapacityScenarios()),
    [](const ::testing::TestParamInfo<ActivationCapacityTestScenario> &info) { return info.param.simName_; });

// SIM_TEST_FLOW_BEGIN
// id: ActivationCapacity.ConcurrentRequestsForTheLastUnitAdmitExactlyOne
// business: 设备激活能力与合法组合准入 / Concurrent Requests For The Last Unit Admit Exactly One
// preconditions: 上限四、三个端点已确认激活，多线程同时申请最后一个单位
// level: component_integration
// entry_type: direct_component
// production_entry: SimActivationCapacityAdmission::Admit
// production_source: device/resource/activation_capacity_admission.cpp
// call_chain: SimActivationCapacityAdmission::Admit → SimResourceBarrier::AcquireCapacity
// test_doubles: 无；多个线程直接调用生产准入
// assertions: EXPECT_EQ(admitted.load(), 1u) | EXPECT_EQ(exhausted.load(), contenders - 1) | EXPECT_EQ(usage.simInFlight_, 1u)
// breakpoints: device/resource/activation_capacity_admission.cpp#SimActivationCapacityAdmission::Admit | device/resource/resource_barrier.cpp#SimResourceBarrier::AcquireCapacity
// coverage_boundary: 跨进程互斥及真实 Modem 准入
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(ActivationCapacity, ConcurrentRequestsForTheLastUnitAdmitExactlyOne)
{
    constexpr size_t rounds = 200;
    const std::vector<int32_t> contenderSlots {3, 4, 5, 6, 8, 9, 11};
    for (size_t round = 0; round < rounds; ++round) {
        std::vector<CapacityEndpointTestRecord> endpoints {{0, PHYSICAL}, {1, PHYSICAL}, {2, PHYSICAL}};
        std::vector<int32_t> physical {0, 1, 2};
        for (const auto slot : contenderSlots) {
            endpoints.push_back({slot, PHYSICAL});
            physical.push_back(slot);
        }
        ActivationCapacityTestFixture fixture(MakeCapacityCatalog(endpoints, 4), SharedLimitCapability(physical, {}, 4),
            std::vector<SimActivationCandidate> {PhysicalCandidate(0), PhysicalCandidate(1), PhysicalCandidate(2)});
        std::atomic<bool> start {false};
        std::atomic<size_t> admitted {0};
        std::atomic<size_t> exhausted {0};
        std::vector<std::thread> threads;
        for (const auto slot : contenderSlots) {
            threads.emplace_back([&fixture, &start, &admitted, &exhausted, slot] {
                const auto step = fixture.NextStep();
                while (!start.load()) {
                    std::this_thread::yield();
                }
                const auto decision = fixture.simAdmission_.Admit(PhysicalCandidate(slot), step);
                admitted += decision.simReason_ == ADMITTED ? 1 : 0;
                exhausted += decision.simReason_ == EXHAUSTED ? 1 : 0;
            });
        }
        start = true;
        for (auto &thread : threads) {
            thread.join();
        }
        const size_t contenders = contenderSlots.size();
        EXPECT_EQ(admitted.load(), 1u);
        EXPECT_EQ(exhausted.load(), contenders - 1);
        const auto usage = fixture.Usage("active");
        EXPECT_EQ(usage.simHeld_, 3u);
        EXPECT_EQ(usage.simInFlight_, 1u);
    }
}

// SIM_TEST_FLOW_BEGIN
// id: ActivationCapacity.SettlementKeepsOrReturnsUnitsOnlyByEvidence
// business: 设备激活能力与合法组合准入 / Settlement Keeps Or Returns Units Only By Evidence
// preconditions: 上限二的四个物理端点，依次覆盖未发送、已发送、失败、未知、恢复、去激活、迟到的去激活报告与会话失效
// level: component_integration
// entry_type: direct_component
// production_entry: SimResourceBarrier::SettleCapacity
// production_source: device/resource/resource_barrier.cpp
// call_chain: SimResourceBarrier::SettleCapacity ⇢ 前置输入：SimActivationCapacityAdmission::Admit → SimResourceBarrier::MarkCapacitySent ⇢ 后续输入/回执：SimResourceBarrier::ReleaseCapacityOccupancy
// test_doubles: 无；设备效果以生产证据结构输入
// assertions: EXPECT_EQ(fixture.simAdmission_.Admit(PhysicalCandidate(2), fixture.NextStep()).simReason_, EXHAUSTED) | EXPECT_EQ(fixture.simBarrier_.SettleCapacity(*failed, {failedStep, SimEffectKnowledge::ConfirmedNotApplied, true}), SimCapacitySettlement::RELEASED) | EXPECT_TRUE(fixture.simAdmission_.HasUnsettledAdmissions())
// breakpoints: device/resource/resource_barrier.cpp#SimResourceBarrier::SettleCapacity | device/resource/resource_barrier.cpp#SimResourceBarrier::CancelCapacityNotSent | device/resource/resource_barrier.cpp#SimResourceBarrier::ReleaseCapacityOccupancy
// coverage_boundary: P3.1 业务提交、Card 命令执行和真实设备去激活证据
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(ActivationCapacity, SettlementKeepsOrReturnsUnitsOnlyByEvidence)
{
    ActivationCapacityTestFixture fixture(
        MakeCapacityCatalog({{0, PHYSICAL}, {1, PHYSICAL}, {2, PHYSICAL}, {3, PHYSICAL}}, 4),
        SharedLimitCapability({0, 1, 2, 3}, {}, 2));
    // Admitted but not sent: cancellation returns the unit.
    const auto firstStep = fixture.NextStep();
    const auto notSent = fixture.simAdmission_.Admit(PhysicalCandidate(0), firstStep).simLease_;
    ASSERT_TRUE(notSent);
    EXPECT_EQ(fixture.Usage("active").simInFlight_, 1u);
    EXPECT_TRUE(fixture.simBarrier_.CancelCapacityNotSent(*notSent));
    EXPECT_EQ(fixture.Usage("active").simInFlight_, 0u);
    // Sent and pending: the unit can no longer be cancelled and keeps counting.
    const auto unknownStep = fixture.NextStep();
    const auto unknown = fixture.simAdmission_.Admit(PhysicalCandidate(0), unknownStep).simLease_;
    const auto failedStep = fixture.NextStep();
    const auto failed = fixture.simAdmission_.Admit(PhysicalCandidate(1), failedStep).simLease_;
    ASSERT_TRUE(unknown && failed);
    EXPECT_TRUE(fixture.simBarrier_.MarkCapacitySent(*unknown));
    EXPECT_TRUE(fixture.simBarrier_.MarkCapacitySent(*failed));
    EXPECT_FALSE(fixture.simBarrier_.CancelCapacityNotSent(*unknown));
    EXPECT_EQ(fixture.simAdmission_.Admit(PhysicalCandidate(2), fixture.NextStep()).simReason_, EXHAUSTED);
    // A failure keeps the unit until the command can no longer apply, then releases it for a later request.
    EXPECT_FALSE(fixture.simBarrier_.SettleCapacity(*failed,
        {failedStep, SimEffectKnowledge::ConfirmedNotApplied, false}));
    EXPECT_FALSE(fixture.simBarrier_.SettleCapacity(*failed,
        {unknownStep, SimEffectKnowledge::ConfirmedNotApplied, true}));
    EXPECT_EQ(fixture.simAdmission_.Admit(PhysicalCandidate(2), fixture.NextStep()).simReason_, EXHAUSTED);
    EXPECT_EQ(fixture.simBarrier_.SettleCapacity(*failed, {failedStep, SimEffectKnowledge::ConfirmedNotApplied, true}),
        SimCapacitySettlement::RELEASED);
    const auto laterStep = fixture.NextStep();
    const auto later = fixture.simAdmission_.Admit(PhysicalCandidate(2), laterStep);
    EXPECT_EQ(later.simReason_, ADMITTED);
    // An unknown result keeps the unit as unresolved; the endpoint cannot be admitted twice.
    EXPECT_EQ(fixture.simBarrier_.SettleCapacity(*unknown, {unknownStep, SimEffectKnowledge::Unknown, false}),
        SimCapacitySettlement::UNRESOLVED);
    EXPECT_EQ(fixture.Usage("active").simUnresolved_, 1u);
    EXPECT_EQ(fixture.simAdmission_.Evaluate(PhysicalCandidate(0)).simReason_,
        SimActivationAdmissionReason::ALREADY_IN_FLIGHT);
    EXPECT_EQ(fixture.simAdmission_.Admit(PhysicalCandidate(3), fixture.NextStep()).simReason_, EXHAUSTED);
    // Stop/Drain: reserved and unresolved admissions remain device obligations.
    EXPECT_TRUE(fixture.simAdmission_.HasUnsettledAdmissions());
    // Recovery proves the activation applied, so the unit becomes held by the endpoint.
    EXPECT_EQ(fixture.simBarrier_.SettleCapacity(*unknown, {unknownStep, SimEffectKnowledge::ConfirmedApplied, true}),
        SimCapacitySettlement::HELD);
    EXPECT_EQ(fixture.simAdmission_.Evaluate(PhysicalCandidate(0)).simReason_,
        SimActivationAdmissionReason::ALREADY_ACTIVE);
    ASSERT_TRUE(later.simLease_);
    EXPECT_TRUE(fixture.simBarrier_.CancelCapacityNotSent(*later.simLease_));
    EXPECT_FALSE(fixture.simAdmission_.HasUnsettledAdmissions());
    // A lost session or a foreign epoch is not device evidence; deactivation evidence returns the unit.
    const auto firstOccupancy = unknown->simFence_;
    EXPECT_EQ(fixture.simBarrier_.ReadCapacityOccupant({0}), std::make_optional(firstOccupancy));
    EXPECT_FALSE(fixture.simBarrier_.ReleaseCapacityOccupancy({CAPACITY_TEST_EPOCH, {0}, firstOccupancy, false}));
    EXPECT_FALSE(fixture.simBarrier_.ReleaseCapacityOccupancy({SimRuntimeEpoch {11, 4}, {0}, firstOccupancy, true}));
    EXPECT_EQ(fixture.Usage("active").simHeld_, 1u);
    EXPECT_TRUE(fixture.simBarrier_.ReleaseCapacityOccupancy({CAPACITY_TEST_EPOCH, {0}, firstOccupancy, true}));
    EXPECT_EQ(fixture.Usage("active").simHeld_, 0u);
    EXPECT_EQ(fixture.simAdmission_.Evaluate(PhysicalCandidate(0)).simReason_, ADMITTED);
    // A repeated or late inactive report about the first activation cannot end the next one.
    const auto again = fixture.ActivateAndConfirm(PhysicalCandidate(0));
    ASSERT_TRUE(again.simLease_);
    EXPECT_FALSE(fixture.simBarrier_.ReleaseCapacityOccupancy({CAPACITY_TEST_EPOCH, {0}, firstOccupancy, true}));
    EXPECT_EQ(fixture.Usage("active").simHeld_, 1u);
    EXPECT_EQ(fixture.simBarrier_.ReadCapacityOccupant({0}), std::make_optional(again.simLease_->simFence_));
    EXPECT_TRUE(fixture.simBarrier_.ReleaseCapacityOccupancy({CAPACITY_TEST_EPOCH, {0}, again.simLease_->simFence_,
        true}));
    EXPECT_EQ(fixture.Usage("active").simHeld_, 0u);
}

// SIM_TEST_FLOW_BEGIN
// id: ActivationCapacity.StartupOccupancyAndInvalidCapabilityFailClosed
// business: 设备激活能力与合法组合准入 / Startup Occupancy And Invalid Capability Fail Closed
// preconditions: 启动占用未知、超限启动占用、设备自发激活及不一致能力声明
// level: component_integration
// entry_type: direct_component
// production_entry: SimActivationCapacityAdmission::AcceptInitialOccupancy
// production_source: device/resource/activation_capacity_admission.cpp
// call_chain: SimActivationCapacityAdmission::AcceptInitialOccupancy → SimResourceBarrier::AcceptInitialCapacityOccupancy ⇢ 后续输入/回执：SimActivationCapacityAdmission::ObserveActiveEndpoint → SimActivationCapacityAdmission::RegisterCapability
// test_doubles: 无；启动证据以生产证据结构输入
// assertions: EXPECT_EQ(closed.simAdmission_.Evaluate(PhysicalCandidate(0)).simReason_, SimActivationAdmissionReason::CAPACITY_CHECKING) | EXPECT_EQ(fixture.Usage("active").simHeld_, 3u) | EXPECT_FALSE(invalid.simCapabilityRegistered_)
// breakpoints: device/resource/activation_capacity_admission.cpp#SimActivationCapacityAdmission::AcceptInitialOccupancy | device/resource/resource_barrier.cpp#SimResourceBarrier::AcceptInitialCapacityOccupancy | device/resource/activation_capacity_admission.cpp#SimActivationCapacityAdmission::RegisterCapability
// coverage_boundary: 真实设备启动占用上报与运行期能力变化
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(ActivationCapacity, StartupOccupancyAndInvalidCapabilityFailClosed)
{
    const auto catalog = MakeCapacityCatalog({{0, PHYSICAL}, {1, PHYSICAL}, {2, EUICC}, {3, PHYSICAL}}, 4);
    const auto capability = SharedLimitCapability({0, 1, 3}, {2}, 2);
    // Unknown startup occupancy admits nothing, and incomplete evidence does not open admission.
    ActivationCapacityTestFixture closed(catalog, capability, std::nullopt);
    EXPECT_EQ(closed.simAdmission_.Evaluate(PhysicalCandidate(0)).simReason_,
        SimActivationAdmissionReason::CAPACITY_CHECKING);
    EXPECT_EQ(closed.simAdmission_.Admit(PhysicalCandidate(0), closed.NextStep()).simReason_,
        SimActivationAdmissionReason::CAPACITY_CHECKING);
    EXPECT_FALSE(closed.simAdmission_.AcceptInitialOccupancy({SimRuntimeEpoch {11, 4}, true, {}}));
    EXPECT_FALSE(closed.simAdmission_.AcceptInitialOccupancy({CAPACITY_TEST_EPOCH, false, {}}));
    EXPECT_FALSE(closed.simAdmission_.AcceptInitialOccupancy({CAPACITY_TEST_EPOCH, true, {PhysicalCandidate(2)}}));
    EXPECT_EQ(closed.simAdmission_.Evaluate(PhysicalCandidate(0)).simReason_,
        SimActivationAdmissionReason::CAPACITY_CHECKING);
    // The device may already keep more endpoints active than the product limit; admission stays closed until it falls.
    ActivationCapacityTestFixture fixture(catalog, capability,
        std::vector<SimActivationCandidate> {PhysicalCandidate(0), PhysicalCandidate(1), EuiccCandidate(2, 0)});
    EXPECT_EQ(fixture.Usage("active").simHeld_, 3u);
    EXPECT_EQ(fixture.Usage("port-0").simHeld_, 1u);
    EXPECT_EQ(fixture.simAdmission_.Admit(PhysicalCandidate(3), fixture.NextStep()).simLimitingPool_,
        std::make_optional(SimCapacityPoolKey {"active"}));
    // Startup occupants get their own fences; a deactivation names the fence it read before sending.
    const auto startupOne = fixture.simBarrier_.ReadCapacityOccupant({1});
    const auto startupZero = fixture.simBarrier_.ReadCapacityOccupant({0});
    ASSERT_TRUE(startupOne && startupZero);
    EXPECT_NE(*startupOne, *startupZero);
    EXPECT_TRUE(fixture.simBarrier_.ReleaseCapacityOccupancy({CAPACITY_TEST_EPOCH, {1}, *startupOne, true}));
    EXPECT_EQ(fixture.simAdmission_.Evaluate(PhysicalCandidate(3)).simReason_, EXHAUSTED);
    EXPECT_TRUE(fixture.simBarrier_.ReleaseCapacityOccupancy({CAPACITY_TEST_EPOCH, {0}, *startupZero, true}));
    EXPECT_EQ(fixture.simAdmission_.Evaluate(PhysicalCandidate(3)).simReason_, ADMITTED);
    // A device-originated activation is recorded as held capacity even without a local admission.
    const auto observed = fixture.simAdmission_.ObserveActiveEndpoint(PhysicalCandidate(1), CAPACITY_TEST_EPOCH);
    ASSERT_TRUE(observed);
    EXPECT_FALSE(fixture.simAdmission_.ObserveActiveEndpoint(PhysicalCandidate(1), CAPACITY_TEST_EPOCH));
    EXPECT_EQ(fixture.simAdmission_.Evaluate(PhysicalCandidate(3)).simReason_, EXHAUSTED);
    EXPECT_FALSE(fixture.simBarrier_.ReleaseCapacityOccupancy({CAPACITY_TEST_EPOCH, {1}, *startupOne, true}));
    EXPECT_TRUE(fixture.simBarrier_.ReleaseCapacityOccupancy({CAPACITY_TEST_EPOCH, {1}, *observed, true}));
    // Inconsistent descriptions are not guessed into a usable capability.
    const std::vector<std::pair<std::string, SimActivationCapability>> invalidCapabilities {
        {"undeclared pool", ActivationCapabilityTestDataBuilder {}.Pool("active", ACTIVE_SUBSCRIPTIONS, 2)
            .Endpoint(0, {"missing"}).Build()},
        {"endpoint outside catalog", SharedLimitCapability({0, 9}, {}, 2)},
        {"duplicate endpoint", SharedLimitCapability({0, 0}, {}, 2)},
        {"duplicate pool", ActivationCapabilityTestDataBuilder {}.Pool("active", ACTIVE_SUBSCRIPTIONS, 2)
            .Pool("active", ACTIVE_SUBSCRIPTIONS, 3).Endpoint(0, {"active"}).Build()},
        {"Port on a physical endpoint", ActivationCapabilityTestDataBuilder {}.Pool("active", ACTIVE_SUBSCRIPTIONS, 2)
            .Pool("port-0", EUICC_PORT, 1).Endpoint(0, {"active"}).Port(0, {0}, {"port-0"}).Build()},
        {"required Port missing", ActivationCapabilityTestDataBuilder {}.Pool("active", ACTIVE_SUBSCRIPTIONS, 2)
            .Endpoint(0, {"active"}).PortEndpoint(2, {"active"}).Build()},
    };
    for (const auto &[name, invalidCapability] : invalidCapabilities) {
        SCOPED_TRACE(name);
        ActivationCapacityTestFixture invalid(catalog, invalidCapability);
        EXPECT_FALSE(invalid.simCapabilityRegistered_);
        EXPECT_EQ(invalid.simAdmission_.Evaluate(PhysicalCandidate(0)).simReason_,
            SimActivationAdmissionReason::CAPABILITY_UNKNOWN);
    }
}
} // namespace OHOS::Telephony::MultiSim::Test
