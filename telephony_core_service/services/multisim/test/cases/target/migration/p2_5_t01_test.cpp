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
#include <string>

#include "../../shared/files_scenario.h"
#include "card/records/files/sim_ef_path_router.h"
#include "card/records/files/sim_transparent_io_runner.h"

namespace OHOS::Telephony::MultiSim::Test {

namespace {
using OHOS::Telephony::MultiSim::SimEfCardFamily;
using OHOS::Telephony::MultiSim::SimEfIoRequest;
using OHOS::Telephony::MultiSim::SimEfIoResponse;
using OHOS::Telephony::MultiSim::SimEfIoPort;
using OHOS::Telephony::MultiSim::SimEfPathRouter;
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

/**
 * @brief Scripted port that either fires the stored reply at once or never answers.
 */
class FakeScriptedIoPort final : public SimEfIoPort {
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
        if (simMode_ == 1) {
            SimEfIoResponse response;
            response.simSw1_ = simSw1_;
            response.simSw2_ = simSw2_;
            response.simPayload_ = simPayload_;
            onReply(response);
        }
        return 0;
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
// call_chain: SimGuard::ExerciseEfPaths → SimEfPathRouter::BuildLoadSet → 行比对
// test_doubles: 无（纯查表运行时）
// assertions: trace.Check(family-sim|family-usim|family-isim|family-ruim) == Legacy 冻结路径表行
// breakpoints: card/records/files/sim_ef_path_router.cpp#SimEfPathRouter::BuildLoadSet
// coverage_boundary: CSIM 与双模家族、IST/PCSCF 等 ISIM 专属初始装载、逐 EF 全量对照
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
/** @brief Replays the measured per-family placement table through the router. */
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
// call_chain: SimGuard::ExerciseSimIo → SimTransparentIoRunner::SubmitIo → ScriptedIoPort::Submit
// test_doubles: ScriptedIoPort（即时回包或不应答）
// assertions: trace.Check(io-ok|io-timeout-stale|io-ok-again) == Legacy 冻结行
// breakpoints: card/records/files/sim_transparent_io_runner.cpp#SimTransparentIoRunner::SubmitIo
// coverage_boundary: 载荷十六进制解析与过短 ERR_FAIL（Legacy 构造层入口，SIM-011 覆盖边界）
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
/** @brief Replays the measured transparent IO contract through the runner and a scripted port. */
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
        lastRet = runner.SubmitIo(request, port, std::chrono::milliseconds(3500));
    };
    const auto read = [&runner, &lastRet]() {
        const SimEfIoResponse &last = runner.LastResponse();
        return "ret=" + std::to_string(lastRet) + " sw1=" + std::to_string(last.simSw1_) +
            " sw2=" + std::to_string(last.simSw2_) + " resp=" + last.simPayload_;
    };
    SimGuard::ExerciseSimIo(SimGuard::BehaviorSide::Target, act, read);
}
} // namespace OHOS::Telephony::MultiSim::Test
