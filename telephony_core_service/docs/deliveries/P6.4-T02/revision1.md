# P6.4-T02 首轮修订与 Host 验证

2026-12-28 在 `b5d43044a2436802ad86a334ccb3fbe7f934d9c9` 上运行以下验证。报告根目录为 `/home/wwz/coreService/coreService20261228/.sim-flow-runtime/reports/sim-reports-p6-4-t02/`。此前的[首次验证](initial.md)和 [LD-14 观测](restart.md)保留原有提交归属。

## 事件和配置

- CES 订阅只安排一次三分钟检查。无 ready 时，Host 主动投递到期事件，真实 Monitor 取消延迟副本，重查 DataShare 错误并替换注册重试。观测为两次注册、零个待处理检查、零个待处理注册重试。未实测三分钟墙钟延时。
- 用户 101 触发第一次复位，延迟检查被撤销。槽 1 已加载的文件注册观察者后，用户 102 触发第二次复位。Legacy 经 IccFile 真实通知 Tracker，旧 OpKey 清空，槽 1 解除阻塞，槽 0 保留阻塞。Target 按返回的有序请求执行对应操作。未收到复位请求时不会向 Tracker 注入更新。
- 键值和名称均有效时走缓存，阶段位为 512。名称缺失且有卡时清空两个字段并走普通加载，累计阶段位为 1536。缺少键值且无卡时同样清空字段，保留更新参数且不计入无效结果阶段。加载器或缓存不可用时不清更新参数。
- Target 对注册重试核对原定时器序号，旧回调不能消耗替换后的请求。停止后拒绝定时事件和复位。产品接线必须绑定原 Monitor，按序派发，释放实例前排空回调。

## 测试设施和交付范围

- 把真实 Dump 和枚举转换追加到现有 `sim_primary_support_sources`，原生测试和 Host 共用。Host 专用构建文件与可信基线相同。SA 接口通过虚回调派发，通知期间持有监听器，允许回调中撤销，不再依赖向下转换。已复核新增公有函数的参数方向、返回值和生命周期注释。
- 首次调试时，Legacy 配置测试在注销和文件清理处先后崩溃。两次调用栈保存在 `r1-stack.log` 和 `r1-stack2.log`。修订后状态槽位与文件槽位等长，文件持有既有测试 RIL 直到清理读取序列号。正式验证使用原始测试入口，未加载调试辅助库。
- 保留基线未设置的 T4 字段。变更说明只在本任务目录内维护，没有签收或切换写权。原生目标仅检查 GN 输入，缺少完整产品树，未编译或执行设备目标。实际多用户 Provider、SA、CES、Registry 和统计消费者留 P7.3 验证。

## 干净提交报告

| 检查 | 结果 | 报告 |
| --- | --- | --- |
| Both 与 Oracle | 6 组 30 行一致 | `r1-both/sim-5c7821jl/result.json` |
| 订阅与配置重复运行 | 两端各两项，各 5 次，20 次轨迹一致 | `r1-repeat.log` |
| 变体 | Legacy 6 项和 Target 9 项检出且恢复 | `r1-mutations/sim-92ycuhcg/behavior-mutate/result.json` |
| Target TSan | 12 项通过 | `r1-tsan/sim-4x2uyw4y/result.json` |
| Target 全量 | 516 项、8 项执行审计、583 项技术自测 | `r1-target/sim-l7ys728s/result.json` |
| Legacy 全量 | 254 项、9 项执行审计、583 项技术自测 | `r1-legacy/sim-49rsdubo/result.json` |
| GN、架构、迁移 | 通过 | `r1-architecture.log` |
| Target 编译参数 | 两个生产单元均为 C++17、禁用 RTTI 和异常 | `r1-flags.json` |
| 完整性和静态检查 | 通过 | `r1-integrity/sim-y1uf93rg/result.json`、`r1-static.log` |

两端全量均未筛选，未启用 Sanitizer，退出码均为零。保留历史缺陷回放证据，没有运行历史缺陷回放。
