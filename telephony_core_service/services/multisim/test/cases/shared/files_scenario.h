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
 * Shared card-type path table and transparent IO scenario for Legacy and Target (P2.5-T01).
 * Path rows drive the real card type through the status reply and read the request paths of
 * the elementary-file loads that the rebuilt controllers issue; one row per card family holds
 * the measured request path of every probed file ("- " when that family never sends one).
 * IO rows drive the real transparent GetSimIO entry with a controlled modem reply and compare
 * the return code plus the returned status words and payload, including the stale-cache
 * behavior of an unanswered request. File-id values are hex-formatted lowercase.
 */
#ifndef SIM_TEST_EF_FILES_SCENARIO_H
#define SIM_TEST_EF_FILES_SCENARIO_H

#include <cstdint>
#include <string>

#include "behavior_trace.h"

namespace SimGuard {
/** @brief Probed elementary files, in fixed output order (hex ids). */
inline constexpr unsigned EF_PATH_PROBES[] = {0x2FE2, 0x6FAD, 0x6F38, 0x6F3E, 0x6F3F, 0x6FCB, 0x6F13, 0x6F11, 0x6F41,
    0x6F02, 0x6F07};

/** @brief Card families under test; value is the status-reply simType the real chain parses. */
struct EfPathFamily {
    const char *simName_;
    int simType_;
    const char *simExpected_;
};

/**
 * @brief Legacy-measured rows. Expectations are frozen from the real graph probe; "- " marks a
 * file the family never sends at build time.
 */
inline constexpr EfPathFamily kEfPathFamilies[] = {
    {"family-sim", 1,
        "family=family-sim 2fe2=3F00 6fad=3F007F20 6f38=3F007F20 6f3e=3F007F20 6f3f=3F007F20 6fcb=3F007F20 "
        "6f13=3F007F20 6f11=3F007F20 6f41=- 6f02=- 6f07=-"},
    {"family-usim", 2,
        "family=family-usim 2fe2=3F00 6fad=3F007FFF 6f38=3F007FFF 6f3e=3F007FFF 6f3f=3F007FFF 6fcb=3F007FFF "
        "6f13=3F007FFF 6f11=3F007FFF 6f41=- 6f02=- 6f07=-"},
    {"family-isim", 11,
        "family=family-isim 2fe2=- 6fad=- 6f38=- 6f3e=- 6f3f=- 6fcb=- 6f13=- 6f11=- 6f41=- 6f02=3F007FFF 6f07=3F007FFF"},
    {"family-ruim", 4,
        "family=family-ruim 2fe2=3F00 6fad=- 6f38=- 6f3e=- 6f3f=- 6fcb=- 6f13=- 6f11=- 6f41=3F007F25 6f02=- 6f07=-"},
};

/** @brief One transparent IO case with its controlled reply and the Legacy-measured contract. */
struct SimIoCase {
    const char *simName_;
    int simMode_;  // 1 = reply with the words below, 2 = accept without any reply
    int simSw1_;
    int simSw2_;
    const char *simPayload_;
    const char *simExpected_;
};

/** @brief Legacy-measured IO rows: ok reply, unanswered timeout (stale cache), fresh reply again. */
inline constexpr SimIoCase kSimIoCases[] = {
    {"io-ok", 1, 144, 0, "0102", "ret=0 sw1=144 sw2=0 resp=0102"},
    {"io-timeout-stale", 2, 0, 0, "", "ret=0 sw1=144 sw2=0 resp=0102"},
    {"io-ok-again", 1, 109, 58, "", "ret=0 sw1=109 sw2=58 resp="},
};

/** @brief Source label of the path-table rows; backend_capabilities.json row_sources binds it. */
inline constexpr const char *EF_PATH_ROW_SOURCE = "ObserveEfPath";
/** @brief Source label of the transparent IO rows. */
inline constexpr const char *SIM_IO_ROW_SOURCE = "ObserveSimIo";
/** @brief Digest of the reviewed path-table families. */
inline constexpr uint64_t EF_PATH_INPUTS = 0xA4632E085535657CULL;
/** @brief Digest of the reviewed transparent IO cases. */
inline constexpr uint64_t SIM_IO_INPUTS = 0x53075C16A67050B8ULL;

/**
 * @brief Formats one family row: "family=<name> " plus "<hexId>=<path|- >" per probed file.
 * @param[in] family Family under test.
 * @param[in] readPath Returns the captured request path of a probed file id, or "" when absent.
 */
template<class ReadPath>
inline std::string FormatEfPathRow(const EfPathFamily &family, ReadPath &&readPath)
{
    static const char *hexDigits = "0123456789abcdef";
    std::string row = std::string("family=") + family.simName_;
    for (unsigned file : EF_PATH_PROBES) {
        std::string hex {hexDigits[(file >> 12) & 0xF], hexDigits[(file >> 8) & 0xF], hexDigits[(file >> 4) & 0xF],
            hexDigits[file & 0xF]};
        const std::string path = readPath(file);
        row += " ";
        row += hex;
        row += "=";
        row += path.empty() ? "-" : path;
    }
    return row;
}

/**
 * @brief Runs the shared path-table trace for Legacy and Target.
 * @param[in] side Backend that owns the driver callbacks.
 * @param[in] act Switches the real chain to one card family and waits for the rebuild.
 * @param[in] readPath Returns the captured request path of a probed file id, or "" when absent.
 */
template<class Act, class ReadPath>
void ExerciseEfPaths(BehaviorSide side, Act act, const ReadPath &readPath)
{
    BehaviorTrace trace(side);
    std::string operations;
    for (const auto &family : kEfPathFamilies) {
        act(family);
        operations += std::string(operations.empty() ? "" : " > ") + family.simName_;
        trace.Check(EF_PATH_ROW_SOURCE, family.simName_, operations, family.simExpected_,
            FormatEfPathRow(family, readPath));
    }
    trace.Publish(0, EF_PATH_INPUTS);
}

/**
 * @brief Runs the shared transparent IO trace for Legacy and Target.
 * @param[in] side Backend that owns the driver callbacks.
 * @param[in] act Performs one IO case on the real entry.
 * @param[in] read Returns "<ret> sw1=<w1> sw2=<w2> resp=<payload>" after the case settled.
 */
template<class Act, class Read>
void ExerciseSimIo(BehaviorSide side, Act act, Read read)
{
    BehaviorTrace trace(side);
    std::string operations;
    for (const auto &ioCase : kSimIoCases) {
        act(ioCase);
        operations += std::string(operations.empty() ? "" : " > ") + ioCase.simName_;
        trace.Check(SIM_IO_ROW_SOURCE, ioCase.simName_, operations, ioCase.simExpected_, read());
    }
    trace.Publish(0, SIM_IO_INPUTS);
}
} // namespace SimGuard
#endif
