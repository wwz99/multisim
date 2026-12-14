# P4.5-T02 T1/T2 只读取证与行为刻画（卡参数与账户观察）

- 实际输入 SHA：`e171313a945cc386a5dba141de51bbd620348d47`（`main`，工作区含他人未提交改动）
- 阶段：T1 定向只读取证 + T2 行为刻画（Oracle 钉死）；T3 实现等硬前置/契约/Target 齐备；T4 未交审查
- Owner：Card；SIM-019/SIM-042/SIM-056；writer_units `WU-01`/`WU-05`/`WU-06`
- 后端：本次只读；Target `card/carrier/matching/` 无实现；CPHS/SPN 已有 P2.4-T01 目标实现
- 平台/环境：Linux x86_64 / glibc / WSL，无产品树、无真机

## 零、范围与任务关联（SOURCE_CONFIRMED）

**本卡 `legacy_source` 与 P4.5-T01 完全相同（同一 13 个函数）**。

- P4.5-T01（规则解析与 OpKey 匹配）：`acceptance_assertions = 缺字段、规则优先级、MCC/MNC/IMSI/SPN 组合和不匹配`。
- 本卡 P4.5-T02（卡参数与账户观察）：`acceptance_assertions = 观察带来源/代次；仅 Account 接纳落库，验证用户切换与旧观察`。

共用表征见 [P4.5-T01 证据](../p4_5_t01_t1t2_20261210/README.md)；本卡在其上补齐**探测事实与账户存取边界 + 观察来源/代次 + 用户切换/旧观察**字节级刻画。两卡 DECISION_REQUIRED 存在重叠，本卡以该视角重列并标注重叠关系。

## 一、探测事实与账户观察边界（SOURCE_CONFIRMED，只读）

`CardFileDetectManager`（card_file_detect_manager.cpp）：
- 构造（:26）：`multiSimController_`（weak_ptr）+ `simRdbHelper_ = make_shared<SimRdbHelper>()`。**Card 持 RDB 写权，Account 通过 MultiSimController 只消费观察。**
- `BuildDataShareValues`（:49）：`PHY_CARD`/`LSI` 恒写；`phyCard==0||1` → `SIM_LABEL_INDEX=phyCard+1` + `IS_ESIM=0`；否则 insert 时 `SIM_LABEL_INDEX=-1` + `IS_ESIM=1`；`mncLen!=0` → `MNC_LEN`；非空字符串写 `ICC_ID/CARD_ID/EFUST/IMSI/GID1/GID2/SPN/EHPLMN`。
- `IsIccIdExists`（:34）：空 iccId → false；`QueryDataByIccId` 非 SUCCESS → false；返回 `!simInfo.iccId.empty()`。
- `InsertCardFileDetectData`（:98）/`UpdateCardFileDetectData`（:113）：`InsertData`/`UpdateDataByIccId`，`INVALID_VALUE` → `TELEPHONY_ERR_DATABASE_WRITE_FAIL`。
- `SaveCardFileDetectData`（:127）：空 iccId → `TELEPHONY_ERR_ARGUMENT_INVALID`；`IsIccIdExists` → Update 否则 Insert；**`ret==SUCCESS` → `multiSimController_->GetAllListFromDataBase()`**（跨 Owner 触发账户缓存重载）。
- `GetAllSimCardInfo`（:148）：`QueryAllData`；非 SUCCESS → 返回 ret；逐条 `SimRdbInfo → SimCardInfo`（`iccId/efust/imsi/gid1/gid2/spn/ehplmn/plmnLength=mncLen/phyCard/simlabel{simType=isEsim?ESIM:PSIM, index=simLabelIndex}`）；返回 SUCCESS。

关键边界：**Card 写探测事实（RDB），写成功后经 MultiSimController 通知账户重载；Card 不直接写账户 Provider**（shared_interface「P1.2 只消费观察；P4.5 无权直接写账户 Provider」）。Legacy 无观察来源/代次字段（`SimCardInfo` 无 source/generation），`SaveCardFileDetectData` 无代次/版本隔离，用户切换（换 ICCID）后旧观察/新观察不隔离（仅靠 `IsIccIdExists` 判 Update/Insert）。

## 二、账户观察侧字节级 Oracle（供 T3 固化 Golden）

| 域 | 输入 | 期望 |
| --- | --- | --- |
| 保存空 iccId（card_file_detect_manager.cpp:129-132） | `data.iccId.empty()` | `TELEPHONY_ERR_ARGUMENT_INVALID` |
| 存在性判定（:34-46） | `QueryDataByIccId` 非 SUCCESS / 空结果 | false（走 Insert） |
| 保存成功触发账户刷新（:139-144） | `ret==SUCCESS` | `multiSimController_->GetAllListFromDataBase()` |
| phyCard 映射（:61-69） | `0/1` / 其它 | `SIM_LABEL_INDEX=phyCard+1`+`IS_ESIM=0` / insert `-1`+`IS_ESIM=1` |
| mncLen 映射（:71-73） | `!=0` | 写 `MNC_LEN` |
| 非空字符串映射（:75-82） | 非空 | 写 `ICC_ID/CARD_ID/EFUST/IMSI/GID1/GID2/SPN/EHPLMN` |
| 插入/更新失败（:104/118） | `result==INVALID_VALUE` | `TELEPHONY_ERR_DATABASE_WRITE_FAIL` |
| 读全量映射（:156-170） | `SimRdbInfo` | `plmnLength=mncLen`、`simType=isEsim?ESIM:PSIM`、`index=simLabelIndex` |
| 读失败（:151-155） | `QueryAllData` 非 SUCCESS | 返回 ret |

## 三、本卡新增 DECISION_REQUIRED 待裁决清单（观察/账户写权/用户切换视角）

每条含「两侧来源 + SHA + 复现条件」；与 P4.5-T01 重叠项已标注。

- **DR-1（探测事实与账户存取边界）**：Card 写探测事实（RDB）成功后 `multiSimController_->GetAllListFromDataBase()` 触发账户缓存重载，Card 不直接写账户 Provider。两侧：card_file_detect_manager.cpp:139-144 vs shared_interface「P1.2 只消费观察；P4.5 无权直接写账户 Provider」+ behavior_contracts「拆分探测事实与存取」。SHA：工作 HEAD `e171313a945cc386a5dba141de51bbd620348d47`。复现：保存探测数据成功，观察账户缓存重载触发。裁决：边界是否保留（acceptance「仅 Account 接纳落库」）。

- **DR-2（观察带来源/代次缺失）**：`SimCardInfo`/`SimRdbInfo` 无来源/代次字段；`GetAllSimCardInfo` 返回无来源/代次；`SaveCardFileDetectData` 无代次/版本。两侧：card_file_detect_manager.cpp:148-173 + sim_rdb_helper.cpp:430-463 vs acceptance「观察带来源/代次」。SHA：工作 HEAD。复现：多次保存/读取观察来源与代次。裁决：Target 是否引入来源/代次（Legacy 无，Target 需新增还是保留）。

- **DR-3（用户切换与旧观察）**：`SaveCardFileDetectData` 以 `IsIccIdExists`（QueryDataByIccId）判 Update/Insert，无代次/版本隔离；用户切换（换 ICCID）后旧观察无隔离（仅靠 ICCID 存在性）。两侧：card_file_detect_manager.cpp:134-145 vs acceptance「验证用户切换与旧观察」。SHA：工作 HEAD。复现：换卡后保存/读取。裁决：旧观察隔离语义是否保留/新增。

- **DR-4（phyCard→label/esim 映射）**：`phyCard==0||1` → `SIM_LABEL_INDEX=phyCard+1`+`IS_ESIM=0`；其它 → insert 时 `-1`+`IS_ESIM=1`。两侧：card_file_detect_manager.cpp:61-69。SHA：工作 HEAD。复现：phyCard 取 0/1/2。裁决：映射是否逐字节保留。

- **DR-5（GetAllSimCardInfo 字段映射）**：`plmnLength=mncLen`、`simType=isEsim?ESIM:PSIM`、`index=simLabelIndex`。两侧：card_file_detect_manager.cpp:156-170。SHA：工作 HEAD。复现：读含 esim 与非 esim 记录。裁决：映射是否保留。

- **DR-6（CPHS/SPN 四函数与 P2.4-T01 重叠）**：**重叠 P4.5-T01 DR-6**。`ProcessGetSpnCphsDone`/`ProcessGetSpnShortCphsDone`/`Cphs7bitConvertToString`/`ParseSpn` 已由 P2.4-T01 迁移。裁决：复用 vs 重迁移。

- **DR-7（OpKey 匹配语义）**：**重叠 P4.5-T01 DR-1~5**。`InsertOpkeyToSimDb` 只改不插、last-match-wins、AND 语义+空字段跳过、`SpnRegexMatch` "null" 特例、roaming broker 改写时机。裁决：同 P4.5-T01。

- **DR-8（OnInit 装配 weak_ptr R-05）**：**重叠 P4.5-T01 DR-9**。`SimManager::OnInit` 创建 `CardFileDetectManager(multiSimController_)` 的 weak_ptr 时点风险 R-05 另测。裁决：装配时点/顺序是否保留。

## 四、既有测试覆盖

- **Target CPHS 解码**：`SimRecordsCodec.CphsNameTerminatesAtFirstPaddingByte`（P2.4-T01）。
- **卡参数/账户观察侧**：无 Host/单元测试、无 Target（`card/carrier/matching/` 不存在）。
- **OpKey 匹配/EONS/装配**：无 Host/单元测试。

## 五、验证结果与命令

| 项 | 结果 | 证据/命令 |
| --- | --- | --- |
| 仓库身份 | `main` @ `e171313a945cc386a5dba141de51bbd620348d47`，工作区含他人未提交改动 | `git rev-parse HEAD` / `git status --porcelain` |
| CPHS 既有回归 | `SimRecordsCodec.CphsNameTerminatesAtFirstPaddingByte`（P2.4-T01） | primary_initialization_test.cpp:221 |
| 卡参数/账户观察 Host 场景 | 无（`card/carrier/matching/` 不存在） | `find card/` |
| 精确 run/回归 | NOT_RUN（无 Target） | — |
| 产品门禁（真实配置/Provider、用户切换） | NOT_RUN（无产品树/真机） | — |
| ASan/TSan/静态检查 | NOT_RUN（本卡无 C++ 改动） | — |
| 本卡代码 Diff | 无（未写生产/测试代码、未触共享文件） | — |

`TEST=telephony_core_service/services/multisim/test`。本轮未执行 `admission`/`target_full`/`guard`/`integrity`（属 T3 验证门禁，本卡无 C++ 变更）。
