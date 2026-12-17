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

/** @brief Callback with its address as Binder identity. */
class FakeAccountCallback final : public SimAccountCallbackPort {
public:
    void OnSimAccountChanged() override { ++simCalls_; }
    const void *Identity() const override { return this; }
    unsigned simCalls_ {0};
};

/** @brief Runs registration operations on the recorded callback registry. */
class RecordedCallbackTestDriver final : public SimAccountCallbackHostPort {
public:
    bool AllocateDeathRecipient(const SimAccountCallbackPort &) override { return true; }
    bool AttachDeathRecipient() override { return true; }
    void UpdateIccAccount() override {}

    std::string Operate(SimGuard::CallbackAction action, int index)
    {
        const auto callback = simCallbacks_[index];
        switch (action) {
            case SimGuard::CallbackAction::RegisterNull:
                return NameOf(simRegistry_.Register(0, nullptr, *this));
            case SimGuard::CallbackAction::Register:
                return NameOf(simRegistry_.Register(0, callback, *this));
            case SimGuard::CallbackAction::Unregister:
                return NameOf(simRegistry_.Unregister(callback));
            case SimGuard::CallbackAction::Die:
                simRegistry_.OnRemoteDied(callback);
                return "died";
            default:
                // The recorded registry has no stop entry; callers can only continue to notify.
                return "stopped";
        }
    }
    void ChangeAccounts() { simRegistry_.Notify(*this); }
    unsigned CallCount(int index) const { return simCallbacks_[index]->simCalls_; }

private:
    static std::string NameOf(SimAccountCallbackResult result)
    {
        switch (result) {
            case SimAccountCallbackResult::Success:
                return "success";
            case SimAccountCallbackResult::ArgumentNull:
                return "argument-null";
            case SimAccountCallbackResult::MissingCallback:
                return "missing";
            default:
                return "allocation-failed";
        }
    }

    std::array<std::shared_ptr<FakeAccountCallback>, 2> simCallbacks_ {std::make_shared<FakeAccountCallback>(),
        std::make_shared<FakeAccountCallback>()};
    SimAccountCallbackRegistry simRegistry_;
};
} // namespace

TEST(RecordedOutputCompatibility, StatePublication)
{
    RecordedPublicationTestDriver driver;
    SimGuard::ExerciseStatePublicationCompatibility(SimGuard::BehaviorSide::Target, driver);
}

TEST(RecordedOutputCompatibility, AccountCallbacks)
{
    RecordedCallbackTestDriver driver;
    SimGuard::ExerciseAccountCallbackCompatibility(SimGuard::BehaviorSide::Target, driver);
}
} // namespace OHOS::Telephony::MultiSim::Test
