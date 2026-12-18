# SIM 架构裁决与 AI 决策权限指南

本指南说明哪些依据可以用来实现和验收，AI 能自己决定什么、什么必须交给人，以及检查器怎样把这些规则落到台账上。规则数据都在[任务 JSON](SIM_Migration_Tasks.json) 的 `decision_register`，检查器是 `services/multisim/test/scripts/decision_governance.py`，通过 `task_board.py` 和 `behavior_evidence.py admit` 调用。

<a id="sources"></a>

## 1. 四类依据

| 类别 | 在哪里 | 能不能作为实现和验收依据 |
| --- | --- | --- |
| 正式批准 | `decision_register.formal_decisions`：CD-01～CD-04、CD-ROLE-01～03、AE-01～AE-04。每条指向批准原文，`approval.origin` 为 `LEGACY_RECORD` 表示原文没有写具名批准人，这里不补造 | 能，范围以 `scope_tasks` 和 `behavior_scope` 为限 |
| 登记事项 | `decision_register.items`（LD-xx）。`handling` 说明默认处理；`DECISION_REQUIRED` 未裁决前停下 `blocks` 所写分支 | 只有 `resolution.outcome` 为 `APPROVED`、批准字段完整且已在可信基线中的，才能作为依据 |
| 历史提案 | `decision_register.historical_proposals`：CD-05～CD-23，来自 `new_branch_for_task` 的文档，从未批准 | 不能。每条给出处置分类和对应的 LD 事项 |
| 规则与门禁 | `governance.protected_paths` 列出的规则文件、Oracle、批准清单、门禁脚本 | 是验收的尺子，改它要按对应权限评审 |

历史分支上的提案文档仍可查看，但其中“裁决人：架构/业务负责人”一类文字不是批准记录。不要把这些提案批量导入 `formal_decisions` 或 `approved_compatibility_contracts.json`，检查器会拒绝（GOV-08、AUTH-02）。

<a id="authority"></a>

## 2. 权限分级

这里的分级只描述“谁能拍板”，与测试等级、架构层次和任务阶段 T1～T4 无关。

| 级别 | 范围 | 条件 |
| --- | --- | --- |
| AI 自主 | 局部实现：命名、函数内组织、职责内拆分、复用已有接口、不改语义的可读性修改、按既有契约补测试、修复明确违反已批准规则的代码 | 只改 `permitted_scope` 内文件，不改任何接口语义和断言 |
| 按任务约束自主 | 按任务卡和详细设计实现业务，保持 Legacy 已定义行为，使用已有 Store、Runtime、Scheduler 等机制，按规范增加测试场景 | 任务范围、设计依据、事实来源明确，不改接口语义，验收证据完整，`admit` 通过 |
| 维护人确认 | 共享头文件、多任务共用接口、公共测试 Fixture、GN 依赖、公共基础设施、多个模块依赖的数据结构、门禁脚本与配置 | 提交说明写影响面，由 `shared_file_ownership` 或 `protected_paths` 登记的角色评审 |
| 人工裁决 | 改变 Legacy 外部行为、新增兼容差异、改变状态所有权、持久化顺序、写入原子性、失败与通知语义、线程模型与生命周期契约、组件职责、生产写权，引入新架构机制，变更正式裁决 | AI 只能取证和起草提案，由 `decider_role` 写入 `resolution`，批准记录进入可信基线后才生效 |

AI 不得：批准自己的决策；把建议写成已批准；填写或虚构批准人与审批记录；改变已批准行为；把推断写成事实；扩大 `permitted_scope`；降低验收标准或删除业务断言；修改白名单或门禁规避违规；把未测试行为标记为兼容；把人工审批改成 AI 自我确认。

检查器只能核对结构：编号是否存在、状态是否矛盾、批准是否来自可信基线、授权字段是否被改。它不能判断一项提案在业务上对不对，也不能判断行为列得是否完整。这些由具名评审人负责，`check-changes` 用退出码 2 把它们交出来，不会显示为通过。

<a id="states"></a>

## 3. 状态与批准

| 状态 | 含义 |
| --- | --- |
| `EVIDENCE_NEEDED` | 技术取证中（`handling` 为 `NEEDS_TEST`） |
| `AWAITING_DECISION` | 等待裁决（`DECISION_REQUIRED` 且没有 `resolution`） |
| `PRESERVE_LEGACY` | 默认保留 Legacy，偏离须先裁决 |
| `COVERED` | 已有 Target 契约或正式裁决覆盖，不需要新裁决 |
| `APPROVED` | 已批准 |
| `REJECTED` / `SUPERSEDED` / `WITHDRAWN` | 已否决、被取代、已撤回，不能再引用 |
| `NOT_APPROVED` | 历史提案，从未批准 |

审批、实施和验证分开记录：审批看 `decision_register`，实施看任务的 `stage_status`，验证看 `compatibility_evidence`。一项裁决被批准不等于已经实现，更不等于已经验证。

批准写在 `resolution` 中，字段为 `outcome`、`decision`、`tasks`、`behavior_scope`、`supersedes` 和 `approval`。`approval` 需要 `record`（仓内存在、且原文含该编号的批准文件）、`approved_on`、`baseline` 和 `approver_role`。`approver_role` 不能是 AI、模型或自动化账号。

**可信基线。** 新增或修改的批准只有在可信基线中已经存在时才生效。可信基线默认是当前提交与 `origin/main` 的合并基点，可用 `--base` 指定。待审提交自己写入的 `APPROVED`、批准人或批准文件只是提案：`--check-changes` 返回 2，`admit` 把它列为“批准记录不在可信基线中，尚未生效”。规则文件和检查器本身被修改时，结论按候选版本规则得出，不能作为放行依据，必须由可信环境用基线版本复跑（AUTH-06）。

**阶段规则。** 任务有未裁决事项且其 `blocked_stages` 含 T3 或 T4 时，该阶段不能记为完成。确实只完成了其他分支的，在 `admission.decision_exclusions` 写明未做的分支，并经架构负责人评审。

<a id="commands"></a>

## 4. 命令

在 `telephony_core_service/` 下运行。

| 命令 | 用途 | 退出码 |
| --- | --- | --- |
| `python3 -B services/multisim/test/scripts/task_board.py --check` | 台账整体一致性，已包含裁决一致性 | 0 通过，1 有问题 |
| `python3 -B services/multisim/test/scripts/task_board.py --task <任务>` | 任务卡，“裁决与权限”一节列出暂停的分支和裁决前允许、禁止的事 | 0 |
| `python3 -B services/multisim/test/scripts/task_board.py --decision <编号>` | 一项裁决的状态、阻塞范围、方案、建议和相关历史提案 | 0；编号不存在为 1 |
| `python3 -B services/multisim/test/scripts/task_board.py --check-decisions [--json]` | 裁决、批准和任务状态之间的矛盾 | 0 通过，1 违规 |
| `python3 -B services/multisim/test/scripts/task_board.py --check-decisions --replay <台账>` | 用当前规则检查另一份台账，例如历史分支导出的 JSON | 同上 |
| `python3 -B services/multisim/test/scripts/task_board.py --check-changes [--base <提交>] [--json]` | 相对可信基线的授权变化：批准、范围、验收标准、规则文件 | 0 无授权变化，1 违规，2 需要人工评审或缺可信基线 |
| `python3 -B services/multisim/test/scripts/behavior_evidence.py admit --task <任务> --report …` | 任务交付准入，已包含该任务的待裁决事项和未生效的批准 | 0 可交付，1 违规，2 未就绪 |

合法的待裁决事项不会让 `--check` 或 `--check-decisions` 失败，只会让受影响任务的 `admit` 返回 2。其他任务和同一任务的其他分支照常开发。

`--json` 输出格式为 `decision_governance/1`，包含 `status`（PASS、FAIL、NEEDS_HUMAN）、`exit_code` 和 `findings`。`admit` 的 `waiting_for` 给出每个未就绪项由谁处理：`EVIDENCE_NEEDED`（AI 补证据）、`HUMAN_DECISION`（具名角色裁决）、`MAINTAINER_REVIEW`、`PRODUCT_DEVICE`（产品与真机）。

<a id="diagnostics"></a>

## 5. 读懂诊断

每条发现包含：规则编号、分类、中文标题、任务、裁决编号、文件和字段、当前值、期望值、可信依据、AI 能否自行修正、人工角色、处理步骤和重新验证命令。

| 分类 | 谁处理 | 典型规则 |
| --- | --- | --- |
| `AI_FIXABLE` | AI 直接修正后复跑 | GOV-01 编号不存在，GOV-03 引用已否决的裁决，GOV-11 登记字段不一致 |
| `BUSINESS_DECISION` | `decider_role` 所写的角色 | GOV-04 待裁决分支被记为完成，GOV-05 待裁决事项被声明为已裁决 |
| `ARCHITECT_DECISION` | 架构负责人 | GOV-02 引用历史提案，GOV-06 批准记录不完整，GOV-07 同一行为有冲突的有效裁决，GOV-08 历史提案被标为批准，GOV-09 正式索引与原文不一致，GOV-10 批准范围不覆盖当前任务，GOV-12 生产代码引用未批准裁决，AUTH-02、AUTH-03 |
| `HUMAN_DECISION` | 架构负责人与业务负责人 | AUTH-01 新增或修改批准，AUTH-07 没有可信基线 |
| `MAINTAINER_REVIEW` | 维护角色 | AUTH-04 授权范围或验收标准被修改，AUTH-05 受保护文件被修改，AUTH-06 治理规则或检查器被修改 |

GOV-02 和 GOV-12 允许 AI 删除错误引用，但需要历史提案的结论时，只能去申请对应 LD 事项的裁决。

<a id="when-to-stop"></a>

## 6. 自己修正，还是停下

| 情况 | 做法 |
| --- | --- |
| Target 输出与 Legacy 不同，Legacy 行为已有定义，没有任何裁决说要改 | 自己修 Target，把失败输入加成共享场景的固定行 |
| 检查器报 `AI_FIXABLE` | 按步骤修正并复跑 |
| 缺用例、缺 Legacy 观测 | 自己补证据，属于 T1、T2 |
| Legacy 行为本身是缺陷（越界、未定义行为、崩溃） | 不改 Legacy 生产代码；在 `decision_register` 登记，已有规则覆盖的（如 AGENTS.md 禁止复制未定义行为）写 `TARGET_CONTRACT`，否则写 `DECISION_REQUIRED` |
| 两种都说得通的外部行为，没有契约规定哪个对 | 停下该分支，起草 `DECISION_REQUIRED` 条目：现象、证据、方案、影响、建议、裁决人、阻塞范围 |
| 需要改返回值、通知、持久化顺序、写入原子性或生命周期契约 | 停下，提交人工裁决 |
| 需要扩大可改文件或放宽验收标准 | 停下，交架构负责人 |
| 需要改门禁、Oracle 或白名单才能变绿 | 不改。先查是不是 Target 错了 |

<a id="example-name-write"></a>

## 7. 示例一：名称写入遇到待裁决分支（P1.1-T02）

1. **领取。** `task_board.py --task P1.1-T02` 的“裁决与权限”一节显示：LD-01 暂停“稀疏账户写后返回与通知分支”，由架构负责人与业务负责人裁决。其他分支（连续 simId、Provider 失败、重复写、重载）照常开发。
2. **查裁决。** `task_board.py --decision LD-01` 给出现象、Host 实测、三个方案和建议。建议不是结论。
3. **取证。** Legacy `MultiSimController::SetShowName` 先写 Provider 和 Current，再按 `simId - 1` 下标写 Historical。Host 实测（`LegacyAccountCompatibility.NameWrite*`）：
   - 连续 simId：返回成功，三处都是新值，通知 1 次。
   - simId 101、102：返回越界错误，Provider 和 Current 已是新值，Historical 不可见，通知 0 次。
   - 卡在位但身份未读：同样返回越界错误，三处都没有新值，通知 0 次。
4. **发现部分成功。** 越界错误不是“什么都没写”。这是外部可见的失败与通知语义，属于人工裁决范围。AI 不能自己决定 Target 返回成功还是失败。
5. **登记而不是选择。** 双端证据行保持 `DECISION_OPEN`。不能把 Target 的结果写进 Oracle，也不能把 T3、T4 记为完成。若先交付其他分支，在 `admission.decision_exclusions.LD-01` 写明未做的分支，并交架构负责人评审。
6. **继续允许的部分。** 连续 simId 的成功、Provider 拒绝、邻槽不变、重载一致等行，按 Legacy 实测值实现并跑 Both。
7. **裁决之后。** 裁决人在 LD-01 写入 `resolution` 和批准记录，合入 main 后它才进入可信基线。之后按批准的方案改共享场景的期望值（Oracle 修改由架构负责人评审），跑 Both 和 Mutation，再 `admit`。

<a id="example-number-decode"></a>

## 8. 示例二：号码解码的 FF 填充（P2.4-T01）

1. **领取。** `task_board.py --task P2.4-T01` 没有阻塞本任务的待裁决事项。
2. **Legacy 行为已定义。** 输入 `81 80 61 08 82 85 53 93 01 FF` 时，Legacy 读到 FF 停下，返回已解出的 `0816802858353910`。`BCDConvertToString` 这时返回失败，但调用方仍使用已写入的文本。
3. **AI 自主纠错。** 一份 Target 实现返回了空号码。双端运行报 `BEHAVIOR_MISMATCH`，`diagnosis.json` 给出首个差异的输入和两端结果。Legacy 行为有定义、没有裁决说要改，所以 AI 直接修 Target，不需要停下。
4. **补回归。** 把失败输入加进共享场景的固定表，期望值取 Legacy 实测。
5. **证明测试有用。** `test.py mutation --filter <变体>` 确认登记的错误改法会被抓到。
6. **准入。** 登记证据，`behavior_evidence.py admit --task P2.4-T01` 返回 0 后交独立审查。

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

`compatibility_evidence` 的 `target_trigger` 按文件名和函数名识别 Target 是否已有实现。命名差得太远时可能漏掉，所以领取任务后先核对这些模式。登记为 `TARGET_NOT_IMPLEMENTED` 的行，一旦匹配到源码就要求双端跑通；调整模式须在 `trigger_changes` 写明理由并由审查人核对。识别不到的实现由审查清单的“入口”一项兜底。

<a id="remote-boundary"></a>

## 11. 本地检查与远端门禁

当前 main 没有分支保护和必需检查，以上命令都在本地运行。本地检查能拒绝台账内的矛盾和自批准，但不能阻止有人跳过检查直接推送。CI 接入时应在可信环境中用基线版本的检查器运行 `--check-changes --base <目标分支>`，把退出码 2 映射为“需要具名评审”。这部分属于后续自动化门禁专项。
