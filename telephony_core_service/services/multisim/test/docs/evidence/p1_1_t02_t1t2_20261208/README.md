# P1.1-T02 单字段 Store CRUD — T1/T2 挂测证据与验收对照（2026-12-08）

- 任务：P1.1-T02（单字段 Store CRUD，Owner：Account，SIM-055/SIM-023/SIM-031，WU-02/WU-05/WU-06）
- 阶段：T1 只读取证 + T2 行为刻画/回归（T3 待刻画与兼容裁决，T4 独立审查阻塞）
- 工作 HEAD：`e171313a945cc386a5dba141de51bbd620348d47`（分支 main）
- 后端：Target Host（全量 PASS）；Legacy / Both BLOCKED（缺 prepared `--openssl-root`/`--runtime-root`）
- 本轮无 C++ 改动（纯只读取证 + 回归），注释一致性自检不适用（N/A）。

## 测试结果路径（.host-out/results/sim-*/result.json）

| 命令 | 结果 | 报告路径 |
| --- | --- | --- |
| `test.py all --backend target`（全量 Target） | 10 个 slice/architecture/technical PASS；integrity FAIL（环境）；整体 status=FAIL | `.host-out/results/sim-x8aiou8e/result.json` |
| `test.py run --backend target --target sim_test_target_host --filter "MigrationP11T02.PreservesCharacterizedBehavior" --full-evidence` | PASS（full_pass） | `.host-out/results/sim-88sciu1e/result.json` |
| `test.py list --backend legacy --target sim_primary_slot_real_test` | BLOCKED（Real Primary 需 prepared openssl/runtime） | `.host-out/results/sim-q_572cy0/result.json` |
| `test.py list --backend both --filter "SIM023-LEGACY-ACCOUNT-METADATA-DUAL"` | BLOCKED（同 Legacy 依赖） | `.host-out/results/sim-dbyq4hrc/result.json` |
| `test.py integrity` | FAIL（`gn format --dry-run test/BUILD.gn` exit 2，环境差异，非本卡 Diff） | `.host-out/results/sim-eg64z3mn/result.json` |

## T1 只读取证 — Legacy 确定性写边界（SOURCE_CONFIRMED，services/sim 自基线 7e4b665 字节一致）

| 源码锚点 | 确定性行为 |
| --- | --- |
| `services/sim/src/multi_sim_controller.cpp:1836` `SetShowName` | force/`IsValidData` 失败→NO_SIM_CARD；`GetTargetSimId` 失败→ARGUMENT_INVALID；helper 空→LOCAL_PTR_NULL；`UpdateDataBySimId` 单列 SHOW_NAME；原始 -1→DATABASE_WRITE_FAIL；随后先写 Current 槽名称，再查 `curSimId-1` 越界→ARRAY_OUT_OF_BOUNDS 且 Historical 不写（部分效果） |
| `services/sim/src/sim_rdb_helper.cpp:526` `UpdateDataBySimId` | `EqualTo(SIM_ID, simId)` 单列 Update，原始结果透传，仅 -1 失败 |
| `services/sim/src/sim_rdb_helper.cpp:350` `InsertData` | `int64_t& id` 未赋值，身份以读回为准 |
| `services/sim/src/sim_rdb_helper.cpp:430` `QueryDataByIccId` | 空结果/0 行→SUCCESS；重复匹配取末行；Close + Release |
| `services/sim/src/sim_rdb_helper.cpp:557/600` `ForgetAllData` | 更新槽/标签/条件 active |
| `services/sim/src/sim_rdb_helper.cpp:700` `ClearData` | `Delete(SIM_ID > -1)`，仅测试消费者 |

## Target 设计核对（T1）

- `services/multisim/account/account_store_adapter.{h,cpp}` 头注释明确「TARGET ARCHITECTURE SKELETON / PROPOSED：仅接入 testonly 骨架构建，尚未接入生产，未转移写权」。
- 字段映射：`WriteDisplayName`→sim_id/show_name、`WriteLabel`→icc_id/sim_label_index、`WriteDisplayNumber`→sim_id/phone_number、`WriteImsPreference`→icc_id/ims_switch、`WriteRemoval`→NotImplemented。
- `services/multisim/account/topology_metadata.cpp` `UpdateMetadata`/`AcceptMetadata`：按原票 + identity revision + effect knowledge 接纳；无 Historical 且改名称/号码→HistoricalMissing；身份/绑定失效→Conflict；Unknown 滞留 pending 且重叠检查零重发。

## acceptance_assertions 逐项对照

| 断言 | 结果 | 证据路径 |
| --- | --- | --- |
| Provider 调用与实际提交 | passed（Host 观测 Provider 单列调用与仿真提交）；NOT_RUN（真实 Provider 行/提交因果，产品） | `.host-out/results/sim-88sciu1e/result.json`（MigrationP11T02 断言 sim_id=101/show_name 一次写）；`account_store_adapter.cpp:48` |
| Current/Historical | passed（Target Host：两视图均改/缺 Historical→HistoricalMissing）；NOT_RUN（Legacy 稀疏 101@1 Historical 越界运行时） | `.host-out/results/sim-88sciu1e/result.json`；`multi_sim_controller.cpp:1859-1868`（源码确认 Current 先写 Historical 不写） |
| 业务回调和通知 | passed（Host：既有 AF2AccountMetadata.LegacyFieldContract 覆盖通知代理）；NOT_RUN（产品通知） | `test/cases/target/primary/c0_topology_integration_test.cpp:4608`（7 写/5 通知）；产品 NOT_RUN |
| 前置零写 | passed（Host：Target 权限/无卡/Binding 拒绝零写；Legacy 源码 SOURCE_CONFIRMED）；NOT_RUN（Legacy 运行时专项提案） | `AF2AccountMetadata.PermissionAndHistoricalIdentityWithoutBinding`；`multi_sim_controller.cpp:1838-1850` |
| 原始 -1/0/1 | passed（Host：-1→DATABASE_WRITE_FAIL 无缓存写；0/1→进缓存；Target -1/成功/0-Unknown 均覆盖）；NOT_RUN（正数真实提交） | `sim_rdb_helper.cpp:526`；`.host-out/results/sim-88sciu1e/result.json`（-1 Rejected/成功/0 Unknown 三支） |
| 101@1 且 Historical 长度 2 的写后错误及重试 | NOT_RUN（仅 SOURCE_CONFIRMED，保留为待实现 Host 提案 `RealSimPrimary.MigrationP11T02SparseNameReportsPartialWrite`） | `multi_sim_controller.cpp:1864-1868`（Current 已写、Historical 越界 ARRAY_OUT_OF_BOUNDS） |
| 读/建行 identity 和 Close/Release | passed（Host Adapter 一次 Insert 后读回身份）；NOT_RUN（真实 ResultSet Close 观测、产品身份） | `test/cases/internal/shutdown_test.cpp:110`（AdapterUsesOneInsertThenReadBackIdentity）；`sim_rdb_helper.cpp:430` |
| 不覆盖角色列 | passed（Host：单列 show_name/label 写，角色列由 Role Assignment 保留；Legacy 单列 SOURCE_CONFIRMED）；NOT_RUN（产品真实行） | `account_store_adapter.cpp:48/57`；`multi_sim_controller.cpp:1851-1854`（仅 SHOW_NAME） |
| 兼容差异待裁决 | BLOCKED（写后错误/通知/部分效果兼容 DECISION_REQUIRED，产品裁决未出） | 任务 JSON `product_gate`；`implementation_evidence.t4_findings` |

## 缺口/移交（如实记录，非本轮缺陷）

1. 稀疏 101@1 + Historical 长度 2 写后错误：NOT_RUN，保留为待实现 Host 提案。
2. 写后错误/通知/部分效果兼容：DECISION_REQUIRED（产品）。
3. Target `WriteRemoval`/`ForgetAllData`：NotImplemented（M7 开放）。
4. force/inactive/仅历史/空/重复/并发换槽组合：Legacy NOT_RUN。
5. 真实 Provider 行/提交因果、权限、SA/IPC、JS/ANI：NOT_RUN（产品）。
6. `SetShowNumberToDB` → P1.4；建行 Unknown → P1.1-T03。
