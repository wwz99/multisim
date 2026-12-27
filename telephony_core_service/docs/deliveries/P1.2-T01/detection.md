# P1.2-T01 第二轮复审 · 探测查询完成状态

2026-12-27，Account。被测提交 `82c26bd53d7fb9ba6048e82dd95518c8eb96cbda`，沿用 T2 提交 `89c1c332c206aece7ccab44ef3fc16b11d5740cf`。本轮只修正 Host 探测查询契约并验证，T4 待独立复审。

## 问题与修正

`services/sim/src/card_file_detect_manager.cpp:34-46` 中，`IsIccIdExists` 将已返回的查询错误折为未找到，`SaveCardFileDetectData` 据此尝试插入。Host 桥 `services/multisim/test/framework/internal/host/primary/legacy_account_store_provider.cpp:130-136` 在同步查询失败后返回 `{result, false, std::nullopt}`。第一轮只用 `simCallFinished_` 判断查询是否结束，会把已返回的错误误判为未决。

`SimDiscoveryProvider::QueryDetectionByIccid` 现在一次交付本次探测的完成状态和原始账户匹配结果。端口须以底层查询确已返回为依据，缺少证据时默认 `PENDING`。投影不保存暂存行，也不发起重试。展示和身份发现继续使用原账户匹配契约。未改变账户适配器、Host 桥、Legacy 断言、生产 Legacy 或写后可见时序。

| 探测状态 | 原始账户匹配结果 | 保存行为 |
| --- | --- | --- |
| `RETURNED` | `{-1, false, nullopt}`、`{-1, true, nullopt}` 或 `{-33, false, nullopt}` | 每次只发起一次插入。插入被拒返回数据库写失败，不重试 |
| `PENDING` | 同样的 `{-1, false, nullopt}`，或暂存的错误、空行、已知行，含匹配标记为 true 的情况 | 返回数据库写失败，零插入、零更新，邻卡标签和绑定不变 |
| `RETURNED` | 成功码但账户匹配未确认 | 不使用暂存行，不写入 |
| `RETURNED` | 成功且已确认 | 精确匹配更新原 ICCID，无行则插入 |

## 反例与复现

- 原有 `AccountProviderHost.AdapterMatchDistinguishesFailureFromConfirmedNoRow` 通过实际 Host 桥验证同步错误的返回码和匹配标记，以及无行和已有行。原断言保持不变。
- Target 使用 `SimAccountStoreAdapter` 的委托入口透传受控行源给出的相同返回字段。Target 二进制不链接 Legacy 桥。`MigrationP12T01.ReturnedAdapterFailureAttemptsOneInsert` 核对匹配、写入次数、类型、键、拒写结果和通知。`PendingLookupCannotAuthorizeDetection` 分别注入六种暂存结果。两例独立验证完成状态，未把它们计入原有 Both 对比行数。
- 工作区调试运行 `r2-red/sim-68lj4t6s/result.json` 在修复前复现失败。新用例和 `DetectionColumnMaskAndFailure` 使用 Host 失败三元组，保存返回 83886105，实际插入 0 次。修复后 `r2-green/sim-j0nwect7/result.json` 本卡 9 例通过。调试结果只用于复现。

## 干净提交复跑

环境、依赖、报告根目录与基础命令见[首次验证](verification.md#复现)。本轮使用下表中的输出目录。两端全量和变异在第一次运行中途被中断，未完成的报告不用于准入。重新完整执行四条命令，使用 `r2-retry-` 前缀的目录，保留原有缓存分区和过滤器。Legacy 定向筛选器增加原有适配器用例，也单跑该例。以下命令沿用首次验证的 Bash 变量。

```bash
adapter=AccountProviderHost.AdapterMatchDistinguishesFailureFromConfirmedNoRow
legacy_filter="AccountProviderHost.MigrationP12T01*:$adapter:LegacyAccountCompatibility.RemovalReplacementAndReload:RealSimPrimary.SparseAccount*"
env -u SIM_GOVERNANCE_TRUSTED_BASE python3 -B "$S/test.py" run --backend legacy --target sim_primary_slot_real_test --filter "$adapter" --full-evidence "${deps[@]}" --out "$O" --output "$P/r2-adapter"
env -u SIM_GOVERNANCE_TRUSTED_BASE python3 -B "$S/test.py" run --backend legacy --target sim_primary_slot_real_test --filter "$legacy_filter" --full-evidence "${deps[@]}" --out "$O" --output "$P/r2-legacy"
python3 -B "$S/behavior_evidence.py" admit --task P1.2-T01 --report "$P"/r2-both/sim-*/result.json --report "$P"/r2-removal/sim-*/result.json --report "$P"/r2-retry-mut-legacy/sim-*/behavior-mutate/result.json --report "$P"/r2-retry-mut-target/sim-*/behavior-mutate/result.json
```

原始报告的被测 SHA 一致，`uncommitted_files` 均为空。两端全量均未指定过滤器或 Sanitizer。双端与变异四份报告在代码提交上的准入结果见 `r2-code-admit.json`，违规、全局违规、未决项均为 0。

| 运行 | 结果 | 报告 |
| --- | --- | --- |
| Legacy 适配器单跑 | 原断言通过 | `r2-adapter/sim-ga50kbmg/result.json` |
| Legacy 五例合跑 | 5 例通过 | `r2-t2/sim-bxhtq4xv/result.json` |
| Legacy 定向 | 9 例通过 | `r2-legacy/sim-thrrlpls/result.json` |
| Target 定向 | 106 例通过，含本卡 9 例 | `r2-target/sim-v4pezh3y/result.json` |
| Target TSan | 106 例通过 | `r2-tsan/sim-1kp5upt1/result.json` |
| Both 展示与探测 | 展示 5 行、探测 4 行，两端和 Oracle 一致 | `r2-both/sim-k3zj9jhq/result.json` |
| Both 缺卡、换卡、重插 | 77 行，两端和 Oracle 一致 | `r2-removal/sim-0i16iufy/result.json` |
| Legacy 变异 | 2 个命中并恢复 | `r2-retry-mut-legacy/sim-4wdcnhpt/behavior-mutate/result.json` |
| Target 变异 | 3 个命中并恢复 | `r2-retry-mut-target/sim-t6vqu5cn/behavior-mutate/result.json` |
| Target 全量 | 467 例、8 项执行审计及 514 项技术自测通过 | `r2-retry-all-target/sim-2feqr1ld/result.json` |
| Legacy 全量 | 241 例、9 项执行审计及 514 项技术自测通过 | `r2-retry-all-legacy/sim-16w0eain/result.json` |
| 完整性 | 通过 | `r2-integrity/sim-t6w3q7o7/result.json` |

Legacy 的五个 LD-28 用例也在相同提交上分别单跑通过。下表省略共同前缀 `AccountProviderHost.MigrationP12T01`。

| 用例后缀 | 单跑报告 |
| --- | --- |
| `DetectionColumnMaskAndFailure` | `r2-single-DetectionColumnMaskAndFailure/sim-2stv5yk7/result.json` |
| `DetectionVisibility` | `r2-single-DetectionVisibility/sim-2hbmogk9/result.json` |
| `DiscoveryMatchAndNullCursor` | `r2-single-DiscoveryMatchAndNullCursor/sim-b3s86b4_/result.json` |
| `EmptyHistoryAfterLabelWrite` | `r2-single-EmptyHistoryAfterLabelWrite/sim-pr_poy2c/result.json` |
| `PlaceholderVisibility` | `r2-single-PlaceholderVisibility/sim-_84ux4ut/result.json` |

变体均验证原版通过、变异命中指定断言、恢复后同例通过。

| 变体 | 命中断言 |
| --- | --- |
| `BV-REMOVAL-KEEPS-CACHE` | `BEHAVIOR_MISMATCH row=first-removed/slot-of-identity` |
| `BV-REPLACEMENT-KEEPS-MAPPING` | `BEHAVIOR_MISMATCH row=second-in-same-slot/` |
| `BV-TARGET-REMOVAL-SKIPS-STORE` | `BEHAVIOR_MISMATCH row=first-removed/stored-rows` |
| `BV-TARGET-DISPLAY-HIDE` | `BEHAVIOR_MISMATCH row=hide` |
| `BV-TARGET-DETECTION-LABEL` | `BEHAVIOR_MISMATCH row=immediate` |

定向报告保留完整源码和二进制散列。

| 运行 | ELF | SHA-256 |
| --- | --- | --- |
| `r2-both` | `sim_primary_slot_real_test` | `5d6e6213bc568ade4358320335ae990293a88f8d6b56162482251062420cdbfa` |
| `r2-both` | `sim_test_target_host` | `205b36f42eb617866215ecfa028b117293bcb862575f209a08c0a008d20a08e9` |
| `r2-tsan` | `sim_test_target_host` | `d6cb72b55b8b1364d3bcb4dac662c3b9d63eeb89319119ce8a1bee7d1dc64ebf` |

独立架构与 GN 检查通过，覆盖 130 个独立单元、组合头、历史基线、纯规则和 GN 对象构建。详见 `r2-architecture.log`、八项静态检查日志 `r2-static.log` 和报告核验记录 `r2-validation.log`。

## 保留边界

产品接线时，Provider 需核实同一 ICCID 查询的实际返回时点，无法确认时保持未决，不能仅靠账户标记或错误码授权写入。产品写权、真实数据源和设备门禁未变。本轮没有重新执行历史回放，原证明及其[回放限制](verification.md#正式复跑)保留。LD-13 可见时序未变。Legacy 在 `services/sim/src/multi_sim_controller.cpp:449` 拒绝已有 eSIM 行遇到非 eSIM 槽的更新。Target 的 `services/multisim/account/topology_service.cpp:175-193` 未改，该分支仍留给 P1.3-T01。
