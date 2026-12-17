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
 * Binds the output scenarios to the Target output component of commit
 * a9bef0350. This file is outside every build list of the current tree;
 * behavior_guardrail.py copies it into an isolated checkout of that commit.
 */
#include <gtest/gtest.h>

#include "../../shared/output_compatibility_scenario.h"
#include "infrastructure/compatibility/events/legacy_output_adapter.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
/** @brief Feeds card reports to the recorded timeline and counts what it publishes. */
class RecordedPublicationTestDriver final : public SimPublicNotificationSink {
public:
    void AcceptPublicNotification(const SimPublicNotification &notification) override
    {
        simRegistry_ += notification.simKind_ == SimPublicNotificationKind::RegistryUpdate;
        simEvents_ += notification.simKind_ == SimPublicNotificationKind::SimStateEvent;
        simObservers_ += notification.simKind_ == SimPublicNotificationKind::StateChanged;
    }
    std::string Report(bool ready, bool)
    {
        simRegistry_ = simEvents_ = simObservers_ = 0;
        // The recorded facts and sink have no field for a failed registry update, so it cannot be passed on.
        simTimeline_.PublishStateTransition({SimSlotId {0}, ready != simReady_, ready != simReady_,
            ready ? std::make_optional(SimDedicatedStateKind::Ready) : std::nullopt, ready}, *this);
        simReady_ = ready;
        while (simTimeline_.DispatchNext(*this)) {
        }
        return "registry=" + std::to_string(simRegistry_) + " event=" + std::to_string(simEvents_) + " observer=" +
            std::to_string(simObservers_);
    }

private:
    SimPublicNotificationTimeline simTimeline_;
    bool simReady_ {false};
    int simRegistry_ {0};
    int simEvents_ {0};
    int simObservers_ {0};
};
} // namespace

TEST(RecordedOutputCompatibility, StatePublication)
{
    RecordedPublicationTestDriver driver;
    SimGuard::ExerciseStatePublicationCompatibility(SimGuard::BehaviorSide::Target, driver);
}
} // namespace OHOS::Telephony::MultiSim::Test
