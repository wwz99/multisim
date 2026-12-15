# SIM 多卡迁移本轮变化报告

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
