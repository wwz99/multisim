# SIM 迁移任务完整描述（59 个未完成任务）

> 每个任务 = 统一 8 步提示词（X=任务号）+ 该任务专属字段（title/legacy_source/legacy_entry/target/acceptance/claim_notes/depends_on）。

## 统一提示词（8 步，X 替换为任务号）

```
请在当前仓库执行 SIM 多卡迁移任务 X。

1. 确认当前仓库根、分支、完整 Git SHA、工作区状态和授权，先读适用的 AGENTS.md。从该检出读取 telephony_core_service/docs/SIM_Migration_Tasks.json，用 JSON 解析器定向提取 tasks[X]。仓库、文件或任务条目不可用时先报告。按需查 sim_ids、writer_units 和证据。用 telephony_core_service/docs/SIM_Development_Guide.md 的短卡确认业务目标，依据 legacy_source、target_directory 和 permitted_scope 定位当前文件。
2. 按 development_guide.status_definitions 解释 status，核对可用的 stage_status 和 claim_notes。逐项读取 depends_on 中前置任务的阶段、契约和证据。parallel_candidates 和 successors 用于分工。同时核对顶层 shared_file_ownership、其他人的未提交改动和适用 product_gate。开工前先报告任务号、选择的阶段、前置证据或缺口、拟改文件和共享维护人。继续最早尚未闭合且当前允许的阶段：T1 定向只读取证，T2 刻画行为和建回归，T3 在硬前置、契约及测试证据齐备后实现，T4 交独立审查人。仅在本卡明确允许时提前做可分离的取证或测试，记录其余阻塞。
3. 从 legacy_source 和 legacy_entry 核对真实旧调用链。确认输入及校验次序、返回和 out、数据写入与部分效果、通知顺序、重试、迟到回包和关闭条件。读 Target 对应设计、target_existing_files 和实际 GN，明确 Owner、端口、请求与写权。证据矛盾时记录两边的来源、SHA、复现条件及待裁决事项。已批准行为按对应契约处理。
4. 新增或修改 Target C++ 或相关 C++ 测试前，必须读取并执行 telephony_core_service/docs/MultiSIM_CPP_Coding_Standard.md 第 2.2 节及第 10 章的 AI 注释规则。必须随代码生成或更新注释，按 MultiSIM 统一 Doxygen 模板编写适用的函数头。复杂业务函数、状态机、异步及生命周期代码必须说明业务意图和约束。按规范解释影响理解的现代 C++ 机制。注释必须有实际代码、业务契约和架构依据。禁止猜测或添加空泛、凑数的注释。
5. 检查既有测试、Fixture、Scenario、Oracle 和构建入口，制定 permitted_scope 内的最小方案。按当前阶段增加或调整正常、异常、边界以及适用并发/生命周期测试，复用正式对象图及外部 Mock。其他 Owner、共享源表和共同 Scenario 由对应维护人处理。
6. 由 existing_tests、commands 和近期证据定位精确用例、后端和目标。按当前 CLI 帮助核对参数，再 list 和 run，分别记录查询与执行结果。调试时从当前源码定位真实生产断点。仅在实现并注册后运行 proposal_commands 或 t2_proposals 中的提议命令。先固定 Legacy 可观察结果，再用 Target 校验。有 Both 支持时使用共同 Scenario 和 Oracle，批准差异用对应契约。分别执行本阶段适用的构建、回归、架构/GN/静态检查、ASan/TSan 和产品验证。
7. 逐项对照 acceptance_assertions。涉及 C++ 改动时，交付前必须对照实现执行注释一致性自检，记录结论及待确认问题。按阶段汇报 Diff、实际输入 SHA、后端、环境、精确命令、源码/ELF 身份、结果、原始报告及剩余缺口。分开记录 Host、Both/Oracle、检测器、产品构建和真机结果，未执行记 NOT_RUN，受阻记 BLOCKED 并给原因。只按实证更新任务 JSON 和本轮变化报告，区分组件与整卡结论。产品接入、写权切换、提交和推送各自遵守 AGENTS.md 和本次授权。
8. 禁止越过架构边界、改变任务范围、改 Legacy 生产代码掩盖 Target 问题、降低 Golden 或 Oracle 断言、遗漏异常和边界、把 Host 通过当作产品通过，或将未验证的内容标为完成。
```

---

## P1.1-T03 — 身份未知的原票恢复

- Owner: Account | status: T1_T2_AFTER_PREDECESSOR
- 硬前置 depends_on: P1.1-T02
- target_directory: `services/multisim/account`
- target_existing_files: services/multisim/account/topology_service.cpp, services/multisim/account/topology_service.h, services/multisim/account/discovery/discovery_observation_ledger.cpp, services/multisim/account/discovery/discovery_observation_ledger.h
- permitted_scope: services/multisim/account/topology_service.cpp, services/multisim/account/topology_service.h, services/multisim/account/discovery/discovery_observation_ledger.cpp, services/multisim/account/discovery/discovery_observation_ledger.h, services/multisim/test/cases/target/migration/p1_1_t03_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `MultiSimController::InitIccId` @ services/sim/src/multi_sim_controller.cpp:425
- `MultiSimController::InsertData` @ services/sim/src/multi_sim_controller.cpp:526
- `MultiSimController::InitData` @ services/sim/src/multi_sim_controller.cpp:235
- `MultiSimController::InitActive` @ services/sim/src/multi_sim_controller.cpp:282
- `MultiSimMonitor::InitData` @ services/sim/src/multi_sim_monitor.cpp:324
- `SimRdbHelper::Insert` @ services/sim/src/sim_rdb_helper.cpp:97
- `MultiSimController::UpdateDataByIccId` @ services/sim/src/multi_sim_controller.cpp:474
- `MultiSimController::GetListFromDataBase` @ services/sim/src/multi_sim_controller.cpp:742
- `MultiSimController::GetAllListFromDataBase` @ services/sim/src/multi_sim_controller.cpp:768
- `MultiSimController::SortCache` @ services/sim/src/multi_sim_controller.cpp:795
- `MultiSimController::ForgetAllData` @ services/sim/src/multi_sim_controller.cpp:136
- `MultiSimController::ForgetAllData` @ services/sim/src/multi_sim_controller.cpp:151
- `MultiSimController::GetSimAccountInfo` @ services/sim/src/multi_sim_controller.cpp:1220
- `MultiSimMonitor::RefreshData` @ services/sim/src/multi_sim_monitor.cpp:388
- `SimRdbHelper::InsertData` @ services/sim/src/sim_rdb_helper.cpp:350
- `SimRdbHelper::QueryDataByIccId` @ services/sim/src/sim_rdb_helper.cpp:430
- `SimRdbHelper::UpdateDataBySimId` @ services/sim/src/sim_rdb_helper.cpp:526
- `SimRdbHelper::ForgetAllData` @ services/sim/src/sim_rdb_helper.cpp:557
- `SimRdbHelper::ForgetAllData` @ services/sim/src/sim_rdb_helper.cpp:600
- `TelephonyDataHelper::CreateSimHelper` @ services/sim/src/telephony_data_helper.cpp:53
- `TelephonyDataHelper::CreateSimHelper` @ services/sim/src/telephony_data_helper.cpp:63

**legacy_entry（入口）：**
- MultiSimMonitor::InitData 到 MultiSimController::InitData/InitIccId 的查询、建行、缓存可见及原加载通知
- SimRdbHelper 的原 ICCID 查询/Update/Insert 与 GetListFromDataBase/GetAllListFromDataBase，分视图和原持久 ID 沿用 P1.1-T01/T02

**acceptance_assertions：** 验证 Unknown 重复观察写数 1 且可查原票、正确证明后仍有效的原 Session 恰好发布一次 Binding、失效只结原票不覆盖新身份、读/汇合不伪造归因，以及 A 预留、CloseReceipt 和实际 Drain 状态

**claim_notes：** 已使用 P1.1-T02 的读写边界证据做本批取证。硬前置与名称写后返回裁决仍保留；T2 可先补确定性原票、同 ICCID 新代次及 Reload/Stop，T3 需先拿到缺口复现、归因契约和前置证据。

---

## P1.2-T01 — 探测与缺卡投影

- Owner: Account | status: T1_T2_AFTER_PREDECESSOR
- 硬前置 depends_on: P1.1-T01, P2.1-T02
- target_directory: `services/multisim/account/discovery`
- target_existing_files: services/multisim/account/discovery/discovery_observation_ledger.cpp, services/multisim/account/topology_service.cpp, services/multisim/account/account_registry.cpp, services/multisim/account/binding_index.cpp
- permitted_scope: services/multisim/account/discovery/, services/multisim/test/cases/target/migration/p1_2_t01_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `MultiSimController::InitIccId` @ services/sim/src/multi_sim_controller.cpp:425
- `MultiSimController::InsertData` @ services/sim/src/multi_sim_controller.cpp:526
- `MultiSimController::InitData` @ services/sim/src/multi_sim_controller.cpp:235
- `MultiSimController::InitActive` @ services/sim/src/multi_sim_controller.cpp:282
- `MultiSimMonitor::InitData` @ services/sim/src/multi_sim_monitor.cpp:324
- `SimRdbHelper::Insert` @ services/sim/src/sim_rdb_helper.cpp:97
- `MultiSimController::UpdateDataByIccId` @ services/sim/src/multi_sim_controller.cpp:474
- `MultiSimController::GetListFromDataBase` @ services/sim/src/multi_sim_controller.cpp:742
- `MultiSimController::GetAllListFromDataBase` @ services/sim/src/multi_sim_controller.cpp:768
- `MultiSimController::SortCache` @ services/sim/src/multi_sim_controller.cpp:795
- `MultiSimController::ForgetAllData` @ services/sim/src/multi_sim_controller.cpp:136
- `MultiSimController::ForgetAllData` @ services/sim/src/multi_sim_controller.cpp:151
- `MultiSimController::GetSimAccountInfo` @ services/sim/src/multi_sim_controller.cpp:1220
- `MultiSimMonitor::RefreshData` @ services/sim/src/multi_sim_monitor.cpp:388
- `CoreServiceStub::OnGetSlotId` @ services/core/src/core_service_stub.cpp:820
- `CoreServiceSim::GetSlotId` @ services/core/src/core_service_sim.cpp:347
- `SimManager::GetSlotId` @ services/sim/src/sim_manager.cpp:691
- `MultiSimController::GetSlotId` @ services/sim/src/multi_sim_controller.cpp:897
- `MultiSimController::GetSimId` @ services/sim/src/multi_sim_controller.cpp:915
- `MultiSimController::GetTargetSimId` @ services/sim/src/multi_sim_controller.cpp:1270
- `MultiSimController::SetSimLabelIndex` @ services/sim/src/multi_sim_controller.cpp:598
- `MultiSimController::InsertEsimData` @ services/sim/src/multi_sim_controller.cpp:550
- `MultiSimController::UpdateSimPresent` @ services/sim/src/multi_sim_controller.cpp:2191
- `MultiSimController::IsEsim` @ services/sim/src/multi_sim_controller.cpp:2181
- `SimManager::NotifySimSlotsMapping` @ services/sim/src/sim_manager.cpp:1608
- `SimStateManager::NotifySimSlotsMapping` @ services/sim/src/sim_state_manager.cpp:632
- `SimStateHandle::SetIccCardState` @ services/sim/src/sim_state_handle.cpp:1206
- `CardFileDetectManager::SaveCardFileDetectData` @ services/sim/src/card_file_detect_manager.cpp:127
- `CardFileDetectManager::GetAllSimCardInfo` @ services/sim/src/card_file_detect_manager.cpp:148
- `SimManager::OnInit` @ services/sim/src/sim_manager.cpp:70

**legacy_entry（入口）：**
- MultiSimController::InitIccId/InsertData/InitData/InitActive；Monitor::InitData
- MultiSimController::GetListFromDataBase/GetAllListFromDataBase/SortCache/ForgetAllData
- MultiSimController::GetSlotId/GetSimId/GetTargetSimId
- MultiSimController::SetSimLabelIndex/InsertEsimData/UpdateSimPresent/IsEsim；SimManager/StateManager::NotifySimSlotsMapping
- CardFileDetectManager::SaveCardFileDetectData/GetAllSimCardInfo

**acceptance_assertions：** 有行/无行/可信 ABSENT，区分占位展示与已接纳绑定

**claim_notes：** 可做定向 T1。复用 AF2 建行、重插和旧来源样板。按 P1.1-T01 查询语义和 P2.1-T02 的失效输出契约进入实施。再补新行、匹配、占位与可信缺卡同轨。 [批次 2E～2G 审计](reference_archive/execution/SIM_Migration_Batch_2E_2G_Status_Audit.md#account)

---

## P1.2-T02 — 当前/历史 Reload 原子接纳

- Owner: Account | status: T1_T2_AFTER_PREDECESSOR
- 硬前置 depends_on: P1.1-T01, P2.1-T02, P1.2-T01
- target_directory: `services/multisim/account/discovery`
- target_existing_files: services/multisim/account/topology_service.cpp, services/multisim/account/account_registry.cpp, services/multisim/account/account_store_adapter.cpp
- permitted_scope: services/multisim/account/discovery/, services/multisim/test/cases/target/migration/p1_2_t02_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `MultiSimController::InitIccId` @ services/sim/src/multi_sim_controller.cpp:425
- `MultiSimController::InsertData` @ services/sim/src/multi_sim_controller.cpp:526
- `MultiSimController::InitData` @ services/sim/src/multi_sim_controller.cpp:235
- `MultiSimController::InitActive` @ services/sim/src/multi_sim_controller.cpp:282
- `MultiSimMonitor::InitData` @ services/sim/src/multi_sim_monitor.cpp:324
- `SimRdbHelper::Insert` @ services/sim/src/sim_rdb_helper.cpp:97
- `MultiSimController::UpdateDataByIccId` @ services/sim/src/multi_sim_controller.cpp:474
- `MultiSimController::GetListFromDataBase` @ services/sim/src/multi_sim_controller.cpp:742
- `MultiSimController::GetAllListFromDataBase` @ services/sim/src/multi_sim_controller.cpp:768
- `MultiSimController::SortCache` @ services/sim/src/multi_sim_controller.cpp:795
- `MultiSimController::ForgetAllData` @ services/sim/src/multi_sim_controller.cpp:136
- `MultiSimController::ForgetAllData` @ services/sim/src/multi_sim_controller.cpp:151
- `MultiSimController::GetSimAccountInfo` @ services/sim/src/multi_sim_controller.cpp:1220
- `MultiSimMonitor::RefreshData` @ services/sim/src/multi_sim_monitor.cpp:388
- `CoreServiceStub::OnGetSlotId` @ services/core/src/core_service_stub.cpp:820
- `CoreServiceSim::GetSlotId` @ services/core/src/core_service_sim.cpp:347
- `SimManager::GetSlotId` @ services/sim/src/sim_manager.cpp:691
- `MultiSimController::GetSlotId` @ services/sim/src/multi_sim_controller.cpp:897
- `MultiSimController::GetSimId` @ services/sim/src/multi_sim_controller.cpp:915
- `MultiSimController::GetTargetSimId` @ services/sim/src/multi_sim_controller.cpp:1270
- `MultiSimController::SetSimLabelIndex` @ services/sim/src/multi_sim_controller.cpp:598
- `MultiSimController::InsertEsimData` @ services/sim/src/multi_sim_controller.cpp:550
- `MultiSimController::UpdateSimPresent` @ services/sim/src/multi_sim_controller.cpp:2191
- `MultiSimController::IsEsim` @ services/sim/src/multi_sim_controller.cpp:2181
- `SimManager::NotifySimSlotsMapping` @ services/sim/src/sim_manager.cpp:1608
- `SimStateManager::NotifySimSlotsMapping` @ services/sim/src/sim_state_manager.cpp:632
- `SimStateHandle::SetIccCardState` @ services/sim/src/sim_state_handle.cpp:1206
- `CardFileDetectManager::SaveCardFileDetectData` @ services/sim/src/card_file_detect_manager.cpp:127
- `CardFileDetectManager::GetAllSimCardInfo` @ services/sim/src/card_file_detect_manager.cpp:148
- `SimManager::OnInit` @ services/sim/src/sim_manager.cpp:70

**legacy_entry（入口）：**
- MultiSimController::InitIccId/InsertData/InitData/InitActive；Monitor::InitData
- MultiSimController::GetListFromDataBase/GetAllListFromDataBase/SortCache/ForgetAllData
- MultiSimController::GetSlotId/GetSimId/GetTargetSimId
- MultiSimController::SetSimLabelIndex/InsertEsimData/UpdateSimPresent/IsEsim；SimManager/StateManager::NotifySimSlotsMapping
- CardFileDetectManager::SaveCardFileDetectData/GetAllSimCardInfo

**acceptance_assertions：** 乱序读、源用户切换、探测写与快照竞争，保留合法新字段/角色

**claim_notes：** 可先盘点 Legacy 两次读及失败重试。正式实施等 P1.1-T01、P2.1-T02 和 P1.2-T01。复用独立视图、原 LoadAttempt、字段版本与 SimRoleReloadDelivery。 [批次 2E～2G 审计](reference_archive/execution/SIM_Migration_Batch_2E_2G_Status_Audit.md#account)

---

## P1.3-T01 — 在位、历史标签和 eSIM 资料

- Owner: Account | status: REUSE_HOST_SAMPLE_PRODUCT_OPEN
- 硬前置 depends_on: P1.1-T02
- target_directory: `services/multisim/account`
- target_existing_files: services/multisim/account/number/set_show_number_use_case.cpp, services/multisim/account/topology_metadata.cpp
- permitted_scope: services/multisim/account/, services/multisim/test/cases/target/migration/p1_3_t01_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `MultiSimController::GetShowNumber` @ services/sim/src/multi_sim_controller.cpp:1731
- `MultiSimController::SetShowNumber` @ services/sim/src/multi_sim_controller.cpp:1768
- `MultiSimController::SetShowNumberToDB` @ services/sim/src/multi_sim_controller.cpp:1785
- `MultiSimController::SetShowName` @ services/sim/src/multi_sim_controller.cpp:1836
- `MultiSimController::GetSimTelephoneNumber` @ services/sim/src/multi_sim_controller.cpp:1872
- `SimFile::UpdateMsisdnNumber` @ services/sim/src/sim_file.cpp:149
- `SimRdbHelper::Insert` @ services/sim/src/sim_rdb_helper.cpp:97
- `MultiSimController::SetSimLabelIndex` @ services/sim/src/multi_sim_controller.cpp:598
- `MultiSimController::InsertEsimData` @ services/sim/src/multi_sim_controller.cpp:550
- `MultiSimController::UpdateSimPresent` @ services/sim/src/multi_sim_controller.cpp:2191
- `MultiSimController::IsEsim` @ services/sim/src/multi_sim_controller.cpp:2181
- `SimManager::NotifySimSlotsMapping` @ services/sim/src/sim_manager.cpp:1608
- `MultiSimController::InitData` @ services/sim/src/multi_sim_controller.cpp:235
- `MultiSimController::GetSimAccountInfo` @ services/sim/src/multi_sim_controller.cpp:1220
- `SimStateManager::NotifySimSlotsMapping` @ services/sim/src/sim_state_manager.cpp:632
- `SimStateHandle::SetIccCardState` @ services/sim/src/sim_state_handle.cpp:1206
- `MultiSimController::SaveImsSwitch` @ services/sim/src/multi_sim_controller.cpp:1956
- `MultiSimController::QueryImsSwitch` @ services/sim/src/multi_sim_controller.cpp:1970
- `SimAccountManager::UpdateImsCapFromChip` @ services/sim/src/sim_account_manager.cpp:134
- `SimAccountManager::Init` @ services/sim/src/sim_account_manager.cpp:42

**legacy_entry（入口）：**
- MultiSimController::SetShowName/SetShowNumber/SetShowNumberToDB/GetShowNumber；SimFile::UpdateMsisdnNumber
- MultiSimController::SetSimLabelIndex/InsertEsimData/UpdateSimPresent/IsEsim；SimManager/StateManager::NotifySimSlotsMapping
- MultiSimController::SaveImsSwitch/QueryImsSwitch；SimAccountManager::UpdateImsCapFromChip

**acceptance_assertions：** 已知历史 ICCID 无 Binding 可写标签；未知 ICCID 遵守 CD-01；资料字段不覆盖角色

**claim_notes：** 复用 CD-01 和历史标签、字段隔离、常规 SIM023 Host 断言。实施保留 P1.1-T02 硬前置；P5.2 提供真实 Profile/Port，补占位、标签键及角色列。 [批次 2E～2G 审计](reference_archive/execution/SIM_Migration_Batch_2E_2G_Status_Audit.md#account)

---

## P1.3-T02 — IMS 偏好接口回归

- Owner: Account | status: REUSE_HOST_SAMPLE_PRODUCT_OPEN
- 硬前置 depends_on: P1.1-T02
- target_directory: `services/multisim/account`
- target_existing_files: services/multisim/account/number/set_show_number_use_case.cpp, services/multisim/account/topology_metadata.cpp
- permitted_scope: services/multisim/account/, services/multisim/test/cases/target/migration/p1_3_t02_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `MultiSimController::GetShowNumber` @ services/sim/src/multi_sim_controller.cpp:1731
- `MultiSimController::SetShowNumber` @ services/sim/src/multi_sim_controller.cpp:1768
- `MultiSimController::SetShowNumberToDB` @ services/sim/src/multi_sim_controller.cpp:1785
- `MultiSimController::SetShowName` @ services/sim/src/multi_sim_controller.cpp:1836
- `MultiSimController::GetSimTelephoneNumber` @ services/sim/src/multi_sim_controller.cpp:1872
- `SimFile::UpdateMsisdnNumber` @ services/sim/src/sim_file.cpp:149
- `SimRdbHelper::Insert` @ services/sim/src/sim_rdb_helper.cpp:97
- `MultiSimController::SetSimLabelIndex` @ services/sim/src/multi_sim_controller.cpp:598
- `MultiSimController::InsertEsimData` @ services/sim/src/multi_sim_controller.cpp:550
- `MultiSimController::UpdateSimPresent` @ services/sim/src/multi_sim_controller.cpp:2191
- `MultiSimController::IsEsim` @ services/sim/src/multi_sim_controller.cpp:2181
- `SimManager::NotifySimSlotsMapping` @ services/sim/src/sim_manager.cpp:1608
- `MultiSimController::InitData` @ services/sim/src/multi_sim_controller.cpp:235
- `MultiSimController::GetSimAccountInfo` @ services/sim/src/multi_sim_controller.cpp:1220
- `SimStateManager::NotifySimSlotsMapping` @ services/sim/src/sim_state_manager.cpp:632
- `SimStateHandle::SetIccCardState` @ services/sim/src/sim_state_handle.cpp:1206
- `MultiSimController::SaveImsSwitch` @ services/sim/src/multi_sim_controller.cpp:1956
- `MultiSimController::QueryImsSwitch` @ services/sim/src/multi_sim_controller.cpp:1970
- `SimAccountManager::UpdateImsCapFromChip` @ services/sim/src/sim_account_manager.cpp:134
- `SimAccountManager::Init` @ services/sim/src/sim_account_manager.cpp:42

**legacy_entry（入口）：**
- MultiSimController::SetShowName/SetShowNumber/SetShowNumberToDB/GetShowNumber；SimFile::UpdateMsisdnNumber
- MultiSimController::SetSimLabelIndex/InsertEsimData/UpdateSimPresent/IsEsim；SimManager/StateManager::NotifySimSlotsMapping
- MultiSimController::SaveImsSwitch/QueryImsSwitch；SimAccountManager::UpdateImsCapFromChip

**acceptance_assertions：** 无 Binding 返回 CD-02 双值且零 Provider；绑定切换后旧写只归原字段

**claim_notes：** 复用 CD-02 和 SIM024 已绑定 Oracle。实施保留 P1.1-T02 硬前置；有实际 Provider 和调用身份时补部分失败、读 UNKNOWN、回执与已绑定原账户。 [批次 2E～2G 审计](reference_archive/execution/SIM_Migration_Batch_2E_2G_Status_Audit.md#account)

---

## P1.4-T01 — 初始化号码与顺序回退

- Owner: Account | status: T1_T2_AFTER_PREDECESSOR
- 硬前置 depends_on: P2.6-T02
- target_directory: `services/multisim/account/number`
- target_existing_files: services/multisim/account/number/show_number_query.cpp, services/multisim/account/number/set_show_number_use_case.cpp, services/multisim/account/topology_metadata.cpp, services/multisim/card/runtime/msisdn_runtime.cpp
- permitted_scope: services/multisim/account/number/, services/multisim/test/cases/target/migration/p1_4_t01_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `MultiSimController::GetShowNumber` @ services/sim/src/multi_sim_controller.cpp:1731
- `MultiSimController::SetShowNumber` @ services/sim/src/multi_sim_controller.cpp:1768
- `MultiSimController::SetShowNumberToDB` @ services/sim/src/multi_sim_controller.cpp:1785
- `MultiSimController::SetShowName` @ services/sim/src/multi_sim_controller.cpp:1836
- `MultiSimController::GetSimTelephoneNumber` @ services/sim/src/multi_sim_controller.cpp:1872
- `SimFile::UpdateMsisdnNumber` @ services/sim/src/sim_file.cpp:149
- `SimRdbHelper::Insert` @ services/sim/src/sim_rdb_helper.cpp:97

**legacy_entry（入口）：**
- MultiSimController::SetShowName/SetShowNumber/SetShowNumberToDB/GetShowNumber；SimFile::UpdateMsisdnNumber

**acceptance_assertions：** EF/MSISDN/IMPU/库值用不同值，断言被读分支、优先级和空串行为

**claim_notes：** 先区分 InitShowNumber 的只读卡初始化和公开查询三来源。P2.6-T02 衔接真实 MSISDN 数据与原票后才迁初始化；共用查询端口与 P1.4-T02。 [批次 2E～2G 审计](reference_archive/execution/SIM_Migration_Batch_2E_2G_Status_Audit.md#account)

---

## P1.4-T02 — 后台号码回写

- Owner: Account | status: T1_T2_AFTER_PREDECESSOR
- 硬前置 depends_on: P2.6-T02
- target_directory: `services/multisim/account/number`
- target_existing_files: services/multisim/account/number/show_number_query.cpp, services/multisim/account/number/set_show_number_use_case.cpp, services/multisim/account/topology_metadata.cpp, services/multisim/card/runtime/msisdn_runtime.cpp
- permitted_scope: services/multisim/account/number/, services/multisim/test/cases/target/migration/p1_4_t02_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `MultiSimController::GetShowNumber` @ services/sim/src/multi_sim_controller.cpp:1731
- `MultiSimController::SetShowNumber` @ services/sim/src/multi_sim_controller.cpp:1768
- `MultiSimController::SetShowNumberToDB` @ services/sim/src/multi_sim_controller.cpp:1785
- `MultiSimController::SetShowName` @ services/sim/src/multi_sim_controller.cpp:1836
- `MultiSimController::GetSimTelephoneNumber` @ services/sim/src/multi_sim_controller.cpp:1872
- `SimFile::UpdateMsisdnNumber` @ services/sim/src/sim_file.cpp:149
- `SimRdbHelper::Insert` @ services/sim/src/sim_rdb_helper.cpp:97

**legacy_entry（入口）：**
- MultiSimController::SetShowName/SetShowNumber/SetShowNumberToDB/GetShowNumber；SimFile::UpdateMsisdnNumber

**acceptance_assertions：** 任务实际执行时冻结目标，卡写失败和原独立回写分别观察；按 CD-03 拒绝污染新 Binding

**claim_notes：** 保留 P2.6-T02 硬前置及 CD-03。复用原 Binding、Session、字段版本和写回样板；补晚 Records、新值、队列拒绝和产品 Provider 回执交错。 [批次 2E～2G 审计](reference_archive/execution/SIM_Migration_Batch_2E_2G_Status_Audit.md#account)

---

## P2.3-T01 — PIN2/PUK2 与改 PIN/锁状态

- Owner: Card | status: T1_T2_AFTER_PREDECESSOR
- 硬前置 depends_on: P2.1-T01, P2.2-T01
- target_directory: `services/multisim/card/security`
- target_existing_files: services/multisim/card/security/pin_requests.h, services/multisim/card/runtime/card_command_transport.h
- permitted_scope: services/multisim/card/security/, services/multisim/test/cases/target/migration/p2_3_t01_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `SimStateManager::UnlockPin` @ services/sim/src/sim_state_manager.cpp:199
- `SimStateManager::UnlockPuk` @ services/sim/src/sim_state_manager.cpp:239
- `SimStateManager::AlterPin` @ services/sim/src/sim_state_manager.cpp:279
- `SimStateManager::SetLockState` @ services/sim/src/sim_state_manager.cpp:317
- `SimStateManager::GetLockState` @ services/sim/src/sim_state_manager.cpp:369
- `SimStateHandle::ProcessEvent` @ services/sim/src/sim_state_handle.cpp:850
- `SimStateManager::UnlockPin2` @ services/sim/src/sim_state_manager.cpp:408
- `SimStateHandle::UnlockPin2` @ services/sim/src/sim_state_handle.cpp:262
- `SimStateManager::UnlockPuk2` @ services/sim/src/sim_state_manager.cpp:440
- `SimStateManager::AlterPin2` @ services/sim/src/sim_state_manager.cpp:473
- `SimStateManager::UnlockSimLock` @ services/sim/src/sim_state_manager.cpp:525
- `SimStateHandle::UnlockSimLock` @ services/sim/src/sim_state_handle.cpp:344
- `SimStateManager::SimAuthentication` @ services/sim/src/sim_state_manager.cpp:561
- `SimStateHandle::SimAuthentication` @ services/sim/src/sim_state_handle.cpp:576
- `SimStateManager::GetSimIO` @ services/sim/src/sim_state_manager.cpp:607
- `SimStateHandle::GetSimIO` @ services/sim/src/sim_state_handle.cpp:1172
- `TelRilSim::GetSimIO` @ services/tel_ril/src/tel_ril_sim.cpp:320
- `TelRilBase::CreateTelRilRequest` @ services/tel_ril/src/tel_ril_base.cpp:47

**legacy_entry（入口）：**
- SimStateManager/Handle::UnlockPin/UnlockPuk/AlterPin/SetLockState/GetLockState
- SimStateManager/Handle::UnlockPin2/UnlockPuk2/AlterPin2
- SimStateManager/Handle::UnlockSimLock；PersoLockInfo
- SimStateManager::SimAuthentication；Handle 选 AID
- SimStateManager::GetSimIO；SimStateHandle；TelRilSim

**acceptance_assertions：** 独立于 PIN1，校验剩余次数、错误顺序、乱序回包及无 simId

**claim_notes：** 可先做只读 Legacy 基线。厘清 PIN2/PUK2、改码、PIN/FDN、剩余次数和公开卡态零变化。P2.1-T01 与 P2.2-T01 为实施硬前置，现有 PIN1/PUK1 用例只作夹具样板。 [批次 2E～2G 审计](reference_archive/execution/SIM_Migration_Batch_2E_2G_Status_Audit.md#security)

---

## P2.3-T02 — 个性化锁、认证及 SIM IO

- Owner: Card | status: T1_T2_AFTER_PREDECESSOR
- 硬前置 depends_on: P2.1-T01, P2.2-T01
- target_directory: `services/multisim/card/security`
- target_existing_files: services/multisim/card/security/pin_requests.h, services/multisim/card/runtime/card_command_transport.h
- permitted_scope: services/multisim/card/security/, services/multisim/test/cases/target/migration/p2_3_t02_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `SimStateManager::UnlockPin` @ services/sim/src/sim_state_manager.cpp:199
- `SimStateManager::UnlockPuk` @ services/sim/src/sim_state_manager.cpp:239
- `SimStateManager::AlterPin` @ services/sim/src/sim_state_manager.cpp:279
- `SimStateManager::SetLockState` @ services/sim/src/sim_state_manager.cpp:317
- `SimStateManager::GetLockState` @ services/sim/src/sim_state_manager.cpp:369
- `SimStateHandle::ProcessEvent` @ services/sim/src/sim_state_handle.cpp:850
- `SimStateManager::UnlockPin2` @ services/sim/src/sim_state_manager.cpp:408
- `SimStateHandle::UnlockPin2` @ services/sim/src/sim_state_handle.cpp:262
- `SimStateManager::UnlockPuk2` @ services/sim/src/sim_state_manager.cpp:440
- `SimStateManager::AlterPin2` @ services/sim/src/sim_state_manager.cpp:473
- `SimStateManager::UnlockSimLock` @ services/sim/src/sim_state_manager.cpp:525
- `SimStateHandle::UnlockSimLock` @ services/sim/src/sim_state_handle.cpp:344
- `SimStateManager::SimAuthentication` @ services/sim/src/sim_state_manager.cpp:561
- `SimStateHandle::SimAuthentication` @ services/sim/src/sim_state_handle.cpp:576
- `SimStateManager::GetSimIO` @ services/sim/src/sim_state_manager.cpp:607
- `SimStateHandle::GetSimIO` @ services/sim/src/sim_state_handle.cpp:1172
- `TelRilSim::GetSimIO` @ services/tel_ril/src/tel_ril_sim.cpp:320
- `TelRilBase::CreateTelRilRequest` @ services/tel_ril/src/tel_ril_base.cpp:47

**legacy_entry（入口）：**
- SimStateManager/Handle::UnlockPin/UnlockPuk/AlterPin/SetLockState/GetLockState
- SimStateManager/Handle::UnlockPin2/UnlockPuk2/AlterPin2
- SimStateManager/Handle::UnlockSimLock；PersoLockInfo
- SimStateManager::SimAuthentication；Handle 选 AID
- SimStateManager::GetSimIO；SimStateHandle；TelRilSim

**acceptance_assertions：** 锁类型与 AID，保留 sw1/sw2 和包装返回，禁止诊断持久化认证数据

**claim_notes：** 可先做只读 Legacy 基线。核对个性化 raw 枚举可达性、认证 AID、SIM IO 参数及包装返回。P2.1-T01 与 P2.2-T01 为实施硬前置，协调两卡共用的 SimCardCommandKind 和卡请求票。 [批次 2E～2G 审计](reference_archive/execution/SIM_Migration_Batch_2E_2G_Status_Audit.md#security)

---

## P2.4-T02 — PLMN/TLV/ASN.1 纯解析

- Owner: Card | status: T1_T2_READY
- 硬前置 depends_on: 无
- target_directory: `services/multisim/card/records/codec`
- target_existing_files: 无
- permitted_scope: services/multisim/card/records/codec/, services/multisim/test/cases/target/migration/p2_4_t02_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `SIMUtils::Cphs7bitDecodeChar` @ services/sim/src/sim_utils.cpp:212
- `SIMUtils::Cphs7bitConvertToString` @ services/sim/src/sim_utils.cpp:234
- `SimFile::ProcessGetSpnCphsDone` @ services/sim/src/sim_file.cpp:1591
- `SimFile::ProcessGetSpnShortCphsDone` @ services/sim/src/sim_file.cpp:1610
- `SimFileParse::ParseSpn` @ services/sim/src/sim_file_parse.cpp:30
- `EsimFile::ProcessAuthenticateServer` @ services/sim/src/esim_file.cpp:3036
- `EsimFile::ProcessLoadBoundProfilePackage` @ services/sim/src/esim_file.cpp:2114

**legacy_entry（入口）：**
- SimFileParse、SimCharDecode、SimNumberDecode、SIMUtils、TagService、ASN.1

**acceptance_assertions：** 截断、填充、长度边界与未知 tag；公共 utils 维持原链接归属

---

## P2.5-T01 — 卡型/AID 与透明 EF

- Owner: Card | status: PLANNED
- 硬前置 depends_on: P2.1-T01, P2.2-T01
- target_directory: `services/multisim/card/records/files`
- target_existing_files: 无
- permitted_scope: services/multisim/card/records/files/, services/multisim/test/cases/target/migration/p2_5_t01_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `SimStateManager::GetSimIO` @ services/sim/src/sim_state_manager.cpp:607
- `SimStateHandle::GetSimIO` @ services/sim/src/sim_state_handle.cpp:1172
- `TelRilSim::GetSimIO` @ services/tel_ril/src/tel_ril_sim.cpp:320
- `TelRilBase::CreateTelRilRequest` @ services/tel_ril/src/tel_ril_base.cpp:47
- `SimFileManager::InitSimFile` @ services/sim/src/sim_file_manager.cpp:113
- `SimFileManager::InitIccFileController` @ services/sim/src/sim_file_manager.cpp:154
- `SimFileManager::ChangeSimFileByCardType` @ services/sim/src/sim_file_manager.cpp:927
- `SimFileManager::Init` @ services/sim/src/sim_file_manager.cpp:60
- `IccFileController::ObtainBinaryFile` @ services/sim/src/icc_file_controller.cpp:338
- `IccFileController::ObtainBinaryFile` @ services/sim/src/icc_file_controller.cpp:358
- `SimFile::LoadSimFiles` @ services/sim/src/sim_file.cpp:391
- `SimFile::ProcessIccReady` @ services/sim/src/sim_file.cpp:283
- `SimFile::ProcessEvent` @ services/sim/src/sim_file.cpp:176
- `TelRilSim::GetSimIOResponse` @ services/tel_ril/src/tel_ril_sim.cpp:78
- `SimFile::OnAllFilesFetched` @ services/sim/src/sim_file.cpp:259
- `SimFile::ProcessObtainIMSIDone` @ services/sim/src/sim_file.cpp:1044
- `SimFile::ProcessReloadImsi` @ services/sim/src/sim_file.cpp:1031
- `SimManager::GetSimState` @ services/sim/src/sim_manager.cpp:208
- `SimFileVoiceMail::GetVoiceMailNumber` @ services/sim/src/sim_file_voicemail.cpp:43
- `SimFileVoiceMail::UpdateVoiceMail` @ services/sim/src/sim_file_voicemail.cpp:67
- `SimFileVoiceMail::GetCphsMailBox` @ services/sim/src/sim_file_voicemail.cpp:253
- `SimFileVoiceMail::SetVoiceMailCount` @ services/sim/src/sim_file_voicemail.cpp:120
- `SimManager::SetVoiceCallForwarding` @ services/sim/src/sim_manager.cpp:1149
- `SimFile::SetVoiceCallForwarding` @ services/sim/src/sim_file.cpp:1919
- `SimFileVoiceMail::SetVoiceCallForwarding` @ services/sim/src/sim_file_voicemail.cpp:156
- `SimFile::ProcessGetSpnCphsDone` @ services/sim/src/sim_file.cpp:1591
- `SimFile::ProcessGetSpnShortCphsDone` @ services/sim/src/sim_file.cpp:1610
- `SIMUtils::Cphs7bitConvertToString` @ services/sim/src/sim_utils.cpp:234
- `SimManager::GetSimEons` @ services/sim/src/sim_manager.cpp:915
- `SimManager::ObtainSpnCondition` @ services/sim/src/sim_manager.cpp:1166
- `SimFileParse::ParseSpn` @ services/sim/src/sim_file_parse.cpp:30

**legacy_entry（入口）：**
- SimStateManager::GetSimIO；SimStateHandle；TelRilSim
- SimFileManager::InitSimFile/InitIccFileController/ChangeSimFileByCardType
- SimFile/IsimFile/RuimFile；IccFileController
- SimManager→SimFileManager→IccFile/具体 File
- IccFile/SimFile、VoiceMailConstants；SimManager 入口
- SimManager::SetVoiceCallForwarding；IccFile/SimFile/Ruim/Isim
- IccFile、PlmnFile、MccPool；SimManager::GetSimEons/ObtainSpnCondition

**acceptance_assertions：** 相同 EF 不同文件路径，保留状态字和长度请求顺序

---

## P2.5-T02 — 线性 EF 读写

- Owner: Card | status: PLANNED
- 硬前置 depends_on: P2.1-T01, P2.2-T01, P2.5-T01
- target_directory: `services/multisim/card/records/files`
- target_existing_files: 无
- permitted_scope: services/multisim/card/records/files/, services/multisim/test/cases/target/migration/p2_5_t02_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `SimStateManager::GetSimIO` @ services/sim/src/sim_state_manager.cpp:607
- `SimStateHandle::GetSimIO` @ services/sim/src/sim_state_handle.cpp:1172
- `TelRilSim::GetSimIO` @ services/tel_ril/src/tel_ril_sim.cpp:320
- `TelRilBase::CreateTelRilRequest` @ services/tel_ril/src/tel_ril_base.cpp:47
- `SimFileManager::InitSimFile` @ services/sim/src/sim_file_manager.cpp:113
- `SimFileManager::InitIccFileController` @ services/sim/src/sim_file_manager.cpp:154
- `SimFileManager::ChangeSimFileByCardType` @ services/sim/src/sim_file_manager.cpp:927
- `SimFileManager::Init` @ services/sim/src/sim_file_manager.cpp:60
- `IccFileController::ObtainBinaryFile` @ services/sim/src/icc_file_controller.cpp:338
- `IccFileController::ObtainBinaryFile` @ services/sim/src/icc_file_controller.cpp:358
- `SimFile::LoadSimFiles` @ services/sim/src/sim_file.cpp:391
- `SimFile::ProcessIccReady` @ services/sim/src/sim_file.cpp:283
- `SimFile::ProcessEvent` @ services/sim/src/sim_file.cpp:176
- `TelRilSim::GetSimIOResponse` @ services/tel_ril/src/tel_ril_sim.cpp:78
- `SimFile::OnAllFilesFetched` @ services/sim/src/sim_file.cpp:259
- `SimFile::ProcessObtainIMSIDone` @ services/sim/src/sim_file.cpp:1044
- `SimFile::ProcessReloadImsi` @ services/sim/src/sim_file.cpp:1031
- `SimManager::GetSimState` @ services/sim/src/sim_manager.cpp:208
- `SimFileVoiceMail::GetVoiceMailNumber` @ services/sim/src/sim_file_voicemail.cpp:43
- `SimFileVoiceMail::UpdateVoiceMail` @ services/sim/src/sim_file_voicemail.cpp:67
- `SimFileVoiceMail::GetCphsMailBox` @ services/sim/src/sim_file_voicemail.cpp:253
- `SimFileVoiceMail::SetVoiceMailCount` @ services/sim/src/sim_file_voicemail.cpp:120
- `SimManager::SetVoiceCallForwarding` @ services/sim/src/sim_manager.cpp:1149
- `SimFile::SetVoiceCallForwarding` @ services/sim/src/sim_file.cpp:1919
- `SimFileVoiceMail::SetVoiceCallForwarding` @ services/sim/src/sim_file_voicemail.cpp:156
- `SimFile::ProcessGetSpnCphsDone` @ services/sim/src/sim_file.cpp:1591
- `SimFile::ProcessGetSpnShortCphsDone` @ services/sim/src/sim_file.cpp:1610
- `SIMUtils::Cphs7bitConvertToString` @ services/sim/src/sim_utils.cpp:234
- `SimManager::GetSimEons` @ services/sim/src/sim_manager.cpp:915
- `SimManager::ObtainSpnCondition` @ services/sim/src/sim_manager.cpp:1166
- `SimFileParse::ParseSpn` @ services/sim/src/sim_file_parse.cpp:30

**legacy_entry（入口）：**
- SimStateManager::GetSimIO；SimStateHandle；TelRilSim
- SimFileManager::InitSimFile/InitIccFileController/ChangeSimFileByCardType
- SimFile/IsimFile/RuimFile；IccFileController
- SimManager→SimFileManager→IccFile/具体 File
- IccFile/SimFile、VoiceMailConstants；SimManager 入口
- SimManager::SetVoiceCallForwarding；IccFile/SimFile/Ruim/Isim
- IccFile、PlmnFile、MccPool；SimManager::GetSimEons/ObtainSpnCondition

**acceptance_assertions：** 首尾记录、超界、分阶段失败、Stop 尚未结束；只给对应操作发送结果

---

## P2.6-T01 — READY、锁定加载和 Refresh

- Owner: Card | status: PLANNED
- 硬前置 depends_on: P2.5-T01
- target_directory: `services/multisim/card/records`
- target_existing_files: services/multisim/card/records/load_session.cpp
- permitted_scope: services/multisim/card/records/, services/multisim/test/cases/target/migration/p2_6_t01_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `SimFile::LoadSimFiles` @ services/sim/src/sim_file.cpp:391
- `SimFile::ProcessIccReady` @ services/sim/src/sim_file.cpp:283
- `SimFile::ProcessEvent` @ services/sim/src/sim_file.cpp:176
- `TelRilSim::GetSimIOResponse` @ services/tel_ril/src/tel_ril_sim.cpp:78
- `SimFile::OnAllFilesFetched` @ services/sim/src/sim_file.cpp:259
- `IccFileController::ObtainBinaryFile` @ services/sim/src/icc_file_controller.cpp:338
- `IccFileController::ObtainBinaryFile` @ services/sim/src/icc_file_controller.cpp:358
- `SimFileManager::HandleIccRefresh` @ services/sim/src/sim_file_manager.cpp:809
- `SimFile::ProcessIccRefresh` @ services/sim/src/sim_file.cpp:212
- `SimFileManager::Init` @ services/sim/src/sim_file_manager.cpp:60

**legacy_entry（入口）：**
- SimFile/IsimFile/RuimFile；IccFileController
- SimFile::ProcessIccRefresh；SimFileManager::HandleIccRefresh；IccFile

**acceptance_assertions：** 整轮/局部加载、serial等于边界/回绕/无 serial、同卡字段和邻槽隔离

---

## P2.6-T02 — RIL IMSI 重取与记录输出

- Owner: Card | status: PLANNED
- 硬前置 depends_on: P2.5-T01
- target_directory: `services/multisim/card/records`
- target_existing_files: services/multisim/card/records/load_session.cpp
- permitted_scope: services/multisim/card/records/, services/multisim/test/cases/target/migration/p2_6_t02_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `SimFile::ProcessObtainIMSIDone` @ services/sim/src/sim_file.cpp:1044
- `SimFile::ProcessReloadImsi` @ services/sim/src/sim_file.cpp:1031
- `SimManager::GetSimState` @ services/sim/src/sim_manager.cpp:208
- `SimFileManager::Init` @ services/sim/src/sim_file_manager.cpp:60
- `SimFile::LoadSimFiles` @ services/sim/src/sim_file.cpp:391
- `SimFile::ProcessIccReady` @ services/sim/src/sim_file.cpp:283
- `SimFile::ProcessEvent` @ services/sim/src/sim_file.cpp:176
- `TelRilSim::GetSimIOResponse` @ services/tel_ril/src/tel_ril_sim.cpp:78
- `SimFile::OnAllFilesFetched` @ services/sim/src/sim_file.cpp:259
- `IccFileController::ObtainBinaryFile` @ services/sim/src/icc_file_controller.cpp:338
- `IccFileController::ObtainBinaryFile` @ services/sim/src/icc_file_controller.cpp:358

**legacy_entry（入口）：**
- SimManager→SimFileManager→IccFile/具体 File
- SimFile/IsimFile/RuimFile；IccFileController

**acceptance_assertions：** 空 IMSI 延时重取、有值才按旧序通知，区分 EF IMSI 样板及 MSISDN 桥

---

## P2.6-T03 — 卡侧语音邮箱、计数和呼转

- Owner: Card | status: PLANNED
- 硬前置 depends_on: P2.5-T01, P2.5-T02
- target_directory: `services/multisim/card/records`
- target_existing_files: 无
- permitted_scope: services/multisim/card/records/, services/multisim/test/cases/target/migration/p2_6_t03_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `SimFileVoiceMail::GetVoiceMailNumber` @ services/sim/src/sim_file_voicemail.cpp:43
- `SimFileVoiceMail::UpdateVoiceMail` @ services/sim/src/sim_file_voicemail.cpp:67
- `SimFileVoiceMail::GetCphsMailBox` @ services/sim/src/sim_file_voicemail.cpp:253
- `SimFileVoiceMail::SetVoiceMailCount` @ services/sim/src/sim_file_voicemail.cpp:120
- `SimFileManager::Init` @ services/sim/src/sim_file_manager.cpp:60
- `SimFile::LoadSimFiles` @ services/sim/src/sim_file.cpp:391
- `SimManager::SetVoiceCallForwarding` @ services/sim/src/sim_manager.cpp:1149
- `SimFile::SetVoiceCallForwarding` @ services/sim/src/sim_file.cpp:1919
- `SimFileVoiceMail::SetVoiceCallForwarding` @ services/sim/src/sim_file_voicemail.cpp:156

**legacy_entry（入口）：**
- IccFile/SimFile、VoiceMailConstants；SimManager 入口
- SimManager::SetVoiceCallForwarding；IccFile/SimFile/Ruim/Isim

**acceptance_assertions：** MBDN/CPHS 回退、MWI/CPHS MWI、CFIS/CFF 失败与部分写，分别断言 EF 和读缓存

---

## P2.6-T04 — CPHS/SPN/EONS 视图

- Owner: Card | status: PLANNED
- 硬前置 depends_on: P2.5-T01, P2.4-T01
- target_directory: `services/multisim/card/records`
- target_existing_files: 无
- permitted_scope: services/multisim/card/records/, services/multisim/test/cases/target/migration/p2_6_t04_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `SimFile::ProcessGetSpnCphsDone` @ services/sim/src/sim_file.cpp:1591
- `SimFile::ProcessGetSpnShortCphsDone` @ services/sim/src/sim_file.cpp:1610
- `SIMUtils::Cphs7bitConvertToString` @ services/sim/src/sim_utils.cpp:234
- `SimManager::GetSimEons` @ services/sim/src/sim_manager.cpp:915
- `SimManager::ObtainSpnCondition` @ services/sim/src/sim_manager.cpp:1166
- `SimFileManager::Init` @ services/sim/src/sim_file_manager.cpp:60
- `SimFileParse::ParseSpn` @ services/sim/src/sim_file_parse.cpp:30

**legacy_entry（入口）：**
- IccFile、PlmnFile、MccPool；SimManager::GetSimEons/ObtainSpnCondition

**acceptance_assertions：** 短名、长名和 OPL/PNN 顺序，复用 codec，搜网保留最终显示决策

---

## P2.7-T01 — 逐消费者移除废弃接缝

- Owner: Card | status: PLANNED
- 硬前置 depends_on: P1.4-T01, P1.4-T02, P2.3-T01, P2.3-T02, P2.6-T01, P2.6-T02, P2.6-T03, P2.6-T04, P5.1-T01, P5.1-T02, P5.2-T01, P5.2-T02
- target_directory: `services/multisim/card/runtime`
- target_existing_files: services/multisim/card/runtime/card_observation_runtime.cpp
- permitted_scope: services/multisim/card/runtime/, services/multisim/test/cases/target/migration/p2_7_t01_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `SimStateHandle::GetSimCardData` @ services/sim/src/sim_state_handle.cpp:640
- `SimStateHandle::ProcessIccCardState` @ services/sim/src/sim_state_handle.cpp:404
- `SimStateHandle::HandleSimAbsent` @ services/sim/src/sim_state_handle.cpp:453
- `IccFile::NotifyRegistrySimState` @ services/sim/src/icc_file.cpp:777
- `SimFileManager::InitSimFile` @ services/sim/src/sim_file_manager.cpp:113
- `SimFileManager::InitIccFileController` @ services/sim/src/sim_file_manager.cpp:154
- `SimFileManager::ChangeSimFileByCardType` @ services/sim/src/sim_file_manager.cpp:927
- `SimFileManager::Init` @ services/sim/src/sim_file_manager.cpp:60
- `IccFileController::ObtainBinaryFile` @ services/sim/src/icc_file_controller.cpp:338
- `IccFileController::ObtainBinaryFile` @ services/sim/src/icc_file_controller.cpp:358
- `SimFile::LoadSimFiles` @ services/sim/src/sim_file.cpp:391
- `SimFile::ProcessIccReady` @ services/sim/src/sim_file.cpp:283
- `SimFile::ProcessEvent` @ services/sim/src/sim_file.cpp:176
- `TelRilSim::GetSimIOResponse` @ services/tel_ril/src/tel_ril_sim.cpp:78
- `SimFile::OnAllFilesFetched` @ services/sim/src/sim_file.cpp:259
- `SimFileManager::HandleIccRefresh` @ services/sim/src/sim_file_manager.cpp:809
- `SimFile::ProcessIccRefresh` @ services/sim/src/sim_file.cpp:212
- `SimFile::ProcessObtainIMSIDone` @ services/sim/src/sim_file.cpp:1044
- `SimFile::ProcessReloadImsi` @ services/sim/src/sim_file.cpp:1031
- `SimManager::GetSimState` @ services/sim/src/sim_manager.cpp:208
- `SimStateHandle::ProcessEvent` @ services/sim/src/sim_state_handle.cpp:850
- `SimStateManager::UnlockPin` @ services/sim/src/sim_state_manager.cpp:199
- `RadioProtocolController::ProcessSetRadioProtocolTimeout` @ services/sim/src/radio_protocol_controller.cpp:251
- `TelRilBase::CreateTelRilRequest` @ services/tel_ril/src/tel_ril_base.cpp:47

**legacy_entry（入口）：**
- SimStateHandle::GetSimCardData/ProcessIccCardState/HandleSimAbsent
- SimFileManager::InitSimFile/InitIccFileController/ChangeSimFileByCardType
- SimFile/IsimFile/RuimFile；IccFileController
- SimFile::ProcessIccRefresh；SimFileManager::HandleIccRefresh；IccFile
- SimManager→SimFileManager→IccFile/具体 File
- TelRilBase requestMap；SimStateHandle/Manager；RadioProtocolController

**acceptance_assertions：** 按引用、GN、产物和运行验证依赖为零再删；保留仍承担消费的窄端口

---

## P3.1-T01 — 普通激活与 force

- Owner: Account | status: PLANNED
- 硬前置 depends_on: P2.1-T02, P2.2-T02, P3.4-T01
- target_directory: `services/multisim/account/activation`
- target_existing_files: 无
- permitted_scope: services/multisim/account/activation/, services/multisim/test/cases/target/migration/p3_1_t01_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `MultiSimController::SetActiveSim` @ services/sim/src/multi_sim_controller.cpp:1037
- `MultiSimController::SetActiveSimSatellite` @ services/sim/src/multi_sim_controller.cpp:1056
- `MultiSimController::SetActiveCommonSim` @ services/sim/src/multi_sim_controller.cpp:991
- `RadioProtocolController::Init` @ services/sim/src/radio_protocol_controller.cpp:32
- `MultiSimController::SetPrimarySlotId` @ services/sim/src/multi_sim_controller.cpp:1494
- `StkManager::SendTerminalResponseCmd` @ services/sim/src/stk_manager.cpp:63
- `SimManager::NotifySimSlotsMapping` @ services/sim/src/sim_manager.cpp:1608

**legacy_entry（入口）：**
- MultiSimController::SetActiveSim/SetActiveSimSatellite/SetActiveCommonSim
- TelephonyExtWrapper；MultiSimHelper；各 Manager Hook

**acceptance_assertions：** 原返回、设备执行和 active 持久化分开；force 不增加写入

---

## P3.1-T02 — 卫星/厂商与失败恢复

- Owner: Account | status: PLANNED
- 硬前置 depends_on: P2.1-T02, P2.2-T02, P3.4-T01
- target_directory: `services/multisim/account/activation`
- target_existing_files: 无
- permitted_scope: services/multisim/account/activation/, services/multisim/test/cases/target/migration/p3_1_t02_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `MultiSimController::SetActiveSim` @ services/sim/src/multi_sim_controller.cpp:1037
- `MultiSimController::SetActiveSimSatellite` @ services/sim/src/multi_sim_controller.cpp:1056
- `MultiSimController::SetActiveCommonSim` @ services/sim/src/multi_sim_controller.cpp:991
- `RadioProtocolController::Init` @ services/sim/src/radio_protocol_controller.cpp:32
- `MultiSimController::SetPrimarySlotId` @ services/sim/src/multi_sim_controller.cpp:1494
- `StkManager::SendTerminalResponseCmd` @ services/sim/src/stk_manager.cpp:63
- `SimManager::NotifySimSlotsMapping` @ services/sim/src/sim_manager.cpp:1608

**legacy_entry（入口）：**
- MultiSimController::SetActiveSim/SetActiveSimSatellite/SetActiveCommonSim
- TelephonyExtWrapper；MultiSimHelper；各 Manager Hook

**acceptance_assertions：** 检查真实 Hook、设备未完、旧恢复入口只执行一次

---

## P3.2-T01 — 逐键写域与初始化角色字段

- Owner: Role Assignment | status: PLANNED
- 硬前置 depends_on: P1.1-T02, P1.2-T02
- target_directory: `services/multisim/role_assignment`
- target_existing_files: services/multisim/role_assignment/assignment_service.cpp
- permitted_scope: services/multisim/role_assignment/, services/multisim/test/cases/target/migration/p3_2_t01_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `MultiSimController::GetTargetDefaultSimId` @ services/sim/src/multi_sim_controller.cpp:1393
- `MultiSimController::SetDefaultVoiceSlotId` @ services/sim/src/multi_sim_controller.cpp:1291
- `SimRdbHelper::SetDefaultVoiceCard` @ services/sim/src/sim_rdb_helper.cpp:290
- `SimRdbHelper::Insert` @ services/sim/src/sim_rdb_helper.cpp:97
- `MultiSimController::SetDefaultSmsSlotId` @ services/sim/src/multi_sim_controller.cpp:1350
- `MultiSimController::GetDefaultSmsSlotId` @ services/sim/src/multi_sim_controller.cpp:1334
- `SimRdbHelper::SetDefaultMessageCard` @ services/sim/src/sim_rdb_helper.cpp:310
- `MultiSimController::SetDefaultCellularDataSlotId` @ services/sim/src/multi_sim_controller.cpp:1417
- `MultiSimController::GetDefaultCellularDataSlotId` @ services/sim/src/multi_sim_controller.cpp:1412
- `MultiSimController::SaveDefaultCellularDataSlotIdInfo` @ services/sim/src/multi_sim_controller.cpp:1712
- `MultiSimController::SetPrimarySlotId` @ services/sim/src/multi_sim_controller.cpp:1494
- `MultiSimController::SavePrimarySlotIdInfo` @ services/sim/src/multi_sim_controller.cpp:1705
- `MultiSimController::CheckIfNeedSwitchMainSlotId` @ services/sim/src/multi_sim_controller.cpp:1118
- `RadioProtocolController::ProcessSetRadioProtocolTimeout` @ services/sim/src/radio_protocol_controller.cpp:251
- `RadioProtocolController::SetRadioProtocol` @ services/sim/src/radio_protocol_controller.cpp:104
- `RadioProtocolController::Init` @ services/sim/src/radio_protocol_controller.cpp:32
- `TelRilBase::CreateTelRilRequest` @ services/tel_ril/src/tel_ril_base.cpp:47
- `SimManager::SetDsdsMode` @ services/sim/src/sim_manager.cpp:637
- `SimManager::SwapM0M2SimCards` @ services/sim/src/sim_manager.cpp:1742
- `SimManager::NotifySimSlotsMapping` @ services/sim/src/sim_manager.cpp:1608

**legacy_entry（入口）：**
- MultiSimController::Get/SetDefaultVoiceSlotId/GetDefaultVoiceSimId
- MultiSimController::Get/SetDefaultSmsSlotId/GetDefaultSmsSimId
- MultiSimController::SetDefaultCellularDataSlotId/SaveDefaultCellularDataSlotIdInfo
- MultiSimController::SetPrimarySlotId/SavePrimarySlotIdInfo/CheckIfNeedSwitchMainSlotId
- RadioProtocolController::Get/SetRadioProtocol/Process*Communication
- MultiSimController/MultiSimHelper；SimManager::SetDsdsMode/SwapM0M2SimCards

**acceptance_assertions：** 建行、Reload 及独立 Voice/SMS/Data 并发，冲突拒绝顺序和 Provider 列

---

## P3.2-T02 — Core/eSIM 同偏好冲突

- Owner: Role Assignment | status: PLANNED
- 硬前置 depends_on: P1.1-T02, P1.2-T02
- target_directory: `services/multisim/role_assignment`
- target_existing_files: services/multisim/role_assignment/assignment_service.cpp
- permitted_scope: services/multisim/role_assignment/, services/multisim/test/cases/target/migration/p3_2_t02_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `MultiSimController::GetTargetDefaultSimId` @ services/sim/src/multi_sim_controller.cpp:1393
- `MultiSimController::SetDefaultVoiceSlotId` @ services/sim/src/multi_sim_controller.cpp:1291
- `SimRdbHelper::SetDefaultVoiceCard` @ services/sim/src/sim_rdb_helper.cpp:290
- `SimRdbHelper::Insert` @ services/sim/src/sim_rdb_helper.cpp:97
- `MultiSimController::SetDefaultSmsSlotId` @ services/sim/src/multi_sim_controller.cpp:1350
- `MultiSimController::GetDefaultSmsSlotId` @ services/sim/src/multi_sim_controller.cpp:1334
- `SimRdbHelper::SetDefaultMessageCard` @ services/sim/src/sim_rdb_helper.cpp:310
- `MultiSimController::SetDefaultCellularDataSlotId` @ services/sim/src/multi_sim_controller.cpp:1417
- `MultiSimController::GetDefaultCellularDataSlotId` @ services/sim/src/multi_sim_controller.cpp:1412
- `MultiSimController::SaveDefaultCellularDataSlotIdInfo` @ services/sim/src/multi_sim_controller.cpp:1712
- `MultiSimController::SetPrimarySlotId` @ services/sim/src/multi_sim_controller.cpp:1494
- `MultiSimController::SavePrimarySlotIdInfo` @ services/sim/src/multi_sim_controller.cpp:1705
- `MultiSimController::CheckIfNeedSwitchMainSlotId` @ services/sim/src/multi_sim_controller.cpp:1118
- `RadioProtocolController::ProcessSetRadioProtocolTimeout` @ services/sim/src/radio_protocol_controller.cpp:251
- `RadioProtocolController::SetRadioProtocol` @ services/sim/src/radio_protocol_controller.cpp:104
- `RadioProtocolController::Init` @ services/sim/src/radio_protocol_controller.cpp:32
- `TelRilBase::CreateTelRilRequest` @ services/tel_ril/src/tel_ril_base.cpp:47
- `SimManager::SetDsdsMode` @ services/sim/src/sim_manager.cpp:637
- `SimManager::SwapM0M2SimCards` @ services/sim/src/sim_manager.cpp:1742
- `SimManager::NotifySimSlotsMapping` @ services/sim/src/sim_manager.cpp:1608

**legacy_entry（入口）：**
- MultiSimController::Get/SetDefaultVoiceSlotId/GetDefaultVoiceSimId
- MultiSimController::Get/SetDefaultSmsSlotId/GetDefaultSmsSimId
- MultiSimController::SetDefaultCellularDataSlotId/SaveDefaultCellularDataSlotIdInfo
- MultiSimController::SetPrimarySlotId/SavePrimarySlotIdInfo/CheckIfNeedSwitchMainSlotId
- RadioProtocolController::Get/SetRadioProtocol/Process*Communication
- MultiSimController/MultiSimHelper；SimManager::SetDsdsMode/SwapM0M2SimCards

**acceptance_assertions：** 原写票、迟到收据、角色投影在通知前可见

---

## P3.3-T01 — B/C1 阶段成功与恢复

- Owner: Role Assignment | status: PLANNED
- 硬前置 depends_on: P2.2-T02, P3.2-T01, P3.2-T02, P3.4-T01, P3.4-T02
- target_directory: `services/multisim/role_assignment/primary`
- target_existing_files: 无
- permitted_scope: services/multisim/role_assignment/primary/, services/multisim/test/cases/target/migration/p3_3_t01_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `MultiSimController::SetPrimarySlotId` @ services/sim/src/multi_sim_controller.cpp:1494
- `MultiSimController::SavePrimarySlotIdInfo` @ services/sim/src/multi_sim_controller.cpp:1705
- `MultiSimController::CheckIfNeedSwitchMainSlotId` @ services/sim/src/multi_sim_controller.cpp:1118
- `RadioProtocolController::ProcessSetRadioProtocolTimeout` @ services/sim/src/radio_protocol_controller.cpp:251
- `RadioProtocolController::SetRadioProtocol` @ services/sim/src/radio_protocol_controller.cpp:104
- `RadioProtocolController::Init` @ services/sim/src/radio_protocol_controller.cpp:32
- `TelRilBase::CreateTelRilRequest` @ services/tel_ril/src/tel_ril_base.cpp:47
- `SimManager::SetDsdsMode` @ services/sim/src/sim_manager.cpp:637
- `SimManager::SwapM0M2SimCards` @ services/sim/src/sim_manager.cpp:1742
- `SimManager::NotifySimSlotsMapping` @ services/sim/src/sim_manager.cpp:1608

**legacy_entry（入口）：**
- MultiSimController::SetPrimarySlotId/SavePrimarySlotIdInfo/CheckIfNeedSwitchMainSlotId
- RadioProtocolController::Get/SetRadioProtocol/Process*Communication
- MultiSimController/MultiSimHelper；SimManager::SetDsdsMode/SwapM0M2SimCards

**acceptance_assertions：** 原返回和 CHECK/UPDATE/COMPLETE 偏序，旧相应结果不得完成新轮

---

## P3.3-T02 — DSDS/M0/M2 与厂商换槽

- Owner: Role Assignment | status: PLANNED
- 硬前置 depends_on: P2.2-T02, P3.2-T01, P3.2-T02, P3.4-T01, P3.4-T02
- target_directory: `services/multisim/role_assignment/primary`
- target_existing_files: 无
- permitted_scope: services/multisim/role_assignment/primary/, services/multisim/test/cases/target/migration/p3_3_t02_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `MultiSimController::SetPrimarySlotId` @ services/sim/src/multi_sim_controller.cpp:1494
- `MultiSimController::SavePrimarySlotIdInfo` @ services/sim/src/multi_sim_controller.cpp:1705
- `MultiSimController::CheckIfNeedSwitchMainSlotId` @ services/sim/src/multi_sim_controller.cpp:1118
- `RadioProtocolController::ProcessSetRadioProtocolTimeout` @ services/sim/src/radio_protocol_controller.cpp:251
- `RadioProtocolController::SetRadioProtocol` @ services/sim/src/radio_protocol_controller.cpp:104
- `RadioProtocolController::Init` @ services/sim/src/radio_protocol_controller.cpp:32
- `TelRilBase::CreateTelRilRequest` @ services/tel_ril/src/tel_ril_base.cpp:47
- `SimManager::SetDsdsMode` @ services/sim/src/sim_manager.cpp:637
- `SimManager::SwapM0M2SimCards` @ services/sim/src/sim_manager.cpp:1742
- `SimManager::NotifySimSlotsMapping` @ services/sim/src/sim_manager.cpp:1608

**legacy_entry（入口）：**
- MultiSimController::SetPrimarySlotId/SavePrimarySlotIdInfo/CheckIfNeedSwitchMainSlotId
- RadioProtocolController::Get/SetRadioProtocol/Process*Communication
- MultiSimController/MultiSimHelper；SimManager::SetDsdsMode/SwapM0M2SimCards

**acceptance_assertions：** 区分产品拓扑、旧通知/参数恢复和真实设备稳定；沿旧策略验证是否重试

---

## P3.4-T01 — 原生成员和路由冻结

- Owner: Device | status: PLANNED
- 硬前置 depends_on: P2.2-T01
- target_directory: `services/multisim/device/radio`
- target_existing_files: 无
- permitted_scope: services/multisim/device/radio/, services/multisim/test/cases/target/migration/p3_4_t01_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `MultiSimController::SetActiveSim` @ services/sim/src/multi_sim_controller.cpp:1037
- `MultiSimController::SetActiveSimSatellite` @ services/sim/src/multi_sim_controller.cpp:1056
- `MultiSimController::SetActiveCommonSim` @ services/sim/src/multi_sim_controller.cpp:991
- `RadioProtocolController::Init` @ services/sim/src/radio_protocol_controller.cpp:32
- `RadioProtocolController::SetRadioProtocol` @ services/sim/src/radio_protocol_controller.cpp:104
- `RadioProtocolController::ProcessSetRadioProtocolTimeout` @ services/sim/src/radio_protocol_controller.cpp:251
- `TelRilBase::CreateTelRilRequest` @ services/tel_ril/src/tel_ril_base.cpp:47
- `SimManager::SetDsdsMode` @ services/sim/src/sim_manager.cpp:637
- `SimManager::SwapM0M2SimCards` @ services/sim/src/sim_manager.cpp:1742
- `SimManager::NotifySimSlotsMapping` @ services/sim/src/sim_manager.cpp:1608
- `MultiSimController::SetPrimarySlotId` @ services/sim/src/multi_sim_controller.cpp:1494
- `StkManager::SendTerminalResponseCmd` @ services/sim/src/stk_manager.cpp:63

**legacy_entry（入口）：**
- MultiSimController::SetActiveSim/SetActiveSimSatellite/SetActiveCommonSim
- RadioProtocolController::Get/SetRadioProtocol/Process*Communication
- MultiSimController/MultiSimHelper；SimManager::SetDsdsMode/SwapM0M2SimCards
- TelephonyExtWrapper；MultiSimHelper；各 Manager Hook

**acceptance_assertions：** 逐成员记录请求、路由及会话，匹配协议成员数

---

## P3.4-T02 — Radio 交接与真设备结束

- Owner: Device | status: PLANNED
- 硬前置 depends_on: P2.2-T01, P3.4-T01
- target_directory: `services/multisim/device/radio`
- target_existing_files: 无
- permitted_scope: services/multisim/device/radio/, services/multisim/test/cases/target/migration/p3_4_t02_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `MultiSimController::SetActiveSim` @ services/sim/src/multi_sim_controller.cpp:1037
- `MultiSimController::SetActiveSimSatellite` @ services/sim/src/multi_sim_controller.cpp:1056
- `MultiSimController::SetActiveCommonSim` @ services/sim/src/multi_sim_controller.cpp:991
- `RadioProtocolController::Init` @ services/sim/src/radio_protocol_controller.cpp:32
- `RadioProtocolController::SetRadioProtocol` @ services/sim/src/radio_protocol_controller.cpp:104
- `RadioProtocolController::ProcessSetRadioProtocolTimeout` @ services/sim/src/radio_protocol_controller.cpp:251
- `TelRilBase::CreateTelRilRequest` @ services/tel_ril/src/tel_ril_base.cpp:47
- `SimManager::SetDsdsMode` @ services/sim/src/sim_manager.cpp:637
- `SimManager::SwapM0M2SimCards` @ services/sim/src/sim_manager.cpp:1742
- `SimManager::NotifySimSlotsMapping` @ services/sim/src/sim_manager.cpp:1608
- `MultiSimController::SetPrimarySlotId` @ services/sim/src/multi_sim_controller.cpp:1494
- `StkManager::SendTerminalResponseCmd` @ services/sim/src/stk_manager.cpp:63

**legacy_entry（入口）：**
- MultiSimController::SetActiveSim/SetActiveSimSatellite/SetActiveCommonSim
- RadioProtocolController::Get/SetRadioProtocol/Process*Communication
- MultiSimController/MultiSimHelper；SimManager::SetDsdsMode/SwapM0M2SimCards
- TelephonyExtWrapper；MultiSimHelper；各 Manager Hook

**acceptance_assertions：** 锁外接交、早回/晚回、部分提交或终止，拒绝重复执行

---

## P3.5-T01 — Voice/SMS 清除及回退

- Owner: Role Assignment | status: PLANNED
- 硬前置 depends_on: P3.2-T01, P3.2-T02
- target_directory: `services/multisim/role_assignment`
- target_existing_files: services/multisim/role_assignment/assignment_service.cpp
- permitted_scope: services/multisim/role_assignment/, services/multisim/test/cases/target/migration/p3_5_t01_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `MultiSimController::GetTargetDefaultSimId` @ services/sim/src/multi_sim_controller.cpp:1393
- `MultiSimController::SetDefaultVoiceSlotId` @ services/sim/src/multi_sim_controller.cpp:1291
- `SimRdbHelper::SetDefaultVoiceCard` @ services/sim/src/sim_rdb_helper.cpp:290
- `SimRdbHelper::Insert` @ services/sim/src/sim_rdb_helper.cpp:97
- `MultiSimController::SetDefaultSmsSlotId` @ services/sim/src/multi_sim_controller.cpp:1350
- `MultiSimController::GetDefaultSmsSlotId` @ services/sim/src/multi_sim_controller.cpp:1334
- `SimRdbHelper::SetDefaultMessageCard` @ services/sim/src/sim_rdb_helper.cpp:310
- `MultiSimController::SetDefaultCellularDataSlotId` @ services/sim/src/multi_sim_controller.cpp:1417
- `MultiSimController::GetDefaultCellularDataSlotId` @ services/sim/src/multi_sim_controller.cpp:1412
- `MultiSimController::SaveDefaultCellularDataSlotIdInfo` @ services/sim/src/multi_sim_controller.cpp:1712

**legacy_entry（入口）：**
- MultiSimController::Get/SetDefaultVoiceSlotId/GetDefaultVoiceSimId
- MultiSimController::Get/SetDefaultSmsSlotId/GetDefaultSmsSimId
- MultiSimController::SetDefaultCellularDataSlotId/SaveDefaultCellularDataSlotIdInfo

**acceptance_assertions：** 无选卡、条件变更、Provider 失败；断言清除值与查询结果

---

## P3.5-T02 — Data 初始化恢复与通知

- Owner: Role Assignment | status: PLANNED
- 硬前置 depends_on: P3.2-T01, P3.2-T02
- target_directory: `services/multisim/role_assignment`
- target_existing_files: services/multisim/role_assignment/assignment_service.cpp
- permitted_scope: services/multisim/role_assignment/, services/multisim/test/cases/target/migration/p3_5_t02_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `MultiSimController::GetTargetDefaultSimId` @ services/sim/src/multi_sim_controller.cpp:1393
- `MultiSimController::SetDefaultVoiceSlotId` @ services/sim/src/multi_sim_controller.cpp:1291
- `SimRdbHelper::SetDefaultVoiceCard` @ services/sim/src/sim_rdb_helper.cpp:290
- `SimRdbHelper::Insert` @ services/sim/src/sim_rdb_helper.cpp:97
- `MultiSimController::SetDefaultSmsSlotId` @ services/sim/src/multi_sim_controller.cpp:1350
- `MultiSimController::GetDefaultSmsSlotId` @ services/sim/src/multi_sim_controller.cpp:1334
- `SimRdbHelper::SetDefaultMessageCard` @ services/sim/src/sim_rdb_helper.cpp:310
- `MultiSimController::SetDefaultCellularDataSlotId` @ services/sim/src/multi_sim_controller.cpp:1417
- `MultiSimController::GetDefaultCellularDataSlotId` @ services/sim/src/multi_sim_controller.cpp:1412
- `MultiSimController::SaveDefaultCellularDataSlotIdInfo` @ services/sim/src/multi_sim_controller.cpp:1712

**legacy_entry（入口）：**
- MultiSimController::Get/SetDefaultVoiceSlotId/GetDefaultVoiceSimId
- MultiSimController::Get/SetDefaultSmsSlotId/GetDefaultSmsSimId
- MultiSimController::SetDefaultCellularDataSlotId/SaveDefaultCellularDataSlotIdInfo

**acceptance_assertions：** 原系统参数、有效角色、恢复顺序和最终 Registry 广播

---

## P4.1-T01 — ADN/FDN 读取与写入

- Owner: Card | status: PLANNED
- 硬前置 depends_on: P2.3-T01, P2.5-T02, P2.6-T01
- target_directory: `services/multisim/card/phonebook`
- target_existing_files: 无
- permitted_scope: services/multisim/card/phonebook/, services/multisim/test/cases/target/migration/p4_1_t01_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `IccDiallingNumbersManager::QueryIccDiallingNumbers` @ services/sim/src/icc_dialling_numbers_manager.cpp:301

**legacy_entry（入口）：**
- IccDiallingNumbersManager/Cache/Handler

**acceptance_assertions：** 记录号边界、PIN2 错误、容量、原返回编码

---

## P4.1-T02 — PBR/ANR/IAP 多 EF 部分写

- Owner: Card | status: PLANNED
- 硬前置 depends_on: P2.3-T01, P2.5-T02, P2.6-T01
- target_directory: `services/multisim/card/phonebook`
- target_existing_files: 无
- permitted_scope: services/multisim/card/phonebook/, services/multisim/test/cases/target/migration/p4_1_t02_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `UsimDiallingNumbersService::StartLoadByPbrFiles` @ services/sim/src/usim_dialling_numbers_service.cpp:130

**legacy_entry（入口）：**
- UsimDiallingNumbersService

**acceptance_assertions：** 逐步错误、已写字段可见性、重复调用；不补造回滚

---

## P4.2-T01 — 短信读取与容量

- Owner: Card | status: PLANNED
- 硬前置 depends_on: P2.5-T02, P2.6-T01
- target_directory: `services/multisim/card/sms_storage`
- target_existing_files: 无
- permitted_scope: services/multisim/card/sms_storage/, services/multisim/test/cases/target/migration/p4_2_t01_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `SimSmsManager::AddSmsToIcc` @ services/sim/src/sim_sms_manager.cpp:65
- `SimSmsManager::UpdateSmsIcc` @ services/sim/src/sim_sms_manager.cpp:77
- `SimSmsManager::DelSmsIcc` @ services/sim/src/sim_sms_manager.cpp:89
- `SimSmsManager::ObtainAllSmsOfIcc` @ services/sim/src/sim_sms_manager.cpp:101
- `SimSmsController::ProcessEvent` @ services/sim/src/sim_sms_controller.cpp:30
- `SimSmsController::AddSmsToIcc` @ services/sim/src/sim_sms_controller.cpp:197

**legacy_entry（入口）：**
- SimSmsManager/SimSmsController

**acceptance_assertions：** 卡型、空记录、错误索引与实际可用容量

---

## P4.2-T02 — 短信增删改与满卡

- Owner: Card | status: PLANNED
- 硬前置 depends_on: P2.5-T02, P2.6-T01
- target_directory: `services/multisim/card/sms_storage`
- target_existing_files: 无
- permitted_scope: services/multisim/card/sms_storage/, services/multisim/test/cases/target/migration/p4_2_t02_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `SimSmsManager::AddSmsToIcc` @ services/sim/src/sim_sms_manager.cpp:65
- `SimSmsManager::UpdateSmsIcc` @ services/sim/src/sim_sms_manager.cpp:77
- `SimSmsManager::DelSmsIcc` @ services/sim/src/sim_sms_manager.cpp:89
- `SimSmsManager::ObtainAllSmsOfIcc` @ services/sim/src/sim_sms_manager.cpp:101
- `SimSmsController::ProcessEvent` @ services/sim/src/sim_sms_controller.cpp:30
- `SimSmsController::AddSmsToIcc` @ services/sim/src/sim_sms_controller.cpp:197

**legacy_entry（入口）：**
- SimSmsManager/SimSmsController

**acceptance_assertions：** 满容量、记录变更、异步失败与读回

---

## P4.3-T01 — Envelope、Terminal Response、Call Setup

- Owner: Card | status: PLANNED
- 硬前置 depends_on: P2.1-T01
- target_directory: `services/multisim/card/stk`
- target_existing_files: 无
- permitted_scope: services/multisim/card/stk/, services/multisim/test/cases/target/migration/p4_3_t01_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `StkManager::SendEnvelopeCmd` @ services/sim/src/stk_manager.cpp:52
- `StkManager::SendTerminalResponseCmd` @ services/sim/src/stk_manager.cpp:63
- `StkManager::SendCallSetupRequestResult` @ services/sim/src/stk_manager.cpp:84
- `StkController::ProcessEvent` @ services/sim/src/stk_controller.cpp:276
- `StkController::OnSendRilSessionEnd` @ services/sim/src/stk_controller.cpp:373
- `StkController::OnIccStateChanged` @ services/sim/src/stk_controller.cpp:344

**legacy_entry（入口）：**
- StkManager/StkController
- StkController::ProcessEvent/OnSendRilSessionEnd/OnIccStateChanged

**acceptance_assertions：** 槽位、卡态、失败返回与 RIL 顺序

---

## P4.3-T02 — 主动事件和 SessionEnd

- Owner: Card | status: PLANNED
- 硬前置 depends_on: P2.1-T01
- target_directory: `services/multisim/card/stk`
- target_existing_files: 无
- permitted_scope: services/multisim/card/stk/, services/multisim/test/cases/target/migration/p4_3_t02_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `StkManager::SendEnvelopeCmd` @ services/sim/src/stk_manager.cpp:52
- `StkManager::SendTerminalResponseCmd` @ services/sim/src/stk_manager.cpp:63
- `StkManager::SendCallSetupRequestResult` @ services/sim/src/stk_manager.cpp:84
- `StkController::ProcessEvent` @ services/sim/src/stk_controller.cpp:276
- `StkController::OnSendRilSessionEnd` @ services/sim/src/stk_controller.cpp:373
- `StkController::OnIccStateChanged` @ services/sim/src/stk_controller.cpp:344

**legacy_entry（入口）：**
- StkManager/StkController
- StkController::ProcessEvent/OnSendRilSessionEnd/OnIccStateChanged

**acceptance_assertions：** 订阅/注销、换卡和迟到事件，验证 STK/EXT 输出

---

## P4.4-T01 — 配置加载、APN 重试与重连

- Owner: Card | status: PLANNED
- 硬前置 depends_on: P2.6-T01
- target_directory: `services/multisim/card/carrier/config`
- target_existing_files: 无
- permitted_scope: services/multisim/card/carrier/config/, services/multisim/test/cases/target/migration/p4_4_t01_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `SimAccountManager::Init` @ services/sim/src/sim_account_manager.cpp:42
- `OperatorConfigCache::LoadOperatorConfig` @ services/sim/src/operator_config_cache.cpp:199
- `OperatorConfigCache::AnnounceOperatorConfigChanged` @ services/sim/src/operator_config_cache.cpp:423
- `OperatorConfigCache::notifyInitApnConfigs` @ services/sim/src/operator_config_cache.cpp:390
- `PdpProfileRdbHelper::notifyInitApnConfigs` @ services/sim/src/pdp_profile_rdb_helper.cpp:42
- `MultiSimController::SaveImsSwitch` @ services/sim/src/multi_sim_controller.cpp:1956
- `MultiSimController::QueryImsSwitch` @ services/sim/src/multi_sim_controller.cpp:1970
- `SimAccountManager::UpdateImsCapFromChip` @ services/sim/src/sim_account_manager.cpp:134
- `SimRdbHelper::Insert` @ services/sim/src/sim_rdb_helper.cpp:97

**legacy_entry（入口）：**
- SimAccountManager；OperatorConfigCache
- OperatorConfigCache::notifyInitApnConfigs；PdpProfileRdbHelper
- MultiSimController::SaveImsSwitch/QueryImsSwitch；SimAccountManager::UpdateImsCapFromChip

**acceptance_assertions：** 当前用户、缓存缺失、Provider 断连/重连到真实重试责任

---

## P4.4-T02 — IMS 芯片能力观察

- Owner: Card | status: PLANNED
- 硬前置 depends_on: P2.6-T01
- target_directory: `services/multisim/card/carrier/config`
- target_existing_files: 无
- permitted_scope: services/multisim/card/carrier/config/, services/multisim/test/cases/target/migration/p4_4_t02_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `SimAccountManager::Init` @ services/sim/src/sim_account_manager.cpp:42
- `OperatorConfigCache::LoadOperatorConfig` @ services/sim/src/operator_config_cache.cpp:199
- `OperatorConfigCache::AnnounceOperatorConfigChanged` @ services/sim/src/operator_config_cache.cpp:423
- `OperatorConfigCache::notifyInitApnConfigs` @ services/sim/src/operator_config_cache.cpp:390
- `PdpProfileRdbHelper::notifyInitApnConfigs` @ services/sim/src/pdp_profile_rdb_helper.cpp:42
- `MultiSimController::SaveImsSwitch` @ services/sim/src/multi_sim_controller.cpp:1956
- `MultiSimController::QueryImsSwitch` @ services/sim/src/multi_sim_controller.cpp:1970
- `SimAccountManager::UpdateImsCapFromChip` @ services/sim/src/sim_account_manager.cpp:134
- `SimRdbHelper::Insert` @ services/sim/src/sim_rdb_helper.cpp:97

**legacy_entry（入口）：**
- SimAccountManager；OperatorConfigCache
- OperatorConfigCache::notifyInitApnConfigs；PdpProfileRdbHelper
- MultiSimController::SaveImsSwitch/QueryImsSwitch；SimAccountManager::UpdateImsCapFromChip

**acceptance_assertions：** 区分芯片能力、用户偏好和账户写权，验证重启与重复触发

---

## P4.5-T01 — 规则解析与 OpKey 匹配

- Owner: Card | status: PLANNED
- 硬前置 depends_on: P2.4-T02, P2.6-T04
- target_directory: `services/multisim/card/carrier/matching`
- target_existing_files: 无
- permitted_scope: services/multisim/card/carrier/matching/, services/multisim/test/cases/target/migration/p4_5_t01_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `SimFile::ProcessGetSpnCphsDone` @ services/sim/src/sim_file.cpp:1591
- `SimFile::ProcessGetSpnShortCphsDone` @ services/sim/src/sim_file.cpp:1610
- `SIMUtils::Cphs7bitConvertToString` @ services/sim/src/sim_utils.cpp:234
- `SimManager::GetSimEons` @ services/sim/src/sim_manager.cpp:915
- `SimManager::ObtainSpnCondition` @ services/sim/src/sim_manager.cpp:1166
- `SimFileManager::Init` @ services/sim/src/sim_file_manager.cpp:60
- `SimFileParse::ParseSpn` @ services/sim/src/sim_file_parse.cpp:30
- `OperatorConfigLoader::LoadOpKeyOnMccMnc` @ services/sim/src/operator_config_loader.cpp:67
- `OperatorConfigLoader::InsertOpkeyToSimDb` @ services/sim/src/operator_config_loader.cpp:102
- `SimStateTracker::ProcessSimRecordLoad` @ services/sim/src/sim_state_tracker.cpp:53
- `CardFileDetectManager::SaveCardFileDetectData` @ services/sim/src/card_file_detect_manager.cpp:127
- `CardFileDetectManager::GetAllSimCardInfo` @ services/sim/src/card_file_detect_manager.cpp:148
- `SimManager::OnInit` @ services/sim/src/sim_manager.cpp:70

**legacy_entry（入口）：**
- IccFile、PlmnFile、MccPool；SimManager::GetSimEons/ObtainSpnCondition
- SimStateTracker、OperatorConfigLoader、OperatorMatchingRule、OperatorFileParser
- CardFileDetectManager::SaveCardFileDetectData/GetAllSimCardInfo

**acceptance_assertions：** 缺字段、规则优先级、MCC/MNC/IMSI/SPN 组合和不匹配

---

## P4.5-T02 — 卡参数与账户观察

- Owner: Card | status: PLANNED
- 硬前置 depends_on: P2.4-T02, P2.6-T04
- target_directory: `services/multisim/card/carrier/matching`
- target_existing_files: 无
- permitted_scope: services/multisim/card/carrier/matching/, services/multisim/test/cases/target/migration/p4_5_t02_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `SimFile::ProcessGetSpnCphsDone` @ services/sim/src/sim_file.cpp:1591
- `SimFile::ProcessGetSpnShortCphsDone` @ services/sim/src/sim_file.cpp:1610
- `SIMUtils::Cphs7bitConvertToString` @ services/sim/src/sim_utils.cpp:234
- `SimManager::GetSimEons` @ services/sim/src/sim_manager.cpp:915
- `SimManager::ObtainSpnCondition` @ services/sim/src/sim_manager.cpp:1166
- `SimFileManager::Init` @ services/sim/src/sim_file_manager.cpp:60
- `SimFileParse::ParseSpn` @ services/sim/src/sim_file_parse.cpp:30
- `OperatorConfigLoader::LoadOpKeyOnMccMnc` @ services/sim/src/operator_config_loader.cpp:67
- `OperatorConfigLoader::InsertOpkeyToSimDb` @ services/sim/src/operator_config_loader.cpp:102
- `SimStateTracker::ProcessSimRecordLoad` @ services/sim/src/sim_state_tracker.cpp:53
- `CardFileDetectManager::SaveCardFileDetectData` @ services/sim/src/card_file_detect_manager.cpp:127
- `CardFileDetectManager::GetAllSimCardInfo` @ services/sim/src/card_file_detect_manager.cpp:148
- `SimManager::OnInit` @ services/sim/src/sim_manager.cpp:70

**legacy_entry（入口）：**
- IccFile、PlmnFile、MccPool；SimManager::GetSimEons/ObtainSpnCondition
- SimStateTracker、OperatorConfigLoader、OperatorMatchingRule、OperatorFileParser
- CardFileDetectManager::SaveCardFileDetectData/GetAllSimCardInfo

**acceptance_assertions：** 观察带来源/代次；仅 Account 接纳落库，验证用户切换与旧观察

---

## P4.6-T01 — ARA-M 规则与证书匹配

- Owner: Card | status: PLANNED
- 硬前置 depends_on: P2.4-T02, P5.1-T02
- target_directory: `services/multisim/card/carrier/privilege`
- target_existing_files: 无
- permitted_scope: services/multisim/card/carrier/privilege/, services/multisim/test/cases/target/migration/p4_6_t01_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `IccOperatorPrivilegeController::HasOperatorPrivileges` @ services/sim/src/icc_operator_privilege_controller.cpp:198
- `IccOperatorPrivilegeController::HasOperatorPrivileges` @ services/sim/src/icc_operator_privilege_controller.cpp:205

**legacy_entry（入口）：**
- IccOperatorPrivilegeController/Rule

**acceptance_assertions：** 空/坏 TLV、规则顺序、身份和权限输出

---

## P4.6-T02 — ARA-M 通道与退订

- Owner: Card | status: PLANNED
- 硬前置 depends_on: P2.4-T02, P5.1-T02
- target_directory: `services/multisim/card/carrier/privilege`
- target_existing_files: 无
- permitted_scope: services/multisim/card/carrier/privilege/, services/multisim/test/cases/target/migration/p4_6_t02_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `IccOperatorPrivilegeController::HasOperatorPrivileges` @ services/sim/src/icc_operator_privilege_controller.cpp:198
- `IccOperatorPrivilegeController::HasOperatorPrivileges` @ services/sim/src/icc_operator_privilege_controller.cpp:205

**legacy_entry（入口）：**
- IccOperatorPrivilegeController/Rule

**acceptance_assertions：** 资源共享、失败关闭、重入与换卡，设备结束后复用

---

## P5.1-T01 — 开通道与同 AID 复用

- Owner: Card | status: PLANNED
- 硬前置 depends_on: P2.1-T02, P2.2-T02
- target_directory: `services/multisim/card/esim/channel`
- target_existing_files: 无
- permitted_scope: services/multisim/card/esim/channel/, services/multisim/test/cases/target/migration/p5_1_t01_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `EsimFile::ObtainChannelSuccessExclusive` @ services/sim/src/esim_file.cpp:77
- `EsimFile::ObtainChannelSuccessAllowSameAidReuse` @ services/sim/src/esim_file.cpp:107
- `EsimFile::ProcessEsimOpenChannelDone` @ services/sim/src/esim_file.cpp:391
- `EsimFile::SyncCloseChannel` @ services/sim/src/esim_file.cpp:134
- `EsimFile::SendApduData` @ services/sim/src/esim_file.cpp:1608
- `TelRilBase::CreateTelRilRequest` @ services/tel_ril/src/tel_ril_base.cpp:47
- `EsimManager::OnInit` @ services/sim/src/esim_manager.cpp:35
- `EsimManager::OnInit` @ services/sim/src/esim_manager.cpp:450
- `EsimFile::ProcessListNotifications` @ services/sim/src/esim_file.cpp:2276

**legacy_entry（入口）：**
- EsimFile::ObtainChannelSuccessExclusive/SendApduData/SyncCloseChannel
- EsimManager 低优先级组→EsimFile::*Notifications

**acceptance_assertions：** 失败也结清等待；迟到成功走原清理，通道合法性另验

---

## P5.1-T02 — APDU 与关闭

- Owner: Card | status: PLANNED
- 硬前置 depends_on: P2.1-T02, P2.2-T02, P5.1-T01
- target_directory: `services/multisim/card/esim/channel`
- target_existing_files: 无
- permitted_scope: services/multisim/card/esim/channel/, services/multisim/test/cases/target/migration/p5_1_t02_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `EsimFile::ObtainChannelSuccessExclusive` @ services/sim/src/esim_file.cpp:77
- `EsimFile::ObtainChannelSuccessAllowSameAidReuse` @ services/sim/src/esim_file.cpp:107
- `EsimFile::ProcessEsimOpenChannelDone` @ services/sim/src/esim_file.cpp:391
- `EsimFile::SyncCloseChannel` @ services/sim/src/esim_file.cpp:134
- `EsimFile::SendApduData` @ services/sim/src/esim_file.cpp:1608
- `TelRilBase::CreateTelRilRequest` @ services/tel_ril/src/tel_ril_base.cpp:47
- `EsimManager::OnInit` @ services/sim/src/esim_manager.cpp:35
- `EsimManager::OnInit` @ services/sim/src/esim_manager.cpp:450
- `EsimFile::ProcessListNotifications` @ services/sim/src/esim_file.cpp:2276

**legacy_entry（入口）：**
- EsimFile::ObtainChannelSuccessExclusive/SendApduData/SyncCloseChannel
- EsimManager 低优先级组→EsimFile::*Notifications

**acceptance_assertions：** 真实资源共享、分片、失败 Close、晚 Close、重复 Stop

---

## P5.2-T01 — EID、库存、Port 及通知

- Owner: Card | status: PLANNED
- 硬前置 depends_on: P5.1-T01, P5.1-T02
- target_directory: `services/multisim/card/esim/profile`
- target_existing_files: 无
- permitted_scope: services/multisim/card/esim/profile/, services/multisim/test/cases/target/migration/p5_2_t01_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `EsimManager::OnInit` @ services/sim/src/esim_manager.cpp:35
- `EsimManager::OnInit` @ services/sim/src/esim_manager.cpp:450
- `EsimManager::DisableProfile` @ services/sim/src/esim_manager.cpp:108
- `EsimManager::DisableProfile` @ services/sim/src/esim_manager.cpp:476
- `EsimManager::DeleteProfile` @ services/sim/src/esim_manager.cpp:301
- `EsimManager::DeleteProfile` @ services/sim/src/esim_manager.cpp:573
- `EsimManager::SwitchToProfile` @ services/sim/src/esim_manager.cpp:311
- `EsimManager::SwitchToProfile` @ services/sim/src/esim_manager.cpp:578
- `EsimManager::SetProfileNickname` @ services/sim/src/esim_manager.cpp:323
- `EsimManager::SetProfileNickname` @ services/sim/src/esim_manager.cpp:584
- `EsimFile::DisableProfile` @ services/sim/src/esim_file.cpp:832
- `EsimFile::DeleteProfile` @ services/sim/src/esim_file.cpp:2706
- `EsimFile::SwitchToProfile` @ services/sim/src/esim_file.cpp:2734
- `EsimFile::SetProfileNickname` @ services/sim/src/esim_file.cpp:2763
- `EsimFile::ProcessListNotifications` @ services/sim/src/esim_file.cpp:2276
- `EsimFile::ObtainChannelSuccessExclusive` @ services/sim/src/esim_file.cpp:77
- `EsimManager::PublishEsimProfileChange` @ services/sim/src/esim_manager.cpp:419
- `EsimManager::PublishEsimProfileChange` @ services/sim/src/esim_manager.cpp:634
- `EsimController::ProcessCommandMessage` @ services/sim/src/esim_controller.cpp:68

**legacy_entry（入口）：**
- EsimManager→EsimFile；GetEuiccInfo2/GetEsimPortIndex/GetContractInfo
- EsimManager/EsimFile::DisableProfile/DeleteProfile/SwitchToProfile/SetProfileNickname
- EsimManager 低优先级组→EsimFile::*Notifications
- EsimManager/EsimFile；CancelSession/ResetMemory/SetDefaultSmdpAddress
- EsimController；EsimManager::PublishEsimProfileChange；TelProfileUtil；StartOsuResultCallback

**acceptance_assertions：** 正常与低优先级对象、空库存、换端口和回读一致

---

## P5.2-T02 — Profile 变更及恢复键

- Owner: Card | status: PLANNED
- 硬前置 depends_on: P5.1-T01, P5.1-T02
- target_directory: `services/multisim/card/esim/profile`
- target_existing_files: 无
- permitted_scope: services/multisim/card/esim/profile/, services/multisim/test/cases/target/migration/p5_2_t02_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `EsimManager::OnInit` @ services/sim/src/esim_manager.cpp:35
- `EsimManager::OnInit` @ services/sim/src/esim_manager.cpp:450
- `EsimManager::DisableProfile` @ services/sim/src/esim_manager.cpp:108
- `EsimManager::DisableProfile` @ services/sim/src/esim_manager.cpp:476
- `EsimManager::DeleteProfile` @ services/sim/src/esim_manager.cpp:301
- `EsimManager::DeleteProfile` @ services/sim/src/esim_manager.cpp:573
- `EsimManager::SwitchToProfile` @ services/sim/src/esim_manager.cpp:311
- `EsimManager::SwitchToProfile` @ services/sim/src/esim_manager.cpp:578
- `EsimManager::SetProfileNickname` @ services/sim/src/esim_manager.cpp:323
- `EsimManager::SetProfileNickname` @ services/sim/src/esim_manager.cpp:584
- `EsimFile::DisableProfile` @ services/sim/src/esim_file.cpp:832
- `EsimFile::DeleteProfile` @ services/sim/src/esim_file.cpp:2706
- `EsimFile::SwitchToProfile` @ services/sim/src/esim_file.cpp:2734
- `EsimFile::SetProfileNickname` @ services/sim/src/esim_file.cpp:2763
- `EsimFile::ProcessListNotifications` @ services/sim/src/esim_file.cpp:2276
- `EsimFile::ObtainChannelSuccessExclusive` @ services/sim/src/esim_file.cpp:77
- `EsimManager::PublishEsimProfileChange` @ services/sim/src/esim_manager.cpp:419
- `EsimManager::PublishEsimProfileChange` @ services/sim/src/esim_manager.cpp:634
- `EsimController::ProcessCommandMessage` @ services/sim/src/esim_controller.cpp:68

**legacy_entry（入口）：**
- EsimManager→EsimFile；GetEuiccInfo2/GetEsimPortIndex/GetContractInfo
- EsimManager/EsimFile::DisableProfile/DeleteProfile/SwitchToProfile/SetProfileNickname
- EsimManager 低优先级组→EsimFile::*Notifications
- EsimManager/EsimFile；CancelSession/ResetMemory/SetDefaultSmdpAddress
- EsimController；EsimManager::PublishEsimProfileChange；TelProfileUtil；StartOsuResultCallback

**acceptance_assertions：** Switch/Disable/Delete/Nickname、两槽恢复键、取消/地址/Reset；原 66250 事实留外仓

---

## P5.3-T01 — 认证与 Prepare

- Owner: Card | status: PLANNED
- 硬前置 depends_on: P2.4-T02, P5.1-T01, P5.1-T02
- target_directory: `services/multisim/card/esim/provisioning`
- target_existing_files: 无
- permitted_scope: services/multisim/card/esim/provisioning/, services/multisim/test/cases/target/migration/p5_3_t01_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `EsimServiceClient::GetProxy` @ frameworks/native/src/esim_service_client.cpp:65
- `EsimServiceClientCallback::OnLoadSystemAbilitySuccess` @ frameworks/native/src/esim_service_client.cpp:33
- `EsimServiceClientCallback::OnLoadSystemAbilityFail` @ frameworks/native/src/esim_service_client.cpp:42
- `EsimManager::AuthenticateServer` @ services/sim/src/esim_manager.cpp:344
- `EsimManager::AuthenticateServer` @ services/sim/src/esim_manager.cpp:595
- `EsimManager::PrepareDownload` @ services/sim/src/esim_manager.cpp:234
- `EsimManager::PrepareDownload` @ services/sim/src/esim_manager.cpp:537
- `EsimFile::AuthenticateServer` @ services/sim/src/esim_file.cpp:2967
- `EsimFile::ProcessAuthenticateServer` @ services/sim/src/esim_file.cpp:3036
- `EsimFile::ProcessLoadBoundProfilePackage` @ services/sim/src/esim_file.cpp:2114
- `EsimFile::RealProcessLoadBoundProfilePackageDone` @ services/sim/src/esim_file.cpp:2181
- `EsimManager::PublishEsimProfileChange` @ services/sim/src/esim_manager.cpp:419
- `EsimManager::PublishEsimProfileChange` @ services/sim/src/esim_manager.cpp:634
- `EsimController::ProcessCommandMessage` @ services/sim/src/esim_controller.cpp:68

**legacy_entry（入口）：**
- NAPI/ANI→EsimServiceClient→IEsimService listener
- EsimManager/EsimFile::AuthenticateServer/PrepareDownload
- EsimFile::ProcessLoadBoundProfilePackage/RealProcessLoadBoundProfilePackageDone
- EsimController；EsimManager::PublishEsimProfileChange；TelProfileUtil；StartOsuResultCallback

**acceptance_assertions：** 错误映射、结果关联、请求源；敏感载荷不落诊断

---

## P5.3-T02 — BPP 解析及分片安装

- Owner: Card | status: PLANNED
- 硬前置 depends_on: P2.4-T02, P5.1-T01, P5.1-T02
- target_directory: `services/multisim/card/esim/provisioning`
- target_existing_files: 无
- permitted_scope: services/multisim/card/esim/provisioning/, services/multisim/test/cases/target/migration/p5_3_t02_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `EsimServiceClient::GetProxy` @ frameworks/native/src/esim_service_client.cpp:65
- `EsimServiceClientCallback::OnLoadSystemAbilitySuccess` @ frameworks/native/src/esim_service_client.cpp:33
- `EsimServiceClientCallback::OnLoadSystemAbilityFail` @ frameworks/native/src/esim_service_client.cpp:42
- `EsimManager::AuthenticateServer` @ services/sim/src/esim_manager.cpp:344
- `EsimManager::AuthenticateServer` @ services/sim/src/esim_manager.cpp:595
- `EsimManager::PrepareDownload` @ services/sim/src/esim_manager.cpp:234
- `EsimManager::PrepareDownload` @ services/sim/src/esim_manager.cpp:537
- `EsimFile::AuthenticateServer` @ services/sim/src/esim_file.cpp:2967
- `EsimFile::ProcessAuthenticateServer` @ services/sim/src/esim_file.cpp:3036
- `EsimFile::ProcessLoadBoundProfilePackage` @ services/sim/src/esim_file.cpp:2114
- `EsimFile::RealProcessLoadBoundProfilePackageDone` @ services/sim/src/esim_file.cpp:2181
- `EsimManager::PublishEsimProfileChange` @ services/sim/src/esim_manager.cpp:419
- `EsimManager::PublishEsimProfileChange` @ services/sim/src/esim_manager.cpp:634
- `EsimController::ProcessCommandMessage` @ services/sim/src/esim_controller.cpp:68

**legacy_entry（入口）：**
- NAPI/ANI→EsimServiceClient→IEsimService listener
- EsimManager/EsimFile::AuthenticateServer/PrepareDownload
- EsimFile::ProcessLoadBoundProfilePackage/RealProcessLoadBoundProfilePackageDone
- EsimController；EsimManager::PublishEsimProfileChange；TelProfileUtil；StartOsuResultCallback

**acceptance_assertions：** 中途失败、旧结果、完成回执；外部任务由现有任务 Owner 驱动

---

## P5.4-T01 — 本地双返回及 Profile 事件

- Owner: Card | status: PLANNED
- 硬前置 depends_on: P5.2-T01, P5.2-T02, P5.3-T01, P5.3-T02
- target_directory: `services/multisim/card/esim`
- target_existing_files: 无
- permitted_scope: services/multisim/card/esim/, services/multisim/test/cases/target/migration/p5_4_t01_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `EsimManager::OnInit` @ services/sim/src/esim_manager.cpp:35
- `EsimManager::OnInit` @ services/sim/src/esim_manager.cpp:450
- `EsimFile::ObtainChannelSuccessExclusive` @ services/sim/src/esim_file.cpp:77
- `EsimFile::ObtainChannelSuccessAllowSameAidReuse` @ services/sim/src/esim_file.cpp:107
- `EsimFile::ProcessEsimOpenChannelDone` @ services/sim/src/esim_file.cpp:391
- `EsimFile::SyncCloseChannel` @ services/sim/src/esim_file.cpp:134
- `EsimFile::SendApduData` @ services/sim/src/esim_file.cpp:1608
- `TelRilBase::CreateTelRilRequest` @ services/tel_ril/src/tel_ril_base.cpp:47
- `EsimManager::AuthenticateServer` @ services/sim/src/esim_manager.cpp:344
- `EsimManager::AuthenticateServer` @ services/sim/src/esim_manager.cpp:595
- `EsimManager::PrepareDownload` @ services/sim/src/esim_manager.cpp:234
- `EsimManager::PrepareDownload` @ services/sim/src/esim_manager.cpp:537
- `EsimFile::AuthenticateServer` @ services/sim/src/esim_file.cpp:2967
- `EsimFile::ProcessAuthenticateServer` @ services/sim/src/esim_file.cpp:3036
- `EsimFile::ProcessLoadBoundProfilePackage` @ services/sim/src/esim_file.cpp:2114
- `EsimFile::RealProcessLoadBoundProfilePackageDone` @ services/sim/src/esim_file.cpp:2181
- `EsimManager::DisableProfile` @ services/sim/src/esim_manager.cpp:108
- `EsimManager::DisableProfile` @ services/sim/src/esim_manager.cpp:476
- `EsimManager::DeleteProfile` @ services/sim/src/esim_manager.cpp:301
- `EsimManager::DeleteProfile` @ services/sim/src/esim_manager.cpp:573
- `EsimManager::SwitchToProfile` @ services/sim/src/esim_manager.cpp:311
- `EsimManager::SwitchToProfile` @ services/sim/src/esim_manager.cpp:578
- `EsimManager::SetProfileNickname` @ services/sim/src/esim_manager.cpp:323
- `EsimManager::SetProfileNickname` @ services/sim/src/esim_manager.cpp:584
- `EsimFile::DisableProfile` @ services/sim/src/esim_file.cpp:832
- `EsimFile::DeleteProfile` @ services/sim/src/esim_file.cpp:2706
- `EsimFile::SwitchToProfile` @ services/sim/src/esim_file.cpp:2734
- `EsimFile::SetProfileNickname` @ services/sim/src/esim_file.cpp:2763
- `EsimFile::ProcessListNotifications` @ services/sim/src/esim_file.cpp:2276
- `EsimManager::PublishEsimProfileChange` @ services/sim/src/esim_manager.cpp:419
- `EsimManager::PublishEsimProfileChange` @ services/sim/src/esim_manager.cpp:634
- `EsimController::ProcessCommandMessage` @ services/sim/src/esim_controller.cpp:68
- `MultiSimController::SetPrimarySlotId` @ services/sim/src/multi_sim_controller.cpp:1494
- `StkManager::SendTerminalResponseCmd` @ services/sim/src/stk_manager.cpp:63
- `SimManager::NotifySimSlotsMapping` @ services/sim/src/sim_manager.cpp:1608

**legacy_entry（入口）：**
- EsimManager→EsimFile；GetEuiccInfo2/GetEsimPortIndex/GetContractInfo
- EsimFile::ObtainChannelSuccessExclusive/SendApduData/SyncCloseChannel
- EsimManager/EsimFile::AuthenticateServer/PrepareDownload
- EsimFile::ProcessLoadBoundProfilePackage/RealProcessLoadBoundProfilePackageDone
- EsimManager/EsimFile::DisableProfile/DeleteProfile/SwitchToProfile/SetProfileNickname
- EsimManager 低优先级组→EsimFile::*Notifications
- EsimManager/EsimFile；CancelSession/ResetMemory/SetDefaultSmdpAddress
- EsimController；EsimManager::PublishEsimProfileChange；TelProfileUtil；StartOsuResultCallback
- TelephonyExtWrapper；MultiSimHelper；各 Manager Hook

**acceptance_assertions：** 区分上层成功与卡侧效果，关闭回调和迟到通知

---

## P5.4-T02 — 外仓协作

- Owner: Card | status: PLANNED
- 硬前置 depends_on: P5.2-T01, P5.2-T02, P5.3-T01, P5.3-T02
- target_directory: `services/multisim/card/esim`
- target_existing_files: 无
- permitted_scope: services/multisim/card/esim/, services/multisim/test/cases/target/migration/p5_4_t02_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `EsimManager::OnInit` @ services/sim/src/esim_manager.cpp:35
- `EsimManager::OnInit` @ services/sim/src/esim_manager.cpp:450
- `EsimFile::ObtainChannelSuccessExclusive` @ services/sim/src/esim_file.cpp:77
- `EsimFile::ObtainChannelSuccessAllowSameAidReuse` @ services/sim/src/esim_file.cpp:107
- `EsimFile::ProcessEsimOpenChannelDone` @ services/sim/src/esim_file.cpp:391
- `EsimFile::SyncCloseChannel` @ services/sim/src/esim_file.cpp:134
- `EsimFile::SendApduData` @ services/sim/src/esim_file.cpp:1608
- `TelRilBase::CreateTelRilRequest` @ services/tel_ril/src/tel_ril_base.cpp:47
- `EsimManager::AuthenticateServer` @ services/sim/src/esim_manager.cpp:344
- `EsimManager::AuthenticateServer` @ services/sim/src/esim_manager.cpp:595
- `EsimManager::PrepareDownload` @ services/sim/src/esim_manager.cpp:234
- `EsimManager::PrepareDownload` @ services/sim/src/esim_manager.cpp:537
- `EsimFile::AuthenticateServer` @ services/sim/src/esim_file.cpp:2967
- `EsimFile::ProcessAuthenticateServer` @ services/sim/src/esim_file.cpp:3036
- `EsimFile::ProcessLoadBoundProfilePackage` @ services/sim/src/esim_file.cpp:2114
- `EsimFile::RealProcessLoadBoundProfilePackageDone` @ services/sim/src/esim_file.cpp:2181
- `EsimManager::DisableProfile` @ services/sim/src/esim_manager.cpp:108
- `EsimManager::DisableProfile` @ services/sim/src/esim_manager.cpp:476
- `EsimManager::DeleteProfile` @ services/sim/src/esim_manager.cpp:301
- `EsimManager::DeleteProfile` @ services/sim/src/esim_manager.cpp:573
- `EsimManager::SwitchToProfile` @ services/sim/src/esim_manager.cpp:311
- `EsimManager::SwitchToProfile` @ services/sim/src/esim_manager.cpp:578
- `EsimManager::SetProfileNickname` @ services/sim/src/esim_manager.cpp:323
- `EsimManager::SetProfileNickname` @ services/sim/src/esim_manager.cpp:584
- `EsimFile::DisableProfile` @ services/sim/src/esim_file.cpp:832
- `EsimFile::DeleteProfile` @ services/sim/src/esim_file.cpp:2706
- `EsimFile::SwitchToProfile` @ services/sim/src/esim_file.cpp:2734
- `EsimFile::SetProfileNickname` @ services/sim/src/esim_file.cpp:2763
- `EsimFile::ProcessListNotifications` @ services/sim/src/esim_file.cpp:2276
- `EsimManager::PublishEsimProfileChange` @ services/sim/src/esim_manager.cpp:419
- `EsimManager::PublishEsimProfileChange` @ services/sim/src/esim_manager.cpp:634
- `EsimController::ProcessCommandMessage` @ services/sim/src/esim_controller.cpp:68
- `MultiSimController::SetPrimarySlotId` @ services/sim/src/multi_sim_controller.cpp:1494
- `StkManager::SendTerminalResponseCmd` @ services/sim/src/stk_manager.cpp:63
- `SimManager::NotifySimSlotsMapping` @ services/sim/src/sim_manager.cpp:1608

**legacy_entry（入口）：**
- EsimManager→EsimFile；GetEuiccInfo2/GetEsimPortIndex/GetContractInfo
- EsimFile::ObtainChannelSuccessExclusive/SendApduData/SyncCloseChannel
- EsimManager/EsimFile::AuthenticateServer/PrepareDownload
- EsimFile::ProcessLoadBoundProfilePackage/RealProcessLoadBoundProfilePackageDone
- EsimManager/EsimFile::DisableProfile/DeleteProfile/SwitchToProfile/SetProfileNickname
- EsimManager 低优先级组→EsimFile::*Notifications
- EsimManager/EsimFile；CancelSession/ResetMemory/SetDefaultSmdpAddress
- EsimController；EsimManager::PublishEsimProfileChange；TelProfileUtil；StartOsuResultCallback
- TelephonyExtWrapper；MultiSimHelper；各 Manager Hook

**acceptance_assertions：** 66250/vSIM/厂商 Hook 及通信共享触发时验证真实权属和外部回包

---

## P6.1-T01 — 启动发布、部分就绪与额外槽

- Owner: Infrastructure | status: PRODUCT_GATED
- 硬前置 depends_on: 无
- target_directory: `services/multisim/infrastructure/assembly`
- target_existing_files: services/multisim/infrastructure/assembly/sim_module_factory.cpp, services/multisim/infrastructure/assembly/slot_catalog.cpp
- permitted_scope: services/multisim/infrastructure/assembly/, services/multisim/test/cases/target/migration/p6_1_t01_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `CoreService::Init` @ services/core/src/core_service.cpp:92
- `SimManager::OnInit` @ services/sim/src/sim_manager.cpp:70
- `SimManager::InitBaseManager` @ services/sim/src/sim_manager.cpp:140
- `SimManager::InitTelExtraModule` @ services/sim/src/sim_manager.cpp:122
- `CoreManagerInner::OnInit` @ frameworks/native/src/core_manager_inner.cpp:40
- `CoreService::OnStop` @ services/core/src/core_service.cpp:144
- `CoreServiceSim::WaitForAcceptedCallsDrained` @ services/core/src/core_service_sim.cpp:65
- `SimManager::Stop` @ services/sim/src/sim_manager.cpp:1807
- `MultiSimMonitor::Shutdown` @ services/sim/src/multi_sim_monitor.cpp:916
- `SimStateHandle::GetSimCardData` @ services/sim/src/sim_state_handle.cpp:640
- `MultiSimMonitor::InitData` @ services/sim/src/multi_sim_monitor.cpp:324
- `CoreServiceStub::OnGetRealSimCount` @ services/core/src/core_service_stub.cpp:2003
- `CoreService::GetRealSimCount` @ services/core/src/core_service.cpp:1175
- `CoreServiceSim::GetRealSimCount` @ services/core/src/core_service_sim.cpp:1656
- `CoreServiceSim::GetSimState` @ services/core/src/core_service_sim.cpp:149
- `MultiSimController::GetSimAccountInfo` @ services/sim/src/multi_sim_controller.cpp:1220
- `SimManager::GetRealSimCount` @ services/sim/src/sim_manager.cpp:1735
- `SimManager::IsValidSlotId` @ services/sim/src/sim_manager.cpp:1374
- `SimManager::GetMaxSimCount` @ services/sim/src/sim_manager.cpp:1720
- `MultiSimMonitor::InitListener` @ services/sim/src/multi_sim_monitor.cpp:483
- `MultiSimMonitor::SubscribeDataShareReady` @ services/sim/src/multi_sim_monitor.cpp:548
- `MultiSimMonitor::OnDataShareReady` @ services/sim/src/multi_sim_monitor.cpp:573
- `SimStateTracker::ProcessSimRecordLoad` @ services/sim/src/sim_state_tracker.cpp:53
- `TelephonyDataHelper::CreateSimHelper` @ services/sim/src/telephony_data_helper.cpp:53
- `TelephonyDataHelper::CreateSimHelper` @ services/sim/src/telephony_data_helper.cpp:63

**legacy_entry（入口）：**
- SimManager::OnInit/InitBaseManager/InitTelExtraModule；CoreService::Init
- CoreService::OnStop；SimStateManager 析构；MultiSimController/Monitor 析构
- CoreServiceSim；MultiSimsCapabilityMgr；GetSimAccountInfo(denied)
- SimManager::IsValidSlotId/GetMaxSimCount/GetRealSimCount
- MultiSimMonitor::InitListener/SubscribeDataShareReady/OnDataShareReady；SimStateTracker
- CoreManagerInner；SIM 对门面反查；CoreServiceCommonEventHub

**acceptance_assertions：** Core→RIL→SIM→搜网的依赖，初始化中断和调用可见性

---

## P6.1-T02 — 生产 Stop/Drain/重建

- Owner: Infrastructure | status: PRODUCT_GATED
- 硬前置 depends_on: P6.1-T01
- target_directory: `services/multisim/infrastructure/assembly`
- target_existing_files: services/multisim/infrastructure/assembly/sim_module_factory.cpp, services/multisim/infrastructure/assembly/slot_catalog.cpp
- permitted_scope: services/multisim/infrastructure/assembly/, services/multisim/test/cases/target/migration/p6_1_t02_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `CoreService::Init` @ services/core/src/core_service.cpp:92
- `SimManager::OnInit` @ services/sim/src/sim_manager.cpp:70
- `SimManager::InitBaseManager` @ services/sim/src/sim_manager.cpp:140
- `SimManager::InitTelExtraModule` @ services/sim/src/sim_manager.cpp:122
- `CoreManagerInner::OnInit` @ frameworks/native/src/core_manager_inner.cpp:40
- `CoreService::OnStop` @ services/core/src/core_service.cpp:144
- `CoreServiceSim::WaitForAcceptedCallsDrained` @ services/core/src/core_service_sim.cpp:65
- `SimManager::Stop` @ services/sim/src/sim_manager.cpp:1807
- `MultiSimMonitor::Shutdown` @ services/sim/src/multi_sim_monitor.cpp:916
- `SimStateHandle::GetSimCardData` @ services/sim/src/sim_state_handle.cpp:640
- `MultiSimMonitor::InitData` @ services/sim/src/multi_sim_monitor.cpp:324
- `CoreServiceStub::OnGetRealSimCount` @ services/core/src/core_service_stub.cpp:2003
- `CoreService::GetRealSimCount` @ services/core/src/core_service.cpp:1175
- `CoreServiceSim::GetRealSimCount` @ services/core/src/core_service_sim.cpp:1656
- `CoreServiceSim::GetSimState` @ services/core/src/core_service_sim.cpp:149
- `MultiSimController::GetSimAccountInfo` @ services/sim/src/multi_sim_controller.cpp:1220
- `SimManager::GetRealSimCount` @ services/sim/src/sim_manager.cpp:1735
- `SimManager::IsValidSlotId` @ services/sim/src/sim_manager.cpp:1374
- `SimManager::GetMaxSimCount` @ services/sim/src/sim_manager.cpp:1720
- `MultiSimMonitor::InitListener` @ services/sim/src/multi_sim_monitor.cpp:483
- `MultiSimMonitor::SubscribeDataShareReady` @ services/sim/src/multi_sim_monitor.cpp:548
- `MultiSimMonitor::OnDataShareReady` @ services/sim/src/multi_sim_monitor.cpp:573
- `SimStateTracker::ProcessSimRecordLoad` @ services/sim/src/sim_state_tracker.cpp:53
- `TelephonyDataHelper::CreateSimHelper` @ services/sim/src/telephony_data_helper.cpp:53
- `TelephonyDataHelper::CreateSimHelper` @ services/sim/src/telephony_data_helper.cpp:63

**legacy_entry（入口）：**
- SimManager::OnInit/InitBaseManager/InitTelExtraModule；CoreService::Init
- CoreService::OnStop；SimStateManager 析构；MultiSimController/Monitor 析构
- CoreServiceSim；MultiSimsCapabilityMgr；GetSimAccountInfo(denied)
- SimManager::IsValidSlotId/GetMaxSimCount/GetRealSimCount
- MultiSimMonitor::InitListener/SubscribeDataShareReady/OnDataShareReady；SimStateTracker
- CoreManagerInner；SIM 对门面反查；CoreServiceCommonEventHub

**acceptance_assertions：** 关闭新准入、已接纳工作与共享宿主资源，验证同进程重建及无旧回调写入

---

## P6.2-T01 — 条件源和库导出

- Owner: Infrastructure | status: PRODUCT_GATED
- 硬前置 depends_on: P6.1-T01, P6.1-T02
- target_directory: `services/multisim/infrastructure/assembly/exports`
- target_existing_files: 无
- permitted_scope: services/multisim/infrastructure/assembly/exports/, services/multisim/test/cases/target/migration/p6_2_t01_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `CoreService::Init` @ services/core/src/core_service.cpp:92
- `SimManager::OnInit` @ services/sim/src/sim_manager.cpp:70
- `SimManager::InitBaseManager` @ services/sim/src/sim_manager.cpp:140
- `SimManager::InitTelExtraModule` @ services/sim/src/sim_manager.cpp:122
- `CoreManagerInner::OnInit` @ frameworks/native/src/core_manager_inner.cpp:40

**legacy_entry（入口）：**
- SimManager::OnInit/InitBaseManager/InitTelExtraModule；CoreService::Init
- CoreManagerInner；SIM 对门面反查；CoreServiceCommonEventHub

**acceptance_assertions：** 开闭 eSIM/vSIM、原构造/销毁 ABI、符号、CFI 及实际链接输入

---

## P6.3-T01 — 调用方可见槽数及权限

- Owner: Infrastructure | status: REUSE_HOST_SAMPLE_PRODUCT_OPEN
- 硬前置 depends_on: 无
- target_directory: `services/multisim/infrastructure/compatibility/api`
- target_existing_files: services/multisim/infrastructure/compatibility/api/real_sim_count_query.cpp
- permitted_scope: services/multisim/test/cases/target/migration/p6_3_t01_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `CoreServiceStub::OnGetRealSimCount` @ services/core/src/core_service_stub.cpp:2003
- `CoreService::GetRealSimCount` @ services/core/src/core_service.cpp:1175
- `CoreServiceSim::GetRealSimCount` @ services/core/src/core_service_sim.cpp:1656
- `CoreServiceSim::GetSimState` @ services/core/src/core_service_sim.cpp:149
- `MultiSimController::GetSimAccountInfo` @ services/sim/src/multi_sim_controller.cpp:1220
- `SimManager::GetRealSimCount` @ services/sim/src/sim_manager.cpp:1735
- `SimManager::IsValidSlotId` @ services/sim/src/sim_manager.cpp:1374
- `SimManager::GetMaxSimCount` @ services/sim/src/sim_manager.cpp:1720
- `SimManager::OnInit` @ services/sim/src/sim_manager.cpp:70

**legacy_entry（入口）：**
- CoreServiceSim；MultiSimsCapabilityMgr；GetSimAccountInfo(denied)
- SimManager::IsValidSlotId/GetMaxSimCount/GetRealSimCount

**acceptance_assertions：** 0/2/3/厂商原值、无 Manager、三槽授权交替；复用 ReadForCaller

---

## P6.3-T02 — 真实 SA/IPC/ANI/EXT 兼容桥

- Owner: Infrastructure | status: PRODUCT_GATED
- 硬前置 depends_on: P6.1-T01
- target_directory: `services/multisim/infrastructure/compatibility/api`
- target_existing_files: services/multisim/infrastructure/compatibility/api/legacy_account_entry.cpp, services/multisim/infrastructure/compatibility/api/real_sim_count_query.cpp
- permitted_scope: services/multisim/infrastructure/compatibility/api/, services/multisim/test/cases/target/migration/p6_3_t02_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `CoreServiceStub::OnGetRealSimCount` @ services/core/src/core_service_stub.cpp:2003
- `CoreService::GetRealSimCount` @ services/core/src/core_service.cpp:1175
- `CoreServiceSim::GetRealSimCount` @ services/core/src/core_service_sim.cpp:1656
- `CoreServiceSim::GetSimState` @ services/core/src/core_service_sim.cpp:149
- `MultiSimController::GetSimAccountInfo` @ services/sim/src/multi_sim_controller.cpp:1220
- `CoreServiceStub::OnGetSlotId` @ services/core/src/core_service_stub.cpp:820
- `CoreServiceSim::GetSlotId` @ services/core/src/core_service_sim.cpp:347
- `SimManager::GetSlotId` @ services/sim/src/sim_manager.cpp:691
- `MultiSimController::GetSlotId` @ services/sim/src/multi_sim_controller.cpp:897
- `MultiSimController::GetSimId` @ services/sim/src/multi_sim_controller.cpp:915
- `MultiSimController::GetTargetSimId` @ services/sim/src/multi_sim_controller.cpp:1270
- `SimManager::RegisterCoreNotify` @ services/sim/src/sim_manager.cpp:1306
- `SimStateHandle::ProcessIccCardState` @ services/sim/src/sim_state_handle.cpp:404
- `SimFileManager::Init` @ services/sim/src/sim_file_manager.cpp:60
- `MultiSimMonitor::InitData` @ services/sim/src/multi_sim_monitor.cpp:324
- `CoreManagerInner::OnInit` @ frameworks/native/src/core_manager_inner.cpp:40
- `EsimServiceClient::GetProxy` @ frameworks/native/src/esim_service_client.cpp:65
- `EsimServiceClientCallback::OnLoadSystemAbilitySuccess` @ frameworks/native/src/esim_service_client.cpp:33
- `EsimServiceClientCallback::OnLoadSystemAbilityFail` @ frameworks/native/src/esim_service_client.cpp:42
- `MultiSimController::SetPrimarySlotId` @ services/sim/src/multi_sim_controller.cpp:1494
- `StkManager::SendTerminalResponseCmd` @ services/sim/src/stk_manager.cpp:63
- `SimManager::NotifySimSlotsMapping` @ services/sim/src/sim_manager.cpp:1608
- `CoreService::Init` @ services/core/src/core_service.cpp:92
- `CoreService::FactoryReset` @ services/core/src/core_service.cpp:1017
- `NetworkSearchManager::FactoryReset` @ services/network_search/src/network_search_manager.cpp:1149

**legacy_entry（入口）：**
- CoreServiceSim；MultiSimsCapabilityMgr；GetSimAccountInfo(denied)
- MultiSimController::GetSlotId/GetSimId/GetTargetSimId
- SimManager::RegisterCoreNotify；File/Handle/Monitor Observer
- NAPI/ANI→EsimServiceClient→IEsimService listener
- TelephonyExtWrapper；MultiSimHelper；各 Manager Hook
- CoreManagerInner；SIM 对门面反查；CoreServiceCommonEventHub
- CoreService::FactoryReset→NetworkSearchManager::FactoryReset

**acceptance_assertions：** 检查 Stub/Proxy、App UID、ArkTS isSupported、错误映射与工厂重置仍在搜网

---

## P6.4-T02 — 用户切换、重连和诊断

- Owner: Infrastructure | status: PLANNED
- 硬前置 depends_on: P1.2-T02
- target_directory: `services/multisim/infrastructure/compatibility/events`
- target_existing_files: 无
- permitted_scope: services/multisim/infrastructure/compatibility/events/, services/multisim/test/cases/target/migration/p6_4_t02_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `MultiSimMonitor::InitListener` @ services/sim/src/multi_sim_monitor.cpp:483
- `MultiSimMonitor::SubscribeDataShareReady` @ services/sim/src/multi_sim_monitor.cpp:548
- `MultiSimMonitor::OnDataShareReady` @ services/sim/src/multi_sim_monitor.cpp:573
- `MultiSimMonitor::InitData` @ services/sim/src/multi_sim_monitor.cpp:324
- `SimStateTracker::ProcessSimRecordLoad` @ services/sim/src/sim_state_tracker.cpp:53
- `TelephonyDataHelper::CreateSimHelper` @ services/sim/src/telephony_data_helper.cpp:53
- `TelephonyDataHelper::CreateSimHelper` @ services/sim/src/telephony_data_helper.cpp:63
- `MultiSimMonitor::OnUserSwitched` @ services/sim/src/multi_sim_monitor.cpp:645
- `MultiSimMonitor::UpdateAllSimData` @ services/sim/src/multi_sim_monitor.cpp:635
- `CoreServiceDumpHelper::Dump` @ services/core/src/core_service_dump_helper.cpp:26
- `SimStateHandle::ProcessEvent` @ services/sim/src/sim_state_handle.cpp:850

**legacy_entry（入口）：**
- MultiSimMonitor::InitListener/SubscribeDataShareReady/OnDataShareReady；SimStateTracker
- MultiSimMonitor::OnUserSwitched/UpdateAllSimData；Tracker
- CoreServiceDumpHelper、OperatorConfigHisysevent、CoreServiceHiSysEvent

**acceptance_assertions：** 验证 DataShare ready、常用/非主用户、SIM/OPKEY URI、重连恢复及匿名化

---

## P6.5-T01 — FFRT/Binder 原等待和效果收据

- Owner: Infrastructure | status: PLANNED
- 硬前置 depends_on: 无
- target_directory: `services/multisim/infrastructure/request`
- target_existing_files: services/multisim/infrastructure/request/runtime_operation_store.cpp
- permitted_scope: services/multisim/infrastructure/request/, services/multisim/test/cases/target/migration/p6_5_t01_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `SimStateHandle::ProcessEvent` @ services/sim/src/sim_state_handle.cpp:850
- `SimStateManager::UnlockPin` @ services/sim/src/sim_state_manager.cpp:199
- `RadioProtocolController::ProcessSetRadioProtocolTimeout` @ services/sim/src/radio_protocol_controller.cpp:251
- `TelRilBase::CreateTelRilRequest` @ services/tel_ril/src/tel_ril_base.cpp:47

**legacy_entry（入口）：**
- TelRilBase requestMap；SimStateHandle/Manager；RadioProtocolController

**acceptance_assertions：** 投递拒绝、超时、早回、晚回、重复回包、Stop，区分客户端结束与设备完成

---

## P6.6-T01 — 纯身份类型及 ABI 消费者

- Owner: Infrastructure | status: PLANNED
- 硬前置 depends_on: P1.1-T01
- target_directory: `services/multisim/infrastructure`
- target_existing_files: services/multisim/infrastructure/assembly/slot_catalog.cpp, services/multisim/infrastructure/compatibility/api/real_sim_count_query.cpp
- permitted_scope: services/multisim/infrastructure/, services/multisim/test/cases/target/migration/p6_6_t01_test.cpp

**legacy_source（要迁移的 legacy 函数）：**
- `CoreServiceSim::GetRealSimCount` @ services/core/src/core_service_sim.cpp:1656
- `SimManager::GetRealSimCount` @ services/sim/src/sim_manager.cpp:1735
- `SimManager::IsValidSlotId` @ services/sim/src/sim_manager.cpp:1374
- `SimManager::GetMaxSimCount` @ services/sim/src/sim_manager.cpp:1720
- `SimManager::OnInit` @ services/sim/src/sim_manager.cpp:70
- `CoreServiceStub::OnGetSlotId` @ services/core/src/core_service_stub.cpp:820
- `CoreServiceSim::GetSlotId` @ services/core/src/core_service_sim.cpp:347
- `SimManager::GetSlotId` @ services/sim/src/sim_manager.cpp:691
- `MultiSimController::GetSlotId` @ services/sim/src/multi_sim_controller.cpp:897
- `MultiSimController::GetSimId` @ services/sim/src/multi_sim_controller.cpp:915
- `MultiSimController::GetTargetSimId` @ services/sim/src/multi_sim_controller.cpp:1270
- `MultiSimController::GetSimAccountInfo` @ services/sim/src/multi_sim_controller.cpp:1220

**legacy_entry（入口）：**
- SimManager::IsValidSlotId/GetMaxSimCount/GetRealSimCount
- MultiSimController::GetSlotId/GetSimId/GetTargetSimId

**acceptance_assertions：** 稀疏 ID、负槽、内部身份不穿越兼容边界，验证 ABI 和包含方向

---

## P7.1 — 核对全配置能力和未装配源

- Owner: Infrastructure | status: PRODUCT_GATED
- 硬前置 depends_on: 无
- target_directory: `services/multisim/`
- target_existing_files: 无
- permitted_scope: 当前仅收集证据；产品变更等明确授权。


**legacy_entry（入口）：**
- 功能和 WU 台账

**acceptance_assertions：** 逐项双向签定来源；SIM-062 的支持态需负责人裁决。

**claim_notes：** 先核对条件源、能力矩阵和 SIM-062，记录全配置启用证据及负责人裁决。

---

## P7.2 — 分 WU 验收、写权切换与旧入口退出

- Owner: 跨 Owner | status: PRODUCT_GATED
- 硬前置 depends_on: P7.1, P7.3
- target_directory: `services/multisim/`
- target_existing_files: 无
- permitted_scope: 当前仅收集证据；产品变更等明确授权。


**legacy_entry（入口）：**
- 功能和 WU 台账

**acceptance_assertions：** 按批准切换顺序关旧写、执行、后台、恢复与重试；证明启动、常态、失败、重启及回退期间始终单写。

**claim_notes：** 接收 P7.3 候选证据。批准后按 WU 试切并记录真实写权、唯一执行、异常、重启与回退，完成后交 P7.4。

---

## P7.3 — 真实产品组合回归

- Owner: 跨 Owner | status: PRODUCT_GATED
- 硬前置 depends_on: P7.1, P1.1-T01, P1.1-T02, P1.1-T03, P1.2-T01, P1.2-T02, P1.3-T01, P1.3-T02, P1.4-T01, P1.4-T02, P2.1-T01, P2.1-T02, P2.2-T01, P2.2-T02, P2.3-T01, P2.3-T02, P2.4-T01, P2.4-T02, P2.5-T01, P2.5-T02, P2.6-T01, P2.6-T02, P2.6-T03, P2.6-T04, P2.7-T01, P3.1-T01, P3.1-T02, P3.2-T01, P3.2-T02, P3.3-T01, P3.3-T02, P3.4-T01, P3.4-T02, P3.5-T01, P3.5-T02, P4.1-T01, P4.1-T02, P4.2-T01, P4.2-T02, P4.3-T01, P4.3-T02, P4.4-T01, P4.4-T02, P4.5-T01, P4.5-T02, P4.6-T01, P4.6-T02, P5.1-T01, P5.1-T02, P5.2-T01, P5.2-T02, P5.3-T01, P5.3-T02, P5.4-T01, P5.4-T02, P6.1-T01, P6.1-T02, P6.2-T01, P6.3-T01, P6.3-T02, P6.4-T01, P6.4-T02, P6.5-T01, P6.6-T01
- target_directory: `services/multisim/`
- target_existing_files: 无
- permitted_scope: 当前仅收集证据；产品变更等明确授权。


**legacy_entry（入口）：**
- 功能和 WU 台账

**acceptance_assertions：** 通过 OHOS/ABI/CFI、Provider、RIL/HDI、SA/IPC、HIL、外仓联验；提供配置和逐 WU 证据。

**claim_notes：** 切换前先完成原生影子或候选联验并签出逐 WU 证据供 P7.2。试切后的真实路径、写权与回退记录进入 P7.2 退出证据。 依赖 P7.1 和全部 63 张叶卡的适用证据，包含双槽时轨、真实通知、资源完结与设备矩阵。 [批次 2E～2G 审计](reference_archive/execution/SIM_Migration_Batch_2E_2G_Status_Audit.md#dependencies)

---

## P7.4 — 整个替代闭环后的构建和文档清理

- Owner: Infrastructure | status: PRODUCT_GATED
- 硬前置 depends_on: P7.2
- target_directory: `services/multisim/`
- target_existing_files: 无
- permitted_scope: 当前仅收集证据；产品变更等明确授权。


**legacy_entry（入口）：**
- 功能和 WU 台账

**acceptance_assertions：** 重扫各配置与消费者，排除 Legacy 业务仍在生产链接，验证发布及升级回退。

**claim_notes：** 以 P7.2 完整退出及对应产品回归为输入，核对清理和独立离线差分的固定 Legacy 基线。

