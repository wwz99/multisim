# SIM 迁移变更记录

## 2026-12-25 P6.4-T01 Host 验证

T2 刻画提交为 `ae275aabadb8811f88b5fd6f13d2d0d1ccd9216f`，T3 被测提交为 `500cdc1a75637c20dafc6f06c08d40c08e884fa6`。

- Legacy 刻画覆盖订阅路由及首帧、无效槽位、死亡登记失败、通知快照、DataShare 重试与 Stop 准入。
- Target 保留状态发布偏序、仅针对连接失败的 Registry 补发、接收者去重和 Binder 死亡清理。Stop 封口丢弃排队通知并等待已接纳的调用结束。
- 全量 Target 407 条、Legacy 221 条和 TSan 6 条均通过。两项 Both 通过，三项变体均命中预期断言且基线恢复通过。执行审计、架构、完整性和八项静态检查通过。
- 原始 Host 报告保存在 `/tmp/sim-reports-p6-4-t01/verified-500cdc1a7/`。历史 Registry Replay 证据保留，本轮沿用原记录。Registry/CES/Hub/SA 产品门禁与 T4 保持开放。
