# P5.3-T02 BPP 解析及分片安装 — T1/T2 只读取证与行为刻画（2026-12-10）

- 任务：P5.3-T02（BPP 解析及分片安装，Owner：Card，SIM-046/049/050/054，WU-08）
- 阶段：T1 定向只读取证 + T2 行为刻画与回归 Oracle（**T3 实现与 T4 审查本轮不执行**）
- 实际输入 SHA（HEAD）：`e171313a945cc386a5dba141de51bbd620348d47`（分支 `main`；基线字段 `7e4b665bea670307cc7f2d709302cc86cc9a7519`）
- 硬前置：P2.4-T02（`T1_T2_READY`，T3 已实现）、P5.1-T01（`T1_T2_READY`）、P5.1-T02（`T1_T2_READY`）均闭合 → 本卡 T1/T2 允许；T3 仍受「66250 唯一主编排 + 产品门禁」约束。

## 零、任务范围校正（SOURCE_CONFIRMED，只读）

本卡 14 个 legacy_source 锚点与 **P5.3-T01 完全一致**（共享调用链），逐函数取证刻画**复用 P5.3-T01**（见 [P5.3-T01 证据](../p5_3_t01_t1t2_20261210/README.md)）。本卡聚焦 T02 差异化焦点（acceptance_assertions）：

| T02 焦点 | 本卡补读入口 |
| --- | --- |
| BPP 解析 | `DecodeBoundProfilePackage`（esim_file.cpp:2025）、`BuildApduForInitSecureChannel/FirstSequenceOf87/SequenceOf88/SequenceOf86`（:2039/:2050/:2057/:2078） |
| 分片安装 | `RequestApduBuild::BuildStoreData`（utils/codec/src/request_apdu_build.cpp:54，255B STORE DATA）+ `SplitSendLongData`（esim_file.cpp:1887） |
| 中途失败 / 旧结果 / 完成回执 | `ProcessLoadBoundProfilePackage`（:2114）、`ProcessLoadBoundProfilePackageDone`（:2159）、`RealProcessLoadBoundProfilePackageDone`（:2181）、`CommMergeRecvData`（:3555） |

## 一、14 锚点逐函数取证（复用 P5.3-T01）

同 P5.3-T01：eSIM SA 客户端（GetProxy/OnLoadSystemAbilitySuccess/Fail）、认证/Prepare（Manager 双结果 + stub + File 层 AuthenticateServer/ProcessAuthenticateServer）、BPP 安装原语（ProcessLoadBoundProfilePackage/RealProcessLoadBoundProfilePackageDone）、PublishEsimProfileChange+EsimController（复用 P5.2）。详见 [P5.3-T01 §一](../p5_3_t01_t1t2_20261210/README.md)。

## 二、T02 焦点取证（本卡新增，SOURCE_CONFIRMED）

### 2.1 BPP 解析

- `DecodeBoundProfilePackage(boundProfilePackageStr, bppNode)`（:2025）：`VCardUtils::DecodeBase64NoWrap` → `Asn1Utils::StringToBytes` → `Asn1Decoder(dest, 0, size)` → `Asn1NextNode()`（**仅取根节点**）；null → false。
- `BuildApduForInitSecureChannel`（:2039）：`bppNode->Asn1GetHeadAsHexStr(hexStr)` + `initSecureChannelReq->Asn1NodeToHexStr(destStr)` 拼接 → `BuildStoreData`。
- `BuildApduForFirstSequenceOf87`（:2050）：`firstSequenceOf87->Asn1NodeToHexStr` → `BuildStoreData`。
- `BuildApduForSequenceOf88`（:2057）：`Asn1GetChildren(TAG_ESIM_CTX_8, metaDataSeqs)`（!=0→return）；head + 每个 metaDataSeq → `BuildStoreData`。
- `BuildApduForSequenceOf86`（:2078）：`Asn1GetChildren(TAG_ESIM_CTX_6, elementSeqs)`（!=0→return）；若 bppNode 含 `CTX_COMP_2` 先其 hex；head + 每个 elementSeq → `BuildStoreData`。

### 2.2 分片安装

- `ProcessLoadBoundProfilePackage`（:2114）：解码 BPP → 依序构造 INITIALISE SECURE CHANNEL / 87 / 88 / 86 的 STORE DATA；`TAG_ESIM_UNKNOWN_BPP_SEGMENT` 存在→false；`sequenceOf86` 缺失或编码长度==`GET_BPP_LOAD_ERROR_LENGTH(2)`→false；最后 `SplitSendLongData`（:2155）。
- 每段经 `RequestApduBuild::BuildStoreData` 切成 255 字节 STORE DATA（非末片 p1=0x11、末片 p1=0x91），`SplitSendLongData`（:1887）逐片 `SimTransmitApduLogicalChannel` + 每片 20s 等 flag。

### 2.3 中途失败 / 旧结果 / 完成回执

| 焦点 | 落点 | 行为 |
| --- | --- | --- |
| 中途失败 | `SplitSendLongData` 单片 20s 超时 `return`（:1904-1907） | 已发片不回滚、不关通道、无完成回执 |
| 旧结果 | `recvCombineStr_` 成员 + `CommMergeRecvData`/`MergeRecvLongDataComplete`（:3555/:1951） | 无请求代次，迟到/旧回包可追加到 `recvCombineStr_` 被当当前结果 |
| 完成回执 | `RealProcessLoadBoundProfilePackageDone`（:2181） | 解析 ProfileInstallResult + NotificationMetadata（seqNumber/op/address/iccId），成功 `resultCode_=0` + NotifyReady；失败 NotifyReady+false |
| 传输/卡返回/可用三分 | `loadBPPResult_.response_`（传输）、`seqNumber_/profileManagementOperation_/notificationAddress_/iccId_`（卡返回）、Profile 可用（后续读卡） | 三分 |

## 三、acceptance_assertions 对照（只读）

acceptance_assertions：`中途失败、旧结果、完成回执；外部任务由现有任务 Owner 驱动`

| 断言 | Legacy 落点 | 结论 |
| --- | --- | --- |
| 中途失败 | `SplitSendLongData` 单片超时 `return`（:1904-1907），已发片不回滚 | 满足「部分发送」；真实卡状态未知（见 D9） |
| 旧结果 | `recvCombineStr_` 无代次累积（:1951-1967） | 部分（无请求代次，见 D10） |
| 完成回执 | `RealProcessLoadBoundProfilePackageDone` 解析成功 `resultCode_=0`（:2203） | 满足（回执=传输+解析成功，非 Profile 可用） |
| 外部任务由现有 Owner 驱动 | 66250 主编排，本地只发卡安装原语（架构文档） | 满足（产品联验在 P7） |

## 四、T2 回归 Oracle（供 T3 固化 Golden）

### 4.1 BPP 解析与分片

| 场景 | 期望 |
| --- | --- |
| DecodeBoundProfilePackage 非法 base64 / 空节点 | false |
| unknown tag 段存在 | false |
| sequenceOf86 缺失 / 编码长度==2 | false |
| INITIALISE SECURE CHANNEL + 87/88/86 | 各段 `Asn1NodeToHexStr`/`Asn1GetHeadAsHexStr` → BuildStoreData（255B STORE DATA） |
| 88/86 子节点枚举失败 | `return`（不追加该段） |

### 4.2 中途失败 / 旧结果 / 回执

| 场景 | 期望 |
| --- | --- |
| 分片单片 20s 超时 | `return`（已发片不回滚、不关通道、无回执） |
| 迟到/旧回包 | 无代次，`recvCombineStr_` 可能被污染 |
| 完成回执成功 | `loadBPPResult_.resultCode_=0` + seqNumber/op/address/iccId |
| 完成回执失败（root/元数据/子节点缺失） | `NotifyReady` + false，response_ 仍含原始 hex |

### 4.3 副作用断言（T3 目标测试必须覆盖）

- BPP 安装**只发 STORE DATA 逻辑通道命令 + 写本地结果成员**，不写账户库/不发 CES/不写角色；敏感 BPP 包不落日志。
- 传输成功、卡返回（回执）、Profile 可用三件事分开；完成回执≠Profile 可用。
- 外部任务（66250）由现有 Owner 驱动，本地不复制编排。

## 五、本卡新增 DECISION_REQUIRED 待裁决清单（T3 前置确认输入）

> 说明：D1～D8 为与 P5.3-T01 共享调用链裁决项，**随本卡一并结转**（详见 [P5.3-T01 §四](../p5_3_t01_t1t2_20261210/README.md)）；D9～D12 为本卡 T02 焦点新增项。

| ID | 类别 | Legacy 现状（来源+行号） | 语义分歧/边界歧义 | 复现条件 | 待裁决 |
| --- | --- | --- | --- | --- | --- |
| D1-D8 | SA 客户端/认证 Prepare | 同 P5.3-T01（SA 失败不 notify/全局等待/外层语义/敏感载荷/无代次/BPP 错误统一/response_ 原始/死亡接收） | 同 P5.3-T01 | 同 P5.3-T01 | 同 P5.3-T01 |
| D9 | 中途失败部分效果 | `SplitSendLongData` 单片超时 `return`（esim_file.cpp:1904-1907），已发片不回滚不关闭 | BPP 安装部分完成、真实卡状态未知，无完成回执 | 长 BPP 分片发送中途超时 | 部分安装的清理/隔离责任 |
| D10 | 旧结果污染 | `recvCombineStr_` 成员无请求代次累积（:1951-1967） | 迟到/旧回包追加到当前安装结果 | 安装并发/换卡后旧回包 | BPP 结果是否加代次隔离 |
| D11 | 完成回执语义 | `RealProcessLoadBoundProfilePackageDone` `resultCode_=0` 仅表示传输+解析成功（:2203） | 完成回执 ≠ Profile 可用（后者需读卡） | 回执成功但 Profile 未可用 | 「完成回执」与「Profile 可用」的边界 |
| D12 | BPP 解码边界 | `DecodeBoundProfilePackage` `Asn1NextNode()` 只取根节点（:2031） | 多节点/截断/非 base64 边界 | BPP 多段/截断 | 解码只取根节点的语义 |

## 六、验证证据与执行记录

- 环境与命令：同 P5.3-T01（`list --backend target` 309 例，无 esim/provisioning/authenticate/bpp/P53 命中）。
- 本卡可编译目标回归测试：**NOT_RUN / BLOCKED**（Target `card/esim/provisioning/` 未实现）。
- 产品门禁「66250 唯一主编排和原生安装证据」：NOT_RUN。
- Legacy 精确复跑、Both/Oracle、ASan/TSan、原生构建：NOT_RUN（无实现可跑；本卡无代码/GN 改动）。

## 七、共享与边界

- 本卡 `permitted_scope`：`services/multisim/card/esim/provisioning/`（生产，T3）+ `services/multisim/test/cases/target/migration/p5_3_t02_test.cpp`（测试，T3）。本轮**不写任何生产/测试 C++**，仅在 `test/docs/evidence/` 新增本证据 README。
- `shared_interface`：复用现有契约；SM-DP+ 网络与远端任务不迁入（66250 主编排）。
- `shared_file_ownership`：`SimSessionRegistry` 归 P2.1-T02；`SimCardCommandKind / 卡请求票` 归 P2.3-T02；共同 Scenario 归 P7.3；根 GN/sources.gni 归 P6.2-T01。
- 本卡 T3 落地时需新增 `p5_3_t02_test.cpp` 并由 P6.2-T01/P7.3 统一注册（本轮不注册）。

## 八、剩余缺口（整卡）

- T3 实现：通道契约冻结（P5.1 已闭合）+ D1-D12 裁决；`card/esim/provisioning/` 生产代码与 `p5_3_t02_test.cpp` 留待 T3。
- T4 独立审查：待 T3。
- 产品门禁（66250 唯一主编排和原生安装证据）、真机、原生编译、ASan/TSan：NOT_RUN。
- 组件（Host 只读取证）结论：**T1/T2 取证刻画完成**；整卡未闭合（T3/T4 未执行）。
