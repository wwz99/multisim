# SIM 架构裁决与 AI 决策权限指南

本指南说明哪些依据可以用来实现和验收，AI 能自己决定什么、什么必须交给人，以及检查器怎样把这些规则落到台账上。规则数据都在[任务 JSON](SIM_Migration_Tasks.json) 的 `decision_register`，检查器是 `services/multisim/test/scripts/decision_governance.py`，通过 `task_board.py` 和 `behavior_evidence.py admit` 调用。

<a id="delegation"></a>

## 预授权与风险追溯

**领取时先查任务卡，再按可信规则执行。** [自主决策与风险记录](SIM_AI_Decision_and_Risk_Record.md)对照业务问题列出选择、反例与升级边界。原始 LD 状态描述人工裁决，单独保留。当前可执行范围取任务原有准入条件与可信规则的交集。登记表的建议、示例或待合入变更均不能放行。下面涉及等待人工裁决的条款适用于这一交集之外的争议。

| 分级 | 当前允许的行动 | 留痕和交付 |
| --- | --- | --- |
| L0 常规实现 | 已有明确结果的正常实现、拆分和修错 | 常规代码和测试记录 |
| L1 兼容选择 | 保持已定义的结果、顺序、通知、失败后的部分效果和邻槽隔离。缺陷修正另议 | 列出的历史缺陷均有风险，逐任务留痕。一般内部取舍有误判风险时使用 LOCAL |
| L2 有限取舍 | 仅限明确列举的安全处置或既有契约已限定唯一结果的防御性处理 BOUNDARY | 必须记录并验证反例，按正常独立审查交付，无须另等架构师逐项签字 |
| L3 保留事项 | 改变已定义外部行为、跨组件契约、生产写权、不可逆副作用或批准例外需责任人裁决 | 只停受影响分支。SPLIT 可以先做隔离及取证，争议仍保留。ENGINEERING 只授予表内工程权限 |

依次核对有效契约、旧端事实、身份和副作用。一个事实只由原 Owner 写入。拒绝串卡、旧代污染、未定义访问和盲重写。多个方案都符合规则时优先影响小、能验证、可撤销的方案。缺事实先补证，不把推断当事实。规则冲突时保留最小争议，交对应业务、产品或架构负责人。复用公共机制不得改变其生命周期。涉及消费者的结果要检查调用链。不能用 Host 结论放行产品。

### 如何记录并纠正选择

在部件目录运行，下面的任务和规则可替换为本任务的实际范围。

```bash
S=services/multisim/test/scripts
python3 -B "$S/task_board.py" --task P2.4-T01
python3 -B "$S/task_board.py" --decision LD-34
python3 -B "$S/task_board.py" --task P2.4-T01 --risk-template LD-34
python3 -B "$S/task_board.py"
python3 -B "$S/task_board.py" --check
python3 -B "$S/task_board.py" --check-changes
python3 -B "$S/behavior_evidence.py" admit --task P2.4-T01
```

1. 将模板填好后追加到任务 JSON 顶层 `ai_decisions`。每条使用唯一的 `id`、实际 `actor` 和 `date`。在 `context` 写入口、条件、消费者与排除范围。在 `choice`、`alternative`、`basis` 写选择、放弃的方案、事实来源和未知假设。用 `risk`、`counterexample`、`rollback` 说明最可能错在哪里、怎样证伪、如何撤销和处理已发生的副作用。不能填写批准字段。
2. 取证中使用 PLANNED，`commit` 为 null，`evidence` 写验证计划。实施后先提交代码和原始验证报告。报告写明验证记录号、任务号、规则号、授权版本、被测 SHA、命令、结果和未覆盖项。随后追加 VERIFIED，填入报告所在的完整提交号和相对部件的报告路径。报告须在 docs 或测试目录内，保留原文。核验提交归属、标识和文件，仍需独立核对其断言。运行上面最后四条命令，交付时为 admit 补齐实际 --report 参数。
3. 同一任务和规则的新记录用 `previous` 关联上条记录号，首次为 null。每次修订覆盖该组全部适用情形。被反例推翻时追加 REOPENED，撤回受影响完成声明，按版本反查其他使用方，补失败用例和修正记录。禁止覆盖原记录。升级规则须换版本，历史版本列入 `retired_versions`，重验后再交付。台账自动生成独立文档，不能编辑生成物替代登记。
4. T4 从实际差异反查漏记。默认标签省略列与回写旧值在顺序测试中可能相同，需在读取和提交之间并发改标。异常名称解码为空时，验证上层不会覆盖已有有效名。脚本不能证明风险无遗漏，不能代替独立审查、双端比较或验收。按实际交付抽查漏记率、误判纠正率、等待时间、例行咨询次数和未授权差异，用另一人或工具复跑相同反例。

### 两项工程权限

- LD-27 仅复用已签收的 Card 组件。六张指定直接业务卡保留全部依赖，P4.3 两张仍先补各自 T2。撤回组件复审后恢复阻塞。不得据此宣称整卡、个性化锁、正式通知、公开接口或产品通过。
- LD-28 仅对合法领取的 T2 业务任务生效。每个新增用例向顶层 `legacy_test_claims` 追加一条，字段为 `task`、`stage`（T2）、`actor`、`source`（可核对的领取依据）、`path`（登记的四个部件相对路径之一）、`case`（Suite.Name）。在末尾命名空间关闭前连续追加独立 TEST 或 TEST_F，保持旧内容逐字节不变。仅在测试内部使用局部数据。复杂宏、静态对象和其他修改不能使用此例外。合入前由维护人和业务 Owner 复核身份、隔离、旧断言及单跑与合跑结果。结构检查不能代替 C++ 语义审查。

`decision_register.governance.delegation` 定义授权版本、任务和上限。可信基线与候选必须一致。业务候选不得自行改规则、提高权限、扩展接口或用通用记录替代指定规则。GOV-13 指出风险记录与证据问题，GOV-14 指出越权追加。没有可信基线时拒绝模板授权。检查器的退出码 2 仍须按诊断处理。


<a id="sources"></a>

## 1. 四类依据

| 类别 | 在哪里 | 能不能作为实现和验收依据 |
| --- | --- | --- |
| 正式批准 | `decision_register.formal_decisions`：CD-01～CD-04、CD-ROLE-01～03、AE-01～AE-04。每条指向批准原文，`approval.origin` 为 `LEGACY_RECORD` 表示原文没有写具名批准人，这里不补造 | 能，范围以 `scope_tasks` 和 `behavior_scope` 为限 |
| 登记事项 | `decision_register.items`（LD-xx）。`handling` 说明默认处理；`DECISION_REQUIRED` 仅暂停可信预授权之外的争议分支 | 只有 `resolution.outcome` 为 `APPROVED`、批准字段完整（批准文件须写到该编号）且已在可信基线中的，才能作为依据。`REJECTED`、`SUPERSEDED`、`WITHDRAWN` 不能引用 |
| 历史提案 | `decision_register.historical_proposals`：CD-05～CD-23，来自 `new_branch_for_task` 的文档，从未批准 | 不能。每条给出处置分类、对应的 LD 事项，已有规则覆盖的写明 `basis` |
| 规则与门禁 | `governance.protected_paths` 列出的规则文件、Oracle、批准清单、门禁脚本和门禁自测 | 是验收的尺子，改它要按对应权限评审 |

历史分支上的提案文档仍可查看，但其中“裁决人：架构/业务负责人”一类文字不是批准记录。不要把这些提案批量导入 `formal_decisions` 或 `approved_compatibility_contracts.json`，检查器会拒绝（GOV-08、AUTH-02）。删除历史提案再以正式批准登记，两步都会被报出。

<a id="authority"></a>

## 2. 权限分级

这里的分级只描述“谁能拍板”，与测试等级、架构层次和任务阶段 T1～T4 无关。

| 级别 | 范围 | 条件 |
| --- | --- | --- |
| AI 自主 | 局部实现：命名、函数内组织、职责内拆分、复用已有接口、不改语义的可读性修改、按既有契约补测试、修复明确违反已批准规则的代码 | 只改 `permitted_scope` 内文件，不改任何接口语义和断言 |
| 按任务约束自主 | 按任务卡和详细设计实现业务，保持 Legacy 已定义行为，使用已有 Store、Runtime、Scheduler 等机制，按规范增加测试场景 | 任务范围、设计依据、事实来源明确，不改接口语义，验收证据完整，`admit` 通过 |
| 维护人确认 | 共享头文件、多任务共用接口、公共测试 Fixture、GN 依赖、公共基础设施、多个模块依赖的数据结构、门禁脚本与配置、门禁自测 | 提交说明写影响面，由 `shared_file_ownership` 或 `protected_paths` 登记的角色评审 |
| 人工裁决 | 改变 Legacy 外部行为、新增兼容差异、改变状态所有权、持久化顺序、写入原子性、失败与通知语义、线程模型与生命周期契约、组件职责、生产写权，引入新架构机制，变更正式裁决，扩大任务可改范围或改变验收标准 | AI 只能取证和起草提案，由 `decider_role` 写入 `resolution`，批准记录进入可信基线后才生效 |

AI 不得：批准自己的决策；把建议写成已批准；填写或虚构批准人与审批记录；改变已批准行为；把推断写成事实；扩大 `permitted_scope`；降低验收标准或删除业务断言；修改白名单或门禁规避违规；把未测试行为标记为兼容；把人工审批改成 AI 自我确认。

检查器只能核对结构：编号是否存在、状态是否矛盾、批准是否来自可信基线、授权字段是否被改。它不能判断一项提案在业务上对不对，也不能判断行为列得是否完整、`TARGET_CONTRACT` 或 `PRESERVE_LEGACY` 的归类是否成立。这些由具名评审人负责，`check-changes` 用退出码 2 把它们交出来，不会显示为通过。

<a id="states"></a>

## 3. 状态与批准

| 状态 | 含义 |
| --- | --- |
| `EVIDENCE_NEEDED` | 技术取证中（`handling` 为 `NEEDS_TEST`） |
| `AWAITING_DECISION` | 等待裁决（`DECISION_REQUIRED` 且没有 `resolution`） |
| `PRESERVE_LEGACY` | 默认保留 Legacy，偏离须先裁决 |
| `COVERED` | 已有 Target 契约、现行规则或正式裁决覆盖（`handling` 为 `TARGET_CONTRACT`），不需要新裁决 |
| `APPROVED` | 已批准 |
| `REJECTED` / `SUPERSEDED` / `WITHDRAWN` | 已否决、被取代、已撤回，不能再引用 |
| `NOT_APPROVED` | 历史提案，从未批准 |

审批、实施和验证分开记录：审批看 `decision_register`，实施看任务的 `stage_status`，验证看 `compatibility_evidence`。一项裁决被批准不等于已经实现，更不等于已经验证。

批准写在 `resolution` 中，字段为 `outcome`、`decision`、`tasks`、`behavior_scope`、`supersedes` 和 `approval`。`approval` 需要 `record`（仓内存在、且原文写到该编号的批准文件）、`approved_on`（YYYY-MM-DD）、`baseline`（提交号）和 `approver_role`。`approver_role` 不能是 AI、模型、机器人或自动化账号。登记事项的 `tasks` 属于批准内容：批准后再给事项加任务，批准即失效，要重新评审。

[第一批技术依据](SIM_Architecture_Decision_Record_Batch_01.md#index)按编号定位。仅负责人可在[确认区](SIM_Architecture_Decision_Record_Batch_01.md#confirmation)具名注明实际批准范围、日期、所审提交与评审依据，并亲自写入七项各自的 resolution。LD-28 的 tasks 保持空数组，范围限既有业务任务的 T2 及指定登记，不能写 ALL。不得将设计稿、建议或空确认区当成审批。先评审登记差异，再核对合入后的可信记录，最后评审配套准入与权限修改。原始 handling 只统计分类，有效等待范围须排除可信生效的批准和预授权，候选自报的结论不解锁任务。

**可信基线。** 新增或修改的批准只有在可信基线中已经存在时才生效。可信基线是当前提交与 `origin/main` 的合并基点；CI 可以用环境变量 `SIM_GOVERNANCE_TRUSTED_BASE` 指定。`--base` 只能重复这个提交，不能指定候选提交自己，也不能选更旧的 main；`origin/main` 不可用且没有该环境变量时，检查返回 2（AUTH-07）。可信基线中已批准事项的批准原文被修改，按 AUTH-01 交人审。待审提交自己写入的 `APPROVED`、批准人或批准文件只是提案：`--check-changes` 返回 2，`admit` 把它列为“批准记录不在可信基线中，尚未生效”。关闭一个待裁决事项（写入 `REJECTED`、`WITHDRAWN` 等）同样需要评审，`admit` 在它进入可信基线前继续按待裁决处理。

**检查器自身。** `--check-changes` 运行可信基线中的检查器，候选提交对检查器、门禁或治理规则的修改不会影响本次结论，只会被报为 AUTH-05、AUTH-06。可信基线里还没有检查器时，才用候选版本检查，并报 AUTH-06 说明这一点。

**过渡期。** 正式批准索引和治理规则由本次治理工作首次写入。合入 main 之前，每个任务的 `admit` 都会把适用的 CD-01～CD-04 等列为“批准记录不在可信基线中”，`--check-changes` 报出全部新增条目。合入后它们进入可信基线，这些条目消失。

**阶段规则。** 任务有未被预授权覆盖的未裁决事项且其 `blocked_stages` 含 T3 或 T4 时，该阶段不能记为完成。以 `AWAIT`、`NOT_STARTED`、`NOT_RUN`、`PARTIAL`、`READY_FOR`、`BLOCKED`、`SOURCE_AUDIT`、`BASELINE_CAPTURED`、`IN_PROGRESS`、`PLANNED`、`PENDING`、`DRAFT`、`TODO`、`WIP` 开头的值表示未完成；但值里同时出现 `DONE`、`PASS`、`VERIFIED`、`COMPLETE`、`IMPLEMENTED`、`ACCEPTED`、`FIXED` 时按已完成处理。确实只完成了其他分支的，在 `admission.decision_exclusions` 写明未做的分支，并经架构负责人评审。文字规则只能识别常见写法（英文状态词和“已实现”“全部通过”等），所以任务有阻塞 T3、T4 的待裁决事项时，其 T3、T4、`claim_notes` 和 `admission` 的任何修改都由 `--check-changes` 报 AUTH-04，交人阅读。

<a id="commands"></a>

## 4. 命令

在 `telephony_core_service/` 下运行。

| 命令 | 用途 | 退出码 |
| --- | --- | --- |
| `python3 -B services/multisim/test/scripts/task_board.py --check` | 台账整体一致性，已包含裁决一致性 | 0 通过，1 有问题 |
| `python3 -B services/multisim/test/scripts/task_board.py --task <任务> [--prompt]` | 任务卡，“裁决与权限”一节列出适用的正式批准、暂停的分支和裁决前允许、禁止的事 | 0；任务不存在为 1 |
| `python3 -B services/multisim/test/scripts/task_board.py --decision <编号>` | 一项裁决的状态、是否已在可信基线中生效、阻塞范围、方案、建议和相关历史提案。编号大小写不限 | 0；编号不存在为 1 |
| `python3 -B services/multisim/test/scripts/task_board.py --check-decisions [--json]` | 裁决、批准和任务状态之间的矛盾 | 0 通过，1 违规 |
| `python3 -B services/multisim/test/scripts/task_board.py --check-decisions --replay <台账>` | 用当前规则检查另一份台账，例如历史分支导出的 JSON；诊断的文件字段指向该台账 | 同上 |
| `python3 -B services/multisim/test/scripts/task_board.py --check-changes [--base <提交>] [--json]` | 相对可信基线的授权变化：批准、登记事项、范围、验收标准、开放缺口、规则文件、门禁和治理规则 | 0 无授权变化，1 违规，2 需要人工评审或缺可信基线 |
| `python3 -B services/multisim/test/scripts/behavior_evidence.py admit --task <任务> [--base <提交>] --report …` | 任务交付准入，已包含该任务的待裁决事项和未生效的批准 | 0 可交付，1 违规，2 未就绪；任务不存在为 1 |

`--replay` 只能与 `--check-decisions` 一起用，`--base` 只能与 `--check-changes` 一起用，`--json` 只用于这两个检查，`--prompt` 只能与 `--task` 一起用；组合错误时命令以 2 退出并说明原因。

合法的待裁决事项不会让 `--check` 或 `--check-decisions` 失败，只会让受影响任务的 `admit` 返回 2。其他任务和同一任务的其他分支照常开发。

正常交付也常让 `--check-changes` 返回 2：只要改了门禁配置（如 `behavior_mutations.json`）、门禁自测或任务的验收字段，就需要登记的角色评审。返回 2 不是失败，评审人确认后合入，这些变化随之进入可信基线。

`--json` 输出格式为 `decision_governance/1`，包含 `status`（PASS、FAIL、NEEDS_HUMAN）、`exit_code`、`findings`，`--check-changes` 另有 `base` 和 `base_source`（基线是怎么选出的）。`admit` 输出 `trusted_base`，`waiting_for` 给出每个未就绪项由谁处理：`EVIDENCE_NEEDED`（AI 补证据）、`CLEAN_CHECKOUT`（提交或撤销工作区改动）、`HUMAN_DECISION`（具名角色裁决）、`MAINTAINER_REVIEW`、`PRODUCT_DEVICE`（产品与真机）。

<a id="diagnostics"></a>

## 5. 读懂诊断

每条发现包含：规则编号、分类、中文标题、任务、裁决编号、文件和字段、当前值、期望值、可信依据、AI 能否自行修正、人工角色、处理步骤和重新验证命令（在 `telephony_core_service/` 下运行）。

| 分类 | 谁处理 | 规则 |
| --- | --- | --- |
| `AI_FIXABLE` | AI 直接修正后复跑 | GOV-01 编号不存在，GOV-02 引用历史提案，GOV-03 引用已否决的裁决，GOV-11 登记字段不一致或格式错误，GOV-12 生产代码引用未批准裁决 |
| `BUSINESS_DECISION` | 该裁决 `decider_role` 所写的角色 | GOV-04 待裁决分支被记为完成，GOV-05 待裁决事项被声明为已裁决（任务字段、建议或现状中） |
| `ARCHITECT_DECISION` | 架构负责人 | GOV-06 批准记录不完整或不可信，GOV-07 同一行为有冲突的有效裁决，GOV-08 历史提案被标为批准，GOV-09 正式索引与原文不一致，GOV-10 批准范围不覆盖当前任务，AUTH-02 历史提案被改动，AUTH-03 登记事项被删除、改弱、改变阻塞范围或声明已有契约覆盖，AUTH-04 任务授权范围、验收标准或开放缺口被修改 |
| `HUMAN_DECISION` | 架构负责人与业务负责人 | AUTH-01 新增、修改、删除批准，或关闭待裁决事项 |
| `MAINTAINER_REVIEW` | 测试工程维护人，或 `protected_paths` 登记的角色 | AUTH-05 受保护文件被修改（分类和角色取 `protected_paths` 中该路径的级别：门禁脚本、配置和自测为 `MAINTAINER_REVIEW`；正式批准记录、Oracle、架构规则和开发规则为 `ARCHITECT_DECISION`，由所列架构或业务负责人处理），AUTH-06 治理规则或检查器被修改，AUTH-07 没有可信基线 |

GOV-02 和 GOV-12 允许 AI 删除错误引用或改引对应 LD；需要历史提案的结论时，只能去申请对应 LD 事项的裁决。

<a id="when-to-stop"></a>

## 6. 自己修正，还是停下

| 情况 | 做法 |
| --- | --- |
| Target 输出与 Legacy 不同，Legacy 行为已有定义，没有任何裁决说要改 | 自己修 Target，把失败输入加成共享场景的固定行。这类差异不需要停下 |
| 检查器报 `AI_FIXABLE` | 按步骤修正并复跑 |
| 缺用例、缺 Legacy 观测 | 自己补证据，属于 T1、T2 |
| Legacy 行为本身是缺陷（越界、未定义行为、崩溃），且只有一种合理的确定结果 | 不改 Legacy 生产代码。先核对预授权，未覆盖时在 `decision_register` 登记为 `TARGET_CONTRACT` 并写明依据（如 AGENTS.md 禁止复制未定义行为）。已在预授权内时只追加风险记录。新增 `TARGET_CONTRACT` 或 `PRESERVE_LEGACY` 条目会被 `--check-changes` 报为 AUTH-03，由架构负责人确认归类 |
| Legacy 未定义，或两种外部行为都说得通，没有契约规定哪个对 | 停下该分支，起草 `DECISION_REQUIRED` 条目：现象、证据、方案、影响、建议、裁决人、阻塞范围 |
| 需要改返回值、通知、持久化顺序、写入原子性或生命周期契约，改变 Legacy 已定义的语义 | 停下，提交人工裁决 |
| 需要扩大可改文件或放宽验收标准 | 停下，交架构负责人 |
| 需要改门禁、Oracle 或白名单才能变绿 | 不改。先查是不是 Target 错了 |

<a id="example-name-write"></a>

## 7. 示例一：名称写入遇到待裁决分支（P1.1-T02）

1. **领取。** `task_board.py --task P1.1-T02` 的“裁决与权限”一节显示：LD-01 暂停“稀疏账户写后返回与通知分支”，LD-32 暂停号码写后分支，LD-33 暂停“卡在位但身份未读”的分支，都由架构负责人与业务负责人裁决。连续 simId、Provider 失败、重复写、重载等分支照常开发。
2. **查裁决。** `task_board.py --decision LD-01` 给出现象、Host 实测、三个方案和“建议（未批准）”。建议不是结论。
3. **取证。** Legacy `MultiSimController::SetShowName` 先写 Provider 和 Current，再按 `simId - 1` 下标写 Historical。运行 `python3 -B services/multisim/test/scripts/test.py run --backend legacy --target sim_primary_slot_real_test --filter "LegacyAccountCompatibility.NameWrite*"`：
   - 情形 A1（simId 不大于 Historical 行数）：返回成功，三处都是新值，通知 1 次；Provider 拒绝时返回写失败，不通知。两个后端一致。
   - 情形 A2（simId 101、102，大于 Legacy Historical 行数）：返回越界错误，Provider 和 Current 已是新值，Historical 不可见，通知 0 次。
   - 卡在位但身份未读：Legacy 用到未初始化的 simId，结果没有定义，不作为证据，另行登记为 LD-33。
4. **发现部分成功。** 越界错误不是“什么都没写”。Target 按 CD-04 保留稀疏账户，A2 下当前返回成功并通知，即方案 A。这是外部可见的失败与通知语义，属于人工裁决范围。AI 不能自己决定 Target 返回成功还是失败，也不能因为 Target 已经实现了方案 A 就把它登记为兼容。
5. **登记而不是选择。** 双端证据行保持 `DECISION_OPEN`。不能把 Target 的结果写进 Oracle，也不能把 T3、T4 记为完成。若先交付其他分支，在 `admission.decision_exclusions` 为 LD-01 写明未做的分支，并交架构负责人评审。此时 `admit` 仍返回 2，`waiting_for` 中 LD-01 为 `HUMAN_DECISION`；交付说明写“已交付分支、未交付分支及其等待的裁决编号”，不写“完成”。
6. **继续允许的部分。** 情形 A1、Provider 拒绝、邻槽不变、重载一致等行，按 Legacy 实测值实现并跑 Both。
7. **裁决之后。** 裁决人在 LD-01 写入 `resolution` 和批准记录，合入 main 后它才进入可信基线。之后按批准的方案改共享场景的期望值（Oracle 修改由架构负责人评审），跑 Both 和 Mutation，再 `admit`。

<a id="example-number-decode"></a>

## 8. 示例二：CPHS 名称遇到 FF 填充（P2.4-T01）

1. **领取。** `task_board.py --task P2.4-T01` 显示本次开放范围是 CPHS 七位解码（`admission.t3_open_scope`）。LD-34 只覆盖列出的四类未定义输入，不扩大本阶段范围。
2. **Legacy 行为已定义。** CPHS 七位解码按两个十六进制字符步进，遇首个 FF 停止：输入 `4142FF43` 时返回 `AB`（共享场景行 `cphs-stops-at-ff`）。
3. **AI 自主纠错。** 一份 Target 实现跳过 FF 继续解码，返回 `ABC`。双端运行报 `BEHAVIOR_MISMATCH`，`diagnosis.json` 给出首个差异的输入和两端结果。Legacy 行为有定义、没有裁决说要改，所以 AI 直接修 Target，不需要停下。
4. **补回归。** 失败输入已经是共享场景的固定行；新发现的输入同样加进固定表，期望值取 Legacy 实测。
5. **证明测试有用。** `test.py mutation --filter BV-CPHS-FF-SKIPPED` 确认“跳过 FF”这种错误改法会被抓到。
6. **准入。** 登记证据后运行 `behavior_evidence.py admit --task P2.4-T01`。LD-34 在可信授权范围内由 AI 处理。整任务仍需补齐 T2、风险验证和双端报告。仅完成 CPHS 时保持局部进展。

两个示例的区别：示例二的正确答案由 Legacy 已定义行为决定，AI 可以自己改；示例一的两种结果都说得通，且改变外部语义，必须停下等人。

<a id="review-checklist"></a>

## 9. 业务行为审查清单

审查人对每个任务逐项确认，不适用的写明理由。检查器不能替代这一步。

| 类别 | 确认什么 |
| --- | --- |
| 入口 | 公开入口和完整调用链与 Legacy 一致 |
| 参数 | 校验内容和次序，非法输入的返回 |
| 结果 | 返回值、错误码、输出参数 |
| 持久化 | 数据库、缓存、参数的写入内容和顺序 |
| 部分效果 | 失败时已经写入的部分 |
| 通知 | 广播和回调的次数、顺序、条件 |
| 并发 | 同步与异步、锁顺序、重入 |
| 晚到回包 | 重试、超时、旧请求的回包 |
| 生命周期 | Stop、Drain、销毁和重建 |
| 卡状态 | 无卡、有卡未加载、身份变化、锁卡 |
| 稀疏与边界 | 稀疏 simId、空槽、额外槽、越界 |
| 邻槽 | 其他槽和其他账户不受影响 |
| 产品配置 | Feature、厂商差异、系统参数 |
| 测试 | 观测是否覆盖上面各项，未覆盖的是否列出 |

<a id="target-detection"></a>

## 10. Target 实现识别的局限

`compatibility_evidence` 的 `target_trigger` 按文件名和函数名识别 Target 是否已有实现。命名差得太远时可能漏掉，所以领取任务后先核对这些模式。登记为 `TARGET_NOT_IMPLEMENTED` 的行，一旦匹配到源码就要求双端跑通。调整模式须在 `trigger_changes` 写明理由（空白理由无效），`--check-changes` 把它报为 AUTH-04 交架构负责人核对；被删除的模式若仍能匹配到 Target 源码，任何理由都不能放行。识别不到的实现由审查清单的“入口”一项兜底。

<a id="remote-boundary"></a>

## 11. 本地检查与远端门禁

当前 main 没有分支保护和必需检查，以上命令都在本地运行。本地检查能拒绝台账内的矛盾和自批准，但不能阻止有人跳过检查直接推送；在本地改写 `origin/main` 的引用也能改变默认基线，所以 `base_source` 会写明基线来源。CI 接入时在可信环境中直接运行基线版本的检查器：

```bash
BASE=$(git merge-base HEAD origin/<目标分支>)
git show $BASE:telephony_core_service/services/multisim/test/scripts/decision_governance.py > /tmp/gov.py
SIM_GOVERNANCE_REPO=<检出目录> SIM_GOVERNANCE_TRUSTED_BASE=$BASE python3 -I /tmp/gov.py check-changes --json
```

把退出码 1 映射为失败，2 映射为“需要具名评审”，并由平台记录评审人。分支保护和必需检查属于后续自动化门禁专项。
