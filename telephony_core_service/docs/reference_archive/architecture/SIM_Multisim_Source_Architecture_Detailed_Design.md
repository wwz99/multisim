# SIM 目标架构：源码结构与功能详细设计

| 项目 | 内容 |
| --- | --- |
| 文档版本 | 0.8，角色写集合和异步步骤的源码映射（AF-1 核心架构已签收，其他目标按各自状态） |
| 更新日期 | 2026-11-19（按 bcc1614fd 复核共享准入和完成领取，历史验证沿用各自输入）；2026-11-23 在 §3.2、§7～9、§11、§19 追加 AF-1 补充契约，当时为 PROPOSED，输入 08d6e6f77，源码事实取自 632f6a2a8；2026-11-24 同步[AF-1 签收记录](SIM_Target_Architecture_Design_v1.2.md#af1-architecture-design-signoff) |
| 源码范围 | bcc1614fd 模块为 91 文件（64 头、25 源、BUILD.gn、README.md），M9.3 工作树新增一个请求机制源文件；重复目录设计副本已退役；首次G2a之前的B+输入为88文件；生产能力来源见§17 |
| 输入基线 | B+文件移动输入5404aefe、首次G2a源main 9ab1e976及历史实现cc787945均为固定溯源；实际代码点和测试证据见[执行状态](../../SIM_Refactor_Execution_State.md#current-status) |
| 当前状态 | 当前生产已回退G2a接入，原成熟SIM继续执行；G2a Core/Binding仅为测试参考，旧合入记录保留为历史。25个source_set全testonly，产品准入和写权迁移未完成，当前状态见[执行状态](../../SIM_Refactor_Execution_State.md#current-status) |
| 权威范围 | 落实主设计的源码组织、功能映射与依赖规则；上位边界由SIM-TGT-001维护，公共契约和功能/WU清单仍由原文维护，未增加批准状态 |

**文件存在、语法可检查和有限纯规则通过，均不等于目标业务已经实现。** 原生产仍位于`services/sim/`。本文保留原21个显式导航锚点，区分当前与稳态目录、刷新方法/构造及实现状态；不据源码目录数量建立新的上下文、SO或进程。

当前逐文件输入摘要、去向和职责以[source_migration.json](../../../services/multisim/test/cases/architecture/source_migration.json)的layout_revision（88项）及additions（G2a两项）为准；原73文件及layout_history中的前轮布局溯源保留。

2026-11-09用户明确调整测试物理位置：重构新增的四个测试工程、独立GN、脚本、Fake/Oracle、设计资料与证据统一置于 `services/multisim/test/`，恢复工具置于 `services/multisim/tools/`。当时90文件指**业务骨架**；基线清单及 M9.3 增量见§3.1，不包含这两个辅助目录；当时业务六组、25个逻辑源集及事实所有权不变；当前物理布局采用五组方案。辅助目录与运行入口见[测试导航](../../../services/multisim/test/README.md)，测试文件移动由[专属映射](../../../services/multisim/test/docs/archive/relocation/relocation_manifest.json)记录，不改写业务源迁移清单或历史证据。独立host构建通过显式入口选择；原产品/测试源表本轮不作修改，业务头不得依赖测试文件。

## 目录

1. [范围、依据与状态口径](#scope)
2. [整体结构与职责边界](#architecture)
3. [当前完整源码与最终目标目录](#source-tree)
4. [分层与依赖规则](#dependencies)
5. [身份、目标与槽目录](#identity)
6. [T：账户与连接拓扑](#topology)
7. [A：角色与资源分配](#assignment)
8. [应用编排机制与短请求](#application)
9. [R：完整生产卡运行支撑](#runtime)
10. [C/I：兼容入口、导出与技术适配](#integration)
11. [H：SIM侧装配与宿主契约](#assembly)
12. [业务流程：设置显示号码](#set-number)
13. [业务流程：号码查询与独立回写](#query-number)
14. [业务流程：普通SIM激活](#activation)
15. [业务流程：Primary切换与Data联动](#primary)
16. [状态、并发、失败与恢复](#consistency)
17. [原功能迁移与生产接入](#migration)
18. [IDE阅读与开发定位](#reading)
19. [未实现内容与局部设计缺口](#gaps)
20. [检查记录与验证限度](#verification)
21. [附录：逐文件功能及实现状态](#inventory)

当前阅读提示：§3.1是本轮核对的实际文件树；§10/20/21内G2a产品接入与早期数量按其历史日期解释。当前测试开发用[TEST_F与两个公开头](../../../services/multisim/test/README.md)，平台实现只在framework/internal；原生受控组件与实际SA/IPC为不同验证层次。

跨形态接缝按[主设计](SIM_Target_Architecture_Design_v1.2.md)§3.2.1/7.2.1/10.4/13.5/17.4执行设计约束：H静态端点目录、Card会话与观察、Account绑定、Role Assignment角色、Device实际资源分别负责。来源代次、域外开关/共享参数Owner及检测窗口须有产品证据才实施；不新建EndpointManager、公共ID或空目录，具体端口仍按Owner与真实切片补齐。

<a id="scope"></a>

## 1. 范围、依据与状态口径

生产仍使用[`services/sim/`](../../../services/sim)；目标源码位于[`services/multisim/`](../../../services/multisim)。本轮按已提交五组目录方案组织既有骨架（历史B+六组路径只作追溯），同步GN/include/测试及导航；不转移活动写权、不变更公开API/ABI/IDL/schema。既有纯规则不因此成为新生产实现。最终multisim完整替代sim；Attach/旧实现桥仅供迁移，稳态不保留两套生产执行路径。

依据为[目标主设计](SIM_Target_Architecture_Design_v1.2.md)、[流程对照](../business/多SIM架构重构_设计说明与业务流程对照.md)及[独立评审记录](../history/reviews/SIM_Target_Architecture_Independent_Review_2026-10-29.md)。[功能/WU清单](../migration/SIM_Architecture_Refactor_Design.md)继续维护SIM-001～062及子项和WU-01～09；本文解释当前源码，不另建目标主规范。

主设计§4.1/§4.2与§6.5的T/A事实Owner、O机制及安全裁决继续有效；本文§3.2/§4落实主设计§6.6。目录实施依据[原A/B+/C决策](../history/reviews/SIM_Multisim_Source_Directory_Architecture_Decision_2026-10-31.md)及[独立决策](../history/reviews/SIM_Multisim_Source_Directory_Architecture_Decision_Independent_2026-10-31.md)，本轮用户授权采用局部修订B+；两份历史ADR保持Proposed，整体架构及运行政策审批不因此改变。历史Opus/Gemini意见保留在§4.3，不再提供竞争的当前树。

| 状态 | 本文含义 |
| --- | --- |
| 有限纯实现 | 确有可链接规则，例如绑定版本、字段接纳、观察资格、进度归属、Primary计划或资源状态；没有设备/平台接入 |
| 构造/绑定 | 实际C++表达依赖和窄结果出口，不表示工厂可创建并启动生产 |
| 声明/伪代码 | 有输入输出和步骤，但对应业务方法未定义，不能提供可用业务 |
| 计划复用 | 成熟能力仍在旧目录，本骨架不复制算法或暗中启用第二执行路径 |
| 外部缺口 | 匹配provider、厂商结束保证、66250任务、产品Port/并发证据等，仅阻塞实际依赖切片 |

<a id="architecture"></a>

## 2. 整体结构与职责边界

| 责任 | 唯一拥有的事实/规则 | 关键排除 |
| --- | --- | --- |
| T | 账户身份、current/historical资料投影、绑定与空位置revision、发现接纳资格、槽激活进度 | 原始设备状态、A角色、R设备租约 |
| A | 默认角色及独立投影、Primary/Data参数和意图、切换transition、业务重试 | 卡身份、完整数据连接、原协议session |
| O | 各用例私有请求/步骤/等待/效果/终态机制 | 业务进行中视图、统一发令或重试中心 |
| R | 原卡/安全/EF/Records/电话簿/STK/eUICC协议，原始观察、会话、加载成员与实际资源 | T/A事实的旁路写者 |
| C | 原入口、调用者、旧查询投影、同步/回调/内部完成分路 | 可独立写业务的镜像 |
| I | 跨Owner的技术连接/重连、参数访问等客户端；专属业务适配随Owner | 角色策略、账户缓存、虚构全局事务；不是全体Adapter的集中目录 |
| H | 对象身份、共享RIL、epoch、目录、端口装配、发布与匹配销毁 | 新业务Owner或第二套RIL/成熟对象 |

运行调用为`C → T/A用例 → R/I窄端口`，PIN/EF/本地Profile则进入R相应能力的具名应用入口；结果经`MsisdnResultSink/ActivationResultSink/RadioResultSink`返回发起者，R观察经`CardObservationSink`进入T。R不再引用具体应用服务。T/A跨Owner只用公开窄契约（入站由提供方发布、出站由消费方定义），父子请求不嵌套等待、不持有对方聚合。

<a id="source-tree"></a>

## 3. 当前完整源码与最终目标目录

### 3.1 当前工作树：已存在的完整业务文件清单

当前物理组织遵循[五组目录设计方案](SIM重构代码目录结构设计方案.md)，替代历史B+六组布局。bcc1614fd 的 91 个模块文件包含 89 个 C++ 单元及 BUILD/README。M9.3 将 AcceptResult 的定义由 assignment_service.cpp 移至原 request_mechanism 逻辑目标，变为 90 个 C++ 单元（共 92 文件）。至 `82a76db12`，B/C1 在 device/resource 增加 ResourceRadioRuntime 的头和实现，计 92 个 C++ 单元，共 94 文件；`role_assignment/assignment_store_adapter.cpp` 是 C0 系统参数兼容实现的首个已授权新增业务源，不承担 SIM 账户数据库职责；test/tools另列，不计入该数字。25个逻辑source_set及依赖边、public/visibility和testonly状态保持。G2a业务查询源仅由testonly目标验证，Core/Binding参考实现在test/framework/internal/host/g2a_reference，不由产品源表接入。M3 基线共 99 文件，含 97 个 C++ 单元。M7B 共 103 文件，含 101 个 C++ 单元，新增 MSISDN 执行组件位于现有 runtime_core 目标。M6 共 101 文件，含 99 个 C++ 单元，新增 `account/topology_metadata.cpp` 与 `infrastructure/compatibility/api/legacy_account_entry.cpp`，分别沿用 T 用例和 C 兼容目标。`card/runtime` 的 CardObservationRuntime 独立接入实时观察，完整 CardRuntime 暂作为其他能力的过渡落点。

WP-05 集成候选核对当前 `services/multisim` 工作树（test/tools除外）为共111文件，其中109个 C++ 单元；扣除 M9.3 已授权的 5 个实现增量后为106个模块文件、104个 C++ 单元。2026-12-14 多卡演进架构契约在 `device/resource` 新增 `activation_capacity_admission.h/.cpp` 后，扣除同一组已授权增量为108个模块文件、106个 C++ 单元。该统计随实际生产源演进刷新，不作为新增生产接入或产品验收声明。

按当前源码复核，排除 test 和 tools 后共126文件，其中122个 C++ 单元。新增的 8 个 Card Records 编解码文件位于 `card/records/codec/`，包括 CPHS、GSM/UCS 名称、号码 BCD 和 PLMN/TLV 各一组头文件和实现。这些文件登记在现有 `runtime_core` 源表。上面的数字保留为各历史提交的快照。

```text
services/multisim/
├── BUILD.gn
├── README.md
├── account/
│   ├── account_registry.cpp
│   ├── account_registry.h
│   ├── account_role_planning_port.h
│   ├── account_store.h
│   ├── account_store_adapter.cpp
│   ├── account_store_adapter.h
│   ├── account_types.h
│   ├── activation/
│   │   ├── activate_sim_use_case.cpp
│   │   ├── activate_sim_use_case.h
│   │   ├── activation_assignment_port.h
│   │   ├── activation_hook_adapter.h
│   │   ├── activation_progress.cpp
│   │   ├── activation_progress.h
│   │   └── activation_runtime_port.h
│   ├── binding_index.cpp
│   ├── binding_index.h
│   ├── discovery/
│   │   ├── card_observation_port.h
│   │   ├── discovery_observation_ledger.cpp
│   │   └── discovery_observation_ledger.h
│   ├── legacy_entry.h
│   ├── number/
│   │   ├── number_query_host_port.h
│   │   ├── set_show_number_use_case.cpp
│   │   ├── set_show_number_use_case.h
│   │   ├── show_number_completion_port.h
│   │   ├── show_number_plan.cpp
│   │   ├── show_number_plan.h
│   │   ├── show_number_query.cpp
│   │   ├── show_number_query.h
│   │   └── show_number_runtime_port.h
│   ├── topology_requests.h
│   ├── topology_service.cpp
│   └── topology_service.h
├── card/
│   ├── esim/
│   │   ├── legacy_profile_result.h
│   │   ├── local_card_requests.cpp
│   │   ├── local_card_requests.h
│   │   └── profile_requests.h
│   ├── records/
│   │   ├── ef_requests.h
│   │   ├── load_session.cpp
│   │   └── load_session.h
│   ├── runtime/
│   │   ├── card_observation_runtime.cpp
│   │   ├── card_observation_runtime.h
│   │   ├── card_runtime.cpp
│   │   ├── card_runtime.h
│   │   └── result_sinks.h
│   ├── security/
│   │   └── pin_requests.h
│   └── state/
│       ├── session_registry.cpp
│       └── session_registry.h
├── device/
│   └── resource/
│       ├── activation_capacity_admission.cpp
│       ├── activation_capacity_admission.h
│       ├── resource_barrier.cpp
│       ├── resource_barrier.h
│       ├── resource_radio_runtime.cpp
│       └── resource_radio_runtime.h
├── infrastructure/
│   ├── assembly/
│   │   ├── exports/
│   │   │   ├── sim_host_ports.h
│   │   │   └── sim_module_factory.h
│   │   ├── host_ports.h
│   │   ├── manager_publication.h
│   │   ├── sim_module.h
│   │   ├── sim_module_factory.cpp
│   │   ├── sim_module_factory.h
│   │   ├── slot_catalog.cpp
│   │   └── slot_catalog.h
│   ├── compatibility/
│   │   ├── api/
│   │   │   ├── legacy_boundary_ports.h
│   │   │   ├── legacy_primary_entry.cpp
│   │   │   ├── legacy_sim_facade.cpp
│   │   │   ├── legacy_sim_facade.h
│   │   │   ├── real_sim_count_query.cpp
│   │   │   └── real_sim_count_query.h
│   │   └── events/
│   │       ├── completion_cell.h
│   │       ├── legacy_completion.cpp
│   │       ├── legacy_completion.h
│   │       ├── legacy_output_adapter.cpp
│   │       └── legacy_output_adapter.h
│   ├── request/
│   │   ├── request_context.h
│   │   ├── request_ref.h
│   │   ├── runtime_operation_store.cpp   # M9.3 请求机制增量
│   │   └── runtime_operation_store.h
│   └── sim_identity.h
├── role_assignment/
│   ├── account_role_protocol.h
│   ├── assignment_aggregate.cpp
│   ├── assignment_aggregate.h
│   ├── assignment_output_adapter.h
│   ├── assignment_requests.h
│   ├── assignment_service.cpp
│   ├── assignment_service.h
│   ├── assignment_store.h
│   ├── assignment_store_adapter.h
│   ├── assignment_types.h
│   ├── legacy_entry.h
│   ├── primary/
│   │   ├── primary_execution.h
│   │   ├── primary_switch_plan.cpp
│   │   ├── primary_switch_plan.h
│   │   ├── primary_topology_port.h
│   │   └── radio_execution_port.h
│   ├── profile_preference_port.h
│   └── role_selection.h
├── test/（测试树另见test/README.md）
└── tools/（恢复工具）
```

逐文件当前/目标Owner、GN、风险和输入摘要见[迁移映射](../migration/SIM_Directory_Migration_20261112.md)及 directory_migration_20261112.json；完整含测试/tools文件树随该批证据保存。

<a id="target-tree"></a>

### 3.2 最终稳态能力树（含尚未迁入的计划目录）

采用五组目录，目录与逻辑Owner、GN target、SO、对象分开。下树标注“计划”的能力尚无对应成熟实现，不创建空目录；当前完整文件以§3.1为准。`.h/.cpp`就近，业务契约、纯规则和适配由精确target隔离，不机械建立include/src或四层目录。

```text
services/multisim/
├── BUILD.gn / README.md
├── account/                         # T：纯账户/绑定、契约/Store及受控TopologyService
│   ├── discovery/                   # 发现/重载/联合建行；未来Detect/Carrier资料接纳
│   ├── activation/                  # 普通/force/卫星流程、进度与Hook
│   ├── number/                      # 号码用例、查询/后台回写、执行与结果契约
│   └── profile/                     # 计划：名称/标签/IMS资料，不是eUICC Profile
├── role_assignment/                  # A：纯角色规则、聚合、契约/适配、AssignmentService
│   ├── default_roles/               # 计划：Voice/SMS/Data，各自原提交轨迹
│   └── primary/                     # 模式计划、执行/拓扑契约；未来参数恢复/业务重试
├── card/                            # R卡能力；无总Manager或总状态
│   ├── state/                       # 卡应用SessionRegistry；成熟卡态/失效待迁入
│   ├── security/                    # PIN契约；PIN/PUK/PIN2/锁/认证待迁入
│   ├── records/                     # LoadSession/EF契约；成熟卡型File/Refresh/LOADED待迁入
│   │   ├── files/                   # 计划：低层EF Controller与卡型I/O
│   │   └── codec/                   # 计划：精确共享编码/TLV子集
│   ├── phonebook/                   # 计划：ADN/FDN/PBR/ANR/IAP；低层adn_io独立target
│   ├── sms_storage/                 # 计划：卡短信存储，非完整短信业务
│   ├── stk/                         # 计划：Toolkit专属会话/命令/事件
│   ├── carrier/                     # 计划：订阅相关运营商能力，非全Telephony配置中心
│   │   ├── config/                  # 计划：ConfigCache/Parser/APN与专属适配
│   │   ├── matching/                # 计划：Tracker/Loader/规则；账户字段交T
│   │   └── privilege/               # 计划：证书/TLV/ARA-M通道
│   └── esim/                        # 现有本地Profile请求/双结果；成熟Manager/File待迁入
│       ├── profile/                 # 计划：Profile/Port协议/库存；绑定事实仍归T
│       ├── channel/                 # 计划：AID/APDU/逻辑句柄/原请求关联
│       └── provisioning/            # 计划：本地认证/BPP/安装原语与OSU接缝
├── device/                          # R设备执行与真实资源，无账户/选卡决策
│   ├── radio/                       # 计划：Radio协议session/phase、激活/Primary执行
│   └── resource/                    # ResourceBarrier：lease/fence/结束与恢复证据
├── infrastructure/                  # 技术机制与系统边界，无业务写权
│   ├── compatibility/
│   │   ├── api/                     # 原入口与只读查询
│   │   └── events/                  # 旧完成/结果与通知交付
│   ├── assembly/                    # 模块创建、宿主注入、发布/销毁、只读catalog
│   │   └── exports/                 # 精确forwarding，不改变公共ABI
│   ├── request/                     # Owner各自使用，无中央请求调度
│   └── sim_identity.h               # 纯类型，无全局映射
├── test/                            # 防护网
└── tools/                           # 恢复工具
```

稳态不设device/session：现SessionRegistry是卡应用代次/期望Owner，Radio协议会话就近属于device/radio。未来确有独立设备会话实现，再凭状态/失效责任裁决，不预建抽象。card/runtime中的CardRuntime是过渡接缝，稳态逐步退化为有限绑定接口；其Session/Load/Resource等成员尚未完成能力拆分，目录搬迁不构成解耦完成。

**AF-1 补充（AF-1 已签收）。** CardRuntime 不实现 RadioExecutionPort，也不持有资源屏障；A 的 Radio 执行端口由 device 的执行适配实现并经 H 注入，见[§11](#af1-sim-module)。632f6a2a8 的 CardRuntime 仍声明该端口并持一个未使用的 ResourceBarrier 成员，属于待退的过渡状态。

### 3.3 历史B+输入到六组布局（非当前路径）

| 输入目录/文件族 | 本轮落点 | 保持的责任及约束 |
| --- | --- | --- |
| topology/accounts、根服务、api及通用Adapter | account根；场景契约就近 | T纯规则仍由topology_domain隔离，AccountStore单一物理store，无T/A双写 |
| topology/discovery、activation、account_profile | account/discovery、activation、number | 当前六个资料文件都是号码；未来名称/IMS才进入profile |
| assignment/domain、api、adapters、account_roles | card_selection根；Primary契约就近primary | 原纯规则/契约/用例target不合并；A不持设备租约 |
| assignment/primary | card_selection/primary | 模式/偏序计划仍属Application，原类型与方法不重命名 |
| runtime/session、state、records、euicc及local_card_requests | card/state、security、records、esim | 同一卡应用Session和原Profile请求身份；PIN/EF不强制绕T/A |
| runtime/resource | device/resource | 唯一真实共享域屏障，卡/槽对象不各复制一份 |
| runtime/card_runtime、result_sinks | integration/lifecycle | 过渡绑定接缝；成员/类型/逻辑runtime target保持，非H业务状态 |
| compatibility/api/门面、共享output | integration/api、events | 原检查、队列、完成/通知语义；Profile专属双结果就近card/esim |
| assembly、include两个导出头 | integration/lifecycle、lifecycle/exports | 同对象/共享RIL/原发布与匹配销毁；repository_exports白名单保留 |
| foundation纯值/catalog、orchestration | support、support/request | H建只读catalog；O应用机制独立，Domain不依赖机制 |

B+原88项的旧路径、输入摘要、新路径和职责以既有[source_migration.json](../../../services/multisim/test/cases/architecture/source_migration.json)的layout_revision为准；G2a两项另在additions追溯历史检查点，不改写该输入；保留前两轮溯源，不另建平行迁移表。无源文件的profile/default_roles/radio等计划目录不创建。


上述为历史转换与原输入追溯，当前五组迁移在[新映射](../migration/SIM_Directory_Migration_20261112.md)，不据旧表新增目录。

### 3.4 业务可发现性与本轮裁决

此前accounts/account_profile的局部改名是历史切片；历史批次按完整SIM替代目标采用修订B+；当前物理目录采用五组方案。A保留已有围栏、短期改动最少；C让具体能力直接可见，但初次阅读缺少Card/设备的功能地图。历史六组方案接受一层card导航，使业务术语与整体结构同时可理解；这是一项静态定位判断，没有开发耗时、Token比例或独立冷启动实验数据。

| 任务 | 首选位置与必要阅读 | Owner与误改防线 | 现有验证入口/后续缺口 |
| --- | --- | --- | --- |
| T1 插卡/发现/激活 | account/discovery、activation → card/state/records | T身份/active、A准入、R观察执行；不在Card代写账户 | topology/assignment/runtime_protocol；真实插拔/force/卫星差分待建 |
| T2 默认卡/Primary | role_assignment → primary → device/radio（计划） | A角色/重试，Device协议及资源；不把参数恢复当硬件回滚 | assignment/resource/runtime_protocol；产品四模式差分 |
| T3 号码/MSISDN | account/number → card/records | T账户号码与R卡缓存分责；查询回写仍是独立请求 | topology/runtime_protocol；卡→DB→双缓存/通知与IMPU读源差分 |
| T4 PIN/PUK/锁 | card/security → card/state | 卡安全结果/剩余次数，不依赖账户存在 | runtime_protocol及原sim_state_handle测试；真实恢复待验 |
| T5 电话簿/STK/卡短信 | card/phonebook、stk、sms_storage（计划） | 专属缓存/会话，复用低层EF/ADN；不新增总CardManager | 原sim_gtest及对应能力测试；成熟能力未迁入 |
| T6 Profile/Port/APDU | card/esim → card/state、device/resource | 卡协议、T绑定、A偏好、Device租约分开；不误入account/profile | 四套规则与原esim测试；ARA-M共享域/迟到Close待验 |
| T7 三卡到四卡 | infrastructure/assembly/slot_catalog、H装配 → T绑定/A候选/Device资源 | catalog只读配置，不是动态路由Owner | topology/assignment/resource；容量宏与产品矩阵另验 |
| T8 Modem/RIL调整 | device/radio/resource、card相关适配、infrastructure/assembly | 窄消息/codec共享；RIL不依整个Card/Device | 架构/GN与原RIL测试；设备结束/Feature需实测 |

具体文件入口见[README](../../../services/multisim/README.md)和§18。新能力没有文件时回§17原生产来源，不把计划树当实现；大型Service/Manager仍须按实际写点与WU拆解，不能借导航隐藏上下文膨胀。

<a id="dependencies"></a>

## 4. 分层与依赖规则

### 4.1 逻辑层与源码target边界（骨架已实施，生产仍待迁入）

Domain只包含纯模型/值/规则。Application存在于T/A场景包、R能力包的短请求以及独立编排机制target；目录名不是逻辑层。当前具体成熟对象的借用只出现在R/I/H，不反向进入T/A。独立契约target发布窄入站命令/视图及需要外部实现的消费契约；同一场景私有port就近存放，仅被跨模块实现者使用时才选取导出，禁止包含另一模块私有场景/聚合/Adapter头。

| 拟议target边界 | 允许的源码依赖 | 必须阻止 |
| --- | --- | --- |
| `sim_values`（身份、请求纯值、只读catalog精确白名单） | 标准库、纯身份/关联值和只读目录 | O容器、CompletionPlan、平台、T/A/R/C实现 |
| `request_protocol`（infrastructure/request内选取的协议头） | sim_values；CompletionPlan/RequestContext等无平台DTO/窄完成契约 | 可变Store、实际waiter/调用者对象、平台库或业务聚合 |
| `request_mechanism`（同物理目录内的容器实现） | request_protocol；Owner自有运行表 | 业务聚合、设备发令、重试、跨重启持久日志、平台等待设施 |
| T/A的`*_types`（Owner目录精确选取的纯契约） | sim_values；AccountReadView/DefaultRole等单一定义的纯枚举/DTO，整体成DAG | 私有聚合头、应用命令/Context、平台DTO |
| T/A的`*_contracts`（应用入站/执行契约） | 自身types、必要对方纯契约、request_protocol | 可变Store、具体Service/用例或可写聚合；不冻结“T永远高于A” |
| `*_domain` | sim_values、自身纯types及纯规则；不挂平台external_deps | 应用contracts、request_protocol/容器、callback/等待、RIL/DataShare/IPC/FFRT头 |
| `*_cases`（逻辑Application） | 本Owner domain、request_mechanism、所需T/A/R窄contracts | 对方cases/domain/adapters、R/I具体实现 |
| `*_adapters`、C输出 | 相应消费契约、实际技术客户端与平台 | 自有业务缓存、反向调用具体用例来隐藏代写 |
| R能力与治理实现 | sim_values、必要request_protocol/窄contracts，能力内用例可依request_mechanism及原平台/RIL接缝 | 具体T/A用例、C、重复共享资源Owner；纯codec不依赖整个R/RIL |
| C/monitor/facade | T/A/R及宿主窄contracts、C私有完成/输出 | 修改聚合或统一业务重试；公开权限校验搬动仍需逐入口差分 |
| H组合根 | 按构造需求连接具体实现及宿主 | 业务策略、第二对象/单例、未经排空卸载 |

契约target发布的是入口声明/窄服务facet，Service具体构造与聚合成员仍为核心私有、仅H装配；C持入口引用，不包含根部Service实现头。不要求每个用例新建虚接口，也不以入口声明重导出所有domain头。

当前号码/激活/Primary命令按值携带CompletionPlan，执行载荷还带RequestContext，故应用contracts必须允许依赖request_protocol，不能仅依sim_values；纯Domain仍不依赖这些命令。AccountReadView/DefaultRole已选取为Owner目录下单一定义的纯types（Domain反向消费该纯类型），不能重导出整个私有聚合头或复制定义。

需至少分契约、纯规则/用例核心和平台Adapter，不能“每模块一个source_set”后声称domain已隔离。`deps/public_deps`仅传播必要契约，GN `public`白名单、`visibility`、`check_includes`与头扫描共同验证；没有external_deps本身不能防相对include偷越界。现有骨架namespace保持`OHOS::Telephony::MultiSim`；namespace不是访问控制或运行准入，本轮不为五组目录同步改名。未来私有命名空间调整须有实际冲突/隔离价值，公共/仓内契约与成熟类型仍按ABI及消费者证据处理。

Runtime成熟能力存在真实内部互调，先可保持一个有界实现target（纯codec/表格与条件源另列），不因目录分包就宣称能力target已独立。后续拆target按实际头/回调依赖收口，例如carrier消费records快照，records的配置/语音信箱查询经窄消费端口反向注入，不为打破环制造新业务层。eSIM off/on条件矩阵不能简单把整个card/esim目录排除，原EsimManager有disabled实现分支。

当前 [BUILD.gn](../../../services/multisim/BUILD.gn) 的 assignment_cases 直接 public_deps 为 assignment_contracts、assignment_domain、assignment_protocols、request_mechanism、topology_contracts。assignment_adapters 只公开依赖 assignment_contracts；assembly_core 汇合具体实现。跨域运行时窄读口的方向不要求两侧互相 include 实现。验证时分别检查 GN 传递依赖与构造注入。

### 4.2 跨Owner调用、契约与注入


| 使用方 | 窄契约 | 实现/注入 |
| --- | --- | --- |
| T发现与重载 | AccountRolePlanningPort | A实现；H在A构造后、发布前BindRolePlanner，避免构造环 |
| T激活 | ActivationAssignmentPort | A实现旧有界等待、带owner/session/domain/token的新准入、正式释放/转交、偏好和复核；T不依赖AssignmentService |
| A主卡 | PrimaryTopologyPort | T 已实现 C0 绑定读取；第三卡映射入口显式拒绝。A 只依赖端口 |
| T号码/激活、A切换 | 运行端口及各自结果sink | R实现运行，应用实现sink，H绑定 |
| 本地Profile短请求 | LocalCardPort、ProfilePreferencePort | R执行、A接纳提示，H注入 |
| C完成 | CallbackHostPort、LegacyOutputPort | Core宿主/I执行，C解释旧出口 |

没有include环不等于target已合理。当前已用窄端口消除R到具体结果Owner、T激活到具体A服务及A到具体T服务的引用，但仍有T/A目录级双向include，下面的contracts/core骨架拆分已由BUILD.gn和check_structure.py约束，生产尚未接入。`show_number_plan`已从Domain移入Application，兼容步骤偏序不再仅因纯C++就归入Domain。

<a id="review-decisions"></a>

<a id="af1-final-ports"></a>

**AF-1 私有端口映射（AF-1 已签收）。** 业务规则以[主设计 §6.5](SIM_Target_Architecture_Design_v1.2.md#af1-final-discovery)为准。AccountRolePlanningPort 的 Prepare / AcceptDiscoveredRoleProjection / Finalize 固定 t、原 plan/token、实际身份与带证据的处置，给出可按原票重读的精确回执。AcceptReloadedRoleProjectionSet 收原 L、view、角色版本、不可变完整批次、读源及一次许可，返回整组实际处置。T 锁外调用 A。PrimaryTopologyPort 提供受保护的短读区间供 A 同域登记原目标步，不返可变容器。H 注入端口，跨域调用仍用 contracts 目标。

### 4.3 历史双模型意见裁决（2026-10-30，非当前物理树）

本节仅为历史记录；当前物理布局由五组方案与§3维护。以下保留当轮Opus/Gemini比较的逻辑取舍及证据；表内foundation、api/domain/adapters等物理建议已由本轮§3和主设计§6.6收敛为六组，不能作为第二套当前目录。

两报告完整作为输入。共识不自动成立；差异先辨命名/目录深度与业务语义。下表为当轮裁决的历史记录，物理布局以当前§3及五组方案为准；主设计维护上位约束，不另建规范。

| 议题 | Opus意见 | Gemini意见 | 最终裁决 | 原因与证据 | 影响文档 |
| --- | --- | --- | --- | --- | --- |
| 一级组织/最终替代（共识） | Owner优先，8目录含common/I/include | 6目录正交，取消I | 当时采纳责任优先与8目录建议；现由§3六组替代 | T/A需保持事实边界；C/H不是业务Owner；目录混合标签或数量本身不证明缺陷。R完整承接，旧sim最终移除 | A§2/5/6.6；B§2/3/17 |
| T/A内部（差异） | 场景族+api/domain/adapters，取消集中ports | 统一application/domain/ports/adapters | 采用场景族，保留逻辑分层 | 历史基线号码和Primary步骤计划曾在application；当时分别位于account_profile和primary；同一修改原因就近，domain零平台与adapters隔离靠target而非多层目录 | A§5.1.5/6.6；B§3/4/6/7 |
| common/foundation与O（差异） | common白名单含值与通用Store | foundation含types/catalog/O/platform | 部分采纳，统一foundation；值/编排分target，平台不入 | `RuntimeOperationStore::operations_`是Owner实例运行态，非零状态纯值；CompletionPlan不应成Domain公共依赖；不设全局O实例 | A§6.6；B§4/8 |
| RequestOwner（存疑） | 删除封闭枚举，各模块登记 | 保留请求机制 | 不直接删除；保留安全命名空间，禁止堆入具体业务步骤 | 当前枚举Assignment已覆盖多个用例，非每增用例必改；epoch+owner+序号及step/attempt是R租约/旧清理的必要资格。目录迁移不重写标识协议 | A§6.5.3/6.6；B§8 |
| Runtime能力/治理（共识及表面差异） | 能力直接二级，session/resource | kernel/access/telecom_apps+能力子域 | 采纳能力分包；不建固定kernel/access/telecom_apps层 | 会话/资源唯一；load资格归records。电话簿/短信/STK无已证明共同编排需再包一层，目录深度不产生隔离 | A§6.6；B§3/9 |
| CardRuntime（实质分歧） | 拆为各能力，另slot_runtime | 保留kernel受控门面 | 部分采纳：可保留薄委托，不建新万能SlotRuntime | 当前h持sessions/resources/loads/MSISDN关联/观察序列且实现4端口；应分责任，不能按槽复制共享RIL/eUICC/屏障或丢统一准入 | A§6.1/6.6；B§9/11 |
| 短请求（差异） | PIN/EF/Profile进各能力包 | runtime/access统一入口 | 采用能力内具名应用入口，不增加必经网关 | `local_card_requests.*`已有期望登记、A提示、双结果；其应用职责必须保留，不能因归R就变任意直通卡调用 | A§4.2/6.6；B§8/9 |
| 专属Adapter/I（共识及差异） | 专属回Owner，I收窄 | 全删I，底座入foundation/platform | 采纳Owner内聚，保留窄I技术客户端 | `legacy_output_adapter.h`实际3个独立class，不能误称已隐藏代写；技术helper有连接/错误状态，EXT是跨SIM/搜网进程单例，不能整类下沉/复制 | A§6.6；B§10/17 |
| ProfilePreferencePort（存疑） | 消费方在card_access，现位置错误 | 留A ports | 移入A api，保留A入站能力语义 | 本地短请求消费、A实现；提供方发布入站服务合理。问题是当前A ports混淆入/出站，不是必须另造消费者接口 | A§6.6；B§4.2/8 |
| C/Monitor（差异） | C平铺多cpp | facade/monitor/output，监控只读过滤事件 | 按真实职责区分api/monitor/output，Facade多cpp；不冻结单一Monitor或新过滤源 | 当前Monitor有账户重载/写入，需交T/A；原订阅/反注册、首帧和重试节点必须差分，不能为消除假想传播改变输入 | A§5.4/6.6；B§10 |
| T/A依赖（实质分歧） | 固定A api低于T api | 应用层互调窄api | 不固化永久高低；独立契约target成DAG、实现不互依 | 当前T存储载荷引用A片段，A服务实现T端口；调用双向不等于核心target循环，不共享可写聚合。纯DTO/端口拆出即可，非新上下文 | A§5.2/6.6；B§4 |
| GN/namespace（共识） | 每模块source_set+api | 细粒度target/visibility | 采纳约束目标，按契约/核心/适配及实际能力拆分 | 当时尚无multisim BUILD，类型共用namespace；已有窄契约仍有收益，不能说解耦为零。一个全包target和namespace都不能阻止平台泄漏/越权写 | A§6.6/18；B§4 |
| 共享头/外部消费者（遗漏） | 新include，MccPool可下沉utils | 未完整展开导出 | 补导出白名单、独立解码/表格target；暂不全搬utils | RIL_SIM实际调用SIMUtils，搜网用MccPool，卫星innerkit含SimStateHandle；不能形成RIL→全R→RIL环或复制公共ABI | A§6.6；B§10.2/17 |
| 完整生产归属（遗漏/错误） | Tracker归state，探测拆T/R | Tracker归state、探测整类归uicc | 按实际职责修正并覆盖116文件 | `SimAccountManager::Init`创建配置Tracker；CardFileDetectManager直写/查DB；PdpProfile专属carrier；Plmn/VoiceMail并非纯codec；未装配cache_sync不启用 | A§6.2/6.6；B§9/17 |
| 未来变化（存疑） | 四卡集中目录/策略 | V1～V5零P、V5严格只改R、仅测本包 | 采纳变化轴分析，拒绝无条件零传播/缩回归 | RadioSwitchResult含phase/session；MEP、错误、结束/部分效果与外仓协议不明。静态Catalog不拥有动态绑定；以契约等值及资源共享证据限定 | A§6.6/17；B§9/17.4 |
| SO/生命周期（已裁决边界） | 与目录另行讨论 | G2a/G2b节奏重新待决 | 沿用A§22，无须重开门禁 | G2a原SO、G2b工程边界、G2c按产品需求排空；target和目录不自动独立SO/进程 | A§7/14/22；B§11/17.3 |
| 旧统计与位置（事实修正） | 73文件、F11计划位置、F12冲突 | 36头/15源及旧位置 | 当前重统计，采纳成立漂移 | 历史基线73=50h+23cpp，A§5.1.5旧分层路径已更正，当时B§18/21 Primary计划定位application，现已落primary；报告56/62含sim/test，不全是生产 | A§1/5.1.5/6.4；B§1/3/20/21 |


<a id="identity"></a>

## 5. 身份、目标与槽目录

[身份值定义](../../../services/multisim/infrastructure/sim_identity.h)按调用意图区分三个 Target。开发时从需要改变或读取的事实选择落点。

| 操作 | 已有类型及代码入口 | 边界与尚待补齐的能力 |
| --- | --- | --- |
| 读空槽/静态允许路由 | SlotTarget，assembly/SlotCatalog::Find | 缺项返回空；rilInstance 与 radioDomain 是配置。动态 Radio 观测从执行端口获取 |
| PIN、EF、应用安全与 Records | CardApplicationTarget 携槽与应用键，SessionRef 加 epoch、bindingGeneration；见[会话注册](../../../services/multisim/card/state/session_registry.cpp)及[加载成员](../../../services/multisim/card/records/load_session.cpp) | 用原应用与成员接纳结果。受影响读被失效后旧回调不能完成新读；PIN 不要求账户先建成 |
| 查账户、切换关联到某个订阅的角色 | SubscriptionId 包装旧 simId。T 的 [BindingIndex](../../../services/multisim/account/binding_index.cpp)返回 BindingRef，含订阅、位置与该位置版本 | 空位置也有版本，同槽解绑再绑原订阅仍使旧引用失效。历史账户可查，当前写资格取 current |
| 库存 Profile 与动态来源 | card/esim 的本地请求保留 legacyPortIndex、可选验证路由与卡结果；当前三个 Target 中没有独立库存 ID 或远端全局 ID | eUICC/库存项身份与当前使用的端口分别核实。仅有请求暂存的端口值不足以接纳绑定；产品确认多绑定后再评估键及 schema |

<a id="slot-legality"></a>

**槽合法性与配置度量（2026-12-14）。** 槽值合法与否只看主机槽目录是否列出该槽（`SimSlotCatalog::Find`），配置、激活或容量数量都不能给槽值划界；主机目录须列出 Legacy 调用者可寻址的全部槽，包括虚拟端点。`simConfigured_` 只保留为 Legacy 单槽模式开关，由 `SimSlotCatalog::IsLegacySingleSlotConfiguration` 统一表达。当前全部使用点如下：

| 位置 | 原语义 | 正确来源 | 处置 |
| --- | --- | --- | --- |
| [Manager 默认角色入口](../../../services/multisim/infrastructure/compatibility/api/legacy_primary_entry.cpp) `SetManagerDefaultRole` | `slot >= simConfigured_` 判非法槽 | 目录成员 `catalog.Find` | 改为成员判定；保留 -1 仅用于 Voice/SMS 清除、`InvalidSlot` 错误码与检查顺序 |
| [Topology 构造](../../../services/multisim/account/topology_service.cpp) `simUseLegacySingleSlotRoles_` | `simConfigured_ == 1` 选择单槽角色行为 | Legacy 单槽模式 | 改用命名谓词，语义不变 |
| [模块 Manager 角色读](../../../services/multisim/infrastructure/assembly/sim_module_factory.cpp) `GetManagerDefaultRoleSlot` | `simConfigured_ == 1` 时恒返回 0 | Legacy 单槽模式 | 改用命名谓词，语义不变 |
| [槽目录](../../../services/multisim/infrastructure/assembly/slot_catalog.h) `SimLegacyCapacityMeasures` | 主机声明的独立度量 | 主机 | 保留；目录外读取由结构门禁拒绝 |
| [真实卡数查询](../../../services/multisim/infrastructure/compatibility/api/real_sim_count_query.cpp) `THREE_SLOT_COUNT` | 原始三槽结果对无权调用者降为二 | 已批准的 Legacy 可见性兼容 | 保留，作为门禁中唯一绑定文件与标识的例外 |
| `SimLegacyStartup::simOriginalSlotCount_` | 声明未使用 | 无 | 不读取；接入时同样不得用作槽界 |

**M1 来源映射（AF-1 已签收）。** CardObservationSink 的失效输入关联原 epoch、Session、来源/作用域、原因、连续投递序号。CardRuntime 在可排队前经 T 短入口排序并留投递在途。TopologyService 以槽条目保存来源及 BindingRef，受影响的 ReadPrimaryTarget 按来源状态暂停或恢复。可信终止仅调 RemoveBinding(expected)，重放不得命中新版。同卡重插水位逐次推进，无关会话保留。

<a id="topology"></a>

## 6. T：账户与连接拓扑

本批文档输入 bd4fbe833 的 AcceptStoredDiscovery 用于接纳已确认结果。随后 main 的 5796fce68 增加 DiscoverAccount/ReconcileDiscovery 及 Host Provider bridge，使匹配、原写和失效核对可在 Host 执行。生产仍由 Legacy 写库，WU-05 的 Loader、Detect 和后台回写仍须逐入口验收。[T1 实测边界](../test_engineering/af2/T1_Account_Discovery_Host_Report_20261123.md)

当前实现表/协议如下，稳态位置统一为：`TopologyService`在T根部受控入口，AccountRegistry/BindingIndex位于account根（逻辑Domain）；ledger与发现/重载在account/discovery，ActivationProgress/ActivateSimUseCase在account/activation，号码/查询/计划在account/number，未来名称/标签/IMS在account/profile，映射子步骤就近归纯绑定规则或实际场景。带请求/session资格的兼容进度和存储偏序属Application，即使内部计算是纯C++也不机械移Domain。

`AccountStore`跨发现/激活/资料使用的纯载荷与外部实现契约导出到`account/account_store.h`，按字段方法维护一个现有物理store，不按场景复制连接或缓存；场景专用请求/结果端口随场景，R/C需实现的部分再选取导出。这样减少寻址跳转，同时不制造并行Store或改变联合建行。

| 文件/类型 | 当前表达 |
| --- | --- |
| AccountRegistry / AccountProjection | 同一T下current/historical可空投影；name/number/active/label/IMS各自revision，身份另有identityRevision |
| BindingIndex / SlotRuntimeEntry | 已装配事实、当前BindingRef及空位置也持续的revision；同身份不隐式跨键双绑定 |
| DiscoveryObservationLedger | 固定模块epoch、每应用观察序列、发现与失效资格；R校验不替代T最终复核 |
| ActivationProgress | 独立slot/request/session进度，旧完成不能清新请求；不作为账户属性或资源空闲证明 |
| TopologyService | ReadPrimaryTarget 读取真实绑定与当前账户。AcceptStoredDiscovery 接纳已确认的发现结果；Provider 调用及第三卡映射另验 |

5796fce68 的 LoadAccounts 分 Current/Historical 返回账户行和 StoredAccountRoleFragment，PrepareAccountReload 保存本地读取资格。现有 acceptedAttempt 可能与冲突字段同时出现；角色整组应用的目标条件见下。

5796fce68 的 DiscoverAccount 按当前位置预留、匹配及写库，使用 StillOwnsInitialRoleReservation、FinalizeInitialRoleReservation 复核。既有位置索引和锁外瞬时复核无法单独给两张原票、部分效果及最终释放出据。

<a id="af1-final-topology"></a>

**T 私有接口与载荷（AF-1 已签收）。**

| 接口、持有者 | 原输入、输出和调用截面 |
|---|---|
| TopologyService::DiscoverAccount / ReconcileDiscovery | pendingDiscoveries_ 以 t=(epoch,admission) 标识原项，登记原 call、计划、r、发送权、执行体、逐列效果、当前 claim、W 和 A 确认。Evidence 按预先绑定的原操作关联；两种返回都续行同票。DiscoveryObservationLedger 仅保存当前观察/水位与按持票人释放的冲突索引。 |
| AccountRegistry / BindingIndex | 在 T 短域内准备一条 Account 及各 view 的 i、m/j/F、保护/墓碑、槽差量和 W。可能分配的节点/值及见证先私有准备，可回退预留；最终用预取得的节点及可证明无抛的交换/赋值联合发布。ReadAccount / FindBinding / ReadPrimaryTarget 和收据按需在该域取同一截面。AcceptStoredDiscovery 仅作明示的建境夹具，正常业务从带来源的发现票进入。 |
| PrepareAccountReload / AcceptAccountReload | 原 L 冻结 view、attempt、w、expected[s] 的 i/F 和 A 版本；绑定实际采样。AcceptReload / AcceptReloadProjection 返回消费、逐键处置和独立全组交付资格。只新增/确认相应 view 的成员或字段，缺席/有行/重建分别按主设计检查；有行列还须验证样本所属存续段，号码无独立保护也须证明实际读源跨过退役/重建。无论 L 是否消费，角色处置另候 A 回执。 |
| AccountStore::WriteDiscoveredAccount / MatchAccountByIccid / LoadAccounts | 返回原调用数值、是否交还及能归因的身份/列，Match 保持观察读口。读取保留旧结果及异常，同时交付真实库/用户/路线/世系、取样关联、游标是否正常结束、完整谓词、每列有效性及可见范围证明。桥缺能力时给 Unknown。不同 view 各自绑定原查询。 |

CardSessionInvalidation经同一T序列撤销原会话资格，绑定移除继续保存空位置revision。已经写库但观察失效时保留assignedSubscription和已发生效果进入核对，不能只拒绝内存发布后宣称无效果。

TopologyService构造后由H绑定AccountRolePlanningPort；它实现PrimaryTopologyPort与CardObservationSink，跨Owner不暴露可写容器。AccountStore不提供wholeAccount Save，不把字段预留当provider CAS。

<a id="assignment"></a>

## 7. A：角色与资源分配

<a id="sc03-admission"></a>

**SC-03 · 目标私有接口契约。** Core 兼容入口经原位置调用 A 的 AcceptEntryPrimaryPreference，R 的 LocalCardRequests 经 ProfilePreferencePort 调 AcceptLocalProfilePreference。当前两者直调 AssignmentStoreAdapter，后者没有使用来源 StepRef。实施时把这两个入口及 StartPrimarySwitch、独立 SetDefaultRole 的实际写操作接入同一 AssignmentAggregate 写成员准入。参数适配器只从已取得本键资格的 A 操作接收写计划。T 对按槽标签恢复提示、DB 后台写等使用其原字段与目标资格。无后缀旧输出由具名 DisableProfile 用例持每键资格，C 的输出适配在 File 返回后取 T 当时的 simId 并经 I 交付，R 不直写。

父用例已持有写集时核对实例、请求、键及有效期并复用，单独的提示按独立请求登记，保留其原调用返回节点。可信 StepRef 可追溯来源，本身不授予写权。写前在 Owner 短提交域登记，在锁外执行原 I/O、通知与完成，再凭同一资格接受每键结果。已知失败走原轨迹，结果未知保留资格和核对者。不得在持锁状态等待冲突方、向调用者引入隐式忙错误或吞并一次原有写入。原同步返回要求无法同时满足时暂缓该组切换。具体调用者、键、合法前缀与首次切写只在[D 的字段台账](../migration/SIM_Architecture_Refactor_Design.md#sc03-ledger)维护。

<a id="af1-preference-entry"></a>

**AF-1 补充 · 两个偏好入口的准入步骤（AF-1 已签收）。** AcceptEntryPrimaryPreference 与 AcceptLocalProfilePreference 的签名不变，实现改为三步：

1. 在 A 的提交域内判定资格。来源 StepRef 属于一个已持有偏好成员的 A 请求时沿用；否则以独立请求向 AssignmentAggregate 登记偏好成员。
2. 离开提交域后调用 AssignmentStore 写偏好。
3. 返回后凭同一资格接纳并释放；结果未知时保留资格并由 A 核对。

632f6a2a8 中这两个方法直接调用 Store，后者未使用来源 StepRef。SetDefaultRole 目前不在 A 的提交域内访问聚合，须纳入同一提交域。存储写、Radio 提交、输出发布和完成回调都不在提交域内执行，见[主设计 §14.1](SIM_Target_Architecture_Design_v1.2.md#af1-lock-order)。632f6a2a8 的 StartPrimarySwitch、AcceptRadioStep、AcceptC1RetryDue 与 CompleteOnce 在持 primaryCommitLock_ 时执行这些调用，待改。

与另一请求写集相交时的处置未定，见[主设计 §13.2](SIM_Target_Architecture_Design_v1.2.md#af1-preference-admission)。处置确定之前，实现只保证不旁路写入：该提示作为 A 的未了事项保留并可由关闭收据出具，不引入等待，不丢弃，不改变原调用的返回节点和返回值。

**当前位置纠正：** `PlanPrimarySwitch`与PrimarySwitchPlan在`role_assignment/primary/primary_switch_plan.*`，模式/参数位置/输入值在`role_assignment/primary/primary_execution.h`，AccountRole协议在`role_assignment/account_role_protocol.h`；`assignment_aggregate.cpp`目前没有Primary计划实现。聚合、纯角色规则和AccountRole契约在role_assignment根，但保留独立逻辑target；Default角色用例未来位于default_roles。保留逻辑Application/Domain，不把兼容步骤计划只因无I/O就移到Domain。

`AssignmentAggregate`区分角色约束、带transitionToken的切换事实和参数投影。纯PrimaryDecisionFacts显式输入userSet、专用Primary能力、当前主Modem观察及厂商换路需求，不从目录推断动态事实。

| PrimarySwitchMode | ParameterWritePosition | 原生产语义 |
| --- | --- | --- |
| ThreePhaseProtocol | BeforeDevice | 普通路径预写后协议，失败条件恢复 |
| WithoutModemRestart | AfterDevice | 专用RIL先设备，成功后保存 |
| AlreadyPrimary | WithoutDevice | 原已为M0分支不执行完整协议，仍保持原保存/Data节点 |
| VendorRouteMapping | AfterDevice | 经T映射子请求和厂商能力，旧早返回与后续步骤分别保持 |

**当前入口。** StartPrimarySwitch 在 A 自有 operations 登记原目标与完成出口。SlotCatalog 提供静态域。A 在 Radio 观察前后核对原订阅、槽、绑定版本、ICCID 及活跃状态，再按分支同时检查目标 radioDomain 和全部 Primary 写成员。C0 经参数及通知闭合。具备兼容等待及逐键 Store 的正式 Host SimModule 执行 B 和 C1。B 发专用命令。C1 冻结 R 验证的成员、路由和协议能力，按原参数前缀执行 CHECK、UPDATE、COMPLETE（1、2、4），独立登记每轮协议期限并保留兼容调用等待。全对象图关闭与整轮资源回收继续验证。VendorRouteMapping 尚未接入该入口。[用例源码](../../../services/multisim/role_assignment/assignment_service.cpp) · [分支计划](../../../services/multisim/role_assignment/primary/primary_switch_plan.cpp)

AssignmentStoreAdapter 在 Host 处理偏好、Primary 两键与 ICCID 散列、Data 原参数。AssignmentAggregate 的 roleWriteOwners_ 已按请求 token 登记 kPrimaryRoleWriteSet（偏好、Primary 参数/通知、Data 参数/通知）；正式 Host 的独立 Data 从 SimModule 经 LegacySimFacade 和 SetLegacyDefaultData 进入 A，
使用 T 的原 Binding、A 的 Data 写集、原参数步骤和同步完成。Primary 与 Data 共用 Data
投影接纳和逐键效果核对。正式 Host Voice/SMS 使用同一 H/C/A/O，
AssignmentStoreAdapter 按原 set_card URI 编码各自角色及 sim_id，Host Provider 端口回报
同票效果。A 按已证的事务隔离范围登记写权，并同域接纳 RoleSelection 和 Current 版本。
无独立事务证据时共用两个 Provider 角色成员。联合 Discover 建行也先检查角色写资格。
写集登记及投影接纳在 A 的提交域执行。AcceptEntryPrimaryPreference 仍可直接经 Store 写偏好，完整接管须逐个核对调用者及其授权时点。T 复核原绑定，R 判定实际命令资格。逐键已发前缀与失败恢复仍按分支补足。[参数适配](../../../services/multisim/role_assignment/assignment_store_adapter.cpp) · [角色准入设计](SIM_Target_Architecture_Design_v1.2.md#41-从问题推导边界并裁决上下文)

AccountRolePlanningInput允许existingSubscription为空；A先生成带reservation的字段片段，原Insert返回身份后分别接纳。加载返回StoredAccountRoleFragment原DB载荷，current/historical角色版本独立，不以A当前态反填旧读取。冲突资格覆盖存储调用，不能先读片段后任意整行写。

<a id="af1-final-roles"></a>

**A 的发现和读取回执（AF-1 已签收）。** AccountRoleProtocol 的原预留附 t、原计划/字段及 token。AcceptDiscoveredRoleProjection 首次匹配只固定 resolvedIdentity。FinalizeInitialRoleReservation 验 t/token/同一终局并返回可重读确认。合写所及角色键在效果未决时保留在途；按 A 正式处置在同域安装或合并该 call 的已证列及后继需覆盖的下界后才撤在途。若尚无可信覆盖或处置则继续持项。不能靠 T 的 W 消账。includeInStorage=false 或原 call 已证全无角色效果时不凭空增加合写列下界；对实际已写列，即使 A 旧有 map 当时无该 s，也按受影响的谓词范围保留保护。

AcceptReloadedRoleProjectionSet 在 A 域检查 expectedRoleRevision、attempt、经认证的整组谓词/列与所有返回或被遗漏、删除、仍受负向保护的角色键。预备候选 map、整组保护及原回执后，条件占用 L 的一次资格并无抛交换。原批返回空集也保留按整个 view 谓词域撤回的能力，后加入的 Y 无须先出现在批次中。T 的同 view 新票、有关成员更改或路线撤销须先令未用资格失效。A 先占用则该步先于撤回，后到撤回不能逆转；A 未交还时原 L 持项。回执遗失只重取。SetDefaultRole 在成功接纳点与 NoteLocalRoleMutation、Current 保护及版本一起提交；Historical 不受该 setter 影响。

**M2 接口映射（AF-1 已签收）。** StartPrimarySwitch / AcceptRadioStep 每一新业务步使用原 request/step/attempt、写集和 PrimaryTopologyPort 的目标连续性。AssignmentStore 的 Primary 槽与 ICCID 各键分别登记、锁外执行并返原效果。PlanPrimaryRound 冻结 R 的成员/路线，RecordRadioSent 只记原 Radio 步。AcceptLateRadioEvidence 只回原轮；AcceptC1RetryDue 另验预算、原目标、上轮设备结束/复用及下一轮路由。R 的原会话 COMPLETE 收尾需单独协议证据。[阶段规则](SIM_Target_Architecture_Design_v1.2.md#af1-final-target)

<a id="application"></a>

## 8. 应用编排机制与短请求

**SC-02 · 原设备步登记。** 请求库的 `RecordRadioStep` 登记原 StepRef。A 保留原 BindingRef 及冻结成员，R 持每次传输映射。卡命令继续使用真实 SessionRef，PIN/EF 接入待实施。无需让通用请求库依赖具体 Radio 实现。接受结果与迟到核对也按同类原发送记录校验。登记发送意图和 R 确认平台交接分别记账；旧卡重载不能接受虚构应用。

<a id="af1-radio-sent"></a>

**AF-1 补充 · 纯 Radio 发送登记与完成在途（AF-1 已签收）。**

```cpp
// infrastructure/request/runtime_operation_store.h
bool RecordRadioSent(StepRef expected, uint32_t localRound); // 与卡用 RecordSent(StepRef, SessionRef) 并列
// RequestContext 增加 std::optional<uint32_t> sentRadioRound
```

A 接纳 Radio 结果时核对 sentRadioRound，不再要求 sentSession 非空。632f6a2a8 的 A 在四处以 bindingRevision 和字面值 USIM 构造 SessionRef 以满足现有 RecordSent，实施本契约后删除。

完成出口须能区分“已领取”和“原回调已返回或同步等待已交还”。发起 Owner 在调用 C 的完成端口之前登记在途，返回之后核销，该调用在提交域之外进行。ClaimCompletion 的一次领取语义不变。RetrySchedulerPort 与 ScheduledRetrySink 保留在本目录，当前只服务 C1 重试，出现第二个使用者之前不泛化。

历史位于`application/{orchestration,card_access}`，现已分布在infrastructure/request与card能力目录，下述协议不因搬迁重定义。稳态基础身份/StepRef/EffectKnowledge抽到`infrastructure/request/request_ref.h`纯值target；Context/CompletionPlan在`infrastructure/request`的request_protocol，RuntimeOperationStore在同目录另一个request_mechanism target；两者逻辑均为Application，后者依赖前者，纯Domain不依赖二者；C负责解释旧完成路由，真实等待设施由C/Core宿主实现，不进入纯值或Domain。

当前`LocalCardRequests::SwitchLocalProfile`已定义对抽象端口的登记→执行→原节点提示→结束等待顺序；PIN/EF仍仅声明，真实Manager/File/RIL未接入。稳态拆包保留原发起者签发的完整RequestContext，能力入口只消费，不各自以同一epoch/LocalCard命名空间从1重签序号；请求签发/实例寿命与回收资格须保持唯一，不能靠删枚举或分目录获得唯一性。

通用容器有可变运行态但无独立业务事实：每个进程所有者自己构造并在其短提交域使用，H注入epoch及已有Owner命名空间，禁止全局共享表自动发令/重试。现RequestOwner枚举保留完整安全含义，不采用未经定义的“各模块临时登记”；新增具体业务步骤留场景内，确需扩展Owner命名空间时须同时覆盖身份冲突、重建失效、旧回收及R租约反例，不在本次目录修改中默默删除保护。

当前`card/security/pin_requests.h`只有VerifyPinRequest，不代表PUK/PIN2、改PIN、锁/认证及PIN记忆均已实现。PIN记忆随R安全/状态用例，由I保持原Hook ABI；asset及自动恢复不迁入T。真实五类触发（PIN、PUK、改PIN、PIN锁开关、缺卡）及失败/迟到/敏感载荷约束见[主设计§17.2.2](SIM_Target_Architecture_Design_v1.2.md#vendor-pin-memory)。新增凭据测试只用合成值，不将PIN2成功臆定为记忆触发；身份固定/迟到抑制等安全行为变更仍待Owner裁决。

PIN短请求落`card/security`，EF读写短请求落`card/records`，本地Profile用例/期望登记落`card/esim`；各能力入口由各自逻辑contracts target精确导出，不新建统一access路由。`ProfilePreferencePort`作为A入站能力移`role_assignment`由A实现，R的Profile用例依赖窄契约，不获取AssignmentService实现；T标签提示也经T入口，不由R直接写。纯PIN/EF无跨Owner效果时不用多加T/A跳转。

RuntimeOperationStore 以 Owner/epoch 签发局部序号，StepRef 携 step/attempt。记录包含原目标、完成路由、发送会话、wait、terminal、deviceEffect。Begin、Read、AdvanceStep、RecordSent、AcceptResult、EndWait、MarkTerminal、RetireAfterEvidenceRetention 均有定义。AdvanceStep 要求步号递增，并为新步复位 deviceEffect；现有接口不能表示同一步仅递增 attempt。RecordSent 安装原会话，设备收件需另有证据。[运行容器](../../../services/multisim/infrastructure/request/runtime_operation_store.h)

**已实现与待接线。** RuntimeOperationStore 已用 stepConsumed_ 判重，AdvanceStep 为新步复位，NotSent 只消费一次。TryMarkTerminal 拒绝跨终态覆写。AssignmentService::CompleteOnce 先封存再 ClaimCompletion，C1 首轮失败可 ClaimEarlyCompletion 并让原请求继续预算内恢复。A 以 pendingPrimary_ 核原步骤、角色资格、协议会话及成员；NeedsReconciliation 的匹配结果走 AcceptLateEvidence，可留在原记录供读回。EndWait 仍是等待状态赋值。完整设备隔离、回收、原始外部因果及跨线程执行域须另外验证。M9.3 工作树的 RetrySchedulerPort 向原 Owner 投递带调度代次的事件，AcceptLateEvidence 只保留首个有资格的非 Unknown 证据。受控 Host 的任务排空与设备可复用分别取证。共用守卫归 request_mechanism，分支与分阶段成员归 A。[目标协议 §11.2](SIM_Target_Architecture_Design_v1.2.md#112-最终准入与状态转换同一受控边界)

`CompletionPlan.route`使用CallbackCompletionRoute、SynchronousCompletionRoute、InternalCompletionRoute。LegacyIntCompletionPort向原出口交付int结果，不提供等待或万能Execute。等待只在C/Core适配层，不占据产生完成所需的T/A短提交域。

LocalCardRequests是具名短请求，不是新的业务上下文。SwitchProfileRequest同时保留legacyPortIndex、forceDisableProfile及可选VerifiedPortRoute；本地短请求负责登记/结束Profile期望，R签发会话并保留Unknown恢复责任。外层int和卡enum分开，下载/OSU仍由既有66250任务边界主编排。

<a id="runtime"></a>

## 9. R：完整生产卡运行支撑

<a id="sc02-radio"></a>

**SC-02 · 参与者由 R 提供，A 冻结并消费（目标契约）。** 扩展 A 已依赖的 RadioExecutionPort 的只读观察/规划结果。H 注入与产品相符的协议适配，R 从真实栈配置与可验证的当前路由产生本轮所需的原生成员、每成员的设备路由、共享资源集合和观察版本。A 通过 PrimaryTopologyPort 另取 T 签发的目标 BindingRef。在本次分支的预写、首个阶段通知和发令前，A 固定成员与版本，R 验证非空、成员唯一、必需路由完整且资源覆盖本轮。原 Core 前置偏好仍按其原始入口节点交付。静态 SlotCatalog、最大槽数、A 的槽遍历和 memberCount 都不能证明集合。

| 边界 | 提供、登记与消费 |
|---|---|
| 计划 → 发送 | A 保留原请求/轮次与不可变成员表，向 R 提交原 StepRef、目标绑定（适用时）、协议轮次、阶段和指定成员。R 在平台调用之前登记 token→原步/原成员/租约并校验路由。RIL 返回 serial 时在同一发送关联中绑定。交接未知时保留整域资格。 |
| 原生响应 → R → A | 将原生 protocolSession 映射到本地轮次。当前 Host 计数仅能关联 Host 发送。CHECK、COMPLETE 匹配原响应，UPDATE 只接受匹配原 session 的成员 NOTIFY。没有 serial 的原生通知按原协议关联，不能填造 serial。重复、错阶段、错成员、过期轮次不推进计数。R 判执行/资源证据，A 仅在冻结集合各成员满足该阶段时推进。 |
| 重试、换路和缺成员 | 先核对旧轮设备与业务前缀，再按原预算取得新轮资格及关联。同一轮不更换成员，无路由的旁观端点不参与。必需路由缺失时仅在尚未发生本分支效果且保持旧时序时使用已验证旧路径，或按已批准契约拒绝。已发命令归原轮核对。 |

Host 平台在 PrimaryRadioObservation 提供 `PrimaryProtocolRouting`。R 核验目标成员、路由及版本，合并完全相同的成员条目。B 选择原目标成员。C1 在预写前冻结原生成员及各成员的逻辑 modem 和 technology。CHECK 与失败 COMPLETE 使用原能力，UPDATE 与成功 COMPLETE 使用冻结观察中交换后的能力。失败 COMPLETE 携带显式失败状态。每个新 attempt 重新取成员事实，同轮沿用原观察。平台在不可撤销发送点复核原路由。R 只凭原 NOTIFY 推进 UPDATE，匹配的原错误 ACK 参与原轮结果，并在 COMPLETE 接纳前保留关联。[Radio 端口](../../../services/multisim/role_assignment/primary/radio_execution_port.h) · [发送与匹配](../../../services/multisim/role_assignment/assignment_service.cpp) · [原设备接纳](../../../services/multisim/device/resource/resource_radio_runtime.cpp)

<a id="af1-radio-plan"></a>

**AF-1 补充 · 参与者规划接口与资源键映射（AF-1 已签收）。** 对现有 RadioExecutionPort 做窄扩展，其余方法沿用：

```cpp
// role_assignment/primary/radio_execution_port.h
struct RadioRoundPlan {
    std::vector<SlotId> members; // R 已验证、可路由、互不重复的原生协议成员，可以不含某些目录槽
    uint64_t routeRevision;      // R 的路由观察版本
};
virtual std::optional<RadioRoundPlan> PlanPrimaryRound(
    SlotId target, const RadioDomainId &domain, PrimarySwitchMode mode) const = 0; // 无可用路由返回空
virtual RadioSubmitDisposition SwitchPrimaryRadio(const RadioSwitchRequest &request) = 0;
// 沿用本头文件已有的三值枚举：ConfirmedNotSent、HandoffAccepted、HandoffUnknown
// RadioSwitchRequest 增加 routeRevision；protocolSession 字段更名为 localRound，调用点改为具名赋值
```

A 在预写、首个阶段通知和发令之前调用 PlanPrimaryRound 并冻结结果，成员数取自该结果。提交返回本次交接结果，用以取代依赖“上一次提交”的 WasLastSubmissionAccepted，三种语义不得合并为布尔值：

| 返回值 | 含义 | A 的处理 |
|---|---|---|
| ConfirmedNotSent | 有确证没有越过平台交接边界。R 在交接前拒绝（未取得租约、已封口、路由观察版本已变）也归入此值 | 该成员未发。本步骤尚无其他成员交接时可按原失败出口结束并释放资格；同一轮已有成员交接时，该轮仍按已发成员核对 |
| HandoffAccepted | 请求与传输 token 已进入传输关联 | 等待结果 |
| HandoffUnknown | 调用失败或结束，但不能证明交接没有发生 | 不得当作未发送。转入待核对，保留原步骤、角色资格和 R 的隔离，不重发、不释放 |

R 在首次提交时依据宿主注入的已验证路由表，把本轮成员映射为资源键集并一次申请；该映射不出现在 A 可见的头文件中。路由表缺项时使用保守共享键。传输 token、fence 和原生协议会话号留在 R 内部，不增加包装类型。

ResourceRadioRuntime 在当前 Host 组件仍使用构造时固定的保守资源全集。正式图须验证真实共享关系、完整原轮资源和前驱恢复。产品的成员来源与路由证据继续按 O3 独立验证。

R整体完整承接原State/File/Controller、安全、MSISDN、Records、SIM短信存储、电话簿、STK、运营商配置/APN/权限及eUICC能力；不能把这些能力都解释为稳态CardRuntime的成员和实现。当前ProductionSlotBindings显式借用原对象，CardRuntime仍集中持会话、资源、加载、MSISDN关联和观察序列；本轮与result_sinks暂移至card/runtime过渡运行位置，仍属R逻辑target，H不取得这些状态写权。类尚未薄化，不能把物理搬迁宣称为运行责任拆分完成。稳态CardRuntime可仅作能力分派/结果绑定；协议/缓存和请求关联由对应能力组件拥有，session/resource按真实生命周期注入，不机械复制成熟类。原单一EsimManager内部已有普通/低优先级两套EsimFile，不创建第二Manager。

CardRuntime借同一ITelRilManager，普通Radio三阶段用原控制器，专用Primary路径沿共享RIL。激活旧串行主要来自activeSimMutex_跨等待及PrimaryDone同锁，ctx_在cv.wait期间释放，不能恢复为“全程持有静态ctx_”。

| 机制 | 已表达责任 | 当前边界 |
| --- | --- | --- |
| BindResultSinks | 四类窄结果/观察出口；不认识具体T/A用例 | 模块内绑定可见；真实事件关联、weak owner/epoch/排空仍待接入 |
| SessionRegistry | Current/失效、代次水位、ExpectedTransition、可信接续、NotSent撤销/等待结束/到期 | 当前session_registry.cpp已有有限纯规则；无真实卡事件接入；G3b须桥接旧用例，任意READY不足以接续 |
| LoadSession | 父子/必需可选/读写成员，一次消费，受影响读失效 | 有限纯规则；实际各卡型字段及LOADED写点仍在生产 |
| ResourceBarrier | 初始Checking、完整资源Acquire、MarkSent、NotSent撤销、Complete、Quarantine/Recovery | ec6b09c4c 起 ResourceRadioRuntime 在 Target B/C1 Host 使用；真实产品命令结束、物理域和通道可复用语义待验 |
| 发现观察流 | 每应用发现/失效共observationSequence，送T同一接纳序列 | 发送前在原写点准入；跨T的DB返回还须再次复核 |

资源租约核对epoch、完整资源集、fence及完整StepRef。未发不能伪完成，已发不能伪NotSent；写Unknown不释放。只读查询在证明结束和可复用后可释放资源，但仍保留原失败结果；开通道Get也不能绕过冲突域。

**共享阶段的提交记录（AF-1 已签收）。** ResourceRadioRuntime::SwitchPrimaryRadio 在调用 SubmitPrimaryRadio 前登记逐原步/轮/阶段/成员的执行体、token 与组 lease/fence；重复相同成员不再次进平台。平台返回时只更改对应成员。ResourceBarrier::CancelConfirmedNotSent 只能在新提交已封、各成员已证未发、无在途执行时由组发起。P 的 Submit 尚未返回时，Q 的未发结果不能令两者撤租。已交接/未知的成员由原组留存，待提交执行退出、命令结束和全资源可复用的相应证据再结组。[完整资源准入](SIM_Target_Architecture_Design_v1.2.md#af1-resource-admission)

<a id="af1-barrier"></a>

**AF-1 补充 · 唯一屏障实例的契约（AF-1 已签收）。** ResourceBarrier 的公开方法沿用，自身保证每个方法的原子性，内部不调用外部代码。一个模块实例内只构造一个，由 H 在装配时构造、登记资源键并以引用交给执行适配：

```cpp
// device/resource/resource_radio_runtime.h
ResourceRadioRuntime(ResourceBarrier &barrier, RadioPlatformPort &platform /*, 已验证路由表 */);
```

ResourceRadioRuntime 与卡侧需要占用设备的命令各自保存自己提交命令的租约。获取顺序为执行适配的状态保护在外、屏障在内；执行适配不在自身状态保护下调用平台，也不在其下查询或回调 Owner 的投递端口。632f6a2a8 的 ResourceBarrier 没有内部同步，由 ResourceRadioRuntime 的 lock_ 保护，且存在第二个未使用的实例。新实例登记的资源键从 Checking 起步，沿用现有 InitialRecoveryEvidence 的 noPriorExecutionCanContinue 与 resourceReusable 两项作为放行条件，不新增进程级注册表。范围与证明边界见[主设计 §12.3](SIM_Target_Architecture_Design_v1.2.md#af1-resource-admission)。

### 9.1 稳态能力与治理的接口边界

- `card/state/`维护每卡应用唯一SessionRegistry、代次水位与ExpectedTransition，以及原始卡态/锁因/观察失效；`card/security/`维护PIN/PUK/PIN2/锁/认证请求语义，不因调用RIL而搬Device。SimStateHandle缺卡清理与Primary提示分别交T/A，SenseSwitch/合成状态原过滤另验。
- `card/records/`维护LoadSession、卡缓存、Refresh闭包和LOADED写点；低层EF Controller归files。MccPool拟归carrier/matching的独立表格target并供搜网精确复用，仍含FFRT/懒初始化；PlmnFile含Parcel、VoiceMailConstants调用配置/EXT，保留有依赖的Records实现。纯codec只选实证可独立的编码/TLV子集。
- `card/phonebook/`拥有PBR/ADN/FDN等用例和缓存，但IccFile现已包含IccDiallingNumbersHandler，Handler又依赖IccFileController。因此目标依赖是`records_load → adn_io → file_io`及`phonebook_cases → adn_io/file_io`，Handler物理留phonebook而target独立；不能以目录名强制整个Phonebook只依整个Records，也不能复制static请求关联表、File缓存或协议实现。本轮尚未迁入这些生产类，不创建对应空target。
- `card/sms_storage/`、`card/stk/`分别拥有卡短信与Toolkit专属会话/命令/重发。STK到eSIM的专属命令接缝用窄接口，不能把Toolkit会话等同Radio session或变成全卡路由。
- `card/carrier/`分config/matching/privilege：配置Tracker实际不是公开卡态Owner；APN/PDP及芯片IMS观察随配置；ARA-M证书规则/通道随权限。[OperatorConfigLoader::InsertOpkeyToSimDb](../../../services/sim/src/operator_config_loader.cpp#L102)直接写OPKEY/MCC/MNC/IMSI，迁入时这些持久账户字段须经T受控接纳；carrier不能因存在Store适配而保留旁路writer。Records消费配置经窄端口注入，防carrier与records_load互依。
- `device/radio/`只持三阶段/专用Primary/激活执行、协议session/phase/member，A保留参数/意图及唯一业务重试；`device/resource/`维护真实域lease/fence/结束资格，不持动态账户绑定。Card可直接使用注入的窄硬件能力，不强制CardManager→DeviceManager→RIL；共享RIL由Core拥有。
- `card/esim/`内单一Manager的普通/低优先级File保留原关联/结果/偏好节点；Profile/Port协议库存属于Card、账户绑定属于T、业务偏好属于A。Profile专属`legacy_profile_result.h`物理就近，但仍属`compatibility_core`、逻辑C双结果投影，不取得Card状态写权。

**文件双向扩展与配置接缝（SIM-OC-007～009）。** 公开`IIccFileExt`虚表/枚举及原头路径保持；R records复用原File/Controller及扩展回调，不建立新的总Adapter。创建扩展前仍先设置RIL/controller、slot、配置并Init；开源weak侧与闭源持有侧分别验对象寿命，弱引用本身不证明闭源或回调库可卸载。缓存命中、未命中/失效、异步原IO回退均关联原对象/请求及Session/LoadSession，不能回包时从当前slot反填代次；未有外部关联依据的增强不启用。

原`OnOpkeyLoad`载荷为`[slotId,opkey,opName]`，调用NotifyObserver后才置`isOnOpkeyLoaded_=true`；carrier消费与账户OPKEY等字段经T接纳分别保留原节点，不统一成“全部提交后通知”。验收用真实旧File/Controller加脚本扩展断言内容、回退次数、原请求归属、配置可见性及卡切换/销毁；实际booster、闭源持有侧、CFI与设备一致性另做L2/L3。上述为成熟迁入协议，当前骨架尚未提供该生产桥。

### 9.2 通道、资源与独立写入口的迁移围栏

eSIM开关通道之外，[IccOperatorPrivilegeController::OpenChannel](../../../services/sim/src/icc_operator_privilege_controller.cpp#L297)也使用ARA-M逻辑通道。必须调查普通/低优先级EsimFile与权限通道是否共享物理资源，不预设每槽或每能力独占。卡侧channel Owner持AID/APDU/逻辑句柄与命令关联；Device只接纳可验证的lease/fence/结束/可复用证据。等待超时、Request结束、本地channelId清零、发出Close、Close响应与设备真正结束是不同事件，不能据前者释放或重用。未知结束进入核对/隔离而非伪造成功；具体共享域与厂商结束保证仍属外部缺口。

[CardFileDetectManager](../../../services/sim/src/card_file_detect_manager.cpp#L98)拥有独立Insert/Update，不只是Records读取。将探测输入、T字段/身份接纳及技术存储拆开，纳入既有WU-01/05，不能只迁公开setter。[SimManager::OnInit](../../../services/sim/src/sim_manager.cpp#L41)先构造Detect再创建Controller，Detect捕获weak的顺序可能使刷新接缝无效；这是装配差分项，不在本轮路径搬迁中悄悄修复。OperatorConfigLoader、Detect、Monitor重载、eSIM提示和号码查询后台回写全部计入写权闭包。

厂商RIL直连的存在与语义目前来自报告线索。`device/resource`只约束接入同一准入协议的路径；须逐切片列外部执行者、共享域、可达观察、T/A接纳和R结束/恢复证据，才能论证全产品资源安全。不把未知外部动作塞入本地租约当作已被控制，不新增盲目fallback/重试；共同协议及其产品影响待vendor/设备Owner确认。

这些约束属于成熟能力的后续责任迁移；本轮只保持现有骨架对象/字段/方法，不声称已经接管生产写点、证明真实资源安全或实现独立卸载。

<a id="integration"></a>

## 10. C/I：兼容入口、导出与技术适配

LegacySimFacade保留原入口差异和签名语义。号码仍先受理/排队、后callback；普通激活和Primary执行点返回原int，通过宿主先登记waiter再发起，允许结果先于Await到达。同步返回不能统一解释为所有设备已完成，第三卡旧早返回单独保持。

LegacyCompletion实现ShowNumberCompletionPort与LegacyIntCompletionPort；原通知条件和int交付分开。三类适配仍独立：LegacyOutputAdapter在infrastructure/compatibility/events，AssignmentOutputAdapter在role_assignment，ActivationHookAdapter在account/activation，并非统一代写中心。稳态原完成/通知翻译在`infrastructure/compatibility/events/`，A输出Adapter和T激活Hook分别随role_assignment及account/activation，仍只交付Monitor/宿主/平台结果、不持业务缓存；CallbackHostPort保存真实调用者/回调/同步等待/内部接收者。

| 现有适配契约 | 真实使用约束 |
| --- | --- |
| AccountStoreAdapter | 独立Current/Historical旧查询；同次读取的T行与角色片段分别接纳；Match/联合发现/Removal沿原helper，不能整行反灌 |
| AssignmentStoreAdapter | 原默认卡命令、参数预写/恢复/Data/偏好；不统一传播原来忽略的参数或广播错误 |
| LegacyOutput/AssignmentOutput/ActivationHook | 原通知、阶段、两次Hook和原返回节点；void不表示硬件确认 |

平台/IO方法仍声明或伪代码，无实际provider替换或第二缓存。DisableProfile相关标签恢复提示与旧无后缀输出仍按主设计§13.2的Owner及原节点处理，不从参数名推导新业务事实。

### 10.1 Adapter和平台输入的归属

AccountStoreAdapter与字段翻译在`account`，AssignmentStoreAdapter在`role_assignment`；carrier的PdpProfileRdbHelper随carrier。跨Owner共享的DataShare连接/重连/技术CRUD可留跨Owner技术连接（尚无独立实现，业务Adapter随Owner），业务字段计划不下沉。现SimRdbHelper混合语义不能整类当纯底座；TelephonyDataHelper有连接/错误状态，不应写“无状态”，但不持T/A事实缓存。共享底座升级可必要地影响多个Adapter，不能借此把它们再收拢成业务集中点。

**I 证据边界（AF-1 已签收）。** AccountStoreAdapter 把原 I/O 的错误、完成、执行路线与能证明的效果/快照范围保留到对应请求，不受理调用方自报的 covers 布尔值。桥的同值读回可供核对，不能签发原写或后读已覆盖证明。A、T 的排序、消费及处置只在自己的受控入口发生。

C monitor保留原登记、首帧、死亡清理、重连及预算，把账户/角色重载交T/A、卡加载交R。不新增统一监听总线、不要求保持一只万能Monitor，也不未经事件差分强制只订阅过滤后的R事件。权限、调用者捕获及原排队节点留原层或等值C/宿主适配，不能因目录移动重新验证为服务身份。

### 10.2 include与仓内导出：不产生第二套公共契约

| 现有外部消费者/头 | 稳态承接 | 验收限制 |
| --- | --- | --- |
| Core的sim_manager.h/esim_manager.h | 私有工厂/宿主头从infrastructure/assembly/exports白名单导出；消费接口仍为原ISimManager/IEsimManager | 不能要求Core装配内部Controller；原控制块、发布/销毁和eSIM off/on行为保持 |
| vendor消费的CoreManagerInner/ISimManager/IEsimManager、IIccFileExt与wrapper | 原公共定义/头路径和动态函数ABI保持；内部分别进入C具名入口、R records/security、T/A用例 | 不重编第二CMI/wrapper/Manager，不改虚表/枚举以传内部token；实际消费集、Feature、缺符号分支和L2 ABI单独核对 |
| Core/搜网/RIL的sim_constant.h；RIL的sim_data_type.h | 保留既有必要声明的单一定义与精确导出，按语义拆内部常量 | 不复制公共枚举/错误码/ABI；不暴露可写状态或全部Runtime头 |
| RIL_SIM的sim_utils.h | 可独立解码/字符串辅助target及窄导出，R与RIL共同依赖 | 去除非必要头传递后证明无RIL依赖；不允许RIL→整个Runtime→共享RIL环 |
| 搜网的mcc_pool.h | card/carrier/matching内表格工具独立target和精确导出头（计划） | 现有FFRT/懒初始化有技术依赖，不称纯值；移到公共utils须额外消费者/链接证据，不在本轮强制 |
| innerkits的operator_config_hisysevent_enum.h、Core的operator_config_matchsim_info.h | carrier契约枚举/DTO窄导出 | 保持原布局/符号及公共头路径，不导入carrier实现 |
| satellite_service_client.h的sim_state_handle.h | 当前具体头依赖记录为需收口的仓内技术债，迁移切片经窄状态/回调契约保留行为 | 不以目录文档擅改公开虚表；移除旧include路径前必须有实际卫星Feature构建证据 |

`infrastructure/assembly/exports/`是现有两个仓内导出入口，不另复制类型定义；通过GN public头/forwarding或原innerkits契约引用维持单一声明。内部api只服务multisim协作，不能把整个api树自动对仓外安装/公开。TelephonyExtWrapper留原进程共享定义，通过HostPorts/窄适配引用，不把它搬到support或在新SO复制。

<a id="assembly"></a>

## 11. H：SIM侧装配与宿主契约

<a id="sc01-receipts"></a>

**SC-01 · PrimaryHostLifecycle 的私有收据（待实现）。** H 维持现有封口顺序与单一执行者。由 A 在原 Owner 域提供一个同实例关闭视图，基于已受理请求、写集、逐键结果与原完成路由，列出仍在交付、待核对的业务责任及已确认的接手者。C0 即使没有 pendingPrimary_ 设备项也必须有记录。O 的 ClaimCompletion 只能证明领取，交付侧须在原回调返回或同步交还后确认。领取到返回之间仍持执行票。

H 在入口封好、Owner 封口任务生效后查询 A（包括 O/完成侧）、RetrySchedulerPort::Audit、R 的 OwnerCallbacksDrained 与 DeviceResourcesDrained，核对本地执行帧与接手收据。收据按原 epoch 固定；封口后每个旧请求从原 Owner 到完成/移交的转换不可出现短暂“无人持有”。在途投递先登记再交接。查询跨 Owner 时若不能得到稳定收据，保留未完成并可重复查询。缺少原出口/业务效果收据时返回非 Drained，并通过内部结果或原因字段区分“业务待完成/核对”、在途回调和设备待核对，保持公开 ABI。

有效接手方须持强寿命或等价驻留保证，在释放原方前确认接到原请求、出口、写资格及未定键前缀/设备隔离，能接收晚证据并最终交付。bd4fbe833 没有验证这样的接手机制，默认原图留存。Scheduler 的取消和 R 的空闲均不能代 A 出具收据。重复 Stop 读同轮，回调线程只请求关闭不等待自己。不得为获得 Drained 而 Retire 或销毁接收方。[现有 Host 关闭入口](../../../services/multisim/infrastructure/assembly/primary_host_lifecycle.cpp) · [业务约束](SIM_Target_Architecture_Design_v1.2.md#sc01-close)

<a id="af1-sim-module"></a>

**AF-1 补充 · SimModule 核心装配与关闭（AF-1 已签收）。** SimModule 是唯一的组合根和关闭入口。核心图只依赖端口，旧生产对象的借用留在附着工厂内。

| 次序 | 对象 | 持有方式与说明 |
|---|---|---|
| 0 | SimHostPorts、SlotCatalog、RuntimeEpoch | 宿主提供。SimHostPorts 窄扩展：重试调度器、Owner 投递端口、Radio 平台端口、已验证资源路由 |
| 1 | 各 Owner 的存储与输出端口 | 工厂按变体创建后交 SimModule 持有。Host 变体注入测试实现或 Provider bridge，附着变体由 ExistingSimBindings 构造原 Adapter |
| 2 | C 的完成出口 | 成员 |
| 3 | ResourceBarrier | 成员，先于所有执行适配构造、晚于它们析构 |
| 4 | device 的 Radio 执行适配（现为 ResourceRadioRuntime） | 成员，借用屏障与平台端口 |
| 5 | 卡运行能力 | 按能力切片装配，见下 |
| 6 | TopologyService | 成员 |
| 7 | AssignmentService | 共享持有；其 Radio 端口接第 4 项。执行适配与调度器对它只持弱引用 |
| 8 | 号码、激活、本地 Profile 等用例 | 按能力切片装配 |
| 9 | PrimaryHostLifecycle | 成员部件，负责 A、调度器与 Radio 的封口和排空，不作为并列的模块入口 |
| 10 | 兼容入口 | 最后构造，最先析构 |

构造之后依次绑定：T 的角色规划端口；卡观察到 T 的结果出口；Radio 执行适配的结果出口与 Owner 投递端口；A 的重试调度器；各资源键的初始恢复证据。任一步未完成则不对外提供入口。

**能力切片。** 只装配其全部虚方法已有定义的能力，没有实现的能力不装配，其兼容入口不提供，不为可构建性补拒绝桩或成功桩。一个类同时承载已实现和未实现的端口时，按端口分出已实现部分。632f6a2a8 中 CardRuntime、SetShowNumberUseCase、ActivateSimUseCase、LegacyCompletion 都含只声明未定义的虚方法，按语言规则推断不能进入可执行目标，此推断尚未以构建验证。

**M1 实际落点。** `CreateCoreSimModule` 通过 `CoreSimModulePorts` 装配已实现端口。H 给 T/A/R 注入同一 epoch，R·card 使用 `SessionRegistry` 接纳启动期已确认会话；T 通过 `AcceptStoredDiscovery` 接纳账户和 Binding。设备侧在共享屏障上以 `ObserveOnly` 装配，A 以 `C0Only` 限定可发起的计划。H 的窄 C0 入口登记实际执行帧；A 记录该请求的当前参数／输出／完成责任。H 排空当前帧、A、Scheduler 和 R 且无业务未了项后才允许销毁。现行代码使用范围及调试路径见[Host 单步](../../../services/multisim/test/docs/Host_Usage.md#af2-m1-debug)。

**M2 实际落点。** H 复用同一组合根，将 `SessionRegistry` 与 `CardObservationSink` 接入 `CardObservationRuntime`。实时物理卡经 R 的短登记和 `TopologyService::DiscoverAccount` 进入独立原票。I 原操作带身份、列效果证据，T 准备节点后在同一域发布账户、绑定和原见证，A 交还精确处置。图的 Stop 同时核对已接纳帧、T 未结原票及 A 未交还收据。业务单例、取证与 M3 接线见[Host 使用说明](../../../services/multisim/test/docs/Host_Usage.md#af2-m2-debug)。

**关闭。** SimModule::StopAcceptingAndDrain 先封兼容入口并登记在途调用，令 T、用例和卡运行停止受理，再调用 PrimaryHostLifecycle，随后汇合各出具者的收据和屏障状态。私有 DrainResult 增加“业务责任未了”一值。得到 Drained 之后才允许按成员反序析构，析构时 AssignmentService 不得另有强持有者。未 Drained 时保留原图。

关闭收据的最小形态如下，要求见[主设计 §14.3](SIM_Target_Architecture_Design_v1.2.md#af1-close-receipts)。字段的具体类型在实施时确定，但必须能逐项定位：

```cpp
// infrastructure/request 的协议头，纯值
struct CloseObligation {
    enum class Kind { RequestOpen, CompletionNotReturned, EffectUnknown, QualificationHeld,
                      BusinessAdmissionPending, ExactReceiptPending, SourceDeliveryInFlight };
    Kind kind;
    std::optional<RequestId> request; // 原请求；发现、重载等非请求工作留空并填 subject
    std::string subject;              // 原工作项，以及 EffectUnknown / QualificationHeld 所指的键、行列或资格成员
    bool handedOff;                   // 仅当常驻接手者对这一项给出确认
};
// 私有候选载荷，按已装配 Owner 独立签发
struct OwnerCloseReceipt {
    RuntimeEpoch epoch;
    uint64_t closeGeneration;
    bool sealAck;
    uint64_t activityVersion;
    std::vector<CloseObligation> outstanding;
    std::vector<std::string> inFlightSubjects;
};
```

**逐项来源（AF-1 已签收）。** TopologyService 暴露按 t/call/claim 的在途、已证写待业务接纳、W 待 A 精确确认、L 及角色许可待回执；卡侧报告待排/停监证据和原执行体，A 报 token、每键未结前缀及交付在途。H 用 q 固定已装配的 Owner 和根门，含 Scheduler、原交付与设备子图，收齐两组完整同轮收据并比较 activityVersion、门与明细。无有效逐项移交则原图留存。[业务关闭条件](SIM_Target_Architecture_Design_v1.2.md#af1-close-receipts)

**源码差距。** 632f6a2a8 的 A 在 C0 参数效果未知时不留 pendingPrimary_，在设备成功后的参数写未知时删除 pendingPrimary_；原状态不足以派生完整收据。

**工厂范围。** Host 装配函数为 testonly，用于核心框架验证。AttachSimModuleToExisting 与 CreateOwnedSimServices 维持下表的声明状态，不因 Host 装配而提前实现。

当前两种工厂用途已明确分开，稳态仍由infrastructure/assembly创建/拥有单套生产对象，仓内创建/HostPorts入口按exports白名单导出；Attach是过渡契约，不成为长期依赖旧sim的边界：

| 契约 | 输入/输出及拥有关系 | 实现状态 |
| --- | --- | --- |
| AttachSimModuleToExisting | 同SO迁移附着；借用既有store/monitor/radio/slots和单一euicc；使用H的catalog与epoch | 工厂/deleter仅声明；私有构造仅表达注入，不旁路双装配 |
| CreateOwnedSimServices | G2b最终SIM侧创建原对象；只收host、LegacySimStartup、SimServicePublicationPort，返回原ISimManager/IEsimManager句柄及匹配拥有者 | 工厂/销毁仅声明，不要求Core取得内部Controller/store，也不强制先建目录 |

在 [sim_module_factory.cpp](../../../services/multisim/infrastructure/assembly/sim_module_factory.cpp) 中实际定义的是私有 SimModule 构造函数。它的构造次序为I/C出口→R→T→A→号码/查询/激活/短请求→Facade。A仅依赖T窄端口；构造后BindRolePlanner(A)，随后R BindResultSinks(号码、激活、A、T)，未完成必要绑定不得发布。不能靠双向强引用弥补构造环。

Core仍创建并拥有共享RIL；最终工厂按原eSIM创建/Init/发布、SIM创建/Init/发布时点回交Core，搜网/CMI仍留Core。原OnInit false未传播的地方不因Stage诊断就新增失败出口。

原接口没有虚析构时，由生产具体类型控制块或匹配deleter销毁，不追加公开虚表。业务导出为私有创建/匹配销毁，工具链必要符号另列；不宣称绝对只有两个ELF符号。常驻拆分和StopAcceptingAndDrain增强分开，排空失败不卸载，SIM不Stop共享RIL。

当前源码事实补充（2026-11-18）：旧 `services/sim` 的具体 SimManager 已按独立失败修复授权实现 Stop/IsStopping/IsStopped，采用组件自有准入、回调排空、任务/线程join及所属对象Shutdown；参数观察注销失败可重试，Core独立RIL不由SIM停止。公开ISimManager/IDL保持，内部布局/虚表变化要求产品整体重编。该Host修复不实现上表工厂、不接入multisim、不构成G2b/G2c或SO卸载验收，真实证据见[执行状态§48](../execution/SIM_Refactor_Execution_History_20261130.md)与[修复归档](../../../services/multisim/test/docs/archive/remaining_failures_20261118/phase_b/README.md)。

**随后 main 的事实（5796fce68）。** be63ae124 至此已加 CoreServiceSim 的内部封口与在途票，Host 覆盖 Legacy Manager Stop，真实 CoreService::OnStop 仍未接入完整协议。PrimaryHostLifecycle 的 seal 任务持有共享状态，收尾仍查 HasPendingDeviceEffects。角色与设备收据的缺口依 SC-01 验证；历史 C0 反例未在新提交重跑。[关闭取证](../test_engineering/Host_Lifecycle_L3_Report_20261120.md)

**宿主调用与引用（82a76db12）。** [CoreService::OnStart / Init / OnStop](../../../services/core/src/core_service.cpp) 在 Init 前 Publish。Hub、共享 RIL、可选 eSIM 依次发布，SIM 注入 CoreServiceSim，随后创建 IMS/搜网并完成 CMI.OnInit。搜网初始化失败时已有发布项。OnStop 的 IMS.UnInit、搜网.DeInit、RIL.DeInit、可选扩展清理未显式或经仓内可见调用进入 [SimManager::Stop](../../../services/sim/src/sim_manager.cpp)。CoreServiceSim、搜网及 CMI 有各自的 Manager 引用。RIL 的 HDI callback 持 Manager，serial 请求表属于 TelRilBase；SIM 不能清空其它使用者的表项。参考 [专项所有权审计](../history/reviews/SIM_Host_Stop_Async_Drain_Device_RIL_Lifecycle_Review_20261120.md)。

| 已有实现 | PROPOSED 私有接入点及验证 |
|---|---|
| H 的 [SimModule](../../../services/multisim/infrastructure/assembly/sim_module.h) 声明 StopAcceptingAndDrain 及三个返回值，工厂不是产品关闭入口 | 在原发布/取用点封口，记录已取得的发布项、订阅与在途调用。回调只请求关闭，独立宿主执行域等待。将本地可销毁、未撤回入口、未解设备域分别返回或查询；重复 Stop 观察原实例 |
| [TelLifecycle](../../../utils/common/include/tel_lifecycle.h) 的 Lease、Reserve、Submit、JoinOwnedWork 与 [TelEventQueue](../../../utils/common/src/tel_event_queue.cpp) 管所属工作；Legacy Stop 按组件逐项 Shutdown，失败保留状态 | 从 Core 通用/PIN 队列、Hub FFRT 投递、STK→EsimController 的 CA 工作及 CLOSE_CA_ESIM_EVENT，到普通/低优先级 EsimFile，逐项核销生产者、回调执行和代码驻留。CA 的延时 dlclose 须有最后使用者退出的证据。取得执行票早于发布，退票晚于捕获析构。原回复先完成或已确认移交才可退订 |
| AssignmentService 取消已安排的 C1 retry；O 维护原 StepRef 和一次交付，Card 按原会话失效 Records | A 在自身执行域关新业务；保留已接纳请求的结果归属及仍需对账的角色资格。T 保留历史账户；停卡会话不删除历史事实。沿用旧完成出口和通知次序 |
| [ResourceRadioRuntime](../../../services/multisim/device/resource/resource_radio_runtime.cpp) 与 ResourceBarrier 在 testonly 的 runtime_mechanisms 中。固定输入的 platform_ 与 dispatch_ 均为借用（后者是指针），sink_ 为弱引用；查询 OwnerCallbacksDrained 与 DeviceResourcesDrained 的条件不同 | 在跨域外调前登记待交付结果，正常和晚证据都要核销，dispatcher 在锁外调用。入队被拒保留结果，已入队须核对是否执行；同步回调和弱引用失效均单测。设备 Unknown 保留原资源与原实例关联，匹配恢复后才放行 |
| Core/CMI 和调用方可能比本组件活得久，EsimController 的 CA 插件及 wrapper 有动态装载接缝 | H 持有外部端口和匹配 deleter 至最后执行/析构结束。独立 SIM SO 卸载能力须有真实产品 ELF、装载器及外部注册核销；平台或厂商无法提供结束证据时保持驻留 |

CMI实现仍在既有API库，wrapper仍在原共享定义处；H复用原对象及控制块，保留wrapper加载早于Manager全部就绪的窗口，符号存在不等于可立即访问业务。跨SO验收核对唯一定义、两个消费方获得同一注入对象、匹配销毁及在途回调代码寿命。源报告所述扩展SO兼作SA4011与dlopen库须匹配产品/实际装载确认；不得以同进程或L1探针代替L2产物/装载证明。

<a id="set-number"></a>

## 12. 业务流程：设置显示号码

当前阅读入口为LegacySimFacade→SetShowNumberUseCase::StartAtExecutionPoint。稳态源码依次为C门面/输出→`account/number/`（用例、ShowNumberPlan、查询/私有port）→account根部事实入口/纯账户规则及Store适配；R端口实现在`card/records/`。跨模块R/C仅包含T导出的api结果/执行契约，不反向包含account/number具体用例。保留原IsValidData/FileManager/错误优先级，不新增号码格式限制。R ReadMsisdnCache得到原session/tag，T PrepareNumberTarget记录BindingRef、身份及两个号码字段版本，O登记具名请求。

运行偏序：`R写MSISDN → T账户DB → Current号码投影 → Historical号码投影 → C原完成`。PlanShowNumberUpdate已在Application；NumberAcceptance独立记录DB/两个缓存结果。

卡成功而DB失败不回滚卡、不重放写卡；当前成功而历史失败保留部分可见效果；只有原整体成功才发适用账户通知，随后原callback。通知交付失败不反转卡/DB事实。

等待超时内部保留Unknown，晚到可信结果只供原R会话观察/核对，不继续已结束T账户步骤或重复成功完成。实际ProcessSetMsisdnDone写点必须先准入，不能先改共享lastMsisdn缓存再在外层丢弃。

G2 保持旧任务执行时定位 File、写库才解析 simId。[CD-03](AF2_Compatibility_Decisions_Approved_20261126.md#cd-03) 已批准 Target 在实际任务执行点固定原目标及陈旧拒绝。IPC 受理时提前固定另行裁决。

<a id="query-number"></a>

## 13. 业务流程：号码查询与独立回写

稳态`account/number/show_number_query.*`消费R records窄视图、T资料和Core Host IMPU端口（T adapter/HostPorts注入），不依赖Core实现。ShowNumberQuery保留卡缓存→账户→Core IMS IMPU原读源、错误与立即返回，不等待后台回写。NumberBackwrite保存原binding/session、身份和current/historical号码字段版本；改名或IMS偏好变化不应废除合法号码资格。

独立回写执行时由T复核并预留字段，拒绝后不补写新卡账户。该回写是新请求，不通过AcceptLateEvidence复活已终结设置请求。原闭包仅捕获槽与号码并在执行时找账户的行为作为 G2 基线。Target 固定及陈旧拒绝按 [CD-03](AF2_Compatibility_Decisions_Approved_20261126.md#cd-03) 回归。

QueryImsPreference仍按ICCID走原存储读源，不因T拥有资料就改成统一内存查询。

<a id="activation"></a>

## 14. 业务流程：普通SIM激活

稳态`account/activation/`含用例/进度及分支计划，设备执行落`device/radio/`、Hook落account/activation、A冲突资格落role_assignment根契约/primary，原完成交infrastructure/compatibility/events。ActivateSimUseCase只依赖ActivationAssignmentPort，不引用具体AssignmentService。T拥有active投影和ActivationProgress；A接纳入口偏好、Primary准入/后续复核；R执行；I执行原Hook；完成经LegacyIntCompletionPort分路。

普通non-force仍为：进度置位→原4s有界等待Primary（到期可继续）→RIL→Current/Historical缓存→第一次UpdateSubState/清进度→DB→第二次缓存/Hook→A主卡复核→最终Hook→原通知/Registry及返回。DB失败保留前面效果，不统一持久后发布。

ActivationProgress以epoch、请求Owner、step、原session和slot控制开始/清理；只允许有效Activation或旧LegacyBridge请求，value为0或其他Owner不能建立资格。进度不是AccountRecord字段。清零可在DB之前，false不证明设备或共享资源空闲；旧请求不能清新槽操作。

**设备激活容量（2026-12-14）。** 发令前，Card 激活运行时以端点和可选 `SimVerifiedPortRoute` 调用 Device 的 [`SimActivationCapacityAdmission::Admit`](../../../services/multisim/device/resource/activation_capacity_admission.h)。该准入在 `SimResourceBarrier` 的同一锁内校验并预留全部计数池；运行时在提交平台前标记已发送，按设备结果结算：确认生效转为占用，确认未生效且命令结束后归还，未知则保留到恢复。Account 只在设备效果确认后写 active 投影，不保存上限。容量拒绝原因与限制池可解释，只读 `Evaluate` 不预留。模型、生命周期和 Stop/Drain 口径见[目标架构 §12.3.1](SIM_Target_Architecture_Design_v1.2.md#activation-capacity)。

普通force仍先RIL但不新增账户写；卫星非force的DB/缓存顺序和force仅Hook分别保持。完整设备/完成路径仍未实现，不能因纯进度规则已通过就称激活已接入。

<a id="primary"></a>

## 15. 业务流程：Primary切换与Data联动

**三个契约在用例中的接点。** Core 在原校验后经[偏好准入](#sc03-admission)处理入口提示。C1 先取得[设备成员计划](#sc02-radio)，随后按原顺序预写、发布和发令。C0 在 ICCID 写结果未定时将原完成路由、已写前缀和余下步骤交给 A 的[关闭视图](#sc01-receipts)。B 超时可以已交付原出口，迟到证据使 R 空闲后，A 仍须核对原业务前缀并释放原写资格。四条路径分别验证，不引入第二个重试者。

稳态`role_assignment/primary/`内聚兼容计划、步骤/参数恢复及唯一业务重试；default_roles承接Data保存，T具名映射子请求与R radio执行经窄api注入，A专属Adapter处理参数/输出。A读取PrimaryTopologyPort的绑定/ICCID/active和R的PrimaryRadioObservation，按PrimaryDecisionFacts生成模式计划。SlotCatalog只提供静态允许连接，当前Modem观察由R提供并由A接纳。

从[拓扑集成用例](../../../services/multisim/test/cases/target/account/discovery/topology_service_test.cpp)读 C0。夹具从受控卡观察与已确认存储结果建立真实 T 的账户/绑定；A 二次复核后写偏好及 Primary 两键，发布主卡事件，再写 Data、发其事件，最后交付原出口。参数调用已完成但返回错误，按既有 Legacy 轨迹继续；调用未完成则进入待核对。二读后失效、第一键完成后另一键未知和不同设备域重入均需分别观察。阶段转换的返回值在 C0 写路径未被用于拒绝后续输出，不能推导所有交错都已受保护。

在 B/C1 受控入口，AcceptRadioStep 按原 StepRef 和 protocolSession 定位 pending。C1 还按 phase/member 汇集回执，全齐才推进。在 ba95cf2c0 的单 M0 双卡 Host，C1 对槽 0 的预写和阶段 1 发令后，可以插入 C0 选槽 1，再给 C1 送齐各阶段回执。两请求都返回 0，Primary 参数留在 1，Data 参数及 A 两个投影落在 0。在 bcc1614fd 重放相同时序，C0 返回 -1 并且没有写入，C1 返回 0 且参数、两个投影均指槽 0。该切片的内部冲突返回尚需与各公开入口分别签收。第三卡映射另有返回节点；参数恢复与硬件回滚分别取证。[B/C1 组件夹具](../../../services/multisim/test/cases/target/role_assignment/primary/b_async_primary_test.cpp) · [固定输入、步骤及见证](../history/reviews/SIM_Role_Concurrency_and_Async_Request_Review_20261119.md#单-m0-的-c1-与-c0)

PrimaryTopologyPort 提供具名映射契约。该基线中 TopologyService::BeginRouteMapping 已定义为抛出 logic_error，第三卡映射未实现。后续实现保留A父request/step/attempt及受影响Binding，T子步骤不重复申请父资格、不递归再发Primary；I执行原vendor调用，结果分别交T接纳绑定/active及A接纳分配，R保存路由与结束观察。旧返回、DB结果、部分效果和设备结束须分开交付，不以void Hook或返回目标槽完成父请求。当前`GetResetActiveFlag→UpdateDBActiveByIccId`、`SwapM0M2SimCards→SetTargetPrimarySlotId`和普通激活成功后`SetActiveSimFunc`分别采集失败/通知/重启轨迹；不存在于本基线的方法不据报告补造同名API。窄厂商端口随真实切片补，具体结束/结果协议仍待vendor与Owner确认。

AssignmentTransition带token，结束须匹配原资格；R错误和成功均先核对session/phase/member/step。A唯一授权同层业务重试，Unknown先核对，关闭旧Controller重试和detached CMI自调用后才启用新发令。

G2的WaitForLegacyPrimaryBeforeActivation只返回旧等待结果，不产生新租约。G3的AdmitActivationBeforeDevice接ActivationConflictRequest(step,sentSession)，返回ActivationConflictLease(owner,sentSession,domain,token)。ReleaseActivationConflict校验原租约与设备结束证据；Unknown交TransferActivationConflictToReconciliation保留责任，不能以进度false或一次bool查询代替登记/释放。

T激活等待、A切换资格和R设备租约是不同约束。跨Owner子请求有parent，不能拿一个Owner资格同步等待另一个Owner；相关冲突集合在唯一准入处一次登记。并发拒绝/排队/隔离为G3c行为增强，G2仍保持原轨迹。

<a id="consistency"></a>

## 16. 状态、并发、失败与恢复

| 层面 | 独立表达 |
| --- | --- |
| 接纳/效果/投影/存储/终态/交付 | 不合并为一个成功布尔，返回成功不证明网络可用 |
| current/historical投影 | 独立字段版本、加载attempt、失败和重试；同一Owner不要求同节点一致 |
| 发现跨Owner | R发起时会话和共序观察→T ledger→锁外Match/角色/存储→T最终复核；已写但过期仍须核对 |
| 字段冲突 | 预留覆盖锁外I/O，相关字段或角色域排序；不以拒绝迟到内存发布掩盖数据库已被覆盖 |
| 进行中/等待/租约 | 兼容进度可先清零，等待可结束，未知效果和资源责任仍保留 |
| 生命周期 | epoch、weak owner、在途计数、反注册和排空共同保护；引用计数不是卸载证明 |

重启从原存储、参数和可达设备事实重建，不恢复不存在的操作日志或同一任务ID。R资源Checking/Quarantined的解除依赖真实结束及可重用证据，预算耗尽保留局部隔离，不无限保留调用者/密码/BPP。

<a id="migration"></a>

## 17. 原功能迁移与生产接入

### 17.1 功能承接对照

| 原功能/来源 | 目标代码职责 | 保留或拆分方式 |
| --- | --- | --- |
| Core/SimManager初始化、槽能力，SIM-001～004 | H私有工厂、C桥、T运行清单、SlotCatalog | 不改变共享RIL、原发布时点和公共入口 |
| State、PIN/PUK、认证/IO，SIM-005～011 | `card/state/`卡态/失效，`card/security/`安全协议与具名短请求 | 不要求simId，不复制协议/剩余次数 |
| File、Records、Refresh及卡记录，SIM-012～019 | `card/records/`、`records/codec/`及`card/state/` | 保留卡型/解析/原LOADED路径；不把加载放入T事务 |
| InitData/InitIccId/账户缓存，SIM-020～022 | T TopologyService/AccountRegistry/BindingIndex | 身份/账户归T，建行角色由A片段提供 |
| 未知 ICCID 标签、空 Binding IMS，SIM-031.a/045.a | T 账户资料、I 字段存储 | [CD-01](AF2_Compatibility_Decisions_Approved_20261126.md#cd-01) 持久账户资格及 [CD-02](AF2_Compatibility_Decisions_Approved_20261126.md#cd-02) 当前绑定资格 |
| 名称、号码、查询回写，SIM-023及子项 | T资料/号码用例，R MSISDN，I字段存储，C完成 | 名称不写卡，号码先卡后库，查询回写独立 |
| 普通/force/卫星激活，SIM-024 | T激活用例；A准入/偏好；R设备；I Hook | active与进行中归T，各分支不统一事务化 |
| Voice/SMS/Data/Primary/Radio，SIM-025～030 | A AssignmentService/Aggregate，R协议 | 保留参数预写/条件恢复/重试与Primary→Data |
| 标签、资料、映射开始，SIM-031及子项 | T资料/映射用例；R软件状态 | 映射用例/厂商端口尚缺，人工ABSENT不证明物理拔卡 |
| 回调、Observer、重连/用户切换，SIM-032～035 | C登记、I技术token、T账户加载、R卡加载 | 当前只展开号码完成；完整订阅壳后续补齐 |
| 卡短信、电话簿、STK，SIM-036～040 | `card/sms_storage/`、`card/phonebook/`、`card/stk/`各自能力 | 不迁入完整短信业务或联系人业务 |
| carrier/APN/权限/运营商规则，SIM-041～045相关项 | `card/carrier/`及专属APN Adapter；T account/profile维护账户资料及IMS偏好，Loader账户字段经T接纳 | 不按SimAccountManager类名整类迁T |
| 下载/OSU，SIM-046 | 原EsimServiceClient/66250任务边界 | Core仅本地原语，远端完整实现仍需匹配证据 |
| 本地eUICC，SIM-047～054 | `card/esim/`原EsimManager/File/Controller及具名短请求 | 保留一个Manager内部普通/低优先级File、卡侧结果/通道/缓存 |
| DataShare/探测，SIM-055～056 | I store；T/A字段接纳；R探测 | 不直接建立新RDB或独立写缓存 |
| EXT/VSIM/卫星、serial、CMI等，SIM-057～060 | I/H/C及相应T/A/R Owner | 保留宿主门面/厂商ABI，按真实切片补端口 |
| FactoryReset、未装配缓存源，SIM-061～062 | 原网络Owner；缓存源不自动启用 | 不扩展为删Profile或新增活动writer |

这是一张源码责任定位表，完整功能断言、编号子项与审批条件仍以原功能/WU清单及主设计为准。

#### 17.1.1 原生产头/源完整覆盖（当前文件，目标落点为计划）

按`sim/include/*.h`与`sim/src/*.cpp`枚举共116文件（61头/55源），每文件在下表归组一次，数量是迁移来源计数，不是推荐新文件数。根BUILD实际引用54源；其中3源在eSIM条件分支，EsimManager本身始终列源、内部有disabled实现。`sim/test`的头/源/GN不计生产，报告56cpp/62h不能当本轮事实。混合职责类标明拆分，覆盖不等于整类搬迁或运行验收。

| 原文件stem（include/src分别以.h/.cpp存在者计） | 头/源 | 稳态主要落点 | 处理边界 |
| --- | --- | --- | --- |
| `icc_state`、`sim_state_handle`、`sim_state_manager` | 3/3 | card/state + card/security | 按状态/安全拆分；账户清理交T、Primary提示交A，原过滤与结果节点保持 |
| `icc_file`、`icc_file_controller`、`sim_file`、`sim_file_controller`、`sim_file_manager`、`sim_file_init`、`sim_file_parse`、`isim_file`、`isim_file_controller`、`ruim_file`、`ruim_file_controller`、`csim_file_controller`、`usim_file_controller`、`plmn_file`、`voice_mail_constants`、`sim_char_decode`、`sim_number_decode`、`sim_utils`、`tag_service`、`usim_function_handle` | 20/19 | card/records（含files/codec子集） | 各卡型EF/Records/Refresh与MSISDN；解码子集进codec，表格独立target；不把所有辅助类视为纯函数 |
| `mcc_pool` | 1/1 | card/carrier/matching的独立表格target | 搜网精确复用；FFRT/懒初始化依赖保留，不进纯support |
| `sim_account_manager`、`sim_state_tracker`、`operator_config_cache`、`operator_config_loader`、`operator_config_hisysevent`、`operator_config_hisysevent_enum`、`operator_config_matchsim_info`、`operator_file_parser`、`operator_matching_rule`、`icc_operator_privilege_controller`、`icc_operator_rule`、`pdp_profile_rdb_helper` | 12/10 | card/carrier | 运营商配置/匹配/权限/APN；Tracker实际归配置，PDP helper为专属适配 |
| `icc_dialling_numbers_cache`、`icc_dialling_numbers_handler`、`icc_dialling_numbers_manager`、`usim_dialling_numbers_service` | 4/4 | card/phonebook | 电话簿PBR多级加载/ADN/FDN |
| `sim_sms_controller`、`sim_sms_manager` | 2/2 | card/sms_storage | 卡短信存储及原错误/剩余空间 |
| `stk_controller`、`stk_manager` | 2/2 | card/stk | STK主动命令/会话/终端响应及原EXT/CES出口 |
| `radio_protocol_controller` | 1/1 | device/radio | R设备协议；A持参数/切换与唯一业务重试 |
| `esim_controller`、`esim_file`、`esim_manager` | 3/3 | card/esim | 单一Manager内普通/低优先级File，协议不复制 |
| `sim_manager` | 1/1 | infrastructure/compatibility/api + lifecycle | 公共门面部分归C，创建/初始化发布归H，设备原语委托R |
| `multi_sim_controller`、`multi_sim_helper`、`multi_sim_monitor` | 3/3 | T/A/C/R按责任拆分 | 按账户T、角色A、订阅C、执行R拆方法，不整类迁移 |
| `sim_rdb_helper`、`sim_rdb_info`、`card_file_detect_manager`、`telephony_data_helper` | 4/3 | account + role_assignment + 跨Owner技术连接（尚无独立实现，业务Adapter随Owner）（及R输入） | 探测原输入R；字段/DTO翻译T adapters；技术连接I；角色片段仍由A接纳 |
| `sim_account_callback_death_recipient`、`start_osu_result_callback` | 2/2 | infrastructure/compatibility/events、card/esim/provisioning | 账户死亡适配归C，OSU专属接缝随eSIM；不复制66250任务，空回调不证明任务闭环 |
| `sim_constant`、`sim_data_type` | 2/0 | 按消息/能力精确共享target（原声明单一定义） | 单一定义精确导出；内部常量按能力私有化，不新公开ABI |
| `sim_cache_sync_manager` | 1/1 | 未装配来源，不自动启用 | 当前未装配，不自动进入活动构建；保留来源追溯后按独立启用/清理决定处理 |
| **合计** | **61/55** | **116来源文件各一次** | **不是已迁移数量** |

关键分解依据：SimAccountManager::Init装配OperatorConfigCache及SimStateTracker（后者创建Loader）；权限控制由HasOperatorPrivileges按原调用创建。Tracker的ICC_LOADED/OPKEY回调属于配置责任。UsimFunctionHandle是UST指针/长度包装，TagService用于SimFileParse及USIM PBR。PlmnFile有Parcel，VoiceMailConstants读取配置/EXT；不将名字含Constants/Pool就当纯基础值。CardFileDetectManager与SimRdbHelper实际有持久化业务字段，必须保持一次原物理建行/更新、T/A分别接纳，不用两个Adapter各重写一次整行。

### 17.2 按WU覆盖全部写入口

此处仅定位实现契约。每个物理键的写者、阶段与退出条件只在[D §5.2.1](../migration/SIM_Architecture_Refactor_Design.md#sc03-ledger)维护。

| 写权单元 | 目标责任 | 迁移必须同时检查的入口 |
| --- | --- | --- |
| WU-01 | T当前/历史账户与绑定 | InitIccId、建行、缓存排序、GetList/GetAllList、Monitor/卡探测重查 |
| WU-02 | T active投影 | InitActive、普通/force/卫星、UpdateDBActiveByIccId、ForgetAllData及重载 |
| WU-03 | A Voice/SMS及角色字段 | 默认卡setter、建行片段、当前缓存/去重值、重载，不能由T整行回灌 |
| WU-04 | A 的角色与偏好 | 所有偏好调用经 §7 同键准入，§15 的各分支保留原效果前缀；H 按 §11 查收据 |
| WU-05 | T 的账户字段与按槽标签恢复；另有具名用例的无后缀兼容输出 | T 通过字段级存储端口接纳查询后台与探测写。无后缀旧输出经 C 原节点交付 |
| WU-06 | R状态/Records/卡缓存 | 物理和软件输入、卡型File完成、Refresh、ClearData、LOADED回写 |
| WU-07 | 各用例步骤；T激活/A切换进行中 | 超时、旧重试、全部detached自调用、回包、失败恢复；O不接管业务字段 |
| WU-08 | R eUICC资源与缓存 | 普通/低优先级File共域、查询开通道、关闭重试、Profile结果与库存 |
| WU-09 | C登记/I token/T账户加载/R卡加载 | 首帧、死亡清理、用户切换、服务重连和在途注销，不保留双writer |

### 17.3 生产接入边界

先形成可验证的原行为切片，再按WU收口入口与唯一Owner。G2依赖治理保持旧解析时点、错误及原活动对象；G3按方法单独验收固定目标、准入、资源隔离与重试收紧。骨架不能直接作为完整G2替换实现。

接管前停止受影响受理并排空或隔离在途，导入原语义字段状态后一次转移写权，关闭旧独立writer及重复发令。只读影子比较只使用无副作用输入/纯规则，不能双发设备、双写DB/参数或双发Hook/通知。

历史 G2a 接入曾在原产品/Core 测试显式源表加入 query/binding 候选。2026-11-16 已回退。本文输入 bd4fbe833 的产品仍走原 Core/Manager，参考实现位于 test/framework/internal/host/g2a_reference；是否拆私有SIM SO是工程部署决策，不由源码目录数量决定。

<a id="1731-g2a-getrealsimcount-当前只读闭包"></a>

#### 17.3.1 G2a GetRealSimCount 历史只读闭包

本节至 §17.4 前仅叙述历史接入。该次只读增量的代码提交为 `ff1c6ef2ea73d36ab83a7ac2c276036c6f9a6a58`，保留旧查询的参数宏、EXT和Fallback，不利用T账户数或SlotCatalog重算。路径及责任如下：

| 真实文件/接口 | 责任与边界 |
| --- | --- |
| core/src/core_service_sim.cpp：GetRealSimCount / AttachReadOnlyQueries | 原Core入口，SIM_SLOT_COUNT_REAL仍先在原TU求值；空Manager回退与原返回保持 |
| core/include及src/legacy_sim_query_binding.* | H旧对象适配，持原ISimManager/ITelRilManager及其控制块；不创建第二实例；SameObjectAndControlBlock拒绝仅地址相同的伪附着 |
| multisim/infrastructure/compatibility/api/real_sim_count_query.* | C旧查询读投影与RealSimCountHostPort；Query只委托ReadLegacyRealSimCount，不依赖T/A/CardRuntime/Session/Resource或平台实现 |
| sim/src/sim_manager.cpp及telephony_ext_wrapper/src/telephony_ext_wrapper.cpp | 未改动的原生产读源，原宏/atoi、EXT覆盖及返回传播 |
| core/src/core_service.cpp | 原SimManager与共享RIL在原初始化/发布点后附着；此装配已按用户授权合入main，产品准入仍未完成 |

Query位于infrastructure/compatibility/api而不是account：本查询读取旧Manager/EXT结果，不是账户事实投影，无独立业务状态。readonly_query target仅作为testonly叶子验证这两个文件；该历史版本的产品源表曾直接编译同一cpp，不能把testonly依赖传入生产或再把实现重复链接。既有逻辑target不合并；检查器禁止该叶子include其他业务实现。

2026-11-05复验收窄该叶子的工程边界：Core产品/显式测试及主机源表只为G2a增加 `services/multisim/infrastructure/compatibility/api` 头搜索路径，readonly_query不导出整个骨架include配置；路径、同步只读职责及原24个target不变。当前代码/主机差分和产品门禁见[执行状态§10](../execution/SIM_Refactor_Execution_History_20261130.md#g2a-revalidation-20261105)，不改变上表历史代码来源和产品批准状态。

顺序SetSimManager先清旧绑定；空RIL附着失败也清旧绑定；重复附着保持单一引用，替换/清理释放旧对象。该历史轮次重跑了七场景主机差分、控制块/替换负例和六函数正执行审计，见[执行状态§3.4](../execution/SIM_Refactor_Execution_History_20261130.md#g2a-bplus-m1)。它们不证明并发热替换或原Core/Manager完整初始化。完整OnInit仍受匹配SimData契约阻塞；产品/Feature/原SO发布及冒烟未验证；本次用户授权源码合入main不等于产品准入，也不授权进入写业务切片。

### 17.4 长期变化与测试传播

主设计§6.6的四类演进场景是条件性隔离分析，不是设备功能承诺。四卡需同时核对SlotCatalog/装配、T绑定、A角色候选/资源域、R协议硬编码、C权限投影；逻辑端点数、Port数、激活配额和Modem栈数分别建模，不能只扩数组。MEP动态Port/Profile绑定由T接纳R观察，catalog不保存当前映射；新增一槽多绑定是否改schema依外部契约，非目录决定。

初始化/激活新硬件主要触及R state/records/radio和T activation；Primary握手/恢复主要触及A primary及R radio/resource。若设备协议下沉RIL，可优先替换R Adapter，但现RadioSwitchResult含phase/protocolSession，只有返回、错误、部分效果、通知/完成等值时才可认为T/A/C稳定；功能上移也须先证明底层原来承担的责任，不能虚构掉卡回退归属。共享会话、资源与条件编译会扩大必要回归，不能预先承诺“潜在传播为零”或“只测一个目录”。实际验证按切片依赖、原可见轨迹和Feature矩阵选择。

<a id="reading"></a>

## 18. IDE阅读与开发定位

1. 从[SimModule装配](../../../services/multisim/infrastructure/assembly/sim_module_factory.cpp)及两工厂声明区分附着、拥有与发布。
2. 看[LegacySimFacade](../../../services/multisim/infrastructure/compatibility/api/legacy_sim_facade.h)和[完成路由](../../../services/multisim/infrastructure/request/request_context.h)，区分号码受理/callback、同步int与内部回执。
3. 沿[T号码用例](../../../services/multisim/account/number/set_show_number_use_case.cpp)→[应用计划](../../../services/multisim/account/number/show_number_plan.cpp)→[账户接纳](../../../services/multisim/account/topology_service.cpp)→[字段/发现存储](../../../services/multisim/account/account_store.h)。
4. 看[AccountRegistry](../../../services/multisim/account/account_registry.cpp)、[BindingIndex](../../../services/multisim/account/binding_index.cpp)、[观察ledger](../../../services/multisim/account/discovery/discovery_observation_ledger.cpp)和[激活进度](../../../services/multisim/account/activation/activation_progress.cpp)的有限纯实现。
5. 看[A模式计划](../../../services/multisim/role_assignment/primary/primary_switch_plan.cpp)和[运行端口](../../../services/multisim/role_assignment/primary/radio_execution_port.h)，再回A应用伪代码，勿将一个普通分支推广为所有Primary路径。
6. 沿[R窄结果桥](../../../services/multisim/card/runtime/card_runtime.h)、[LoadSession](../../../services/multisim/card/records/load_session.cpp)、[资源转移](../../../services/multisim/device/resource/resource_barrier.cpp)对照原生产真实写点。
7. 最后看[本地Profile短请求](../../../services/multisim/card/esim/local_card_requests.cpp)、SessionRegistry期望和A提示出口。

| 要改的功能 | 稳态主入口（计划） | 协作边界 |
| --- | --- | --- |
| 发现/重载/身份或绑定 | account/discovery + account纯规则 | A角色资格、card/state/records、T专属Adapter |
| 号码/名称/标签/IMS | account/number + profile（计划） | R records、T adapter、Core IMPU Host、C output |
| 激活/force/卫星 | account/activation | A准入、R radio、T Hook、C同步完成 |
| 默认角色/Primary/Data重试 | role_assignment/default_roles + primary | T mapping、R radio/resource、A参数/输出 |
| PIN/EF/本地Profile | card/security、card/records、card/esim各自具名入口 | card/state及device/resource；Profile另有T/A提示与双结果 |
| 卡文件/电话簿/短信/STK/配置 | card对应能力 | 原协议及受控跨能力查询，不绕路T/A |
| 回调登记、首帧、死亡/重连、通知 | infrastructure/compatibility/events | 平台技术token与T/A/R加载入口 |
| 外部头/符号/对象装配 | infrastructure/assembly/exports；窄codec/表格target | Core/搜网/RIL/innerkits/卫星各自构建与原控制块 |

上述为目标导航；前面的可点击链接和§21仍全部指当前存在文件，不能要求IDE跳转尚未实施的计划路径。

IDE转到定义只会落到已有定义。业务方法未定义是当前状态，不能推断它已隐藏在Adapter中；附录逐文件列出有限实现与声明边界。

<a id="gaps"></a>

## 19. 未实现内容与局部设计缺口

| 尚未具备的内容 | 不应宣称 | 对应接入条件 |
| --- | --- | --- |
| 产品业务 IO 与原写点准入 | Host C0 已覆盖全部 Primary 分支，或号码/激活/Records 已完成替代 | 按原函数和错误分支闭合，逐WU关闭旧写者 |
| 工厂/匹配销毁/真实宿主完成 | 构造可读即已可初始化或安全卸载 | 原对象身份、发布时点、失败路径及代码寿命验收 |
| 匹配provider、外部写者与可重入协议 | 本地Store或锁等于全局CAS/事务 | 匹配fork命令/schema、默认角色及外部写者证据 |
| 厂商命令结束/通道静止、细分并发域 | bool证据、超时或本地清零证明硬件结束 | 命令级因果、结束/可靠失效、资源可重用及预算 |
| 文件双向桥与PIN记忆 | VerifyPinRequest/LoadSession存在即覆盖全部安全/booster业务 | 原File关联/回退/Opkey偏序；真实五类Hook、身份/敏感寿命与安全Owner裁决 |
| 厂商映射父子结果及外部准入 | BeginRouteMapping声明或本仓屏障控制所有vendor旁路 | 原返回/部分效果→T/A接纳→R结束证据；共同协议及产品轨迹 |
| 66250完整任务、产品Port/MEP能力 | Core复制下载/补偿或目录容量代表设备能力 | 匹配服务/产品/设备证据，只阻塞相关切片 |
| AF-1 补充契约（唯一屏障注入、SimModule 核心装配与关闭收据、Radio 参与者规划、偏好入口准入） | 文档中出现接口形态即已实现或已批准 | 架构负责人签收后按 AF-2 实施；偏好冲突处置另需产品证据 |

本批已修正的接口表达不等于这些生产条件已关闭；保留草案/未接入标记。报告记录继续保留历史输入，不回写为本批设备成果。

<a id="verification"></a>

## 20. 检查记录与验证限度

### 20.1 历史记录与本轮验证

2026-10-30的设计与源码落地记录按原执行状态§3.1保留，不继承为当前工作树PASS。现行命令见[架构规则](../../../services/multisim/test/cases/architecture/README.md)，各次实际结果记录在[唯一执行状态](../../SIM_Refactor_Execution_State.md#current-status)。GN只构建testonly骨架对象，纯规则单独链接运行；不证明完整产品链接、行为等价、并发/设备或provider验证。

<a id="inventory"></a>

## 21. 附录：逐文件功能及实现状态

全部B+输入文件的逐文件映射见[source_migration.json](../../../services/multisim/test/cases/architecture/source_migration.json)的layout_revision（输入5404aefe，88项，含old/target、SHA256、动作、logical_owner及依赖/测试影响、remaining_work）。本分支G2a两个新增文件由同一清单的additions记录，含历史源码路径/提交/摘要和readonly_query逻辑target；两历史集合合计90文件；后加设计副本按documentation_additions精确摘要追溯。目录迁移时的91项输入/目标、风险与Owner见directory_migration_20261112.json及本批迁移映射；历史输入摘要与layout_history不改写。§3.1列出全部实际业务文件。

原73文件的destinations继续指向当前落点，并保留原摘要和拆分来源；layout_history保存上一轮layout_revision，当前记录不可用前轮PASS代替。每个C++输入除预处理指令外的token顺序必须与本轮输入一致；include另由边界检查与GN验证。未实现的方法不补成功桩。

<a id="batch-01"></a>

## 第一批设计输入如何落实到实现

根据[主设计边界](SIM_Target_Architecture_Design_v1.2.md#batch-01)，各行须在对应裁决可信生效后实施。先沿现有对象图核对输入和写权，新增共享签名另行评审。

| 入口与责任 | 实现约束 | 完成条件 |
| --- | --- | --- |
| Account 发现计划 [LD-29](../../SIM_Architecture_Decision_Record_Batch_01.md#ld-29) | 由设备拓扑、端口能力、卡身份和宿主配置形成带来源的输入。分开计算查询投影和持久化意图。写指定值、写 INVALID_VALUE 均须置 DiscoveryLabel，不更新则清除此位并省略该列。 | Columns、实际写入桶和分列证据相符。重插不写列时保留并发新值。 |
| Account 对账 [LD-02](../../SIM_Architecture_Decision_Record_Batch_01.md#ld-02) | 按原请求关联代次、身份、列掩码与真实完成证据。缺证补证，矛盾隔离调查，确认部分写入转业务处置。设计诊断、调查入口及退出条件，禁止自动重写、推断失败、提前发布或长期挂起代替恢复。 | Store 可证明效果，Account 复核绑定资格，Role Assignment 确认预留处置。Drain 枚举未结原票，无关账户可前进。 |
| Card 文件 [LD-17](../../SIM_Architecture_Decision_Record_Batch_01.md#ld-17) | 按当前应用及代次接纳 IST 回包，读取时核对身份和有效数据，撤销后不可见。 | 不支持、不可用或无有效数据返回空串，保持现有签名。 |
| Card 记录 [LD-34](../../SIM_Architecture_Decision_Record_Batch_01.md#ld-34) | 先校验偏移、剩余长度、代理对和迭代器。仅四类输入采用字段级处置。消费者区分失败与有效空值，保留无关字段。 | 单次失败不覆盖旧值，安全负控与既有双端回归分开。 |
| 校验请求 [LD-18](../../SIM_Architecture_Decision_Record_Batch_01.md#ld-18) | 接纳时保护排队任务，复用 Runtime 在途管理。Infrastructure 同步首装、复用、使用结束与空闲回收，跨槽复核计时事件。投递、加载、解析或校验失败均结清原责任。 | Card 按本代接纳。SimModule 停止后拒新，全部真实效果结束后幂等关闭并清空句柄、符号。 |

组件可复用的证据和公共文件追加边界见[开发与测试指导](../../SIM_Test_Engineering_Developer_Guide.md#batch-01)。
