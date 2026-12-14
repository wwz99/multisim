# SIM 开发人员任务领取与 AI 开发指导书

适用于首次参与 SIM 多卡重构的业务开发人员和测试开发人员。使用 Codex、GitHub Copilot 或 OpenCode 时，从仓库中现成的任务定义开始。

## 1. 第一次进入项目

项目目标是在保持现有 SIM 对外行为的前提下，让 Target 逐步承接 Legacy 的业务。Legacy 是 `services/sim/` 下的现有生产实现，Target 是 `services/multisim/` 下的目标实现。对外行为包括 API、错误码、输出参数、持久化和通知。批准的兼容差异按任务引用的裁决验收。

| Target 模块 | 负责什么 |
| --- | --- |
| `account` | 账户身份、槽与账户的绑定、账户资料和激活 |
| `role_assignment` | 主卡及默认 Data、Voice、SMS 角色 |
| `card` | 卡应用与会话、卡状态、安全、卡文件和 eSIM 卡侧操作 |
| `device` | Radio 命令、物理资源资格和设备执行结束 |
| `infrastructure` | 旧接口兼容、请求关联、对象装配和生命周期 |

在 IDE 或终端打开团队指定的仓库检出。查看 `git rev-parse --show-toplevel`、`git rev-parse HEAD` 和 `git status --short --branch`，确认仓库根、完整 SHA、分支和已有改动。接下来按顺序查阅项目文档。

1. 用总览了解迁移目标、业务领域和排期。 [迁移总览](SIM_Migration_Overview.md)
2. 按业务找已拆好的任务，确认本次交付范围。任务卡已经给出业务目标和验收结果。 [业务任务清单](SIM_Development_Guide.md#business-tasks)
3. 查该任务的结构化定义，再阅读适用的工程约束。 [任务 JSON](SIM_Migration_Tasks.json) · [部件 AGENTS.md](../AGENTS.md)
4. 按任务补读有关模块和接口。要编写、运行或调试测试时，查相应操作章节。历史文档按证据链接回查即可。 [架构快速指南](SIM_Architecture_Quick_Guide.md) · [测试工程指导书](SIM_Test_Engineering_Developer_Guide.md)

<a id="claim"></a>

## 2. 查找和领取任务

1. 从总览的领域表进入任务清单。负责 `account` 时，先看“账户、绑定、资料与 IMS 偏好”。负责账户激活时，继续看“账户激活与主卡”中目标模块为 `account/activation` 的任务。 [业务迁移全景](SIM_Migration_Overview.md#domains) · [账户任务](SIM_Development_Guide.md#account-tasks) · [账户激活与主卡](SIM_Development_Guide.md#primary-tasks)
2. 在任务表读“业务功能”“已有证据／当前可做”“剩余工作／验收结果”。第一列给出任务号和目标模块。以 `P1.1-T01` 为例，`P1.1` 是查询、资料更新和未知身份恢复等工作所属的业务包，`T01` 是包内第一个任务。编号后缀与执行阶段 T1～T4 分别使用。产品任务可以直接用 `P7.1` 这类编号。
3. 先在[可领取任务视图](SIM_Claimable_Tasks.md)确认任务分组和阻塞前置；“Host 已实现”分组不重复开发。再用同一个编号打开 JSON 的 `tasks[任务编号]`。先查 `status`、`stage_status` 和可用的 `claim_notes`（含“已实现／剩余”），再沿 `depends_on` 打开前置任务，核对本阶段所需的契约、交付和证据。前置卡已有 Host 样板时，要确认样板是否覆盖本任务所需条件。
4. 展开 `permitted_scope` 到本轮实际会改的文件，与同时进行的任务对照，并查 JSON 顶层的 `shared_file_ownership`，按 `paths` 找对应条目，读 `maintainer_role`、`reviewer_role`、`approval` 和 `rule` 确认评审责任（`integration_task` 只是历史集中接线任务，不是维护人；人员指定状态见 `shared_file_governance`）。只在 Owner 内部开发时无需维护角色批准。改到共享路径时，按[业务入口开发模板](SIM_Development_Guide.md#business-entry)判断是否确有必要，并在提交说明写明影响面。
5. 与团队确认没有人在做同一阶段，再通过团队已有的协作方式登记任务号、实际开发人员、领取阶段、拟改文件、共享文件对接人和证据位置。仓内的 `owner` 表示负责该业务的模块或团队，个人领取人按团队渠道登记。

开工前逐项核对下面的条件。

| 要判断什么 | 怎么判断 |
| --- | --- |
| 当前可以做哪一段 | `status` 的含义见 JSON 的 `development_guide.status_definitions`。结合任务记录判断可做的 T1/T2、已有证据和缺口。空的 `stage_status` 表示尚无阶段记录。 |
| 是否能和别人并行 | `parallel_candidates` 用于找候选。双方还要各自满足本阶段的前置、契约和许可范围，并确认共享文件的维护分工。排在同一 `wave` 也要做这些检查。 |
| 是否可开始正式实现 | 先核实 `depends_on` 所需交付、Legacy 契约、必要测试护栏、`stage_status` 与适用门禁。只有本卡的 T3 准入和范围均明确后，才安排生产代码变更。 |
| 当前阶段被卡住 | 记录缺少的交付、证据或环境。按本卡明确允许的范围做定向取证或测试，或从清单选另一项任务。 |

## 3. 从 JSON 读取任务定义

业务任务表用于找任务，JSON 提供机器可读的完整任务定义。提供任务编号即可，AI 应解析当前检出中的 JSON，再取 `tasks[任务编号]`。源文件路径通常以 `telephony_core_service/` 为基准，行号和历史基线用于定位，当前定义应按符号查找。

| 想知道什么 | JSON 中怎么看 |
| --- | --- |
| 任务及业务归属 | `title`、`package`、`owner`、`target_directory` |
| 状态和先后关系 | `status`、可用的 `stage_status` / `claim_notes`、`depends_on`、`successors` 和 `parallel_candidates` |
| 从哪里读代码、哪里能改 | `legacy_source`、`legacy_entry`、`target_existing_files`、`permitted_scope`，配合顶层 `shared_file_ownership` 和任务 `forbidden` |
| 验收什么、证据在哪里 | `behavior_contracts`、`acceptance_assertions`、`existing_tests`、`existing_both`、`test_status`、可用的 `test_observations` 和 `product_gate` |
| 怎么验证 | `commands` 是命令入口。存在 `proposal_commands` 或 `t2_proposals` 时，按其条件等用例实现并注册后执行。空命令或空场景清单需要核查缺口。 |
| 交给 AI 什么 | `prompts` 和 `prompt_index` 是兼容字段。提交总览中的统一提示词，由 AI 读取结构化字段和证据。 |

## 4. 启动 AI 开发

1. 打开总览的“统一 AI 开发提示词”，复制该节代码块的完整内容。这里是唯一权威模板。 [统一 AI 开发提示词](SIM_Migration_Overview.md#ai-task-prompt)
2. 只把首行的 `<任务编号>` 换成领取的编号。例如，替换后的首行如下，实际提交时保留代码块内的其余步骤。

   ```text
   请在当前仓库执行 SIM 多卡迁移任务 P1.1-T01。
   ```

3. 在 Codex 的仓库会话、Copilot 的仓库工作区 Agent 模式或从仓库根启动的 OpenCode 中，提交完整提示词。选择具备当前工作区文件读取能力的会话，需要执行验证时使用具备终端能力的会话。
4. 核对 AI 开始时报告的仓库根、真实 SHA 和工作区状态。再核对任务号、阶段、硬前置证据、可改文件和待验证项。涉及 C++ 改动时，确认 AI 已加载统一提示词要求的注释规则。AI 读不到当前仓库时，先修正工作区或权限，再提交同一提示词。 [函数头模板](MultiSIM_CPP_Coding_Standard.md#function-comments) · [AI 注释规则](MultiSIM_CPP_Coding_Standard.md#ai-comments)
5. 在每段结果中检查实际 Diff、执行命令、后端、原始报告和下一步。阶段或许可范围与领取记录有出入时，先对照任务定义和共享文件分工再继续。

```text
复制总览中的完整统一 AI 提示词
  → 替换任务编号
  → 在当前仓库的 AI 编程工具中提交
  → AI 解析任务 JSON 并读取 tasks[任务编号]
  → 核对前置和证据，执行允许的阶段
```

把任务卡、Legacy 分析方法、测试命令和架构资料留在仓库里，由 AI 按任务读取。每次开发或恢复都以当前检出的文件为准。

## 5. 判断 AI 应执行哪个阶段

| 阶段 | 交付什么 |
| --- | --- |
| T1 · Legacy 行为分析 | 沿真实入口核对业务契约，记录校验顺序、错误与输出、部分效果、通知和适用的异步边界。该阶段以只读取证为主。 |
| T2 · 测试和行为刻画 | 按已核实契约复用或补齐用例，固定可观察结果并保留原始数据。先能验证行为，再按本卡条件开始实现。 |
| T3 · Target 实现 | 硬前置、契约与测试护栏齐备且准入明确后，在许可范围内接入正式调用链，验证改动影响。 |
| T4 · 独立审查和验收 | 由独立审查人检查候选 Diff、契约和证据，复核适用用例与尚未覆盖的条件。 |

先核对 Legacy，才能知道重构前哪些效果是调用者依赖的。先建立测试护栏，才能在改动时区分行为退化和已批准的兼容差异。已有证据可以接续，具体阶段、入口和所需证据按各卡判断。

有些卡允许先做不依赖后续接口的 Legacy 只读分析或确定性测试，正式 T3 仍受硬前置和契约门禁约束。独立 T4 用第二视角核对实现者容易遗漏的边界，也要写清审查的是组件、整卡还是产品证据。

Host 用例只覆盖所运行的入口、数据和替身环境。产品构建、真实 Provider、SA/IPC、设备及写权切换有各自门禁。组件 T4 通过后，若公开入口、跨模块交付或产品门禁仍有缺口，整卡继续按其台账状态执行。

## 6. 跟做一遍 P1.1-T01

在“账户、绑定、资料与 IMS 偏好”找到“按卡槽找账户，按账户找当前或历史位置”。以下是编写本指南时（2026-12-04）核对的示例快照。实际领取时重新读取该任务的 JSON 和证据。 [P1.1-T01 业务卡](SIM_Development_Guide.md#p11-t01) · [任务 JSON](SIM_Migration_Tasks.json)

1. 查状态。示例中 `status` 是 `T1_T2_READY`，`depends_on` 是空数组，复用 M9 架构基础。T1 已有源码基线且有缺口，T2 可补确定性的 Host 分支。T3 等 T2 和契约证据，T4 为 `NOT_RUN`。
2. 查 Legacy。沿 `legacy_source` 查 `CoreServiceStub::OnGetSlotId`、`CoreServiceSim::GetSlotId`、`SimManager::GetSlotId`，再到 `MultiSimController` 的槽位、账户和历史查询。下列路径均相对于部件根。 [Core Stub](../services/core/src/core_service_stub.cpp) · [Core SIM](../services/core/src/core_service_sim.cpp) · [SIM Manager](../services/sim/src/sim_manager.cpp) · [Controller](../services/sim/src/multi_sim_controller.cpp)
3. 查 Target 和范围。目标目录是 `services/multisim/account`。JSON 把实现阶段的候选改动限于 `account_registry.cpp`、`binding_index.cpp`、`topology_service.cpp`、`legacy_entry.h` 和提议的 Target 测试文件 `services/multisim/test/cases/target/migration/p1_1_t01_test.cpp`。示例阶段不动 Target 生产文件。与 Account 维护人确认 P1.1-T02 的共享接口或文件，装配、测试源表、共同场景找对应集成人。
4. 查已有用例。Legacy 有 `RealSimPrimary.SparseAccountsKeepTheirIdentityAfterProviderSlotRebind`，Target 有 `AF2Reload.SparseAccountsRebindToTheObservedApplications`。它们能提供稀疏账户换槽证据，公开查询入口和边界仍需核对。Both/Oracle 需要另查已登记的同输入 Scenario。示例中 `existing_both` 为空。 [Legacy 用例源文件](../services/multisim/test/cases/internal/primary_initialization_test.cpp) · [Target 用例源文件](../services/multisim/test/cases/target/infrastructure/sim_module_integration_test.cpp)
5. 登记本轮领取范围。复制完整统一提示词，替换成 `P1.1-T01` 后提交。核对 AI 读到示例对应的账户查询任务，并报告从已取证的 T1 缺口和允许的 Host T2 接续。 [统一 AI 开发提示词](SIM_Migration_Overview.md#ai-task-prompt)
6. 看 AI 如何取证。先核对活动槽、历史无绑定、稀疏账户标识、错误和 out 参数，按 `commands.setup`、`commands.list` 和适用的精确 `run` 查用例、复跑相应后端。并行执行者分别指定自己的 `--out` 与 `--output`。提议的 `MigrationP11T01.PreservesCharacterizedBehavior` 等实现并注册后才运行。
7. 核对阶段交付。AI 应交回实际源码依据、覆盖的分支、命令、报告和剩余缺口。真实 Provider、EXT、调用权限及 SA/IPC 按 `product_gate` 单独记录。没有执行的测试沿现有规范登记 `NOT_RUN`，条件缺失时说明 `BLOCKED` 的原因。
8. 复核后只更新实际取得的阶段和证据。在任务 JSON 登记已覆盖和未覆盖项，在变化报告记录本轮产出和证据链接。示例本身用于走查流程，实际交付要填写本次执行的输入 SHA 和结果。 [变化报告](reference_archive/execution/SIM_Migration_Change_Report.md)

<a id="test-workflow"></a>

## 7. 进入测试阶段后去哪里查

从任务的 `existing_tests` 和精确 GTest ID 开始。Fixture 负责装配测试对象，Scenario 描述可复用业务步骤。选择入口时先看想验证的是原生产调用、Target 业务机制，还是同一输入的前后对照。

| 要做的事 | 查这里 |
| --- | --- |
| 找现有用例，区分 Legacy、Target 和 Both | [测试入口与源码位置](../services/multisim/test/README.md#代码在哪里) · [双后端关系](SIM_Test_Engineering_Developer_Guide.md#test-backends) |
| 复用 Fixture、Scenario 和已有断言，新增用例 | [用例组织](SIM_Test_Engineering_Developer_Guide.md#test-organization) · [新增用例](SIM_Test_Engineering_Developer_Guide.md#test-authoring) |
| 查找并执行精确用例，做 Both/Oracle | [运行与差分](SIM_Test_Engineering_Developer_Guide.md#test-running) · [支持矩阵](../services/multisim/test/config/backend_capabilities.json) |
| 从用例找到真实生产调用栈并设置断点 | [Target 流程索引](../services/multisim/test/docs/Test_Flow_Traceability.md) · [Legacy / Target 调试](SIM_Test_Engineering_Developer_Guide.md#test-debugging) |
| 收集执行报告、XML、构建日志和 ELF 身份 | [测试结果与证据](SIM_Test_Engineering_Developer_Guide.md#test-evidence) |

## 8. AI 会话中断后如何恢复

额度耗尽、IDE 或终端关闭后，优先恢复原会话。原会话打不开，或需要换模型或工具时，在同一个仓库检出启动新会话。提交同一完整统一提示词，并附加恢复指令。

```text
恢复 P1.1-T01。请先核对当前完整 Git SHA、工作区 Diff、任务 JSON 和已有证据，
列出已闭合阶段、当前许可阶段和待验证项，再从最早未闭合且允许的阶段继续。
保留其他人的未提交修改，复用已有且可追溯的证据。
```

恢复时也要核对未跟踪文件和已暂存差异。Git、任务台账和原始报告提供跨模型可用的工程上下文。只有旧证据缺失、覆盖不足或变更影响了其前提时，才针对对应范围复核。发现文件与其他人员工作重叠时，先确认归属和合并方式。

<a id="delivery"></a>

## 9. 交付前开发人员要复核什么

| 交付项 | 复核依据 |
| --- | --- |
| Legacy 行为 | 当前源码符号、真实调用链、关键输入输出和批准兼容裁决 |
| Target 实现 | 适用阶段的实际 Diff、正式入口、Owner 与改动范围 |
| C++ 注释 | 对照 Diff 复核函数头与实际行为，并查 AI 的注释自检结论和待确认问题。 [统一注释规范](MultiSIM_CPP_Coding_Standard.md#functions) |
| 测试和架构检查 | 精确用例、执行 SHA、后端、环境、命令、源码/ELF 身份、原始报告和适用架构/GN 检查 |
| Both/Oracle 和 ASan/TSan | 适用时分别登记同一输入、两端结果、Oracle 差异及检测器覆盖范围 |
| 产品验证 | 分别记录产品构建、原生接口/平台、真机或 HIL 及切换验收状态，按 `product_gate` 补齐 |
| 台账和审查 | JSON 登记实际阶段与证据，变化报告记录本轮增量，附独立审查人、候选 SHA、结论范围及遗留项 |

开发人员逐项对照 `acceptance_assertions`，检查结论是否有对应报告。Host 环境、Legacy/Target 后端、Both/Oracle 差分、ASan/TSan 检测、产品构建与真机各有独立证据。未执行记 `NOT_RUN`，缺少条件记 `BLOCKED` 并写明原因，其他状态沿该工具或任务规范。每个 `PASS` 都应对应实际执行和已核对的结果。

阶段交付与整卡交付分别验收。把任务号、阶段、Diff、可复核证据、尚未验证项和适用的独立审查记录交给团队。整卡完成须有该卡全部适用验收条件的证据。提交或推送遵守本次授权。 [部件开发约束](../AGENTS.md) · [变化报告](reference_archive/execution/SIM_Migration_Change_Report.md)

## 10. 日常操作速查

1. 阅读开发总览。
2. 查找业务任务。
3. 确认硬前置和当前可开展阶段。
4. 与团队确认领取人、文件范围和共享文件协调人。
5. 复制统一 AI 提示词。
6. 替换任务编号。
7. 启动 AI 开发，核对读取的仓库和阶段。
8. 检查代码、测试和证据。
9. 更新实际任务状态和证据。
10. 完成适用的独立审查。
