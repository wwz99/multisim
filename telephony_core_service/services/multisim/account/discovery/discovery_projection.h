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

/** @file Account protocols for display-only identities and card-file data stored outside live discovery. */

#ifndef OHOS_TELEPHONY_MULTISIM_ACCOUNT_DISCOVERY_PROJECTION_H
#define OHOS_TELEPHONY_MULTISIM_ACCOUNT_DISCOVERY_PROJECTION_H

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "account/account_store.h"
#include "infrastructure/assembly/slot_catalog.h"

namespace OHOS::Telephony::MultiSim {
/** @brief Reserved Provider key family used for display even when there is no physical card. */
inline constexpr char SIM_PRESENT_KEY[] = "INVALID_ICCID";

/** @brief Card observations carried by value. The physical-card code is a Provider encoding, independent of slots. */
struct SimCardFileObservation {
    std::string simIccid_;
    int32_t simPhysicalCard_ {-1};
    int32_t simLsi_ {-1};
    int32_t simMncLength_ {0};
    std::string simEfust_;
    std::string simImsi_;
    std::string simGid1_;
    std::string simGid2_;
    std::string simSpn_;
    std::string simEhplmn_;
};

/** @brief Direct Provider result. Legacy omits LSI and never loads EFUST into this read projection. */
struct SimDetectedCard {
    std::string simIccid_;
    int32_t simPhysicalCard_ {-1};
    int32_t simMncLength_ {0};
    std::string simImsi_;
    std::string simGid1_;
    std::string simGid2_;
    std::string simSpn_;
    std::string simEhplmn_;
    bool simIsEsim_ {false};
    int32_t simLabel_ {-1};
    std::string simEfust_; // The legacy direct read leaves this output empty.
};

/** @brief Only RETURNED proves that the underlying detection query has ended, including a failed query. */
enum class SimDetectionCompletion { PENDING, RETURNED };

/**
 * @brief Evidence for one detection lookup, independent of discovery and binding authorization.
 * A synchronous account adapter can report a failed match with simCallFinished_ clear. A pending query
 * can expose the same fields. Its provisional match must never select a write.
 */
struct SimDetectionLookup {
    SimDetectionCompletion simCompletion_ {SimDetectionCompletion::PENDING};
    SimAccountIdentityMatch simMatch_ {};
};

/** @brief Insert creates a row. Update changes only selected columns of the exact ICCID. */
enum class SimDetectionWrite { INSERT, UPDATE };

/** @brief Detection column mask. An absent optional leaves the persisted column untouched. */
struct SimDetectionPatch {
    SimDetectionWrite simWrite_;
    std::string simIccid_;
    std::string simCardId_;
    int32_t simPhysicalCard_;
    int32_t simLsi_;
    bool simIsEsim_;
    std::optional<int32_t> simLabel_;
    std::optional<int32_t> simMncLength_;
    std::optional<std::string> simEfust_;
    std::optional<std::string> simImsi_;
    std::optional<std::string> simGid1_;
    std::optional<std::string> simGid2_;
    std::optional<std::string> simSpn_;
    std::optional<std::string> simEhplmn_;
};

/** @brief Display updates use exact equality for one key and Contains for the entire hidden family. */
enum class SimDisplayWrite { INSERT, LABEL_EXACT, LABEL_CONTAINS };

/** @brief The display insert writes a duplicate card ID and explicitly clears all four Provider role columns. */
struct SimDisplayInsert {
    SimAccountDiscoveryFields simFields_;
    std::string simCardId_;
    bool simVoice_ {false};
    bool simSms_ {false};
    bool simMain_ {false};
    bool simData_ {false};
};

/** @brief Only inserts supply initial account columns. The display row carries no role or binding eligibility. */
struct SimDisplayPatch {
    SimDisplayWrite simWrite_;
    std::string simIccidPredicate_;
    int32_t simLabel_;
    std::optional<SimDisplayInsert> simInsert_;
};

/**
 * @brief Synchronous columns missing from the Account row store. Both ports address the same Provider.
 * @note The caller owns the provider. It consumes each patch before returning and retains no arguments.
 */
class SimDiscoveryProvider {
public:
    /** @brief Release the concrete Provider resources after the last synchronous call. */
    virtual ~SimDiscoveryProvider() = default;
    /**
     * @brief Query the original ICCID in the same Provider write domain as WriteDetection.
     * @param[in] iccid Nonempty identity borrowed for this call.
     * @return Completion of this query and its unmodified account match. Supply RETURNED only after the
     *     underlying query returns, even on error. Report PENDING if that return is unconfirmed.
     * @note The Provider owns outstanding work. It cannot retry the save or call the projection on completion.
     */
    virtual SimDetectionLookup QueryDetectionByIccid(const std::string &iccid) = 0;
    /**
     * @brief Execute one exact insert or update without writing slot, activation or role columns.
     * @param[in] patch Selected columns and original ICCID.
     * @return Raw Provider result, including zero or -1.
     */
    virtual int32_t WriteDetection(const SimDetectionPatch &patch) = 0;
    /**
     * @brief Fetch all direct card rows in Provider order, independently of account caches.
     * @param[out] cards Read fields valid only on success.
     * @return Zero on success or the original query failure.
     */
    virtual int32_t ReadDetectedCards(std::vector<SimDetectedCard> &cards) = 0;
    /**
     * @brief Insert a display row with matching card ID and neutral roles, or change only matching labels.
     * @param[in] patch Original predicate and fields for this single operation.
     * @return Raw insert identity or update status.
     */
    virtual int32_t WriteDisplay(const SimDisplayPatch &patch) = 0;

protected:
    /** @brief Allow only concrete Provider implementations to construct the port. */
    SimDiscoveryProvider() = default;
    SimDiscoveryProvider(const SimDiscoveryProvider &) = delete;
    SimDiscoveryProvider &operator=(const SimDiscoveryProvider &) = delete;
    SimDiscoveryProvider(SimDiscoveryProvider &&) = delete;
    SimDiscoveryProvider &operator=(SimDiscoveryProvider &&) = delete;
};

/** @brief Owner effects for display changes. Reload and notification run synchronously without a store lock. */
class SimDisplayEffects {
public:
    /** @brief Release the concrete routing object when Account calls have returned. */
    virtual ~SimDisplayEffects() = default;
    /** @brief Request the existing versioned Historical reload. Its result cannot replace the original status. */
    virtual void ReloadHistorical() = 0;
    /** @brief Request one account change notification after successful display persistence. */
    virtual void NotifyAccountChanged() = 0;

protected:
    /** @brief Allow only the concrete effect route to construct the port. */
    SimDisplayEffects() = default;
    SimDisplayEffects(const SimDisplayEffects &) = delete;
    SimDisplayEffects &operator=(const SimDisplayEffects &) = delete;
    SimDisplayEffects(SimDisplayEffects &&) = delete;
    SimDisplayEffects &operator=(SimDisplayEffects &&) = delete;
};

/** @brief Legacy error codes supplied at the host boundary. */
struct SimDiscoveryErrors {
    int32_t simInvalidArgument_;
    int32_t simDatabaseWriteFailed_;
};

/** @brief Showing reuses or creates the slot key. Hiding clears all matching display labels. */
enum class SimDisplayAction { SHOW, HIDE };

/**
 * @brief Applies Account display and detection policies without accepting a physical identity.
 *
 * All dependencies are borrowed for the lifetime of the protocol. Calls keep no cached state or deferred work.
 * Display and detection lookups and writes run in the caller's serialized Provider write domain.
 */
class SimDiscoveryProjection final {
public:
    /**
     * @brief Bind the existing Account row source and the additional synchronous column operations.
     * @param[in] catalog Legal product slots, including sparse keys.
     * @param[in] accounts ICCID lookup for display keys on the Account store.
     * @param[in] provider Detection lookup and column operations on that same store.
     * @param[in] errors Legacy boundary codes.
     */
    SimDiscoveryProjection(const SimSlotCatalog &catalog, SimAccountStore &accounts,
        SimDiscoveryProvider &provider, SimDiscoveryErrors errors);
    /**
     * @brief Persist detection data once without a reload, notification or binding change.
     * @param[in] observation Original card fields. Empty optional text and zero MNC length omit those columns.
     * @return Invalid argument for an empty ICCID, database write failure for an unfinished lookup or
     *     a write result of -1, otherwise success.
     * @note Only a finished lookup may authorize a write. A finished lookup failure still selects insert.
     */
    int32_t SaveCardFileDetectData(const SimCardFileObservation &observation) const;
    /**
     * @brief Read detection results directly from storage.
     * @param[in,out] cards Append on success and preserve on failure.
     * @return Original query status.
     */
    int32_t GetAllSimCardInfo(std::vector<SimDetectedCard> &cards) const;
    /**
     * @brief Apply a display operation, refresh Historical after a write attempt, and notify on success.
     * @param[in] slot Legal slot used to construct the display key.
     * @param[in] action Show one key or hide the full family.
     * @param[in] effects Owner routes borrowed until the call returns.
     * @return Invalid argument for an invalid slot or action, -1 on failed lookup or nonpositive insert,
     *     else update status or zero on successful insertion.
     */
    int32_t UpdateSimPresent(SimSlotId slot, SimDisplayAction action, SimDisplayEffects &effects) const;

private:
    const SimSlotCatalog &simCatalog_;
    SimAccountStore &simAccounts_;
    SimDiscoveryProvider &simProvider_;
    const SimDiscoveryErrors simErrors_;
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_ACCOUNT_DISCOVERY_PROJECTION_H
