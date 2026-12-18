# 多 SIM 重构执行状态

<a id="current-status"></a>

## A. 当前项目状态

状态核实日期为 **2026-12-15**，核实提交为 `cc9dd4636c8db3aa18049ec7e4061e091be0adb7`。
五个维度各自成立，互不替代，字段见任务 JSON 的 `project_state` 和 `milestones`。

| 维度 | 当前状态 | 能证明什么 |
| --- | --- | --- |
| 基础架构 | `AF2_M9_ARCHITECTURE_READY`（2026-11-30，候选 `c2480eb29b18`） | Host 架构基础、对象图和业务样板已建立。不证明业务迁移或产品接入 |
| 多卡激活演进 | `MULTISIM_ACTIVATION_EVOLUTION_ARCHITECTURE_READY`（2026-12-14，候选 `d5883ac94281`） | 容量准入契约、槽合法性规则和门禁已建立。不证明四卡激活业务。[详情](#activation-evolution) |
| 业务迁移 | 进行中，整卡验收为 0 | 各任务进度见[分类统计](SIM_Claimable_Tasks.md#statistics) |
| 团队并行开发 | `CONDITIONAL_READY` | 不改共享文件的任务可以并行。H07 未满足，共享文件的维护人员待指定。[详情](#team-development) |
| 产品接入 | WU-01～WU-09 全部 `LEGACY_ACTIVE` | 生产入口仍由 Legacy 装配。Provider、RIL/HDI、Core/SA/IPC、SO 和设备分别待验 |

以下是历史基线，各自只对应当时的输入，不随当前提交更新。

| 历史基线 | SHA / 结论 |
| --- | --- |
| 最近一次同步的官方上游（2026-12-02） | GitCode `master` `26ab42bff524c23a080609d730ac750e97a47fae` |
| 上游同步与适配代码提交 | `9a9d4f9e2d9cc22e506b87f3d3899aac5fa03633`，Legacy Admission 155/155 |
| Round 1.1 文档核验输入基线 | `50aed35be0bb00ab99a148a2ae696136e74ece49`。该文档核验轮开始时 `HEAD == origin/main`，未重跑全量 Host 测试。 |
| Round 1 Developer Onboarding Parent | `9a20f41335cd5668f4514724d9bb5929eaae326d`；历史上是首轮优化提交 `50aed35b` 的 Parent |
| 基础架构里程碑候选 | `c2480eb29b18ec8a214096f9ad120f80e2715a4d`；是当前 main 的祖先，B 节的最终 Host 证据只属于该候选 |
| 多卡激活演进里程碑候选 | `d5883ac942815678a65bc0c016e64ddfd76ff8a5`；证据见[多卡演进架构契约](#activation-evolution) |
| 独立 Legacy 入口审查输入 | `bab197e9573ef9ce9c7c81faf33746b0b4ecf273` |

输入基线、正式候选和历史审查输入用途不同，不能互相替代。Round 1.1
提交后的新 SHA 不在文档核验开始时预先写入。候选证据可以保留和引用，但不能
描述为输入基线刚刚执行通过；开发变更需根据实际影响范围重新执行适用测试。

`AF2_M9_ARCHITECTURE_READY` 只关闭 Host 架构基础验收，不关闭产品
Provider、RIL/HDI、Core/SA/IPC、真实设备、eSIM/vSIM、SO/ABI/CFI、生命周期
或 WU 写权切换。

### P6.2-T01-A 独立 SO 基础工程

2026-12-09 更新。

`tel_sim_service` 已作为正式非 testonly 构建入口登记，`libtel_sim_service_host.so`
用于真实跨 SO 构建、业务和生命周期验证。普通 Host、ASan、TSan 各 5/5，
源码级 Target 288/288，Legacy Admission 164/164，Both/Oracle 14 个场景通过。
Host 状态为 `MULTISIM_HOST_SHARED_LIBRARY_READY`。原生 OpenHarmony SO、产品 ABI/CFI、
实际装载与 Core 集成仍待各自取证，状态为 `MULTISIM_PRODUCT_SHARED_LIBRARY_PENDING`。
P6.2-T01 仍为 `PRODUCT_GATED`，沿用 P6.1-T01、P6.1-T02 硬前置和 P7.3 出口。
[专项验收矩阵](../services/multisim/test/docs/evidence/p6_2_t01_a_shared_library/README.md)

## Linux Primary 替换

真实 Core Primary 调用已接入现有双配置 Host。Target 在原 Factory 和 SO 中复用
Assignment、Topology、RadioRuntime 和 Store。已定义的写权、分支证据和
原生产品边界见 [Linux Host Primary 替换](SIM_Linux_Primary_Replacement.md)。

收口轮增加在位未激活、Core 写偏好与业务接纳之间的 Binding 失效、真实 Core 请求在途
排空与重建后旧票隔离的替换级覆盖。同域冲突已裁决为手动优先、已发令的无线操作不抢占。
Target 已实现有限等待、释放后重新校验与自动重试让位。已补 C1 物理槽异步回取与 Card 回包。SIM-037、SIM-038 的电话簿缓存预热尚无 Target 实现。
Linux Primary 里程碑保持待完成，默认生产装配和写权仍归 Legacy。
[实际收口范围及裁决](SIM_Linux_Primary_Replacement.md#primary-concurrent-admission)

<a id="team-development"></a>

## 团队并行开发准入（2026-12-13）

结论为 **CONDITIONAL_READY**，未宣布 `MULTISIM_TEAM_DEVELOPMENT_READY`。H01～H17 中只有 H07 未满足：共享文件的维护角色、评审范围和审批边界已经登记，具体人员尚未确认（`shared_file_governance.assignment_status = PENDING_PERSON_ASSIGNMENT`）。H17 以本轮推送结果为准。
[验收报告](../services/multisim/test/docs/evidence/team_development_handoff_20261213/README.md)

| 事项 | 现行规则 |
| --- | --- |
| 历史保护边界 | 交接基线 `32b201672f34` 及以前的源码演进证据冻结，`test.py architecture`（`--migration`）在固定快照上用基线自带脚本回放；交接后不再新增逐文件回放 [门禁说明](../services/multisim/test/cases/architecture/README.md) |
| 正常修改的门禁 | 现有文件保留登记的 GN 目标；新文件只能进入同目录（新目录取最近已登记目录）已有文件所在的 source_set；include、GN 依赖、单一目标归属、生成源表、ELF（含测试可执行文件不得再编译 Target 生产源码）、命名、流程目录和 Legacy 字节基准照常检查。合并冲突中的生成文件重新生成，不手工合并 |
| 入口模板与共享代码 | 查询、同步写入、异步操作三类模板，以及需要定向评审的共享路径 [业务入口模板](SIM_Development_Guide.md#business-entry) · [部件约束](../AGENTS.md#team-development) |
| 任务领取 | [任务准入视图](SIM_Claimable_Tasks.md)由任务 JSON 生成，写明每张任务 T1～T3 的状态、缺项和解锁条件；已实现与剩余范围见[实现核对](SIM_Development_Guide.md#implementation-audit-20261213) |
| T1/T2 | 前置已满足的任务可以做 T1 和 T2。前置未满足的任务只做 T1 和 Legacy 刻画。`PRODUCT_GATED` 只准备允许的证据。Legacy 用例写在共享测试文件中，按[共享规则](SIM_Test_Engineering_Developer_Guide.md#batch-01)核查 LD-28，例外未启用时动手前取得维护角色同意 |
| T3 | 可以领取不等于 T3 已开放。只有视图中 T3 为“可以开始”或“部分可以开始”的任务可以改 Target 生产代码。修改共享路径的 T3 由架构负责人临时兼任维护角色逐次评审。全面开放的最小条件：项目负责人为各维护角色指定人员，写入 `assignee` 和 `assignment_source`。[共享文件责任](SIM_Claimable_Tasks.md#shared-files) |
| 跨 SO 调试 | [真实入口跨 SO 调试](SIM_Test_Engineering_Developer_Guide.md#cross-so-debug)；VS Code GUI 本轮未执行 |
| Legacy 行为基准 | Oracle 参照为上游 `26ab42bff` 加登记的本地修复，不是纯上游：[同步记录](../services/multisim/test/docs/Upstream_Sync_Test_Adaptation.json)（受保护）与[行为分类](../services/multisim/test/docs/Legacy_Behavior_Baseline.json) |
| Host 与产品 | Linux Host Manager 适配器和 Host 端口只用于验证；正式 `ISimManager` 适配器、原生 SO、ABI/CFI 归 P6.2-T01、P6.3-T02 |

<a id="activation-evolution"></a>

## 多卡演进架构契约（2026-12-14）

状态为 **MULTISIM_ACTIVATION_EVOLUTION_ARCHITECTURE_READY**：仅表示架构能力和持续看护已建立，四卡激活未实现，也不具备产品就绪条件。团队开发准入仍为 `CONDITIONAL_READY`，H07 的人员指派仍待确认。
[阶段验收报告](../services/multisim/test/docs/evidence/activation_evolution_architecture_20261214/README.md) · [决策记录](reference_archive/architecture/MultiSIM_Activation_Evolution_Decisions_20261214.md)

完整验收候选 `d5883ac942815678a65bc0c016e64ddfd76ff8a5`：Legacy 187/187、Target 353/353、Both 534/534，Oracle 未批准差异为 0（CD-ROLE-02 保持既有批准）；ASan/TSan、架构/GN、完整性、technical 和变异测试通过；15 项负控全部拦截。

| 事项 | 现行规则 |
| --- | --- |
| 激活容量 | 由 Device 的 `SimActivationCapacityAdmission` 按主机声明的计数池原子准入；Account 不保存上限，不另建资源表。[契约](reference_archive/architecture/SIM_Target_Architecture_Design_v1.2.md#activation-capacity) |
| 槽合法性 | 只看槽目录成员；配置数量仅用于判断 Legacy 单槽模式。[使用点表](reference_archive/architecture/SIM_Multisim_Source_Architecture_Detailed_Design.md#slot-legality) |
| 门禁与测试 | 多卡计数/槽号门禁，以及参数化容量表、四卡、稀疏槽、多 eUICC 端点和配置与激活分离的用例。[测试说明](SIM_Test_Engineering_Developer_Guide.md#multi-card-tests) |
| 后续任务 | P3.1、P5.2、P3.3、P3.5 任务卡写有 `multi_card_contract`；激活业务（T3）未完成 |
| 产品开放项 | 实际产品的上限与组合、启动占用与能力上报的来源、激活并发策略 |

<a id="code-maintainability-handover"></a>

## 基础框架开发交接（2026-12-16）

Linux Host 候选 `a81a2391a` 达到 **MULTISIM_CODE_MAINTAINABILITY_HANDOVER_READY**。生产装配与组件测试均显式选择 Primary 范围。任务反查覆盖 906 个函数定义，未改变任务准入、业务进度或 H07 人员指派状态。后续由业务迁移、开发反馈和测试结果推动局部优化。

本轮重新执行 Legacy 187/187、Target 354/354 和 Both 535/535。26 对共同场景没有未批准差异。CD-02 和 CD-ROLE-02 保留各自的双端行为。下文历史报告中“Oracle 差异为空”仅指比较器的未批准差异列表。[交接报告](../services/multisim/test/docs/evidence/code_maintainability_handover_20261216/README.md) · [当前实现定位](SIM_Development_Guide.md#target-reverse)

<a id="code-maintainability"></a>

## 代码可读性与基础机制简化（2026-12-15）

状态为 **MULTISIM_CODE_MAINTAINABILITY_REFINEMENT_COMPLETE**，只覆盖 Linux Host。本专项不改变架构职责、业务语义和产品接入状态，也不代表任何业务任务完成。
[优化报告](../services/multisim/test/docs/evidence/code_maintainability_20261215/README.md)

完整验收候选 `34e388a95a9869150f2fd1aedc554c69f6acc877`：Legacy 187/187、Target 354/354、Both 535/535，Oracle 差异为空；ASan/TSan、架构/GN、完整性、technical 和变异测试通过。

新增业务入口时，按[准入方式](SIM_Development_Guide.md#module-admission)选择准入函数。

## B. 已完成

- AF-1 核心架构签收：T/A 事实 Owner、原票、Binding、角色准入、资源资格和关闭契约。
- AF-2 M1～M9：正式 SimModule 对象图、账户发现、Primary、Voice/SMS/Data、
  资料/IMS/号码、Reload、UnlockPuk/IMSI、共享资源和独立回归已建立 Host 样板。
- AD-01～AD-04 与已批准的
  [CD-01](reference_archive/architecture/AF2_Compatibility_Decisions_Approved_20261126.md#cd-01)、
  [CD-02](reference_archive/architecture/AF2_Compatibility_Decisions_Approved_20261126.md#cd-02)、
  [CD-03](reference_archive/architecture/AF2_Compatibility_Decisions_Approved_20261126.md#cd-03)
  和 [CD-04](reference_archive/architecture/AF2_Compatibility_Decisions_Approved_20261126.md#cd-04)
  已进入兼容回归。
- Legacy/Target 双后端、共享 Scenario、精确 Oracle、架构/GN/迁移护栏、
  ASan/TSan 适用样板、VS Code/LLDB 调试链路已建立。
- CLI/LLDB、编辑器发现与 Legacy Primary 证据加固专项完成。原始自动化采集
  保留当时的 `GUI_NOT_RUN`；后续指定场景
  `RealSimPrimary.C0CoreToRealManagerAndController` 的 Windows VS Code
  Testing 面板 Debug Test 为 `GUI_MANUAL_VALIDATION = PASS`，来源为
  `ARCHITECTURE_OWNER_MANUAL_CONFIRMATION`。该结论只覆盖这一 Legacy C0
  场景，不证明全部 Legacy/Target GUI、产品设备或 HIL 通过。
- 五组一级目录 `account`、`role_assignment`、`card`、`device`、
  `infrastructure` 及源码/测试导航已固定。

固定候选 `c2480eb29b18ec8a214096f9ad120f80e2715a4d` 的最终 Host 证据：
Legacy 152/152、Target 281/281、Both 24/24、12 个冻结 Oracle、Oracle
differences=0；架构、GN、migration、integrity、technical、execution audit、
editor discovery、mutation 均通过。Target ASan/TSan 为相同输入范围 16/16；
Legacy ASan 仍受既有 Host FFRT/产品符号限制，保持 BLOCKED。

完整时间线和原始固定输入移入
[执行历史](reference_archive/execution/SIM_Refactor_Execution_History_20261130.md)；
候选原始证据见
[AF-2 M9 evidence](../services/multisim/test/docs/evidence/af2_m9_architecture_ready_20261130/README.md)。

## C. 当前有效架构基线

- Account、Card、Role Assignment、Device 各自拥有业务事实；公共 Request、
  Store、Adapter、Compatibility、Assembly 没有业务写权。
- 对外身份与内部实现身份分离；稀疏 `simId` 合法。
- Binding、Owner、Session、epoch/request/step/attempt 和 route 按原请求保存；
  晚到结果只能结清原责任。
- CD-01～CD-04 兼容行为只在对应 Host/外部契约范围生效。
- Radio/卡命令先取得 `SimResourceBarrier`；等待返回、设备返回、通道关闭和
  资源静止分别证明。
- Stop/Drain 必须覆盖已接纳业务、Owner/Store/请求、设备责任和共享宿主生命周期。
- eSIM Profile 协议/库存归 Card，已接纳绑定归 Account，偏好归 Role
  Assignment；不复制高层 66250 状态机。
- 生产切换按完整 WU 关闭初始化、重载、后台、恢复、厂商入口和查询回写；
  不允许出现双 writer、双执行或双重试。

详细规则见[架构快速指南](SIM_Architecture_Quick_Guide.md)。
阶段取证和定向 Host 闭环见[迁移审计时间线](reference_archive/execution/SIM_Refactor_Execution_History_20261130.md#migration-audits-20261202)。

## D. 领取任务

开发人员按领取指导书确认领取人和执行阶段，分工参考迁移总览。各阶段能否开始查任务准入视图，证据和源码位置查任务 JSON。 [领取指导](SIM_Developer_Task_Onboarding_Guide.md#claim) · [当前开发重点](SIM_Migration_Overview.md#current-work) · [任务准入视图](SIM_Claimable_Tasks.md) · [任务 JSON](SIM_Migration_Tasks.json)

## F. 禁止重复开展

- 已关闭的 AF-1 架构设计收敛、AF-2 M1～M9 Architecture Ready。
- 已批准的 AD-01～AD-04、CD-01～CD-04。
- 已关闭的 Legacy C0 失败修复、CLI/LLDB Debug、Legacy Primary 证据加固、
  M9 分支收敛和测试导航整理。
- 发现新缺陷时只建立针对该缺陷的最小修复与验证，不重开整个专项。

## G. 产品接入边界

以下任一未完成时不得宣称产品或最终迁移 PASS：真实 Provider 事务/权限与
读取因果；RIL/HDI 厂商实现、资源结束和硬件静止；Core/SA/IPC/初始化顺序；
原生 `hb`、条件编译、SO/ABI/CFI/卸载；eSIM/vSIM/66250/通信共享外仓契约；
真实设备/HIL；WU-01～WU-09 所有写入口、执行入口、后台、恢复和旧重试退出。

Host ASan/TSan、Oracle 或 GUI 的通过结论只覆盖已记录的输入、二进制和场景。

## H. 最近状态更新

| 项 | 结果 |
| --- | --- |
| Git 可达性 | 审查输入 `bab197e9573ef9ce9c7c81faf33746b0b4ecf273`；历史恢复块已重新核对 |
| SetPrimarySlotId | Legacy Host 恢复原入口后 152/152 + CI Admission；Target 281/281、Both 24/24、12 个 Oracle 场景 differences=0。Proxy/Stub helper 用例被独立审查判为非生产入口测试并删除 |
| Legacy 入口审查 | `6172c7adb`、`d6b895cb1` 的 Legacy 生产 helper 已撤销；真实 Proxy/Stub 测试移入既有 OHOS 原生 gtest，当前环境不将其标为已运行 |
| 上游同步验收 | Legacy 实装官方增量，Target 适配调用方可见槽数。Legacy CI Admission 155/155，Target 282/282，Both 26/26，13 个 Oracle 场景零差异。原生产品验收 BLOCKED。 [测试 SHA 与证据](../services/multisim/test/docs/evidence/upstream_sync_20261202/README.md) |

### Linux 生产宿主集成替换设计

输入 `1aa7b981967313c2ed0cd0d5cafdcc491c754322`。本轮建议设计交接状态为
`MULTISIM_LINUX_REPLACEMENT_ARCHITECTURE_DESIGN_READY`。P6.2-T01-A 既有能力
保留。本轮确定真实消费入口、双配置、Target SO 兼容桥和发布/关闭路径，
并记录当前 Host 探针。相同入口的完整替换仍缺真实 Manager 适配，Probe 5 为
`BLOCKED`。按专项工作包验收 G01～G14 后才可登记
`MULTISIM_LINUX_INTEGRATION_REPLACEMENT_READY`，产品门禁和 WU 状态继续查任务 JSON。
[设计](reference_archive/architecture/SIM_Linux_Host_Integration_and_Replacement_Design.md) ·
[本轮证据](reference_archive/execution/SIM_Linux_Host_Replacement_Probe_Evidence.md)

### Linux CMI IMS 读取替换专项

Linux 专项达到 `MULTISIM_LINUX_FIRST_REAL_REPLACEMENT_READY`。共用现行 CMI 的
Legacy 与 Target Host ELF 已通过 IMS 真实入口、Oracle、ELF、回归及 Sanitizer 验证。
完整宿主启动、产品门禁及 WU 写权沿原任务台账。
[实施及验证状态](../services/multisim/test/docs/evidence/linux_first_real_replacement/README.md)

### Linux 统一宿主装配与生命周期

Linux eSIM-off Host 达到 `MULTISIM_LINUX_HOST_LIFECYCLE_READY`。Legacy 与 Target
复用相同 `SimReplacementHostLifecycle` 发布/封口/撤发事务；Target 仍唯一从
`CreateSimServiceModule` 进入真实常驻 SO，Legacy 继续使用原 `SimManager`。
CMI 只为当前 IMS 直连入口增加代次令牌、查询准入帧和条件撤发。对象已创建、
已发布、入口关闭和安全撤发分别可观察，旧代 token 不能撤销新代，未撤发图不能
建立后继实例。Shared RIL/Radio 仍由 Host 持有，SIM Stop 只释放自身图及订阅。

两配置分别在同一进程完成 A 到 B 的真实重建。Target 还以 SO 内 EF 设备责任验证
Drain 失败保活、完成后重试、旧 ticket 不能进入新 epoch。新增六个 Host 生命周期
场景通过；Target 全量 300/300，Both/Oracle 15 个场景、30 次执行零差异，生命周期
ASan/TSan 6/6。正式产品启动、SA/Binder、eSIM-on、真实 HDI 资源结束和 P6.1
产品门禁仍保持 `PRODUCT_GATED`，不得据此宣布完整替换或 WU 写权切换。

### CoreManagerInner Host 兼容专项

Linux Host 生命周期候选进一步收敛为 `MULTISIM_CORE_HOST_COMPATIBILITY_READY`。
`CoreManagerInner` 的 `.cpp/.h` 恢复为 IMS 生命周期修改前的生产字节；Registry、
发布代次、调用准入、Drain 和撤发只属于替换 ELF 的 `CoreManagerInnerHostLifecycle`。
Host 通过该测试专用边界持有已接纳帧，再调用原
`CoreManagerInner::QueryImsSwitch`。默认 Legacy 没有额外 Registry、锁、分配或
Host 关闭状态，`OnInit` 仍始终设置全就绪，空 Manager 仍保留原返回/out。

隔离 CMI 微基准分别对 `6d1f0b8`、`fe86d3b2` 和修正候选执行五轮交错测量。
基线/候选每次查询均为 0 次普通 C++ 分配；上一轮 Host 侵入实现为每次调用
一次分配。五轮平均单次中位时间约为 9.50 ns / 440.03 ns / 9.85 ns，
P95 约为 11.33 ns / 497.09 ns / 12.76 ns。该数据只说明 Host 微基准，
不作为产品 OpenHarmony 性能证明。

### Linux CMI 默认角色专项

执行基线为 `57d1ec7b6cb9302c59c1d199af66a7c1f17d3f99`。九个 CMI 角色入口已接到
同一 Host 生命周期和 Target 私有 SO 接口。P3.5-T01、P3.5-T02 的产品迁移状态沿用任务台账。
本轮 Linux Host 里程碑为 `MULTISIM_LINUX_DEFAULT_ROLE_COMPATIBILITY_READY`。
CD-ROLE-01、CD-ROLE-02 与 CD-ROLE-03 已由项目架构裁决。合法空槽可设置 Data。
Target 只对已确认身份发送订阅广播。Voice/SMS 以独立 unset 保留不同查询投影，合格的
Current Provider Reload 按实际列恢复偏好。历史 Legacy 外层发布记录由 Oracle 保留。
原 124 条观测保留。Both/Oracle 19 个场景、38 次执行通过，未批准差异为 0。
Legacy Admission 179/179，Target Admission 310/310，Target ASan/LSan 和 TSan 各 12/12。
Linux 结果与原生产品、CellularData 消费者和生产写权的验证分别记录。

**现行范围裁决。** 先前提出的跨仓私有接线及 CellularData 完整 Host 联验仅为历史探索，
未形成生产改动，现已停止作为实施方案。完整外部 Host 联验不构成 Primary 或其他无依赖
关系的 SIM 业务的前置条件。外部仓库按[部件开发约束](../AGENTS.md)只读取证，原生产品
验证和生产写权门禁继续适用。

**CD-ROLE-02 的外部影响待裁决（LD-05）。** SIM 内部只对有效账户广播的裁决保持生效。 省略空槽订阅广播可能使真实 CellularData Handler 遗漏数据许可及
APN 建连或清理评估。它通过 Core CommonEvent 回调重读默认槽，现有账户回调只刷新客户端
缓存。既有 SIM 验收仅覆盖已登记的 Host 范围，外部兼容性仍待产品证据和独立业务裁决。
[业务裁决](../services/multisim/test/docs/Default_Role_Compatibility_Decision.md) ·
[运行入口](SIM_Test_Engineering_Developer_Guide.md#linux-default-role-replacement) ·
[本轮验证](reference_archive/execution/SIM_Linux_Default_Role_Replacement_Report.md)


## I. 历史 G2a 恢复检查点

<!-- sim-refactor-recovery-v1 -->
```json
{
  "schema_version": 1,
  "main_baseline": "5eed2181628e9e74f618231007d927ebd5cb92cd",
  "g2a_base": "9f58c9727c7455d01cae6b739e75db7b294a6358",
  "g2a_branch": "work/g2a-readonly-checkpoint-20261030",
  "g2a_commit": "cc787945792527eeb94bc20a5e955315d6269e83",
  "evidence_path": "telephony_core_service/test/systemtest/configs/g2a_checkpoint_evidence.json",
  "required_code_paths": [
    "telephony_core_service/services/core/src/legacy_sim_query_binding.cpp",
    "telephony_core_service/services/multisim/application/query/real_sim_count_query.cpp",
    "telephony_core_service/test/systemtest/scripts/run_g2a_query.py",
    "telephony_core_service/test/systemtest/scripts/audit_initialization.py",
    "telephony_core_service/test/systemtest/scripts/prepare_dependencies.py",
    "telephony_core_service/test/systemtest/scripts/prepare_openssl.py"
  ]
}
```

该块仅固定历史祖先和 G2a 只读证据，不是当前 HEAD，也不循环记录本文
自身提交 SHA。历史路径可以从检查点恢复；当前源码路径以五组目录和迁移
记录为准。恢复工具验证 Git 可达性与已保存证据，不能替代当前业务测试。
