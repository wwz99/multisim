# P1.1-T01/T02 T3 实现与 T4 独立审查（2026-12-07）

本记录覆盖 P1.1-T01/T02 在 T3 阶段的**部分实现**与 T4 独立审查结论。
Host 结论为 **BLOCKED**，不是产品 PASS；T02 removal/生产解绑仍 `NOT_RUN`。

## 1. 输入

| 项 | 值 |
| --- | --- |
| 工作区 HEAD | `e171313a945cc386a5dba141de51bbd620348d47`（上游 merge；account 生产文件与 `73f309e0` 相同） |
| 任务卡 | `docs/SIM_Migration_Tasks.json` 的 `P1.1-T01`、`P1.1-T02` |
| 环境 | Ubuntu 26.04.1 / WSL2；Clang 21.1.8；GN 1000；Ninja 1.13.2 |
| 范围 | 仅 `services/multisim/account`、Target 测试、测试注册/架构守卫；未改 Legacy 生产、Golden、Oracle、产品写权 |

## 2. 新框架业务代码

### 2.1 T01 账户查询入口

- [legacy_entry.h](../../../../account/legacy_entry.h)：新增 `SimLegacyAccountLookup`、
  `SimLegacyTargetSimIdStatus`、`SimLegacyAccountInfo`、`SimLegacyAccountQuery`。
  该 facade 只借用 `SimTopologyService`，不持有业务状态。
- [topology_service.cpp](../../../../account/topology_service.cpp)：新增
  `FindLegacyActiveSlot`（Active Current + position 的首槽）、
  `ReadLegacyAccountAtSlot`（未知槽/无卡→NoCard，有卡但无 Current/空 ICCID→NotLoaded）、
  `ReadLegacyTargetSimId`（槽边界→ArgumentInvalid，范围内读行 simId，行缺口保持 Success/0）、
  `ListLegacyAccounts`（all/active、denied 裁剪）。
- [account_registry.cpp](../../../../account/account_registry.cpp)：新增 `ReadAll()` 值快照，
  避免查询直接暴露 registry 迭代器。
- 正式入口：`SimModule::GetSlotId/GetSimId/GetTargetSimId/GetAllSimAccountInfoList/GetActiveSimAccountInfoList`
  已在 `infrastructure/assembly/sim_module.h` / `sim_module_factory.cpp` 接入
  `SimLegacyAccountQuery`；Stop 后返回 `-1`/空集。
- 用户于 2026-12-07 批准 T01 范围扩展（`scope_authorization`）：头文件公共声明、SimModule 装配、
  正式测试、源表/流目录/架构 token 守卫；未改 Legacy 生产、Golden、Oracle 或产品写权。

### 2.2 T02 单字段 Store CRUD

- 本轮**没有新增 T02 生产写路径**。既有 `SimTopologyService::SetDisplayName` →
  `UpdateMetadata` → `SimAccountStoreAdapter::WriteDisplayName` 保持原实现。
- 原因：removal/解绑的 provider 端口与 `SimRdbHelper::ForgetAllData` 桥接、
  槽复用/身份关联、effect/部分效果语义尚未裁决；本轮曾试做 adapter removal，
  T4 审查判定为“未接真实 Legacy bridge + 忽略 subscription”，已整体回退。
- T02 的 `WriteRemoval` 仍为 `NotImplemented()`，生产解绑仍属 `NOT_RUN/deferred`。

## 3. 测试与结果

新增 Target 用例：

- [p1_1_t01_test.cpp](../../../cases/target/migration/p1_1_t01_test.cpp)
  `MigrationP11T01.PreservesCharacterizedBehavior`：7/101、Active Current、inactive 已加载、
  NoCard、unknown slot、Current/Historical、denied、GetTargetSimId Success/ArgumentInvalid/out=0、
  7/101 all-list 成员。
- [p1_1_t02_test.cpp](../../../cases/target/migration/p1_1_t02_test.cpp)
  `MigrationP11T02.PreservesCharacterizedBehavior`：name 成功、provider -1、无 Historical、
  Unknown 挂起、label 校验/未知 ICCID。
- [sim_module_integration_test.cpp](../../../cases/target/infrastructure/sim_module_integration_test.cpp)
  `MigrationP11T01.SimModulePreservesCharacterizedBehavior`：正式 `SimModule` 入口的
  GetSlotId/GetSimId/GetTargetSimId/列表、Stop 后拒绝。
- `cases/sources.gni` 已通过 `scripts/update_case_sources.py` 登记；flow catalog 已重新生成。

| 检查 | 结果 | 证据 |
| --- | --- | --- |
| 新增三例 Target（含正式 SimModule 入口） | PASS | [focused-t01-t02-result.json](focused-t01-t02-result.json)（sim-0xdzi3i2） |
| 既有 T01/T02 Target 10 例 | PASS | 全量报告 |
| Target 全量 + 分片 | PASS | [full-target-result.json.gz](full-target-result.json.gz) |
| architecture（structure/language/migration/layout/directory） | PASS | [architecture.log](architecture.log) |
| technical | PASS | 全量报告 |
| integrity | FAIL（本地 `gn format --dry-run` 对 `test/BUILD.gn` 返回 2，文件未被本 diff 修改） | [integrity.log](integrity.log) |
| Legacy/Both | BLOCKED（缺 pinned OpenSSL/runtime） | 前序取证记录 |

## 4. T4 独立审查结论

独立审查（非实现者）结论：**Host BLOCKED，产品 NOT_RUN**。已修复/回退的项不再列出；
剩余阻塞：

1. **R1 许可范围（已由用户 2026-12-07 授权）**：`account_registry.h`、`topology_service.h`、
   SimModule 装配、正式测试与架构守卫已加入 T01 `permitted_scope`；仍需架构 Owner 对
   `topology_service.h` include `legacy_entry.h` 的 Owner→兼容 facade 方向签认。
2. **R2/R3 语义裁决**：已补“有卡但无 Current”的 `NotLoaded` 测试；剩余是
   Binding 作为“有卡”代理与 Legacy `IsValidData/HasSimCard` 的等价性仍需裁决。
   `GetTargetSimId` 的 in-range 无行保留 Success/0 是对 Legacy 占位语义的近似，
   且 catalog 边界与 Legacy `localCacheInfo_` 边界不同，仍需裁决/测试。
3. **R4 覆盖**：仍缺 active Current 无 Binding、Reload 前后、historical-only、原槽被占、
   重复 active/首命中、读路径零写、`GetAll/GetActive` 的 `NO_SIM_CARD`/空集返回码；
   `GetSimId` 成功/已加载 inactive 已补。
4. **R5 生产入口（已补齐）**：`SimModule` 正式入口已接入并有
   `MigrationP11T01.SimModulePreservesCharacterizedBehavior` 覆盖；组件级
   `p1_1_t01_test.cpp` 仍保留作细分分支证据。
5. **R6 CD-04 扩展**：all-list 对 7/101 按 simId 排序返回，Legacy `SortAllCache` 按
   `simId-1` 稠密下标，行为不同；CD-04 只批准 Historical 稀疏丢行。需裁决或明确 Target 差异。
6. **R7 Stop/lifecycle**：新查询无 `TelLifecycle::Lease(Read)` 或 `SealDiscovery` 后准入；
   Stop 后仍可查询，需明确契约并测试。
7. **R8 架构守卫**：新增 `p1_1_t01_t3_20261207_source_evolution.json`（5 个 T01 文件，精确
   hash 仍在），并修改 `source_evolution.py`/`check_structure.py`/
   `check_directory_migration.py`/`comment_evolution.py`/`test_comment_evolution.py`
   允许受控 token 子序列。该例外与 manifest 需架构 Owner 签认；manifest 目前是
   untracked，最终提交必须纳入。
8. **T02 removal**：M7 生产解绑未实现；需在 T02/T3 范围裁决后另做，不能作为已完成。

## 5. 复跑入口

```sh
TEST=telephony_core_service/services/multisim/test
python3 -B "$TEST/scripts/test.py" run --backend target --target sim_test_target_host \
  --filter "MigrationP11T01.*:MigrationP11T02.*" --full-evidence
python3 -B "$TEST/scripts/test.py" all --backend target
python3 -B "$TEST/scripts/run_architecture.py" --with-gn --migration --output /tmp/sim-arch
```

产品门禁（真实 Provider/DataShare 行、权限、SA/IPC、JS/ANI、真机、写权切换）全部
`NOT_RUN`；本记录不将 Host 结果描述为产品通过。
