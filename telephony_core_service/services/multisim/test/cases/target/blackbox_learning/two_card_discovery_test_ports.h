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
/** @file Shared two-USIM inputs and external port models for both Target ELF layouts. */

#ifndef OHOS_TELEPHONY_MULTISIM_TEST_TWO_CARD_DISCOVERY_TEST_PORTS_H
#define OHOS_TELEPHONY_MULTISIM_TEST_TWO_CARD_DISCOVERY_TEST_PORTS_H

#include <gtest/gtest.h>

#include <chrono>
#include <condition_variable>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "account/account_store.h"
#include "card/records/ef_records_runtime.h"
#include "device/resource/resource_radio_runtime.h"
#include "infrastructure/assembly/sim_core_module_ports.h"
#include "infrastructure/compatibility/events/legacy_completion.h"
#include "role_assignment/assignment_service.h"
#include "role_assignment/assignment_store_adapter.h"
#include "telephony_errors.h"

namespace OHOS::Telephony::MultiSim::Test {
inline constexpr SimLegacyCallerRef CALLER {7};
inline constexpr auto PRIMARY_KEY = "persist.telephony.MainSlotId";
inline constexpr auto MAIN_ICCID_KEY = "persist.telephony.MainCard.Iccid";
inline constexpr auto DATA_KEY = "persist.telephony.MainCellularDataSlotId";
inline constexpr auto PREFERENCE_KEY = "persist.telephony.userPreferPrimarySlot";
inline constexpr auto ICCID_METADATA = "0000000A0000040000000000000000";

/** @brief Synthetic USIM input with both wire and decoded representations. */
struct BlackBoxCardTestRecord {
    SimSlotId simSlot_;
    SimSubscriptionId simSubscription_;
    const char *simBytes_;
    const char *simFull_;
    const char *simDecimal_;
};
inline constexpr BlackBoxCardTestRecord CARD_A {{0}, {40},
    "980000000000000000F0", "8900000000000000000F", "8900000000000000000"};
inline constexpr BlackBoxCardTestRecord CARD_B {{1}, {41},
    "980000000000000000F1", "8900000000000000001F", "8900000000000000001"};

/**
 * @brief Models ICCID transport via SimEfIoPort for Card Records.
 * Captures route, command and ticket; the test returns raw bytes through SimModule.
 * Tracks accepted handoffs in memory. APDU exchange and reader timing are outside this model.
 */
class FakeBlackBoxEfIoPort final : public SimEfIoPort {
public:
    SimResourceKey simResource_ {"primary-shared"};
    /** @brief Identifies the host's shared card transport domain. @see SimEfIoPort::InitialResources */
    std::vector<SimResourceKey> InitialResources() const override
    {
        return {simResource_};
    }

    /** @brief Offers the MF route for the fixture's USIM ICCID. @see SimEfIoPort::ResolveEfRoute */
    std::optional<SimEfIoRoute> ResolveEfRoute(const SimSessionRef &session, SimEfField field) override
    {
        if (field != SimEfField::Iccid || session.simApplication_.simApplicationKey_ != "USIM") {
            return std::nullopt;
        }
        return SimEfIoRoute {{simResource_}, "3F00", 1};
    }

    /** @brief Captures accepted APDU handoffs in submission order. @see SimEfIoPort::SubmitEfIo */
    bool SubmitEfIo(const SimCardCommandTicket &ticket, const SimEfIoRoute &route,
        const SimEfIoCommand &command) override
    {
        simCommands_.push_back({ticket, route, command});
        ++simPending_;
        return true;
    }

    /** @brief Captured Card transport request and resolved route. */
    struct Request {
        SimCardCommandTicket simTicket_;
        SimEfIoRoute simRoute_;
        SimEfIoCommand simCommand_;
    };
    std::vector<Request> simCommands_;
    size_t simPending_ {0};
};

/**
 * @brief Models an empty Account database behind SimAccountStore.
 * Topology queries ICCID and submits an insert plan. The fake records both calls,
 * stores the row and returns the allocated subscription and applied columns.
 * The test checks those effects against public Account and Binding queries.
 * The model has in-memory row lifetime and supports only discovery writes.
 */
class FakeBlackBoxAccountStore final : public SimAccountStore {
public:
    /**
     * @brief Records the queried ICCID and returns its existing row, if present.
     * @see SimAccountStore::MatchAccountByIccid
     */
    SimAccountIdentityMatch MatchAccountByIccid(const std::string &iccid) override
    {
        simMatches_.push_back(iccid);
        const auto row = simRows_.find(iccid);
        return {0, true, row == simRows_.end() ? std::nullopt : std::make_optional(row->second)};
    }

    /** @brief Allocates sparse IDs for inserts and confirms the exact persisted columns.
     * @param[in] plan Original Topology insert plan.
     * @return Confirmed evidence for an inserted row or rejected evidence for an unsupported write.
     */
    SimAccountDiscoveryStoreResult WriteDiscoveredAccount(const SimAccountDiscoveryWritePlan &plan) override
    {
        simWrites_.push_back(plan);
        const auto &fields = plan.simAccountFields_;
        if (plan.simExistingSubscription_ || simRows_.count(fields.simIccid_) != 0) {
            return {-1, std::nullopt, false, true, SimEffectKnowledge::Rejected};
        }
        const SimSubscriptionId id {simNextSubscription_++};
        simRows_.emplace(fields.simIccid_, SimAccountStorageRow {
            id, fields.simIccid_, fields.simLegacyPosition_, {}, {}, fields.simActive_, fields.simLegacyLabel_, {}});
        return {0, id, true, true, SimEffectKnowledge::ConfirmedApplied,
            SimDiscoveryWriteEvidence {plan.simCall_, plan.Columns(), 0}};
    }

    /** @brief Rejects number writes outside the discovery scenario. @see SimAccountStore::WriteDisplayNumber */
    SimAccountStoreWriteResult WriteDisplayNumber(const SimAccountNumberPatch &) override
    {
        return {-1, false, true};
    }
    /** @brief Rejects separate activation writes. @see SimAccountStore::WriteActiveProjection */
    SimAccountStoreWriteResult WriteActiveProjection(const SimAccountActivePatch &) override
    {
        return {-1, false, true};
    }
    /** @brief Rejects name edits. @see SimAccountStore::WriteDisplayName */
    SimAccountStoreWriteResult WriteDisplayName(const SimAccountNamePatch &) override
    {
        return {-1, false, true};
    }
    /** @brief Rejects label edits. @see SimAccountStore::WriteLabel */
    SimAccountStoreWriteResult WriteLabel(const SimAccountLabelPatch &) override
    {
        return {-1, false, true};
    }
    /** @brief Rejects reload without replacing the current Account view. @see SimAccountStore::LoadAccounts */
    SimAccountLoadResult LoadAccounts(const SimAccountLoadRequest &request) override
    {
        return {request, -1, false, false, {}, {}};
    }
    /** @brief Rejects removal outside the discovery scenario. @see SimAccountStore::WriteRemoval */
    SimAccountStoreWriteResult WriteRemoval(const SimAccountRemovalPatch &) override
    {
        return {-1, false, true};
    }

    /** @brief Allows bound-account preference reads for this external Store model. */
    bool SupportsMetadata() const override
    {
        return simTestImsPreference_.has_value();
    }

    /**
     * @brief Records the ICCID read and returns the setup preference for a row.
     * @param[in] iccid Exact Account identity resolved by the production query.
     * @return The test-configured value or an absent row observation.
     */
    SimImsPreferenceRead QueryImsPreferenceByIccid(const std::string &iccid) override
    {
        simImsQueries_.push_back(iccid);
        if (simRows_.count(iccid) == 0 || !simTestImsPreference_) {
            return {};
        }
        return {SimImsPreferenceReadStatus::Value, *simTestImsPreference_};
    }

    std::optional<int32_t> simTestImsPreference_;
    std::vector<std::string> simImsQueries_;
    std::vector<std::string> simMatches_;
    std::vector<SimAccountDiscoveryWritePlan> simWrites_;
    std::map<std::string, SimAccountStorageRow> simRows_;
private:
    int32_t simNextSubscription_ {40};
};

/**
 * @brief Models system parameters behind the production Assignment Store adapter.
 * Stores key/value writes and returns immediate success. Reads return the value
 * or supplied fallback. The test checks the ordered transcript and final values.
 * System permissions and persistent storage are outside this in-memory model.
 */
class FakeBlackBoxParameterPort final : public SimAssignmentParameterPort {
public:
    /** @brief Resolves and records reads, including the value returned. @see SimAssignmentParameterPort::Read */
    SimAssignmentParameterResult Read(const std::string &key, const std::string &fallback, std::string &value) override
    {
        const auto found = simValues_.find(key);
        value = found == simValues_.end() ? fallback : found->second;
        simReads_.emplace_back(key, value);
        return {0, true};
    }

    /** @brief Records and applies a write before returning success. @see SimAssignmentParameterPort::Write */
    SimAssignmentParameterResult Write(const std::string &key, const std::string &value) override
    {
        simWrites_.emplace_back(key, value);
        simValues_.insert_or_assign(key, value);
        return {0, true};
    }

    /**
     * @brief Applies a parameter write or leaves a requested Data write unsettled.
     * @param[in] operation Correlated write registered by Assignment.
     * @param[in] key Parameter key provided by the real Store adapter.
     * @param[in] value Staged value supplied by the adapter.
     * @return Completed evidence or an Unknown effect for the deferred Data write.
     */
    SimTrackedParameterOutcome WriteTrackedParameter(const SimTrackedParameterOperation &operation,
        const std::string &key, const std::string &value) override
    {
        if (simDeferDataWrite_ && operation.simKey_ == SimTrackedParameterKey::DefaultData) {
            simPendingDataWrite_ = operation;
            return {};
        }
        return SimAssignmentParameterPort::WriteTrackedParameter(operation, key, value);
    }

    /**
     * @brief Supplies a later observation from the same host parameter backend.
     * @param[in] operation Original write identity supplied by production reconciliation.
     * @return Conclusive evidence only after the fixture confirms the same operation.
     */
    std::optional<SimTrackedParameterEvidence> ReadTrackedParameterEvidence(
        const SimTrackedParameterOperation &operation) override
    {
        if (simConfirmedDataWrite_ && simPendingDataWrite_ == operation) {
            return SimTrackedParameterEvidence {operation, {{0, true}, SimEffectKnowledge::ConfirmedApplied}};
        }
        return std::nullopt;
    }

    bool simDeferDataWrite_ {false};
    bool simConfirmedDataWrite_ {false};
    std::optional<SimTrackedParameterOperation> simPendingDataWrite_;
    std::map<std::string, std::string> simValues_ {{PRIMARY_KEY, "0"}, {DATA_KEY, "0"}};
    std::vector<std::pair<std::string, std::string>> simReads_;
    std::vector<std::pair<std::string, std::string>> simWrites_;
};

/**
 * @brief Models the role Provider behind SimAssignmentStoreAdapter.
 * Records URI, values, original operation and applied result for each request.
 * The test compares the completed writes with public Voice and SMS projections.
 * The fake has no DataShare process, database transaction or durable persistence.
 */
class FakeBlackBoxRoleProviderPort final : public SimAssignmentRoleProviderPort {
public:
    /** @brief Shares the Provider transaction domain for sequential Voice/SMS updates. */
    bool HasIndependentRoleTransactions() const override
    {
        return false;
    }

    /**
     * @brief No deferred Provider evidence exists after synchronous updates.
     * @see SimAssignmentRoleProviderPort::ReadRoleProviderEvidence
     */
    std::optional<SimRoleProviderEvidence> ReadRoleProviderEvidence(const SimRoleProviderOperation &) override
    {
        return std::nullopt;
    }

    /** @brief Records and acknowledges a complete role update. @see SimAssignmentRoleProviderPort::UpdateDefaultCard */
    SimRoleProviderOutcome UpdateDefaultCard(const SimRoleProviderOperation &operation, std::string_view uri,
        const SimRoleProviderValues &values) override
    {
        const SimRoleProviderOutcome applied {0, true, SimRoleProviderEffect::Applied};
        simUpdates_.push_back({operation, std::string(uri), values, applied});
        return applied;
    }

    /** @brief Evidence of one completed Provider call at the fake boundary. */
    struct Update {
        SimRoleProviderOperation simOperation_;
        std::string simUri_;
        SimRoleProviderValues simValues_;
        SimRoleProviderOutcome simResult_;
    };
    std::vector<Update> simUpdates_;
};

/**
 * @brief Models a dedicated Primary radio with two native endpoints.
 * Device obtains a slot-qualified observation and sends one permitted command.
 * The test uses the captured request/token to return device-end evidence.
 * The fake does not change modem state or supply evidence before explicit reply.
 */
class FakeBlackBoxRadioPlatformPort final : public SimRadioPlatformPort {
public:
    /**
     * @brief Supplies dedicated-switch capability and native routes.
     * @see SimRadioPlatformPort::ReadPrimaryRadioObservation
     */
    SimPrimaryRadioObservation ReadPrimaryRadioObservation(SimSlotId slot) const override
    {
        const int32_t firstModem = simPrimaryModemSlot_ == SimSlotId {0} ? 0 : 1;
        const SimPrimaryProtocolRouting routes {slot == SimSlotId {0} ? 100u : 200u, {
            {100, {0}, 7, SimRadioProtocolCapability {firstModem, 0x11}},
            {200, {1}, 7, SimRadioProtocolCapability {1 - firstModem, 0x22}},
        }};
        return {slot, slot == simPrimaryModemSlot_ ? 0 : 1, simDedicatedPrimary_, false, 7, true, routes};
    }

    /**
     * @brief Records the original command when its send permit is acquired.
     * @see SimRadioPlatformPort::SubmitPrimaryRadio
     */
    SimRadioSubmitResult SubmitPrimaryRadio(const SimRadioSwitchRequest &request, uint64_t token,
        const SimRadioSendPermit &permit) override
    {
        // A test may suspend this external handoff before the production send permit is acquired.
        if (simBeforePrimaryPermit_) {
            simBeforePrimaryPermit_();
        }
        if (!permit()) {
            return {SimRadioSubmitDisposition::ConfirmedNotSent, std::nullopt};
        }
        simRequests_.emplace_back(request, token);
        ++simPending_;
        return {SimRadioSubmitDisposition::HandoffAccepted, static_cast<int32_t>(token)};
    }

    /**
     * @brief Records end-of-switch cleanup for the original Radio step.
     * @see SimRadioPlatformPort::EndLegacySenseSwitch
     */
    void EndLegacySenseSwitch(const SimStepRef &step, const SimRadioDomainId &domain) override
    {
        simSenseEnds_.emplace_back(step, domain);
    }

    std::function<void()> simBeforePrimaryPermit_; // Configured outside concurrent Radio calls by the test.
    std::vector<std::pair<SimRadioSwitchRequest, uint64_t>> simRequests_;
    size_t simPending_ {0};
    SimSlotId simPrimaryModemSlot_ {1};
    bool simDedicatedPrimary_ {true};
    std::vector<std::pair<SimStepRef, SimRadioDomainId>> simSenseEnds_;
};

/**
 * @brief Models the Legacy caller and slot policy used by the compatibility facade.
 * Records the order of token and slot checks and successful calls' account-change
 * requests. The test verifies those counts without platform token or broadcast services.
 */
class FakeBlackBoxLegacyHostPort final : public SimLegacyPrimaryHostPort {
public:
    /** @brief Recognizes the synthetic system caller. @see SimLegacyPrimaryHostPort::IsSystemCaller */
    bool IsSystemCaller(SimLegacyCallerRef caller) override
    {
        simChecks_.emplace_back("system", caller.simToken_);
        return caller.simToken_ == CALLER.simToken_;
    }

    /** @brief Grants telephony mutation to the synthetic caller. @see SimLegacyPrimaryHostPort::CanSetTelephonyState */
    bool CanSetTelephonyState(SimLegacyCallerRef caller) override
    {
        simChecks_.emplace_back("permission", caller.simToken_);
        return caller.simToken_ == CALLER.simToken_;
    }

    /** @brief Models support for exactly two physical slots. @see SimLegacyPrimaryHostPort::SupportsPrimarySlot */
    bool SupportsPrimarySlot(SimSlotId slot) override
    {
        simChecks_.emplace_back("slot", slot.simLegacySlotId_);
        return slot == CARD_A.simSlot_ || slot == CARD_B.simSlot_;
    }

    /** @brief Records an account-change request without sending a broadcast. */
    void NotifyOriginalAccountChanged() override
    {
        ++simAccountChanges_;
    }

    /**
     * @brief Reports an unexpected compatibility failure in the success scenario.
     * @see SimLegacyPrimaryHostPort::PrimaryError
     */
    int32_t PrimaryError(SimLegacyPrimaryError error) const override
    {
        if (simExpectedError_ != error) {
            ADD_FAILURE() << "Unexpected Legacy validation/completion error " << static_cast<int>(error);
        }
        return TELEPHONY_ERR_FAIL;
    }

    std::optional<SimLegacyPrimaryError> simExpectedError_;
    std::vector<std::pair<std::string, uint64_t>> simChecks_;
    size_t simAccountChanges_ {0};
};

/**
 * @brief Records dispatch to the required external Legacy completion fallback.
 * Compatibility consumes module-owned role waiters locally. The test checks
 * that no completion escapes to this sink, which invokes no client callbacks.
 */
class RecordingBlackBoxCompletionPort final : public SimLegacyIntCompletionPort {
public:
    /** @brief Retains the fallback route and result. @see SimLegacyIntCompletionPort::CompleteLegacyInt */
    void CompleteLegacyInt(const SimCompletionPlan &plan, int32_t result) override
    {
        simResults_.emplace_back(plan, result);
    }

    std::vector<std::pair<SimCompletionPlan, int32_t>> simResults_;
};

/**
 * @brief Models a host wait on the original Primary completion predicate.
 * Publishes the waiter and initial readiness under a mutex, transferring
 * visibility of the caller's preceding Radio submission to the test thread.
 * Records wakes, but leaves result ownership with SimLegacyCompletion.
 * Bounded watchdogs make a broken test joinable without modelling host clocks.
 */
class FakeBlackBoxWaitPort final : public SimLegacyPrimaryWaitPort {
public:
    /** @brief Announces entry and waits on production readiness. @see SimLegacyPrimaryWaitPort::AwaitPrimaryResult */
    bool AwaitPrimaryResult(SimSynchronousWaitRef waiter, std::optional<uint64_t> budget,
        const std::function<bool()> &ready) override
    {
        std::unique_lock<std::mutex> lock(simMutex_);
        EXPECT_EQ(budget, simWaits_ == 0 ? simExpectedWait_ : simNextBudget_.value_or(simExpectedWait_));
        ++simWaits_;
        simWaiter_ = waiter;
        EXPECT_FALSE(ready());
        simChanged_.notify_all();
        const bool completed = simChanged_.wait_for(lock, simWatchdog_, ready);
        EXPECT_TRUE(completed) << "Original Primary waiter did not become ready";
        return completed;
    }

    /**
     * @brief Records the exact ready waiter and wakes the caller.
     * @see SimLegacyPrimaryWaitPort::NotifyPrimaryResult
     */
    void NotifyPrimaryResult(SimSynchronousWaitRef waiter) override
    {
        std::lock_guard<std::mutex> lock(simMutex_);
        simWakes_.push_back(waiter);
        simChanged_.notify_all();
    }

    /**
     * @brief Synchronizes with a new wait entry, after original Radio registration.
     * @param[in] previous Claimed waiter to skip, or no value for the first call.
     * @return New waiter identity, or no value on watchdog expiry.
     */
    std::optional<SimSynchronousWaitRef> AwaitEntry(std::optional<SimSynchronousWaitRef> previous = std::nullopt)
    {
        std::unique_lock<std::mutex> lock(simMutex_);
        const bool entered = simChanged_.wait_for(lock, std::chrono::seconds(10), [&] {
            return simWaiter_ && (!previous || simWaiter_->simValue_ != previous->simValue_);
        });
        return entered ? simWaiter_ : std::nullopt;
    }

    // Read by the test only after joining the original caller.
    size_t simWaits_ {0};
    std::vector<SimSynchronousWaitRef> simWakes_;
    std::chrono::seconds simWatchdog_ {15};
    std::optional<uint64_t> simNextBudget_;
    uint64_t simExpectedWait_ {LEGACY_DEDICATED_PRIMARY_WAIT_MS};
private:
    std::mutex simMutex_;
    std::condition_variable simChanged_;
    std::optional<SimSynchronousWaitRef> simWaiter_;
};

/**
 * @brief Captures Assignment publication requests in order.
 * Records phase, slot, subscription and the explicit Data selection report.
 * Voice/SMS publication returns success. The test checks arguments against the
 * public projection. CommonEvent delivery and observers are outside this sink.
 */
class RecordingBlackBoxOutputPort final : public SimAssignmentOutputPort {
public:
    /** @brief Records STARTED/FINISHED and the user-set flag. @see SimAssignmentOutputPort::PublishPrimaryPhase */
    void PublishPrimaryPhase(SimPrimaryPhaseNotification phase, bool isUserSet) override
    {
        simPhases_.emplace_back(phase, isUserSet);
    }

    /** @brief Records a slot-only Primary change. @see SimAssignmentOutputPort::PublishMainCardChanged */
    void PublishMainCardChanged(SimSlotId slot) override
    {
        simEvents_.push_back({"primary", slot, std::nullopt});
    }

    /** @brief Records a subscription-qualified Primary change. @see SimAssignmentOutputPort::PublishMainCardChanged */
    void PublishMainCardChanged(SimSlotId slot, SimSubscriptionId subscription) override
    {
        simEvents_.push_back({"primary", slot, subscription});
        if (simOnPrimary_) {
            simOnPrimary_();
        }
    }

    /**
     * @brief Records the Data slot and subscription selected by Assignment.
     * @see SimAssignmentOutputPort::PublishDefaultDataChanged
     */
    void PublishDefaultDataChanged(SimSlotId slot, SimSubscriptionId subscription) override
    {
        simEvents_.push_back({"data", slot, subscription});
    }

    /**
     * @brief Records the explicit Data behavior report separately from role notifications.
     * @see SimAssignmentOutputPort::ReportDefaultDataSelection
     */
    void ReportDefaultDataSelection(SimSlotId slot) override
    {
        simDataReports_.push_back(slot);
    }

    /**
     * @brief Records the role/subscription and acknowledges publication.
     * @see SimAssignmentOutputPort::PublishDefaultRoleChanged
     */
    bool PublishDefaultRoleChanged(SimDefaultRole role, std::optional<SimSubscriptionId> subscription) override
    {
        simEvents_.push_back({role == SimDefaultRole::Voice ? "voice" : "sms", std::nullopt, subscription});
        return true;
    }

    /** @brief One observable role notification, with slot omitted for Voice and SMS. */
    struct Event {
        std::string simKind_;
        std::optional<SimSlotId> simSlot_;
        std::optional<SimSubscriptionId> simSubscription_;
    };
    // Installed before the scenario starts. The host invokes it within the publisher's call frame.
    std::function<void()> simOnPrimary_;
    std::vector<Event> simEvents_;
    std::vector<std::pair<SimPrimaryPhaseNotification, bool>> simPhases_;
    std::vector<SimSlotId> simDataReports_;
};

/**
 * @brief Models host dispatch and retry admission for a dedicated-switch success.
 * Device Owner tasks run inline and are counted through acknowledgement.
 * No retry timer is expected here. Unexpected scheduling is recorded and
 * rejected. The test audits drain without real timers or a host event loop.
 */
class FakeBlackBoxScheduler final : public SimRetrySchedulerPort, public SimRadioOwnerDispatchPort {
public:
    /** @brief Holds the optional original protocol deadline while tests deliver immediate evidence. */
    std::optional<uint64_t> ScheduleRetry(const SimScheduledRetryEvent &event, uint64_t,
        const std::weak_ptr<SimScheduledRetrySink> &) override
    {
        if (!simAllowProtocolDeadline_ || !simAudit_.simAccepting_ || simDeadline_ ||
            event.simPurpose_ != SimScheduledRetryEvent::Purpose::ProtocolDeadline) {
            ++simAudit_.simRejected_;
            return std::nullopt;
        }
        simDeadline_ = event.simRequest_;
        ++simAudit_.simScheduled_;
        ++simAudit_.simPending_;
        return ++simDeadlineId_;
    }

    /** @brief Cancels exactly the held protocol deadline. @see SimRetrySchedulerPort::CancelRetry */
    bool CancelRetry(uint64_t id) override
    {
        if (!simDeadline_ || id != simDeadlineId_) {
            return false;
        }
        simDeadline_.reset();
        --simAudit_.simPending_;
        ++simAudit_.simCancelled_;
        return true;
    }

    /** @brief Cancels the held deadline when its original owner stops. */
    bool CancelAllForOwner(SimRuntimeEpoch epoch, SimRequestOwner owner) override
    {
        if (simDeadline_ && simDeadline_->simEpoch_ == epoch && simDeadline_->simOwner_ == owner) {
            return CancelRetry(simDeadlineId_);
        }
        return true;
    }

    /** @brief Seals timer admission. @see SimRetrySchedulerPort::StopAcceptingAndCancel */
    bool StopAcceptingAndCancel() override
    {
        simAudit_.simAccepting_ = false;
        return !simDeadline_ || CancelRetry(simDeadlineId_);
    }

    /** @brief Exposes retry counters during module drain. @see SimRetrySchedulerPort::Audit */
    SimRetrySchedulerAudit Audit() const override
    {
        return simAudit_;
    }

    /**
     * @brief Runs and releases the Owner closure on the submitting thread.
     * @see SimRadioOwnerDispatchPort::PostRadioOwnerTask
     */
    SimRadioOwnerTaskPost PostRadioOwnerTask(std::function<void()> task) override
    {
        ++simPosts_;
        ++simRunning_;
        task();
        --simRunning_;
        ++simFinished_;
        return {SimRadioOwnerTaskDisposition::Queued};
    }

    /**
     * @brief Returns true once the inline dispatch stack unwinds.
     * @see SimRadioOwnerDispatchPort::RadioOwnerCallbacksDrained
     */
    std::optional<bool> RadioOwnerCallbacksDrained() const override
    {
        return simRunning_ == 0;
    }

    size_t simPosts_ {0};
    size_t simFinished_ {0};
    bool simAllowProtocolDeadline_ {false};
private:
    // The test waits for original dispatch before it replies and joins the caller before shutdown.
    std::optional<SimRequestId> simDeadline_;
    uint64_t simDeadlineId_ {0};
    size_t simRunning_ {0};
    SimRetrySchedulerAudit simAudit_;
};

/** @brief Models the same two physical routes for both object-graph fixtures.
 * @return The host's slot descriptors in legacy slot order.
 */
inline std::vector<SimSlotDescriptor> MakeTwoCardTestSlots()
{
    return {
        {{0}, SimEndpointKind::Physical, 1, SimRadioDomainId {"m1"}, SimVisibilityClass::Ordinary, false},
        {{1}, SimEndpointKind::Physical, 0, SimRadioDomainId {"m0"}, SimVisibilityClass::Ordinary, false}};
}

/**
 * @brief Provides host confirmation that the shared EF/Radio domain starts idle for the requested epoch.
 * @param[in] key Host resource to qualify.
 * @param[in] epoch Instance requesting the initial evidence.
 * @return Evidence for the known shared domain, otherwise no value.
 */
inline std::optional<SimInitialRecoveryEvidence> MakeTwoCardTestInitialEvidence(
    const SimResourceKey &key, SimRuntimeEpoch epoch)
{
    if (key.simVerifiedPhysicalDomain_ != "primary-shared") {
        return std::nullopt;
    }
    return SimInitialRecoveryEvidence {epoch, true, true};
}

} // namespace OHOS::Telephony::MultiSim::Test

#endif // OHOS_TELEPHONY_MULTISIM_TEST_TWO_CARD_DISCOVERY_TEST_PORTS_H
