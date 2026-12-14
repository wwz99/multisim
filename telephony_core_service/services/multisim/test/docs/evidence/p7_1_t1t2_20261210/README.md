# P7.1 核对全配置能力和未装配源 — T1/T2 取证

- 实际输入 SHA：`e171313a945cc386a5dba141de51bbd620348d47`
- 类型：产品核对（PRODUCT_GATE，无 legacy_source；仅收集证据，产品变更需明确授权）
- 阶段结论：**T1/T2 取证；T3/T4 不执行**。

## 一、条件源核对（T1 只读）

| 条件源 | 证据 | 结论 |
| --- | --- | --- |
| `sim_legacy_core_sources`（无条件核心） | telephony_core_service/sim_legacy_sources.gni:4-55 | 50 个 .cpp，含 sim_manager/sim_state_handle/multi_sim_monitor/multi_sim_controller/sim_state_tracker/telephony_data_helper/stk_manager 等 |
| `sim_legacy_esim_sources`（eSIM 条件源） | sim_legacy_sources.gni:57-61 | esim_controller.cpp / esim_file.cpp / start_osu_result_callback.cpp（3 个，条件编译） |
| 源内 `#ifdef CORE_SERVICE_SUPPORT_ESIM` | esim_manager.cpp、sim_state_handle.cpp、stk_controller.cpp、core_service.cpp | 编译期 eSIM 开关 |
| 源内 `CORE_SERVICE_SUPPORT_VSIM` / `OHOS_BUILD_ENABLE_TELEPHONY_EXT` | multi_sim_helper.cpp、core_service.cpp | vSIM/EXT 编译期开关 |

## 二、能力矩阵核对

- 测试能力矩阵：`telephony_core_service/services/multisim/test/config/backend_capabilities.json`（schema_version + scenarios），记录 Legacy/Target/Both 各自支持场景（如 SIM-GET-REAL-COUNT-CALLER-VISIBILITY 等）。
- 全配置启用证据：本卡无产品树/真机，产品 Feature 开关（eSIM/vSIM/EXT/卫星）在各产品配置下的启用组合 **未取得**，记为 BLOCKED（缺产品配置输入）。

## 三、SIM-062 核对（未装配源）

- 源文件：`services/sim/src/sim_cache_sync_manager.cpp` 存在（14,778 B），`SimCacheSyncManager::SyncCacheOnUserSwitch` @ :45。
- 装配态：`sim_legacy_core_sources`、`sim_legacy_esim_sources`、根 BUILD.gn、`sim_target_sources.gni` 均**未列** `sim_cache_sync_manager.cpp` → **NOT_BUILT**（未装配）。
- 契约：behavior_facts SIM-062 记「保留但不激活、不宣称现行业务；经确认取舍后再接入或删除，不能因重构自行废弃」。

## 四、本卡新增 DECISION_REQUIRED 待裁决清单

| 编号 | 语义分歧/边界歧义 | 来源 | 复现/裁决条件 |
| --- | --- | --- | --- |
| D1 | SIM-062 支持态 | sim_cache_sync_manager.cpp:45 源存在但未列任何 GN 源表 | 负责人裁决：保留不激活 / 待外仓入口确认后接入 / 删除（不能因重构自行废弃） |
| D2 | 条件源完整性 | sim_legacy_sources.gni:57-61 仅列 eSIM 3 源；vSIM/EXT 是否另有条件源组 | 需产品确认全部 Feature 条件源清单（eSIM/vSIM/EXT/卫星/分布式） |
| D3 | 全配置启用证据缺口 | 无产品树/真机，Feature 开关组合未取得 | 产品提供各配置 Feature 矩阵后逐项双向签定 |
| D4 | 双向签定责任 | behavior_contracts「逐 WU 的写者、执行者、重试责任和退出要求见 writer_units」 | WU-01~WU-09 各写者/执行者/重试/退出需逐项签定来源 |

## 五、回归/剩余缺口

- 本卡无 target 测试文件、无 C++ 改动（产品核对类）。
- 产品门禁「逐项双向签定来源；SIM-062 支持态负责人裁决」：SIM-062 支持态待负责人裁决（DECISION_REQUIRED D1）；全配置启用证据 BLOCKED（无产品配置输入）。
- T3/T4 不执行。
