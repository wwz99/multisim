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

#ifndef OHOS_TELEPHONY_MULTISIM_COMPATIBILITY_OUTPUT_LEGACY_COMPLETION_H
#define OHOS_TELEPHONY_MULTISIM_COMPATIBILITY_OUTPUT_LEGACY_COMPLETION_H

#include <map>
#include <mutex>
#include "infrastructure/compatibility/api/legacy_boundary_ports.h"
#include "infrastructure/compatibility/events/completion_cell.h"
#include "account/number/show_number_completion_port.h"
#include "card/security/pin_requests.h"

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Adapts Target Owner completions to the original legacy output, callback, waiter, and PIN formats.
 *
 * It owns only module-role synchronous waiter cells and borrowed host output ports. It never writes account, role,
 * card, or device business state.
 */
class SimLegacyCompletion final : public SimShowNumberCompletionPort, public SimLegacyIntCompletionPort,
    public SimPinCompletionPort {
public:
    /** @brief Constructs a direct output adapter for simple legacy output delivery. */
    explicit SimLegacyCompletion(SimLegacyOutputPort &output) : simOutputPort_(&output) {}
    /**
     * @brief Constructs the assembled completion adapter with optional specialized host routes.
     * @note All pointers are borrowed from the module's lifetime-stable host ports; the adapter does not release them.
     */
    SimLegacyCompletion(SimLegacyIntCompletionPort &fallback, SimLegacyPrimaryHostPort *primary,
        SimLegacyOutputPort *number = nullptr, SimLegacyPinHostPort *pin = nullptr,
        SimLegacyPrimaryWaitPort *primaryWait = nullptr)
        : simOutputPort_(number),
          simLegacyCompletionFallback_(&fallback),
          simPrimaryHostPort_(primary),
          simPinHostPort_(pin),
          simPrimaryWaitPort_(primaryWait)
    {}
    /**
     * @brief Retains one module-role synchronous waiter.
     * @return A unique waiter identity, or no value after token exhaustion.
     */
    std::optional<SimSynchronousWaitRef> RetainRoleWaiter();
    /**
     * @brief Marks and waits for a retained module-role Primary completion.
     * @param[in] waiter Waiter created by RetainRoleWaiter().
     * @param[in] budgetMilliseconds Original wait budget, or no value for an unbounded reconciliation wait.
     * @return True if the result is ready, or false for an invalid waiter, missing wait port, or elapsed budget.
     */
    bool AwaitPrimaryResult(SimSynchronousWaitRef waiter, std::optional<uint64_t> budgetMilliseconds);
    /**
     * @brief Consumes and erases the result cell for a retained module-role waiter.
     * @return Delivered integer when ready; otherwise no value, including an invalid or already-consumed waiter.
     */
    std::optional<int32_t> TakeRoleResult(SimSynchronousWaitRef waiter);
    /**
     * @brief Adapts a Target PIN reply to the original callback's status and result shape.
     * @param[in] callback Original retained PIN callback.
     * @param[in] result Target PIN outcome and remaining attempts.
     */
    void CompletePin(SimCompletionId callback, const SimPinReply &result) override;
    /** @brief Forwards a PIN state observation to the legacy host. */
    void PublishPinStateChange(const SimSessionRef &session) override;
    /** @brief Forwards IMSI-loaded notification for the completed original session. */
    void NotifyImsiLoaded(const SimSessionRef &session);
    /** @brief Passes a successful credential to the host's legacy cache policy. */
    void PublishSuccessfulPinCredential(
        const SimSessionRef &session, SimPinCredentialKind kind, const std::u16string &credential) override;
    /** @brief Adapts a show-number write completion and whole-success account notification. */
    void CompleteShowNumber(const SimShowNumberCompletion &completion) override;
    /** @brief Delivers a legacy integer through the module waiter or configured fallback/output route. */
    void CompleteLegacyInt(const SimCompletionPlan &plan, int32_t legacyResult) override;
    /** @brief Publishes account change after a retried Primary operation is confirmed successful. */
    void NotifyRetriedPrimarySuccess() override;
private:
    /**
     * @brief Stores the first result of a module-role waiter, publishes the account change and lets the caller go on.
     * @param[in] notifyAccountChange Whether a whole successful operation must be announced before the caller returns.
     */
    void CompleteRoleWaiter(SimSynchronousWaitRef waiter, int32_t legacyResult, bool notifyAccountChange);
    /** @brief One-time completion cell plus the flags needed to wake a host Primary waiter. */
    struct RoleWaiter {
        SimCompletionCell simCell_;
        bool simReady_ {false};
        bool simAwaitingPrimary_ {false};
    };
    // Borrowed host ports live for at least as long as this adapter.
    SimLegacyOutputPort *simOutputPort_ {nullptr};
    SimLegacyIntCompletionPort *simLegacyCompletionFallback_ {nullptr};
    SimLegacyPrimaryHostPort *simPrimaryHostPort_ {nullptr};
    SimLegacyPinHostPort *simPinHostPort_ {nullptr};
    SimLegacyPrimaryWaitPort *simPrimaryWaitPort_ {nullptr};
    std::mutex simCompletionWaitersMutex_; // Protects the waiter map, cells, ready flags, and token allocation.
    std::map<uint64_t, RoleWaiter> simRoleWaiters_; // Indexed by module-role waiter token until consumed.
    uint64_t simNextCompletionWaiterToken_ {1};
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_COMPATIBILITY_OUTPUT_LEGACY_COMPLETION_H
