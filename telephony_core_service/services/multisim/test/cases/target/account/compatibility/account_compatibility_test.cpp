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

#include "account_test_driver.h"

namespace OHOS::Telephony::MultiSim::Test {
// SIM_TEST_FLOW_BEGIN
// id: TargetAccountCompatibility.ConfirmedNameWriteReachesEveryView
// business: 账户名称写入副作用 / 已确认写入到达存储行与两份账户视图
// preconditions: 邻槽与本槽账户均经真实发现路径建行并绑定；随后依次写入、重载、重复写入、拒绝写入、恢复写入
// level: service_integration
// entry_type: direct_service
// production_entry: SimTopologyService::SetDisplayName
// production_source: account/topology_metadata.cpp
// call_chain: SimTopologyService::SetDisplayName → SimAccountStoreAdapter::WriteDisplayName → SimTopologyService::AcceptMetadata → SimTopologyService::ReloadAccounts
// test_doubles: FakeAccountTable → SimAccountStore / SimAccountMetadataProviderPort；FakeAssignmentParameterPort、RecordingRadioExecutionPort、RecordingAssignmentOutputPort、RecordingLegacyIntCompletionPort → 角色与输出端口
// assertions: 每步比较返回、存储行、Current、Historical 与邻槽名称；期望值取自同场景的真实 Legacy 执行
// breakpoints: account/topology_metadata.cpp#SimTopologyService::SetDisplayName | account/topology_metadata.cpp#SimTopologyService::AcceptMetadata
// coverage_boundary: 完整 SimModule、真实 Provider 进程、通知投递
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(TargetAccountCompatibility, ConfirmedNameWriteReachesEveryView)
{
    AccountTestDriver<> driver;
    ASSERT_TRUE(driver.InsertCard(SimGuard::NEIGHBOR_SLOT, SimGuard::g_simNeighborCard));
    ASSERT_TRUE(driver.InsertCard(SimGuard::OBSERVED_SLOT, SimGuard::g_simFirstCard));
    SimGuard::ExerciseAccountMetadataCompatibility(SimGuard::BehaviorSide::Target, driver, SimGuard::g_simDenseMetadata,
        SimGuard::BehaviorStatus::Defined, SimGuard::DENSE_METADATA_INPUTS);
}
} // namespace OHOS::Telephony::MultiSim::Test
