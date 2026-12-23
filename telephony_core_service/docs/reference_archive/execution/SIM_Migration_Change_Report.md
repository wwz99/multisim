# SIM 多卡迁移本轮变化报告

<a id="p66-t01-t4-sign-off"></a>

## P6.6-T01 独立 T4 Host 签收

2026-12-23，独立复审签收候选提交 `10b9b524bcff802bb4c29f2a749a8e61f4fa8638`，准入基线为 `1f0f577114c29f8175e53190d16980c073ac6876`。复核范围涵盖身份和槽位查询、配置槽集合、真实槽数投影及 Host ABI 边界。候选 Diff 覆盖测试、测试登记和证据，公共 Legacy 测试按 LD-28 在末尾追加两条独立用例及必要的包含，已有内容逐字节保留。

- 固定上游 `26ab42bff524c23a080609d730ac750e97a47fae` 和根树 `5c79517cab4a77a12d7364ce4d62af92b4b3b848` 可读，`git fsck --full --strict` 与全树 `git archive` 均通过。以指定基线为隔离检出的 `origin/main`，执行原入口 `test.py integrity --jobs 4`，文档引用和完整性检查均通过，退出 `0`。上游同步核对 1031 个字节一致的文件和 43 项有指纹的本地修复。
- 核验同一候选 SHA 的专项原始记录。三个 Both/Oracle 场景零差异，Legacy 6/6、Target 17/17、TSan 10/10；Legacy 与 Target 两项变异均检出，恢复后通过。架构与 GN、Host SO ABI、公共接口和 Device 静态检查通过。同 SHA、同基线的官方 `behavior_evidence.py admit --task P6.6-T01` 退出 `0`，无违规或开放项。原始日志、退出码及 JSON 保存在工作区 `.host-out/p6-6-t01/t4-host-sign-off` 和此前的 `t4-recheck`、`t4-final` 证据目录。
- Host 签收结论为 `HOST_PASS; PRODUCT_NOT_RUN`，任务推进至 `REUSE_HOST_SAMPLE_PRODUCT_OPEN`。原生产品 ABI、EXT、实际调用者、SA/IPC 和产品配置继续由 P6.3-T02、P7.1、P7.3 按产品门禁取证。共享测试与配置登记由测试工程维护人复核。既有技术自测中的源码清单文档及 LD-28 夹具两项失败有准入基线复现记录。 [任务台账](../../SIM_Migration_Tasks.json)

## P6.6-T01 Host T2/T3 证据

2026-12-22，`feat/p6-6-t01` 在代码提交 `ca65f3192f5f` 完成 P6.6-T01（Infrastructure，SIM-004 / SIM-022）的 Host T2/T3 验证。工作分支开工基线为 `1f0f577114c2`。证据复查使用当时主干 `e5d398edf3f2` 的台账，两者的任务台账内容一致。Linux Host 复用了现有查询和纯身份类型，生产源码及 SO 导出无改动。T2 提交 `db1594307313` 在公共 Legacy 文件增加一个包含和两条独立用例，原有内容逐字节保留。

- `SIM-IDENTITY-SPARSE-SLOT-QUERIES` 双端对照 24 行，`SIM-IDENTITY-CONFIGURED-SLOTS` 双端对照 7 行。Oracle 对照均为零差异，双端输出 SHA-256 已登记。既有 `SIM-GET-REAL-COUNT-CALLER-VISIBILITY` 的两个后端、七个可见槽数结果及 Oracle 对照均通过。[兼容证据记录](../../../services/multisim/test/docs/evidence/behavior_compatibility/record.json)
- Legacy 6/6、Target 8/8，架构门禁检查 122 个源码单元并构建 43 个 GN 骨架对象，八项静态检查通过。新增共享头通过公共接口规则的定向验证。全量公共接口扫描仍命中 P6.5 已有场景注释中的 `SimManager` 字样，此处作为测试工程维护项记录。[共享场景](../../../services/multisim/test/cases/shared/identity_slot_compatibility_scenario.h)
- `BV-IDENTITY-GETSLOT-INCLUDES-INACTIVE` 和 `BV-IDENTITY-CATALOG-USES-COUNT-AS-BOUND` 均命中预期断言，`DETECTED`，恢复后均为 `recovered=true`。Target TSan 4/4 通过，运行日志无竞态报告。新增 C++ 注释已逐项对照参数、返回行为和相关状态的存活约束。
- 项目负责人 `wwz99` 裁决，物理卡已移除且无 Binding 时，数据库残留的非负 `slot_index` 属业务异常。Target 查询返回无效，Legacy 可能从残留缓存返回 `simId`。双端场景覆盖合法插卡、停用、拔卡后的稳定结果和跨槽重绑。原生 ABI/IPC、EXT、各产品配置和占位可达性由 P6.3-T02、P7.1 和 P7.3 验收。T4 保持 `NOT_RUN`。[任务台账](../../SIM_Migration_Tasks.json)

2026-12-22（分支 `main_261222`，基线 `7802141919f6`），登记第一批试跑（`P6.6-T01` + `P1.1-T02`）开工前由项目负责人（`wwz99`）拍板的前置治理结论，未修改任何生产源码、测试源码或冻结 Golden：

- `LD-28`（方案 A，已生效为 `TARGET_CONTRACT`）：统一允许业务任务在 T2 向登记的四个公共 Legacy 测试文件末尾仅追加本任务独立 `TEST`/`TEST_F`（允许必要 `#include`），禁止修改或删除已有断言、Fixture 和其他用例，由独立 T4 审查核验零删除行。
- `LD-01`（方案 A，已写入正式 `resolution`，延续 `CD-04` 稀疏身份契约）：稀疏 `simId` 在 Current 与 Historical 两视图均存在时更新两视图、返回成功并按原入口通知；Historical 确实缺失该身份时保留 Legacy 部分成功（返回 `HistoricalMissing`/原越界错误码、不通知）。在 `P1.1-T02` 补齐对应双端场景与变异守卫前暂维持 `handling = DECISION_REQUIRED` 以保持现有 `behavior_evidence` 契约一致，随 `P1.1-T02` 交付一并切为 `TARGET_CONTRACT`。
- `H07`（方案 B）：维持 `PENDING_PERSON_ASSIGNMENT` 不指派人员（预留给后续加入成员），项目负责人临时授权第一批 `P6.6-T01` 与 `P1.1-T02` 修改各自许可范围内的共享路径并由独立 T4 审查把关。

2026-12-21，完成 P3.4-T01（原生成员和路由冻结，Device，分支 `feat/p3-4-t01`）的 T2 Legacy 刻画（关闭 `SIM-029` 晚到激活应答阻塞项）、共享 Both 兼容场景与 5 组 `MigrationP34T01.*` Target 专项测试、3 项双端变异守卫、TSan 并发验证及干净提交证据登记（代码/测试提交 `9a22f097484d`）。未修改任何 `services/sim/`、`utils/codec/` Legacy 生产代码、冻结 Golden 或 `services/multisim/device/resource/` Target 生产代码。

- 架构门禁范围外缺口登记：核实 `services/multisim/test/cases/architecture/check_structure.py` 中 `directory_targets("device/radio/...")` 返回空集（因 `SOURCE_GROUPS` 仅登记了 `device/resource/`），经用户确认本轮不改动白名单外架构门禁、不在 `device/radio/` 新增生产文件，沿用 P2.2-T01 模式只读复用既有 `SimResourceRadioRuntime` 完成原生成员/路由冻结 Host 证据闭环；厂商函数指针私有端口（`SIM-OC-003/004/012～016`）保持 `VENDOR_PORT_NOT_STARTED` 待架构门禁放开及 `P7.1`/`P7.3` 承接。
- T2 Legacy 刻画与双端共享场景：新建共享观测场景 [radio_protocol_member_route_freeze_compatibility_scenario.h](../../../services/multisim/test/cases/shared/radio_protocol_member_route_freeze_compatibility_scenario.h)，在 [primary_initialization_test.cpp](../../../services/multisim/test/cases/internal/primary_initialization_test.cpp) 末尾仅追加 `RealSimPrimary.MemberRoutesAndCountFreezeAcrossThreePhases` 与 `RealSimPrimary.LateActivationReplyPollutesNextActivation`（实证 Legacy `RadioProtocolController::SetActiveSimToRil` 共用 `activeResponse_`/条件变量导致激活超时后晚到的 `NONE`/`ERR_GENERIC_FAILURE` 应答污染下一次激活，关闭 `SIM-029` T3 阻塞项）；新建 [p3_4_t01_test.cpp](../../../services/multisim/test/cases/target/migration/p3_4_t01_test.cpp)（5 组 `MigrationP34T01.*` 覆盖双端成员路由/计数冻结对照、矛盾路由拒收与稀疏五端点去重、稀疏五成员三阶段冻结与不完整恢复拒收、逐成员 token/serial/binding 隔离及 LD-20 晚到激活/命令应答并发隔离），同步登记 [backend_capabilities.json](../../../services/multisim/test/config/backend_capabilities.json)（`SIM-RADIO-PROTOCOL-MEMBER-ROUTE-FREEZE`）、[behavior_mutations.json](../../../services/multisim/test/config/behavior_mutations.json)（`BV-RADIO-PROTOCOL-CHECK-MEMBER-COUNT-LEGACY`、`BV-RADIO-RUNTIME-PHASE-MEMBER-COUNT-TARGET`、`BV-RADIO-RUNTIME-FROZEN-MEMBERS-TARGET`）并自动重生成 `sources.gni` 与流程目录（369 条用例校验 `PASS`）。
- 干净提交实测与证据登记：在干净提交 `9a22f097484d`（`uncommitted_files=[]`）上完成 `SIM-RADIO-PROTOCOL-MEMBER-ROUTE-FREEZE` Both 差分（13/13 行零差异 `BOTH_PASS`）、Legacy 刻画与 P2.2 回归（3/3 `PASS`）、Target `MigrationP34T01.*` + `MigrationP22T01.*` + `MigrationP22T02.*` + `TargetPrimaryB.*` + `TargetRadioReceipt.*`（117/117 `PASS`）、3 项双端变异守卫（3/3 `DETECTED` 且 `recovered=true`）、ThreadSanitizer（5/5 零数据竞争 `PASS`）、`run_architecture.py --with-gn`（43/43 GN 骨架对象 `PASS`）及全部 8 项静态检查 `PASS`；已通过 `behavior_evidence.py record` 更新 [record.json](../../../services/multisim/test/docs/evidence/behavior_compatibility/record.json)，更新 [SIM_Migration_Tasks.json](../../SIM_Migration_Tasks.json)（保持 `status = T1_T2_READY` 待独立 T4 审查）并重生成 [SIM_Claimable_Tasks.md](../../SIM_Claimable_Tasks.md)。
- T4 独立审查签收与后续边界（2026-12-21）：独立 T4 审查确认 `c6dfff7c52a3..9a22f097484d` 零修改任何 Legacy 生产源码、冻结 Golden、`check_structure.py` 与 Target 生产源码（未在 `device/radio/` 新增越权生产文件），[primary_initialization_test.cpp](../../../services/multisim/test/cases/internal/primary_initialization_test.cpp) 满足 LD-28（仅 `#include` 与末尾追加，零删除行），且 `9a22f097484d..HEAD` 严格为纯台账提交（`only_bookkeeping_since("9a22f097484d") == True`）；独立复跑 `SIM-RADIO-PROTOCOL-MEMBER-ROUTE-FREEZE` Both `--compare-with-oracle`（13/13 行 0 差异、`outputs_sha256` 与 [record.json](../../../services/multisim/test/docs/evidence/behavior_compatibility/record.json) 一致）、Target 专项及关联基线（17/17 `PASS`）、Legacy 刻画（2/2 `PASS`）、`run_architecture.py --with-gn`（122 单元语法与 43/43 GN 骨架对象 `PASS`）及 8 项静态检查全部 `PASS`；核验 T3 原始变异（`head=9a22f097484d`、`uncommitted_files=[]`、3/3 `DETECTED` 且 `recovered=true`）与 TSan（5/5 零竞态 `PASS`）报告，并在内存中以 `c6dfff7c52a3` 为基线核验 `behavior_evidence.py admit("P3.4-T01") == PASS`。无阻塞项，已将 [SIM_Migration_Tasks.json](../../SIM_Migration_Tasks.json) 中 P3.4-T01 的 `status` 推进为 `REUSE_HOST_SAMPLE_PRODUCT_OPEN`、`stage_status.T4` 更新为 `DEVICE_RADIO_HOST_PASS; VENDOR_PORT_NOT_STARTED; PRODUCT_NOT_RUN`，重生成 [SIM_Claimable_Tasks.md](../../SIM_Claimable_Tasks.md)；保留 `VENDOR_PORT_NOT_STARTED`（厂商私有端口 `SIM-OC-003/004/012～016`）、`check_structure.py` 对 `device/radio/` 的白名单缺口登记、共享测试/配置合入前维护人确认以及产品门禁（`RIL/HDI 真实路由和复用`，`PRODUCT_NOT_RUN`，归 `P7.1`/`P7.3`）。

2026-12-21（分支 `feat/p6-5-t01`，候选代码/测试提交 `b4d8008bf13f`，纯台账提交 `0c694c2ed593`），完成 P6.5-T01（FFRT/Binder 原等待和效果收据，Owner: Infrastructure，SIM-058）的独立 T4 审查与签收。未修改任何 `services/multisim/infrastructure/request/` 生产代码、Legacy 生产源码（`services/sim/` 等）或冻结 Golden。

- 边界与双向审计：核验 `c6dfff7c52a3..b4d8008bf13f` 仅新增 [request_wait_receipt_compatibility_scenario.h](../../../services/multisim/test/cases/shared/request_wait_receipt_compatibility_scenario.h) 与 [p6_5_t01_test.cpp](../../../services/multisim/test/cases/target/migration/p6_5_t01_test.cpp)、仅末尾追加（零删除行，满足 LD-28）的 [primary_initialization_test.cpp](../../../services/multisim/test/cases/internal/primary_initialization_test.cpp)（追加 `RealSimPrimary.RequestWaitAndReceiptIsolation` 与 `RealSimPrimary.MigrationP65T01LegacyWaitUnitLateWakeupAndDuplicateReply`）、共享测试配置（[backend_capabilities.json](../../../services/multisim/test/config/backend_capabilities.json)、[behavior_mutations.json](../../../services/multisim/test/config/behavior_mutations.json)）及脚本生成文件（`sources.gni`、`test_flow_catalog.json`、`Test_Flow_Traceability.md`）；核验 `b4d8008bf13f..0c694c2ed593` 严格为纯台账提交（`only_bookkeeping_since(b4d8008bf13f) == True`）。
- 独立 T4 复跑实证与原始报告核验：复用热缓存 `--out .host-out --jobs 4` 独立复跑 `SIM-REQUEST-WAIT-RECEIPT-ISOLATION` 双端 `--compare-with-oracle`（10/10 行 0 差异 `BOTH_PASS`，`outputs_sha256` 与 [record.json](../../../services/multisim/test/docs/evidence/behavior_compatibility/record.json) 一致）；Target `MigrationP65T01.*`（5 条）+ 既有 3 条基线共 8/8 `PASS`；Legacy 新增 2 条刻画用例 + 既有 3 条基线共 5/5 `PASS`；`run_architecture.py --with-gn`（不加 `--migration`，122 文件结构/语言/语法、纯规则与 43/43 GN 骨架对象）`PASS`；8 项静态检查（`check_cpp_naming.py`、`check_test_naming.py`、`test_flow_catalog.py --check` 369 用例、`target_sources.py`、`update_case_sources.py --check`、`check_structure.py`、`task_board.py --check`、`check_document_references.py`）全部 `PASS`；核验干净提交 `b4d8008bf13f` 原始变异报告（5/5 变异守卫 `DETECTED` 且 `recovered=true`）与 ThreadSanitizer 报告（5/5 `MigrationP65T01.*` 零数据竞争 `PASS`）均有效（未在窗口 1 P3.4-T01 变异编译期间重复触发变异）；在内存中以 `c6dfff7c52a3` 为 `reference_ledger` 核验 `behavior_evidence.py admit("P6.5-T01") == PASS`。
- T4 签收结论与外部跟进项：
  - Host 组件范围：`PASS`（已将 [SIM_Migration_Tasks.json](../../SIM_Migration_Tasks.json) 中 P6.5-T01 的 `stage_status.T4` 推进为 `INFRASTRUCTURE_REQUEST_HOST_PASS; PRODUCT_NOT_RUN`、`status` 推进为 `REUSE_HOST_SAMPLE_PRODUCT_OPEN`，并同步重生成 [SIM_Claimable_Tasks.md](../../SIM_Claimable_Tasks.md)）。
  - 产品范围：`PRODUCT_BLOCKED` / `PRODUCT_NOT_RUN`（真实 FFRT/Binder 与设备结束先后留给 `P7.3`）。
  - 共享测试配置跟进：共享场景、Legacy 刻画追加用例及 `backend_capabilities.json` / `behavior_mutations.json` 等共享测试配置条目待测试工程维护人确认。

2026-12-20（合并 `feat/p1-1-t01`，候选实现提交 `42126cf35b5a`，纯台账提交 `ce95cbcf1cce`，T4 签收提交 `a392b8b6414b`），完成 P1.1-T01（`GetSlotId/GetSimId/GetTargetSimId` 与历史查询，Owner: Account，SIM-022 / SIM-021）的独立 T4 审查与签收。未修改任何 `services/sim/` Legacy 生产代码与冻结 Golden，保留 CD-04 批准差异。

- 边界与双向审计：核验 `109960b3a..42126cf35b5a` 仅触及允许的 `account/` 生产文件（[legacy_entry.h](../../../services/multisim/account/legacy_entry.h)、[topology_service.cpp](../../../services/multisim/account/topology_service.cpp) 补齐 `SimLegacyAccountQuery`、`DefaultLegacyPhysicalSlotLabel` 与 `ForgetAllData`）、新增 [p1_1_t01_test.cpp](../../../services/multisim/test/cases/target/migration/p1_1_t01_test.cpp)、仅末尾追加（LD-28）的 [primary_initialization_test.cpp](../../../services/multisim/test/cases/internal/primary_initialization_test.cpp)（追加 3 条 `RealSimPrimary.MigrationP11T01*` 刻画用例）、共享测试配置（[backend_capabilities.json](../../../services/multisim/test/config/backend_capabilities.json)、[behavior_mutations.json](../../../services/multisim/test/config/behavior_mutations.json)）、脚本生成文件（`sources.gni`、`test_flow_catalog.json`、`Test_Flow_Traceability.md`）以及经用户授权的 Host 测试桩最小修复（[linux_platform_types.h](../../../services/multisim/test/framework/internal/host/stubs/include/linux_platform_types.h) `GetInt` 支持 `bool -> 0/1`）；核验 `42126cf35b5a..ce95cbcf1cce` 严格为纯台账提交（`only_bookkeeping_since(42126cf35b5a) == True`）。
- 独立 T4 复跑实证（独立 `--out` 与 `--jobs 4`）：`SIM-ACCOUNT-REMOVAL-REPLACEMENT`（77 行）与 `SIM-ACCOUNT-CARD-PRESENCE`（15 行）双端 `--compare-with-oracle` 均 0 差异 `PASS`；5 项 Legacy/Target 变异守卫（`BV-REMOVAL-KEEPS-CACHE`、`BV-REPLACEMENT-KEEPS-MAPPING`、`BV-PRESENCE-FROM-ASSEMBLY`、`BV-TARGET-REMOVAL-SKIPS-STORE`、`BV-TARGET-PRESENCE-FROM-CATALOG`）5/5 `DETECTED` 且恢复 `PASS`；Legacy `RealSimPrimary.MigrationP11T01*` 与既有 Account 回归 12/12 `PASS`；Target `MigrationP11T01.*` + `AF2Reload.*` + `AF2Discovery.*` 24/24 `PASS`，Target 全量回归 335/335 `PASS`；`run_architecture.py --with-gn`（不加 `--migration`，122 文件结构/语言/语法检查与 43/43 GN 骨架对象）`PASS`；命名、流程目录（359 用例）、源表、台账、公开 API 与文档引用检查全部 `PASS`；在内存中以 `109960b3a` 为 `reference_ledger` 核验 `behavior_evidence.py admit("P1.1-T01") == PASS`。
- T4 签收结论与外部跟进项：
  - Host 组件范围：`PASS`（已将 [SIM_Migration_Tasks.json](../../SIM_Migration_Tasks.json) 中 P1.1-T01 的 `stage_status.T4` 推进为 `ACCOUNT_COMPONENT_HOST_PASS; PRODUCT_NOT_RUN`、`status` 推进为 `REUSE_HOST_SAMPLE_PRODUCT_OPEN`，并同步重生成 [SIM_Claimable_Tasks.md](../../SIM_Claimable_Tasks.md)）。
  - 产品范围：`PRODUCT_BLOCKED` / `PRODUCT_NOT_RUN`（产品原生编译、真实 DataShare Provider 读写归因、SA/IPC、调用者权限与 EXT 留给 `P6.3-T02` 与 `P7.3`）。
  - 共享测试桩与配置跟进：经用户授权的 [linux_platform_types.h](../../../services/multisim/test/framework/internal/host/stubs/include/linux_platform_types.h) 共享桩改动及共享测试/配置条目待测试工程维护人确认后再合入 `main_261218`。

2026-12-20，完成 P2.2-T02（结束、隔离及资源复用，Device，分支 `feat/p2-2-t02`）的 T1 源码审计、T2 D2D-07/超时隔离/重复回包/Stop-Drain 专项与共享 Both 兼容场景落地、T3 边界缺陷定点修复、双端变异证明、干净提交证据登记及独立 T4 签收（代码/测试提交 `e81318269dbd`）。未修改任何 `services/sim/`、`utils/codec/` Legacy 生产代码或冻结 Golden。

- T1 源码审计与 D2D-07 收口：核对 `RadioProtocolController::ProcessSetRadioProtocolTimeout`、`EsimFile`、`TelRilBase` 与 `device/resource/` 现有实现，更新 `SIM-029` 的 `confirmed_behavior` 并通过 `MigrationP22T02.UnregisteredLeaseRepliesAndUnsentHandoffCloseCleanly` 闭合阻塞 T3 的 `D2D-07`（未登记租约设备回包收口与未发令租约回收）缺口。
- T2/Both 共享场景与 Target 专项测试：新建共享观测场景 [radio_protocol_timeout_isolation_compatibility_scenario.h](../../../services/multisim/test/cases/shared/radio_protocol_timeout_isolation_compatibility_scenario.h)，在 [primary_initialization_test.cpp](../../../services/multisim/test/cases/internal/primary_initialization_test.cpp) 末尾追加 `RealSimPrimary.TimeoutIsolatesLateAndStaleProtocolReplies`，新建 [p2_2_t02_test.cpp](../../../services/multisim/test/cases/target/migration/p2_2_t02_test.cpp)（5 组 `MigrationP22T02.*` 覆盖双端超时与错会话/迟到回包隔离、D2D-07 未登记租约与未发令回收、等待超时/迟到结束凭据恢复与实际结束前拒绝物理域及计数容量复用、全生命周期重复/冲突回包、Stop 区分 Device/Owner Drain 及多线程并发），同步登记 [backend_capabilities.json](../../../services/multisim/test/config/backend_capabilities.json)（`SIM-RADIO-PROTOCOL-TIMEOUT-ISOLATION`）、[behavior_mutations.json](../../../services/multisim/test/config/behavior_mutations.json)（`BV-RADIO-PROTOCOL-TIMEOUT-STALE-SESSION-LEGACY`、`BV-RESOURCE-RECOVERY-PREMATURE-REUSE-TARGET`）并自动重生成 `sources.gni` 与流程目录（361 条用例校验 `PASS`）。
- T3 边界缺陷定点修复：T2 用例暴露 [resource_radio_runtime.h](../../../services/multisim/device/resource/resource_radio_runtime.h) / [resource_radio_runtime.cpp](../../../services/multisim/device/resource/resource_radio_runtime.cpp) 中 `SimResourceRadioRuntime::AcceptRecoveredResult` 在多成员三阶段 CHECK 隔离后通过 `ProvesCheckChangedNothing` 自动整组回收时重复遍历 `simRecovered_` 导致前序已交付成员被二次投递给 Owner；新增 `simDeliveredRecovered_` 计数定点去重，不改变资源键、隔离或排空契约。
- 干净提交实测与证据登记：在干净提交 `e81318269dbd`（`uncommitted_files=[]`）上完成 `MigrationP22T02.*`（5/5 `PASS`）+ 既有 6 条 Target（6/6 `PASS`）、`SIM-RADIO-PROTOCOL-TIMEOUT-ISOLATION` Both（13/13 行零差异 `BOTH_PASS`）、`SIM-RADIO-PROTOCOL-SHARED-MUTEX` Both 复验（12/12 行零差异 `BOTH_PASS`）、`SIM028-LEGACY-B-TIMEOUT-DUAL-PRIMARY0` Both + Oracle（含 45s 真实 Legacy 超时 `RealSimPrimary.BRealTimeoutKeepsPreviousPrimary`，0 差异 `PASS`）、2 项变异守卫（2/2 `DETECTED` 且 `recovered=true`）、ThreadSanitizer（11/11 零数据竞争 `PASS`）、`run_architecture.py --with-gn`（43/43 GN 骨架对象 `PASS`）及逐项静态检查全部 `PASS`；已通过 `behavior_evidence.py record` 更新 [record.json](../../../services/multisim/test/docs/evidence/behavior_compatibility/record.json)，登记 `SIM-029.RADIO-PROTOCOL-TIMEOUT-ISOLATION` 为 `BOTH_PASS`（并刷新 `SIM-029.DUAL-SLOT-RADIO-PROTOCOL-MUTEX` 的 `evidence_commit`），同步更新 [SIM_Migration_Tasks.json](../../SIM_Migration_Tasks.json) 与 [SIM_Claimable_Tasks.md](../../SIM_Claimable_Tasks.md)。
- T4 独立审查签收与后续边界（2026-12-20）：已通过独立 T4 审查签收（PASS，无阻塞项），推进至 `REUSE_HOST_SAMPLE_PRODUCT_OPEN` / `stage_status.T4 = DEVICE_RESOURCE_HOST_PASS; PRODUCT_NOT_RUN`，并同步重生成 [SIM_Claimable_Tasks.md](../../SIM_Claimable_Tasks.md)；合入 `main_261218` 前按 `shared_file_ownership` 由 Device 资源维护人 / 测试工程维护人 / 架构负责人确认共享文件；真实 RIL/HDI 物理共享域、硬件结束凭据与 FFRT/Binder 关闭先后继续保留为 `PRODUCT_BLOCKED`，归 RIL/HDI 提供方与 `P7.3`。

2026-12-20（合并 `feat/p2-2-t01`），完成 P2.2-T01（硬件资源键与组申请，Device）的 T1 源码审计、T2 Legacy/Target 测试与共享 Both 兼容场景落地、双端变异证明、干净提交证据登记及独立 T4 签收（测试与场景提交 `2d17c3c03f8b`）。未修改任何 `services/sim/` Legacy 生产代码、冻结 Golden 或 `services/multisim/device/resource/` Target 生产代码（既有生产机制已满足 Host 验收要求）。

- T1 源码审计与缺口收口：沿 `MultiSimController::SetPrimarySlotId` → `RadioProtocolController::SetRadioProtocol` 核实两槽协议互斥、错误回包未核对 `sessionId_` 及 `ProcessSetRadioProtocolTimeout` 先清空向量导致未发 COMPLETE 等实证，更新 `SIM-029` 的 `confirmed_behavior` 并消除其阻塞 T3 的 Legacy 互斥对照用例缺口。
- T2/Both 共享场景与 Target 专项测试：新建共享观测场景 [radio_protocol_mutex_compatibility_scenario.h](../../../services/multisim/test/cases/shared/radio_protocol_mutex_compatibility_scenario.h)，在 [primary_initialization_test.cpp](../../../services/multisim/test/cases/internal/primary_initialization_test.cpp) 末尾追加 `RealSimPrimary.ConcurrentDualSlotRadioProtocolIsMutuallyExclusive`，新建 [p2_2_t01_test.cpp](../../../services/multisim/test/cases/target/migration/p2_2_t01_test.cpp)（5 组 `MigrationP22T01.*` 覆盖纯双卡互斥对照、多键原子组申请与防死锁、四端点双栈稀疏路由共物理域互斥与独立路由并行、无证据拒绝伪造独占及隔离/Stop-Drain），同步登记 [backend_capabilities.json](../../../services/multisim/test/config/backend_capabilities.json)（`SIM-RADIO-PROTOCOL-SHARED-MUTEX`）、[behavior_mutations.json](../../../services/multisim/test/config/behavior_mutations.json)（`BV-RADIO-PROTOCOL-MUTEX-LEGACY`、`BV-RESOURCE-BARRIER-MUTEX-TARGET`）并自动重生成 `sources.gni` 与流程目录。
- 干净提交实测与基线区分：
  - 干净提交实测：在提交 `2d17c3c03f8b` 上执行 `SIM-RADIO-PROTOCOL-SHARED-MUTEX` Both 差分（12/12 行零差异 `BOTH_PASS`，双端 `outputs_sha256` 一致）、2 项变异（2/2 `DETECTED` 且 `recovered=true`）、Target 迁移专项 `MigrationP22T01.*`（5/5 `PASS`）、`run_architecture.py --with-gn`（42/42 GN 骨架对象 `PASS`）及命名/公开 API/文档引用/流程目录检查全部 `PASS`；在纯台账提交 `3a9eff84674b`（代码与 `2d17c3c03f8b` 一致、`uncommitted_files=[]`）补跑 Target ThreadSanitizer 并发检查（8/8 零数据竞争 `PASS`）；已通过 `behavior_evidence.py record` 更新 [record.json](../../../services/multisim/test/docs/evidence/behavior_compatibility/record.json) 并将 `SIM-029.DUAL-SLOT-RADIO-PROTOCOL-MUTEX` 登记为 `BOTH_PASS`。
  - 预提交基线回归（同份未改动生产代码，Commit #1 前执行）：Legacy 专项 5/5 `PASS`、Target P2.2-T01 与关联多卡专项 33/33 `PASS`、Target 全量回归 329/329 `PASS`（初版预提交 TSan 8/8 已由上述干净提交 TSan 8/8 实测替代）。
- T4 独立审查签收与后续边界（2026-12-20）：独立 T4 审查无阻塞项通过，顺带清理 P22-F1（明确区分干净提交实测与预提交基线回归并补跑干净提交 TSan 8/8）与 P22-F2（移除 [SIM_Migration_Tasks.json](../../SIM_Migration_Tasks.json) 中 `SIM-029.existing_tests` 的 `.host-out/` 临时路径引用）；已将 `stage_status.T4` 推进为 `DEVICE_RESOURCE_HOST_PASS; PRODUCT_NOT_RUN`、`status` 推进为 `REUSE_HOST_SAMPLE_PRODUCT_OPEN`，并同步重生成 [SIM_Claimable_Tasks.md](../../SIM_Claimable_Tasks.md)。合入 `main_261218` 前由测试工程维护人与架构负责人按 `shared_file_ownership` 确认共享测试/配置条目；真实产品 RIL/HDI 共享物理域、端口路由与硬件结束信号继续保留为 `PRODUCT_BLOCKED`，由 RIL/HDI 提供方与 `P7.3` 联验闭环。

2026-12-18（P2.4-T02 T4 复审前修复轮），按独立 T4 审查意见完成 `T02-F1/F3/F4` 修复（修复提交 `a09b4ceb7216`）：

- 阻塞项 `T02-F1` 修复：在 [test/BUILD.gn](../../../services/multisim/test/BUILD.gn) 的 `config("component_headers")` 补齐 `"utils/codec/include"`，确保共享 `component_sources.gni` 的设备/组件测试目标可与 Host 一致解析 ASN.1 头文件。
- `T02-F3/F4` 修复：在 [plmn_tlv_codec.h](../../../services/multisim/card/records/codec/plmn_tlv_codec.h) 将 `SimTlvCursor` 标记为 `final`；在 [plmn_tlv_codec.cpp](../../../services/multisim/card/records/codec/plmn_tlv_codec.cpp) 将超长行折行至 ≤120 字符并补充 `ParseHexDigit`/`ParseHexBytePrefix` Doxygen 注释；在修复提交正文完整列明全部共享测试/构建文件影响面。
- 干净提交重跑与 T4 复审签收：在干净提交 `a09b4ceb7216` 上重跑 `SIM-CODEC-PLMN-TLV-DECODE` Both 场景（0 差异 `PASS`）、`BV-TLV-END-TAG-ACCEPTED` 变异（`DETECTED` 且恢复 `PASS`）、Target/Legacy 精确用例、全量 Target 回归、`run_architecture.py --with-gn`（43/43 GN 骨架对象）与全部静态门禁均 `PASS`，已通过 `behavior_evidence.py record` 刷新 [record.json](../../../services/multisim/test/docs/evidence/behavior_compatibility/record.json) 并校准 [SIM_Migration_Tasks.json](../../SIM_Migration_Tasks.json) 行号与 `evidence_commit`。经独立 T4 复审确认无剩余阻塞项，已将 `stage_status.T4` 推进为 `CARD_CODEC_HOST_PASS; PRODUCT_NOT_RUN`、`status` 推进为 `REUSE_HOST_SAMPLE_PRODUCT_OPEN`，并同步重生成 [SIM_Claimable_Tasks.md](../../SIM_Claimable_Tasks.md)；合入主线时由测试工程维护人确认共享测试文件改动并跟进 `T02-F2` Target 侧变异补充，产品原生门禁由 `P7.3` 承接。

2026-12-18，完成 P2.4-T02（PLMN/TLV 纯解析与共享 ASN.1 契约补测，分支 `feat/p2-4-t02`，实现提交 `319316cbcc48`）的 Linux Host T2 缺口补齐、Target T3 实现与干净提交兼容证据登记。未修改 `services/sim/`、`utils/codec/` Legacy 生产代码与冻结 Golden（公共 `utils/codec` 维持原链接归属）。

- T2 缺口收口：在宿主测试配置（[component_sources.gni](../../../services/multisim/test/framework/component_sources.gni) 与 [BUILD.gn](../../../services/multisim/test/framework/internal/host/BUILD.gn)）挂入原版 `utils/codec/src/asn1_*.cpp` 与头文件，在 [codec_compatibility_test.cpp](../../../services/multisim/test/cases/internal/codec_compatibility_test.cpp) 追加 `LegacyCodecCompatibility.Asn1MalformedAndPartialData`（覆盖长标签/4 字节长度、坏子节点停止并保留已解析部分且返回成功、`Asn1AsInteger` 失败返回 `-1`、超 255 子节点与超 10240 字节构建返回空），并关闭台账对应 T2 `open_items`。
- T3 Target 实现：在 `services/multisim/card/records/codec/` 新增 [plmn_tlv_codec.h](../../../services/multisim/card/records/codec/plmn_tlv_codec.h) / [plmn_tlv_codec.cpp](../../../services/multisim/card/records/codec/plmn_tlv_codec.cpp)（实现无溢出 `DecodeBcdPlmn` 与 `SimTlvCursor`，满足 `-fno-exceptions -fno-rtti`、命名与 Doxygen 规范及结构白名单）；在 [p2_4_t02_test.cpp](../../../services/multisim/test/cases/target/migration/p2_4_t02_test.cpp) 新增 3 条 Target 测试，并在 [backend_capabilities.json](../../../services/multisim/test/config/backend_capabilities.json) 开启 `SIM-CODEC-PLMN-TLV-DECODE` 的 Target/Both 映射。
- 干净提交实测与证据登记：在干净提交 `319316cbcc48` 上运行 `SIM-CODEC-PLMN-TLV-DECODE` Both 场景（26 条固定行 + 600 组固定种子输入）`PASS` 且 0 差异；登记变异 `BV-TLV-END-TAG-ACCEPTED` 为 `DETECTED` 且恢复 `PASS`；已通过 `behavior_evidence.py record` 写入 [record.json](../../../services/multisim/test/docs/evidence/behavior_compatibility/record.json) 并将 `SIM-014.PLMN-TLV-DECODE` 更新为 `BOTH_PASS`。Target 全量回归（3 个可执行目标 + 边界检查）、`run_architecture.py --with-gn`（43/43 GN 骨架对象）、命名（122 文件）、追踪目录（351 用例）与文档引用检查全部 `PASS`。
- 剩余未闭合项：保持 `stage_status.T4 = NOT_RUN` 与 `status = T1_T2_READY`，待测试工程维护人确认共享测试文件改动并由独立审查人完成 T4 审查，原生编译/平台差异继续由 `P7.3` 承接。

2026-12-18（T4 复审前修复轮），按独立 T4 审查意见对 P2.4-T01 完成阻塞项与元数据修复（修复提交 `df536d9d1df9`）：

- 阻塞项 F1/F2 修复：在 [gsm_ucs_name_codec.cpp](../../../services/multisim/card/records/codec/gsm_ucs_name_codec.cpp) 中将 UTF-16 未配对高/低代理码元确定性替换为 `U+FFFD` 并同步 [gsm_ucs_name_codec.h](../../../services/multisim/card/records/codec/gsm_ucs_name_codec.h) Doxygen 契约；将长度、偏移与 septet 计数计算改为无溢出 `size_t` 实现（`totalBytes + totalBytes / 7`）消除全部有符号 `int` 加法/乘法溢出。
- F4 边界单测补齐：在 [p2_4_t01_test.cpp](../../../services/multisim/test/cases/target/migration/p2_4_t01_test.cpp) 新增 `MigrationP24T01.HandlesSurrogatesOverflowAndEdgeBounds`（覆盖孤立代理码元、大长度/极端 `INT_MAX` 与负偏移边界、短 `0x80`、BCD 越界/溢出及 CPHS 内嵌 NUL，并补充 `0x91 + '#'` 断言），同步刷新 `test_flow_catalog.json` 与 `Test_Flow_Traceability.md`（348 条用例校验 `PASS`）。
- 干净提交重跑与证据更新：在干净提交 `df536d9d1df9` 上重跑全部 3 项 Both 差分场景（0 差异 `PASS`）、Target/Legacy 精确用例、全量 Target 回归（3 个可执行目标 `PASS`）、4 项登记变异（4/4 `DETECTED` 且 `recovered=true`）、`run_architecture.py --with-gn`（42/42 GN 骨架目标 `PASS`）、C++/测试命名与文档引用检查全部 `PASS`，并通过 `behavior_evidence.py record` 更新 [record.json](../../../services/multisim/test/docs/evidence/behavior_compatibility/record.json)。
- F5 元数据修正与 T4 复审签收：在 [SIM_Migration_Tasks.json](../../SIM_Migration_Tasks.json) 修正 `SIM-014` 全部源码与测试行号并将 `target_inventory_status` 更新为 `HOST_SLICE`，将三条 `P2.4-T01` 兼容证据的 `evidence_commit` 更新为 `df536d9d1df9`。经独立 T4 复审确认无剩余阻塞项，已将 `stage_status.T4` 推进为 `CARD_CODEC_HOST_PASS; PRODUCT_NOT_RUN`、`status` 推进为 `REUSE_HOST_SAMPLE_PRODUCT_OPEN`，并同步重生成 [SIM_Claimable_Tasks.md](../../SIM_Claimable_Tasks.md)；产品原生编译/链接与平台差异继续留给 `P7.3`，测试工程维护人后续确认 `codec_compatibility_test.cpp` 共享改动并按计划补齐 Target 侧变异项（F3）。

2026-12-18，完成 P2.4-T01（GSM/CPHS/号码纯解码与号码 BCD 编码）的 Linux Host T2 缺口补齐、Target T3 实现与干净提交兼容证据登记（实现提交 `7f7fa52a3a37`）。未修改 Legacy 生产代码与冻结 Golden；共享文件仅在 `backend_capabilities.json` 开启 P2.4-T01 三个场景的 Target/Both 映射，在 `codec_compatibility_test.cpp` 追加 `LegacyCodecCompatibility.NumberEncode`，并在 `BUILD.gn` 已有 `runtime_core` 中登记新增源码。

- T2 缺口收口：在 [codec_compatibility_test.cpp](../../../services/multisim/test/cases/internal/codec_compatibility_test.cpp) 新增 `LegacyCodecCompatibility.NumberEncode`，以真实 `SimNumberDecode::NumberConvertToBCD` 固定偶/奇位、`+` 国际标志、`includeLen`、ADN/Caller 扩展表及非法输入失败保留前缀行为，并在台账删除对应 `open_items`。
- T3 Target 实现：在 `services/multisim/card/records/codec/` 新增 [cphs_codec.h](../../../services/multisim/card/records/codec/cphs_codec.h)/[cphs_codec.cpp](../../../services/multisim/card/records/codec/cphs_codec.cpp)、[number_bcd_codec.h](../../../services/multisim/card/records/codec/number_bcd_codec.h)/[number_bcd_codec.cpp](../../../services/multisim/card/records/codec/number_bcd_codec.cpp) 和 [gsm_ucs_name_codec.h](../../../services/multisim/card/records/codec/gsm_ucs_name_codec.h)/[gsm_ucs_name_codec.cpp](../../../services/multisim/card/records/codec/gsm_ucs_name_codec.cpp)，全部满足 `-fno-exceptions -fno-rtti`、命名规范与英文 Doxygen 注释；在 [p2_4_t01_test.cpp](../../../services/multisim/test/cases/target/migration/p2_4_t01_test.cpp) 新增 5 条 Target 测试。
- 干净提交实测与证据登记：在提交 `7f7fa52a3a37` 上运行 `SIM-CODEC-NUMBER-BCD-DECODE`、`SIM-CODEC-CPHS-NAME-DECODE` 和 `SIM-CODEC-NAME-DECODE` 三个 Both 场景（63 条固定行 + 1800 组固定种子输入）全部 `PASS` 且 0 差异；4 项登记变异（`BV-NUMBER-FF-EMPTY`、`BV-CPHS-FF-SKIPPED`、`BV-NAME-NUL-KEPT`、`BV-NAME-OFFSET-IGNORED`）全部 `DETECTED` 且恢复 `PASS`；已通过 `behavior_evidence.py record` 写入 [record.json](../../../services/multisim/test/docs/evidence/behavior_compatibility/record.json) 并将 `SIM-014` 三条行为更新为 `BOTH_PASS`。Target 全量回归（3 个可执行目标）、`run_architecture.py --with-gn`（42/42 GN 骨架对象）、命名与文档引用检查全部 `PASS`。
- 剩余未闭合项：整卡状态保持 `T1_T2_READY`，待非实现人的独立审查人完成 T4 审查，并由 `P7.3` 补齐原生 OpenHarmony 编译与平台差异证据。

2026-12-17，建立增量业务兼容性测试防护网。只改测试工程、任务台账和指导，未改 Legacy 和 Target 生产代码，没有放宽已有断言和 Oracle。共享场景的头文件检查多允许了同目录受检头文件和三个标准库头文件（`cstdlib`、`optional`、`utility`），并有反例自检。

- 新增逐行记录输入和输出的共享场景，双端比较支持逐行差分。号码、CPHS 和其他名称、PLMN 和 TLV 解码，拔卡、换卡、有卡判断、名称写入、状态发布和账户回调都有真实 Legacy 基线。名称写入已有 main 双端结果。
- `test.py replay` 在隔离目录用真实代码重现八项已知错误，`test.py mutation` 另外逐个套用登记的错误改法，证明用例能抓到它们。
- 任务 JSON 新增 `compatibility_evidence` 和 `compatibility_testing`，先覆盖 P2.4-T01、P2.4-T02、P1.1-T01、P1.1-T02 和 P6.4-T01。`behavior_evidence.py` 核对入口、执行结果、提交和裁决，并入 `test.py integrity`。其余任务列入只减不增的迁移清单。
- 上述任务的 `open_items` 按已有用例更新，任务状态、依赖、许可范围和裁决结论均未改变。

[验收报告](../test_engineering/MultiSIM_Incremental_Behavior_Guardrail_Acceptance_Report.md) · [使用方法](../../SIM_Test_Engineering_Developer_Guide.md#behavior-guardrail)

2026-12-15，任务准入、Legacy 证据和共享文件责任收口。只改文档、任务台账和台账检查脚本，未改生产代码、Legacy 业务、测试断言和 Oracle。

- 按提交 `cc9dd4636c8d` 的源码重读全部 62 条行为事实。原来标为推断的 29 条补齐源码依据后改为部分证实，没有一条升为完全证实。未证实或没有用例的内容逐条写入 `open_items`，注明由谁补齐、挡住哪个阶段。
- 新增 `decision_register`，登记 28 项旧行为疑点和待裁决事项。建议只是建议，`resolution` 均为空。
- T1～T4 准入由 `task_board.py` 从依赖、行为事实和裁决登记推导，不手工填写。`--task <任务编号>` 输出单个任务的准入说明，`--prompt` 输出填好编号的统一提示词。`test.py integrity` 会检查台账是否自相矛盾。
- 共享文件登记补齐业务 Owner、可修改任务、评审、门禁和冲突处理，新增台账、测试公共框架和 Legacy 刻画用例三项。维护人员仍待项目负责人指定，H07 保持未满足。
- 基础架构、多卡激活演进、业务迁移、团队准入和产品接入分开记录。手写统计改为从台账生成。

任务状态、依赖、许可范围、写权单元和已批准裁决均未改变。
[任务准入视图](../../SIM_Claimable_Tasks.md) · [任务 JSON](../../SIM_Migration_Tasks.json)

2026-12-14，多卡演进架构契约阶段（`MULTISIM_ACTIVATION_EVOLUTION_ARCHITECTURE_READY`）。
Device 新增激活计数容量与合法组合准入，`SimResourceBarrier` 增加计数池；Manager 默认角色入口的
槽合法性改为按槽目录成员判定；结构检查新增多卡计数/槽号门禁；新增多卡参数化与四卡测试及负控。
未实现激活或 eSIM Profile/Port 业务，未改变公开契约与默认生产装配。
[决策](../architecture/MultiSIM_Activation_Evolution_Decisions_20261214.md) ·
[阶段验收报告](../../../services/multisim/test/docs/evidence/activation_evolution_architecture_20261214/README.md)

2026-12-09，新增 Linux 双配置的生产宿主集成设计和固定输入验证记录。
两种配置共用真实消费源码。Target 通过宿主侧 Manager 兼容层进入既有共享库，
首个待实施闭环为 CMI 的 IMS 查询。记录 Primary 前置查询和默认角色语义差异、
统一装配与关闭顺序、平台证据边界、八个工作包及 G01～G14 交接门禁。
本轮增量仅为文档与架构证据。
[设计](../architecture/SIM_Linux_Host_Integration_and_Replacement_Design.md) ·
[探针与独立反审](SIM_Linux_Host_Replacement_Probe_Evidence.md)

P6.2-T01-A 共享库验收和对应差异见
[上一轮固定变化报告](https://github.com/zjuluowu/multisim/blob/1aa7b981967313c2ed0cd0d5cafdcc491c754322/telephony_core_service/docs/reference_archive/execution/SIM_Migration_Change_Report.md)。


Linux IMS 读取专项增加同一现行 CMI 消费者的双 ELF、Target SO Adapter 及共同差分，
并接收 P6.1-T01 T2 测试。原 IMS Oracle、Legacy 产品装配和生产写权沿用原口径。
[实际证据与状态](../../../services/multisim/test/docs/evidence/linux_first_real_replacement/README.md)

Linux Host 生命周期专项在同一替换 ELF 中提取共享发布/封口/撤发事务，保留
Legacy 原图和 Target 单一 Factory/SO 图。新增两代同进程重建、CMI 已接纳调用、
Target EF Drain 重试、旧代 token/ticket 隔离、共享端口存活和并发 Stop 防护。
状态为 `MULTISIM_LINUX_HOST_LIFECYCLE_READY`；正式 P6.1 产品门禁和 WU
写权仍不变。
