# P4.5-T01 T1/T2 只读取证与行为刻画（规则解析与 OpKey 匹配）

- 实际输入 SHA：`e171313a945cc386a5dba141de51bbd620348d47`（`main`，工作区含他人未提交改动）
- 阶段：T1 定向只读取证 + T2 行为刻画（Oracle 钉死）；T3 实现等硬前置/契约/Target 齐备；T4 未交审查
- Owner：Card；SIM-019/SIM-042/SIM-056；writer_units `WU-01`/`WU-05`/`WU-06`（跨三写单元，`LEGACY_ACTIVE`）
- 后端：本次只读；Target `card/carrier/matching/` 无实现；CPHS/SPN 纯解码已有 P2.4-T01 目标实现
- 平台/环境：Linux x86_64 / glibc / WSL，无产品树、无真机

## 零、范围与结论速览

- **T1 完成**：13 个 legacy_source 函数按「CPHS/SPN 纯解码（与 P2.4-T01 重叠）」与「EONS/规则解析/OpKey 匹配/装配」两组刻画；调用链、校验次序、返回与 out、规则优先级、匹配语义 SOURCE_CONFIRMED。
- **T2 完成（本卡范围）**：纯逻辑片字节级 Oracle 已钉死；CPHS 首 FF 终止已由 `SimRecordsCodec.CphsNameTerminatesAtFirstPaddingByte`（Target，P2.4-T01）回归；OpKey 匹配无 Target、无 Host 场景。
- **T3 阻塞**：硬前置 P2.4-T02、P2.6-T04 未实现；Target `card/carrier/matching/` 无实现。
- 本卡未写生产代码、未写测试源、未触碰共享文件，无 in-scope 代码 Diff。

## 一、分组与调用链（SOURCE_CONFIRMED，只读）

### 组 A：CPHS/SPN 纯解码（与 P2.4-T01 重叠，本卡复用不迁移）

| 函数 | 行 | 行为 |
| --- | --- | --- |
| `SimFile::ProcessGetSpnCphsDone` | sim_file.cpp:1591 | null event/msgData → return true；`Cphs7bitConvertToString(msgData->resultData)` → `spnCphs_`；恒 return true |
| `SimFile::ProcessGetSpnShortCphsDone` | sim_file.cpp:1610 | 同上 → `spnShortCphs_`；恒 return true |
| `SIMUtils::Cphs7bitConvertToString` | sim_utils.cpp:234 | 空 → `""`；逐 hex 对 `(low<<4)|high`；`0xFF` → **break（首 FF 终止）**；`gsmVal >= tableSize` → continue；`Cphs7bitDecodeChar(gsmVal, escTag)` |
| `SimFileParse::ParseSpn` | sim_file_parse.cpp:30 | bytes null → `""`；`OBTAIN_SPN_GENERAL` → `DiallingNumberStringFieldConvertToString`；`OBTAIN_OPERATOR_NAMESTRING`/`SHORTFORM` → `Cphs7bitConvertToString`；其它 → `""` |

这四个函数已由 P2.4-T01 迁移（`card/records/codec/cphs_codec.cpp` 的 `DecodeCphsName`/`ParseSpn`/`Gsm7bitDecode`/`NumberDecode`）；既有回归 `SimRecordsCodec.CphsNameTerminatesAtFirstPaddingByte`（cases/internal/primary_initialization_test.cpp:221）与 `p2_4_t01_test.cpp` 已钉死首 FF 终止。本卡不重复迁移。

### 组 B：EONS / 装配 / 规则解析 / OpKey 匹配（本卡核心）

`SimManager::GetSimEons(slotId, plmn, lac, longNameRequired)`（sim_manager.cpp:915）：`Lease Read`；`!IsValidSlotId || simFileManager_[slotId]==nullptr` → 空 `u16string`；否则委托 `simFileManager_[slotId]->GetSimEons(...)`。

`SimManager::ObtainSpnCondition(slotId, roaming, operatorNum)`（1166）：`Lease Read`；`!IsValidSlotId || simFileManager_[slotId]==nullptr` → `TELEPHONY_ERROR(-1)`；否则委托 `simFileManager_[slotId]->ObtainSpnCondition(...)`。

`SimFileManager::Init(slotId)`（sim_file_manager.cpp:60）：`Lifecycle!=Running` → return；`slotId_=slotId`；`stateRecord_`/`stateHandler_` 任一 RUNNING → return；`telRilManager_`/`simStateManager_` null → return；`cardType = GetCardType()`，`0`/`UNKNOWN_CARD` → 默认 `SINGLE_MODE_USIM_CARD`；`iccType_=GetIccTypeByCardType(cardType)`；`InitIccFileController`/`InitDiallingNumberHandler`/`InitSimFile`；注册 4 个通知（`RADIO_CARD_TYPE_CHANGE`、`RADIO_SIM_ICCID_LOADED`、`RADIO_VOICE_TECH_CHANGED`、`RADIO_ICC_REFRESH`）。

`SimManager::OnInit(slotCount)`（sim_manager.cpp:70）：`Lease Registration`；`slotCount_=slotCount`；`operatorConfigHisysevent_ = make_shared<OperatorConfigHisysevent>()`；`cardFileDetectManager_ = make_shared<CardFileDetectManager>(multiSimController_)`；`InitMultiSimObject()`（槽位 resize + 每槽建 SMS/电话簿/STK/账户对象）；`InitSingleSimObject()`；return true。

### 组 C：OpKey 规则解析与匹配（本卡标题核心）

`OperatorConfigLoader::LoadOpKeyOnMccMnc(slotId)`（operator_config_loader.cpp:67）：
1. `CoreManagerInner::GetInstance().GetSimState(slotId, simState)`；
2. `simFileManager_.lock()==nullptr || !(simState ∈ {READY, LOADED})` → 返回 `DEFAULT_OPERATOR_KEY("")`；
3. `CreateOpKeyHelper()` null → tracker `GET_OPKEY_FAIL_CREATE_OPKEY_URI` + 返回 `""`；
4. `mccmncFromSim = GetSimOperatorNumeric()`；`TELEPHONY_EXT_WRAPPER.getRoamingBrokerNumeric_` 若设置则改写（roaming broker）；
5. `predicates.EqualTo(MCCMNC, mccmncFromSim)`；`helper->Query(OPKEY_INFO_URI, ...)`；
6. `resultSet != null` → `GetOpKey(resultSet, slotId)` + `Release`；否则 `Release` + 返回 `""`。

`GetOpKey`（141，私有辅助，非 legacy_source 但为规则核心）：
- 取 `iccidFromSim_/imsiFromSim_/spnFromSim_/gid1FromSim_/gid2FromSim_/mccmncFromSim_`（roaming broker 可改写 MCCMNC/IMSI）；
- `count <= 0`（无规则）→ opkey=mccmnc、opname="COMMON"、ext=""，`SetMatchResultToSimFileManager` + `InsertOpkeyToSimDb` + tracker `GET_OPKEY_SUCC_NORULE`，返回 mccmnc；
- 有规则 → 遍历每行 `MatchOperatorRule`，**无 break（最后匹配行胜出）**，读 OPKEY/OPNAME/OPKEY_EXT；循环后 `SetMatchResultToSimFileManager` + `InsertOpkeyToSimDb` + tracker `GET_OPKEY_SUCC`。

`MatchOperatorRule(resultSet, row)`（218）：AND 语义，按 **ICCID → IMSI → SPN → GID1 → GID2** 顺序，非空规则字段逐项匹配（任一失败即 false，空字段跳过）：
- ICCID：`IccidRegexMatch`（std::regex_match 全匹配，空输入→false）；
- IMSI：`ImsiRegexMatch`（同）；
- SPN：`SpnRegexMatch`（**"null" 特例**：`spnRegex=="null" && spnFromSim.empty()` → true；空 spnFromSim→false；否则 regex_match）；
- GID1/GID2：`PrefixMatch`（空输入→false；`compare(0, prefix.size(), prefix)==0` 前缀匹配）。

`OperatorConfigLoader::InsertOpkeyToSimDb(opKeyValue, mccVal, mncVal, imsiVal)`（102）：
1. `opKeyValue.empty() || iccidFromSim_.empty()` → `TELEPHONY_ERR_ARGUMENT_NULL`；
2. `CreateSimHelper()` null → `TELEPHONY_ERR_LOCAL_PTR_NULL`；
3. put `OPKEY/MCC/MNC/IMSI`，predicates `ICC_ID == iccidFromSim_`，`Query(SIM_INFO_URI)`；
4. `rowCount > 0` → `Update`；否则 `result` 保持 0（**不 Insert**）；`Release`；返回 result。

### 组 D：探测事实与存取

`SimStateTracker::ProcessSimRecordLoad(event)`（sim_state_tracker.cpp:53）：`slotId != slotId_` → return；tracker `SIM_RECORDS_LOADED`；系统参数 `IS_BLOCK_LOAD_OPERATORCONFIG<slotId> == "true"` → tracker blocked + return；`operatorConfigLoader_` null → return；`SetMatchSimReason(SIM_RECORDS_LOADED)`；`IsNeedUpdateCarrierConfig()` → `LoadOperatorConfig(STATE_PARA_UPDATE)` + Reset；否则 `LoadOperatorConfig(STATE_PARA_LOADED)`。

`CardFileDetectManager::SaveCardFileDetectData(data)`（card_file_detect_manager.cpp:127）：`data.iccId.empty()` → `TELEPHONY_ERR_ARGUMENT_INVALID`；`IsIccIdExists` → Update 否则 Insert；`ret==SUCCESS` → `multiSimController_->GetAllListFromDataBase()`（刷新账户缓存）；返回 ret。

`CardFileDetectManager::GetAllSimCardInfo(results)`（148）：`simRdbHelper_->QueryAllData`；`ret != SUCCESS` → 返回 ret；逐条映射 `SimRdbInfo → SimCardInfo`（`iccId/efust/imsi/gid1/gid2/spn/ehplmn/plmnLength=mncLen/phyCard/simlabel{simType=isEsim?ESIM:PSIM, index=simLabelIndex}`）；返回 SUCCESS。

## 二、纯逻辑片 Oracle（字节级，供 T3 固化 Golden）

| 域 | 输入 | 期望 |
| --- | --- | --- |
| CPHS 首 FF 终止（sim_utils.cpp:250） | 遇 `0xFF` | break 停止 |
| CPHS 越界表项（:253） | `gsmVal >= tableSize` | continue 跳过 |
| `ParseSpn` 分支（sim_file_parse.cpp:42-53） | GENERAL / NAMESTRING·SHORTFORM / 其它 | DiallingNumberStringField / Cphs7bit / `""` |
| `GetSimEons` 失败（sim_manager.cpp:918-920） | 非法 slotId / simFileManager null | 空 `u16string` |
| `ObtainSpnCondition` 失败（:1169-1171） | 非法 slotId / simFileManager null | `TELEPHONY_ERROR(-1)` |
| `SimFileManager::Init` 默认卡型（sim_file_manager.cpp:85-86） | `cardType==0` 或 `UNKNOWN_CARD` | 默认 `SINGLE_MODE_USIM_CARD` |
| `LoadOpKeyOnMccMnc` 卡态门（loader.cpp:72-75） | 非 READY/LOADED 或缺 FileManager | `DEFAULT_OPERATOR_KEY("")` |
| `DEFAULT_OPERATOR_KEY`（telephony_types.h:68） | — | `""` |
| `OPKEY_INFO_URI`（operator_config_loader.h:45） | — | `datashare:///com.ohos.opkeyability/opkey/opkey_info` |
| `SIM_INFO_URI`（operator_config_loader.h:46） | — | `datashare:///com.ohos.simability/sim/sim_info` |
| `MCC_LEN`/`MCCMNC_SHORT_LEN`/`MCCMNC_LONG_LEN`（loader.h:84-86） | — | `3` / `5` / `6` |
| 匹配规则顺序（loader.cpp:228-265） | 非空字段 | ICCID → IMSI → SPN → GID1 → GID2（AND，空字段跳过） |
| `SpnRegexMatch` "null" 特例（operator_matching_rule.cpp:38-41） | `spnRegex=="null"` 且 `spnFromSim.empty()` | true |
| `PrefixMatch`（:49-55） | 空输入 / 前缀不匹配 | false / false |
| `InsertOpkeyToSimDb` 无记录（loader.cpp:132-135） | `rowCount==0` | `result=0`，**不 Insert** |
| `ProcessSimRecordLoad` 阻断（sim_state_tracker.cpp:65-68） | 系统参数 `IS_BLOCK_LOAD_OPERATORCONFIG=="true"` | blocked 返回 |
| `SaveCardFileDetectData` 空 iccId（card_file_detect_manager.cpp:129-132） | `data.iccId.empty()` | `TELEPHONY_ERR_ARGUMENT_INVALID` |
| `GetAllSimCardInfo` 映射（:156-170） | `SimRdbInfo` | `plmnLength=mncLen`、`simType=isEsim?ESIM:PSIM`、`index=simLabelIndex` |

## 三、本卡新增 DECISION_REQUIRED 待裁决清单（T3 前置确认输入）

每条含「两侧来源 + SHA + 复现条件」。

- **DR-1（InsertOpkeyToSimDb 只 Update 不 Insert）**：`rowCount==0` 时 `result` 保持 0 且不执行 Insert（仅当已有 ICCID 记录才 Update），函数名与行为不符。两侧：operator_config_loader.cpp:132-138。SHA：工作 HEAD `e171313a945cc386a5dba141de51bbd620348d47`。复现：无对应 ICCID 记录时调用。裁决：Target 是否保留「只改不插」语义。

- **DR-2（规则匹配最后匹配行胜出）**：`GetOpKey` 遍历所有行且**无 break**，最后一个匹配行的 OPKEY/OPNAME/OPKEY_EXT 胜出（非首匹配）。两侧：operator_config_loader.cpp:172-181。SHA：工作 HEAD。复现：多条规则命中同一 MCCMNC。裁决：规则优先级是否「last-wins」（acceptance「规则优先级」）。

- **DR-3（匹配规则 AND 语义 + 空字段跳过）**：`MatchOperatorRule` 非空字段全部必须匹配（AND），空字段跳过；任一步失败即返回 false。两侧：operator_config_loader.cpp:218-266。SHA：工作 HEAD。复现：只填 SPN 规则或只填 ICCID 规则。裁决：缺字段/组合语义是否保留（acceptance「缺字段、MCC/MNC/IMSI/SPN 组合和不匹配」）。

- **DR-4（SpnRegexMatch "null" 特例）**：`spnRegex=="null"` 且 `spnFromSim.empty()` → 匹配成功；否则空 `spnFromSim` → false。两侧：operator_matching_rule.cpp:36-47。SHA：工作 HEAD。复现：SPN 规则值为 "null" 且卡无 SPN。裁决：是否保留 "null" 特例。

- **DR-5（roaming broker 改写 MCCMNC/IMSI 时机）**：`LoadOpKeyOnMccMnc` 在查询前经 `getRoamingBrokerNumeric_` 改写 MCCMNC；`GetOpKey` 再经 `getRoamingBrokerNumeric_`+`getRoamingBrokerImsi_` 改写。两侧：operator_config_loader.cpp:87-90/154-157。SHA：工作 HEAD。复现：注册 roaming broker 回调。裁决：改写时机/顺序是否保留（behavior_contracts「匹配读取前可由 roaming broker 改 MCCMNC」）。

- **DR-6（CPHS/SPN 四函数与 P2.4-T01 重叠）**：`ProcessGetSpnCphsDone`/`ProcessGetSpnShortCphsDone`/`Cphs7bitConvertToString`/`ParseSpn` 已由 P2.4-T01 迁移（`cphs_codec.cpp`），本卡 `legacy_source` 重复列出。两侧：P4.5-T01.legacy_source 前三/四锚点 vs P2.4-T01 证据（p2_4_t01_test.cpp、p2_4_t02 README 已声明「CPHS/SPN 属 P2.4-T01」）。SHA：工作 HEAD。裁决：本卡 T3 复用 P2.4-T01 codec 还是重新迁移。

- **DR-7（GetSimEons/ObtainSpnCondition 入口错误码差异）**：`GetSimEons` 失败返回空 `u16string`（无错误码）；`ObtainSpnCondition` 失败返回 `TELEPHONY_ERROR(-1)`。两侧：sim_manager.cpp:918-920 vs 1169-1171。SHA：工作 HEAD。复现：`slotId=-1`。裁决：错误码差异是否逐函数保留。

- **DR-8（SimFileManager::Init 默认卡型）**：`cardType==0` 或 `UNKNOWN_CARD` → 默认 `SINGLE_MODE_USIM_CARD`（即未知卡按 USIM 初始化）。两侧：sim_file_manager.cpp:85-87。SHA：工作 HEAD。复现：未知卡型。裁决：默认卡型语义是否保留。

- **DR-9（SimManager::OnInit 装配 weak_ptr 时点）**：`OnInit` 创建 `CardFileDetectManager(multiSimController_)`（weak_ptr 时点风险 R-05 另测），`InitMultiSimObject`/`InitSingleSimObject` 顺序。两侧：sim_manager.cpp:75-78 vs behavior_contracts「现有装配 weak_ptr 时点风险 R-05 另测，不在本次悄然修复」。SHA：工作 HEAD。裁决：装配时点/顺序是否保留，R-05 是否单列。

- **DR-10（CardFileDetectManager 保存成功后刷新账户）**：`SaveCardFileDetectData` 成功 → `multiSimController_->GetAllListFromDataBase()`（跨 Owner 触发账户缓存重载）。两侧：card_file_detect_manager.cpp:139-144 vs shared_interface「P1.2 只消费观察」。SHA：工作 HEAD。复现：保存探测数据成功。裁决：探测事实写与账户存取边界（behavior_contracts「拆分探测事实与存取」）。

## 四、既有测试覆盖

- **Target CPHS 解码**：`SimRecordsCodec.CphsNameTerminatesAtFirstPaddingByte`（cases/internal/primary_initialization_test.cpp:221）+ `p2_4_t01_test.cpp`（`DecodeCphsName`/`Gsm7bitDecode`/`NumberDecode`/`ParseSpn`），属 P2.4-T01。
- **OpKey 规则解析/匹配**：无 Host/单元测试、无 Target（`card/carrier/matching/` 不存在）。
- **EONS/装配/探测**：无 Host/单元测试。

## 五、验证结果与命令

| 项 | 结果 | 证据/命令 |
| --- | --- | --- |
| 仓库身份 | `main` @ `e171313a945cc386a5dba141de51bbd620348d47`，工作区含他人未提交改动 | `git rev-parse HEAD` / `git status --porcelain` |
| CPHS 既有回归 | `SimRecordsCodec.CphsNameTerminatesAtFirstPaddingByte`（P2.4-T01，Target） | primary_initialization_test.cpp:221 |
| OpKey 匹配 Host 场景 | 无（`card/carrier/matching/` 不存在） | `find card/` |
| 精确 run/回归 | NOT_RUN（OpKey 无 Target；CPHS 属 P2.4-T01 未本卡重跑） | — |
| 产品门禁（真实配置/Provider、用户切换） | NOT_RUN（无产品树/真机） | — |
| ASan/TSan/静态检查 | NOT_RUN（本卡无 C++ 改动） | — |
| 本卡代码 Diff | 无（未写生产/测试代码、未触共享文件） | — |

`TEST=telephony_core_service/services/multisim/test`。本轮未执行 `admission`/`target_full`/`guard`/`integrity`（属 T3 验证门禁，本卡无 C++ 变更）。
