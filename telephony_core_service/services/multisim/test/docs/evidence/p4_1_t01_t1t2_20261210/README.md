# P4.1-T01 T1/T2 只读取证与行为刻画（ADN/FDN/SDN 读取）

- 实际输入 SHA：`e171313a945cc386a5dba141de51bbd620348d47`（`main`，工作区含他人未提交改动）
- 阶段：T1 定向只读取证 + T2 行为刻画（Oracle 钉死）；T3 实现等硬前置/契约/Target 齐备；T4 未交审查
- Owner：Card；SIM-037；WU-06（`LEGACY_ACTIVE`）
- 后端：本次只读；multisim Host 框架无 phonebook 场景，无 Target 实现可跑
- 平台/环境：Linux x86_64 / glibc / WSL，无产品树、无真机

## 零、结论速览

- **T1 完成**：`IccDiallingNumbersManager::QueryIccDiallingNumbers` 的公开调用链、校验次序、返回与 out、部分效果、超时、迟到回包、关闭与邻槽语义已 SOURCE_CONFIRMED。
- **T2 完成（本卡范围）**：纯逻辑片（类型→EF 映射、EF→扩展 EF 映射、类型校验、PIN2 校验、空记录判定、ADN→PBR 替换、清记录）逐字节 Oracle 已钉死，供 T3 固化 Golden；异步 RIL/EF 往返因无 Target 实现、无 Host phonebook 夹具，在 multisim 框架内 NOT_RUN。
- **T3 阻塞**：硬前置 P2.3-T01（T1 SOURCE_AUDIT_STARTED，T2/T3 未闭）、P2.5-T02（PLANNED）、P2.6-T01（PLANNED）未闭合；Target 无 phonebook 实现。
- 本卡未写生产代码、未写测试源、未触碰共享文件（sources.gni/BUILD.gn/backend_capabilities.json 等），无 in-scope 代码 Diff。

## 一、Legacy 调用链（SOURCE_CONFIRMED，只读）

公开入口链：

1. `CoreServiceSim::QueryIccDiallingNumbers`（services/core/src/core_service_sim.cpp:1289）：先 `CheckCallerIsSystemApp()`（否则 `TELEPHONY_ERR_ILLEGAL_USE_OF_SYSTEM_API`）、`CheckPermission(READ_CONTACTS)`（否则 `TELEPHONY_ERR_PERMISSION_ERR`）、`simManager_==nullptr`（`TELEPHONY_ERR_LOCAL_PTR_NULL`）、`MultiSimsCapabilityMgr::IsMultiSimsCapabilitySupported(slotId)`（否则 `TELEPHONY_ERR_SLOTID_INVALID`），再 `simManager_->QueryIccDiallingNumbers(slotId, type, reslut)`。**权限/槽位校验在 SA 层，不在 Manager。**
2. `SimManager::QueryIccDiallingNumbers`（services/sim/src/sim_manager.cpp:1249）：`TelLifecycle::Lease request(lifecycle_, Kind::Read)` 失败返回 `TELEPHONY_ERR_LOCAL_PTR_NULL`；`!IsValidSlotId(slotId) || iccDiallingNumbersManager_[slotId]==nullptr` 返回 `TELEPHONY_ERR_LOCAL_PTR_NULL`；否则 `iccDiallingNumbersManager_[slotId]->QueryIccDiallingNumbers(type, result)`。**每槽一个独立 Manager 实例。**
3. `IccDiallingNumbersManager::QueryIccDiallingNumbers`（services/sim/src/icc_dialling_numbers_manager.cpp:301）——本卡锚点。

### Manager 内执行序（301–345）

| 步 | 行 | 动作 | 返回/副作用 |
| --- | --- | --- | --- |
| 0 | 304–305 | `queryMtx_`（串行化查询）+ `mtx_`（保护 `hasEventDone_`/`diallingNumbersList_`） | 阻塞进入 |
| 1 | 306 | `diallingNumbersCache_ == nullptr` | `TELEPHONY_ERR_LOCAL_PTR_NULL`，无副作用 |
| 2 | 309 | `!HasSimCard()`（`simStateManager_->HasSimCard()`） | `TELEPHONY_ERR_NO_SIM_CARD`，无副作用 |
| 3 | 312 | `!IsValidType(type)` | `TELEPHONY_ERR_ARGUMENT_INVALID`，无副作用 |
| 4 | 316 | `ClearRecords()`：`diallingNumbersList_.swap(空)` | **清空 manager 结果缓存** |
| 5 | 317–321 | `simFileManager_.lock() == nullptr` | `TELEPHONY_ERR_LOCAL_PTR_NULL`（**此时已 ClearRecords**） |
| 6 | 322–326 | `IsUiccCard()`（USIM 或 IMS）→ `GetFileIdForType` → ADN 且 UICC 时改写为 PBR | 决定读哪个 EF |
| 7 | 327 | `extensionEf = cache->ExtendedElementFile(fileId)` | 决定扩展 EF |
| 8 | 328–330 | `BuildCallerInfo(MSG_SIM_DIALLING_NUMBERS_GET_DONE)`；`hasQueryEventDone_=false`；`cache->ObtainAllDiallingNumberFiles(fileId, extensionEf, event)` | 发起异步读取 |
| 9 | 332–333 | `processWait_.wait_for(lock, 60s, [this]{return hasQueryEventDone_==true;})` | 阻塞等待 |
| 10 | 339–343 | `for(each : diallingNumbersList_) if(each) result.push_back(each)` | **追加**，非覆盖 |
| 11 | 344 | `success ? TELEPHONY_SUCCESS : CORE_ERR_SIM_CARD_LOAD_FAILED` | 超时返回失败码但 result 可能含部分项 |

### 异步完成链（SOURCE_CONFIRMED）

`ObtainAllDiallingNumberFiles`（icc_dialling_numbers_cache.cpp:280）→ 若 `LoadReadyDiallingNumbers(fileId)` 已命中且 caller 非空，直接 `SendBackResult` 同步返回；否则：
- `fileId == ELEMENTARY_FILE_PBR`：`usimDiallingNumberSrv_->ObtainUsimElementaryFiles(pointer)`（USIM PBR 路径）。
- 其它：`diallingNumbersHandler_->GetAllDiallingNumbers(fileId, extFileId, event)`（icc_dialling_numbers_handler.cpp:81）→ `fileController_->ObtainAllLinearFixedFile(ef, GetFilePath(ef), ..., true)` → RIL → … → 回 `MSG_SIM_OBTAIN_ADN_DETAILS_DONE`/`MSG_SIM_OBTAIN_PBR_DETAILS_DONE`。

回包落点：`IccDiallingNumbersCache::ProcessObtainAdnDetailsDone`（cache.cpp:111，更新 `diallingNumberFileList_` + `SendBackResult`）/`ProcessObtainPbrDetailsDone`（cache.cpp:82，USIM 结果状态闸 `IsLoadDiallingNumSuccess()`）→ `SendBackResult`（cache.cpp:317，经 `TelEventHandler::SendTelEvent` 入队回 owner）→ `IccDiallingNumbersManager::ProcessLoadDone`（manager.cpp:112）→ `FillResults`（只收 `!item->IsEmpty()` 的项）→ `hasQueryEventDone_ = true` + `processWait_.notify_all()`。

## 二、纯逻辑片 Oracle（字节级，供 T3 固化 Golden）

| 域 | 输入 | 期望 |
| --- | --- | --- |
| 类型→EF `GetFileIdForType`（manager.cpp:366） | `SIM_ADN(1)` / `SIM_FDN(2)` / `SIM_SDN(3)` / 其它 | `0x6F3A` / `0x6F3B` / `0x6F49` / `0` |
| 类型校验 `IsValidType`（manager.cpp:392） | `1/2/3` / 其它（含 `0`、`-1`） | `true` / `false` |
| PIN2 校验 `IsValidParam`（manager.cpp:419） | `FDN` 且 `pin2_` 空 / `FDN` 且非空 / 非 `FDN` | `false` / `true` / `true`（Query 不调用） |
| 扩展 EF `ExtendedElementFile`（cache.cpp:411 `InitFileTypeMap`） | `ADN`/`FDN`/`SDN`/`MBDN`/`MSISDN`/`PBR`/未登记 | `EXT1(0x6F4A)`/`EXT2(0x6F4B)`/`EXT3(0x6F4C)`/`EXT6(0x6FC8)`/`EXT1`/`0`/`-1` |
| ADN→PBR 替换（manager.cpp:324） | `type==ADN` 且 `IsUiccCard()`（`ICC_TYPE_USIM` 或 `ICC_TYPE_IMS`，sim_file_manager.cpp:1029） | `ELEMENTARY_FILE_PBR(0x4F30)` |
| 空记录判定 `DiallingNumbersInfo::IsEmpty`（dialling_numbers_info.h:178） | `name_`/`number_`/`emails_` 全空 | `true`；`FillResults` 丢弃空项 |
| 清记录 `ClearRecords`（manager.cpp:360） | 任意 | `diallingNumbersList_` 交换为空 |
| 超时（manager.cpp:26–28） | Query / Update / Add·Del | `60s` / `3s` / `1s` |

EF 常量来源：sim_constant.h:146–171。错误码：`telephony_errors.h:47`（`TELEPHONY_ERR_SUCCESS=0`，其余为 COMMON_ERR_OFFSET 递增枚举，精确数值依赖系统头 `<errors.h>` 的 `ErrCodeOffset(SUBSYS_TELEPONY, …)`）；`core_service_errors.h:23`（`CORE_ERR_SIM_CARD_LOAD_FAILED`/`CORE_ERR_SIM_CARD_UPDATE_FAILED` 为 `CORE_SERVICE_SIM_ERR_OFFSET` 递增）；`sim_constant.h:294`（`LOADER_ERROR=200`）。

## 三、并发 / 迟到 / 关闭 / 邻槽（SOURCE_CONFIRMED）

- **串行化**：`queryMtx_` 串行化同一 Manager 的查询；写操作（Add/Del/Update）用 `mtx_` + `processWait_`。`QueryIccDiallingNumbersPreLoad`（270）与 `QueryIccDiallingNumbers`（301）同样先取 `queryMtx_` 再 `mtx_`。
- **邻槽**：每槽独立 `IccDiallingNumbersManager`（`SimManager::iccDiallingNumbersManager_[slotId]`），查询无跨槽共享状态；`slotId_` 仅用于日志。
- **迟到回包**：`ProcessLoadDone` 无请求身份/代次（Request/Generation）关联。查询超时返回后，迟到的 `FillResults` 仍会写入 `diallingNumbersList_`；下一次查询开头的 `ClearRecords` 将其清掉。原责任仅靠 `queryMtx_` 串行 + `ClearRecords` 近似隔离，**无旧票/新票隔离**。
- **内存序**：`hasQueryEventDone_` 为 `std::atomic<bool>`（manager.h:70），`ProcessLoadDone` 在事件线程 store+notify，不在 `mtx_` 内；查询线程在 `mtx_` 内 wait 后读 `diallingNumbersList_`。`FillResults`（事件线程写）→ `hasQueryEventDone_=true`（atomic release）→ wait 谓词观察（atomic acquire）→ 查询线程读 `diallingNumbersList_`，靠 atomic 建立 happens-before。
- **关闭**：`IccDiallingNumbersManager::Shutdown`（manager.cpp:433）`StopEvents`→`UnRegisterCoreNotify(RADIO_SIM_STATE_CHANGE)`→`cache->Shutdown()`→reset 成员。`IccDiallingNumbersCache::Shutdown`（cache.cpp:424）`StopEvents`→`usimDiallingNumberSrv_->StopEvents`→`diallingNumbersHandler_->StopEvents`→reset+`diallingNumberFileList_.clear()`。
- **通知偏序**：`QueryIccDiallingNumbers` 本身不对外发通知，结果经 `result` 出参返回；`RADIO_SIM_STATE_CHANGE` 事件触发 `ProcessSimStateChanged`（manager.cpp:96：`SIM_STATE_NOT_PRESENT`→清缓存；`SIM_STATE_READY`→`ProcessAdvanceLoadPbr` 后台重查 ADN）。

## 四、既有测试覆盖

- **multisim Host 框架**：`test.py list --backend legacy/target` 无 ADN/FDN/SDN/PBR/phonebook 场景（legacy 仅 `RealSimPrimary.ShowNumberReadsAccountAfterMsisdnFailure`，target 仅 `TargetPrimaryB.C1FailedSnapshotReadNeverActsLikeConfirmedEmptyOldValue`）。已注册 Both 场景为空。
- **OHOS 原生 unittest 树**（`test/unittest/core_service_gtest/`，非 `test.py` 框架，本轮 NOT_RUN，需产品树/设备）：
  - `zero_branch_test_sim_ril.cpp:529` `Telephony_IccDiallingNumbersManager_001`：`diallingNumbersCache_=nullptr` 后 `QueryIccDiallingNumbers(0,result)` 返回错误；`type=-1` 返回错误。
  - `zero_branch_test_sim_ril.cpp:1762` `Telephony_IccDiallingNumbersCache_007`：`QueryIccDiallingNumbers(2,result)==TELEPHONY_ERR_NO_SIM_CARD`（无卡）；`QueryIccDiallingNumbers(0,result)==TELEPHONY_ERR_ARGUMENT_INVALID`（非法 type）。
  - `core_service_test.cpp:571` `CoreService_QueryIccDiallingNumbers_001`（公开入口）。
  - `core_service_native_branch_test.cpp:265`/`546`（`SLOTID_INVALID`/`LOCAL_PTR_NULL` 分支）。

## 五、Target 对应与证据矛盾

- 任务 `target_directory=services/multisim/card/phonebook/`，当前**目录不存在**；`target_existing_files=[]`；`behavior_facts["SIM-037"].target_inventory_status=NO_VERIFIED_TARGET_CASE`。
- 实际 Target 侧唯一 phonebook 痕迹是 `services/multisim/card/runtime/card_runtime.{h,cpp}`，文件头明确标注 `TARGET ARCHITECTURE SKELETON / PROPOSED: test-only integration. It is not production-wired and transfers no write authority.`：
  - `SimProductionSlotBindings::simPhonebook_`（card_runtime.h:59）借用 **Legacy** `IccDiallingNumbersManager*`；
  - `SimPhonebookReadRequest`（card_runtime.h:65）含 `simFileType_`；
  - `SimCardRuntime::ReadPhonebook(const SimPhonebookReadRequest&)`（card_runtime.h:178）**声明但未定义**（card_runtime.cpp 无实现，属“intentionally undeclared runtime methods”）。
- 即：Target 无迁移后的 phonebook 实现，现有 skeleton 只是“经既有 Card owner 转发”的提案门面，非 `card/phonebook/` 新 Owner。

## 六、本卡新增 DECISION_REQUIRED 待裁决清单（T3 前置确认输入）

每条含「两边来源 + SHA + 复现条件」。

- **DR-1（scope 分歧：写路径是否在本卡）**：任务标题「ADN/FDN 读取与写入」与 `acceptance_assertions`「记录号边界、PIN2 错误、容量、原返回编码」指向写路径（`AddIccDiallingNumbers`/`DelIccDiallingNumbers`/`UpdateIccDiallingNumbers` manager.cpp:181/211/241 + `IccDiallingNumbersCache::UpdateDiallingNumberToIcc`/`CheckValueAndOperation`/`SearchIndexByNameAndNumber` cache.cpp:186/228/264 + `IsValidParam` manager.cpp:419），但 `legacy_source` 仅列 `QueryIccDiallingNumbers`。两侧：`SIM_Migration_Tasks.json` 的 `P4.1-T01.legacy_source`（仅 1 函数）vs `P4.1-T01.title/acceptance_assertions`。SHA：工作 HEAD `e171313a945cc386a5dba141de51bbd620348d47`（分析基线 `7e4b665bea670307cc7f2d709302cc86cc9a7519`）。复现：读任务 JSON 两项字段即可见分歧。裁决：T3 是否把 Add/Del/Update + PIN2/容量/记录号边界一并迁移并回归，还是交由 P4.1-T02 或后续任务。

- **DR-2（Target 落点分歧：`card/phonebook/` vs `card/runtime/`）**：任务 `target_directory=services/multisim/card/phonebook/`（目录不存在），既有 Target skeleton 在 `services/multisim/card/runtime/`，`SimCardRuntime::ReadPhonebook`（声明未定义）借用 Legacy `IccDiallingNumbersManager*`。两侧：`SIM_Migration_Tasks.json` 的 `target_directory` vs `card/runtime/card_runtime.h`（L59/L178）。SHA：同上（工作 HEAD）。复现：`ls services/multisim/card/` 无 `phonebook`；读 card_runtime.h 可见 skeleton。裁决：迁移后 phonebook Owner 落在 `card/phonebook/` 还是复用/改造 `card/runtime`，`ReadPhonebook` 是否为目标入口。

- **DR-3（`result` 出参语义：append vs 覆盖）**：Manager 只 `result.push_back(each)`（manager.cpp:339–343），不清空调用方 vector；调用方复用非空 vector 会累积旧项。两侧：Manager 实现（append）vs 公共契约隐含（调用方应传空容器）。SHA：工作 HEAD。复现：对同一 `result` vector 连续调用两次 Query。裁决：Target 是否保留「只追加、不清空」语义。

- **DR-4（ADN→PBR 替换是否覆盖 IMS）**：替换条件 `fileId==ELEMENTARY_FILE_ADN && IsUiccCard()`（manager.cpp:324），`IsUiccCard()` 返回 `ICC_TYPE_USIM || ICC_TYPE_IMS`（sim_file_manager.cpp:1029–1032），但 manager.cpp:370 注释只写「for usim」。两侧：`IsUiccCard` 实现（含 IMS）vs 注释语义（仅 usim）。SHA：工作 HEAD。复现：IMS 卡 + type=ADN 走 Query。裁决：IMS 卡 ADN 是否也走 PBR（现行为是），迁移按现行为保留并修正注释。

- **DR-5（超时返回部分数据 + 迟到回包污染）**：超时（60s）后返回 `CORE_ERR_SIM_CARD_LOAD_FAILED`，但 `result` 可能已含超时前 `FillResults` 的部分项；超时后迟到的 `FillResults` 写 `diallingNumbersList_`，无请求身份隔离，仅靠下次 `ClearRecords` 清除。两侧：Manager 现行为（近似隔离）vs `telephony_core_service/AGENTS.md` §5.1「迟到结果只结清原责任，禁止污染新账户、新 Binding 或后继请求」。SHA：工作 HEAD。复现：让 RIL 在 60s 后才回包。裁决：Target 是否引入 Request/Generation 隔离，还是逐字节复刻「queryMtx_ + ClearRecords」近似语义。

- **DR-6（部分效果次序：ClearRecords 早于 simFM null 检查）**：`ClearRecords()`（manager.cpp:316）在 `simFileManager_.lock()==nullptr` 检查（317–321）**之前**执行，故「simFM 失效」失败路径清空 `diallingNumbersList_`，而 `cache null`/`无卡`/`非法 type` 失败路径不清。两侧：同一函数内校验与副作用次序。SHA：工作 HEAD。复现：构造 `simFileManager_` 为过期 weak_ptr 且 `diallingNumbersList_` 非空后调用 Query。裁决：该部分效果次序是否须逐字节保留。

## 七、验证结果与命令

| 项 | 结果 | 证据/命令 |
| --- | --- | --- |
| 仓库身份 | `main` @ `e171313a945cc386a5dba141de51bbd620348d47`，工作区含他人未提交改动 | `git rev-parse HEAD` / `git status --porcelain` |
| Host phonebook 场景查询 | 无（legacy/target 均无 ADN/FDN/SDN/PBR） | `python3 -B "$TEST/scripts/test.py" list --backend legacy/target`（grep 过滤） |
| 既有 OHOS HWTEST | NOT_RUN（需产品树/设备，非 `test.py` 框架） | 见「四」 |
| 精确 run/回归 | NOT_RUN（无 Target 实现、无已注册场景） | — |
| 产品门禁（真机/真实 EF） | NOT_RUN（无产品树/真机） | — |
| ASan/TSan/静态检查 | NOT_RUN（本卡无 C++ 改动） | — |
| 本卡代码 Diff | 无（未写生产/测试代码、未触共享文件） | — |

`TEST=telephony_core_service/services/multisim/test`。本轮未执行 `admission`/`target_full`/`guard`/`integrity`（属 T3 验证门禁，本卡无 C++ 变更；`integrity` 已知环境 `gn format` 差异非本卡）。
