// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "core_service_sim.h"
#include "sim_manager.h"
// The vendor hook wrapper is reachable so LD-28 appends can observe the STK user-confirmation offer.
#include "telephony_ext_wrapper.h"
#include <chrono>
#include <condition_variable>
#include <mutex>

namespace Sim028Host {
/**
 * @brief Narrow Host-only coordinator for real Core and Legacy manager shutdown.
 *
 * It sequences Core call drain before manager Stop. It is not a production Core
 * coordinator, has no RIL stop right, and reports only the boundaries it observes.
 */
class CoreLegacyHostStop final {
public:
    enum class Result { Drained, CoreCallbacksInFlight, ManagerStopFailed, AlreadyStopping };
    CoreLegacyHostStop(OHOS::Telephony::CoreServiceSim &core,
        const std::shared_ptr<OHOS::Telephony::SimManager> &manager)
        : simCore_(core), simManager_(manager) {}

    bool WaitUntilStopping(std::chrono::milliseconds timeout = std::chrono::seconds(3))
    {
        std::unique_lock<std::mutex> lock(simStateMutex_);
        return simChanged_.wait_for(lock, timeout, [this] { return simIsStopping_ || simDrained_; });
    }

    Result StopAndDrain(std::chrono::milliseconds timeout = std::chrono::seconds(3))
    {
        std::shared_ptr<OHOS::Telephony::SimManager> manager;
        {
            std::lock_guard<std::mutex> lock(simStateMutex_);
            if (simDrained_) { return Result::Drained; }
            if (simIsStopping_) { return Result::AlreadyStopping; }
            simIsStopping_ = true;
            simChanged_.notify_all();
            manager = simManager_;
        }
        simCore_.StopAccepting();
        if (!simCore_.WaitForAcceptedCallsDrained(timeout)) {
            FinishAttempt(false);
            return Result::CoreCallbacksInFlight;
        }
        if (!manager || !manager->Stop()) {
            FinishAttempt(false);
            return Result::ManagerStopFailed;
        }
        FinishAttempt(true);
        return Result::Drained;
    }
private:
    void FinishAttempt(bool drained)
    {
        std::lock_guard<std::mutex> lock(simStateMutex_);
        simDrained_ = drained;
        simIsStopping_ = false;
    }
    OHOS::Telephony::CoreServiceSim &simCore_;
    std::shared_ptr<OHOS::Telephony::SimManager> simManager_;
    std::mutex simStateMutex_;
    std::condition_variable simChanged_;
    bool simIsStopping_ {false};
    bool simDrained_ {false};
};
} // namespace Sim028Host
