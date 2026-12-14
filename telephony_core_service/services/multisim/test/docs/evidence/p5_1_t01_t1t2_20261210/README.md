# P5.1-T01 开通道与同 AID 复用 — T1/T2 只读取证与行为刻画（2026-12-10）

- 任务：P5.1-T01（开通道与同 AID 复用，Owner：Card，SIM-048/SIM-052，WU-08）
- 阶段：T1 定向只读取证 + T2 行为刻画与回归 Oracle（**T3 实现与 T4 审查本轮不执行**）
- 实际输入 SHA（HEAD）：`e171313a945cc386a5dba141de51bbd620348d47`（分支 `main`；基线字段 `7e4b665bea670307cc7f2d709302cc86cc9a7519`）
- 后端/环境：Target Host 309 例可枚举（`sim_test_target_host`），无 esim/channel/notification/apdu 用例；Linux WSL2 x86_64、glibc
- 硬前置：P2.1-T02（`T1_T2_READY`，T4=CARD_COMPONENT_PASS）、P2.2-T02（`T1_T2_READY`，T3=VERIFIED）均已闭合 → 本卡 T1/T2 允许；T3 实现仍受「通道契约先冻结（shared_interface 与 P4.6 同源）+ 产品门禁」约束。

## 零、任务范围校正（SOURCE_CONFIRMED，只读）

9 个 legacy_source 锚点分布：

| 锚点 | 归属 |
| --- | --- |
| `EsimFile::ObtainChannelSuccessExclusive`（esim_file.cpp:77） | 独占开通道（ISDR AID） |
| `EsimFile::ObtainChannelSuccessAllowSameAidReuse`（esim_file.cpp:107） | 同 AID 复用开通道 |
| `EsimFile::ProcessEsimOpenChannelDone`（esim_file.cpp:391） | 开通道回包（完成标志/迟到清理） |
| `EsimFile::SyncCloseChannel`（esim_file.cpp:134） | 同步关通道（至多 2 次重试） |
| `EsimFile::SendApduData`（esim_file.cpp:1608） | APDU 数据发送（含 closeChannelFlag） |
| `TelRilBase::CreateTelRilRequest`（tel_ril_base.cpp:47） | RIL 请求票（serial 关联） |
| `EsimManager::OnInit`（esim_manager.cpp:35） | 真实（`CORE_SERVICE_SUPPORT_ESIM`）装配 |
| `EsimManager::OnInit`（esim_manager.cpp:450） | `#else` 无 eSIM stub |
| `EsimFile::ProcessListNotifications`（esim_file.cpp:2276） | 卡通知列表 APDU 下发 |

Target 目录 `services/multisim/card/esim/channel/` **不存在**（`card/esim/` 仅有 `legacy_profile_result.h`、`local_card_requests.{h,cpp}`、`profile_requests.h`，均非通道管理）。因此本轮**无 Target 通道对象图可测**，T2 只能产出「供 T3 固化 Golden 的回归 Oracle 表」，不创建可编译目标回归测试（见 §六）。

## 一、关键常量与结果码（只读）

- AID：`ISDR_AID = "A0000005591010FFFFFFFF8900000100"`（esim_file.h:62）。
- 等待：`WAIT_TIME_OPEN_CHANNEL_FOR_ESIM=8s`、`WAIT_TIME_SHORT_SECOND_FOR_ESIM=5s`、`WAIT_TIME_CLOSE_CHANNEL_FOR_ESIM=4s`、`WAIT_TIME_LONG_SECOND_FOR_ESIM=20s`；`NUMBER_TWO=2`；`PARAMETER_TWO=-1`（esim_file.h:47-57）。
- 结果码（interfaces/innerkits/include/esim_state_type.h:81-89）：`RESULT_EUICC_CARD_OK=0`、`CHANNEL_IN_USE=10001`、`CHANNEL_OPEN_FAILED=10002`、`CHANNEL_OTHER_AID=10003`、`CHANNEL_CLOSE_FAILED=10004`、`CHANNEL_AID_EMPTY=10005`、`DATA_PROCESS_ERROR=10006`、`WAIT_TIMEOUT=10007`。
- 通道状态：`currentChannelId_` 为 `std::atomic<int32_t>`（esim_file.h:244，头默认 `-1`，构造函数 esim_file.cpp:54 置 `0`）；`IsLogicChannelOpen(msgType)` 仅判 `currentChannelId_ > 0`（esim_file.cpp:361），**msgType 不参与判断**。

## 二、锚点函数逐项取证

### 2.1 `ObtainChannelSuccessExclusive(SimMessage)`（esim_file.cpp:77）

| # | 行为 | 证据 |
| --- | --- | --- |
| 1 | `aid = ToUtf16(ISDR_AID)`；`occupyChannelMutex_` 全程持锁 | :79-80 |
| 2 | `IsLogicChannelOpen(msgType)`（currentChannelId_>0）→ `CHANNEL_IN_USE`（独占，拒绝重入） | :82-85 |
| 3 | `openChannelReady_=false`；`ProcessEsimOpenChannel(aid,msgType)` | :86-87 |
| 4 | `openChannelMutex_`；`openChannelCv_.wait_for(8s, [openChannelReady_])`；超时仅日志 `wait cv failed` 继续 | :88-92 |
| 5 | 等待后独立复核 `IsLogicChannelOpen(msgType)`：true→`aidStr_=aid`+`OK`；false→`CHANNEL_OPEN_FAILED` | :94-101 |

### 2.2 `ObtainChannelSuccessAllowSameAidReuse(aid)`（esim_file.cpp:107）

| # | 行为 | 证据 |
| --- | --- | --- |
| 1 | `occupyChannelMutex_` 全程持锁 | :109 |
| 2 | `!IsValidAidForAllowSameAidReuseChannel(aid)`（`aidStr_` 非空且 != aid）→ `CHANNEL_OTHER_AID` | :110-113 |
| 3 | `!IsLogicChannelOpen(MSG_ESIM_OPEN_CHANNEL_DONE)` → `openChannelReady_=false`、`ProcessEsimOpenChannel(aid,...)`、`openChannelCv_.wait_for(5s)` | :115-123 |
| 4 | 等待后复核 `IsLogicChannelOpen`：true→`aidStr_=aid`+`OK`；false→`CHANNEL_OPEN_FAILED` | :125-131 |

- `IsValidAidForAllowSameAidReuseChannel`（esim_file.cpp:3697）：`aidStr_ != aid && !aidStr_.empty()` → false；否则 true。即「无已持 AID」或「同 AID」才允许复用。
- `IsSameAid`（esim_file.cpp:3687）：`occupyChannelMutex_` 下 `aidStr_ == aid`。

### 2.3 `ProcessEsimOpenChannelDone(event)`（esim_file.cpp:391）

| # | 行为 | 证据 |
| --- | --- | --- |
| 1 | event null → `false`（**不唤醒**） | :393-396 |
| 2 | `resultPtr`（OpenLogicalChannelResponse）null → `false`（**不置 openChannelReady_、不 notify → 等待方等满 8s/5s**） | :397-401 |
| 3 | `resultPtr->channelId <= 0` → `openChannelReady_=true`+`notify_all`（失败回包唤醒）+ `false` | :402-408 |
| 4 | 成功：`openChannelMutex_` 下 `currentChannelId_=resultPtr->channelId` | :410-415 |
| 5 | `occupyChannelMutex_.try_lock()` 成功（调用方已退出等待）→ `ProcessEsimCloseSpareChannel()`（**迟到成功走原清理**）+ unlock + `openChannelReady_=true`+notify + `false` | :417-425 |
| 6 | try_lock 失败（调用方仍在等待）→ `openChannelReady_=true`+notify + `true` | :426-429 |

- `ProcessEsimOpenChannel`（esim_file.cpp:370）：`response=BuildCallerInfo(MSG_ESIM_OPEN_CHANNEL_DONE)`；response/telRilManager_ 空→返回；`SUPPORT_ESIM_MEP`（`const.ril.sim.esim_support_mep`）为 false→`SimOpenLogicalChannel(slotId, appId, -1, response)`，true→`SimOpenLogicalChannelWithPort(slotId, appId, -1, 0, response)`。
- `ProcessEsimCloseSpareChannel`（:453）：`SimCloseLogicalChannel(slotId, currentChannelId_, response)`；其 Done（:464）在 `closeChannelMutex_` 下 `aidStr_=u""`、`currentChannelId_=0`。

### 2.4 `SyncCloseChannel(SimMessage)`（esim_file.cpp:134）

| # | 行为 | 证据 |
| --- | --- | --- |
| 1 | `tryCnt=0`；`occupyChannelMutex_` 全程持锁 | :136-137 |
| 2 | `while IsLogicChannelOpen(msgType)`：`ProcessEsimCloseChannel`；`closeChannelMutex_`；`closeChannelCv_.wait_for(4s, [!IsLogicChannelOpen])`；成功→break；`tryCnt++`；`tryCnt>=2`→日志+break；否则日志重试 | :138-151 |
| 3 | 循环后 `currentChannelId_=0`、`aidStr_=u""` | :152-153 |

- `ProcessEsimCloseChannel`（:432）：`response=BuildCallerInfo(MSG_ESIM_CLOSE_CHANNEL_DONE)`；telRilManager_ 空→返回；`SimCloseLogicalChannel(slotId, currentChannelId_, response)`。
- `ProcessEsimCloseChannelDone`（:443）：`closeChannelMutex_` 下 `currentChannelId_=0`、`aidStr_=u""`、notify（**无条件，含迟到 close 回包**）。

### 2.5 `SendApduData(aid, apduData)`（esim_file.cpp:1608）

| # | 行为 | 证据 |
| --- | --- | --- |
| 1 | `currentChannelIdOccupiedMutex_` 全程持锁；`transApduDataResponse_` 复位 | :1610-1611 |
| 2 | `aid` 空 → `CHANNEL_AID_EMPTY` | :1612-1616 |
| 3 | `apduData.closeChannelFlag_`：`IsSameAid(aid)`→`SyncCloseChannel(MSG_ESIM_SEND_APUD_DATA)`+返回默认空响应；否则→`CHANNEL_CLOSE_FAILED` | :1617-1627 |
| 4 | `esimProfile_.apduData=apduData`；`ObtainChannelSuccessAllowSameAidReuse(aid)`；失败→结果码返回 | :1629-1636 |
| 5 | `sendApduDataMutex_`；`isSendApduDataReady_=false`；`ProcessSendApduData` 失败→`SyncCloseChannel`+`DATA_PROCESS_ERROR` | :1637-1645 |
| 6 | `sendApduDataCv_.wait_for(20s, [isSendApduDataReady_])`；超时→`SyncCloseChannel`+`WAIT_TIMEOUT` | :1646-1652 |
| 7 | 返回 `transApduDataResponse_` | :1653 |

- `ProcessSendApduData`（:1698）：`!IsLogicChannelOpen`→false；`RequestApduBuild(currentChannelId_)` 编 APDU；`unusedDefaultReqHeadFlag_` 时用 `esimProfile_.apduData` 的 type/instruction/p1/p2/p3；telRilManager_ 空→false；`SimTransmitApduLogicalChannel` 返回 `TELEPHONY_ERR_FAIL`→false。

### 2.6 `TelRilBase::CreateTelRilRequest(result)`（tel_ril_base.cpp:47）

| # | 行为 | 证据 |
| --- | --- | --- |
| 1 | `make_shared<TelRilRequest>(GetNextSerialId(), result)` | :49 |
| 2 | `requestLock_` 下 `requestMap_.insert({serial, request})`（全局静态，跨槽/实例共享） | :50-51 |
| 3 | `handler_` 非空→`ApplyRunningLock(NORMAL_RUNNING_LOCK, serial)`；否则日志 | :53-57 |
| 4 | 返回 request | :58 |

- `GetNextSerialId`（:61）：`nextSerialId_` 为 `std::atomic_int`；`if (nextSerialId_ >= INT32_MAX) nextSerialId_ = 1; return nextSerialId_++;`（check-then-increment，wrap 边界非原子复合）。
- 配套 `FindTelRilRequest`（:74）：未知 serial→日志+null；已知→`ReduceRunningLock`+`requestMap_.erase(serial)`+返回。

### 2.7 `EsimManager::OnInit(int32_t slotCount)` 真实分支（esim_manager.cpp:35）

| # | 行为 | 证据 |
| --- | --- | --- |
| 1 | `slotCount < 0 || slotCount > ESIM_MAX_SLOT_COUNT` → `false` | :38-41 |
| 2 | `observerHandler_ = make_unique<ObserverHandler>()`；`slotCount_=slotCount`；`esimFiles_`/`esimFilesLowPriority_` resize | :42-45 |
| 3 | 逐 slotId：`EsimServiceClient::IsSupported(slotId)==SUCCESS && slotId != SIM_SLOT_2`（slot2 保留天际通）→ 建普通 `EsimFile` 与低优先级 `EsimFile` 各一 | :46-54 |
| 4 | `true` | :55 |

### 2.8 `EsimManager::OnInit(int32_t slotCount)` stub 分支（esim_manager.cpp:450，`#else` 无 `CORE_SERVICE_SUPPORT_ESIM`）

- 直接 `return false`；同文件其余公开方法均返回 `TELEPHONY_ERR_CORE_SERVICE_NOT_SUPPORTED_ESIM`（:461-519）。
- 两个 `OnInit` 锚点是**编译期互斥**（`#ifdef CORE_SERVICE_SUPPORT_ESIM` / `#else`），非运行时重载。

### 2.9 `ProcessListNotifications(slotId, events, responseEvent)`（esim_file.cpp:2276）

| # | 行为 | 证据 |
| --- | --- | --- |
| 1 | `!IsLogicChannelOpen(MSG_ESIM_LIST_NOTIFICATION)` → `false` | :2279-2281 |
| 2 | `Asn1Builder(TAG_ESIM_LIST_NOTIFICATION)`；`Asn1AddChildAsBits(TAG_ESIM_CTX_1, events)`；`CommBuildOneApduReqInfo` | :2282-2286 |
| 3 | telRilManager_ 空 → `false` | :2287-2289 |
| 4 | `SimTransmitApduLogicalChannel`；返回 `TELEPHONY_ERR_FAIL`→`false`，否则 `true` | :2290-2294 |

- 通知序号/错误（behavior_contracts）：公开 `ListNotifications`（:1810）经 `ObtainChannelSuccessExclusive`→`ProcessListNotifications`→`ProcessListNotificationsDone`（:2377）→`ProcessListNotificationsAsn1Response`（:2348）→`CreateNotification`（:2297）。`seq_` 取 `TAG_ESIM_SEQ` 的 `Asn1AsInteger()`（:2325），`event_` 取 `Asn1AsBits()`（:2341），`targetAddr_` 取 `Asn1AsBytes`+`BytesToString`（:2334）；`CreateNotification` 缺 metadataNode/nodeSeq/nodeTargetAddr/nodeEvent 时**静默返回**（留下部分 EuiccNotification）；`ProcessListNotificationsAsn1Response` 缺 `CTX_1`/`compTag`/`metaDataRes!=0`→`false`（调用方得到空列表）。

## 三、acceptance_assertions / behavior_contracts 对照（只读）

acceptance_assertions：`失败也结清等待；迟到成功走原清理，通道合法性另验`

| 断言 | Legacy 落点 | 结论 |
| --- | --- | --- |
| 失败也结清等待 | `ProcessEsimOpenChannelDone` `channelId<=0` → 置 `openChannelReady_=true`+notify（:402-408） | **部分满足**：channelId<=0 唤醒，但 resultPtr-null / event-null 不唤醒（:397-401，等待方等满超时） |
| 迟到成功走原清理 | `occupyChannelMutex_.try_lock()` 成功 → `ProcessEsimCloseSpareChannel`（:417-425） | 满足（以「调用方已退出等待」为迟到判据） |
| 通道合法性另验 | 等待后独立 `IsLogicChannelOpen` 复核，非仅看 `openChannelReady_`（:94/:125） | 满足 |

behavior_contracts：

| 契约 | Legacy 落点 | 结论 |
| --- | --- | --- |
| 开通道等待以完成标志结清；失败回包亦可唤醒 | `openChannelReady_`/`openChannelCv_`（:88-92、:119-122、:404-406） | 部分（resultPtr-null 不唤醒，见 D1） |
| 通道 ID 是否可用独立判断 | `IsLogicChannelOpen`（`currentChannelId_>0`，:361） | 满足 |
| 超时后到达的成功走原路径清理，不能据等待结束释放真实资源或直接重试 | `try_lock`→`ProcessEsimCloseSpareChannel`（:417-425）；`SyncCloseChannel` 至多 2 次重试（:138-151） | 满足 |
| 需覆盖同 AID 与普通/低优先级共享 | 同一 AID：`IsValidAidForAllowSameAidReuseChannel`/`IsSameAid`（:3687/:3697）；普通/低优先级：`EsimManager::OnInit` 每槽建普通+低优先级两个独立 `EsimFile`（:44-54），共享同一物理 RIL | 组件级满足；物理资源共享待产品门禁 |
| 保留卡通知序号和错误；不混作内部领域事件或普通 CES | `seq_`=`Asn1AsInteger()`、`event_`=`Asn1AsBits()`（:2325/:2341）；`EsimManager::ProcessEvent` 区分 `NotifyObserver(what, param/slotId)`（esim_manager.cpp:430-434） | 满足（序号/事件为卡原始值，未折合为 CES） |

## 四、T2 回归 Oracle（供 T3 固化 Golden，本轮不落可编译目标测试）

### 4.1 开通道/复用/关闭

| 场景 | 前置 | 期望 |
| --- | --- | --- |
| 独占开通道成功 | currentChannelId_=0；回包 channelId>0 且等待中 | `OK`，`aidStr_=ISDR_AID`，currentChannelId_=回包值 |
| 独占开通道重入 | currentChannelId_>0 | `CHANNEL_IN_USE` |
| 独占开通道失败(channelId<=0) | 回包 channelId<=0 | 唤醒等待后 `CHANNEL_OPEN_FAILED` |
| 独占开通道失败(resultPtr null) | 回包 resultPtr null | 等待满 8s → `CHANNEL_OPEN_FAILED` |
| 同 AID 复用（已持同 AID，通道开） | aidStr_==aid、currentChannelId_>0 | `OK`（不开新通道） |
| 同 AID 复用（空 AID，通道开） | aidStr_ 空、currentChannelId_>0 | `OK`（复用已开通道） |
| 异 AID 复用 | aidStr_ 非空且 != aid | `CHANNEL_OTHER_AID` |
| 同步关通道（成功） | currentChannelId_>0；close 回包 | currentChannelId_=0、aidStr_ 空 |
| 同步关通道（两次超时） | close 两次 4s 超时 | 至多 2 次重试后 currentChannelId_=0、aidStr_ 空 |
| 迟到开通道成功 | 等待超时调用方已退出后回包成功 | `ProcessEsimOpenChannelDone` 关闭 spare channel 并返回 false |

### 4.2 APDU 与请求票

| 场景 | 前置 | 期望 |
| --- | --- | --- |
| SendApduData 空 AID | aid 空 | `CHANNEL_AID_EMPTY` |
| SendApduData close 标志+同 AID | closeChannelFlag_、IsSameAid | 关通道 + 默认空响应 |
| SendApduData close 标志+异 AID | closeChannelFlag_、!IsSameAid | `CHANNEL_CLOSE_FAILED` |
| SendApduData 编码失败 | ProcessSendApduData false | 关通道 + `DATA_PROCESS_ERROR` |
| SendApduData 超时 | 20s 无回包 | 关通道 + `WAIT_TIMEOUT` |
| CreateTelRilRequest | 任意 | requestMap_ 新增 serial→request，NORMAL_RUNNING_LOCK 应用 |
| FindTelRilRequest 未知 serial | 无对应 | null（不崩溃） |
| FindTelRilRequest 已知 serial | 有对应 | ReduceRunningLock + erase + 返回 request |

### 4.3 装配与通知

| 场景 | 前置 | 期望 |
| --- | --- | --- |
| OnInit slotCount 越界 | slotCount<0 或 >MAX | `false` |
| OnInit 正常 | IsSupported && slotId!=SIM_SLOT_2 | 每槽普通+低优先级 EsimFile；`true` |
| OnInit（无 eSIM 编译） | 无 CORE_SERVICE_SUPPORT_ESIM | `false`（全公开方法 NOT_SUPPORTED） |
| ProcessListNotifications 通道未开 | currentChannelId_=0 | `false` |
| ProcessListNotifications 发送失败 | SimTransmit 返回 FAIL | `false` |

### 4.4 副作用断言（T3 目标测试必须覆盖）

- 开/关/APDU/通知均**不写账户库、不发 CES、不写角色**；仅经 `telRilManager_` 发 RIL 逻辑通道命令，写 `currentChannelId_`/`aidStr_`/`openChannelReady_` 等通道本地状态。
- 迟到成功**只关 spare channel**，不把迟到 channelId 交付给已超时的调用方；迟到 close 回包**无条件清零** currentChannelId_（副作用见 D3/D4）。
- 同 AID 复用**不复制通道**；普通/低优先级是**两个独立 EsimFile 实例**共享同一物理 RIL 通道资源（产品门禁 eUICC/ARA-M 真实资源关系）。
- 卡通知 `seq_`/`event_`/`targetAddr_` 保留卡原始值，不折合为内部领域事件或 CES。

## 五、本卡新增 DECISION_REQUIRED 待裁决清单（T3 前置确认输入）

> 说明：Target `card/esim/channel/` 尚未实现，故「两边来源」一律为【Legacy 现状（SOURCE_CONFIRMED，SHA e171313a）】vs【Target 待裁决（尚无实现）】；复现条件为可触发该分支的运行态。

| ID | 类别 | Legacy 现状（来源+行号） | 语义分歧/边界歧义 | 复现条件 | 待裁决 |
| --- | --- | --- | --- | --- | --- |
| D1 | 失败唤醒 | `ProcessEsimOpenChannelDone` resultPtr-null/event-null 路径 `return false` 且**不置 openChannelReady_、不 notify**（esim_file.cpp:397-401），而 channelId<=0 路径置位+notify（:402-408） | 两种开通道失败，一种提前唤醒、一种等满 8s/5s 超时；与契约「失败回包亦可唤醒」只覆盖后者 | 开通道回包 resultPtr 为空 | Target 是否对 resultPtr-null 也立即结清等待？ |
| D2 | 迟到清理判据 | 迟到成功用 `occupyChannelMutex_.try_lock()` 成功作为「调用方已退出等待」的代理（:417），但 `IsSameAid`（:3689）也短暂持该锁 | try_lock 是启发式判据，可能被其它短暂持锁者误判为「迟到」 | 回包恰在 IsSameAid 短暂持锁窗口到达 | 迟到判据是否应改为显式代次/等待者计数？ |
| D3 | 单一通道无代次 | 单一 `currentChannelId_`（atomic），`IsLogicChannelOpen(msgType)` 忽略 msgType（:361）；迟到 close 回包 `ProcessEsimCloseChannelDone` 无条件清零（:446） | 旧通道迟到 close 可清零新开通道 id | 换 AID/重开后迟到 close 回包到达 | 是否按代次/请求 token 隔离迟到 close？ |
| D4 | 关闭重试与迟到唤醒 | `SyncCloseChannel` 至多 2 次重试（:138-151）；close 回包 `closeChannelCv_.notify_all` 无条件（:449） | 迟到 close 回包满足等待谓词 `!IsLogicChannelOpen`，即使对应新通道 | 重开新通道后旧 close 回包到达 | 关闭等待谓词是否绑定原通道 id？ |
| D5 | 通道互斥锁拓扑 | `SendApduData`/`RetrieveNotificationList` 持 `currentChannelIdOccupiedMutex_`，但 `ListNotifications`（:1810）不持；`ObtainChannelSuccess*`/`SyncCloseChannel`/`IsSameAid` 持 `occupyChannelMutex_` | 两把「通道占用」互斥锁使用不一致，ListNotifications 可与 SendApduData 交错 | ListNotifications 与 SendApduData 并发 | Target 的统一通道互斥拓扑 |
| D6 | 复用判据窗口 | `IsValidAidForAllowSameAidReuseChannel`（:3697）判 `aidStr_`；`aidStr_` 仅在开通道成功后置（:96/:127） | channelId 已置但 aidStr_ 未置的窗口内，异 AID 调用方可能被准入 | 开通道成功回包与 aidStr_ 赋值之间并发 | 复用判据是否应以 channelId+aid 原子快照为准 |
| D7 | 关闭哨兵值 | `currentChannelId_` 头默认 `-1`（esim_file.h:244），构造函数置 `0`（esim_file.cpp:54），`IsLogicChannelOpen` 只判 `>0` | 「已关闭」哨兵是 0 还是 -1 不一致（-1 从未被运行时使用） | 初值观察 | Target 的「关闭」哨兵值契约 |
| D8 | 特性门编译分支 | 两个 `OnInit`（esim_manager.cpp:35/450）为 `#ifdef CORE_SERVICE_SUPPORT_ESIM` 编译期互斥；真实分支还有 `IsSupported`+`slotId!=SIM_SLOT_2` 运行时门（:48-49） | 编译期 vs 运行时特性门的等价关系 | 无 eSIM 编译 / slot2 | Target 的特性门与 SIM_SLOT_2 保留语义 |
| D9 | 通知序号/错误边界 | `CreateNotification` 缺 metadata/seq/targetAddr/event 子节点**静默返回**（留下部分 EuiccNotification，:2316-2345）；`ProcessListNotificationsAsn1Response` 缺 compTag/`metaDataRes!=0`→false（:2354-2364） | 部分通知被静默接受，错误与空列表合并 | 卡通知 TLV 缺子节点 | 错误与空列表是否需区分？ |
| D10 | 请求票 serial 边界 | `GetNextSerialId`（tel_ril_base.cpp:61）`if(>=INT32_MAX)=1; return nextSerialId_++` 为 check-then-increment，wrap 边界非原子复合；`requestMap_.insert`（:51）不查重 | 并发 wrap 时 serial 可能重复 | 并发 CreateTelRilRequest 跨 INT32_MAX wrap | serial 唯一性保证 |
| D11 | 请求票归属 | `requestMap_`/`nextSerialId_` 为**全局静态**（跨槽/实例共享，tel_ril_base.cpp:22-23），请求按 serial 关联、find 即 erase（:93） | 全局请求票 vs 每 Owner 请求票的迁移归属（shared_file_ownership：SimCardCommandKind/卡请求票归 P2.3-T02） | 多槽并发 RIL 请求 | 请求票迁移为共享机制还是各 Owner 自持？ |

## 六、验证证据与执行记录

### 6.1 环境与命令

```sh
TEST=telephony_core_service/services/multisim/test
python3 -B "$TEST/scripts/test.py" list --backend target   # 309 例，无 esim/channel/notification/apdu/P51 命中
```

### 6.2 结果

| 项 | 结果 | 证据 |
| --- | --- | --- |
| Target 后端枚举 | PASS，309 例，无 `MigrationP51*`/esim/channel/notification/apdu 用例 | `.host-out/results/sim-e5evwt4l/result.json`（同树复用） |
| 本卡可编译目标回归测试 | **NOT_RUN / BLOCKED**：Target `card/esim/channel/` 未实现（T3 未做），无可测对象图 | — |

### 6.3 未执行项

- 产品门禁「eUICC/ARA-M 真实资源关系」：NOT_RUN（无产品树/真机）。
- Legacy 精确复跑 `EsimFile` 通道用例：NOT_RUN（本卡不新建 Legacy 生产 Test Seam；既有 OpenHarmony unittest 树属 OHOS 单测，不在 multisim `test.py` 框架内）。
- Both/Oracle、ASan/TSan、原生构建、架构守卫：NOT_RUN（无实现可跑；架构守卫上轮已记预存在 `device/radio/routing_freezer.h` 失败，本卡无代码/GN 改动不重跑）。

## 七、共享与边界

- 本卡 `permitted_scope`：`services/multisim/card/esim/channel/`（生产，T3）+ `services/multisim/test/cases/target/migration/p5_1_t01_test.cpp`（测试，T3）。本轮**不写任何生产/测试 C++**，仅在 `test/docs/evidence/` 新增本证据 README。
- `shared_file_ownership` 相关：`SimResourceBarrier / SimResourceRadioRuntime` 归 P2.2-T02（P5.1 消费设备资格，由 Device 统一接线）；`SimCardCommandKind / 卡请求票` 归 P2.3-T02（本卡 `CreateTelRilRequest` 的请求票机制与其同源，迁移需协调）；共同 Scenario/backend_capabilities/Oracle 归 P7.3；根 GN/sources.gni 归 P6.2-T01。
- `shared_interface`：与 P4.6 先冻结同一通道契约（本卡为通道层，P4.6 消费同一通道）；`SimSessionRegistry` 归 P2.1-T02（eSIM 冻结会话接口）。
- 本卡 T3 落地时需新增 `p5_1_t01_test.cpp` 并由 P6.2-T01/P7.3 统一注册（本轮不注册）。

## 八、剩余缺口（整卡）

- T3 实现：通道契约先冻结（P4.6/P5.1 同源）+ 待 §五 DECISION_REQUIRED 全部裁决；`card/esim/channel/` 生产代码与 `p5_1_t01_test.cpp` 留待 T3。
- T4 独立审查：待 T3。
- 产品门禁（eUICC/ARA-M 真实资源关系）、真机、原生编译、ASan/TSan：NOT_RUN。
- 组件（Host 只读取证）结论：**T1/T2 取证刻画完成**；整卡未闭合（T3/T4 未执行）。
