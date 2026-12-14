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
// Design: docs/SIM_Target_Architecture_Design_v1.2.md §4.2～4.3、§6.3、§9.2～9.3、§13.2。
// 未定义的方法有意仅保留声明；不提供伪成功或可执行设备路径。
/** @file Declares the single Account commit boundary for bindings, discovery, reload, and metadata. */

#ifndef OHOS_TELEPHONY_MULTISIM_TOPOLOGY_TOPOLOGY_SERVICE_H
#define OHOS_TELEPHONY_MULTISIM_TOPOLOGY_TOPOLOGY_SERVICE_H

#include <map>
#include <mutex>
#include <optional>
#include <vector>
#include "account/legacy_entry.h"
#include "account/topology_requests.h"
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
/** @brief Account identity and field revisions affected by one reload request. */
struct SimReloadAccountInput {
    SimSubscriptionId simSubscription_;
    uint64_t simExpectedIdentityRevision_;
    SimAccountFieldRevisions simExpectedFields_;
};
/** @brief Correlated store request, registry ticket, and role snapshot revision. */
struct SimReloadRequest {
    SimAccountLoadRequest simStoreRequest_;
    SimAccountReloadTicket simAcceptance_; // T生成独立view/attempt及成员快照，实际读源仍由storeRequest指定。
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
/** @brief Account-local conflict token; it is not a database lock. */
struct SimAccountFieldReservation { uint64_t simToken_; SimSubscriptionId simSubscription_; };
/**
 * @brief Owns Account discovery, binding, reload, metadata, and activation facts.
 *
 * Public methods form the Account acceptance boundary. They publish short commit
 * changes under @c simCommitMutex_ and perform store or cross-owner calls after
 * releasing that lock, then revalidate original identities and versions.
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
     */
    SimTopologyService(const SimSlotCatalog &catalog, SimAccountStore &store, SimRuntimeEpoch epoch);
    /**
     * @brief Binds the Role Assignment port before the graph is published.
     * @param[in] roles Borrowed Role Assignment implementation.
     * @pre Called before account operations that require role planning.
     */
    void BindRolePlanner(SimAccountRolePlanningPort &roles); // H在A创建后、发布前绑定，未绑定即初始化失败。
    /** @brief Accepts assembly fact @p assembled for @p slot. @return Binding-index acceptance. */
    bool AcceptSlotAssembly(SimSlotId slot, bool assembled); // H/R assembly fact; no account fact mutation.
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
     * @brief Finds the first active Current account for legacy @p simId.
     * @param[in] simId Sparse legacy subscription identity.
     * @return Slot of the first active Current match, or nullopt when absent/inactive.
     */
    std::optional<SimSlotId> FindLegacyActiveSlot(int32_t simId) const;
    /**
     * @brief Reads the legacy projection at @p slot without allocating identity.
     * @param[in] slot Sparse legacy slot identity.
     * @return Typed lookup result; no synthetic row is produced for absent data.
     */
    SimLegacyAccountLookupResult ReadLegacyAccountAtSlot(SimSlotId slot) const;
    /**
     * @brief Reads the legacy target simId for @p slot.
     * @param[in] slot Sparse legacy slot identity.
     * @param[out] simId Zero on failure; persisted account simId on success.
     * @return Success or ArgumentInvalid, preserving the original internal error shape.
     */
    SimLegacyTargetSimIdStatus ReadLegacyTargetSimId(SimSlotId slot, int32_t &simId) const;
    /**
     * @brief Lists accepted accounts in legacy view order.
     * @param[in] activeOnly Select the active Current projection only.
     * @param[in] denied Trim visible ICCID and number.
     * @return Value snapshots; empty when no account qualifies.
     */
    std::vector<SimLegacyAccountInfo> ListLegacyAccounts(bool activeOnly, bool denied) const;
    /** @brief Resolves @p origin's current binding. @return Current account snapshot or nullopt. */
    std::optional<SimAccountView> ReadAccountAtSlot(SimSlotTarget origin) const;
    /** @brief Sets @p name for the account bound at @p origin. @return Metadata acceptance. */
    SimAccountMetadataResult SetDisplayName(SimSlotTarget origin, const std::u16string &name, const SimCompletionPlan &completion);
    /** @brief Sets @p legacyLabel (1..10) for @p iccid. @return Metadata acceptance. */
    SimAccountMetadataResult SetSimLabel(const std::string &iccid, int32_t legacyLabel, const SimCompletionPlan &completion);
    /** @brief Returns the number of metadata writes awaiting reconciliation. */
    size_t PendingMetadataCount() const;
    /** @brief Returns value snapshots of metadata operations awaiting reconciliation. */
    std::vector<SimAccountMetadataEvidence> ReadPendingMetadata() const;
    /** @brief Reconciles retained evidence for exact @p operation. @return True when settled. */
    bool ReconcileMetadata(const SimAccountMetadataOperation &operation);
    /** @brief Saves @p preference for @p origin. @return Original provider result. */
    int32_t SaveImsPreference(SimSlotTarget origin, int32_t preference, const SimCompletionPlan &completion);
    /**
     * @brief Queries IMS preference by the current bound ICCID.
     * @param[in] origin Legacy slot target.
     * @param[out] preference Value on Value response; otherwise legacy UNKNOWN.
     * @return Legacy call result; zero preserves the successful fallback path.
     */
    int32_t QueryImsPreference(SimSlotTarget origin, int32_t &preference);
    /** @brief Captures a number target for @p origin and exact @p session. @return Target or nullopt. */
    std::optional<SimNumberExecutionTarget> PrepareNumberTarget(SimSlotTarget origin, const SimSessionRef &session) const;
    /** @brief Accepts @p number for exact @p target and original @p original step. @return Acceptance. */
    SimNumberAcceptance AcceptNumberAfterCardWrite(const SimNumberExecutionTarget &target, const std::u16string &number,
        SimStepRef original);
    /** @brief Stores @p number for exact @p target without a Card write. @return Acceptance. */
    SimNumberAcceptance AcceptIndependentNumberBackwrite(const SimNumberExecutionTarget &target,
        const std::u16string &number);
    /** @brief Prepares a reload for @p view without external I/O. @return Correlated request. */
    SimReloadRequest PrepareAccountReload(SimAccountReadView view);
    /** @brief Accepts correlated @p loaded for exact @p request. @return Separate Account/Role disposition. */
    SimReloadResult AcceptAccountReload(const SimReloadRequest &request, const SimAccountLoadResult &loaded);
    /** @brief Runs a complete reload for @p view. @return The load and acceptance disposition. */
    SimReloadResult ReloadAccounts(SimAccountReadView view);
    /** @brief Prevents new reloads and revokes outstanding role deliveries. */
    void SealReload();
    /** @brief Registers Card @p observation in Account ordering. @return True if current/admissible. */
    bool RegisterCardDiscoveryObservation(const SimCardDiscoveryObservation &observation) override;
    /** @brief Compares @p iccid for exact @p session. @return Match, mismatch, or unknown as nullopt. */
    std::optional<bool> MatchesObservedIdentity(const SimSessionRef &session, const std::string &iccid) const override;
    /** @brief Revokes exact @p session/@p sequence if it no longer owns a binding. @return Acceptance. */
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
    /** @brief Reconciles pending discovery selected by exact @p observation. @return True when advanced/finished. */
    bool ReconcileDiscovery(const SimCardDiscoveryObservation &observation);
    /** @brief Advances retained evidence for exact @p call. @return True when advanced/finished. */
    bool ReconcileDiscovery(SimDiscoveryCallRef call);
    /** @brief Prevents new discovery admissions while preserving pending completion. */
    void SealDiscovery();
    /** @brief Returns false once discovery admission has been sealed (CD-09). */
    bool IsAcceptingDiscovery() const;
    /** @brief Returns the number of discovery calls awaiting settlement. */
    size_t PendingDiscoveryCount() const;
    /** @brief States of the Account discovery storage and finalization pipeline. */
    enum class DiscoveryPhase { Matching, WaitingMatch, Planning, Writing, WaitingEvidence, Finalizing };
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
    /**
     * @brief Runs the legacy ForgetAllData full-clear boundary.
     *
     * Calls the store Delete boundary, then drops every in-memory account and
     * accepted binding. @return True when the store clear succeeds.
     */
    bool ForgetAllData();
    /**
     * @brief Runs the legacy per-slot ForgetAllData removal boundary.
     *
     * Unbinds the exact current binding at @p slot and issues the store removal
     * patch. eSIM/MEP/simLabel-state product routing stays out of Account scope.
     * @return True when the binding is removed and the store patch succeeds.
     */
    bool ForgetAllData(SimSlotId slot);
    /**
     * @brief Reports the legacy IsValidData result for @p slot.
     *
     * Valid means the slot belongs to the catalog and a physical Card instance is
     * assembled; it does not consult the business Binding (CD-06).
     * @return True when the slot is valid and a Card is present.
     */
    bool IsValidData(SimSlotId slot) const;
    /** @brief Prepares @p transition without starting it. @return Qualified transition or nullopt. */
    std::optional<SimActivationTransition> PrepareActivationProgress(const SimActivationTransition &transition);
    /** @brief Starts previously prepared @p transition. @return Acceptance. */
    bool BeginActivationProgress(const SimActivationTransition &transition);
    /** @brief Accepts @p inProgress for exact @p owner and @p session. @return Acceptance. */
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
    bool WithCurrentPrimaryTarget(const SimPrimaryTargetFacts &expected, const std::function<void()> &admit) const override;
    /** @brief Returns the number-operation source session for @p slot, or nullopt. */
    std::optional<SimSessionRef> ReadNumberSession(SimSlotId slot) const;
    /** @brief Reserved route hook for @p parent/@p target; currently admits no route. */
    std::optional<SimRequestId> BeginRouteMapping(const SimStepRef &parent, SimSlotTarget target) override;
private:
    /** @brief Reports physical slot assembly from the Card runtime fact (CD-06). */
    bool IsSlotAssembled(SimSlotId slot) const;
    /** @brief Continues storage/evidence acceptance and dispatches finalization. */
    SimDiscoveryAcceptance ContinueDiscovery(SimDiscoveryCallRef call,
        const std::optional<SimAccountDiscoveryStoreResult> &result);
    /** @brief Settles the exact original Role Assignment reservation. */
    bool FinalizeDiscovery(SimDiscoveryCallRef call);
    /** @brief Marks an executing discovery as returned to a waiting phase. */
    void MarkDiscoveryReturned(SimDiscoveryCallRef call);
    /** @brief Finishes a discovery whose write is known not sent or not attempted. */
    void FinishWithoutWrite(SimDiscoveryCallRef call);
    using MetadataTarget = std::variant<SimSlotTarget, std::string>;
    using MetadataValue = std::variant<std::u16string, int32_t>;
    /** @brief Result of one metadata storage call and its Account cache acceptances. */
    struct MetadataWriteResult {
        SimAccountMetadataResult simAcceptance_;
        SimAccountMetadataOutcome simOutcome_ {};
        bool simCurrentAccepted_ {false};
        bool simHistoricalAccepted_ {false};
        int32_t RawResult() const { return simOutcome_.simCallFinished_ ? simOutcome_.simLegacyResult_ : -1; }
    };
    /** @brief Runs metadata conflict checks, external write, and original-result acceptance. */
    MetadataWriteResult UpdateMetadata(SimAccountMetadataField field, const MetadataTarget &target,
        const MetadataValue &value, const SimCompletionPlan &completion, const SimNumberExecutionTarget *number = nullptr,
        std::optional<SimStepRef> parent = std::nullopt);
    /** @brief Runs the common tracked number metadata write. */
    SimNumberAcceptance WriteNumber(const SimNumberExecutionTarget &target, const std::u16string &number,
        std::optional<SimStepRef> parent);
    /** @brief Captures a number target while the commit lock is already held. */
    std::optional<SimNumberExecutionTarget> PrepareNumberTargetLocked(SimSlotTarget origin, const SimSessionRef &session) const;
    /** @brief Revalidates every identity and number revision in the original target. */
    bool StillMatchesNumberTarget(const SimNumberExecutionTarget &target) const;
    /** @brief Applies an accepted metadata write to still-matching account projections. */
    MetadataWriteResult AcceptMetadata(const SimAccountRecord &original,
        const std::optional<SimBindingRef> &binding, SimAccountMetadataField field, const MetadataValue &value,
        std::optional<SimStorePosition> position);
    /** @brief Reports whether pending metadata or discovery conflicts on the ICCID. */
    bool MetadataConflictsWithDiscovery(const std::string &iccid) const;
    /** @brief Retained evidence and whether it may be reconciled later. */
    struct PendingMetadata {
        SimAccountMetadataEvidence simEvidence_;
        bool simReconcilable_ {false};
    };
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
    /** @brief Ordered Card observations and storage admissions. */
    SimDiscoveryObservationLedger simDiscoveryObservationLedger_;
    /** @brief Borrowed persistence adapter used outside the commit lock. */
    SimAccountStore &simStorePort_;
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
        std::optional<SimSubscriptionId> simAssigned_ {};
        int32_t simOriginalLegacyResult_ {0};
        uint16_t simApplied_ {0};
        uint16_t simNotApplied_ {0};
        bool simAmbiguous_ {false};
        bool simCallFinished_ {false};
        std::optional<SimInitialRoleFinalizationEvidence> simFinalization_ {};
        std::optional<SimBindingRef> simPublished_ {};
        std::optional<SimStorePosition> simPosition_ {};
    };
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
    // 发现：R顺序观察进入observations_；预留旧/新键；Match→A角色预留→一次原Insert/Update。
    // 返回后复核observations_/绑定键/角色资格，分别接纳；已写但失效进入核对。
    // 加载：Current/Historical独立尝试/失败/重试，按identity和相关字段版本接纳。
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_TOPOLOGY_TOPOLOGY_SERVICE_H
