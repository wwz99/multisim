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
#include "infrastructure/assembly/exports/sim_service_module.h"

#include <utility>
#include "infrastructure/assembly/sim_module.h"
#include "account/account_store_adapter.h"
#include "role_assignment/assignment_store_adapter.h"

namespace OHOS::Telephony::MultiSim {
namespace {
/** @brief Owns the discovery and metadata backends borrowed by the production Account adapter. */
struct SimServiceAccountStore final {
    /**
     * @brief Retains both backends for the lifetime of the borrowing adapter.
     * @param[in] discovery Non-null Account discovery Store.
     * @param[in] metadata Non-null metadata Provider port.
     */
    SimServiceAccountStore(std::shared_ptr<SimAccountStore> discovery,
        std::shared_ptr<SimAccountMetadataProviderPort> metadata)
        : simDiscovery_(std::move(discovery)), simMetadata_(std::move(metadata)),
          simStore_(*simDiscovery_, *simMetadata_)
    {}

    const std::shared_ptr<SimAccountStore> simDiscovery_;
    const std::shared_ptr<SimAccountMetadataProviderPort> simMetadata_;
    SimAccountStoreAdapter simStore_;
};

/** @brief Keeps the host backends alive for the borrowing Assignment Store adapter. */
struct SimServiceAssignmentStore final {
    /**
     * @brief Retains backend owners before constructing the borrowing adapter.
     * @param[in] simAssignmentPorts Non-null parameter backend and optional role provider.
     */
    explicit SimServiceAssignmentStore(SimServiceAssignmentPorts simAssignmentPorts)
        : simPorts_(std::move(simAssignmentPorts)), simStore_(*simPorts_.simParameters_, simPorts_.simProvider_.get())
    {}
    const SimServiceAssignmentPorts simPorts_;
    SimAssignmentStoreAdapter simStore_;
};

/** @brief Adapts the graph's host operations to the private shared library interface. */
class SimServiceModuleBoundary final : public SimServiceModule {
public:
    /**
     * @brief Retains the complete graph and its original factory control block.
     * @param[in] simModule Usable graph created by CreateCoreSimModule.
     */
    explicit SimServiceModuleBoundary(SimCoreModuleHandle simModule) : simModule_(std::move(simModule)) {}
    /** @see SimServiceModule::ReadPhysicalState */
    std::optional<SimPublicCardState> ReadPhysicalState(SimSlotId slot) override
    {
        return simModule_->ReadPhysicalState(slot);
    }

    /** @brief Opens a session for a verified card application. @see SimServiceModule::ObserveCardApplication */
    std::optional<SimSessionRef> ObserveCardApplication(
        const SimCardApplicationTarget &application, uint64_t generation) override
    {
        return simModule_->ObserveCardApplication(application, generation);
    }

    /** @brief Starts the EF read used for account discovery. @see SimServiceModule::LoadIccid */
    std::optional<SimRequestId> LoadIccid(const SimSessionRef &session) override
    {
        return simModule_->LoadIccid(session);
    }

    /** @brief Routes the original EF transport evidence into Records and account discovery.
     * @see SimServiceModule::AcceptIccidIoEvidence
     */
    bool AcceptIccidIoEvidence(const SimCardCommandEvidence &evidence) override
    {
        return simModule_->AcceptIccidIoEvidence(evidence);
    }

    /** @brief Reads the current subscription binding for a slot. @see SimServiceModule::FindBinding */
    std::optional<SimBindingRef> FindBinding(SimSlotId slot) const override
    {
        return simModule_->FindBinding(slot);
    }

    /** @brief Selects the primary slot through the existing legacy entry. @see SimServiceModule::SetPrimarySlotId */
    int32_t SetPrimarySlotId(int32_t slot, SimLegacyCallerRef caller) override
    {
        return simModule_->SetPrimarySlotId(slot, caller);
    }

    /** @brief Preserves the caller's presence output. @see SimServiceModule::HasManagerSimCard */
    int32_t HasManagerSimCard(int32_t slot, bool &hasCard) override
    {
        return simModule_->HasManagerSimCard(slot, hasCard);
    }

    /** @brief Reads the Account activation projection. @see SimServiceModule::IsManagerSimActive */
    bool IsManagerSimActive(int32_t slot) override
    {
        return simModule_->IsManagerSimActive(slot);
    }

    /** @brief Forwards the original Manager flag. @see SimServiceModule::SetManagerPrimarySlotId */
    int32_t SetManagerPrimarySlotId(int32_t slot, bool isUserSet) override
    {
        return simModule_->SetManagerPrimarySlotId(slot, isUserSet);
    }

    /** @brief Routes explicit Core manual admission. @see SimServiceModule::SetManualManagerPrimarySlotId */
    int32_t SetManualManagerPrimarySlotId(int32_t slot) override
    {
        return simModule_->SetManualManagerPrimarySlotId(slot);
    }

    /** @brief Routes device completion for a previously admitted radio step.
     * @see SimServiceModule::AcceptRadioDeviceResult
     */
    bool AcceptRadioDeviceResult(const SimRadioDeviceResult &result) override
    {
        return simModule_->AcceptRadioDeviceResult(result);
    }

    /** @brief Selects the default data subscription through its slot binding.
     * @see SimServiceModule::SetDefaultCellularDataSlotId
     */
    int32_t SetDefaultCellularDataSlotId(int32_t slot, SimLegacyCallerRef caller) override
    {
        return simModule_->SetDefaultCellularDataSlotId(slot, caller);
    }

    /** @brief Selects the default voice subscription through its slot binding.
     * @see SimServiceModule::SetDefaultVoiceSlotId
     */
    int32_t SetDefaultVoiceSlotId(int32_t slot, SimLegacyCallerRef caller) override
    {
        return simModule_->SetDefaultVoiceSlotId(slot, caller);
    }

    /** @brief Selects the default SMS subscription through its slot binding.
     * @see SimServiceModule::SetDefaultSmsSlotId
     */
    int32_t SetDefaultSmsSlotId(int32_t slot, SimLegacyCallerRef caller) override
    {
        return simModule_->SetDefaultSmsSlotId(slot, caller);
    }

    /** @brief Reads the primary and default role projection. @see SimServiceModule::ReadAssignment */
    SimAssignmentView ReadAssignment() const override
    {
        return simModule_->ReadAssignment();
    }

    /** @brief Reads IMS preference from the current Account binding. @see SimServiceModule::QueryImsSwitch */
    int32_t QueryImsSwitch(int32_t slot, int32_t &preference) override
    {
        return simModule_->QueryImsSwitch(slot, preference);
    }

    /**
     * @brief Settles discovery using the original Account Store correlation.
     * @see SimServiceModule::ReconcileDiscovery
     */
    bool ReconcileDiscovery(SimDiscoveryCallRef original) override
    {
        return simModule_->ReconcileDiscovery(original);
    }

    /**
     * @brief Reconciles an outstanding Primary parameter projection.
     * @see SimServiceModule::ReconcilePrimaryParameter
     */
    bool ReconcilePrimaryParameter(const SimTrackedParameterOperation &operation) override
    {
        return simModule_->ReconcilePrimaryParameter(operation);
    }

    /**
     * @brief Reconciles an outstanding default Data parameter write.
     * @see SimServiceModule::ReconcileDataParameter
     */
    bool ReconcileDataParameter(const SimTrackedParameterOperation &operation) override
    {
        return simModule_->ReconcileDataParameter(operation);
    }

    /**
     * @brief Reconciles an outstanding Voice or SMS role Provider operation.
     * @see SimServiceModule::ReconcileRoleProvider
     */
    bool ReconcileRoleProvider(const SimRoleProviderOperation &operation) override
    {
        return (operation.simRole_ == SimDefaultRole::Voice || operation.simRole_ == SimDefaultRole::Sms) &&
            simModule_->ReconcileRoleProvider(operation);
    }

    /**
     * @brief Accepts device recovery evidence for the original radio protocol round.
     * @see SimServiceModule::AcceptRadioProtocolRoundRecovery
     */
    bool AcceptRadioProtocolRoundRecovery(const SimRadioProtocolRoundRecovery &evidence) override
    {
        return simModule_->AcceptRadioProtocolRoundRecovery(evidence);
    }

    /**
     * @brief Retries delivery of original radio results to the host owner scheduler.
     * @see SimServiceModule::FlushRadioOwnerDeliveries
     */
    bool FlushRadioOwnerDeliveries() override
    {
        return simModule_->FlushRadioOwnerDeliveries();
    }

    /**
     * @brief Seals new calls and verifies the graph's existing drain conditions.
     * @see SimServiceModule::StopAcceptingAndDrain
     */
    bool StopAcceptingAndDrain() override
    {
        return simModule_->StopAcceptingAndDrain() == SimModule::DrainResult::Drained;
    }

    /** @see SimServiceModule::SetManagerDefaultRole */
    int32_t SetManagerDefaultRole(SimDefaultRole role, int32_t slot) override
    {
        return simModule_->SetManagerDefaultRole(role, slot);
    }

    /** @see SimServiceModule::GetManagerDefaultRoleSlot */
    int32_t GetManagerDefaultRoleSlot(SimDefaultRole role) override
    {
        return simModule_->GetManagerDefaultRoleSlot(role);
    }

    /** @see SimServiceModule::GetManagerDefaultRoleSimId */
    int32_t GetManagerDefaultRoleSimId(SimDefaultRole role, int32_t &simId) override
    {
        return simModule_->GetManagerDefaultRoleSimId(role, simId);
    }

    /** @see SimServiceModule::NotifySimSlotsMapping */
    int32_t NotifySimSlotsMapping(int32_t slot) override
    {
        return simModule_->NotifySimSlotsMapping(slot);
    }

    /** @see SimServiceModule::ForgetSlotAccounts */
    bool ForgetSlotAccounts(SimSlotId slot) override
    {
        return simModule_->ForgetSlotAccounts(slot);
    }

private:
    const SimCoreModuleHandle simModule_;
};
} // namespace

SimServiceModuleCreationResult CreateSimServiceModule(SimCoreModulePorts simPorts,
    SimServiceAssignmentPorts simAssignmentPorts, SimServiceStartup simStartup)
{
    if (simPorts.simAccountStore_ && simStartup.simMetadataProvider_) {
        auto store = std::make_shared<SimServiceAccountStore>(std::move(simPorts.simAccountStore_),
            std::move(simStartup.simMetadataProvider_));
        // The graph retains the complete bundle through the adapter's aliasing handle.
        simPorts.simAccountStore_ = std::shared_ptr<SimAccountStore>(store, &store->simStore_);
    }
    if (!simPorts.simAssignmentStore_ && simAssignmentPorts.simParameters_) {
        auto simStore = std::make_shared<SimServiceAssignmentStore>(std::move(simAssignmentPorts));
        // The alias uses the backend bundle's single control block and points at its borrowing Store member.
        simPorts.simAssignmentStore_ = std::shared_ptr<SimAssignmentStore>(simStore, &simStore->simStore_);
    } else {
        // Let the graph factory report the existing BindHostPorts failure in its normal validation order.
        simPorts.simAssignmentStore_.reset();
    }
    auto simCatalog = std::make_shared<SimSlotCatalog>(std::move(simStartup.simSlots_), simStartup.simCapacity_);
    auto simCreated = CreateCoreSimModule(std::move(simPorts), std::move(simCatalog), simStartup.simAccounts_);
    if (const auto *simFailure = std::get_if<SimModuleInitFailure>(&simCreated)) {
        return *simFailure;
    }
    return SimServiceModuleHandle(std::make_shared<SimServiceModuleBoundary>(
        std::get<SimCoreModuleHandle>(std::move(simCreated))));
}
} // namespace OHOS::Telephony::MultiSim
