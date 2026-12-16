# MultiSIM 可维护性交接验收（2026-12-16 UTC）

## A. 结论

**MULTISIM_CODE_MAINTAINABILITY_HANDOVER_READY** 限于 Linux Host 基础框架。本轮生产改动仅移除 Role Assignment 内部构造函数的默认实参。业务实现、布局、公开接口、Legacy、Core/CMI、RIL、Golden 和比较规则均未修改。业务任务未据此升级或关闭。后续按业务迁移、开发反馈和实测问题做局部调整。

入口见[开发指导](../../../../../../docs/SIM_Development_Guide.md#target-reverse)、[任务准入表](../../../../../../docs/SIM_Claimable_Tasks.md)和[测试流程索引](../../Test_Flow_Traceability.md)。接手时请先读任务许可范围。文件反查不能授予写权。产品依赖与未决事项见 F、G。

## B. 新增函数与调用层次

初始工作区干净。获取 GitHub main 后，本地 main、origin/main 和 FETCH_HEAD 都是 [上次报告](../code_maintainability_20261215/README.md)的 `13b10dca5f490fb7d05c733a19605af378562a97`。用 Git 解析并核对祖先 `94f9d5f4b15225b7653022a43f04878899305b59`。两快照按五组生产源码比较，再对 `34783e43b` 与 `a81a2391a` 重提取。交付前以 Git 差分复核后续提交没有 C++ 变化。

| 组 | 优化前 | 优化后及交接 | 新增 | 移除 | 同一身份有修改 |
| --- | ---: | ---: | ---: | ---: | ---: |
| Account | 166 | 206 | 50 | 10 | 45 |
| Role Assignment | 190 | 219 | 57 | 28 | 51 |
| Card | 99 | 109 | 19 | 9 | 33 |
| Device | 88 | 114 | 33 | 7 | 33 |
| Infrastructure | 224 | 258 | 37 | 3 | 87 |
| 合计 | 767 | 906 | 196 | 57 | 249 |

用 `git ls-tree -r` 与 `git show` 读取每个版本。libclang 18 逐一解析 cpp 和汇总头文件（C++17，关闭异常与 RTTI），按 Clang USR 匹配身份，按定义位置去重。Tree-sitter C++ 独立核对签名、初始化列表和函数体的词法单元，忽略注释及空白。计入有显式函数体的构造、析构、运算符、内联与自由函数。排除纯声明、default/delete 和匿名 lambda。改名或改变参数类型可同时计入移除与新增，单纯移动仍可匹配，如运行时请求存储从头文件移出的定义。461 个同身份定义的词法单元不变。上一报告的 772 和 911 各多 5，未取得能解释这 5 项的逐项清单。两种统计净增均为 139。

[逐项清单](functions.md)列出全部新增与退出的身份。结合调用处、共享数据、失败分支和资源边界审查，A 独立业务 49，B 独立机制 86，C 具名步骤 48，D 短包装 13，E 无独立语义的单调用跳转 0，F 机械切分 0。D 的读写投影重载保持 const 限定，`AcceptRead` 与 `AcceptWrite` 隐藏方向布尔量，`Sink` 与 `Dispatch` 使用同一帧持有的强引用。没有确认应合并的包装。本轮未拆并函数，定义新增、移除和改动均为 0。声明和测试调用点变化见 C。

| 原流程 | 当前阅读路径及保留理由 |
| --- | --- |
| Account 重载在同一流程处理行、列和缺行 | `AcceptReload` 调用 `MergeLoadedRow`、`RemoveUnloadedAccounts`。列版本保护与成员移除的依据不同。 |
| Primary 观察、计划和执行传递多项独立状态 | `StartPrimarySwitch` 通过同一上下文先读目标、锁外观察并复核，再计划和准入。`ExecutePreparedPrimarySwitch` 分发，跟踪路径由 `RunTrackedPrimaryParameters` 依次处理主卡、Data 和结算。 |
| Card 提交同时处理登记与早回 | `Submit` 经 `Register`、`SettleHandoff`，需要时调用 `DrainEvidence`。设备交接返回前到达的证据不能提前释放资源。 |
| Device 分散投递普通与恢复结果 | `AcceptDeviceResultLocked` 收集待投递项，锁外统一 `DeliverOwnerResults`，避免在锁内回调 Owner。 |
| Infrastructure 关闭时同时检查多个阶段 | `ObserveClose` 区分 `SealGates`、`PostOwnerSeal` 和 `ObserveRemainingWork`，封口后仍须排空原请求。 |

## C. Primary 执行范围

[枚举与构造声明](../../../../role_assignment/assignment_service.h)和[构造与分发](../../../../role_assignment/assignment_service.cpp)共同定义三个范围。构造时将范围保存到 const 成员。全仓核对声明、定义、直接构造、Fixture 成员初始化及工厂，未发现第二个隐式选取该范围的入口。旧七参写法隐式选择 `ExistingBranches`，将来漏传时可能绕过 C0 的跟踪回执。现要求八参显式指定，构造函数类型和导出符号不变。

- [唯一生产装配](../../../../infrastructure/assembly/sim_module_factory.cpp)早已显式选择。存在 `simPrimaryWait_` 时使用 `TrackedHost`，支持调度期限与协议重试。否则使用 `DirectPrimaryUpdateOnly`，要求 Store 支持跟踪且只允许 AlreadyPrimary。两者的 C0 均走跟踪路径。
- 组件用 `ExistingBranches` 观察已有路径。C0 用 `ExecuteParameterOnlyPrimarySwitch`，不要求跟踪回执，专用和三阶段依 Store 能力保留回执。组件可直接注入 Store、Radio、Topology、Completion 等端口。把执行逻辑搬到替身会复制业务分支，无法再测真实实现。因此保留枚举和实现，仅在测试层显式选择。
- 九处原七参构造全部补齐。端口替身、断言、请求和结果未变。用 `clang++ -std=c++17 -fno-exceptions -fno-rtti -Wall -Wextra -Werror -fsyntax-only` 检查 `std::is_constructible_v`，旧版七参与八参都可构造，现版仅八参可构造。

| 测试文件 | 显式构造位置 |
| --- | --- |
| [topology_test_ports.h](../../../cases/target/account/discovery/topology_test_ports.h) | TopologyDiscoveryTestFixture、PrimaryTopologyTestFixture |
| [b_async_primary_test.cpp](../../../cases/target/role_assignment/primary/b_async_primary_test.cpp) | PrimaryServiceTestFixture、RadioResourceTestFixture、AsyncPrimaryTestFixture、StopDuringTopologyQualificationDeniesFinalPermission |
| [c0_assignment_service_test.cpp](../../../cases/target/role_assignment/primary/c0_assignment_service_test.cpp) | PrimaryAssignmentTestFixture、C0DifferentDomainsRejectNestedSharedRoleWrite |
| [c0_store_adapter_integration_test.cpp](../../../cases/target/role_assignment/primary/c0_store_adapter_integration_test.cpp) | PrimaryStoreAdapterTestFixture |

`StartPrimarySwitch` 在 `AdmitTransitionWithRoleWriteSet` 前检查 `ManualPrimaryHasPriority`，重试资格和抑制逻辑未变。Both 中 10 个 `PrimaryReplacement.Manual*` 用例通过，覆盖等待、先发、回滚、换卡和停止。测试选择与生产装配的区别也见[后端说明](../../Backend_Architecture.md)。

## D. Target 源码反查与开发入口

[任务 JSON](../../../../../../docs/SIM_Migration_Tasks.json)保留原始分析基线和绑定 SHA 的历史观测。当前映射以 `ee114e5eef4fd00e8f02b0abf1e8363e65871665` 为源码快照。

- `target_reverse` 从 37 个 cpp、439 条旧记录刷新为 81 个文件，含 39 个 cpp、39 个有函数体的头文件和 3 个任务直接引用的声明头文件。721 个 cpp 定义加 185 个头文件定义与 Clang 的路径、行号、限定名多重集合完全一致。每项核对 [BUILD.gn](../../../../BUILD.gn) 的目标和源码行。声明专用头不制造定义，`legacy_output_adapter.cpp` 保留构建位置和空定义表。
- 38 张卡有反向链接。51 个文件有对应卡，29 个头文件和上述空 cpp 没有直接登记的卡，保留 `SYMBOL_REVERSE_AUDIT_REQUIRED`。逐项按 `target_existing_files` 和 `target_source` 反推两组链接，不把候选包当成任务认领。
- 共修改 33/67 张卡。31 张更新文件路径，3 张修正审计位置，3 张补充交接说明，18 张同步提示词内的位置或已有结构化状态。各项有重叠。24/62 项行为事实有变化，其中 21 项补正定义、14 项更新路径、22 项修正当前测试行号。全部 53 处任务审计锚点、43 处行为定义及 29 处当前测试入口逐项核对，测试行号修正 27 处。
- 解析前后逐字段比较，只有日期、映射说明、反查表及上述导航字段变化。任务键、分组、Owner、许可路径、前后依赖、阶段和状态、验收断言、裁决、历史证据不变。提示词状态直接读取本卡既有状态。按生成器刷新准入表与测试目录。341 个流程中 111 处测试行号随 Fixture 后移，444 条断点记录中所有 MultiSIM 生产路径和符号都匹配。接口纯虚声明另核对，例如 `SimAccountStore::WriteDiscoveredAccount`。

下列路径相对 `services/multisim/`。完整函数与行号见 JSON。同步核对[迁移总览](../../../../../../docs/SIM_Migration_Overview.md)、[开发入门](../../../../../../docs/SIM_Developer_Task_Onboarding_Guide.md)、[Host 使用说明](../../Host_Usage.md)及执行状态。

| 入口或旧定位 | 当前路径与实现 |
| --- | --- |
| 账户重载和字段保护 | `account/account_registry.cpp` 的 `AcceptReload` 分开合并和移除。旧 Protection 的读写镜像规则集中在 `infrastructure/sim_identity.h` 的 `SimStoreImageFloor`。 |
| 号码回写与 IMS | 号码执行点在 `infrastructure/assembly/sim_module_factory.cpp` 的 `ReadNumberAtExecutionPoint`，调用 `SimShowNumberQuery::QueryWithConditionalBackwrite`。IMS 由 `legacy_account_entry.cpp` 进入 `account/topology_metadata.cpp`，经 `UpdateMetadata` 登记、持久化和结算。 |
| Primary 准入及协议恢复 | `role_assignment/assignment_aggregate.cpp` 统一走 `AdmitTransitionWithRoleWriteSet`。`SimModule::AcceptRadioProtocolRoundRecovery` 仍在，Assignment 的接续函数是 `role_assignment/assignment_service.cpp` 的 `ForwardRadioProtocolRoundRecovery`。 |
| 卡文件与无线设备 | `SimModule::AcceptEfEvidence` 统一接纳相关 EF 回执。设备投递见 `device/resource/resource_radio_runtime.cpp`。补录 `device/resource/activation_capacity_admission.cpp` 及 `infrastructure/assembly/sim_service_module.cpp`。 |

## E. Oracle、Golden 与批准差异

[AF2 裁决](../../../../../../docs/reference_archive/architecture/AF2_Compatibility_Decisions_Approved_20261126.md)、[默认角色裁决](../../Default_Role_Compatibility_Decision.md)、[独立用例登记](../../../config/approved_compatibility_contracts.json)和 [Legacy 基线](../../Legacy_Behavior_Baseline.json)分别核对。未发现本轮引入的偏差。**未批准差异为 0，仍有两种可观测的批准差异。**

| 裁决 | 保留的语义及本轮核验 |
| --- | --- |
| CD-01 | Legacy 未知 ICCID 可无匹配成功。Target 拒绝未知身份且不写 Provider，保留已知历史账户写入。核对 AF2AccountMetadata 独立场景与 SIM023 共同资料场景。 |
| CD-02 | 无绑定时 Target 保存返回 -1，查询失败且不访问空 ICCID。AF2ImsPreference、SIM024 已绑定共同场景和 IMS 替换双端检查分别覆盖。 |
| CD-03 | Target 在执行点取原账户并按 Binding、Session 与号码版本限定回写，迟到结果不污染后继。6 个 AF2ShowNumber 场景及 SIM023 卡失败共同场景通过。Legacy 换卡交错仍限源码证据。 |
| CD-04 / AD-04 | Legacy Historical 可漏掉 41、49。Target 保留稀疏持久身份，Current 和 Historical 独立刷新。两项 AF2Reload 稀疏回归及连续身份共同对照通过。 |
| CD-ROLE-01 | 合法空槽 Data 仍接纳，参数调用完成但返回失败时保留逻辑槽、行为事件及账户通知。核对空缓存和有其他账户的空槽两类场景。 |
| CD-ROLE-02 | [Manager 兼容入口](../../../../infrastructure/compatibility/api/legacy_primary_entry.cpp)仅为具有正 simId 的实际 Data 目标传 Binding。[SetDataRole](../../../../role_assignment/assignment_service.cpp)仅在有 Binding 时发布订阅广播。有效账户 41 的广播保留。 |
| CD-ROLE-03 | Voice、SMS 独立可选，Voice 缺省 -1，SMS 回退首个激活槽，无激活则 -1。真实行按 Provider 各列重载。核对 DefaultRoleReplacement 的常规、空缓存、空槽及独立重载四项。 |

[架构设计](../../../../../../docs/reference_archive/architecture/SIM_Target_Architecture_Design_v1.2.md)的 AD-01 限定 Host 对象图与机制，AD-02 保留构建和调试边界，AD-03 为历史 PUK/IMSI 独立开发验证。三者均未改写。本轮未重演历史开发过程或 GUI。

### 比较器实际判定范围

[场景表](../../../config/backend_capabilities.json)登记 28 项，26 项支持差分。单侧的 `SIM-LEGACY-PRIMARY-AUTOMATIC-USER-OVERLAP` 和 `TARGET-C0-PLAN-NO-DEVICE` 原登记均为 NOT_APPLICABLE。Both 运行 Legacy 187 与 Target 348，独立 SO 的 6 项另验。差分按 26 个共同 ID 逐对判定，535 并非配对数。

[比较器](../../../scripts/compare_backends.py)按场景提取观测。Primary 取结果、角色、参数、通知顺序、设备命令和重试计数。主卡槽为 0 时共同投影去掉主卡 ICCID，详细路径另有 Golden 与执行证据。内部调度和对象身份不在共同投影内。对实际双端报告在批准处理前复算，可见以下两处。

1. `SIM-CMI-DATA-EMPTY-SLOT` 的事件数为 Legacy 62、Target 60。仅 Legacy 零基位置 7、22 保留占位行未初始化身份的事件外层，不断言未定义的整数。比较器要求两端各自完整序列精确匹配后才记入 `approved_differences` 并等同该字段。独立移去这两条后其余序列逐项相等。
2. `SIM024-CMI-IMS-REPLACEMENT` 的 `unbound` 分别为 `[0,907,0,-1,1]` 与 `[0,907,-1,-1,0]`。比较器先核对两个批准数组，再移除此字段比较共同部分。单端 Oracle 只看共同部分，批准列表不列此项。必须同时检查 `legacy_target`。

在内存副本上分别删 Legacy 第 7 或 22 项、给 Target 插入空槽事件、删 Target 有效账户事件、改 IMS 无绑定访问计数。前四个负控均使 Oracle 与双端判定失败，最后一个仅双端失败，五项总判定均失败。没有改动仓内输入或过滤规则。CD-01、03、04 的独立边界由全量测试另核，不能从配对报告推断。

从优化前起对 `test/cases/data`、`test/cases/internal`、`test/config` 和 `test/scripts/compare_backends.py` 执行 Git 差分为空。另核对优化期嵌套角色写入顺序、真实 Reload 协议及执行审计符号调整，未见批准断言删除。本轮测试源码只增加构造实参。对 `test/cases/data` 实测 SHA-256 如下。

| 文件 | SHA-256 |
| --- | --- |
| [primary_golden.json](../../../cases/data/primary_golden.json) | `269e558608f92c7c8ee9f8ac482c2073bb6ec93402532fa53b6da286ca22e720` |
| [default_role_replacement_contract.json](../../../cases/data/default_role_replacement_contract.json) | `5f016888eb36e8a6aa81f4c0876450d5a4ee7c293c02d6a820f7fe41edb0b9db` |
| [ims_replacement_contract.json](../../../cases/data/ims_replacement_contract.json) | `ff483c49ac18e81ed0301459cffea856013638f761c792df7a67e2a22074f489` |

## F. 业务负责人待办

- Card 的 P2.7-T01 保持 PLANNED。[SimCardRuntime](../../../../card/runtime/card_runtime.h)仍持有会话注册表、加载代次存储和借用的 Radio 引用。迁移消费者时按在途责任和排空条件复核，未主动拆分。`BeginRecordsLoad`、`OnScopedRefresh` 仍缺定义。
- Account 的 P1.3-T02 保持 REUSE_HOST_SAMPLE_PRODUCT_OPEN。[AcceptImsPreference](../../../../account/account_registry.cpp)按订阅、视图和期望版本接纳观测值并推进版本，未找到生产调用。现有 `ConfirmImsPreferenceWrite` 仅推进版本，查询走 Provider。由 IMS 负责人决定接入或删除，不能用观测写覆盖既有确认语义。
- P3.1-T01 仍为 PLANNED。Device 容量准入和资源屏障已实现，`SimActivateUseCase::StartOrdinaryActivation` 与 `AcceptDeviceResult` 只有声明。强制及卫星路径、卡文件其他未迁移业务继续按各卡验收。CD-ROLE-02 已裁决，外部 CellularData 消费影响仍归 LD-05 跟进。

## G. 执行记录与范围

[会话清单](sessions.json)逐项记录完整执行命令、启动 HEAD、时间、原始报告路径与摘要、按目标计数、子门禁和原始差分结论。原始日志保留在验收机 `/tmp/ms-handover16/<标签>/sim-*/`，为临时文件。仓内保留可复核摘要，不要求保留相同临时目录。仓库根目录统一入口为 `python3 -B telephony_core_service/services/multisim/test/scripts/test.py`，使用 `--jobs 3 --output /tmp/ms-handover16/<标签>`。以下为本次新跑结果。

| 验证 | 会话标签 | 启动 HEAD | 结果 |
| --- | --- | --- | --- |
| 精确编译及构造调用 | scope | `34783e43b` | PASS 5/5，完整过滤表达式见清单 |
| Legacy Admission | legacy | `a81a2391a` | PASS 187/187，含 `--ci` 与迁移等价 |
| Target 全量 | target | `719e3c51d` | PASS 354/354，Host 317、SO 6、替换 31 |
| 独立 SO 完整证据 | shared | `a81a2391a` | PASS 6/6 |
| Both/Oracle 全量 | both | `ee114e5ee` | PASS 535/535，26 对，差分详见 E |
| 单独执行共同场景 | pairs | `34783e43b` | PASS 52/52，配对结果与全量一致 |
| ASan/LSan | asan-shared-retry、asan-host-retry | `f7a514391`、`f3363ebe8` | PASS 37/37、317/317 |
| TSan | tsan-shared、tsan-host | `f3363ebe8` | PASS 37/37、317/317 |
| Architecture / GN | architecture | `f3363ebe8` | PASS，含历史回放、114 个独立单元及汇总头文件、25 个结构目标、GN 骨架编译 |
| ELF 边界 | target、shared、both | 同各会话 | PASS，独立 SO 及替换产物 |
| Integrity / Technical | integrity、technical | `f3363ebe8` | PASS，含命名、生成物、文档引用、211 + 5 项技术测试。全量任务再次执行 |
| Mutation | mutation | `a81a2391a` | PASS，两个隔离变异被检出，恢复测试通过，原生产源码与基线二进制不变 |

- 会话 HEAD 取自启动时，长任务执行期间有文档与索引提交。自 `ee114e5ee` 起至交接，生产和测试 C++、构建输入、测试脚本与契约一致。按后端、ELF、测试 ID 核对用例集合。Target 与两组 Sanitizer 覆盖完全相同，Legacy 与 Target 的并集等于 Both 与独立 SO 的并集。单项重跑不累加计数。
- 首轮沙箱内的 `asan-shared` 和 `asan-host` 在 GoogleTest 枚举阶段报告 LeakSanitizer 不支持 ptrace，结果 FAIL，执行 0 项。保留两条失败记录。在无该限制的环境沿用原参数重跑，未关闭泄漏检测。判定直接使用各会话的 `result.json`，未采用外层批处理退出码。
- `c09e9d0a26fe45b09e24bfd3674b15fceedcf725` 在当前历史中。[account_types.h](../../../../account/account_types.h) 第 33 行保留 `inline constexpr size_t RELOAD_COLUMNS = 6`，独立头文件编译通过。`bfa6d5877` 至 `705b81e33` 的五个中间提交未改写。
- 独立差分复核用 Git 对象重新读取候选与初始版本，另提取候选 Clang AST。生产只变更默认值与对应注释，去除九个新增实参后测试 C++ 词法一致。双向核对 139 条任务文件关联与 46 条行为文件关联。另执行 `git diff --check` 及测试脚本目录下的 `python3 -B task_board.py --check`、`python3 -B test_flow_catalog.py --check` 和 `python3 -B check_document_references.py`。
- 按 Role Assignment、架构和测试工程的共享路径要求分别复查。AF2VoiceSms 9 项、AF2Data 9 项、DefaultRoleReplacement 5 项和已登记的 SIM-CMI 对照通过。未改变跨 Owner 写集、共享协议、任务准入、公共 Fixture 行为和批准清单。技术复核由本次执行者使用独立检查程序完成。没有第二位具名维护人签署。H07 人员指派仍待项目负责人完成，团队并行开发维持 CONDITIONAL_READY。
- NOT_RUN 包括原生 OHOS 构建、真机、真实 Provider、RIL/HDI、外部 CellularData、产品 SA/IPC、产品 SO/ABI/CFI、生产写权切换、LLDB 与 Windows GUI。本轮 Host 验收不覆盖这些范围。

## H. Git 交付

| 提交 | 内容 |
| --- | --- |
| `ee114e5eef4fd00e8f02b0abf1e8363e65871665` | 显式构造范围及九处测试构造 |
| `f7a51439163a1b98f1fbb94a53078d109bd7a9c3` | 测试追溯目录与恢复断点 |
| `f3363ebe8599e5df5e567917b9974107a914b1a0` | 源码反查、任务卡和交接说明 |
| `34783e43b815a0ebc6b2931d6bc9d84240f32c45` | 现行测试入口行号 |
| `719e3c51dc7876e6d3f3a8390887f2d725172205` | 组件与生产路径、差分说明 |
| `a81a2391a7e3108838416a2782476834841c1654` | 补齐声明头文件反查，验收候选 |

候选经普通 `git push origin main` 推送。再次获取远端后，main、origin/main 和 GitHub refs/heads/main 三方均为上表最后一项，工作区干净。后续仅提交本报告、附录及执行状态索引。报告自身所在提交用以下命令定位，最终推送的三方实测 SHA 见交付回执。

```sh
git log -1 --format=%H -- telephony_core_service/services/multisim/test/docs/evidence/code_maintainability_handover_20261216/README.md
git fetch --no-tags origin main
git rev-parse main origin/main
git ls-remote origin refs/heads/main
git status --short --branch
```
