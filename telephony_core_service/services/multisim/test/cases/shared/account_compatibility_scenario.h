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
 * Shared step order and observations of account behavior that depends on
 * earlier operations. Each backend supplies a driver around its real production
 * entries and a stateful store. The scenario owns the order, the observed
 * columns and the values recorded from Legacy; it contains no account rule.
 */
#ifndef SIM_TEST_ACCOUNT_COMPATIBILITY_SCENARIO_H
#define SIM_TEST_ACCOUNT_COMPATIBILITY_SCENARIO_H

#include <array>
#include <string>

#include "behavior_trace.h"

namespace SimGuard {
/** @brief Card used by the lifecycle scenario; reports use its name instead of a backend-specific account ID. */
struct LifecycleCard {
    const char *simName_;
    const char *simIccid_;
};

inline constexpr int NEIGHBOR_SLOT = 0;
inline constexpr int OBSERVED_SLOT = 1;
inline constexpr LifecycleCard g_simNeighborCard {"neighbor", "8900000000000000000"};
inline constexpr LifecycleCard g_simFirstCard {"first", "8900000000000000001"};
inline constexpr LifecycleCard g_simSecondCard {"second", "8900000000000000207"};
inline constexpr std::array<LifecycleCard, 3> g_simLifecycleCards {g_simNeighborCard, g_simFirstCard, g_simSecondCard};

/** @brief External operation applied before one observation checkpoint. */
enum class LifecycleAction { None, Insert, Remove, Reload };

/** @brief One checkpoint with the Legacy value of every observed column. */
struct AccountLifecycleStep {
    const char *simName_;
    LifecycleAction simAction_;
    int simSlot_;
    LifecycleCard simCard_;
    /** Columns follow ObserveAccountColumns. */
    std::array<const char *, 7> simExpected_;
};

/**
 * @brief Card insertion, removal, same-slot replacement, return of a known card and reload.
 *
 * Legacy clears a removed card through RefreshData: ForgetAllData writes the
 * store, then both caches are read again. Queries after that must not return the
 * previous account, and the neighbor slot must keep its own.
 */
inline constexpr AccountLifecycleStep g_simAccountLifecycle[] = {
    {"empty-store", LifecycleAction::None, 0, g_simNeighborCard, {
        "neighbor:no-account first:no-account second:no-account", "none", "no-card",
        "no-card", "none", "no-card",
        "neighbor:no-row first:no-row second:no-row"}},
    {"neighbor-inserted", LifecycleAction::Insert, NEIGHBOR_SLOT, g_simNeighborCard, {
        "neighbor:0 first:no-account second:no-account", "none", "no-card",
        "[neighbor@0]", "neighbor", "success neighbor active=1",
        "neighbor:0/1/1 first:no-row second:no-row"}},
    {"first-inserted", LifecycleAction::Insert, OBSERVED_SLOT, g_simFirstCard, {
        "neighbor:0 first:1 second:no-account", "first", "success first active=1",
        "[neighbor@0 first@1]", "neighbor", "success neighbor active=1",
        "neighbor:0/1/1 first:1/1/2 second:no-row"}},
    {"first-reloaded", LifecycleAction::Reload, 0, g_simFirstCard, {
        "neighbor:0 first:1 second:no-account", "first", "success first active=1",
        "[neighbor@0 first@1]", "neighbor", "success neighbor active=1",
        "neighbor:0/1/1 first:1/1/2 second:no-row"}},
    {"first-removed", LifecycleAction::Remove, OBSERVED_SLOT, g_simFirstCard, {
        "neighbor:0 first:-1 second:no-account", "none", "no-card",
        "[neighbor@0]", "neighbor", "success neighbor active=1",
        "neighbor:0/1/1 first:-1/1/-1 second:no-row"}},
    {"removal-reloaded", LifecycleAction::Reload, 0, g_simFirstCard, {
        "neighbor:0 first:-1 second:no-account", "none", "no-card",
        "[neighbor@0]", "neighbor", "success neighbor active=1",
        "neighbor:0/1/1 first:-1/1/-1 second:no-row"}},
    {"second-in-same-slot", LifecycleAction::Insert, OBSERVED_SLOT, g_simSecondCard, {
        "neighbor:0 first:-1 second:1", "second", "success second active=1",
        "[neighbor@0 second@1]", "neighbor", "success neighbor active=1",
        "neighbor:0/1/1 first:-1/1/-1 second:1/1/2"}},
    {"replacement-reloaded", LifecycleAction::Reload, 0, g_simSecondCard, {
        "neighbor:0 first:-1 second:1", "second", "success second active=1",
        "[neighbor@0 second@1]", "neighbor", "success neighbor active=1",
        "neighbor:0/1/1 first:-1/1/-1 second:1/1/2"}},
    {"second-removed", LifecycleAction::Remove, OBSERVED_SLOT, g_simSecondCard, {
        "neighbor:0 first:-1 second:-1", "none", "no-card",
        "[neighbor@0]", "neighbor", "success neighbor active=1",
        "neighbor:0/1/1 first:-1/1/-1 second:-1/1/-1"}},
    {"first-returned", LifecycleAction::Insert, OBSERVED_SLOT, g_simFirstCard, {
        "neighbor:0 first:1 second:-1", "first", "success first active=1",
        "[neighbor@0 first@1]", "neighbor", "success neighbor active=1",
        "neighbor:0/1/1 first:1/1/2 second:-1/1/-1"}},
    {"neighbor-removed", LifecycleAction::Remove, NEIGHBOR_SLOT, g_simNeighborCard, {
        "neighbor:-1 first:1 second:-1", "first", "success first active=1",
        "[first@1]", "none", "no-card",
        "neighbor:-1/1/-1 first:1/1/2 second:-1/1/-1"}},
};

/** @brief Digest of the reviewed lifecycle operations. */
inline constexpr uint64_t ACCOUNT_LIFECYCLE_INPUTS = 10047920031543032498ULL;

/**
 * @brief Runs the account lifecycle through one backend and compares every checkpoint.
 *
 * The driver provides Apply(step), returning whether the production operation
 * reported success, and these reads, each through the public query of its backend:
 * ReadSlot(card) for identity to slot, ReadIdentity(slot) for slot to card name,
 * ReadLookup(slot) for the query result, ReadActive() for the active list, and
 * ReadStored(card) for the persisted slot, activation and label.
 *
 * @param[in] side Backend that owns @p driver.
 * @param[in,out] driver Backend adapter; keeps its production objects alive for the whole scenario.
 */
template<class Driver>
void ExerciseAccountLifecycleCompatibility(BehaviorSide side, Driver &driver)
{
    BehaviorTrace trace(side);
    std::string operations;
    for (const auto &step : g_simAccountLifecycle) {
        ASSERT_TRUE(driver.Apply(step)) << step.simName_;
        operations += (operations.empty() ? "" : " > ") + std::string(step.simName_);
        const std::string slots = "neighbor:" + driver.ReadSlot(g_simNeighborCard) + " first:" +
            driver.ReadSlot(g_simFirstCard) + " second:" + driver.ReadSlot(g_simSecondCard);
        std::string stored;
        for (const auto &card : g_simLifecycleCards) {
            stored += (stored.empty() ? "" : " ") + std::string(card.simName_) + ":" + driver.ReadStored(card);
        }
        const std::array<std::pair<const char *, std::string>, 7> columns {{
            {"slot-of-identity", slots},
            {"identity-in-slot", driver.ReadIdentity(OBSERVED_SLOT)},
            {"lookup-in-slot", driver.ReadLookup(OBSERVED_SLOT)},
            {"active-accounts", driver.ReadActive()},
            {"neighbor-identity", driver.ReadIdentity(NEIGHBOR_SLOT)},
            {"neighbor-lookup", driver.ReadLookup(NEIGHBOR_SLOT)},
            {"stored-rows", stored},
        }};
        for (size_t index = 0; index < columns.size(); ++index) {
            constexpr const char *sources[] = {
                "ReadSlot", "ReadIdentity", "ReadLookup", "ReadActive", "ReadIdentity", "ReadLookup", "ReadStored"};
            trace.Check(sources[index], std::string(step.simName_) + "/" + columns[index].first, operations,
                step.simExpected_[index], columns[index].second);
        }
    }
    trace.Publish(0, ACCOUNT_LIFECYCLE_INPUTS);
}

/** @brief Digests of the reviewed inputs; a changed operation must be reviewed before its digest is updated. */
inline constexpr uint64_t DENSE_METADATA_INPUTS = 13873511982776369382ULL;
inline constexpr uint64_t HISTORICAL_MISSING_INPUTS = 6995511888917748519ULL;
inline constexpr uint64_t CARD_PRESENCE_INPUTS = 16583794665983324077ULL;

/** @brief One metadata operation and the Legacy value of every observed column. */
struct AccountMetadataStep {
    const char *simName_;
    /** Name to write; null performs a reload of both account views instead. */
    const char *simNewName_;
    bool simRejectWrite_;
    /** Result, stored row, Current view, Historical view and neighbor. */
    std::array<const char *, 5> simExpected_;
};

/** @brief Name writes whose account identity is inside the Legacy Historical array. */
inline constexpr AccountMetadataStep g_simDenseMetadata[] = {
    {"name-written", "alpha", false, {"success", "alpha", "alpha", "alpha", "neighbor name / neighbor name"}},
    {"name-reloaded", nullptr, false, {"reloaded", "alpha", "alpha", "alpha", "neighbor name / neighbor name"}},
    {"name-repeated", "alpha", false, {"success", "alpha", "alpha", "alpha", "neighbor name / neighbor name"}},
    {"write-rejected", "beta", true, {"write-failed", "alpha", "alpha", "alpha", "neighbor name / neighbor name"}},
    {"rejection-reloaded", nullptr, false,
        {"reloaded", "alpha", "alpha", "alpha", "neighbor name / neighbor name"}},
    {"write-recovered", "gamma", false, {"success", "gamma", "gamma", "gamma", "neighbor name / neighbor name"}},
    {"recovery-reloaded", nullptr, false,
        {"reloaded", "gamma", "gamma", "gamma", "neighbor name / neighbor name"}},
};

/**
 * @brief Name writes whose account has no Historical entry that the writer can address.
 *
 * Legacy reaches this state with an account ID beyond the Historical array size.
 * LD-01 separates sparse identity from a missing Historical entry. These Legacy rows
 * record facts and cannot support a compatibility claim.
 */
inline constexpr AccountMetadataStep g_simHistoricalMissingMetadata[] = {
    {"name-written", "alpha", false,
        {"historical-missing", "alpha", "alpha", "unavailable", "neighbor name / neighbor name"}},
    {"name-written-again", "beta", false,
        {"historical-missing", "beta", "beta", "unavailable", "neighbor name / neighbor name"}},
    {"write-rejected", "gamma", true,
        {"write-failed", "beta", "beta", "unavailable", "neighbor name / neighbor name"}},
};

/**
 * @brief Runs account name writes and compares the persisted row with both account views.
 *
 * The driver provides WriteName(slot, name), RejectWrites(enabled), ReloadViews()
 * and the reads ReadStoredName(card), ReadCurrentName(slot) and ReadHistoricalName(card).
 *
 * @param[in] side Backend that owns @p driver.
 * @param[in,out] driver Backend adapter with the neighbor and first card already accepted.
 * @param[in] steps Operations with recorded Legacy values.
 * @param[in] status Whether a contract or recorded Legacy behavior decides these rows.
 * @param[in] inputDigest Digest of the reviewed operations of @p steps.
 */
template<class Driver, size_t Count>
void ExerciseAccountMetadataCompatibility(BehaviorSide side, Driver &driver, const AccountMetadataStep (&steps)[Count],
    BehaviorStatus status, uint64_t inputDigest)
{
    BehaviorTrace trace(side);
    driver.WriteName(NEIGHBOR_SLOT, "neighbor name");
    std::string operations;
    for (const auto &step : steps) {
        std::string result = "reloaded";
        if (step.simNewName_) {
            driver.RejectWrites(step.simRejectWrite_);
            result = driver.WriteName(OBSERVED_SLOT, step.simNewName_);
            driver.RejectWrites(false);
        } else {
            ASSERT_TRUE(driver.ReloadViews()) << step.simName_;
        }
        operations += (operations.empty() ? "" : " > ") + std::string(step.simName_);
        const std::array<std::pair<const char *, std::string>, 5> columns {{
            {"result", result},
            {"stored-name", driver.ReadStoredName(g_simFirstCard)},
            {"current-name", driver.ReadCurrentName(OBSERVED_SLOT)},
            {"historical-name", driver.ReadHistoricalName(g_simFirstCard)},
            {"neighbor-names",
                driver.ReadStoredName(g_simNeighborCard) + " / " + driver.ReadCurrentName(NEIGHBOR_SLOT)},
        }};
        for (size_t index = 0; index < columns.size(); ++index) {
            constexpr const char *sources[] = {
                "WriteName/ReloadViews", "ReadStoredName", "ReadCurrentName",
                    "ReadHistoricalName", "ReadStoredName/ReadCurrentName"};
            trace.Check(sources[index], std::string(step.simName_) + "/" + columns[index].first, operations,
                step.simExpected_[index], columns[index].second, status);
        }
    }
    trace.Publish(0, inputDigest);
}

/** @brief Physical card and identity state applied before a presence checkpoint. */
enum class PresenceState { Absent, PresentWithoutIdentity, PresentWithAccount };

/** @brief One slot state and the Legacy value of every presence-dependent query. */
struct CardPresenceStep {
    const char *simName_;
    PresenceState simState_;
    /** Card presence, identity in slot and account lookup. */
    std::array<const char *, 3> simExpected_;
};

/**
 * @brief Separates a physically present card from an assembled slot and from an accepted account.
 *
 * Both slots have their managers assembled in every step. Only the card and its
 * identity change, so an implementation that answers from slot assembly cannot pass.
 * The neighbor account is loaded first, because the Legacy lookup result also
 * depends on whether any account has filled the cache.
 */
inline constexpr CardPresenceStep g_simCardPresence[] = {
    {"assembled-without-card", PresenceState::Absent, {"absent", "none", "no-card"}},
    {"card-without-identity", PresenceState::PresentWithoutIdentity, {"present", "none", "not-loaded"}},
    {"unidentified-card-removed", PresenceState::Absent, {"absent", "none", "no-card"}},
    {"card-with-account", PresenceState::PresentWithAccount, {"present", "first", "success first active=1"}},
    {"account-card-removed", PresenceState::Absent, {"absent", "none", "no-card"}},
};

/**
 * @brief Compares presence-dependent queries with the physical card state.
 *
 * @param[in] side Backend that owns @p driver.
 * @param[in,out] driver Adapter with SetPresence(slot, state), ReadPresence(slot),
 * ReadIdentity(slot) and ReadLookup(slot).
 */
template<class Driver>
void ExerciseCardPresenceCompatibility(BehaviorSide side, Driver &driver)
{
    BehaviorTrace trace(side);
    std::string operations;
    for (const auto &step : g_simCardPresence) {
        ASSERT_TRUE(driver.SetPresence(OBSERVED_SLOT, step.simState_)) << step.simName_;
        operations += (operations.empty() ? "" : " > ") + std::string(step.simName_);
        trace.Check("ReadPresence", std::string(step.simName_) + "/has-card", operations, step.simExpected_[0],
            driver.ReadPresence(OBSERVED_SLOT));
        trace.Check("ReadIdentity", std::string(step.simName_) + "/identity-in-slot", operations, step.simExpected_[1],
            driver.ReadIdentity(OBSERVED_SLOT));
        trace.Check("ReadLookup", std::string(step.simName_) + "/lookup-in-slot", operations, step.simExpected_[2],
            driver.ReadLookup(OBSERVED_SLOT));
    }
    trace.Publish(0, CARD_PRESENCE_INPUTS);
}
} // namespace SimGuard
#endif // SIM_TEST_ACCOUNT_COMPATIBILITY_SCENARIO_H
