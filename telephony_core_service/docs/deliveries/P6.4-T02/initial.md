# P6.4-T02 首次 Host 验证（2026-12-28）

T2 刻画提交为 `cb0eb2d889c826be46f8ddb41861212f299202af`，T3 被测提交为 `49b2c3b90a956d281da73944aa9bd763d1511e8d`。报告根目录为 `/home/wwz/coreService/coreService20261228/.sim-flow-runtime/reports/sim-reports-p6-4-t02/`。

- Legacy 在原文件末尾追加六个独立用例，原断言和装配不变。Host 链入真实 CoreServiceDumpHelper 和枚举转换。六项通过，见 `t2/sim-nmkhv9og/result.json`。首次双端运行发现默认启用卡数不同，T3 将新增 Dump 用例的输入显式固定为单卡。
- SIM-034 按 [LD-14 实测记录](restart.md)保留 CES 移除后的双监听撤销。SIM-035 分开处理 ready 检查和用户记录，覆盖 0、100、-1、记录轮换、重试、Provider 创建与业务 URI、逐槽 OPC 解锁。切用户后原账户 Owner 拒绝当前及历史视图的迟到结果和角色。
- SIM-060 比对有卡槽输出、帮助、耗时和敏感字段省略，验证统计失败位清理、槽隔离和超时快照。六个场景的 24 行观测与 Oracle 一致，见 `both/sim-gbbucash/result.json`。两端各六个变体均检出且恢复，见 `mutations/sim-mae_xzt4/behavior-mutate/result.json`。保留既有回放证据，未执行历史缺陷回放。
- TSan 十项通过，见 `tsan/sim-camu43rq/result.json`。两端全量回归均未加筛选或 Sanitizer，退出码为 0。Target 514 项和 8 项执行审计见 `target/sim-xzh1kwob/result.json`，Legacy 254 项和 9 项执行审计见 `legacy/sim-i74g2m5v/result.json`。当前基线两端各 583 项技术自测通过。独立架构、GN、迁移、完整性和静态检查见 `architecture.log`、`integrity/sim-ute769gf/result.json` 和 `static.log`。
- [交接记录](001.json)仅声明 Host 组件验证。AUTH-04 测试缺口和 AUTH-05 共享文件留独立 T4 复核。产品接线需要串行化来源切换与回执验收。真实 SA、CES、Registry、跨用户 Provider 重连及 HiSysEvent、CHR 消费留 P7.3，保留 Legacy 写权。
