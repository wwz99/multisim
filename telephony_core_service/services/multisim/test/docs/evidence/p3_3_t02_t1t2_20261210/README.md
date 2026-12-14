# P3.3-T02 DSDS/M0/M2 与厂商换槽 — T1/T2 取证刻画（2026-12-10）

HEAD `e171313a945cc386a5dba141de51bbd620348d47`，只读 T1/T2，无生产代码改动。legacy_source 10 函数与 P3.3-T01 完全相同，逐函数取证刻画复用 [p3_2_t01_t1t2_20261210](../../../test/docs/evidence/p3_2_t01_t1t2_20261210/README.md) 与 [p3_3_t01_t1t2_20261210](../../../test/docs/evidence/p3_3_t01_t1t2_20261210/README.md)。本卡补 P3.3-T02 焦点：DSDS/M0/M2 厂商换槽、旧通知/参数恢复、真实设备稳定、沿旧策略重试。

## 1. DSDS/M0/M2 厂商换槽焦点

| 焦点 | 源码证据 | 语义 |
| --- | --- | --- |
| DSDS 模式 | `SimManager::SetDsdsMode`(sim_manager.cpp:637-642) `dsdsMode_=dsdsMode`（Lease Business + 锁，纯内存赋值） | DSDS 模式仅内存，无持久化/通知/校验 |
| M0/M2 换槽 | `SimManager::SwapM0M2SimCards`(sim_manager.cpp:1742-1748) Lease Business + nullptr→LOCAL_PTR_NULL + 转发 `multiSimController_->SwapM0M2SimCards(slotId)` | 仅转发；实际 M0/M2 交换在 MultiSimController 同名函数（不在本卡 10 函数清单） |
| 厂商换槽 | `SimManager::NotifySimSlotsMapping`(sim_manager.cpp:1608-1617) Lease Read + `!HasSimCardInner`→NO_SIM_CARD + null→INVALID_VALUE + `isSimSlotsMapping_[slotId]=true` 先置 + 转发 `simStateManager_->NotifySimSlotsMapping` | 厂商换槽映射事实先置，再通知状态管理器 |
| 主卡切换拓扑 | `SetPrimarySlotId`(multi_sim_controller.cpp:1494) `slotId==SIM_SLOT_3`→NeedSwitchSimCard；`IsSetPrimarySlotIdAllowed`(:1465-1477) 检查 VSIM_MODEM_COUNT/vSIM | 三槽/VSIM 拓扑分支 |

## 2. 旧通知/参数恢复 + 真实设备稳定 + 沿旧策略重试

| 焦点 | 源码证据 | 语义 |
| --- | --- | --- |
| 参数恢复 | `ResumePrimaryCardInfo`(:1585-1597) 用旧 PRIMARY_SLOTID/MAIN_CARD_ICCID 回滚 lastPrimarySlotId_；`SetPrimarySlotId`(:1522-1529) 先 SavePrimaryCardInfo + SendSimChgTypeInfo 后失败回滚 | 旧参数回滚，但 SendSimChgTypeInfo 旧通知已提前发 |
| 设备稳定 | `SetRadioProtocol`(:104-119) 同步 wait_for 通信结束或超时；`ProcessSetRadioProtocolTimeout`(:251-263) sessionId 代次 + communicationFailed_ | 设备稳定 = 通信结束；超时/失败未分离 |
| 沿旧策略重试 | `RetrySetPrimarySlotId`(:1549-1555) `setPrimarySlotRemainCount_[slotId]` 递减 + DELAY_TIME 定时；`CheckIfNeedSwitchMainSlotId`(:1131-1151) 异步 Submit 捕获原 slotId | 重试沿原 slotId 策略，计数上限 |
| 旧迟到回包 | `ProcessSetRadioProtocolTimeout` `sessionId != sessionId_` → 丢弃 | 旧代次迟到回包不完成新轮 |

## 3. 回归钉死

既有 3 条用例全过（e171313a）：C0/C1。DSDS 模式、M0/M2 交换、厂商换槽（NotifySimSlotsMapping）无 dedicated 用例；M0/M2 交换实际逻辑（MultiSimController::SwapM0M2SimCards）不在本卡 10 函数清单，属 gap。

## 4. 本卡新增 DECISION_REQUIRED 待裁决清单

1. **DSDS 模式持久化/通知**：`SetDsdsMode` 纯内存赋值无持久化/通知（sim_manager.cpp:640）。SHA e171313a。待裁决：dsdsMode 是否需持久化，影响产品拓扑判断的语义。
2. **M0/M2 交换实际语义**：SimManager::SwapM0M2SimCards 仅转发（sim_manager.cpp:1746），实际交换在 MultiSimController::SwapM0M2SimCards（不在清单）。SHA e171313a。待裁决：M0/M2 交换的设备效果/写权是否属本卡还是交 Device/装配。
3. **厂商换槽映射事实归属**：`isSimSlotsMapping_[slotId]=true` 先置（sim_manager.cpp:1616），无回退/复位入口。SHA e171313a。待裁决：厂商换槽映射事实归属 Card 还是 Role，复位时机。
4. **旧通知/参数恢复原子性**：SendSimChgTypeInfo 提前发，失败才 ResumePrimaryCardInfo 回滚参数（multi_sim_controller.cpp:1522-1529）。SHA e171313a。待裁决：是否按 CD-05 原子化（旧通知/参数/设备效果顺序）。
5. **真实设备稳定判定**：SetRadioProtocol 超时/失败同返 false（radio_protocol_controller.cpp:116-119）。SHA e171313a。待裁决：设备稳定（超时未结/通信失败/真实结束）分离。
6. **沿旧策略重试上限**：RetrySetPrimarySlotId 槽位计数 RETRY_TIMES 上限 + DELAY_TIME（multi_sim_controller.cpp:1549-1555）。SHA e171313a。待裁决：重试是否沿旧策略、迟到回包只结原票。

## 5. 结论

T1 取证完成（10 函数复用刻画 + DSDS/M0/M2/厂商换槽/旧通知恢复/设备稳定/重试焦点），T2 回归钉死（3 条既有用例全过；DSDS/M0/M2/厂商换槽无 dedicated 用例记 gap）。生产代码未改，T3 未启动。产品实际成员/设备效果/COMPLETE 门禁 NOT_RUN。6 条 DECISION_REQUIRED 见 §4。
