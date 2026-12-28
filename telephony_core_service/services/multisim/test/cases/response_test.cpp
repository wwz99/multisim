#include "sim_protocol_test.h"
#include "shared/unlock_pin_scenario.h"
#include "shared/physical_card_state_scenario.h"
#include "shared/mapping_compatibility_scenario.h"
namespace SimGuard {
using SimAdvancedTest=SimTest; // Historical suite label, not a Framework Fixture.

TEST_F(SimAdvancedTest, PIN_001)
{
    StateProtocol protocol(*this);
    protocol.Start(1);
    protocol.Change(0, {State::Locked, CardKind::Usim, "fixture-A", Lock::Pin});
    ExerciseWrongThenSuccessfulPin(
        [&](const char *pin) { return protocol.UnlockPin(0, pin); },
        [&] { ExpectCard(protocol.Observe().simCards_.at(0), 0, State::Locked, CardKind::Usim); });
    // Card readiness is established by a separate RIL state observation.
    protocol.Notify(0); protocol.Complete(); protocol.Observe("pin-success-status");
    ExpectCard(protocol.Observe().simCards_.at(0), 0, State::Ready, CardKind::Usim);
}
TEST_F(SimAdvancedTest, PIN_002_CommandFailure)
{
    StateProtocol protocol(*this);
    protocol.Start(1);
    protocol.Change(0, {State::Locked, CardKind::Usim, "fixture-A", Lock::Pin});
    protocol.FailPin(true);
    auto failed = protocol.UnlockPin(0, "1234");
    EXPECT_NE(failed.simError_, 0);
    EXPECT_EQ(failed.simResult_, Unlock::Failure);
    ExpectCard(protocol.Observe().simCards_.at(0), 0, State::Locked, CardKind::Usim);
    protocol.Observe("pin-command-failure");
}
TEST_F(SimAdvancedTest, DUAL_001)
{
    StateProtocol protocol(*this);
    protocol.Start(2);
    protocol.Change(0, {State::Ready, CardKind::Usim, "fixture-A"});
    protocol.Change(1, {State::Locked, CardKind::Sim, "fixture-B", Lock::Puk});
    protocol.Change(0, {});
    const auto snapshot = protocol.Observe();
    ASSERT_EQ(snapshot.simCards_.size(), 2u);
    ExpectCard(snapshot.simCards_.at(0), 0, State::Absent, CardKind::Unknown);
    ExpectCard(snapshot.simCards_.at(1), 1, State::Locked, CardKind::Sim);
    protocol.Change(0, {State::Ready, CardKind::Sim, "fixture-C"});
    ExpectCard(protocol.Observe().simCards_.at(1), 1, State::Locked, CardKind::Sim);
}
TEST_F(SimAdvancedTest, RIL_001_DuplicateAndError)
{
    StateProtocol protocol(*this);
    protocol.Start(1);
    protocol.Change(0, {});
    protocol.Notify(0); protocol.Settle(); ASSERT_GT(protocol.RespondAll(true), 0u);
    protocol.Complete(); protocol.Observe("ril-error");
    // Error-state preservation is a C observation, not an approved transition policy.
    // Preserve the query trace; only later valid device facts carry the strong state Oracle.
    protocol.Change(0, {State::Ready, CardKind::Usim, "fixture-A"});
    protocol.ReplayLast(); protocol.Complete(); protocol.Observe("duplicate-ready");
    ExpectCard(protocol.Observe().simCards_.at(0), 0, State::Ready, CardKind::Usim);
}
// Separate suite: preserves failing evidence, never silently skipped/xfail or counted as compatibility PASS.
TEST_F(SimAdvancedTest, DEFECT_001_StaleReadyAfterRemoval)
{
    StateProtocol protocol(*this);
    protocol.Start(1);
    protocol.Change(0, {State::Ready, CardKind::Usim, "fixture-A"});
    protocol.Notify(0); protocol.Settle(); ASSERT_GT(protocol.Pending(), 0u); // hold old READY responses
    protocol.DeviceChange(0, {}); protocol.Settle();
    size_t removals = 0;
    for (unsigned round = 0; round < 32; ++round) {
        auto delivered = protocol.RespondMatching([](int slot, const DeviceCard &card) {
            return slot == 0 && card.simState_ == State::Absent;
        });
        removals += delivered;
        protocol.Settle();
        if (!delivered) break;
    }
    ASSERT_GT(removals, 0u) << "no actual removal response to inject";
    protocol.Observe("removed");
    ExpectCard(protocol.Observe().simCards_.at(0), 0, State::Absent, CardKind::Unknown);
    ASSERT_GT(protocol.RespondAll(), 0u) << "no held READY response to inject";
    protocol.Complete(); protocol.Observe("stale-ready");
    // Physical card remains absent; its old response must not resurrect a ready card.
    ExpectCard(protocol.Observe().simCards_.at(0), 0, State::Absent, CardKind::Unknown);
}

namespace {
void ExpectSameSlot(const StateCheckpoint &actual, const StateCheckpoint &expected)
{
    EXPECT_EQ(actual.simCard_.simPresent_, expected.simCard_.simPresent_);
    EXPECT_EQ(actual.simCard_.simState_, expected.simCard_.simState_);
    EXPECT_EQ(actual.simCard_.simKind_, expected.simCard_.simKind_);
    EXPECT_EQ(actual.simCard_.simIccid_, expected.simCard_.simIccid_);
    EXPECT_EQ(actual.simAcceptedIccStatus_, expected.simAcceptedIccStatus_);
    EXPECT_EQ(actual.simModemReady_, expected.simModemReady_);
    EXPECT_EQ(actual.simRegistry_.size(), expected.simRegistry_.size());
    EXPECT_EQ(actual.simStateObserverCalls_, expected.simStateObserverCalls_);
    EXPECT_EQ(actual.simCardTypeObserverCalls_, expected.simCardTypeObserverCalls_);
}

void ExpectLatestRegistry(const StateCheckpoint &checkpoint, State state, CardKind kind, Lock reason = Lock::None)
{
    ASSERT_FALSE(checkpoint.simRegistry_.empty());
    const auto &last = checkpoint.simRegistry_.back();
    EXPECT_EQ(last.simSlot_, checkpoint.simCard_.simSlot_);
    EXPECT_EQ(last.simState_, state);
    EXPECT_EQ(last.simKind_, kind);
    EXPECT_EQ(last.simReason_, reason);
}

void RecordCheckpoint(const std::string &key, const StateCheckpoint &checkpoint)
{
    testing::Test::RecordProperty(key, Describe(StateSnapshot{{checkpoint.simCard_}}) +
        " acceptedIccStatus=" + std::to_string(checkpoint.simAcceptedIccStatus_) +
        " present=" + std::to_string(checkpoint.simCard_.simPresent_) +
        " modemReady=" + std::to_string(checkpoint.simModemReady_) +
        " registry=" + std::to_string(checkpoint.simRegistry_.size()) +
        " observer=" + std::to_string(checkpoint.simStateObserverCalls_) +
        " typeObserver=" + std::to_string(checkpoint.simCardTypeObserverCalls_) +
        " common=" + std::to_string(checkpoint.simCommonEvents_) +
        " request=" + std::to_string(checkpoint.simLastStatusRequest_));
}
}

TEST_F(SimAdvancedTest, MappingAbsentDoesNotAdvanceDeviceStatusWatermark)
{
    StateProtocol protocol(*this);
    for (const bool acceptNewerDeviceReply : {false, true}) {
        const std::string trace = acceptNewerDeviceReply ? "newer_" : "late_";
        SCOPED_TRACE(trace);
        protocol.Start(2);
        protocol.Change(0, {State::Locked, CardKind::Sim, "mapping-neighbor", Lock::Pin});
        protocol.Change(1, {State::Ready, CardKind::Usim, "mapping-original"});
        const auto neighbor = protocol.Checkpoint(0);
        const auto ready = protocol.Checkpoint(1);
        RecordCheckpoint(trace + "neighbor_before", neighbor);

        protocol.Notify(1);
        protocol.Settle();
        ASSERT_EQ(protocol.Pending(), 1u);
        const auto held = protocol.Checkpoint(1);
        ASSERT_GT(held.simLastStatusRequest_, ready.simLastStatusRequest_);
        ASSERT_EQ(protocol.NotifyMapping(1), 0);
        const auto software = protocol.Checkpoint(1);
        ASSERT_EQ(software.simCard_.simState_, State::Absent);
        EXPECT_EQ(software.simCard_.simKind_, CardKind::Unknown);
        EXPECT_TRUE(software.simCard_.simIccid_.empty());
        EXPECT_EQ(software.simAcceptedIccStatus_, static_cast<int>(ObservedIccState::Absent));
        EXPECT_EQ(software.simLastStatusRequest_, held.simLastStatusRequest_);
        EXPECT_EQ(software.simRegistry_.size(), ready.simRegistry_.size() + 1);
        EXPECT_EQ(software.simStateObserverCalls_, ready.simStateObserverCalls_ + 1);
        ExpectLatestRegistry(software, State::Absent, CardKind::Unknown);

        if (acceptNewerDeviceReply) {
            protocol.DeviceChange(1, {});
            protocol.Settle();
            ASSERT_EQ(protocol.RespondMatching([](int slot, const DeviceCard &card) {
                return slot == 1 && card.simState_ == State::Absent;
            }), 1u);
            const auto newer = protocol.Checkpoint(1);
            EXPECT_EQ(newer.simLastStatusRequest_, held.simLastStatusRequest_ + 1);
            ExpectSameSlot(newer, software);
            RecordCheckpoint(trace + "k_plus_1", newer);
        }
        ASSERT_EQ(protocol.RespondMatching([](int slot, const DeviceCard &card) {
            return slot == 1 && card.simState_ == State::Ready;
        }), 1u);
        const auto after = protocol.Checkpoint(1);
        if (acceptNewerDeviceReply) {
            ExpectSameSlot(after, software);
            EXPECT_EQ(after.simCommonEvents_, software.simCommonEvents_);
        } else {
            EXPECT_TRUE(after.simCard_.simPresent_);
            EXPECT_EQ(after.simCard_.simState_, State::Ready);
            EXPECT_EQ(after.simCard_.simKind_, CardKind::Usim);
            EXPECT_EQ(after.simCard_.simIccid_, ready.simCard_.simIccid_);
            EXPECT_EQ(after.simAcceptedIccStatus_, static_cast<int>(ObservedIccState::Ready));
            EXPECT_EQ(after.simRegistry_.size(), software.simRegistry_.size() + 1);
            EXPECT_EQ(after.simStateObserverCalls_, software.simStateObserverCalls_ + 1);
            EXPECT_EQ(after.simCommonEvents_, software.simCommonEvents_ + 1);
            ExpectLatestRegistry(after, State::Ready, CardKind::Usim);
        }
        const auto neighborAfter = protocol.Checkpoint(0);
        ExpectSameSlot(neighborAfter, neighbor);
        RecordCheckpoint(trace + "software_absent", software);
        RecordCheckpoint(trace + "after_k", after);
        RecordCheckpoint(trace + "neighbor_after", neighborAfter);
        protocol.Stop();
    }
}

TEST_F(SimAdvancedTest, UnknownFilteredAndRepeatedAbsentKeepSeparateEffects)
{
    StateProtocol protocol(*this);
    protocol.Start(2);
    protocol.Change(0, {State::Ready, CardKind::Sim, "filter-neighbor"});
    protocol.Change(1, {State::Ready, CardKind::Usim, "filter-current"});
    const auto neighbor = protocol.Checkpoint(0);
    const auto ready = protocol.Checkpoint(1);

    protocol.DeviceChange(1, {});
    protocol.Settle();
    ASSERT_EQ(protocol.Pending(), 1u);
    protocol.SetSenseSwitch(1, true);
    ASSERT_EQ(protocol.RespondAll(), 1u); // This fresh ABSENT would revoke READY outside the filter.
    protocol.Notify(1);
    protocol.Settle();
    EXPECT_EQ(protocol.Pending(), 0u);
    const auto switching = protocol.Checkpoint(1);
    ExpectSameSlot(switching, ready);
    EXPECT_EQ(switching.simCommonEvents_, ready.simCommonEvents_);
    protocol.SetSenseSwitch(1, false);

    protocol.SpecifyIccid(1, "filter-current");
    protocol.Change(1, {});
    const auto mismatch = protocol.Checkpoint(1);
    ExpectSameSlot(mismatch, ready);
    EXPECT_EQ(mismatch.simCommonEvents_, ready.simCommonEvents_);
    protocol.SpecifyIccid(1, "");
    protocol.Notify(1);
    protocol.Complete();
    const auto absent = protocol.Checkpoint(1);
    EXPECT_EQ(absent.simAcceptedIccStatus_, static_cast<int>(ObservedIccState::Absent));
    EXPECT_FALSE(absent.simCard_.simPresent_);
    EXPECT_EQ(absent.simCard_.simState_, State::Absent);
    EXPECT_TRUE(absent.simCard_.simIccid_.empty());
    EXPECT_EQ(absent.simRegistry_.size(), ready.simRegistry_.size() + 1);
    EXPECT_EQ(absent.simStateObserverCalls_, ready.simStateObserverCalls_ + 1);
    ExpectLatestRegistry(absent, State::Absent, CardKind::Unknown);
    protocol.Notify(1);
    protocol.Complete();
    const auto duplicate = protocol.Checkpoint(1);
    ExpectSameSlot(duplicate, absent);
    EXPECT_EQ(duplicate.simCommonEvents_, absent.simCommonEvents_);

    protocol.Change(1, {State::Ready, CardKind::Usim, "filter-current"});
    const auto revived = protocol.Checkpoint(1);
    protocol.FailNextRegistryUpdate();
    protocol.Change(1, {});
    const auto failedRegistry = protocol.Checkpoint(1);
    EXPECT_EQ(failedRegistry.simRegistry_.size(), revived.simRegistry_.size() + 1);
    EXPECT_EQ(failedRegistry.simStateObserverCalls_, revived.simStateObserverCalls_ + 1);
    protocol.Notify(1);
    protocol.Complete();
    const auto retriedRegistry = protocol.Checkpoint(1);
    EXPECT_EQ(retriedRegistry.simRegistry_.size(), failedRegistry.simRegistry_.size() + 1);
    EXPECT_EQ(retriedRegistry.simStateObserverCalls_, failedRegistry.simStateObserverCalls_);
    EXPECT_EQ(retriedRegistry.simCommonEvents_, failedRegistry.simCommonEvents_);
    ExpectLatestRegistry(retriedRegistry, State::Absent, CardKind::Unknown);
    protocol.Notify(1);
    protocol.Complete();
    ExpectSameSlot(protocol.Checkpoint(1), retriedRegistry);

    protocol.Change(1, {State::Ready, CardKind::Usim, "filter-current"});
    protocol.Change(1, {State::Unknown, CardKind::Usim, "filter-current"});
    const auto unknown = protocol.Checkpoint(1);
    EXPECT_TRUE(unknown.simCard_.simPresent_);
    EXPECT_EQ(unknown.simAcceptedIccStatus_, static_cast<int>(ObservedIccState::Unknown));
    EXPECT_FALSE(unknown.simModemReady_);
    ExpectLatestRegistry(unknown, State::Unknown, CardKind::Usim);

    protocol.Change(1, {State::Ready, CardKind::Usim, "filter-current"});
    const auto beforeUnavailable = protocol.Checkpoint(1);
    protocol.RadioUnavailable(1);
    const auto unavailable = protocol.Checkpoint(1);
    EXPECT_EQ(unavailable.simAcceptedIccStatus_, static_cast<int>(ObservedIccState::Unknown));
    EXPECT_TRUE(unavailable.simCard_.simIccid_.empty());
    EXPECT_FALSE(unavailable.simModemReady_);
    EXPECT_EQ(unavailable.simLastStatusRequest_, beforeUnavailable.simLastStatusRequest_);
    ExpectLatestRegistry(unavailable, State::Unknown, CardKind::Unknown);
    ExpectSameSlot(protocol.Checkpoint(0), neighbor);
    RecordCheckpoint("sense_filtered", switching);
    RecordCheckpoint("iccid_filtered", mismatch);
    RecordCheckpoint("accepted_absent", absent);
    RecordCheckpoint("registry_failed", failedRegistry);
    RecordCheckpoint("registry_retried", retriedRegistry);
    RecordCheckpoint("raw_unknown", unknown);
    RecordCheckpoint("unavailable", unavailable);

    protocol.DeviceChange(1, {State::Ready, CardKind::Usim, "filter-current"});
    protocol.DeviceChange(0, {State::Locked, CardKind::Sim, "filter-neighbor", Lock::Puk});
    protocol.Settle();
    ASSERT_EQ(protocol.Pending(), 2u);
    ASSERT_EQ(protocol.RespondMatching([](int slot, const DeviceCard &) { return slot == 0; }), 1u);
    const auto concurrentNeighbor = protocol.Checkpoint(0);
    ExpectLatestRegistry(concurrentNeighbor, State::Locked, CardKind::Sim, Lock::Puk);
    ExpectSameSlot(protocol.Checkpoint(1), unavailable);
    ASSERT_EQ(protocol.RespondMatching([](int slot, const DeviceCard &) { return slot == 1; }), 1u);
    ExpectLatestRegistry(protocol.Checkpoint(1), State::Ready, CardKind::Usim);
    ExpectSameSlot(protocol.Checkpoint(0), concurrentNeighbor);
}

TEST_F(SimAdvancedTest, RawLockChangesAndRepeatedObservations)
{
    StateProtocol protocol(*this);
    protocol.Start(2);
    protocol.Change(0, {State::Ready, CardKind::Sim, "lock-neighbor"});
    protocol.Change(1, {State::Locked, CardKind::Usim, "lock-current", Lock::Pin});
    const auto pin = protocol.Checkpoint(1);
    const auto neighbor = protocol.Checkpoint(0);
    EXPECT_EQ(pin.simAcceptedIccStatus_, static_cast<int>(ObservedIccState::Pin));
    ExpectLatestRegistry(pin, State::Locked, CardKind::Usim, Lock::Pin);
    protocol.Change(1, {State::Locked, CardKind::Usim, "lock-current", Lock::Puk});
    const auto puk = protocol.Checkpoint(1);
    EXPECT_EQ(puk.simCard_.simState_, State::Locked);
    EXPECT_EQ(puk.simAcceptedIccStatus_, static_cast<int>(ObservedIccState::Puk));
    EXPECT_EQ(puk.simRegistry_.size(), pin.simRegistry_.size() + 1);
    EXPECT_EQ(puk.simStateObserverCalls_, pin.simStateObserverCalls_ + 1);
    ExpectLatestRegistry(puk, State::Locked, CardKind::Usim, Lock::Puk);
    protocol.Notify(1);
    protocol.Complete();
    ExpectSameSlot(protocol.Checkpoint(1), puk);
    protocol.Change(1, {State::Ready, CardKind::Usim, "lock-current"});
    const auto ready = protocol.Checkpoint(1);
    EXPECT_EQ(ready.simAcceptedIccStatus_, static_cast<int>(ObservedIccState::Ready));
    ExpectLatestRegistry(ready, State::Ready, CardKind::Usim);
    ExpectSameSlot(protocol.Checkpoint(0), neighbor);
    RecordCheckpoint("pin", pin);
    RecordCheckpoint("puk", puk);
    RecordCheckpoint("ready", ready);
}

TEST_F(SimAdvancedTest, RawCardTypeSwitchKeepsIndependentStateSnapshot)
{
    StateProtocol protocol(*this);
    protocol.Start(2);
    protocol.Change(0, {State::Ready, CardKind::Sim, "type-neighbor"});
    protocol.Change(1, {State::Ready, CardKind::Usim, "type-original"});
    const auto ready = protocol.Checkpoint(1);
    const auto neighbor = protocol.Checkpoint(0);
    protocol.Change(1, {State::Ready, CardKind::Sim, "type-original"});
    const auto changed = protocol.Checkpoint(1);
    EXPECT_EQ(changed.simCard_.simState_, State::Ready);
    EXPECT_EQ(changed.simCard_.simKind_, CardKind::Sim);
    EXPECT_EQ(changed.simAcceptedIccStatus_, ready.simAcceptedIccStatus_);
    EXPECT_EQ(changed.simRegistry_.size(), ready.simRegistry_.size());
    EXPECT_EQ(changed.simStateObserverCalls_, ready.simStateObserverCalls_);
    EXPECT_EQ(changed.simCommonEvents_, ready.simCommonEvents_);
    EXPECT_EQ(changed.simCardTypeObserverCalls_, ready.simCardTypeObserverCalls_ + 1);
    ExpectLatestRegistry(changed, State::Ready, CardKind::Usim);
    protocol.Change(1, {State::Ready, CardKind::Sim, "type-replacement"});
    const auto replaced = protocol.Checkpoint(1);
    ExpectSameSlot(replaced, changed);
    protocol.Change(1, {});
    protocol.Change(1, {State::Ready, CardKind::Sim, "type-replacement"});
    const auto enumerated = protocol.Checkpoint(1);
    EXPECT_EQ(enumerated.simCard_.simIccid_, "type-replacement");
    ExpectLatestRegistry(enumerated, State::Ready, CardKind::Sim);
    ExpectSameSlot(protocol.Checkpoint(0), neighbor);
    RecordCheckpoint("old", ready);
    RecordCheckpoint("same_raw_type", changed);
    RecordCheckpoint("same_raw_iccid", replaced);
    RecordCheckpoint("new_device_observation", enumerated);
}
}

namespace SimGuard {
TEST_F(SimAdvancedTest, PhysicalCardStateProjection)
{
    StateProtocol protocol(*this);
    protocol.Start(2);
    for (int slot : {0, 1}) {
        const auto initial = protocol.Checkpoint(slot);
        EXPECT_FALSE(initial.simCard_.simPresent_);
        EXPECT_EQ(initial.simCard_.simState_, State::Unknown);
        EXPECT_EQ(initial.simAcceptedIccStatus_, static_cast<int>(ObservedIccState::Unknown));
        EXPECT_EQ(initial.simCard_.simKind_, CardKind::Unknown);
        EXPECT_TRUE(initial.simRegistry_.empty());
    }
    bool replaced = false;
    const auto trace = ExercisePhysicalCardState([&](const CardStatusInput &input) {
        SCOPED_TRACE(input.simName_);
        const int slot = input.simSlot_;
        using A = CardStatusAction;
        switch (input.simAction_) {
            case A::UnlockPin:
                EXPECT_EQ(protocol.UnlockPin(slot, "1234").simResult_, Unlock::Ok);
                return;
            case A::UnlockPuk:
                EXPECT_EQ(protocol.UnlockPuk(slot, "1234", "12345678").simResult_, Unlock::Ok);
                return;
            case A::HoldReady:
                protocol.Notify(slot);
                protocol.Settle();
                ASSERT_GT(protocol.Pending(), 0u);
                return;
            case A::ReleaseReady:
                ASSERT_GT(protocol.RespondAll(), 0u);
                protocol.Complete();
                return;
            case A::Observe:
            case A::Replace:
                break;
        }
        constexpr State states[] {State::Unknown, State::Absent, State::Ready, State::Locked, State::Locked};
        constexpr Lock reasons[] {Lock::None, Lock::None, Lock::None, Lock::Pin, Lock::Puk};
        constexpr CardKind types[] {CardKind::Unknown, CardKind::Sim, CardKind::Usim};
        const auto raw = static_cast<int>(input.simRaw_);
        replaced |= input.simAction_ == A::Replace;
        const char *identity = input.simRaw_ == PhysicalInput::Absent ? "" :
            (slot == 1 ? "card-peer" : (replaced ? "card-new" : "card-original"));
        const DeviceCard card {states[raw], types[static_cast<int>(input.simType_)], identity, reasons[raw]};
        if (input.simAction_ == A::Replace) {
            protocol.DeviceChange(slot, card);
            protocol.Settle();
            ASSERT_GT(protocol.RespondMatching([slot](int replySlot, const DeviceCard &reply) {
                return replySlot == slot && reply.simIccid_ == "card-new";
            }), 0u);
            protocol.Settle();
        } else {
            protocol.Change(slot, card);
        }
    }, [&](int slot, bool) {
        const auto point = protocol.Checkpoint(slot);
        const auto reread = protocol.Checkpoint(slot);
        ExpectSameSlot(reread, point);
        EXPECT_EQ(reread.simCommonEvents_, point.simCommonEvents_);
        EXPECT_EQ(point.simStateObserverCalls_, point.simRegistry_.size());
        const auto last = point.simRegistry_.empty() ? nullptr : &point.simRegistry_.back();
        return CardStatusRow {
            point.simCard_.simPresent_, static_cast<int>(point.simCard_.simState_), point.simAcceptedIccStatus_,
            static_cast<int>(point.simCard_.simKind_), static_cast<int>(point.simRegistry_.size()),
            last ? static_cast<int>(last->simState_) : -1, last ? static_cast<int>(last->simKind_) : -1,
            last ? static_cast<int>(last->simReason_) : -1, static_cast<int>(point.simCardTypeObserverCalls_),
        };
    });
    RecordProperty("physical_card_state_observation", trace);
}

TEST_F(SimAdvancedTest, SameRawReplacementKeepsSlotOutputsDeduplicated)
{
    StateProtocol protocol(*this);
    for (const auto reason : {Lock::Pin, Lock::Puk}) {
        const bool pin = reason == Lock::Pin;
        const auto newType = pin ? CardKind::Sim : CardKind::Usim;
        SCOPED_TRACE(pin ? "PIN" : "PUK");
        protocol.Start(2);
        protocol.Change(0, {State::Locked, CardKind::Usim, "same-raw-original", reason});
        const auto result = pin ? protocol.UnlockPin(0, "1234") : protocol.UnlockPuk(0, "1234", "12345678");
        ASSERT_EQ(result.simResult_, Unlock::Ok);
        const auto unlocked = protocol.Checkpoint(0);
        ASSERT_EQ(unlocked.simCard_.simState_, State::NotReady);
        protocol.Change(0, {State::Locked, newType, "same-raw-replacement", reason});
        const auto replacement = protocol.Checkpoint(0);
        EXPECT_EQ(replacement.simAcceptedIccStatus_,
            static_cast<int>(pin ? ObservedIccState::Pin : ObservedIccState::Puk));
        EXPECT_TRUE(replacement.simCard_.simPresent_);
        EXPECT_EQ(replacement.simCard_.simState_, State::NotReady);
        EXPECT_EQ(replacement.simCard_.simKind_, newType);
        EXPECT_EQ(replacement.simRegistry_.size(), unlocked.simRegistry_.size());
        EXPECT_EQ(replacement.simStateObserverCalls_, unlocked.simStateObserverCalls_);
        EXPECT_EQ(replacement.simCommonEvents_, unlocked.simCommonEvents_);
        EXPECT_EQ(replacement.simCardTypeObserverCalls_, unlocked.simCardTypeObserverCalls_ + (pin ? 1 : 0));
        RecordCheckpoint(pin ? "replacement_pin" : "replacement_puk", replacement);
        protocol.Stop();
    }
}

std::string KindName(CardKind kind)
{
    switch (kind) {
        case CardKind::Sim: return "sim";
        case CardKind::Usim: return "usim";
        default: return "unknown";
    }
}

std::string AcceptedName(int accepted)
{
    switch (accepted) {
        case static_cast<int>(ObservedIccState::Absent): return "absent";
        case static_cast<int>(ObservedIccState::Ready): return "ready";
        case static_cast<int>(ObservedIccState::Pin): return "pin";
        case static_cast<int>(ObservedIccState::Puk): return "puk";
        default: return "unknown";
    }
}

// Legacy characterization (SIM-006): both slots travel the same manual-mapping track.
// A per-slot NotifySimSlotsMapping back-to-back pair is the only Legacy entry (no atomic dual-slot
// call), each synthesized ABSENT stays slot-local, the device watermark never advances on either
// slot, and a held older-sequence READY reply late-arrives only after the mapping took effect.
// The SimAccountChanged publish count is environment-global: each resolved late reply publishes
// once for the whole account list (two publishes here), never once per slot.

/** @brief Drives the dual-slot manual-mapping track over the shared StateProtocol. */
struct MappingProtocolDriver {
    StateProtocol &simProtocol_;
    StateCheckpoint simNeighborBefore_ {};
    StateCheckpoint simOriginalBefore_ {};
    StateCheckpoint simHeldNeighbor_ {};
    StateCheckpoint simHeldOriginal_ {};
    StateCheckpoint simSoftwareNeighbor_ {};
    StateCheckpoint simSoftwareOriginal_ {};
    unsigned simDeliveredReplies_ {0};

    ~MappingProtocolDriver() { simProtocol_.Stop(); }

    /** @brief Runs one dual-slot operation through the real protocol entries and reports its effect. */
    std::string ProtocolPhase(SimGuard::MappingProtocolStep step)
    {
        switch (step) {
            case SimGuard::MappingProtocolStep::LateHeldRequests:
                return HoldRequests(false);
            case SimGuard::MappingProtocolStep::LateSlot0SoftwareAbsent:
                return SoftwareAbsent(0);
            case SimGuard::MappingProtocolStep::LateSlot1SoftwareAbsent:
                return SoftwareAbsent(1);
            case SimGuard::MappingProtocolStep::LateSlot0ReadyResolves:
                return ReadyResolves(0);
            case SimGuard::MappingProtocolStep::LateSlot1ReadyResolves:
                return ReadyResolves(1);
            case SimGuard::MappingProtocolStep::NewerHeldRequests:
                return HoldRequests(true);
            case SimGuard::MappingProtocolStep::NewerSlot0SoftwareAbsent:
                return SoftwareAbsent(0);
            case SimGuard::MappingProtocolStep::NewerSlot1SoftwareAbsent:
                return SoftwareAbsent(1);
            case SimGuard::MappingProtocolStep::NewerDeviceAbsentApplied:
                return DeviceAbsentApplied();
            case SimGuard::MappingProtocolStep::NewerLateReadyIgnored:
                return LateReadyIgnored();
        }
        return {};
    }

private:
    std::string HoldRequests(bool restartFirst)
    {
        if (restartFirst) {
            simProtocol_.Stop();
        }
        simProtocol_.Start(2);
        simDeliveredReplies_ = 0;
        simProtocol_.Change(0, {State::Ready, CardKind::Usim, "dual-neighbor"});
        simProtocol_.Change(1, {State::Ready, CardKind::Usim, "dual-original"});
        simNeighborBefore_ = simProtocol_.Checkpoint(0);
        simOriginalBefore_ = simProtocol_.Checkpoint(1);
        simProtocol_.Notify(0);
        simProtocol_.Notify(1);
        simProtocol_.Settle();
        EXPECT_EQ(simProtocol_.Pending(), 2u);
        simHeldNeighbor_ = simProtocol_.Checkpoint(0);
        simHeldOriginal_ = simProtocol_.Checkpoint(1);
        EXPECT_GT(simHeldNeighbor_.simLastStatusRequest_, simNeighborBefore_.simLastStatusRequest_);
        EXPECT_GT(simHeldOriginal_.simLastStatusRequest_, simOriginalBefore_.simLastStatusRequest_);
        ExpectSameSlot(simHeldNeighbor_, simNeighborBefore_);
        ExpectSameSlot(simHeldOriginal_, simOriginalBefore_);
        return "requests=" + std::to_string(simProtocol_.Pending()) +
            " replies=" + std::to_string(simDeliveredReplies_);
    }

    std::string SoftwareAbsent(int slot)
    {
        const auto &held = slot == 0 ? simHeldNeighbor_ : simHeldOriginal_;
        EXPECT_EQ(simProtocol_.NotifyMapping(slot), 0);
        const auto software = simProtocol_.Checkpoint(slot);
        EXPECT_EQ(software.simCard_.simState_, State::Absent);
        EXPECT_EQ(software.simCard_.simKind_, CardKind::Unknown);
        EXPECT_TRUE(software.simCard_.simIccid_.empty());
        EXPECT_EQ(software.simAcceptedIccStatus_, static_cast<int>(ObservedIccState::Absent));
        EXPECT_EQ(software.simLastStatusRequest_, held.simLastStatusRequest_);
        EXPECT_EQ(software.simRegistry_.size(), held.simRegistry_.size() + 1);
        EXPECT_EQ(software.simStateObserverCalls_, held.simStateObserverCalls_ + 1);
        ExpectLatestRegistry(software, State::Absent, CardKind::Unknown);
        if (slot == 0) {
            simSoftwareNeighbor_ = software;
        } else {
            simSoftwareOriginal_ = software;
        }
        return std::string("state=") + StateName(software.simCard_.simState_) +
            " kind=" + KindName(software.simCard_.simKind_) +
            " iccid=" + (software.simCard_.simIccid_.empty() ? "empty" : "set") +
            " accepted=" + AcceptedName(software.simAcceptedIccStatus_) +
            " registry=+" + std::to_string(software.simRegistry_.size() - held.simRegistry_.size()) +
            " observer=+" + std::to_string(software.simStateObserverCalls_ - held.simStateObserverCalls_);
    }

    std::string ReadyResolves(int slot)
    {
        const auto &software = slot == 0 ? simSoftwareNeighbor_ : simSoftwareOriginal_;
        const auto &before = slot == 0 ? simNeighborBefore_ : simOriginalBefore_;
        const unsigned commonBefore = simProtocol_.Checkpoint(slot).simCommonEvents_;
        simDeliveredReplies_ += simProtocol_.RespondMatching([slot](int candidate, const DeviceCard &card) {
            return candidate == slot && card.simState_ == State::Ready;
        });
        const auto after = simProtocol_.Checkpoint(slot);
        EXPECT_TRUE(after.simCard_.simPresent_);
        EXPECT_EQ(after.simCard_.simState_, State::Ready);
        EXPECT_EQ(after.simCard_.simKind_, CardKind::Usim);
        EXPECT_EQ(after.simCard_.simIccid_, before.simCard_.simIccid_);
        EXPECT_EQ(after.simAcceptedIccStatus_, static_cast<int>(ObservedIccState::Ready));
        EXPECT_EQ(after.simRegistry_.size(), software.simRegistry_.size() + 1);
        EXPECT_EQ(after.simStateObserverCalls_, software.simStateObserverCalls_ + 1);
        ExpectLatestRegistry(after, State::Ready, CardKind::Usim);
        return std::string("state=") + StateName(after.simCard_.simState_) +
            " kind=" + KindName(after.simCard_.simKind_) +
            " iccid=" + (after.simCard_.simIccid_ == before.simCard_.simIccid_ ? "restored" : "changed") +
            " accepted=" + AcceptedName(after.simAcceptedIccStatus_) +
            " registry=+" + std::to_string(after.simRegistry_.size() - software.simRegistry_.size()) +
            " observer=+" + std::to_string(after.simStateObserverCalls_ - software.simStateObserverCalls_) +
            " common=+" + std::to_string(after.simCommonEvents_ - commonBefore);
    }

    std::string DeviceAbsentApplied()
    {
        simProtocol_.DeviceChange(0, {});
        simProtocol_.DeviceChange(1, {});
        simProtocol_.Settle();
        EXPECT_EQ(simProtocol_.Pending(), 4u);
        unsigned delivered = 0;
        delivered += simProtocol_.RespondMatching([](int slot, const DeviceCard &card) {
            return slot == 0 && card.simState_ == State::Absent;
        });
        delivered += simProtocol_.RespondMatching([](int slot, const DeviceCard &card) {
            return slot == 1 && card.simState_ == State::Absent;
        });
        simDeliveredReplies_ += delivered;
        const auto keptNeighbor = simProtocol_.Checkpoint(0);
        const auto keptOriginal = simProtocol_.Checkpoint(1);
        ExpectSameSlot(keptNeighbor, simSoftwareNeighbor_);
        ExpectSameSlot(keptOriginal, simSoftwareOriginal_);
        return "absent-replies=" + std::to_string(delivered) +
            " slot0=" + (keptNeighbor.simCard_.simState_ == simSoftwareNeighbor_.simCard_.simState_ ?
                "kept" : "changed") +
            " slot1=" + (keptOriginal.simCard_.simState_ == simSoftwareOriginal_.simCard_.simState_ ?
                "kept" : "changed");
    }

    std::string LateReadyIgnored()
    {
        const unsigned commonBefore = simProtocol_.Checkpoint(0).simCommonEvents_;
        unsigned delivered = 0;
        delivered += simProtocol_.RespondMatching([](int slot, const DeviceCard &card) {
            return slot == 0 && card.simState_ == State::Ready;
        });
        delivered += simProtocol_.RespondMatching([](int slot, const DeviceCard &card) {
            return slot == 1 && card.simState_ == State::Ready;
        });
        simDeliveredReplies_ += delivered;
        const auto afterNeighbor = simProtocol_.Checkpoint(0);
        const auto afterOriginal = simProtocol_.Checkpoint(1);
        ExpectSameSlot(afterNeighbor, simSoftwareNeighbor_);
        ExpectSameSlot(afterOriginal, simSoftwareOriginal_);
        return "ready-replies=" + std::to_string(delivered) +
            " slot0=" + (afterNeighbor.simCard_.simState_ == simSoftwareNeighbor_.simCard_.simState_ ?
                "kept" : "changed") +
            " slot1=" + (afterOriginal.simCard_.simState_ == simSoftwareOriginal_.simCard_.simState_ ?
                "kept" : "changed") +
            " events=" + (afterNeighbor.simCommonEvents_ == commonBefore ? "unchanged" : "raised");
    }
};

TEST_F(SimAdvancedTest, DualSlotMappingsOnOneTrackResolveLateRepliesPerSlot)
{
    StateProtocol protocol(*this);
    MappingProtocolDriver driver {protocol};
    ExerciseDualSlotMappingCompatibility(BehaviorSide::Legacy, driver);
}

// LD-03 T2 (P2.1-T01): Legacy characterization of the personalization lock reasons.
// Independent LD-28 append: the expected rows, the behavior_trace/1 property and
// the input digest are inline because the append may carry no preprocessor line or
// helper outside the test body. Values mirror personalized_lock_scenario.h and
// behavior_trace.h; the both runner compares this trace with the Target row by row.
TEST_F(SimAdvancedTest, PersonalizedLockReasonProjection)
{
    struct Step { const char *simName_; int simLock_; const char *simExpected_; };
    // simLock_ 3..8 is the TelephonyLockReason of the lock to apply; 0 returns to READY.
    constexpr Step steps[] = {
        {"ph-net-pin", 3, "1,2,6,2,2,2,2,3"}, {"ph-net-puk", 4, "1,2,7,2,3,2,2,4"},
        {"ph-net-sub-pin", 5, "1,2,8,2,4,2,2,5"}, {"ph-net-sub-puk", 6, "1,2,9,2,5,2,2,6"},
        {"ph-sp-pin", 7, "1,2,10,2,6,2,2,7"}, {"ph-sp-puk", 8, "1,2,11,2,7,2,2,8"},
        {"repeat-ph-sp-puk", 8, "1,2,11,2,7,2,2,8"}, {"ph-ready", 0, "1,4,1,2,8,4,2,0"},
    };
    constexpr const char *kNeighborExpected = "1,4,1,2,1,4,2,0";
    StateProtocol protocol(*this);
    protocol.Start(2);
    protocol.Change(0, {State::Ready, CardKind::Usim, "perso-neighbor"});
    protocol.Change(1, {State::Ready, CardKind::Usim, "perso-current"});
    const auto row = [&](int slot) {
        const auto point = protocol.Checkpoint(slot);
        const auto reread = protocol.Checkpoint(slot);
        // Observer counters are delivered asynchronously by the fixture; only the
        // synchronous Registry projection is the Oracle for the lock reason.
        EXPECT_EQ(reread.simCard_.simState_, point.simCard_.simState_);
        EXPECT_EQ(reread.simCard_.simIccid_, point.simCard_.simIccid_);
        EXPECT_EQ(reread.simAcceptedIccStatus_, point.simAcceptedIccStatus_);
        EXPECT_EQ(reread.simRegistry_.size(), point.simRegistry_.size());
        EXPECT_EQ(reread.simCommonEvents_, point.simCommonEvents_);
        const auto last = point.simRegistry_.empty() ? nullptr : &point.simRegistry_.back();
        return std::to_string(point.simCard_.simPresent_) + "," + std::to_string(static_cast<int>(point.simCard_.simState_)) +
            "," + std::to_string(point.simAcceptedIccStatus_) + "," + std::to_string(static_cast<int>(point.simCard_.simKind_)) +
            "," + std::to_string(point.simRegistry_.size()) + "," + std::to_string(last ? static_cast<int>(last->simState_) : -1) +
            "," + std::to_string(last ? static_cast<int>(last->simKind_) : -1) +
            "," + std::to_string(last ? static_cast<int>(last->simReason_) : -1);
    };
    std::string operations;
    std::string rows;
    unsigned long long digest = 0xCBF29CE484222325ULL;
    const auto check = [&](const std::string &id, const std::string &expected, const std::string &output) {
        for (const unsigned char byte : id + '\n' + operations + "\nDEFINED\n") {
            digest = (digest ^ byte) * 0x100000001B3ULL;
        }
        EXPECT_EQ(output, expected) << "BEHAVIOR_MISMATCH row=" << id << " input=" << operations;
        rows += std::string(rows.empty() ? "" : ",") + "{\"id\":\"" + id + "\",\"input\":\"" + operations +
            "\",\"source\":\"ObservePersonalizedLock\",\"status\":\"DEFINED\",\"output\":\"" + output + "\",\"expected\":\"" +
            expected + "\"}";
    };
    for (const auto &step : steps) {
        SCOPED_TRACE(step.simName_);
        if (step.simLock_ == 0) {
            protocol.Change(1, {State::Ready, CardKind::Usim, "perso-current"});
        } else {
            const DeviceCard card {State::Locked, CardKind::Usim, "perso-current", static_cast<Lock>(step.simLock_)};
            protocol.Change(1, card);
        }
        operations += std::string(operations.empty() ? "" : " > ") + step.simName_;
        check(std::string(step.simName_) + "/neighbor", kNeighborExpected, row(0));
        check(std::string(step.simName_) + "/observed", step.simExpected_, row(1));
    }
    constexpr unsigned long long kReviewedInputs = 0x37A84931A7439295ULL;
    testing::Test::RecordProperty("behavior_trace", "{\"format\":\"behavior_trace/1\",\"seed\":\"0\",\"reviewed_inputs\":" +
        std::string(digest == kReviewedInputs ? "true" : "false") + ",\"rows\":[" + rows + "]}");
}
} // namespace SimGuard
