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
#include "infrastructure/compatibility/api/legacy_sim_facade.h"


namespace OHOS::Telephony::MultiSim {
namespace {
/**
 * @brief Maps an Account metadata result to the original Primary-host error category.
 * @param[in] result Account Owner outcome.
 * @param[in] host Legacy result mapper.
 * @param[in] slotTarget Whether a missing account represents `NoCard` rather than an invalid ICCID argument.
 * @return Legacy integer result.
 */
int32_t MetadataError(SimAccountMetadataResult result, SimLegacyPrimaryHostPort &host, bool slotTarget)
{
    switch (result) {
        case SimAccountMetadataResult::Success: return 0;
        case SimAccountMetadataResult::NoAccount:
            return host.PrimaryError(
                slotTarget ? SimLegacyPrimaryError::NoCard : SimLegacyPrimaryError::InvalidArgument);
        case SimAccountMetadataResult::InvalidLabel: return host.PrimaryError(SimLegacyPrimaryError::InvalidArgument);
        case SimAccountMetadataResult::Conflict: return host.PrimaryError(SimLegacyPrimaryError::Failed);
        case SimAccountMetadataResult::DatabaseWriteFailed:
            return host.PrimaryError(SimLegacyPrimaryError::DatabaseWriteFailed);
        case SimAccountMetadataResult::HistoricalMissing:
            return host.PrimaryError(SimLegacyPrimaryError::HistoricalMissing);
    }
    return host.PrimaryError(SimLegacyPrimaryError::Failed);
}

/**
 * @brief Completes an account write through a one-time module waiter.
 * @param[in,out] completion Legacy completion adapter that owns the temporary waiter cell.
 * @param[in] issue Callback that submits the Account-owned write and returns its immediate legacy result.
 * @param[in] notify Whether whole-operation success publishes the legacy account-change event.
 * @param[in] unavailable Result returned when no waiter/result is available.
 * @return Mapped legacy result.
 */
int32_t CompleteAccountWrite(SimLegacyCompletion &completion,
    const std::function<int32_t(const SimCompletionPlan &)> &issue, bool notify, int32_t unavailable)
{
    const auto waiter = completion.RetainRoleWaiter();
    if (!waiter) {
        return unavailable;
    }
    const SimCompletionPlan plan {SimSynchronousCompletionRoute {*waiter}, notify};
    completion.CompleteLegacyInt(plan, issue(plan));
    const auto result = completion.TakeRoleResult(*waiter);
    return result ? *result : unavailable;
}
} // namespace

/**
 * @brief Applies the original number-entry checks in caller, permission, availability, callback, then slot order.
 * @return Zero for admission or the first applicable mapped legacy error.
 */
int32_t SimLegacyFacade::CheckNumberEntry(SimSlotId slot, SimLegacyCallerRef caller, SimLegacyCallbackRef callback,
    bool writing, bool available, SimLegacyPrimaryHostPort &host)
{
    if (!host.IsSystemCaller(caller)) {
        return host.PrimaryError(SimLegacyPrimaryError::NonSystemCaller);
    }
    if (!(writing ? host.CanSetTelephonyState(caller) : host.CanGetTelephonyState(caller))) {
        return host.PrimaryError(SimLegacyPrimaryError::PermissionDenied);
    }
    if (!available || !callback.simToken_) {
        return host.PrimaryError(SimLegacyPrimaryError::Unavailable);
    }
    return host.SupportsPrimarySlot(slot) ? 0 : host.PrimaryError(SimLegacyPrimaryError::InvalidSlot);
}

SimNumberLegacyErrors SimLegacyFacade::NumberErrors(const SimLegacyPrimaryHostPort &host)
{
    return {host.PrimaryError(SimLegacyPrimaryError::NoCard), host.PrimaryError(SimLegacyPrimaryError::Unavailable),
        host.PrimaryError(SimLegacyPrimaryError::InvalidArgument), host.PrimaryError(SimLegacyPrimaryError::Failed),
        host.PrimaryError(SimLegacyPrimaryError::DatabaseWriteFailed),
        host.PrimaryError(SimLegacyPrimaryError::HistoricalMissing)};
}

int32_t SimLegacyFacade::SaveImsSwitch(SimSlotId slot, const SimSlotCatalog &catalog, SimLegacyPrimaryHostPort &host,
    SimLegacyCompletion &completion, const std::function<int32_t(const SimCompletionPlan &)> &issue)
{
    if (!catalog.Find(slot)) {
        return host.PrimaryError(SimLegacyPrimaryError::InvalidArgument);
    }
    return CompleteAccountWrite(completion, issue, false, -1);
}

int32_t SimLegacyFacade::QueryImsSwitch(SimSlotId slot, const SimSlotCatalog &catalog, SimLegacyPrimaryHostPort &host,
    const std::function<int32_t()> &read)
{
    if (!catalog.Find(slot)) {
        return host.PrimaryError(SimLegacyPrimaryError::InvalidArgument);
    }
    return read();
}

/**
 * @brief Validates a legacy display-name update before the Account Owner submits the write.
 * @note Success requests the original account-change notification; output failure does not roll back data.
 */
int32_t SimLegacyFacade::SetShowName(SimSlotId slot, SimLegacyCallerRef caller, const SimSlotCatalog &catalog,
    SimLegacyPrimaryHostPort &host, SimLegacyCompletion &completion, const std::function<bool(SimSlotId)> &hasCard,
    const std::function<SimAccountMetadataResult(const SimCompletionPlan &)> &issue)
{
    if (!host.IsSystemCaller(caller)) {
        return host.PrimaryError(SimLegacyPrimaryError::NonSystemCaller);
    }
    if (!host.CanSetTelephonyState(caller)) {
        return host.PrimaryError(SimLegacyPrimaryError::PermissionDenied);
    }
    if (!host.SupportsPrimarySlot(slot)) {
        return host.PrimaryError(SimLegacyPrimaryError::InvalidSlot);
    }
    if (!catalog.Find(slot)) {
        return host.PrimaryError(SimLegacyPrimaryError::Unavailable);
    }
    if (!hasCard(slot)) {
        return host.PrimaryError(SimLegacyPrimaryError::NoCard);
    }
    return CompleteAccountWrite(completion,
        [&](const SimCompletionPlan &plan) { return MetadataError(issue(plan), host, true); },
        true, host.PrimaryError(SimLegacyPrimaryError::Failed));
}

int32_t SimLegacyFacade::SetSimLabelIndexByIccId(SimLegacyPrimaryHostPort &host, SimLegacyCompletion &completion,
    const std::function<SimAccountMetadataResult(const SimCompletionPlan &)> &issue)
{
    // The ICCID entry represents the existing in-process CMI route.
    return CompleteAccountWrite(completion,
        [&](const SimCompletionPlan &plan) { return MetadataError(issue(plan), host, false); },
        true, host.PrimaryError(SimLegacyPrimaryError::Failed));
}

/**
 * @brief Validates and reads a current account's display name in the original legacy order.
 *
 * Validation preserves the historical caller, permission, slot, catalog, and
 * card error precedence. The provider is invoked only after all checks pass.
 *
 * @param[in] slot Legacy slot requested by the caller.
 * @param[in] caller Identity and token used for legacy permission checks.
 * @param[in] catalog Installed-slot view used to resolve the requested slot.
 * @param[in,out] host Legacy permission checker and error-code mapper.
 * @param[out] name Overwritten only after a successful current-account read.
 * @param[in] hasCard Synchronous predicate for an available physical card.
 * @param[in] read Callback that reads the current Account view without allocating identity.
 * @return Zero after a successful read; otherwise the first applicable legacy error.
 */
int32_t SimLegacyFacade::GetShowName(SimSlotId slot, SimLegacyCallerRef caller, const SimSlotCatalog &catalog,
    SimLegacyPrimaryHostPort &host, std::u16string &name, const std::function<bool(SimSlotId)> &hasCard,
    const std::function<std::optional<SimAccountView>()> &read)
{
    if (!host.IsSystemCaller(caller)) {
        return host.PrimaryError(SimLegacyPrimaryError::NonSystemCaller);
    }
    if (!host.CanGetTelephonyState(caller)) {
        return host.PrimaryError(SimLegacyPrimaryError::PermissionDenied);
    }
    if (!host.SupportsPrimarySlot(slot)) {
        return host.PrimaryError(SimLegacyPrimaryError::InvalidSlot);
    }
    if (!catalog.Find(slot)) {
        return host.PrimaryError(SimLegacyPrimaryError::Unavailable);
    }
    if (!hasCard(slot)) {
        return host.PrimaryError(SimLegacyPrimaryError::NoCard);
    }
    const auto account = read();
    if (!account) {
        return host.PrimaryError(SimLegacyPrimaryError::NoCard);
    }
    name = account->simDisplayName_;
    return 0;
}
} // namespace OHOS::Telephony::MultiSim
