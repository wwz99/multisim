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
