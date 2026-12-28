# P6.4-T02 第二轮修订与 Host 验证

2026-12-28 在 `df4285ba8b5e17664f326742acd13faf41060fa6` 上取证。报告根目录为 `/home/wwz/coreService/coreService20261228/.sim-flow-runtime/reports/sim-reports-p6-4-t02/`。保留[首次验证](initial.md)、[首轮修订](revision1.md)和 [LD-14 观测](restart.md)的历史归属。

## 文件复位与随后加载

`IccFile::UpdateOpkeyConfig` 在文件观察者列表不存在时直接返回。OpKey 或 Records 任一已加载时，只向列表发出通知。匹配的 Tracker 收到更新并确认加载器和缓存存在后，才清缓存和错误。两项均未加载时由文件处理参数和错误，Tracker 不参与。Target 在原有逐文件更新请求中通过 `SimServiceEvents::OnFileReset` 返回对应指令。宿主按原顺序在锁外调用既有 Owner，Infrastructure 只同步自己的错误标志。

| 未加载时的初始状态 | 参数写入顺序 | 复位后 | 随后 Records 加载 |
| --- | --- | --- | --- |
| 已阻塞，更新为假 | 写更新为真，解除阻塞 | 错误清除，统计不变 | 使用更新模式，加载后清除更新参数 |
| 未阻塞，更新为真 | 只写更新为假 | 错误清除，统计不变 | 普通加载，无额外待更新状态 |

Legacy 使用真实文件、已注册的 Tracker 和创建 OpKey Helper 失败后的 DataShare 标志，核对两种初始值下的参数写序。两端均观察到复位阶段没有 Tracker 原因和阶段位，随后 Records 原因值为 2，阶段掩码为 2048。首轮的 30 行观测逐项保留，见 `r2v-compare.log`。

## 错槽与退出

- 用户切换触发加载时，Target 先向槽 0 的 Tracker 投递槽 1 更新。根据返回指令更新邻槽阻塞值，验证不解锁、不加载、错误保留且两槽统计不变，再交给槽 1。另测反向错槽、同槽生效、无观察者、非法槽和 Stop 后迟到复位与更新。
- Legacy 订阅测试在 RAII 析构中依次关闭 Monitor、恢复空 Hub、关闭 Controller。超时检查提前退出也执行同一清理。订阅和配置用例拆出具名步骤，行数检查见 `r2v-lengths.log`。
- 初次完整性检查发现 Target 测试类型缺少角色后缀。改名后重新在干净提交取证。新增三个变体分别放行错槽更新、残留未加载文件错误和强制未阻塞文件更新，要求命中各自的观测行。

## 干净提交报告

| 检查 | 结果 | 报告 |
| --- | --- | --- |
| Both 与 Oracle | 6 组 32 行一致 | `r2v-both/sim-_dv75nd0/result.json` |
| 订阅与配置重复运行 | 两端各两项，各 5 次，20 次轨迹一致 | `r2v-repeat.log` |
| 变体 | Legacy 6 项和 Target 12 项均检出且恢复 | `r2v-mutations/sim-53bdpovc/behavior-mutate/result.json` |
| Target TSan | 13 项通过 | `r2v-tsan/sim-8u98io9x/result.json` |
| Target 全量 | 517 项、8 项执行审计、583 项技术自测 | `r2v-target/sim-idtmgm8f/result.json` |
| Legacy 全量 | 254 项、9 项执行审计、583 项技术自测 | `r2v-legacy/sim-6c4ly6mw/result.json` |
| GN、架构、迁移 | 通过 | `r2v-architecture.log` |
| Target 编译参数 | 两个生产单元均为 C++17、禁用 RTTI 和异常 | `r2v-flags.json` |
| 完整性和静态检查 | 通过 | `r2v-integrity/sim-v_6m92i4/result.json`、`r2v-static.log` |

两端全量均未筛选、未启用 Sanitizer，执行审计和退出码均通过。保留原有历史缺陷回放证据。未改写 T4 回执或切换写权。原生目标仅作 GN 输入检查，原生产品编译、设备多用户环境及真实服务和统计消费者仍由 P7.3 验证。
