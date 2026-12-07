# P1.1-T01/T02 账户入口取证（2026-12-07）

本记录只覆盖 `P1.1-T01`（GetSlotId/GetSimId/GetTargetSimId 与历史查询）和
`P1.1-T02`（单字段 Store CRUD）的入口、调用链、现有行为和测试覆盖核对。
不是 T3/T4 迁移实现、不是产品切换，也不证明 Provider、RIL/HDI、SA/IPC、
真实设备或产品验收。

## 1. 输入、环境与工作区

| 项 | 值 |
| --- | --- |
| 工作区 HEAD | `21cfc90723497a138ae401214bbec5ab1046fda9` |
| 任务卡基线 | `7e4b665bea670307cc7f2d709302cc86cc9a7519` |
| 历史执行证据 SHA | `baf5e8f4cc94e8f5d83a6ac0d48e817089c0adc9`（tree `bfc1c8d4e56dac7564b282b022dc5ed9f7879024`） |
| 环境 | Ubuntu 26.04.1 LTS / WSL2 6.18.58.1；Clang 21.1.8；GN 1000；Ninja 1.13.2；Python 3.14.4 |
| 后端 | Host only（target `sim_test_target_host`；legacy `sim_primary_slot_real_test`） |
| 工作区 | 取证执行期间未修改生产、Golden、Oracle 或兼容契约；本轮只新增本证据记录并更新两张任务卡的阶段/证据字段 |

历史执行 SHA 距 HEAD 47 个提交，但
`git diff 7e4b665..HEAD -- services/sim services/core frameworks/native` 为空
（`git diff --quiet` 返回 0）。本记录中所有 Legacy 源码行号均在 HEAD 复核。

## 2. 复用的现有资料与适用性

- 迁移设计、任务契约、Owner、Legacy 锚点：`docs/SIM_Migration_Tasks.json` 的
  `P1.1-T01`/`P1.1-T02`、`docs/reference_archive/migration/SIM_Architecture_Refactor_Design.md`
  （SIM-021/022/023/031/055）、`docs/reference_archive/architecture/SIM_Target_Architecture_Design_v1.2.md`
  （§9.3/§9.4）。
- 已批准兼容契约：[CD-01/CD-04](../../../../../../docs/reference_archive/architecture/AF2_Compatibility_Decisions_Approved_20261126.md)。
- 历史 Host 证据：任务卡 `batch_2a_evidence`、`batch_2b_evidence`、
  `test_observations`（执行 SHA `baf5e8f4`）。这是历史记录，不是本轮重新执行。
- 本轮适用性判断：
  - Legacy 生产源码在 `7e4b665..HEAD` 完全未变，可继续引用其
    `SOURCE_CONFIRMED` 结论；历史 Legacy 测试体只有机械改名/格式化
    （如 `rig.provider` → `rig.simProvider_`），相关断言未变，因此
    `baf5e8f4` 的 Legacy `TEST_CONFIRMED` 仍覆盖同一行为。
  - Target `services/multisim/account` 与 Target 测试在本轮有实质重构；
    旧 Target 结果不作为当前结论。本轮在 HEAD 重新执行了 T01/T02 的
    Target 现有用例（见第 3、4 节）。
  - CD-04 只批准纠正 Historical 稀疏丢行；Legacy 的 41/49 丢行观察仍是
    已批准差异，不改写为 Legacy 缺陷修复。

## 3. P1.1-T01 取证结论

### 3.1 入口与调用链（HEAD 源码）

Legacy 查询链（全部在 HEAD 复核，锚点与任务卡一致）：

| 层 | 入口/位置 | 关键行为 |
| --- | --- | --- |
| Client | `frameworks/native/src/core_service_client.cpp:530` GetSlotId、`:540` GetSimId | proxy 空返回 `TELEPHONY_ERROR`，否则透传 |
| Proxy | `frameworks/native/src/core_service_proxy.cpp:909` GetSlotId、`:936` GetSimId | `simId<=0`/非法 `slotId` 返回 `ERROR`；IPC 失败返回 `ERROR` |
| Stub | `services/core/src/core_service_stub.cpp:820` OnGetSlotId、`:832` OnGetSimId | 读参后调用 Core，回写 int32 |
| Core | `services/core/src/core_service.cpp:533/538` | 直接委托 `CoreServiceSim` |
| CoreServiceSim | `services/core/src/core_service_sim.cpp:347/356` | simManager 空时 GetSlotId 返回 `LOCAL_PTR_NULL`，GetSimId 返回 `TELEPHONY_ERROR`；否则透传 |
| SimManager | `services/sim/src/sim_manager.cpp:691` GetSlotId、`:708` GetSimId、`:405` GetSimAccountInfo | 先取 Read lease，再尝试 EXT；GetSlotId 失败回退 Controller；GetSimId 经自己的 `GetSimAccountInfo(slotId,false,...)` 折叠为 `TELEPHONY_ERROR` |
| Controller | `services/sim/src/multi_sim_controller.cpp:897` GetSlotId、`:915` GetSimId、`:1220` GetSimAccountInfo | GetSlotId 在 Current 缓存中取首个 `isActive==ACTIVE && simId` 命中；GetSimId 传 `denied=true` 后折叠为 `INVALID_VALUE`；GetSimAccountInfo 先 `IsValidData`（卡存在）、再 Current 边界、再 ICCID 非空 |
| 列表 | `services/sim/src/sim_manager.cpp:1623`、`multi_sim_controller.cpp:1985/2005`、`services/core/src/core_service_sim.cpp:1604`、`services/core/src/core_service_stub.cpp:1929`、`frameworks/native/src/core_service_proxy.cpp:3347` | 全量列表无 active 筛选；active 列表按 `isActive`；空结果 `NO_SIM_CARD`；CoreServiceSim 做权限 denied 裁剪和 unsupported slot 裁剪；Stub 只在业务返回 0 时写 size |
| Reload | `multi_sim_controller.cpp:742` GetListFromDataBase、`:768` GetAllListFromDataBase、`:795` SortCache、`:826` SortAllCache、`:136/151` ForgetAllData、`:235` InitData、`multi_sim_monitor.cpp:388` RefreshData、`sim_rdb_helper.cpp:465/492` | Current 用 `QueryAllValidData`，Historical 用 `QueryAllData`；失败保留旧缓存；成功空集清空；`SortAllCache` 按 `simId-1` 下标，稀疏 Historical 丢行（CD-04） |

Target 对应入口：

| 能力 | Target 位置 | 现状 |
| --- | --- | --- |
| 绑定查询 | `services/multisim/account/binding_index.cpp:32` `SimBindingIndex::Find`；`topology_service.cpp:495` `SimTopologyService::FindBinding`；`infrastructure/assembly/sim_module_factory.cpp:150` `SimModule::FindBinding` | 已实现；只按 slot 查已接纳 Binding，没有 `simId→slot` 旧查询 |
| 账户视图 | `topology_service.cpp:501` `ReadAccount`；`sim_module_factory.cpp:155` `SimModule::ReadAccount` | 已实现 Current/Historical 投影；稀疏 ID 合法 |
| Reload | `topology_service.cpp:546/563/583`；`sim_module_factory.cpp:137` | 已实现 Current/Historical 独立 Reload、稀疏 ID、角色成员校验 |
| 旧 GetSlotId/GetSimId/GetAllSimAccountInfoList 兼容入口 | Target 未找到 | **未实现**；当前 Target 只能以 Binding/Account 视图近似表达，T3 须先实现或形成明确裁决 |

`p1_1_t01_test.cpp` 当前不存在，`MigrationP11T01.*` 未注册
（`list --filter MigrationP11T01...` 返回 UNSUPPORTED）。

### 3.2 已确认行为与现有覆盖

- Legacy `SOURCE_CONFIRMED`：active-first 查槽、错误折叠、`GetTargetSimId`
  共享锁内先置 0 并按无符号槽边界判 `ARGUMENT_INVALID`、列表无 active 筛选、
  Current/Historical 各自 Reload、CD-04 稀疏 Historical 丢行。
- Target `TEST_CONFIRMED`（本轮 HEAD 重跑）：6/6 PASS
  （`AF2Reload.SparseAccountsRebindToTheObservedApplications`、
  `AF2Reload.SparseAccountReloadKeepsPersistedIdentity`、
  `AF2Reload.FreshAccountReloadKeepsViewsIndependent`、
  `AF2Discovery.LiveCardDiscoveryCreatesAccountAndBinding`、
  `AF2Reload.LiveAccountsAndRolesSurviveStaleReload`、
  `AF2Reload.IndependentViewsValidateCompleteMembershipAndExactRoleIdentity`）。
  覆盖稀疏 41/49、视图独立、重绑、发现建绑定、过期重载拒绝、角色成员身份；
  不覆盖公开 IPC、`GetSlotId`/`GetSimId` 错误映射、active-first 反向查询。
- Legacy 历史 `TEST_CONFIRMED`（`baf5e8f4`，4 例 PASS）：稀疏 41/49
  换位与首命中、历史丢行、视图独立、Manager 默认数据。当前 HEAD 未重跑
  （见 3.4）。
- 共享断言 `SIM021-ACCOUNT-RELOAD-FRESH-VIEWS` 两侧分别由
  `RealSimPrimary.FreshAccountReloadKeepsViewsIndependent` 与
  `AF2Reload.FreshAccountReloadKeepsViewsIndependent` 执行；本切片没有
  CLI Both/Oracle 注册。

### 3.3 仍缺的证据

1. `GetSimId` 的四类错误（`LOCAL_PTR_NULL`、`NO_SIM_CARD`、
   `SLOTID_INVALID`、`CORE_ERR_SIM_CARD_LOAD_FAILED`）均被 Manager 折叠为
   `TELEPHONY_ERROR`，没有当前用例逐项验证；Controller 独立方法又折叠为
   `INVALID_VALUE`。
2. `GetTargetSimId` 的越界 `ARGUMENT_INVALID` / `out=0`、范围内直接读行
   `simId` 没有当前用例；真实调用者（`SetShowName`、`SetShowNumberToDB`、
   `SetShowNameToDB` 等）未见执行。
3. `GetAllSimAccountInfoList`/`GetActiveSimAccountInfoList` 的
   Controller 业务码、Stub 传输码、Proxy 映射、denied 裁剪、unsupported
   slot 裁剪没有当前用例；现有列表用例只读名称。
4. Reload 失败保留旧缓存、成功空集清空、null ResultSet 没有当前用例；
   `ExerciseSparseAccountReload` 覆盖删行与空 Historical 字段，但不覆盖
   Provider 失败/空结果返回码。
5. 负槽、上界、inactive、空缓存、重复 active 的首命中行为没有当前用例；
   任务卡要求的 7/101 固定夹具尚未落地（现有共享场景用 41/49）。
6. Target 侧没有 `GetSlotId`/`GetSimId`/列表兼容入口，也没有
   `MigrationP11T01.PreservesCharacterizedBehavior` 用例；T3 不能据此宣称
   旧查询已迁移。
7. 产品门禁未覆盖：真实 Provider 读写归因、EXT、Caller 权限、SA/IPC、
   占位 `simId` 的产品可达性。

### 3.4 本轮执行

```sh
TEST=telephony_core_service/services/multisim/test
python3 -B "$TEST/scripts/test.py" run --backend target --target sim_test_target_host \
  --filter "AF2Reload.SparseAccountsRebindToTheObservedApplications:AF2Reload.SparseAccountReloadKeepsPersistedIdentity:AF2Reload.FreshAccountReloadKeepsViewsIndependent:AF2Discovery.LiveCardDiscoveryCreatesAccountAndBinding:AF2Reload.LiveAccountsAndRolesSurviveStaleReload:AF2Reload.IndependentViewsValidateCompleteMembershipAndExactRoleIdentity" \
  --full-evidence
```

结果：`PASS` 6/6；HEAD `21cfc907`；报告
`.host-out/results/sim-qq_69ajh/result.json`（已复制为
[`t01-target-result.json`](t01-target-result.json)）。

Legacy 重跑尝试：

```sh
python3 -B "$TEST/scripts/test.py" run --backend legacy --target sim_primary_slot_real_test \
  --filter "RealSimPrimary.SparseAccountsKeepTheirIdentityAfterProviderSlotRebind" --full-evidence
```

结果：`BLOCKED`，`host-build` 退出码 2，原因
`Real Primary requires prepared --openssl-root and --runtime-root`；
报告 `.host-out/results/sim-v7awxtf8/result.json`（build 记录已复制为
[`legacy-blocked-build.json`](legacy-blocked-build.json)）。未运行，
不是 PASS/FAIL。

### 3.5 阶段结论

- T1 入口取证：**满足**（Legacy 源码/调用链/历史证据适用性已核实，
  Target 现有 6 例在 HEAD 重跑 PASS）。
- 可进入 **T2 确定性 Host 分支**，但 T2 的 4 个提案
  （`IdentitySlotQueries`、`InternalTargetResolution`、`HistoricalReload`、
  `PreservesCharacterizedBehavior`）仍未实现/注册，故 T2 未闭合。
- **不满足 T3**：至少需要补齐 `GetSimId`/`GetTargetSimId`/列表/Reload
  失败分支的精确 Host 证据，并明确 Target 旧查询入口；Legacy 当前 SHA
  重跑仍受依赖阻塞。

## 4. P1.1-T02 取证结论

### 4.1 入口与调用链（HEAD 源码）

Legacy 写链（任务卡 42 个 `legacy_source` 锚点在 HEAD 全部命中；以下为主要顺序）：

| 层 | 入口/位置 | 关键行为 |
| --- | --- | --- |
| JS/有权限入口 | `frameworks/js/sim/src/napi_sim.cpp:1808` NativeSetShowName、`frameworks/ets/ani/sim/src/cxx/ani_sim.cpp:628` | 产品门禁，未执行 |
| Client/Proxy | `frameworks/native/src/core_service_client.cpp:765`、`core_service_proxy.cpp:1380` | Proxy 先校验槽和字符串长度；IPC 失败/回调空返回 IPC/参数错误 |
| Stub/Core | `core_service_stub.cpp:1270`、`core_service.cpp:630` | 透传 callback |
| CoreServiceSim | `core_service_sim.cpp:633` | system app、`SET_TELEPHONY_STATE`、simManager/callback、multi-SIM capability 后异步执行；受理返回 0，业务结果走 callback |
| SimManager | `sim_manager.cpp:501` | Business lease；`IsValidSlotId`/controller 空返回 `LOCAL_PTR_NULL`；仅 Controller 成功时 `NotifySimAccountChanged` |
| Controller | `multi_sim_controller.cpp:1836` SetShowName、`:1270` GetTargetSimId、`:854` IsValidData | `force=false` 先验卡；`GetTargetSimId` 置 out=0/越界 `ARGUMENT_INVALID`；按 `simId` 单列 `SHOW_NAME` Update；仅原始 `-1` 返回 `DATABASE_WRITE_FAIL`；0/1 继续；先改 Current 缓存，再查 `simId-1` Historical 边界，越界 `ARRAY_OUT_OF_BOUNDS`；无补偿/重试 |
| Store | `sim_rdb_helper.cpp:526` UpdateDataBySimId、`:120` Update、`:350` InsertData、`:430` QueryDataByIccId、`:541` UpdateDataByIccId、`:557/600` ForgetAllData、`:700` ClearData | `EqualTo(SIM_ID, to_string(simId))` 单列 Update；`ClearData` 是 `SIM_ID > -1` 批删；`InsertData(int64_t&)` 不回填 id |
| 初始化/解绑 | `multi_sim_controller.cpp:235` InitData、`:425` InitIccId、`:474` UpdateDataByIccId、`:526` InsertData、`:550` InsertEsimData、`:2181/2191` IsEsim/UpdateSimPresent；`multi_sim_monitor.cpp:388/800` | 按 ICCID 匹配后插入/更新；生产解绑 `ForgetAllData` 更新槽/标签/条件 active |
| 其它 | `sim_manager.cpp:1589` SetSimLabelIndexByIccId、`multi_sim_controller.cpp:616`、`:1785` SetShowNumberToDB、`sim_file.cpp:149` UpdateMsisdnNumber | 标签按 ICCID；号码先写卡再写 DB（P1.4） |

Target 对应入口：

| 能力 | Target 位置 | 现状 |
| --- | --- | --- |
| 名称写入 | `infrastructure/assembly/sim_module_factory.cpp:461` `SimModule::SetShowName` → `infrastructure/compatibility/api/legacy_account_entry.cpp:104` `SimLegacyFacade::SetShowName` → `services/multisim/account/topology_metadata.cpp:30` `SimTopologyService::SetDisplayName` → `:158` `UpdateMetadata` / `:284` `AcceptMetadata` | 已实现；caller→system→permission→slot→catalog→card 后提交；成功通知 |
| 名称读取 | `sim_module_factory.cpp:471` `GetShowName` → `topology_metadata.cpp:22` `ReadAccountAtSlot` | 已实现；按当前 Binding 读 Current |
| 标签 | `sim_module_factory.cpp:481` `SetSimLabelIndexByIccId` → `topology_metadata.cpp:37` `SetSimLabel` | 已实现；1..10、ICCID 空/未知 `InvalidArgument` |
| Store | `services/multisim/account/account_store_adapter.cpp:48` tracked `WriteDisplayName`、`:57` tracked `WriteLabel`、`:80` `LoadAccounts`、`:91` `MatchAccountByIccid`、`:97` `WriteDiscoveredAccount` | 名称/标签/号码走 metadata provider；匹配/发现走 legacy bridge；`WriteRemoval` 仍 `NotImplemented()`（`:83`） |
| 旧 untracked 重载 | `account_store_adapter.cpp:31/44/46` | 显式 `NotImplemented()`，不是伪成功 |

`p1_1_t02_test.cpp` 当前不存在，`MigrationP11T02.*` 未注册
（`list --filter MigrationP11T02...` 返回 UNSUPPORTED）。

### 4.2 已确认行为与现有覆盖

- Legacy `SOURCE_CONFIRMED`：权限/Manager lease/卡态/槽解析顺序；按 simId
  单列更新；仅 `-1` 失败；0/1 进入缓存；Current 先改、Historical 后判
  `simId-1`；Manager 只整体成功通知；`ForgetAllData`/`ClearData` 边界；
  `InsertData` 不回填 id。
- Target `TEST_CONFIRMED`（本轮 HEAD 重跑）：6/6 PASS
  （`AF2AccountMetadata.LegacyFieldContract`、
  `PermissionAndHistoricalIdentityWithoutBinding`、
  `FieldAndRowIsolationWhileOriginalWriteIsInFlight`、
  `UnknownRequiresExactOriginalEvidenceAfterStop`、
  `ReplacementDoesNotReceiveTheOriginalSlotWrite`、
  `AF2Reload.IndependentViewsValidateCompleteMembershipAndExactRoleIdentity`）。
  共享场景观察：provider calls=7、account notifications=5、label=3、
  name 读回为空、identity 保持；权限/槽/无卡/历史无 Binding 拒绝；并发
  字段/行隔离；Unknown 只按原证据核销；换人后不写后继账户。
- Legacy 历史 `TEST_CONFIRMED`（`baf5e8f4`，7 例 PASS）：Provider 谓词/字段
  顺序、通知、未知 ICCID 标签、Adapter 匹配/建行 identity/Unknown。
- Both `SIM023-LEGACY-ACCOUNT-METADATA-DUAL`：`baf5e8f4` 历史
  `PASS_ZERO_DIFF`；本轮未重跑（Legacy build 阻塞）。共享场景文件在
  `baf5e8f4..HEAD` 只有注释/`using` 变化，Oracle 语义未变。

### 4.3 仍缺的证据

1. **稀疏名称写后错误组合未执行**：101@1、Historical 长度 2、Provider
   明确改一行后 Current 更新成功、Historical `simId-1` 越界返回
   `ARRAY_OUT_OF_BOUNDS`、零通知。这是任务卡 M3，当前只有源码推断，
   `SPARSE_NAME_COMBINED_NOT_RUN`。
2. **写后错误/通知语义待裁决**：Legacy 已落库、Current 已改但返回
   `ARRAY_OUT_OF_BOUNDS`；Target 对缺 Historical 返回
   `HistoricalMissing`。Task T3 需要 `DECISION_REQUIRED`，不能由实现
   自行选择。
3. **Target 单账户删除/解绑未实现**：`WriteRemoval` 为
   `NotImplemented()`，`ForgetAllData` 的生产迁移和部分效果没有 Target
   用例；T02 M7 仍未闭合。
4. **稀疏/异常卡态组合**：101@1、inactive、仅历史、force=true、空缓存、
   重复请求、邻槽换人等没有当前 Host 证据；Legacy 并发形态是
   `INFERRED`，Target 有相邻测试但不等同。
5. **真实 Provider 因果/权限/IPC/JS**：现有 Target 用
   `FakeAccountMetadataProviderPort`；真实 DataShare 行数/提交/读回、
   Caller 权限、SA/IPC、JS/ANI 均未验证。产品门禁仍是
   `DECISION_REQUIRED`/`NOT_RUN`。
6. **`SetShowNumberToDB` 的写后错误**按任务卡交 P1.4，不纳入本卡；
   但它与 T02 名称写后错误共享 `SetShowName` 的缓存/错误路径，P1.4 需
   保持同型语义。
7. Legacy 当前 SHA 重跑阻塞（同上）。

### 4.4 本轮执行

```sh
TEST=telephony_core_service/services/multisim/test
python3 -B "$TEST/scripts/test.py" run --backend target --target sim_test_target_host \
  --filter "AF2AccountMetadata.LegacyFieldContract:AF2AccountMetadata.PermissionAndHistoricalIdentityWithoutBinding:AF2AccountMetadata.FieldAndRowIsolationWhileOriginalWriteIsInFlight:AF2AccountMetadata.ReplacementDoesNotReceiveTheOriginalSlotWrite:AF2AccountMetadata.UnknownRequiresExactOriginalEvidenceAfterStop:AF2Reload.IndependentViewsValidateCompleteMembershipAndExactRoleIdentity" \
  --full-evidence
```

结果：`PASS` 6/6；HEAD `21cfc907`；报告
`.host-out/results/sim-n_54ym26/result.json`（已复制为
[`t02-target-result.json`](t02-target-result.json)）。

Both 场景尝试：

```sh
python3 -B "$TEST/scripts/test.py" run --backend both \
  --filter "SIM023-LEGACY-ACCOUNT-METADATA-DUAL" --compare-with-oracle --full-evidence
```

结果：`BLOCKED`，`host-build` 退出码 2，原因同上；报告
`.host-out/results/sim-kxs9siih/result.json`（build 记录已复制为
[`both-blocked-build.json`](both-blocked-build.json)）。未运行。

### 4.5 阶段结论

- T1 入口取证：**满足**（Legacy 源码/调用链/历史证据适用性已核实，
  Target 现有 6 例在 HEAD 重跑 PASS）。
- 可进入 **T2 Host 特征化**，但 T2 的稀疏写后错误、force/inactive/历史
  组合和提案用例仍未完成。
- **不满足 T3**：至少需要 (a) 稀疏 101@1 写后错误组合的 Host 证据；
  (b) 写后错误/通知/部分效果的兼容裁决；(c) `WriteRemoval`/解绑是否纳入
  T02 的明确决定；(d) 真实 Provider 因果和权限/IPC/JS 的产品门禁证据。

## 5. 本轮新增检查与证据位置

| 检查 | 命令/后端 | 用例 | SHA | 结果 | 证据 |
| --- | --- | --- | --- | --- | --- |
| T01 Target 回归 | `test.py run --backend target` | 6 | `21cfc907` | PASS | [t01-target-result.json](t01-target-result.json) |
| T02 Target 回归 | `test.py run --backend target` | 6 | `21cfc907` | PASS | [t02-target-result.json](t02-target-result.json) |
| T01 Legacy 重跑 | `test.py run --backend legacy` | 1（尝试） | `21cfc907` | BLOCKED（缺 pinned openssl/runtime） | [legacy-blocked-build.json](legacy-blocked-build.json) |
| T02 Both 场景 | `test.py run --backend both` | `SIM023-...`（尝试） | `21cfc907` | BLOCKED（同上） | [both-blocked-build.json](both-blocked-build.json) |
| 提案未注册 | `test.py list --filter MigrationP11T01/T02...` | — | `21cfc907` | UNSUPPORTED/无匹配 | [t01-proposal-absent.json](t01-proposal-absent.json)、[t02-proposal-absent.json](t02-proposal-absent.json) |
| 源表/命名/流目录 | `update_case_sources.py --check`、`test_flow_catalog.py --check`、`check_test_naming.py`、`check_cpp_naming.py` | — | `21cfc907` | PASS（287 Target flows、109 production C++） | 本记录 |
| Integrity | `test.py integrity` | — | `21cfc907` | FAIL（环境/工具） | [integrity-failure.log](integrity-failure.log) |

`integrity` 的失败原因不是 T01/T02 行为：本机 `gn format --dry-run` 会把
`test/BUILD.gn` 的 `libxml2:libxml2` 改写成 `libxml2`，与工作区 OHOS GN
约定不一致。该检查因此未通过；本轮没有改动该文件。其余
`source_boundaries`、`check_public_api`、源表/流目录检查均通过。

## 6. 未运行/受阻项

- Legacy Host 全部相关用例：`BLOCKED`，缺 `libsim028_{strings,securec,cjson}.a`
  与 pinned OpenSSL 3.0.13 头文件；`prepare_*` 依赖离线归档，当前环境未准备。
- Both/Oracle：`BLOCKED`（依赖 Legacy build）。
- T01/T02 提案用例：`NOT_RUN`（文件未创建、未注册）。
- 产品环境：真实 Provider、DataShare 行数/提交因果、RIL/HDI、SA/IPC、
  JS/ANI、真机、HIL、产品验收：`NOT_RUN`。
- 本记录不把 Target Host 结果描述为 Provider、RIL/HDI、SA/IPC 或产品通过。
