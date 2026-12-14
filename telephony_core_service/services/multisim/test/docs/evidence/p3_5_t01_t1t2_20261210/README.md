# P3.5-T01 Voice/SMS 清除及回退 — T1/T2 取证刻画（2026-12-10）

HEAD `e171313a945cc386a5dba141de51bbd620348d47`，只读 T1/T2，无生产代码改动。legacy_source 10 函数是 P3.2-T01 的 Voice/SMS/Data 子集（无主卡函数），逐函数取证刻画复用 [p3_2_t01_t1t2_20261210](../../../test/docs/evidence/p3_2_t01_t1t2_20261210/README.md)。本卡补 P3.5-T01 焦点：REMOVE 清除值、回退条件、无选卡/条件变更/Provider 失败。

## 1. Voice/SMS 清除及回退焦点

| 焦点 | 源码证据 | 语义 |
| --- | --- | --- |
| REMOVE 清除值 | `GetTargetDefaultSimId`(multi_sim_controller.cpp:1393-1408) `slotId==REMOVE` 且 cache 非空 → 不读 cache，simId 保持 0，SUCCESS；`SetDefaultVoiceSlotId`(:1291-1328) → `SetDefaultVoiceCard(0)` + 锁内逐槽 `isVoiceCard=NOT_MAIN`（slotId=-1 不匹配任何 i） | 清除 = 写 SIM_ID=0 + 全槽 NOT_MAIN |
| 空 cache 清除 | `GetTargetDefaultSimId`(:1395-1398) `slotId==REMOVE && localCacheInfo_.empty()` → NO_SIM_CARD | 清除时 cache 空报 NO_SIM_CARD |
| SMS 回退 | `GetDefaultSmsSlotId`(:1334-1345) 无 `isMessageCard==MAIN_CARD && isActive==ACTIVE` → `GetFirstActivedSlotId()` | 无 active 主短信卡回退第一个 active 槽 |
| 数据卡无校验 | `SetDefaultCellularDataSlotId`(:1417-1422) 直接 SaveDefaultCellularDataSlotIdInfo（无 GetTargetDefaultSimId 校验） | 数据卡清除/设置无前置校验 |
| Provider 失败 | `SetDefaultVoiceSlotId`(:1301-1305) `SetDefaultVoiceCard` 返回 INVALID_VALUE → DATABASE_WRITE_FAIL（cache/广播未执行） | DB 写失败先返，不更新投影/通知 |
| 广播失败部分效果 | `SetDefaultVoiceSlotId`(:1326-1329) 广播失败返 PUBLISH_BROADCAST_FAIL，但 DB+投影已生效 | 广播失败不回滚投影 |

## 2. 回归钉死

既有 6 条用例全过（e171313a）：`RealSimPrimary.DefaultVoice/SmsProviderAndNotificationContract`、`AF2VoiceSms.DefaultVoice/SmsProviderAndNotificationContract`、`RealSimPrimary.IndependentDefaultDataUsesOriginalManagerContract`、`AF2Data.LiveDualSimSetDefaultDataThroughLegacyEntry`（target 309/309、legacy 65/65）。「REMOVE 清除值 + 回退 + 无选卡/条件变更」无 dedicated 用例记 gap。

## 3. 本卡新增 DECISION_REQUIRED 待裁决清单

1. **REMOVE 清除值 0 的语义**：GetTargetDefaultSimId 对 REMOVE 返回 SUCCESS + simId=0（不读 cache），SetDefaultVoiceCard(0)/SetDefaultMessageCard(0) 写 SIM_ID=0。SHA e171313a。待裁决：0 是清除 sentinel 还是合法 simId；Target 稀疏 simId 下如何表示「清除」。
2. **空 cache 清除报错**：`slotId==REMOVE && localCacheInfo_.empty()` → NO_SIM_CARD（multi_sim_controller.cpp:1395-1398）。SHA e171313a。待裁决：清除空 cache 是否应报 NO_SIM_CARD 还是静默成功。
3. **SMS 回退条件**：GetDefaultSmsSlotId 无 active MAIN_CARD → GetFirstActivedSlotId()（:1345）。SHA e171313a。待裁决：回退条件是否保留，还是无 MAIN_CARD 即返回 INVALID_VALUE。
4. **数据卡无校验**：SetDefaultCellularDataSlotId 无 GetTargetDefaultSimId 校验（:1417-1422），对比 Voice/SMS 有。SHA e171313a。待裁决：Legacy 缺陷还是特性。
5. **SetDefaultVoice/SmsCard predicates 空**：sim_rdb_helper.cpp:290/310 空 predicates + values 定位写。SHA e171313a。待裁决：写域端口 predicates 是否显式 EqualTo(SIM_ID)。
6. **广播失败部分效果**：广播失败返 PUBLISH_BROADCAST_FAIL 但 DB+投影已生效（multi_sim_controller.cpp:1326-1329）。SHA e171313a。待裁决：是否按 CD-05 原子化（广播失败回滚投影）。

## 4. 结论

T1 取证完成（10 函数复用刻画 + REMOVE 清除/回退/无选卡/条件变更/Provider 失败焦点），T2 回归钉死（6 条既有用例全过；清除值/回退/无选卡无 dedicated 用例记 gap）。生产代码未改，T3 未启动。产品 Provider/系统参数/Registry NOT_RUN。6 条 DECISION_REQUIRED 见 §3。
