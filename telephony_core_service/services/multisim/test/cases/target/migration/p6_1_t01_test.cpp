// SPDX-License-Identifier: Apache-2.0

/** @file Characterizes the Target graph factory and count projection through their existing Host ports. */

#include <gtest/gtest.h>

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "../../shared/real_sim_count_scenario.h"
#include "../blackbox_learning/two_card_discovery_test_ports.h"
#include "infrastructure/assembly/sim_module.h"
#include "infrastructure/compatibility/api/real_sim_count_query.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
using StartupStage = SimModuleInitFailure::Stage;
const std::vector<std::string> STARTUP_RESOURCES {"primary-shared", "records-primary", "records-secondary"};

/** @brief Supplies two external Records resources and detects unexpected startup card I/O. */
class StubStartupEfIoPort final : public SimEfIoPort {
public:
    /** @brief Declares the Records resources that need initial evidence. @see SimEfIoPort::InitialResources */
    std::vector<SimResourceKey> InitialResources() const override
    {
        return {{"records-primary"}, {"records-secondary"}};
    }

    /** @brief Rejects unexpected Records route resolution during graph startup. @see SimEfIoPort::ResolveEfRoute */
    std::optional<SimEfIoRoute> ResolveEfRoute(const SimSessionRef &, SimEfField) override
    {
        ADD_FAILURE() << "Startup must not resolve an EF route without a card request";
        return std::nullopt;
    }

    /** @brief Rejects unexpected device handoffs during graph startup. @see SimEfIoPort::SubmitEfIo */
    bool SubmitEfIo(const SimCardCommandTicket &, const SimEfIoRoute &, const SimEfIoCommand &) override
    {
        ADD_FAILURE() << "Startup must not submit EF I/O without a card request";
        return false;
    }
};

/** @brief Keeps the borrowed platform ports alive for the production Assignment Store adapter. */
struct StartupAssignmentTestPorts {
    FakeBlackBoxParameterPort simParameters_;
    FakeBlackBoxRoleProviderPort simProvider_;
    SimAssignmentStoreAdapter simAdapter_ {simParameters_, &simProvider_};
};

/** @brief Captures synchronous startup reads and externally visible effects for one factory call. */
struct StartupTestPorts {
    const std::shared_ptr<FakeBlackBoxAccountStore> simAccount_ = std::make_shared<FakeBlackBoxAccountStore>();
    std::shared_ptr<StartupAssignmentTestPorts> simAssignment_ = std::make_shared<StartupAssignmentTestPorts>();
    const std::shared_ptr<FakeBlackBoxRadioPlatformPort> simRadio_ = std::make_shared<FakeBlackBoxRadioPlatformPort>();
    const std::shared_ptr<RecordingBlackBoxOutputPort> simOutput_ = std::make_shared<RecordingBlackBoxOutputPort>();
    const std::shared_ptr<RecordingBlackBoxCompletionPort> simCompletion_ =
        std::make_shared<RecordingBlackBoxCompletionPort>();
    const std::shared_ptr<FakeBlackBoxScheduler> simScheduler_ = std::make_shared<FakeBlackBoxScheduler>();
    // The test thread writes this transcript only while the synchronous factory is running.
    std::vector<std::string> simEvidenceReads_;

    /**
     * @brief Assembles production factory inputs with an optional missing resource observation.
     * @param[in] unavailableResource Key whose recovery evidence is absent, or empty if all are available.
     * @return Ports for a synchronous factory invocation while this transcript owner is alive.
     */
    SimCoreModulePorts MakePorts(std::string unavailableResource = {})
    {
        SimCoreModulePorts ports;
        ports.simPrimaryResources_ = {{"primary-shared"}};
        ports.simAccountStore_ = simAccount_;
        ports.simAssignmentStore_ = std::shared_ptr<SimAssignmentStore>(simAssignment_, &simAssignment_->simAdapter_);
        ports.simOutput_ = simOutput_;
        ports.simCompletion_ = simCompletion_;
        ports.simRadio_ = simRadio_;
        ports.simScheduler_ = simScheduler_;
        ports.simOwnerDispatch_ = simScheduler_;
        ports.simEfIo_ = std::make_shared<StubStartupEfIoPort>();
        // The factory consumes the provider during resource checks. It does not outlive this invocation.
        ports.simInitialEvidence_ = [this, unavailableResource = std::move(unavailableResource)](
            const SimResourceKey &key, SimRuntimeEpoch epoch) -> std::optional<SimInitialRecoveryEvidence> {
            simEvidenceReads_.push_back(key.simVerifiedPhysicalDomain_);
            if (key.simVerifiedPhysicalDomain_ == unavailableResource) {
                return std::nullopt;
            }
            return SimInitialRecoveryEvidence {epoch, true, true};
        };
        return ports;
    }

    /** @brief Verifies the externally observed effects of startup without a device or business request. */
    void ExpectNoStartupEffects() const
    {
        EXPECT_TRUE(simAccount_->simMatches_.empty());
        EXPECT_TRUE(simAccount_->simWrites_.empty());
        EXPECT_TRUE(simAssignment_->simParameters_.simWrites_.empty());
        EXPECT_TRUE(simAssignment_->simProvider_.simUpdates_.empty());
        EXPECT_TRUE(simRadio_->simRequests_.empty());
        EXPECT_TRUE(simOutput_->simEvents_.empty());
        EXPECT_TRUE(simCompletion_->simResults_.empty());
        EXPECT_EQ(simScheduler_->simPosts_, 0u);
        EXPECT_EQ(simScheduler_->Audit().simScheduled_, 0u);
        EXPECT_EQ(simScheduler_->Audit().simRejected_, 0u);
    }
};

/**
 * @brief Gives the graph a third slot identity without an initial route or account.
 * @return Immutable catalog distinguishing configured slots from routable slots.
 */
std::shared_ptr<const SimSlotCatalog> MakeStartupCatalog()
{
    auto slots = MakeTwoCardTestSlots();
    slots.push_back({{2}, SimEndpointKind::Virtual, std::nullopt, std::nullopt,
        SimVisibilityClass::CallerCapabilityRequired, true});
    return std::make_shared<SimSlotCatalog>(std::move(slots), SimLegacyCapacityMeasures {3, 2, 2, 2, 2});
}

/**
 * @brief Checks that factory failure yields a diagnostic instead of a usable graph handle.
 * @param[in] creation Result returned by the real graph factory.
 * @param[in] stage First failed factory stage expected for the supplied inputs.
 */
void ExpectStartupFailure(const SimCoreModuleCreationResult &creation, StartupStage stage)
{
    const auto *failure = std::get_if<SimModuleInitFailure>(&creation);
    ASSERT_NE(failure, nullptr);
    EXPECT_EQ(failure->simStage_, stage);
    EXPECT_EQ(failure->simLegacyResult_, -1);
}

/** @brief Pins validation precedence and observes the effects that precede a partial construction failure. */
void CheckFactoryRejections()
{
    StartupTestPorts host;
    auto ports = host.MakePorts();
    ports.simRadio_.reset();

    {
        SCOPED_TRACE("Catalog validation precedes port validation");
        SimCoreModulePorts noCatalogPorts = ports;
        ExpectStartupFailure(CreateCoreSimModule(std::move(noCatalogPorts), nullptr, {}),
            StartupStage::ValidateCatalog);
        ExpectStartupFailure(CreateCoreSimModule(std::move(ports), MakeStartupCatalog(), {}),
            StartupStage::BindHostPorts);
        EXPECT_TRUE(host.simEvidenceReads_.empty());
        host.ExpectNoStartupEffects();
    }
    {
        SCOPED_TRACE("The factory stops at the first missing resource observation");
        auto catalog = MakeStartupCatalog();
        const std::weak_ptr<const SimSlotCatalog> observedCatalog = catalog;
        const auto creation = CreateCoreSimModule(host.MakePorts("records-primary"), std::move(catalog), {});
        ExpectStartupFailure(creation, StartupStage::InitializeResources);
        EXPECT_EQ(host.simEvidenceReads_, (std::vector<std::string> {"primary-shared", "records-primary"}));
        EXPECT_TRUE(observedCatalog.expired());
        host.ExpectNoStartupEffects();
    }
    {
        SCOPED_TRACE("The factory rejects malformed seed input after resource checks");
        host.simEvidenceReads_.clear();
        SimConfirmedSlotAccount invalidSeed {};
        invalidSeed.simApplication_.simSlot_ = SimSlotId {2};
        const auto creation = CreateCoreSimModule(host.MakePorts(), MakeStartupCatalog(), {invalidSeed});
        ExpectStartupFailure(creation, StartupStage::SeedAccount);
        EXPECT_EQ(host.simEvidenceReads_, STARTUP_RESOURCES);
        host.ExpectNoStartupEffects();
    }
}

/** @brief Counts reads of the external raw slot count without implementing caller policy. */
class RecordingStartupCountPort final : public SimRealCountHostPort {
public:
    /** @brief Records one read of the current Host result. @see SimRealCountHostPort::ReadLegacyRealSimCount */
    int32_t ReadLegacyRealSimCount() override
    {
        ++simReads_;
        return simRawCount_;
    }

    int32_t simRawCount_ {0};
    size_t simReads_ {0};
};

/** @brief Reuses the frozen caller sequence and verifies the raw read entry independently. */
void CheckCountProjection()
{
    RecordingStartupCountPort source;
    SimRealCountQuery query(source);
    source.simRawCount_ = 3;
    EXPECT_EQ(query.Read(), 3);
    EXPECT_EQ(source.simReads_, 1u);

    SimGuard::ExerciseRealSimCountForCaller([&](int32_t count, bool mayAccessThirdSlot) {
        source.simRawCount_ = count;
        const auto readsBefore = source.simReads_;
        const auto visible = query.ReadForCaller(mayAccessThirdSlot);
        EXPECT_EQ(source.simReads_, readsBefore + 1);
        return visible;
    });
}

/** @brief Observes the ready graph, unbound third slot, and release of the original catalog and adapter owner. */
void CheckSuccessfulStartup()
{
    StartupTestPorts host;
    auto catalog = MakeStartupCatalog();
    const std::weak_ptr<const SimSlotCatalog> observedCatalog = catalog;
    const std::weak_ptr<StartupAssignmentTestPorts> observedAssignment = host.simAssignment_;
    auto ports = host.MakePorts();
    EXPECT_EQ(ports.simAssignmentStore_.get(), &host.simAssignment_->simAdapter_);
    EXPECT_FALSE(observedAssignment.owner_before(ports.simAssignmentStore_));
    EXPECT_FALSE(ports.simAssignmentStore_.owner_before(observedAssignment));
    auto creation = CreateCoreSimModule(std::move(ports), std::move(catalog), {});
    ASSERT_TRUE(std::holds_alternative<SimCoreModuleHandle>(creation));
    auto module = std::get<SimCoreModuleHandle>(std::move(creation));
    ASSERT_NE(module, nullptr);
    const std::weak_ptr<SimModule> observedModule = module;

    EXPECT_EQ(host.simEvidenceReads_, STARTUP_RESOURCES);
    EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Available);
    host.ExpectNoStartupEffects();
    {
        const auto retainedCatalog = observedCatalog.lock();
        ASSERT_NE(retainedCatalog, nullptr);
        EXPECT_EQ(&module->Catalog(), retainedCatalog.get());
        const auto *third = module->Catalog().Find({2});
        ASSERT_NE(third, nullptr);
        EXPECT_FALSE(third->simRilInstance_);
        EXPECT_FALSE(third->simRadioDomain_);
        EXPECT_FALSE(module->FindBinding({2}));
        EXPECT_EQ(module->Catalog().Capacities().simConfigured_, 3u);
        EXPECT_EQ(module->Catalog().Capacities().simRoutable_, 2u);
    }

    // The graph is the remaining owner of the catalog and the aliased Assignment port.
    host.simAssignment_.reset();
    EXPECT_FALSE(observedAssignment.expired());
    EXPECT_FALSE(observedCatalog.expired());
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
    module.reset();
    EXPECT_TRUE(observedModule.expired());
    EXPECT_TRUE(observedAssignment.expired());
    EXPECT_TRUE(observedCatalog.expired());
}

/** @brief Runs the factory and count checks at their independently available production boundaries. */
// SIM_TEST_FLOW_BEGIN
// id: MigrationP61T01.PreservesCharacterizedBehavior
// business: Target graph startup and caller-visible real SIM count
// preconditions: Host catalog and synchronous resource evidence supplied through existing Target ports
// level: object_graph_integration
// entry_type: host_factory
// production_entry: CreateCoreSimModule
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: CreateCoreSimModule → SimModule::InitializeResources ⇢ SimRealCountQuery::ReadForCaller
// test_doubles: Startup resource evidence provider and existing Store, Radio, Scheduler and output port models
// assertions: Failure stage, evidence reads, no device handoffs, graph release and seven count results
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#CreateCoreSimModule
// coverage_boundary: Core/CMI publication, eSIM Feature, RIL/NetworkSearch extra initialization, EXT and IPC identity
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP61T01, PreservesCharacterizedBehavior)
{
    RecordProperty("observed_scope", "Target graph factory and direct count query");
    RecordProperty("not_tested", "Hub/RIL/eSIM/Core/IMS/Network/CMI publication, extra-slot sequence, EXT, Binder");
    ASSERT_NO_FATAL_FAILURE(CheckFactoryRejections());
    ASSERT_NO_FATAL_FAILURE(CheckSuccessfulStartup());
    CheckCountProjection();
}
}
} // namespace OHOS::Telephony::MultiSim::Test
