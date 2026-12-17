# MultiSIM 增量业务兼容性测试防护网验收报告

结论：`MULTISIM_INCREMENTAL_BEHAVIOR_GUARDRAIL_READY`，含第 13、14 节所列限制和待裁决事项。本次建设的是测试能力，不代表任何业务任务已完成，也不代表产品环境已验证。

## 1. 背景和目标

此前的审查发现，一条开发分支在测试全绿的情况下带着多处与 Legacy 不同的行为，例如号码带 FF 填充时返回空、拔卡后仍查到旧账户。原因是当时的用例只验证 Target 自己的预期，没有拿真实 Legacy 的结果来比。

本次把“与 Legacy 一致”变成可以执行和拒绝的检查：先用真实 Legacy 固定旧行为，再让 Target 走同一组输入；同时证明这些测试确实能抓到已知错误。

## 2. 代码基线

| 项目 | 提交 |
| --- | --- |
| 起始基线（main） | `68d3824097b15f6265f06521cf726e0571862a37` |
| 验收候选（代码、测试和指导） | `3e2703c0097575dc7204c81508f56f60b10cb576` |
| 历史错误实现（只读） | `a9bef03500fe3881f7e20c3ae3e29ec3d9f541a8`，来自 `new_branch_for_task` |

候选之后的提交只更新证据记录、台账中的证据状态和提交号，以及文档：本报告、变化报告、归档索引和开发指导中换种子运行的说明。代码、测试、配置和脚本与候选相同。

## 3. 原有能力和缺口

原工程已有 Legacy 和 Target 两套独立进程、双端比较、Oracle、Target 流程追溯和两项受控变异，这些全部保留并复用。缺口如下：

| 缺口 | 为什么会漏掉缺陷 |
| --- | --- |
| 双端比较只认识固定字段 | 纯函数的大量输入和多步操作的中间状态没有统一的记录格式 |
| 纯函数没有双端差分 | 号码、名称和 TLV 的坏输入只能靠手写预期 |
| 有状态用例多看内部状态 | 只看 Binding 已清空，发现不了对外查询仍返回旧账户 |
| 已知错误没有转成可重跑的样本 | 测试全绿时，无从知道它能不能抓到这些错误 |
| “兼容”只是台账里的文字 | 没有执行记录也能写，没有检查会拒绝 |
| 失败报告只有断言文本 | 开发人员和 AI 要自己拼出输入、入口和复现命令 |

## 4. 建设方案

在现有入口、能力表和比较器上扩展，没有新建测试框架。

1. 共享场景逐行记录输入、状态标记和输出，`compare_backends.py` 逐行比较两端。每行标明“已定义”“可达性未证明”或“待裁决”。后两类出现差异时结果为 `BLOCKED`，不算通过。
2. `test.py replay` 在隔离目录检出历史提交，用真实的 Legacy 和当时的 Target 重现已知错误。
3. `test.py mutation` 在隔离副本中逐个套用错误改法，要求指定用例在指定断言失败，恢复后再次通过。
4. 任务 JSON 为每个行为登记证据，`behavior_evidence.py` 核对入口、场景、执行结果、提交和裁决，并已并入 `test.py integrity`。
5. 双端运行输出 `diagnosis.json`，供开发人员和 AI 直接使用。

## 5. 新增和复用的能力

| 能力 | 位置（相对 `services/multisim/test/`） |
| --- | --- |
| 逐行行为记录、固定种子输入和输入集合校验 | `cases/shared/behavior_trace.h` |
| 号码、名称、PLMN 和 TLV 差分场景 | `cases/shared/codec_compatibility_scenario.h` |
| 拔卡、换卡、有卡判断和名称写入场景 | `cases/shared/account_compatibility_scenario.h` |
| 状态发布、账户回调和 Stop 场景 | `cases/shared/output_compatibility_scenario.h` |
| Legacy 真实入口的接线 | `cases/internal/codec_compatibility_test.cpp`、`cases/internal/account_compatibility_test.cpp`、`cases/output_compatibility_test.cpp` |
| Target 真实账户服务的接线 | `cases/target/account/compatibility/` |
| 历史错误实现的接线，不进当前构建 | `cases/historical/` |
| 缺陷和错误改法清单 | `config/historical_defects.json`、`config/behavior_mutations.json` |
| 逐行比较、回放与变异、证据检查、失败诊断 | `scripts/behavior_trace.py`、`behavior_guardrail.py`、`behavior_evidence.py`、`behavior_diagnosis.py` |

复用：两个后端的 Host 程序、能力表、比较器、Target 流程目录、测试源表生成、`test.py` 入口和现有门禁。

## 6. 历史缺陷检出结果

全部在隔离目录执行，两端都是真实生产代码。历史提交没有合入，也没有新建分支。

| 历史缺陷 | Legacy 基线 | RED 检出 | GREEN 验证 | 正式持续看护 | 剩余限制 |
| --- | --- | --- | --- | --- | --- |
| 号码 FF 填充（F-07、F-15） | `LegacyCodecCompatibility.NumberDecode` 通过 | 已检出。同一输入，Legacy 为 `0816802858353910`，Target 为空 | 等 P2.4-T01 实现 Target | Legacy 用例、错误改法、实现触发检查 | 编码方向没有用例 |
| 名称内嵌 U+0000（F-08） | `LegacyCodecCompatibility.NameDecode` 通过 | 已检出，80、81、82 三种前缀共 4 行 | 等 P2.4-T01 | 同上 | 非零偏移的输入没有找到生产调用，标为可达性未证明 |
| TLV 非法十六进制（F-09） | `LegacyCodecCompatibility.PlmnTlvDecode` 通过 | 检出事实差异 3 行，不计为违约 | 等 P2.4-T02 | 合法、截断和结束标签输入由同一用例看护 | 没有证据表明卡数据会带非法字符。ASN.1 没有用例 |
| 拔卡后仍返回旧账户（F-03、F-06） | `LegacyAccountCompatibility.RemovalReplacementAndReload` 通过 | 已检出。Legacy 查不到卡，Target 仍返回槽位 1，重载后依旧 | 等 P1.1-T01 | Legacy 用例、两种错误改法、实现触发检查 | 未覆盖 eSIM 占位行和重载中途查询 |
| 同槽换卡返回旧卡（F-03） | 同上 | 已检出。槽位查询仍是第一张卡，激活列表同时有两张 | 等 P1.1-T01 | 同上 | 同上 |
| 用槽位装配代替有卡（F-05） | `LegacyAccountCompatibility.PresenceFollowsThePhysicalCard` 通过 | 已检出。空槽位 Legacy 为无卡，Target 为有卡 | 等 P1.1-T01 | Legacy 用例、错误改法、实现触发检查 | `HasVerifiedCard` 与物理有卡不是同一判断，Target 用哪个事实需要设计确认 |
| 名称已写库但内存未更新（F-04） | `LegacyAccountCompatibility.ConfirmedNameWriteWithoutHistoricalEntry` 通过 | 检出事实差异 3 行，登记为待裁决 | 待 LD-01。两个视图都有账户的同类场景，main 双端已通过 | 可裁决部分由双端场景 `SIM-ACCOUNT-METADATA-EFFECTS` 看护 | LD-01 未裁决前不判定对错 |
| 状态登记失败后不补发（F-11） | `SimTest.StatePublicationRetriesOnlyAFailedRegistryUpdate` 通过 | 已检出。Legacy 补发 1 次，Target 为 0 | 等 P6.4-T01 | Legacy 用例、错误改法、实现触发检查 | 未覆盖重连排队和双槽交错 |
| Stop 后仍通知回调（F-11 的一部分） | `LegacyAccountCompatibility.AccountCallbacksFollowRegistrationAndStop` 通过。停止后接收者仍存活，并拒绝迟到的卡状态上报 | 不计为检出。历史的回调注册表没有停止入口，也没有生产调用方，原先的差异由测试适配层造成，已撤销 | 等 P6.4-T01 | Legacy 用例、错误改法 `BV-STOP-KEEPS-EVENTS`、实现触发检查 | 使用本地回调和受控死亡通知，没有真实 Binder |
| Stop 与读取的竞争（F-22） | 不适用，属于 Target 生命周期契约 | 不作判定 | main 的 Stop 准入由错误改法 `BV-STOP-ADMITS-NEW-CALLS` 看护 | 现有 Target 生命周期用例 | main 约定只读查询由调用方持有句柄。历史分支想改成另一种方式，没有批准依据，登记为待裁决 |

## 7. RED、GREEN 和 GUARD

**RED。** 八项历史缺陷全部得到可执行的检出证据，其中六项是已定义行为的不一致，两项只记录事实差异。

**GREEN。** main 已有双端实现的名称写入场景通过。其余九个场景的 Target 尚未实现，没有用测试代码冒充，状态为 `TARGET_NOT_IMPLEMENTED` 或 `DECISION_OPEN`。

**GUARD。** 17 个错误改法（Legacy 侧 12 个，Target 侧 5 个）全部在指定用例的指定业务断言失败，去掉改法后全部恢复通过。Target 侧覆盖只写库、拒绝当成功、旧会话、旧 Binding 和 Stop 后继续接纳。

变异还反过来发现了测试自身的弱点，都已修正：

- 原来的 FF 结束标签输入后面跟着不合法的长度，把 FF 当成普通标签也能通过。已补一行能区分两者的输入。
- “旧 Binding 仍被接受”和“Stop 后仍接纳调用”起初指向了看护不到它们的用例。改为由全量 Target 用例中真正失败的断言看护。
- Stop 和名称截断各有两道独立拦截，只去掉一道时结果不变。变体改为针对最终起作用的那一道。

## 8. 任务兼容性准入

任务 JSON 的 `compatibility_evidence` 共 10 行，覆盖 P2.4-T01、P2.4-T02、P1.1-T01、P1.1-T02 和 P6.4-T01。检查器会拒绝下列情况，每一种都有反例自检：

1. 声明兼容但没有 Legacy 用例或执行记录。
2. 只有 Target 结果却登记双端通过。
3. 入口或用例在源码中不存在。
4. 场景没有登记，或场景没有任务认领。
5. 必需行为没有证据行。
6. Target 未实现却登记通过，以及实现出现后仍登记未实现。
7. 执行结果为失败却登记通过。
8. 用未批准的裁决当作正式差异。
9. 证据提交与执行记录不符，或不在当前历史中。
10. 没有执行、没有跑变体、工作区不干净或还有未闭合的 T3 缺项，却申请任务准入。
11. 行为没有通过就把任务推进到已实现、已审查或已验收。
12. 错误改法不属于该场景，或没有被检出的执行记录。
13. 用例没有留下逐行记录，或没有使用登记的输入集合。
14. 已交付的行为被删除，或声明类型、场景、触发条件、变体被改弱，或任务退回迁移清单。
15. 引用与本任务无关的裁决。

其余 62 个已有任务列入迁移清单，不补造记录。清单只减不增，任务状态相对基线有推进时必须先补证据。

检查器不能判断行为列得是否完整、断言是否足够，也识别不了手工伪造的报告，所以审查人要在同一提交上抽查重跑。每行的 `human_review` 写明要由人确认的问题。

## 9. 正反例自检

自检用例在 `cases/internal/infrastructure/test_behavior_guardrail.py`，由 `test.py technical` 每次执行。表中“实跑”指在候选提交上用真实代码执行。

| 编号 | 要证明的事 | 怎样证明 | 结果 |
| --- | --- | --- | --- |
| G01 | 两端一致时通过 | 自检，实跑 `SIM-ACCOUNT-METADATA-EFFECTS` | PASS |
| G02 | 两端不同时失败，并给出输入和首个差异 | 自检，历史回放 | PASS |
| G03 | 没有 Legacy 结果的兼容声明被拒 | 自检 | PASS |
| G04 | 无效入口、用例和场景被拒 | 自检 | PASS |
| G05 | Target 未实现却登记通过被拒 | 自检 | PASS |
| G06 | 未批准的差异被拒，待裁决不算通过 | 自检，`CD-05` 和 `LD-01` 都被拒 | PASS |
| G07 | 用旧提交的证据冒充当前结果被拒 | 自检 | PASS |
| G08 | 号码 FF 填充错误被检出 | 实跑，历史实现 `HD-NUMBER-FF-PADDING` 和变体 `BV-NUMBER-FF-EMPTY` | PASS |
| G09 | 拔卡后返回旧账户被检出 | 实跑，`HD-ACCOUNT-REMOVAL` 和 `BV-REMOVAL-KEEPS-CACHE` | PASS |
| G10 | 用槽位装配代替有卡被检出 | 实跑，`HD-CARD-PRESENCE` 和 `BV-PRESENCE-FROM-ASSEMBLY` | PASS |
| G11 | 只写库不更新内存被检出 | 实跑，`BV-NAME-STORED-ONLY`（Target）和 `BV-NAME-STORED-ONLY-LEGACY`。历史实现涉及 LD-01，只记事实差异 | PASS，LD-01 分支 BLOCKED |
| G12 | 固定种子可重现 | 编解码场景用默认种子各跑两次，输入和输出逐行相同。另用种子 12345、每场景 2000 组跑过一轮 | PASS |
| G13 | 编译失败和崩溃不算检出 | 自检 | PASS |
| G14 | 去掉错误改法后恢复通过 | 实跑，全部变体恢复后重跑 | PASS，17 个全部恢复 |
| G15 | main 原有测试不退化 | 与起始基线逐用例比较，见第 10 节 | PASS |

## 10. 全量回归结果

全部在干净检出的候选提交上执行。起始基线的数字取自同一台机器上对起始提交的执行。

| 项目 | 起始基线 | 候选 | 说明 |
| --- | --- | --- | --- |
| Legacy 全量 | 187 PASS | 197 PASS | 新增 10 个，原有用例无删减，结果无变化 |
| Target 全量 | 354 PASS | 355 PASS | 新增 1 个，含独立共享库和替换 Host |
| 双端全量 | 535 PASS | 546 PASS | Legacy 197 加 Target 349，比较结果 PASS |
| 双端场景 | 26 个 | 27 个 | 批准差异 1 项不变，Oracle 差异 0，待裁决差异 0 |
| 已登记场景 | 28 行 | 38 行 | 只增不减 |
| 原有两项状态变异 | PASS | PASS | 结果不变 |
| 行为变异 | 无 | 17/17 检出 | 约 66 分钟 |
| 历史回放 | 无 | 8/8 检出 | 其中 2 项只记事实差异 |
| 框架自检 | 211 项 PASS | 244 项 PASS | 新增 33 项 |
| 完整性、架构、迁移等价、设备静态检查、文档引用 | PASS | PASS | 含 C++ 命名、测试命名、流程目录和任务视图 |
| ASan | 未取基线 | 355 PASS | 泄漏检查为 ASan 在 Linux 上的默认行为，未另行配置。只覆盖 Target |
| TSan | 未取基线 | 355 PASS | 只覆盖 Target |
| UBSan | NOT_RUN | NOT_RUN | 现有 Host 构建没有这项配置 |
| 产品构建、真实 Provider、Binder、RIL 和设备 | NOT_RUN | NOT_RUN | 本机没有环境，原有门禁不变 |

并发方面沿用现有 Target 受控协议用例，没有新增 Legacy 并发用例。

## 11. 生产代码和架构边界

- 起始基线到候选，`services/sim`、`services/multisim` 的生产代码，以及 `utils`、`interfaces`、`frameworks` 均无改动。
- 已有测试用例、批准差异清单和 Oracle 数据没有改动。`new_branch_for_task` 仍为 `3fab214088babb591a1528a6a8b104fdecccb149`。
- 门禁有一处放宽，影响有限：共享场景的头文件检查现在允许引用同目录的共享头文件，以及标准库头文件 `cstdlib`、`optional` 和 `utility`。同目录头文件要通过同样的检查，所以仍不能间接引入实现，反例自检覆盖了这一点。其余门禁只增不减。
- 错误改法只存在于隔离副本，没有进入任何提交。

## 12. 开发人员怎样使用

从[兼容测试的最短路径](../../SIM_Test_Engineering_Developer_Guide.md#behavior-guardrail)开始，里面有号码解码和拔卡换卡两个完整样例。领取任务后运行 `task_board.py --task <任务编号>`，“兼容测试”一段列出 Legacy 入口、要观测的行为、已知反例、命令和待补证据。新机器的依赖准备步骤已在[环境准备](../../SIM_Test_Engineering_Developer_Guide.md#test-running)中给出，并在空目录实际执行过。

## 13. 仍然存在的限制

- 九个场景还没有 Target 结果，相关任务不能声明兼容。
- 触发条件按文件名和函数名匹配。用历史实现的全部源码验证过能触发，但命名差得很远的新实现仍可能漏掉，领取任务时要核对。
- 受检入口或共享场景在取证后改动时，`check` 只提示重跑，不判失败。`all` 每次重跑双端场景，但不重跑行为变体。任务完成前由 `admit` 要求当前源码的双端和变体报告。
- 删除和改弱声明的检查以 `origin/main` 为基准。HEAD 已经交付时改与上一个提交比较，更早的删除发现不了。本次首次推送前，基准里还没有证据行。
- `retired_behaviors` 和 `trigger_changes` 里的理由由审查人核对，检查器只确认裁决编号已批准、理由不为空。任务的 `sim_ids` 确需删减时，要先修改检查器。
- T3 写成“部分实现”时，只要求该任务至少有一个行为双端通过，文字范围由审查人核对。
- 已批准的差异不能直接用于逐行场景，第一次用到时要由框架维护人补上单独的 Target 期望值。
- 几个历史组件（解绑、有卡判断、状态发布）在历史提交中没有生产调用方。缺陷在组件本身，调用顺序由测试驱动给出。
- 证据只覆盖 Linux Host。真实 Provider、Binder、RIL、设备和产品构建均未执行。
- 变异每次要重新链接，Legacy 侧每个约 3.5 分钟。建议只在改动相关行为时运行对应变体，合入前再跑全部。
- 回放依赖历史分支上的提交。该分支被删除后，需要从保留的提交或镜像取回。
- 已有的 62 个任务仍按旧方式登记，要随各任务推进逐步迁移。
- 发现一处 Target 缺口：发现账户时的默认标签由调用方提供，而当前生产代码没有调用方提供，所以数据库标签列与 Legacy 不同。已写入 P1.1-T01 的待补证据，没有改动生产代码。

## 14. 待裁决和后续任务

| 事项 | 由谁决定 | 影响 |
| --- | --- | --- |
| LD-01：写库成功但 Historical 缺该账户时，返回什么、是否通知 | 架构负责人与业务负责人 | P1.1-T02 的对应分支 |
| Target 账户查询使用物理有卡还是身份已验证 | 架构负责人 | P1.1-T01 的有卡判断 |
| Stop 期间的只读查询由调用方持有句柄，还是由模块登记 | 架构负责人 | P6.x 生命周期。当前以 main 已有约定为准 |
| 非法十六进制 TLV、非零偏移 UCS 是否可达 | Card Owner | P2.4 相关行的状态 |
| 历史分支自写的 CD-05～CD-23 | 架构负责人 | 全部未批准，检查器不接受 |

后续的任务约束、CI 和 PR 准入可以直接使用这些入口，退出码统一为 0 通过、1 失败、2 缺证据或待裁决：

| 用途 | 命令 | 输出 |
| --- | --- | --- |
| 台账一致性 | `behavior_evidence.py check`，已并入 `test.py integrity` | 文本 |
| 任务准入 | `behavior_evidence.py admit --task <编号> --report <result.json>` | `behavior_admission/1` JSON |
| 双端比较和诊断 | `test.py run --backend both --filter <场景>` | `diagnosis.json`，`behavior_diagnosis/1` |
| 历史缺陷回放 | `test.py replay` | `behavior_guardrail/1` JSON |
| 错误改法 | `test.py mutation` | `behavior_guardrail/1` JSON |

## 15. 最终验收结论

测试防护能力已经可用：

- 六项契约明确的历史缺陷全部能被真实双端执行检出，另外两项只记录事实差异。
- 17 个错误改法全部被业务断言抓到。
- 不实的兼容声明会被门禁拒绝。
- 原有测试没有退化，生产代码没有改动。

本结论不表示业务迁移、架构裁决或产品验证已经完成。相关任务目前都不能声明兼容 Legacy，`admit` 对 P1.1-T02 和 P2.4-T01 实际返回 2。

独立反审由未参与实现的审查代理完成，共三轮。第一轮指出 10 项必须修改，包括一项由测试适配层造成的假缺陷和多种绕过登记的写法。第二轮指出 3 项，第三轮指出 1 项。前两轮的问题在下一轮复核中确认解决，最后一项修正后，已在干净检出上确认推送后状态通过。反审不替代具名人员评审和真实开发人员的试用。
