# P6.1-T01 启动发布、部分就绪与额外槽 — T1/T2 取证

- 实际输入 SHA：`e171313a945cc386a5dba141de51bbd620348d47`
- 后端：Target Host（`sim_test_target_host`）+ Legacy Host（`sim_primary_slot_entry_test`/`sim_primary_slot_real_test`）
- 阶段结论：**组件（Host）范围 T1/T2 取证；T3/T4 不执行**。产品门禁 Core/SA/共享 RIL/实际销毁 NOT_RUN。

## 一、25 函数取证刻画（T1 只读）

| # | 函数 | 输入/校验次序 | 返回/out | 关键行为（写入/部分效果/通知/重试/迟到/关闭） |
| --- | --- | --- | --- | --- |
| 1 | CoreService::Init @ core_service.cpp:92 | CommonEventHub Init→CMI SetCommonEventHubObj→TelRilManager OnInit→SetTelRilMangerObj→EsimManager→SimManager OnInit→SetSimManager→Ims Init→NetworkSearchManager OnInit→CMI OnInit | bool | 失败即 return false；成功后外部再 NotifyCoreServiceReady（CORE_SERVICE_READY CES + GET_TELEPHONY_STATE 订阅权限）。 |
| 2 | SimManager::OnInit @ sim_manager.cpp:70 | Lease Registration→slotCount_=slotCount→InitMultiSimObject→InitSingleSimObject | bool | InitMultiSimObject 校验 `slotCount<0 或 >SIM_SLOT_COUNT_MD+1` 越界 return；resize 各 manager；逐槽 InitBaseManager+Sms/ADN/STK Init+Submit RefreshSimState。 |
| 3 | SimManager::InitBaseManager @ sim_manager.cpp:140 | `slotId<0 或 >=simStateManager_.size()` 越界 return | void | 建 SimStateManager/SimFileManager/SimAccountManager 并各自 Init+SetOperatorConfigHisysevent。 |
| 4 | SimManager::InitTelExtraModule @ sim_manager.cpp:122 | Lease→`slotId!=SIM_SLOT_2` return TELEPHONY_ERROR→已初始化 return SUCCESS | int32_t | 仅槽2；InitBaseManager + AddExtraManagers(Controller/Monitor)。 |
| 5 | CoreManagerInner::OnInit @ core_manager_inner.cpp:40 | 三个 shared_ptr | void | 仅赋值 networkSearchManager_/simManager_/telRilManager_ + isInitAllObj_=true。 |
| 6 | CoreService::OnStop @ core_service.cpp:144 | 无 | void | state_=NOT_START、registerToService_=false、Ims UnInit、networkSearch DeInit、telRil DeInit、EXT DeInit。 |
| 7 | CoreServiceSim::WaitForAcceptedCallsDrained @ core_service_sim.cpp:65 | timeout | bool | `admissionChanged_.wait_for(lock, timeout, acceptedCalls_==0)`。 |
| 8 | SimManager::Stop @ sim_manager.cpp:1807 | 无 | bool | 75s BeginStop；SealWhenIdle(无 HasPendingPrimaryContinuation)；JoinOwnedWork；逐 manager Shutdown 取 &&；任一 false return false；全真后 reset/clear + FinishStop(true)。 |
| 9 | MultiSimMonitor::Shutdown @ multi_sim_monitor.cpp:916 | 无 | bool | shutdown_.Run：StopEvents→UnRegisterSimNotify→StopRebootWatcher→UnSubscribeListeners→observerHandler RemoveAll→listSimAccountCallbackRecord_.clear→清 manager 引用。 |
| 10 | SimStateHandle::GetSimCardData @ sim_state_handle.cpp:640 | event param/object | void | `sequence>0 && sequence<appliedStatus_` 丢弃；`isInSenseSwitchPhase_` 丢弃；param==nullptr && response==nullptr 丢弃；param 非空置 modemInitDone=true；response 非空且 `VSIM_MODEM_COUNT!=DUAL_SLOT_COUNT` return（SkyTone 卡错位）。 |
| 11 | MultiSimMonitor::InitData @ multi_sim_monitor.cpp:324 | slotId | void | 无效槽 return；isSimAccountLoaded_ return；controller_ null return；`GetSimState()<=NOT_PRESENT`（eSIM 停用）return；controller_->InitData 失败按 initDataRemainCount_ 排重试；成功置 loaded + NotifySimAccountChanged + NotifyObserver(RADIO_SIM_ACCOUNT_LOADED) + ReportEventToChr。 |
| 12 | CoreServiceStub::OnGetRealSimCount @ core_service_stub.cpp:2003 | data/reply parcel | int32_t | GetRealSimCount()→WriteInt32；写失败 ERR_FLATTEN_OBJECT。 |
| 13 | CoreService::GetRealSimCount @ core_service.cpp:1175 | 无 | int32_t | 直接委派 coreServiceSim_->GetRealSimCount()。 |
| 14 | CoreServiceSim::GetRealSimCount @ core_service_sim.cpp:1656 | 无 | int32_t | simManager_->GetRealSimCount()；`==SLOT_3_INDEX 且 !IsMultiSimsCapabilitySupported(SLOT_3_INDEX)` 裁为 SLOT_3_INDEX-1。 |
| 15 | CoreServiceSim::GetSimState @ core_service_sim.cpp:149 | slotId, callback | int32_t | simManager_/callback null→LOCAL_PTR_NULL；!IsMultiSimsCapabilitySupported(slotId)→SLOTID_INVALID；AsyncSimGeneralExecute 内 simManager->GetSimState 后 callback Transfer 写 ret+simState。 |
| 16 | MultiSimController::GetSimAccountInfo @ multi_sim_controller.cpp:1220 | slotId, denied, info | int32_t | !IsValidData→NO_SIM_CARD；越界→SLOTID_INVALID；iccId 空→LOAD_FAILED；`!denied` 才填 showNumber/iccId（敏感裁剪）；始终填 slotIndex/simId/isActive/showName/isEsim/simLabelIndex。 |
| 17 | SimManager::GetRealSimCount @ sim_manager.cpp:1735 | 无 | int32_t | Lease Read→SIM_SLOT_COUNT_REAL→TELEPHONY_EXT_WRAPPER.GetRealSimCountExt。 |
| 18 | SimManager::IsValidSlotId @ sim_manager.cpp:1374 | slotId | bool | `slotId<SLOT_ID_ZERO 或 >=slotCount_` false。 |
| 19 | SimManager::GetMaxSimCount @ sim_manager.cpp:1720 | 无 | int32_t | Lease Read→SIM_SLOT_COUNT>0 返回；否则 isDistributedCommunicationConnected_() → DC_MAX_SLOT_COUNT；否则 SIM_SLOT_COUNT。 |
| 20 | MultiSimMonitor::InitListener @ multi_sim_monitor.cpp:483 | 无 | void | Lease Registration；samgrProxy/statusChangeListener_ null return；SubscribeSystemAbility(COMMON_EVENT_SERVICE_ID / TELEPHONY_STATE_REGISTRY_SYS_ABILITY_ID)；CheckOpcNeedUpdata(false)。 |
| 21 | MultiSimMonitor::SubscribeDataShareReady @ multi_sim_monitor.cpp:548 | 无 | void | dataShareSubscriber_ 已订阅 return；注册 DATA_SHARE_READY CES；SendEvent(RETRY_RESET_OPKEY_CONFIG, RETRY_TIME)。 |
| 22 | MultiSimMonitor::OnDataShareReady @ multi_sim_monitor.cpp:573 | userId | void | isDataShareReady_=true；`lastUserId_!=-1 或 userId!=-1` 才 CheckDataShareError/CheckSimNotifyRegister/CheckSimPresentWhenReboot。 |
| 23 | SimStateTracker::ProcessSimRecordLoad @ sim_state_tracker.cpp:53 | event | void | `slotId!=slotId_` return；SetMatchSimStateTracker(SIM_RECORDS_LOADED)；`IS_BLOCK_LOAD_OPERATORCONFIG==true` 置 SIM_RECORDS_LOADED_TRIGGER_BLOCKED return；operatorConfigLoader_ null return；SetMatchSimReason；IsNeedUpdateCarrierConfig() 选 STATE_PARA_UPDATE/STATE_PARA_LOADED。 |
| 24/25 | TelephonyDataHelper::CreateSimHelper @ telephony_data_helper.cpp:53/63 | waitTime（可选） | shared_ptr<DataShareHelper> | 两个重载均 CreateDataHelper(SIM_URI, "", [waitTime])；默认重载传 ""，显式重载传 waitTime。 |

## 二、本卡新增 DECISION_REQUIRED 待裁决清单

| 编号 | 语义分歧/边界歧义 | Legacy 侧 | Target 侧 | 复现/裁决条件 |
| --- | --- | --- | --- | --- |
| D1 | eSIM 停用不初始化账户的阈值 | multi_sim_monitor.cpp:341 `GetSimState() <= SIM_STATE_NOT_PRESENT` 即 return（阈值含 NOT_PRESENT） | card/runtime 观察以 `state >= READY` 为 LOADED 判据 | 阈值是否含 NOT_PRESENT/ABSENT 需裁决；复现：eSIM profile disable 后 InitData 是否跳过 |
| D2 | GetSimCardData 迟到序号/SenseSwitch 过滤映射 | sim_state_handle.cpp:641 `sequence>0 && sequence<appliedStatus_` 丢弃；:647 `isInSenseSwitchPhase_` 丢弃 | SessionRegistry 用 source sequence + session generation 过滤 | `appliedStatus_`/SenseSwitch 与 target 代次/epoch 的等价映射需裁决；复现：SenseSwitch 期间或旧序号卡状态回包 |
| D3 | 槽3可见性裁剪 | core_service_sim.cpp:1663 `==SLOT_3_INDEX && !IsMultiSimsCapabilitySupported(SLOT_3_INDEX)` 裁为 2 | RealSimCountQuery/SlotCatalog 的 caller visibility（ThirdSlotVisibilityFollowsCaller） | 能力不支持 vs 调用者可见 的优先级/等价需裁决；复现：无槽3能力时 GetRealSimCount |
| D4 | GetSimAccountInfo 敏感字段裁剪 | multi_sim_controller.cpp:1238 `!denied` 才填 showNumber/iccId | account view 的 simLabel_/simIccid_ 裁剪字段集 | denied 是否还裁剪其它字段需裁决；复现：denied=true 查询账户 |
| D5 | 分布式通信最大卡数 | sim_manager.cpp:1726 `isDistributedCommunicationConnected_()` → DC_MAX_SLOT_COUNT | SlotCatalog 是否有等价分布式远端端点维度 | DC 增容是否纳入 Target SlotCatalog 需裁决 |
| D6 | OnDataShareReady 触发条件 | multi_sim_monitor.cpp:576 `lastUserId_!=-1 || userId!=-1` | 无等价（产品 DataShare 接线） | 该条件边界（首启动 lastUserId_=-1 且 userId=-1 时不触发）需裁决；复现：首次 DataShare ready |
| D7 | SimManager::Stop 75s 与 SealWhenIdle 谓词 | sim_manager.cpp:1809 BeginStop(75s)；:1814 SealWhenIdle(无 HasPendingPrimaryContinuation) | SimModule::StopAcceptingAndDrain + DrainResult | 75s 预算与 Primary 续接谓词在 Target 的对应需裁决；复现：Stop 期间在途 Primary |
| D8 | CreateSimHelper 双重载 waitTime 语义 | telephony_data_helper.cpp:53 默认 ""；:63 显式 waitTime | 无（DataShare 平台桥） | 默认/显式 waitTime 是否同一契约需裁决 |

## 三、回归钉死（T2，本轮执行）

| 用例 | 后端 | 结果 | 报告 |
| --- | --- | --- | --- |
| AF2Module.FactoryPublishesRealTopologyAndRunsC0 | target | PASS(full_pass) | .host-out/results/sim-nh1c7rkj/result.json |
| AF2Reload.LaterAttemptAndStopPreventAnInFlightReadFromPublishing | target | PASS(full_pass) | 同上 |
| TargetRealSimCount.ThirdSlotVisibilityFollowsCaller | target | PASS(full_pass) | 同上 |
| AF2Data.AuthorizationPrecedesMissingCardAndMissingBinding | target | PASS(full_pass) | 同上 |
| PrimaryEntry.ThirdSlotVisibilityFollowsCaller | legacy | PASS | .host-out/results/sim-e66yimly/result.json |
| SIM-GET-REAL-COUNT-CALLER-VISIBILITY（both oracle） | both | PASS | .host-out/results/sim-orn5ld2w/result.json |

## 四、剩余缺口

- 产品门禁 Core/SA/共享 RIL/实际销毁：NOT_RUN。
- T3 实现（Target 生产接线/写权切换）：不执行。
- 新增 T2 回归用例 `MigrationP61T01.PreservesCharacterizedBehavior`：见 `test/cases/target/migration/p6_1_t01_test.cpp`（本轮补）。
