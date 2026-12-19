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
2. 在任务准入视图找现在可以领取的任务，看清能做哪个阶段。再从任务卡确认业务目标和验收结果。 [任务准入视图](SIM_Claimable_Tasks.md) · [业务任务清单](SIM_Development_Guide.md#business-tasks)
3. 查该任务的结构化定义，再阅读适用的工程约束。 [任务 JSON](SIM_Migration_Tasks.json) · [部件 AGENTS.md](../AGENTS.md)
4. 按任务补读有关模块和接口。要编写、运行或调试测试时，查相应操作章节。历史文档按证据链接回查即可。 [架构快速指南](SIM_Architecture_Quick_Guide.md) · [测试工程指导书](SIM_Test_Engineering_Developer_Guide.md)

<a id="claim"></a>

## 2. 查找和领取任务

1. 从总览的领域表进入任务清单。负责 `account` 时，先看“账户、绑定、资料与 IMS 偏好”。负责账户激活时，继续看“账户激活与主卡”中目标模块为 `account/activation` 的任务。 [业务迁移全景](SIM_Migration_Overview.md#domains) · [账户任务](SIM_Development_Guide.md#account-tasks) · [账户激活与主卡](SIM_Development_Guide.md#primary-tasks)
2. 在任务表读“业务功能”“已有证据”“剩余工作／验收结果”。第一列给出任务号和目标模块。以 `P1.1-T01` 为例，`P1.1` 是查询、资料更新和未知身份恢复等工作所属的业务包，`T01` 是包内第一个任务。编号后缀与执行阶段 T1～T4 分别使用。产品任务可以直接用 `P7.1` 这类编号。
3. 在[任务准入视图](SIM_Claimable_Tasks.md)查该任务的 T1、T2、T3 状态。再在 `telephony_core_service/` 下运行下面的命令，查看它的完整准入说明。输出列出能做什么、不能做什么、缺哪项前置或证据、由谁补齐，以及许可范围、Legacy 源码位置和测试命令。

   ```bash
   python3 -B services/multisim/test/scripts/task_board.py --task P1.1-T01
   ```

4. T2 补旧端测试先核对 [LD-28 的领取与追加边界](SIM_Test_Engineering_Developer_Guide.md#batch-01)。仅在该项可信生效且共享登记开放后，符合条件的追加免逐次事前许可。按[风险登记与权限](SIM_Architecture_Decision_and_AI_Authority_Guide.md#delegation)填写 legacy_test_claims。其他共享修改按下述流程办理。把许可范围展开到本轮实际会改的文件，与同时进行的任务对照。改动落在[共享文件责任](SIM_Claimable_Tasks.md#shared-files)所列路径时，开工前先找维护角色，提交说明写明影响面，并请跨 Owner 评审角色评审。表中人员写“待指定”的，目前找架构负责人。只在 Owner 内部开发时无需维护角色批准。T2 要写 Legacy 用例时，用例文件也是共享文件，按[生成视图](SIM_Claimable_Tasks.md#stages)核对适用条件。许可范围不够时停下来找架构负责人，AI 不能自行扩大。
5. 与团队确认没有人在做同一阶段，再通过团队已有的协作方式登记任务号、实际开发人员、领取阶段、拟改文件、共享文件对接人和证据位置。仓内的 `owner` 表示负责该业务的模块或团队，个人领取人按团队渠道登记。

开工前逐项核对下面的条件。

| 要判断什么 | 怎么判断 |
| --- | --- |
| 当前可以做哪一段 | 看准入视图或 `--task` 输出中 T1～T4 的状态，含义见[第 5 节](#stages)。`status` 只说明任务所处分组，空的 `stage_status` 表示尚无阶段记录。 |
| 是否能和别人并行 | `parallel_candidates` 用于找候选。双方还要各自满足本阶段的前置、契约和许可范围，并确认共享文件的维护分工。排在同一 `wave` 也要做这些检查。 |
| 是否可以修改 Target 生产代码 | T3 写“可以开始”时按许可范围实现。写“部分可以开始”时只做 `admission.t3_open_scope` 所列部分。其他状态都不改生产代码。 |
| 旧行为有没有依据 | 查本任务 `sim_ids` 对应的 `behavior_facts`。`confirmed_behavior` 是已由源码证实的内容。`open_items` 是还没证实或没有用例的内容，`blocks` 写明它挡住 T3 还是 T4。设计文档的描述不能代替源码证据。 |
| 旧行为是否要有人裁决 | 看任务卡的“裁决与权限”一节，对列出的编号运行 `task_board.py --decision <编号>`。`DECISION_REQUIRED` 先核对[可信授权和风险记录](SIM_AI_Decision_and_Risk_Record.md)，只停下未覆盖的 `blocks` 所写的分支，其余部分照常做。`recommendation` 是建议，不是结论。人工裁决只有 `formal_decisions` 和已在可信基线中批准的 `resolution` 是依据；CD-05～CD-23 是未批准的历史提案，不能引用。 [裁决与 AI 决策权限指南](SIM_Architecture_Decision_and_AI_Authority_Guide.md) |
| 当前阶段被卡住 | 记录缺少的交付、证据或环境。按本卡明确允许的范围做定向取证或测试，或从清单选另一项任务。 |

## 3. 从 JSON 读取任务定义

业务任务表用于找任务，JSON 提供机器可读的完整任务定义。提供任务编号即可，AI 应解析当前检出中的 JSON，再取 `tasks[任务编号]`。源文件路径通常以 `telephony_core_service/` 为基准，行号和历史基线用于定位，当前定义应按符号查找。

| 想知道什么 | JSON 中怎么看 |
| --- | --- |
| 任务及业务归属 | `title`、`package`、`owner`、`target_directory` |
| 状态和先后关系 | `status`、可用的 `stage_status` / `claim_notes`、`depends_on`、`successors` 和 `parallel_candidates`。部分任务有 `admission`，写明 T3 已开放或 Host 尚未实现的范围 |
| 旧行为和缺口 | 顶层 `behavior_facts[SIM 编号]` 的 `confirmed_behavior`、`legacy_current_definitions`、`open_items` 和 `decisions`，顶层 `decision_register` |
| 从哪里读代码、哪里能改 | `legacy_source`、`legacy_entry`、`target_existing_files`、`permitted_scope`，按 [Target 反查说明](SIM_Development_Guide.md#target-reverse) 定位实现，再查顶层 `shared_file_ownership` 和任务 `forbidden` |
| 验收什么、证据在哪里 | `behavior_contracts`、`acceptance_assertions`、`existing_tests`、`existing_both`、`test_status`、可用的 `test_observations` 和 `product_gate` |
| 怎么验证 | `commands` 是命令入口。存在 `proposal_commands` 或 `t2_proposals` 时，按其条件等用例实现并注册后执行。空命令或空场景清单需要核查缺口。 |
| 交给 AI 什么 | `prompts` 和 `prompt_index` 是兼容字段。提交总览中的统一提示词，由 AI 读取结构化字段和证据。 |

## 4. 启动 AI 开发

1. 用任务编号取出完整提示词。命令从总览的“统一 AI 开发提示词”读取唯一权威模板，并填好任务编号。 [统一 AI 开发提示词](SIM_Migration_Overview.md#ai-task-prompt)

   ```bash
   python3 -B services/multisim/test/scripts/task_board.py --task P1.1-T01 --prompt
   ```

2. 复制完整输出。也可以直接复制总览中的代码块，只替换首行的 `<任务编号>`。首行应为“请在当前仓库执行 SIM 多卡迁移任务 P1.1-T01。”，其余步骤保持原样。

3. 在 Codex 的仓库会话、Copilot 的仓库工作区 Agent 模式或从仓库根启动的 OpenCode 中，提交完整提示词。选择具备当前工作区文件读取能力的会话，需要执行验证时使用具备终端能力的会话。
4. 核对 AI 开始时报告的仓库根、真实 SHA 和工作区状态。再核对任务号、阶段、硬前置证据、可改文件和待验证项。涉及 C++ 改动时，确认 AI 已加载统一提示词要求的注释规则。AI 读不到当前仓库时，先修正工作区或权限，再提交同一提示词。 [函数头模板](MultiSIM_CPP_Coding_Standard.md#function-comments) · [AI 注释规则](MultiSIM_CPP_Coding_Standard.md#ai-comments)
5. 在每段结果中检查实际 Diff、执行命令、后端、原始报告和下一步。阶段或许可范围与领取记录有出入时，先对照任务定义和共享文件分工再继续。

```text
用任务编号取出完整提示词
  → 在当前仓库的 AI 编程工具中提交
  → AI 解析任务 JSON 并读取 tasks[任务编号]
  → 核对前置和证据，执行允许的阶段
```

把任务卡、Legacy 分析方法、测试命令和架构资料留在仓库里，由 AI 按任务读取。每次开发或恢复都以当前检出的文件为准。

<a id="stages"></a>

## 5. 判断 AI 应执行哪个阶段

| 阶段 | 交付什么 |
| --- | --- |
| T1 · Legacy 行为分析 | 沿真实入口核对业务契约，记录校验顺序、错误与输出、部分效果、通知和适用的异步边界。该阶段以只读取证为主。 |
| T2 · 测试和行为刻画 | 按已核实契约复用或补齐用例，固定可观察结果并保留原始数据。先能验证行为，再按本卡条件开始实现。 |
| T3 · Target 实现 | 硬前置、契约与测试护栏齐备且准入明确后，在许可范围内接入正式调用链，验证改动影响。 |
| T4 · 独立审查和验收 | 由独立审查人检查候选 Diff、契约和证据，复核适用用例与尚未覆盖的条件。 |

每个阶段的开始条件和交付条件见[准入条件](SIM_Claimable_Tasks.md#stages)。准入视图中的 T3 状态按下表理解。

| T3 状态 | 能不能改 Target 生产代码 | 怎样解锁 |
| --- | --- | --- |
| 可以开始 | 可以，限许可范围 | — |
| 部分可以开始 | 只能做 `admission.t3_open_scope` 所列部分 | 本卡 T2 补齐其余 `open_items` |
| 先完成本卡 T2 | 不能 | 本卡 T2 补齐所列用例，登记后删除对应的 `open_items` |
| 不能开始 | 不能。T1 和 Legacy 刻画仍可以做 | 所列前置和它的上游在 Host 完成，外部输入到位 |
| 组件已实现 | 不在本卡继续实现 | 剩余工作由 `claim_notes` 所列任务承接 |
| Host 部分实现 | 不能。只剩 `admission.host_remaining` 所列部分 | 余项的前置完成 |
| Host 已实现 | 不重复开发 | 前置收口后复核用例，再做独立审查和产品验证 |
| 仅限产品验证 | 不能 | 产品环境和切换授权 |

几个容易混淆的结论：可以领取不等于可以改生产代码。Host 通过不等于产品验证通过。Host 已实现不等于任务交付。架构里程碑不等于业务迁移完成。

先核对 Legacy，才能知道重构前哪些效果是调用者依赖的。先建立测试护栏，才能在改动时区分行为退化和已批准的兼容差异。已有证据可以接续，具体阶段、入口和所需证据按各卡判断。

前置未满足的任务也可以先做 Legacy 只读分析和刻画。独立 T4 用第二视角核对实现者容易遗漏的边界，也要写清审查的是组件、整卡还是产品证据。

Host 用例只覆盖所运行的入口、数据和替身环境。产品构建、真实 Provider、SA/IPC、设备及写权切换有各自门禁。组件 T4 通过后，若公开入口、跨模块交付或产品门禁仍有缺口，整卡继续按其台账状态执行。

## 6. 跟做一遍 P1.1-T01

在“账户、绑定、资料与 IMS 偏好”找到“按卡槽找账户，按账户找当前或历史位置”。以下示例在 2026-12-17 核对过。实际领取时重新运行 `task_board.py --task`。 [P1.1-T01 业务卡](SIM_Development_Guide.md#p11-t01) · [任务 JSON](SIM_Migration_Tasks.json)

1. 查状态。示例中 `status` 是 `T1_T2_READY`，`depends_on` 是空数组，复用 M9 架构基础。T1 和 T2 可以开始。T3 是“先完成本卡 T2”，缺两项：精确 Legacy 入口的未激活分支和私有输出参数（SIM-022），以及失败读和成功空图像的返回（SIM-021）。所以本轮只补测试，不改生产代码。
2. 查 Legacy。沿 `legacy_source` 查 `CoreServiceStub::OnGetSlotId`、`CoreServiceSim::GetSlotId`、`SimManager::GetSlotId`，再到 `MultiSimController` 的槽位、账户和历史查询。下列路径均相对于部件根。 [Core Stub](../services/core/src/core_service_stub.cpp) · [Core SIM](../services/core/src/core_service_sim.cpp) · [SIM Manager](../services/sim/src/sim_manager.cpp) · [Controller](../services/sim/src/multi_sim_controller.cpp)
3. 查 Target 和范围。目标目录是 `services/multisim/account`。JSON 把实现阶段的候选改动限于 `account_registry.cpp`、`binding_index.cpp`、`topology_service.cpp`、`legacy_entry.h` 和提议的 Target 测试文件 `services/multisim/test/cases/target/migration/p1_1_t01_test.cpp`。示例阶段不动 Target 生产文件。P1.1-T02 也改 `account`，先与该任务的领取人约定文件。补 Legacy 用例要改的 `primary_initialization_test.cpp` 是共享文件，按[领取步骤](#claim)第 4 步核对，例外未启用时须先取得维护角色同意。
4. 查已有用例。Legacy 有 `RealSimPrimary.SparseAccountsKeepTheirIdentityAfterProviderSlotRebind`，Target 有 `AF2Reload.SparseAccountsRebindToTheObservedApplications`。它们能提供稀疏账户换槽证据，公开查询入口和边界仍需核对。Both/Oracle 需要另查已登记的同输入 Scenario。示例中 `existing_both` 为空。 [Legacy 用例源文件](../services/multisim/test/cases/internal/primary_initialization_test.cpp) · [Target 用例源文件](../services/multisim/test/cases/target/infrastructure/sim_module_integration_test.cpp)
5. 登记本轮领取范围。复制完整统一提示词，替换成 `P1.1-T01` 后提交。核对 AI 读到示例对应的账户查询任务，并报告从已取证的 T1 缺口和允许的 Host T2 接续。 [统一 AI 开发提示词](SIM_Migration_Overview.md#ai-task-prompt)
6. 看 AI 如何取证。先核对活动槽、历史无绑定、稀疏账户标识、错误和 out 参数，按 `commands.setup`、`commands.list` 和适用的精确 `run` 查用例、复跑相应后端。并行执行者分别指定自己的 `--out` 与 `--output`。提议的 `MigrationP11T01.PreservesCharacterizedBehavior` 等实现并注册后才运行。
7. 核对阶段交付。AI 应交回实际源码依据、覆盖的分支、命令、报告和剩余缺口。真实 Provider、EXT、调用权限及 SA/IPC 按 `product_gate` 单独记录。没有执行的测试沿现有规范登记 `NOT_RUN`，条件缺失时说明 `BLOCKED` 的原因。
8. 复核后只更新实际取得的阶段和证据，字段见[第 9 节](#delivery)。在变化报告记录本轮产出和证据链接。示例本身用于走查流程，实际交付要填写本次执行的输入 SHA 和结果。 [变化报告](reference_archive/execution/SIM_Migration_Change_Report.md)

<a id="test-workflow"></a>

## 7. 进入测试阶段后去哪里查

从任务的 `existing_tests` 和精确 GTest ID 开始。Fixture 负责装配测试对象，Scenario 描述可复用业务步骤。选择入口时先看想验证的是原生产调用、Target 业务机制，还是同一输入的前后对照。

| 要做的事 | 查这里 |
| --- | --- |
| 找现有用例，区分 Legacy、Target 和 Both | [测试入口与源码位置](../services/multisim/test/README.md#代码在哪里) · [双后端关系](SIM_Test_Engineering_Developer_Guide.md#test-backends) |
| 复用 Fixture、Scenario 和已有断言，新增用例 | [用例组织](SIM_Test_Engineering_Developer_Guide.md#test-organization) · [新增用例](SIM_Test_Engineering_Developer_Guide.md#test-authoring) |
| 查找并执行精确用例，做 Both/Oracle | [运行与差分](SIM_Test_Engineering_Developer_Guide.md#test-running) · [支持矩阵](../services/multisim/test/config/backend_capabilities.json) |
| 声明与 Legacy 一致：固定旧行为、双端比较、证明测试能抓错 | [兼容测试的最短路径和两个样例](SIM_Test_Engineering_Developer_Guide.md#behavior-guardrail) |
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
| 兼容声明 | `behavior_evidence.py admit --task <任务编号>` 加双端和变体报告的结果。返回 0 才能写“兼容 Legacy” |
| Both/Oracle 和 ASan/TSan | 适用时分别登记同一输入、两端结果、Oracle 差异及检测器覆盖范围 |
| 产品验证 | 分别记录产品构建、原生接口/平台、真机或 HIL 及切换验收状态，按 `product_gate` 补齐 |
| 台账和审查 | 按下表更新 JSON，变化报告记录本轮增量，附独立审查人、候选 SHA、结论范围及遗留项 |

各阶段完成后更新任务 JSON 的这些字段：

| 阶段 | 更新什么 |
| --- | --- |
| T1 | 相关 `behavior_facts` 的 `confirmed_behavior`、`legacy_current_definitions` 和 `open_items`。没有源码依据的内容写进 `open_items`，不写成已证实 |
| T2 | `existing_tests`、`test_status` 和 `stage_status.T2`。删除已补齐的 `open_items`。按[兼容证据登记](SIM_Test_Engineering_Developer_Guide.md#behavior-guardrail)更新 `compatibility_evidence` 和 `compatibility_testing` |
| T3 | `stage_status.T3`、`test_status` 和 `claim_notes` 的已实现与剩余范围 |
| T4 | `stage_status.T4` 和审查记录链接。`status` 由审查结论决定，前置、许可范围和裁决结论由架构负责人修改 |

然后在 `telephony_core_service/` 下运行 `python3 -B services/multisim/test/scripts/task_board.py` 重新生成准入视图，再运行 `python3 -B services/multisim/test/scripts/test.py integrity`。台账自相矛盾时检查会失败，并指出任务或事实编号。`SIM_Claimable_Tasks.md` 不手工修改。

开发人员逐项对照 `acceptance_assertions`，检查结论是否有对应报告。Host 环境、Legacy/Target 后端、Both/Oracle 差分、ASan/TSan 检测、产品构建与真机各有独立证据。未执行记 `NOT_RUN`，缺少条件记 `BLOCKED` 并写明原因，其他状态沿该工具或任务规范。每个 `PASS` 都应对应实际执行和已核对的结果。

阶段交付与整卡交付分别验收。把任务号、阶段、Diff、可复核证据、尚未验证项和适用的独立审查记录交给团队。整卡完成须有该卡全部适用验收条件的证据。提交或推送遵守本次授权。 [部件开发约束](../AGENTS.md) · [变化报告](reference_archive/execution/SIM_Migration_Change_Report.md)

## 10. 日常操作速查

1. 阅读开发总览。
2. 在任务准入视图选任务。
3. 运行 `task_board.py --task <任务编号>`，确认能做的阶段和许可范围。
4. 与团队确认领取人和文件范围，涉及共享文件时找维护角色。
5. 运行 `task_board.py --task <任务编号> --prompt`，取出提示词。
6. 启动 AI 开发，核对读取的仓库和阶段。
7. 检查代码、测试和证据。
8. 更新任务 JSON，重新生成准入视图，运行 `task_board.py --check-decisions` 和 `--check-changes`。
9. 完成适用的独立审查。
