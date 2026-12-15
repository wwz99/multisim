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

#ifndef OHOS_TELEPHONY_MULTISIM_FOUNDATION_ORCHESTRATION_REQUEST_CONTEXT_H
#define OHOS_TELEPHONY_MULTISIM_FOUNDATION_ORCHESTRATION_REQUEST_CONTEXT_H

#include <optional>
#include <variant>
#include "infrastructure/request/request_ref.h"

namespace OHOS::Telephony::MultiSim {
/** @brief Opaque index of the original callback retained by the Core host; the IPC ABI does not change. */
struct SimCompletionId { uint64_t simValue_; };
/**
 * @brief Identifies a synchronous waiter while retaining which boundary issued it.
 */
struct SimSynchronousWaitRef {
    // ModuleRole waits use the cells in SimLegacyCompletion; Host waits are resolved by the Core host itself.
    enum class Origin { Host, ModuleRole };
    uint64_t simValue_;
    Origin simOrigin_ {Origin::Host};
};
/** @brief Identifies an internal reply route that remains within the owner graph. */
struct SimInternalReplyRef { uint64_t simValue_; };
/** @brief Routes completion to an original asynchronous legacy callback. */
struct SimCallbackCompletionRoute { SimCompletionId simCallback_; };
/** @brief Routes completion to the waiter for an original synchronous legacy call. */
struct SimSynchronousCompletionRoute { SimSynchronousWaitRef simWaiter_; };
/** @brief Routes completion to an internal request continuation. */
struct SimInternalCompletionRoute { SimInternalReplyRef simReceiver_; };
/** @brief Exhaustive completion destination selected by the original entry path. */
using SimCompletionRoute =
    std::variant<SimCallbackCompletionRoute, SimSynchronousCompletionRoute, SimInternalCompletionRoute>;
/**
 * @brief State of a legacy wait cell, independent from whether the business request has completed.
 *
 * A caller that timed out or died stops waiting, but the device may still finish the request. Only the request's own
 * terminal state says whether its effects are settled.
 */
enum class SimWaitState { Waiting, Delivered, TimedOut, CancelledWait, CallerDied };
/**
 * @brief Terminal bookkeeping state for one runtime operation.
 *
 * NeedsReconciliation means the caller has its answer while an external effect is still unknown. The operation is kept
 * so that the original late evidence can settle it.
 */
enum class SimTerminalState { Open, Succeeded, Failed, NeedsReconciliation };
/**
 * @brief Specifies the destination and whole-operation notification policy for one completion.
 */
struct SimCompletionPlan {
    SimCompletionRoute simRoute_;
    bool simAccountNotificationOnWholeSuccess_;
};
/**
 * @brief Stores immutable request correlation captured before asynchronous or device execution.
 *
 * Late responses must use the original target, session, parent, and completion route rather than reconstructing them
 * from current topology.
 */
struct SimRequestContext {
    SimStepRef simStep_;
    // Set for a child request issued by another Owner. The parent call may return first; that does not prove that this
    // request or its device work has finished.
    std::optional<SimStepRef> simParent_;
    SimResolvedTarget simOriginTarget_;
    std::optional<SimSessionRef> simSentSession_;
    SimCompletionPlan simCompletion_;
    // True once the current step is registered for the device, which happens before the handoff. A timeout or a device
    // result can belong to the step from then on. It does not prove that anything was sent.
    bool simDeviceStepRegistered_ {false};
};
/**
 * @brief Runtime snapshot of one operation's context, side-effect knowledge, wait, and terminal state.
 */
struct SimRuntimeOperation {
    SimRequestContext simContext_;
    SimEffectKnowledge simDeviceEffect_;
    SimWaitState simWait_;
    SimTerminalState simTerminal_;
};
/**
 * @brief Adapts an Owner's integer completion to the original legacy delivery route.
 *
 * Implementations must not retry notifications or reinterpret the operation as a generic execution manager; waiting
 * remains the responsibility of the original host entry layer.
 */
class SimLegacyIntCompletionPort {
public:
    virtual ~SimLegacyIntCompletionPort() = default;
    /**
     * @brief Delivers the legacy integer result through the supplied completion plan.
     * @param[in] plan Original route and whole-success notification policy.
     * @param[in] legacyResult Result code in the legacy API's contract.
     */
    virtual void CompleteLegacyInt(const SimCompletionPlan &plan, int32_t legacyResult) = 0;
    /** @brief Publishes the successful retried Primary update after the Owner confirms the whole operation. */
    virtual void NotifyRetriedPrimarySuccess() {}
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_FOUNDATION_ORCHESTRATION_REQUEST_CONTEXT_H
