# P4.2-T02 T1/T2 只读取证与行为刻画（短信增删改与满卡）

- 实际输入 SHA：`e171313a945cc386a5dba141de51bbd620348d47`（`main`，工作区含他人未提交改动）
- 阶段：T1 定向只读取证 + T2 行为刻画（Oracle 钉死）；T3 实现等硬前置/契约/Target 齐备；T4 未交审查
- Owner：Card；SIM-036；writer_units 为空（`LEGACY_ACTIVE`）
- 后端：本次只读；multisim Host 框架无卡内 SMS 场景，无 Target 实现可跑
- 平台/环境：Linux x86_64 / glibc / WSL，无产品树、无真机

## 零、范围与任务关联（SOURCE_CONFIRMED）

**本卡 `legacy_source` 与 P4.2-T01 完全相同（同一 6 个函数）**：`SimSmsManager::AddSmsToIcc/UpdateSmsIcc/DelSmsIcc/ObtainAllSmsOfIcc` + `SimSmsController::ProcessEvent/AddSmsToIcc`。

- P4.2-T01（短信读取与容量）：`acceptance_assertions = 卡型、空记录、错误索引与实际可用容量`，聚焦**读路径 + 容量**。
- 本卡 P4.2-T02（短信增删改与满卡）：`acceptance_assertions = 满容量、记录变更、异步失败与读回`，聚焦**写路径（增/改/删）+ 满卡 + 异步失败 + 读回一致性**。

两卡共享读路径表征见 [P4.2-T01 证据](../p4_2_t01_t1t2_20261210/README.md)；本卡在其上补齐**写路径**字节级刻画，读路径只引用不重复。两卡 DECISION_REQUIRED 存在重叠，本卡以写/容量视角重列并标注重叠关系。

## 一、写路径调用链（SOURCE_CONFIRMED，只读）

公开入口：`CoreManagerInner`（core_manager_inner.cpp:1944/1953/1972，`simManager_==nullptr` → `LOCAL_PTR_NULL`）→ `SimManager`（sim_manager.cpp:1208/1218/1228，`TelLifecycle::Lease Business` + `!IsValidSlotId||null` → `SLOTID_INVALID`）→ `SimSmsManager`（sim_sms_manager.cpp:65/77/89，空 Controller → `LOCAL_PTR_NULL`）→ `SimSmsController`。

Controller 写方法（sim_sms_controller.cpp）：

| 函数 | 行 | RIL 入口 | GSM 参数 | CDMA 参数 |
| --- | --- | --- | --- | --- |
| `AddSmsToIcc(status,pdu,smsc)` | 197 | `AddSimMessage` / `AddCdmaSimMessage` | `SimMessageParam{0,status,smsc,pdu}`（gsmIndex=0） | `AddCdmaSimMessage(slotId,status,pdu)`（**无 smsc**） |
| `UpdateSmsIcc(index,status,pduData,smsc)` | 134 | `UpdateSimMessage` / `UpdateCdmaSimMessage` | `SimMessageParam{index,status,smsc,pduData}` | `CdmaSimMessageParam{index,status,pduData}`（无 smsc） |
| `DelSmsIcc(index)` | 166 | `DelSimMessage` / `DelCdmaSimMessage` | `DelSimMessage(slotId,index)` | `DelCdmaSimMessage(slotId,index)` |

RIL 层（tel_ril_sms.cpp）：`AddSimMessage`（:58）→ `ConstructSmsMessageIOInfoRequestLinkList(smscPdu,pdu)` + `SmsMessageIOInfo.state=status` → HDI `IRil::AddSimMessage`；`UpdateSimMessage`（:71）→ 同构并置 `index=gsmIndex, state=state`；`DelSimMessage`（:66）→ HDI `IRil::DelSimMessage(gsmIndex)`。回包 `AddSimMessageResponse/UpdateSimMessageResponse/DelSimMessageResponse`（:244/254/249）→ `Response` 封装 → `RadioResponseInfo.error`。

## 二、满容量（满卡）语义（SOURCE_CONFIRMED）

- **无本地容量检查**：`SimSmsController::AddSmsToIcc` 不读 EF 容量、不查空闲槽、不预检记录数，直接发 `AddSimMessage`。
- 满卡时由 **modem/RIL 返回错误**（`RilRadioResponseInfo.error != NONE`）→ `ProcessWriteDone` 置 `responseReady_=false`（controller.cpp:102-116）→ 1s 超时后 `AddSmsToIcc` 返回 `CORE_ERR_SIM_CARD_UPDATE_FAILED`。
- **无重试、无补偿、无部分效果观察**：失败即返回失败码，卡上是否已发生部分写不可知。
- 「实际可用容量」由读路径 `ObtainAllSmsOfIcc` 的 `resultLength`（= 读到的记录数）反映，写路径不计算容量（见 P4.2-T01 证据）。

## 三、记录变更与读回（SOURCE_CONFIRMED）

- **写后不回填缓存**：`AddSmsToIcc`/`UpdateSmsIcc`/`DelSmsIcc` 成功后**不更新** `smsList_`（controller.cpp:197/134/166 只等 `responseReady_` 并返回，无 `smsList_` 写）。
- **读回一致性**：变更只有在下一次 `ObtainAllSmsOfIcc` 时经 `ProcessLoadDone` 的 `smsList_.assign(fileResults)` 覆盖生效（controller.cpp:76）。
- 因此「写后立刻读回」语义 = 写操作自身不回读；调用方需显式重新读。

## 四、异步失败与迟到（SOURCE_CONFIRMED）

- `ProcessUpdateDone/WriteDone/DeleteDone`（controller.cpp:86/102/118）：先置 `responseReady_=true`；仅当事件携带 `RadioResponseInfo` 且 `error != ErrType::NONE` 才置 `false`；缺对象/裸事件 → 视为成功（既有测试 TEST_CONFIRMED：sim_sms_controller_gtest.cpp:59-71）。
- 失败（`error != NONE`）→ `responseReady_=false` → 写方法返回 `CORE_ERR_SIM_CARD_UPDATE_FAILED`，**无重试**。
- 迟到回包：1s 超时返回失败后，迟到完成事件仍置 `responseReady_=true`；下一次写操作开头 `responseReady_=false` 部分抵消，但**无请求身份/代次隔离**，旧回包可满足新操作的等待谓词。
- 完成事件只置 `responseReady_` + `notify_all`，不携带 index/status 关联，写方法无法区分「本次回包」与「旧回包」。

## 五、写路径字节级 Oracle（供 T3 固化 Golden）

| 域 | 输入 | 期望 |
| --- | --- | --- |
| Manager 空 Controller（manager.cpp:65/77/89） | Add/Update/Del | `TELEPHONY_ERR_LOCAL_PTR_NULL` |
| Controller 空 RIL（controller.cpp:140/172/203） | Add/Update/Del | `CORE_ERR_SIM_CARD_UPDATE_FAILED` |
| GSM 写（controller.cpp:208 + tel_ril_sms.cpp:61） | `AddSmsToIcc(status,pdu,smsc)` | `AddSimMessage(slotId, SmsMessageIOInfo{index=0,state=status,smsc,pdu})` |
| GSM 改（controller.cpp:145 + tel_ril_sms.cpp:74） | `UpdateSmsIcc(index,status,pduData,smsc)` | `UpdateSimMessage(slotId, SmsMessageIOInfo{index,state=status,smsc,pduData})` |
| GSM 删（controller.cpp:177 + tel_ril_sms.cpp:66） | `DelSmsIcc(index)` | `DelSimMessage(slotId, index)` |
| CDMA 写（controller.cpp:211） | `AddSmsToIcc(status,pdu,smsc)` | `AddCdmaSimMessage(slotId,status,pdu)`（**无 smsc**） |
| CDMA 改（controller.cpp:149） | `UpdateSmsIcc(index,status,pduData,smsc)` | `CdmaSimMessageParam{index,status,pduData}`（无 smsc） |
| 完成判定（controller.cpp:92-96/108-112/124-128） | `RadioResponseInfo.error` | `==ErrType::NONE` → `responseReady_=true`；`!=NONE` → `false`；缺对象 → `true` |
| 写返回（controller.cpp:159/190/221） | `responseReady_` | `true→TELEPHONY_ERR_SUCCESS`；`false→CORE_ERR_SIM_CARD_UPDATE_FAILED` |
| 写超时（controller.cpp:23） | Add/Update/Del | `1s` |
| 读回不缓存（controller.cpp:197/134/166） | Add/Update/Del 成功 | `smsList_` 不变 |
| 满卡（controller.cpp:214-219） | Add 满卡 RIL 错误 | `responseReady_=false` → `CORE_ERR_SIM_CARD_UPDATE_FAILED` |

消息结构：`SimMessageParam{gsmIndex,status,smscPdu,pdu}`（telephony_types.h:502）、`CdmaSimMessageParam{cdmaIndex,status,pdu}`（telephony_types.h:466）、`SmsMessageIOInfo`（RIL HDI 结构）。错误码：`TELEPHONY_ERR_LOCAL_PTR_NULL`/`TELEPHONY_ERR_SUCCESS`（telephony_errors.h:47 起）、`CORE_ERR_SIM_CARD_UPDATE_FAILED`（core_service_errors.h:26）。

## 六、本卡新增 DECISION_REQUIRED 待裁决清单（写/容量视角）

每条含「两侧来源 + SHA + 复现条件」；与 P4.2-T01 重叠项已标注。

- **DR-1（满卡无本地容量检查）**：`AddSmsToIcc` 不预检 EF 容量/空闲槽，满卡依赖 modem/RIL 错误 → `CORE_ERR_SIM_CARD_UPDATE_FAILED`。两侧：sim_sms_controller.cpp:197-226（无容量逻辑）vs `acceptance_assertions`「满容量」。SHA：工作 HEAD `e171313a945cc386a5dba141de51bbd620348d47`。复现：满卡（所有记录已写）调用 Add，观察 1s 后返回 `CORE_ERR_SIM_CARD_UPDATE_FAILED`。裁决：Target 是否本地检查容量还是保留「依赖 RIL 错误」。

- **DR-2（异步失败效果未知，无重试/补偿）**：写/改/删失败（`error!=NONE`）返回 `CORE_ERR_SIM_CARD_UPDATE_FAILED`，无重试、无补偿、无读回验证；卡上是否已发生部分写不可知。两侧：controller.cpp:102-116/159-163 vs `telephony_core_service/AGENTS.md` §2.2（失败/取消/重试责任与真实结束条件）。SHA：工作 HEAD。复现：RIL 返回非 NONE 错误，观察无重试且卡状态未知。裁决：是否保持「效果未知」，是否需读回区分。

- **DR-3（写后缓存不回填，读回一致性靠重读）**：Add/Update/Del 成功不回填 `smsList_`；「写后读回」须显式重读 `ObtainAllSmsOfIcc`。两侧：controller.cpp:197/134/166（无 smsList_ 写）vs controller.cpp:76（读时 assign 覆盖）。SHA：工作 HEAD。复现：写成功→直接读（旧值）→重读（新值）。裁决：Target 是否维护写后缓存一致（acceptance「记录变更与读回」）。

- **DR-4（CDMA 丢 smsc）**：**重叠 P4.2-T01 DR-1**，写路径核心。CDMA 分支 `AddCdmaSimMessage(slotId,status,pdu)`/`CdmaSimMessageParam{index,status,pduData}` 不携带 smsc。裁决：CDMA 路径 smsc 是否忽略。

- **DR-5（status/index 不校验）**：**重叠 P4.2-T01 DR-8**，写路径核心。Add/Update/Del 对 `status`/`index` 不校验直接透传 RIL（对比 P4.1 电话簿 `CheckValueAndOperation`）。裁决：是否保持不校验（错误索引/满槽由 RIL/卡层返回）。

- **DR-6（完成事件缺 RadioResponseInfo 视为成功）**：**重叠 P4.2-T01 DR-7**，写路径核心。`ProcessWriteDone/UpdateDone/DeleteDone` 先置 `responseReady_=true`，缺对象/裸事件视为成功。裁决：是否保留「无错误信息即成功」。

- **DR-7（全局 static mutex 跨槽串行）**：**重叠 P4.2-T01 DR-5**，写并发。`SimSmsController::mtx_` 为 static（全进程共享）。裁决：复刻全局串行还是 per-slot。

## 七、既有测试覆盖

- **multisim Host 框架**：无卡内 SMS 场景（见 P4.2-T01 证据）。
- **OHOS 原生 unittest 树**（非 `test.py` 框架，本轮 NOT_RUN，需产品树/设备）：
  - 写成功路径 / 满卡 / 异步失败 / 写后读回：**无覆盖**（既有 `zero_branch_test_sim_ril.cpp:1260/1288`、`sim_gtest/sim_sms_controller_gtest.cpp` 只测 null/错误分支与 `IsCdmaCardType`/`ProcessEvent` 分发，未做成功写往返与满卡 RIL 回包）。
  - `zero_branch_test.cpp:734/810/811`、`:1278-1283`、`core_service_native_branch_test.cpp:554-557`：仅错误分支（`LOCAL_PTR_NULL`/`SLOTID_INVALID`/空 vector）。
  - 缺口：写/改/删成功（`responseReady_=true`→`SUCCESS`）、满卡错误（`error!=NONE`→`CORE_ERR_SIM_CARD_UPDATE_FAILED`）、写后读回一致性、迟到回包跨操作污染均无 Host/单元测试。

## 八、验证结果与命令

| 项 | 结果 | 证据/命令 |
| --- | --- | --- |
| 仓库身份 | `main` @ `e171313a945cc386a5dba141de51bbd620348d47`，工作区含他人未提交改动 | `git rev-parse HEAD` / `git status --porcelain` |
| Host SMS 场景查询 | 无卡内 SMS 场景（仅 role_assignment 默认 SMS） | `grep -rniE 'SimSms|sms_storage' cases/ card/` |
| 既有 OHOS HWTEST | NOT_RUN（需产品树/设备；且写成功/满卡/读回无覆盖） | 见「七」 |
| 精确 run/回归 | NOT_RUN（无 Target 实现、无已注册场景） | — |
| 产品门禁（真卡短信 EF 满卡/写读回） | NOT_RUN（无产品树/真机） | — |
| ASan/TSan/静态检查 | NOT_RUN（本卡无 C++ 改动） | — |
| 本卡代码 Diff | 无（未写生产/测试代码、未触共享文件） | — |

`TEST=telephony_core_service/services/multisim/test`。本轮未执行 `admission`/`target_full`/`guard`/`integrity`（属 T3 验证门禁，本卡无 C++ 变更；`integrity` 已知环境 `gn format` 差异非本卡）。
