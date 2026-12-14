# SIM 迁移 legacy_source 全量 → 归属 task 映射表

- 生成时间：2026-12-09 15:20:45
- 基线 HEAD：`e171313a945cc386a5dba141de51bbd620348d47`
- 目的：核对 6 个本轮挂测 task 的 `legacy_source` 全集，逐函数标注「归属哪个 task 迁移」，确认无遗漏。

> 图例：**本轮已迁** = 本轮补全已落 target；**归属 Px.x-Txx** = 该函数由对应下游 task 迁移；**组件已存在** = target 生产组件先前已迁、本轮仅验证；**归属下游 task（跨任务）** = 明确交其他 task（如 SetShowNumberToDB→P1.4）。

## P6.4-T01 — 通知与回调死亡

- target_directory: `services/multisim/infrastructure/compatibility/events`

| legacy 函数 | 位置 | 归属 task | 本轮状态 |
|---|---|---|---|
| `SimManager::RegisterCoreNotify` | `services/sim/src/sim_manager.cpp:1306` | P6.3-T02 | 归属 P6.3-T02 |
| `SimStateHandle::ProcessIccCardState` | `services/sim/src/sim_state_handle.cpp:404` | P2.1-T01/P2.1-T02/P2.7-T01/P6.3-T02 | 归属 P2.1-T01/P2.1-T02/P2.7-T01 |
| `SimFileManager::Init` | `services/sim/src/sim_file_manager.cpp:60` | P2.1-T01/P2.1-T02/P2.5-T01/P2.5-T02/P2.6-T01/P2.6-T02/P2.6-T03/P2.6-T04/P2.7-T01/P4.5-T01/P4.5-T02/P6.3-T02 | 归属 P2.1-T01/P2.1-T02/P2.5-T01 |
| `MultiSimMonitor::InitData` | `services/sim/src/multi_sim_monitor.cpp:324` | P1.1-T03/P1.2-T01/P1.2-T02/P6.1-T01/P6.1-T02/P6.3-T02/P6.4-T02 | 归属 P1.1-T03/P1.2-T01/P1.2-T02 |
| `CoreManagerInner::OnInit` | `frameworks/native/src/core_manager_inner.cpp:40` | P6.1-T01/P6.1-T02/P6.2-T01/P6.3-T02 | 归属 P6.1-T01/P6.1-T02/P6.2-T01 |
| `MultiSimMonitor::RegisterSimAccountCallback` | `services/sim/src/multi_sim_monitor.cpp:725` | — | **本轮已迁** |
| `MultiSimMonitor::UnregisterSimAccountCallback` | `services/sim/src/multi_sim_monitor.cpp:764` | — | **本轮已迁** |
| `MultiSimMonitor::NotifySimAccountChanged` | `services/sim/src/multi_sim_monitor.cpp:800` | P1.1-T02/P2.1-T02 | **本轮已迁** |
| `StkController::ProcessEvent` | `services/sim/src/stk_controller.cpp:276` | P4.3-T01/P4.3-T02 | 归属 P4.3-T01/P4.3-T02 |
| `StkController::OnSendRilSessionEnd` | `services/sim/src/stk_controller.cpp:373` | P4.3-T01/P4.3-T02 | 归属 P4.3-T01/P4.3-T02 |
| `StkController::OnIccStateChanged` | `services/sim/src/stk_controller.cpp:344` | P4.3-T01/P4.3-T02 | 归属 P4.3-T01/P4.3-T02 |
| `EsimManager::PublishEsimProfileChange` | `services/sim/src/esim_manager.cpp:419` | P5.2-T01/P5.2-T02/P5.3-T01/P5.3-T02/P5.4-T01/P5.4-T02 | 归属 P5.2-T01/P5.2-T02/P5.3-T01 |
| `EsimManager::PublishEsimProfileChange` | `services/sim/src/esim_manager.cpp:634` | P5.2-T01/P5.2-T02/P5.3-T01/P5.3-T02/P5.4-T01/P5.4-T02 | 归属 P5.2-T01/P5.2-T02/P5.3-T01 |
| `EsimController::ProcessCommandMessage` | `services/sim/src/esim_controller.cpp:68` | P5.2-T01/P5.2-T02/P5.3-T01/P5.3-T02/P5.4-T01/P5.4-T02 | 归属 P5.2-T01/P5.2-T02/P5.3-T01 |
| `File` | (legacy_entry) | — | 见备注（消费者/工具） |
| `Handle` | (legacy_entry) | — | 见备注（消费者/工具） |
| `Monitor` | (legacy_entry) | — | 见备注（消费者/工具） |
| `Register` | (legacy_entry) | — | 见备注（消费者/工具） |
| `EsimController` | (legacy_entry) | — | 见备注（消费者/工具） |

## P2.2-T01 — 硬件资源键与组申请

- target_directory: `services/multisim/device/resource`

| legacy 函数 | 位置 | 归属 task | 本轮状态 |
|---|---|---|---|
| `RadioProtocolController::SetRadioProtocol` | `services/sim/src/radio_protocol_controller.cpp:104` | P2.2-T02/P3.2-T01/P3.2-T02/P3.3-T01/P3.3-T02/P3.4-T01/P3.4-T02 | 组件已存在（本轮验证） |
| `RadioProtocolController::Init` | `services/sim/src/radio_protocol_controller.cpp:32` | P2.2-T02/P3.1-T01/P3.1-T02/P3.2-T01/P3.2-T02/P3.3-T01/P3.3-T02/P3.4-T01/P3.4-T02 | 组件已存在（本轮验证） |
| `RadioProtocolController::ProcessSetRadioProtocolTimeout` | `services/sim/src/radio_protocol_controller.cpp:251` | P2.2-T02/P2.7-T01/P3.2-T01/P3.2-T02/P3.3-T01/P3.3-T02/P3.4-T01/P3.4-T02/P6.5-T01 | 组件已存在（本轮验证） |
| `TelRilBase::CreateTelRilRequest` | `services/tel_ril/src/tel_ril_base.cpp:47` | P2.2-T02/P2.3-T01/P2.3-T02/P2.5-T01/P2.5-T02/P2.7-T01/P3.2-T01/P3.2-T02/P3.3-T01/P3.3-T02/P3.4-T01/P3.4-T02/P5.1-T01/P5.1-T02/P5.4-T01/P5.4-T02/P6.5-T01 | 组件已存在（本轮验证） |
| `EsimFile::ObtainChannelSuccessExclusive` | `services/sim/src/esim_file.cpp:77` | P2.2-T02/P5.1-T01/P5.1-T02/P5.2-T01/P5.2-T02/P5.4-T01/P5.4-T02 | 组件已存在（本轮验证） |
| `EsimFile::ObtainChannelSuccessAllowSameAidReuse` | `services/sim/src/esim_file.cpp:107` | P2.2-T02/P5.1-T01/P5.1-T02/P5.4-T01/P5.4-T02 | 组件已存在（本轮验证） |
| `EsimFile::ProcessEsimOpenChannelDone` | `services/sim/src/esim_file.cpp:391` | P2.2-T02/P5.1-T01/P5.1-T02/P5.4-T01/P5.4-T02 | 组件已存在（本轮验证） |
| `EsimFile::SyncCloseChannel` | `services/sim/src/esim_file.cpp:134` | P2.2-T02/P5.1-T01/P5.1-T02/P5.4-T01/P5.4-T02 | 组件已存在（本轮验证） |
| `EsimFile::SendApduData` | `services/sim/src/esim_file.cpp:1608` | P2.2-T02/P5.1-T01/P5.1-T02/P5.4-T01/P5.4-T02 | 组件已存在（本轮验证） |
| `SimStateHandle::ProcessEvent` | `services/sim/src/sim_state_handle.cpp:850` | P2.2-T02/P2.3-T01/P2.3-T02/P2.7-T01/P6.4-T02/P6.5-T01 | 组件已存在（本轮验证） |
| `SimStateManager::UnlockPin` | `services/sim/src/sim_state_manager.cpp:199` | P2.1-T01/P2.2-T02/P2.3-T01/P2.3-T02/P2.7-T01/P6.5-T01 | 组件已存在（本轮验证） |
| `Get` | (legacy_entry) | — | 组件已存在（本轮验证） |
| `Process` | (legacy_entry) | — | 组件已存在（本轮验证） |
| `Communication` | (legacy_entry) | — | 组件已存在（本轮验证） |
| `TelRilBase` | (legacy_entry) | — | 组件已存在（本轮验证） |
| `Map` | (legacy_entry) | — | 组件已存在（本轮验证） |
| `SimStateHandle` | (legacy_entry) | — | 组件已存在（本轮验证） |
| `Manager` | (legacy_entry) | — | 组件已存在（本轮验证） |
| `RadioProtocolController` | (legacy_entry) | — | 组件已存在（本轮验证） |

## P2.2-T02 — 结束、隔离及资源复用

- target_directory: `services/multisim/device/resource`

| legacy 函数 | 位置 | 归属 task | 本轮状态 |
|---|---|---|---|
| `RadioProtocolController::SetRadioProtocol` | `services/sim/src/radio_protocol_controller.cpp:104` | P2.2-T01/P3.2-T01/P3.2-T02/P3.3-T01/P3.3-T02/P3.4-T01/P3.4-T02 | 组件已存在（本轮验证） |
| `RadioProtocolController::Init` | `services/sim/src/radio_protocol_controller.cpp:32` | P2.2-T01/P3.1-T01/P3.1-T02/P3.2-T01/P3.2-T02/P3.3-T01/P3.3-T02/P3.4-T01/P3.4-T02 | 组件已存在（本轮验证） |
| `RadioProtocolController::ProcessSetRadioProtocolTimeout` | `services/sim/src/radio_protocol_controller.cpp:251` | P2.2-T01/P2.7-T01/P3.2-T01/P3.2-T02/P3.3-T01/P3.3-T02/P3.4-T01/P3.4-T02/P6.5-T01 | 组件已存在（本轮验证） |
| `TelRilBase::CreateTelRilRequest` | `services/tel_ril/src/tel_ril_base.cpp:47` | P2.2-T01/P2.3-T01/P2.3-T02/P2.5-T01/P2.5-T02/P2.7-T01/P3.2-T01/P3.2-T02/P3.3-T01/P3.3-T02/P3.4-T01/P3.4-T02/P5.1-T01/P5.1-T02/P5.4-T01/P5.4-T02/P6.5-T01 | 组件已存在（本轮验证） |
| `EsimFile::ObtainChannelSuccessExclusive` | `services/sim/src/esim_file.cpp:77` | P2.2-T01/P5.1-T01/P5.1-T02/P5.2-T01/P5.2-T02/P5.4-T01/P5.4-T02 | 组件已存在（本轮验证） |
| `EsimFile::ObtainChannelSuccessAllowSameAidReuse` | `services/sim/src/esim_file.cpp:107` | P2.2-T01/P5.1-T01/P5.1-T02/P5.4-T01/P5.4-T02 | 组件已存在（本轮验证） |
| `EsimFile::ProcessEsimOpenChannelDone` | `services/sim/src/esim_file.cpp:391` | P2.2-T01/P5.1-T01/P5.1-T02/P5.4-T01/P5.4-T02 | 组件已存在（本轮验证） |
| `EsimFile::SyncCloseChannel` | `services/sim/src/esim_file.cpp:134` | P2.2-T01/P5.1-T01/P5.1-T02/P5.4-T01/P5.4-T02 | 组件已存在（本轮验证） |
| `EsimFile::SendApduData` | `services/sim/src/esim_file.cpp:1608` | P2.2-T01/P5.1-T01/P5.1-T02/P5.4-T01/P5.4-T02 | 组件已存在（本轮验证） |
| `SimStateHandle::ProcessEvent` | `services/sim/src/sim_state_handle.cpp:850` | P2.2-T01/P2.3-T01/P2.3-T02/P2.7-T01/P6.4-T02/P6.5-T01 | 组件已存在（本轮验证） |
| `SimStateManager::UnlockPin` | `services/sim/src/sim_state_manager.cpp:199` | P2.1-T01/P2.2-T01/P2.3-T01/P2.3-T02/P2.7-T01/P6.5-T01 | 组件已存在（本轮验证） |
| `Get` | (legacy_entry) | — | 组件已存在（本轮验证） |
| `Process` | (legacy_entry) | — | 组件已存在（本轮验证） |
| `Communication` | (legacy_entry) | — | 组件已存在（本轮验证） |
| `TelRilBase` | (legacy_entry) | — | 组件已存在（本轮验证） |
| `Map` | (legacy_entry) | — | 组件已存在（本轮验证） |
| `SimStateHandle` | (legacy_entry) | — | 组件已存在（本轮验证） |
| `Manager` | (legacy_entry) | — | 组件已存在（本轮验证） |
| `RadioProtocolController` | (legacy_entry) | — | 组件已存在（本轮验证） |

## P1.1-T02 — 单字段 Store CRUD

- target_directory: `services/multisim/account`

| legacy 函数 | 位置 | 归属 task | 本轮状态 |
|---|---|---|---|
| `SimRdbHelper::InsertData` | `services/sim/src/sim_rdb_helper.cpp:350` | P1.1-T03 | **本轮已迁** |
| `SimRdbHelper::QueryDataByIccId` | `services/sim/src/sim_rdb_helper.cpp:430` | P1.1-T03 | **本轮已迁** |
| `SimRdbHelper::UpdateDataBySimId` | `services/sim/src/sim_rdb_helper.cpp:526` | P1.1-T03 | **本轮已迁** |
| `SimRdbHelper::ForgetAllData` | `services/sim/src/sim_rdb_helper.cpp:557` | P1.1-T03/P2.1-T02 | **本轮已迁** |
| `SimRdbHelper::ForgetAllData` | `services/sim/src/sim_rdb_helper.cpp:600` | P1.1-T03/P2.1-T02 | **本轮已迁** |
| `SimRdbHelper::Insert` | `services/sim/src/sim_rdb_helper.cpp:97` | P1.1-T03/P1.2-T01/P1.2-T02/P1.3-T01/P1.3-T02/P1.4-T01/P1.4-T02/P3.2-T01/P3.2-T02/P3.5-T01/P3.5-T02/P4.4-T01/P4.4-T02 | **本轮已迁** |
| `TelephonyDataHelper::CreateSimHelper` | `services/sim/src/telephony_data_helper.cpp:53` | P1.1-T03/P6.1-T01/P6.1-T02/P6.4-T02 | **本轮已迁** |
| `TelephonyDataHelper::CreateSimHelper` | `services/sim/src/telephony_data_helper.cpp:63` | P1.1-T03/P6.1-T01/P6.1-T02/P6.4-T02 | **本轮已迁** |
| `MultiSimController::GetShowNumber` | `services/sim/src/multi_sim_controller.cpp:1731` | P1.1-T01/P1.3-T01/P1.3-T02/P1.4-T01/P1.4-T02 | **本轮已迁** |
| `MultiSimController::SetShowNumber` | `services/sim/src/multi_sim_controller.cpp:1768` | P1.3-T01/P1.3-T02/P1.4-T01/P1.4-T02 | **本轮已迁** |
| `MultiSimController::SetShowNumberToDB` | `services/sim/src/multi_sim_controller.cpp:1785` | P1.1-T01/P1.3-T01/P1.3-T02/P1.4-T01/P1.4-T02 | 归属下游 task（跨任务） |
| `MultiSimController::SetShowName` | `services/sim/src/multi_sim_controller.cpp:1836` | P1.1-T01/P1.3-T01/P1.3-T02/P1.4-T01/P1.4-T02 | **本轮已迁** |
| `MultiSimController::GetSimTelephoneNumber` | `services/sim/src/multi_sim_controller.cpp:1872` | P1.3-T01/P1.3-T02/P1.4-T01/P1.4-T02 | **本轮已迁** |
| `SimFile::UpdateMsisdnNumber` | `services/sim/src/sim_file.cpp:149` | P1.3-T01/P1.3-T02/P1.4-T01/P1.4-T02 | **本轮已迁** |
| `MultiSimController::SetSimLabelIndex` | `services/sim/src/multi_sim_controller.cpp:598` | P1.2-T01/P1.2-T02/P1.3-T01/P1.3-T02/P2.1-T01/P2.1-T02 | **本轮已迁** |
| `MultiSimController::InsertEsimData` | `services/sim/src/multi_sim_controller.cpp:550` | P1.2-T01/P1.2-T02/P1.3-T01/P1.3-T02/P2.1-T01/P2.1-T02 | 归属下游 task（跨任务） |
| `MultiSimController::UpdateSimPresent` | `services/sim/src/multi_sim_controller.cpp:2191` | P1.2-T01/P1.2-T02/P1.3-T01/P1.3-T02/P2.1-T01/P2.1-T02 | **本轮已迁** |
| `MultiSimController::IsEsim` | `services/sim/src/multi_sim_controller.cpp:2181` | P1.2-T01/P1.2-T02/P1.3-T01/P1.3-T02/P2.1-T01/P2.1-T02 | **本轮已迁** |
| `SimManager::NotifySimSlotsMapping` | `services/sim/src/sim_manager.cpp:1608` | P1.2-T01/P1.2-T02/P1.3-T01/P1.3-T02/P2.1-T01/P2.1-T02/P3.1-T01/P3.1-T02/P3.2-T01/P3.2-T02/P3.3-T01/P3.3-T02/P3.4-T01/P3.4-T02/P5.4-T01/P5.4-T02/P6.3-T02 | 归属下游 task（跨任务） |
| `MultiSimController::InitData` | `services/sim/src/multi_sim_controller.cpp:235` | P1.1-T01/P1.1-T03/P1.2-T01/P1.2-T02/P1.3-T01/P1.3-T02/P2.1-T01/P2.1-T02 | **本轮已迁** |
| `MultiSimController::GetSimAccountInfo` | `services/sim/src/multi_sim_controller.cpp:1220` | P1.1-T01/P1.1-T03/P1.2-T01/P1.2-T02/P1.3-T01/P1.3-T02/P2.1-T01/P2.1-T02/P6.1-T01/P6.1-T02/P6.3-T01/P6.3-T02/P6.6-T01 | **本轮已迁** |
| `SimStateManager::NotifySimSlotsMapping` | `services/sim/src/sim_state_manager.cpp:632` | P1.2-T01/P1.2-T02/P1.3-T01/P1.3-T02/P2.1-T01/P2.1-T02 | 归属下游 task（跨任务） |
| `SimStateHandle::SetIccCardState` | `services/sim/src/sim_state_handle.cpp:1206` | P1.2-T01/P1.2-T02/P1.3-T01/P1.3-T02/P2.1-T01/P2.1-T02 | 归属下游 task（跨任务） |
| `CoreServiceProxy::SetShowName` | `frameworks/native/src/core_service_proxy.cpp:1380` | — | **本轮已迁** |
| `CoreServiceClient::SetShowName` | `frameworks/native/src/core_service_client.cpp:765` | — | **本轮已迁** |
| `CoreManagerInner::SetShowName` | `frameworks/native/src/core_manager_inner.cpp:2062` | — | **本轮已迁** |
| `CoreServiceStub::OnSetShowName` | `services/core/src/core_service_stub.cpp:1270` | — | 见备注（消费者/工具） |
| `CoreService::SetShowName` | `services/core/src/core_service.cpp:630` | — | **本轮已迁** |
| `CoreServiceSim::SetShowName` | `services/core/src/core_service_sim.cpp:633` | — | **本轮已迁** |
| `SimManager::SetShowName` | `services/sim/src/sim_manager.cpp:501` | — | **本轮已迁** |
| `MultiSimController::GetTargetSimId` | `services/sim/src/multi_sim_controller.cpp:1270` | P1.1-T01/P1.2-T01/P1.2-T02/P6.3-T02/P6.6-T01 | **本轮已迁** |
| `MultiSimMonitor::NotifySimAccountChanged` | `services/sim/src/multi_sim_monitor.cpp:800` | P2.1-T02/P6.4-T01 | 归属 P2.1-T02/P6.4-T01 |
| `MultiSimController::InitIccId` | `services/sim/src/multi_sim_controller.cpp:425` | P1.1-T03/P1.2-T01/P1.2-T02 | **本轮已迁** |
| `MultiSimController::UpdateDataByIccId` | `services/sim/src/multi_sim_controller.cpp:474` | P1.1-T03/P1.2-T01/P1.2-T02 | **本轮已迁** |
| `MultiSimController::InsertData` | `services/sim/src/multi_sim_controller.cpp:526` | P1.1-T03/P1.2-T01/P1.2-T02 | **本轮已迁** |
| `SimRdbHelper::Update` | `services/sim/src/sim_rdb_helper.cpp:120` | — | **本轮已迁** |
| `SimRdbHelper::UpdateDataByIccId` | `services/sim/src/sim_rdb_helper.cpp:541` | — | **本轮已迁** |
| `SimRdbHelper::ClearData` | `services/sim/src/sim_rdb_helper.cpp:700` | — | **本轮已迁** |
| `SimManager::SetSimLabelIndexByIccId` | `services/sim/src/sim_manager.cpp:1589` | — | **本轮已迁** |
| `MultiSimController::SetSimLabelIndexByIccId` | `services/sim/src/multi_sim_controller.cpp:616` | — | **本轮已迁** |
| `MultiSimController::SortAllCache` | `services/sim/src/multi_sim_controller.cpp:826` | P1.1-T01 | **本轮已迁** |
| `CardFileDetectManager::SaveCardFileDetectData` | `services/sim/src/card_file_detect_manager.cpp:127` | P1.2-T01/P1.2-T02/P4.5-T01/P4.5-T02 | 归属下游 task（跨任务） |
| `CoreServiceSim` | (legacy_entry) | — | 见备注（消费者/工具） |
| `CoreServiceStub` | (legacy_entry) | — | 见备注（消费者/工具） |
| `CoreManagerInner` | (legacy_entry) | — | 见备注（消费者/工具） |
| `SimManager` | (legacy_entry) | — | 见备注（消费者/工具） |
| `MultiSimController` | (legacy_entry) | — | 见备注（消费者/工具） |
| `Delete` | (legacy_entry) | — | 见备注（消费者/工具） |
| `P1` | (legacy_entry) | — | 见备注（消费者/工具） |

## P1.1-T01 — GetSlotId/GetSimId/GetTargetSimId 与历史查询

- target_directory: `services/multisim/account`

| legacy 函数 | 位置 | 归属 task | 本轮状态 |
|---|---|---|---|
| `CoreServiceStub::OnGetSlotId` | `services/core/src/core_service_stub.cpp:820` | P1.2-T01/P1.2-T02/P6.3-T02/P6.6-T01 | **本轮已迁** |
| `CoreServiceSim::GetSlotId` | `services/core/src/core_service_sim.cpp:347` | P1.2-T01/P1.2-T02/P6.3-T02/P6.6-T01 | **本轮已迁** |
| `SimManager::GetSlotId` | `services/sim/src/sim_manager.cpp:691` | P1.2-T01/P1.2-T02/P6.3-T02/P6.6-T01 | **本轮已迁** |
| `MultiSimController::GetSlotId` | `services/sim/src/multi_sim_controller.cpp:897` | P1.2-T01/P1.2-T02/P6.3-T02/P6.6-T01 | **本轮已迁** |
| `MultiSimController::GetSimId` | `services/sim/src/multi_sim_controller.cpp:915` | P1.2-T01/P1.2-T02/P6.3-T02/P6.6-T01 | **本轮已迁** |
| `MultiSimController::GetTargetSimId` | `services/sim/src/multi_sim_controller.cpp:1270` | P1.1-T02/P1.2-T01/P1.2-T02/P6.3-T02/P6.6-T01 | **本轮已迁** |
| `MultiSimController::GetSimAccountInfo` | `services/sim/src/multi_sim_controller.cpp:1220` | P1.1-T02/P1.1-T03/P1.2-T01/P1.2-T02/P1.3-T01/P1.3-T02/P2.1-T01/P2.1-T02/P6.1-T01/P6.1-T02/P6.3-T01/P6.3-T02/P6.6-T01 | **本轮已迁** |
| `MultiSimController::GetListFromDataBase` | `services/sim/src/multi_sim_controller.cpp:742` | P1.1-T03/P1.2-T01/P1.2-T02 | **本轮已迁** |
| `MultiSimController::GetAllListFromDataBase` | `services/sim/src/multi_sim_controller.cpp:768` | P1.1-T03/P1.2-T01/P1.2-T02 | **本轮已迁** |
| `MultiSimController::SortCache` | `services/sim/src/multi_sim_controller.cpp:795` | P1.1-T03/P1.2-T01/P1.2-T02 | **本轮已迁** |
| `MultiSimController::ForgetAllData` | `services/sim/src/multi_sim_controller.cpp:136` | P1.1-T03/P1.2-T01/P1.2-T02/P2.1-T02 | **本轮已迁** |
| `MultiSimController::ForgetAllData` | `services/sim/src/multi_sim_controller.cpp:151` | P1.1-T03/P1.2-T01/P1.2-T02/P2.1-T02 | **本轮已迁** |
| `MultiSimController::InitData` | `services/sim/src/multi_sim_controller.cpp:235` | P1.1-T02/P1.1-T03/P1.2-T01/P1.2-T02/P1.3-T01/P1.3-T02/P2.1-T01/P2.1-T02 | **本轮已迁** |
| `MultiSimMonitor::RefreshData` | `services/sim/src/multi_sim_monitor.cpp:388` | P1.1-T03/P1.2-T01/P1.2-T02/P2.1-T02 | **本轮已迁** |
| `MultiSimController::SortAllCache` | `services/sim/src/multi_sim_controller.cpp:826` | P1.1-T02 | **本轮已迁** |
| `CoreServiceProxy::GetSlotId` | `frameworks/native/src/core_service_proxy.cpp:909` | — | **本轮已迁** |
| `CoreServiceProxy::GetSimId` | `frameworks/native/src/core_service_proxy.cpp:936` | — | **本轮已迁** |
| `CoreServiceStub::OnGetSimId` | `services/core/src/core_service_stub.cpp:832` | — | **本轮已迁** |
| `CoreService::GetSlotId` | `services/core/src/core_service.cpp:533` | — | **本轮已迁** |
| `CoreService::GetSimId` | `services/core/src/core_service.cpp:538` | — | **本轮已迁** |
| `CoreServiceSim::GetSimId` | `services/core/src/core_service_sim.cpp:356` | — | **本轮已迁** |
| `SimManager::GetSimAccountInfo` | `services/sim/src/sim_manager.cpp:405` | — | **本轮已迁** |
| `SimManager::GetSimId` | `services/sim/src/sim_manager.cpp:708` | — | **本轮已迁** |
| `MultiSimController::IsValidData` | `services/sim/src/multi_sim_controller.cpp:854` | — | **本轮已迁** |
| `CoreManagerInner::GetSimId` | `frameworks/native/src/core_manager_inner.cpp:2276` | — | **本轮已迁** |
| `MultiSimController::SetActiveSim` | `services/sim/src/multi_sim_controller.cpp:1037` | P3.1-T01/P3.1-T02/P3.4-T01/P3.4-T02 | 归属下游 task（跨任务） |
| `MultiSimController::SetActiveSimSatellite` | `services/sim/src/multi_sim_controller.cpp:1056` | P3.1-T01/P3.1-T02/P3.4-T01/P3.4-T02 | 归属下游 task（跨任务） |
| `MultiSimController::GetShowNumber` | `services/sim/src/multi_sim_controller.cpp:1731` | P1.1-T02/P1.3-T01/P1.3-T02/P1.4-T01/P1.4-T02 | 归属 P1.1-T02/P1.3-T01/P1.3-T02 |
| `MultiSimController::SetShowNumberToDB` | `services/sim/src/multi_sim_controller.cpp:1785` | P1.1-T02/P1.3-T01/P1.3-T02/P1.4-T01/P1.4-T02 | 归属下游 task（跨任务） |
| `MultiSimController::SetShowName` | `services/sim/src/multi_sim_controller.cpp:1836` | P1.1-T02/P1.3-T01/P1.3-T02/P1.4-T01/P1.4-T02 | 归属 P1.1-T02/P1.3-T01/P1.3-T02 |
| `CoreServiceStub::OnGetAllSimAccountInfoList` | `services/core/src/core_service_stub.cpp:1929` | — | **本轮已迁** |
| `CoreService::GetAllSimAccountInfoList` | `services/core/src/core_service.cpp:1140` | — | **本轮已迁** |
| `CoreServiceSim::GetAllSimAccountInfoList` | `services/core/src/core_service_sim.cpp:1604` | — | **本轮已迁** |
| `SimManager::GetAllSimAccountInfoList` | `services/sim/src/sim_manager.cpp:1623` | — | **本轮已迁** |
| `MultiSimController::GetAllSimAccountInfoList` | `services/sim/src/multi_sim_controller.cpp:2005` | — | **本轮已迁** |
| `MultiSimController::GetActiveSimAccountInfoList` | `services/sim/src/multi_sim_controller.cpp:1985` | — | **本轮已迁** |
| `SimRdbHelper::QueryAllData` | `services/sim/src/sim_rdb_helper.cpp:465` | — | **本轮已迁** |
| `SimRdbHelper::QueryAllValidData` | `services/sim/src/sim_rdb_helper.cpp:492` | — | **本轮已迁** |
| `CoreServiceSim` | (legacy_entry) | — | 见备注（消费者/工具） |
| `SimManager` | (legacy_entry) | — | 见备注（消费者/工具） |

## P2.4-T01 — GSM/CPHS/号码纯解码

- target_directory: `services/multisim/card/records/codec`

| legacy 函数 | 位置 | 归属 task | 本轮状态 |
|---|---|---|---|
| `SIMUtils::Cphs7bitDecodeChar` | `services/sim/src/sim_utils.cpp:212` | P2.4-T02 | **本轮已迁** |
| `SIMUtils::Cphs7bitConvertToString` | `services/sim/src/sim_utils.cpp:234` | P2.4-T02/P2.5-T01/P2.5-T02/P2.6-T04/P4.5-T01/P4.5-T02 | **本轮已迁** |
| `SimFile::ProcessGetSpnCphsDone` | `services/sim/src/sim_file.cpp:1591` | P2.4-T02/P2.5-T01/P2.5-T02/P2.6-T04/P4.5-T01/P4.5-T02 | 归属 P2.4-T02/P2.5-T01/P2.5-T02 |
| `SimFile::ProcessGetSpnShortCphsDone` | `services/sim/src/sim_file.cpp:1610` | P2.4-T02/P2.5-T01/P2.5-T02/P2.6-T04/P4.5-T01/P4.5-T02 | 归属 P2.4-T02/P2.5-T01/P2.5-T02 |
| `SimFileParse::ParseSpn` | `services/sim/src/sim_file_parse.cpp:30` | P2.4-T02/P2.5-T01/P2.5-T02/P2.6-T04/P4.5-T01/P4.5-T02 | **本轮已迁** |
| `EsimFile::ProcessAuthenticateServer` | `services/sim/src/esim_file.cpp:3036` | P2.4-T02/P5.3-T01/P5.3-T02/P5.4-T01/P5.4-T02 | 归属 P2.4-T02/P5.3-T01/P5.3-T02 |
| `EsimFile::ProcessLoadBoundProfilePackage` | `services/sim/src/esim_file.cpp:2114` | P2.4-T02/P5.3-T01/P5.3-T02/P5.4-T01/P5.4-T02 | 归属 P2.4-T02/P5.3-T01/P5.3-T02 |
| `SimFileParse` | (legacy_entry) | — | 见备注（消费者/工具） |
| `SimCharDecode` | (legacy_entry) | — | **本轮已迁**（→ `Gsm7bitDecode`） |
| `SimNumberDecode` | (legacy_entry) | — | **本轮已迁**（→ `NumberDecode`） |
| `SIMUtils` | (legacy_entry) | — | 见备注（消费者/工具） |

## 归属 task 索引（切片外/跨任务函数的下游 owner）

| 下游 task | 标题 | 认领的本轮 6 卡函数 |
|---|---|---|
| P1.1-T03 | 身份未知的原票恢复 | `MultiSimController::ForgetAllData`, `MultiSimController::GetAllListFromDataBase`, `MultiSimController::GetListFromDataBase`, `MultiSimController::GetSimAccountInfo`, `MultiSimController::InitData`, `MultiSimController::InitIccId`, `MultiSimController::InsertData`, `MultiSimController::SortCache`, `MultiSimController::UpdateDataByIccId`, `MultiSimMonitor::InitData`, `MultiSimMonitor::RefreshData`, `SimRdbHelper::ForgetAllData`, `SimRdbHelper::Insert`, `SimRdbHelper::InsertData`, `SimRdbHelper::QueryDataByIccId`, `SimRdbHelper::UpdateDataBySimId`, `TelephonyDataHelper::CreateSimHelper` |
| P1.2-T01 | 探测与缺卡投影 | `CardFileDetectManager::SaveCardFileDetectData`, `CoreServiceSim::GetSlotId`, `CoreServiceStub::OnGetSlotId`, `MultiSimController::ForgetAllData`, `MultiSimController::GetAllListFromDataBase`, `MultiSimController::GetListFromDataBase`, `MultiSimController::GetSimAccountInfo`, `MultiSimController::GetSimId`, `MultiSimController::GetSlotId`, `MultiSimController::GetTargetSimId`, `MultiSimController::InitData`, `MultiSimController::InitIccId`, `MultiSimController::InsertData`, `MultiSimController::InsertEsimData`, `MultiSimController::IsEsim`, `MultiSimController::SetSimLabelIndex`, `MultiSimController::SortCache`, `MultiSimController::UpdateDataByIccId`, `MultiSimController::UpdateSimPresent`, `MultiSimMonitor::InitData`, `MultiSimMonitor::RefreshData`, `SimManager::GetSlotId`, `SimManager::NotifySimSlotsMapping`, `SimRdbHelper::Insert`, `SimStateHandle::SetIccCardState`, `SimStateManager::NotifySimSlotsMapping` |
| P1.2-T02 | 当前/历史 Reload 原子接纳 | `CardFileDetectManager::SaveCardFileDetectData`, `CoreServiceSim::GetSlotId`, `CoreServiceStub::OnGetSlotId`, `MultiSimController::ForgetAllData`, `MultiSimController::GetAllListFromDataBase`, `MultiSimController::GetListFromDataBase`, `MultiSimController::GetSimAccountInfo`, `MultiSimController::GetSimId`, `MultiSimController::GetSlotId`, `MultiSimController::GetTargetSimId`, `MultiSimController::InitData`, `MultiSimController::InitIccId`, `MultiSimController::InsertData`, `MultiSimController::InsertEsimData`, `MultiSimController::IsEsim`, `MultiSimController::SetSimLabelIndex`, `MultiSimController::SortCache`, `MultiSimController::UpdateDataByIccId`, `MultiSimController::UpdateSimPresent`, `MultiSimMonitor::InitData`, `MultiSimMonitor::RefreshData`, `SimManager::GetSlotId`, `SimManager::NotifySimSlotsMapping`, `SimRdbHelper::Insert`, `SimStateHandle::SetIccCardState`, `SimStateManager::NotifySimSlotsMapping` |
| P1.3-T01 | 在位、历史标签和 eSIM 资料 | `MultiSimController::GetShowNumber`, `MultiSimController::GetSimAccountInfo`, `MultiSimController::GetSimTelephoneNumber`, `MultiSimController::InitData`, `MultiSimController::InsertEsimData`, `MultiSimController::IsEsim`, `MultiSimController::SetShowName`, `MultiSimController::SetShowNumber`, `MultiSimController::SetShowNumberToDB`, `MultiSimController::SetSimLabelIndex`, `MultiSimController::UpdateSimPresent`, `SimFile::UpdateMsisdnNumber`, `SimManager::NotifySimSlotsMapping`, `SimRdbHelper::Insert`, `SimStateHandle::SetIccCardState`, `SimStateManager::NotifySimSlotsMapping` |
| P1.3-T02 | IMS 偏好接口回归 | `MultiSimController::GetShowNumber`, `MultiSimController::GetSimAccountInfo`, `MultiSimController::GetSimTelephoneNumber`, `MultiSimController::InitData`, `MultiSimController::InsertEsimData`, `MultiSimController::IsEsim`, `MultiSimController::SetShowName`, `MultiSimController::SetShowNumber`, `MultiSimController::SetShowNumberToDB`, `MultiSimController::SetSimLabelIndex`, `MultiSimController::UpdateSimPresent`, `SimFile::UpdateMsisdnNumber`, `SimManager::NotifySimSlotsMapping`, `SimRdbHelper::Insert`, `SimStateHandle::SetIccCardState`, `SimStateManager::NotifySimSlotsMapping` |
| P1.4-T01 | 初始化号码与顺序回退 | `MultiSimController::GetShowNumber`, `MultiSimController::GetSimTelephoneNumber`, `MultiSimController::SetShowName`, `MultiSimController::SetShowNumber`, `MultiSimController::SetShowNumberToDB`, `SimFile::UpdateMsisdnNumber`, `SimRdbHelper::Insert` |
| P1.4-T02 | 后台号码回写 | `MultiSimController::GetShowNumber`, `MultiSimController::GetSimTelephoneNumber`, `MultiSimController::SetShowName`, `MultiSimController::SetShowNumber`, `MultiSimController::SetShowNumberToDB`, `SimFile::UpdateMsisdnNumber`, `SimRdbHelper::Insert` |
| P2.1-T01 | 卡状态、锁因与卡型查询 | `MultiSimController::GetSimAccountInfo`, `MultiSimController::InitData`, `MultiSimController::InsertEsimData`, `MultiSimController::IsEsim`, `MultiSimController::SetSimLabelIndex`, `MultiSimController::UpdateSimPresent`, `SimFileManager::Init`, `SimManager::NotifySimSlotsMapping`, `SimStateHandle::ProcessIccCardState`, `SimStateHandle::SetIccCardState`, `SimStateManager::NotifySimSlotsMapping`, `SimStateManager::UnlockPin` |
| P2.1-T02 | 可信拔卡与映射代次 | `MultiSimController::ForgetAllData`, `MultiSimController::GetSimAccountInfo`, `MultiSimController::InitData`, `MultiSimController::InsertEsimData`, `MultiSimController::IsEsim`, `MultiSimController::SetSimLabelIndex`, `MultiSimController::UpdateSimPresent`, `MultiSimMonitor::NotifySimAccountChanged`, `MultiSimMonitor::RefreshData`, `SimFileManager::Init`, `SimManager::NotifySimSlotsMapping`, `SimRdbHelper::ForgetAllData`, `SimStateHandle::ProcessIccCardState`, `SimStateHandle::SetIccCardState`, `SimStateManager::NotifySimSlotsMapping` |
| P2.3-T01 | PIN2/PUK2 与改 PIN/锁状态 | `SimStateHandle::ProcessEvent`, `SimStateManager::UnlockPin`, `TelRilBase::CreateTelRilRequest` |
| P2.3-T02 | 个性化锁、认证及 SIM IO | `SimStateHandle::ProcessEvent`, `SimStateManager::UnlockPin`, `TelRilBase::CreateTelRilRequest` |
| P2.4-T02 | PLMN/TLV/ASN.1 纯解析 | `EsimFile::ProcessAuthenticateServer`, `EsimFile::ProcessLoadBoundProfilePackage`, `SIMUtils::Cphs7bitConvertToString`, `SIMUtils::Cphs7bitDecodeChar`, `SimFile::ProcessGetSpnCphsDone`, `SimFile::ProcessGetSpnShortCphsDone`, `SimFileParse::ParseSpn` |
| P2.5-T01 | 卡型/AID 与透明 EF | `SIMUtils::Cphs7bitConvertToString`, `SimFile::ProcessGetSpnCphsDone`, `SimFile::ProcessGetSpnShortCphsDone`, `SimFileManager::Init`, `SimFileParse::ParseSpn`, `TelRilBase::CreateTelRilRequest` |
| P2.5-T02 | 线性 EF 读写 | `SIMUtils::Cphs7bitConvertToString`, `SimFile::ProcessGetSpnCphsDone`, `SimFile::ProcessGetSpnShortCphsDone`, `SimFileManager::Init`, `SimFileParse::ParseSpn`, `TelRilBase::CreateTelRilRequest` |
| P2.6-T01 | READY、锁定加载和 Refresh | `SimFileManager::Init` |
| P2.6-T02 | RIL IMSI 重取与记录输出 | `SimFileManager::Init` |
| P2.6-T03 | 卡侧语音邮箱、计数和呼转 | `SimFileManager::Init` |
| P2.6-T04 | CPHS/SPN/EONS 视图 | `SIMUtils::Cphs7bitConvertToString`, `SimFile::ProcessGetSpnCphsDone`, `SimFile::ProcessGetSpnShortCphsDone`, `SimFileManager::Init`, `SimFileParse::ParseSpn` |
| P2.7-T01 | 逐消费者移除废弃接缝 | `RadioProtocolController::ProcessSetRadioProtocolTimeout`, `SimFileManager::Init`, `SimStateHandle::ProcessEvent`, `SimStateHandle::ProcessIccCardState`, `SimStateManager::UnlockPin`, `TelRilBase::CreateTelRilRequest` |
| P3.1-T01 | 普通激活与 force | `MultiSimController::SetActiveSim`, `MultiSimController::SetActiveSimSatellite`, `RadioProtocolController::Init`, `SimManager::NotifySimSlotsMapping` |
| P3.1-T02 | 卫星/厂商与失败恢复 | `MultiSimController::SetActiveSim`, `MultiSimController::SetActiveSimSatellite`, `RadioProtocolController::Init`, `SimManager::NotifySimSlotsMapping` |
| P3.2-T01 | 逐键写域与初始化角色字段 | `RadioProtocolController::Init`, `RadioProtocolController::ProcessSetRadioProtocolTimeout`, `RadioProtocolController::SetRadioProtocol`, `SimManager::NotifySimSlotsMapping`, `SimRdbHelper::Insert`, `TelRilBase::CreateTelRilRequest` |
| P3.2-T02 | Core/eSIM 同偏好冲突 | `RadioProtocolController::Init`, `RadioProtocolController::ProcessSetRadioProtocolTimeout`, `RadioProtocolController::SetRadioProtocol`, `SimManager::NotifySimSlotsMapping`, `SimRdbHelper::Insert`, `TelRilBase::CreateTelRilRequest` |
| P3.3-T01 | B/C1 阶段成功与恢复 | `RadioProtocolController::Init`, `RadioProtocolController::ProcessSetRadioProtocolTimeout`, `RadioProtocolController::SetRadioProtocol`, `SimManager::NotifySimSlotsMapping`, `TelRilBase::CreateTelRilRequest` |
| P3.3-T02 | DSDS/M0/M2 与厂商换槽 | `RadioProtocolController::Init`, `RadioProtocolController::ProcessSetRadioProtocolTimeout`, `RadioProtocolController::SetRadioProtocol`, `SimManager::NotifySimSlotsMapping`, `TelRilBase::CreateTelRilRequest` |
| P3.4-T01 | 原生成员和路由冻结 | `MultiSimController::SetActiveSim`, `MultiSimController::SetActiveSimSatellite`, `RadioProtocolController::Init`, `RadioProtocolController::ProcessSetRadioProtocolTimeout`, `RadioProtocolController::SetRadioProtocol`, `SimManager::NotifySimSlotsMapping`, `TelRilBase::CreateTelRilRequest` |
| P3.4-T02 | Radio 交接与真设备结束 | `MultiSimController::SetActiveSim`, `MultiSimController::SetActiveSimSatellite`, `RadioProtocolController::Init`, `RadioProtocolController::ProcessSetRadioProtocolTimeout`, `RadioProtocolController::SetRadioProtocol`, `SimManager::NotifySimSlotsMapping`, `TelRilBase::CreateTelRilRequest` |
| P3.5-T01 | Voice/SMS 清除及回退 | `SimRdbHelper::Insert` |
| P3.5-T02 | Data 初始化恢复与通知 | `SimRdbHelper::Insert` |
| P4.3-T01 | Envelope、Terminal Response、Call Setup | `StkController::OnIccStateChanged`, `StkController::OnSendRilSessionEnd`, `StkController::ProcessEvent` |
| P4.3-T02 | 主动事件和 SessionEnd | `StkController::OnIccStateChanged`, `StkController::OnSendRilSessionEnd`, `StkController::ProcessEvent` |
| P4.4-T01 | 配置加载、APN 重试与重连 | `SimRdbHelper::Insert` |
| P4.4-T02 | IMS 芯片能力观察 | `SimRdbHelper::Insert` |
| P4.5-T01 | 规则解析与 OpKey 匹配 | `CardFileDetectManager::SaveCardFileDetectData`, `SIMUtils::Cphs7bitConvertToString`, `SimFile::ProcessGetSpnCphsDone`, `SimFile::ProcessGetSpnShortCphsDone`, `SimFileManager::Init`, `SimFileParse::ParseSpn` |
| P4.5-T02 | 卡参数与账户观察 | `CardFileDetectManager::SaveCardFileDetectData`, `SIMUtils::Cphs7bitConvertToString`, `SimFile::ProcessGetSpnCphsDone`, `SimFile::ProcessGetSpnShortCphsDone`, `SimFileManager::Init`, `SimFileParse::ParseSpn` |
| P5.1-T01 | 开通道与同 AID 复用 | `EsimFile::ObtainChannelSuccessAllowSameAidReuse`, `EsimFile::ObtainChannelSuccessExclusive`, `EsimFile::ProcessEsimOpenChannelDone`, `EsimFile::SendApduData`, `EsimFile::SyncCloseChannel`, `TelRilBase::CreateTelRilRequest` |
| P5.1-T02 | APDU 与关闭 | `EsimFile::ObtainChannelSuccessAllowSameAidReuse`, `EsimFile::ObtainChannelSuccessExclusive`, `EsimFile::ProcessEsimOpenChannelDone`, `EsimFile::SendApduData`, `EsimFile::SyncCloseChannel`, `TelRilBase::CreateTelRilRequest` |
| P5.2-T01 | EID、库存、Port 及通知 | `EsimController::ProcessCommandMessage`, `EsimFile::ObtainChannelSuccessExclusive`, `EsimManager::PublishEsimProfileChange` |
| P5.2-T02 | Profile 变更及恢复键 | `EsimController::ProcessCommandMessage`, `EsimFile::ObtainChannelSuccessExclusive`, `EsimManager::PublishEsimProfileChange` |
| P5.3-T01 | 认证与 Prepare | `EsimController::ProcessCommandMessage`, `EsimFile::ProcessAuthenticateServer`, `EsimFile::ProcessLoadBoundProfilePackage`, `EsimManager::PublishEsimProfileChange` |
| P5.3-T02 | BPP 解析及分片安装 | `EsimController::ProcessCommandMessage`, `EsimFile::ProcessAuthenticateServer`, `EsimFile::ProcessLoadBoundProfilePackage`, `EsimManager::PublishEsimProfileChange` |
| P5.4-T01 | 本地双返回及 Profile 事件 | `EsimController::ProcessCommandMessage`, `EsimFile::ObtainChannelSuccessAllowSameAidReuse`, `EsimFile::ObtainChannelSuccessExclusive`, `EsimFile::ProcessAuthenticateServer`, `EsimFile::ProcessEsimOpenChannelDone`, `EsimFile::ProcessLoadBoundProfilePackage`, `EsimFile::SendApduData`, `EsimFile::SyncCloseChannel`, `EsimManager::PublishEsimProfileChange`, `SimManager::NotifySimSlotsMapping`, `TelRilBase::CreateTelRilRequest` |
| P5.4-T02 | 外仓协作 | `EsimController::ProcessCommandMessage`, `EsimFile::ObtainChannelSuccessAllowSameAidReuse`, `EsimFile::ObtainChannelSuccessExclusive`, `EsimFile::ProcessAuthenticateServer`, `EsimFile::ProcessEsimOpenChannelDone`, `EsimFile::ProcessLoadBoundProfilePackage`, `EsimFile::SendApduData`, `EsimFile::SyncCloseChannel`, `EsimManager::PublishEsimProfileChange`, `SimManager::NotifySimSlotsMapping`, `TelRilBase::CreateTelRilRequest` |
| P6.1-T01 | 启动发布、部分就绪与额外槽 | `CoreManagerInner::OnInit`, `MultiSimController::GetSimAccountInfo`, `MultiSimMonitor::InitData`, `TelephonyDataHelper::CreateSimHelper` |
| P6.1-T02 | 生产 Stop/Drain/重建 | `CoreManagerInner::OnInit`, `MultiSimController::GetSimAccountInfo`, `MultiSimMonitor::InitData`, `TelephonyDataHelper::CreateSimHelper` |
| P6.2-T01 | 条件源和库导出 | `CoreManagerInner::OnInit` |
| P6.3-T01 | 调用方可见槽数及权限 | `MultiSimController::GetSimAccountInfo` |
| P6.3-T02 | 真实 SA/IPC/ANI/EXT 兼容桥 | `CoreManagerInner::OnInit`, `CoreServiceSim::GetSlotId`, `CoreServiceStub::OnGetSlotId`, `MultiSimController::GetSimAccountInfo`, `MultiSimController::GetSimId`, `MultiSimController::GetSlotId`, `MultiSimController::GetTargetSimId`, `MultiSimMonitor::InitData`, `SimFileManager::Init`, `SimManager::GetSlotId`, `SimManager::NotifySimSlotsMapping`, `SimManager::RegisterCoreNotify`, `SimStateHandle::ProcessIccCardState` |
| P6.4-T02 | 用户切换、重连和诊断 | `MultiSimMonitor::InitData`, `SimStateHandle::ProcessEvent`, `TelephonyDataHelper::CreateSimHelper` |
| P6.5-T01 | FFRT/Binder 原等待和效果收据 | `RadioProtocolController::ProcessSetRadioProtocolTimeout`, `SimStateHandle::ProcessEvent`, `SimStateManager::UnlockPin`, `TelRilBase::CreateTelRilRequest` |
| P6.6-T01 | 纯身份类型及 ABI 消费者 | `CoreServiceSim::GetSlotId`, `CoreServiceStub::OnGetSlotId`, `MultiSimController::GetSimAccountInfo`, `MultiSimController::GetSimId`, `MultiSimController::GetSlotId`, `MultiSimController::GetTargetSimId`, `SimManager::GetSlotId` |

