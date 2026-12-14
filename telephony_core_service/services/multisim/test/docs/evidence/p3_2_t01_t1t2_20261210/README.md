# P3.2-T01 逐键写域与初始化角色字段 — T1/T2 取证刻画（2026-12-10）

HEAD `e171313a945cc386a5dba141de51bbd620348d47`，只读 T1/T2，无生产代码改动。20 个 legacy_source 函数逐一取证 + 回归钉死对照。

## 1. 逐函数取证刻画

| # | 函数 | 输入/校验次序 | 返回/out | 写/部分效果/通知 | 回归钉死 |
| --- | --- | --- | --- | --- | --- |
| 1 | `MultiSimController::GetTargetDefaultSimId(slotId, simId)` (1393) | 共享锁；simId=0 先置；`slotId==REMOVE&&cache空` 或 `slotId!=REMOVE&&!IsValidData` → NO_SIM_CARD；`!IsSimActiveLocked` → NOT_ACTIVE | simId=`localCacheInfo_[slotId].simId`（稠密下标）；SUCCESS | 只读 | 由 Voice/SMS/Data 各 Set 路径间接钉死 |
| 2 | `MultiSimController::SetDefaultVoiceSlotId` (1291) | GetTargetDefaultSimId → 错返；nullptr→LOCAL_PTR_NULL；SetDefaultVoiceCard→INVALID_VALUE→DATABASE_WRITE_FAIL | SUCCESS / 广播失败 PUBLISH_BROADCAST_FAIL | DB 写成功后锁内逐槽 isVoiceCard；锁外 `curSimId==defaultVoiceSimId_` 不广播；否则改 defaultVoiceSimId_ + AnnounceDefaultVoiceSimIdChanged | RealSimPrimary.DefaultVoiceProviderAndNotificationContract / AF2VoiceSms.DefaultVoiceProviderAndNotificationContract |
| 3 | `SimRdbHelper::SetDefaultVoiceCard(simId)` (290) | CreateDataHelper nullptr→INVALID_VALUE | Update 返回 | `values{SIM_ID=simId, CARD_TYPE=VOICE}`，**predicates 为空**，Update(SIM_RDB_DEFAULT_SET_URI) | 由 #2 间接 |
| 4 | `SimRdbHelper::Insert(dataShareHelper, values)` (97) | nullptr→INVALID_VALUE | Insert 返回 | Insert(SIM_RDB_SELECTION, values) | 建行样板间接 |
| 5 | `MultiSimController::SetDefaultSmsSlotId` (1350) | 同 #2 但 isMessageCard/defaultSmsSimId_/AnnounceDefaultSmsSimIdChanged | 同 #2 | 同 #2（SMS 列） | RealSimPrimary.DefaultSmsProviderAndNotificationContract / AF2VoiceSms.DefaultSmsProviderAndNotificationContract |
| 6 | `MultiSimController::GetDefaultSmsSlotId` (1334) | 锁内遍历 isMessageCard==MAIN_CARD && isActive==ACTIVE | 返回 i 或 GetFirstActivedSlotId() | 只读 | 间接 |
| 7 | `SimRdbHelper::SetDefaultMessageCard(simId)` (310) | 同 #3 | Update 返回 | `CARD_TYPE=SMS`，predicates 空 | 间接 |
| 8 | `MultiSimController::SetDefaultCellularDataSlotId` (1417) | **无校验**，直接 SaveDefaultCellularDataSlotIdInfo + HiSysEvent | 恒 SUCCESS | 参数+广播 | RealSimPrimary.IndependentDefaultDataUsesOriginalManagerContract / AF2Data.LiveDualSimSetDefaultDataThroughLegacyEntry |
| 9 | `MultiSimController::GetDefaultCellularDataSlotId` (1412) | 无锁 | `lastCellularDataSlotId_` | 只读 | 同上 |
| 10 | `MultiSimController::SaveDefaultCellularDataSlotIdInfo` (1712) | 无校验 | void | SetParameter(MAIN_CELLULAR_DATA_SLOTID_KEY)+lastCellularDataSlotId_=slotId+SendDefaultCellularDataBroadCast | 同上 |
| 11 | `MultiSimController::SetPrimarySlotId` (1494) | Lease(Business)；slotId==SIM_SLOT_3→NeedSwitchSimCard；isUserSet&&isRilSetPrimarySlotSupport_→WithoutModemReboot；!IsSetPrimarySlotIdAllowed→FAIL；!IsValidData→NO_SIM_CARD；modemId==MODEM_ID_0→SavePrimarySlotIdInfo+SUCCESS；否则 SavePrimaryCardInfo+SendSimChgTypeInfo 后 SetRadioProtocol 失败→ResumePrimaryCardInfo 回滚+Retry；成功→广播+SetDefaultCellularDataSlotId+SetPrimarySlotIdDone | SUCCESS / LOCAL_PTR_NULL（回滚）/ 前置错误 | **先 SavePrimaryCardInfo（写参数）后 SetRadioProtocol，失败回滚 ResumePrimaryCardInfo**；提前 PublishSetPrimaryEvent(false)+SendSimChgTypeInfo | RealSimPrimary.C0CoreToRealManagerAndController / TargetPrimary.C0AssignmentServiceAlreadyPrimary / TargetPrimaryB.C1InlineRepliesFinishWithoutAccessingRetiredRound |
| 12 | `MultiSimController::SavePrimarySlotIdInfo` (1705) | void | void | SavePrimaryCardInfo + SendMainCardBroadCast + SetDefaultCellularDataSlotId（级联默认数据） | 同上 |
| 13 | `MultiSimController::CheckIfNeedSwitchMainSlotId` (1118) | satellite/slotsMapping→延迟重试；!isUserSet&&IsNeedSetTargetPrimarySlotId→return；GetDefaultMainSlotByIccId | void | `Lifecycle()->Submit(shared_from_this(), ..., true)` 异步 SetPrimarySlotId | TargetPrimaryB/C0 间接 |
| 14 | `RadioProtocolController::Init` (32) | Lifecycle Running 检查非 Running 直接 return；telRilManager null→return | void | slotCount_；InitMemberFunc；CleanUpCommunication；逐槽 emplace protocol + RegisterCoreNotify | C0/C1 间接 |
| 15 | `RadioProtocolController::SetRadioProtocol` (104) | 锁；isCommunicating_→false；communicationResponseResult_=false；CleanUpCommunication+ExecuteCheckCommunication；wait_for 通信结束或 WAIT_TIME_LONG_SECOND 超时 | bool communicationResponseResult_ | 同步等待；超时 break 后返回 false（不区分超时/失败） | C1 间接 |
| 16 | `RadioProtocolController::ProcessSetRadioProtocolTimeout` (251) | nullptr→return；sessionId!=sessionId_→return | void | ProcessCommunicationResponse(false)+CleanUpCommunication+sessionId_+++communicationFailed_=true+ExecuteCompleteCommunication | 未独立钉死 |
| 17 | `TelRilBase::CreateTelRilRequest` (47) | 无校验 | shared_ptr TelRilRequest | requestMap_.insert(serialId→request)；handler ApplyRunningLock | 未独立钉死 |
| 18 | `SimManager::SetDsdsMode` (637) | Lease(Business)；锁 | SUCCESS | `dsdsMode_=dsdsMode`（**纯内存赋值，无持久化/通知/校验**） | 未钉死 |
| 19 | `SimManager::SwapM0M2SimCards` (1742) | Lease(Business)；nullptr→LOCAL_PTR_NULL | 转发 multiSimController_->SwapM0M2SimCards | 转发 | 未钉死 |
| 20 | `SimManager::NotifySimSlotsMapping` (1608) | Lease(Read)；!HasSimCardInner→NO_SIM_CARD；null→INVALID_VALUE | 转发 simStateManager_->NotifySimSlotsMapping | `isSimSlotsMapping_[slotId]=true` 先置 | 未钉死 |

## 2. 回归钉死汇总

- 已有 9 条既有用例全过（e171313a）：Voice/SMS/Data/primary 由 RealSimPrimary（legacy）+ AF2VoiceSms/AF2Data/TargetPrimary/TargetPrimaryB（target）钉死（`.host-out/results/sim-550ki8d6/result.json` target 309/309、`.host-out/results/sim-3s9q07f9/result.json` legacy 65/65）。
- **未独立钉死**（gap）：#16 超时通信、#17 TelRil 请求、#18 DsdsMode、#19 SwapM0M2、#20 NotifySimSlotsMapping。这些属 radio/装配/兼容边界，需后续共同 Scenario 或产品取证。

## 3. 本卡新增 DECISION_REQUIRED 待裁决清单（T3 前置输入）

每项列「两边来源+SHA+复现条件」。

1. **GetTargetDefaultSimId 稠密下标**：`localCacheInfo_[slotId].simId` 以 slotId 作稠密数组下标（multi_sim_controller.cpp:1406），与 CD-08「禁止 simId/simId-1 稠密下标」及 Target 稀疏槽位语义冲突。SHA e171313a。复现：稀疏 simId 时槽位下标≠身份。待裁决：Target 用 FindBinding/catalog 定位还是保留稠密槽下标。
2. **SetDefaultVoice/SmsCard predicates 为空**：`SetDefaultVoiceCard`/`SetDefaultMessageCard`（sim_rdb_helper.cpp:290/310）用空 predicates + `values{SIM_ID, CARD_TYPE}` 定位写，而非 `predicates.EqualTo(SIM_ID,...)+values.Put(CARD_TYPE)`。SHA e171313a。待裁决：Target 写域端口的 predicates 是否显式化。
3. **SetPrimarySlotId 部分效果/回滚**：先 `SavePrimaryCardInfo`（写参数+lastPrimarySlotId_）后 SetRadioProtocol，失败才 `ResumePrimaryCardInfo` 回滚（multi_sim_controller.cpp:1524-1529）；且 `SendSimChgTypeInfo` 在回滚前已发。SHA e171313a。待裁决：是否按 CD-05 原子化（参数/广播/设备效果顺序）。
4. **SetRadioProtocol 超时/失败未分离**：`wait_for` 超时 break 后返回初始 false（radio_protocol_controller.cpp:116-119），无法区分「超时未结」vs「通信失败」。SHA e171313a。待裁决：Target 是否分离超时/失败/未结状态（对照迟到回包/CloseReceipt）。
5. **SetDefaultCellularDataSlotId 无校验**：直接写参数（multi_sim_controller.cpp:1417-1422），对比 Voice/SMS 有 GetTargetDefaultSimId 校验。SHA e171313a。待裁决：Legacy 缺陷还是特性，Target 是否保留。
6. **SavePrimarySlotIdInfo 级联默认数据卡**：SavePrimarySlotIdInfo 内部调 SetDefaultCellularDataSlotId（multi_sim_controller.cpp:1705-1709），主卡切换隐式改默认数据卡。SHA e171313a。待裁决：是否保留级联，或分属 Role/Data 独立键。
7. **RadioProtocolController::Init 静默 return**：Lifecycle 非 Running 直接 return 不初始化（radio_protocol_controller.cpp:34）。SHA e171313a。待裁决：Target Stop 后 Init 是否同样静默。
8. **SimManager::SetDsdsMode 纯内存赋值**：无持久化/通知/校验（sim_manager.cpp:637-642）。SHA e171313a。待裁决：dsdsMode 持久化/通知归属（本卡还是其他卡）。
9. **CheckIfNeedSwitchMainSlotId 异步 Submit**：`Lifecycle()->Submit(..., true)` 异步 SetPrimarySlotId（multi_sim_controller.cpp:1131-1151），迟到回包/恢复语义未固定。SHA e171313a。待裁决：Target 恢复/自动换主卡异步+迟到回包处理。
10. **SwapM0M2/NotifySimSlotsMapping 无独立回归**：两函数仅转发，无 dedicated Host 用例。SHA e171313a。待裁决：是否属本卡 T2 范围或交 P2.1-T02/P6.x。

## 4. 结论

T1 取证完成（20/20 函数），T2 回归钉死完成（9 条既有用例全过，5 个函数无独立用例记 gap）。生产代码未改，T3 未启动。产品门禁（Provider 写域/Core/eSIM 键）NOT_RUN。10 条 DECISION_REQUIRED 见 §3。
