# P5.3-T02 卡侧安装的原票和结果隔离

记录 P53T02-LOCAL-01，规则 LOCAL，授权版本 2026-12-20.1。验证范围为 Linux Host 的 Card 组件。

## 输入与边界

本次定向验证以 T2 提交 `dab0486c6e4d7351022e9391c52feb7f61282821` 为父提交，运行本报告同一提交中的候选源码。生产和 Target 测试的差异摘要为 `a0c15344e61b7321e2004f875652417b6636b63d105342f1905b90dbc15d521f`。可在部件目录用下列命令复核。定向报告含工作区改动，正式兼容性取证另用干净代码提交。

```bash
git diff HEAD^ HEAD -- services/multisim/card/esim/provisioning services/multisim/test/cases/target/migration/p5_3_t02_test.cpp | sha256sum
python3 -B services/multisim/test/scripts/test.py run --backend target --target sim_test_target_host --filter 'MigrationP53T02.*:MigrationP53T01.*' --jobs 3 --out "$SIM_BUILD" --output "$SIM_REPORTS" --gtest-root "$GTEST_ROOT" --openssl-root "$OPENSSL_ROOT" --runtime-root "$RUNTIME_ROOT"
```

## 观察

Host 定向报告 `sim-bj4abx2y/result.json` 的 14 项均通过。Legacy 同组实测见 `sim-jcu1ekfq/result.json`。两组输入均为合成数据。

- `PreservesCharacterizedBehavior` 比较 24 行的命令头、段内容、返回字段和关闭次数。开通道失败保留同文件先前字段，下一次成功打开清空。卡错误唤醒下一块，等待超时保留默认结果。Legacy 真实等待至少 20 秒。
- `StaleWireAndLeaseCannotSettleSuccessor` 拒绝错尝试、旧分片、旧计时器和重复关闭。同通道号重用后，只有新请求可交付。设备未核实写入效果时资源屏障拒绝释放。
- `OriginalDeadlineCoversContinuation` 覆盖续读授权内重入及发出后的超时，续读不能延长首块时限。`CardReplacementAndLateOpen` 和 `StopAndDeadlineRaceLastReply` 验证换代和关闭只清理原责任，等待者不收到过期安装结果。
- `PackageAndMetadataBounds` 核对超长、截断、255 与 256 字节边界和缺字段。其余 8 项复核原认证及下载准备入口。

以上没有执行原生设备安装、外部服务下载或 Profile 可用性验证。设备结束与写入效果由受控设备端口分别给证。生产写权不变。
