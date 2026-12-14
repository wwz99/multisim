# P4.4-T01 T1/T2 只读取证与行为刻画（配置加载、APN 重试与重连）

- 实际输入 SHA：`e171313a945cc386a5dba141de51bbd620348d47`（`main`，工作区含他人未提交改动）
- 阶段：T1 定向只读取证 + T2 行为刻画（Oracle 钉死）；T3 实现等硬前置/契约/Target 齐备；T4 未交审查
- Owner：Card；SIM-041/SIM-044/SIM-045；writer_units `WU-05`（`LEGACY_ACTIVE`）
- 后端：本次只读；config/APN 侧无 Target 实现；IMS Switch 侧有既有 Target 实现与测试
- 平台/环境：Linux x86_64 / glibc / WSL，无产品树、无真机

## 零、结论速览

- **T1 完成**：9 个 legacy_source 函数按「IMS Switch（已有 Target 对象图）」与「配置/APN（无 Target）」两组分别刻画；调用链、校验次序、返回与 out、通知偏序、重试、迟到与关闭语义 SOURCE_CONFIRMED。
- **T2 完成（本卡范围）**：纯逻辑片字节级 Oracle 已钉死；IMS Switch 侧已有 `AF2ImsPreference.*`（Target）与 `RealSimPrimary.ImsPreferencePreservesProviderReturnAndReadSource`（Legacy）回归钉死（本轮未重跑，NOT_RUN）；config/APN 侧无 Target、无 Host 场景。
- **T3 阻塞**：硬前置 P2.6-T01 未实现；Target `card/carrier/config/` 无实现（仅 IMS Switch 走 `infrastructure/assembly/sim_module_factory.cpp` 的 `SimModule::SaveImsSwitch` 既有门面）。
- 本卡未写生产代码、未写测试源、未触碰共享文件，无 in-scope 代码 Diff。

## 一、分组与调用链（SOURCE_CONFIRMED，只读）

本卡 9 函数天然分两组：

| 组 | 函数 | Target 现状 |
| --- | --- | --- |
| A：IMS Switch | `MultiSimController::SaveImsSwitch`(1956)、`MultiSimController::QueryImsSwitch`(1970)、`SimAccountManager::UpdateImsCapFromChip`(134) | IMS Switch 有 Target 门面（`SimModule::SaveImsSwitch`→`SimLegacyFacade::SaveImsSwitch`→`SimTopologyService::SaveImsPreference`）；芯片能力按 behavior_contracts「独立归 Card」 |
| B：配置/APN | `SimAccountManager::Init`(42)、`OperatorConfigCache::LoadOperatorConfig`(199)、`AnnounceOperatorConfigChanged`(423)、`notifyInitApnConfigs`(390)、`PdpProfileRdbHelper::notifyInitApnConfigs`(42)、`SimRdbHelper::Insert`(97) | 无 Target（`card/carrier/config/` 不存在） |

### 组 A：IMS Switch

`MultiSimController::SaveImsSwitch(slotId, imsSwitchValue)`（multi_sim_controller.cpp:1956）：
1. `GetTargetIccId(slotId, curIccid) != SUCCESS || simDbHelper_ == nullptr` → `imsSwitchValue = IMS_SWITCH_VALUE_UNKNOWN(-1)` + 返回 `TELEPHONY_ERROR(-1)`；
2. 否则 `values.Put(SimData::IMS_SWITCH, imsSwitchValue)` → `simDbHelper_->UpdateDataByIccId(curIccid, values)`（**传出 Provider 返回**）。

`MultiSimController::QueryImsSwitch(slotId, imsSwitchValue)`（1970）：
1. 同上失败 → `imsSwitchValue = IMS_SWITCH_VALUE_UNKNOWN(-1)` + `TELEPHONY_ERROR`；
2. 否则 `SimRdbInfo.imsSwitch = IMS_SWITCH_STATUS_UNKNOWN(-1)`；`simDbHelper_->QueryDataByIccId(curIccid, simRdbInfo)`（**返回被忽略**）；`imsSwitchValue = simRdbInfo.imsSwitch`；返回 `TELEPHONY_SUCCESS`（**恒成功，即使查询失败**）。

`SimAccountManager::UpdateImsCapFromChip(slotId, imsCapFromChip)`（sim_account_manager.cpp:134）：`operatorConfigCache_ == nullptr` → 静默 return；否则 `operatorConfigCache_->UpdateImsCapFromChip(slotId, imsCapFromChip)`（operator_config_cache.cpp:505：置 `isUpdateImsCapFromChipDone_=true` + `LoadOperatorConfigFile` + 条件 CHR 上报/移除超时定时器）。

### 组 B：配置/APN

`SimAccountManager::Init(slotId)`（sim_account_manager.cpp:42）：`telRilManager_`/`simFileManager_`/`simStateManager_` 任一 null → return；`!IsValidSlotId` → return；创建 `OperatorConfigCache` → `SetOperatorConfigHisysevent` → `RegisterForIccChange()`；创建 `SimStateTracker` → `SetOperatorConfigHisysevent` → `RegisterForIccLoaded/RegisterOpkeyLoaded/RegisterOperatorCacheDel/RegisterOperatorConfigUpdate`。

`OperatorConfigCache::LoadOperatorConfig(slotId, poc, state)`（operator_config_cache.cpp:199）：`UpdateIccidCache(state)`；`LoadOperatorConfigFile(slotId, poc) == SUCCESS` → `AnnounceOperatorConfigChanged(slotId, state)` + 返回 `SUCCESS`；否则返回 `CORE_ERR_OPERATOR_CONF_NOT_EXIT`。

`OperatorConfigCache::AnnounceOperatorConfigChanged(slotId, state)`（423）：
1. `GetSimState`（slotId 不匹配 → 内部返回 ARGUMENT_MISMATCH，但本函数忽略）；`isOpkeyDbError = CoreManagerInner::GetInstance().IsDataShareError()`；`opkey = GetOpKey(slotId)`；
2. `retryBatchInsertApnTimes_ = 0`；`notifyInitApnConfigs(slotId)`；`SendSimMatchedOperatorInfo(slotId, state)`；
3. `IsNeedSendOperatorConfigChange(opkey, isOpkeyDbError, simState)` 为真 → 发布 `COMMON_EVENT_OPERATOR_CONFIG_CHANGED`（`slotId`+`state`+`data=OPERATOR_CONFIG_CHANGED`）+ `SendTelEvent(simFileManager, RADIO_OPERATOR_CONFIG_CHANGED)` + `SetMatchSimStateTracker(SEND_OPC_SUCC/FAIL)` + cloud IMS NV 分支（`ReportMatchSimChr`/`RemoveMatchSimTimeoutTimer`）；`state != STATE_PARA_CLEAR` → `isOperatorConfigChangeDone_=true`；返回 `publishResult`；
4. 否则（不满足发布条件）→ **返回 `true`**（不发布）。

`OperatorConfigCache::notifyInitApnConfigs(slotId)`（390）：`PdpProfileRdbHelper::GetInstance()` null → return；创建 `EventRunner(FFRT)` + `batchInsertApnRetryHandler_` + 重试 lambda（`TelLifecycle::Lease Callback` + `helper->notifyInitApnConfigs(slotId)`；`!notifyRet && strongThis` 且 `retryBatchInsertApnTimes_ < 5` → `RetryBatchInsertApnPostTask()` + `retryBatchInsertApnTimes_++`）；`!helper->notifyInitApnConfigs(slotId)` → `RetryBatchInsertApnPostTask()`（首次同步失败即启动重试）。

`RetryBatchInsertApnPostTask`（382）：`Lifecycle()->GetState()!=Running || batchInsertApnRetryHandler_==nullptr` → return；`PostTask(batchInsertApnRetryTask_, TASK_ID, 10*1000ms)`。

`PdpProfileRdbHelper::notifyInitApnConfigs(slotId)`（pdp_profile_rdb_helper.cpp:42）：`slotId < 0 || slotId > SIM_SLOTS(3)` → false；`CreatePdpProfileDataHelper()` null → false；`BatchInsert(PDP_PROFILE_RDB_INIT_URI, {slotId})` → `result >= 0`。

`SimRdbHelper::Insert(dataShareHelper, values)`（sim_rdb_helper.cpp:97）：`dataShareHelper == nullptr` → `INVALID_VALUE`；否则 `Uri(SIM_RDB_SELECTION)` + `Insert(simUri, values)`。

## 二、纯逻辑片 Oracle（字节级，供 T3 固化 Golden）

| 域 | 输入 | 期望 |
| --- | --- | --- |
| SaveImsSwitch 失败（controller.cpp:1959-1963） | GetTargetIccId!=SUCCESS 或 simDbHelper_ null | `imsSwitchValue=-1` + 返回 `TELEPHONY_ERROR(-1)` |
| SaveImsSwitch 成功（1964-1967） | 正常 | 写 `IMS_SWITCH` 单列，返回 `UpdateDataByIccId` 值 |
| QueryImsSwitch 失败（1973-1977） | 同上失败 | `imsSwitchValue=-1` + `TELEPHONY_ERROR` |
| QueryImsSwitch 成功（1978-1982） | 正常 | `simRdbInfo.imsSwitch=-1` 初始化；忽略 `QueryDataByIccId` 返回；`imsSwitchValue=simRdbInfo.imsSwitch`；返回 `SUCCESS` |
| `IMS_SWITCH_VALUE_UNKNOWN`（controller.cpp:42） | — | `-1` |
| `IMS_SWITCH_STATUS_UNKNOWN`（multi_sim_controller.h:195） | — | `-1` |
| `UpdateImsCapFromChip` null cache（account_manager.cpp:136） | `operatorConfigCache_` null | 静默 return（void） |
| `Init` 早退（account_manager.cpp:45/49） | 三依赖任一 null / `!IsValidSlotId` | return（不建 cache/tracker） |
| `LoadOperatorConfig`（operator_config_cache.cpp:202-206） | LoadFile SUCCESS / 失败 | `SUCCESS`+Announce / `CORE_ERR_OPERATOR_CONF_NOT_EXIT` |
| `AnnounceOperatorConfigChanged` 不满足发布（468） | `IsNeedSendOperatorConfigChange` false | 返回 `true`（不发布） |
| `STATE_PARA_*`（operator_config_cache.h:48-50） | — | `LOADED=1` / `CLEAR=2` / `UPDATE=3` |
| `INITIAL_OPKEY`（telephony_types.h:69） | — | `"-1"` |
| `BATCH_INSERT_APN_RETRY_TIMES/DEALY`（operator_config_cache.cpp:33-34） | — | `5` / `10000ms` |
| `TASK_ID`（operator_config_cache.cpp:35） | — | `"batch_insert_apn_retry"` |
| PdpProfileRdbHelper 槽位界（pdp_profile_rdb_helper.cpp:44） | `slotId<0 || slotId>SIM_SLOTS(3)` | `false`（有效 0..3） |
| PdpProfileRdbHelper BatchInsert（:58-61） | result | `result >= 0` |
| `PDP_PROFILE_RDB_INIT_URI`（pdp_profile_rdb_helper.cpp:20-21） | — | `datashare:///com.ohos.pdpprofileability/net/pdp_profile/init` |
| `SimRdbHelper::Insert` null（sim_rdb_helper.cpp:100-103） | `dataShareHelper` null | `INVALID_VALUE` |
| `SIM_RDB_SELECTION`（sim_rdb_info.h:26） | — | `datashare:///com.ohos.simability/sim/sim_info` |
| `GetSimState` 槽位不匹配（operator_config_cache.cpp:536-545） | `slotId != slotId_` / `simStateManager_` null | `ARGUMENT_MISMATCH` / `LOCAL_PTR_NULL` |

## 三、既有测试覆盖

- **Target（AF2ImsPreference，`sim_module_integration_test.cpp`）**：`LiveDualSimSavesAndQueriesProviderPreference`(:5705)、`LegacyProviderContract`(:5774)、`MissingBindingDoesNotAddressEmptyIccid`(:5837)、`FieldIsolationAndStopDuringOriginalWrite`(:5874)、`ReplacementDuringQueryKeepsOriginalIccidAndOpenCall`(:5930)、`ConfirmedWriteAfterReplacementKeepsRawReturnWithoutAdvancingVersions`(:6038)、`UnknownKeepsTheExactOriginalWriteUntilEvidenceAfterStop`(:586)。生产路径 `SimModule::SaveImsSwitch`(sim_module_factory.cpp:478)→`SimLegacyFacade::SaveImsSwitch`→`SimTopologyService::SaveImsPreference`→`UpdateMetadata`。
  - **本轮实际执行**：`AF2ImsPreference.LegacyProviderContract` 已 run 并 **PASS**（`target-sim_test_target_host: PASS`，报告 `.host-out/results/sim-6le8wqv2/result.json`）；`list --backend target --filter "AF2ImsPreference"` 确认该例已注册。
- **Legacy（RealSimPrimary，本轮 NOT_RUN）**：`RealSimPrimary.ImsPreferencePreservesProviderReturnAndReadSource`（对应 Both `SIM024-LEGACY-IMS-PREFERENCE-BOUND`）。
- **config/APN 侧**：无 Host/单元测试；无 Target 实现。

## 四、本卡新增 DECISION_REQUIRED 待裁决清单（T3 前置确认输入）

每条含「两侧来源 + SHA + 复现条件」。

- **DR-1（QueryImsSwitch 恒成功，忽略查询返回）**：`QueryImsSwitch` 忽略 `QueryDataByIccId` 返回，恒返回 `SUCCESS`（即使 Provider 查询失败，输出仍为初始 `-1`）。两侧：multi_sim_controller.cpp:1978-1982 vs behavior_contracts「查询代码不传出 QueryDataByIccId 返回」。SHA：工作 HEAD `e171313a945cc386a5dba141de51bbd620348d47`。复现：`simDbHelper_` 查询失败（helper 返回非 SUCCESS），观察 QueryImsSwitch 仍返回 SUCCESS。裁决：Target 是否保留「恒成功」语义。

- **DR-2（两个 UNKNOWN 常量同名同值）**：`IMS_SWITCH_VALUE_UNKNOWN`（Save 失败路径，controller.cpp:42）与 `IMS_SWITCH_STATUS_UNKNOWN`（Query 初始化，multi_sim_controller.h:195）均为 `-1`，语义不同（「写值未知」vs「读状态未知」）。裁决：Target 是否保留两个命名常量还是合并。

- **DR-3（AnnounceOperatorConfigChanged 不发布却返回 true）**：`IsNeedSendOperatorConfigChange` 为 false 时返回 `true`（语义上「未发布但成功」）。两侧：operator_config_cache.cpp:434/468。SHA：工作 HEAD。复现：opkey==INITIAL_OPKEY 且无 DataShare 错误且 simState 正常。裁决：是否保留「不发布返回 true」。

- **DR-4（PdpProfileRdbHelper 槽位上界 SIM_SLOTS=3）**：`slotId > 3` 判非法（有效 0..3，含 4 槽）；`BatchInsert` 返回 `result >= 0` 视为成功。两侧：pdp_profile_rdb_helper.cpp:26/44/61。SHA：工作 HEAD。复现：`slotId=4` 调 notifyInitApnConfigs。裁决：槽位界是否保留（acceptance「当前用户」）。

- **DR-5（APN 重试责任与生命周期）**：`notifyInitApnConfigs` 首次同步 + 失败经 FFRT runner 延迟 10s 重试、最多 5 次；`RetryBatchInsertApnPostTask` 有 `Lifecycle Running` 守卫；`Shutdown` 移除任务。两侧：operator_config_cache.cpp:382-421/552-556 vs behavior_contracts「数据连接与 APN 提供方留外部」。SHA：工作 HEAD。复现：PdpProfileRdbHelper BatchInsert 连续失败。裁决：重试责任/次数/延迟/生命周期是否保留（acceptance「Provider 断连/重连到真实重试责任」）。

- **DR-6（SimAccountManager::Init 校验与创建次序）**：先三依赖 null 早退，再 `!IsValidSlotId` 早退，再创建 `OperatorConfigCache`（`RegisterForIccChange`）与 `SimStateTracker`（4 注册）；`operatorConfigCache_`/`simStateTracker_` 创建失败各自早退（部分效果：cache 已建但 tracker 失败）。两侧：sim_account_manager.cpp:42-72。SHA：工作 HEAD。复现：构造部分依赖 null/非法 slotId。裁决：部分初始化次序是否逐字节保留（behavior_contracts「不因 AccountManager 名称归到 T 账户领域」）。

- **DR-7（SimRdbHelper::Insert 返回 INVALID_VALUE 而非 TELEPHONY 错误码）**：`Insert`/`Update`/`Delete` 在 `dataShareHelper == nullptr` 时返回 `INVALID_VALUE`（非 `TELEPHONY_ERR_LOCAL_PTR_NULL`）；成功返回 `dataShareHelper->Insert(...)`（Provider 原生返回）。两侧：sim_rdb_helper.cpp:97-140。SHA：工作 HEAD。复现：传 null helper。裁决：URI/BatchInsert 语义是否保留（behavior_contracts「既有 URI/BatchInsert 语义保留」）。

- **DR-8（LoadOperatorConfig 成功才 Announce，失败静默返回 CONF_NOT_EXIT）**：`LoadOperatorConfig` 成功 → `AnnounceOperatorConfigChanged`（含 APN 通知 + 匹配上报 + CES 发布）；失败 → 直接 `CORE_ERR_OPERATOR_CONF_NOT_EXIT`（不 Announce）。两侧：operator_config_cache.cpp:199-207。SHA：工作 HEAD。复现：配置文件不存在。裁决：是否保留「失败不 Announce」。

- **DR-9（UpdateImsCapFromChip 芯片能力归属）**：`SimAccountManager::UpdateImsCapFromChip` null cache 静默返回（void，无错误码）；cache 版本置 `isUpdateImsCapFromChipDone_` + 重载配置 + 条件 CHR 上报。两侧：sim_account_manager.cpp:134-141 vs operator_config_cache.cpp:505-520。SHA：工作 HEAD。复现：cache null / 正常。裁决：芯片能力独立归 Card 的边界是否保留（behavior_contracts「芯片能力独立归 Card」）。

## 五、验证结果与命令

| 项 | 结果 | 证据/命令 |
| --- | --- | --- |
| 仓库身份 | `main` @ `e171313a945cc386a5dba141de51bbd620348d47`，工作区含他人未提交改动 | `git rev-parse HEAD` / `git status --porcelain` |
| IMS 测试注册/执行 | `AF2ImsPreference.LegacyProviderContract` 已注册且 run **PASS** | `list --backend target --filter "AF2ImsPreference"`；`run --backend target --filter "AF2ImsPreference.LegacyProviderContract"` → `.host-out/results/sim-6le8wqv2/result.json` |
| 其余 AF2ImsPreference / Legacy ImsPreference | NOT_RUN（本轮仅跑 1 例） | Test_Flow_Traceability.md:520-586 |
| config/APN Host 场景 | 无（`card/carrier/config/` 不存在） | `find card/ -maxdepth 3` |
| 产品门禁（原配置/APN/芯片能力） | NOT_RUN（无产品树/真机） | — |
| ASan/TSan/静态检查 | NOT_RUN（本卡无 C++ 改动） | — |
| 本卡代码 Diff | 无（未写生产/测试代码、未触共享文件） | — |

`TEST=telephony_core_service/services/multisim/test`。本轮未执行 `admission`/`target_full`/`guard`/`integrity`（属 T3 验证门禁，本卡无 C++ 变更）。
