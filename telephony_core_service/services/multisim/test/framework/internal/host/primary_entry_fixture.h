// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <gmock/gmock.h>
#include "core_service_sim.h"
#include "multi_sims_capability_manager.h"
#include "core_service_errors.h"
#include "telephony_permission.h"
#include "internal/host/primary/security_boundary.h"
#include "internal/host/primary/unscripted_sim_manager.h"
namespace PrimarySlotHost {
using OHOS::Telephony::CoreServiceSim;
using OHOS::Telephony::SLOT_3_INDEX;
using OHOS::Telephony::TELEPHONY_ERR_ILLEGAL_USE_OF_SYSTEM_API;
using OHOS::Telephony::TELEPHONY_ERR_LOCAL_PTR_NULL;
using OHOS::Telephony::TELEPHONY_ERR_NO_SIM_CARD;
using OHOS::Telephony::TELEPHONY_ERR_PERMISSION_ERR;
using OHOS::Telephony::TELEPHONY_ERR_RIL_CMD_FAIL;
using OHOS::Telephony::TELEPHONY_ERR_SLOTID_INVALID;
using OHOS::Telephony::TELEPHONY_ERR_SUCCESS;
using OHOS::Telephony::USER_PREFER_PRIMARY_SLOT;
using OHOS::Security::AccessToken::PERMISSION_DENIED;
using OHOS::Security::AccessToken::PERMISSION_GRANTED;
using OHOS::Security::AccessToken::TOKEN_HAP;
using OHOS::Security::AccessToken::TOKEN_NATIVE;
using OHOS::Security::AccessToken::TOKEN_SHELL;
namespace Permission = OHOS::Telephony::Permission;
using testing::_;
using testing::Return;
using testing::DoAll;
using testing::SetArgReferee;
/** @brief Strict GMock seam for the Legacy manager calls used by Core entry tests. */
class ManagerSeam : public UnscriptedSimManager {
public:
    MOCK_METHOD(int32_t, GetAllSimAccountInfoList, (bool, std::vector<OHOS::Telephony::IccAccountInfo> &), (override));
    MOCK_METHOD(int32_t, GetRealSimCount, (), (override));
    MOCK_METHOD(int32_t, HasSimCard, (int32_t, bool &), (override));
    MOCK_METHOD(bool, IsSimActive, (int32_t), (override));
    MOCK_METHOD(int32_t, SetPrimarySlotId, (int32_t, bool), (override));
};
/**
 * @brief Fixture for the real CoreServiceSim Primary-entry checks.
 *
 * It substitutes identity and manager ports with strict mocks while retaining the
 * production Core entry logic. Identity and manager scopes are restored with the
 * fixture's member destruction order.
 */
class PrimaryEntry : public testing::Test {
protected:
    testing::StrictMock<ExternalIdentity> simIdentity_;
    IdentityScope simInstalled_{simIdentity_};
    std::shared_ptr<testing::StrictMock<ManagerSeam>> simManager_ =
        std::make_shared<testing::StrictMock<ManagerSeam>>();
    CoreServiceSim simCore_;
    void SetUp() override
    {
        simCore_.SetSimManager(simManager_);
        RecordProperty("scope", "real_CoreServiceSim_Permission_Capability_internal_ISimManager_seam");
        RecordProperty("whole_core_service_chain", "BLOCKED_not_executed");
    }
    void Permit(ATokenTypeEnum type = TOKEN_NATIVE, bool granted = true)
    {
        EXPECT_CALL(simIdentity_, TokenType(101)).Times(2).WillRepeatedly(Return(type));
        if (type == TOKEN_HAP) EXPECT_CALL(simIdentity_, SystemApp(0x100000065ULL)).WillOnce(Return(true));
        EXPECT_CALL(simIdentity_, Verify(101, Permission::SET_TELEPHONY_STATE))
            .WillOnce(Return(granted ? PERMISSION_GRANTED : PERMISSION_DENIED));
    }
    void Ready(int slot, int hasResult = TELEPHONY_ERR_SUCCESS)
    {
        EXPECT_CALL(*simManager_, HasSimCard(slot, _)).WillOnce(DoAll(SetArgReferee<1>(true), Return(hasResult)));
        EXPECT_CALL(*simManager_, IsSimActive(slot)).WillOnce(Return(true));
    }
    void Delegate(int slot, int result, int parameterResult = 0)
    {
        EXPECT_CALL(simIdentity_, WriteParameter(USER_PREFER_PRIMARY_SLOT, "true")).WillOnce(Return(parameterResult));
        EXPECT_CALL(*simManager_, SetPrimarySlotId(slot, true)).WillOnce(Return(result));
    }
};
}
