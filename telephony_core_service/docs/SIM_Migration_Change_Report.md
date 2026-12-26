# SIM 迁移变更记录

## 2026-12-25 P6.4-T01 Host 验证

T2 刻画提交为 `ae275aabadb8811f88b5fd6f13d2d0d1ccd9216f`，T3 被测提交为 `500cdc1a75637c20dafc6f06c08d40c08e884fa6`。

- Legacy 刻画覆盖订阅路由及首帧、无效槽位、死亡登记失败、通知快照、DataShare 重试与 Stop 准入。
- Target 保留状态发布偏序、仅针对连接失败的 Registry 补发、接收者去重和 Binder 死亡清理。Stop 封口丢弃排队通知并等待已接纳的调用结束。
- 全量 Target 407 条、Legacy 221 条和 TSan 6 条均通过。两项 Both 通过，三项变体均命中预期断言且基线恢复通过。执行审计、架构、完整性和八项静态检查通过。
- 原始 Host 报告保存在 `/tmp/sim-reports-p6-4-t01/verified-500cdc1a7/`。历史 Registry Replay 证据保留，本轮沿用原记录。Registry/CES/Hub/SA 产品门禁与 T4 保持开放。

## 2026-12-25 P6.4-T01 Rev1 Host 复验

T3 被测提交为 `d0af62686943c1e42796daf5967246f7b2c0896c`。

- SIMLOCK 转换发送零负载的专用通知，并保留 LOCKED 首帧直到离开锁定状态。全局账户加载订阅支持用未登记槽位注销指定观察者。Target 新增两个回归用例，回调登记表显式禁用拷贝和移动。
- 全量 Target 409 条与技术自测 355 条通过。执行审计记录 `CompleteLegacyInt` 241 次、`CompleteShowNumber` 11 次、`RetainRoleWaiter` 225 次、`TakeRoleResult` 227 次。两项 Both 通过，三项变体均命中预期断言并在恢复后通过，TSan 8 条通过。独立架构检查、完整性和八项静态检查通过。
- 治理自测的临时仓库从空自审记录开始，畸形记录测试复验通过。原始报告保存在 `/tmp/sim-reports-p6-4-t01/rev1/verified-d0af62686/`，历史 Registry Replay 证据沿用原记录。Registry/CES/Hub/SA 产品门禁待验，T4 为 `NOT_RUN`。

## 2026-12-26 P6.6-T01 身份查询与 ABI 消费者

T2 刻画提交为 `4bc1e65106371339989dbd7695a49d8fbfd8e5d6`，T3 被测提交为 `f67e3f33cf2ccc36d6b6cb12e0ee20ec0816b590`。

- 三个场景的 18 行双端观测一致。账户 100003 与槽 1 双向匹配，截断值 34467 不命中。负槽及 INT32_MIN 查账户返回 -1，内部目标解析失败保留零输出。仅槽数 3 受调用者权限限制，5 和 -31 原值返回。原第三槽 Oracle 通过。
- Host 编译核对 ISimManager、CoreServiceSim 的有符号整数签名及兼容快照字段。独立包含检查确认旧接口未引入 MultiSIM 身份头。五个稀疏端点含三个 eUICC，验证目录查找、绑定修订与会话代次隔离。
- 账户号截短、将负槽错误折为内部零值、裁剪厂商槽数三个变体均命中指定断言，恢复后通过。Target 全量 418 条与 8 项执行审计、Legacy 全量 224 条与 9 项执行审计通过。TSan 8 条、独立架构与 GN、迁移校验、完整性及八项静态检查通过。
- Host 报告保存在 `/tmp/sim-reports-p6-6-t01/verified-f67e3f33c/`。历史回放证据原样保留。未更改生产代码或写权。Host 替换适配器的两项身份查询尚未接线，正式接口、平台 IPC、EXT、外部消费者及产品 ABI 待 P6.3-T02、P7.1 和 P7.3 联验。T4 待独立审核。
