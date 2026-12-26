# P2.1-T02 跨代清理票复核

记录 `P21T02-LD04-R2-03`，规则 `LD-04`，版本 `2026-12-20.1`，2026-12-26。沿用[首轮验证](refine.md)与原 T2 断言。正式干净提交结果见[组件验证记录](evidence.md)。

## 跨代清理反例

`MigrationP21T02.ReplacementRemovalDoesNotReviveMappingCleanup` 在槽一 g1 就绪后触发映射，暂不清理。槽一先以 g2 成功绑定并就绪，再接收设备 ABSENT。此时没有当前会话，但 Account 早在发布 g2 绑定时已撤销 g1 清理票。分别以原 ICCID 和另一 ICCID 重插。

修复前两次均返回清理结果并请求 ACCOUNT_CHANGED，写入和查询均为零，见 `r2-before/sim-d849p80u/result.json`。修复后，Card 消费本地票并按同次 Account 调用的写回执判定。没有已完成的 Provider 回执时，首次和重复消费都无结果、无通知、无写入、无查询。槽一保持缺卡且无绑定，槽零的完整绑定和锁态不变。

真实拒写仍有明确回执。`MappingCleanupIsSlotScoped` 和 `SuccessfulRefreshPreservesWriteOutcome` 核对拒写后依次查询 Current、Historical 并通知一次。已写后查询失败也只刷新一次。上述反例与下列代次用例共 11 项 Target 调试预跑通过，见 `r2-after/sim-z24ps30k/result.json`。

## 状态读取边界

- [LD-04/late] `MappingAloneRetiresHeldReady` 在映射缺卡后立即交付旧 READY 及重复票，未恢复就绪或新增事件，旧会话已失效。Legacy 提前恢复的独立检查仍保留。
- [LD-04/fresh] `DualSlotMappingReplies` 中双槽接受更新的设备 ABSENT 后，旧票静默结清，各槽新代分别恢复 READY。新反例确认新代随后再次缺卡也不能使旧清理票恢复资格。

## 编码复核

提取双账户、双视图快照后，`DeliverCleanup` 函数体为 47 行非空非注释代码。原有断言保留。共享检查枚举采用 FLAG 和 STORE。LegacyMappingTestDriver 的构造契约说明了夹具借用期限、回调对夹具的访问和夹具排空责任。未改 Account、Legacy 生产代码、产品接线或治理规则。
