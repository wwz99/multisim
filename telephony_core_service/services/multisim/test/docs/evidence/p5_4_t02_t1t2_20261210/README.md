# P5.4-T02 外仓协作 — T1/T2 只读取证与行为刻画（2026-12-10）

- 任务：P5.4-T02（外仓协作，Owner：Card，SIM-047/048/049/050/051/052/053/054/057，WU-04/05/08）
- 阶段：T1 定向只读取证 + T2 行为刻画与回归 Oracle（**T3 实现与 T4 审查本轮不执行**）
- 实际输入 SHA（HEAD）：`e171313a945cc386a5dba141de51bbd620348d47`（分支 `main`；基线字段 `7e4b665bea670307cc7f2d709302cc86cc9a7519`）
- 硬前置：P5.2-T01/T02、P5.3-T01/T02 均已 `T1_T2_READY`（本轮已闭合）→ 本卡 T1/T2 允许；T3 仍受「eSIM/vSIM/通信共享/EXT 外部调用者」产品门禁约束。

## 零、任务范围校正（SOURCE_CONFIRMED，只读）

本卡 35 个 legacy_source 锚点与 **P5.4-T01 完全一致**（共享调用链），逐函数取证刻画**复用 P5.4-T01**（见 [P5.4-T01 证据](../p5_4_t01_t1t2_20261210/README.md)）。本卡聚焦 T02 差异化焦点（acceptance_assertions）：`66250/vSIM/厂商 Hook 及通信共享触发时验证真实权属和外部回包`。

## 一、T02 焦点取证（本卡新增，SOURCE_CONFIRMED）

### 1.1 外仓协作的五个外部调用者

| 外部调用者 | 本地落点 | 权属 |
| --- | --- | --- |
| 66250（eSIM 服务） | `EsimServiceClient::GetProxy`（esim_service_client.cpp:65）加载 `TELEPHONY_ESIM_SERVICE_SYS_ABILITY_ID=66250` SA；DeathRecipient 边界 | 66250 主编排，本地只发 APDU+写提示 |
| vSIM | `MultiSimController::IsSetPrimarySlotIdAllowed`（multi_sim_controller.cpp:1480）用 `TELEPHONY_EXT_WRAPPER.isHandleVSim_`/`isVSimInDisableProcess_` + `VSIM_MODEM_COUNT` vs `THREE_MODEMS` 编译门；`SetPrimarySlotId` 返回 `FAIL`（:1504-1507） | vSIM 处理外仓，本地只阻塞 |
| 厂商 Hook | `TELEPHONY_EXT_WRAPPER` = `DelayedRefSingleton<TelephonyExtWrapper>::GetInstance()`（telephony_ext_wrapper.h:275）；函数指针 `sendEvent_`（SEND_EVENT）、`isHandleVSim_`、`isVSimInDisableProcess_` 等 | 厂商 ABI 不改；`sendEvent_` 结果被忽略（见 D8） |
| CA 校验绑定 | `EsimController::ProcessCommandMessage`（esim_controller.cpp:68）`ffrt::submit`→`dlopen(ESIM_CA_LIBPATH)`→`dlsym("CAEsimStartEuiccCheckBinding")`→`SetVerifyResult` | CA 库外仓，本地只存结果 |
| 通信共享（共享 RIL） | `TelRilBase::CreateTelRilRequest`（tel_ril_base.cpp:47）全局静态 `requestMap_`/`nextSerialId_`；`SimResourceRadioRuntime`（device/resource） | Core 持有共享 RIL，SIM 不复制 |

### 1.2 `IsSetPrimarySlotIdAllowed()`（multi_sim_controller.cpp:1480）

| # | 行为 |
| --- | --- |
| 1 | `isHandleVSim = TELEPHONY_EXT_WRAPPER.isHandleVSim_ && isHandleVSim_()` |
| 2 | `isVSimOutDisableProcess = isVSimInDisableProcess_ && !isVSimInDisableProcess_()` |
| 3 | `VSIM_MODEM_COUNT != THREE_MODEMS && isHandleVSim && isVSimOutDisableProcess` → false |
| 4 | `VSIM_MODEM_COUNT == THREE_MODEMS && isHandleVSim` → false |
| 5 | 否则 true |

> vSIM 权属经 EXT 厂商 Hook（`isHandleVSim_`/`isVSimInDisableProcess_`）与编译常量 `VSIM_MODEM_COUNT`/`THREE_MODEMS` 双重门控；本地只据其结果阻塞切卡（返回 `FAIL`）。

### 1.3 外部回包处理

| 外部回包 | 处理 |
| --- | --- |
| 66250 SA 加载回调 | `OnLoadSystemAbilitySuccess` 持锁 notify / `OnLoadSystemAbilityFail` 置 `isLoadSAFailed_`（不 notify，见 P5.3-T01 D1） |
| 66250 SA 死亡 | `EsimServiceClient::OnRemoteDied`→`RemoveDeathRecipient`（identity check） |
| CA 结果 | `SetVerifyResult`（成功且无卡拒存） |
| EXT `sendEvent_` 结果 | **被忽略**（StkManager::SendTerminalResponseCmd 恒返 SUCCESS，见 P5.4-T01 D4） |

## 二、acceptance_assertions 对照（只读）

acceptance_assertions：`66250/vSIM/厂商 Hook 及通信共享触发时验证真实权属和外部回包`

| 断言 | Legacy 落点 | 结论 |
| --- | --- | --- |
| 66250 真实权属 | 66250 主编排，本地只发 APDU+提示（架构文档） | 组件级满足；产品联验在 P7 |
| vSIM 真实权属 | `IsSetPrimarySlotIdAllowed` EXT hook + 编译门（multi_sim_controller.cpp:1480-1492） | 满足「本地只阻塞」；vSIM 权属 OPEN-EXTERNAL（见 D7） |
| 厂商 Hook 外部回包 | `TELEPHONY_EXT_WRAPPER.sendEvent_` 结果忽略（stk_manager.cpp:71-75） | 部分（结果被吞，见 D8） |
| 通信共享真实权属 | 共享 RIL 全局 `requestMap_`/`nextSerialId_`（tel_ril_base.cpp:22-23） | 满足「Core 持共享 RIL」；产品门禁 |

## 三、T2 回归 Oracle（供 T3 固化 Golden）

| 场景 | 期望 |
| --- | --- |
| vSIM 处理中切卡 | `IsSetPrimarySlotIdAllowed` 用 EXT hook+编译门；不满足→`FAIL`（"in vsim handle, not allowed switch card"） |
| USER_CONFIRM STK 经 EXT | `sendEvent_` 非空→转发（结果忽略）→`SUCCESS` |
| CA 校验绑定 | `ffrt::submit`→dlopen/dlsym→`SetVerifyResult`（成功且无卡拒存） |
| 66250 SA 加载失败 | 8s 后 null（fail 不 notify） |
| 通信共享请求票 | `CreateTelRilRequest` 全局 serial+requestMap_，`FindTelRilRequest` 匹配 serial |

## 四、本卡新增 DECISION_REQUIRED 待裁决清单（T3 前置确认输入）

> 说明：本卡 35 锚点的 DECISION_REQUIRED 随来源卡结转（P5.1 D1-D15/P5.2 D1-D17/P5.3 D1-D12/P5.4-T01 D1-D6）。下表仅列本卡 T02「外仓协作」新增项。

| ID | 类别 | Legacy 现状（来源+行号） | 语义分歧/边界歧义 | 复现条件 | 待裁决 |
| --- | --- | --- | --- | --- | --- |
| D7 | vSIM 权属 | `IsSetPrimarySlotIdAllowed` 用 `isHandleVSim_`/`isVSimInDisableProcess_` EXT hook + `VSIM_MODEM_COUNT`/`THREE_MODEMS` 编译门（multi_sim_controller.cpp:1480-1492） | vSIM 处理在外仓，本地只阻塞；真实 vSIM 权属与编译门语义 | vSIM 启停/三 modem | vSIM 权属与编译门归属 |
| D8 | 厂商 Hook 结果 | `TELEPHONY_EXT_WRAPPER.sendEvent_` 返回 bool 但被忽略（stk_manager.cpp:71-75）；与「不吞默认/失败分支」契约矛盾 | 厂商 ABI 不改，但失败分支被吞 | EXT sendEvent_ 返回 false | 厂商 Hook 失败是否透传 |
| D9 | 66250/通信共享权属 | `EsimServiceClient` 66250 SA + `TelRilBase` 全局 requestMap_ + `SimResourceRadioRuntime`（Core 持共享 RIL） | 外部回包（SA 回调/CA 结果）与本地结果的分离 | 66250 回包/通信共享并发 | 外部回包与本地结果的因果/权属边界 |

## 五、验证证据与执行记录

- 环境与命令：同 P5.4-T01（`list --backend target` 309 例，无 esim/P54 命中）。
- 本卡可编译目标回归测试：**NOT_RUN / BLOCKED**（Target `card/esim/` 根部无生产实现）。
- 产品门禁「eSIM/vSIM/通信共享/EXT 外部调用者」：NOT_RUN。
- Legacy 精确复跑、Both/Oracle、ASan/TSan、原生构建：NOT_RUN（无实现可跑；本卡无代码/GN 改动）。

## 六、共享与边界

- 本卡 `permitted_scope`：`services/multisim/card/esim/`（生产，T3）+ `services/multisim/test/cases/target/migration/p5_4_t02_test.cpp`（测试，T3）。本轮**不写任何生产/测试 C++**，仅在 `test/docs/evidence/` 新增本证据 README。
- `mechanism`：`card/esim/` 根部，复用现有 `SimLocalCardRequests/ProfileRequests/LegacyProfileResult`；其他 Owner 修改归对应目录预算。
- `shared_file_ownership`：`SimResourceBarrier / SimResourceRadioRuntime` 归 P2.2-T02（通信共享/共享 RIL）；`SimCardCommandKind / 卡请求票` 归 P2.3-T02；共同 Scenario 归 P7.3；根 GN/sources.gni 归 P6.2-T01。
- 本卡 T3 落地时需新增 `p5_4_t02_test.cpp` 并由 P6.2-T01/P7.3 统一注册（本轮不注册）。

## 七、剩余缺口（整卡）

- T3 实现：复用现有 `card/esim/` 对象图 + D7-D9（本卡新增）+ 各来源卡 DECISION_REQUIRED 裁决。
- T4 独立审查：待 T3。
- 产品门禁（eSIM/vSIM/通信共享/EXT 外部调用者）、真机、原生编译、ASan/TSan：NOT_RUN。
- 组件（Host 只读取证）结论：**T1/T2 取证刻画完成**；整卡未闭合（T3/T4 未执行）。
