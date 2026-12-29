# P4.3-T02 LD-12 验证报告（STK 重试耗尽后的应用就绪重启）

记录号: AI-P43T02-LD12-RESTART-VERIFIED-20261229
任务号: P4.3-T02
规则: LD-12
规则版本: 2026-12-20.1
验证提交: e31f9ff3c8fc8b45f14d5c92d1c73ab1d89061b8
双端报告: sim-sim-vh_hlfa5
变体报告: sim-sim-ieyue1kn

## 实测

- 重试预算: 10 次 tick；第 10 次 tick 不发布并返回 EXHAUSTED，之后 tick 保持 EXHAUSTED（应用就绪前不重启）。
- 应用就绪重启: 预算耗尽后 OnApplicationReady 返回 RESTART_SCHEDULED 并恢复预算；重试进行中返回 ALREADY_RETRYING。
- 成功锁存: 发布成功后 ProactiveSucceeded 不被后续失败复位（Target 单测断言）。
- Drain: 仍处队列的命令被丢弃且不泄漏，Drain 后 RetryTick 返回 IDLE。
- 回归证据: 共享场景五行双端一致（sim-sim-vh_hlfa5）；变体 BV-STK-CARD-READY-SKIPPED-LEGACY 与 BV-TARGET-STK-CARD-READY-SKIPPED 在 sim-sim-ieyue1kn 均检出并恢复。
- 覆盖边界: 3 秒调度器与 BMS 事件交模块装配（P6.4-T01），真实扩展与 EXT（P7.3）。
