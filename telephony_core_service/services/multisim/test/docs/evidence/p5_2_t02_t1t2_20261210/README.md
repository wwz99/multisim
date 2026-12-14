# P5.2-T02 Profile 变更及恢复键 — T1/T2 只读取证与行为刻画（2026-12-10）

- 任务：P5.2-T02（Profile 变更及恢复键，Owner：Card，SIM-047/051/052/053/054，WU-04/05/08）
- 阶段：T1 定向只读取证 + T2 行为刻画与回归 Oracle（**T3 实现与 T4 审查本轮不执行**）
- 实际输入 SHA（HEAD）：`e171313a945cc386a5dba141de51bbd620348d47`（分支 `main`；基线字段 `7e4b665bea670307cc7f2d709302cc86cc9a7519`）
- 硬前置：P5.1-T01（`T1_T2_READY`）、P5.1-T02（`T1_T2_READY`）均闭合 → 本卡 T1/T2 允许；T3 仍受「通道契约冻结 + 产品门禁」约束。

## 零、任务范围校正（SOURCE_CONFIRMED，只读）

本卡 19 个 legacy_source 锚点与 **P5.2-T01 完全一致**（共享调用链），逐函数取证刻画**复用 P5.2-T01**（见 [P5.2-T01 证据](../p5_2_t01_t1t2_20261210/README.md)）。本卡聚焦 T02 差异化焦点（acceptance_assertions）：

| T02 焦点 | 本卡补读入口 |
| --- | --- |
| 两槽恢复键（读/写） | `EsimFile::DisableProfile`（esim_file.cpp:834-841 写 slot0/slot1 键）、`EsimManager::DisableProfile`（esim_manager.cpp:117 写无后缀键）、`MultiSimController::GetSimLabelIdxFromAllLocalCache`（multi_sim_controller.cpp:647-662 读 slot 键） |
| 取消/地址/Reset（context） | `EsimManager::CancelSession`（esim_manager.cpp:165，**resultCode!=OK→FAIL**）、`ResetMemory`（:193）、`SetDefaultSmdpAddress`（:203） |
| 原 66250 事实留外仓 | 架构文档 SIM_Target_Architecture_Design_v1.2.md:380/755/1176（66250 主编排，Core 只 C→短请求→R；恢复键归 T/A 接纳） |

## 一、19 锚点逐函数取证（复用 P5.2-T01）

同 P5.2-T01：6 个 `#else` stub、2 个 P5.1 共享锚点、8 个真实 Profile 操作（外层恒 SUCCESS+enumResult 双结果；DisableProfile 写 LAST_DEACTIVE_PROFILE 且 refresh 丢弃；SwitchToProfile 无论成败写 USER_PREFER_PRIMARY_SLOT="true"；EsimFile 统一通道模板）、PublishEsimProfileChange、EsimController::ProcessCommandMessage。详见 [P5.2-T01 §一](../p5_2_t01_t1t2_20261210/README.md)。

## 二、T02 焦点取证（本卡新增，SOURCE_CONFIRMED）

### 2.1 两槽恢复键（写侧）

| 键 | 写者 | 写时点 | 取值 | 读者 |
| --- | --- | --- | --- | --- |
| `persist.telephony.last_deactive_profile_slot0` | `EsimFile::DisableProfile`（esim_file.cpp:835-836，`slotId_==SLOT_ID_0`） | **开通道前**（早于 `ObtainChannelSuccessExclusive`） | `GetSimId(slotId_)` 的字符串 | `MultiSimController::GetSimLabelIdxFromAllLocalCache`（:651） |
| `persist.telephony.last_deactive_profile_slot1` | `EsimFile::DisableProfile`（:838-840，`slotId_==SLOT_ID_1`） | 开通道前 | 同上 | `GetSimLabelIdxFromAllLocalCache`（:654） |
| `persist.telephony.last_deactive_profile`（无后缀） | `EsimManager::DisableProfile`（esim_manager.cpp:117） | **EsimFile 返回后**（重新 `GetSimId`） | `GetSimId(slotId)` 字符串 | **仓内无读者**（唯一相关单测读的是另一个键 `last_deactive_profile0`，非本键；语义 OPEN-EXTERNAL） |

### 2.2 两槽恢复键（读侧，标签恢复）

`MultiSimController::GetSimLabelIdxFromAllLocalCache(simLabelIdx, slotId)`（multi_sim_controller.cpp:647）：

| # | 行为 |
| --- | --- |
| 1 | slotId==SLOT_ID_0→`simId = strtol(GetParameter(LAST_DEACTIVE_PROFILE_SLOT0, ""))`；SLOT_ID_1→同 slot1 键 |
| 2 | `simId - 1 >= allLocalCacheInfo_.size() || simId - 1 < 0` → `simLabelIdx = ESIM1` 返回（**越界/空串回退默认标签**） |
| 3 | 否则 `simIdx = allLocalCacheInfo_[simId - 1].simLabelIndex`；`simLabelIdx = simIdx > 0 ? simIdx : ESIM1` |

> 恢复键语义：存的是**当时 simId**（非 ICCID/ProfileId），读侧按 `simId-1` 作**稠密数组下标**回查 `allLocalCacheInfo_` 取 `simLabelIndex`，用于「最近停用 Profile」的标签恢复提示。空参数 `strtol("")`→0→`-1<0`→回退 ESIM1。

### 2.3 取消/地址/Reset（context，双结果一致性）

| 方法 | 外层返回语义 | 与 Profile 操作差异 |
| --- | --- | --- |
| `EsimManager::CancelSession`（esim_manager.cpp:165） | `resultCode_ != RESULT_OK` → **`TELEPHONY_ERR_FAIL`**；否则 `SUCCESS` | **外层返回反映卡结果**（`EsimResultCode`，非 `ResultInnerCode`） |
| `EsimManager::ResetMemory`（:193） | `enumResult = ...ResetMemory(...)`；恒 `SUCCESS` | 同 Profile 操作（双结果） |
| `EsimManager::SetDefaultSmdpAddress`（:203） | `enumResult = ...`；恒 `SUCCESS` | 同 Profile 操作 |

### 2.4 原 66250 事实留外仓

架构文档（SIM_Target_Architecture_Design_v1.2.md:380）：`Framework→EsimServiceClient→66250（实现在仓外）`；共宿主时经 CMI→`EsimManager::SwitchToProfile→EsimFile` 开通道/APDU。本地 Core 只做「C→应用短请求关联→R（eUICC 资源屏障）」，启用偏好由 A 接纳（WU-04）、槽位标签恢复提示由 T 接纳（WU-05）、无后缀 `last_deactive_profile` 按原节点作**旧外部输出**保留。目标不复制 66250 任务编排、不把恢复键当「关闭成功」或 Port 绑定证据。

## 三、acceptance_assertions 对照（只读）

acceptance_assertions：`Switch/Disable/Delete/Nickname、两槽恢复键、取消/地址/Reset；原 66250 事实留外仓`

| 断言 | Legacy 落点 | 结论 |
| --- | --- | --- |
| Switch/Disable/Delete/Nickname | 复用 P5.2-T01（双结果 + 通道模板） | 满足（组件级） |
| 两槽恢复键 | slot0/slot1 键由 File 写、Controller 读（标签恢复）；无后缀键 OPEN-EXTERNAL（esim_file.cpp:834-841；esim_manager.cpp:117；multi_sim_controller.cpp:647-662） | 满足（键归属已澄清：slot 键归 T，无后缀键旧外部输出） |
| 取消/地址/Reset | CancelSession 外层 FAIL；ResetMemory/SetDefaultSmdpAddress 恒 SUCCESS（esim_manager.cpp:165/193/203） | 满足（CancelSession 与 Profile 操作外层语义不一致，见 D13） |
| 原 66250 事实留外仓 | 本地只发 APDU + 写提示/偏好，不复制编排（架构文档 :380） | 满足（产品联验在 P7） |

## 四、T2 回归 Oracle（供 T3 固化 Golden）

### 4.1 恢复键

| 场景 | 前置 | 期望 |
| --- | --- | --- |
| DisableProfile slot0 | slotId_==SLOT_ID_0 | 开通道前写 `last_deactive_profile_slot0 = GetSimId(slot0)`（失败也写） |
| DisableProfile slot1 | slotId_==SLOT_ID_1 | 开通道前写 `last_deactive_profile_slot1 = GetSimId(slot1)` |
| DisableProfile 其他槽 | slotId_ 非 0/1 | 不写 slot0/slot1 键（不自行拼后缀） |
| Manager DisableProfile | EsimFile 返回后 | 写无后缀 `last_deactive_profile = GetSimId(slotId)`（不以 enumResult 成功为前提） |
| 恢复键读（slot0/1） | GetSimLabelIdxFromAllLocalCache | `strtol(GetParameter(slot键))`；`simId-1` 越界/负→ESIM1；否则取 `allLocalCacheInfo_[simId-1].simLabelIndex`（>0 取之，否则 ESIM1） |
| 恢复键空参数 | GetParameter 返回 "" | `strtol("")`=0→`-1<0`→ESIM1 |

### 4.2 取消/地址/Reset

| 场景 | 期望 |
| --- | --- |
| CancelSession 成功 | `resultCode_==RESULT_OK` → 外层 `SUCCESS` |
| CancelSession 失败 | `resultCode_!=RESULT_OK` → 外层 `TELEPHONY_ERR_FAIL` |
| ResetMemory | `enumResult = ResetMemory(...)`；外层恒 `SUCCESS` |
| SetDefaultSmdpAddress | `enumResult = ...`；外层恒 `SUCCESS` |

### 4.3 副作用断言（T3 目标测试必须覆盖）

- 恢复键**只写**（slot 键 File 写、无后缀键 Manager 写），不写账户库/不发 CES/不写角色；是「标签恢复提示」与「旧外部输出」，**不是**「关闭成功」或 Port/账户绑定证据。
- 原 66250 事实留外仓：本地不复制 66250 任务编排；Profile 变更经 R（资源屏障）→ 由 T/A 接纳绑定/偏好。
- 取消/地址/Reset 与 Profile 操作共享通道模板；CancelSession 外层返回语义独立（见 D13）。

## 五、本卡新增 DECISION_REQUIRED 待裁决清单（T3 前置确认输入）

> 说明：D1～D12 为与 P5.2-T01 共享调用链的 Profile 操作裁决项，**随本卡一并结转**（详见 [P5.2-T01 §四](../p5_2_t01_t1t2_20261210/README.md)）；D13～D17 为本卡 T02 焦点新增项。

| ID | 类别 | Legacy 现状（来源+行号） | 语义分歧/边界歧义 | 复现条件 | 待裁决 |
| --- | --- | --- | --- | --- | --- |
| D1-D12 | Profile 操作 | 同 P5.2-T01（双结果/refresh 丢弃/失败写参数/双写/Port 缓存/双对象图/错误码粒度/CA guard/CA 异步/通知未知 what/通知子节点/空库存） | 同 P5.2-T01 | 同 P5.2-T01 | 同 P5.2-T01 |
| D13 | 外层返回语义不一致 | `CancelSession` 外层 `resultCode_!=RESULT_OK→FAIL`（esim_manager.cpp:173-175），而 DisableProfile/DeleteProfile/SwitchToProfile/SetProfileNickname/ResetMemory/SetDefaultSmdpAddress 外层恒 `SUCCESS` | 同类「双结果」接口的外层返回语义不统一 | CancelSession 失败 vs 其它 Profile 操作失败 | 是否统一外层返回/结果码约定 |
| D14 | 恢复键归属三分 | 无后缀 `last_deactive_profile` 仓内**无读者**（OPEN-EXTERNAL）；slot0/slot1 键由 `MultiSimController::GetSimLabelIdxFromAllLocalCache` 读（标签恢复，归 T）；单测读的是**另一个** `last_deactive_profile0` 键 | 三键归属/语义不同，无后缀键消费者 OPEN | DisableProfile 三键同写 | 无后缀键的迁移归属与外部消费者 |
| D15 | 恢复键稠密下标 | 读侧 `allLocalCacheInfo_[simId - 1]` 按 `simId-1` 稠密下标（multi_sim_controller.cpp:656-660） | 与「稀疏 simId 合法、禁止按下标推导身份」架构矛盾；稀疏 simId 越界回退 ESIM1 | simId 稀疏（如 101） | 恢复键读侧是否改为身份查表 |
| D16 | 恢复键取值时点 | slot0/slot1 键在**开通道前**取当时 simId（esim_file.cpp:834-841），无后缀键在 **EsimFile 返回后**重新取 simId（esim_manager.cpp:116-117） | 两处取值时点不一致，卡命令前后 simId 可能变化 | DisableProfile 期间换卡/卡态变化 | 取值时点是否统一 |
| D17 | 66250 边界 | 本地只发 APDU + 写提示/偏好，不复制 66250 编排（架构文档 :380/755）；恢复键非「关闭成功」证据 | 本地步骤与外部 66250 事实接纳的边界 | Profile 变更与 66250 并发 | Target 是否保持「不复制 66250、恢复键仅提示」 |

## 六、验证证据与执行记录

- 环境与命令：同 P5.2-T01（`list --backend target` 309 例，无 esim/profile/notification/P52 命中）。
- 本卡可编译目标回归测试：**NOT_RUN / BLOCKED**（Target `card/esim/profile/` 未实现）。
- 产品门禁「真 eUICC、标签/偏好协议」：NOT_RUN。
- Legacy 精确复跑、Both/Oracle、ASan/TSan、原生构建：NOT_RUN（无实现可跑；本卡无代码/GN 改动）。

## 七、共享与边界

- 本卡 `permitted_scope`：`services/multisim/card/esim/profile/`（生产，T3）+ `services/multisim/test/cases/target/migration/p5_2_t02_test.cpp`（测试，T3）。本轮**不写任何生产/测试 C++**，仅在 `test/docs/evidence/` 新增本证据 README。
- `shared_interface`：P1.3 资料键 + P3.2/P3.3 角色/偏好契约；恢复键 slot0/slot1 归 T（WU-05）标签恢复、无后缀键为旧外部输出（OPEN-EXTERNAL）、启用偏好归 A（WU-04）；产品联验在 P7。
- `shared_file_ownership`：`SimSessionRegistry` 归 P2.1-T02；`SimCardCommandKind / 卡请求票` 归 P2.3-T02；共同 Scenario 归 P7.3；根 GN/sources.gni 归 P6.2-T01。
- 本卡 T3 落地时需新增 `p5_2_t02_test.cpp` 并由 P6.2-T01/P7.3 统一注册（本轮不注册）。

## 八、剩余缺口（整卡）

- T3 实现：通道契约冻结（P5.1 已闭合）+ D1-D17 裁决；`card/esim/profile/` 生产代码与 `p5_2_t02_test.cpp` 留待 T3。
- T4 独立审查：待 T3。
- 产品门禁（真 eUICC、标签/偏好协议）、真机、原生编译、ASan/TSan：NOT_RUN。
- 组件（Host 只读取证）结论：**T1/T2 取证刻画完成**；整卡未闭合（T3/T4 未执行）。
