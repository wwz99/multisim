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
/** @file Exercises the real Profile file, manager events and CA lifetime with isolated external endpoints. */
#include <gtest/gtest.h>

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#include "../../shared/esim_local_compatibility_scenario.h"
#include "card/esim/legacy_profile_result.h"
#include "card/esim/profile/euicc_profile.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
constexpr SimRuntimeEpoch EPOCH {17, 29};
constexpr int32_t COUNT_EVENT = 1131;
constexpr int32_t START_EVENT = 1121;
constexpr int32_t UNSUPPORTED = 83886123;

/** @brief Constructs a local request bound to a synthetic application.
 * @param[in] slot Explicit route.
 * @param[in] id Request identity.
 * @param[in] generation Original card generation.
 * @return Full association independent of port index and SIM ID.
 */
SimEuiccOpenRef Original(int32_t slot, uint64_t id, uint64_t generation = 8)
{
    return {{{id, EPOCH, SimRequestOwner::LocalCard}, 1, 1}, {EPOCH, {{slot}, "euicc"}, generation}};
}

/** @brief Captures service posts. Tests inspect text only after the dispatch thread has joined. */
struct RecordingProfileEvents final : SimProfileEventHandler {
    std::string simEvents_;
    std::function<void()> simOnPost_;

    /** @brief Optionally reenters the registry after recording a post.
     * @see SimProfileEventHandler::OnProfileEvent
     */
    void OnProfileEvent(int32_t what, int32_t value) override
    {
        simEvents_ += std::to_string(what) + "=" + std::to_string(value);
        if (simOnPost_) {
            simOnPost_();
        }
    }
};

/** @brief Supplies the external work queue and synchronous binding function. No library or timer is created.
 * @note Hooks borrow local test gates until the worker joins. A closed symbol cannot be called.
 */
struct FakeCaLibrary final : SimEsimCaPort {
    bool simAcceptPost_ = true;
    bool simCanOpen_ = true;
    bool simHasSymbol_ = true;
    bool simVerified_ = true;
    bool simOpen_ = false;
    bool simResolved_ = false;
    int simOpens_ = 0;
    int simResolutions_ = 0;
    std::atomic<int> simCloses_ {0};
    std::vector<int32_t> simSlots_;
    std::vector<SimCaOutcome> simOutcomes_;
    std::vector<SimEuiccOpenRef> simCompleted_;
    std::function<void(uint64_t)> simOnPost_;
    std::function<void()> simOnResolve_;
    std::function<void()> simOnVerify_;
    std::function<void()> simOnComplete_;

    /** @brief Simulates deferred or inline host execution.
     * @see SimEsimCaPort::Post
     */
    bool Post(uint64_t ticket, uint32_t delayMilliseconds) override
    {
        EXPECT_EQ(delayMilliseconds, 25000U);
        if (simAcceptPost_ && simOnPost_) {
            simOnPost_(ticket);
        }
        return simAcceptPost_;
    }

    /** @brief Detects duplicate loads without a matching release.
     * @see SimEsimCaPort::Open
     */
    bool Open() override
    {
        EXPECT_FALSE(simOpen_);
        ++simOpens_;
        simOpen_ = simCanOpen_;
        return simOpen_;
    }

    /** @brief Requires a live handle.
     * @see SimEsimCaPort::Resolve
     */
    bool Resolve() override
    {
        EXPECT_TRUE(simOpen_);
        ++simResolutions_;
        if (simOnResolve_) {
            simOnResolve_();
        }
        simResolved_ = simHasSymbol_;
        return simResolved_;
    }

    /** @brief Holds the call at a controlled boundary and checks its complete input.
     * @see SimEsimCaPort::Verify
     */
    bool Verify(SimSlotId slot, const std::string &command) override
    {
        EXPECT_TRUE(simResolved_);
        EXPECT_EQ(command, "binding");
        simSlots_.push_back(slot.simLegacySlotId_);
        if (simOnVerify_) {
            simOnVerify_();
        }
        return simVerified_;
    }

    /** @brief Detects a second close of the same handle.
     * @see SimEsimCaPort::Close
     */
    void Close() override
    {
        EXPECT_TRUE(simOpen_);
        simOpen_ = false;
        simResolved_ = false;
        ++simCloses_;
    }

    /** @brief Retains the exact caller and diagnostic through any reentrant retirement request.
     * @see SimEsimCaPort::Complete
     */
    void Complete(const SimEuiccOpenRef &original, SimCaOutcome outcome) override
    {
        simCompleted_.push_back(original);
        simOutcomes_.push_back(outcome);
        if (simOnComplete_) {
            simOnComplete_();
        }
    }
};

/** @brief Rejects the ordinary open at the device boundary. Recovery and role calls reach separate recording ports. */
struct RecordingLocalFile final : SimEuiccChannelPort, SimProfileRecoveryObserver, SimProfilePreferencePort {
    int32_t simWrites_ = 0;
    std::vector<std::string> simOrder_;

    /** @brief Rejects before handoff. No late device work exists.
     * @see SimEuiccChannelPort::TryOpen
     */
    bool TryOpen(const SimEuiccOpenCommand &) override
    {
        simOrder_.push_back("open");
        return false;
    }

    /** @brief A rejected post cannot later complete.
     * @see SimEuiccChannelPort::FinishWait
     */
    void FinishWait(const SimEuiccOpenRef &, SimEuiccOpenResult) override
    {
        ADD_FAILURE();
    }

    /** @brief No successful grant exists to close.
     * @see SimEuiccChannelPort::CloseSpare
     */
    void CloseSpare(const SimEuiccOpenRef &, int32_t) override
    {
        ADD_FAILURE();
    }

    /** @brief Records the two distinct Account hint points.
     * @see SimProfileRecoveryObserver::OnDisableHint
     */
    void OnDisableHint(const SimEuiccOpenRef &original, const char *key, std::optional<int32_t> code) override
    {
        EXPECT_TRUE(original == Original(1, 7));
        simOrder_.push_back(std::string(key) + "/" + (code ? std::to_string(*code) : "before"));
    }

    /** @brief Checks that only the original slot and local step reach Role.
     * @see SimProfilePreferencePort::AcceptLocalProfilePreference
     */
    void AcceptLocalProfilePreference(const SimStepRef &source, SimSlotId slot) override
    {
        EXPECT_TRUE(source == Original(0, 1).simStep_);
        EXPECT_EQ(slot.simLegacySlotId_, 0);
        ++simWrites_;
    }

    /** @brief Projects a real ordinary File return through the existing local switch continuation.
     * @param[in] slot Original compatibility route.
     * @param[in] access Product snapshot for this File.
     * @return Outer code, resulting caller enum and preference calls.
     */
    std::string Switch(int32_t slot, SimEuiccAccess access)
    {
        const auto original = Original(slot, 1);
        const auto &session = original.simSession_;
        SimEuiccProfile file(session, access, *this, *this);
        const SimRequestContext context {original.simStep_, std::nullopt, SimSlotTarget {{slot}}, session,
            {SimInternalCompletionRoute {{8}}, false}};
        const SimSwitchProfileRequest request {context, session.simApplication_, "1234", 4, false, std::nullopt, 200};
        const auto output = file.BeginChange(original,
            {SimProfileOperation::SWITCH, request.simLegacyPortIndex_, request.simIccid_}, *this);
        file.Stop();
        EXPECT_TRUE(file.IsDrained());
        if (!output) {
            return "missing File result";
        }
        const SimLocalProfileExecutionResult execution {output->simLegacy_, output->simReachedLegacyPreferenceNode_,
            SimEffectKnowledge::NotSent, true};
        int32_t code = 77;
        const auto legacy = SimLocalCardRequests::CompleteProfileSwitch(request, execution, *this);
        const auto outer = AssignLocalProfileLegacyResult(legacy, code);
        return std::to_string(outer) + "/" + std::to_string(code) + "/" + std::to_string(simWrites_);
    }
};

/** @brief Keeps a single manager, cache and both recipients through the ordered Legacy observations. */
struct LocalProfileTestDriver {
    SimEsimRoutes simRoutes_ {true, {{0}, {1}, {2}}, {{0}, {1}, {2}}};
    SimEsimProfileEvents simEvents_ {simRoutes_};
    FakeCaLibrary simLibrary_;
    SimEsimVerification simCa_ {simRoutes_, simLibrary_};
    RecordingLocalFile simFile_;
    std::shared_ptr<RecordingProfileEvents> simFirst_ = std::make_shared<RecordingProfileEvents>();
    std::shared_ptr<RecordingProfileEvents> simSecond_ = std::make_shared<RecordingProfileEvents>();

    /** @brief Executes one operation without inferring its result from the expected column.
     * @param[in] row Shared stimulus.
     * @return Operation results and each handler's independent delivery stream.
     */
    std::string Run(const SimGuard::EsimLocalTestScenario &row)
    {
        const auto &operation = row.simOperation_;
        const auto slot = row.simSlot_;
        const SimEuiccAccess access {true, slot != 1, slot == 2};
        auto handler = row.simObserver_ < 0 ? nullptr : (row.simObserver_ == 0 ? simFirst_ : simSecond_);
        std::string result;
        if (operation == "add") {
            simEvents_.RegisterCoreNotify({slot}, handler, row.simWhat_);
        } else if (operation == "remove") {
            simEvents_.UnRegisterCoreNotify({slot}, handler, row.simWhat_);
        } else if (operation == "send") {
            simEvents_.PublishEsimProfileChange({slot}, row.simWhat_, row.simValue_);
        } else if (operation == "support") {
            const auto session = Original(slot, 1).simSession_;
            SimEuiccProfile file(session, access, simFile_, simFile_);
            result = std::to_string(file.IsSupported(session, /* isEuiccAvailable = */ true));
            file.Stop();
            EXPECT_TRUE(file.IsDrained());
        } else if (operation == "switch") {
            result = simFile_.Switch(slot, access);
        } else {
            if (operation == "ca") {
                result = std::to_string(simCa_.SetEsimCaVerifyResult({slot}, row.simValue_ != 0)) + "/";
            }
            bool verified = true;
            const auto outer = simCa_.GetEsimCaVerifyResult({slot}, verified);
            result += std::to_string(outer) + "/" + std::to_string(verified);
        }
        return result + std::exchange(simFirst_->simEvents_, "") + "|" + std::exchange(simSecond_->simEvents_, "");
    }
};

// SIM_TEST_FLOW_BEGIN
// id: MigrationP54T01.PreservesCharacterizedBehavior
// business: Compare manager and file effects
// preconditions: Explicit feature and route snapshot with synthetic Card sessions
// level: component_integration
// entry_type: direct_component
// production_entry: SimEsimProfileEvents::PublishEsimProfileChange
// production_source: card/esim/profile/euicc_profile.cpp
// call_chain: SimEsimProfileEvents::PublishEsimProfileChange → SimEsimProfileEvents::Dispatch
// test_doubles: RecordingLocalFile rejects opens and records preference and recovery outputs
// assertions: Both queues, replay, CA outputs, dual result and preference
// breakpoints: card/esim/profile/euicc_profile.cpp#SimEsimProfileEvents::PublishEsimProfileChange
// coverage_boundary: Card Host only. External service, loader and real device integration remain open.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP54T01, PreservesCharacterizedBehavior)
{
    LocalProfileTestDriver driver;
    driver.simCa_.ObserveSession({0}, Original(0, 1).simSession_);
    SimGuard::ExerciseEsimLocal(SimGuard::BehaviorSide::Target, [&driver](const auto &row) {
        return driver.Run(row);
    });
    driver.simEvents_.Stop();
    EXPECT_TRUE(driver.simEvents_.IsDrained());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP54T01.FeatureAndRecovery
// business: Separate feature capability from permission
// preconditions: Explicit feature and route snapshot with synthetic Card sessions
// level: component_integration
// entry_type: direct_component
// production_entry: SimEuiccProfile::IsSupported
// production_source: card/esim/profile/euicc_profile.cpp
// call_chain: SimEuiccProfile::IsSupported → SimEuiccProfile::CheckAccess
// test_doubles: RecordingLocalFile rejects opens and records preference and recovery outputs
// assertions: Disabled API leaves outputs and preference untouched, valid disable keeps both hints
// breakpoints: card/esim/profile/euicc_profile.cpp#SimEuiccProfile::IsSupported
// coverage_boundary: Card Host only. External service, loader and real device integration remain open.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP54T01, FeatureAndRecovery)
{
    RecordingLocalFile boundary;
    const SimEuiccAccess off {false, true, false};
    const auto session = Original(1, 1).simSession_;
    SimEuiccProfile disabled(session, off, boundary, boundary);
    EXPECT_TRUE(disabled.IsSupported(Original(-1, 1).simSession_, /* isEuiccAvailable = */ false));
    EXPECT_EQ(boundary.Switch(1, off), "83886123/77/0");
    EXPECT_TRUE(boundary.simOrder_.empty());
    disabled.Stop();
    SimEuiccProfile enabled(session, {true, true, false}, boundary, boundary);
    EXPECT_FALSE(enabled.IsSupported(session, /* isEuiccAvailable = */ false));
    EXPECT_TRUE(enabled.IsSupported(session, /* isEuiccAvailable = */ true));
    EXPECT_TRUE(enabled.IsSupported(session, /* isEuiccAvailable = */ false));
    EXPECT_FALSE(enabled.IsSupported(Original(1, 1, 9).simSession_, /* isEuiccAvailable = */ true));
    const auto output = enabled.BeginChange(Original(1, 7), {SimProfileOperation::DISABLE, 4, "1234"}, boundary);
    ASSERT_TRUE(output);
    EXPECT_EQ(output->simLegacy_.simOuterLegacyResult_, 0);
    EXPECT_EQ(output->simLegacy_.simCardEnumResult_, 10002);
    EXPECT_EQ(boundary.simOrder_, (std::vector<std::string> {"persist.telephony.last_deactive_profile_slot1/before",
        "open", "persist.telephony.last_deactive_profile/10002"}));
    enabled.Stop();
    EXPECT_TRUE(enabled.IsDrained());

    FakeCaLibrary port;
    const SimEsimRoutes routes {false, {{1}}, {{1}}};
    SimEsimVerification ca(routes, port);
    ca.ObserveSession({1}, session);
    bool result = true;
    EXPECT_EQ(ca.GetEsimCaVerifyResult({-1}, result), UNSUPPORTED);
    EXPECT_TRUE(result);
    EXPECT_EQ(ca.SetEsimCaVerifyResult({1}, true), UNSUPPORTED);
    EXPECT_EQ(ca.Submit(Original(1, 7), "binding"), 0U);
    SimEsimProfileEvents events(routes);
    auto handler = std::make_shared<RecordingProfileEvents>();
    events.RegisterCoreNotify({1}, handler, COUNT_EVENT);
    events.PublishEsimProfileChange({1}, COUNT_EVENT, 8);
    events.Stop();
    EXPECT_TRUE(handler->simEvents_.empty());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP54T01.StopDuringProfileCallback
// business: Seal notifications during a callback
// preconditions: Explicit feature and route snapshot with synthetic Card sessions
// level: component_integration
// entry_type: direct_component
// production_entry: SimEsimProfileEvents::RegisterCoreNotify
// production_source: card/esim/profile/euicc_profile.cpp
// call_chain: SimEsimProfileEvents::RegisterCoreNotify → SimEsimProfileEvents::Dispatch
// test_doubles: RecordingProfileEvents captures service posts
// assertions: Pending posts retire on stop and the entered callback gates drain
// breakpoints: card/esim/profile/euicc_profile.cpp#SimEsimProfileEvents::RegisterCoreNotify
// coverage_boundary: Card Host only. External service, loader and real device integration remain open.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP54T01, StopDuringProfileCallback)
{
    SimEsimProfileEvents events({true, {{7}, {49}}, {}});
    auto first = std::make_shared<RecordingProfileEvents>();
    auto next = std::make_shared<RecordingProfileEvents>();
    std::atomic<bool> entered {false};
    std::atomic<bool> release {false};
    // The worker borrows both gates until join. A reentrant replay must follow the in-flight delivery.
    first->simOnPost_ = [&] {
        events.RegisterCoreNotify({7}, next, COUNT_EVENT);
        entered = true;
        while (!release.load()) {
            std::this_thread::yield();
        }
    };
    events.RegisterCoreNotify({49}, first, START_EVENT);
    std::thread worker([&] { events.PublishEsimProfileChange({7}, START_EVENT, 88); });
    while (!entered.load()) {
        std::this_thread::yield();
    }
    events.PublishEsimProfileChange({49}, COUNT_EVENT, 4);
    events.Stop();
    EXPECT_FALSE(events.IsDrained());
    events.Stop();
    release = true;
    worker.join();
    EXPECT_TRUE(events.IsDrained());
    events.RegisterCoreNotify({7}, first, COUNT_EVENT);
    events.PublishEsimProfileChange({7}, START_EVENT, 99);
    EXPECT_EQ(first->simEvents_, "1121=7");
    EXPECT_TRUE(next->simEvents_.empty());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP54T01.ReplayAndReplacement
// business: Order replay and reentrant updates
// preconditions: Explicit feature and route snapshot with synthetic Card sessions
// level: component_integration
// entry_type: direct_component
// production_entry: SimEsimProfileEvents::RegisterCoreNotify
// production_source: card/esim/profile/euicc_profile.cpp
// call_chain: SimEsimProfileEvents::RegisterCoreNotify → SimEsimProfileEvents::Dispatch
// test_doubles: RecordingProfileEvents captures service posts
// assertions: A replacement recipient cannot receive a delivery intended for the retired registration
// breakpoints: card/esim/profile/euicc_profile.cpp#SimEsimProfileEvents::RegisterCoreNotify
// coverage_boundary: Card Host only. External service, loader and real device integration remain open.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP54T01, ReplayAndReplacement)
{
    SimEsimProfileEvents events({true, {{49}, {7}}, {}});
    auto first = std::make_shared<RecordingProfileEvents>();
    auto second = std::make_shared<RecordingProfileEvents>();
    events.PublishEsimProfileChange({49}, COUNT_EVENT, 9);
    events.RegisterCoreNotify({49}, first, START_EVENT);
    events.RegisterCoreNotify({49}, second, START_EVENT);
    first->simOnPost_ = [&] {
        events.UnRegisterCoreNotify({7}, second, START_EVENT);
        events.RegisterCoreNotify({7}, second, START_EVENT);
        events.RegisterCoreNotify({7}, second, COUNT_EVENT);
        events.PublishEsimProfileChange({49}, COUNT_EVENT, 18);
    };
    events.PublishEsimProfileChange({7}, START_EVENT, 2);
    EXPECT_EQ(second->simEvents_, "1131=91131=18");
    std::weak_ptr<RecordingProfileEvents> retired = second;
    second.reset();
    EXPECT_FALSE(retired.expired());
    events.Stop();
    EXPECT_TRUE(retired.expired());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP54T01.IdleAndReopen
// business: Protect accepted cross-slot work from idle timers
// preconditions: Explicit feature and route snapshot with synthetic Card sessions
// level: component_integration
// entry_type: direct_component
// production_entry: SimEsimVerification::CheckIdle
// production_source: card/esim/profile/euicc_profile.cpp
// call_chain: SimEsimVerification::CheckIdle → SimEsimVerification::ProcessReady
// test_doubles: FakeCaLibrary supplies work and loader outcomes
// assertions: One load per lifetime, stale timer ignored and no release until the last completion
// breakpoints: card/esim/profile/euicc_profile.cpp#SimEsimVerification::CheckIdle
// coverage_boundary: Card Host only. External service, loader and real device integration remain open.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP54T01, IdleAndReopen)
{
    FakeCaLibrary port;
    SimEsimVerification ca({true, {{7}, {49}, {82}}, {{7}, {49}}}, port);
    auto first = Original(7, 1);
    auto second = Original(49, 2);
    ca.ObserveSession({7}, first.simSession_);
    ca.ObserveSession({49}, second.simSession_);
    const auto a = ca.Submit(first, "binding");
    ASSERT_NE(a, 0U);
    EXPECT_EQ(ca.Submit(first, "binding"), 0U);
    ca.Run(a);
    ca.Run(a);
    const auto b = ca.Submit(second, "binding");
    ASSERT_NE(b, 0U);
    ca.CheckIdle(a);
    ca.CheckIdle(b);
    EXPECT_EQ(port.simCloses_, 0);
    port.simOnComplete_ = [&] {
        ca.CheckIdle(b);
        EXPECT_EQ(port.simCloses_, 0);
    };
    ca.Run(b);
    ca.CheckIdle(b);
    EXPECT_EQ(port.simCloses_, 1);
    EXPECT_EQ(port.simOpens_, 1);
    EXPECT_EQ(port.simResolutions_, 1);
    EXPECT_EQ(port.simCompleted_, (std::vector<SimEuiccOpenRef> {first, second}));
    port.simOnComplete_ = {};
    port.simOnPost_ = [&](uint64_t ticket) { ca.Run(ticket); };
    const auto c = ca.Submit(Original(7, 3), "binding");
    ca.CheckIdle(b);
    EXPECT_EQ(port.simCloses_, 1);
    ca.CheckIdle(c);
    EXPECT_EQ(port.simCloses_, 2);
    EXPECT_EQ(port.simOpens_, 2);
    EXPECT_EQ(port.simResolutions_, 2);
    EXPECT_EQ(port.simSlots_, (std::vector<int32_t> {7, 49, 7}));
    // The manager accepts a public slot even when the controller has no backing entry.
    bool verified = true;
    EXPECT_EQ(ca.SetEsimCaVerifyResult({82}, true), 0);
    EXPECT_EQ(ca.GetEsimCaVerifyResult({82}, verified), 0);
    EXPECT_FALSE(verified);
    ca.Stop();
    EXPECT_TRUE(ca.IsDrained());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP54T01.FailureAndRemoval
// business: Keep CA diagnostics and cache distinct
// preconditions: Explicit feature and route snapshot with synthetic Card sessions
// level: component_integration
// entry_type: direct_component
// production_entry: SimEsimVerification::Submit
// production_source: card/esim/profile/euicc_profile.cpp
// call_chain: SimEsimVerification::Submit → SimEsimVerification::ProcessReady
// test_doubles: FakeCaLibrary supplies work and loader outcomes
// assertions: Refusal, open failure and missing symbol preserve the cache, denial and removal clear it
// breakpoints: card/esim/profile/euicc_profile.cpp#SimEsimVerification::Submit
// coverage_boundary: Card Host only. External service, loader and real device integration remain open.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP54T01, FailureAndRemoval)
{
    FakeCaLibrary port;
    SimEsimVerification ca({true, {{17}}, {{17}}}, port);
    const auto request = Original(17, 3);
    ca.ObserveSession({17}, request.simSession_);
    EXPECT_EQ(ca.SetEsimCaVerifyResult({17}, true), 0);
    port.simAcceptPost_ = false;
    EXPECT_EQ(ca.Submit(request, "binding"), 0U);
    port.simAcceptPost_ = true;
    port.simCanOpen_ = false;
    ca.Run(ca.Submit(Original(17, 4), "binding"));
    port.simCanOpen_ = true;
    port.simHasSymbol_ = false;
    ca.Run(ca.Submit(Original(17, 5), "binding"));
    EXPECT_EQ(port.simCloses_, 1);
    EXPECT_TRUE(port.simSlots_.empty());
    bool verified = false;
    EXPECT_EQ(ca.GetEsimCaVerifyResult({17}, verified), 0);
    EXPECT_TRUE(verified);
    port.simHasSymbol_ = true;
    port.simVerified_ = false;
    ca.Run(ca.Submit(Original(17, 6), "binding"));
    EXPECT_EQ(ca.GetEsimCaVerifyResult({17}, verified), 0);
    EXPECT_FALSE(verified);
    EXPECT_EQ(ca.SetEsimCaVerifyResult({17}, true), 0);
    const auto queued = ca.Submit(Original(17, 7), "binding");
    ca.ObserveSession({17}, std::nullopt);
    ca.Run(queued);
    EXPECT_EQ(ca.GetEsimCaVerifyResult({17}, verified), 0);
    EXPECT_FALSE(verified);
    EXPECT_EQ(port.simSlots_.size(), 1U);
    EXPECT_EQ(port.simOutcomes_, (std::vector<SimCaOutcome> {SimCaOutcome::POST_REJECTED,
        SimCaOutcome::LOAD_FAILED, SimCaOutcome::SYMBOL_MISSING, SimCaOutcome::DENIED, SimCaOutcome::STALE}));
    ca.Stop();
    ca.Stop();
    EXPECT_EQ(port.simCloses_, 2);
    EXPECT_TRUE(ca.IsDrained());
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP54T01.SwapAndStopInFlight
// business: Replace a card during an actual binding call
// preconditions: Explicit feature and route snapshot with synthetic Card sessions
// level: component_integration
// entry_type: direct_component
// production_entry: SimEsimVerification::Run
// production_source: card/esim/profile/euicc_profile.cpp
// call_chain: SimEsimVerification::Run → SimEsimVerification::ProcessReady
// test_doubles: FakeCaLibrary supplies work and loader outcomes
// assertions: Stale result cannot overwrite a replacement and accepted neighbor completes before final close
// breakpoints: card/esim/profile/euicc_profile.cpp#SimEsimVerification::Run
// coverage_boundary: Card Host only. External service, loader and real device integration remain open.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP54T01, SwapAndStopInFlight)
{
    FakeCaLibrary port;
    SimEsimVerification ca({true, {{7}, {49}}, {{7}, {49}}}, port);
    ca.ObserveSession({7}, Original(7, 1).simSession_);
    ca.ObserveSession({49}, Original(49, 2).simSession_);
    std::atomic<bool> entered {false};
    std::atomic<bool> release {false};
    // The port borrows both gates until join. No test assertion can exit early with a blocked worker.
    port.simOnVerify_ = [&] {
        entered = true;
        while (!release.load()) {
            std::this_thread::yield();
        }
    };
    const auto ticket = ca.Submit(Original(7, 1), "binding");
    ASSERT_NE(ticket, 0U);
    std::thread worker([&] { ca.Run(ticket); });
    while (!entered.load()) {
        std::this_thread::yield();
    }
    const auto neighbor = ca.Submit(Original(49, 2), "binding");
    ca.CheckIdle(ticket);
    ca.ObserveSession({7}, Original(7, 3, 9).simSession_);
    ca.Run(neighbor);
    ca.CheckIdle(neighbor);
    ca.Stop();
    EXPECT_FALSE(ca.IsDrained());
    EXPECT_EQ(ca.Submit(Original(7, 3, 9), "binding"), 0U);
    EXPECT_EQ(port.simCloses_, 0);
    release = true;
    worker.join();
    ca.Run(ticket);
    ca.Stop();
    EXPECT_TRUE(ca.IsDrained());
    EXPECT_EQ(port.simCloses_, 1);
    EXPECT_EQ(port.simOpens_, 1);
    EXPECT_EQ(port.simOutcomes_, (std::vector<SimCaOutcome> {SimCaOutcome::STALE, SimCaOutcome::VERIFIED}));
    bool verified = true;
    EXPECT_EQ(ca.GetEsimCaVerifyResult({7}, verified), 0);
    EXPECT_FALSE(verified);
    EXPECT_EQ(ca.GetEsimCaVerifyResult({49}, verified), 0);
    EXPECT_TRUE(verified);
}
// SIM_TEST_FLOW_BEGIN
// id: MigrationP54T01.LateSessionInvalidation
// business: Invalidate in-flight and queued sessions after Stop
// preconditions: Explicit feature and route snapshot with synthetic Card sessions
// level: component_integration
// entry_type: direct_component
// production_entry: SimEsimVerification::Run
// production_source: card/esim/profile/euicc_profile.cpp
// call_chain: SimEsimVerification::Run → SimEsimVerification::ProcessReady
// test_doubles: FakeCaLibrary supplies work and loader outcomes
// assertions: No old command reaches the symbol and the final handle closes exactly once
// breakpoints: card/esim/profile/euicc_profile.cpp#SimEsimVerification::Run
// coverage_boundary: Card Host only. External service, loader and real device integration remain open.
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP54T01, LateSessionInvalidation)
{
    FakeCaLibrary port;
    SimEsimVerification ca({true, {{7}, {49}}, {{7}, {49}}}, port);
    const auto first = Original(7, 1);
    const auto second = Original(49, 2);
    ca.ObserveSession({7}, first.simSession_);
    ca.ObserveSession({49}, second.simSession_);
    auto foreign = first;
    foreign.simStep_.simRequest_.simEpoch_ = {3, 5};
    EXPECT_EQ(ca.Submit(foreign, "binding"), 0U);
    EXPECT_EQ(ca.Submit(Original(7, 3, 9), "binding"), 0U);
    const auto a = ca.Submit(first, "binding");
    const auto b = ca.Submit(second, "binding");
    // Execute both host resumptions during drain. The resolver reenters with the replacement observation.
    ca.Stop();
    EXPECT_FALSE(ca.IsDrained());
    port.simOnResolve_ = [&] { ca.ObserveSession({7}, Original(7, 3, 9).simSession_); };
    ca.Run(a);
    EXPECT_EQ(port.simCloses_, 0);
    ca.ObserveSession({49}, std::nullopt);
    ca.Run(b);
    EXPECT_TRUE(ca.IsDrained());
    EXPECT_TRUE(port.simSlots_.empty());
    EXPECT_EQ(port.simOutcomes_, (std::vector<SimCaOutcome> {SimCaOutcome::STALE, SimCaOutcome::STALE}));
    EXPECT_EQ(port.simCloses_, 1);
}

} // namespace
} // namespace OHOS::Telephony::MultiSim::Test
