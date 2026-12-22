# P2.4-T01 异常名称与号码的 Host 验证

| 项目 | 内容 |
| --- | --- |
| 记录号 | `AI-P24T01-LD34-HOST-20261222` |
| 任务和规则 | `P2.4-T01` · `LD-34` |
| 授权版本 | `2026-12-20.1` |
| 被测提交 | `ea06062bea38186ab8f38f0690d14f4a55151b01` |
| 环境 | Linux Host，直接执行 Card Records 生产解码器 |

- `MigrationP24T01.HandlesSurrogatesOverflowAndEdgeBounds` 验证短 `0x80`、非法 UTF-16 以及非零偏移处剩余 1 至 3 字节的 `0x82` 返回空串。合法代理对继续输出四字节 UTF-8。
- `MigrationP24T01.EncodesNumbersToBcdConsistently` 验证仅含星号或井号的 `0x91` 号码保留原字符，多字符业务码保持原加号位置。
- 直接以 Clang 21.1.8 编译三份生产解码源，启用 ASan 和 UBSan，对上述安全边界执行九个断言，全部通过。沙箱中的 ASan 使用 `detect_leaks=0`。异常输入只执行 Target。
- 双端对照在经过审核的输入上检查正常 UCS、GSM7、CPHS 和 BCD 行为。正式 Host 报告为 `.host-out/results/sim-sjprd9kl/result.json`，双端报告为 `.host-out/results/sim-wi37_9tj/result.json`。
- 编码表去重前后逐字节比较 256 个 CPHS 转义输入、60,000 个固定种子的 GSM7 输入和 60,000 个 UCS/CPHS 输入，结果相同。

从仓库根目录复跑业务断言和正常输入对照。

```bash
TEST=telephony_core_service/services/multisim/test
python3 -B "$TEST/scripts/test.py" run --backend target --target sim_test_target_host --filter 'MigrationP24T01.*'
python3 -B "$TEST/scripts/test.py" run --backend both --filter SIM-CODEC- --compare-with-oracle
```

本记录的验证对象是 P2.4-T01 纯解码和号码结果。损坏名称与有效号码同记录交付、已有名称保留、脱敏诊断等消费端验证由 P2.6-T04 跟进。完整压缩头只含基址和零负载的输入沿 C-04 单独复核。独立 T4 审查仍待签收。
