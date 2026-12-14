# P6.6-T01 纯身份类型及 ABI 消费者 — T1/T2 取证

- 实际输入 SHA：`e171313a945cc386a5dba141de51bbd620348d47`
- 后端：Target Host（`sim_test_target_host`）+ Legacy Host
- 阶段结论：**组件（Host）范围 T1/T2 取证；T3/T4 不执行**。产品门禁兼容 ABI 与原调用者 NOT_RUN。

## 一、12 函数取证刻画（T1，复用 t91/t94）

| 函数 | 关键语义 |
| --- | --- |
| CoreServiceSim::GetRealSimCount @ core_service_sim.cpp:1656 | 槽3且 !IsMultiSimsCapabilitySupported(3) 裁为 2 |
| SimManager::GetRealSimCount @ sim_manager.cpp:1735 | Lease Read→SIM_SLOT_COUNT_REAL→EXT GetRealSimCountExt |
| SimManager::IsValidSlotId @ sim_manager.cpp:1374 | `slotId<SLOT_ID_ZERO 或 >=slotCount_` false（负槽拒绝） |
| SimManager::GetMaxSimCount @ sim_manager.cpp:1720 | SIM_SLOT_COUNT>0 返回；分布式→DC_MAX_SLOT_COUNT |
| SimManager::OnInit @ sim_manager.cpp:70 | slotCount 越界校验 + InitMultiSimObject 逐槽 |
| CoreServiceStub::OnGetSlotId @ core_service_stub.cpp:820 | ReadInt32(simId)→GetSlotId→WriteInt32 |
| CoreServiceSim::GetSlotId @ core_service_sim.cpp:347 | simManager_ null→LOCAL_PTR_NULL |
| SimManager::GetSlotId @ sim_manager.cpp:691 | EXT getSlotIdExt_ 优先；Controller 查询 |
| MultiSimController::GetSlotId @ multi_sim_controller.cpp:897 | 遍历 active 行 simId 匹配→slotIndex；否则 INVALID_VALUE |
| MultiSimController::GetSimId @ multi_sim_controller.cpp:915 | GetSimAccountInfo 成功→simId；否则 INVALID_VALUE |
| MultiSimController::GetTargetSimId @ multi_sim_controller.cpp:1270 | `slotId>=size`→ARGUMENT_INVALID（稠密下标）；否则 localCacheInfo_[slotId].simId |
| MultiSimController::GetSimAccountInfo @ multi_sim_controller.cpp:1220 | 无效槽→NO_SIM_CARD；越界→SLOTID_INVALID；`!denied` 才填敏感字段 |

## 二、纯身份类型对应（Target）

| Legacy 稠密下标/负槽哨兵 | Target 纯身份类型（sim_identity.h） | 语义 |
| --- | --- | --- |
| `localCacheInfo_[slotId]` 稠密下标 | `SimSlotId`（sim_identity.h:43）值类型 + operator</==，无下标 | 稀疏槽 |
| `simId-1` 稠密下标（GetTargetSimId） | `SimSubscriptionId`（:33）稀疏值类型 | 稀疏 ID |
| `IsValidSlotId` 负槽拒绝 | `SimSlotCatalog::Find` 缺席→nullptr（负槽非密排） | 负槽 |
| `INVALID_VALUE` 统一哨兵 | `std::optional` / nullptr 缺值 | 哨兵 |
| `SimRuntimeEpoch`/`SimSessionRef`（:80/:110） | 实例/代次隔离 | 内部身份不穿越兼容边界 |

## 三、本卡新增 DECISION_REQUIRED 待裁决清单

| 编号 | 语义分歧/边界歧义 | Legacy 侧 | Target 侧 | 复现/裁决条件 |
| --- | --- | --- | --- | --- |
| D1 | 稠密下标越界 vs 稀疏缺项 | GetTargetSimId :1271 `slotId>=size`→ARGUMENT_INVALID（稠密） | SimSlotCatalog::Find 缺席→nullptr | 越界码 vs 缺项 映射需裁决 |
| D2 | 负槽 | IsValidSlotId :1376 负槽 false | SimSlotId 负值合法值对象，Find 缺席→nullptr | 负槽表示与边界需裁决 |
| D3 | INVALID_VALUE 哨兵 | GetSlotId/GetSimId 未命中返回 INVALID_VALUE | optional/nullptr 缺值 | 哨兵语义需裁决 |
| D4 | ABI 包含方向 | simId/slotId 为裸 int32（跨 IPC parcel） | SimSlotId/SimSubscriptionId 强类型值对象 | 强类型是否穿越兼容边界（ABI）需裁决 |
| D5 | EXT 覆盖 | SimManager::GetSlotId :693 EXT getSlotIdExt_ 优先 | 无 EXT 端口 | EXT 优先级归属需裁决 |

## 四、回归钉死（T2）

既有（本轮复跑）：

| 用例 | 后端 | 结果 |
| --- | --- | --- |
| TargetRealSimCount.ThirdSlotVisibilityFollowsCaller | target | PASS |
| AF2Reload.SparseAccountsRebindToTheObservedApplications | target | PASS |
| AF2Discovery.LiveCardDiscoveryCreatesAccountAndBinding | target | PASS |
| PrimaryEntry.ThirdSlotVisibilityFollowsCaller | legacy | PASS |
| RealSimPrimary.SparseAccountsKeepTheirIdentityAfterProviderSlotRebind | legacy | PASS |
| SIM-GET-REAL-COUNT-CALLER-VISIBILITY（both oracle） | both | PASS |

新增：`MigrationP66T01.PreservesCharacterizedBehavior`（test/cases/target/migration/p6_6_t01_test.cpp）刻画 SimSlotId/SimSubscriptionId 稀疏值语义 + 负槽缺席 + 第三槽可见性，Target Host PASS。

## 五、剩余缺口

- 产品门禁兼容 ABI 与原调用者：NOT_RUN（真实 ABI、包含方向、跨进程身份）。
- T3 实现：不执行。
