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
/** @file Exercises the production SIM service through the linked shared-library factory and injected host ports. */

#include <dlfcn.h>

#include <chrono>
#include <filesystem>
#include <future>
#include <memory>
#include <set>
#include <utility>

#include "../blackbox_learning/two_card_discovery_test_ports.h"
#include "infrastructure/assembly/exports/sim_service_module.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
using namespace std::chrono_literals;

/** @brief Owns an isolated host graph and supplies the same platform model as the source-level scenario. */
class SimServiceSharedTestFixture : public testing::Test {
protected:
    /**
     * @brief Builds the dependency bundle for one factory attempt.
     * @return Shared owners for the external card, account, Radio, scheduling and output ports.
     */
    SimCoreModulePorts MakePorts()
    {
        SimCoreModulePorts ports;
        ports.simPrimaryResources_ = {{"primary-shared"}};
        ports.simAccountStore_ = simAccount_;
        ports.simOutput_ = simOutput_;
        ports.simCompletion_ = simCompletion_;
        ports.simRadio_ = simRadio_;
        ports.simScheduler_ = simScheduler_;
        ports.simOwnerDispatch_ = simScheduler_;
        ports.simInitialEvidence_ = MakeTwoCardTestInitialEvidence;
        ports.simPrimaryHost_ = simHost_;
        ports.simPrimaryWait_ = simWait_;
        ports.simEfIo_ = simEf_;
        return ports;
    }

    /**
     * @brief Creates an unseeded SIM instance through the linked factory.
     * @param[in] ports External service ports for this attempt.
     * @return A complete module or the factory's precise failed stage.
     */
    SimServiceModuleCreationResult Create(SimCoreModulePorts ports)
    {
        return CreateSimServiceModule(std::move(ports), {simParameters_, simProvider_},
            {MakeTwoCardTestSlots(), {2, 2, 2, 2, 2}, {}});
    }

    /** @brief Seals any published module after the test's completion threads have been joined. */
    void TearDown() override
    {
        if (simModule_) {
            EXPECT_TRUE(simModule_->StopAcceptingAndDrain());
        }
    }

    /** @brief Verifies successful publication of the private shared handle. */
    void OpenModule()
    {
        auto created = Create(MakePorts());
        ASSERT_TRUE(std::holds_alternative<SimServiceModuleHandle>(created));
        simModule_ = std::get<SimServiceModuleHandle>(std::move(created));
        ASSERT_NE(simModule_, nullptr);
    }

    /**
     * @brief Opens a USIM session and checks the original paired EF handoffs.
     * @param[in] card Slot and synthetic raw/decoded card identity.
     */
    void Discover(const BlackBoxCardTestRecord &card)
    {
        const auto session = simModule_->ObserveCardApplication({card.simSlot_, "USIM"}, 1);
        ASSERT_TRUE(session);
        EXPECT_FALSE(simModule_->FindBinding(card.simSlot_));
        const auto count = simEf_->simCommands_.size();
        const auto request = simModule_->LoadIccid(*session);
        ASSERT_TRUE(request);
        ASSERT_EQ(simEf_->simCommands_.size(), count + 1);
        const auto metadata = simEf_->simCommands_.back();
        EXPECT_EQ(metadata.simTicket_.simSession_, *session);
        EXPECT_EQ(metadata.simTicket_.simStep_.simRequest_, *request);
        EXPECT_EQ(metadata.simCommand_.simFileId_, 0x2fe2);
        EXPECT_EQ(metadata.simCommand_.simCode_, SimEfIoCommand::Code::GetResponse);
        EXPECT_EQ(metadata.simCommand_.simRequestedBytes_, 15);
        ASSERT_TRUE(CompleteEf(metadata.simTicket_, ICCID_METADATA));
        EXPECT_FALSE(simModule_->FindBinding(card.simSlot_));

        ASSERT_EQ(simEf_->simCommands_.size(), count + 2);
        const auto binary = simEf_->simCommands_.back();
        EXPECT_EQ(binary.simTicket_.simStep_.simRequest_, *request);
        EXPECT_NE(binary.simTicket_.simFence_, metadata.simTicket_.simFence_);
        EXPECT_EQ(binary.simCommand_.simCode_, SimEfIoCommand::Code::ReadBinary);
        EXPECT_EQ(binary.simCommand_.simRequestedBytes_, 10);
        ASSERT_TRUE(CompleteEf(binary.simTicket_, card.simBytes_));

        const auto binding = simModule_->FindBinding(card.simSlot_);
        ASSERT_TRUE(binding);
        EXPECT_EQ(binding->simSubscription_, card.simSubscription_);
        ASSERT_FALSE(simAccount_->simMatches_.empty());
        EXPECT_EQ(simAccount_->simMatches_.back(), card.simFull_);
    }

    /**
     * @brief Delivers device-end evidence for a previously captured EF step.
     * @param[in] ticket Original transport identity.
     * @param[in] payload Synthetic EF response data.
     * @return Whether the library accepted this completion.
     */
    bool CompleteEf(const SimCardCommandTicket &ticket, const char *payload)
    {
        EXPECT_EQ(simEf_->simPending_, 1u);
        --simEf_->simPending_;
        return simModule_->AcceptIccidIoEvidence(
            {ticket, SimEffectKnowledge::ConfirmedApplied, true, true, true, false, payload});
    }

    /**
     * @brief Builds completion evidence from the original captured radio handoff.
     * @pre The wait port has published the caller's preceding submission to this thread.
     * @return The original request, binding, protocol session and serial with positive device-end evidence.
     */
    SimRadioDeviceResult MakePrimaryResult()
    {
        const auto [request, token] = simRadio_->simRequests_.front();
        EXPECT_EQ(request.simTarget_, CARD_B.simSlot_);
        EXPECT_EQ(request.simMode_, SimPrimarySwitchMode::WithoutModemRestart);
        EXPECT_TRUE(request.simMember_);
        return {token, {request.simStep_, request.simTarget_, request.simExpectedBinding_,
            request.simProtocolSession_, request.simPhase_, false, SimEffectKnowledge::ConfirmedApplied,
            TELEPHONY_ERR_SUCCESS}, true, true, false, static_cast<int32_t>(token)};
    }

    /** @brief Runs the initialized two-slot discovery process through the SO. */
    void DiscoverBothCards()
    {
        ASSERT_NO_FATAL_FAILURE(OpenModule());
        ASSERT_NO_FATAL_FAILURE(Discover(CARD_A));
        ASSERT_NO_FATAL_FAILURE(Discover(CARD_B));
        EXPECT_EQ(simAccount_->simWrites_.size(), 2u);
        EXPECT_EQ(simEf_->simPending_, 0u);
    }

    std::shared_ptr<FakeBlackBoxAccountStore> simAccount_ = std::make_shared<FakeBlackBoxAccountStore>();
    std::shared_ptr<FakeBlackBoxParameterPort> simParameters_ = std::make_shared<FakeBlackBoxParameterPort>();
    std::shared_ptr<FakeBlackBoxRoleProviderPort> simProvider_ = std::make_shared<FakeBlackBoxRoleProviderPort>();
    std::shared_ptr<FakeBlackBoxEfIoPort> simEf_ = std::make_shared<FakeBlackBoxEfIoPort>();
    std::shared_ptr<FakeBlackBoxRadioPlatformPort> simRadio_ = std::make_shared<FakeBlackBoxRadioPlatformPort>();
    std::shared_ptr<FakeBlackBoxLegacyHostPort> simHost_ = std::make_shared<FakeBlackBoxLegacyHostPort>();
    std::shared_ptr<FakeBlackBoxWaitPort> simWait_ = std::make_shared<FakeBlackBoxWaitPort>();
    std::shared_ptr<RecordingBlackBoxOutputPort> simOutput_ = std::make_shared<RecordingBlackBoxOutputPort>();
    std::shared_ptr<RecordingBlackBoxCompletionPort> simCompletion_ =
        std::make_shared<RecordingBlackBoxCompletionPort>();
    std::shared_ptr<FakeBlackBoxScheduler> simScheduler_ = std::make_shared<FakeBlackBoxScheduler>();
    SimServiceModuleHandle simModule_;
};

// SIM_TEST_FLOW_BEGIN
// id: SimServiceSharedTestFixture.FactoryIdentityAndPartiallyInitializedRelease
// business: 真实共享库工厂与半初始化释放
// preconditions: 独立 Host SO 与宿主替身，双槽空启动
// level: object_graph_integration
// entry_type: host_factory
// production_entry: CreateSimServiceModule
// production_source: infrastructure/assembly/sim_service_module.cpp
// call_chain: CreateSimServiceModule → CreateCoreSimModule
// test_doubles: 双 USIM Scenario 的 EF、Radio、参数、Provider、账户 Store、Wait、通知和调度端口
// assertions: 装载身份、无效 Catalog、缺失端口、部分创建回滚和端口释放
// breakpoints: infrastructure/assembly/sim_service_module.cpp#CreateSimServiceModule | infrastructure/assembly/sim_module_factory.cpp#CreateCoreSimModule
// coverage_boundary: Host ELF 中的真实 Target 图和模拟外部端口，原生 HDI、DataShare 与产品 CFI 单独验收
// binary_target: sim_test_target_shared_host
// SIM_TEST_FLOW_END
TEST_F(SimServiceSharedTestFixture, FactoryIdentityAndPartiallyInitializedRelease)
{
    Dl_info loaded {};
    ASSERT_NE(dladdr(reinterpret_cast<const void *>(&CreateSimServiceModule), &loaded), 0);
    const auto elf = std::filesystem::canonical("/proc/self/exe").parent_path() / "libtel_sim_service_host.so";
    EXPECT_TRUE(std::filesystem::equivalent(elf, loaded.dli_fname));

    auto missing = MakePorts();
    missing.simRadio_.reset();
    auto creation = Create(std::move(missing));
    ASSERT_TRUE(std::holds_alternative<SimModuleInitFailure>(creation));
    EXPECT_EQ(std::get<SimModuleInitFailure>(creation).simStage_, SimModuleInitFailure::Stage::BindHostPorts);

    // Empty startup facts are invalid before platform or graph initialization.
    creation = CreateSimServiceModule(MakePorts(), {simParameters_, simProvider_}, {{}, {}, {}});
    ASSERT_TRUE(std::holds_alternative<SimModuleInitFailure>(creation));
    EXPECT_EQ(std::get<SimModuleInitFailure>(creation).simStage_, SimModuleInitFailure::Stage::ValidateCatalog);

    auto partial = MakePorts();
    auto account = std::make_shared<FakeBlackBoxAccountStore>();
    const std::weak_ptr<SimAccountStore> borrowed = account;
    partial.simAccountStore_ = std::move(account);
    partial.simInitialEvidence_ = [](const SimResourceKey &, SimRuntimeEpoch)
        -> std::optional<SimInitialRecoveryEvidence> { return std::nullopt; };
    creation = Create(std::move(partial));
    ASSERT_TRUE(std::holds_alternative<SimModuleInitFailure>(creation));
    EXPECT_EQ(std::get<SimModuleInitFailure>(creation).simStage_, SimModuleInitFailure::Stage::InitializeResources);
    EXPECT_TRUE(borrowed.expired());
    ASSERT_NO_FATAL_FAILURE(OpenModule());
    EXPECT_TRUE(simModule_->StopAcceptingAndDrain());
}

// SIM_TEST_FLOW_BEGIN
// id: SimServiceSharedTestFixture.TwoCardDiscoveryAndRoleAssignment
// business: 双 USIM EF 发现及角色分配
// preconditions: 独立 Host SO 与宿主替身，双槽空启动
// level: object_graph_integration
// entry_type: host_factory
// production_entry: CreateSimServiceModule
// production_source: infrastructure/assembly/sim_service_module.cpp
// call_chain: CreateSimServiceModule → CreateCoreSimModule ⇢ SimModule::ObserveCardApplication ⇢ SimModule::SetPrimarySlotId → SimAssignmentService::StartPrimarySwitch
// test_doubles: 双 USIM Scenario 的 EF、Radio、参数、Provider、账户 Store、Wait、通知和调度端口
// assertions: 验证原 EF 票、Binding、Primary/Data/Voice/SMS、回执和通知顺序
// breakpoints: infrastructure/assembly/sim_service_module.cpp#CreateSimServiceModule | infrastructure/assembly/sim_module_factory.cpp#CreateCoreSimModule | infrastructure/assembly/sim_module_factory.cpp#SimModule::SetPrimarySlotId
// coverage_boundary: Host ELF 中的真实 Target 图和模拟外部端口，原生 HDI、DataShare 与产品 CFI 单独验收
// binary_target: sim_test_target_shared_host
// SIM_TEST_FLOW_END
TEST_F(SimServiceSharedTestFixture, TwoCardDiscoveryAndRoleAssignment)
{
    simAccount_->simTestImsPreference_ = 1;
    ASSERT_NO_FATAL_FAILURE(DiscoverBothCards());
    int32_t preference = -1;
    EXPECT_EQ(simModule_->QueryImsSwitch(1, preference), TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(preference, 1);
    EXPECT_EQ(simAccount_->simImsQueries_, std::vector<std::string> {CARD_B.simFull_});

    // Hold the original caller until the test supplies its device completion.
    auto calling = std::async(std::launch::async, [module = simModule_] {
        return module->SetPrimarySlotId(CARD_B.simSlot_.simLegacySlotId_, CALLER);
    });
    const auto waiter = simWait_->AwaitEntry();
    ASSERT_TRUE(waiter);
    ASSERT_EQ(simRadio_->simRequests_.size(), 1u);
    EXPECT_EQ(calling.wait_for(0s), std::future_status::timeout);
    EXPECT_TRUE(simOutput_->simEvents_.empty());
    const auto reply = MakePrimaryResult();
    ASSERT_TRUE(simModule_->AcceptRadioDeviceResult(reply));
    --simRadio_->simPending_;
    ASSERT_EQ(calling.get(), TELEPHONY_ERR_SUCCESS);
    EXPECT_FALSE(simModule_->AcceptRadioDeviceResult(reply));
    ASSERT_EQ(simWait_->simWakes_.size(), 1u);
    EXPECT_EQ(simWait_->simWakes_.front().simValue_, waiter->simValue_);
    EXPECT_EQ(simWait_->simWakes_.front().simOrigin_, waiter->simOrigin_);
    ASSERT_EQ(simRadio_->simSenseEnds_.size(), 1u);

    EXPECT_EQ(simModule_->SetDefaultCellularDataSlotId(0, CALLER), TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(simModule_->SetDefaultVoiceSlotId(1, CALLER), TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(simModule_->SetDefaultSmsSlotId(0, CALLER), TELEPHONY_ERR_SUCCESS);
    const auto view = simModule_->ReadAssignment();
    EXPECT_EQ(view.simLastPrimary_, CARD_B.simSlot_);
    EXPECT_EQ(view.simLastData_, CARD_A.simSlot_);
    EXPECT_EQ(view.simDefaultData_, CARD_A.simSubscription_);
    EXPECT_EQ(view.simDefaultVoice_, CARD_B.simSubscription_);
    EXPECT_EQ(view.simDefaultSms_, CARD_A.simSubscription_);

    const auto &updates = simProvider_->simUpdates_;
    ASSERT_EQ(updates.size(), 2u);
    EXPECT_EQ(updates[0].simOperation_.simSubscription_, CARD_B.simSubscription_);
    EXPECT_EQ(updates[1].simOperation_.simSubscription_, CARD_A.simSubscription_);
    const auto &events = simOutput_->simEvents_;
    ASSERT_EQ(events.size(), 5u);
    EXPECT_EQ(events[0].simKind_, "primary");
    EXPECT_EQ(events[0].simSubscription_, CARD_B.simSubscription_);
    EXPECT_EQ(events[1].simKind_, "data");
    EXPECT_EQ(events[1].simSlot_, CARD_B.simSlot_);
    EXPECT_EQ(events[2].simKind_, "data");
    EXPECT_EQ(events[2].simSlot_, CARD_A.simSlot_);
    EXPECT_EQ(events[3].simKind_, "voice");
    EXPECT_EQ(events[3].simSubscription_, CARD_B.simSubscription_);
    EXPECT_EQ(events[4].simKind_, "sms");
    EXPECT_EQ(events[4].simSubscription_, CARD_A.simSubscription_);
    EXPECT_EQ(simHost_->simAccountChanges_, 4u);
    EXPECT_TRUE(simCompletion_->simResults_.empty());
    EXPECT_TRUE(simModule_->StopAcceptingAndDrain());
}

// SIM_TEST_FLOW_BEGIN
// id: SimServiceSharedTestFixture.CompletesOriginalEfDuringDrainAndRejectsItInNextInstance
// business: 停止准入期间原 EF 收尾和跨实例隔离
// preconditions: 独立 Host SO 与宿主替身，双槽空启动
// level: object_graph_integration
// entry_type: host_factory
// production_entry: CreateSimServiceModule
// production_source: infrastructure/assembly/sim_service_module.cpp
// call_chain: CreateSimServiceModule → CreateCoreSimModule ⇢ SimModule::StopAcceptingAndDrain ⇢ SimModule::AcceptIccidIoEvidence
// test_doubles: 双 USIM Scenario 的 EF、Radio、参数、Provider、账户 Store、Wait、通知和调度端口
// assertions: 在途 EF 阻止排空、原完成可入、旧票不能产生新 Binding
// breakpoints: infrastructure/assembly/sim_service_module.cpp#CreateSimServiceModule | infrastructure/assembly/sim_module_factory.cpp#SimModule::StopAcceptingAndDrain
// coverage_boundary: Host ELF 中的真实 Target 图和模拟外部端口，原生 HDI、DataShare 与产品 CFI 单独验收
// binary_target: sim_test_target_shared_host
// SIM_TEST_FLOW_END
TEST_F(SimServiceSharedTestFixture, CompletesOriginalEfDuringDrainAndRejectsItInNextInstance)
{
    ASSERT_NO_FATAL_FAILURE(OpenModule());
    const auto session = simModule_->ObserveCardApplication({CARD_A.simSlot_, "USIM"}, 1);
    ASSERT_TRUE(session);
    ASSERT_TRUE(simModule_->LoadIccid(*session));
    ASSERT_EQ(simEf_->simCommands_.size(), 1u);
    ASSERT_TRUE(CompleteEf(simEf_->simCommands_.back().simTicket_, ICCID_METADATA));
    ASSERT_EQ(simEf_->simCommands_.size(), 2u);
    const auto ticket = simEf_->simCommands_.back().simTicket_;
    EXPECT_FALSE(simModule_->StopAcceptingAndDrain());
    EXPECT_FALSE(simModule_->ObserveCardApplication({CARD_B.simSlot_, "USIM"}, 1));
    EXPECT_TRUE(CompleteEf(ticket, CARD_A.simBytes_));
    ASSERT_TRUE(simModule_->StopAcceptingAndDrain());

    const std::weak_ptr<SimServiceModule> original = simModule_;
    simModule_.reset();
    EXPECT_TRUE(original.expired());
    ASSERT_NO_FATAL_FAILURE(OpenModule());
    const auto nextSession = simModule_->ObserveCardApplication({CARD_A.simSlot_, "USIM"}, 1);
    ASSERT_TRUE(nextSession);
    EXPECT_FALSE(*nextSession == *session);
    const auto writes = simAccount_->simWrites_.size();
    EXPECT_FALSE(simModule_->AcceptIccidIoEvidence(
        {ticket, SimEffectKnowledge::ConfirmedApplied, true, true, true, false, CARD_A.simBytes_}));
    EXPECT_FALSE(simModule_->FindBinding(CARD_A.simSlot_));
    EXPECT_EQ(simAccount_->simWrites_.size(), writes);
    EXPECT_TRUE(simModule_->StopAcceptingAndDrain());
}

// SIM_TEST_FLOW_BEGIN
// id: SimServiceSharedTestFixture.CallbackFrameRetainsModuleAndHostPortsThroughDrain
// business: 跨 SO 在途通知阻止排空并维持端口寿命
// preconditions: 独立 Host SO 与宿主替身，双槽空启动
// level: object_graph_integration
// entry_type: host_factory
// production_entry: CreateSimServiceModule
// production_source: infrastructure/assembly/sim_service_module.cpp
// call_chain: CreateSimServiceModule → CreateCoreSimModule ⇢ SimModule::SetPrimarySlotId ⇢ SimModule::AcceptRadioDeviceResult ⇢ SimModule::StopAcceptingAndDrain
// test_doubles: 双 USIM Scenario 的 EF、Radio、参数、Provider、账户 Store、Wait、通知和调度端口
// assertions: 通知在途时拒绝排空、匹配销毁释放后端控制块
// breakpoints: infrastructure/assembly/sim_service_module.cpp#CreateSimServiceModule | infrastructure/assembly/sim_module_factory.cpp#SimModule::StopAcceptingAndDrain
// coverage_boundary: Host ELF 中的真实 Target 图和模拟外部端口，原生 HDI、DataShare 与产品 CFI 单独验收
// binary_target: sim_test_target_shared_host
// SIM_TEST_FLOW_END
TEST_F(SimServiceSharedTestFixture, CallbackFrameRetainsModuleAndHostPortsThroughDrain)
{
    ASSERT_NO_FATAL_FAILURE(DiscoverBothCards());
    const std::weak_ptr<SimAssignmentParameterPort> parameters = simParameters_;
    const std::weak_ptr<SimAssignmentRoleProviderPort> provider = simProvider_;
    simParameters_.reset();
    simProvider_.reset();
    const std::weak_ptr<SimServiceModule> graph = simModule_;

    // The host pauses the real notification synchronously while the owning SO call frame is still active.
    std::promise<void> callbackEntered;
    std::promise<void> callbackRelease;
    auto entered = callbackEntered.get_future();
    auto release = callbackRelease.get_future().share();
    simOutput_->simOnPrimary_ = [&callbackEntered, release] {
        callbackEntered.set_value();
        EXPECT_EQ(release.wait_for(10s), std::future_status::ready);
    };
    auto calling = std::async(std::launch::async, [module = simModule_] {
        return module->SetPrimarySlotId(CARD_B.simSlot_.simLegacySlotId_, CALLER);
    });
    const auto waiter = simWait_->AwaitEntry();
    if (!waiter || simRadio_->simRequests_.size() != 1u) {
        callbackRelease.set_value();
        static_cast<void>(calling.get());
        simOutput_->simOnPrimary_ = {};
        FAIL() << "Expected the original Radio handoff";
    }
    auto completing = std::async(std::launch::async, [module = simModule_, reply = MakePrimaryResult()] {
        return module->AcceptRadioDeviceResult(reply);
    });
    EXPECT_EQ(entered.wait_for(5s), std::future_status::ready);
    EXPECT_FALSE(simModule_->StopAcceptingAndDrain());
    EXPECT_FALSE(graph.expired());
    EXPECT_FALSE(parameters.expired());
    EXPECT_FALSE(provider.expired());
    callbackRelease.set_value();
    EXPECT_TRUE(completing.get());
    EXPECT_EQ(calling.get(), TELEPHONY_ERR_SUCCESS);
    --simRadio_->simPending_;
    EXPECT_TRUE(simModule_->StopAcceptingAndDrain());
    simOutput_->simOnPrimary_ = {};
    simModule_.reset();
    EXPECT_TRUE(graph.expired());
    EXPECT_TRUE(parameters.expired());
    EXPECT_TRUE(provider.expired());
}
// SIM_TEST_FLOW_BEGIN
// id: SimServiceSharedTestFixture.ReconcilesOriginalDataWriteWhileStopped
// business: Stop 后按原写入身份结清未知参数效果
// preconditions: 双槽账户已绑定，宿主接纳 Data 参数后先返回未知效果
// level: object_graph_integration
// entry_type: host_factory
// production_entry: CreateSimServiceModule
// production_source: infrastructure/assembly/sim_service_module.cpp
// call_chain: CreateSimServiceModule → CreateCoreSimModule ⇢ SimModule::SetDefaultCellularDataSlotId ⇢ SimModule::ReconcileDataParameter
// test_doubles: FakeBlackBoxParameterPort 记录原 Data 参数操作的完成阶段
// assertions: 未知效果阻止排空，证据不足和重复回执不结清责任，原操作证据可在 Stop 后结清
// breakpoints: infrastructure/assembly/sim_service_module.cpp#CreateSimServiceModule | infrastructure/assembly/sim_module_factory.cpp#SimModule::ReconcileDataParameter
// coverage_boundary: Host SO 的跨 ELF 参数核对和业务排空，实际参数服务单独验收
// binary_target: sim_test_target_shared_host
// SIM_TEST_FLOW_END
TEST_F(SimServiceSharedTestFixture, ReconcilesOriginalDataWriteWhileStopped)
{
    ASSERT_NO_FATAL_FAILURE(DiscoverBothCards());
    simParameters_->simDeferDataWrite_ = true;
    simHost_->simExpectedError_ = SimLegacyPrimaryError::Failed;
    EXPECT_EQ(simModule_->SetDefaultCellularDataSlotId(1, CALLER), TELEPHONY_ERR_FAIL);
    ASSERT_TRUE(simParameters_->simPendingDataWrite_);
    EXPECT_FALSE(simModule_->ReadAssignment().simDefaultData_ == CARD_B.simSubscription_);
    const auto operation = *simParameters_->simPendingDataWrite_;
    EXPECT_FALSE(simModule_->StopAcceptingAndDrain());
    EXPECT_FALSE(simModule_->ReconcileDataParameter(operation));

    ASSERT_EQ(simParameters_->Write(DATA_KEY, "1").simParameterResult_, TELEPHONY_ERR_SUCCESS);
    simParameters_->simConfirmedDataWrite_ = true;
    EXPECT_TRUE(simModule_->ReconcileDataParameter(operation));
    EXPECT_FALSE(simModule_->ReadAssignment().simDefaultData_ == CARD_B.simSubscription_);
    EXPECT_TRUE(simOutput_->simEvents_.empty());
    EXPECT_FALSE(simModule_->ReconcileDataParameter(operation));
    EXPECT_TRUE(simModule_->StopAcceptingAndDrain());
}

/**
 * @brief Host caller and slot policy for a four-endpoint shared-library case.
 *
 * Accepts the synthetic system caller and the slots the host declared. It models
 * only the compatibility checks and records mapped errors; it decides no product
 * capability.
 */
class FakeFourEndpointLegacyHostPort final : public SimLegacyPrimaryHostPort {
public:
    /** @brief Recognizes the synthetic system caller. @see SimLegacyPrimaryHostPort::IsSystemCaller */
    bool IsSystemCaller(SimLegacyCallerRef caller) override { return caller.simToken_ == CALLER.simToken_; }
    /** @brief Grants mutation to the synthetic caller. @see SimLegacyPrimaryHostPort::CanSetTelephonyState */
    bool CanSetTelephonyState(SimLegacyCallerRef caller) override { return caller.simToken_ == CALLER.simToken_; }
    /** @brief Accepts the slots declared by the host. @see SimLegacyPrimaryHostPort::SupportsPrimarySlot */
    bool SupportsPrimarySlot(SimSlotId slot) override { return simSupportedSlots_.count(slot) != 0; }
    /** @brief Records a mapped compatibility error. @see SimLegacyPrimaryHostPort::PrimaryError */
    int32_t PrimaryError(SimLegacyPrimaryError error) const override
    {
        simErrors_.push_back(error);
        return TELEPHONY_ERR_FAIL;
    }
    /** @brief Counts account-change requests without broadcasting. */
    void NotifyOriginalAccountChanged() override { ++simAccountChanges_; }

    std::set<SimSlotId> simSupportedSlots_ {{0}, {1}, {2}, {3}};
    mutable std::vector<SimLegacyPrimaryError> simErrors_;
    size_t simAccountChanges_ {0};
};

inline constexpr BlackBoxCardTestRecord CARD_C {{2}, {42},
    "980000000000000000F2", "8900000000000000002F", "8900000000000000002"};
inline constexpr BlackBoxCardTestRecord CARD_D {{3}, {43},
    "980000000000000000F3", "8900000000000000003F", "8900000000000000003"};

/**
 * @brief Opens the shared-library module with four physical endpoints on two modem stacks.
 *
 * Reuses the two-card fixture's external ports and replaces only the host caller
 * policy. Teardown is inherited and seals the module.
 */
class FourEndpointServiceTestFixture : public SimServiceSharedTestFixture {
protected:
    /** @brief Creates the module through CreateSimServiceModule with four slots. */
    void OpenFourEndpointModule()
    {
        auto ports = MakePorts();
        ports.simPrimaryHost_ = simFourHost_;
        auto slots = MakeTwoCardTestSlots();
        slots.push_back(
            {{2}, SimEndpointKind::Physical, 1, SimRadioDomainId {"m1"}, SimVisibilityClass::Ordinary, false});
        slots.push_back(
            {{3}, SimEndpointKind::Physical, 0, SimRadioDomainId {"m0"}, SimVisibilityClass::Ordinary, false});
        auto created = CreateSimServiceModule(std::move(ports), {simParameters_, simProvider_},
            {std::move(slots), {4, 4, 4, 4, 2}, {}});
        ASSERT_TRUE(std::holds_alternative<SimServiceModuleHandle>(created));
        simModule_ = std::get<SimServiceModuleHandle>(std::move(created));
        ASSERT_NE(simModule_, nullptr);
    }

    std::shared_ptr<FakeFourEndpointLegacyHostPort> simFourHost_ = std::make_shared<FakeFourEndpointLegacyHostPort>();
};

// SIM_TEST_FLOW_BEGIN
// id: FourEndpointServiceTestFixture.FourCardsDiscoverAndTakeRolesThroughSharedLibrary
// business: 多卡演进 / 真实共享库中四卡发现、Primary 与默认角色
// preconditions: 独立 Host SO，四个物理端点共享两个 Modem 成员，四张卡依次发现
// level: object_graph_integration
// entry_type: host_factory
// production_entry: CreateSimServiceModule
// production_source: infrastructure/assembly/sim_service_module.cpp
// call_chain: CreateSimServiceModule → CreateCoreSimModule ⇢ 后续输入/回执：SimModule::SetPrimarySlotId → SimModule::AcceptRadioDeviceResult → SimModule::SetDefaultVoiceSlotId
// test_doubles: 双 USIM Scenario 的 EF、Radio、参数、Provider、账户 Store、Wait、通知和调度端口；FakeFourEndpointLegacyHostPort → SimLegacyPrimaryHostPort
// assertions: EXPECT_EQ(request.simMember_->simNativeMember_, 200u) | EXPECT_EQ(request.simTarget_, request.simMember_->simRoute_) | EXPECT_EQ(view.simDefaultVoice_, CARD_D.simSubscription_)
// breakpoints: infrastructure/assembly/sim_service_module.cpp#CreateSimServiceModule | infrastructure/assembly/sim_module_factory.cpp#CreateCoreSimModule | role_assignment/assignment_service.cpp#SimAssignmentService::FindEffectiveCallMessageBindings
// coverage_boundary: Host ELF 中的真实 Target 图和模拟外部端口；原生 HDI、真实 Modem 与产品四卡能力单独验收
// binary_target: sim_test_target_shared_host
// SIM_TEST_FLOW_END
TEST_F(FourEndpointServiceTestFixture, FourCardsDiscoverAndTakeRolesThroughSharedLibrary)
{
    ASSERT_NO_FATAL_FAILURE(OpenFourEndpointModule());
    for (const auto &card : {CARD_A, CARD_B, CARD_C, CARD_D}) {
        ASSERT_NO_FATAL_FAILURE(Discover(card));
    }
    for (const auto &card : {CARD_A, CARD_B, CARD_C, CARD_D}) {
        EXPECT_TRUE(simModule_->IsManagerSimActive(card.simSlot_.simLegacySlotId_));
    }
    // Hold the original caller until the test supplies the dedicated-switch device completion.
    auto calling = std::async(std::launch::async, [module = simModule_] {
        return module->SetPrimarySlotId(CARD_D.simSlot_.simLegacySlotId_, CALLER);
    });
    const auto waiter = simWait_->AwaitEntry();
    ASSERT_TRUE(waiter);
    ASSERT_EQ(simRadio_->simRequests_.size(), 1u);
    const auto [request, token] = simRadio_->simRequests_.front();
    // The device fake exposes two native members, so slot 3 is served by member 200 on its declared route.
    EXPECT_EQ(request.simMode_, SimPrimarySwitchMode::WithoutModemRestart);
    ASSERT_TRUE(request.simMember_);
    EXPECT_EQ(request.simMember_->simNativeMember_, 200u);
    EXPECT_EQ(request.simTarget_, request.simMember_->simRoute_);
    const SimRadioDeviceResult reply {token, {request.simStep_, request.simTarget_, request.simExpectedBinding_,
        request.simProtocolSession_, request.simPhase_, false, SimEffectKnowledge::ConfirmedApplied,
        TELEPHONY_ERR_SUCCESS}, true, true, false, static_cast<int32_t>(token)};
    ASSERT_TRUE(simModule_->AcceptRadioDeviceResult(reply));
    --simRadio_->simPending_;
    ASSERT_EQ(calling.get(), TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(simModule_->SetDefaultCellularDataSlotId(2, CALLER), TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(simModule_->SetDefaultVoiceSlotId(3, CALLER), TELEPHONY_ERR_SUCCESS);
    EXPECT_EQ(simModule_->SetDefaultSmsSlotId(2, CALLER), TELEPHONY_ERR_SUCCESS);
    const auto view = simModule_->ReadAssignment();
    EXPECT_EQ(view.simLastPrimary_, CARD_D.simSlot_);
    EXPECT_EQ(view.simLastData_, CARD_C.simSlot_);
    EXPECT_EQ(view.simDefaultVoice_, CARD_D.simSubscription_);
    EXPECT_EQ(view.simDefaultSms_, CARD_C.simSubscription_);
    EXPECT_EQ(simAccount_->simWrites_.size(), 4u);
    EXPECT_TRUE(simFourHost_->simErrors_.empty());
    EXPECT_TRUE(simModule_->StopAcceptingAndDrain());
}
} // namespace
} // namespace OHOS::Telephony::MultiSim::Test
