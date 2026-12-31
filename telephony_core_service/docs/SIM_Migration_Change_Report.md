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

## 2026-12-27 P3.4-T01 原生成员和路由冻结

- T2 提交 `48fab9ba4a14356667a6da7c5460bcff5d7d4c26` 记录了可信基线上的四项 RealSimPrimary 实测。双槽各阶段收齐两份回执才推进，进行中的切换拒绝重入。过期协议会话会被过滤，激活共用应答量则能被晚回污染。Target 按 LD-20 关联原请求。见 `t2/sim-ua1skakf/result.json`。
- T3 被测提交为 `256d8aef532ec046e7f432d58b6394809ee28ed6`。复用现有 Assignment 和 Device，增加三项 [Target 联动用例](../services/multisim/test/cases/target/migration/p3_4_t01_test.cpp)。五个配置端点、两个稀疏订阅和三个协议成员独立计数。CHECK 后改变平台观察，逐成员核对原请求、传输标识、会话、路由版本、Binding 和能力。逆序、重复和错请求回执不能补足缺员。CHECK 失败跳过 UPDATE，UPDATE 错误应答仍等待全员 NOTIFY，失败 COMPLETE 携带旧能力，原参数恢复后结清重试与设备责任。
- 报告根目录为 `/home/wwz/coreService/coreService20261228/.sim-flow-runtime/reports/sim-reports-p3-4-t01/`。干净提交上的 `SIM-RADIO-PROTOCOL-MEMBER-ROUTE-FREEZE` 双端 13 行一致，Oracle 通过，见 `both/sim-g5q70qeb/result.json`。两端提前推进及 Target 放行变更成员三个变体均命中预期断言，恢复后均通过，见 `mutation/sim-jttph2zg/behavior-mutate/result.json`。本卡没有历史回放项，保留原有证明。
- TSan 和 ASan 各通过 35 项，含本卡 8 项、多卡、激活容量和内联回执，见 `tsan/sim-t94wzrtj`、`asan/sim-gl70l5ue`。无筛选和 Sanitizer 的全量回归都退出 0。Target 461 项与 8 项执行审计、Legacy 236 项与 9 项执行审计通过，两端各通过 514 项技术自测，见 `target-all/sim-o80frkfh`、`legacy-all/sim-629blsz9` 的 `result.json`。
- 独立架构检查含 GN 和迁移校验，完整性与八项静态检查通过，见 `architecture.log`、`integrity/sim-5jjmw2me`、`static-checks.log`。已核对英文函数契约、内联回调借用期、错误应答和原轮释放顺序。未改生产、共享接口、Golden 或写权。
- [交接记录](deliveries/P3.4-T01/001.json)仅覆盖 Host 组件。双端对照检查 Legacy 控制器映射与 Target 成功 COMPLETE 载荷。厂商私有端口、真实 RIL/HDI 路由、物理域复用与硬件状态回读保留给 P7.1、P7.3。T4 与产品验收保持 NOT_RUN。

## 2026-12-27 P1.2-T01 探测与缺卡投影

- T2 `89c1c332c206aece7ccab44ef3fc16b11d5740cf` 按 LD-28 补五个 Legacy 用例，单跑及合跑均通过。T3 `73b13fb3e0ea5f97c0cf918c93026fe7a3d8c5d7` 在现有 Account 发现目录补齐展示和探测列写入，展示键不能进入已接纳绑定。保留 LD-13 的直读、双视图和通知时点，见[实测记录](deliveries/P1.2-T01/visibility.md)。
- [验证报告](deliveries/P1.2-T01/verification.md)记录干净提交的三条双端场景，共 86 行与 Oracle 一致。五个变体均命中指定业务断言并恢复。首次 Legacy 变体恢复异常的报告已排除。历史回放未重新取得证明，保留原有两项记录。
- Target 全量 464 例及 8 项执行审计、Legacy 全量 241 例及 9 项执行审计、TSan 103 例、独立架构及 GN、完整性和八项静态检查通过。
- 已有 eSIM 行遇非 eSIM 槽的拒绝分支仅做 Legacy 取证，Target 留 P1.3-T01。未改 `topology_service.cpp` 和任务范围，T4 保持 NOT_RUN，产品写权和真实 Provider 验证仍待后续任务。

## 2026-12-27 P1.2-T01 第一轮复审修复

- 被测提交 `c50acfdff00b3e161e6a68e216284ab6daa45716` 禁止未结束的探测匹配授权写入，已完成失败继续插入。新增未决零写入和全查不补行反例。Legacy 按顺序检查隐藏、重显与拒写的谓词和键，并用实际谓词匹配行。两个长用例的函数头说明了连续观测的必要性。
- [复跑报告](deliveries/P1.2-T01/recheck.md)记录三条双端轨迹共 86 行与 Oracle 一致，五个变体均命中并恢复。Target 全量 466 例及 8 项执行审计、Legacy 全量 241 例及 9 项执行审计、TSan 105 例、独立架构及 GN、完整性和八项静态检查通过。
- 保留原 T2、历史证明和产品门禁。已有 eSIM 行与非 eSIM 槽不匹配时的拒绝仍由 P1.3-T01 跟进，T4 保持 NOT_RUN。

## 2026-12-27 P1.2-T01 第二轮复审修复

- 被测提交 `82c26bd53d7fb9ba6048e82dd95518c8eb96cbda` 为探测端口增加独立完成状态。原 Host 桥同步返回 `{-1, false, nullopt}` 时只尝试一次插入，相同字段在未决时不写。原适配器断言保持不变，单跑通过。详见[探测查询验证报告](deliveries/P1.2-T01/detection.md)。
- 三条双端轨迹共 86 行与 Oracle 一致，五个变体均命中并恢复。Target 定向及 TSan 各 106 例、Legacy 定向 9 例、Target 全量 467 例及 8 项执行审计、Legacy 全量 241 例及 9 项执行审计、架构及 GN、完整性和八项静态检查通过。
- 保留原 T2、历史证明和产品门禁。eSIM 行与非 eSIM 槽不匹配时的拒绝仍由 P1.3-T01 跟进，T4 保持 NOT_RUN。

## 2026-12-27 P3.1-T01 普通激活与 force 的 Account 组件验证

- T2 提交 `a80c4d5a8774013d83fa4b1d051b3a7851bf33f7` 按 LD-28 追加两项真实 Controller 刻画。分别单跑及合跑，覆盖主卡等待和五个激活检查点。Manager 通知侧的系统实现不在 Legacy Host 链接闭包中。源码路径、实测值及 LD-32、LD-33 的边界见[组件验证记录](deliveries/P3.1-T01/verification.md)。
- T3 被测提交为 `bf6357b52fb20193d46e8e586cea18481c5dada1`。Account 以发送时会话和步骤处理原返回与设备效果，按订阅校验双视图版本。普通路径在两轮缓存更新之间写一次 active。force 跳过两轮更新、写库及主卡复查。保留未结束的设备或库责任，迟到回执不重复写入和通知。
- 正式报告根目录为 `/home/wwz/coreService/coreService20261228/.sim-flow-runtime/reports/sim-reports-p3-1-t01/`。核对各 Host 报告均指向以上 T3 提交，未提交文件列表为空。Both 的 `SIM-ACTIVATION-ORDINARY-FORCE` 五行输出一致，Oracle 通过，见 `both/sim-gqt598y2/result.json`。两个变体分别命中 force 和 provider 断言，恢复后通过，见 `mutation/sim-hhoycpjx/behavior-mutate/result.json`。未运行历史回放，原有证明和执行记录保持不变。
- 无筛选、无 Sanitizer 的全量回归退出码均为 0。Target 474 项及 8 项执行审计通过，见 `target/sim-blwfpn79/result.json`。Legacy 238 项及 9 项执行审计通过，见 `legacy/sim-pmouc2o3/result.json`。两端各通过 514 项技术自测。Target TSan 和 ASan 各 38 项通过，含本任务 13 项、容量和多卡用例，见 `tsan/sim-g1us5ubi/result.json`、`asan/sim-ya1vum5b/result.json`。测试入口仅支持 Target Sanitizer，Legacy 并发等待只验证普通 Host。
- 独立架构检查含 GN 与迁移校验，完整性及静态检查通过，见 `architecture.log`、`integrity/sim-ar9cz0rq/result.json`、`static-checks.log`。仅向既有 topology_cases 登记本任务源文件，未新增依赖边。共享配置新增一项对照和两项反例。
- [交接记录](deliveries/P3.1-T01/001.json)仅覆盖 Account Host。SimCardRuntime 与产品 Provider 未接入，激活与主卡切换的冲突策略待产品确认，真实 Assignment 仍拒绝准入。真实设备执行、平台通知、占用对账与端到端均未验，未切换写权。T4 留给 sim-task 独立审核。

## 2026-12-27 P3.1-T01 第一次修订

- 保留 T2 提交 `a80c4d5a8774013d83fa4b1d051b3a7851bf33f7`。新实现提交 `754d3c9d3d78e2a519b0b0b1ddc33879ee311c06` 恢复公共普通请求在 Manager 验槽前写偏好的顺序。CMI 和公共入口的普通激活成功后均按完成计划触发 Manager 通知。申请租约前核对 Radio Domain，本步骤的异常租约按 NotSent 结算，释放失败保留核对责任。锁外取样后逐次检查并发回执，已确认的结束事实不回退。
- [修订验证记录](deliveries/P3.1-T01/revision.md)列出旧实现复现的七项失败。新实现上本任务 20 项 Target 与两项 Legacy 通过，覆盖第二次结算期间的结束信号和原租约重试。以下 Host 报告均来自上述干净提交，根目录为 `/home/wwz/coreService/coreService20261228/.sim-flow-runtime/reports/sim-reports-p3-1-t01/`。
- `SIM-ACTIVATION-ORDINARY-FORCE` 五行双端输出一致，Oracle 通过，见 `r1-both/sim-qwqav_97/result.json`。两个变体 `BV-TARGET-ACTIVATION-FORCE-WRITES` 与 `BV-TARGET-ACTIVATION-DB-FAILURE` 命中对应断言，恢复后通过，见 `r1-mutation/sim-6r4kesr1/behavior-mutate/result.json`。未运行历史回放，保留原有证明。
- Target TSan 与 ASan 各 45 项通过，见 `r1-tsan/sim-1yaurvyh/result.json`、`r1-asan/sim-1oudz6yl/result.json`。两端全量回归均通过，执行时未设筛选条件，未启用 Sanitizer。Target 481 项、8 项执行审计及 514 项技术自测见 `r1-target/sim-mwzfela9/result.json`。Legacy 238 项、9 项执行审计及 514 项技术自测见 `r1-legacy/sim-ojwa296z/result.json`。
- 独立架构检查含 GN 和迁移检查、完整性与静态检查通过，见 `r1-arch.log`、`r1-integrity/sim-ied10kh1/result.json`、`r1-static.log`。复验范围为 Account Host 端口，未接入 SimCardRuntime、产品 Provider 或系统通知，未验证设备端到端。真实 Assignment 维持冲突拒绝，激活与主卡切换策略待产品确认。T4 留给 sim-task 独立审核。

## 2026-12-27 P3.1-T01 第二次修订

- 沿用 T2 提交 `a80c4d5a8774013d83fa4b1d051b3a7851bf33f7`。实现提交 `af1569573d538467aa9d7757c82f7e57f056e7ee` 修正 CMI 普通非法槽返回值，保留内部 force 的无卡分支。结算时合并同效果内联重入，未结束时保持隔离，效果推进或并发信号可触发复核。
- [第二次修订记录](deliveries/P3.1-T01/revision2.md)列出旧实现复现的两项失败和验证边界。本任务 22 项 Target 与两项 Legacy 通过，覆盖连续内联重入以及第二、第三次取样期间的并发结束信号。以下 Host 报告都来自上述干净提交，根目录为 `/home/wwz/coreService/coreService20261228/.sim-flow-runtime/reports/sim-reports-p3-1-t01/`。定向报告见 `r2-focused-target/sim-oru4dqk8/result.json` 和 `r2-focused-legacy/sim-q839oc1s/result.json`。
- `SIM-ACTIVATION-ORDINARY-FORCE` 五行双端一致，Oracle 通过，见 `r2-both/sim-64d31ece/result.json`。变体 `BV-TARGET-ACTIVATION-FORCE-WRITES` 和 `BV-TARGET-ACTIVATION-DB-FAILURE` 命中对应断言且恢复通过，见 `r2-mutation/sim-avedi1ax/behavior-mutate/result.json`。未运行历史回放，原有证明不变。
- Target TSan 和 ASan 各 47 项通过，见 `r2-tsan/sim-0a18ib42/result.json`、`r2-asan/sim-fyk_5o0b/result.json`。两端全量回归均通过，未设筛选条件，未启用 Sanitizer。Target 483 项、8 项执行审计及 514 项技术自测见 `r2-target/sim-u7cqhxb1/result.json`。Legacy 238 项、9 项执行审计及 514 项技术自测见 `r2-legacy/sim-c7j7zti3/result.json`。
- 独立架构检查含 GN 与迁移检查，完整性及静态检查均通过，见 `r2-arch.log`、`r2-integrity/sim-i12hrjkt/result.json`、`r2-static.log`。本次验证限于 Account Host，未接入 SimCardRuntime、产品 Provider 或系统通知，未验证设备端到端。真实 Assignment 仍拒绝冲突，激活与主卡切换策略待产品确认。T4 留给 sim-task 独立审核。

## 2026-12-28 P3.1-T01 第三次修订与人工复核交接

- 沿用 T2 提交 `a80c4d5a8774013d83fa4b1d051b3a7851bf33f7`。实现提交 `fc473763e303fb3c0969855c0b00fa3132e219b1` 按原设备步骤核对单调发布的结束标记。第三次取样后在同线程发布结束会使旧快照失效，确认结束后原租约只释放一次。不同线程重复提交相同回执且设备未结束时，最多取样三次，原租约继续隔离。
- [第三次修订记录](deliveries/P3.1-T01/revision3.md)给出 FinalInlineEnd、ConcurrentEndEchoes 两项失败的原始报告和修复验证。以下九份 Host 报告均来自上述干净实现提交，根目录为 `/home/wwz/coreService/coreService20261228/.sim-flow-runtime/reports/sim-reports-p3-1-t01/`。定向 Target 24 项与 Legacy 两项通过，见 `r3-focused-target/sim-a5vxwnz1/result.json`、`r3-focused-legacy/sim-96x2mc1_/result.json`。
- 另用定向报告中同一份 Target 二进制，按用例单独启动进程，使用 `--gtest_repeat=100` 运行 FinalInlineEnd、ConcurrentEndEchoes、ReentrantEndSampling、EndDuringSecondSettlement 和 EndWithUnchangedEffect。500 次均通过，见 `r3-repeat-single.log`。
- `SIM-ACTIVATION-ORDINARY-FORCE` 五行双端输出一致，Oracle 通过，见 `r3-both/sim-tdcz1izf/result.json`。变体 `BV-TARGET-ACTIVATION-FORCE-WRITES` 与 `BV-TARGET-ACTIVATION-DB-FAILURE` 均检出且恢复后通过，见 `r3-mutation/sim-p_ysrno7/behavior-mutate/result.json`。保留历史回放证明，未运行回放。
- Target TSan 和 ASan 各 49 项通过，见 `r3-tsan/sim-163xllnr/result.json`、`r3-asan/sim-d9ac8dx0/result.json`。两端全量回归均通过，未设筛选条件，未启用 Sanitizer。Target 485 项、8 项执行审计及 514 项技术自测见 `r3-target/sim-kdmjsqze/result.json`。Legacy 238 项、9 项执行审计及 514 项技术自测见 `r3-legacy/sim-7z084wx0/result.json`。
- 独立架构检查含 GN 和迁移检查，完整性与静态检查通过，见 `r3-arch.log`、`r3-integrity/sim-3qcii7ik/result.json`、`r3-static.log`。仅验证 Account Host。接线时观察源须保证按原步骤和会话发布结束，标记存活至结算完成。SimCardRuntime、产品 Provider 与系统通知未接入，未验证设备端到端。真实 Assignment 仍拒绝冲突，激活与主卡切换策略待产品确认。
- 修订轮次已耗尽，按[交接记录](deliveries/P3.1-T01/001.json)转人工复核。T4 未签收，禁止合并。

## 2026-12-29 P5.1-T01 开通道与同 AID 复用

- T2 提交 `a1b7c1352303ba6ec4056e1cb5374d011c3a8aba` 通过真实 EsimManager 和 EsimFile 刻画开通道，Host RIL 控制回包。原有测试断言未变。零和负通道号均提前唤醒，五秒超时后到达的成功回包触发原文件关闭通道 13。另验证普通文件持有通道时由低优先级文件提交通知请求。T2 定向报告见 `t2/sim-7216lxsc/result.json`。
- T3 提交 `00d686f8e88a3aa169adc9f51ba9756f3b13043f` 按 LD-19 在发令前登记等待。Card 根据原请求、尝试和会话代次核对回包，锁外通知，等待结束与通道合法性分别判断。独占等待八秒，允许同 AID 复用时等待五秒。清理期间保留原设备责任，核实结束和可复用证据后方可再次准入。已核对[设计](deliveries/P5.1-T01/design.json)、函数契约、所有权、锁与回调、停止与排空。在现有 runtime_contracts 登记源文件，无新增依赖边。
- 下列 Host 验证均基于上述干净 T3 提交。报告根目录为 `/home/wwz/coreService/coreService20261228/.sim-flow-runtime/reports/sim-reports-p5-1-t01/`。`SIM-EUICC-CHANNEL-OPEN` 两端九行结果、开通次数、可用通道和多余关闭目标一致，Oracle 通过，见 `both/sim-yo895bwf/result.json`。Legacy 的异 AID 冲突和失败唤醒、Target 的迟到成功、零通道号和复用共五个变体均命中预期断言，恢复后通过，见 `mutation/sim-3hpel7ll/behavior-mutate/result.json`。保留历史回放证据，未执行回放。
- Target 四项用例分别通过 TSan 和 ASan，覆盖超时与回包竞争、换卡、停止、内联应答和真实 SimResourceBarrier 上的共享域互斥，见 `tsan/sim-rz_s4fte/result.json`、`asan/sim-4mybs8q7/result.json`。全量回归未设筛选条件，未启用 Sanitizer。Target 531 项、8 项执行审计和 587 项技术自测通过，见 `target-full/sim-jewl7h5a/result.json`。Legacy 257 项、9 项执行审计和 587 项技术自测通过，见 `legacy-full/sim-fxws0s5_/result.json`。
- 独立架构检查含 GN 与迁移检查，完整性及静态检查通过，见 `architecture.log`、`integrity/sim-8i4nfh8d/result.json`、`static.log`。双端及变体复验命令在任务台账的 `compatibility_testing.commands` 中。准入时使用上列双端报告和 `behavior-mutate/result.json`。
- [交接记录](deliveries/P5.1-T01/001.json)仅覆盖 Card Host 组件。P5.1-T02 负责 APDU 分片、正常关闭与重试，P5.2-T01 负责通知内容、序号及错误。未接入产品，普通、低优先级和 ARA-M 的实际物理域与终止证据留待 P7.3 和 RIL/HDI 联验。Legacy 保持生产写权，T4 由 sim-task 独立审核。

## 2026-12-29 P5.1-T02 APDU 与普通关闭

Card 在 `addbbd518832ef0ecb856db78a8477ba0dace1fb` 先刻画 Legacy，再以干净的 `41e35e9279fcf2b8c723a9aefd78a9b2807241ed` 验证 T3。[短设计](deliveries/P5.1-T02/design.json)和[组件交接记录](deliveries/P5.1-T02/001.json)仅覆盖 Host。生产写权仍在 Legacy，T4 由独立会话处理。

### 已核对的行为

- `LegacyEsimHost.ApduAndClose` 经真实 `EsimFile::SendApduData` 与 `ObtainPrepareDownload` 验证五行。自定义头的原始发送保留 6103 与响应字节。立即 FAIL 关闭后报 10006。异 AID 关闭报 10004。首次关闭提交被拒、第二次回执迟到时，两次各等 4 秒，本地返回 0，随后再关报 10004。
- 276 字节编码体发 255 和 21 字节两片。长响应 6103 原路续读 3 字节，9000 合并，9001 的载荷不合入。首片静默 20 秒后没有尾片，Prepare 返回默认空结果并发起关闭。该路径与原始发送等待超时的 10007 分开验证。
- `SimEuiccChannel` 在同一锁内校验会话、原租约、调用步骤和设备序号。按 LD-19 先登记等待，再交给锁外执行方。续读不延长当前片的截止时间。接入时宿主须按文件串行完成选择和首次发送，新的同 AID 授权覆盖尚未使用的选择。
- 本地关闭结清后只保留原路设备核对所需的身份。设备能证明第一次关闭已结束且未生效时才可再发。效果未知时留在原路等满本地预算，不因超时解除物理占用。Stop、等待返回、实体复用与最终 Drain 分别验证。对照范围不包含真实设备对重试资格的判定。
- 搜索部件内通道构造、使用点和 GN 登记，原调用方为 P5.1-T01 的 Host 用例。没有改动公开接口、IDL、产品接线、设备屏障或编解码库。新增用例单独追加，未改旧夹具或断言。复核英文函数契约、锁边界、回调借用与线程汇合。共享测试场景、变体、能力登记和 SIM-048 测试缺口交独立审核。

### Host 验证

原始报告根目录为 `/home/wwz/coreService/coreService20261228/.sim-flow-runtime/reports/sim-reports-p5-1-t02`。以下相对位置均指向该目录。Host 测试使用 `test.py`、磁盘构建目录和 `--jobs 3`。独立 GN 检查使用脚本内置并行度。编译参数及依赖见各组的 `build.json` 或 `result.json`。

| 验证 | 结果 | 原始记录 |
| --- | --- | --- |
| `run --backend both --filter SIM-EUICC-APDU-CLOSE --full-evidence --compare-with-oracle` | 5 行一致，Oracle 通过 | `both/sim-farq9joy/result.json` |
| 同一通道的 `SIM-EUICC-CHANNEL-OPEN` 双端回归 | 九行和 Oracle 通过 | `open-regression/sim-ot0jquxg/result.json` |
| `mutation --filter` 加本任务登记的六项变体 | 2 项 Legacy、4 项 Target 均被检出，恢复后通过 | `mutation/sim-8q5ilyuf/behavior-mutate/result.json` |
| `run --backend target --filter 'MigrationP51T02.*' --sanitizer tsan` | 7 项通过 | `tsan/sim-u_iysot2/result.json` |
| 同组 `--sanitizer asan` | 7 项通过 | `asan/sim-2n_8evzt/result.json` |
| `all --backend target` | 538 项，执行审计及全流程通过 | `target/sim-ttkb2gsn/result.json` |
| `all --backend legacy` | 258 项，执行审计及全流程通过 | `legacy/sim-3hfjaiwh/result.json` |
| `integrity` 及静态检查 | 通过 | `integrity/sim-jhs75u49/result.json`、`static-code.log` |
| `run_architecture.py --with-gn --migration` | 通过 | `architecture.log` |

- `sim_primary_slot_real_test` 的 SHA-256 为 `63e787fae52a33584e274c36ba57b4e1474d79dcf75d32f8a510eb3703725bf5`。
- `sim_test_target_host` 的 SHA-256 为 `3a461f68b04a696f00b0ec33a759ecd692531a15b8a5b79e488f9adeb35e342d`。

P5.2-T01 继续通知内容、序号及错误解码，P5.3 继续 Profile 操作。P7.3 需与 RIL/HDI 核实普通文件、低优先级文件与 ARA-M 的物理域、终止和复用证据。没有运行产品树、原生平台或真机验证。

## 2026-12-29 P3.2-T02 Core 与 eSIM 同键偏好

- T2 提交 `0cdbea799a824756476251c2d36a61361f1a2709` 仅追加两项 Legacy Host 刻画并登记结果。Core、Profile、Core 在原调用节点依次写入 true。有效 File 返回卡错误后仍有偏好写入，权限或入口条件不满足时无写入。保留 Manager 错误与 Profile 外层结果，见[原始观察与并发反例](deliveries/P3.2-T02/verification.md)。
- T3 被测提交 `59ba566369b9911f64d4011c14d9721205c31b5c` 在 Role Assignment 内核对原 `SimStepRef` 的 Owner、运行代次、步骤及尝试号。持有写集的原步骤沿用父资格，独立提示只申请偏好键。相交提示保存在关闭快照中，未增加等待、丢弃提示、旁路写入或改变外部返回。父请求先完成时仍按原写票核对迟到回执。通知内已可读 Primary、Data 投影，独立 Voice、SMS、Data 可继续写入。
- 干净提交的报告根目录为 `/home/wwz/coreService/coreService20261228/.sim-flow-runtime/reports/sim-reports-p3-2-t02/`，汇总见 `verification-summary.json`。九个 Both 场景和 Oracle 均通过。新场景 `SIM028-CORE-PROFILE-PREFERENCE` 三行一致，见 `both/sim-7ewd88km/result.json`。其余含 SIM-025 至 SIM-028 四个既有场景及四个 SIM-CMI 场景，空槽 Data 仅有 CD-ROLE-02 已批准的两条 Legacy 广播差异。
- Legacy 变体 `BV-ESIM-FAILURE-SKIPS-PREFERENCE` 与 Target 变体 `BV-PROFILE-WRONG-PREFERENCE` 均命中预期断言，恢复后通过，见 `mutation-legacy/sim-my4rcjjn/behavior-mutate/result.json`、`mutation-target/sim-zs7dnpc4/behavior-mutate/result.json`。历史回放证明原样保留。七项 Target TSan 通过，见 `tsan/sim-96amgsv7/result.json`。
- 无筛选、无 Sanitizer 的两端全量回归通过。Target 534 项、8 项执行审计和 587 项技术自测见 `all-target/sim-rwizepir/result.json`。Legacy 258 项、9 项执行审计和 587 项技术自测见 `all-legacy/sim-to_y98zf/result.json`。独立 GN 与迁移架构检查、完整性及八项静态检查通过，见 `architecture.log`、`integrity/sim-8cpyjwcl/result.json`、`static-summary.txt`。
- [交接记录](deliveries/P3.2-T02/001.json)限于 Host 组件。依[偏好键准入约束](reference_archive/architecture/SIM_Target_Architecture_Design_v1.2.md#af1-preference-admission)，AF1-13 冲突提示最终何时写入仍需产品时序证据和架构确认。真实 `services/core/` 与 eSIM 入口接线、写权切换和设备验收留给 P6.3-T02/P7.3。T4 待独立审核。

## 2026-12-29 P5.3-T01 服务端认证与下载准备

Card 在 `aaaed51341deefbe0308be79a9198c36d9ea0f55` 刻画 Legacy，以干净提交 `407d75a95f93f16dfbfd5ba8a7eb7b13aa38fe8a` 验证 Target。[短设计](deliveries/P5.3-T01/design.json)和[交接记录](deliveries/P5.3-T01/001.json)覆盖 Host 卡侧步骤。独立 T4 和产品接入尚未执行。

- T1 核查 CoreManagerInner、EsimManager 到 EsimFile 的转发。特性关闭、非法槽和缺失文件保留在原入口。有效文件外层返回成功，开通道失败透传内码，Prepare 编码失败为 10006。认证的 A1 需非空事务标识和整数错误码，成功回大写十六进制。Prepare 仅折叠正错误码，零码或缺少错误节点时保留 Base64 响应。旧文件分片在提交前清等待标志，超时结束等待并尝试关闭。
- T2 按本次 USER_DECISION_T2_LEGACY_ESIM_TEST 在 legacy_esim_host_test.cpp 末尾追加独立用例，已有测试不变。真实 EsimManager 和 EsimFile 经受控网络查询、参数服务及 RIL 返回，验证固定槽 1 的合成 IMEI、实际请求字节、错误分支、两次真实 20 秒等待和无效路由的输出保留。详见 `t2-confirm/sim-brre0z02/result.json`。
- T3 复用 SimEuiccChannel、原请求上下文和设备屏障。按 [LD-15](SIM_Identity_and_Data_Decisions.md) 匹配产品域、端口、修订及会话，缺失、冲突和旧代均无开通道和认证发送。按 LD-19 在允许内联回包前登记等待。检查同号异卡、端点切换、原父请求和等待者、分片与续读、旧关闭回执、停止竞态、真实结束证明和长度边界。双端只比较等价的合成单端点，诊断只记行名、计数、内码及比对结论。
- 共享登记限本场景、五项变体、既有 runtime_contracts 源文件和生成目录。复核新增类型、函数契约、锁顺序、借用期限、原票结清及敏感数据路径。未改外部接口、写权、Golden、Oracle、公共通道或 Legacy 生产代码。

共享文件和 SIM-049 的 T3 刻画缺口关闭需独立复核。LD-15 沿用已批准的端点映射，LD-19 沿用已覆盖的请求关联，没有新增自主业务裁决。

原始报告位于 `/home/wwz/coreService/coreService20261228/.sim-flow-runtime/reports/sim-reports-p5-3-t01`。下表位置相对该目录。Host 使用 `test.py`、磁盘缓存和 `--jobs 3`。具体变体命令见本任务的 `compatibility_testing.commands`。

| 验证 | 实测结果 | 记录 |
| --- | --- | --- |
| `run --backend both --filter SIM-EUICC-PROVISIONING --full-evidence` | 17 行一致，Oracle 通过，无豁免 | `both/sim-tdr7o2gi/result.json` |
| `mutation --filter` | Legacy 2 项、Target 3 项均检出并恢复 | `mutation/sim-om545b9x/behavior-mutate/result.json` |
| `MigrationP53T01.*` TSan | 8 项（8 PASS） | `tsan/sim-85_v25yo/result.json` |
| `MigrationP53T01.*` ASan | 8 项（8 PASS） | `asan/sim-o2cm27ud/result.json` |
| `all --backend target` | 560 项（560 PASS），执行审计通过 | `all-target/sim-2hioz0j_/result.json` |
| `all --backend legacy` | 263 项（263 PASS），执行审计通过 | `all-legacy/sim-l38i4gwe/result.json` |
| `integrity` 与静态检查 | 通过 | `integrity/sim-27stawrt/result.json`、`static-code.log` |
| `run_architecture.py --with-gn --migration` | 结构、语言、负控与 GN 通过 | `architecture.log` |

- `sim_primary_slot_real_test` 的 SHA-256 为 `4d31c5c1695b4054ef1ef715b22cc7f9ca0b520215c0cc86aa3a4b47eae5a69d`。
- `sim_test_target_host` 的 SHA-256 为 `782981fc1afbecd633bb3e7fd7836d08dcd1cb76bd5fc31db1a219931477519a`。

Legacy 另有两条 SkipFlow 负控，分别按预期产生 UNSUPPORTED 和 BLOCKED，未计入 263 项业务结果。

BPP 安装由 P5.3-T02 承接，CA 和事件另由 P5.4 处理。高层任务仍由外部 66250 编排。未验证原生平台、真实证书、卡侧设备、产品映射、失败码和重试策略，留待 P5.4-T02 与 P7.3 联验。Legacy 保持生产写权。

## 2026-12-29 P5.3-T01 第一轮修订，认证上下文长度与错误顺序

- 针对 `407d75a95` 的审核反馈，用 `MigrationP53T01.BuilderAndResponseBoundaries` 复现错误。matchingId 为 10237 字节时，完整服务器字段和空 serverSigned1 均触发了 TRANSMIT，模拟卡成功应答后原实现误报 0。修复前的失败记录见 `red/sim-och43yky/result.json`，修复后的开发验证见 `green/sim-7dwys88h/result.json`。两次开发运行均有工作区改动，正式证据取自下列干净提交。
- 依据 [EsimFile::AuthenticateServer](../services/sim/src/esim_file.cpp#L2987)、[ProcessAuthenticateServer](../services/sim/src/esim_file.cpp#L3049) 和 [Asn1Builder::Asn1Build](../utils/codec/src/asn1_builder.cpp#L150)，子节点 10240 字节上限含一字节标签和三字节长度。Target 在解析服务器字段前独立构造设备上下文，通过可选命令区分上下文失败与外层构造失败。原请求在开通道前登记失败状态，开通道被拒时仍优先返回 10002。获准后，上下文失败只发起关闭，按原会话结清 10006，无认证 APDU。
- [Target 边界用例](../services/multisim/test/cases/target/migration/p5_3_t01_test.cpp#L540) 验证完整服务器字段下的 10197 字节非空命令、10198 和 10236 字节空 STORE DATA、10237 字节直接关闭，以及超长服务器节点的空命令。首个字段为空时，10236 字节保留外层前缀，10237 字节仍直接关闭。检查原请求关联、关闭后结果和设备排空。这组长度反例属于 Target 专项，双端共用的 17 行场景保持原样。
- 复核函数契约、空值与空载荷、失败优先级及开通道重入，沿用原有锁顺序和设备租约。仅修改 Card 本地实现、Target 测试和生成的流程索引。Legacy、共享场景、变体、Oracle 和产品接口保持不变。

T2 保留 `aaaed51341deefbe0308be79a9198c36d9ea0f55`。T3 以 `096d0b1f82c94723af5630eb0609be7ca097f0f0` 重跑，以下位置相对 `/home/wwz/coreService/coreService20261228/.sim-flow-runtime/reports/sim-reports-p5-3-t01/refine-1`。Host 命令使用磁盘缓存和 `--jobs 3`。两端全量均无筛选或 Sanitizer，命令及执行审计通过。

| 验证 | 实测结果 | 记录 |
| --- | --- | --- |
| 认证与 Prepare 边界全证据 | `BuilderAndResponseBoundaries` 通过 | `boundary/sim-ncx7p1gy/result.json` |
| Both 全证据 | SIM-EUICC-PROVISIONING 17 行与 Oracle 一致 | `both/sim-92wtyoy6/result.json` |
| 定点变体 | Legacy 2 项和 Target 3 项均检出，恢复后均通过 | `mutation/sim-y61dq3e_/behavior-mutate/result.json` |
| TSan 和 ASan | 各 8 项通过 | `tsan/sim-gt1taq0c/result.json`、`asan/sim-curqm4fs/result.json` |
| Target 全量 | 560 项通过 | `all-target/sim-6imuhw38/result.json` |
| Legacy 全量 | 263 项通过 | `all-legacy/sim-be62qk80/result.json` |
| 完整性及静态检查 | 通过 | `integrity/sim-z6g7ef2o/result.json`、`static-code.log` |
| 架构及 GN | `--with-gn --migration` 通过 | `architecture.log` |

双端报告中的二进制 SHA-256 如下。

- `sim_primary_slot_real_test` 为 `4d31c5c1695b4054ef1ef715b22cc7f9ca0b520215c0cc86aa3a4b47eae5a69d`。
- `sim_test_target_host` 为 `3b79f29eac43cd053a0c426df87ed063bd23e9f86568f029bab121e12e1bcef5`。

独立 T4 仍待执行。验证范围限于 Host 组件，未接入产品编排，未验证原生平台、真实证书或设备，生产写权仍归 Legacy。

## 2026-12-29 P5.2-T01 EID、库存、端口及卡通知

- T2 `dc3180289ae7df3fa8ae9781658cc1e93dedbfb6` 通过真实 EsimManager 刻画 EID 命中、库存清空、端口切换和两组文件各自超时。独立编译关闭特性后，槽 0、2 和 -1 的八个查询与通知入口均返回 83886123 并保留输出。见[复现脚本与原始输出](deliveries/P5.2-T01/verification.md)。
- T3 `e86c09e2ffa05f6c21a2d7df58f364c313b9cfa7` 在 Card 内按卡应用代次隔离请求与缓存。普通端口在开通失败后仍可读，低优先级批量取回更新列举缓存并交付空结果，单条按序号读回，移除保留卡错误。详见[同代回读反例](deliveries/P5.2-T01/risk.md)。
- 报告根目录为 `/home/wwz/coreService/coreService20261228/.sim-flow-runtime/reports/sim-reports-p5-2-t01`。双端 13 行与 Oracle 一致，六个变体均检出并恢复。TSan 和 ASan 各八项通过。无筛选、无 Sanitizer 的 Legacy 全量 264 项、Target 全量 560 项及执行审计均通过。完整性、静态检查、独立 GN 与迁移架构验证通过。原始路径与二进制摘要见 `verification-summary.json`。
- [交接记录](deliveries/P5.2-T01/001.json)限定 Host 组件。产品接线、实际特性矩阵、物理域及真卡仍待联验，保持 Legacy 写权。T4 待独立审核。

## 2026-12-29 P5.3-T02 BPP 解析及分片安装

T2 `dab0486c6e4d7351022e9391c52feb7f61282821` 在原 [Legacy 用例](../services/multisim/test/cases/internal/legacy_esim_host_test.cpp) 末尾追加两项刻画。受控 RIL 驱动真实 EsimManager 和 EsimFile，包含 20 秒无回包等待。T3 `306efe3afe2b8342d0a143b3d7844b348e8c01ff` 在 Card 普通文件内实现 SIM-050.BPP。外部 66250 任务继续持有上层调用者。

- 依据 [开通道与重置顺序](../services/sim/src/esim_file.cpp#L1787) 和 [分段规则](../services/sim/src/esim_file.cpp#L2114)，[编解码](../services/multisim/card/esim/provisioning/provisioning_codec.cpp#L367) 拒绝 C9、缺失或空 A3。非空 A3 无有效 86 时仍发送段头。按协议顺序取各段，每段独立按 255 字节分块和编号。
- [本地安装](../services/multisim/card/esim/provisioning/euicc_provisioning.cpp#L75) 先登记再发送，复用同一 ISD-R 租约。续读保留首块期限。状态字错误和空回调唤醒后可继续，等待超时停发。开失败只更新同文件旧结果的错误码，开成功重置。保留安装错误优先级和逐字段输出，单独标记本次完整通知。
- [Target 用例](../services/multisim/test/cases/target/migration/p5_3_t02_test.cpp) 覆盖换卡、同通道号重用、关闭与回执竞争、错步骤和过时计时器。核对函数注释、锁外重入和设备释放。停机后只结清原请求，设备结束和写入效果仍需各自确认。见 [P53T02-LOCAL-01](deliveries/P5.3-T02/verification.md)。

以下结果来自干净 T3 提交，位置相对 `/home/wwz/coreService/coreService20261228/.sim-flow-runtime/reports/sim-reports-p5-3-t02`。Host 使用磁盘缓存和 `--jobs 3`。两端全量均使用 `test.py all --backend` 指定单端，未加筛选或 Sanitizer。BPP 定点变体仅运行本任务登记的六项。Legacy 全量自带的基线变异和恢复检查通过，已有历史回放记录保留。

| 验证 | 实测结果 | 记录 |
| --- | --- | --- |
| Both 全证据 | SIM-EUICC-BPP 双端 24 行与 Oracle 一致 | `sim-yzu88e4i/result.json` |
| 定点变体 | Legacy 2 项、Target 4 项均检出，两端恢复后通过 | `sim-8dmru71u/behavior-mutate/result.json` |
| TSan | 6 项通过 | `sim-yxi5y5yb/result.json` |
| ASan | 6 项通过 | `sim-ka5gt406/result.json` |
| Target 全量 | 566 项通过，8 组执行审计通过 | `sim-3l0u435l/result.json` |
| Legacy 全量 | 265 项通过，9 组执行审计通过 | `sim-qzhmjj33/result.json` |
| 完整性 | 文档引用及完整性通过 | `sim-ncgglea8/result.json` |
| 静态检查 | 命名、架构、索引、任务板及证据等 12 项通过 | `static-code.log` |
| 架构及 GN | 独立 `--with-gn --migration` 通过 | `architecture.log` |

双端实测二进制 SHA-256 为 `sim_primary_slot_real_test` 的 `61c7fa308b6612d62a5c44b000a529428572b8b3089862aff740f9f3b61f5094` 和 `sim_test_target_host` 的 `d9ba4abc9d55c0eada310d558b0d4190e25c89334ad69392478106d906a31ac9`。

范围为 Host 组件，待独立 T4。P5.4-T01 核对双返回和 Profile 事件，P5.4-T02 核对外仓接线。P7.3 联验原生安装和 Profile 实际可用性。生产写权仍归 Legacy。

## 2026-12-29 P3.3-T02 DSDS、M0/M2 与厂商换槽

T2 刻画提交为 `9a9f8212fc38a72de10b6d6575b4d155f81dd4c8`，T3 被测提交为 `8f6e0cec40775f0190cc445cad6e71e6e6990aa0`。Host 仅验证 Primary 策略组件，独立 T4 未执行。

- T2 在 `shutdown_test.cpp` 末尾追加三个独立 Legacy 用例。通过真实 Manager 和 Controller 区分 DSDS 初始化参数、无控制器、缺失 EXT、先验卡及普通和免重启 VSIM 门禁。测试期间的 VSIM 查询在调用后恢复。提交前按测试脚本单跑三项并与原主卡成功、失败和映射清理共六项组测，分别见报告目录中的 `t2/sim-hdkqa_dv/result.json` 和 `t2-group/sim-td43cbvj/result.json`。
- Target 只在 Primary 内保存实例级 DSDS 值并生成计划。初始化参数为 1 时固定读 V2，其他情况下读取写入的原值。独立 M0/M2 缺扩展返回 -1。特殊槽有卡时，即使扩展缺失也只保存 -1 的等待意图，返回成功并计划 10 秒后检查，不立即写主卡、发通知、联动默认 Data 或重试。
- 设备支持且已开启卫星功能，或正在映射时，计划 5 秒后复查。只有自动复查可把非负目标作为用户请求消费。Target 另用稀疏目录、过期绑定和成员路由修订验证目标。普通三阶段失败才按原规则恢复有效旧参数并安排重试，间隔 1 秒，最多 5 次。成功或保存主卡时沿用原通知与默认 Data 顺序。

报告路径相对 `/home/wwz/coreService/coreService20261228/.sim-flow-runtime/reports/sim-reports-p3-3-t02`。下列 Host 报告均来自干净的 T3 提交。全量回归按后端独立执行，未指定筛选或 Sanitizer。保留原有历史回放证据。

| 验证 | 实测结果 | 报告 |
| --- | --- | --- |
| 新增 Both | DSDS、厂商换槽与 VSIM 共 14 行，双端与 Oracle 一致 | `both/sim-34rhn6oz/result.json` |
| 既有主卡 Both | C0、B 和 C1 共 6 项，含失败、超时和恢复，双端与 Oracle 一致 | `both-radio/sim-wsa5of57/result.json` |
| 映射 Both | 标志顺序、按槽清理共 2 项，双端与 Oracle 一致 | `both-mapping/sim-85lzcs5i/result.json` |
| 协议 Both | 互斥、超时隔离、成员路由冻结共 3 项，双端与 Oracle 一致 | `both-protocol/sim-qowshlmu/result.json` |
| 定点变体 | Legacy 和 Target 各 3 项均检出并恢复通过 | `mutation/sim-q3qhudyk/behavior-mutate/result.json` |
| TSan | Primary 策略与异步主卡共 103 项通过 | `tsan/sim-4bt1mjfd/result.json` |
| Target 全量 | 581 项通过，8 组执行审计通过 | `all-target/sim-h7z92p4m/result.json` |
| Legacy 全量 | 271 项通过，9 组执行审计通过 | `all-legacy/sim-kk66jsf2/result.json` |
| 完整性 | 文档引用和完整性通过 | `integrity/sim-0bgycevh/result.json` |
| 静态检查 | 源表、命名、接口、目录、任务板、决策和证据等检查通过 | `static-code.log` |
| 架构及 GN | 独立 `--with-gn --migration` 通过 | `architecture.log` |

新增 Both 的二进制 SHA-256 为 `sim_primary_slot_real_test` 的 `4fda3bf6d056eb8138afb26ab512a4e2aba7eea33505f27e51dd8248311b68f6` 和 `sim_test_target_host` 的 `03dffcd3c0e994f336ec2c8a1eeed192b2199f6c19c23e4975a175affb45fe23`。

真实换槽执行仍未接入。`role_assignment/assignment_service.cpp:474` 拒绝 `VendorRouteMapping`，`account/topology_service.cpp:73` 的 `BeginRouteMapping` 返回空值。P6.3-T02 由 Role Assignment、Account 和 EXT 桥协作接入执行、调度和回执。P7.1 核对外部厂商 EXT 库、DSDS 与 VSIM 配置和真实映射。P7.3 联验设备稳定、驻网及默认 Data。Host 以显式输入覆盖厂商返回值和产品拓扑，未调用真实厂商库。生产写权保持在 Legacy。

## 2026-12-29 P5.2-T02 Profile 变更及恢复键

T2 `16ba98d5e4267003d43a599a4f8cb0dfa95b34ae` 在 [Legacy eSIM 用例](../services/multisim/test/cases/internal/legacy_esim_host_test.cpp) 末尾追加两项独立刻画，经过真实 EsimManager、EsimFile 和受控 RIL。六个独立文件实际等待 20 秒，取消超时为 10007，其他五项为 10000。T3 `ef6e1e6951afab167120cb7923012160ab9cfd87` 在 Card 普通文件实现 SIM-051.PROFILE 和 SIM-053.COMMANDS。

- [文件停用](../services/sim/src/esim_file.cpp#L832) 在开通道前按槽选择 `persist.telephony.last_deactive_profile_slot0` 或 `persist.telephony.last_deactive_profile_slot1`。[管理入口](../services/sim/src/esim_manager.cpp#L108) 在文件返回后产生 `persist.telephony.last_deactive_profile`。Host 在两次输出之间更换订阅，核对 401、402 到 901、902 的变化。写入失败、开通失败、卡错仍保留两个时点。无文件时无输出。
- [Card 普通文件](../services/multisim/card/esim/profile/euicc_profile.cpp) 按 LD-19 先登记再发送，按 LD-26 保留失败时的恢复提示。切换保留偏好继续条件。删除、改名、取消、地址和重置复用原请求和独占通道。[编解码](../services/multisim/card/esim/profile/profile_codec.cpp) 复核 MEP 刷新分支、取消原文、地址字段和重置位串。
- [Target 用例](../services/multisim/test/cases/target/migration/p5_2_t02_test.cpp) 覆盖同代地址缓存、双结果、停止和晚回、换代、超时竞争、稀疏槽和原资源占用凭据。复核注释、借用期、锁外回调及清理职责。观察者与 Host 设备驱动的验证边界见 [P52T02-LOCAL-01](deliveries/P5.2-T02/verification.md)。

下列证据来自干净 T3 代码提交。路径相对 `/home/wwz/coreService/coreService20261228/.sim-flow-runtime/reports/sim-reports-p5-2-t02`。Host 使用磁盘缓存和 `--jobs 3`。两端均单独执行 `test.py all --backend`，无过滤或 Sanitizer。变体仅选择本任务七项，保留原有历史回放证据。

| 验证 | 实测结果 | 记录 |
| --- | --- | --- |
| Both 全证据 | SIM-EUICC-PROFILE-CHANGES 双端 20 行与 Oracle 一致，零差异 | `both/sim-ry0nm7lv/result.json` |
| 定点变体 | Legacy 2 项、Target 5 项全部检出，两端恢复后通过 | `mutation/sim-ac6z7mbn/behavior-mutate/result.json` |
| TSan | Profile 读写 15 项通过 | `tsan/sim-zngsk0rz/result.json` |
| ASan | Profile 读写 15 项通过 | `asan/sim-4m1uenxs/result.json` |
| Legacy 全量 | 270 项通过，9 组执行审计通过 | `legacy/sim-r5w50xyx/result.json` |
| Target 全量 | 581 项通过，8 组执行审计通过 | `target/sim-vykfve8c/result.json` |
| 完整性 | 文档引用及完整性通过 | `integrity/sim-iyzdnc76/result.json` |
| 静态检查 | 命名、结构、源码列表、流程目录、任务板、决策、设计与证据等通过 | `static-code.log` |
| 架构与 GN | 独立 `--with-gn --migration` 通过 | `architecture.log` |

双端二进制 SHA-256 为 `sim_primary_slot_real_test` 的 `4fa84c9591c02d217e25ef84952be79972ac2c4875ca2989423d84d41a83304d` 和 `sim_test_target_host` 的 `12ceb1f5bd2a489b8db474836f884ecc72c5d2471ee26001300df64f83f5cf57`。

本次交付止于 Linux Host Card 组件，待独立 T4。按用户方案 2，P1.3-T01 负责账户标签持久化及恢复，P5.4-T01 和 P6.3-T02 负责双返回、服务回调、偏好和实际跨 Owner 参数写入。66250 仍由外仓编排，真实 eUICC 与重置恢复留待 P7.3 联验。生产写权仍归 Legacy。

## P4.6-T01　ARA-M 规则与证书匹配（2026-12-30，T3）

Card 组件按响应保存有序规则。FF40 头读失败时返回空快照并标记拒绝，内层坏规则只截断未完成部分。C1 和 DB 必须出现，DB 内容不参与匹配。省略 CA 时继承同一列表的上一包名，空 CA 显式清除。可用时会修剪调用者字段两端的空白，按原文比较摘要及非空包名。无卡优先返回 NO_SIM_CARD 并将权限写为 false。可用但未命中时返回 SUCCESS 并写为 false。

可信基线为 `145d1c979df65ccc935e7aba410f57b7ff544adf`。变基后的 T2 为 `99547cba55f3448b4d86c8dd6e422c6aeea0d073`，T3 被测代码为 `bc9d54b77833ed79324fc395a2e97197b5f7071e`。两次提交之间的生产和 Target 测试补丁 SHA-256 与[原定向报告](deliveries/P4.6-T01/verification.md)一致。该报告记录的是变基前的父提交，以下验证均针对变基后的干净 T3。对应决策为 P46T01-LOCAL-01 和 P46T01-BOUNDARY-01，版本 2026-12-20.1。

原始报告保存在工作树外 `/home/wwz/coreService/coreService20261228/.sim-flow-runtime/reports/sim-reports-p4-6-t01/bc9d54b77`。各项命令、日志和退出码分别见同名的 `.cmd`、`.log` 和 `.exit` 文件。Host 使用预置依赖和 3 个构建任务，未设置 `SIM_GOVERNANCE_TRUSTED_BASE`。

| 检查 | 实测 | 相对报告路径 |
| --- | --- | --- |
| 双端与 Oracle | SIM-CARRIER-RULES 28 行和 SIM-CARRIER-PRIVILEGES 20 行，逐行一致 | `both/sim-7sr4byu_/result.json` |
| 定点变体 | Legacy 3 个、Target 6 个均在预期断言检出，恢复后通过 | `mutation/sim-h4h9_njj/behavior-mutate/result.json` |
| TSan | MigrationP46T01 全部 5 项通过，包括旧快照并发读取 | `tsan/sim-zfv0r_mp/result.json` |
| C++17 可移植性 | Clang 21 配合 libstdc++ 14 头文件检查生产和两端测试，生产禁用异常及 RTTI | `gcc14.log` |
| 独立 ASan、LSan、UBSan | 同一组 5 项 Target 用例通过，含 255 字节值、截断、负长度及内嵌零字节 | `sanitized.xml` |
| Legacy 全量 | 285 项通过，9 组执行审计通过，退出码 0 | `legacy/sim-r51g8pr4/result.json` |
| Target 全量 | 614 项通过，8 组执行审计通过，退出码 0 | `target/sim-83itrx17/result.json` |
| 架构 | 独立 `--with-gn --migration` 通过，历史基线、语言、结构、规则与 GN 均通过 | `architecture.log` |
| 完整性 | 文档引用与完整性通过 | `integrity/sim-p_tclixy/result.json` |
| 静态检查 | 生产与测试清单、流程目录、结构、生产与测试命名、引用、设计、任务板和决策检查通过 | `manifest.log`、`case-sources.log`、`catalog.log`、`structure.log`、`cpp-naming.log`、`test-naming.log`、`references.log`、`design.log`、`board.log`、`decisions.log` |

两次全量回归均未加筛选或 Sanitizer 参数。双端构建的 `sim_primary_slot_real_test` 和 `sim_test_target_host` 的 SHA-256 分别为 `4ae7cc6ba067cbc4fe2ecdb76aa959c62a072d21983205e1d38c39ca55d5c431` 和 `b461539535412c5c992e2c225a2957ec077e93eef32cac7e15e927252cd41c51`。本卡没有登记历史缺陷回放，原有回放证据保留。

按 USER_DECISION_T2_LEGACY_ESIM_TEST，在 Legacy 测试末尾独立追加两个用例，真实控制器使用同步模拟 RIL，每行注销观察者，最后关闭状态管理器。共享输入按固定摘要对照，新增场景和变体不改原断言。负长度只在 Target 边界用例验证。已核对函数注释中的输入借用期、权限输出、同列表包名继承、快照所有权和并发读取条件。

[交接记录](deliveries/P4.6-T01/001.json)仅声明 Linux Host 组件范围，待独立 T4。P4.6-T02 负责通道、复查、晚回和退订，P7.3 验证真实证书、卡内规则与产品权限。未接线公开入口，未改变生产写权。

## 2026-12-30 P5.4-T01 本地双返回及 Profile 事件

本轮从 `145d1c979df65ccc935e7aba410f57b7ff544adf` 验证重基后的 T2 `8b3ccbee0514fe37a0783f6b1219abea35ae5ab7` 和 T3 `4b41844e76cd2ef43aca881ea10c23de250a1c57`。[原始验证记录](deliveries/P5.4-T01/verification.md)保留初次取证时的基线、父提交和复跑命令。本次对 T2 至 T3 的 Card eSIM 和 Target 用例补丁重新计算 SHA-256，仍为 `a9b2b1bb7af5acc7f63c5326c628ffaa77187991eccd8bf1cff6ee03eb6cda06`。本轮验收使用下表的新报告。

- [Legacy 管理器](../services/sim/src/esim_manager.cpp)和[两端共用输入](../services/multisim/test/cases/shared/esim_local_compatibility_scenario.h)区分普通文件、事件和 CA 的槽范围。开通道失败时外层返回 0、卡枚举 10002，偏好写入一次。无有效文件时枚举 77 保留，无偏好写入。禁用时先发槽键提示，再开通道，文件返回后发总键提示。
- [Card 实现](../services/multisim/card/esim/profile/euicc_profile.cpp)按处理器与事件去重，每次合法登记仍补发全局数量。非法注销保留订阅，合法跨槽注销生效。1121 至 1140 内除数量事件外使用发布槽号。撤销后重登使用新订阅，旧交付不进入新订阅。
- LD-07 的独立探针在 Host 编译数据库中取原始头文件配置，关闭宏后编译真实管理器。槽 -1、0、2、99 均返回支持，切换、禁用和 CA 操作返回不支持且保留输出。Target 的 FeatureAndRecovery 验证运行时开关、空事件和原会话缓存。未修改 GN 或 Host 编译契约。
- LD-18 的[并发用例](../services/multisim/test/cases/target/migration/p5_4_t01_test.cpp)在回调与校验调用中触发 Stop、换卡和空闲检查。旧代结果被丢弃，邻槽完成后只释放一次。复核了锁外通知、原票保活、回调结束和宿主撤销定时器的责任。库加载与符号解析用 Host 端口替身，真实卸载仍须产品联验。

报告相对 `/home/wwz/coreService/coreService20261228/.sim-flow-runtime/reports/sim-reports-p5-4-t01/4b41844e7`。均在干净 T3 上执行，Host 采用原始验证记录的依赖和磁盘缓存，`--jobs 3`。两端全量均未加过滤或 Sanitizer。变体只运行本卡六项，保留历史回放记录。

| 验证 | 结果 | 报告 |
| --- | --- | --- |
| Both 全证据 | SIM-ESIM-LOCAL 两端各 33 行，与 Oracle 零差异 | `both/sim-lc1izlu3/result.json` |
| 定点变体 | Legacy 2 项、Target 4 项均命中指定断言，恢复后通过 | `mutations/sim-v2uc8gzd/behavior-mutate/result.json` |
| Target 定向复验 | MigrationP54T01、MigrationP52T01 和 MigrationP52T02 共 23 项通过 | `focused/sim-zrvnsrj_/result.json` |
| TSan | MigrationP54T01 全部 8 项通过 | `tsan/sim-9yg2n1lg/result.json` |
| ASan | MigrationP54T01 全部 8 项通过 | `asan/sim-waac5srp/result.json` |
| Legacy 全量 | 284 项通过，9 组执行审计通过 | `legacy/sim-h_0trn_t/result.json` |
| Target 全量 | 617 项通过，8 组执行审计通过 | `target/sim-nneaqj2_/result.json` |
| 架构与 GN | 独立 `run_architecture.py --with-gn --migration` 通过 | `architecture.log` |
| 完整性与静态检查 | 源码清单、命名、API、结构、用例、流程、决策和文档引用通过 | `integrity/sim-j2hl8u3f/result.json`、`static-code.log` |
| Feature-off | 直接复跑原始验证记录中的独立探针通过 | `off.log` |
| GCC 14.3 | C++17 对象编译通过，包含本卡两份生产源文件及双端用例，生产使用 `-fno-exceptions -fno-rtti` | `gcc14-clean.log` |

Both 的 ELF SHA-256 分别为 `sim_primary_slot_real_test` 的 `89e1185fd5c286de840d352ec24e4d89b64f692a50a77742394554cdd3fc4ff6` 和 `sim_test_target_host` 的 `2e9154c167650304c6bed0b363fe2e5e82cdeac56b08bc64c14de38cd686ed50`。

范围为 Linux Host Card 组件，待独立 T4。短请求编排由架构 assignment 用例覆盖，Host 复用本地切换返回步骤。P6.3-T02 负责服务桥、实际参数和角色偏好接入，P5.4-T02 跟进外部发布及 66250，P7.3 联验真实设备、CA、STK 和 OSU。Legacy 保留生产写权。

## P4.6-T02　ARA-M 通道与退订（2026-12-30，T1 至 T3）

`SimAramSession` 负责一代 Card 会话的可用性、等待和规则发布。状态通知绑定原订阅，注册后立即读取卡态。UNKNOWN、NOT_READY、NOT_PRESENT 清除权限，LOCKED 保留原状态。READY 和 LOADED 在满足重开条件时加载。换代或停止后仍可清理原通道，旧回执不能授予后继会话权限。Stop 在锁外解除一次订阅，宿主还需等待调用帧退出和设备排空。

从 `CoreServiceSim::HasOperatorPrivileges` 经 SimManager、SimAccountManager 追至控制器两个重载。未更改槽位与调用者检查、固定身份、权限边界或公开回调。Legacy 使用整秒大于 5 结束查询等待，未加载且距打开整秒大于 15 时复查一次。LD-24 摘要中的无卡结果受可用性限制。实际可用卡打开失败时返回成功并写 false，无卡时才返回 NO_SIM_CARD。空回执、零和负号都保留等待，负号允许下次就绪重开。首段与续段分别发送 40、60，按原完成判据只看长度首位，忽略状态字，组包后复用既有规则解析。

卡内业务使用 P5.1-T02 的 SimEuiccChannel 和原设备接纳端口。控制器在提交关闭时结束查询等待。只有原路命令终止并允许复用的凭据才能结束资源占用。Legacy 控制器析构只删除私有状态，刻画用例显式移除原观察者。Target 在停止时退订，晚到的正通道只清理一次。已核对函数契约、借用、锁内交接、锁外调用与回执寿命。

可信基点 `17fc9410b607cdc23e9442925def6b9e53c9f10e`，T2 `40fe19e4a6844fa234b46b4569c0ca6df6e33fc8`，被测 T3 `f1e0af751daecd5ac0086920b58c9fe9c61007fc`。按 USER_DECISION_T2_LEGACY_ESIM_TEST 只在授权 Legacy 测试文件末尾追加两项独立测试。风险记录 P46T02-LOCAL-01 见[定向报告](deliveries/P4.6-T02/verification.md)。下列正式报告取自干净 T3，工作树外目录为 `/home/wwz/coreService/coreService20261228/.sim-flow-runtime/reports/sim-reports-p4-6-t02/f1e0af751`。命令、日志和退出码在对应的 `.cmd`、`.log` 和 `.exit` 文件。构建使用磁盘临时目录、预置依赖和 3 个并发任务，未设置治理基点环境变量。

| 检查 | 实测 | 报告 |
| --- | --- | --- |
| SIM-ARAM-LIFECYCLE | 两端各 11 行，输出摘要相同，Oracle 和差分通过 | `both/sim-zuzy_djk/result.json` |
| 定点变体 | Legacy 锁态和漏关，Target 锁态、状态字过滤和提前结束，五个均检出且恢复后通过 | `mutation/sim-o91zbfhv/behavior-mutate/result.json` |
| TSan | 十项通过，含重复回包与 Stop 竞态 | `tsan/sim-u452p95y/result.json` |
| ASan | 十项通过，含注册回滚、空回执、分段和换代 | `asan/sim-17pxsfdj/result.json` |
| legacy 全量 | 287 个用例、9 组执行审计，退出码 0 | `legacy/sim-62t2lyjp/result.json` |
| target 全量 | 624 个用例、8 组执行审计，退出码 0 | `target/sim-mclazueb/result.json` |
| 独立架构 | 结构、语言、历史检查、负控与 GN 通过 | `architecture.log` |
| 完整性 | 文档引用及完整性通过 | `integrity/sim-n5ywvmq1/result.json` |
| 静态检查 | 生产和用例源表、流程目录、结构、两类命名、引用和设计通过 | `manifest.log`、`case-sources.log`、`catalog.log`、`structure.log`、`cpp-naming.log`、`test-naming.log`、`references.log`、`design.log` |
| C++17 可移植性 | Clang 配合 libstdc++ 14 头文件复核生产两种构建和两端测试，生产关闭 RTTI 和异常 | `gcc14.log` |

双端报告中 Legacy 与 Target 的 ELF SHA-256 分别为 `a2cace3a2528cda957ffcc4d007a417b2ed03ee8b725bbdb76a0108e8e0551cf` 和 `c9df8122e7713d7bc2fb6a99647378f382c537487080321c7306b1e7f3103ce7`。本卡无历史缺陷回放项，保留原有历史证据。两端全量运行均未加筛选或 Sanitizer。

[交接记录](deliveries/P4.6-T02/001.json)仅覆盖 Linux Host 组件。调用者身份、平台订阅和设备命令由宿主提供，测试以可控替身隔离平台，资源竞争使用真实屏障。公开入口未接线，生产写权仍在 Legacy。独立 T4、P7.3 真卡、证书、权限及物理域验证尚未执行。

## 2026-12-31 P3.1-T02 卫星激活、厂商钩子与失败恢复

T2 刻画提交为 `f6bc6ba75f478796cea3d6a7ab149b23f832360e`，T3 被测提交为 `383dd828a0696c3b51cba7e4f44c1e1fa3f2a84f`，治理基线为 `a7f6bbe327e8877b890bb7769032ab4c396c4264`。以下结果仅覆盖 Linux Host 组件。原始命令、日志和报告保存在 `/home/wwz/coreService/coreService20261228/.sim-flow-runtime/reports/sim-reports-p3-1-t02/383dd828a0696c3b51cba7e4f44c1e1fa3f2a84f/`。各项 test.py 报告均指向 T3 被测提交，未提交文件列表为空。

| 验证 | 观察结果 | 相对报告路径 |
| --- | --- | --- |
| Both | `SIM-ACTIVATION-SATELLITE` 四行共同效果和 Oracle 均通过 | `both/sim-c4d3aowu/result.json` |
| Mutation | 拒写仍投影、强制写库、缺行报成功分别命中 provider、force、missing，基线和恢复均通过 | `mutation/sim-p79ote8g/behavior-mutate/result.json` |
| TSan | 58 项通过，覆盖普通和卫星激活、容量竞争与多卡换代 | `tsan/sim-5kpm0us9/result.json` |
| ASan | 同组 58 项通过 | `asan/sim-byh3nc4q/result.json` |
| Legacy 全量 | 302 项和 9 组执行审计通过，退出码 0 | `legacy/sim-6gumr0s0/result.json` |
| Target 全量 | 663 项和 8 组执行审计通过，退出码 0 | `target/sim-4o9wq8x3/result.json` |
| 独立架构 | `run_architecture.py --with-gn --migration` 通过，含历史基线回放、负控与 GN 编译 | `architecture.log` |
| 完整性 | 文档引用、归档与测试完整性通过 | `integrity/sim-m6q4m1h9/result.json` |
| 八项静态检查 | 两份源表、流程目录、结构、两类命名、引用和设计通过 | `manifest.log`、`case-sources.log`、`catalog.log`、`structure.log`、`cpp-naming.log`、`test-naming.log`、`references.log`、`design.log` |
| C++17 可移植性 | Clang 配合 libstdc++ 14 头文件完成七项语法检查，生产单元关闭 RTTI 和异常 | `gcc14.log` |

两端全量均未指定筛选或 Sanitizer。Both 的 `sim_primary_slot_real_test` 和 `sim_test_target_host` 的 ELF SHA-256 分别为 `18e14c795de091a6e020c8f42675df316aa99de482c8df90bfb8a642dc782452` 和 `00097d7e09cd10ec2a0918696871b3dbc26979dc633fc65190b9ae8fba35f04a`。本卡无历史缺陷回放项，保留既有回放与变体证明。

### 行为与证据范围

- `AccountProviderHost.MigrationP31T02SatelliteEffects` 在单场景和全量均通过。与 `MigrationP31T02.PreservesCharacterizedBehavior` 对照，拒写时缓存不变，缺行时保留库和 Current 并返回越界，强制路径不写库，显式重载后成功。四次调用均无激活 RIL 命令。
- 历史缺行时 Legacy 进度为 1，Target 按 LD-23 清原步骤进度至 0。这一位由两端分别断言，未计入共同输出。未结束的写入或设备操作仍阻止重试与排空。原请求标识、同步借用、锁外回调和释放条件见[逐项验证记录](deliveries/P3.1-T02/activation.md)，覆盖 LD-23、LD-32、LD-33。
- `VendorHooks` 和 `OptionalPorts` 使用真实适配器及可控同步调用目标。普通成功调用两次子状态和一次完成钩子，拒写保留前一次子状态。卫星不调普通完成钩子，成功只通知账户。未加载真实厂商库。

[交接记录](deliveries/P3.1-T02/001.json)保留组件范围。任务板可从 `topology_service.h` 识别既有进度头的引用，公开入口仍未调用新增卫星路径。真实设备、厂商库、主卡冲突、搜网及 SimModule 未决容量排空留待 P7.1、P7.3 联验。生产写权仍在 Legacy，T4 留给独立会话。

## 2026-12-31 P5.4-T02 外仓协作 Host 组件验证

T2 刻画提交为 `03e40383e1e4116189c80f955a775e3746bd5c72`，T3 被测提交为 `d4b14127c397b407ff67386e82115c73cd062e91`，可信基线为 `a7f6bbe327e8877b890bb7769032ab4c396c4264`。以下报告位于 `/home/wwz/coreService/coreService20261228/.sim-flow-runtime/reports/sim-reports-p5-4-t02/d4b14127c/`。Host 命令保存在同名 `.cmd` 文件中，退出码见 `.exit` 文件。

- Legacy 的 `EsimManager::OnInit` 逐槽查询服务。Target 的 `SimEsimFileRoutes::Discover` 在初始化期间同步借用查询端口，按原槽保存成功且类型为 `EuiccCapable` 的结果。普通和低优先级路径共用这份结果。虚拟端点、通信共享和厂商换槽回包不会改变其他端点的文件资格。
- `SIM-ESIM-EXTERNAL` 在服务拒绝和虚拟端点两行都返回 `83886087`，切换出参保持 77，通知列表保留一项，没有卡命令。合法端点开通道被拒时，切换外层返回 0，卡结果为 10002，调用一次偏好端口，随后低优先级列表返回 0 和空列表。
- 另测服务发布开始通知、调用切换、发布结束通知的顺序。无效槽注销不移除订阅。通知不发起重试、回滚或补偿，重试由 SA 66250 决定。原会话的迟到授权只清理一次，收到设备结束凭据后才排空。停止期间等待已进入的回调退出。

| 检查 | 实测结果 | 报告 |
| --- | --- | --- |
| Both | 三行与 Oracle 及两端互比一致 | `both/sim-82pg7w72/result.json` |
| Mutation | 保留槽、服务拒绝和虚拟端点变体分别命中 `eligible`、`unavailable`、`virtual`，还原后均通过 | `mutation/sim-bqs53cvl/behavior-mutate/result.json` |
| Target TSan | `MigrationP54T02.*` 共 6 项通过 | `tsan/sim-kdt76rf8/result.json` |
| Legacy 全量 | 303 项通过，9 组执行审计通过 | `legacy/sim-u83sakbw/result.json` |
| Target 全量 | 660 项通过，8 组执行审计通过 | `target/sim-ae1oiyz4/result.json` |
| 独立架构 | 结构、语言、历史回放、负控、语法、纯规则和 GN 构建通过 | `architecture.log` |
| 完整性 | 文档引用和测试完整性通过 | `integrity/sim-q_vx9tmb/result.json` |
| 静态检查 | 生产和测试源码清单、流程目录、结构、两类命名、引用和设计通过 | `manifest.log`、`case-sources.log`、`catalog.log`、`structure.log`、`cpp-naming.log`、`test-naming.log`、`references.log`、`design.log` |
| C++17 可移植性 | GCC 14 与 libstdc++ 14 对两种生产配置和两端测试的语法检查通过，生产关闭 RTTI 和异常 | `gcc14.log` |

双端报告的 Legacy 和 Target ELF SHA-256 分别为 `42b89a015dfc8a2c7f17499888c8916a1591c4d4dd5cbb8a1d3318a868670896` 和 `45fe861d3b54610d7a5380de3cb6c8f8aadf401600a3b14041d6b453ce43de0c`。两端全量回归都未指定筛选或 Sanitizer，各自的 587 项工程自测均通过，退出码均为 0。该行为未登记历史缺陷，原有回放证据全部保留。

[交接记录](deliveries/P5.4-T02/001.json)列出两项 Legacy 和六项 Target 测试。自检覆盖函数契约、同步借用、端口寿命、回调退出和设备排空。服务、厂商和设备输入来自 Host 替身，未接入产品或切换 Legacy 写权。独立 T4、真实 SA 66250、厂商库、vSIM、通信共享和真机联验仍待完成。

## 2026-12-31 P1.3-T01 在位、历史标签和 eSIM 资料

T2 刻画提交为 `c8f3167ce56f3d47de87f8573ae077032c1b3688`，T3 被测提交为 `6aa37f94b6955eacc48decdf8d120dc6a95edef3`，可信基线为 `23f0f93f9cb05f602a6085d660029b600c9aad64`。下表的报告位于 `/home/wwz/coreService/coreService20261228/.sim-flow-runtime/reports/sim-reports-p1-3-t01/6aa37f94b695/`。命令、退出码和报告索引分别见 `*.command`、`*.exit` 和 `verified_reports.json`。

- Account 按持久身份选择历史记录。已知 ICCID 无 Binding 可以写标签，未知 ICCID 按 CD-01 拒写。按 simId 设置时先验 1 到 10 的标签范围，再查历史 eSIM。标签和运营商名各写一列，四个角色列与邻卡保持原值。
- 插入返回 -1 或 0 时不重载、不通知。返回 17 后重读历史，得到 simId 2、槽 -1 的激活 eSIM，通知一次。标签写入返回 1 时保留旧值，不增加通知。更新运营商名失败也重载，返回原结果，不通知。
- 展示行按完整键重显，隐藏按包含关系清标签。卡型不符的重插在写库前拒绝，未发布 Binding。停用前按原槽留存订阅，文件返回后重新取值写无后缀键。恢复只读对应槽键，按 CD-04 查稀疏订阅，旧重载不能覆盖新标签和运营商名。

| Linux Host 检查 | 实测结果 | 报告 |
| --- | --- | --- |
| Legacy 刻画 | LD-28 两例分别单跑通过，与原有两例合跑通过 | `sim-uqgbl0l_/result.json`、`sim-hhmk8mx_/result.json`、`sim-q_7rc148/result.json` |
| Target 定向 | 本卡 6 项及 AF2AccountMetadata 6 项通过 | `sim-i3ob1haa/result.json` |
| Both | SIM-ACCOUNT-PROFILE-HISTORY 8 行、SIM-DISCOVERY-PLACEHOLDER 5 行逐行一致，SIM023 元数据 Oracle 通过 | `sim-7py403zh/result.json`、`sim-2cvv8h9q/result.json`、`sim-pa62v3m2/result.json` |
| Mutation | BV-TARGET-PROFILE-ZERO 命中 `zero`，BV-TARGET-DISPLAY-HIDE 命中 `hide`，还原后均通过 | `sim-g9190rb7/behavior-mutate/result.json` |
| Target TSan | 资料、重载和 Profile 停用等 25 项通过 | `sim-y0jyge8k/result.json` |
| Target 全量 | 675 项、8 组执行审计及 587 项工程自测通过 | `sim-06y02rec/result.json` |
| Legacy 全量 | 306 项、9 组执行审计及 587 项工程自测通过 | `sim-a_0v3u39/result.json` |
| 独立架构与完整性 | 结构、语言、历史回放、负控、语法、纯规则、GN 和完整性通过 | `architecture.log`、`sim-83i7rif9/result.json` |
| 静态检查 | 源码清单、流程目录、结构、两类命名、文档引用与设计均通过 | `manifest.log`、`case-sources.log`、`catalog.log`、`structure.log`、`cpp-naming.log`、`test-naming.log`、`references.log`、`design.log` |
| 可移植性 | GCC 14 和 libstdc++ 14 通过两端测试及两种生产配置的 C++17 语法检查，生产关闭异常和 RTTI | `gcc14.log` |

双端资料场景的 Legacy 与 Target ELF SHA-256 分别为 `c7313aa67d3a12da390bd1eb94e2957e4279825e0de881813038e59df75da759` 和 `f893c7fcc68e733fbd1095b4d4ac31e5ac45857c091c04d6f2ee7d79e092c88d`。两端全量均未指定筛选或 Sanitizer，退出码均为 0。工程自测均包括任务板 57 项。共用文件还关联其他任务的 14 条历史记录，本次按 8 个场景补跑 Both 均通过，详见报告索引中的 `SIM-` 条目。保留原任务的证据提交及所有历史缺陷回放证明。

[交接记录](deliveries/P1.3-T01/001.json)列出组件范围。自检覆盖函数契约、锁外同步调用、原身份核验、失败后重载及通知顺序。Legacy 共享测试仅在末尾追加，双端场景与变体均为增量登记。真实 Provider、系统参数和公开入口接线留给 P6.3-T02，芯片与产品联验留给 P7.3。生产写权仍归 Legacy，T4 待独立会话审核。
