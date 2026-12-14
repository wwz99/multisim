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
#ifndef OHOS_TELEPHONY_MULTISIM_DEVICE_RADIO_ROUTING_FREEZER_H
#define OHOS_TELEPHONY_MULTISIM_DEVICE_RADIO_ROUTING_FREEZER_H

#include <map>
#include <optional>
#include <set>
#include <vector>

#include "role_assignment/primary/radio_execution_port.h"

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Freezes one Primary protocol routing into a self-consistent member set.
 *
 * A frozen routing names the real native members that participate in one radio
 * protocol switch. Each native member must map to exactly one route with a
 * positive route revision, the declared target member must be present, and no
 * two members may contradict each other or share a route. Exact duplicates of
 * the same native member are collapsed to a single entry.
 *
 * @param[in] routing Observed Primary protocol routing to freeze.
 * @return The frozen routing with duplicate members removed, or no value when
 *         a route revision is absent, a route is claimed by two members, one
 *         native member is claimed on two routes, or the target member is not
 *         present in the member set.
 * @note This is a pure validation with no I/O or retained state. The returned
 *       member set preserves the observation's member order for the unique
 *       members.
 */
inline std::optional<SimPrimaryProtocolRouting> FreezePrimaryRouting(const SimPrimaryProtocolRouting &routing)
{
    std::map<uint32_t, SimRadioProtocolMember> byNativeMember;
    std::set<SimSlotId> routes;
    std::vector<SimRadioProtocolMember> unique;
    for (const auto &member : routing.simMembers_) {
        // A native member may appear only once; its second appearance must be
        // an exact duplicate of the first, otherwise the observation contradicts
        // itself and cannot be executed.
        const auto [existing, inserted] = byNativeMember.emplace(member.simNativeMember_, member);
        if (member.simRouteRevision_ == 0 || member.simRoute_.simLegacySlotId_ < 0 ||
            (inserted && !routes.insert(member.simRoute_).second) || !(existing->second == member)) {
            return std::nullopt;
        }
        if (inserted) {
            unique.push_back(member);
        }
    }
    if (!byNativeMember.count(routing.simTargetMember_)) {
        return std::nullopt;
    }
    SimPrimaryProtocolRouting frozen = routing;
    frozen.simMembers_ = std::move(unique);
    return frozen;
}
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_DEVICE_RADIO_ROUTING_FREEZER_H
