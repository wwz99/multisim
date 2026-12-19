# SIM 多卡开发入口

开发前先看[自主决策与风险记录](SIM_AI_Decision_and_Risk_Record.md)，按[授权分级和填写方法](SIM_Architecture_Decision_and_AI_Authority_Guide.md#delegation)处理选择和反例。

| 读者 | 从这里开始 | 读完可以做什么 |
| --- | --- | --- |
| 软件架构师 | [迁移路线图](SIM_Migration_Overview.md#roadmap) · [交付进度](SIM_Migration_Overview.md#progress) · [架构依据与历史证据](reference_archive/README.md) | 查看阶段关系、跨模块阻塞和产品验证边界。 |
| 开发负责人 | [并行分工](SIM_Migration_Overview.md#current-work) · [任务准入与分类统计](SIM_Claimable_Tasks.md) · [执行状态](SIM_Refactor_Execution_State.md#current-status) | 选取可并行的取证或测试工作，协调硬前置和共享文件。 |
| 开发人员 | [任务领取与 AI 开发指导书](SIM_Developer_Task_Onboarding_Guide.md) · [现在可以领取哪些任务](SIM_Claimable_Tasks.md#group-ready) | 按业务选任务，确认可开展阶段，使用统一提示词并检查交付。 |
| 测试开发人员 | [任务领取与 AI 开发指导书](SIM_Developer_Task_Onboarding_Guide.md#claim) · [测试工程指导](SIM_Test_Engineering_Developer_Guide.md) | 确认测试范围，补用例、执行、调试并收集证据。 |

[第一批七项裁决依据](SIM_Architecture_Decision_Record_Batch_01.md#index)按业务问题查源码、方案和验收边界。哪些裁决可以作为依据、AI 能自己决定什么、什么必须交给人，见[裁决与 AI 决策权限指南](SIM_Architecture_Decision_and_AI_Authority_Guide.md)。

当前任务、源码位置、契约、依赖与测试证据统一记录在[任务 JSON](SIM_Migration_Tasks.json)。旧行为的源码证据、待裁决事项和共享文件责任也在其中，[任务准入视图](SIM_Claimable_Tasks.md)由它生成。最近一次调整见[变化报告](reference_archive/execution/SIM_Migration_Change_Report.md)。

<a id="multisim-development"></a>

## MultiSIM C++ 开发

设计业务行为和依赖前，先查[架构快速指南](SIM_Architecture_Quick_Guide.md)确认 Owner 和兼容边界。新增或修改生产和测试 C++ 必须遵守[《MultiSIM C++ 编码规范》](MultiSIM_CPP_Coding_Standard.md)，评审按同一规范验收。AI Agent 从[部件规则](../AGENTS.md#multisim-cpp)加载适用条款，生成或修改代码时必须同步生成或维护注释。注释模板和自检要求统一见编码规范的[注释规则](MultiSIM_CPP_Coding_Standard.md#functions)和[AI 围栏](MultiSIM_CPP_Coding_Standard.md#ai-comments)。

复核官方规则和项目取舍时，可查[规范来源映射矩阵](reference_archive/coding_standard/MultiSIM_CPP_Coding_Standard_Source_Mapping.md)。

编写和验证测试按[测试工程指导](SIM_Test_Engineering_Developer_Guide.md)和[测试命名规范](../services/multisim/test/docs/Test_Naming_Convention.md)，构建及执行从[测试入口](../services/multisim/test/README.md)开始。
