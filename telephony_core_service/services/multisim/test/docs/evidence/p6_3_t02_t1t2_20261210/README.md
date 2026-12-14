# P6.3-T02 真实 SA/IPC/ANI/EXT 兼容桥 — T1/T2 取证

- 实际输入 SHA：`e171313a945cc386a5dba141de51bbd620348d47`
- 后端：Target Host（`sim_test_target_host`）+ Legacy Host（`sim_primary_slot_real_test`/`sim_primary_slot_entry_test`）
- 阶段结论：**组件（Host）范围 T1/T2 取证；T3/T4 不执行**。产品门禁原 IPC、Provider/平台、Feature NOT_RUN。

## 一、25 函数取证刻画（T1 只读，摘要）

### 槽/卡号映射（ANI 桥）
| 函数 | 关键语义 |
| --- | --- |
| CoreServiceStub::OnGetSlotId @ core_service_stub.cpp:820 | ReadInt32(simId)→GetSlotId→WriteInt32；写失败 ERR_FLATTEN_OBJECT |
| CoreServiceSim::GetSlotId @ core_service_sim.cpp:347 | simManager_ null→LOCAL_PTR_NULL；委派 SimManager::GetSlotId |
| SimManager::GetSlotId @ sim_manager.cpp:691 | EXT getSlotIdExt_ 优先；否则 multiSimController_->GetSlotId；null→TELEPHONY_ERROR |
| MultiSimController::GetSlotId @ multi_sim_controller.cpp:897 | 遍历 localCacheInfo_，isActive==ACTIVE 且 simId 匹配→slotIndex；否则 INVALID_VALUE |
| MultiSimController::GetSimId @ multi_sim_controller.cpp:915 | GetSimAccountInfo(slotId, denied=true) 成功→simId；否则 INVALID_VALUE |
| MultiSimController::GetTargetSimId @ multi_sim_controller.cpp:1270 | `slotId >= localCacheInfo_.size()`→ARGUMENT_INVALID；simId=localCacheInfo_[slotId].simId（稠密下标） |
| MultiSimController::GetSimAccountInfo @ multi_sim_controller.cpp:1220 | !IsValidData→NO_SIM_CARD；越界→SLOTID_INVALID；iccId 空→LOAD_FAILED；`!denied` 才填 showNumber/iccId |

### 卡数/状态/IPC 出口
| 函数 | 关键语义 |
| --- | --- |
| CoreServiceStub::OnGetRealSimCount @ core_service_stub.cpp:2003 | GetRealSimCount→WriteInt32；写失败 ERR_FLATTEN_OBJECT |
| CoreService::GetRealSimCount @ core_service.cpp:1175 | 委派 coreServiceSim_ |
| CoreServiceSim::GetRealSimCount @ core_service_sim.cpp:1656 | 槽3且 !IsMultiSimsCapabilitySupported(3) 裁为 2 |
| CoreServiceSim::GetSimState @ core_service_sim.cpp:149 | simManager_/callback null→LOCAL_PTR_NULL；!IsMultiSimsCapabilitySupported(slotId)→SLOTID_INVALID；AsyncSimGeneralExecute + callback Transfer 写 ret+simState |
| SimManager::RegisterCoreNotify @ sim_manager.cpp:1306 | 按 RadioEvent 区间分发到 File/State/Account/eSIM switch notify |
| SimStateHandle::ProcessIccCardState @ sim_state_handle.cpp:404 | 六类通知偏序（CardTypeEscape→公共事件→通用 Observer→ICCID→Registry） |
| SimFileManager::Init @ sim_file_manager.cpp:60 | Lifecycle Running 门；InitIccFileController/InitDiallingNumberHandler/InitSimFile；注册 CARD_TYPE/ICCID/VOICE_TECH/ICC_REFRESH Observer |
| MultiSimMonitor::InitData @ multi_sim_monitor.cpp:324 | 无效槽/已加载/controller null/eSIM 停用→return；InitData 失败排重试；成功 NotifySimAccountChanged+NotifyObserver(ACCOUNT_LOADED) |
| CoreManagerInner::OnInit @ core_manager_inner.cpp:40 | 赋值三 shared_ptr + isInitAllObj_ |

### SA/EXT 桥
| 函数 | 关键语义 |
| --- | --- |
| EsimServiceClient::GetProxy @ esim_service_client.cpp:65 | mutexProxy_ 锁；proxy_ 已缓存返回；LoadSystemAbility + cv 等 8s；remote null→null；DeathRecipient 分配/AddDeathRecipient 失败→null；iface_cast |
| EsimServiceClientCallback::OnLoadSystemAbilitySuccess @ esim_service_client.cpp:33 | g_loadMutex 锁下 remoteObject_=remote + notify_one |
| EsimServiceClientCallback::OnLoadSystemAbilityFail @ esim_service_client.cpp:42 | isLoadSAFailed_=true（不 notify） |
| MultiSimController::SetPrimarySlotId @ multi_sim_controller.cpp:1494 | slot3→NeedSwitchSimCard；isUserSet && isRilSetPrimarySlotSupport_→免重启；!IsSetPrimarySlotIdAllowed→FAIL；!IsValidData→NO_SIM_CARD；主槽直接 SavePrimarySlotIdInfo 返回 SUCCESS |
| StkManager::SendTerminalResponseCmd @ stk_manager.cpp:63 | stkController_ null→LOCAL_PTR_NULL；USER_CONFIRM 走 EXT sendEvent_ 返回 SUCCESS；否则 stkController_->SendTerminalResponseCmd |
| SimManager::NotifySimSlotsMapping @ sim_manager.cpp:1608 | !HasSimCardInner→NO_SIM_CARD；置 isSimSlotsMapping_ + simStateManager_->NotifySimSlotsMapping |
| CoreService::Init @ core_service.cpp:92 | 条件源（EXT/eSIM #ifdef）+ TelRil/NetworkSearch OnInit 失败 return false |
| CoreService::FactoryReset @ core_service.cpp:1017 | 非系统→ILLEGAL_USE；无 SET 权限→PERMISSION_ERR；networkSearchManager_ null→LOCAL_PTR_NULL；委派 networkSearchManager_->FactoryReset |
| NetworkSearchManager::FactoryReset @ network_search_manager.cpp:1149 | SetNetworkSelectionMode(AUTO) 失败→LOCAL_PTR_NULL；SetPreferredNetwork 失败→LOCAL_PTR_NULL；NotifyFactoryReset |

## 二、本卡新增 DECISION_REQUIRED 待裁决清单

| 编号 | 语义分歧/边界歧义 | Legacy 侧 | Target 侧 | 复现/裁决条件 |
| --- | --- | --- | --- | --- |
| D1 | GetTargetSimId 稠密下标越界 | multi_sim_controller.cpp:1271 `slotId >= localCacheInfo_.size()`→ARGUMENT_INVALID（稠密下标） | SimSlotCatalog::Find 稀疏槽→nullptr（禁止稠密下标） | 稠密越界 vs 稀疏缺项 映射需裁决；复现：稀疏 simId 高槽 |
| D2 | GetSlotId/GetSimId 未命中统一 INVALID_VALUE | multi_sim_controller.cpp:906/920 返回 INVALID_VALUE | Target 无 INVALID_VALUE 统一哨兵（用 optional/nullopt） | 哨兵语义（INVALID_VALUE vs 缺值）需裁决 |
| D3 | GetRealSimCount 槽3能力裁剪 | core_service_sim.cpp:1663 槽3且不支持裁 2 | SimRealCountQuery::ReadForCaller 调用者可见性（ThirdSlotVisibility） | 能力不支持 vs 调用者可见 优先级需裁决 |
| D4 | eSIM SA 加载回调不对称 | OnLoadSystemAbilitySuccess notify，OnLoadSystemAbilityFail 不 notify（只置标志） | 无等价（产品 SA 接线） | 成功/失败唤醒不对称是否迁移需裁决 |
| D5 | SetPrimarySlotId 槽3 走 NeedSwitchSimCard | multi_sim_controller.cpp:1497 slotId==SIM_SLOT_3 提前分流 | SimLegacyFacade/AssignmentService 主卡切换 | 槽3厂商换路在 Target 归属需裁决 |
| D6 | EXT getSlotIdExt_ 优先级 | sim_manager.cpp:693 EXT 优先于 Controller 查询 | Target 无 EXT 端口 | EXT 是否/如何桥接需裁决 |

## 三、回归钉死（T2）

| 用例 | 后端 | 结果 | 报告 |
| --- | --- | --- | --- |
| TargetRealSimCount.ThirdSlotVisibilityFollowsCaller | target | PASS | .host-out/results/sim-9ylno0nd/result.json |
| AF2Data.AuthorizationPrecedesMissingCardAndMissingBinding | target | PASS | 同上 |
| AF2Reload.SparseAccountsRebindToTheObservedApplications | target | PASS | 同上 |
| AF2Discovery.LiveCardDiscoveryCreatesAccountAndBinding | target | PASS | 同上 |
| RealSimPrimary.SparseAccountsKeepTheirIdentityAfterProviderSlotRebind | legacy | PASS | .host-out/results/sim-haiw1fvw/result.json |
| PrimaryEntry.ThirdSlotVisibilityFollowsCaller | legacy | PASS | .host-out/results/sim-e66yimly/result.json |
| SIM-GET-REAL-COUNT-CALLER-VISIBILITY（both oracle） | both | PASS | .host-out/results/sim-orn5ld2w/result.json |

新增：`MigrationP63T02.PreservesCharacterizedBehavior`（test/cases/target/migration/p6_3_t02_test.cpp）刻画稀疏槽查找 + 第三槽调用者可见性，Target Host PASS。

## 四、剩余缺口

- 产品门禁原 IPC、Provider/平台、Feature：NOT_RUN（真实 Stub/Proxy parcel、App UID、ArkTS isSupported、工厂重置真实搜网）。
- T3 实现：不执行。
