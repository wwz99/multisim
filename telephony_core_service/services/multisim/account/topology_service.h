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

/** @file Declares the single Account commit boundary for bindings, discovery, reload, and metadata. */

#ifndef OHOS_TELEPHONY_MULTISIM_TOPOLOGY_TOPOLOGY_SERVICE_H
#define OHOS_TELEPHONY_MULTISIM_TOPOLOGY_TOPOLOGY_SERVICE_H

#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include "account/topology_requests.h"
#include "account/profile/profile_account.h"
#include "infrastructure/request/runtime_operation_store.h"
#include "account/account_registry.h"
#include "account/binding_index.h"
#include "account/discovery/discovery_observation_ledger.h"
#include "account/activation/activation_progress.h"
#include "account/account_store.h"
#include "account/account_role_planning_port.h"
#include "account/discovery/card_observation_port.h"
#include "role_assignment/primary/primary_topology_port.h"

namespace OHOS::Telephony::MultiSim {
struct SimLegacyAccountRemovalOptions;
/** @brief Account identity and field revisions affected by one reload request. */
struct SimReloadAccountInput {
    SimSubscriptionId simSubscription_;
    uint64_t simExpectedIdentityRevision_;
    SimAccountFieldRevisions simExpectedFields_;
};
/** @brief Correlated store request, registry ticket, and role snapshot revision. */
struct SimReloadRequest {
    SimAccountLoadRequest simStoreRequest_;
    SimAccountReloadTicket simAcceptance_; // Account's own attempt and membership snapshot for this view.
    uint64_t simExpectedRoleProjectionRevision_;
    std::vector<SimReloadAccountInput> simAffected_;
};
/** @brief Separate legacy, Account, and Role Assignment acceptance for a reload. */
struct SimReloadResult {
    bool simAdmitted_ {false};
    int32_t simLegacyResult_ {-1};
    bool simLegacyReturn_ {false};
    SimAccountReloadResult simAccounts_ {};
    SimRoleReloadDisposition simRoles_ {SimRoleReloadDisposition::Rejected};
};
/**
 * @brief Owns Account discovery, binding, reload, metadata, and activation facts.
 *
 * Public methods form the Account acceptance boundary. They publish short commit
 * changes under @c simCommitMutex_ and perform store or cross-owner calls after
 * releasing that lock, then revalidate original identities and versions.
 *
 * A new card becomes an account in four steps: reserve the observation, look the ICCID up in the store, let Role
 * Assignment reserve the initial roles, and write the row once. After each call made without the lock the service
 * checks again that the same card is present and that the reservations still hold. A row that was written for a card
 * removed meanwhile becomes a Historical account only and is never bound to the next card. A write with an unknown
 * result is kept for reconciliation.
 *
 * Current and Historical reloads are separate attempts. A failed or outdated load leaves its view unchanged, does not
 * stop the other view, and never overwrites a field that was written after the load started.
 *
 * @note Store calls, Role Assignment calls, and runtime I/O must not execute while
 *       this service's commit lock is held.
 */
class SimTopologyService final : public SimCardObservationSink, public SimPrimaryTopologyPort {
public:
    /**
     * @brief Constructs the Account graph around borrowed ports.
     * @param[in] catalog Slot topology borrowed for the service lifetime.
     * @param[in] store Account persistence port borrowed for the service lifetime.
     * @param[in] epoch Runtime generation used by requests and observations.
     * @param[in] readLegacySlotFacts Optional Host source for device facts, called outside the Account commit lock.
     */
    SimTopologyService(const SimSlotCatalog &catalog, SimAccountStore &store, SimRuntimeEpoch epoch,
        std::function<std::optional<SimLegacyAccountSlotFacts>(SimSlotId)> readLegacySlotFacts = {});
    /** @brief Keep each admission and its release obligation under a single owner. */
    SimTopologyService(const SimTopologyService &) = delete;
    /** @brief Preserve outstanding admissions when another graph exists. */
    SimTopologyService &operator=(const SimTopologyService &) = delete;
    /** @brief Keep the owner stable throughout in-flight discovery. */
    SimTopologyService(SimTopologyService &&) = delete;
    /** @brief Prevent moving outstanding responsibilities between epochs. */
    SimTopologyService &operator=(SimTopologyService &&) = delete;
    /** @brief Clears Provider rows for the slot using the current Legacy-compatible device facts. */
    bool ForgetSlotAccounts(SimSlotId slot);
    /** @brief Runs the monitor cleanup only for the indicated remap, never for a replacement card. */
    bool ForgetRemappedSlot(SimSlotId slot, uint64_t sequence);
    /** @brief Applies explicit legacy columns under the same slot reservation as device-driven removal. */
    bool ForgetSlotAccounts(SimSlotId slot, const SimLegacyAccountRemovalOptions &options, SimAccountStore &store);
    /**
     * @brief Binds the Role Assignment port before the graph is published.
     * @param[in] roles Borrowed Role Assignment implementation.
     * @pre Called before account operations that require role planning.
     */
    void BindRolePlanner(SimAccountRolePlanningPort &roles);
    /**
     * @brief Records whether the card objects of a slot have been created.
     * @param[in] slot Configured slot.
     * @param[in] assembled New state.
     * @return False for an unknown slot, or when a slot that still has a binding would be cleared.
     */
    bool AcceptSlotAssembly(SimSlotId slot, bool assembled);
    /** @brief Returns the current binding for @p slot, or nullopt when absent. */
    std::optional<SimBindingRef> FindBinding(SimSlotId slot) const;
    /**
     * @brief Returns a snapshot of one account view.
     * @param[in] subscription Stable account identity.
     * @param[in] view Current or Historical projection.
     * @return Snapshot, or nullopt if the requested projection is absent.
     */
    std::optional<SimAccountView> ReadAccount(SimSubscriptionId subscription,
        SimAccountReadView view = SimAccountReadView::Current) const;
    /**
     * @brief Captures the complete accepted Historical view under the Account commit lock.
     * @return Owned copies in subscription order, including rows with no Current binding.
     */
    std::vector<SimHistoricalAccountSnapshot> ReadHistoricalAccounts() const;
    /** @brief Returns the Current account bound to a slot, or no value when the slot has none. */
    std::optional<SimAccountView> ReadAccountAtSlot(SimSlotTarget origin) const;
    /**
     * @brief Stores a display name for the account bound to a slot and updates the cache after the write.
     * @param[in] origin Slot selected by the caller.
     * @param[in] name New display name.
     * @param[in] completion Route for the legacy result.
     * @return Success, or the first reason why the write was not accepted in every view. The row can already be stored
     *         then. DatabaseWriteFailed also covers an unknown effect, which stays pending for reconciliation.
     */
    SimAccountMetadataResult SetDisplayName(SimSlotTarget origin, const std::u16string &name,
        const SimCompletionPlan &completion);
    /**
     * @brief Stores a label for the account with the given ICCID, whether or not its card is inserted.
     * @param[in] iccid Stable card identity.
     * @param[in] legacyLabel Legacy label index, 1 to 10.
     * @param[in] completion Route for the legacy result.
     * @return Same meaning as for SetDisplayName, or InvalidLabel for a label outside the range or an empty ICCID.
     */
    SimAccountMetadataResult SetSimLabel(const std::string &iccid, int32_t legacyLabel,
        const SimCompletionPlan &completion);
    /**
     * @brief Store an unmounted profile with the roles reserved for one initial insert.
     * @param[in] profile Caller-supplied ICCID, label and operator name.
     * @param[in,out] provider Synchronous storage in the account reload domain.
     * @param[in] notify Borrowed optional account notification after Historical reload.
     * @return Zero for a positive insert status even if the reload fails, otherwise -1.
     */
    int32_t InsertEsimData(const SimProfileData &profile, SimProfileProvider &provider,
        const std::function<void()> &notify);
    /**
     * @brief Update one operator column and reload Historical even when the Provider rejects it.
     * @param[in] iccid Original ICCID predicate.
     * @param[in] name Replacement operator text.
     * @param[in,out] provider Synchronous storage in the account reload domain.
     * @return Original update result or -1 after admission closes.
     */
    int32_t UpdateEsimOpName(const std::string &iccid, const std::string &name, SimProfileProvider &provider);
    /**
     * @brief Resolve a historical eSIM subscription and write only its ICCID label.
     * @param[in] subscription Persistent identity independent of the current binding.
     * @param[in] label Manager label in the inclusive range 1 to 10.
     * @param[in] completion Original route for the synchronous metadata request.
     * @param[in] errors Legacy error mapping provided by the host.
     * @param[in] notify Optional synchronous notification for whole success only.
     * @return Zero on success, otherwise the first validation, history, storage or conflict error.
     */
    int32_t SetSimLabelIndex(SimSubscriptionId subscription, int32_t label, const SimCompletionPlan &completion,
        const SimProfileErrors &errors, const std::function<void()> &notify);
    /**
     * @brief Read the current label or recover it from the original disable key for an unmounted eSIM.
     * @param[in] slot Logical slot in the host catalog.
     * @param[in] read Synchronous parameter reader, called outside the commit lock.
     * @return Display type and label, or no result for an unknown slot or unavailable device facts.
     */
    std::optional<SimProfileLabel> GetSimLabel(SimSlotId slot, const SimProfileParameterRead &read) const;
    /** @brief Returns the number of metadata writes awaiting reconciliation. */
    size_t PendingMetadataCount() const;
    /** @brief Returns value snapshots of metadata operations awaiting reconciliation. */
    std::vector<SimAccountMetadataEvidence> ReadPendingMetadata() const;
    /**
     * @brief Settles a metadata write whose result was unknown, using evidence for that same write.
     * @param[in] operation Identity of the original write.
     * @return True when the evidence was conclusive and the operation is settled.
     */
    bool ReconcileMetadata(const SimAccountMetadataOperation &operation);
    /**
     * @brief Stores the IMS preference of the account bound to a slot.
     * @param[in] origin Slot selected by the caller.
     * @param[in] preference Legacy preference value.
     * @param[in] completion Route for the legacy result.
     * @return The provider result, or -1 when the write did not finish.
     */
    int32_t SaveImsPreference(SimSlotTarget origin, int32_t preference, const SimCompletionPlan &completion);
    /**
     * @brief Queries IMS preference by the current bound ICCID.
     * @param[in] origin Legacy slot target.
     * @param[out] preference Value on Value response; otherwise legacy UNKNOWN.
     * @return Legacy call result; zero preserves the successful fallback path.
     */
    int32_t QueryImsPreference(SimSlotTarget origin, int32_t &preference);
    /**
     * @brief Captures the binding and field revisions that a number write must still match when it finishes.
     * @param[in] origin Slot selected by the caller.
     * @param[in] session Card session that the number belongs to.
     * @return The captured target, or no value when the slot is no longer bound through this session.
     */
    std::optional<SimNumberExecutionTarget> PrepareNumberTarget(SimSlotTarget origin,
        const SimSessionRef &session) const;
    /**
     * @brief Stores a number in the account after the card accepted it.
     * @param[in] target Target captured before the card write.
     * @param[in] number Number written to the card.
     * @param[in] original Request step of the card write.
     * @return Acceptance of the store write and of both account projections.
     */
    SimNumberAcceptance AcceptNumberAfterCardWrite(const SimNumberExecutionTarget &target, const std::u16string &number,
        SimStepRef original);
    /**
     * @brief Stores a number that a query found on the card or in IMS. The card itself is not written.
     * @param[in] target Target captured by the query.
     * @param[in] number Number to store.
     * @return Acceptance of the store write and of both account projections.
     */
    SimNumberAcceptance AcceptIndependentNumberBackwrite(const SimNumberExecutionTarget &target,
        const std::u16string &number);
    /**
     * @brief Captures the revisions of one view before its rows are loaded.
     * @param[in] view Current or Historical accounts.
     * @return Request that AcceptAccountReload compares with the state at that time.
     */
    SimReloadRequest PrepareAccountReload(SimAccountReadView view);
    /**
     * @brief Merges loaded rows into the view unless it changed in the meantime.
     * @param[in] request Request returned by PrepareAccountReload.
     * @param[in] loaded Rows and result of the matching store call.
     * @return Separate results for the account fields and for the role fields.
     */
    SimReloadResult AcceptAccountReload(const SimReloadRequest &request, const SimAccountLoadResult &loaded);
    /**
     * @brief Prepares, loads and accepts one view.
     * @param[in] view Current or Historical accounts.
     * @return Separate results for the account fields and for the role fields.
     */
    SimReloadResult ReloadAccounts(SimAccountReadView view);
    /** @brief Prevents new reloads and revokes outstanding role deliveries. */
    void SealReload();
    /**
     * @brief Records an ordered card observation without starting store I/O.
     * @param[in] observation Session, sequence and ICCID reported by Card.
     * @return True if accepted. Reject sealed, removing, invalid, stale or reserved identities.
     * @note Card may report the same generation again after the original ICCID reservation ends.
     */
    bool RegisterCardDiscoveryObservation(const SimCardDiscoveryObservation &observation) override;
    /**
     * @brief Compares an ICCID with the one recorded for a session.
     * @param[in] session Card session to look up.
     * @param[in] iccid Identity to compare.
     * @return No value when this session has no recorded observation.
     */
    std::optional<bool> MatchesObservedIdentity(const SimSessionRef &session, const std::string &iccid) const override;
    /**
     * @brief Withdraws an observed identity that has not produced a binding yet.
     * @param[in] session Session that reported the identity.
     * @param[in] sequence Sequence of that observation.
     * @return True when the observation was current and is now withdrawn.
     */
    bool RevokePendingIdentity(const SimSessionRef &session, uint64_t sequence) override;
    /** @brief Receives @p observation and initiates the normal discovery pipeline. */
    void AcceptCardDiscoveryObservation(const SimCardDiscoveryObservation &observation) override;
    /**
     * @brief Discovers or rebinds an account from one ordered Card observation.
     *
     * The pipeline fixes an admission and binding revision, performs match and
     * storage calls without the commit lock, and only then accepts role, account,
     * and binding effects against the original observation.
     */
    SimDiscoveryAcceptance DiscoverAccount(const SimCardDiscoveryObservation &observation) override;
    /**
     * @brief Continues a discovery that waits for store or role evidence.
     * @param[in] observation Observation that started the discovery.
     * @return True only when this call settled the original responsibility. Publication is independent.
     * @retval false No matching idle request or its evidence or role confirmation is still outstanding.
     * @note Stop preserves this path. Reconciliation never resends the write. A cached assignment is
     *       checked against current Account ownership before reusing the original proof.
     */
    bool ReconcileDiscovery(const SimCardDiscoveryObservation &observation);
    /**
     * @brief Continues a discovery that waits for store or role evidence.
     * @param[in] call Identity of the original store call.
     * @return True only when this call settled the original responsibility. Publication is independent.
     * @retval false No matching idle request or its evidence or role confirmation is still outstanding.
     * @note Stop preserves this path. Reconciliation never resends the write. A cached assignment is
     *       checked against current Account ownership before reusing the original proof.
     */
    bool ReconcileDiscovery(SimDiscoveryCallRef call);
    /** @brief Prevents new discovery admissions while preserving pending completion. */
    void SealDiscovery();
    /** @brief Returns the number of discovery calls awaiting settlement. */
    size_t PendingDiscoveryCount() const;
    /**
     * @brief Progress reported for each discovery during drain.
     *
     * WaitingEvidence accepts compatible fragments. ConflictingEvidence isolates a contradiction.
     * PartialWrite retains a finished, complete split between applied and unapplied columns.
     * A later contradiction escalates the split to ConflictingEvidence without losing either mask.
     * Both investigation phases require an independent final disposition for the original call.
     */
    enum class DiscoveryPhase {
        Matching, WaitingMatch, Planning, Writing, WaitingEvidence, Finalizing, ConflictingEvidence, PartialWrite
    };
    /** @brief Diagnostic receipt for one retained discovery responsibility. */
    struct DiscoveryReceipt {
        SimDiscoveryCallRef simCall_;
        DiscoveryPhase simPhase_;
        bool simExecuting_;
        uint16_t simApplied_;
        uint16_t simNotApplied_;
        std::optional<uint64_t> simRoleToken_;
        std::optional<SimBindingRef> simPublished_;
    };
    /** @brief Returns a receipt for exact @p call, or nullopt if absent. */
    std::optional<DiscoveryReceipt> ReadDiscoveryReceipt(SimDiscoveryCallRef call) const;
    /** @brief Returns value snapshots of every pending discovery. */
    std::vector<DiscoveryReceipt> ReadPendingDiscoveries() const;
    /** @brief Invalidates the ordered Card session and binding in @p invalidation. */
    void AcceptCardSessionInvalidation(const SimCardSessionInvalidation &invalidation) override;
    // Application ingress after the original provider write is confirmed. It does not
    // allocate identities or expose the private registries.
    /**
     * @brief Accepts a discovery whose provider write was confirmed by ingress.
     * @param[in] observation Original Card source observation.
     * @param[in] account Provider-confirmed account to import or verify.
     * @param[in] stored Confirmed original storage result.
     * @return Published binding, or nullopt for conflict/unconfirmed storage.
     */
    std::optional<SimBindingRef> AcceptStoredDiscovery(const SimCardDiscoveryObservation &observation,
        const SimAccountRecord &account, const SimAccountDiscoveryStoreResult &stored);
    /** @brief Removes exact @p expected binding and advances its slot revision. */
    void AcceptCardRemoval(const SimBindingRef &expected);
    /** @brief Issues the admission for an activation before its device call. @see SimActivationProgress::Prepare */
    std::optional<SimActivationTransition> PrepareActivationProgress(const SimActivationTransition &transition);
    /** @brief Sets the legacy progress flag for a prepared activation. @see SimActivationProgress::Begin */
    bool BeginActivationProgress(const SimActivationTransition &transition);
    /** @brief Updates the flag on behalf of the activation that owns it. @see SimActivationProgress::Accept */
    bool AcceptActivationProgress(const SimStepRef &owner, const SimSessionRef &session, bool inProgress);
    /** @brief Reads the legacy progress fact for @p slot. */
    bool ReadLegacyActivationProgress(SimSlotId slot) const;
    /**
     * @brief Accepts activation's expected active projection revision.
     * @param[in] subscription Account identity.
     * @param[in] view Projection receiving the update.
     * @param[in] expectedActiveRevision Revision captured by activation.
     * @param[in] active Confirmed active value.
     * @return Registry acceptance disposition.
     */
    SimAccountAcceptance AcceptActivationProjection(SimSubscriptionId subscription, SimAccountReadView view,
        uint64_t expectedActiveRevision, bool active);
    /** @brief Returns current binding, ICCID, and active facts for @p slot, or nullopt. */
    std::optional<SimPrimaryTargetFacts> ReadPrimaryTarget(SimSlotId slot) const override;
    /**
     * @brief Runs a short Role Assignment admission action if exact active target facts hold.
     * @param[in] expected Original Account facts to revalidate.
     * @param[in] admit Short non-I/O effect registration called while facts are stable.
     * @warning @p admit must not perform blocking I/O or delivery while the lock is held.
     */
    bool WithCurrentPrimaryTarget(const SimPrimaryTargetFacts &expected,
        const std::function<void()> &admit) const override;
    /** @see SimPrimaryTopologyPort::WithCurrentDefaultDataTarget */
    bool WithCurrentDefaultDataTarget(const SimPrimaryTargetFacts &target,
        const std::function<void()> &accept) const override;
    /** @brief Returns the number-operation source session for @p slot, or nullopt. */
    std::optional<SimSessionRef> ReadNumberSession(SimSlotId slot) const;
    /** @brief Reserved route hook for @p parent/@p target; currently admits no route. */
    std::optional<SimRequestId> BeginRouteMapping(const SimStepRef &parent, SimSlotTarget target) override;
private:
    /** @brief Reserves a slot across fact reads, Provider update and reloads, without holding a lock during I/O. */
    bool RemoveSlotAccounts(SimSlotId slot, const SimLegacyAccountRemovalOptions *requested,
        std::optional<uint64_t> remapSequence = std::nullopt);
    /** @brief Only accessed under the Account commit lock. Unrelated slots retain independent admission. */
    std::set<SimSlotId> simRemovingSlots_;
    /** @brief One pending label exemption per slot, guarded by simCommitMutex_ until the Provider attempt. */
    std::map<SimSlotId, uint64_t> simRemappedSlots_;
    /** @brief Reserves the ICCID of an observation; returns null when the discovery may not start. */
    std::optional<SimDiscoveryStoreTicket> AdmitDiscovery(const SimCardDiscoveryObservation &observation);
    /** @brief Checks that the stored row, if any, belongs to the observed card and can be bound to its slot. */
    bool AcceptDiscoveryMatch(const SimDiscoveryStoreTicket &ticket, const SimAccountIdentityMatch &matched);
    /** @brief Records the plan and allows its only write, unless the card or the service state has changed. */
    bool GrantDiscoveryWrite(const SimDiscoveryStoreTicket &ticket, const SimAccountDiscoveryWritePlan &plan,
        const std::optional<SimAccountStorageRow> &existing);
    /**
     * @brief Evaluate the original write or a later proof and hand a settled outcome to Role Assignment.
     * @param[in] call Admitted discovery with exclusive execution for this attempt.
     * @param[in] result Borrowed evidence, or no value to retry a previously proven projection.
     * @return Original storage observations and whether this attempt published a binding.
     * @note The commit lock protects evidence and phase changes. Role calls run after unlocking.
     */
    SimDiscoveryAcceptance ContinueDiscovery(SimDiscoveryCallRef call,
        const std::optional<SimAccountDiscoveryStoreResult> &result);
    /**
     * @brief Check the accumulated identity under the commit lock before transferring it to Role Assignment.
     * @param[in] call Executing original discovery with complete applied evidence.
     * @param[in,out] acceptance Original storage result, updated after Account accepts the projection.
     * @return True when ready to finalize, false when awaiting a correction or owner retry.
     * @note The role call runs outside the lock. Concurrent handoffs of the same ID are deferred.
     */
    bool PublishDiscoveredAccount(SimDiscoveryCallRef call, SimDiscoveryAcceptance &acceptance);
    /** @brief Settles the exact original Role Assignment reservation. */
    bool FinalizeDiscovery(SimDiscoveryCallRef call);
    /** @brief Marks an executing discovery as returned to a waiting phase. */
    void MarkDiscoveryReturned(SimDiscoveryCallRef call);
    /** @brief Finishes a discovery whose write is known not sent or not attempted. */
    void FinishWithoutWrite(SimDiscoveryCallRef call);

    /** @brief A subscription targets only historical eSIMs. Direct ICCID writes allow other known accounts. */
    using MetadataTarget = std::variant<SimSlotTarget, std::string, SimSubscriptionId>;
    /** @brief New value of one field: name and number are text, label and IMS preference are integers. */
    struct MetadataValue {
        SimAccountMetadataField simField_;
        std::u16string simText_;
        int32_t simInteger_;
        static MetadataValue Text(SimAccountMetadataField field, const std::u16string &text)
        { return {field, text, 0}; }
        static MetadataValue Integer(SimAccountMetadataField field, int32_t integer) { return {field, {}, integer}; }
    };
    /** @brief Account that a metadata write starts from, and its binding when the write addresses a slot. */
    struct MetadataAccount {
        SimAccountRecord simAccount_;
        std::optional<SimBindingRef> simBinding_;
    };
    /** @brief Result of one metadata storage call and its Account cache acceptances. */
    struct MetadataWriteResult {
        SimAccountMetadataResult simAcceptance_;
        SimAccountMetadataOutcome simOutcome_ {};
        bool simCurrentAccepted_ {false};
        bool simHistoricalAccepted_ {false};
        int32_t RawResult() const { return simOutcome_.simCallFinished_ ? simOutcome_.simLegacyResult_ : -1; }
    };
    /** @brief Runs metadata conflict checks, external write, and original-result acceptance. */
    MetadataWriteResult UpdateMetadata(const MetadataTarget &target, const MetadataValue &value,
        const SimCompletionPlan &completion, const SimNumberExecutionTarget *number = nullptr,
        std::optional<SimStepRef> parent = std::nullopt);
    std::optional<MetadataAccount> FindMetadataAccount(const MetadataTarget &target) const;
    /** @brief Registers the write as pending; returns null when it overlaps another write to the same account. */
    std::optional<SimAccountMetadataOperation> BeginMetadataWrite(const SimAccountRecord &account,
        SimAccountMetadataField field, const SimCompletionPlan &completion, std::optional<SimStepRef> parent);
    /** @brief Calls the store. The commit lock must not be held. */
    SimAccountMetadataOutcome StoreMetadata(const SimAccountMetadataOperation &operation,
        const SimAccountRecord &account, const MetadataValue &value);
    /** @brief Ends the request. A write with an unknown effect stays pending until ReconcileMetadata settles it. */
    MetadataWriteResult SettleMetadataWrite(const SimAccountMetadataOperation &operation,
        const MetadataAccount &target, const MetadataValue &value, const SimAccountMetadataOutcome &outcome);
    /** @brief Runs the common tracked number metadata write. */
    SimNumberAcceptance WriteNumber(const SimNumberExecutionTarget &target, const std::u16string &number,
        std::optional<SimStepRef> parent);
    /** @brief Captures a number target while the commit lock is already held. */
    std::optional<SimNumberExecutionTarget> PrepareNumberTargetLocked(SimSlotTarget origin,
        const SimSessionRef &session) const;
    /** @brief Revalidates every identity and number revision in the original target. */
    bool StillMatchesNumberTarget(const SimNumberExecutionTarget &target) const;
    /** @brief Applies an accepted metadata write to still-matching account projections. */
    MetadataWriteResult AcceptMetadata(const MetadataAccount &target, const MetadataValue &value,
        const SimAccountMetadataOutcome &outcome);
    /** @return False when the field was written by someone else since @p expected was read. */
    bool AcceptMetadataInView(SimSubscriptionId subscription, SimAccountReadView view,
        const SimAccountFieldRevisions &expected, const MetadataValue &value, std::optional<SimStorePosition> position);
    /** @brief Reports a pending metadata write to the field, or to any field if the store writes whole rows. */
    bool HasPendingMetadata(SimSubscriptionId subscription, SimAccountMetadataField field) const;
    /** @brief Reports a pending discovery that may write the field. */
    bool HasPendingDiscoveryWrite(const std::string &iccid, SimAccountMetadataField field) const;
    /** @brief Retained evidence and whether it may be reconciled later. */
    struct PendingMetadata {
        SimAccountMetadataEvidence simEvidence_;
        bool simReconcilable_ {false};
    };

    /** @brief Checks that a load answers exactly this request and that its rows can replace the view. */
    bool IsCompleteLoad(const SimReloadRequest &request, const SimAccountLoadResult &loaded) const;
    /** @brief Packs the role columns of a complete load; null when they do not match its account rows. */
    std::shared_ptr<SimRoleReloadDelivery> MakeRoleDelivery(const SimReloadRequest &request,
        const SimAccountLoadResult &loaded) const;
    /** @brief Lists the fields that a reload must not overwrite, because their store write is still in progress. */
    std::vector<SimAccountReloadPending> PendingReloadFields() const;
    /** @brief Revokes reload deliveries that have not been accepted yet. */
    void RevokeReloadRoles();
    /** @brief Maps a metadata field to its reload bit. */
    static uint8_t ReloadField(SimAccountMetadataField field);
    /** @brief Account records and independently protected projections. */
    SimAccountRegistry simAccounts_;
    /** @brief Weak reload-delivery permits for the two views; they cannot own delivery state. */
    std::array<std::weak_ptr<const SimRoleReloadDelivery>, 2> simReloadDeliveries_;
    /** @brief Admission state for new Current/Historical reloads. */
    bool simIsReloadOpen_ {true};
    /** @brief Accepted bindings and monotonic slot revisions. */
    SimBindingIndex simBindingIndex_;
    // Last published ICCID for the MEP display fallback only. The commit lock orders it with binding replacement.
    std::map<SimSlotId, std::string> simLastIccidBySlot_;
    /** @brief Ordered Card observations and storage admissions. */
    SimDiscoveryObservationLedger simDiscoveryObservationLedger_;
    /** @brief Borrowed persistence adapter used outside the commit lock. */
    SimAccountStore &simStorePort_;
    const std::function<std::optional<SimLegacyAccountSlotFacts>(SimSlotId)> simReadLegacySlotFacts_;
    /** @brief Borrowed Role Assignment port bound before publication; no ownership cycle. */
    SimAccountRolePlanningPort *simAccountRolePlanningPort_ {nullptr};
    /** @brief Legacy one-slot role-planning policy selected from catalog capacity. */
    bool simUseLegacySingleSlotRoles_ {false};
    /** @brief Serializes Account commit state; never spans external I/O. */
    mutable std::recursive_mutex simCommitMutex_;
    /** @brief Retained pending discovery across external calls and late evidence. */
    struct PendingDiscovery {
        SimDiscoveryStoreTicket simTicket_;
        DiscoveryPhase simPhase_ {DiscoveryPhase::Matching};
        bool simExecuting_ {true};
        std::optional<SimAccountRoleFragment> simRolePlan_ {};
        std::optional<SimAccountDiscoveryWritePlan> simPlan_ {};
        std::optional<SimAccountStorageRow> simMatched_ {};
        /** Tentative until ownership is checked again at the role handoff. */
        std::optional<SimSubscriptionId> simAssigned_ {};
        /** Only the executing call may hand this identity to Role Assignment outside the lock. */
        bool simProjectingRole_ {false};
        /** An explicit effect restricts later fragments but cannot supply any missing column. */
        enum class EffectConstraint { UNSPECIFIED, APPLIED, UNWRITTEN };
        EffectConstraint simEffectConstraint_ {EffectConstraint::UNSPECIFIED};
        int32_t simOriginalLegacyResult_ {0};
        uint16_t simApplied_ {0};
        uint16_t simNotApplied_ {0};
        bool simCallFinished_ {false};
        std::optional<SimInitialRoleFinalizationEvidence> simFinalization_ {};
        std::optional<SimBindingRef> simPublished_ {};
        std::optional<SimStorePosition> simPosition_ {};

        /**
         * @brief Isolate an ID now owned by another card before it can become a role identity.
         * @param[in] accounts Current registry borrowed under the Account commit lock.
         * @post A proven alias is isolated. Only a tentative insert ID may be replaced by a full correction.
         * @pre The original call has not entered finalization.
         */
        void IsolateAssignedAlias(const SimAccountRegistry &accounts);
        /**
         * @brief Retain effect constraints without deriving a column or identity from a return value.
         * @param[in] result Direct write result or evidence attributed to the same call.
         * @param[in] appliedColumns Previously accepted and newly attributed applied columns.
         * @param[in] unwrittenColumns Previously accepted and newly attributed unwritten columns.
         * @return True after retaining compatible constraints, false without changing prior evidence.
         * @pre The Account commit lock is held and the supplied masks are disjoint.
         */
        bool MergeEffect(const SimAccountDiscoveryStoreResult &result, uint16_t appliedColumns,
            uint16_t unwrittenColumns);
        /**
         * @brief Retain compatible fragments or isolate the original call for investigation.
         * @param[in] result Borrowed result with evidence checked against the original call.
         * @param[in] accounts Account registry borrowed to exclude subscription IDs owned by another card.
         * @pre The Account commit lock is held and the write plan exists.
         * @post An isolated call keeps its reservation until a complete disposition and role confirmation.
         */
        void MergeEvidence(const SimAccountDiscoveryStoreResult &result, const SimAccountRegistry &accounts);
        /**
         * @brief Check a replacement proof without borrowing any columns from the disputed result.
         * @param[in] result Original-call evidence already checked for identity and plan membership.
         * @return True only for a finished and explicitly confirmed whole-plan outcome.
         * @pre The Account commit lock is held and the original plan and evidence exist.
         */
        bool IsFinalDisposition(const SimAccountDiscoveryStoreResult &result) const;
        /**
         * @brief Check whether role and account projection can proceed.
         * @return True for a finished, undisputed write covering all columns with a valid subscription.
         */
        bool ProvesApplied() const;
        /**
         * @brief Check whether the original role reservation can close without a projection.
         * @return True for an undisputed, finished call with every planned column proven unwritten.
         */
        bool ProvesNotApplied() const;
    };
    /**
     * @brief Transfer a proven identity to Role Assignment after rechecking its current owner.
     * @param[in,out] pending Executing discovery, isolated if the ID is now owned by a neighbor.
     * @param[in,out] guard Account commit lock, released only while the role port runs.
     * @return True for role acceptance, false to wait for a correction or retry.
     * @pre The caller holds the commit lock and retains the entry through the transfer.
     * @post The lock is held again and the handoff marker has been cleared.
     */
    bool TryProjectRole(PendingDiscovery &pending, std::unique_lock<std::recursive_mutex> &guard);
    /** @brief Builds a value receipt from one pending discovery. */
    static DiscoveryReceipt MakeDiscoveryReceipt(SimDiscoveryCallRef call, const PendingDiscovery &pending);
    /** @brief Immutable epoch used to reject late discovery and reload identities. */
    const SimRuntimeEpoch simDiscoveryEpoch_;
    /** @brief Admission flag sealed independently from completion of pending discovery. */
    bool simIsAcceptingDiscovery_ {true};
    /** @brief Discovery responsibilities keyed by admission token. */
    std::map<uint64_t, PendingDiscovery> simPendingDiscoveries_;
    /** @brief Immutable metadata capability captured from the configured store. */
    const bool simSupportsMetadata_;
    /** @brief Immutable field-independence capability captured from the store. */
    const bool simHasIndependentMetadataFields_;
    /** @brief Request/effect lifecycle store for tracked metadata operations. */
    SimRuntimeOperationStore simMetadataOperations_;
    /** @brief Metadata responsibilities retained until completion or evidence settlement. */
    std::map<SimRequestId, PendingMetadata> simPendingMetadata_;
    /** @brief Account-owned compatibility activation-progress state. */
    SimActivationProgress simActivationProgress_;
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_TOPOLOGY_TOPOLOGY_SERVICE_H
