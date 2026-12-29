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
 * a reply overwrites it (even one that arrives after the caller stopped waiting), and the wait
 * itself never reports success on its own.
 */
#include "sim_transparent_io_runner.h"

namespace OHOS::Telephony::MultiSim {
int SimTransparentIoRunner::SubmitIo(const SimEfIoRequest &request, SimEfIoPort &port, std::chrono::milliseconds wait)
{
    // Only the completion flag resets; the cached words deliberately survive a submission.
    simReplied_.store(false);
    const int submitted = port.Submit(request, [this](const SimEfIoResponse &reply) {
        {
            std::lock_guard<std::mutex> lock(simMutex_);
            simCached_ = reply;
        }
        simReplied_.store(true);
    });
    // Bounded polling keeps the Legacy contract: the deadline returns the submission value, and
    // a reply that lands after it still overwrites the cache for the next caller.
    const auto deadline = std::chrono::steady_clock::now() + wait;
    while (!simReplied_.load() && std::chrono::steady_clock::now() < deadline) {
    }

    return submitted;
}

const SimEfIoResponse &SimTransparentIoRunner::LastResponse() const
{
    std::lock_guard<std::mutex> lock(simMutex_);
    return simCached_;
}
} // namespace OHOS::Telephony::MultiSim
