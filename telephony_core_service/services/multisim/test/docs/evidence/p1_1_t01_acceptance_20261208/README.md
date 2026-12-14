# P1.1-T01 T1/T2 验收对照与注释一致性自检（2026-12-08）

本文补齐 P1.1-T01 第 7 步三项产出：① acceptance_assertions 逐条对照；② 注释一致性自检结论；
③ 测试结果的 `.host-out/results/sim-*/result.json` 实际路径引用。整卡结论仅为组件 Host 证据，不代表产品 PASS。

| 项 | 值 |
| --- | --- |
| 工作区 HEAD | `e171313a945cc386a5dba141de51bbd620348d47`（branch `main`） |
| 执行环境 | WSL2 Linux x86_64；Clang 21.1.8；GN 1000；Ninja 1.13.2 |
| 本卡范围 | 仅 Account 查询只读取证与回归；未改 Legacy 生产、Golden、Oracle、产品写权 |

## 1. acceptance_assertions 逐条对照

来源断言（任务 JSON `acceptance_assertions`）：
“用 7/101 验证活动槽、首命中、历史无绑定、Reload 前后及原槽被占时的持久身份；比较 GetSimId 的卡/槽/ICCID 顺序、
GetTargetSimId 的 ARGUMENT_INVALID/out=0、列表业务与传输返回、读路径副作用及 CD-04 批准差分”。

| # | 断言 | 结果 | 证据路径 |
| --- | --- | --- | --- |
| 1 | 7/101 活动槽（GetSlotId：active→slotIndex，inactive/未知→-1） | **passed** | `.host-out/results/sim-ixkflzt0/result.json`（`MigrationP11T01.PreservesCharacterizedBehavior`：GetSlotId(101)=1、GetSlotId(7)=-1、GetSlotId(42)=-1）；`.host-out/results/sim-oinlk4gb/result.json` 全量回归同例 PASS |
| 2 | 首命中（重复 active 的首个 active slot） | **NOT_RUN**（单 active 首命中由 #1 覆盖；重复 active 未注入私有容器，仅记录源码顺序） | `t2_proposals[RealSimPrimary.MigrationP11T01IdentitySlotQueries]`（PROPOSAL_NOT_RUN）；源码 `topology_service.cpp:513 FindLegacyActiveSlot` 取 `slot < *first` 的最小槽 |
| 3 | 历史无绑定 | **passed** | `.host-out/results/sim-ixkflzt0/result.json`（`ReadAccount(101, Historical)` 返回 "Old 101" 投影、无 Binding）；`.host-out/results/sim-oinlk4gb/result.json`（`AF2Reload.SparseAccountReloadKeepsPersistedIdentity`） |
| 4 | Reload 前后持久身份 | **passed**（Target）；Legacy **BLOCKED** | `.host-out/results/sim-oinlk4gb/result.json`（`AF2Reload.SparseAccountsRebindToTheObservedApplications`、`SparseAccountReloadKeepsPersistedIdentity`、`FreshAccountReloadKeepsViewsIndependent`）；Legacy 历史证据 `baf5e8f4`（`RealSimPrimary.*`，见 `batch_2a_evidence`），本机现缺 prepared `--openssl-root`/`--runtime-root` |
| 5 | 原槽被占时持久身份 | **passed**（Target） | `.host-out/results/sim-oinlk4gb/result.json`（`AF2Reload.SparseAccountsRebindToTheObservedApplications`：Binding 换位且不插新行） |
| 6 | GetSimId 卡/槽/ICCID 顺序 | **passed**（成功路径）；错误折叠 **NOT_RUN** | `.host-out/results/sim-ixkflzt0/result.json`（GetSimId(槽0)=7、GetSimId(槽1)=101）；`entry_evidence_audit.open`（LOCAL_PTR_NULL/NO_SIM_CARD/SLOTID_INVALID/CORE_ERR_SIM_CARD_LOAD_FAILED 未验证，卡/槽/ICCID 校验次序缺） |
| 7 | GetTargetSimId ARGUMENT_INVALID/out=0 | **passed** | `.host-out/results/sim-ixkflzt0/result.json`（`GetTargetSimId(slot 2)` → ArgumentInvalid 且 out=0；有效槽 → Success） |
| 8 | 列表业务与传输返回 | **passed**（业务向量）；传输/IPC **NOT_RUN** | `.host-out/results/sim-ixkflzt0/result.json`（GetAll=2、GetActive=1、denied 裁剪 ICCID/number）；`entry_evidence_audit.open`（Controller 业务码/Stub 传输码/Proxy 映射未验证） |
| 9 | 读路径副作用（零写、零通知） | **NOT_RUN** | `implementation_evidence.t4_findings` R4（读路径零写缺）、`t2_proposals`（“测量窗无 Provider 读写、无通知”未落地） |
| 10 | CD-04 批准差分（Historical 稀疏丢行） | **NOT_RUN**（Both/Oracle 未注册；差异已登记为 known approved difference） | `batch_2a_evidence.known_approved_difference`：“CD-04 Historical 稀疏丢行；Legacy 41/49 遗漏，Target 保留合法行”；`batch_2a_evidence.both_oracle = NOT_RUN` |

## 2. 注释一致性自检结论

按 [MultiSIM_CPP_Coding_Standard.md §2.2.6 / 第 10 章 AI 注释](../../../docs/MultiSIM_CPP_Coding_Standard.md#functions)
对本卡 T3 部分实现新增/修改函数与复用测试逐一比对实现与注释：

| 文件 | 新增/修改项 | 函数头/注释 | 一致性结论 |
| --- | --- | --- | --- |
| `account/legacy_entry.h` | `SimLegacyAccountLookup`/`SimLegacyTargetSimIdStatus`/`SimLegacyAccountInfo`/`SimLegacyAccountLookupResult`/`SimLegacyAccountQuery`/`StartLegacyOrdinaryActivation` | `@brief` 齐全，类头说明稀疏 simId、active-first、NoCard/NotLoaded 契约 | **一致** |
| `account/topology_service.cpp` | `FindLegacyActiveSlot`/`ReadLegacyAccountAtSlot`/`ReadLegacyTargetSimId`/`ListLegacyAccounts`/`SimLegacyAccountQuery::*` | 每个函数 `@brief` 齐全；`ReadLegacyTargetSimId` 内注释说明 out=0 哨兵语义 | **一致** |
| `account/account_registry.cpp` | `ReadAll()` | `@brief` 说明值拷贝、不暴露迭代器 | **一致** |
| `infrastructure/assembly/sim_module.h` | `GetSlotId/GetSimId/GetTargetSimId/GetAllSimAccountInfoList/GetActiveSimAccountInfoList` | `@return` 说明 Stop/缺值语义 | **一致** |
| `infrastructure/assembly/sim_module_factory.cpp` | 上述 5 个正式入口实现 | 每个 `@brief` 说明“Legacy-compatible … through the formal module entry”与 Stop 守卫一致 | **一致** |
| `test/cases/target/migration/p1_1_t01_test.cpp` | `SparseRecord`/`SeedAccount`/`MigrationP11T01.PreservesCharacterizedBehavior` | Doxygen 头 + SIM_TEST_FLOW 标记（production_entry/call_chain/assertions/breakpoints/coverage_boundary）与代码一致 | **一致** |

**结论**：新增/修改函数均有适用 Doxygen 函数头，注释与实现逐项相符，无空泛、凑数或确定性臆测注释；
未发现“注释描述与代码行为相反”的失真。架构/注释静态检查 `run_architecture.py`（含 comment 检查）在
`.host-out/results/sim-oinlk4gb/result.json` 记录为 `architecture: PASS`、`technical: PASS`。

**待确认问题（不阻塞 T1/T2）**：
1. `ListLegacyAccounts` 的 `@brief` 写 “legacy current/all view order”，但 all-list 实际按 `simId` 升序排序；
   与 Legacy `SortAllCache` 的 `simId-1` 稠密下标顺序不同，属 T4 审查 R6（CD-04 扩展未批准）。注释描述的是 Target
   当前意图，建议在 CD-04 裁决后同步注释措辞。
2. `SimLegacyAccountInfo` 各字段仅有结构体级 `@brief`，字段靠自解释命名表达，未逐字段注释（§2.2.6 对 public
   struct 字段无强制逐字段要求，属可接受）。
3. `ReadLegacyTargetSimId` 的“范围内无行保持 Success/0”是 R3 待裁决语义；注释准确描述当前实现，语义本身待裁决。

## 3. 实际证据路径（磁盘可核对）

| 用途 | result.json 路径 | HEAD | 内容 |
| --- | --- | --- | --- |
| 本卡 T1/T2 聚焦复跑（2 例） | `.host-out/results/sim-ixkflzt0/result.json` | `e171313a9` | `MigrationP11T01.SimModulePreservesCharacterizedBehavior` PASS、`MigrationP11T01.PreservesCharacterizedBehavior` PASS |
| 本卡 T1/T2 全量 Target 回归 | `.host-out/results/sim-oinlk4gb/result.json` | `e171313a9` | 292 例全 PASS（含 AF2Reload/AF2Discovery/MigrationP11T01/MigrationP11T02）；`architecture: PASS`、`technical: PASS`、`integrity: FAIL`（GN `gn format --dry-run` 环境差异） |
| T3 聚焦新 Target 用例（3 例） | `.host-out/results/sim-0xdzi3i2/result.json` | `e171313a9` | 含 `MigrationP11T01.SimModulePreservesCharacterizedBehavior`、`MigrationP11T01.PreservesCharacterizedBehavior`、`MigrationP11T02.PreservesCharacterizedBehavior` 均 PASS |
| T3 全量 Target | `.host-out/results/sim-yqtr0ai2/result.json` | `e171313a9` | 291 例 PASS |
| T1 入口取证 Target 6 例 | `.host-out/results/sim-qq_69ajh/result.json` | `21cfc9072` | 6 例 AF2Discovery/AF2Reload PASS |
| T1 入口取证 Legacy（BLOCKED） | `.host-out/results/sim-v7awxtf8/result.json` | `21cfc9072` | 0 例（缺 pinned openssl/runtime） |

> 注：`.host-out/results/sim-xtueem3r/result.json`、`.host-out/results/sim-sln3qj66/result.json` 为 `MigrationP11T01.PreservesCharacterizedBehavior`
> 的 **FAIL** 记录，但其失败断言引用 `"Moved 41"/"Old 41"` 与第 139–140 行，对应的是已废弃的 41/49 槽换位实验版
> `p1_1_t01_test.cpp`，**不是当前 7/101 版（160 行）**。当前版在本卡聚焦与全量复跑中均 PASS，这两条 FAIL 不作本卡结论。

## 4. 产品门禁与 T3/T4 裁决（如实记录）

- **产品门禁全部 NOT_RUN**：真实 Provider 读写归因、EXT、Caller 权限与 SA/IPC、异常重复记录及占位值产品可达性。
- **T4 独立审查 DECISION_REQUIRED（摘自 `implementation_evidence.t4_findings`）**：
  - R2：Binding 作为“有卡”代理与 Legacy `IsValidData`/`HasSimCard` 等价性 → DECISION_REQUIRED；
  - R3：`GetTargetSimId` 范围内无行 Success/0 与 catalog-vs-cache 边界 → DECISION_REQUIRED；
  - R4：no-Binding active、Reload、historical-only、slot 复用、首命中、零写、列表返回码覆盖缺口；
  - R6：all-list 7/101 按 `simId` 排序与 Legacy `SortAllCache` `simId-1` 稠密顺序不同，CD-04 扩展未批准；
  - R7：组件 facade 生命周期准入（`TelLifecycle::Lease(Read)`/`SealDiscovery`）→ DECISION_REQUIRED；
  - R8：架构 PASS，但 source-evolution/token 例外与 manifest 需架构 Owner 签认（R1 相关 header 方向亦待签认）。
