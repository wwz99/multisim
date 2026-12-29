# P3.2-T02 同偏好准入与回执

P32T02-LOCAL-01，规则 LOCAL，版本 2026-12-20.1。以下为实现提交前的 Host 反例和复验。T2 提交为 `0cdbea799a824756476251c2d36a61361f1a2709`。最终干净提交、双端比较和变体报告由同卡交付记录及变更报告关联。

## 原始观察

- `CoreServiceSim::SetPrimarySlotId` 在权限、Manager、能力、在卡和激活检查后写 true，再下发 Manager。参数写失败不替换下游的 RIL 错误。`SetActiveSim` 的同键前写只到能力检查，不追加主卡检查。
- `EsimManager::SwitchToProfile` 无效槽或空 File 不写。有效 File 的通道打开失败先填入卡结果，再写 true，外层返回成功。LegacyEsimHost 的两个新增用例分别独跑，再与原有用例合跑。观测到 Core、Profile、Core 顺序的三次 true 和早退零写。
- Role Assignment 只接收对应原节点的提示。Host 通过真实参数适配器取值，已证明未生效的调用可以结清。普通参数服务返回非零且没有效果证据时保留原票，后续同键提示不写。不同错误知识分开验证。

## 并发反例和复验

Linux Host 的原始报告根目录为 `/home/wwz/coreService/coreService20261228/.sim-flow-runtime/reports/sim-reports-p3-2-t02/`。下列过滤条件使用同一 GTest、OpenSSL 和运行库，三路编译，磁盘构建缓存为 `out-p3-2-t02`。

| 用例或命令 | 观察和报告 |
| --- | --- |
| `test.py run --backend legacy --target sim_primary_slot_real_test --filter 'LegacyEsimHost.*' --full-evidence` | 3 条通过，见 `t2-suite/sim-y9tbp_3_/result.json` |
| `MigrationP32T02.CallerOwnedPrimaryKeepsEntryWrite` 修复前 | 同步主卡持锁进入参数端口，Profile 提示 5 秒内不能返回，见 `primary-red/sim-1iffzput/result.json`。超时仅为测试失败界限 |
| `test.py run --backend target --target sim_test_target_host --filter 'MigrationP32T02.*:TargetPrimary.*:TargetPrimaryB.*:AF2Data.*:AF2VoiceSms.*' --full-evidence` | 修复后 132 条通过，见 `primary-green/sim-u0l2xnr6/result.json`。原参数调用返回前提示已留存，调用方前写未重复 |

`OnlyCurrentPrimaryStepBorrowsPreference` 核对 CHECK 原步骤，改变 Owner、运行代次、步骤、尝试号后均留存，父资格不缩减。`BorrowedTicketOutlivesPrimary` 验证父请求先返回时仅保留原偏好责任，两次通知中分别可读主卡和 Data 投影。`UnsettledPreferenceAllowsOtherRoles` 验证独立的 Voice、SMS 和 Data 可写。`LateReceiptCannotSettleSuccessor` 覆盖同键旧票、重复、Stop 和后继隔离。`ConflictReturnsDuringStoreCall` 验证参数调用未返回时不能用证据提前释放。

## 交付边界

仅追加 Legacy Host 测试和本任务的差分、变体配置。共享 Assignment 服务复用既有参数键、写集与原请求，不变更跨 Owner 协议。核对了两个偏好入口、激活调用方、LocalCard 提示及关闭读者，未改公共 ABI、权限、通知契约或生产写权。复核英文函数头、锁内登记、锁外调用、回域结清、测试替身存活与线程回收。

相交提示作为未发事项保留，不引入等待、丢弃、自动补写或返回值变更。AF1-13 的最终写入时点、未了事项收束与真实参数服务顺序仍需产品和架构证据。真实 `services/core/`、eSIM 入口切换及旧写者退出留给 P6.3-T02/P7.3。未验原生设备、产品或真实外部消费者。
