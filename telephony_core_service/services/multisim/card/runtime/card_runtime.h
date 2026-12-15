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

#ifndef OHOS_TELEPHONY_MULTISIM_RUNTIME_CARD_RUNTIME_H
#define OHOS_TELEPHONY_MULTISIM_RUNTIME_CARD_RUNTIME_H

#include <map>
#include <utility>
#include <vector>
#include "card/esim/local_card_requests.h"
#include "role_assignment/primary/radio_execution_port.h"
#include "account/activation/activation_runtime_port.h"
#include "account/discovery/card_observation_port.h"
#include "account/number/show_number_runtime_port.h"
#include "card/state/session_registry.h"
#include "card/runtime/result_sinks.h"
#include "card/records/load_session.h"
#include "infrastructure/assembly/slot_catalog.h"

namespace OHOS::Telephony {
class SimStateManager;
class SimFileManager;
class SimSmsManager;
class IccDiallingNumbersManager;
class StkManager;
class SimAccountManager;
class RadioProtocolController;
class EsimManager;
class ITelRilManager;
} // namespace OHOS::Telephony
namespace OHOS::Telephony::MultiSim {
/**
 * @brief Legacy production services borrowed for one physical slot.
 *
 * These bindings identify the existing Card-side owners. They do not authorize
 * `SimCardRuntime` to construct duplicate managers or migrate write authority.
 */
struct SimProductionSlotBindings {
    SimSlotId simSlot_;
    SimStateManager &simState_;
    SimFileManager &simFiles_;
    SimSmsManager *simSmsStorage_;
    IccDiallingNumbersManager *simPhonebook_;
    StkManager *simStk_;
    /** Legacy carrier/APN/capability owner; this entire manager is not an Account input. */
    SimAccountManager *simCarrierConfig_;
};
/** @brief Legacy phonebook operation associated with a card application target. */
struct SimPhonebookReadRequest {
    SimRequestContext simContext_;
    SimCardApplicationTarget simTarget_;
    int32_t simFileType_;
};
/** @brief Legacy STK terminal response associated with a slot target. */
struct SimStkTerminalResponse {
    SimRequestContext simContext_;
    SimSlotTarget simTarget_;
    std::string simResponse_;
};

/**
 * @brief Tracks Card sessions and routes verified observations to the original owners.
 *
 * Borrows legacy State/File/SMS/STK/Account/eSIM services. Device command declarations
 * retain their original protocol destinations and require a platform implementation.
 *
 * @note This class is the registered contract for card capabilities that are not migrated yet; the module does not
 *       create it. Most device commands are declared without a definition. An implementation must:
 *       - use the initiating session and keep the original transport association, and stay alive until admitted work
 *         has drained;
 *       - keep the existing file route to EF-MSISDN, and let late write evidence settle only the card effect without
 *         completing the account update again;
 *       - keep scoped file dependencies and the installed loaded-state and notification order on a records refresh;
 *       - leave parameter order and retry of radio commands to Role Assignment, and the legacy integer and enum
 *         outputs of local profile commands unchanged;
 *       - never treat the return of a command as the release of a physical domain.
 *
 * @warning Borrowed managers, Radio, RIL, and eSIM objects must outlive this
 *          runtime. Shared RIL remains host-owned and is not initialized or
 *          stopped here.
 */
class SimCardRuntime final : public SimShowNumberRuntimePort, public SimActivationRuntimePort,
    public SimRadioExecutionPort, public SimLocalCardPort {
public:
    /**
     * @brief Constructs a facade that borrows existing per-slot and shared production services.
     * @param[in] catalog Static slot connectivity catalog.
     * @param[in] epoch Runtime instance identifier.
     * @param[in] slots Legacy per-slot service bindings moved into value ownership.
     * @param[in] radio Existing Radio protocol owner.
     * @param[in] sharedRil Host-owned shared RIL.
     * @param[in] euicc Optional borrowed legacy eSIM manager.
     */
    SimCardRuntime(const SimSlotCatalog &catalog, SimRuntimeEpoch epoch, std::vector<SimProductionSlotBindings> slots,
        RadioProtocolController &radio, ITelRilManager &sharedRil, EsimManager *euicc);
    /**
     * @brief Reads a current-session MSISDN cache value.
     * @param[in] session Exact session to query.
     * @return A current cached number view, or no value.
     */
    std::optional<SimCardNumberView> ReadMsisdnCache(const SimSessionRef &session) const override;
    /**
     * @brief Starts the existing MSISDN card-write path for the original request.
     * @param[in] request Original request/session and number values.
     */
    void WriteMsisdn(const SimMsisdnWriteRequest &request) override;
    /**
     * @brief Accepts an MSISDN result from the original production event bridge.
     * @param[in] result Correlated result or late evidence.
     */
    void AcceptMsisdnWriteCompletion(const SimMsisdnWriteResult &result);
    /**
     * @brief Requests activation through the existing ordinary-SIM path.
     * @param[in] request Original activation request.
     */
    void SetOrdinarySimActive(const SimActivationDeviceRequest &request) override;
    /**
     * @brief Reads the sourced primary-radio observation for a slot.
     * @param[in] target Slot whose modem/capability observation is requested.
     * @return Capability/current-modem observation from the installed source.
     */
    SimPrimaryRadioObservation ReadPrimaryRadioObservation(SimSlotId target) const override;
    /**
     * @brief Executes an owner-qualified primary-radio switch.
     * @param[in] request Original role-assignment request.
     * @param[in] qualify Device/resource send qualification supplied by the owner.
     * @return Submitted, confirmed-not-sent, or unknown handoff disposition.
     */
    SimRadioSubmitDisposition SwitchPrimaryRadio(const SimRadioSwitchRequest &request,
        const SimRadioSendQualification &qualify) override;
    /**
     * @brief Ends only the original legacy SENSE_SWITCH responsibility.
     * @param[in] origin Exact original request step.
     * @param[in] domain Radio domain being closed.
     */
    void EndLegacySenseSwitch(const SimStepRef &origin, const SimRadioDomainId &domain) override;
    /**
     * @brief Starts a PIN verification through the local card path.
     * @param[in] request Original compatibility request.
     */
    void VerifyPin(const SimVerifyPinRequest &request) override;
    /**
     * @brief Starts a bounded elementary-file read for the original target.
     * @param[in] request Original compatibility request.
     */
    void ReadElementaryFile(const SimReadEfRequest &request) override;
    /**
     * @brief Registers a session transition expected from a local profile operation.
     * @param[in] request Original profile operation and transition metadata.
     * @return Original transition correlation, or no value when not registered.
     */
    std::optional<SimLocalProfileTransitionRef> RegisterExpectedProfileTransition(
        const SimSwitchProfileRequest &request) override;
    /**
     * @brief Executes the existing eSIM profile-switch primitive and preserves its dual legacy result.
     * @param[in] request Original profile operation.
     * @return Legacy results plus preference-node, effect, and channel facts.
     */
    SimLocalProfileExecutionResult SwitchLocalProfile(const SimSwitchProfileRequest &request) override;
    /**
     * @brief Ends the registered wait using evidence; it does not prove resource reuse.
     * @param[in] transition Exact original step/session association.
     * @param[in] effect Reconciled command effect.
     */
    void EndLocalProfileWait(const SimLocalProfileTransitionRef &transition, SimEffectKnowledge effect) override;
    /**
     * @brief Declares the adapter entry for a phonebook read through the existing Card owner.
     * @param[in] request Original request and card application target.
     */
    void ReadPhonebook(const SimPhonebookReadRequest &request);
    /**
     * @brief Forwards an STK terminal response through the existing card owner.
     * @param[in] response Original slot target and terminal payload.
     */
    void SendStkTerminalResponse(const SimStkTerminalResponse &response);
    /**
     * @brief Begins records loading for an approved file dependency closure.
     * @param[in] target Card application to load.
     * @param[in] fileDependencyClosure Approved affected file set and dependencies.
     */
    void BeginRecordsLoad(SimCardApplicationTarget target, const std::vector<int32_t> &fileDependencyClosure);
    /**
     * @brief Invalidates only records in the refreshed scope and starts scoped recovery.
     * @param[in] session Original card session.
     * @param[in] scope Logical records scope.
     * @param[in] files Affected file identities in that scope.
     */
    void OnScopedRefresh(const SimSessionRef &session, const std::string &scope, const std::vector<int32_t> &files);
    /**
     * @brief Publishes verified discovery in the same card observation sequence as invalidation.
     * @param[in] session Verified card session being published.
     * @param[in] iccid Verified identity supplied by the Card source.
     */
    void PublishAcceptedCardDiscovery(const SimSessionRef &session, const std::string &iccid);
    /**
     * @brief Invalidates the old verified session before exposing a replacement.
     * @param[in] oldSession Exact current session being replaced.
     */
    void InvalidateVerifiedCardSession(const SimSessionRef &oldSession);
    /**
     * @brief Binds narrow result routes; it does not reconnect or resend commands.
     * @param[in] numbers Number-result owner.
     * @param[in] activation Activation-result owner.
     * @param[in] assignment Radio/result owner.
     * @param[in] observations Card discovery/invalidation owner.
     * @note Callers must preserve the original request/session association in the
     *       production event bridge and keep the sinks alive for result delivery.
     */
    void BindResultSinks(SimMsisdnResultSink &numbers, SimActivationResultSink &activation,
        SimRadioResultSink &assignment, SimCardObservationSink &observations);
private:
    const SimSlotCatalog &simSlotCatalog_;
    std::vector<SimProductionSlotBindings> simSlots_;
    RadioProtocolController &simRadioPort_;
    /** Shared host RIL borrowed by the runtime; Card does not initialize or stop it. */
    ITelRilManager &simSharedRil_;
    /** Optional borrowed legacy manager containing the normal and low-priority eSIM files. */
    EsimManager *simEuicc_;
    SimSessionRegistry simSessionRegistry_;
    /** Storage reserved for Records load generations. The load-entry methods have no definition here. */
    std::map<std::string, SimLoadSession> simLoads_;
    /** Original-request metadata only, not a second RIL request map. */
    std::map<uint64_t, SimMsisdnWriteRequest> simMsisdnAssociations_;
    /** Per-application sequence shared by verified discovery and invalidation. */
    std::map<SimCardApplicationTarget, uint64_t> simObservationSequences_;
    /** Optional assembly-bound routes; production callbacks still require lifetime and drain wiring. */
    std::optional<SimRuntimeResultSinks> simResultSinks_;
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_RUNTIME_CARD_RUNTIME_H
