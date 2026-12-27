# P2.1-T01 个性化锁锁因投影的 Host 验证

| 项目 | 内容 |
| --- | --- |
| 记录号 | `AI-P21T01-LD03-HOST-VERIFIED-20261227`（前序计划记录 `AI-P21T01-LD03-HOST-20261227`） |
| 任务和规则 | `P2.1-T01` · `LD-03` |
| 授权版本 | `2026-12-20.1`（L2：个性化锁 4～11 按已定义状态映射投影锁因，无定义值走既有未知路径） |
| 被测提交 | `0bcd31ccc23834decaf19438b001401ec112e48c`（T2 刻画提交 `e65e061a6e6f3fa18a75d03367e039398ef62e64`） |
| 环境 | Linux Host（Ubuntu 24.10，clang 19），工作区干净。Legacy 走真实 SimManager/SimStateHandle（StateProtocol 与 PrimaryEnvironment 两种装配），Target 走真实 SimSessionRegistry。 |

## 验证结果

- [LD-03/mapped] `SimAdvancedTest.PersonalizedLockReasonProjection` 与 `MigrationP21T01.PersonalizedLockReasonProjection` 对同一组步骤逐行自检：观察槽从 READY 依次进入 PH_NET_PIN、PH_NET_PUK、PH_NET_SUB_PIN、PH_NET_SUB_PUK、PH_SP_PIN、PH_SP_PUK，Legacy 经 `SimStateHandle::SimLockStateEscape` 投影公开态 LOCKED 并向 Registry 送出 LockReason 3～8，Target 经 `SimSessionRegistry::ObservePhysicalCard` 投影同一公开态与同数值的 `SimPhysicalLockReason`；同态重复无新 Registry 输出，返回 READY 后锁因清为 SIM_NONE，邻槽全程 READY。双端报告 sim-ded_h4dd：oracle PASS、legacy_target PASS、16 行一致。
- [LD-03/mapped] 变体 sim-pivv2obo：`BV-PERSO-NET-PIN-REASON-DROPPED-LEGACY`（SimLockStateEscape 不再给 PH_NET_PIN 赋 SIM_PN_PIN）与 `BV-TARGET-PERSO-NET-PIN-REASON-DROPPED`（ObservePhysicalCard 把 PH_NET_PIN 留在未知路径）均在 `ph-net-pin/observed` 行以 `BEHAVIOR_MISMATCH` 检出，恢复后基线重新通过。
- [LD-03/unknown] PIN2/PUK2 原始状态（4、5）在 Legacy 落入 `SimStateEscape` 的 default 分支：`RealStateQueries.Pin2RawStatusKeepsUnknownProjection` 在真实图上确认公开态 UNKNOWN（非 LOCKED）、`GetSimIccStatus` 保留原始值、卡型保持 USIM。`MigrationP21T01.Pin2RawStatusKeepsUnknownPath` 确认 Target 接纳为 Unknown/None、会话锁态 Unknown，范围外原始值（12、99）仍被拒绝且保留上次接纳状态。
- [LD-03/unknown] 登记册中 LD-03 保持 AWAITING_DECISION；本记录只声明 Host 范围内按 L2 分流与 Legacy 已定义行为的实现与证据，不声明产品会上报这些原始值，也不改变对外呈现。

## 复跑命令

从仓库根运行，保留每次执行输出的 `result.json`。

```bash
TEST=telephony_core_service/services/multisim/test
python3 -B "$TEST/scripts/test.py" run --backend both --filter SIM-PERSO-LOCK-REASON --full-evidence
python3 -B "$TEST/scripts/test.py" mutation --filter BV-PERSO-NET-PIN-REASON-DROPPED-LEGACY:BV-TARGET-PERSO-NET-PIN-REASON-DROPPED
python3 -B "$TEST/scripts/test.py" run --backend legacy --filter 'RealStateQueries.Pin2RawStatusKeepsUnknownProjection' --full-evidence
python3 -B "$TEST/scripts/test.py" run --backend target --filter 'MigrationP21T01.Pin2RawStatusKeepsUnknownPath' --full-evidence
```
