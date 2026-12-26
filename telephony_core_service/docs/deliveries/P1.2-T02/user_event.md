# P1.2-T02 用户事件与兼容边界

风险记录 `P12T02-LOCAL-01`，规则 `LOCAL`，授权版本 `2026-12-20.1`。本次选择沿用独立视图接纳，只把 Legacy 的用户事件交错作为观察。依据为用户方案 2 及旧端实测。独立运行代次能隔离过期读，不能证明同一实例内的用户隔离。

干净 T2 提交 `7f64c7105346c6c46da9dd3b4bb43bfbd6221727`，Linux Host，`uncommitted_files` 为空。下列命令从部件根执行，五项通过。原始报告位于报告根目录的 `t2-clean/sim-k23eqtw6/result.json`。

```bash
R=/home/wwz/coreService/coreService20261228/.sim-flow-runtime
export TMPDIR="$R/tmp/p1-2-t02"
env -u SIM_GOVERNANCE_TRUSTED_BASE python3 -B services/multisim/test/scripts/test.py run \
  --backend legacy --target sim_primary_slot_real_test --jobs 3 --full-evidence \
  --filter 'AccountProviderHost.MigrationP12T02*:AccountProviderHost.MigrationP12T01DetectionVisibility:AccountProviderHost.MigrationP12T01PlaceholderVisibility:LegacyAccountCompatibility.RemovalReplacementAndReload' \
  --gtest-root /home/wwz/sim-host-deps/googletest \
  --openssl-root /home/wwz/coreService/multisim/.host-deps/openssl-root \
  --runtime-root /home/wwz/coreService/multisim/.host-deps/runtime-root \
  --out "$R/build/out-p1-2-t02" --output "$R/reports/sim-reports-p1-2-t02/t2-clean"
```

`MigrationP12T02UserSwitchDuringQuery` 的模拟 Provider 先取 Current 游标，再在返回前触发真实 Monitor 的用户 101 事件并换行内容。Monitor 记录命中，Current 返回 before，随后 Historical 返回 after。`MigrationP12T02PartialViews` 实测 Current 失败时其标签仍为 3，Historical 前进到 4。反向失败时 Current 前进到 3，Historical 仍为 2。成功空 Current 后反查为 -1。另三项回归覆盖重插、展示和探测可见时点。

未覆盖同实例跨用户切换时共同失效两张在途票。P6.4-T02 需在用户变更后只重读一侧，再交付另一侧旧结果，核验账户和角色不会串用户。未验证真实 DataShare 用户路由、重连、SA、权限、设备或产品写权。若实际路由与模拟不同，撤回对应推断并在来源入口补证，保留原始读写与通知次序。
