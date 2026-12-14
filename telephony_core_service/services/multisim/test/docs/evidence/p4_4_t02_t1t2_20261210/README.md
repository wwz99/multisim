# P4.4-T02 T1/T2 只读取证与行为刻画（IMS 芯片能力观察）

- 实际输入 SHA：`e171313a945cc386a5dba141de51bbd620348d47`（`main`，工作区含他人未提交改动）
- 阶段：T1 定向只读取证 + T2 行为刻画（Oracle 钉死）；T3 实现等硬前置/契约/Target 齐备；T4 未交审查
- Owner：Card；SIM-041/SIM-044/SIM-045；writer_units `WU-05`（`LEGACY_ACTIVE`）
- 后端：本次只读；IMS Switch 侧有既有 Target 实现与测试；芯片能力观察侧无 Target 实现
- 平台/环境：Linux x86_64 / glibc / WSL，无产品树、无真机

## 零、范围与任务关联（SOURCE_CONFIRMED）

**本卡 `legacy_source` 与 P4.4-T01 完全相同（同一 9 个函数）**。

- P4.4-T01（配置加载、APN 重试与重连）：`acceptance_assertions = 当前用户、缓存缺失、Provider 断连/重连到真实重试责任`。
- 本卡 P4.4-T02（IMS 芯片能力观察）：`acceptance_assertions = 区分芯片能力、用户偏好和账户写权，验证重启与重复触发`。

共用表征见 [P4.4-T01 证据](../p4_4_t01_t1t2_20261210/README.md)；本卡在其上补齐**芯片能力观察 + 重启/重复触发**字节级刻画。两卡 DECISION_REQUIRED 存在重叠，本卡以该视角重列并标注重叠关系。

## 一、三权分离（芯片能力 / 用户偏好 / 账户写权，SOURCE_CONFIRMED）

| 维度 | 入口 | 返回 | 归属 | 目标写点 |
| --- | --- | --- | --- | --- |
| 芯片能力 | `SimManager::UpdateImsCapFromChip`（sim_manager.cpp:1527）→ `SimAccountManager::UpdateImsCapFromChip`（sim_account_manager.cpp:134）→ `OperatorConfigCache::UpdateImsCapFromChip`（operator_config_cache.cpp:505） | **void，静默**（SimManager 非法 slotId/simFileManager null → 直接 return） | Card（配置域） | `isUpdateImsCapFromChipDone_` 标志 + 重载配置 |
| 用户偏好（写） | `SimManager::SaveImsSwitch`（sim_manager.cpp:1408）→ `MultiSimController::SaveImsSwitch`（multi_sim_controller.cpp:1956） | **int**（非法 slotId/multiSimController null → `ARGUMENT_INVALID`；失败 → `TELEPHONY_ERROR`；成功 → `UpdateDataByIccId` 返回） | Card（RDB IMS_SWITCH 单列） | `SimData::IMS_SWITCH` |
| 用户偏好（读） | `SimManager::QueryImsSwitch`（sim_manager.cpp:1418）→ `MultiSimController::QueryImsSwitch`（multi_sim_controller.cpp:1970） | **int**（同上 `ARGUMENT_INVALID`/`TELEPHONY_ERROR`/`SUCCESS`） | Card | 读 `SimRdbInfo.imsSwitch` |
| 账户写权 | （非本卡 9 函数） | — | **Account 域（T 账户）**，非 Card | behavior_contracts「不因 AccountManager 名称归到 T 账户领域」 |

`ImsCapFromChip`（operator_config_types.h:171）四字段：`volteCap`/`vowifiCap`/`vonrCap`/`vtCap`（`int32_t`）。

## 二、芯片能力观察路径与重启/重复触发（SOURCE_CONFIRMED）

`OperatorConfigCache::UpdateImsCapFromChip(slotId, imsCapFromChip)`（operator_config_cache.cpp:505）：
1. **无条件** `isUpdateImsCapFromChipDone_ = true`（即使后续 LoadOperatorConfigFile 失败）；
2. `LoadOperatorConfigFile(slotId, opc)`（`opc` 本地，结果 `ret` 仅用于日志）；
3. `isSetPrimarySlotIdInProgress = CoreManagerInner::GetInstance().IsSetPrimarySlotIdInProgress()`；
4. **条件上报**：`isOperatorConfigChangeDone_ && !isSetPrimarySlotIdInProgress && operatorConfigHisysevent && simStateManager_` → `SetMatchSimStateTracker(IMS_CLOUD_SUCC)` + `ReportMatchSimChr` + `RemoveMatchSimTimeoutTimer`；
5. 日志打印 `imsCapFromChip` 四字段 + `ret`。

重启/换卡重置（`ProcessEvent`，operator_config_cache.cpp:306-330）：`RADIO_SIM_STATE_CHANGE` 且 `simState ∈ {NOT_PRESENT, LOCKED, UNKNOWN}` → 锁内清 `modemSimMatchedOpNameCache_=""`、`iccidCache_=""`、`isUpdateImsCapFromChipDone_=false`、`isOperatorConfigChangeDone_=false`；锁外 `LoadOperatorConfig(slotId, opc, STATE_PARA_CLEAR)`。

其它重复触发/防重入标志：
- `isOperatorConfigChangeDone_`：`AnnounceOperatorConfigChanged` 仅当 `state != STATE_PARA_CLEAR` 置 true（operator_config_cache.cpp:463-465）；换卡/清除时置 false。
- `isLoadingConfig_`：`LoadOperatorConfigFile` 成功/失败均置 false，加载中置 true（防重入）；`IsNeedOperatorLoad` 用其短路（:486）。
- `iccidCache_`：`UpdateIccidCache`（:522）仅当 `iccidCache_==""` 且 `state ∈ {LOADED, UPDATE}` 时写入；换卡清除。
- `isProactiveCommandSucc`/`remainTryCount_`（APN 重试）见 P4.4-T01 证据。

## 三、芯片能力侧字节级 Oracle（供 T3 固化 Golden）

| 域 | 输入 | 期望 |
| --- | --- | --- |
| `UpdateImsCapFromChip` 入口（sim_manager.cpp:1527-1535） | `!IsValidSlotId` 或 `simFileManager_[slotId]==null` | 静默 return（void） |
| `SimAccountManager::UpdateImsCapFromChip` null cache（account_manager.cpp:136） | `operatorConfigCache_` null | 静默 return（void） |
| cache `UpdateImsCapFromChip` 置位（operator_config_cache.cpp:507） | 任意 | `isUpdateImsCapFromChipDone_=true`（**无条件**） |
| 条件 CHR 上报（:512-517） | `isOperatorConfigChangeDone_ && !isSetPrimarySlotIdInProgress && hisysevent && simStateManager` | `SetMatchSimStateTracker(IMS_CLOUD_SUCC)` + `ReportMatchSimChr` + `RemoveMatchSimTimeoutTimer` |
| 换卡重置（:317-325） | `SIM_STATE ∈ {NOT_PRESENT, LOCKED, UNKNOWN}` | 清 4 标志 + `LoadOperatorConfig(STATE_PARA_CLEAR)` |
| `isOperatorConfigChangeDone_` 置位（:463-465） | `state != STATE_PARA_CLEAR` | `true` |
| `UpdateIccidCache`（:522-534） | `iccidCache_==""` 且 state∈{LOADED,UPDATE} | 写入 `GetSimIccId()`；否则不改 |
| `IsNeedOperatorLoad` 防重入（:486-487） | `isLoadingConfig_` true | 返回 false |
| `ImsCapFromChip` 字段（operator_config_types.h:172-175） | — | `volteCap`/`vowifiCap`/`vonrCap`/`vtCap`（int32_t） |

## 四、本卡新增 DECISION_REQUIRED 待裁决清单（芯片能力/重启/重复触发视角）

每条含「两侧来源 + SHA + 复现条件」；与 P4.4-T01 重叠项已标注。

- **DR-1（三权分离边界）**：芯片能力（`UpdateImsCapFromChip`，void 静默，配置域 `isUpdateImsCapFromChipDone_`）vs 用户偏好（`SaveImsSwitch`/`QueryImsSwitch`，int 错误码，RDB `IMS_SWITCH` 列）vs 账户写权（Account 域，非 Card）。两侧：sim_manager.cpp:1408/1418/1527 vs behavior_contracts「芯片能力独立归 Card」「不因 AccountManager 名称归到 T 账户领域」。SHA：工作 HEAD `e171313a945cc386a5dba141de51bbd620348d47`。复现：分别调三入口观察返回/归属/写点。裁决：三权分离边界是否保留（acceptance「区分芯片能力、用户偏好和账户写权」）。

- **DR-2（UpdateImsCapFromChip 无条件置 done 标志）**：`isUpdateImsCapFromChipDone_=true` 先于 `LoadOperatorConfigFile`，即使加载失败也置 true。两侧：operator_config_cache.cpp:507-509。SHA：工作 HEAD。复现：配置文件缺失时调 UpdateImsCapFromChip。裁决：重复触发是否以「已观察」还是「加载成功」为准。

- **DR-3（重启/换卡重置条件）**：`ProcessEvent` 仅当 `SIM_STATE ∈ {NOT_PRESENT, LOCKED, UNKNOWN}` 才清 `isUpdateImsCapFromChipDone_`/`isOperatorConfigChangeDone_`/`iccidCache_`/`modemSimMatchedOpNameCache_`。两侧：operator_config_cache.cpp:317-328。SHA：工作 HEAD。复现：卡态切换序列。裁决：重置条件是否逐字节保留（acceptance「验证重启与重复触发」）。

- **DR-4（条件 CHR 上报）**：芯片能力上报依赖 `isOperatorConfigChangeDone_ && !isSetPrimarySlotIdInProgress`（即配置变更完成且非换主卡进行中），缺一不报。两侧：operator_config_cache.cpp:510-517。SHA：工作 HEAD。复现：在换主卡进行中触发 UpdateImsCapFromChip。裁决：条件上报语义是否保留。

- **DR-5（isLoadingConfig_ 防重入）**：`LoadOperatorConfigFile` 用 `isLoadingConfig_` 防重入，`IsNeedOperatorLoad` 据此短路。两侧：operator_config_cache.cpp:486 + LoadOperatorConfigFile（180-196）。SHA：工作 HEAD。复现：并发/重入 LoadOperatorConfig。裁决：防重入语义是否保留。

- **DR-6（iccidCache_ 只在空时更新）**：`UpdateIccidCache` 仅当 `iccidCache_==""` 且 state∈{LOADED,UPDATE} 写入；换卡清除。两侧：operator_config_cache.cpp:522-534。SHA：工作 HEAD。复现：同卡重复加载/换卡后加载。裁决：ICCID 缓存语义是否保留。

- **DR-7（入口错误码差异）**：`UpdateImsCapFromChip` 入口 void 静默（非法 slotId/simFileManager null）；`SaveImsSwitch`/`QueryImsSwitch` 入口 int 返回 `ARGUMENT_INVALID`（非法 slotId/multiSimController null）。两侧：sim_manager.cpp:1527-1535 vs 1408-1426。SHA：工作 HEAD。复现：`slotId=-1` 分别调。裁决：入口校验错误码差异是否保留。

- **DR-8（重叠 P4.4-T01 DR）**：`QueryImsSwitch` 恒成功忽略 `QueryDataByIccId` 返回（P4.4-T01 DR-1）；`IMS_SWITCH_VALUE_UNKNOWN`/`IMS_SWITCH_STATUS_UNKNOWN` 同名同值 -1（P4.4-T01 DR-2）。裁决：同 P4.4-T01。

## 五、既有测试覆盖

- **Target（AF2ImsPreference，`sim_module_integration_test.cpp`）**：同 P4.4-T01（8 例）。本轮未重跑（P4.4-T01 已实跑 `AF2ImsPreference.LegacyProviderContract` PASS，报告 `.host-out/results/sim-6le8wqv2/result.json`）。
- **Legacy（RealSimPrimary）**：`RealSimPrimary.ImsPreferencePreservesProviderReturnAndReadSource`（Both `SIM024-LEGACY-IMS-PREFERENCE-BOUND`）。
- **芯片能力观察侧（UpdateImsCapFromChip 三权分离/重启/重复触发）**：无 Host/单元测试、无 Target 实现。

## 六、验证结果与命令

| 项 | 结果 | 证据/命令 |
| --- | --- | --- |
| 仓库身份 | `main` @ `e171313a945cc386a5dba141de51bbd620348d47`，工作区含他人未提交改动 | `git rev-parse HEAD` / `git status --porcelain` |
| IMS 测试 | `AF2ImsPreference.LegacyProviderContract` 已注册且 run PASS（见 P4.4-T01） | `.host-out/results/sim-6le8wqv2/result.json` |
| 芯片能力观察 Host 场景 | 无（`card/carrier/config/` 不存在） | `find card/ -maxdepth 3` |
| 产品门禁（原配置/APN/芯片能力） | NOT_RUN（无产品树/真机） | — |
| ASan/TSan/静态检查 | NOT_RUN（本卡无 C++ 改动） | — |
| 本卡代码 Diff | 无（未写生产/测试代码、未触共享文件） | — |

`TEST=telephony_core_service/services/multisim/test`。本轮未执行 `admission`/`target_full`/`guard`/`integrity`（属 T3 验证门禁，本卡无 C++ 变更）。
