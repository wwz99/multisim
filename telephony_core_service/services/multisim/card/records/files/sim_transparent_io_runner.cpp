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
 * Bounded-wait transparent IO with the Legacy cache semantics: the cache survives a submission and
 * serves a caller whose request stays unanswered. Every submission owns its completion, so that
 * overlapping or late replies reach the caller that asked and nobody else.
 */
#include "sim_transparent_io_runner.h"

namespace OHOS::Telephony::MultiSim {
int SimTransparentIoRunner::SubmitIo(const SimEfIoRequest &request, SimTransparentIoPort &port,
    std::chrono::milliseconds wait, SimEfIoResponse &response)
{
    const auto submission = std::make_shared<SimSubmission>();
    {
        std::lock_guard<std::mutex> lock(simMutex_);
        submission->simNumber_ = ++simLastSubmission_;
        // The cached words deliberately survive a submission: they are the view of a caller that gets no reply.
        submission->simResponse_ = simCached_;
    }
    const int submitted = port.Submit(request, [this, submission](const SimEfIoResponse &reply) {
        std::lock_guard<std::mutex> lock(simMutex_);
        submission->simResponse_ = reply;
        submission->simReplied_ = true;
        // A later submission must not read this reply from the cache as its own.
        if (submission->simNumber_ == simLastSubmission_) {
            simCached_ = reply;
        }
    });
    port.AwaitReply(wait, [this, submission]() {
        std::lock_guard<std::mutex> lock(simMutex_);
        return submission->simReplied_;
    });

    std::lock_guard<std::mutex> lock(simMutex_);
    response = submission->simResponse_;
    return submitted;
}

SimEfIoResponse SimTransparentIoRunner::LastResponse() const
{
    std::lock_guard<std::mutex> lock(simMutex_);
    return simCached_;
}
} // namespace OHOS::Telephony::MultiSim
