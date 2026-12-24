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
 * Shared step order and Legacy-recorded observations for per-member request,
 * route, and session recording, protocol member count matching across CHECK,
 * UPDATE(+NOTIFY), and COMPLETE, and frozen member/route completion
 * (SIM-029 / P3.4-T01). Each backend supplies a driver around its real
 * production entry (Legacy RadioProtocolController or Target
 * SimResourceRadioRuntime + SimResourceBarrier). This header owns only the
 * step sequence, row names, reviewed corpus digest, and Legacy-observed
 * expectations.
 */
#ifndef SIM_TEST_RADIO_PROTOCOL_MEMBER_ROUTE_FREEZE_COMPATIBILITY_SCENARIO_H
#define SIM_TEST_RADIO_PROTOCOL_MEMBER_ROUTE_FREEZE_COMPATIBILITY_SCENARIO_H

#include <cstddef>
#include <cstdint>
#include <string>

#include "behavior_trace.h"

namespace SimGuard {
/** @brief Reviewed FNV-1a input digest covering all 13 rows of the member/route freeze scenario. */
inline constexpr uint64_t RADIO_PROTOCOL_MEMBER_ROUTE_FREEZE_INPUTS = 0xAD7248875ADBA6E8ULL;

/** @brief Observable per-phase commands, member routes, and session consistency. */
struct RadioProtocolMemberPhaseObservation {
    /** Total RIL/platform SetRadioProtocol submissions observed so far. */
    size_t simCommandsIssued_ {0};
    /** True when the phase emitted distinct routes for slot 0 and slot 1. */
    bool simDualMemberRoutesRecorded_ {false};
    /** True when every member command in the phase carries the same frozen round session. */
    bool simSameRoundSession_ {false};
};

/** @brief Observable state after replying for only one member out of two in a phase. */
struct RadioProtocolPartialMemberObservation {
    /** True when the phase did not advance or complete after a partial member reply. */
    bool simPhaseHeld_ {false};
    /** Total RIL/platform SetRadioProtocol submissions observed so far. */
    size_t simCommandsIssued_ {0};
};

/** @brief Observable outcome after the final COMPLETE reply and a late duplicate reply. */
struct RadioProtocolMemberFreezeFinishObservation {
    /** True when the round finished with success after all members replied to COMPLETE. */
    bool simRoundSucceeded_ {false};
    /** True when modem-to-slot routing reflects the swapped protocol result. */
    bool simModemMapSwapped_ {false};
    /** True when a late duplicate COMPLETE reply for slot 0 was isolated with no side effects. */
    bool simLateDuplicateIsolated_ {false};
    /** Total RIL/platform SetRadioProtocol submissions observed after completion and late duplicate. */
    size_t simCommandsIssued_ {0};
};

/**
 * @brief Backend driver contract connecting the member/route freeze scenario to real Legacy or Target entries.
 *
 * Implementations adapt real production objects for one test body without
 * duplicating business policy.
 */
class RadioProtocolMemberRouteFreezeScenarioDriver {
public:
    /** @brief Destroys the driver through its interface. */
    virtual ~RadioProtocolMemberRouteFreezeScenarioDriver() = default;
    /** @brief Starts Round 1 CHECK and verifies both member routes share one protocol session. */
    virtual RadioProtocolMemberPhaseObservation StartRoundCheck() = 0;
    /** @brief Delivers CHECK reply for slot 0 only and observes whether UPDATE is held back. */
    virtual RadioProtocolPartialMemberObservation DeliverPartialCheckMemberReply() = 0;
    /** @brief Delivers CHECK reply for slot 1 and verifies UPDATE emits both routes on the same session. */
    virtual RadioProtocolMemberPhaseObservation DeliverFinalCheckMemberReply() = 0;
    /** @brief Delivers UPDATE NOTIFY for slot 0 only and observes whether COMPLETE is held back. */
    virtual RadioProtocolPartialMemberObservation DeliverPartialUpdateMemberNotify() = 0;
    /** @brief Delivers UPDATE NOTIFY for slot 1 and verifies COMPLETE emits both routes on the same session. */
    virtual RadioProtocolMemberPhaseObservation DeliverFinalUpdateMemberNotify() = 0;
    /** @brief Delivers COMPLETE reply for slot 0 only and observes whether the round stays in-flight. */
    virtual RadioProtocolPartialMemberObservation DeliverPartialCompleteMemberReply() = 0;
    /** @brief Delivers COMPLETE reply for slot 1, then injects a late duplicate COMPLETE reply for slot 0. */
    virtual RadioProtocolMemberFreezeFinishObservation DeliverFinalCompleteAndLateDuplicate() = 0;

protected:
    RadioProtocolMemberRouteFreezeScenarioDriver() = default;
    RadioProtocolMemberRouteFreezeScenarioDriver(const RadioProtocolMemberRouteFreezeScenarioDriver &) = delete;
    RadioProtocolMemberRouteFreezeScenarioDriver &operator=(
        const RadioProtocolMemberRouteFreezeScenarioDriver &) = delete;
    RadioProtocolMemberRouteFreezeScenarioDriver(RadioProtocolMemberRouteFreezeScenarioDriver &&) = delete;
    RadioProtocolMemberRouteFreezeScenarioDriver &operator=(
        RadioProtocolMemberRouteFreezeScenarioDriver &&) = delete;
};

/**
 * @brief Formats member route and session verification for BehaviorTrace rows.
 * @param[in] observation Captured phase observation.
 * @return Stable textual summary compared across Legacy and Target traces.
 */
inline std::string FormatMemberRouteSummary(const RadioProtocolMemberPhaseObservation &observation)
{
    return std::string(observation.simDualMemberRoutesRecorded_ ? "slots=0,1" : "slots=mismatch") + " " +
        (observation.simSameRoundSession_ ? "same-session" : "session-mismatch");
}

/**
 * @brief Runs the shared dual-slot member/route freeze and protocol member count matching scenario.
 *
 * Expected values match real Legacy RadioProtocolController execution
 * (RealSimPrimary.MemberRoutesAndCountFreezeAcrossThreePhases).
 *
 * @param[in] side Backend under test (Legacy or Target).
 * @param[in,out] driver Backend driver wired to real production entries.
 */
inline void ExerciseRadioProtocolMemberRouteFreezeCompatibility(BehaviorSide side,
    RadioProtocolMemberRouteFreezeScenarioDriver &driver)
{
    BehaviorTrace trace(side);

    // Stage 1: Round 1 CHECK records both member routes under one protocol session.
    const auto checkStart = driver.StartRoundCheck();
    trace.Check("StartRoundCheck", "round1-check/commands-issued", "start-dual-member-check", "2",
        std::to_string(checkStart.simCommandsIssued_));
    trace.Check("StartRoundCheck", "round1-check/member-routes", "start-dual-member-check", "slots=0,1 same-session",
        FormatMemberRouteSummary(checkStart));

    // Stage 2: Replying for slot 0 alone must not advance to UPDATE before member count matches.
    const auto partialCheck = driver.DeliverPartialCheckMemberReply();
    trace.Check("DeliverPartialCheckMemberReply", "check-partial-member/phase-held", "reply-check-slot0-only", "held",
        partialCheck.simPhaseHeld_ ? "held" : "advanced");
    trace.Check("DeliverPartialCheckMemberReply", "check-partial-member/commands-issued", "reply-check-slot0-only", "2",
        std::to_string(partialCheck.simCommandsIssued_));

    // Stage 3: Final CHECK member reply matches protocol count and emits UPDATE for both frozen routes.
    const auto updateStart = driver.DeliverFinalCheckMemberReply();
    trace.Check("DeliverFinalCheckMemberReply", "check-complete-advances-update/commands-issued",
        "reply-check-slot1-final", "4",
        std::to_string(updateStart.simCommandsIssued_));
    trace.Check("DeliverFinalCheckMemberReply", "check-complete-advances-update/member-routes",
        "reply-check-slot1-final", "slots=0,1 same-session",
        FormatMemberRouteSummary(updateStart));

    // Stage 4: UPDATE NOTIFY for slot 0 alone must not advance to COMPLETE before member count matches.
    const auto partialUpdate = driver.DeliverPartialUpdateMemberNotify();
    trace.Check("DeliverPartialUpdateMemberNotify", "update-partial-member/phase-held",
        "notify-update-slot0-only", "held",
        partialUpdate.simPhaseHeld_ ? "held" : "advanced");
    trace.Check("DeliverPartialUpdateMemberNotify", "update-partial-member/commands-issued",
        "notify-update-slot0-only", "4",
        std::to_string(partialUpdate.simCommandsIssued_));

    // Stage 5: Final UPDATE NOTIFY matches protocol count and emits COMPLETE for both frozen routes.
    const auto completeStart = driver.DeliverFinalUpdateMemberNotify();
    trace.Check("DeliverFinalUpdateMemberNotify", "update-complete-advances-complete/commands-issued",
        "notify-update-slot1-final", "6",
        std::to_string(completeStart.simCommandsIssued_));
    trace.Check("DeliverFinalUpdateMemberNotify", "update-complete-advances-complete/member-routes",
        "notify-update-slot1-final",
        "slots=0,1 same-session", FormatMemberRouteSummary(completeStart));

    // Stage 6: COMPLETE reply for slot 0 alone must keep the round in-flight until slot 1 replies.
    const auto partialComplete = driver.DeliverPartialCompleteMemberReply();
    trace.Check("DeliverPartialCompleteMemberReply", "complete-partial-member/round-held",
        "reply-complete-slot0-only", "in-flight",
        partialComplete.simPhaseHeld_ ? "in-flight" : "finished");

    // Stage 7: Final COMPLETE reply swaps routing and isolates a late duplicate COMPLETE reply.
    const auto finish = driver.DeliverFinalCompleteAndLateDuplicate();
    const std::string finishSummary = std::string(finish.simRoundSucceeded_ ? "success" : "failed") + " " +
        (finish.simModemMapSwapped_ ? "swapped" : "unchanged");
    trace.Check("DeliverFinalCompleteAndLateDuplicate", "round1-finished/result-and-map",
        "reply-complete-slot1-final", "success swapped", finishSummary);
    const std::string lateSummary = std::string(finish.simLateDuplicateIsolated_ ? "isolated" : "corrupted") + " " +
        std::to_string(finish.simCommandsIssued_);
    trace.Check("DeliverFinalCompleteAndLateDuplicate", "round1-finished/late-duplicate-isolated",
        "deliver-late-duplicate-complete-slot0", "isolated 6",
        lateSummary);

    trace.Publish(0, RADIO_PROTOCOL_MEMBER_ROUTE_FREEZE_INPUTS);
}
} // namespace SimGuard

#endif // SIM_TEST_RADIO_PROTOCOL_MEMBER_ROUTE_FREEZE_COMPATIBILITY_SCENARIO_H
