# P3.5-T02 Data 初始化恢复与通知 — T1/T2 取证刻画（2026-12-10）

HEAD `e171313a945cc386a5dba141de51bbd620348d47`，只读 T1/T2，无生产代码改动。legacy_source 10 函数与 P3.5-T01 相同（Voice/SMS/Data 子集），逐函数取证刻画复用 [p3_2_t01_t1t2_20261210](../../../test/docs/evidence/p3_2_t01_t1t2_20261210/README.md)。本卡补 P3.5-T02 焦点：Data 初始化恢复（原系统参数→有效角色→恢复顺序→最终 Registry 广播）。

## 1. Data 初始化恢复与通知焦点

| 焦点 | 源码证据 | 语义 |
| --- | --- | --- |
| 目标解析 | `GetTargetDefaultSimId`(multi_sim_controller.cpp:1393-1408) slotId!=REMOVE 且 !IsValidData→NO_SIM_CARD、!IsSimActiveLocked→NOT_ACTIVE、否则 simId=localCacheInfo_[slotId].simId | Data setter 不调此函数（见下） |
| 数据卡无校验 | `SetDefaultCellularDataSlotId`(:1417-1422) 直接 SaveDefaultCellularDataSlotIdInfo + WriteDefaultDataSlotIdBehaviorEvent + 恒 SUCCESS | 无 GetTargetDefaultSimId 校验 |
| 原系统参数持久化 | `SaveDefaultCellularDataSlotIdInfo`(:1712-1716) `SetParameter(MAIN_CELLULAR_DATA_SLOTID_KEY, to_string(slotId))` + `lastCellularDataSlotId_=slotId` + `SendDefaultCellularDataBroadCast` | 参数先写、内存再改、最后广播 |
| 有效角色读回 | `GetDefaultCellularDataSlotId`(:1412-1414) 返回 `lastCellularDataSlotId_` | 查询读内存投影，非参数 |
| 初始化恢复 | `InitMainCardSlotId`(:1718-1724，不在本卡 10 函数清单) `GetParameter(MAIN_CELLULAR_DATA_SLOTID_KEY)` → `lastCellularDataSlotId_=atoi(...)` | 重启后从参数恢复内存投影 |
| 最终广播 | `SaveDefaultCellularDataSlotIdInfo` 的 `SendDefaultCellularDataBroadCast` 在 SetParameter+lastCellularDataSlotId_ 之后 | 投影先可见后通知 |

## 2. 回归钉死

既有 6 条用例全过（e171313a）：`RealSimPrimary.IndependentDefaultDataUsesOriginalManagerContract`、`AF2Data.LiveDualSimSetDefaultDataThroughLegacyEntry` 等（target 309/309、legacy 65/65）。「Data 初始化恢复顺序（参数→内存→广播）」无 dedicated 用例记 gap。

## 3. 本卡新增 DECISION_REQUIRED 待裁决清单

1. **数据卡无校验**：SetDefaultCellularDataSlotId 无 GetTargetDefaultSimId 校验（multi_sim_controller.cpp:1417-1422），对比 Voice/SMS 有。SHA e171313a。待裁决：Legacy 缺陷还是特性，Target 是否补校验。
2. **系统参数写失败未检查**：SaveDefaultCellularDataSlotIdInfo SetParameter 返回未检查（:1713-1714）。SHA e171313a。待裁决：SetParameter 失败是否影响投影/广播。
3. **恢复顺序**：参数先写→lastCellularDataSlotId_ 再改→最后广播（:1713-1716）；重启后 InitMainCardSlotId 从参数恢复内存（:1722-1724，不在清单）。SHA e171313a。待裁决：恢复顺序（参数→内存→广播）是否保留。
4. **SetDefaultCellularDataSlotId 恒 SUCCESS**：外层显式成功，不反映参数写失败（:1419-1422）。SHA e171313a。待裁决：是否映射参数写失败错误。
5. **SetDefaultVoice/SmsCard predicates 空**：sim_rdb_helper.cpp:290/310（同 P3.5-T01）。SHA e171313a。待裁决：写域端口 predicates 显式化。

## 4. 结论

T1 取证完成（10 函数复用刻画 + Data 参数持久化/恢复顺序/广播焦点），T2 回归钉死（6 条既有用例全过；Data 恢复顺序无 dedicated 用例记 gap）。生产代码未改，T3 未启动。产品 Provider/系统参数/Registry NOT_RUN。5 条 DECISION_REQUIRED 见 §3。
