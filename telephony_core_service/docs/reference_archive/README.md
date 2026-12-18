# SIM 重构备查资料

日常开发从[迁移总览](../SIM_Migration_Overview.md)开始。当前任务和证据查[任务 JSON](../SIM_Migration_Tasks.json)，项目里程碑和产品状态查[执行状态](../SIM_Refactor_Execution_State.md#current-status)。

<a id="current-references"></a>

## 当前权威文档

| 查找内容 | 入口 |
| --- | --- |
| 第一批设计取舍与测试边界 | [七项裁决依据](../SIM_Architecture_Decision_Record_Batch_01.md#index)，生效状态查任务台账与可信主线 |
| 目标架构与批准范围 | [目标架构主设计](architecture/SIM_Target_Architecture_Design_v1.2.md#architecture-ready-decisions) |
| Linux 双配置替换与交接门禁 | [生产宿主集成设计](architecture/SIM_Linux_Host_Integration_and_Replacement_Design.md) |
| 五组目录、源码与 GN 装配 | [目录设计](architecture/SIM重构代码目录结构设计方案.md) · [源码详细设计](architecture/SIM_Multisim_Source_Architecture_Detailed_Design.md) |
| 已批准的对外兼容行为 | [AF-2 兼容行为正式裁决](architecture/AF2_Compatibility_Decisions_Approved_20261126.md) |
| SIM-001～062 与 WU-01～09 | [功能迁移台账](migration/SIM_Architecture_Refactor_Design.md#feature-mapping) · [生产切换门禁](migration/SIM_Architecture_Refactor_Design.md#writer-cutover) |
| M9 业务样板、32 个父包与产品边界 | [实施基线 v2.3](migration/SIM_Global_Code_Migration_and_Test_Plan_v2.3.md) |
| 测试编写、运行和调试 | [测试工程开发指导](../SIM_Test_Engineering_Developer_Guide.md) · [测试工程入口](../../services/multisim/test/README.md) |
| 现行用例、历史覆盖与 Oracle | [发现当前用例](../../services/multisim/test/README.md#五条基本命令) · [固定基线覆盖清单](../../services/multisim/test/docs/Full_Replacement_Coverage.json) · [后端支持矩阵](../../services/multisim/test/config/backend_capabilities.json) · [双后端架构](../../services/multisim/test/docs/Backend_Architecture.md) |

从[架构快速指南](../SIM_Architecture_Quick_Guide.md)查业务边界，从[开发指导](../SIM_Development_Guide.md)查任务与验证流程。上表主设计以各节的批准标记确定生效范围，兼容行为以正式裁决为准。查实际装配时以当前源码和 GN 为准，验收进度以执行状态为准。历史结果按其输入 SHA、环境和范围使用。

<a id="historical-evidence"></a>

## 历史证据与目录导航

[第一批七项架构裁决准备阶段验收](architecture/MultiSIM_Architecture_Decision_Batch_01_Acceptance_Report.md)记录真实主线和隔离演练的差异、回归证据及待人工登记事项。

沿[迁移审计时间线](execution/SIM_Refactor_Execution_History_20261130.md#migration-audits-20261202)回查批次 1、2A～2F 和 2D 收口的固定报告。当前轮次增量见[变化报告](execution/SIM_Migration_Change_Report.md)。

| 目录 | 内容 |
| --- | --- |
| [architecture/](architecture/) | 主设计、目录和源码详细设计、批准裁决、[裁决收口与权限治理验收](architecture/MultiSIM_Architecture_Decision_Governance_Acceptance_Report.md)、开闭源边界分析 |
| [business/](business/) | 旧接口、业务流程和专项实现对照 |
| [migration/](migration/) | 功能/WU 台账、开发指导 v2.3、目录迁移记录 |
| [milestones/](milestones/) | AF-1 签收、AF-2 交付及 [M9 验收](milestones/AF2_M9_Developer_Handoff_Acceptance_Report.md) |
| [execution/](execution/) | [执行历史](execution/SIM_Refactor_Execution_History_20261130.md)与固定基线记录 |
| [knowledge/](knowledge/) | 跨仓、权限、编译条件、构建及定位线索 |
| [test_engineering/](test_engineering/) | [SetPrimarySlotId 系统测试设计](test_engineering/SetPrimarySlotId_系统测试用例设计说明书_v6.0.md)、[兼容测试防护网验收](test_engineering/MultiSIM_Incremental_Behavior_Guardrail_Acceptance_Report.md)、测试工程演进、Host 专项调查与阶段验证 |
| [history/](history/) | [统一前设计依据](history/pre_unification_20261015/README.md)、[独立评审](history/reviews/)、[候选补丁](history/patches/)和[汇报资料](history/presentations/) |

SetPrimarySlotId Legacy Proxy/Stub 辅助层的撤回依据见[历史审查报告](history/reviews/SetPrimarySlotId_Legacy入口代码修改必要性审查报告.md)。

## 版本和归档规则

- 每个逻辑主题只维护一个当前有效版本，并从权威入口链接。任务状态写入 JSON，迁移总览按 JSON 更新汇总，变化报告仅记录本轮增量。发布下一轮时，将仍需追溯的上一轮变化指向固定 Git 提交。
- 新版接替时，先将仍有效的决策、技术指导或验收事实归入对应文档，再删除旧文件。审查需要的旧输入用固定 Git 提交追溯。
- 按独立事件保留有审查价值的评审、批准、验收和候选补丁。历史材料仅用于追溯其基线和结论，现行设计和实现查上方入口。
- 原始测试证据保留在[测试证据目录](../../services/multisim/test/docs/evidence/)及测试工程对应的历史归档。
