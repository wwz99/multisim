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
// Design: docs/SIM_Target_Architecture_Design_v1.2.md §4.2～4.3、§6.3、§8～9。
// 未定义的方法有意仅保留声明；不提供伪成功或可执行设备路径。
/** @file Defines the Account registry's identities, projections, revisions, and reload contracts. */

#ifndef OHOS_TELEPHONY_MULTISIM_TOPOLOGY_DOMAIN_ACCOUNT_REGISTRY_H
#define OHOS_TELEPHONY_MULTISIM_TOPOLOGY_DOMAIN_ACCOUNT_REGISTRY_H

#include <map>
#include <optional>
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
    std::optional<SimSlotId> simLegacyPosition_; // current/all的旧位置读源可暂不同；不代替已接受Binding。
};
// WU-01/02/05 同一 T Owner 的两个兼容投影，不是两个独立业务写者。
// 原 QueryAllValidData/QueryAllData 分别加载、失败、重试；同字段也可能暂时不同。
/**
 * @brief Stores the stable subscription identity and its read projections.
 *
 * Current and Historical projections remain independent even though they share
 * the same subscription and identity revision.
 */
struct SimAccountRecord {
    SimSubscriptionId simSubscription_;
    std::string simIccid_;
    uint64_t simIdentityRevision_ {0};
    std::optional<SimAccountProjection> simCurrent_;
    std::optional<SimAccountProjection> simHistorical_;
};
/** @brief Reports whether a candidate account mutation matched the registry. */
enum class SimAccountAcceptance { Accepted, MissingAccount, MissingProjection, ChangedInputs };
/** @brief Identifies which independently versioned fields a reload accepted. */
struct SimAccountReloadAcceptance {
    bool simIdentityAccepted_ {false};
    bool simNameAccepted_ {false};
    bool simNumberAccepted_ {false};
    bool simActiveAccepted_ {false};
    bool simLabelAccepted_ {false};
    bool simImsAccepted_ {false};
    bool simPositionAccepted_ {false};
};
/** @brief Captures the identity and field revisions expected by one reload ticket. */
struct SimAccountReloadInput { uint64_t simIdentityRevision_; SimAccountFieldRevisions simFields_; };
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
struct SimAccountReloadPending { SimSubscriptionId simSubscription_; uint8_t simFields_; };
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
     * @brief Returns value copies of every accepted account.
     * @return Accounts ordered by stable subscription identity; empty when none exist.
     */
    std::vector<SimAccountRecord> ReadAll() const;
    /**
     * @brief Clears every accepted account without touching reload protection tickets.
     *
     * Used by the legacy ForgetAllData full-clear boundary. It drops the account
     * rows only; binding and store deletion remain the caller's responsibility.
     */
    void Clear();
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
     * @param[in] id Provider-assigned subscription.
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
    // 仅首次导入已由旧provider分配的身份；已有账户通过字段接纳，不整行覆盖。
    // Publishes only prepared nodes; every potentially allocating operation precedes the first visible change.
    /**
     * @brief Publishes account and projection fields prepared by discovery.
     *
     * Potentially allocating preparation completes before existing account,
     * membership, and protection nodes are replaced.
     * @param[in] account Provider-confirmed account and projection values.
     * @param[in] rewriteLabel Whether discovery owns a label update.
     * @param[in] position Optional store-image floor for protection.
     * @return Acceptance disposition.
     */
    SimAccountAcceptance PublishDiscovery(SimAccountRecord account, bool rewriteLabel,
        std::optional<SimStorePosition> position);
    /**
     * @brief Imports a new provider-assigned account identity.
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
     * @return Identity and per-field acceptance booleans.
     */
    SimAccountReloadAcceptance AcceptReloadProjection(SimSubscriptionId subscription, SimAccountReadView view,
        uint64_t expectedIdentityRevision, const SimAccountFieldRevisions &expected,
        const SimAccountProjection &loaded, uint8_t allowedFields = ReloadAllFields);
private:
    /** @brief Selects the mutable Current or Historical projection. */
    std::optional<SimAccountProjection> &Projection(SimAccountRecord &record, SimAccountReadView view);
    /** @brief Accepted records indexed by sparse subscription identity. */
    std::map<SimSubscriptionId, SimAccountRecord> simAccounts_;
    /** @brief Latest issued reload attempt for each view. */
    std::map<SimAccountReadView, uint64_t> simIssuedLoads_;
    /** @brief Latest consumed reload attempt for each view. */
    std::map<SimAccountReadView, uint64_t> simConsumedLoads_;
    /** @brief Membership generations used to reject stale removals. */
    std::map<SimAccountReadView, std::map<SimSubscriptionId, uint64_t>> simMembershipVersions_;
    /** @brief Revisions retained across projection removal to prevent recreation rollback. */
    std::map<SimAccountReadView, std::map<SimSubscriptionId, SimAccountFieldRevisions>> simRetiredFieldRevisions_;
    // 移除投影只撤销内容；重建时字段版本继续，防旧号码资格在同一绑定上ABA。
    /** @brief Tracks the oldest provider image allowed to replace protected state. */
    struct Protection {
        bool simKnown_ {false};
        std::optional<SimStorePosition> simFloor_;
        bool simObserved_ {false};
        bool CoveredBy(const std::optional<SimStorePosition> &position) const
        { return !simKnown_ || (simFloor_ && position && position->Covers(*simFloor_)); }
        void Set(std::optional<SimStorePosition> position, bool fromRead = false)
        {
            if (simKnown_ && simFloor_ && position && !position->Covers(*simFloor_)) { position.reset(); }
            simKnown_ = true;
            simFloor_ = position;
            simObserved_ = fromRead;
        }
    };
    /** @brief Reload membership, identity, and per-field protection for one account. */
    struct Membership {
        uint64_t simContinuousSince_ {0};
        std::string simIccid_;
        Protection simProtection_;
        std::array<Protection, 6> simFields_ {};
    };
    /** @brief Per-view reload membership and provider-image protection. */
    std::map<SimAccountReadView, std::map<SimSubscriptionId, Membership>> simReloadMembers_;
    /** @brief Monotonic membership clock retained across removals. */
    uint64_t simMembershipClock_ {0};
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_TOPOLOGY_DOMAIN_ACCOUNT_REGISTRY_H
