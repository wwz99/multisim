# P2.1-T02 映射代次验证

记录 `P21T02-LD04-TARGET-01`，授权版本 `2026-12-20.1`，2026-12-26。沿用 T2 提交 `bd93707ff01c7c6409ecdbc3a6898a76c787782c`。预验证基线为 `fdc6c4849a46c4e8a9a8d115b0987194a2512c6d`，加入本报告前的 T3 源码树为 `ff3af9ea634c666fed7511d2ce2ac56dd65163a8`。本报告与实现一同提交，正式干净提交号、双端及变体复跑见[变更报告](../../SIM_Migration_Change_Report.md)。

## 原始观察

在部件目录由 `services/multisim/test/scripts/test.py` 执行以下选择。报告根目录为 `/home/wwz/coreService/coreService20261228/.sim-flow-runtime/reports/sim-reports-p2-1-t02/`。调试及预验证结果仅用于逐项核实 LD-04。

- `run --backend target --target sim_test_target_host --debug-build --filter 'MigrationP21T02.*:AF2Discovery.*:MigrationP21T01.*' --full-evidence` 通过 21 项，见 `final-pilot/sim-4o2_mh7o/result.json`。
- [LD-04/late] `MigrationP21T02.MappingAloneRetiresHeldReady` 在原槽留两张旧票。软件 ABSENT 先于任何新设备回复，依次请求卡型变化、广播、复位 loaded、状态观察和 Registry。首张旧票无接纳快照、无事件，重复交付后另一张仍在途。新代恢复后第二张旧票也无输出，邻槽锁态与两槽完整 Binding 均保持，待结清数归零。
- [LD-04/fresh] 同一用例分别以原身份和不同身份重新接入。缺少来源的 READY 及旧代重报没有恢复资格。新代有效 READY 只发一次广播、状态观察、ICCID 与 Registry 请求，同态重报无输出。`MigrationP21T02.DualSlotMappingReplies` 还验证了两槽先收到新设备 ABSENT 时，两张旧票静默结清，随后各自恢复。
- `MigrationP21T02.FailedMappingAndFilteredRepliesKeepOriginalAuthority` 核对后置入口缺失时原标志仍在，指定身份过滤和空回包未挤掉更早的有效 UNKNOWN，旧序号、异 epoch、停止后的回包不能改写当前状态。
- Legacy 预跑 `run --backend legacy --target sim_test_host --filter SimAdvancedTest.DualSlotMappingsOnOneTrackResolveLateRepliesPerSlot --full-evidence` 见 `pilot-legacy/sim-growdc10/result.json`。无较新设备回复时两槽均会短暂恢复 READY，保留该分端断言。两端共同时间线限定在较新设备 ABSENT 已接纳的路径，旧回复无新增事件，新请求各恢复一次。此预跑后将两端的新请求准备分离为回调，正式证据以干净提交复跑为准。

## 边界和复核

Card 按串行观察域使用既有运行时和会话表。Account 按原来源撤销 Binding，按映射序号消费清理。Host 用受控 Provider 比较位置、标签、激活列、失败后的保留和通知尝试。Legacy 缓存仍能解析旧槽的查询断言独立保留，Target 已撤销的 Binding 不能作为有效来源。未改对外接口、产品装配、Oracle 或写权。真实协议来源、跨线程投递、平台 Registry、EXT、产品生命周期与写权切换仍需后续联验。
