# P4.6-T01 T1/T2 只读取证与行为刻画（ARA-M 规则与证书匹配）

- 实际输入 SHA：`e171313a945cc386a5dba141de51bbd620348d47`（`main`，工作区含他人未提交改动）
- 阶段：T1 定向只读取证 + T2 行为刻画（Oracle 钉死）；T3 实现等硬前置/契约/Target 齐备；T4 未交审查
- Owner：Card；SIM-043；writer_units 为空（`LEGACY_ACTIVE`）
- 后端：本次只读；Target `card/carrier/privilege/` 无实现
- 平台/环境：Linux x86_64 / glibc / WSL，无产品树、无真机

## 零、结论速览

- **T1 完成**：2 个 legacy_source 函数（`IccOperatorPrivilegeController::HasOperatorPrivileges` 两重载）+ 关联 `IccOperatorRule`/`LogicalStateMachine` 的调用链、校验次序、返回与 out、TLV 解析、规则顺序、匹配语义、卡态门 SOURCE_CONFIRMED。
- **T2 完成（本卡范围）**：纯逻辑片（TLV 标签/解析、匹配规则、默认重载硬编码身份）字节级 Oracle 已钉死；异步逻辑通道/RIL 往返无 Target、无 Host 场景。
- **T3 阻塞**：硬前置 P2.4-T02、P5.1-T02 未实现；Target `card/carrier/privilege/` 无实现；共享接口「P5.1 通道契约」未冻结。
- 本卡未写生产代码、未写测试源、未触碰共享文件，无 in-scope 代码 Diff。

## 一、调用链与匹配（SOURCE_CONFIRMED，只读）

### 公开入口

`SimAccountManager::HasOperatorPrivileges`（sim_account_manager.cpp:114）→ 若有 `privilegeController_` 直接委托；否则创建 `IccOperatorPrivilegeController` + `Init(slotId)` + `HasOperatorPrivileges`。

### 两个重载（legacy_source）

1. `HasOperatorPrivileges(bool &hasOperatorPrivileges)`（icc_operator_privilege_controller.cpp:198）：硬编码 `certHash="ABCD92CBB156B280FA4E1429A6ECEEB6E5C1BFE4"`、`packageName="com.ohos.openharmony"`，委托给完整重载。
2. `HasOperatorPrivileges(const std::string_view &certHash, const std::string_view &packageName, bool &hasOperatorPrivileges)`（:205）：
   - `RETRY_TIMES=1` 循环（**仅一次**）：`state_->SuccessLoaded()`；未加载且 `IsTimeOut()` → `ProcessSimStateChanged()` 重载；
   - `!state_->IsSimAvailable()` → `hasOperatorPrivileges=false` + `TELEPHONY_ERR_NO_SIM_CARD`；
   - `rules_.empty()` → 跳过匹配，`hasOperatorPrivileges=false` + `TELEPHONY_ERR_SUCCESS`；
   - 否则 `Strip(certHash)`/`Strip(packageName)`，遍历 `rules_`，`rule.Matche(hash, package)` 首个命中 → `true` + `SUCCESS`；
   - 无命中 → `false` + `SUCCESS`。

### 规则加载（逻辑通道）

`Init` → `ProcessSimStateChanged`（`UNKNOWN/NOT_READY/NOT_PRESENT` → `SetSimAvailable(false)` + `rules_.clear()`；`LOADED/READY` → `SetSimAvailable(true)` + `OpenChannel`）。`OpenChannel` → `SimOpenLogicalChannel(slotId, ARAM_AID, P2=0x40)` → `ProcessOpenLogicalChannelDone` → `SimTransmitApduLogicalChannel`（CLA=0x80, INS=0xCA GET DATA, P1=0xFF, P2=0x40/0x60 扩展）→ `ProcessTransmitLogicalChannelDone` 累积 `currData`，`IsOneTlvCompleted` 不满足继续读扩展数据，满足则 `IccOperatorRule::CreateFromTLV(currData, rules_)` → `SimCloseLogicalChannel`。

### TLV 解析与匹配规则（IccOperatorRule）

| 项 | 值/语义 |
| --- | --- |
| `TAG_ALL_RULE` | `"FF40"`（必须为 hexStr 前缀，否则 false） |
| `TAG_RULE` / `TAG_CERT_PKG` / `TAG_CERTIFICATE` / `TAG_PACKAGE` / `TAG_LIMITS` / `TAG_LIMIT` | `"E2"`/`"E1"`/`"C1"`/`"CA"`/`"E3"`/`"DB"` |
| `CreateFromTLV` | 清空 result；`TAG_ALL_RULE` 前缀不匹配 → false；读 len；循环 `DecodeTLVTagRule` 直到 `totalLen >= len` 或末尾；解析失败 break（**已解析部分保留**） |
| `DecodeTLVTagCertPkg` | `"E1"` 前缀；读 refDoLen；循环 `parseSimpleTLV`（`C1`→certificate、`CA`→packageName）；返回 `hasCertificate` |
| `DecodeTLVTagLimits` | `"E3"` 前缀；读 arDoLen；循环 `parseSimpleTLV`（`DB`→accessLimit）；返回 `isReadTagPermArDo` |
| `Matche(certHash, packageName)` | `certificate_ == certHash`；`packageName_.empty()` → 只比证书（**包名通配**）；否则 `&& packageName_ == packageName` |

## 二、纯逻辑片 Oracle（字节级，供 T3 固化 Golden）

| 域 | 输入 | 期望 |
| --- | --- | --- |
| 默认重载（controller.cpp:200-201） | `HasOperatorPrivileges(bool&)` | certHash=`ABCD92CBB156B280FA4E1429A6ECEEB6E5C1BFE4`、packageName=`com.ohos.openharmony` |
| `RETRY_TIMES`（:209） | — | `1`（循环只跑一次） |
| 无卡（:220-227） | `!IsSimAvailable()` | `false` + `TELEPHONY_ERR_NO_SIM_CARD` |
| 空规则（:229/240-242） | `rules_.empty()` | `false` + `TELEPHONY_ERR_SUCCESS` |
| 匹配成功（:233-237） | 首个 `rule.Matche` | `true` + `SUCCESS`（**first-match-wins**） |
| 无命中（:240-242） | 全部不匹配 | `false` + `SUCCESS` |
| `Matche` 空包名（icc_operator_rule.cpp:308-310） | `packageName_.empty()` | 只比 `certificate_ == certHash`（包名通配） |
| `CreateFromTLV` 坏前缀（:103-110） | hexStr 非 `"FF40"` 开头 | `false` |
| `DecodeTLVTagRule` 解析失败（:234-241） | CertPkg/Limits 解析失败 | `false`（该条规则丢弃，已解析规则保留） |
| `ARAM_AID`（controller.cpp:29） | — | `"A00000015141434C00"` |
| APDU（controller.cpp:30-35） | CLA/INS/P1/P2/P2_EXT/P3 | `0x80`/`0xCA`/`0xFF`/`0x40`/`0x60`/`0x00` |
| 超时（controller.cpp:87-89） | CALL_TIMEOUT/TRANSMIT_TIMEOUT/TIME_SLICE | `5s`/`15s`/`100ms` |
| `IsOneTlvCompleted`（:63-71） | size < 6 → false；`size >= 2*len+6` | 判断 TLV 是否完整 |

## 三、本卡新增 DECISION_REQUIRED 待裁决清单（T3 前置确认输入）

每条含「两侧来源 + SHA + 复现条件」。

- **DR-1（RETRY_TIMES=1 无实际重试）**：`for (i=0; i<1; ++i)` 仅一次迭代；超时后调 `ProcessSimStateChanged()` 重载（非计次重试），`SuccessLoaded` 阻塞等待。两侧：icc_operator_privilege_controller.cpp:209-219。SHA：工作 HEAD `e171313a945cc386a5dba141de51bbd620348d47`。复现：逻辑通道未加载且超时。裁决：是否保留「RETRY_TIMES=1 名义重试实际一次」语义。

- **DR-2（空规则返回 SUCCESS 而非错误）**：`rules_.empty()` → `false` + `TELEPHONY_ERR_SUCCESS`（与无卡 `NO_SIM_CARD` 区分）。两侧：controller.cpp:220-242。SHA：工作 HEAD。复现：卡 READY 但无 ARA-M 规则（空 TLV/无规则）。裁决：空规则 vs 无卡的可观察差异是否保留（acceptance「权限输出」）。

- **DR-3（规则顺序 first-match-wins）**：`HasOperatorPrivileges` 遍历 `rules_` 首个 `Matche` 命中即返回（`return`），后序规则不再评估。两侧：controller.cpp:232-238 vs `CreateFromTLV` 的 TLV 解析顺序。SHA：工作 HEAD。复现：多条规则命中同一证书/包名。裁决：规则顺序语义是否保留（acceptance「规则顺序」）。

- **DR-4（Matche 空包名通配）**：`packageName_.empty()` → 只比证书哈希（包名通配）；非空才 `&&` 包名。两侧：icc_operator_rule.cpp:305-312。SHA：工作 HEAD。复现：规则仅含证书无包名。裁决：空包名通配语义是否保留（acceptance「身份」）。

- **DR-5（默认重载硬编码身份）**：`HasOperatorPrivileges(bool&)` 硬编码 certHash 与 packageName（安全上下文），完整重载才是规则入口。两侧：controller.cpp:198-203。SHA：工作 HEAD。复现：调用默认重载。裁决：是否保留默认重载的硬编码身份（behavior_contracts「保留调用者权限判断位置和安全上下文」）。

- **DR-6（空/坏 TLV 语义）**：`CreateFromTLV` 非 `FF40` 前缀 → false；`DecodeTLVTagRule` 某条解析失败 → `break`（已解析规则保留，坏规则丢弃）；`readOneByte` 越界/非法 hex → false。两侧：icc_operator_rule.cpp:103-131/214-243。SHA：工作 HEAD。复现：喂空/坏/截断 TLV。裁决：空/坏 TLV 语义是否保留（acceptance「空/坏 TLV」）。

- **DR-7（卡态门）**：`ProcessSimStateChanged` 仅 `LOADED/READY` 置 `SetSimAvailable(true)` + `OpenChannel`；`UNKNOWN/NOT_READY/NOT_PRESENT` 置 false + `rules_.clear()`。两侧：controller.cpp:270-295。SHA：工作 HEAD。复现：卡态切换序列。裁决：卡态门语义是否保留。

- **DR-8（会话通道契约未冻结）**：`OpenChannel`/`Transmit`/`Close` 走 RIL 逻辑通道（ARAM_AID），与 P5.1（eSIM）共享通道契约。两侧：controller.cpp:297-402 vs shared_interface「与 P5.1 先冻结通道契约和资源键」。SHA：工作 HEAD。复现：—。裁决：通道契约冻结前本卡 T3 依赖 P5.1-T02。

## 四、既有测试覆盖

- **multisim Host 框架**：无 ARA-M/特权规则场景；`card/carrier/privilege/` 不存在。
- **OHOS 原生 unittest 树**：`HasOperatorPrivileges` 相关无专项单测（`sim_account_manager` 相关仅有零散错误分支）。
- 缺口：TLV 解析（空/坏/截断）、规则顺序 first-match、空包名通配、卡态门、逻辑通道往返均无 Host/单元测试。

## 五、验证结果与命令

| 项 | 结果 | 证据/命令 |
| --- | --- | --- |
| 仓库身份 | `main` @ `e171313a945cc386a5dba141de51bbd620348d47`，工作区含他人未提交改动 | `git rev-parse HEAD` / `git status --porcelain` |
| ARA-M Host 场景 | 无（`card/carrier/privilege/` 不存在） | `find card/` |
| 精确 run/回归 | NOT_RUN（无 Target） | — |
| 产品门禁（真通道与权限/证书） | NOT_RUN（无产品树/真机） | — |
| ASan/TSan/静态检查 | NOT_RUN（本卡无 C++ 改动） | — |
| 本卡代码 Diff | 无（未写生产/测试代码、未触共享文件） | — |

`TEST=telephony_core_service/services/multisim/test`。本轮未执行 `admission`/`target_full`/`guard`/`integrity`（属 T3 验证门禁，本卡无 C++ 变更）。
