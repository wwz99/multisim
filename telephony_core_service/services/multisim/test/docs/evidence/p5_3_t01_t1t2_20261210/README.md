# P5.3-T01 认证与 Prepare — T1/T2 只读取证与行为刻画（2026-12-10）

- 任务：P5.3-T01（认证与 Prepare，Owner：Card，SIM-046/049/050/054，WU-08）
- 阶段：T1 定向只读取证 + T2 行为刻画与回归 Oracle（**T3 实现与 T4 审查本轮不执行**）
- 实际输入 SHA（HEAD）：`e171313a945cc386a5dba141de51bbd620348d47`（分支 `main`；基线字段 `7e4b665bea670307cc7f2d709302cc86cc9a7519`）
- 硬前置：P2.4-T02（`T1_T2_READY`，T3 已实现）、P5.1-T01（`T1_T2_READY`）、P5.1-T02（`T1_T2_READY`）均闭合 → 本卡 T1/T2 允许；T3 仍受「66250 唯一主编排 + 产品门禁」约束。

## 零、任务范围校正（SOURCE_CONFIRMED，只读）

14 个 legacy_source 锚点分类：

| 类别 | 锚点 | 说明 |
| --- | --- | --- |
| eSIM SA 客户端 | `EsimServiceClient::GetProxy`（frameworks/native/src/esim_service_client.cpp:65）、`OnLoadSystemAbilitySuccess`（:33）、`OnLoadSystemAbilityFail`（:42） | SA 加载 + 8s 等待 + 死亡接收 |
| 认证/Prepare（Manager 层） | `AuthenticateServer`（esim_manager.cpp:344）、`PrepareDownload`（:234） | 槽校验→委托 File→外层恒 SUCCESS |
| 认证/Prepare（stub） | `AuthenticateServer`（:595）、`PrepareDownload`（:537） | `#else` 无 eSIM，返回 NOT_SUPPORTED |
| 认证/Prepare（File 层） | `EsimFile::AuthenticateServer`（esim_file.cpp:2967）、`ProcessAuthenticateServer`（:3036） | 设备能力 + 证书/签名编码 → STORE DATA |
| BPP 安装原语 | `ProcessLoadBoundProfilePackage`（:2114）、`RealProcessLoadBoundProfilePackageDone`（:2181） | INITIALISE SECURE CHANNEL + 87/88/86 分片 + 结果解析 |
| 共享锚点（复用 P5.2） | `PublishEsimProfileChange`（esim_manager.cpp:419/634）、`EsimController::ProcessCommandMessage`（esim_controller.cpp:68） | 见 [P5.2-T01 证据](../p5_2_t01_t1t2_20261210/README.md) |

Target 目录 `services/multisim/card/esim/provisioning/` **不存在**。本轮无 Target 对象图可测，T2 只产 Oracle（供 T3 固化 Golden）。

## 一、锚点逐项取证

### 1.1 eSIM SA 客户端

`EsimServiceClient::GetProxy()`（esim_service_client.cpp:65）：

| # | 行为 |
| --- | --- |
| 1 | `mutexProxy_` 锁；`proxy_ != nullptr` → 返回缓存 |
| 2 | `GetSystemAbilityManager()` null → null |
| 3 | `new EsimServiceClientCallback`（nothrow）null → null |
| 4 | `sam->LoadSystemAbility(66250, callback)` `!= ERR_OK` → null |
| 5 | `g_cv.wait_for(8s, [remoteObject!=null || IsFailed()])` 于 `g_loadMutex` |
| 6 | `remote == nullptr` → null（失败/超时） |
| 7 | `new EsimServiceDeathRecipient(*this)` null → null |
| 8 | `remote->IsProxyObject() && !remote->AddDeathRecipient(...)` → null（死亡接收登记失败） |
| 9 | `proxy_ = iface_cast<IEsimService>(remote)` null → null（类型转换失败） |
| 10 | 返回 `proxy_` |

- `OnLoadSystemAbilitySuccess`（:33）：`g_loadMutex` 下 `remoteObject_ = remoteObject` + `g_cv.notify_one()`。
- `OnLoadSystemAbilityFail`（:42）：**仅 `isLoadSAFailed_ = true`，不持锁、不 notify**（等待方靠 8s 超时后谓词重查）。
- `OnRemoteDied`（:118）→ `RemoveDeathRecipient(remote, true)`；`RemoveDeathRecipient`（:123）持 `mutexProxy_`，`serviceRemote = proxy_->AsObject()`，`isRemoteDied && serviceRemote != remote.promote()` → 返回（身份不符不清理），否则 `RemoveDeathRecipient` + `proxy_ = nullptr`。

### 1.2 认证/Prepare（Manager 层）

| 方法 | 委托 | 外层返回 |
| --- | --- | --- |
| `AuthenticateServer`（esim_manager.cpp:344） | `esimFiles_[slotId]->AuthenticateServer(config)` → `responseResult` | 恒 `SUCCESS`（槽合法） |
| `PrepareDownload`（:234） | `esimFiles_[slotId]->ObtainPrepareDownload(config)` → `responseResult` | 恒 `SUCCESS`（槽合法） |

### 1.3 认证（File 层）

`EsimFile::AuthenticateServer`（esim_file.cpp:2967）：reset `responseAuthenticateResult_`；设 `esimProfile_.portIndex/matchingId/serverSigned1/serverSignature1/euiccCiPkIdToBeUsed/serverCertificate`；`GetImei(SLOT_ID_1, imei)`→`esimProfile_.imei`；`ObtainChannelSuccessExclusive`（失败→resultCode=flag）；`recvCombineStr_=""`；`ProcessAuthenticateServer`（失败→`SyncCloseChannel`+`DATA_PROCESS_ERROR`）；`SyncCloseChannel`；返回 result。

`ProcessAuthenticateServer`（:3036）：`IsLogicChannelOpen` 校验；`ConvertAuthInputParaFromApiStru`（ToUtf8 转换六字段）；构建 `TAG_ESIM_AUTHENTICATE_SERVER` ASN.1（base64 子节点 + `CTX_COMP_0` 设备能力 `AddCtxParams1`）；`RequestApduBuild`+`BuildStoreData`+`SplitSendLongData`（STORE DATA 分片，`authenticateServerMutex_/isAuthenticateServerReady_/authenticateServerCv_`）。

### 1.4 BPP 安装原语（File 层）

`ProcessLoadBoundProfilePackage`（:2114）：`IsLogicChannelOpen` 校验；`DecodeBoundProfilePackage(boundProfilePackage, bppNode)` 失败→false；`INITIALISE_SECURE_CHANNEL`→BuildApdu；`TAG_ESIM_UNKNOWN_BPP_SEGMENT` 存在→false（未知 tag 错误）；`firstSequenceOf87`（CTX_COMP_0）→Build；`sequenceOf88`（CTX_COMP_1）→Build；`sequenceOf86`（CTX_COMP_3）缺失或编码长度==2（`GET_BPP_LOAD_ERROR_LENGTH`）→false；`BuildApduForSequenceOf86`；`SplitSendLongData`（分片）。

`RealProcessLoadBoundProfilePackageDone`（:2181）：`responseByte = HexStrToBytes(recvCombineStr_)`；`loadBPPResult_.response_ = ToUtf16(recvCombineStr_)`；`Asn1ParseResponse` null→NotifyReady+false；`LoadBoundProfilePackageParseProfileInstallResult` null→false；`LoadBoundProfilePackageParseNotificationMetadata` false→false；`loadBPPResult_.resultCode_ = 0`；NotifyReady+true。

`LoadBoundProfilePackageParseNotificationMetadata`（:2208）：解析 `seqNumber`（CTX_0 `Asn1AsInteger`）、`profileManagementOperation`（CTX_1→`EVENT_INSTALL`）、`notificationAddress`（TARGET_ADDR hex→string）、`iccId`（EID `BchToString`）；任一缺失→false。

## 二、acceptance_assertions / behavior_contracts 对照（只读）

acceptance_assertions：`错误映射、结果关联、请求源；敏感载荷不落诊断`

| 断言 | Legacy 落点 | 结论 |
| --- | --- | --- |
| 错误映射 | `GetProxy` 各失败→null（对象缺失/SA 失败/DeathRecipient 失败/类型转换失败）；`AuthenticateServer` 外层 SUCCESS+resultCode（`DATA_PROCESS_ERROR`/flag）；BPP 未知 tag/长度错误→false | 满足（错误码映射清晰） |
| 结果关联 | 通道结果经 `recvCombineStr_`+`SplitSendLongData` flag 谓词关联；RIL 请求经 `CreateTelRilRequest` serial（复用 P5.1） | 部分（无请求代次，见 D5） |
| 请求源 | `GetProxy` 加载 66250 SA（`TELEPHONY_ESIM_SERVICE_SYS_ABILITY_ID=66250`）；高层任务步骤由外仓 66250 主编排 | 满足 |
| 敏感载荷不落诊断 | 证书/签名/匹配 ID/BPP 包经 ASN.1 编码后 `BuildStoreData`/`SplitSendLongData`，**无日志输出敏感字段**；但 `RealProcessLoadBoundProfilePackageDone` 把 `recvCombineStr_` 原始 hex 写入 `loadBPPResult_.response_` | 部分（编码不落日志，但 response_ 保留原始载荷，见 D7） |

## 三、T2 回归 Oracle（供 T3 固化 Golden）

### 3.1 SA 客户端

| 场景 | 期望 |
| --- | --- |
| 已缓存 proxy | 直接返回缓存 |
| SAM null / callback alloc null / LoadSystemAbility!=OK | null |
| 8s 内 Success 回调 | `remoteObject_` 置 + notify，返回 proxy（成功） |
| 8s 内 Fail 回调 | `isLoadSAFailed_=true` 但**不 notify**，等待满 8s 后 `remote==nullptr`→null |
| 8s 超时无回调 | null |
| DeathRecipient alloc null / AddDeathRecipient false / iface_cast null | null |
| 死亡回调 | `RemoveDeathRecipient`（identity check 后 proxy_=nullptr） |

### 3.2 认证/Prepare

| 场景 | 期望 |
| --- | --- |
| 槽非法 | 外层 `LOCAL_PTR_NULL` |
| AuthenticateServer 开通道失败 | resultCode=flag |
| AuthenticateServer 编码失败 | `SyncCloseChannel`+`DATA_PROCESS_ERROR` |
| ProcessAuthenticateServer | 编码六字段+设备能力→STORE DATA 分片 |
| PrepareDownload | 外层 SUCCESS + responseResult 承载 |

### 3.3 BPP 安装原语

| 场景 | 期望 |
| --- | --- |
| DecodeBoundProfilePackage 失败 / unknown tag / sequenceOf86 缺失或长度==2 | false |
| INITIALISE SECURE CHANNEL + 87/88/86 分片 | 分片发送 |
| 结果解析成功 | `loadBPPResult_.resultCode_=0`，seqNumber/profileManagementOp/notificationAddress/iccId 填充 |
| 通知元数据缺任一子节点 | false（`NotifyReady` 唤醒，调用方得空/错误） |

### 3.4 副作用断言（T3 目标测试必须覆盖）

- 认证/Prepare/BPP **只发逻辑通道 APDU + 写本地结果成员**，不写账户库/不发 CES/不写角色；敏感载荷（证书/签名/BPP 包）不落日志。
- 传输成功、卡返回（seqNumber/address/iccId）、Profile 可用三件事分开；BPP 结果不复制 66250 编排。
- SA 客户端只负责「加载 66250 SA + 等待远端对象/失败回调 + 死亡接收边界」，高层任务步骤从外仓定位。

## 四、本卡新增 DECISION_REQUIRED 待裁决清单（T3 前置确认输入）

> 说明：Target `card/esim/provisioning/` 尚未实现，「两边来源」一律为【Legacy 现状（SOURCE_CONFIRMED，SHA e171313a）】vs【Target 待裁决】。

| ID | 类别 | Legacy 现状（来源+行号） | 语义分歧/边界歧义 | 复现条件 | 待裁决 |
| --- | --- | --- | --- | --- | --- |
| D1 | SA 失败不唤醒 | `OnLoadSystemAbilityFail` 仅 `isLoadSAFailed_=true`，不持锁不 notify（esim_service_client.cpp:42-46），而 Success 持锁+notify（:37-39） | 失败路径等满 8s；`isLoadSAFailed_` 非原子无锁写/读 | SA 加载失败 | 失败回调是否应 notify + 原子/锁保护 |
| D2 | 全局等待原语 | `g_loadMutex`/`g_cv` 为**全局静态**（:31-32），所有 GetProxy 实例共享 | 并发 GetProxy 共享同一 cv/条件变量 | 多槽并发 GetProxy | 是否改为实例级等待原语 |
| D3 | 错误映射不一致 | `AuthenticateServer`/`PrepareDownload` 外层恒 SUCCESS（esim_manager.cpp:344/234），`CancelSession` 外层 FAIL（:173） | 同 P5.2 D13，认证/Prepare 与取消外层语义不统一 | 认证/Prepare 失败 | 是否统一外层返回约定 |
| D4 | 敏感载荷边界 | 证书/签名/BPP 编码后不落日志（esim_file.cpp:3043-3062/2120-2156）；`ConvertAuthInputParaFromApiStru` 无显式脱敏 | 「敏感载荷不落诊断」的字段范围/脱敏边界未显式声明 | 诊断日志开启 | 哪些字段敏感、是否需显式脱敏 |
| D5 | 结果关联无代次 | 认证/BPP 用 `recvCombineStr_` + `SplitSendLongData` flag 谓词关联，无请求代次（esim_file.cpp:2986-2995/2155） | 迟到回包可污染（同 P5.1 D3） | 认证/BPP 并发/换卡 | 是否加请求代次隔离 |
| D6 | BPP 错误映射 | `sequenceOf86` 缺失/编码长度==2→false；unknown tag→false（:2132-2153） | 多种 BPP 错误统一 false，错误类型不可分 | BPP 包损坏/未知段 | 错误是否需细分 |
| D7 | 敏感载荷入结果 | `RealProcessLoadBoundProfilePackageDone` 先 `loadBPPResult_.response_ = ToUtf16(recvCombineStr_)` 再解析（:2185） | 原始 hex 载荷写入结果结构，解析失败时仍保留 | BPP 结果解析失败 | response_ 是否应保留原始敏感载荷 |
| D8 | 死亡接收身份 | `RemoveDeathRecipient` `isRemoteDied && serviceRemote != remote.promote()` → 返回不清理（:139-141）；`promote()` 对已死对象返回 null | 已死对象 promote() 为 null 时不清理 proxy_ | remote 已死 | 死亡接收的身份核验与清理 |

## 五、验证证据与执行记录

- 环境与命令：同 P5.1（`list --backend target` 309 例，无 esim/provisioning/authenticate/bpp/P53 命中）。
- 本卡可编译目标回归测试：**NOT_RUN / BLOCKED**（Target `card/esim/provisioning/` 未实现）。
- 产品门禁「66250 唯一主编排和原生安装证据」：NOT_RUN。
- Legacy 精确复跑、Both/Oracle、ASan/TSan、原生构建：NOT_RUN（无实现可跑；本卡无代码/GN 改动）。

## 六、共享与边界

- 本卡 `permitted_scope`：`services/multisim/card/esim/provisioning/`（生产，T3）+ `services/multisim/test/cases/target/migration/p5_3_t01_test.cpp`（测试，T3）。本轮**不写任何生产/测试 C++**，仅在 `test/docs/evidence/` 新增本证据 README。
- `shared_interface`：复用现有契约，新增共享接口先由相应维护者冻结（66250 主编排，SM-DP+ 网络与远端任务不迁入）。
- `shared_file_ownership`：`SimSessionRegistry` 归 P2.1-T02；`SimCardCommandKind / 卡请求票` 归 P2.3-T02（RIL 请求票同源）；共同 Scenario 归 P7.3；根 GN/sources.gni 归 P6.2-T01。
- 本卡 T3 落地时需新增 `p5_3_t01_test.cpp` 并由 P6.2-T01/P7.3 统一注册（本轮不注册）。

## 七、剩余缺口（整卡）

- T3 实现：通道契约冻结（P5.1 已闭合）+ D1-D8 裁决；`card/esim/provisioning/` 生产代码与 `p5_3_t01_test.cpp` 留待 T3。
- T4 独立审查：待 T3。
- 产品门禁（66250 唯一主编排和原生安装证据）、真机、原生编译、ASan/TSan：NOT_RUN。
- 组件（Host 只读取证）结论：**T1/T2 取证刻画完成**；整卡未闭合（T3/T4 未执行）。
