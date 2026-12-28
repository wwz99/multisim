# P6.4-T02 公共事件服务重启的 Host 观测

2026-12-28 记录 P64T02-LD14-20261228，依据 LD-14 的 L1 授权，版本 2026-12-20.1。

Legacy 在 cb0eb2d889c826be46f8ddb41861212f299202af 上执行 `test.py run --backend legacy --target sim_primary_slot_real_test --filter 'LegacyAccountCompatibility.MigrationP64*'`。报告 t2/sim-nmkhv9og/result.json 中六项均通过。真实 MultiSimMonitor 向受控 SA 管理器和事件 Hub 注册，撤销后通过管理器重新投递，不直接调用已撤销的对象。

本次提交前在同一基线上以待提交源码执行 `test.py run --backend both --filter SIM-SERVICE- --target sim_primary_slot_real_test sim_test_target_host`。报告 focus/sim-zrsnhvp1/result.json 中 LegacyAccountCompatibility.MigrationP64Subscriptions 和 MigrationP64T02.Subscriptions 均通过。表中三个数字依次为有效 SA 监听数、累计公共事件订阅次数和有效公共事件订阅数。

| 输入顺序 | Legacy | Target |
| --- | --- | --- |
| 初始化 | 2/0/0 | 2/0/0 |
| Registry 上线，CES 连续上线两次 | 2/2/2 | 2/2/2 |
| Registry 下线 | 2/2/2 | 2/2/2 |
| CES 下线 | 0/2/0 | 0/2/0 |
| CES、Registry 重新上线 | 0/2/0 | 0/2/0 |

首次上线时注册 DATA_SHARE_READY 和 USER_SWITCHED，重复上线没有新增订阅。Registry 单独移除时保留两项监听，CES 移除后两项 SA 监听均撤销。Target 的 Registry 重放共一次，重复停止没有再次撤销。若仅撤销 CES 监听，移除行会多出一项监听。若重启时自动重新订阅，最后一行的累计订阅数会增加。

结论限于同一实例、正常注册和撤销成功的 Host 路径。真实服务重启、进程重建、在途系统回调及消费者收到的通知仍需设备验证。任何新增重订阅或补发行为均需另行裁决。
