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

#ifndef OHOS_TELEPHONY_MULTISIM_COMPATIBILITY_LEGACY_SIM_FACADE_H
#define OHOS_TELEPHONY_MULTISIM_COMPATIBILITY_LEGACY_SIM_FACADE_H

#include "infrastructure/compatibility/api/legacy_boundary_ports.h"
#include "card/esim/local_card_requests.h"
#include "infrastructure/assembly/slot_catalog.h"
#include "account/legacy_entry.h"
#include "role_assignment/legacy_entry.h"
#include "role_assignment/primary/primary_topology_port.h"
#include "infrastructure/compatibility/events/legacy_completion.h"

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Preserves legacy CoreServiceSim/CMI entry semantics while delegating business work to Target Owners.
 *
 * The facade translates permissions, slot routing, error order, completion routes, and notifications. It owns no
 * account, role, card-session, or device state and does not replace the public legacy ABI.
 */
class SimLegacyFacade final {
public:
    /** @brief Borrows the compatibility and Owner ports used for one assembled facade. */
    SimLegacyFacade(const SimSlotCatalog &catalog, SimLegacyIngressPort &ingress, SimCallbackHostPort &callbacks,
        SimSetShowNumberUseCase &numbers, SimShowNumberQuery &query, SimActivateUseCase &activation,
        SimAssignmentService &assignment, SimLocalCardRequests &localCards);
    /** @brief Applies the original show-number entry contract and queues an accepted write. */
    int32_t SetShowNumber(int32_t slotId, const std::u16string &number,
        SimLegacyCallerRef caller, SimLegacyCallbackRef callback);
    /** @brief Executes a previously admitted show-number command at the host execution point. */
    void RunQueuedSetShowNumber(const SimSetShowNumberCommand &command);
    /** @return Original-shaped show-number read at the host execution point. */
    SimShowNumberRead GetShowNumberAtExecutionPoint(int32_t slotId);
    /** @brief Starts ordinary activation and takes the original host method's synchronous result. */
    int32_t RunOrdinaryActivationAtExecutionPoint(const SimActivateCommand &command);
    /**
     * @brief Result returned by the Primary issue callback after submission.
     *
     * The surrounding module call lease covers validation, dispatch, and consumption of the original result.
     */
    struct PrimaryStart {
        SimRequestId simRequest_;
        // No value means the original method does not impose a bounded wait.
        std::optional<uint64_t> simWaitMilliseconds_;
    };
    /**
     * @brief Validates the selected ingress and returns the original Assignment completion.
     * @param[in] slot Requested legacy slot position.
     * @param[in] caller IPC identity for the standalone entry, or absent for a trusted Manager call.
     * @param[in] isUserSet Original flag selecting dedicated Radio support.
     * @param[in] catalog Configured slot descriptors.
     * @param[in,out] host Permission checks and original error-code mapping.
     * @param[in] topology Binding and activation snapshots from Account.
     * @param[in,out] completion Retains the waiter through the original request.
     * @param[in] hasVerifiedCard Reads current Card presence before submitting the switch.
     * @param[in] issue Submits the qualified request and returns its original wait budget.
     * @param[in] timeout Reconciles the original deadline if the first wait expires.
     * @return Original Primary API result.
     * @note `timeout` only handles an elapsed original budget; uncertain device effects remain with the Owner.
     */
    static int32_t SetPrimarySlotId(SimSlotId slot, std::optional<SimLegacyCallerRef> caller, bool isUserSet,
        const SimSlotCatalog &catalog, SimLegacyPrimaryHostPort &host, const SimPrimaryTopologyPort &topology,
        SimLegacyCompletion &completion,
        const std::function<bool(SimSlotId)> &hasVerifiedCard,
        const std::function<PrimaryStart(const SimSwitchPrimaryCommand &)> &issue,
        const std::function<bool(SimRequestId, uint64_t)> &timeout = {});
    /** @brief Sets default cellular data through a validated current binding. */
    static int32_t SetDefaultCellularDataSlotId(SimSlotId slot, SimLegacyCallerRef caller,
        const SimSlotCatalog &catalog, SimLegacyPrimaryHostPort &host, const SimPrimaryTopologyPort &topology,
        SimLegacyCompletion &completion, SimAssignmentService &assignment,
        const std::function<bool(SimSlotId)> &hasVerifiedCard);
    /** @brief Sets the Voice/SMS role while preserving the legacy slot -1 no-default route. */
    static int32_t SetDefaultCallMessageRole(SimDefaultRole role, SimSlotId slot, SimLegacyCallerRef caller,
        const SimSlotCatalog &catalog, SimLegacyPrimaryHostPort &host, const SimPrimaryTopologyPort &topology,
        SimLegacyCompletion &completion, SimAssignmentService &assignment,
        const std::function<bool(SimSlotId)> &hasVerifiedCard);
    /** @brief Sets a CMI Data/Voice/SMS role and maps the Target result to the Manager error categories. */
    static int32_t SetManagerDefaultRole(SimDefaultRole role, int32_t slot, const SimSlotCatalog &catalog,
        SimLegacyPrimaryHostPort &host, const SimPrimaryTopologyPort &topology, SimLegacyCompletion &completion,
        SimAssignmentService &assignment, const std::function<bool(SimSlotId)> &hasVerifiedCard,
        const std::function<bool(SimSlotId)> &hasBinding);
    /**
     * @brief Returns the account of a default role the way the legacy Manager query does.
     * @param[in] role Queried role.
     * @param[in] slot Slot that holds the role, negative when none does.
     * @param[in] account Account bound to that slot, or no value when the slot has no account or no card session.
     * @param[in] host Legacy error mapping.
     * @param[out] simId Legacy account ID. A Voice or SMS query without an account succeeds with -1; a Data query fails
     *             and leaves this value unchanged.
     * @return Zero, or the legacy error of a Data query without an account.
     */
    static int32_t ReturnDefaultRoleSimId(SimDefaultRole role, SimSlotId slot,
        const std::optional<SimSubscriptionId> &account, const SimLegacyPrimaryHostPort &host, int32_t &simId);
    /** @return True for a defined role. A Manager call with any other value is refused as an invalid argument. */
    static bool IsDefaultRole(SimDefaultRole role)
    { return role == SimDefaultRole::Data || role == SimDefaultRole::Voice || role == SimDefaultRole::Sms; }
    /** @brief Telephony state permission that a legacy entry requires from its caller. */
    enum class StateAccess { READ, WRITE };
    /**
     * @brief Applies the checks that every IPC entry makes before it looks at its arguments.
     * @param[in] caller Identity of the calling process.
     * @param[in] access Permission that the entry requires.
     * @param[in,out] host Host identity and permission checks.
     * @return First failed check in the legacy order, or no value when the entry may continue.
     */
    static std::optional<SimLegacyPrimaryError> CheckCaller(SimLegacyCallerRef caller, StateAccess access,
        SimLegacyPrimaryHostPort &host);
    /**
     * @brief Applies the checks of a number or PIN entry, which answers later through a callback.
     * @param[in] available Whether the host installed the ports of this function.
     * @return First failed check in the legacy order (caller, permission, availability and callback, slot), if any.
     */
    static std::optional<SimLegacyPrimaryError> CheckCallbackEntry(SimSlotId slot, SimLegacyCallerRef caller,
        SimLegacyCallbackRef callback, StateAccess access, bool available, SimLegacyPrimaryHostPort &host);
    /** @return Legacy error-code bundle for asynchronous number operations. */
    static SimNumberLegacyErrors NumberErrors(const SimLegacyPrimaryHostPort &host);
    /** @brief Validates a slot and completes the legacy IMS preference write route. */
    static int32_t SaveImsSwitch(SimSlotId slot, const SimSlotCatalog &catalog, SimLegacyPrimaryHostPort &host,
        SimLegacyCompletion &completion, const std::function<int32_t(const SimCompletionPlan &)> &issue);
    /** @brief Validates a slot and executes the legacy IMS preference read. */
    static int32_t QueryImsSwitch(SimSlotId slot, const SimSlotCatalog &catalog, SimLegacyPrimaryHostPort &host,
        const std::function<int32_t()> &read);
    /** @brief Applies caller, slot, and card checks before updating display-name metadata. */
    static int32_t SetShowName(SimSlotId slot, SimLegacyCallerRef caller, const SimSlotCatalog &catalog,
        SimLegacyPrimaryHostPort &host, SimLegacyCompletion &completion, const std::function<bool(SimSlotId)> &hasCard,
        const std::function<SimAccountMetadataResult(const SimCompletionPlan &)> &issue);
    /** @brief Updates a label through the original in-process ICCID-based CMI route. */
    static int32_t SetSimLabelIndexByIccId(SimLegacyPrimaryHostPort &host, SimLegacyCompletion &completion,
        const std::function<SimAccountMetadataResult(const SimCompletionPlan &)> &issue);
    /** @brief Reads the validated current account's display name into the legacy output. */
    static int32_t GetShowName(SimSlotId slot, SimLegacyCallerRef caller, const SimSlotCatalog &catalog,
        SimLegacyPrimaryHostPort &host, std::u16string &name, const std::function<bool(SimSlotId)> &hasCard,
        const std::function<std::optional<SimAccountView>()> &read);
    /** @return Assignment projection shaped for the original legacy reader. */
    SimAssignmentView ReadAssignmentForLegacyProjection() const;
    /** @brief Delegates PIN verification at the original host execution point. */
    void VerifyPinAtExecutionPoint(const SimVerifyPinRequest &request);
    /** @return Primitive local-profile switch result from the Card request Owner. */
    SimEuiccPrimitiveResult SwitchLocalProfileAtExecutionPoint(const SimSwitchProfileRequest &request);
    /** @brief Maps a local-profile switch primitive to the legacy integer and enum outputs. */
    int32_t SwitchLocalProfileAndAssignAtExecutionPoint(const SimSwitchProfileRequest &request, int32_t &enumResult);
private:
    const SimSlotCatalog &simSlotCatalog_;
    SimLegacyIngressPort &simIngress_;
    SimCallbackHostPort &simCallbacks_;
    SimSetShowNumberUseCase &simSetShowNumberUseCase_;
    SimShowNumberQuery &simQuery_;
    SimActivateUseCase &simActivation_;
    SimAssignmentService &simAssignmentService_;
    SimLocalCardRequests &simLocalCards_;
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_COMPATIBILITY_LEGACY_SIM_FACADE_H
