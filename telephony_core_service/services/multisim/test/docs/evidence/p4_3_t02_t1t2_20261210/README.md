# P4.3-T02 T1/T2 只读取证与行为刻画（主动事件和 SessionEnd）

- 实际输入 SHA：`e171313a945cc386a5dba141de51bbd620348d47`（`main`，工作区含他人未提交改动）
- 阶段：T1 定向只读取证 + T2 行为刻画（Oracle 钉死）；T3 实现等硬前置/契约/Target 齐备；T4 未交审查
- Owner：Card；SIM-039/SIM-040；writer_units 为空（`LEGACY_ACTIVE`）
- 后端：本次只读；multisim Host 框架无 STK 场景，无 Target 实现可跑
- 平台/环境：Linux x86_64 / glibc / WSL，无产品树、无真机

## 零、范围与任务关联（SOURCE_CONFIRMED）

**本卡 `legacy_source` 与 P4.3-T01 完全相同（同一 6 个函数）**。

- P4.3-T01（Envelope、Terminal Response、Call Setup）：`acceptance_assertions = 槽位、卡态、失败返回与 RIL 顺序`，聚焦**命令发送侧**。
- 本卡 P4.3-T02（主动事件和 SessionEnd）：`acceptance_assertions = 订阅/注销、换卡和迟到事件，验证 STK/EXT 输出`，聚焦**订阅/事件发布/换卡/迟到事件侧**。

命令发送侧表征见 [P4.3-T01 证据](../p4_3_t01_t1t2_20261210/README.md)；本卡在其上补齐**订阅/事件输出侧**字节级刻画。两卡 DECISION_REQUIRED 存在重叠，本卡以事件/订阅视角重列并标注重叠关系。

## 一、订阅/注销（SOURCE_CONFIRMED，只读）

`StkController::Init`（stk_controller.cpp:71）：`InitStkBundleName()` → `RegisterEvents()` → EXT `initBip_` → `InitListener()`。

`RegisterEvents`（231）：
1. `Lifecycle()->GetState()!=Running` → **早退（不订阅）**；
2. `telRilManager_.lock()` null → 早退；`simStateManager_.lock()` null → 早退；
3. `simStateManager->RegisterCoreNotify(shared_from_this(), RADIO_SIM_STATE_CHANGE)`；
4. `telRilManager->RegisterCoreNotify(slotId_, ...)` × 7：`RADIO_STK_SESSION_END`、`RADIO_STK_PROACTIVE_COMMAND`、`RADIO_STK_ALPHA_NOTIFY`、`RADIO_STK_EVENT_NOTIFY`、`RADIO_STK_CALL_SETUP`、`RADIO_ICC_REFRESH`、`RADIO_STATE_CHANGED`。

`UnRegisterEvents`（254）：无 Lifecycle 守卫，锁 null → 早退；对应反注册上述 8 个通知（`SIM_STATE_CHANGE` + 7 RIL）。

`InitListener`（97）/`SubscribeBundleScanFinished`（149）/`UnSubscribeListeners`（81）：
- `InitListener` 经 SAM 订阅 `COMMON_EVENT_SERVICE_ID`（`SystemAbilityStatusChangeListener`）；`OnAddSystemAbility` → `SubscribeBundleScanFinished`；`OnRemoveSystemAbility` → `UnSubscribeListeners`。
- `SubscribeBundleScanFinished` 去重（`bundleScanFinishedSubscriber_ != nullptr` → 早退），经 `CoreManagerInner` 注册 `BUNDLE_SCAN_FINISHED` + `SET_PRIMARY_SLOT_STATUS`。

生命周期不对称（SOURCE_CONFIRMED）：
- `StkManager::~StkManager`（stk_manager.cpp:30）只调 `stkController_->UnRegisterEvents()`，**不 `StopEvents`**；
- `StkManager::Shutdown`（stk_manager.cpp:98）`StopEvents` → `UnRegisterEvents` → reset；
- `StkController::~StkController`（stk_controller.cpp:66）只 `UnSubscribeListeners()`（CES/SA 清理，不含 RIL 通知反注册）。

## 二、换卡/卡态转换（SOURCE_CONFIRMED）

`OnIccStateChanged`（344）：`simStateManager_` null → 早退；`newState = GetSimIccStatus()>ABSENT(0) ? PRESENT(1) : ABSENT(0)`；`oldState=iccCardState_`（初值 0=ABSENT），`iccCardState_=newState`：
- **PRESENT→ABSENT**：发布 `COMMON_EVENT_STK_CARD_STATE_CHANGED`（`slotId`、`cardStatus=iccCardState_`）。
- **ABSENT→PRESENT**：`SendStkIsReady()`（发 `RADIO_STK_IS_READY` RIL 命令 + `isStkRunning_=true`）。
- 重复 ABSENT→ABSENT / PRESENT→PRESENT：no-op（首帧/重复语义）。

`OnRadioStateChanged`（745）：`CORE_SERVICE_POWER_NOT_AVAILABLE(-1)` → `iccCardState_=ABSENT`（**不发布**，仅静默改状态）。

`OnIccRefresh`（538）：发布 `COMMON_EVENT_STK_CARD_STATE_CHANGED`（`slotId`、`cardStatus=PRESENT(1)`、`refreshResult`：null → `REFRESH_RESULT_FILE_UPDATE(0)`，否则事件携带值）。

## 三、迟到事件与 STK/EXT 输出（SOURCE_CONFIRMED）

- `OnSendRilSessionEnd`（373）：发布 `COMMON_EVENT_STK_SESSION_END`（`slotId`）——**无会话/请求身份关联、无去重**，任何迟到 SessionEnd 事件都原样发布。
- `OnSendRilProactiveCommand`（427）：`stkData` null → 早退；`HandleStkBipCmd`（BIP 命令经 EXT `sendEvent_`，返回值忽略）；ESIM `ChecIsVerifyBindCommand` 分支（卡存在时 `EsimController::ProcessCommandMessage` + 延迟 25s `CLOSE_CA_ESIM_EVENT`，直接 return 不发布）；否则发布 `COMMON_EVENT_STK_COMMAND`（`slotId`+`msgCmd`）。
  - 发布失败（`PublishStkEvent` false）→ 入 `retryWantQueue_` + `remainTryCount_=10` + 延迟 3000ms `RETRY_SEND_RIL_PROACTIVE_COMMAND`。
  - `retryWantQueue_` 非空时新命令直接 enqueue（跳过发布）。
- `RetrySendRilProactiveCommand`（474）：队列空 → return；`remainTryCount_--`；`>0` 时发布失败继续延迟重试，成功 pop 并续队列；`==0` 停止（`stop retry`，队列头部**保留不 pop**）。
- `OnReceiveBms`（181）：`retryWantQueue_` 非空且 `!isProactiveCommandSucc` → 若 `remainTryCount_==0` 则重置为 10 并延迟补发，否则仅重置为 10。
- `OnSendRilAlphaNotify`（504）/`OnSendRilEventNotify`（521）：分别发布 `COMMON_EVENT_STK_ALPHA_IDENTIFIER`（`alphaString`）与 `COMMON_EVENT_STK_COMMAND`（`msgCmd`）。
- `PublishStkEvent`（557）：`stkBundleName_.empty()` → false；`!CheckIsSystemApp(stkBundleName_)` → false；否则 `AbilityManagerClient::StartExtensionAbility(..., ExtensionAbilityType::SERVICE)` 返回 `ret==0`。
- `CheckIsSystemApp`（575）：`GetBundleMgr` null → false；`iface_cast<IBundleMgr>` null → false；`GetBundleInfo` 失败仅记日志，返回 `info.applicationInfo.isSystemApp`（默认 false）。
- `ProcessEvent`（276）分发表与 no-op 分支见 [P4.3-T01 证据](../p4_3_t01_t1t2_20261210/README.md)。

## 四、事件侧字节级 Oracle（供 T3 固化 Golden）

| 域 | 输入 | 期望 |
| --- | --- | --- |
| 订阅集合（controller.cpp:244-251） | RegisterEvents 成功 | SIM_STATE_CHANGE + 7 RIL STK 通知 |
| 订阅早退（controller.cpp:233） | `Lifecycle()!=Running` | 不订阅 |
| 反注册（controller.cpp:266-273） | UnRegisterEvents | 对应 8 通知反注册 |
| 换卡 PRESENT→ABSENT（controller.cpp:360） | 卡态 | 发布 `STK_CARD_STATE_CHANGED`(slotId,cardStatus=0) |
| 换卡 ABSENT→PRESENT（controller.cpp:368） | 卡态 | `SendStkIsReady` + `isStkRunning_=true` |
| 重复卡态（controller.cpp:360/368 不命中） | ABSENT→ABSENT / PRESENT→PRESENT | no-op |
| 掉电（controller.cpp:754） | `radioState==-1` | `iccCardState_=ABSENT` 不发布 |
| SessionEnd（controller.cpp:375） | 任意 | 发布 `STK_SESSION_END`(slotId)，无去重 |
| ICC Refresh（controller.cpp:547-551） | refreshResult null / 值 | 发布 `STK_CARD_STATE_CHANGED`(cardStatus=1,refreshResult=0/值) |
| 主动命令发布（controller.cpp:451-469） | 发布失败 | 入 retry 队列 + remainTryCount=10 + 延迟 3000ms |
| 主动命令队列非空（controller.cpp:456） | 新命令 | 直接 enqueue 跳过发布 |
| BMS 触发补重试（controller.cpp:183-192） | 队列非空 && !isProactiveCommandSucc | remainTryCount==0 → 重置 10 + 延迟补发 |
| PublishStkEvent（controller.cpp:557-572） | bundle 空 / 非系统 App / SAM 失败 | false / false / `StartExtensionAbility ret==0` |
| `MAX_RETRY_COUNT`/`DELAY_TIME`（controller.cpp:46-47） | 重试 | `10` / `3000ms` |
| `REFRESH_RESULT_FILE_UPDATE`（controller.cpp:48） | — | `0` |
| `CLOSE_ESIM_CA_DELAY_TIME`（controller.cpp:57） | — | `25*1000ms` |

发布动作：`COMMON_EVENT_STK_CARD_STATE_CHANGED`/`COMMON_EVENT_STK_SESSION_END`/`COMMON_EVENT_STK_COMMAND`/`COMMON_EVENT_STK_ALPHA_IDENTIFIER`；载荷键 `slotId`/`cardStatus`/`msgCmd`/`alphaString`/`refreshResult`（controller.cpp:49-53）。

## 五、本卡新增 DECISION_REQUIRED 待裁决清单（事件/订阅视角）

每条含「两侧来源 + SHA + 复现条件」；与 P4.3-T01 重叠项已标注。

- **DR-1（订阅/注销生命周期不对称）**：`RegisterEvents` 有 `Lifecycle()!=Running` 早退守卫，`UnRegisterEvents` 无；`~StkManager` 只 `UnRegisterEvents` 不 `StopEvents`，`Shutdown` 才 `StopEvents+UnRegisterEvents`；`~StkController` 只 `UnSubscribeListeners`（CES/SA）不反注册 RIL。两侧：stk_controller.cpp:231-274 vs stk_manager.cpp:30/98。SHA：工作 HEAD `e171313a945cc386a5dba141de51bbd620348d47`。复现：在 Running 前/后 Init 与析构。裁决：订阅/注销/Stop 顺序是否逐字节保留（acceptance「订阅/注销」）。

- **DR-2（换卡首帧/重复语义）**：`iccCardState_` 初值 0（ABSENT），ABSENT→PRESENT 发 `SendStkIsReady`（首帧），PRESENT→ABSENT 发布，重复态 no-op；`OnRadioStateChanged` 掉电置 ABSENT 不发布。两侧：controller.cpp:344-371/745-759。SHA：工作 HEAD。复现：模拟卡态序列与掉电。裁决：首帧/重复/掉电发布语义是否逐字节保留（acceptance「换卡」）。

- **DR-3（迟到事件无会话关联/去重）**：`OnSendRilSessionEnd`/`OnSendRilProactiveCommand`/`OnSendRilAlphaNotify`/`OnSendRilEventNotify` 对事件无请求身份/代次/去重，迟到/重复事件均原样发布。两侧：controller.cpp:373-381/427-536 vs `telephony_core_service/AGENTS.md` §5.1 迟到结果只结清原责任。SHA：工作 HEAD。复现：换卡后投递旧槽 SessionEnd/ProactiveCommand。裁决：Target 是否引入会话/代次隔离（acceptance「迟到事件」）。

- **DR-4（主动命令重试队列语义）**：发布失败入 `retryWantQueue_` + 10 次 + 3000ms；`RetrySendRilProactiveCommand` 耗尽后 `stop retry` **不 pop 队头**（保留）；`OnReceiveBms` 条件补发。两侧：controller.cpp:427-502/181-193。SHA：工作 HEAD。复现：反复发布失败观察队列/重试/队头保留。裁决：重试队列语义是否逐字节保留。

- **DR-5（PublishStkEvent 前置条件与权限）**：`stkBundleName_` 空 → 不发布；`!CheckIsSystemApp` → 不发布；`CheckIsSystemApp` 依赖 SAM/BundleMgr，`GetBundleInfo` 失败时 `isSystemApp` 保持默认 false。两侧：controller.cpp:557-596。SHA：工作 HEAD。复现：bundle 名空/非系统 App/SAM 不可用。裁决：发布前置条件是否保留（acceptance「验证 STK/EXT 输出」）。

- **DR-6（OnIccRefresh 发布载荷）**：`OnIccRefresh` 固定发布 `cardStatus=PRESENT(1)`，`refreshResult` null → 默认 0。两侧：controller.cpp:538-555。SHA：工作 HEAD。复现：post RADIO_ICC_REFRESH（null/带值）。裁决：载荷是否逐字节保留。

- **DR-7（no-op 事件分支）**：**重叠 P4.3-T01 DR-8**。`RADIO_STK_CALL_SETUP`/`RADIO_STK_IS_READY` 在 ProcessEvent 仅记日志。裁决：no-op 分支是否保留。

## 六、既有测试覆盖

- **multisim Host 框架**：无 STK 业务场景（`card/stk/` 目录不存在；`cases/internal/primary_initialization_test.cpp:37` 仅断言 `SimStkIsReady` 不被调用）。
- **OHOS 原生 unittest 树**（非 `test.py` 框架，本轮 NOT_RUN，需产品树/设备）：
  - `tel_stk_controller_test.cpp`：`InitStkBundleName` + TelephonyExtWrapper 各桩，**未覆盖**订阅/换卡/迟到事件/发布/重试队列。
  - `core_service_test.cpp:647/660/673`、`zero_branch_test.cpp:731/776`：命令入口错误分支。
  - **缺口**：RegisterEvents/UnRegisterEvents 订阅集合、OnIccStateChanged 换卡发布、OnSendRilSessionEnd 发布、迟到事件、OnSendRilProactiveCommand 重试队列、PublishStkEvent 权限分支均无 Host/单元测试。

## 七、验证结果与命令

| 项 | 结果 | 证据/命令 |
| --- | --- | --- |
| 仓库身份 | `main` @ `e171313a945cc386a5dba141de51bbd620348d47`，工作区含他人未提交改动 | `git rev-parse HEAD` / `git status --porcelain` |
| Host STK 场景查询 | 无 STK 业务场景 | `grep -rniE 'stk|Envelope|TerminalResponse|CallSetup' cases/ card/` |
| 既有 OHOS HWTEST | NOT_RUN（需产品树/设备；本卡事件/订阅路径无覆盖） | 见「六」 |
| 精确 run/回归 | NOT_RUN（无 Target 实现、无已注册场景） | — |
| 产品门禁（STK/EXT、原通知） | NOT_RUN（无产品树/真机） | — |
| ASan/TSan/静态检查 | NOT_RUN（本卡无 C++ 改动） | — |
| 本卡代码 Diff | 无（未写生产/测试代码、未触共享文件） | — |

`TEST=telephony_core_service/services/multisim/test`。本轮未执行 `admission`/`target_full`/`guard`/`integrity`（属 T3 验证门禁，本卡无 C++ 变更）。
