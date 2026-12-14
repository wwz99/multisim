# P6.2-T01 条件源和库导出 — T1/T2 取证

- 实际输入 SHA：`e171313a945cc386a5dba141de51bbd620348d47`
- 后端：Target Host（`sim_test_target_host`）
- 阶段结论：**组件（Host）范围 T1/T2 取证；T3/T4 不执行**。产品门禁原生工具链/批准 G2b SO NOT_RUN。

## 一、5 函数取证刻画（T1 只读，聚焦条件源与库导出）

| # | 函数 | 条件编译/导出相关行为 | 证据 |
| --- | --- | --- | --- |
| 1 | CoreService::Init @ core_service.cpp:92 | `#ifdef OHOS_BUILD_ENABLE_TELEPHONY_EXT` → TELEPHONY_EXT_WRAPPER.InitTelephonyExtWrapper；`#ifdef CORE_SERVICE_SUPPORT_ESIM` → EsimManager OnInit + CMI SetEsimManagerObj；TelRilManager OnInit 失败 return false；NetworkSearchManager OnInit 失败 return false；末 CMI OnInit + InitAirplaneMode(每槽) | core_service.cpp:96-123 |
| 2 | SimManager::OnInit @ sim_manager.cpp:70 | Lease Registration；slotCount_=slotCount；InitMultiSimObject（`slotCount<0 或 >SIM_SLOT_COUNT_MD+1` return）→ InitBaseManager 逐槽 + Submit RefreshSimState | sim_manager.cpp:70-82 |
| 3 | SimManager::InitBaseManager @ sim_manager.cpp:140 | 越界 return；建 SimStateManager/SimFileManager/SimAccountManager 各自 Init | sim_manager.cpp:140-160 |
| 4 | SimManager::InitTelExtraModule @ sim_manager.cpp:122 | `slotId!=SIM_SLOT_2` → TELEPHONY_ERROR；已初始化 → SUCCESS；InitBaseManager + AddExtraManagers(Controller/Monitor) | sim_manager.cpp:122-136 |
| 5 | CoreManagerInner::OnInit @ core_manager_inner.cpp:40 | 仅赋值三个 shared_ptr + isInitAllObj_=true（无副作用/无返回） | core_manager_inner.cpp:40-47 |

## 二、库导出与条件源对应（Target）

| Legacy | Target | 语义 |
| --- | --- | --- |
| `#ifdef CORE_SERVICE_SUPPORT_ESIM` | `SimLegacyStartup.simEuiccFeatureEnabled_`（sim_module_factory.h:73） | eSIM 开闭（编译开关 → 运行时标志） |
| `SIM_SLOT_COUNT_MD+1` / `SIM_SLOT_2` | `SimLegacyStartup.simOriginalSlotCount_` + SimSlotCatalog 可运行时加入槽 | 槽数/额外槽 |
| `TELEPHONY_EXT_WRAPPER` | 无显式端口（EXT 唯一定义处留 Core） | 厂商扩展（未迁） |
| Core 创建/注册 TelRilManager/SimManager/EsimManager | `SimHostPorts.simSharedRil_`（共享，SIM 不停共享 RIL）+ `SimServicePublicationPort::PublishInitializedEuicc/Sim` | 共享 RIL 所有权 + 发布序列点 |
| 库导出 | `exports/sim_host_ports.h` + `exports/sim_module_factory.h`（internal repository export view）+ `SimModuleDeleter`/`SimOwnedServicesDeleter`（私有析构 + 工厂 friend） | 构造/销毁 ABI、符号 |

## 三、本卡新增 DECISION_REQUIRED 待裁决清单

| 编号 | 语义分歧/边界歧义 | Legacy 侧 | Target 侧 | 复现/裁决条件 |
| --- | --- | --- | --- | --- |
| D1 | eSIM 开关粒度 | core_service.cpp:108 `#ifdef CORE_SERVICE_SUPPORT_ESIM`（编译期，编译后不可改） | SimLegacyStartup.simEuiccFeatureEnabled_（运行时 bool） | 编译开关是否可降为运行时标志需裁决；复现：开/关 eSIM 两次构建的 ABI/行为差异 |
| D2 | EXT 厂商扩展 | core_service.cpp:96 `#ifdef OHOS_BUILD_ENABLE_TELEPHONY_EXT` → TELEPHONY_EXT_WRAPPER | host_ports.h:60 注释「EXT 唯一定义处留 Core，不在 SIM 重编译」 | EXT 是否迁移、迁移到哪个 Owner 需裁决 |
| D3 | 共享 RIL 生命周期 | CoreService::Init 创建 telRilManager_ 并 SetTelRilMangerObj（Core 持有）；OnStop telRilManager_->DeInit | SimHostPorts.simSharedRil_（shared_ptr 共享，SIM 不停 RIL，Core 端口对象须活到 SIM 排空结束） | 共享 RIL 的创建/销毁归属与顺序需裁决；复现：SIM Stop 后 RIL 是否仍被其它消费者使用 |
| D4 | 构造/销毁 ABI | SimManager 公开构造+OnInit+Stop（可重建） | SimModuleDeleter/SimOwnedServicesDeleter 私有析构 + 工厂 friend 所有权 | 私有析构 ABI 与原公开构造/销毁是否兼容需裁决；复现：外部 delete 是否被禁止 |
| D5 | 额外槽 InitTelExtraModule | sim_manager.cpp:124 `slotId!=SIM_SLOT_2` → TELEPHONY_ERROR（硬编码槽2） | SimSlotCatalog.simMayJoinAtRuntime_（可运行时加入槽） | 硬编码 SIM_SLOT_2 vs 运行时可加入的映射需裁决 |

## 四、回归钉死（T2）

既有：

| 用例 | 后端 | 结果 | 报告 |
| --- | --- | --- | --- |
| AF2Module.FactoryPublishesRealTopologyAndRunsC0 | target | PASS(full_pass) | .host-out/results/sim-nh1c7rkj/result.json |

新增：`MigrationP62T01.PreservesCharacterizedBehavior`（test/cases/target/migration/p6_2_t01_test.cpp）刻画 SimLegacyStartup 槽数/eSIM 标志 + 导出头暴露 SimHostPorts/SimServicePublicationPort/SimLegacyStartup，Target Host PASS。

## 五、剩余缺口

- 产品门禁原生工具链/批准 G2b SO：NOT_RUN（CFI、SO 链接、实际链接输入）。
- T3 实现（Target 生产接线/写权切换）：不执行。
- EXT/卫星/厂商换路端口：未迁，DECISION_REQUIRED D2。
