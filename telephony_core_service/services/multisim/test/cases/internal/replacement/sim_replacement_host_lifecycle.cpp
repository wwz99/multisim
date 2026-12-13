// SPDX-License-Identifier: Apache-2.0
/** @file Implements the shared Linux Host publication, admission-close and revocation transaction. */

#include "sim_replacement_host_lifecycle.h"

#include "core_manager_inner_host_lifecycle.h"
#include "core_service_sim.h"
#include "infrastructure/assembly/manager_publication.h"

namespace OHOS::Telephony::MultiSim::Test {
/** @see SimReplacementHostLifecycle::Publish */
bool SimReplacementHostLifecycle::Publish(const std::shared_ptr<ISimManager> &manager,
    const std::shared_ptr<ITelRilManager> &ril, CoreServiceSim *core,
    const std::shared_ptr<ISimManager> &manualIngress)
{
    std::lock_guard<std::mutex> lock(simMutex_);
    if (simManager_ || !manager || !core) {
        return false;
    }
    simSequence_ = std::make_unique<SimManagerPublicationSequence>(false);
    if (!simSequence_->RecordSimInitialization({manager, true})) {
        simSequence_.reset();
        return false;
    }
    // The Target may distinguish entry provenance with two adapters retaining the same graph.
    core->SetSimManager(manualIngress ? manualIngress : manager);
    const auto publication = CoreManagerInnerHostLifecycle::Publish(manager, ril);
    if (publication == 0 || !simSequence_->ConfirmSimPublished(manager)) {
        core->SetSimManager(nullptr);
        simSequence_.reset();
        return false;
    }
    simCore_ = core;
    simManager_ = manager;
    simPublication_.store(publication);
    simClosed_ = false;
    return true;
}

bool SimReplacementHostLifecycle::CloseAndWait(std::chrono::milliseconds timeout)
{
    std::lock_guard<std::mutex> lock(simMutex_);
    if (!simManager_ || !simCore_) {
        return false;
    }
    if (!simClosed_) {
        simCore_->StopAccepting();
        if (!CoreManagerInnerHostLifecycle::Close(simPublication_, simManager_)) {
            return false;
        }
        simClosed_ = true;
    }
    return simCore_->WaitForAcceptedCallsDrained(timeout) &&
        CoreManagerInnerHostLifecycle::WaitForDrain(simPublication_, timeout);
}

bool SimReplacementHostLifecycle::WaitForClose(std::chrono::milliseconds timeout) const
{
    const auto publication = simPublication_.load();
    return publication != 0 &&
        CoreManagerInnerHostLifecycle::WaitForClose(publication, timeout);
}

bool SimReplacementHostLifecycle::Revoke()
{
    std::lock_guard<std::mutex> lock(simMutex_);
    if (!simClosed_ || !simManager_ || !simCore_) {
        return false;
    }
    if (!simCore_->AcceptedCallsDrained() ||
        !CoreManagerInnerHostLifecycle::WaitForDrain(
            simPublication_, std::chrono::milliseconds(0))) {
        return false;
    }
    if (!CoreManagerInnerHostLifecycle::Revoke(simPublication_, simManager_)) {
        return false;
    }
    simCore_->SetSimManager(nullptr);
    if (!simSequence_ || !simSequence_->ConfirmSimRevoked(simManager_)) {
        return false;
    }
    simCore_ = nullptr;
    simManager_.reset();
    simSequence_.reset();
    simPreviousPublication_ = simPublication_.load();
    simPublication_.store(0);
    return true;
}

bool SimReplacementHostLifecycle::PreviousPublicationCannotRevoke(
    const std::shared_ptr<ISimManager> &currentManager) const
{
    std::lock_guard<std::mutex> lock(simMutex_);
    return simPreviousPublication_ != 0 && simPublication_.load() != simPreviousPublication_ &&
        !CoreManagerInnerHostLifecycle::Revoke(simPreviousPublication_, currentManager);
}

bool SimReplacementHostLifecycle::Ready() const
{
    return CoreManagerInnerHostLifecycle::IsReady();
}
}
