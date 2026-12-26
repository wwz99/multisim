# P1.2-T01 第一轮复审修复与复跑

2026-12-27，Account。被测提交 `c50acfdff00b3e161e6a68e216284ab6daa45716`。在该提交上，四份报告的行为准入通过，违规、全局违规和未决项均为 0，见 `r1-code-admit.json`。原 T2 提交 `89c1c332c206aece7ccab44ef3fc16b11d5740cf` 保持不变。本轮仍为 Host 组件验证，独立 T4 尚未签收。

## 四项复审意见

1. `SaveCardFileDetectData` 先判断 `simCallFinished_`。未结束时同步返回 `TELEPHONY_ERR_DATABASE_WRITE_FAIL`，不写、不安排重试。已结束且查找失败仍走 Legacy 插入。Target 的失败模拟显式返回 `{-1, true, std::nullopt}`。`PendingLookupCannotAuthorizeDetection` 分别给出未决错误、未决空行和暂存的匹配行，核对仅发生一次匹配、无插入或更新、无通知、邻卡标签和绑定不变。展示路径也分别检查已结束失败与未决。
2. Legacy 占位更新在调用前依次指定隐藏 `Contains(INVALID_ICCID)`、重显 `EqualTo(INVALID_ICCID0)` 和拒写 `Contains(INVALID_ICCID)`，分别校验标签 -1、1、-1。模拟表按收到的谓词逐行匹配邻卡和占位行，拒写时不改表。保留独立的历史视图、反查、累计通知及邻卡快照断言。
3. `ReadDetectedCards` 用 `find` 读取，缺列时在局部值中补默认值。`DirectReadsNeverCreateDetectionRows` 从只有账户行的表开始，先失败、再成功、再失败。每次调用前后探测表和写请求均为零，失败保留输出，成功只追加一行。
4. 按编码规范 §2.2.1、§2.2.6 在两个超长 Legacy 用例函数头记录例外理由。`MigrationP12T01PlaceholderVisibility` 要在同一行和同一计数器上连续观测插入、隐藏、重显和拒写。`MigrationP12T01DetectionVisibility` 要让直接读取、Current 和 Historical 跨越同一次写入与独立重载。拆成独立测试会重建表、计数器或缓存。LD-28 限定辅助逻辑留在追加用例内，未改共享夹具、头文件及基线用例。

修复前调试报告 `r1-red/sim-p454gyjq/result.json` 中，未决保存错误返回 0，读取把空探测表增至 1 行。修复后 `r1-debug/sim-wr8heftn/result.json` 中本卡 8 例均通过。这两个工作区报告只用于复现问题。正式证据使用下列干净提交的运行结果。

## 正式证据

报告根目录、环境、筛选器及复现命令沿用[首轮验证](verification.md#复现)。本轮目录均加 `r1-` 前缀，Legacy 和 Target 的变异输出目录分别为 `r1-mut-legacy` 和 `r1-mut-target`。使用各自的 `behavior-mutate/result.json` 和两份 Both 报告执行 `record` 与 `admit`。所有正式报告均对应上方被测提交，`uncommitted_files` 为空。

| 运行 | 结果 | 报告 |
| --- | --- | --- |
| Legacy 五例合跑 | 5 例通过 | `r1-t2/sim-nzy9n_0c/result.json` |
| Legacy 定向 | 8 例通过 | `r1-legacy/sim-u1nj8li8/result.json` |
| Target 定向 | 105 例通过，含本卡 8 例 | `r1-target/sim-3hy89i43/result.json` |
| Target TSan | 105 例通过 | `r1-tsan/sim-ymtc8qef/result.json` |
| Both 展示与探测 | 展示 5 行、探测 4 行，两端和 Oracle 一致 | `r1-both/sim-u_tr3ius/result.json` |
| Both 缺卡、换卡、重插 | 77 行，两端和 Oracle 一致 | `r1-removal/sim-ax9l4_jc/result.json` |
| Legacy 变异 | 2 个命中并恢复 | `r1-mut-legacy/sim-zny8m8nk/behavior-mutate/result.json` |
| Target 变异 | 3 个命中并恢复 | `r1-mut-target/sim-7fvkjegx/behavior-mutate/result.json` |
| Target 全量 | 466 例、8 项执行审计及 514 项技术自测通过 | `r1-all-target/sim-4wlnrdrj/result.json` |
| Legacy 全量 | 241 例、9 项执行审计及 514 项技术自测通过 | `r1-all-legacy/sim-rmrn83zp/result.json` |
| 完整性 | 通过 | `r1-integrity/sim-dzun13t7/result.json` |

Legacy 的五个 LD-28 用例也在相同提交上分别单跑通过。下表省略共同前缀 `AccountProviderHost.MigrationP12T01`。

| 用例后缀 | 单跑报告 |
| --- | --- |
| `DetectionColumnMaskAndFailure` | `r1-single-DetectionColumnMaskAndFailure/sim-4l3jr0h5/result.json` |
| `DetectionVisibility` | `r1-single-DetectionVisibility/sim-h7hwyn7e/result.json` |
| `DiscoveryMatchAndNullCursor` | `r1-single-DiscoveryMatchAndNullCursor/sim-a1ox_6dy/result.json` |
| `EmptyHistoryAfterLabelWrite` | `r1-single-EmptyHistoryAfterLabelWrite/sim-qouob_j6/result.json` |
| `PlaceholderVisibility` | `r1-single-PlaceholderVisibility/sim-yo40cfny/result.json` |

变体均验证原版通过、变异命中指定断言和恢复后同例通过。

| 变体 | 命中断言 |
| --- | --- |
| `BV-REMOVAL-KEEPS-CACHE` | `BEHAVIOR_MISMATCH row=first-removed/slot-of-identity ` |
| `BV-REPLACEMENT-KEEPS-MAPPING` | `BEHAVIOR_MISMATCH row=second-in-same-slot/` |
| `BV-TARGET-REMOVAL-SKIPS-STORE` | `BEHAVIOR_MISMATCH row=first-removed/stored-rows ` |
| `BV-TARGET-DISPLAY-HIDE` | `BEHAVIOR_MISMATCH row=hide ` |
| `BV-TARGET-DETECTION-LABEL` | `BEHAVIOR_MISMATCH row=immediate ` |

定向报告保留完整源码和二进制散列。

| 运行 | ELF | SHA-256 |
| --- | --- | --- |
| `r1-both` | `sim_primary_slot_real_test` | `5d6e6213bc568ade4358320335ae990293a88f8d6b56162482251062420cdbfa` |
| `r1-both` | `sim_test_target_host` | `fdddee5cd204a186a4f9462eae24a478c357ad99adb8b15548710f38ed302cd6` |
| `r1-tsan` | `sim_test_target_host` | `0dde24d88b9f744ff8c05b99eea2dd6029902affadfd1f02792c5495df2a1649` |

两端全量均未指定过滤器或 Sanitizer。独立架构与 GN 检查通过，覆盖 130 个独立单元、组合头、历史基线、纯规则和 GN 对象构建。详见 `r1-architecture.log` 和八项静态检查日志 `r1-static.log`。

## 保留边界

本轮没有重新执行历史回放。沿用先前记录的历史证明，原回放存在的限制见[首轮验证](verification.md#正式复跑)。未更改 LD-13 写后可见性、任务许可范围、产品写权及设备门禁。Legacy 在 `services/sim/src/multi_sim_controller.cpp:449` 拒绝已有 eSIM 行遇到非 eSIM 槽的更新。Target 的 `services/multisim/account/topology_service.cpp:175-193` 保持原样，该分支仍留给 P1.3-T01，尚未验证两端一致。
