# P1.1-T02 单字段 Store 与账户资料 Host 验证

2026-12-26，规则版本 `2026-12-20.1`。验证范围为 Account，含受控的 Provider、物理卡态、卡回执及输出端口。T2 为 `5efd6705be325c71568ee4569c18edb0b6a51570`。加入本报告前的 T3 源码、用例及登记树为 `b34ed37cd40bf5ac373653c649fad1beadc9181b`。正式提交上的双端、变体及完整回归见同任务变更报告。

## 原始执行记录

下列用例名省略 Legacy 的 `AccountProviderHost.MigrationP11T02` 或 Target 的 `MigrationP11T02.` 前缀。每个标记均对应下列 Host 运行目录中的 GTest 日志与 XML。

- Legacy 合跑通过 30 项，六个新增用例也各自单跑通过。报告 `/tmp/sim-reports-p1-1-t02/t2-recheck/sim-i0jv4par/result.json`，单跑位于同一报告根目录的 `single-MigrationP11T02*` 下。
- Target 对照修正前，`MissingIdentityPrecedesNameStoreCapability` 对缺失身份收到 DatabaseWriteFailed，见 `/tmp/sim-reports-p1-1-t02/red/sim-94wssv3r/result.json`。
- Target 修正后通过 33 项，见 `/tmp/sim-reports-p1-1-t02/t3-confirm/sim-zykl6x9s/result.json`。使用 `test.py run --debug-build --backend target --target sim_test_target_host --filter 'TargetAccountCompatibility.*:MigrationP11T02.*:AF2AccountMetadata.*:AF2Reload.*:MultiCardEvolution.*' --full-evidence`，使用本工作树构建目录和两个编译作业。

## 名称写入 P11T02-LD-01-01

- [LD-01/sparse] `PreservesCharacterizedBehavior` 重载后按 101 定位两个视图，确认写入的原始返回依次为 0、1。两次同名请求各发一次单列更新和一次通知，行与两视图均为 alpha，邻槽及槽位、激活、标签未改。Legacy `SparseNameReportsPartialWrite` 在 101@1 和 7 两行时两次返回 ARRAY_OUT_OF_BOUNDS，行和 Current 已改。Target 在两视图都能按身份命中时按 LD-01 成功，此分支与旧数组寻址有明确差异。
- [LD-01/missing] `MissingHistoryKeepsNameAndSuppressesNotification` 仅保留 101 的 Current，两次请求各一张新票，行和 Current 为 partial，Historical 无行，Account 返回 HistoricalMissing，完成结果为 ARRAY_OUT_OF_BOUNDS，通知为 0。双端 `ConfirmedNameWriteWithoutHistoricalEntry` 沿用冻结的三步输入与原标记，分开核对每步结果、行、两视图和邻槽。Legacy 的通知另由 `LegacyAccountCompatibility.NameWriteBeyondHistoricalRowsDoesNotNotify` 观察。
- [LD-01/rejected] `ZeroRowsAndRejectedNamePreserveEveryView` 首次成功后，0 且 ConfirmedNotApplied 与 -1 且 Rejected 均报写失败，行和两视图保留 before，通知累计仍为 1。`NamePreflightAndZeroRows` 实测旧端 -1 失败，0 未改行时仍更新缓存，0 已改行与 1 已改行都进入缓存阶段。原始 0 不能证明行已提交。Target 另需原票确认，产品 Provider 的实际语义仍须核实。

## 号码写入 P11T02-LD-32-01

- [LD-32/sparse] `SparseNumberNotifiesBeforeOneCallback` 从 101 的原会话发起，卡确认前无库写，确认后只更新 phone_number，两个视图为 121，邻账户 102 不变。先收到一次通知，再收到一次成功回调 31。重复卡回执未增加次数。
- [LD-32/partial] `MissingNumberHistoryRetainsEachPartialWrite` 在卡写和库写成功后保留 Current，Historical 真缺行，回调为 ARRAY_OUT_OF_BOUNDS，通知为 0。Legacy `NumberRetainsCurrentOnHistoricalFailure` 单独复核写卡后的数据库阶段，空 Current 返回 0，加载 101 后依次写入 121、122，每次行和 Current 已改且均越界。
- [LD-32/retry] 同一缺行用例中两次显式请求使用不同卡步骤和库票，各一次卡写、一次库写和一次对应回调。`UnknownCardOrRejectedStoreNeverReplaysNumber` 未知卡结果只回失败，晚回无补写，新请求卡成功但库拒写只回一次数据库错误，缓存、库值、通知不变。设备协议、无绑定时号码的卡侧流程和激活入口分别留给号码与激活任务。

## 身份未读 P11T02-LD-33-01

- [LD-33/absent-id] `PreservesCharacterizedBehavior` 注入物理无卡时在调用 Account 前返回无卡，再注入有卡、无绑定时 Account 返回 NoAccount。未分配占位行，写库、待结请求和通知均为 0。`MissingIdentityPrecedesNameStoreCapability` 在不支持资料写的端口也先报告名称身份缺失，标签仍按原能力检查报错。
- [LD-33/recovery] 上述两个用例分别验证身份恢复后有能力时按 101 写入两视图并通知，端口缺能力时回 DatabaseWriteFailed 且无写入。换卡和停止后的原票隔离见 `AF2AccountMetadata.ReplacementDoesNotReceiveTheOriginalSlotWrite` 和 `AF2AccountMetadata.UnknownRequiresExactOriginalEvidenceAfterStop`。

根据 USER_DECISION_OPTION_3，以上结论限于 Account。完整公开入口仍需两项跟进，不能据此宣称端到端通过。

1. P6.1 Assembly 跟进 `services/multisim/infrastructure/assembly/sim_module_factory.cpp:1119`。SimModule::CardPresenceCheck 使用 HasVerifiedCard，可能在身份未读时提前返回无卡。按 LD-30 复核物理卡态，包括锁卡与 eSIM 状态。
2. P6.3 Compatibility 跟进 `services/multisim/infrastructure/compatibility/api/legacy_account_entry.cpp:129`。SimLegacyFacade::SetShowName 将 NoAccount 映射成 NoCard，LD-33 要求有卡但身份未读返回 ARGUMENT_INVALID。用例直接捕获映射前的 Account 结果，并检查失败后无通知。

## Store 与输出边界

`SparseImportClosesEachCursorBeforeRelease` 经真实 SimRdbHelper 导入 Current 的 101 和 Historical 的 101、7，保留语音角色。四次查询各释放一次，释放时游标已关闭，重复关闭返回 0 且无法重新定位。`InsertReadsIdentityAndClearUsesBatchPredicate` 验证建行输出参数保持原值，身份须读回，批量删除仅覆盖测试调用。`LabelUsesOnlyIccidAndZeroResult` 仅按 icc_id 写 sim_label_index，无效输入零写，原始 0 后两视图接纳并通知，正数即使已改行也报失败且无新增通知。

`NameCompletionAfterAdmission` 拒权时无写无回调，受理后排空并进入回调一次。Host 传输层不支持 Parcel::WriteInt32，记录一次传输失败，已提交行另行断言。真实权限、IPC、JS、产品 Provider 提交因果、设备稀疏数据形态与通知投递仍为产品门禁。
