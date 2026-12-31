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

/** @file Host service and modem boundaries for Card file discovery and external profile notifications. */

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <variant>
#include <vector>
#include "gtest/gtest.h"
#include "../../shared/behavior_trace.h"
#include "card/esim/esim_file_routes.h"
#include "card/esim/legacy_profile_result.h"
#include "role_assignment/primary/vendor_switch_policy.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
constexpr int32_t START_EVENT = 1121;
constexpr int32_t END_EVENT = 1122;
constexpr int32_t NO_FILE = 83886087;

/** @brief Supplies a host descriptor without inferring a modem index from the slot.
 * @param[in] slot Product route.
 * @param[in] kind Advertised capability.
 * @return Descriptor in the shared radio domain.
 */
SimSlotDescriptor Endpoint(int32_t slot, SimEndpointKind kind)
{
    return {{slot}, kind, std::nullopt, SimRadioDomainId {"shared"}, SimVisibilityClass::Ordinary, false};
}

/** @brief Creates a local ticket independent of port, subscription or catalog order.
 * @param[in] slot Host endpoint.
 * @param[in] request Original request identity.
 * @param[in] generation Card application generation.
 * @return Complete Card open association.
 */
SimEuiccOpenRef Original(int32_t slot, uint64_t request, uint64_t generation = 8)
{
    constexpr SimRuntimeEpoch epoch {17, 29};
    return {{{request, epoch, SimRequestOwner::LocalCard}, 1, 1}, {epoch, {{slot}, "euicc"}, generation}};
}

/** @brief Records one physical route's submissions and wait completions on the driving thread. */
struct RecordingFileChannel final : SimEuiccChannelPort {
    std::vector<SimEuiccOpenCommand> simOpens_;
    std::vector<SimEuiccOpenRef> simWaits_;
    SimEuiccOpenResult simLastResult_ {};
    std::vector<int32_t> simSpares_;

    /** @brief Accepts the handoff. Only the driver can supply the original modem response.
     * @see SimEuiccChannelPort::TryOpen
     */
    bool TryOpen(const SimEuiccOpenCommand &command) override
    {
        simOpens_.push_back(command);
        return true;
    }

    /** @brief Records the original rejected wait independently of lease release.
     * @see SimEuiccChannelPort::FinishWait
     */
    void FinishWait(const SimEuiccOpenRef &original, SimEuiccOpenResult result) override
    {
        EXPECT_EQ(result.simCode_, SimEuiccOpenCode::OPEN_FAILED);
        simWaits_.push_back(original);
        simLastResult_ = result;
    }

    /** @brief Preserves a late grant until device-end evidence arrives.
     * @see SimEuiccChannelPort::CloseSpare
     */
    void CloseSpare(const SimEuiccOpenRef &original, int32_t channelId) override
    {
        ASSERT_FALSE(simOpens_.empty());
        EXPECT_TRUE(original == simOpens_.back().simOriginal_);
        simSpares_.push_back(channelId);
    }
};

/** @brief Records Role handoffs and rejects unexpected disable compensation on the switch path. */
struct RecordingProfileEffects final : SimProfilePreferencePort, SimProfileRecoveryObserver {
    std::string simCalls_;
    std::vector<SimStepRef> simPreferences_;
    std::vector<SimSlotId> simSlots_;

    /** @brief Records the exact ticket reaching Role. Persistence remains outside Card.
     * @see SimProfilePreferencePort::AcceptLocalProfilePreference
     */
    void AcceptLocalProfilePreference(const SimStepRef &source, SimSlotId slot) override
    {
        simCalls_ += "prefer/";
        simPreferences_.push_back(source);
        simSlots_.push_back(slot);
    }

    /** @brief A failed switch cannot turn into a disable.
     * @see SimProfileRecoveryObserver::OnDisableHint
     */
    void OnDisableHint(const SimEuiccOpenRef &, const char *, std::optional<int32_t>) override
    {
        ADD_FAILURE() << "Unexpected disable hint";
    }
};

/** @brief Drives the two real file paths and releases only after explicit modem end.
 * @note The driver owns both ports through Stop and drain. Each request uses its original Card association.
 */
struct ExternalProfileTestDriver {
    RecordingFileChannel simOrdinary_;
    RecordingFileChannel simLow_;
    RecordingProfileEffects simEffects_;
    SimEuiccProfile simProfile_;

    /** @brief Creates a session-bound pair using the production service snapshot.
     * @param[in] routes Service probe results for this initialization.
     * @param[in] original Original session and ticket.
     * @param[in] mep Product MEP flags.
     */
    ExternalProfileTestDriver(const SimEsimFileRoutes &routes, const SimEuiccOpenRef &original,
        const SimEsimMepSettings &mep = {})
        : simProfile_(routes.CreateProfile(original.simSession_, mep, simOrdinary_, simLow_))
    {}

    /** @brief Requires all true device obligations to end before either port is destroyed. */
    ~ExternalProfileTestDriver()
    {
        simProfile_.Stop();
        EXPECT_TRUE(simProfile_.IsDrained());
    }

    /** @brief Delivers one rejected open and a separate terminal device receipt.
     * @param[in] original Expected ticket and session of this request.
     * @param[in,out] channel Owner of the original callback.
     * @param[in] port Modem ledger for this priority.
     */
    void RejectOpen(const SimEuiccOpenRef &original, SimEuiccChannel &channel, const RecordingFileChannel &port)
    {
        ASSERT_FALSE(port.simOpens_.empty());
        const auto &sent = port.simOpens_.back().simOriginal_;
        ASSERT_TRUE(sent == original);
        simEffects_.simCalls_ += "open/";
        ASSERT_TRUE(channel.CompleteOpen(sent, 0, sent.simSession_));
        ASSERT_EQ(port.simWaits_.size(), port.simOpens_.size());
        EXPECT_TRUE(port.simWaits_.back() == sent);
        EXPECT_FALSE(channel.CompleteOpen(sent, 7, sent.simSession_));
        EXPECT_TRUE(channel.ConfirmEnd({sent, 0, true, true}));
    }

    /** @brief Runs the switch through Card and the original preference continuation.
     * @param[in] original Service request.
     * @return Outer result and caller enum, including the untouched sentinel on early rejection.
     */
    std::string Switch(const SimEuiccOpenRef &original)
    {
        const auto &session = original.simSession_;
        const auto slot = session.simApplication_.simSlot_;
        const SimRequestContext context {original.simStep_, std::nullopt, SimSlotTarget {slot}, session,
            {SimInternalCompletionRoute {{8}}, false}};
        const SimSwitchProfileRequest request {context, session.simApplication_, "1234", 4, false, std::nullopt, 200};
        auto output = simProfile_.BeginChange(original,
            {SimProfileOperation::SWITCH, request.simLegacyPortIndex_, request.simIccid_}, simEffects_);
        if (!output) {
            RejectOpen(original, simProfile_.ChangeChannel(), simOrdinary_);
            output = simProfile_.ChangeOpened(original, simOrdinary_.simLastResult_, session).simResult_;
        }
        if (!output) {
            return "missing switch completion";
        }
        const SimLocalProfileExecutionResult execution {output->simLegacy_, output->simReachedLegacyPreferenceNode_,
            SimEffectKnowledge::NotSent, true};
        const auto legacy = SimLocalCardRequests::CompleteProfileSwitch(request, execution, simEffects_);
        int32_t code = 77;
        const auto outer = AssignLocalProfileLegacyResult(legacy, code);
        return std::to_string(outer) + "/" + std::to_string(code);
    }

    /** @brief Models the caller's pre-populated list across a manager rejection or a real low-priority open.
     * @param[in] original Fresh notification request.
     * @return Outer result and resulting list size.
     */
    std::string List(const SimEuiccOpenRef &original)
    {
        std::vector<SimEuiccNotice> notices(1);
        auto output = simProfile_.Begin(original, {SimEuiccRead::LIST, 4, 15});
        if (!output) {
            RejectOpen(original, simProfile_.Channel(SimEuiccRead::LIST), simLow_);
            output = simProfile_.Opened(original, simLow_.simLastResult_).simResult_;
        }
        if (!output) {
            return "missing list completion";
        }
        if (output->simOuter_ == 0) {
            notices = output->simNotices_;
        }
        return std::to_string(output->simOuter_) + "/" + std::to_string(notices.size());
    }
};

/** @brief Records service notifications on the dispatching thread. Observations follow callback return or join. */
struct RecordingServiceEvents final : SimProfileEventHandler {
    std::string simPosts_;
    std::function<void()> simOnPost_;

    /** @brief Records the actual payload before allowing a controlled in-flight stop.
     * @see SimProfileEventHandler::OnProfileEvent
     */
    void OnProfileEvent(int32_t what, int32_t value) override
    {
        simPosts_ += std::to_string(what) + "/" + std::to_string(value);
        if (simOnPost_) {
            simOnPost_();
        }
    }
};

// SIM_TEST_FLOW_BEGIN
// id: MigrationP54T02.PreservesCharacterizedBehavior
// business: Service capability and the two manager file paths
// preconditions: One eligible, one unavailable and one advertised virtual endpoint
// level: component_integration
// entry_type: direct_component
// production_entry: SimEsimFileRoutes::Discover
// production_source: card/esim/esim_file_routes.cpp
// call_chain: SimEsimFileRoutes::Discover ⇢ SimEsimFileRoutes::CreateProfile ⇢ SimEuiccProfile::BeginChange
// test_doubles: Service probe, two RecordingFileChannel ports and RecordingProfileEffects
// assertions: Exact probes, early output preservation, dual result and preference between rejected opens
// breakpoints: card/esim/esim_file_routes.cpp#SimEsimFileRoutes::Discover
// coverage_boundary: Same Host inputs as Legacy, with external tasks and modem replies controlled by the test.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP54T02, PreservesCharacterizedBehavior)
{
    const SimSlotCatalog catalog({Endpoint(0, SimEndpointKind::EuiccCapable),
        Endpoint(1, SimEndpointKind::EuiccCapable), Endpoint(2, SimEndpointKind::Virtual)}, {});
    std::string probes;
    const auto routes = SimEsimFileRoutes::Discover(catalog, /* isFeatureEnabled = */ true, [&probes](SimSlotId slot) {
        probes += std::to_string(slot.simLegacySlotId_);
        return slot.simLegacySlotId_ == 1 ? -1 : 0;
    });
    EXPECT_EQ(probes, "012");
    SimGuard::BehaviorTrace trace(SimGuard::BehaviorSide::Target);
    auto check = [&](const char *id, int32_t slot, const char *expected) {
        const auto original = Original(slot, 1);
        ExternalProfileTestDriver driver(routes, original);
        const auto result = driver.Switch(original);
        const auto list = driver.List(Original(slot, 2));
        trace.Check("EsimExternal", id, "switch/list slot=" + std::to_string(slot) + " port=4", expected,
            result + "/" + list + "/" + driver.simEffects_.simCalls_);
    };
    check("unavailable", 1, "83886087/77/83886087/1/");
    check("virtual", 2, "83886087/77/83886087/1/");
    check("eligible", 0, "0/10002/0/0/open/prefer/open/");
    trace.Publish(0, 0x39a9460ad3073fbfULL);
    EXPECT_EQ(probes, "012");
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP54T02.ServiceOwnsRetry
// business: Service emits both notifications and explicitly elects each attempt
// preconditions: One available Card route and a listener registered for both events
// level: component_integration
// entry_type: direct_component
// production_entry: SimEsimProfileEvents::PublishEsimProfileChange
// production_source: card/esim/profile/euicc_profile.cpp
// call_chain: SimEsimProfileEvents::PublishEsimProfileChange → SimEsimProfileEvents::Dispatch
// test_doubles: RecordingServiceEvents, RecordingFileChannel and RecordingProfileEffects
// assertions: Each attempt has exactly one open and preference, no implicit retry or disable on end
// breakpoints: card/esim/profile/euicc_profile.cpp#SimEsimProfileEvents::PublishEsimProfileChange
// coverage_boundary: Host models the initiating external service. IPC and device timing are excluded.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP54T02, ServiceOwnsRetry)
{
    const SimSlotCatalog catalog({Endpoint(0, SimEndpointKind::EuiccCapable)}, {});
    const auto routes = SimEsimFileRoutes::Discover(catalog, /* isFeatureEnabled = */ true,
        [](SimSlotId) { return 0; });
    ExternalProfileTestDriver driver(routes, Original(0, 1));
    SimEsimProfileEvents events({true, {{0}}, {}});
    const auto observer = std::make_shared<RecordingServiceEvents>();
    events.RegisterCoreNotify({0}, observer, START_EVENT);
    events.RegisterCoreNotify({0}, observer, END_EVENT);
    events.UnRegisterCoreNotify({-1}, observer, END_EVENT);

    // A second service request gets a fresh ticket only after the first failure has been published.
    for (uint64_t request : {41, 93}) {
        const auto original = Original(0, request);
        const auto opens = driver.simOrdinary_.simOpens_.size();
        events.PublishEsimProfileChange({0}, START_EVENT, 51);
        EXPECT_EQ(std::exchange(observer->simPosts_, ""), "1121/0");
        EXPECT_EQ(driver.simOrdinary_.simOpens_.size(), opens);
        EXPECT_EQ(driver.Switch(original), "0/10002");
        EXPECT_TRUE(observer->simPosts_.empty());
        EXPECT_EQ(std::exchange(driver.simEffects_.simCalls_, ""), "open/prefer/");
        events.PublishEsimProfileChange({0}, END_EVENT, 10002);
        EXPECT_EQ(std::exchange(observer->simPosts_, ""), "1122/0");
        ASSERT_EQ(driver.simOrdinary_.simOpens_.size(), opens + 1);
        ASSERT_EQ(driver.simEffects_.simPreferences_.size(), opens + 1);
        EXPECT_TRUE(driver.simEffects_.simPreferences_.back() == original.simStep_);
        EXPECT_EQ(driver.simEffects_.simSlots_.back().simLegacySlotId_, 0);
        EXPECT_TRUE(driver.simLow_.simOpens_.empty());
    }
    events.UnRegisterCoreNotify({0}, observer, START_EVENT);
    events.UnRegisterCoreNotify({0}, observer, END_EVENT);
    events.PublishEsimProfileChange({0}, END_EVENT, 10002);
    EXPECT_TRUE(observer->simPosts_.empty());
    EXPECT_EQ(driver.simOrdinary_.simOpens_.size(), 2U);
    events.Stop();
    EXPECT_TRUE(events.IsDrained());
}

/** @brief Supplies independently controlled external topology, vSIM and vendor replies to their original owners. */
struct FakeExternalServices {
    std::optional<int32_t> simVirtualSlot_;
    bool simSharingConnected_ = false;
    std::optional<int32_t> simVendorReply_;
    std::vector<SimSlotId> simVendorRequests_;

    /** @brief Models the host's published endpoint descriptors while external services join and leave.
     * @return A product snapshot with sparse identities and independent configuration and radio counts.
     */
    SimSlotCatalog Catalog() const
    {
        std::vector<SimSlotDescriptor> slots {Endpoint(77, SimEndpointKind::Physical),
            Endpoint(2, SimEndpointKind::EuiccCapable), Endpoint(11, SimEndpointKind::RestrictedPhysical),
            Endpoint(43, SimEndpointKind::EuiccCapable), Endpoint(80, SimEndpointKind::Unknown),
            Endpoint(101, SimEndpointKind::EuiccCapable)};
        if (simVirtualSlot_) {
            slots.push_back(Endpoint(*simVirtualSlot_, SimEndpointKind::Virtual));
        }
        if (simSharingConnected_) {
            slots.push_back(Endpoint(67, SimEndpointKind::Distributed));
        }
        return SimSlotCatalog(std::move(slots), {6, 3, 6, 3, 1});
    }

    /** @brief Records only actual calls to an installed vendor mapping hook.
     * @param[in] slot Route requested by the primary plan.
     * @return Missing symbol, failure sentinel or the externally supplied mapping.
     */
    std::optional<int32_t> Swap(SimSlotId slot)
    {
        if (simVendorReply_) {
            simVendorRequests_.push_back(slot);
        }
        return simVendorReply_;
    }
};

// SIM_TEST_FLOW_BEGIN
// id: MigrationP54T02.ExternalOwnersStayIndependent
// business: Vendor mapping and vSIM guards stay in primary selection during communication sharing
// preconditions: Sparse host catalog, active virtual endpoint and connected distributed peer
// level: component_integration
// entry_type: direct_component
// production_entry: SimEsimFileRoutes::Discover
// production_source: card/esim/esim_file_routes.cpp
// call_chain: SimEsimFileRoutes::Discover ⇢ SimEsimFileRoutes::CreateProfile ⇢ SimEuiccProfile::BeginChange
// test_doubles: FakeExternalServices supplies host endpoints and mapping replies, RecordingFileChannel rejects opens
// assertions: Missing, failed and successful vendor replies stay with Role and never change Card eligibility
// breakpoints: card/esim/esim_file_routes.cpp#SimEsimFileRoutes::Discover
// coverage_boundary: Real Card and Role decisions with synthetic host topology. No vendor ABI or Radio execution.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP54T02, ExternalOwnersStayIndependent)
{
    FakeExternalServices services;
    services.simVirtualSlot_ = 19;
    services.simSharingConnected_ = true;
    const auto catalog = services.Catalog();
    const auto *target = catalog.Find({2});
    ASSERT_NE(target, nullptr);
    const SimPrimaryGuardFacts guards {true, services.simVirtualSlot_.has_value(), false, false};
    SimPrimaryDecisionFacts facts {*target, false, false, false, false};
    const auto refused = PlanGuardedPrimarySwitch(facts, guards);
    ASSERT_TRUE(refused && std::holds_alternative<int32_t>(*refused));
    EXPECT_EQ(std::get<int32_t>(*refused), 83886080);

    // Vendor mapping has its own bypass and reply projection. It grants no eSIM file to a mapped peer.
    facts.simVendorMappingRequired_ = true;
    const auto vendor = PlanGuardedPrimarySwitch(facts, guards);
    ASSERT_TRUE(vendor && std::holds_alternative<SimPrimarySwitchPlan>(*vendor));
    const auto &plan = std::get<SimPrimarySwitchPlan>(*vendor);
    const auto routes = SimEsimFileRoutes::Discover(catalog, /* isFeatureEnabled = */ true,
        [](SimSlotId) { return 0; });
    for (auto reply : std::vector<std::optional<int32_t>> {std::nullopt, -1, 67}) {
        services.simVendorReply_ = reply;
        const auto pending = PlanVendorSwitch(plan, services.Swap(target->simSlot_));
        ASSERT_TRUE(pending);
        EXPECT_EQ(pending->simPendingTarget_, reply.value_or(-1));
        EXPECT_EQ(pending->simLegacyResult_, 0);
        EXPECT_EQ(pending->simReadyWaitMs_, 10000U);
        const auto calls = services.simVendorRequests_;
        for (int32_t slot : {2, 43, 101}) {
            const auto original = Original(slot, 101);
            ExternalProfileTestDriver driver(routes, original, {true, false});
            EXPECT_EQ(driver.Switch(original), "0/10002");
            ASSERT_EQ(driver.simOrdinary_.simOpens_.size(), 1U);
            EXPECT_EQ(driver.simOrdinary_.simOpens_.front().simCommandPort_, 0);
            EXPECT_EQ(driver.simEffects_.simSlots_, (std::vector<SimSlotId> {{slot}}));
        }
        EXPECT_EQ(services.simVendorRequests_, calls);
    }
    EXPECT_EQ(services.simVendorRequests_, (std::vector<SimSlotId> {{2}, {2}}));
    for (int32_t slot : {19, 67, 77, 11, 80, 500, -1}) {
        ExternalProfileTestDriver driver(routes, Original(slot, 1));
        EXPECT_EQ(driver.Switch(Original(slot, 1)), "83886087/77");
        EXPECT_EQ(driver.List(Original(slot, 2)), "83886087/1");
        EXPECT_TRUE(driver.simOrdinary_.simOpens_.empty());
        EXPECT_TRUE(driver.simLow_.simOpens_.empty());
        EXPECT_TRUE(driver.simEffects_.simPreferences_.empty());
    }
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP54T02.ServiceFailureAndReplacement
// business: A failed service reply stays local to its slot and initialization
// preconditions: Missing, failing and recovered external capability probes
// level: component_integration
// entry_type: direct_component
// production_entry: SimEsimFileRoutes::Discover
// production_source: card/esim/esim_file_routes.cpp
// call_chain: SimEsimFileRoutes::Discover ⇢ SimEsimFileRoutes::CreateProfile ⇢ SimEuiccProfile::GetEsimPortIndex
// test_doubles: FakeExternalServices supplies product endpoints and a fallible capability probe
// assertions: Feature-off, unavailable endpoint and replaced session preserve the output and issue no command
// breakpoints: card/esim/esim_file_routes.cpp#SimEsimFileRoutes::Discover
// coverage_boundary: Host snapshot replacement without service discovery IPC or real profile download.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP54T02, ServiceFailureAndReplacement)
{
    const auto catalog = FakeExternalServices {}.Catalog();
    int probes = 0;
    const auto query = [&probes](SimSlotId slot) {
        ++probes;
        return slot.simLegacySlotId_ == 43 ? 17 : 0;
    };
    const auto original = Original(43, 1);
    const auto disabled = SimEsimFileRoutes::Discover(catalog, /* isFeatureEnabled = */ false, query);
    ExternalProfileTestDriver off(disabled, original);
    EXPECT_EQ(off.Switch(original), "83886123/77");
    EXPECT_TRUE(off.simProfile_.IsSupported(original.simSession_, /* isEuiccAvailable = */ false));
    EXPECT_EQ(probes, 0);
    const auto absent = SimEsimFileRoutes::Discover(catalog, /* isFeatureEnabled = */ true, {});
    ExternalProfileTestDriver missing(absent, original);
    EXPECT_EQ(missing.Switch(original), "83886087/77");
    const auto partial = SimEsimFileRoutes::Discover(catalog, /* isFeatureEnabled = */ true, query);
    ExternalProfileTestDriver failed(partial, original);
    ExternalProfileTestDriver neighbor(partial, Original(101, 2));
    EXPECT_EQ(neighbor.Switch(Original(101, 2)), "0/10002");
    const auto restored = SimEsimFileRoutes::Discover(catalog, /* isFeatureEnabled = */ true,
        [](SimSlotId) { return 0; });
    ExternalProfileTestDriver replacement(restored, Original(43, 3, 9));
    int32_t port = 91;
    EXPECT_EQ(failed.simProfile_.GetEsimPortIndex(original.simSession_, port), NO_FILE);
    EXPECT_EQ(port, 91);
    EXPECT_EQ(replacement.Switch(original), "83886087/77");
    EXPECT_TRUE(replacement.simOrdinary_.simOpens_.empty());
    EXPECT_EQ(replacement.Switch(Original(43, 3, 9)), "0/10002");
    EXPECT_EQ(probes, static_cast<int>(catalog.Slots().size()));
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP54T02.LateGrantAfterRemoval
// business: Removal retires the original channel without handing ownership to an external retry
// preconditions: Accepted modem open before card replacement and stop
// level: component_integration
// entry_type: direct_component
// production_entry: SimEuiccProfile::BeginChange
// production_source: card/esim/profile/euicc_profile.cpp
// call_chain: SimEuiccProfile::BeginChange → SimEuiccChannel::OpenExclusive
// test_doubles: RecordingFileChannel holds the original reply until after stop
// assertions: Stale grant closes once and only the original device end can drain
// breakpoints: card/esim/profile/euicc_profile.cpp#SimEuiccProfile::BeginChange
// coverage_boundary: Controlled modem callbacks and service requests on Host.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP54T02, LateGrantAfterRemoval)
{
    const auto catalog = FakeExternalServices {}.Catalog();
    const auto routes = SimEsimFileRoutes::Discover(catalog, /* isFeatureEnabled = */ true,
        [](SimSlotId) { return 0; });
    const auto original = Original(43, 17);
    const auto next = Original(43, 18, 9);
    ExternalProfileTestDriver old(routes, original);
    auto &channel = old.simProfile_.ChangeChannel();
    EXPECT_FALSE(old.simProfile_.BeginChange(original, {SimProfileOperation::SWITCH, 4, "1234"}, old.simEffects_));
    ASSERT_EQ(old.simOrdinary_.simOpens_.size(), 1U);
    old.simProfile_.Stop();
    ASSERT_EQ(old.simOrdinary_.simWaits_.size(), 1U);
    EXPECT_TRUE(old.simOrdinary_.simWaits_.front() == original);
    const auto stopped = old.simProfile_.ChangeOpened(original, old.simOrdinary_.simLastResult_, next.simSession_);
    ASSERT_TRUE(stopped.simResult_);
    EXPECT_EQ(stopped.simResult_->simLegacy_.simOuterLegacyResult_, NO_FILE);
    EXPECT_FALSE(stopped.simResult_->simReachedLegacyPreferenceNode_);
    EXPECT_FALSE(old.simProfile_.IsDrained());

    // A replacement has a distinct association even when the slot and application name are unchanged.
    ExternalProfileTestDriver current(routes, next);
    EXPECT_FALSE(current.simProfile_.ChangeChannel().CompleteOpen(original, 9, next.simSession_));
    EXPECT_TRUE(channel.CompleteOpen(original, 9, next.simSession_));
    EXPECT_FALSE(channel.CompleteOpen(original, 9, next.simSession_));
    EXPECT_EQ(old.simOrdinary_.simSpares_, (std::vector<int32_t> {9}));
    EXPECT_FALSE(channel.ConfirmEnd({next, 9, true, true}));
    EXPECT_FALSE(channel.ConfirmEnd({original, 9, true, false}));
    EXPECT_FALSE(old.simProfile_.IsDrained());
    EXPECT_TRUE(channel.ConfirmEnd({original, 9, true, true}));
    EXPECT_TRUE(old.simProfile_.IsDrained());
    EXPECT_TRUE(old.simEffects_.simPreferences_.empty());
    EXPECT_TRUE(current.simOrdinary_.simOpens_.empty());
    EXPECT_EQ(current.Switch(next), "0/10002");
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP54T02.StopDuringExternalPost
// business: Service removal while the external observer still owns a callback frame
// preconditions: Registered start and end observer with a paused start delivery
// level: component_integration
// entry_type: direct_component
// production_entry: SimEsimProfileEvents::PublishEsimProfileChange
// production_source: card/esim/profile/euicc_profile.cpp
// call_chain: SimEsimProfileEvents::PublishEsimProfileChange → SimEsimProfileEvents::Dispatch
// test_doubles: RecordingServiceEvents pauses only the first service callback
// assertions: Stop discards the queued end, drain waits for callback exit, duplicate stop is safe
// breakpoints: card/esim/profile/euicc_profile.cpp#SimEsimProfileEvents::PublishEsimProfileChange
// coverage_boundary: Host thread and service observer without IPC.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP54T02, StopDuringExternalPost)
{
    SimEsimProfileEvents events({true, {{43}}, {}});
    auto observer = std::make_shared<RecordingServiceEvents>();
    events.RegisterCoreNotify({43}, observer, START_EVENT);
    events.RegisterCoreNotify({43}, observer, END_EVENT);
    std::atomic<bool> entered {false};
    std::atomic<bool> release {false};
    std::atomic<bool> finished {false};
    // The worker joins before the borrowed gates or registry leave scope.
    observer->simOnPost_ = [&entered, &release] {
        entered = true;
        while (!release) {
            std::this_thread::yield();
        }
    };
    std::thread worker([&events, &finished] {
        events.PublishEsimProfileChange({43}, START_EVENT, 51);
        finished = true;
    });
    while (!entered && !finished) {
        std::this_thread::yield();
    }
    if (!entered) {
        worker.join();
        FAIL() << "No start callback";
    }
    events.PublishEsimProfileChange({43}, END_EVENT, 10002);
    events.Stop();
    EXPECT_FALSE(events.IsDrained());
    release = true;
    worker.join();
    events.Stop();
    events.PublishEsimProfileChange({43}, START_EVENT, 88);
    EXPECT_TRUE(events.IsDrained());
    EXPECT_EQ(observer->simPosts_, "1121/43");
}
} // namespace
} // namespace OHOS::Telephony::MultiSim::Test
