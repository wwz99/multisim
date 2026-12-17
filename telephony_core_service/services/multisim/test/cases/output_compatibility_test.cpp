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
 * Legacy side of the state publication scenario. Card reports pass through the
 * original SimStateHandle; only the RIL reply and the registry are controlled.
 */
#include "shared/output_compatibility_scenario.h"
#include "sim_protocol_test.h"

namespace SimGuard {
namespace {
/** @brief Reports one card and returns the outputs that the original state handler added. */
class LegacyPublicationTestDriver {
public:
    explicit LegacyPublicationTestDriver(StateProtocol &protocol) : simProtocol_(protocol) {}

    std::string Report(bool ready, bool registryFails)
    {
        const auto before = simProtocol_.Checkpoint(0);
        if (registryFails) {
            simProtocol_.FailNextRegistryUpdate();
        }
        simProtocol_.Change(0, ready ? DeviceCard {State::Ready, CardKind::Usim, "fixture-A"} : DeviceCard {});
        const auto after = simProtocol_.Checkpoint(0);
        return "registry=" + std::to_string(after.simRegistry_.size() - before.simRegistry_.size()) +
            " event=" + std::to_string(after.simCommonEvents_ - before.simCommonEvents_) +
            " observer=" + std::to_string(after.simStateObserverCalls_ - before.simStateObserverCalls_);
    }

private:
    StateProtocol &simProtocol_;
};
} // namespace

TEST_F(SimTest, StatePublicationRetriesOnlyAFailedRegistryUpdate)
{
    StateProtocol protocol(*this);
    protocol.Start(1);
    LegacyPublicationTestDriver driver(protocol);
    ExerciseStatePublicationCompatibility(BehaviorSide::Legacy, driver);
}
} // namespace SimGuard
