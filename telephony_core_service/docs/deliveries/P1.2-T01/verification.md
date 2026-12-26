# P1.2-T01 探测与缺卡投影验证

本轮准入使用修复提交 `82c26bd53d7fb9ba6048e82dd95518c8eb96cbda` 的[探测查询验证报告](detection.md)。第一轮修复提交 `c50acfdff00b3e161e6a68e216284ab6daa45716` 的证据见[第一轮复跑](recheck.md)。下文保留首次提交的原始证据和限制。

2026-12-27，Account。可信基线 `66948925b359f4e9bccea66bdba94c0378aa9448`，Legacy 刻画提交 `89c1c332c206aece7ccab44ef3fc16b11d5740cf`，Target 被测提交 `73b13fb3e0ea5f97c0cf918c93026fe7a3d8c5d7`。仅声明 Host 组件证据，T4 未运行，产品未切换。

## 范围与后续缺口

Legacy `services/sim/src/multi_sim_controller.cpp:449` 发现已有 eSIM 行而当前槽为非 eSIM 时，在更新前拒绝。Target `services/multisim/account/topology_service.cpp:175-193` 的 `AcceptDiscoveryMatch` 尚未实现该拒绝条件。按用户选择的方案 2 保持原许可范围，此分支仅有 Legacy 取证，明确留给 P1.3-T01。后续需验证零写入、零绑定且邻卡不变。

业务生产变更在 `account/discovery/`，Target 测试在 `test/cases/target/migration/p1_2_t01_test.cpp`。只向现有 topology_protocols 追加源码，依赖边未变。展示和探测端口由测试图接到同一受控表，产品装配与实际写域尚未接入。真实 DataShare 的查询因果、零行与约束、探测写入方、角色写权、IPC 和设备组合仍由产品门禁核对。

## T1 源码与 T2 实测

- `MultiSimController::InitIccId` 按 ICCID 查询。空游标可进入新行插入，查询返回 -1 时退出。匹配已有行更新原键。双物理槽的 emptyiccid 前缀写标签 -1。持久化拒绝不能授予绑定。角色列沿用 Assignment，初始化后续的强制激活和主卡选择沿用各自写者。
- 可信 ABSENT 走 Card 的代次和状态序号判断，先失效旧会话，再按原有清理流程更新位置、Current 与 Historical。主卡切换、映射期间的合成缺卡、未知状态和纯展示变化不能替代该证据。通过真实查询入口核对首命中、邻卡和稀疏 ID，保留 Current 与 Historical 的独立重载边界。
- `UpdateSimPresent` 以槽成员校验和展示键生成标签。插入写无槽、活动、物理卡和中性角色。重显按完整键更新，隐藏按 Contains 清除整个展示键族。写失败仍触发历史重载和回查，只有成功才请求通知。另测 `SetSimLabelIndexByIccId` 在历史为空时先写入标签 7，随后返回 -1。
- 探测拒绝空 ICCID，查询失败走插入。物理编码 0 和 1 分别写 1 和 2，其他编码插入写 -1，更新省略标签。空文本和零 MNC 长度保留旧列，只有 -1 折为数据库写失败。直接读取追加成功行，失败保留原输出，EFUST 在库中有值但直接读为空。

按 LD-28 只追加 `AccountProviderHost.MigrationP12T01*` 到 `test/cases/internal/shutdown_test.cpp`。T2 在基线加工作区改动上运行，随后提交。每例独立运行一次，再以同一后端和目标合跑 5 例，均通过。合跑见 `t2/sim-c0elx_3b/result.json`。正式 Legacy 定向和全量复跑包含这五例。下表省略相同的套件与前缀。

| 后缀 | 单跑报告 |
| --- | --- |
| `DiscoveryMatchAndNullCursor` | `isolated-DiscoveryMatchAndNullCursor/sim-b26z3wby/result.json` |
| `PlaceholderVisibility` | `isolated-PlaceholderVisibility/sim-9pcuoh_o/result.json` |
| `EmptyHistoryAfterLabelWrite` | `isolated-EmptyHistoryAfterLabelWrite/sim-k3eod66r/result.json` |
| `DetectionVisibility` | `isolated-DetectionVisibility/sim-wcgpij_x/result.json` |
| `DetectionColumnMaskAndFailure` | `isolated-DetectionColumnMaskAndFailure/sim-3j0c4g1_/result.json` |

## T3 观察及边界

`MigrationP12T01` 套件覆盖 `PlaceholderVisibility`、`DetectionVisibility`、`PreservesCharacterizedBehavior`、`DetectionColumnMaskAndFailure`、`DisplayKeysNeverGrantBinding`、`UnconfirmedRowsNeverGrantBinding`。

- 无行发现先写入 101，邻卡使用 7。可信缺卡后旧槽失效，历史仍可查。同槽新卡 411 到达后投递旧 ABSENT，旧回包无法清掉 411。原卡探测只改原 ICCID，重插沿用 101，邻卡绑定未变。写入被拒绝时，两条发现路径均未建立绑定，封口后不能新增发现。
- 展示键可见于历史且反查无槽。普通发现和已存储回执均不能使其成为绑定。另验槽洞、稀疏槽 17、查询拒绝、插入零值、拒写与多行隐藏。
- LD-13 的实测详见[原始时序记录](visibility.md)。`sim_manager.cpp:76` 早于 `sim_manager.cpp:166` 构造探测管理器。Target 按原始 ICCID 同步写列，未复刻失效弱引用。写后直接查询、当前、历史和通知分别为 1、2、2、0。随后隐藏展示行，两份账户视图分别为 2、1。存储端口需要调用方在同一 Provider 写域中串行执行展示匹配和写入。测试没有代替真实 Provider 并发验证。

## 正式复跑

报告根为 `/home/wwz/coreService/coreService20261228/.sim-flow-runtime/reports/sim-reports-p1-2-t01`。下表列出在干净代码提交上退出 0 的各次正式运行。双端三场景共 86 行，Oracle 和两端输出全部一致。首次 Legacy 变体运行 `mutation-legacy/sim-rnn_u__j/result.json` 的外层状态为 PASS，但恢复阶段测试进程退出 -11，缺少恢复证明，已排除。原版 Legacy 的同一用例随后在主构建目录独立运行三次，均通过，见报告根下的 `legacy-stability-1` 至 `legacy-stability-3`。首次恢复异常的根因未确认。下表使用从基线重新执行两个变体并恢复的完整复跑。变体表中每个用例均经过原版通过、指定业务断言失败和恢复通过。各原始命令、执行时间、产物散列和逐例日志见报告及 `validation.json`。

**独立的历史回放限制。** 历史提交 `a9bef03500fe3881f7e20c3ae3e29ec3d9f541a8` 在本地可读，回放命令为 `test.py replay --filter HD-ACCOUNT-REMOVAL:HD-ACCOUNT-REPLACEMENT`，复用相同依赖、缓存和 6 个并发任务。首次回放 `replay/sim-d9j3r7oh/result.json` 因历史检出缺少当前测试驱动引用的 `identity_compatibility_scenario.h` 在编译阶段停止。仅为回放命令设置 CPLUS_INCLUDE_PATH 指向当前受控测试头后，`replay-headers/sim-pvi26wxe/result.json` 与 `replay-confirm/sim-hlljrj07/result.json` 均能构建，但历史 Legacy 在 `first-returned/slot-of-identity` 实际返回 first=-1，期望 first=1。两项回放均为 TEST_ENGINEERING_ERROR，未用作新证明。历史清单、源码及 `record.json` 中的原回放证明保持不变。当前提交的 77 行独立通过。

| 运行 | 结果 | 原始报告 |
| --- | --- | --- |
| `both` | 4 例，展示 5 行，探测 4 行 | `both/sim-zysmcx69/result.json` |
| `removal` | 2 例，可信缺卡、同槽替换及重插 77 行 | `removal/sim-g6tk0gg8/result.json` |
| `target` | 103 例，定向 | `target/sim-9umsoi_o/result.json` |
| `legacy` | 8 例，定向 | `legacy/sim-eqgd3h6q/result.json` |
| `integrity` | 文档引用、冻结证据和完整性 | `integrity/sim-_pn0af7a/result.json` |
| `tsan` | 103 例，定向，未报告数据竞争 | `tsan/sim-fwfo9l9x/result.json` |
| `all-target` | 464 例，全量，含 8 项执行审计及 514 项技术自测 | `all-target/sim-83krqaiw/result.json` |
| `all-legacy` | 241 例，全量，含 9 项执行审计及 514 项技术自测 | `all-legacy/sim-vxwy0j9l/result.json` |
| `mutation-legacy-confirm` | 两个变体均命中并恢复 | `mutation-legacy-confirm/sim-jvfdcza3/behavior-mutate/result.json` |
| `mutation-target` | 三个变体均命中并恢复 | `mutation-target/sim-rpqkyzac/behavior-mutate/result.json` |

| 变体 | 命中断言 |
| --- | --- |
| `BV-REMOVAL-KEEPS-CACHE` | `BEHAVIOR_MISMATCH row=first-removed/slot-of-identity` |
| `BV-REPLACEMENT-KEEPS-MAPPING` | `BEHAVIOR_MISMATCH row=second-in-same-slot/` |
| `BV-TARGET-REMOVAL-SKIPS-STORE` | `BEHAVIOR_MISMATCH row=first-removed/stored-rows` |
| `BV-TARGET-DISPLAY-HIDE` | `BEHAVIOR_MISMATCH row=hide` |
| `BV-TARGET-DETECTION-LABEL` | `BEHAVIOR_MISMATCH row=immediate` |

| 运行 | ELF | SHA-256 |
| --- | --- | --- |
| `both` | `sim_primary_slot_real_test` | `24c2d38cabd8c7161500d995ab3aa2956674dc201533d4a355e64f02637d4a1a` |
| `both` | `sim_test_target_host` | `6f37f659000e5b891eb941dcd24726abd86dd5a4ea756f179244766f2d3985e4` |
| `tsan` | `sim_test_target_host` | `f88917ffe23a3cfcffdc86f63797dc4f73b1a07df1f6c9e275b8be315fdd606f` |

独立架构与 GN 检查见 `architecture.log`，通过结构、语言、历史基线、130 个独立单元、组合头、纯规则和 47 步 GN 构建。八项静态检查见 `static.log`。两次全量回归均未指定过滤器或 Sanitizer。独立审核须复核 LD-28、新增双端和变体登记及已补测的三项 Legacy 缺口。未改动 `ai_reviews` 或任务许可范围。

## 复现

在部件目录运行下列 Bash 命令。重跑时为每个报告选择新目录，并为准入指定对应的单次报告文件。T2 单跑时将通配筛选替换为表中完整用例名。正式复跑使用代码提交，准入使用仅追加文档和台账后的提交及本轮原始报告。

```bash
export TMPDIR="/home/wwz/coreService/coreService20261228/.sim-flow-runtime/tmp/p1-2-t01"
S=services/multisim/test/scripts
O="/home/wwz/coreService/coreService20261228/.sim-flow-runtime/build/out-p1-2-t01"
P="/home/wwz/coreService/coreService20261228/.sim-flow-runtime/reports/sim-reports-p1-2-t01"
deps=(--jobs 6 --gtest-root /home/wwz/sim-host-deps/googletest --openssl-root /home/wwz/coreService/multisim/.host-deps/openssl-root --runtime-root /home/wwz/coreService/multisim/.host-deps/runtime-root)
env -u SIM_GOVERNANCE_TRUSTED_BASE python3 -B "$S/test.py" run --backend legacy --target sim_primary_slot_real_test --filter 'AccountProviderHost.MigrationP12T01*' --full-evidence "${deps[@]}" --out "$O" --output "$P/t2"
env -u SIM_GOVERNANCE_TRUSTED_BASE python3 -B "$S/test.py" run --backend both --target sim_primary_slot_real_test sim_test_target_host --filter SIM-DISCOVERY- --full-evidence "${deps[@]}" --out "$O" --output "$P/both"
env -u SIM_GOVERNANCE_TRUSTED_BASE python3 -B "$S/test.py" run --backend both --target sim_primary_slot_real_test sim_test_target_host --filter SIM-ACCOUNT-REMOVAL-REPLACEMENT --full-evidence "${deps[@]}" --out "$O" --output "$P/removal"
env -u SIM_GOVERNANCE_TRUSTED_BASE python3 -B "$S/test.py" run --backend target --target sim_test_target_host --filter 'MigrationP12T01.*:AF2Discovery.*:AF2Iccid.*:AF2Reload.*:TargetTopologyIntegration.*:MigrationP11T03.*:MigrationP11T01.*' --full-evidence "${deps[@]}" --out "$O" --output "$P/target"
env -u SIM_GOVERNANCE_TRUSTED_BASE python3 -B "$S/test.py" run --backend legacy --target sim_primary_slot_real_test --filter 'AccountProviderHost.MigrationP12T01*:LegacyAccountCompatibility.RemovalReplacementAndReload:RealSimPrimary.SparseAccount*' --full-evidence "${deps[@]}" --out "$O" --output "$P/legacy"
env -u SIM_GOVERNANCE_TRUSTED_BASE python3 -B "$S/test.py" integrity "${deps[@]}" --out "$O" --output "$P/integrity"
env -u SIM_GOVERNANCE_TRUSTED_BASE python3 -B "$S/test.py" all --backend target "${deps[@]}" --out "$O" --output "$P/all-target"
env -u SIM_GOVERNANCE_TRUSTED_BASE python3 -B "$S/test.py" all --backend legacy "${deps[@]}" --out "$O" --output "$P/all-legacy"
env -u SIM_GOVERNANCE_TRUSTED_BASE python3 -B "$S/test.py" run --backend target --target sim_test_target_host --filter 'MigrationP12T01.*:AF2Discovery.*:AF2Iccid.*:AF2Reload.*:TargetTopologyIntegration.*:MigrationP11T03.*:MigrationP11T01.*' --sanitizer tsan --full-evidence "${deps[@]}" --out "$O" --output "$P/tsan"
env -u SIM_GOVERNANCE_TRUSTED_BASE python3 -B "$S/test.py" mutation --filter BV-REMOVAL-KEEPS-CACHE:BV-REPLACEMENT-KEEPS-MAPPING "${deps[@]}" --out "$O/legacy" --output "$P/mutation-legacy-confirm"
env -u SIM_GOVERNANCE_TRUSTED_BASE python3 -B "$S/test.py" mutation --filter BV-TARGET-REMOVAL-SKIPS-STORE:BV-TARGET-DISPLAY-HIDE:BV-TARGET-DETECTION-LABEL "${deps[@]}" --out "$O/target" --output "$P/mutation-target"
python3 -B "$S/run_architecture.py" --with-gn --migration --output "/home/wwz/coreService/coreService20261228/.sim-flow-runtime/arch/sim-arch-p1-2-t01"
python3 -B $S/check_cpp_naming.py
python3 -B $S/check_test_naming.py
python3 -B $S/test_flow_catalog.py --check
python3 -B $S/update_case_sources.py --check
python3 -B $S/target_sources.py
python3 -B $S/check_document_references.py
python3 -B $S/task_board.py --check
python3 -B $S/task_board.py --check-decisions
python3 -B "$S/behavior_evidence.py" check --task P1.2-T01
python3 -B "$S/behavior_evidence.py" admit --task P1.2-T01 --report "$P"/both/sim-*/result.json --report "$P"/removal/sim-*/result.json --report "$P"/mutation-legacy-confirm/sim-*/behavior-mutate/result.json --report "$P"/mutation-target/sim-*/behavior-mutate/result.json
```
