# P1.1-T01 未加载身份的 Host 验证

| 项目 | 内容 |
| --- | --- |
| 记录号 | `AI-P11T01-LD33-HOST-20261222` |
| 任务和规则 | `P1.1-T01` · `LD-33` |
| 授权版本 | `2026-12-20.1` |
| 被测提交 | `eb962d5c45f399cbdd71799377742e1ea0cf041c` |
| 环境 | Linux Host，工作区干净，使用真实 Card、Account 查询和解绑入口。账户库、设备观察及产品通知端口由测试装配提供。 |

## 验证结果

- [LD-33/absent-id] `MigrationP11T01.PreservesCharacterizedBehavior` 通过。无卡时单槽查询返回 `NO_CARD`。有卡且身份未加载时返回 `NOT_LOADED`，公开查询取不到 ID，私有目标输出为 0。拔出未识别的卡没有 Store 写入或缓存重载，原历史行也没有获得槽位。双端 `SIM-ACCOUNT-CARD-PRESENCE` 的在位、账户身份和查找结果逐行相同，Oracle 通过。
- [LD-33/recovery] 同一用例在真实观察提供 ICCID 后恢复查询，原有稀疏身份 7 和 101 可读，未初始化的占位值不参与写入。双端 `SIM-ACCOUNT-REMOVAL-REPLACEMENT` 覆盖旧卡回归、邻槽保持及重载的 77 行对照，结果一致。另有 `MigrationP11T01.ProviderRejectionPreservesBindingUntilRetrySucceeds`，确认 Store 拒绝时当前绑定保持，写入重试成功后才更新两个读视图。

## 复跑命令

从仓库根运行，保留每次执行输出的 `result.json`。

```bash
TEST=telephony_core_service/services/multisim/test
python3 -B "$TEST/scripts/test.py" run --backend target --target sim_test_target_host --filter 'MigrationP11T01.*'
python3 -B "$TEST/scripts/test.py" run --backend both --filter SIM-ACCOUNT-CARD-PRESENCE --compare-with-oracle
python3 -B "$TEST/scripts/test.py" run --backend both --filter SIM-ACCOUNT-REMOVAL-REPLACEMENT --compare-with-oracle
```

实测 Target 全量报告为 `.host-out/results/sim-wkj8ynxw/result.json`，通过 391 项。两份双端报告分别为 `.host-out/results/sim-agmg6ox_/result.json` 与 `.host-out/results/sim-fwux5lx6/result.json`。

记录仅覆盖 P1.1-T01 Host 账户查询和解绑路径。实际 DataShare Provider 按槽处理陈旧行、产品 IPC 以及改名、改号和激活任务分别取证。本记录等待独立复核，任务阶段保持原值。
