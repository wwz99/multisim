# AF2 兼容与架构决策（2026-12-08，HEAD `e171313a945cc386a5dba141de51bbd620348d47`）

本轮挂测 P1.1-T01/T02、P2.2-T02 的 `DECISION_REQUIRED` 项裁决。裁决人：架构/业务负责人。依据：Legacy 源码逐行核对 + 现有证据 + 已批准 CD-01～CD-04。

---

## CD-05 P1.1-T02 写后错误 / 部分效果 → 原子化

- **问题**：Legacy `SetShowName` 先写 Current 再查 Historical 越界 → `ARRAY_OUT_OF_BOUNDS` 的部分效果（Current 已写、整体失败）。稀疏 `101@1` + Historical 长度 2 会触发。
- **裁决**：Target **原子化**——要么全写要么全不写，**不复刻** Legacy 的部分效果（不产生半写状态）。
- **影响**：稀疏写后错误场景，Target 整体回滚并返回错误，随后按原子语义处理通知。

## CD-06 P1.1-T01 有卡判定（R2）

- **问题**：Target 用 `Binding`（业务层「账户↔卡会话」绑定）作「有卡」代理；Legacy `IsValidData`（槽位合法性）+ `HasSimCard`（物理卡状态 `ICC_CARD_ABSENT` / eSIM `ICC_CONTENT_UNKNOWN`）是两层判定。
- **裁决**：**「有卡」以物理卡状态为准**（对齐 Legacy `sim_state_handle.cpp:165-173`），`Binding` 只做业务关联，**不用 Binding 作「有卡」代理**。保证与 Legacy 判断一致。
- **依据**：`multi_sim_controller.cpp:854-867`（IsValidData）、`sim_state_handle.cpp:165-173`（HasSimCard）。

## CD-07 P1.1-T01 GetTargetSimId 范围内无行（R3）

- **问题**：范围内无行的返回语义，及「范围」边界取 catalog（槽位目录）还是 cache（账户行集合）。
- **裁决**：「范围」边界对齐 Legacy 稠密槽位边界（slot catalog maxCount）。**越界 → `ArgumentInvalid`（错误值）**；**界内空槽 → `Success` + `simId = 0`**。
- **依据**：`multi_sim_controller.cpp:1270-1278`（GetTargetSimId 原文）。

## CD-08 P1.1-T01 稀疏列表排序（R6，CD-04 扩展确认）

- **问题**：全量列表排序——Target 按 `simId` 值 vs Legacy `SortAllCache` 按 `simId - 1` 稠密下标摆放。
- **裁决**：**全量列表按 `simId` 值排序（比较键）**；**禁止以 `simId` / `simId - 1` 作稠密下标索引**。确认 CD-04「保留稀疏账户」（Legacy 稠密下标导致稀疏 simId 丢行是 bug）。
- **依据**：`multi_sim_controller.cpp:826-848`（SortAllCache 丢行）、`topology_service.cpp` `ListLegacyAccounts`（`std::sort` by `simSimId_`）。

## CD-09 P1.1-T01 facade 生命周期准入（R7）

- **裁决**：**采用 `TelLifecycle::Lease(Read)` / `SealDiscovery` 准入**，符合生命周期红线（明确所有权、释放、真实结束条件）。

## CD-10 P2.2-T02 emplace 分配异常理论租约泄漏

- **裁决**：**记录为已知缺口、不阻塞 T3**；T3 实现**不引入 `throw`/`try`/`catch`**（编码规范 §10 禁止），用 RAII / 作用域守卫 / 显式检查处理租约回收。
- **依据**：`-fno-exceptions` 下不触发；属异常安全/代码质量缺口，非本卡可测路径。
