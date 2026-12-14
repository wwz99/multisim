# P5.2-T01 EID、库存、Port 及通知 — T1/T2 只读取证与行为刻画（2026-12-10）

- 任务：P5.2-T01（EID、库存、Port 及通知，Owner：Card，SIM-047/051/052/053/054，WU-04/05/08）
- 阶段：T1 定向只读取证 + T2 行为刻画与回归 Oracle（**T3 实现与 T4 审查本轮不执行**）
- 实际输入 SHA（HEAD）：`e171313a945cc386a5dba141de51bbd620348d47`（分支 `main`；基线字段 `7e4b665bea670307cc7f2d709302cc86cc9a7519`）
- 硬前置：P5.1-T01（`T1_T2_READY`）、P5.1-T02（`T1_T2_READY`）均已闭合 → 本卡 T1/T2 允许；T3 仍受「通道契约冻结（与 P4.6 同源）+ 产品门禁」约束。
- 后端/环境：Target Host 309 例可枚举，无 esim/profile/notification/P52 用例；Linux WSL2 x86_64、glibc。

## 零、任务范围校正（SOURCE_CONFIRMED，只读）

19 个 legacy_source 锚点分类：

| 类别 | 锚点 | 说明 |
| --- | --- | --- |
| 真实装配 | `EsimManager::OnInit`（esim_manager.cpp:35） | 复用 P5.1（每槽普通+低优先级双 EsimFile、跳 SIM_SLOT_2） |
| 真实 Profile 操作（Manager 层） | `DisableProfile`（:108）、`DeleteProfile`（:301）、`SwitchToProfile`（:311）、`SetProfileNickname`（:323） | 槽校验→委托 EsimFile→外层 int 恒 SUCCESS，`enumResult` 承载卡结果；部分写系统参数 |
| 真实 Profile 操作（File 层） | `EsimFile::DisableProfile`（esim_file.cpp:832）、`DeleteProfile`（:2706）、`SwitchToProfile`（:2734）、`SetProfileNickname`（:2763） | 统一模板：重置结果→`ObtainChannelSuccessExclusive`→`ProcessXxx`→20s 等→`SyncCloseChannel` |
| 共享锚点（复用 P5.1） | `EsimFile::ProcessListNotifications`（:2276）、`EsimFile::ObtainChannelSuccessExclusive`（:77） | 见 [P5.1-T01 证据](../p5_1_t01_t1t2_20261210/README.md) |
| 通知发布 | `EsimManager::PublishEsimProfileChange`（esim_manager.cpp:419） | enabledProfileNum_ 缓存 + NotifyObserver（param/slotId） |
| CA 校验绑定 | `EsimController::ProcessCommandMessage`（esim_controller.cpp:68） | ffrt::submit 异步 → dlopen/dlsym CA → SetVerifyResult |
| `#else` stub（无 eSIM 编译） | `OnInit`（:450）、`DisableProfile`（:476）、`DeleteProfile`（:573）、`SwitchToProfile`（:578）、`SetProfileNickname`（:584）、`PublishEsimProfileChange`（:634） | 均返回 `TELEPHONY_ERR_CORE_SERVICE_NOT_SUPPORTED_ESIM` 或空 |

Target 目录 `services/multisim/card/esim/profile/` **不存在**（`card/esim/` 仅 profile/request 类型，无 profile 管理）。本轮无 Target 对象图可测，T2 只产 Oracle（供 T3 固化 Golden）。

## 一、锚点逐项取证

### 1.1 真实 Profile 操作（EsimManager 层，均先 `IsValidSlotId(slotId, esimFiles_) && esimFiles_[slotId]!=nullptr` → `LOCAL_PTR_NULL`）

| 方法 | 委托 | 附加副作用 | 外层返回 |
| --- | --- | --- | --- |
| `DisableProfile`（:108） | `esimFiles_[slotId]->DisableProfile(portIndex, iccId)` → `enumResult` | `SetParameter(LAST_DEACTIVE_PROFILE, to_string(GetSimId(slotId)))`（:116-117）；`refresh` 参数**未使用** | `SUCCESS`（恒） |
| `DeleteProfile`（:301） | `esimFiles_[slotId]->DeleteProfile(iccId)` → `enumResult` | 无 | `SUCCESS`（恒） |
| `SwitchToProfile`（:311） | `esimFiles_[slotId]->SwitchToProfile(portIndex, iccId, forceDisableProfile)` → `enumResult` | `SetParameter(USER_PREFER_PRIMARY_SLOT, "true")`（:319，**无论 enumResult 成败**） | `SUCCESS`（恒） |
| `SetProfileNickname`（:323） | `esimFiles_[slotId]->SetProfileNickname(iccId, nickname)` → `enumResult` | 无 | `SUCCESS`（恒） |

> **双结果契约**：外层 `int` 在槽校验通过后恒 `TELEPHONY_ERR_SUCCESS`，卡操作的真实结果在 `enumResult`（`int32_t&`，为 `ResultInnerCode`/`EsimResultCode` 的整型）。调用方须读 `enumResult` 而非外层返回值。

### 1.2 真实 Profile 操作（EsimFile 层，统一模板）

模板：`xxxResult_ = RESULT_EUICC_CARD_DEFALUT_ERROR` → 设 `esimProfile_` 字段 → `ObtainChannelSuccessExclusive(msgType)`（失败→result=flag+return）→ `BuildCallerInfo` + `ProcessXxx`（失败→`SyncCloseChannel`+return，result 保持 DEFAULT_ERROR）→ `xxxCv_.wait_for(20s)`（超时→`SyncCloseChannel`+return，DEFAULT_ERROR）→ `SyncCloseChannel`+return result。

| 方法 | 特有前置副作用 | 结果成员 |
| --- | --- | --- |
| `DisableProfile`（:832） | `slotId_==SLOT_ID_0`→`SetParameter(LAST_DEACTIVE_PROFILE_SLOT0, simId)`；`slotId_==SLOT_ID_1`→`SetParameter(LAST_DEACTIVE_PROFILE_SLOT1, simId)`（:834-841，**通道打开前**，失败也写） | `disableProfileResult_` |
| `DeleteProfile`（:2706） | 无 | `delProfile_` |
| `SwitchToProfile`（:2734） | 设 `esimProfile_.forceDisableProfile` | `switchResult_` |
| `SetProfileNickname`（:2763） | 无 | `setNicknameResult_` |

### 1.3 Port 缓存（behavior_contracts「不将缓存 PortIndex 直接推导持久账户绑定」）

- `EsimFile::GetEsimPortIndex()`（esim_file.cpp:743）：**仅返回 `esimProfile_.portIndex` 缓存成员**（最近一次 set 的值），不读卡、不推导账户绑定。
- `EsimManager::GetEsimPortIndex`（esim_manager.cpp:90-105）：槽校验→`esimFiles_[slotId]->GetEsimPortIndex()`。

### 1.4 库存（EuiccInfo2，context 入口）

- `EsimFile::ObtainEuiccInfo2(portIndex)`（esim_file.cpp:2935）：`currentChannelIdOccupiedMutex_` 持锁；`euiccInfo2Result_ = EuiccInfo2()`；设 `esimProfile_.portIndex`；`ObtainChannelSuccessExclusive`（失败→resultCode=flag）；`ProcessObtainEuiccInfo2`（失败→`SyncCloseChannel`+`DATA_PROCESS_ERROR`）；20s 等（超时→`SyncCloseChannel`+`WAIT_TIMEOUT`）；`SyncCloseChannel`+返回。空库存/错误由 `euiccInfo2Result_.resultCode_` 区分。

### 1.5 通知发布（真实）

`PublishEsimProfileChange(slotId, what, param)`（esim_manager.cpp:419）：

| 条件 | 行为 |
| --- | --- |
| `observerHandler_==nullptr` 或 slotId 越界 | 返回 |
| `what == RADIO_ESIM_ENABLED_PROFILE_NUM` | `enabledProfileNum_ = param`；`NotifyObserver(what, param)` |
| `what ∈ [RADIO_ESIM_ENABLING_PROFLIE_START, RADIO_ESIM_END]` | `NotifyObserver(what, slotId)` |
| 其它 | 无动作 |

`RegisterCoreNotify`（:388）对 `RADIO_ESIM_ENABLED_PROFILE_NUM` 注册时回发 `enabledProfileNum_`（:400-402）。

### 1.6 CA 校验绑定

- `EsimController::ProcessCommandMessage(slotId, cmdData)`（esim_controller.cpp:68）：`ffrt::submit([=](){ ProcessCommandByCa(slotId, cmdData); })` —— 异步派发到 CA。
- `ProcessCommandByCa`（:83）：`caMutex_` 锁；`dlopen(ESIM_CA_LIBPATH)`（失败仅日志）；`dlsym("CAEsimStartEuiccCheckBinding")`（失败仅日志）；成功→`SetVerifyResult(slotId, func(...))`。
- `SetVerifyResult(slotId, isVerifySuccess)`（:100）：slotId 越界→返回；`setVerifyResultMutex_` 锁；`HasSimCard(slotId, hasSimCard)`；**`isVerifySuccess && !hasSimCard`→返回（成功但无卡则拒存）**；否则 `isVerifySuccess_[slotId]=isVerifySuccess`。
- `GetVerifyResult`（:119）：越界→false；否则 `isVerifySuccess_[slotId]`。
- `ChecIsVerifyBindCommand`（:44，函数名拼写 `Chec`）：`toupper` 后校验 `CHECK_CMD_HEAD`/`CHECK_CMD_TAG`/`CHECK_GET_INPUT_TAG`，再比对 `VERIFY_BIND_START_DATA`/`VERIFY_BIND_END_DATA`。

### 1.7 `#else` stub（无 `CORE_SERVICE_SUPPORT_ESIM` 编译）

6 个 stub 锚点（`OnInit`/`DisableProfile`/`DeleteProfile`/`SwitchToProfile`/`SetProfileNickname`/`PublishEsimProfileChange`）——`OnInit` 返回 `false`，四个 Profile 操作返回 `TELEPHONY_ERR_CORE_SERVICE_NOT_SUPPORTED_ESIM`，`PublishEsimProfileChange` 为空。与真实分支**编译期互斥**（`#ifdef CORE_SERVICE_SUPPORT_ESIM`/`#else`）。

## 二、acceptance_assertions 对照（只读）

acceptance_assertions：`正常与低优先级对象、空库存、换端口和回读一致`

| 断言 | Legacy 落点 | 结论 |
| --- | --- | --- |
| 正常与低优先级对象 | `esimFiles_`（profile 操作）与 `esimFilesLowPriority_`（通知，如 RemoveNotificationFromList esim_manager.cpp:297）两个对象图 | 组件级满足；物理共享产品门禁 |
| 空库存 | `ObtainEuiccInfo2` 空/错误由 `resultCode_` 区分（:2935-2965） | 满足（错误码与空列表分离，待产品真卡） |
| 换端口 | `esimProfile_.portIndex` 为缓存成员（GetEsimPortIndex :743）；`esimProfile_.portIndex = portIndex` 在每次操作前更新 | 满足（Port 为缓存非绑定） |
| 回读一致 | Profile 操作后 read-back（GetEuiccProfileInfoList/GetProfile）反映变更 | 组件级 NOT_RUN（无真卡）；产品门禁 |

## 三、T2 回归 Oracle（供 T3 固化 Golden）

### 3.1 双结果与副作用

| 场景 | 前置 | 期望 |
| --- | --- | --- |
| 槽非法 | slotId 非法/esimFiles_[slotId] 空 | 外层 `LOCAL_PTR_NULL`，enumResult 未写 |
| DisableProfile 成功/失败 | 槽合法 | 外层恒 `SUCCESS`；enumResult=卡结果；写 `LAST_DEACTIVE_PROFILE` + `LAST_DEACTIVE_PROFILE_SLOT0/1`（失败也写 slot 参数） |
| DeleteProfile | 槽合法 | 外层 `SUCCESS`；enumResult=delProfile_ |
| SwitchToProfile | 槽合法 | 外层 `SUCCESS`；enumResult=switchResult_；**无论成败写 `USER_PREFER_PRIMARY_SLOT="true"`** |
| SetProfileNickname | 槽合法 | 外层 `SUCCESS`；enumResult=setNicknameResult_ |
| refresh 参数 | DisableProfile(refresh=任意) | 被忽略（不传 File 层） |

### 3.2 通道模板错误粒度

| 场景 | 期望 |
| --- | --- |
| 开通道失败 | result = 对应 ResultInnerCode（CHANNEL_IN_USE/OPEN_FAILED） |
| 编码失败 | SyncCloseChannel + result 保持 `DEFAULT_ERROR`（非更具体码） |
| 20s 超时 | SyncCloseChannel + result 保持 `DEFAULT_ERROR`（非 WAIT_TIMEOUT） |

### 3.3 Port/库存/通知/CA

| 场景 | 期望 |
| --- | --- |
| GetEsimPortIndex | 返回 `esimProfile_.portIndex`（缓存，不读卡、不推导绑定） |
| ObtainEuiccInfo2 空库存 | `resultCode_` 区分空/错误；开通道失败→flag、编码失败→DATA_PROCESS_ERROR、超时→WAIT_TIMEOUT |
| PublishEsimProfileChange | `RADIO_ESIM_ENABLED_PROFILE_NUM`→缓存+NotifyObserver(what,param)；`[ENABLING_START,END]`→NotifyObserver(what,slotId)；其它无动作 |
| ProcessCommandMessage | ffrt::submit 异步；CA dlopen/dlsym 失败仅日志；`SetVerifyResult` 成功但无卡→拒存 |
| 无 eSIM 编译 | 全 stub 返回 NOT_SUPPORTED/false/空 |

### 3.4 副作用断言（T3 目标测试必须覆盖）

- Profile 操作**只经 `telRilManager_` 发逻辑通道命令 + 写系统参数 + 写本地结果成员**，不写账户库、不发 CES、不写角色；`enumResult` 是卡结果透传，不折合为账户绑定。
- Port 是**缓存**，禁止由 PortIndex 直接推导持久账户绑定；换端口后 read-back 以卡回读为准（产品）。
- 通知 `enabledProfileNum_`/`NotifyObserver` 保留卡序号与事件，不混作 CES（复用 P5.1 通知契约）。
- CA 校验绑定：成功但无卡→拒存；失败仍存（不对称，见 D8）。

## 四、本卡新增 DECISION_REQUIRED 待裁决清单（T3 前置确认输入）

> 说明：Target `card/esim/profile/` 尚未实现，「两边来源」一律为【Legacy 现状（SOURCE_CONFIRMED，SHA e171313a）】vs【Target 待裁决（尚无实现）】。

| ID | 类别 | Legacy 现状（来源+行号） | 语义分歧/边界歧义 | 复现条件 | 待裁决 |
| --- | --- | --- | --- | --- | --- |
| D1 | 双结果语义 | EsimManager 四个 Profile 操作外层恒 `SUCCESS`，卡结果仅 `enumResult`（esim_manager.cpp:108/301/311/323） | 外层 int 不反映卡操作失败，调用者无法从返回码发现失败 | 卡操作失败（开通道失败/超时） | Target 是否保留「外层恒 SUCCESS + enumResult 承载」 |
| D2 | refresh 丢弃 | `DisableProfile` 签名含 `bool refresh` 但从不使用/传递（esim_manager.cpp:108-119） | refresh 语义未落地 | 调用带 refresh=true | refresh 是否应透传到 File 层/移除 |
| D3 | 部分效果（参数写） | `EsimFile::DisableProfile` 在通道打开**前**写 `LAST_DEACTIVE_PROFILE_SLOT0/1`（:834-841）；`SwitchToProfile` 无论成败写 `USER_PREFER_PRIMARY_SLOT`（:319） | 失败也持久化系统参数 | 开通道失败/切换失败 | 参数写是否应延迟到成功确认后 |
| D4 | 系统参数双重写 | `DisableProfile` Manager 写 `LAST_DEACTIVE_PROFILE`，File 写 `LAST_DEACTIVE_PROFILE_SLOT0/1`（两处不同参数） | 两处参数语义与一致性 | DisableProfile 成功 | 参数写入归属（单写者） |
| D5 | Port 缓存边界 | `GetEsimPortIndex` 返回 `esimProfile_.portIndex` 缓存（esim_file.cpp:743） | 缓存 PortIndex 与真实卡端口可能漂移 | 换端口后未重读 | Port 缓存失效/重读策略 |
| D6 | 普通/低优先级对象 | `esimFiles_`（profile 操作）与 `esimFilesLowPriority_`（通知）双对象图（esim_manager.cpp:44-54/297） | 两对象图共享物理 RIL，读写互斥/共享语义 | 普通+低优先级并发 | Target 双对象图与资源共享拓扑 |
| D7 | 错误粒度不一致 | File 层 profile 操作编码失败/超时返回 `DEFAULT_ERROR`，而 `ObtainEuiccInfo2` 返回 `DATA_PROCESS_ERROR`/`WAIT_TIMEOUT`（esim_file.cpp:832/2706/2734/2763 vs :2949/2960） | 同类失败错误码粒度不统一 | 编码失败/超时 | 统一错误码粒度 |
| D8 | CA 结果非对称 guard | `SetVerifyResult` 仅「成功且无卡」拒存，失败无论无卡都存（esim_controller.cpp:108-116） | 成功/失败不对称 | 无卡时 CA 失败 | 失败结果是否也应受卡存在约束 |
| D9 | CA 异步生命周期 | `ProcessCommandMessage` `ffrt::submit([=])` 捕获 `this`（esim_controller.cpp:71），CA dlopen/dlsym 失败仅日志（:87-95） | 单例寿命稳定，但 CA 失败静默 | CA 库缺失/符号缺失 | CA 失败的可观测性与生命周期 |
| D10 | 通知事件分类 | `PublishEsimProfileChange` 仅两类 what 有动作，其它静默（esim_manager.cpp:429-434） | 未知 what 静默丢弃 | 未知事件 id | 未知事件处理 |
| D11 | 通知序号/错误（结转） | `ProcessListNotifications`/`CreateNotification` 缺子节点静默部分（esim_file.cpp:2297-2346） | 同 P5.1 D9 | 卡通知 TLV 缺子节点 | 结转 P5.1 裁决 |
| D12 | 库存空/错误 | `ObtainEuiccInfo2` 空库存与错误由 `resultCode_` 区分（:2935-2965） | 空列表 vs 错误语义 | 空 eUICC 库存 | 空库存是否需独立信号 |

## 五、验证证据与执行记录

- 环境与命令：同 P5.1（`list --backend target` 309 例，无 esim/profile/notification/P52 命中）。
- 本卡可编译目标回归测试：**NOT_RUN / BLOCKED**（Target `card/esim/profile/` 未实现）。
- 产品门禁「真 eUICC、标签/偏好协议」：NOT_RUN。
- Legacy 精确复跑、Both/Oracle、ASan/TSan、原生构建：NOT_RUN（无实现可跑；本卡无代码/GN 改动）。

## 六、共享与边界

- 本卡 `permitted_scope`：`services/multisim/card/esim/profile/`（生产，T3）+ `services/multisim/test/cases/target/migration/p5_2_t01_test.cpp`（测试，T3）。本轮**不写任何生产/测试 C++**，仅在 `test/docs/evidence/` 新增本证据 README。
- `shared_interface`：P1.3 资料键及 P3.2/P3.3 角色/偏好契约（本卡 Profile 偏好与账户绑定须经 T/A 接纳，Port 不直接推导账户绑定）；产品联验在 P7。
- `shared_file_ownership`：`SimSessionRegistry` 归 P2.1-T02（eSIM 冻结会话接口）；`SimCardCommandKind / 卡请求票` 归 P2.3-T02（`CreateTelRilRequest` 请求票同源）；共同 Scenario 归 P7.3；根 GN/sources.gni 归 P6.2-T01。
- 本卡 T3 落地时需新增 `p5_2_t01_test.cpp` 并由 P6.2-T01/P7.3 统一注册（本轮不注册）。

## 七、剩余缺口（整卡）

- T3 实现：通道契约冻结（P5.1 已闭合）+ D1-D12 裁决；`card/esim/profile/` 生产代码与 `p5_2_t01_test.cpp` 留待 T3。
- T4 独立审查：待 T3。
- 产品门禁（真 eUICC、标签/偏好协议）、真机、原生编译、ASan/TSan：NOT_RUN。
- 组件（Host 只读取证）结论：**T1/T2 取证刻画完成**；整卡未闭合（T3/T4 未执行）。
