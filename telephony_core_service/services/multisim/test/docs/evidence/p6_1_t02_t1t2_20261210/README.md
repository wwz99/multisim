# P6.1-T02 生产 Stop/Drain/重建 — T1/T2 取证

- 实际输入 SHA：`e171313a945cc386a5dba141de51bbd620348d47`
- 后端：Target Host（`sim_test_target_host`）+ Legacy Host（`sim_primary_slot_entry_test`）
- 阶段结论：**组件（Host）范围 T1/T2 取证；T3/T4 不执行**。产品门禁 Core/SA/共享 RIL/实际销毁 NOT_RUN。
- 与本卡同清单的 P6.1-T01（t91）25 函数取证刻画复用（见 [p6_1_t01_t1t2_20261210](../p6_1_t01_t1t2_20261210/README.md)），本卡聚焦 Stop/Drain/重建链路。

## 一、Stop/Drain/重建链路取证（T1，聚焦）

| 环节 | Legacy | Target | 关键语义 |
| --- | --- | --- | --- |
| 关闭新准入 | CoreService::OnStop(core_service.cpp:144) 置 NOT_START；SimManager::Stop(sim_manager.cpp:1807) BeginStop(75s) + SealWhenIdle | SimPrimaryHostLifecycle::StopAcceptingAndDrain（primary_host_lifecycle.h:31）seal Assignment/retry/Radio 门 | Seal 后新请求拒绝 |
| 已接纳工作排空 | CoreServiceSim::WaitForAcceptedCallsDrained(core_service_sim.cpp:65) 等 acceptedCalls_==0；SimManager::Stop JoinOwnedWork | SimPrimaryHostLifecycle 观察 callbacks/tasks/device/business，DrainResult 四分类 | 在途工作结清才 Drained |
| 共享宿主资源释放 | MultiSimMonitor::Shutdown(multi_sim_monitor.cpp:916) StopEvents→UnRegisterSimNotify→RemoveAll→clear | SimModule::StopAcceptingAndDrain → 释放弱引用/不持有 Core/RIL | 不擅自停共享 RIL |
| 同进程重建 | SimManager::Stop 后 reset/clear，CoreService::Init 再建 | 工厂 CreateCoreSimModule 再建（AF2Module.FactoryPublishesRealTopologyAndRunsC0 已证销毁后 weak.expired） | 重建后旧回调不得写新实例 |

## 二、本卡新增 DECISION_REQUIRED 待裁决清单（Stop/Drain/重建）

| 编号 | 语义分歧/边界歧义 | Legacy 侧 | Target 侧 | 复现/裁决条件 |
| --- | --- | --- | --- | --- |
| D1 | Stop 超时与 Seal 谓词 | sim_manager.cpp:1809 BeginStop(75s)；:1814 SealWhenIdle(无 HasPendingPrimaryContinuation) | primary_host_lifecycle.h SimPrimaryHostLifecycle 多阶段 seal（Assignment/retry/Radio）+ DrainResult 四分类 | 75s 预算与 Primary 续接谓词在 Target 的等价映射需裁决；复现：Stop 期间在途 Primary 续接 |
| D2 | 排空分类粒度 | core_service_sim.cpp:65 仅 acceptedCalls_==0 二值 | DrainResult{ Drained, CallbacksStillInFlight, DeviceEffectsUnresolved, BusinessEffectsUnresolved } 四分类 | 四分类是否覆盖 Legacy 二值语义需裁决；复现：Stop 时回调/设备/业务各自未结清 |
| D3 | 共享宿主资源归属 | Shutdown 不释放 Core/共享 RIL，仅 clear 自身引用 | SimPrimaryHostLifecycle 文档「不 own Core/共享 RIL/实际销毁」 | 同进程重建时共享 RIL 生命周期归属需裁决；复现：重建后旧回调/设备是否写新实例 |
| D4 | Shutdown 顺序 | multi_sim_monitor.cpp:916 StopEvents→UnRegisterSimNotify→StopRebootWatcher→UnSubscribeListeners→RemoveAll→clear | SimPrimaryHostLifecycle 多阶段 seal 顺序 | 两套关闭顺序是否等价需裁决；复现：关闭期间 Observer/CES 回调到达 |

## 三、回归钉死（T2）

既有（与本卡共享，本轮复跑）：

| 用例 | 后端 | 结果 | 报告 |
| --- | --- | --- | --- |
| AF2Module.FactoryPublishesRealTopologyAndRunsC0 | target | PASS(full_pass) | .host-out/results/sim-nh1c7rkj/result.json |
| AF2Reload.LaterAttemptAndStopPreventAnInFlightReadFromPublishing | target | PASS(full_pass) | 同上 |
| TargetRealSimCount.ThirdSlotVisibilityFollowsCaller | target | PASS(full_pass) | 同上 |
| AF2Data.AuthorizationPrecedesMissingCardAndMissingBinding | target | PASS(full_pass) | 同上 |
| PrimaryEntry.ThirdSlotVisibilityFollowsCaller | legacy | PASS | .host-out/results/sim-e66yimly/result.json |
| SIM-GET-REAL-COUNT-CALLER-VISIBILITY（both oracle） | both | PASS | .host-out/results/sim-orn5ld2w/result.json |

新增：`MigrationP61T02.PreservesCharacterizedBehavior`（test/cases/target/migration/p6_1_t02_test.cpp）刻画 SimRealCountQuery/SimSlotCatalog 值对象可重建 + 稀疏槽 + 第三槽可见性，Target Host PASS（见下）。

## 四、剩余缺口

- 产品门禁 Core/SA/共享 RIL/实际销毁：NOT_RUN。
- T3 实现（Target 生产接线/写权切换）：不执行。
- Stop/Drain/重建 的真实 Core/SA 重建、旧回调跨实例写入：产品阶段，无 Host 证据。
