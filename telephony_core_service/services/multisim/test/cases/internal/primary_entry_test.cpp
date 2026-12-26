// SPDX-License-Identifier: Apache-2.0
#include "internal/host/primary_entry_fixture.h"
#include "../shared/identity_compatibility_scenario.h"
#include "../shared/real_sim_count_scenario.h"
#include <future>
namespace PrimarySlotHost {
TEST_F(PrimaryEntry, ThirdSlotVisibilityFollowsCaller)
{
    SimGuard::ExerciseRealSimCountForCaller([&](int32_t count, bool mayAccessThirdSlot) {
        EXPECT_CALL(*simManager_, GetRealSimCount()).WillOnce(Return(count));
        if (count == SLOT_3_INDEX) {
            EXPECT_CALL(simIdentity_, TokenType(101)).WillOnce(Return(mayAccessThirdSlot ? TOKEN_NATIVE : TOKEN_HAP));
            if (!mayAccessThirdSlot) {
                EXPECT_CALL(simIdentity_, SystemApp(0x100000065ULL)).WillOnce(Return(false));
            }
        }
        return simCore_.GetRealSimCount();
    });
}

TEST_F(PrimaryEntry, SignedCountIsProjectedPerCaller)
{
    SimGuard::CheckVisibleCount(SimGuard::BehaviorSide::Legacy, [this](int32_t count, bool mayAccessThirdSlot) {
        EXPECT_CALL(*simManager_, GetRealSimCount()).WillOnce(Return(count));
        // A shell caller bypasses the HAP system-app check. Other counts must skip both checks.
        if (count == SLOT_3_INDEX) {
            EXPECT_CALL(simIdentity_, TokenType(101)).WillOnce(Return(mayAccessThirdSlot ? TOKEN_SHELL : TOKEN_HAP));
            if (!mayAccessThirdSlot) {
                EXPECT_CALL(simIdentity_, SystemApp(0x100000065ULL)).WillOnce(Return(false));
            }
        }
        return simCore_.GetRealSimCount();
    });
}

TEST_F(PrimaryEntry, AccountListChecksPermissionAndFiltersRestrictedSlots)
{
    using OHOS::Telephony::IccAccountInfo;
    for (const bool privileged : {false, true}) {
        EXPECT_CALL(simIdentity_, TokenType(101))
            .Times(3).WillRepeatedly(Return(privileged ? TOKEN_NATIVE : TOKEN_HAP));
        EXPECT_CALL(simIdentity_, Verify(101, Permission::GET_TELEPHONY_STATE))
            .WillOnce(Return(privileged ? PERMISSION_GRANTED : PERMISSION_DENIED));
        if (!privileged) {
            EXPECT_CALL(simIdentity_, SystemApp(0x100000065ULL)).Times(2).WillRepeatedly(Return(false));
        }
        EXPECT_CALL(*simManager_, GetAllSimAccountInfoList(!privileged, _)).WillOnce([](bool, auto &rows) {
            rows.resize(3);
            rows[0].slotIndex = SLOT_3_INDEX;
            rows[1].slotIndex = SLOT_3_INDEX;
            rows[2].slotIndex = 0;
            rows[2].simId = 101;
            rows[2].isActive = false;
            return TELEPHONY_ERR_SUCCESS;
        });
        std::vector<IccAccountInfo> rows;
        ASSERT_EQ(simCore_.GetAllSimAccountInfoList(rows), TELEPHONY_ERR_SUCCESS);
        ASSERT_EQ(rows.size(), privileged ? 3u : 1u);
        EXPECT_EQ(rows.back().simId, 101);
        EXPECT_FALSE(rows.back().isActive);
    }
}

TEST_F(PrimaryEntry, AccountListPreservesManagerFailureAndSuccessfulEmptyResult)
{
    EXPECT_CALL(simIdentity_, TokenType(101)).Times(2).WillRepeatedly(Return(TOKEN_NATIVE));
    EXPECT_CALL(simIdentity_, Verify(101, Permission::GET_TELEPHONY_STATE))
        .Times(2).WillRepeatedly(Return(PERMISSION_GRANTED));
    EXPECT_CALL(*simManager_, GetAllSimAccountInfoList(false, _))
        .WillOnce(Return(TELEPHONY_ERR_NO_SIM_CARD)).WillOnce(Return(TELEPHONY_ERR_SUCCESS));
    std::vector<OHOS::Telephony::IccAccountInfo> rows;
    EXPECT_EQ(simCore_.GetAllSimAccountInfoList(rows), TELEPHONY_ERR_NO_SIM_CARD);
    EXPECT_EQ(simCore_.GetAllSimAccountInfoList(rows), TELEPHONY_ERR_SUCCESS);
    EXPECT_TRUE(rows.empty());
}

TEST_F(PrimaryEntry, StopSealsOldHandleBeforeParameterAndManagerWrite)
{
    simCore_.StopAccepting();
    EXPECT_EQ(simCore_.SetPrimarySlotId(1), TELEPHONY_ERR_LOCAL_PTR_NULL);
    EXPECT_EQ(simCore_.SetActiveSim(1,1), TELEPHONY_ERR_LOCAL_PTR_NULL);
    EXPECT_TRUE(simCore_.AcceptedCallsDrained());
}

TEST_F(PrimaryEntry, StopDoesNotCrossAlreadyAcceptedParameterWrite)
{
    Permit();
    EXPECT_CALL(*simManager_, HasSimCard(1, _)).WillOnce(DoAll(SetArgReferee<1>(true), Return(0)));
    std::promise<void> entered, release;
    auto released=release.get_future().share();
    EXPECT_CALL(*simManager_, IsSimActive(1)).WillOnce([&] {
        entered.set_value(); released.wait(); return true;
    });
    EXPECT_CALL(simIdentity_, WriteParameter(USER_PREFER_PRIMARY_SLOT, "true")).WillOnce(Return(0));
    EXPECT_CALL(*simManager_, SetPrimarySlotId(1,true)).WillOnce(Return(TELEPHONY_ERR_SUCCESS));
    auto accepted=std::async(std::launch::async,[&] { return simCore_.SetPrimarySlotId(1); });
    ASSERT_EQ(entered.get_future().wait_for(std::chrono::seconds(3)),std::future_status::ready);
    simCore_.StopAccepting();
    EXPECT_FALSE(simCore_.AcceptedCallsDrained());
    EXPECT_EQ(accepted.wait_for(std::chrono::milliseconds(0)),std::future_status::timeout);
    release.set_value();
    EXPECT_EQ(accepted.get(),TELEPHONY_ERR_SUCCESS);
    EXPECT_TRUE(simCore_.WaitForAcceptedCallsDrained(std::chrono::seconds(3)));
}

TEST_F(PrimaryEntry, ManagerReplacementWaitsForAcceptedCallAndGetReturnsSnapshot)
{
    Permit();
    EXPECT_CALL(*simManager_, HasSimCard(1, _)).WillOnce(DoAll(SetArgReferee<1>(true), Return(0)));
    std::promise<void> entered, release;
    auto released=release.get_future().share();
    EXPECT_CALL(*simManager_, IsSimActive(1)).WillOnce([&] {
        entered.set_value(); released.wait(); return true;
    });
    EXPECT_CALL(simIdentity_, WriteParameter(USER_PREFER_PRIMARY_SLOT, "true")).WillOnce(Return(0));
    EXPECT_CALL(*simManager_, SetPrimarySlotId(1,true)).WillOnce(Return(TELEPHONY_ERR_SUCCESS));
    auto accepted=std::async(std::launch::async,[&] { return simCore_.SetPrimarySlotId(1); });
    ASSERT_EQ(entered.get_future().wait_for(std::chrono::seconds(3)),std::future_status::ready);
    auto replacement=std::make_shared<testing::StrictMock<ManagerSeam>>();
    auto replace=std::async(std::launch::async,[&] { simCore_.SetSimManager(replacement); });
    EXPECT_EQ(replace.wait_for(std::chrono::milliseconds(20)),std::future_status::timeout);
    const auto oldSnapshot=simCore_.GetSimManager();
    EXPECT_EQ(oldSnapshot.get(),simManager_.get());
    release.set_value();
    EXPECT_EQ(accepted.get(),TELEPHONY_ERR_SUCCESS);
    replace.get();
    const auto newSnapshot=simCore_.GetSimManager();
    EXPECT_EQ(newSnapshot.get(),replacement.get());
    EXPECT_EQ(oldSnapshot.get(),simManager_.get());
}

TEST_F(PrimaryEntry, StopDuringReplacementDoesNotReopenOldCloseGeneration)
{
    Permit();
    EXPECT_CALL(*simManager_, HasSimCard(1, _)).WillOnce(DoAll(SetArgReferee<1>(true), Return(0)));
    std::promise<void> entered, release;
    auto released=release.get_future().share();
    EXPECT_CALL(*simManager_, IsSimActive(1)).WillOnce([&] {
        entered.set_value(); released.wait(); return true;
    });
    EXPECT_CALL(simIdentity_, WriteParameter(USER_PREFER_PRIMARY_SLOT, "true")).WillOnce(Return(0));
    EXPECT_CALL(*simManager_, SetPrimarySlotId(1,true)).WillOnce(Return(TELEPHONY_ERR_SUCCESS));
    auto accepted=std::async(std::launch::async,[&] { return simCore_.SetPrimarySlotId(1); });
    ASSERT_EQ(entered.get_future().wait_for(std::chrono::seconds(3)),std::future_status::ready);
    auto replacement=std::make_shared<testing::StrictMock<ManagerSeam>>();
    auto replace=std::async(std::launch::async,[&] { simCore_.SetSimManager(replacement); });
    EXPECT_EQ(replace.wait_for(std::chrono::milliseconds(20)),std::future_status::timeout);
    simCore_.StopAccepting();
    release.set_value();
    EXPECT_EQ(accepted.get(),TELEPHONY_ERR_SUCCESS);
    replace.get();
    EXPECT_EQ(simCore_.GetSimManager().get(),replacement.get());
    EXPECT_EQ(simCore_.SetPrimarySlotId(1),TELEPHONY_ERR_LOCAL_PTR_NULL);
}

TEST_F(PrimaryEntry, StopReopensOnlyOnNewManagerGeneration)
{
    simCore_.StopAccepting();
    EXPECT_EQ(simCore_.SetPrimarySlotId(1),TELEPHONY_ERR_LOCAL_PTR_NULL);
    auto replacement=std::make_shared<testing::StrictMock<ManagerSeam>>();
    simManager_=replacement;
    simCore_.SetSimManager(simManager_);
    Permit();
    Ready(1);
    Delegate(1,TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(simCore_.SetPrimarySlotId(1),TELEPHONY_ERR_SUCCESS);
}

TEST_F(PrimaryEntry, NonSystemCallerPrecedesPermissionAndNullManager)
{
    simCore_.SetSimManager(nullptr);
    EXPECT_CALL(simIdentity_, TokenType(101)).WillOnce(Return(TOKEN_HAP));
    EXPECT_CALL(simIdentity_, SystemApp(0x100000065ULL)).WillOnce(Return(false));
    EXPECT_EQ(simCore_.SetPrimarySlotId(SLOT_3_INDEX), TELEPHONY_ERR_ILLEGAL_USE_OF_SYSTEM_API);
}
TEST_F(PrimaryEntry, PermissionDenialPrecedesNullManager)
{
    simCore_.SetSimManager(nullptr);
    Permit(TOKEN_HAP, false);
    EXPECT_EQ(simCore_.SetPrimarySlotId(SLOT_3_INDEX), TELEPHONY_ERR_PERMISSION_ERR);
}
TEST_F(PrimaryEntry, NullManagerPrecedesCapabilityRecheck)
{
    simCore_.SetSimManager(nullptr);
    Permit();
    EXPECT_EQ(simCore_.SetPrimarySlotId(SLOT_3_INDEX), TELEPHONY_ERR_LOCAL_PTR_NULL);
}
TEST_F(PrimaryEntry, ChangedExternalSystemAppDecisionRejectsExtendedSlot)
{
    // Explicit policy-service fault/revocation between two checks, not a normal
    // stable-caller scenario: both real component guards consult the same API.
    EXPECT_CALL(simIdentity_, TokenType(101)).Times(3).WillRepeatedly(Return(TOKEN_HAP));
    EXPECT_CALL(simIdentity_, SystemApp(0x100000065ULL)).WillOnce(Return(true)).WillOnce(Return(false));
    EXPECT_CALL(simIdentity_, Verify(101, Permission::SET_TELEPHONY_STATE)).WillOnce(Return(PERMISSION_GRANTED));
    EXPECT_EQ(simCore_.SetPrimarySlotId(SLOT_3_INDEX), TELEPHONY_ERR_SLOTID_INVALID);
}
TEST_F(PrimaryEntry, MissingCardStopsBeforeActiveAndPreference)
{
    Permit();
    EXPECT_CALL(*simManager_, HasSimCard(1, _)).WillOnce(DoAll(SetArgReferee<1>(false), Return(0)));
    EXPECT_EQ(simCore_.SetPrimarySlotId(1), TELEPHONY_ERR_NO_SIM_CARD);
}
TEST_F(PrimaryEntry, InactiveCardStopsBeforePreferenceAndSwitch)
{
    Permit();
    testing::InSequence order;
    EXPECT_CALL(*simManager_, HasSimCard(1, _)).WillOnce(DoAll(SetArgReferee<1>(true), Return(0)));
    EXPECT_CALL(*simManager_, IsSimActive(1)).WillOnce(Return(false));
    EXPECT_EQ(simCore_.SetPrimarySlotId(1), TELEPHONY_ERR_SLOTID_INVALID);
}
TEST_F(PrimaryEntry, ReadyCardWritesPreferenceBeforeDelegatingExactTarget)
{
    Permit(TOKEN_HAP);
    testing::InSequence order;
    Ready(1);
    Delegate(1, TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(simCore_.SetPrimarySlotId(1), TELEPHONY_ERR_SUCCESS);
}
TEST_F(PrimaryEntry, ManagerFailureReturnedUnchangedAfterPreferenceWrite)
{
    Permit();
    testing::InSequence order;
    Ready(0);
    Delegate(0, TELEPHONY_ERR_RIL_CMD_FAIL);
    EXPECT_EQ(simCore_.SetPrimarySlotId(0), TELEPHONY_ERR_RIL_CMD_FAIL);
}
TEST_F(PrimaryEntry, FailedPreferenceWriteStillDelegatesCurrentBehavior)
{
    RecordProperty("oracle", "legacy_characterization_SetParameter_return_is_ignored");
    Permit();
    testing::InSequence order;
    Ready(1);
    Delegate(1, TELEPHONY_ERR_SUCCESS, -1);
    EXPECT_EQ(simCore_.SetPrimarySlotId(1), TELEPHONY_ERR_SUCCESS);
}
TEST_F(PrimaryEntry, PresenceQueryFailureWithFalseOutputReturnsNoCard)
{
    RecordProperty("oracle", "legacy_characterization_HasSimCard_return_is_ignored");
    Permit();
    EXPECT_CALL(*simManager_, HasSimCard(1, _)).WillOnce(Return(TELEPHONY_ERR_RIL_CMD_FAIL));
    EXPECT_EQ(simCore_.SetPrimarySlotId(1), TELEPHONY_ERR_NO_SIM_CARD);
}
TEST_F(PrimaryEntry, PresenceQueryFailureWithTrueOutputStillDelegates)
{
    RecordProperty("oracle", "legacy_characterization_HasSimCard_return_is_ignored");
    Permit();
    testing::InSequence order;
    Ready(1, TELEPHONY_ERR_RIL_CMD_FAIL);
    Delegate(1, TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(simCore_.SetPrimarySlotId(1), TELEPHONY_ERR_SUCCESS);
}
TEST_F(PrimaryEntry, StableSystemAppPassesExtendedSlotCapability)
{
    EXPECT_CALL(simIdentity_, TokenType(101)).Times(3).WillRepeatedly(Return(TOKEN_HAP));
    EXPECT_CALL(simIdentity_, SystemApp(0x100000065ULL)).Times(2).WillRepeatedly(Return(true));
    EXPECT_CALL(simIdentity_, Verify(101, Permission::SET_TELEPHONY_STATE)).WillOnce(Return(PERMISSION_GRANTED));
    testing::InSequence order;
    Ready(SLOT_3_INDEX);
    Delegate(SLOT_3_INDEX, TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(simCore_.SetPrimarySlotId(SLOT_3_INDEX), TELEPHONY_ERR_SUCCESS);
}
class NativeOrShell : public PrimaryEntry, public testing::WithParamInterface<ATokenTypeEnum> {};
TEST_P(NativeOrShell, SystemAppAndExtendedCapabilityUseRealTokenRules)
{
    EXPECT_CALL(simIdentity_, TokenType(101)).Times(3).WillRepeatedly(Return(GetParam()));
    EXPECT_CALL(simIdentity_, Verify(101, Permission::SET_TELEPHONY_STATE)).WillOnce(Return(PERMISSION_GRANTED));
    testing::InSequence order;
    Ready(SLOT_3_INDEX);
    Delegate(SLOT_3_INDEX, TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(simCore_.SetPrimarySlotId(SLOT_3_INDEX), TELEPHONY_ERR_SUCCESS);
}
INSTANTIATE_TEST_SUITE_P(CallerKinds, NativeOrShell, testing::Values(TOKEN_NATIVE, TOKEN_SHELL));
}
