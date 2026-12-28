# P6.5-T01 LD-35 评审证据：PIN 等待与回执隔离（Host 双端）

- 场景：SIM-058.REQUEST-WAIT-RECEIPT-ISOLATION（`cases/shared/request_wait_receipt_compatibility_scenario.h`）
- Legacy 驱动：RealSimPrimary.RequestWaitAndReceiptIsolation（`cases/internal/primary_initialization_test.cpp`）
- Target 驱动：MigrationP65T01.PinEntryRequestWaitReceiptIsolation（`cases/target/migration/p6_5_t01_test.cpp`，真实 `SimModule::UnlockPin`）
- 双端报告：`sim-qpbuwfqj`；变异报告：`sim-9maplnkh`（5 个 BV DETECTED）
- 证据提交：`1ef931298bcdab7ff82ef3ea462ab2ebc0c4d04e`

## 双端一致（八行 Defined）

| 行 | 观察 |
| --- | --- |
| sync-delivery/delivered | 同步回包原调用者恰好一次 |
| sync-delivery/result | `incorrect remain=2` |
| stale-epoch-reply/accepted | 作废会话后旧票据回包不产生解锁成功 |
| stale-epoch-reply/state-untouched | 状态不变 |
| duplicate-and-late/duplicate-rejected | 重复回包第二张被拒 |
| duplicate-and-late/late-isolated | 晚回只结清原票据 |
| stop-seals-admission/stopped | Stop 后 Drained |
| stop-seals-admission/post-stop-rejected | Stop 后新解锁被拒 |

## 待裁决（两行 DecisionOpen → LD-35）

| 行 | Legacy | Target |
| --- | --- | --- |
| wait-timeout/outcome | 3 秒超时，返回 `CORE_ERR_SIM_CARD_UPDATE_FAILED` | 窗口内无回执，命令保持已接纳 |
| wait-timeout/unit-seconds | 预算以秒计 | 无等待生产者 |

本表记录裁决前的状态，其中 Legacy 的 3 秒是 `UnlockPin2` 的时限，当时的 Legacy 驱动用它观察超时。`UnlockPin` 和 `UnlockPuk` 等待 20 秒，裁决和更正见 [LD-35 裁决](../../../../../docs/SIM_Pin_Wait_Decision.md)。

## 结论

- 等待超时是 Target 与 Legacy 的真实差异，不属于测试设施问题；按 LD-35 登记待架构与业务裁决。
- 原生 IPC、真机 Modem 应答时延与产品超时另行取证。
