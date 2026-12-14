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
// TARGET ARCHITECTURE SKELETON / PROPOSED: 仅接入 testonly 骨架构建，尚未接入生产，未转移写权。
// Design: docs/SIM_Target_Architecture_Design_v1.2.md §4.3、§10.1。
// 未定义的方法有意仅保留声明；不提供伪成功或可执行设备路径。
/** @file Implements versioned Account projection mutation and stale-read-safe reload merging. */

#include "account/account_registry.h"
#include <algorithm>
#include <limits>
#include <set>

namespace OHOS::Telephony::MultiSim {
namespace {
/** @brief Checks an exact non-exhausted revision match before it is advanced. */
bool MayAdvance(uint64_t current, uint64_t expected)
{
    return current == expected && current != std::numeric_limits<uint64_t>::max();
}
/** @brief Reports whether all retired field revisions can be advanced after removal. */
bool MayRecreate(const SimAccountFieldRevisions &retired)
{
    const auto maximum = std::numeric_limits<uint64_t>::max();
    return retired.simName_ != maximum && retired.simNumber_ != maximum && retired.simActive_ != maximum &&
        retired.simLabel_ != maximum && retired.simImsPreference_ != maximum && retired.simPosition_ != maximum;
}
/** @brief Places a recreated projection strictly after all retained retired revisions. */
void ContinueAfterRemoval(SimAccountFieldRevisions &revisions, const SimAccountFieldRevisions &retired)
{
    revisions.simName_ = std::max(revisions.simName_, retired.simName_ + 1);
    revisions.simNumber_ = std::max(revisions.simNumber_, retired.simNumber_ + 1);
    revisions.simActive_ = std::max(revisions.simActive_, retired.simActive_ + 1);
    revisions.simLabel_ = std::max(revisions.simLabel_, retired.simLabel_ + 1);
    revisions.simImsPreference_ = std::max(revisions.simImsPreference_, retired.simImsPreference_ + 1);
    revisions.simPosition_ = std::max(revisions.simPosition_, retired.simPosition_ + 1);
}
} // namespace

/** @brief Returns an independent value copy so callers cannot mutate registry ownership state. */
std::optional<SimAccountRecord> SimAccountRegistry::Read(SimSubscriptionId subscription) const
{
    auto account = simAccounts_.find(subscription);
    return account == simAccounts_.end() ? std::nullopt : std::optional<SimAccountRecord>(account->second);
}

/** @brief Copies every accepted account without exposing registry iterators. */
std::vector<SimAccountRecord> SimAccountRegistry::ReadAll() const
{
    std::vector<SimAccountRecord> accounts;
    accounts.reserve(simAccounts_.size());
    for (const auto &[subscription, account] : simAccounts_) {
        (void)subscription;
        accounts.push_back(account);
    }
    return accounts;
}

/** @brief Clears all accepted account rows for the legacy ForgetAllData full-clear boundary. */
void SimAccountRegistry::Clear()
{
    simAccounts_.clear();
}

/** @brief Performs sparse-key ICCID lookup while preserving provider-assigned identity. */
std::optional<SimSubscriptionId> SimAccountRegistry::FindByIccid(const std::string &iccid) const
{
    for (const auto &[subscription, account] : simAccounts_) {
        if (account.simIccid_ == iccid) { return subscription; }
    }
    return std::nullopt;
}

/** @brief Selects the mutable projection corresponding to the requested read view. */
std::optional<SimAccountProjection> &SimAccountRegistry::Projection(SimAccountRecord &record, SimAccountReadView view)
{
    return view == SimAccountReadView::Current ? record.simCurrent_ : record.simHistorical_;
}

/** @brief Returns one projection as a value without exposing internal optional storage. */
std::optional<SimAccountProjection> SimAccountRegistry::ReadProjection(SimSubscriptionId subscription, SimAccountReadView view) const
{
    auto account = simAccounts_.find(subscription);
    if (account == simAccounts_.end()) {
        return std::nullopt;
    }
    return view == SimAccountReadView::Current ? account->second.simCurrent_ : account->second.simHistorical_;
}

/**
 * @brief Imports a new account while retaining monotonic revisions after prior removal.
 *
 * A nonzero identity and unused subscription are required. Existing retired
 * revisions are applied only to newly imported projections.
 */
SimAccountAcceptance SimAccountRegistry::AcceptDiscoveredAccount(const SimAccountRecord &account)
{
    if (account.simIdentityRevision_ == 0 || simAccounts_.find(account.simSubscription_) != simAccounts_.end()) {
        return SimAccountAcceptance::ChangedInputs;
    }
    auto imported = account;
    for (const auto view : {SimAccountReadView::Current, SimAccountReadView::Historical}) {
        auto &projection = Projection(imported, view);
        const auto retired = simRetiredFieldRevisions_[view].find(account.simSubscription_);
        if (projection && retired != simRetiredFieldRevisions_[view].end()) {
            if (!MayRecreate(retired->second)) { return SimAccountAcceptance::ChangedInputs; }
            ContinueAfterRemoval(projection->simRevisions_, retired->second);
        }
    }
    simAccounts_.emplace(account.simSubscription_, std::move(imported));
    if (account.simCurrent_) { simMembershipVersions_[SimAccountReadView::Current][account.simSubscription_] = ++simMembershipClock_; }
    if (account.simHistorical_) { simMembershipVersions_[SimAccountReadView::Historical][account.simSubscription_] = ++simMembershipClock_; }
    return SimAccountAcceptance::Accepted;
}

/**
 * @brief Prepares and atomically publishes a discovery account update.
 *
 * Existing records are changed only for discovery-owned active, position, and
 * optional label fields. All allocating map nodes and protection objects are
 * constructed before the first visible replacement.
 */
SimAccountAcceptance SimAccountRegistry::PublishDiscovery(SimAccountRecord account, bool rewriteLabel,
    std::optional<SimStorePosition> position)
{
    const auto found = simAccounts_.find(account.simSubscription_);
    if (account.simIdentityRevision_ == 0 || (found != simAccounts_.end() && found->second.simIccid_ != account.simIccid_)) {
        return SimAccountAcceptance::ChangedInputs;
    }
    const auto sameIccid = FindByIccid(account.simIccid_);
    if (sameIccid && !(*sameIccid == account.simSubscription_)) { return SimAccountAcceptance::ChangedInputs; }
    auto prepared = found == simAccounts_.end() ? account : found->second;
    uint64_t nextClock = simMembershipClock_;
    std::map<SimSubscriptionId, uint64_t> currentNode;
    std::map<SimSubscriptionId, uint64_t> historicalNode;
    std::array<std::map<SimSubscriptionId, Membership>, 2> protectionNodes;
    for (auto view : {SimAccountReadView::Current, SimAccountReadView::Historical}) {
        auto &input = Projection(account, view);
        if (!input) { continue; }
        if (nextClock == std::numeric_limits<uint64_t>::max()) { return SimAccountAcceptance::ChangedInputs; }
        auto &output = Projection(prepared, view);
        if (found == simAccounts_.end() || !output) {
            output = std::move(input);
            const auto retired = simRetiredFieldRevisions_[view].find(account.simSubscription_);
            if (retired != simRetiredFieldRevisions_[view].end()) {
                if (!MayRecreate(retired->second)) { return SimAccountAcceptance::ChangedInputs; }
                ContinueAfterRemoval(output->simRevisions_, retired->second);
            }
        } else {
            auto &current = *output;
            auto &versions = current.simRevisions_;
            if (current.simActive_ != input->simActive_) {
                if (!MayAdvance(versions.simActive_, versions.simActive_)) { return SimAccountAcceptance::ChangedInputs; }
                current.simActive_ = input->simActive_;
                ++versions.simActive_;
            }
            if (!(current.simLegacyPosition_ == input->simLegacyPosition_)) {
                if (!MayAdvance(versions.simPosition_, versions.simPosition_)) {
                    return SimAccountAcceptance::ChangedInputs;
                }
                current.simLegacyPosition_ = input->simLegacyPosition_;
                ++versions.simPosition_;
            }
            if (rewriteLabel && current.simLegacyLabel_ != input->simLegacyLabel_) {
                if (!MayAdvance(versions.simLabel_, versions.simLabel_)) { return SimAccountAcceptance::ChangedInputs; }
                current.simLegacyLabel_ = input->simLegacyLabel_;
                ++versions.simLabel_;
            }
        }
        // Only reserve the touched member, including reaffirmation with unchanged fields.
        simMembershipVersions_.try_emplace(view);
        auto &node = view == SimAccountReadView::Current ? currentNode : historicalNode;
        node.emplace(account.simSubscription_, ++nextClock);
        auto &protection = simReloadMembers_[view];
        const auto old = protection.find(account.simSubscription_);
        auto member = old == protection.end() ? Membership {} : old->second;
        if (!member.simContinuousSince_) { member.simContinuousSince_ = nextClock; }
        member.simIccid_ = account.simIccid_;
        member.simProtection_.Set(position);
        const unsigned written = ReloadPosition | ReloadActive | (rewriteLabel ? ReloadLabel : 0);
        for (size_t field = 0; field < member.simFields_.size(); ++field) {
            if (written & (1U << field)) { member.simFields_[field].Set(position); }
        }
        protectionNodes[view == SimAccountReadView::Historical].emplace(account.simSubscription_, std::move(member));
    }
    std::map<SimSubscriptionId, SimAccountRecord> node;
    node.emplace(account.simSubscription_, std::move(prepared));

    // Account/member maps use primitive subscription comparisons. Inserting prepared nodes cannot allocate.
    if (found != simAccounts_.end()) { simAccounts_.erase(found); }
    simAccounts_.insert(node.extract(node.begin()));
    for (auto view : {SimAccountReadView::Current, SimAccountReadView::Historical}) {
        auto &preparedNode = view == SimAccountReadView::Current ? currentNode : historicalNode;
        if (preparedNode.empty()) { continue; }
        auto &members = simMembershipVersions_.find(view)->second;
        members.erase(account.simSubscription_);
        members.insert(preparedNode.extract(preparedNode.begin()));
        auto &preparedProtection = protectionNodes[view == SimAccountReadView::Historical];
        auto &protection = simReloadMembers_.find(view)->second;
        protection.erase(account.simSubscription_);
        protection.insert(preparedProtection.extract(preparedProtection.begin()));
    }
    simMembershipClock_ = nextClock;
    return SimAccountAcceptance::Accepted;
}

/** @brief Advances the number revision only when the original field still matches. */
SimAccountAcceptance SimAccountRegistry::AcceptNumberVisibility(SimSubscriptionId subscription, SimAccountReadView view,
    uint64_t expectedNumberRevision, const std::u16string &number)
{
    auto account = simAccounts_.find(subscription);
    if (account == simAccounts_.end()) {
        return SimAccountAcceptance::MissingAccount;
    }
    auto &projection = Projection(account->second, view);
    if (!projection) {
        return SimAccountAcceptance::MissingProjection;
    }
    if (!MayAdvance(projection->simRevisions_.simNumber_, expectedNumberRevision)) {
        return SimAccountAcceptance::ChangedInputs;
    }
    projection->simDisplayNumber_ = number;
    ++projection->simRevisions_.simNumber_;
    return SimAccountAcceptance::Accepted;
}

/** @brief Advances the active revision only when its original value generation matches. */
SimAccountAcceptance SimAccountRegistry::AcceptActiveProjection(SimSubscriptionId subscription, SimAccountReadView view,
    uint64_t expectedActiveRevision, bool active)
{
    auto account = simAccounts_.find(subscription);
    if (account == simAccounts_.end()) {
        return SimAccountAcceptance::MissingAccount;
    }
    auto &projection = Projection(account->second, view);
    if (!projection) {
        return SimAccountAcceptance::MissingProjection;
    }
    if (!MayAdvance(projection->simRevisions_.simActive_, expectedActiveRevision)) {
        return SimAccountAcceptance::ChangedInputs;
    }
    projection->simActive_ = active;
    ++projection->simRevisions_.simActive_;
    return SimAccountAcceptance::Accepted;
}

/** @brief Accepts a display-name value with idempotent-value revision protection. */
SimAccountAcceptance SimAccountRegistry::AcceptDisplayName(SimSubscriptionId subscription, SimAccountReadView view,
    uint64_t expectedNameRevision, const std::u16string &name)
{
    auto account = simAccounts_.find(subscription);
    if (account == simAccounts_.end()) {
        return SimAccountAcceptance::MissingAccount;
    }
    auto &projection = Projection(account->second, view);
    if (!projection) {
        return SimAccountAcceptance::MissingProjection;
    }
    if (projection->simDisplayName_ == name) {
        return projection->simRevisions_.simName_ == expectedNameRevision ?
            SimAccountAcceptance::Accepted : SimAccountAcceptance::ChangedInputs;
    }
    if (!MayAdvance(projection->simRevisions_.simName_, expectedNameRevision)) {
        return SimAccountAcceptance::ChangedInputs;
    }
    projection->simDisplayName_ = name;
    ++projection->simRevisions_.simName_;
    return SimAccountAcceptance::Accepted;
}

/** @brief Accepts a label with idempotent-value revision protection. */
SimAccountAcceptance SimAccountRegistry::AcceptLabel(SimSubscriptionId subscription, SimAccountReadView view,
    uint64_t expectedLabelRevision, int32_t legacyLabel)
{
    auto account = simAccounts_.find(subscription);
    if (account == simAccounts_.end()) {
        return SimAccountAcceptance::MissingAccount;
    }
    auto &projection = Projection(account->second, view);
    if (!projection) {
        return SimAccountAcceptance::MissingProjection;
    }
    if (projection->simLegacyLabel_ == legacyLabel) {
        return projection->simRevisions_.simLabel_ == expectedLabelRevision ?
            SimAccountAcceptance::Accepted : SimAccountAcceptance::ChangedInputs;
    }
    if (!MayAdvance(projection->simRevisions_.simLabel_, expectedLabelRevision)) {
        return SimAccountAcceptance::ChangedInputs;
    }
    projection->simLegacyLabel_ = legacyLabel;
    ++projection->simRevisions_.simLabel_;
    return SimAccountAcceptance::Accepted;
}

/** @brief Advances IMS write visibility without creating a fabricated cached value. */
SimAccountAcceptance SimAccountRegistry::ConfirmImsPreferenceWrite(SimSubscriptionId subscription, SimAccountReadView view,
    uint64_t expectedImsRevision)
{
    auto account = simAccounts_.find(subscription);
    if (account == simAccounts_.end()) { return SimAccountAcceptance::MissingAccount; }
    auto &projection = Projection(account->second, view);
    if (!projection) { return SimAccountAcceptance::MissingProjection; }
    if (!MayAdvance(projection->simRevisions_.simImsPreference_, expectedImsRevision)) {
        return SimAccountAcceptance::ChangedInputs;
    }
    // SaveImsSwitch never publishes a value to either account cache.
    ++projection->simRevisions_.simImsPreference_;
    return SimAccountAcceptance::Accepted;
}

/** @brief Accepts an observed IMS preference at its expected field generation. */
SimAccountAcceptance SimAccountRegistry::AcceptImsPreference(SimSubscriptionId subscription, SimAccountReadView view,
    uint64_t expectedImsRevision, int32_t preference)
{
    auto account = simAccounts_.find(subscription);
    if (account == simAccounts_.end()) {
        return SimAccountAcceptance::MissingAccount;
    }
    auto &projection = Projection(account->second, view);
    if (!projection) {
        return SimAccountAcceptance::MissingProjection;
    }
    if (!MayAdvance(projection->simRevisions_.simImsPreference_, expectedImsRevision)) {
        return SimAccountAcceptance::ChangedInputs;
    }
    projection->simImsPreference_ = preference;
    ++projection->simRevisions_.simImsPreference_;
    return SimAccountAcceptance::Accepted;
}

/**
 * @brief Merges a selected field mask into one existing or newly observed projection.
 *
 * An existing projection accepts each independent field revision separately. A
 * recreated projection starts from the retained retired revisions.
 */
SimAccountReloadAcceptance SimAccountRegistry::AcceptReloadProjection(SimSubscriptionId subscription, SimAccountReadView view,
    uint64_t expectedIdentityRevision, const SimAccountFieldRevisions &expected, const SimAccountProjection &loaded,
    uint8_t allowedFields)
{
    SimAccountReloadAcceptance accepted;
    auto account = simAccounts_.find(subscription);
    if (account == simAccounts_.end() || account->second.simIdentityRevision_ != expectedIdentityRevision) {
        return accepted;
    }
    accepted.simIdentityAccepted_ = true;
    auto &projection = Projection(account->second, view);
    const bool created = !projection;
    const auto retired = simRetiredFieldRevisions_[view].find(subscription);
    if (!projection) {
        if (expected.simName_ != 0 || expected.simNumber_ != 0 || expected.simActive_ != 0 ||
            expected.simLabel_ != 0 || expected.simImsPreference_ != 0 || expected.simPosition_ != 0) {
            return accepted;
        }
        if (retired != simRetiredFieldRevisions_[view].end() && !MayRecreate(retired->second)) {
            return accepted;
        }
        projection.emplace();
    }
    if ((allowedFields & ReloadName) && MayAdvance(projection->simRevisions_.simName_, expected.simName_)) {
        if (created || projection->simDisplayName_ != loaded.simDisplayName_) {
            projection->simDisplayName_ = loaded.simDisplayName_;
            ++projection->simRevisions_.simName_;
        }
        accepted.simNameAccepted_ = true;
    }
    if ((allowedFields & ReloadNumber) && MayAdvance(projection->simRevisions_.simNumber_, expected.simNumber_)) {
        if (created || projection->simDisplayNumber_ != loaded.simDisplayNumber_) {
            projection->simDisplayNumber_ = loaded.simDisplayNumber_;
            ++projection->simRevisions_.simNumber_;
        }
        accepted.simNumberAccepted_ = true;
    }
    if ((allowedFields & ReloadActive) && MayAdvance(projection->simRevisions_.simActive_, expected.simActive_)) {
        if (created || projection->simActive_ != loaded.simActive_) {
            projection->simActive_ = loaded.simActive_;
            ++projection->simRevisions_.simActive_;
        }
        accepted.simActiveAccepted_ = true;
    }
    if ((allowedFields & ReloadLabel) && MayAdvance(projection->simRevisions_.simLabel_, expected.simLabel_)) {
        if (created || projection->simLegacyLabel_ != loaded.simLegacyLabel_) {
            projection->simLegacyLabel_ = loaded.simLegacyLabel_;
            ++projection->simRevisions_.simLabel_;
        }
        accepted.simLabelAccepted_ = true;
    }
    if ((allowedFields & ReloadIms) && MayAdvance(projection->simRevisions_.simImsPreference_, expected.simImsPreference_)) {
        if (created || projection->simImsPreference_ != loaded.simImsPreference_) {
            projection->simImsPreference_ = loaded.simImsPreference_;
            ++projection->simRevisions_.simImsPreference_;
        }
        accepted.simImsAccepted_ = true;
    }
    if ((allowedFields & ReloadPosition) && MayAdvance(projection->simRevisions_.simPosition_, expected.simPosition_)) {
        const bool samePosition = (!projection->simLegacyPosition_ && !loaded.simLegacyPosition_) ||
            (projection->simLegacyPosition_ && loaded.simLegacyPosition_ &&
                *projection->simLegacyPosition_ == *loaded.simLegacyPosition_);
        if (created || !samePosition) {
            projection->simLegacyPosition_ = loaded.simLegacyPosition_;
            ++projection->simRevisions_.simPosition_;
        }
        accepted.simPositionAccepted_ = true;
    }
    if (created && retired != simRetiredFieldRevisions_[view].end()) {
        ContinueAfterRemoval(projection->simRevisions_, retired->second);
    }
    return accepted;
}
/** @brief Creates empty protection members for both views before external I/O. */
void SimAccountRegistry::ReserveReloadFieldProtection(SimSubscriptionId id)
{
    simReloadMembers_[SimAccountReadView::Current].try_emplace(id);
    simReloadMembers_[SimAccountReadView::Historical].try_emplace(id);
}

/** @brief Marks each selected field with the provider image that now covers it. */
void SimAccountRegistry::ProtectReloadFields(SimSubscriptionId id, SimAccountReadView view, uint8_t fields,
    std::optional<SimStorePosition> position)
{
    auto &member = simReloadMembers_[view][id];
    for (size_t field = 0; field < member.simFields_.size(); ++field) {
        if (fields & (1U << field)) { member.simFields_[field].Set(position); }
    }
}

/** @brief Applies discovery membership and field protection after confirmed publication. */
void SimAccountRegistry::ProtectDiscovery(SimSubscriptionId id, bool current, bool label,
    std::optional<SimStorePosition> position)
{
    const auto &account = simAccounts_.at(id);
    for (const auto view : {SimAccountReadView::Current, SimAccountReadView::Historical}) {
        if (view == SimAccountReadView::Current && !current) { continue; }
        auto &member = simReloadMembers_[view][id];
        member.simIccid_ = account.simIccid_;
        if (!member.simContinuousSince_) {
            const auto version = simMembershipVersions_[view].find(id);
            if (version == simMembershipVersions_[view].end()) { continue; }
            member.simContinuousSince_ = version->second;
        }
        member.simProtection_.Set(position);
        ProtectReloadFields(id, view, ReloadPosition | ReloadActive | (label ? ReloadLabel : 0), position);
    }
}

/** @brief Issues an independent, monotonic reload ticket from the selected view snapshot. */
SimAccountReloadTicket SimAccountRegistry::BeginReload(SimAccountReadView view)
{
    auto &issued = simIssuedLoads_[view];
    if (issued == std::numeric_limits<uint64_t>::max()) { return {view, 0, 0, {}}; }
    SimAccountReloadTicket ticket {view, issued + 1, simMembershipClock_, {}};
    for (const auto &[id, account] : simAccounts_) {
        const auto projection = ReadProjection(id, view);
        if (projection) { ticket.simExpected_.emplace(id, SimAccountReloadInput {account.simIdentityRevision_, projection->simRevisions_}); }
    }
    issued = ticket.simAttempt_;
    return ticket;
}

/**
 * @brief Validates and conditionally publishes an entire account reload candidate.
 *
 * Validation rejects duplicates, identity reuse, incomplete masks, stale
 * attempts, and conflicting store images. The merge then protects pending and
 * newer fields while independently accepting unaffected columns and valid
 * membership removals. The live maps are swapped only after the candidate and
 * all result accounting are complete.
 *
 * @note The function prepares private candidate containers; they are never a
 *       second authoritative read source visible outside the commit domain.
 */
SimAccountReloadResult SimAccountRegistry::AcceptReload(const SimAccountReloadTicket &ticket, bool isCompleteSnapshot,
    const std::vector<SimAccountRecord> &loaded, const std::vector<uint8_t> &validFields,
    const std::optional<SimAccountLoadImage> &image, const std::vector<SimAccountReloadPending> &pending,
    bool hasPendingDiscoveries, SimAccountRemovalEvidencePolicy removalEvidencePolicy)
{
    SimAccountReloadResult result;
    if (ticket.simAttempt_ == 0 || simIssuedLoads_[ticket.simView_] != ticket.simAttempt_ ||
        simConsumedLoads_[ticket.simView_] >= ticket.simAttempt_) { return result; }
    simConsumedLoads_[ticket.simView_] = ticket.simAttempt_;
    if (!isCompleteSnapshot || (!validFields.empty() && validFields.size() != loaded.size())) {
        return result;
    }

    // Prepare the whole T candidate before publishing. The private copy is never used as a second read source.
    auto accounts = simAccounts_;
    auto members = simReloadMembers_[ticket.simView_];
    auto versions = simMembershipVersions_[ticket.simView_];
    auto retired = simRetiredFieldRevisions_[ticket.simView_];
    auto clock = simMembershipClock_;
    std::set<SimSubscriptionId> present;
    std::set<std::string> identities;
    std::map<std::string, SimSubscriptionId> knownIccids;
    for (const auto &[id, account] : simAccounts_) { knownIccids.emplace(account.simIccid_, id); }
    for (const auto &[view, entries] : simReloadMembers_) {
        (void)view;
        for (const auto &[id, member] : entries) {
            if (!member.simIccid_.empty()) { knownIccids.emplace(member.simIccid_, id); }
        }
    }
    const auto matchesRetainedIdentity = [&](const SimAccountRecord &row) {
        for (const auto &[view, entries] : simReloadMembers_) {
            (void)view;
            const auto member = entries.find(row.simSubscription_);
            if (member != entries.end() && !member->second.simIccid_.empty() && member->second.simIccid_ != row.simIccid_) {
                return false;
            }
        }
        return true;
    };
    for (const auto &row : loaded) {
        const auto &projection = ticket.simView_ == SimAccountReadView::Current ? row.simCurrent_ : row.simHistorical_;
        const auto current = accounts.find(row.simSubscription_);
        const auto sameIccid = knownIccids.find(row.simIccid_);
        if (!projection || row.simSubscription_.simLegacySimId_ < 0 || row.simIccid_.empty() || row.simIdentityRevision_ == 0 ||
            !present.insert(row.simSubscription_).second || !identities.insert(row.simIccid_).second ||
            (current != accounts.end() && current->second.simIccid_ != row.simIccid_) ||
            (sameIccid != knownIccids.end() && !(sameIccid->second == row.simSubscription_)) ||
            !matchesRetainedIdentity(row)) {
            return result;
        }
    }

    const auto membershipImage = image && image->simCoversMembership_ ?
        std::make_optional(image->simPosition_) : std::nullopt;
    const auto pendingFields = [&](SimSubscriptionId id) {
        uint8_t fields = 0;
        for (const auto &item : pending) { if (item.simSubscription_ == id) { fields |= item.simFields_; } }
        return fields;
    };
    const auto fieldImage = [&](unsigned bit) {
        return image && (image->simCoveredFields_ & bit) ? std::make_optional(image->simPosition_) : std::nullopt;
    };
    const auto sameFields = [](const SimAccountFieldRevisions &a, const SimAccountFieldRevisions &b) {
        return a.simName_ == b.simName_ && a.simNumber_ == b.simNumber_ && a.simActive_ == b.simActive_ && a.simLabel_ == b.simLabel_ &&
            a.simImsPreference_ == b.simImsPreference_ && a.simPosition_ == b.simPosition_;
    };

    // Reuse the field merge against the candidate; only its selected view will be published.
    SimAccountRegistry candidate;
    candidate.simAccounts_.swap(accounts);
    candidate.simRetiredFieldRevisions_[ticket.simView_] = retired;
    result.simAcceptedAttempt_ = true;
    result.simRoleMembershipEligible_ = !hasPendingDiscoveries;
    const bool requiresCertifiedRemoval =
        removalEvidencePolicy == SimAccountRemovalEvidencePolicy::REQUIRE_CERTIFIED;
    for (size_t index = 0; index < loaded.size(); ++index) {
        const auto &row = loaded[index];
        const auto id = row.simSubscription_;
        auto existing = candidate.simAccounts_.find(id);
        const auto expected = ticket.simExpected_.find(id);
        const bool existed = existing != candidate.simAccounts_.end() && Projection(existing->second, ticket.simView_);
        auto &member = members[id];
        const auto memberVersion = versions[id];
        const bool newerThanTombstone = !retired.count(id) || existed ||
            (membershipImage && (!member.simProtection_.simFloor_ || !(*membershipImage == *member.simProtection_.simFloor_)));
        const bool stableMember = memberVersion <= ticket.simMembershipWatermark_ &&
            member.simProtection_.CoveredBy(membershipImage) && (!requiresCertifiedRemoval || newerThanTombstone);
        result.simRoleMembershipEligible_ &= stableMember;
        const uint8_t columns = (validFields.empty() ? ReloadAllFields : validFields[index]) & ReloadAllFields;
        auto &disposition = result.simRows_[id];
        disposition.simInvalid_ = ReloadAllFields & ~columns;
        if ((expected == ticket.simExpected_.end() && (existed || hasPendingDiscoveries || !stableMember ||
            columns != ReloadAllFields || clock == std::numeric_limits<uint64_t>::max() ||
            (retired.count(id) && !MayRecreate(retired.at(id))))) ||
            (expected != ticket.simExpected_.end() && (!existed || member.simContinuousSince_ >
                ticket.simMembershipWatermark_ ||
            existing->second.simIdentityRevision_ != expected->second.simIdentityRevision_))) {
            result.simRoleMembershipEligible_ = false;
            disposition.simChangedInputs_ = columns;
            result.simConflictedFields_ += 6;
            continue;
        }

        const auto &incoming = ticket.simView_ == SimAccountReadView::Current ? row.simCurrent_ : row.simHistorical_;
        disposition.simUnresolved_ = columns & pendingFields(id);
        uint8_t allowed = columns & ~disposition.simUnresolved_;
        std::array<bool, 6> unchanged {};
        if (existed) {
            const auto &previous = *Projection(existing->second, ticket.simView_);
            unchanged = {previous.simDisplayName_ == incoming->simDisplayName_,
                previous.simDisplayNumber_ == incoming->simDisplayNumber_, previous.simActive_ == incoming->simActive_,
                previous.simLegacyLabel_ == incoming->simLegacyLabel_, previous.simImsPreference_ == incoming->simImsPreference_,
                previous.simLegacyPosition_ == incoming->simLegacyPosition_};
        }
        for (size_t field = 0; field < member.simFields_.size(); ++field) {
            const unsigned bit = 1U << field;
            const auto sample = fieldImage(bit);
            const auto &protectedField = member.simFields_[field];
            if (!protectedField.CoveredBy(sample) ||
                (sample && protectedField.simObserved_ && sample == protectedField.simFloor_ && !unchanged[field])) {
                disposition.simUncovered_ |= allowed & bit;
                allowed &= ~bit;
            }
        }
        // A newly created projection must carry every field; no partial row can revive a tombstone.
        if (!existed && allowed != ReloadAllFields) {
            disposition.simChangedInputs_ = allowed;
            result.simRoleMembershipEligible_ = false;
            result.simConflictedFields_ += 6;
            continue;
        }
        if (existing == candidate.simAccounts_.end()) {
            existing = candidate.simAccounts_.emplace(id, SimAccountRecord {id, row.simIccid_, row.simIdentityRevision_, {}, {}}).first;
        }
        const auto accepted = candidate.AcceptReloadProjection(id, ticket.simView_, existing->second.simIdentityRevision_,
            expected == ticket.simExpected_.end() ? SimAccountFieldRevisions {} : expected->second.simFields_, *incoming, allowed);
        const std::array fields {accepted.simNameAccepted_, accepted.simNumberAccepted_, accepted.simActiveAccepted_,
            accepted.simLabelAccepted_, accepted.simImsAccepted_, accepted.simPositionAccepted_};
        for (size_t field = 0; field < fields.size(); ++field) {
            if (fields[field]) {
                ++result.simAcceptedFields_;
                disposition.simAccepted_ |= 1U << field;
                if (const auto position = fieldImage(1U << field)) { member.simFields_[field].Set(position, true); }
            } else { ++result.simConflictedFields_; }
        }
        disposition.simChangedInputs_ = allowed & ~disposition.simAccepted_;
        disposition.simMembership_ = existed ? SimAccountReloadMembership::Present : SimAccountReloadMembership::Added;
        if (!existed) {
            versions[id] = ++clock;
            member.simContinuousSince_ = clock;
            member.simIccid_ = row.simIccid_;
        }
        if (stableMember && membershipImage) { member.simProtection_.Set(membershipImage, true); }
    }

    for (auto it = candidate.simAccounts_.begin(); it != candidate.simAccounts_.end();) {
        const auto id = it->first;
        auto &projection = Projection(it->second, ticket.simView_);
        if (projection && !present.count(id)) {
            auto &disposition = result.simRows_[id];
            const auto expected = ticket.simExpected_.find(id);
            auto &member = members[id];
            bool covered = member.simProtection_.CoveredBy(membershipImage);
            for (size_t field = 0; field < member.simFields_.size(); ++field) {
                covered &= member.simFields_[field].CoveredBy(fieldImage(1U << field));
            }
            const bool newerMembership = membershipImage && (!member.simProtection_.simFloor_ ||
                !(*membershipImage == *member.simProtection_.simFloor_));
            if (!hasPendingDiscoveries && !pendingFields(id) && covered &&
                (!requiresCertifiedRemoval || newerMembership) && versions[id] <= ticket.simMembershipWatermark_ &&
                expected != ticket.simExpected_.end() && it->second.simIdentityRevision_ ==
                    expected->second.simIdentityRevision_ &&
                sameFields(projection->simRevisions_, expected->second.simFields_) &&
                clock != std::numeric_limits<uint64_t>::max()) {
                disposition.simMembership_ = SimAccountReloadMembership::Removed;
                retired[id] = projection->simRevisions_;
                projection.reset();
                versions[id] = ++clock;
                member.simIccid_ = it->second.simIccid_;
                member.simContinuousSince_ = 0;
                if (membershipImage) { member.simProtection_.Set(membershipImage, true); }
            } else {
                result.simRoleMembershipEligible_ = false;
                ++result.simConflictedFields_;
            }
        }
        if (!it->second.simCurrent_ && !it->second.simHistorical_) { it = candidate.simAccounts_.erase(it); }
        else { ++it; }
    }
    for (const auto &[id, member] : members) {
        if (!member.simContinuousSince_ && versions[id] > ticket.simMembershipWatermark_ && !retired.count(id)) {
            result.simRoleMembershipEligible_ = false;
        }
        if (!member.simContinuousSince_ && !present.count(id) && !member.simProtection_.CoveredBy(membershipImage)) {
            result.simRoleMembershipEligible_ = false;
        }
    }
    simAccounts_.swap(candidate.simAccounts_);
    simReloadMembers_[ticket.simView_].swap(members);
    simMembershipVersions_[ticket.simView_].swap(versions);
    simRetiredFieldRevisions_[ticket.simView_].swap(retired);
    simMembershipClock_ = clock;
    return result;
}
} // namespace OHOS::Telephony::MultiSim
