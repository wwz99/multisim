# Target 测试流程追溯

此页由 scripts/test_flow_catalog.py 从测试源码生成。修改用例旁的流程块后重新生成。箭头标记主要生产路径。后续输入/回执另起一段。分支由各用例的输入决定。

| 测试层级 | 用例 |
| --- | ---: |
| `component_integration` | 221 |
| `object_graph_integration` | 191 |
| `production_function_unit` | 34 |
| `service_integration` | 216 |

结构化字段与断点映射见 [test_flow_catalog.json](test_flow_catalog.json)。

### `AF2AccountMetadata.FieldAndRowIsolationWhileOriginalWriteIsInFlight`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L5876) · [`SimModule::SetShowName`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　账户显示名称及标签 / Field And Row Isolation While Original Write Is In Flight。受控账户和资料 Provider 反馈
- 生产路径　SimModule::SetShowName → SimLegacyFacade::SetShowName → SimTopologyService::SetDisplayName → SimTopologyService::UpdateMetadata ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
- 替身　FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort；FakeDiscoveryAccountStore → SimAccountStore；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort
- 断言　EXPECT_EQ(module->ReadAccount({41})->displayName, u"independent account") | EXPECT_EQ(module->ReadAccount({40})->legacyLabel, 8) | EXPECT_EQ(provider->Writes().size(), independent ? 3u : 2u)
- 边界　真实产品数据库、权限和通知交付
- 断点　[`SimModule::SetShowName`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2AccountMetadata.LegacyFieldContract`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L5747) · [`SimModule::SetShowName`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　账户显示名称及标签 / Legacy Field Contract。受控账户和资料 Provider 反馈
- 生产路径　SimModule::SetShowName → SimLegacyFacade::SetShowName → SimTopologyService::SetDisplayName → SimTopologyService::UpdateMetadata ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
- 替身　FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort；FakeDiscoveryAccountStore → SimAccountStore；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort
- 断言　EXPECT_EQ(*account->legacyLabel, 3) | EXPECT_EQ(f.simHost_->simAccountsChanged_, 5u) | EXPECT_EQ(provider->Writes().size(), 7u)
- 边界　真实产品数据库、权限和通知交付
- 断点　[`SimModule::SetShowName`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2AccountMetadata.LiveDualSimMetadataAndFourRoles`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L5660) · [`SimModule::SetShowName`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　账户显示名称及标签 / Live Dual Sim Metadata And Four Roles。受控账户和资料 Provider 反馈
- 生产路径　SimModule::SetShowName → SimLegacyFacade::SetShowName → SimTopologyService::SetDisplayName → SimTopologyService::UpdateMetadata ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
- 替身　FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort；FakeDiscoveryAccountStore → SimAccountStore；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort
- 断言　EXPECT_EQ(historical->legacyLabel, account.legacyLabel) | EXPECT_EQ(f.simHost_->simAccountsChanged_, 8u) | EXPECT_EQ(f.simLive_.simInput_.simRadio_->simCommands_, 0u)
- 边界　真实产品数据库、权限和通知交付
- 断点　[`SimModule::SetShowName`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2AccountMetadata.PermissionAndHistoricalIdentityWithoutBinding`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L5820) · [`SimModule::SetShowName`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　账户显示名称及标签 / Permission And Historical Identity Without Binding。受控账户和资料 Provider 反馈
- 生产路径　SimModule::SetShowName → SimLegacyFacade::SetShowName → SimTopologyService::SetDisplayName → SimTopologyService::UpdateMetadata ⇢ 后续输入/回执：SimModule::InvalidateVerifiedCard → SimModule::StopAcceptingAndDrain
- 替身　FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort；FakeDiscoveryAccountStore → SimAccountStore；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort
- 断言　ASSERT_EQ(provider->Writes().size(), 1u) | EXPECT_EQ(provider->Writes()[0].simOperation_.subscription.legacySimId, 41) | EXPECT_EQ(f.simHost_->simAccountsChanged_, 1u)
- 边界　真实产品数据库、权限和通知交付
- 断点　[`SimModule::SetShowName`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2AccountMetadata.ReplacementDoesNotReceiveTheOriginalSlotWrite`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L5978) · [`SimModule::SetShowName`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　账户显示名称及标签 / Replacement Does Not Receive The Original Slot Write。受控账户和资料 Provider 反馈
- 生产路径　SimModule::SetShowName → SimLegacyFacade::SetShowName → SimTopologyService::SetDisplayName → SimTopologyService::UpdateMetadata ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
- 替身　FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort；FakeDiscoveryAccountStore → SimAccountStore；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort
- 断言　EXPECT_TRUE(module->ReadAccount({41}, SimAccountReadView::Historical)->displayName.empty()) | EXPECT_EQ(f.simHost_->simAccountsChanged_, 0u) | EXPECT_EQ(provider->Writes().size(), 1u)
- 边界　真实产品数据库、权限和通知交付
- 断点　[`SimModule::SetShowName`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2AccountMetadata.UnknownRequiresExactOriginalEvidenceAfterStop`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L5930) · [`SimModule::SetSimLabelIndexByIccId`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　账户显示名称及标签 / Unknown Requires Exact Original Evidence After Stop。受控账户和资料 Provider 反馈
- 生产路径　SimModule::SetSimLabelIndexByIccId → SimLegacyFacade::SetSimLabelIndexByIccId → SimTopologyService::SetSimLabel → SimTopologyService::UpdateMetadata ⇢ 后续输入/回执：SimModule::ReconcileAccountMetadata → SimModule::StopAcceptingAndDrain
- 替身　FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort；FakeDiscoveryAccountStore → SimAccountStore；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort
- 断言　EXPECT_EQ(module->ReadAccount({41})->displayName, u"independent") | EXPECT_EQ(f.simHost_->simAccountsChanged_, 1u) | EXPECT_EQ(provider->Writes().size(), 2u)
- 边界　真实产品数据库、权限和通知交付
- 断点　[`SimModule::SetSimLabelIndexByIccId`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Adn.PreservesOnlyTheOriginalNameWhenDecodingFails`

[测试源码](../cases/target/card/records/imsi_records_test.cpp#L89) · [`SimModule::LoadAdn`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　SIM 电话簿按字段解码及同一条记录旧名称保护。SIM 应用会话，两个定长 ADN 记录，第二次读取第一条时提供非法 UCS 名称和有效号码
- 生产路径　SimModule::LoadAdn → SimEfRecordsRuntime::Load → SimEfRecordsRuntime::Submit → SimModule::AcceptAdnIoEvidence → SimEfRecordsRuntime::AcceptRead → SimModule::ReadAdn
- 替身　FakeEfIoPort → SimEfIoPort
- 断言　按指定记录编号读取；坏名称保留同一记录的好名称；有效号码正常更新；其他记录及新卡会话不借用旧名称
- 边界　Host 的定长 ADN 读命令和字段交付，外部 SIM EF 传输由 FakeEfIoPort 提供
- 断点　[`SimModule::LoadAdn`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimEfRecordsRuntime::AcceptRead`](../../card/records/ef_records_runtime.cpp)

### `AF2CardComposition.MixedGraphDrainsOriginalOwnersBeforeConflictingRebuild`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L7617) · [`SimModule::UnlockPin`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　卡侧跨操作资源与装配生命周期 / Mixed Graph Drains Original Owners Before Conflicting Rebuild。受控 Card/Radio/Store 边界的未结请求
- 生产路径　SimModule::UnlockPin → SimModule::QueuePinEntry → SimPinUnlockRuntime::Unlock → SimPinUnlockRuntime::UnlockCard ⇢ 后续输入/回执：SimModule::ReloadAccounts → SimModule::StartPrimarySwitch → SimModule::AcceptIccidIoEvidence → SimModule::RefreshIccid
- 替身　FakePinIoPort → SimPinIoPort；FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore
- 断言　ASSERT_TRUE(newRecords) | EXPECT_EQ(newRecords->decimal, kRaw0) | EXPECT_EQ(current->ReadAssignment().lastPrimary, SimSlotId {0})
- 边界　真实共享硬件、Provider 与重建上层接线
- 断点　[`SimModule::UnlockPin`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2CardComposition.OriginalPinCompletionDuringCloseInvalidatesFirstReceipt`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L4027) · [`SimModule::UnlockPin`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　卡侧跨操作资源与装配生命周期 / Original Pin Completion During Close Invalidates First Receipt。受控 Card/Radio/Store 边界的未结请求
- 生产路径　SimModule::UnlockPin → SimModule::QueuePinEntry → SimPinUnlockRuntime::Unlock → SimPinUnlockRuntime::UnlockCard ⇢ 后续输入/回执：SimModule::AcceptPinIoEvidence → SimModule::StopAcceptingAndDrain
- 替身　FakePinIoPort → SimPinIoPort；FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore
- 断言　ASSERT_EQ(fixture.simHost_->simResults_.size(), 1u) | EXPECT_EQ(fixture.simHost_->simResults_.front().simCallback_, 31u) | EXPECT_EQ(fixture.simHost_->simResults_.size(), 1u)
- 边界　真实共享硬件、Provider 与重建上层接线
- 断点　[`SimModule::UnlockPin`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2CardComposition.PinAndEfUseSharedResourceAndOriginalRequestNamespace`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L3930) · [`SimModule::UnlockPin`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　卡侧跨操作资源与装配生命周期 / Pin And Ef Use Shared Resource And Original Request Namespace。受控 Card/Radio/Store 边界的未结请求
- 生产路径　SimModule::UnlockPin → SimModule::QueuePinEntry → SimPinUnlockRuntime::Unlock → SimPinUnlockRuntime::UnlockCard ⇢ 后续输入/回执：SimModule::AcceptIccidIoEvidence → SimModule::AcceptPinIoEvidence → SimModule::RefreshIccid → SimModule::StopAcceptingAndDrain
- 替身　FakePinIoPort → SimPinIoPort；FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore
- 断言　EXPECT_EQ(module->ReadLockState(*locked), SimCardLockState::NotReady) | ASSERT_EQ(iccid->simCommands_.size(), 2u) | EXPECT_TRUE(module->FindBinding({1}))
- 边界　真实共享硬件、Provider 与重建上层接线
- 断点　[`SimModule::UnlockPin`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2CardComposition.RebuildRequiresPredecessorProofAndRejectsItsOldEfEvidence`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L4084) · [`CreateCoreSimModule`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　卡侧跨操作资源与装配生命周期 / Rebuild Requires Predecessor Proof And Rejects Its Old Ef Evidence。受控 Card/Radio/Store 边界的未结请求
- 生产路径　CreateCoreSimModule ⇢ 后续输入/回执：SimModule::AcceptIccidIoEvidence → SimModule::StopAcceptingAndDrain
- 替身　FakePinIoPort → SimPinIoPort；FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore
- 断言　EXPECT_FALSE(current->ReadIccidRecords(*currentSession)) | EXPECT_FALSE(current->FindBinding({1})) | EXPECT_TRUE(current->FindBinding({1}))
- 边界　真实共享硬件、Provider 与重建上层接线
- 断点　[`CreateCoreSimModule`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2CardComposition.StopSeparatesPinDeviceAndIccidStoreEffects`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L3982) · [`SimModule::UnlockPin`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　卡侧跨操作资源与装配生命周期 / Stop Separates Pin Device And Iccid Store Effects。受控 Card/Radio/Store 边界的未结请求
- 生产路径　SimModule::UnlockPin → SimModule::QueuePinEntry → SimPinUnlockRuntime::Unlock → SimPinUnlockRuntime::UnlockCard ⇢ 后续输入/回执：SimModule::AcceptIccidIoEvidence → SimModule::StopAcceptingAndDrain → SimModule::AcceptPinIoEvidence → SimModule::ReconcileDiscovery
- 替身　FakePinIoPort → SimPinIoPort；FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore
- 断言　ASSERT_EQ(fixture.simIo_->simCommands_.size(), 1u) | EXPECT_FALSE(module->FindBinding({0})) | EXPECT_EQ(fixture.simHost_->simResults_.size(), 1u)
- 边界　真实共享硬件、Provider 与重建上层接线
- 断点　[`SimModule::UnlockPin`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Data.AuthorizationPrecedesMissingCardAndMissingBinding`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L5013) · [`SimModule::SetDefaultCellularDataSlotId`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　默认 Data 与共享写集 / Authorization Precedes Missing Card And Missing Binding。受控双槽拓扑及参数结果
- 生产路径　SimModule::SetDefaultCellularDataSlotId → SimLegacyFacade::SetDefaultCellularDataSlotId ⇢ 后续输入/回执：SimModule::ReconcileDiscovery → SimModule::InvalidateVerifiedCard → SimModule::StopAcceptingAndDrain
- 替身　FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；RecordingAssignmentOutputPort → SimAssignmentOutputPort；FakeDiscoveryAccountStore → SimAccountStore
- 断言　EXPECT_FALSE(f.simLive_.simModule_->FindBinding({1})) | EXPECT_TRUE(f.simLive_.simInput_.simParameters_->simWrites_.empty()) | EXPECT_EQ(f.simHost_->simAccountsChanged_, 0u)
- 边界　产品权限、系统参数及广播交付
- 断点　[`SimModule::SetDefaultCellularDataSlotId`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Data.CompletedParameterFailurePreservesLegacyResultAndKnownDisposition`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L5112) · [`SimModule::SetDefaultCellularDataSlotId`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　默认 Data 与共享写集 / Completed Parameter Failure Preserves Legacy Result And Known Disposition。受控双槽拓扑及参数结果
- 生产路径　SimModule::SetDefaultCellularDataSlotId → SimLegacyFacade::SetDefaultCellularDataSlotId → SimTopologyService::ReadPrimaryTarget → SetLegacyDefaultData → SimAssignmentService::SetDefaultRole ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
- 替身　FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；RecordingAssignmentOutputPort → SimAssignmentOutputPort；FakeDiscoveryAccountStore → SimAccountStore
- 断言　EXPECT_EQ(f.simLive_.simModule_->ReadAssignment().defaultData, SimSubscriptionId {41}) | EXPECT_FALSE(f.simLive_.simModule_->ReadDataParameterReceipt()) | EXPECT_EQ(f.simHost_->simAccountsChanged_, 1u)
- 边界　产品权限、系统参数及广播交付
- 断点　[`SimModule::SetDefaultCellularDataSlotId`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Data.LiveDualSimSetDefaultDataThroughLegacyEntry`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L4890) · [`SimModule::SetDefaultCellularDataSlotId`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　默认 Data 与共享写集 / Live Dual Sim Set Default Data Through Legacy Entry。受控双槽拓扑及参数结果
- 生产路径　SimModule::SetDefaultCellularDataSlotId → SimLegacyFacade::SetDefaultCellularDataSlotId → SimTopologyService::ReadPrimaryTarget → SetLegacyDefaultData → SimAssignmentService::SetDefaultRole ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
- 替身　FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；RecordingAssignmentOutputPort → SimAssignmentOutputPort；FakeDiscoveryAccountStore → SimAccountStore
- 断言　EXPECT_EQ(f.simHost_->simAccountsChanged_, 2u) | EXPECT_TRUE(f.simLive_.simInput_.simCompletion_->simResults_.empty()) | EXPECT_EQ(f.simLive_.simInput_.simRadio_->simCommands_, 0u)
- 边界　产品权限、系统参数及广播交付
- 断点　[`SimModule::SetDefaultCellularDataSlotId`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Data.ManagerRoleKeepsOriginalUnsettledParameterAcrossStop`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L7825) · [`SimModule::SetManagerDefaultRole`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　Internal Manager role validation and unsettled Data parameter evidence。Confirmed sparse accounts, inactive second card, and a failed startup parameter read
- 生产路径　SimModule::SetManagerDefaultRole → SimAssignmentService::SetDefaultRole ⇢ SimModule::ReconcileDataParameter
- 替身　Assignment parameter and role Provider ports, platform notifications and Radio
- 断言　Data accepts inactive account, Voice/SMS reject it, no publication for unsettled I/O, exact ticket drains
- 边界　Target role Owner and original parameter evidence; CMI boundary covered by separate replacement test
- 断点　[`SimModule::SetManagerDefaultRole`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimModule::ReconcileDataParameter`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Data.PrimaryAndDataRejectCompetingSharedWriteInBothOrders`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L5057) · [`SimModule::SetDefaultCellularDataSlotId`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　默认 Data 与共享写集 / Primary And Data Reject Competing Shared Write In Both Orders。受控双槽拓扑及参数结果
- 生产路径　SimModule::SetDefaultCellularDataSlotId → SimLegacyFacade::SetDefaultCellularDataSlotId → SimTopologyService::ReadPrimaryTarget → SetLegacyDefaultData → SimAssignmentService::SetDefaultRole ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
- 替身　FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；RecordingAssignmentOutputPort → SimAssignmentOutputPort；FakeDiscoveryAccountStore → SimAccountStore
- 断言　EXPECT_EQ(module->ReadAssignment().defaultData, SimSubscriptionId {primaryFirst ? 40 : 41}) | EXPECT_EQ(f.simHost_->simAccountsChanged_, 1u) | EXPECT_EQ(f.simLive_.simInput_.simRadio_->simCommands_, 0u)
- 边界　产品权限、系统参数及广播交付
- 断点　[`SimModule::SetDefaultCellularDataSlotId`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Data.RepeatedSelectionAndMoveBackEachPublish`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L4979) · [`SimModule::SetDefaultCellularDataSlotId`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　默认 Data 与共享写集 / Repeated Selection And Move Back Each Publish。受控双槽拓扑及参数结果
- 生产路径　SimModule::SetDefaultCellularDataSlotId → SimLegacyFacade::SetDefaultCellularDataSlotId → SimTopologyService::ReadPrimaryTarget → SetLegacyDefaultData → SimAssignmentService::SetDefaultRole ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
- 替身　FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；RecordingAssignmentOutputPort → SimAssignmentOutputPort；FakeDiscoveryAccountStore → SimAccountStore
- 断言　EXPECT_EQ(input.simParameters_->simWrites_, (std::vector<std::pair<std::string, std::string>> { {kData, "1"}, {kData, "1"}, {kData, "0"}})) | EXPECT_EQ(f.simHost_->simAccountsChanged_, 3u) | EXPECT_EQ(f.simLive_.simModule_->ReadAssignment().defaultData, SimSubscriptionId {40})
- 边界　产品权限、系统参数及广播交付
- 断点　[`SimModule::SetDefaultCellularDataSlotId`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Data.ReplacementDuringOriginalWritePreventsProjectionToNewBinding`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L5203) · [`SimModule::SetDefaultCellularDataSlotId`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　默认 Data 与共享写集 / Replacement During Original Write Prevents Projection To New Binding。受控双槽拓扑及参数结果
- 生产路径　SimModule::SetDefaultCellularDataSlotId → SimLegacyFacade::SetDefaultCellularDataSlotId → SimTopologyService::ReadPrimaryTarget → SetLegacyDefaultData → SimAssignmentService::SetDefaultRole ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
- 替身　FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；RecordingAssignmentOutputPort → SimAssignmentOutputPort；FakeDiscoveryAccountStore → SimAccountStore
- 断言　EXPECT_EQ(f.simHost_->simAccountsChanged_, 0u) | EXPECT_FALSE(module->ReadDataParameterReceipt()) | EXPECT_EQ(module->ReadAssignment().defaultData, replacement->subscription)
- 边界　产品权限、系统参数及广播交付
- 断点　[`SimModule::SetDefaultCellularDataSlotId`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Data.StopWaitsForParameterAndAccountNotification`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L5247) · [`SimModule::SetDefaultCellularDataSlotId`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　默认 Data 与共享写集 / Stop Waits For Parameter And Account Notification。受控双槽拓扑及参数结果
- 生产路径　SimModule::SetDefaultCellularDataSlotId → SimLegacyFacade::SetDefaultCellularDataSlotId → SimTopologyService::ReadPrimaryTarget → SetLegacyDefaultData → SimAssignmentService::SetDefaultRole ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain → SimModule::ReconcileDataParameter
- 替身　FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；RecordingAssignmentOutputPort → SimAssignmentOutputPort；FakeDiscoveryAccountStore → SimAccountStore
- 断言　EXPECT_TRUE(receipt) | EXPECT_FALSE(module->ReconcileDataParameter(receipt->operation)) | EXPECT_EQ(f.simHost_->simAccountsChanged_, 1u)
- 边界　产品权限、系统参数及广播交付
- 断点　[`SimModule::SetDefaultCellularDataSlotId`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Data.UnknownRetainsSharedWriteUntilOriginalEvidenceAfterStop`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L5146) · [`SimModule::SetDefaultCellularDataSlotId`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　默认 Data 与共享写集 / Unknown Retains Shared Write Until Original Evidence After Stop。受控双槽拓扑及参数结果
- 生产路径　SimModule::SetDefaultCellularDataSlotId → SimLegacyFacade::SetDefaultCellularDataSlotId → SimTopologyService::ReadPrimaryTarget → SetLegacyDefaultData → SimAssignmentService::SetDefaultRole ⇢ 后续输入/回执：SimModule::InvalidateVerifiedCard → SimModule::StopAcceptingAndDrain → SimModule::ReconcileDataParameter
- 替身　FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；RecordingAssignmentOutputPort → SimAssignmentOutputPort；FakeDiscoveryAccountStore → SimAccountStore
- 断言　EXPECT_EQ(parameters.simWrites_.size(), 1u) | EXPECT_EQ(module->ReadAssignment().defaultData, returned ? std::optional<SimSubscriptionId>(SimSubscriptionId {41}) : std::nullopt) | EXPECT_EQ(f.simHost_->simAccountsChanged_, returned ? 1u : 0u)
- 边界　产品权限、系统参数及广播交付
- 断点　[`SimModule::SetDefaultCellularDataSlotId`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Discovery.ApplicationPrecedesIdentityAndStalePromotionCannotCreateBinding`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L943) · [`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　账户发现及原回执核销 / Application Precedes Identity And Stale Promotion Cannot Create Binding。受控卡应用代次、可信 ICCID 和发现回执
- 生产路径　SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimSessionRegistry::PublishVerifiedSession → SimTopologyService::DiscoverAccount → SimAssignmentService::PrepareAccountRoleFragment → SimTopologyService::ContinueDiscovery ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　ASSERT_TRUE(f.simModule_->FindBinding({1})) | EXPECT_EQ(f.simModule_->FindBinding({1})->subscription, SimSubscriptionId {41}) | EXPECT_EQ(f.store->simWrites_, 1u)
- 边界　EF 读卡、真实 Provider 与产品观察接线
- 断点　[`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Discovery.CompleteColumnEvidenceStillNeedsOriginalSubscriptionAfterStop`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L1729) · [`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　账户发现及原回执核销 / Complete Column Evidence Still Needs Original Subscription After Stop。受控卡应用代次、可信 ICCID 和发现回执
- 生产路径　SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimSessionRegistry::PublishVerifiedSession → SimTopologyService::DiscoverAccount → SimAssignmentService::PrepareAccountRoleFragment → SimTopologyService::ContinueDiscovery ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain → SimModule::ReconcileDiscovery
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　ASSERT_TRUE(f.simModule_->FindBinding({1})) | EXPECT_EQ(f.simModule_->FindBinding({1})->subscription, SimSubscriptionId {41}) | EXPECT_EQ(f.store->simWrites_, 1u)
- 边界　EF 读卡、真实 Provider 与产品观察接线
- 断点　[`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Discovery.KnownCardReinsertKeepsIdentityAndRejectsDuplicateAndOldSource`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L1767) · [`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　账户发现及原回执核销 / Known Card Reinsert Keeps Identity And Rejects Duplicate And Old Source。受控卡应用代次、可信 ICCID 和发现回执
- 生产路径　SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimSessionRegistry::PublishVerifiedSession → SimTopologyService::DiscoverAccount → SimAssignmentService::PrepareAccountRoleFragment → SimTopologyService::ContinueDiscovery ⇢ 后续输入/回执：SimModule::InvalidateVerifiedCard → SimModule::StopAcceptingAndDrain
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(f.simModule_->FindBinding({1})->subscription.legacySimId, 77) | EXPECT_EQ(f.store->simWrites_, 2u) | EXPECT_FALSE(f.store->simLastPlan_->roleFields.includeInStorage)
- 边界　EF 读卡、真实 Provider 与产品观察接线
- 断点　[`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Discovery.LiveBindingsFeedExistingC0AndStaleTargetCannotAdvance`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L2102) · [`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　账户发现及原回执核销 / Live Bindings Feed Existing C0 And Stale Target Cannot Advance。受控卡应用代次、可信 ICCID 和发现回执
- 生产路径　SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimSessionRegistry::PublishVerifiedSession → SimTopologyService::DiscoverAccount → SimAssignmentService::PrepareAccountRoleFragment → SimTopologyService::ContinueDiscovery ⇢ 后续输入/回执：SimModule::StartPrimarySwitch → SimModule::InvalidateVerifiedCard → SimModule::StopAcceptingAndDrain
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(f.simInput_.simParameters_->simWrites_.size(), before + 1) | EXPECT_FALSE(f.simModule_->FindBinding({1})) | EXPECT_EQ(f.simInput_.simCompletion_->simResults_, (std::vector<int32_t> {0, -1}))
- 边界　EF 读卡、真实 Provider 与产品观察接线
- 断点　[`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Discovery.LiveCardDiscoveryCreatesAccountAndBinding`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L1692) · [`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　账户发现及原回执核销 / Live Card Discovery Creates Account And Binding。空账户图，槽 1 的 USIM 上传已确认 ICCID，Store 分配稀疏订阅 41
- 生产路径　SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimTopologyService::RegisterCardDiscoveryObservation → SimSessionRegistry::PublishVerifiedSession → SimTopologyService::DiscoverAccount → SimAssignmentService::PrepareAccountRoleFragment → SimTopologyService::ContinueDiscovery → SimAssignmentService::AcceptDiscoveredRoleProjection → SimBindingIndex::PrepareBinding → SimAccountRegistry::PublishDiscovery → SimBindingIndex::PublishBinding
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　Store 插入一次，生产当前/历史 Account 与 Binding 指向 41，角色回执完成，Drain 成功
- 边界　EF 读卡、真实 Provider 与产品观察接线
- 断点　[`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) → [`SimTopologyService::ContinueDiscovery`](../../account/topology_service.cpp)

### `AF2Discovery.LostRoleReceiptIsReReadWithoutReplayingPublishOrWrite`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L2024) · [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　账户发现及原回执核销 / Lost Role Receipt Is Re Read Without Replaying Publish Or Write。受控卡应用代次、可信 ICCID 和发现回执
- 生产路径　SimTopologyService::DiscoverAccount → SimAssignmentService::PrepareAccountRoleFragment → SimTopologyService::ContinueDiscovery ⇢ 后续输入/回执：SimTopologyService::ReconcileDiscovery
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FaultInjectingAccountRolePlanningPort → SimAccountRolePlanningPort（委托真实 SimAssignmentService）
- 断言　EXPECT_EQ(f.simAccountStore_.simWrites_, 1u) | EXPECT_EQ(f.topology.FindBinding({1})->bindingRevision, receipt.simPublished_->bindingRevision) | EXPECT_EQ(f.service.PendingDiscoveryRoles(), 0u)
- 边界　直接装配的服务与故障注入回执；SimModule、真实 Provider
- 断点　[`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp)

### `AF2Discovery.ReconcileUsesOriginalConfirmedStoreProofAfterRoleDeferral`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L2059) · [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　账户发现及原回执核销 / Reconcile Uses Original Confirmed Store Proof After Role Deferral。受控卡应用代次、可信 ICCID 和发现回执
- 生产路径　SimTopologyService::DiscoverAccount → SimAssignmentService::PrepareAccountRoleFragment → SimTopologyService::ContinueDiscovery ⇢ 后续输入/回执：SimTopologyService::ReconcileDiscovery
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FaultInjectingAccountRolePlanningPort → SimAccountRolePlanningPort（委托真实 SimAssignmentService）
- 断言　EXPECT_EQ(f.simAccountStore_.simWrites_, 1u) | EXPECT_EQ(f.service.PendingDiscoveryRoles(), 0u) | EXPECT_FALSE(f.topology.ReadDiscoveryReceipt(original))
- 边界　直接装配的服务与故障注入回执；SimModule、真实 Provider
- 断点　[`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp)

### `AF2Discovery.SameSlotOriginalsRecoverIndependentlyInBothResultOrders`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L1861) · [`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　账户发现及原回执核销 / Same Slot Originals Recover Independently In Both Result Orders。受控卡应用代次、可信 ICCID 和发现回执
- 生产路径　SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimSessionRegistry::PublishVerifiedSession → SimTopologyService::DiscoverAccount → SimAssignmentService::PrepareAccountRoleFragment → SimTopologyService::ContinueDiscovery ⇢ 后续输入/回执：SimModule::InvalidateVerifiedCard → SimModule::StopAcceptingAndDrain → SimModule::ReconcileDiscovery
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(oldRoles->call == first.call) | EXPECT_EQ(f.simModule_->PendingDiscoveryRoles(), 0u) | EXPECT_EQ(f.store->simWrites_, 2u)
- 边界　EF 读卡、真实 Provider 与产品观察接线
- 断点　[`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Discovery.StopBeforeSendGrantSealsNewWork`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L1956) · [`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　账户发现及原回执核销 / Stop Before Send Grant Seals New Work。受控卡应用代次、可信 ICCID 和发现回执
- 生产路径　SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimSessionRegistry::PublishVerifiedSession → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(f.store->simWrites_, 0u) | EXPECT_EQ(f.simModule_->PendingDiscoveryRoles(), 0u) | EXPECT_FALSE(f.simModule_->FindBinding({1}))
- 边界　EF 读卡、真实 Provider 与产品观察接线
- 断点　[`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Discovery.StopWhileWriteExecutesWaitsForRealReturnAndAllowsOriginalDisposition`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L1984) · [`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　账户发现及原回执核销 / Stop While Write Executes Waits For Real Return And Allows Original Disposition。受控卡应用代次、可信 ICCID 和发现回执
- 生产路径　SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimSessionRegistry::PublishVerifiedSession → SimTopologyService::DiscoverAccount → SimAssignmentService::PrepareAccountRoleFragment → SimTopologyService::ContinueDiscovery ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain → SimModule::ReconcileDiscovery
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(f.simModule_->FindBinding({1})) | EXPECT_EQ(f.store->simWrites_, 1u) | EXPECT_EQ(f.simModule_->PendingDiscoveryRoles(), 0u)
- 边界　EF 读卡、真实 Provider 与产品观察接线
- 断点　[`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Discovery.UnreturnedMatchKeepsOriginalAndNeverAuthorizesWrite`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L1922) · [`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　账户发现及原回执核销 / Unreturned Match Keeps Original And Never Authorizes Write。受控卡应用代次、可信 ICCID 和发现回执
- 生产路径　SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimSessionRegistry::PublishVerifiedSession → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain → SimModule::ReconcileDiscovery
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(f.store->simWrites_, 0u) | EXPECT_EQ(f.simModule_->PendingDiscoveryRoles(), 0u) | EXPECT_FALSE(f.simModule_->FindBinding({1}))
- 边界　EF 读卡、真实 Provider 与产品观察接线
- 断点　[`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Discovery.WrongProofAndPartialEvidenceKeepOriginalUntilAllColumnsAreProven`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L1810) · [`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　账户发现及原回执核销 / Wrong Proof And Partial Evidence Keep Original Until All Columns Are Proven。受控卡应用代次、可信 ICCID 和发现回执
- 生产路径　SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimSessionRegistry::PublishVerifiedSession → SimTopologyService::DiscoverAccount → SimAssignmentService::PrepareAccountRoleFragment → SimTopologyService::ContinueDiscovery ⇢ 后续输入/回执：SimModule::ReconcileDiscovery → SimModule::StopAcceptingAndDrain
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_FALSE(f.simModule_->ReadDiscoveryReceipt(original.call)) | EXPECT_EQ(f.store->simWrites_, 1u) | EXPECT_EQ(f.simModule_->PendingDiscoveryRoles(), 0u)
- 边界　EF 读卡、真实 Provider 与产品观察接线
- 断点　[`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2EfRecords.OriginalRouteRevisionGatesReadBinaryAndGid1FailureClearsItsField`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L1116) · [`SimModule::ObserveCardApplication`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　EF Records 隔离与加载 / Original Route Revision Gates Read Binary And Gid1 Failure Clears Its Field。受控卡应用、EF 命令和带路由代次的回复
- 生产路径　SimModule::ObserveCardApplication → SimCardObservationRuntime::ObserveCardApplication → SimSessionRegistry::PublishApplicationSession ⇢ 后续输入/回执：SimModule::LoadGid1 → SimEfRecordsRuntime::Load → SimLoadSession::AddMember → SimEfRecordsRuntime::Submit → SimCardCommandTransport::Submit → SimModule::AcceptGid1IoEvidence → SimModule::AcceptEfEvidence → SimCardCommandTransport::AcceptEvidence → SimEfRecordsRuntime::AcceptRead → SimLoadSession::TryConsumeRead
- 替身　FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore
- 断言　EXPECT_EQ(module->ReadGid1Records(*session), "ABc0") | EXPECT_FALSE(module->FindBinding({1})) | EXPECT_EQ(fixture.store->simWrites_, 0u)
- 边界　真实 EF 传输和 Provider
- 断点　[`SimModule::ObserveCardApplication`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2EfRecords.RefreshIccidLeavesSameCardGid1AndNeighbourInFlight`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L1034) · [`SimModule::ObserveCardApplication`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　EF Records 隔离与加载 / Refresh Iccid Leaves Same Card Gid1 And Neighbour In Flight。受控卡应用、EF 命令和带路由代次的回复
- 生产路径　SimModule::ObserveCardApplication → SimCardObservationRuntime::ObserveCardApplication → SimSessionRegistry::PublishApplicationSession ⇢ 后续输入/回执：SimModule::LoadIccid → SimEfRecordsRuntime::Load → SimLoadSession::AddMember → SimEfRecordsRuntime::Submit → SimCardCommandTransport::Submit → SimModule::AcceptIccidIoEvidence → SimModule::AcceptEfEvidence → SimCardCommandTransport::AcceptEvidence → SimEfRecordsRuntime::AcceptRead → DecodeIccid → SimCardObservationRuntime::PublishRecordIdentity → SimLoadSession::TryConsumeRead
- 替身　FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore
- 断言　EXPECT_FALSE(module->ReadGid1Records(*current)) | EXPECT_TRUE(module->ReadIccidRecords(*current)) | EXPECT_TRUE(module->ReadIccidRecords(*neighbour))
- 边界　真实 EF 传输和 Provider
- 断点　[`SimModule::ObserveCardApplication`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Iccid.ConflictingIdentityInOneApplicationCannotReplaceRecordsOrBinding`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L1502) · [`SimModule::ObserveCardApplication`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　ICCID 会话、加载与账户发现 / Conflicting Identity In One Application Cannot Replace Records Or Binding。受控应用代次及 EF 命令证据
- 生产路径　SimModule::ObserveCardApplication → SimCardObservationRuntime::ObserveCardApplication → SimSessionRegistry::PublishApplicationSession ⇢ 后续输入/回执：SimModule::LoadIccid → SimEfRecordsRuntime::Load → SimLoadSession::AddMember → SimEfRecordsRuntime::Submit → SimCardCommandTransport::Submit → SimModule::AcceptIccidIoEvidence → SimModule::AcceptEfEvidence → SimCardCommandTransport::AcceptEvidence → SimEfRecordsRuntime::AcceptRead → DecodeIccid → SimCardObservationRuntime::PublishRecordIdentity → SimLoadSession::TryConsumeRead
- 替身　FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore
- 断言　EXPECT_EQ(module->FindBinding({1})->subscription, bound->subscription) | EXPECT_EQ(module->FindBinding({1})->bindingRevision, bound->bindingRevision) | EXPECT_EQ(fixture.simLive_.simStore_->simWrites_, 1u)
- 边界　真实 ICCID EF 传输、外部卡状态源和 Provider
- 断点　[`SimModule::ObserveCardApplication`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Iccid.ContradictoryEarlyReplyKeepsOriginalDeviceResponsibility`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L1541) · [`SimModule::ObserveCardApplication`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　ICCID 会话、加载与账户发现 / Contradictory Early Reply Keeps Original Device Responsibility。受控应用代次及 EF 命令证据
- 生产路径　SimModule::ObserveCardApplication → SimCardObservationRuntime::ObserveCardApplication → SimSessionRegistry::PublishApplicationSession ⇢ 后续输入/回执：SimModule::LoadIccid → SimEfRecordsRuntime::Load → SimLoadSession::AddMember → SimEfRecordsRuntime::Submit → SimCardCommandTransport::Submit → SimModule::AcceptIccidIoEvidence → SimModule::AcceptEfEvidence → SimCardCommandTransport::AcceptEvidence
- 替身　FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore
- 断言　EXPECT_EQ(fixture.simIo_->simCommands_.size(), 1u) | EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Quarantined)
- 边界　真实 ICCID EF 传输、外部卡状态源和 Provider
- 断点　[`SimModule::ObserveCardApplication`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Iccid.FailedAndMalformedRepliesCannotCreateBinding`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L1256) · [`SimModule::ObserveCardApplication`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　ICCID 会话、加载与账户发现 / Failed And Malformed Replies Cannot Create Binding。受控应用代次及 EF 命令证据
- 生产路径　SimModule::ObserveCardApplication → SimCardObservationRuntime::ObserveCardApplication → SimSessionRegistry::PublishApplicationSession ⇢ 后续输入/回执：SimModule::LoadIccid → SimEfRecordsRuntime::Load → SimLoadSession::AddMember → SimEfRecordsRuntime::Submit → SimCardCommandTransport::Submit → SimModule::AcceptIccidIoEvidence → SimModule::AcceptEfEvidence → SimCardCommandTransport::AcceptEvidence → SimEfRecordsRuntime::AcceptRead → SimLoadSession::TryConsumeRead
- 替身　FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore
- 断言　EXPECT_FALSE(module->ReadIccidRecords(*session)) | EXPECT_FALSE(module->FindBinding({1})) | EXPECT_EQ(fixture.simLive_.simStore_->simWrites_, 0u)
- 边界　真实 ICCID EF 传输、外部卡状态源和 Provider
- 断点　[`SimModule::ObserveCardApplication`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Iccid.FreshReadCanDiscoverAfterPriorMatchReleasesSameIdentity`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L1418) · [`SimModule::ObserveCardApplication`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　ICCID 会话、加载与账户发现 / Fresh Read Can Discover After Prior Match Releases Same Identity。受控应用代次及 EF 命令证据
- 生产路径　SimModule::ObserveCardApplication → SimCardObservationRuntime::ObserveCardApplication → SimSessionRegistry::PublishApplicationSession ⇢ 后续输入/回执：SimModule::LoadIccid → SimEfRecordsRuntime::Load → SimLoadSession::AddMember → SimEfRecordsRuntime::Submit → SimCardCommandTransport::Submit → SimModule::AcceptIccidIoEvidence → SimModule::AcceptEfEvidence → SimCardCommandTransport::AcceptEvidence → SimEfRecordsRuntime::AcceptRead → DecodeIccid → SimCardObservationRuntime::PublishRecordIdentity → SimLoadSession::TryConsumeRead
- 替身　FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore
- 断言　EXPECT_FALSE(module->FindBinding({1})) | EXPECT_TRUE(module->FindBinding({1})) | EXPECT_EQ(fixture.simLive_.simStore_->simWrites_, 1u)
- 边界　真实 ICCID EF 传输、外部卡状态源和 Provider
- 断点　[`SimModule::ObserveCardApplication`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Iccid.InlineRepliesRetainEachOriginalIoStep`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L1222) · [`SimModule::ObserveCardApplication`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　ICCID 会话、加载与账户发现 / Inline Replies Retain Each Original Io Step。受控应用代次及 EF 命令证据
- 生产路径　SimModule::ObserveCardApplication → SimCardObservationRuntime::ObserveCardApplication → SimSessionRegistry::PublishApplicationSession ⇢ 后续输入/回执：SimModule::LoadIccid → SimEfRecordsRuntime::Load → SimLoadSession::AddMember → SimEfRecordsRuntime::Submit → SimCardCommandTransport::Submit → SimModule::AcceptIccidIoEvidence → SimModule::AcceptEfEvidence → SimCardCommandTransport::AcceptEvidence → SimEfRecordsRuntime::AcceptRead → DecodeIccid → SimCardObservationRuntime::PublishRecordIdentity → SimLoadSession::TryConsumeRead
- 替身　FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore
- 断言　EXPECT_EQ(fixture.simIo_->simCommands_[1].first.step.request, *request) | EXPECT_TRUE(module->ReadIccidRecords(*session)) | EXPECT_EQ(fixture.simLive_.simStore_->simWrites_, 1u)
- 边界　真实 ICCID EF 传输、外部卡状态源和 Provider
- 断点　[`SimModule::ObserveCardApplication`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Iccid.LateProofAfterUnknownReadClosesResourceWithoutPublishing`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L1620) · [`SimModule::ObserveCardApplication`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　ICCID 会话、加载与账户发现 / Late Proof After Unknown Read Closes Resource Without Publishing。受控应用代次及 EF 命令证据
- 生产路径　SimModule::ObserveCardApplication → SimCardObservationRuntime::ObserveCardApplication → SimSessionRegistry::PublishApplicationSession ⇢ 后续输入/回执：SimModule::LoadIccid → SimEfRecordsRuntime::Load → SimLoadSession::AddMember → SimEfRecordsRuntime::Submit → SimCardCommandTransport::Submit → SimModule::AcceptIccidIoEvidence → SimModule::AcceptEfEvidence → SimCardCommandTransport::AcceptEvidence → SimEfRecordsRuntime::AcceptRead → SimLoadSession::TryConsumeRead
- 替身　FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore
- 断言　EXPECT_FALSE(module->ReadIccidRecords(*session)) | EXPECT_FALSE(module->FindBinding({1})) | EXPECT_EQ(fixture.simLive_.simStore_->simWrites_, 0u)
- 边界　真实 ICCID EF 传输、外部卡状态源和 Provider
- 断点　[`SimModule::ObserveCardApplication`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Iccid.PaddedEfRetainsIdentityAlreadyReadFromCardState`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L1465) · [`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　ICCID 会话、加载与账户发现 / Padded Ef Retains Identity Already Read From Card State。受控应用代次及 EF 命令证据
- 生产路径　SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimSessionRegistry::PublishVerifiedSession → SimTopologyService::DiscoverAccount → SimAssignmentService::PrepareAccountRoleFragment → SimTopologyService::ContinueDiscovery ⇢ 后续输入/回执：SimModule::LoadIccid → SimEfRecordsRuntime::Load → SimLoadSession::AddMember → SimEfRecordsRuntime::Submit → SimCardCommandTransport::Submit → SimModule::AcceptIccidIoEvidence → SimModule::AcceptEfEvidence → SimCardCommandTransport::AcceptEvidence → SimEfRecordsRuntime::AcceptRead → DecodeIccid → SimCardObservationRuntime::PublishRecordIdentity → SimLoadSession::TryConsumeRead
- 替身　FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore
- 断言　EXPECT_EQ(module->FindBinding({1})->subscription, bound->subscription) | EXPECT_EQ(module->FindBinding({1})->bindingRevision, bound->bindingRevision) | EXPECT_EQ(fixture.simLive_.simStore_->simWrites_, 1u)
- 边界　真实 ICCID EF 传输、外部卡状态源和 Provider
- 断点　[`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Iccid.PreIdentityApplicationReadsRawEfAndDiscoversOneAccount`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L1163) · [`SimModule::ObserveCardApplication`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　ICCID 会话、加载与账户发现 / Pre Identity Application Reads Raw Ef And Discovers One Account。只观察卡应用，不提供可信 ICCID；交付两阶段 EF 响应
- 生产路径　SimModule::ObserveCardApplication → SimCardObservationRuntime::ObserveCardApplication → SimSessionRegistry::PublishApplicationSession ⇢ 后续输入/回执：SimModule::LoadIccid → SimEfRecordsRuntime::Load → SimLoadSession::AddMember → SimEfRecordsRuntime::Submit → SimCardCommandTransport::Submit → SimModule::AcceptIccidIoEvidence → SimModule::AcceptEfEvidence → SimCardCommandTransport::AcceptEvidence → SimEfRecordsRuntime::AcceptRead → DecodeIccid → SimCardObservationRuntime::PublishRecordIdentity → SimLoadSession::TryConsumeRead → SimTopologyService::RegisterCardDiscoveryObservation → SimSessionRegistry::PublishVerifiedSession → SimTopologyService::DiscoverAccount
- 替身　FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore
- 断言　校验 GET RESPONSE/READ BINARY 的原请求关联、解码 ICCID、生产 Records 与 Binding、一次 Store 写入
- 边界　真实 ICCID EF 传输、外部卡状态源和 Provider
- 断点　[`SimModule::ObserveCardApplication`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimEfRecordsRuntime::Load`](../../card/records/ef_records_runtime.cpp) → [`SimLoadSession::AddMember`](../../card/records/load_session.cpp) → [`SimEfRecordsRuntime::AcceptRead`](../../card/records/ef_records_runtime.cpp) → [`SimLoadSession::TryConsumeRead`](../../card/records/load_session.cpp)

### `AF2Iccid.RefreshAfterGetResponseHandoffPreventsOldReadBinary`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L1346) · [`SimModule::ObserveCardApplication`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　ICCID 会话、加载与账户发现 / Refresh After Get Response Handoff Prevents Old Read Binary。受控应用代次及 EF 命令证据
- 生产路径　SimModule::ObserveCardApplication → SimCardObservationRuntime::ObserveCardApplication → SimSessionRegistry::PublishApplicationSession ⇢ 后续输入/回执：SimModule::LoadIccid → SimEfRecordsRuntime::Load → SimLoadSession::AddMember → SimEfRecordsRuntime::Submit → SimCardCommandTransport::Submit → SimModule::AcceptIccidIoEvidence → SimModule::AcceptEfEvidence → SimCardCommandTransport::AcceptEvidence
- 替身　FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore
- 断言　EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Available) | EXPECT_FALSE(module->ReadIccidRecords(*session)) | EXPECT_EQ(fixture.simLive_.simStore_->simWrites_, 0u)
- 边界　真实 ICCID EF 传输、外部卡状态源和 Provider
- 断点　[`SimModule::ObserveCardApplication`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Iccid.RefreshRejectsOldReadAndLeavesNeighbourRunning`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L1300) · [`SimModule::ObserveCardApplication`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　ICCID 会话、加载与账户发现 / Refresh Rejects Old Read And Leaves Neighbour Running。两个独立卡应用会话各接收 GET RESPONSE，刷新槽 1 后交付原 READ BINARY
- 生产路径　SimModule::ObserveCardApplication → SimCardObservationRuntime::ObserveCardApplication → SimSessionRegistry::PublishApplicationSession ⇢ 后续输入/回执：SimModule::LoadIccid → SimEfRecordsRuntime::Load → SimLoadSession::AddMember → SimEfRecordsRuntime::Submit → SimCardCommandTransport::Submit ⇢ 刷新使用 SimModule::RefreshIccid → SimEfRecordsRuntime::Refresh → SimLoadSession::InvalidateAffectedReadMembers ⇢ 原/邻槽/重载回执：SimModule::AcceptIccidIoEvidence → SimModule::AcceptEfEvidence → SimCardCommandTransport::AcceptEvidence → SimEfRecordsRuntime::AcceptRead → DecodeIccid → SimCardObservationRuntime::PublishRecordIdentity → SimLoadSession::TryConsumeRead → SimTopologyService::RegisterCardDiscoveryObservation → SimSessionRegistry::PublishVerifiedSession → SimTopologyService::DiscoverAccount
- 替身　FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore
- 断言　旧回执不发布 Records/Binding，邻槽完成，槽 1 重载后建立 Binding，Store 共写两次，Drain 完成
- 边界　真实 ICCID EF 传输、外部卡状态源和 Provider
- 断点　[`SimModule::ObserveCardApplication`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimEfRecordsRuntime::Load`](../../card/records/ef_records_runtime.cpp) → [`SimLoadSession::AddMember`](../../card/records/load_session.cpp) → [`SimEfRecordsRuntime::AcceptRead`](../../card/records/ef_records_runtime.cpp) → [`SimLoadSession::TryConsumeRead`](../../card/records/load_session.cpp)

### `AF2Iccid.RefreshRevokesOriginalProviderMatchBeforeItsWrite`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L1377) · [`SimModule::ObserveCardApplication`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　ICCID 会话、加载与账户发现 / Refresh Revokes Original Provider Match Before Its Write。受控应用代次及 EF 命令证据
- 生产路径　SimModule::ObserveCardApplication → SimCardObservationRuntime::ObserveCardApplication → SimSessionRegistry::PublishApplicationSession ⇢ 后续输入/回执：SimModule::LoadIccid → SimEfRecordsRuntime::Load → SimLoadSession::AddMember → SimEfRecordsRuntime::Submit → SimCardCommandTransport::Submit → SimModule::AcceptIccidIoEvidence → SimModule::AcceptEfEvidence → SimCardCommandTransport::AcceptEvidence → SimEfRecordsRuntime::AcceptRead → DecodeIccid → SimCardObservationRuntime::PublishRecordIdentity → SimLoadSession::TryConsumeRead
- 替身　FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore
- 断言　EXPECT_EQ(fixture.simLive_.simStore_->simWrites_, 0u) | EXPECT_TRUE(module->FindBinding({1})) | EXPECT_EQ(fixture.simLive_.simStore_->simWrites_, 1u)
- 边界　真实 ICCID EF 传输、外部卡状态源和 Provider
- 断点　[`SimModule::ObserveCardApplication`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Iccid.ReplacedApplicationCannotPublishOldIdentity`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L1578) · [`SimModule::ObserveCardApplication`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　ICCID 会话、加载与账户发现 / Replaced Application Cannot Publish Old Identity。受控应用代次及 EF 命令证据
- 生产路径　SimModule::ObserveCardApplication → SimCardObservationRuntime::ObserveCardApplication → SimSessionRegistry::PublishApplicationSession ⇢ 后续输入/回执：SimModule::LoadIccid → SimEfRecordsRuntime::Load → SimLoadSession::AddMember → SimEfRecordsRuntime::Submit → SimCardCommandTransport::Submit → SimModule::AcceptIccidIoEvidence → SimModule::AcceptEfEvidence → SimCardCommandTransport::AcceptEvidence → SimEfRecordsRuntime::AcceptRead → DecodeIccid → SimCardObservationRuntime::PublishRecordIdentity → SimLoadSession::TryConsumeRead
- 替身　FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore
- 断言　EXPECT_EQ(module->ReadIccidRecords(*replaced)->decimal, "8900000000000000002") | EXPECT_TRUE(module->FindBinding({1})) | EXPECT_EQ(fixture.simLive_.simStore_->simWrites_, 1u)
- 边界　真实 ICCID EF 传输、外部卡状态源和 Provider
- 断点　[`SimModule::ObserveCardApplication`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Iccid.StopRetainsOriginalGetResponseAndRejectsContinuation`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L1662) · [`SimModule::ObserveCardApplication`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　ICCID 会话、加载与账户发现 / Stop Retains Original Get Response And Rejects Continuation。受控应用代次及 EF 命令证据
- 生产路径　SimModule::ObserveCardApplication → SimCardObservationRuntime::ObserveCardApplication → SimSessionRegistry::PublishApplicationSession ⇢ 后续输入/回执：SimModule::LoadIccid → SimEfRecordsRuntime::Load → SimLoadSession::AddMember → SimEfRecordsRuntime::Submit → SimCardCommandTransport::Submit → SimModule::AcceptIccidIoEvidence → SimModule::AcceptEfEvidence → SimCardCommandTransport::AcceptEvidence
- 替身　FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore
- 断言　EXPECT_EQ(fixture.simIo_->simCommands_.size(), 1u) | EXPECT_EQ(fixture.simLive_.simStore_->simWrites_, 0u)
- 边界　真实 ICCID EF 传输、外部卡状态源和 Provider
- 断点　[`SimModule::ObserveCardApplication`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2ImsPreference.ConfirmedWriteAfterReplacementKeepsRawReturnWithoutAdvancingVersions`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L6352) · [`SimModule::SaveImsSwitch`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　IMS 偏好读写 / Confirmed Write After Replacement Keeps Raw Return Without Advancing Versions。受控账户绑定及 Provider 反馈
- 生产路径　SimModule::SaveImsSwitch → SimLegacyFacade::SaveImsSwitch → SimTopologyService::SaveImsPreference → SimTopologyService::UpdateMetadata ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
- 替身　FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort；FakeDiscoveryAccountStore → SimAccountStore
- 断言　EXPECT_EQ(module->ReadAccount({41})->fields.imsPreference, 0u) | EXPECT_EQ(module->ReadAccount({56})->fields.imsPreference, 0u) | EXPECT_EQ(f.simHost_->simAccountsChanged_, 0u)
- 边界　IMS 服务和真实产品 Provider
- 断点　[`SimModule::SaveImsSwitch`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2ImsPreference.FieldIsolationAndStopDuringOriginalWrite`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L6188) · [`SimModule::SaveImsSwitch`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　IMS 偏好读写 / Field Isolation And Stop During Original Write。受控账户绑定及 Provider 反馈
- 生产路径　SimModule::SaveImsSwitch → SimLegacyFacade::SaveImsSwitch → SimTopologyService::SaveImsPreference → SimTopologyService::UpdateMetadata ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
- 替身　FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort；FakeDiscoveryAccountStore → SimAccountStore
- 断言　EXPECT_EQ(provider->Writes().size(), independent ? 4u : 2u) | EXPECT_EQ(f.simHost_->simAccountsChanged_, independent ? 2u : 0u)
- 边界　IMS 服务和真实产品 Provider
- 断点　[`SimModule::SaveImsSwitch`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2ImsPreference.LegacyProviderContract`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L6088) · [`SimModule::SaveImsSwitch`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　IMS 偏好读写 / Legacy Provider Contract。受控账户绑定及 Provider 反馈
- 生产路径　SimModule::SaveImsSwitch → SimLegacyFacade::SaveImsSwitch → SimTopologyService::SaveImsPreference → SimTopologyService::UpdateMetadata ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
- 替身　FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort；FakeDiscoveryAccountStore → SimAccountStore
- 断言　EXPECT_EQ(std::get<int32_t>(writes[3].simValue_), 123) | EXPECT_EQ(module->ReadAccount({41})->fields.imsPreference, 3u) | EXPECT_EQ(f.simHost_->simAccountsChanged_, 0u)
- 边界　IMS 服务和真实产品 Provider
- 断点　[`SimModule::SaveImsSwitch`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2ImsPreference.LiveDualSimSavesAndQueriesProviderPreference`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L6019) · [`SimModule::SaveImsSwitch`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　IMS 偏好读写 / Live Dual Sim Saves And Queries Provider Preference。受控账户绑定及 Provider 反馈
- 生产路径　SimModule::SaveImsSwitch → SimLegacyFacade::SaveImsSwitch → SimTopologyService::SaveImsPreference → SimTopologyService::UpdateMetadata ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
- 替身　FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort；FakeDiscoveryAccountStore → SimAccountStore
- 断言　EXPECT_TRUE(f.simHost_->simCalls_.empty()) | EXPECT_EQ(f.simHost_->simAccountsChanged_, 0u) | EXPECT_EQ(f.simLive_.simInput_.simRadio_->simCommands_, 0u)
- 边界　IMS 服务和真实产品 Provider
- 断点　[`SimModule::SaveImsSwitch`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2ImsPreference.MissingBindingDoesNotAddressEmptyIccid`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L6151) · [`SimModule::SaveImsSwitch`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　IMS 偏好读写 / Missing Binding Does Not Address Empty Iccid。受控账户绑定及 Provider 反馈
- 生产路径　SimModule::SaveImsSwitch → SimLegacyFacade::SaveImsSwitch → SimTopologyService::SaveImsPreference → SimTopologyService::UpdateMetadata ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
- 替身　FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort；FakeDiscoveryAccountStore → SimAccountStore
- 断言　ASSERT_FALSE(module->FindBinding({0})) | EXPECT_TRUE(provider->Writes().empty())
- 边界　IMS 服务和真实产品 Provider
- 断点　[`SimModule::SaveImsSwitch`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2ImsPreference.ReplacementDuringQueryKeepsOriginalIccidAndOpenCall`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L6244) · [`SimModule::SaveImsSwitch`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　IMS 偏好读写 / Replacement During Query Keeps Original Iccid And Open Call。受控账户绑定及 Provider 反馈
- 生产路径　SimModule::SaveImsSwitch → SimLegacyFacade::SaveImsSwitch → SimTopologyService::SaveImsPreference → SimTopologyService::UpdateMetadata ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
- 替身　FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort；FakeDiscoveryAccountStore → SimAccountStore
- 断言　EXPECT_EQ(running.get(), std::make_pair(0, 23)) | EXPECT_EQ(provider->Reads(), (std::vector<std::string> {kRaw1, replacementIccid})) | EXPECT_EQ(f.simHost_->simAccountsChanged_, 0u)
- 边界　IMS 服务和真实产品 Provider
- 断点　[`SimModule::SaveImsSwitch`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2ImsPreference.UnknownKeepsTheExactOriginalWriteUntilEvidenceAfterStop`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L6302) · [`SimModule::SaveImsSwitch`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　IMS 偏好读写 / Unknown Keeps The Exact Original Write Until Evidence After Stop。受控账户绑定及 Provider 反馈
- 生产路径　SimModule::SaveImsSwitch → SimLegacyFacade::SaveImsSwitch → SimTopologyService::SaveImsPreference → SimTopologyService::UpdateMetadata ⇢ 后续输入/回执：SimModule::ReconcileAccountMetadata → SimModule::StopAcceptingAndDrain
- 替身　FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort；FakeDiscoveryAccountStore → SimAccountStore
- 断言　EXPECT_EQ(module->ReadAccount({41})->fields.imsPreference, 0u) | EXPECT_EQ(module->ReadAccount({56})->fields.imsPreference, 0u) | EXPECT_EQ(f.simHost_->simAccountsChanged_, 0u)
- 边界　IMS 服务和真实产品 Provider
- 断点　[`SimModule::SaveImsSwitch`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Imsi.ImsiRecordsValueContract`

[测试源码](../cases/target/card/records/imsi_records_test.cpp#L160) · [`SimModule::ObserveCardApplication`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　IMSI Records / Imsi Records Value Contract。USIM 卡应用会话收到多组 IMSI EF，命令由 FakeEfIoPort 原样记录
- 生产路径　SimModule::ObserveCardApplication → SimCardObservationRuntime::ObserveCardApplication → SimSessionRegistry::PublishApplicationSession ⇢ 后续输入/回执：SimModule::LoadImsi → SimEfRecordsRuntime::Load → SimLoadSession::AddMember → SimEfRecordsRuntime::Submit → SimCardCommandTransport::Submit → SimModule::AcceptImsiIoEvidence → SimModule::AcceptEfEvidence → SimCardCommandTransport::AcceptEvidence → SimEfRecordsRuntime::AcceptRead → DecodeImsi → SimLoadSession::TryConsumeRead
- 替身　FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore（发现负控）
- 断言　IMSI/MCC/MNC 读取正确，ICCID/GID1 通道拒绝 IMSI 回执，无 Account 发现和 Binding
- 边界　真实 SIM EF、产品消息交付
- 断点　[`SimModule::ObserveCardApplication`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimEfRecordsRuntime::Load`](../../card/records/ef_records_runtime.cpp) → [`SimLoadSession::AddMember`](../../card/records/load_session.cpp) → [`SimEfRecordsRuntime::AcceptRead`](../../card/records/ef_records_runtime.cpp) → [`SimLoadSession::TryConsumeRead`](../../card/records/load_session.cpp)

### `AF2Imsi.RefreshInvalidatesOnlyImsiAndRetainsOriginalInFlightResource`

[测试源码](../cases/target/card/records/imsi_records_test.cpp#L237) · [`SimModule::ObserveCardApplication`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　IMSI Records / Refresh Invalidates Only Imsi And Retains Original In Flight Resource。模拟 SIM/USIM 应用会话和 EF 响应
- 生产路径　SimModule::ObserveCardApplication → SimCardObservationRuntime::ObserveCardApplication → SimSessionRegistry::PublishApplicationSession ⇢ 后续输入/回执：SimModule::LoadImsi → SimEfRecordsRuntime::Load → SimLoadSession::AddMember → SimEfRecordsRuntime::Submit → SimCardCommandTransport::Submit → SimModule::AcceptImsiIoEvidence → SimModule::AcceptEfEvidence → SimCardCommandTransport::AcceptEvidence → SimEfRecordsRuntime::AcceptRead → SimLoadSession::TryConsumeRead
- 替身　FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore（发现负控）
- 断言　EXPECT_EQ(currentBinding->subscription, binding->subscription) | EXPECT_EQ(currentBinding->bindingRevision, binding->bindingRevision) | EXPECT_EQ(fixture.discoveryCalls(), (std::pair {1u, 1u}))
- 边界　真实 SIM EF、产品消息交付
- 断点　[`SimModule::ObserveCardApplication`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Imsi.RejectsMalformedLengthsDigitsTypeParityAndPadding`

[测试源码](../cases/target/card/records/imsi_records_test.cpp#L189) · [`SimModule::ObserveCardApplication`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　IMSI Records / Rejects Malformed Lengths Digits Type Parity And Padding。模拟 SIM/USIM 应用会话和 EF 响应
- 生产路径　SimModule::ObserveCardApplication → SimCardObservationRuntime::ObserveCardApplication → SimSessionRegistry::PublishApplicationSession ⇢ 后续输入/回执：SimModule::LoadImsi → SimEfRecordsRuntime::Load → SimLoadSession::AddMember → SimEfRecordsRuntime::Submit → SimCardCommandTransport::Submit → SimModule::AcceptImsiIoEvidence → SimModule::AcceptEfEvidence → SimCardCommandTransport::AcceptEvidence → SimEfRecordsRuntime::AcceptRead → SimLoadSession::TryConsumeRead
- 替身　FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore（发现负控）
- 断言　EXPECT_FALSE(module->ReadImsiRecords(*session)) | EXPECT_EQ(module->ReadImsiRecords(*session), "001012") | EXPECT_EQ(fixture.discoveryCalls(), (std::pair {0u, 0u}))
- 边界　真实 SIM EF、产品消息交付
- 断点　[`SimModule::ObserveCardApplication`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Imsi.ReplacementAndStopKeepTransportEvidenceOnOriginalSession`

[测试源码](../cases/target/card/records/imsi_records_test.cpp#L297) · [`SimModule::ObserveCardApplication`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　IMSI Records / Replacement And Stop Keep Transport Evidence On Original Session。模拟 SIM/USIM 应用会话和 EF 响应
- 生产路径　SimModule::ObserveCardApplication → SimCardObservationRuntime::ObserveCardApplication → SimSessionRegistry::PublishApplicationSession ⇢ 后续输入/回执：SimModule::LoadImsi → SimEfRecordsRuntime::Load → SimLoadSession::AddMember → SimEfRecordsRuntime::Submit → SimCardCommandTransport::Submit → SimModule::AcceptImsiIoEvidence → SimModule::AcceptEfEvidence → SimCardCommandTransport::AcceptEvidence → SimEfRecordsRuntime::AcceptRead → SimLoadSession::TryConsumeRead
- 替身　FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore（发现负控）
- 断言　EXPECT_FALSE(module->ReadImsiRecords(*original)) | EXPECT_FALSE(module->ReadImsiRecords(*replacement)) | EXPECT_EQ(fixture.discoveryCalls(), (std::pair {0u, 0u}))
- 边界　真实 SIM EF、产品消息交付
- 断点　[`SimModule::ObserveCardApplication`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Module.AlreadyPrimaryUsesLiveModemMappingAfterEndpointRemap`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L317) · [`SimModule::StartPrimarySwitch`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　Host 装配与生命周期 / Already Primary Uses Live Modem Mapping After Endpoint Remap。通过 Factory 注入双槽目录和可控端口
- 生产路径　SimModule::StartPrimarySwitch → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
- 替身　StubRejectingAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(input.simCompletion_->simResults_, (std::vector<int32_t> {0, -1})) | EXPECT_EQ(input.simRadio_->simCommands_, 0u) | EXPECT_EQ(module->ReadAssignment().lastPrimary, SimSlotId {0})
- 边界　产品 Core/SA 组装、真实调度/存储/RIL
- 断点　[`SimModule::StartPrimarySwitch`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Module.ConcurrentStopDuringCompletionSealsOldEntryAndKeepsOriginalFrame`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L624) · [`SimModule::StartPrimarySwitch`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　Host 装配与生命周期 / Concurrent Stop During Completion Seals Old Entry And Keeps Original Frame。通过 Factory 注入双槽目录和可控端口
- 生产路径　SimModule::StartPrimarySwitch → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
- 替身　StubRejectingAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_FALSE(module->StartPrimarySwitch(command)) | EXPECT_FALSE(module->ReadPrimaryProjectionReceipt()) | EXPECT_EQ(input.simCompletion_->simResults_, std::vector<int32_t> {0})
- 边界　产品 Core/SA 组装、真实调度/存储/RIL
- 断点　[`SimModule::StartPrimarySwitch`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Module.DeviceBranchesAreRejectedBeforeAnyWriteOrCommand`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L590) · [`SimModule::StartPrimarySwitch`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　Host 装配与生命周期 / Device Branches Are Rejected Before Any Write Or Command。通过 Factory 注入双槽目录和可控端口
- 生产路径　SimModule::StartPrimarySwitch → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
- 替身　StubRejectingAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(input.simParameters_->simWrites_.empty()) | EXPECT_EQ(input.simRadio_->simCommands_, 0u) | EXPECT_EQ(input.simCompletion_->simResults_, std::vector<int32_t> {-1})
- 边界　产品 Core/SA 组装、真实调度/存储/RIL
- 断点　[`SimModule::StartPrimarySwitch`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Module.FactoryPublishesRealTopologyAndRunsC0`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L275) · [`CreateCoreSimModule`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　Host 装配与生命周期 / Factory Publishes Real Topology And Runs C0。通过 Factory 注入双槽目录和可控端口
- 生产路径　CreateCoreSimModule ⇢ 后续输入/回执：SimModule::StartPrimarySwitch → SimModule::StopAcceptingAndDrain
- 替身　StubRejectingAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(module->ReadAssignment().lastData, SimSlotId {1}) | EXPECT_EQ(input.simCompletion_->simResults_, std::vector<int32_t> {0}) | EXPECT_EQ(input.simRadio_->simCommands_, 0u)
- 边界　产品 Core/SA 组装、真实调度/存储/RIL
- 断点　[`CreateCoreSimModule`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Module.MissingPortAndBadEvidenceNeverPublishAndReleasePartialGraph`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L523) · [`CreateCoreSimModule`](../../infrastructure/assembly/sim_module_factory.cpp) · component_integration · sim_test_target_host

- 业务与输入　Host 装配与生命周期 / Missing Port And Bad Evidence Never Publish And Release Partial Graph。通过 Factory 注入双槽目录和可控端口
- 生产路径　CreateCoreSimModule
- 替身　StubRejectingAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(std::get<SimModuleInitFailure>(CreateCoreSimModule(std::move(ports), input.catalog, {})).stage, Stage::InitializeResources) | EXPECT_EQ(std::get<SimModuleInitFailure>(CreateCoreSimModule(std::move(ports), input.catalog, accounts)).stage, Stage::SeedAccount) | EXPECT_TRUE(input.simParameters_->simWrites_.empty())
- 边界　Factory 失败路径无可用 SimModule；产品 Core/SA 组装及真实依赖不可用
- 断点　[`CreateCoreSimModule`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Module.RemapRetiresOnlyTheNotifiedCard`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L2414) · [`SimModule::NotifySimSlotsMapping`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　外部换槽通知只撤销原卡在位状态和绑定，重复通知返回无卡。两卡已绑定，宿主接受 Manager 调用
- 生产路径　SimModule::NotifySimSlotsMapping → SimCardObservationRuntime::NotifySimSlotsMapping → SimTopologyService::AcceptCardSessionInvalidation ⇢ SimTopologyService::ForgetRemappedSlot
- 替身　RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；StubRejectingAccountStore → SimAccountStore
- 断言　通知成功、缺卡状态、邻槽绑定、重复通知及无效槽错误
- 边界　不验证设备实际换槽、跨进程广播与真实写库
- 断点　[`SimModule::NotifySimSlotsMapping`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Module.SharedResourceAllowsOnlyOneCompetingOwner`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L718) · [`SimResourceBarrier::Acquire`](../../device/resource/resource_barrier.cpp) · component_integration · sim_test_target_host

- 业务与输入　Host 装配与生命周期 / Shared Resource Allows Only One Competing Owner。通过 Factory 注入双槽目录和可控端口
- 生产路径　SimResourceBarrier::Acquire ⇢ 后续输入/回执：SimResourceBarrier::AcceptInitialRecoveryEvidence
- 替身　无
- 断言　ASSERT_TRUE(other) | EXPECT_TRUE(barrier.CancelConfirmedNotSent(*other)) | EXPECT_TRUE(barrier.CancelConfirmedNotSent(radioLease ? *radioLease : *cardLease))
- 边界　独立生产组件规则；完整 SimModule 与真实宿主调用
- 断点　[`SimResourceBarrier::Acquire`](../../device/resource/resource_barrier.cpp)

### `AF2Module.StopClaimsOwnerSealOnceWhenAcceptedPostThrows`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L489) · [`SimModule::StopAcceptingAndDrain`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　Host 装配与生命周期 / Stop Claims Owner Seal Once When Accepted Post Throws。通过 Factory 注入双槽目录和可控端口
- 生产路径　SimModule::StopAcceptingAndDrain
- 替身　StubRejectingAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(module->StopAcceptingAndDrain(), Drain::Drained) | EXPECT_EQ(input.simDispatch_->seals, 1u) | EXPECT_EQ(input.simDispatch_->cancels, 1u)
- 边界　产品 Core/SA 组装、真实调度/存储/RIL
- 断点　[`SimModule::StopAcceptingAndDrain`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Module.StopRetainsAcknowledgedSchedulerSealWhenRadioAuditFails`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L390) · [`SimModule::StopAcceptingAndDrain`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　Host 装配与生命周期 / Stop Retains Acknowledged Scheduler Seal When Radio Audit Fails。通过 Factory 注入双槽目录和可控端口
- 生产路径　SimModule::StopAcceptingAndDrain
- 替身　StubRejectingAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(input.simDispatch_->cancels, 0u) | EXPECT_EQ(module->StopAcceptingAndDrain(), Drain::Drained) | EXPECT_EQ(input.simDispatch_->cancels, 1u)
- 边界　产品 Core/SA 组装、真实调度/存储/RIL
- 断点　[`SimModule::StopAcceptingAndDrain`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Module.StopRetriesAReportedSchedulerSealFailureBeforePostingOwnerClose`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L353) · [`SimModule::StopAcceptingAndDrain`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　Host 装配与生命周期 / Stop Retries A Reported Scheduler Seal Failure Before Posting Owner Close。通过 Factory 注入双槽目录和可控端口
- 生产路径　SimModule::StopAcceptingAndDrain ⇢ 后续输入/回执：SimModule::StartPrimarySwitch
- 替身　StubRejectingAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(input.simDispatch_->PendingOwnerTasks(), 1u) | EXPECT_EQ(module->StopAcceptingAndDrain(), Drain::Drained) | EXPECT_EQ(input.simDispatch_->cancels, 1u)
- 边界　产品 Core/SA 组装、真实调度/存储/RIL
- 断点　[`SimModule::StopAcceptingAndDrain`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Module.StopRetriesFailedCancellationFromDeferredOwnerSeal`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L452) · [`SimModule::StopAcceptingAndDrain`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　Host 装配与生命周期 / Stop Retries Failed Cancellation From Deferred Owner Seal。通过 Factory 注入双槽目录和可控端口
- 生产路径　SimModule::StopAcceptingAndDrain
- 替身　StubRejectingAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(input.simDispatch_->PendingOwnerTasks(), 1u) | EXPECT_EQ(module->StopAcceptingAndDrain(), Drain::Drained) | EXPECT_EQ(input.simDispatch_->cancels, 1u)
- 边界　产品 Core/SA 组装、真实调度/存储/RIL
- 断点　[`SimModule::StopAcceptingAndDrain`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Module.StopRetriesUnpostedOwnerSealAfterDispatchException`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L421) · [`SimModule::StopAcceptingAndDrain`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　Host 装配与生命周期 / Stop Retries Unposted Owner Seal After Dispatch Exception。通过 Factory 注入双槽目录和可控端口
- 生产路径　SimModule::StopAcceptingAndDrain
- 替身　StubRejectingAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(input.simDispatch_->cancels, 0u) | EXPECT_EQ(module->StopAcceptingAndDrain(), Drain::Drained) | EXPECT_EQ(input.simDispatch_->cancels, 1u)
- 边界　产品 Core/SA 组装、真实调度/存储/RIL
- 断点　[`SimModule::StopAcceptingAndDrain`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Module.UnknownParameterEffectRetainsOriginalResponsibility`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L676) · [`SimModule::StartPrimarySwitch`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　Host 装配与生命周期 / Unknown Parameter Effect Retains Original Responsibility。通过 Factory 注入双槽目录和可控端口
- 生产路径　SimModule::StartPrimarySwitch → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
- 替身　StubRejectingAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(input.simCompletion_->simResults_.empty()) | EXPECT_FALSE(module->StartPrimarySwitch(Command(*binding))) | EXPECT_TRUE(*retained)
- 边界　产品 Core/SA 组装、真实调度/存储/RIL
- 断点　[`SimModule::StartPrimarySwitch`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Primary.CompletedLegacyParameterErrorsReturnSuccessAndRetainOnlyIndeterminateEffects`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L4749) · [`SimModule::SetPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　Primary 兼容入口与原请求完成 / Completed Legacy Parameter Errors Return Success And Retain Only Indeterminate Effects。双槽绑定和可控 Radio/参数/调用者条件
- 生产路径　SimModule::SetPrimarySlotId → SimLegacyFacade::SetPrimarySlotId → SimTopologyService::ReadPrimaryTarget → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::InvalidateVerifiedCard → SimModule::StopAcceptingAndDrain → SimModule::ReconcilePrimaryParameter
- 替身　RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_FALSE(f.simLive_.simModule_->ReadPrimaryProjectionReceipt()) | EXPECT_EQ(parameters.simWrites_.size(), 4u) | EXPECT_EQ(f.simHost_->simAccountsChanged_, 1u)
- 边界　产品 IPC/权限、真实 Radio/参数和系统通知交付
- 断点　[`SimModule::SetPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Primary.DedicatedSwitchAwaitsOriginalCompletionThroughFormalModule`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L3336) · [`SimModule::SetPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　Primary 兼容入口与原请求完成 / Dedicated Switch Awaits Original Completion Through Formal Module。双槽绑定和可控 Radio/参数/调用者条件
- 生产路径　SimModule::SetPrimarySlotId → SimLegacyFacade::SetPrimarySlotId → SimTopologyService::ReadPrimaryTarget → SimAssignmentService::StartPrimarySwitch → PlanPrimarySwitch → SimAssignmentService::SubmitRadioOutsideCommit → SimResourceRadioRuntime::SwitchPrimaryRadio ⇢ 后续输入/回执：SimModule::AcceptRadioDeviceResult → SimResourceRadioRuntime::AcceptDeviceResult → SimAssignmentService::AcceptRadioStep
- 替身　RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeLegacyPrimaryWaitPort → SimLegacyPrimaryWaitPort（同步调用）
- 断言　EXPECT_EQ(module->ReadAssignment().lastPrimary, SimSlotId {1}) | EXPECT_EQ(module->ReadAssignment().lastData, SimSlotId {1}) | EXPECT_FALSE(module->AcceptRadioDeviceResult(reply))
- 边界　产品 IPC/权限、真实 Radio/参数和系统通知交付
- 断点　[`SimModule::SetPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) → [`SimResourceRadioRuntime::SwitchPrimaryRadio`](../../device/resource/resource_radio_runtime.cpp) → [`SimResourceRadioRuntime::AcceptDeviceResult`](../../device/resource/resource_radio_runtime.cpp) → [`SimAssignmentService::AcceptRadioStep`](../../role_assignment/assignment_service.cpp)

### `AF2Primary.EntryPreservesPermissionSlotAndMissingBindingOrder`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L4565) · [`SimModule::SetPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　Primary 兼容入口与原请求完成 / Entry Preserves Permission Slot And Missing Binding Order。双槽绑定和可控 Radio/参数/调用者条件
- 生产路径　SimModule::SetPrimarySlotId → SimLegacyFacade::SetPrimarySlotId ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
- 替身　RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(f.simLive_.simInput_.simParameters_->simWrites_.empty()) | EXPECT_EQ(f.simHost_->simAccountsChanged_, 0u) | EXPECT_TRUE(f.simHost_->simCalls_.empty())
- 边界　产品 IPC/权限、真实 Radio/参数和系统通知交付
- 断点　[`SimModule::SetPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Primary.FormalC1BackgroundSuccessNotifiesOnceAfterOriginalCallerFails`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L3179) · [`SimModule::SetPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　Primary 兼容入口与原请求完成 / Formal C1 Background Success Notifies Once After Original Caller Fails。双槽绑定和可控 Radio/参数/调用者条件
- 生产路径　SimModule::SetPrimarySlotId → SimLegacyFacade::SetPrimarySlotId → SimTopologyService::ReadPrimaryTarget → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::AcceptRadioDeviceResult → SimModule::StopAcceptingAndDrain
- 替身　RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeLegacyPrimaryWaitPort → SimLegacyPrimaryWaitPort（同步调用）
- 断言　EXPECT_EQ(fixture.simHost_->simAccountsChanged_, 1u) | EXPECT_EQ(module->ReadAssignment().lastPrimary, SimSlotId {1}) | EXPECT_EQ(module->ReadAssignment().lastData, SimSlotId {1})
- 边界　产品 IPC/权限、真实 Radio/参数和系统通知交付
- 断点　[`SimModule::SetPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Primary.FormalC1CompleteReceiptedBeforeTimeoutStillAcceptsOriginalWholeRoundProof`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L3003) · [`SimModule::StartPrimarySwitch`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　Primary 兼容入口与原请求完成 / Formal C1 Complete Receipted Before Timeout Still Accepts Original Whole Round Proof。双槽绑定和可控 Radio/参数/调用者条件
- 生产路径　SimModule::StartPrimarySwitch → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::AcceptRadioDeviceResult → SimModule::AcceptPrimarySwitchTimeout → SimModule::StopAcceptingAndDrain → SimModule::AcceptRadioProtocolRoundRecovery
- 替身　RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeLegacyPrimaryWaitPort → SimLegacyPrimaryWaitPort（同步调用）
- 断言　EXPECT_TRUE(pending.simAssignment_.primary.front().deviceEnded) | EXPECT_EQ(input.simCompletion_->simResults_, std::vector<int32_t> {OHOS::Telephony::TELEPHONY_ERR_LOCAL_PTR_NULL}) | EXPECT_TRUE(module->ReadCloseReceipt().simRadio_.endedRounds.empty())
- 边界　产品 IPC/权限、真实 Radio/参数和系统通知交付
- 断点　[`SimModule::StartPrimarySwitch`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Primary.FormalC1LateFailedCompleteDoesNotConsumeWholeRoundRecovery`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L2949) · [`SimModule::StartPrimarySwitch`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　Primary 兼容入口与原请求完成 / Formal C1 Late Failed Complete Does Not Consume Whole Round Recovery。双槽绑定和可控 Radio/参数/调用者条件
- 生产路径　SimModule::StartPrimarySwitch → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::AcceptRadioDeviceResult → SimModule::AcceptPrimarySwitchTimeout → SimModule::StopAcceptingAndDrain → SimModule::AcceptRadioProtocolRoundRecovery
- 替身　RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeLegacyPrimaryWaitPort → SimLegacyPrimaryWaitPort（同步调用）
- 断言　ASSERT_EQ(sent.phase, 4u) | EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Quarantined) | EXPECT_EQ(input.simCompletion_->simResults_, std::vector<int32_t> {OHOS::Telephony::TELEPHONY_ERR_LOCAL_PTR_NULL})
- 边界　产品 IPC/权限、真实 Radio/参数和系统通知交付
- 断点　[`SimModule::StartPrimarySwitch`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Primary.FormalC1PartialUpdateAfterStopRetainsWholeRoundAndRepublishesOriginalReceipt`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L2775) · [`SimModule::StartPrimarySwitch`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　Primary 兼容入口与原请求完成 / Formal C1 Partial Update After Stop Retains Whole Round And Republishes Original Receipt。双槽绑定和可控 Radio/参数/调用者条件
- 生产路径　SimModule::StartPrimarySwitch → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain → SimModule::AcceptRadioProtocolRoundRecovery → SimModule::AcceptRadioDeviceResult
- 替身　RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeLegacyPrimaryWaitPort → SimLegacyPrimaryWaitPort（同步调用）
- 断言　EXPECT_TRUE(input.simCompletion_->simResults_.empty()) | EXPECT_EQ(input.simCompletion_->simResults_, std::vector<int32_t> {OHOS::Telephony::TELEPHONY_ERR_LOCAL_PTR_NULL}) | EXPECT_FALSE(module->AcceptRadioDeviceResult(update))
- 边界　产品 IPC/权限、真实 Radio/参数和系统通知交付
- 断点　[`SimModule::StartPrimarySwitch`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Primary.FormalC1ProtocolDeadlineCannotConsumeTheOriginalStoreRestore`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L3268) · [`SimModule::SetPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　Primary 兼容入口与原请求完成 / Formal C1 Protocol Deadline Cannot Consume The Original Store Restore。双槽绑定和可控 Radio/参数/调用者条件
- 生产路径　SimModule::SetPrimarySlotId → SimLegacyFacade::SetPrimarySlotId → SimTopologyService::ReadPrimaryTarget → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::AcceptRadioDeviceResult → SimModule::StopAcceptingAndDrain
- 替身　RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeLegacyPrimaryWaitPort → SimLegacyPrimaryWaitPort（同步调用）
- 断言　EXPECT_TRUE(module->AcceptRadioDeviceResult(reply)) | EXPECT_TRUE(module->AcceptRadioDeviceResult(fixture.ReplyAt(6))) | EXPECT_EQ(fixture.simHost_->simAccountsChanged_, 0u)
- 边界　产品 IPC/权限、真实 Radio/参数和系统通知交付
- 断点　[`SimModule::SetPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Primary.FormalC1RecoveryProtectsOriginalStoreReceiptUntilCompletion`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L2887) · [`SimModule::StartPrimarySwitch`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　Primary 兼容入口与原请求完成 / Formal C1 Recovery Protects Original Store Receipt Until Completion。双槽绑定和可控 Radio/参数/调用者条件
- 生产路径　SimModule::StartPrimarySwitch → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain → SimModule::AcceptRadioDeviceResult → SimModule::ReconcilePrimaryParameter → SimModule::AcceptRadioProtocolRoundRecovery
- 替身　RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeLegacyPrimaryWaitPort → SimLegacyPrimaryWaitPort（同步调用）
- 断言　EXPECT_EQ(input.simCompletion_->simResults_, std::vector<int32_t> {OHOS::Telephony::TELEPHONY_ERR_LOCAL_PTR_NULL}) | EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Available) | EXPECT_EQ(input.simCompletion_->simResults_.size(), 1u)
- 边界　产品 IPC/权限、真实 Radio/参数和系统通知交付
- 断点　[`SimModule::StartPrimarySwitch`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Primary.FormalC1RejectedRetryLeavesConfirmedOriginalRoundDrained`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L3233) · [`SimModule::SetPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　Primary 兼容入口与原请求完成 / Formal C1 Rejected Retry Leaves Confirmed Original Round Drained。双槽绑定和可控 Radio/参数/调用者条件
- 生产路径　SimModule::SetPrimarySlotId → SimLegacyFacade::SetPrimarySlotId → SimTopologyService::ReadPrimaryTarget → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
- 替身　RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeLegacyPrimaryWaitPort → SimLegacyPrimaryWaitPort（同步调用）
- 断言　EXPECT_EQ(fixture.simInput_.simDispatch_->Audit().scheduled, 1u) | EXPECT_EQ(fixture.simInput_.simRadio_->simHistory_.size(), 4u) | EXPECT_EQ(fixture.simHost_->simAccountsChanged_, 0u)
- 边界　产品 IPC/权限、真实 Radio/参数和系统通知交付
- 断点　[`SimModule::SetPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Primary.FormalC1RetainsSharedCardResourceAcrossOwnerStageGaps`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L2492) · [`SimModule::SetPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　Primary 兼容入口与原请求完成 / Formal C1 Retains Shared Card Resource Across Owner Stage Gaps。双槽绑定和可控 Radio/参数/调用者条件
- 生产路径　SimModule::SetPrimarySlotId → SimLegacyFacade::SetPrimarySlotId → SimTopologyService::ReadPrimaryTarget → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::RefreshIccid → SimModule::AcceptIccidIoEvidence → SimModule::AcceptRadioDeviceResult → SimModule::StopAcceptingAndDrain
- 替身　RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeLegacyPrimaryWaitPort → SimLegacyPrimaryWaitPort（同步调用）
- 断言　EXPECT_EQ(module->ReadPrimaryResourceState(), phase == 4 ? SimResourceState::Available : SimResourceState::InFlight) | EXPECT_EQ(iccid->simCommands_.size(), before + (phase == 4 ? 1 : 0)) | ASSERT_EQ(iccid->simCommands_.size(), independentBefore + 1)
- 边界　产品 IPC/权限、真实 Radio/参数和系统通知交付
- 断点　[`SimModule::SetPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Primary.FormalC1StopAfterUpdateStillCompletesOriginalRound`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L2613) · [`SimModule::StartPrimarySwitch`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　主卡切换在 UPDATE 完成后停止，原轮仍向全部 modem 发送 COMPLETE。双槽已绑定，两条 UPDATE 已收到设备回包但 Assignment 尚未消费
- 生产路径　SimModule::StartPrimarySwitch → SimAssignmentService::StartPrimarySwitch ⇢ SimModule::AcceptRadioDeviceResult → SimModule::StopAcceptingAndDrain → SimModule::AcceptRadioDeviceResult
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRadioOwnerDispatchPort
- 断言　Stop 后不接收新业务；保持原会话与成员完成 COMPLETE；最后一条回执后才归还资源
- 边界　Host 真实 Assignment 与 Device 链路，整轮设备结束凭据由平台替身提供
- 断点　[`SimModule::StartPrimarySwitch`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimAssignmentService::ConsumeProtocolPhaseResult`](../../role_assignment/assignment_service.cpp) → [`SimResourceRadioRuntime::CompletePhase`](../../device/resource/resource_radio_runtime.cpp)

### `AF2Primary.FormalC1StopBeforeCheckOwnerConsumptionRequiresOriginalWholeRoundEvidence`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L2552) · [`SimModule::StartPrimarySwitch`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　Primary 兼容入口与原请求完成 / Formal C1 Stop Before Check Owner Consumption Requires Original Whole Round Evidence。双槽绑定和可控 Radio/参数/调用者条件
- 生产路径　SimModule::StartPrimarySwitch → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::AcceptRadioDeviceResult → SimModule::StopAcceptingAndDrain → SimModule::AcceptRadioProtocolRoundRecovery
- 替身　RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeLegacyPrimaryWaitPort → SimLegacyPrimaryWaitPort（同步调用）
- 断言　EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Available) | EXPECT_TRUE(input.simCompletion_->simResults_.empty()) | EXPECT_EQ(input.simCompletion_->simResults_, std::vector<int32_t> {OHOS::Telephony::TELEPHONY_ERR_LOCAL_PTR_NULL})
- 边界　产品 IPC/权限、真实 Radio/参数和系统通知交付
- 断点　[`SimModule::StartPrimarySwitch`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Primary.FormalC1StopBeforeFirstUpdatePermitRecoversTheOriginalCheck`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L2724) · [`SimModule::StartPrimarySwitch`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　Primary 兼容入口与原请求完成 / Formal C1 Stop Before First Update Permit Recovers The Original Check。双槽绑定和可控 Radio/参数/调用者条件
- 生产路径　SimModule::StartPrimarySwitch → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain → SimModule::AcceptRadioProtocolRoundRecovery → SimModule::AcceptRadioDeviceResult
- 替身　RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeLegacyPrimaryWaitPort → SimLegacyPrimaryWaitPort（同步调用）
- 断言　ASSERT_TRUE(module->AcceptRadioDeviceResult(fixture.ReplyAt(0))) | ASSERT_TRUE(module->AcceptRadioDeviceResult(fixture.ReplyAt(1))) | EXPECT_EQ(input.simCompletion_->simResults_, std::vector<int32_t> {OHOS::Telephony::TELEPHONY_ERR_LOCAL_PTR_NULL})
- 边界　产品 IPC/权限、真实 Radio/参数和系统通知交付
- 断点　[`SimModule::StartPrimarySwitch`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Primary.FormalC1SynchronousFirstCheckTimeoutRetainsFrozenUnsentMembers`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L2838) · [`SimModule::StartPrimarySwitch`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　Primary 兼容入口与原请求完成 / Formal C1 Synchronous First Check Timeout Retains Frozen Unsent Members。双槽绑定和可控 Radio/参数/调用者条件
- 生产路径　SimModule::StartPrimarySwitch → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::AcceptPrimarySwitchTimeout → SimModule::StopAcceptingAndDrain → SimModule::AcceptRadioDeviceResult → SimModule::AcceptRadioProtocolRoundRecovery
- 替身　RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeLegacyPrimaryWaitPort → SimLegacyPrimaryWaitPort（同步调用）
- 断言　ASSERT_TRUE(module->AcceptRadioDeviceResult(check)) | EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Quarantined) | EXPECT_EQ(input.simCompletion_->simResults_, std::vector<int32_t> {OHOS::Telephony::TELEPHONY_ERR_LOCAL_PTR_NULL})
- 边界　产品 IPC/权限、真实 Radio/参数和系统通知交付
- 断点　[`SimModule::StartPrimarySwitch`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Primary.FormalC1TimeoutAfterUpdateStillCompletesOriginalRound`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L2676) · [`SimModule::AcceptPrimarySwitchTimeout`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　主卡切换 UPDATE 已发后调用者等待超时，原 Radio 轮仍完整执行。双槽已绑定，已发两条 UPDATE，底层尚未返回 UPDATE NOTIFY
- 生产路径　SimModule::AcceptPrimarySwitchTimeout → SimAssignmentService::ExpirePrimarySwitch ⇢ SimModule::AcceptRadioDeviceResult → SimAssignmentService::ConsumeProtocolPhaseResult → SimModule::StopAcceptingAndDrain
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort
- 断言　超时立即返回且只返回一次；原轮收到两个 UPDATE 回包后继续发同会话 COMPLETE，并等待最后设备回执
- 边界　Host 使用真实 Assignment 和 Device 资源逻辑，设备回包由平台替身提供
- 断点　[`SimModule::AcceptPrimarySwitchTimeout`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimAssignmentService::ExpirePrimarySwitch`](../../role_assignment/assignment_service.cpp) → [`SimAssignmentService::ConsumeProtocolPhaseResult`](../../role_assignment/assignment_service.cpp)

### `AF2Primary.FormalC1WaitFallbackKeepsOriginalCheckGroupUntilRecoveryAfterStop`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L3126) · [`SimModule::SetPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　Primary 兼容入口与原请求完成 / Formal C1 Wait Fallback Keeps Original Check Group Until Recovery After Stop。双槽绑定和可控 Radio/参数/调用者条件
- 生产路径　SimModule::SetPrimarySlotId → SimLegacyFacade::SetPrimarySlotId → SimTopologyService::ReadPrimaryTarget → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain → SimModule::AcceptRadioDeviceResult
- 替身　RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeLegacyPrimaryWaitPort → SimLegacyPrimaryWaitPort（同步调用）
- 断言　EXPECT_FALSE(module->AcceptRadioDeviceResult(reply)) | EXPECT_TRUE(module->AcceptRadioDeviceResult(reply)) | EXPECT_EQ(fixture.simHost_->simAccountsChanged_, 0u)
- 边界　产品 IPC/权限、真实 Radio/参数和系统通知交付
- 断点　[`SimModule::SetPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Primary.FormalDedicatedSwitchHandlesReplyBeforeSubmitReturns`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L3436) · [`SimModule::SetPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　Primary 兼容入口与原请求完成 / Formal Dedicated Switch Handles Reply Before Submit Returns。双槽绑定和可控 Radio/参数/调用者条件
- 生产路径　SimModule::SetPrimarySlotId → SimLegacyFacade::SetPrimarySlotId → SimTopologyService::ReadPrimaryTarget → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::AcceptRadioDeviceResult → SimModule::StopAcceptingAndDrain
- 替身　RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeLegacyPrimaryWaitPort → SimLegacyPrimaryWaitPort（同步调用）
- 断言　EXPECT_EQ(fixture.simHost_->simAccountsChanged_, 1u) | EXPECT_EQ(module->ReadAssignment().lastPrimary, SimSlotId {1}) | EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Available)
- 边界　产品 IPC/权限、真实 Radio/参数和系统通知交付
- 断点　[`SimModule::SetPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Primary.FormalDedicatedSwitchRetainsStoreReceiptDiscoveredAfterStartReturns`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L3385) · [`SimModule::StartPrimarySwitch`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　Primary 兼容入口与原请求完成 / Formal Dedicated Switch Retains Store Receipt Discovered After Start Returns。双槽绑定和可控 Radio/参数/调用者条件
- 生产路径　SimModule::StartPrimarySwitch → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::AcceptRadioDeviceResult → SimModule::StopAcceptingAndDrain → SimModule::ReconcilePrimaryParameter
- 替身　RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeLegacyPrimaryWaitPort → SimLegacyPrimaryWaitPort（同步调用）
- 断言　EXPECT_EQ(receipt->request, *original) | EXPECT_EQ(receipt->outstanding, SimAssignmentService::SimPrimaryProjectionStage::PrimaryParameters) | EXPECT_FALSE(module->StartPrimarySwitch(Command(*binding)))
- 边界　产品 IPC/权限、真实 Radio/参数和系统通知交付
- 断点　[`SimModule::StartPrimarySwitch`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Primary.FormalDedicatedTimeoutClosesOnlyAfterOriginalDeviceRecovery`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L3468) · [`SimModule::SetPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　Primary 兼容入口与原请求完成 / Formal Dedicated Timeout Closes Only After Original Device Recovery。双槽绑定和可控 Radio/参数/调用者条件
- 生产路径　SimModule::SetPrimarySlotId → SimLegacyFacade::SetPrimarySlotId → SimTopologyService::ReadPrimaryTarget → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain → SimModule::AcceptRadioDeviceResult
- 替身　RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeLegacyPrimaryWaitPort → SimLegacyPrimaryWaitPort（同步调用）
- 断言　EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Available) | EXPECT_EQ(fixture.simHost_->simAccountsChanged_, 0u) | EXPECT_EQ(fixture.simInput_.simParameters_->simWrites_.size(), 1u)
- 边界　产品 IPC/权限、真实 Radio/参数和系统通知交付
- 断点　[`SimModule::SetPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Primary.FormalThreePhaseDeadlineAndLegacyWaitDenyAPausedOriginalSend`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L3065) · [`SimModule::SetPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　Primary 兼容入口与原请求完成 / Formal Three Phase Deadline And Legacy Wait Deny A Paused Original Send。双槽绑定和可控 Radio/参数/调用者条件
- 生产路径　SimModule::SetPrimarySlotId → SimLegacyFacade::SetPrimarySlotId → SimTopologyService::ReadPrimaryTarget → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::AcceptPrimarySwitchTimeout → SimModule::StopAcceptingAndDrain
- 替身　RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeLegacyPrimaryWaitPort → SimLegacyPrimaryWaitPort（同步调用）
- 断言　EXPECT_EQ(fixture.simHost_->simAccountsChanged_, 0u) | EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Available)
- 边界　产品 IPC/权限、真实 Radio/参数和系统通知交付
- 断点　[`SimModule::SetPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Primary.FormalThreePhaseUsesTwoNativeMembersAndOriginalWait`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L2345) · [`SimModule::SetPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　Primary 兼容入口与原请求完成 / Formal Three Phase Uses Two Native Members And Original Wait。双槽绑定和可控 Radio/参数/调用者条件
- 生产路径　SimModule::SetPrimarySlotId → SimLegacyFacade::SetPrimarySlotId → SimTopologyService::ReadPrimaryTarget → SimAssignmentService::StartPrimarySwitch → PlanPrimarySwitch → SimAssignmentService::SubmitRadioOutsideCommit → SimResourceRadioRuntime::SwitchPrimaryRadio ⇢ 后续输入/回执：SimModule::AcceptRadioDeviceResult → SimResourceRadioRuntime::AcceptDeviceResult → SimAssignmentService::AcceptRadioStep
- 替身　RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeLegacyPrimaryWaitPort → SimLegacyPrimaryWaitPort（同步调用）
- 断言　EXPECT_EQ(module->ReadAssignment().lastPrimary, SimSlotId {1}) | EXPECT_EQ(module->ReadAssignment().lastData, SimSlotId {1}) | EXPECT_FALSE(module->ReadPrimaryProjectionReceipt())
- 边界　产品 IPC/权限、真实 Radio/参数和系统通知交付
- 断点　[`SimModule::SetPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) → [`SimResourceRadioRuntime::SwitchPrimaryRadio`](../../device/resource/resource_radio_runtime.cpp) → [`SimResourceRadioRuntime::AcceptDeviceResult`](../../device/resource/resource_radio_runtime.cpp) → [`SimAssignmentService::AcceptRadioStep`](../../role_assignment/assignment_service.cpp)

### `AF2Primary.HostDomainsControlRadioAndCardContention`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L2451) · [`SimModule::StartPrimarySwitch`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　单卡主卡切换只占用对应卡的端口，邻卡可同时读 ICCID。两张卡对应独立物理端口，启动时逐卡提供恢复证据
- 生产路径　SimModule::StartPrimarySwitch → SimAssignmentService::StartPrimarySwitch → SimResourceRadioRuntime::SwitchPrimaryRadio → SimResourceBarrier::Acquire
- 替身　FakeEfIoPort → SimEfIoPort；FakeRadioPlatformPort → SimRadioPlatformPort
- 断言　目标卡被拦截，邻卡读命令发出，收到原命令结束证据后两卡均可用
- 边界　Host 提供物理域配置，未验证产品 RIL 和 HDI 路由
- 断点　[`SimModule::StartPrimarySwitch`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimResourceBarrier::Acquire`](../../device/resource/resource_barrier.cpp)

### `AF2Primary.IndependentRepeatedSelectionPreservesLegacyMainAnnouncementDeduplication`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L4853) · [`SimModule::SetPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　Primary 兼容入口与原请求完成 / Independent Repeated Selection Preserves Legacy Main Announcement Deduplication。双槽绑定和可控 Radio/参数/调用者条件
- 生产路径　SimModule::SetPrimarySlotId → SimLegacyFacade::SetPrimarySlotId → SimTopologyService::ReadPrimaryTarget → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
- 替身　RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(f.simLive_.simInput_.simParameters_->simWrites_.size(), 8u) | EXPECT_EQ(f.simHost_->simAccountsChanged_, 2u)
- 边界　产品 IPC/权限、真实 Radio/参数和系统通知交付
- 断点　[`SimModule::SetPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Primary.InterruptedIccidWriteRetainsPrefixAndOnlyAcceptsOriginalEvidenceAfterStop`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L4647) · [`SimModule::SetPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　Primary 兼容入口与原请求完成 / Interrupted Iccid Write Retains Prefix And Only Accepts Original Evidence After Stop。双槽绑定和可控 Radio/参数/调用者条件
- 生产路径　SimModule::SetPrimarySlotId → SimLegacyFacade::SetPrimarySlotId → SimTopologyService::ReadPrimaryTarget → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain → SimModule::ReconcilePrimaryParameter
- 替身　RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_FALSE(f.simLive_.simModule_->ReadPrimaryProjectionReceipt()) | EXPECT_EQ(parameters.simWrites_.size(), 3u) | EXPECT_EQ(f.simHost_->simAccountsChanged_, 0u)
- 边界　产品 IPC/权限、真实 Radio/参数和系统通知交付
- 断点　[`SimModule::SetPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Primary.LiveDualSimSetPrimaryThroughLegacyEntry`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L4521) · [`SimModule::SetPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　Primary 兼容入口与原请求完成 / Live Dual Sim Set Primary Through Legacy Entry。两张可信 USIM 已发现，槽 1 已映射到 Radio 已主卡端点，调用者可写
- 生产路径　SimModule::SetPrimarySlotId → SimLegacyFacade::SetPrimarySlotId → SimTopologyService::ReadPrimaryTarget → SimAssignmentService::StartPrimarySwitch → PlanPrimarySwitch → SimAssignmentService::RunTrackedPrimaryParameters → SimAssignmentService::WriteTrackedParameter → SimAssignmentStoreAdapter::WriteTrackedParameter → SimAssignmentService::CompleteOnce → SimLegacyCompletion::CompleteLegacyInt → SimLegacyCompletion::TakeRoleResult ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
- 替身　RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　返回成功，Primary/Data 都是槽 1，四个参数写入，primary/data 在账户通知前发出，Radio 命令与外部异步结果均为零，Drain 后释放
- 边界　C0 已主卡路径。B/C1 Radio 发送和回执、产品 IPC、系统参数和真实通知交付
- 断点　[`SimModule::SetPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimLegacyFacade::SetPrimarySlotId`](../../infrastructure/compatibility/api/legacy_primary_entry.cpp) → [`SimTopologyService::ReadPrimaryTarget`](../../account/topology_service.cpp) → [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) → [`SimAssignmentService::RunTrackedPrimaryParameters`](../../role_assignment/assignment_service.cpp)

### `AF2Primary.OriginalRadioDeliverySurvivesUnacknowledgedOwnerPost`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L3509) · [`SimModule::StartPrimarySwitch`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　Primary 兼容入口与原请求完成 / Original Radio Delivery Survives Unacknowledged Owner Post。双槽绑定和可控 Radio/参数/调用者条件
- 生产路径　SimModule::StartPrimarySwitch → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::AcceptRadioDeviceResult → SimModule::StopAcceptingAndDrain
- 替身　RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(fixture.simInput_.simCompletion_->simResults_.empty()) | EXPECT_EQ(fixture.simInput_.simCompletion_->simResults_, std::vector<int32_t> {0}) | EXPECT_EQ(module->ReadAssignment().lastPrimary, SimSlotId {1})
- 边界　产品 IPC/权限、真实 Radio/参数和系统通知交付
- 断点　[`SimModule::StartPrimarySwitch`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Primary.OriginalStoreReceiptCanBeReconciledDuringCloseObservation`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L4707) · [`SimModule::SetPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　Primary 兼容入口与原请求完成 / Original Store Receipt Can Be Reconciled During Close Observation。双槽绑定和可控 Radio/参数/调用者条件
- 生产路径　SimModule::SetPrimarySlotId → SimLegacyFacade::SetPrimarySlotId → SimTopologyService::ReadPrimaryTarget → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::ReconcilePrimaryParameter → SimModule::StopAcceptingAndDrain
- 替身　RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　ASSERT_TRUE(receipt && receipt->simWrites_[2]) | EXPECT_FALSE(module->ReadPrimaryProjectionReceipt())
- 边界　产品 IPC/权限、真实 Radio/参数和系统通知交付
- 断点　[`SimModule::SetPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Primary.ReplacementDuringPrimarySlotWriteRevokesRemainingKeys`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L4605) · [`SimModule::SetPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　Primary 兼容入口与原请求完成 / Replacement During Primary Slot Write Revokes Remaining Keys。双槽绑定和可控 Radio/参数/调用者条件
- 生产路径　SimModule::SetPrimarySlotId → SimLegacyFacade::SetPrimarySlotId → SimTopologyService::ReadPrimaryTarget → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
- 替身　RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_FALSE(f.simLive_.simModule_->ReadAssignment().lastPrimary) | EXPECT_FALSE(f.simLive_.simModule_->ReadAssignment().lastData) | EXPECT_EQ(f.simHost_->simAccountsChanged_, 0u)
- 边界　产品 IPC/权限、真实 Radio/参数和系统通知交付
- 断点　[`SimModule::SetPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Primary.StopInFlightAndDuringOriginalNotificationRetainsCallUntilReturn`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L4808) · [`SimModule::SetPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　Primary 兼容入口与原请求完成 / Stop In Flight And During Original Notification Retains Call Until Return。双槽绑定和可控 Radio/参数/调用者条件
- 生产路径　SimModule::SetPrimarySlotId → SimLegacyFacade::SetPrimarySlotId → SimTopologyService::ReadPrimaryTarget → SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
- 替身　RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRadioPlatformPort → SimRadioPlatformPort；FakeModuleOwnerScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(f.simHost_->simAccountsChanged_, 1u) | EXPECT_EQ(f.simLive_.simModule_->StopAcceptingAndDrain(), Drain::Drained) | EXPECT_EQ(f.simLive_.simInput_.simDispatch_->seals, 1u)
- 边界　产品 IPC/权限、真实 Radio/参数和系统通知交付
- 断点　[`SimModule::SetPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Reload.AbsentMembershipRequiresCoverageAndTombstoneRejectsReappearance`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L7426) · [`SimModule::ReloadAccounts`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　账户与角色重载 / Absent Membership Requires Coverage And Tombstone Rejects Reappearance。独立视图及可控加载回执
- 生产路径　SimModule::ReloadAccounts → SimTopologyService::ReloadAccounts → SimTopologyService::PrepareAccountReload → SimTopologyService::AcceptAccountReload ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
- 替身　FakeDiscoveryAccountStore → SimAccountStore（有装配时）
- 断言　EXPECT_TRUE(f.simModule_->ReadAccount({40}, SimAccountReadView::Historical)) | EXPECT_GT(f.simModule_->ReadAccount({40})->fields.simNumber_, original.simNumber_) | EXPECT_FALSE(f.simModule_->FindBinding({0}))
- 边界　真实产品 Provider、后台触发及启动接线
- 断点　[`SimModule::ReloadAccounts`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Reload.FreshAccountReloadKeepsViewsIndependent`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L7134) · [`SimModule::ReloadAccounts`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　账户与角色重载 / Fresh Account Reload Keeps Views Independent。独立视图及可控加载回执
- 生产路径　SimModule::ReloadAccounts → SimTopologyService::ReloadAccounts → SimTopologyService::PrepareAccountReload → SimTopologyService::AcceptAccountReload
- 替身　FakeDiscoveryAccountStore → SimAccountStore（有装配时）
- 断言　共享场景核对当前/历史视图独立及最终名称；稀疏场景另检查重排行和缺行仍按原订阅识别。重载未建 Binding，Drain 完成
- 边界　真实产品 Provider、后台触发及启动接线
- 断点　[`SimModule::ReloadAccounts`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Reload.IndependentViewsValidateCompleteMembershipAndExactRoleIdentity`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L7372) · [`SimModule::ReloadAccounts`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　账户与角色重载 / Independent Views Validate Complete Membership And Exact Role Identity。独立视图及可控加载回执
- 生产路径　SimModule::ReloadAccounts → SimTopologyService::ReloadAccounts → SimTopologyService::PrepareAccountReload → SimTopologyService::AcceptAccountReload ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
- 替身　FakeDiscoveryAccountStore → SimAccountStore（有装配时）
- 断言　EXPECT_FALSE(f.simModule_->ReloadAccounts(SimAccountReadView::Current).accounts.acceptedAttempt) | EXPECT_TRUE(f.simModule_->ReadAccount({40})) | EXPECT_FALSE(f.simModule_->FindBinding({0}))
- 边界　真实产品 Provider、后台触发及启动接线
- 断点　[`SimModule::ReloadAccounts`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Reload.LaterAttemptAndStopPreventAnInFlightReadFromPublishing`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L7476) · [`SimModule::ReloadAccounts`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　账户与角色重载 / Later Attempt And Stop Prevent An In Flight Read From Publishing。独立视图及可控加载回执
- 生产路径　SimModule::ReloadAccounts → SimTopologyService::ReloadAccounts → SimTopologyService::PrepareAccountReload → SimTopologyService::AcceptAccountReload ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
- 替身　FakeDiscoveryAccountStore → SimAccountStore（有装配时）
- 断言　EXPECT_FALSE(module->ReloadAccounts(SimAccountReadView::Historical).admitted) | EXPECT_EQ(inFlight.get().simRole_s, SimRoleReloadDisposition::Revoked) | EXPECT_TRUE(module->ReadAccount({40}))
- 边界　真实产品 Provider、后台触发及启动接线
- 断点　[`SimModule::ReloadAccounts`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Reload.LiveAccountsAndRolesSurviveStaleReload`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L7254) · [`SimModule::ReloadAccounts`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　账户与角色重载 / Live Accounts And Roles Survive Stale Reload。独立视图及可控加载回执
- 生产路径　SimModule::ReloadAccounts → SimTopologyService::ReloadAccounts → SimTopologyService::PrepareAccountReload → SimTopologyService::AcceptAccountReload ⇢ 后续输入/回执：SimModule::InvalidateVerifiedCard → SimModule::StopAcceptingAndDrain
- 替身　FakeDiscoveryAccountStore → SimAccountStore（有装配时）
- 断言　EXPECT_EQ(module->FindBinding({0})->subscription, binding->subscription) | EXPECT_EQ(module->ReadAssignment().lastPrimary, assignment.lastPrimary) | EXPECT_EQ(module->ReadAssignment().defaultData, assignment.defaultData)
- 边界　真实产品 Provider、后台触发及启动接线
- 断点　[`SimModule::ReloadAccounts`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Reload.ReadWhileMetadataWriteIsUnresolved`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L7564) · [`SimModule::ReloadAccounts`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　账户与角色重载 / Read While Metadata Write Is Unresolved。独立视图及可控加载回执
- 生产路径　SimModule::ReloadAccounts → SimTopologyService::ReloadAccounts → SimTopologyService::PrepareAccountReload → SimTopologyService::AcceptAccountReload ⇢ 后续输入/回执：SimModule::ReconcileAccountMetadata → SimModule::StopAcceptingAndDrain
- 替身　FakeDiscoveryAccountStore → SimAccountStore（有装配时）
- 断言　EXPECT_FALSE(module->ReconcileAccountMetadata(operation)) | EXPECT_TRUE(module->ReloadAccounts(SimAccountReadView::Current).accounts.acceptedAttempt) | EXPECT_EQ(metadata->Writes().size(), 1u)
- 边界　真实产品 Provider、后台触发及启动接线
- 断点　[`SimModule::ReloadAccounts`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Reload.RoleReceiptCanBeReadAgainWithoutReapplying`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L7529) · [`SimAccountRoleProtocol::AcceptReloadSet`](../../role_assignment/account_role_protocol.h) · component_integration · sim_test_target_host

- 业务与输入　账户与角色重载 / Role Receipt Can Be Read Again Without Reapplying。独立视图及可控加载回执
- 生产路径　SimAccountRoleProtocol::AcceptReloadSet
- 替身　无
- 断言　EXPECT_EQ(batch.receipt.load(), SimRoleReloadDisposition::Accepted) | EXPECT_EQ(revoked.receipt.load(), SimRoleReloadDisposition::Revoked) | EXPECT_TRUE(owner.Projection(false).at({40}).sms)
- 边界　独立生产组件规则；完整 SimModule 与真实宿主调用
- 断点　[`SimAccountRoleProtocol::AcceptReloadSet`](../../role_assignment/account_role_protocol.h)

### `AF2Reload.SparseAccountReloadKeepsPersistedIdentity`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L7154) · [`SimModule::ReloadAccounts`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　账户与角色重载 / Sparse Account Reload Keeps Persisted Identity。独立视图及可控加载回执
- 生产路径　SimModule::ReloadAccounts → SimTopologyService::ReloadAccounts → SimTopologyService::PrepareAccountReload → SimTopologyService::AcceptAccountReload
- 替身　FakeDiscoveryAccountStore → SimAccountStore（有装配时）
- 断言　共享场景核对当前/历史视图独立及最终名称；稀疏场景另检查重排行和缺行仍按原订阅识别。重载未建 Binding，Drain 完成
- 边界　真实产品 Provider、后台触发及启动接线
- 断点　[`SimModule::ReloadAccounts`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2Reload.SparseAccountsRebindToTheObservedApplications`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L7174) · [`SimModule::ReloadAccounts`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　账户与角色重载 / Sparse Accounts Rebind To The Observed Applications。独立视图及可控加载回执
- 生产路径　SimModule::ReloadAccounts → SimTopologyService::ReloadAccounts → SimTopologyService::PrepareAccountReload → SimTopologyService::AcceptAccountReload ⇢ 后续输入/回执：SimModule::InvalidateVerifiedCard → SimModule::StopAcceptingAndDrain
- 替身　FakeDiscoveryAccountStore → SimAccountStore（有装配时）
- 断言　EXPECT_EQ(store.rows.at(kHistoricalReloadIccid).subscription, SimSubscriptionId {49}) | EXPECT_EQ(store.rows.at(kCurrentReloadIccid).legacyPosition, SimSlotId {1}) | EXPECT_EQ(store.rows.at(kHistoricalReloadIccid).legacyPosition, SimSlotId {0})
- 边界　真实产品 Provider、后台触发及启动接线
- 断点　[`SimModule::ReloadAccounts`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2SharedIccid.IccidFullDecimalContract`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L1001) · [`SimModule::ObserveCardApplication`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　ICCID 完整值和十进制投影 / Iccid Full Decimal Contract。受控 GET RESPONSE 及 READ BINARY
- 生产路径　SimModule::ObserveCardApplication → SimCardObservationRuntime::ObserveCardApplication → SimSessionRegistry::PublishApplicationSession ⇢ 后续输入/回执：SimModule::LoadIccid → SimEfRecordsRuntime::Load → SimLoadSession::AddMember → SimEfRecordsRuntime::Submit → SimCardCommandTransport::Submit → SimModule::AcceptIccidIoEvidence → SimModule::AcceptEfEvidence → SimCardCommandTransport::AcceptEvidence → SimEfRecordsRuntime::AcceptRead → DecodeIccid → SimCardObservationRuntime::PublishRecordIdentity → SimLoadSession::TryConsumeRead
- 替身　FakeEfIoPort → SimEfIoPort；FakeDiscoveryAccountStore → SimAccountStore
- 断言　ASSERT_TRUE(records) | EXPECT_EQ(records->full, full) | EXPECT_EQ(records->decimal, decimal)
- 边界　真实 EF 传输和 Provider
- 断点　[`SimModule::ObserveCardApplication`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2ShowNumber.BackwriteRejectsStaleNumberRevisionOnSameBinding`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L7014) · [`SimModule::GetShowNumber`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　卡号码 EF 与账户更新/查询 / Backwrite Rejects Stale Number Revision On Same Binding。受控号码回调、账户及 MSISDN 设备状态
- 生产路径　SimModule::GetShowNumber → SimLegacyFacade::CheckCallbackEntry → SimShowNumberQuery::QueryWithConditionalBackwrite ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
- 替身　FakeLegacyNumberHostPort → SimLegacyNumberHostPort；FakeMsisdnPlatformPort → SimMsisdnPlatformPort；FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort
- 断言　EXPECT_EQ(current->bindingRevision, binding->bindingRevision) | EXPECT_EQ(module->ReadAccount({41})->displayNumber, u"111") | EXPECT_EQ(module->ReadAccount({41}, SimAccountReadView::Historical)->displayNumber, u"111")
- 边界　产品调用权限、真实号码 EF 及 Provider
- 断点　[`SimModule::GetShowNumber`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2ShowNumber.CardFailureAndReplacementDoNotPersist`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L6798) · [`SimModule::SetShowNumber`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　卡号码 EF 与账户更新/查询 / Card Failure And Replacement Do Not Persist。受控号码回调、账户及 MSISDN 设备状态
- 生产路径　SimModule::SetShowNumber → SimLegacyFacade::CheckCallbackEntry → SimSetShowNumberUseCase::StartAtExecutionPoint ⇢ 后续输入/回执：SimModule::AcceptMsisdnEvidence → SimModule::StopAcceptingAndDrain
- 替身　FakeLegacyNumberHostPort → SimLegacyNumberHostPort；FakeMsisdnPlatformPort → SimMsisdnPlatformPort；FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort
- 断言　EXPECT_TRUE(module->ReadAccount({56})->displayNumber.empty()) | EXPECT_TRUE(module->ReadAccount({41})->displayNumber.empty()) | EXPECT_EQ(f.simHost_->simWrites_, (std::vector<std::pair<uint64_t, int32_t>> {{31, TELEPHONY_ERR_FAIL}, {32, TELEPHONY_ERR_FAIL}}))
- 边界　产品调用权限、真实号码 EF 及 Provider
- 断点　[`SimModule::SetShowNumber`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2ShowNumber.EarlyReplyAndStoreFailurePreserveSeparateEffects`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L6710) · [`SimModule::SetShowNumber`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　卡号码 EF 与账户更新/查询 / Early Reply And Store Failure Preserve Separate Effects。受控号码回调、账户及 MSISDN 设备状态
- 生产路径　SimModule::SetShowNumber → SimLegacyFacade::CheckCallbackEntry → SimSetShowNumberUseCase::StartAtExecutionPoint ⇢ 后续输入/回执：SimModule::AcceptMsisdnEvidence → SimModule::StopAcceptingAndDrain
- 替身　FakeLegacyNumberHostPort → SimLegacyNumberHostPort；FakeMsisdnPlatformPort → SimMsisdnPlatformPort；FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort
- 断言　EXPECT_EQ(f.simDevice_->simRecords_.back().simNumber_, u"555") | EXPECT_EQ(f.simDevice_->simCommands_.size(), 1u) | EXPECT_EQ(f.simDb_->Writes().size(), 1u)
- 边界　产品调用权限、真实号码 EF 及 Provider
- 断点　[`SimModule::SetShowNumber`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2ShowNumber.LiveCardNumberWriteUpdatesAccountAndCompletes`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L6581) · [`SimModule::SetShowNumber`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　卡号码 EF 与账户更新/查询 / Live Card Number Write Updates Account And Completes。受控号码回调、账户及 MSISDN 设备状态
- 生产路径　SimModule::SetShowNumber → SimLegacyFacade::CheckCallbackEntry → SimSetShowNumberUseCase::StartAtExecutionPoint ⇢ 后续输入/回执：SimModule::AcceptMsisdnEvidence → SimModule::StopAcceptingAndDrain
- 替身　FakeLegacyNumberHostPort → SimLegacyNumberHostPort；FakeMsisdnPlatformPort → SimMsisdnPlatformPort；FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort
- 断言　EXPECT_EQ(f.simHost_->simEvents_, (std::vector<std::string> {"notify", "callback"})) | EXPECT_EQ(f.simHost_->simWrites_, (std::vector<std::pair<uint64_t, int32_t>> {{31, 0}})) | EXPECT_TRUE(f.simHost_->simRetained_.empty())
- 边界　产品调用权限、真实号码 EF 及 Provider
- 断点　[`SimModule::SetShowNumber`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2ShowNumber.ProviderAccountFallbackAfterOriginalCardFailure`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L6961) · [`SimModule::SetShowNumber`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　卡号码 EF 与账户更新/查询 / Provider Account Fallback After Original Card Failure。受控号码回调、账户及 MSISDN 设备状态
- 生产路径　SimModule::SetShowNumber → SimLegacyFacade::CheckCallbackEntry → SimSetShowNumberUseCase::StartAtExecutionPoint ⇢ 后续输入/回执：SimModule::AcceptMsisdnEvidence → SimModule::StopAcceptingAndDrain
- 替身　FakeLegacyNumberHostPort → SimLegacyNumberHostPort；FakeMsisdnPlatformPort → SimMsisdnPlatformPort；FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort
- 断言　ASSERT_EQ(f.simHost_->simWrites_.size(), 1u) | EXPECT_TRUE(f.simDb_->Writes().empty()) | EXPECT_EQ(read.simSource_, SimNumberSource::AccountDisplay)
- 边界　产品调用权限、真实号码 EF 及 Provider
- 断点　[`SimModule::SetShowNumber`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2ShowNumber.QueryUsesRealSourcesAndBackwritePinsOriginalAccount`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L6649) · [`SimModule::GetShowNumber`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　卡号码 EF 与账户更新/查询 / Query Uses Real Sources And Backwrite Pins Original Account。受控号码回调、账户及 MSISDN 设备状态
- 生产路径　SimModule::GetShowNumber → SimLegacyFacade::CheckCallbackEntry → SimShowNumberQuery::QueryWithConditionalBackwrite ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
- 替身　FakeLegacyNumberHostPort → SimLegacyNumberHostPort；FakeMsisdnPlatformPort → SimMsisdnPlatformPort；FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort
- 断言　EXPECT_EQ(f.simDb_->Writes().size(), 1u) | EXPECT_TRUE(module->ReadAccount({56})->displayNumber.empty()) | EXPECT_TRUE(f.simDevice_->simCommands_.empty())
- 边界　产品调用权限、真实号码 EF 及 Provider
- 断点　[`SimModule::GetShowNumber`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2ShowNumber.QueueAdmissionAndExecutionPointUseLegacyOrder`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L6885) · [`SimModule::SetShowNumber`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　卡号码 EF 与账户更新/查询 / Queue Admission And Execution Point Use Legacy Order。受控号码回调、账户及 MSISDN 设备状态
- 生产路径　SimModule::SetShowNumber → SimLegacyFacade::CheckCallbackEntry → SimSetShowNumberUseCase::StartAtExecutionPoint ⇢ 后续输入/回执：SimModule::AcceptMsisdnEvidence → SimModule::StopAcceptingAndDrain
- 替身　FakeLegacyNumberHostPort → SimLegacyNumberHostPort；FakeMsisdnPlatformPort → SimMsisdnPlatformPort；FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort
- 断言　EXPECT_EQ(f.simDevice_->simCommands_[0].simTicket_.simSession_.simSession_Generation, 2u) | ASSERT_EQ(f.simDb_->Writes().size(), 1u) | EXPECT_EQ(f.simDb_->Writes()[0].simOperation_.subscription.legacySimId, 56)
- 边界　产品调用权限、真实号码 EF 及 Provider
- 断点　[`SimModule::SetShowNumber`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2ShowNumber.ReplacementBeforeCardSendPermissionDoesNotIssueOriginalCommand`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L6528) · [`SimModule::SetShowNumber`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　卡号码 EF 与账户更新/查询 / Replacement Before Card Send Permission Does Not Issue Original Command。受控号码回调、账户及 MSISDN 设备状态
- 生产路径　SimModule::SetShowNumber → SimLegacyFacade::CheckCallbackEntry → SimSetShowNumberUseCase::StartAtExecutionPoint ⇢ 后续输入/回执：SimModule::AcceptMsisdnEvidence → SimModule::StopAcceptingAndDrain
- 替身　FakeLegacyNumberHostPort → SimLegacyNumberHostPort；FakeMsisdnPlatformPort → SimMsisdnPlatformPort；FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort
- 断言　EXPECT_EQ(fixture.simDevice_->simCommands_.front().simTicket_.simSession_.simSession_Generation, 2u) | ASSERT_EQ(fixture.db->Writes().size(), 1u) | EXPECT_EQ(fixture.db->Writes().front().simOperation_.subscription, SimSubscriptionId {56})
- 边界　产品调用权限、真实号码 EF 及 Provider
- 断点　[`SimModule::SetShowNumber`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2ShowNumber.RunningTaskKeepsItsCallWhenTheHostDropsTheClosure`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L6927) · [`SimModule::GetShowNumber`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　卡号码 EF 与账户更新/查询 / Running Task Keeps Its Call When The Host Drops The Closure。受控号码回调、账户及 MSISDN 设备状态；宿主在任务执行期间清空队列
- 生产路径　SimModule::GetShowNumber → SimLegacyFacade::CheckCallbackEntry → SimShowNumberQuery::QueryWithConditionalBackwrite ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
- 替身　FakeLegacyNumberHostPort → SimLegacyNumberHostPort；FakeMsisdnPlatformPort → SimMsisdnPlatformPort；FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort
- 断言　EXPECT_NE(duringTask, SimModule::DrainResult::Drained) | EXPECT_EQ(module->StopAcceptingAndDrain(), SimModule::DrainResult::Drained)
- 边界　产品调用权限、真实号码 EF 及 Provider
- 断点　[`SimModule::GetShowNumber`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimModule::QueueModuleTask`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2ShowNumber.TimeoutQuarantinesOriginalResourcesUntilCorrelatedProofAfterStop`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L6751) · [`SimModule::SetShowNumber`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　卡号码 EF 与账户更新/查询 / Timeout Quarantines Original Resources Until Correlated Proof After Stop。受控号码回调、账户及 MSISDN 设备状态
- 生产路径　SimModule::SetShowNumber → SimLegacyFacade::CheckCallbackEntry → SimSetShowNumberUseCase::StartAtExecutionPoint ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain → SimModule::AcceptMsisdnEvidence
- 替身　FakeLegacyNumberHostPort → SimLegacyNumberHostPort；FakeMsisdnPlatformPort → SimMsisdnPlatformPort；FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort
- 断言　EXPECT_EQ(f.simHost_->simWrites_.size(), 1u) | EXPECT_TRUE(f.simDb_->Writes().empty()) | EXPECT_EQ(module->ReadPrimaryResourceState(), SimResourceState::Available)
- 边界　产品调用权限、真实号码 EF 及 Provider
- 断点　[`SimModule::SetShowNumber`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2ShowNumber.UnresolvedStoreRetainsNumberFieldAndUsesOriginalEvidence`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L6837) · [`SimModule::SetShowNumber`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　卡号码 EF 与账户更新/查询 / Unresolved Store Retains Number Field And Uses Original Evidence。受控号码回调、账户及 MSISDN 设备状态
- 生产路径　SimModule::SetShowNumber → SimLegacyFacade::CheckCallbackEntry → SimSetShowNumberUseCase::StartAtExecutionPoint ⇢ 后续输入/回执：SimModule::AcceptMsisdnEvidence → SimModule::ReconcileAccountMetadata → SimModule::StopAcceptingAndDrain
- 替身　FakeLegacyNumberHostPort → SimLegacyNumberHostPort；FakeMsisdnPlatformPort → SimMsisdnPlatformPort；FakeAccountMetadataProviderPort → SimAccountMetadataProviderPort
- 断言　EXPECT_TRUE(module->ReconcileAccountMetadata(original)) | EXPECT_EQ(f.simHost_->simWrites_.size(), 1u) | EXPECT_TRUE(module->ReadAccount({41})->displayNumber.empty())
- 边界　产品调用权限、真实号码 EF 及 Provider
- 断点　[`SimModule::SetShowNumber`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2UnlockPin.DuplicateReplyDoesNotCompleteNextRequestOnSameCard`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L4353) · [`SimModule::UnlockPin`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　同一张卡上，已完成 PIN 请求的重复回执不会结清下一条 PIN 请求。第一条 PIN 请求已收到密码错误回执，同一卡会话已提交第二条请求
- 生产路径　SimModule::UnlockPin → SimPinUnlockRuntime::UnlockCard → SimModule::AcceptPinIoEvidence → SimPinUnlockRuntime::AcceptReply
- 替身　FakePinIoPort → SimPinIoPort；RecordingLegacyPinHostPort → SimLegacyPinHostPort
- 断言　同会话不同请求的旧回执被拒，卡仍 Locked 且未交付新回调，第二次请求只由自身回执结清
- 边界　Target Host 真实入口及原请求关联，卡回执由测试端口提供；按 LD-20 验证隔离
- 断点　[`SimModule::UnlockPin`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimModule::AcceptPinIoEvidence`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2UnlockPin.PermissionsAndQueueRejectionPrecedeTransport`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L4479) · [`SimModule::UnlockPin`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　PIN 解锁和兼容回执 / Permissions And Queue Rejection Precede Transport。受控会话、锁状态和 PIN 设备回执
- 生产路径　SimModule::UnlockPin → SimModule::QueuePinEntry ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
- 替身　FakePinIoPort → SimPinIoPort；RecordingLegacyPinHostPort → SimLegacyPinHostPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort
- 断言　权限错误、投递拒绝和 Stop 后的新 PIN 请求均不进入设备；只有被拒绝的投递需要释放已保留的回调
- 边界　真实 SIM PIN 和产品回调传输
- 断点　[`SimModule::UnlockPin`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2UnlockPin.PreIdentityApplicationCompletesInlineAndMovesOnlyToNotReady`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L4153) · [`SimModule::UnlockPin`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　PIN 解锁和兼容回执 / Pre Identity Application Completes Inline And Moves Only To Not Ready。受控会话、锁状态和 PIN 设备回执
- 生产路径　SimModule::UnlockPin → SimModule::QueuePinEntry → SimPinUnlockRuntime::Unlock → SimPinUnlockRuntime::UnlockCard ⇢ 后续输入/回执：SimModule::AcceptPinIoEvidence → SimModule::StopAcceptingAndDrain
- 替身　FakePinIoPort → SimPinIoPort；RecordingLegacyPinHostPort → SimLegacyPinHostPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort
- 断言　EXPECT_EQ(fixture.simHost_->simResults_[0].simRemaining_, 3) | EXPECT_EQ(module->ReadLockState(*session), SimCardLockState::NotReady) | EXPECT_FALSE(module->FindBinding({1}))
- 边界　真实 SIM PIN 和产品回调传输
- 断点　[`SimModule::UnlockPin`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2UnlockPin.ReplacedApplicationDoesNotReceiveOldIncorrectPinResult`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L4319) · [`SimModule::UnlockPin`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　换卡后，旧 PIN 错误回执只用通用失败结束原请求。发送解锁命令后替换同槽的 USIM 应用，再交付旧会话的密码错误回执
- 生产路径　SimModule::UnlockPin → SimPinUnlockRuntime::UnlockCard → SimModule::AcceptPinIoEvidence → SimPinUnlockRuntime::AcceptReply
- 替身　FakePinIoPort → SimPinIoPort；RecordingLegacyPinHostPort → SimLegacyPinHostPort
- 断言　旧请求以通用失败结束且不返回密码错误专用结果；替换应用仍 Locked；宿主可排空
- 边界　仅覆盖 Host 真实 Card 与兼容回执路径，设备回执由测试端口提供
- 断点　[`SimModule::UnlockPin`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2UnlockPin.ReplacedApplicationKeepsItsOwnLockedState`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L4285) · [`SimModule::UnlockPin`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　PIN 解锁和兼容回执 / Replaced Application Keeps Its Own Locked State。受控会话、锁状态和 PIN 设备回执
- 生产路径　SimModule::UnlockPin → SimModule::QueuePinEntry → SimPinUnlockRuntime::Unlock → SimPinUnlockRuntime::UnlockCard ⇢ 后续输入/回执：SimModule::AcceptPinIoEvidence → SimModule::StopAcceptingAndDrain
- 替身　FakePinIoPort → SimPinIoPort；RecordingLegacyPinHostPort → SimLegacyPinHostPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort
- 断言　ASSERT_EQ(fixture.simHost_->simResults_.size(), 1u) | EXPECT_EQ(fixture.simHost_->simResults_[0].simStatus_, TELEPHONY_ERR_RIL_CMD_FAIL) | EXPECT_EQ(module->ReadLockState(*replacement), SimCardLockState::Locked)
- 边界　真实 SIM PIN 和产品回调传输
- 断点　[`SimModule::UnlockPin`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2UnlockPin.TransportFailureAndWaitExpirationUseDistinctOriginalErrors`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L4240) · [`SimModule::UnlockPin`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　PIN 解锁和兼容回执 / Transport Failure And Wait Expiration Use Distinct Original Errors。受控会话、锁状态和 PIN 设备回执
- 生产路径　SimModule::UnlockPin → SimModule::QueuePinEntry → SimPinUnlockRuntime::Unlock → SimPinUnlockRuntime::UnlockCard ⇢ 后续输入/回执：SimModule::AcceptPinIoEvidence → SimModule::StopAcceptingAndDrain
- 替身　FakePinIoPort → SimPinIoPort；RecordingLegacyPinHostPort → SimLegacyPinHostPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort
- 断言　EXPECT_EQ(fixture.simHost_->simResults_[1].simStatus_, CORE_ERR_SIM_CARD_UPDATE_FAILED) | EXPECT_FALSE(fixture.simHost_->simResults_[1].simUnlockResult_) | EXPECT_EQ(fixture.simHost_->simResults_.size(), 2u)
- 边界　真实 SIM PIN 和产品回调传输
- 断点　[`SimModule::UnlockPin`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2UnlockPin.WrongPasswordPreservesSuccessfulApiAndRemainingAttemptsAcrossTwoCards`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L4199) · [`SimModule::UnlockPin`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　PIN 解锁和兼容回执 / Wrong Password Preserves Successful Api And Remaining Attempts Across Two Cards。受控会话、锁状态和 PIN 设备回执
- 生产路径　SimModule::UnlockPin → SimModule::QueuePinEntry → SimPinUnlockRuntime::Unlock → SimPinUnlockRuntime::UnlockCard ⇢ 后续输入/回执：SimModule::AcceptPinIoEvidence → SimModule::StopAcceptingAndDrain
- 替身　FakePinIoPort → SimPinIoPort；RecordingLegacyPinHostPort → SimLegacyPinHostPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort
- 断言　EXPECT_EQ(wrong.simUnlockResult_, -1) | EXPECT_EQ(module->ReadLockState(*first), SimCardLockState::Locked) | EXPECT_EQ(module->ReadLockState(*second), SimCardLockState::NotReady)
- 边界　真实 SIM PIN 和产品回调传输
- 断点　[`SimModule::UnlockPin`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2UnlockPin.WrongThenSuccessfulUsesOriginalApiContract`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L3704) · [`SimModule::UnlockPin`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　PIN 解锁和兼容回执 / Wrong Then Successful Uses Original Api Contract。受控会话、锁状态和 PIN 设备回执
- 生产路径　SimModule::UnlockPin → SimModule::QueuePinEntry → SimPinUnlockRuntime::Unlock → SimPinUnlockRuntime::UnlockCard ⇢ 后续输入/回执：SimModule::AcceptPinIoEvidence → SimModule::StopAcceptingAndDrain
- 替身　FakePinIoPort → SimPinIoPort；RecordingLegacyPinHostPort → SimLegacyPinHostPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort
- 断言　EXPECT_EQ(module->ReadLockState(*session), SimCardLockState::Locked) | EXPECT_EQ(module->ReadLockState(*session), SimCardLockState::NotReady)
- 边界　真实 SIM PIN 和产品回调传输
- 断点　[`SimModule::UnlockPin`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2UnlockPuk.CharacterizesUnobservedRemovedAndUnavailableDevice`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L3876) · [`SimModule::UnlockPuk`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　PUK 解锁和原设备请求 / Characterizes Unobserved Removed And Unavailable Device。受控会话、锁状态和 PUK 设备回执
- 生产路径　SimModule::UnlockPuk → SimModule::QueuePinEntry → SimPinUnlockRuntime::UnlockPuk → SimPinUnlockRuntime::UnlockCard ⇢ 后续输入/回执：SimModule::InvalidateVerifiedCard → SimModule::StopAcceptingAndDrain
- 替身　FakePinIoPort → SimPinIoPort；RecordingLegacyPinHostPort → SimLegacyPinHostPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort
- 断言　EXPECT_EQ(fixture.simIo_->simPukCommands_.front().simTicket_.simSession_, *application) | EXPECT_FALSE(module->ReadLockState(*application)) | EXPECT_EQ(fixture.simIo_->simPukCommands_.size(), 1u)
- 边界　真实 SIM PUK 和产品回调传输
- 断点　[`SimModule::UnlockPuk`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2UnlockPuk.ConfirmsOnlyOriginalCommandAndRetainsSharedResourceUntilDeviceEnd`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L3809) · [`SimModule::UnlockPuk`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　PUK 解锁和原设备请求 / Confirms Only Original Command And Retains Shared Resource Until Device End。受控会话、锁状态和 PUK 设备回执
- 生产路径　SimModule::UnlockPuk → SimModule::QueuePinEntry → SimPinUnlockRuntime::UnlockPuk → SimPinUnlockRuntime::UnlockCard ⇢ 后续输入/回执：SimModule::AcceptPinIoEvidence → SimModule::StopAcceptingAndDrain
- 替身　FakePinIoPort → SimPinIoPort；RecordingLegacyPinHostPort → SimLegacyPinHostPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort
- 断言　EXPECT_EQ(fixture.simHost_->simResults_[2].simStatus_, TELEPHONY_ERR_RIL_CMD_FAIL) | EXPECT_EQ(module->ReadLockState(*session), SimCardLockState::Locked) | EXPECT_EQ(fixture.simHost_->simResults_.size(), 3u)
- 边界　真实 SIM PUK 和产品回调传输
- 断点　[`SimModule::UnlockPuk`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2UnlockPuk.WrongThenSuccessfulUsesOriginalApiContract`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L3746) · [`SimModule::UnlockPuk`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　PUK 解锁和原设备请求 / Wrong Then Successful Uses Original Api Contract。受控会话、锁状态和 PUK 设备回执
- 生产路径　SimModule::UnlockPuk → SimModule::QueuePinEntry → SimPinUnlockRuntime::UnlockPuk → SimPinUnlockRuntime::UnlockCard ⇢ 后续输入/回执：SimModule::AcceptPinIoEvidence → SimModule::StopAcceptingAndDrain
- 替身　FakePinIoPort → SimPinIoPort；RecordingLegacyPinHostPort → SimLegacyPinHostPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort
- 断言　EXPECT_EQ(fixture.simHost_->simResults_.size(), 2u) | EXPECT_TRUE(fixture.simIo_->simCommands_.empty()) | EXPECT_FALSE(module->FindBinding({0}))
- 边界　真实 SIM PUK 和产品回调传输
- 断点　[`SimModule::UnlockPuk`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2VoiceSms.CurrentRoleVersionRejectsPreMutationReload`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L5624) · [`SimAccountRoleProtocol::AcceptReloadSet`](../../role_assignment/account_role_protocol.h) · component_integration · sim_test_target_host

- 业务与输入　默认 Voice/SMS 分配和回执 / Current Role Version Rejects Pre Mutation Reload。受控双槽拓扑及角色 Provider 事务结果
- 生产路径　SimAccountRoleProtocol::AcceptReloadSet ⇢ 后续输入/回执：SimAccountRoleProtocol::NoteLocalRoleMutation
- 替身　无
- 断言　EXPECT_FALSE(protocol.Projection(false).at({40}).voice) | EXPECT_TRUE(protocol.Projection(true).at({40}).voice)
- 边界　独立生产组件规则；完整 SimModule 与真实宿主调用
- 断点　[`SimAccountRoleProtocol::AcceptReloadSet`](../../role_assignment/account_role_protocol.h)

### `AF2VoiceSms.DefaultSmsProviderAndNotificationContract`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L5417) · [`SimModule::SetDefaultSmsSlotId`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　默认 Voice/SMS 分配和回执 / Default Sms Provider And Notification Contract。两张已发现卡；选择与清除角色，模拟一次 Provider 拒绝及通知失败
- 生产路径　SimModule::SetDefaultSmsSlotId → SimModule::SetDefaultCallMessageRole → SimLegacyFacade::SetDefaultCallMessageRole → SetLegacyDefaultCallMessage → SimAssignmentService::SetDefaultRole
- 替身　FakeAssignmentRoleProviderPort → SimAssignmentRoleProviderPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；RecordingAssignmentOutputPort → SimAssignmentOutputPort
- 断言　角色选择/清除返回值，按 simId 的 Provider 写入序列，最终清除偏好，角色及账户通知，参数写入为零
- 边界　真实 Provider、产品权限及广播交付
- 断点　[`SimModule::SetDefaultSmsSlotId`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2VoiceSms.DefaultVoiceProviderAndNotificationContract`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L5397) · [`SimModule::SetDefaultVoiceSlotId`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　默认 Voice/SMS 分配和回执 / Default Voice Provider And Notification Contract。两张已发现卡；选择与清除角色，模拟一次 Provider 拒绝及通知失败
- 生产路径　SimModule::SetDefaultVoiceSlotId → SimModule::SetDefaultCallMessageRole → SimLegacyFacade::SetDefaultCallMessageRole → SetLegacyDefaultCallMessage → SimAssignmentService::SetDefaultRole
- 替身　FakeAssignmentRoleProviderPort → SimAssignmentRoleProviderPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；RecordingAssignmentOutputPort → SimAssignmentOutputPort
- 断言　角色选择/清除返回值，按 simId 的 Provider 写入序列，最终清除偏好，角色及账户通知，参数写入为零
- 边界　真实 Provider、产品权限及广播交付
- 断点　[`SimModule::SetDefaultVoiceSlotId`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2VoiceSms.InFlightVoiceOrdersOnlyIntersectingWriters`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L5437) · [`SimModule::SetDefaultVoiceSlotId`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　默认 Voice/SMS 分配和回执 / In Flight Voice Orders Only Intersecting Writers。受控双槽拓扑及角色 Provider 事务结果
- 生产路径　SimModule::SetDefaultVoiceSlotId → SimModule::SetDefaultCallMessageRole → SimLegacyFacade::SetDefaultCallMessageRole → SetLegacyDefaultCallMessage → SimAssignmentService::SetDefaultRole ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain → SimModule::ReconcileRoleProvider
- 替身　FakeAssignmentRoleProviderPort → SimAssignmentRoleProviderPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；RecordingAssignmentOutputPort → SimAssignmentOutputPort
- 断言　EXPECT_FALSE(module->ReconcileRoleProvider(pending->operation)) | EXPECT_EQ(provider->simWrites_.size(), independent ? 2u : 1u) | EXPECT_EQ(module->ReadAssignment().defaultVoice, SimSubscriptionId {41})
- 边界　真实 Provider、产品权限及广播交付
- 断点　[`SimModule::SetDefaultVoiceSlotId`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2VoiceSms.KnownPartialAndStaleAppliedNeverCommitCurrentRoles`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L5546) · [`SimModule::SetDefaultSmsSlotId`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　默认 Voice/SMS 分配和回执 / Known Partial And Stale Applied Never Commit Current Roles。受控双槽拓扑及角色 Provider 事务结果
- 生产路径　SimModule::SetDefaultSmsSlotId → SimModule::SetDefaultCallMessageRole → SimLegacyFacade::SetDefaultCallMessageRole → SetLegacyDefaultCallMessage → SimAssignmentService::SetDefaultRole ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
- 替身　FakeAssignmentRoleProviderPort → SimAssignmentRoleProviderPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；RecordingAssignmentOutputPort → SimAssignmentOutputPort
- 断言　EXPECT_FALSE(module->ReadAssignment().defaultVoice) | EXPECT_TRUE(f.simLive_.simInput_.simOutput_->roleChanges.empty()) | EXPECT_EQ(f.simHost_->simAccountsChanged_, 0u)
- 边界　真实 Provider、产品权限及广播交付
- 断点　[`SimModule::SetDefaultSmsSlotId`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2VoiceSms.LiveDualSimSelectsFourRolesThroughLegacyEntries`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L5294) · [`SimModule::SetDefaultVoiceSlotId`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　默认 Voice/SMS 分配和回执 / Live Dual Sim Selects Four Roles Through Legacy Entries。受控双槽拓扑及角色 Provider 事务结果
- 生产路径　SimModule::SetDefaultVoiceSlotId → SimModule::SetDefaultCallMessageRole → SimLegacyFacade::SetDefaultCallMessageRole → SetLegacyDefaultCallMessage → SimAssignmentService::SetDefaultRole ⇢ 后续输入/回执：SimModule::StopAcceptingAndDrain
- 替身　FakeAssignmentRoleProviderPort → SimAssignmentRoleProviderPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；RecordingAssignmentOutputPort → SimAssignmentOutputPort
- 断言　EXPECT_EQ(provider->simPersisted_[SimDefaultRole::Sms], 40) | EXPECT_EQ(f.simHost_->simAccountsChanged_, 4u) | EXPECT_EQ(f.simLive_.simInput_.simRadio_->simCommands_, 0u)
- 边界　真实 Provider、产品权限及广播交付
- 断点　[`SimModule::SetDefaultVoiceSlotId`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2VoiceSms.ManagerReloadUsesCurrentProviderRoleColumns`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L7887) · [`SimModule::ReloadAccounts`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　Apply covered Provider role columns to Manager reads without persisting SMS fallback。Active sparse accounts, certified current snapshots, and an independent Voice/SMS Provider
- 生产路径　SimModule::ReloadAccounts → SimTopologyService::ReloadAccounts → SimAssignmentService::AcceptReloadedRoleProjectionSet
- 替身　Provider role transactions and correlated account loads
- 断言　Actual writes populate the input row flags; covered reload imports each role, and cleared SMS only falls back at read
- 边界　Production in-place current reload with controlled Provider transport
- 断点　[`SimModule::ReloadAccounts`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimAssignmentService::AcceptReloadedRoleProjectionSet`](../../role_assignment/assignment_service.cpp)

### `AF2VoiceSms.PermissionsAndBindingRejectBeforeProvider`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L5586) · [`SimModule::SetDefaultVoiceSlotId`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　默认 Voice/SMS 分配和回执 / Permissions And Binding Reject Before Provider。受控双槽拓扑及角色 Provider 事务结果
- 生产路径　SimModule::SetDefaultVoiceSlotId → SimModule::SetDefaultCallMessageRole → SimLegacyFacade::SetDefaultCallMessageRole ⇢ 后续输入/回执：SimModule::ReconcileDiscovery → SimModule::StopAcceptingAndDrain
- 替身　FakeAssignmentRoleProviderPort → SimAssignmentRoleProviderPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；RecordingAssignmentOutputPort → SimAssignmentOutputPort
- 断言　EXPECT_EQ(f.simLive_.simModule_->SetDefaultSmsSlotId(-1, {7}), TELEPHONY_ERR_FAIL) | EXPECT_TRUE(provider->simWrites_.empty()) | EXPECT_TRUE(f.simLive_.simModule_->ReconcileDiscovery(plan.call))
- 边界　真实 Provider、产品权限及广播交付
- 断点　[`SimModule::SetDefaultVoiceSlotId`](../../infrastructure/assembly/sim_module_factory.cpp)

### `AF2VoiceSms.StaleUnknownVoiceEffectRetainsOnlyItsOriginalWriteSet`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L5491) · [`SimModule::SetDefaultVoiceSlotId`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　默认 Voice/SMS 分配和回执 / Stale Unknown Voice Effect Retains Only Its Original Write Set。受控双槽拓扑及角色 Provider 事务结果
- 生产路径　SimModule::SetDefaultVoiceSlotId → SimModule::SetDefaultCallMessageRole → SimLegacyFacade::SetDefaultCallMessageRole → SetLegacyDefaultCallMessage → SimAssignmentService::SetDefaultRole ⇢ 后续输入/回执：SimModule::InvalidateVerifiedCard → SimModule::ReconcileRoleProvider → SimModule::StopAcceptingAndDrain
- 替身　FakeAssignmentRoleProviderPort → SimAssignmentRoleProviderPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort；RecordingAssignmentOutputPort → SimAssignmentOutputPort
- 断言　EXPECT_EQ(provider->simWrites_.size(), 2u) | EXPECT_EQ(f.simLive_.simInput_.simOutput_->roleChanges.size(), 1u) | EXPECT_EQ(f.simHost_->simAccountsChanged_, 2u)
- 边界　真实 Provider、产品权限及广播交付
- 断点　[`SimModule::SetDefaultVoiceSlotId`](../../infrastructure/assembly/sim_module_factory.cpp)

### `ActivationCapacity.ConcurrentRequestsForTheLastUnitAdmitExactlyOne`

[测试源码](../cases/target/device/activation_capacity_test.cpp#L437) · [`SimActivationCapacityAdmission::Admit`](../../device/resource/activation_capacity_admission.cpp) · component_integration · sim_test_target_host

- 业务与输入　设备激活能力与合法组合准入 / Concurrent Requests For The Last Unit Admit Exactly One。上限四、三个端点已确认激活，多线程同时申请最后一个单位
- 生产路径　SimActivationCapacityAdmission::Admit → SimResourceBarrier::AcquireCapacity
- 替身　无；多个线程直接调用生产准入
- 断言　EXPECT_EQ(admitted.load(), 1u) | EXPECT_EQ(exhausted.load(), contenders - 1) | EXPECT_EQ(usage.simInFlight_, 1u)
- 边界　跨进程互斥及真实 Modem 准入
- 断点　[`SimActivationCapacityAdmission::Admit`](../../device/resource/activation_capacity_admission.cpp) → [`SimResourceBarrier::AcquireCapacity`](../../device/resource/resource_barrier.cpp)

### `ActivationCapacity.SettlementKeepsOrReturnsUnitsOnlyByEvidence`

[测试源码](../cases/target/device/activation_capacity_test.cpp#L493) · [`SimResourceBarrier::SettleCapacity`](../../device/resource/resource_barrier.cpp) · component_integration · sim_test_target_host

- 业务与输入　设备激活能力与合法组合准入 / Settlement Keeps Or Returns Units Only By Evidence。上限二的四个物理端点，依次覆盖未发送、已发送、失败、未知、恢复、去激活、迟到的去激活报告与会话失效
- 生产路径　SimResourceBarrier::SettleCapacity ⇢ 前置输入：SimActivationCapacityAdmission::Admit → SimResourceBarrier::MarkCapacitySent ⇢ 后续输入/回执：SimResourceBarrier::ReleaseCapacityOccupancy
- 替身　无；设备效果以生产证据结构输入
- 断言　EXPECT_EQ(fixture.simAdmission_.Admit(PhysicalCandidate(2), fixture.NextStep()).simReason_, EXHAUSTED) | EXPECT_EQ(fixture.simBarrier_.SettleCapacity(*failed, {failedStep, SimEffectKnowledge::ConfirmedNotApplied, true}), SimCapacitySettlement::RELEASED) | EXPECT_TRUE(fixture.simAdmission_.HasUnsettledAdmissions())
- 边界　P3.1 业务提交、Card 命令执行和真实设备去激活证据
- 断点　[`SimResourceBarrier::SettleCapacity`](../../device/resource/resource_barrier.cpp) → [`SimResourceBarrier::CancelCapacityNotSent`](../../device/resource/resource_barrier.cpp) → [`SimResourceBarrier::ReleaseCapacityOccupancy`](../../device/resource/resource_barrier.cpp)

### `ActivationCapacity.StartupOccupancyAndInvalidCapabilityFailClosed`

[测试源码](../cases/target/device/activation_capacity_test.cpp#L578) · [`SimActivationCapacityAdmission::AcceptInitialOccupancy`](../../device/resource/activation_capacity_admission.cpp) · component_integration · sim_test_target_host

- 业务与输入　设备激活能力与合法组合准入 / Startup Occupancy And Invalid Capability Fail Closed。启动占用未知、超限启动占用、设备自发激活及不一致能力声明
- 生产路径　SimActivationCapacityAdmission::AcceptInitialOccupancy → SimResourceBarrier::AcceptInitialCapacityOccupancy ⇢ 后续输入/回执：SimActivationCapacityAdmission::ObserveActiveEndpoint → SimActivationCapacityAdmission::RegisterCapability
- 替身　无；启动证据以生产证据结构输入
- 断言　EXPECT_EQ(closed.simAdmission_.Evaluate(PhysicalCandidate(0)).simReason_, SimActivationAdmissionReason::CAPACITY_CHECKING) | EXPECT_EQ(fixture.Usage("active").simHeld_, 3u) | EXPECT_FALSE(invalid.simCapabilityRegistered_)
- 边界　真实设备启动占用上报与运行期能力变化
- 断点　[`SimActivationCapacityAdmission::AcceptInitialOccupancy`](../../device/resource/activation_capacity_admission.cpp) → [`SimResourceBarrier::AcceptInitialCapacityOccupancy`](../../device/resource/resource_barrier.cpp) → [`SimActivationCapacityAdmission::RegisterCapability`](../../device/resource/activation_capacity_admission.cpp)

### `ActivationCapacityTableTestFixture.CapabilityDecidesEveryAdmission`

[测试源码](../cases/target/device/activation_capacity_test.cpp#L395) · [`SimActivationCapacityAdmission::Admit`](../../device/resource/activation_capacity_admission.cpp) · component_integration · sim_test_target_host

- 业务与输入　设备激活能力与合法组合准入 / Capability Decides Every Admission。表驱动的 pSIM/eSIM 端点目录、主机能力声明与逐次激活请求
- 生产路径　SimActivationCapacityAdmission::Admit → SimActivationCapacityAdmission::ResolveDemand → SimResourceBarrier::AcquireCapacity → SimResourceBarrier::CheckCapacity ⇢ 后续输入/回执：SimResourceBarrier::SettleCapacity
- 替身　无；ActivationCapabilityTestDataBuilder 仅构造主机能力声明
- 断言　EXPECT_EQ(evaluation.simReason_, attempt.simExpected_) | EXPECT_EQ(decision.simReason_, attempt.simExpected_) | EXPECT_EQ(limitingPool, attempt.simLimitingPool_)
- 边界　P3.1 激活用例、真实 Modem/eUICC 能力上报和产品组合策略
- 断点　[`SimActivationCapacityAdmission::Admit`](../../device/resource/activation_capacity_admission.cpp) → [`SimActivationCapacityAdmission::ResolveDemand`](../../device/resource/activation_capacity_admission.cpp) → [`SimResourceBarrier::AcquireCapacity`](../../device/resource/resource_barrier.cpp)

### `CoreManagerInnerCompatibility.IsolatedQueryPerformance`

[测试源码](../cases/target/replacement/core_manager_inner_compatibility_test.cpp#L183) · [`CoreManagerInner::QueryImsSwitch`](../../../../frameworks/native/src/core_manager_inner.cpp) · service_integration · sim_test_replacement_target_host

- 业务与输入　CMI IMS consumer latency, allocation and multithread throughput。Real CMI function and deterministic Query-only Manager; no Provider, RIL or persistence cost
- 生产路径　CoreManagerInner::QueryImsSwitch → ISimManager::QueryImsSwitch
- 替身　allocation-free deterministic ISimManager Query substitute
- 断言　Zero Query-path allocations after warm-up; stable result/out; batch median/P95 and four-thread throughput recorded
- 边界　Host CMI microbenchmark, not OpenHarmony product performance
- 断点　[`OHOS::Telephony::CoreManagerInner::QueryImsSwitch`](../../../../frameworks/native/src/core_manager_inner.cpp)

### `CoreManagerInnerCompatibility.PreservesDefaultDelegationAndReadiness`

[测试源码](../cases/target/replacement/core_manager_inner_compatibility_test.cpp#L138) · [`CoreManagerInner::QueryImsSwitch`](../../../../frameworks/native/src/core_manager_inner.cpp) · service_integration · sim_test_replacement_target_host

- 业务与输入　Default Legacy CMI OnInit and IMS delegation compatibility。Real CoreManagerInner singleton with deterministic Manager substitutes
- 生产路径　CoreManagerInner::QueryImsSwitch → ISimManager::QueryImsSwitch
- 替身　deterministic ISimManager Query-only substitute
- 断言　Null OnInit readiness remains true; missing Manager error/out, normal delegation, replacement and null publication remain unchanged
- 边界　Linux direct production CMI entry; real Legacy Provider/Owner compatibility remains in the IMS replacement and full Admission suites
- 断点　[`OHOS::Telephony::CoreManagerInner::QueryImsSwitch`](../../../../frameworks/native/src/core_manager_inner.cpp) → [`OHOS::Telephony::CoreManagerInner::OnInit`](../../../../frameworks/native/src/core_manager_inner.cpp)

### `CoreManagerInnerCompatibility.UnpublishedQueryCannotEnterConcurrentPublication`

[测试源码](../cases/target/replacement/core_manager_inner_host_race_test.cpp#L54) · [`CoreManagerInner::QueryImsSwitch`](../../../../frameworks/native/src/core_manager_inner.cpp) · service_integration · sim_test_replacement_target_host

- 业务与输入　CMI Host pre-publication query isolation。One query classified before publication and deterministically suspended at the Host boundary
- 生产路径　CoreManagerInner::QueryImsSwitch
- 替身　deterministic Query-only Manager and one-shot Host boundary hook
- 断言　Missing publication returns the original error/out without touching CMI or the concurrently published Manager
- 边界　replacement Host publication race; default CMI code remains direct
- 断点　[`OHOS::Telephony::CoreManagerInner::QueryImsSwitch`](../../../../frameworks/native/src/core_manager_inner.cpp)

### `DefaultRoleReplacement.AssignThroughCoreManagerInner`

[测试源码](../cases/target/replacement/default_role_replacement_test.cpp#L160) · [`CoreManagerInner::SetDefaultCellularDataSlotId`](../../../../frameworks/native/src/core_manager_inner.cpp) · service_integration · sim_test_replacement_target_host

- 业务与输入　Default Data Voice and SMS assignment through the real CMI consumer。Two active subscriptions with sparse SIM identities and one authoritative graph per ELF
- 生产路径　CoreManagerInner::SetDefaultCellularDataSlotId → ISimManager ⇢ SimModule::SetManagerDefaultRole → SimAssignmentService::SetDefaultRole
- 替身　RIL bootstrap, system parameters, DataShare role provider and notifications
- 断言　Slot and SIM getters, distinct role owners, ordered persistence and notifications, repeat and clear, failures
- 边界　Linux eSIM-off two bound accounts; undefined Legacy empty-cache-row Data broadcast excluded
- 断点　[`OHOS::Telephony::CoreManagerInner::SetDefaultCellularDataSlotId`](../../../../frameworks/native/src/core_manager_inner.cpp) → [`SimAssignmentService::SetDefaultRole`](../../role_assignment/assignment_service.cpp)

### `DefaultRoleReplacement.DrainsAcceptedRoleWrite`

[测试源码](../cases/target/replacement/default_role_replacement_test.cpp#L215) · [`CoreManagerInner::SetDefaultVoiceSlotId`](../../../../frameworks/native/src/core_manager_inner.cpp) · service_integration · sim_test_replacement_target_host

- 业务与输入　Role publication and completion during coordinated CMI Stop。Two active accounts, failed startup parameter read and one externally blocked Provider write
- 生产路径　CoreManagerInner::SetDefaultVoiceSlotId → ISimManager ⇢ SimAssignmentService::SetDefaultRole
- 替身　Controlled role Provider, RIL bootstrap and notification port
- 断言　Concurrent reads observe previous roles, Stop seals admission, admitted write finishes before release
- 边界　In-process replacement and synchronous role Provider completion
- 断点　[`OHOS::Telephony::CoreManagerInner::SetDefaultVoiceSlotId`](../../../../frameworks/native/src/core_manager_inner.cpp) → [`SimAssignmentService::SetDefaultRole`](../../role_assignment/assignment_service.cpp)

### `DefaultRoleReplacement.ObservesEmptyCacheWithoutAccounts`

[测试源码](../cases/target/replacement/default_role_replacement_test.cpp#L306) · [`CoreManagerInner::SetDefaultCellularDataSlotId`](../../../../frameworks/native/src/core_manager_inner.cpp) · service_integration · sim_test_replacement_target_host

- 业务与输入　Observe the actual CMI Data behavior with no current account and no Legacy cache row。All cards absent, empty Provider, multi-slot Manager published in both ELFs
- 生产路径　CoreManagerInner::SetDefaultCellularDataSlotId → ISimManager
- 替身　Absent card replies, empty Provider and controlled parameter and notification ports
- 断言　Invalid slots leave the parameter untouched; legal empty slots commit memory after parameter success and failure
- 边界　CD-ROLE-01 and CD-ROLE-02, including no Data subscription publication from an empty cache
- 断点　[`OHOS::Telephony::CoreManagerInner::SetDefaultCellularDataSlotId`](../../../../frameworks/native/src/core_manager_inner.cpp)

### `DefaultRoleReplacement.ObservesEmptySlotBesideCurrentAccounts`

[测试源码](../cases/target/replacement/default_role_replacement_test.cpp#L345) · [`CoreManagerInner::SetDefaultCellularDataSlotId`](../../../../frameworks/native/src/core_manager_inner.cpp) · service_integration · sim_test_replacement_target_host

- 业务与输入　Observe Data selection and Voice/SMS defaults beside an unbound slot。Two current accounts and a third legal slot with no card or account
- 生产路径　CoreManagerInner::SetDefaultCellularDataSlotId → ISimManager
- 替身　Two synthetic cards, controlled Provider, parameter, and notification ports
- 断言　Observe Data write success/failure and announcement envelope; check Voice clear and SMS active fallback
- 边界　CD-ROLE-02 permits only the two Legacy undefined-identity publication envelopes
- 断点　[`OHOS::Telephony::CoreManagerInner::SetDefaultCellularDataSlotId`](../../../../frameworks/native/src/core_manager_inner.cpp)

### `DefaultRoleReplacement.ReloadsIndependentPersistedRoles`

[测试源码](../cases/target/replacement/default_role_replacement_test.cpp#L393) · [`CoreManagerInner::SetDefaultVoiceSlotId`](../../../../frameworks/native/src/core_manager_inner.cpp) · service_integration · sim_test_replacement_target_host

- 业务与输入　Voice and SMS persist independently, and clear survives a new CMI graph over the same Provider。Two active account rows and an empty slot, followed by startup with no current rows
- 生产路径　CoreManagerInner::SetDefaultVoiceSlotId → ISimManager ⇢ SimAssignmentService::InitializeManagerRoleProjection
- 替身　Retained Provider data, RIL, parameters and event outputs
- 断言　Independent writes and clears; reload preserves selected Voice and SMS, then Voice unset and SMS fallback
- 边界　Reopened CMI graphs and the same external Provider state; in-place Target reload is tested separately
- 断点　[`OHOS::Telephony::CoreManagerInner::SetDefaultVoiceSlotId`](../../../../frameworks/native/src/core_manager_inner.cpp)

### `FourEndpointServiceTestFixture.FourCardsDiscoverAndTakeRolesThroughSharedLibrary`

[测试源码](../cases/target/shared/sim_service_shared_test.cpp#L517) · [`CreateSimServiceModule`](../../infrastructure/assembly/sim_service_module.cpp) · object_graph_integration · sim_test_target_shared_host

- 业务与输入　多卡演进 / 真实共享库中四卡发现、Primary 与默认角色。独立 Host SO，四个物理端点共享两个 Modem 成员，四张卡依次发现
- 生产路径　CreateSimServiceModule → CreateCoreSimModule ⇢ 后续输入/回执：SimModule::SetPrimarySlotId → SimModule::AcceptRadioDeviceResult → SimModule::SetDefaultVoiceSlotId
- 替身　双 USIM Scenario 的 EF、Radio、参数、Provider、账户 Store、Wait、通知和调度端口；FakeFourEndpointLegacyHostPort → SimLegacyPrimaryHostPort
- 断言　EXPECT_EQ(request.simMember_->simNativeMember_, 200u) | EXPECT_EQ(request.simTarget_, request.simMember_->simRoute_) | EXPECT_EQ(view.simDefaultVoice_, CARD_D.simSubscription_)
- 边界　Host ELF 中的真实 Target 图和模拟外部端口；原生 HDI、真实 Modem 与产品四卡能力单独验收
- 断点　[`CreateSimServiceModule`](../../infrastructure/assembly/sim_service_module.cpp) → [`CreateCoreSimModule`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimAssignmentService::FindEffectiveCallMessageBindings`](../../role_assignment/assignment_service.cpp)

### `ImsReplacement.AcceptedProviderCallFinishesBeforePublicationRevocation`

[测试源码](../cases/target/replacement/ims_replacement_test.cpp#L199) · [`CoreManagerInner::QueryImsSwitch`](../../../../frameworks/native/src/core_manager_inner.cpp) · service_integration · sim_test_replacement_target_host

- 业务与输入　CMI 已接纳 IMS 请求在关闭期间完成。Manager 已发布，下一次 Provider 读取可确定性阻塞
- 生产路径　CoreManagerInner::QueryImsSwitch ⇢ ISimManager::QueryImsSwitch ⇢ external Provider blocked read ⇢ Host Stop/Drain
- 替身　Provider、RIL/Radio、scheduler 与参数边界
- 断言　关闭后新调用被拒绝；已接纳调用保留原输出；撤发等待该调用退出
- 边界　Linux 串行/可控并发 CMI IMS，产品 IPC 和真实设备另验
- 断点　[`OHOS::Telephony::CoreManagerInner::QueryImsSwitch`](../../../../frameworks/native/src/core_manager_inner.cpp)

### `ImsReplacement.ConcurrentStopIsIdempotent`

[测试源码](../cases/target/replacement/ims_replacement_test.cpp#L282) · [`SimModule::StopAcceptingAndDrain`](../../infrastructure/assembly/sim_module_factory.cpp) · service_integration · sim_test_replacement_target_host

- 业务与输入　Host 并发 Stop 保持单次排空语义。Legacy 或 Target Manager 已发布
- 生产路径　SimModule::StopAcceptingAndDrain → serialized graph drain ⇢ idempotent revocation
- 替身　external Provider and platform ports
- 断言　并发调用均成功；不重复开放、不死锁、不重复释放
- 边界　Linux Legacy/Target 关闭并发，真实设备停止另验
- 断点　[`SimModule::StopAcceptingAndDrain`](../../infrastructure/assembly/sim_module_factory.cpp)

### `ImsReplacement.DrainFailureRetainsAndRetriesOriginalModule`

[测试源码](../cases/target/replacement/ims_replacement_test.cpp#L238) · [`SimModule::StopAcceptingAndDrain`](../../infrastructure/assembly/sim_module_factory.cpp) · service_integration · sim_test_replacement_target_host

- 业务与输入　Target EF 在途责任阻止排空和重建。Target SO 已发布且二阶段 ICCID 读取进入 ReadBinary
- 生产路径　SimModule::StopAcceptingAndDrain ⇢ original EF completion ⇢ next-instance epoch rejection
- 替身　EF Host transport、Radio、账户 Store、scheduler、Provider
- 断言　Drain 失败不得撤发/释放；原 EF 完成后可重试；旧 ticket 不能写入新图；Legacy 标记不适用
- 边界　Target 真实共享库 EF 生命周期；真实 RIL/HDI 产品证据仍待验
- 断点　[`SimModule::StopAcceptingAndDrain`](../../infrastructure/assembly/sim_module_factory.cpp)

### `ImsReplacement.FactoryFailureAndPartialPublicationRemainUnready`

[测试源码](../cases/target/replacement/ims_replacement_test.cpp#L156) · [`CreateSimServiceModule`](../../infrastructure/assembly/sim_service_module.cpp) · object_graph_integration · sim_test_replacement_target_host

- 业务与输入　Target Factory 失败及已创建未发布阶段。eSIM-off Target SO 可加载，缺少必需参数 HostPort
- 生产路径　CreateSimServiceModule ⇢ BindHostPorts failure or unpublished Manager ⇢ lifecycle Publish
- 替身　Host parameter、Provider、账户、Radio 和 scheduler 端口
- 断言　失败阶段精确且不改变 CMI ready；对象创建不等于发布；发布后才可查询
- 边界　Target Linux Factory/CMI Host 阶段；Legacy 产品启动失败映射保持既有门禁
- 断点　[`CreateSimServiceModule`](../../infrastructure/assembly/sim_service_module.cpp)

### `ImsReplacement.QueryThroughCoreManagerInner`

[测试源码](../cases/target/replacement/ims_replacement_test.cpp#L56) · [`CoreManagerInner::QueryImsSwitch`](../../../../frameworks/native/src/core_manager_inner.cpp) · service_integration · sim_test_replacement_target_host

- 业务与输入　Real CMI consumer replacement for IMS preference reads。One authoritative SIM graph per ELF, slot 1 bound and slot 0 unbound
- 生产路径　CoreManagerInner::QueryImsSwitch → ISimManager::QueryImsSwitch ⇢ SimTopologyService::QueryImsPreference
- 替身　External Provider, account startup facts, Radio, scheduler and system parameters
- 断言　Per-call result/out, Provider ICCID and query count, exact CD-02 delta, no write side effects
- 边界　L3 Linux IMS preference read with eSIM off and serial CMI calls
- 断点　[`OHOS::Telephony::CoreManagerInner::QueryImsSwitch`](../../../../frameworks/native/src/core_manager_inner.cpp)

### `ImsReplacement.UnifiedHostLifecycleRebuild`

[测试源码](../cases/target/replacement/ims_replacement_test.cpp#L105) · [`CoreManagerInner::QueryImsSwitch`](../../../../frameworks/native/src/core_manager_inner.cpp) · service_integration · sim_test_replacement_target_host

- 业务与输入　Linux Host assembly publication stop revocation and same-process replacement。One initialized backend graph for each ELF configuration
- 生产路径　CoreManagerInner::QueryImsSwitch → ISimManager::QueryImsSwitch ⇢ real Legacy/Target business graph
- 替身　External Provider, RIL/Radio, scheduler and system parameters
- 断言　Closed and revoked return values remain distinct; old control block expires; new generation is queryable; shared external port survives
- 边界　eSIM-off same-process one implementation rebuild for Legacy and Target
- 断点　[`OHOS::Telephony::CoreManagerInner::QueryImsSwitch`](../../../../frameworks/native/src/core_manager_inner.cpp) → [`SimModule::StopAcceptingAndDrain`](../../infrastructure/assembly/sim_module_factory.cpp)

### `MigrationP11T01.DeviceFactsDriveLabelsAndSlotWideRemoval`

[测试源码](../cases/target/migration/p1_1_t01_test.cpp#L849) · [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　设备 SIM 布局决定新卡标签；无当前 Binding 时按槽清理陈旧账户。双槽目录及可控 Device 事实，账户库能保存并区分多个同槽持久行
- 生产路径　SimTopologyService::DiscoverAccount → SimAccountStoreAdapter::WriteDiscoveredAccount ⇢ SimTopologyService::ForgetSlotAccounts → SimTopologyService::RemoveSlotAccounts → SimAccountStoreAdapter::WriteRemoval
- 替身　FakeP11T01AccountTable → SimAccountStore；受控 Device 事实读取函数
- 断言　双物理、物理和 eSIM 混合、MEP/TSTS 厂商覆盖及占位标签；同槽所有陈旧行更新，邻槽保留
- 边界　Host 的 Account 生产策略和 Provider 写计划，设备事实读取由 Host 提供
- 断点　[`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) → [`SimTopologyService::ForgetSlotAccounts`](../../account/topology_service.cpp)

### `MigrationP11T01.DiscoveryOmitsUnspecifiedLabelFromProviderWrite`

[测试源码](../cases/target/migration/p1_1_t01_test.cpp#L710) · [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　账户重插未提供标签时保留已有标签并省略持久化标签列。账户库含当前 ICCID 的历史行和标签，观察不提供标签
- 生产路径　SimTopologyService::DiscoverAccount → SimAccountStore::WriteDiscoveredAccount → SimTopologyService::PublishDiscoveredAccount
- 替身　FakeP11T01AccountTable → SimAccountStore；StubRejectingRemovalMetadataPort → SimAccountMetadataProviderPort
- 断言　重插建立原订阅绑定，写入位置列并省略标签列，库和两个读视图保留已有标签
- 边界　覆盖 Host 写计划和读视图，产品参数来源与实际 Provider 留待联验
- 断点　[`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) → [`SimTopologyService::PublishDiscoveredAccount`](../../account/topology_service.cpp)

### `MigrationP11T01.DiscoveryReadsStoredLabelWhenHistoryHasNoLabel`

[测试源码](../cases/target/migration/p1_1_t01_test.cpp#L749) · [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　重插已有账户时，历史缓存未知的标签可从本次 Provider 匹配结果读取。历史先载入无标签行，随后存储端有明确标签，观察仍不要求写标签
- 生产路径　SimTopologyService::DiscoverAccount → SimTopologyService::PublishDiscoveredAccount ⇢ 后续输入/回执：SimTopologyService::ReloadAccounts
- 替身　FakeP11T01AccountTable → SimAccountStore；StubRejectingRemovalMetadataPort → SimAccountMetadataProviderPort
- 断言　Target 发现写入不带标签列，重新生成的 Current 采用已匹配的存量标签，Historical 独立重载后取得同一标签
- 边界　Host 账户发现与重载，设备标签事实和真实 Provider 由产品联验
- 断点　[`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) → [`SimTopologyService::PublishDiscoveredAccount`](../../account/topology_service.cpp)

### `MigrationP11T01.HistoricalListPreservesCacheAndRedactsPrivateFields`

[测试源码](../cases/target/migration/p1_1_t01_test.cpp#L1108) · [`SimLegacyAccountQuery::GetAllSimAccountInfoList`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　GET_ALL 从独立历史缓存读取稀疏身份、未绑定行和权限裁剪结果。Provider 有两条不同身份的记录，一条已离槽且 inactive
- 生产路径　SimLegacyAccountQuery::GetAllSimAccountInfoList → SimTopologyService::ReadHistoricalAccounts → SimAccountRegistry::ReadHistoricalAccounts
- 替身　FakeP11T01AccountTable → SimAccountStore
- 断言　Current 单独重载不替换历史；GET_ALL 包含 inactive 行，denied 清除号码和 ICCID；失败读保留缓存，成功空图像清空
- 边界　Host 业务返回和缓存投影；真实权限、Core 槽裁剪与原生 IPC 继续由产品验证
- 断点　[`SimLegacyAccountQuery::GetAllSimAccountInfoList`](../../account/topology_service.cpp) → [`SimTopologyService::ReadHistoricalAccounts`](../../account/topology_service.cpp)

### `MigrationP11T01.PhysicalLabelFallbackUsesCatalogOrderAcrossSparseSlots`

[测试源码](../cases/target/migration/p1_1_t01_test.cpp#L681) · [`DefaultLegacyPhysicalSlotLabel`](../../account/topology_service.cpp) · production_function_unit · sim_test_target_host

- 业务与输入　默认物理标签的本地顺序计算使用配置顺序，跳过非物理端点。乱序稀疏槽号之间混有物理、受限物理及 eUICC 端点
- 生产路径　DefaultLegacyPhysicalSlotLabel → SimSlotCatalog::Slots
- 替身　无
- 断言　物理槽号 9 和 2 分别得到 1 和 2，eUICC 和未登记槽不生成标签
- 边界　仅验证现有物理顺序辅助函数，设备配置和真实默认标签策略待生产接线
- 断点　[`DefaultLegacyPhysicalSlotLabel`](../../account/topology_service.cpp)

### `MigrationP11T01.PresenceFollowsThePhysicalCard`

[测试源码](../cases/target/migration/p1_1_t01_test.cpp#L1087) · [`SimLegacyAccountQuery::IsValidData`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　物理卡在位与槽位装配分离的 Legacy/Target 行为等价验证（SIM-ACCOUNT-CARD-PRESENCE）。两物理槽已装配且邻槽已加载账户；观测槽在无卡、无身份有卡、拔出、有账户有卡、再拔出五态间切换
- 生产路径　SimLegacyAccountQuery::IsValidData → SimCardObservationRuntime::ReadPhysicalState → SimLegacyAccountQuery::GetSimId → SimLegacyAccountQuery::GetSimAccountInfo
- 替身　FakeP11T01AccountTable → SimAccountStore；PhysicalPairFacts → 双物理槽 Device 事实；FakeAssignmentParameterPort、RecordingRadioExecutionPort、RecordingAssignmentOutputPort、RecordingLegacyIntCompletionPort → 角色与输出端口
- 断言　与 LegacyAccountCompatibility.PresenceFollowsThePhysicalCard 共享 15 行 BehaviorTrace，证明 IsValidData 仅由 Card 物理态决定而非槽位装配，并区分 no-card 与 not-loaded
- 边界　覆盖 Card 物理观察与 Account 查询协作；真实 RIL 卡态上报链路归后续任务
- 断点　[`SimLegacyAccountQuery::IsValidData`](../../account/topology_service.cpp) → [`SimLegacyAccountQuery::GetSimAccountInfo`](../../account/topology_service.cpp)

### `MigrationP11T01.PreservesCharacterizedBehavior`

[测试源码](../cases/target/migration/p1_1_t01_test.cpp#L481) · [`SimLegacyAccountQuery::GetSlotId`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　P1.1-T01 稀疏身份 7/101 的活动槽查询、首命中、历史无绑定保留（CD-04）、原槽被占与独立 Reload 视图。两物理槽装配完成，先验稀疏行 7 与 101 含名称/号码；Card 与 Account 实对象协同运行于受控内存表之上
- 生产路径　SimLegacyAccountQuery::GetSlotId → SimTopologyService::FindBinding → SimTopologyService::ReadAccount → SimLegacyAccountQuery::GetSimId → SimLegacyAccountQuery::GetTargetSimId → SimLegacyAccountQuery::ReadHistoricalAccount → ForgetAllData
- 替身　FakeP11T01AccountTable → SimAccountStore；PhysicalPairFacts → 双物理槽 Device 事实；FakeAssignmentParameterPort、RecordingRadioExecutionPort、RecordingAssignmentOutputPort、RecordingLegacyIntCompletionPort → 角色与输出端口
- 断言　验证无卡优先于账户槽非法，已加载账户列表按缓存判定，denied 脱敏，inactive 拔卡清除槽位并按约定重置存储 active，Historical 保留稀疏账户，读路径零写表
- 边界　覆盖 Account/Card 协同查询、解绑与独立重载契约；真实 DataShare Provider 桥接与 IPC 归后续任务
- 断点　[`SimLegacyAccountQuery::GetSlotId`](../../account/topology_service.cpp) → [`SimLegacyAccountQuery::GetTargetSimId`](../../account/topology_service.cpp) → [`ForgetAllData`](../../account/topology_service.cpp)

### `MigrationP11T01.ProviderRejectionPreservesBindingUntilRetrySucceeds`

[测试源码](../cases/target/migration/p1_1_t01_test.cpp#L1023) · [`ForgetAllData`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Provider 拒绝解绑写入后继续保留原绑定，重试成功后才刷新账户。已发现当前物理卡，底层账户库首次拒绝写入，随后恢复写入
- 生产路径　ForgetAllData → SimAccountStoreAdapter::WriteRemoval → SimTopologyService::AcceptCardRemoval → SimTopologyService::ReloadAccounts
- 替身　FakeP11T01AccountTable → SimAccountStore；StubRejectingRemovalMetadataPort → SimAccountMetadataProviderPort
- 断言　首次写入实际到达账户库；拒绝后绑定、账户数据和重载次数保持；重试成功清除当前绑定并保留历史账户
- 边界　覆盖注入账户库的装配路径；真实 Provider 按槽谓词及产品接入需单独验证
- 断点　[`ForgetAllData`](../../account/topology_service.cpp) → [`SimAccountStoreAdapter::WriteRemoval`](../../account/account_store_adapter.cpp)

### `MigrationP11T01.ReinsertionPreservesLabelChangedAfterMatch`

[测试源码](../cases/target/migration/p1_1_t01_test.cpp#L1179) · [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　混合布局第二位置回插保留匹配后由 Provider 确认的标签。已有账户保存在混合布局中，Provider 匹配后、写入前发生标签修改
- 生产路径　SimTopologyService::DiscoverAccount → SimAccountStoreAdapter::WriteDiscoveredAccount ⇢ SimTopologyService::ReloadAccounts
- 替身　FakeP11T01AccountTable → SimAccountStore；注入混合布局事实
- 断言　写计划省略标签列，保留 Provider 的并发新标签，重载后历史快照读到新值
- 边界　Host 同步交错和列掩码；真实 PROP 与厂商标签另行验证
- 断点　[`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) → [`SimTopologyService::ReloadAccounts`](../../account/topology_service.cpp)

### `MigrationP11T01.RemovalExcludesOnlySameSlotDiscovery`

[测试源码](../cases/target/migration/p1_1_t01_test.cpp#L977) · [`SimTopologyService::ForgetSlotAccounts`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　拔卡清理与同槽发现互斥，其他槽可独立发现。注册后尚未入库的发现与已进入 Provider 的发现分别遇到拔卡
- 生产路径　SimTopologyService::ForgetSlotAccounts → SimTopologyService::RemoveSlotAccounts → SimAccountStoreAdapter::WriteRemoval
- 替身　FakeP11T01AccountTable → SimAccountStore
- 断言　同槽重入被拒绝，旧观察失效，邻槽可写，失败后可以重试
- 边界　Provider 同步交错与原观察失效
- 断点　[`SimTopologyService::ForgetSlotAccounts`](../../account/topology_service.cpp) → [`SimTopologyService::RemoveSlotAccounts`](../../account/topology_service.cpp) → [`SimTopologyService::AdmitDiscovery`](../../account/topology_service.cpp)

### `MigrationP11T01.RemovalHonorsIndependentLabelAndActiveOptions`

[测试源码](../cases/target/migration/p1_1_t01_test.cpp#L793) · [`ForgetAllData`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　拔卡写计划独立控制标签列和激活列，同时释放原绑定。双槽各有一个账户，被拔卡的账户行已设为 inactive 且标签为 5
- 生产路径　ForgetAllData → SimAccountStoreAdapter::WriteRemoval → SimTopologyService::AcceptCardRemoval → SimTopologyService::ReloadAccounts
- 替身　FakeP11T01AccountTable → SimAccountStore；StubRejectingRemovalMetadataPort → SimAccountMetadataProviderPort
- 断言　四种列组合分别保留或重置原值，均只清除原槽绑定并保留历史行，邻槽保持稳定
- 边界　Host 验证给定开关的列处理，产品开关计算和按槽谓词由实际 Provider 联验
- 断点　[`ForgetAllData`](../../account/topology_service.cpp) → [`SimAccountStoreAdapter::WriteRemoval`](../../account/account_store_adapter.cpp)

### `MigrationP11T01.RemovalReplacementAndReload`

[测试源码](../cases/target/migration/p1_1_t01_test.cpp#L1066) · [`ForgetAllData`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　拔卡解绑、同槽换卡、旧卡回归与视图重载的 Legacy/Target 行为等价验证（SIM-ACCOUNT-REMOVAL-REPLACEMENT）。两物理槽装配完成且表为空；依次通过 Card 观察、Account 发现与 ForgetAllData 执行共享生命周期脚本
- 生产路径　ForgetAllData → SimTopologyService::RemoveSlotAccounts → SimAccountStore::WriteRemoval → SimTopologyService::ReloadAccounts → SimLegacyAccountQuery::GetSlotId → SimLegacyAccountQuery::GetSimAccountInfo
- 替身　FakeP11T01AccountTable → SimAccountStore；PhysicalPairFacts → 双物理槽 Device 事实；FakeAssignmentParameterPort、RecordingRadioExecutionPort、RecordingAssignmentOutputPort、RecordingLegacyIntCompletionPort → 角色与输出端口
- 断言　与 LegacyAccountCompatibility.RemovalReplacementAndReload 共享 77 行 BehaviorTrace，逐项核对槽号/身份映射、活动列表、邻槽不变性与落盘 slot/active/label
- 边界　覆盖内存持久化端口上的完整拔卡/换卡/回归/重载状态机；真实 DataShare Provider 事务归后续任务
- 断点　[`ForgetAllData`](../../account/topology_service.cpp) → [`SimLegacyAccountQuery::GetSlotId`](../../account/topology_service.cpp)

### `MigrationP11T02.LabelUsesOnlyIccidAndZeroResult`

[测试源码](../cases/target/migration/p1_1_t02_test.cpp#L435) · [`SimTopologyService::SetSimLabel`](../../account/topology_metadata.cpp) · service_integration · sim_test_target_host

- 业务与输入　标签只按 ICCID 单列更新。稀疏账户和邻账户均可读，标签分别收到零和正数回执
- 生产路径　SimTopologyService::SetSimLabel → SimAccountStoreAdapter::WriteLabel → SimTopologyService::SettleMetadataWrite → SimLegacyCompletion::CompleteLegacyInt
- 替身　FakeMetadataTable → SimAccountMetadataProviderPort / SimAccountStore，RecordingMetadataHost → SimLegacyOutputPort
- 断言　无效输入无写，零回执更新两视图并通知，正数保留已写行但不接纳缓存和通知
- 边界　控制物理卡态与 Provider 回执，不验证产品装配、权限或 IPC
- 断点　[`SimTopologyService::SetSimLabel`](../../account/topology_metadata.cpp) → [`SimTopologyService::SettleMetadataWrite`](../../account/topology_metadata.cpp)

### `MigrationP11T02.MissingHistoryKeepsNameAndSuppressesNotification`

[测试源码](../cases/target/migration/p1_1_t02_test.cpp#L400) · [`SimTopologyService::SetDisplayName`](../../account/topology_metadata.cpp) · service_integration · sim_test_target_host

- 业务与输入　改名部分成功后的错误和显式重试。本槽只有 Current，邻槽两视图均存在
- 生产路径　SimTopologyService::SetDisplayName → SimAccountStoreAdapter::WriteDisplayName → SimTopologyService::SettleMetadataWrite → SimLegacyCompletion::CompleteLegacyInt
- 替身　FakeMetadataTable → SimAccountMetadataProviderPort / SimAccountStore，RecordingMetadataHost → SimLegacyOutputPort
- 断言　每次独立写入均保留 Current 和行，返回越界，不补历史行，不通知，不重放
- 边界　控制物理卡态与 Provider 回执，不验证产品装配、权限或 IPC
- 断点　[`SimTopologyService::SetDisplayName`](../../account/topology_metadata.cpp) → [`SimTopologyService::SettleMetadataWrite`](../../account/topology_metadata.cpp)

### `MigrationP11T02.MissingIdentityPrecedesNameStoreCapability`

[测试源码](../cases/target/migration/p1_1_t02_test.cpp#L48) · [`SimTopologyService::SetDisplayName`](../../account/topology_metadata.cpp) · service_integration · sim_test_target_host

- 业务与输入　改名目标的身份检查先于资料存储能力。已装配槽位，发现端口不提供资料写入能力
- 生产路径　SimTopologyService::SetDisplayName → SimTopologyService::UpdateMetadata
- 替身　FakeDiscoveryAccountStore → SimAccountStore
- 断言　身份缺失返回 NoAccount，身份恢复后返回数据库写失败，两次均不写资料
- 边界　不涉及卡态、权限和产品数据库
- 断点　[`SimTopologyService::SetDisplayName`](../../account/topology_metadata.cpp)

### `MigrationP11T02.MissingNumberHistoryRetainsEachPartialWrite`

[测试源码](../cases/target/migration/p1_1_t02_test.cpp#L534) · [`SimSetShowNumberUseCase::StartAtExecutionPoint`](../../account/number/set_show_number_use_case.cpp) · service_integration · sim_test_target_host

- 业务与输入　历史号码缺行保留写卡和库的效果。本槽只有 Current，第二次由用户主动重试
- 生产路径　SimSetShowNumberUseCase::StartAtExecutionPoint → SimSetShowNumberUseCase::AcceptMsisdnResult → SimTopologyService::AcceptNumberAfterCardWrite → SimAccountStoreAdapter::WriteDisplayNumber → SimLegacyCompletion::CompleteShowNumber
- 替身　FakeMetadataTable → SimAccountMetadataProviderPort / SimAccountStore，RecordingMetadataHost → SimLegacyOutputPort，RecordingMetadataRuntime → SimShowNumberRuntimePort
- 断言　每个新请求各写卡、写库和回调一次，回调越界，Current 保留号码，历史无行，无通知
- 边界　只注入卡侧回执，不验证真实卡协议及 IPC 传输
- 断点　[`SimSetShowNumberUseCase::StartAtExecutionPoint`](../../account/number/set_show_number_use_case.cpp) → [`SimTopologyService::SettleMetadataWrite`](../../account/topology_metadata.cpp)

### `MigrationP11T02.PreservesCharacterizedBehavior`

[测试源码](../cases/target/migration/p1_1_t02_test.cpp#L309) · [`SimTopologyService::SetDisplayName`](../../account/topology_metadata.cpp) · service_integration · sim_test_target_host

- 业务与输入　改名区分无卡、身份未读和恢复后的稀疏账户。同槽先无卡，再模拟有卡未绑定，随后发现两张卡并重载
- 生产路径　SimTopologyService::SetDisplayName → SimAccountStoreAdapter::WriteDisplayName → SimTopologyService::SettleMetadataWrite → SimLegacyCompletion::CompleteLegacyInt
- 替身　FakeMetadataTable → SimAccountMetadataProviderPort / SimAccountStore，RecordingMetadataHost → SimLegacyOutputPort
- 断言　未解析身份零写零通知，恢复后只按 101 更新一列，重复请求各通知一次，邻槽不变
- 边界　控制物理卡态与 Provider 回执，不验证产品装配、权限或 IPC
- 断点　[`SimTopologyService::SetDisplayName`](../../account/topology_metadata.cpp) → [`SimTopologyService::SettleMetadataWrite`](../../account/topology_metadata.cpp)

### `MigrationP11T02.SparseNumberNotifiesBeforeOneCallback`

[测试源码](../cases/target/migration/p1_1_t02_test.cpp#L482) · [`SimSetShowNumberUseCase::StartAtExecutionPoint`](../../account/number/set_show_number_use_case.cpp) · service_integration · sim_test_target_host

- 业务与输入　稀疏账户写卡成功后单列写号并完成一次。两张卡已绑定，101 账户两个视图均存在
- 生产路径　SimSetShowNumberUseCase::StartAtExecutionPoint → SimSetShowNumberUseCase::AcceptMsisdnResult → SimTopologyService::AcceptNumberAfterCardWrite → SimAccountStoreAdapter::WriteDisplayNumber → SimLegacyCompletion::CompleteShowNumber
- 替身　FakeMetadataTable → SimAccountMetadataProviderPort / SimAccountStore，RecordingMetadataHost → SimLegacyOutputPort，RecordingMetadataRuntime → SimShowNumberRuntimePort
- 断言　卡回执前零写，确认后按 101 写入号码，先通知后回调，重复回执无副作用，重载隔离邻槽
- 边界　只注入卡侧回执，不验证真实卡协议及 IPC 传输
- 断点　[`SimSetShowNumberUseCase::StartAtExecutionPoint`](../../account/number/set_show_number_use_case.cpp) → [`SimTopologyService::SettleMetadataWrite`](../../account/topology_metadata.cpp)

### `MigrationP11T02.UnknownCardOrRejectedStoreNeverReplaysNumber`

[测试源码](../cases/target/migration/p1_1_t02_test.cpp#L583) · [`SimSetShowNumberUseCase::StartAtExecutionPoint`](../../account/number/set_show_number_use_case.cpp) · service_integration · sim_test_target_host

- 业务与输入　区分未知卡回执和写卡后拒写。先收到未知效果及晚回，再发起新请求并拒绝数据库写入
- 生产路径　SimSetShowNumberUseCase::StartAtExecutionPoint → SimSetShowNumberUseCase::AcceptMsisdnResult → SimTopologyService::AcceptNumberAfterCardWrite → SimAccountStoreAdapter::WriteDisplayNumber → SimLegacyCompletion::CompleteShowNumber
- 替身　FakeMetadataTable → SimAccountMetadataProviderPort / SimAccountStore，RecordingMetadataHost → SimLegacyOutputPort，RecordingMetadataRuntime → SimShowNumberRuntimePort
- 断言　晚回不补写，拒写不改缓存，每个回调只返回一次且均不通知
- 边界　只注入卡侧回执，不验证真实卡协议及 IPC 传输
- 断点　[`SimSetShowNumberUseCase::StartAtExecutionPoint`](../../account/number/set_show_number_use_case.cpp) → [`SimTopologyService::SettleMetadataWrite`](../../account/topology_metadata.cpp)

### `MigrationP11T02.ZeroRowsAndRejectedNamePreserveEveryView`

[测试源码](../cases/target/migration/p1_1_t02_test.cpp#L362) · [`SimTopologyService::SetDisplayName`](../../account/topology_metadata.cpp) · service_integration · sim_test_target_host

- 业务与输入　区分返回零与实际未写行。账户已在两视图，第一次写入确定成功，随后零行未改和拒绝写入
- 生产路径　SimTopologyService::SetDisplayName → SimAccountStoreAdapter::WriteDisplayName → SimTopologyService::SettleMetadataWrite → SimLegacyCompletion::CompleteLegacyInt
- 替身　FakeMetadataTable → SimAccountMetadataProviderPort / SimAccountStore，RecordingMetadataHost → SimLegacyOutputPort
- 断言　每次调用只有一个 Update，失败不更新行和缓存，不追加通知，重载保持原名称
- 边界　控制物理卡态与 Provider 回执，不验证产品装配、权限或 IPC
- 断点　[`SimTopologyService::SetDisplayName`](../../account/topology_metadata.cpp) → [`SimTopologyService::SettleMetadataWrite`](../../account/topology_metadata.cpp)

### `MigrationP11T03.AssignedNeighborCannotCaptureOriginalReservation`

[测试源码](../cases/target/migration/p1_1_t03_test.cpp#L683) · [`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　账户发现原票恢复 / 邻卡 ID 冲突。双实体槽初始为空，受控 Provider 独立提供匹配行、原写返回和同票列证据
- 生产路径　SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimTopologyService::RegisterCardDiscoveryObservation → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimModule::ReconcileDiscovery → SimTopologyService::ReconcileDiscovery → SimModule::StopAcceptingAndDrain
- 替身　FaultInjectingDiscoveryTable → SimAccountStoreAdapter 的发现和资料端口，FakeBlackBoxScheduler → 调度端口，RecordingBlackBoxOutputPort → 角色输出
- 断言　邻卡 ID 不能占用本次角色预留，同票纠正身份后不改邻卡绑定
- 边界　Host 模块，真实 DataShare 回执、权限和产品通知未验证
- 断点　[`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) → [`SimTopologyService::ReconcileDiscovery`](../../account/topology_service.cpp)

### `MigrationP11T03.ConfirmationCannotSettleUnwrittenColumns`

[测试源码](../cases/target/migration/p1_1_t03_test.cpp#L847) · [`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　账户发现原票恢复 / 写入确认与未写列冲突。双实体槽初始为空，受控 Provider 独立提供匹配行、原写返回和同票列证据
- 生产路径　SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimTopologyService::RegisterCardDiscoveryObservation → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimModule::ReconcileDiscovery → SimTopologyService::ReconcileDiscovery → SimModule::StopAcceptingAndDrain
- 替身　FaultInjectingDiscoveryTable → SimAccountStoreAdapter 的发现和资料端口，FakeBlackBoxScheduler → 调度端口，RecordingBlackBoxOutputPort → 角色输出
- 断言　同次和跨次全未写遇到写入确认时均保留原票，未伪造全未写处置
- 边界　Host 模块，真实 DataShare 回执、权限和产品通知未验证
- 断点　[`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) → [`SimTopologyService::ReconcileDiscovery`](../../account/topology_service.cpp)

### `MigrationP11T03.ConflictNeedsOneCompleteOriginalDisposition`

[测试源码](../cases/target/migration/p1_1_t03_test.cpp#L554) · [`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　账户发现原票恢复 / 冲突隔离及调查更正。双实体槽初始为空，受控 Provider 独立提供匹配行、原写返回和同票列证据
- 生产路径　SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimTopologyService::RegisterCardDiscoveryObservation → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimModule::ReconcileDiscovery → SimTopologyService::ReconcileDiscovery → SimModule::StopAcceptingAndDrain
- 替身　FaultInjectingDiscoveryTable → SimAccountStoreAdapter 的发现和资料端口，FakeBlackBoxScheduler → 调度端口，RecordingBlackBoxOutputPort → 角色输出
- 断言　交叠、越计划、异身份不释放预留，缺证和错票不解除隔离，同票更正只发布一次
- 边界　Host 模块，真实 DataShare 回执、权限和产品通知未验证
- 断点　[`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) → [`SimTopologyService::ReconcileDiscovery`](../../account/topology_service.cpp)

### `MigrationP11T03.DirectConfirmationAndEffectEachConstrainEvidence`

[测试源码](../cases/target/migration/p1_1_t03_test.cpp#L1150) · [`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　账户发现原票恢复 / 确认位与明确已写各自约束后续列。双实体槽初始为空，受控 Provider 独立提供匹配行、原写返回和同票列证据
- 生产路径　SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimTopologyService::RegisterCardDiscoveryObservation → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimModule::ReconcileDiscovery → SimTopologyService::ReconcileDiscovery → SimModule::StopAcceptingAndDrain
- 替身　FaultInjectingDiscoveryTable → SimAccountStoreAdapter 的发现和资料端口，FakeBlackBoxScheduler → 调度端口，RecordingBlackBoxOutputPort → 角色输出
- 断言　原写缺列时确认与拒绝并存立即隔离，单独确认位或明确已写均拒绝后续全未写，错票和无列回读不改变可信状态
- 边界　Host 模块，真实 DataShare 回执、权限和产品通知未验证
- 断点　[`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) → [`SimTopologyService::ReconcileDiscovery`](../../account/topology_service.cpp)

### `MigrationP11T03.DirectWriteEffectSurvivesMissingColumns`

[测试源码](../cases/target/migration/p1_1_t03_test.cpp#L1106) · [`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　账户发现原票恢复 / 原写无列时仍保留明确效果。双实体槽初始为空，受控 Provider 独立提供匹配行、原写返回和同票列证据
- 生产路径　SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimTopologyService::RegisterCardDiscoveryObservation → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimModule::ReconcileDiscovery → SimTopologyService::ReconcileDiscovery → SimModule::StopAcceptingAndDrain
- 替身　FaultInjectingDiscoveryTable → SimAccountStoreAdapter 的发现和资料端口，FakeBlackBoxScheduler → 调度端口，RecordingBlackBoxOutputPort → 角色输出
- 断言　三种未写与随后全写、原写确认与随后全未写均隔离，缺列不推断身份或写入结果
- 边界　Host 模块，真实 DataShare 回执、权限和产品通知未验证
- 断点　[`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) → [`SimTopologyService::ReconcileDiscovery`](../../account/topology_service.cpp)

### `MigrationP11T03.EarlierEffectConstrainsLaterColumns`

[测试源码](../cases/target/migration/p1_1_t03_test.cpp#L888) · [`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　账户发现原票恢复 / 先收效果后收相反列证据。双实体槽初始为空，受控 Provider 独立提供匹配行、原写返回和同票列证据
- 生产路径　SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimTopologyService::RegisterCardDiscoveryObservation → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimModule::ReconcileDiscovery → SimTopologyService::ReconcileDiscovery → SimModule::StopAcceptingAndDrain
- 替身　FaultInjectingDiscoveryTable → SimAccountStoreAdapter 的发现和资料端口，FakeBlackBoxScheduler → 调度端口，RecordingBlackBoxOutputPort → 角色输出
- 断言　先收到明确效果或写入确认，后续相反计划列必须隔离，Stop 后可纠正
- 边界　Host 模块，真实 DataShare 回执、权限和产品通知未验证
- 断点　[`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) → [`SimTopologyService::ReconcileDiscovery`](../../account/topology_service.cpp)

### `MigrationP11T03.EmptyDenialCannotCompleteEarlierAppliedColumns`

[测试源码](../cases/target/migration/p1_1_t03_test.cpp#L812) · [`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　账户发现原票恢复 / 空掩码否认累计全写。双实体槽初始为空，受控 Provider 独立提供匹配行、原写返回和同票列证据
- 生产路径　SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimTopologyService::RegisterCardDiscoveryObservation → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimModule::ReconcileDiscovery → SimTopologyService::ReconcileDiscovery → SimModule::StopAcceptingAndDrain
- 替身　FaultInjectingDiscoveryTable → SimAccountStoreAdapter 的发现和资料端口，FakeBlackBoxScheduler → 调度端口，RecordingBlackBoxOutputPort → 角色输出
- 断言　已写列待身份时，携带身份的空掩码否认不能促成绑定
- 边界　Host 模块，真实 DataShare 回执、权限和产品通知未验证
- 断点　[`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) → [`SimTopologyService::ReconcileDiscovery`](../../account/topology_service.cpp)

### `MigrationP11T03.ExpiredOriginalNeverBinds`

[测试源码](../cases/target/migration/p1_1_t03_test.cpp#L620) · [`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　账户发现原票恢复 / 完整混合、换卡与旧代晚回。双实体槽初始为空，受控 Provider 独立提供匹配行、原写返回和同票列证据
- 生产路径　SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimTopologyService::RegisterCardDiscoveryObservation → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimModule::ReconcileDiscovery → SimTopologyService::ReconcileDiscovery → SimModule::StopAcceptingAndDrain
- 替身　FaultInjectingDiscoveryTable → SimAccountStoreAdapter 的发现和资料端口，FakeBlackBoxScheduler → 调度端口，RecordingBlackBoxOutputPort → 角色输出
- 断言　确认部分写入的列和 token 可追踪，另一账户独立发布，调查更正仅入历史
- 边界　Host 模块，真实 DataShare 回执、权限和产品通知未验证
- 断点　[`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) → [`SimTopologyService::ReconcileDiscovery`](../../account/topology_service.cpp)

### `MigrationP11T03.FragmentConflictRequiresExplicitFinalNonApplication`

[测试源码](../cases/target/migration/p1_1_t03_test.cpp#L730) · [`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　账户发现原票恢复 / 跨次证据冲突与全未写处置。双实体槽初始为空，受控 Provider 独立提供匹配行、原写返回和同票列证据
- 生产路径　SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimTopologyService::RegisterCardDiscoveryObservation → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimModule::ReconcileDiscovery → SimTopologyService::ReconcileDiscovery → SimModule::StopAcceptingAndDrain
- 替身　FaultInjectingDiscoveryTable → SimAccountStoreAdapter 的发现和资料端口，FakeBlackBoxScheduler → 调度端口，RecordingBlackBoxOutputPort → 角色输出
- 断言　先确认位置列，后续反向证明被隔离，普通零行和异身份不结清，明确全未写后只释放一次
- 边界　Host 模块，真实 DataShare 回执、权限和产品通知未验证
- 断点　[`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) → [`SimTopologyService::ReconcileDiscovery`](../../account/topology_service.cpp)

### `MigrationP11T03.IndependentIdentityCanFinishDuringRoleHandoff`

[测试源码](../cases/target/migration/p1_1_t03_test.cpp#L1380) · [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　账户发现原票恢复 / 不同 ID 的移交可以独立完成。两张新卡的写入分别确认 41 和 42，第一张卡接纳角色前同步发现第二张卡
- 生产路径　SimTopologyService::DiscoverAccount → SimAssignmentService::PrepareAccountRoleFragment → SimTopologyService::ContinueDiscovery → SimAccountRolePlanningPort::AcceptDiscoveredRoleProjection ⇢ 重入：SimTopologyService::DiscoverAccount
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FaultInjectingReentrantRolePort → SimAccountRolePlanningPort（委托真实 SimAssignmentService）
- 断言　41 交接时仅 42 先完成，返回后各绑定一次且两侧原票清零
- 边界　直接装配的服务与故障注入回执；SimModule、真实 Provider
- 断点　[`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp)

### `MigrationP11T03.NeighborClaimInvalidatesTentativeIdentity`

[测试源码](../cases/target/migration/p1_1_t03_test.cpp#L929) · [`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　账户发现原票恢复 / 邻卡占用与原票片段先后到达。双实体槽初始为空，受控 Provider 独立提供匹配行、原写返回和同票列证据
- 生产路径　SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimTopologyService::RegisterCardDiscoveryObservation → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimModule::ReconcileDiscovery → SimTopologyService::ReconcileDiscovery → SimModule::StopAcceptingAndDrain
- 替身　FaultInjectingDiscoveryTable → SimAccountStoreAdapter 的发现和资料端口，FakeBlackBoxScheduler → 调度端口，RecordingBlackBoxOutputPort → 角色输出
- 断言　暂存 41 后邻卡占用或先占用再来片段，缺身份补证均不能交给角色，42 完整更正后方可排空
- 边界　Host 模块，真实 DataShare 回执、权限和产品通知未验证
- 断点　[`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) → [`SimTopologyService::ReconcileDiscovery`](../../account/topology_service.cpp)

### `MigrationP11T03.OnlyProvenAliasAllowsIdentityCorrection`

[测试源码](../cases/target/migration/p1_1_t03_test.cpp#L987) · [`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　账户发现原票恢复 / 完整更正与暂存身份冲突。双实体槽初始为空，受控 Provider 独立提供匹配行、原写返回和同票列证据
- 生产路径　SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimTopologyService::RegisterCardDiscoveryObservation → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimModule::ReconcileDiscovery → SimTopologyService::ReconcileDiscovery → SimModule::StopAcceptingAndDrain
- 替身　FaultInjectingDiscoveryTable → SimAccountStoreAdapter 的发现和资料端口，FakeBlackBoxScheduler → 调度端口，RecordingBlackBoxOutputPort → 角色输出
- 断言　邻卡占用后直接以 42 更正或先报告旧 ID 均可恢复，无邻卡证据不得替换暂存身份
- 边界　Host 模块，真实 DataShare 回执、权限和产品通知未验证
- 断点　[`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) → [`SimTopologyService::ReconcileDiscovery`](../../account/topology_service.cpp)

### `MigrationP11T03.OverlappingEvidenceReadsDrainAfterIdentityCorrection`

[测试源码](../cases/target/migration/p1_1_t03_test.cpp#L1332) · [`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　账户发现原票恢复 / 同 ID 回读重入期间关闭及更正。双实体槽初始为空，受控 Provider 独立提供匹配行、原写返回和同票列证据
- 生产路径　SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimTopologyService::RegisterCardDiscoveryObservation → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimModule::ReconcileDiscovery → SimTopologyService::ReconcileDiscovery → SimModule::StopAcceptingAndDrain
- 替身　FaultInjectingDiscoveryTable → SimAccountStoreAdapter 的发现和资料端口，FakeBlackBoxScheduler → 调度端口，RecordingBlackBoxOutputPort → 角色输出
- 断言　回读帧阻止关闭，邻卡先绑定后原票冲突保留，更正为 42 后实际 Drain 成功
- 边界　Host 模块，真实 DataShare 回执、权限和产品通知未验证
- 断点　[`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) → [`SimTopologyService::ReconcileDiscovery`](../../account/topology_service.cpp)

### `MigrationP11T03.PartialWriteStillDetectsContradictions`

[测试源码](../cases/target/migration/p1_1_t03_test.cpp#L1203) · [`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　账户发现原票恢复 / 部分写入后继续诊断矛盾。双实体槽初始为空，受控 Provider 独立提供匹配行、原写返回和同票列证据
- 生产路径　SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimTopologyService::RegisterCardDiscoveryObservation → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimModule::ReconcileDiscovery → SimTopologyService::ReconcileDiscovery → SimModule::StopAcceptingAndDrain
- 替身　FaultInjectingDiscoveryTable → SimAccountStoreAdapter 的发现和资料端口，FakeBlackBoxScheduler → 调度端口，RecordingBlackBoxOutputPort → 角色输出
- 断言　相反效果、列反转和确认位分别使混合转冲突，可信掩码与原预留保留到完整更正
- 边界　Host 模块，真实 DataShare 回执、权限和产品通知未验证
- 断点　[`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) → [`SimTopologyService::ReconcileDiscovery`](../../account/topology_service.cpp)

### `MigrationP11T03.PreservesCharacterizedBehavior`

[测试源码](../cases/target/migration/p1_1_t03_test.cpp#L333) · [`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　账户发现原票恢复 / 重复观察与错票隔离。双实体槽初始为空，受控 Provider 独立提供匹配行、原写返回和同票列证据
- 生产路径　SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimTopologyService::RegisterCardDiscoveryObservation → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimModule::ReconcileDiscovery → SimTopologyService::ReconcileDiscovery → SimModule::StopAcceptingAndDrain
- 替身　FaultInjectingDiscoveryTable → SimAccountStoreAdapter 的发现和资料端口，FakeBlackBoxScheduler → 调度端口，RecordingBlackBoxOutputPort → 角色输出
- 断言　同一观察只有一次匹配和写入，错票不能绑定，原票成功后仅绑定一次
- 边界　Host 模块，真实 DataShare 回执、权限和产品通知未验证
- 断点　[`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) → [`SimTopologyService::ReconcileDiscovery`](../../account/topology_service.cpp)

### `MigrationP11T03.ReloadAndStopRetainOriginalProofDuty`

[测试源码](../cases/target/migration/p1_1_t03_test.cpp#L497) · [`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　账户发现原票恢复 / 未返回的匹配与全未写证明。双实体槽初始为空，受控 Provider 独立提供匹配行、原写返回和同票列证据
- 生产路径　SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimTopologyService::RegisterCardDiscoveryObservation → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimModule::ReconcileDiscovery → SimTopologyService::ReconcileDiscovery → SimModule::StopAcceptingAndDrain
- 替身　FaultInjectingDiscoveryTable → SimAccountStoreAdapter 的发现和资料端口，FakeBlackBoxScheduler → 调度端口，RecordingBlackBoxOutputPort → 角色输出
- 断言　等待匹配没有角色预留，写未返回不得提前结清，确认全未写不绑定
- 边界　Host 模块，真实 DataShare 回执、权限和产品通知未验证
- 断点　[`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) → [`SimTopologyService::ReconcileDiscovery`](../../account/topology_service.cpp)

### `MigrationP11T03.RequireCausalStoreEvidenceForDiscoveryAdapter`

[测试源码](../cases/target/migration/p1_1_t03_test.cpp#L445) · [`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　账户发现原票恢复 / 旧桥返回与原票归因。双实体槽初始为空，受控 Provider 独立提供匹配行、原写返回和同票列证据
- 生产路径　SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimTopologyService::RegisterCardDiscoveryObservation → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimModule::ReconcileDiscovery → SimTopologyService::ReconcileDiscovery → SimModule::StopAcceptingAndDrain
- 替身　FaultInjectingDiscoveryTable → SimAccountStoreAdapter 的发现和资料端口，FakeBlackBoxScheduler → 调度端口，RecordingBlackBoxOutputPort → 角色输出
- 断言　桥返回成功且同值回读仍保留原票，两视图均不能建立新账户，Stop 后凭原票恢复
- 边界　Host 模块，真实 DataShare 回执、权限和产品通知未验证
- 断点　[`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) → [`SimTopologyService::ReconcileDiscovery`](../../account/topology_service.cpp)

### `MigrationP11T03.RoleRetryRechecksCachedIdentity`

[测试源码](../cases/target/migration/p1_1_t03_test.cpp#L1049) · [`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　账户发现原票恢复 / 角色暂缓后的缓存身份核对。双实体槽初始为空，受控 Provider 独立提供匹配行、原写返回和同票列证据
- 生产路径　SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimTopologyService::RegisterCardDiscoveryObservation → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimModule::ReconcileDiscovery → SimTopologyService::ReconcileDiscovery → SimModule::StopAcceptingAndDrain
- 替身　FaultInjectingDiscoveryTable → SimAccountStoreAdapter 的发现和资料端口，FakeBlackBoxScheduler → 调度端口，RecordingBlackBoxOutputPort → 角色输出
- 断言　另一票预留 41 时暂缓接纳，邻票结束后重查原证据，正确 42 释放原预留且不改邻卡
- 边界　Host 模块，真实 DataShare 回执、权限和产品通知未验证
- 断点　[`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) → [`SimTopologyService::ReconcileDiscovery`](../../account/topology_service.cpp)

### `MigrationP11T03.SameIccidNewGenerationResumesAfterOldReceipt`

[测试源码](../cases/target/migration/p1_1_t03_test.cpp#L385) · [`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　账户发现原票恢复 / 同卡新代重报。双实体槽初始为空，受控 Provider 独立提供匹配行、原写返回和同票列证据
- 生产路径　SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimTopologyService::RegisterCardDiscoveryObservation → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimModule::ReconcileDiscovery → SimTopologyService::ReconcileDiscovery → SimModule::StopAcceptingAndDrain
- 替身　FaultInjectingDiscoveryTable → SimAccountStoreAdapter 的发现和资料端口，FakeBlackBoxScheduler → 调度端口，RecordingBlackBoxOutputPort → 角色输出
- 断言　旧代仅入历史，新代重新匹配 41 后更新一次，旧票与新观察均不重复写
- 边界　Host 模块，真实 DataShare 回执、权限和产品通知未验证
- 断点　[`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) → [`SimTopologyService::ReconcileDiscovery`](../../account/topology_service.cpp)

### `MigrationP11T03.SameIdentityCannotOvertakeRoleHandoff`

[测试源码](../cases/target/migration/p1_1_t03_test.cpp#L1262) · [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　账户发现原票恢复 / 同 ID 移交时拒绝重入抢占。两张新卡各持有独立原票，两份完整补证同时声称 ID 41，角色接纳前同步重入
- 生产路径　SimTopologyService::DiscoverAccount → SimAssignmentService::PrepareAccountRoleFragment → SimTopologyService::ContinueDiscovery ⇢ 后续输入/回执：SimTopologyService::ReconcileDiscovery
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FaultInjectingReentrantRolePort → SimAccountRolePlanningPort（委托真实 SimAssignmentService）
- 断言　同 ID 仅移交一次，第二票保留预留，封口后以 42 更正且两个所有者均无待办
- 边界　直接装配的服务与故障注入回执；SimModule、真实 Provider
- 断点　[`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp)

### `MigrationP11T03.UnsentAndRejectedWritesCannotProveApplied`

[测试源码](../cases/target/migration/p1_1_t03_test.cpp#L781) · [`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　账户发现原票恢复 / 未发和拒绝与全写冲突。双实体槽初始为空，受控 Provider 独立提供匹配行、原写返回和同票列证据
- 生产路径　SimModule::ObserveVerifiedCard → SimCardObservationRuntime::ObserveVerifiedCard → SimTopologyService::RegisterCardDiscoveryObservation → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimModule::ReconcileDiscovery → SimTopologyService::ReconcileDiscovery → SimModule::StopAcceptingAndDrain
- 替身　FaultInjectingDiscoveryTable → SimAccountStoreAdapter 的发现和资料端口，FakeBlackBoxScheduler → 调度端口，RecordingBlackBoxOutputPort → 角色输出
- 断言　未发或拒绝时全写证明不发布，不释放预留，独立更正后只绑定一次
- 边界　Host 模块，真实 DataShare 回执、权限和产品通知未验证
- 断点　[`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) → [`SimTopologyService::ReconcileDiscovery`](../../account/topology_service.cpp)

### `MigrationP12T01.DetectionColumnMaskAndFailure`

[测试源码](../cases/target/migration/p1_2_t01_test.cpp#L504) · [`SimDiscoveryProjection::SaveCardFileDetectData`](../../account/discovery/discovery_projection.cpp) · service_integration · sim_test_target_host

- 业务与输入　P1.2-T01 新建和已知探测行的列掩码与错误折叠。双物理槽与稀疏槽 17 使用同一内存表，Account 和 Card 按真实会话装配
- 生产路径　SimDiscoveryProjection::SaveCardFileDetectData → GetAllSimCardInfo → FindBinding
- 替身　FakeProjectionProvider 记录写列和版本，ProjectionTestFixture 转发重载并计数通知，角色与无线端口由内存桩提供
- 断言　空列保留，物理卡写标签，eSIM 更新不写标签，失败查询不暴露部分结果
- 边界　仅验证 Host 服务和存储端口契约，真实 Provider、设备与 IPC 待产品验证
- 断点　[`SimDiscoveryProjection::SaveCardFileDetectData`](../../account/discovery/discovery_projection.cpp)

### `MigrationP12T01.DetectionVisibility`

[测试源码](../cases/target/migration/p1_2_t01_test.cpp#L397) · [`SimDiscoveryProjection::SaveCardFileDetectData`](../../account/discovery/discovery_projection.cpp) · service_integration · sim_test_target_host

- 业务与输入　P1.2-T01 LD-13 探测保存与账户刷新时序。双物理槽与稀疏槽 17 使用同一内存表，Account 和 Card 按真实会话装配
- 生产路径　SimDiscoveryProjection::SaveCardFileDetectData → GetAllSimCardInfo → ReadAccount → UpdateSimPresent
- 替身　FakeProjectionProvider 记录写列和版本，ProjectionTestFixture 转发重载并计数通知，角色与无线端口由内存桩提供
- 断言　探测直读立即可见，账户双视图保留旧值，后续展示写仅刷新历史
- 边界　仅验证 Host 服务和存储端口契约，真实 Provider、设备与 IPC 待产品验证
- 断点　[`SimDiscoveryProjection::SaveCardFileDetectData`](../../account/discovery/discovery_projection.cpp)

### `MigrationP12T01.DirectReadsNeverCreateDetectionRows`

[测试源码](../cases/target/migration/p1_2_t01_test.cpp#L751) · [`SimDiscoveryProjection::GetAllSimCardInfo`](../../account/discovery/discovery_projection.cpp) · service_integration · sim_test_target_host

- 业务与输入　P1.2-T01 无探测列时全查不补写记录。发现一张有账户行但未写探测数据的卡，调用方列表已有一项
- 生产路径　SimDiscoveryProjection::GetAllSimCardInfo → ReadDetectedCards
- 替身　FakeProjectionProvider 可在交付部分结果后报告失败，能观察探测表大小与写入请求
- 断言　失败不暴露局部结果，成功追加，无论返回值均不新增探测记录或触发写入
- 边界　Host 实测读路径，真实存储游标留产品验证
- 断点　[`SimDiscoveryProjection::GetAllSimCardInfo`](../../account/discovery/discovery_projection.cpp)

### `MigrationP12T01.DisplayKeysNeverGrantBinding`

[测试源码](../cases/target/migration/p1_2_t01_test.cpp#L567) · [`SimDiscoveryProjection::UpdateSimPresent`](../../account/discovery/discovery_projection.cpp) · service_integration · sim_test_target_host

- 业务与输入　P1.2-T01 稀疏展示键、全族隐藏和入口隔离。双物理槽与稀疏槽 17 使用同一内存表，Account 和 Card 按真实会话装配
- 生产路径　SimDiscoveryProjection::UpdateSimPresent → DiscoverAccount → AcceptStoredDiscovery
- 替身　FakeProjectionProvider 记录写列和版本，ProjectionTestFixture 转发重载并计数通知，角色与无线端口由内存桩提供
- 断言　槽洞和失败不通知，占位无法经普通发现或持久回执形成绑定，隐藏清除所有匹配标签
- 边界　仅验证 Host 服务和存储端口契约，真实 Provider、设备与 IPC 待产品验证
- 断点　[`SimDiscoveryProjection::UpdateSimPresent`](../../account/discovery/discovery_projection.cpp)

### `MigrationP12T01.PendingLookupCannotAuthorizeDetection`

[测试源码](../cases/target/migration/p1_2_t01_test.cpp#L701) · [`SimDiscoveryProjection::SaveCardFileDetectData`](../../account/discovery/discovery_projection.cpp) · service_integration · sim_test_target_host

- 业务与输入　P1.2-T01 区分尚未结束的匹配与已完成失败。实际存储只有邻卡，查询端口分别给出未决错误、未决空行和未决已知行
- 生产路径　SimDiscoveryProjection::SaveCardFileDetectData → QueryDetectionByIccid → MatchAccountByIccid
- 替身　FakeProjectionProvider 独立控制查询结束标记、原始返回和暂存行
- 断言　未决查询返回失败，既不插入也不更新，不重载或通知，原行和绑定保持
- 边界　Host 合成尚未结束的查询，真实 Provider 生命周期留产品验证
- 断点　[`SimDiscoveryProjection::SaveCardFileDetectData`](../../account/discovery/discovery_projection.cpp)

### `MigrationP12T01.PlaceholderVisibility`

[测试源码](../cases/target/migration/p1_2_t01_test.cpp#L348) · [`SimDiscoveryProjection::UpdateSimPresent`](../../account/discovery/discovery_projection.cpp) · service_integration · sim_test_target_host

- 业务与输入　P1.2-T01 缺卡占位行插入、隐藏、重显和拒写。双物理槽与稀疏槽 17 使用同一内存表，Account 和 Card 按真实会话装配
- 生产路径　SimDiscoveryProjection::UpdateSimPresent → ReloadAccounts → GetSlotId
- 替身　FakeProjectionProvider 记录写列和版本，ProjectionTestFixture 转发重载并计数通知，角色与无线端口由内存桩提供
- 断言　逐行比较返回码、槽、标签、反查和通知，拒写仍触发双读
- 边界　仅验证 Host 服务和存储端口契约，真实 Provider、设备与 IPC 待产品验证
- 断点　[`SimDiscoveryProjection::UpdateSimPresent`](../../account/discovery/discovery_projection.cpp)

### `MigrationP12T01.PreservesCharacterizedBehavior`

[测试源码](../cases/target/migration/p1_2_t01_test.cpp#L448) · [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　P1.2-T01 可信缺卡、同槽换卡与按行恢复。双物理槽与稀疏槽 17 使用同一内存表，Account 和 Card 按真实会话装配
- 生产路径　SimTopologyService::DiscoverAccount → FindBinding → ForgetSlotAccounts → GetSlotId
- 替身　FakeProjectionProvider 记录写列和版本，ProjectionTestFixture 转发重载并计数通知，角色与无线端口由内存桩提供
- 断言　解绑早于持久清理，历史可查，旧回包不影响新卡，邻卡不变，重插沿用原标识
- 边界　仅验证 Host 服务和存储端口契约，真实 Provider、设备与 IPC 待产品验证
- 断点　[`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp)

### `MigrationP12T01.ReturnedAdapterFailureAttemptsOneInsert`

[测试源码](../cases/target/migration/p1_2_t01_test.cpp#L659) · [`SimDiscoveryProjection::SaveCardFileDetectData`](../../account/discovery/discovery_projection.cpp) · service_integration · sim_test_target_host

- 业务与输入　P1.2-T01 探测查询已返回失败时沿用插入路径。Host 同步查询失败返回的账户匹配标记为 false，插入分别成功和被拒
- 生产路径　SimDiscoveryProjection::SaveCardFileDetectData → QueryDetectionByIccid → WriteDetection
- 替身　FakeProjectionProvider 通过真实账户适配器透传 Host 桥的错误三元组并记录每次写入
- 断言　同步失败时只匹配一次并插入一次，拒写返回数据库失败，无重试、重载或通知
- 边界　Host 桥的实际返回由独立 Legacy 用例验证，Target 复用适配器的委托入口
- 断点　[`SimDiscoveryProjection::SaveCardFileDetectData`](../../account/discovery/discovery_projection.cpp)

### `MigrationP12T01.UnconfirmedRowsNeverGrantBinding`

[测试源码](../cases/target/migration/p1_2_t01_test.cpp#L617) · [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　P1.2-T01 无行插入和有行更新未获存储确认。双物理槽与稀疏槽 17 使用同一内存表，Account 和 Card 按真实会话装配
- 生产路径　SimTopologyService::DiscoverAccount → FindBinding → SealDiscovery
- 替身　FakeProjectionProvider 记录写列和版本，ProjectionTestFixture 转发重载并计数通知，角色与无线端口由内存桩提供
- 断言　两条路径均写无默认标签，拒写后无绑定且可排空，封口后不再写表
- 边界　仅验证 Host 服务和存储端口契约，真实 Provider、设备与 IPC 待产品验证
- 断点　[`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp)

### `MigrationP12T02.DiscoveryCompetesWithBothSnapshots`

[测试源码](../cases/target/migration/p1_2_t02_test.cpp#L320) · [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　P1.2-T02 探测写入与双视图快照竞争。两个稀疏账户已有独立角色。写库已送达但尚未返回，随后确认位置 5
- 生产路径　SimTopologyService::DiscoverAccount → WriteDiscoveredAccount → ContinueDiscovery → PublishDiscovery
- 替身　FakeDiscoveryAccountStore 提供原票镜像与写回执，TopologyDiscoveryTestFixture 装配真实账户与角色服务
- 断言　只隔离写集及角色。非冲突编辑与邻卡保留，旧镜像不能覆盖写或提交角色
- 边界　Host 受控存储端口，不涵盖产品用户路由、同实例跨用户失效或真实 Provider
- 断点　[`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp)

### `MigrationP12T02.FieldAndRoleCoverageAreIndependent`

[测试源码](../cases/target/migration/p1_2_t02_test.cpp#L387) · [`SimTopologyService::AcceptAccountReload`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　P1.2-T02 字段和角色分开核验覆盖范围。已提交双视图，部分字段无效或角色图像缺失，随后收到覆盖完整的新图像
- 生产路径　SimTopologyService::AcceptAccountReload → AcceptReload → AcceptReloadedRoleProjectionSet
- 替身　FakeDiscoveryAccountStore 提供原票镜像与写回执，TopologyDiscoveryTestFixture 装配真实账户与角色服务
- 断言　新角色不能被旧读回滚，缺失字段保留，合法更新逐列接纳
- 边界　Host 受控存储端口，不涵盖产品用户路由、同实例跨用户失效或真实 Provider
- 断点　[`SimTopologyService::AcceptAccountReload`](../../account/topology_service.cpp)

### `MigrationP12T02.IncomparableStoreAndFailedSuccessor`

[测试源码](../cases/target/migration/p1_2_t02_test.cpp#L444) · [`SimTopologyService::AcceptAccountReload`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　P1.2-T02 跨来源位置不可比较，后发失败仍隔离前票。两侧都有来源 1 的已接纳镜像，另一来源沿用相同账户标识
- 生产路径　SimTopologyService::AcceptAccountReload → IsCompleteLoad → AcceptReload
- 替身　FakeDiscoveryAccountStore 提供原票镜像与写回执，TopologyDiscoveryTestFixture 装配真实账户与角色服务
- 断言　不同来源的较大位置不能覆盖原列或角色，后发不完整时前票不能补位，新票可恢复
- 边界　Host 受控存储端口，不涵盖产品用户路由、同实例跨用户失效或真实 Provider
- 断点　[`SimTopologyService::AcceptAccountReload`](../../account/topology_service.cpp)

### `MigrationP12T02.IncompleteAndForeignImagesConsumeOnlyTheirTicket`

[测试源码](../cases/target/migration/p1_2_t02_test.cpp#L243) · [`SimTopologyService::AcceptAccountReload`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　P1.2-T02 部分读取与错源结果的整批拒收。已接纳双账户，破坏后行、完整标志、运行代次或采样票
- 生产路径　SimTopologyService::AcceptAccountReload → IsCompleteLoad → AcceptReload
- 替身　FakeDiscoveryAccountStore 提供原票镜像与写回执，TopologyDiscoveryTestFixture 装配真实账户与角色服务
- 断言　非法图像和原票重放分别拒收，均不发布首行或变更两侧角色值及版本
- 边界　Host 受控存储端口，不涵盖产品用户路由、同实例跨用户失效或真实 Provider
- 断点　[`SimTopologyService::AcceptAccountReload`](../../account/topology_service.cpp)

### `MigrationP12T02.LaterAttemptWinsInEachView`

[测试源码](../cases/target/migration/p1_2_t02_test.cpp#L166) · [`SimTopologyService::PrepareAccountReload`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　P1.2-T02 同视图后发先到与跨视图交错。两侧持有相同序号的独立读取票，先交付每侧较新票
- 生产路径　SimTopologyService::PrepareAccountReload → AcceptAccountReload → AcceptReload
- 替身　FakeDiscoveryAccountStore 提供原票镜像与写回执，TopologyDiscoveryTestFixture 装配真实账户与角色服务
- 断言　另一侧仍可发布，重复与迟到旧票不能变更名称和四列角色
- 边界　Host 受控存储端口，不涵盖产品用户路由、同实例跨用户失效或真实 Provider
- 断点　[`SimTopologyService::PrepareAccountReload`](../../account/topology_service.cpp)

### `MigrationP12T02.PartialViews`

[测试源码](../cases/target/migration/p1_2_t02_test.cpp#L88) · [`SimTopologyService::ReloadAccounts`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　P1.2-T02 当前与历史重载部分失败、恢复和空表。槽 1 有已确认的绑定，按顺序独立注入空游标和空结果
- 生产路径　SimTopologyService::ReloadAccounts → AcceptAccountReload → AcceptReload
- 替身　FakeDiscoveryAccountStore 提供原票镜像与写回执，TopologyDiscoveryTestFixture 装配真实账户与角色服务
- 断言　比较独立返回、标签与反查，失败保留原视图，发现、其他账户写和角色参数写均为零
- 边界　Host 受控存储端口，不涵盖产品用户路由、同实例跨用户失效或真实 Provider
- 断点　[`SimTopologyService::ReloadAccounts`](../../account/topology_service.cpp)

### `MigrationP13T01.DisableSamplesBeforeAndAfterOpen`

[测试源码](../cases/target/migration/p1_3_t01_test.cpp#L450) · [`WriteProfileDisableHint`](../../account/profile/profile_account.cpp) · service_integration · sim_test_target_host

- 业务与输入　P1.3-T01 停用前后订阅变化。MEP 开通道失败前改变物理在位状态
- 生产路径　WriteProfileDisableHint → GetSimId → GetSimAccountInfo
- 替身　FakeProfileProvider 提供独立存储快照，ProfileAccountTestFixture 记录通知及参数，设备端口由 Host 控制
- 断言　槽键与无后缀输出分别取值，卡失败仍保留原标签
- 边界　仅 Host Account 与受控存储，不涵盖产品 Provider、参数服务及实际设备
- 断点　[`WriteProfileDisableHint`](../../account/profile/profile_account.cpp)

### `MigrationP13T01.ProfileHistory`

[测试源码](../cases/target/migration/p1_3_t01_test.cpp#L291) · [`SimTopologyService::InsertEsimData`](../../account/profile/profile_account.cpp) · service_integration · sim_test_target_host

- 业务与输入　P1.3-T01 未挂槽 eSIM 建行与历史资料。一条在用物理卡记录，插入返回与身份不同
- 生产路径　SimTopologyService::InsertEsimData → ReloadAccounts → SetSimLabelIndex → UpdateEsimOpName
- 替身　FakeProfileProvider 提供独立存储快照，ProfileAccountTestFixture 记录通知及参数，设备端口由 Host 控制
- 断言　双端比较返回、通知、缓存、角色列与邻卡
- 边界　仅 Host Account 与受控存储，不涵盖产品 Provider、参数服务及实际设备
- 断点　[`SimTopologyService::InsertEsimData`](../../account/profile/profile_account.cpp)

### `MigrationP13T01.RecoveryKeysAndSparseHistory`

[测试源码](../cases/target/migration/p1_3_t01_test.cpp#L399) · [`SimTopologyService::GetSimLabel`](../../account/profile/profile_account.cpp) · service_integration · sim_test_target_host

- 业务与输入　P1.3-T01 双槽原标签键与稀疏身份。两条无当前绑定的历史记录与额外槽 17
- 生产路径　SimTopologyService::GetSimLabel → ReadAccountAtSlot → ReadProjection
- 替身　FakeProfileProvider 提供独立存储快照，ProfileAccountTestFixture 记录通知及参数，设备端口由 Host 控制
- 断言　两个原键隔离，未知或非正标签回退，额外槽无拼接键
- 边界　仅 Host Account 与受控存储，不涵盖产品 Provider、参数服务及实际设备
- 断点　[`SimTopologyService::GetSimLabel`](../../account/profile/profile_account.cpp)

### `MigrationP13T01.RejectsWrongSlotBeforeStore`

[测试源码](../cases/target/migration/p1_3_t01_test.cpp#L506) · [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　P1.3-T01 已有 eSIM 行在非 eSIM 槽重插。邻卡有绑定，槽 17 与已保存卡型不符
- 生产路径　SimTopologyService::DiscoverAccount → AcceptDiscoveryMatch → FinishWithoutWrite
- 替身　FakeProfileProvider 提供独立存储快照，ProfileAccountTestFixture 记录通知及参数，设备端口由 Host 控制
- 断言　拒绝时无写入与绑定，邻卡不变，正确卡型可重试
- 边界　仅 Host Account 与受控存储，不涵盖产品 Provider、参数服务及实际设备
- 断点　[`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp)

### `MigrationP13T01.RoleColumnsAndReloadFailure`

[测试源码](../cases/target/migration/p1_3_t01_test.cpp#L348) · [`SimTopologyService::InsertEsimData`](../../account/profile/profile_account.cpp) · service_integration · sim_test_target_host

- 业务与输入　P1.3-T01 单槽角色与失败刷新。单槽配置和稀疏身份 101
- 生产路径　SimTopologyService::InsertEsimData → ReloadAccounts → UpdateEsimOpName → SetSimLabelIndex
- 替身　FakeProfileProvider 提供独立存储快照，ProfileAccountTestFixture 记录通知及参数，设备端口由 Host 控制
- 断言　插入成功刷新失败仍通知，拒绝改名后重载，角色不变，关闭后零写
- 边界　仅 Host Account 与受控存储，不涵盖产品 Provider、参数服务及实际设备
- 断点　[`SimTopologyService::InsertEsimData`](../../account/profile/profile_account.cpp)

### `MigrationP13T01.StaleReloadCannotReplaceNewFields`

[测试源码](../cases/target/migration/p1_3_t01_test.cpp#L548) · [`SimTopologyService::UpdateEsimOpName`](../../account/profile/profile_account.cpp) · service_integration · sim_test_target_host

- 业务与输入　P1.3-T01 历史重载后到。旧查询在改标签和运营商名前已采样
- 生产路径　SimTopologyService::UpdateEsimOpName → ReloadAccounts → AcceptAccountReload
- 替身　FakeProfileProvider 提供独立存储快照，ProfileAccountTestFixture 记录通知及参数，设备端口由 Host 控制
- 断言　旧重载不覆盖已接纳的标签和运营商名
- 边界　仅 Host Account 与受控存储，不涵盖产品 Provider、参数服务及实际设备
- 断点　[`SimTopologyService::UpdateEsimOpName`](../../account/profile/profile_account.cpp)

### `MigrationP14T01.FallbackBranchSemantics`

[测试源码](../cases/target/migration/p1_4_t01_test.cpp#L90) · [`SimNumberFallbackView::SetPartialEffects`](../../account/number/sim_number_fallback_view.cpp) · component_integration · sim_test_target_host

- 业务与输入　回退分支与部分效果语义 / Fallback Branch and Partial Effects。三个读值按行受控
- 生产路径　SimNumberFallbackView::SetPartialEffects → SimNumberFallbackView::Resolve
- 替身　无（纯查表视图）
- 断言　卡号优先且差异触发回写；缓存次之；IMS 兜底；全空报空；DB 成功后越界保留部分效果
- 边界　异步 DB 回写时序与真实 Provider 写入为源码确认边界
- 断点　[`SimNumberFallbackView::SetPartialEffects`](../../account/number/sim_number_fallback_view.cpp)

### `MigrationP14T01.PreservesCharacterizedBehavior`

[测试源码](../cases/target/migration/p1_4_t01_test.cpp#L48) · [`SimNumberFallbackView::Resolve`](../../account/number/sim_number_fallback_view.cpp) · component_integration · sim_test_target_host

- 业务与输入　号码回退顺序对照 / Number Fallback Order。纯查表视图，无外部状态
- 生产路径　SimNumberFallbackView::Resolve
- 替身　无（纯查表视图）
- 断言　行为追踪 rows == Legacy 冻结两行（库值缓存回退 / 库值空错误返回）
- 边界　卡号非空读取与异步 DB 回写、ARRAY_OUT_OF_BOUNDS 部分效果为源码确认边界
- 断点　[`SimNumberFallbackView::Resolve`](../../account/number/sim_number_fallback_view.cpp)

### `MigrationP14T02.PreservesCharacterizedBehavior`

[测试源码](../cases/target/migration/p1_4_t02_test.cpp#L44) · [`SimNumberFallbackView::SetPartialEffects`](../../account/number/sim_number_fallback_view.cpp) · component_integration · sim_test_target_host

- 业务与输入　写卡失败部分效果对照 / Set Partial Effects on Failed Card Write。派发线路按刻画事实固定为卡写先行失败
- 生产路径　SimNumberFallbackView::SetPartialEffects
- 替身　无（纯决策视图）
- 断言　行为追踪 rows == Legacy 冻结单行（假成功且无部分效果）
- 边界　卡写成功路径与真实 Provider 写入为源码确认边界；假成功本身归 LD-16 裁决
- 断点　[`SimNumberFallbackView::SetPartialEffects`](../../account/number/sim_number_fallback_view.cpp)

### `MigrationP14T02.WritebackEffectsSemantics`

[测试源码](../cases/target/migration/p1_4_t02_test.cpp#L72) · [`SimNumberFallbackView::SetPartialEffects`](../../account/number/sim_number_fallback_view.cpp) · component_integration · sim_test_target_host

- 业务与输入　回写效果语义 / Writeback Effects Semantics。DB 与越界标志按行受控
- 生产路径　SimNumberFallbackView::SetPartialEffects
- 替身　无（纯决策视图）
- 断言　卡写先行失败=无部分效果；DB 成功后越界=保留 DB 与槽缓存；DB 成功未越界=三级全更
- 边界　异步 DB 回写时序与历史缓存真实写入为源码确认边界
- 断点　[`SimNumberFallbackView::SetPartialEffects`](../../account/number/sim_number_fallback_view.cpp)

### `MigrationP21T01.PersonalizedLockReasonProjection`

[测试源码](../cases/target/migration/p2_1_t01_test.cpp#L71) · [`SimSessionRegistry::ObservePhysicalCard`](../../card/state/session_registry.cpp) · component_integration · sim_test_target_host

- 业务与输入　个性化锁锁因投影 / Personalization Lock Reason Projection。已发布应用的 SimSessionRef 与受控原始卡态
- 生产路径　SimSessionRegistry::ObservePhysicalCard
- 替身　无；RecordingPersonalizedLockUpdates 记录生产更新值
- 断言　trace.Check(ph-net-pin/observed) == "1,2,6,2,2,2,2,3" | EXPECT_EQ(status->simReason_, PnPin) | EXPECT_EQ(registry.ReadLockState(source), SimCardLockState::Locked)
- 边界　产品可信观察、个性化锁解锁入口（P2.3-T02）、查询/通知接线
- 断点　[`SimSessionRegistry::ObservePhysicalCard`](../../card/state/session_registry.cpp)

### `MigrationP21T01.PhysicalCardStateProjection`

[测试源码](../cases/target/card/runtime/physical_card_state_test.cpp#L40) · [`SimSessionRegistry::ObservePhysicalCard`](../../card/state/session_registry.cpp) · component_integration · sim_test_target_host

- 业务与输入　物理卡状态及会话投影 / Physical Card State Projection。受控物理状态及 SimSessionRef
- 生产路径　SimSessionRegistry::ObservePhysicalCard
- 替身　无；RecordingPhysicalCardUpdates 记录生产更新值
- 断言　EXPECT_FALSE(registry.ObservePhysicalCard(slot, sequence, SimPhysicalIccStatus::Absent, SimPhysicalCardType::Unknown, origin)) | EXPECT_EQ(status.has_value(), observed) | EXPECT_EQ(status->reason, last->reason)
- 边界　产品可信观察、查询/通知接线
- 断点　[`SimSessionRegistry::ObservePhysicalCard`](../../card/state/session_registry.cpp)

### `MigrationP21T01.Pin2RawStatusKeepsUnknownPath`

[测试源码](../cases/target/migration/p2_1_t01_test.cpp#L138) · [`SimSessionRegistry::ObservePhysicalCard`](../../card/state/session_registry.cpp) · component_integration · sim_test_target_host

- 业务与输入　PIN2/PUK2 原始状态保持未知路径 / PIN2 Raw Status Keeps Unknown Path。已发布应用的 SimSessionRef 与受控原始卡态
- 生产路径　SimSessionRegistry::ObservePhysicalCard
- 替身　无；直接读取 SimSessionRegistry 快照
- 断言　EXPECT_EQ(status->simState_, SimPublicCardState::Unknown) | EXPECT_EQ(registry.ReadLockState(source), SimCardLockState::Unknown) | EXPECT_FALSE(registry.ObservePhysicalCard(slot, 20, static_cast<SimPhysicalIccStatus>(12), SimPhysicalCardType::Usim, source))
- 边界　产品可信观察、PIN2/PUK2 的解锁入口（P2.3-T01）、查询/通知接线
- 断点　[`SimSessionRegistry::ObservePhysicalCard`](../../card/state/session_registry.cpp)

### `MigrationP21T01.SameRawReplacementInitializesNewSession`

[测试源码](../cases/target/card/runtime/physical_card_state_test.cpp#L127) · [`SimSessionRegistry::ObservePhysicalCard`](../../card/state/session_registry.cpp) · component_integration · sim_test_target_host

- 业务与输入　物理卡状态及会话投影 / Same Raw Replacement Initializes New Session。受控物理状态及 SimSessionRef
- 生产路径　SimSessionRegistry::ObservePhysicalCard
- 替身　无；RecordingPhysicalCardUpdates 记录生产更新值
- 断言　EXPECT_EQ(unchanged->type, SimPhysicalCardType::Usim) | EXPECT_EQ(unchanged->reason, SimPhysicalLockReason::Puk) | EXPECT_EQ(registry.ReadLockState(adjacent), SimCardLockState::Locked)
- 边界　产品可信观察、查询/通知接线
- 断点　[`SimSessionRegistry::ObservePhysicalCard`](../../card/state/session_registry.cpp)

### `MigrationP21T01.SameRawReplacementPublishesOnlyItsOwnPinCredential`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L4399) · [`SimPinUnlockRuntime::Unlock`](../../card/security/pin_unlock_runtime.cpp) · component_integration · sim_test_target_host

- 业务与输入　物理卡状态及会话投影 / Same Raw Replacement Publishes Only Its Own Pin Credential。独立装配 SimCardObservationRuntime、SimSessionRegistry 和 SimPinUnlockRuntime；USIM 同 raw PIN 状态换代
- 生产路径　SimPinUnlockRuntime::Unlock → SimPinUnlockRuntime::UnlockCard → SimCardCommandTransport::Submit ⇢ 原回执：SimCardCommandTransport::AcceptEvidence
- 替身　FakePinIoPort → SimPinIoPort；RecordingLegacyPinHostPort → SimLegacyPinHostPort
- 断言　上一会话的迟到响应只完成原调用错误，替换会话仍 Locked；仅当前会话自己的成功回执进入 NotReady 并发布凭据
- 边界　产品可信观察、查询/通知接线
- 断点　[`SimPinUnlockRuntime::Unlock`](../../card/security/pin_unlock_runtime.cpp)

### `MigrationP21T02.DualSlotMappingReplies`

[测试源码](../cases/target/migration/p2_1_t02_test.cpp#L620) · [`SimCardStatusProtocol::CompleteStatusRead`](../../card/state/card_status_protocol.cpp) · service_integration · sim_test_target_host

- 业务与输入　双槽软件缺卡后先收新设备缺卡再收旧就绪，最后各自恢复。两槽都已就绪，按原票持有各自的旧设备回复
- 生产路径　SimCardStatusProtocol::CompleteStatusRead → SimSessionRegistry::ReadPhysicalCard
- 替身　FaultInjectingMappingTable → SimAccountStore
- 断言　已结清回复数正确，旧票没有状态或通知输出，新观察各恢复一次
- 边界　双槽物理卡 Host 时序，不含真实调制解调器和广播投递
- 断点　[`SimCardStatusProtocol::CompleteStatusRead`](../../card/state/card_status_protocol.cpp)

### `MigrationP21T02.FailedMappingAndFilteredRepliesKeepOriginalAuthority`

[测试源码](../cases/target/migration/p2_1_t02_test.cpp#L765) · [`SimCardStatusProtocol::CompleteStatusRead`](../../card/state/card_status_protocol.cpp) · service_integration · sim_test_target_host

- 业务与输入　映射后置失败、过滤和关闭时的在途责任。当前卡已就绪，旧请求先发，后续输入含失败与异身份回包
- 生产路径　SimCardStatusProtocol::CompleteStatusRead → SimSessionRegistry::ReadPhysicalCard ⇢ SimCardStatusProtocol::Stop
- 替身　FaultInjectingMappingTable → SimAccountStore
- 断言　失败保留原标志，过滤不推进序号，重复状态无多发，关闭后原票恰好结清
- 边界　测试串行 Card 观察域中的回执，不含真实设备排空
- 断点　[`SimCardStatusProtocol::CompleteStatusRead`](../../card/state/card_status_protocol.cpp)

### `MigrationP21T02.MappingAloneRetiresHeldReady`

[测试源码](../cases/target/migration/p2_1_t02_test.cpp#L646) · [`SimCardStatusProtocol::NotifySimSlotsMapping`](../../card/state/card_status_protocol.cpp) · service_integration · sim_test_target_host

- 业务与输入　映射本身隔离旧就绪，不依赖后续设备缺卡。持有两张原槽旧票，邻槽有独立绑定
- 生产路径　SimCardStatusProtocol::NotifySimSlotsMapping → SimCardObservationRuntime::NotifySimSlotsMapping ⇢ SimCardStatusProtocol::CompleteStatusRead
- 替身　FaultInjectingMappingTable → SimAccountStore
- 断言　新缺卡回包之前和新卡恢复之后旧票只结清，邻槽和后继绑定完整，通知偏序稳定
- 边界　LD-04 的 Target 专项，Legacy 早到旧就绪另行刻画
- 断点　[`SimCardStatusProtocol::NotifySimSlotsMapping`](../../card/state/card_status_protocol.cpp) → [`SimCardStatusProtocol::CompleteStatusRead`](../../card/state/card_status_protocol.cpp)

### `MigrationP21T02.MappingCleanupIsSlotScoped`

[测试源码](../cases/target/migration/p2_1_t02_test.cpp#L535) · [`SimTopologyService::ForgetRemappedSlot`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　双槽映射失败和成功时分别核对 Provider 写入范围。两槽身份不同，先拒绝槽一写入，再接受槽零写入，两种视图均拒绝重载
- 生产路径　SimTopologyService::ForgetRemappedSlot → SimTopologyService::RemoveSlotAccounts
- 替身　FaultInjectingMappingTable → SimAccountStore
- 断言　按槽写入不碰标签，每次写后依次查询当前与历史视图再通知，查询失败保留缓存位置
- 边界　受控 Provider，不含产品数据库和平台投递
- 断点　[`SimTopologyService::ForgetRemappedSlot`](../../account/topology_service.cpp) → [`SimTopologyService::RemoveSlotAccounts`](../../account/topology_service.cpp)

### `MigrationP21T02.MappingFlagAndCleanup`

[测试源码](../cases/target/migration/p2_1_t02_test.cpp#L500) · [`SimCardStatusProtocol::NotifySimSlotsMapping`](../../card/state/card_status_protocol.cpp) · service_integration · sim_test_target_host

- 业务与输入　映射来源先置，清理失败和成功时按原槽写入。两个物理槽各有独立身份，原槽锁定，邻槽就绪
- 生产路径　SimCardStatusProtocol::NotifySimSlotsMapping → SimCardObservationRuntime::NotifySimSlotsMapping → SimTopologyService::AcceptCardSessionInvalidation ⇢ SimCardStatusProtocol::ConsumeMapping → SimTopologyService::ForgetRemappedSlot
- 替身　FaultInjectingMappingTable → SimAccountStore
- 断言　写前已缺卡且标志已消费，首写失败保留两行，邻槽成功仅清其位置，重入无额外效果
- 边界　Host 观察通知请求，不验证真实 Provider 和 IPC
- 断点　[`SimCardStatusProtocol::NotifySimSlotsMapping`](../../card/state/card_status_protocol.cpp) → [`SimTopologyService::RemoveSlotAccounts`](../../account/topology_service.cpp)

### `MigrationP21T02.PreservesCharacterizedBehavior`

[测试源码](../cases/target/account/discovery/topology_service_test.cpp#L130) · [`SimCardObservationRuntime::ObserveVerifiedCard`](../../card/runtime/card_observation_runtime.cpp) · component_integration · sim_test_target_host

- 业务与输入　可信观察与卡应用失效 / Preserves Characterized Behavior。手工装配 SimCardObservationRuntime、SimSessionRegistry 和 Topology
- 生产路径　SimCardObservationRuntime::ObserveVerifiedCard → SimSessionRegistry::PublishVerifiedSession → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimCardObservationRuntime::InvalidateVerifiedCard
- 替身　FakeDiscoveryAccountStore → SimAccountStore
- 断言　EXPECT_EQ(f.graph.accountStore.writes, 3u) | EXPECT_EQ(f.graph.accountStore.otherWrites.load(), 0u) | EXPECT_EQ(f.graph.accountStore.inserts, 0u)
- 边界　Factory/SimModule、真实卡观察来源和 Provider
- 断点　[`SimCardObservationRuntime::ObserveVerifiedCard`](../../card/runtime/card_observation_runtime.cpp)

### `MigrationP21T02.ReplacementDeduplicatesBySlot`

[测试源码](../cases/target/migration/p2_1_t02_test.cpp#L825) · [`SimCardStatusProtocol::CompleteStatusRead`](../../card/state/card_status_protocol.cpp) · service_integration · sim_test_target_host

- 业务与输入　同一槽直接换代时按原始状态和卡型独立去重。原卡已就绪或 PIN、PUK 解锁后未就绪，未经过缺卡直接换卡
- 生产路径　SimCardStatusProtocol::CompleteStatusRead → SimSessionRegistry::ReadPhysicalCard
- 替身　FaultInjectingMappingTable → SimAccountStore
- 断言　新代独立投影锁态，相同原始状态不广播，仅卡型不同时通知卡型
- 边界　串行 Card 观察域，未接入平台通知服务
- 断点　[`SimCardStatusProtocol::CompleteStatusRead`](../../card/state/card_status_protocol.cpp)

### `MigrationP21T02.ReplacementRemovalDoesNotReviveMappingCleanup`

[测试源码](../cases/target/migration/p2_1_t02_test.cpp#L711) · [`SimCardStatusProtocol::ConsumeMapping`](../../card/state/card_status_protocol.cpp) · service_integration · sim_test_target_host

- 业务与输入　新代绑定后再拔卡，旧映射清理票仍然失效。双槽分别绑定，原槽映射后保留清理票，同卡或异卡重新接入后设备报告缺卡
- 生产路径　SimCardStatusProtocol::ConsumeMapping → SimTopologyService::ForgetRemappedSlot
- 替身　FaultInjectingMappingTable → SimAccountStore
- 断言　原票和重复交付均无结果、账户通知、写入或查询，邻槽绑定与锁态不变
- 边界　真实 Account 序号校验，受控设备与 Provider，不含平台投递
- 断点　[`SimCardStatusProtocol::ConsumeMapping`](../../card/state/card_status_protocol.cpp)

### `MigrationP21T02.SenseSwitchFiltersAdmissionAndDelivery`

[测试源码](../cases/target/migration/p2_1_t02_test.cpp#L877) · [`SimCardStatusProtocol::BeginStatusRead`](../../card/state/card_status_protocol.cpp) · service_integration · sim_test_target_host

- 业务与输入　感知切换期间不发送查询，既有回包只结清原责任。两槽就绪，槽一保留两张状态票
- 生产路径　SimCardStatusProtocol::BeginStatusRead ⇢ SimCardStatusProtocol::CompleteStatusRead
- 替身　FaultInjectingMappingTable → SimAccountStore
- 断言　切换槽不创建请求，不应用缺卡或推进水位，邻槽独立接纳，解除后恢复
- 边界　显式切换事实，不含设备切换控制
- 断点　[`SimCardStatusProtocol::BeginStatusRead`](../../card/state/card_status_protocol.cpp)

### `MigrationP21T02.SuccessfulRefreshPreservesWriteOutcome`

[测试源码](../cases/target/migration/p2_1_t02_test.cpp#L569) · [`SimCardStatusProtocol::ConsumeMapping`](../../card/state/card_status_protocol.cpp) · service_integration · sim_test_target_host

- 业务与输入　拒写或成功写入后两视图均可读，刷新不改变原写入结果。双槽已就绪，原槽映射后清理，邻槽保持绑定
- 生产路径　SimCardStatusProtocol::ConsumeMapping → SimTopologyService::ForgetRemappedSlot
- 替身　FaultInjectingMappingTable → SimAccountStore
- 断言　各查询一次且先当前后历史，拒写仍为失败，写入成功不重复刷新，通知一次
- 边界　Host 可读 Provider，不含产品数据库和 IPC
- 断点　[`SimCardStatusProtocol::ConsumeMapping`](../../card/state/card_status_protocol.cpp)

### `MigrationP21T02.TrustedCurrentInvalidationClearsOnlyItsBinding`

[测试源码](../cases/target/account/discovery/topology_service_test.cpp#L207) · [`SimCardObservationRuntime::ObserveVerifiedCard`](../../card/runtime/card_observation_runtime.cpp) · component_integration · sim_test_target_host

- 业务与输入　可信观察与卡应用失效 / Trusted Current Invalidation Clears Only Its Binding。手工装配 SimCardObservationRuntime、SimSessionRegistry 和 Topology
- 生产路径　SimCardObservationRuntime::ObserveVerifiedCard → SimSessionRegistry::PublishVerifiedSession → SimTopologyService::DiscoverAccount ⇢ 后续输入/回执：SimCardObservationRuntime::InvalidateVerifiedCard
- 替身　FakeDiscoveryAccountStore → SimAccountStore
- 断言　EXPECT_EQ(f.graph.accountStore.writes, 4u) | EXPECT_EQ(f.graph.accountStore.otherWrites.load(), 0u) | EXPECT_EQ(f.graph.accountStore.inserts, 0u)
- 边界　Factory/SimModule、真实卡观察来源和 Provider
- 断点　[`SimCardObservationRuntime::ObserveVerifiedCard`](../../card/runtime/card_observation_runtime.cpp)

### `MigrationP22T01.AtomicGroupAcquirePreventsPartialLockAndDeadlock`

[测试源码](../cases/target/migration/p2_2_t01_test.cpp#L569) · [`SimResourceBarrier::Acquire`](../../device/resource/resource_barrier.cpp) · component_integration · sim_test_target_host

- 业务与输入　P2.2-T01 多硬件资源键原子组申请（全成功或全失败）与乱序并发无死锁互斥。屏障内注册多物理域（含 Available、Checking、InFlight、Quarantined 混合状态）
- 生产路径　SimResourceBarrier::Acquire → SimResourceBarrier::Quarantine → SimResourceBarrier::AcceptRecoveryEvidence → SimResourceBarrier::CancelConfirmedNotSent
- 替身　无；直测 SimResourceBarrier 生产实现
- 断言　验证空键/重复键/未知键/跨代/Checking/InFlight/Quarantined 均原子拒绝且不部分锁住邻域；逆序多键并发申请不死锁且仅一方获得规范排序的同 fence 租约
- 边界　进程内单 SimResourceBarrier 实例的原子组准入；跨进程与真实 RIL 共享域归 P7.3
- 断点　[`SimResourceBarrier::Acquire`](../../device/resource/resource_barrier.cpp)

### `MigrationP22T01.FourEndpointDualStackSharedAndIndependentRoutes`

[测试源码](../cases/target/migration/p2_2_t01_test.cpp#L650) · [`SimActivationCapacityAdmission::Admit`](../../device/resource/activation_capacity_admission.cpp) · component_integration · sim_test_target_host

- 业务与输入　P2.2-T01 四端点双栈（含稀疏槽号）、共享物理资源互斥与不同路由独立并发。槽目录声明稀疏四端点（2 Physical + 2 EuiccCapable）、双栈物理域、共享 eUICC 总线与双待容量池
- 生产路径　SimActivationCapacityAdmission::Admit → SimResourceBarrier::Acquire → SimResourceRadioRuntime::SwitchPrimaryRadio
- 替身　FakeProtocolRadioPlatformPort → SimRadioPlatformPort；FakeInlineRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；RecordingRadioResultSink → SimRadioResultSink
- 断言　验证共享 eUICC 总线跨 Owner 互斥、不同物理栈路由可并发执行、四端点双栈协议按 2 个稀疏路由原生成员发 6 条命令而非 12 条、共享硬件开关池与双待池按真实需求准入
- 边界　受控四端点双栈拓扑与计数容量准入；真实 RIL/HDI 物理域与 eUICC Port 归 P7.3
- 断点　[`SimActivationCapacityAdmission::Admit`](../../device/resource/activation_capacity_admission.cpp) → [`SimResourceRadioRuntime::ReadPrimaryRadioObservation`](../../device/resource/resource_radio_runtime.cpp)

### `MigrationP22T01.MembersSharingOneCardPortRunOneRoundBesideOtherCards`

[测试源码](../cases/target/migration/p2_2_t01_test.cpp#L957) · [`SimResourceRadioRuntime::SwitchPrimaryRadio`](../../device/resource/resource_radio_runtime.cpp) · component_integration · sim_test_target_host

- 业务与输入　P2.2-T01 两个槽共用一个物理域时，同一轮协议只占用该域一次，其他卡可同时执行命令。稀疏四槽 0、2、5、9 各有端口，5 和 9 映射到同一 eUICC 物理域，全部物理域已完成初始检查
- 生产路径　SimResourceRadioRuntime::SwitchPrimaryRadio → SimResourceBarrier::Acquire → SimResourceRadioRuntime::AcceptDeviceResult → SimResourceBarrier::Complete
- 替身　FakeProtocolRadioPlatformPort → SimRadioPlatformPort；FakeInlineRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；RecordingRadioResultSink → SimRadioResultSink
- 断言　两成员 CHECK 都发出，共用域在三阶段全部成员结束前保持 InFlight，期间同域单卡命令零发令被拒、独立卡命令完成，整轮结束后同域命令可再次发出
- 边界　受控 Host 端口映射。真实 eUICC 端口共享关系与 RIL/HDI 路由归 P7.3
- 断点　[`SimResourceRadioRuntime::SwitchPrimaryRadio`](../../device/resource/resource_radio_runtime.cpp) → [`SimResourceBarrier::Acquire`](../../device/resource/resource_barrier.cpp)

### `MigrationP22T01.PreservesCharacterizedBehavior`

[测试源码](../cases/target/migration/p2_2_t01_test.cpp#L397) · [`SimResourceRadioRuntime::SwitchPrimaryRadio`](../../device/resource/resource_radio_runtime.cpp) · component_integration · sim_test_target_host

- 业务与输入　P2.2-T01 纯双卡共享物理域三阶段协议互斥、错包拒绝与释放重入（与 Legacy 共享 BehaviorTrace 同步骤对照）。双槽两协议成员共享同一已验证物理域；初始恢复证据已接纳，平台与 Owner 派发端口受控
- 生产路径　SimResourceRadioRuntime::SwitchPrimaryRadio → SimResourceBarrier::Acquire → SimResourceRadioRuntime::AcceptDeviceResult → SimResourceBarrier::Complete → SimResourceRadioRuntime::AcknowledgeCompletedProtocolRound
- 替身　FakeProtocolRadioPlatformPort → SimRadioPlatformPort；FakeInlineRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；RecordingRadioResultSink → SimRadioResultSink
- 断言　与 Legacy 共享 12 行 BehaviorTrace（CHECK 与 COMPLETE 在途互斥零额外发令、释放后第二轮 session 递增并完成），并额外核对错 serial/session 拒收与 Drain
- 边界　仅覆盖受控双槽物理域的 Host 组件互斥行为；真实 RIL/HDI 共享域与路由归 P7.3
- 断点　[`SimResourceRadioRuntime::SwitchPrimaryRadio`](../../device/resource/resource_radio_runtime.cpp) → [`SimResourceRadioRuntime::AcceptDeviceResult`](../../device/resource/resource_radio_runtime.cpp)

### `MigrationP22T01.QuarantineAndStopDrainRequireRealTermination`

[测试源码](../cases/target/migration/p2_2_t01_test.cpp#L887) · [`SimResourceRadioRuntime::SwitchPrimaryRadio`](../../device/resource/resource_radio_runtime.cpp) · component_integration · sim_test_target_host

- 业务与输入　P2.2-T01 多物理域三阶段协议隔离、Stop 封口与完整整轮恢复后 Drain。四端点稀疏路由的双栈三阶段协议已发出 CHECK，随后收到缺少结束/复用证据的结果并触发 Stop
- 生产路径　SimResourceRadioRuntime::SwitchPrimaryRadio → SimResourceRadioRuntime::AcceptDeviceResult → SimResourceRadioRuntime::StopAcceptingAndObserveCloseGate → SimResourceRadioRuntime::RecoverProtocolRound
- 替身　FakeProtocolRadioPlatformPort → SimRadioPlatformPort；FakeInlineRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；RecordingRadioResultSink → SimRadioResultSink
- 断言　验证未证明结束的结果隔离全部物理域并向 Owner 报告 Unknown、Stop 后保持未 Drained 并拒接新请求、残缺恢复被拒、完整整轮恢复释放全部物理域并使 CloseGate 返回 true
- 边界　受控 Host 隔离与排空闭环；真实 RIL/HDI 设备终止事件源归 P7.3
- 断点　[`SimResourceRadioRuntime::SwitchPrimaryRadio`](../../device/resource/resource_radio_runtime.cpp) → [`SimResourceRadioRuntime::StopAcceptingAndObserveCloseGate`](../../device/resource/resource_radio_runtime.cpp) → [`SimResourceRadioRuntime::RecoverProtocolRound`](../../device/resource/resource_radio_runtime.cpp)

### `MigrationP22T01.RejectsForgedExclusivityWithoutEvidence`

[测试源码](../cases/target/migration/p2_2_t01_test.cpp#L767) · [`SimResourceBarrier::AcceptInitialRecoveryEvidence`](../../device/resource/resource_barrier.cpp) · component_integration · sim_test_target_host

- 业务与输入　P2.2-T01 无初始恢复证据、矛盾路由观测与伪造释放证据的严格拒绝。构造未完成初始检查的物理域、各类矛盾路由观测与不完整/伪造租约释放证据
- 生产路径　SimResourceBarrier::AcceptInitialRecoveryEvidence → SimResourceBarrier::Complete → SimResourceBarrier::AcceptRecoveryEvidence → SimResourceRadioRuntime::ReadPrimaryRadioObservation → SimResourceRadioRuntime::SwitchPrimaryRadio
- 替身　FakeProtocolRadioPlatformPort → SimRadioPlatformPort；FakeInlineRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；RecordingRadioResultSink → SimRadioResultSink
- 断言　验证缺少有效初始恢复证据拒绝开放、矛盾路由清空 simRouting_、不匹配路由/成员集拒绝发令、子集键/错 fence/未结束/未复用/已发令取消等伪造释放全部返回 false
- 边界　受控 Host 负控边界验证；真实 RIL/HDI 硬件终止凭据来源归 P7.3
- 断点　[`SimResourceBarrier::AcceptInitialRecoveryEvidence`](../../device/resource/resource_barrier.cpp) → [`SimResourceBarrier::Complete`](../../device/resource/resource_barrier.cpp) → [`SimResourceRadioRuntime::ReadPrimaryRadioObservation`](../../device/resource/resource_radio_runtime.cpp)

### `MigrationP22T01.SharedAndSeparatePortsAreGrantedOrRefusedTogether`

[测试源码](../cases/target/migration/p2_2_t01_test.cpp#L1024) · [`SimResourceRadioRuntime::SwitchPrimaryRadio`](../../device/resource/resource_radio_runtime.cpp) · component_integration · sim_test_target_host

- 业务与输入　P2.2-T01 一轮同时涉及共用域和独立域时整组接纳或整组拒绝，隔离后只由整轮恢复释放。槽 0、2 各有独立物理域，5 和 9 共用一个物理域，槽 7 没有端口
- 生产路径　SimResourceRadioRuntime::SwitchPrimaryRadio → SimResourceBarrier::Acquire → SimResourceRadioRuntime::AcceptDeviceResult → SimResourceRadioRuntime::StopAcceptingAndObserveCloseGate → SimResourceRadioRuntime::RecoverProtocolRound
- 替身　FakeProtocolRadioPlatformPort → SimRadioPlatformPort；FakeInlineRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；RecordingRadioResultSink → SimRadioResultSink
- 断言　任一域被占用或任一成员无端口时零发令且其他域仍可用，全部可用时三成员占用两个域，结束证据不足时两域同时隔离而槽 2 不受影响，残缺成员恢复被拒、整轮恢复后关闭门控为 true
- 边界　受控 Host 端口映射与合成设备证据。真实设备结束信号归 P7.3
- 断点　[`SimResourceRadioRuntime::SwitchPrimaryRadio`](../../device/resource/resource_radio_runtime.cpp) → [`SimResourceRadioRuntime::RecoverProtocolRound`](../../device/resource/resource_radio_runtime.cpp)

### `MigrationP22T02.DuplicateAndConflictingRepliesAcrossLifecycle`

[测试源码](../cases/target/migration/p2_2_t02_test.cpp#L1045) · [`SimResourceRadioRuntime::AcceptDeviceResult`](../../device/resource/resource_radio_runtime.cpp) · component_integration · sim_test_target_host

- 业务与输入　P2.2-T02 全生命周期重复回包与冲突回包（早回、完成后、UPDATE NOTIFY/Error ACK、恢复后与计数容量旧 fence）。构造提交内重入早回、正常完成、三阶段 UPDATE 与计数容量占用场景
- 生产路径　SimResourceRadioRuntime::AcceptDeviceResult → SimResourceRadioRuntime::SwitchPrimaryRadio → SimResourceRadioRuntime::CompletePhase → SimResourceBarrier::ReleaseCapacityOccupancy
- 替身　FakeTerminationRadioPlatformPort → SimRadioPlatformPort；FakeControllableRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；RecordingRadioResultSink → SimRadioResultSink
- 断言　早回同值去重、早回冲突升级隔离；完成后与恢复后重复回包拒收；UPDATE 重复 NOTIFY/重复 error ACK 拒收且首条迟到 error ACK 传至 COMPLETE；计数容量重复/旧 fence/未证实释放全拒收
- 边界　受控 Host 全路径重复与冲突回包验证；真实 RIL 传输层重复回调归 P7.3
- 断点　[`SimResourceRadioRuntime::AcceptDeviceResult`](../../device/resource/resource_radio_runtime.cpp) → [`SimResourceRadioRuntime::BufferEarlyResult`](../../device/resource/resource_radio_runtime.cpp) → [`SimResourceBarrier::ReleaseCapacityOccupancy`](../../device/resource/resource_barrier.cpp)

### `MigrationP22T02.PreservesCharacterizedBehavior`

[测试源码](../cases/target/migration/p2_2_t02_test.cpp#L518) · [`SimResourceRadioRuntime::SwitchPrimaryRadio`](../../device/resource/resource_radio_runtime.cpp) · component_integration · sim_test_target_host

- 业务与输入　P2.2-T02 双槽三阶段协议超时隔离、错会话与迟到/重复回包拒收及真实恢复后重入（与 Legacy 共享 BehaviorTrace）。双槽两协议成员共享已验证物理域，平台与 Owner 派发端口受控
- 生产路径　SimResourceRadioRuntime::SwitchPrimaryRadio → SimResourceRadioRuntime::EndLegacySenseSwitch → SimResourceRadioRuntime::AcceptDeviceResult → SimResourceRadioRuntime::RecoverProtocolRound → SimResourceRadioRuntime::AcknowledgeCompletedProtocolRound
- 替身　FakeTerminationRadioPlatformPort → SimRadioPlatformPort；FakeControllableRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；RecordingRadioResultSink → SimRadioResultSink
- 断言　与 Legacy 共享 13 行 BehaviorTrace，核对错会话和晚回隔离、超时无多余发令、Target 隔离前后实际收据中的冻结成员一致、恢复后重入与最终排空
- 边界　Target 的映射观测来自生产 Device 收据中的冻结成员与能力；真实 Modem 映射回读、RIL/HDI 和硬件结束凭据归 P7.3
- 断点　[`SimResourceRadioRuntime::SwitchPrimaryRadio`](../../device/resource/resource_radio_runtime.cpp) → [`SimResourceRadioRuntime::EndLegacySenseSwitch`](../../device/resource/resource_radio_runtime.cpp) → [`SimResourceRadioRuntime::RecoverProtocolRound`](../../device/resource/resource_radio_runtime.cpp)

### `MigrationP22T02.StopSeparatesDeviceDrainFromOwnerDrain`

[测试源码](../cases/target/migration/p2_2_t02_test.cpp#L1196) · [`SimResourceRadioRuntime::StopAcceptingAndObserveCloseGate`](../../device/resource/resource_radio_runtime.cpp) · component_integration · sim_test_target_host

- 业务与输入　P2.2-T02 Stop 封口严格区分 Device Drain 与 Owner Drain（挂起回调、QueueStateUnknown 重放、已结束协议回执、审计不可用与并发竞态）。使用可控 Owner 派发端口分别模拟挂起任务、QueueStateUnknown、未确认 simDeviceEnded_ 回执与审计不可用
- 生产路径　SimResourceRadioRuntime::StopAcceptingAndObserveCloseGate → SimResourceRadioRuntime::DeviceResourcesDrained → SimResourceRadioRuntime::OwnerCallbacksDrained → SimResourceRadioRuntime::FlushOwnerDeliveries → SimResourceRadioRuntime::ReadCloseReceipt
- 替身　FakeTerminationRadioPlatformPort → SimRadioPlatformPort；FakeControllableRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；RecordingRadioResultSink → SimRadioResultSink
- 断言　设备结束而 Owner 回调/回执未结清时 DeviceResourcesDrained 为 true 而 OwnerCallbacksDrained 与 CloseGate 为 false；审计不可用返回 nullopt；并发 Stop/回包/Flush 无竞态且单次精确交付
- 边界　受控 Host 调度器关闭排空与 TSan 并发验证；真实 FFRT/Binder 与设备结束先后归 P7.3
- 断点　[`SimResourceRadioRuntime::StopAcceptingAndObserveCloseGate`](../../device/resource/resource_radio_runtime.cpp) → [`SimResourceRadioRuntime::DeviceResourcesDrained`](../../device/resource/resource_radio_runtime.cpp) → [`SimResourceRadioRuntime::FlushOwnerDeliveries`](../../device/resource/resource_radio_runtime.cpp)

### `MigrationP22T02.UnregisteredLeaseRepliesAndUnsentHandoffCloseCleanly`

[测试源码](../cases/target/migration/p2_2_t02_test.cpp#L708) · [`SimResourceRadioRuntime::AcceptDeviceResult`](../../device/resource/resource_radio_runtime.cpp) · component_integration · sim_test_target_host

- 业务与输入　P2.2-T02 关闭 SIM-029 阻塞项 D2D-07（未登记租约的设备回包拒收、未发令租约回收与 Stop 结清）。注册物理域并构造未登记 token、未发令失败（qualify/PermitSend/ConfirmedNotSent/多成员交错）与仅在 Barrier 持有的外部租约
- 生产路径　SimResourceRadioRuntime::AcceptDeviceResult → SimResourceRadioRuntime::SwitchPrimaryRadio → SimResourceBarrier::CancelConfirmedNotSent → SimResourceRadioRuntime::StopAcceptingAndObserveCloseGate
- 替身　FakeTerminationRadioPlatformPort → SimRadioPlatformPort；FakeControllableRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；RecordingRadioResultSink → SimRadioResultSink
- 断言　未登记或已取消的设备 token 被拒收；未发令失败无 InFlight 遗留；半发令半未发令隔离至整轮恢复；外部租约只接受原持有者取消，Stop 在真正结清后返回 true
- 边界　受控 Host 进程内 Barrier 与 Runtime 租约收口验证；真实 RIL/HDI 共享资源归 P7.3
- 断点　[`SimResourceRadioRuntime::AcceptDeviceResult`](../../device/resource/resource_radio_runtime.cpp) → [`SimResourceRadioRuntime::SettleHandoff`](../../device/resource/resource_radio_runtime.cpp)

### `MigrationP22T02.WaitTimeoutLateDeviceEndAndRefusalToReuseBeforeRealEnd`

[测试源码](../cases/target/migration/p2_2_t02_test.cpp#L872) · [`SimResourceBarrier::AcceptRecoveryEvidence`](../../device/resource/resource_barrier.cpp) · component_integration · sim_test_target_host

- 业务与输入　P2.2-T02 等待超时隔离、设备迟到结束凭据恢复与实际结束前拒绝物理域及计数容量复用。分别构造普通命令超时、三阶段 CHECK 全未生效 vs 部分生效超时，以及单配额激活容量池
- 生产路径　SimResourceBarrier::AcceptRecoveryEvidence → SimResourceRadioRuntime::EndLegacySenseSwitch → SimResourceRadioRuntime::AcceptDeviceResult → SimResourceRadioRuntime::RecoverProtocolRound → SimResourceBarrier::SettleCapacity
- 替身　FakeTerminationRadioPlatformPort → SimRadioPlatformPort；FakeControllableRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；RecordingRadioResultSink → SimRadioResultSink
- 断言　超时后在真实结束前拒接新会话复用与缺凭据恢复；普通命令与全未生效 CHECK 可按真实迟到结束凭据恢复，部分生效三阶段须整轮恢复；计数容量在 Unknown 与未结束时拒绝释出
- 边界　受控 Host 物理域与计数容量恢复验证；真实硬件结束事件源归 P7.3
- 断点　[`SimResourceBarrier::AcceptRecoveryEvidence`](../../device/resource/resource_barrier.cpp) → [`SimResourceBarrier::SettleCapacity`](../../device/resource/resource_barrier.cpp) → [`SimResourceRadioRuntime::AcceptRecoveredResult`](../../device/resource/resource_radio_runtime.cpp)

### `MigrationP23T01.MappingSemantics`

[测试源码](../cases/target/migration/p2_3_t01_test.cpp#L71) · [`SimPin2UnlockView::MapOutcome`](../../card/security/sim_pin2_unlock_view.cpp) · component_integration · sim_test_target_host

- 业务与输入　映射表与边界常量语义 / Mapping Table and Boundary Constants。回包结果按行受控
- 生产路径　SimPin2UnlockView::MapOutcome → SimPin2UnlockView::LocalPtrNullReturn
- 替身　无（纯决策视图）
- 断言　三态映射逐项正确且 remain 透传；无句柄与超时常量等于刻画观测
- 边界　FFRT 锁时序与真实 RIL 回包为源码确认边界
- 断点　[`SimPin2UnlockView::MapOutcome`](../../card/security/sim_pin2_unlock_view.cpp)

### `MigrationP23T01.PreservesCharacterizedBehavior`

[测试源码](../cases/target/migration/p2_3_t01_test.cpp#L43) · [`SimPin2UnlockView::MapOutcome`](../../card/security/sim_pin2_unlock_view.cpp) · component_integration · sim_test_target_host

- 业务与输入　PIN2 解锁错误映射对照 / PIN2 Unlock Error Mapping。回包结果按行受控
- 生产路径　SimPin2UnlockView::MapOutcome
- 替身　无（纯决策视图）
- 断言　行为追踪 rows == Legacy 冻结三行（密码错=INCORRECT 外层成功；其他错=FAIL+RIL_CMD_FAIL；成功=OK）
- 边界　无会话句柄与超时分支为源码确认边界；FFRT 锁时序由 P6.5-T01 刻画
- 断点　[`SimPin2UnlockView::MapOutcome`](../../card/security/sim_pin2_unlock_view.cpp)

### `MigrationP23T02.MappingAndPassthroughSemantics`

[测试源码](../cases/target/migration/p2_3_t02_test.cpp#L81) · [`SimPersoAuthView::AuthPassthrough`](../../card/security/sim_perso_auth_view.cpp) · component_integration · sim_test_target_host

- 业务与输入　映射表与透传语义 / Mapping and Passthrough Semantics。回包结果与状态字按行受控
- 生产路径　SimPersoAuthView::AuthPassthrough
- 替身　无（纯决策视图）
- 断言　incorrect 非零错误=FAIL+RIL_CMD_FAIL；incorrect 标记=INCORRECT 外层成功；成功=OK；透传保留 sw1/sw2/resp/返回码
- 边界　真实 RIL 回包与 FFRT 锁时序为源码确认边界；禁止诊断持久化认证数据
- 断点　[`SimPersoAuthView::AuthPassthrough`](../../card/security/sim_perso_auth_view.cpp)

### `MigrationP23T02.PreservesCharacterizedBehavior`

[测试源码](../cases/target/migration/p2_3_t02_test.cpp#L43) · [`SimPersoAuthView::MapSimlockOutcome`](../../card/security/sim_perso_auth_view.cpp) · component_integration · sim_test_target_host

- 业务与输入　个性化锁与认证透传对照 / Perso Lock and Auth Passthrough。回包结果按行受控
- 生产路径　SimPersoAuthView::MapSimlockOutcome → SimPersoAuthView::AuthPassthrough
- 替身　无（纯决策视图）
- 断言　行为追踪 rows == Legacy 冻结三行（incorrect 外层成功 remain=3；成功=OK；auth 透传 sw1/sw2/resp）
- 边界　无会话句柄与超时分支为源码确认边界；诊断不持久化认证数据
- 断点　[`SimPersoAuthView::MapSimlockOutcome`](../../card/security/sim_perso_auth_view.cpp)

### `MigrationP24T01.EncodesNumbersToBcdConsistently`

[测试源码](../cases/target/migration/p2_4_t01_test.cpp#L171) · [`EncodeNumberToBcd`](../../card/records/codec/number_bcd_codec.cpp) · production_function_unit · sim_test_target_host

- 业务与输入　P2.4-T01 号码 BCD 编码与解码往返及边界验证。无外部状态；覆盖偶/奇位数、国际加号、includeLength、ADN/Caller 扩展表与非法字符失败保留前缀
- 生产路径　EncodeNumberToBcd → DecodeBcdNumber
- 替身　无；纯函数直测，与 LegacyCodecCompatibility.NumberEncode 对齐
- 断言　验证字节编码结果、失败返回及保留前缀，并核对单字符 0x91+* 等安全边界不越界
- 边界　仅覆盖 Host 纯编解码契约；ADN/语音邮箱写入消费者分别归 P4.1 与 P2.6-T03
- 断点　[`EncodeNumberToBcd`](../../card/records/codec/number_bcd_codec.cpp) → [`DecodeBcdNumber`](../../card/records/codec/number_bcd_codec.cpp)

### `MigrationP24T01.HandlesSurrogatesOverflowAndEdgeBounds`

[测试源码](../cases/target/migration/p2_4_t01_test.cpp#L227) · [`DecodeUcsOrCphsNameField`](../../card/records/codec/gsm_ucs_name_codec.cpp) · production_function_unit · sim_test_target_host

- 业务与输入　P2.4-T01 未配对 UTF-16 代理码元、极端有符号边界与嵌入式 NUL 专项验证。无外部状态；构造未配对高/低代理、合法代理对、INT_MAX/INT_MIN 边界、截断名称字段与嵌入式 NUL
- 生产路径　DecodeUcsOrCphsNameField → DecodeCphs7BitName → DecodeGsm7BitName → DecodeBcdNumber
- 替身　无；纯函数直测
- 断言　未配对代理、短 0x80 和非零偏移的截断 0x82 返回空串；完整压缩头缺负载时保留旧字节结果；合法代理对输出 4 字节 UTF-8；无效整数边界返回空串；CPHS 遇嵌入式 NUL 截止
- 边界　仅覆盖 Host 纯编解码安全边界；原生产品编译与平台差异归 P7.3
- 断点　[`DecodeUcsOrCphsNameField`](../../card/records/codec/gsm_ucs_name_codec.cpp) → [`DecodeGsm7BitName`](../../card/records/codec/gsm_ucs_name_codec.cpp) → [`DecodeBcdNumber`](../../card/records/codec/number_bcd_codec.cpp)

### `MigrationP24T01.PreservesCharacterizedBehavior`

[测试源码](../cases/target/migration/p2_4_t01_test.cpp#L138) · [`DecodeCphs7BitName`](../../card/records/codec/cphs_codec.cpp) · production_function_unit · sim_test_target_host

- 业务与输入　P2.4-T01 CPHS 七位解码核心契约回归。无外部状态；覆盖空串、首 FF、中段 FF、扩展 ESC、未映射 ESC、连续 ESC、未配对半字节与超表值
- 生产路径　DecodeCphs7BitName
- 替身　无；纯函数直测
- 断言　验证五个既定 Legacy 向量以及未映射 ESC 退回基本表、跳过超表值保留 ESC、末尾孤立 ESC 与空输入
- 边界　仅覆盖 CPHS 七位解码契约回归；号码编码回归见同文件独立用例
- 断点　[`DecodeCphs7BitName`](../../card/records/codec/cphs_codec.cpp)

### `MigrationP24T01.PreservesUcs81ResultWhenBaseByteIsMissing`

[测试源码](../cases/target/migration/p2_4_t01_test.cpp#L303) · [`DecodeUcsOrCphsNameField`](../../card/records/codec/gsm_ucs_name_codec.cpp) · production_function_unit · sim_test_target_host

- 业务与输入　P2.4-T01 非零偏移处 0x81 名称缺少基址字节时保持 Legacy 结果。无外部状态；直接传入只含前缀和计数的 0x81 字段，改变偏移、计数和字段总长
- 生产路径　DecodeUcsOrCphsNameField → DecodeCphs7BitName
- 替身　无；纯函数直测，期望值取自共享场景的 Legacy 实测
- 断言　计数非零且总长不少于 4 时返回 U+FF00；计数为零、总长为 3 或只剩前缀时仍按 CPHS 解整段；同长度的 0x82 仍为空
- 边界　仅覆盖防御性非零偏移；当前两个生产调用方都传偏移零
- 断点　[`DecodeUcsOrCphsNameField`](../../card/records/codec/gsm_ucs_name_codec.cpp) → [`TryDecodeUcsOrCphsNameField`](../../card/records/codec/gsm_ucs_name_codec.cpp)

### `MigrationP24T02.DecodesPlmnBoundariesAndOverflowOffsets`

[测试源码](../cases/target/migration/p2_4_t02_test.cpp#L81) · [`DecodeBcdPlmn`](../../card/records/codec/plmn_tlv_codec.cpp) · production_function_unit · sim_test_target_host

- 业务与输入　P2.4-T02 PLMN 偏移边界、填充与有符号溢出防护专项验证。无外部状态；构造合法 5/6 位 PLMN、首字节 F 填充、小写 f、截断、负偏移与 INT_MAX 偏移输入
- 生产路径　DecodeBcdPlmn
- 替身　无；直接调用 Target PLMN 解码函数
- 断言　核对 5/6 位解码结果、首字节 F 空返、截断空返、负偏移与 INT_MAX/INT_MIN 偏移不溢出且返回空串
- 边界　仅覆盖 DecodeBcdPlmn 边界与防溢出语义；不含 EF_PLMN 记录表读取与产品编译
- 断点　[`DecodeBcdPlmn`](../../card/records/codec/plmn_tlv_codec.cpp)

### `MigrationP24T02.ParsesTlvBinaryAndBoundaryStreams`

[测试源码](../cases/target/migration/p2_4_t02_test.cpp#L118) · [`SimTlvCursor::Next`](../../card/records/codec/plmn_tlv_codec.cpp) · production_function_unit · sim_test_target_host

- 业务与输入　P2.4-T02 TLV 字节流构造、最大双字节长度、未知标签及终止后访问器安全验证。无外部状态；构造二进制向量 TLV、255 字节 0x81 扩展长度、0x80/0x82 非法长度、00/FF 停止标签、截断与奇数十六进制流
- 生产路径　SimTlvCursor::Next → SimTlvCursor::GetTagCode → SimTlvCursor::GetValueLength → SimTlvCursor::GetValue
- 替身　无；直接调用 Target SimTlvCursor
- 断言　核对字节流构造、0x01/0xFE 未知标签、255 字节长载荷、非法长度与截断终止以及终止前后访问器返回安全值
- 边界　仅覆盖 Target SimTlvCursor 边界；共享 ASN.1 维持 utils/codec 原归属，消费者联验与原生编译归后续任务
- 断点　[`SimTlvCursor::Next`](../../card/records/codec/plmn_tlv_codec.cpp)

### `MigrationP25T01.EfPathsFollowLegacyCardTypeTables`

[测试源码](../cases/target/migration/p2_5_t01_test.cpp#L170) · [`SimEfPathRouter::BuildLoadSet`](../../card/records/files/sim_ef_path_router.cpp) · component_integration · sim_test_target_host

- 业务与输入　卡型路径表逐行对照 / Card Family Path Table。每家族独立运行时实例，无跨家族状态
- 生产路径　SimEfPathRouter::BuildLoadSet → 行比对
- 替身　无（纯查表运行时）
- 断言　trace.Check(family-sim|family-usim|family-isim|family-ruim) == Legacy 冻结路径表行
- 边界　CSIM 与双模家族、IST/PCSCF 等 ISIM 专属初始装载、逐 EF 全量对照
- 断点　[`SimEfPathRouter::BuildLoadSet`](../../card/records/files/sim_ef_path_router.cpp)

### `MigrationP25T01.LateReplyOfAnEarlierSubmissionStaysOutOfALaterOne`

[测试源码](../cases/target/migration/p2_5_t01_test.cpp#L283) · [`SimTransparentIoRunner::SubmitIo`](../../card/records/files/sim_transparent_io_runner.cpp) · component_integration · sim_test_target_host

- 业务与输入　透明 IO 晚回只结清原请求 / Transparent IO Reply Ownership。第一次提交超时，其应答在后一次等待期间或后一次完成之后才到达
- 生产路径　SimTransparentIoRunner::SubmitIo → FakeScriptedIoPort::Submit → FakeScriptedIoPort::AwaitReply
- 替身　FakeScriptedIoPort（虚拟时间等待，可在等待期间或返回后向任一次提交补发应答）
- 断言　旧应答不结束后一次等待、不写入缓存；后一次由自己的应答结束；完成后到达的旧应答不覆盖新结果
- 边界　真实 RIL 端口的时钟与线程由产品接入验证
- 断点　[`SimTransparentIoRunner::SubmitIo`](../../card/records/files/sim_transparent_io_runner.cpp)

### `MigrationP25T01.OverlappingCallersEachGetTheirOwnReply`

[测试源码](../cases/target/migration/p2_5_t01_test.cpp#L329) · [`SimTransparentIoRunner::SubmitIo`](../../card/records/files/sim_transparent_io_runner.cpp) · component_integration · sim_test_target_host

- 业务与输入　透明 IO 重叠提交各取自己的应答 / Transparent IO Overlapping Callers。A 等待期间 B 经另一端口提交，Legacy 在等待时释放锁，允许这种重叠
- 生产路径　SimTransparentIoRunner::SubmitIo → FakeScriptedIoPort::Submit → FakeScriptedIoPort::AwaitReply
- 替身　FakeScriptedIoPort（虚拟时间等待，可在等待期间或返回后向任一次提交补发应答）
- 断言　A 的应答在 B 提交之后到达时结束 A 的等待并只交给 A；只有 B 的应答到达时 A 继续等待，超时后得到提交时的缓存
- 边界　真实 RIL 端口的时钟与线程由产品接入验证
- 断点　[`SimTransparentIoRunner::SubmitIo`](../../card/records/files/sim_transparent_io_runner.cpp)

### `MigrationP25T01.TransparentIoStateWords`

[测试源码](../cases/target/migration/p2_5_t01_test.cpp#L202) · [`SimTransparentIoRunner::SubmitIo`](../../card/records/files/sim_transparent_io_runner.cpp) · component_integration · sim_test_target_host

- 业务与输入　透明 IO 状态字与缓存语义 / Transparent IO Words and Cache。脚本化端口按行受控回包
- 生产路径　SimTransparentIoRunner::SubmitIo → FakeScriptedIoPort::Submit → FakeScriptedIoPort::AwaitReply
- 替身　ScriptedIoPort（即时回包或不应答）
- 断言　trace.Check(io-ok|io-timeout-stale|io-ok-again) == Legacy 冻结行
- 边界　载荷十六进制解析与过短 ERR_FAIL（Legacy 构造层入口，SIM-011 覆盖边界）
- 断点　[`SimTransparentIoRunner::SubmitIo`](../../card/records/files/sim_transparent_io_runner.cpp)

### `MigrationP25T01.WaitBelongsToTheHostAndLateReplyOverwritesTheCache`

[测试源码](../cases/target/migration/p2_5_t01_test.cpp#L243) · [`SimTransparentIoRunner::SubmitIo`](../../card/records/files/sim_transparent_io_runner.cpp) · component_integration · sim_test_target_host

- 业务与输入　透明 IO 等待归宿主、晚回只写缓存 / Transparent IO Wait and Late Reply。同一运行器先后提交两次，第一次有应答，第二次在预算耗尽后才应答
- 生产路径　SimTransparentIoRunner::SubmitIo → FakeScriptedIoPort::Submit → FakeScriptedIoPort::AwaitReply
- 替身　FakeScriptedIoPort（虚拟时间等待，可在等待期间或返回后向任一次提交补发应答）
- 断言　每次提交只等待一次且预算原样传入；超时返回提交值和旧缓存；最后一次提交的晚回覆盖缓存
- 边界　真实 RIL 端口的时钟与线程由产品接入验证
- 断点　[`SimTransparentIoRunner::SubmitIo`](../../card/records/files/sim_transparent_io_runner.cpp)

### `MigrationP25T02.ChainLoopSemantics`

[测试源码](../cases/target/migration/p2_5_t02_test.cpp#L168) · [`SimLinearRecordRuntime::RunChain`](../../card/records/files/sim_linear_record_runtime.cpp) · component_integration · sim_test_target_host

- 业务与输入　线性链循环语义 / Linear Chain Loop Semantics。脚本化传输按行受控回包
- 生产路径　SimLinearRecordRuntime::RunChain → FakeScriptedChainTransport
- 替身　FakeScriptedChainTransport（描述符/无效表/记录载荷受控）
- 断言　边界=声明记录数；SEEK 无效跳过不发请求；非法描述符与静默中止 r0
- 边界　迟到回包与串号丢弃属 RIL 侧语义（SIM-011），此处只刻画链循环
- 断点　[`SimLinearRecordRuntime::RunChain`](../../card/records/files/sim_linear_record_runtime.cpp)

### `MigrationP25T02.PreservesCharacterizedBehavior`

[测试源码](../cases/target/migration/p2_5_t02_test.cpp#L143) · [`SimLinearRecordRuntime::BuildFamilyDigest`](../../card/records/files/sim_linear_record_runtime.cpp) · component_integration · sim_test_target_host

- 业务与输入　线性链摘要逐家族对照 / Linear Chain Digest Per Family。每家族独立运行时实例，Legacy 形状传输不回描述符
- 生产路径　SimLinearRecordRuntime::BuildFamilyDigest → SimLinearRecordRuntime::RunChain → FakeLegacyGraphTransport
- 替身　FakeLegacyGraphTransport（描述符不应答，链中止）
- 断言　行为追踪 rows == Legacy 冻结 4 家族链摘要行
- 边界　仅刻画链摘要；记录载荷逐字节、更新 SW 与迟到结果由 SIM-011 透明 IO 边界覆盖
- 断点　[`SimLinearRecordRuntime::BuildFamilyDigest`](../../card/records/files/sim_linear_record_runtime.cpp)

### `MigrationP26T01.PreservesCharacterizedBehavior`

[测试源码](../cases/target/migration/p2_6_t01_test.cpp#L136) · [`SimRecordLoadSession::BuildLoadDigest`](../../card/records/sim_load_session.cpp) · component_integration · sim_test_target_host

- 业务与输入　装载会话整轮对照 / Load Session Full Round。每阶段独立运行时实例，Legacy 形状传输不回描述符
- 生产路径　SimRecordLoadSession::BuildLoadDigest → SimRecordLoadSession::RunLoadChain → FakeLegacyLoadTransport
- 替身　FakeLegacyLoadTransport（描述符不应答，链中止）
- 断言　行为追踪 rows == Legacy 冻结 READY/Refresh 两行
- 边界　ICCID 重载计数定时器竞争与锁定态 LI/PL/ICCID 局部装载为源码确认边界
- 断点　[`SimRecordLoadSession::BuildLoadDigest`](../../card/records/sim_load_session.cpp)

### `MigrationP26T01.SerialAndRefreshSemantics`

[测试源码](../cases/target/migration/p2_6_t01_test.cpp#L161) · [`SimRecordLoadSession::StaleSerial`](../../card/records/sim_load_session.cpp) · component_integration · sim_test_target_host

- 业务与输入　串号挡板与刷新分支语义 / Serial Baffle and Refresh Branches。锚点与回包串号按行受控
- 生产路径　SimRecordLoadSession::StaleSerial → SimRecordLoadSession::RefreshCountDelta → SimRecordLoadSession::RunLoadChain
- 替身　FakeScriptedLoadTransport（成功描述符+受控无效表）
- 断言　串号边界丢弃/回绕与无 serial 保留；MBDN 等计数 +1、FDN/CFIS/CFF 为 0、默认整轮；边界=声明记录数且 SEEK 跳过
- 边界　邻槽隔离由账户图跨槽断言覆盖；迟到回包仅写缓存不唤醒
- 断点　[`SimRecordLoadSession::StaleSerial`](../../card/records/sim_load_session.cpp)

### `MigrationP26T02.PreservesCharacterizedBehavior`

[测试源码](../cases/target/migration/p2_6_t02_test.cpp#L55) · [`SimImsiReloadView::RequestCount`](../../card/records/sim_imsi_reload_view.cpp) · component_integration · sim_test_target_host

- 业务与输入　IMSI 回包请求计数对照 / IMSI Reply Request Count。派发线路按刻画事实固定为不派发
- 生产路径　SimImsiReloadView::RequestCount → SimImsiReloadView::OnImsiReply
- 替身　无（纯决策视图）
- 断言　行为追踪 rows == Legacy 冻结两行（空/有值均一次请求）
- 边界　装弹重取的派发死路径与串号挡板为源码确认边界；通知次序为源码确认
- 断点　[`SimImsiReloadView::RequestCount`](../../card/records/sim_imsi_reload_view.cpp)

### `MigrationP26T02.ReplyDecisionSemantics`

[测试源码](../cases/target/migration/p2_6_t02_test.cpp#L80) · [`SimImsiReloadView::OnImsiReply`](../../card/records/sim_imsi_reload_view.cpp) · component_integration · sim_test_target_host

- 业务与输入　IMSI 回包决策语义 / IMSI Reply Decision Semantics。回包值与已重取标志按行受控
- 生产路径　SimImsiReloadView::OnImsiReply
- 替身　无（纯决策视图）
- 断言　有值=按旧序通知并保存国家码；空值首回=延迟重取装弹；重复空值=静默；派发后计数 +1
- 边界　EF IMSI 样板与 MSISDN 桥不替代 RIL 重取；通知次序为源码确认
- 断点　[`SimImsiReloadView::OnImsiReply`](../../card/records/sim_imsi_reload_view.cpp)

### `MigrationP26T03.PreservesCharacterizedBehavior`

[测试源码](../cases/target/migration/p2_6_t03_test.cpp#L48) · [`SimVoiceMailWriteView::WritePayload`](../../card/records/sim_voice_mail_write_view.cpp) · component_integration · sim_test_target_host

- 业务与输入　语音邮箱写卡决策对照 / Voice Mail Write Decision。读缓存与可用性按行受控
- 生产路径　SimVoiceMailWriteView::WritePayload → SimVoiceMailWriteView::CfisAvailable
- 替身　无（纯决策视图）
- 断言　行为追踪 rows == Legacy 冻结三行（计数写原串且成功；CFIS 与无缓存不写且失败）
- 边界　真实卡写入与 CPHS 邮箱镜像（LD-09）为源码确认边界；LD-08 裁决归架构负责人
- 断点　[`SimVoiceMailWriteView::WritePayload`](../../card/records/sim_voice_mail_write_view.cpp)

### `MigrationP26T03.WriteDecisionSemantics`

[测试源码](../cases/target/migration/p2_6_t03_test.cpp#L81) · [`SimVoiceMailWriteView::CfisAvailable`](../../card/records/sim_voice_mail_write_view.cpp) · component_integration · sim_test_target_host

- 业务与输入　写卡决策与可用性语义 / Write Decision and Availability Semantics。读缓存与可用性按行受控
- 生产路径　SimVoiceMailWriteView::CfisAvailable → SimVoiceMailWriteView::WritePayload
- 替身　无（纯决策视图）
- 断言　可用缓存=写原串且成功；不可用=不写且失败；CFIS 要求长度>1 且非全 FF
- 边界　真实卡写入与部分写效果为源码确认边界
- 断点　[`SimVoiceMailWriteView::CfisAvailable`](../../card/records/sim_voice_mail_write_view.cpp)

### `MigrationP26T04.PreservesCharacterizedBehavior`

[测试源码](../cases/target/migration/p2_6_t04_test.cpp#L58) · [`SimEonsSpnView::ResolveEons`](../../card/records/sim_eons_spn_view.cpp) · component_integration · sim_test_target_host

- 业务与输入　EONS 显示与 SPN 条件对照 / EONS Display and SPN Condition。OPL/PNN 缓存与 SPN 显示字节按行受控
- 生产路径　SimEonsSpnView::ResolveEons → SimEonsSpnView::SpnCondition
- 替身　无（纯决策视图）
- 断言　行为追踪 rows == Legacy 冻结五行（长/短名命中、LAC 落空、SPN 本地/漫游条件）
- 边界　codec 未定义输入（LD-34）为源码确认边界；PNN/OPL 解码由 SIM-014 场景覆盖
- 断点　[`SimEonsSpnView::ResolveEons`](../../card/records/sim_eons_spn_view.cpp)

### `MigrationP26T04.ResolutionSemantics`

[测试源码](../cases/target/migration/p2_6_t04_test.cpp#L93) · [`SimEonsSpnView::SpnCondition`](../../card/records/sim_eons_spn_view.cpp) · component_integration · sim_test_target_host

- 业务与输入　EONS 解析与条件语义 / EONS Resolution and Condition Semantics。OPL/PNN 缓存与 SPN 显示字节按行受控
- 生产路径　SimEonsSpnView::SpnCondition → SimEonsSpnView::ResolveEons
- 替身　无（纯决策视图）
- 断言　全范围记录匹配任意 LAC；空 OPL 列表回退首条 PNN（LD-22）；PLMN 不匹配空；SPN 条件表四象限
- 边界　5G OPL 列表切换与 ext 规则为源码确认边界
- 断点　[`SimEonsSpnView::SpnCondition`](../../card/records/sim_eons_spn_view.cpp)

### `MigrationP27T01.PreservesCharacterizedBehavior`

[测试源码](../cases/target/migration/p2_7_t01_test.cpp#L54) · [`SimSeamAuditView::Judge`](../../card/runtime/sim_seam_audit_view.cpp) · component_integration · sim_test_target_host

- 业务与输入　废弃接缝消费者对照 / Deprecated Seam Consumer Audit。冻结的 24 接缝消费者清单
- 生产路径　SimSeamAuditView::Judge → SimSeamAuditView::Inventory
- 替身　无（纯数据视图）
- 断言　行为追踪 rows == Legacy 冻结 24 行（每接缝消费者计数与 stays 判定一致）
- 边界　GN 产物登记与运行时可达性为审计前置（card/runtime 14 处登记）；接缝实际移除归架构决策
- 断点　[`SimSeamAuditView::Judge`](../../card/runtime/sim_seam_audit_view.cpp)

### `MigrationP27T01.RemovalPrecondition`

[测试源码](../cases/target/migration/p2_7_t01_test.cpp#L83) · [`SimSeamAuditView::Judge`](../../card/runtime/sim_seam_audit_view.cpp) · component_integration · sim_test_target_host

- 业务与输入　移除前置条件 / Removal Precondition。冻结的 24 接缝消费者清单
- 生产路径　SimSeamAuditView::Judge → SimSeamAuditView::Inventory
- 替身　无（纯数据视图）
- 断言　清单 24 项；有消费者→stays；零消费者且 Target 已承接→removable；零消费者但 Target 未承接→stays；审计树上无接缝可删
- 边界　实际删除与端口重分配归架构决策
- 断点　[`SimSeamAuditView::Judge`](../../card/runtime/sim_seam_audit_view.cpp)

### `MigrationP31T01.ActivationEffects`

[测试源码](../cases/target/migration/p3_1_t01_test.cpp#L331) · [`SimActivateUseCase::StartOrdinaryActivation`](../../account/activation/ordinary_activation.cpp) · component_integration · sim_test_target_host

- 业务与输入　账户激活 / 普通与强制路径逐步对照。已绑定活动账户，起始无 Historical
- 生产路径　SimActivateUseCase::StartOrdinaryActivation ⇢ SimActivateUseCase::AcceptDeviceResult
- 替身　RecordingActivationPorts 记录冲突、发令、钩子和返回，FakeActivationStore 记录 Provider 补丁
- 断言　真实设备端口参数、缓存、进度、写库与返回五行相同
- 边界　Account Host 端口，未接真实设备、Provider 或厂商库
- 断点　[`SimActivateUseCase::StartOrdinaryActivation`](../../account/activation/ordinary_activation.cpp) → [`SimActivateUseCase::AcceptDeviceResult`](../../account/activation/ordinary_activation.cpp)

### `MigrationP31T01.ConcurrentEndEchoes`

[测试源码](../cases/target/migration/p3_1_t01_test.cpp#L1363) · [`SimActivateUseCase::AcceptDeviceResult`](../../account/activation/ordinary_activation.cpp) · component_integration · sim_test_target_host

- 业务与输入　账户激活 / 不同线程无进展回执。每次读取未结束快照后由其他线程提交原回执，注入最多八次
- 生产路径　SimActivateUseCase::AcceptDeviceResult ⇢ SimActivateUseCase::Finish
- 替身　RecordingActivationPorts 在结束取样后送达回执，FakeActivationStore 记录 Provider 补丁
- 断言　重复不引起无限取样，确证结束前保持隔离，结束后仅释放一次，不重放业务效果
- 边界　Account Host 端口，未接真实设备、Provider 或厂商库
- 断点　[`SimActivateUseCase::AcceptDeviceResult`](../../account/activation/ordinary_activation.cpp) → [`SimActivateUseCase::Finish`](../../account/activation/ordinary_activation.cpp)

### `MigrationP31T01.DuplicateDelivery`

[测试源码](../cases/target/migration/p3_1_t01_test.cpp#L676) · [`SimActivateUseCase::StartOrdinaryActivation`](../../account/activation/ordinary_activation.cpp) · component_integration · sim_test_target_host

- 业务与输入　账户激活 / 并发回执与后继请求。两个线程提交相同设备成功，随后新请求收到前一回执
- 生产路径　SimActivateUseCase::StartOrdinaryActivation ⇢ SimActivateUseCase::AcceptDeviceResult
- 替身　RecordingActivationPorts 记录冲突、发令、钩子和返回，FakeActivationStore 记录 Provider 补丁
- 断言　只首个回执写入和通知，旧代不清后继进度，库返回零且确证成功时按成功处理
- 边界　Account Host 端口，未接真实设备、Provider 或厂商库
- 断点　[`SimActivateUseCase::StartOrdinaryActivation`](../../account/activation/ordinary_activation.cpp) → [`SimActivateUseCase::AcceptDeviceResult`](../../account/activation/ordinary_activation.cpp)

### `MigrationP31T01.EndDuringSecondSettlement`

[测试源码](../cases/target/migration/p3_1_t01_test.cpp#L1126) · [`SimActivateUseCase::AcceptDeviceResult`](../../account/activation/ordinary_activation.cpp) · component_integration · sim_test_target_host

- 业务与输入　账户激活 / 第二轮结算期间到达结束回执。首次效果未知，首轮取样后收到确定效果，第二轮取样后另一个线程送达结束信号
- 生产路径　SimActivateUseCase::AcceptDeviceResult ⇢ SimActivateUseCase::Finish
- 替身　RecordingActivationPorts 记录冲突、发令、钩子和返回，FakeActivationStore 记录 Provider 补丁
- 断言　不依赖第三次外部回执即可释放一次并排空，调用方仍收到原失败，缓存和库不补写
- 边界　Account Host 端口，未接真实设备、Provider 或厂商库
- 断点　[`SimActivateUseCase::AcceptDeviceResult`](../../account/activation/ordinary_activation.cpp) → [`SimActivateUseCase::Finish`](../../account/activation/ordinary_activation.cpp)

### `MigrationP31T01.EndWithUnchangedEffect`

[测试源码](../cases/target/migration/p3_1_t01_test.cpp#L1263) · [`SimActivateUseCase::AcceptDeviceResult`](../../account/activation/ordinary_activation.cpp) · component_integration · sim_test_target_host

- 业务与输入　账户激活 / 相同设备效果下的结束信号。相同效果的回执连续内联重入，第二或第三次取样后另一个线程确认原设备结束
- 生产路径　SimActivateUseCase::AcceptDeviceResult ⇢ SimActivateUseCase::Finish
- 替身　RecordingActivationPorts 在结束快照取样后重入，FakeActivationStore 记录 Provider 补丁
- 断言　即使正在复核同效果回执也能捕获并发结束信号，原成功通知、写入和租约释放均只有一次
- 边界　Account Host 端口，未接真实设备、Provider 或厂商库
- 断点　[`SimActivateUseCase::AcceptDeviceResult`](../../account/activation/ordinary_activation.cpp) → [`SimActivateUseCase::Finish`](../../account/activation/ordinary_activation.cpp)

### `MigrationP31T01.FinalInlineEnd`

[测试源码](../cases/target/migration/p3_1_t01_test.cpp#L1312) · [`SimActivateUseCase::AcceptDeviceResult`](../../account/activation/ordinary_activation.cpp) · component_integration · sim_test_target_host

- 业务与输入　账户激活 / 第三次取样后的同线程结束。已确认应用，前两次取样重入，第三次复制未结束快照后原线程报告真实结束
- 生产路径　SimActivateUseCase::AcceptDeviceResult ⇢ SimActivateUseCase::Finish
- 替身　RecordingActivationPorts 在结束取样后送达回执，FakeActivationStore 记录 Provider 补丁
- 断言　无需第四次外来回执即可排空，原成功写入、通知和租约释放均只有一次
- 边界　Account Host 端口，未接真实设备、Provider 或厂商库
- 断点　[`SimActivateUseCase::AcceptDeviceResult`](../../account/activation/ordinary_activation.cpp) → [`SimActivateUseCase::Finish`](../../account/activation/ordinary_activation.cpp)

### `MigrationP31T01.ForeignLease`

[测试源码](../cases/target/migration/p3_1_t01_test.cpp#L1097) · [`SimActivateUseCase::StartOrdinaryActivation`](../../account/activation/ordinary_activation.cpp) · component_integration · sim_test_target_host

- 业务与输入　账户激活 / 其他步骤的租约。Assignment 回传另一尝试的所有权
- 生产路径　SimActivateUseCase::StartOrdinaryActivation ⇢ SimActivateUseCase::Dispatch
- 替身　RecordingActivationPorts 记录冲突、发令、钩子和返回，FakeActivationStore 记录 Provider 补丁
- 断言　不可使用、释放或转交其他步骤的租约，原请求正常拒绝
- 边界　Account Host 端口，未接真实设备、Provider 或厂商库
- 断点　[`SimActivateUseCase::StartOrdinaryActivation`](../../account/activation/ordinary_activation.cpp) → [`SimActivateUseCase::Dispatch`](../../account/activation/ordinary_activation.cpp)

### `MigrationP31T01.IneligibleCommands`

[测试源码](../cases/target/migration/p3_1_t01_test.cpp#L856) · [`SimActivateUseCase::StartOrdinaryActivation`](../../account/activation/ordinary_activation.cpp) · component_integration · sim_test_target_host

- 业务与输入　账户激活 / 非法槽、卫星和发送前拒绝。目录含稀疏合法槽，设备拒绝未发送的合法原请求
- 生产路径　SimActivateUseCase::StartOrdinaryActivation ⇢ SimActivateUseCase::AcceptDeviceResult
- 替身　RecordingActivationPorts 记录冲突、发令、钩子和返回，FakeActivationStore 记录 Provider 补丁
- 断言　普通非法槽均报空指针且仅公共预写偏好，内部 force 报无卡，未发送保留原返回，无额外写入和通知
- 边界　Account Host 端口，未接真实设备、Provider 或厂商库
- 断点　[`SimActivateUseCase::StartOrdinaryActivation`](../../account/activation/ordinary_activation.cpp) → [`SimActivateUseCase::AcceptDeviceResult`](../../account/activation/ordinary_activation.cpp)

### `MigrationP31T01.InlineFailureAndDrain`

[测试源码](../cases/target/migration/p3_1_t01_test.cpp#L722) · [`SimActivateUseCase::AcceptDeviceResult`](../../account/activation/ordinary_activation.cpp) · component_integration · sim_test_target_host

- 业务与输入　账户激活 / 内联回执及停机。设备已应用但原调用报错且步骤尚未结束
- 生产路径　SimActivateUseCase::AcceptDeviceResult ⇢ SimActivateUseCase::StopAndDrain
- 替身　RecordingActivationPorts 记录冲突、发令、钩子和返回，FakeActivationStore 记录 Provider 补丁
- 断言　保留原错且不写入，发令栈退出和真实结束前不可排空
- 边界　Account Host 端口，未接真实设备、Provider 或厂商库
- 断点　[`SimActivateUseCase::AcceptDeviceResult`](../../account/activation/ordinary_activation.cpp) → [`SimActivateUseCase::StopAndDrain`](../../account/activation/ordinary_activation.cpp)

### `MigrationP31T01.LateAndForeignResults`

[测试源码](../cases/target/migration/p3_1_t01_test.cpp#L494) · [`SimActivateUseCase::AcceptDeviceResult`](../../account/activation/ordinary_activation.cpp) · component_integration · sim_test_target_host

- 业务与输入　账户激活 / 晚回与原票核对。设备超时，原会话未结束
- 生产路径　SimActivateUseCase::AcceptDeviceResult ⇢ SimActivateUseCase::StopAndDrain
- 替身　RecordingActivationPorts 记录冲突、发令、钩子和返回，FakeActivationStore 记录 Provider 补丁
- 断言　拒绝伪回执和重入，晚回只结算原租约
- 边界　Account Host 端口，未接真实设备、Provider 或厂商库
- 断点　[`SimActivateUseCase::AcceptDeviceResult`](../../account/activation/ordinary_activation.cpp) → [`SimActivateUseCase::StopAndDrain`](../../account/activation/ordinary_activation.cpp)

### `MigrationP31T01.MalformedOwnedLease`

[测试源码](../cases/target/migration/p3_1_t01_test.cpp#L1013) · [`SimActivateUseCase::StartOrdinaryActivation`](../../account/activation/ordinary_activation.cpp) · component_integration · sim_test_target_host

- 业务与输入　账户激活 / 本步骤收到异常租约。Assignment 返回原步骤对应的错误域、零令牌或错误会话
- 生产路径　SimActivateUseCase::StartOrdinaryActivation ⇢ SimActivateUseCase::SettleConflict
- 替身　RecordingActivationPorts 记录冲突、发令、钩子和返回，FakeActivationStore 记录 Provider 补丁
- 断言　原租约按确知未发结算一次，禁止发令和写库
- 边界　Account Host 端口，未接真实设备、Provider 或厂商库
- 断点　[`SimActivateUseCase::StartOrdinaryActivation`](../../account/activation/ordinary_activation.cpp) → [`SimActivateUseCase::SettleConflict`](../../account/activation/ordinary_activation.cpp)

### `MigrationP31T01.ManagerNotificationPlan`

[测试源码](../cases/target/migration/p3_1_t01_test.cpp#L944) · [`SimActivateUseCase::StartOrdinaryActivation`](../../account/activation/ordinary_activation.cpp) · component_integration · sim_test_target_host

- 业务与输入　账户激活 / CMI 和公共入口的成功通知。同一 Manager 计划分别从公共和内部入口发起，逐次开关通知
- 生产路径　SimActivateUseCase::StartOrdinaryActivation ⇢ SimActivateUseCase::Complete
- 替身　RecordingActivationPorts 记录冲突、发令、钩子和返回，FakeActivationStore 记录 Provider 补丁
- 断言　仅公共入口预写偏好，成功时依计划先通知账户再通知激活状态，原等待者只收到一次结果
- 边界　Account Host 端口，未接真实设备、Provider 或厂商库
- 断点　[`SimActivateUseCase::StartOrdinaryActivation`](../../account/activation/ordinary_activation.cpp) → [`SimActivateUseCase::Complete`](../../account/activation/ordinary_activation.cpp)

### `MigrationP31T01.MissingRadioDomain`

[测试源码](../cases/target/migration/p3_1_t01_test.cpp#L982) · [`SimActivateUseCase::StartOrdinaryActivation`](../../account/activation/ordinary_activation.cpp) · component_integration · sim_test_target_host

- 业务与输入　账户激活 / 缺少设备冲突域。目录存在目标槽和订阅但域缺失或为空
- 生产路径　SimActivateUseCase::StartOrdinaryActivation ⇢ SimActivateUseCase::Dispatch
- 替身　RecordingActivationPorts 记录冲突、发令、钩子和返回，FakeActivationStore 记录 Provider 补丁
- 断言　申请前拒绝，不取得租约，不发设备指令，不滞留进度
- 边界　Account Host 端口，未接真实设备、Provider 或厂商库
- 断点　[`SimActivateUseCase::StartOrdinaryActivation`](../../account/activation/ordinary_activation.cpp) → [`SimActivateUseCase::Dispatch`](../../account/activation/ordinary_activation.cpp)

### `MigrationP31T01.MissingStoreAfterProjection`

[测试源码](../cases/target/migration/p3_1_t01_test.cpp#L817) · [`SimActivateUseCase::AcceptDeviceResult`](../../account/activation/ordinary_activation.cpp) · component_integration · sim_test_target_host

- 业务与输入　账户激活 / 无数据库 Helper。原卡在位且设备成功，数据库 Helper 缺失
- 生产路径　SimActivateUseCase::AcceptDeviceResult ⇢ SimActivateUseCase::PersistActive
- 替身　RecordingActivationPorts 记录冲突、发令、钩子和返回，FakeActivationStore 记录 Provider 补丁
- 断言　首次投影和子状态保留，普通请求报空指针，force 无需数据库
- 边界　Account Host 端口，未接真实设备、Provider 或厂商库
- 断点　[`SimActivateUseCase::AcceptDeviceResult`](../../account/activation/ordinary_activation.cpp) → [`SimActivateUseCase::PersistActive`](../../account/activation/ordinary_activation.cpp)

### `MigrationP31T01.ProtectedHistoryDuringWrite`

[测试源码](../cases/target/migration/p3_1_t01_test.cpp#L637) · [`SimActivateUseCase::AcceptDeviceResult`](../../account/activation/ordinary_activation.cpp) · component_integration · sim_test_target_host

- 业务与输入　账户激活 / 库写入期间的重载保护。写库时收到无覆盖证据的空 Historical 重载
- 生产路径　SimActivateUseCase::AcceptDeviceResult ⇢ SimActivateUseCase::Project
- 替身　RecordingActivationPorts 记录冲突、发令、钩子和返回，FakeActivationStore 记录 Provider 补丁
- 断言　保护新改的历史行，不让无覆盖证据的空重载删除它，两轮顺序不变
- 边界　Account Host 端口，未接真实设备、Provider 或厂商库
- 断点　[`SimActivateUseCase::AcceptDeviceResult`](../../account/activation/ordinary_activation.cpp) → [`SimActivateUseCase::Project`](../../account/activation/ordinary_activation.cpp)

### `MigrationP31T01.ReentrantEndSampling`

[测试源码](../cases/target/migration/p3_1_t01_test.cpp#L1209) · [`SimActivateUseCase::AcceptDeviceResult`](../../account/activation/ordinary_activation.cpp) · component_integration · sim_test_target_host

- 业务与输入　账户激活 / 设备未结束时连续重入。每次取样均返回未结束并内联重复原回执，注入上限防止回归挂起
- 生产路径　SimActivateUseCase::AcceptDeviceResult ⇢ SimActivateUseCase::Finish
- 替身　RecordingActivationPorts 在结束快照取样后重入，FakeActivationStore 记录 Provider 补丁
- 断言　重复信号不会无限取样，未结束仍隔离，后续原票确证结束后只释放一次并排空
- 边界　Account Host 端口，未接真实设备、Provider 或厂商库
- 断点　[`SimActivateUseCase::AcceptDeviceResult`](../../account/activation/ordinary_activation.cpp) → [`SimActivateUseCase::Finish`](../../account/activation/ordinary_activation.cpp)

### `MigrationP31T01.RejectsConflict`

[测试源码](../cases/target/migration/p3_1_t01_test.cpp#L443) · [`SimActivateUseCase::StartOrdinaryActivation`](../../account/activation/ordinary_activation.cpp) · component_integration · sim_test_target_host

- 业务与输入　账户激活 / 主卡等待和独立冲突资格。先有主卡冲突，再注入超时、拒绝和真实 Assignment 服务
- 生产路径　SimActivateUseCase::StartOrdinaryActivation ⇢ SimActivateUseCase::Dispatch
- 替身　RecordingActivationPorts 记录冲突、发令、钩子和返回，FakeActivationStore 记录 Provider 补丁
- 断言　等待不能替代租约，拒绝时清进度且不发设备命令
- 边界　Account Host 端口，未接真实设备、Provider 或厂商库
- 断点　[`SimActivateUseCase::StartOrdinaryActivation`](../../account/activation/ordinary_activation.cpp) → [`SimActivateUseCase::Dispatch`](../../account/activation/ordinary_activation.cpp)

### `MigrationP31T01.ReplacementBeforeWrite`

[测试源码](../cases/target/migration/p3_1_t01_test.cpp#L594) · [`SimActivateUseCase::StartOrdinaryActivation`](../../account/activation/ordinary_activation.cpp) · component_integration · sim_test_target_host

- 业务与输入　账户激活 / 回执及钩子期间换卡。分别在发令后、钩子中换入同槽新代
- 生产路径　SimActivateUseCase::StartOrdinaryActivation ⇢ SimActivateUseCase::AcceptDeviceResult
- 替身　RecordingActivationPorts 记录冲突、发令、钩子和返回，FakeActivationStore 记录 Provider 补丁
- 断言　旧请求不触及新卡，清原进度，不写库、不复查和通知
- 边界　Account Host 端口，未接真实设备、Provider 或厂商库
- 断点　[`SimActivateUseCase::StartOrdinaryActivation`](../../account/activation/ordinary_activation.cpp) → [`SimActivateUseCase::AcceptDeviceResult`](../../account/activation/ordinary_activation.cpp)

### `MigrationP31T01.RetainsEndProof`

[测试源码](../cases/target/migration/p3_1_t01_test.cpp#L1173) · [`SimActivateUseCase::AcceptDeviceResult`](../../account/activation/ordinary_activation.cpp) · component_integration · sim_test_target_host

- 业务与输入　账户激活 / 已确认结束后释放失败。设备已结束，Assignment 首次不接收释放，后续不再提供结束快照
- 生产路径　SimActivateUseCase::AcceptDeviceResult ⇢ SimActivateUseCase::SettleConflict
- 替身　RecordingActivationPorts 记录冲突、发令、钩子和返回，FakeActivationStore 记录 Provider 补丁
- 断言　已确认的原步骤结束事实不回退，不重放写入或交付
- 边界　Account Host 端口，未接真实设备、Provider 或厂商库
- 断点　[`SimActivateUseCase::AcceptDeviceResult`](../../account/activation/ordinary_activation.cpp) → [`SimActivateUseCase::SettleConflict`](../../account/activation/ordinary_activation.cpp)

### `MigrationP31T01.RuntimeCapacityContract`

[测试源码](../cases/target/migration/p3_1_t01_test.cpp#L760) · [`SimActivateUseCase::StartForceActivation`](../../account/activation/ordinary_activation.cpp) · component_integration · sim_test_target_host

- 业务与输入　账户激活 / 运行时端口的容量责任。单份设备容量，force 命令超时后收到已应用证据
- 生产路径　SimActivateUseCase::StartForceActivation ⇢ SimActivateUseCase::AcceptDeviceResult
- 替身　RecordingActivationPorts 记录冲突、发令、钩子和返回，FakeActivationStore 记录 Provider 补丁
- 断言　发令前准入，效果未知占用不释放，晚回恢复后设备已占用但账户没有补写
- 边界　Account Host 端口，未接真实设备、Provider 或厂商库
- 断点　[`SimActivateUseCase::StartForceActivation`](../../account/activation/ordinary_activation.cpp) → [`SimActivateUseCase::AcceptDeviceResult`](../../account/activation/ordinary_activation.cpp)

### `MigrationP31T01.SecondPassStaleHistory`

[测试源码](../cases/target/migration/p3_1_t01_test.cpp#L905) · [`SimActivateUseCase::AcceptDeviceResult`](../../account/activation/ordinary_activation.cpp) · component_integration · sim_test_target_host

- 业务与输入　账户激活 / 第二轮历史行版本变化。在写库时，另一条已确认的更新改变同一历史行
- 生产路径　SimActivateUseCase::AcceptDeviceResult ⇢ SimActivateUseCase::Project
- 替身　RecordingActivationPorts 记录冲突、发令、钩子和返回，FakeActivationStore 记录 Provider 补丁
- 断言　不覆盖新历史值，保留 Provider 写入和第二次 Current 投影，停止复查和通知
- 边界　Account Host 端口，未接真实设备、Provider 或厂商库
- 断点　[`SimActivateUseCase::AcceptDeviceResult`](../../account/activation/ordinary_activation.cpp) → [`SimActivateUseCase::Project`](../../account/activation/ordinary_activation.cpp)

### `MigrationP31T01.SparseIdentityAndHooks`

[测试源码](../cases/target/migration/p3_1_t01_test.cpp#L383) · [`SimActivateUseCase::StartOrdinaryActivation`](../../account/activation/ordinary_activation.cpp) · component_integration · sim_test_target_host

- 业务与输入　账户激活 / 身份恢复、稀疏邻槽和钩子顺序。两个非连续槽，目标初始有卡未读，恢复后订阅从 101 起
- 生产路径　SimActivateUseCase::StartOrdinaryActivation ⇢ SimActivateUseCase::AcceptDeviceResult
- 替身　RecordingActivationPorts 记录冲突、发令、钩子和返回，FakeActivationStore 记录 Provider 补丁
- 断言　无卡和未读错误分流，恢复后只更新原订阅，force 无额外写入
- 边界　Account Host 端口，未接真实设备、Provider 或厂商库
- 断点　[`SimActivateUseCase::StartOrdinaryActivation`](../../account/activation/ordinary_activation.cpp) → [`SimActivateUseCase::AcceptDeviceResult`](../../account/activation/ordinary_activation.cpp)

### `MigrationP31T01.StoreEndAndReentry`

[测试源码](../cases/target/migration/p3_1_t01_test.cpp#L551) · [`SimActivateUseCase::AcceptDeviceResult`](../../account/activation/ordinary_activation.cpp) · component_integration · sim_test_target_host

- 业务与输入　账户激活 / 写库未结束及重入。写库过程中进度已清，Provider 未证明调用已结束
- 生产路径　SimActivateUseCase::AcceptDeviceResult ⇢ SimActivateUseCase::ConfirmStoreEnd
- 替身　RecordingActivationPorts 记录冲突、发令、钩子和返回，FakeActivationStore 记录 Provider 补丁
- 断言　同一订阅拒绝重入，原票单次写入，原订阅和原步骤均匹配才允许排空
- 边界　Account Host 端口，未接真实设备、Provider 或厂商库
- 断点　[`SimActivateUseCase::AcceptDeviceResult`](../../account/activation/ordinary_activation.cpp) → [`SimActivateUseCase::ConfirmStoreEnd`](../../account/activation/ordinary_activation.cpp)

### `MigrationP31T01.UnsettledNotSentLease`

[测试源码](../cases/target/migration/p3_1_t01_test.cpp#L1054) · [`SimActivateUseCase::StartOrdinaryActivation`](../../account/activation/ordinary_activation.cpp) · component_integration · sim_test_target_host

- 业务与输入　账户激活 / 未发租约释放被拒。原租约域不符且首次释放、转交均未获确认
- 生产路径　SimActivateUseCase::StartOrdinaryActivation ⇢ SimActivateUseCase::Finish
- 替身　RecordingActivationPorts 记录冲突、发令、钩子和返回，FakeActivationStore 记录 Provider 补丁
- 断言　保持隔离并拒绝排空，异票无效，原票补证只结算租约
- 边界　Account Host 端口，未接真实设备、Provider 或厂商库
- 断点　[`SimActivateUseCase::StartOrdinaryActivation`](../../account/activation/ordinary_activation.cpp) → [`SimActivateUseCase::Finish`](../../account/activation/ordinary_activation.cpp)

### `MigrationP31T02.CapacityDrain`

[测试源码](../cases/target/migration/p3_1_t02_test.cpp#L703) · [`SimActivateUseCase::StartForceActivation`](../../account/activation/ordinary_activation.cpp) · component_integration · sim_test_target_host

- 业务与输入　账户激活 / 设备容量与排空。单容量池收到未知效果，恢复后分别确认成功或未生效
- 生产路径　SimActivateUseCase::StartForceActivation ⇢ SimActivateUseCase::AcceptDeviceResult
- 替身　RecordingSatellitePorts 隔离设备、角色和 EXT，FakeSatelliteStore 记录 Provider 补丁
- 断言　未决期间保留容量，原会话确认后结算一次，旧凭据不释放新占用
- 边界　Account Host 组件，产品装配、真实设备与厂商动态库未验证
- 断点　[`SimActivateUseCase::StartForceActivation`](../../account/activation/ordinary_activation.cpp) → [`SimActivateUseCase::AcceptDeviceResult`](../../account/activation/ordinary_activation.cpp)

### `MigrationP31T02.DeviceRecovery`

[测试源码](../cases/target/migration/p3_1_t02_test.cpp#L626) · [`SimActivateUseCase::StartForceActivation`](../../account/activation/ordinary_activation.cpp) · component_integration · sim_test_target_host

- 业务与输入　账户激活 / 设备超时后切换卫星路径。同一订阅普通强制结果未知，稍后确认结束
- 生产路径　SimActivateUseCase::StartForceActivation ⇢ SimActivateUseCase::AcceptDeviceResult
- 替身　RecordingSatellitePorts 隔离设备、角色和 EXT，FakeSatelliteStore 记录 Provider 补丁
- 断言　阻止提前重试，晚回不重复钩子且不清后继进度，排空等待写入完成
- 边界　Account Host 组件，产品装配、真实设备与厂商动态库未验证
- 断点　[`SimActivateUseCase::StartForceActivation`](../../account/activation/ordinary_activation.cpp) → [`SimActivateUseCase::AcceptDeviceResult`](../../account/activation/ordinary_activation.cpp)

### `MigrationP31T02.MissingStore`

[测试源码](../cases/target/migration/p3_1_t02_test.cpp#L506) · [`SimActivateUseCase::StartSatelliteActivation`](../../account/activation/satellite_activation.cpp) · component_integration · sim_test_target_host

- 业务与输入　账户激活 / 空数据库端口。同一账户的普通卫星和强制卫星请求
- 生产路径　SimActivateUseCase::StartSatelliteActivation ⇢ SimActivateUseCase::ApplySatellite
- 替身　RecordingSatellitePorts 隔离设备、角色和 EXT，FakeSatelliteStore 记录 Provider 补丁
- 断言　拒绝普通写入，强制仍更新子状态，无缓存修改
- 边界　Account Host 组件，产品装配、真实设备与厂商动态库未验证
- 断点　[`SimActivateUseCase::StartSatelliteActivation`](../../account/activation/satellite_activation.cpp) → [`SimActivateUseCase::ApplySatellite`](../../account/activation/satellite_activation.cpp)

### `MigrationP31T02.OptionalPorts`

[测试源码](../cases/target/migration/p3_1_t02_test.cpp#L468) · [`SimActivateUseCase::StartSatelliteActivation`](../../account/activation/satellite_activation.cpp) · component_integration · sim_test_target_host

- 业务与输入　账户激活 / 可选端口缺失。两个 EXT 符号和普通激活通知均缺失
- 生产路径　SimActivateUseCase::StartSatelliteActivation ⇢ SimActivateUseCase::ApplySatellite
- 替身　RecordingSatellitePorts 隔离设备、角色和 EXT，FakeSatelliteStore 记录 Provider 补丁
- 断言　不改变结果，按各自通知计划交付一次
- 边界　Account Host 组件，产品装配、真实设备与厂商动态库未验证
- 断点　[`SimActivateUseCase::StartSatelliteActivation`](../../account/activation/satellite_activation.cpp) → [`SimActivateUseCase::ApplySatellite`](../../account/activation/satellite_activation.cpp)

### `MigrationP31T02.PreservesCharacterizedBehavior`

[测试源码](../cases/target/migration/p3_1_t02_test.cpp#L315) · [`SimActivateUseCase::StartSatelliteActivation`](../../account/activation/satellite_activation.cpp) · component_integration · sim_test_target_host

- 业务与输入　账户激活 / 卫星写入双端对照。活动账户起始缺少历史行
- 生产路径　SimActivateUseCase::StartSatelliteActivation ⇢ SimActivateUseCase::ApplySatellite
- 替身　RecordingSatellitePorts 隔离设备、角色和 EXT，FakeSatelliteStore 记录 Provider 补丁
- 断言　拒写与缺行保留各自已写效果，force 不写库，恢复后双视图更新，卫星零发令
- 边界　Account Host 组件，产品装配、真实设备与厂商动态库未验证
- 断点　[`SimActivateUseCase::StartSatelliteActivation`](../../account/activation/satellite_activation.cpp) → [`SimActivateUseCase::ApplySatellite`](../../account/activation/satellite_activation.cpp)

### `MigrationP31T02.ReplacementDuringWrite`

[测试源码](../cases/target/migration/p3_1_t02_test.cpp#L536) · [`SimActivateUseCase::StartSatelliteActivation`](../../account/activation/satellite_activation.cpp) · component_integration · sim_test_target_host

- 业务与输入　账户激活 / 卫星写入时换卡。Provider 回调中同槽换入新代
- 生产路径　SimActivateUseCase::StartSatelliteActivation ⇢ SimActivateUseCase::ApplySatellite
- 替身　RecordingSatellitePorts 隔离设备、角色和 EXT，FakeSatelliteStore 记录 Provider 补丁
- 断言　保留原订阅持久化结果，不投影至新卡，不通知
- 边界　Account Host 组件，产品装配、真实设备与厂商动态库未验证
- 断点　[`SimActivateUseCase::StartSatelliteActivation`](../../account/activation/satellite_activation.cpp) → [`SimActivateUseCase::ApplySatellite`](../../account/activation/satellite_activation.cpp)

### `MigrationP31T02.SparseRecovery`

[测试源码](../cases/target/migration/p3_1_t02_test.cpp#L366) · [`SimActivateUseCase::StartSatelliteActivation`](../../account/activation/satellite_activation.cpp) · component_integration · sim_test_target_host

- 业务与输入　账户激活 / 稀疏身份与邻槽。槽 17 在位但尚未读到订阅
- 生产路径　SimActivateUseCase::StartSatelliteActivation ⇢ SimActivateUseCase::ApplySatellite
- 替身　RecordingSatellitePorts 隔离设备、角色和 EXT，FakeSatelliteStore 记录 Provider 补丁
- 断言　非法槽、无卡与身份未读分别拒绝，身份恢复后只修改原订阅
- 边界　Account Host 组件，产品装配、真实设备与厂商动态库未验证
- 断点　[`SimActivateUseCase::StartSatelliteActivation`](../../account/activation/satellite_activation.cpp) → [`SimActivateUseCase::ApplySatellite`](../../account/activation/satellite_activation.cpp)

### `MigrationP31T02.UnfinishedWrite`

[测试源码](../cases/target/migration/p3_1_t02_test.cpp#L571) · [`SimActivateUseCase::StartSatelliteActivation`](../../account/activation/satellite_activation.cpp) · component_integration · sim_test_target_host

- 业务与输入　账户激活 / 未决写入隔离。写入重入后返回未结束，两个线程并发结清
- 生产路径　SimActivateUseCase::StartSatelliteActivation ⇢ SimActivateUseCase::ApplySatellite
- 替身　RecordingSatellitePorts 隔离设备、角色和 EXT，FakeSatelliteStore 记录 Provider 补丁
- 断言　拒绝重试和错误凭据，仅原步骤一次结清，无重复写入
- 边界　Account Host 组件，产品装配、真实设备与厂商动态库未验证
- 断点　[`SimActivateUseCase::StartSatelliteActivation`](../../account/activation/satellite_activation.cpp) → [`SimActivateUseCase::ApplySatellite`](../../account/activation/satellite_activation.cpp)

### `MigrationP31T02.VendorHooks`

[测试源码](../cases/target/migration/p3_1_t02_test.cpp#L420) · [`SimActivateUseCase::StartOrdinaryActivation`](../../account/activation/ordinary_activation.cpp) · component_integration · sim_test_target_host

- 业务与输入　账户激活 / 厂商符号与通知顺序。普通、强制与 Provider 拒写依次到达
- 生产路径　SimActivateUseCase::StartOrdinaryActivation ⇢ SimActivateUseCase::ApplyDeviceSuccess
- 替身　RecordingSatellitePorts 隔离设备、角色和 EXT，FakeSatelliteStore 记录 Provider 补丁
- 断言　普通两次子状态，强制一次，拒写无最终钩子，重复回执无重放
- 边界　Account Host 组件，产品装配、真实设备与厂商动态库未验证
- 断点　[`SimActivateUseCase::StartOrdinaryActivation`](../../account/activation/ordinary_activation.cpp) → [`SimActivateUseCase::ApplyDeviceSuccess`](../../account/activation/ordinary_activation.cpp)

### `MigrationP32T02.BorrowedTicketOutlivesPrimary`

[测试源码](../cases/target/migration/p3_2_t02_test.cpp#L189) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · component_integration · sim_test_target_host

- 业务与输入　主卡偏好 / 父请求结束后的原写责任。主卡已是目标，参数写入时收到父步骤提示，偏好效果未知
- 生产路径　SimAssignmentService::StartPrimarySwitch ⇢ SimAssignmentService::AcceptLocalProfilePreference ⇢ SimAssignmentService::ReconcileTrackedParameter
- 替身　FakeAssignmentParameterPort 记录原写，RecordingRadioExecutionPort 隔离设备
- 断言　主卡与 Data 通知内可读投影，父先结束仍不能旁路偏好
- 边界　Role Assignment Host，真实 Core、Profile 入口切换和冲突最终时点未验
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `MigrationP32T02.CallerOwnedPrimaryKeepsEntryWrite`

[测试源码](../cases/target/migration/p3_2_t02_test.cpp#L402) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · component_integration · sim_test_target_host

- 业务与输入　主卡偏好 / 同步主卡的独立前写。调用方已写偏好，同步主卡槽位写入尚未返回
- 生产路径　SimAssignmentService::StartPrimarySwitch ⇢ SimAssignmentService::AcceptLocalProfilePreference
- 替身　FakeAssignmentParameterPort 记录原写，RecordingRadioExecutionPort 隔离设备
- 断言　冲突提示先返回且未落盘，主卡只写自己的参数并完成一次
- 边界　Role Assignment Host，真实 Core、Profile 入口切换和冲突最终时点未验
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `MigrationP32T02.ConflictReturnsDuringStoreCall`

[测试源码](../cases/target/migration/p3_2_t02_test.cpp#L343) · [`SimAssignmentService::AcceptEntryPrimaryPreference`](../../role_assignment/assignment_service.cpp) · component_integration · sim_test_target_host

- 业务与输入　主卡偏好 / 参数回调与独立提示交错。原参数调用已登记但仍阻塞在受控端口
- 生产路径　SimAssignmentService::AcceptEntryPrimaryPreference ⇢ SimAssignmentService::AcceptLocalProfilePreference
- 替身　FakeAssignmentParameterPort 记录原写，RecordingRadioExecutionPort 隔离设备
- 断言　并发提示无需等待 Store，保留原步骤和值，原调用返回不触发补写
- 边界　Role Assignment Host，真实 Core、Profile 入口切换和冲突最终时点未验
- 断点　[`SimAssignmentService::AcceptEntryPrimaryPreference`](../../role_assignment/assignment_service.cpp)

### `MigrationP32T02.CoreAndProfilePreferenceOrder`

[测试源码](../cases/target/migration/p3_2_t02_test.cpp#L85) · [`SimAssignmentService::AcceptEntryPrimaryPreference`](../../role_assignment/assignment_service.cpp) · component_integration · sim_test_target_host

- 业务与输入　主卡偏好 / 前置偏好与 File 返回提示。Core 写成功，File 返回卡错误，其后两次参数写明确未生效
- 生产路径　SimAssignmentService::AcceptEntryPrimaryPreference ⇢ SimAssignmentService::AcceptLocalProfilePreference
- 替身　FakeAssignmentParameterPort 记录原写，RecordingRadioExecutionPort 隔离设备
- 断言　三个原节点均尝试写入同一键，提示不发布主卡
- 边界　Role Assignment Host，真实 Core、Profile 入口切换和冲突最终时点未验
- 断点　[`SimAssignmentService::AcceptEntryPrimaryPreference`](../../role_assignment/assignment_service.cpp)

### `MigrationP32T02.LateReceiptCannotSettleSuccessor`

[测试源码](../cases/target/migration/p3_2_t02_test.cpp#L289) · [`SimAssignmentService::AcceptEntryPrimaryPreference`](../../role_assignment/assignment_service.cpp) · component_integration · sim_test_target_host

- 业务与输入　主卡偏好 / 迟到回执与关闭。先后两个偏好写入均缺原效果证明
- 生产路径　SimAssignmentService::AcceptEntryPrimaryPreference ⇢ SimAssignmentService::ReconcileTrackedParameter
- 替身　FakeAssignmentParameterPort 记录原写，RecordingRadioExecutionPort 隔离设备
- 断言　异票、旧回执和重复回执均不结清后继，Stop 仍可对账
- 边界　Role Assignment Host，真实 Core、Profile 入口切换和冲突最终时点未验
- 断点　[`SimAssignmentService::AcceptEntryPrimaryPreference`](../../role_assignment/assignment_service.cpp)

### `MigrationP32T02.OnlyCurrentPrimaryStepBorrowsPreference`

[测试源码](../cases/target/migration/p3_2_t02_test.cpp#L132) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · component_integration · sim_test_target_host

- 业务与输入　主卡偏好 / 三阶段主卡切换中的父资格。主卡已发 CHECK，调用者持有前置写责任
- 生产路径　SimAssignmentService::StartPrimarySwitch ⇢ SimAssignmentService::AcceptLocalProfilePreference
- 替身　FakeAssignmentParameterPort 记录原写，RecordingRadioExecutionPort 隔离设备
- 断言　原步骤只写一次，同号异源、过期步骤及独立提示均保留
- 边界　Role Assignment Host，真实 Core、Profile 入口切换和冲突最终时点未验
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `MigrationP32T02.UnsettledPreferenceAllowsOtherRoles`

[测试源码](../cases/target/migration/p3_2_t02_test.cpp#L241) · [`SimAssignmentService::AcceptLocalProfilePreference`](../../role_assignment/assignment_service.cpp) · component_integration · sim_test_target_host

- 业务与输入　主卡偏好 / 偏好未结期间的独立角色。稀疏订阅已绑定，偏好效果未知，Provider 独立事务
- 生产路径　SimAssignmentService::AcceptLocalProfilePreference ⇢ SimAssignmentService::SetDefaultRole
- 替身　FakeAssignmentParameterPort 记录原写，RecordingRadioExecutionPort 隔离设备
- 断言　Voice、SMS 和 Data 仍可写且偏好票据不变
- 边界　Role Assignment Host，真实 Core、Profile 入口切换和冲突最终时点未验
- 断点　[`SimAssignmentService::AcceptLocalProfilePreference`](../../role_assignment/assignment_service.cpp)

### `MigrationP33T02.ConcurrentModeReads`

[测试源码](../cases/target/migration/p3_3_t02_test.cpp#L374) · [`SimDsdsModeState::SetDsdsMode`](../../role_assignment/primary/vendor_switch_policy.cpp) · production_function_unit · sim_test_target_host

- 业务与输入　DSDS 并发读写。同一实例跨线程设置，读取两种投影
- 生产路径　SimDsdsModeState::SetDsdsMode
- 替身　显式产品与账户观察输入
- 断言　读值仅来自该实例，单槽掩码不变，线程在销毁前退出
- 边界　Role Assignment 策略，不调用真实厂商库或切换设备
- 断点　[`SimDsdsModeState::SetDsdsMode`](../../role_assignment/primary/vendor_switch_policy.cpp)

### `MigrationP33T02.DeferredPrimaryCheck`

[测试源码](../cases/target/migration/p3_3_t02_test.cpp#L219) · [`PlanMappedPrimaryCheck`](../../role_assignment/primary/vendor_switch_policy.cpp) · production_function_unit · sim_test_target_host

- 业务与输入　换槽后自动选主复查。待选目标、卫星能力、映射状态和请求来源
- 生产路径　PlanMappedPrimaryCheck
- 替身　显式产品与账户观察输入
- 断言　复查延时独立于协议重试，手动请求不消费目标，负值回落普通选择
- 边界　Role Assignment 策略，不调用真实厂商库或切换设备
- 断点　[`PlanMappedPrimaryCheck`](../../role_assignment/primary/vendor_switch_policy.cpp)

### `MigrationP33T02.DsdsMode`

[测试源码](../cases/target/migration/p3_3_t02_test.cpp#L78) · [`SimDsdsModeState::ReadDsdsMode`](../../role_assignment/primary/vendor_switch_policy.cpp) · production_function_unit · sim_test_target_host

- 业务与输入　DSDS 内存存取和单槽读投影。独立的单槽与多槽 Manager 视图
- 生产路径　SimDsdsModeState::ReadDsdsMode
- 替身　显式产品与账户观察输入
- 断言　原样保存整数，单槽固定 V2，实例隔离
- 边界　Role Assignment 策略，不调用真实厂商库或切换设备
- 断点　[`SimDsdsModeState::ReadDsdsMode`](../../role_assignment/primary/vendor_switch_policy.cpp)

### `MigrationP33T02.PreservesCharacterizedBehavior`

[测试源码](../cases/target/migration/p3_3_t02_test.cpp#L109) · [`PlanVendorSwitch`](../../role_assignment/primary/vendor_switch_policy.cpp) · production_function_unit · sim_test_target_host

- 业务与输入　M0/M2 与双调制解调器换槽返回。无 Controller、无 EXT、缺卡和有卡
- 生产路径　PlanVendorSwitch
- 替身　显式产品与账户观察输入
- 断言　缺失 EXT 返回 -1 或延后成功，换槽不发布主卡或默认 Data
- 边界　Role Assignment 策略，不调用真实厂商库或切换设备
- 断点　[`PlanVendorSwitch`](../../role_assignment/primary/vendor_switch_policy.cpp)

### `MigrationP33T02.RecoveryOrder`

[测试源码](../cases/target/migration/p3_3_t02_test.cpp#L327) · [`PlanGuardedPrimarySwitch`](../../role_assignment/primary/vendor_switch_policy.cpp) · production_function_unit · sim_test_target_host

- 业务与输入　主卡切换写入、恢复与重试。同一目标选择免重启、三阶段和已主卡分支
- 生产路径　PlanGuardedPrimarySwitch → PlanPrimarySwitch
- 替身　显式产品与账户观察输入
- 断言　仅普通失败恢复和重试，成功后再联动默认 Data
- 边界　Role Assignment 策略，不调用真实厂商库或切换设备
- 断点　[`PlanGuardedPrimarySwitch`](../../role_assignment/primary/vendor_switch_policy.cpp)

### `MigrationP33T02.SparseMappedTarget`

[测试源码](../cases/target/migration/p3_3_t02_test.cpp#L264) · [`SelectMappedPrimaryTarget`](../../role_assignment/primary/vendor_switch_policy.cpp) · production_function_unit · sim_test_target_host

- 业务与输入　稀疏槽与原始映射身份复核。五端点、两协议成员和已核验映射
- 生产路径　SelectMappedPrimaryTarget
- 替身　显式产品与账户观察输入
- 断言　拒绝哨兵、失活、同卡重插、非成员、旧路由与重复成员
- 边界　Role Assignment 策略，不调用真实厂商库或切换设备
- 断点　[`SelectMappedPrimaryTarget`](../../role_assignment/primary/vendor_switch_policy.cpp)

### `MigrationP33T02.VsimGuards`

[测试源码](../cases/target/migration/p3_3_t02_test.cpp#L163) · [`PlanGuardedPrimarySwitch`](../../role_assignment/primary/vendor_switch_policy.cpp) · production_function_unit · sim_test_target_host

- 业务与输入　VSIM 处理态与禁用查询门禁。缺卡且产品支持免重启，切换请求来源和禁用观察
- 生产路径　PlanGuardedPrimarySwitch → PlanPrimarySwitch
- 替身　显式产品与账户观察输入
- 断言　特殊槽优先，免重启与普通门禁独立，拒绝时无设备动作
- 边界　Role Assignment 策略，不调用真实厂商库或切换设备
- 断点　[`PlanGuardedPrimarySwitch`](../../role_assignment/primary/vendor_switch_policy.cpp)

### `MigrationP34T01.EnforcesProtocolMemberCountAndFreezesNativeMembersAcrossPhases`

[测试源码](../cases/target/migration/p3_4_t01_test.cpp#L1021) · [`SimResourceRadioRuntime::SwitchPrimaryRadio`](../../device/resource/resource_radio_runtime.cpp) · component_integration · sim_test_target_host

- 业务与输入　P3.4-T01 稀疏五成员三阶段协议强制成员数匹配、全阶段冻结原生成员与路由、拒收异常成员与不完整整轮恢复。五个稀疏槽与非连续原生 ID 共享物理协议域，平台与 Owner 派发端口受控
- 生产路径　SimResourceRadioRuntime::SwitchPrimaryRadio → SimResourceRadioRuntime::ReadCloseReceipt → SimResourceRadioRuntime::AcceptDeviceResult → SimResourceRadioRuntime::EndLegacySenseSwitch → SimResourceRadioRuntime::RecoverProtocolRound
- 替身　FakeMemberRouteRadioPlatformPort → SimRadioPlatformPort；FakeInlineRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；RecordingRadioResultSink → SimRadioResultSink
- 断言　成员数不匹配、空成员、目标路由不一致、重复原生 ID/槽路由均拒发；五成员 CHECK/UPDATE/COMPLETE 中途篡改成员集、顺序、路由代次或能力均被拒；隔离后不完整或篡改路由的整轮恢复被拒，完整五成员恢复释放资源
- 边界　仅覆盖 Host 稀疏多成员协议冻结与整轮恢复不变量；真实多 Modem RIL 路由归 P7.3
- 断点　[`SimResourceRadioRuntime::SwitchPrimaryRadio`](../../device/resource/resource_radio_runtime.cpp) → [`SimResourceRadioRuntime::RecoverProtocolRound`](../../device/resource/resource_radio_runtime.cpp)

### `MigrationP34T01.FailedCheckCompletesWithFrozenCapabilities`

[测试源码](../cases/target/migration/p3_4_t01_test.cpp#L895) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　P3.4-T01 CHECK 失败时按原始能力完成全部成员的失败收尾。五个配置端点、两个稀疏订阅、三个原生成员共享物理域，CHECK 后平台观察变化
- 生产路径　SimAssignmentService::StartPrimarySwitch → SimAssignmentService::BuildProtocolRequests → SimResourceRadioRuntime::SwitchPrimaryRadio ⇢ SimResourceRadioRuntime::AcceptDeviceResult → SimAssignmentService::AcceptRadioStep
- 替身　StubRejectingAccountStore → SimAccountStore；FakeMemberRouteRadioPlatformPort → SimRadioPlatformPort；FakeInlineRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingLegacyIntCompletionPort → SimLegacyIntCompletionPort
- 断言　部分回执不提前推进，CHECK 收齐后跳过 UPDATE，三成员收到旧能力和失败状态，恢复原主槽及 ICCID
- 边界　Host 观察交接载荷、回执与参数，真实路由和 Modem 状态由产品回读验证
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) → [`SimAssignmentService::BuildProtocolRequests`](../../role_assignment/assignment_service.cpp) → [`SimResourceRadioRuntime::AcceptDeviceResult`](../../device/resource/resource_radio_runtime.cpp)

### `MigrationP34T01.LateActivationAndCommandRepliesDoNotPolluteNextOperation`

[测试源码](../cases/target/migration/p3_4_t01_test.cpp#L1299) · [`SimActivationCapacityAdmission::Admit`](../../device/resource/activation_capacity_admission.cpp) · component_integration · sim_test_target_host

- 业务与输入　P3.4-T01 LD-20 晚到激活与无线命令应答只结清原请求，绝不唤醒、释放或污染下一次激活与后继命令（含多线程竞态验证）。五端点（2pSIM+3eSIM）稀疏槽位容量准入、SimActivationProgress 与 SimResourceRadioRuntime 初始化完成
- 生产路径　SimActivationCapacityAdmission::Admit → SimResourceBarrier::SettleCapacity → SimActivationProgress::Accept → SimResourceRadioRuntime::SwitchPrimaryRadio → SimResourceRadioRuntime::AcceptDeviceResult
- 替身　FakeMemberRouteRadioPlatformPort → SimRadioPlatformPort；FakeInlineRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；RecordingRadioResultSink → SimRadioResultSink
- 断言　激活 1 超时后其晚到回执无法结清激活 2 的容量租约与进度，也无法污染后续激活 3；命令 1 晚到或错 serial 回包并发注入时绝不污染命令 2 且最终完全排空
- 边界　仅覆盖 Host 侧 Device 容量准入、进度与 Radio 运行时晚回隔离及 TSan 竞态；真实 RIL SetActiveSim 通道归 P7.3
- 断点　[`SimActivationCapacityAdmission::Admit`](../../device/resource/activation_capacity_admission.cpp) → [`SimResourceBarrier::SettleCapacity`](../../device/resource/resource_barrier.cpp) → [`SimResourceRadioRuntime::AcceptDeviceResult`](../../device/resource/resource_radio_runtime.cpp)

### `MigrationP34T01.PerMemberRecordsRequestRouteSessionAndIsolatesCrossMemberReplies`

[测试源码](../cases/target/migration/p3_4_t01_test.cpp#L1192) · [`SimResourceRadioRuntime::AcceptDeviceResult`](../../device/resource/resource_radio_runtime.cpp) · component_integration · sim_test_target_host

- 业务与输入　P3.4-T01 逐成员传输记录独立关联 token/serial/binding/route/session，拒收跨成员路由、错序号、错绑定与错阶段回包。三成员稀疏协议轮次已提交 CHECK，每个成员持有不同 BindingRef 与 transport serial
- 生产路径　SimResourceRadioRuntime::AcceptDeviceResult → SimResourceRadioRuntime::ReadTransportSerial → SimResourceRadioRuntime::SwitchPrimaryRadio → SimResourceRadioRuntime::AcknowledgeCompletedProtocolRound
- 替身　FakeMemberRouteRadioPlatformPort → SimRadioPlatformPort；FakeInlineRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；RecordingRadioResultSink → SimRadioResultSink
- 断言　ReadTransportSerial 按成员返回对应序号并在收口后清理；跨成员槽路由、错 serial、错 binding、错 session、错 phase 及非法 NOTIFY 回包全部被拒并递增 RejectedStaleResults
- 边界　仅覆盖 Host 逐成员回包关联与隔离；真实 RIL serial 映射归 P7.3
- 断点　[`SimResourceRadioRuntime::AcceptDeviceResult`](../../device/resource/resource_radio_runtime.cpp) → [`SimResourceRadioRuntime::ReadTransportSerial`](../../device/resource/resource_radio_runtime.cpp)

### `MigrationP34T01.PreservesCharacterizedBehavior`

[测试源码](../cases/target/migration/p3_4_t01_test.cpp#L813) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　P3.4-T01 通过 Assignment 和 Device 运行双槽三阶段协议，与 Legacy 对照成员、会话及映射交换。两个已绑定账户，所有协议成员共享同一物理域，平台与设备回执受控
- 生产路径　SimAssignmentService::StartPrimarySwitch → SimAssignmentService::BuildProtocolRequests → SimResourceRadioRuntime::SwitchPrimaryRadio ⇢ SimResourceRadioRuntime::AcceptDeviceResult → SimAssignmentService::AcceptRadioStep
- 替身　StubRejectingAccountStore → SimAccountStore；FakeMemberRouteRadioPlatformPort → SimRadioPlatformPort；FakeInlineRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingLegacyIntCompletionPort → SimLegacyIntCompletionPort
- 断言　各阶段由收到全员回执的生产链路推进，成功 COMPLETE 命令的两个载荷交换原生 Modem 能力，迟到重复回执不触发新命令或完成
- 边界　Target Host 从生产 COMPLETE 载荷可观察到交换意图；Legacy 从控制器读映射，真实硬件映射回读仍需产品联验
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) → [`SimAssignmentService::BuildProtocolRequests`](../../role_assignment/assignment_service.cpp) → [`SimResourceRadioRuntime::AcceptDeviceResult`](../../device/resource/resource_radio_runtime.cpp)

### `MigrationP34T01.RejectsContradictoryRoutesAndDeduplicatesIdenticalMembers`

[测试源码](../cases/target/migration/p3_4_t01_test.cpp#L938) · [`SimResourceRadioRuntime::ReadPrimaryRadioObservation`](../../device/resource/resource_radio_runtime.cpp) · component_integration · sim_test_target_host

- 业务与输入　P3.4-T01 ReadPrimaryRadioObservation 拒绝矛盾原生成员/路由、零代次、负槽号及缺失目标成员，并支持稀疏五端点与完全重复成员去重。受控平台观察注入各类合法与矛盾路由快照
- 生产路径　SimResourceRadioRuntime::ReadPrimaryRadioObservation
- 替身　FakeMemberRouteRadioPlatformPort → SimRadioPlatformPort；FakeInlineRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；RecordingRadioResultSink → SimRadioResultSink
- 断言　零 routeRevision、负槽号、两原生 ID 共用槽路由、同原生 ID 路由/代次/能力冲突及缺失目标成员均清除 simRouting_；完全重复条目去重；稀疏五端点原样保留
- 边界　仅覆盖 Host 观察校验与去重边界；真实 RIL/HDI 路由提供者归 P7.3
- 断点　[`SimResourceRadioRuntime::ReadPrimaryRadioObservation`](../../device/resource/resource_radio_runtime.cpp)

### `MigrationP34T01.SparseNativeMembersKeepOriginalRoutesThroughComplete`

[测试源码](../cases/target/migration/p3_4_t01_test.cpp#L873) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　P3.4-T01 后续观察变化时按 CHECK 冻结的原生成员完成协议切换。五个配置端点、两个稀疏订阅、三个原生成员共享物理域，CHECK 后平台观察变化
- 生产路径　SimAssignmentService::StartPrimarySwitch → SimAssignmentService::BuildProtocolRequests → SimResourceRadioRuntime::SwitchPrimaryRadio ⇢ SimResourceRadioRuntime::AcceptDeviceResult → SimAssignmentService::AcceptRadioStep
- 替身　StubRejectingAccountStore → SimAccountStore；FakeMemberRouteRadioPlatformPort → SimRadioPlatformPort；FakeInlineRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingLegacyIntCompletionPort → SimLegacyIntCompletionPort
- 断言　各阶段按原请求、路由版本和会话向三成员各发一次，仅主与目标交换能力，逆序回包全部到齐才推进
- 边界　Host 观察交接载荷、回执与参数，真实路由和 Modem 状态由产品回读验证
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) → [`SimAssignmentService::BuildProtocolRequests`](../../role_assignment/assignment_service.cpp) → [`SimResourceRadioRuntime::AcceptDeviceResult`](../../device/resource/resource_radio_runtime.cpp)

### `MigrationP34T01.UpdateErrorAckStillWaitsForEveryFrozenNotification`

[测试源码](../cases/target/migration/p3_4_t01_test.cpp#L917) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　P3.4-T01 UPDATE 失败应答与成员通知分别处理。五个配置端点、两个稀疏订阅、三个原生成员共享物理域，CHECK 后平台观察变化
- 生产路径　SimAssignmentService::StartPrimarySwitch → SimAssignmentService::BuildProtocolRequests → SimResourceRadioRuntime::SwitchPrimaryRadio ⇢ SimResourceRadioRuntime::AcceptDeviceResult → SimAssignmentService::AcceptRadioStep
- 替身　StubRejectingAccountStore → SimAccountStore；FakeMemberRouteRadioPlatformPort → SimRadioPlatformPort；FakeInlineRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingLegacyIntCompletionPort → SimLegacyIntCompletionPort
- 断言　错误应答及重复包不能代替该成员的 NOTIFY，通知收齐后用全员原始能力收尾并恢复参数
- 边界　Host 观察交接载荷、回执与参数，真实路由和 Modem 状态由产品回读验证
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) → [`SimAssignmentService::BuildProtocolRequests`](../../role_assignment/assignment_service.cpp) → [`SimResourceRadioRuntime::AcceptDeviceResult`](../../device/resource/resource_radio_runtime.cpp)

### `MigrationP41T01.GuardSemantics`

[测试源码](../cases/target/migration/p4_1_t01_test.cpp#L94) · [`SimPhonebookGuardView::QueryFileId`](../../card/phonebook/sim_phonebook_guard_view.cpp) · component_integration · sim_test_target_host

- 业务与输入　守卫顺序与映射语义 / Guard Order and Mapping Semantics。卡在位、电话簿类型与 PIN2 按行受控
- 生产路径　SimPhonebookGuardView::QueryFileId → SimPhonebookGuardView::CheckUpdateParam
- 替身　无（纯决策视图）
- 断言　守卫顺序 cache→card→type；UICC ADN→PBR，非 UICC ADN→ADN，FDN→FDN；仅 FDN 需 PIN2
- 边界　SDN 文件映射与记录号边界为源码确认边界
- 断点　[`SimPhonebookGuardView::QueryFileId`](../../card/phonebook/sim_phonebook_guard_view.cpp)

### `MigrationP41T01.PreservesCharacterizedBehavior`

[测试源码](../cases/target/migration/p4_1_t01_test.cpp#L52) · [`SimPhonebookGuardView::CheckQuery`](../../card/phonebook/sim_phonebook_guard_view.cpp) · component_integration · sim_test_target_host

- 业务与输入　电话簿守卫对照 / Phone Book Guard。卡在位、电话簿类型与 PIN2 按行受控
- 生产路径　SimPhonebookGuardView::CheckQuery → SimPhonebookGuardView::QueryFileId → SimPhonebookGuardView::CheckUpdateParam
- 替身　无（纯决策视图）
- 断言　行为追踪 rows == Legacy 冻结四行（无卡/无效类型拒绝、UICC ADN 读 PBR、FDN 无 PIN2 拒绝）
- 边界　记录号边界（index 越界/空位）为源码确认边界（Legacy 缓存不可装配填充）；写后 PBR 缓存过期归 LD-21
- 断点　[`SimPhonebookGuardView::CheckQuery`](../../card/phonebook/sim_phonebook_guard_view.cpp)

### `MigrationP41T02.PreservesCharacterizedBehavior`

[测试源码](../cases/target/migration/p4_1_t02_test.cpp#L59) · [`SimPbrStageView::FirstStage`](../../card/phonebook/sim_pbr_stage_view.cpp) · component_integration · sim_test_target_host

- 业务与输入　PBR 多阶段对照 / PBR Multi-File Stages。PBR 记录按行受控
- 生产路径　SimPbrStageView::FirstStage → SimPbrStageView::ParseRecord → SimPbrStageView::NextStage
- 替身　无（纯决策视图）
- 断言　行为追踪 rows == Legacy 冻结五行（空/全 FF/缺 EXT1 不读；完整 TYPE1 读 ADN；含 ANR 由 ADN 结果驱动 ANR 读）
- 边界　线性文件读取与 ANR 合并内容为源码确认边界（桩中线性回包不可达）；写后 PBR 缓存过期归架构裁决
- 断点　[`SimPbrStageView::FirstStage`](../../card/phonebook/sim_pbr_stage_view.cpp)

### `MigrationP41T02.StageSemantics`

[测试源码](../cases/target/migration/p4_1_t02_test.cpp#L98) · [`SimPbrStageView::ParseRecord`](../../card/phonebook/sim_pbr_stage_view.cpp) · component_integration · sim_test_target_host

- 业务与输入　PBR 解码与阶段语义 / PBR Decoding and Stage Semantics。PBR 记录按行受控
- 生产路径　SimPbrStageView::ParseRecord → SimPbrStageView::NextStage
- 替身　无（纯决策视图）
- 断言　TLV 解码 ADN/EXT1/ANR/IAP 与 SFI；缺 ADN 或 EXT1 跳过；ADN 未完成不进 ANR；TYPE2 ANR 标记
- 边界　非法 TLV 与超长记录为源码确认边界
- 断点　[`SimPbrStageView::ParseRecord`](../../card/phonebook/sim_pbr_stage_view.cpp)

### `MigrationP42T01.AccessSemantics`

[测试源码](../cases/target/migration/p4_2_t01_test.cpp#L89) · [`SimSmsAccessView::Write`](../../card/sms_storage/sim_sms_access_view.cpp) · component_integration · sim_test_target_host

- 业务与输入　访问决策语义 / Access Decision Semantics。控制器与文件控制器状态按行受控
- 生产路径　SimSmsAccessView::Write → SimSmsAccessView::Read
- 替身　无（纯决策视图）
- 断言　无控制器写 LOCAL_PTR_NULL 且不选 EF；有控制器写委托；无控制器或无文件控制器读空且不选 EF；有控制器读选 EF_SMS 并返回卡记录数
- 边界　委托写的实际结果与容量计数为源码确认边界
- 断点　[`SimSmsAccessView::Write`](../../card/sms_storage/sim_sms_access_view.cpp)

### `MigrationP42T01.PreservesCharacterizedBehavior`

[测试源码](../cases/target/migration/p4_2_t01_test.cpp#L54) · [`SimSmsAccessView::Read`](../../card/sms_storage/sim_sms_access_view.cpp) · component_integration · sim_test_target_host

- 业务与输入　短信存储访问对照 / SMS Storage Access。控制器与文件控制器状态按行受控
- 生产路径　SimSmsAccessView::Read → SimSmsAccessView::Write
- 替身　无（纯决策视图）
- 断言　行为追踪 rows == Legacy 冻结五行（无控制器写 LOCAL_PTR_NULL、读空列表；有控制器读 EF_SMS 一次）
- 边界　卡型、记录内容解析与容量计数为源码确认边界（桩中线性读不可达）；应答标志共用归架构裁决
- 断点　[`SimSmsAccessView::Read`](../../card/sms_storage/sim_sms_access_view.cpp)

### `MigrationP42T02.PreservesCharacterizedBehavior`

[测试源码](../cases/target/migration/p4_2_t02_test.cpp#L52) · [`SimSmsWriteView::Write`](../../card/sms_storage/sim_sms_write_view.cpp) · component_integration · sim_test_target_host

- 业务与输入　短信记录写入对照 / SMS Record Write。卡应答与记录索引按行受控
- 生产路径　SimSmsWriteView::Write
- 替身　无（纯决策视图）
- 断言　行为追踪 rows == Legacy 冻结五行（成败分支、索引原样下发含越界 99）
- 边界　满卡由卡应答裁决（Controller 无容量概念）；CDMA 分支与读回内容为源码确认边界
- 断点　[`SimSmsWriteView::Write`](../../card/sms_storage/sim_sms_write_view.cpp)

### `MigrationP42T02.WriteSemantics`

[测试源码](../cases/target/migration/p4_2_t02_test.cpp#L88) · [`SimSmsWriteView::Write`](../../card/sms_storage/sim_sms_write_view.cpp) · component_integration · sim_test_target_host

- 业务与输入　写入决策语义 / Write Decision Semantics。卡应答与记录索引按行受控
- 生产路径　SimSmsWriteView::Write
- 替身　无（纯决策视图）
- 断言　索引原样下发（含越界）；add 携带 0；拒绝卡与接受卡分别返失败/成功；三种请求标签
- 边界　CDMA 分支与读回内容为源码确认边界
- 断点　[`SimSmsWriteView::Write`](../../card/sms_storage/sim_sms_write_view.cpp)

### `MigrationP43T01.StkCommandResults`

[测试源码](../cases/target/migration/p4_3_t01_test.cpp#L238) · [`SimStkCommandRuntime::SubmitEnvelope`](../../card/stk/stk_command_runtime.cpp) · component_integration · sim_test_target_host

- 业务与输入　STK 命令结果契约 / STK Command Result Contract。受控调制解调器、在位卡与厂商钩子的 SimStkCommandPort
- 生产路径　SimStkCommandRuntime::SubmitEnvelope → SimStkCommandRuntime::Submit → SimStkCommandRuntime::Complete → SimStkCommandRuntime::ReadResult
- 替身　FakeStkCommandPort（同步回包、错误应答、无应答、钩子计数）
- 断言　trace.Check(envelope-ril-error) == "SUCCESS ril=1 ext=0" | trace.Check(call-setup-ril-error) == "FAIL ril=1 ext=0" | EXPECT_TRUE(runtime.IsWaiting(liveSequence)) << "STK_LATE_REPLY_SETTLED_NEXT" | VerifyModemRequest：类型、内容、用户应答 | VerifyRefusedTerminalResponse：先槽后卡，不看前缀 | VerifyReplyOwnership：错误槽、重复应答、只读一次、不影响其他命令
- 边界　真实 RIL 路径、阻塞等待与公开 API 接线（P6.3-T02、P6.5）、厂商 EXT 实现、主动命令（P4.3-T02）
- 断点　[`SimStkCommandRuntime::SubmitEnvelope`](../../card/stk/stk_command_runtime.cpp)

### `MigrationP43T02.RetryBudgetRestartsOnApplicationReadyAndDrains`

[测试源码](../cases/target/migration/p4_3_t02_test.cpp#L148) · [`SimStkEventRuntime::OnApplicationReady`](../../card/stk/stk_event_runtime.cpp) · component_integration · sim_test_target_host

- 业务与输入　STK 重试耗尽后的重启与 Drain / STK Retry Restart on Application Ready and Drain。发布先失败后接受；预算耗尽后应用就绪
- 生产路径　SimStkEventRuntime::OnApplicationReady → SimStkEventRuntime::RetryTick → SimStkEventRuntime::Drain
- 替身　FakeStkEventPort（可控接受）
- 断言　EXPECT_EQ(runtime.RetryTick(), Dispatch::EXHAUSTED) | EXPECT_EQ(runtime.OnApplicationReady(), Dispatch::RESTART_SCHEDULED) | EXPECT_EQ(runtime.Drain(), 2u)
- 边界　真实 BMS 事件与调度器
- 断点　[`SimStkEventRuntime::OnApplicationReady`](../../card/stk/stk_event_runtime.cpp)

### `MigrationP43T02.StkEventOutputs`

[测试源码](../cases/target/migration/p4_3_t02_test.cpp#L117) · [`SimStkEventRuntime::OnCardStateChanged`](../../card/stk/stk_event_runtime.cpp) · component_integration · sim_test_target_host

- 业务与输入　STK 事件调制解调器可见效果 / STK Event Modem Visibility。拒绝发布的扩展通道与可控卡态
- 生产路径　SimStkEventRuntime::OnCardStateChanged → SimStkEventRuntime::OnSessionEnd → SimStkEventRuntime::OnRefresh
- 替身　FakeStkEventPort（拒绝发布、记录尝试、计数就绪通知）
- 断言　trace.Check(card-present) == "stkReady=1" | trace.Check(session-end) == "stkReady=0" | EXPECT_EQ(port.simAttempts_.size(), 4u)
- 边界　真实扩展与 BMS 事件、3 秒调度器、发布次数与队列节律（Legacy Host 不可观察）、厂商 EXT
- 断点　[`SimStkEventRuntime::OnCardStateChanged`](../../card/stk/stk_event_runtime.cpp)

### `MigrationP44T01.LoadSemantics`

[测试源码](../cases/target/migration/p4_4_t01_test.cpp#L89) · [`SimOperatorConfigLoadView::Update`](../../card/carrier/config/sim_operator_config_load_view.cpp) · component_integration · sim_test_target_host

- 业务与输入　装载决策语义 / Load Decision Semantics。主机源与内存缓存按行受控
- 生产路径　SimOperatorConfigLoadView::Update → SimOperatorConfigLoadView::Resolve
- 替身　无（纯决策视图）
- 断言　解析顺序 file-manager→memory→file→custom→failure；更新清内存后重载；清除触及所有槽
- 边界　Provider 回包链与阻止参数为源码确认边界
- 断点　[`SimOperatorConfigLoadView::Update`](../../card/carrier/config/sim_operator_config_load_view.cpp)

### `MigrationP44T01.PreservesCharacterizedBehavior`

[测试源码](../cases/target/migration/p4_4_t01_test.cpp#L53) · [`SimOperatorConfigLoadView::Resolve`](../../card/carrier/config/sim_operator_config_load_view.cpp) · component_integration · sim_test_target_host

- 业务与输入　运营商配置装载对照 / Operator Config Load。主机源与内存缓存按行受控（空主机）
- 生产路径　SimOperatorConfigLoadView::Resolve → SimOperatorConfigLoadView::Update
- 替身　无（纯决策视图）
- 断言　行为追踪 rows == Legacy 冻结四行（无 file-manager NULL；空主机/强制重载/清后读均 NOT_EXIT 且 0 键）
- 边界　内存命中经 Provider 回包链与阻止参数（触发层）为源码确认边界；APN 重试归 P7.3 Provider
- 断点　[`SimOperatorConfigLoadView::Resolve`](../../card/carrier/config/sim_operator_config_load_view.cpp)

### `MigrationP44T02.PreservesCharacterizedBehavior`

[测试源码](../cases/target/migration/p4_4_t02_test.cpp#L61) · [`SimImsSwitchView::Save`](../../card/carrier/config/sim_ims_switch_view.cpp) · component_integration · sim_test_target_host

- 业务与输入　IMS 开关写权对照 / IMS Switch Write Boundary。槽位与账户缓存大小按行受控
- 生产路径　SimImsSwitchView::Save → SimImsSwitchView::Query
- 替身　无（纯决策视图）
- 断言　行为追踪 rows == Legacy 冻结七行（越界/空缓存均拒绝且无 Provider 写；芯片参数 0/1/未知合并配置键）
- 边界　已装载账户的偏好持久化（Provider 链）与芯片能力合并（系统参数）为源码确认边界
- 断点　[`SimImsSwitchView::Save`](../../card/carrier/config/sim_ims_switch_view.cpp)

### `MigrationP44T02.WriteRightSemantics`

[测试源码](../cases/target/migration/p4_4_t02_test.cpp#L103) · [`SimImsSwitchView::SlotHasWriteRight`](../../card/carrier/config/sim_ims_switch_view.cpp) · component_integration · sim_test_target_host

- 业务与输入　写权与能力映射语义 / Write Right and Capability Semantics。槽位、缓存大小与芯片参数按行受控
- 生产路径　SimImsSwitchView::SlotHasWriteRight → SimImsSwitchView::ChipVolteCapToConfig
- 替身　无（纯决策视图）
- 断言　槽位仅在缓存范围内有写权；有写权的保存委托 Provider；查询返回存储值；芯片参数 0/1 映射配置键、未知不动
- 边界　Provider 实际写入与系统参数读取为源码确认边界
- 断点　[`SimImsSwitchView::SlotHasWriteRight`](../../card/carrier/config/sim_ims_switch_view.cpp)

### `MigrationP45T01.PreservesCharacterizedBehavior`

[测试源码](../cases/target/migration/p4_5_t01_test.cpp#L52) · [`SimMatchingRuleView::SpnRegex`](../../card/carrier/matching/sim_matching_rule_view.cpp) · component_integration · sim_test_target_host

- 业务与输入　运营商匹配规则对照 / Operator Matching Rule。卡值与规则字段按行受控
- 生产路径　SimMatchingRuleView::SpnRegex → SimMatchingRuleView::IccidRegex → SimMatchingRuleView::Prefix
- 替身　无（纯决策视图）
- 断言　行为追踪 rows == Legacy 冻结六行（正则命中/不命中、空值拒绝、SPN null 规则接受空 SPN、前缀命中）
- 边界　OpKey 表查询（DataShare）与后行覆盖前行的多行行为为源码确认边界；海外查询空指针判断归架构裁决
- 断点　[`SimMatchingRuleView::SpnRegex`](../../card/carrier/matching/sim_matching_rule_view.cpp)

### `MigrationP45T01.RuleSemantics`

[测试源码](../cases/target/migration/p4_5_t01_test.cpp#L89) · [`SimMatchingRuleView::RowMatches`](../../card/carrier/matching/sim_matching_rule_view.cpp) · component_integration · sim_test_target_host

- 业务与输入　规则与行匹配语义 / Rule and Row Semantics。卡值与规则字段按行受控
- 生产路径　SimMatchingRuleView::RowMatches → SimMatchingRuleView::SpnRegex
- 替身　无（纯决策视图）
- 断言　正则全匹配；"null" SPN 规则仅接受空 SPN；前缀比较；行按序跳过空字段、任一字段失败即不命中
- 边界　非法正则的异常路径为源码确认边界
- 断点　[`SimMatchingRuleView::RowMatches`](../../card/carrier/matching/sim_matching_rule_view.cpp)

### `MigrationP45T02.PreservesCharacterizedBehavior`

[测试源码](../cases/target/migration/p4_5_t02_test.cpp#L63) · [`SimCardDetectView::Save`](../../card/carrier/matching/sim_card_detect_view.cpp) · component_integration · sim_test_target_host

- 业务与输入　卡探测写入对照 / Card File Detect Save。观测与 Provider 状态按行受控
- 生产路径　SimCardDetectView::Save
- 替身　无（纯决策视图）
- 断言　行为追踪 rows == Legacy 冻结四行（空 ICCID 拒绝；新卡 insert / 已知卡 update:hit / Provider 缺失走 insert，列集一致）
- 边界　用户切换与旧观察交错、成功后的账户列表刷新、未初始化字段写列为源码确认边界
- 断点　[`SimCardDetectView::Save`](../../card/carrier/matching/sim_card_detect_view.cpp)

### `MigrationP45T02.SaveSemantics`

[测试源码](../cases/target/migration/p4_5_t02_test.cpp#L101) · [`SimCardDetectView::Save`](../../card/carrier/matching/sim_card_detect_view.cpp) · component_integration · sim_test_target_host

- 业务与输入　保存决策语义 / Save Decision Semantics。观测与 Provider 状态按行受控
- 生产路径　SimCardDetectView::Save
- 替身　无（纯决策视图）
- 断言　空 ICCID 拒绝且无写；已知且可达→update:hit；未知或不可达→insert；列集含 card_id/icc_id/is_esim=0/sim_label_index=phyCard+1
- 边界　列值来自显式入参，未初始化字段为 Legacy 边界
- 断点　[`SimCardDetectView::Save`](../../card/carrier/matching/sim_card_detect_view.cpp)

### `MigrationP46T01.CarrierRules`

[测试源码](../cases/target/migration/p4_6_t01_test.cpp#L47) · [`SimCarrierPrivilegeRules::Decode`](../../card/carrier/privilege/carrier_privilege.cpp) · production_function_unit · sim_test_target_host

- 业务与输入　Checks ARA-M envelope acceptance and ordered effective rules.。The shared table supplies valid, partial and malformed responses.
- 生产路径　SimCarrierPrivilegeRules::Decode → ReadGroup
- 替身　None
- 断言　Header status, certificate text and package bytes agree with Legacy.
- 边界　Card response only, excluding APDU assembly.
- 断点　[`SimCarrierPrivilegeRules::Decode`](../../card/carrier/privilege/carrier_privilege.cpp)

### `MigrationP46T01.FieldBoundaries`

[测试源码](../cases/target/migration/p4_6_t01_test.cpp#L117) · [`SimCarrierPrivilegeRules::Decode`](../../card/carrier/privilege/carrier_privilege.cpp) · production_function_unit · sim_test_target_host

- 业务与输入　Checks field bounds and complete-prefix retention.。Responses include a maximum one-byte value length and truncated final fields.
- 生产路径　SimCarrierPrivilegeRules::Decode → ReadGroup
- 替身　None
- 断言　No incomplete value enters the snapshot. Complete fields retain their exact bytes.
- 边界　Bounded string views and signed numeric input, without a modem.
- 断点　[`SimCarrierPrivilegeRules::Decode`](../../card/carrier/privilege/carrier_privilege.cpp)

### `MigrationP46T01.IndependentSnapshots`

[测试源码](../cases/target/migration/p4_6_t01_test.cpp#L193) · [`SimCarrierPrivilegeRules::HasOperatorPrivileges`](../../card/carrier/privilege/carrier_privilege.cpp) · production_function_unit · sim_test_target_host

- 业务与输入　Checks read isolation between successive card responses.。Two readers share the first snapshot after the second response reused the input storage.
- 生产路径　SimCarrierPrivilegeRules::HasOperatorPrivileges → TrimCallerField
- 替身　None
- 断言　Both readers match only the effective identity in the snapshot they hold.
- 边界　Read-only snapshots, excluding channel lifecycle and session admission.
- 断点　[`SimCarrierPrivilegeRules::HasOperatorPrivileges`](../../card/carrier/privilege/carrier_privilege.cpp)

### `MigrationP46T01.PackageBytes`

[测试源码](../cases/target/migration/p4_6_t01_test.cpp#L162) · [`SimCarrierPrivilegeRules::HasOperatorPrivileges`](../../card/carrier/privilege/carrier_privilege.cpp) · production_function_unit · sim_test_target_host

- 业务与输入　A caller must satisfy the certificate and package of one complete rule.。Two entries have the same digest and distinct packages, one with an embedded zero.
- 生产路径　SimCarrierPrivilegeRules::HasOperatorPrivileges → TrimCallerField
- 替身　None
- 断言　A mismatched package does not stop later matches. The full package length participates.
- 边界　Identity matching on one available card after response decoding.
- 断点　[`SimCarrierPrivilegeRules::HasOperatorPrivileges`](../../card/carrier/privilege/carrier_privilege.cpp)

### `MigrationP46T01.PreservesCharacterizedBehavior`

[测试源码](../cases/target/migration/p4_6_t01_test.cpp#L76) · [`SimCarrierPrivilegeRules::HasOperatorPrivileges`](../../card/carrier/privilege/carrier_privilege.cpp) · production_function_unit · sim_test_target_host

- 业务与输入　Checks availability and both caller identity paths.。Each row supplies an independent response and an explicit availability observation.
- 生产路径　SimCarrierPrivilegeRules::HasOperatorPrivileges → TrimCallerField
- 替身　None
- 断言　Both initial output values produce the same status and permission as the Legacy controller.
- 边界　Card lookup after load, excluding real caller authentication.
- 断点　[`SimCarrierPrivilegeRules::HasOperatorPrivileges`](../../card/carrier/privilege/carrier_privilege.cpp)

### `MigrationP46T02.DiscardAfterRemoval`

[测试源码](../cases/target/migration/p4_6_t02_test.cpp#L434) · [`SimAramSession::CompleteApdu`](../../card/carrier/privilege/aram_session.cpp) · production_function_unit · sim_test_target_host

- 业务与输入　Prevents an old rule from surviving a remove and insert.。A continuation is in flight when availability changes.
- 生产路径　SimAramSession::CompleteApdu → SimEuiccChannel
- 替身　RecordingAramDevice and controlled Card state and clock
- 断言　Old and duplicate callbacks cannot grant or close the successor. A deferred read needs end proof.
- 边界　Host Card and real barrier, excluding platform registration, RIL and caller certificates.
- 断点　[`SimAramSession::CompleteApdu`](../../card/carrier/privilege/aram_session.cpp)

### `MigrationP46T02.ExpiredReplies`

[测试源码](../cases/target/migration/p4_6_t02_test.cpp#L654) · [`SimAramSession::CompleteApdu`](../../card/carrier/privilege/aram_session.cpp) · production_function_unit · sim_test_target_host

- 业务与输入　Limits the entire read to the original selection deadline.。A matching reply arrives just before or at expiry, or after replacement.
- 生产路径　SimAramSession::CompleteApdu → SimEuiccChannel
- 替身　RecordingAramDevice and controlled Card state and clock
- 断言　Only a timely response from the same application may grant privileges. Each case closes.
- 边界　Host Card and real barrier, excluding platform registration, RIL and caller certificates.
- 断点　[`SimAramSession::CompleteApdu`](../../card/carrier/privilege/aram_session.cpp)

### `MigrationP46T02.InlineAndWireTimeout`

[测试源码](../cases/target/migration/p4_6_t02_test.cpp#L563) · [`SimAramSession::ExpireCommand`](../../card/carrier/privilege/aram_session.cpp) · production_function_unit · sim_test_target_host

- 业务与输入　Deals with inline open reentry and unacknowledged cleanup.。A ready event reenters during selection and the APDU receives no reply.
- 生产路径　SimAramSession::ExpireCommand → SimEuiccChannel
- 替身　RecordingAramDevice and controlled Card state and clock
- 断言　One open, a close after the block deadline and no release before positive device proof.
- 边界　Host Card and real barrier, excluding platform registration, RIL and caller certificates.
- 断点　[`SimAramSession::ExpireCommand`](../../card/carrier/privilege/aram_session.cpp)

### `MigrationP46T02.LateOpen`

[测试源码](../cases/target/migration/p4_6_t02_test.cpp#L486) · [`SimAramSession::CompleteOpen`](../../card/carrier/privilege/aram_session.cpp) · production_function_unit · sim_test_target_host

- 业务与输入　Cleans up late selections on the original device route.。Open is invalidated by a deadline, replacement or Stop.
- 生产路径　SimAramSession::CompleteOpen → SimEuiccChannel
- 替身　RecordingAramDevice and controlled Card state and clock
- 断言　No stale read, one spare close, no premature drain or duplicate cleanup.
- 边界　Host Card and real barrier, excluding platform registration, RIL and caller certificates.
- 断点　[`SimAramSession::CompleteOpen`](../../card/carrier/privilege/aram_session.cpp)

### `MigrationP46T02.MissingOpenAndWaitWake`

[测试源码](../cases/target/migration/p4_6_t02_test.cpp#L694) · [`SimAramSession::CompleteOpen`](../../card/carrier/privilege/aram_session.cpp) · production_function_unit · sim_test_target_host

- 业务与输入　Separates an expired empty reply from actual physical end.。An empty event expires, a fresh ready notification arrives, then the old channel returns.
- 生产路径　SimAramSession::CompleteOpen → SimEuiccChannel
- 替身　RecordingAramDevice and controlled Card state and clock
- 断言　Only one spare close. The next query wakes on removal during its first wait slice.
- 边界　Host Card and real barrier, excluding platform registration, RIL and caller certificates.
- 断点　[`SimAramSession::CompleteOpen`](../../card/carrier/privilege/aram_session.cpp)

### `MigrationP46T02.PreservesCharacterizedBehavior`

[测试源码](../cases/target/migration/p4_6_t02_test.cpp#L277) · [`SimAramSession::CompleteApdu`](../../card/carrier/privilege/aram_session.cpp) · production_function_unit · sim_test_target_host

- 业务与输入　Matches the ordered ARA-M state and RIL trace.。One registered session consumes the same fixed input digest as Legacy.
- 生产路径　SimAramSession::CompleteApdu → SimEuiccChannel
- 替身　RecordingAramDevice and controlled Card state and clock
- 断言　Wire order, close count, query status and grants agree including the failed selection wait.
- 边界　Host Card and real barrier, excluding platform registration, RIL and caller certificates.
- 断点　[`SimAramSession::CompleteApdu`](../../card/carrier/privilege/aram_session.cpp)

### `MigrationP46T02.RetryDeadline`

[测试源码](../cases/target/migration/p4_6_t02_test.cpp#L335) · [`SimAramSession::HasOperatorPrivileges`](../../card/carrier/privilege/aram_session.cpp) · production_function_unit · sim_test_target_host

- 业务与输入　Keeps failed selections waiting until the Legacy thresholds.。A zero open reply has already retired physically.
- 生产路径　SimAramSession::HasOperatorPrivileges → SimEuiccChannel
- 替身　RecordingAramDevice and controlled Card state and clock
- 断言　At 15999 ms no refresh occurs. At 16000 ms one reread occurs without a second wait.
- 边界　Host Card and real barrier, excluding platform registration, RIL and caller certificates.
- 断点　[`SimAramSession::HasOperatorPrivileges`](../../card/carrier/privilege/aram_session.cpp)

### `MigrationP46T02.SharedDevice`

[测试源码](../cases/target/migration/p4_6_t02_test.cpp#L384) · [`SimAramSession::ConfirmEnd`](../../card/carrier/privilege/aram_session.cpp) · production_function_unit · sim_test_target_host

- 业务与输入　Blocks conflicting file access through physical retirement.。An ordinary file and ARA-M share one device domain.
- 生产路径　SimAramSession::ConfirmEnd → SimEuiccChannel
- 替身　RecordingAramDevice and controlled Card state and clock
- 断言　Busy admission sends nothing. Close and partial proof cannot release the domain.
- 边界　Host Card and real barrier, excluding platform registration, RIL and caller certificates.
- 断点　[`SimAramSession::ConfirmEnd`](../../card/carrier/privilege/aram_session.cpp)

### `MigrationP46T02.StopDuringRegistration`

[测试源码](../cases/target/migration/p4_6_t02_test.cpp#L527) · [`SimAramSession::Start`](../../card/carrier/privilege/aram_session.cpp) · production_function_unit · sim_test_target_host

- 业务与输入　Removes the observer even when shutdown wins registration.。The binding first fails, then reenters registration and shutdown.
- 生产路径　SimAramSession::Start → SimEuiccChannel
- 替身　RecordingAramDevice and controlled Card state and clock
- 断言　The successful token is removed exactly once and no device command escapes.
- 边界　Host Card and real barrier, excluding platform registration, RIL and caller certificates.
- 断点　[`SimAramSession::Start`](../../card/carrier/privilege/aram_session.cpp)

### `MigrationP46T02.StopRacesReply`

[测试源码](../cases/target/migration/p4_6_t02_test.cpp#L607) · [`SimAramSession::Stop`](../../card/carrier/privilege/aram_session.cpp) · production_function_unit · sim_test_target_host

- 业务与输入　Serializes shutdown against an in-flight rule response.。Two threads deliver the same APDU while another stops and unsubscribes.
- 生产路径　SimAramSession::Stop → SimEuiccChannel
- 替身　RecordingAramDevice and controlled Card state and clock
- 断言　One close, no surviving permission, no late observer activity and eventual drain.
- 边界　Host Card and real barrier, excluding platform registration, RIL and caller certificates.
- 断点　[`SimAramSession::Stop`](../../card/carrier/privilege/aram_session.cpp)

### `MigrationP51T01.DeadlineRacesDeviceReply`

[测试源码](../cases/target/migration/p5_1_t01_test.cpp#L349) · [`SimEuiccChannel::ExpireWait`](../../card/esim/channel/euicc_channel.cpp) · component_integration · sim_test_target_host

- 业务与输入　开通成功与超时并发时只结清一个等待。新请求已取得物理租约，两个线程分别递交超时和成功
- 生产路径　SimEuiccChannel::ExpireWait → SimEuiccChannel::CompleteOpen
- 替身　RecordingChannelPort 在两线程汇合后读取结果
- 断言　客户端仅收到一次结果，超时胜出才关闭多余通道，旧回包与计时器不能结清下一票
- 边界　使用 Host 线程和显式截止时间，未测平台定时器
- 断点　[`SimEuiccChannel::ExpireWait`](../../card/esim/channel/euicc_channel.cpp)

### `MigrationP51T01.PreservesCharacterizedBehavior`

[测试源码](../cases/target/migration/p5_1_t01_test.cpp#L189) · [`SimEuiccChannel::OpenForAid`](../../card/esim/channel/euicc_channel.cpp) · component_integration · sim_test_target_host

- 业务与输入　eUICC 独占开通、同 AID 复用及迟到清理。原卡应用会话、共享物理域、可控开通回包
- 生产路径　SimEuiccChannel::OpenForAid → SimEuiccChannel::Submit → SimEuiccChannel::CompleteOpen
- 替身　RecordingChannelPort 记录开通、结清与多余通道关闭
- 断言　九步原返回值、发送次数、通道号与多余关闭目标逐行一致，非正 ID 也结清且无重复交付
- 边界　Host 通道协议。普通关闭与 APDU 分片、真实 RIL 接线由后续任务验证
- 断点　[`SimEuiccChannel::OpenForAid`](../../card/esim/channel/euicc_channel.cpp) → [`SimEuiccChannel::CompleteOpen`](../../card/esim/channel/euicc_channel.cpp)

### `MigrationP51T01.SessionChangeAndStopPreserveOriginalRoute`

[测试源码](../cases/target/migration/p5_1_t01_test.cpp#L283) · [`SimEuiccChannel::CompleteOpen`](../../card/esim/channel/euicc_channel.cpp) · component_integration · sim_test_target_host

- 业务与输入　换卡、过期票据和停止后保留原清理责任。稀疏槽位卡应用换代，旧请求仍有设备回执
- 生产路径　SimEuiccChannel::CompleteOpen → SimEuiccChannel::Stop → SimEuiccChannel::ConfirmEnd
- 替身　RecordingChannelPort 交错原会话和后继会话的回包
- 断言　错误票不唤醒，换卡成功仅清原通道，停止后迟到拒绝不重复通知，真实结束前不排空
- 边界　会话代次由驱动提供，产品换卡观察另验
- 断点　[`SimEuiccChannel::CompleteOpen`](../../card/esim/channel/euicc_channel.cpp)

### `MigrationP51T01.SharedDomainStaysHeldThroughSpareClose`

[测试源码](../cases/target/migration/p5_1_t01_test.cpp#L217) · [`SimEuiccChannel::OpenExclusive`](../../card/esim/channel/euicc_channel.cpp) · component_integration · sim_test_target_host

- 业务与输入　普通和通知路径共用物理资源，超时和本地关闭不证明可复用。两个独立通道对象、同一个设备域、通知走 MEP
- 生产路径　SimEuiccChannel::OpenExclusive → SimEuiccChannel::ExpireWait → SimEuiccChannel::ConfirmEnd
- 替身　RecordingChannelPort 分别记录普通和低优先级请求，使用真实 SimResourceBarrier
- 断言　8 秒前不超时，迟到成功只关闭一次，证据不全时低优先级不得发令，原通道结清后内联回包可唤醒
- 边界　物理域由 Host 明确提供，产品映射留待 RIL 与 HDI 联验
- 断点　[`SimEuiccChannel::OpenExclusive`](../../card/esim/channel/euicc_channel.cpp)

### `MigrationP51T02.DeadlineAndStopRaceReply`

[测试源码](../cases/target/migration/p5_1_t02_test.cpp#L459) · [`SimEuiccChannel::ExpireApdu`](../../card/esim/channel/euicc_channel.cpp) · component_integration · sim_test_target_host

- 业务与输入　Stop and APDU deadline race a final reply。Per-file grants on one verified physical eUICC domain with controlled replies and deadlines
- 生产路径　SimEuiccChannel::ExpireApdu → SimEuiccChannel::CompleteClose
- 替身　RecordingApduPort observes grants from a real SimResourceBarrier
- 断言　Exactly one wire cleanup and one client outcome survive each race
- 边界　Host Card and Device protocol only. Physical RIL mapping and notification decoding remain external.
- 断点　[`SimEuiccChannel::ExpireApdu`](../../card/esim/channel/euicc_channel.cpp) → [`SimEuiccChannel::CompleteClose`](../../card/esim/channel/euicc_channel.cpp)

### `MigrationP51T02.FileWakeupsPreserveBlockOrder`

[测试源码](../cases/target/migration/p5_1_t02_test.cpp#L503) · [`SimEuiccChannel::CompleteApdu`](../../card/esim/channel/euicc_channel.cpp) · component_integration · sim_test_target_host

- 业务与输入　File submission failure and wakeup distinctions。Per-file grants on one verified physical eUICC domain with controlled replies and deadlines
- 生产路径　SimEuiccChannel::CompleteApdu → SimEuiccChannel::CompleteClose
- 替身　RecordingApduPort observes grants from a real SimResourceBarrier
- 断言　An immediate split return keeps the timer, a missing payload advances one block, and Stop seals the next read
- 边界　Host Card and Device protocol only. Physical RIL mapping and notification decoding remain external.
- 断点　[`SimEuiccChannel::CompleteApdu`](../../card/esim/channel/euicc_channel.cpp) → [`SimEuiccChannel::CompleteClose`](../../card/esim/channel/euicc_channel.cpp)

### `MigrationP51T02.NotificationReadPreservesPayload`

[测试源码](../cases/target/migration/p5_1_t02_test.cpp#L541) · [`SimEuiccChannel::StartApdu`](../../card/esim/channel/euicc_channel.cpp) · component_integration · sim_test_target_host

- 业务与输入　Low-priority notification response remains opaque to the channel。Per-file grants on one verified physical eUICC domain with controlled replies and deadlines
- 生产路径　SimEuiccChannel::StartApdu → SimEuiccChannel::CompleteApdu
- 替身　RecordingApduPort observes grants from a real SimResourceBarrier
- 断言　Keep encoded sequence and protocol error bytes with the original caller and retire failed single sends
- 边界　Host Card and Device protocol only. Physical RIL mapping and notification decoding remain external.
- 断点　[`SimEuiccChannel::StartApdu`](../../card/esim/channel/euicc_channel.cpp) → [`SimEuiccChannel::CompleteApdu`](../../card/esim/channel/euicc_channel.cpp)

### `MigrationP51T02.OneDeadlineAcrossReads`

[测试源码](../cases/target/migration/p5_1_t02_test.cpp#L354) · [`SimEuiccChannel::CompleteApdu`](../../card/esim/channel/euicc_channel.cpp) · component_integration · sim_test_target_host

- 业务与输入　Nested GET RESPONSE and swapped session。Per-file grants on one verified physical eUICC domain with controlled replies and deadlines
- 生产路径　SimEuiccChannel::CompleteApdu → SimEuiccChannel::ExpireApdu
- 替身　RecordingApduPort observes grants from a real SimResourceBarrier
- 断言　Only the current wire reply advances and the initial timer still expires the entire block
- 边界　Host Card and Device protocol only. Physical RIL mapping and notification decoding remain external.
- 断点　[`SimEuiccChannel::CompleteApdu`](../../card/esim/channel/euicc_channel.cpp) → [`SimEuiccChannel::ExpireApdu`](../../card/esim/channel/euicc_channel.cpp)

### `MigrationP51T02.PreservesCharacterizedBehavior`

[测试源码](../cases/target/migration/p5_1_t02_test.cpp#L272) · [`SimEuiccChannel::StartApdu`](../../card/esim/channel/euicc_channel.cpp) · component_integration · sim_test_target_host

- 业务与输入　Raw APDU, long data and unconfirmed close。Per-file grants on one verified physical eUICC domain with controlled replies and deadlines
- 生产路径　SimEuiccChannel::StartApdu → SimEuiccChannel::CompleteApdu
- 替身　RecordingApduPort observes grants from a real SimResourceBarrier
- 断言　Compare five actual traces of wire commands, response data, failure and close effects
- 边界　Host Card and Device protocol only. Physical RIL mapping and notification decoding remain external.
- 断点　[`SimEuiccChannel::StartApdu`](../../card/esim/channel/euicc_channel.cpp) → [`SimEuiccChannel::CompleteApdu`](../../card/esim/channel/euicc_channel.cpp)

### `MigrationP51T02.SameAidKeepsOriginalRoute`

[测试源码](../cases/target/migration/p5_1_t02_test.cpp#L410) · [`SimEuiccChannel::OpenForAid`](../../card/esim/channel/euicc_channel.cpp) · component_integration · sim_test_target_host

- 业务与输入　Single grant per raw caller and failure ordering。Per-file grants on one verified physical eUICC domain with controlled replies and deadlines
- 生产路径　SimEuiccChannel::OpenForAid → SimEuiccChannel::StartApdu
- 替身　RecordingApduPort observes grants from a real SimResourceBarrier
- 断言　Reject stale grants, retain the open lease on reuse and close the selected AID exactly once
- 边界　Host Card and Device protocol only. Physical RIL mapping and notification decoding remain external.
- 断点　[`SimEuiccChannel::OpenForAid`](../../card/esim/channel/euicc_channel.cpp) → [`SimEuiccChannel::StartApdu`](../../card/esim/channel/euicc_channel.cpp)

### `MigrationP51T02.SharedLeaseSurvivesLocalClose`

[测试源码](../cases/target/migration/p5_1_t02_test.cpp#L294) · [`SimEuiccChannel::ExpireClose`](../../card/esim/channel/euicc_channel.cpp) · component_integration · sim_test_target_host

- 业务与输入　Shared domain under close timeout and repeated Stop。Per-file grants on one verified physical eUICC domain with controlled replies and deadlines
- 生产路径　SimEuiccChannel::ExpireClose → SimEuiccChannel::ConfirmEnd
- 替身　RecordingApduPort observes grants from a real SimResourceBarrier
- 断言　Do not reopen or drain until original device evidence, then admit low priority only once
- 边界　Host Card and Device protocol only. Physical RIL mapping and notification decoding remain external.
- 断点　[`SimEuiccChannel::ExpireClose`](../../card/esim/channel/euicc_channel.cpp) → [`SimEuiccChannel::ConfirmEnd`](../../card/esim/channel/euicc_channel.cpp)

### `MigrationP52T01.BothFileDeadlines`

[测试源码](../cases/target/migration/p5_2_t01_test.cpp#L330) · [`SimEuiccProfile::Begin`](../../card/esim/profile/euicc_profile.cpp) · component_integration · sim_test_target_host

- 业务与输入　Expire two independent file reads and a removal。Explicit capability and sparse application session with two controlled device routes
- 生产路径　SimEuiccProfile::Begin → SimEuiccProfile::CheckAccess
- 替身　RecordingProfilePort controls external replies and observes the actual file
- 断言　Verify deadline, close, empty responses and distinct nested timeout codes
- 边界　Host Card protocol. Product wiring, chip and physical domain mapping remain external.
- 断点　[`SimEuiccProfile::Begin`](../../card/esim/profile/euicc_profile.cpp)

### `MigrationP52T01.CacheAndFailedReadbacks`

[测试源码](../cases/target/migration/p5_2_t01_test.cpp#L499) · [`SimEuiccProfile::Begin`](../../card/esim/profile/euicc_profile.cpp) · component_integration · sim_test_target_host

- 业务与输入　Separate timeouts from malformed replies。Explicit capability and sparse application session with two controlled device routes
- 生产路径　SimEuiccProfile::Begin → SimEuiccProfile::CheckAccess
- 替身　RecordingProfilePort controls external replies and observes the actual file
- 断言　Keep notification cache on errors but suppress it on timeout
- 边界　Host Card protocol. Product wiring, chip and physical domain mapping remain external.
- 断点　[`SimEuiccProfile::Begin`](../../card/esim/profile/euicc_profile.cpp)

### `MigrationP52T01.EarlyAndReplacedSession`

[测试源码](../cases/target/migration/p5_2_t01_test.cpp#L373) · [`SimEuiccProfile::Begin`](../../card/esim/profile/euicc_profile.cpp) · component_integration · sim_test_target_host

- 业务与输入　Handle inline open and replacement before publication。Explicit capability and sparse application session with two controlled device routes
- 生产路径　SimEuiccProfile::Begin → SimEuiccProfile::CheckAccess
- 替身　RecordingProfilePort controls external replies and observes the actual file
- 断言　Reject duplicate open, wrong attempt and prior generation data
- 边界　Host Card protocol. Product wiring, chip and physical domain mapping remain external.
- 断点　[`SimEuiccProfile::Begin`](../../card/esim/profile/euicc_profile.cpp)

### `MigrationP52T01.FeatureAndSlotChecks`

[测试源码](../cases/target/migration/p5_2_t01_test.cpp#L294) · [`SimEuiccProfile::Begin`](../../card/esim/profile/euicc_profile.cpp) · component_integration · sim_test_target_host

- 业务与输入　Resolve disabled, unsupported and reserved access。Explicit capability and sparse application session with two controlled device routes
- 生产路径　SimEuiccProfile::Begin → SimEuiccProfile::CheckAccess
- 替身　RecordingProfilePort controls external replies and observes the actual file
- 断言　Preserve output sentinels and suppress commands before admission
- 边界　Host Card protocol. Product wiring, chip and physical domain mapping remain external.
- 断点　[`SimEuiccProfile::Begin`](../../card/esim/profile/euicc_profile.cpp)

### `MigrationP52T01.MepAndResponseBoundaries`

[测试源码](../cases/target/migration/p5_2_t01_test.cpp#L457) · [`SimEuiccProfile::Begin`](../../card/esim/profile/euicc_profile.cpp) · component_integration · sim_test_target_host

- 业务与输入　Read MEP inventory, continuations and installation results。Explicit capability and sparse application session with two controlled device routes
- 生产路径　SimEuiccProfile::Begin → SimEuiccProfile::CheckAccess
- 替身　RecordingProfilePort controls external replies and observes the actual file
- 断言　Verify requested tags, bounded length handling and signed notification fallback
- 边界　Host Card protocol. Product wiring, chip and physical domain mapping remain external.
- 断点　[`SimEuiccProfile::Begin`](../../card/esim/profile/euicc_profile.cpp)

### `MigrationP52T01.PreservesCharacterizedBehavior`

[测试源码](../cases/target/migration/p5_2_t01_test.cpp#L272) · [`SimEuiccProfile::Begin`](../../card/esim/profile/euicc_profile.cpp) · component_integration · sim_test_target_host

- 业务与输入　Read two independent files on one application。Explicit capability and sparse application session with two controlled device routes
- 生产路径　SimEuiccProfile::Begin → SimEuiccProfile::CheckAccess
- 替身　RecordingProfilePort controls external replies and observes the actual file
- 断言　Verify wire bytes, inventory, cached port, metadata and removal errors in thirteen rows
- 边界　Host Card protocol. Product wiring, chip and physical domain mapping remain external.
- 断点　[`SimEuiccProfile::Begin`](../../card/esim/profile/euicc_profile.cpp)

### `MigrationP52T01.SparseAndAbandonedOpens`

[测试源码](../cases/target/migration/p5_2_t01_test.cpp#L546) · [`SimEuiccProfile::Begin`](../../card/esim/profile/euicc_profile.cpp) · component_integration · sim_test_target_host

- 业务与输入　Expire opens across sparse application routes。Explicit capability and sparse application session with two controlled device routes
- 生产路径　SimEuiccProfile::Begin → SimEuiccProfile::CheckAccess
- 替身　RecordingProfilePort controls external replies and observes the actual file
- 断言　Hold every abandoned channel through its original spare close
- 边界　Host Card protocol. Product wiring, chip and physical domain mapping remain external.
- 断点　[`SimEuiccProfile::Begin`](../../card/esim/profile/euicc_profile.cpp)

### `MigrationP52T01.StopAndLateResponse`

[测试源码](../cases/target/migration/p5_2_t01_test.cpp#L416) · [`SimEuiccProfile::Begin`](../../card/esim/profile/euicc_profile.cpp) · component_integration · sim_test_target_host

- 业务与输入　Race the notification reply with expiry and seal admission。Explicit capability and sparse application session with two controlled device routes
- 生产路径　SimEuiccProfile::Begin → SimEuiccProfile::CheckAccess
- 替身　RecordingProfilePort controls external replies and observes the actual file
- 断言　Close once and await device evidence after Stop
- 边界　Host Card protocol. Product wiring, chip and physical domain mapping remain external.
- 断点　[`SimEuiccProfile::Begin`](../../card/esim/profile/euicc_profile.cpp)

### `MigrationP52T02.EncodingAndWakeup`

[测试源码](../cases/target/migration/p5_2_t02_test.cpp#L607) · [`SimEuiccProfile::BeginChange`](../../card/esim/profile/euicc_profile.cpp) · component_integration · sim_test_target_host

- 业务与输入　Preserve file defaults and MEP encoding at boundary values。Explicit application generation and ordinary file route with synthetic modem replies
- 生产路径　SimEuiccProfile::BeginChange → SimEuiccProfile::CheckAccess
- 替身　ProfileChangeTestDriver supplies channel events and observes subscription reads
- 断言　Check odd BCD, unsigned port, long BER length, missing payload and malformed response.
- 边界　Host Card commands only. No parameter persistence or product routing.
- 断点　[`SimEuiccProfile::BeginChange`](../../card/esim/profile/euicc_profile.cpp)

### `MigrationP52T02.GenerationAndAccess`

[测试源码](../cases/target/migration/p5_2_t02_test.cpp#L391) · [`SimEuiccProfile::BeginChange`](../../card/esim/profile/euicc_profile.cpp) · component_integration · sim_test_target_host

- 业务与输入　Reject invalid callers and stale completions。Explicit application generation and ordinary file route with synthetic modem replies
- 生产路径　SimEuiccProfile::BeginChange → SimEuiccProfile::CheckAccess
- 替身　RecordingProfileChannel supplies channel events and observes subscription reads
- 断言　No new output on stale, repeated, wrong-step or stopped requests. Only the original lease can drain.
- 边界　Host Card commands only. No parameter persistence or product routing.
- 断点　[`SimEuiccProfile::BeginChange`](../../card/esim/profile/euicc_profile.cpp)

### `MigrationP52T02.PortCapacityAndDisable`

[测试源码](../cases/target/migration/p5_2_t02_test.cpp#L551) · [`SimEuiccProfile::BeginChange`](../../card/esim/profile/euicc_profile.cpp) · component_integration · sim_test_target_host

- 业务与输入　Qualify switch and disable on a sparse endpoint using the same occupancy fence。Explicit application generation and ordinary file route with synthetic modem replies
- 生产路径　SimEuiccProfile::BeginChange → SimEuiccProfile::CheckAccess
- 替身　RecordingProfileChannel supplies channel events and observes subscription reads
- 断言　Reject a stale route and retain capacity until independent device effect evidence arrives.
- 边界　Host Card commands only. No parameter persistence or product routing.
- 断点　[`SimEuiccProfile::BeginChange`](../../card/esim/profile/euicc_profile.cpp)

### `MigrationP52T02.PreservesCharacterizedBehavior`

[测试源码](../cases/target/migration/p5_2_t02_test.cpp#L265) · [`SimEuiccProfile::BeginChange`](../../card/esim/profile/euicc_profile.cpp) · component_integration · sim_test_target_host

- 业务与输入　Change eUICC profiles and observe both recovery nodes。Explicit application generation and ordinary file route with synthetic modem replies
- 生产路径　SimEuiccProfile::BeginChange → SimEuiccProfile::CheckAccess
- 替身　RecordingProfileChannel supplies channel events and observes subscription reads
- 断言　Compare wire commands, dual results, address cache and output order across twenty rows
- 边界　Host Card commands only. No parameter persistence or product routing.
- 断点　[`SimEuiccProfile::BeginChange`](../../card/esim/profile/euicc_profile.cpp)

### `MigrationP52T02.RaceDeadlineAndReply`

[测试源码](../cases/target/migration/p5_2_t02_test.cpp#L491) · [`SimEuiccProfile::BeginChange`](../../card/esim/profile/euicc_profile.cpp) · component_integration · sim_test_target_host

- 业务与输入　Resolve a single ordinary operation while the file is shared。Explicit application generation and ordinary file route with synthetic modem replies
- 生产路径　SimEuiccProfile::BeginChange → SimEuiccProfile::CheckAccess
- 替身　RecordingProfileChannel supplies channel events and observes subscription reads
- 断言　Only one close wins. A late response cannot change a new command with the same channel number.
- 边界　Host Card commands only. No parameter persistence or product routing.
- 断点　[`SimEuiccProfile::BeginChange`](../../card/esim/profile/euicc_profile.cpp)

### `MigrationP52T02.StopAndLateGrant`

[测试源码](../cases/target/migration/p5_2_t02_test.cpp#L452) · [`SimEuiccProfile::BeginChange`](../../card/esim/profile/euicc_profile.cpp) · component_integration · sim_test_target_host

- 业务与输入　Keep an abandoned selection alive until the device returns。Explicit application generation and ordinary file route with synthetic modem replies
- 生产路径　SimEuiccProfile::BeginChange → SimEuiccProfile::CheckAccess
- 替身　RecordingProfileChannel supplies channel events and observes subscription reads
- 断言　Stop seals admission. A late positive grant is closed as a spare without a successor command.
- 边界　Host Card commands only. No parameter persistence or product routing.
- 断点　[`SimEuiccProfile::BeginChange`](../../card/esim/profile/euicc_profile.cpp)

### `MigrationP52T02.TimeoutAndSubmissionResults`

[测试源码](../cases/target/migration/p5_2_t02_test.cpp#L336) · [`SimEuiccProfile::BeginChange`](../../card/esim/profile/euicc_profile.cpp) · component_integration · sim_test_target_host

- 业务与输入　Separate card cancellation from local timeout and submission failure。Explicit application generation and ordinary file route with synthetic modem replies
- 生产路径　SimEuiccProfile::BeginChange → SimEuiccProfile::CheckAccess
- 替身　RecordingProfileChannel supplies channel events and observes subscription reads
- 断言　Only cancellation reports 10007 on expiry. The address setter waits after refusal.
- 边界　Host Card commands only. No parameter persistence or product routing.
- 断点　[`SimEuiccProfile::BeginChange`](../../card/esim/profile/euicc_profile.cpp)

### `MigrationP53T01.BuilderAndResponseBoundaries`

[测试源码](../cases/target/migration/p5_3_t01_test.cpp#L540) · [`SimEuiccProvisioning::PrepareDownload`](../../card/esim/provisioning/euicc_provisioning.cpp) · component_integration · sim_test_target_host

- 业务与输入　Bound the ASN.1 child and response fields。Verified sparse Card session and controlled modem replies
- 生产路径　SimEuiccProvisioning::PrepareDownload → SimEuiccChannel::OpenExclusive
- 替身　RecordingProvisioningPort with a real device barrier
- 断言　Distinguish context failure from empty STORE DATA, close on oversized hash and reject truncated fields
- 边界　Local Card Host steps only. Native mapping and remote download remain external.
- 断点　[`SimEuiccProvisioning::PrepareDownload`](../../card/esim/provisioning/euicc_provisioning.cpp) → [`SimEuiccProvisioning::AuthenticateServer`](../../card/esim/provisioning/euicc_provisioning.cpp)

### `MigrationP53T01.CrossMappedEndpointsAndStaleReplies`

[测试源码](../cases/target/migration/p5_3_t01_test.cpp#L263) · [`SimEuiccProvisioning::AuthenticateServer`](../../card/esim/provisioning/euicc_provisioning.cpp) · component_integration · sim_test_target_host

- 业务与输入　Isolate simultaneous endpoints across card replacement。Verified sparse Card session and controlled modem replies
- 生产路径　SimEuiccProvisioning::AuthenticateServer → SimEuiccChannel::OpenExclusive
- 替身　RecordingProvisioningPort with a real device barrier
- 断言　Verify TAC, IMEI, stale cleanup and current result
- 边界　Local Card Host steps only. Native mapping and remote download remain external.
- 断点　[`SimEuiccProvisioning::AuthenticateServer`](../../card/esim/provisioning/euicc_provisioning.cpp)

### `MigrationP53T01.MissingAmbiguousAndStaleMappingsSendNothing`

[测试源码](../cases/target/migration/p5_3_t01_test.cpp#L220) · [`SimEuiccProvisioning::AuthenticateServer`](../../card/esim/provisioning/euicc_provisioning.cpp) · component_integration · sim_test_target_host

- 业务与输入　Require a unique current product IMEI。Verified sparse Card session and controlled modem replies
- 生产路径　SimEuiccProvisioning::AuthenticateServer → SimEuiccChannel::OpenExclusive
- 替身　RecordingProvisioningPort with a real device barrier
- 断言　No opens or completions for stale, invalid or ambiguous mappings
- 边界　Local Card Host steps only. Native mapping and remote download remain external.
- 断点　[`SimEuiccProvisioning::AuthenticateServer`](../../card/esim/provisioning/euicc_provisioning.cpp)

### `MigrationP53T01.ParentAndWaiterSurviveFragmentAndRetry`

[测试源码](../cases/target/migration/p5_3_t01_test.cpp#L315) · [`SimEuiccProvisioning::PrepareDownload`](../../card/esim/provisioning/euicc_provisioning.cpp) · component_integration · sim_test_target_host

- 业务与输入　Preserve parent and waiter through GET RESPONSE and close retry。Verified sparse Card session and controlled modem replies
- 生产路径　SimEuiccProvisioning::PrepareDownload → SimEuiccChannel::OpenExclusive
- 替身　RecordingProvisioningPort with a real device barrier
- 断言　Only the current attempt returns the original result and route
- 边界　Local Card Host steps only. Native mapping and remote download remain external.
- 断点　[`SimEuiccProvisioning::PrepareDownload`](../../card/esim/provisioning/euicc_provisioning.cpp)

### `MigrationP53T01.PreservesCharacterizedBehavior`

[测试源码](../cases/target/migration/p5_3_t01_test.cpp#L198) · [`SimEuiccProvisioning::AuthenticateServer`](../../card/esim/provisioning/euicc_provisioning.cpp) · component_integration · sim_test_target_host

- 业务与输入　Single endpoint server authentication and Prepare。Verified sparse Card session and controlled modem replies
- 生产路径　SimEuiccProvisioning::AuthenticateServer → SimEuiccChannel::OpenExclusive
- 替身　RecordingProvisioningPort with a real device barrier
- 断言　Compare 17 command, response, deadline and close observations
- 边界　Local Card Host steps only. Native mapping and remote download remain external.
- 断点　[`SimEuiccProvisioning::AuthenticateServer`](../../card/esim/provisioning/euicc_provisioning.cpp)

### `MigrationP53T01.RefusedLeaseAndLateOpen`

[测试源码](../cases/target/migration/p5_3_t01_test.cpp#L378) · [`SimEuiccProvisioning::PrepareDownload`](../../card/esim/provisioning/euicc_provisioning.cpp) · component_integration · sim_test_target_host

- 业务与输入　Handle refusal, timeout and late open。Verified sparse Card session and controlled modem replies
- 生产路径　SimEuiccProvisioning::PrepareDownload → SimEuiccChannel::OpenExclusive
- 替身　RecordingProvisioningPort with a real device barrier
- 断言　One waiter, one spare close and explicit device end
- 边界　Local Card Host steps only. Native mapping and remote download remain external.
- 断点　[`SimEuiccProvisioning::PrepareDownload`](../../card/esim/provisioning/euicc_provisioning.cpp)

### `MigrationP53T01.StopRacesOpenAndClose`

[测试源码](../cases/target/migration/p5_3_t01_test.cpp#L420) · [`SimEuiccProvisioning::Stop`](../../card/esim/provisioning/euicc_provisioning.cpp) · component_integration · sim_test_target_host

- 业务与输入　Race shutdown with open completion。Verified sparse Card session and controlled modem replies
- 生产路径　SimEuiccProvisioning::Stop → SimEuiccChannel::Stop
- 替身　RecordingProvisioningPort with a real device barrier
- 断言　Complete only original cleanup and drain after device end
- 边界　Local Card Host steps only. Native mapping and remote download remain external.
- 断点　[`SimEuiccProvisioning::Stop`](../../card/esim/provisioning/euicc_provisioning.cpp)

### `MigrationP53T01.SuccessorRejectsOldDeadlineAndClose`

[测试源码](../cases/target/migration/p5_3_t01_test.cpp#L589) · [`SimEuiccProvisioning::CompleteClose`](../../card/esim/provisioning/euicc_provisioning.cpp) · component_integration · sim_test_target_host

- 业务与输入　Reuse a channel number only after device end。Two consecutive downloads on one live session with distinct original waiters
- 生产路径　SimEuiccProvisioning::CompleteClose → SimEuiccChannel::CompleteClose
- 替身　RecordingProvisioningPort supplies the same channel number twice
- 断言　Duplicate open, timer and close cannot consume a successor or restore its prior output
- 边界　Local file and device barrier only. No physical modem or remote service.
- 断点　[`SimEuiccProvisioning::CompleteClose`](../../card/esim/provisioning/euicc_provisioning.cpp)

### `MigrationP53T02.CardReplacementAndLateOpen`

[测试源码](../cases/target/migration/p5_3_t02_test.cpp#L371) · [`SimEuiccProvisioning::LoadBoundProfilePackage`](../../card/esim/provisioning/euicc_provisioning.cpp) · component_integration · sim_test_target_host

- 业务与输入　Replacement and open abandonment。Sparse Card session and controlled device evidence
- 生产路径　SimEuiccProvisioning::LoadBoundProfilePackage → Submit → SimEuiccChannel::OpenExclusive
- 替身　RecordingBppPort with a real write-qualified barrier
- 断言　No invalidated output, one spare close and separate resource drain
- 边界　Local Card Host only. External download and native installation remain open.
- 断点　[`SimEuiccProvisioning::LoadBoundProfilePackage`](../../card/esim/provisioning/euicc_provisioning.cpp)

### `MigrationP53T02.OriginalDeadlineCoversContinuation`

[测试源码](../cases/target/migration/p5_3_t02_test.cpp#L321) · [`SimEuiccProvisioning::LoadBoundProfilePackage`](../../card/esim/provisioning/euicc_provisioning.cpp) · component_integration · sim_test_target_host

- 业务与输入　Original block budget across GET RESPONSE。Sparse Card session and controlled device evidence
- 生产路径　SimEuiccProvisioning::LoadBoundProfilePackage → Submit → SimEuiccChannel::OpenExclusive
- 替身　RecordingBppPort with a real write-qualified barrier
- 断言　One close and a silent default even during inline grant reentry
- 边界　Local Card Host only. External download and native installation remain open.
- 断点　[`SimEuiccProvisioning::LoadBoundProfilePackage`](../../card/esim/provisioning/euicc_provisioning.cpp)

### `MigrationP53T02.PackageAndMetadataBounds`

[测试源码](../cases/target/migration/p5_3_t02_test.cpp#L466) · [`EncodeBppSegments`](../../card/esim/provisioning/provisioning_codec.cpp) · component_integration · sim_test_target_host

- 业务与输入　Package length and metadata boundaries。Synthetic package and response fields
- 生产路径　EncodeBppSegments → ReadNode
- 替身　None
- 断言　Reject excess and truncated ranges while keeping the original response
- 边界　Local Card Host only. External download and native installation remain open.
- 断点　[`EncodeBppSegments`](../../card/esim/provisioning/provisioning_codec.cpp)

### `MigrationP53T02.PreservesCharacterizedBehavior`

[测试源码](../cases/target/migration/p5_3_t02_test.cpp#L231) · [`SimEuiccProvisioning::LoadBoundProfilePackage`](../../card/esim/provisioning/euicc_provisioning.cpp) · component_integration · sim_test_target_host

- 业务与输入　BPP wire and response parity。Sparse Card session and controlled device evidence
- 生产路径　SimEuiccProvisioning::LoadBoundProfilePackage → Submit → SimEuiccChannel::OpenExclusive
- 替身　RecordingBppPort with a real write-qualified barrier
- 断言　Check 24 ordered exchanges and complete or partial outputs
- 边界　Local Card Host only. External download and native installation remain open.
- 断点　[`SimEuiccProvisioning::LoadBoundProfilePackage`](../../card/esim/provisioning/euicc_provisioning.cpp)

### `MigrationP53T02.StaleWireAndLeaseCannotSettleSuccessor`

[测试源码](../cases/target/migration/p5_3_t02_test.cpp#L258) · [`SimEuiccProvisioning::LoadBoundProfilePackage`](../../card/esim/provisioning/euicc_provisioning.cpp) · component_integration · sim_test_target_host

- 业务与输入　Repeated channel number and a delayed reply。Sparse Card session and controlled device evidence
- 生产路径　SimEuiccProvisioning::LoadBoundProfilePackage → Submit → SimEuiccChannel::OpenExclusive
- 替身　RecordingBppPort with a real write-qualified barrier
- 断言　Reject incorrect attempts, duplicate fragments and predecessor timers
- 边界　Local Card Host only. External download and native installation remain open.
- 断点　[`SimEuiccProvisioning::LoadBoundProfilePackage`](../../card/esim/provisioning/euicc_provisioning.cpp)

### `MigrationP53T02.StopAndDeadlineRaceLastReply`

[测试源码](../cases/target/migration/p5_3_t02_test.cpp#L422) · [`SimEuiccProvisioning::LoadBoundProfilePackage`](../../card/esim/provisioning/euicc_provisioning.cpp) · component_integration · sim_test_target_host

- 业务与输入　Concurrent Stop and final block settlement。Sparse Card session and controlled device evidence
- 生产路径　SimEuiccProvisioning::LoadBoundProfilePackage → Submit → SimEuiccChannel::OpenExclusive
- 替身　RecordingBppPort with a real write-qualified barrier
- 断言　Exactly one cleanup and no caller data after shutdown
- 边界　Local Card Host only. External download and native installation remain open.
- 断点　[`SimEuiccProvisioning::LoadBoundProfilePackage`](../../card/esim/provisioning/euicc_provisioning.cpp)

### `MigrationP54T01.FailureAndRemoval`

[测试源码](../cases/target/migration/p5_4_t01_test.cpp#L530) · [`SimEsimVerification::Submit`](../../card/esim/profile/euicc_profile.cpp) · component_integration · sim_test_target_host

- 业务与输入　Keep CA diagnostics and cache distinct。Explicit feature and route snapshot with synthetic Card sessions
- 生产路径　SimEsimVerification::Submit → SimEsimVerification::ProcessReady
- 替身　FakeCaLibrary supplies work and loader outcomes
- 断言　Refusal, open failure and missing symbol preserve the cache, denial and removal clear it
- 边界　Card Host only. External service, loader and real device integration remain open.
- 断点　[`SimEsimVerification::Submit`](../../card/esim/profile/euicc_profile.cpp)

### `MigrationP54T01.FeatureAndRecovery`

[测试源码](../cases/target/migration/p5_4_t01_test.cpp#L326) · [`SimEuiccProfile::IsSupported`](../../card/esim/profile/euicc_profile.cpp) · component_integration · sim_test_target_host

- 业务与输入　Separate feature capability from permission。Explicit feature and route snapshot with synthetic Card sessions
- 生产路径　SimEuiccProfile::IsSupported → SimEuiccProfile::CheckAccess
- 替身　RecordingLocalFile rejects opens and records preference and recovery outputs
- 断言　Disabled API leaves outputs and preference untouched, valid disable keeps both hints
- 边界　Card Host only. External service, loader and real device integration remain open.
- 断点　[`SimEuiccProfile::IsSupported`](../../card/esim/profile/euicc_profile.cpp)

### `MigrationP54T01.IdleAndReopen`

[测试源码](../cases/target/migration/p5_4_t01_test.cpp#L468) · [`SimEsimVerification::CheckIdle`](../../card/esim/profile/euicc_profile.cpp) · component_integration · sim_test_target_host

- 业务与输入　Protect accepted cross-slot work from idle timers。Explicit feature and route snapshot with synthetic Card sessions
- 生产路径　SimEsimVerification::CheckIdle → SimEsimVerification::ProcessReady
- 替身　FakeCaLibrary supplies work and loader outcomes
- 断言　One load per lifetime, stale timer ignored and no release until the last completion
- 边界　Card Host only. External service, loader and real device integration remain open.
- 断点　[`SimEsimVerification::CheckIdle`](../../card/esim/profile/euicc_profile.cpp)

### `MigrationP54T01.LateSessionInvalidation`

[测试源码](../cases/target/migration/p5_4_t01_test.cpp#L644) · [`SimEsimVerification::Run`](../../card/esim/profile/euicc_profile.cpp) · component_integration · sim_test_target_host

- 业务与输入　Invalidate in-flight and queued sessions after Stop。Explicit feature and route snapshot with synthetic Card sessions
- 生产路径　SimEsimVerification::Run → SimEsimVerification::ProcessReady
- 替身　FakeCaLibrary supplies work and loader outcomes
- 断言　No old command reaches the symbol and the final handle closes exactly once
- 边界　Card Host only. External service, loader and real device integration remain open.
- 断点　[`SimEsimVerification::Run`](../../card/esim/profile/euicc_profile.cpp)

### `MigrationP54T01.PreservesCharacterizedBehavior`

[测试源码](../cases/target/migration/p5_4_t01_test.cpp#L300) · [`SimEsimProfileEvents::PublishEsimProfileChange`](../../card/esim/profile/euicc_profile.cpp) · component_integration · sim_test_target_host

- 业务与输入　Compare manager and file effects。Explicit feature and route snapshot with synthetic Card sessions
- 生产路径　SimEsimProfileEvents::PublishEsimProfileChange → SimEsimProfileEvents::Dispatch
- 替身　RecordingLocalFile rejects opens and records preference and recovery outputs
- 断言　Both queues, replay, CA outputs, dual result and preference
- 边界　Card Host only. External service, loader and real device integration remain open.
- 断点　[`SimEsimProfileEvents::PublishEsimProfileChange`](../../card/esim/profile/euicc_profile.cpp)

### `MigrationP54T01.ReplayAndReplacement`

[测试源码](../cases/target/migration/p5_4_t01_test.cpp#L430) · [`SimEsimProfileEvents::RegisterCoreNotify`](../../card/esim/profile/euicc_profile.cpp) · component_integration · sim_test_target_host

- 业务与输入　Order replay and reentrant updates。Explicit feature and route snapshot with synthetic Card sessions
- 生产路径　SimEsimProfileEvents::RegisterCoreNotify → SimEsimProfileEvents::Dispatch
- 替身　RecordingProfileEvents captures service posts
- 断言　A replacement recipient cannot receive a delivery intended for the retired registration
- 边界　Card Host only. External service, loader and real device integration remain open.
- 断点　[`SimEsimProfileEvents::RegisterCoreNotify`](../../card/esim/profile/euicc_profile.cpp)

### `MigrationP54T01.StopDuringProfileCallback`

[测试源码](../cases/target/migration/p5_4_t01_test.cpp#L382) · [`SimEsimProfileEvents::RegisterCoreNotify`](../../card/esim/profile/euicc_profile.cpp) · component_integration · sim_test_target_host

- 业务与输入　Seal notifications during a callback。Explicit feature and route snapshot with synthetic Card sessions
- 生产路径　SimEsimProfileEvents::RegisterCoreNotify → SimEsimProfileEvents::Dispatch
- 替身　RecordingProfileEvents captures service posts
- 断言　Pending posts retire on stop and the entered callback gates drain
- 边界　Card Host only. External service, loader and real device integration remain open.
- 断点　[`SimEsimProfileEvents::RegisterCoreNotify`](../../card/esim/profile/euicc_profile.cpp)

### `MigrationP54T01.SwapAndStopInFlight`

[测试源码](../cases/target/migration/p5_4_t01_test.cpp#L585) · [`SimEsimVerification::Run`](../../card/esim/profile/euicc_profile.cpp) · component_integration · sim_test_target_host

- 业务与输入　Replace a card during an actual binding call。Explicit feature and route snapshot with synthetic Card sessions
- 生产路径　SimEsimVerification::Run → SimEsimVerification::ProcessReady
- 替身　FakeCaLibrary supplies work and loader outcomes
- 断言　Stale result cannot overwrite a replacement and accepted neighbor completes before final close
- 边界　Card Host only. External service, loader and real device integration remain open.
- 断点　[`SimEsimVerification::Run`](../../card/esim/profile/euicc_profile.cpp)

### `MigrationP54T02.ExternalOwnersStayIndependent`

[测试源码](../cases/target/migration/p5_4_t02_test.cpp#L383) · [`SimEsimFileRoutes::Discover`](../../card/esim/esim_file_routes.cpp) · component_integration · sim_test_target_host

- 业务与输入　Vendor mapping and vSIM guards stay in primary selection during communication sharing。Sparse host catalog, active virtual endpoint and connected distributed peer
- 生产路径　SimEsimFileRoutes::Discover ⇢ SimEsimFileRoutes::CreateProfile ⇢ SimEuiccProfile::BeginChange
- 替身　FakeExternalServices supplies host endpoints and mapping replies, RecordingFileChannel rejects opens
- 断言　Missing, failed and successful vendor replies stay with Role and never change Card eligibility
- 边界　Real Card and Role decisions with synthetic host topology. No vendor ABI or Radio execution.
- 断点　[`SimEsimFileRoutes::Discover`](../../card/esim/esim_file_routes.cpp)

### `MigrationP54T02.LateGrantAfterRemoval`

[测试源码](../cases/target/migration/p5_4_t02_test.cpp#L496) · [`SimEuiccProfile::BeginChange`](../../card/esim/profile/euicc_profile.cpp) · component_integration · sim_test_target_host

- 业务与输入　Removal retires the original channel without handing ownership to an external retry。Accepted modem open before card replacement and stop
- 生产路径　SimEuiccProfile::BeginChange → SimEuiccChannel::OpenExclusive
- 替身　RecordingFileChannel holds the original reply until after stop
- 断言　Stale grant closes once and only the original device end can drain
- 边界　Controlled modem callbacks and service requests on Host.
- 断点　[`SimEuiccProfile::BeginChange`](../../card/esim/profile/euicc_profile.cpp)

### `MigrationP54T02.PreservesCharacterizedBehavior`

[测试源码](../cases/target/migration/p5_4_t02_test.cpp#L250) · [`SimEsimFileRoutes::Discover`](../../card/esim/esim_file_routes.cpp) · component_integration · sim_test_target_host

- 业务与输入　Service capability and the two manager file paths。One eligible, one unavailable and one advertised virtual endpoint
- 生产路径　SimEsimFileRoutes::Discover ⇢ SimEsimFileRoutes::CreateProfile ⇢ SimEuiccProfile::BeginChange
- 替身　Service probe, two RecordingFileChannel ports and RecordingProfileEffects
- 断言　Exact probes, early output preservation, dual result and preference between rejected opens
- 边界　Same Host inputs as Legacy, with external tasks and modem replies controlled by the test.
- 断点　[`SimEsimFileRoutes::Discover`](../../card/esim/esim_file_routes.cpp)

### `MigrationP54T02.ServiceFailureAndReplacement`

[测试源码](../cases/target/migration/p5_4_t02_test.cpp#L448) · [`SimEsimFileRoutes::Discover`](../../card/esim/esim_file_routes.cpp) · component_integration · sim_test_target_host

- 业务与输入　A failed service reply stays local to its slot and initialization。Missing, failing and recovered external capability probes
- 生产路径　SimEsimFileRoutes::Discover ⇢ SimEsimFileRoutes::CreateProfile ⇢ SimEuiccProfile::GetEsimPortIndex
- 替身　FakeExternalServices supplies product endpoints and a fallible capability probe
- 断言　Feature-off, unavailable endpoint and replaced session preserve the output and issue no command
- 边界　Host snapshot replacement without service discovery IPC or real profile download.
- 断点　[`SimEsimFileRoutes::Discover`](../../card/esim/esim_file_routes.cpp)

### `MigrationP54T02.ServiceOwnsRetry`

[测试源码](../cases/target/migration/p5_4_t02_test.cpp#L291) · [`SimEsimProfileEvents::PublishEsimProfileChange`](../../card/esim/profile/euicc_profile.cpp) · component_integration · sim_test_target_host

- 业务与输入　Service emits both notifications and explicitly elects each attempt。One available Card route and a listener registered for both events
- 生产路径　SimEsimProfileEvents::PublishEsimProfileChange → SimEsimProfileEvents::Dispatch
- 替身　RecordingServiceEvents, RecordingFileChannel and RecordingProfileEffects
- 断言　Each attempt has exactly one open and preference, no implicit retry or disable on end
- 边界　Host models the initiating external service. IPC and device timing are excluded.
- 断点　[`SimEsimProfileEvents::PublishEsimProfileChange`](../../card/esim/profile/euicc_profile.cpp)

### `MigrationP54T02.StopDuringExternalPost`

[测试源码](../cases/target/migration/p5_4_t02_test.cpp#L547) · [`SimEsimProfileEvents::PublishEsimProfileChange`](../../card/esim/profile/euicc_profile.cpp) · component_integration · sim_test_target_host

- 业务与输入　Service removal while the external observer still owns a callback frame。Registered start and end observer with a paused start delivery
- 生产路径　SimEsimProfileEvents::PublishEsimProfileChange → SimEsimProfileEvents::Dispatch
- 替身　RecordingServiceEvents pauses only the first service callback
- 断言　Stop discards the queued end, drain waits for callback exit, duplicate stop is safe
- 边界　Host thread and service observer without IPC.
- 断点　[`SimEsimProfileEvents::PublishEsimProfileChange`](../../card/esim/profile/euicc_profile.cpp)

### `MigrationP61T01.PreservesCharacterizedBehavior`

[测试源码](../cases/target/migration/p6_1_t01_test.cpp#L268) · [`CreateCoreSimModule`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　Target graph startup and caller-visible real SIM count。Host catalog and synchronous resource evidence supplied through existing Target ports
- 生产路径　CreateCoreSimModule → SimModule::InitializeResources ⇢ SimRealCountQuery::ReadForCaller
- 替身　Startup resource evidence provider and existing Store, Radio, Scheduler and output port models
- 断言　Failure stage, evidence reads, no device handoffs, graph release and seven count results
- 边界　Core/CMI publication, eSIM Feature, RIL/NetworkSearch extra initialization, EXT and IPC identity
- 断点　[`CreateCoreSimModule`](../../infrastructure/assembly/sim_module_factory.cpp)

### `MigrationP64T01.AccountCallbacks`

[测试源码](../cases/target/migration/p6_4_t01_test.cpp#L346) · [`SimAccountCallbackRegistry::Register`](../../infrastructure/compatibility/events/account_callback_registry.cpp) · component_integration · sim_test_target_host

- 业务与输入　Binder deduplication, remote death, repeated unregister and event admission after Stop。Two independent remote callback objects and a controlled platform death listener
- 生产路径　SimAccountCallbackRegistry::Register → SimLegacyOutputAdapter::NotifyOriginalAccountChanged → SimAccountCallbackRegistry::NotifySimAccountChanged → SimAccountCallbackRegistry::StopAcceptingAndDrain
- 替身　AccountCallbackTestDriver → FakeAccountNotificationHost
- 断言　Both trace observes matching operation results, callback counts and late report rejection
- 边界　Host delivery with controlled Binder death
- 断点　[`SimAccountCallbackRegistry::Register`](../../infrastructure/compatibility/events/account_callback_registry.cpp)

### `MigrationP64T01.DeathAndUnregisterDuringSnapshot`

[测试源码](../cases/target/migration/p6_4_t01_test.cpp#L625) · [`SimAccountCallbackRegistry::NotifySimAccountChanged`](../../infrastructure/compatibility/events/account_callback_registry.cpp) · component_integration · sim_test_target_host

- 业务与输入　Binder death and explicit removal during an admitted callback snapshot。Three registered callbacks with delivery paused in the first callback
- 生产路径　SimAccountCallbackRegistry::NotifySimAccountChanged → SimAccountCallbackRegistry::Unregister → SimAccountCallbackRegistry::StopAcceptingAndDrain
- 替身　FakeAccountNotificationHost; FakeRemoteAccountCallback
- 断言　Both removals complete during delivery and Stop waits for snapshot and Registry work to drain
- 边界　Host concurrency with controlled death delivery and a held callback
- 断点　[`SimAccountCallbackRegistry::NotifySimAccountChanged`](../../infrastructure/compatibility/events/account_callback_registry.cpp)

### `MigrationP64T01.RegistrationFailureAndSnapshot`

[测试源码](../cases/target/migration/p6_4_t01_test.cpp#L533) · [`SimAccountCallbackRegistry::NotifySimAccountChanged`](../../infrastructure/compatibility/events/account_callback_registry.cpp) · component_integration · sim_test_target_host

- 业务与输入　Binder allocation and attachment failures with snapshot-preserving unregister。Three wrappers for two Binder identities, with ordered injected platform failures
- 生产路径　SimAccountCallbackRegistry::NotifySimAccountChanged → SimAccountCallbackRegistry::Unregister
- 替身　FakeAccountNotificationHost; FakeRemoteAccountCallback
- 断言　Allocation failure leaves no record, attachment failure notifies, and unregister affects only later rounds
- 边界　Host attachment faults and reentrant callback delivery
- 断点　[`SimAccountCallbackRegistry::NotifySimAccountChanged`](../../infrastructure/compatibility/events/account_callback_registry.cpp)

### `MigrationP64T01.RoutesReplaysAndOrdersStateOutputs`

[测试源码](../cases/target/migration/p6_4_t01_test.cpp#L367) · [`SimLegacyNotifications::RegisterObserver`](../../infrastructure/compatibility/events/legacy_notifications.cpp) · component_integration · sim_test_target_host

- 业务与输入　Legacy radio routing, sparse slot boundaries, observer first frames and Registry reconnect。Two physical endpoints, a virtual endpoint and independently subscribed observers
- 生产路径　SimLegacyNotifications::RegisterObserver → SimLegacyNotifications::PublishStateTransition → SimLegacyNotifications::QueueRegistryReconnect → SimLegacyNotifications::DispatchNext
- 替身　RecordingNotificationHost; RecordingLegacyEventObserver
- 断言　Separate original event IDs, slot payloads, first frames and reconnect effects
- 边界　Observer enqueue and delivery with controlled Registry and EXT ports
- 断点　[`SimLegacyNotifications::RegisterObserver`](../../infrastructure/compatibility/events/legacy_notifications.cpp)

### `MigrationP64T01.SimLockReplaysLockedUntilStateChanges`

[测试源码](../cases/target/migration/p6_4_t01_test.cpp#L449) · [`SimLegacyNotifications::PublishStateTransition`](../../infrastructure/compatibility/events/legacy_notifications.cpp) · component_integration · sim_test_target_host

- 业务与输入　Legacy SIMLOCK delivery and locked-state first-frame lifetime。A known physical slot and one SIMLOCK observer registered before the transition
- 生产路径　SimLegacyNotifications::PublishStateTransition → SimLegacyNotifications::RegisterObserver → SimLegacyNotifications::DispatchNext
- 替身　RecordingNotificationHost; RecordingLegacyEventObserver
- 断言　SIMLOCK delivers zero once, late LOCKED receives the slot until the next unlocked state
- 边界　Owner-supplied SIMLOCK transition and first-frame delivery on the Legacy observer routes
- 断点　[`SimLegacyNotifications::PublishStateTransition`](../../infrastructure/compatibility/events/legacy_notifications.cpp)

### `MigrationP64T01.StatePublication`

[测试源码](../cases/target/migration/p6_4_t01_test.cpp#L325) · [`SimLegacyNotifications::PublishStateTransition`](../../infrastructure/compatibility/events/legacy_notifications.cpp) · component_integration · sim_test_target_host

- 业务与输入　Same-state Registry retry after an IPC connection error。Sparse provisioned slot, one state observer and a controlled Registry connection error
- 生产路径　SimLegacyNotifications::PublishStateTransition → SimLegacyNotifications::UpdateRegistry → SimLegacyNotifications::DispatchNext
- 替身　StatePublicationTestDriver → RecordingNotificationHost
- 断言　Both trace counts Registry, CES and state-observer effects for every original report
- 边界　Host Registry and CES outputs, with platform delivery gated separately
- 断点　[`SimLegacyNotifications::PublishStateTransition`](../../infrastructure/compatibility/events/legacy_notifications.cpp)

### `MigrationP64T01.StopDuringRegistration`

[测试源码](../cases/target/migration/p6_4_t01_test.cpp#L580) · [`SimAccountCallbackRegistry::StopAcceptingAndDrain`](../../infrastructure/compatibility/events/account_callback_registry.cpp) · component_integration · sim_test_target_host

- 业务与输入　Stop closes admission while an original death registration is still attaching。A deterministic platform attachment gate and a concurrent duplicate registration
- 生产路径　SimAccountCallbackRegistry::StopAcceptingAndDrain → SimAccountCallbackRegistry::Register
- 替身　FakeAccountNotificationHost; FakeRemoteAccountCallback
- 断言　Stop observes the attachment still active, denies racing registration and drains after attachment returns
- 边界　Deterministic Host interleaving with real registry mutex and platform handle ownership
- 断点　[`SimAccountCallbackRegistry::StopAcceptingAndDrain`](../../infrastructure/compatibility/events/account_callback_registry.cpp)

### `MigrationP64T01.UnregistersGlobalAccountLoadedWithUncatalogedSlot`

[测试源码](../cases/target/migration/p6_4_t01_test.cpp#L499) · [`SimLegacyNotifications::UnregisterObserver`](../../infrastructure/compatibility/events/legacy_notifications.cpp) · component_integration · sim_test_target_host

- 业务与输入　Legacy account-loaded observers unsubscribe from a global route regardless of slot。Two observers subscribe from distinct known physical slots
- 生产路径　SimLegacyNotifications::UnregisterObserver → SimLegacyNotifications::ReportAccountLoaded → SimLegacyNotifications::DispatchNext
- 替身　RecordingNotificationHost; RecordingLegacyEventObserver
- 断言　Unregister with an uncataloged slot removes only the specified observer from global delivery
- 边界　Global subscription identity and subsequent account-loaded observer delivery
- 断点　[`SimLegacyNotifications::UnregisterObserver`](../../infrastructure/compatibility/events/legacy_notifications.cpp)

### `MigrationP64T02.Config`

[测试源码](../cases/target/migration/p6_4_t02_test.cpp#L429) · [`SimServiceEvents::OnConfigEvent`](../../infrastructure/compatibility/events/service_events.cpp) · service_integration · sim_test_target_host

- 业务与输入　P6.4-T02 用户切换期间逐槽参数阻塞、更新解锁及统计原因。独立对象图，使用受控平台输入与返回时序
- 生产路径　SimServiceEvents::OnConfigEvent → 检查输出及后继事件
- 替身　Host 提供受控事件和观测值
- 断言　用户切换经已订阅文件触发加载，区分缓存、普通加载、无卡、错槽事件和未加载文件的参数与错误清理
- 边界　仅 Host，真实平台重启、设备和外部消费者另验
- 断点　[`SimServiceEvents::OnConfigEvent`](../../infrastructure/compatibility/events/service_events.cpp)

### `MigrationP64T02.Dump`

[测试源码](../cases/target/migration/p6_4_t02_test.cpp#L564) · [`SimLegacyDiagnostics::Dump`](../../infrastructure/compatibility/events/legacy_diagnostics.cpp) · service_integration · sim_test_target_host

- 业务与输入　P6.4-T02 帮助、耗时、有卡槽逐字段输出、空信号及标识省略。独立对象图，使用受控平台输入与返回时序
- 生产路径　SimLegacyDiagnostics::Dump → 检查输出及后继事件
- 替身　Host 提供受控事件和观测值
- 断言　核对无卡槽、UTF-8 名称和输出字段白名单
- 边界　仅 Host，真实平台重启、设备和外部消费者另验
- 断点　[`SimLegacyDiagnostics::Dump`](../../infrastructure/compatibility/events/legacy_diagnostics.cpp)

### `MigrationP64T02.FileResetIsolation`

[测试源码](../cases/target/migration/p6_4_t02_test.cpp#L462) · [`SimServiceEvents::OnFileReset`](../../infrastructure/compatibility/events/service_events.cpp) · service_integration · sim_test_target_host

- 业务与输入　P6.4-T02 文件复位与配置通知的边界。独立对象图，使用受控平台输入与返回时序
- 生产路径　SimServiceEvents::OnFileReset → 检查输出及后继事件
- 替身　Host 提供受控事件和观测值
- 断言　无观察者、未知槽和停止后无回执，错槽不清除错误，合法同槽更新才解除阻塞
- 边界　仅 Host，真实平台重启、设备和外部消费者另验
- 断点　[`SimServiceEvents::OnFileReset`](../../infrastructure/compatibility/events/service_events.cpp)

### `MigrationP64T02.Match`

[测试源码](../cases/target/migration/p6_4_t02_test.cpp#L525) · [`SimMatchStatistics::RecordStage`](../../infrastructure/compatibility/events/legacy_diagnostics.cpp) · service_integration · sim_test_target_host

- 业务与输入　P6.4-T02 SIM_MATCH 文件、阶段和失败位图、发送 OPC 后失败掩码及邻槽。独立对象图，使用受控平台输入与返回时序
- 生产路径　SimMatchStatistics::RecordStage → 检查输出及后继事件
- 替身　Host 提供受控事件和观测值
- 断言　核对成功和失败两种发送及掩码上界
- 边界　仅 Host，真实平台重启、设备和外部消费者另验
- 断点　[`SimMatchStatistics::RecordStage`](../../infrastructure/compatibility/events/legacy_diagnostics.cpp)

### `MigrationP64T02.OpKeyRoutes`

[测试源码](../cases/target/migration/p6_4_t02_test.cpp#L753) · [`SimServiceEvents::OnConfigEvent`](../../infrastructure/compatibility/events/service_events.cpp) · service_integration · sim_test_target_host

- 业务与输入　P6.4-T02 逐槽普通加载和缓存分支的失败边界。独立的 Monitor 实例与可控的配置输入
- 生产路径　SimServiceEvents::OnConfigEvent → 核对事件顺序及状态
- 替身　Host 按给定顺序交付事件
- 断言　缺少依赖保留更新参数，阻塞和错槽不写入，合法键值不依赖有卡检查
- 边界　仅 Host，实际系统时间与产品 Owner 接线另验
- 断点　[`SimServiceEvents::OnConfigEvent`](../../infrastructure/compatibility/events/service_events.cpp)

### `MigrationP64T02.PrivateFilesAndUnknownDumpEnums`

[测试源码](../cases/target/migration/p6_4_t02_test.cpp#L877) · [`SimMatchStatistics::RecordFile`](../../infrastructure/compatibility/events/legacy_diagnostics.cpp) · service_integration · sim_test_target_host

- 业务与输入　P6.4-T02 私有字段、长名称、空信号与未知枚举。独立对象图，使用受控平台输入与返回时序
- 生产路径　SimMatchStatistics::RecordFile → 检查输出及后继事件
- 替身　Host 提供受控事件和观测值
- 断言　只记私有字段位，未知枚举文本为空，零信号保留
- 边界　仅 Host，真实平台重启、设备和外部消费者另验
- 断点　[`SimMatchStatistics::RecordFile`](../../infrastructure/compatibility/events/legacy_diagnostics.cpp)

### `MigrationP64T02.Provider`

[测试源码](../cases/target/migration/p6_4_t02_test.cpp#L173) · [`SimServiceEvents::ProviderRoute`](../../infrastructure/compatibility/events/service_events.cpp) · service_integration · sim_test_target_host

- 业务与输入　P6.4-T02 创建 URI、等待参数、业务 URI 与 OPKEY 创建失败标志。独立对象图，使用受控平台输入与返回时序
- 生产路径　SimServiceEvents::ProviderRoute → 检查输出及后继事件
- 替身　Host 提供受控事件和观测值
- 断言　用户切换不得改写创建 URI 或污染业务路径
- 边界　仅 Host，真实平台重启、设备和外部消费者另验
- 断点　[`SimServiceEvents::ProviderRoute`](../../infrastructure/compatibility/events/service_events.cpp)

### `MigrationP64T02.RecheckBudgetAndPermission`

[测试源码](../cases/target/migration/p6_4_t02_test.cpp#L599) · [`SimServiceEvents::OnDataShareReady`](../../infrastructure/compatibility/events/service_events.cpp) · service_integration · sim_test_target_host

- 业务与输入　P6.4-T02 校验发布方权限与注册重试上限。独立对象图，使用受控平台输入与返回时序
- 生产路径　SimServiceEvents::OnDataShareReady → 检查输出及后继事件
- 替身　Host 提供受控事件和观测值
- 断言　拒绝未授权事件，三次失败后等新的合法事件再尝试
- 边界　仅 Host，真实平台重启、设备和外部消费者另验
- 断点　[`SimServiceEvents::OnDataShareReady`](../../infrastructure/compatibility/events/service_events.cpp)

### `MigrationP64T02.ReplacedTimers`

[测试源码](../cases/target/migration/p6_4_t02_test.cpp#L708) · [`SimServiceEvents::OnDelayedOpKeyCheck`](../../infrastructure/compatibility/events/service_events.cpp) · service_integration · sim_test_target_host

- 业务与输入　P6.4-T02 延迟检查与注册重试交错。独立的 Monitor 实例与可控的配置输入
- 生产路径　SimServiceEvents::OnDelayedOpKeyCheck → 核对事件顺序及状态
- 替身　Host 按给定顺序交付事件
- 断言　同一实例的旧定时器不得消费替换后的重试，CES 移除保留已排队检查
- 边界　仅 Host，实际系统时间与产品 Owner 接线另验
- 断点　[`SimServiceEvents::OnDelayedOpKeyCheck`](../../infrastructure/compatibility/events/service_events.cpp)

### `MigrationP64T02.SparseDiagnosticsAndConcurrentStop`

[测试源码](../cases/target/migration/p6_4_t02_test.cpp#L813) · [`SimServiceEvents::Stop`](../../infrastructure/compatibility/events/service_events.cpp) · service_integration · sim_test_target_host

- 业务与输入　P6.4-T02 六个稀疏槽中并发上报并在关闭后返回旧读。独立对象图，使用受控平台输入与返回时序
- 生产路径　SimServiceEvents::Stop → 检查输出及后继事件
- 替身　Host 提供受控事件和观测值
- 断言　封口后无重新订阅，原读不可发布，位图只影响指定槽
- 边界　仅 Host，真实平台重启、设备和外部消费者另验
- 断点　[`SimServiceEvents::Stop`](../../infrastructure/compatibility/events/service_events.cpp)

### `MigrationP64T02.Subscriptions`

[测试源码](../cases/target/migration/p6_4_t02_test.cpp#L51) · [`SimServiceEvents::OnAbility`](../../infrastructure/compatibility/events/service_events.cpp) · service_integration · sim_test_target_host

- 业务与输入　P6.4-T02 双 SA 订阅、重复就绪、Registry 移除及 CES 撤销与恢复后的存量监听。独立对象图，使用受控平台输入与返回时序
- 生产路径　SimServiceEvents::OnAbility → 检查输出及后继事件
- 替身　Host 提供受控事件和观测值
- 断言　无 ready 时延迟重查，移除后双撤销且不补发通知
- 边界　仅 Host，真实平台重启、设备和外部消费者另验
- 断点　[`SimServiceEvents::OnAbility`](../../infrastructure/compatibility/events/service_events.cpp)

### `MigrationP64T02.SwitchRetiresBothViewsAndRoles`

[测试源码](../cases/target/migration/p6_4_t02_test.cpp#L653) · [`SimServiceEvents::FilterRead`](../../infrastructure/compatibility/events/service_events.cpp) · service_integration · sim_test_target_host

- 业务与输入　P6.4-T02 双视图取票后切换来源并返回原用户。独立对象图，使用受控平台输入与返回时序
- 生产路径　SimServiceEvents::FilterRead → 检查输出及后继事件
- 替身　Host 提供受控事件和观测值
- 断言　原读失效且角色不变，另一视图保持新值
- 边界　仅 Host，真实平台重启、设备和外部消费者另验
- 断点　[`SimServiceEvents::FilterRead`](../../infrastructure/compatibility/events/service_events.cpp)

### `MigrationP64T02.Users`

[测试源码](../cases/target/migration/p6_4_t02_test.cpp#L116) · [`SimServiceEvents::OnUserSwitched`](../../infrastructure/compatibility/events/service_events.cpp) · service_integration · sim_test_target_host

- 业务与输入　P6.4-T02 就绪前用户、失败重试替换、用户 0、100、-1 及非主用户轮换的实际重载次数。独立对象图，使用受控平台输入与返回时序
- 生产路径　SimServiceEvents::OnUserSwitched → 检查输出及后继事件
- 替身　Host 提供受控事件和观测值
- 断言　区分检查条件和用户记录条件，核对重试对卡状态的影响
- 边界　仅 Host，真实平台重启、设备和外部消费者另验
- 断点　[`SimServiceEvents::OnUserSwitched`](../../infrastructure/compatibility/events/service_events.cpp)

### `MigrationP65T01.EarlyDeliveryAndLateEvidenceSettleOriginalTicketWithoutWakingNextCommand`

[测试源码](../cases/target/migration/p6_5_t01_test.cpp#L669) · [`SimRuntimeOperationStore::AcceptLateEvidence`](../../infrastructure/request/runtime_operation_store.cpp) · component_integration · sim_test_target_host

- 业务与输入　P6.5-T01 早回保留结果与晚回仅结算原票不唤醒后一命令（LD-20 Target 契约）。使用两个独立 SimLegacyCompletion 等待槽与 SimRuntimeOperationStore 构造超时后继请求交错
- 生产路径　SimRuntimeOperationStore::AcceptLateEvidence → SimRuntimeOperationStore::AdvanceReconciliationStep → SimRuntimeOperationStore::ReadLateEvidence → SimRuntimeOperationStore::RetireAfterEvidenceRetention → SimLegacyCompletion::CompleteLegacyInt → SimLegacyCompletion::TakeRoleResult
- 替身　FakeControllablePrimaryWaitPort → SimLegacyPrimaryWaitPort；RecordingPrimaryHostPort → SimLegacyPrimaryHostPort；RecordingFallbackIntCompletionPort → SimLegacyIntCompletionPort
- 断言　早回在 AwaitPrimaryResult 前交付仍可取回且不丢通知；命令 1 超时后的晚回仅结算原票与 AdvanceReconciliationStep，绝不唤醒阻塞中的命令 2
- 边界　受控 Host WaitPort 多线程验证 LD-20 晚回隔离；真实 Binder 回调归 P7.3
- 断点　[`SimRuntimeOperationStore::AcceptLateEvidence`](../../infrastructure/request/runtime_operation_store.cpp) → [`SimRuntimeOperationStore::AdvanceReconciliationStep`](../../infrastructure/request/runtime_operation_store.cpp) → [`SimLegacyCompletion::CompleteLegacyInt`](../../infrastructure/compatibility/events/legacy_completion.cpp)

### `MigrationP65T01.PinAndPukUnlockWaitTwentySeconds`

[测试源码](../cases/target/migration/p6_5_t01_test.cpp#L2256) · [`SimModule::UnlockPin`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　P6.5-T01 真实 PIN 和 PUK 入口的等待期限与 Legacy 一致（SIM-058，LD-35）。真实 SimModule 对象图 + 两卡域目录，两张卡都为 PIN 锁定；PIN 设备替身只记录命令；调度替身的时钟由测试每次推进 100 ms
- 生产路径　SimModule::UnlockPin → SimPinUnlockRuntime::UnlockCard → SimPinUnlockRuntime::StartWait → SimCardCommandTransport::Submit ⇢ 到期：SimPinUnlockRuntime::AcceptScheduledProtocolRetry → SimCardCommandTransport::AcceptEvidence → SimLegacyCompletion::CompletePin
- 替身　RecordingPinIoPort → SimPinIoPort；RecordingPinEntryHostPort → SimLegacyPinHostPort；FakePinWaitSchedulerPort → SimRetrySchedulerPort
- 断言　一张卡的 UnlockPin 和另一张卡的 UnlockPuk 都在 20 s 时得到超时失败；两条命令晚到的成功应答不解锁卡，也不成为下一条命令的结果；下一条命令得到自己的 incorrect、remain=2
- 边界　六行全部双端断言，Target 用虚拟时钟；Legacy 侧由 RealSimPrimary.MigrationP65T01PinAndPukUnlockWaitTwentySeconds 按真实时间测得；原生 IPC 与真机 Modem 另行取证
- 断点　[`SimModule::UnlockPin`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimPinUnlockRuntime::ExpireWait`](../../card/security/pin_unlock_runtime.cpp)

### `MigrationP65T01.PinEntryEndDuringTheHandoffWaitsForItsReturn`

[测试源码](../cases/target/migration/p6_5_t01_test.cpp#L2103) · [`SimModule::UnlockPin`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　P6.5-T01 真实 PIN 入口的等待期限 / End During The Handoff Waits For Its Return（SIM-058，LD-35）。真实 SimModule 对象图 + 两卡域目录；PIN 设备替身只记录命令；调度替身的时钟由测试推进；平台接收命令期间等待到期
- 生产路径　SimModule::UnlockPin → SimPinUnlockRuntime::UnlockCard → SimPinUnlockRuntime::StartWait → SimCardCommandTransport::Submit ⇢ 到期：SimPinUnlockRuntime::AcceptScheduledProtocolRetry → SimCardCommandTransport::AcceptEvidence → SimLegacyCompletion::CompletePin
- 替身　RecordingPinIoPort → SimPinIoPort；RecordingPinEntryHostPort → SimLegacyPinHostPort；FakePinWaitSchedulerPort → SimRetrySchedulerPort
- 断言　接收命令期间到期时，返回后交付一次超时；同时已有设备应答时只交付该应答
- 边界　虚拟时钟只证明期限和回执归属；真实调度器的时延、原生 IPC 与真机 Modem 另行取证
- 断点　[`SimModule::UnlockPin`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimPinUnlockRuntime::FinishSubmission`](../../card/security/pin_unlock_runtime.cpp)

### `MigrationP65T01.PinEntryPukWaitsAsLongAsPin`

[测试源码](../cases/target/migration/p6_5_t01_test.cpp#L1630) · [`SimModule::UnlockPuk`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　P6.5-T01 真实 PIN 入口的等待期限 / Puk Waits As Long As Pin（SIM-058，LD-35）。真实 SimModule 对象图 + 两卡域目录；PIN 设备替身只记录命令；调度替身的时钟由测试推进
- 生产路径　SimModule::UnlockPuk → SimPinUnlockRuntime::UnlockCard → SimPinUnlockRuntime::StartWait → SimCardCommandTransport::Submit ⇢ 到期：SimPinUnlockRuntime::AcceptScheduledProtocolRetry → SimCardCommandTransport::AcceptEvidence → SimLegacyCompletion::CompletePin
- 替身　RecordingPinIoPort → SimPinIoPort；RecordingPinEntryHostPort → SimLegacyPinHostPort；FakePinWaitSchedulerPort → SimRetrySchedulerPort
- 断言　PUK 解锁在 19,999 ms 时没有结果，满 20 s 时原调用者得到一次超时失败；带核实状态的晚回只结清命令，不通知、不缓存 PIN
- 边界　虚拟时钟只证明期限和回执归属；真实调度器的时延、原生 IPC 与真机 Modem 另行取证
- 断点　[`SimModule::UnlockPuk`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimPinUnlockRuntime::ExpireWait`](../../card/security/pin_unlock_runtime.cpp)

### `MigrationP65T01.PinEntryRefusedWaitSendsNoCommand`

[测试源码](../cases/target/migration/p6_5_t01_test.cpp#L1964) · [`SimModule::UnlockPin`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　P6.5-T01 真实 PIN 入口的等待期限 / Refused Wait Sends No Command（SIM-058，LD-35）。真实 SimModule 对象图 + 两卡域目录；PIN 设备替身只记录命令；调度替身的时钟由测试推进；调度替身拒绝登记
- 生产路径　SimModule::UnlockPin → SimPinUnlockRuntime::UnlockCard → SimPinUnlockRuntime::StartWait → SimCardCommandTransport::Submit ⇢ 到期：SimPinUnlockRuntime::AcceptScheduledProtocolRetry → SimCardCommandTransport::AcceptEvidence → SimLegacyCompletion::CompletePin
- 替身　RecordingPinIoPort → SimPinIoPort；RecordingPinEntryHostPort → SimLegacyPinHostPort；FakePinWaitSchedulerPort → SimRetrySchedulerPort
- 断言　调度拒绝时设备收不到命令，原调用者得到一次失败；卡域没有占用，恢复后可再次解锁
- 边界　虚拟时钟只证明期限和回执归属；真实调度器的时延、原生 IPC 与真机 Modem 另行取证
- 断点　[`SimModule::UnlockPin`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimPinUnlockRuntime::StartWait`](../../card/security/pin_unlock_runtime.cpp)

### `MigrationP65T01.PinEntryReplacedCardKeepsItsOwnState`

[测试源码](../cases/target/migration/p6_5_t01_test.cpp#L1665) · [`SimModule::UnlockPin`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　P6.5-T01 真实 PIN 入口的等待期限 / Replaced Card Keeps Its Own State（SIM-058，LD-35）。真实 SimModule 对象图 + 两卡域目录；PIN 设备替身只记录命令；调度替身的时钟由测试推进；等待期间换卡
- 生产路径　SimModule::UnlockPin → SimPinUnlockRuntime::UnlockCard → SimPinUnlockRuntime::StartWait → SimCardCommandTransport::Submit ⇢ 到期：SimPinUnlockRuntime::AcceptScheduledProtocolRetry → SimCardCommandTransport::AcceptEvidence → SimLegacyCompletion::CompletePin
- 替身　RecordingPinIoPort → SimPinIoPort；RecordingPinEntryHostPort → SimLegacyPinHostPort；FakePinWaitSchedulerPort → SimRetrySchedulerPort
- 断言　换卡后原调用者仍在满 20 s 时得到一次超时失败；旧票据的晚回只结清原命令，新卡保持 Locked
- 边界　虚拟时钟只证明期限和回执归属；真实调度器的时延、原生 IPC 与真机 Modem 另行取证
- 断点　[`SimModule::UnlockPin`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimPinUnlockRuntime::AcceptScheduledProtocolRetry`](../../card/security/pin_unlock_runtime.cpp)

### `MigrationP65T01.PinEntryReplyAndEndOnTwoThreadsGiveOneResult`

[测试源码](../cases/target/migration/p6_5_t01_test.cpp#L2141) · [`SimModule::UnlockPin`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　P6.5-T01 真实 PIN 入口的等待期限 / Reply And End On Two Threads Give One Result（SIM-058，LD-35）。真实 SimModule 对象图 + 两卡域目录；PIN 设备替身只记录命令；调度替身的时钟由测试推进；应答与到期来自两个线程
- 生产路径　SimModule::UnlockPin → SimPinUnlockRuntime::UnlockCard → SimPinUnlockRuntime::StartWait → SimCardCommandTransport::Submit ⇢ 到期：SimPinUnlockRuntime::AcceptScheduledProtocolRetry → SimCardCommandTransport::AcceptEvidence → SimLegacyCompletion::CompletePin
- 替身　RecordingPinIoPort → SimPinIoPort；RecordingPinEntryHostPort → SimLegacyPinHostPort；FakePinWaitSchedulerPort → SimRetrySchedulerPort
- 断言　200 轮中应答与到期同时发生，每个调用者恰好得到一个结果，命令都能结清，最后 Drained
- 边界　虚拟时钟只证明期限和回执归属；真实调度器的时延、原生 IPC 与真机 Modem 另行取证
- 断点　[`SimModule::UnlockPin`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimPinUnlockRuntime::AcceptScheduledProtocolRetry`](../../card/security/pin_unlock_runtime.cpp)

### `MigrationP65T01.PinEntryReplyBeforeTheEndReachesTheCallerOnce`

[测试源码](../cases/target/migration/p6_5_t01_test.cpp#L1583) · [`SimModule::UnlockPin`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　P6.5-T01 真实 PIN 入口的等待期限 / Reply Before The End Reaches The Caller Once（SIM-058，LD-35）。真实 SimModule 对象图 + 两卡域目录；PIN 设备替身只记录命令；调度替身的时钟由测试推进
- 生产路径　SimModule::UnlockPin → SimPinUnlockRuntime::UnlockCard → SimPinUnlockRuntime::StartWait → SimCardCommandTransport::Submit ⇢ 到期：SimPinUnlockRuntime::AcceptScheduledProtocolRetry → SimCardCommandTransport::AcceptEvidence → SimLegacyCompletion::CompletePin
- 替身　RecordingPinIoPort → SimPinIoPort；RecordingPinEntryHostPort → SimLegacyPinHostPort；FakePinWaitSchedulerPort → SimRetrySchedulerPort
- 断言　到期事件带原请求和尝试号；19,999 ms 时的应答原样交付（incorrect、remain=7）；等待随之取消，取消后仍到达的到期事件不被采用，满 20 s 后没有第二个结果；同卡域可再次解锁
- 边界　虚拟时钟只证明期限和回执归属；真实调度器的时延、原生 IPC 与真机 Modem 另行取证
- 断点　[`SimModule::UnlockPin`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimPinUnlockRuntime::CancelWait`](../../card/security/pin_unlock_runtime.cpp)

### `MigrationP65T01.PinEntryRequestWaitReceiptIsolation`

[测试源码](../cases/target/migration/p6_5_t01_test.cpp#L2558) · [`SimModule::UnlockPin`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　P6.5-T01 真实 PIN 入口的等待、晚回与重复回包隔离（SIM-058.REQUEST-WAIT-RECEIPT-ISOLATION，LD-35）。真实 SimModule 对象图 + 两卡域目录；PIN 设备替身只记录命令、由测试显式投递回执；PIN 宿主替身把入口任务排队后逐步执行
- 生产路径　SimModule::UnlockPin → SimPinUnlockRuntime::UnlockCard → SimCardCommandTransport::Submit → SimResourceBarrier::Acquire → SimCardCommandTransport::AcceptEvidence → SimPinUnlockRuntime::AcceptReply → SimLegacyCompletion::CompletePin → SimLegacyPinHostPort::TransferOriginalPinResult
- 替身　RecordingPinIoPort → SimPinIoPort；RecordingPinEntryHostPort → SimLegacyPinHostPort；RecordingPrimaryHostPort → SimLegacyPrimaryHostPort；FakeBlackBox* 平台端口
- 断言　同步回包只交付原调用者一次且标签 incorrect、remain=2；会话作废后旧票据回包只结清原命令、原调用者得到失败且当前卡保持 Locked；未答命令满 20 s 时原调用者得到一次超时失败，此前没有结果；重复与晚回包被拒且不唤醒在途命令；Stop 排空后新命令被拒
- 边界　十行全部双端断言，Target 用虚拟时钟观察期限；Legacy 侧对照由 RealSimPrimary.RequestWaitAndReceiptIsolation 承担
- 断点　[`SimModule::UnlockPin`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimPinUnlockRuntime::AcceptReply`](../../card/security/pin_unlock_runtime.cpp) → [`SimCardCommandTransport::AcceptEvidence`](../../card/runtime/card_command_transport.cpp)

### `MigrationP65T01.PinEntryStopAndEndOnTwoThreadsGiveOneResult`

[测试源码](../cases/target/migration/p6_5_t01_test.cpp#L1924) · [`SimModule::StopAcceptingAndDrain`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　P6.5-T01 停止时仍在等待的 PIN 调用者 / Stop And End On Two Threads Give One Result（SIM-058，LD-35）。真实 SimModule 对象图 + 两卡域目录；PIN 设备替身只记录命令；调度替身的时钟由测试推进；停止线程与到期线程同时运行，重复 200 轮
- 生产路径　SimModule::StopAcceptingAndDrain → SimPinUnlockRuntime::HasWaitingCaller → SimPrimaryHostLifecycle::ObserveClose → SimPrimaryHostLifecycle::SealGates
- 替身　RecordingPinIoPort → SimPinIoPort；RecordingPinEntryHostPort → SimLegacyPinHostPort；FakePinWaitSchedulerPort → SimRetrySchedulerPort
- 断言　每轮原调用者恰好得到一次超时失败；命令结清后停止能够 Drained
- 边界　虚拟时钟只证明停止与等待的先后；真实调度器的时延、原生 IPC、真机 Modem 与产品停止入口另行取证
- 断点　[`SimModule::StopAcceptingAndDrain`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimPinUnlockRuntime::HasWaitingCaller`](../../card/security/pin_unlock_runtime.cpp)

### `MigrationP65T01.PinEntryStopCancelsAssignmentWorkOnly`

[测试源码](../cases/target/migration/p6_5_t01_test.cpp#L1855) · [`SimModule::StopAcceptingAndDrain`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　P6.5-T01 停止时仍在等待的 PIN 调用者 / Stop Cancels Assignment Work Only（SIM-058，LD-35）。真实 SimModule 对象图 + 两卡域目录；PIN 设备替身只记录命令；调度替身中另有一项属于 Assignment 的到期任务，由测试登记
- 生产路径　SimModule::StopAcceptingAndDrain → SimPrimaryHostLifecycle::ObserveClose → SimPrimaryHostLifecycle::PostOwnerSeal → SimPrimaryHostLifecycle::SealOnOwnerThread → SimAssignmentService::StopAcceptingAndObserveScheduledRetries
- 替身　RecordingPinIoPort → SimPinIoPort；RecordingPinEntryHostPort → SimLegacyPinHostPort；FakePinWaitSchedulerPort → SimRetrySchedulerPort
- 断言　首次停止取消 Assignment 的任务，PIN 等待仍在；PIN 调用者之后按期得到超时；命令结清后 Drained
- 边界　Assignment 的任务由测试直接登记，只证明取消按 Owner 区分；真实主卡切换的重试与期限由各自用例覆盖
- 断点　[`SimModule::StopAcceptingAndDrain`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimPrimaryHostLifecycle::SealOnOwnerThread`](../../infrastructure/assembly/primary_host_lifecycle.cpp)

### `MigrationP65T01.PinEntryStopEndsTheWaitAfterTwentySeconds`

[测试源码](../cases/target/migration/p6_5_t01_test.cpp#L1730) · [`SimModule::StopAcceptingAndDrain`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　P6.5-T01 停止时仍在等待的 PIN 调用者 / Stop Ends The Wait After Twenty Seconds（SIM-058，LD-35）。真实 SimModule 对象图 + 两卡域目录；PIN 设备替身只记录命令；调度替身的时钟由测试推进；停止后设备一直不应答，每次推进时钟后宿主都再次请求停止
- 生产路径　SimModule::StopAcceptingAndDrain → SimPinUnlockRuntime::HasWaitingCaller → SimPrimaryHostLifecycle::ObserveClose → SimPrimaryHostLifecycle::SealGates
- 替身　RecordingPinIoPort → SimPinIoPort；RecordingPinEntryHostPort → SimLegacyPinHostPort；FakePinWaitSchedulerPort → SimRetrySchedulerPort
- 断言　满 20 s 前没有结果；满 20 s 时原调用者得到一次超时失败；此后停止封闭调度，仍报告 DeviceEffectsUnresolved；未核实的晚回被拒，核实的收据结清命令后 Drained，没有第二个结果
- 边界　虚拟时钟只证明停止与等待的先后；真实调度器的时延、原生 IPC、真机 Modem 与产品停止入口另行取证
- 断点　[`SimModule::StopAcceptingAndDrain`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimPrimaryHostLifecycle::SealGates`](../../infrastructure/assembly/primary_host_lifecycle.cpp) → [`SimPinUnlockRuntime::AcceptScheduledProtocolRetry`](../../card/security/pin_unlock_runtime.cpp)

### `MigrationP65T01.PinEntryStopKeepsTheWaitAndTheReply`

[测试源码](../cases/target/migration/p6_5_t01_test.cpp#L1697) · [`SimModule::StopAcceptingAndDrain`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　P6.5-T01 停止时仍在等待的 PIN 调用者 / Stop Keeps The Wait And The Reply（SIM-058，LD-35）。真实 SimModule 对象图 + 两卡域目录；PIN 设备替身只记录命令；调度替身的时钟由测试推进；停止时命令未应答
- 生产路径　SimModule::StopAcceptingAndDrain → SimPinUnlockRuntime::HasWaitingCaller → SimPrimaryHostLifecycle::ObserveClose → SimPrimaryHostLifecycle::SealGates
- 替身　RecordingPinIoPort → SimPinIoPort；RecordingPinEntryHostPort → SimLegacyPinHostPort；FakePinWaitSchedulerPort → SimRetrySchedulerPort
- 断言　首次停止报告 DeviceEffectsUnresolved，等待仍在；原设备应答原样交付一次并取消等待；下一次停止才封闭调度并 Drained
- 边界　虚拟时钟只证明停止与等待的先后；真实调度器的时延、原生 IPC、真机 Modem 与产品停止入口另行取证
- 断点　[`SimModule::StopAcceptingAndDrain`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimPrimaryHostLifecycle::SealGates`](../../infrastructure/assembly/primary_host_lifecycle.cpp)

### `MigrationP65T01.PinEntryStopKeepsTheWaitOfPukAlone`

[测试源码](../cases/target/migration/p6_5_t01_test.cpp#L1772) · [`SimModule::StopAcceptingAndDrain`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　P6.5-T01 停止时仍在等待的 PIN 调用者 / Stop Keeps The Wait Of Puk Alone（SIM-058，LD-35）。真实 SimModule 对象图 + 两卡域目录；PIN 设备替身只记录命令；调度替身的时钟由测试推进；停止时只有一个 UnlockPuk 调用者在等待，设备一直不应答
- 生产路径　SimModule::StopAcceptingAndDrain → SimPinUnlockRuntime::HasWaitingCaller → SimPrimaryHostLifecycle::ObserveClose → SimPrimaryHostLifecycle::SealGates
- 替身　RecordingPinIoPort → SimPinIoPort；RecordingPinEntryHostPort → SimLegacyPinHostPort；FakePinWaitSchedulerPort → SimRetrySchedulerPort
- 断言　首次停止报告 DeviceEffectsUnresolved，等待和调度都保留；19,999 ms 时没有结果，满 20 s 时原调用者得到一次超时失败；核实的收据结清命令后 Drained，没有第二个结果
- 边界　虚拟时钟只证明停止与等待的先后；真实调度器的时延、原生 IPC、真机 Modem 与产品停止入口另行取证
- 断点　[`SimModule::StopAcceptingAndDrain`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimPinUnlockRuntime::HasWaitingCaller`](../../card/security/pin_unlock_runtime.cpp)

### `MigrationP65T01.PinEntryStopSealsTheSchedulerAfterTheLastCaller`

[测试源码](../cases/target/migration/p6_5_t01_test.cpp#L1808) · [`SimModule::StopAcceptingAndDrain`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　P6.5-T01 停止时仍在等待的 PIN 调用者 / Stop Seals The Scheduler After The Last Caller（SIM-058，LD-35）。真实 SimModule 对象图 + 两卡域目录；PIN 设备替身只记录命令；调度替身的时钟由测试推进；两张卡各有一条命令，先后相差 1 s；停止后又有新调用
- 生产路径　SimModule::StopAcceptingAndDrain → SimPinUnlockRuntime::HasWaitingCaller → SimPrimaryHostLifecycle::ObserveClose → SimPrimaryHostLifecycle::SealGates
- 替身　RecordingPinIoPort → SimPinIoPort；RecordingPinEntryHostPort → SimLegacyPinHostPort；FakePinWaitSchedulerPort → SimRetrySchedulerPort
- 断言　停止后新的 UnlockPin 和 UnlockPuk 被拒，设备没有收到命令；第一个调用者到期后调度仍开放，第二个调用者按自己的期限到期；之后调度封闭
- 边界　虚拟时钟只证明停止与等待的先后；真实调度器的时延、原生 IPC、真机 Modem 与产品停止入口另行取证
- 断点　[`SimModule::StopAcceptingAndDrain`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimPrimaryHostLifecycle::SealGates`](../../infrastructure/assembly/primary_host_lifecycle.cpp)

### `MigrationP65T01.PinEntryStopWithoutCallerSealsAtOnce`

[测试源码](../cases/target/migration/p6_5_t01_test.cpp#L1890) · [`SimModule::StopAcceptingAndDrain`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　P6.5-T01 停止时仍在等待的 PIN 调用者 / Stop Without Caller Seals At Once（SIM-058，LD-35）。真实 SimModule 对象图 + 两卡域目录；PIN 设备替身只记录命令；调度替身的时钟由测试推进；停止时没有调用者等待：一次没有命令，一次命令已超时但设备仍未应答
- 生产路径　SimModule::StopAcceptingAndDrain → SimPinUnlockRuntime::HasWaitingCaller → SimPrimaryHostLifecycle::ObserveClose → SimPrimaryHostLifecycle::SealGates
- 替身　RecordingPinIoPort → SimPinIoPort；RecordingPinEntryHostPort → SimLegacyPinHostPort；FakePinWaitSchedulerPort → SimRetrySchedulerPort
- 断言　两种情形下首次停止都立即封闭调度；没有命令时 Drained，命令未结清时 DeviceEffectsUnresolved
- 边界　虚拟时钟只证明停止与等待的先后；真实调度器的时延、原生 IPC、真机 Modem 与产品停止入口另行取证
- 断点　[`SimModule::StopAcceptingAndDrain`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimPrimaryHostLifecycle::SealGates`](../../infrastructure/assembly/primary_host_lifecycle.cpp)

### `MigrationP65T01.PinEntryUnboundWaitSendsNoCommand`

[测试源码](../cases/target/migration/p6_5_t01_test.cpp#L2000) · [`SimPinUnlockRuntime::Unlock`](../../card/security/pin_unlock_runtime.cpp) · component_integration · sim_test_target_host

- 业务与输入　P6.5-T01 真实 PIN 入口的等待期限 / Unbound Wait Sends No Command（SIM-058，LD-35）。独立装配 SimPinUnlockRuntime，未调用 BindWaitSink；卡应用已观察，卡域可用
- 生产路径　SimPinUnlockRuntime::Unlock → SimPinUnlockRuntime::UnlockCard → SimPinUnlockRuntime::StartWait ⇢ 未下发：SimCardCommandTransport::Submit → SimLegacyCompletion::CompletePin
- 替身　RecordingPinIoPort → SimPinIoPort；RecordingPinEntryHostPort → SimLegacyPinHostPort；FakePinWaitSchedulerPort → SimRetrySchedulerPort
- 断言　设备收不到命令，调度器没有等待，原调用者得到一次失败，运输层没有遗留命令
- 边界　虚拟时钟只证明期限和回执归属；真实调度器的时延、原生 IPC 与真机 Modem 另行取证
- 断点　[`SimPinUnlockRuntime::Unlock`](../../card/security/pin_unlock_runtime.cpp) → [`SimPinUnlockRuntime::StartWait`](../../card/security/pin_unlock_runtime.cpp)

### `MigrationP65T01.PinEntryWaitUnitLateReplyAndDuplicateReplyThroughRealEntry`

[测试源码](../cases/target/migration/p6_5_t01_test.cpp#L1420) · [`SimModule::UnlockPin`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　P6.5-T01 真实 PIN 入口的等待单位、晚回与重复回包隔离（SIM-058.REQUEST-WAIT-RECEIPT-ISOLATION，LD-20）。真实 SimModule 对象图 + 两卡域目录；PIN 设备替身只记录命令、由测试显式投递回执；PIN 宿主替身把入口任务排队后逐步执行
- 生产路径　SimModule::UnlockPin → SimPinUnlockRuntime::UnlockCard → SimCardCommandTransport::Submit → SimResourceBarrier::Acquire → SimCardCommandTransport::AcceptEvidence → SimPinUnlockRuntime::AcceptReply → SimLegacyCompletion::CompletePin → SimLegacyPinHostPort::TransferOriginalPinResult
- 替身　RecordingPinIoPort → SimPinIoPort；RecordingPinEntryHostPort → SimLegacyPinHostPort；RecordingPrimaryHostPort → SimLegacyPrimaryHostPort；FakeBlackBoxScheduler、FakeBlackBoxRadioPlatformPort、FakeBlackBoxAccountStore、RecordingBlackBoxOutputPort、RecordingBlackBoxCompletionPort
- 断言　未答命令 19,999 ms 内不交付，满 20 s 时原调用者得到一次超时失败，卡保持 Locked；同卡域第二条命令被资源准入拒绝、设备不收第二条；晚回只结清自身票据并交付 {0,-1,7}，另一卡域等待命令不被唤醒；重复回包被拒；释放的卡域接纳带独立票据的新命令；独立票据分别结清 {0,0,3}；Stop 后新提交被拒且无设备命令与回调
- 边界　只验证 Target 真实 PIN 入口的请求与回执隔离；Legacy 侧对照由 RealSimPrimary.MigrationP65T01* 承担；真实 FFRT/Binder 与设备结束先后归 P7.3
- 断点　[`SimModule::UnlockPin`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimPinUnlockRuntime::UnlockCard`](../../card/security/pin_unlock_runtime.cpp) → [`SimCardCommandTransport::Submit`](../../card/runtime/card_command_transport.cpp) → [`SimCardCommandTransport::AcceptEvidence`](../../card/runtime/card_command_transport.cpp) → [`SimLegacyCompletion::CompletePin`](../../infrastructure/compatibility/events/legacy_completion.cpp)

### `MigrationP65T01.PinEntryWaitsOfTwoCardsEndSeparately`

[测试源码](../cases/target/migration/p6_5_t01_test.cpp#L2043) · [`SimModule::UnlockPin`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　P6.5-T01 真实 PIN 入口的等待期限 / Waits Of Two Cards End Separately（SIM-058，LD-35）。真实 SimModule 对象图 + 两卡域目录，两张卡都为 PIN 锁定；PIN 设备替身只记录命令；调度替身的时钟由测试推进
- 生产路径　SimModule::UnlockPin → SimPinUnlockRuntime::UnlockCard → SimPinUnlockRuntime::StartWait → SimCardCommandTransport::Submit ⇢ 到期：SimPinUnlockRuntime::AcceptScheduledProtocolRetry → SimCardCommandTransport::AcceptEvidence → SimLegacyCompletion::CompletePin
- 替身　RecordingPinIoPort → SimPinIoPort；RecordingPinEntryHostPort → SimLegacyPinHostPort；FakePinWaitSchedulerPort → SimRetrySchedulerPort
- 断言　两张卡先后相差 10 s 解锁，各自满 20 s 时得到自己的一次超时；一张卡得到应答后，它迟到的到期事件不结束另一张卡的等待，另一张卡仍按期超时；一张卡在下发期间到期，不影响另一张卡的等待
- 边界　虚拟时钟只证明期限和回执归属；真实调度器的时延、原生 IPC 与真机 Modem 另行取证
- 断点　[`SimModule::UnlockPin`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimPinUnlockRuntime::AcceptScheduledProtocolRetry`](../../card/security/pin_unlock_runtime.cpp)

### `MigrationP65T01.PreservesCharacterizedBehavior`

[测试源码](../cases/target/migration/p6_5_t01_test.cpp#L561) · [`SimRuntimeOperationStore::AcceptResult`](../../infrastructure/request/runtime_operation_store.cpp) · component_integration · sim_test_target_host

- 业务与输入　P6.5-T01 Target 请求存储与等待机制刻画（早回交付、跨代次拒绝、秒级超时、重复/晚回隔离、Stop 封口）。使用受控 WaitPort、RadioPlatformPort 和共享 BehaviorTrace 场景驱动真实 Target 生产组件
- 生产路径　SimRuntimeOperationStore::AcceptResult → SimRuntimeOperationStore::AcceptLateEvidence → SimRuntimeOperationStore::EndWait → SimRuntimeOperationStore::RetireAfterEvidenceRetention → SimLegacyCompletion::AwaitPrimaryResult → SimResourceRadioRuntime::StopAcceptingAndObserveCloseGate
- 替身　RequestWaitReceiptTargetTestFixture → RequestWaitReceiptScenarioDriver；FakeControllablePrimaryWaitPort → SimLegacyPrimaryWaitPort；RecordingPrimaryHostPort → SimLegacyPrimaryHostPort；FakeStopRadioPlatformPort → SimRadioPlatformPort
- 断言　10 行 Target 观测覆盖早回交付、跨 epoch 拒绝、秒级等待预算、重复/晚回隔离与 Stop 封口
- 边界　只验证请求存储与等待机制，未比较 Legacy PIN 业务。真实 FFRT/Binder 与硬件回调归 P7.3
- 断点　[`SimRuntimeOperationStore::AcceptResult`](../../infrastructure/request/runtime_operation_store.cpp) → [`SimRuntimeOperationStore::AcceptLateEvidence`](../../infrastructure/request/runtime_operation_store.cpp) → [`SimLegacyCompletion::AwaitPrimaryResult`](../../infrastructure/compatibility/events/legacy_completion.cpp)

### `MigrationP65T01.RejectsDuplicateWrongStepCrossEpochAndCrossOwnerReplies`

[测试源码](../cases/target/migration/p6_5_t01_test.cpp#L792) · [`SimRuntimeOperationStore::Begin`](../../infrastructure/request/runtime_operation_store.cpp) · component_integration · sim_test_target_host

- 业务与输入　P6.5-T01 拒绝重复、错步、错重试次数、跨 epoch 与跨 Owner 回包及非法状态跃迁。构造同代次不同 Owner 及跨代次的 SimRuntimeOperationStore 实例
- 生产路径　SimRuntimeOperationStore::Begin → SimRuntimeOperationStore::AdvanceStep → SimRuntimeOperationStore::RecordSent → SimRuntimeOperationStore::AcceptResult → SimRuntimeOperationStore::ClaimEarlyCompletion → SimRuntimeOperationStore::TryMarkTerminal
- 替身　无
- 断言　错步/错 attempt 返回 WrongStep；跨 epoch/跨 Owner 返回 UnknownRequest 且不影响本 Owner 记录；重复回包返回 Duplicate；终态后返回 AlreadyTerminal；ClaimEarlyCompletion 与 ClaimCompletion 全局仅允许一次认领
- 边界　纯请求状态存储机制边界验证；不含具体业务 Owner 策略
- 断点　[`SimRuntimeOperationStore::Begin`](../../infrastructure/request/runtime_operation_store.cpp) → [`SimRuntimeOperationStore::AdvanceStep`](../../infrastructure/request/runtime_operation_store.cpp) → [`SimRuntimeOperationStore::AcceptResult`](../../infrastructure/request/runtime_operation_store.cpp)

### `MigrationP65T01.StopSealsAdmissionRetainsUnknownEvidenceAndStaysRaceFree`

[测试源码](../cases/target/migration/p6_5_t01_test.cpp#L892) · [`SimRuntimeOperationStore::RetireAfterEvidenceRetention`](../../infrastructure/request/runtime_operation_store.cpp) · component_integration · sim_test_target_host

- 业务与输入　P6.5-T01 RetireAfterEvidenceRetention 保留策略、Stop 封口及多线程 TSan 并发交付安全。在受控互斥域与 SimLegacyCompletion 上并发执行等待、交付、晚回结算与退休
- 生产路径　SimRuntimeOperationStore::RetireAfterEvidenceRetention → SimRuntimeOperationStore::AcceptLateEvidence → SimLegacyCompletion::RetainRoleWaiter → SimLegacyCompletion::CompleteLegacyInt → SimLegacyCompletion::AwaitPrimaryResult → SimLegacyCompletion::TakeRoleResult；SimResourceRadioRuntime::StopAcceptingAndObserveCloseGate
- 替身　FakeControllablePrimaryWaitPort → SimLegacyPrimaryWaitPort；RecordingPrimaryHostPort → SimLegacyPrimaryHostPort；RecordingFallbackIntCompletionPort → SimLegacyIntCompletionPort；FakeStopRadioPlatformPort → SimRadioPlatformPort
- 断言　Radio Stop 拒绝新命令且原命令结束后排空；Open 与未证实 Unknown 保留记录；已验证结束或晚回结清后退休；并发交付只唤醒原等待者
- 边界　受控 Host 多线程 TSan 并发压力验证；真实 FFRT/Binder 与设备退出先后归 P7.3
- 断点　[`SimRuntimeOperationStore::RetireAfterEvidenceRetention`](../../infrastructure/request/runtime_operation_store.cpp) → [`SimLegacyCompletion::RetainRoleWaiter`](../../infrastructure/compatibility/events/legacy_completion.cpp) → [`SimLegacyCompletion::TakeRoleResult`](../../infrastructure/compatibility/events/legacy_completion.cpp)

### `MigrationP65T01.StopWaitsForPinAndPukCallers`

[测试源码](../cases/target/migration/p6_5_t01_test.cpp#L2358) · [`SimModule::StopAcceptingAndDrain`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　P6.5-T01 停止时仍在等待的 PIN 调用者 / Stop Waits For Pin And Puk Callers（SIM-058，LD-35）。真实 SimModule 对象图 + 两卡域目录；PIN 设备替身只记录命令；调度替身的时钟由测试推进；PIN 命令一直没有应答，PUK 命令在停止期间应答；时钟每次推进 100 ms，之后再次请求停止
- 生产路径　SimModule::StopAcceptingAndDrain → SimPinUnlockRuntime::HasWaitingCaller → SimPrimaryHostLifecycle::ObserveClose → SimPrimaryHostLifecycle::SealGates
- 替身　RecordingPinIoPort → SimPinIoPort；RecordingPinEntryHostPort → SimLegacyPinHostPort；FakePinWaitSchedulerPort → SimRetrySchedulerPort
- 断言　与 Legacy 共用 5 行：PUK 调用者得到自己的应答，停止未完成，新调用被拒且没有设备命令，PIN 调用者在 20 s 时得到超时；另核对命令结清后停止完成
- 边界　虚拟时钟只证明停止与等待的先后；真实调度器的时延、原生 IPC、真机 Modem 与产品停止入口另行取证
- 断点　[`SimModule::StopAcceptingAndDrain`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimPrimaryHostLifecycle::SealGates`](../../infrastructure/assembly/primary_host_lifecycle.cpp)

### `MigrationP65T01.SubmissionRejectionAndWaitTimeoutSeparateFromTerminalState`

[测试源码](../cases/target/migration/p6_5_t01_test.cpp#L582) · [`SimRuntimeOperationStore::EndWait`](../../infrastructure/request/runtime_operation_store.cpp) · component_integration · sim_test_target_host

- 业务与输入　P6.5-T01 投递拒绝与等待超时 EndWait 和业务终态严格分离。初始化 SimRuntimeOperationStore、SimCompletionCell和 SimLegacyCompletion
- 生产路径　SimRuntimeOperationStore::EndWait → SimRuntimeOperationStore::Begin → SimRuntimeOperationStore::AcceptResult → SimRuntimeOperationStore::TryMarkTerminal → SimCompletionCell::EndWait → SimLegacyCompletion::AwaitPrimaryResult
- 替身　FakeControllablePrimaryWaitPort → SimLegacyPrimaryWaitPort；RecordingFallbackIntCompletionPort → SimLegacyIntCompletionPort
- 断言　投递拒绝后以 NotSent+Failed 单次完成并退休；EndWait(TimedOut/CancelledWait/CallerDied) 仅改等待态不改变 Open/NeedsReconciliation 业务终态；SimCompletionCell 拒绝非法原因与超时后交付
- 边界　独立请求收据与完成槽组件验证；调度拒绝由 AF2Primary.FormalC1RejectedRetryLeavesConfirmedOriginalRoundDrained 经生产入口覆盖；真实 FFRT/Binder 归 P7.3
- 断点　[`SimRuntimeOperationStore::EndWait`](../../infrastructure/request/runtime_operation_store.cpp) → [`SimCompletionCell::EndWait`](../../infrastructure/compatibility/events/completion_cell.h) → [`SimLegacyCompletion::AwaitPrimaryResult`](../../infrastructure/compatibility/events/legacy_completion.cpp)

### `MigrationP66T01.SignedCountIsProjectedPerCaller`

[测试源码](../cases/target/migration/p6_6_t01_test.cpp#L135) · [`SimRealCountQuery::ReadForCaller`](../../infrastructure/compatibility/api/real_sim_count_query.cpp) · component_integration · sim_test_target_host

- 业务与输入　调用者可见槽数与原始容量分离。连续切换第三槽权限并注入厂商槽数和负错误值
- 生产路径　SimRealCountQuery::ReadForCaller → SimRealCountQuery::Read
- 替身　RecordingIdentityCountHostPort 提供 Manager 原值
- 断言　每次读取一次，仅原值 3 受权限影响，其他值原样返回
- 边界　不含原生调用者鉴权和厂商扩展
- 断点　[`SimRealCountQuery::ReadForCaller`](../../infrastructure/compatibility/api/real_sim_count_query.cpp)

### `MigrationP66T01.SignedSlotReturnsAccount`

[测试源码](../cases/target/migration/p6_6_t01_test.cpp#L99) · [`SimLegacyAccountQuery::GetSimId`](../../account/topology_service.cpp) · component_integration · sim_test_target_host

- 业务与输入　有符号槽位输入和账户号输出。仅槽 1 有卡且已绑定稀疏账户，其余槽为空或无效
- 生产路径　SimLegacyAccountQuery::GetSimId → SimLegacyAccountQuery::GetSimAccountInfo
- 替身　StubRejectingAccountStore 和固定在位条件
- 断言　负槽、空槽和越界槽返回 -1，有效槽返回完整账户号，内部目标失败以 0 为空值
- 边界　公开查询与内部解析，不含平台 Parcel 和 EXT
- 断点　[`SimLegacyAccountQuery::GetSimId`](../../account/topology_service.cpp)

### `MigrationP66T01.SparseAccountReturnsSlot`

[测试源码](../cases/target/migration/p6_6_t01_test.cpp#L74) · [`SimLegacyAccountQuery::GetSlotId`](../../account/topology_service.cpp) · component_integration · sim_test_target_host

- 业务与输入　按稀疏账户号查槽位。槽 1 绑定已激活的账户 100003
- 生产路径　SimLegacyAccountQuery::GetSlotId → SimTopologyService::FindBinding → SimTopologyService::ReadAccount
- 替身　StubRejectingAccountStore 和固定在位条件
- 断言　完整账户号命中，截断值、槽号和负数均不命中，失败后重查仍正确
- 边界　已装载账户，不含 EXT 和跨进程调用
- 断点　[`SimLegacyAccountQuery::GetSlotId`](../../account/topology_service.cpp)

### `MigrationP66T01.SparseRoutesKeepBindingAndSessionVersions`

[测试源码](../cases/target/migration/p6_6_t01_test.cpp#L164) · [`SimSlotCatalog::Find`](../../infrastructure/assembly/slot_catalog.cpp) · component_integration · sim_test_target_host

- 业务与输入　稀疏端点、绑定修订与卡会话隔离。五个非连续端点含三个 eUICC，配置、可见和无线资源数不同
- 生产路径　SimSlotCatalog::Find → SimLegacyAccountQuery::GetSimAccountInfo
- 替身　StubRejectingAccountStore 和已确认的发现结果
- 断言　高槽号可查询，目录空洞和负值不可用，旧绑定与旧会话不能等同当前引用
- 边界　静态目录和已确认的身份，不涉及设备切换或资源准入
- 断点　[`SimSlotCatalog::Find`](../../infrastructure/assembly/slot_catalog.cpp)

### `MultiCardEvolution.CatalogPermutationAndUnrelatedCardKeepAccountsAndRoles`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L8463) · [`CreateCoreSimModule`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　多卡演进 / Catalog Permutation And Unrelated Card Keep Accounts And Roles。同一四端点拓扑的三种目录顺序和两种发现顺序，角色确定后再插入无关卡
- 生产路径　CreateCoreSimModule ⇢ 后续输入/回执：SimModule::ObserveVerifiedCard → SimModule::SetDefaultVoiceSlotId → SimModule::SetPrimarySlotId → SimModule::StopAcceptingAndDrain
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentRoleProviderPort → Assignment Store；FakeRadioPlatformPort → SimRadioPlatformPort
- 断言　EXPECT_EQ(base.simVoice_, SimSubscriptionId {93}) | EXPECT_TRUE(RunFourEndpointRoleScenario({3, 2, 1, 0}, {0, 1, 3}, std::nullopt) == base) | EXPECT_TRUE(withUnrelated == base)
- 边界　真实 Modem/RIL 与产品目录生成
- 断点　[`CreateCoreSimModule`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimBindingIndex::PrepareBinding`](../../account/binding_index.cpp)

### `MultiCardEvolution.ConfiguredInactiveAccountsStayQueryableButTakeNoRoles`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L8534) · [`CreateCoreSimModule`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　多卡演进 / Configured Inactive Accounts Stay Queryable But Take No Roles。四个已配置账户中两个激活、两个未激活，随后重载新增一个未激活历史账户
- 生产路径　CreateCoreSimModule ⇢ 后续输入/回执：SimModule::IsManagerSimActive → SimModule::SetManagerDefaultRole → SimModule::SetPrimarySlotId → SimModule::ReloadAccounts
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentRoleProviderPort → Assignment Store；FakeRadioPlatformPort → SimRadioPlatformPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort
- 断言　EXPECT_FALSE(module->IsManagerSimActive(1)) | EXPECT_EQ(module->SetManagerDefaultRole(SimDefaultRole::Voice, 3), CORE_SERVICE_SIM_CARD_IS_NOT_ACTIVE) | EXPECT_EQ(module->ReadAssignment().simDefaultVoice_, SimSubscriptionId {57})
- 边界　激活与去激活业务（P3.1）及真实 Provider 历史行
- 断点　[`CreateCoreSimModule`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimModule::IsManagerSimActive`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimLegacyFacade::SetManagerDefaultRole`](../../infrastructure/compatibility/api/legacy_primary_entry.cpp)

### `MultiCardEvolution.EuiccCapableEndpointsBeyondTwoAreRetainedAndPlaceable`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L8406) · [`CreateCoreSimModule`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　多卡演进 / Euicc Capable Endpoints Beyond Two Are Retained And Placeable。两个物理端点与四个 eUICC 端点使用稀疏槽 {0,2,3,5,6,9}，主机声明激活能力与启动占用
- 生产路径　CreateCoreSimModule → SimModule::InitializeResources ⇢ 后续输入/回执：SimModule::ObserveVerifiedCard → SimModule::EvaluateActivationCapacity → SimModule::ReadActivationCapacity
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentRoleProviderPort → Assignment Store；主机能力与启动占用以生产端口结构注入
- 断言　EXPECT_EQ(descriptor->simKind_, SimEndpointKind::EuiccCapable) | EXPECT_EQ(module->EvaluateActivationCapacity(candidate).simReason_, SimActivationAdmissionReason::ADMITTED) | EXPECT_EQ(module->ReadAssignment().simDefaultVoice_, SimSubscriptionId {57})
- 边界　eSIM Profile/Port 业务（P5.x）、eUICC 会话发布与真实设备能力上报
- 断点　[`CreateCoreSimModule`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimModule::InitializeResources`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimActivationCapacityAdmission::Evaluate`](../../device/resource/activation_capacity_admission.cpp)

### `MultiCardEvolution.FourEndpointsCarryFourConcurrentActiveAccountsAndRoles`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L8230) · [`CreateCoreSimModule`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　多卡演进 / Four Endpoints Carry Four Concurrent Active Accounts And Roles。四个物理端点、稀疏 SIM ID 40/41/57/93，四张卡依次发现
- 生产路径　CreateCoreSimModule ⇢ 后续输入/回执：SimModule::ObserveVerifiedCard → SimModule::SetDefaultVoiceSlotId → SimModule::SetPrimarySlotId → SimModule::StopAcceptingAndDrain
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentRoleProviderPort / FakeAssignmentParameterPort → Assignment Store；FakeRadioPlatformPort → SimRadioPlatformPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort
- 断言　EXPECT_EQ(binding->simSubscription_, SimSubscriptionId {id}) | EXPECT_EQ(voiceSimId, 93) | EXPECT_EQ(view.simLastPrimary_, SimSlotId {3})
- 边界　真实 Modem/RIL、激活业务（P3.1）及产品四卡能力
- 断点　[`CreateCoreSimModule`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimModule::ObserveVerifiedCard`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimAssignmentService::FindEffectiveCallMessageBindings`](../../role_assignment/assignment_service.cpp)

### `MultiCardEvolution.HostActivationCapabilityIsAssembledFailClosed`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L8624) · [`CreateCoreSimModule`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　多卡演进 / Host Activation Capability Is Assembled Fail Closed。主机能力缺失、能力与启动占用齐备、缺少启动占用、能力与目录不一致四种装配
- 生产路径　CreateCoreSimModule → SimModule::InitializeResources → SimActivationCapacityAdmission::RegisterCapability → SimActivationCapacityAdmission::AcceptInitialOccupancy ⇢ 后续输入/回执：SimModule::EvaluateActivationCapacity → SimModule::ReadActivationCapacity
- 替身　FakeDiscoveryAccountStore → SimAccountStore；主机能力与启动占用以生产端口结构注入
- 断言　EXPECT_EQ(unknown.Module()->EvaluateActivationCapacity(physicalZero).simReason_, SimActivationAdmissionReason::CAPABILITY_UNKNOWN) | EXPECT_EQ(usage->simHeld_, 1u) | EXPECT_FALSE(withoutOccupancy.Module())
- 边界　P3.1 激活命令执行、Card 激活运行时借用与真实设备占用上报
- 断点　[`CreateCoreSimModule`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimModule::InitializeResources`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimActivationCapacityAdmission::RegisterCapability`](../../device/resource/activation_capacity_admission.cpp)

### `MultiCardEvolution.ReplacingOneOfFourCardsKeepsOthersAndRejectsStaleSession`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L8491) · [`CreateCoreSimModule`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　多卡演进 / Replacing One Of Four Cards Keeps Others And Rejects Stale Session。四张卡已发现，其中一张换卡，旧代次观察迟到，模块停止后再次观察
- 生产路径　CreateCoreSimModule ⇢ 后续输入/回执：SimModule::ObserveVerifiedCard → SimModule::FindBinding → SimModule::StopAcceptingAndDrain
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentRoleProviderPort → Assignment Store
- 断言　EXPECT_EQ(replaced->simSubscription_, SimSubscriptionId {77}) | EXPECT_FALSE(driver.Discover(2, 1, EvolutionIccid(2))) | EXPECT_TRUE(SameBinding(module->FindBinding({0}), before0))
- 边界　真实卡热插拔时序与 RIL 事件
- 断点　[`CreateCoreSimModule`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimCardObservationRuntime::ObserveVerifiedCard`](../../card/runtime/card_observation_runtime.cpp)

### `MultiCardEvolution.SparseSlotsAreLegalByCatalogMembershipNotConfiguredCount`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L8281) · [`CreateCoreSimModule`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　多卡演进 / Sparse Slots Are Legal By Catalog Membership Not Configured Count。五个连续端点与六个稀疏端点 {0,1,3,4,7,9}，配置数取小于、等于与大于端点数的值
- 生产路径　CreateCoreSimModule ⇢ 后续输入/回执：SimModule::ObserveVerifiedCard → SimModule::SetManagerDefaultRole → SimLegacyFacade::SetManagerDefaultRole → SimModule::GetManagerDefaultRoleSimId
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentRoleProviderPort → Assignment Store；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort
- 断言　EXPECT_EQ(module->SetManagerDefaultRole(SimDefaultRole::Sms, highest), 0) | EXPECT_EQ(module->SetManagerDefaultRole(role, absent), TELEPHONY_ERR_SLOTID_INVALID) | EXPECT_EQ(smsSimId, ids[highest])
- 边界　产品主机目录生成与真实 Provider；公开调用者可见性另由 real_sim_count 用例覆盖
- 断点　[`CreateCoreSimModule`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimLegacyFacade::SetManagerDefaultRole`](../../infrastructure/compatibility/api/legacy_primary_entry.cpp) → [`SimSlotCatalog::Find`](../../infrastructure/assembly/slot_catalog.cpp)

### `MultiCardEvolution.ThreePhaseRoundSizeFollowsModemMembersNotCards`

[测试源码](../cases/target/infrastructure/sim_module_integration_test.cpp#L8355) · [`CreateCoreSimModule`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　多卡演进 / Three Phase Round Size Follows Modem Members Not Cards。四个已确认账户共享两个或三个 Modem 协议成员，Primary 切换在途时请求其他角色
- 生产路径　CreateCoreSimModule ⇢ 后续输入/回执：SimModule::SetPrimarySlotId → SimModule::AcceptRadioDeviceResult → SimModule::StopAcceptingAndDrain
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeLegacyPrimaryWaitPort → SimLegacyPrimaryWaitPort；RecordingLegacyPrimaryHostPort → SimLegacyPrimaryHostPort
- 断言　EXPECT_EQ(commands.size(), 3u * modemStacks) | EXPECT_FALSE(module->AcceptRadioDeviceResult(stale)) | EXPECT_EQ(module->ReadAssignment().simLastPrimary_, SimSlotId {3})
- 边界　真实 Modem 三阶段协议与 RIL 时序
- 断点　[`CreateCoreSimModule`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimModule::AcceptRadioDeviceResult`](../../infrastructure/assembly/sim_module_factory.cpp)

### `MultiSimBlackBoxE2ETestFixture.TwoCardDiscoveryAndRoleAssignment`

[测试源码](../cases/target/blackbox_learning/multisim_cross_module_blackbox_test.cpp#L356) · [`SimModule::ObserveCardApplication`](../../infrastructure/assembly/sim_module_factory.cpp) · object_graph_integration · sim_test_target_host

- 业务与输入　双 USIM 原始 EF 发现账户后切主卡，并分别配置 Data、Voice 和 SMS。两槽应用尚未发现；空账户库；可用共享资源；支持 dedicated Primary 的 Host Radio
- 生产路径　SimModule::ObserveCardApplication → SimCardObservationRuntime::ObserveCardApplication → SimSessionRegistry::PublishApplicationSession ⇢ SimModule::LoadIccid → SimEfRecordsRuntime::Load → SimCardCommandTransport::Submit ⇢ SimModule::AcceptIccidIoEvidence → SimCardCommandTransport::AcceptEvidence → SimEfRecordsRuntime::AcceptRead → SimCardObservationRuntime::PublishRecordIdentity → SimTopologyService::DiscoverAccount → SimAccountStore::MatchDiscoveryAccount → SimAccountStore::WriteDiscoveredAccount → SimTopologyService::ContinueDiscovery → SimAccountRegistry::PublishDiscovery → SimBindingIndex::PublishBinding → SimTopologyService::FinalizeDiscovery ⇢ SimModule::SetPrimarySlotId → SimLegacyFacade::SetPrimarySlotId → SimAssignmentService::StartPrimarySwitch → SimResourceRadioRuntime::SwitchPrimaryRadio ⇢ SimModule::AcceptRadioDeviceResult → SimResourceRadioRuntime::AcceptDeviceResult → SimModule::AcceptRadioStep → SimAssignmentService::AcceptRadioStep → SimAssignmentService::RunTrackedPrimaryParameters → SimLegacyCompletion::CompleteLegacyInt ⇢ SimModule::SetDefaultCellularDataSlotId → SimLegacyFacade::SetDefaultCellularDataSlotId → SimAssignmentService::SetDefaultRole ⇢ SimModule::SetDefaultVoiceSlotId / SimModule::SetDefaultSmsSlotId → SimLegacyFacade::SetDefaultCallMessageRole → SimAssignmentStoreAdapter::WriteDefaultRole ⇢ SimModule::StopAcceptingAndDrain
- 替身　FakeBlackBoxEfIoPort → SimEfIoPort；FakeBlackBoxAccountStore → SimAccountStore；FakeBlackBoxParameterPort → SimAssignmentParameterPort；FakeBlackBoxRoleProviderPort → SimAssignmentRoleProviderPort；FakeBlackBoxRadioPlatformPort → SimRadioPlatformPort；FakeBlackBoxLegacyHostPort → SimLegacyPrimaryHostPort；RecordingBlackBoxCompletionPort → SimLegacyIntCompletionPort；FakeBlackBoxWaitPort → SimLegacyPrimaryWaitPort；RecordingBlackBoxOutputPort → SimAssignmentOutputPort；FakeBlackBoxScheduler → SimRetrySchedulerPort / SimRadioOwnerDispatchPort
- 断言　两份原始 EF 解码与两个 Account/Binding/Discovery Roles；设备原请求关联、重复回执拒绝、单次唤醒、资源恢复；Primary=1、Data=0、Voice=41、SMS=40；参数与 Provider 顺序、通知与 Drain
- 边界　Target Host 完整对象图；真实 ICCID 传输、RIL/HDI、SA/IPC、参数服务、DataShare 和广播交付在边界之外
- 断点　[`SimModule::ObserveCardApplication`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimEfRecordsRuntime::AcceptRead`](../../card/records/ef_records_runtime.cpp) → [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) → [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) → [`SimResourceRadioRuntime::AcceptDeviceResult`](../../device/resource/resource_radio_runtime.cpp) → [`SimLegacyCompletion::CompleteLegacyInt`](../../infrastructure/compatibility/events/legacy_completion.cpp) → [`SimModule::SetDefaultCellularDataSlotId`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimAssignmentStoreAdapter::WriteDefaultRole`](../../role_assignment/assignment_store_adapter.cpp) → [`SimModule::StopAcceptingAndDrain`](../../infrastructure/assembly/sim_module_factory.cpp)

### `PrimaryReplacement.AbsentPhysicalCardThroughCore`

[测试源码](../cases/target/replacement/primary_replacement_test.cpp#L183) · [`CoreServiceSim::SetPrimarySlotId`](../../../../services/core/src/core_service_sim.cpp) · service_integration · sim_test_replacement_target_host

- 业务与输入　Core rejection for a configured slot with no physical card。Only slot 1 has a verified application and active account
- 生产路径　CoreServiceSim::SetPrimarySlotId → ISimManager ⇢ SimModule::HasManagerSimCard
- 替身　Card and account startup evidence and platform permission and parameter boundaries
- 断言　The vacant physical slot cannot cause a preference write or a Primary Radio handoff
- 边界　Linux replacement Host, no real card or product adapter
- 断点　[`OHOS::Telephony::CoreServiceSim::SetPrimarySlotId`](../../../../services/core/src/core_service_sim.cpp) → [`SimModule::HasManagerSimCard`](../../infrastructure/assembly/sim_module_factory.cpp)

### `PrimaryReplacement.BindingLostBeforeAdmissionThroughCore`

[测试源码](../cases/target/replacement/primary_replacement_test.cpp#L247) · [`CoreServiceSim::SetPrimarySlotId`](../../../../services/core/src/core_service_sim.cpp) · service_integration · sim_test_replacement_target_host

- 业务与输入　Recheck a Primary target after the original Core preference write。Two active subscriptions, then slot 1 loses its admitted card identity
- 生产路径　CoreServiceSim::SetPrimarySlotId → ISimManager ⇢ SimModule::SetManualManagerPrimarySlotId → SimLegacyFacade::SetPrimarySlotId
- 替身　Original Core parameter callback and card lifecycle observation at the Host boundary
- 断言　Preference write proceeds once, expired subscription cannot cause a Radio handoff, no Primary effects
- 边界　Linux Host, replacement has no verified account at Manager admission
- 断点　[`OHOS::Telephony::CoreServiceSim::SetPrimarySlotId`](../../../../services/core/src/core_service_sim.cpp) → [`SimLegacyFacade::SetPrimarySlotId`](../../infrastructure/compatibility/api/legacy_primary_entry.cpp)

### `PrimaryReplacement.DedicatedRadioThroughCore`

[测试源码](../cases/target/replacement/primary_replacement_test.cpp#L113) · [`CoreServiceSim::SetPrimarySlotId`](../../../../services/core/src/core_service_sim.cpp) · service_integration · sim_test_replacement_target_host

- 业务与输入　User-selected radio switching through the real Core consumer。Two active subscriptions, primary modem on slot 0 and dedicated device support
- 生产路径　CoreServiceSim::SetPrimarySlotId → ISimManager ⇢ SimModule::SetManualManagerPrimarySlotId → SimAssignmentService::StartPrimarySwitch → SimResourceRadioRuntime::SwitchPrimaryRadio
- 替身　Dedicated RIL response, system identity and parameters, and platform notifications
- 断言　Failed device result preserves projection; successful device result commits after the reply
- 边界　Linux replacement Host with controlled platform responses, no native IPC or physical device
- 断点　[`OHOS::Telephony::CoreServiceSim::SetPrimarySlotId`](../../../../services/core/src/core_service_sim.cpp) → [`SimModule::SetManualManagerPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `PrimaryReplacement.InFlightDedicatedSwitchThroughCore`

[测试源码](../cases/target/replacement/primary_replacement_test.cpp#L285) · [`CoreServiceSim::SetPrimarySlotId`](../../../../services/core/src/core_service_sim.cpp) · service_integration · sim_test_replacement_target_host

- 业务与输入　Drain a real Primary caller and validate the next graph's device response ownership。Two active subscriptions and a held dedicated Radio reply
- 生产路径　CoreServiceSim::SetPrimarySlotId → ISimManager ⇢ SimModule::SetManualManagerPrimarySlotId → SimResourceRadioRuntime::AcceptDeviceResult
- 替身　Original device reply held at the external Radio boundary
- 断言　Close rejects a new caller, pending caller retains the graph, retry releases it, prior Target reply cannot settle a new request
- 边界　Linux replacement Host with exact captured device responses
- 断点　[`OHOS::Telephony::CoreServiceSim::SetPrimarySlotId`](../../../../services/core/src/core_service_sim.cpp) → [`SimResourceRadioRuntime::AcceptDeviceResult`](../../device/resource/resource_radio_runtime.cpp)

### `PrimaryReplacement.InactivePhysicalCardThroughCore`

[测试源码](../cases/target/replacement/primary_replacement_test.cpp#L213) · [`CoreServiceSim::SetPrimarySlotId`](../../../../services/core/src/core_service_sim.cpp) · service_integration · sim_test_replacement_target_host

- 业务与输入　Core distinguishes an inactive subscription from an absent physical card。Two confirmed physical cards and a persisted inactive subscription in slot 1
- 生产路径　CoreServiceSim::SetPrimarySlotId → ISimManager ⇢ SimModule::HasManagerSimCard → SimModule::IsManagerSimActive
- 替身　Confirmed card and Provider startup state, real Core permission and parameter boundaries
- 断言　Card is present, activation veto returns the original error, no preference or business effects follow
- 边界　Linux replacement Host with two observed cards and inactive account state
- 断点　[`OHOS::Telephony::CoreServiceSim::SetPrimarySlotId`](../../../../services/core/src/core_service_sim.cpp) → [`SimModule::IsManagerSimActive`](../../infrastructure/assembly/sim_module_factory.cpp)

### `PrimaryReplacement.ManualAdmissionTimeoutThroughCore`

[测试源码](../cases/target/replacement/primary_replacement_test.cpp#L360) · [`CoreServiceSim::SetPrimarySlotId`](../../../../services/core/src/core_service_sim.cpp) · service_integration · sim_test_replacement_target_host

- 业务与输入　Manual Primary priority through the real Core entry。Confirmed dual-card Target graph with an automatic CMI CHECK in flight
- 生产路径　CoreServiceSim::SetPrimarySlotId → ISimManager ⇢ SimModule::SetManualManagerPrimarySlotId → SimModule::AdmitPrimaryCall
- 替身　System identity, parameter store, EF transport, Account Store and timed Radio replies
- 断言　60 second unavailable result leaves original CHECK outstanding and permits a fresh call
- 边界　Target-specific Host policy, not a historical Both/Oracle expectation
- 断点　[`OHOS::Telephony::CoreServiceSim::SetPrimarySlotId`](../../../../services/core/src/core_service_sim.cpp) → [`SimModule::SetManualManagerPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimModule::WaitForManualPrimaryAdmission`](../../infrastructure/assembly/sim_module_factory.cpp)

### `PrimaryReplacement.ManualDedicatedAfterProtocolThroughCore`

[测试源码](../cases/target/replacement/primary_replacement_test.cpp#L423) · [`CoreServiceSim::SetPrimarySlotId`](../../../../services/core/src/core_service_sim.cpp) · service_integration · sim_test_replacement_target_host

- 业务与输入　Manual Primary priority through the real Core entry。Confirmed dual-card Target graph with an automatic CMI CHECK in flight
- 生产路径　CoreServiceSim::SetPrimarySlotId → ISimManager ⇢ SimModule::SetManualManagerPrimarySlotId → SimModule::AdmitPrimaryCall → SimAssignmentService::FinishProtocolPhase → SimModule::RefreshProtocolCards → SimResourceRadioRuntime::SwitchPrimaryRadio
- 替身　System identity, parameter store, EF transport, Account Store and timed Radio replies
- 断言　Independent dedicated ticket after six protocol replies commits the manual destination
- 边界　Target-specific Host policy, not a historical Both/Oracle expectation
- 断点　[`OHOS::Telephony::CoreServiceSim::SetPrimarySlotId`](../../../../services/core/src/core_service_sim.cpp) → [`SimModule::SetManualManagerPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimModule::RefreshProtocolCards`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimCardObservationRuntime::PrepareStatusRead`](../../card/runtime/card_observation_runtime.cpp) → [`SimResourceRadioRuntime::SwitchPrimaryRadio`](../../device/resource/resource_radio_runtime.cpp)

### `PrimaryReplacement.ManualDedicatedFailureAfterProtocolThroughCore`

[测试源码](../cases/target/replacement/primary_replacement_test.cpp#L444) · [`CoreServiceSim::SetPrimarySlotId`](../../../../services/core/src/core_service_sim.cpp) · service_integration · sim_test_replacement_target_host

- 业务与输入　Manual Primary priority through the real Core entry。Confirmed dual-card Target graph with an automatic CMI CHECK in flight
- 生产路径　CoreServiceSim::SetPrimarySlotId → ISimManager ⇢ SimModule::SetManualManagerPrimarySlotId → SimModule::AdmitPrimaryCall → SimAssignmentService::FinishProtocolPhase → SimModule::RefreshProtocolCards → SimResourceRadioRuntime::SwitchPrimaryRadio
- 替身　System identity, parameter store, EF transport, Account Store and timed Radio replies
- 断言　Dedicated rejection preserves automatic state after six protocol replies
- 边界　Target-specific Host policy, not a historical Both/Oracle expectation
- 断点　[`OHOS::Telephony::CoreServiceSim::SetPrimarySlotId`](../../../../services/core/src/core_service_sim.cpp) → [`SimModule::SetManualManagerPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimModule::RefreshProtocolCards`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimCardObservationRuntime::PrepareStatusRead`](../../card/runtime/card_observation_runtime.cpp) → [`SimResourceRadioRuntime::SwitchPrimaryRadio`](../../device/resource/resource_radio_runtime.cpp)

### `PrimaryReplacement.ManualDiscardsLostBindingThroughCore`

[测试源码](../cases/target/replacement/primary_replacement_test.cpp#L486) · [`CoreServiceSim::SetPrimarySlotId`](../../../../services/core/src/core_service_sim.cpp) · service_integration · sim_test_replacement_target_host

- 业务与输入　Manual Primary priority through the real Core entry。Confirmed dual-card Target graph with an automatic CMI CHECK in flight
- 生产路径　CoreServiceSim::SetPrimarySlotId → ISimManager ⇢ SimModule::SetManualManagerPrimarySlotId → SimModule::AdmitPrimaryCall
- 替身　System identity, parameter store, and externally timed original Radio replies
- 断言　The queued request cannot commit to an invalidated Binding; automatic results stay intact
- 边界　Target-specific Host policy, not a historical Both/Oracle expectation
- 断点　[`OHOS::Telephony::CoreServiceSim::SetPrimarySlotId`](../../../../services/core/src/core_service_sim.cpp) → [`SimModule::SetManualManagerPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp)

### `PrimaryReplacement.ManualPriorityCancelsOnStopThroughCore`

[测试源码](../cases/target/replacement/primary_replacement_test.cpp#L528) · [`CoreServiceSim::SetPrimarySlotId`](../../../../services/core/src/core_service_sim.cpp) · service_integration · sim_test_replacement_target_host

- 业务与输入　Manual Primary priority through the real Core entry。Terminal automatic Radio evidence is held while Core/CMI admission seals
- 生产路径　CoreServiceSim::SetPrimarySlotId → ISimManager ⇢ SimModule::SetManualManagerPrimarySlotId → SimModule::AdmitPrimaryCall
- 替身　System identity, parameter store, and externally timed original Radio replies
- 断言　The manual waiter returns unavailable before the original automatic Radio attempt releases
- 边界　Target-specific Host policy, not a historical Both/Oracle expectation
- 断点　[`OHOS::Telephony::CoreServiceSim::SetPrimarySlotId`](../../../../services/core/src/core_service_sim.cpp) → [`SimModule::SetManualManagerPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp)

### `PrimaryReplacement.ManualRejectsReplacementThroughCore`

[测试源码](../cases/target/replacement/primary_replacement_test.cpp#L402) · [`CoreServiceSim::SetPrimarySlotId`](../../../../services/core/src/core_service_sim.cpp) · service_integration · sim_test_replacement_target_host

- 业务与输入　Manual Primary priority through the real Core entry。Confirmed dual-card Target graph with an automatic CMI CHECK in flight
- 生产路径　CoreServiceSim::SetPrimarySlotId → ISimManager ⇢ SimModule::SetManualManagerPrimarySlotId → SimModule::AdmitPrimaryCall
- 替身　System identity, parameter store, EF transport, Account Store and timed Radio replies
- 断言　Newly discovered active ICCID cannot inherit a waiting request
- 边界　Target-specific Host policy, not a historical Both/Oracle expectation
- 断点　[`OHOS::Telephony::CoreServiceSim::SetPrimarySlotId`](../../../../services/core/src/core_service_sim.cpp) → [`SimModule::SetManualManagerPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp)

### `PrimaryReplacement.ManualReplacementBeforeAdmissionThroughCore`

[测试源码](../cases/target/replacement/primary_replacement_test.cpp#L381) · [`CoreServiceSim::SetPrimarySlotId`](../../../../services/core/src/core_service_sim.cpp) · service_integration · sim_test_replacement_target_host

- 业务与输入　Manual Primary priority through the real Core entry。Active slot replaced at Core preference write before Manager admission
- 生产路径　CoreServiceSim::SetPrimarySlotId → ISimManager ⇢ SimModule::SetManualManagerPrimarySlotId → SimModule::AdmitPrimaryCall
- 替身　System identity, parameter store, EF transport, Account Store and timed Radio replies
- 断言　Slot-only Core contract selects the active account present at Manager admission
- 边界　Target-specific Host policy, not a historical Both/Oracle expectation
- 断点　[`OHOS::Telephony::CoreServiceSim::SetPrimarySlotId`](../../../../services/core/src/core_service_sim.cpp) → [`SimModule::SetManualManagerPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp)

### `PrimaryReplacement.ManualWaitsForAutomaticThroughCore`

[测试源码](../cases/target/replacement/primary_replacement_test.cpp#L465) · [`CoreServiceSim::SetPrimarySlotId`](../../../../services/core/src/core_service_sim.cpp) · service_integration · sim_test_replacement_target_host

- 业务与输入　Manual Primary priority through the real Core entry。Confirmed dual-card Target graph with an automatic CMI CHECK in flight
- 生产路径　CoreServiceSim::SetPrimarySlotId → ISimManager ⇢ SimModule::SetManualManagerPrimarySlotId → SimModule::AdmitPrimaryCall → SimAssignmentService::FinishProtocolPhase → SimModule::RefreshProtocolCards
- 替身　System identity, parameter store, and externally timed original Radio replies
- 断言　Manual preference is written once and manual Primary/Data commit after the original CHECK/UPDATE/COMPLETE
- 边界　Target-specific Host policy, not a historical Both/Oracle expectation
- 断点　[`OHOS::Telephony::CoreServiceSim::SetPrimarySlotId`](../../../../services/core/src/core_service_sim.cpp) → [`SimModule::SetManualManagerPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimModule::RefreshProtocolCards`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimCardObservationRuntime::PrepareStatusRead`](../../card/runtime/card_observation_runtime.cpp)

### `PrimaryReplacement.ManualWinsAfterAutomaticRollbackThroughCore`

[测试源码](../cases/target/replacement/primary_replacement_test.cpp#L507) · [`CoreServiceSim::SetPrimarySlotId`](../../../../services/core/src/core_service_sim.cpp) · service_integration · sim_test_replacement_target_host

- 业务与输入　Manual Primary priority through the real Core entry。Confirmed dual-card Target graph with an automatic CMI CHECK in flight
- 生产路径　CoreServiceSim::SetPrimarySlotId → ISimManager ⇢ SimModule::SetManualManagerPrimarySlotId → SimModule::AdmitPrimaryCall
- 替身　System identity, parameter store, and externally timed original Radio replies
- 断言　The automatic failure rolls back, no automatic retry overtakes the pending manual request, and manual effects commit
- 边界　Target-specific Host policy, not a historical Both/Oracle expectation
- 断点　[`OHOS::Telephony::CoreServiceSim::SetPrimarySlotId`](../../../../services/core/src/core_service_sim.cpp) → [`SimModule::SetManualManagerPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp)

### `PrimaryReplacement.ManualWinsBeforeAutomaticSendThroughCore`

[测试源码](../cases/target/replacement/primary_replacement_test.cpp#L549) · [`CoreServiceSim::SetPrimarySlotId`](../../../../services/core/src/core_service_sim.cpp) · service_integration · sim_test_replacement_target_host

- 业务与输入　Manual Primary priority through the real Core entry。The first automatic command is blocked at the external Radio permit
- 生产路径　CoreServiceSim::SetPrimarySlotId → ISimManager ⇢ SimModule::SetManualManagerPrimarySlotId → SimModule::AdmitPrimaryCall
- 替身　System identity, parameter store, and externally timed original Radio replies
- 断言　The unstarted automatic request sends nothing and the manual projection commits
- 边界　Target-specific Host policy, not a historical Both/Oracle expectation
- 断点　[`OHOS::Telephony::CoreServiceSim::SetPrimarySlotId`](../../../../services/core/src/core_service_sim.cpp) → [`SimModule::SetManualManagerPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp)

### `PrimaryReplacement.ParameterOnlyThroughCore`

[测试源码](../cases/target/replacement/primary_replacement_test.cpp#L70) · [`CoreServiceSim::SetPrimarySlotId`](../../../../services/core/src/core_service_sim.cpp) · service_integration · sim_test_replacement_target_host

- 业务与输入　Parameter-only Primary switching through the real Core consumer。Two active subscriptions and slot 0 routed to the primary modem
- 生产路径　CoreServiceSim::SetPrimarySlotId → ISimManager ⇢ SimModule::SetManualManagerPrimarySlotId → SimAssignmentService::StartPrimarySwitch
- 替身　RIL observations, system identity and parameters, and platform notifications
- 断言　Automatic setup, parameter error continuation, repeated selection, invalid position and ordered effects
- 边界　Linux replacement Host with controlled platform responses, no native IPC or physical device
- 断点　[`OHOS::Telephony::CoreServiceSim::SetPrimarySlotId`](../../../../services/core/src/core_service_sim.cpp) → [`SimModule::SetManualManagerPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `PrimaryReplacement.ProtocolThroughCore`

[测试源码](../cases/target/replacement/primary_replacement_test.cpp#L149) · [`CoreServiceSim::SetPrimarySlotId`](../../../../services/core/src/core_service_sim.cpp) · service_integration · sim_test_replacement_target_host

- 业务与输入　Ordinary CHECK, UPDATE and COMPLETE through the real Core consumer。Two active subscriptions, primary modem on slot 0 and ordinary protocol support
- 生产路径　CoreServiceSim::SetPrimarySlotId → ISimManager ⇢ SimModule::SetManualManagerPrimarySlotId → SimAssignmentService::StartPrimarySwitch → SimResourceRadioRuntime::SwitchPrimaryRadio → SimAssignmentService::FinishProtocolPhase → SimModule::RefreshProtocolCards
- 替身　Correlated modem-member and status replies, system identity and parameters, and platform notifications
- 断言　Six correlated commands with frozen capabilities and prewrite/commit ordering, deferred PIN and failed status responses
- 边界　Linux replacement Host with controlled platform responses, no native IPC or physical device
- 断点　[`OHOS::Telephony::CoreServiceSim::SetPrimarySlotId`](../../../../services/core/src/core_service_sim.cpp) → [`SimModule::SetManualManagerPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) → [`SimModule::RefreshProtocolCards`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimCardObservationRuntime::PrepareStatusRead`](../../card/runtime/card_observation_runtime.cpp)

### `SimServiceSharedTestFixture.CallbackFrameRetainsModuleAndHostPortsThroughDrain`

[测试源码](../cases/target/shared/sim_service_shared_test.cpp#L357) · [`CreateSimServiceModule`](../../infrastructure/assembly/sim_service_module.cpp) · object_graph_integration · sim_test_target_shared_host

- 业务与输入　跨 SO 在途通知阻止排空并维持端口寿命。独立 Host SO 与宿主替身，双槽空启动
- 生产路径　CreateSimServiceModule → CreateCoreSimModule ⇢ SimModule::SetPrimarySlotId ⇢ SimModule::AcceptRadioDeviceResult ⇢ SimModule::StopAcceptingAndDrain
- 替身　双 USIM Scenario 的 EF、Radio、参数、Provider、账户 Store、Wait、通知和调度端口
- 断言　通知在途时拒绝排空、匹配销毁释放后端控制块
- 边界　Host ELF 中的真实 Target 图和模拟外部端口，原生 HDI、DataShare 与产品 CFI 单独验收
- 断点　[`CreateSimServiceModule`](../../infrastructure/assembly/sim_service_module.cpp) → [`SimModule::StopAcceptingAndDrain`](../../infrastructure/assembly/sim_module_factory.cpp)

### `SimServiceSharedTestFixture.CompletesOriginalEfDuringDrainAndRejectsItInNextInstance`

[测试源码](../cases/target/shared/sim_service_shared_test.cpp#L312) · [`CreateSimServiceModule`](../../infrastructure/assembly/sim_service_module.cpp) · object_graph_integration · sim_test_target_shared_host

- 业务与输入　停止准入期间原 EF 收尾和跨实例隔离。独立 Host SO 与宿主替身，双槽空启动
- 生产路径　CreateSimServiceModule → CreateCoreSimModule ⇢ SimModule::StopAcceptingAndDrain ⇢ SimModule::AcceptIccidIoEvidence
- 替身　双 USIM Scenario 的 EF、Radio、参数、Provider、账户 Store、Wait、通知和调度端口
- 断言　在途 EF 阻止排空、原完成可入、旧票不能产生新 Binding
- 边界　Host ELF 中的真实 Target 图和模拟外部端口，原生 HDI、DataShare 与产品 CFI 单独验收
- 断点　[`CreateSimServiceModule`](../../infrastructure/assembly/sim_service_module.cpp) → [`SimModule::StopAcceptingAndDrain`](../../infrastructure/assembly/sim_module_factory.cpp)

### `SimServiceSharedTestFixture.FactoryIdentityAndPartiallyInitializedRelease`

[测试源码](../cases/target/shared/sim_service_shared_test.cpp#L191) · [`CreateSimServiceModule`](../../infrastructure/assembly/sim_service_module.cpp) · object_graph_integration · sim_test_target_shared_host

- 业务与输入　真实共享库工厂与半初始化释放。独立 Host SO 与宿主替身，双槽空启动
- 生产路径　CreateSimServiceModule → CreateCoreSimModule
- 替身　双 USIM Scenario 的 EF、Radio、参数、Provider、账户 Store、Wait、通知和调度端口
- 断言　装载身份、无效 Catalog、缺失端口、部分创建回滚和端口释放
- 边界　Host ELF 中的真实 Target 图和模拟外部端口，原生 HDI、DataShare 与产品 CFI 单独验收
- 断点　[`CreateSimServiceModule`](../../infrastructure/assembly/sim_service_module.cpp) → [`CreateCoreSimModule`](../../infrastructure/assembly/sim_module_factory.cpp)

### `SimServiceSharedTestFixture.ReconcilesOriginalDataWriteWhileStopped`

[测试源码](../cases/target/shared/sim_service_shared_test.cpp#L419) · [`CreateSimServiceModule`](../../infrastructure/assembly/sim_service_module.cpp) · object_graph_integration · sim_test_target_shared_host

- 业务与输入　Stop 后按原写入身份结清未知参数效果。双槽账户已绑定，宿主接纳 Data 参数后先返回未知效果
- 生产路径　CreateSimServiceModule → CreateCoreSimModule ⇢ SimModule::SetDefaultCellularDataSlotId ⇢ SimModule::ReconcileDataParameter
- 替身　FakeBlackBoxParameterPort 记录原 Data 参数操作的完成阶段
- 断言　未知效果阻止排空，证据不足和重复回执不结清责任，原操作证据可在 Stop 后结清
- 边界　Host SO 的跨 ELF 参数核对和业务排空，实际参数服务单独验收
- 断点　[`CreateSimServiceModule`](../../infrastructure/assembly/sim_service_module.cpp) → [`SimModule::ReconcileDataParameter`](../../infrastructure/assembly/sim_module_factory.cpp)

### `SimServiceSharedTestFixture.TwoCardDiscoveryAndRoleAssignment`

[测试源码](../cases/target/shared/sim_service_shared_test.cpp#L238) · [`CreateSimServiceModule`](../../infrastructure/assembly/sim_service_module.cpp) · object_graph_integration · sim_test_target_shared_host

- 业务与输入　双 USIM EF 发现及角色分配。独立 Host SO 与宿主替身，双槽空启动
- 生产路径　CreateSimServiceModule → CreateCoreSimModule ⇢ SimModule::ObserveCardApplication ⇢ SimModule::SetPrimarySlotId → SimAssignmentService::StartPrimarySwitch
- 替身　双 USIM Scenario 的 EF、Radio、参数、Provider、账户 Store、Wait、通知和调度端口
- 断言　验证原 EF 票、Binding、Primary/Data/Voice/SMS、回执和通知顺序
- 边界　Host ELF 中的真实 Target 图和模拟外部端口，原生 HDI、DataShare 与产品 CFI 单独验收
- 断点　[`CreateSimServiceModule`](../../infrastructure/assembly/sim_service_module.cpp) → [`CreateCoreSimModule`](../../infrastructure/assembly/sim_module_factory.cpp) → [`SimModule::SetPrimarySlotId`](../../infrastructure/assembly/sim_module_factory.cpp)

### `TargetAccountCompatibility.ConfirmedNameWriteReachesEveryView`

[测试源码](../cases/target/account/compatibility/account_compatibility_test.cpp#L34) · [`SimTopologyService::SetDisplayName`](../../account/topology_metadata.cpp) · service_integration · sim_test_target_host

- 业务与输入　账户名称写入副作用 / 已确认写入到达存储行与两份账户视图。邻槽与本槽账户均经真实发现路径建行并绑定；随后依次写入、重载、重复写入、拒绝写入、恢复写入
- 生产路径　SimTopologyService::SetDisplayName → SimAccountStoreAdapter::WriteDisplayName → SimTopologyService::AcceptMetadata → SimTopologyService::ReloadAccounts
- 替身　FakeAccountTable → SimAccountStore / SimAccountMetadataProviderPort；FakeAssignmentParameterPort、RecordingRadioExecutionPort、RecordingAssignmentOutputPort、RecordingLegacyIntCompletionPort → 角色与输出端口
- 断言　每步比较返回、存储行、Current、Historical 与邻槽名称；期望值取自同场景的真实 Legacy 执行
- 边界　完整 SimModule、真实 Provider 进程、通知投递
- 断点　[`SimTopologyService::SetDisplayName`](../../account/topology_metadata.cpp) → [`SimTopologyService::AcceptMetadata`](../../account/topology_metadata.cpp)

### `TargetAccountCompatibility.ConfirmedNameWriteWithoutHistoricalEntry`

[测试源码](../cases/target/migration/p1_1_t02_test.cpp#L76) · [`SimTopologyService::SetDisplayName`](../../account/topology_metadata.cpp) · service_integration · sim_test_target_host

- 业务与输入　历史记录真缺行时核对改名的部分写入。两槽有独立账户，本槽只绑定 Current，邻槽有两份视图
- 生产路径　SimTopologyService::SetDisplayName → SimAccountStoreAdapter::WriteDisplayName → SimTopologyService::AcceptMetadata
- 替身　FakeAccountTable → SimAccountStore / SimAccountMetadataProviderPort
- 断言　对照连续两次改名和拒写后的返回、存储行、两视图和邻槽，单独断言历史缺行错误
- 边界　不把两视图齐全的稀疏账户当作历史缺行
- 断点　[`SimTopologyService::SetDisplayName`](../../account/topology_metadata.cpp) → [`SimTopologyService::AcceptMetadata`](../../account/topology_metadata.cpp)

### `TargetAdapterIntegration.C0DoesNotCompleteUnconfirmedWrites`

[测试源码](../cases/target/role_assignment/primary/c0_store_adapter_integration_test.cpp#L220) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary C0 参数适配 / C0 Does Not Complete Unconfirmed Writes。受控参数读写结果和完成证据
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　FakeAssignmentParameterPort → SimAssignmentParameterPort；StubPrimaryTopologyPort → SimPrimaryTopologyPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(data.service.ReadLegacyAssignment().lastPrimary.has_value()) | EXPECT_FALSE(data.service.ReadLegacyAssignment().lastData.has_value()) | EXPECT_TRUE(data.service.ReadLegacyAssignment().primarySwitchInProgress)
- 边界　完整 SimModule、真实系统参数和 Radio
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetAdapterIntegration.C0PreservesLegacySuccessForCompletedParameterFailures`

[测试源码](../cases/target/role_assignment/primary/c0_store_adapter_integration_test.cpp#L181) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary C0 参数适配 / C0 Preserves Legacy Success For Completed Parameter Failures。受控参数读写结果和完成证据
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　FakeAssignmentParameterPort → SimAssignmentParameterPort；StubPrimaryTopologyPort → SimPrimaryTopologyPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(data.completion.results, (std::vector<int32_t> {0})) | EXPECT_TRUE(data.service.ReadLegacyAssignment().lastPrimary.has_value()) | EXPECT_TRUE(data.service.ReadLegacyAssignment().lastData.has_value())
- 边界　完整 SimModule、真实系统参数和 Radio
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetAdapterIntegration.C0UsesRealAssignmentStoreAdapter`

[测试源码](../cases/target/role_assignment/primary/c0_store_adapter_integration_test.cpp#L146) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary C0 参数适配 / C0 Uses Real Assignment Store Adapter。受控参数读写结果和完成证据
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　FakeAssignmentParameterPort → SimAssignmentParameterPort；StubPrimaryTopologyPort → SimPrimaryTopologyPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(view.lastPrimary->legacySlotId, 1) | EXPECT_EQ(view.lastData->legacySlotId, 1) | EXPECT_FALSE(view.primarySwitchInProgress)
- 边界　完整 SimModule、真实系统参数和 Radio
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetAdapterIntegration.RestoreKeepsLegacyValidSlotAndConditionalIccidRules`

[测试源码](../cases/target/role_assignment/primary/c0_store_adapter_integration_test.cpp#L260) · [`SimAssignmentStoreAdapter::RestorePrimaryIfLegacyValid`](../../role_assignment/assignment_store_adapter.cpp) · component_integration · sim_test_target_host

- 业务与输入　Primary C0 参数适配 / Restore Keeps Legacy Valid Slot And Conditional Iccid Rules。受控参数读写结果和完成证据
- 生产路径　SimAssignmentStoreAdapter::RestorePrimaryIfLegacyValid
- 替身　FakeAssignmentParameterPort → SimAssignmentParameterPort；StubPrimaryTopologyPort → SimPrimaryTopologyPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　ASSERT_EQ(adapter.WritePrimaryParameters(SimSlotId {1}, "").parameterResult, 0) | ASSERT_EQ(parameters.calls.size(), writesBefore + 1u) | EXPECT_EQ(parameters.calls.back().key, kPrimary)
- 边界　完整 SimModule、真实系统参数和 Radio
- 断点　[`SimAssignmentStoreAdapter::RestorePrimaryIfLegacyValid`](../../role_assignment/assignment_store_adapter.cpp)

### `TargetArchitecture.C0PrimaryPlanUsesNoDeviceSwitch`

[测试源码](../cases/target/role_assignment/primary/primary_plan_test.cpp#L23) · [`PlanPrimarySwitch`](../../role_assignment/primary/primary_switch_plan.cpp) · production_function_unit · sim_test_target_host

- 业务与输入　Primary C0 计划 / C0 Primary Plan Uses No Device Switch。无设备切换的已主卡观察
- 生产路径　PlanPrimarySwitch
- 替身　无
- 断言　EXPECT_EQ(plan->onDeviceSuccess.back(), SimPrimaryAction::ReturnOriginalResult) | EXPECT_EQ(std::count(plan->onDeviceSuccess.begin(), plan->onDeviceSuccess.end(), SimPrimaryAction::ExecuteThreePhase), 0)
- 边界　计划纯函数，不运行 Assignment 或设备
- 断点　[`PlanPrimarySwitch`](../../role_assignment/primary/primary_switch_plan.cpp)

### `TargetCodecCompatibility.CphsNameDecode`

[测试源码](../cases/target/migration/p2_4_t01_test.cpp#L89) · [`DecodeCphs7BitName`](../../card/records/codec/cphs_codec.cpp) · production_function_unit · sim_test_target_host

- 业务与输入　CPHS 七位名称解码 / 与 Legacy 同输入逐行比对。无外部状态；直接传入共享场景固定向量与固定种子生成的十六进制文本
- 生产路径　DecodeCphs7BitName
- 替身　无；纯函数直测，期望值取自同场景真实 Legacy 执行
- 断言　逐行核对 UTF-8 文本、首 FF 停止、扩展 ESC、连续 ESC、未配对半字节与超表跳过
- 边界　仅覆盖 CPHS 七位纯解码；SimFile 消费者联验归 P2.6-T04，原生编译归 P7.3
- 断点　[`DecodeCphs7BitName`](../../card/records/codec/cphs_codec.cpp)

### `TargetCodecCompatibility.NameDecode`

[测试源码](../cases/target/migration/p2_4_t01_test.cpp#L110) · [`DecodeUcsOrCphsNameField`](../../card/records/codec/gsm_ucs_name_codec.cpp) · production_function_unit · sim_test_target_host

- 业务与输入　GSM7 压缩与 UCS2(0x80/0x81/0x82)/CPHS 拨号名解码 / 与 Legacy 同输入逐行比对。无外部状态；直接传入共享场景的 GSM7 与 80/81/82/CPHS 固定向量及 600 组固定种子输入
- 生产路径　DecodeUcsOrCphsNameField → DecodeCphs7BitName → DecodeGsm7BitName
- 替身　无；纯函数直测，期望值取自同场景真实 Legacy 执行
- 断言　逐行核对 GSM7 7 比特余位裁剪、80/81/82 内嵌 U+0000 截断、尾部 U+FFFF 裁剪及空结果回退 CPHS
- 边界　仅覆盖 GSM7/UCS/CPHS 纯解码；SPN/ADN 消费者联验分别归 P2.6-T04 与 P4.1
- 断点　[`DecodeUcsOrCphsNameField`](../../card/records/codec/gsm_ucs_name_codec.cpp) → [`DecodeGsm7BitName`](../../card/records/codec/gsm_ucs_name_codec.cpp)

### `TargetCodecCompatibility.NumberDecode`

[测试源码](../cases/target/migration/p2_4_t01_test.cpp#L63) · [`DecodeBcdNumber`](../../card/records/codec/number_bcd_codec.cpp) · production_function_unit · sim_test_target_host

- 业务与输入　号码 BCD 解码 / 与 Legacy 同输入逐行比对。无外部状态；直接传入共享场景的固定向量（含 FF 填充、非法半字节、越界与加号规则）和 600 组固定种子输入
- 生产路径　DecodeBcdNumber
- 替身　无；纯函数直测，期望值取自同场景真实 Legacy 执行
- 断言　逐行核对 ADN/Caller 字符表、FF 填充保留前缀、越界空返回及国际加号插入规则
- 边界　仅覆盖 BCD 号码纯解码；消费者接入与原生编译分别归对应后续任务
- 断点　[`DecodeBcdNumber`](../../card/records/codec/number_bcd_codec.cpp)

### `TargetCodecCompatibility.PlmnTlvDecode`

[测试源码](../cases/target/migration/p2_4_t02_test.cpp#L47) · [`SimTlvCursor::Next`](../../card/records/codec/plmn_tlv_codec.cpp) · production_function_unit · sim_test_target_host

- 业务与输入　PLMN 与 TLV 纯解析 / 与 Legacy 同输入逐行比对。无外部状态；直接传入共享场景固定向量（含 5/6 位 PLMN、未知 tag、单/双字节长度、00/FF 停止、截断及非法十六进制事实行）和 600 组固定种子输入
- 生产路径　SimTlvCursor::Next → DecodeBcdPlmn → SimTlvCursor::GetTagCode → SimTlvCursor::GetValueLength → SimTlvCursor::GetValue
- 替身　无；纯函数与值对象直测，期望值取自同场景真实 Legacy 执行
- 断言　逐行核对 PLMN 文本、TLV 标签、长度、值及在截断与结束标签处的停止位置
- 边界　仅覆盖 Target PLMN/TLV 纯解析；共享 ASN.1 维持 utils/codec 原归属，消费者接入与原生编译归后续任务
- 断点　[`SimTlvCursor::Next`](../../card/records/codec/plmn_tlv_codec.cpp)

### `TargetPrimary.C0AssignmentServiceAlreadyPrimary`

[测试源码](../cases/target/role_assignment/primary/c0_assignment_service_test.cpp#L227) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary C0 操作 / C0 Assignment Service Already Primary。显式槽、绑定和完成路由
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　RecordingAssignmentStore → SimAssignmentStore；StubPrimaryTopologyPort → SimPrimaryTopologyPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(request.owner, SimRequestOwner::Assignment) | EXPECT_EQ(f.completion.results.size(), 1u) | EXPECT_FALSE(f.service.ReadLegacyAssignment().primarySwitchInProgress)
- 边界　完整 SimModule、真实 Topology 和持久化/Radio
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimary.C0DifferentDomainsRejectNestedSharedRoleWrite`

[测试源码](../cases/target/role_assignment/primary/c0_assignment_service_test.cpp#L453) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary C0 操作 / C0 Different Domains Reject Nested Shared Role Write。显式槽、绑定和完成路由
- 生产路径　SimAssignmentService::StartPrimarySwitch ⇢ SimAssignmentService::SetDefaultRole
- 替身　RecordingAssignmentStore → SimAssignmentStore；StubPrimaryTopologyPort → SimPrimaryTopologyPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(completion.simResults_, (std::vector<int32_t> {-1, -1, storeFailed, storeFailed, 0})) | EXPECT_EQ(store.simRoleWrites_, 2u) | EXPECT_EQ(output.simNotifications_, (std::vector<std::string> {"primary:0", "data:0:1"}))
- 边界　完整 SimModule、真实 Topology 和持久化/Radio
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimary.C0KeepsUnfinishedWritesUncommittedAndQualified`

[测试源码](../cases/target/role_assignment/primary/c0_assignment_service_test.cpp#L523) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary C0 操作 / C0 Keeps Unfinished Writes Uncommitted And Qualified。显式槽、绑定和完成路由
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　RecordingAssignmentStore → SimAssignmentStore；StubPrimaryTopologyPort → SimPrimaryTopologyPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(data.service.ReadLegacyAssignment().lastPrimary.has_value()) | EXPECT_FALSE(data.service.ReadLegacyAssignment().lastData.has_value()) | EXPECT_TRUE(data.service.ReadLegacyAssignment().primarySwitchInProgress)
- 边界　完整 SimModule、真实 Topology 和持久化/Radio
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimary.C0OperationAdmissionRejectsOldEpochStepAndDuplicateCompletion`

[测试源码](../cases/target/role_assignment/primary/c0_assignment_service_test.cpp#L570) · [`SimRuntimeOperationStore::Begin`](../../infrastructure/request/runtime_operation_store.cpp) · component_integration · sim_test_target_host

- 业务与输入　Primary C0 操作 / C0 Operation Admission Rejects Old Epoch Step And Duplicate Completion。显式槽、绑定和完成路由
- 生产路径　SimRuntimeOperationStore::Begin ⇢ 后续输入/回执：SimRuntimeOperationStore::AcceptResult → SimRuntimeOperationStore::AcceptLateEvidence
- 替身　无
- 断言　EXPECT_TRUE(store.ClaimCompletion(request)) | EXPECT_FALSE(store.ClaimCompletion(request)) | EXPECT_EQ(operation->terminal, SimTerminalState::Succeeded)
- 边界　独立生产组件规则；完整 SimModule 与真实宿主调用
- 断点　[`SimRuntimeOperationStore::Begin`](../../infrastructure/request/runtime_operation_store.cpp)

### `TargetPrimary.C0OperationConsumesNotSentAndKeepsLateEvidenceSeparate`

[测试源码](../cases/target/role_assignment/primary/c0_assignment_service_test.cpp#L645) · [`SimRuntimeOperationStore::Begin`](../../infrastructure/request/runtime_operation_store.cpp) · component_integration · sim_test_target_host

- 业务与输入　Primary C0 操作 / C0 Operation Consumes Not Sent And Keeps Late Evidence Separate。显式槽、绑定和完成路由
- 生产路径　SimRuntimeOperationStore::Begin ⇢ 后续输入/回执：SimRuntimeOperationStore::AcceptResult → SimRuntimeOperationStore::AcceptLateEvidence
- 替身　无
- 断言　ASSERT_TRUE(store.TryMarkTerminal(request, SimTerminalState::NeedsReconciliation)) | EXPECT_FALSE(store.TryMarkTerminal(request, SimTerminalState::Succeeded)) | EXPECT_TRUE(store.ClaimCompletion(request))
- 边界　独立生产组件规则；完整 SimModule 与真实宿主调用
- 断点　[`SimRuntimeOperationStore::Begin`](../../infrastructure/request/runtime_operation_store.cpp)

### `TargetPrimary.C0PreservesPartialEffectsWhenStoreWriteFails`

[测试源码](../cases/target/role_assignment/primary/c0_assignment_service_test.cpp#L359) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary C0 操作 / C0 Preserves Partial Effects When Store Write Fails。显式槽、绑定和完成路由
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　RecordingAssignmentStore → SimAssignmentStore；StubPrimaryTopologyPort → SimPrimaryTopologyPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(primary.service.ReadLegacyAssignment().lastData.has_value()) | EXPECT_EQ(data.completion.results, (std::vector<int32_t> {0})) | EXPECT_EQ(data.output.notifications, (std::vector<std::string> {"primary:1", "data:1:1"}))
- 边界　完整 SimModule、真实 Topology 和持久化/Radio
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimary.C0RejectsConflictingRequestAndCanRestartAfterFailure`

[测试源码](../cases/target/role_assignment/primary/c0_assignment_service_test.cpp#L409) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary C0 操作 / C0 Rejects Conflicting Request And Can Restart After Failure。显式槽、绑定和完成路由
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　RecordingAssignmentStore → SimAssignmentStore；StubPrimaryTopologyPort → SimPrimaryTopologyPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　ASSERT_EQ(retry.completion.results.size(), 2u) | EXPECT_NE(retry.completion.results[0], 0) | EXPECT_EQ(retry.completion.results[1], 0)
- 边界　完整 SimModule、真实 Topology 和持久化/Radio
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimary.C0RejectsMissingInactiveOrChangedTopologyFacts`

[测试源码](../cases/target/role_assignment/primary/c0_assignment_service_test.cpp#L279) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary C0 操作 / C0 Rejects Missing Inactive Or Changed Topology Facts。显式槽、绑定和完成路由
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　RecordingAssignmentStore → SimAssignmentStore；StubPrimaryTopologyPort → SimPrimaryTopologyPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(omitted.store.userWrites, 0u) | ASSERT_EQ(omitted.completion.results.size(), 1u) | EXPECT_NE(omitted.completion.results[0], 0)
- 边界　完整 SimModule、真实 Topology 和持久化/Radio
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimary.C0RejectsUnknownStaleOrDifferentRadioObservation`

[测试源码](../cases/target/role_assignment/primary/c0_assignment_service_test.cpp#L328) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary C0 操作 / C0 Rejects Unknown Stale Or Different Radio Observation。显式槽、绑定和完成路由
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　RecordingAssignmentStore → SimAssignmentStore；StubPrimaryTopologyPort → SimPrimaryTopologyPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(f.output.notifications.empty()) | ASSERT_EQ(f.completion.results.size(), 1u) | EXPECT_NE(f.completion.results[0], 0)
- 边界　完整 SimModule、真实 Topology 和持久化/Radio
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimary.RadioStepRegistrationDoesNotRequireACardApplication`

[测试源码](../cases/target/role_assignment/primary/c0_assignment_service_test.cpp#L612) · [`SimRuntimeOperationStore::Begin`](../../infrastructure/request/runtime_operation_store.cpp) · component_integration · sim_test_target_host

- 业务与输入　Primary C0 操作 / Radio Step Registration Does Not Require A Card Application。显式槽、绑定和完成路由
- 生产路径　SimRuntimeOperationStore::Begin
- 替身　无
- 断言　EXPECT_FALSE(record->context.sentSession) | ASSERT_TRUE(store.AdvanceStep(original, 2, 0, std::nullopt)) | EXPECT_TRUE(store.RecordRadioStep({request, 2, 0}))
- 边界　独立生产组件规则；完整 SimModule 与真实宿主调用
- 断点　[`SimRuntimeOperationStore::Begin`](../../infrastructure/request/runtime_operation_store.cpp)

### `TargetPrimary.SharedWriteSetRejectsDifferentDomainButDisjointRoleAdvances`

[测试源码](../cases/target/role_assignment/primary/c0_assignment_service_test.cpp#L689) · [`SimAssignmentAggregate::AdmitRoleWriteSet`](../../role_assignment/assignment_aggregate.cpp) · component_integration · sim_test_target_host

- 业务与输入　Primary C0 操作 / Shared Write Set Rejects Different Domain But Disjoint Role Advances。显式槽、绑定和完成路由
- 生产路径　SimAssignmentAggregate::AdmitRoleWriteSet
- 替身　无
- 断言　EXPECT_TRUE(assignment.ReleaseRoleWriteSet(12, kVoiceParameters | kSmsParameters)) | EXPECT_TRUE(assignment.ReleaseRoleWriteSet(10, kPrimaryRoleWriteSet)) | EXPECT_TRUE(assignment.AdmitRoleWriteSet(11, kDefaultDataWriteSet))
- 边界　独立生产组件规则；完整 SimModule 与真实宿主调用
- 断点　[`SimAssignmentAggregate::AdmitRoleWriteSet`](../../role_assignment/assignment_aggregate.cpp)

### `TargetPrimaryB.BErrorKeepsPreviousRolesAndCompletesOriginalFailure`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L3370) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / B Error Keeps Previous Roles And Completes Original Failure。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::AcceptRadioStep
- 替身　RecordingRadioExecutionPort → SimRadioExecutionPort 或 FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(f.simOutput_.simRoles_.empty()) | EXPECT_EQ(f.simOutput_.simPhases_.back(),std::make_pair(std::string("done"),true)) | EXPECT_FALSE(f.simService_.ReadLegacyAssignment().primarySwitchInProgress)
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.BQueuedNormalEvidenceRemainsAttributableWhenTimeoutWins`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L3015) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / B Queued Normal Evidence Remains Attributable When Timeout Wins。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimResourceRadioRuntime::AcceptDeviceResult → SimAssignmentService::AcceptPrimarySwitchTimeout
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {kLegacyLocalPointerNull})) | EXPECT_TRUE(fixture.simOutput_.simRoles_.empty()) | EXPECT_FALSE(fixture.simService_->ReadLegacyAssignment().lastPrimary)
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.BSuccessCommitsOnlyAfterMatchingReply`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L743) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / B Success Commits Only After Matching Reply。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::AcceptRadioStep → SimAssignmentService::AcceptPrimarySwitchTimeout
- 替身　RecordingRadioExecutionPort → SimRadioExecutionPort 或 FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(f.simOutput_.simPhases_.back(),std::make_pair(std::string("done"),true)) | EXPECT_EQ(roleVisible, true) | EXPECT_FALSE(f.simService_.ReadLegacyAssignment().primarySwitchInProgress)
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.BSynchronousRecoveryBeforeUnknownHandoffReturnsPreservesEvidence`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L3053) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / B Synchronous Recovery Before Unknown Handoff Returns Preserves Evidence。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimResourceRadioRuntime::AcceptDeviceResult
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained()) | EXPECT_TRUE(fixture.simOutput_.simRoles_.empty()) | EXPECT_TRUE(fixture.simCompletion_.simResults_.empty())
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.BTimeoutAt45000KeepsRolesAndRejectsLateReply`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L3400) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / B Timeout At45000 Keeps Roles And Rejects Late Reply。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::AcceptPrimarySwitchTimeout → SimAssignmentService::AcceptRadioStep → SimAssignmentService::AcceptLateRadioEvidence
- 替身　RecordingRadioExecutionPort → SimRadioExecutionPort 或 FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_FALSE(f.simService_.ReadLegacyAssignment().primarySwitchInProgress) | EXPECT_EQ(f.simCompletion_.simResults_.size(),2u) | EXPECT_NE(f.simCompletion_.simResults_.back(),0)
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.BindingChangeAndUnknownEffectsPreserveIsolation`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L3440) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Binding Change And Unknown Effects Preserve Isolation。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::AcceptRadioStep → SimAssignmentService::AcceptLateRadioEvidence
- 替身　RecordingRadioExecutionPort → SimRadioExecutionPort 或 FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(conflict.output.roles.empty()) | ASSERT_EQ(conflict.completion.results.size(),2u) | EXPECT_EQ(conflict.completion.results.size(),2u)
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.C0ReentrantPrimaryNotificationCannotAdmitConflictingRequest`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L3596) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / C0 Reentrant Primary Notification Cannot Admit Conflicting Request。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　RecordingRadioExecutionPort → SimRadioExecutionPort 或 FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{-1,0})) | EXPECT_EQ(f.simOutput_.simRoles_,(std::vector<std::string>{"primary","data"}))
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.C1BackgroundRetryUsesControlledAsyncScheduler`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L4015) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / C1 Background Retry Uses Controlled Async Scheduler。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　RecordingRadioExecutionPort → SimRadioExecutionPort 或 FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{kLegacyLocalPointerNull})) | EXPECT_EQ(f.simOutput_.simPhases_.size(),12u) | EXPECT_EQ(f.simCompletion_.simResults_.size(),1u)
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.C1BindingChangeRestoresPrewrittenPrimaryParameters`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L3628) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / C1 Binding Change Restores Prewritten Primary Parameters。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::AcceptRadioStep
- 替身　RecordingRadioExecutionPort → SimRadioExecutionPort 或 FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{kLegacyLocalPointerNull})) | EXPECT_FALSE(f.simService_.ReadLegacyAssignment().primarySwitchInProgress) | EXPECT_TRUE(f.simOutput_.simRoles_.empty())
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.C1BindingRevocationAfterSlotPrewriteRestoresOriginalKeysWithoutCheck`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L3897) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / C1 Binding Revocation After Slot Prewrite Restores Original Keys Without Check。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(fixture.simOutput_.simRoles_.empty()) | EXPECT_FALSE(fixture.simService_->ReadPrimaryProjectionReceipt()) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t>{kLegacyLocalPointerNull}))
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.C1BuffersSynchronousUpdateErrorAndNotifySeparately`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L1647) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / C1 Buffers Synchronous Update Error And Notify Separately。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimResourceRadioRuntime::AcceptDeviceResult
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(fixture.ResultAt(4 + member, SimEffectKnowledge::ConfirmedApplied, 0)) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t>{kLegacyLocalPointerNull})) | EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained())
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.C1CheckFailureRestoresAndExhaustsFiveRetries`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L4458) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / C1 Check Failure Restores And Exhausts Five Retries。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::AcceptRadioStep
- 替身　RecordingRadioExecutionPort → SimRadioExecutionPort 或 FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(f.simOutput_.simPhases_.size(),12u) | EXPECT_FALSE(phase.second) | EXPECT_TRUE(f.simOutput_.simRoles_.empty())
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.C1CompletedPrewriteErrorKeepsLegacyReturnSemantics`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L1963) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / C1 Completed Prewrite Error Keeps Legacy Return Semantics。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(fixture.ResultAt(5, SimEffectKnowledge::ConfirmedApplied, 0)) | EXPECT_EQ(fixture.simService_->ReadLegacyAssignment().lastPrimary, SimSlotId {1}) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {0}))
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.C1ConfirmedUnsentFirstCheckRestoresOriginalPrewrite`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L3935) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / C1 Confirmed Unsent First Check Restores Original Prewrite。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(fixture.simService_->ReadLegacyAssignment().lastPrimary, SimSlotId {0}) | EXPECT_EQ(fixture.simOutput_.simPhases_, (std::vector<std::pair<std::string, bool>> {{"start", false}, {"done", false}})) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t>{kLegacyLocalPointerNull}))
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.C1DataReportUsesTheAlreadyAdmittedPublication`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L1888) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / C1 Data Report Uses The Already Admitted Publication。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(fixture.ResultAt(5, SimEffectKnowledge::ConfirmedApplied, 0)) | EXPECT_FALSE(fixture.topology.FindBinding({1})) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {0}))
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.C1DestroyedOwnerRejectsQueuedRetryWithoutUaf`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L4282) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / C1 Destroyed Owner Rejects Queued Retry Without Uaf。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　RecordingRadioExecutionPort → SimRadioExecutionPort 或 FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(f.simRadio_.simRequests_.size(),4u) | EXPECT_EQ(f.simCompletion_.simResults_.size(),1u) | EXPECT_EQ(f.simScheduler_.Audit().rejected,1u)
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.C1FailedSnapshotReadNeverActsLikeConfirmedEmptyOldValue`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L3823) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / C1 Failed Snapshot Read Never Acts Like Confirmed Empty Old Value。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(fixture.simParameters_.simWrites_.empty()) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t>{-1}))
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.C1FinalStoreFollowsOriginalPublicationOrder`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L1796) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / C1 Final Store Follows Original Publication Order。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(fixture.simService_->ReadLegacyAssignment().lastPrimary, SimSlotId {1}) | EXPECT_EQ(fixture.simService_->ReadLegacyAssignment().lastData, SimSlotId {1}) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {0}))
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.C1FinalUnknownDataRetainsOriginalStoreResponsibility`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L1837) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / C1 Final Unknown Data Retains Original Store Responsibility。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimPrimaryHostLifecycle::StopAcceptingAndDrain → SimAssignmentService::ReconcileTrackedParameter
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained()) | EXPECT_EQ(fixture.simOutput_.simRoles_, (std::vector<std::string> {"primary"})) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {kLegacyLocalPointerNull}))
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.C1InlineRepliesFinishWithoutAccessingRetiredRound`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L1469) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / C1 Inline Replies Finish Without Accessing Retired Round。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimResourceRadioRuntime::AcceptDeviceResult
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(phases, (std::vector<uint32_t>{1, 1, 2, 2, 4, 4})) | EXPECT_EQ(f.simCompletion_.simResults_, (std::vector<int32_t>{0})) | EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_), SimResourceState::Available)
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.C1KnownUnappliedRestoreDoesNotProjectOldSlotOrRetry`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L3791) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / C1 Known Unapplied Restore Does Not Project Old Slot Or Retry。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　ASSERT_TRUE(fixture.simService_->ReadPrimaryProjectionReceipt()) | EXPECT_EQ(fixture.simService_->ReadLegacyAssignment().lastPrimary, SimSlotId {1}) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t>{kLegacyLocalPointerNull}))
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.C1LateUpdateErrorDoesNotRewriteSentComplete`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L1693) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / C1 Late Update Error Does Not Rewrite Sent Complete。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimResourceRadioRuntime::AcceptDeviceResult
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_FALSE(fixture.ResultAt(2, SimEffectKnowledge::ConfirmedNotApplied, kLegacyLocalPointerNull)) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t>{kLegacyLocalPointerNull})) | EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained())
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.C1MissingNativeCapabilityDoesNotPrepareParameters`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L1561) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / C1 Missing Native Capability Does Not Prepare Parameters。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(fixture.simParameters_.simWrites_.empty()) | EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained()) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {-1}))
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.C1RecoveryOfFirstRestoreKeyContinuesOriginalIccidBeforeReleasing`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L3717) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / C1 Recovery Of First Restore Key Continues Original Iccid Before Releasing。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::ReconcileTrackedParameter
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_FALSE(fixture.simService_->ReadPrimaryProjectionReceipt()) | EXPECT_EQ(fixture.simService_->ReadLegacyAssignment().lastPrimary, SimSlotId {0}) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t>{kLegacyLocalPointerNull}))
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.C1RetainedUpdateAckCannotReplaceMissingMemberRecovery`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L1753) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / C1 Retained Update Ack Cannot Replace Missing Member Recovery。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::AcceptPrimarySwitchTimeout
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　重复 UPDATE 回包不能替代缺少的成员；原轮继续发 COMPLETE，全部回执到达才排空；调用者只收到一次超时结果
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.C1RetryDueAndStopRaceDrainsCallbackBeforeResultDecision`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L4252) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / C1 Retry Due And Stop Race Drains Callback Before Result Decision。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　RecordingRadioExecutionPort → SimRadioExecutionPort 或 FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{kLegacyLocalPointerNull})) | EXPECT_EQ(f.simService_->HasPendingDeviceEffects(),activeRound) | EXPECT_TRUE(f.simService_->StopAcceptingAndCancelScheduledRetries() == drained)
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.C1RetryFreezesFreshNativeRoutesOnlyForNewAttempt`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L4102) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / C1 Retry Freezes Fresh Native Routes Only For New Attempt。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(fixture.ResultAt(9, SimEffectKnowledge::ConfirmedApplied, 0)) | EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained()) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t>{kLegacyLocalPointerNull}))
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.C1RetrySchedulerRejectsDuplicateAndBindingChange`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L4071) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / C1 Retry Scheduler Rejects Duplicate And Binding Change。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　RecordingRadioExecutionPort → SimRadioExecutionPort 或 FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(f.simCompletion_.simResults_.size(),1u) | EXPECT_FALSE(f.simService_->HasPendingDeviceEffects()) | EXPECT_FALSE(f.simScheduler_.RedeliverLastOnOwner(f.simService_))
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.C1RetrySchedulerStopCancelsAndOldEpochCannotRun`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L4213) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / C1 Retry Scheduler Stop Cancels And Old Epoch Cannot Run。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　RecordingRadioExecutionPort → SimRadioExecutionPort 或 FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(f.simCompletion_.simResults_.size(),1u) | EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{kLegacyLocalPointerNull,-1}))
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.C1RevokedBindingCannotAcceptSuccessfulCompleteAsBusinessSuccess`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L1924) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / C1 Revoked Binding Cannot Accept Successful Complete As Business Success。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(fixture.simOutput_.simRoles_.empty()) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {kLegacyLocalPointerNull})) | EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained())
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.C1SchedulingTheOriginalRetryDoesNotHoldAssignmentCommitLock`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L4156) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / C1 Scheduling The Original Retry Does Not Hold Assignment Commit Lock。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(fixture.ResultAt(2, SimEffectKnowledge::ConfirmedApplied, 0)) | EXPECT_TRUE(completion.get()) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t>{kLegacyLocalPointerNull}))
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.C1SharedWriteQualificationBlocksC0InDifferentDomainUntilRelease`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L3555) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / C1 Shared Write Qualification Blocks C0 In Different Domain Until Release。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::AcceptRadioStep
- 替身　RecordingRadioExecutionPort → SimRadioExecutionPort 或 FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{-1})) | EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{-1,0})) | EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{-1,0,0}))
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.C1SnapshotDoesNotHoldAssignmentLockAndRechecksBinding`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L3968) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / C1 Snapshot Does Not Hold Assignment Lock And Rechecks Binding。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(fixture.simParameters_.simWrites_.empty()) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t>{-1}))
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.C1StopAndQueuedRadioCallbacksRemainOwnerSerialized`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L4380) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / C1 Stop And Queued Radio Callbacks Remain Owner Serialized。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::AcceptRadioStep
- 替身　RecordingRadioExecutionPort → SimRadioExecutionPort 或 FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_FALSE(service->StopAcceptingAndCancelScheduledRetries()) | EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{0})) | EXPECT_FALSE(f.simService_->HasPendingDeviceEffects())
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.C1StopDuringActiveRoundCancelsRetryAfterConfirmedComplete`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L4348) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / C1 Stop During Active Round Cancels Retry After Confirmed Complete。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::AcceptRadioStep
- 替身　RecordingRadioExecutionPort → SimRadioExecutionPort 或 FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_FALSE(f.simService_->HasPendingDeviceEffects()) | EXPECT_TRUE(f.simService_->StopAcceptingAndCancelScheduledRetries()) | EXPECT_EQ(f.simRadio_.simRequests_.size(),4u)
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.C1StopReportsDrainFailureUntilActiveDeviceResultEnds`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L4313) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / C1 Stop Reports Drain Failure Until Active Device Result Ends。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::AcceptRadioStep
- 替身　RecordingRadioExecutionPort → SimRadioExecutionPort 或 FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(f.simService_->StopAcceptingAndCancelScheduledRetries()) | EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{0})) | EXPECT_FALSE(f.simScheduler_.PostOwner([&] { ADD_FAILURE(); }))
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.C1StopWithCheckInFlightDoesNotAuthorizeAnotherPhase`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L2139) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / C1 Stop With Check In Flight Does Not Authorize Another Phase。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(fixture.ResultAt(member, SimEffectKnowledge::ConfirmedApplied, 0)) | EXPECT_TRUE(fixture.simOutput_.simRoles_.empty())
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.C1ThreePhaseSuccessRejectsStaleSession`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L3496) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / C1 Three Phase Success Rejects Stale Session。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::AcceptRadioStep
- 替身　RecordingRadioExecutionPort → SimRadioExecutionPort 或 FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{0})) | EXPECT_EQ(f.simOutput_.simRoles_,(std::vector<std::string>{"primary","data"})) | EXPECT_EQ(f.simOutput_.simPhases_,(std::vector<std::pair<std::string,bool>>{{"start",false},{"done",false}}))
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.C1UncertainPrewriteRetainsOriginalPrefixAndRestoresItAfterProof`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L3850) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / C1 Uncertain Prewrite Retains Original Prefix And Restores It After Proof。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::ReconcileTrackedParameter
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t>{kLegacyLocalPointerNull})) | EXPECT_FALSE(fixture.simService_->ReadPrimaryProjectionReceipt()) | EXPECT_EQ(fixture.simService_->ReadLegacyAssignment().lastPrimary, SimSlotId {0})
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.C1UncertainRollbackRetainsOriginalKeyAfterComplete`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L3666) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / C1 Uncertain Rollback Retains Original Key After Complete。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::ReconcileTrackedParameter
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(fixture.simOutput_.simPhases_, (std::vector<std::pair<std::string, bool>> {{"start", false}, {"done", false}})) | EXPECT_FALSE(fixture.simService_->ReadPrimaryProjectionReceipt()) | EXPECT_TRUE(fixture.simOutput_.simRoles_.empty())
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.C1UnknownDoesNotScheduleRetry`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L4425) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / C1 Unknown Does Not Schedule Retry。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::AcceptRadioStep → SimAssignmentService::AcceptLateRadioEvidence
- 替身　RecordingRadioExecutionPort → SimRadioExecutionPort 或 FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{kLegacyLocalPointerNull})) | EXPECT_EQ(f.simCompletion_.simResults_.size(),1u)
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.C1UpdateErrorAckAndNotifyHaveIndependentResponsibilities`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L1588) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / C1 Update Error Ack And Notify Have Independent Responsibilities。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimResourceRadioRuntime::AcceptDeviceResult
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(fixture.simOutput_.simRoles_.empty()) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t>{kLegacyLocalPointerNull})) | EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained())
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.ConflictingNativeMemberRoutesRejectBeforeStoreAndSubmit`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L1994) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Conflicting Native Member Routes Reject Before Store And Submit。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(fixture.simParameters_.simWrites_.empty()) | EXPECT_EQ(fixture.simCompletion_.simResults_, std::vector<int32_t> {-1}) | EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained())
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.DeviceSuccessDoesNotRetireUncertainPrimaryParameter`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L2661) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Device Success Does Not Retire Uncertain Primary Parameter。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::ReconcileTrackedParameter
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {kLegacyLocalPointerNull})) | EXPECT_FALSE(fixture.simService_->ReadPrimaryProjectionReceipt()) | EXPECT_FALSE(fixture.simService_->ReadLegacyAssignment().lastPrimary)
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.HostLifecycleCancelsQueuedRetryAndOldEpochCannotRun`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L1065) · [`SimPrimaryHostLifecycle::StopAcceptingAndDrain`](../../infrastructure/assembly/primary_host_lifecycle.cpp) · component_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Host Lifecycle Cancels Queued Retry And Old Epoch Cannot Run。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimPrimaryHostLifecycle::StopAcceptingAndDrain
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_FALSE(f.simScheduler_.PostOwner([&] { ADD_FAILURE(); })) | EXPECT_FALSE(f.simService_->AcceptScheduledProtocolRetry({request,1,1})) | EXPECT_EQ(f.simPlatform_.simRequests_.size(),4u)
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimPrimaryHostLifecycle::StopAcceptingAndDrain`](../../infrastructure/assembly/primary_host_lifecycle.cpp)

### `TargetPrimaryB.HostLifecycleCloseIntentRejectsStartBeforeOwnerSeal`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L866) · [`SimPrimaryHostLifecycle::StopAcceptingAndDrain`](../../infrastructure/assembly/primary_host_lifecycle.cpp) · component_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Host Lifecycle Close Intent Rejects Start Before Owner Seal。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimPrimaryHostLifecycle::StopAcceptingAndDrain ⇢ 后续输入/回执：SimAssignmentService::StartPrimarySwitch → SimResourceRadioRuntime::AcceptDeviceResult
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{-1})) | EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{-1,0}))
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimPrimaryHostLifecycle::StopAcceptingAndDrain`](../../infrastructure/assembly/primary_host_lifecycle.cpp)

### `TargetPrimaryB.HostLifecycleConcurrentStopCannotDrainBeforeSeals`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L933) · [`SimPrimaryHostLifecycle::StopAcceptingAndDrain`](../../infrastructure/assembly/primary_host_lifecycle.cpp) · component_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Host Lifecycle Concurrent Stop Cannot Drain Before Seals。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimPrimaryHostLifecycle::StopAcceptingAndDrain
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　ASSERT_TRUE(f.simScheduler_.WaitStopEntered()) | ASSERT_TRUE(f.simScheduler_.WaitOwnerIdle())
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimPrimaryHostLifecycle::StopAcceptingAndDrain`](../../infrastructure/assembly/primary_host_lifecycle.cpp)

### `TargetPrimaryB.HostLifecycleConcurrentStopHasOneCleaner`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L966) · [`SimPrimaryHostLifecycle::StopAcceptingAndDrain`](../../infrastructure/assembly/primary_host_lifecycle.cpp) · component_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Host Lifecycle Concurrent Stop Has One Cleaner。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimPrimaryHostLifecycle::StopAcceptingAndDrain
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(f.simService_->IsStoppingPrimaryRequests()) | ASSERT_TRUE(f.simScheduler_.WaitOwnerIdle()) | EXPECT_TRUE(f.ResultAt(0,SimEffectKnowledge::ConfirmedApplied,0))
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimPrimaryHostLifecycle::StopAcceptingAndDrain`](../../infrastructure/assembly/primary_host_lifecycle.cpp)

### `TargetPrimaryB.HostLifecycleDoesNotStopUnrelatedSharedRilConsumer`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L1130) · [`SimPrimaryHostLifecycle::StopAcceptingAndDrain`](../../infrastructure/assembly/primary_host_lifecycle.cpp) · component_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Host Lifecycle Does Not Stop Unrelated Shared Ril Consumer。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimPrimaryHostLifecycle::StopAcceptingAndDrain
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(f.simPlatform_.unrelatedRilRequests,1u) | EXPECT_EQ(request.epoch,SimRuntimeEpoch({6,2})) | EXPECT_EQ(f.simPlatform_.simRequests_.size(),1u)
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimPrimaryHostLifecycle::StopAcceptingAndDrain`](../../infrastructure/assembly/primary_host_lifecycle.cpp)

### `TargetPrimaryB.HostLifecycleHandoffUnknownKeepsDeviceResponsibility`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L1319) · [`SimPrimaryHostLifecycle::StopAcceptingAndDrain`](../../infrastructure/assembly/primary_host_lifecycle.cpp) · component_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Host Lifecycle Handoff Unknown Keeps Device Responsibility。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimPrimaryHostLifecycle::StopAcceptingAndDrain
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Quarantined) | EXPECT_TRUE(f.simRadio_.ReadResourceState(f.simKey_))
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimPrimaryHostLifecycle::StopAcceptingAndDrain`](../../infrastructure/assembly/primary_host_lifecycle.cpp)

### `TargetPrimaryB.HostLifecycleOldAndNewInstancesRemainIsolated`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L1164) · [`SimPrimaryHostLifecycle::StopAcceptingAndDrain`](../../infrastructure/assembly/primary_host_lifecycle.cpp) · component_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Host Lifecycle Old And New Instances Remain Isolated。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimPrimaryHostLifecycle::StopAcceptingAndDrain
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(oldHost.ResultAt(0,SimEffectKnowledge::ConfirmedApplied,0)) | EXPECT_TRUE(newHost.ResultAt(0,SimEffectKnowledge::ConfirmedApplied,0)) | EXPECT_EQ(newHost.completion.results,(std::vector<int32_t>{0}))
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimPrimaryHostLifecycle::StopAcceptingAndDrain`](../../infrastructure/assembly/primary_host_lifecycle.cpp)

### `TargetPrimaryB.HostLifecycleOldHandleRejectedAndAcceptedRequestCompletes`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L827) · [`SimPrimaryHostLifecycle::StopAcceptingAndDrain`](../../infrastructure/assembly/primary_host_lifecycle.cpp) · component_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Host Lifecycle Old Handle Rejected And Accepted Request Completes。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimPrimaryHostLifecycle::StopAcceptingAndDrain ⇢ 后续输入/回执：SimAssignmentService::StartPrimarySwitch
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(f.ResultAt(0,SimEffectKnowledge::ConfirmedApplied,0)) | EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{-1,0})) | EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Available)
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimPrimaryHostLifecycle::StopAcceptingAndDrain`](../../infrastructure/assembly/primary_host_lifecycle.cpp)

### `TargetPrimaryB.HostLifecycleOwnerDispatchFailureIsNotDeviceDrain`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L1000) · [`SimPrimaryHostLifecycle::StopAcceptingAndDrain`](../../infrastructure/assembly/primary_host_lifecycle.cpp) · component_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Host Lifecycle Owner Dispatch Failure Is Not Device Drain。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimPrimaryHostLifecycle::StopAcceptingAndDrain
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_FALSE(f.ResultAt(0,SimEffectKnowledge::ConfirmedApplied,0)) | EXPECT_TRUE(f.simRadio_.DeviceResourcesDrained())
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimPrimaryHostLifecycle::StopAcceptingAndDrain`](../../infrastructure/assembly/primary_host_lifecycle.cpp)

### `TargetPrimaryB.HostLifecyclePostedSealOutlivesCoordinator`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L904) · [`SimPrimaryHostLifecycle::StopAcceptingAndDrain`](../../infrastructure/assembly/primary_host_lifecycle.cpp) · component_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Host Lifecycle Posted Seal Outlives Coordinator。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimPrimaryHostLifecycle::StopAcceptingAndDrain
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　ASSERT_TRUE(f.simScheduler_.WaitOwnerIdle()) | EXPECT_TRUE(f.simService_->IsStoppingPrimaryRequests())
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimPrimaryHostLifecycle::StopAcceptingAndDrain`](../../infrastructure/assembly/primary_host_lifecycle.cpp)

### `TargetPrimaryB.HostLifecycleQuarantinedResultIsNotDrained`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L1352) · [`SimPrimaryHostLifecycle::StopAcceptingAndDrain`](../../infrastructure/assembly/primary_host_lifecycle.cpp) · component_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Host Lifecycle Quarantined Result Is Not Drained。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimPrimaryHostLifecycle::StopAcceptingAndDrain
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_FALSE(f.ResultAt(0,SimEffectKnowledge::ConfirmedApplied,0,false,false,false)) | EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Quarantined)
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimPrimaryHostLifecycle::StopAcceptingAndDrain`](../../infrastructure/assembly/primary_host_lifecycle.cpp)

### `TargetPrimaryB.HostLifecycleStopAndExternalResultRaceCompletesOnce`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L1234) · [`SimPrimaryHostLifecycle::StopAcceptingAndDrain`](../../infrastructure/assembly/primary_host_lifecycle.cpp) · component_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Host Lifecycle Stop And External Result Race Completes Once。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimPrimaryHostLifecycle::StopAcceptingAndDrain ⇢ 后续输入/回执：SimAssignmentService::AcceptRadioStep → SimAssignmentService::AcceptPrimarySwitchTimeout
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_FALSE(service->AcceptPrimarySwitchTimeout(result.step.request,0)) | EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{0}))
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimPrimaryHostLifecycle::StopAcceptingAndDrain`](../../infrastructure/assembly/primary_host_lifecycle.cpp)

### `TargetPrimaryB.HostLifecycleStopAndLateEvidencePreserveOriginalCompletion`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L1277) · [`SimPrimaryHostLifecycle::StopAcceptingAndDrain`](../../infrastructure/assembly/primary_host_lifecycle.cpp) · component_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Host Lifecycle Stop And Late Evidence Preserve Original Completion。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimPrimaryHostLifecycle::StopAcceptingAndDrain ⇢ 后续输入/回执：SimAssignmentService::AcceptRadioStep → SimAssignmentService::AcceptLateRadioEvidence
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　ASSERT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{83886087})) | EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{83886087}))
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimPrimaryHostLifecycle::StopAcceptingAndDrain`](../../infrastructure/assembly/primary_host_lifecycle.cpp)

### `TargetPrimaryB.HostLifecycleStopDuringC1CheckPreservesMemberResponsibility`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L1201) · [`SimPrimaryHostLifecycle::StopAcceptingAndDrain`](../../infrastructure/assembly/primary_host_lifecycle.cpp) · component_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Host Lifecycle Stop During C1 Check Preserves Member Responsibility。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimPrimaryHostLifecycle::StopAcceptingAndDrain
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(f.ResultAt(0,SimEffectKnowledge::ConfirmedApplied,0)) | EXPECT_TRUE(f.ResultAt(1,SimEffectKnowledge::ConfirmedApplied,0))
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimPrimaryHostLifecycle::StopAcceptingAndDrain`](../../infrastructure/assembly/primary_host_lifecycle.cpp)

### `TargetPrimaryB.HostLifecycleStopOnEmptyHostIsIdempotent`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L1036) · [`SimPrimaryHostLifecycle::StopAcceptingAndDrain`](../../infrastructure/assembly/primary_host_lifecycle.cpp) · component_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Host Lifecycle Stop On Empty Host Is Idempotent。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimPrimaryHostLifecycle::StopAcceptingAndDrain
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　ASSERT_TRUE(f.simScheduler_.WaitOwnerIdle()) | EXPECT_TRUE(lifecycle.IsStopped()) | EXPECT_TRUE(f.simRadio_.DeviceResourcesDrained())
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimPrimaryHostLifecycle::StopAcceptingAndDrain`](../../infrastructure/assembly/primary_host_lifecycle.cpp)

### `TargetPrimaryB.HostLifecycleStopRequestedFromOwnerCallbackDoesNotJoinSelf`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L1097) · [`SimPrimaryHostLifecycle::StopAcceptingAndDrain`](../../infrastructure/assembly/primary_host_lifecycle.cpp) · component_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Host Lifecycle Stop Requested From Owner Callback Does Not Join Self。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimPrimaryHostLifecycle::StopAcceptingAndDrain
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　ASSERT_TRUE(f.simScheduler_.PostRadioOwnerTask([&] { result.set_value(lifecycle.StopAcceptingAndDrain()); })) | EXPECT_TRUE(f.ResultAt(0,SimEffectKnowledge::ConfirmedApplied,0))
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimPrimaryHostLifecycle::StopAcceptingAndDrain`](../../infrastructure/assembly/primary_host_lifecycle.cpp)

### `TargetPrimaryB.PlatformHandoffDoesNotHoldAssignmentCommitLock`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L2326) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Platform Handoff Does Not Hold Assignment Commit Lock。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(readyWhileBlocked, std::future_status::ready) | EXPECT_TRUE(inspect.get())
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.RadioProtocolsUseNativeMembersInsteadOfEndpointCount`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L1512) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Radio Protocols Use Native Members Instead Of Endpoint Count。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(fixture.simCompletion_.simResults_, std::vector<int32_t> {0}) | EXPECT_EQ(fixture.simRadio_.SubmittedCommands(), 6u) | EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained())
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.RejectsWrongAssociationAndDoesNotAdvanceNewRequest`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L4516) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Rejects Wrong Association And Does Not Advance New Request。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::AcceptRadioStep
- 替身　RecordingRadioExecutionPort → SimRadioExecutionPort 或 FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{kLegacyLocalPointerNull})) | EXPECT_EQ(f.simCompletion_.simResults_.size(),1u) | EXPECT_EQ(f.simCompletion_.simResults_.back(),0)
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.RemovedBindingDeniesSendEvenWhenNativeRoutesStayCurrent`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L2062) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Removed Binding Denies Send Even When Native Routes Stay Current。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained()) | EXPECT_EQ(fixture.simRadio_.ReadResourceState(fixture.simKey_), SimResourceState::Available) | EXPECT_TRUE(fixture.simOutput_.simRoles_.empty())
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.ResourceBarrierBEndsBeforeResultIsDelivered`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L2747) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Resource Barrier B Ends Before Result Is Delivered。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Available) | EXPECT_FALSE(f.ResultAt(0,SimEffectKnowledge::ConfirmedApplied,0)) | EXPECT_EQ(f.simRadio_.RejectedStaleResults(),1u)
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.ResourceBarrierBTimeoutQuarantinesUntilRealRecovery`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L2866) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Resource Barrier B Timeout Quarantines Until Real Recovery。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::AcceptPrimarySwitchTimeout
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Quarantined) | EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{kLegacyLocalPointerNull}))
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.ResourceBarrierC1AutomaticallyRetriesOnlyAfterEachPhaseEnded`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L3195) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Resource Barrier C1 Automatically Retries Only After Each Phase Ended。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{kLegacyLocalPointerNull})) | EXPECT_EQ(f.simOutput_.simPhases_.size(),12u) | EXPECT_TRUE(f.simRadio_.DeviceResourcesDrained())
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.ResourceBarrierC1UpdateNotifyCannotCompleteWithoutReuseEvidence`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L3244) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Resource Barrier C1 Update Notify Cannot Complete Without Reuse Evidence。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(f.ResultAt(2,SimEffectKnowledge::ConfirmedApplied,0,true,true,true,true)) | EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Available) | EXPECT_EQ(f.simCompletion_.simResults_.size(),1u)
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.ResourceBarrierCheckingBlocksSendUntilInitialRecovery`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L785) · [`SimResourceRadioRuntime::SwitchPrimaryRadio`](../../device/resource/resource_radio_runtime.cpp) · component_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Resource Barrier Checking Blocks Send Until Initial Recovery。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimResourceRadioRuntime::SwitchPrimaryRadio
- 替身　RecordingRadioExecutionPort → SimRadioExecutionPort 或 FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(radio.ReadResourceState(key),SimResourceState::Checking) | EXPECT_EQ(radio.ReadResourceState(key),SimResourceState::Available)
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimResourceRadioRuntime::SwitchPrimaryRadio`](../../device/resource/resource_radio_runtime.cpp)

### `TargetPrimaryB.ResourceBarrierConfirmedNotSentReturnsAvailable`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L2571) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Resource Barrier Confirmed Not Sent Returns Available。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(f.simCompletion_.simResults_, (std::vector<int32_t> {kLegacyLocalPointerNull})) | EXPECT_TRUE(f.ResultAt(0, SimEffectKnowledge::ConfirmedApplied, 0)) | EXPECT_EQ(f.simCompletion_.simResults_, (std::vector<int32_t> {kLegacyLocalPointerNull, 0}))
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.ResourceBarrierDoesNotScheduleRetryBeforeCompleteMembersEnd`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L3283) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Resource Barrier Does Not Schedule Retry Before Complete Members End。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(f.ResultAt(2,SimEffectKnowledge::ConfirmedApplied,0)) | EXPECT_TRUE(f.ResultAt(3,SimEffectKnowledge::ConfirmedApplied,0)) | EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Available)
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.ResourceBarrierIsNotAcquiredForC0`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L2546) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Resource Barrier Is Not Acquired For C0。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Available) | EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{0}))
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.ResourceBarrierLateBResultRecoversOnlyWithCurrentStateProof`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L2984) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Resource Barrier Late B Result Recovers Only With Current State Proof。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::AcceptPrimarySwitchTimeout
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Available) | EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{kLegacyLocalPointerNull})) | EXPECT_FALSE(f.simService_->ReadLegacyAssignment().lastPrimary.has_value())
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.ResourceBarrierRejectsDuplicateMemberSubmission`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L2840) · [`SimResourceRadioRuntime::SwitchPrimaryRadio`](../../device/resource/resource_radio_runtime.cpp) · component_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Resource Barrier Rejects Duplicate Member Submission。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimResourceRadioRuntime::SwitchPrimaryRadio
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(f.simRadio_.SwitchPrimaryRadio(duplicate, kOnlyRadioQualification), SimRadioSubmitDisposition::HandoffUnknown) | EXPECT_EQ(f.simPlatform_.simRequests_.size(),2u) | EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::InFlight)
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimResourceRadioRuntime::SwitchPrimaryRadio`](../../device/resource/resource_radio_runtime.cpp)

### `TargetPrimaryB.ResourceBarrierRejectsWrongBindingWithoutReleasingLease`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L2780) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Resource Barrier Rejects Wrong Binding Without Releasing Lease。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimResourceRadioRuntime::AcceptDeviceResult
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(f.ResultAt(0,SimEffectKnowledge::ConfirmedApplied,0)) | EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Available) | EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{0}))
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.ResourceBarrierStopSeparatesOwnerAndDeviceDrain`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L3341) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Resource Barrier Stop Separates Owner And Device Drain。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(f.ResultAt(0,SimEffectKnowledge::ConfirmedApplied,0)) | EXPECT_TRUE(f.simRadio_.DeviceResourcesDrained()) | EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{0}))
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.ResourceC1ConcurrentMemberCallbacksStayOwnerSerialized`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L3157) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Resource C1 Concurrent Member Callbacks Stay Owner Serialized。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimResourceRadioRuntime::AcceptDeviceResult
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　ASSERT_TRUE(f.simScheduler_.WaitOwnerIdle()) | EXPECT_EQ(f.simPlatform_.simRequests_.size(),4u) | EXPECT_TRUE(f.simRadio_.ReadResourceState(f.simKey_)==SimResourceState::InFlight)
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.ResourceCallbackAfterOwnerDestructionCannotAccessDanglingSink`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L3313) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Resource Callback After Owner Destruction Cannot Access Dangling Sink。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(f.ResultAt(0,SimEffectKnowledge::ConfirmedApplied,0)) | EXPECT_EQ(f.simCompletion_.simResults_.size(),0u) | EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Available)
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.ResourceHandoffAcceptedRequiresExpectedSerial`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L1383) · [`SimResourceRadioRuntime::SwitchPrimaryRadio`](../../device/resource/resource_radio_runtime.cpp) · component_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Resource Handoff Accepted Requires Expected Serial。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimResourceRadioRuntime::SwitchPrimaryRadio
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(f.simRadio_.SwitchPrimaryRadio(request, kOnlyRadioQualification), SimRadioSubmitDisposition::HandoffUnknown) | EXPECT_EQ(f.simPlatform_.simRequests_.size(),1u) | EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Quarantined)
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimResourceRadioRuntime::SwitchPrimaryRadio`](../../device/resource/resource_radio_runtime.cpp)

### `TargetPrimaryB.ResourceRejectsOldSerialOnCurrentTransportToken`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L2811) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Resource Rejects Old Serial On Current Transport Token。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimResourceRadioRuntime::AcceptDeviceResult
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_FALSE(f.simRadio_.AcceptDeviceResult({sent.first,response,true,true})) | EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::InFlight) | EXPECT_EQ(f.simRadio_.RejectedStaleResults(),2u)
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.ResourceRequiresDispatcherBeforeProductSubmit`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L3131) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Resource Requires Dispatcher Before Product Submit。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(f.simPlatform_.simRequests_.size(),0u)
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.ResourceRetainsOwnerDeliveryWhenDispatchIsStopped`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L3099) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Resource Retains Owner Delivery When Dispatch Is Stopped。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Available) | EXPECT_TRUE(f.simService_->ReadLegacyAssignment().primarySwitchInProgress) | EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{0}))
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.ResourceStopSealsUnsubmittedMembersAndRetainsOriginalTransmission`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L2500) · [`SimResourceRadioRuntime::SwitchPrimaryRadio`](../../device/resource/resource_radio_runtime.cpp) · component_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Resource Stop Seals Unsubmitted Members And Retains Original Transmission。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimResourceRadioRuntime::SwitchPrimaryRadio ⇢ 后续输入/回执：SimResourceRadioRuntime::AcceptDeviceResult
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_FALSE(fixture.simRadio_.DeviceResourcesDrained()) | EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained()) | EXPECT_EQ(fixture.simRadio_.ReadResourceState(fixture.simKey_), SimResourceState::Available)
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimResourceRadioRuntime::SwitchPrimaryRadio`](../../device/resource/resource_radio_runtime.cpp)

### `TargetPrimaryB.ResourceSubmitConfirmedNotSentRejectsContradictoryCallback`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L2412) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Resource Submit Confirmed Not Sent Rejects Contradictory Callback。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimResourceRadioRuntime::AcceptDeviceResult
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Quarantined) | EXPECT_TRUE(f.simCompletion_.simResults_.empty())
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.ResourceSubmitDuplicatesDeduplicateAndConflictsQuarantine`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L2369) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Resource Submit Duplicates Deduplicate And Conflicts Quarantine。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimResourceRadioRuntime::AcceptDeviceResult
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(duplicate.radio.ReadResourceState(duplicate.key),SimResourceState::Available) | EXPECT_EQ(conflict.radio.ReadResourceState(conflict.key),SimResourceState::Quarantined) | EXPECT_TRUE(conflict.completion.results.empty())
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.ResourceSubmitMemberCannotDuplicateOrReleaseAnotherInSubmit`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L2441) · [`SimResourceRadioRuntime::SwitchPrimaryRadio`](../../device/resource/resource_radio_runtime.cpp) · component_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Resource Submit Member Cannot Duplicate Or Release Another In Submit。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimResourceRadioRuntime::SwitchPrimaryRadio ⇢ 后续输入/回执：SimResourceRadioRuntime::AcceptDeviceResult
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(rivalCalls, 0u) | EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_), SimResourceState::Quarantined) | EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_), SimResourceState::Available)
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimResourceRadioRuntime::SwitchPrimaryRadio`](../../device/resource/resource_radio_runtime.cpp)

### `TargetPrimaryB.ResourceSubmitResponseBeforeReturnIsBufferedUntilHandoffClassified`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L1439) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Resource Submit Response Before Return Is Buffered Until Handoff Classified。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimResourceRadioRuntime::AcceptDeviceResult
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_),SimResourceState::Available) | EXPECT_EQ(f.simCompletion_.simResults_,(std::vector<int32_t>{0}))
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.ResourceSubmitUnknownQuarantinesInsteadOfConfirmedCancel`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L1409) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Resource Submit Unknown Quarantines Instead Of Confirmed Cancel。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::AcceptPrimarySwitchTimeout
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(f.simCompletion_.simResults_.empty()) | EXPECT_EQ(f.simCompletion_.simResults_, (std::vector<int32_t> {kLegacyLocalPointerNull})) | EXPECT_EQ(f.simRadio_.ReadResourceState(f.simKey_), SimResourceState::Quarantined)
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.ResourceTimeoutDuringSubmitReleasesOnlyAfterConfirmedNotSent`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L2897) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Resource Timeout During Submit Releases Only After Confirmed Not Sent。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::AcceptPrimarySwitchTimeout → SimResourceRadioRuntime::AcceptDeviceResult
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(fixture.simRadio_.ReadResourceState(fixture.simKey_), SimResourceState::Available) | EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained()) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {kLegacyLocalPointerNull}))
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.ResourceTimeoutDuringSubmitRetainsAcceptedOrUnknownHandoff`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L2944) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Resource Timeout During Submit Retains Accepted Or Unknown Handoff。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::AcceptPrimarySwitchTimeout
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(fixture.ResultAt(0, SimEffectKnowledge::ConfirmedNotApplied, kLegacyLocalPointerNull, false, true, true, true)) | EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained()) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {kLegacyLocalPointerNull}))
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.RevocationAfterPermissionKeepsFirstMemberAndDeniesRemainingMembers`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L2101) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Revocation After Permission Keeps First Member And Denies Remaining Members。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(fixture.ResultAt(0, SimEffectKnowledge::ConfirmedApplied, 0, false, true, true, true)) | EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained()) | EXPECT_TRUE(fixture.simOutput_.simRoles_.empty())
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.RouteRevocationStopsUnsentMemberAndKeepsOriginalRound`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L2021) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Route Revocation Stops Unsent Member And Keeps Original Round。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(fixture.simCompletion_.simResults_.empty()) | EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained()) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {kLegacyLocalPointerNull}))
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.StopDuringTopologyQualificationDeniesFinalPermission`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L2171) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Stop During Topology Qualification Denies Final Permission。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　RecordingRadioExecutionPort → SimRadioExecutionPort 或 FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(fixture.simParameters_.simWrites_.size(), usesThreePhaseProtocol ? 0u : 1u) | EXPECT_EQ(fixture.simRadio_.SubmittedCommands(), 0u) | EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained())
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.SuccessfulDeviceEndAfterBindingRemovalCannotReportBusinessSuccess`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L2708) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Successful Device End After Binding Removal Cannot Report Business Success。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_FALSE(fixture.simService_->ReadLegacyAssignment().lastPrimary) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {kLegacyLocalPointerNull})) | EXPECT_TRUE(fixture.simRadio_.DeviceResourcesDrained())
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.TimeoutSealsPermissionBeforeBlockingInPlatformEnd`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L2245) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Timeout Seals Permission Before Blocking In Platform End。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::AcceptPrimarySwitchTimeout
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {-1, kLegacyLocalPointerNull})) | EXPECT_TRUE(fixture.ResultAt(0, SimEffectKnowledge::ConfirmedApplied, 0)) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {-1, kLegacyLocalPointerNull, 0}))
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetPrimaryB.UncertainPreferenceRetainsOriginalStoreReceiptWithoutRadioCommand`

[测试源码](../cases/target/role_assignment/primary/b_async_primary_test.cpp#L2604) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　Primary B/C1 协议及设备资源 / Uncertain Preference Retains Original Store Receipt Without Radio Command。受控 Radio 能力、请求代次和同一请求的回执/时序
- 生产路径　SimAssignmentService::StartPrimarySwitch ⇢ 后续输入/回执：SimAssignmentService::ReconcileTrackedParameter
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeAssignmentParameterPort → SimAssignmentParameterPort；FakeRetryScheduler → SimRetrySchedulerPort/SimRadioOwnerDispatchPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {kLegacyLocalPointerNull, -1})) | EXPECT_TRUE(fixture.ResultAt(0, SimEffectKnowledge::ConfirmedApplied, 0)) | EXPECT_EQ(fixture.simCompletion_.simResults_, (std::vector<int32_t> {kLegacyLocalPointerNull, -1, 0}))
- 边界　完整 SimModule、真实 Radio/RIL、系统参数和设备时间
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetRadioReceipt.EarlyDeliveryCannotOverwriteOriginalSubmitResult`

[测试源码](../cases/target/device/radio_receipt_test.cpp#L404) · [`SimResourceRadioRuntime::SwitchPrimaryRadio`](../../device/resource/resource_radio_runtime.cpp) · component_integration · sim_test_target_host

- 业务与输入　Radio 回执及 Owner 交付 / Early Delivery Cannot Overwrite Original Submit Result。受控 Submit 回执和 Owner 队列
- 生产路径　SimResourceRadioRuntime::SwitchPrimaryRadio ⇢ 后续输入/回执：SimResourceRadioRuntime::AcceptDeviceResult
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeRadioOwnerDispatchPort / FakeInlineRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；RecordingRadioResultSink → SimRadioResultSink
- 断言　EXPECT_TRUE(runtime.AcceptDeviceResult(Reply(1))) | EXPECT_EQ(runtime.SubmittedCommands(), 1u) | EXPECT_EQ(runtime.ReadResourceState(key), SimResourceState::Available)
- 边界　完整 SimModule、真实 Radio/RIL 和宿主调度
- 断点　[`SimResourceRadioRuntime::SwitchPrimaryRadio`](../../device/resource/resource_radio_runtime.cpp)

### `TargetRadioReceipt.FinishedDeliveryDuringOwnerAuditInvalidatesTheOriginalObservation`

[测试源码](../cases/target/device/radio_receipt_test.cpp#L245) · [`SimResourceRadioRuntime::SwitchPrimaryRadio`](../../device/resource/resource_radio_runtime.cpp) · component_integration · sim_test_target_host

- 业务与输入　Radio 回执及 Owner 交付 / Finished Delivery During Owner Audit Invalidates The Original Observation。受控 Submit 回执和 Owner 队列
- 生产路径　SimResourceRadioRuntime::SwitchPrimaryRadio ⇢ 后续输入/回执：SimResourceRadioRuntime::AcceptDeviceResult
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeRadioOwnerDispatchPort / FakeInlineRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；RecordingRadioResultSink → SimRadioResultSink
- 断言　EXPECT_TRUE(runtime.AcceptDeviceResult(Reply(1))) | EXPECT_EQ(runtime.ReadCloseReceipt().ownerActivity, observed)
- 边界　完整 SimModule、真实 Radio/RIL 和宿主调度
- 断点　[`SimResourceRadioRuntime::SwitchPrimaryRadio`](../../device/resource/resource_radio_runtime.cpp)

### `TargetRadioReceipt.FlushCannotRepostWhileOriginalPostIsStillInFlight`

[测试源码](../cases/target/device/radio_receipt_test.cpp#L341) · [`SimResourceRadioRuntime::SwitchPrimaryRadio`](../../device/resource/resource_radio_runtime.cpp) · component_integration · sim_test_target_host

- 业务与输入　Radio 回执及 Owner 交付 / Flush Cannot Repost While Original Post Is Still In Flight。受控 Submit 回执和 Owner 队列
- 生产路径　SimResourceRadioRuntime::SwitchPrimaryRadio ⇢ 后续输入/回执：SimResourceRadioRuntime::AcceptDeviceResult
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeRadioOwnerDispatchPort / FakeInlineRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；RecordingRadioResultSink → SimRadioResultSink
- 断言　EXPECT_EQ(sink->deliveries, std::vector<uint64_t> {1}) | EXPECT_TRUE(runtime.OwnerCallbacksDrained()) | EXPECT_TRUE(runtime.StopAcceptingAndObserveDrained())
- 边界　完整 SimModule、真实 Radio/RIL 和宿主调度
- 断点　[`SimResourceRadioRuntime::SwitchPrimaryRadio`](../../device/resource/resource_radio_runtime.cpp)

### `TargetRadioReceipt.NewDeliveryDuringOwnerAuditPreventsDrainAndRepost`

[测试源码](../cases/target/device/radio_receipt_test.cpp#L181) · [`SimResourceRadioRuntime::SwitchPrimaryRadio`](../../device/resource/resource_radio_runtime.cpp) · component_integration · sim_test_target_host

- 业务与输入　Radio 回执及 Owner 交付 / New Delivery During Owner Audit Prevents Drain And Repost。受控 Submit 回执和 Owner 队列
- 生产路径　SimResourceRadioRuntime::SwitchPrimaryRadio ⇢ 后续输入/回执：SimResourceRadioRuntime::AcceptDeviceResult
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeRadioOwnerDispatchPort / FakeInlineRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；RecordingRadioResultSink → SimRadioResultSink
- 断言　EXPECT_TRUE(sink->deliveries.empty()) | EXPECT_TRUE(runtime.OwnerCallbacksDrained()) | EXPECT_EQ(sink->deliveries, std::vector<uint64_t> {1})
- 边界　完整 SimModule、真实 Radio/RIL 和宿主调度
- 断点　[`SimResourceRadioRuntime::SwitchPrimaryRadio`](../../device/resource/resource_radio_runtime.cpp)

### `TargetRadioReceipt.OwnerAuditLetsAnotherThreadReadTheOriginalResource`

[测试源码](../cases/target/device/radio_receipt_test.cpp#L129) · [`SimResourceRadioRuntime::OwnerCallbacksDrained`](../../device/resource/resource_radio_runtime.cpp) · component_integration · sim_test_target_host

- 业务与输入　Radio 回执及 Owner 交付 / Owner Audit Lets Another Thread Read The Original Resource。受控 Submit 回执和 Owner 队列
- 生产路径　SimResourceRadioRuntime::OwnerCallbacksDrained
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeRadioOwnerDispatchPort / FakeInlineRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；RecordingRadioResultSink → SimRadioResultSink
- 断言　EXPECT_TRUE(drained) | EXPECT_TRUE(readBeforeReturning) | EXPECT_EQ(caller.get(), SimResourceState::Available)
- 边界　完整 SimModule、真实 Radio/RIL 和宿主调度
- 断点　[`SimResourceRadioRuntime::OwnerCallbacksDrained`](../../device/resource/resource_radio_runtime.cpp)

### `TargetRadioReceipt.RefusedPostDoesNotRemoveAnotherRequestsReceipt`

[测试源码](../cases/target/device/radio_receipt_test.cpp#L288) · [`SimResourceRadioRuntime::SwitchPrimaryRadio`](../../device/resource/resource_radio_runtime.cpp) · component_integration · sim_test_target_host

- 业务与输入　Radio 回执及 Owner 交付 / Refused Post Does Not Remove Another Requests Receipt。受控 Submit 回执和 Owner 队列
- 生产路径　SimResourceRadioRuntime::SwitchPrimaryRadio ⇢ 后续输入/回执：SimResourceRadioRuntime::AcceptDeviceResult
- 替身　FakeRadioPlatformPort → SimRadioPlatformPort；FakeRadioOwnerDispatchPort / FakeInlineRadioOwnerDispatchPort → SimRadioOwnerDispatchPort；RecordingRadioResultSink → SimRadioResultSink
- 断言　EXPECT_TRUE(acceptedSecond) | EXPECT_TRUE(runtime.FlushOwnerDeliveries()) | EXPECT_EQ(sink->deliveries, (std::vector<uint64_t> {2, 1}))
- 边界　完整 SimModule、真实 Radio/RIL 和宿主调度
- 断点　[`SimResourceRadioRuntime::SwitchPrimaryRadio`](../../device/resource/resource_radio_runtime.cpp)

### `TargetRealSimCount.ThirdSlotVisibilityFollowsCaller`

[测试源码](../cases/target/compatibility/real_sim_count_test.cpp#L38) · [`SimRealCountQuery::ReadForCaller`](../../infrastructure/compatibility/api/real_sim_count_query.cpp) · component_integration · sim_test_target_host

- 业务与输入　第三槽可见性投影 / Third Slot Visibility Follows Caller。分别传入有无第三槽可见性的调用者和不同原始槽数
- 生产路径　SimRealCountQuery::ReadForCaller
- 替身　RecordingRealSimCountHostPort → SimRealCountHostPort
- 断言　读取次数逐次加一，参数化约定验证第三槽对普通调用者的裁剪及特权调用者的完整槽数
- 边界　调用者鉴权来源、Core/EXT 原始槽数、产品入口
- 断点　[`SimRealCountQuery::ReadForCaller`](../../infrastructure/compatibility/api/real_sim_count_query.cpp)

### `TargetTopologyIntegration.BindingAbaAndAccountViewLifetimeProtectC0`

[测试源码](../cases/target/account/discovery/topology_service_test.cpp#L1148) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　账户发现、绑定与角色投影 / Binding Aba And Account View Lifetime Protect C0。受控账户行/ICCID 观察和回执
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(f.topology.ReadAccount({1}, SimAccountReadView::Historical)->activeProjection) | EXPECT_GT(rebound.bindingRevision, same.bindingRevision) | EXPECT_NE(f.topology.ReadPrimaryTarget(SimSlotId {1})->binding.bindingRevision, same.bindingRevision)
- 边界　完整 SimModule、真实 Provider 和 Radio
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetTopologyIntegration.BindingChangeDuringAssignmentReadRejectsOldRequest`

[测试源码](../cases/target/account/discovery/topology_service_test.cpp#L1197) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　账户发现、绑定与角色投影 / Binding Change During Assignment Read Rejects Old Request。受控账户行/ICCID 观察和回执
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　ASSERT_EQ(f.completion.results.size(), 1u) | EXPECT_NE(f.completion.results[0], 0)
- 边界　完整 SimModule、真实 Provider 和 Radio
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetTopologyIntegration.C0RejectsUnboundInactiveChangedAndStaleIdentity`

[测试源码](../cases/target/account/discovery/topology_service_test.cpp#L1107) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　账户发现、绑定与角色投影 / C0 Rejects Unbound Inactive Changed And Stale Identity。受控账户行/ICCID 观察和回执
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_GT(replacement.bindingRevision, inactive.bindingRevision) | EXPECT_EQ(f.parameters.writes.size(), 0u) | EXPECT_EQ(f.completion.results.back(), 0)
- 边界　完整 SimModule、真实 Provider 和 Radio
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetTopologyIntegration.C0UsesRealRegistryBindingIndexAndTopologyService`

[测试源码](../cases/target/account/discovery/topology_service_test.cpp#L1069) · [`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　账户发现、绑定与角色投影 / C0 Uses Real Registry Binding Index And Topology Service。受控账户行/ICCID 观察和回执
- 生产路径　SimAssignmentService::StartPrimarySwitch
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(facts->binding.subscription == target.subscription) | EXPECT_EQ(facts->binding.bindingRevision, target.bindingRevision) | EXPECT_EQ(f.completion.results, (std::vector<int32_t> {0}))
- 边界　完整 SimModule、真实 Provider 和 Radio
- 断点　[`SimAssignmentService::StartPrimarySwitch`](../../role_assignment/assignment_service.cpp)

### `TargetTopologyIntegration.T1ConcurrentInvalidationRejectsBlockedProviderReturn`

[测试源码](../cases/target/account/discovery/topology_service_test.cpp#L466) · [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　账户发现、绑定与角色投影 / T1 Concurrent Invalidation Rejects Blocked Provider Return。受控账户行/ICCID 观察和回执
- 生产路径　SimTopologyService::DiscoverAccount → SimAssignmentService::PrepareAccountRoleFragment → SimTopologyService::ContinueDiscovery
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_FALSE(accepted.bindingAccepted) | EXPECT_FALSE(f.topology.FindBinding({1}).has_value()) | EXPECT_EQ(f.accountStore.writes,1u)
- 边界　完整 SimModule、真实 Provider 和 Radio
- 断点　[`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp)

### `TargetTopologyIntegration.T1ConfirmedNotAppliedDoesNotCreateBinding`

[测试源码](../cases/target/account/discovery/topology_service_test.cpp#L526) · [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　账户发现、绑定与角色投影 / T1 Confirmed Not Applied Does Not Create Binding。首次 USIM 观察，Store 报告 ConfirmedNotApplied
- 生产路径　SimTopologyService::DiscoverAccount → SimDiscoveryObservationLedger::BeginStore → SimAssignmentService::PrepareAccountRoleFragment → SimTopologyService::ContinueDiscovery（Store 原回执为 ConfirmedNotApplied）
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　写请求一次，返回 bindingAccepted=false，目标槽没有 Binding；未直接读取 Account 或 Store 行
- 边界　完整 SimModule、真实 Provider 和 Radio
- 断点　[`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) → [`SimTopologyService::ContinueDiscovery`](../../account/topology_service.cpp)

### `TargetTopologyIntegration.T1DuplicateObservationDoesNotRepeatStore`

[测试源码](../cases/target/account/discovery/topology_service_test.cpp#L411) · [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　账户发现、绑定与角色投影 / T1 Duplicate Observation Does Not Repeat Store。受控账户行/ICCID 观察和回执
- 生产路径　SimTopologyService::DiscoverAccount → SimAssignmentService::PrepareAccountRoleFragment → SimTopologyService::ContinueDiscovery
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_FALSE(duplicate.bindingAccepted) | EXPECT_EQ(f.accountStore.matches,1u) | EXPECT_EQ(f.accountStore.writes,1u)
- 边界　完整 SimModule、真实 Provider 和 Radio
- 断点　[`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp)

### `TargetTopologyIntegration.T1KnownAccountAlreadyBoundCannotShadowMove`

[测试源码](../cases/target/account/discovery/topology_service_test.cpp#L383) · [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　账户发现、绑定与角色投影 / T1 Known Account Already Bound Cannot Shadow Move。受控账户行/ICCID 观察和回执
- 生产路径　SimTopologyService::DiscoverAccount → SimAssignmentService::PrepareAccountRoleFragment → SimTopologyService::ContinueDiscovery
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　ASSERT_TRUE(f.topology.FindBinding({0}).has_value()) | EXPECT_FALSE(f.topology.FindBinding({1}).has_value()) | EXPECT_EQ(f.accountStore.writes,1u)
- 边界　完整 SimModule、真实 Provider 和 Radio
- 断点　[`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp)

### `TargetTopologyIntegration.T1KnownIccidReusesIdentityWithoutNewInsertSemantics`

[测试源码](../cases/target/account/discovery/topology_service_test.cpp#L357) · [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　账户发现、绑定与角色投影 / T1 Known Iccid Reuses Identity Without New Insert Semantics。受控账户行/ICCID 观察和回执
- 生产路径　SimTopologyService::DiscoverAccount → SimAssignmentService::PrepareAccountRoleFragment → SimTopologyService::ContinueDiscovery
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(acceptance.bindingAccepted) | EXPECT_EQ(f.topology.FindBinding({1})->subscription.legacySimId,7) | EXPECT_EQ(f.accountStore.writes,1u)
- 边界　完整 SimModule、真实 Provider 和 Radio
- 断点　[`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp)

### `TargetTopologyIntegration.T1MatchFailureBeforeWriteDoesNotReserveProviderEffect`

[测试源码](../cases/target/account/discovery/topology_service_test.cpp#L605) · [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　账户发现、绑定与角色投影 / T1 Match Failure Before Write Does Not Reserve Provider Effect。受控账户行/ICCID 观察和回执
- 生产路径　SimTopologyService::DiscoverAccount
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_FALSE(result.bindingAccepted) | EXPECT_EQ(f.accountStore.matches,1u) | EXPECT_EQ(f.accountStore.writes,0u)
- 边界　完整 SimModule、真实 Provider 和 Radio
- 断点　[`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp)

### `TargetTopologyIntegration.T1NewDiscoveryExecutesOneProviderWriteAndAcceptsTARoles`

[测试源码](../cases/target/account/discovery/topology_service_test.cpp#L288) · [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　账户发现、绑定与角色投影 / T1 New Discovery Executes One Provider Write And Accepts TA Roles。受控账户行/ICCID 观察和回执
- 生产路径　SimTopologyService::DiscoverAccount → SimAssignmentService::PrepareAccountRoleFragment → SimTopologyService::ContinueDiscovery
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　ASSERT_TRUE(binding.has_value()) | EXPECT_EQ(binding->subscription.legacySimId,41) | ASSERT_TRUE(f.topology.ReadAccount({41},SimAccountReadView::Current).has_value())
- 边界　完整 SimModule、真实 Provider 和 Radio
- 断点　[`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp)

### `TargetTopologyIntegration.T1ObservationInvalidatedDuringWriteKeepsEffectWithoutBinding`

[测试源码](../cases/target/account/discovery/topology_service_test.cpp#L437) · [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　账户发现、绑定与角色投影 / T1 Observation Invalidated During Write Keeps Effect Without Binding。受控账户行/ICCID 观察和回执
- 生产路径　SimTopologyService::DiscoverAccount → SimAssignmentService::PrepareAccountRoleFragment → SimTopologyService::ContinueDiscovery
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_FALSE(acceptance.bindingAccepted) | EXPECT_FALSE(f.topology.FindBinding({1}).has_value()) | EXPECT_EQ(f.accountStore.writes,1u)
- 边界　完整 SimModule、真实 Provider 和 Radio
- 断点　[`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp)

### `TargetTopologyIntegration.T1OldEpochCannotEnterNewTopology`

[测试源码](../cases/target/account/discovery/topology_service_test.cpp#L1045) · [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　账户发现、绑定与角色投影 / T1 Old Epoch Cannot Enter New Topology。受控账户行/ICCID 观察和回执
- 生产路径　SimTopologyService::DiscoverAccount
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_FALSE(f.topology.DiscoverAccount(old).bindingAccepted) | EXPECT_EQ(f.accountStore.matches,0u) | EXPECT_EQ(f.accountStore.writes,0u)
- 边界　完整 SimModule、真实 Provider 和 Radio
- 断点　[`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp)

### `TargetTopologyIntegration.T1PendingDiscoveryPreventsReloadedRoleReplacement`

[测试源码](../cases/target/account/discovery/topology_service_test.cpp#L550) · [`SimTopologyService::PrepareAccountReload`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　账户发现、绑定与角色投影 / T1 Pending Discovery Prevents Reloaded Role Replacement。受控账户行/ICCID 观察和回执
- 生产路径　SimTopologyService::PrepareAccountReload ⇢ 后续输入/回执：SimTopologyService::AcceptAccountReload
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(acceptance.bindingAccepted) | EXPECT_TRUE(f.topology.FindBinding({1})) | EXPECT_TRUE(f.topology.ReadAccount({41}, SimAccountReadView::Current))
- 边界　完整 SimModule、真实 Provider 和 Radio
- 断点　[`SimTopologyService::PrepareAccountReload`](../../account/topology_service.cpp)

### `TargetTopologyIntegration.T1ProviderIdentityMismatchForKnownIccidIsRejected`

[测试源码](../cases/target/account/discovery/topology_service_test.cpp#L580) · [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　账户发现、绑定与角色投影 / T1 Provider Identity Mismatch For Known Iccid Is Rejected。受控账户行/ICCID 观察和回执
- 生产路径　SimTopologyService::DiscoverAccount → SimAssignmentService::PrepareAccountRoleFragment → SimTopologyService::ContinueDiscovery
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_FALSE(f.topology.DiscoverAccount(Discovery(1,1,kRaw1)).bindingAccepted) | EXPECT_FALSE(f.topology.FindBinding({1}).has_value()) | EXPECT_EQ(f.accountStore.writes,1u)
- 边界　完整 SimModule、真实 Provider 和 Radio
- 断点　[`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp)

### `TargetTopologyIntegration.T1ProviderIoDoesNotHoldTLockAcrossAReadWrite`

[测试源码](../cases/target/account/discovery/topology_service_test.cpp#L325) · [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　账户发现、绑定与角色投影 / T1 Provider Io Does Not Hold T Lock Across A Read Write。受控账户行/ICCID 观察和回执
- 生产路径　SimTopologyService::DiscoverAccount → SimAssignmentService::PrepareAccountRoleFragment → SimTopologyService::ContinueDiscovery ⇢ 后续输入/回执：SimAssignmentService::StartPrimarySwitch
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　ASSERT_TRUE(zero.has_value()) | ASSERT_EQ(primary.wait_for(std::chrono::seconds(3)),std::future_status::ready) | EXPECT_TRUE(f.topology.DiscoverAccount(Discovery(1,2,kRaw1)).bindingAccepted)
- 边界　完整 SimModule、真实 Provider 和 Radio
- 断点　[`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp)

### `TargetTopologyIntegration.T1ProviderReconnectRequiresFreshObservationNotCachedRetry`

[测试源码](../cases/target/account/discovery/topology_service_test.cpp#L718) · [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　账户发现、绑定与角色投影 / T1 Provider Reconnect Requires Fresh Observation Not Cached Retry。受控账户行/ICCID 观察和回执
- 生产路径　SimTopologyService::DiscoverAccount → SimAssignmentService::PrepareAccountRoleFragment → SimTopologyService::ContinueDiscovery ⇢ 后续输入/回执：SimTopologyService::ReconcileDiscovery
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(f.topology.ReconcileDiscovery(*f.accountStore.lastMatchCall)) | EXPECT_TRUE(f.topology.DiscoverAccount(Discovery(1,2,kRaw1)).bindingAccepted) | EXPECT_EQ(f.accountStore.writes,1u)
- 边界　完整 SimModule、真实 Provider 和 Radio
- 断点　[`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp)

### `TargetTopologyIntegration.T1SameSlotNewCardDoesNotInheritOldCompletedWrite`

[测试源码](../cases/target/account/discovery/topology_service_test.cpp#L751) · [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　账户发现、绑定与角色投影 / T1 Same Slot New Card Does Not Inherit Old Completed Write。受控账户行/ICCID 观察和回执
- 生产路径　SimTopologyService::DiscoverAccount → SimAssignmentService::PrepareAccountRoleFragment → SimTopologyService::ContinueDiscovery
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_EQ(f.topology.FindBinding({1})->subscription.legacySimId, 42) | EXPECT_FALSE(f.topology.ReadAccount({41},SimAccountReadView::Current)) | EXPECT_TRUE(f.topology.ReadAccount({41},SimAccountReadView::Historical))
- 边界　完整 SimModule、真实 Provider 和 Radio
- 断点　[`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp)

### `TargetTopologyIntegration.T1UnknownStoreEffectIsNotRetriedByDuplicateObservation`

[测试源码](../cases/target/account/discovery/topology_service_test.cpp#L500) · [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　账户发现、绑定与角色投影 / T1 Unknown Store Effect Is Not Retried By Duplicate Observation。受控账户行/ICCID 观察和回执
- 生产路径　SimTopologyService::DiscoverAccount → SimAssignmentService::PrepareAccountRoleFragment → SimTopologyService::ContinueDiscovery
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_FALSE(f.topology.DiscoverAccount(observation).bindingAccepted) | EXPECT_EQ(f.accountStore.writes,1u) | EXPECT_FALSE(f.topology.FindBinding({1}).has_value())
- 边界　完整 SimModule、真实 Provider 和 Radio
- 断点　[`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp)

### `TargetTopologyIntegration.T2AcceptedRoleReservationSurvivesLaterUnrelatedRoleMutation`

[测试源码](../cases/target/account/discovery/topology_service_test.cpp#L631) · [`SimAccountRoleProtocol::Prepare`](../../role_assignment/account_role_protocol.h) · component_integration · sim_test_target_host

- 业务与输入　账户发现、绑定与角色投影 / T2 Accepted Role Reservation Survives Later Unrelated Role Mutation。受控账户行/ICCID 观察和回执
- 生产路径　SimAccountRoleProtocol::Prepare ⇢ 后续输入/回执：SimAccountRoleProtocol::NoteLocalRoleMutation
- 替身　无
- 断言　ASSERT_TRUE(roles.AcceptDiscovered(*planned,{41})) | EXPECT_TRUE(roles.StillOwns(*planned)) | EXPECT_TRUE(roles.Finalize(*planned,{true,SimEffectKnowledge::ConfirmedApplied,true}))
- 边界　独立生产组件规则；完整 SimModule 与真实宿主调用
- 断点　[`SimAccountRoleProtocol::Prepare`](../../role_assignment/account_role_protocol.h)

### `TargetTopologyIntegration.T2C1InFlightDoesNotBlockUnrelatedDiscoveryReservation`

[测试源码](../cases/target/account/discovery/topology_service_test.cpp#L819) · [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　账户发现、绑定与角色投影 / T2 C1 In Flight Does Not Block Unrelated Discovery Reservation。受控账户行/ICCID 观察和回执
- 生产路径　SimTopologyService::DiscoverAccount → SimAssignmentService::PrepareAccountRoleFragment → SimTopologyService::ContinueDiscovery ⇢ 后续输入/回执：SimAssignmentService::StartPrimarySwitch
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(f.topology.DiscoverAccount(Discovery(1,2,kRaw1)).bindingAccepted) | EXPECT_TRUE(f.topology.FindBinding({0}).has_value()) | EXPECT_TRUE(f.topology.FindBinding({1}).has_value())
- 边界　完整 SimModule、真实 Provider 和 Radio
- 断点　[`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp)

### `TargetTopologyIntegration.T2FailedViewDoesNotClearOtherOrSameView`

[测试源码](../cases/target/account/discovery/topology_service_test.cpp#L922) · [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　账户发现、绑定与角色投影 / T2 Failed View Does Not Clear Other Or Same View。受控账户行/ICCID 观察和回执
- 生产路径　SimTopologyService::DiscoverAccount → SimAssignmentService::PrepareAccountRoleFragment → SimTopologyService::ContinueDiscovery ⇢ 后续输入/回执：SimTopologyService::AcceptAccountReload
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　ASSERT_TRUE(f.topology.ReadAccount({41},SimAccountReadView::Current).has_value()) | EXPECT_EQ(f.topology.ReadAccount({41},SimAccountReadView::Current)->identityRevision, original->identityRevision) | EXPECT_EQ(f.topology.ReadAccount({41},SimAccountReadView::Historical)->displayName,u"history")
- 边界　完整 SimModule、真实 Provider 和 Radio
- 断点　[`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp)

### `TargetTopologyIntegration.T2OlderReloadCannotOverwriteFieldUpdatedAfterAttempt`

[测试源码](../cases/target/account/discovery/topology_service_test.cpp#L955) · [`SimTopologyService::PrepareAccountReload`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　账户发现、绑定与角色投影 / T2 Older Reload Cannot Overwrite Field Updated After Attempt。受控账户行/ICCID 观察和回执
- 生产路径　SimTopologyService::PrepareAccountReload ⇢ 后续输入/回执：SimTopologyService::AcceptAccountReload
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　ASSERT_TRUE(f.topology.DiscoverAccount(Discovery(1,1,kRaw1)).bindingAccepted) | EXPECT_EQ(f.topology.AcceptActivationProjection({41},SimAccountReadView::Current, before->fields.active,false),SimAccountAcceptance::Accepted) | EXPECT_FALSE(f.topology.ReadAccount({41},SimAccountReadView::Current)->activeProjection)
- 边界　完整 SimModule、真实 Provider 和 Radio
- 断点　[`SimTopologyService::PrepareAccountReload`](../../account/topology_service.cpp)

### `TargetTopologyIntegration.T2OutOfOrderAttemptsUseLatestOnly`

[测试源码](../cases/target/account/discovery/topology_service_test.cpp#L985) · [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　账户发现、绑定与角色投影 / T2 Out Of Order Attempts Use Latest Only。受控账户行/ICCID 观察和回执
- 生产路径　SimTopologyService::DiscoverAccount → SimAssignmentService::PrepareAccountRoleFragment → SimTopologyService::ContinueDiscovery ⇢ 后续输入/回执：SimTopologyService::AcceptAccountReload
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　ASSERT_TRUE(f.topology.DiscoverAccount(Discovery(1,1,kRaw1)).bindingAccepted) | EXPECT_EQ(f.topology.ReadAccount({41},SimAccountReadView::Current)->displayName,u"latest")
- 边界　完整 SimModule、真实 Provider 和 Radio
- 断点　[`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp)

### `TargetTopologyIntegration.T2RecoveryDoesNotReleaseRoleForMissingProviderRow`

[测试源码](../cases/target/account/discovery/topology_service_test.cpp#L687) · [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　账户发现、绑定与角色投影 / T2 Recovery Does Not Release Role For Missing Provider Row。受控账户行/ICCID 观察和回执
- 生产路径　SimTopologyService::DiscoverAccount → SimAssignmentService::PrepareAccountRoleFragment → SimTopologyService::ContinueDiscovery ⇢ 后续输入/回执：SimTopologyService::ReconcileDiscovery
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　ASSERT_TRUE(f.accountStore.lastPlan) | EXPECT_TRUE(f.topology.FindBinding({1})) | EXPECT_EQ(f.service.PendingDiscoveryRoles(), 0u)
- 边界　完整 SimModule、真实 Provider 和 Radio
- 断点　[`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp)

### `TargetTopologyIntegration.T2ReloadCurrentAndHistoricalAcceptIndependentAttempts`

[测试源码](../cases/target/account/discovery/topology_service_test.cpp#L887) · [`SimTopologyService::PrepareAccountReload`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　账户发现、绑定与角色投影 / T2 Reload Current And Historical Accept Independent Attempts。受控账户行/ICCID 观察和回执
- 生产路径　SimTopologyService::PrepareAccountReload ⇢ 后续输入/回执：SimTopologyService::AcceptAccountReload
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　ASSERT_TRUE(f.topology.DiscoverAccount(Discovery(1,1,kRaw1)).bindingAccepted) | EXPECT_EQ(f.topology.ReadAccount({41},SimAccountReadView::Current)->displayName,u"loaded") | EXPECT_EQ(f.topology.ReadAccount({41},SimAccountReadView::Historical)->displayName,u"loaded")
- 边界　完整 SimModule、真实 Provider 和 Radio
- 断点　[`SimTopologyService::PrepareAccountReload`](../../account/topology_service.cpp)

### `TargetTopologyIntegration.T2ReloadDoesNotRemovePostAttemptNewAccount`

[测试源码](../cases/target/account/discovery/topology_service_test.cpp#L1015) · [`SimTopologyService::PrepareAccountReload`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　账户发现、绑定与角色投影 / T2 Reload Does Not Remove Post Attempt New Account。受控账户行/ICCID 观察和回执
- 生产路径　SimTopologyService::PrepareAccountReload ⇢ 后续输入/回执：SimTopologyService::AcceptAccountReload
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　ASSERT_TRUE(f.topology.DiscoverAccount(Discovery(1,1,kRaw1)).bindingAccepted) | ASSERT_TRUE(f.topology.DiscoverAccount(Discovery(0,2,"second-card")).bindingAccepted) | EXPECT_TRUE(f.topology.ReadAccount({42},SimAccountReadView::Current).has_value())
- 边界　完整 SimModule、真实 Provider 和 Radio
- 断点　[`SimTopologyService::PrepareAccountReload`](../../account/topology_service.cpp)

### `TargetTopologyIntegration.T2SameIccidDifferentSlotIsRejectedBeforeProviderWrite`

[测试源码](../cases/target/account/discovery/topology_service_test.cpp#L785) · [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　账户发现、绑定与角色投影 / T2 Same Iccid Different Slot Is Rejected Before Provider Write。受控账户行/ICCID 观察和回执
- 生产路径　SimTopologyService::DiscoverAccount
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_FALSE(f.topology.DiscoverAccount(Discovery(0,2,kRaw1)).bindingAccepted) | EXPECT_EQ(f.accountStore.writes,1u) | EXPECT_TRUE(first.get().bindingAccepted)
- 边界　完整 SimModule、真实 Provider 和 Radio
- 断点　[`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp)

### `TargetTopologyIntegration.T2StaleAppliedCanReconcileWithoutRestoringOldBinding`

[测试源码](../cases/target/account/discovery/topology_service_test.cpp#L657) · [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　账户发现、绑定与角色投影 / T2 Stale Applied Can Reconcile Without Restoring Old Binding。受控账户行/ICCID 观察和回执
- 生产路径　SimTopologyService::DiscoverAccount → SimAssignmentService::PrepareAccountRoleFragment → SimTopologyService::ContinueDiscovery ⇢ 后续输入/回执：SimTopologyService::ReconcileDiscovery
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_FALSE(f.topology.ReadAccount({41},SimAccountReadView::Current)) | EXPECT_TRUE(f.topology.ReadAccount({41},SimAccountReadView::Historical)) | EXPECT_EQ(f.service.PendingDiscoveryRoles(), 0u)
- 边界　完整 SimModule、真实 Provider 和 Radio
- 断点　[`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp)

### `TargetTopologyIntegration.T2UnrelatedDiscoveryDoesNotSharePendingRoleReservation`

[测试源码](../cases/target/account/discovery/topology_service_test.cpp#L848) · [`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp) · service_integration · sim_test_target_host

- 业务与输入　账户发现、绑定与角色投影 / T2 Unrelated Discovery Does Not Share Pending Role Reservation。受控账户行/ICCID 观察和回执
- 生产路径　SimTopologyService::DiscoverAccount → SimAssignmentService::PrepareAccountRoleFragment → SimTopologyService::ContinueDiscovery
- 替身　FakeDiscoveryAccountStore → SimAccountStore；FakeAssignmentParameterPort → SimAssignmentParameterPort；RecordingRadioExecutionPort → SimRadioExecutionPort；RecordingAssignmentOutputPort / RecordingLegacyIntCompletionPort → 输出/完成端口
- 断言　EXPECT_TRUE(second.bindingAccepted) | EXPECT_TRUE(first.get().bindingAccepted)
- 边界　完整 SimModule、真实 Provider 和 Radio
- 断点　[`SimTopologyService::DiscoverAccount`](../../account/topology_service.cpp)
