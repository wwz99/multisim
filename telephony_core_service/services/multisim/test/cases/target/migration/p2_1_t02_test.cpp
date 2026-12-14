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
// Two-slot Card/Account timeline for trusted removal, mapping absence, and late
// physical replies. The test composes the production Card observation runtime,
// session registry, and Account topology; it records only events emitted by
// those objects and grants no additional production write authority.

#include "../account/discovery/topology_test_ports.h"

#include <array>
#include <optional>
#include <sstream>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "card/runtime/card_observation_runtime.h"
#include "card/state/session_registry.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
constexpr SimSubscriptionId kAdjacentSubscription {49};
constexpr SimSubscriptionId kOriginalSubscription {77};
constexpr SimSubscriptionId kReplacementSubscription {101};
constexpr SimSlotId kSubjectSlot {1};
constexpr SimSlotId kAdjacentSlot {0};
constexpr auto kReplacementIccid = "8900000000000000002";

/**
 * @brief Projects identity fields without exposing the production session layout to comparisons.
 * @param[in] binding Binding to project; no value stays no value.
 * @return Subscription, slot, and revision, or no value when the slot is unbound.
 */
auto BindingFields(const std::optional<SimBindingRef> &binding)
{
    using Fields = std::tuple<int32_t, int32_t, uint64_t>;
    return binding ? std::optional<Fields> {{binding->simSubscription_.simLegacySimId_,
                         binding->simSlot_.simLegacySlotId_, binding->simBindingRevision_}} : std::nullopt;
}

/**
 * @brief Projects epoch, application, and generation for a session-valued boundary.
 * @param[in] session Session to project; no value stays no value.
 * @return Epoch, slot, application key, and generation, or no value when absent.
 */
auto SessionFields(const std::optional<SimSessionRef> &session)
{
    using Fields = std::tuple<SimRuntimeEpoch, int32_t, std::string, uint64_t>;
    return session ? std::optional<Fields> {{session->simEpoch_, session->simApplication_.simSlot_.simLegacySlotId_,
                         session->simApplication_.simApplicationKey_, session->simSessionGeneration_}} : std::nullopt;
}

/**
 * @brief Projects the physical status fields that a neighboring event must not change.
 * @param[in] status Physical status to project.
 * @return Presence plus raw/state/type/reason, or no value when no observation exists.
 */
auto PhysicalFields(const std::optional<SimPhysicalCardStatus> &status)
{
    using Fields = std::tuple<bool, int, int, int, int>;
    return status ? std::optional<Fields> {{status->Present(), static_cast<int>(status->simRaw_),
                         static_cast<int>(status->simState_), static_cast<int>(status->simType_),
                         static_cast<int>(status->simReason_)}} : std::nullopt;
}

/**
 * @brief Projects one account view with its field revisions for neighbor invariance.
 * @param[in] account Account view to project.
 * @return View fields, or no value when the account or view is absent.
 */
auto AccountFields(const std::optional<SimAccountView> &account)
{
    using Fields = std::tuple<int32_t, SimAccountReadView, std::u16string, std::u16string, bool, uint64_t,
        std::array<uint64_t, 6>, std::optional<int32_t>>;
    if (!account) { return std::optional<Fields> {}; }
    const auto &fields = account->simFields_;
    return std::optional<Fields> {{account->simSubscription_.simLegacySimId_, account->simView_, account->simDisplayName_,
        account->simDisplayNumber_, account->simActiveProjection_, account->simIdentityRevision_,
        {fields.simName_, fields.simNumber_, fields.simActive_, fields.simLabel_, fields.simImsPreference_,
            fields.simPosition_},
        account->simLegacyLabel_}};
}

/**
 * @brief Projects a persisted provider row, including its position and reload-field mask.
 * @param[in] row Provider row to project.
 * @return Row identity, position, fields, and reload mask.
 */
auto RowFields(const SimAccountStorageRow &row)
{
    using Fields = std::tuple<int32_t, std::string, std::optional<int32_t>, std::u16string, std::u16string, bool,
        std::optional<int32_t>, std::optional<int32_t>, uint8_t>;
    return Fields {row.simSubscription_.simLegacySimId_, row.simIccid_,
        row.simLegacyPosition_ ? std::optional<int32_t> {row.simLegacyPosition_->simLegacySlotId_} : std::nullopt,
        row.simName_, row.simNumber_, row.simActive_, row.simLegacyLabel_, row.simImsPreference_,
        row.simValidReloadFields_};
}

/**
 * @brief Records Card-to-Account boundary events while forwarding to the production sink.
 *
 * The observer keeps the exact production behavior; it only captures the order,
 * source generation, and sequence of registration, discovery, and invalidation.
 * External Registry/Observer ordering is not observed here.
 */
class RecordingCardObservationSink final : public SimCardObservationSink {
public:
    /** @brief Boundary call class used for ordering assertions. */
    enum class EventKind { DiscoveryRegistered, DiscoveryStarted, SessionInvalidated };
    /** @brief One boundary call with its card application identity. */
    struct EventTestRecord {
        EventKind simKind_;
        SimSlotId simSlot_;
        uint64_t simGeneration_;
        uint64_t simSequence_;
    };

    /** @brief Binds the recording observer to the real Account observation sink. */
    explicit RecordingCardObservationSink(SimCardObservationSink &delegate) : simDelegate_(delegate) {}

    /**
     * @brief Records registration, then delegates the admission decision.
     * @param[in] observation Card discovery observation to admit.
     * @return The production sink's admission decision.
     * @see SimCardObservationSink::RegisterCardDiscoveryObservation
     */
    bool RegisterCardDiscoveryObservation(const SimCardDiscoveryObservation &observation) override
    {
        simEvents_.push_back({EventKind::DiscoveryRegistered, observation.simSession_.simApplication_.simSlot_,
            observation.simSession_.simSessionGeneration_, observation.simObservationSequence_});
        return simDelegate_.RegisterCardDiscoveryObservation(observation);
    }

    /**
     * @brief Delegates identity comparison without adding state.
     * @param[in] session Exact Card source session.
     * @param[in] iccid Observed ICCID.
     * @return Equality, or no value when no exact session is registered.
     * @see SimCardObservationSink::MatchesObservedIdentity
     */
    std::optional<bool> MatchesObservedIdentity(const SimSessionRef &session, const std::string &iccid) const override
    {
        return simDelegate_.MatchesObservedIdentity(session, iccid);
    }

    /**
     * @brief Delegates exact pending-identity revocation without adding state.
     * @param[in] session Exact Card source session.
     * @param[in] sequence Exact observation sequence.
     * @return Whether the pending identity was revoked.
     * @see SimCardObservationSink::RevokePendingIdentity
     */
    bool RevokePendingIdentity(const SimSessionRef &session, uint64_t sequence) override
    {
        return simDelegate_.RevokePendingIdentity(session, sequence);
    }

    /**
     * @brief Records discovery start, then delegates the Account pipeline.
     * @param[in] observation Observation whose discovery is starting.
     * @return Account discovery acceptance.
     * @see SimCardObservationSink::DiscoverAccount
     */
    SimDiscoveryAcceptance DiscoverAccount(const SimCardDiscoveryObservation &observation) override
    {
        simEvents_.push_back({EventKind::DiscoveryStarted, observation.simSession_.simApplication_.simSlot_,
            observation.simSession_.simSessionGeneration_, observation.simObservationSequence_});
        return simDelegate_.DiscoverAccount(observation);
    }

    /**
     * @brief Delegates an inbound Account observation without adding state.
     * @param[in] observation Inbound Card observation.
     * @see SimCardObservationSink::AcceptCardDiscoveryObservation
     */
    void AcceptCardDiscoveryObservation(const SimCardDiscoveryObservation &observation) override
    {
        simDelegate_.AcceptCardDiscoveryObservation(observation);
    }

    /**
     * @brief Records ordered invalidation, then delegates binding release.
     * @param[in] invalidation Ordered session invalidation.
     * @see SimCardObservationSink::AcceptCardSessionInvalidation
     */
    void AcceptCardSessionInvalidation(const SimCardSessionInvalidation &invalidation) override
    {
        simEvents_.push_back({EventKind::SessionInvalidated, invalidation.simInvalidatedSession_.simApplication_.simSlot_,
            invalidation.simInvalidatedSession_.simSessionGeneration_, invalidation.simObservationSequence_});
        simDelegate_.AcceptCardSessionInvalidation(invalidation);
    }

    /** @brief Boundary events in production emission order. */
    std::vector<EventTestRecord> simEvents_;
private:
    /** @brief Borrowed real sink whose lifetime exceeds this observer. */
    SimCardObservationSink &simDelegate_;
};

/**
 * @brief Composes the production two-slot Card and Account graph over a controlled provider.
 *
 * Both slots are assembled and have matching provider rows, so the test exercises
 * real discovery, binding revisions, and session generations. Only the external
 * account store is a fake; all topology and lifetime rules stay production-owned.
 */
struct TwoSlotObservationTestFixture {
    TopologyDiscoveryTestFixture simGraph_;
    RecordingCardObservationSink simSink_ {simGraph_.simTopology_};
    SimSessionRegistry simSessions_ {{5, 9}};
    SimCardObservationRuntime simCard_ {simGraph_.simCatalog_, simSessions_, simSink_, {5, 9}};

    /** @brief Seeds two assembled slots and three provider rows used by the timeline. */
    TwoSlotObservationTestFixture()
    {
        EXPECT_TRUE(simGraph_.simTopology_.AcceptSlotAssembly(kAdjacentSlot, true));
        EXPECT_TRUE(simGraph_.simTopology_.AcceptSlotAssembly(kSubjectSlot, true));
        simGraph_.simAccountStore_.simPersistRows_ = true;
        simGraph_.simAccountStore_.simRows_.emplace(kRaw0,
            SimAccountStorageRow {kAdjacentSubscription, kRaw0, kAdjacentSlot, u"adjacent", u"10", true, 1, 0});
        simGraph_.simAccountStore_.simRows_.emplace(kRaw1,
            SimAccountStorageRow {kOriginalSubscription, kRaw1, kSubjectSlot, u"original", u"20", true, 2, 1});
        simGraph_.simAccountStore_.simRows_.emplace(kReplacementIccid,
            SimAccountStorageRow {kReplacementSubscription, kReplacementIccid, std::nullopt, u"replacement",
                u"30", true, 3, 0});
        simGraph_.simAccountStore_.simProduceStore_ = [](const SimAccountDiscoveryWritePlan &plan) {
            EXPECT_TRUE(plan.simExistingSubscription_);
            return plan.simExistingSubscription_ ? Stored(*plan.simExistingSubscription_) : SimAccountDiscoveryStoreResult {
                -1, std::nullopt, false, true, SimEffectKnowledge::Rejected};
        };
    }

    /** @brief Returns the subject slot binding projection. */
    auto ReadSubjectBinding() { return BindingFields(simGraph_.simTopology_.FindBinding(kSubjectSlot)); }

    /**
     * @brief Returns every adjacent-slot observable that subject-slot work must preserve.
     *
     * Global provider counters are excluded because subject discovery legitimately
     * increments them; the adjacent row content and account views are included.
     */
    auto ReadAdjacentSnapshot()
    {
        const auto row = simGraph_.simAccountStore_.simRows_.find(kRaw0);
        return std::make_tuple(BindingFields(simGraph_.simTopology_.FindBinding(kAdjacentSlot)),
            SessionFields(simGraph_.simTopology_.ReadNumberSession(kAdjacentSlot)),
            PhysicalFields(simSessions_.ReadPhysicalCard(kAdjacentSlot)),
            AccountFields(simGraph_.simTopology_.ReadAccount(kAdjacentSubscription)),
            AccountFields(simGraph_.simTopology_.ReadAccount(kAdjacentSubscription, SimAccountReadView::Historical)),
            row == simGraph_.simAccountStore_.simRows_.end() ? std::optional<RowFieldsType> {} :
                std::optional<RowFieldsType> {RowFields(row->second)});
    }

    /** @brief Counts boundary events of one kind for one slot. */
    size_t CountEvents(RecordingCardObservationSink::EventKind kind, SimSlotId slot) const
    {
        size_t count = 0;
        for (const auto &event : simSink_.simEvents_) {
            if (event.simKind_ == kind && event.simSlot_ == slot) { ++count; }
        }
        return count;
    }

    /** @brief Returns the first event position for kind/slot/generation, or the end position. */
    size_t FindEvent(RecordingCardObservationSink::EventKind kind, SimSlotId slot, uint64_t generation) const
    {
        for (size_t index = 0; index < simSink_.simEvents_.size(); ++index) {
            const auto &event = simSink_.simEvents_[index];
            if (event.simKind_ == kind && event.simSlot_ == slot && event.simGeneration_ == generation) {
                return index;
            }
        }
        return simSink_.simEvents_.size();
    }

    /** @brief Renders the recorded boundary timeline for the test evidence. */
    std::string EventTimeline() const
    {
        std::ostringstream timeline;
        for (const auto &event : simSink_.simEvents_) {
            timeline << static_cast<int>(event.simKind_) << ":" << event.simSlot_.simLegacySlotId_ << ":"
                << event.simGeneration_ << ":" << event.simSequence_ << ";";
        }
        return timeline.str();
    }

private:
    using RowFieldsType = decltype(RowFields(std::declval<const SimAccountStorageRow &>()));
};

// SIM_TEST_FLOW_BEGIN
// id: MigrationP21T02.TwoSlotTimelineKeepsNeighborDuringTrustedRemoval
// business: 可信观察与卡应用失效 / Two Slot Timeline Keeps Neighbor During Trusted Removal
// preconditions: 两槽已装配、三行受控 Provider 数据；生产 Card 观察/会话与 Account 拓扑
// level: component_integration
// entry_type: direct_component
// production_entry: SimCardObservationRuntime::ObserveVerifiedCard
// production_source: card/runtime/card_observation_runtime.cpp
// call_chain: SimCardObservationRuntime::ObserveVerifiedCard → SimSessionRegistry::PublishVerifiedSession → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimCardObservationRuntime::InvalidateVerifiedCard → SimSessionRegistry::ObservePhysicalCard
// test_doubles: FakeDiscoveryAccountStore → SimAccountStore；RecordingCardObservationSink 记录并委托 SimTopologyService
// assertions: EXPECT_EQ(g2Binding->simSubscription_, kReplacementSubscription) | EXPECT_EQ(f.ReadAdjacentSnapshot(), adjacentBefore) | EXPECT_FALSE(f.simSessions_.ObservePhysicalCard(kSubjectSlot, 21, SimPhysicalIccStatus::Ready, SimPhysicalCardType::Usim, g2)) | EXPECT_EQ(f.CountEvents(RecordingCardObservationSink::EventKind::SessionInvalidated, kSubjectSlot), 2u)
// breakpoints: card/runtime/card_observation_runtime.cpp#SimCardObservationRuntime::ObserveVerifiedCard | card/state/session_registry.cpp#SimSessionRegistry::ObservePhysicalCard
// coverage_boundary: 真实映射来源/软件映射 ABSENT/标志部分失败、Registry/Observer/CES 通知、真实 Provider 与产品门禁均 NOT_RUN
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP21T02, TwoSlotTimelineKeepsNeighborDuringTrustedRemoval)
{
    TwoSlotObservationTestFixture f;
    const auto adjacent = f.simCard_.ObserveVerifiedCard({kAdjacentSlot, "USIM"}, 1, kRaw0);
    ASSERT_TRUE(adjacent);
    const auto g1 = f.simCard_.ObserveVerifiedCard({kSubjectSlot, "USIM"}, 1, kRaw1);
    ASSERT_TRUE(g1);
    ASSERT_TRUE(f.simSessions_.ObservePhysicalCard(kAdjacentSlot, 1, SimPhysicalIccStatus::Ready,
        SimPhysicalCardType::Usim, adjacent));
    ASSERT_TRUE(f.simSessions_.ObservePhysicalCard(kSubjectSlot, 1, SimPhysicalIccStatus::Pin,
        SimPhysicalCardType::Usim, g1));
    const auto g1Binding = f.simGraph_.simTopology_.FindBinding(kSubjectSlot);
    ASSERT_TRUE(g1Binding);
    EXPECT_EQ(g1Binding->simSubscription_, kOriginalSubscription);
    const auto adjacentBinding = f.simGraph_.simTopology_.FindBinding(kAdjacentSlot);
    ASSERT_TRUE(adjacentBinding);
    EXPECT_EQ(adjacentBinding->simSubscription_, kAdjacentSubscription);
    ASSERT_TRUE(f.simGraph_.simTopology_.ReadAccount(kAdjacentSubscription));
    ASSERT_TRUE(f.simSessions_.ReadPhysicalCard(kAdjacentSlot));
    const auto adjacentBefore = f.ReadAdjacentSnapshot();

    const auto g2 = f.simCard_.ObserveVerifiedCard({kSubjectSlot, "USIM"}, 2, kReplacementIccid);
    ASSERT_TRUE(g2);
    const auto g2Binding = f.simGraph_.simTopology_.FindBinding(kSubjectSlot);
    ASSERT_TRUE(g2Binding);
    EXPECT_EQ(g2Binding->simSubscription_, kReplacementSubscription);
    EXPECT_EQ(g2Binding->simBindingRevision_, g1Binding->simBindingRevision_ + 2);
    EXPECT_EQ(f.ReadAdjacentSnapshot(), adjacentBefore);
    // A later rejection from the retired g1 cannot remove g2's complete binding.
    f.simGraph_.simTopology_.AcceptCardSessionInvalidation({*g1, 1000});
    EXPECT_EQ(f.ReadSubjectBinding(), BindingFields(g2Binding));
    EXPECT_EQ(f.simGraph_.simTopology_.ReadNumberSession(kSubjectSlot), g2);

    ASSERT_TRUE(f.simCard_.InvalidateVerifiedCard(*g2));
    EXPECT_FALSE(f.simGraph_.simTopology_.FindBinding(kSubjectSlot));
    EXPECT_FALSE(f.simGraph_.simTopology_.ReadNumberSession(kSubjectSlot));
    EXPECT_FALSE(f.simSessions_.ReadPhysicalCard(kSubjectSlot));
    EXPECT_EQ(f.ReadAdjacentSnapshot(), adjacentBefore);
    EXPECT_FALSE(f.simCard_.InvalidateVerifiedCard(*g2));

    // Mapping-level absence is accepted only after the current Card evidence was retired.
    const auto mappedAbsent = f.simSessions_.ObservePhysicalCard(kSubjectSlot, 20, SimPhysicalIccStatus::Absent,
        SimPhysicalCardType::Unknown, std::nullopt);
    ASSERT_TRUE(mappedAbsent);
    ASSERT_TRUE(mappedAbsent->simStateChanged_);
    EXPECT_EQ(mappedAbsent->simStateChanged_->simState_, SimPublicCardState::Absent);
    const auto absent = f.simSessions_.ReadPhysicalCard(kSubjectSlot);
    ASSERT_TRUE(absent);
    EXPECT_FALSE(absent->Present());
    EXPECT_EQ(f.ReadAdjacentSnapshot(), adjacentBefore);
    // A late READY reply from the retired application cannot revive the slot.
    EXPECT_FALSE(f.simSessions_.ObservePhysicalCard(kSubjectSlot, 21, SimPhysicalIccStatus::Ready,
        SimPhysicalCardType::Usim, g2));
    // Repeating the same mapping absence is accepted without another state output.
    const auto repeatedAbsent = f.simSessions_.ObservePhysicalCard(kSubjectSlot, 22, SimPhysicalIccStatus::Absent,
        SimPhysicalCardType::Unknown, std::nullopt);
    ASSERT_TRUE(repeatedAbsent);
    EXPECT_FALSE(repeatedAbsent->simStateChanged_);
    // Sequence regression and a source-free non-absence observation stay filtered.
    EXPECT_FALSE(f.simSessions_.ObservePhysicalCard(kSubjectSlot, 20, SimPhysicalIccStatus::Absent,
        SimPhysicalCardType::Unknown, std::nullopt));
    EXPECT_FALSE(f.simSessions_.ObservePhysicalCard(kSubjectSlot, 23, SimPhysicalIccStatus::Unknown,
        SimPhysicalCardType::Unknown, std::nullopt));

    const auto g3 = f.simCard_.ObserveVerifiedCard({kSubjectSlot, "USIM"}, 3, kRaw1);
    ASSERT_TRUE(g3);
    const auto g3Binding = f.simGraph_.simTopology_.FindBinding(kSubjectSlot);
    ASSERT_TRUE(g3Binding);
    EXPECT_EQ(g3Binding->simSubscription_, kOriginalSubscription);
    EXPECT_EQ(g3Binding->simBindingRevision_, g2Binding->simBindingRevision_ + 2);
    EXPECT_EQ(f.ReadAdjacentSnapshot(), adjacentBefore);
    // The new current session may report UNKNOWN; repeats and type changes stay independent.
    const auto unknown = f.simSessions_.ObservePhysicalCard(kSubjectSlot, 30, SimPhysicalIccStatus::Unknown,
        SimPhysicalCardType::Usim, g3);
    ASSERT_TRUE(unknown);
    ASSERT_TRUE(unknown->simStateChanged_);
    EXPECT_EQ(unknown->simStateChanged_->simState_, SimPublicCardState::Unknown);
    EXPECT_TRUE(unknown->simStateChanged_->Present());
    const auto unknownRepeat = f.simSessions_.ObservePhysicalCard(kSubjectSlot, 31, SimPhysicalIccStatus::Unknown,
        SimPhysicalCardType::Usim, g3);
    ASSERT_TRUE(unknownRepeat);
    EXPECT_FALSE(unknownRepeat->simStateChanged_);
    EXPECT_FALSE(unknownRepeat->simTypeChanged_);
    const auto typeChange = f.simSessions_.ObservePhysicalCard(kSubjectSlot, 32, SimPhysicalIccStatus::Unknown,
        SimPhysicalCardType::Sim, g3);
    ASSERT_TRUE(typeChange);
    EXPECT_FALSE(typeChange->simStateChanged_);
    EXPECT_TRUE(typeChange->simTypeChanged_);
    EXPECT_FALSE(f.simSessions_.ObservePhysicalCard(kSubjectSlot, 33, SimPhysicalIccStatus::Unknown,
        static_cast<SimPhysicalCardType>(9), g3));
    EXPECT_FALSE(f.simSessions_.ObservePhysicalCard(kSubjectSlot, 34, SimPhysicalIccStatus::Ready,
        SimPhysicalCardType::Usim, g2));
    EXPECT_EQ(f.ReadAdjacentSnapshot(), adjacentBefore);

    // Only the two subject generations were invalidated, in publication order.
    EXPECT_EQ(f.CountEvents(RecordingCardObservationSink::EventKind::SessionInvalidated, kSubjectSlot), 2u);
    EXPECT_EQ(f.CountEvents(RecordingCardObservationSink::EventKind::SessionInvalidated, kAdjacentSlot), 0u);
    const auto g1Invalidation = f.FindEvent(RecordingCardObservationSink::EventKind::SessionInvalidated, kSubjectSlot, 1);
    const auto g2Registration = f.FindEvent(RecordingCardObservationSink::EventKind::DiscoveryRegistered, kSubjectSlot, 2);
    const auto g2Invalidation = f.FindEvent(RecordingCardObservationSink::EventKind::SessionInvalidated, kSubjectSlot, 2);
    const auto g3Registration = f.FindEvent(RecordingCardObservationSink::EventKind::DiscoveryRegistered, kSubjectSlot, 3);
    EXPECT_LT(g1Invalidation, g2Registration);
    EXPECT_LT(g2Invalidation, g3Registration);
    EXPECT_LT(f.FindEvent(RecordingCardObservationSink::EventKind::DiscoveryRegistered, kSubjectSlot, 1),
        g1Invalidation);
    EXPECT_EQ(f.simGraph_.simAccountStore_.simWrites_, 4u);
    EXPECT_EQ(f.simGraph_.simAccountStore_.simOtherWrites_.load(), 0u);
    EXPECT_EQ(f.simGraph_.simAccountStore_.simInserts_, 0u);
    RecordProperty("sink_event_timeline", f.EventTimeline());
}
} // namespace
} // namespace OHOS::Telephony::MultiSim::Test
