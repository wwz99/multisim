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

[执行状态](SIM_Refactor_Execution_State.md#current-status)区分基础架构、激活演进、业务、团队和产品。[动态任务统计](SIM_Claimable_Tasks.md#statistics)区分阶段、证据和整卡结果。业务任务数、行为事实数与用例数不可相除推断迁移完成率。历史报告的 PASS 仅对当时的输入和环境有效。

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

从[领取步骤](SIM_Developer_Task_Onboarding_Guide.md#claim)选定一张卡。只提交下方统一提示词，逐步查询约束、前置、源码、事实和用例。

<a id="current-work"></a>

## 当前开发重点与并行分工

- 以[可领取任务](SIM_Claimable_Tasks.md#group-ready)和本卡的 T3 结论分工。排期、已实现样板与当前准入分开。共享文件先查[责任表](SIM_Claimable_Tasks.md#shared-files)。
- 卡态的直接业务下游按 LD-27 复用已签收组件，保留其他硬前置和自身 T2。P2.4-T01 只按开放切片进入实现。账户查询、写后副作用及缺失身份按各自行为分支取证。
- 只有可信授权范围内的选择可以自主执行。[风险记录](SIM_AI_Decision_and_Risk_Record.md)用于追溯。[历史核对](reference_archive/execution/SIM_Migration_Batch_2E_2G_Status_Audit.md)不授予权限。

<a id="ai-task-prompt"></a>

## 统一 AI 开发提示词

统一提示词仅在此维护。开发人员在仓库根启动一个 AI 会话，输入下面的文字。不知道做哪张卡时保留“下一张可领取的任务”。

```text
领取并完成 MultiSIM 任务 <任务编号，或下一张可领取的任务>。
按仓库规则先设计、再开发验证，更新任务状态，经独立 AI 会话审核通过后直接推送 main。
发现架构围栏不合理时立即提醒并提出建议，确认前不得更改或绕过，继续不受影响的工作。
最后说明提交号、已完成范围、解锁的任务、可并行承接的任务和未完成项。
```

AI 会话用 `task_board.py --task <任务编号> --prompt` 取得同一段文字和下面的执行步骤。任务 JSON 的 `prompts` 和 `prompt_index` 保留兼容索引，阶段由任务板推导。

```text
1. 从仓库根读根和部件 AGENTS。设 S=telephony_core_service/services/multisim/test/scripts。没有指定任务时运行 python3 -B "$S/deliver.py" next，从可并行领取的一批中选一张。
2. 领取。python3 -B "$S/deliver.py" claim <任务编号> --stage <阶段>，阶段取 python3 -B "$S/task_board.py" --task <任务编号> --next 的建议。领取成功后才开始改动。中断后先运行 deliver.py status <任务编号>。
3. 取材料。同一任务的 --brief 看边界，--focus deps、contract、source、facts、tests 按需展开，--json 输出完整材料，--decision 查裁决。不要整读台账、全量用例索引、历史报告或日志。
4. 按阶段工作。T1 沿真实 Legacy 调用链核实返回、输出、写入顺序、部分失败、通知、换卡、晚回与关闭。T2 先固化行为和反例，前置未满足只做允许的旧端刻画。T3 仅实现开放范围。先查 execution_audit，确认范围内哪些方法须经真实入口执行。
5. 改生产代码前写设计。task_board.py --task <任务编号> --design 生成，存为 telephony_core_service/docs/deliveries/<任务编号>/design.json，填好后用 --check-design 检查，通过后自行继续，不等确认。实现偏离设计时先更新设计。
6. 编码遵守适用架构、测试和编码规则，C++ 含函数头和 AI 注释要求。复用既有机制，保持已定义行为。登记的 L1、全部 L2 和有误判风险的内部取舍用 --risk-template 留痕，普通实现选择不用。编译失败、补测试和审核退回都自行处理。禁止自批、扩权、复制未定义行为或降低断言。
7. 规则本身不合理时，立即按 SIM_Architecture_Decision_and_AI_Authority_Guide.md#fence-objection 的格式提醒并登记。有合规做法就继续交付，没有就只暂停受影响的部分。
8. 验证。运行适用的精确用例、Both/Oracle、变体、架构和 Sanitizer 检查。改动代码、测试、构建或测试脚本后，受影响后端的 test.py all --backend target 或 legacy 须以退出码 0 为准，用例全过不等于通过。只有 behavior_evidence.py admit 对实际报告返回 0 才声明兼容。
9. 提交。说明带 [<任务编号>][阶段]。更新台账中本任务的事实、测试和剩余项，运行 update_case_sources.py、test_flow_catalog.py、task_board.py 更新视图。deliver.py note <任务编号> --stages <阶段> 生成交接记录，写清完成项、接入状态、剩余事项和下一动作。T2 刻画和 T3 实现分开提交，声明 T3 完成时在台账登记 stage_status.T3 和 admission.stage_evidence 的 t2_commit、t3_commit。T4 和整卡 status 不手工填写。
10. 交付。deliver.py check <任务编号> 先做快速检查，再运行 deliver.py submit <任务编号>。它合并最新 main、跑检查、启动独立审核、写回执、快进推送并核对远端。给命令 10 分钟的超时，退出码 75 或命令超时表示仍在后台运行，重复同一命令。审核退回时修复、提交后再次运行。不得手工推送或自己写审核结论。
11. 汇报提交号、已完成范围、解锁的任务、可并行承接的任务和未完成项。Host、接入、产品验收分开写。
```

## 按需查找

- **业务实现。** 领域任务卡、修改边界、源文件和验收路径。 [业务任务指南](SIM_Development_Guide.md#business-tasks)
- **架构与行为。** 批准决策、模块边界、业务流程、SIM 映射与 WU 写权。 [架构与行为依据](reference_archive/README.md#current-references)
- **测试工程。** 测试开发、支持矩阵、精确用例、环境及运行命令。 [测试工程开发指导](SIM_Test_Engineering_Developer_Guide.md) · [测试入口](../services/multisim/test/README.md) · [用例发现](../services/multisim/test/README.md#五条基本命令) · [Both 场景清单](../services/multisim/test/config/backend_capabilities.json)
- **评审与证据。** 历史结论和执行环境由各记录的 SHA 固定。 [历史资料索引](reference_archive/README.md#historical-evidence) · [测试证据](../services/multisim/test/docs/evidence)
