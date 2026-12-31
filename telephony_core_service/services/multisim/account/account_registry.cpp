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

/** @file Implements versioned Account projection mutation and stale-read-safe reload merging. */

#include "account/account_registry.h"
#include <algorithm>
#include <limits>

namespace OHOS::Telephony::MultiSim {
namespace {
/** @brief Both read views, in the order in which a change to an account is published. */
constexpr std::array ACCOUNT_READ_VIEWS {SimAccountReadView::Current, SimAccountReadView::Historical};

/** @brief Reports whether a revision can be increased once more. */
bool CanAdvance(uint64_t revision)
{
    return revision != std::numeric_limits<uint64_t>::max();
}

/** @brief Reports whether a field is unchanged since @p expected was read and its revision can be increased. */
bool MayAdvance(uint64_t current, uint64_t expected)
{
    return current == expected && CanAdvance(current);
}

/**
 * @brief Increases a field revision if no other writer has changed the field since the caller read it.
 * @return False when the field has changed, or when its revisions are used up.
 */
bool AdvanceRevision(uint64_t &revision, uint64_t expected)
{
    if (!MayAdvance(revision, expected)) {
        return false;
    }
    ++revision;
    return true;
}

/** @brief Reports whether every field of a removed projection can continue with a higher revision. */
bool MayRecreate(const SimAccountFieldRevisions &retired)
{
    return CanAdvance(retired.simName_) && CanAdvance(retired.simNumber_) && CanAdvance(retired.simActive_) &&
        CanAdvance(retired.simLabel_) && CanAdvance(retired.simImsPreference_) && CanAdvance(retired.simPosition_);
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

/** @brief Returns the columns in which two projections differ. */
uint8_t ChangedColumns(const SimAccountProjection &left, const SimAccountProjection &right)
{
    uint8_t changed = 0;
    changed |= left.simDisplayName_ == right.simDisplayName_ ? 0 : ReloadName;
    changed |= left.simDisplayNumber_ == right.simDisplayNumber_ ? 0 : ReloadNumber;
    changed |= left.simActive_ == right.simActive_ ? 0 : ReloadActive;
    changed |= left.simLegacyLabel_ == right.simLegacyLabel_ ? 0 : ReloadLabel;
    changed |= left.simImsPreference_ == right.simImsPreference_ ? 0 : ReloadIms;
    changed |= left.simLegacyPosition_ == right.simLegacyPosition_ && left.simIsEsim_ == right.simIsEsim_ &&
        left.simOperatorName_ == right.simOperatorName_ ? 0 : ReloadPosition;
    return changed;
}

/** @brief Returns the columns that MayAdvance allows to write for a writer that has read @p expected. */
uint8_t WritableColumns(const SimAccountFieldRevisions &current, const SimAccountFieldRevisions &expected)
{
    uint8_t writable = 0;
    writable |= MayAdvance(current.simName_, expected.simName_) ? ReloadName : 0;
    writable |= MayAdvance(current.simNumber_, expected.simNumber_) ? ReloadNumber : 0;
    writable |= MayAdvance(current.simActive_, expected.simActive_) ? ReloadActive : 0;
    writable |= MayAdvance(current.simLabel_, expected.simLabel_) ? ReloadLabel : 0;
    writable |= MayAdvance(current.simImsPreference_, expected.simImsPreference_) ? ReloadIms : 0;
    writable |= MayAdvance(current.simPosition_, expected.simPosition_) ? ReloadPosition : 0;
    return writable;
}

/** @brief Copies the selected columns and increases their revisions. WritableColumns must allow each of them. */
void WriteColumns(SimAccountProjection &target, const SimAccountProjection &source, uint8_t columns)
{
    auto &revisions = target.simRevisions_;
    if (columns & ReloadName) {
        target.simDisplayName_ = source.simDisplayName_;
        ++revisions.simName_;
    }
    if (columns & ReloadNumber) {
        target.simDisplayNumber_ = source.simDisplayNumber_;
        ++revisions.simNumber_;
    }
    if (columns & ReloadActive) {
        target.simActive_ = source.simActive_;
        ++revisions.simActive_;
    }
    if (columns & ReloadLabel) {
        target.simLegacyLabel_ = source.simLegacyLabel_;
        ++revisions.simLabel_;
    }
    if (columns & ReloadIms) {
        target.simImsPreference_ = source.simImsPreference_;
        ++revisions.simImsPreference_;
    }
    if (columns & ReloadPosition) {
        target.simLegacyPosition_ = source.simLegacyPosition_;
        target.simIsEsim_ = source.simIsEsim_;
        target.simOperatorName_ = source.simOperatorName_;
        ++revisions.simPosition_;
    }
}

/** @brief Returns the columns that a card discovery stores. The user owns the other ones. */
uint8_t DiscoveryColumns(bool writesLabel)
{
    return ReloadPosition | ReloadActive | (writesLabel ? ReloadLabel : 0);
}
} // namespace

bool SimAccountRegistry::HasCurrentEsim(SimSlotId slot) const
{
    for (const auto &entry : simAccounts_) {
        const auto &row = entry.second.simCurrent_;
        if (row && row->simLegacyPosition_ == slot && row->simIsEsim_) {
            return true;
        }
    }
    return false;
}

std::optional<SimAccountRecord> SimAccountRegistry::Read(SimSubscriptionId subscription) const
{
    auto account = simAccounts_.find(subscription);
    return account == simAccounts_.end() ? std::nullopt : std::optional<SimAccountRecord>(account->second);
}

std::vector<SimHistoricalAccountSnapshot> SimAccountRegistry::ReadHistoricalAccounts() const
{
    std::vector<SimHistoricalAccountSnapshot> historical;
    for (const auto &[subscription, account] : simAccounts_) {
        if (account.simHistorical_) {
            historical.push_back({subscription, account.simIccid_, *account.simHistorical_});
        }
    }
    return historical;
}

bool SimAccountRegistry::HasHistoricalAccounts() const
{
    return std::any_of(simAccounts_.begin(), simAccounts_.end(), [](const auto &entry) {
        return entry.second.simHistorical_.has_value();
    });
}

std::optional<int32_t> SimAccountRegistry::FindLastEsimLabel(const std::string &iccid) const
{
    for (const auto &entry : simAccounts_) {
        const auto &account = entry.second;
        if (!account.simHistorical_) {
            continue;
        }
        const auto label = account.simHistorical_->simLegacyLabel_.value_or(-1);
        if (label <= 0) {
            break;
        }
        if (account.simIccid_ == iccid && account.simHistorical_->simIsEsim_) {
            return label;
        }
    }
    return std::nullopt;
}

std::optional<SimSubscriptionId> SimAccountRegistry::FindByIccid(const std::string &iccid) const
{
    for (const auto &[subscription, account] : simAccounts_) {
        if (account.simIccid_ == iccid) {
            return subscription;
        }
    }
    return std::nullopt;
}

std::optional<SimAccountProjection> &SimAccountRegistry::Projection(SimAccountRecord &record, SimAccountReadView view)
{
    return view == SimAccountReadView::Current ? record.simCurrent_ : record.simHistorical_;
}

const std::optional<SimAccountProjection> &SimAccountRegistry::Projection(const SimAccountRecord &record,
    SimAccountReadView view)
{
    return view == SimAccountReadView::Current ? record.simCurrent_ : record.simHistorical_;
}

SimAccountProjection *SimAccountRegistry::FindProjection(SimSubscriptionId subscription, SimAccountReadView view)
{
    const auto account = simAccounts_.find(subscription);
    if (account == simAccounts_.end()) {
        return nullptr;
    }
    auto &projection = Projection(account->second, view);
    return projection ? &*projection : nullptr;
}

SimAccountAcceptance SimAccountRegistry::MissingReason(SimSubscriptionId subscription) const
{
    return simAccounts_.count(subscription) ? SimAccountAcceptance::MissingProjection :
        SimAccountAcceptance::MissingAccount;
}

bool SimAccountRegistry::ContinueRetiredRevisions(SimSubscriptionId subscription, SimAccountReadView view,
    SimAccountProjection &projection) const
{
    const auto removed = simRetiredFieldRevisions_.find(view);
    if (removed == simRetiredFieldRevisions_.end()) {
        return true;
    }
    const auto retired = removed->second.find(subscription);
    if (retired == removed->second.end()) {
        return true;
    }
    if (!MayRecreate(retired->second)) {
        return false;
    }
    ContinueAfterRemoval(projection.simRevisions_, retired->second);
    return true;
}

std::optional<SimAccountProjection> SimAccountRegistry::ReadProjection(SimSubscriptionId subscription,
    SimAccountReadView view) const
{
    const auto account = simAccounts_.find(subscription);
    return account == simAccounts_.end() ? std::nullopt : Projection(account->second, view);
}

/**
 * @brief Imports a new account while retaining monotonic revisions after prior removal.
 *
 * A nonzero identity and unused subscription are required. Existing retired
 * revisions are applied only to newly imported projections.
 */
SimAccountAcceptance SimAccountRegistry::AcceptDiscoveredAccount(const SimAccountRecord &account)
{
    const auto id = account.simSubscription_;
    if (account.simIdentityRevision_ == 0 || simAccounts_.count(id)) {
        return SimAccountAcceptance::ChangedInputs;
    }
    auto imported = account;
    for (const auto view : ACCOUNT_READ_VIEWS) {
        auto &projection = Projection(imported, view);
        if (projection && !ContinueRetiredRevisions(id, view, *projection)) {
            return SimAccountAcceptance::ChangedInputs;
        }
    }
    for (const auto view : ACCOUNT_READ_VIEWS) {
        if (Projection(imported, view)) {
            simMembershipVersions_[view][id] = ++simMembershipClock_;
        }
    }
    simAccounts_.emplace(id, std::move(imported));
    return SimAccountAcceptance::Accepted;
}

/**
 * @brief Merges the discovered row into a copy of the account and publishes both read views together.
 *
 * The copy is needed because either view can still reject the discovery. Nothing is published in that case. A
 * projection that already exists keeps its name, number and IMS preference: the stored row may be older than a
 * change that the user has made.
 */
SimAccountAcceptance SimAccountRegistry::PublishDiscovery(const SimAccountRecord &account, bool rewriteLabel,
    std::optional<SimStorePosition> position)
{
    const auto id = account.simSubscription_;
    const auto found = simAccounts_.find(id);
    const auto iccidOwner = FindByIccid(account.simIccid_);
    if (account.simIdentityRevision_ == 0 || (iccidOwner && !(*iccidOwner == id)) ||
        (found != simAccounts_.end() && found->second.simIccid_ != account.simIccid_)) {
        return SimAccountAcceptance::ChangedInputs;
    }
    SimAccountRecord prepared {id, account.simIccid_, account.simIdentityRevision_, {}, {}};
    if (found != simAccounts_.end()) {
        prepared = found->second;
    }
    uint64_t clock = simMembershipClock_;
    for (const auto view : ACCOUNT_READ_VIEWS) {
        const auto &discovered = Projection(account, view);
        if (!discovered) {
            continue;
        }
        if (!CanAdvance(clock)) {
            return SimAccountAcceptance::ChangedInputs;
        }
        ++clock;
        auto &projection = Projection(prepared, view);
        if (!projection) {
            projection = discovered;
            if (!ContinueRetiredRevisions(id, view, *projection)) {
                return SimAccountAcceptance::ChangedInputs;
            }
            continue;
        }
        const auto &revisions = projection->simRevisions_;
        // Discovery writes the slot and card type only. Its earlier match must not revert a reloaded operator.
        auto incoming = *discovered;
        incoming.simOperatorName_ = projection->simOperatorName_;
        const uint8_t changed = ChangedColumns(*projection, incoming) & DiscoveryColumns(rewriteLabel);
        if (changed & ~WritableColumns(revisions, revisions)) {
            return SimAccountAcceptance::ChangedInputs;
        }
        WriteColumns(*projection, incoming, changed);
    }
    simAccounts_.insert_or_assign(id, std::move(prepared));
    for (const auto view : ACCOUNT_READ_VIEWS) {
        if (Projection(account, view)) {
            simMembershipVersions_[view][id] = ++simMembershipClock_;
            ProtectMember(account, view, DiscoveryColumns(rewriteLabel), position);
        }
    }
    return SimAccountAcceptance::Accepted;
}

SimAccountAcceptance SimAccountRegistry::AcceptNumberVisibility(SimSubscriptionId subscription, SimAccountReadView view,
    uint64_t expectedNumberRevision, const std::u16string &number)
{
    auto *projection = FindProjection(subscription, view);
    if (!projection) {
        return MissingReason(subscription);
    }
    if (!AdvanceRevision(projection->simRevisions_.simNumber_, expectedNumberRevision)) {
        return SimAccountAcceptance::ChangedInputs;
    }
    projection->simDisplayNumber_ = number;
    return SimAccountAcceptance::Accepted;
}

SimAccountAcceptance SimAccountRegistry::AcceptActiveProjection(SimSubscriptionId subscription, SimAccountReadView view,
    uint64_t expectedActiveRevision, bool active)
{
    auto *projection = FindProjection(subscription, view);
    if (!projection) {
        return MissingReason(subscription);
    }
    if (!AdvanceRevision(projection->simRevisions_.simActive_, expectedActiveRevision)) {
        return SimAccountAcceptance::ChangedInputs;
    }
    projection->simActive_ = active;
    return SimAccountAcceptance::Accepted;
}

SimAccountAcceptance SimAccountRegistry::AcceptDisplayName(SimSubscriptionId subscription, SimAccountReadView view,
    uint64_t expectedNameRevision, const std::u16string &name)
{
    auto *projection = FindProjection(subscription, view);
    if (!projection) {
        return MissingReason(subscription);
    }
    auto &revision = projection->simRevisions_.simName_;
    if (projection->simDisplayName_ == name) { // An equal value does not disturb other writers of the name.
        return revision == expectedNameRevision ? SimAccountAcceptance::Accepted :
            SimAccountAcceptance::ChangedInputs;
    }
    if (!AdvanceRevision(revision, expectedNameRevision)) {
        return SimAccountAcceptance::ChangedInputs;
    }
    projection->simDisplayName_ = name;
    return SimAccountAcceptance::Accepted;
}

SimAccountAcceptance SimAccountRegistry::AcceptLabel(SimSubscriptionId subscription, SimAccountReadView view,
    uint64_t expectedLabelRevision, int32_t legacyLabel)
{
    auto *projection = FindProjection(subscription, view);
    if (!projection) {
        return MissingReason(subscription);
    }
    auto &revision = projection->simRevisions_.simLabel_;
    if (projection->simLegacyLabel_ == legacyLabel) { // An equal value does not disturb other writers of the label.
        return revision == expectedLabelRevision ? SimAccountAcceptance::Accepted :
            SimAccountAcceptance::ChangedInputs;
    }
    if (!AdvanceRevision(revision, expectedLabelRevision)) {
        return SimAccountAcceptance::ChangedInputs;
    }
    projection->simLegacyLabel_ = legacyLabel;
    return SimAccountAcceptance::Accepted;
}

SimAccountAcceptance SimAccountRegistry::ConfirmImsPreferenceWrite(SimSubscriptionId subscription,
    SimAccountReadView view, uint64_t expectedImsRevision)
{
    auto *projection = FindProjection(subscription, view);
    if (!projection) {
        return MissingReason(subscription);
    }
    // Legacy SaveImsSwitch stores the preference without updating either account cache, so only the revision moves.
    return AdvanceRevision(projection->simRevisions_.simImsPreference_, expectedImsRevision) ?
        SimAccountAcceptance::Accepted : SimAccountAcceptance::ChangedInputs;
}

SimAccountAcceptance SimAccountRegistry::AcceptImsPreference(SimSubscriptionId subscription, SimAccountReadView view,
    uint64_t expectedImsRevision, int32_t preference)
{
    auto *projection = FindProjection(subscription, view);
    if (!projection) {
        return MissingReason(subscription);
    }
    if (!AdvanceRevision(projection->simRevisions_.simImsPreference_, expectedImsRevision)) {
        return SimAccountAcceptance::ChangedInputs;
    }
    projection->simImsPreference_ = preference;
    return SimAccountAcceptance::Accepted;
}

/**
 * @brief Merges a selected field mask into one existing or newly observed projection.
 *
 * An existing projection accepts each independent field revision separately. A
 * recreated projection starts from the retained retired revisions.
 */
SimAccountReloadAcceptance SimAccountRegistry::AcceptReloadProjection(SimSubscriptionId subscription,
    SimAccountReadView view, uint64_t expectedIdentityRevision, const SimAccountFieldRevisions &expected,
    const SimAccountProjection &loaded, uint8_t allowedFields)
{
    const auto account = simAccounts_.find(subscription);
    if (account == simAccounts_.end() || account->second.simIdentityRevision_ != expectedIdentityRevision) {
        return {};
    }
    auto &projection = Projection(account->second, view);
    if (projection) {
        const uint8_t accepted = allowedFields & WritableColumns(projection->simRevisions_, expected);
        WriteColumns(*projection, loaded, accepted & ChangedColumns(*projection, loaded));
        return {true, accepted};
    }
    SimAccountProjection created;
    if (!(expected == created.simRevisions_)) {
        return {true, 0}; // The projection that the load started from has been removed meanwhile.
    }
    WriteColumns(created, loaded, allowedFields);
    if (!ContinueRetiredRevisions(subscription, view, created)) {
        return {true, 0};
    }
    projection = std::move(created);
    return {true, allowedFields};
}

void SimAccountRegistry::ReserveReloadFieldProtection(SimSubscriptionId id)
{
    simReloadMembers_[SimAccountReadView::Current].try_emplace(id);
    simReloadMembers_[SimAccountReadView::Historical].try_emplace(id);
}

void SimAccountRegistry::ProtectReloadFields(SimSubscriptionId id, SimAccountReadView view, uint8_t fields,
    std::optional<SimStorePosition> position)
{
    auto &member = simReloadMembers_[view][id];
    for (size_t field = 0; field < member.simFields_.size(); ++field) {
        if (fields & (1U << field)) {
            member.simFields_[field].AcceptWrite(position);
        }
    }
}

void SimAccountRegistry::ProtectDiscovery(SimSubscriptionId id, bool current, bool label,
    std::optional<SimStorePosition> position)
{
    const auto &account = simAccounts_.at(id);
    for (const auto view : ACCOUNT_READ_VIEWS) {
        if (view == SimAccountReadView::Historical || current) {
            ProtectMember(account, view, DiscoveryColumns(label), position);
        }
    }
}

void SimAccountRegistry::ProtectMember(const SimAccountRecord &account, SimAccountReadView view, uint8_t fields,
    std::optional<SimStorePosition> position)
{
    const auto id = account.simSubscription_;
    auto &member = simReloadMembers_[view][id];
    member.simIccid_ = account.simIccid_;
    if (!member.simContinuousSince_) {
        const auto version = simMembershipVersions_[view].find(id);
        if (version == simMembershipVersions_[view].end()) {
            return;
        }
        member.simContinuousSince_ = version->second;
    }
    member.simMembershipFloor_.AcceptWrite(position);
    ProtectReloadFields(id, view, fields, position);
}

SimAccountReloadTicket SimAccountRegistry::BeginReload(SimAccountReadView view)
{
    auto &issued = simIssuedLoads_[view];
    if (!CanAdvance(issued)) {
        return {view, 0, 0, {}};
    }
    SimAccountReloadTicket ticket {view, ++issued, simMembershipClock_, {}};
    for (const auto &[id, account] : simAccounts_) {
        if (const auto &projection = Projection(account, view)) {
            ticket.simExpected_.emplace(id,
                SimAccountReloadInput {account.simIdentityRevision_, projection->simRevisions_});
        }
    }
    return ticket;
}

std::optional<SimStorePosition> SimAccountRegistry::ReloadMerge::MembershipImage() const
{
    return simImage_ && simImage_->simCoversMembership_ ? std::make_optional(simImage_->simPosition_) : std::nullopt;
}

std::optional<SimStorePosition> SimAccountRegistry::ReloadMerge::FieldImage(uint8_t field) const
{
    return simImage_ && (simImage_->simCoveredFields_ & field) ? std::make_optional(simImage_->simPosition_) :
        std::nullopt;
}

uint8_t SimAccountRegistry::ReloadMerge::PendingFields(SimSubscriptionId id) const
{
    uint8_t fields = 0;
    for (const auto &item : simPending_) {
        if (item.simSubscription_ == id) {
            fields |= item.simFields_;
        }
    }
    return fields;
}

bool SimAccountRegistry::ReloadMerge::IsNewerMembership(const Membership &member) const
{
    const auto image = MembershipImage();
    return image && !(image == member.simMembershipFloor_.simPosition_);
}

/** @brief Checks that a subscription never changes its ICCID, also not after it was removed from one view. */
bool SimAccountRegistry::MatchesKnownIccid(SimSubscriptionId id, const std::string &iccid) const
{
    const auto account = simAccounts_.find(id);
    if (account != simAccounts_.end() && account->second.simIccid_ != iccid) {
        return false;
    }
    return std::all_of(simReloadMembers_.begin(), simReloadMembers_.end(), [&](const auto &entry) {
        const auto member = entry.second.find(id);
        return member == entry.second.end() || member->second.simIccid_.empty() || member->second.simIccid_ == iccid;
    });
}

/**
 * @brief Validates the rows of one snapshot against each other and against every identity known so far.
 * @param[in] view View that the snapshot was loaded for.
 * @param[in] loaded All rows of the snapshot.
 * @param[out] loadedIds Subscriptions of the snapshot; complete only when the snapshot is valid.
 * @return False for a missing projection, an invalid identity, or an ICCID used by two subscriptions.
 */
bool SimAccountRegistry::IsConsistentSnapshot(SimAccountReadView view, const std::vector<SimAccountRecord> &loaded,
    std::set<SimSubscriptionId> &loadedIds) const
{
    // The present owner of an ICCID is entered first and has priority over one that was removed.
    std::map<std::string, SimSubscriptionId> iccidOwners;
    for (const auto &[id, account] : simAccounts_) {
        iccidOwners.emplace(account.simIccid_, id);
    }
    for (const auto &entry : simReloadMembers_) {
        for (const auto &[id, member] : entry.second) {
            if (!member.simIccid_.empty()) {
                iccidOwners.emplace(member.simIccid_, id);
            }
        }
    }
    std::set<std::string> loadedIccids;
    return std::all_of(loaded.begin(), loaded.end(), [&](const SimAccountRecord &row) {
        const auto id = row.simSubscription_;
        const auto owner = iccidOwners.find(row.simIccid_);
        return Projection(row, view) && id.simLegacySimId_ >= 0 && !row.simIccid_.empty() &&
            row.simIdentityRevision_ != 0 && loadedIds.insert(id).second &&
            loadedIccids.insert(row.simIccid_).second &&
            (owner == iccidOwners.end() || owner->second == id) && MatchesKnownIccid(id, row.simIccid_);
    });
}

/**
 * @brief Validates one account snapshot as a whole and then merges it row by row and field by field.
 *
 * A snapshot that fails validation changes nothing. After that no step fails any more: a row, field or removal that
 * lacks evidence keeps the present value and is counted as conflicted.
 */
SimAccountReloadResult SimAccountRegistry::AcceptReload(const SimAccountReloadTicket &ticket, bool isCompleteSnapshot,
    const std::vector<SimAccountRecord> &loaded, const std::vector<uint8_t> &validFields,
    const std::optional<SimAccountLoadImage> &image, const std::vector<SimAccountReloadPending> &pending,
    bool hasPendingDiscoveries, SimAccountRemovalEvidencePolicy removalEvidencePolicy)
{
    const auto view = ticket.simView_;
    if (ticket.simAttempt_ == 0 || simIssuedLoads_[view] != ticket.simAttempt_ ||
        simConsumedLoads_[view] >= ticket.simAttempt_) {
        return {};
    }
    simConsumedLoads_[view] = ticket.simAttempt_;
    ReloadMerge merge {ticket, image, pending, hasPendingDiscoveries,
        removalEvidencePolicy == SimAccountRemovalEvidencePolicy::REQUIRE_CERTIFIED};
    if (!isCompleteSnapshot || (!validFields.empty() && validFields.size() != loaded.size()) ||
        !IsConsistentSnapshot(view, loaded, merge.simLoadedIds_)) {
        return {};
    }
    merge.simResult_.simAcceptedAttempt_ = true;
    merge.simResult_.simRoleMembershipEligible_ = !hasPendingDiscoveries;
    for (size_t index = 0; index < loaded.size(); ++index) {
        const uint8_t columns = validFields.empty() ? ReloadAllFields : validFields[index] & ReloadAllFields;
        MergeLoadedRow(merge, loaded[index], columns);
    }
    RemoveUnloadedAccounts(merge);

    // Roles may only be reloaded with this snapshot if no removed account is still waiting for newer evidence.
    for (const auto &[id, member] : simReloadMembers_[view]) {
        if (member.simContinuousSince_) {
            continue;
        }
        const bool unexplained = simMembershipVersions_[view][id] > ticket.simMembershipWatermark_ &&
            !simRetiredFieldRevisions_[view].count(id);
        const bool uncovered = !merge.simLoadedIds_.count(id) &&
            !member.simMembershipFloor_.CoveredBy(merge.MembershipImage());
        if (unexplained || uncovered) {
            merge.simResult_.simRoleMembershipEligible_ = false;
        }
    }
    return merge.simResult_;
}

/** @brief Keeps the present state of a loaded row and counts all its fields as conflicted. */
void SimAccountRegistry::ReloadMerge::RejectRow(SimSubscriptionId id, uint8_t columns)
{
    simResult_.simRows_[id].simChangedInputs_ = columns;
    simResult_.simRoleMembershipEligible_ = false;
    simResult_.simConflictedFields_ += RELOAD_COLUMNS;
}

/**
 * @brief Checks whether a loaded row still describes the account that the load started with.
 *
 * An account that was already present must be the same one throughout the load. A row for an account that was absent
 * may add it, unless it was added meanwhile, a discovery is still open, or the row is incomplete.
 */
bool SimAccountRegistry::MayMergeRow(const ReloadMerge &merge, SimSubscriptionId id, uint8_t columns,
    bool stableMember)
{
    const auto view = merge.simTicket_.simView_;
    const auto account = simAccounts_.find(id);
    const bool exists = account != simAccounts_.end() && Projection(account->second, view);
    const auto expected = merge.simTicket_.simExpected_.find(id);
    if (expected != merge.simTicket_.simExpected_.end()) {
        return exists && simReloadMembers_[view][id].simContinuousSince_ <= merge.simTicket_.simMembershipWatermark_ &&
            account->second.simIdentityRevision_ == expected->second.simIdentityRevision_;
    }
    const auto &retired = simRetiredFieldRevisions_[view];
    const auto removed = retired.find(id);
    return !exists && !merge.simHasPendingDiscoveries_ && stableMember && columns == ReloadAllFields &&
        CanAdvance(simMembershipClock_) && (removed == retired.end() || MayRecreate(removed->second));
}

/** @brief Returns the loaded columns whose image is older than a value that was written or read later. */
uint8_t SimAccountRegistry::UncoveredColumns(const ReloadMerge &merge, const Membership &member,
    uint8_t changedColumns)
{
    uint8_t uncovered = 0;
    for (size_t index = 0; index < member.simFields_.size(); ++index) {
        const uint8_t field = 1U << index;
        const auto image = merge.FieldImage(field);
        const auto &protection = member.simFields_[index];
        // Two reads of the same image must agree. A different value is then not newer, but wrong.
        const bool contradictsSameImage = image && protection.simWasRead_ && image == protection.simPosition_ &&
            (changedColumns & field);
        if (!protection.CoveredBy(image) || contradictsSameImage) {
            uncovered |= field;
        }
    }
    return uncovered;
}

/** @brief Counts the fields of one merged row, and remembers which store image each accepted field came from. */
void SimAccountRegistry::RecordMergedFields(ReloadMerge &merge, Membership &member, uint8_t accepted)
{
    for (size_t index = 0; index < member.simFields_.size(); ++index) {
        const uint8_t field = 1U << index;
        if (!(accepted & field)) {
            ++merge.simResult_.simConflictedFields_;
            continue;
        }
        ++merge.simResult_.simAcceptedFields_;
        if (const auto image = merge.FieldImage(field)) {
            member.simFields_[index].AcceptRead(image);
        }
    }
}

/** @brief Merges one row of a valid snapshot and records what happened to each of its fields. */
void SimAccountRegistry::MergeLoadedRow(ReloadMerge &merge, const SimAccountRecord &row, uint8_t columns)
{
    const auto &ticket = merge.simTicket_;
    const auto view = ticket.simView_;
    const auto id = row.simSubscription_;
    const auto membershipImage = merge.MembershipImage();
    const auto *present = FindProjection(id, view);
    const bool existed = present != nullptr;
    auto &member = simReloadMembers_[view][id];
    const bool revivesRemoved = !existed && simRetiredFieldRevisions_[view].count(id);
    const bool stableMember = simMembershipVersions_[view][id] <= ticket.simMembershipWatermark_ &&
        member.simMembershipFloor_.CoveredBy(membershipImage) &&
        (!merge.simRequiresCertifiedRemoval_ || !revivesRemoved || merge.IsNewerMembership(member));
    merge.simResult_.simRoleMembershipEligible_ &= stableMember;
    auto &disposition = merge.simResult_.simRows_[id];
    disposition.simInvalid_ = ReloadAllFields & ~columns;
    if (!MayMergeRow(merge, id, columns, stableMember)) {
        merge.RejectRow(id, columns);
        return;
    }

    const auto &loaded = *Projection(row, view);
    disposition.simUnresolved_ = columns & merge.PendingFields(id);
    const uint8_t settled = columns & ~disposition.simUnresolved_;
    disposition.simUncovered_ = settled &
        UncoveredColumns(merge, member, existed ? ChangedColumns(*present, loaded) : ReloadAllFields);
    const uint8_t allowed = settled & ~disposition.simUncovered_;
    // A newly created projection must carry every field; no partial row can revive a tombstone.
    if (!existed && allowed != ReloadAllFields) {
        merge.RejectRow(id, allowed);
        return;
    }
    const auto account = simAccounts_.emplace(id,
        SimAccountRecord {id, row.simIccid_, row.simIdentityRevision_, {}, {}}).first;
    const auto expected = ticket.simExpected_.find(id);
    disposition.simAccepted_ = AcceptReloadProjection(id, view, account->second.simIdentityRevision_,
        existed ? expected->second.simFields_ : SimAccountFieldRevisions {}, loaded, allowed).simFields_;
    disposition.simChangedInputs_ = allowed & ~disposition.simAccepted_;
    disposition.simMembership_ = existed ? SimAccountReloadMembership::Present : SimAccountReloadMembership::Added;
    RecordMergedFields(merge, member, disposition.simAccepted_);
    if (!existed) {
        simMembershipVersions_[view][id] = ++simMembershipClock_;
        member.simContinuousSince_ = simMembershipClock_;
        member.simIccid_ = row.simIccid_;
    }
    if (stableMember && membershipImage) {
        member.simMembershipFloor_.AcceptRead(membershipImage);
    }
}

/**
 * @brief Checks whether a present account may be removed because the snapshot does not contain it.
 *
 * Nothing may have touched the account since the load started, and the image of the snapshot must be new enough for
 * the membership and for every field. A missing row alone proves nothing.
 */
bool SimAccountRegistry::MayRemoveAccount(const ReloadMerge &merge, const SimAccountRecord &account,
    const Membership &member)
{
    const auto &ticket = merge.simTicket_;
    const auto id = account.simSubscription_;
    const auto expected = ticket.simExpected_.find(id);
    return !merge.simHasPendingDiscoveries_ && !merge.PendingFields(id) &&
        member.simMembershipFloor_.CoveredBy(merge.MembershipImage()) && UncoveredColumns(merge, member, 0) == 0 &&
        (!merge.simRequiresCertifiedRemoval_ || merge.IsNewerMembership(member)) &&
        simMembershipVersions_[ticket.simView_][id] <= ticket.simMembershipWatermark_ &&
        expected != ticket.simExpected_.end() &&
        account.simIdentityRevision_ == expected->second.simIdentityRevision_ &&
        Projection(account, ticket.simView_)->simRevisions_ == expected->second.simFields_ &&
        CanAdvance(simMembershipClock_);
}

/** @brief Removes the accounts that a valid snapshot no longer contains, and keeps their revisions as a tombstone. */
void SimAccountRegistry::RemoveUnloadedAccounts(ReloadMerge &merge)
{
    const auto view = merge.simTicket_.simView_;
    for (auto entry = simAccounts_.begin(); entry != simAccounts_.end();) {
        auto &account = entry->second;
        const auto id = entry->first;
        auto &projection = Projection(account, view);
        if (projection && !merge.simLoadedIds_.count(id)) {
            auto &disposition = merge.simResult_.simRows_[id];
            auto &member = simReloadMembers_[view][id];
            if (MayRemoveAccount(merge, account, member)) {
                disposition.simMembership_ = SimAccountReloadMembership::Removed;
                simRetiredFieldRevisions_[view][id] = projection->simRevisions_;
                projection.reset();
                simMembershipVersions_[view][id] = ++simMembershipClock_;
                member.simIccid_ = account.simIccid_;
                member.simContinuousSince_ = 0;
                if (const auto image = merge.MembershipImage()) {
                    member.simMembershipFloor_.AcceptRead(image);
                }
            } else {
                merge.simResult_.simRoleMembershipEligible_ = false;
                ++merge.simResult_.simConflictedFields_;
            }
        }
        const bool inAnyView = account.simCurrent_ || account.simHistorical_;
        entry = inAnyView ? std::next(entry) : simAccounts_.erase(entry);
    }
}
} // namespace OHOS::Telephony::MultiSim
