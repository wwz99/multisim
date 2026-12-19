# 2026-12-20　自主决策与交付验证

比较基线 [6617af3b5](https://github.com/zjuluowu/multisim/tree/6617af3b5aed68f70c57d43125e0cb40c662c92b/telephony_core_service)。[上次上下文测量与复核](https://github.com/zjuluowu/multisim/blob/6617af3b5aed68f70c57d43125e0cb40c662c92b/telephony_core_service/docs/reference_archive/execution/SIM_Migration_Change_Report.md)按原版本留存。开发时使用[任务板](../../SIM_Claimable_Tasks.md#decisions)和[自主决策与风险记录](../../SIM_AI_Decision_and_Risk_Record.md)。

## 本次范围

授权版本 2026-12-20.1 将九项分流到 L2，保留三项人工判断。LD-05 只保留 CellularData 产品联验，LD-11 涉及 IMS 身份信息，LD-15 涉及 eUICC 与设备标识关系。LD-16 先补写本机号码的回调测试。历史状态、正式批准、生产写权、业务断言及 Oracle 均不变。

| 规则 | 依据和可能的误判 | 验证重点 |
| --- | --- | --- |
| LD-01、32、33 | MultiSimController 的名称、号码、激活写入顺序不同。把稀疏 ID 误当缺行，或把占位行误当有效账户，可能引起误写和重复通知 | 分入口验证身份、部分效果、拒写、重试与通知。实际差异保留原报告和独立审查 |
| LD-02、23 | TopologyService 的逐列归因与卫星激活的进行中标志都涉及未结责任。提前释放会放行并发操作 | 原票、真实终止、晚回、预留和 Drain |
| LD-03、04 | SimStateHandle 的日志映射、状态投影与状态查询序号承担不同职责。缺卡后旧回包可能重新发布就绪 | 核实枚举、代次和广播次数，旧组件复审不证明个性化锁已经通过 |
| LD-08、09 | SimFileVoiceMail 修改临时字节却提交旧字符串，SimFile::ProcessSetMbdn 的镜像字段对调。仅看内存结果可能漏报 | 比对实际写卡载荷、回读、旧记录和失败路径，不授权存量修复或产品切换 |

实际选择在相应任务的 ai_decisions 追加。未实施上述业务修正。规则若被反例推翻，按[追溯流程](../../SIM_Architecture_Decision_and_AI_Authority_Guide.md#delegation)追加 REOPENED、撤回完成声明并核查同版本使用方。已写卡或已发布的效果需逐项对账，不能仅靠回退代码撤销。

## 实测边界

- 对照两版任务板，67 张卡的阶段准入、依赖、允许路径及组件复用范围相同。12 张可领取卡均无上述三项人工争议。P2.1-T01 原组件 T3、T4 保存到 admission.component_review，整卡状态仅为部分完成。迁移检查还原原记录与冻结台账逐字段核对，伪造进度仍会失败。
- 七组工程自测 193 项通过。完整性、文档引用和裁决一致性通过。历史分支 3fab21408 回放仍检出 10 条 GOV-02、6 条 GOV-04。未引入新批准，候选授权在基线更新前不能生成本次风险模板。
- 九项规则有 22 个验证标记。门禁验证当前版本、报告来源和标记覆盖，无法判定文字陈述是否属实。原行为证据仍为 1 条 BOTH_PASS、1 条 DECISION_OPEN、8 条 TARGET_NOT_IMPLEMENTED。仅核验工程规则，未重跑 C++ 业务、真机和产品测试。
- 相对原基线的变更检查返回 2，涉及任务准入描述、共享测试工具、配置和自主权限。需架构、业务及测试维护角色复核。本记录没有代签。复核本提交时在部件目录运行以下命令，日常检查勿固定历史基线。

```bash
S=services/multisim/test/scripts
T=services/multisim/test/cases/internal/infrastructure
python3 -B -m unittest "$T"/test_{task_board,flow_metadata,decision_governance,behavior_guardrail,ai_delegation,backend_selector,document_references}.py
python3 -B "$S/task_board.py" --check-decisions
python3 -B "$S/test.py" integrity
BASE=6617af3b5aed68f70c57d43125e0cb40c662c92b
SIM_GOVERNANCE_TRUSTED_BASE="$BASE" python3 -B "$S/task_board.py" --check-changes --base "$BASE"
```
