# SIM 多卡开发入口

**普通开发只需要一句话。** 在仓库根启动 AI 会话，输入“领取并完成 MultiSIM 任务 P2.4-T01”，换成自己的任务编号。会话按[统一提示词](SIM_Migration_Overview.md#ai-task-prompt)设计、开发、验证，经独立 AI 会话审核后推送 main。选任务时先看第一条命令。

```bash
S=telephony_core_service/services/multisim/test/scripts
python3 -B "$S/deliver.py" next                        # 可领取、正在进行、可并行的一批
python3 -B "$S/task_board.py" --task P2.4-T01 --brief
python3 -B "$S/task_board.py" --task P2.4-T01 --prompt
```

| 需要解决的问题 | 查这里 |
| --- | --- |
| 领取、恢复、交付 | [操作指南](SIM_Developer_Task_Onboarding_Guide.md#claim) · [分阶段查询](SIM_Developer_Task_Onboarding_Guide.md#stages) |
| 当前进展和分工 | [状态边界](SIM_Refactor_Execution_State.md#current-status) · [动态统计](SIM_Claimable_Tasks.md#statistics) · [路线图](SIM_Migration_Overview.md#roadmap) |
| 业务和源码 | [架构职责](SIM_Architecture_Quick_Guide.md#owners) · [业务卡](SIM_Development_Guide.md#business-tasks) · [反查入口](SIM_Development_Guide.md#target-reverse) |
| AI 可以决定什么 | [可信权限](SIM_Architecture_Decision_and_AI_Authority_Guide.md#delegation) · [风险追溯](SIM_AI_Decision_and_Risk_Record.md) |
| 核实历史依据 | [架构和验收档案](reference_archive/README.md) · [第一批设计推导](SIM_Architecture_Decision_Record_Batch_01.md#index) |

[任务 JSON](SIM_Migration_Tasks.json)供脚本查询，按任务读取所需字段。不要把生成视图、历史档案和完整台账一起放进会话。具体权限取决于当前可信基线和任务阶段。

<a id="multisim-development"></a>

## MultiSIM C++ 开发

设计业务行为和依赖前，先查[架构快速指南](SIM_Architecture_Quick_Guide.md)确认 Owner 和兼容边界。新增或修改生产和测试 C++ 必须遵守[《MultiSIM C++ 编码规范》](MultiSIM_CPP_Coding_Standard.md)，评审按同一规范验收。AI Agent 从[部件规则](../AGENTS.md#multisim-cpp)加载适用条款，生成或修改代码时必须同步生成或维护注释。注释模板和自检要求统一见编码规范的[注释规则](MultiSIM_CPP_Coding_Standard.md#functions)和[AI 围栏](MultiSIM_CPP_Coding_Standard.md#ai-comments)。

复核官方规则和项目取舍时，可查[规范来源映射矩阵](reference_archive/coding_standard/MultiSIM_CPP_Coding_Standard_Source_Mapping.md)。

编写和验证测试按[测试工程指导](SIM_Test_Engineering_Developer_Guide.md)和[测试命名规范](../services/multisim/test/docs/Test_Naming_Convention.md)，构建及执行从[测试入口](../services/multisim/test/README.md)开始。
