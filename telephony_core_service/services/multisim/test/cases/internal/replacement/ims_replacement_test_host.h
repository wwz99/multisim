// SPDX-License-Identifier: Apache-2.0
#ifndef OHOS_TELEPHONY_MULTISIM_IMS_REPLACEMENT_TEST_HOST_H
#define OHOS_TELEPHONY_MULTISIM_IMS_REPLACEMENT_TEST_HOST_H

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "i_sim_manager.h"
#include "../../shared/ims_preference_scenario.h"
#include "core_manager_inner_host_lifecycle.h"

namespace OHOS::Telephony::MultiSim::Test {
/** @brief Supplies the platform capability and modem routing for a Primary scenario. */
enum class PrimaryRadioTestMode { PARAMETER_ONLY, DEDICATED, PROTOCOL };
/** @brief Selects the observed physical cards at startup. */
enum class PrimaryCardsTestMode { BOTH_PRESENT, SLOT_ONE_PRESENT, SLOT_ONE_INACTIVE };

/**
 * @brief Controls and records the common external parameter, Provider and publication boundaries.
 *
 * Tests configure responses between calls. The trace mutex also supports a deterministic suspension
 * inside the original platform call while the Host seals entry. Neither setting nor reading a SIM
 * role is performed by this model.
 */
class DefaultRoleTestPlatform final {
public:
    static constexpr auto PREFERENCE_PARAMETER = "persist.telephony.userPreferPrimarySlot";
    static constexpr auto PRIMARY_PARAMETER = "persist.telephony.MainSlotId";
    static constexpr auto PRIMARY_ICCID_PARAMETER = "persist.telephony.MainCard.Iccid";
    static constexpr auto DATA_PARAMETER = "persist.telephony.MainCellularDataSlotId";
    static constexpr auto ROLE_URI = "datashare:///com.ohos.simability/sim/sim_info/set_card";
    static constexpr int32_t FIRST_SIM = 2;
    static constexpr int32_t SECOND_SIM = 41;

    /**
     * @brief Records an effect at the original external boundary.
     * @param[in] effect Stable representation of the original request or notification.
     */
    void Record(std::string effect)
    {
        std::lock_guard<std::mutex> lock(simEffectsMutex_);
        simEffects_.push_back(std::move(effect));
    }

    /**
     * @brief Transfers captured effects, in call order, to the common scenario.
     * @return Effects since the last observation.
     */
    std::vector<std::string> TakeEffects()
    {
        std::lock_guard<std::mutex> lock(simEffectsMutex_);
        std::vector<std::string> effects;
        effects.swap(simEffects_);
        return effects;
    }

    /**
     * @brief Applies the supplied response to a platform parameter write.
     * @param[in] value Decimal slot value written under the original Data key.
     * @return Platform result. The stored text changes on a completed success.
     */
    int32_t WriteData(std::string value)
    {
        Record("parameter:" + std::string(DATA_PARAMETER) + "=" + value);
        if (simParameterResult_ == 0) {
            simStoredData_ = std::move(value);
        }
        return simParameterResult_;
    }

    /**
     * @brief Records one original ordered Radio protocol command.
     * @param[in] phase Original CHECK, UPDATE or COMPLETE phase number.
     * @param[in] slot Original logical member route.
     * @param[in] modem Frozen round capability's modem identifier.
     * @param[in] technology Frozen round capability's technology.
     * @param[in] status Protocol success flag as sent to the device.
     */
    void RecordProtocolCommand(int32_t phase, int32_t slot, int32_t modem, int32_t technology, bool status)
    {
        Record("protocol:" + std::to_string(phase) + ":" + std::to_string(slot) + ":" +
            std::to_string(modem) + ":" + std::to_string(technology) + ":" + std::to_string(status));
    }

    /**
     * @brief Records an original Primary-related system parameter write.
     * @param[in] key Exact platform key.
     * @param[in] value Value supplied by the production caller.
     * @return Configured platform result. Failed preference writes leave the old value intact.
     */
    int32_t WritePrimaryParameter(const std::string &key, const std::string &value)
    {
        Record("parameter:" + key + "=" + value);
        if (key == PREFERENCE_PARAMETER) {
            if (simPreferenceResult_ == 0) {
                simStoredPreference_ = value;
            }
            if (simAfterPrimaryPreferenceWrite_) {
                simAfterPrimaryPreferenceWrite_();
            }
            return simPreferenceResult_;
        }
        (key == PRIMARY_PARAMETER ? simStoredPrimary_ : simStoredPrimaryIccid_) = value;
        return 0;
    }

    /**
     * @brief Observes the production Provider's role update at its original call boundary.
     * @param[in] cardType Provider discriminator, 1 for Voice or 2 for SMS.
     * @param[in] simId Provider identity, with 0 clearing the role preference.
     * @return Platform status. A rejected write leaves the previously stored value intact.
     */
    int32_t WriteRole(int32_t cardType, int32_t simId)
    {
        std::unique_lock<std::mutex> lock(simEffectsMutex_);
        simEffects_.push_back("provider:" + std::string(ROLE_URI) + ":" + std::to_string(cardType) + "=" +
            std::to_string(simId));
        if (simBlockNextProvider_) {
            simBlockNextProvider_ = false;
            simProviderEntered_ = true;
            simProviderChanged_.notify_all();
            simProviderChanged_.wait(lock, [this] { return simProviderReleased_; });
        }
        if (simProviderResult_ != -1) {
            (cardType == 1 ? simStoredVoice_ : simStoredSms_) = simId;
        }
        return simProviderResult_;
    }

    /** @brief Arms a one-shot suspension at the next Provider role write. */
    void BlockNextProvider()
    {
        std::lock_guard<std::mutex> lock(simEffectsMutex_);
        simBlockNextProvider_ = true;
        simProviderEntered_ = false;
        simProviderReleased_ = false;
    }

    /** @return Whether the original write reached the Provider before the supplied deadline. */
    bool WaitForProvider(std::chrono::milliseconds timeout)
    {
        std::unique_lock<std::mutex> lock(simEffectsMutex_);
        return simProviderChanged_.wait_for(lock, timeout, [this] { return simProviderEntered_; });
    }

    /** @brief Lets the original Provider call return to its owning role operation. */
    void ReleaseProvider()
    {
        std::lock_guard<std::mutex> lock(simEffectsMutex_);
        simProviderReleased_ = true;
        simProviderChanged_.notify_all();
    }

    // Scenario writes these controls only between calls and inspects persisted values after completion.
    int32_t simParameterReadResult_ {0};
    int32_t simParameterResult_ {0};
    int32_t simProviderResult_ {0};
    bool simPublish_ {true};
    std::optional<PrimaryRadioTestMode> simPrimaryMode_;
    PrimaryCardsTestMode simPrimaryCards_ {PrimaryCardsTestMode::BOTH_PRESENT};
    bool simRejectPrimaryRadio_ {false};
    std::function<void()> simBeforePrimaryRadioReply_;
    std::function<void()> simAfterPrimaryPreferenceWrite_;
    int32_t simPreferenceResult_ {0};
    std::string simStoredPreference_ {"false"};
    std::string simStoredPrimary_ {"0"};
    std::string simStoredPrimaryIccid_;
    // Both fixtures start without a current subscription when this observation is selected.
    bool simStartWithoutAccounts_ {false};
    // The observation records the Data publication envelope without reading an undefined Legacy payload.
    bool simObservePlaceholderPublication_ {false};
    std::string simStoredData_ {"0"};
    int32_t simStoredVoice_ {0};
    int32_t simStoredSms_ {0};

private:
    std::mutex simEffectsMutex_;
    std::condition_variable simProviderChanged_;
    std::vector<std::string> simEffects_;
    bool simBlockNextProvider_ {false};
    bool simProviderEntered_ {false};
    bool simProviderReleased_ {false};
};

/** @brief Controls the external Provider and lifetime of one real CMI consumer configuration. */
class ImsReplacementTestHost {
public:
    virtual ~ImsReplacementTestHost() = default;
    /** @brief Creates one selected backend and publishes its Manager to the real CMI. */
    virtual void Start() = 0;
    /**
     * @brief Selects confirmed two-card startup for the common default-role scenario.
     * @param[in] parameterReadResult External Data parameter read status, zero for a stored value.
     */
    void StartDefaultRoles(int32_t parameterReadResult = 0)
    {
        simRolePlatform_.emplace();
        simRolePlatform_->simParameterReadResult_ = parameterReadResult;
        Start();
    }
    /** @brief Starts the role configuration with no cards or current accounts. */
    void StartDefaultRolesWithoutAccounts()
    {
        simRolePlatform_.emplace();
        simRolePlatform_->simStartWithoutAccounts_ = true;
        Start();
    }
    /**
     * @brief Prepares a common Primary initial state for the selected Radio mode.
     * @param[in] radioMode Configured protocol and observed modem routes.
     * @param[in] cards Physical cards and confirmed activation at startup.
     */
    void StartPrimary(PrimaryRadioTestMode radioMode,
        PrimaryCardsTestMode cards = PrimaryCardsTestMode::BOTH_PRESENT)
    {
        simRolePlatform_.emplace();
        simRolePlatform_->simPrimaryMode_ = radioMode;
        simRolePlatform_->simPrimaryCards_ = cards;
        Start();
    }
    /**
     * @brief Calls the real CoreServiceSim setter.
     * @param[in] slot Original requested position.
     * @return The original Core result after validation and business completion.
     */
    virtual int32_t SetPrimaryThroughCore(int32_t slot) = 0;
    /**
     * @brief Queries the original Manager for physical presence and account activation.
     * @param[in] slot Original requested position.
     * @return Presence followed by activation, including the present and inactive case.
     */
    virtual std::pair<bool, bool> ReadPrimaryCardFacts(int32_t slot) = 0;
    /** @brief Delivers held status responses after Primary return and checks the real Card projection. */
    virtual void VerifyProtocolRefresh() = 0;
    /** @return Whether the slot 1 device event retired the previously available subscription. */
    virtual bool LosePrimaryCardBinding() = 0;
    /** @return Whether Core and CMI closures drained all admitted consumers without waiting. */
    virtual bool TryDrainPrimaryConsumer() = 0;
    /** @return The real Core response to a new Primary call after admission was closed. */
    virtual int32_t SetPrimaryOnClosedCore() = 0;
    /** @return Whether the prior instance's original Primary response was rejected by the current SO. */
    virtual bool PreviousPrimaryReplyRejected() { return false; }
    /**
     * @brief Runs a system Primary request through the selected Manager.
     * @param[in] slot Original requested position.
     * @return Original Manager result with the system origin flag.
     */
    virtual int32_t SetAutomaticPrimary(int32_t slot) = 0;
    /** @brief Selects whether the queued manual request retains its original Binding. */
    enum class ManualPrimaryScenario { KEEP_BINDING, REMOVE_BINDING, AUTOMATIC_FAILURE, STOP_WHILE_WAITING, BEFORE_SEND,
        TIMEOUT, REPLACE_BINDING, REPLACE_BEFORE_ADMISSION, DEDICATED_SUCCESS, DEDICATED_FAILURE };
    /**
     * @brief Exercises Target-only priority without requiring an equivalent Legacy Oracle result.
     * @param[in] scenario Requested external interruption while the original automatic CHECK is pending.
     * @note The Legacy executable keeps its independently recorded concurrent behavior.
     */
    virtual void ExpectManualPrimaryPriority(ManualPrimaryScenario scenario) { (void)scenario; }
    /** @return Current Primary slot published by the selected business graph. */
    virtual int32_t ReadPrimarySlot() = 0;
    /** @return External role observations for a Host initialized with StartDefaultRoles. */
    DefaultRoleTestPlatform &RolePlatform() { return *simRolePlatform_; }
    /**
     * @brief Runs one production CMI operation inside the shared publication gate.
     * @param[in] invoke The selected CMI operation and its original arguments.
     * @return The result from the shared publication gate or the original CMI call.
     */
    virtual int32_t InvokeDefaultRole(const std::function<int32_t(CoreManagerInner &)> &invoke)
    {
        return CoreManagerInnerHostLifecycle::InvokeDefaultRole(invoke);
    }
    /**
     * @brief Selects the next external Provider response.
     * @param[in] mode Row, missing row or Provider failure.
     * @param[in] value Raw value returned in Row mode.
     */
    void SetProviderResponse(SimGuard::ImsReadMode mode, int32_t value)
    {
        std::lock_guard<std::mutex> lock(simProviderMutex_);
        simReadMode_ = mode;
        simProviderValue_ = value;
    }
    /** @brief Stops the selected backend while retaining it for a retry or closed-entry probe. */
    virtual bool Stop() = 0;
    /** @brief Releases a fully drained and revoked instance, leaving shared Host ports intact. */
    virtual bool Release() = 0;
    /** @return A weak observation of the active Manager without extending its lifetime. */
    virtual std::weak_ptr<ISimManager> ManagerLifetime() const = 0;
    /** @return The monotonic Host instance generation. */
    virtual uint64_t InstanceGeneration() const = 0;
    /** @return True when the previous graph has fully released its Manager control block. */
    virtual bool PreviousInstanceExpired() const = 0;
    /** @return True when the Target Host can hold one real asynchronous module responsibility. */
    virtual bool BeginOutstandingDrainRequest() { return false; }
    /** @brief Completes the responsibility admitted by BeginOutstandingDrainRequest. */
    virtual bool CompleteOutstandingDrainRequest() { return false; }
    /** @return True while the Host's shared external device/radio resource remains owned by the Host. */
    virtual bool SharedExternalResourceAlive() const = 0;
    /** @return Stable Host resource identity across SIM graph replacement. */
    virtual uintptr_t SharedExternalResourceIdentity() const = 0;
    /** @brief Creates the production graph but pauses before Core/CMI publication where supported. */
    virtual bool PrepareWithoutPublication() { return false; }
    /** @brief Publishes the graph prepared by PrepareWithoutPublication. */
    virtual bool PublishPrepared() { return false; }
    /** @return True when a supported backend reports and safely contains a real factory failure. */
    virtual bool ProbeStartupFailure() { return false; }
    /** @brief Waits until the active CMI generation has closed new IMS query admission. */
    virtual bool WaitForAdmissionClosed(std::chrono::milliseconds timeout) = 0;
    /** @return The replacement-only CMI publication readiness, independent of legacy OnInit readiness. */
    virtual bool ConsumerReady() const = 0;
    /** @brief Checks query-only behavior against the recorded external effects. */
    virtual void ExpectReadOnly() = 0;
    /** @brief Returns whether this configuration uses the approved Target CD-02 behavior. */
    virtual bool UsesTargetBindingPolicy() const = 0;
    /** @brief Arms deterministic blocking at the next external Provider read. */
    void BlockNextRead() { BlockNextProviderRead(); }
    /** @brief Waits until a blocked Provider read has entered the original external boundary. */
    bool WaitForBlockedRead(std::chrono::milliseconds timeout) { return WaitForBlockedProviderRead(timeout); }
    /** @brief Allows the original blocked Provider read to complete. */
    void ReleaseBlockedRead() { ReleaseBlockedProviderRead(); }
    /** @return Whether a ticket captured by the prior Target instance was rejected by the current instance. */
    virtual bool PreviousEvidenceRejectedByCurrent() { return false; }
    /** @return True when the prior Host generation cannot revoke the current Manager publication. */
    virtual bool PreviousGenerationCannotRevoke() const = 0;

    // Each entry is the actual value of the Provider's ICCID predicate, in call order.
    std::vector<std::string> simProviderReads_;
protected:
    /** @brief Blocks the next Provider read until the test explicitly releases its original request. */
    void BlockNextProviderRead()
    {
        std::lock_guard<std::mutex> lock(simProviderMutex_);
        simBlockNextProviderRead_ = true;
        simProviderReadEntered_ = false;
    }
    /** @brief Waits for the blocked Provider call to enter its external boundary. */
    bool WaitForBlockedProviderRead(std::chrono::milliseconds timeout)
    {
        std::unique_lock<std::mutex> lock(simProviderMutex_);
        return simProviderChanged_.wait_for(lock, timeout, [this] { return simProviderReadEntered_; });
    }
    /** @brief Releases the blocked original Provider call without changing instance publication. */
    void ReleaseBlockedProviderRead()
    {
        std::lock_guard<std::mutex> lock(simProviderMutex_);
        simReleaseProviderRead_ = true;
        simProviderChanged_.notify_all();
    }
    /**
     * @brief Records one Provider read and optionally waits for a deterministic in-flight stop race.
     * @return Response mode/value captured for this original read.
     */
    std::pair<SimGuard::ImsReadMode, int32_t> AcceptProviderRead(const std::string &iccid)
    {
        std::unique_lock<std::mutex> lock(simProviderMutex_);
        simProviderReads_.push_back(iccid);
        if (simBlockNextProviderRead_) {
            simBlockNextProviderRead_ = false;
            simProviderReadEntered_ = true;
            simReleaseProviderRead_ = false;
            simProviderChanged_.notify_all();
            simProviderChanged_.wait(lock, [this] { return simReleaseProviderRead_; });
        }
        return {simReadMode_, simProviderValue_};
    }

    SimGuard::ImsReadMode simReadMode_ {SimGuard::ImsReadMode::Row};
    int32_t simProviderValue_ {0};
    std::optional<DefaultRoleTestPlatform> simRolePlatform_;
private:
    mutable std::mutex simProviderMutex_;
    std::condition_variable simProviderChanged_;
    bool simBlockNextProviderRead_ {false};
    bool simProviderReadEntered_ {false};
    bool simReleaseProviderRead_ {false};
};

/** @brief Creates the test Host binding selected by the executable's link configuration. */
std::unique_ptr<ImsReplacementTestHost> MakeImsReplacementTestHost();
}
#endif
