# P3.3-T01 B/C1 阶段成功与恢复 — T1/T2 取证刻画（2026-12-10）

HEAD `e171313a945cc386a5dba141de51bbd620348d47`，只读 T1/T2，无生产代码改动。legacy_source 10 函数是 P3.2-T01 的 20 函数子集，逐函数取证刻画复用 [p3_2_t01_t1t2_20261210](../../../test/docs/evidence/p3_2_t01_t1t2_20261210/README.md)。本卡补 P3.3-T01 焦点：B/C1 阶段、CHECK/UPDATE/COMPLETE 偏序、旧迟到回包不完成新轮。

## 1. B/C1 阶段成功与恢复（SetPrimarySlotId，multi_sim_controller.cpp:1494）

| 分支 | 条件 | 语义 |
| --- | --- | --- |
| 三槽特殊 | `slotId == SIM_SLOT_3` | → `NeedSwitchSimCard(SIM_SLOT_3)` |
| C1 免重启 | `isUserSet && isRilSetPrimarySlotSupport_` | → `SetPrimarySlotIdWithoutModemReboot(slotId)`（RIL 免 modem 重启） |
| 已主卡 | `GetRadioProtocolModemId(slotId)==MODEM_ID_0` | → `SavePrimarySlotIdInfo` + SUCCESS |
| B 换 modem | 否则 | `SavePrimaryCardInfo`（写参数）+ `PublishSetPrimaryEvent(false)` + `SendSimChgTypeInfo` → `SetRadioProtocol(slotId)`；失败 `ResumePrimaryCardInfo` 回滚 + `SetPrimarySlotIdDone` + `RetrySetPrimarySlotId` → LOCAL_PTR_NULL；成功 `SendMainCardBroadCast` + `SetDefaultCellularDataSlotId` + `SetPrimarySlotIdDone` |

## 2. CHECK/UPDATE/COMPLETE 偏序（RadioProtocolController，radio_protocol_controller.cpp）

- `ExecuteCheckCommunication`(:268-275)：`sessionId_++` + `isCommunicating_=true` + `SendEvent(RADIO_SIM_SET_RADIO_PROTOCOL_TIMEOUT, sessionId_, COMMUNICATION_TIMEOUT)` + BuildRadioProtocolForCommunication(CHECK) + SendRadioProtocolEvent(CHECK)。
- `ExecuteUpdateCommunication`(:277-284)：BuildRadioProtocolForCommunication(UPDATE) + SendRadioProtocolEvent(UPDATE)。
- `ProcessSetRadioProtocolTimeout`(:251-263)：`sessionId != sessionId_` → 丢弃；否则 `ProcessCommunicationResponse(false)` + CleanUpCommunication + `sessionId_++` + `communicationFailed_=true` + ExecuteCompleteCommunication。
- `SetRadioProtocol`(:104-119)：锁内 isCommunicating_ 则 false；`communicationResponseResult_=false`；ExecuteCheckCommunication；wait_for 通信结束或 WAIT_TIME_LONG_SECOND 超时 break 后返回 `communicationResponseResult_`。

## 3. 原写票/迟到收据/恢复

- 原写票：`RetrySetPrimarySlotId`(:1549-1555) `setPrimarySlotRemainCount_[slotId]` 递减 + `SendEvent(SET_PRIMARY_SLOT_RETRY_EVENT, slotId, DELAY_TIME)`。
- 迟到收据：`ProcessSetRadioProtocolTimeout` sessionId 代次丢弃旧代次；`SetRadioProtocol` 超时未结与通信失败同返 false。
- 恢复：`ResumePrimaryCardInfo`(:1585-1597) 用旧参数回滚 PRIMARY_SLOTID/MAIN_CARD_ICCID 与 lastPrimarySlotId_。
- 异步触发：`CheckIfNeedSwitchMainSlotId`(:1131-1151) `Lifecycle()->Submit(shared_from_this(), ..., true)`。

## 4. 回归钉死

既有 3 条用例全过（e171313a）：`RealSimPrimary.C0CoreToRealManagerAndController`（legacy）、`TargetPrimary.C0AssignmentServiceAlreadyPrimary`（target C0）、`TargetPrimaryB.C1InlineRepliesFinishWithoutAccessingRetiredRound`（target C1）。**B 阶段（modem reboot SetRadioProtocol）与 CHECK/UPDATE/COMPLETE 偏序、旧迟到回包不完成新轮无 dedicated 用例**（gap）。

## 5. 本卡新增 DECISION_REQUIRED 待裁决清单

1. **B vs C1 设备效果拆分**：B 路径 SetRadioProtocol（换 modem）与 C1 路径 SetPrimarySlotIdWithoutModemReboot（免重启）设备效果不同。SHA e171313a。复现：isRilSetPrimarySlotSupport_ 开/关决定分支。待裁决：B/C1 如何映射 Device 执行阶段（P3.4）。
2. **CHECK/UPDATE/COMPLETE 偏序映射**：RadioProtocolController 用回调事件驱动 CHECK→UPDATE→COMPLETE，sessionId_ 代次关联。SHA e171313a。待裁决：Target 阶段状态机（AdmitTransitionWithRoleWriteSet/AcceptTransitionPhase）如何承接。
3. **旧迟到回包不完成新轮**：`ProcessSetRadioProtocolTimeout` `sessionId != sessionId_` 丢弃（radio_protocol_controller.cpp:255-258）。SHA e171313a。待裁决：Target 用 Request/CloseReceipt 还是 sessionId 代次。
4. **B 路径回滚部分效果**：先 SavePrimaryCardInfo（写参数）后 SetRadioProtocol 失败 ResumePrimaryCardInfo 回滚，但 SendSimChgTypeInfo 已提前发（multi_sim_controller.cpp:1522-1529）。SHA e171313a。待裁决：是否按 CD-05 原子化。
5. **RetrySetPrimarySlotId 重试责任**：槽位计数 + DELAY_TIME 定时重试（multi_sim_controller.cpp:1549-1555）。SHA e171313a。待裁决：重试归 Role Assignment 还是 Device，迟到回包只结原票。
6. **SetDsdsMode/SwapM0M2/NotifySimSlotsMapping 无独立回归**：纯内存赋值/转发。SHA e171313a。待裁决：是否属本卡 T2 范围或交装配/兼容。

## 6. 结论

T1 取证完成（10 函数复用 T01 刻画 + B/C1/CHECK/UPDATE/COMPLETE/迟到收据焦点），T2 回归钉死（3 条既有用例全过；B 阶段与偏序/迟到收据无 dedicated 用例记 gap）。生产代码未改，T3 未启动。产品实际成员/设备效果/COMPLETE 门禁 NOT_RUN。6 条 DECISION_REQUIRED 见 §5。
