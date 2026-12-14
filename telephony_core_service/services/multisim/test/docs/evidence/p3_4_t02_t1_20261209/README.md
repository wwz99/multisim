# P3.4-T02 T1 只读取证（Radio 交接与真设备结束）

- HEAD（实际输入 SHA）：`e171313a945cc386a5dba141de51bbd620348d47`
- 阶段：T1 定向只读取证（status=PLANNED；T2 回归/T3 实现受硬前置 P3.4-T01「原生成员和路由冻结」阻塞，见末尾）
- Owner：Device；Target `services/multisim/device/radio/`（当前目录不存在，target_existing_files 为空）

## 一、Legacy 调用链（SOURCE_CONFIRMED，只读）

### 1. 换卡命令交给无线设备（SetActiveSim → RIL → 接回应答）

- `MultiSimController::SetActiveSim`（multi_sim_controller.cpp:1037）：`!IsValidData(slotId) && !IsEsim(slotId)` → `NO_SIM_CARD`；`GetTargetSimId` 失败或 `curSimId<=0` → `ARGUMENT_INVALID`；`SetActiveCommonSim` 成功后 `TELEPHONY_EXT_WRAPPER.SetActiveSimFunc`（EXT hook）。
- `MultiSimController::SetActiveCommonSim`（:991）：`UpdateActiveSimInProgress(slotId,1)` → 持 `activeSimMutex_` 等待 `isSetPrimarySlotIdInProgress_`（WAIT_REMOTE_TIME_SEC，超时 break）→ `SetActiveSimToRil` 失败返回 `RIL_CMD_FAIL`；`force` 只 `UpdateSubState` 即返回；否则 `UpdataCacheSetActiveState`→`UpdateDBSetActiveResult`→更新 `localCacheInfo_`/`allLocalCacheInfo_`→`UpdateSubState`→`CheckIfNeedSwitchMainSlotId`。
- `MultiSimController::SetActiveSimToRil`（:1201）：`radioProtocolController_` 空检查；持 `radioProtocolController_->ctx_`（静态 mutex）→ `RadioProtocolControllerWait()`（`responseReady_=false`）→ `RadioProtocolController::SetActiveSimToRil`（发 RIL + 10s 超时）→ `while(!RadioProtocolControllerPoll()) cv_.wait(lck)`（等待时释放 ctx_）→ `GetActiveSimToRilResult()==ErrType::NONE`。
- `RadioProtocolController::SetActiveSimToRil`（radio_protocol_controller.cpp:472）：`telRilManager` 空检查；`activeResponse_=1`；`RemoveEvent(MSG_SIM_TIME_OUT_ACTIVE)` + `SendEvent(MSG_SIM_TIME_OUT_ACTIVE, 10s)`；`telRilManager->SetActiveSim(slotId,type,enable,event)`。回包 `ProcessActiveSimToRilResponse`（:493）写 `activeResponse_` 并 `RadioProtocolControllerContinue()`；超时 `ProcessActiveSimTimeOutDone`（:466）同样 `Continue()`。
- 早回：响应在等待前到达（`responseReady_` 先置 false 再发，回包置 true），`Poll()` 立即返回，不丢结果。
- 晚回：10s 超时先 `Continue()` 唤醒等待，结果按 `activeResponse_`（默认 1）返回；迟到回包仅覆盖 `activeResponse_`，不影响已返回结果。

### 2. 主卡协议切换（SetRadioProtocol，三阶段 + 迟到隔离）

- `RadioProtocolController::SetRadioProtocol`（:104）：`if(isCommunicating_) return false`（拒绝重复执行）；`communicationResponseResult_=false`、`CleanUpCommunication()`、`ExecuteCheckCommunication()`（`sessionId_++` + 45s 超时 + 逐槽发 CHECK）；`radioProtocolCv_.wait_for(60s)`；返回 `communicationResponseResult_`。
- `ProcessSetRadioProtocolTimeout`（:251）：`sessionId` 不匹配直接丢弃；匹配则 `ProcessCommunicationResponse(false)`（唤醒等待）+ `sessionId_++`（隔离迟到 CHECK/UPDATE/COMPLETE）+ `ExecuteCompleteCommunication()`（COMPLETE 以 FAIL 发出）。
- 部分提交/终止：CHECK→UPDATE→COMPLETE 按 `communicatingSlotCount_` 归零推进；失败 `communicationFailed_=true` 最终回退 `oldRadioProtocol_` 并发 COMPLETE FAIL。

### 3. 主卡落账与回滚/重试

- `MultiSimController::SetPrimarySlotId`（multi_sim_controller.cpp:1494）：`TelLifecycle Business` 准入；`slotId==SIM_SLOT_3`→`NeedSwitchSimCard`；`isUserSet && isRilSetPrimarySlotSupport_`→`SetPrimarySlotIdWithoutModemReboot`；`!IsSetPrimarySlotIdAllowed()`→FAIL；`!IsValidData`→NO_SIM_CARD；已主卡则只 `SavePrimarySlotIdInfo`+重置重试；否则「改协议前保存」旧参数（失败回滚）→`SetRadioProtocol` 失败→`ResumePrimaryCardInfo`+`RetrySetPrimarySlotId`；成功→`SendMainCardBroadCast`+`SetDefaultCellularDataSlotId`+`SetPrimarySlotIdDone`。重试 `RetrySetPrimarySlotId` 按 `setPrimarySlotRemainCount_[slotId]` 递减调度。

### 4. 其它入口

- `SimManager::SetDsdsMode`（sim_manager.cpp:637）：Business 准入，`mtx_` 下写 `dsdsMode_`。
- `SimManager::NotifySimSlotsMapping`（:1608）：Read 准入，`HasSimCardInner`→NO_SIM_CARD，空指针→INVALID_VALUE，置 `isSimSlotsMapping_[slotId]=true` 后委托 `simStateManager_[slotId]->NotifySimSlotsMapping`。
- `SimManager::SwapM0M2SimCards`（:1742）：Business 准入，空指针→LOCAL_PTR_NULL，委托 `multiSimController_->SwapM0M2SimCards`。
- `StkManager::SendTerminalResponseCmd`（stk_manager.cpp:63）：`stkController_` 空→LOCAL_PTR_NULL；`USER_CONFIRM` 走 `TELEPHONY_EXT_WRAPPER.sendEvent_` 并返回 SUCCESS；否则 `stkController_->SendTerminalResponseCmd`。
- `TelRilBase::CreateTelRilRequest`（tel_ril_base.cpp:47）：`GetNextSerialId`（INT32_MAX 回绕）→ `requestMap_` 插入 + `ApplyRunningLock`；`FindTelRilRequest`（:74）按 serial 查/减锁/erase，未知 serial 记 "Unexpected ack" 返回 null。

## 二、Target 对应与证据矛盾

- Target 目录 `services/multisim/device/radio/` 当前不存在（P3.4-T01 未实现）。机制「`device/radio/`，复用 `device/resource/`」；共享接线：`SimResourceBarrier/SimResourceRadioRuntime` 由 P2.2-T02 集成（P2.2-T01/T02 已 T4 通过）。
- 现有可复用对象图：`role_assignment/primary/radio_execution_port.h`（`SimRadioExecutionPort`/`SimRadioPlatformPort`/`SimRadioSubmitDisposition`）、`device/resource/`（`SimResourceBarrier`/`SimResourceRadioRuntime`）。
- 证据矛盾：无（Legacy 只读一致；Target 尚未实现）。

## 三、阻塞与结论

- **T2 建回归 BLOCKED**：`services/multisim/device/radio/` Target 未实现，硬前置 P3.4-T01（原生成员和路由冻结）status=PLANNED 未闭合。`MigrationP34T02.PreservesCharacterizedBehavior` 需先有 `device/radio` 生产代码才能刻画，本卡不提前实现（T3 属后续任务）。
- 本轮可分离取证：既有 `TargetPrimaryB.C1InlineRepliesFinishWithoutAccessingRetiredRound`（device/resource 的早回/晚回刻画）精确复跑 PASS，见 `.host-out/results/sim-6lpdx56o/result.json`。
- 产品门禁 `RIL/HDI 真实路由和复用` NOT_RUN（无产品树/真机）。
- Legacy 可观察结果已固定：SetActiveSim 早回/晚回/10s 超时、SetRadioProtocol 45s 超时 sessionId 隔离迟到、SetPrimarySlotId 失败回滚+重试、拒绝重复执行（`isCommunicating_`/`UpdateActiveSimInProgress`）。
