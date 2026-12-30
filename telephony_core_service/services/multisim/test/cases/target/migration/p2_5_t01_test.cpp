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
 * Target-side counterpart of the P2.5-T01 Legacy characterization (RealTransparentIo). The path
 * rows replay each card family's build-time load set through SimEfPathRouter and must produce the
 * same measured placement as the Legacy controllers; the IO rows run the transparent runner over
 * a scripted port and must reproduce the submit-value return, the bounded wait and the persistent
 * response cache of the Legacy GetSimIO entry.
 */
#include <chrono>
#include <functional>
#include <string>
#include <vector>

#include "../../shared/files_scenario.h"
#include "card/records/files/sim_ef_path_router.h"
#include "card/records/files/sim_transparent_io_runner.h"

namespace OHOS::Telephony::MultiSim::Test {

namespace {
using OHOS::Telephony::MultiSim::SimEfCardFamily;
using OHOS::Telephony::MultiSim::SimEfIoRequest;
using OHOS::Telephony::MultiSim::SimEfIoResponse;
using OHOS::Telephony::MultiSim::SimEfPathRouter;
using OHOS::Telephony::MultiSim::SimTransparentIoPort;
using OHOS::Telephony::MultiSim::SimTransparentIoRunner;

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

constexpr std::chrono::milliseconds IO_BUDGET {3500};

/**
 * @brief Scripted port that either fires the stored reply at once or never answers.
 */
class FakeScriptedIoPort final : public SimTransparentIoPort {
public:
    /**
     * @brief Configures the next submission outcome.
     * @param[in] mode 1 = reply once with the held words, 2 = accept without any reply.
     */
    void Script(int mode, int sw1, int sw2, const std::string &payload)
    {
        simMode_ = mode;
        simSw1_ = sw1;
        simSw2_ = sw2;
        simPayload_ = payload;
    }

    /**
     * @brief Accepts the request and immediately delivers the scripted reply when one is armed.
     */
    int Submit(const SimEfIoRequest &request, const ReplyHandler &onReply) override
    {
        simLastFileId_ = request.simFileId_;
        simOnReply_.push_back(onReply);
        if (simMode_ == 1) {
            DeliverReply(simOnReply_.size() - 1);
        }
        return simSubmitResult_;
    }

    /**
     * @brief Lets the budget elapse in virtual time: a device that is silent now stays silent until it has elapsed.
     */
    void AwaitReply(std::chrono::milliseconds budget, const std::function<bool()> &replied) override
    {
        simBudgets_.push_back(budget);
        if (simWhileWaiting_) {
            simWhileWaiting_();
        }
        simRepliedInTime_.push_back(replied());
    }

    /** @brief Delivers the scripted words to one submission, counted from zero, at any later time. */
    void DeliverReply(std::size_t submission)
    {
        SimEfIoResponse response;
        response.simSw1_ = simSw1_;
        response.simSw2_ = simSw2_;
        response.simPayload_ = simPayload_;
        simOnReply_[submission](response);
    }

    /** @brief Sets what happens while the caller of the next submissions waits. */
    void WhileWaiting(const std::function<void()> &act)
    {
        simWhileWaiting_ = act;
    }

    /** @brief Sets the value that the next submissions report to the caller. */
    void SetSubmitResult(int result)
    {
        simSubmitResult_ = result;
    }

    /** @brief Returns the budget of every wait in order. */
    const std::vector<std::chrono::milliseconds> &Budgets() const
    {
        return simBudgets_;
    }

    /** @brief Returns for every wait whether the reply was there before the budget elapsed. */
    const std::vector<bool> &RepliedInTime() const
    {
        return simRepliedInTime_;
    }

    /** @brief Returns the file id of the last accepted request. */
    unsigned LastFileId() const
    {
        return simLastFileId_;
    }

private:
    int simMode_ = 1;
    int simSw1_ = 0;
    int simSw2_ = 0;
    std::string simPayload_;
    unsigned simLastFileId_ = 0;
    int simSubmitResult_ = 0;
    std::vector<ReplyHandler> simOnReply_;
    std::function<void()> simWhileWaiting_;
    std::vector<std::chrono::milliseconds> simBudgets_;
    std::vector<bool> simRepliedInTime_;
};
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: MigrationP25T01.EfPathsFollowLegacyCardTypeTables
// business: 卡型路径表逐行对照 / Card Family Path Table
// preconditions: 每家族独立运行时实例，无跨家族状态
// level: component_integration
// entry_type: direct_component
// production_entry: SimEfPathRouter::BuildLoadSet
// production_source: card/records/files/sim_ef_path_router.cpp
// call_chain: SimEfPathRouter::BuildLoadSet → 行比对
// test_doubles: 无（纯查表运行时）
// assertions: trace.Check(family-sim|family-usim|family-isim|family-ruim) == Legacy 冻结路径表行
// breakpoints: card/records/files/sim_ef_path_router.cpp#SimEfPathRouter::BuildLoadSet
// coverage_boundary: CSIM 与双模家族、IST/PCSCF 等 ISIM 专属初始装载、逐 EF 全量对照
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP25T01, EfPathsFollowLegacyCardTypeTables)
{
    std::vector<std::pair<unsigned, std::string>> loadSet;
    const auto act = [&loadSet](const SimGuard::EfPathFamily &family) {
        loadSet = SimEfPathRouter::BuildLoadSet(FamilyOf(family.simName_));
    };
    const auto readPath = [&loadPath = loadSet](unsigned file) {
        for (const auto &entry : loadPath) {
            if (entry.first == file) {
                return entry.second;
            }
        }
        return std::string();
    };
    SimGuard::ExerciseEfPaths(SimGuard::BehaviorSide::Target, act, readPath);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP25T01.TransparentIoStateWords
// business: 透明 IO 状态字与缓存语义 / Transparent IO Words and Cache
// preconditions: 脚本化端口按行受控回包
// level: component_integration
// entry_type: direct_component
// production_entry: SimTransparentIoRunner::SubmitIo
// production_source: card/records/files/sim_transparent_io_runner.cpp
// call_chain: SimTransparentIoRunner::SubmitIo → FakeScriptedIoPort::Submit → FakeScriptedIoPort::AwaitReply
// test_doubles: ScriptedIoPort（即时回包或不应答）
// assertions: trace.Check(io-ok|io-timeout-stale|io-ok-again) == Legacy 冻结行
// breakpoints: card/records/files/sim_transparent_io_runner.cpp#SimTransparentIoRunner::SubmitIo
// coverage_boundary: 载荷十六进制解析与过短 ERR_FAIL（Legacy 构造层入口，SIM-011 覆盖边界）
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP25T01, TransparentIoStateWords)
{
    SimTransparentIoRunner runner;
    FakeScriptedIoPort port;
    SimEfIoRequest request;
    request.simFileId_ = 0x2FE2;
    request.simPath_ = "3F00";
    int lastRet = 0;
    const auto act = [&](const SimGuard::SimIoCase &ioCase) {
        port.Script(ioCase.simMode_, ioCase.simSw1_, ioCase.simSw2_, ioCase.simPayload_);
        SimEfIoResponse response;
        lastRet = runner.SubmitIo(request, port, std::chrono::milliseconds(3500), response);
        // The caller gets the same words that the cache keeps, also when its request stays unanswered.
        const SimEfIoResponse cached = runner.LastResponse();
        EXPECT_EQ(cached.simPayload_, response.simPayload_);
        EXPECT_EQ(cached.simSw1_, response.simSw1_);
        EXPECT_EQ(cached.simSw2_, response.simSw2_);
    };
    const auto read = [&runner, &lastRet]() {
        const SimEfIoResponse &last = runner.LastResponse();
        return "ret=" + std::to_string(lastRet) + " sw1=" + std::to_string(last.simSw1_) +
            " sw2=" + std::to_string(last.simSw2_) + " resp=" + last.simPayload_;
    };
    SimGuard::ExerciseSimIo(SimGuard::BehaviorSide::Target, act, read);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP25T01.WaitBelongsToTheHostAndLateReplyOverwritesTheCache
// business: 透明 IO 等待归宿主、晚回只写缓存 / Transparent IO Wait and Late Reply
// preconditions: 同一运行器先后提交两次，第一次有应答，第二次在预算耗尽后才应答
// level: component_integration
// entry_type: direct_component
// production_entry: SimTransparentIoRunner::SubmitIo
// production_source: card/records/files/sim_transparent_io_runner.cpp
// call_chain: SimTransparentIoRunner::SubmitIo → FakeScriptedIoPort::Submit → FakeScriptedIoPort::AwaitReply
// test_doubles: FakeScriptedIoPort（虚拟时间等待，可在等待期间或返回后向任一次提交补发应答）
// assertions: 每次提交只等待一次且预算原样传入；超时返回提交值和旧缓存；最后一次提交的晚回覆盖缓存
// breakpoints: card/records/files/sim_transparent_io_runner.cpp#SimTransparentIoRunner::SubmitIo
// coverage_boundary: 真实 RIL 端口的时钟与线程由产品接入验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP25T01, WaitBelongsToTheHostAndLateReplyOverwritesTheCache)
{
    SimTransparentIoRunner runner;
    FakeScriptedIoPort port;
    SimEfIoResponse response;
    port.Script(1, 0x90, 0x00, "first");
    port.SetSubmitResult(7);
    EXPECT_EQ(7, runner.SubmitIo(SimEfIoRequest {}, port, IO_BUDGET, response));
    EXPECT_EQ("first", response.simPayload_);

    port.Script(2, 0x91, 0x10, "late");
    port.SetSubmitResult(9);
    EXPECT_EQ(9, runner.SubmitIo(SimEfIoRequest {}, port, IO_BUDGET, response));
    EXPECT_EQ((std::vector<bool> {true, false}), port.RepliedInTime());
    EXPECT_EQ((std::vector<std::chrono::milliseconds> {IO_BUDGET, IO_BUDGET}), port.Budgets());
    EXPECT_EQ("first", response.simPayload_);
    EXPECT_EQ(0x90, response.simSw1_);

    port.DeliverReply(1);
    EXPECT_EQ("late", runner.LastResponse().simPayload_);
    EXPECT_EQ(0x91, runner.LastResponse().simSw1_);
    EXPECT_EQ(0x10, runner.LastResponse().simSw2_);
    EXPECT_EQ("first", response.simPayload_);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP25T01.LateReplyOfAnEarlierSubmissionStaysOutOfALaterOne
// business: 透明 IO 晚回只结清原请求 / Transparent IO Reply Ownership
// preconditions: 第一次提交超时，其应答在后一次等待期间或后一次完成之后才到达
// level: component_integration
// entry_type: direct_component
// production_entry: SimTransparentIoRunner::SubmitIo
// production_source: card/records/files/sim_transparent_io_runner.cpp
// call_chain: SimTransparentIoRunner::SubmitIo → FakeScriptedIoPort::Submit → FakeScriptedIoPort::AwaitReply
// test_doubles: FakeScriptedIoPort（虚拟时间等待，可在等待期间或返回后向任一次提交补发应答）
// assertions: 旧应答不结束后一次等待、不写入缓存；后一次由自己的应答结束；完成后到达的旧应答不覆盖新结果
// breakpoints: card/records/files/sim_transparent_io_runner.cpp#SimTransparentIoRunner::SubmitIo
// coverage_boundary: 真实 RIL 端口的时钟与线程由产品接入验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP25T01, LateReplyOfAnEarlierSubmissionStaysOutOfALaterOne)
{
    SimTransparentIoRunner runner;
    FakeScriptedIoPort port;
    SimEfIoResponse response;
    port.Script(2, 0, 0, "");
    runner.SubmitIo(SimEfIoRequest {}, port, IO_BUDGET, response);

    // The first reply arrives while the second caller waits.
    port.Script(2, 0x91, 0x01, "answer-of-1");
    port.WhileWaiting([&port]() { port.DeliverReply(0); });
    runner.SubmitIo(SimEfIoRequest {}, port, IO_BUDGET, response);
    EXPECT_EQ((std::vector<bool> {false, false}), port.RepliedInTime());
    EXPECT_EQ("", response.simPayload_);
    EXPECT_EQ("", runner.LastResponse().simPayload_);

    // The third caller gets its own reply, and an old one that comes afterwards does not replace it.
    port.WhileWaiting([&port]() {
        port.DeliverReply(1);
        port.Script(2, 0x90, 0x00, "answer-of-3");
        port.DeliverReply(2);
    });
    runner.SubmitIo(SimEfIoRequest {}, port, IO_BUDGET, response);
    EXPECT_EQ((std::vector<bool> {false, false, true}), port.RepliedInTime());
    EXPECT_EQ("answer-of-3", response.simPayload_);
    port.Script(2, 0x91, 0x02, "answer-of-2");
    port.DeliverReply(1);
    EXPECT_EQ("answer-of-3", runner.LastResponse().simPayload_);
    EXPECT_EQ(0x90, runner.LastResponse().simSw1_);
}

// SIM_TEST_FLOW_BEGIN
// id: MigrationP25T01.OverlappingCallersEachGetTheirOwnReply
// business: 透明 IO 重叠提交各取自己的应答 / Transparent IO Overlapping Callers
// preconditions: A 等待期间 B 经另一端口提交，Legacy 在等待时释放锁，允许这种重叠
// level: component_integration
// entry_type: direct_component
// production_entry: SimTransparentIoRunner::SubmitIo
// production_source: card/records/files/sim_transparent_io_runner.cpp
// call_chain: SimTransparentIoRunner::SubmitIo → FakeScriptedIoPort::Submit → FakeScriptedIoPort::AwaitReply
// test_doubles: FakeScriptedIoPort（虚拟时间等待，可在等待期间或返回后向任一次提交补发应答）
// assertions: A 的应答在 B 提交之后到达时结束 A 的等待并只交给 A；只有 B 的应答到达时 A 继续等待，超时后得到提交时的缓存
// breakpoints: card/records/files/sim_transparent_io_runner.cpp#SimTransparentIoRunner::SubmitIo
// coverage_boundary: 真实 RIL 端口的时钟与线程由产品接入验证
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP25T01, OverlappingCallersEachGetTheirOwnReply)
{
    SimTransparentIoRunner runner;
    FakeScriptedIoPort portA;
    FakeScriptedIoPort portB;
    SimEfIoResponse responseA;
    SimEfIoResponse responseB;
    portA.Script(1, 0x90, 0x00, "before");
    runner.SubmitIo(SimEfIoRequest {}, portA, IO_BUDGET, responseA);

    // B stays unanswered, then the reply of A arrives although B is the later submission.
    portA.Script(2, 0x91, 0x0A, "answer-of-a");
    portB.Script(2, 0, 0, "");
    portA.WhileWaiting([&]() {
        runner.SubmitIo(SimEfIoRequest {}, portB, IO_BUDGET, responseB);
        portA.DeliverReply(1);
    });
    runner.SubmitIo(SimEfIoRequest {}, portA, IO_BUDGET, responseA);
    EXPECT_EQ((std::vector<bool> {true, true}), portA.RepliedInTime());
    EXPECT_EQ("answer-of-a", responseA.simPayload_);
    EXPECT_EQ(0x0A, responseA.simSw2_);
    EXPECT_EQ((std::vector<bool> {false}), portB.RepliedInTime());
    EXPECT_EQ("before", responseB.simPayload_);
    EXPECT_EQ("before", runner.LastResponse().simPayload_);

    // Only B is answered: A keeps waiting and must not take that reply for its own.
    portB.Script(1, 0x92, 0x0B, "answer-of-b");
    portA.WhileWaiting([&]() { runner.SubmitIo(SimEfIoRequest {}, portB, IO_BUDGET, responseB); });
    runner.SubmitIo(SimEfIoRequest {}, portA, IO_BUDGET, responseA);
    EXPECT_EQ((std::vector<bool> {true, true, false}), portA.RepliedInTime());
    EXPECT_EQ("before", responseA.simPayload_);
    EXPECT_EQ("answer-of-b", responseB.simPayload_);
    EXPECT_EQ("answer-of-b", runner.LastResponse().simPayload_);
}
} // namespace OHOS::Telephony::MultiSim::Test
