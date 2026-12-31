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

/** @file Defines the Account registry's identities, projections, revisions, and reload contracts. */

#ifndef OHOS_TELEPHONY_MULTISIM_TOPOLOGY_DOMAIN_ACCOUNT_REGISTRY_H
#define OHOS_TELEPHONY_MULTISIM_TOPOLOGY_DOMAIN_ACCOUNT_REGISTRY_H

#include <array>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>
#include "infrastructure/sim_identity.h"
#include "account/account_types.h"

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Holds one Current or Historical projection of an account.
 *
 * Field revisions protect independently writable metadata from stale reloads.
 * The legacy position is a store-read projection and is not a binding identity.
 */
struct SimAccountProjection {
    std::u16string simDisplayName_;
    std::u16string simDisplayNumber_;
    std::optional<int32_t> simLegacyLabel_;
    std::optional<int32_t> simImsPreference_;
    bool simActive_ {false};
    SimAccountFieldRevisions simRevisions_;
    std::optional<SimSlotId> simLegacyPosition_; // May differ between the two views; the accepted binding decides.
    bool simIsEsim_ {false}; // Part of the same revision as the stored slot position.
    std::string simOperatorName_ {}; // Provider data independent of the user display name.
};
/**
 * @brief Stores the stable subscription identity and its read projections.
 *
 * Legacy keeps two account caches: the accounts of the cards in use (Current, QueryAllValidData) and every account
 * ever seen (Historical, QueryAllData). Each cache is loaded, fails and retries on its own, so one field can differ
 * between the two for a while. They are read views of one Account owner, not two writers.
 */
struct SimAccountRecord {
    SimSubscriptionId simSubscription_;
    std::string simIccid_;
    uint64_t simIdentityRevision_ {0};
    std::optional<SimAccountProjection> simCurrent_;
    std::optional<SimAccountProjection> simHistorical_;
};
/** @brief Value snapshot of one stored identity and its accepted Historical projection. */
struct SimHistoricalAccountSnapshot {
    SimSubscriptionId simSubscription_;
    std::string simIccid_;
    SimAccountProjection simProjection_;
};
/** @brief Reports whether a candidate account mutation matched the registry. */
enum class SimAccountAcceptance { Accepted, MissingAccount, MissingProjection, ChangedInputs };
/** @brief Identifies which independently versioned fields a reload accepted. */
struct SimAccountReloadAcceptance {
    bool simIdentityAccepted_ {false};
    uint8_t simFields_ {0}; // Accepted SimAccountReloadColumn bits; an equal value is accepted as well.
};
/** @brief Captures the identity and field revisions expected by one reload ticket. */
struct SimAccountReloadInput {
    uint64_t simIdentityRevision_;
    SimAccountFieldRevisions simFields_;
};
/** @brief Correlates one complete read attempt with its view and membership state. */
struct SimAccountReloadTicket {
    SimAccountReadView simView_;
    uint64_t simAttempt_;
    uint64_t simMembershipWatermark_;
    std::map<SimSubscriptionId, SimAccountReloadInput> simExpected_;
};
/** @brief Describes the membership disposition of one row in a reload. */
enum class SimAccountReloadMembership { Retained, Present, Added, Removed };
/** @brief Reports accepted and protected field masks for one reloaded row. */
struct SimAccountReloadRowResult {
    SimAccountReloadMembership simMembership_ {SimAccountReloadMembership::Retained};
    uint8_t simAccepted_ {0};
    uint8_t simInvalid_ {0};
    uint8_t simUnresolved_ {0};
    uint8_t simUncovered_ {0};
    uint8_t simChangedInputs_ {0};
};
/** @brief Summarizes attempt acceptance and per-field reload outcomes. */
struct SimAccountReloadResult {
    bool simAcceptedAttempt_ {false};
    size_t simAcceptedFields_ {0};
    size_t simConflictedFields_ {0};
    bool simRoleMembershipEligible_ {false};
    std::map<SimSubscriptionId, SimAccountReloadRowResult> simRows_ {};
};
/** @brief Selects whether reload-driven removal requires a newer store image. */
enum class SimAccountRemovalEvidencePolicy { ALLOW_UNCERTIFIED, REQUIRE_CERTIFIED };
/** @brief Identifies fields whose in-flight operations must not be reloaded. */
struct SimAccountReloadPending {
    SimSubscriptionId simSubscription_;
    uint8_t simFields_;
};
/**
 * @brief Owns accepted account identities and versioned read projections.
 *
 * Reload, metadata, discovery, and activation results enter this registry. Field
 * revisions and image protection reject stale read results without turning the
 * store into a second Account owner.
 *
 * @note This class is not synchronized internally; its caller uses the topology
 *       commit domain to serialize mutations.
 */
class SimAccountRegistry final {
public:
    /**
     * @brief Returns a value copy of an account.
     * @param[in] subscription Stable subscription identity to read.
     * @return The account copy, or nullopt when absent.
     */
    std::optional<SimAccountRecord> Read(SimSubscriptionId subscription) const;
    /**
     * @brief Copies accepted Historical rows in ascending subscription order.
     * @return Every Historical projection, including inactive accounts and accounts without a slot.
     * @pre The caller holds the Account commit lock for the entire copy.
     */
    std::vector<SimHistoricalAccountSnapshot> ReadHistoricalAccounts() const;
    /**
     * @brief Distinguish an empty Historical list from a missing subscription without copying private fields.
     * @return Whether at least one accepted Historical projection exists.
     */
    bool HasHistoricalAccounts() const;
    /**
     * @brief Search the positive-label prefix of Historical rows in subscription order.
     * @param[in] iccid Identity last observed at the requested MEP endpoint.
     * @return The matching eSIM label before the first nonpositive label, or no override.
     */
    std::optional<int32_t> FindLastEsimLabel(const std::string &iccid) const;
    /** @brief Tests the stored Current row even after Card invalidated the live binding during a remap. */
    bool HasCurrentEsim(SimSlotId slot) const;
    /**
     * @brief Finds the subscription whose stable identity matches @p iccid.
     * @param[in] iccid Nonempty provider identity to match.
     * @return The unique subscription, or nullopt when no accepted row matches.
     */
    std::optional<SimSubscriptionId> FindByIccid(const std::string &iccid) const;
    /**
     * @brief Creates a generation-specific reload ticket for one read view.
     * @param[in] view Current or Historical projection to reload.
     * @return A qualified ticket, or attempt zero when the sequence is exhausted.
     */
    SimAccountReloadTicket BeginReload(SimAccountReadView view);
    /**
     * @brief Conditionally merges one complete store snapshot into the registry.
     *
     * Stale, incomplete, duplicate, or identity-conflicting snapshots are not
     * published. Pending writes and discovery operations protect their fields
     * and membership from older images.
     *
     * @return Field, row, and role-membership acceptance for this attempt.
     */
    SimAccountReloadResult AcceptReload(const SimAccountReloadTicket &ticket, bool isCompleteSnapshot,
        const std::vector<SimAccountRecord> &loaded, const std::vector<uint8_t> &validFields = {},
        const std::optional<SimAccountLoadImage> &image = {}, const std::vector<SimAccountReloadPending> &pending = {},
        bool hasPendingDiscoveries = false,
        SimAccountRemovalEvidencePolicy removalEvidencePolicy = SimAccountRemovalEvidencePolicy::ALLOW_UNCERTIFIED);
    /**
     * @brief Ensures reload-protection entries exist for both account views.
     * @param[in] id Account subscription being protected.
     */
    void ReserveReloadFieldProtection(SimSubscriptionId id);
    /**
     * @brief Protects selected fields against older provider images.
     * @param[in] id Protected account identity.
     * @param[in] view Projection whose fields are protected.
     * @param[in] fields Reload-field bit mask.
     * @param[in] position Optional provider image floor.
     */
    void ProtectReloadFields(SimSubscriptionId id, SimAccountReadView view, uint8_t fields,
        std::optional<SimStorePosition> position);
    /**
     * @brief Protects membership and fields published by account discovery.
     * @param[in] id Provider-assigned subscription that the registry already contains.
     * @param[in] current Whether Current membership was observed.
     * @param[in] label Whether discovery wrote the label field.
     * @param[in] position Optional store image floor proving the observation.
     */
    void ProtectDiscovery(SimSubscriptionId id, bool current, bool label, std::optional<SimStorePosition> position);
    /**
     * @brief Returns a value copy of one projection.
     * @param[in] subscription Accepted account identity.
     * @param[in] view Requested projection view.
     * @return The projection copy, or nullopt when the account/view is absent.
     */
    std::optional<SimAccountProjection> ReadProjection(SimSubscriptionId subscription, SimAccountReadView view) const;
    /**
     * @brief Accepts a visible number only at the expected number revision.
     * @param[in] subscription Account receiving the projection.
     * @param[in] view Current or Historical projection.
     * @param[in] expectedNumberRevision Revision captured by the writer.
     * @param[in] number Confirmed visible number.
     * @return Accepted, missing account/projection, or ChangedInputs.
     */
    SimAccountAcceptance AcceptNumberVisibility(SimSubscriptionId subscription, SimAccountReadView view,
        uint64_t expectedNumberRevision, const std::u16string &number);
    /**
     * @brief Accepts an active projection at the expected active revision.
     * @param[in] subscription Account receiving the projection.
     * @param[in] view Current or Historical projection.
     * @param[in] expectedActiveRevision Revision captured by the writer.
     * @param[in] active Confirmed active value.
     * @return Acceptance disposition.
     */
    SimAccountAcceptance AcceptActiveProjection(SimSubscriptionId subscription, SimAccountReadView view,
        uint64_t expectedActiveRevision, bool active);
    /**
     * @brief Accepts a display name at the expected name revision.
     * @param[in] subscription Account receiving the projection.
     * @param[in] view Current or Historical projection.
     * @param[in] expectedNameRevision Revision captured by the writer.
     * @param[in] name Confirmed display name.
     * @return Acceptance disposition.
     */
    SimAccountAcceptance AcceptDisplayName(SimSubscriptionId subscription, SimAccountReadView view,
        uint64_t expectedNameRevision, const std::u16string &name);
    /**
     * @brief Accepts a legacy label at the expected label revision.
     * @param[in] subscription Account receiving the projection.
     * @param[in] view Current or Historical projection.
     * @param[in] expectedLabelRevision Revision captured by the writer.
     * @param[in] legacyLabel Confirmed provider label.
     * @return Acceptance disposition.
     */
    SimAccountAcceptance AcceptLabel(SimSubscriptionId subscription, SimAccountReadView view,
        uint64_t expectedLabelRevision, int32_t legacyLabel);
    /**
     * @brief Confirms an IMS preference write without inventing a cached value.
     * @param[in] subscription Account receiving the revision.
     * @param[in] view Current or Historical projection.
     * @param[in] expectedImsRevision Revision captured by the writer.
     * @return Acceptance disposition for the expected IMS revision.
     */
    SimAccountAcceptance ConfirmImsPreferenceWrite(SimSubscriptionId subscription, SimAccountReadView view,
        uint64_t expectedImsRevision);
    /**
     * @brief Accepts an observed IMS preference at the expected revision.
     * @param[in] subscription Account receiving the value.
     * @param[in] view Current or Historical projection.
     * @param[in] expectedImsRevision Revision captured by the observer.
     * @param[in] preference Confirmed IMS preference.
     * @return Acceptance disposition.
     */
    SimAccountAcceptance AcceptImsPreference(SimSubscriptionId subscription, SimAccountReadView view,
        uint64_t expectedImsRevision, int32_t preference);
    /**
     * @brief Publishes account and projection fields prepared by discovery.
     *
     * Both projections are published together, or none of them when one is rejected.
     * @param[in] account Provider-confirmed account and projection values.
     * @param[in] rewriteLabel Whether discovery owns a label update.
     * @param[in] position Optional store-image floor for protection.
     * @return Acceptance disposition.
     */
    SimAccountAcceptance PublishDiscovery(const SimAccountRecord &account, bool rewriteLabel,
        std::optional<SimStorePosition> position);
    /**
     * @brief Imports a new provider-assigned account identity.
     *
     * Only the first import takes a whole record. An account that already exists is updated field by field, so a
     * newer name or number is never overwritten by an older row.
     *
     * @param[in] account Complete record with a nonzero identity revision.
     * @return Accepted or ChangedInputs when the identity is invalid or reused.
     */
    SimAccountAcceptance AcceptDiscoveredAccount(const SimAccountRecord &account);
    /**
     * @brief Merges allowed reload fields if identity and revisions still match.
     * @param[in] subscription Account being merged.
     * @param[in] view Selected projection.
     * @param[in] expectedIdentityRevision Identity generation captured at load start.
     * @param[in] expected Expected field revisions.
     * @param[in] loaded Provider-loaded projection.
     * @param[in] allowedFields Reload columns permitted by pending/evidence checks.
     * @return Whether the identity matched, and the accepted columns.
     */
    SimAccountReloadAcceptance AcceptReloadProjection(SimSubscriptionId subscription, SimAccountReadView view,
        uint64_t expectedIdentityRevision, const SimAccountFieldRevisions &expected,
        const SimAccountProjection &loaded, uint8_t allowedFields = ReloadAllFields);
private:
    /** @brief Reload membership, identity, and per-field protection for one account. */
    struct Membership {
        uint64_t simContinuousSince_ {0}; // Membership clock when the account was added; zero if it is not present.
        std::string simIccid_;
        SimStoreImageFloor simMembershipFloor_;
        std::array<SimStoreImageFloor, RELOAD_COLUMNS> simFields_ {}; // In the bit order of SimAccountReloadColumn.
    };
    /** @brief Inputs, evidence and result of one AcceptReload call. It refers to the arguments of that call. */
    struct ReloadMerge {
        const SimAccountReloadTicket &simTicket_;
        const std::optional<SimAccountLoadImage> &simImage_;
        const std::vector<SimAccountReloadPending> &simPending_;
        bool simHasPendingDiscoveries_;
        bool simRequiresCertifiedRemoval_; // Removing or reviving an account needs a newer image than the last one.
        std::set<SimSubscriptionId> simLoadedIds_ {};
        SimAccountReloadResult simResult_ {};

        /** @return Position of the image if it proves which accounts exist. */
        std::optional<SimStorePosition> MembershipImage() const;
        /** @return Position of the image if it covers the given column. */
        std::optional<SimStorePosition> FieldImage(uint8_t field) const;
        /** @return Columns of the account that still have a store operation in progress. */
        uint8_t PendingFields(SimSubscriptionId id) const;
        /** @return True when the image is not the one that the last membership change was based on. */
        bool IsNewerMembership(const Membership &member) const;
        void RejectRow(SimSubscriptionId id, uint8_t columns);
    };

    static std::optional<SimAccountProjection> &Projection(SimAccountRecord &record, SimAccountReadView view);
    static const std::optional<SimAccountProjection> &Projection(const SimAccountRecord &record,
        SimAccountReadView view);
    /** @brief Finds the projection that a field write applies to; null when the account or the view is missing. */
    SimAccountProjection *FindProjection(SimSubscriptionId subscription, SimAccountReadView view);
    /** @brief Explains why FindProjection returned null. */
    SimAccountAcceptance MissingReason(SimSubscriptionId subscription) const;
    /**
     * @brief Continues the revisions of a projection that was removed earlier from the same view.
     * @return False when the old revisions are used up; the account must then not be added again.
     */
    bool ContinueRetiredRevisions(SimSubscriptionId subscription, SimAccountReadView view,
        SimAccountProjection &projection) const;
    /** @brief Protects the membership and the given columns of an account against older images. */
    void ProtectMember(const SimAccountRecord &account, SimAccountReadView view, uint8_t fields,
        std::optional<SimStorePosition> position);
    bool MatchesKnownIccid(SimSubscriptionId id, const std::string &iccid) const;
    bool IsConsistentSnapshot(SimAccountReadView view, const std::vector<SimAccountRecord> &loaded,
        std::set<SimSubscriptionId> &loadedIds) const;
    void MergeLoadedRow(ReloadMerge &merge, const SimAccountRecord &row, uint8_t columns);
    static void RecordMergedFields(ReloadMerge &merge, Membership &member, uint8_t accepted);
    bool MayMergeRow(const ReloadMerge &merge, SimSubscriptionId id, uint8_t columns, bool stableMember);
    static uint8_t UncoveredColumns(const ReloadMerge &merge, const Membership &member, uint8_t changedColumns);
    void RemoveUnloadedAccounts(ReloadMerge &merge);
    bool MayRemoveAccount(const ReloadMerge &merge, const SimAccountRecord &account, const Membership &member);

    /** @brief Accepted records indexed by sparse subscription identity. */
    std::map<SimSubscriptionId, SimAccountRecord> simAccounts_;
    /** @brief Latest issued reload attempt for each view. */
    std::map<SimAccountReadView, uint64_t> simIssuedLoads_;
    /** @brief Latest consumed reload attempt for each view. */
    std::map<SimAccountReadView, uint64_t> simConsumedLoads_;
    /** @brief Membership generations used to reject stale removals. */
    std::map<SimAccountReadView, std::map<SimSubscriptionId, uint64_t>> simMembershipVersions_;
    /**
     * @brief Field revisions of projections that were removed.
     *
     * A recreated projection continues these revisions. Otherwise a number write prepared for the old projection could
     * match the new one by chance.
     */
    std::map<SimAccountReadView, std::map<SimSubscriptionId, SimAccountFieldRevisions>> simRetiredFieldRevisions_;
    /** @brief Per-view reload membership and provider-image protection. */
    std::map<SimAccountReadView, std::map<SimSubscriptionId, Membership>> simReloadMembers_;
    /** @brief Monotonic membership clock retained across removals. */
    uint64_t simMembershipClock_ {0};
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_TOPOLOGY_DOMAIN_ACCOUNT_REGISTRY_H
