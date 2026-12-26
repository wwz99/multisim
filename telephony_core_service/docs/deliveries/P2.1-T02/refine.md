# P2.1-T02 映射代次修订验证

记录 `P21T02-LD04-R1-02`，规则 `LD-04`，版本 `2026-12-20.1`，2026-12-26。沿用 [T3 代次验证](verification.md)及原 T2 刻画。以下为修订前后定向验证。干净提交的完整报告索引见[组件验证记录](evidence.md)。

## 代次与通知

- [LD-04/late] `MigrationP21T02.MappingAloneRetiresHeldReady` 在映射合成 ABSENT 后、设备尚未回报 ABSENT 时交付原票和重复票。旧 READY 没有事件，原槽仍为 ABSENT，原 Binding 已失效，邻槽保持锁定。换入同卡和异卡后再交付另一张旧票，均未覆盖现有状态。
- [LD-04/fresh] `MigrationP21T02.DualSlotMappingReplies` 验证双槽较新设备 ABSENT 已应用后，两张旧票都只结清。新代的有效 READY 在各槽独立恢复，重复 READY 无额外广播。Legacy 在新设备 ABSENT 前短暂恢复的独立断言保持原样。
- `ReplacementDeduplicatesBySlot` 覆盖直接换代时 PIN、PUK、READY 各自的同型和异型输入。六组中同型没有事件，异型仅有 TYPE_CHANGED，均无 ICCID 发布。新会话没有继承旧卡解锁态。
- `SenseSwitchFiltersAdmissionAndDelivery` 验证切换槽不准备新读，已发 ABSENT 结清一次，原会话和 Binding 仍在。解除后较早的有效 PUK 仍可被接纳，随后新请求恢复 READY。邻槽在切换期间可以接纳 PIN。

## 清理与寿命

- `MappingCleanupIsSlotScoped` 分别检查槽一拒写及槽零写入后刷新失败。每次操作均按写、Current、Historical、通知的次序发生。保留两条缓存位置与标签，只有槽零的持久位置被清除。Target 核对 Current 位置修订号、Historical 位置及实际 Binding，Legacy 核对两视图槽号。两端均检查实际写入范围。
- `SuccessfulRefreshPreservesWriteOutcome` 验证两次查询均返回成功时，拒写仍为失败，成功写不重复刷新。受控 Provider 不提供可覆盖发现位置的存储版本，独立检查其行变化和缓存保留。Card 从同步端口获得本次写回执与汇总结果，调用既有 Account 入口。产品装配仍需提供同次写入事实和逐槽切换事实。
- `LegacyAccountCompatibility.MappingProviderDrainsAfterDriverExit` 在注册回调后先销毁驱动，再触发映射与排空。回调仍能更新指定行且保留邻槽，计数和次序状态由回调共同持有。

修复前的三个回归断言均失败，见 `r1-before/sim-qsvoy5kd/result.json`。Target 修订后十项预跑通过，见 `r1-confirm/sim-4a2vtoxe/result.json`。Legacy 两项预跑通过，见 `r1-legacy-pilot/sim-dra8pkzb/result.json`。预跑仅用于定位，正式准入使用干净提交重跑结果。
