# P2.5-T01 LD-17 限定自主验证记录

P25T01-LD17-01 按 LD-17 规则版本 2026-12-20.1 登记本任务对该风险的验证与范围限定。任务号 P2.5-T01，规则 LD-17，版本 2026-12-20.1。

## 风险与既定语义（LD-17 · L2 限定自主）

GetSimIst 不检查卡型即把当前文件转换为 IsimFile 再读取，非 ISIM 卡属于未定义行为。既定语义：IST 只返回本代已加载的有效 ISIM 数据，不适用、缺失或失效返回空串。

## 本任务的范围限定

P2.5-T01 的 T3 实现（card/records/files/ 的 SimEfPathRouter 与 SimTransparentIoRunner）不引入任何 IST 读取路径或 IsimFile 转换写点：Legacy IsimFile 仍是 IST 的唯一写者与读取路径，本卡运行时为纯路径查表与透明 IO 语义，不触及该风险面。

## 反例与回退（沿 LD-17 登记）

- 反例核对清单保持：合法 ISIM、非 ISIM、换代、数据未加载。
- 回退：撤回本卡 files/ 运行时组件即回到 Legacy 唯一写者状态；IST 语义不受影响。

## 验证说明

- T2 刻画（RealTransparentIo 两用例）与本报告同一交付链：四家族路径表与透明 IO 语义均实测固定，未包含 IST 行为行，即本任务未改变 LD-17 约束的任何可观察行为。
- T3 Target 用例（MigrationP25T01 两用例）经共享场景逐行复刻，全部 PASS；不含 IST 断言，即无与 LD-17 语义相悖的实现点。
- 若后续任务实现 IST 视图，须按届时有效的 LD-17 版本另行登记验证记录，不得引用本报告。
