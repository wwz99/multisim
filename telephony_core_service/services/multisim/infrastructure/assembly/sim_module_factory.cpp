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
#include "infrastructure/assembly/sim_module.h"
#include "infrastructure/compatibility/api/legacy_sim_facade.h"
#include "role_assignment/primary/primary_execution.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <limits>
#include <set>
#include <utility>

namespace OHOS::Telephony::MultiSim {
namespace {
/**
 * @brief Allocates a process-local, monotonically increasing module epoch component.
 * @return Two-part epoch token, or no value after counter exhaustion.
 * @note Cross-process recovery cannot use this process-local evidence and must establish its own starting token.
 */
std::optional<SimRuntimeEpoch> AllocateEpoch()
{
    static std::atomic<uint64_t> next {1};
    auto current = next.load(std::memory_order_relaxed);
    while (current != std::numeric_limits<uint64_t>::max()) {
        if (next.compare_exchange_weak(current, current + 1, std::memory_order_relaxed)) {
            return SimRuntimeEpoch {0, current};
        }
    }
    return std::nullopt;
}

/**
 * @brief Validates that the host catalog is non-empty, uses non-negative legacy slots, and contains no duplicate slot.
 */
bool ValidCatalog(const SimSlotCatalog &catalog)
{
    std::set<SimSlotId> slots;
    for (const auto &slot : catalog.Slots()) {
        if (slot.simSlot_.simLegacySlotId_ < 0 || !slots.insert(slot.simSlot_).second) {
            return false;
        }
    }
    return !slots.empty();
}
} // namespace

/**
 * @brief Composes the Target Owners and compatibility ports for one module epoch.
 *
 * Topology, session, card, Assignment, and completion objects borrow the instance ports and immutable catalog. Optional
 * MSISDN/EF/PIN runtimes are constructed only when their complete host dependency set is installed. The module object
 * must be shared-owned before any method that calls `shared_from_this()` is entered.
 */
SimModule::SimModule(SimCoreModulePorts ports, std::shared_ptr<const SimSlotCatalog> catalog, SimRuntimeEpoch epoch)
    : simModulePorts_(std::move(ports)), simSlotCatalog_(std::move(catalog)), simRuntimeEpoch_(epoch), simResourceBarrier_(simRuntimeEpoch_),
      simRadioPort_(simResourceBarrier_, *simModulePorts_.simRadio_, {simPrimaryResourceKey_},
          simModulePorts_.simPrimaryWait_ ? SimResourceRadioRuntime::Mode::Execute : SimResourceRadioRuntime::Mode::ObserveOnly),
      simSessionRegistry_(simRuntimeEpoch_),
      simTopologyService_(*simSlotCatalog_, *simModulePorts_.simAccountStore_, simRuntimeEpoch_), simCardObservationRuntime_(*simSlotCatalog_, simSessionRegistry_, simTopologyService_, simRuntimeEpoch_),
      simCardCommandTransport_(simCardObservationRuntime_, simResourceBarrier_, simRuntimeEpoch_),
      simCompletionPort_(*simModulePorts_.simCompletion_, simModulePorts_.simPrimaryHost_.get(), simModulePorts_.simNumberHost_.get(), simModulePorts_.simPinHost_.get(),
          simModulePorts_.simPrimaryWait_.get()),
      simAssignmentService_(std::make_shared<SimAssignmentService>(*simSlotCatalog_, *simModulePorts_.simAssignmentStore_, simRadioPort_,
          *simModulePorts_.simOutput_, simTopologyService_, simCompletionPort_, simRuntimeEpoch_, simModulePorts_.simPrimaryWait_ ?
              SimAssignmentService::SimPrimarySwitchScope::TrackedHost : SimAssignmentService::SimPrimarySwitchScope::DirectPrimaryUpdateOnly)),
      simPrimaryHostLifecycle_(simAssignmentService_, simRadioPort_, *simModulePorts_.simScheduler_, simModulePorts_.simOwnerDispatch_)
{
    for (const auto &slot : simSlotCatalog_->Slots()) {
        (void)simTopologyService_.AcceptSlotAssembly(slot.simSlot_, true);
    }
    simTopologyService_.BindRolePlanner(*simAssignmentService_);
    if (simModulePorts_.simEfIo_) { simEfRecordsRuntime_.emplace(simCardObservationRuntime_, simCardCommandTransport_, *simModulePorts_.simEfIo_); }
    if (simModulePorts_.simPinIo_ && simModulePorts_.simPinHost_ && simModulePorts_.simPrimaryHost_) {
        simPinUnlockRuntime_.emplace(simCardObservationRuntime_, simCardCommandTransport_, *simModulePorts_.simPinIo_, simCompletionPort_);
    }
    simAssignmentService_->BindRetryScheduler(simModulePorts_.simScheduler_);
    simRadioPort_.BindOwnerDispatch(simModulePorts_.simOwnerDispatch_);
    if (simModulePorts_.simNumberHost_ && simModulePorts_.simMsisdn_ && simModulePorts_.simPrimaryHost_) {
        simMsisdnRuntime_.emplace(simCardObservationRuntime_, simCardCommandTransport_, *simModulePorts_.simMsisdn_);
        simSetShowNumberUseCase_.emplace(simTopologyService_, *simMsisdnRuntime_, simCompletionPort_, simRuntimeEpoch_);
        simShowNumberQuery_.emplace(simTopologyService_, *simMsisdnRuntime_, *simModulePorts_.simNumberHost_);
        simMsisdnRuntime_->BindNumberSink(*simSetShowNumberUseCase_);
    }
}

/**
 * @brief Registers all initially observed resource keys and accepts epoch-qualified recovery evidence for each.
 * @return False at the first registration or evidence failure; no synthetic unobserved recovery state is published.
 */
bool SimModule::InitializeResources()
{
    std::set<SimResourceKey> keys {simPrimaryResourceKey_};
    if (simMsisdnRuntime_) {
        for (const auto &slot : simSlotCatalog_->Slots()) {
            if (const auto key = simModulePorts_.simMsisdn_->ResourceFor(slot.simSlot_)) { keys.insert(*key); }
        }
    }
    if (simModulePorts_.simEfIo_) {
        const auto cardKeys = simModulePorts_.simEfIo_->InitialResources();
        keys.insert(cardKeys.begin(), cardKeys.end());
    }
    if (simPinUnlockRuntime_) {
        const auto pinKeys = simModulePorts_.simPinIo_->InitialResources();
        keys.insert(pinKeys.begin(), pinKeys.end());
    }
    auto provider = std::move(simModulePorts_.simInitialEvidence_);
    for (const auto &key : keys) {
        if (!simResourceBarrier_.RegisterForInitialCheck(key)) { return false; }
        const auto evidence = provider(key, simRuntimeEpoch_);
        if (!evidence || !simResourceBarrier_.AcceptInitialRecoveryEvidence(key, *evidence)) { return false; }
    }
    return true;
}

/** @brief Seeds one startup-confirmed session and its exact Account discovery record. */
bool SimModule::SeedAccount(const SimConfirmedSlotAccount &confirmed)
{
    const auto slot = confirmed.simApplication_.simSlot_;
    if (!simSlotCatalog_->Find(slot) || simTopologyService_.FindBinding(slot) || confirmed.simApplication_.simApplicationKey_.empty()) {
        return false;
    }
    const SimSessionRef session {simRuntimeEpoch_, confirmed.simApplication_, confirmed.simGeneration_};
    return simSessionRegistry_.PublishVerifiedSession(session) && simTopologyService_.AcceptSlotAssembly(slot, true) &&
        simTopologyService_.AcceptStoredDiscovery({session, 1, confirmed.simAccount_.simIccid_}, confirmed.simAccount_, confirmed.simStored_);
}

SimReloadResult SimModule::ReloadAccounts(SimAccountReadView view)
{
    const auto call = AdmitModuleCall(SimModuleCallAdmission::NEW_REQUEST);
    if (!call) { return {}; }
    return simTopologyService_.ReloadAccounts(view);
}

std::optional<SimStoredAccountRoleFragment> SimModule::ReadStoredAccountRoles(SimSubscriptionId id,
    SimAccountReadView view) const
{
    return simAssignmentService_->ReadStoredAccountRoles(id, view == SimAccountReadView::Historical);
}

std::optional<SimBindingRef> SimModule::FindBinding(SimSlotId slot) const
{
    return simTopologyService_.FindBinding(slot);
}

std::optional<SimAccountView> SimModule::ReadAccount(SimSubscriptionId subscription, SimAccountReadView view) const
{
    return simTopologyService_.ReadAccount(subscription, view);
}

/**
 * @brief Moves an admitted frame lease into the host queue closure.
 *
 * Admission occurs before `post`; rejection leaves the lease in this call and returns the frame immediately.
 * A successful post transfers the shared lease and task to the queue lambda, which consumes both only when it executes.
 */
bool SimModule::QueueModuleTask(const std::function<bool(std::function<void()>)> &post, std::function<void()> task)
{
    auto call = AdmitModuleCall(SimModuleCallAdmission::NEW_REQUEST);
    if (!call) { return false; }
    const auto lifetime = std::make_shared<SimModuleCallLease>(std::move(*call));
    return post([lifetime, task = std::move(task)]() mutable {
        const auto executing = std::move(lifetime);
        if (!executing) { return; }
        auto work = std::move(task);
        work();
    });
}

int32_t SimModule::SetShowNumber(int32_t slot, const std::u16string &number, SimLegacyCallerRef caller,
    SimLegacyCallbackRef callback)
{
    return QueueNumberEntry({slot}, caller, callback, number);
}

int32_t SimModule::GetShowNumber(int32_t slot, SimLegacyCallerRef caller, SimLegacyCallbackRef callback)
{
    return QueueNumberEntry({slot}, caller, callback, std::nullopt);
}

/**
 * @brief Validates a legacy number operation, retains its callback, and executes it on the installed number queue.
 *
 * The outer call lease covers synchronous admission and queue setup. The queued work receives a second lease so the
 * module remains alive through execution. A rejected post releases the retained callback and reports unavailable.
 */
int32_t SimModule::QueueNumberEntry(SimSlotId slot, SimLegacyCallerRef caller, SimLegacyCallbackRef callback,
    const std::optional<std::u16string> &number)
{
    if (!simModulePorts_.simPrimaryHost_) { return -1; }
    const auto call = AdmitModuleCall(SimModuleCallAdmission::NEW_REQUEST);
    if (!call) { return simModulePorts_.simPrimaryHost_->PrimaryError(SimLegacyPrimaryError::Unavailable); }
    const auto checked = SimLegacyFacade::CheckNumberEntry(slot, caller, callback, number.has_value(),
        simShowNumberQuery_.has_value(), *simModulePorts_.simPrimaryHost_);
    if (checked != 0) { return checked; }
    const auto errors = SimLegacyFacade::NumberErrors(*simModulePorts_.simPrimaryHost_);
    const auto receiver = simModulePorts_.simNumberHost_->RetainNumberCallback(callback);
    if (!receiver) { return errors.simUnavailable_; }
    // Capture the retained callback and a value snapshot; no asynchronous closure borrows stack command state.
    const auto post = [this](auto task) { return simModulePorts_.simNumberHost_->PostNumberTask(std::move(task)); };
    if (!QueueModuleTask(post, [this, post, slot, receiver = *receiver, number, errors] {
        if (number) {
            const SimCompletionPlan plan {SimCallbackCompletionRoute {receiver}, true};
            if (!simSlotCatalog_->Find(slot)) {
                simCompletionPort_.CompleteShowNumber({plan, errors.simUnavailable_, SimEffectKnowledge::NotSent, {}});
            } else {
                simSetShowNumberUseCase_->StartAtExecutionPoint({{slot}, *number, plan}, errors);
            }
            return;
        }
        SimShowNumberRead result {{}, SimNumberSource::Empty, errors.simUnavailable_};
        if (simSlotCatalog_->Find(slot)) {
            result = simShowNumberQuery_->QueryWithConditionalBackwrite(
                {slot}, errors, [this, post](SimNumberBackwrite backwrite) {
                    QueueModuleTask(post, [this, backwrite = std::move(backwrite)] {
                        simShowNumberQuery_->RunIndependentBackwrite(backwrite);
                    });
                });
        }
        simModulePorts_.simNumberHost_->TransferOriginalNumberRead(receiver, result);
    })) {
        simModulePorts_.simNumberHost_->ReleaseNumberCallback(*receiver);
        return errors.simUnavailable_;
    }
    return 0;
}

/** @brief Validates MSISDN transport identity before admitting existing-operation completion. */
bool SimModule::AcceptMsisdnEvidence(const SimMsisdnTransportEvidence &evidence)
{
    if (!simMsisdnRuntime_ || evidence.simTicket_.simStep_.simRequest_.simOwner_ != SimRequestOwner::ShowNumber ||
        evidence.simTicket_.simKind_ != SimCardCommandKind::WriteMsisdn) { return false; }
    const auto call = AdmitModuleCall(SimModuleCallAdmission::EXISTING_OPERATION_COMPLETION);
    if (!call) { return false; }
    return simCardCommandTransport_.AcceptEvidence(evidence);
}

std::optional<SimRequestId> SimModule::LoadIccid(const SimSessionRef &session)
{
    if (!simEfRecordsRuntime_) { return std::nullopt; }
    const auto call = AdmitModuleCall(SimModuleCallAdmission::NEW_REQUEST);
    if (!call) { return std::nullopt; }
    return simEfRecordsRuntime_->Load(session, SimEfField::Iccid);
}

bool SimModule::RefreshIccid(const SimSessionRef &session)
{
    if (!simEfRecordsRuntime_) { return false; }
    const auto call = AdmitModuleCall(SimModuleCallAdmission::NEW_REQUEST);
    if (!call) { return false; }
    return simEfRecordsRuntime_->Refresh(session, SimEfField::Iccid);
}

std::optional<SimIccidRecords> SimModule::ReadIccidRecords(const SimSessionRef &session)
{
    if (!simEfRecordsRuntime_) { return std::nullopt; }
    const auto call = AdmitModuleCall(SimModuleCallAdmission::NEW_REQUEST);
    if (!call) { return std::nullopt; }
    return simEfRecordsRuntime_->ReadIccid(session);
}

bool SimModule::AcceptIccidIoEvidence(const SimCardCommandEvidence &evidence)
{
    return AcceptEfIoEvidence(evidence, SimCardCommandKind::ReadIccid);
}

std::optional<SimRequestId> SimModule::LoadGid1(const SimSessionRef &session)
{
    if (!simEfRecordsRuntime_) { return std::nullopt; }
    const auto call = AdmitModuleCall(SimModuleCallAdmission::NEW_REQUEST);
    if (!call) { return std::nullopt; }
    return simEfRecordsRuntime_->Load(session, SimEfField::Gid1);
}

bool SimModule::RefreshGid1(const SimSessionRef &session)
{
    if (!simEfRecordsRuntime_) { return false; }
    const auto call = AdmitModuleCall(SimModuleCallAdmission::NEW_REQUEST);
    if (!call) { return false; }
    return simEfRecordsRuntime_->Refresh(session, SimEfField::Gid1);
}

std::optional<std::string> SimModule::ReadGid1Records(const SimSessionRef &session)
{
    if (!simEfRecordsRuntime_) { return std::nullopt; }
    const auto call = AdmitModuleCall(SimModuleCallAdmission::NEW_REQUEST);
    if (!call) { return std::nullopt; }
    return simEfRecordsRuntime_->ReadGid1(session);
}

bool SimModule::AcceptGid1IoEvidence(const SimCardCommandEvidence &evidence)
{
    return AcceptEfIoEvidence(evidence, SimCardCommandKind::ReadGid1);
}

std::optional<SimRequestId> SimModule::LoadImsi(const SimSessionRef &session)
{
    if (!simEfRecordsRuntime_) { return std::nullopt; }
    const auto call = AdmitModuleCall(SimModuleCallAdmission::NEW_REQUEST);
    if (!call) { return std::nullopt; }
    return simEfRecordsRuntime_->Load(session, SimEfField::Imsi);
}

bool SimModule::RefreshImsi(const SimSessionRef &session)
{
    if (!simEfRecordsRuntime_) { return false; }
    const auto call = AdmitModuleCall(SimModuleCallAdmission::NEW_REQUEST);
    if (!call) { return false; }
    return simEfRecordsRuntime_->Refresh(session, SimEfField::Imsi);
}

std::optional<std::string> SimModule::ReadImsiRecords(const SimSessionRef &session)
{
    if (!simEfRecordsRuntime_) { return std::nullopt; }
    const auto call = AdmitModuleCall(SimModuleCallAdmission::NEW_REQUEST);
    if (!call) { return std::nullopt; }
    return simEfRecordsRuntime_->ReadImsi(session);
}

std::optional<std::string> SimModule::ReadImsiMcc(const SimSessionRef &session)
{
    if (!simEfRecordsRuntime_) { return std::nullopt; }
    const auto call = AdmitModuleCall(SimModuleCallAdmission::NEW_REQUEST);
    if (!call) { return std::nullopt; }
    return simEfRecordsRuntime_->ReadImsiMcc(session);
}

std::optional<std::string> SimModule::ReadImsiMnc(const SimSessionRef &session)
{
    if (!simEfRecordsRuntime_) { return std::nullopt; }
    const auto call = AdmitModuleCall(SimModuleCallAdmission::NEW_REQUEST);
    if (!call) { return std::nullopt; }
    return simEfRecordsRuntime_->ReadImsiMnc(session);
}

/**
 * @brief Accepts IMSI evidence and emits the legacy load notification only after a decoded IMSI is available.
 */
bool SimModule::AcceptImsiIoEvidence(const SimCardCommandEvidence &evidence)
{
    const bool accepted = AcceptEfIoEvidence(evidence, SimCardCommandKind::ReadImsi);
    if (accepted && simEfRecordsRuntime_ &&
        simEfRecordsRuntime_->ReadImsi(evidence.simTicket_.simSession_)) {
        simCompletionPort_.NotifyImsiLoaded(evidence.simTicket_.simSession_);
    }
    return accepted;
}

/** @brief Admits EF read evidence only for the expected LocalCard command kind and runtime. */
bool SimModule::AcceptEfIoEvidence(const SimCardCommandEvidence &evidence, SimCardCommandKind kind)
{
    if (!simEfRecordsRuntime_ || evidence.simTicket_.simStep_.simRequest_.simOwner_ != SimRequestOwner::LocalCard ||
        evidence.simTicket_.simKind_ != kind) { return false; }
    const auto call = AdmitModuleCall(SimModuleCallAdmission::EXISTING_OPERATION_COMPLETION);
    if (!call) { return false; }
    return simCardCommandTransport_.AcceptEvidence(evidence);
}

int32_t SimModule::UnlockPin(int32_t slot, const std::u16string &pin, SimLegacyCallerRef caller,
    SimLegacyCallbackRef callback)
{
    return QueuePinEntry({slot}, pin, nullptr, caller, callback);
}

int32_t SimModule::UnlockPuk(int32_t slot, const std::u16string &newPin, const std::u16string &puk,
    SimLegacyCallerRef caller, SimLegacyCallbackRef callback)
{
    return QueuePinEntry({slot}, newPin, &puk, caller, callback);
}

/**
 * @brief Validates and queues a legacy PIN or PUK operation while preserving original callback retention semantics.
 * @param[in] puk Optional PUK snapshot; null selects the PIN path.
 * @note The closure copies the sensitive inputs by value and does not retain the caller stack borrow.
 */
int32_t SimModule::QueuePinEntry(SimSlotId slot, const std::u16string &pin, const std::u16string *puk,
    SimLegacyCallerRef caller, SimLegacyCallbackRef callback)
{
    if (!simModulePorts_.simPrimaryHost_) { return -1; }
    auto &host = *simModulePorts_.simPrimaryHost_;
    const auto unavailable = host.PrimaryError(SimLegacyPrimaryError::Unavailable);
    const auto call = AdmitModuleCall(SimModuleCallAdmission::NEW_REQUEST);
    if (!call) { return unavailable; }
    if (!host.IsSystemCaller(caller)) { return host.PrimaryError(SimLegacyPrimaryError::NonSystemCaller); }
    if (!host.CanSetTelephonyState(caller)) { return host.PrimaryError(SimLegacyPrimaryError::PermissionDenied); }
    if (!simPinUnlockRuntime_ || callback.simToken_ == 0) { return unavailable; }
    if (!simSlotCatalog_->Find(slot) || !host.SupportsPrimarySlot(slot)) {
        return host.PrimaryError(SimLegacyPrimaryError::InvalidSlot);
    }
    const auto receiver = simModulePorts_.simPinHost_->RetainPinCallback(callback);
    if (!receiver) { return unavailable; }
    if (!QueueModuleTask([this](auto task) { return simModulePorts_.simPinHost_->PostPinTask(std::move(task)); },
        [this, slot, pin, puk = puk ? std::make_optional(*puk) : std::nullopt, receiver = *receiver] {
            if (puk) {
                simPinUnlockRuntime_->UnlockPuk(slot, pin, *puk, receiver);
            } else {
                simPinUnlockRuntime_->Unlock(slot, pin, receiver);
            }
        })) {
        simModulePorts_.simPinHost_->ReleasePinCallback(*receiver);
        return unavailable;
    }
    return 0;
}

bool SimModule::ObservePinLocked(const SimSessionRef &session)
{
    const auto call = AdmitModuleCall(SimModuleCallAdmission::NEW_REQUEST);
    if (!call) { return false; }
    return simCardObservationRuntime_.ObservePinLocked(session);
}

/** @see SimModule::ReadPhysicalState */
std::optional<SimPublicCardState> SimModule::ReadPhysicalState(SimSlotId slot)
{
    const auto call = AdmitModuleCall(SimModuleCallAdmission::NEW_REQUEST);
    if (!call) { return std::nullopt; }
    return simCardObservationRuntime_.ReadPhysicalState(slot);
}

/** @see SimModule::RefreshProtocolCards */
void SimModule::RefreshProtocolCards(const SimStepRef &origin)
{
    for (const auto &endpoint : simSlotCatalog_->Slots()) {
        if (endpoint.simKind_ != SimEndpointKind::Physical) { continue; }
        auto call = AdmitModuleCall(SimModuleCallAdmission::NEW_REQUEST);
        if (!call) { return; }
        auto accept = simCardObservationRuntime_.PrepareStatusRead(endpoint.simSlot_);
        if (!accept) { continue; }
        // Copies held by the transport share one module frame. Release it on the first terminal
        // reply, including rejection, even if the host retains a duplicate callback.
        auto lease = std::make_shared<std::optional<SimModuleCallLease>>(std::move(call));
        auto claimed = std::make_shared<std::atomic<bool>>(false);
        SimStatusReply reply = [lease, claimed, accept = std::move(accept)](
            std::optional<SimPhysicalIccStatus> status, SimPhysicalCardType type) {
            if (claimed->exchange(true)) { return; }
            if (status) { accept(*status, type); }
            lease->reset();
        };
        if (!simModulePorts_.simGetSimStatus_(origin, endpoint.simSlot_, reply)) {
            reply(std::nullopt, SimPhysicalCardType::Unknown);
        }
    }
}

std::optional<SimCardLockState> SimModule::ReadLockState(const SimSessionRef &session)
{
    const auto call = AdmitModuleCall(SimModuleCallAdmission::NEW_REQUEST);
    if (!call) { return std::nullopt; }
    return simCardObservationRuntime_.ReadLockState(session);
}

bool SimModule::AcceptPinIoEvidence(const SimCardCommandEvidence &evidence)
{
    if (!simPinUnlockRuntime_ || evidence.simTicket_.simStep_.simRequest_.simOwner_ != SimRequestOwner::LocalCard ||
        (evidence.simTicket_.simKind_ != SimCardCommandKind::UnlockPin &&
            evidence.simTicket_.simKind_ != SimCardCommandKind::UnlockPuk)) { return false; }
    const auto call = AdmitModuleCall(SimModuleCallAdmission::EXISTING_OPERATION_COMPLETION);
    if (!call) { return false; }
    return simCardCommandTransport_.AcceptEvidence(evidence);
}

/**
 * @brief Applies legacy IMS preference write validation and delegates the Store-capable operation to Account Topology.
 * @note The captured completion plan is executed by the Owner; the lambda does not acquire completion ownership itself.
 */
int32_t SimModule::SaveImsSwitch(int32_t slot, int32_t preference)
{
    if (!simModulePorts_.simPrimaryHost_) { return -1; }
    const auto call = AdmitModuleCall(SimModuleCallAdmission::NEW_REQUEST);
    if (!call) { return simModulePorts_.simPrimaryHost_->PrimaryError(SimLegacyPrimaryError::Unavailable); }
    return SimLegacyFacade::SaveImsSwitch({slot}, *simSlotCatalog_, *simModulePorts_.simPrimaryHost_, simCompletionPort_,
        [&](const SimCompletionPlan &plan) { return simTopologyService_.SaveImsPreference({{slot}}, preference, plan); });
}

int32_t SimModule::QueryImsSwitch(int32_t slot, int32_t &preference)
{
    if (!simModulePorts_.simPrimaryHost_) { return -1; }
    const auto call = AdmitModuleCall(SimModuleCallAdmission::NEW_REQUEST);
    if (!call) { return simModulePorts_.simPrimaryHost_->PrimaryError(SimLegacyPrimaryError::Unavailable); }
    return SimLegacyFacade::QueryImsSwitch({slot}, *simSlotCatalog_, *simModulePorts_.simPrimaryHost_,
        [&] { return simTopologyService_.QueryImsPreference({{slot}}, preference); });
}

int32_t SimModule::SetShowName(int32_t slot, const std::u16string &name, SimLegacyCallerRef caller)
{
    if (!simModulePorts_.simPrimaryHost_) { return -1; }
    const auto call = AdmitModuleCall(SimModuleCallAdmission::NEW_REQUEST);
    if (!call) { return simModulePorts_.simPrimaryHost_->PrimaryError(SimLegacyPrimaryError::Unavailable); }
    return SimLegacyFacade::SetShowName({slot}, caller, *simSlotCatalog_, *simModulePorts_.simPrimaryHost_, simCompletionPort_,
        [this](SimSlotId target) { return simCardObservationRuntime_.HasVerifiedCard(target); },
        [&](const SimCompletionPlan &plan) { return simTopologyService_.SetDisplayName({{slot}}, name, plan); });
}

int32_t SimModule::GetShowName(int32_t slot, std::u16string &name, SimLegacyCallerRef caller)
{
    if (!simModulePorts_.simPrimaryHost_) { return -1; }
    const auto call = AdmitModuleCall(SimModuleCallAdmission::NEW_REQUEST);
    if (!call) { return simModulePorts_.simPrimaryHost_->PrimaryError(SimLegacyPrimaryError::Unavailable); }
    return SimLegacyFacade::GetShowName({slot}, caller, *simSlotCatalog_, *simModulePorts_.simPrimaryHost_, name,
        [this](SimSlotId target) { return simCardObservationRuntime_.HasVerifiedCard(target); },
        [&] { return simTopologyService_.ReadAccountAtSlot({{slot}}); });
}

int32_t SimModule::SetSimLabelIndexByIccId(const std::string &iccid, int32_t label)
{
    if (!simModulePorts_.simPrimaryHost_) { return -1; }
    const auto call = AdmitModuleCall(SimModuleCallAdmission::NEW_REQUEST);
    if (!call) { return simModulePorts_.simPrimaryHost_->PrimaryError(SimLegacyPrimaryError::Unavailable); }
    return SimLegacyFacade::SetSimLabelIndexByIccId(*simModulePorts_.simPrimaryHost_, simCompletionPort_,
        [&](const SimCompletionPlan &plan) { return simTopologyService_.SetSimLabel(iccid, label, plan); });
}

bool SimModule::ReconcileAccountMetadata(const SimAccountMetadataOperation &operation)
{
    const auto call = AdmitModuleCall(SimModuleCallAdmission::EXISTING_OPERATION_COMPLETION);
    if (!call) { return false; }
    return simTopologyService_.ReconcileMetadata(operation);
}

SimAssignmentView SimModule::ReadAssignment() const
{
    return simAssignmentService_->ReadLegacyAssignment();
}

std::optional<SimAssignmentService::SimPrimaryProjectionReceipt> SimModule::ReadPrimaryProjectionReceipt() const
{
    return simAssignmentService_->ReadPrimaryProjectionReceipt();
}

std::optional<SimResourceState> SimModule::ReadPrimaryResourceState() const
{
    return simResourceBarrier_.ReadState(simPrimaryResourceKey_);
}

/**
 * @brief Serializes the single Primary frame with Stop and outstanding tracked-parameter reconciliation.
 *
 * New Primary work requires an accepting module and no projection receipt. Reconciliation requires that receipt and
 * remains legal after Stop until drain completion. The lock guard owns only the registry decision; the returned lease's
 * `shared_from_this()` owner keeps the module alive through frame return.
 */
std::optional<SimModule::SimModuleCallLease> SimModule::AdmitPrimaryCall(
    SimPrimaryCallAdmission simPrimaryCallAdmission)
{
    std::unique_lock<std::mutex> admissionLock(simModuleAdmissionMutex_);
    const bool reconciliation = simPrimaryCallAdmission == SimPrimaryCallAdmission::TRACKED_PARAMETER_RECONCILIATION;
    if (simModuleDrainCompleted_ || (!reconciliation && simManualPrimaryReserved_->load(std::memory_order_acquire))) {
        return std::nullopt;
    }
    const bool automaticFrame = simAutomaticPrimaryThread_ && *simAutomaticPrimaryThread_ != std::this_thread::get_id();
    const bool unframedWork = !simActivePrimaryCallFrameId_ &&
        simPrimaryCallAdmission == SimPrimaryCallAdmission::MANUAL_MANAGER && HasOutstandingPrimaryWork();
    if (simAcceptingNewModuleCalls_ && simPrimaryCallAdmission == SimPrimaryCallAdmission::MANUAL_MANAGER &&
        (automaticFrame || unframedWork) && !WaitForManualPrimaryAdmission(admissionLock)) {
        return std::nullopt;
    }
    if (simModuleDrainCompleted_ || simActivePrimaryCallFrameId_ ||
        simNextModuleCallFrameId_ == std::numeric_limits<uint64_t>::max()) {
        return std::nullopt;
    }
    const bool hasOutstandingPrimaryProjectionReceipt = simAssignmentService_->ReadPrimaryProjectionReceipt().has_value();
    if (reconciliation ? !hasOutstandingPrimaryProjectionReceipt :
        (!simAcceptingNewModuleCalls_ || hasOutstandingPrimaryProjectionReceipt)) {
        return std::nullopt;
    }
    simActivePrimaryCallFrameId_ = simNextModuleCallFrameId_++;
    if (simPrimaryCallAdmission == SimPrimaryCallAdmission::AUTOMATIC_MANAGER) {
        simAutomaticPrimaryThread_ = std::this_thread::get_id();
    }
    if (simModuleDrainVerificationInProgress_) {
        simModuleCallAdmittedDuringDrainVerification_ = true;
    }
    return SimModuleCallLease {shared_from_this(), *simActivePrimaryCallFrameId_, true};
}

/** @see SimModule::WaitForManualPrimaryAdmission */
bool SimModule::WaitForManualPrimaryAdmission(std::unique_lock<std::mutex> &admissionLock)
{
    simManualPrimaryReserved_->store(true, std::memory_order_release);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(LEGACY_ORDINARY_PRIMARY_WAIT_MS);
    bool ready = false;
    while (simAcceptingNewModuleCalls_ && std::chrono::steady_clock::now() < deadline) {
        if (!simActivePrimaryCallFrameId_ && !HasOutstandingPrimaryWork()) {
            ready = true;
            break;
        }
        // Frame return and Stop wake immediately. Scheduler-owned reconciliation may finish without a Module frame.
        const auto nextCheck = simActivePrimaryCallFrameId_ ? deadline :
            std::min(deadline, std::chrono::steady_clock::now() + std::chrono::milliseconds(25));
        simPrimaryAdmissionChanged_.wait_until(admissionLock, nextCheck);
    }
    // The lock stays held until the manual lease is registered, so background admission cannot overtake this caller.
    simManualPrimaryReserved_->store(false, std::memory_order_release);
    return ready;
}

/** @see SimModule::HasOutstandingPrimaryWork */
bool SimModule::HasOutstandingPrimaryWork() const
{
    const auto effects = simAssignmentService_->ReadPrimaryCloseEffects();
    return effects.simDevice_ || effects.HasBusinessEffects() || !simRadioPort_.DeviceResourcesDrained();
}

/** @see SimModule::SetPrimarySlotId */
int32_t SimModule::SetPrimarySlotId(int32_t slot, SimLegacyCallerRef caller)
{
    return RunPrimarySlotSwitch(slot, caller, /* isUserSet = */ true);
}

/** @see SimModule::SetManagerPrimarySlotId */
int32_t SimModule::SetManagerPrimarySlotId(int32_t slot, bool isUserSet)
{
    return RunPrimarySlotSwitch(slot, std::nullopt, isUserSet, SimPrimaryCallAdmission::AUTOMATIC_MANAGER);
}

/** @see SimModule::SetManualManagerPrimarySlotId */
int32_t SimModule::SetManualManagerPrimarySlotId(int32_t slot)
{
    return RunPrimarySlotSwitch(slot, std::nullopt, /* isUserSet = */ true, SimPrimaryCallAdmission::MANUAL_MANAGER);
}

/** @see SimModule::HasManagerSimCard */
int32_t SimModule::HasManagerSimCard(int32_t slot, bool &hasCard)
{
    const auto call = AdmitModuleCall(SimModuleCallAdmission::NEW_REQUEST);
    if (!simModulePorts_.simPrimaryHost_) {
        return -1;
    }
    if (!call || !simSlotCatalog_->Find({slot})) {
        return simModulePorts_.simPrimaryHost_->PrimaryError(SimLegacyPrimaryError::Unavailable);
    }
    if (simCardObservationRuntime_.HasVerifiedCard({slot})) {
        hasCard = true;
    }
    return 0;
}

/** @see SimModule::IsManagerSimActive */
bool SimModule::IsManagerSimActive(int32_t slot)
{
    const auto call = AdmitModuleCall(SimModuleCallAdmission::NEW_REQUEST);
    if (!call) {
        return false;
    }
    const auto account = simTopologyService_.ReadAccountAtSlot({{slot}});
    return account && account->simActiveProjection_;
}

/** @see SimModule::RunPrimarySlotSwitch */
int32_t SimModule::RunPrimarySlotSwitch(int32_t slot, std::optional<SimLegacyCallerRef> caller, bool isUserSet,
    SimPrimaryCallAdmission admission)
{
    if (!simModulePorts_.simPrimaryHost_) { return -1; }
    // Preserve the original Binding across the wait. Assignment compares it against current topology again before effects.
    const auto original = admission == SimPrimaryCallAdmission::MANUAL_MANAGER ?
        simTopologyService_.ReadPrimaryTarget({slot}) : std::nullopt;
    const auto call = AdmitPrimaryCall(admission);
    if (!call) { return simModulePorts_.simPrimaryHost_->PrimaryError(SimLegacyPrimaryError::Unavailable); }
    std::function<bool(SimRequestId, uint64_t)> timeout;
    if (simModulePorts_.simPrimaryWait_) {
        timeout = [this](SimRequestId request, uint64_t elapsed) {
            return AcceptPrimarySwitchTimeout(request, elapsed);
        };
    }
    // Both synchronous callbacks borrow this graph while the exclusive lease is in scope.
    return SimLegacyFacade::SetPrimarySlotId({slot}, caller, isUserSet, *simSlotCatalog_,
        *simModulePorts_.simPrimaryHost_, simTopologyService_, simCompletionPort_,
        [this](SimSlotId target) { return simCardObservationRuntime_.HasVerifiedCard(target); },
        [this, admission, &original](const SimSwitchPrimaryCommand &command) {
            auto qualifiedCommand = command;
            if (admission == SimPrimaryCallAdmission::AUTOMATIC_MANAGER) {
                // The Owner consults this lock-free ingress signal only before a new attempt.
                qualifiedCommand.simManualAdmissionReserved_ = simManualPrimaryReserved_;
            }
            if (admission == SimPrimaryCallAdmission::MANUAL_MANAGER) {
                qualifiedCommand.simExpectedBinding_ = original && original->simActive_ ?
                    std::make_optional(original->simBinding_) : std::nullopt;
            }
            const auto request = StartLegacyPrimarySwitch(*simAssignmentService_, qualifiedCommand);
            return SimLegacyFacade::PrimaryStart {request, simAssignmentService_->ReadLegacyPrimaryWaitBudget(request)};
        }, timeout);
}

int32_t SimModule::SetDefaultCellularDataSlotId(int32_t slot, SimLegacyCallerRef caller)
{
    if (!simModulePorts_.simPrimaryHost_) { return -1; }
    const auto call = AdmitModuleCall(SimModuleCallAdmission::NEW_REQUEST);
    if (!call) { return simModulePorts_.simPrimaryHost_->PrimaryError(SimLegacyPrimaryError::Unavailable); }
    return SimLegacyFacade::SetDefaultCellularDataSlotId({slot}, caller, *simSlotCatalog_, *simModulePorts_.simPrimaryHost_, simTopologyService_,
        simCompletionPort_, *simAssignmentService_, [this](SimSlotId target) { return simCardObservationRuntime_.HasVerifiedCard(target); });
}

int32_t SimModule::SetDefaultVoiceSlotId(int32_t slot, SimLegacyCallerRef caller)
{
    return SetDefaultCallMessageRole(SimDefaultRole::Voice, slot, caller);
}

int32_t SimModule::SetDefaultSmsSlotId(int32_t slot, SimLegacyCallerRef caller)
{
    return SetDefaultCallMessageRole(SimDefaultRole::Sms, slot, caller);
}

/** @see SimModule::SetManagerDefaultRole */
int32_t SimModule::SetManagerDefaultRole(SimDefaultRole role, int32_t slot)
{
    auto *host = simModulePorts_.simPrimaryHost_.get();
    if (!host) {
        return -1;
    }
    const auto call = AdmitModuleCall(SimModuleCallAdmission::NEW_REQUEST);
    if (!call || !simModulePorts_.simManagerRolePreferences_) {
        return host->PrimaryError(SimLegacyPrimaryError::Unavailable);
    }
    if (role != SimDefaultRole::Data && role != SimDefaultRole::Voice && role != SimDefaultRole::Sms) {
        return host->PrimaryError(SimLegacyPrimaryError::InvalidArgument);
    }
    const auto slotCount = simSlotCatalog_->Capacities().simConfigured_.value_or(0);
    const int32_t firstSlot = role == SimDefaultRole::Data ? 0 : -1;
    if (slot < firstSlot || (slot >= 0 && static_cast<uint32_t>(slot) >= slotCount)) {
        return host->PrimaryError(SimLegacyPrimaryError::InvalidSlot);
    }
    return AssignManagerRole(role, {slot}, *host);
}

/** @see SimModule::AssignManagerRole */
int32_t SimModule::AssignManagerRole(SimDefaultRole role, SimSlotId slot, SimLegacyPrimaryHostPort &host)
{
    std::optional<SimBindingRef> binding;
    if (slot.simLegacySlotId_ == -1) {
        const auto &slots = simSlotCatalog_->Slots();
        const bool hasAccounts = std::any_of(slots.begin(), slots.end(), [this](const auto &candidate) {
            return simTopologyService_.FindBinding(candidate.simSlot_).has_value();
        });
        if (!hasAccounts) {
            return host.PrimaryError(SimLegacyPrimaryError::NoCard);
        }
    } else {
        if (role != SimDefaultRole::Data && !simCardObservationRuntime_.HasVerifiedCard(slot)) {
            return host.PrimaryError(SimLegacyPrimaryError::NoCard);
        }
        const auto target = simTopologyService_.ReadPrimaryTarget(slot);
        if (role != SimDefaultRole::Data && (!target || !target->simActive_)) {
            return host.PrimaryError(SimLegacyPrimaryError::InactiveCard);
        }
        if (target && (role != SimDefaultRole::Data || target->simBinding_.simSubscription_.simLegacySimId_ > 0)) {
            binding = target->simBinding_;
        }
    }
    const auto waiter = simCompletionPort_.RetainRoleWaiter();
    if (!waiter) {
        return host.PrimaryError(SimLegacyPrimaryError::Failed);
    }
    // The existing completion route delivers the Account notification once, only on success.
    const SimCompletionPlan completion {SimSynchronousCompletionRoute {*waiter}, true};
    const SimSetRoleCommand command {
        role, binding ? std::make_optional(binding->simSubscription_) : std::nullopt, slot};
    simAssignmentService_->SetDefaultRole(command, binding, completion, SimRoleIngress::CORE_MANAGER);
    switch (static_cast<SimLegacyRoleResult>(simCompletionPort_.TakeRoleResult(*waiter).value_or(-1))) {
        case SimLegacyRoleResult::Success:
            return 0;
        case SimLegacyRoleResult::StoreFailed:
            return host.PrimaryError(SimLegacyPrimaryError::DatabaseWriteFailed);
        case SimLegacyRoleResult::PublicationFailed:
            return host.PrimaryError(SimLegacyPrimaryError::BroadcastFailed);
        case SimLegacyRoleResult::Failed:
            return host.PrimaryError(SimLegacyPrimaryError::Failed);
    }
    return host.PrimaryError(SimLegacyPrimaryError::Failed);
}

/** @see SimModule::GetManagerDefaultRoleSlot */
int32_t SimModule::GetManagerDefaultRoleSlot(SimDefaultRole role)
{
    const auto call = AdmitModuleCall(SimModuleCallAdmission::NEW_REQUEST);
    auto *host = simModulePorts_.simPrimaryHost_.get();
    if (!host) {
        return -1;
    }
    if (!call || !simModulePorts_.simManagerRolePreferences_) {
        return host->PrimaryError(SimLegacyPrimaryError::Unavailable);
    }
    if (role != SimDefaultRole::Data && role != SimDefaultRole::Voice && role != SimDefaultRole::Sms) {
        return host->PrimaryError(SimLegacyPrimaryError::InvalidArgument);
    }
    return simSlotCatalog_->Capacities().simConfigured_ == 1 ? 0 :
        simAssignmentService_->ReadManagerRoleSlot(role).simLegacySlotId_;
}

/** @see SimModule::GetManagerDefaultRoleSimId */
int32_t SimModule::GetManagerDefaultRoleSimId(SimDefaultRole role, int32_t &simId)
{
    const auto call = AdmitModuleCall(SimModuleCallAdmission::NEW_REQUEST);
    auto *host = simModulePorts_.simPrimaryHost_.get();
    if (!host) {
        return -1;
    }
    if (!call || !simModulePorts_.simManagerRolePreferences_) {
        return host->PrimaryError(SimLegacyPrimaryError::Unavailable);
    }
    if (role != SimDefaultRole::Data && role != SimDefaultRole::Voice && role != SimDefaultRole::Sms) {
        return host->PrimaryError(SimLegacyPrimaryError::InvalidArgument);
    }
    const auto slot = simAssignmentService_->ReadManagerRoleSlot(role);
    const auto facts = simCardObservationRuntime_.HasVerifiedCard(slot) ?
        simTopologyService_.ReadPrimaryTarget(slot) : std::nullopt;
    const auto currentSimId = facts ? facts->simBinding_.simSubscription_.simLegacySimId_ : -1;
    if (role == SimDefaultRole::Data && currentSimId <= 0) {
        const auto error = slot.simLegacySlotId_ < 0 ? SimLegacyPrimaryError::NoCard : SimLegacyPrimaryError::Failed;
        return host->PrimaryError(error);
    }
    simId = currentSimId > 0 ? currentSimId : -1;
    return 0;
}

/**
 * @brief Admits the Voice/SMS entry and delegates legacy and role logic to compatibility/Owner code.
 */
int32_t SimModule::SetDefaultCallMessageRole(SimDefaultRole role, int32_t slot, SimLegacyCallerRef caller)
{
    if (!simModulePorts_.simPrimaryHost_) { return -1; }
    const auto call = AdmitModuleCall(SimModuleCallAdmission::NEW_REQUEST);
    if (!call) { return simModulePorts_.simPrimaryHost_->PrimaryError(SimLegacyPrimaryError::Unavailable); }
    return SimLegacyFacade::SetDefaultCallMessageRole(role, {slot}, caller, *simSlotCatalog_, *simModulePorts_.simPrimaryHost_,
        simTopologyService_, simCompletionPort_, *simAssignmentService_, [this](SimSlotId target) { return simCardObservationRuntime_.HasVerifiedCard(target); });
}

std::optional<SimRoleProviderEvidence> SimModule::ReadRoleProviderReceipt(SimDefaultRole role) const
{
    return simAssignmentService_->ReadRoleProviderReceipt(role);
}

bool SimModule::ReconcileRoleProvider(const SimRoleProviderOperation &operation)
{
    const auto call = AdmitModuleCall(SimModuleCallAdmission::EXISTING_OPERATION_COMPLETION);
    if (!call) { return false; }
    return simAssignmentService_->ReconcileRoleProvider(operation);
}

std::optional<SimTrackedParameterEvidence> SimModule::ReadDataParameterReceipt() const
{
    return simAssignmentService_->ReadDataParameterReceipt();
}

bool SimModule::ReconcileDataParameter(const SimTrackedParameterOperation &operation)
{
    const auto call = AdmitModuleCall(SimModuleCallAdmission::EXISTING_OPERATION_COMPLETION);
    if (!call) { return false; }
    const auto receipt = simAssignmentService_->ReadDataParameterReceipt();
    return receipt && receipt->simOperation_ == operation &&
        simAssignmentService_->ReconcileTrackedParameter(operation);
}

std::optional<SimRequestId> SimModule::StartPrimarySwitch(const SimSwitchPrimaryCommand &command)
{
    const auto call = AdmitPrimaryCall(SimPrimaryCallAdmission::NEW_REQUEST);
    if (!call) { return std::nullopt; }
    return simAssignmentService_->StartPrimarySwitch(command);
}

bool SimModule::AcceptRadioDeviceResult(const SimRadioDeviceResult &result)
{
    if (!simModulePorts_.simPrimaryWait_) { return false; }
    const auto call = AdmitModuleCall(SimModuleCallAdmission::EXISTING_OPERATION_COMPLETION);
    if (!call) { return false; }
    return simRadioPort_.AcceptDeviceResult(result);
}

bool SimModule::AcceptRadioProtocolRoundRecovery(const SimRadioProtocolRoundRecovery &evidence)
{
    if (!simModulePorts_.simPrimaryWait_) { return false; }
    const auto call = AdmitModuleCall(SimModuleCallAdmission::EXISTING_OPERATION_COMPLETION);
    if (!call) { return false; }
    return simRadioPort_.RecoverProtocolRound(evidence);
}

bool SimModule::AcceptPrimarySwitchTimeout(SimRequestId request, uint64_t elapsedMilliseconds)
{
    if (!simModulePorts_.simPrimaryWait_) { return false; }
    const auto call = AdmitModuleCall(SimModuleCallAdmission::EXISTING_OPERATION_COMPLETION);
    if (!call) { return false; }
    return simAssignmentService_->AcceptPrimarySwitchTimeout(request, elapsedMilliseconds);
}

bool SimModule::FlushRadioOwnerDeliveries()
{
    if (!simModulePorts_.simPrimaryWait_) { return false; }
    const auto call = AdmitModuleCall(SimModuleCallAdmission::EXISTING_OPERATION_COMPLETION);
    if (!call) { return false; }
    return simRadioPort_.FlushOwnerDeliveries();
}

void SimModule::AcceptRadioStep(const SimRadioSwitchResult &result)
{
    const auto call = AdmitModuleCall(SimModuleCallAdmission::EXISTING_OPERATION_COMPLETION);
    if (!call) { return; }
    simAssignmentService_->AcceptRadioStep(result);
}

void SimModule::AcceptLateRadioEvidence(const SimRadioSwitchResult &result)
{
    const auto call = AdmitModuleCall(SimModuleCallAdmission::EXISTING_OPERATION_COMPLETION);
    if (!call) { return; }
    simAssignmentService_->AcceptLateRadioEvidence(result);
}

void SimModule::ForwardRadioProtocolRoundRecovery(const SimRadioProtocolRoundRecovery &evidence)
{
    const auto call = AdmitModuleCall(SimModuleCallAdmission::EXISTING_OPERATION_COMPLETION);
    if (!call) { return; }
    simAssignmentService_->ForwardRadioProtocolRoundRecovery(evidence);
}

/**
 * @brief Accepts a reconciliation only while the current Primary projection receipt exists.
 * @note The exact operation/receipt match is still validated by Assignment.
 */
bool SimModule::ReconcilePrimaryParameter(const SimTrackedParameterOperation &operation)
{
    const auto call = AdmitPrimaryCall(SimPrimaryCallAdmission::TRACKED_PARAMETER_RECONCILIATION);
    if (!call) { return false; }
    return simAssignmentService_->ReconcileTrackedParameter(operation);
}

/**
 * @brief Seals every new-work source, then proves callbacks, Owner work, and external effects are drained.
 *
 * Stop is irreversible and first retains `self` so admitted completion paths can continue. Under the admission lock it
 * seals Primary Assignment, local card commands, discovery, and reload. The first close observation is followed by a
 * second stable observation; any frame admitted during verification invalidates the attempt. Module keep-alive is reset
 * only when both observations return `Drained`.
 */
SimModule::DrainResult SimModule::StopAcceptingAndDrain()
{
    // Keep the complete graph alive from Stop until the final drain latch is published.
    const auto self = shared_from_this();
    {
        std::lock_guard<std::mutex> guard(simModuleAdmissionMutex_);
        if (simModuleDrainCompleted_) {
            return DrainResult::Drained;
        }
        if (simAcceptingNewModuleCalls_) {
            simAcceptingNewModuleCalls_ = false;
            simPrimaryAdmissionChanged_.notify_all();
            simModuleKeepAlive_ = self;
            if (simModulePorts_.simPrimaryWait_) { simAssignmentService_->RequestStopAccepting(); }
            simCardCommandTransport_.SealLocalCommands();
            simTopologyService_.SealDiscovery();
            simTopologyService_.SealReload();
        }
        if (simActivePrimaryCallFrameId_ || simManualPrimaryReserved_->load(std::memory_order_acquire) ||
            !simActiveOrdinaryModuleCallFrameIds_.empty() || simModuleDrainVerificationInProgress_) {
            return DrainResult::CallbacksStillInFlight;
        }
        simModuleDrainVerificationInProgress_ = true;
        simModuleCallAdmittedDuringDrainVerification_ = false;
    }

    // Owner, scheduler, and Radio observations occur outside the admission lock so completion paths can enter.
    const auto first = simPrimaryHostLifecycle_.ObserveClose();
    {
        std::lock_guard<std::mutex> guard(simModuleAdmissionMutex_);
        const auto status = ReadCloseStatus(first.simResult_);
        if (status != DrainResult::Drained) {
            simModuleDrainVerificationInProgress_ = false;
            return status;
        }
    }
    // Re-observation catches callbacks whose full enter-and-return occurred between counter checks.
    const auto second = simPrimaryHostLifecycle_.ObserveClose();
    std::lock_guard<std::mutex> guard(simModuleAdmissionMutex_);
    simModuleDrainVerificationInProgress_ = false;
    const auto status = ReadCloseStatus(second.simResult_);
    if (status != DrainResult::Drained) { return status; }
    if (!first.SameActivity(second)) { return DrainResult::CallbacksStillInFlight; }
    simModuleDrainCompleted_ = true;
    simModuleKeepAlive_.reset();
    return DrainResult::Drained;
}

/**
 * @brief Converts stable Primary close evidence plus admission/device/business state to one drain classification.
 * @pre The caller holds simModuleAdmissionMutex_.
 */
SimModule::DrainResult SimModule::ReadCloseStatus(SimPrimaryHostLifecycle::DrainResult primaryDrainResult) const
{
    // Called with the admission lock. An original frame can both enter and
    // return between observations, leaving the in-flight counters at zero.
    if (simModuleCallAdmittedDuringDrainVerification_ || simActivePrimaryCallFrameId_ || simManualPrimaryReserved_->load(std::memory_order_acquire) ||
        !simActiveOrdinaryModuleCallFrameIds_.empty() ||
        primaryDrainResult == SimPrimaryHostLifecycle::DrainResult::CallbacksStillInFlight) {
        return DrainResult::CallbacksStillInFlight;
    }
    if (primaryDrainResult == SimPrimaryHostLifecycle::DrainResult::DeviceEffectsUnresolved) {
        return DrainResult::DeviceEffectsUnresolved;
    }
    if (simCardCommandTransport_.HasPending()) { return DrainResult::DeviceEffectsUnresolved; }
    if (primaryDrainResult == SimPrimaryHostLifecycle::DrainResult::BusinessEffectsUnresolved ||
        HasPendingBusinessEffects()) {
        return DrainResult::BusinessEffectsUnresolved;
    }
    return DrainResult::Drained;
}

/**
 * @brief Registers an ordinary call frame under the admission mutex.
 *
 * Original completion paths may enter after Stop, but new requests cannot. A lease created from `shared_from_this()`
 * keeps the graph alive through frame return; a call that enters during close verification records that fact so the
 * verification cannot falsely report drain.
 */
std::optional<SimModule::SimModuleCallLease> SimModule::AdmitModuleCall(
    SimModuleCallAdmission simModuleCallAdmission)
{
    std::lock_guard<std::mutex> simModuleAdmissionGuard(simModuleAdmissionMutex_);
    if (simModuleDrainCompleted_ ||
        (simModuleCallAdmission == SimModuleCallAdmission::NEW_REQUEST && !simAcceptingNewModuleCalls_) ||
        simNextModuleCallFrameId_ == std::numeric_limits<uint64_t>::max()) {
        return std::nullopt;
    }
    const auto simModuleCallFrameId = simNextModuleCallFrameId_++;
    simActiveOrdinaryModuleCallFrameIds_.insert(simModuleCallFrameId);
    if (simModuleDrainVerificationInProgress_) {
        simModuleCallAdmittedDuringDrainVerification_ = true;
    }
    return SimModuleCallLease {shared_from_this(), simModuleCallFrameId, false};
}

/** @brief Removes the exact leased frame and refreshes pending-effect self-retention under the admission mutex. */
void SimModule::ReturnCallFrame(uint64_t callFrameId, bool isPrimaryCall)
{
    std::lock_guard<std::mutex> guard(simModuleAdmissionMutex_);
    if (isPrimaryCall) {
        if (simActivePrimaryCallFrameId_ == callFrameId) {
            simActivePrimaryCallFrameId_.reset();
            simAutomaticPrimaryThread_.reset();
        }
    } else {
        simActiveOrdinaryModuleCallFrameIds_.erase(callFrameId);
    }
    UpdateModuleKeepAlive();
    if (simManualPrimaryReserved_->load(std::memory_order_acquire)) {
        simPrimaryAdmissionChanged_.notify_all();
    }
}

/**
 * @brief Captures a diagnostic close receipt while serializing module-local frame state.
 * @note Owner receipts are read after the local snapshot and represent their own synchronization contracts.
 */
SimModule::CloseReceipt SimModule::ReadCloseReceipt() const
{
    CloseReceipt receipt {};
    receipt.simEpoch_ = simRuntimeEpoch_;
    {
        std::lock_guard<std::mutex> guard(simModuleAdmissionMutex_);
        receipt.simSealed_ = !simAcceptingNewModuleCalls_;
        receipt.simDrained_ = simModuleDrainCompleted_;
        receipt.simPrimaryFrame_ = simActivePrimaryCallFrameId_;
        receipt.simModuleFrames_.assign(simActiveOrdinaryModuleCallFrameIds_.begin(), simActiveOrdinaryModuleCallFrameIds_.end());
    }
    receipt.simAssignment_ = simAssignmentService_->ReadCloseReceipt();
    receipt.simRadio_ = simRadioPort_.ReadCloseReceipt();
    receipt.simCard_ = simCardCommandTransport_.ReadCloseEffects();
    receipt.simDiscoveries_ = simTopologyService_.ReadPendingDiscoveries();
    receipt.simMetadata_ = simTopologyService_.ReadPendingMetadata();
    return receipt;
}

/**
 * @brief Maintains self-ownership while a business or device responsibility cannot yet be discarded.
 *
 * Once new calls are sealed, Stop holds the corresponding lifetime until drain completes. Before Stop, the module
 * self-retains only while effects remain, then releases the strong edge as soon as effects are gone.
 */
void SimModule::UpdateModuleKeepAlive()
{
    if (HasPendingBusinessEffects() || (simModulePorts_.simPrimaryWait_ &&
        (simAssignmentService_->HasPendingDeviceEffects() || !simRadioPort_.DeviceResourcesDrained() ||
            simRadioPort_.HasCompletedProtocolReceipts()))) {
        simModuleKeepAlive_ = shared_from_this();
    } else if (simAcceptingNewModuleCalls_) {
        simModuleKeepAlive_.reset();
    }
}

/** @brief Aggregates Owner-held work that requires completion or reconciliation before module destruction. */
bool SimModule::HasPendingBusinessEffects() const
{
    return simAssignmentService_->ReadPrimaryCloseEffects().HasBusinessEffects() || simAssignmentService_->ReadDataParameterReceipt() ||
        simAssignmentService_->ReadRoleProviderReceipt(SimDefaultRole::Voice) || simAssignmentService_->ReadRoleProviderReceipt(SimDefaultRole::Sms) ||
        simCardCommandTransport_.HasPending() || simTopologyService_.PendingDiscoveryCount() || simTopologyService_.PendingMetadataCount() || simAssignmentService_->PendingDiscoveryRoles();
}

std::optional<SimSessionRef> SimModule::ObserveCardApplication(const SimCardApplicationTarget &application, uint64_t generation)
{
    const auto call = AdmitModuleCall(SimModuleCallAdmission::NEW_REQUEST);
    if (!call) { return std::nullopt; }
    return simCardObservationRuntime_.ObserveCardApplication(application, generation);
}

std::optional<SimSessionRef> SimModule::ObserveVerifiedCard(const SimCardApplicationTarget &application,
    uint64_t generation, const std::string &iccid)
{
    const auto call = AdmitModuleCall(SimModuleCallAdmission::NEW_REQUEST);
    if (!call) { return std::nullopt; }
    return simCardObservationRuntime_.ObserveVerifiedCard(application, generation, iccid);
}

bool SimModule::InvalidateVerifiedCard(const SimSessionRef &session)
{
    const auto call = AdmitModuleCall(SimModuleCallAdmission::EXISTING_OPERATION_COMPLETION);
    if (!call) { return false; }
    return simCardObservationRuntime_.InvalidateVerifiedCard(session);
}

bool SimModule::ReconcileDiscovery(SimDiscoveryCallRef original)
{
    const auto call = AdmitModuleCall(SimModuleCallAdmission::EXISTING_OPERATION_COMPLETION);
    if (!call) { return false; }
    return simTopologyService_.ReconcileDiscovery(original);
}

std::optional<SimTopologyService::DiscoveryReceipt> SimModule::ReadDiscoveryReceipt(SimDiscoveryCallRef call) const
{
    return simTopologyService_.ReadDiscoveryReceipt(call);
}

std::optional<SimConfirmedDiscoveryRoles> SimModule::ReadConfirmedDiscoveryRoles(SimSubscriptionId id) const
{
    return simAssignmentService_->ReadConfirmedDiscoveryRoles(id);
}

size_t SimModule::PendingDiscoveryRoles() const
{
    return simAssignmentService_->PendingDiscoveryRoles();
}

void SimModuleDeleter::operator()(SimModule *module) const
{
    delete module;
}

/**
 * @brief Creates the complete module only after catalog, ports, epoch, initial resource evidence, and seeds succeed.
 *
 * Each validation returns the initialization stage responsible for failure. A custom shared-owner deleter is the friend
 * path for the private destructor; `SimModule` becomes externally usable only after the Radio result sink is bound.
 */
SimCoreModuleCreationResult CreateCoreSimModule(SimCoreModulePorts ports,
    std::shared_ptr<const SimSlotCatalog> catalog, const std::vector<SimConfirmedSlotAccount> &accounts)
{
    using Stage = SimModuleInitFailure::Stage;
    Stage stage = Stage::ValidateCatalog;
    if (!catalog || !ValidCatalog(*catalog)) {
        return SimModuleInitFailure {stage, -1};
    }
    stage = Stage::BindHostPorts;
    if (!ports.simAccountStore_ || !ports.simAssignmentStore_ || !ports.simOutput_ || !ports.simCompletion_ ||
        !ports.simRadio_ || !ports.simScheduler_ || !ports.simOwnerDispatch_ || !ports.simInitialEvidence_) {
        return SimModuleInitFailure {stage, -1};
    }
    if (ports.simPrimaryWait_ && (!ports.simPrimaryHost_ || !ports.simAssignmentStore_->SupportsTrackedParameterEvidence())) {
        return SimModuleInitFailure {stage, -1};
    }
    if (ports.simManagerRolePreferences_ && (!ports.simPrimaryHost_ ||
        !ports.simAssignmentStore_->SupportsRoleProvider() ||
        !ports.simAssignmentStore_->SupportsTrackedParameterEvidence())) {
        return SimModuleInitFailure {stage, -1};
    }
    stage = Stage::AllocateCore;
    const auto epoch = AllocateEpoch();
    if (!epoch) { return SimModuleInitFailure {stage, -1}; }
    SimCoreModuleHandle module(new SimModule(std::move(ports), std::move(catalog), *epoch), SimModuleDeleter {});
    stage = Stage::InitializeResources;
    if (!module->InitializeResources()) { return SimModuleInitFailure {stage, -1}; }
    stage = Stage::SeedAccount;
    for (const auto &account : accounts) {
        if (!module->SeedAccount(account)) { return SimModuleInitFailure {stage, -1}; }
    }
    if (const auto &preferences = module->simModulePorts_.simManagerRolePreferences_) {
        module->simAssignmentService_->InitializeManagerRoleProjection(preferences->simVoice_, preferences->simSms_);
    }
    if (module->simModulePorts_.simGetSimStatus_) {
        module->simAssignmentService_->BindProtocolRefresh([weak = module->weak_from_this()](const SimStepRef &step) {
            if (const auto owner = weak.lock()) { owner->RefreshProtocolCards(step); }
        });
    }
    module->simRadioPort_.BindResultSink(module);
    return module;
}
} // namespace OHOS::Telephony::MultiSim
