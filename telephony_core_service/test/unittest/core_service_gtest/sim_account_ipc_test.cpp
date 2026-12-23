// SPDX-License-Identifier: Apache-2.0
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <utility>
#include <vector>

#include "core_service_proxy.h"
#include "core_service_stub.h"
#include "ipc_object_stub.h"
#include "telephony_errors.h"
#include "esim_core_service_stub_test.h"
// The existing Stub fixture defines access macros. Keep them out of this test.
#undef private
#undef protected

namespace OHOS::Telephony {
namespace {
/** @brief Overrides only the account list endpoint of the existing concrete Stub fixture. */
class AccountListStub : public MockCoreServiceStub {
public:
    MOCK_METHOD(int32_t, GetAllSimAccountInfoList, (std::vector<IccAccountInfo> &rows), (override));
};
using AccountServiceMock = testing::StrictMock<AccountListStub>;

/** @brief Supplies an in-process IPC transport while preserving the production Proxy and Stub code. */
class LoopbackAccountRemote final : public IPCObjectStub {
public:
    /** @brief Retains the production Stub whose service boundary the test controls. */
    explicit LoopbackAccountRemote(sptr<AccountServiceMock> service)
        : IPCObjectStub(ICoreService::GetDescriptor()), simService_(std::move(service)) {}

    /** @brief Forwards the unmodified request and records the actual Stub transport status. */
    int32_t SendRequest(uint32_t code, MessageParcel &data, MessageParcel &reply, MessageOption &option) override
    {
        if (simRejectTransport_) {
            return TELEPHONY_ERR_LOCAL_PTR_NULL;
        }
        simLastStubResult_ = simService_->OnRemoteRequest(code, data, reply, option);
        return simLastStubResult_;
    }

    bool simRejectTransport_ {false};
    int32_t simLastStubResult_ {0};
private:
    const sptr<AccountServiceMock> simService_;
};

/** @brief Runs the account list wire contract without starting a system ability or modem. */
class SimAccountIpcTest : public testing::Test {
protected:
    sptr<AccountServiceMock> simService_ = new AccountServiceMock;
    sptr<LoopbackAccountRemote> simRemote_ = new LoopbackAccountRemote(simService_);
    CoreServiceProxy simProxy_ {simRemote_};
};

TEST_F(SimAccountIpcTest, PreservesSparseAccountFieldsThroughProxyAndStub)
{
    EXPECT_CALL(*simService_, GetAllSimAccountInfoList(testing::_)).WillOnce([](auto &rows) {
        IccAccountInfo first;
        first.simId = 7;
        first.slotIndex = 0;
        first.showName = u"First";
        first.showNumber = u"123";
        first.iccId = u"test-first";
        first.isActive = true;
        IccAccountInfo second;
        second.simId = 101;
        second.slotIndex = 1;
        second.showName = u"Second";
        second.isActive = false;
        rows = {first, second};
        return TELEPHONY_ERR_SUCCESS;
    });
    std::vector<IccAccountInfo> rows;
    ASSERT_EQ(simProxy_.GetAllSimAccountInfoList(rows), TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(simRemote_->simLastStubResult_, 0);
    ASSERT_EQ(rows.size(), 2u);
    EXPECT_EQ(rows[0].simId, 7);
    EXPECT_EQ(rows[0].slotIndex, 0);
    EXPECT_EQ(rows[0].showName, u"First");
    EXPECT_EQ(rows[0].showNumber, u"123");
    EXPECT_EQ(rows[0].iccId, u"test-first");
    EXPECT_TRUE(rows[0].isActive);
    EXPECT_EQ(rows[1].simId, 101);
    EXPECT_EQ(rows[1].slotIndex, 1);
    EXPECT_EQ(rows[1].showName, u"Second");
    EXPECT_FALSE(rows[1].isActive);
}

TEST_F(SimAccountIpcTest, ClearsOutputOnlyForSuccessfulEmptyList)
{
    EXPECT_CALL(*simService_, GetAllSimAccountInfoList(testing::_)).WillOnce([](auto &rows) {
        rows.clear();
        return TELEPHONY_ERR_SUCCESS;
    });
    std::vector<IccAccountInfo> rows(1);
    rows[0].simId = 101;
    ASSERT_EQ(simProxy_.GetAllSimAccountInfoList(rows), TELEPHONY_ERR_SUCCESS);
    EXPECT_TRUE(rows.empty());
}

TEST_F(SimAccountIpcTest, MapsStubBusinessFailureAndPreservesOutput)
{
    EXPECT_CALL(*simService_, GetAllSimAccountInfoList(testing::_))
        .WillOnce(testing::Return(TELEPHONY_ERR_LOCAL_PTR_NULL));
    std::vector<IccAccountInfo> rows(1);
    rows[0].simId = 101;
    EXPECT_EQ(simProxy_.GetAllSimAccountInfoList(rows), TELEPHONY_ERR_IPC_CONNECT_STUB_FAIL);
    EXPECT_EQ(simRemote_->simLastStubResult_, TELEPHONY_ERR_WRITE_REPLY_FAIL);
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows[0].simId, 101);
}

TEST_F(SimAccountIpcTest, PreservesOutputWhenTransportRejectsTheRequest)
{
    simRemote_->simRejectTransport_ = true;
    std::vector<IccAccountInfo> rows(1);
    rows[0].simId = 7;
    EXPECT_EQ(simProxy_.GetAllSimAccountInfoList(rows), TELEPHONY_ERR_IPC_CONNECT_STUB_FAIL);
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows[0].simId, 7);
}
} // namespace
} // namespace OHOS::Telephony
