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

#ifndef OHOS_TELEPHONY_MULTISIM_ASSIGNMENT_API_PRIMARY_EXECUTION_H
#define OHOS_TELEPHONY_MULTISIM_ASSIGNMENT_API_PRIMARY_EXECUTION_H
#include "infrastructure/assembly/slot_catalog.h"
namespace OHOS::Telephony::MultiSim {
/**
 * @brief Selects the execution branch for a Primary assignment.
 *
 * ThreePhaseProtocol performs the Radio CHECK/UPDATE/COMPLETE sequence;
 * WithoutModemRestart uses the dedicated Primary command; AlreadyPrimary only
 * updates parameters; VendorRouteMapping delegates the target mapping first.
 */
enum class SimPrimarySwitchMode { ThreePhaseProtocol, WithoutModemRestart, AlreadyPrimary, VendorRouteMapping };
/** @brief Legacy wait budget for a dedicated Primary switch, in milliseconds. */
inline constexpr uint64_t LEGACY_DEDICATED_PRIMARY_WAIT_MS = 45000;
/** @brief Per-protocol-round deadline used by the tracked-host path, in milliseconds. */
inline constexpr uint64_t LEGACY_PRIMARY_PROTOCOL_DEADLINE_MS = 45000;
/** @brief Legacy wait budget for an ordinary three-phase Primary switch, in milliseconds. */
inline constexpr uint64_t LEGACY_ORDINARY_PRIMARY_WAIT_MS = 60000;
/** @brief Legacy delay before a failed protocol round is retried, in milliseconds. */
inline constexpr uint64_t LEGACY_PRIMARY_PROTOCOL_RETRY_MS = 1000;
/** @brief Number of automatic attempts that Legacy makes after the first failed protocol round. */
inline constexpr uint32_t LEGACY_PRIMARY_PROTOCOL_MAX_RETRIES = 5;
/**
 * @brief Answer of the original API when a Primary switch fails or times out at the device.
 *
 * The number is TELEPHONY_ERR_LOCAL_PTR_NULL of telephony_errors.h. The name does not describe the failure, but
 * callers of the original API receive this value from Legacy and may compare it.
 */
inline constexpr int32_t LEGACY_PRIMARY_DEVICE_FAILURE = 83886087;
/**
 * @brief Identifies where a plan writes Primary parameters relative to Radio work.
 */
enum class SimParameterWritePosition { BeforeDevice, AfterDevice, WithoutDevice };
/**
 * @brief Authoritative inputs used to choose one Primary-switch execution branch.
 *
 * Device capabilities and current routing observations are supplied by the
 * Radio port; unknown capability is not interpreted as false, modem zero, or
 * inferred from catalog size.
 */
struct SimPrimaryDecisionFacts {
    /** @brief Requested slot and its required Radio resource domain. */
    SimSlotDescriptor simTarget_;
    /** @brief Whether compatibility input marks the request as user initiated. */
    bool simUserSet_;
    /** @brief Whether the dedicated no-modem-restart command is supported. */
    bool simDedicatedPrimaryRilSupported_;
    /** @brief Whether current observation already places the target on modem zero. */
    bool simAlreadyOnPrimaryModem_;
    /** @brief Whether account-owned vendor route mapping must run before assignment. */
    bool simVendorMappingRequired_;
};
} // namespace OHOS::Telephony::MultiSim
#endif
