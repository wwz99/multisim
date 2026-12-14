# P5.1-T02 APDU 与关闭 — T1/T2 只读取证与行为刻画（2026-12-10）

- 任务：P5.1-T02（APDU 与关闭，Owner：Card，SIM-048/SIM-052，WU-08）
- 阶段：T1 定向只读取证 + T2 行为刻画与回归 Oracle（**T3 实现与 T4 审查本轮不执行**）
- 实际输入 SHA（HEAD）：`e171313a945cc386a5dba141de51bbd620348d47`（分支 `main`；基线字段 `7e4b665bea670307cc7f2d709302cc86cc9a7519`）
- 硬前置：P2.1-T02（`T1_T2_READY`）、P2.2-T02（`T1_T2_READY`）、P5.1-T01（`T1_T2_READY`，本轮已闭合）→ 本卡 T1/T2 允许；T3 仍受「通道契约冻结（与 P4.6 同源）+ 产品门禁」约束。

## 零、任务范围校正（SOURCE_CONFIRMED，只读）

本卡 9 个 legacy_source 锚点与 **P5.1-T01 完全一致**（共享调用链），逐函数取证刻画**复用 P5.1-T01**（见 [P5.1-T01 证据](../p5_1_t01_t1t2_20261210/README.md)）。本卡聚焦 T02 差异化焦点（acceptance_assertions）：

| T02 焦点 | 本卡补读入口 |
| --- | --- |
| 分片（发送/接收） | `RequestApduBuild::BuildStoreData`（utils/codec/src/request_apdu_build.cpp:54）、`EsimFile::SplitSendLongData`（esim_file.cpp:1887）、`CommBuildOneApduReqInfo`（:266）、`MergeRecvLongDataComplete`（:1951）、`ProcessIfNeedMoreResponse`（:1922）、`CombineResponseDataFinish`（:1911）、`CommMergeRecvData`（:3555） |
| 失败 Close / 晚 Close / 重复 Stop | `SyncCloseChannel`（:134）、`ProcessEsimCloseChannelDone`（:443）、`ProcessEsimCloseSpareChannelDone`（:464） |
| 真实资源共享 | `EsimManager::OnInit`（esim_manager.cpp:35，每槽普通+低优先级双实例共享物理 RIL） |

Target 目录 `services/multisim/card/esim/channel/` 不存在（同 P5.1-T01），本轮无 Target 对象图可测，T2 只产 Oracle（供 T3 固化 Golden）。

## 一、9 锚点逐函数取证（复用 P5.1-T01）

| 锚点 | 结论（复用） |
| --- | --- |
| `ObtainChannelSuccessExclusive`（:77） | occupyChannelMutex_ 持锁；currentChannelId_>0→CHANNEL_IN_USE；openChannelReady_ 完成标志等 8s；等待后独立复核 IsLogicChannelOpen→OK/OPEN_FAILED |
| `ObtainChannelSuccessAllowSameAidReuse`（:107） | aidStr_ 非空且异 AID→CHANNEL_OTHER_AID；空/同 AID 复用；等 5s |
| `ProcessEsimOpenChannelDone`（:391） | channelId<=0→唤醒+false；resultPtr-null→不唤醒；成功置 currentChannelId_ 后 try_lock→迟到 close spare channel |
| `SyncCloseChannel`（:134） | 至多 2 次重试；close 4s 超时；结束 currentChannelId_=0/aidStr_ 空 |
| `SendApduData`（:1608） | 空 AID→AID_EMPTY；closeChannelFlag 同/异 AID→关通道/CLOSE_FAILED；编码失败/20s 超时→关通道+错误码 |
| `TelRilBase::CreateTelRilRequest`（tel_ril_base.cpp:47） | 全局静态 requestMap_+nextSerialId_；serial 关联+ApplyRunningLock |
| `EsimManager::OnInit`（esim_manager.cpp:35/450） | 真实：每槽普通+低优先级 EsimFile、跳 SIM_SLOT_2；stub：#else 返回 false（编译期互斥） |
| `ProcessListNotifications`（:2276） | 通道未开→false；SimTransmit FAIL→false；seq_/event_/targetAddr_ 保留卡原始值 |

## 二、T02 焦点取证（本卡新增，SOURCE_CONFIRMED）

### 2.1 发送分片（STORE DATA）

- `RequestApduBuild::BuildStoreData(cmdHex)`（request_apdu_build.cpp:54）：`cmdLen = MAX_UINT8 * BYTE_TO_HEX_LEN = 255*2 = 510` 十六进制字符（=255 字节）；`totalSubCmds = totalLen==0 ? 1 : (totalLen + 255 - 1)/255`；逐 255 字节切 `ApduData`，`cla=0x80`、`ins=0xE2`（STORE DATA）、非末块 `p1=0x11`（INTERM）、末块 `p1=0x91`（END）。
- `EsimFile::SplitSendLongData`（esim_file.cpp:1887）：遍历 `codec.GetCommands()`，逐条 `CopyApdCmdToReqInfo`→`SimTransmitApduLogicalChannel`，每片 `cv.wait_for(20s, [flag])`；**单片超时直接 `return`（不关通道、不回滚已发片段）**。
- `CommBuildOneApduReqInfo`（:266）：只取 `list.front()`（**仅第一条 STORE DATA**）——用于 ObtainEid/GetEuiccInfo 等小载荷路径。

### 2.2 接收分片（GET RESPONSE / GetMoreResponse）

- `CombineResponseDataFinish(fileData)`（:1911）：`sw1==0x61`→`RESPONS_DATA_NOT_FINISH`；`sw1==0x90 && sw2==0x00`→`RESPONS_DATA_FINISH`；其它→`RESPONS_DATA_ERROR`。
- `MergeRecvLongDataComplete`（:1951）：ERROR→**不追加** `recvCombineStr_` 并返回；否则 `recvCombineStr_ += fileData.resultData`；NOT_FINISH→`ProcessIfNeedMoreResponse`（:1922）后返回；FINISH→返回。
- `ProcessIfNeedMoreResponse`（:1922）：`sw1==0x61` 时构造 `cla=0`、`ins=0xC0`（GET RESPONSE）、`p1=0`、`p2=0`、`p3=sw2` 再发 `SimTransmitApduLogicalChannel`。
- `CommMergeRecvData`（:3555）：ERROR→`NotifyReady`+isHandleFinish=true+false；FINISH 且 resultData 空→`NotifyReady`+true；NOT_FINISH→isHandleFinish=true+true（续等下一片）；否则 isHandleFinish=false。

### 2.3 失败 Close / 晚 Close / 重复 Stop

- `SyncCloseChannel`（:134）：`while IsLogicChannelOpen` 内 `ProcessEsimCloseChannel`+`closeChannelCv_.wait_for(4s, [!IsLogicChannelOpen])`；成功→break；`tryCnt++`；`tryCnt>=2`→break。**循环后无条件 `currentChannelId_=0`、`aidStr_=u""`（:152-153）**——即使两次 close 都超时（真实通道未关闭）本地状态也清零。
- `ProcessEsimCloseChannelDone`（:443）：`closeChannelMutex_` 下无条件 `currentChannelId_=0`、`aidStr_=u""`、`closeChannelCv_.notify_all`（**迟到 close 回包也可清零/唤醒**）。
- `ProcessEsimCloseSpareChannelDone`（:464）：同样无条件清零（spare channel 迟到回包）。
- 重复 Stop：`SyncCloseChannel` 在 `currentChannelId_=0` 时 `while` 不执行，仅重复清 `currentChannelId_/aidStr_`（幂等）；无独立「Stop」状态，`0` 同时表示「从未开」与「已关」。

## 三、acceptance_assertions 对照（只读）

acceptance_assertions：`真实资源共享、分片、失败 Close、晚 Close、重复 Stop`

| 断言 | Legacy 落点 | 结论 |
| --- | --- | --- |
| 真实资源共享 | 每槽普通+低优先级两个独立 `EsimFile` 共享同一物理 RIL 通道（esim_manager.cpp:44-54） | 组件级满足；物理资源关系产品门禁 NOT_RUN |
| 分片 | 发送 `BuildStoreData` 255 字节 STORE DATA 切块 + `SplitSendLongData` 逐片发（:1887）；接收 `0x61`→GET RESPONSE `0xC0` 续读（:1911-1948） | 满足（发送/接收两向分片） |
| 失败 Close | `SyncCloseChannel` 2 次重试后**仍无条件本地清零**（:146-153） | 满足「本地清零」，但真实通道未确认关闭（见 D12） |
| 晚 Close | `ProcessEsimCloseChannelDone` 无条件清零+唤醒（:446-449） | 满足「结清原等待」，但可污染新通道（见 P5.1-T01 D3/D4） |
| 重复 Stop | `SyncCloseChannel` 已关时幂等（while 跳过，仅重清） | 满足幂等；无独立 Stop/隔离状态（见 D15） |

## 四、T2 回归 Oracle（供 T3 固化 Golden）

### 4.1 分片

| 场景 | 输入 | 期望 |
| --- | --- | --- |
| 发送分片（>255B） | ASN.1 hex > 510 字符 | `BuildStoreData` 切成 ceil(len/255) 片；非末片 p1=0x11、末片 p1=0x91、cla=0x80/ins=0xE2 |
| 发送分片逐片等回 | SplitSendLongData | 每片 20s 内等 flag，逐片发 |
| 单片超时 | 某片 20s 无回 | `return`（不回滚已发片、不关通道） |
| 小载荷单命令 | CommBuildOneApduReqInfo | 仅取 GetCommands().front()（单 STORE DATA） |
| 接收分片 0x61 | sw1=0x61 | 追加 resultData，发 GET RESPONSE（ins=0xC0, p3=sw2）续读 |
| 接收完成 0x9000 | sw1=0x90,sw2=0x00 | 追加后 FINISH |
| 接收错误 SW | sw1 非 0x61 且非 0x9000 | 不追加，ERROR（调用方得空/错误） |

### 4.2 关闭

| 场景 | 前置 | 期望 |
| --- | --- | --- |
| 失败 Close（2 次超时） | close 两次 4s 超时 | 至多 2 次重试；循环后 currentChannelId_=0/aidStr_ 空（真实通道未确认关闭） |
| 晚 Close 回包 | 新通道已开后旧 close 回包 | 无条件 currentChannelId_=0 + notify（污染新通道，见 D3/D4） |
| 重复 Stop（已关） | currentChannelId_=0 | while 跳过，仅重清 currentChannelId_/aidStr_（幂等） |

### 4.3 副作用断言（T3 目标测试必须覆盖）

- 分片发送**只发 STORE DATA 逻辑通道命令**，不写账户库/不发 CES/不写角色；单片超时**不承诺安全重试、不据本地状态释放真实设备**。
- 接收分片 `0x61` 续读经 `GET RESPONSE`，与 STORE DATA 是**同一逻辑通道**；错误 SW 不追加数据。
- 关闭/晚关闭只清零本地 `currentChannelId_`，与真实设备结束是**不同事件**（复用 P2.2-T02/P6.5-T01 的「本地结束 ≠ 设备结束」契约）。

## 五、本卡新增 DECISION_REQUIRED 待裁决清单（T3 前置确认输入）

> 说明：D1～D11 为与 P5.1-T01 共享调用链的通道生命周期裁决项，**随本卡一并结转**（详见 [P5.1-T01 §五](../p5_1_t01_t1t2_20261210/README.md)）；D12～D15 为本卡 T02 焦点新增项。

| ID | 类别 | Legacy 现状（来源+行号） | 语义分歧/边界歧义 | 复现条件 | 待裁决 |
| --- | --- | --- | --- | --- | --- |
| D1-D11 | 通道生命周期 | 同 P5.1-T01（resultPtr-null 不唤醒 / try_lock 迟到判据 / 单一 channelId 无代次 / 迟到 close 清零 / 双互斥锁 / 复用窗口 / 哨兵 0/-1 / 双特性门 / 通知子节点 / serial wrap / 全局请求票） | 同 P5.1-T01 | 同 P5.1-T01 | 同 P5.1-T01 |
| D12 | 单片超时部分效果 | `SplitSendLongData` 单片 20s 超时直接 `return`（:1904-1907），已发片段不回滚、不关通道 | 部分发送的责任归属不清；Target 是否需回滚/关闭/隔离 | 长 ASN.1 分片发送中途某片超时 | 单片超时的部分效果与清理责任 |
| D13 | 单命令发送丢片 | `CommBuildOneApduReqInfo` 只取 `list.front()`（:285），若 `BuildStoreData` 产出多片则丢弃其余 | 小载荷路径与大载荷路径发送策略不一致 | 小载荷 ASN.1 意外 >255B 分片 | 是否统一为逐片发送/长度上限校验 |
| D14 | 接收错误 SW 数据丢弃 | `MergeRecvLongDataComplete` ERROR 分支不追加 `recvCombineStr_`（:1955-1959），`CommMergeRecvData` 直接 NotifyReady+false | 错误 SW 与空结果/截断合并，调用方无法区分「错误」与「无数据」 | 卡回非 0x61/0x9000 状态字 | 错误 SW 是否需单独透传 |
| D15 | 失败 Close 本地/真实不一致 | `SyncCloseChannel` 循环后无条件本地清零（:152-153），两次 close 超时亦清 | 本地已关 vs 真实通道未关；无「未知结束→隔离」语义（对比 P2.2 resource barrier） | 两次 close 超时后 | 失败 Close 是否进入隔离/核对而非本地清零 |

## 六、验证证据与执行记录

- 环境与命令：同 P5.1-T01（`list --backend target` 309 例，无 esim/channel/notification/apdu/P51 命中）。
- 本卡可编译目标回归测试：**NOT_RUN / BLOCKED**（Target `card/esim/channel/` 未实现）。
- 产品门禁「eUICC/ARA-M 真实资源关系」：NOT_RUN。
- Legacy 精确复跑、Both/Oracle、ASan/TSan、原生构建：NOT_RUN（无实现可跑；本卡无代码/GN 改动）。

## 七、共享与边界

- 本卡 `permitted_scope`：`services/multisim/card/esim/channel/`（生产，T3）+ `services/multisim/test/cases/target/migration/p5_1_t02_test.cpp`（测试，T3）。本轮**不写任何生产/测试 C++**，仅在 `test/docs/evidence/` 新增本证据 README。
- `shared_file_ownership`：`SimResourceBarrier / SimResourceRadioRuntime` 归 P2.2-T02（本卡「设备结束」契约消费）；`SimCardCommandKind / 卡请求票` 归 P2.3-T02（`CreateTelRilRequest` 请求票同源）；共同 Scenario 归 P7.3；根 GN/sources.gni 归 P6.2-T01。
- `shared_interface`：与 P4.6 先冻结同一通道契约（本卡与 P5.1-T01 同为通道层）。
- 本卡 T3 落地时需新增 `p5_1_t02_test.cpp` 并由 P6.2-T01/P7.3 统一注册（本轮不注册）。

## 八、剩余缺口（整卡）

- T3 实现：通道契约冻结 + D1-D15 裁决；`card/esim/channel/` 生产代码与 `p5_1_t02_test.cpp` 留待 T3。
- T4 独立审查：待 T3。
- 产品门禁、真机、原生编译、ASan/TSan：NOT_RUN。
- 组件（Host 只读取证）结论：**T1/T2 取证刻画完成**；整卡未闭合（T3/T4 未执行）。
