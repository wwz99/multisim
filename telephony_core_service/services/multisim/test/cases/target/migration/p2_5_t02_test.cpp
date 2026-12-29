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
 * Target-side counterpart of the P2.5-T02 Legacy characterization (RealLinearRecords). The family
 * rows replay each card family's probe list through SimLinearRecordRuntime over the Legacy-shaped
 * transport (chains stay unanswered at the descriptor step and abort with no reads) and must
 * produce the same measured digests as the Legacy controllers; the loop rows script a valid
 * descriptor and exercise the declared boundary, the SEEK-invalid skip, the malformed descriptor
 * abort and the silent transport abort.
 */
#include <string>
#include <vector>

#include "../../shared/linear_scenario.h"
#include "card/records/files/sim_linear_record_runtime.h"

namespace OHOS::Telephony::MultiSim::Test {

namespace {
using OHOS::Telephony::MultiSim::SimEfCardFamily;
using OHOS::Telephony::MultiSim::SimLinearChainTransport;
using OHOS::Telephony::MultiSim::SimLinearRecordRuntime;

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
class FakeLegacyGraphTransport final : public SimLinearChainTransport {
public:
    /** @brief Returns "" so the chain aborts with no reads, matching the Legacy graph. */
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

/**
 * @brief Fully scripted transport: descriptor, invalid list and record payloads per file.
 */
class FakeScriptedChainTransport final : public SimLinearChainTransport {
public:
    /** @brief Sets the descriptor payload, the invalid list and the reply count. */
    void Script(const std::string &descriptor, const std::string &invalid, int records)
    {
        simDescriptor_ = descriptor;
        simInvalid_ = invalid;
        simRecords_ = records;
    }

    /** @brief Returns the scripted descriptor payload. */
    std::string DescriptorReply(unsigned fileId) const override
    {
        (void)fileId;
        return simDescriptor_;
    }

    /** @brief Returns the scripted invalid list. */
    std::string InvalidReply(unsigned fileId) const override
    {
        (void)fileId;
        return simInvalid_;
    }

    /** @brief Returns a deterministic payload naming the record number. */
    std::string RecordReply(unsigned fileId, int recordNumber) const override
    {
        (void)fileId;
        return "REC" + std::to_string(recordNumber);
    }

private:
    std::string simDescriptor_;
    std::string simInvalid_;
    int simRecords_ = 0;
};

/** @brief The probe order of the Legacy characterization. */
std::vector<unsigned> ProbeList()
{
    return {0x6FAD, 0x6F38, 0x6F3E, 0x6F3F, 0x6FCB, 0x6F13, 0x6F11, 0x6F41, 0x6F02, 0x6F07, 0x2FE2};
}
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: MigrationP25T02.PreservesCharacterizedBehavior
// business: 线性链摘要逐家族对照 / Linear Chain Digest Per Family
// preconditions: 每家族独立运行时实例，Legacy 形状传输不回描述符
// level: component_integration
// entry_type: direct_component
// production_entry: SimLinearRecordRuntime::BuildFamilyDigest
// production_source: card/records/files/sim_linear_record_runtime.cpp
// call_chain: SimLinearRecordRuntime::BuildFamilyDigest → SimLinearRecordRuntime::RunChain → FakeLegacyGraphTransport
// test_doubles: FakeLegacyGraphTransport（描述符不应答，链中止）
// assertions: 行为追踪 rows == Legacy 冻结 4 家族链摘要行
// breakpoints: card/records/files/sim_linear_record_runtime.cpp#SimLinearRecordRuntime::BuildFamilyDigest
// coverage_boundary: 仅刻画链摘要；记录载荷逐字节、更新 SW 与迟到结果由 SIM-011 透明 IO 边界覆盖
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP25T02, PreservesCharacterizedBehavior)
{
    const std::vector<unsigned> probes = ProbeList();
    FakeLegacyGraphTransport transport;
    const auto act = [&probes, &transport](const SimGuard::LinearCase &item) {
        return SimLinearRecordRuntime::BuildFamilyDigest(FamilyOf(item.simName_), probes, transport);
    };
    SimGuard::ExerciseLinearRecords(SimGuard::BehaviorSide::Target, act);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP25T02.ChainLoopSemantics
// business: 线性链循环语义 / Linear Chain Loop Semantics
// preconditions: 脚本化传输按行受控回包
// level: component_integration
// entry_type: direct_component
// production_entry: SimLinearRecordRuntime::RunChain
// production_source: card/records/files/sim_linear_record_runtime.cpp
// call_chain: SimLinearRecordRuntime::RunChain → FakeScriptedChainTransport
// test_doubles: FakeScriptedChainTransport（描述符/无效表/记录载荷受控）
// assertions: 边界=声明记录数；SEEK 无效跳过不发请求；非法描述符与静默中止 r0
// breakpoints: card/records/files/sim_linear_record_runtime.cpp#SimLinearRecordRuntime::RunChain
// coverage_boundary: 迟到回包与串号丢弃属 RIL 侧语义（SIM-011），此处只刻画链循环
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP25T02, ChainLoopSemantics)
{
    FakeScriptedChainTransport transport;
    // 30 bytes total, 10-byte records: the loop stops exactly at the declared boundary of three.
    const std::string descriptor = "0000001E000004000000000000010A";
    transport.Script(descriptor, "", 3);
    EXPECT_EQ("c0,b2,b2,b2:r3", SimLinearRecordRuntime::RunChain(0x6F3A, transport));
    // A SEEK-marked record is skipped without a request inside the boundary.
    transport.Script(descriptor, "02", 3);
    EXPECT_EQ("c0,b2,b2:r2", SimLinearRecordRuntime::RunChain(0x6F3A, transport));
    // A malformed descriptor aborts the chain with no reads.
    transport.Script("FFFFFF0000000000000000000000000000", "", 3);
    EXPECT_EQ("c0:r0", SimLinearRecordRuntime::RunChain(0x6F3A, transport));
    // A silent transport aborts the chain with no reads.
    transport.Script("", "", 0);
    EXPECT_EQ("c0:r0", SimLinearRecordRuntime::RunChain(0x6F3A, transport));
}
} // namespace OHOS::Telephony::MultiSim::Test
