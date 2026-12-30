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
 * Target-side counterpart of the P2.6-T01 Legacy characterization (RealLoadRefresh). The family
 * rows replay the READY full round and the ICC refresh round through SimRecordLoadSession over the
 * Legacy-shaped transport and must reproduce the measured digests; the semantics rows verify the
 * serial baffle window, the refresh branch counter table and the bounded load chain directly.
 */
#include <limits>
#include <string>
#include <vector>

#include "../../shared/load_refresh_scenario.h"
#include "card/records/sim_load_session.h"

namespace OHOS::Telephony::MultiSim::Test {

namespace {
using OHOS::Telephony::MultiSim::SimEfCardFamily;
using OHOS::Telephony::MultiSim::SimRecordLoadSession;
using OHOS::Telephony::MultiSim::SimLoadTransport;

/** @brief Maps the scenario family name onto the router family. */
SimEfCardFamily FamilyOf(const std::string &name)
{
    if (name == "family-usim") {
        return SimEfCardFamily::SIM_USIM;
    }
    if (name == "family-isim") {
        return SimEfCardFamily::SIM_ISIM;
    }
    if (name == "family-ruim") {
        return SimEfCardFamily::SIM_RUIM;
    }
    return SimEfCardFamily::SIM_GSM;
}

/**
 * @brief Legacy-shaped transport: every descriptor request stays unanswered, so each placed chain
 *     aborts right after GET_RESPONSE exactly as the assembled Legacy graph measures.
 */
class FakeLegacyLoadTransport final : public SimLoadTransport {
public:
    /** @brief Returns "" so the chain aborts, matching the Legacy graph. */
    std::string DescriptorReply(unsigned fileId) const override
    {
        (void)fileId;
        return "";
    }

    /** @brief Returns an empty invalid list. */
    std::string InvalidReply(unsigned fileId) const override
    {
        (void)fileId;
        return "";
    }

    /** @brief Returns a deterministic record payload. */
    std::string RecordReply(unsigned fileId, int recordNumber) const override
    {
        (void)fileId;
        (void)recordNumber;
        return "";
    }
};

/** @brief Scripted success transport: one valid descriptor, three ten-byte records. */
class FakeScriptedLoadTransport final : public SimLoadTransport {
public:
    /** @brief Returns the valid linear descriptor. */
    std::string DescriptorReply(unsigned fileId) const override
    {
        (void)fileId;
        return "0000001E000004000000000000010A";
    }

    /** @brief Returns the scripted invalid list. */
    std::string InvalidReply(unsigned fileId) const override
    {
        (void)fileId;
        return simInvalid_;
    }

    /** @brief Returns a deterministic record payload. */
    std::string RecordReply(unsigned fileId, int recordNumber) const override
    {
        (void)fileId;
        return "REC" + std::to_string(recordNumber);
    }

    /** @brief Sets the invalid record list. */
    void Script(const std::string &invalid)
    {
        simInvalid_ = invalid;
    }

private:
    std::string simInvalid_;
};

/** @brief The probe order of the Legacy characterization. */
std::vector<unsigned> ProbeList()
{
    return {0x6FAD, 0x6F38, 0x6F3E, 0x6F3F, 0x6F13, 0x6FCB, 0x6F11, 0x6F02, 0x6F07};
}
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: MigrationP26T01.PreservesCharacterizedBehavior
// business: 装载会话整轮对照 / Load Session Full Round
// preconditions: 每阶段独立运行时实例，Legacy 形状传输不回描述符
// level: component_integration
// entry_type: direct_component
// production_entry: SimRecordLoadSession::BuildLoadDigest
// production_source: card/records/sim_load_session.cpp
// call_chain: SimRecordLoadSession::BuildLoadDigest → SimRecordLoadSession::RunLoadChain → FakeLegacyLoadTransport
// test_doubles: FakeLegacyLoadTransport（描述符不应答，链中止）
// assertions: 行为追踪 rows == Legacy 冻结 READY/Refresh 两行
// breakpoints: card/records/sim_load_session.cpp#SimRecordLoadSession::BuildLoadDigest
// coverage_boundary: ICCID 重载计数定时器竞争与锁定态 LI/PL/ICCID 局部装载为源码确认边界
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP26T01, PreservesCharacterizedBehavior)
{
    const std::vector<unsigned> probes = ProbeList();
    FakeLegacyLoadTransport transport;
    const auto act = [&probes, &transport](const SimGuard::LoadCase &item) {
        return SimRecordLoadSession::BuildLoadDigest(item.simName_, FamilyOf(item.simName_), probes, transport);
    };
    SimGuard::ExerciseLoadRefresh(SimGuard::BehaviorSide::Target, act);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP26T01.SerialAndRefreshSemantics
// business: 串号挡板与刷新分支语义 / Serial Baffle and Refresh Branches
// preconditions: 锚点与回包串号按行受控
// level: component_integration
// entry_type: direct_component
// production_entry: SimRecordLoadSession::StaleSerial
// production_source: card/records/sim_load_session.cpp
// call_chain: SimRecordLoadSession::StaleSerial → SimRecordLoadSession::RefreshCountDelta → SimRecordLoadSession::RunLoadChain
// test_doubles: FakeScriptedLoadTransport（成功描述符+受控无效表）
// assertions: 串号边界丢弃/回绕与无 serial 保留；MBDN 等计数 +1、FDN/CFIS/CFF 为 0、默认整轮；边界=声明记录数且 SEEK 跳过
// breakpoints: card/records/sim_load_session.cpp#SimRecordLoadSession::StaleSerial
// coverage_boundary: 邻槽隔离由账户图跨槽断言覆盖；迟到回包仅写缓存不唤醒
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP26T01, SerialAndRefreshSemantics)
{
    const int anchor = 1000;
    // The boundary reply (equal to the anchor) is stale and dropped.
    EXPECT_TRUE(SimRecordLoadSession::StaleSerial(anchor, anchor));
    // A reply just below the anchor inside the half-int window is stale and dropped.
    EXPECT_TRUE(SimRecordLoadSession::StaleSerial(anchor, anchor - 1));
    // The wraparound path stays live: far below by more than half the int range.
    EXPECT_FALSE(SimRecordLoadSession::StaleSerial(anchor, anchor - std::numeric_limits<int>::max()));
    // The no-serial path stays live.
    EXPECT_FALSE(SimRecordLoadSession::StaleSerial(anchor, 0));
    // A reply above the anchor belongs to the next round and stays live.
    EXPECT_FALSE(SimRecordLoadSession::StaleSerial(anchor, anchor + 1));
    // The refresh branch counter table.
    EXPECT_EQ(1, SimRecordLoadSession::RefreshCountDelta(0x6FC7)); // MBDN
    EXPECT_EQ(1, SimRecordLoadSession::RefreshCountDelta(0x6F17)); // MAILBOX_CPHS
    EXPECT_EQ(1, SimRecordLoadSession::RefreshCountDelta(0x6F15)); // CSP_CPHS
    EXPECT_EQ(1, SimRecordLoadSession::RefreshCountDelta(0x6F40)); // MSISDN
    EXPECT_EQ(0, SimRecordLoadSession::RefreshCountDelta(0x6F3B)); // FDN
    EXPECT_EQ(0, SimRecordLoadSession::RefreshCountDelta(0x6FCB)); // CFIS
    EXPECT_EQ(0, SimRecordLoadSession::RefreshCountDelta(0x6F13)); // CFF_CPHS
    EXPECT_EQ(-1, SimRecordLoadSession::RefreshCountDelta(0x6FAD)); // default full round
    // The bounded load chain over a scripted success transport.
    FakeScriptedLoadTransport transport;
    transport.Script("");
    EXPECT_EQ("c0,b2,b2,b2", SimRecordLoadSession::RunLoadChain(0x6F3A, transport));
    transport.Script("02");
    EXPECT_EQ("c0,b2,b2", SimRecordLoadSession::RunLoadChain(0x6F3A, transport));
}
} // namespace OHOS::Telephony::MultiSim::Test
