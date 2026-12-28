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

#include <memory>
#include <type_traits>

#include "gmock/gmock.h"
#include "gtest/gtest.h"

// Include the angle form first so the production guard cannot hide a split header search path.
#include <esim_service.h>
#include "core_service_sim.h"
#include "esim_manager.h"
#include "mock_tel_ril_manager.h"
#include "parameter_mock.h"
#include "security_boundary.h"
#include "sim_constant.h"
#include "tel_ril_sim_parcel.h"
#include "telephony_errors.h"

namespace {
using namespace OHOS::Telephony;
using OHOS::AppExecFwk::InnerEvent;
using testing::_;
using testing::StrEq;
using testing::StrictMock;

static_assert(std::is_same_v<decltype(EsimProfile::portIndex), int32_t>,
    "Legacy Host must see the adapted portIndex before esim_file.h includes the quoted header");

/**
 * @brief Exercises the real file through the enabled manager with a rejected RIL channel.
 * @note The synchronous reply completes the open request before the manager and scoped services are destroyed.
 */
TEST(LegacyEsimHost, SwitchToProfileReportsChannelOpenFailure)
{
    StrictMock<SimHost::MockParameterService> parameters;
    SimHost::ScopedParameterService parameterScope(parameters);
    StrictMock<PrimarySlotHost::ExternalIdentity> identity;
    PrimarySlotHost::IdentityScope identityScope(identity);
    auto ril = std::make_shared<StrictMock<MockTelRilManager>>();
    EXPECT_CALL(parameters, Read(StrEq("sim.host.esim.supported.0"), _, _, _))
        .WillOnce([](const char *, const char *, char *value, unsigned int length) {
            return SimHost::CopyParameterValue("true", value, length);
        });
    EsimManager manager(ril);
    ASSERT_TRUE(manager.OnInit(1));

    bool verified = true;
    ASSERT_EQ(manager.GetEsimCaVerifyResult(0, verified), TELEPHONY_ERR_SUCCESS);
    EXPECT_FALSE(verified);
    EXPECT_CALL(parameters, Read(StrEq("const.ril.sim.esim_support_mep"), _, _, _))
        .WillOnce([](const char *, const char *fallback, char *value, unsigned int length) {
            return SimHost::CopyParameterValue(fallback, value, length);
        });
    EXPECT_CALL(*ril, SimOpenLogicalChannel(0, ISDR_AID, -1, _))
        .WillOnce([](int32_t, const std::string &, int32_t, const InnerEvent::Pointer &request) {
            // Dispatch a rejected channel to the requesting EsimFile without starting a worker or waiting for timeout.
            EXPECT_EQ(request->GetInnerEventId(), MSG_ESIM_OPEN_CHANNEL_DONE);
            auto owner = request->GetOwner();
            if (!owner) {
                ADD_FAILURE() << "Missing logical channel request owner";
                return TELEPHONY_ERR_RIL_CMD_FAIL;
            }
            auto response = std::make_shared<OpenLogicalChannelResponse>();
            response->channelId = 0;
            owner->ProcessEvent(InnerEvent::Get(request->GetInnerEventId(), response));
            return TELEPHONY_ERR_SUCCESS;
        });
    EXPECT_CALL(identity, WriteParameter(USER_PREFER_PRIMARY_SLOT, "true")).WillOnce(testing::Return(0));

    constexpr int32_t portIndex = 3;
    constexpr bool forceDisableProfile = false;
    int32_t result = 0;
    ASSERT_EQ(manager.SwitchToProfile(0, portIndex, u"1234", forceDisableProfile, result), TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(result, static_cast<int32_t>(ResultInnerCode::RESULT_EUICC_CARD_CHANNEL_OPEN_FAILED));
    int32_t observedPort = -1;
    ASSERT_EQ(manager.GetEsimPortIndex(0, observedPort), TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(observedPort, portIndex);
}
} // namespace
