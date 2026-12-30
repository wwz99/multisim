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

#include "card/records/sim_voice_mail_write_view.h"

namespace OHOS::Telephony::MultiSim {
SimVoiceMailWrite SimVoiceMailWriteView::WritePayload(const std::string &cachedRecord, bool cacheAvailable)
{
    SimVoiceMailWrite decision;
    if (!cacheAvailable) {
        return decision;
    }
    // The characterized Legacy write sends the original cached record, not the modified bytes.
    decision.simDone_ = true;
    decision.simWrites_ = 1;
    decision.simWritten_ = cachedRecord;
    return decision;
}

bool SimVoiceMailWriteView::CfisAvailable(const std::string &cachedRecord)
{
    // The Legacy rule compares decoded bytes; the cache arrives as hex text, two characters each.
    const auto valueOf = [](char ch) -> int {
        if (ch >= '0' && ch <= '9') {
            return ch - '0';
        }
        if (ch >= 'a' && ch <= 'f') {
            return ch - 'a' + 10;
        }
        if (ch >= 'A' && ch <= 'F') {
            return ch - 'A' + 10;
        }
        return -1;
    };
    int bytes = 0;
    for (std::size_t index = 0; index + 1 < cachedRecord.size(); index += 2) {
        const int high = valueOf(cachedRecord[index]);
        const int low = valueOf(cachedRecord[index + 1]);
        if (high < 0 || low < 0) {
            return false;
        }
        ++bytes;
        if (((high << 4) | low) != 0xFF) {
            return true;
        }
    }
    return false;
}
} // namespace OHOS::Telephony::MultiSim
