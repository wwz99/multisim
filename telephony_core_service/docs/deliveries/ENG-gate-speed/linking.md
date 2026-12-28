# 第 3 次交付的证据：验收构建不带 LTO

批准见台账围栏异议 `FO-01` 和 [authorization.md](authorization.md) 第 3 节第 1 条。
测量在同一台机器上进行（i7-8565U，8 线程，WSL 内存 7.7 GB），一次只运行一个构建。

## 改动

- `host_lto` 默认为 false。`-O1 -g` 和其他编译、链接参数不变。`test.py --lto` 在构建根的 `lto/` 下另建原来的配置。
- full LTO 会删掉没人调用、Host 又没有实现的产品函数，去掉后链接会报缺符号。每个 Legacy 程序链接
  `stubs/absent_product_functions.cpp` 中自己缺少的几组桩。桩被调用就打印函数名并中止，不返回默认值。Target 程序链接到这个文件时，
  构建契约检查失败。
- 每次构建的并行步骤数按实测内存计算，不再按每个链接 2.5 GB 计算。

## 结论不变

同一套脚本和 C++ 代码，一次带 LTO，一次不带。用 `compare_runs.py` 逐条比较：

| 检查 | 用例 | 执行审计 | 固定的 Legacy 变异 | 不同的结果 |
| --- | --- | --- | --- | --- |
| `target` | 480 | 116 | | 0 |
| `legacy` | 246 | 80 | | 0 |
| `both` | 102 | | | 0 |
| `legacy_mutation` | | | 12 | 0 |

## 仍能发现错误

- `test.py mutation`：62 个已登记变体全部检出，Target 38 个，Legacy 24 个，另加原有的固定变异。共 1377 秒。每个变体的中位耗时，
  Target 7.6 秒，Legacy 10.9 秒。
- `test.py replay`：8 个历史缺陷全部检出，退出码 0，298 秒。其中 `HD-TLV-INVALID-HEX` 和 `HD-METADATA-SIDE-EFFECT` 按登记是未裁决差异。

回放第一次返回 `BLOCKED`。它把当前的用例和构建清单放进历史提交，而清单少了几个文件，现已补入 `historical_defects.json` 的 `overlay`：

| 缺少的文件 | 来源 |
| --- | --- |
| `gn/`、`absent_product_functions.cpp` | 本次改动 |
| `identity_compatibility_scenario.h`、`mapping_compatibility_scenario.h` | `main` 上的 P6.6-T01 和 P2.1-T02 给 Legacy 用例加了头文件，此后回放在 `main` 上也无法构建 |
| `linux_platform_types.h` | `main` 上的 P1.1-T01 修正过这个桩 |

最后一个文件影响 `HD-ACCOUNT-REMOVAL` 和 `HD-ACCOUNT-REPLACEMENT`。历史版本的桩读不出 `bool` 列，Legacy 的 `SimRdbInfo::isEsim`
保持未初始化，结果取决于编译方式：带 LTO 时碰巧正确，不带时用例 6 次失败 6 次。只换这一个文件后 6 次全部通过，换不换用例驱动没有影响。
当前代码使用修正后的桩，不受影响。

自测 `test_replay_configures_the_current_build_in_the_recorded_tree` 比较清单、历史提交和当前文件引用的头文件与源文件，漏掉任何一个就失败。

## 稳定

两端全量各连续运行 10 次，8 个用例同时运行，每次与第一次逐条比较：

| 后端 | 用例 | 退出码 | 不同的结果 | 每次用时 |
| --- | --- | --- | --- | --- |
| Target | 480 | 全部为 0 | 0 | 80～83 秒 |
| Legacy | 246 | 全部为 0 | 0 | 50～51 秒 |

## 耗时和内存

| 内容 | 带 LTO | 不带 LTO |
| --- | --- | --- |
| 构建两端全部程序时，链接步骤的耗时合计 | 649 秒 | 15 秒，见下 |
| `legacy_mutation` | 295 秒 | 112 秒 |

不带 LTO 时从空目录构建，`target` 用 223 秒，`legacy` 再用 451 秒，几乎都是编译。带 LTO 的那次复用了部分编译结果，没有可比的冷构建数字。

6 个步骤同时运行时，最大的编译步骤占 1.5 GB，最大的链接占 0.7 GB，系统可用内存最低 3.0 GB。

`sim_primary_slot_real_test` 和 `sim_test_replacement_legacy_host` 仍各要 35～60 秒，几乎全部用于写 90～150 MB 的链接映射文件，没有检查读取它们。
只在带 LTO 时写映射文件，链接降到约 2 秒，两个程序与写映射文件时逐字节相同。这超出 `FO-01` 的文字，由架构负责人于 2026-12-27 另行同意
（见 [authorization.md](authorization.md) 的追加授权），在后续交付中加入。上表的 15 秒和变体耗时是去掉映射文件后测得的。
