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

#ifndef SIM_HOST_ABILITY_OBSERVER_H
#define SIM_HOST_ABILITY_OBSERVER_H

#include <map>
#include "system_ability_status_change_stub.h"

namespace Sim028Host {
/** @brief Local SA registration set for synchronous add/remove notifications on the fixture thread. */
class RecordingAbilityManager {
public:
    /** @brief Start recording synchronous platform calls on this thread. */
    RecordingAbilityManager()
    {
        g_simRecorder_ = this;
    }
    /** @brief Restore the unavailable platform before the fixture releases the listeners. */
    ~RecordingAbilityManager()
    {
        g_simRecorder_ = nullptr;
    }
    RecordingAbilityManager(const RecordingAbilityManager &) = delete;
    RecordingAbilityManager &operator=(const RecordingAbilityManager &) = delete;

    /**
     * @brief Dispatch only to a currently subscribed ability, retaining its listener through self-removal.
     * @param[in] id SA whose availability changed.
     * @param[in] available True for addition, false for removal.
     */
    void Notify(int32_t id, bool available) const
    {
        const auto entry = simListeners_.find(id);
        if (entry == simListeners_.end()) {
            return;
        }
        const auto listener = std::static_pointer_cast<OHOS::SystemAbilityStatusChangeStub>(entry->second);
        if (available) {
            listener->OnAddSystemAbility(id, "");
        } else {
            listener->OnRemoveSystemAbility(id, "");
        }
    }

    // Borrowed only during the synchronous SA calls made inside this fixture scope.
    inline static thread_local RecordingAbilityManager *g_simRecorder_ = nullptr;
    std::map<int32_t, OHOS::sptr<OHOS::ISystemAbilityStatusChange>> simListeners_;
};
} // namespace Sim028Host
#endif
