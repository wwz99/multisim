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
 * Bounded-wait transparent IO with the Legacy cache semantics: the cache survives a submission,
 * the reply of the latest submission overwrites it (even after the caller stopped waiting), the
 * reply of an earlier submission is dropped, and the wait itself never reports success on its own.
 */
#include "sim_transparent_io_runner.h"

namespace OHOS::Telephony::MultiSim {
int SimTransparentIoRunner::SubmitIo(const SimEfIoRequest &request, SimTransparentIoPort &port,
    std::chrono::milliseconds wait)
{
    std::uint64_t submission = 0;
    {
        std::lock_guard<std::mutex> lock(simMutex_);
        submission = ++simSubmission_;
        // Only the completion flag resets; the cached words deliberately survive a submission.
        simReplied_.store(false);
    }
    const int submitted = port.Submit(request, [this, submission](const SimEfIoResponse &reply) {
        std::lock_guard<std::mutex> lock(simMutex_);
        if (submission != simSubmission_) {
            return; // A later submission waits for its own reply and must not take this one for it.
        }
        simCached_ = reply;
        simReplied_.store(true);
    });
    // The host bounds the wait. An elapsed budget returns the submission value, and a reply that lands after it still
    // overwrites the cache unless a later submission has taken over.
    port.AwaitReply(wait, [this]() { return simReplied_.load(); });

    return submitted;
}

const SimEfIoResponse &SimTransparentIoRunner::LastResponse() const
{
    std::lock_guard<std::mutex> lock(simMutex_);
    return simCached_;
}
} // namespace OHOS::Telephony::MultiSim
