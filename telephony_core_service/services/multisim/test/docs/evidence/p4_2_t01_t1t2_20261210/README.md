# P4.2-T01 T1/T2 只读取证与行为刻画（SIM 短信存储增删改读）

- 实际输入 SHA：`e171313a945cc386a5dba141de51bbd620348d47`（`main`，工作区含他人未提交改动）
- 阶段：T1 定向只读取证 + T2 行为刻画（Oracle 钉死）；T3 实现等硬前置/契约/Target 齐备；T4 未交审查
- Owner：Card；SIM-036；writer_units 为空（`LEGACY_ACTIVE`）
- 后端：本次只读；multisim Host 框架无卡内 SMS 场景，无 Target 实现可跑
- 平台/环境：Linux x86_64 / glibc / WSL，无产品树、无真机

## 零、结论速览

- **T1 完成**：6 个 legacy_source 函数的公开调用链、校验次序、返回与 out、部分效果、超时、CDMA/GSM 分路、迟到回包、关闭与跨槽并发语义已 SOURCE_CONFIRMED（部分 TEST_CONFIRMED）。
- **T2 完成（本卡范围）**：纯逻辑片（Manager 空 Controller 映射、Controller 空 RIL 映射、`IsCdmaCardType`、状态/事件枚举、EF 常量、超时常量、GSM/CDMA 参数构造、`ProcessLoadDone` 消息形状）字节级 Oracle 已钉死，供 T3 固化 Golden；异步 RIL/EF 往返无 Target 实现、无 Host 夹具，NOT_RUN。
- **T3 阻塞**：硬前置 P2.5-T02、P2.6-T01 均 `T3=AWAIT`（已 T1/T2 取证但未实现）；Target `card/sms_storage/` 无实现。
- 本卡未写生产代码、未写测试源、未触碰共享文件（sources.gni/BUILD.gn/backend_capabilities.json 等），无 in-scope 代码 Diff。

## 一、Legacy 调用链（SOURCE_CONFIRMED，只读）

公开入口链：`CoreManagerInner`（frameworks/native/src/core_manager_inner.cpp:1944/1953/1962/1972，`simManager_==nullptr` → `LOCAL_PTR_NULL`/空 vector）→ `SimManager`（services/sim/src/sim_manager.cpp:1208/1218/1228/1238，`TelLifecycle::Lease Business/Read` + `!IsValidSlotId||simSmsManager_[slotId]==nullptr` → `SLOTID_INVALID`/空 vector）→ `SimSmsManager` → `SimSmsController`。

### SimSmsManager（sim_sms_manager.cpp）

| 函数 | 行 | 空 Controller 时 |
| --- | --- | --- |
| `AddSmsToIcc(status,pdu,smsc)` | 65 | `TELEPHONY_ERR_LOCAL_PTR_NULL` |
| `UpdateSmsIcc(index,status,pduData,smsc)` | 77 | `TELEPHONY_ERR_LOCAL_PTR_NULL` |
| `DelSmsIcc(index)` | 89 | `TELEPHONY_ERR_LOCAL_PTR_NULL` |
| `ObtainAllSmsOfIcc()` | 101 | 返回空 `std::vector<std::string>` |

有 Controller 时直接委托。`Init(slotId)`（32–63）幂等（`STATE_RUNNING` 早退），`telRilManager_`/`simFileManager_` 为 null 时早退且**不**创建 Controller；否则 `smsController_ = make_shared<SimSmsController>(stateManager_)` + `SetRilAndFileManager` + `Init(slotId)`。`Shutdown`（116–119）`StopEvents` + reset 成员。

### SimSmsController（sim_sms_controller.cpp）

- `ProcessEvent`（30）：null event 早退；`SIM_SMS_GET_COMPLETED(1)`→`ProcessLoadDone`、`UPDATE(2)`/`WRITE(3)`/`DELETE(4)`→对应 Done；未知 id 静默忽略。
- `AddSmsToIcc(status,pdu,smsc)`（197）：`lock(mtx_)`（**static 全局锁**）→ `isCDMA=IsCdmaCardType()` → `responseReady_=false` → `telRilManager_==nullptr` → `CORE_ERR_SIM_CARD_UPDATE_FAILED`；GSM `AddSimMessage(slotId_, {0,status,smsc,pdu})` / CDMA `AddCdmaSimMessage(slotId_, status, pdu)`（**无 smsc**）；等 1s；`responseReady_ ? SUCCESS : CORE_ERR_SIM_CARD_UPDATE_FAILED`。
- `UpdateSmsIcc(index,status,pduData,smsc)`（134）：同构；GSM `{index,status,smsc,pduData}` / CDMA `{index,status,pduData}`。
- `DelSmsIcc(index)`（166）：同构；GSM `DelSimMessage(slotId_,index)` / CDMA `DelCdmaSimMessage(slotId_,index)`。
- `ObtainAllSmsOfIcc()`（233）：`lock(mtx_)` → `fileManager_==nullptr` → **清 `smsList_`** 返回空；`fileController==nullptr` → **清 `smsList_`** 返回空；否则 `loadDone_=false` → `BuildCallerInfo(SIM_SMS_GET_COMPLETED)` → `fileController->ObtainAllLinearFixedFile(ELEMENTARY_FILE_SMS, event)`（icc_file_controller.cpp:405 → RIL `GetSimIO` GET_RESPONSE，再按记录数逐条 READ_RECORD）→ 等 10s → 返回 `smsList_`（**不清，超时返回旧值**）。
- `ProcessLoadDone`（57–84）：`GetUniqueObject<ControllerToFileMsg>` 非空且 `exception!=null` → **清 `smsList_`**；否则 `GetSharedObject<MultiRecordResult>` 非空且 `exception==null` → `smsList_.assign(fileResults)`；`exception!=null` → 不清不赋（陈旧保留）；最后 `loadDone_=true` + `notify_all`。
- `ProcessUpdateDone/WriteDone/DeleteDone`（86/102/118）：先 `responseReady_=true`；仅当 `GetSharedObject<RadioResponseInfo>()` 非空且 `error!=NONE` 才 `responseReady_=false`；最后 `notify_all`。
- `IsCdmaCardType()`（288）：`stateManager_==nullptr` → false；`GetCardType()==CardType::SINGLE_MODE_RUIM_CARD(30)` → true；其它卡型（SIM/USIM/ISIM/双模）→ false。

## 二、纯逻辑片 Oracle（字节级，供 T3 固化 Golden）

| 域 | 输入 | 期望 |
| --- | --- | --- |
| Manager 空 Controller 映射（manager.cpp:65/77/89/101） | Add/Update/Del / Obtain | `TELEPHONY_ERR_LOCAL_PTR_NULL` / 空 vector |
| Controller 空 RIL 映射（controller.cpp:140/172/203） | Add/Update/Del | `CORE_ERR_SIM_CARD_UPDATE_FAILED` |
| `IsCdmaCardType`（controller.cpp:288） | null stateManager / `SINGLE_MODE_RUIM_CARD(30)` / 其它卡型 | `false` / `true` / `false` |
| 状态枚举（sim_sms_controller.h:25） | `SIM_SMS_STATE_DELETE/READ/UNREAD/SENT/UNSENT` | `0/1/3/5/7` |
| 事件枚举（sim_sms_controller.h:33） | `SIM_SMS_GET/UPDATE/WRITE/DELETE_COMPLETED` | `1/2/3/4` |
| EF 常量（sim_constant.h:148） | `ELEMENTARY_FILE_SMS` | `0x6F3C` |
| 超时（controller.cpp:23–24） | 写/改/删 / 读 | `1s` / `10s` |
| GSM 写参数（controller.cpp:208） | `AddSmsToIcc` | `SimMessageParam{0, status, smsc, pdu}`（gsmIndex=0） |
| GSM 改参数（controller.cpp:145） | `UpdateSmsIcc` | `SimMessageParam{index, status, smsc, pduData}` |
| CDMA 写参数（controller.cpp:211） | `AddSmsToIcc` | `AddCdmaSimMessage(slotId, status, pdu)`（**无 smsc**） |
| CDMA 改参数（controller.cpp:149） | `UpdateSmsIcc` | `CdmaSimMessageParam{index, status, pduData}`（无 smsc） |
| 读结果消息形状（controller.cpp:64/72） | `ControllerToFileMsg`（unique，exception） / `MultiRecordResult`（shared，无 exception） | 清 `smsList_` / `smsList_.assign(fileResults)` |

消息结构：`SimMessageParam{gsmIndex,status,smscPdu,pdu}`（telephony_types.h:502）、`CdmaSimMessageParam{cdmaIndex,status,pdu}`（telephony_types.h:466，**无 smsc 字段**）、`MultiRecordResult{fileResults,resultLength,exception}`（sim_data_type.h:107）、`ControllerToFileMsg`（sim_data_type.h:63，继承 `FileToControllerMsg`+`IccFileData`）。读成功路径 `SendMultiRecordResult`（icc_file_controller.cpp:585）从不设置 `exception`；读错误路径经 `SendResponse/ProcessErrorResponse`（icc_file_controller.cpp:539/781）发 `ControllerToFileMsg` 且带 `exception`。

## 三、并发 / 迟到 / 关闭 / 邻槽（SOURCE_CONFIRMED）

- **全局 static 锁**：`SimSmsController::mtx_` 为 `static std::mutex`（sim_sms_controller.h:64、controller.cpp:22），**所有槽共享一把锁**，跨槽串行全部 SMS 操作（非 per-slot）。设计历史锚点 e40 已注明「本类仍有 std::mutex，非整仓 FFRT 全量迁移」。
- **迟到回包**：Add/Update/Del 的完成事件只置 `responseReady_` + `notify_all`，**无请求身份/代次关联**；超时（1s）返回 `CORE_ERR_SIM_CARD_UPDATE_FAILED` 后，迟到事件仍会置 `responseReady_=true`，可能污染下一次操作的等待谓词（下一次操作开头 `responseReady_=false` 部分抵消，但读路径 `loadDone_` 在 `fileController` 存在时才重置，见 DR-3）。
- **读陈旧返回**：`ObtainAllSmsOfIcc` 不预先清 `smsList_`（只在 null 分支清）；超时/错误分支返回旧 `smsList_`，成功分支 assign 覆盖。
- **邻槽**：每槽独立 `SimSmsManager`/`SimSmsController` 实例（`SimManager::simSmsManager_[slotId]`），但操作仍被全局 static 锁串行；`slotId_` 仅用于 RIL 路由。
- **关闭**：`SimSmsManager::Shutdown`（manager.cpp:116）`smsController_->StopEvents()` → reset 各 shared_ptr。Controller 自身未暴露独立 Shutdown（由 Manager 触发 StopEvents）。

## 四、既有测试覆盖

- **multisim Host 框架**：`cases/` 无卡内 SMS 场景（仅 `role_assignment` 的默认 SMS 角色分配用例，如 `AF2VoiceSms.*`，属 P3.5 非本卡）。已注册 Both 场景为空。
- **OHOS 原生 unittest 树**（非 `test.py` 框架，本轮 NOT_RUN，需产品树/设备）：
  - `zero_branch_test_sim_ril.cpp:1260` `Telephony_SimSmsManager`：Init 空 RIL/空 FileManager 早退；`smsController_==nullptr` 时 Add/Update/Del 返回 `LOCAL_PTR_NULL`、Obtain 返回空（TEST_CONFIRMED 本卡行为契约）。
  - `zero_branch_test_sim_ril.cpp:1288` `Telephony_SimSmsController_002`：null event 分支不置 `loadDone_`；`IsCdmaCardType`（RUIM→true）。
  - `sim_gtest/sim_sms_controller_gtest.cpp`：`ProcessEvent` 四事件分发（裸事件置 `loadDone_`/`responseReady_=true`）、`SetRilAndFileManager(nullptr,nullptr)`、`IsCdmaCardType` 三态、`ObtainAllSmsOfIcc` 空/非空 fileManager 分支。
  - `zero_branch_test.cpp:734/807/810/811`、`:1278-1286`：CoreManagerInner/SimManager 错误分支（`LOCAL_PTR_NULL`/空 vector）。
  - `core_service_native_branch_test.cpp:554-557`：`slotId=-1` → `TELEPHONY_ERR_SLOTID_INVALID`、`ObtainAllSmsOfIcc(-1).size()==0`。

## 五、Target 对应与证据矛盾

- 任务 `target_directory=services/multisim/card/sms_storage/`，当前**目录不存在**；`target_existing_files=[]`；`behavior_facts["SIM-036"].target_inventory_status=NO_VERIFIED_TARGET_CASE`。
- Target 侧唯一 SMS 痕迹是 `services/multisim/card/runtime/card_runtime.h` 的 `SimProductionSlotBindings::simSmsStorage_`（card_runtime.h:58，借用 **Legacy** `SimSmsManager*`），文件头标注 `TARGET ARCHITECTURE SKELETON / PROPOSED`，未生产接线、不转移写权；`card/runtime/card_runtime.cpp` 无 SMS 方法实现。
- 即：Target 无迁移后的 SMS 存储实现；现有 skeleton 只是「经既有 Card owner 转发」的提案门面。

## 六、本卡新增 DECISION_REQUIRED 待裁决清单（T3 前置确认输入）

每条含「两边来源 + SHA + 复现条件」。

- **DR-1（CDMA 丢弃 smsc）**：Add/Update 的 CDMA 分支调 `AddCdmaSimMessage(slotId_, status, pdu)` / `CdmaSimMessageParam{index,status,pduData}`，**不携带 smsc**；GSM 分支携带 smsc。两侧：`sim_sms_controller.cpp:197-213/134-151` vs `telephony_types.h:466-479`（`CdmaSimMessageParam` 无 smsc 字段）/`502-519`（`SimMessageParam` 有 `smscPdu`）。SHA：工作 HEAD `e171313a945cc386a5dba141de51bbd620348d47`。复现：RUIM 卡调用 Add/Update 传入非空 smsc，观察 RIL 参数不含 smsc。裁决：CDMA 路径 smsc 是否应被忽略（现行为），T3 逐字节保留。

- **DR-2（分层错误码不一致）**：Manager 层 `smsController_==nullptr` → `TELEPHONY_ERR_LOCAL_PTR_NULL`（manager.cpp:67/81/92）；Controller 层 `telRilManager_==nullptr` → `CORE_ERR_SIM_CARD_UPDATE_FAILED`（controller.cpp:140-142/172-174/203-205）。两侧：sim_sms_manager.cpp vs sim_sms_controller.cpp。SHA：工作 HEAD。复现：构造有 Controller 但 RIL 为 null 的 Manager。裁决：分层错误码是否逐层保留。

- **DR-3（读取超时/错误返回陈旧 smsList_）**：`ObtainAllSmsOfIcc` 仅在 `fileManager_`/`fileController` 为 null 时清 `smsList_`；读超时（10s）或 `MultiRecordResult.exception!=null` 时返回旧 `smsList_`（不清），成功才 assign 覆盖。两侧：controller.cpp:233-260 + ProcessLoadDone:57-84。SHA：工作 HEAD。复现：先成功读一次再让第二次读超时/失败。裁决：读失败/超时是否返回陈旧列表还是应清空。

- **DR-4（空卡 vs 无 Controller 对外不可区分）**：空卡（读成功且 `fileResults` 空 → assign 空）与无 `fileController`（null → 清空返回）对外都返回空 vector，调用方无法区分「空卡」与「无控制器」。behavior_contracts 已显式要求「测试需区分空卡和无 Controller 对外能否观察到差异」。两侧：controller.cpp:236-248（null→清空）vs 251-259 + ProcessLoadDone:76（空结果→assign 空）。SHA：工作 HEAD。复现：分别以空卡与 null fileController 调用 Obtain。裁决：Target 是否需保留「不可区分」还是提供可观察差异。

- **DR-5（全局 static mutex 跨槽串行）**：`SimSmsController::mtx_` 为 `static`（全进程共享），所有槽的 SMS 操作互相阻塞；设计 e40 已注明「本类仍有 std::mutex，非整仓 FFRT 全量迁移」。两侧：sim_sms_controller.h:64 + controller.cpp:22 vs `telephony_core_service/AGENTS.md` §5.1 每槽独立、稀疏 simId。SHA：工作 HEAD。复现：两槽并发 Add/Update/Del/Obtain 观察串行。裁决：Target 复刻全局串行还是改为 per-slot 并发（并核对迟到/写权）。

- **DR-6（CDMA 判定仅纯 RUIM）**：`IsCdmaCardType()` 仅 `SINGLE_MODE_RUIM_CARD(30)` → CDMA；双模含 RUIM 卡型（`DUAL_MODE_CG_CARD(40)`/`CU_DUAL_MODE_CARD(42)`/`DUAL_MODE_TELECOM_LTE_CARD(43)`）走 GSM。两侧：controller.cpp:288-300 vs sim_state_type.h:29-79（CardType 全集）。SHA：工作 HEAD。复现：双模含 RUIM 卡调用 Add/Update/Del。裁决：双模含 RUIM 卡型走 GSM 是否保留。

- **DR-7（完成事件缺 RadioResponseInfo 视为成功）**：`ProcessUpdateDone/WriteDone/DeleteDone` 先置 `responseReady_=true`，仅当事件携带 `RadioResponseInfo` 且 `error!=NONE` 才置 false；缺对象/裸事件 → 视为成功（既有测试 TEST_CONFIRMED：sim_sms_controller_gtest.cpp:59-61）。两侧：controller.cpp:86-132 vs RIL 正常回包（tel_ril_sms.cpp:244-257 经 `Response` 封装 RadioResponseInfo）。SHA：工作 HEAD。复现：直接向 Controller post 裸 `SIM_SMS_*_COMPLETED` 事件。裁决：是否保留「无错误信息即成功」的默认值。

- **DR-8（status/index 不校验）**：Add/Update/Del 对 `status`/`index` 不做范围/类型校验，直接透传 RIL（对比 P4.1 电话簿 `CheckValueAndOperation` 有 index 范围与空槽校验）。两侧：sim_sms_controller.cpp:134-226 vs 任务 acceptance「错误索引」。SHA：工作 HEAD。复现：传 `index=0`/越界/负值、任意 `status` 调用。裁决：Target 是否保持不校验（索引错误由 RIL/卡层返回）还是需补校验。

## 七、验证结果与命令

| 项 | 结果 | 证据/命令 |
| --- | --- | --- |
| 仓库身份 | `main` @ `e171313a945cc386a5dba141de51bbd620348d47`，工作区含他人未提交改动 | `git rev-parse HEAD` / `git status --porcelain` |
| Host SMS 场景查询 | 无卡内 SMS 场景（仅 role_assignment 默认 SMS） | `grep -rniE 'SimSms|sms_storage|sms' cases/ card/` |
| 既有 OHOS HWTEST | NOT_RUN（需产品树/设备，非 `test.py` 框架） | 见「四」 |
| 精确 run/回归 | NOT_RUN（无 Target 实现、无已注册场景） | — |
| 产品门禁（真卡短信 EF） | NOT_RUN（无产品树/真机） | — |
| ASan/TSan/静态检查 | NOT_RUN（本卡无 C++ 改动） | — |
| 本卡代码 Diff | 无（未写生产/测试代码、未触共享文件） | — |

`TEST=telephony_core_service/services/multisim/test`。本轮未执行 `admission`/`target_full`/`guard`/`integrity`（属 T3 验证门禁，本卡无 C++ 变更；`integrity` 已知环境 `gn format` 差异非本卡）。
