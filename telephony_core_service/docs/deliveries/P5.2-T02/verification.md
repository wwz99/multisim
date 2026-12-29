# P5.2-T02 普通文件与恢复提示

P52T02-LOCAL-01 使用 LOCAL 规则 2026-12-20.1。LD-19 和 LD-26 保持已定行为。此处记录 Linux Host 定向验证，正式双端和变体证据由干净代码提交生成。

## 被测范围与复核方法

父提交为 `16ba98d5e4267003d43a599a4f8cb0dfa95b34ae`。本报告同一提交中的 Card 与 Target 测试补丁 SHA256 为 `3205808819f1dcc6e41e0b7b943e7b80336c903298da9919cc1fbe32301e2514`。在该提交的部件目录可按下列命令复查。

```bash
git diff HEAD^ HEAD -- services/multisim/card/esim/profile services/multisim/test/cases/target/migration/p5_2_t02_test.cpp | sha256sum
python3 -B services/multisim/test/scripts/test.py run --backend target --target sim_test_target_host --filter 'MigrationP52T02.*:MigrationP52T01.*' --jobs 3 --out "$SIM_BUILD" --output "$SIM_REPORTS" --gtest-root "$GTEST_ROOT" --openssl-root "$OPENSSL_ROOT" --runtime-root "$RUNTIME_ROOT"
```

## 实测

- `t2final/sim-ja_46wk2/result.json` 的两项 Legacy 测试通过。实际参数服务替身记录开通道前按槽读取 401 或 402，返回后再取 901 或 902。模拟写入失败、卡错误及开通失败均保留顺序。六个独立普通文件在 20 秒后完成，取消返回 10007，其余五项为 10000。
- `t3/sim-xxe_d2g5/result.json` 的 15 项 Target 测试通过。20 行固定输入和摘要与 Legacy 一致。Card 输出观察者按键在两处读取 Host 订阅视图。无文件拒绝不覆盖枚举。偏好由已有的切换继续条件表示，Host 在其接收端记录 true。
- 在同一会话中，默认地址缺字段沿用旧值，空默认地址外层失败。SM-DS 开失败外层成功且为空。取消不按状态字续读，返回原文。重置使用固定 05A0 位串。
- 已测稀疏槽 43、过期 Port 修订、独立设备效果和原占用凭据、停止后晚开、换代、重复回执及应答与超时竞争。超时不释放未核实资源。
- 已复查命令、输出、借用、锁外回调和关闭契约的英文注释。生产消费范围仅查部件，未新增 SO 接口、依赖、生产装配或账户写权。

## 未覆盖

按用户方案 2，P1.3-T01 负责账户标签，P5.4-T01 和 P6.3-T02 负责桥接实际参数、偏好和服务回调。66250 编排仍在外仓。设备接纳及结算使用 Host 驱动与真实 Device 组件，产品路由、参数消费者、真实 eUICC 与重置恢复留待 P7.3。
