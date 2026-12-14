# P2.2-T02 T1/T2 第 7 步产出（acceptance 逐项对照 + 注释自检 + 证据引用）

- HEAD（实际输入 SHA）：`e171313a945cc386a5dba141de51bbd620348d47`
- 后端/环境：Host（`sim_test_target_host` 单测 ELF）、Linux WSL2 x86_64；Legacy `sim_primary_slot_real_test` 与 Both 因本机缺 prepared `--openssl-root`/`--runtime-root` 无法构建。
- 本轮新增测试源：`services/multisim/test/cases/target/migration/p2_2_t02_test.cpp`（`MigrationP22T02.PreservesCharacterizedBehavior`、`MigrationP22T02.HandoffUnknownQuarantinesUntilRealRecovery`）。

## ① acceptance_assertions 逐项对照

acceptance_assertions 原文：`等待超时、设备迟到结束、重复回包、Stop；在实际结束前拒绝复用`

| # | 断言 | 结果 | 证据路径 |
| --- | --- | --- | --- |
| 1 | 等待超时（等待退出与隔离） | passed | `MigrationP22T02.HandoffUnknownQuarantinesUntilRealRecovery` full_pass；`SimRadioSubmitDisposition::HandoffUnknown` → `ReadResourceState(key)==Quarantined`，对应 legacy `RadioProtocolController::ProcessSetRadioProtocolTimeout` 在 45s 超时后 `sessionId_++` 使迟到回包被拒的语义（SOURCE_CONFIRMED，只读取证）。见 `.host-out/results/sim-uxhmov5n/result.json` |
| 2 | 设备迟到结束（迟到/未充分结束证据不释放） | passed | 未带 `simCommandEnded_` 的迟到回包被拒且资源保持 `Quarantined`（`HandoffUnknownQuarantinesUntilRealRecovery`）；对已结清 token 的迟到回包被拒（`PreservesCharacterizedBehavior`，`RejectedStaleResults()==1`）。见 `.host-out/results/sim-uxhmov5n/result.json` |
| 3 | 重复回包 | passed | `PreservesCharacterizedBehavior`：对同一 token 第二次 `AcceptDeviceResult` 返回 false，`RejectedStaleResults()` 从 0 → 1。见 `.host-out/results/sim-uxhmov5n/result.json` |
| 4 | Stop（封口与设备/Owner 排空分离） | passed | 复用既有 `TargetPrimaryB.ResourceBarrierStopSeparatesOwnerAndDeviceDrain` 精确复跑 full_pass；新用例以 `DeviceResourcesDrained()` 在实际结束前为 false、结束后为 true 佐证。见 `.host-out/results/sim-g6crswi7/result.json` |
| 5 | 在实际结束前拒绝复用 | passed | InFlight/Quarantined 期间 `SimResourceBarrier::Acquire` 与第二次 `SwitchPrimaryRadio`（不同原请求）均拒绝；仅真实 `CommandEnded+ResourceReusable` 后恢复 `Available` 并允许复用（两例均覆盖）。见 `.host-out/results/sim-uxhmov5n/result.json` |

如实记录（非 passed）：

| 事项 | 结果 | 说明 |
| --- | --- | --- |
| `simGroups_.emplace` 分配异常的理论租约泄漏（D2D-07 收口） | DECISION_REQUIRED | `SwitchPrimaryRadio` 先 `Acquire`（资源 InFlight）再 `emplace` 登记组，`ConfirmedNotSent` 未发令路径经 `CancelConfirmedNotSent` 回收租约无遗留；但若 `std::map::emplace` 因分配失败抛异常（`-fno-exceptions` 下不适用、需自定义分配器 fault-injection），InFlight 租约将无组可回收。属异常安全/代码质量缺口，非本卡可测路径，仅记录待裁决，不阻塞 T1/T2。 |
| 真实 RIL/HDI 共享资源产品门禁 | NOT_RUN | 无真实产品树/真机；产品资源结论继承 P2.2-T01 物理域证据。 |

## ② p2_2_t02_test.cpp 注释一致性自检结论

自检范围：`services/multisim/test/cases/target/migration/p2_2_t02_test.cpp`（291 行，本轮新增）。

- 文件头：许可证头无 BOM/前置空行；文件级说明交代「device/resource 结束/隔离/复用」职责、复用生产 `SimResourceBarrier`/`SimResourceRadioRuntime`、仅替换平台传输与 Owner 投递，并列出 legacy 只读锚点（SetRadioProtocol 超时会话失效、EsimFile 完成标志、TelRilBase serial）。与实现一致。
- 类型头（`FakeRadioPlatformPort`/`RecordingRadioResultSink`/`FakeInlineRadioOwnerDispatch`/`RadioResourceMigrationTestFixture`）与函数头（`Result`/`DeviceResult`/`Request`）：均有 Doxygen `@brief`，参数方向 `@param[in]` 与实际只读语义一致，`@return` 与返回值语义一致；无空泛「Do something/Process data」式注释。
- 命名修正（已修复并复核）：`InlineRadioOwnerDispatch` → `FakeInlineRadioOwnerDispatch`（NAMED_DOUBLE 前缀）；`RadioResourceMigrationFixture` → `RadioResourceMigrationTestFixture`（`*TestFixture` 后缀）；两处 `SIM_TEST_FLOW` 的 `test_doubles` 元数据同步为 `FakeInlineRadioOwnerDispatch`。`check_test_naming.py` 现 PASS。
- 现代 C++ 机制注释：`std::shared_ptr`（sink/dispatch 强引用仅借给 runtime 的 `weak_ptr`，fixture 持有强引用保证存活）、`std::optional<int32_t>`（transport serial 有无值对应「已关联/未关联」）、`std::make_shared`/`emplace_back`（记录 admitted handoff）均有就近说明。
- 红线自检：无 `throw`/`try`/`catch`、无 `dynamic_cast`/`typeid`、无 `stoi`/容器 `at`、无自有模板抽象；未新增生产 Test Seam。
- 待确认问题：无（新增文件仅测试代码；`emplace` 分配异常缺口见 ①，属生产侧 DECISION_REQUIRED，不在本测试文件注释范围）。

## ③ 测试结果引用（磁盘实际路径）

- 新增迁移用例（最终，注释修正后重跑）：
  - `.host-out/results/sim-uxhmov5n/result.json` — 顶层 `PASS`，2 例 `full_pass`。
  - `.host-out/results/sim-uxhmov5n/target/sim_test_target_host/gtest-9ej403s1/result.json` — ELF `/home/wwz/coreService/multisim/.host-out/build/sim_test_target_host`，`binary_sha256=8a15e6d6d91fd6ac6e097c417c40bff3c2b6e35df1ae8e9d18c7b67afea85611`，`PASS`。
- 既有 Target 回归精确复跑（同 SHA，均 `PASS`/`full_pass`）：
  - `.host-out/results/sim-_uw40l_4/result.json` — `TargetPrimaryB.ResourceSubmitDuplicatesDeduplicateAndConflictsQuarantine`
  - `.host-out/results/sim-jw9i3nb7/result.json` — `TargetPrimaryB.ResourceBarrierBTimeoutQuarantinesUntilRealRecovery`
  - `.host-out/results/sim-g6crswi7/result.json` — `TargetPrimaryB.ResourceBarrierStopSeparatesOwnerAndDeviceDrain`
  - `.host-out/results/sim-pwwycd7f/result.json` — `TargetPrimaryB.BTimeoutAt45000KeepsRolesAndRejectsLateReply`
  - `.host-out/results/sim-2kio1ef4/result.json` — `TargetPrimaryB.C1InlineRepliesFinishWithoutAccessingRetiredRound`
  - `.host-out/results/sim-a8pnfgbp/result.json` — `TargetRadioReceipt.EarlyDeliveryCannotOverwriteOriginalSubmitResult`
- Legacy / Both（BLOCKED，缺 prepared `--openssl-root`/`--runtime-root`）：
  - `.host-out/results/sim-g6xfxjye/result.json` — `RealSimPrimary.BRealTimeoutKeepsPreviousPrimary`，`status=BLOCKED`（host-build BLOCKED，见同目录 `host-build.log`）。
  - `.host-out/results/sim-vtq6qtb2/result.json` — `SIM028-LEGACY-B-TIMEOUT-DUAL-PRIMARY0`（both/oracle），`status=BLOCKED`。
- 工程门禁：
  - `check_test_naming.py` → PASS；`check_cpp_naming.py` → PASS（109 生产文件）；`update_case_sources.py --check` → 0；`test_flow_catalog.py --check` → PASS（296 tests）。
  - `.host-out/results/sim-geen_q4v/result.json` — `test.py integrity` FAIL_ENV：`gn format --dry-run test/BUILD.gn` 报 `libxml2:libxml2` 标签格式差异（exit 2），BUILD.gn 非本卡改动（`git status` 无该文件改动），属预存在环境差异。
