# 默认角色空槽与占位账户架构裁决

执行基线为 `57d1ec7b6cb9302c59c1d199af66a7c1f17d3f99`。项目任务授权是本轮技术裁决依据。
决策责任为 MultiSIM 项目架构，证据来自 Legacy 源码、双端 Host 执行和独立 MemorySanitizer 探针。
P3.5-T01 和 P3.5-T02 的产品状态见 [迁移任务](../../../../docs/SIM_Migration_Tasks.json)。
[原默认角色候选报告](../../../../docs/reference_archive/execution/SIM_Linux_Default_Role_Replacement_Report.md) 保留历史观测。

| 编号 | 最终状态 | 决策及采用理由 |
|---|---|---|
| CD-ROLE-01 | `ARCHITECTURE_DECIDED_COMPATIBILITY_REQUIRED` | 合法空槽可设置 Data。完成的参数写即使失败也提交逻辑槽，保持 Legacy 的已定义返回、查询、行为事件及账户通知。 |
| CD-ROLE-02 | `ARCHITECTURE_DECIDED_UNDEFINED_BEHAVIOR_CORRECTION` | 仅在目标具有实际账户与确定的正 `simId` 时发送 Data 订阅广播。保留有效账户事件和其他作用。修正仅限 Legacy 占位行未初始化身份导致的发布。 |
| CD-ROLE-03 | `ARCHITECTURE_DECIDED_DETERMINISTIC_UNSET` | 两个独立可选偏好均可缺省。真实行按 Provider 列处理，Voice 无选中时为 `-1`，SMS 按首个激活槽回退，无激活槽亦为 `-1`。 |

## CD-ROLE-01 合法空槽 Data 设置

Legacy 由 [CoreManagerInner::SetDefaultCellularDataSlotId](../../../../frameworks/native/src/core_manager_inner.cpp) 经 [ISimManager](../../../../interfaces/innerkits/include/i_sim_manager.h) 调用 [SimManager::SetDefaultCellularDataSlotId](../../../sim/src/sim_manager.cpp)。Manager 接纳业务请求、校验配置槽范围及 Controller 指针。Controller 依次写参数 `persist.telephony.MainCellularDataSlotId`、保存内存槽、尝试 Data 订阅广播并记录行为事件。参数写入或广播返回失败时不回滚，setter 仍返回成功，随后 Manager 通知账户变更。此链路没有 Radio 命令。多槽环境下，后续槽查询返回内存槽，空槽的 `GetDefaultDataSimId(int32_t &simId)` 在当前 Host 无厂商扩展的路径返回 `TELEPHONY_ERR_FAIL`，保留调用方原值。 [MultiSimController，第 1412、1683、1712 行](../../../sim/src/multi_sim_controller.cpp) · [MultiSimMonitor，第 800 行](../../../sim/src/multi_sim_monitor.cpp)

裁决前，Target 经测试宿主的 Manager 映射、已加载 SO 的私有 `SetManagerDefaultRole` 进入 `SimModule::AssignManagerRole`（2026-12-13 起该资格判断移至兼容层 `SimLegacyFacade::SetManagerDefaultRole`，`SimModule` 只做准入与端口检查，行为不变）。槽合法仍须通过 `ReadPrimaryTarget`。当前无有效账户或 Binding 时提前返回 `SimLegacyPrimaryError::Failed`，不写参数、不更新内存槽、不广播或通知。绑定成功时，由 Assignment 服务保留操作并经 Store 参数端口执行，正常完成后更新角色及输出。 [Manager Adapter](../cases/internal/replacement/target_ims_replacement_host.cpp) · [SO 入口](../../infrastructure/assembly/sim_service_module.cpp) · [角色资格](../../infrastructure/compatibility/api/legacy_primary_entry.cpp) · [Binding](../../account/topology_service.cpp) · [Assignment](../../role_assignment/assignment_service.cpp) · [参数适配](../../role_assignment/assignment_store_adapter.cpp)

| 场景 | 输入 | Legacy 的可确认行为 | Target 当前行为 |
|---|---|---|---|
| A | 合法槽，有账户和有效 Binding | 写参数、更新内存、用实际行 `simId` 广播、通知。 | 既有 124 条有序观测覆盖匹配的有效账户路径。 |
| B | 合法槽，无有效账户，Provider 成功返回零行 | 写参数，成功或失败均更新内存并返回成功。缓存为空，跳过 Data 订阅广播，行为事件和账户通知继续。 | `TELEPHONY_ERR_FAIL`，保留已有内存槽。 |
| C | 合法槽，无有效账户，其他槽有实际行 | 与 B 相同的参数及内存顺序。生产控制流进入订阅广播，读取占位行未初始化的 `simId`。观察用例只记录广播动作、外层字段和尝试次数。 | 与 B 相同，当前缺少 Binding 已足以拒绝。 |
| D | 非法槽 | `TELEPHONY_ERR_SLOTID_INVALID`，无写入或通知。 | 同 Legacy。 |

B 和 C 在 Legacy 可由当前缓存是否含实际 Provider 行区分。Target 拓扑没有一一对应的占位行。它能区分完全没有账户与其他槽有有效 Binding，单个槽 Binding 缺失不能还原 Legacy 缓存内容及历史行。

裁决前双端取证中，场景 B 从参数槽 `0` 开始，Legacy 第一次选择 `1`，持久值变为 `1`。第二次选择 `2`，注入参数写入失败，持久值保留 `1`，查询逻辑槽变为 `2`。两次查询 SIM 身份均返回 `TELEPHONY_ERR_FAIL`，保留初始出参，且只观察到参数尝试、行为事件和账户通知。Target 两次均返回 `TELEPHONY_ERR_FAIL`，逻辑和持久槽都停在 `0`。

场景 C 的两次空槽设置之间先设置真实账户槽 `1`。两端均通过该账户操作，并用该账户的 `simId=41` 发布。Legacy 的两次空槽设置都发布了 Data 事件外层，注入参数失败及发布拒绝后仍返回成功，逻辑槽 `2`、持久槽 `1`。Target 两次均在写入前返回失败。两端 Voice/SMS 对空槽设置均返回 `TELEPHONY_ERR_NO_SIM_CARD`。随后清除 Voice 得到槽与身份 `-1`，清除 SMS 得到首个激活槽 `0` 和该账户的 `simId=2`。

## CD-ROLE-02 占位行 Data 广播与身份数据流

1. 启动和 Monitor 的刷新请求调用 `GetListFromDataBase`。成功时 `QueryAllValidData` 以 `slot_index > -1` 读取实际行，替换当前缓存，再调用 `SortCache`。失败保留现有缓存并可触发保护性重试。成功得到零行时，`SortCache` 提前返回，缓存保持空。 [MultiSimController，第 742 行](../../../sim/src/multi_sim_controller.cpp) · [SimRdbHelper，第 492 行](../../../sim/src/sim_rdb_helper.cpp) · [MultiSimMonitor，第 406 行](../../../sim/src/multi_sim_monitor.cpp)
2. 缓存非空时，`SortCache` 使用自动存储期的 `SimRdbInfo emptyUnit;`，只赋值 `isActive = DEACTIVE`、空 `iccId` 和各槽的 `slotIndex`，复制进定长缓存，再按槽用实际行覆盖。类没有用户定义构造器，`simId`、`isVoiceCard`、`isMessageCard` 都是无成员初始值的 `int`。原语句是默认初始化。残余占位行没有确定的整数值。`SortAllCache` 有独立的历史缓存填充，当前三个角色查询和 Data 广播使用 `localCacheInfo_`。 [SimRdbInfo，第 24 行](../../../sim/include/sim_rdb_info.h) · [MultiSimController，第 795 行](../../../sim/src/multi_sim_controller.cpp)
3. 当前缓存的 `simId` 来源是完整换入的实际行。`SaveDataToBean` 通过 `GetInt` 填充真实行的三个字段，按 ICCID 或全量查询也调用同一转换。当前缓存的占位路径没有 Provider 行、没有成功的 `GetInt`，缓存的其他修改不写入其 `simId`。数据库分配的 ID、原表角色默认值和部分业务接口使用的清除值均没有流入该占位行。 [SimRdbHelper，第 367、430、465、492 行](../../../sim/src/sim_rdb_helper.cpp)
4. 广播路径仅检查缓存非空及索引范围，直接把 `localCacheInfo_[slotId].simId` 赋给 `defaultCellularSimId_`，继而作为 Want 整数 `simId`、Data 订阅动作和事件码一同发布。Core 的订阅接收器只在消息缺少参数时以 `0` 读取，收到发布方显式设置的参数则原样异步传给 `OnSimCardDefaultDataSubscriptionChanged(int32_t)`。这里的缺参回退没有为无账户的发布方定义业务身份。 [MultiSimController，第 1683、1934 行](../../../sim/src/multi_sim_controller.cpp) · [Core 事件接收器，第 458 行](../../../core/src/core_service_common_event_hub.cpp)

基于真实 `SimRdbInfo` 声明和相同的三项赋值，Clang 18 的独立 MemorySanitizer 探针对 `simId`、Voice、SMS 三项读值分别报告 `use-of-uninitialized-value`，来源为栈上的 `emptyUnit`。已赋值的 `slotIndex` 是对照。该探针验证初始化规则。完整 Legacy Host 的取证使用真实 CMI 和生产对象图，未对整套 Host 及其依赖做 MSan 插桩。原 GTest 检查空槽分支的广播动作及次数，只在前两次有效账户广播上检查身份值。ASan、LSan、TSan 的现有检查范围不涵盖这类初始化问题。 [原 Legacy 用例](../cases/internal/primary_initialization_test.cpp)

复核此探针时，包含原始 `sim_rdb_info.h`，以 `SimRdbInfo emptyUnit;` 声明对象，只执行 `SortCache` 的三项赋值。在各自进程中用一个字段与 `0` 比较并将比较结果作为退出状态。编译参数为 `-std=c++17 -O0 -g -fsanitize=memory -fsanitize-memory-track-origins=2 -fno-omit-frame-pointer -no-pie`，运行参数为 `MSAN_OPTIONS=exit_code=86`。三项未初始化读取退出码为 `86`，已赋值的槽字段为 `0`。

## CD-ROLE-03 Voice 与 SMS 初值及 Reload

| 路径 | Voice | SMS |
|---|---|---|
| Legacy 占位行初次创建或成功 Reload 后仍无实际行 | `isVoiceCard` 未初始化。getter 在检查 `isActive` 前读取该字段。 | `isMessageCard` 未初始化。getter 使用相同的检查顺序。 |
| Legacy 真实账户插入或 Reload | `SimDataBuilder` 显式写标记，单卡为 `MAIN_CARD (1)`，多卡为 `NOT_MAIN (0)`。Reload 取实际行值。 | 同一写入代码独立设置 SMS 标记，Reload 取实际 SMS 列。 |
| Legacy 成功清除 | Provider 请求使用 `simId = 0`，内存当前缓存的 Voice 标记写为 `NOT_MAIN`。查询无默认槽，槽和 SIM 查询值均为 `-1`。 | Provider 请求使用 `simId = 0`，内存当前缓存的 SMS 标记写为 `NOT_MAIN`。查询时选择首个激活槽，无激活槽返回 `-1`。 |
| Target 现状 | 独立可选偏好，未选中即缺省。查询要求当前有效 Binding，清除后无默认 Voice。 | 独立可选偏好，未选中时按当前有效 Binding 计算首个激活槽，回退不写为选中。 |

成功设置或清除时，各 Legacy setter 分别给本列的未选中缓存项写 `NOT_MAIN`，包括暂存占位项。这不会给占位项创建数据库行。下一次成功 Reload 会重建占位项。使用 `simId = 0` 的 Provider 清除命令与 Data 广播身份分别定义。Host 固定依赖所引用的数据存储源码中，两列 SQL 默认值均为 `0`，`sim_id` 为自增主键。依赖锁标记 Provider 与 Core 版本非正式匹配，这份源码补充实际数据库行的证据。 [Legacy 角色状态与通知](../../../sim/src/multi_sim_controller.cpp) · [Provider 参数写入](../../../sim/src/sim_rdb_helper.cpp) · [Host 依赖锁](../framework/internal/host/configs/dependency_lock.json) · [固定版本 Provider DDL](https://raw.githubusercontent.com/openharmony/telephony_data_storage/843a8be7f8d1dc304870a3999b754a03c6cce57d/sim/src/rdb_sim_helper.cpp)

在两个 Legacy setter 中，显式选槽要求卡存在且缓存标记为激活。全空缓存不能清除。Provider 写失败时保留先前标记，写成功后先更改内存，再根据各自上次发布的 `simId` 决定是否广播。新身份的广播失败会返回发布错误，已完成的存储和内存变更仍保留。Manager 在 setter 成功时通知账户变更。每个角色用于去重的初始值 `0` 属于 Controller 字段。 [Legacy 角色 setter](../../../sim/src/multi_sim_controller.cpp) · [Manager](../../../sim/src/sim_manager.cpp) · [Controller 字段](../../../sim/include/multi_sim_controller.h)

Target 启动分别从可选偏好初始化 `InitializeManagerRoleProjection`，读取时 `FindEffectiveCallMessageBindings` 只处理当前有效账户和 Binding。Account Reload 接纳实际账户行和按 `SimSubscriptionId` 标记的字段，无行不构造占位。现有定向用例验证从 Provider 启动加载后的角色查询与清除。本轮在两端重载场景验证实际账户字段、无行状态和两种投影，并单独验证 Target 模块的原地 Current Reload。 [Assignment 投影及完成处理](../../role_assignment/assignment_service.cpp) · [Account Reload](../../account/topology_service.cpp)

## Linux Host 观察用例

定向用例编入现有 Legacy 和 Target 替换 ELF。在两端的 GTest XML 中分别生成 `empty_cache_role_observation` 与 `placeholder_role_observation`。场景 C 的广播身份字段记录为 `unasserted`，其实际整数不进入证据或 Oracle。原有 Role 与 IMS 的正式 Oracle 保持原有期望。 [观察用例](../cases/target/replacement/default_role_replacement_test.cpp) · [测试追溯](Test_Flow_Traceability.md)

```sh
TEST=telephony_core_service/services/multisim/test
FILTER='DefaultRoleReplacement.*:ImsReplacement.*'
python3 -B "$TEST/scripts/test.py" run --backend legacy --out .host-out \
    --target sim_test_replacement_legacy_host --filter "$FILTER" --full-evidence
python3 -B "$TEST/scripts/test.py" run --backend target --out .host-out \
    --target sim_test_replacement_target_host --filter "$FILTER" --full-evidence
python3 -B "$TEST/scripts/test.py" run --backend both --out .host-out \
    --filter '*' --compare-with-oracle --full-evidence
```

## Target 落地与 Oracle

Assignment 接受 `SimSlotTarget` 的合法 CMI Data 请求，现有跟踪票、写集及参数键继续负责实际写入。完成的参数错误仍可提交槽，未结清的 Store 作用继续留在原票上。有效身份维持原来的账号资格检查。空槽不创建身份，Target 只记录选择行为并按原完成路径通知账户。

Core 通用事件中心把 Want 的 `simId` 转发给回调。缺参时的解码回退 `0` 没有定义生产方的空账户身份。仓内两条发布路径均携带 `simId`。固定版本 CellularData 的已知生产订阅者忽略负载并重新读取默认槽，还会更新数据许可及连接，因此不发布这次事件可能影响外部触发。现有源码未提供经确认的无身份订阅事件或哨兵。产品需在实际消费者集合中验证空槽切换后的数据许可、连接与补偿触发。 [固定版本 CellularData 消费者](https://github.com/openharmony/telephony_cellular_data/blob/29d6fa9c6105c6e39a9a765048868e4631ffbb8f/services/src/cellular_data_handler.cpp#L1418)

订阅审计核对本仓生产发布方、Core 注册和分发、历史跨仓扫描，以及该扫描所用固定版本的 CellularData 源码。外部动态注册和 OEM 订阅者仍需在对应产品映像核对。 [跨仓扫描证据](archive/systemtest/configs/sim028_legacy_contract_20261112/cross-repositories.json)

放行的 CD-ROLE-02 差异只有场景 `SIM-CMI-DATA-EMPTY-SLOT` 中两个确定位置上的 Legacy 独有事件外层。比较器逐端核对完整序列，必须同时保留两条 Legacy 外层和验证 Target 的缺席。所有真实账户广播及其他场景严格比较。 [Oracle](../cases/data/default_role_replacement_contract.json)

Voice/SMS 在同一 Provider 状态上验证设置、重建读取、清除及再次读取。Legacy 启动从 Provider 行重新加载，Target SO 从启动输入读取同一已持久化选择。Legacy 组件另用实际 Controller 在同一 Provider 状态上原地读取。Target 模块用例另走实际 Current Reload 到 Assignment 接纳路径，验证只有完整且有资格的当前批次更新 Manager 偏好。Reload 不写角色也不发布通知。SMS 回退属于查询投影。 [Target Reload 用例](../cases/target/infrastructure/sim_module_integration_test.cpp)

产品验证包括原生 SO、真实 Provider coverage、系统参数、事件投递和 CellularData 设备行为。现有 Linux 路径不变更 Legacy 生产源码或生产写权。

本轮 Both/Oracle 为 19 个场景、38 次执行，原来 124 条角色观测保持逐项一致。新增的三个共同场景均通过，除上述两个事件外层外未批准差异为零。两端原地 Reload 定向用例通过。最终 Target ASan/LSan 和 TSan 各通过 12 项。独立 Target MSan 探针直接编译生产 Assignment 聚合，覆盖 Data 槽与缺省身份，以及独立 Voice/SMS 偏好，退出码为 0。整套 ELF 和 SO 依赖未做 MSan 插桩。
