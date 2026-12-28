# P6.5-T01 LD-35 风险记录（Host 刻画取舍，未进入 ai_decisions）

- 记录号 AI-P65T01-LD35-HOST-20261226 · 任务 P6.5-T01 · 规则 LD-35 · 规则版本 2026-12-20.1 · 2026-12-26 · GLM · 状态 VERIFIED（Host 刻画）
- LD-35 在 decision_register.governance.delegation.routes 中没有授权路由，GOV-13 禁止 AI 为该规则追加决策记录；本文件保留当时的取舍原文，供裁决人参考，不构成批准或裁决。
- 评审证据：services/multisim/test/docs/evidence/p6_5_t01_ld35_review.md（提交 1ef931298bcdab7ff82ef3ea462ab2ebc0c4d04e）

## 原记录

### PIN 等待与回执隔离 Host 双端刻画完成：同步回包、作废会话回包、重复与晚回、Stop 封印八行一致，等待超时两行待 LD-35 裁决。真实 SimModule::UnlockPin 调用链，原生 IPC 与真机另行取证。 · VERIFIED

选择了保留 Target PIN 入口无等待生产者的事实，两行超时观察记为 DecisionOpen 并登记 LD-35 待裁决，T3 按开放项如实标为受阻。。另一个选项是在测试驱动里补一个等待计时器凑成双端一致，或把超时两行改回 Defined 并降低期望，会掩盖真实差异并伪造证据。

- 依据为可信规则 2026-12-20.1、Legacy SimStateManager::UnlockPin2 的 3 秒等待、Target 生产调用链、场景 trace 证据与五变体变异门禁。
- 可能的误判为把传输层接受回包误读为业务接受，或把 Host 窗口内无回执误判为 Target 缺陷而不经裁决直接补超时。
- 反例与检验方法为作废会话后注入 Unlocked 回包并核对原调用者结果仍为失败；窗口内无应答后注入晚回，核对只结清原票据且状态不变；重复回包核对第二张被拒。
- 撤销或纠正办法为裁决要求补等待预算时追加 REOPENED 记录，按批准差异或新实现更新两行状态并重跑双端与变异门禁。
- 验证依据为 `services/multisim/test/docs/evidence/p6_5_t01_ld35_review.md`，提交 `1ef931298bcdab7ff82ef3ea462ab2ebc0c4d04e`
- P6.5-T01 · LD-35 · 版本 2026-12-20.1 · 2026-12-26 · GLM · 记录 AI-P65T01-LD35-HOST-20261226 · 前一条 无
