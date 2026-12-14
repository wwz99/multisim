# P4.6-T02 ARA-M 通道与退订 — T1/T2 只读取证与行为刻画（2026-12-10）

- 任务：P4.6-T02（ARA-M 通道与退订，Owner：Card，SIM-043，WU 未登记）
- 阶段：T1 定向只读取证 + T2 行为刻画与回归 Oracle（**T3 实现与 T4 审查本轮不执行**）
- 实际输入 SHA（HEAD）：`e171313a945cc386a5dba141de51bbd620348d47`（分支 `main`；基线字段 `7e4b665bea670307cc7f2d709302cc86cc9a7519`）
- 后端/环境：Target Host 309 例可枚举（`sim_test_target_host`）；Legacy 全业务 Host 可枚举（`sim_primary_slot_real_test` 等）；Linux WSL2 x86_64、glibc
- 硬前置：P2.4-T02（`T1_T2_READY`）、P5.1-T02（`PLANNED`）。P5.1-T02 为「冻结通道契约和资源键」任务，是 P4.6-T02 T3 的硬前置，当前未闭合 → **T3 阻塞**，本轮仅 T1/T2。

## 零、任务范围校正（SOURCE_CONFIRMED，只读）

本卡 `legacy_source` 两个锚点均为同一符号的两个重载：

| 锚点 | 说明 |
| --- | --- |
| `IccOperatorPrivilegeController::HasOperatorPrivileges(bool&)`（icc_operator_privilege_controller.cpp:198） | 兼容入口：硬编码 OpenHarmony 自检证书/包名，委托到第二重载 |
| `IccOperatorPrivilegeController::HasOperatorPrivileges(certHash, packageName, bool&)`（icc_operator_privilege_controller.cpp:205） | 真正查询逻辑：会话就绪等待、可用性判断、规则匹配 |

「ARA-M 通道与退订」的业务事实散落在同一文件的状态机与订阅路径中（`Init`/`ProcessSimStateChanged`/`OpenChannel`/`ProcessOpenLogicalChannelDone`/`ProcessTransmitLogicalChannelDone`/`ProcessCloseLogicalChannelDone`），本卡按 `legacy_source` 只对两个查询函数逐项取证，同时把其依赖的通道/订阅上下文一并刻画（它们是两个查询函数可观察行为的直接来源）。规则 TLV 解析（`IccOperatorRule::CreateFromTLV`/`Matche`）属 **P4.6-T01（证书/TLV）**，本卡只读取证其与查询函数的接缝，不迁移。

Target 目录 `services/multisim/card/carrier/privilege/` **不存在**（`card/carrier/` 整个目录未创建，`target_existing_files` 为空）。因此本轮**无 Target 对象图可测**，T2 只能产出「供 T3 固化 Golden 的回归 Oracle 表」，不创建可编译的目标回归测试（见 §六）。

## 一、Legacy 完整调用链（SOURCE_CONFIRMED，只读）

公开入口 `hasOperatorPrivileges(slotId)`（NAPI）到本卡锚点的调用链：

| 层 | 入口 | 源码 | 输入校验顺序与行为 |
| --- | --- | --- | --- |
| JS NAPI | `HasOperatorPrivileges` | frameworks/js/sim/src/napi_sim.cpp:3072 | `NapiCreateAsyncWork<bool>` → `NativeHasOperatorPrivileges`（:3041，slotId 非法 → error） |
| 客户端 | `CoreServiceClient::HasOperatorPrivileges` | frameworks/native/src/core_service_client.cpp:1499 | IPC 同步等待回调，超时 `timeoutMs` |
| 代理 | `CoreServiceProxy::HasOperatorPrivileges` | frameworks/native/src/core_service_proxy.cpp:2880 | 序列化 slotId/callback |
| Stub | `CoreServiceStub::OnHasOperatorPrivileges` | services/core/src/core_service_stub.cpp:1741 | 解包 → `HasOperatorPrivileges` |
| 服务 | `CoreService::HasOperatorPrivileges` | services/core/src/core_service.cpp:954 | 委托 `coreServiceSim_` |
| 服务 | `CoreServiceSim::HasOperatorPrivileges` | services/core/src/core_service_sim.cpp:1536 | ① `simManager_` 空→`LOCAL_PTR_NULL`；② `callback` 空→`LOCAL_PTR_NULL`；③ `IsMultiSimsCapabilitySupported(slotId)` 假→`SLOTID_INVALID`；④ `AsyncSimGeneralExecute` 失败→`LOCAL_PTR_NULL`；否则异步执行 ⑤ `simManager->HasOperatorPrivileges`，成功才 `WriteBool` |
| 管理器 | `SimManager::HasOperatorPrivileges` | services/sim/src/sim_manager.cpp:751 | ① 生命周期 Read lease 失败→`LOCAL_PTR_NULL`；② `!IsValidSlotId(slotId) || simAccountManager_[slotId]==nullptr`→`LOCAL_PTR_NULL`；③ 委托 `SimAccountManager` |
| 账户 | `SimAccountManager::HasOperatorPrivileges` | services/sim/src/sim_account_manager.cpp:114 | ① `privilegeController_ != nullptr` → 复用（调用第一重载）；② `telRilManager_`/`simStateManager_` 空→`LOCAL_PTR_NULL`；③ 惰性 `make_shared<IccOperatorPrivilegeController>`（空→`LOCAL_PTR_NULL`）、`Init(slotId)`、缓存；④ `HasOperatorPrivileges(hasOperatorPrivileges)`（第一重载） |

> `CoreManagerInner::HasOperatorPrivileges`（frameworks/native/src/core_manager_inner.cpp:2570）为内部同步路径：`simManager_` 空→`LOCAL_PTR_NULL`，否则直转 `SimManager`。

## 二、锚点函数逐项取证

### 2.1 第一重载（icc_operator_privilege_controller.cpp:198）

```cpp
int32_t HasOperatorPrivileges(bool &hasOperatorPrivileges) {
    constexpr std::string_view certHash = "ABCD92CBB156B280FA4E1429A6ECEEB6E5C1BFE4";
    constexpr std::string_view packageName = "com.ohos.openharmony";
    return HasOperatorPrivileges(certHash, packageName, hasOperatorPrivileges);
}
```

- 无任何入参校验；直接以**硬编码 OpenHarmony 自检证书哈希（大写十六进制）与包名**委托第二重载。
- 这是唯一被 `SimAccountManager`（:118/:131）调用的重载；带证书/包名的第二重载在 OpenHarmony 主线上仅由单测 `zero_branch_test_sim_ril.cpp:109` 直接调用（取证锚点），公开 SA 入口不暴露证书/包名参数。

### 2.2 第二重载（icc_operator_privilege_controller.cpp:205）逐步骤

| # | 行为 | 源码 | 证据级别 |
| --- | --- | --- | --- |
| 1 | `TELEPHONY_LOGI` begin | :208 | SOURCE_CONFIRMED |
| 2 | `RETRY_TIMES=1`，`for(i=0;i<1;++i)` 单次执行：`isLoaded=state_->SuccessLoaded()`；`isLoaded`→break；否则 `state_->IsTimeOut()`（openChannelTp 距今 > 15s）→ `ProcessSimStateChanged()`（至多一次重触发） | :209-218 | SOURCE_CONFIRMED |
| 3 | `!state_->IsSimAvailable()` → 记日志（rules_.size() + sim 状态），`hasOperatorPrivileges=false`，返回 `TELEPHONY_ERR_NO_SIM_CARD` | :220-228 | SOURCE_CONFIRMED |
| 4 | `rules_` 非空 → `hash=Strip(certHash)`、`package=Strip(packageName)`；逐条 `rule.Matche(hash,package)`；命中 → `true` + `TELEPHONY_ERR_SUCCESS` | :229-238 | SOURCE_CONFIRMED |
| 5 | 否则（`rules_` 空或未命中）→ `false` + `TELEPHONY_ERR_SUCCESS` | :240-242 | SOURCE_CONFIRMED |

**返回值/out 契约（钉死）**：

| 状态 | 返回 | out |
| --- | --- | --- |
| `IsSimAvailable()==false`（UNKNOWN/NOT_READY/NOT_PRESENT 后） | `TELEPHONY_ERR_NO_SIM_CARD` | `false` |
| `IsSimAvailable()==true` 且 `rules_` 空（加载失败/解析失败/尚未加载） | `TELEPHONY_ERR_SUCCESS` | `false` |
| `IsSimAvailable()==true` 且命中规则 | `TELEPHONY_ERR_SUCCESS` | `true` |
| `IsSimAvailable()==true` 且未命中规则 | `TELEPHONY_ERR_SUCCESS` | `false` |

> 关键语义：**空规则集在 Sim 可用时返回 SUCCESS+false，而不是 NO_SIM_CARD**——「无匹配规则」与「规则加载失败/为空」被合并。见 DECISION_REQUIRED D4。

### 2.3 规则匹配接缝（P4.6-T01 边界，只读）

- `Strip(src)`（icc_operator_privilege_controller.cpp:45）：仅裁剪首尾空白（`isspace`），**不做大小写归一、不做空指针/内嵌空白处理**；全空白返回 `""`。
- `IccOperatorRule::Matche`（icc_operator_rule.cpp:305）：`res=(certificate_==certHash)`；`packageName_` 空 → 返回 `res`（**仅证书匹配，忽略包名**）；否则 `res && (packageName_==packageName)`。
- `certificate_` 来自 TLV `C1` 值**原样十六进制字符串**（`SetCertificate`，icc_operator_rule.cpp:166）；`packageName_` 由 `CA` 值**十六进制解码为 ASCII**（`SetPackageNameByHexStr`，:264）。故 `certHash` 必须与卡上 `C1` 十六进制字符串**大小写敏感、逐字符相等**（第一重载硬编码为全大写）。

## 三、通道与订阅状态机（本卡业务上下文，只读取证）

`LogicalStateMachine`（icc_operator_privilege_controller.cpp:86-168）字段：`isTransmitting_`、`isAvailable_`、`openChannelTp`、`currentChannelId`（初值 -1）、`currData`；`CALL_TIMEOUT=5s`、`TRANSMIT_TIMEOUT=15s`、`TIME_SLICE=100ms`。

| 方法 | 行为 | 源码 |
| --- | --- | --- |
| `Init(slotId)` | 记 slotId；`telRilManager_`/`simStateManager_` 任一空→**返回（不注册订阅）**；`RegisterCoreNotify(shared_from_this(), RADIO_SIM_STATE_CHANGE)`；随后 `ProcessSimStateChanged()` | :181-197 |
| `~IccOperatorPrivilegeController` | 仅 `delete state_`，**无 `UnRegisterCoreNotify`** | :176-179 |
| `ProcessSimStateChanged` | `simStateManager_` 空→返回；`GetSimState()`；UNKNOWN/NOT_READY/NOT_PRESENT→`SetSimAvailable(false)`+`rules_.clear()`；LOADED/READY→`SetSimAvailable(true)`+`OpenChannel()`；**default（含 LOCKED）→ 什么都不做** | :270-295 |
| `OpenChannel` | `telRilManager_` 空→返回；`!IsAppropriateToOpenChannel()`→返回（重入护栏）；`rules_.clear()`；`SetForOpenChannel()`（isTransmitting_=true、currData 清空、openChannelTp=now、currentChannelId=0）；`SimOpenLogicalChannel(slotId, "A00000015141434C00", 0x40, resp)` | :297-312 |
| `IsAppropriateToOpenChannel` | `currentChannelId<0` → true；`IsTimeOut()`(openChannelTp>15s) → true；否则 false | :116-125 |
| `ProcessOpenLogicalChannelDone` | ① 超时(15s)→`SetForCloseChannel()`+`currentChannelId=-1`+返回；② `resultPtr` 空→**日志+返回（未 SetForCloseChannel，isTransmitting_ 保持 true）**；③ `currentChannelId=resultPtr->channelId`；④ `<=0`→**日志+返回（isTransmitting_ 保持 true）**；⑤ 发送 GET DATA（CLA=0x80, INS=0xCA, P1=0xFF, P2=0x40, P3=0x00） | :314-348 |
| `ProcessTransmitLogicalChannelDone` | do/while(false)：resultPtr 空 / `currentChannelId<=0` / 超时(15s) → break；`currData += resultPtr->response`；`!IsOneTlvCompleted(currData)`→发扩展 GET DATA（P2=0x60）并 return（续读）；`!CreateFromTLV(currData, rules_)`→break；do-while 后 `currentChannelId>0`→`SimCloseLogicalChannel`；`SetForCloseChannel()` | :350-396 |
| `ProcessCloseLogicalChannelDone` | `currentChannelId=-1`（无条件，含迟到 close 回包） | :398-402 |

`RegisterCoreNotify`（sim_state_handle.cpp:1060）对 `RADIO_SIM_STATE_CHANGE` 走 `observerHandler_->RegObserver(..., handler)`，`handler` 为 `std::shared_ptr<AppExecFwk::EventHandler>` → **ObserverHandler 持控制器强引用**。

## 四、T2 回归 Oracle（供 T3 固化 Golden，本轮不落可编译目标测试）

### 4.1 第一重载 Oracle

| 场景 | 输入 | 期望 |
| --- | --- | --- |
| 委托参数钉死 | 调用 `HasOperatorPrivileges(out)` | 恒等价于 `HasOperatorPrivileges("ABCD92CBB156B280FA4E1429A6ECEEB6E5C1BFE4", "com.ohos.openharmony", out)` |

### 4.2 第二重载 Oracle（状态 → 返回/out）

| 场景 | 前置状态 | certHash/packageName | 返回 | out |
| --- | --- | --- | --- | --- |
| 无卡/未就绪 | `isAvailable_=false`（UNKNOWN/NOT_READY/NOT_PRESENT 后） | 任意 | `TELEPHONY_ERR_NO_SIM_CARD` | false |
| 可用但规则空 | `isAvailable_=true`，`rules_` 空 | 任意 | `TELEPHONY_ERR_SUCCESS` | false |
| 命中（含空白裁剪） | `rules_`=[cert="ABCD92CBB156B280FA4E1429A6ECEEB6E5C1BFE4", pkg="com.ohos.openharmony"] | `"  ABCD92…FE4  "`/`"  com.ohos.openharmony "` | SUCCESS | true |
| 未命中（证书差） | 同上 | cert 任一字符不同（含大小写/长度） | SUCCESS | false |
| 仅证书规则命中任意包 | `rules_`=[cert 匹配, pkg=""（空）] | 匹配 cert + 任意/空 package | SUCCESS | true |
| 未命中（包名差） | `rules_`=[cert 匹配, pkg="com.other"] | 匹配 cert + 不匹配 package | SUCCESS | false |

### 4.3 副作用断言（T3 目标测试必须覆盖）

- 查询函数**不写库、不重发卡命令、不发通知**；只读 `rules_`/`state_`，可触发一次 `ProcessSimStateChanged()`（超时重载）。
- 规则读取**共用会话通道而非复制**：`OpenChannel` 每次 `rules_.clear()` 后经同一 ARA-M AID 逻辑通道重读，无规则副本旁路。
- 失败关闭：OPEN 超时/resultPtr 空/`channelId<=0` 不 `SetForCloseChannel` 的分支，`isTransmitting_` 保持 true，直到 15s 超时后由下次查询的 `ProcessSimStateChanged` 重开（自愈路径）。
- 换卡/退订：LOADED/READY→`SetSimAvailable(true)`+重开；UNKNOWN/NOT_READY/NOT_PRESENT→`SetSimAvailable(false)`+清规则；**LOCKED→default 不清不置**。
- 设备结束后复用：`IsAppropriateToOpenChannel` 仅在 `currentChannelId<0` 或 openChannelTp>15s 时允许重开；本地 `channelId` 清零（`ProcessCloseLogicalChannelDone`）与设备真正结束是**不同事件**。

## 五、本卡新增 DECISION_REQUIRED 待裁决清单（T3 前置确认输入）

> 说明：Target `card/carrier/privilege/` 尚未实现，故「两边来源」一律为【Legacy 现状（SOURCE_CONFIRMED，SHA e171313a）】 vs 【Target 待裁决（尚无实现）】；复现条件为可触发该分支的运行态。

| ID | 类别 | Legacy 现状（来源+行号） | 语义分歧/边界歧义 | 复现条件 | 待裁决 |
| --- | --- | --- | --- | --- | --- |
| D1 | 数据完整性 | `IsOneTlvCompleted` 的 `std::from_chars(&lenStr.front(), &lenStr.back(), len, 16)` 只解析 2 位长度字段的**第 1 个十六进制字符**（`[front,back)` 开区间 off-by-one） | 与 `readOneByte`（icc_operator_rule.cpp:39 正确解析 2 字符）不一致；长度字节 ≥0x10 时（高半字节 0..15）提前判「TLV 完整」，**可能截断 ARA-M 规则读取** | 卡返回 `FF40` + 长度字节 ≥0x10 且内容分片（首个 GET DATA 不含全量）；本机独立复算 `FF401E→1`（应为 30）、`FF400A→0`（应为 10） | Target 是逐字节复刻 off-by-one，还是修正为读完整长度字节？ |
| D2 | 匹配语义 | `Matche` 证书比较 `certificate_==certHash`（大小写敏感逐字符相等）；第一重载硬编码全大写 `ABCD92…FE4`；`Strip` 不做大小写归一 | 卡上 `C1` 为小写十六进制时永不命中；是否需要大小写不敏感归一？ | 规则 cert 为小写 hex，调用第一重载 | 证书哈希匹配是否大小写敏感？ |
| D3 | 重试语义 | `RETRY_TIMES=1` → for 循环仅 1 次，重载触发只在 `SuccessLoaded()==false && IsTimeOut()(openChannelTp>15s)` 时**至多一次** `ProcessSimStateChanged()` | 「重试」实为单次重触发，非有界多重重试；Target 是否保留单次语义？ | Sim 可用但通道打开后 15s 内无回包/回包失败，查询触发 | 重试次数与触发条件 |
| D4 | 错误分类 | Sim 可用但 `rules_` 空（加载失败/解析失败/未加载）→ `TELEPHONY_ERR_SUCCESS` + `false` | 「无匹配规则」与「规则加载失败」合并，调用者无法区分 | Sim LOADED 后规则读失败（TLV 损坏/通道失败） | 是否区分「无权限」与「规则不可得」？ |
| D5 | 换卡/锁卡 | `ProcessSimStateChanged` 的 `default`（含 `SIM_STATE_LOCKED`）什么都不做 | 卡从 LOADED→LOCKED 时，旧 `rules_`/`isAvailable_` **不清除、不失效**，可能持续输出旧权限 | LOADED（已加载规则）→ LOCKED 后调用查询 | LOCKED 是否应清规则/置不可用？ |
| D6 | 退订/生命周期 | `Init` 经 `shared_from_this()` 注册 `RADIO_SIM_STATE_CHANGE`，`ObserverHandler::RegObserver` 持强引用；`~IccOperatorPrivilegeController` 与 `SimAccountManager::Shutdown`（sim_account_manager.cpp:161 `privilegeController_.reset()`）**均未 `UnRegisterCoreNotify`** | acceptance「旧订阅得到清理」在 Legacy **未实现**；Target 需新增退订（行为改进）还是复刻泄漏？ | 控制器销毁/Shutdown 后 SimStateHandle 仍持强引用 | 退订时机与所有权 |
| D7 | 失败关闭 | `ProcessOpenLogicalChannelDone` resultPtr 空 / `channelId<=0` 分支 `return` 时**未 `SetForCloseChannel`**，`isTransmitting_` 保持 true | 失败后等待方（查询）阻塞至多 5s 且自愈依赖 15s 超时重开；Target 是否立即结束等待？ | OPEN 回包 resultPtr 空或 channelId≤0 | 失败路径是否即时结束等待 |
| D8 | 迟到回包 | OPEN/TRANSMIT/CLOSE 无每请求身份代次（token/generation），只用 `currentChannelId` + 15s 超时判断 | 旧通道的迟到回包可在 15s 内被当成当前通道；`ProcessCloseLogicalChannelDone` 无条件 `currentChannelId=-1` 可能污染新通道 | 换卡/重开前后迟到回包到达 | 是否需要请求代次隔离 |
| D9 | 部分效果 | `CreateFromTLV`（icc_operator_rule.cpp:92-132）在数据不足/规则解码失败时 `break` 后仍 `return true`，不校验 FF40 声明长度是否消费完 | 截断的规则被静默接受（部分规则可见） | TLV 声明长度 > 实际累积数据 | 是否校验完整消费 |
| D10 | 并发 | `rules_` 在查询线程（`HasOperatorPrivileges`，经 `AsyncSimGeneralExecute`）与事件处理线程（`ProcessTransmitLogicalChannelDone`）间**无锁访问**；`state_` 的 `isAvailable_`/`isTransmitting_`/`currentChannelId`/`currData` 多处无锁读写（`SuccessLoaded`/`SetForOpenChannel`/`SetForCloseChannel` 只在等待处加锁） | acceptance「重入与换卡」下的数据竞争 | 查询线程与事件线程并发读写 `rules_`/`state_` | Target 的并发同步边界 |

## 六、验证证据与执行记录

### 6.1 环境与命令

```sh
TEST=telephony_core_service/services/multisim/test
# 依赖配置（已验证）：
#   gtest_root=/home/wwz/sim-host-deps/googletest
#   openssl_root=/home/wwz/coreService/multisim/.host-deps/openssl-root
#   sim028_runtime_root=/home/wwz/coreService/multisim/.host-deps/runtime-root
python3 -B "$TEST/scripts/test.py" list --backend target   # 309 例，无 P46/privilege 命中
python3 -B "$TEST/scripts/test.py" list --backend legacy   # 无 privilege 命中
python3 -B "$TEST/scripts/run_architecture.py" --with-gn --migration --output /tmp/sim-migration-arch-p46
```

### 6.2 结果

| 项 | 结果 | 证据 |
| --- | --- | --- |
| Target 后端枚举 | PASS，309 例，无 `MigrationP46*`/`privilege`/`operator` 用例 | `.host-out/results/sim-e5evwt4l/result.json` |
| Legacy 后端枚举 | PASS（`sim_primary_slot_real_test`/`sim_bootstrap_characterization`），无 privilege 用例 | `.host-out/results/sim-i1zsq1e2/result.json` |
| 架构/GN 守卫 | **FAIL（预存在，非本卡）**：`Each C++ source/header must belong to exactly one GN target`，缺失 `device/radio/routing_freezer.h`（P3.4-T01 他人未提交，与 P2.4-T02 证据同源） | 本机诊断：`MISSING=['device/radio/routing_freezer.h']` |
| `IsOneTlvCompleted` off-by-one 复算 | CONFIRMED（`FF401E→1`、`FF400A→0`、`FF40FF→15`） | `/tmp/from_chars_check.cpp`（本机 g++ -std=c++17 独立复算） |
| 本卡可编译目标回归测试 | **NOT_RUN / BLOCKED**：Target `card/carrier/privilege/` 未实现（T3 未做），无可测对象图 | — |

### 6.3 未执行项

- 产品门禁「真通道与权限/证书」：NOT_RUN（无产品树/真机）。
- Legacy 精确复跑 `HasOperatorPrivileges`：NOT_RUN（本卡不新建 Legacy 生产 Test Seam；既有 OpenHarmony unittest `zero_branch_test_sim_ril.cpp:109` 属 OHOS 单测树，不在 multisim `test.py` 框架内）。
- Both/Oracle、ASan/TSan、原生构建：NOT_RUN（无实现可跑）。

## 七、共享与边界

- 本卡 `permitted_scope`：`services/multisim/card/carrier/privilege/`（生产，T3）+ `services/multisim/test/cases/target/migration/p4_6_t02_test.cpp`（测试，T3）。本轮**不写任何生产/测试 C++**，仅在 `test/docs/evidence/` 新增本证据 README。
- `shared_file_ownership` 相关：`SimResourceBarrier / SimResourceRadioRuntime` 归 P2.2-T02（P4.6 消费设备资格，由 Device 统一接线）；通道契约/资源键由 **P5.1-T02** 先冻结（本卡硬前置）；共同 Scenario/backend_capabilities/Oracle 归 P7.3 指定测试维护人；根 GN/sources.gni 归 P6.2-T01。
- 本卡 T3 落地时需新增 `p4_6_t02_test.cpp` 并由 P6.2-T01/P7.3 统一注册（本轮不注册）。

## 八、剩余缺口（整卡）

- T3 实现：阻塞于硬前置 **P5.1-T02**（通道契约/资源键冻结）与 **P2.4-T02**；待 §五 DECISION_REQUIRED 全部裁决后按 §四 Oracle 实现并注册。
- T4 独立审查：待 T3。
- 产品门禁、真机、原生编译、ASan/TSan：NOT_RUN。
- 组件（Host 只读取证）结论：**T1/T2 取证刻画完成**；整卡未闭合（T3/T4 未执行）。
