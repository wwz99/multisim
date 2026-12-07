/*
 * Copyright (c) 2026 multisim contributors.
 * Licensed under the Apache License, Version 2.0.
 */

/** @file Drives the Target SIM object graph through public entries and host evidence ports. */
#include <gtest/gtest.h>

#include <chrono>
#include <condition_variable>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "infrastructure/assembly/sim_module.h"
#include "role_assignment/assignment_store_adapter.h"
#include "telephony_errors.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
using namespace std::chrono_literals;

constexpr SimLegacyCallerRef CALLER {7};
constexpr auto PRIMARY_KEY = "persist.telephony.MainSlotId";
constexpr auto MAIN_ICCID_KEY = "persist.telephony.MainCard.Iccid";
constexpr auto DATA_KEY = "persist.telephony.MainCellularDataSlotId";
constexpr auto PREFERENCE_KEY = "persist.telephony.userPreferPrimarySlot";
constexpr auto ICCID_METADATA = "0000000A0000040000000000000000";

/** @brief Synthetic USIM input with both wire and decoded representations. */
struct BlackBoxCardTestRecord {
    SimSlotId simSlot_;
    SimSubscriptionId simSubscription_;
    const char *simBytes_;
    const char *simFull_;
    const char *simDecimal_;
};
constexpr BlackBoxCardTestRecord CARD_A {{0}, {40},
    "980000000000000000F0", "8900000000000000000F", "8900000000000000000"};
constexpr BlackBoxCardTestRecord CARD_B {{1}, {41},
    "980000000000000000F1", "8900000000000000001F", "8900000000000000001"};

/**
 * @brief Models ICCID transport via SimEfIoPort for Card Records.
 * Captures route, command and ticket; the test returns raw bytes through SimModule.
 * Tracks accepted handoffs in memory. APDU exchange and reader timing are outside this model.
 */
class FakeBlackBoxEfIoPort final : public SimEfIoPort {
public:
    /** @brief Identifies the host's shared card transport domain. @see SimEfIoPort::InitialResources */
    std::vector<SimResourceKey> InitialResources() const override
    {
        return {{"primary-shared"}};
    }

    /** @brief Offers the MF route for the fixture's USIM ICCID. @see SimEfIoPort::ResolveEfRoute */
    std::optional<SimEfIoRoute> ResolveEfRoute(const SimSessionRef &session, SimEfField field) override
    {
        if (field != SimEfField::Iccid || session.simApplication_.simApplicationKey_ != "USIM") {
            return std::nullopt;
        }
        return SimEfIoRoute {{{"primary-shared"}}, "3F00", 1};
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
        return {slot, slot == SimSlotId {1} ? 0 : 1, true, false, 7, true,
            SimPrimaryProtocolRouting {200, {{100, {0}, 7}, {200, {1}, 7}}}};
    }

    /**
     * @brief Records the original command when its send permit is acquired.
     * @see SimRadioPlatformPort::SubmitPrimaryRadio
     */
    SimRadioSubmitResult SubmitPrimaryRadio(const SimRadioSwitchRequest &request, uint64_t token,
        const SimRadioSendPermit &permit) override
    {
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

    std::vector<std::pair<SimRadioSwitchRequest, uint64_t>> simRequests_;
    size_t simPending_ {0};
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
        ADD_FAILURE() << "Unexpected Legacy validation/completion error " << static_cast<int>(error);
        return TELEPHONY_ERR_FAIL;
    }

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
        EXPECT_EQ(budget, LEGACY_DEDICATED_PRIMARY_WAIT_MS);
        ++simWaits_;
        simWaiter_ = waiter;
        EXPECT_FALSE(ready());
        simChanged_.notify_all();
        const bool completed = simChanged_.wait_for(lock, 15s, ready);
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

    /** @brief Synchronizes with the first wait entry. @return Waiter identity or no value on watchdog expiry. */
    std::optional<SimSynchronousWaitRef> AwaitEntry()
    {
        std::unique_lock<std::mutex> lock(simMutex_);
        simChanged_.wait_for(lock, 10s, [&] { return simWaiter_.has_value(); });
        return simWaiter_;
    }

    // Read by the test only after joining the original caller.
    size_t simWaits_ {0};
    std::vector<SimSynchronousWaitRef> simWakes_;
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
    /** @brief Rejects unexpected timer registration. @see SimRetrySchedulerPort::ScheduleRetry */
    std::optional<uint64_t> ScheduleRetry(const SimScheduledRetryEvent &, uint64_t,
        const std::weak_ptr<SimScheduledRetrySink> &) override
    {
        ++simAudit_.simRejected_;
        return std::nullopt;
    }

    /** @brief Returns false because this scheduler retains no timer IDs. @see SimRetrySchedulerPort::CancelRetry */
    bool CancelRetry(uint64_t) override
    {
        return false;
    }

    /** @brief Acknowledges owner cancellation on an empty timer queue. @see SimRetrySchedulerPort::CancelAllForOwner */
    bool CancelAllForOwner(SimRuntimeEpoch, SimRequestOwner) override
    {
        return true;
    }

    /** @brief Seals timer admission. @see SimRetrySchedulerPort::StopAcceptingAndCancel */
    bool StopAcceptingAndCancel() override
    {
        simAudit_.simAccepting_ = false;
        return true;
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
private:
    size_t simRunning_ {0};
    SimRetrySchedulerAudit simAudit_;
};

/**
 * @brief Owns the platform ports borrowed by the production Assignment adapter.
 * The module's aliasing shared pointer keeps this entire object alive.
 */
struct BlackBoxAssignmentTestPorts {
    FakeBlackBoxParameterPort simParameters_;
    FakeBlackBoxRoleProviderPort simProvider_;
    SimAssignmentStoreAdapter simAdapter_ {simParameters_, &simProvider_};
};

/**
 * @brief Owns one isolated Target module and its platform replacements.
 * EF and discovery run on the test thread. The original Primary call owns a
 * worker until its future is joined. The Wait mutex publishes preceding writes
 * before the test reads any Radio/host trace, and later reads follow the join.
 */
class MultiSimBlackBoxE2ETestFixture : public testing::Test {
protected:
    /** @brief Assembles the two-slot graph with an empty startup snapshot. */
    void SetUp() override;
    /** @brief Seals admission after an assertion aborts the scenario before its explicit drain. */
    void TearDown() override;
    /** @brief Checks initial and observed application identity through public entries. */
    void ObserveApplications();
    /** @brief Drives two EF handoffs for one observed application.
     * @param[in] card Synthetic input for its slot.
     * @param[in] session Application session returned by the module.
     */
    void ReadIccid(const BlackBoxCardTestRecord &card, const SimSessionRef &session);
    /** @brief Checks one published Account, Binding and Discovery Roles against persisted evidence.
     * @param[in] card Synthetic input and expected subscription.
     * @param[in] index Store transcript index for this card.
     */
    void CheckDiscovery(const BlackBoxCardTestRecord &card, size_t index);
    /** @brief Sends the dedicated Primary request and delivers its original device evidence. */
    void SwitchPrimary();
    /** @brief Verifies interim and final role side effects, including notification order. */
    void CheckRoleEffects();
    /** @brief Seals and verifies module/port quiescence and graph release. */
    void Drain();

    const std::shared_ptr<FakeBlackBoxEfIoPort> simEf_ = std::make_shared<FakeBlackBoxEfIoPort>();
    const std::shared_ptr<FakeBlackBoxAccountStore> simStore_ = std::make_shared<FakeBlackBoxAccountStore>();
    const std::shared_ptr<BlackBoxAssignmentTestPorts> simAssignment_ = std::make_shared<BlackBoxAssignmentTestPorts>();
    const std::shared_ptr<FakeBlackBoxRadioPlatformPort> simRadio_ = std::make_shared<FakeBlackBoxRadioPlatformPort>();
    const std::shared_ptr<FakeBlackBoxLegacyHostPort> simHost_ = std::make_shared<FakeBlackBoxLegacyHostPort>();
    const std::shared_ptr<RecordingBlackBoxCompletionPort> simCompletion_ =
        std::make_shared<RecordingBlackBoxCompletionPort>();
    const std::shared_ptr<FakeBlackBoxWaitPort> simWait_ = std::make_shared<FakeBlackBoxWaitPort>();
    const std::shared_ptr<RecordingBlackBoxOutputPort> simOutput_ = std::make_shared<RecordingBlackBoxOutputPort>();
    const std::shared_ptr<FakeBlackBoxScheduler> simScheduler_ = std::make_shared<FakeBlackBoxScheduler>();
    SimCoreModuleHandle simModule_;
    std::optional<SimSessionRef> simSessionA_;
    std::optional<SimSessionRef> simSessionB_;
};

void MultiSimBlackBoxE2ETestFixture::SetUp()
{
    auto catalog = std::make_shared<SimSlotCatalog>(std::vector<SimSlotDescriptor> {
        {{0}, SimEndpointKind::Physical, 1, SimRadioDomainId {"m1"}, SimVisibilityClass::Ordinary, false},
        {{1}, SimEndpointKind::Physical, 0, SimRadioDomainId {"m0"}, SimVisibilityClass::Ordinary, false}},
        SimLegacyCapacityMeasures {2, 2, 2, 2, 2});
    SimCoreModulePorts ports;
    ports.simAccountStore_ = simStore_;
    ports.simAssignmentStore_ = std::shared_ptr<SimAssignmentStore>(simAssignment_, &simAssignment_->simAdapter_);
    ports.simOutput_ = simOutput_;
    ports.simCompletion_ = simCompletion_;
    ports.simRadio_ = simRadio_;
    ports.simScheduler_ = simScheduler_;
    ports.simOwnerDispatch_ = simScheduler_;
    ports.simInitialEvidence_ = [](const SimResourceKey &key, SimRuntimeEpoch epoch)
        -> std::optional<SimInitialRecoveryEvidence> {
        // The host knows the shared EF/Radio domain starts idle, only for the requested epoch.
        if (key.simVerifiedPhysicalDomain_ != "primary-shared") {
            return std::nullopt;
        }
        return SimInitialRecoveryEvidence {epoch, true, true};
    };
    ports.simPrimaryHost_ = simHost_;
    ports.simPrimaryWait_ = simWait_;
    ports.simEfIo_ = simEf_;
    auto created = CreateCoreSimModule(std::move(ports), std::move(catalog), {});
    const auto *failure = std::get_if<SimModuleInitFailure>(&created);
    ASSERT_EQ(failure, nullptr);
    simModule_ = std::get<SimCoreModuleHandle>(std::move(created));
    ASSERT_NE(simModule_, nullptr);
    EXPECT_EQ(simModule_->Catalog().Slots().size(), 2u);
    EXPECT_TRUE(simStore_->simRows_.empty());
    for (const auto &card : {CARD_A, CARD_B}) {
        EXPECT_FALSE(simModule_->ReadAccount(card.simSubscription_));
        EXPECT_FALSE(simModule_->FindBinding(card.simSlot_));
    }
}

void MultiSimBlackBoxE2ETestFixture::TearDown()
{
    if (simModule_) {
        // A failed phase may leave original effects unresolved. Stop without fabricating recovery evidence.
        static_cast<void>(simModule_->StopAcceptingAndDrain());
    }
}

void MultiSimBlackBoxE2ETestFixture::ObserveApplications()
{
    simSessionA_ = simModule_->ObserveCardApplication({CARD_A.simSlot_, "USIM"}, 1);
    simSessionB_ = simModule_->ObserveCardApplication({CARD_B.simSlot_, "USIM"}, 1);
    ASSERT_TRUE(simSessionA_ && simSessionB_);
    EXPECT_EQ(*simSessionA_, (SimSessionRef {simModule_->Epoch(), {CARD_A.simSlot_, "USIM"}, 1}));
    EXPECT_EQ(*simSessionB_, (SimSessionRef {simModule_->Epoch(), {CARD_B.simSlot_, "USIM"}, 1}));
    EXPECT_TRUE(simStore_->simMatches_.empty());
    EXPECT_FALSE(simModule_->FindBinding(CARD_A.simSlot_));
    EXPECT_FALSE(simModule_->FindBinding(CARD_B.simSlot_));
}

void MultiSimBlackBoxE2ETestFixture::ReadIccid(const BlackBoxCardTestRecord &card, const SimSessionRef &session)
{
    size_t count = simEf_->simCommands_.size();
    const auto request = simModule_->LoadIccid(session);
    ASSERT_TRUE(request);
    std::optional<SimCardCommandTicket> metadataTicket;
    for (const auto code : {SimEfIoCommand::Code::GetResponse, SimEfIoCommand::Code::ReadBinary}) {
        ASSERT_EQ(simEf_->simCommands_.size(), ++count);
        ASSERT_EQ(simEf_->simPending_, 1u);
        // Copy the captured command before evidence can synchronously append the next command.
        const auto [ticket, route, command] = simEf_->simCommands_.back();
        EXPECT_EQ(ticket.simSession_, session);
        EXPECT_EQ(ticket.simStep_.simRequest_, *request);
        EXPECT_EQ(route.simPath_, "3F00");
        EXPECT_EQ(command.simPath_, route.simPath_);
        EXPECT_EQ(command.simFileId_, 0x2fe2);
        EXPECT_EQ(command.simCode_, code);
        const bool isMetadata = code == SimEfIoCommand::Code::GetResponse;
        EXPECT_EQ(command.simRequestedBytes_, isMetadata ? 15 : 10);
        EXPECT_FALSE(simModule_->ReadIccidRecords(session));
        EXPECT_FALSE(simModule_->FindBinding(card.simSlot_));
        if (metadataTicket) {
            EXPECT_NE(ticket.simFence_, metadataTicket->simFence_);
        } else {
            metadataTicket = ticket;
        }
        // This is the device-end event for the original ticket. The reply may submit READ BINARY inline.
        --simEf_->simPending_;
        const SimCardCommandEvidence reply {ticket, SimEffectKnowledge::ConfirmedApplied, true, true, true, false,
            isMetadata ? ICCID_METADATA : card.simBytes_};
        ASSERT_TRUE(simModule_->AcceptIccidIoEvidence(reply));
    }
    const auto records = simModule_->ReadIccidRecords(session);
    ASSERT_TRUE(records);
    EXPECT_EQ(records->simFull_, card.simFull_);
    EXPECT_EQ(records->simDecimal_, card.simDecimal_);
}

void MultiSimBlackBoxE2ETestFixture::CheckDiscovery(const BlackBoxCardTestRecord &card, size_t index)
{
    ASSERT_LT(index, simStore_->simMatches_.size());
    ASSERT_LT(index, simStore_->simWrites_.size());
    EXPECT_EQ(simStore_->simMatches_[index], card.simFull_);
    const auto &plan = simStore_->simWrites_[index];
    EXPECT_FALSE(plan.simExistingSubscription_);
    EXPECT_EQ(plan.simAccountFields_.simIccid_, card.simFull_);
    EXPECT_EQ(plan.simAccountFields_.simLegacyPosition_, card.simSlot_);
    EXPECT_TRUE(plan.simAccountFields_.simActive_);
    const auto row = simStore_->simRows_.find(card.simFull_);
    ASSERT_NE(row, simStore_->simRows_.end());
    const auto binding = simModule_->FindBinding(card.simSlot_);
    const auto account = simModule_->ReadAccount(card.simSubscription_);
    ASSERT_TRUE(binding && account);
    EXPECT_EQ(account->simSubscription_, card.simSubscription_);
    EXPECT_EQ(binding->simSubscription_, account->simSubscription_);
    EXPECT_EQ(binding->simSubscription_, row->second.simSubscription_);
    EXPECT_EQ(binding->simSlot_, row->second.simLegacyPosition_);
    EXPECT_EQ(account->simActiveProjection_, row->second.simActive_);
    const auto roles = simModule_->ReadConfirmedDiscoveryRoles(card.simSubscription_);
    ASSERT_TRUE(roles);
    EXPECT_EQ(roles->simCall_, plan.simCall_);
    EXPECT_FALSE(roles->simHistoricalOnly_);
    EXPECT_FALSE(simModule_->ReadDiscoveryReceipt(plan.simCall_));
}

void MultiSimBlackBoxE2ETestFixture::SwitchPrimary()
{
    EXPECT_EQ(simModule_->ReadPrimaryResourceState(), SimResourceState::Available);
    // The future joins on scope exit, even on a fatal assertion. The bounded fake wait permits failure cleanup.
    auto caller = std::async(std::launch::async, [module = simModule_] {
        return module->SetPrimarySlotId(CARD_B.simSlot_.simLegacySlotId_, CALLER);
    });
    const auto waiter = simWait_->AwaitEntry();
    ASSERT_TRUE(waiter);
    ASSERT_EQ(simRadio_->simRequests_.size(), 1u);
    EXPECT_EQ(caller.wait_for(0s), std::future_status::timeout);
    EXPECT_EQ(simRadio_->simPending_, 1u);
    EXPECT_EQ(simModule_->ReadPrimaryResourceState(), SimResourceState::InFlight);
    EXPECT_FALSE(simModule_->ReadAssignment().simLastPrimary_);
    EXPECT_TRUE(simOutput_->simEvents_.empty());
    const auto [request, token] = simRadio_->simRequests_.front();
    EXPECT_EQ(request.simMode_, SimPrimarySwitchMode::WithoutModemRestart);
    EXPECT_EQ(request.simStep_.simRequest_.simEpoch_, simModule_->Epoch());
    EXPECT_EQ(request.simTarget_, CARD_B.simSlot_);
    const auto binding = simModule_->FindBinding(CARD_B.simSlot_);
    ASSERT_TRUE(request.simExpectedBinding_ && binding);
    EXPECT_EQ(request.simExpectedBinding_->simSlot_, binding->simSlot_);
    EXPECT_EQ(request.simExpectedBinding_->simSubscription_, binding->simSubscription_);
    EXPECT_EQ(request.simExpectedBinding_->simBindingRevision_, binding->simBindingRevision_);
    EXPECT_EQ(request.simPhase_, 0u);
    EXPECT_NE(request.simProtocolSession_, 0u);
    EXPECT_EQ(request.simMemberCount_, 1u);
    ASSERT_TRUE(request.simMember_);
    EXPECT_EQ(request.simMember_->simNativeMember_, 200u);
    EXPECT_EQ(request.simMember_->simRoute_, CARD_B.simSlot_);
    EXPECT_EQ(request.simMember_->simRouteRevision_, 7u);
    EXPECT_NE(token, 0u);

    // Preserve the complete step (and epoch), binding, protocol session and serial from the handoff.
    const SimRadioDeviceResult reply {token,
        {request.simStep_, request.simMember_->simRoute_, request.simExpectedBinding_, request.simProtocolSession_,
            request.simPhase_, false, SimEffectKnowledge::ConfirmedApplied, TELEPHONY_ERR_SUCCESS},
        true, true, false, static_cast<int32_t>(token)};
    ASSERT_TRUE(simModule_->AcceptRadioDeviceResult(reply));
    --simRadio_->simPending_;
    EXPECT_EQ(caller.get(), TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(simModule_->ReadAssignment().simLastPrimary_, CARD_B.simSlot_);
    EXPECT_EQ(simModule_->ReadAssignment().simDefaultData_, CARD_B.simSubscription_);
    EXPECT_EQ(simModule_->ReadPrimaryResourceState(), SimResourceState::Available);
    EXPECT_FALSE(simModule_->AcceptRadioDeviceResult(reply));
    EXPECT_EQ(simWait_->simWaits_, 1u);
    ASSERT_EQ(simWait_->simWakes_.size(), 1u);
    EXPECT_EQ(simWait_->simWakes_.front().simValue_, waiter->simValue_);
    EXPECT_EQ(simWait_->simWakes_.front().simOrigin_, waiter->simOrigin_);
    EXPECT_EQ(simHost_->simAccountChanges_, 1u);
    ASSERT_EQ(simRadio_->simSenseEnds_.size(), 1u);
    EXPECT_EQ(simRadio_->simSenseEnds_.front().first, request.simStep_);
    EXPECT_EQ(simRadio_->simSenseEnds_.front().second.simKey_, request.simDomain_.simKey_);
}

void MultiSimBlackBoxE2ETestFixture::CheckRoleEffects()
{
    using ParameterWrite = std::pair<std::string, std::string>;
    const auto &parameters = simAssignment_->simParameters_;
    // Dedicated mode needs no rollback snapshot. The ordered writes include Primary's coupled Data write.
    EXPECT_TRUE(parameters.simReads_.empty());
    EXPECT_EQ(parameters.simWrites_, (std::vector<ParameterWrite> {
        {PREFERENCE_KEY, "true"}, {PRIMARY_KEY, "1"},
        {MAIN_ICCID_KEY, "74521530E5A833F07288AC53CF08299C3D4EEBF5AE991E3D0EEB47FE48726F0F"},
        {DATA_KEY, "1"}, {DATA_KEY, "0"}}));

    const auto &updates = simAssignment_->simProvider_.simUpdates_;
    ASSERT_EQ(updates.size(), 2u);
    EXPECT_EQ(updates[0].simOperation_.simRole_, SimDefaultRole::Voice);
    EXPECT_EQ(updates[0].simOperation_.simSubscription_, CARD_B.simSubscription_);
    EXPECT_EQ(updates[0].simValues_, (SimRoleProviderValues {{{"sim_id", 41}, {"card_type", 1}}}));
    EXPECT_EQ(updates[1].simOperation_.simRole_, SimDefaultRole::Sms);
    EXPECT_EQ(updates[1].simOperation_.simSubscription_, CARD_A.simSubscription_);
    EXPECT_EQ(updates[1].simValues_, (SimRoleProviderValues {{{"sim_id", 40}, {"card_type", 2}}}));
    for (const auto &update : updates) {
        EXPECT_EQ(update.simUri_, "datashare:///com.ohos.simability/sim/sim_info/set_card");
        EXPECT_EQ(update.simResult_.simResult_, TELEPHONY_ERR_SUCCESS);
        EXPECT_TRUE(update.simResult_.Settled());
        EXPECT_EQ(update.simResult_.simEffect_, SimRoleProviderEffect::Applied);
    }

    const auto view = simModule_->ReadAssignment();
    EXPECT_EQ(view.simLastPrimary_, CARD_B.simSlot_);
    EXPECT_EQ(view.simLastData_, CARD_A.simSlot_);
    EXPECT_EQ(view.simDefaultData_, CARD_A.simSubscription_);
    EXPECT_EQ(view.simDefaultVoice_, CARD_B.simSubscription_);
    EXPECT_EQ(view.simDefaultSms_, CARD_A.simSubscription_);

    const std::vector<RecordingBlackBoxOutputPort::Event> expected {
        {"primary", view.simLastPrimary_, CARD_B.simSubscription_}, {"data", CARD_B.simSlot_, CARD_B.simSubscription_},
        {"data", view.simLastData_, view.simDefaultData_}, {"voice", std::nullopt, view.simDefaultVoice_},
        {"sms", std::nullopt, view.simDefaultSms_}};
    const auto &events = simOutput_->simEvents_;
    ASSERT_EQ(events.size(), expected.size());
    for (size_t index = 0; index < expected.size(); ++index) {
        EXPECT_EQ(events[index].simKind_, expected[index].simKind_);
        EXPECT_EQ(events[index].simSlot_, expected[index].simSlot_);
        EXPECT_EQ(events[index].simSubscription_, expected[index].simSubscription_);
    }
    EXPECT_EQ(simOutput_->simDataReports_, std::vector<SimSlotId> {CARD_A.simSlot_});
    EXPECT_EQ(simOutput_->simPhases_, (std::vector<std::pair<SimPrimaryPhaseNotification, bool>> {
        {SimPrimaryPhaseNotification::STARTED, true}, {SimPrimaryPhaseNotification::FINISHED, true}}));
}

void MultiSimBlackBoxE2ETestFixture::Drain()
{
    EXPECT_FALSE(simModule_->ReadPrimaryProjectionReceipt());
    EXPECT_FALSE(simModule_->ReadDataParameterReceipt());
    EXPECT_FALSE(simModule_->ReadRoleProviderReceipt(SimDefaultRole::Voice));
    EXPECT_FALSE(simModule_->ReadRoleProviderReceipt(SimDefaultRole::Sms));
    // The normal Radio result has delivered once. Stop posts its own synchronous Owner seal task.
    EXPECT_EQ(simScheduler_->simPosts_, 1u);
    ASSERT_EQ(simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
    const auto close = simModule_->ReadCloseReceipt();
    EXPECT_TRUE(close.simSealed_);
    EXPECT_TRUE(close.simDrained_);
    EXPECT_TRUE(close.simModuleFrames_.empty());
    EXPECT_FALSE(close.simPrimaryFrame_);
    EXPECT_TRUE(close.simCard_.empty());
    EXPECT_TRUE(close.simDiscoveries_.empty());
    EXPECT_TRUE(close.simRadio_.simDevice_.empty());
    EXPECT_TRUE(close.simRadio_.simEndedRounds_.empty());
    EXPECT_TRUE(close.simRadio_.simOwner_.empty());
    EXPECT_EQ(close.simRadio_.simOwnerFrames_, 0u);
    EXPECT_TRUE(close.simAssignment_.simPrimary_.empty());
    EXPECT_FALSE(close.simAssignment_.simParameterWrites_);
    EXPECT_TRUE(close.simAssignment_.simProviderWrites_.empty());
    EXPECT_TRUE(close.simAssignment_.simDiscoveryRoles_.empty());
    EXPECT_EQ(simEf_->simPending_, 0u);
    EXPECT_EQ(simRadio_->simPending_, 0u);
    EXPECT_EQ(simRadio_->simRequests_.size(), 1u);
    EXPECT_EQ(simScheduler_->simPosts_, 2u);
    EXPECT_EQ(simScheduler_->simPosts_, simScheduler_->simFinished_);
    EXPECT_EQ(simScheduler_->RadioOwnerCallbacksDrained(), true);
    const auto audit = simScheduler_->Audit();
    EXPECT_EQ(audit.simRejected_, 0u);
    EXPECT_EQ(audit.simPending_, 0u);
    EXPECT_EQ(audit.simRunning_, 0u);
    const std::weak_ptr<SimModule> graph = simModule_;
    simModule_.reset();
    EXPECT_TRUE(graph.expired());
}

// SIM_TEST_FLOW_BEGIN
// id: MultiSimBlackBoxE2ETestFixture.TwoCardDiscoveryAndRoleAssignment
// business: 双 USIM 原始 EF 发现账户后切主卡，并分别配置 Data、Voice 和 SMS
// preconditions: 两槽应用尚未发现；空账户库；可用共享资源；支持 dedicated Primary 的 Host Radio
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveCardApplication
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveCardApplication → SimCardObservationRuntime::ObserveCardApplication → SimSessionRegistry::PublishApplicationSession ⇢ SimModule::LoadIccid → SimEfRecordsRuntime::Load → SimCardCommandTransport::Submit ⇢ SimModule::AcceptIccidIoEvidence → SimCardCommandTransport::AcceptEvidence → SimEfRecordsRuntime::AcceptRead → SimCardObservationRuntime::PublishRecordIdentity → SimTopologyService::DiscoverAccount → SimAccountStore::MatchDiscoveryAccount → SimAccountStore::WriteDiscoveredAccount → SimTopologyService::ContinueDiscovery → SimAccountRegistry::PublishDiscovery → SimBindingIndex::PublishBinding → SimTopologyService::FinalizeDiscovery ⇢ SimModule::SetPrimarySlotId → SimLegacyFacade::SetPrimarySlotId → SimAssignmentService::StartPrimarySwitch → SimResourceRadioRuntime::SwitchPrimaryRadio ⇢ SimModule::AcceptRadioDeviceResult → SimResourceRadioRuntime::AcceptDeviceResult → SimModule::AcceptRadioStep → SimAssignmentService::AcceptRadioStep → SimAssignmentService::RunTrackedPrimaryParameters → SimLegacyCompletion::CompleteLegacyInt ⇢ SimModule::SetDefaultCellularDataSlotId → SimLegacyFacade::SetDefaultCellularDataSlotId → SimAssignmentService::SetDefaultRole ⇢ SimModule::SetDefaultVoiceSlotId / SimModule::SetDefaultSmsSlotId → SimLegacyFacade::SetDefaultCallMessageRole → SimAssignmentStoreAdapter::WriteDefaultRole ⇢ SimModule::StopAcceptingAndDrain
// test_doubles: FakeBlackBoxEfIoPort → SimEfIoPort；FakeBlackBoxAccountStore → SimAccountStore；FakeBlackBoxParameterPort → SimAssignmentParameterPort；FakeBlackBoxRoleProviderPort → SimAssignmentRoleProviderPort；FakeBlackBoxRadioPlatformPort → SimRadioPlatformPort；FakeBlackBoxLegacyHostPort → SimLegacyPrimaryHostPort；RecordingBlackBoxCompletionPort → SimLegacyIntCompletionPort；FakeBlackBoxWaitPort → SimLegacyPrimaryWaitPort；RecordingBlackBoxOutputPort → SimAssignmentOutputPort；FakeBlackBoxScheduler → SimRetrySchedulerPort / SimRadioOwnerDispatchPort
// assertions: 两份原始 EF 解码与两个 Account/Binding/Discovery Roles；设备原请求关联、重复回执拒绝、单次唤醒、资源恢复；Primary=1、Data=0、Voice=41、SMS=40；参数与 Provider 顺序、通知与 Drain
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveCardApplication | card/records/ef_records_runtime.cpp#SimEfRecordsRuntime::AcceptRead | account/topology_service.cpp#SimTopologyService::DiscoverAccount | role_assignment/assignment_service.cpp#SimAssignmentService::StartPrimarySwitch | device/resource/resource_radio_runtime.cpp#SimResourceRadioRuntime::AcceptDeviceResult | infrastructure/compatibility/events/legacy_completion.cpp#SimLegacyCompletion::CompleteLegacyInt | infrastructure/assembly/sim_module_factory.cpp#SimModule::SetDefaultCellularDataSlotId | role_assignment/assignment_store_adapter.cpp#SimAssignmentStoreAdapter::WriteDefaultRole | infrastructure/assembly/sim_module_factory.cpp#SimModule::StopAcceptingAndDrain
// coverage_boundary: Target Host 完整对象图；真实 ICCID 传输、RIL/HDI、SA/IPC、参数服务、DataShare 和广播交付在边界之外
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST_F(MultiSimBlackBoxE2ETestFixture, TwoCardDiscoveryAndRoleAssignment)
{
    // Session creation alone must leave the Account store untouched.
    ASSERT_NO_FATAL_FAILURE(ObserveApplications());
    ASSERT_NO_FATAL_FAILURE(ReadIccid(CARD_A, *simSessionA_));
    ASSERT_NO_FATAL_FAILURE(ReadIccid(CARD_B, *simSessionB_));

    // The second EF reply of each card has already traversed synchronous Discovery and Binding publication.
    ASSERT_EQ(simStore_->simMatches_.size(), 2u);
    ASSERT_EQ(simStore_->simWrites_.size(), 2u);
    ASSERT_EQ(simStore_->simRows_.size(), 2u);
    EXPECT_EQ(simEf_->simCommands_.size(), 4u);
    ASSERT_NO_FATAL_FAILURE(CheckDiscovery(CARD_A, 0));
    ASSERT_NO_FATAL_FAILURE(CheckDiscovery(CARD_B, 1));
    EXPECT_EQ(simModule_->PendingDiscoveryRoles(), 0u);

    ASSERT_NO_FATAL_FAILURE(SwitchPrimary());
    // Primary moves Data to slot 1 first. Explicit Data selection then moves Data back to slot 0.
    ASSERT_EQ(simModule_->SetDefaultCellularDataSlotId(0, CALLER), TELEPHONY_ERR_SUCCESS);
    ASSERT_EQ(simModule_->SetDefaultVoiceSlotId(1, CALLER), TELEPHONY_ERR_SUCCESS);
    ASSERT_EQ(simModule_->SetDefaultSmsSlotId(0, CALLER), TELEPHONY_ERR_SUCCESS);
    ASSERT_NO_FATAL_FAILURE(CheckRoleEffects());

    EXPECT_EQ(simHost_->simChecks_, (std::vector<std::pair<std::string, uint64_t>> {
        {"system", 7}, {"permission", 7}, {"slot", 1}, {"system", 7}, {"permission", 7},
        {"system", 7}, {"permission", 7}, {"slot", 1}, {"system", 7}, {"permission", 7}}));
    EXPECT_EQ(simHost_->simAccountChanges_, 4u);
    EXPECT_TRUE(simCompletion_->simResults_.empty());
    EXPECT_EQ(simModule_->PendingDiscoveryRoles(), 0u);
    EXPECT_NO_FATAL_FAILURE(Drain());
}
} // namespace
} // namespace OHOS::Telephony::MultiSim::Test
