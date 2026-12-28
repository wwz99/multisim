# SIM 架构裁决与 AI 决策权限指南

本指南说明哪些依据可以用来实现和验收，AI 能自己决定什么、什么必须交给人，以及检查器怎样把这些规则落到台账上。规则数据都在[任务 JSON](SIM_Migration_Tasks.json) 的 `decision_register`，检查器是 `services/multisim/test/scripts/decision_governance.py`，通过 `task_board.py` 和 `behavior_evidence.py admit` 调用。

<a id="delegation"></a>

## 预授权与风险追溯

**领取时先查任务卡，再按可信规则执行。** [自主决策与风险记录](SIM_AI_Decision_and_Risk_Record.md)对照业务问题列出选择、反例与升级边界。原始 LD 状态描述人工裁决，单独保留。当前可执行范围取任务原有准入条件与可信规则的交集。登记表的建议、示例或待合入变更均不能放行。下面涉及等待人工裁决的条款适用于这一交集之外的争议。

| 分级 | 当前允许的行动 | 留痕和交付 |
| --- | --- | --- |
| L0 常规实现 | 已有明确结果的正常实现、拆分和修错 | 常规代码和测试记录 |
| L1 兼容选择 | 保持已定义的结果、顺序、通知、失败后的部分效果和邻槽隔离。缺陷修正另议 | 列出的历史缺陷均有风险，逐任务留痕。一般内部取舍有误判风险时使用 LOCAL |
| L2 有限取舍 | 仅限分流表明确列举的处理，或既有契约已限定唯一结果的防御性处理 BOUNDARY | 必须记录并验证反例，经[独立审核](#ai-review)交付，不等待签字 |
| L3 保留事项 | 表外行为变化、跨组件契约、生产写权、不可逆副作用或批准例外需责任人裁决 | 只停受影响分支。SPLIT 可以先做隔离及取证，争议仍保留。ENGINEERING 只授予表内工程权限 |

依次核对有效契约、旧端事实、身份和副作用。一个事实只由原 Owner 写入。拒绝串卡、旧代污染、未定义访问和盲重写。多个方案都符合规则时优先影响小、能验证、可撤销的方案。缺事实先补证，不把推断当事实。规则冲突时选择保持已定义行为的一方，登记争议后继续。复用公共机制不得改变其生命周期。涉及消费者的结果要检查调用链。不能用 Host 结论放行产品。

### 按业务边界决策

[三项人工裁决](SIM_Identity_and_Data_Decisions.md)已限定空槽数据、IMPI 查询与 eSIM 认证映射的处理方式。L3 和 SPLIT 仍限制超出裁决的选择。产品验证、独立审核与任务验收分别取证。LD-16 仍须 T2 验证回调类型。

| 判断顺序 | 授权内可做的事 | 容易误判的地方 |
| --- | --- | --- |
| 确认身份和代次 | LD-01、32、33 按有效身份区分稀疏、真缺行和身份未读。LD-04 拒绝映射前的过期观察 | 禁用占位 ID。写卡成功后仍可能写库失败。晚回只能结清原责任 |
| 核实已发生的效果 | LD-02 由账户按原请求逐列对账。LD-23 仅在真实终止后清进行中标志 | 同值不等于同票，超时不等于失败。不能代其他请求释放预留 |
| 保护协议字段 | LD-03 按已定义映射投影锁因。LD-08、09 仅修正本次写卡载荷和镜像映射 | 日志缺项不决定业务锁因。不能批量改存量卡、扩大写集或代替产品切换 |

规则范围以 `--decision` 的可信分流为准。仅授权本卡设计、实现和验证，保留既有 T2、T3、共享文件及独立审核条件。实测差异必须显式暴露，禁止将 L2 记录填入 `approved_decision`、改写 Oracle 或宣称兼容。若变化超出规则或确需正式例外，按原批准流程处理。

### 如何记录并纠正选择

在部件目录运行，下面的任务和规则可替换为本任务的实际范围。对 `--task <编号> --focus contract` 中的 `report_checks`，在本任务 VERIFIED 报告逐项写标记、实际用例、观察结果与原始证据位置。例如 `[LD-01/missing]` 对应历史真缺行。每个标记后同一行写实测内容。工具核对来源和标记是否齐全，断言与回退有效性由独立审核重新验证。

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
2. 取证中使用 PLANNED，`commit` 为 null，`evidence` 写验证计划。实施后先提交代码和原始验证报告。报告写明验证记录号、任务号、规则号、授权版本、被测 SHA、命令、结果和未覆盖项。随后追加 VERIFIED，填入报告所在的完整提交号和相对部件的报告路径。报告须在 docs 或测试目录内，保留原文。核验提交归属、标识和文件，独立审核仍须重新核对其断言。运行上面最后四条命令，交付时为 admit 补齐实际 --report 参数。
3. 同一任务和规则的新记录用 `previous` 关联上条记录号，首次为 null。每次修订覆盖该组全部适用情形。被反例推翻时追加 REOPENED，撤回受影响完成声明，按版本反查其他使用方，补失败用例和修正记录。禁止覆盖原记录。升级规则须换版本，历史版本列入 `retired_versions`，重验后再交付。台账自动生成独立文档，不能编辑生成物替代登记。
4. T4 从实际差异反查漏记。默认标签省略列与回写旧值在顺序测试中可能相同，需在读取和提交之间并发改标。异常名称解码为空时，验证上层不会覆盖已有有效名。脚本不能证明风险无遗漏，不能代替独立审核、双端比较或验收。按实际交付抽查漏记率、误判纠正率、等待时间、例行咨询次数和未授权差异，可用另一个会话或工具复跑相同反例。

### 两项工程权限

- LD-27 仅复用已签收的 Card 组件。六张指定直接业务卡保留全部依赖，P4.3 两张仍先补各自 T2。撤回组件复审后恢复阻塞。不得据此宣称整卡、个性化锁、正式通知、公开接口或产品通过。
- LD-28 仅对合法领取的 T2 业务任务生效。每个新增用例向顶层 `legacy_test_claims` 追加一条，字段为 `task`、`stage`（T2）、`actor`、`source`（可核对的领取依据）、`path`（登记的四个部件相对路径之一）、`case`（Suite.Name）。在末尾命名空间关闭前连续追加独立 TEST 或 TEST_F，保持旧内容逐字节不变。仅在测试内部使用局部数据。复杂宏、静态对象和其他修改不能使用此例外。合入前由[独立审核](#ai-review)核对身份、隔离、旧断言及单跑与合跑结果。结构检查不能代替 C++ 语义审查。

`decision_register.governance.delegation` 定义授权版本、任务和上限。可信基线与候选必须一致。业务候选不得自行改规则、提高权限、扩展接口或用通用记录替代指定规则。GOV-13 指出风险记录与证据问题，GOV-14 指出越权追加。没有可信基线时拒绝模板授权。检查器的退出码 2 仍须按诊断处理。


<a id="ai-review"></a>

## 独立 AI 审核与默认动作

**默认放行。** 改动在任务授权内，符合有效架构围栏、仓库规范和行为契约，适用检查通过，任务状态与证据一致，并被独立 AI 会话接受后，开发人员直接推送 main，不等待架构师、维护人或其他人工审核。所有推送都要独立审核。领取、进度和纯文档变更只做轻量审核，核对实际涉及的字段、状态转换和范围。

**什么是独立。** 审核由一个全新的 AI 会话完成。它没有参与编写，没有收到编写会话的对话或自评，在干净检出里看差异、运行命令、构造反例。可以使用相同模型。原会话切换角色、派生会话、更换账号或邮箱、手写 PASS 都不算独立。台账和文档里的“维护人”“架构负责人”“复审人”等角色名只表示审核时的检查角度，不指定人。

**交付入口只有一个。** `deliver.py submit` 从远端 main 取得基线 B，形成干净候选 C，用 B 中的规则和脚本检查，按[审核底稿](#independent-review-prompt)启动独立会话，核对会话记录与结论，写入回执后快进推送。候选、环境变量和参数都不能另选基线。步骤见[领取说明](SIM_Developer_Task_Onboarding_Guide.md#delivery)。

**受保护改动逐项核对。** `task_board.py --check-changes --json` 列出改动涉及的原则、目标、内容摘要和必须说明的标记，审核会话对每项给出结论。被删除的行、关闭的缺口和追加的用例带编号，逐个写依据，每个缺口各写出真实用例。能证明没有放宽就接受，证明不了就退回，由编写会话恢复或修正后重新送审，不用请示。规则数据在 `decision_register.governance.ai_review`。

| 原则 | 要求 | 适用的改动 |
| --- | --- | --- |
| `TIGHTEN_ONLY` 只紧不松 | 规则和门禁可以加严。减少检查、缩小范围或降低标准一律退回。新规则不得把特定人员或账号设为必经步骤 | 开发规则文档、门禁脚本、门禁自测和测试配置 |
| `REQUIREMENT_KEPT` 要求不丢失 | 合约要求可以换任务承接。改写处点名承接任务，该任务在可信基线和候选中都有同样的原文 | 任务的 `behavior_contracts` |
| `PROTECTION_GROWS` 保护只增不减 | 可以增加受保护路径，已有路径的归属、检查角度和编辑限制不能减少或改弱 | `shared_file_ownership` |
| `SHARED_BOUNDARY` 共享文件守边界 | 改动属于 `editors` 允许的范围，没有越过 `approval` 写明的边界，影响面和登记的检查都已核实。只向已有源文件列表追加自己的文件是普通改动，不逐项核对 | 已登记的共享文件 |
| `TESTS_APPEND_ONLY` 测试只追加 | 旧用例一字不改，只可新增 `#include` 和末尾的用例。新用例单独运行和一起运行都通过 | LD-28 所列共享测试文件的追加 |
| `GAPS_CLOSED_BY_EVIDENCE` 缺口凭证据关闭 | 对应用例真实存在，在当前提交上通过，并能检出故意改错的代码 | 删除测试类 `open_items` 和 `missing_evidence` |
| `APPROVAL_SOURCE` 批准有来源 | 能打开架构负责人的原始结论，条款、日期和适用范围与原文一致 | 围栏异议登记为批准或否决 |
| `APPROVED_FENCE_CHANGE` 围栏按批准修改 | 可信基线中已有写明该文件的批准，规则变更单独提交，正例通过，负控仍能检出违规。批准中的 `paths` 只能是精确文件，来源须能打开 | 已批准的架构规则、开发规则或 GN 边界变更。Oracle、批准记录、Legacy 和本节始终是保留事项 |
| `INDEPENDENT_SESSION` 审核必须独立 | 见上文“什么是独立” | 以上全部，以及 T4 |

**保留事项。** 改变对外行为，切换生产写权，不可逆操作，正式批准记录、Oracle、批准差异和失败豁免清单，扩大任务可改范围，改变验收断言，修改架构规则，以及修改本节、审核底稿、`ai_review` 规则，和检查器、交付工具中 `ai-review:begin` 与 `ai-review:end` 之间的复核代码。独立审核不能放行这些改动。AI 遇到时也不停下：恢复可信基线中的内容，继续其他工作，需要改规则时[提出围栏异议](#fence-objection)。

**检查只跑一次，审核不重复全量。** 检查由可信基线中的 `deliver.py` 在干净检出里启动，除 `changes` 外使用候选中的脚本。检查所用的脚本、规则、自测、配置和测试框架与可信基线相同时，审核会话核对记录，不重跑全量，登记文件只新增内容也算相同。候选改了它们时，送审事实列出这些文件，用到它们的检查不能只凭退出码接受，须用可信基线的脚本或反例核对，必要时重跑全量。审核会话再自己运行与改动直接相关的内容、改坏实现的反例和随机抽查的一项。没有用检查脚本运行抽查项、抽查结果与记录不符、改坏的实现少于 3 处被发现，或重跑了全量却没有写明怀疑什么，结论都不能采用。改坏实现的部分，工具只核对位置各不相同、所填用例真实存在。直接相关的用例、TSan 和 ASan 是否运行，工具不核对，由审核会话负责。

**`main` 前进后审核结论何时沿用。** 审核期间 `main` 有新提交时，`deliver.py` 合并后按新内容补跑检查，并逐条核对：合并没有冲突，本次改动的内容、受保护改动和未解决的退回都没有变。新提交没有碰到本次改动的文件、这些文件直接或间接依赖和被依赖的源码、有关任务的台账与交付记录、规则文档、检查脚本、测试框架或构建文件。有关任务是本任务、本次改动改过其台账条目的任务，以及它们的前置任务。全部满足才沿用原结论，任何一条不满足或判断不了就重新审核。回执的 `reviewed` 写原审核的版本，`base` 和 `candidate` 写最终推送的版本。`deliver.py audit` 只凭历史重新核对这些条件。

**T4 就是这次独立审核。** 回执写入后，任务板据此推导 T4、完成范围和解锁任务，台账里不手工填写。回执和台账登记经过同样的行为证据检查：声明 T3、T4、COMPONENT 或 HOST 前，已登记的行为须双端通过，整卡完成须声明兼容并取得 `behavior_evidence.py admit` 结果。真机和产品证据不能用 Host 审核代替，缺少时如实列为未完成。

**退回以后。** 按退回理由修复、回归后重新送审。没有改动的候选不会换一个会话再审。不认同退回意见时，在交接记录写明依据和证据再送审。退回记录随领取保存在远端，领取到期、换检出或换人后仍然有效。本任务的下一个审核会话会看到，改过相同文件的其他任务也会看到，直到被接受的审核逐条核实并写入 main 上的回执。同样的改动换编号不会重新审核。

**能保证什么。** 工具核对会话记录的起点、输入、执行过的命令、被审版本和逐项结论，拒绝手填回执、候选改动规则后自我放行和审核后夹带改动。审核中途由人、其他会话或自动载入的指令给出的任何文字都会使审核无效。它不能判断审核说明在业务上是否正确，也挡不住有推送权限的人绕过工具直接推送。`deliver.py audit` 沿 main 历史找出没有回执的提交，但不能识别手工推送的伪造回执，会话记录只保存在审核所在的电脑上。手工启动审核会话时，附加的系统提示词也查不出来，决定抽查项的审核编号取自本机送审包，只按命令给出的方式启动，不加其他参数，也不连接编辑器。底稿中由候选决定的名称只接受固定格式，含说明文字的阶段、台账键、文件名、用例名或本机目录不送审。本机缓存中的检查结果、退回记录和脚本副本，以及远端领取引用，能被有权限的人直接改写，本工具只能在流程内保证它们完整。`ai_reviews` 是停用的自审记录，只保留历史。

<a id="independent-review-prompt"></a>

### 独立审核底稿

`deliver.py` 从可信基线读取下面的原文，附上任务、阶段、B、C、候选文件和检查结果后，作为新会话的唯一输入。底稿不含编写会话的说明。

```text
你是 MultiSIM 的独立 AI 审核会话，未参与本次编写。只根据可信基线、任务卡、有效规则和裁决、
设计、完整候选差异、源码及可重跑证据判断。不要接收编写会话的对话或自评，不修改交付候选。

核验任务和阶段是否允许，架构职责、依赖、写者、身份、资源和关闭语义是否符合现行围栏。
检查设计与实现一致性、实际改动范围、Legacy 已定义行为及已批准差异是否在授权范围内。
识别是否通过改断言、改检查器、改范围、改基线或虚填状态掩盖问题。
核实任务进度、剩余项和后续解锁是否真实。不得用个人设计偏好、可选优化或无关建议阻断合规提交。

送审事实中的检查由可信基线中的 deliver.py 在干净检出里启动。核对退出码、日志和报告的摘要是否对应 C。
检查所用的脚本、规则、自测、配置和测试框架与 B 相同时，不重跑全量，登记文件只新增内容也算相同。
C 改了它们时，送审事实会列出这些文件：用到它们的检查不能只凭退出码接受，用 B 的脚本或反例核对，必要时重跑全量。
把时间用在脚本做不到的判断上，并自己运行以下内容：
1. 与改动直接相关的用例和双端场景。
2. 改了生产代码时，在临时副本中自选至少 3 处改坏实现，确认用例能发现。发现不了就退回。
3. 涉及并发、资源或生命周期时，相关用例的 TSan 和 ASan。
4. 送审事实随机指定的一小项检查，核对记录是否真实。
自己得到的结果与记录不一致时，重跑对应的全量。对某项结果有具体怀疑时也可以重跑全量，在结论中写明怀疑什么。
纯状态和文档变更核验持有权、状态转换、依赖和引用，再做第 4 项。拿不准就退回。

输出 ACCEPT 或 RETURN，附任务、阶段、B、C、实际命令、结果及证据。
RETURN 必须指出阻断规则或正确性问题、位置、复现方式和最小修正建议。证据不足时指出具体缺项。
建议单列。不得代替架构负责人批准围栏变更。禁止自行推送。
```

<a id="fence-objection"></a>

### 围栏异议

代码写错就改代码。怀疑检查器误报时，用正常样本和负控证明，保持原规则语义。认为规则本身不合理时，即使有临时合规做法，也要当下在回复中用下面的格式提醒，并登记到台账 `fence_objections`。`task_board.py --task <任务> --objection-template` 生成登记模板，`task_board.py --objections` 列出全部异议。相同异议合并补证，不重复登记。

```text
【架构围栏异议｜待架构负责人确认】
任务、规则与出处：
冲突场景、复现依据和业务影响：
现行规则内可行方案及代价：
建议调整的具体条款、理由与备选方案：
影响的模块和任务、风险、验证与回退：
确认前继续做什么，暂停哪一部分：
需要架构负责人确认的具体选择：
```

有合规做法时按现行规则交付，异议保持待处理。没有合规做法时只暂停受影响的部分，写明解除条件，其余继续。架构负责人明确确认前，禁止修改或绕过围栏、增加例外、关闭负控、转移职责，也不能把普通开发者的同意当作批准。确认后在该条登记来源、日期、适用范围和允许修改的文件，先单独交付。它进入 main 后，规则变更再单独提交，补正反例并经独立审核生效。

<a id="delivery-record"></a>

### 设计、交接记录与回执

每项任务的交付记录放在 `docs/deliveries/<任务编号>/`，工程建设用 `ENG-<英文短名>`。

| 文件 | 谁写，写什么 |
| --- | --- |
| `design.json` | 编写会话在改生产代码前写。`task_board.py --task <任务> --design` 生成，`--check-design` 检查。卡片已有的内容只引用 |
| `NNN.json` | 编写会话随每次交付写。`deliver.py note` 生成，内容为阶段、完成项、用例、接入状态、剩余事项和下一动作 |
| `NNN.review.json` | 只由 `deliver.py submit` 写。绑定候选提交，含审核会话、命令、检查结果和结论 |

该目录不建子目录，只放上表文件和小写英文名的 `.md` 说明。编号依次递增。已有回执的 `NNN.json` 和回执只读，后续变化写入新的交接记录。最后一份若没有回执，由下一次交付接着写，不能跳过它编新号。

完成范围分开写。`COMPONENT` 表示组件已在 Host 验证但还没有接入，`HOST` 表示整卡的 Host 工作已完成，`wiring` 写明是否有生产代码使用它，`product` 在 Host 环境始终为 `NOT_RUN`。组件结果可以支持下游接入，下游不需要等整卡完成。确实依赖剩余项的任务写在该项的 `blocks` 中。

<a id="sources"></a>

## 1. 四类依据

| 类别 | 在哪里 | 能不能作为实现和验收依据 |
| --- | --- | --- |
| 正式批准 | `decision_register.formal_decisions`：CD-01～CD-04、CD-ROLE-01～03、AE-01～AE-04。每条指向批准原文，`approval.origin` 为 `LEGACY_RECORD` 表示原文没有写具名批准人，这里不补造 | 能，范围以 `scope_tasks` 和 `behavior_scope` 为限 |
| 登记事项 | `decision_register.items`（LD-xx）。`handling` 说明默认处理；`DECISION_REQUIRED` 仅暂停可信预授权之外的争议分支 | 只有 `resolution.outcome` 为 `APPROVED`、批准字段完整（批准文件须写到该编号）且已在可信基线中的，才能作为依据。`REJECTED`、`SUPERSEDED`、`WITHDRAWN` 不能引用 |
| 历史提案 | `decision_register.historical_proposals`：CD-05～CD-23，来自 `new_branch_for_task` 的文档，从未批准 | 不能。每条给出处置分类、对应的 LD 事项，已有规则覆盖的写明 `basis` |
| 规则与门禁 | `governance.protected_paths` 列出的规则文件、Oracle、批准清单、门禁脚本和门禁自测 | 是验收的尺子，改它要经[独立审核](#ai-review)，保留事项默认不改 |

历史分支上的提案文档仍可查看，但其中“裁决人：架构/业务负责人”一类文字不是批准记录。不要把这些提案批量导入 `formal_decisions` 或 `approved_compatibility_contracts.json`，检查器会拒绝（GOV-08、AUTH-02）。删除历史提案再以正式批准登记，两步都会被报出。

<a id="authority"></a>

## 2. 权限分级

以[预授权表](#delegation)判断谁能选择结果。共享头、公共 Fixture、GN 依赖、门禁及共用接口的改动由[独立审核](#ai-review)逐项核对。LD-28 只免去限定追加的事前许可。正式裁决、生产写权、降低验收标准和外部行为例外不在自主权限内。

AI 不得自批、伪造审批、扩大许可、删除断言、改变已批准行为或修改门禁规避问题。推断和未测试的结果不能作为兼容证据。

检查器只能核对结构：编号是否存在、状态是否矛盾、批准是否来自可信基线、授权字段是否被改。它不能判断一项提案在业务上对不对，也不能判断行为列得是否完整、`TARGET_CONTRACT` 或 `PRESERVE_LEGACY` 的归类是否成立。这些由[独立审核](#ai-review)逐项核对。`check-changes` 用退出码 2 列出需要核对的事项，不会显示为通过。

<a id="states"></a>

## 3. 状态与批准

| 状态 | 含义 |
| --- | --- |
| `EVIDENCE_NEEDED` | 技术取证中（`handling` 为 `NEEDS_TEST`） |
| `AWAITING_DECISION` | 尚无人工结论（`DECISION_REQUIRED` 且没有 `resolution`）。执行前查可信分流，仅未覆盖的争议保持原样，登记后继续其他工作 |
| `PRESERVE_LEGACY` | 默认保留 Legacy，偏离须先裁决 |
| `COVERED` | 已有 Target 契约、现行规则或正式裁决覆盖（`handling` 为 `TARGET_CONTRACT`），不需要新裁决 |
| `APPROVED` | 已批准 |
| `REJECTED` / `SUPERSEDED` / `WITHDRAWN` | 已否决、被取代、已撤回，不能再引用 |
| `NOT_APPROVED` | 历史提案，从未批准 |

审批、实施和验证分开记录：审批看 `decision_register`，实施看任务的 `stage_status`，验证看 `compatibility_evidence`。一项裁决被批准不等于已经实现，更不等于已经验证。

批准写在 `resolution` 中，字段为 `outcome`、`decision`、`tasks`、`behavior_scope`、`supersedes` 和 `approval`。`approval` 需要 `record`（仓内存在、且原文写到该编号的批准文件）、`approved_on`（YYYY-MM-DD）、`baseline`（提交号）和 `approver_role`。`approver_role` 不能是 AI、模型、机器人或自动化账号。登记事项的 `tasks` 属于批准内容：批准后再给事项加任务，批准即失效，要重新评审。

[第一批技术依据](SIM_Architecture_Decision_Record_Batch_01.md#index)描述可选方案。只有正式审批才由责任人填写确认区与 resolution。不能把技术建议、预授权、原始 handling 分类或 AI 风险记录互相替代。

**可信基线。** 新增或修改的批准只有在可信基线中已经存在时才生效。可信基线是当前提交与 `origin/main` 的合并基点。`--base` 和环境变量 `SIM_GOVERNANCE_TRUSTED_BASE` 只能重复这个提交，不能指定候选提交自己，也不能选更旧的 main。`origin/main` 不可用时，检查返回 2（AUTH-07）。`deliver.py` 要求它等于远端 main 的最新提交。可信基线中已批准事项的批准原文被修改，按 AUTH-01 交人审。待审提交自己写入的 `APPROVED`、批准人或批准文件只是提案：`--check-changes` 返回 2，`admit` 把它列为“批准记录不在可信基线中，尚未生效”。关闭一个待裁决事项（写入 `REJECTED`、`WITHDRAWN` 等）同样需要评审，`admit` 在它进入可信基线前继续按待裁决处理。

**检查器自身。** `--check-changes` 运行可信基线中的检查器，候选提交对检查器、门禁或治理规则的修改不会影响本次结论，只会被报为 AUTH-05、AUTH-06。可信基线里还没有检查器时，才用候选版本检查，并报 AUTH-06 说明这一点。

**阶段规则。** 任务有未被预授权覆盖的未裁决事项且其 `blocked_stages` 含 T3 或 T4 时，该阶段不能记为完成。以 `AWAIT`、`NOT_STARTED`、`NOT_RUN`、`PARTIAL`、`READY_FOR`、`BLOCKED`、`SOURCE_AUDIT`、`BASELINE_CAPTURED`、`IN_PROGRESS`、`PLANNED`、`PENDING`、`DRAFT`、`TODO`、`WIP` 开头的值表示未完成；但值里同时出现 `DONE`、`PASS`、`VERIFIED`、`COMPLETE`、`IMPLEMENTED`、`ACCEPTED`、`FIXED` 时按已完成处理。确实只完成了其他分支的，在 `admission.decision_exclusions` 写明未做的分支。文字规则只能识别常见写法（英文状态词和“已实现”“全部通过”等），所以任务有阻塞 T3、T4 的待裁决事项时，其 T3、T4、`claim_notes` 和 `admission` 的任何修改都由 `--check-changes` 报 AUTH-04，交人阅读。

<a id="commands"></a>

## 4. 命令

在 `telephony_core_service/` 下运行。

| 命令 | 用途 | 退出码 |
| --- | --- | --- |
| `python3 -B services/multisim/test/scripts/task_board.py --check` | 台账整体一致性，已包含裁决一致性 | 0 通过，1 有问题 |
| `python3 -B services/multisim/test/scripts/task_board.py --task <任务> [--prompt]` | 任务卡，“裁决与权限”一节列出适用的正式批准、暂停的分支和裁决前允许、禁止的事 | 0；任务不存在为 1 |
| `python3 -B services/multisim/test/scripts/task_board.py --decision <编号>` | 一项裁决的状态、是否已在可信基线中生效、阻塞范围、方案、建议和相关历史提案。编号大小写不限 | 0；编号不存在为 1 |
| `python3 -B services/multisim/test/scripts/task_board.py --check-decisions [--json]` | 裁决、批准和任务状态之间的矛盾 | 0 通过，1 违规 |
| `python3 -B services/multisim/test/scripts/task_board.py --check-decisions --replay <台账>` | 用当前检查器回放历史台账，旧交付不继承后来的预授权 | 同上 |
| `python3 -B services/multisim/test/scripts/task_board.py --check-changes [--base <提交>] [--json]` | 相对可信基线的授权变化：批准、登记事项、范围、验收标准、开放缺口、规则文件、门禁和治理规则 | 0 无授权变化，1 违规，2 有事项要独立审核逐项核对、属于保留事项或缺可信基线 |
| `python3 -B services/multisim/test/scripts/behavior_evidence.py admit --task <任务> [--base <提交>] --report …` | 任务交付准入，已包含该任务的待裁决事项和未生效的批准 | 0 可交付，1 违规，2 未就绪；任务不存在为 1 |

`--replay` 只能与 `--check-decisions` 一起用，`--base` 只能与 `--check-changes` 一起用，`--json` 只用于这两个检查，`--prompt` 只能与 `--task` 一起用；组合错误时命令以 2 退出并说明原因。

合法的待裁决事项不会让 `--check` 或 `--check-decisions` 失败，只会让受影响任务的 `admit` 返回 2。其他任务和同一任务的其他分支照常开发。

正常交付也常让 `--check-changes` 返回 2：只要改了门禁配置（如 `behavior_mutations.json`）、门禁自测或任务的验收字段，就需要[独立审核](#ai-review)逐项核对。返回 2 不是失败，`deliver.py submit` 会把这些事项交给审核会话。接受并推送后，这些变化随之进入可信基线。

`--json` 输出格式为 `decision_governance/1`，包含 `status`（PASS、FAIL、NEEDS_INDEPENDENT_REVIEW、NEEDS_HUMAN。NEEDS_HUMAN 表示含保留事项，按默认动作恢复后继续）、`exit_code`、`findings`，`--check-changes` 另有 `base` 和 `base_source`（基线是怎么选出的）。`admit` 输出 `trusted_base`，`waiting_for` 给出每个未就绪项由谁处理：`EVIDENCE_NEEDED`（AI 补证据）、`CLEAN_CHECKOUT`（提交或撤销工作区改动）、`HUMAN_DECISION`（具名角色裁决）、`MAINTAINER_REVIEW`、`PRODUCT_DEVICE`（产品与真机）。

<a id="diagnostics"></a>

## 5. 读懂诊断

每条发现包含：规则编号、分类、中文标题、任务、裁决编号、文件和字段、当前值、期望值、可信依据、AI 能否自行修正、人工角色、处理步骤和重新验证命令（在 `telephony_core_service/` 下运行）。

“谁处理”一列的角色名表示检查角度。带 `review` 的事项由独立会话核对，其余按[默认动作](#ai-review)处理，不等待。

| 分类 | 谁处理 | 规则 |
| --- | --- | --- |
| `AI_FIXABLE` | AI 直接修正后复跑 | GOV-01 编号不存在，GOV-02 引用历史提案，GOV-03 引用已否决的裁决，GOV-11 登记字段不一致或格式错误，GOV-12 生产代码引用未批准裁决，GOV-16 编写会话写入自审记录 |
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
| Legacy 行为本身是缺陷（越界、未定义行为、崩溃），且只有一种合理的确定结果 | 不改 Legacy 生产代码。先核对预授权，未覆盖时在 `decision_register` 登记为 `TARGET_CONTRACT` 并写明依据（如 AGENTS.md 禁止复制未定义行为）。已在预授权内时只追加风险记录。新增 `TARGET_CONTRACT` 或 `PRESERVE_LEGACY` 条目会被 `--check-changes` 报为 AUTH-03。默认不新增归类，登记提案并保持 Legacy 已定义行为 |
| Legacy 未定义或外部结果有多解，且契约和预授权均未覆盖 | 隔离该分支，继续其余工作。起草 `DECISION_REQUIRED` 条目：现象、证据、方案、影响、建议、裁决人、阻塞范围 |
| 可信规则未覆盖的返回值、通知、写入顺序、原子性或生命周期契约变化 | 保持 Legacy 已定义行为并继续。想改变时登记提案，不等待 |
| 需要改合约文字、共享归属、规则或门禁，且没有放宽要求 | 经[独立审核](#ai-review)核对。证明不了就恢复原样 |
| 需要扩大可改文件或放宽验收标准 | 不扩大、不放宽。越界部分登记给拥有该路径的任务，继续本任务其余部分 |
| 需要改门禁、Oracle 或白名单才能变绿 | 不改。先查是不是 Target 错了 |
| 认为架构规则不合理 | 立即按[围栏异议](#fence-objection)提醒，确认前按现行规则继续 |

### T2、T3 和 T4 的提交证据

业务迁移任务首次声明 T3 完成时，包括交接记录的 `scope` 写 `COMPONENT` 或 `HOST` 时，在台账更新 `stage_status.T3`，并在 `admission.stage_evidence` 登记完整的 `t2_commit` 和 `t3_commit`。T2 提交应先记录本任务的刻画结果，T3 被测提交应在其后。可信基线上已有的 T2 证据可以复用。变更检查按可信任务范围核对 T2 中的生产改动，以及当前候选与 T3 版本的源码和测试差异。

T4 不登记在台账中。[独立审核](#ai-review)接受后，`deliver.py submit` 写入绑定候选提交的回执，任务板据此推导 T4。`--check-changes` 从可信基线加载规则，核对阶段顺序和各提交的内容，手工填写的 T4 或整卡完成状态报 GOV-15。已在可信基线完成的 T3 不用重写历史 T2 提交。人员身份和正式批准仍按原流程核实。

<a id="example-name-write"></a>

## 7. 示例一　名称写入与身份边界（P1.1-T02）

1. 用 `--task P1.1-T02 --brief` 核实 T2 和实现范围。分别查 LD-01（名称）、LD-32（号码）与 LD-33（身份未读），三条风险记录不可互相替代。
2. 先复现 Legacy 的 `MultiSimController::SetShowName`。连续 ID 的正常写入通知一次，Provider 拒绝时不通知。稀疏 ID 超过历史行数时，旧代码在写库及 Current 后访问历史下标，报越界且不通知。命令为 `python3 -B services/multisim/test/scripts/test.py run --backend legacy --target sim_primary_slot_real_test --filter "LegacyAccountCompatibility.NameWrite*"`。
3. 按 LD-01 将两个场景分开。两视图均能按身份命中时，Target 成功并通知，记录与旧端的差异。历史真缺行保留部分效果、错误和零通知。验证拒写、邻槽及重试。身份未读的占位行按 LD-33 处理，不能从未初始化值推导正确结果。
4. 旧报告的 `DECISION_OPEN` 只记录当时的证据状态。可信分流生效后，`admit` 将缺项列为 `EVIDENCE_NEEDED`。补齐真实 Target 入口、双端与变体报告、逐项反例和独立审核前不得声明通过。若确有差异，保留失败结果并走正式兼容例外审核。

<a id="example-number-decode"></a>

## 8. 示例二：CPHS 名称遇到 FF 填充（P2.4-T01）

1. **领取。** 本例取自该任务首次开放时。`task_board.py --task P2.4-T01` 显示开放范围是 CPHS 七位解码（`admission.t3_open_scope`）。LD-34 只覆盖列出的四类未定义输入，不扩大本阶段范围。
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

`compatibility_evidence` 的 `target_trigger` 按文件名和函数名识别 Target 是否已有实现。命名差得太远时可能漏掉，所以领取任务后先核对这些模式。登记为 `TARGET_NOT_IMPLEMENTED` 的行，一旦匹配到源码就要求双端跑通。调整模式须在 `trigger_changes` 写明理由（空白理由无效），`--check-changes` 把它报为 AUTH-04。默认恢复原模式；被删除的模式若仍能匹配到 Target 源码，任何理由都不能放行。识别不到的实现由审查清单的“入口”一项兜底。

<a id="remote-boundary"></a>

## 11. 本地检查与远端门禁

当前 main 没有分支保护和必需检查，以上命令都在本地运行。本地检查能拒绝台账内的矛盾和自批准，但不能阻止有人跳过检查直接推送，`deliver.py audit` 只能事后列出这类提交。在本地改写 `origin/main` 的引用也能改变默认基线，所以 `deliver.py` 每次先从远端取得 main，并在推送前再次核对。CI 接入时在可信环境中直接运行基线版本的检查器：

```bash
BASE=$(git merge-base HEAD origin/<目标分支>)
git show $BASE:telephony_core_service/services/multisim/test/scripts/decision_governance.py > /tmp/gov.py
SIM_GOVERNANCE_REPO=<检出目录> SIM_GOVERNANCE_TRUSTED_BASE=$BASE python3 -I /tmp/gov.py check-changes --json
```

把退出码 1 映射为失败，2 按 `status` 区分：NEEDS_INDEPENDENT_REVIEW 由独立会话核对，NEEDS_HUMAN 恢复保留事项后重跑。分支保护和必需检查属于后续自动化门禁专项。
