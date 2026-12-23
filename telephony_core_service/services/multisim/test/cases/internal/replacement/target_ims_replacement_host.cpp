// SPDX-License-Identifier: Apache-2.0
/** @file Binds the real CMI consumer to a single Target SO instance for the IMS read scenario. */

#include <algorithm>
#include <dlfcn.h>
#include <future>
#include <utility>
#include "security_boundary.h"
#include "telephony_permission.h"

#include "core_manager_inner.h"
#include "core_service_sim.h"
#include "core_service_errors.h"
#include "common_event_support.h"
#include "account/account_store_adapter.h"
#include "ims_replacement_test_host.h"
#include "replacement/unmigrated_sim_manager.h"
#include "sim_replacement_host_lifecycle.h"
#include "../../target/account/discovery/topology_test_ports.h"
#include "../../target/blackbox_learning/two_card_discovery_test_ports.h"
#include "sim_manager_ims_query.h"

namespace OHOS::AppExecFwk {
/** @brief Supplies the CoreServiceSim Host constructor while asynchronous product entrypoints remain unused. */
std::shared_ptr<EventRunner> EventRunner::Create(const std::string &, ThreadMode)
{
    return std::make_shared<EventRunner>();
}

/** @brief Keeps unsupported async CoreServiceSim work fail-closed in this direct CMI-only Host. */
bool EventHandler::PostTask(const std::function<void()> &, const std::string &, int64_t)
{
    return false;
}
}

namespace OHOS::Telephony::MultiSim::Test {
namespace {
/** @brief Marshals migrated CMI operations to the retained private SO interface. */
class TargetImsManager final : public UnmigratedSimManager {
public:
    /** @brief Identifies the actual route; both adapters retain the same library instance. */
    enum class PrimaryIngress { SYSTEM_CMI, MANUAL_CORE };
    /**
     * @brief Retains the library instance behind the selected consumer route.
     * @param[in] module Non-null result of the original SO factory.
     * @param[in] primaryIngress Whether this adapter serves CMI or the real Core manual entry.
     */
    TargetImsManager(const SimServiceModuleHandle &module, PrimaryIngress primaryIngress)
        : simQuery_(module), simModule_(module), simPrimaryIngress_(primaryIngress) {}

    /** @brief Forwards the original slot and output reference. @see SimManagerImsQuery::QueryImsSwitch */
    int32_t QueryImsSwitch(int32_t slotId, int32_t &preference) override
    {
        return simQuery_.QueryImsSwitch(slotId, preference);
    }
    /** @brief Forwards the existing CoreManagerInner notification into the selected SIM instance. */
    int32_t NotifySimSlotsMapping(int32_t slotId) override
    {
        return simModule_->NotifySimSlotsMapping(slotId);
    }
    /** @brief Forwards verified Card presence, preserving the caller's output on absence. */
    int32_t HasSimCard(int32_t slotId, bool &hasSimCard) override
    {
        return simModule_->HasManagerSimCard(slotId, hasSimCard);
    }
    /** @brief Reads Account activation through the SO. */
    bool IsSimActive(int32_t slotId) override
    {
        return simModule_->IsManagerSimActive(slotId);
    }
    /** @brief Selects priority from the consumer route, not the legacy Radio-branch flag. */
    int32_t SetPrimarySlotId(int32_t slotId, bool isUserSet) override
    {
        return simPrimaryIngress_ == PrimaryIngress::MANUAL_CORE ? simModule_->SetManualManagerPrimarySlotId(slotId) :
            simModule_->SetManagerPrimarySlotId(slotId, isUserSet);
    }
    /** @brief Forwards the CMI Data slot to the SO's Manager contract. */
    int32_t SetDefaultCellularDataSlotId(int32_t slotId) override
    {
        return simModule_->SetManagerDefaultRole(SimDefaultRole::Data, slotId);
    }
    /** @brief Forwards the CMI Voice slot or clear sentinel. */
    int32_t SetDefaultVoiceSlotId(int32_t slotId) override
    {
        return simModule_->SetManagerDefaultRole(SimDefaultRole::Voice, slotId);
    }
    /** @brief Forwards the CMI SMS slot or clear sentinel. */
    int32_t SetDefaultSmsSlotId(int32_t slotId) override
    {
        return simModule_->SetManagerDefaultRole(SimDefaultRole::Sms, slotId);
    }
    /** @return The SO's Data slot projection as a legacy integer. */
    int32_t GetDefaultCellularDataSlotId() override
    {
        return simModule_->GetManagerDefaultRoleSlot(SimDefaultRole::Data);
    }
    /** @return The SO's Voice slot projection as a legacy integer. */
    int32_t GetDefaultVoiceSlotId() override
    {
        return simModule_->GetManagerDefaultRoleSlot(SimDefaultRole::Voice);
    }
    /** @return The SO's SMS slot projection as a legacy integer. */
    int32_t GetDefaultSmsSlotId() override
    {
        return simModule_->GetManagerDefaultRoleSlot(SimDefaultRole::Sms);
    }
    /** @brief Preserves the CMI Data output reference across the SO call. */
    int32_t GetDefaultCellularDataSimId(int32_t &simId) override
    {
        return simModule_->GetManagerDefaultRoleSimId(SimDefaultRole::Data, simId);
    }
    /** @brief Preserves the CMI Voice output reference across the SO call. */
    int32_t GetDefaultVoiceSimId(int32_t &simId) override
    {
        return simModule_->GetManagerDefaultRoleSimId(SimDefaultRole::Voice, simId);
    }
    /** @brief Preserves the CMI SMS output reference across the SO call. */
    int32_t GetDefaultSmsSimId(int32_t &simId) override
    {
        return simModule_->GetManagerDefaultRoleSimId(SimDefaultRole::Sms, simId);
    }
private:
    const SimManagerImsQuery simQuery_;
    const SimServiceModuleHandle simModule_;
    const PrimaryIngress simPrimaryIngress_; // Fixed when Core or CMI publishes this adapter.
};

/** @brief Supplies platform error values and records any unexpected notifications. */
class RecordingImsHostPort final : public SimLegacyPrimaryHostPort {
public:
    /** @brief The read-only scenario does not authorize system writes. */
    bool IsSystemCaller(SimLegacyCallerRef) override { return false; }
    /** @brief The read-only scenario does not authorize telephony mutation. */
    bool CanSetTelephonyState(SimLegacyCallerRef) override { return false; }
    /** @brief No Primary mutation is admitted. */
    bool SupportsPrimarySlot(SimSlotId) override { return false; }
    /** @brief Maps observed compatibility categories to existing telephony errors. */
    int32_t PrimaryError(SimLegacyPrimaryError error) const override
    {
        switch (error) {
            case SimLegacyPrimaryError::Unavailable:
                return TELEPHONY_ERR_LOCAL_PTR_NULL;
            case SimLegacyPrimaryError::InvalidArgument:
                return TELEPHONY_ERR_ARGUMENT_INVALID;
            case SimLegacyPrimaryError::InvalidSlot:
                return TELEPHONY_ERR_SLOTID_INVALID;
            case SimLegacyPrimaryError::NoCard:
                return TELEPHONY_ERR_NO_SIM_CARD;
            case SimLegacyPrimaryError::InactiveCard:
                return CORE_SERVICE_SIM_CARD_IS_NOT_ACTIVE;
            case SimLegacyPrimaryError::Failed:
                return TELEPHONY_ERR_FAIL;
            case SimLegacyPrimaryError::DatabaseWriteFailed:
                return TELEPHONY_ERR_DATABASE_WRITE_FAIL;
            case SimLegacyPrimaryError::BroadcastFailed:
                return TELEPHONY_ERR_PUBLISH_BROADCAST_FAIL;
            default:
                ADD_FAILURE() << "Unexpected compatibility error: " << static_cast<int>(error);
                return TELEPHONY_ERROR;
        }
    }
    /** @brief Observes the original account publication port after a successful role operation. */
    void NotifyOriginalAccountChanged() override
    {
        ++simNotifications_;
        if (simRolePlatform_) {
            simRolePlatform_->Record("ACCOUNT_NOTIFY");
        }
    }

    unsigned simNotifications_ {0};
    // Borrows the owning fixture's optional platform during this instance's lifetime.
    DefaultRoleTestPlatform *simRolePlatform_ {nullptr};
};

/**
 * @brief Exposes external role fixtures to the SO's Store and notification adapters.
 *
 * The Host fixture owns the shared response and observation model through Release.
 * This port records external effects chosen and sequenced by the real Assignment service.
 */
class DefaultRoleTestPorts final : public SimAssignmentParameterPort, public SimAssignmentRoleProviderPort,
    public SimAssignmentOutputPort {
public:
    /** @param[in] platform Borrowed tester-owned response model, alive through graph drain. */
    explicit DefaultRoleTestPorts(DefaultRoleTestPlatform &platform) : simPlatform_(platform) {}

    /** @see SimAssignmentParameterPort::Read */
    SimAssignmentParameterResult Read(const std::string &key, const std::string &fallback, std::string &value) override
    {
        if (simPlatform_.simPrimaryMode_.has_value() && key != DefaultRoleTestPlatform::DATA_PARAMETER) {
            EXPECT_TRUE(key == DefaultRoleTestPlatform::PRIMARY_PARAMETER ||
                key == DefaultRoleTestPlatform::PRIMARY_ICCID_PARAMETER);
            simPlatform_.Record("parameter_read:" + key);
            value = key == DefaultRoleTestPlatform::PRIMARY_PARAMETER ?
                simPlatform_.simStoredPrimary_ : simPlatform_.simStoredPrimaryIccid_;
            return {0, true};
        }
        EXPECT_EQ(key, DefaultRoleTestPlatform::DATA_PARAMETER);
        EXPECT_EQ(fallback, "0");
        simPlatform_.Record("parameter_read:" + key);
        if (simPlatform_.simParameterReadResult_ != 0) {
            return {simPlatform_.simParameterReadResult_, true};
        }
        value = simPlatform_.simStoredData_;
        return {0, true};
    }

    /** @see SimAssignmentParameterPort::Write */
    SimAssignmentParameterResult Write(const std::string &key, const std::string &value) override
    {
        if (key == DefaultRoleTestPlatform::DATA_PARAMETER) {
            return {simPlatform_.WriteData(value), true};
        }
        EXPECT_TRUE(simPlatform_.simPrimaryMode_.has_value());
        return {simPlatform_.WritePrimaryParameter(key, value), true};
    }

    /** @see SimAssignmentParameterPort::WriteTrackedParameter */
    SimTrackedParameterOutcome WriteTrackedParameter(const SimTrackedParameterOperation &operation,
        const std::string &key, const std::string &value) override
    {
        if (!simPlatform_.simPrimaryMode_.has_value()) {
            EXPECT_EQ(operation.simKey_, SimTrackedParameterKey::DefaultData);
        }
        const auto call = Write(key, value);
        return {call, call.simParameterResult_ == 0 ?
            SimEffectKnowledge::ConfirmedApplied : SimEffectKnowledge::ConfirmedNotApplied};
    }

    /** @see SimAssignmentRoleProviderPort::HasIndependentRoleTransactions */
    bool HasIndependentRoleTransactions() const override { return true; }

    /** @see SimAssignmentRoleProviderPort::ReadRoleProviderEvidence */
    std::optional<SimRoleProviderEvidence> ReadRoleProviderEvidence(const SimRoleProviderOperation &) override
    {
        return std::nullopt;
    }

    /** @see SimAssignmentRoleProviderPort::UpdateDefaultCard */
    SimRoleProviderOutcome UpdateDefaultCard(const SimRoleProviderOperation &, std::string_view uri,
        const SimRoleProviderValues &values) override
    {
        EXPECT_EQ(uri, DefaultRoleTestPlatform::ROLE_URI);
        EXPECT_EQ(values[0].first, "sim_id");
        EXPECT_EQ(values[1].first, "card_type");
        const auto result = simPlatform_.WriteRole(values[1].second, values[0].second);
        return {result, true, result == -1 ? SimRoleProviderEffect::NotWritten : SimRoleProviderEffect::Applied};
    }

    /** @see SimAssignmentOutputPort::PublishPrimaryPhase */
    void PublishPrimaryPhase(SimPrimaryPhaseNotification phase, bool userSet) override
    {
        EXPECT_TRUE(simPlatform_.simPrimaryMode_.has_value());
        simPlatform_.Record("phase:" + std::to_string(phase == SimPrimaryPhaseNotification::FINISHED) + ":" +
            std::to_string(userSet));
    }
    /** @see SimAssignmentOutputPort::PublishMainCardChanged */
    void PublishMainCardChanged(SimSlotId) override { ADD_FAILURE() << "Primary publication without identity"; }
    /** @see SimAssignmentOutputPort::PublishMainCardChanged */
    void PublishMainCardChanged(SimSlotId slot, SimSubscriptionId subscription) override
    {
        EXPECT_TRUE(simPlatform_.simPrimaryMode_.has_value());
        simPlatform_.Record("main:" + std::to_string(slot.simLegacySlotId_) + ":" +
            std::to_string(subscription.simLegacySimId_));
    }
    /** @see SimAssignmentOutputPort::PublishDefaultDataChanged */
    void PublishDefaultDataChanged(SimSlotId, SimSubscriptionId subscription) override
    {
        RecordBroadcast(EventFwk::CommonEventSupport::COMMON_EVENT_SIM_CARD_DEFAULT_DATA_SUBSCRIPTION_CHANGED,
            "defaultCellularDataSimIdChanged", subscription.simLegacySimId_);
    }
    /** @see SimAssignmentOutputPort::ReportDefaultDataSelection */
    void ReportDefaultDataSelection(SimSlotId) override { simPlatform_.Record("SET_DEFAULT_CELLULAR_DATA"); }
    /** @see SimAssignmentOutputPort::PublishDefaultRoleChanged */
    bool PublishDefaultRoleChanged(SimDefaultRole role, std::optional<SimSubscriptionId> subscription) override
    {
        using Events = EventFwk::CommonEventSupport;
        const bool voice = role == SimDefaultRole::Voice;
        RecordBroadcast(voice ? Events::COMMON_EVENT_SIM_CARD_DEFAULT_VOICE_SUBSCRIPTION_CHANGED :
            Events::COMMON_EVENT_SIM_CARD_DEFAULT_SMS_SUBSCRIPTION_CHANGED,
            voice ? "defaultVoiceSimIdChanged" : "defaultSmsSimIdChanged",
            subscription ? subscription->simLegacySimId_ : 0);
        return simPlatform_.simPublish_;
    }

private:
    /** @brief Records the platform boundary's configured event action, payload and SIM identity. */
    void RecordBroadcast(const std::string &action, const std::string &payload, int32_t simId)
    {
        simPlatform_.Record("broadcast:" + action + ":" + payload + ":" + std::to_string(simId));
    }

    DefaultRoleTestPlatform &simPlatform_;
};

/** @brief Records the production Account adapter's Provider inputs. */
class RecordingImsProviderPort final : public SimAccountMetadataProviderPort {
public:
    /** @brief The external model exposes independent metadata columns. */
    bool HasIndependentMetadataFields() const override { return true; }

    /** @brief Rejects writes in the read-only scenario. @see SimAccountMetadataProviderPort::UpdateAccountField */
    SimAccountMetadataOutcome UpdateAccountField(const SimAccountMetadataOperation &, std::string_view,
        std::string_view, const std::string &, std::string_view, const SimAccountMetadataValue &) override
    {
        ADD_FAILURE() << "IMS query attempted a Provider write";
        return {-1, true, SimEffectKnowledge::NotSent};
    }

    /** @brief Supplies no mutation evidence because the scenario admits only reads. */
    std::optional<SimAccountMetadataEvidence> ReadMetadataEvidence(const SimAccountMetadataOperation &) override
    {
        return std::nullopt;
    }

    /**
     * @brief Records the metadata Provider read and supplies the host-controlled response.
     * @param[in] uri SIM database URI from the adapter.
     * @param[in] predicateColumn ICCID selector from the adapter.
     * @param[in] iccid Predicate value provided by the Account owner.
     * @param[in] field IMS preference column from the adapter.
     * @return Configured external response.
     */
    SimImsPreferenceRead QueryAccountField(std::string_view uri, std::string_view predicateColumn,
        const std::string &iccid, std::string_view field) override
    {
        EXPECT_EQ(uri, "datashare:///com.ohos.simability/sim/sim_info");
        EXPECT_EQ(predicateColumn, "icc_id");
        EXPECT_EQ(field, "ims_switch");
        return simRespond_(iccid);
    }

    // Called by the serial CMI caller while the test Host owns the response model.
    std::function<SimImsPreferenceRead(const std::string &)> simRespond_;
};

/** @brief Owns the real SO instance and the platform ports consumed by the replacement scenario. */
class TargetImsReplacementTestHost final : public ImsReplacementTestHost {
public:
    /** @brief Drains and detaches the published instance before destroying the external ports. */
    ~TargetImsReplacementTestHost() override
    {
        if (simModule_ && simManager_) {
            EXPECT_TRUE(Stop());
            EXPECT_TRUE(Release());
        }
    }

    /** @brief Creates one real SO graph and publishes its concrete Manager as an interface owner. */
    void Start() override
    {
        ASSERT_TRUE(PrepareWithoutPublication());
        ASSERT_TRUE(PublishPrepared());
    }

    /** @brief Builds one real Target SO graph without exposing its Manager to either consumer. */
    bool PrepareWithoutPublication() override
    {
        if (simModule_ || simManager_) {
            ADD_FAILURE() << "A prepared or published Target generation already exists";
            return false;
        }
        OpenModule();
        if (!simModule_) {
            return false;
        }
        auto concrete = std::make_shared<TargetImsManager>(simModule_, TargetImsManager::PrimaryIngress::SYSTEM_CMI);
        simManager_ = concrete;
        EXPECT_EQ(simManager_.get(), static_cast<ISimManager *>(concrete.get()));
        EXPECT_FALSE(simManager_.owner_before(concrete));
        EXPECT_FALSE(concrete.owner_before(simManager_));
        simCore_ = std::make_unique<CoreServiceSim>();
        return true;
    }

    /** @brief Publishes the prepared graph through the common Host lifecycle contract. */
    bool PublishPrepared() override
    {
        if (!simManager_ || !simCore_) {
            return false;
        }
        auto manualIngress = std::make_shared<TargetImsManager>(simModule_, TargetImsManager::PrimaryIngress::MANUAL_CORE);
        if (!simLifecycle_.Publish(simManager_, nullptr, simCore_.get(), manualIngress)) {
            return false;
        }
        ++simGeneration_;
        const std::weak_ptr<SimServiceModule> module = simModule_;
        simModule_.reset();
        simModule_ = module.lock();
        if (!simModule_) {
            return false;
        }
        EXPECT_DEATH(CoreManagerInner::GetInstance().GetSimId(1), "Unmigrated ISimManager method: GetSimId");
        return true;
    }

    /** @see ImsReplacementTestHost::SetPrimaryThroughCore */
    int32_t SetPrimaryThroughCore(int32_t slot) override
    {
        using namespace OHOS::Security::AccessToken;
        testing::StrictMock<PrimarySlotHost::ExternalIdentity> identity;
        PrimarySlotHost::IdentityScope identityScope(identity);
        EXPECT_CALL(identity, TokenType(101)).Times(2).WillRepeatedly(testing::Return(TOKEN_NATIVE));
        EXPECT_CALL(identity, Verify(101, Permission::SET_TELEPHONY_STATE))
            .WillOnce(testing::Return(PERMISSION_GRANTED));
        EXPECT_CALL(identity, WriteParameter(DefaultRoleTestPlatform::PREFERENCE_PARAMETER, "true"))
            .Times(testing::AtMost(1)).WillRepeatedly([this](const auto &key, const auto &value) {
                return RolePlatform().WritePrimaryParameter(key, value);
            });
        if (!simPrimaryWait_ || slot != 1) {
            return simCore_->SetPrimarySlotId(slot);
        }
        // The wait port publishes the request after its Radio registration. Join before releasing the Core caller.
        auto caller = std::async(std::launch::async, [this, slot] { return simCore_->SetPrimarySlotId(slot); });
        simPreviousPrimaryWaiter_ = simPrimaryWait_->AwaitEntry(simPreviousPrimaryWaiter_);
        if (simPreviousPrimaryWaiter_) {
            if (RolePlatform().simPrimaryMode_ == PrimaryRadioTestMode::PROTOCOL) {
                CompletePrimaryProtocol();
            } else {
                CompleteDedicatedPrimary();
            }
        } else {
            ADD_FAILURE() << "Missing original Primary waiter";
        }
        return caller.get();
    }

    /** @see ImsReplacementTestHost::ReadPrimaryCardFacts */
    std::pair<bool, bool> ReadPrimaryCardFacts(int32_t slot) override
    {
        bool present = false;
        EXPECT_EQ(simManager_->HasSimCard(slot, present), TELEPHONY_ERR_SUCCESS);
        return {present, simManager_->IsSimActive(slot)};
    }

    /** @see ImsReplacementTestHost::VerifyProtocolRefresh */
    void VerifyProtocolRefresh() override
    {
        ASSERT_EQ(simStatusReplies_.size(), 2u);
        EXPECT_FALSE(simModule_->ReadPhysicalState({0}));
        EXPECT_FALSE(simModule_->ReadPhysicalState({1}));
        simStatusReplies_[0](SimPhysicalIccStatus::Pin, SimPhysicalCardType::Usim);
        EXPECT_EQ(simModule_->ReadPhysicalState({0}), SimPublicCardState::Locked);
        simStatusReplies_[0](SimPhysicalIccStatus::Absent, SimPhysicalCardType::Unknown);
        EXPECT_EQ(simModule_->ReadPhysicalState({0}), SimPublicCardState::Locked);
        EXPECT_TRUE(simModule_->FindBinding({0}));
        simStatusReplies_[1](std::nullopt, SimPhysicalCardType::Unknown);
        EXPECT_FALSE(simModule_->ReadPhysicalState({1}));
        EXPECT_EQ(RolePlatform().simStoredPrimary_, "1");
        EXPECT_EQ(RolePlatform().simStoredData_, "1");
    }

    /** @see ImsReplacementTestHost::LosePrimaryCardBinding */
    bool LosePrimaryCardBinding() override
    {
        const auto binding = simModule_->FindBinding({1});
        return binding && simModule_->ObserveCardApplication({{1}, "USIM"}, 2) && !simModule_->FindBinding({1});
    }

    /** @see ImsReplacementTestHost::TryDrainPrimaryConsumer */
    bool TryDrainPrimaryConsumer() override
    {
        const bool consumerDrained = simLifecycle_.CloseAndWait(std::chrono::milliseconds::zero());
        EXPECT_FALSE(simModule_->StopAcceptingAndDrain());
        EXPECT_EQ(simRadio_->simPending_, 1u);
        return consumerDrained;
    }

    /** @see ImsReplacementTestHost::SetPrimaryOnClosedCore */
    int32_t SetPrimaryOnClosedCore() override
    {
        return simCore_->SetPrimarySlotId(1);
    }

    /** @see ImsReplacementTestHost::PreviousPrimaryReplyRejected */
    bool PreviousPrimaryReplyRejected() override
    {
        if (!simPreviousPrimaryReply_) {
            return false;
        }
        EXPECT_EQ(simRadio_->simPending_, 1u);
        const auto &[current, token] = simRadio_->simRequests_.back();
        EXPECT_NE(current.simStep_.simRequest_.simEpoch_,
            simPreviousPrimaryReply_->simResult_.simStep_.simRequest_.simEpoch_);
        EXPECT_EQ(token, simPreviousPrimaryReply_->simTransportToken_);
        return !simModule_->AcceptRadioDeviceResult(*simPreviousPrimaryReply_);
    }

    /** @see ImsReplacementTestHost::SetAutomaticPrimary */
    int32_t SetAutomaticPrimary(int32_t slot) override
    {
        return InvokeDefaultRole([slot](auto &cmi) { return cmi.SetPrimarySlotId(slot, /* isUserSet = */ false); });
    }

    /** @see ImsReplacementTestHost::ExpectManualPrimaryPriority */
    void ExpectManualPrimaryPriority(ManualPrimaryScenario scenario) override
    {
        if (scenario == ManualPrimaryScenario::REPLACE_BINDING) {
            simEf_->simResource_ = {"independent-uicc"};
        }
        ASSERT_NO_FATAL_FAILURE(StartPrimary(PrimaryRadioTestMode::PROTOCOL));
        ASSERT_EQ(SetAutomaticPrimary(0), TELEPHONY_ERR_SUCCESS);
        if (scenario == ManualPrimaryScenario::REPLACE_BEFORE_ADMISSION) {
            auto &platform = RolePlatform();
            platform.simAfterPrimaryPreferenceWrite_ = [this] { EXPECT_TRUE(ReplaceFirstCard()); };
            EXPECT_EQ(SetPrimaryThroughCore(0), TELEPHONY_ERR_SUCCESS);
            platform.simAfterPrimaryPreferenceWrite_ = {};
            EXPECT_EQ(platform.simStoredPrimaryIccid_,
                "FFEFA0214D486E1662DAC1D09C5A6F50542A1F96B0F9ECC528E6EC3CCBF3A8C7");
            EXPECT_TRUE(simRadio_->simRequests_.empty());
            EXPECT_TRUE(Stop());
            EXPECT_TRUE(Release());
            return;
        }
        if (scenario == ManualPrimaryScenario::BEFORE_SEND) {
            simHoldStatus_ = false;
            ExpectManualWinsBeforeAutomaticSend();
            EXPECT_TRUE(Stop());
            EXPECT_TRUE(Release());
            return;
        }
        auto &platform = RolePlatform();
        const auto originalManualIccid = platform.simStoredPrimaryIccid_;
        ASSERT_FALSE(originalManualIccid.empty());
        platform.TakeEffects();

        simHoldStatus_ = scenario == ManualPrimaryScenario::KEEP_BINDING ||
            scenario == ManualPrimaryScenario::DEDICATED_FAILURE;
        const bool timeout = scenario == ManualPrimaryScenario::TIMEOUT;
        const bool replaced = scenario == ManualPrimaryScenario::REPLACE_BINDING;
        const bool dedicatedFailure = scenario == ManualPrimaryScenario::DEDICATED_FAILURE;
        const bool dedicated = scenario == ManualPrimaryScenario::DEDICATED_SUCCESS || dedicatedFailure;
        if (timeout) {
            simPrimaryWait_->simWatchdog_ = std::chrono::seconds(80);
        }
        if (dedicated) {
            // The same modem supports B throughout. Only a user-set request selects it.
            simRadio_->simDedicatedPrimary_ = true;
            simPrimaryWait_->simNextBudget_ = LEGACY_DEDICATED_PRIMARY_WAIT_MS;
        }
        // Two independent consumer threads; the wait-port handshake transfers the initial CHECK observations.
        auto automatic = std::async(std::launch::async, [this] { return SetAutomaticPrimary(1); });
        const auto automaticWaiter = simPrimaryWait_->AwaitEntry();
        ASSERT_TRUE(automaticWaiter.has_value());
        EXPECT_EQ(simRadio_->simRequests_.size(), 2u);
        std::promise<void> manualPreference;
        auto preferenceWritten = manualPreference.get_future();
        platform.simAfterPrimaryPreferenceWrite_ = [&manualPreference] { manualPreference.set_value(); };
        const auto started = std::chrono::steady_clock::now();
        auto manual = std::async(std::launch::async, [this] { return SetPrimaryThroughCore(0); });
        EXPECT_EQ(preferenceWritten.wait_for(std::chrono::seconds(2)), std::future_status::ready);
        EXPECT_EQ(manual.wait_for(std::chrono::milliseconds(100)), std::future_status::timeout);
        EXPECT_EQ(simRadio_->simRequests_.size(), 2u) << "Only the original automatic CHECK can reach Radio";

        if (scenario == ManualPrimaryScenario::REMOVE_BINDING) {
            EXPECT_TRUE(simModule_->ObserveCardApplication({{0}, "USIM"}, 2).has_value());
            EXPECT_FALSE(simModule_->FindBinding({0}).has_value());
        }
        if (timeout) {
            EXPECT_EQ(manual.wait_for(std::chrono::seconds(65)), std::future_status::ready);
            EXPECT_GE(std::chrono::steady_clock::now() - started, std::chrono::seconds(60));
            EXPECT_EQ(simRadio_->simPending_, 2u);
            EXPECT_EQ(simRadio_->simRequests_.size(), 2u);
        }
        if (replaced) {
            EXPECT_TRUE(ReplaceFirstCard());
            EXPECT_EQ(ReadPrimaryCardFacts(0), std::make_pair(true, true));
        }
        if (dedicated) {
            // After C1 the modem reports slot one as primary and supports a dedicated switch back.
            simRadio_->simPrimaryModemSlot_ = {1};
            platform.simRejectPrimaryRadio_ = dedicatedFailure;
        }
        const auto rejectedSchedules = simScheduler_->Audit().simRejected_;
        const bool automaticFailure = scenario == ManualPrimaryScenario::AUTOMATIC_FAILURE;
        const bool stopping = scenario == ManualPrimaryScenario::STOP_WHILE_WAITING;
        CompletePrimaryProtocol(automaticFailure, stopping ? std::function<void()> {[&] {
            EXPECT_FALSE(simLifecycle_.CloseAndWait(std::chrono::milliseconds::zero()));
            EXPECT_FALSE(simModule_->StopAcceptingAndDrain());
            EXPECT_EQ(manual.wait_for(std::chrono::seconds(2)), std::future_status::ready);
        }} : std::function<void()> {});
        EXPECT_EQ(automatic.get(), automaticFailure ? TELEPHONY_ERR_LOCAL_PTR_NULL : TELEPHONY_ERR_SUCCESS);
        if (dedicated && simPrimaryWait_->AwaitEntry(automaticWaiter)) {
            EXPECT_EQ(simRadio_->simRequests_.size(), 7u);
            const auto &command = simRadio_->simRequests_.back();
            EXPECT_FALSE(command.first.simStep_.simRequest_ == simRadio_->simRequests_.front().first.simStep_.simRequest_);
            for (size_t i = 0; i < 6; ++i) {
                EXPECT_NE(command.second, simRadio_->simRequests_[i].second);
            }
            EXPECT_EQ(manual.wait_for(std::chrono::seconds(0)), std::future_status::timeout);
            EXPECT_EQ(platform.simStoredPrimary_, "1");
            EXPECT_EQ(platform.simStoredData_, "1");
            CompleteDedicatedPrimary(0);
        }
        const auto manualResult = manual.get();
        platform.simAfterPrimaryPreferenceWrite_ = {};
        if (scenario == ManualPrimaryScenario::REMOVE_BINDING || stopping || timeout || replaced || dedicatedFailure) {
            const auto failure = replaced ? TELEPHONY_ERR_FAIL :
                (stopping || timeout || dedicatedFailure) ? TELEPHONY_ERR_LOCAL_PTR_NULL : TELEPHONY_ERR_NO_SIM_CARD;
            EXPECT_EQ(manualResult, failure);
            EXPECT_EQ(platform.simStoredPrimary_, "1");
            EXPECT_EQ(platform.simStoredData_, "1");
            EXPECT_NE(platform.simStoredPrimaryIccid_, originalManualIccid);
        } else {
            EXPECT_EQ(manualResult, TELEPHONY_ERR_SUCCESS);
            EXPECT_EQ(platform.simStoredPrimary_, "0");
            EXPECT_EQ(platform.simStoredData_, "0");
            EXPECT_EQ(platform.simStoredPrimaryIccid_, originalManualIccid);
        }
        // Role/parameter effects and fake transport logs are safe to read after both callers joined.
        ASSERT_EQ(simRadio_->simRequests_.size(), dedicated ? 7u : 6u);
        EXPECT_EQ(simRadio_->simPending_, 0u);
        if (automaticFailure) {
            EXPECT_EQ(simScheduler_->Audit().simRejected_, rejectedSchedules) << "No old retry may be scheduled";
        }
        const auto &[old, token] = simRadio_->simRequests_[5];
        EXPECT_FALSE(simModule_->AcceptRadioDeviceResult({token,
            {old.simStep_, old.simTarget_, old.simExpectedBinding_, old.simProtocolSession_, old.simPhase_, false,
            SimEffectKnowledge::ConfirmedApplied, TELEPHONY_ERR_SUCCESS},
            true, true, false, static_cast<int32_t>(token)}));
        const bool committed = manualResult == TELEPHONY_ERR_SUCCESS;
        EXPECT_EQ(platform.simStoredPrimary_, committed ? "0" : "1");
        EXPECT_EQ(platform.simStoredData_, committed ? "0" : "1");
        EXPECT_EQ(platform.simStoredPrimaryIccid_, committed ? originalManualIccid :
            "AB2FA72FFEABDAB4E56CB9230C9A119AB236ECE269144D4E335A36E2D26558F2");
        const auto effects = platform.TakeEffects();
        EXPECT_EQ(std::count(effects.begin(), effects.end(), "ACCOUNT_NOTIFY"),
            (scenario == ManualPrimaryScenario::KEEP_BINDING || scenario == ManualPrimaryScenario::DEDICATED_SUCCESS) ? 2 : 1);
        EXPECT_EQ(std::count(effects.begin(), effects.end(),
            "parameter:" + std::string(DefaultRoleTestPlatform::PREFERENCE_PARAMETER) + "=true"), 1);
        if (dedicated) {
            const auto send = std::find(effects.begin(), effects.end(), "radio:0");
            ASSERT_NE(send, effects.end());
            EXPECT_EQ(std::count(effects.begin(), send, "phase:1:0"), 1);
            EXPECT_EQ(std::count(effects.begin(), send, "ACCOUNT_NOTIFY"), 1);
            const std::vector<std::string> success {
                "radio:0", "reply:1", "parameter:persist.telephony.MainSlotId=0",
                "parameter:persist.telephony.MainCard.Iccid=" + originalManualIccid, "main:0:2",
                "parameter:persist.telephony.MainCellularDataSlotId=0",
                "broadcast:usual.event.SIM.DEFAULT_DATA_SUBSCRIPTION_CHANGED:defaultCellularDataSimIdChanged:2",
                "SET_DEFAULT_CELLULAR_DATA", "phase:1:1", "ACCOUNT_NOTIFY"};
            const std::vector<std::string> failure {"radio:0", "reply:0", "phase:1:1"};
            EXPECT_EQ(std::vector<std::string>(send, effects.end()), dedicatedFailure ? failure : success);
        }
        if (dedicatedFailure) {
            ASSERT_EQ(simStatusReplies_.size(), 2u);
            simStatusReplies_[0](SimPhysicalIccStatus::Absent, SimPhysicalCardType::Unknown);
            EXPECT_EQ(simModule_->ReadPhysicalState({0}), SimPublicCardState::Absent);
            EXPECT_FALSE(simModule_->FindBinding({0}));
            EXPECT_TRUE(simModule_->FindBinding({1}));
            EXPECT_TRUE(simModule_->ObserveCardApplication({{0}, "USIM"}, 2));
            EXPECT_FALSE(simModule_->ReadPhysicalState({0}));
            simStatusReplies_[1](std::nullopt, SimPhysicalCardType::Unknown);
        }
        if (scenario == ManualPrimaryScenario::KEEP_BINDING) {
            ASSERT_EQ(simStatusReplies_.size(), 2u);
            EXPECT_TRUE(simModule_->ObserveCardApplication({{0}, "USIM"}, 2));
            simStatusReplies_[0](SimPhysicalIccStatus::Ready, SimPhysicalCardType::Usim);
            EXPECT_FALSE(simModule_->ReadPhysicalState({0}));
            EXPECT_FALSE(simModule_->StopAcceptingAndDrain());
            simStatusReplies_[1](std::nullopt, SimPhysicalCardType::Unknown);
        }
        if (timeout || replaced) {
            EXPECT_EQ(SetPrimaryThroughCore(0), TELEPHONY_ERR_SUCCESS);
            EXPECT_EQ(platform.simStoredPrimary_, "0");
            EXPECT_EQ(platform.simStoredData_, "0");
            EXPECT_EQ(platform.simStoredPrimaryIccid_, replaced ? "FFEFA0214D486E1662DAC1D09C5A6F50542A1F96B0F9ECC528E6EC3CCBF3A8C7" : originalManualIccid);
            EXPECT_EQ(simRadio_->simRequests_.size(), 6u);
        }
        EXPECT_TRUE(Stop());
        EXPECT_TRUE(Release());
    }

    /** @see ImsReplacementTestHost::ReadPrimarySlot */
    int32_t ReadPrimarySlot() override
    {
        const auto primary = simModule_->ReadAssignment().simLastPrimary_;
        EXPECT_TRUE(primary || RolePlatform().simPrimaryCards_ == PrimaryCardsTestMode::SLOT_ONE_PRESENT);
        return primary.value_or(SimSlotId {0}).simLegacySlotId_;
    }

    /** @brief Runs the SO drain and retains the Manager for the subsequent closed-entry probe. */
    bool Stop() override
    {
        std::lock_guard<std::mutex> lock(simStopMutex_);
        if (!simModule_ || !simLifecycle_.Published()) {
            return false;
        }
        if (!simLifecycle_.CloseAndWait(std::chrono::seconds(15))) {
            return false;
        }
        simDrained_ = simModule_->StopAcceptingAndDrain();
        if (simRolePlatform_) {
            EXPECT_EQ(simRadio_->simPending_, 0u);
            if (!RolePlatform().simPrimaryMode_.has_value()) {
                EXPECT_TRUE(simRadio_->simRequests_.empty());
            }
            EXPECT_EQ(simEf_->simCommands_.size(), simReplacementDiscovered_ ? 2u : 0u);
            EXPECT_EQ(simAccounts_->simWrites_.size(), simReplacementDiscovered_ ? 1u : 0u);
        }
        return simDrained_;
    }

    /** @brief Revokes the exact CMI/Core generation and releases Manager/module/port references. */
    bool Release() override
    {
        if (!simModule_ && !simManager_) {
            return true;
        }
        if (!simDrained_ || !simLifecycle_.Revoke()) {
            return false;
        }
        simPreviousManager_ = simManager_;
        const std::weak_ptr<SimServiceModule> module = simModule_;
        simManager_.reset();
        simModule_.reset();
        simCore_.reset();
        const bool released = simPreviousManager_.expired() && module.expired();
        EXPECT_TRUE(released);
        simDrained_ = false;
        return released;
    }

    /** @brief Verifies absence of external mutations and notifications. */
    void ExpectReadOnly() override
    {
        EXPECT_TRUE(simParameters_->simWrites_.empty());
        EXPECT_TRUE(simRadio_->simRequests_.empty());
        EXPECT_TRUE(simOutput_->simEvents_.empty());
        EXPECT_TRUE(simCompletion_->simResults_.empty());
        EXPECT_TRUE(simAccounts_->simWrites_.empty());
        EXPECT_EQ(simHost_->simNotifications_, 0u);
    }

    /** @brief Selects the approved Target no-current-Binding result. */
    bool UsesTargetBindingPolicy() const override { return true; }
    /** @brief Reports the active Target Manager control block without retaining it. */
    std::weak_ptr<ISimManager> ManagerLifetime() const override { return simManager_; }
    /** @brief Returns this Host's monotonic Target module generation. */
    uint64_t InstanceGeneration() const override { return simGeneration_; }
    /** @brief Verifies the prior Target Manager and its module graph no longer exist. */
    bool PreviousInstanceExpired() const override { return simPreviousManager_.expired(); }
    /** @brief Confirms that shared Host radio and scheduler ports are owned independently of the module. */
    bool SharedExternalResourceAlive() const override { return simRadio_ != nullptr && simScheduler_ != nullptr; }
    /** @brief Returns the stable Host-owned Target radio port identity. */
    uintptr_t SharedExternalResourceIdentity() const override
    {
        return reinterpret_cast<uintptr_t>(simRadio_.get());
    }
    /** @brief Rejects stale release using the previous CMI publication generation. */
    bool PreviousGenerationCannotRevoke() const override
    {
        return simLifecycle_.PreviousPublicationCannotRevoke(simManager_);
    }
    /** @brief Exposes the CMI close milestone while the SO graph remains retained. */
    bool WaitForAdmissionClosed(std::chrono::milliseconds timeout) override
    {
        return simLifecycle_.WaitForClose(timeout);
    }
    /** @brief Reports the common Host-only consumer readiness state. */
    bool ConsumerReady() const override { return simLifecycle_.Ready(); }

    /** @brief Opens one real EF request so Stop reports DeviceEffectsUnresolved until its original evidence arrives. */
    bool BeginOutstandingDrainRequest() override
    {
        if (!simModule_ || simPreviousEfTicket_) {
            return false;
        }
        const auto session = simModule_->ObserveCardApplication({{0}, "USIM"}, 1);
        if (!session || !simModule_->LoadIccid(*session) || simEf_->simCommands_.size() != 1u) {
            return false;
        }
        const auto metadata = simEf_->simCommands_.front().simTicket_;
        EXPECT_EQ(simEf_->simPending_, 1u);
        --simEf_->simPending_;
        if (!simModule_->AcceptIccidIoEvidence(
            {metadata, SimEffectKnowledge::ConfirmedApplied, true, true, true, false, ICCID_METADATA}) ||
            simEf_->simCommands_.size() != 2u) {
            return false;
        }
        simPreviousEfTicket_ = simEf_->simCommands_.back().simTicket_;
        return true;
    }

    /** @brief Completes both original ICCID transport steps and resolves the module drain barrier. */
    bool CompleteOutstandingDrainRequest() override
    {
        if (!simModule_ || !simPreviousEfTicket_ || simEf_->simCommands_.empty()) {
            return false;
        }
        const auto second = simEf_->simCommands_.back().simTicket_;
        EXPECT_EQ(simEf_->simPending_, 1u);
        --simEf_->simPending_;
        return simModule_->AcceptIccidIoEvidence(
            {second, SimEffectKnowledge::ConfirmedApplied, true, true, true, false, CARD_A.simBytes_});
    }

    /** @brief Delivers a ticket from the released instance to the current SO graph. */
    bool PreviousEvidenceRejectedByCurrent() override
    {
        if (!simModule_ || !simPreviousEfTicket_) {
            return false;
        }
        return !simModule_->AcceptIccidIoEvidence({*simPreviousEfTicket_,
            SimEffectKnowledge::ConfirmedApplied, true, true, true, false, ICCID_METADATA});
    }

    /** @brief Runs one real SO factory attempt with a missing required Host parameter port. */
    bool ProbeStartupFailure() override
    {
        SimCoreModulePorts ports;
        ports.simPrimaryResources_ = {{"primary-shared"}};
        ports.simAccountStore_ = simAccounts_;
        ports.simOutput_ = simOutput_;
        ports.simCompletion_ = simCompletion_;
        ports.simRadio_ = simRadio_;
        ports.simScheduler_ = simScheduler_;
        ports.simOwnerDispatch_ = simScheduler_;
        ports.simInitialEvidence_ = MakeTwoCardTestInitialEvidence;
        ports.simPrimaryHost_ = simHost_;
        ports.simEfIo_ = simEf_;
        const std::vector<SimConfirmedSlotAccount> accounts {
            {{{1}, "USIM"}, 1, Account({41}, CARD_B.simDecimal_), Stored({41})}};
        auto created = CreateSimServiceModule(std::move(ports), {nullptr, nullptr},
            {MakeTwoCardTestSlots(), {2, 2, 2, 2, 2}, accounts, nullptr});
        if (!std::holds_alternative<SimModuleInitFailure>(created)) {
            return false;
        }
        const auto &failure = std::get<SimModuleInitFailure>(created);
        return failure.simStage_ == SimModuleInitFailure::Stage::BindHostPorts &&
            !ConsumerReady();
    }

private:
    /** @brief Replaces slot zero through session retirement and both real ICCID EF steps.
     * @return True when the new identity was discovered and bound.
     */
    bool ReplaceFirstCard()
    {
        const auto session = simModule_->ObserveCardApplication({{0}, "USIM"}, 2);
        if (!session || simModule_->FindBinding({0}) || !simModule_->LoadIccid(*session)) {
            return false;
        }
        for (const std::string &bytes : {std::string(ICCID_METADATA), std::string("980000000000000000F2")}) {
            if (simEf_->simPending_ != 1u) {
                return false;
            }
            --simEf_->simPending_;
            if (!simModule_->AcceptIccidIoEvidence({simEf_->simCommands_.back().simTicket_,
                SimEffectKnowledge::ConfirmedApplied, true, true, true, false, bytes})) {
                return false;
            }
        }
        simReplacementDiscovered_ = simModule_->FindBinding({0}).has_value();
        return simReplacementDiscovered_;
    }

    std::vector<SimStatusReply> simStatusReplies_;
    bool simHoldStatus_ {true};
    bool simReplacementDiscovered_ {false};

    /** @brief Delivers device-end evidence for the original dedicated switch and checks duplicate rejection.
     * @param[in] slot Expected physical destination.
     */
    void CompleteDedicatedPrimary(int32_t slot = 1)
    {
        ASSERT_EQ(simRadio_->simPending_, 1u);
        const auto [request, token] = simRadio_->simRequests_.back();
        EXPECT_EQ(request.simMode_, SimPrimarySwitchMode::WithoutModemRestart);
        EXPECT_EQ(request.simTarget_.simLegacySlotId_, slot);
        RolePlatform().Record("radio:" + std::to_string(request.simTarget_.simLegacySlotId_));
        if (RolePlatform().simBeforePrimaryRadioReply_) {
            RolePlatform().simBeforePrimaryRadioReply_();
        }
        const bool success = !RolePlatform().simRejectPrimaryRadio_;
        RolePlatform().Record("reply:" + std::to_string(success));
        const SimRadioDeviceResult reply {token, {request.simStep_, request.simTarget_, request.simExpectedBinding_,
            request.simProtocolSession_, request.simPhase_, false, success ? SimEffectKnowledge::ConfirmedApplied :
                SimEffectKnowledge::ConfirmedNotApplied,
            success ? TELEPHONY_ERR_SUCCESS : TELEPHONY_ERR_LOCAL_PTR_NULL},
            true, true, false, static_cast<int32_t>(token)};
        --simRadio_->simPending_;
        ASSERT_TRUE(simModule_->AcceptRadioDeviceResult(reply));
        EXPECT_FALSE(simModule_->AcceptRadioDeviceResult(reply));
        simPreviousPrimaryReply_ = reply;
    }

    /**
     * @brief Holds automatic work before its send permit and shows that manual priority creates no stray Radio command.
     */
    void ExpectManualWinsBeforeAutomaticSend()
    {
        std::promise<void> permitEntered;
        auto entered = permitEntered.get_future();
        std::promise<void> allowPermit;
        auto release = allowPermit.get_future();
        // Futures are joined before removing either external callback or its borrowed promises.
        bool firstPermit = true; // Only the original automatic caller can reach this hook.
        simRadio_->simBeforePrimaryPermit_ = [&] {
            if (std::exchange(firstPermit, false)) {
                permitEntered.set_value();
                release.wait();
            }
        };
        auto automatic = std::async(std::launch::async, [this] { return SetAutomaticPrimary(1); });
        EXPECT_EQ(entered.wait_for(std::chrono::seconds(2)), std::future_status::ready);
        std::promise<void> manualPreference;
        auto written = manualPreference.get_future();
        RolePlatform().simAfterPrimaryPreferenceWrite_ = [&] { manualPreference.set_value(); };
        auto manual = std::async(std::launch::async, [this] { return SetPrimaryThroughCore(0); });
        EXPECT_EQ(written.wait_for(std::chrono::seconds(2)), std::future_status::ready);
        EXPECT_EQ(manual.wait_for(std::chrono::milliseconds(100)), std::future_status::timeout);
        allowPermit.set_value();
        EXPECT_NE(automatic.get(), TELEPHONY_ERR_SUCCESS);
        EXPECT_EQ(manual.get(), TELEPHONY_ERR_SUCCESS);
        simRadio_->simBeforePrimaryPermit_ = {};
        RolePlatform().simAfterPrimaryPreferenceWrite_ = {};
        EXPECT_TRUE(simRadio_->simRequests_.empty());
        EXPECT_EQ(RolePlatform().simStoredPrimary_, "0");
        EXPECT_EQ(RolePlatform().simStoredData_, "0");
    }

    /**
     * @brief Delivers two original member replies per round; UPDATE follows the notify path.
     * @param[in] failUpdate Whether the device rejects the first UPDATE member.
     * @param[in] beforeComplete Optional synchronous test check before returning terminal device evidence.
     */
    void CompletePrimaryProtocol(bool failUpdate = false, const std::function<void()> &beforeComplete = {})
    {
        const auto firstCommand = simRadio_->simRequests_.size() - simRadio_->simPending_;
        for (uint32_t phase : {1u, 2u, 4u}) {
            const auto begin = firstCommand + (phase == 1 ? 0u : phase == 2 ? 2u : 4u);
            ASSERT_EQ(simRadio_->simRequests_.size(), begin + 2);
            for (size_t i = begin; i < begin + 2; ++i) {
                const auto &request = simRadio_->simRequests_[i].first;
                ASSERT_EQ(request.simPhase_, phase);
                ASSERT_TRUE(request.simPayload_);
                const auto &payload = *request.simPayload_;
                RolePlatform().RecordProtocolCommand(phase, request.simTarget_.simLegacySlotId_,
                    payload.simCapability_.simModemId_, payload.simCapability_.simTechnology_,
                    payload.simStatus_ == SimRadioProtocolStatus::Success);
            }
            if (phase == 4 && beforeComplete) {
                beforeComplete();
            }
            ASSERT_NO_FATAL_FAILURE(ReplyToProtocolMember(begin, failUpdate && phase == 2));
            ASSERT_NO_FATAL_FAILURE(ReplyToProtocolMember(begin + 1));
        }
    }

    /**
     * @brief Settles one captured Radio ticket and checks that a duplicate cannot settle it again.
     * @param[in] index Position of the ticket owned by the test's device boundary.
     * @param[in] rejected Whether this member reports a conclusive failure.
     */
    void ReplyToProtocolMember(size_t index, bool rejected = false)
    {
        const auto [request, token] = simRadio_->simRequests_[index];
        RolePlatform().Record("protocol_reply:" + std::to_string(request.simPhase_) + ":" +
            std::to_string(request.simTarget_.simLegacySlotId_));
        const SimRadioDeviceResult reply {token, {request.simStep_, request.simTarget_, request.simExpectedBinding_,
            request.simProtocolSession_, request.simPhase_, request.simPhase_ == 2,
            rejected ? SimEffectKnowledge::ConfirmedNotApplied : SimEffectKnowledge::ConfirmedApplied,
            rejected ? TELEPHONY_ERR_LOCAL_PTR_NULL : TELEPHONY_ERR_SUCCESS},
            true, true, false, static_cast<int32_t>(token)};
        --simRadio_->simPending_;
        ASSERT_TRUE(simModule_->AcceptRadioDeviceResult(reply));
        EXPECT_FALSE(simModule_->AcceptRadioDeviceResult(reply));
    }

    /** @brief Supplies the same confirmed bound account as the Legacy fixture to the public factory. */
    void OpenModule()
    {
        Dl_info loaded {};
        ASSERT_NE(dladdr(reinterpret_cast<const void *>(&CreateSimServiceModule), &loaded), 0);
        ASSERT_NE(loaded.dli_fname, nullptr);
        EXPECT_NE(std::string_view(loaded.dli_fname).find("libtel_sim_service_host.so"), std::string_view::npos);
        simEf_->simCommands_.clear();
        simEf_->simPending_ = 0u;
        SimCoreModulePorts ports;
        ports.simPrimaryResources_ = {{"primary-shared"}};
        ports.simAccountStore_ = simAccounts_;
        ports.simOutput_ = simOutput_;
        ports.simCompletion_ = simCompletion_;
        ports.simRadio_ = simRadio_;
        ports.simScheduler_ = simScheduler_;
        ports.simOwnerDispatch_ = simScheduler_;
        ports.simInitialEvidence_ = [](const SimResourceKey &key, SimRuntimeEpoch epoch) {
            return key.simVerifiedPhysicalDomain_ == "independent-uicc" ?
                std::make_optional(SimInitialRecoveryEvidence {epoch, true, true}) : MakeTwoCardTestInitialEvidence(key, epoch);
        };
        ports.simPrimaryHost_ = simHost_;
        ports.simEfIo_ = simEf_;
        // The synchronous Provider closure borrows this Host only while the graph is alive.
        simProvider_->simRespond_ = [this](const std::string &iccid) {
            using Mode = SimGuard::ImsReadMode;
            const auto [mode, value] = AcceptProviderRead(iccid);
            switch (mode) {
                case Mode::Row:
                    return SimImsPreferenceRead {SimImsPreferenceReadStatus::Value, value};
                case Mode::NoRow:
                    return SimImsPreferenceRead {SimImsPreferenceReadStatus::NoRow, -1};
                case Mode::Failure:
                    return SimImsPreferenceRead {SimImsPreferenceReadStatus::Failed, -1};
            }
            return SimImsPreferenceRead {};
        };
        std::vector<SimConfirmedSlotAccount> accounts {
            {{{1}, "USIM"}, 1, Account({41}, CARD_B.simDecimal_), Stored({41})}};
        SimServiceAssignmentPorts assignmentPorts {simParameters_, nullptr};
        if (simRolePlatform_) {
            PrepareRolePorts(ports, assignmentPorts, accounts);
        }
        auto slots = MakeTwoCardTestSlots();
        slots.push_back({{2}, SimEndpointKind::Virtual, std::nullopt, std::nullopt,
            SimVisibilityClass::CallerCapabilityRequired, true});
        auto created = CreateSimServiceModule(std::move(ports), std::move(assignmentPorts),
            {std::move(slots), {3, 2, 2, 2, 2}, accounts, simProvider_});
        ASSERT_TRUE(std::holds_alternative<SimServiceModuleHandle>(created));
        simModule_ = std::get<SimServiceModuleHandle>(std::move(created));
        ASSERT_NE(simModule_, nullptr);
        const auto second = simModule_->FindBinding({1});
        if (simRolePlatform_ && RolePlatform().simStartWithoutAccounts_) {
            for (int slot : {0, 1, 2}) {
                EXPECT_FALSE(simModule_->FindBinding({slot}));
            }
            return;
        }
        ASSERT_TRUE(second);
        if (simRolePlatform_ && RolePlatform().simPrimaryCards_ != PrimaryCardsTestMode::SLOT_ONE_PRESENT) {
            const auto first = simModule_->FindBinding({0});
            ASSERT_TRUE(first);
            EXPECT_EQ(first->simSubscription_.simLegacySimId_, DefaultRoleTestPlatform::FIRST_SIM);
            EXPECT_EQ(second->simSubscription_.simLegacySimId_, DefaultRoleTestPlatform::SECOND_SIM);
        } else {
            EXPECT_FALSE(simModule_->FindBinding({0}));
        }
    }

    /**
     * @brief Configures the same confirmed cards and external I/O as the Legacy role scenario.
     * @param[in,out] ports Single factory's graph input ports.
     * @param[in,out] assignmentPorts Replaces the IMS parameter port with the role test's parameter and Provider ports.
     * @param[in,out] accounts Confirmed accounts consumed once during startup.
     */
    void PrepareRolePorts(SimCoreModulePorts &ports, SimServiceAssignmentPorts &assignmentPorts,
        std::vector<SimConfirmedSlotAccount> &accounts)
    {
        auto rolePorts = std::make_shared<DefaultRoleTestPorts>(RolePlatform());
        assignmentPorts = {rolePorts, rolePorts};
        ports.simOutput_ = rolePorts;
        simHost_->simRolePlatform_ = &RolePlatform();
        if (RolePlatform().simPrimaryMode_.has_value()) {
            simRadio_->simPrimaryModemSlot_ = {0};
            simRadio_->simDedicatedPrimary_ = RolePlatform().simPrimaryMode_ == PrimaryRadioTestMode::DEDICATED;
            if (RolePlatform().simPrimaryMode_ != PrimaryRadioTestMode::PARAMETER_ONLY) {
                simPreviousPrimaryWaiter_.reset();
                simPrimaryWait_ = std::make_shared<FakeBlackBoxWaitPort>();
                if (RolePlatform().simPrimaryMode_ == PrimaryRadioTestMode::PROTOCOL) {
                    ports.simGetSimStatus_ = [this](const SimStepRef &origin, SimSlotId slot, SimStatusReply reply) {
                        EXPECT_EQ(simRadio_->simPending_, 0u);
                        // FINISHED also follows pre-send cancellation, which has no transport ticket.
                        EXPECT_NE(origin.simRequest_.simValue_, 0u);
                        if (!simRadio_->simRequests_.empty()) {
                            const auto &last = simRadio_->simRequests_.back().first;
                            EXPECT_TRUE(origin.simRequest_ == last.simStep_.simRequest_);
                        }
                        if (simHoldStatus_) {
                            EXPECT_EQ(slot.simLegacySlotId_, static_cast<int32_t>(simStatusReplies_.size()));
                            simStatusReplies_.push_back(std::move(reply));
                        } else {
                            reply(std::nullopt, SimPhysicalCardType::Unknown);
                        }
                        return true;
                    };
                    simPrimaryWait_->simExpectedWait_ = LEGACY_ORDINARY_PRIMARY_WAIT_MS;
                    simScheduler_->simAllowProtocolDeadline_ = true;
                }
                ports.simPrimaryWait_ = simPrimaryWait_;
            }
        }
        const auto readPreference = [](int32_t persisted) -> std::optional<SimSubscriptionId> {
            return persisted > 0 ? std::make_optional(SimSubscriptionId {persisted}) : std::nullopt;
        };
        ports.simManagerRolePreferences_ = SimManagerRolePreferences {
            readPreference(RolePlatform().simStoredVoice_), readPreference(RolePlatform().simStoredSms_)};
        if (RolePlatform().simStartWithoutAccounts_) {
            accounts.clear();
            return;
        }
        accounts.front().simAccount_.simCurrent_->simLegacyPosition_ = SimSlotId {1};
        accounts.front().simAccount_.simCurrent_->simActive_ =
            RolePlatform().simPrimaryCards_ != PrimaryCardsTestMode::SLOT_ONE_INACTIVE;
        accounts.front().simAccount_.simHistorical_->simLegacyPosition_ = SimSlotId {1};
        if (RolePlatform().simPrimaryCards_ == PrimaryCardsTestMode::SLOT_ONE_PRESENT) {
            return;
        }
        const SimSubscriptionId subscription {DefaultRoleTestPlatform::FIRST_SIM};
        auto first = Account(subscription, CARD_A.simDecimal_);
        first.simCurrent_->simLegacyPosition_ = SimSlotId {0};
        first.simHistorical_->simLegacyPosition_ = SimSlotId {0};
        accounts.push_back({{{0}, "USIM"}, 1, std::move(first), Stored(subscription)});
    }

    const std::shared_ptr<FakeBlackBoxAccountStore> simAccounts_ = std::make_shared<FakeBlackBoxAccountStore>();
    const std::shared_ptr<FakeBlackBoxParameterPort> simParameters_ = std::make_shared<FakeBlackBoxParameterPort>();
    const std::shared_ptr<FakeBlackBoxRadioPlatformPort> simRadio_ = std::make_shared<FakeBlackBoxRadioPlatformPort>();
    const std::shared_ptr<FakeBlackBoxScheduler> simScheduler_ = std::make_shared<FakeBlackBoxScheduler>();
    const std::shared_ptr<FakeBlackBoxEfIoPort> simEf_ = std::make_shared<FakeBlackBoxEfIoPort>();
    const std::shared_ptr<RecordingBlackBoxOutputPort> simOutput_ = std::make_shared<RecordingBlackBoxOutputPort>();
    const std::shared_ptr<RecordingBlackBoxCompletionPort> simCompletion_ =
        std::make_shared<RecordingBlackBoxCompletionPort>();
    const std::shared_ptr<RecordingImsHostPort> simHost_ = std::make_shared<RecordingImsHostPort>();
    const std::shared_ptr<RecordingImsProviderPort> simProvider_ = std::make_shared<RecordingImsProviderPort>();
    std::shared_ptr<FakeBlackBoxWaitPort> simPrimaryWait_;
    std::optional<SimSynchronousWaitRef> simPreviousPrimaryWaiter_;
    SimServiceModuleHandle simModule_;
    std::shared_ptr<ISimManager> simManager_;
    std::unique_ptr<CoreServiceSim> simCore_;
    SimReplacementHostLifecycle simLifecycle_;
    std::weak_ptr<ISimManager> simPreviousManager_;
    std::optional<SimCardCommandTicket> simPreviousEfTicket_;
    std::optional<SimRadioDeviceResult> simPreviousPrimaryReply_;
    bool simDrained_ {false};
    uint64_t simGeneration_ {0};
    std::mutex simStopMutex_;
};
}

/** @brief Constructs the Target SO Host binding selected by this executable. */
std::unique_ptr<ImsReplacementTestHost> MakeImsReplacementTestHost()
{
    return std::make_unique<TargetImsReplacementTestHost>();
}
}
