# SIM 多卡迁移本轮变化报告

2026-12-18，归档[第一批裁决依据](../../SIM_Architecture_Decision_Record_Batch_01.md#index)，补充任务取证、设计边界和验收场景。仅凭设计稿不能改变准入、依赖、共享权限或产品验收。

2026-12-17，架构裁决收口与 AI 决策权限治理。未改 Legacy 和 Target 生产代码，未改 Oracle、批准清单和已有断言，任务状态、依赖和许可范围不变。

- `decision_register` 新增以下内容：
  - 正式批准索引：CD-01～CD-04、CD-ROLE-01～03、AE-01～AE-04。原文没有批准人的，不补写。
  - 历史提案 CD-05～CD-23：全部未批准，逐条给出处置。
  - 治理规则和每项事项的阻塞阶段。
  - LD-29～LD-34：默认标签、有卡判断、Legacy 启动越界、号码与激活写入越界、占位行 simId 未初始化、卡内编码字段的未定义输入。
  - LD-01 拆成 A1、A2，补充 Host 实测和三个方案，仍待裁决。
- `task_board.py` 新增 `--decision`、`--check-decisions`、`--check-changes`；`--check` 和 `behavior_evidence.py admit` 纳入裁决检查。
  - 批准只有在可信基线（与 `origin/main` 的合并基点）中已存在时才生效。
  - 权限变化由可信基线中的检查器判断。
  - 自批准、引用历史提案、把待裁决分支记为完成、改写批准原文，都会被拒绝或交人评审。
- P2.1-T01 补写排除说明：个性化锁 4～11 未实现，待 LD-03 裁决。
- 新增两个 LD-01 的 Legacy 刻画用例，观测返回值、三处视图、邻槽和通知次数。新增 45 项治理自检。

[验收报告](../architecture/MultiSIM_Architecture_Decision_Governance_Acceptance_Report.md) · [裁决与 AI 决策权限指南](../../SIM_Architecture_Decision_and_AI_Authority_Guide.md)

2026-12-17，建立增量业务兼容性测试防护网。只改测试工程、任务台账和指导，未改 Legacy 和 Target 生产代码，没有放宽已有断言和 Oracle。共享场景的头文件检查多允许了同目录受检头文件和三个标准库头文件（`cstdlib`、`optional`、`utility`），并有反例自检。

- 新增逐行记录输入和输出的共享场景，双端比较支持逐行差分。号码、CPHS 和其他名称、PLMN 和 TLV 解码，拔卡、换卡、有卡判断、名称写入、状态发布和账户回调都有真实 Legacy 基线。名称写入已有 main 双端结果。
- `test.py replay` 在隔离目录用真实代码重现八项已知错误，`test.py mutation` 另外逐个套用登记的错误改法，证明用例能抓到它们。
- 任务 JSON 新增 `compatibility_evidence` 和 `compatibility_testing`，先覆盖 P2.4-T01、P2.4-T02、P1.1-T01、P1.1-T02 和 P6.4-T01。`behavior_evidence.py` 核对入口、执行结果、提交和裁决，并入 `test.py integrity`。其余任务列入只减不增的迁移清单。
- 上述任务的 `open_items` 按已有用例更新，任务状态、依赖、许可范围和裁决结论均未改变。

[验收报告](../test_engineering/MultiSIM_Incremental_Behavior_Guardrail_Acceptance_Report.md) · [使用方法](../../SIM_Test_Engineering_Developer_Guide.md#behavior-guardrail)

2026-12-15，任务准入、Legacy 证据和共享文件责任收口。只改文档、任务台账和台账检查脚本，未改生产代码、Legacy 业务、测试断言和 Oracle。

- 按提交 `cc9dd4636c8d` 的源码重读全部 62 条行为事实。原来标为推断的 29 条补齐源码依据后改为部分证实，没有一条升为完全证实。未证实或没有用例的内容逐条写入 `open_items`，注明由谁补齐、挡住哪个阶段。
- 新增 `decision_register`，登记 28 项旧行为疑点和待裁决事项。建议只是建议，`resolution` 均为空。
- T1～T4 准入由 `task_board.py` 从依赖、行为事实和裁决登记推导，不手工填写。`--task <任务编号>` 输出单个任务的准入说明，`--prompt` 输出填好编号的统一提示词。`test.py integrity` 会检查台账是否自相矛盾。
- 共享文件登记补齐业务 Owner、可修改任务、评审、门禁和冲突处理，新增台账、测试公共框架和 Legacy 刻画用例三项。维护人员仍待项目负责人指定，H07 保持未满足。
- 基础架构、多卡激活演进、业务迁移、团队准入和产品接入分开记录。手写统计改为从台账生成。

任务状态、依赖、许可范围、写权单元和已批准裁决均未改变。
[任务准入视图](../../SIM_Claimable_Tasks.md) · [任务 JSON](../../SIM_Migration_Tasks.json)

2026-12-14，多卡演进架构契约阶段（`MULTISIM_ACTIVATION_EVOLUTION_ARCHITECTURE_READY`）。
Device 新增激活计数容量与合法组合准入，`SimResourceBarrier` 增加计数池；Manager 默认角色入口的
槽合法性改为按槽目录成员判定；结构检查新增多卡计数/槽号门禁；新增多卡参数化与四卡测试及负控。
未实现激活或 eSIM Profile/Port 业务，未改变公开契约与默认生产装配。
[决策](../architecture/MultiSIM_Activation_Evolution_Decisions_20261214.md) ·
[阶段验收报告](../../../services/multisim/test/docs/evidence/activation_evolution_architecture_20261214/README.md)

2026-12-09，新增 Linux 双配置的生产宿主集成设计和固定输入验证记录。
两种配置共用真实消费源码。Target 通过宿主侧 Manager 兼容层进入既有共享库，
首个待实施闭环为 CMI 的 IMS 查询。记录 Primary 前置查询和默认角色语义差异、
统一装配与关闭顺序、平台证据边界、八个工作包及 G01～G14 交接门禁。
本轮增量仅为文档与架构证据。
[设计](../architecture/SIM_Linux_Host_Integration_and_Replacement_Design.md) ·
[探针与独立反审](SIM_Linux_Host_Replacement_Probe_Evidence.md)

P6.2-T01-A 共享库验收和对应差异见
[上一轮固定变化报告](https://github.com/zjuluowu/multisim/blob/1aa7b981967313c2ed0cd0d5cafdcc491c754322/telephony_core_service/docs/reference_archive/execution/SIM_Migration_Change_Report.md)。


Linux IMS 读取专项增加同一现行 CMI 消费者的双 ELF、Target SO Adapter 及共同差分，
并接收 P6.1-T01 T2 测试。原 IMS Oracle、Legacy 产品装配和生产写权沿用原口径。
[实际证据与状态](../../../services/multisim/test/docs/evidence/linux_first_real_replacement/README.md)

Linux Host 生命周期专项在同一替换 ELF 中提取共享发布/封口/撤发事务，保留
Legacy 原图和 Target 单一 Factory/SO 图。新增两代同进程重建、CMI 已接纳调用、
Target EF Drain 重试、旧代 token/ticket 隔离、共享端口存活和并发 Stop 防护。
状态为 `MULTISIM_LINUX_HOST_LIFECYCLE_READY`；正式 P6.1 产品门禁和 WU
写权仍不变。
