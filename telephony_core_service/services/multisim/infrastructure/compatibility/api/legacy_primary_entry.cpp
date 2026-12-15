/*
 * Copyright (c) 2026 multisim contributors.
 * Licensed under the Apache License, Version 2.0.
 */
#include "infrastructure/compatibility/api/legacy_sim_facade.h"
#include <algorithm>

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Preserves legacy validation, synchronous waiting, timeout handling, and result mapping for Primary changes.
 *
 * The initial wait may expire, but a deadline alone is not proof that the device command was absent or completed.
 * If timeout reconciliation does not claim the effect, the call waits without a bound for the original owner result.
 */
namespace {
/**
 * @brief Takes the result of a Voice, SMS or Manager role write and maps it to the legacy error of the host.
 * @return 0 on success. A request that ended without a result counts as a general failure.
 */
int32_t TakeMappedRoleResult(SimLegacyCompletion &completion, SimSynchronousWaitRef waiter,
    const SimLegacyPrimaryHostPort &host)
{
    switch (static_cast<SimLegacyRoleResult>(completion.TakeRoleResult(waiter).value_or(-1))) {
        case SimLegacyRoleResult::Success: return 0;
        case SimLegacyRoleResult::StoreFailed: return host.PrimaryError(SimLegacyPrimaryError::DatabaseWriteFailed);
        case SimLegacyRoleResult::PublicationFailed: return host.PrimaryError(SimLegacyPrimaryError::BroadcastFailed);
        case SimLegacyRoleResult::Failed: return host.PrimaryError(SimLegacyPrimaryError::Failed);
    }
    return host.PrimaryError(SimLegacyPrimaryError::Failed);
}
} // namespace

std::optional<SimLegacyPrimaryError> SimLegacyFacade::CheckCaller(SimLegacyCallerRef caller, StateAccess access,
    SimLegacyPrimaryHostPort &host)
{
    if (!host.IsSystemCaller(caller)) {
        return SimLegacyPrimaryError::NonSystemCaller;
    }
    const bool permitted = access == StateAccess::WRITE ?
        host.CanSetTelephonyState(caller) : host.CanGetTelephonyState(caller);
    return permitted ? std::nullopt : std::make_optional(SimLegacyPrimaryError::PermissionDenied);
}

int32_t SimLegacyFacade::SetPrimarySlotId(SimSlotId slot, std::optional<SimLegacyCallerRef> caller, bool isUserSet,
    const SimSlotCatalog &catalog, SimLegacyPrimaryHostPort &host, const SimPrimaryTopologyPort &topology,
    SimLegacyCompletion &completion,
    const std::function<bool(SimSlotId)> &hasVerifiedCard,
    const std::function<PrimaryStart(const SimSwitchPrimaryCommand &)> &issue,
    const std::function<bool(SimRequestId, uint64_t)> &timeout)
{
    if (const auto refused = caller ? CheckCaller(*caller, StateAccess::WRITE, host) : std::nullopt) {
        return host.PrimaryError(*refused);
    }
    if ((caller && !host.SupportsPrimarySlot(slot)) || !catalog.Find(slot)) {
        return host.PrimaryError(SimLegacyPrimaryError::InvalidSlot);
    }
    // Legacy Controller checks card presence again after Core's preference write.
    if (!hasVerifiedCard(slot)) {
        return host.PrimaryError(SimLegacyPrimaryError::NoCard);
    }
    const auto target = topology.ReadPrimaryTarget(slot);
    if (!target || !target->simActive_) {
        return host.PrimaryError(caller ? SimLegacyPrimaryError::InvalidSlot : SimLegacyPrimaryError::NoCard);
    }

    const auto waiter = completion.RetainRoleWaiter();
    if (!waiter) {
        return host.PrimaryError(SimLegacyPrimaryError::Failed);
    }
    // A trusted Manager caller has already handled any user-preference write.
    const auto preferenceWrite = caller ?
        SimPrimaryPreferenceWrite::ASSIGNMENT : SimPrimaryPreferenceWrite::CALLER_OWNED;
    const auto started = issue({{slot}, isUserSet, {SimSynchronousCompletionRoute {*waiter}, true},
        std::nullopt, target->simBinding_, preferenceWrite});
    if (timeout && started.simWaitMilliseconds_ &&
        !completion.AwaitPrimaryResult(*waiter, started.simWaitMilliseconds_) &&
        !timeout(started.simRequest_, *started.simWaitMilliseconds_)) {
        // The device or Store result won the original deadline. Its publication can still be running.
        (void)completion.AwaitPrimaryResult(*waiter, std::nullopt);
    }
    const auto result = completion.TakeRoleResult(*waiter).value_or(-1);
    return result == -1 ? host.PrimaryError(SimLegacyPrimaryError::Failed) : result;
}

/**
 * @brief Preserves the legacy default-data validation and synchronous completion route.
 * @return Original integer result from Assignment, with unavailable completion mapped to failure.
 */
int32_t SimLegacyFacade::SetDefaultCellularDataSlotId(SimSlotId slot, SimLegacyCallerRef caller,
    const SimSlotCatalog &catalog, SimLegacyPrimaryHostPort &host, const SimPrimaryTopologyPort &topology,
    SimLegacyCompletion &completion, SimAssignmentService &assignment,
    const std::function<bool(SimSlotId)> &hasVerifiedCard)
{
    if (const auto refused = CheckCaller(caller, StateAccess::WRITE, host)) {
        return host.PrimaryError(*refused);
    }
    if (!catalog.Find(slot) || !hasVerifiedCard(slot)) {
        return host.PrimaryError(SimLegacyPrimaryError::NoCard);
    }
    const auto target = topology.ReadPrimaryTarget(slot);
    if (!target || !target->simActive_) {
        return host.PrimaryError(SimLegacyPrimaryError::InvalidSlot);
    }

    const auto waiter = completion.RetainRoleWaiter();
    if (!waiter) {
        return host.PrimaryError(SimLegacyPrimaryError::Failed);
    }
    SetLegacyDefaultData(assignment, target->simBinding_, {SimSynchronousCompletionRoute {*waiter}, true});
    const auto result = completion.TakeRoleResult(*waiter).value_or(-1);
    return result == -1 ? host.PrimaryError(SimLegacyPrimaryError::Failed) : result;
}

/**
 * @brief Sets a legacy Voice or SMS role and maps the Target result to the original error categories.
 *
 * The special slot value -1 selects the historical no-default route without
 * requiring a current binding. Other values must resolve to an active binding.
 *
 * @param[in] role Voice or SMS role to update.
 * @param[in] slot Requested slot, or -1 for the legacy no-default route.
 * @param[in] caller Identity and token used for legacy permission checks.
 * @param[in] catalog Installed-slot view used to validate a concrete slot.
 * @param[in,out] host Legacy permission checker and error-code mapper.
 * @param[in] topology Port that resolves the current Account binding for a slot.
 * @param[in,out] completion Owns the temporary waiter and supplies the final role result.
 * @param[in,out] assignment Assignment Owner that receives the admitted role request.
 * @param[in] hasVerifiedCard Predicate for an inserted and verified physical card.
 * @return Zero on success; otherwise the mapped legacy validation, Store, broadcast,
 *         or generic failure result.
 */
int32_t SimLegacyFacade::SetDefaultCallMessageRole(SimDefaultRole role, SimSlotId slot, SimLegacyCallerRef caller,
    const SimSlotCatalog &catalog, SimLegacyPrimaryHostPort &host, const SimPrimaryTopologyPort &topology,
    SimLegacyCompletion &completion, SimAssignmentService &assignment,
    const std::function<bool(SimSlotId)> &hasVerifiedCard)
{
    if (const auto refused = CheckCaller(caller, StateAccess::WRITE, host)) {
        return host.PrimaryError(*refused);
    }
    std::optional<SimBindingRef> binding;
    if (slot.simLegacySlotId_ != -1) {
        if (!catalog.Find(slot) || (role == SimDefaultRole::Voice && !host.SupportsPrimarySlot(slot))) {
            return host.PrimaryError(SimLegacyPrimaryError::InvalidSlot);
        }
        if (!hasVerifiedCard(slot)) {
            return host.PrimaryError(SimLegacyPrimaryError::NoCard);
        }
        const auto facts = topology.ReadPrimaryTarget(slot);
        if (!facts || !facts->simActive_) {
            return host.PrimaryError(SimLegacyPrimaryError::InactiveCard);
        }
        binding = facts->simBinding_;
    }

    const auto waiter = completion.RetainRoleWaiter();
    if (!waiter) {
        return host.PrimaryError(SimLegacyPrimaryError::Failed);
    }
    SetLegacyDefaultCallMessage(assignment, {role,
        binding ? std::make_optional(binding->simSubscription_) : std::nullopt, slot}, binding,
        {SimSynchronousCompletionRoute {*waiter}, true});
    return TakeMappedRoleResult(completion, *waiter, host);
}

int32_t SimLegacyFacade::ReturnDefaultRoleSimId(SimDefaultRole role, SimSlotId slot,
    const std::optional<SimSubscriptionId> &account, const SimLegacyPrimaryHostPort &host, int32_t &simId)
{
    const bool hasAccount = account && account->simLegacySimId_ > 0;
    if (role == SimDefaultRole::Data && !hasAccount) {
        const auto error = slot.simLegacySlotId_ < 0 ? SimLegacyPrimaryError::NoCard : SimLegacyPrimaryError::Failed;
        return host.PrimaryError(error);
    }
    simId = hasAccount ? account->simLegacySimId_ : -1;
    return 0;
}

/**
 * @brief Validates an internal ISimManager role request in the Manager's order and runs the Assignment route.
 *
 * The trusted Manager performs no permission check. Slot -1 clears Voice/SMS only while some slot still has a
 * current Account. Voice/SMS need a verified, active card; Data accepts an empty or unactivated slot and passes a
 * binding only when the slot has an allocated SIM ID.
 *
 * @param[in] role Data, Voice or SMS.
 * @param[in] slot Legacy slot, or -1 to clear a Voice/SMS preference.
 * @param[in] catalog Host slot catalog; a non-negative slot is legal only when the catalog lists it.
 * @param[in,out] host Legacy error-code mapper.
 * @param[in] topology Port that resolves the current Account binding for a slot.
 * @param[in,out] completion Owns the temporary waiter and supplies the final role result.
 * @param[in,out] assignment Assignment Owner that receives the admitted role request.
 * @param[in] hasVerifiedCard Predicate for an inserted and verified physical card.
 * @param[in] hasBinding Predicate for a current Account binding at a slot.
 * @return Zero on success; otherwise the first validation error or the mapped Store, broadcast or generic failure.
 */
int32_t SimLegacyFacade::SetManagerDefaultRole(SimDefaultRole role, int32_t slot, const SimSlotCatalog &catalog,
    SimLegacyPrimaryHostPort &host, const SimPrimaryTopologyPort &topology, SimLegacyCompletion &completion,
    SimAssignmentService &assignment, const std::function<bool(SimSlotId)> &hasVerifiedCard,
    const std::function<bool(SimSlotId)> &hasBinding)
{
    if (!IsDefaultRole(role)) {
        return host.PrimaryError(SimLegacyPrimaryError::InvalidArgument);
    }
    // Legacy accepts -1 only as the Voice/SMS clear value. Any other slot is legal when the host catalog lists it;
    // the configured count is a product measure and never bounds slot values, so sparse slots keep their identity.
    const int32_t firstSlot = role == SimDefaultRole::Data ? 0 : -1;
    if (slot < firstSlot || (slot >= 0 && catalog.Find({slot}) == nullptr)) {
        return host.PrimaryError(SimLegacyPrimaryError::InvalidSlot);
    }
    std::optional<SimBindingRef> binding;
    if (slot == -1) {
        const auto &slots = catalog.Slots();
        const bool hasAccounts = std::any_of(slots.begin(), slots.end(),
            [&hasBinding](const auto &candidate) { return hasBinding(candidate.simSlot_); });
        if (!hasAccounts) {
            return host.PrimaryError(SimLegacyPrimaryError::NoCard);
        }
    } else {
        if (role != SimDefaultRole::Data && !hasVerifiedCard({slot})) {
            return host.PrimaryError(SimLegacyPrimaryError::NoCard);
        }
        const auto target = topology.ReadPrimaryTarget({slot});
        if (role != SimDefaultRole::Data && (!target || !target->simActive_)) {
            return host.PrimaryError(SimLegacyPrimaryError::InactiveCard);
        }
        if (target && (role != SimDefaultRole::Data || target->simBinding_.simSubscription_.simLegacySimId_ > 0)) {
            binding = target->simBinding_;
        }
    }
    const auto waiter = completion.RetainRoleWaiter();
    if (!waiter) {
        return host.PrimaryError(SimLegacyPrimaryError::Failed);
    }
    // The existing completion route delivers the Account notification once, only on success.
    SetLegacyManagerRole(assignment,
        {role, binding ? std::make_optional(binding->simSubscription_) : std::nullopt, {slot}}, binding,
        {SimSynchronousCompletionRoute {*waiter}, true});
    return TakeMappedRoleResult(completion, *waiter, host);
}
} // namespace OHOS::Telephony::MultiSim
