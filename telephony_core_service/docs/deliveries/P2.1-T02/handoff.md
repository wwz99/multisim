# P2.1-T02 映射代次 T3 交接

被测提交为 `65c6653335f06aab69343aef62e91c3a7feb7b8b`。交付范围为 `COMPONENT`，产品接线为 `NOT_WIRED`，产品和 T4 均为 `NOT_RUN`。

本轮由 sim-task 交接。基线的 [002.json](002.json) 仍无审核回执，任务板不允许在它之后登记第二张待审交接单。本轮完整交接数据保存在[组件验证记录](evidence.md)所列报告目录的 `t3-handoff.json`。

本卡的验证记录集中在本交付目录。原始 LD-04 报告中的汇总链接按验证提交保留，其所指本卡内容现见[组件验证记录](evidence.md)。共享场景及配置、三项缺口关闭对应的 AUTH-05 和 AUTH-04 仍由独立审核核对。

## 本轮已核实的行为

- 在 Card 串行观察域加入状态读取和映射的在途责任，借用现有会话、Card 运行时与 Account 清理入口。验证准入、标志先置、原槽清理和拒写后的局部结果。
- 沿用 T2 的 Legacy 刻画与三变体。双槽共同比较较新设备缺卡后的静默拒收和逐槽恢复，Target 独立验证 LD-04 规定的映射即时失效。
- 按槽记忆已发布的原始状态和卡型，隔离新代锁态。切换中拒绝新查询，原票只结清。拒写与已写均刷新两视图一次。验证驱动销毁后 Provider 仍可安全排空。
- 新代绑定再拔卡后，旧映射清理票与重复票均无通知、写入或查询。同卡、异卡及邻槽均已核对，真实拒写仍依次刷新两视图并通知。
- 三项双端对照通过，六个变体均检出并恢复。TSan、两端全量回归、架构及静态检查通过。

## 已执行的直接用例

- `SimAdvancedTest.DualSlotMappingsOnOneTrackResolveLateRepliesPerSlot`
- `MigrationP21T02.DualSlotMappingReplies`
- `MigrationP21T02.MappingAloneRetiresHeldReady`
- `MigrationP21T02.FailedMappingAndFilteredRepliesKeepOriginalAuthority`
- `RealSimPrimary.MappingFlagIsSetFirstAndSurvivesCleanupFailurePerSlot`
- `LegacyAccountCompatibility.MappingCleanupIsSlotScoped`
- `MigrationP21T02.MappingCleanupIsSlotScoped`
- `MigrationP21T02.MappingFlagAndCleanup`
- `MigrationP21T02.PreservesCharacterizedBehavior`
- `MigrationP21T02.TrustedCurrentInvalidationClearsOnlyItsBinding`
- `MigrationP21T02.ReplacementDeduplicatesBySlot`
- `MigrationP21T02.SenseSwitchFiltersAdmissionAndDelivery`
- `MigrationP21T02.SuccessfulRefreshPreservesWriteOutcome`
- `LegacyAccountCompatibility.MappingProviderDrainsAfterDriverExit`
- `MigrationP21T02.ReplacementRemovalDoesNotReviveMappingCleanup`

## 后续接入和验证

- P6.3-T02 负责接入真实映射与逐槽切换事实、状态回包及同次 Provider 写回执，复核公开查询和跨代关联。
- P6.4-T01 负责接入并检验实际 Registry、公共事件和观察者的投递顺序及生命周期。
- P7.3 负责核实双槽热插拔、映射与 Profile 来源、标签写入和拒写、设备回包及通知次数。

由独立 T4 核对三项兼容范围、LD-04 分端断言和干净提交证据。产品装配、设备证据和写权切换仍待后续阶段。
