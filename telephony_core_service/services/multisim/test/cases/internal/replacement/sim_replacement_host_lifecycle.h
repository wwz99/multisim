// SPDX-License-Identifier: Apache-2.0
/** @file Coordinates one published SIM graph across the Linux Core and CMI consumers. */
#ifndef OHOS_TELEPHONY_MULTISIM_TEST_SIM_REPLACEMENT_HOST_LIFECYCLE_H
#define OHOS_TELEPHONY_MULTISIM_TEST_SIM_REPLACEMENT_HOST_LIFECYCLE_H

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>

#include "infrastructure/assembly/manager_publication.h"

namespace OHOS::Telephony {
class CoreServiceSim;
class ISimManager;
class ITelRilManager;
}

namespace OHOS::Telephony::MultiSim::Test {
/**
 * @brief Reuses the production Manager publication record to coordinate one Host instance.
 *
 * This Linux Host coordinator owns no SIM business graph and does not stop shared RIL. The backend closes its
 * graph after this object has sealed CoreServiceSim and CMI admission, then calls Revoke after graph drain.
 */
class SimReplacementHostLifecycle final {
public:
    /**
     * @brief Publishes one initialized SIM graph through the Core and CMI consumer routes.
     * @param[in] manager Non-null CMI adapter and publication identity.
     * @param[in] ril Optional RIL retained by the CMI registry.
     * @param[in] core Non-null Core consumer, borrowed until revocation.
     * @param[in] manualIngress Optional separate Core adapter from the same SIM graph; Core retains it until revocation.
     * @return Whether both routes were published under one Host generation.
     */
    bool Publish(const std::shared_ptr<ISimManager> &manager, const std::shared_ptr<ITelRilManager> &ril,
        CoreServiceSim *core, const std::shared_ptr<ISimManager> &manualIngress = {});
    /** @brief Seals both supported consumers and waits for calls already accepted at those boundaries. */
    bool CloseAndWait(std::chrono::milliseconds timeout);
    /** @brief Waits until this CMI generation rejects all newly arrived IMS calls. */
    bool WaitForClose(std::chrono::milliseconds timeout) const;
    /** @brief Revokes only this closed, drained generation and releases the coordinator's references. */
    bool Revoke();
    /** @return False when a token from the released generation is denied against the current publication. */
    bool PreviousPublicationCannotRevoke(const std::shared_ptr<ISimManager> &currentManager) const;
    /** @return True while the coordinated Host CMI publication accepts IMS queries. */
    bool Ready() const;
    /** @return The monotonic CMI publication token, or zero before publication. */
    uint64_t Publication() const { return simPublication_.load(); }
    /** @return True while this coordinator still owns a published graph identity. */
    bool Published() const { return simManager_ != nullptr; }
    /** @return The currently coordinated Manager control block. */
    const std::shared_ptr<ISimManager> &Manager() const { return simManager_; }

private:
    CoreServiceSim *simCore_ {nullptr};
    std::shared_ptr<ISimManager> simManager_;
    std::unique_ptr<SimManagerPublicationSequence> simSequence_;
    std::atomic<uint64_t> simPublication_ {0};
    uint64_t simPreviousPublication_ {0};
    bool simClosed_ {false};
    mutable std::mutex simMutex_;
};
}
#endif
