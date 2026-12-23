# 领取一张 SIM 任务并用 AI 交付

<a id="claim"></a>

## 1. 领取与启动

从[可领取任务](SIM_Claimable_Tasks.md#group-ready)选择任务，核对领取人、业务目标、并行修改和共享维护角色。脚本显示准入，不能代替人员认领。以下命令在仓库根执行，替换任务号即可。

```bash
S=telephony_core_service/services/multisim/test/scripts
ID=P2.4-T01
git status -sb
git rev-parse HEAD
python3 -B "$S/task_board.py" --task "$ID" --brief
python3 -B "$S/task_board.py" --task "$ID" --prompt
```

让能读取仓库、执行命令的 AI 使用最后一条的输出。首次回复应说明实际 SHA、能做的阶段、未开放分支、允许文件与验证缺口。缺 `origin/main` 时先 fetch 再核验授权。任务内路径相对于 `telephony_core_service/`，任务登记的测试命令从仓库根执行。

## 2. 150K 窗口怎样用

先读根与部件 AGENTS、统一提示词和简卡。按下表只取当前阶段所需信息。代码审查、改动或测试必须补读适用规范，只有明确需要追溯时才读历史材料。文档中的链接用于定位，没有要求递归加载所有链接。

| 当前问题 | 读取方法 |
| --- | --- |
| 还缺什么，是否能开始 | 在 `--task "$ID"` 后加 `--focus deps` 查看依赖、已有进展和开放缺口 |
| 谁能写，不能改什么 | `--focus contract` 查看验收断言、行为契约、禁止事项和共享文件的自审角度。跨 Owner 或职责不清时查[架构快速指南](SIM_Architecture_Quick_Guide.md) |
| 原有行为和当前实现在哪里 | `--focus source` 取符号和行号，再沿当前调用链核对。用 `--focus facts` 取本卡行为证据摘要。多于八项时先显示索引，加 `--fact SIM-014` 等本卡编号展开 |
| 运行什么测试 | `--focus tests` 取已登记命令、交付必跑的全量回归和受审计方法。提议用例在实现、注册和发现前不能运行或计入通过 |
| 能否自主决策 | `--decision LD-34` 等按题核实。按[权限规则](SIM_Architecture_Decision_and_AI_Authority_Guide.md#delegation)用 `--task "$ID" --risk-template LD-34` 生成风险记录模板。按 `--focus contract` 的 `report_checks` 逐项留证 |
| 怎么查某项规范 | `python3 -B "$S/task_board.py" --section 'MultiSIM_CPP_Coding_Standard.md#functions'`。每次读取一个显式锚点到下一锚点，函数头还须查 `#function-comments` |

只需一张完整任务卡时去掉 `--brief`。不要把任务 JSON、全部流程索引、所有历史报告、全量构建日志同时放入会话。遇到长日志先读首个失败、输入和相关堆栈，保留原文件。若窗口已不足以容纳下一步源码、测试和审查，在阶段边界按下文恢复。

<a id="stages"></a>

## 3. 按实际阶段执行

| 阶段 | 工作和台账更新 |
| --- | --- |
| T1 分析 | 读真实 Legacy 入口，按参数、返回、输出、持久化、通知、换卡、并发与释放记录已知和未知，更新 `confirmed_behavior`、`legacy_current_definitions`、`open_items` |
| T2 刻画 | 前置不足仅做允许的 Legacy 刻画。固定结果和反例，登记 `existing_tests`、`compatibility_evidence`、`compatibility_testing`、`test_status` 与 T2。只移除有证据关闭的缺口 |
| T3 实现 | 仅在“可以开始”或“部分可以开始”范围改 Target 生产代码。按实际结果更新 T3、测试和 `claim_notes`。已有 Host 实现先复查剩余责任 |
| T4 自审 | AI 对已提交的 T3 版本重新找反例并[自审](SIM_Architecture_Decision_and_AI_Authority_Guide.md#ai-review)，记录候选 SHA、命令、结果、覆盖范围和遗留项，更新 T4 和报告链接。区分组件、整卡、产品。产品门禁任务只准备授权证据 |

**两个容易误判的场景**　P2.4-T01 的 CPHS 切片不授权整套解码提前进入 T3。LD-34 的安全取舍也不免除号码编码 T2。P4.3 可以按 LD-27 复用已签收的卡态组件，还要完成自己的 T2。具体状态每次重查。

<a id="test-workflow"></a>

## 4. 只查当前用例

```bash
CASE=AF2Primary.LiveDualSimSetPrimaryThroughLegacyEntry
python3 -B "$S/test_flow_catalog.py" --case "$CASE"
python3 -B "$S/test.py" list --backend target --filter "$CASE"
python3 -B "$S/test.py" run --backend target --filter "$CASE"
```

上面是查询示例，换成本卡真实用例。第一条从 Target 源码读入口和断点，第二条发现用例，第三条执行。环境、后端、双端差分、变体和调试按[测试工程入口](SIM_Test_Engineering_Developer_Guide.md)分段查。仅 LD-28 限定的 T2 追加可免逐次事前许可，须登记领取来源，事后自审。

<a id="delivery"></a>

## 5. 恢复和交付

恢复时重新核对 HEAD、工作区和简卡。保留任务号、阶段、已确认的行为及出处、未完成项、已改文件、风险记录号、被测 SHA、失败输入、命令和报告路径。基线或实现变化时重新验证受影响项，旧 PASS 只属于原候选。

- 对照实际 Diff 复核 Owner、许可范围、共享文件、注释与可见副作用。按[分级规则](SIM_Architecture_Decision_and_AI_Authority_Guide.md#delegation)追加风险记录，自审时核查漏记。
- 更新任务台账与变化记录。运行 `task_board.py` 重生成两份视图，再运行 `task_board.py --check-decisions`、`task_board.py --check-changes` 和 `test.py integrity`。变更检查返回 2 时，带 `review` 的事项[自审](SIM_Architecture_Decision_and_AI_Authority_Guide.md#ai-review)后重跑，其余按默认动作恢复原样并登记提案。不等待特定人员，也不能按通过处理。
- 改动生产代码、测试、构建或测试脚本后，对受影响后端运行 `test.py all --backend target` 或 `test.py all --backend legacy`，共用代码两端都跑。以退出码 0 为准。执行审计只在不带 Sanitizer 的全量回归里运行，它要求指定生产方法被真实执行，因此用例全部通过时命令仍可能失败。`--focus tests` 的 `execution_audit` 列出本卡范围内的受审计 Target 方法，设计用例前先查。审计失败时先看报告目录中对应的 `execution.json`，不得为通过而改审计清单。
- 提交精确用例、被测 SHA、后端、构建与 ELF 身份、原始报告、架构/GN 和适用的 Sanitizer 结果。兼容声明须用 [admit 与双端、变体报告](SIM_Test_Engineering_Developer_Guide.md#behavior-guardrail)验证，返回 0 才成立。未跑和阻塞分别说明。提交、推送和生产切换依实际授权。
