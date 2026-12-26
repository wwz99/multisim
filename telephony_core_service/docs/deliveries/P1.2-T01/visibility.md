# P1.2-T01 探测写入与视图可见时点

2026-12-27 · Account · LD-13 · 授权版本 `2026-12-20.1` · 记录 `P12T01-LD13-01`

本报告保留首次提交前的实测。工作树基于 T2 `89c1c332c206aece7ccab44ef3fc16b11d5740cf`，含尚未提交的 T3 源码。原始报告根目录为 `/home/wwz/coreService/coreService20261228/.sim-flow-runtime/reports/sim-reports-p1-2-t01`。正式准入使用 T3 干净提交上的复跑，另见同目录 verification.md。

## 实测结果

`AccountProviderHost.MigrationP12T01DetectionVisibility` 和 `MigrationP12T01.DetectionVisibility` 使用同一组输入，观察直接返回、当前标签、历史标签和通知次数。保存已知卡时，直接查询读到 1，Current 和 Historical 均仍为 2，通知增量为 0。通过缺卡槽的隐藏操作触发独立重载后，两视图分别为 2 和 1。探测不保留控制器弱引用，也不自行触发发布。后续真实重载仍由 Account 接纳版本。

占位行使用 `PlaceholderVisibility` 对照。数值列依次为返回码、持久槽、历史标签、反查槽和累计通知。两个场景的行序、输入、输出和 Oracle 均一致。

| 行 | 输入 | 双端实测 |
| --- | --- | --- |
| invalid | show slot=-1 | `83886082` |
| insert | show slot=0 | `0/-1/1/-1/1` |
| hide | hide slot=0 | `0/-1/-1/-1/2` |
| existing | show slot=0 again | `0/-1/1/-1/3` |
| rejected | hide slot=0 write=-1 | `-1/-1/1/-1/3` |
| empty | ICCID empty | `83886082` |
| save | known card phy=0 | `0` |
| immediate | direct/current/historical/notifications | `1/2/2/0` |
| reload | refresh history via hide slot=0 | `2/1` |

换卡反例见 `MigrationP12T01.PreservesCharacterizedBehavior`。旧缺卡回包晚于同槽新卡，原卡的探测写仍只改原 ICCID。新卡和邻卡保持可查。存储拒写与封口由 `UnconfirmedRowsNeverGrantBinding` 验证。展示键和已接纳的 Card 会话分别走展示与发现入口。

## 复现和校验

从部件根目录运行 `python3 -B services/multisim/test/scripts/test.py`，各次均用工作流给定的磁盘 TMPDIR、依赖、外部缓存、`--jobs 6` 和独立输出目录。

- `run --backend target --target sim_test_target_host --filter 'MigrationP12T01.*' --full-evidence` 通过 6 例，见 `candidate-final/sim-2_n12kh5/result.json`。
- `run --backend both --target sim_primary_slot_real_test sim_test_target_host --filter SIM-DISCOVERY- --full-evidence` 对比 9 行，见 `candidate-both/sim-6fvghkfn/result.json`。
- 同一 Both 命令改用 `--filter SIM-ACCOUNT-REMOVAL-REPLACEMENT` 对比 77 行，见 `candidate-removal/sim-rth35pj6/result.json`。

以下为本轮源码 SHA-256。提交时仅对头文件的返回说明换行，后续正式复跑重新计算源文件和 ELF 身份。

- `services/multisim/test/cases/internal/shutdown_test.cpp` · `8e9f5a6e582df897df1f59581415e8537e2c7fcc69f4416c30e5c98814165bd3`
- `services/multisim/test/cases/target/migration/p1_2_t01_test.cpp` · `451bbb91c5ea4988bee7b6d8026f81735c10c2acb334e8da34d394a71a85c345`
- `services/multisim/account/discovery/discovery_projection.cpp` · `3561560ebad639ded0c3ff359658b31c041893f752a69bde5bdfb738831bd271`
- `services/multisim/account/discovery/discovery_projection.h` · `8335468b4a4373a03b2987b03dd6e21e510db27e1afe17d1c06499066250a2dd`
- `services/multisim/account/discovery/discovery_observation_ledger.cpp` · `f47c269ff04af1e8862ad3f1b70748a4842b2cf7f35107205379250496f2c0e2`

Legacy `services/sim/src/multi_sim_controller.cpp:449` 发现已有 eSIM 行而当前槽为非 eSIM 时，在更新前拒绝。Target `services/multisim/account/topology_service.cpp:175-193` 的 `AcceptDiscoveryMatch` 尚未实现该拒绝条件。按用户选择的方案 2 保持原许可范围，此分支仅有 Legacy 取证，明确留给 P1.3-T01。后续需验证零写入、零绑定且邻卡不变。 设备、真实 DataShare 和产品装配尚未验证。
