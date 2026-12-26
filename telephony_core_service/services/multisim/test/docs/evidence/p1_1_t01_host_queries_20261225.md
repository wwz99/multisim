# P1.1-T01 Host 账户查询验证

被测提交 `d25ddd47714b192d5f4ff914a13a6886e63d89d1`。T2 刻画提交 `5b2a9cd795e6519865da71c4d01f48dd302840b1`。

## LD-29 和 LD-33

授权版本 `2026-12-20.1`。本报告对应 `AI-P11T01-LD29-HOST-20261225` 和 `AI-P11T01-LD33-HOST-20261225`。

- `MigrationP11T01.DeviceFactsDriveLabelsAndSlotWideRemoval` 验证新建采用 MEP/TSTS 厂商事实给出的标签 3，占位记录写 -1，混合布局第二位置回插保留旧标签 5，第一位置回插重算为 2。此前的 PLANNED 记录保留。
- `MigrationP11T01.ReinsertionPreservesLabelChangedAfterMatch` 在账户匹配后、位置写入前注入标签 5 → 8。Provider 写计划省略标签列，重插持久化标签 8，独立 Historical 重载仍读取 8。
- [LD-33/absent-id] `MigrationP11T01.PreservesCharacterizedBehavior` 区分无卡、在位未加载、Card 报在位但槽不在 Account 目录。公开 ID 查不到时为 -1。内部分别核对负槽、上界和未加载槽的无效结果及 0 输出。移除入口按槽写入一次并重载两视图，未用占位账户 ID，也未给历史行分配槽位。旧 LD-33 报告中“没有 Store 写入或重载”的观察属于旧提交。当前按槽更新遵循 Legacy `ForgetAllData(slotId)`。
- [LD-33/recovery] 同一用例在真实 ICCID 到达后恢复稀疏身份 7 和 101。公开查询区分卡态、槽合法性与账户载入状态。双端拔卡、换卡、旧卡回归和物理在位的 Oracle 验证通过。拒写重试用例验证 Store 拒绝时原绑定保留，重试成功后才刷新两个视图。

## SIM-021 和 SIM-022

Legacy `MigrationP11T01HistoricalReload` 覆盖 Current 和 Historical 独立重载、失败、成功空图像和 GET_ALL 业务码及隐私裁剪。Target 通过 `MigrationP11T01.HistoricalListPreservesCacheAndRedactsPrivateFields` 验证完整历史列表，按 7、101 排序，保留未绑定和 inactive 数据。拒绝读保留已接纳视图，具备成员证据的完整空图像清空历史缓存，Current 继续可读。GET_ALL 空缓存返回 `NO_SIM_CARD` 并保留调用者向量，成功时替换向量。拒绝访问只清 ICCID 和号码。

Legacy `MigrationP11T01IdentitySlotQueries` 和 `MigrationP11T01InternalTargetResolution` 在 T2 通过。Manager 回退传 false，Controller 传 true。Manager 将账户查询失败折叠为 `TELEPHONY_ERROR`。旧端私有目标解析按无符号边界判错并预置 out=0。Target 通过槽目录检查合法性并保留真实稀疏身份。未初始化占位值的整数内容不用于断言。

## 运行证据

命令统一使用 `test.py`，Host 构建为两任务并发并复用领取指定的三套依赖。全量 Target 和 Legacy 均为无筛选、无 Sanitizer 的 `all`，分别通过 403 项和 216 项。Target 执行审计随全量命令通过。上游完整性校验通过只读 Git 对象库访问原始上游对象。全量技术自测使用各自临时仓库的可信基线。

| 检查 | 原始结果 |
| --- | --- |
| T2 Legacy 专项 | `/tmp/sim-reports-p1-1-t01/t2-clean/sim-dsi0bm4_/result.json` |
| Target 查询及标签专项 | `/tmp/sim-reports-p1-1-t01/target-focused-clean/sim-j6aaot79/result.json` |
| 双端拔卡、换卡和回插 | `/tmp/sim-reports-p1-1-t01/SIM-ACCOUNT-REMOVAL-REPLACEMENT/sim-9ix5viel/result.json` |
| 双端物理在位 | `/tmp/sim-reports-p1-1-t01/SIM-ACCOUNT-CARD-PRESENCE/sim-6ij325ca/result.json` |
| 五项变体检测与恢复 | `/tmp/sim-reports-p1-1-t01/mutation/sim-xoq6of6d/behavior-mutate/result.json` |
| Target 全量与执行审计 | `/tmp/sim-reports-p1-1-t01/target-full/sim-p7dgd3bi/result.json` |
| Legacy 全量 | `/tmp/sim-reports-p1-1-t01/legacy-full/sim-wxwmb1o5/result.json` |
| 架构和 GN | `/tmp/sim-arch-p1-1-t01/`，`/tmp/sim-reports-p1-1-t01/architecture.log` |
| 静态完整性 | `/tmp/sim-reports-p1-1-t01/integrity.log` |

产品仍需验证真实 PROP、厂商标签、外部换槽通知、Provider 成员证据和写入、权限、Core 第三槽裁剪以及 `sim_test_device_account_ipc` 的原生构建与运行。
