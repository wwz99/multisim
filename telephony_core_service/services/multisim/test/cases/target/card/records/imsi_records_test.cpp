/*
 * Copyright (c) 2026 multisim contributors.
 * Licensed under the Apache License, Version 2.0.
 */
#include <gtest/gtest.h>

#include "../../../shared/imsi_records_scenario.h"
#include "ef_module_fixture.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
using SimGuard::ExerciseImsiRecords;
using SimGuard::ImsiRecordsInput;
constexpr auto kFirstImsi = "080910102143658709";
constexpr auto kSecondImsi = "0801101021436587f9";
constexpr auto kShortImsi = "04011010f2ffffffff";

/**
 * @brief Fixture for real EF records loading with a controllable module.
 *
 * The fake handles transport only; decoding, session lifetime, and resource
 * semantics remain production behavior. Each test tears down its module.
 */
class ImsiRecordsTestFixture : public testing::Test {
protected:
    const std::shared_ptr<FakeEfIoPort> simDevice_ = std::make_shared<FakeEfIoPort>(true);
    const EfModuleTestFixture simFixture_ = MakeEfModule(simDevice_);
    const SimCoreModuleHandle simModule_ = simFixture_.simModule_;

    void LoadAndReply(const SimSessionRef &session, const std::string &raw)
    {
        const auto first = simDevice_->simCommands_.size();
        const auto load = simModule_->LoadImsi(session);
        ASSERT_TRUE(load);
        ASSERT_EQ(simDevice_->simCommands_.size(), first + 1);
        const auto [metadataTicket, metadataCommand] = simDevice_->simCommands_[first];
        EXPECT_EQ(metadataTicket.simSession_, session);
        EXPECT_EQ(metadataTicket.simKind_, SimCardCommandKind::ReadImsi);
        EXPECT_EQ(metadataTicket.simStep_.simRequest_, *load);
        EXPECT_EQ(metadataCommand.simFileId_, 0x6f07);
        EXPECT_EQ(metadataCommand.simPath_, session.simApplication_.simApplicationKey_ == "SIM" ? "3F007F20" : "3F007FFF");
        EXPECT_EQ(metadataCommand.simCode_, SimEfIoCommand::Code::GetResponse);
        EXPECT_EQ(metadataCommand.simRequestedBytes_, 15);
        const auto metadata = simDevice_->Reply(first, kImsiMetadata);
        EXPECT_FALSE(simModule_->AcceptIccidIoEvidence(metadata));
        EXPECT_FALSE(simModule_->AcceptGid1IoEvidence(metadata));
        ASSERT_TRUE(simModule_->AcceptImsiIoEvidence(metadata));

        ASSERT_EQ(simDevice_->simCommands_.size(), first + 2);
        const auto [readTicket, readCommand] = simDevice_->simCommands_[first + 1];
        EXPECT_EQ(readTicket.simSession_, metadataTicket.simSession_);
        EXPECT_EQ(readTicket.simStep_.simRequest_, metadataTicket.simStep_.simRequest_);
        EXPECT_FALSE(readTicket.simStep_ == metadataTicket.simStep_);
        EXPECT_EQ(readTicket.simKind_, metadataTicket.simKind_);
        EXPECT_EQ(readCommand.simFileId_, metadataCommand.simFileId_);
        EXPECT_EQ(readCommand.simPath_, metadataCommand.simPath_);
        EXPECT_EQ(readCommand.simCode_, SimEfIoCommand::Code::ReadBinary);
        EXPECT_EQ(readCommand.simRequestedBytes_, 9);
        const auto result = simDevice_->Reply(first + 1, raw);
        EXPECT_FALSE(simModule_->AcceptIccidIoEvidence(result));
        EXPECT_FALSE(simModule_->AcceptGid1IoEvidence(result));
        EXPECT_TRUE(simModule_->AcceptImsiIoEvidence(result));
        EXPECT_FALSE(simModule_->AcceptImsiIoEvidence(result));
    }

    void TearDown() override
    {
        EXPECT_EQ(simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
    }
};

using AF2Imsi = ImsiRecordsTestFixture;

// SIM_TEST_FLOW_BEGIN
// id: AF2Adn.PreservesOnlyTheOriginalNameWhenDecodingFails
// business: SIM 电话簿按字段解码及同一条记录旧名称保护
// preconditions: SIM 应用会话，两个定长 ADN 记录，第二次读取第一条时提供非法 UCS 名称和有效号码
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::LoadAdn
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::LoadAdn → SimEfRecordsRuntime::Load → SimEfRecordsRuntime::Submit → SimModule::AcceptAdnIoEvidence → SimEfRecordsRuntime::AcceptRead → SimModule::ReadAdn
// test_doubles: FakeEfIoPort → SimEfIoPort
// assertions: 按指定记录编号读取；坏名称保留同一记录的好名称；有效号码正常更新；其他记录及新卡会话不借用旧名称
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::LoadAdn | card/records/ef_records_runtime.cpp#SimEfRecordsRuntime::AcceptRead
// coverage_boundary: Host 的定长 ADN 读命令和字段交付，外部 SIM EF 传输由 FakeEfIoPort 提供
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(AF2Adn, PreservesOnlyTheOriginalNameWhenDecodingFails)
{
    auto io = std::make_shared<FakeEfIoPort>();
    const auto fixture = MakeEfModule(io);
    const auto &module = fixture.simModule_;
    const auto session = module->ObserveCardApplication({{1}, "SIM"}, 1);
    ASSERT_TRUE(session);
    EXPECT_FALSE(module->LoadAdn(*session, 0));
    const auto readAdn = [&](const SimSessionRef &application, uint8_t index, const std::string &record) {
        const auto metadataIndex = io->simCommands_.size();
        ASSERT_TRUE(module->LoadAdn(application, index));
        ASSERT_EQ(io->simCommands_.size(), metadataIndex + 1);
        EXPECT_EQ(io->simCommands_[metadataIndex].second.simCode_, SimEfIoCommand::Code::GetResponse);
        EXPECT_EQ(io->simCommands_[metadataIndex].second.simFileId_, 0x6f3a);
        // Two linear fixed records, each 18 bytes long.
        ASSERT_TRUE(module->AcceptAdnIoEvidence(io->Reply(metadataIndex, "000000240000040000000000000112")));
        ASSERT_EQ(io->simCommands_.size(), metadataIndex + 2);
        const auto &data = io->simCommands_[metadataIndex + 1].second;
        EXPECT_EQ(data.simCode_, SimEfIoCommand::Code::ReadRecord);
        EXPECT_EQ(data.simRecordNumber_, index);
        EXPECT_EQ(data.simRequestedBytes_, 18);
        const auto reply = io->Reply(metadataIndex + 1, record);
        EXPECT_FALSE(module->AcceptImsiIoEvidence(reply));
        ASSERT_TRUE(module->AcceptAdnIoEvidence(reply));
        EXPECT_FALSE(module->AcceptAdnIoEvidence(reply));
    };
    readAdn(*session, 1, "41424344038121f3ffffffffffffffffffff");
    const auto initial = module->ReadAdn(*session, 1);
    ASSERT_TRUE(initial);
    EXPECT_EQ(initial->simName_, "ABCD");
    EXPECT_EQ(initial->simNumber_, "123");

    const std::string badNameRecord = "80d800ff038154f6ffffffffffffffffff02";
    readAdn(*session, 1, badNameRecord);
    readAdn(*session, 2, badNameRecord);
    const auto refreshed = module->ReadAdn(*session, 1);
    const auto independent = module->ReadAdn(*session, 2);
    ASSERT_TRUE(refreshed);
    ASSERT_TRUE(independent);
    EXPECT_EQ(refreshed->simName_, "ABCD");
    EXPECT_EQ(refreshed->simNumber_, "456");
    EXPECT_EQ(refreshed->simExtensionRecord_, 2);
    EXPECT_TRUE(independent->simName_.empty());
    EXPECT_EQ(independent->simNumber_, "456");

    const auto nextSession = module->ObserveCardApplication({{1}, "SIM"}, 2);
    ASSERT_TRUE(nextSession);
    EXPECT_FALSE(module->ReadAdn(*session, 1));
    readAdn(*nextSession, 1, badNameRecord);
    const auto nextRecord = module->ReadAdn(*nextSession, 1);
    ASSERT_TRUE(nextRecord);
    EXPECT_TRUE(nextRecord->simName_.empty());
    EXPECT_EQ(nextRecord->simNumber_, "456");
    EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained);
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Imsi.ImsiRecordsValueContract
// business: IMSI Records / Imsi Records Value Contract
// preconditions: USIM 卡应用会话收到多组 IMSI EF，命令由 FakeEfIoPort 原样记录
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveCardApplication
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveCardApplication → SimCardObservationRuntime::ObserveCardApplication → SimSessionRegistry::PublishApplicationSession ⇢ 后续输入/回执：SimModule::LoadImsi → SimEfRecordsRuntime::Load → SimLoadSession::AddMember → SimEfRecordsRuntime::Submit → SimCardCommandTransport::Submit → SimModule::AcceptImsiIoEvidence → SimModule::AcceptEfEvidence → SimCardCommandTransport::AcceptEvidence → SimEfRecordsRuntime::AcceptRead → DecodeImsi → SimLoadSession::TryConsumeRead
// test_doubles: FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore（发现负控）
// assertions: IMSI/MCC/MNC 读取正确，ICCID/GID1 通道拒绝 IMSI 回执，无 Account 发现和 Binding
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveCardApplication | card/records/ef_records_runtime.cpp#SimEfRecordsRuntime::Load | card/records/load_session.cpp#SimLoadSession::AddMember | card/records/ef_records_runtime.cpp#SimEfRecordsRuntime::AcceptRead | card/records/load_session.cpp#SimLoadSession::TryConsumeRead
// coverage_boundary: 真实 SIM EF、产品消息交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST_F(AF2Imsi, ImsiRecordsValueContract)
{
    const auto session = simModule_->ObserveCardApplication({{1}, "USIM"}, 1);
    ASSERT_TRUE(session);
    ExerciseImsiRecords([&](const ImsiRecordsInput &input) {
        LoadAndReply(*session, input.simRawEf_);
    }, [&] { return simModule_->ReadImsiRecords(*session).value_or(""); });
    EXPECT_EQ(simModule_->ReadImsiMcc(*session), "001");
    EXPECT_EQ(simModule_->ReadImsiMnc(*session), "01");
    EXPECT_FALSE(simModule_->ReadIccidRecords(*session));
    EXPECT_FALSE(simModule_->FindBinding({1}));
    EXPECT_EQ(simFixture_.simDiscoveryCalls_(), (std::pair {0u, 0u}));
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Imsi.RejectsMalformedLengthsDigitsTypeParityAndPadding
// business: IMSI Records / Rejects Malformed Lengths Digits Type Parity And Padding
// preconditions: 模拟 SIM/USIM 应用会话和 EF 响应
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveCardApplication
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveCardApplication → SimCardObservationRuntime::ObserveCardApplication → SimSessionRegistry::PublishApplicationSession ⇢ 后续输入/回执：SimModule::LoadImsi → SimEfRecordsRuntime::Load → SimLoadSession::AddMember → SimEfRecordsRuntime::Submit → SimCardCommandTransport::Submit → SimModule::AcceptImsiIoEvidence → SimModule::AcceptEfEvidence → SimCardCommandTransport::AcceptEvidence → SimEfRecordsRuntime::AcceptRead → SimLoadSession::TryConsumeRead
// test_doubles: FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore（发现负控）
// assertions: EXPECT_FALSE(module->ReadImsiRecords(*session)) | EXPECT_EQ(module->ReadImsiRecords(*session), "001012") | EXPECT_EQ(fixture.discoveryCalls(), (std::pair {0u, 0u}))
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveCardApplication
// coverage_boundary: 真实 SIM EF、产品消息交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST_F(AF2Imsi, RejectsMalformedLengthsDigitsTypeParityAndPadding)
{
    const auto session = simModule_->ObserveCardApplication({{1}, "SIM"}, 1);
    ASSERT_TRUE(session);
    LoadAndReply(*session, kSecondImsi);
    ASSERT_EQ(simModule_->ReadImsiRecords(*session), "00101123456789");
    const auto metadata = simDevice_->simCommands_.size();
    ASSERT_TRUE(simModule_->LoadImsi(*session));
    ASSERT_TRUE(simModule_->AcceptImsiIoEvidence(simDevice_->Reply(metadata, "000000080000040000000000000000")));
    EXPECT_EQ(simDevice_->simCommands_.size(), metadata + 1);
    EXPECT_FALSE(simModule_->ReadImsiRecords(*session));
    for (const auto *raw : {
        "0809101021436587",     // Truncated READ BINARY
        "080910102143658709FF", // Trailing byte
        "000910102143658709",   // Missing significant payload
        "090910102143658709",   // Significant length larger than the EF
        "080A10102143658709",   // Identity type is not IMSI
        "08A910102143658709",   // First digit is invalid BCD
        "0809F0102143658709",   // Padding inside digits
        "080110102143658709",   // Even length without filler
        "0809101021436587F9",   // Odd length with filler
        "04011010F2FF00FFFF",   // Non-filler after significant bytes
        "0809101021436587ZZ",   // Invalid transport representation
    }) {
        SCOPED_TRACE(raw);
        LoadAndReply(*session, raw);
        EXPECT_FALSE(simModule_->ReadImsiRecords(*session));
    }
    LoadAndReply(*session, kShortImsi);
    EXPECT_EQ(simModule_->ReadImsiRecords(*session), "001012");
    EXPECT_EQ(simFixture_.simDiscoveryCalls_(), (std::pair {0u, 0u}));
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Imsi.RefreshInvalidatesOnlyImsiAndRetainsOriginalInFlightResource
// business: IMSI Records / Refresh Invalidates Only Imsi And Retains Original In Flight Resource
// preconditions: 模拟 SIM/USIM 应用会话和 EF 响应
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveCardApplication
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveCardApplication → SimCardObservationRuntime::ObserveCardApplication → SimSessionRegistry::PublishApplicationSession ⇢ 后续输入/回执：SimModule::LoadImsi → SimEfRecordsRuntime::Load → SimLoadSession::AddMember → SimEfRecordsRuntime::Submit → SimCardCommandTransport::Submit → SimModule::AcceptImsiIoEvidence → SimModule::AcceptEfEvidence → SimCardCommandTransport::AcceptEvidence → SimEfRecordsRuntime::AcceptRead → SimLoadSession::TryConsumeRead
// test_doubles: FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore（发现负控）
// assertions: EXPECT_EQ(currentBinding->subscription, binding->subscription) | EXPECT_EQ(currentBinding->bindingRevision, binding->bindingRevision) | EXPECT_EQ(fixture.discoveryCalls(), (std::pair {1u, 1u}))
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveCardApplication
// coverage_boundary: 真实 SIM EF、产品消息交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST_F(AF2Imsi, RefreshInvalidatesOnlyImsiAndRetainsOriginalInFlightResource)
{
    const auto session = simModule_->ObserveCardApplication({{1}, "USIM"}, 1);
    const auto neighbour = simModule_->ObserveCardApplication({{0}, "USIM"}, 1);
    ASSERT_TRUE(session && neighbour);
    ASSERT_TRUE(simModule_->LoadIccid(*session));
    ASSERT_TRUE(simModule_->AcceptIccidIoEvidence(simDevice_->Reply(0, kIccidMetadata)));
    ASSERT_TRUE(simModule_->AcceptIccidIoEvidence(simDevice_->Reply(1, kFirstRawIccid)));
    const auto binding = simModule_->FindBinding({1});
    ASSERT_TRUE(binding);
    LoadAndReply(*session, kFirstImsi);
    ASSERT_EQ(simModule_->ReadImsiRecords(*session), "001011234567890");

    ASSERT_TRUE(simModule_->LoadImsi(*session));
    ASSERT_TRUE(simModule_->AcceptImsiIoEvidence(simDevice_->Reply(4, kImsiMetadata)));
    ASSERT_TRUE(simModule_->LoadGid1(*session));
    ASSERT_TRUE(simModule_->AcceptGid1IoEvidence(simDevice_->Reply(6, kGid1Metadata)));
    ASSERT_TRUE(simModule_->LoadImsi(*neighbour));
    ASSERT_TRUE(simModule_->AcceptImsiIoEvidence(simDevice_->Reply(8, kImsiMetadata)));
    ASSERT_EQ(simDevice_->simCommands_.size(), 10u);
    ASSERT_TRUE(simModule_->RefreshImsi(*session));
    EXPECT_FALSE(simModule_->ReadImsiRecords(*session));
    simModule_->LoadImsi(*session);
    EXPECT_EQ(simDevice_->simCommands_.size(), 10u);

    EXPECT_TRUE(simModule_->AcceptGid1IoEvidence(simDevice_->Reply(7, "A0fe")));
    EXPECT_TRUE(simModule_->AcceptImsiIoEvidence(simDevice_->Reply(9, kSecondImsi)));
    EXPECT_EQ(simModule_->ReadGid1Records(*session), "A0fe");
    EXPECT_EQ(simModule_->ReadImsiRecords(*neighbour), "00101123456789");
    const auto obsolete = simDevice_->Reply(5, kFirstImsi);
    EXPECT_TRUE(simModule_->AcceptImsiIoEvidence(obsolete));
    EXPECT_FALSE(simModule_->ReadImsiRecords(*session));
    LoadAndReply(*session, kShortImsi);
    EXPECT_FALSE(simModule_->AcceptImsiIoEvidence(obsolete));
    EXPECT_EQ(simModule_->ReadImsiRecords(*session), "001012");
    const auto currentBinding = simModule_->FindBinding({1});
    ASSERT_TRUE(currentBinding);
    EXPECT_EQ(currentBinding->simSubscription_, binding->simSubscription_);
    EXPECT_EQ(currentBinding->simBindingRevision_, binding->simBindingRevision_);
    const auto iccid = simModule_->ReadIccidRecords(*session);
    ASSERT_TRUE(iccid);
    EXPECT_EQ(iccid->simDecimal_, "8900000000000000001");
    EXPECT_EQ(simFixture_.simDiscoveryCalls_(), (std::pair {1u, 1u}));
}

// SIM_TEST_FLOW_BEGIN
// id: AF2Imsi.ReplacementAndStopKeepTransportEvidenceOnOriginalSession
// business: IMSI Records / Replacement And Stop Keep Transport Evidence On Original Session
// preconditions: 模拟 SIM/USIM 应用会话和 EF 响应
// level: object_graph_integration
// entry_type: module
// production_entry: SimModule::ObserveCardApplication
// production_source: infrastructure/assembly/sim_module_factory.cpp
// call_chain: SimModule::ObserveCardApplication → SimCardObservationRuntime::ObserveCardApplication → SimSessionRegistry::PublishApplicationSession ⇢ 后续输入/回执：SimModule::LoadImsi → SimEfRecordsRuntime::Load → SimLoadSession::AddMember → SimEfRecordsRuntime::Submit → SimCardCommandTransport::Submit → SimModule::AcceptImsiIoEvidence → SimModule::AcceptEfEvidence → SimCardCommandTransport::AcceptEvidence → SimEfRecordsRuntime::AcceptRead → SimLoadSession::TryConsumeRead
// test_doubles: FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore（发现负控）
// assertions: EXPECT_FALSE(module->ReadImsiRecords(*original)) | EXPECT_FALSE(module->ReadImsiRecords(*replacement)) | EXPECT_EQ(fixture.discoveryCalls(), (std::pair {0u, 0u}))
// breakpoints: infrastructure/assembly/sim_module_factory.cpp#SimModule::ObserveCardApplication
// coverage_boundary: 真实 SIM EF、产品消息交付
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST_F(AF2Imsi, ReplacementAndStopKeepTransportEvidenceOnOriginalSession)
{
    const auto original = simModule_->ObserveCardApplication({{1}, "USIM"}, 1);
    ASSERT_TRUE(original);
    ASSERT_TRUE(simModule_->LoadImsi(*original));
    ASSERT_TRUE(simModule_->AcceptImsiIoEvidence(simDevice_->Reply(0, kImsiMetadata)));
    const auto replacement = simModule_->ObserveCardApplication({{1}, "USIM"}, 2);
    ASSERT_TRUE(replacement);
    EXPECT_FALSE(*replacement == *original);
    EXPECT_FALSE(simModule_->ReadImsiRecords(*original));
    EXPECT_FALSE(simModule_->RefreshImsi(*original));

    auto old = simDevice_->Reply(1, kFirstImsi);
    old.simCommandEnded_ = false;
    old.simResourceReusable_ = false;
    ASSERT_TRUE(simModule_->AcceptImsiIoEvidence(old));
    EXPECT_FALSE(simModule_->ReadImsiRecords(*replacement));
    EXPECT_EQ(simModule_->StopAcceptingAndDrain(), SimModule::DrainResult::DeviceEffectsUnresolved);
    EXPECT_FALSE(simModule_->LoadImsi(*replacement));
    auto recovered = simDevice_->Reply(1, kFirstImsi);
    EXPECT_FALSE(simModule_->AcceptImsiIoEvidence(recovered));
    recovered.simCurrentStateVerified_ = true;
    EXPECT_TRUE(simModule_->AcceptImsiIoEvidence(recovered));
    EXPECT_FALSE(simModule_->AcceptImsiIoEvidence(recovered));
    EXPECT_EQ(simFixture_.simDiscoveryCalls_(), (std::pair {0u, 0u}));
}
} // namespace
} // namespace OHOS::Telephony::MultiSim::Test
