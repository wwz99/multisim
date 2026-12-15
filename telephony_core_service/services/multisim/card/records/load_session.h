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
/** @file Tracks eligible Records reads within one Card session and load generation. */

#ifndef OHOS_TELEPHONY_MULTISIM_RUNTIME_RECORDS_LOAD_SESSION_H
#define OHOS_TELEPHONY_MULTISIM_RUNTIME_RECORDS_LOAD_SESSION_H

#include <map>
#include <optional>
#include <string>
#include "infrastructure/sim_identity.h"

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Correlates one records-load member with its session and load generations.
 */
struct SimLoadToken {
    /** Original card application session; later generations cannot consume it. */
    SimSessionRef simSession_;
    /** Logical records dependency scope. */
    std::string simScope_;
    /** Scope-local load generation. */
    uint64_t simRecordsGeneration_;
    /** Request number that the card transport issued for this read. */
    uint64_t simMember_;
};
/**
 * @brief Lifecycle of a dependency member within one records load generation.
 *
 * Pending is consumable; Completed and Failed are terminal accepted outcomes;
 * Invalidated prevents a late refresh-affected read from committing.
 */
enum class SimLoadMemberState { Pending, Completed, Failed, Invalidated };
/**
 * @brief Distinguishes a load read from a write whose invalidation has no cancel effect.
 *
 * Refresh invalidates pending Read membership; Write remains responsible for
 * its own command evidence and resource reconciliation.
 */
enum class SimLoadAccess { Read, Write };
/**
 * @brief Dependency and requirement metadata for one records-load operation.
 */
struct SimLoadMember {
    /** Unique load-local request identity. */
    uint64_t simRequest_;
    /** Optional dependency that must already be registered. */
    std::optional<uint64_t> simParent_;
    /** Whether the installed card algorithm treats this member as required. */
    bool simRequired_;
    /** Read eligibility may be invalidated; write effect responsibility is retained elsewhere. */
    SimLoadAccess simAccess_;
    SimLoadMemberState simState_;
};
/**
 * @brief Tracks completion eligibility for one Card records load generation.
 *
 * A refresh starts a new load while reads of the previous one may still be on their way. Each read carries a token
 * with its session, scope, generation and member, and TryConsumeRead accepts it at most once and only in the load that
 * issued it. Old file content can therefore never fill the cache of a newer load.
 *
 * Card retains the real card-type algorithm and PBR/ANR/IAP dependency closure.
 * This object only verifies member admission and consumption; it is not an
 * Account aggregate or a generic business orchestrator. Refresh invalidation is
 * scoped to this generation's pending reads.
 */
class SimLoadSession final {
public:
    /**
     * @brief Captures the original card session, records scope, and generation.
     * @param[in] session Exact card application session.
     * @param[in] scope Load dependency scope.
     * @param[in] generation Load generation within that scope.
     */
    SimLoadSession(SimSessionRef session, std::string scope, uint64_t generation);
    /**
     * @brief Adds a pending member whose optional parent already exists.
     * @param[in] member Pending request dependency metadata.
     * @return Whether the member was inserted.
     */
    bool AddMember(const SimLoadMember &member);
    /**
     * @brief Consumes one matching pending read as completed or failed.
     * @param[in] token Complete session/scope/generation/member correlation.
     * @param[in] decodedSuccessfully Whether the raw read produced an accepted record.
     * @return Whether a current pending read was consumed.
     */
    bool TryConsumeRead(const SimLoadToken &token, bool decodedSuccessfully);
    /**
     * @brief Invalidates pending reads in this load without claiming device cancellation.
     * @note In-flight writes keep their original reconciliation responsibility.
     */
    void InvalidateAffectedReadMembers();
private:
    SimSessionRef simSession_;
    std::string simScope_;
    uint64_t simRecordsGeneration_;
    /** Members indexed by their load-local request identity. */
    std::map<uint64_t, SimLoadMember> simMembers_;
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_RUNTIME_RECORDS_LOAD_SESSION_H
