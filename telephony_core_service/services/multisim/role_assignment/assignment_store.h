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

#ifndef OHOS_TELEPHONY_MULTISIM_ASSIGNMENT_API_ASSIGNMENT_STORE_H
#define OHOS_TELEPHONY_MULTISIM_ASSIGNMENT_API_ASSIGNMENT_STORE_H

#include <string>
#include "role_assignment/assignment_requests.h"

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Last-confirmed Primary parameter strings used for reversible prewrite.
 *
 * Restoration is permitted only when the snapshot was confirmed and contains a
 * nonempty decimal slot plus the corresponding encoded ICCID value.
 */
struct SimPrimaryParameterSnapshot {
    std::string simSlotText_;
    std::string simMainIccidText_;
    bool simConfirmed_ {true};
    /**
     * @brief Returns whether the snapshot is safe to submit as a Legacy restore.
     * @return True for confirmed snapshots with a decimal, nonempty slot value.
     */
    bool CanRestore() const
    {
        return simConfirmed_ && !simSlotText_.empty() &&
            simSlotText_.find_first_not_of("0123456789") == std::string::npos;
    }
};
/** @brief Platform call outcome and completion knowledge for one parameter operation. */
struct SimAssignmentParameterResult {
    /** @brief Legacy/platform parameter result; interpretation remains operation-specific. */
    int32_t simParameterResult_;
    /** @brief False means the call/effect remains unresolved, even if the result value is zero. */
    bool simCallFinished_;
};
/** @brief Parameter keys whose individual request/effect association is tracked. */
enum class SimTrackedParameterKey { Preference, PrimarySlot, PrimaryIccid, DefaultData, Count };
/** @brief Identity of one original tracked parameter write. */
struct SimTrackedParameterOperation {
    SimStepRef simOriginal_;
    SimTrackedParameterKey simKey_;
    /** @brief Returns whether both original step and parameter key identify the same write. */
    bool operator==(const SimTrackedParameterOperation &other) const
    { return simOriginal_ == other.simOriginal_ && simKey_ == other.simKey_; }
};
/** @brief Call-completion and applied/not-applied knowledge for a tracked parameter. */
struct SimTrackedParameterOutcome {
    SimAssignmentParameterResult simCall_ {-1, false};
    SimEffectKnowledge simEffect_ {SimEffectKnowledge::Unknown};
};
/** @brief Durable association between a tracked parameter write and its observed outcome. */
struct SimTrackedParameterEvidence {
    SimTrackedParameterOperation simOperation_;
    SimTrackedParameterOutcome simOutcome_;
};
/** @brief Provider effect status; Unknown must not be treated as NotWritten or failure. */
enum class SimRoleProviderEffect { Unknown, NotWritten, Applied, Partial };
/** @brief Identity and desired value of one original Provider role operation. */
struct SimRoleProviderOperation {
    SimStepRef simOriginal_;
    SimDefaultRole simRole_;
    std::optional<SimSubscriptionId> simSubscription_;
    bool operator==(const SimRoleProviderOperation &other) const
    {
        return simOriginal_ == other.simOriginal_ && simRole_ == other.simRole_ &&
            simSubscription_ == other.simSubscription_;
    }
};
/** @brief Provider call outcome, effect knowledge, and optional durable Store position. */
struct SimRoleProviderOutcome {
    int32_t simResult_ {-1};
    bool simCallFinished_ {false};
    SimRoleProviderEffect simEffect_ {SimRoleProviderEffect::Unknown};
    std::optional<SimStorePosition> simPosition_ {};
    /**
     * @brief Returns whether the Provider call and its effect knowledge both settled.
     */
    bool Settled() const { return simCallFinished_ && simEffect_ != SimRoleProviderEffect::Unknown; }
};
/** @brief Durable Provider operation/effect association used for asynchronous reconciliation. */
struct SimRoleProviderEvidence {
    SimRoleProviderOperation simOperation_;
    SimRoleProviderOutcome simOutcome_;
};
/** @brief Legacy role-store call result with separate write-confirmation and completion facts. */
struct SimRoleStoreResult {
    int32_t simLegacyResult_;
    bool simWriteConfirmed_;
    bool simCallFinished_;
};
/**
 * @brief Assignment-owned Store boundary for role parameters and Provider writes.
 *
 * The production adapter preserves the original parameter keys and Provider URI;
 * the interface does not define a new schema or transfer business write authority.
 *
 * A result from this port says what happened to the stored value. It does not change the role: the Assignment owner
 * accepts the new role only after it has matched the result with the original request. A write can also end without a
 * usable answer. Its outcome is then Unknown, which is neither success nor failure. The owner keeps the operation as
 * a receipt and later asks for its evidence by the same operation identity; it does not write the value again to find
 * out.
 */
class SimAssignmentStore {
public:
    virtual ~SimAssignmentStore() = default;
    /** @brief Returns whether individual parameter operations expose reconciliation evidence. */
    virtual bool SupportsTrackedParameterEvidence() const { return false; }
    /** @brief Writes one correlated parameter key through the tracked Store path. */
    virtual SimTrackedParameterOutcome WriteTrackedParameter(const SimTrackedParameterOperation &, SimSlotId,
        const std::string &, bool)
    { return {}; }
    /** @brief Reads the latest evidence for an original tracked parameter operation. */
    virtual std::optional<SimTrackedParameterEvidence> ReadTrackedParameterEvidence(
        const SimTrackedParameterOperation &)
    { return std::nullopt; }
    /** @brief Restores one original Primary parameter from a confirmed snapshot. */
    virtual SimTrackedParameterOutcome RestorePrimaryParameter(const SimTrackedParameterOperation &,
        const SimPrimaryParameterSnapshot &)
    { return {}; }
    /** @brief Returns whether the role Provider path is available. */
    virtual bool SupportsRoleProvider() const { return false; }
    /** @brief Returns whether Voice and SMS Provider writes transact independently. */
    virtual bool HasIndependentRoleTransactions() const { return false; }
    /** @brief Writes one correlated Voice or SMS role Provider operation. */
    virtual SimRoleProviderOutcome WriteDefaultRole(const SimRoleProviderOperation &) { return {}; }
    /** @brief Reads durable evidence for an original Provider role operation. */
    virtual std::optional<SimRoleProviderEvidence> ReadRoleProviderEvidence(const SimRoleProviderOperation &)
    { return std::nullopt; }
    /** @brief Writes a default role through the pre-Provider recording contract. */
    virtual SimRoleStoreResult WriteDefaultRole(const SimSetRoleCommand &command) = 0;
    /** @brief Reads the currently stored Primary slot and encoded ICCID snapshot. */
    virtual SimPrimaryParameterSnapshot ReadPrimaryParameters() = 0;
    /**
     * @brief Writes the Primary slot first and the encoded ICCID second, as Legacy does.
     * @param[in] slot New Primary slot.
     * @param[in] rawIccid ICCID as read from the card; the adapter applies the Legacy encoding.
     * @return The slot result, unless the ICCID write reported an error or did not finish.
     */
    virtual SimAssignmentParameterResult WritePrimaryParameters(SimSlotId slot, const std::string &rawIccid) = 0;
    /** @brief Restores the original Primary parameters when the snapshot is valid. */
    virtual SimAssignmentParameterResult RestorePrimaryIfLegacyValid(const SimPrimaryParameterSnapshot &old) = 0;
    /** @brief Writes the default-Data slot parameter. */
    virtual SimAssignmentParameterResult WriteDefaultData(SimSlotId slot) = 0;
    /** @return The startup Data slot from the platform parameter, or the legacy zero fallback. */
    virtual SimSlotId ReadDefaultDataSlot() { return {0}; }
    /** @brief Writes the user-preferred-Primary flag. */
    virtual SimAssignmentParameterResult WriteUserPrimaryPreference(bool userSet) = 0;
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_ASSIGNMENT_API_ASSIGNMENT_STORE_H
