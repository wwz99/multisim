# P4.6-T02 会话通道定向验证

P46T02-LOCAL-01 使用 LOCAL 规则，授权版本 2026-12-20.1。LD-24 要求保留 Legacy 外部结果。这里记录 Card 内部的等待和资源收口方式，不改变权限契约。T2 父提交为 `40fe19e4a6844fa234b46b4569c0ca6df6e33fc8`。此提交中新增的生产和 Target 测试补丁 SHA-256 为 `f85435e9d9af68bdc0662bd83e46f3d135d37f74acb8c7ae7d05c8dca0bcb6be`。

2026-12-30 在部件目录执行下列定向命令。TMPDIR、OUT、REP 分别指向任务在工作树外的磁盘临时目录、构建目录和报告目录。Host 使用预置依赖，每次构建并发为 3。

```bash
git diff HEAD^ HEAD -- services/multisim/card/carrier/privilege services/multisim/test/cases/target/migration/p4_6_t02_test.cpp | sha256sum
S=services/multisim/test/scripts
env -u SIM_GOVERNANCE_TRUSTED_BASE python3 -B "$S/test.py" run --backend target --target sim_test_target_host \
  --filter 'MigrationP46T02.*' --full-evidence --out "$OUT" --output "$REP/focused-final" --jobs 3 \
  --gtest-root "$GTEST_ROOT" --openssl-root "$OPENSSL_ROOT" --runtime-root "$RUNTIME_ROOT"
```

- T2 的 `t2/sim-2139_ql5/result.json` 记录两项 Legacy 测试。可用卡在打开失败后仍等待。控制器用整秒大于 5 结束等待，未加载且距打开整秒大于 15 时复查一次。可用且规则为空返回成功并写 false，只有不可用返回无卡。零和空回执抑制重入，负号允许再次尝试。
- 提交前的 `focused-final/sim-75kd8oef/result.json` 记录十项 Target 测试通过。`both-probe/sim-vzg4dc_s/result.json` 的 11 行命令顺序、状态与授权一致。两端输入摘要固定，两端用例分别保留在任务授权的文件中。
- RetryDeadline 和 ExpiredReplies 检查整秒边界、超时复查及可用性优先级。MissingOpenAndWaitWake 在空回执已经超时后送达正通道号，检查原路关闭。SharedDevice 在真实屏障上交错普通文件和 ARA-M。DiscardAfterRemoval、StopDuringRegistration 和 StopRacesReply 检查旧代污染、在途退订与唯一关闭。调用方保留调用帧直到任务退出，退订本身无法证明所有调用已结束。
- 已复核函数头、锁内交接、锁外设备提交、时钟与生命周期说明。没有修改公开入口、Legacy 生产代码或写权。未验证真实 RIL 的资源域、真卡、产品权限及证书。干净代码提交的完整验证另记入迁移变更报告。
