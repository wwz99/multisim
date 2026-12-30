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

#ifndef SIM_TEST_ESIM_LOCAL_COMPATIBILITY_SCENARIO_H
#define SIM_TEST_ESIM_LOCAL_COMPATIBILITY_SCENARIO_H

#include "behavior_trace.h"

namespace SimGuard {
/** @brief Inputs to either manager. Negative observer indices stand for a null recipient. */
struct EsimLocalTestScenario {
    std::string simOperation_;
    int32_t simSlot_;
    int32_t simWhat_ = 0;
    int32_t simValue_ = 0;
    int32_t simObserver_ = 0;
};

/** @brief Compares deliveries after each step, including steps required to leave both queues empty.
 * @tparam Driver Synchronous adapter draining both recipients before it returns.
 * @param[in] side Backend driving a fresh feature-enabled manager with one file and three event slots.
 * @param[in] run Adapter borrowed until the last row completes.
 */
template<class Driver>
void ExerciseEsimLocal(BehaviorSide side, const Driver &run)
{
    BehaviorTrace trace(side);
    auto check = [&trace, &run](const char *id, const EsimLocalTestScenario &row, const char *expected = "|") {
        const auto input = row.simOperation_ + "/" + std::to_string(row.simSlot_) + "/" +
            std::to_string(row.simWhat_) + "/" + std::to_string(row.simValue_) + "/" + std::to_string(row.simObserver_);
        trace.Check("EsimLocal", id, input, expected, run(row));
    };
    check("no-file", {"support", 1}, "0|");
    check("reserved", {"support", 2}, "0|");
    check("supported", {"support", 0}, "1|");
    check("bad-switch", {"switch", 2}, "83886087/77/0|");
    check("card-rejection", {"switch", 0}, "0/10002/1|");
    check("bad-ca", {"ca", -1, 0, 1}, "83886100/83886100/1|");
    check("absent", {"ca", 1, 0, 1}, "0/0/0|");
    check("present", {"ca", 0, 0, 1}, "0/0/1|");
    check("neighbor", {"read", 1}, "0/0|");
    check("clear", {"ca", 0}, "0/0/0|");
    check("null", {"add", 0, 1131, 0, -1});
    check("negative", {"add", -1, 1131});
    check("overflow", {"add", 3, 1131});
    check("initial", {"add", 2, 1131}, "1131=0|");
    check("duplicate", {"add", 1, 1131}, "1131=0|");
    check("count", {"send", 0, 1131, 7}, "1131=7|");
    check("invalid-source", {"send", 3, 1131, 9});
    check("replay", {"add", 1, 1131, 0, 1}, "|1131=7");
    check("bad-remove", {"remove", -1, 1131});
    check("null-remove", {"remove", 0, 1131, 0, -1});
    check("fanout", {"send", 2, 1131, -4}, "1131=-4|1131=-4");
    check("start", {"add", 0, 1121});
    check("remove-other-slot", {"remove", 0, 1131});
    check("removed", {"send", 1, 1131, 6}, "|1131=6");
    check("source-slot", {"send", 2, 1121, 79}, "1121=2|");
    check("last", {"add", 2, 1140});
    check("inclusive", {"send", 1, 1140, 95}, "1140=1|");
    check("before", {"add", 0, 1120});
    check("below", {"send", 1, 1120, 5});
    check("after", {"add", 0, 1141});
    check("above", {"send", 1, 1141, 6});
    check("remove", {"remove", 1, 1121});
    check("late", {"send", 0, 1121, 80});
    trace.Publish(0, 0x16029f4f0459693aULL);
}
} // namespace SimGuard
#endif // SIM_TEST_ESIM_LOCAL_COMPATIBILITY_SCENARIO_H
