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

## 2026-12-26 P1.1-T02 单字段 Store CRUD 的 Account Host 验证

T2 刻画提交为 `5efd6705be325c71568ee4569c18edb0b6a51570`，T3 被测提交为 `aabba18b1dd4ec691553a5c5ae622c3621d22d7e`。分支观察与反例见 [LD-01、LD-32、LD-33 验证报告](deliveries/P1.1-T02/verification.md)。

- Legacy 按 LD-28 追加六例，单跑和 30 项合跑通过。实测原始返回、实际改行、单列谓词、稀疏导入、游标关闭与释放、建行身份读回、批删谓词及 Core 受理和回调。
- Account 改名先检查 Current 身份，缺失时返回 NoAccount，零写入、零通知。按身份命中两视图的稀疏账户成功并通知。Historical 真缺行保留已写行与 Current，返回专门错误且无通知。号码用例核对卡确认、单列写库、两份视图、通知与原回调的次序，重复回执与未知后晚回都未补写。
- 三个双端场景通过。正常改名 35 行与真缺行 15 行分别逐项一致。四项名称变体均命中且恢复通过。历史回放检出 `HD-METADATA-SIDE-EFFECT`，保留原有回放证明。补跑新增变体时使用 `--filter BV-NAME-HISTORICAL-MISSING`。
- 干净 T3 提交上，Target 423 项、Legacy 227 项的未筛选全量命令均退出 0，含执行审计、各 514 项技术自测。另跑 TSan 33 项、带 GN 与迁移核验的独立架构检查、完整性和八项静态检查，均通过。首轮 Target 技术自测临时空间不足，重新指定工作树内 TMPDIR。首轮 Legacy 的 `LegacyAccountCompatibility.RemovalReplacementAndReload` 发生一次进程崩溃，保留日志，同一二进制隔离三跑和全量复跑均通过，原因尚未定位。
- 原始报告根目录为 `/tmp/sim-reports-p1-1-t02/`，有效运行见 `both-account`、`both-dual`、`mutate-target`、`mutate-legacy`、`replay`、`tsan`、`full-target-recheck`、`full-legacy-recheck` 和 `integrity`。独立检查日志为 `architecture.log` 与 `static-checks.log`。
- 按 USER_DECISION_OPTION_3 只交付 Account。P6.1 跟进 CardPresenceCheck 使用 HasVerifiedCard，P6.3 跟进 SetShowName 将 NoAccount 映射为 NoCard。产品权限、Provider 提交因果、IPC/JS 与设备投递待验。T4 保持 NOT_RUN。

## 2026-12-26 P1.1-T03 身份未知的原票恢复

Legacy 刻画提交为 `8bd9cee710dd9dd61c42995ba3b162d65d9b0203`。T3 被测提交为 `24b180ddb912fa660b08e909e3cddd481954e4d0`。详细对照见[原票恢复 Host 验证](deliveries/P1.1-T03/verification.md)。以下报告路径相对于 `/home/wwz/coreService/coreService20261228/.sim-flow-runtime/reports/sim-reports-p1-1-t03/`，正式验证报告的工作树变更列表均为空。

- T2 的两个 LD-28 用例分别验证失败插入后仍可见 101 和旧桥同值回读缺少列归因。T3 复跑 Legacy 合集 24 项、Target 专项 8 项通过，见 `t3-legacy/sim-vzrlwhbz` 和 `t3-target/sim-r519iuiz`。对应 ELF 的 SHA-256 前 12 位为 `40d6a45d8e32` 和 `95fa4421aaca`，完整散列见各自 GTest 报告。
- Unknown 期间重复观察只有一次写入。旧代占用 ICCID 时暂缓新代登记，旧票按历史结清后同一新代可重报，复用 41。LD-02 记录 `P11T03-LD-02-01` 区分矛盾与完整混合。原票、已证实的列和角色预留持续可查，Drain 报告未结。仅同一次调用的明确完整更正可解除隔离。未补写，未把新身份覆盖为过期身份。
- `both/sim-_hc95pdi/result.json` 记录 `SIM-ACCOUNT-REMOVAL-REPLACEMENT` 两端 77 行一致。`mutations/sim-_x0gi3fz/behavior-mutate/result.json` 记录 `BV-REMOVAL-KEEPS-CACHE`、`BV-REPLACEMENT-KEEPS-MAPPING`、`BV-TARGET-REMOVAL-SKIPS-STORE` 均命中指定断言，两个后端恢复后均通过。
- 另用 `--backend both --full-evidence` 逐项复跑相邻场景。物理在位、稀疏账户、带符号槽号、改名和无历史行分别为 15、5、6、35、15 行，两端一致。报告目录以 `neighbor-SIM-` 开头。首次合并筛选未选中场景，改为每次传入单个场景 ID。其他任务的证据提交保持原样。
- `test.py all` 未加筛选或 Sanitizer。Target 435 项和 Legacy 232 项均退出 0，含执行审计和两端各 514 项技术自测，见 `target-all/sim-bg5ymqfr`、`legacy-all/sim-km3f00e6`。TSan 72 项与 ASan 72 项通过，见 `tsan/sim-mtlzqb6o`、`asan/sim-a8wd8ipw`。独立架构检查含 GN 与迁移，完整性和八项静态检查通过，见 `architecture.log`、`integrity/sim-i3k6yiim` 和 `static-checks.log`。
- 历史缺陷回放本次未通过。针对 `a9bef03500fe` 的清单遗漏 `identity_compatibility_scenario.h`，见 `replay/sim-lblsf1vw`。仅为回放增加指向当前 `cases/internal` 的 CPLUS_INCLUDE_PATH 后可构建。两次均在旧 Legacy 的 `first-returned/slot-of-identity` 读到 -1，预期为 1，见 `replay-headers/sim-ti9olk73` 和 `replay-recheck/sim-p3wjz1ze`。旧框架缺少 `42126cf35` 对布尔列读取的修复，尚未隔离确认根因。保留 `3e2703c00975` 的 `HD-ACCOUNT-REMOVAL`、`HD-ACCOUNT-REPLACEMENT` 原证明，本轮不新增回放结论。
- 按 USER_DECISION_OPTION_2 限定 Account 生产改动。缺少原调用列归因时未生成 Binding，角色预留和关闭责任仍在。audit_gaps[1] 保持 SOURCE_CONFIRMED_PRODUCT_NOT_RUN。P7.1/P7.2 在真实 DataShare Provider 验证 Rdb 桥、SimAccountStoreAdapter、权限和逐列归因。P7.3 保留零行、约束、提交和生命周期验证。T4 保持 NOT_RUN，SIM-020 测试缺口关闭和 LD-28 追加用例待独立复核。

## 2026-12-26 P1.1-T03 第一轮复验

- 独立反例推翻了原 LD-02 处置结论，已在原记录后追加 REOPENED 和本地复验计划。暂时撤回 T3 完成声明，T4 保持 NOT_RUN。
- Account 将确认位和明确效果与同次及累计列交叉核对。暂存的 41 已归邻卡时，不再交给原角色预留。只有独立、明确的全计划更正可恢复至 42。交叠掩码在 Unknown 且未确认时独立验证。
- 当前工作树的 Target 全量 442 项、TSan 和 ASan 各 79 项通过，顺序重插 Both 77 行一致。两项定向反向验证均检出预期失败，恢复后通过。详情见[原票处置复验](deliveries/P1.1-T03/recheck.md)。
- 当前报告尚未关联新提交，保留原有变体及回放记录。正式准入待复验。未更改真实 Provider 归因门禁或桥接实现。

## 2026-12-26 P1.1-T03 第二轮复验

- 原写无列时独立保留明确效果及确认位。相反列不再引发提前结清。完整混合后仍检查新矛盾，保留可信掩码与原预留。受控角色端口重入验证同 ID 被拒绝、不同 ID 可独立完成。模块用例验证更正为 42 后实际排空。
- 未提交工作树新增 6 项。Target 全量 448 项、调试 105 项、TSan 和 ASan 各 85 项、Legacy 定向 24 项通过。Both 顺序重插 77 行一致。四项负控均检出预期失败，LLVM 全量与单跑均确认同 ID 拒绝 1 次。详见[第二轮复验](deliveries/P1.1-T03/recheck.md)。
- 原 REOPENED 和 PLANNED 记录保留。实际提交对应的 VERIFIED、Both、变体和准入证据待获准提交后补齐。P7.1/P7.2 真实桥接归因门禁继续开放，T4 保持 NOT_RUN。

## 2026-12-26 P1.1-T03 第三轮正式 Host 复跑

- 已在干净的修复提交 `188bf15c25d00d33ba81657eabb1e96b1e5c5565` 复跑，保留原 T2 提交及 LD-02 历史，将 `P11T03-LD-02-04` 接续在 PLANNED 记录后。详见[原始处置报告](deliveries/P1.1-T03/disposition.md)和[复跑命令与报告](deliveries/P1.1-T03/recheck.md)。
- 顺序重插 Both 77 行一致，Oracle 通过。三个登记变体均触发指定业务断言并恢复，修复提交上的 `admit` 通过，违规与未决项均为零。见 `r3-both/sim-yj57jymi/result.json` 和 `r3-mutation/sim-wtfx3m26/behavior-mutate/result.json`。原有两项历史回放证明未变。
- Target 原票专项 21 项、调试 105 项、Legacy 定向 24 项、TSan 和 ASan 各 85 项通过。Target 全量 448 项、8 项执行审计及 514 项技术自测通过，见 `r3-target-all/sim-sq6_mehi/result.json`。独立架构与 GN、完整性及八项静态检查通过。
- T3 仅登记 Host 证据。保留 T4 NOT_RUN 和产品逐列归因门禁。SIM-020 测试缺口关闭及 LD-28 追加用例留给独立审核。

## 2026-12-26 P2.1-T02 可信拔卡与映射代次 T3

沿用 T2 `bd93707ff01c7c6409ecdbc3a6898a76c787782c` 和 Legacy 原始证据 `71daee2d3ede71318d41ddd6c326ce520f718859`。实现提交为 `9301f00ca`，独立清理用例补齐后的被测提交为 `387a15e9f0c6c441c06beb657e5ff3a4b29689e1`。本节只登记 Host 组件，T4 保持 NOT_RUN。

### 兼容边界和反例

- Card 借用现有会话与观察运行时，按原槽、原会话和请求序号结清在途查询。有效映射先置来源再合成 ABSENT，消费清理票后交既有 Account 写点。拒写保留位置与标签，成功写入仅清对应槽的位置。Legacy 单验旧缓存仍解析原槽，Target 按原会话立即撤销 Binding。
- [LD-04/late] 先于较新设备缺卡交付旧 READY 时，Legacy 可短暂恢复。保留原用例的五个独立检查点。Target 验证软件缺卡已足以让旧票失效，重复交付、同卡与异卡重插均不增发广播，不改后继或邻槽绑定。
- [LD-04/fresh] 较新设备缺卡已应用时，两端均静默结清两槽旧票，新代各自重新查询才恢复就绪。Target 还验证无来源回复和旧代重报无恢复资格。见[逐项验证](deliveries/P2.1-T02/verification.md)与 `MigrationP21T02.MappingAloneRetiresHeldReady`。
- 首轮两个映射场景共用用例，选择器将结果只归给首项，清理项缺证。按入门指南第 5 节在已有账户兼容测试追加独立用例，配对 Target 清理用例。旧用例原文保留，清理变体仅更新执行用例，保留原始注入和失败标志。按最终提交重跑所有门禁，早期候选的预跑和中止运行均不计入准入。

### 干净提交复验

在部件目录执行 `services/multisim/test/scripts/test.py`，使用磁盘临时目录和 `--jobs 6`。以下相对报告路径均以 `/home/wwz/coreService/coreService20261228/.sim-flow-runtime/reports/sim-reports-p2-1-t02/` 为根，所有准入报告的 `uncommitted_files` 均为空。

- `run --backend both --full-evidence` 分别筛选 `SIM-MAPPING`、`SIM-STATE-LATE-READY-GUARD`，标志和清理各 4 行，迟到回复 7 行，三项均为 LEGACY_COMPATIBLE / BOTH_PASS。见 `code-both-map/sim-sbmu61fi/result.json` 和 `code-both-late/sim-s09g8dda/result.json`。无过滤复跑受支持的 45 个场景，见 `code-both-all/sim-hirzu45p/result.json`。共享头变更影响的其他卡保留各自原有台账。
- 清理用例以单项 `run --full-evidence` 和上述合跑分别核验，见 `code-cleanup-legacy/sim-h_28nyd5/result.json` 与 `code-cleanup-target/sim-jk_rhu_w/result.json`。Legacy 观察实际 Provider 谓词和写列，Target 记录原槽清理票与写入补丁，双方都在拒写及成功后读取两行。
- `mutation --full-evidence` 的 Legacy 三项 `BV-MAPPING-FLAG-NOT-SET`、`BV-MAPPING-CLEANUP-UNFILTERED`、`BV-MAPPING-LATE-REPLY-UNGARDED` 与 Target 三项 `BV-TARGET-MAPPING-FLAG-NOT-SET`、`BV-TARGET-MAPPING-CLEANUP-WRONG-SLOT`、`BV-TARGET-MAPPING-LATE-REPLY-BROADCAST` 均命中指定业务断言，基线及恢复均通过。见 `code-mutation-legacy/sim-1j8vf_ni/behavior-mutate/result.json` 和 `code-mutation-target/sim-j6aa6ae1/behavior-mutate/result.json`。未重放历史缺陷，保留既有回放凭据。
- `run --backend target --sanitizer tsan` 映射、发现、身份与重载 52 项通过，回调、并发、停止与排空等 86 项通过，两组含重复用例。相同映射专项 ASan 52 项通过。见 `code-tsan/sim-srsiroth/result.json`、`code-tsan-lifecycle/sim-enpky60m/result.json` 和 `code-asan/sim-3_p8_4ed/result.json`。
- `all --backend target` 的 454 项用例、8 项执行审计、514 项技术自测通过，见 `code-all-target/sim-uug_k98k/result.json`。`all --backend legacy` 的 235 项用例、9 项执行审计、514 项技术自测通过，见 `code-all-legacy/sim-w6pkakxi/result.json`。两次均无过滤、无消毒器，退出码均为 0。
- 独立 `run_architecture.py --with-gn --migration`、八项静态检查及 `test.py integrity` 通过，见 `code-architecture.log`、`code-static-checks.log` 和 `code-integrity/sim-bl9alxqg/result.json`。复核了 Doxygen、借用寿命、过滤和失败返回、回执结清、观察顺序与 Provider 访问。未增加 GN 依赖、写权或对外接口。

组件采用串行观察域，Host 以真实 Card 和 Account 入口配合受控设备及 Provider。产品入口接线、跨线程调度、真实平台事件和 Registry 投递、热插拔与持久化仍由 P6.3-T02、P6.4-T01、P7.3 联验。产品写权继续由 Legacy 持有。详见[组件交接说明](deliveries/P2.1-T02/handoff.md)。
