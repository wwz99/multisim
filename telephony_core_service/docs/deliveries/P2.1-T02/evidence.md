# P2.1-T02 组件验证记录

原始验证记录随代码提交保留。原报告中本卡的证据已迁至此处。修订轮实测另见[复核记录](refine.md)。

## 2026-12-26 P2.1-T02 可信拔卡与映射代次 T3

沿用 T2 `bd93707ff01c7c6409ecdbc3a6898a76c787782c` 和 Legacy 原始证据 `71daee2d3ede71318d41ddd6c326ce520f718859`。实现提交为 `9301f00ca`，独立清理用例补齐后的被测提交为 `387a15e9f0c6c441c06beb657e5ff3a4b29689e1`。本节只登记 Host 组件，T4 保持 NOT_RUN。

### 兼容边界和反例

- Card 借用现有会话与观察运行时，按原槽、原会话和请求序号结清在途查询。有效映射先置来源再合成 ABSENT，消费清理票后交既有 Account 写点。拒写保留位置与标签，成功写入仅清对应槽的位置。Legacy 单验旧缓存仍解析原槽，Target 按原会话立即撤销 Binding。
- [LD-04/late] 先于较新设备缺卡交付旧 READY 时，Legacy 可短暂恢复。保留原用例的五个独立检查点。Target 验证软件缺卡已足以让旧票失效，重复交付、同卡与异卡重插均不增发广播，不改后继或邻槽绑定。
- [LD-04/fresh] 较新设备缺卡已应用时，两端均静默结清两槽旧票，新代各自重新查询才恢复就绪。Target 还验证无来源回复和旧代重报无恢复资格。见[逐项验证](verification.md)与 `MigrationP21T02.MappingAloneRetiresHeldReady`。
- 首轮两个映射场景共用用例，选择器将结果只归给首项，清理项缺证。按入门指南第 5 节在已有账户兼容测试追加独立用例，配对 Target 清理用例。旧用例原文保留，清理变体仅更新执行用例，保留原始注入和失败标志。按最终提交重跑所有门禁，早期候选的预跑和中止运行均不计入准入。

### 干净提交复验

在部件目录执行 `services/multisim/test/scripts/test.py`，使用磁盘临时目录和 `--jobs 6`。以下相对报告路径均以 `/home/wwz/coreService/coreService20261228/.sim-flow-runtime/reports/sim-reports-p2-1-t02/` 为根，所有准入报告的 `uncommitted_files` 均为空。

- `run --backend both --full-evidence` 分别筛选 `SIM-MAPPING`、`SIM-STATE-LATE-READY-GUARD`，标志和清理各 4 行，迟到回复 7 行，三项均为 LEGACY_COMPATIBLE / BOTH_PASS。见 `code-both-map/sim-sbmu61fi/result.json` 和 `code-both-late/sim-s09g8dda/result.json`。无过滤复跑受支持的 45 个场景，见 `code-both-all/sim-hirzu45p/result.json`。共享头变更影响的其他卡保留各自原有台账。
- 清理用例以单项 `run --full-evidence` 和上述合跑分别核验，见 `code-cleanup-legacy/sim-h_28nyd5/result.json` 与 `code-cleanup-target/sim-jk_rhu_w/result.json`。Legacy 观察实际 Provider 谓词和写列，Target 记录原槽清理票与写入补丁，双方都在拒写及成功后读取两行。
- `mutation --full-evidence` 的 Legacy 三项 `BV-MAPPING-FLAG-NOT-SET`、`BV-MAPPING-CLEANUP-UNFILTERED`、`BV-MAPPING-LATE-REPLY-UNGARDED` 与 Target 三项 `BV-TARGET-MAPPING-FLAG-NOT-SET`、`BV-TARGET-MAPPING-CLEANUP-WRONG-SLOT`、`BV-TARGET-MAPPING-LATE-REPLY-BROADCAST` 均命中指定业务断言，基线及恢复均通过。见 `code-mutation-legacy/sim-1j8vf_ni/behavior-mutate/result.json` 和 `code-mutation-target/sim-j6aa6ae1/behavior-mutate/result.json`。未重放历史缺陷，保留既有回放凭据。
- `run --backend target --sanitizer tsan` 映射、发现、身份与重载 52 项通过，回调、并发、停止与排空等 86 项通过，两组含重复用例。相同映射专项 ASan 52 项通过。见 `code-tsan/sim-srsiroth/result.json`、`code-tsan-lifecycle/sim-enpky60m/result.json` 和 `code-asan/sim-3_p8_4ed/result.json`。
- `all --backend target` 的 454 项用例、8 项执行审计、514 项技术自测通过，见 `code-all-target/sim-uug_k98k/result.json`。`all --backend legacy` 的 235 项用例、9 项执行审计、514 项技术自测通过，见 `code-all-legacy/sim-w6pkakxi/result.json`。两次均无过滤、无消毒器，退出码均为 0。
- 独立 `run_architecture.py --with-gn --migration`、八项静态检查及 `test.py integrity` 通过，见 `code-architecture.log`、`code-static-checks.log` 和 `code-integrity/sim-bl9alxqg/result.json`。复核了 Doxygen、借用寿命、过滤和失败返回、回执结清、观察顺序与 Provider 访问。未增加 GN 依赖、写权或对外接口。

组件采用串行观察域，Host 以真实 Card 和 Account 入口配合受控设备及 Provider。产品入口接线、跨线程调度、真实平台事件和 Registry 投递、热插拔与持久化仍由 P6.3-T02、P6.4-T01、P7.3 联验。产品写权继续由 Legacy 持有。详见[组件交接说明](handoff.md)。

## 2026-12-26 首轮修订

本轮被测提交 `19f2b16e105f078a1df501e302d5389b630ccc58`，T2 和原始 Legacy 证据不变。正式报告均核对提交号和 `uncommitted_files == []`，路径沿用上节报告根目录。对照修复前的三项失败见[定向复核](refine.md)。

### 关键观察

- 同槽直接换卡时，PIN、PUK、READY 各核对两种卡型。同型无事件，异型只有 TYPE_CHANGED。新会话锁态独立。切换期不准备新查询，旧 ABSENT 只结清原票。解除后较早的有效回复可接纳，邻槽不受影响。
- 拒写与写后刷新失败的共同轨迹均为 `write,current,historical,notify`，各有一次通知，两槽历史位置为 `1,0`。单独核对当前视图与邻槽，查询失败不更改缓存位置或标签。持久行只在确认写入后清除映射槽位置。查询成功也不掩盖拒写。
- Legacy 的 Provider 回调借用负责排空的环境，独立持有计数和顺序状态。驱动提前销毁后，回调仍完成指定行清理，邻槽原样保留。
- Target 仅在明确拒写时通过已有 Account 入口依次刷新两视图。已写后的刷新由原入口完成。产品接入仍需提供与本次清理对应的写回执和按槽读取的切换事实，产品写权未迁移。

### 干净提交结果

- `run --backend target` 的 `MigrationP21T02.*` 通过 10 项，见 `r1-target-focus/sim-enb3ced5/result.json`。Legacy 的 `LegacyAccountCompatibility.Mapping*` 通过 2 项，见 `r1-legacy-focus/sim-q0vnf62l/result.json`。
- `run --backend both --full-evidence` 的两项映射和一项旧回复场景均通过，见 `r1-both-map/sim-sxi1g2yg/result.json` 和 `r1-both-late/sim-u3frk5hz/result.json`。无过滤 Both 通过 45 个场景，见 `r1-both-all/sim-htzzijph/result.json`。
- Legacy 和 Target 各三个变体均检出并恢复，见 `r1-mutation-legacy/sim-npm7f8p2/behavior-mutate/result.json` 与 `r1-mutation-target/sim-sa2v24wz/behavior-mutate/result.json`。未重放历史缺陷，保留既有重放证据。
- Target TSan 通过 134 项，ASan 通过 134 项，覆盖本卡、发现、身份、重载、并发、回调及停止路径。见 `r1-tsan/sim-91gsk2v1/result.json`、`r1-asan/sim-novt4xnn/result.json`。
- `all --backend target` 无过滤、无消毒器，退出码为 0。457 项用例通过，8 组执行审计共 116 个方法计数均为正，514 项技术自测通过，见 `r1-all-target/sim-r6u330jh/result.json`。
- `all --backend legacy` 无过滤、无消毒器，退出码为 0。236 项用例通过，9 组执行审计共 80 个方法计数均为正，514 项技术自测通过，见 `r1-all-legacy/sim-fxlf3mno/result.json`。
- 独立架构与 GN、八项静态检查及完整性通过，见 `r1-architecture.log`、`r1-static-checks.log` 与 `r1-integrity/sim-juszje91/result.json`。

原汇总报告已恢复为可信基线内容，交付范围和台账检查均为零问题。共享头变动触发的其他 17 项行为提醒均已在无过滤 Both 中复跑通过，保留各自任务原有台账。交接见[组件交接说明](handoff.md)。既有 002 交接单的审核回执由正式流程处理。本记录只覆盖 T3 Host。

## 2026-12-26 至 2026-12-27 第二轮修订与复验

本轮被测提交 `65c6653335f06aab69343aef62e91c3a7feb7b8b`。T2 及前两次 T3 的代码和报告仍可按各自提交追溯。以下正式报告均核对提交号和 `uncommitted_files == []`，报告根目录同上。修复前后差异、代次边界与编码自检见[跨代清理票复核](stale.md)。

### 清理资格

- `ReplacementRemovalDoesNotReviveMappingCleanup` 让 g1 映射票等待至 g2 绑定、就绪、设备拔卡后才消费。同卡和异卡两种重插均无清理结果、通知、写入或查询。重复交付无效果，原槽保持缺卡，邻槽绑定和锁态不变。
- 对没有已完成 Provider 回执的清理，Card 只消费本地票。真实拒写仍按 Current、Historical 顺序刷新并通知一次。已写后的刷新由 Account 完成，失败也不重复。未变更产品写权和接线。

### 干净提交验证

- `MigrationP21T02.*` 通过 11 项，见 `r2-target-focus/sim-ckjv5_vm/result.json`。Legacy 的 `LegacyAccountCompatibility.Mapping*` 通过 2 项，见 `r2-legacy-focus/sim-i55ms05b/result.json`。
- `run --backend both --full-evidence` 的两项映射和一项旧回复场景均为 BOTH_PASS，见 `r2-both-map/sim-29vlq11c/result.json` 和 `r2-both-late/sim-qifk02w4/result.json`。无过滤 Both 通过 45 个场景，见 `r2-both-all/sim-4j9ec5fm/result.json`。
- Legacy、Target 各三个变体均检出并恢复，见 `r2-mutation-legacy/sim-4npxjkb4/behavior-mutate/result.json` 与 `r2-mutation-target/sim-_sze608g/behavior-mutate/result.json`。保留历史重放证据。
- Target TSan 通过 135 项，ASan 通过 135 项，均含跨代清理票反例。见 `r2-tsan/sim-4gtb4c3w/result.json`、`r2-asan/sim-eix9eltx/result.json`。
- `all --backend target` 无过滤、无消毒器，退出码为 0。458 项用例通过，8 组执行审计共 116 个方法计数均为正，514 项技术自测通过，见 `r2-all-target/sim-1g2z47j1/result.json`。
- `all --backend legacy` 无过滤、无消毒器，退出码为 0。236 项用例通过，9 组执行审计共 80 个方法计数均为正，514 项技术自测通过，见 `r2-all-legacy/sim-ee4t4hi8/result.json`。
- 独立架构与 GN、八项静态检查及完整性通过，见 `r2-architecture.log`、`r2-static-checks.log` 与 `r2-integrity/sim-_6cjzv0o/result.json`。

[组件交接说明](handoff.md)保留产品接入和独立 T4 复核边界。
