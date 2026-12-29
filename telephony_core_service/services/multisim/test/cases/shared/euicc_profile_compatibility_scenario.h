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

#ifndef SIM_TEST_EUICC_PROFILE_COMPATIBILITY_SCENARIO_H
#define SIM_TEST_EUICC_PROFILE_COMPATIBILITY_SCENARIO_H

#include <cstdint>
#include <string>

#include "behavior_trace.h"

namespace SimGuard {
/** @brief Ordered operations on a single generation, with independent ordinary and notification files. */
enum class ProfileRead { EID, INVENTORY, INFO, LIST, RETRIEVE_LIST, RETRIEVE, REMOVE };

/** @brief A synthetic card reply. Empty command denotes either a cache hit or a refused open. */
struct ProfileReadTestScenario {
    ProfileRead simRead_;
    int32_t simPort_;
    int32_t simArgument_;
    std::string simCommand_;
    std::string simResponse_;
};

/** @brief Compares card outputs and the ordinary file's cached port after every operation.
 * @tparam Driver Callable returning the observed output for one row.
 * @param[in] side Actual backend.
 * @param[in] run Synchronous adapter borrowing the current row until all of its replies have joined.
 */
template<class Driver>
void ExerciseProfileReads(BehaviorSide side, const Driver &run)
{
    BehaviorTrace trace(side);
    // Bind the wire input and synthetic reply to each reviewed row alongside the operation arguments.
    auto check = [&trace, &run](const char *id, const ProfileReadTestScenario &row, const char *expected) {
        const auto input = std::to_string(row.simPort_) + "/" + std::to_string(row.simArgument_) + " " +
            row.simCommand_ + " " + row.simResponse_;
        trace.Check("ProfileRead", id, input, expected, run(row));
    };
    check("eid", {ProfileRead::EID, 0, 0, "BF3E035C015A", "BF3E065A0489012345"}, "0 89012345 0");
    check("cached", {ProfileRead::EID, 0, 0, "", ""}, "0 89012345 0");
    check("port", {ProfileRead::INFO, 3, 0, "BF2200", "BF22058203010203"}, "0 0 BF22058203010203 3");
    check("stock", {ProfileRead::INVENTORY, 0, 0, "BF2D0D5C0B5A909192B79F709599BF76",
        "BF2D0CA00AE3085A0221439F240107"}, "0 0 1 1234/7 3");
    check("empty", {ProfileRead::INVENTORY, 0, 0, "BF2D0D5C0B5A909192B79F709599BF76", "BF2D02A000"}, "0 0 0 3");
    check("switch", {ProfileRead::INFO, 9, 0, "", "refused"}, "0 10002  9");
    check("list", {ProfileRead::LIST, 4, 15, "BF2804810204F0", "BF280FA00DBF2F0A8001250C014181020780"},
        "0 1 37/A/1/BF2F0A8001250C014181020780 9");
    check("bulk", {ProfileRead::RETRIEVE_LIST, 4, 2, "BF2B06A00481020640",
        "BF2B11A00F300DBF2F0A8001260C014281020640"}, "0 0 9");
    check("list-error", {ProfileRead::LIST, 5, 1, "BF280481020780", "BF2803810101"},
        "0 1 38/B/2/300DBF2F0A8001260C014281020640 9");
    check("item", {ProfileRead::RETRIEVE, 5, 37, "BF2B05A003800125",
        "BF2B11A00F300DBF2F0A8001250C014181020780"}, "0 37/A/1/300DBF2F0A8001250C014181020780 9");
    check("missing", {ProfileRead::RETRIEVE, 5, 38, "BF2B05A003800126", "BF2B02A000"}, "0 0//0/ 9");
    check("remove", {ProfileRead::REMOVE, 6, 257, "BF300480020101", "BF3003800107"}, "0 7 9");
    check("remove-error", {ProfileRead::REMOVE, 6, 37, "", "refused"}, "0 10002 9");
    trace.Publish(0, 0x51826861c83994ceULL);
}
} // namespace SimGuard
#endif // SIM_TEST_EUICC_PROFILE_COMPATIBILITY_SCENARIO_H
