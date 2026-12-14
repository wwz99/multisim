# P3.2-T02 Core/eSIM 同偏好冲突 — T1/T2 取证刻画（2026-12-10）

HEAD `e171313a945cc386a5dba141de51bbd620348d47`，只读 T1/T2，无生产代码改动。legacy_source 20 函数与 P3.2-T01 完全相同（共享 Voice/SMS/Data/Primary 调用链），逐函数取证刻画复用 [p3_2_t01_t1t2_20261210](../../../test/docs/evidence/p3_2_t01_t1t2_20261210/README.md)。本卡只补 T02 焦点：Core/eSIM 同偏好冲突、原写票、迟到收据、角色投影通知前可见。

## 1. T02 焦点取证（基于已读 20 函数源码，SHA e171313a）

### 1.1 Core/eSIM 同偏好冲突点

| 焦点 | 源码证据 | 语义 |
| --- | --- | --- |
| VSIM/EXT 门禁 | `SetPrimarySlotId`(multi_sim_controller.cpp:1502-1508) `!IsSetPrimarySlotIdAllowed()` → FAIL；`IsSetPrimarySlotIdAllowed`(:1465-1477) 检查 `VSIM_MODEM_COUNT`/`isHandleVSim`/`isVSimOutDisableProcess` | eSIM/vSIM 处理中禁止 Core 换主卡 |
| RIL 免重启分支 | `SetPrimarySlotId`(:1500-1502) `isUserSet && isRilSetPrimarySlotSupport_` → `SetPrimarySlotIdWithoutModemReboot` | Core/eSIM 同偏好走不同设备路径 |
| DSDS 模式 | `SetDsdsMode`(sim_manager.cpp:637-642) `dsdsMode_=dsdsMode` 纯内存赋值，无持久化/通知 | DSDS 模式是偏好协调开关，但未落盘 |

### 1.2 原写票与迟到收据

| 焦点 | 源码证据 | 语义 |
| --- | --- | --- |
| 换主卡重试票 | `SetPrimarySlotId`(:1543-1545) 失败 `RetrySetPrimarySlotId`；`RetrySetPrimarySlotId`(:1549-1555) `setPrimarySlotRemainCount_[slotId]` 递减 + `SendEvent(SET_PRIMARY_SLOT_RETRY_EVENT, slotId, DELAY_TIME)` | 原写票 = 槽位重试计数，迟到重试只结原票 |
| Radio 会话代次 | `SetRadioProtocol`(:106-107) `sessionId_++`；`ProcessSetRadioProtocolTimeout`(:255-258) `sessionId != sessionId_` → 丢弃 | 迟到回包以 sessionId 代次关联，旧代次丢弃 |
| 自动换主卡异步票 | `CheckIfNeedSwitchMainSlotId`(:1131-1151) `Lifecycle()->Submit(shared_from_this(), ..., true)` 捕获 `defaultSlotId/isUserSet` | 恢复/自动换主卡异步，迟到回复归原异步任务 |
| 超时未分离 | `SetRadioProtocol`(:112-119) `wait_for` 超时 `break` 后返回初始 `communicationResponseResult_=false` | 超时未结与通信失败同返 false，未分离 |

### 1.3 角色投影在通知前可见

| 焦点 | 源码证据 | 语义 |
| --- | --- | --- |
| Voice | `SetDefaultVoiceSlotId`(:1308-1328)：DB 写成功后 `std::unique_lock` 锁内逐槽 `isVoiceCard`（角色投影）→ `lock.unlock()` → `AnnounceDefaultVoiceSimIdChanged` | 投影(cache)更新在通知(broadcast)之前，消费者通知前可读 |
| SMS | `SetDefaultSmsSlotId`(:1366-1391) 同序 `isMessageCard` → `AnnounceDefaultSmsSimIdChanged` | 同上 |
| 不变抑制通知 | `SetDefaultVoiceSlotId`(:1322-1325) `curSimId==defaultVoiceSimId_` → 不广播但投影已更新 | 不变目标只更新投影不发通知 |
| 广播失败部分效果 | `SetDefaultVoiceSlotId`(:1327-1329) 广播失败返回 PUBLISH_BROADCAST_FAIL，但 DB+投影已生效 | 广播失败不回滚已写投影 |

## 2. 回归钉死

既有 9 条用例（同 P3.2-T01）全过（target 309/309、legacy 65/65，SHA e171313a）。Voice/SMS/Data/Primary 已钉死；Core/eSIM 冲突、迟到收据、投影可见性序无 dedicated 用例（gap），对应 9 条既有用例只覆盖最终投影与通知契约，不覆盖「Core 与 eSIM 同写一偏好」的并发/迟到/可见性序。

## 3. 本卡新增 DECISION_REQUIRED 待裁决清单

1. **Core/eSIM 同写唯一写者**：20 函数中无显式 eSIM 写入口（SetDsdsMode 仅内存赋值、IsSetPrimarySlotIdAllowed 仅门禁）。SHA e171313a。复现：Core `SetDefaultVoiceSlotId` 与 eSIM 偏好写同时发生时无显式冲突顺序。待裁决：eSIM 写入口（P5.2 偏好键？），Core/eSIM 冲突顺序与唯一写者。
2. **SetDsdsMode 无持久化/通知**：`dsdsMode_=dsdsMode`（sim_manager.cpp:640）。SHA e171313a。待裁决：dsdsMode 是否「同偏好」协调开关，是否需持久化。
3. **迟到回包 sessionId 代次**：RadioProtocolController 用 `sessionId_` 递增丢弃旧代次（radio_protocol_controller.cpp:256-258）。SHA e171313a。待裁决：Target 用 Request/CloseReceipt 还是沿用 sessionId 代次。
4. **原写票重试责任**：`RetrySetPrimarySlotId` 用槽位计数 + DELAY_TIME（multi_sim_controller.cpp:1549-1555）。SHA e171313a。待裁决：重试归 Role Assignment 还是 Device；迟到回包只结原票。
5. **SetRadioProtocol 超时/失败未分离**：超时 break 后返 false（radio_protocol_controller.cpp:116-119）。SHA e171313a。待裁决：超时未结（迟到收据）与通信失败分离。
6. **投影通知前可见 + 不变抑制通知**：投影先改 cache 后广播、simId 不变不广播但投影已更新（multi_sim_controller.cpp:1322-1329）。SHA e171313a。待裁决：Target 是否保留「不变不通知 + 投影先可见」语义。
7. **广播失败部分效果**：广播失败返回 PUBLISH_BROADCAST_FAIL 但 DB+投影已生效，不回滚。SHA e171313a。待裁决：是否按 CD-05 原子化（广播失败回滚投影）还是保留部分效果。

## 4. 结论

T1 取证完成（20 函数复用 T01 刻画 + 本卡 7 条 Core/eSIM/迟到收据焦点），T2 回归钉死（9 条既有用例全过；Core/eSIM 冲突/迟到收据/可见性序无 dedicated 用例记 gap）。生产代码未改，T3 未启动。产品 Provider 写域/Core/eSIM 键 NOT_RUN。7 条 DECISION_REQUIRED 见 §3。
