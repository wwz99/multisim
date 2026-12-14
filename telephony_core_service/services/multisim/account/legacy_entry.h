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
// TARGET ARCHITECTURE SKELETON / PROPOSED: 仅接入 testonly 骨架构建，尚未接入生产，未转移写权。
// Design: docs/SIM_Target_Architecture_Design_v1.2.md §4.2、§9.3 SIM-024、§11.2。
// 未定义的方法有意仅保留声明；不提供伪成功或可执行设备路径。

#ifndef OHOS_TELEPHONY_MULTISIM_TOPOLOGY_API_LEGACY_ENTRY_H
#define OHOS_TELEPHONY_MULTISIM_TOPOLOGY_API_LEGACY_ENTRY_H

#include <optional>
#include <string>
#include <vector>
#include "account/topology_requests.h"

namespace OHOS::Telephony::MultiSim {
class SimSetShowNumberUseCase;
class SimShowNumberQuery;
class SimActivateUseCase;
class SimTopologyService;

/** @brief Typed result of one legacy account lookup without flattening target states. */
enum class SimLegacyAccountLookup { Success, NoCard, NotLoaded };

/** @brief Legacy target-resolution outcome; ArgumentInvalid maps the original argument error. */
enum class SimLegacyTargetSimIdStatus { Success, ArgumentInvalid };

/** @brief Read-only Account fields exposed through the legacy query seam. */
struct SimLegacyAccountInfo {
    int32_t simSimId_ {-1};
    int32_t simSlotIndex_ {-1};
    std::u16string simShowName_;
    std::u16string simShowNumber_;
    std::u16string simIccId_;
    bool simActive_ {false};
    std::optional<int32_t> simLegacyLabel_;
};

/** @brief One typed lookup result; @c simAccount_ is present only on Success. */
struct SimLegacyAccountLookupResult {
    SimLegacyAccountLookup simLookup_ {SimLegacyAccountLookup::NoCard};
    std::optional<SimLegacyAccountInfo> simAccount_;
};

/**
 * @brief Legacy-compatible query facade over the Account Owner.
 *
 * The facade preserves the original sparse-simId and active-first behavior while
 * keeping Account identity, Binding, and reload ownership in SimTopologyService.
 * A missing active Current row maps to INVALID_VALUE; a slot lookup returns
 * a typed NoCard/NotLoaded result instead of inventing a row.
 */
class SimLegacyAccountQuery final {
public:
    /** @brief Borrows the Account owner for the query lifetime. */
    explicit SimLegacyAccountQuery(const SimTopologyService &service) : simService_(service) {}
    /** @brief Returns the active Current slot for @p simId, or INVALID_VALUE (-1). */
    int32_t GetSlotId(int32_t simId) const;
    /** @brief Returns the Current simId for @p slot, or the legacy generic error (-1). */
    int32_t GetSimId(SimSlotId slot) const;
    /** @brief Returns the typed account projection for @p slot. */
    SimLegacyAccountLookupResult ReadAccount(SimSlotId slot) const;
    /** @brief Reads the legacy target simId for @p slot; sets zero on failure. */
    SimLegacyTargetSimIdStatus GetTargetSimId(SimSlotId slot, int32_t &simId) const;
    /** @brief Lists all accepted accounts; @p denied trims visible ICCID/number. */
    std::vector<SimLegacyAccountInfo> GetAllSimAccountInfoList(bool denied) const;
    /** @brief Lists active Current accounts; @p denied trims visible ICCID/number. */
    std::vector<SimLegacyAccountInfo> GetActiveSimAccountInfoList(bool denied) const;
private:
    /** @brief Borrowed Account owner; the facade owns no business state. */
    const SimTopologyService &simService_;
};
/**
 * @brief Delegates the legacy ordinary-activation entry to the Account use case.
 *
 * Compatibility sees only this seam, while the concrete use-case lifetime is
 * owned by Assembly. The function creates no additional runtime object or state.
 *
 * @param[in,out] entry Borrowed activation use-case owner.
 * @param[in] command Original ordinary activation command.
 * @return The original activation request identity issued by the use case.
 */
SimRequestId StartLegacyOrdinaryActivation(SimActivateUseCase &entry, const SimActivateCommand &command);
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_TOPOLOGY_API_LEGACY_ENTRY_H
