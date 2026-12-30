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

/*
 * Transparent elementary-file IO runner (P2.5-T01). It reproduces the Legacy GetSimIO contract:
 * the call returns the value the port reported for accepting the submission, a reply copies its
 * status words and payload into a cache that is never cleared before the next submission, and an
 * unanswered request times out with the stale cached words while a late reply still records them.
 * Callers may overlap: a reply completes the submission it answers, and it reaches the cache only
 * while no later submission exists.
 */
#ifndef MULTISIM_CARD_RECORDS_FILES_SIM_TRANSPARENT_IO_RUNNER_H
#define MULTISIM_CARD_RECORDS_FILES_SIM_TRANSPARENT_IO_RUNNER_H

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>

namespace OHOS::Telephony::MultiSim {
/** @brief One transparent IO request toward the modem side. */
struct SimEfIoRequest {
    unsigned simFileId_ = 0;
    std::string simPath_;
    int simP1_ = 0;
    int simP2_ = 0;
    int simP3_ = 0;
    std::string simData_;
};

/** @brief Status words and payload of one completed IO reply. */
struct SimEfIoResponse {
    int simSw1_ = 0;
    int simSw2_ = 0;
    std::string simPayload_;
};

/**
 * @brief Submission port the runner drives; the reply callback may fire later than the call.
 *
 * The host behind this port owns the clock and the waiting thread, as SimLegacyPrimaryWaitPort does for Primary.
 */
class SimTransparentIoPort {
public:
    using ReplyHandler = std::function<void(const SimEfIoResponse &)>;

    virtual ~SimTransparentIoPort() = default;

    /**
     * @brief Accepts one request; returns the submission result and keeps @param onReply for the device reply.
     * @param[in] request Request accepted from the runner.
     * @param[in] onReply Handler to invoke once with the device reply of this request, also when it comes late.
     */
    virtual int Submit(const SimEfIoRequest &request, const ReplyHandler &onReply) = 0;

    /**
     * @brief Blocks the synchronous caller until its own reply is recorded or the budget has elapsed.
     * @param[in] budget Longest time to wait under the host's clock.
     * @param[in] replied Predicate that turns true once the reply of this caller's request is recorded. It borrows the
     *     runner and must not be called after this method returns. The host calls it without holding a lock that
     *     the reply handler needs.
     */
    virtual void AwaitReply(std::chrono::milliseconds budget, const std::function<bool()> &replied) = 0;
};

/** @brief Bounded-wait transparent IO runner with a persistent response cache. */
class SimTransparentIoRunner {
public:
    SimTransparentIoRunner() = default;

    /**
     * @brief Submits the request, waits up to the bound for the reply, and returns the submission value.
     * @param[in] request Request to accept by the port.
     * @param[in] port Submission port owning the device reply and the wait for it.
     * @param[in] wait Maximum time to wait for the reply before returning the stale view.
     * @param[out] response Reply to this request, or the words cached at its submission when it stayed unanswered.
     */
    int SubmitIo(const SimEfIoRequest &request, SimTransparentIoPort &port, std::chrono::milliseconds wait,
        SimEfIoResponse &response);

    /**
     * @brief Returns a copy of the cached response words; unchanged after a timed-out request.
     */
    SimEfIoResponse LastResponse() const;

private:
    /** @brief Completion of one submission, shared by its caller and its reply handler; guarded by simMutex_. */
    struct SimSubmission {
        std::uint64_t simNumber_ = 0;
        bool simReplied_ = false;
        SimEfIoResponse simResponse_;
    };

    mutable std::mutex simMutex_;
    SimEfIoResponse simCached_;
    std::uint64_t simLastSubmission_ = 0; // Under simMutex_; only the latest submission may write the cache.
};
} // namespace OHOS::Telephony::MultiSim
#endif
