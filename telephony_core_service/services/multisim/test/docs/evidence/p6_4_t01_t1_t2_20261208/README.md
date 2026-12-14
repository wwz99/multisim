# P6.4-T01 通知与回调死亡 — T1/T2 挂测证据

- 实际输入 SHA：`e171313a945cc386a5dba141de51bbd620348d47`
- 后端：Target Host（`sim_test_target_host`）；Legacy 精确复跑见下「BLOCKED」
- 平台/环境：Linux WSL2 x86_64，glibc 2.43
- 阶段结论：**组件（Host）范围 T1/T2 完成；整卡未闭合**（六类公开通知输出的 Target 领域事件属 T3 未落地，真实 Binder 死亡/Registry 重连/产品消费未验证）

## ① acceptance_assertions 逐项对照

acceptance_assertions：`原注册/反注册、重复通知、静默死亡、排队事件及原六类输出`

| 断言 | 结果 | 证据路径 |
| --- | --- | --- |
| 原注册/反注册 | **passed**（组件级） | Legacy SOURCE_CONFIRMED：`services/sim/src/multi_sim_monitor.cpp#L725` `RegisterSimAccountCallback`（空指针 `ARGUMENT_NULL`、按 Binder 对象去重、重复注册成功、DeathRecipient 分配失败提前返回、AddDeathRecipient 失败仅记日志仍登记）、`#L764` `UnregisterSimAccountCallback`（缺项 `TELEPHONY_ERROR`）。Target 回归：`test/cases/target/migration/p6_4_t01_test.cpp#L155-L161`（模块 waiter 一次性消费，二次 `TakeRoleResult` 返回 `nullopt`） |
| 重复通知 | **passed**（组件级） | Target 回归：`test/cases/target/migration/p6_4_t01_test.cpp#L124-L128`（`SimCompletionCell::Deliver` 二次投递拒绝）、`#L163-L166`（已消费 waiter 的迟到重复完成不触发第二次账户通知，`simAccountNotifications_` 保持 1） |
| 静默死亡 | **passed**（组件级） | Legacy SOURCE_CONFIRMED：`services/sim/src/sim_account_callback_death_recipient.cpp#L23` `OnRemoteDied` → `UnregisterSimAccountCallback`（静默清理失联回调）。Target 回归：`p6_4_t01_test.cpp#L131-L141`（`SimCompletionCell::EndWait(CallerDied/TimedOut/CancelledWait)` 后迟到投递拒绝、结果为空、状态终结） |
| 排队事件 | **passed**（Legacy SOURCE_CONFIRMED）/ Target **NOT_RUN** | Legacy 入队机制 SOURCE_CONFIRMED：`services/tel_ril/include/observer_handler.h#L44` `NotifyObserver` 经 `TelEventHandler::SendTelEvent` 入队，非同步回调。Target 六类通知入队属 T3 领域事件，**未落地**，NOT_RUN |
| 原六类输出 | **NOT_RUN**（Target T3 未落地）/ Legacy 复跑 **BLOCKED** | Legacy 偏序 SOURCE_CONFIRMED：`services/sim/src/sim_state_handle.cpp#L404` `ProcessIccCardState`（CardTypeEscape→公共事件→通用状态 Observer→ICCID_LOADED→Registry；READY/LOCKED/SIMLOCK 专用 Observer 早于公共事件）。Target 六类输出领域事件属 **T3 未落地**；Legacy 四例精确复跑 **BLOCKED**（缺 prepared `--openssl-root`/`--runtime-root`）；产品消费/真实 Binder 死亡/Registry 重连 **NOT_RUN** |

六类通知偏序（SOURCE_CONFIRMED，`sim_state_handle.cpp`）：
`CardTypeEscape`(RADIO_CARD_TYPE_CHANGE) → `SimStateEscape`(公共 `COMMON_EVENT_SIM_STATE_CHANGED` + READY/LOCKED/SIMLOCK 专用 Observer 入队早于公共事件) → `NotifyObserver(RADIO_SIM_STATE_CHANGE)` → `NotifyObserver(RADIO_SIM_ICCID_LOADED)` → `UpdateSimStateToStateRegistry`(Registry)。

## ② p6_4_t01_test.cpp 注释一致性自检结论

文件：`telephony_core_service/services/multisim/test/cases/target/migration/p6_4_t01_test.cpp`（本轮新增）。

自检结论：**通过**。逐项对照：

- 文件头（L15-L22）：说明本测试刻画「一次性完成单元、静默调用者死亡终结、模块角色 waiter 一次性消费」，并明确声明「不覆盖六类公开通知输出（Registry/通用状态 Observer/公共 SIM 状态事件/ICCID_LOADED/CARD_TYPE_CHANGE/READY-LOCKED-SIMLOCK），其 Target 领域事件等价物由 P6.4-T01 T3 实现跟踪」。与实际覆盖范围一致，无空泛描述。
- 三个替身类（`RecordingLegacyPrimaryHostPort` L34-L56、`RecordingLegacyPrimaryWaitPort` L58-L75、`RecordingLegacyIntCompletionPort` L77-L100）：`@brief` 说明职责与「被动构造依赖/不回写业务状态」边界；成员注释说明计数语义。与实际实现一致，无夸大。
- `SIM_TEST_FLOW` 块（L103-L117）：`production_entry`/`call_chain`/`breakpoints` 与真实符号一致（`SimLegacyCompletion::CompleteLegacyInt`→`SimCompletionCell::Deliver`→`SimLegacyPrimaryHostPort::NotifyOriginalAccountChanged`→`SimLegacyCompletion::TakeRoleResult`），`test_flow_catalog.py --check` PASS。
- 测试体注释（L121-L122 一次性投递、L131-L133 静默死亡、L147-L150 模块 waiter 一次性消费+账户通知、L163-L165 迟到重复完成、L168-L169 回退路由）：均以已核实的 Legacy 契约（`NotifySimAccountChanged` 锁内取副本锁外逐个回调再 `UpdateIccAccount`；`OnRemoteDied` 静默反注册）为依据，无推测性确定性描述。
- 现代 C++/并发/所有权说明：`SimCompletionCell` 的 `std::optional` 有值/无值语义、`EndWait` 终结状态已随断言说明；测试替身不持有真实所有权（借用 `&host`、`&wait`、`fallback` 引用），由 RAII/栈对象保证存活，无悬垂。
- 未使用 `throw`/`try`/`catch`/`dynamic_cast`/`typeid`/`stoi`/`at()`，符合 Target 规则。

待确认问题：无（六类输出属 T3 范围，非本文件）。

## ③ 测试结果引用（实际路径）

| 项目 | 结果 | 实际路径 |
| --- | --- | --- |
| 汇总 | PASS | `.host-out/results/sim-6f1_xh30/result.json` |
| 用例 `MigrationP64T01.PreservesCharacterizedBehavior` | PASS（gtest/business/lifecycle 全 PASS，classification=full_pass，`post_destruction_callback_safety=NOT_RUN`） | `.host-out/results/sim-6f1_xh30/target/sim_test_target_host/gtest-av3u5q82/result.json` |
| 用例 XML | — | `.host-out/results/sim-6f1_xh30/target/sim_test_target_host/gtest-av3u5q82/0000.xml` |
| 用例 log | — | `.host-out/results/sim-6f1_xh30/target/sim_test_target_host/gtest-av3u5q82/0000.log` |
| 构建 | PASS | `.host-out/results/sim-6f1_xh30/build.json`、`host-build.log` |
| Legacy 精确复跑（`sim_primary_slot_real_test`，`ShutdownExtra.*`/`PairingReview.*` 四例） | **BLOCKED**（Real Primary requires prepared `--openssl-root`/`--runtime-root`，本机缺 pinned 归档） | `.host-out/results/sim-cn2bt4u2/result.json`（早期 list 尝试的 host-build BLOCKED 记录） |
| integrity | **FAIL（env）** | `gn format --dry-run test/BUILD.gn` 返回 2（`test/BUILD.gn` 未改动，与 P2.1-T02/P1.1-T01 相同环境差异） |

## 命令与身份

精确命令（本卡新增回归）：

```sh
TEST=telephony_core_service/services/multisim/test
python3 -B "$TEST/scripts/test.py" run --backend target \
  --filter "MigrationP64T01.PreservesCharacterizedBehavior" --full-evidence
```

- ELF 身份：`.host-out/build/sim_test_target_host`，SHA256 `8a15e6d6d91fd6ac6e097c417c40bff3c2b6e35df1ae8e9d18c7b67afea85611`
- 测试源身份：`p6_4_t01_test.cpp`，SHA256 `00c8915d7b1dc165cc3976d3aacd0843d8ec9fab70881ffb98285f8024bce679`

工程门禁（本卡新增回归后）：

```sh
python3 -B "$TEST/scripts/test_flow_catalog.py" --check   # PASS (296 tests)
python3 -B "$TEST/scripts/check_test_naming.py"           # PASS（本卡无告警）
python3 -B "$TEST/scripts/check_cpp_naming.py"            # PASS (109 production files)
python3 -B "$TEST/scripts/update_case_sources.py" --check # PASS
```

## Diff 摘要（本卡 in-scope）

- 新增 `services/multisim/test/cases/target/migration/p6_4_t01_test.cpp`
- 注册 `services/multisim/test/cases/sources.gni`（由 `update_case_sources.py` 生成，含本卡用例）
- 生成 `services/multisim/test/docs/Test_Flow_Traceability.md`、`test_flow_catalog.json`
- 更新 `docs/SIM_Migration_Tasks.json`（P6.4-T01 `stage_status`/`test_status`）
- 更新 `docs/reference_archive/execution/SIM_Migration_Change_Report.md`

## 剩余缺口（整卡）

- 六类公开通知输出的 Target 领域事件实现：**T3 未落地**（NOT_RUN）。
- 真实 Binder 死亡、Registry 重连、产品消费：**NOT_RUN**（PRODUCT_BLOCKED）。
- Legacy 四例精确复跑：**BLOCKED**（本机缺 prepared pinned 依赖）。
- 产品构建、真机、Both/Oracle、检测器（ASan/TSan）：**NOT_RUN**。
