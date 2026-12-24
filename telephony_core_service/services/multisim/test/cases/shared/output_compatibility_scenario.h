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

/*
 * Shared scenarios for outputs that Legacy sends outside the SIM process:
 * state publication to the registry and account-change callbacks. Each backend
 * supplies a driver around its real production entries. The scenarios own the
 * operation order and the results recorded from Legacy.
 */
#ifndef SIM_TEST_OUTPUT_COMPATIBILITY_SCENARIO_H
#define SIM_TEST_OUTPUT_COMPATIBILITY_SCENARIO_H

#include <array>
#include <string>

#include "behavior_trace.h"

namespace SimGuard {
/** @brief Digests of the reviewed inputs; a changed operation must be reviewed before its digest is updated. */
inline constexpr uint64_t STATE_PUBLICATION_INPUTS = 1081011517463965202ULL;
inline constexpr uint64_t ACCOUNT_CALLBACK_INPUTS = 4499122904457849412ULL;

/** @brief One card report and the Legacy outputs that it adds. */
struct StatePublicationStep {
    const char *simName_;
    /** True for a ready card, false for an empty slot. */
    bool simReady_;
    /** The registry rejects the next update of this report with an IPC connection failure. */
    bool simRegistryFails_;
    /** Added registry updates, public state events and state observer calls. */
    const char *simExpected_;
};

/**
 * @brief Repeated reports around one failed registry update.
 *
 * Legacy publishes nothing for an unchanged state, except that a registry
 * update which failed to connect is sent again with the next report.
 */
inline constexpr StatePublicationStep g_simStatePublicationSteps[] = {
    {"ready", true, false, "registry=1 event=1 observer=1"},
    {"ready-repeated", true, false, "registry=0 event=0 observer=0"},
    {"absent-with-failed-registry", false, true, "registry=1 event=1 observer=1"},
    {"absent-repeated-after-failure", false, false, "registry=1 event=0 observer=0"},
    {"absent-repeated-after-retry", false, false, "registry=0 event=0 observer=0"},
};

/**
 * @brief Compares the outputs added by each card report.
 *
 * @param[in] side Backend that owns @p driver.
 * @param[in,out] driver Adapter whose Report(ready, registryFails) delivers one card report and
 * returns the added outputs as "registry=<n> event=<n> observer=<n>".
 */
template<class Driver>
void ExerciseStatePublicationCompatibility(BehaviorSide side, Driver &driver)
{
    BehaviorTrace trace(side);
    std::string operations;
    for (const auto &step : g_simStatePublicationSteps) {
        operations += (operations.empty() ? "" : " > ") + std::string(step.simName_);
        trace.Check("Report", step.simName_, operations, step.simExpected_,
            driver.Report(step.simReady_, step.simRegistryFails_));
    }
    trace.Publish(0, STATE_PUBLICATION_INPUTS);
}

/** @brief Operation on the account callback registrations. */
enum class CallbackAction { RegisterNull, Register, Unregister, Die, Stop };

/** @brief One registration operation followed by one account change. */
struct AccountCallbackStep {
    const char *simName_;
    CallbackAction simAction_;
    /** 0 or 1 selects one of two independent callback objects. */
    int simCallback_;
    /** Result of the operation, and the callbacks reached by the following account change. */
    std::array<const char *, 2> simExpected_;
};

/** @brief Registration order that separates deduplication, death of one of two callbacks, removal and stop. */
inline constexpr AccountCallbackStep g_simAccountCallbackSteps[] = {
    {"null-registered", CallbackAction::RegisterNull, 0, {"argument-null", "none"}},
    {"first-registered", CallbackAction::Register, 0, {"success", "first"}},
    {"second-registered", CallbackAction::Register, 1, {"success", "both equally"}},
    {"first-registered-again", CallbackAction::Register, 0, {"success", "both equally"}},
    {"first-process-died", CallbackAction::Die, 0, {"died", "second"}},
    {"first-registered-after-death", CallbackAction::Register, 0, {"success", "both equally"}},
    {"second-unregistered", CallbackAction::Unregister, 1, {"success", "first"}},
    {"second-unregistered-again", CallbackAction::Unregister, 1, {"missing", "first"}},
    {"stopped", CallbackAction::Stop, 0, {"stopped", "none"}},
};

/**
 * @brief Compares registration results and the callbacks reached by an account change.
 *
 * One account change can notify more than once, so the scenario compares the two
 * callbacks with each other: a duplicate registration must not raise the count of one.
 *
 * @param[in] side Backend that owns @p driver.
 * @param[in,out] driver Adapter with Operate(action, callback), ChangeAccounts(), SendLateReport() and
 * CallCount(callback). CallCount accumulates over the whole scenario. SendLateReport runs after Stop: it sends
 * a card report to the stopped production receiver, which the driver has to keep alive, and returns "refused"
 * when the receiver does not take the report for processing, or "accepted" otherwise.
 */
template<class Driver>
void ExerciseAccountCallbackCompatibility(BehaviorSide side, Driver &driver)
{
    BehaviorTrace trace(side);
    std::string operations;
    for (const auto &step : g_simAccountCallbackSteps) {
        operations += (operations.empty() ? "" : " > ") + std::string(step.simName_);
        trace.Check("Operate", std::string(step.simName_) + "/result", operations, step.simExpected_[0],
            driver.Operate(step.simAction_, step.simCallback_));
        const std::array<unsigned, 2> before {driver.CallCount(0), driver.CallCount(1)};
        if (step.simAction_ == CallbackAction::Stop) {
            trace.Check("SendLateReport", std::string(step.simName_) + "/late-report",
                operations, "refused", driver.SendLateReport());
        } else {
            driver.ChangeAccounts();
        }
        const unsigned first = driver.CallCount(0) - before[0];
        const unsigned second = driver.CallCount(1) - before[1];
        std::string reached = first == 0 && second == 0 ? "none" : "both equally";
        if (first != second) {
            reached = second == 0 ? "first" : first == 0 ? "second" : "both unequally";
        }
        trace.Check("CallCount", std::string(step.simName_) + "/notified", operations, step.simExpected_[1], reached);
    }
    trace.Publish(0, ACCOUNT_CALLBACK_INPUTS);
}
} // namespace SimGuard
#endif // SIM_TEST_OUTPUT_COMPATIBILITY_SCENARIO_H
