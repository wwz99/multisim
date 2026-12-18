# SIM 多卡迁移与开发总览

第一次参与 SIM 重构时，先按开发人员指导书找到可领取的任务、启动 AI 并验收交付。本页提供项目全景、并行分工和唯一的统一 AI 提示词。 [开发人员任务领取与 AI 开发指导书](SIM_Developer_Task_Onboarding_Guide.md) · [统一 AI 开发提示词](#ai-task-prompt)

## 项目目标

现有 SIM 代码把账户、默认角色、卡状态、设备命令和生命周期集中在少数管理对象中，槽位还同时用于位置、路由和旧缓存索引。增加卡形态或处理并发、换卡与恢复时，这些职责容易相互影响。

目标是由 [`services/multisim/`](../services/multisim) 逐步承接 [`services/sim/`](../services/sim) 的业务，按业务事实划分模块、收窄依赖，并使设备执行、请求关联和关闭过程可验证。迁移要保持原有对外 API、ABI、错误顺序、返回值及输出参数、持久化和通知行为。有批准的兼容差异时，按对应契约验收。见 [AD-01～AD-04](reference_archive/architecture/SIM_Target_Architecture_Design_v1.2.md#architecture-ready-decisions) 和 [CD-01～CD-04](reference_archive/architecture/AF2_Compatibility_Decisions_Approved_20261126.md)。

## 整体架构

```mermaid
flowchart LR
    L["Legacy 生产实现<br/>账户、角色、卡操作及设备协同"]
    C["infrastructure<br/>兼容入口、请求关联和生命周期"]
    A["account<br/>账户、绑定、资料和激活"]
    R["role_assignment<br/>主卡及默认 Data、Voice、SMS"]
    S["card<br/>卡应用、Session、卡文件和 eSIM"]
    D["device<br/>Radio 和物理资源"]
    H["外部存储及设备<br/>Provider、RIL／HDI"]
    L -.->|逐项对照迁移| C
    C --> A
    C --> R
    C --> S
    S -->|"卡观察"| A
    A -->|"绑定和资格"| R
    S -->|"卡命令"| D
    R -->|"Radio 请求"| D
    A -->|"账户持久化"| H
    D -->|"设备执行"| H
```

图中的箭头表示迁移关系或业务协作。每项业务事实由一个 Owner 写入，跨模块走窄接口。换卡要区分槽位、账户、绑定和 Session，合法稀疏 `simId` 按持久身份处理。异步结果只结清原请求，设备真实结束后才能承诺资源可复用。Core 持有共享 RIL，SIM 装配和关闭沿用宿主责任。源码与调用关系见[业务源码导航](SIM_Development_Guide.md#source-navigation)和[源码详细设计](reference_archive/architecture/SIM_Multisim_Source_Architecture_Detailed_Design.md#architecture)。

<a id="progress"></a>

## 当前进度

| 看哪个交付结果 | 台账能证明什么 |
| --- | --- |
| 架构基础 | AF-1 已签收，AF-2 M9 已达到 Host Architecture Ready。五组业务目录、Host 对象装配和回归样板已建立，可供后续迁移复用。 |
| 多卡激活演进 | 容量准入契约、槽合法性规则和多卡门禁已建立。四卡激活业务未实现。 |
| Legacy 行为分析 | 62 条行为事实都已按当前源码逐条阅读，没有仅凭设计推断的条目。每条仍有未证实或没有用例的内容，写在 `open_items`，所以都标为部分证实。需要人裁决的旧行为另行登记。 |
| 测试用例建设 | 已有 Legacy、Target 和 Both 测试入口及 Oracle 对照。测试建设的整体完成率未统计。 |
| Target 生产代码迁移 | 已有账户、角色和卡操作等实现切片，可在 Host 验证。迁入的生产功能占比未统计。 |
| 单任务整体验收 | 67 张任务卡中整卡验收为 0。 |
| 产品接入与生产切换 | 9 个写权单元均由 Legacy 承担生产写入。真实环境联验及逐单元切换仍受产品门禁约束。 |

里程碑以[执行状态](SIM_Refactor_Execution_State.md#current-status)为准。基础架构和多卡激活演进是两个独立里程碑，都不表示业务迁移完成。任务分组、T3 准入、阶段记录、Legacy 证据和共享文件责任的当前数字由任务台账生成，见[分类统计](SIM_Claimable_Tasks.md#statistics)。不同口径的数字不能合成一个完成率。每项通过证据只覆盖所记录的后端、输入与环境。

<a id="roadmap"></a>

## 路线图与分工

M9 提供共同的起点。负责人可沿台账原有的四个排期批次分工。每项任务按自己的硬前置进入实现，同一批次内也有先后关系。

| 已有排期 | 任务数 | 这一阶段交付什么 |
| --- | ---: | --- |
| Wave 1 · 核对共同基础 | 11 | 确定账户查询、卡状态与设备资源的可观察行为，补解码、权限和回调的定向测试。 |
| Wave 2 · 接入第一批消费者 | 12 | 在所需前置满足后，接入账户发现、PIN2、透明卡文件、Radio 成员、STK 和 eSIM 开通道等能力。 |
| Wave 3 · 联通业务流程 | 36 | 补齐资料重载、主卡及默认角色、卡内短信和电话簿、运营商规则、eSIM 配置管理与外仓协作。 |
| Wave 4 · 产品接入与切换 | 8 | 验证启动和停止、构建与公开入口，汇合全配置及真实产品证据，再逐写权单元切换与清理。 |

下面以“从卡上读短信”为例。每条实线都是台账中已存在的**直接硬前置**，完整图含 182 条边。

```mermaid
flowchart LR
    A["P2.1-T01<br/>识别卡状态"] --> C["P2.5-T01<br/>读取卡文件"]
    B["P2.2-T01<br/>申请设备资源"] --> C
    C --> D["P2.6-T01<br/>加载及刷新卡资料"]
    D --> E["P4.2-T01<br/>读取卡内短信"]
    E --> F["P7.3<br/>产品组合回归"]
    G["P7.1<br/>确认产品配置"] --> F
    F --> H["P7.2<br/>逐单元试切与回退"]
    H --> I["P7.4<br/>退出旧生产入口"]
```

例如，读取卡内短信还需要 P2.5-T02 的按记录读写能力。P7.3 要汇合 P7.1 及全部 63 个 P1～P6 叶子任务的证据。分工时先查 `depends_on` 和共享文件维护人，再按 `wave` 安排成员。

Linux 替换专项以相同生产消费入口完成 Legacy/Target 的独立配置验证。
设计交接建议状态为 `MULTISIM_LINUX_REPLACEMENT_ARCHITECTURE_DESIGN_READY`。
后续实施按 P6.1/P6.2/P6.3 等正式任务的前置推进，完成后另验
`MULTISIM_LINUX_INTEGRATION_REPLACEMENT_READY`。P7 产品验证与生产写权试切保持独立。
[实施工作包及交接准入](reference_archive/architecture/SIM_Linux_Host_Integration_and_Replacement_Design.md)

**优先协调多人依赖的任务。** 按直接后续任务数统计，排除共同的 P7.3 产品联验。满足某一前置仅解除该条约束，同一后续任务可能还在等待其他交付。

| 关键任务 | 直接后续数 | 负责人应先协调的交付 |
| --- | ---: | --- |
| [P2.6-T01 卡资料加载](SIM_Development_Guide.md#p26-t01) | 7 | 提供可按卡和轮次区分的加载结果，供电话簿、卡内短信、运营商配置等消费。 |
| [P5.1-T02 通道关闭](SIM_Development_Guide.md#p51-t02) | 7 | 提供命令分片、关闭和真实结束的证据，供 eSIM 配置、下载和运营商授权规则读取使用。 |
| [P2.1-T01 卡状态](SIM_Development_Guide.md#p21-t01)、[P2.1-T02 可信拔卡](SIM_Development_Guide.md#p21-t02) | 各 6 | 卡安全、文件访问、账户发现和通道的前置。P2.1-T01 的组件交付能否视为满足前置，按 LD-27 可信生效状态和生成视图核对。 |
| [P2.2-T01 设备资源](SIM_Development_Guide.md#p22-t01)、[P2.2-T02 资源复用](SIM_Development_Guide.md#p22-t02) | 各 6 | 提供物理域、路由和真实结束的凭据。 |
| [P2.4-T02 结构化解析](SIM_Development_Guide.md#p24-t02)、[P5.1-T01 开通道](SIM_Development_Guide.md#p51-t01) | 各 6 | 分别供运营商规则和 eSIM 下载解析、eSIM 配置与下载使用。 |

**Host 与产品环境的分工。** Host 可重复验证字节解码、同一输入的双后端差分、受控晚回和关闭顺序。精确用例与 ASan/TSan 按实际运行范围交付。真实 Provider 写入、Binder 身份与死亡、RIL/HDI 物理域和设备结束、原生构建/ABI、外仓联验及写权切换须取得对应产品环境证据。各卡的 `product_gate` 给出具体边界。

<a id="domains"></a>

## 业务迁移全景

每个任务按业务领域计一次，共 67 张。各领域有多少任务可以领取、多少在等前置，见[业务领域统计](SIM_Claimable_Tasks.md#statistics)。父包、SIM 行为项和写权单元分别追踪。[任务 JSON](SIM_Migration_Tasks.json)

| 业务领域 | 任务数 | 当前交付门禁 |
| --- | ---: | --- |
| [账户、绑定、资料与 IMS 偏好](SIM_Development_Guide.md#account-tasks) | 9 | 原生入口、写后返回裁决、Provider 与发现原票证据 |
| [卡状态、安全、EF 与 Records](SIM_Development_Guide.md#card-tasks) | 13 | 可信观察、双槽通知、公开及产品卡态与 EF 前置 |
| [设备资源与 Radio](SIM_Development_Guide.md#device-tasks) | 4 | 真实物理域、路由与设备完结 |
| [账户激活与主卡](SIM_Development_Guide.md#primary-tasks) | 6 | 卡态、资源、角色写集与厂商拓扑 |
| [默认语音、短信与数据角色](SIM_Development_Guide.md#role-tasks) | 2 | 角色写集、原参数与恢复顺序验证 |
| [卡内电话簿、短信与 STK](SIM_Development_Guide.md#card-app-tasks) | 6 | 按卡态、PIN2、EF 和加载任务的硬前置推进 |
| [运营商配置、IMS 能力与权限](SIM_Development_Guide.md#carrier-tasks) | 6 | Records／解析、通道及 Provider/重连证据 |
| [eSIM 卡侧与 vSIM/外仓协作](SIM_Development_Guide.md#esim-tasks) | 8 | 通道和设备资源前置，外仓协议及真实产品证据 |
| [生命周期、异步机制与公开兼容](SIM_Development_Guide.md#integration-tasks) | 9 | 真实 FFRT/Binder、Caller、Registry、装配及 ABI |
| [产品验收与生产切换](SIM_Development_Guide.md#product-tasks) | 4 | 原生产品组合、逐 WU 验收和切换授权 |

## 开始开发

从[任务准入视图](SIM_Claimable_Tasks.md)选现在可以领取的任务，从领域表进入业务任务卡，再按开发人员指导书确认领取阶段、依赖与共享文件分工。任务执行时提交完整提示词，`task_board.py --task <任务编号> --prompt` 可以直接输出填好编号的版本。编写、执行和调试测试时使用测试工程指导书。 [领取步骤](SIM_Developer_Task_Onboarding_Guide.md#claim) · [业务任务卡](SIM_Development_Guide.md#business-tasks) · [测试工程指导](SIM_Test_Engineering_Developer_Guide.md)

<a id="current-work"></a>

## 当前开发重点与并行分工

| 批次 | 当前进度与领取条件 |
| --- | --- |
| 2E · 账户 | P1.3 已有 CD-01/CD-02、常规双端 Oracle 和原票隔离。P1.2 与 P1.4 分别复用发现/Reload、号码回退/CD-03 样板。可先做窄取证，实施分别等 P1.2 的查询及失效契约、P1.3 的 P1.1-T02、P1.4 的 P2.6-T02。 |
| 2F · 卡态与安全 | P2.1-T01 Card 组件通过独立复审。P2.3、P2.5 和 P4.3 可复用原 Session、同 raw 换代及输出意图准备 T1/T2，正式实施沿原硬前置。 [阶段准入](../services/multisim/test/docs/evidence/p2_1_t01_physical_card_state/T4-review.md#t4-rereview-admission) |
| 2026-12-13 实现核对 | P3.2-T01、P3.3-T01、P3.4-T02、P3.5-T01/T02 的 Host 实现已存在，只补产品证据或复核前置；P3.1-T01、P3.2-T02、P3.3-T02、P3.4-T01、P2.5-T01、P2.6-T01/T02 部分实现；ADN（P2.5-T02 → P2.6-T01 → P4.1）未实现。 [实现核对](SIM_Development_Guide.md#implementation-audit-20261213) |
| 2G · 双槽与产品门禁 | D1～D5 和回调/资源的 Host 单项可复用。P2.1-T02 与 P6.4-T01 并行准备，合成一条双槽时轨，核对六类通知的次数、载荷、顺序和快照。P2.2-T01/T02 可分别取物理域与真实结束凭据。 |

上表是各批次的背景。现在能领取哪些任务、T3 是否开放，以[任务准入视图](SIM_Claimable_Tasks.md)为准。P1.1-T01/T02 可继续账户入口取证，P2.4-T01/T02 可按现有排期独立补解码 Oracle，其中 P2.4-T01 的 CPHS 解码已开放 T3。共享 Session、装配、卡命令、测试源表与 Scenario 由[共享文件责任表](SIM_Claimable_Tasks.md#shared-files)中的维护角色评审，具体人员待项目负责人指定。设备、真实 Provider/通知、原生 SA/IPC、eSIM/vSIM 和产品 ABI/CFI 仍受产品环境门禁。P7.3 汇合产品证据后才办理试切。 [审计矩阵、依赖与验收条件](reference_archive/execution/SIM_Migration_Batch_2E_2G_Status_Audit.md)

<a id="ai-task-prompt"></a>

## 统一 AI 开发提示词

本节是统一提示词的唯一权威版本。复制完整代码块，只替换首行的 `<任务编号>`。任务 JSON 的 `prompts` 和 `prompt_index` 为兼容字段，执行以本节和结构化任务条款为准。C++ 注释模板及交付自检见[统一编码规范](MultiSIM_CPP_Coding_Standard.md#functions)和[AI 注释规则](MultiSIM_CPP_Coding_Standard.md#ai-comments)。

```text
请在当前仓库执行 SIM 多卡迁移任务 <任务编号>。

1. 确认当前仓库根、分支、完整 Git SHA、工作区状态和授权，先读适用的 AGENTS.md。
   从该检出读取 telephony_core_service/docs/SIM_Migration_Tasks.json，
   用 JSON 解析器定向提取 tasks[任务编号]。仓库、文件或任务条目不可用时先报告。
   在 telephony_core_service/ 下运行 python3 -B services/multisim/test/scripts/task_board.py --task <任务编号>，
   取得 T1～T4 准入结论。按 sim_ids 查 behavior_facts 的 confirmed_behavior 和 open_items，
   查 decision_register 中含本任务的条目。用 telephony_core_service/docs/SIM_Development_Guide.md
   的短卡确认业务目标，依据 legacy_source、target_directory 和 permitted_scope 定位当前文件。
2. 按 development_guide.status_definitions 解释 status，核对可用的 stage_status 和
   claim_notes。逐项读取 depends_on 中前置任务的阶段、契约和证据。
   parallel_candidates 和 successors 用于分工。同时核对顶层
   shared_file_ownership（paths、maintainer_role、reviewer_role）、其他人的未提交改动和适用 product_gate。
   第一批技术依据见 telephony_core_service/docs/SIM_Architecture_Decision_Record_Batch_01.md。
   T2 另查 LD-28。只有该项可信生效且共享规则已启用，合法领取者才可免逐次许可追加自己的独立用例。
   未启用时按原共享登记先取得同意。任务号不能证明身份。既有用例、Fixture、Oracle、门禁均不得借此修改。
   开工前先报告任务号、选择的阶段、前置证据或缺口、拟改文件和共享维护角色。继续最早尚未闭合且当前允许的阶段：
   T1 定向只读取证，T2 刻画行为和建回归，T3 只在准入结论为“可以开始”或“部分可以开始”时
   实现已开放的范围，T4 交独立审查人。其他情况不改 Target 生产代码，记录其余阻塞。
   open_items 是尚未证实的内容，不能当作已知行为。DECISION_REQUIRED 的建议不是结论，
   停下它的 blocks 所写分支。不得自行扩大 permitted_scope、修改 depends_on 或填写裁决结论。
   对任务卡“裁决与权限”中列出的每个编号运行 task_board.py --decision <编号>，按其中的
   “裁决前允许/禁止”工作。涉及裁决的实现和验收，只能依据 formal_decisions，以及 outcome 为
   APPROVED 且已在可信基线中的 resolution；historical_proposals 中的历史提案（如 CD-05～CD-23）
   不是依据。AI 不能新增、修改或删除批准记录。Target 与 Legacy 已定义行为不一致时修 Target；
   只有 Legacy 未定义、两种外部结果都说得通，或需要改变 Legacy 已定义语义时，才停下该分支，
   按 decision_register 的格式起草 DECISION_REQUIRED 条目并说明证据，继续不受影响的部分。权限分级见
   telephony_core_service/docs/SIM_Architecture_Decision_and_AI_Authority_Guide.md。
3. 从 legacy_source 和 legacy_entry 核对真实旧调用链。确认输入及校验次序、返回和 out、
   数据写入与部分效果、通知顺序、重试、迟到回包和关闭条件。读 Target 对应设计、
   target_existing_files、target_reverse 和实际 GN，明确 Owner、端口、请求与写权。证据矛盾时记录两边
   的来源、SHA、复现条件及待裁决事项。已批准行为按对应契约处理。
4. 新增或修改 Target C++ 或相关 C++ 测试前，必须读取并执行
   telephony_core_service/docs/MultiSIM_CPP_Coding_Standard.md 第 2.2 节及第 10 章的 AI 注释规则。
   必须随代码生成或更新注释，按 MultiSIM 统一 Doxygen 模板编写适用的函数头。复杂业务函数、
   状态机、异步及生命周期代码必须说明业务意图和约束。按规范解释影响理解的现代 C++ 机制。
   注释必须有实际代码、业务契约和架构依据。禁止猜测或添加空泛、凑数的注释。
5. 检查既有测试、Fixture、Scenario、Oracle 和构建入口，制定 permitted_scope 内的
   最小方案。按当前阶段增加或调整正常、异常、边界以及适用并发/生命周期测试，
   复用正式对象图及外部 Mock。其他 Owner、共享源表和共同 Scenario 由对应维护人处理。
   要声明与 Legacy 一致时，按 telephony_core_service/docs/SIM_Test_Engineering_Developer_Guide.md
   第 5.8 节执行：先读本任务的 compatibility_testing，按任务类型选择纯函数差分或有状态场景，
   用真实 Legacy 入口固定旧行为，再写 Target。输入和期望值放在共享 Scenario，期望值取 Legacy 实际输出，
   禁止用 Legacy 危险路径建立 Oracle。LD-34 四类异常只做 Target 安全测试，合法代理对和已定义输入保留回归。
   禁止自写算法充当 Legacy。除返回值外，还要观测对外查询、存储、通知和失败后的状态。
6. 由 existing_tests、commands 和近期证据定位精确用例、后端和目标。按当前 CLI 帮助
   核对参数，再 list 和 run，分别记录查询与执行结果。调试时从当前源码定位真实生产断点。仅在实现
   并注册后运行 proposal_commands 或 t2_proposals 中的提议命令。先固定 Legacy 可观察结果，
   再用 Target 校验。有 Both 支持时使用共同 Scenario 和 Oracle，批准差异用对应契约。
   分别执行本阶段适用的构建、回归、架构/GN/静态检查、ASan/TSan 和产品验证。
   双端不一致时读 diagnosis.json，把失败输入加为固定用例，只改 Target。为关键断言登记错误改法，
   用 test.py mutation 确认能被抓到。未批准的差异不能登记为 PASS。遇到 DECISION_OPEN 或契约不明时，
   停下相关实现并请求裁决。
7. 逐项对照 acceptance_assertions。涉及 C++ 改动时，交付前必须对照实现执行注释一致性自检，
   记录结论及待确认问题。
   按阶段汇报 Diff、实际输入 SHA、后端、环境、精确命令、
   源码/ELF 身份、结果、原始报告及剩余缺口。分开记录 Host、Both/Oracle、检测器、
   产品构建和真机结果，未执行记 NOT_RUN，受阻记 BLOCKED 并给原因。只按实证更新
   任务 JSON（字段见 development_guide.admission_rules.after_delivery）和本轮变化报告，
   区分组件与整卡结论。兼容结论以 behavior_evidence.py admit 返回 0 为准。更新后运行 task_board.py 重新生成准入视图，再运行 test.py integrity。
   交付前运行 task_board.py --check-decisions 和 task_board.py --check-changes。后者返回 2 时，
   把诊断中列出的人工角色和事项写进交付说明，不得改规则或台账使其通过。
   产品接入、写权切换、提交和推送各自遵守 AGENTS.md 和本次授权。
8. 禁止越过架构边界、改变任务范围、改 Legacy 生产代码掩盖 Target 问题、降低 Golden
   或 Oracle 断言、遗漏异常和边界、把 Host 通过当作产品通过，或将未验证的内容标为完成。
```

## 按需查找

- **业务实现。** 领域任务卡、修改边界、源文件和验收路径。 [业务任务指南](SIM_Development_Guide.md#business-tasks)
- **架构与行为。** 批准决策、模块边界、业务流程、SIM 映射与 WU 写权。 [架构与行为依据](reference_archive/README.md#current-references)
- **测试工程。** 测试开发、支持矩阵、精确用例、环境及运行命令。 [测试工程开发指导](SIM_Test_Engineering_Developer_Guide.md) · [测试入口](../services/multisim/test/README.md) · [用例发现](../services/multisim/test/README.md#五条基本命令) · [Both 场景清单](../services/multisim/test/config/backend_capabilities.json)
- **评审与证据。** 历史结论和执行环境由各记录的 SHA 固定。 [历史资料索引](reference_archive/README.md#historical-evidence) · [测试证据](../services/multisim/test/docs/evidence)
