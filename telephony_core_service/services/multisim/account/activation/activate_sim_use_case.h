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

#ifndef OHOS_TELEPHONY_MULTISIM_TOPOLOGY_ACTIVATION_ACTIVATE_SIM_USE_CASE_H
#define OHOS_TELEPHONY_MULTISIM_TOPOLOGY_ACTIVATION_ACTIVATE_SIM_USE_CASE_H

#include <atomic>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include "account/topology_service.h"
#include "account/activation/activation_runtime_port.h"
#include "account/activation/activation_assignment_port.h"
#include "infrastructure/request/runtime_operation_store.h"

namespace OHOS::Telephony::MultiSim {
/** @brief Legacy codes supplied by the compatibility boundary, including its refusal result. */
struct SimActivationErrors {
    int32_t simUnavailable_;
    int32_t simNoCard_;
    int32_t simInvalidArgument_;
    int32_t simRadioFailure_;
    int32_t simDatabaseFailure_;
    int32_t simMissingHistory_;
    int32_t simRefused_;
};

/** @brief Observed card facts. Endpoint capability alone does not identify an eSIM. */
struct SimActivationPresence {
    bool simHasCard_;
    bool simIsEsim_;
};

/**
 * @brief Pairs a physical end snapshot with its original step's live publication marker.
 *
 * The observation source publishes once, before reporting termination for the sent session.
 * It keeps the marker stable through settlement and never reuses it for another in-flight step.
 * A publication racing a false snapshot requires a fresh observation before lease release.
 */
struct SimActivationEndSample {
    bool simEnded_;
    std::reference_wrapper<const std::atomic<bool>> simPublished_;
};

/**
 * @brief Account-local inputs and synchronous effects at the legacy activation boundary.
 *
 * Catalog and Store are borrowed from the topology graph. A null Store models
 * a missing legacy DB helper before satellite cache updates or after the first ordinary projection.
 * The host supplies card observations and proof of physical termination for the exact device request.
 * The satellite Manager only needs the account monitor. Ordinary activation uses both monitors.
 * @note Captured objects must survive drain. All calls run outside Account locks.
 */
struct SimActivationEnvironment {
    const SimSlotCatalog &simCatalog_;
    SimAccountStore *simStore_;
    SimActivationErrors simErrors_;
    std::function<SimActivationPresence(SimSlotId)> simReadPresence_;
    std::function<SimActivationEndSample(const SimActivationDeviceRequest &)> simSampleDeviceEnd_;
    std::function<void(SimSlotId)> simReportRadioFault_;
    std::function<void()> simNotifyAccounts_;
    std::function<void(SimSlotId, bool)> simNotifyActive_;
};

/**
 * @brief Owns ordinary and satellite activation requests, progress and ordered Account effects.
 *
 * Assignment owns the Primary conflict lease. The runtime serializes device commands
 * and retains its own capacity and transport obligations through actual termination.
 * @note The host must close ingress and drain this object and its collaborating ports
 * before destroying them. A caller reply alone cannot establish quiescence.
 */
class SimActivateUseCase final : public SimActivationResultSink {
public:
    /**
     * @brief Connects the activation owner to one module graph.
     * @param[in,out] topology Borrowed binding, session and account projections.
     * @param[in,out] assignment Borrowed conflict and role owner.
     * @param[in,out] runtime Borrowed sender, which may report a result inline.
     * @param[in,out] hooks Borrowed vendor hook adapter.
     * @param[in,out] completion Borrowed original result delivery port.
     * @param[in] epoch Instance shared by requests and Card sessions.
     * @param[in] environment Borrowed graph dependencies and copied compatibility callbacks.
     */
    SimActivateUseCase(SimTopologyService &topology, SimActivationAssignmentPort &assignment,
        SimActivationRuntimePort &runtime, SimActivationHookPort &hooks, SimLegacyIntCompletionPort &completion,
        SimRuntimeEpoch epoch, SimActivationEnvironment environment);
    SimActivateUseCase(const SimActivateUseCase &) = delete;
    SimActivateUseCase &operator=(const SimActivateUseCase &) = delete;
    SimActivateUseCase(SimActivateUseCase &&) = delete;
    SimActivateUseCase &operator=(SimActivateUseCase &&) = delete;

    /**
     * @brief Starts a non-satellite request, preserving the supplied ordinary or force mode.
     * @param[in] command Slot, state and original completion route, copied before dispatch.
     * @return Original request identity, also issued for synchronous errors.
     * @warning A failed result can leave the device and both cache projections changed.
     */
    SimRequestId StartOrdinaryActivation(const SimActivateCommand &command);
    /**
     * @brief Issues the internal force route with no account writes or public notifications.
     * @param[in] command Original force request. Satellite modes are rejected.
     * @return Request identity used for the device and the one caller completion.
     */
    SimRequestId StartForceActivation(const SimActivateCommand &command);
    /**
     * @brief Consumes only the original device result or later termination evidence.
     * @param[in] result Step, sent session, caller code and independent device effect.
     * @note Unknown effects keep the request. Late evidence never repeats the Account workflow.
     */
    void AcceptDeviceResult(const SimActivationDeviceResult &result) override;
    /**
     * @brief Retires an unfinished Provider call after the host reconciles its original write.
     * @param[in] step Exact activation step that issued the patch.
     * @param[in] subscription Original sparse Provider key.
     * @pre The host has established the final disposition of this specific call.
     * @return False for foreign, duplicate or still executing requests.
     */
    bool ConfirmStoreEnd(SimStepRef step, SimSubscriptionId subscription);
    /**
     * @brief Seals both activation routes while allowing completion and reconciliation.
     * @return True once no activation start, callback or unresolved responsibility remains.
     * @note The host must also drain the execution ports and stop external calls before destruction.
     */
    bool StopAndDrain();
    /**
     * @brief Starts a satellite update without a radio command or an ordinary completion hook.
     * @param[in] command Satellite or internal satellite force request with its original completion plan.
     * @return Correlation for the synchronous result and any unfinished Provider write.
     * @warning Missing history preserves a successful write and Current while ending visible progress.
     */
    SimRequestId StartSatelliteActivation(const SimActivateCommand &command);

private:
    /** @brief The selected entry limits the command kinds it may accept. */
    enum class Route { ORDINARY, SATELLITE };

    /** @brief Captures the account before waiting. Missing Historical is checked only after Current changes. */
    struct Pending {
        SimActivationDeviceRequest simDevice_;
        SimPrimaryTargetFacts simTarget_;
        uint64_t simCurrentRevision_;
        std::optional<uint64_t> simHistoryRevision_;
        bool simForce_;
        Route simRoute_;
        std::optional<SimActivationConflictLease> simLease_ {};
        // A returned Provider error need not be the end of the original write.
        bool simStorePending_ {false};
        // Once observed for this step, physical termination survives a refused Assignment release.
        bool simEndProven_ {false};
        bool simTransferred_ {false};
        bool simProgressCleared_ {false};
    };
    /** @brief Keeps the original qualification available until both the caller and external work finish. */
    struct Operation {
        Pending simPending_;
        // One callback drives Account effects and settlement outside simRequestsMutex_.
        bool simProcessing_ {false};
        bool simCompleted_ {false};
        // The first definitive effect is immutable. A racing reply can still supply end proof.
        SimEffectKnowledge simKnown_ {SimEffectKnowledge::Unknown};
        // Matching replies invalidate a snapshot, but only the original source can prove termination.
        bool simReplyPending_ {false};
    };

    SimRequestId Start(const SimActivateCommand &command, Route route);
    int32_t Prepare(const SimActivateCommand &command, SimRequestId request, Route route);
    bool BeginProgress(const Pending &pending);
    void RunSatellite(Pending &pending);
    int32_t ApplySatellite(Pending &pending);
    int32_t Dispatch(Pending &pending);
    bool Current(const Pending &pending) const;
    int32_t Project(Pending &pending);
    int32_t PersistActive(Pending &pending);
    int32_t ApplyDeviceSuccess(Pending &pending);
    std::optional<Pending> ClaimResult(const SimActivationDeviceResult &result, bool &late);
    void ClearProgress(Pending &pending);
    void SettleConflict(Pending &pending, SimEffectKnowledge effect, bool allowTransfer);
    void Complete(SimRequestId request, int32_t code, const Pending *pending);
    void Finish(Pending &pending, SimEffectKnowledge effect);

    SimTopologyService &simTopologyService_;
    SimActivationAssignmentPort &simAssignmentService_;
    SimActivationRuntimePort &simRuntimePort_;
    SimActivationHookPort &simHooks_;
    SimLegacyIntCompletionPort &simCompletionPort_;
    const SimActivationEnvironment simEnvironment_;
    // Protects operation correlation, start frames and stop. Never held across a port call.
    std::mutex simRequestsMutex_;
    SimRuntimeOperationStore simRuntimeOperationStore_;
    std::map<SimRequestId, Operation> simOperations_;
    // Includes the returning runtime frame after synchronous delivery retired its operation.
    size_t simStarting_ {0};
    bool simStopped_ {false};
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_TOPOLOGY_ACTIVATION_ACTIVATE_SIM_USE_CASE_H
