# P4.3-T01 T1/T2 只读取证与行为刻画（Envelope、Terminal Response、Call Setup）

- 实际输入 SHA：`e171313a945cc386a5dba141de51bbd620348d47`（`main`，工作区含他人未提交改动）
- 阶段：T1 定向只读取证 + T2 行为刻画（Oracle 钉死）；T3 实现等硬前置/契约/Target 齐备；T4 未交审查
- Owner：Card；SIM-039/SIM-040；writer_units 为空（`LEGACY_ACTIVE`）
- 后端：本次只读；multisim Host 框架无 STK 场景，无 Target 实现可跑
- 平台/环境：Linux x86_64 / glibc / WSL，无产品树、无真机

## 零、结论速览

- **T1 完成**：6 个 legacy_source 函数（StkManager 三命令 + StkController ProcessEvent/OnSendRilSessionEnd/OnIccStateChanged）公开调用链、校验次序、返回与 out、EXT 短路、RIL 顺序、通知偏序、迟到回包、关闭与邻槽语义已 SOURCE_CONFIRMED（部分 TEST_CONFIRMED）。
- **T2 完成（本卡范围）**：纯逻辑片（Manager 空 Controller 映射、用户确认前缀短路、Controller 三命令返回/超时/错误码、事件分发、卡态转换、发布动作、常量）字节级 Oracle 已钉死，供 T3 固化 Golden；异步 RIL/EXT/CES 往返无 Target 实现、无 Host 夹具，NOT_RUN。
- **T3 阻塞**：硬前置 P2.1-T01 已 T3 验证但 Target `card/stk/` 无实现（`target_inventory_status=NO_VERIFIED_TARGET_CASE`）；共享接口「P6.4 事件端口」未冻结。
- 本卡未写生产代码、未写测试源、未触碰共享文件，无 in-scope 代码 Diff。

## 一、Legacy 调用链（SOURCE_CONFIRMED，只读）

公开入口：`CoreManagerInner`（core_manager_inner.cpp:2534/2543/2552，`simManager_==nullptr` → `LOCAL_PTR_NULL`）→ `CoreServiceSim`（core_service_sim.cpp:1442/1465/1488，`Admission` + `CheckCallerIsSystemApp` → `ILLEGAL_USE_OF_SYSTEM_API` + `CheckPermission(SET_TELEPHONY_STATE)` → `PERMISSION_ERR` + `MultiSimsCapabilityMgr::IsMultiSimsCapabilitySupported` → `SLOTID_INVALID`）→ `SimManager` → `StkManager` → `StkController`。

### SimManager 槽位/卡校验（sim_manager.cpp）

| 函数 | 行 | `!IsValidSlotId` / `stkManager_==nullptr` / `!HasSimCardInner` |
| --- | --- | --- |
| `SendEnvelopeCmd` | 824 | 合并 `!IsValidSlotId||null` → `LOCAL_PTR_NULL`；无卡 → `NO_SIM_CARD` |
| `SendTerminalResponseCmd` | 838 | 同 Envelope：合并 → `LOCAL_PTR_NULL`；无卡 → `NO_SIM_CARD` |
| `SendCallSetupRequestResult` | 852 | `!IsValidSlotId` → `SLOTID_INVALID`；`null` → `LOCAL_PTR_NULL`；无卡 → `NO_SIM_CARD` |

均先 `TelLifecycle::Lease Kind::Business`。

### StkManager（stk_manager.cpp）

- `Init(slotId)`（37）：`telRilManager_`/`simStateManager_` 任一 null → 早退；否则 `stkController_=make_shared<StkController>(...)` + `Init()`。
- `SendEnvelopeCmd(slotId,cmd) const`（52）：`stkController_==nullptr` → `LOCAL_PTR_NULL`；否则委托。
- `SendTerminalResponseCmd(slotId,cmd) const`（63）：`stkController_==nullptr` → `LOCAL_PTR_NULL`；**若 `cmd.substr(0, STK_CMD_TYPE_LEN(2)) == STK_APP_CMD_TYPE_USER_CONFIRM("00")`**：可选 `TELEPHONY_EXT_WRAPPER.sendEvent_`（返回 false 也忽略）→ **直接返回 `TELEPHONY_SUCCESS`，不触达 RIL**；否则委托 Controller。
- `SendCallSetupRequestResult(slotId,accept) const`（84）：`stkController_==nullptr` → `LOCAL_PTR_NULL`；否则委托。
- `~StkManager`/`Shutdown`（30/98）：`UnRegisterEvents` + `StopEvents` + reset。

### StkController（stk_controller.cpp）

- `ProcessEvent`（276）：null event 早退；按事件 id 分发（见下表）；`RADIO_STK_CALL_SETUP` 与 `RADIO_STK_IS_READY` 分支**仅记日志 no-op**；未知 id 走 `ProcessEventExt`（`RADIO_STATE_CHANGED`→`OnRadioStateChanged`；ESIM `CLOSE_CA_ESIM_EVENT`；默认记 unknown）。

| 事件 | 处理 |
| --- | --- |
| `RADIO_SIM_STATE_CHANGE` | `OnIccStateChanged` |
| `RADIO_STK_SESSION_END` | `OnSendRilSessionEnd` |
| `RADIO_STK_PROACTIVE_COMMAND` | `OnSendRilProactiveCommand`（BIP 分流 + 发布 + 重试队列） |
| `RADIO_STK_ALPHA_NOTIFY` / `RADIO_STK_EVENT_NOTIFY` | 对应发布 |
| `RADIO_STK_CALL_SETUP` | **no-op（仅日志）** |
| `RADIO_ICC_REFRESH` | `OnIccRefresh` |
| `RADIO_STK_SEND_TERMINAL_RESPONSE` / `SEND_ENVELOPE` / `SEND_CALL_SETUP_REQUEST_RESULT` | 对应 `OnSend*Result` |
| `RADIO_STK_IS_READY` | **no-op（仅日志）** |
| `RETRY_SEND_RIL_PROACTIVE_COMMAND(10000)` | `RetrySendRilProactiveCommand` |

- `OnIccStateChanged`（344）：`simStateManager_.lock()` null → 早退；`newState = GetSimIccStatus()>ABSENT(0) ? PRESENT(1) : ABSENT(0)`；`oldState=iccCardState_`，`iccCardState_=newState`；**PRESENT→ABSENT**：发布 `COMMON_EVENT_STK_CARD_STATE_CHANGED`（`slotId`+`cardStatus=iccCardState_`）；**ABSENT→PRESENT**：`SendStkIsReady()`。
- `OnSendRilSessionEnd`（373）：发布 `COMMON_EVENT_STK_SESSION_END`（`slotId`）。
- `SendTerminalResponseCmd`（598）/`SendEnvelopeCmd`（630）：`InnerEvent::Get` null → `LOCAL_PTR_NULL`；`telRilManager_.lock()` null → `LOCAL_PTR_NULL`；`lock(stkMutex_)` → 结果变量置 0 → `responseFinished_=false` → RIL 命令 → `wait_for 2s` → 超时 break；`!responseFinished_` → `TELEPHONY_ERR_RIL_CMD_FAIL`，否则 `TELEPHONY_SUCCESS`。
- `SendCallSetupRequestResult`（662）：`InnerEvent::Get` null → `TELEPHONY_ERR_FAIL`；`telRilManager_` null → `TELEPHONY_ERR_FAIL`；`callSetupResponseResult_=TELEPHONY_ERR_FAIL` → `responseFinished_=false` → RIL 命令 → `wait_for 2s` → **超时置 `responseFinished_=true`**（不回 break）→ 返回 `callSetupResponseResult_`。
- `OnSendTerminalResponseResult`（691）/`OnSendEnvelopeCmdResult`（709）：null event/response 早退（**不置 `responseFinished_`**）；`terminalResponseResult_/envelopeResponseResult_ = (response->error==ErrType::NONE)`；`responseFinished_=true` + `notify_one`。
- `OnSendCallSetupRequestResult`（727）：同前，但 `callSetupResponseResult_ = (error==NONE ? SUCCESS : FAIL)`。

## 二、纯逻辑片 Oracle（字节级，供 T3 固化 Golden）

| 域 | 输入 | 期望 |
| --- | --- | --- |
| Manager 空 Controller（manager.cpp:52/63/84） | 三命令 | `TELEPHONY_ERR_LOCAL_PTR_NULL` |
| 用户确认前缀（manager.cpp:70） | `cmd` 前 2 字符 == `"00"` | EXT `sendEvent_`（可选，返回值忽略）→ `TELEPHONY_SUCCESS`，不触 RIL |
| `STK_CMD_TYPE_LEN`（stk_controller.h:38） | — | `2` |
| `STK_APP_CMD_TYPE_USER_CONFIRM`（stk_controller.h:46） | — | `"00"` |
| BIP 命令类型（stk_controller.h:39-44） | open/send/recv/getStatus/close/setUpEventList | `"40"/"43"/"42"/"44"/"41"/"05"` |
| BIP 命令长度/类型偏移（stk_controller.h:30-37） | len `"81"/"82"/"83"`/其它 | typeOffset `12/14/16/10` |
| 超时（stk_controller.cpp:45） | STK 命令发送等待 | `2s` |
| 重试（stk_controller.cpp:46-47） | 延迟 / 最大次数 | `3000ms` / `10` |
| 卡态（stk_controller.cpp:43-44） | `ICC_CARD_STATE_ABSENT/PRESENT` | `0` / `1` |
| Controller 三命令空指针（controller.cpp:600/608/664/672） | Envelope/TR event·telRil null；CallSetup event·telRil null | `LOCAL_PTR_NULL` / `LOCAL_PTR_NULL`；`TELEPHONY_ERR_FAIL` / `TELEPHONY_ERR_FAIL` |
| Controller 三命令超时（controller.cpp:623/655/683） | 2s 无回包 | Envelope/TR → `RIL_CMD_FAIL`；CallSetup → `responseFinished_=true` 返回 `callSetupResponseResult_`(初值 FAIL) |
| 回包判定（controller.cpp:702/720/738） | `error==NONE` | TR/Envelope → `(bool)`（**结果变量不参与返回**）；CallSetup → `SUCCESS`/`FAIL` |
| `OnIccStateChanged`（controller.cpp:360-370） | PRESENT→ABSENT / ABSENT→PRESENT | 发布 `STK_CARD_STATE_CHANGED` / `SendStkIsReady` |
| `OnSendRilSessionEnd`（controller.cpp:375-378） | 任意 | 发布 `COMMON_EVENT_STK_SESSION_END`(slotId) |
| RadioEvent STK 段（radio_event.h:220-228） | 顺序 | SESSION_END, PROACTIVE_COMMAND, ALPHA_NOTIFY, EVENT_NOTIFY, CALL_SETUP, SEND_TERMINAL_RESPONSE, SEND_ENVELOPE, SEND_CALL_SETUP_REQUEST_RESULT, IS_READY |

错误码：`TELEPHONY_ERR_LOCAL_PTR_NULL`/`TELEPHONY_ERR_RIL_CMD_FAIL`/`TELEPHONY_ERR_FAIL`/`TELEPHONY_ERR_SUCCESS`（telephony_errors.h:47 起）、`TELEPHONY_ERR_NO_SIM_CARD`、`TELEPHONY_ERR_SLOTID_INVALID`。

## 三、并发 / 迟到 / 关闭 / 邻槽（SOURCE_CONFIRMED）

- **串行**：`stkMutex_`（ffrt::mutex）+ `stkCv_`（per-instance）串行 Envelope/TR/CallSetup 三命令；`retryQueueMutex_`（ffrt::mutex）保护 `retryWantQueue_`/`remainTryCount_`。
- **迟到回包**：Envelope/TR/CallSetup 的完成事件只置 `responseFinished_` + notify，**无请求身份/代次关联**；2s 超时后迟到事件仍会置 `responseFinished_=true`，可能污染下一次操作的等待谓词（下一次开头 `responseFinished_=false` 部分抵消）。
- **通知偏序（主动命令重试）**：`OnSendRilProactiveCommand` 发布失败 → 入 `retryWantQueue_` + `remainTryCount_=10` + 延迟 3000ms 重试；重试成功 pop，队列非空则续重试；`isProactiveCommandSucc` 控制 BMS 触发补充重试。
- **邻槽**：每槽独立 `StkManager`/`StkController`（`SimManager::stkManager_[slotId]`），`slotId_` 用于 RIL 路由与发布载荷；`iccCardState_` 为 per-instance。
- **关闭**：`StkManager::Shutdown`（manager.cpp:98）`StopEvents` → `UnRegisterEvents`（反注册 SIM_STATE_CHANGE + 7 个 RIL STK 通知）→ reset；`~StkController` `UnSubscribeListeners`（CES/SA 订阅清理）。

## 四、既有测试覆盖

- **multisim Host 框架**：无 STK 业务场景（`cases/` 仅 `primary_initialization_test.cpp:37` 断言 `SimStkIsReady` 不被调用；`card/stk/` 目录不存在）。
- **OHOS 原生 unittest 树**（非 `test.py` 框架，本轮 NOT_RUN，需产品树/设备）：
  - `core_service_test.cpp:647/660/673` `CoreService_SendEnvelopeCmd_001`/`SendTerminalResponseCmd_001`/`SendCallSetupRequestResult_001`（公开入口错误分支）。
  - `zero_branch_test.cpp:731-733/776`：CoreManagerInner 三命令错误分支。
  - `tel_stk_controller_test.cpp`：`InitStkBundleName`/TelephonyExtWrapper 各桩，**未覆盖本卡 6 个函数**的成功/发布/事件分发路径。
  - **缺口**：SendEnvelopeCmd/TR/CallSetup 成功 RIL 往返、用户确认前缀短路（EXT 空/返回 false）、`ProcessEvent` 分发全表、`OnIccStateChanged` 卡态转换发布、`OnSendRilSessionEnd` 发布、迟到回包污染均无 Host/单元测试。

## 五、Target 对应与证据矛盾

- 任务 `target_directory=services/multisim/card/stk/`，当前**目录不存在**；`target_existing_files=[]`；`behavior_facts["SIM-039/040"].target_inventory_status=NO_VERIFIED_TARGET_CASE`。
- Target 侧 STK 痕迹仅 `card/runtime/card_runtime.h`：`SimProductionSlotBindings::simStk_`（card_runtime.h:60，借用 **Legacy** `StkManager*`）与 `SimStkTerminalResponse`（card_runtime.h:70，提案结构），文件头标注 `TARGET ARCHITECTURE SKELETON / PROPOSED`，未生产接线、不转移写权；`card/runtime/card_runtime.cpp` 无 STK 方法实现。命名治理映射 `StkTerminalResponse → SimStkTerminalResponse`（multisim_naming_governance_20261204_map.json:329）。
- 共享接口：`shared_interface` 注明「P6.4 事件端口先冻结；真实 STK 通知在产品集成共同验证」——本卡依赖的专用输出端口（P6.4 事件端口）尚未冻结。

## 六、本卡新增 DECISION_REQUIRED 待裁决清单（T3 前置确认输入）

每条含「两侧来源 + SHA + 复现条件」。

- **DR-1（TR/Envelope 吞掉 RIL 错误，CallSetup 传播）**：`SendTerminalResponseCmd`/`SendEnvelopeCmd` 只按 `responseFinished_` 返回（RIL `error!=NONE` → `responseFinished_=true` → `SUCCESS`），`terminalResponseResult_`/`envelopeResponseResult_` 被设置但**从不读取**；`SendCallSetupRequestResult` 返回 `callSetupResponseResult_`（`error==NONE?SUCCESS:FAIL`）。两侧：stk_controller.cpp:598-660 vs 662-689/727-743。SHA：工作 HEAD `e171313a945cc386a5dba141de51bbd620348d47`。复现：mock RIL 返回非 NONE 错误，观察 TR/Envelope 仍返回 SUCCESS 而 CallSetup 返回 FAIL。裁决：Target 是否保留「TR/Envelope 忽略 RIL 错误」。

- **DR-2（三命令空指针错误码不一致）**：Envelope/TR 的 `InnerEvent::Get` null 与 `telRilManager_` null 均返回 `LOCAL_PTR_NULL`；CallSetup 两处均返回 `TELEPHONY_ERR_FAIL`。两侧：stk_controller.cpp:600/608/632/640 vs 664/672。SHA：工作 HEAD。复现：构造 null event/弱 RIL 调用。裁决：错误码是否逐函数保留。

- **DR-3（CallSetup 超时语义与 TR/Envelope 不同）**：TR/Envelope 超时 → `RIL_CMD_FAIL`；CallSetup 超时 → 置 `responseFinished_=true` 后返回 `callSetupResponseResult_`（初值 `TELEPHONY_ERR_FAIL`）。两侧：stk_controller.cpp:623-627/655-659 vs 683-688。SHA：工作 HEAD。复现：三命令 mock RIL 不回复。裁决：CallSetup 超时返回语义是否逐字节保留。

- **DR-4（SimManager 槽位校验错误码不一致）**：`SendEnvelopeCmd`/`SendTerminalResponseCmd` 合并 `!IsValidSlotId||null` → `LOCAL_PTR_NULL`；`SendCallSetupRequestResult` 单独 `!IsValidSlotId` → `SLOTID_INVALID`、`null` → `LOCAL_PTR_NULL`。两侧：sim_manager.cpp:827-829/841-843 vs 855-862。SHA：工作 HEAD。复现：`slotId=-1` 分别调三命令。裁决：槽位错误码是否逐命令保留（acceptance「槽位」）。

- **DR-5（用户确认短路忽略 EXT 返回值）**：TR 前缀 `"00"` 时调 `TELEPHONY_EXT_WRAPPER.sendEvent_`（若设置），**忽略其返回值**，直接返回 `SUCCESS`；EXT 空/返回 false 均 SUCCESS。两侧：stk_manager.cpp:70-76 vs behavior_contracts「保留 EXT 空、返回 false 和真实转发场景」。SHA：工作 HEAD。复现：`sendEvent_=nullptr`/返回 false，TR 前缀 "00"。裁决：是否保留「EXT 失败仍 SUCCESS」。

- **DR-6（CallSetup 结果变量初值与 TR/Envelope 不同）**：`callSetupResponseResult_=TELEPHONY_ERR_FAIL`（controller.cpp:677）而 `terminalResponseResult_=0`（613）`envelopeResponseResult_=0`（645）；且 TR/Envelope 结果变量是死值（从不被读）。裁决：是否保留这些初值/死变量语义。

- **DR-7（首帧/重复语义 + 卡态转换）**：`iccCardState_` 初始 0（ABSENT）；`OnIccStateChanged` 仅 PRESENT→ABSENT 发布、ABSENT→PRESENT `SendStkIsReady`；`OnRadioStateChanged`（`CORE_SERVICE_POWER_NOT_AVAILABLE(-1)`）直接置 ABSENT **不发布**。behavior_contracts「保留 action、权限、卡状态载荷和首帧/重复语义」。两侧：controller.cpp:344-371/745-759。SHA：工作 HEAD。复现：模拟卡态转换序列。裁决：首帧/重复发布语义是否逐字节保留。

- **DR-8（ProcessEvent 两个 no-op 分支）**：`RADIO_STK_CALL_SETUP` 与 `RADIO_STK_IS_READY` 在 ProcessEvent 中仅记日志不处理。两侧：controller.cpp:299-302/312-314。SHA：工作 HEAD。复现：post 对应事件。裁决：no-op 分支是否保留（acceptance「失败返回与 RIL 顺序」）。

## 七、验证结果与命令

| 项 | 结果 | 证据/命令 |
| --- | --- | --- |
| 仓库身份 | `main` @ `e171313a945cc386a5dba141de51bbd620348d47`，工作区含他人未提交改动 | `git rev-parse HEAD` / `git status --porcelain` |
| Host STK 场景查询 | 无 STK 业务场景（仅 `SimStkIsReady` 不被调用断言） | `grep -rniE 'stk|Envelope|TerminalResponse|CallSetup' cases/ card/` |
| 既有 OHOS HWTEST | NOT_RUN（需产品树/设备；本卡 6 函数成功/发布路径无覆盖） | 见「四」 |
| 精确 run/回归 | NOT_RUN（无 Target 实现、无已注册场景） | — |
| 产品门禁（STK/EXT、原通知） | NOT_RUN（无产品树/真机） | — |
| ASan/TSan/静态检查 | NOT_RUN（本卡无 C++ 改动） | — |
| 本卡代码 Diff | 无（未写生产/测试代码、未触共享文件） | — |

`TEST=telephony_core_service/services/multisim/test`。本轮未执行 `admission`/`target_full`/`guard`/`integrity`（属 T3 验证门禁，本卡无 C++ 变更）。
