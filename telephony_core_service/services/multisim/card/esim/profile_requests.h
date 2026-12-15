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
// These request facts do not provide a false success or a device execution path.

#ifndef OHOS_TELEPHONY_MULTISIM_RUNTIME_EUICC_PROFILE_REQUESTS_H
#define OHOS_TELEPHONY_MULTISIM_RUNTIME_EUICC_PROFILE_REQUESTS_H

#include <string>
#include "infrastructure/request/request_context.h"

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Verified physical eUICC domain and port routing for one product revision.
 *
 * It must be supplied by an authoritative device/product mapping, not derived
 * from legacy port arguments or labels.
 */
struct SimVerifiedPortRoute {
    /** Verified physical eUICC endpoint domain. */
    std::string simPhysicalEuiccDomain_;
    /** Product-defined port index within that domain. */
    int32_t simPortIndex_;
    /** Product route revision matching the verification source. */
    uint64_t simRouteRevision_;
};
/** @brief Inputs retained across one local eSIM profile switch primitive. */
struct SimSwitchProfileRequest {
    /** Original request association and step identity. */
    SimRequestContext simContext_;
    /** Current Card application target supplied by compatibility. */
    SimCardApplicationTarget simTarget_;
    /** ICCID expected for the transition; not a generic account identity. */
    std::string simIccid_;
    /** Legacy argument preserved exactly for the installed product MEP branch. */
    int32_t simLegacyPortIndex_;
    /** Original compatibility flag; its presence does not prove APDU encoding. */
    bool simForceDisableProfile_;
    /** Missing route remains absent; it never substitutes zero for the legacy port. */
    std::optional<SimVerifiedPortRoute> simVerifiedRoute_;
    /** Initiator-provided monotonic deadline; its unit is defined by the owner clock. */
    uint64_t simExpectedTransitionDeadline_;
};
/** @brief Legacy outer result and optional card-enum output from the primitive. */
struct SimEuiccPrimitiveResult {
    int32_t simOuterLegacyResult_;
    std::optional<int32_t> simCardEnumResult_;
};
/**
 * @brief Execution facts retained before projecting a local profile legacy result.
 *
 * A card-enum value is absent when the invalid slot/File path did not call the
 * primitive. A valid File failure can still reach the legacy preference node.
 */
struct SimLocalProfileExecutionResult {
    /** Original outer/card legacy result pair. */
    SimEuiccPrimitiveResult simLegacy_;
    /** A valid slot/File returned, even when its card-enum result reports failure. */
    bool simReachedLegacyPreferenceNode_;
    /** Command effect knowledge retained for session/resource reconciliation. */
    SimEffectKnowledge simEffect_;
    /** Local channel observation; full resource reuse still requires command evidence. */
    bool simChannelUseEnded_;
};
/** @brief Original step and card session for an expected local profile transition. */
struct SimLocalProfileTransitionRef {
    SimStepRef simStep_;
    SimSessionRef simOriginalSession_;
};
} // namespace OHOS::Telephony::MultiSim

#endif // OHOS_TELEPHONY_MULTISIM_RUNTIME_EUICC_PROFILE_REQUESTS_H
