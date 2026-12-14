# P5.4-T01 本地双返回及 Profile 事件 — T1/T2 只读取证与行为刻画（2026-12-10）

- 任务：P5.4-T01（本地双返回及 Profile 事件，Owner：Card，SIM-047/048/049/050/051/052/053/054/057，WU-04/05/08）
- 阶段：T1 定向只读取证 + T2 行为刻画与回归 Oracle（**T3 实现与 T4 审查本轮不执行**）
- 实际输入 SHA（HEAD）：`e171313a945cc386a5dba141de51bbd620348d47`（分支 `main`；基线字段 `7e4b665bea670307cc7f2d709302cc86cc9a7519`）
- 硬前置：P5.2-T01/T02、P5.3-T01/T02 均已 `T1_T2_READY`（本轮已闭合）→ 本卡 T1/T2 允许；T3 仍受「eSIM/vSIM/通信共享/EXT 外部调用者」产品门禁约束。

## 零、任务范围校正（SOURCE_CONFIRMED，只读）

本卡 35 个 legacy_source 锚点 = P5.1/P5.2/P5.3 已刻画函数的并集 + 3 个新锚点：

| 来源 | 锚点 | 复用证据 |
| --- | --- | --- |
| P5.1（通道/APDU） | ObtainChannelSuccessExclusive/AllowSameAidReuse/ProcessEsimOpenChannelDone/SyncCloseChannel/SendApduData/TelRilBase::CreateTelRilRequest/OnInit | [P5.1-T01](../p5_1_t01_t1t2_20261210/README.md)、[P5.1-T02](../p5_1_t02_t1t2_20261210/README.md) |
| P5.2（Profile 操作） | DisableProfile/DeleteProfile/SwitchToProfile/SetProfileNickname（Manager+File 各双份）、ProcessListNotifications、PublishEsimProfileChange、EsimController::ProcessCommandMessage | [P5.2-T01](../p5_2_t01_t1t2_20261210/README.md)、[P5.2-T02](../p5_2_t02_t1t2_20261210/README.md) |
| P5.3（认证/BPP） | AuthenticateServer/PrepareDownload（Manager+stub）、AuthenticateServer/ProcessAuthenticateServer/ProcessLoadBoundProfilePackage/RealProcessLoadBoundProfilePackageDone、EsimServiceClient | [P5.3-T01](../p5_3_t01_t1t2_20261210/README.md)、[P5.3-T02](../p5_3_t02_t1t2_20261210/README.md) |
| **新增（本卡）** | `MultiSimController::SetPrimarySlotId`（multi_sim_controller.cpp:1494）、`StkManager::SendTerminalResponseCmd`（stk_manager.cpp:63）、`SimManager::NotifySimSlotsMapping`（sim_manager.cpp:1608） | 本卡 §一 |

Target 目录 `services/multisim/card/esim/`（根部，复用现有 `SimLocalCardRequests/ProfileRequests/LegacyProfileResult`），本轮无 Target 生产实现可测，T2 只产 Oracle。

## 一、3 个新锚点逐项取证（SOURCE_CONFIRMED）

### 1.1 `MultiSimController::SetPrimarySlotId(slotId, isUserSet)`（multi_sim_controller.cpp:1494）

| # | 行为 |
| --- | --- |
| 1 | `TelLifecycle::Lease`（Business）失败→`LOCAL_PTR_NULL` |
| 2 | `slotId == SIM_SLOT_3` → `NeedSwitchSimCard(SIM_SLOT_3)`（第三槽换卡） |
| 3 | `isUserSet && isRilSetPrimarySlotSupport_` → `SetPrimarySlotIdWithoutModemReboot(slotId)`（免重启路径） |
| 4 | `!IsSetPrimarySlotIdAllowed()` → `FAIL`（vSIM 处理中禁止） |
| 5 | `!IsValidData(slotId)` → `NO_SIM_CARD` |
| 6 | `GetRadioProtocolModemId(slotId)==MODEM_ID_0` → 已是主卡：`SavePrimarySlotIdInfo`+重置 remain+移除 retry 事件→`SUCCESS` |
| 7 | 否则：存旧 `MAIN_CARD_ICCID_KEY`/`PRIMARY_SLOTID_KEY`；`SavePrimaryCardInfo(slotId)`（写新 PRIMARY_SLOTID_KEY）；`PublishSetPrimaryEvent(false,false)`；`SendSimChgTypeInfo(slotId,isUserSet)`；`SetRadioProtocol(slotId)` 失败→`ResumePrimaryCardInfo`（回滚旧参数）+`SetPrimarySlotIdDone(false)`+`RetrySetPrimarySlotId`+`LOCAL_PTR_NULL` |
| 8 | 成功→`SendMainCardBroadCast`+`SetDefaultCellularDataSlotId(slotId)`+`SetPrimarySlotIdDone(false)`+重置 remain+移除 retry 事件→`SUCCESS` |

- 配套 `RetrySetPrimarySlotId`（:1547）：remain>0 → `SendEvent(SET_PRIMARY_SLOT_RETRY_EVENT, slotId, DELAY_TIME)` + remain--。
- `SavePrimaryCardInfo`（:1558）：`lastPrimarySlotId_=slotId` + `SetParameter(PRIMARY_SLOTID_KEY, slotId)`。

### 1.2 `StkManager::SendTerminalResponseCmd(slotId, cmd)`（stk_manager.cpp:63）

| # | 行为 |
| --- | --- |
| 1 | `stkController_ == nullptr` → `LOCAL_PTR_NULL` |
| 2 | `cmd.substr(0, STK_CMD_TYPE_LEN) == STK_APP_CMD_TYPE_USER_CONFIRM`：`TELEPHONY_EXT_WRAPPER.sendEvent_` 非空→`sendEvent_(make_shared<string>(cmd), slotId)`（**返回结果被忽略**）；无论 sendEvent_ 结果，**返回 `TELEPHONY_SUCCESS`** |
| 3 | 其它命令 → `stkController_->SendTerminalResponseCmd(cmd)` 透传结果 |

> 这是「转为私有端口适配现有函数指针；不改厂商 ABI，不吞默认/失败分支」契约的落点：USER_CONFIRM 经 `TELEPHONY_EXT_WRAPPER.sendEvent_`（EXT 函数指针）转发，非 USER_CONFIRM 走本地 `stkController_`。

### 1.3 `SimManager::NotifySimSlotsMapping(slotId)`（sim_manager.cpp:1608）

| # | 行为 |
| --- | --- |
| 1 | `TelLifecycle::Lease`（Read）失败→`LOCAL_PTR_NULL` |
| 2 | `!HasSimCardInner(slotId)` → `NO_SIM_CARD` |
| 3 | `multiSimController_==nullptr || simStateManager_[slotId]==nullptr` → `INVALID_VALUE`（非 LOCAL_PTR_NULL） |
| 4 | `multiSimController_->isSimSlotsMapping_[slotId] = true`；返回 `simStateManager_[slotId]->NotifySimSlotsMapping(slotId)` |

> 双写：先在 Controller 置 `isSimSlotsMapping_[slotId]` 标志，再委托 SimStateManager 发布槽→simId 映射（Profile 事件）。

## 二、acceptance_assertions 对照（只读）

acceptance_assertions：`区分上层成功与卡侧效果，关闭回调和迟到通知`

| 断言 | Legacy 落点 | 结论 |
| --- | --- | --- |
| 区分上层成功与卡侧效果 | 全链双结果（外层 int 恒 SUCCESS/FAIL + enumResult/resultCode 承载卡结果）；`SetPrimarySlotId` 外层 SUCCESS 但 modem 切换异步（broadcast+retry） | 满足「双返回」；`SetPrimarySlotId` 上层成功≠卡侧完成（见 D1） |
| 关闭回调 | `SimManager::Shutdown`/`StkManager::Shutdown`/`EsimManager` 各 Stop/清理；回调经 observerHandler_/sendEvent_ | 部分（迟到回调隔离见 D5） |
| 迟到通知 | `PublishEsimProfileChange`/`NotifySimSlotsMapping`/`SendMainCardBroadCast` 无请求代次；关闭后迟到通知按约定处理 | 部分（见 D5/D6） |

## 三、T2 回归 Oracle（供 T3 固化 Golden）

### 3.1 SetPrimarySlotId

| 场景 | 期望 |
| --- | --- |
| Business lease 失败 | `LOCAL_PTR_NULL` |
| slotId==SIM_SLOT_3 | `NeedSwitchSimCard(SIM_SLOT_3)` |
| isUserSet && isRilSetPrimarySlotSupport_ | `SetPrimarySlotIdWithoutModemReboot` |
| vsim 处理中 | `FAIL` |
| 无效数据 | `NO_SIM_CARD` |
| 已是主卡 | `SavePrimarySlotIdInfo`+重置 remain+移除 retry→`SUCCESS` |
| SetRadioProtocol 失败 | `ResumePrimaryCardInfo` 回滚 + `SetPrimarySlotIdDone(false)` + retry + `LOCAL_PTR_NULL` |
| 成功 | 广播 + `SetDefaultCellularDataSlotId` + `SetPrimarySlotIdDone(false)` + `SUCCESS` |

### 3.2 SendTerminalResponseCmd / NotifySimSlotsMapping

| 场景 | 期望 |
| --- | --- |
| stkController_ null | `LOCAL_PTR_NULL` |
| USER_CONFIRM 且 sendEvent_ 非空 | 转发 EXT，**忽略结果**，返回 `SUCCESS` |
| 其它命令 | `stkController_->SendTerminalResponseCmd` 透传 |
| NotifySimSlotsMapping 无卡 | `NO_SIM_CARD` |
| controller/stateManager null | `INVALID_VALUE` |
| 正常 | 置 `isSimSlotsMapping_[slotId]=true` + 委托 SimStateManager |

### 3.3 副作用断言（T3 目标测试必须覆盖）

- 双返回：外层 int 不反映卡侧效果，卡结果在 enumResult/resultCode；`SetPrimarySlotId` 上层 SUCCESS 与 modem 切换完成（广播/回读）分开。
- Profile 事件：`PublishEsimProfileChange`/`NotifySimSlotsMapping`/`SendMainCardBroadCast` 是「通知」，不写账户库/不折合为 CES。
- 关闭回调与迟到通知：关闭后迟到通知按约定处理（隔离/丢弃），不污染新实例。

## 四、本卡新增 DECISION_REQUIRED 待裁决清单（T3 前置确认输入）

> 说明：本卡 32 个复用锚点的 DECISION_REQUIRED 已在其来源卡列出（P5.1 D1-D15、P5.2 D1-D17、P5.3 D1-D12），随本卡一并结转。下表仅列本卡 3 个新锚点的新增项。

| ID | 类别 | Legacy 现状（来源+行号） | 语义分歧/边界歧义 | 复现条件 | 待裁决 |
| --- | --- | --- | --- | --- | --- |
| D1 | 上层成功 vs 卡侧效果 | `SetPrimarySlotId` 在 `SetRadioProtocol` 返回 true 后即返 `SUCCESS`（:1538-1544），modem 切换实为异步（广播+retry） | 上层 SUCCESS ≠ 卡侧完成 | modem 切换后回读 | 上层返回与卡侧完成的事件边界 |
| D2 | 部分效果回滚 | `SetPrimarySlotId` 先 `SavePrimaryCardInfo`（写 PRIMARY_SLOTID_KEY）+ `PublishSetPrimaryEvent` + `SendSimChgTypeInfo`，`SetRadioProtocol` 失败才 `ResumePrimaryCardInfo` 回滚（:1522-1537） | 通知/事件先于回滚发出，观察者可能见瞬态 | SetRadioProtocol 失败 | 回滚与通知偏序 |
| D3 | 失败返回码 | `SetRadioProtocol` 失败返回 `LOCAL_PTR_NULL`（:1536），非更具体错误码 | 失败语义与 LOCAL_PTR_NULL 不符 | SetRadioProtocol 失败 | 失败返回码 |
| D4 | EXT 结果忽略 | `StkManager::SendTerminalResponseCmd` 的 `sendEvent_` 返回值被忽略，恒返 `SUCCESS`（stk_manager.cpp:71-75） | 「不吞失败分支」契约 vs EXT 结果被吞 | EXT sendEvent_ 返回 false | EXT 失败是否透传 |
| D5 | 通知标志双写 | `NotifySimSlotsMapping` 先置 `isSimSlotsMapping_[slotId]=true` 再委托 SimStateManager（sim_manager.cpp:1619-1620）；null 返回 `INVALID_VALUE` | 标志与通知是两个效果；INVALID_VALUE vs LOCAL_PTR_NULL | 映射发布失败 | 标志写与通知发布的事务性/错误码 |
| D6 | 迟到通知隔离 | Profile 事件（PublishEsimProfileChange/NotifySimSlotsMapping/广播）无请求代次，关闭后迟到通知处理未显式隔离 | 「关闭回调和迟到通知」按约定处理但无代次 | 关闭后迟到通知 | 迟到通知隔离机制 |

## 五、验证证据与执行记录

- 环境与命令：同 P5.1（`list --backend target` 309 例，无 esim/P54 命中）。
- 本卡可编译目标回归测试：**NOT_RUN / BLOCKED**（Target `card/esim/` 根部无生产实现）。
- 产品门禁「eSIM/vSIM/通信共享/EXT 外部调用者」：NOT_RUN。
- Legacy 精确复跑、Both/Oracle、ASan/TSan、原生构建：NOT_RUN（无实现可跑；本卡无代码/GN 改动）。

## 六、共享与边界

- 本卡 `permitted_scope`：`services/multisim/card/esim/`（生产，T3）+ `services/multisim/test/cases/target/migration/p5_4_t01_test.cpp`（测试，T3）。本轮**不写任何生产/测试 C++**，仅在 `test/docs/evidence/` 新增本证据 README。
- `mechanism`：`card/esim/` 根部，复用现有 `SimLocalCardRequests/ProfileRequests/LegacyProfileResult`；其他 Owner 修改归对应目录预算。
- `shared_file_ownership`：`SimSessionRegistry` 归 P2.1-T02；`SimCardCommandKind / 卡请求票` 归 P2.3-T02；共同 Scenario 归 P7.3；根 GN/sources.gni 归 P6.2-T01。
- 本卡 T3 落地时需新增 `p5_4_t01_test.cpp` 并由 P6.2-T01/P7.3 统一注册（本轮不注册）。

## 七、剩余缺口（整卡）

- T3 实现：复用现有 `card/esim/` 对象图 + D1-D6（本卡新增）+ 各来源卡 DECISION_REQUIRED 裁决。
- T4 独立审查：待 T3。
- 产品门禁（eSIM/vSIM/通信共享/EXT 外部调用者）、真机、原生编译、ASan/TSan：NOT_RUN。
- 组件（Host 只读取证）结论：**T1/T2 取证刻画完成**；整卡未闭合（T3/T4 未执行）。
