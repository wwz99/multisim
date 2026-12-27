# 领取一张 SIM 任务并用 AI 交付

<a id="claim"></a>

## 1. 领取与启动

在仓库根启动 AI 会话，输入[统一提示词](SIM_Migration_Overview.md#ai-task-prompt)中的第一段即可。会话自行完成下面的步骤，需要手工查看时用同样的命令。

```bash
S=telephony_core_service/services/multisim/test/scripts
ID=P2.4-T01
python3 -B "$S/deliver.py" next                     # 可领取的任务、有效领取、可并行的一批
python3 -B "$S/deliver.py" claim "$ID" --stage T3   # 按 --next 建议的阶段领取
python3 -B "$S/task_board.py" --task "$ID" --brief
python3 -B "$S/task_board.py" --task "$ID" --prompt
```

- 领取保存在远端的 `refs/multisim/claims/<任务编号>`，记录任务、阶段、持有人、唯一标识、基线、预计文件和到期时间。远端更新成功才算领到，两人同时领取只有一方成功。默认 24 小时，`renew` 续期或进入下一阶段，单次最长 72 小时。`release` 释放。到期或被重新领取后，旧会话不能再交付。同一个人的两个会话也只有一个能持有，换检出继续时用 `claim --replace` 接替自己的领取。工程建设（`ENG-` 开头）领取时用 `--files` 列出预计文件，实际改动超出时先用 `renew --files` 补登记。
- 可以先领 T1 或 T2，不需要等整卡条件齐全。进入 T3 时才检查硬前置和缺口。已完成的卡需要再改代码时领取 T4，在台账 `admission.host_remaining` 写明要做的事，再交付 T3 和 T4。预计文件重叠的任务不能同时领取。源文件列表、台账和生成视图是共享登记，可以并行修改，交付时自动合并和重新生成。
- `next` 只看交付记录、台账和领取状态，加 `--json` 输出同样的内容。`status "$ID"` 说明中断后停在哪里、下一步运行什么。

任务内路径相对于 `telephony_core_service/`，任务登记的测试命令从仓库根执行。

## 2. 150K 窗口怎样用

先读根与部件 AGENTS、统一提示词和简卡。按下表只取当前阶段所需信息。代码审查、改动或测试必须补读适用规范，只有明确需要追溯时才读历史材料。文档中的链接用于定位，没有要求递归加载所有链接。

| 当前问题 | 读取方法 |
| --- | --- |
| 还缺什么，是否能开始 | 在 `--task "$ID"` 后加 `--focus deps` 查看依赖、已有进展和开放缺口 |
| 谁能写，不能改什么 | `--focus contract` 查看验收断言、行为契约、禁止事项和共享文件的审核角度。跨 Owner 或职责不清时查[架构快速指南](SIM_Architecture_Quick_Guide.md) |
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
| T4 独立审核 | 由 `deliver.py submit` 启动的[独立会话](SIM_Architecture_Decision_and_AI_Authority_Guide.md#ai-review)完成。编写会话只声明本次范围，不填写 T4 或整卡完成状态。区分组件、整卡、产品。产品门禁任务只准备授权证据 |

**两个容易误判的场景**　P2.4-T01 的 CPHS 切片不授权整套解码提前进入 T3。LD-34 的安全取舍也不免除号码编码 T2。P4.3 可以按 LD-27 复用已签收的卡态组件，还要完成自己的 T2。具体状态每次重查。

<a id="test-workflow"></a>

## 4. 只查当前用例

```bash
CASE=AF2Primary.LiveDualSimSetPrimaryThroughLegacyEntry
python3 -B "$S/test_flow_catalog.py" --case "$CASE"
python3 -B "$S/test.py" list --backend target --filter "$CASE"
python3 -B "$S/test.py" run --backend target --filter "$CASE"
```

上面是查询示例，换成本卡真实用例。第一条从 Target 源码读入口和断点，第二条发现用例，第三条执行。环境、后端、双端差分、变体和调试按[测试工程入口](SIM_Test_Engineering_Developer_Guide.md)分段查。仅 LD-28 限定的 T2 追加可免逐次事前许可，须登记领取来源，交付时由独立审核核对。

<a id="delivery"></a>

## 5. 恢复和交付

恢复时重新核对 HEAD、工作区和简卡。保留任务号、阶段、已确认的行为及出处、未完成项、已改文件、风险记录号、被测 SHA、失败输入、命令和报告路径。基线或实现变化时重新验证受影响项，旧 PASS 只属于原候选。

- 对照实际 Diff 复核 Owner、许可范围、共享文件、注释与可见副作用。按[分级规则](SIM_Architecture_Decision_and_AI_Authority_Guide.md#delegation)追加风险记录，独立审核会核查漏记。
- 改共享文件（如登记行为变体的 `behavior_mutations.json`），或改没有归属任务的已有测试源文件时，在 `design.json` 的 `shared_files` 写明路径和影响面。已有断言和变体不得删除或改弱，独立审核逐项核对。其他没有归属任务的测试工程文件和文档，用 `ENG-<说明>` 单独领取和交付。
- 更新任务台账。可以改本任务的条目和关联事实，把本任务移出 `pending_tasks`，新增只指向本任务、尚未裁决的待裁决事项，以及登记自己源文件的 `target_reverse`。运行 `task_board.py` 重新生成视图。用 `deliver.py note "$ID" --stages T3,T4` 生成[交接记录](SIM_Architecture_Decision_and_AI_Authority_Guide.md#delivery-record)，写清完成项、接入状态、剩余事项和下一动作。提交说明带 `[任务编号][阶段]`。
- 运行 `deliver.py check "$ID"`。它用可信规则核对范围、设计与实际差异、GN 目标、依赖方向、台账字段和交接记录，几秒内给出位置、依据和改法。
- 运行 `deliver.py submit "$ID"`。它依次合并最新 main、运行适用检查、启动独立审核、写入回执、快进推送 main、核对远端，最后列出解锁、仍受阻和需要重验的任务及下一批。远端先有新提交时自动合并并补跑检查，新提交与本次改动无关时[沿用审核结论](SIM_Architecture_Decision_and_AI_Authority_Guide.md#carried-review)，否则重新审核。退出码 0 已推送，1 检查未过或审核退回，2 涉及围栏或保留事项，3 环境或远端问题，75 仍在运行，重复同一命令。交付在后台运行时，同一检出可以继续编辑、提交、运行 `check`、`status`、`claim` 和 `renew`，另一项 `submit` 会排队。提交了新改动后再次运行 `submit`，旧候选即停止。审核退回时自行修复、提交后再次运行，不用请示。输入没有变化的检查沿用上次通过的结果，规则见[检查怎样拆分和复用](../services/multisim/test/README.md#gate-inputs)。
- 本机没有 `claude` 命令时，命令会给出送审包和检出目录。按提示在该目录启动一个全新会话处理送审包，不改送审包，中途不输入其他内容，再用 `submit "$ID" --session <会话编号>` 交回结果。
- 改动生产代码、测试、构建或测试脚本后，对受影响后端运行 `test.py all --backend target` 或 `test.py all --backend legacy`，共用代码两端都跑。以退出码 0 为准。执行审计只在不带 Sanitizer 的全量回归里运行，它要求指定生产方法被真实执行，因此用例全部通过时命令仍可能失败。`--focus tests` 的 `execution_audit` 列出本卡范围内的受审计 Target 方法，设计用例前先查。审计失败时先看报告目录中对应的 `execution.json`，不得为通过而改审计清单。
- 提交精确用例、被测 SHA、后端、构建与 ELF 身份、原始报告、架构/GN 和适用的 Sanitizer 结果。兼容声明须用 [admit 与双端、变体报告](SIM_Test_Engineering_Developer_Guide.md#behavior-guardrail)验证，返回 0 才成立。未跑和阻塞分别说明。生产切换依实际授权。
