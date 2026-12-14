# SIM 多卡迁移 · 续跑交接文档（新会话可直接接续）

> 生成时间 2026-12-10。本文档自包含：读完即可按预期继续执行，无需依赖原会话上下文。
> 仓库 /home/wwz/coreService/multisim；基线 HEAD e171313a945cc386a5dba141de51bbd620348d47。

## 0. 一句话目标
用 `services/multisim/`（Target）完整替代 `services/sim/`（Legacy），保持已批准对外契约，职责/写权/依赖可核查。

## 1. 统一执行提示词（8 步原文，唯一权威，只替换 <任务编号>）

```text
请在当前仓库执行 SIM 多卡迁移任务 <任务编号>。

1. 确认当前仓库根、分支、完整 Git SHA、工作区状态和授权，先读适用的 AGENTS.md。
   从该检出读取 telephony_core_service/docs/SIM_Migration_Tasks.json，
   用 JSON 解析器定向提取 tasks[任务编号]。仓库、文件或任务条目不可用时先报告。
   按需查 sim_ids、writer_units 和证据。用 telephony_core_service/docs/SIM_Development_Guide.md
   的短卡确认业务目标，依据 legacy_source、target_directory 和 permitted_scope 定位当前文件。
2. 按 development_guide.status_definitions 解释 status，核对可用的 stage_status 和
   claim_notes。逐项读取 depends_on 中前置任务的阶段、契约和证据。
   parallel_candidates 和 successors 用于分工。同时核对顶层
   shared_file_ownership、其他人的未提交改动和适用 product_gate。开工前先报告任务号、
   选择的阶段、前置证据或缺口、拟改文件和共享维护人。继续最早尚未闭合且当前允许的阶段：
   T1 定向只读取证，T2 刻画行为和建回归，T3 在硬前置、契约及测试证据齐备后实现，
   T4 交独立审查人。仅在本卡明确允许时提前做可分离的取证或测试，记录其余阻塞。
3. 从 legacy_source 和 legacy_entry 核对真实旧调用链。确认输入及校验次序、返回和 out、
   数据写入与部分效果、通知顺序、重试、迟到回包和关闭条件。读 Target 对应设计、
   target_existing_files 和实际 GN，明确 Owner、端口、请求与写权。证据矛盾时记录两边
   的来源、SHA、复现条件及待裁决事项。已批准行为按对应契约处理。
4. 新增或修改 Target C++ 或相关 C++ 测试前，必须读取并执行
   telephony_core_service/docs/MultiSIM_CPP_Coding_Standard.md 第 2.2 节及第 10 章的 AI 注释规则。
   必须随代码生成或更新注释，按 MultiSIM 统一 Doxygen 模板编写适用的函数头。复杂业务函数、
   状态机、异步及生命周期代码必须说明业务意图和约束。按规范解释影响理解的现代 C++ 机制。
   注释必须有实际代码、业务契约和架构依据。禁止猜测或添加空泛、凑数的注释。
5. 检查既有测试、Fixture、Scenario、Oracle 和构建入口，制定 permitted_scope 内的
   最小方案。按当前阶段增加或调整正常、异常、边界以及适用并发/生命周期测试，
   复用正式对象图及外部 Mock。其他 Owner、共享源表和共同 Scenario 由对应维护人处理。
6. 由 existing_tests、commands 和近期证据定位精确用例、后端和目标。按当前 CLI 帮助
   核对参数，再 list 和 run，分别记录查询与执行结果。调试时从当前源码定位真实生产断点。仅在实现
   并注册后运行 proposal_commands 或 t2_proposals 中的提议命令。先固定 Legacy 可观察结果，
   再用 Target 校验。有 Both 支持时使用共同 Scenario 和 Oracle，批准差异用对应契约。
   分别执行本阶段适用的构建、回归、架构/GN/静态检查、ASan/TSan 和产品验证。
7. 逐项对照 acceptance_assertions。涉及 C++ 改动时，交付前必须对照实现执行注释一致性自检，
   记录结论及待确认问题。
   按阶段汇报 Diff、实际输入 SHA、后端、环境、精确命令、
   源码/ELF 身份、结果、原始报告及剩余缺口。分开记录 Host、Both/Oracle、检测器、
   产品构建和真机结果，未执行记 NOT_RUN，受阻记 BLOCKED 并给原因。只按实证更新
   任务 JSON 和本轮变化报告，区分组件与整卡结论。产品接入、写权切换、提交和推送
   各自遵守 AGENTS.md 和本次授权。
8. 禁止越过架构边界、改变任务范围、改 Legacy 生产代码掩盖 Target 问题、降低 Golden
   或 Oracle 断言、遗漏异常和边界、把 Host 通过当作产品通过，或将未验证的内容标为完成。
```

## 1b. 执行方法（铁律）

1. 每个任务按上面 8 步提示词执行，T1→T2→T3→T4 四阶段一个不落。
2. **范围判据 = title + acceptance_assertions + legacy_entry**（本卡专属业务）；`legacy_source` 是「核对旧调用链的共享上下文」，跨任务共享的函数归对应 Owner 迁，不是本卡全量迁、也不是只迁标题切片。
3. **完成标准 = legacy_source 清单逐函数迁到 target + 回归 + T4 审查，缺一个函数不算完成**。
4. **派分时不准简单概括**：必须把 8 步提示词原文 + legacy_source 函数清单逐条写进任务描述。
5. **T1/T2 只读可全并行；T3 按目录串行**（account/card/device/role_assignment/infrastructure），同目录一次一个，避免写代码冲突；整树验证 `--migration` 最后串行一次。
6. **T3 前置 4 项**（见 §5）：本卡 T1 + 本卡 T2 + 契约裁决（CD-11~23）+ 硬前置 depends_on 的 T3 完成。

## 1c. 本会话反复纠正的教训（新会话必须避免重犯）

1. **完整四阶段 T1→T2→T3→T4，一个不落、不删减、不截断**。禁止「本轮只做 T1/T2、T3/T4 下一轮」这种把任务砍成两半的表述——T3/T4 是同一任务的后续阶段。
2. **T3 依赖 T1/T2 是「依赖关系」，不是「不做 T3」**。完整任务包含所有阶段，T3 只是要等前置齐备后才做。
3. **范围判据 = title + acceptance_assertions + legacy_entry**（本卡专属业务）。两个都错的极端要避开：① 只用 title 当范围 → 只迁标题切片的薄实现（漏函数）；② 把 legacy_source 当全量迁 → 把跨任务共享的上下文函数也迁了（越界）。legacy_source 里被多个任务共享的函数归对应 Owner，不是本卡全量。
4. **完成标准 = legacy_source 清单逐函数迁到 target + 回归 + T4 审查，缺一个函数不算完成**。禁止拿「切片外/BLOCKED/NOT_RUN」当完成。
5. **派分任务不准简单概括**：必须把 8 步提示词原文 + legacy_source 函数清单逐条写进描述；「实现 XXX 标题」这种一句话摘要会丢函数。
6. **DECISION_REQUIRED 是 T1/T2 运行中动态产生的，不能被预先穷举**。每个任务 T1/T2 收口时必须输出「本卡新增待裁决清单」（矛盾两边来源+SHA+复现条件），全部 T1/T2 跑完后汇总 → 集中裁决（CD 格式）→ 才能进 T3。
7. **缺字节样本只影响验证，不影响按 legacy 算法写代码**；不能拿「缺样本」当不写代码的借口。
8. **子 agent 数量有限，按目录/域并行分工**；T1/T2 只读可全并行，T3 同目录串行避免写代码冲突，整树 `--migration` 最后串行一次。
9. **T3 前置 4 项**：本卡 T1 + 本卡 T2 + 契约裁决（CD）+ 硬前置 depends_on 的 T3 完成；product_gate 是产品阶段 P7 的事，不是 T3 门禁。
10. **以 task 粒度执行**（不是组件粒度、不是域粒度）。
11. **派分/开工前先对齐范围、依赖关系、执行顺序**；没对齐就开工会导致返工。

## 2. 当前进度状态

- 67 个任务，**T1/T2 已全量完成**（46 个批量 + 早前 6 个）。
- **兼容裁决已定稿**：CD-11~23（见 `docs/reference_archive/architecture/AF2_Compatibility_Decisions_Batch2_20261210.md`），260+ 条 DR 已归并回链。
- **21 个任务缺口已全部清完**（落账 + legacy 复跑 + UCS 中文 + BUILD_GN + 产品/范围决策）。
- **T3 尚未启动**（此前按指示暂缓；现在前置已齐，可启动第 1 层 18 个任务）。
- 已完成 T3 的卡（作前置地基）：P1.1-T01/T02、P2.1-T01/T02、P2.2-T01/T02、P2.4-T01、P6.4-T01、P3.4-T01/T02。

## 3. 任务依赖拓扑（T3 执行顺序）

T3 按 depends_on 拓扑分层推进：先做第 1 层（前置已 T3 完成），再做依赖它们的第 2 层，以此类推。

### 第 1 层（18 个，前置已满足，可立即启动 T3）

- **P1.1-T03** — 身份未知的原票恢复（域 Account，depends_on=P1.1-T02）
- **P1.2-T01** — 探测与缺卡投影（域 Account，depends_on=P1.1-T01, P2.1-T02）
- **P1.3-T01** — 在位、历史标签和 eSIM 资料（域 Account，depends_on=P1.1-T02）
- **P1.3-T02** — IMS 偏好接口回归（域 Account，depends_on=P1.1-T02）
- **P2.3-T01** — PIN2/PUK2 与改 PIN/锁状态（域 Card，depends_on=P2.1-T01, P2.2-T01）
- **P2.3-T02** — 个性化锁、认证及 SIM IO（域 Card，depends_on=P2.1-T01, P2.2-T01）
- **P2.4-T02** — PLMN/TLV/ASN.1 纯解析（域 Card，depends_on=无）
- **P2.5-T01** — 卡型/AID 与透明 EF（域 Card，depends_on=P2.1-T01, P2.2-T01）
- **P3.1-T01** — 普通激活与 force（域 Account，depends_on=P2.1-T02, P2.2-T02, P3.4-T01）
- **P3.1-T02** — 卫星/厂商与失败恢复（域 Account，depends_on=P2.1-T02, P2.2-T02, P3.4-T01）
- **P4.3-T01** — Envelope、Terminal Response、Call Setup（域 Card，depends_on=P2.1-T01）
- **P4.3-T02** — 主动事件和 SessionEnd（域 Card，depends_on=P2.1-T01）
- **P5.1-T01** — 开通道与同 AID 复用（域 Card，depends_on=P2.1-T02, P2.2-T02）
- **P6.1-T01** — 启动发布、部分就绪与额外槽（域 Infrastructure，depends_on=无）
- **P6.3-T01** — 调用方可见槽数及权限（域 Infrastructure，depends_on=无）
- **P6.5-T01** — FFRT/Binder 原等待和效果收据（域 Infrastructure，depends_on=无）
- **P6.6-T01** — 纯身份类型及 ABI 消费者（域 Infrastructure，depends_on=P1.1-T01）
- **P7.1** — 核对全配置能力和未装配源（域 Infrastructure，depends_on=无）

第 2 层及之后按 depends_on 自动解锁（如 P2.5-T02 等 P2.5-T01、P2.6 等 P2.5、P3.2 等 P1.2-T02、P5.1-T02 等 P5.1-T01、P1.4 等 P2.6-T02）。

## 4. 18 个第 1 层任务完整描述

> 每个任务按 title + acceptance + legacy_source 逐函数 + target_directory + permitted_scope 执行。

### P1.1-T03 — 身份未知的原票恢复
- Owner: Account | depends_on: P1.1-T02
- acceptance: 验证 Unknown 重复观察写数 1 且可查原票、正确证明后仍有效的原 Session 恰好发布一次 Binding、失效只结原票不覆盖新身份、读/汇合不伪造归因，以及 A 预留、CloseReceipt 和实际 Drain 状态
- target_directory: `services/multisim/account`
- permitted_scope: services/multisim/account/topology_service.cpp, services/multisim/account/topology_service.h, services/multisim/account/discovery/discovery_observation_ledger.cpp, services/multisim/account/discovery/discovery_observation_ledger.h, services/multisim/test/cases/target/migration/p1_1_t03_test.cpp
- legacy_source（21 函数，逐函数取证+迁移）:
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

### P1.2-T01 — 探测与缺卡投影
- Owner: Account | depends_on: P1.1-T01, P2.1-T02
- acceptance: 有行/无行/可信 ABSENT，区分占位展示与已接纳绑定
- target_directory: `services/multisim/account/discovery`
- permitted_scope: services/multisim/account/discovery/, services/multisim/test/cases/target/migration/p1_2_t01_test.cpp
- legacy_source（30 函数，逐函数取证+迁移）:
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

### P1.3-T01 — 在位、历史标签和 eSIM 资料
- Owner: Account | depends_on: P1.1-T02
- acceptance: 已知历史 ICCID 无 Binding 可写标签；未知 ICCID 遵守 CD-01；资料字段不覆盖角色
- target_directory: `services/multisim/account`
- permitted_scope: services/multisim/account/, services/multisim/test/cases/target/migration/p1_3_t01_test.cpp
- legacy_source（20 函数，逐函数取证+迁移）:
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

### P1.3-T02 — IMS 偏好接口回归
- Owner: Account | depends_on: P1.1-T02
- acceptance: 无 Binding 返回 CD-02 双值且零 Provider；绑定切换后旧写只归原字段
- target_directory: `services/multisim/account`
- permitted_scope: services/multisim/account/, services/multisim/test/cases/target/migration/p1_3_t02_test.cpp
- legacy_source（20 函数，逐函数取证+迁移）:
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

### P2.3-T01 — PIN2/PUK2 与改 PIN/锁状态
- Owner: Card | depends_on: P2.1-T01, P2.2-T01
- acceptance: 独立于 PIN1，校验剩余次数、错误顺序、乱序回包及无 simId
- target_directory: `services/multisim/card/security`
- permitted_scope: services/multisim/card/security/, services/multisim/test/cases/target/migration/p2_3_t01_test.cpp
- legacy_source（18 函数，逐函数取证+迁移）:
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

### P2.3-T02 — 个性化锁、认证及 SIM IO
- Owner: Card | depends_on: P2.1-T01, P2.2-T01
- acceptance: 锁类型与 AID，保留 sw1/sw2 和包装返回，禁止诊断持久化认证数据
- target_directory: `services/multisim/card/security`
- permitted_scope: services/multisim/card/security/, services/multisim/test/cases/target/migration/p2_3_t02_test.cpp
- legacy_source（18 函数，逐函数取证+迁移）:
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

### P2.4-T02 — PLMN/TLV/ASN.1 纯解析
- Owner: Card | depends_on: 无
- acceptance: 截断、填充、长度边界与未知 tag；公共 utils 维持原链接归属
- target_directory: `services/multisim/card/records/codec`
- permitted_scope: services/multisim/card/records/codec/, services/multisim/test/cases/target/migration/p2_4_t02_test.cpp
- legacy_source（7 函数，逐函数取证+迁移）:
  - `SIMUtils::Cphs7bitDecodeChar` @ services/sim/src/sim_utils.cpp:212
  - `SIMUtils::Cphs7bitConvertToString` @ services/sim/src/sim_utils.cpp:234
  - `SimFile::ProcessGetSpnCphsDone` @ services/sim/src/sim_file.cpp:1591
  - `SimFile::ProcessGetSpnShortCphsDone` @ services/sim/src/sim_file.cpp:1610
  - `SimFileParse::ParseSpn` @ services/sim/src/sim_file_parse.cpp:30
  - `EsimFile::ProcessAuthenticateServer` @ services/sim/src/esim_file.cpp:3036
  - `EsimFile::ProcessLoadBoundProfilePackage` @ services/sim/src/esim_file.cpp:2114

### P2.5-T01 — 卡型/AID 与透明 EF
- Owner: Card | depends_on: P2.1-T01, P2.2-T01
- acceptance: 相同 EF 不同文件路径，保留状态字和长度请求顺序
- target_directory: `services/multisim/card/records/files`
- permitted_scope: services/multisim/card/records/files/, services/multisim/test/cases/target/migration/p2_5_t01_test.cpp
- legacy_source（31 函数，逐函数取证+迁移）:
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

### P3.1-T01 — 普通激活与 force
- Owner: Account | depends_on: P2.1-T02, P2.2-T02, P3.4-T01
- acceptance: 原返回、设备执行和 active 持久化分开；force 不增加写入
- target_directory: `services/multisim/account/activation`
- permitted_scope: services/multisim/account/activation/, services/multisim/test/cases/target/migration/p3_1_t01_test.cpp
- legacy_source（7 函数，逐函数取证+迁移）:
  - `MultiSimController::SetActiveSim` @ services/sim/src/multi_sim_controller.cpp:1037
  - `MultiSimController::SetActiveSimSatellite` @ services/sim/src/multi_sim_controller.cpp:1056
  - `MultiSimController::SetActiveCommonSim` @ services/sim/src/multi_sim_controller.cpp:991
  - `RadioProtocolController::Init` @ services/sim/src/radio_protocol_controller.cpp:32
  - `MultiSimController::SetPrimarySlotId` @ services/sim/src/multi_sim_controller.cpp:1494
  - `StkManager::SendTerminalResponseCmd` @ services/sim/src/stk_manager.cpp:63
  - `SimManager::NotifySimSlotsMapping` @ services/sim/src/sim_manager.cpp:1608

### P3.1-T02 — 卫星/厂商与失败恢复
- Owner: Account | depends_on: P2.1-T02, P2.2-T02, P3.4-T01
- acceptance: 检查真实 Hook、设备未完、旧恢复入口只执行一次
- target_directory: `services/multisim/account/activation`
- permitted_scope: services/multisim/account/activation/, services/multisim/test/cases/target/migration/p3_1_t02_test.cpp
- legacy_source（7 函数，逐函数取证+迁移）:
  - `MultiSimController::SetActiveSim` @ services/sim/src/multi_sim_controller.cpp:1037
  - `MultiSimController::SetActiveSimSatellite` @ services/sim/src/multi_sim_controller.cpp:1056
  - `MultiSimController::SetActiveCommonSim` @ services/sim/src/multi_sim_controller.cpp:991
  - `RadioProtocolController::Init` @ services/sim/src/radio_protocol_controller.cpp:32
  - `MultiSimController::SetPrimarySlotId` @ services/sim/src/multi_sim_controller.cpp:1494
  - `StkManager::SendTerminalResponseCmd` @ services/sim/src/stk_manager.cpp:63
  - `SimManager::NotifySimSlotsMapping` @ services/sim/src/sim_manager.cpp:1608

### P4.3-T01 — Envelope、Terminal Response、Call Setup
- Owner: Card | depends_on: P2.1-T01
- acceptance: 槽位、卡态、失败返回与 RIL 顺序
- target_directory: `services/multisim/card/stk`
- permitted_scope: services/multisim/card/stk/, services/multisim/test/cases/target/migration/p4_3_t01_test.cpp
- legacy_source（6 函数，逐函数取证+迁移）:
  - `StkManager::SendEnvelopeCmd` @ services/sim/src/stk_manager.cpp:52
  - `StkManager::SendTerminalResponseCmd` @ services/sim/src/stk_manager.cpp:63
  - `StkManager::SendCallSetupRequestResult` @ services/sim/src/stk_manager.cpp:84
  - `StkController::ProcessEvent` @ services/sim/src/stk_controller.cpp:276
  - `StkController::OnSendRilSessionEnd` @ services/sim/src/stk_controller.cpp:373
  - `StkController::OnIccStateChanged` @ services/sim/src/stk_controller.cpp:344

### P4.3-T02 — 主动事件和 SessionEnd
- Owner: Card | depends_on: P2.1-T01
- acceptance: 订阅/注销、换卡和迟到事件，验证 STK/EXT 输出
- target_directory: `services/multisim/card/stk`
- permitted_scope: services/multisim/card/stk/, services/multisim/test/cases/target/migration/p4_3_t02_test.cpp
- legacy_source（6 函数，逐函数取证+迁移）:
  - `StkManager::SendEnvelopeCmd` @ services/sim/src/stk_manager.cpp:52
  - `StkManager::SendTerminalResponseCmd` @ services/sim/src/stk_manager.cpp:63
  - `StkManager::SendCallSetupRequestResult` @ services/sim/src/stk_manager.cpp:84
  - `StkController::ProcessEvent` @ services/sim/src/stk_controller.cpp:276
  - `StkController::OnSendRilSessionEnd` @ services/sim/src/stk_controller.cpp:373
  - `StkController::OnIccStateChanged` @ services/sim/src/stk_controller.cpp:344

### P5.1-T01 — 开通道与同 AID 复用
- Owner: Card | depends_on: P2.1-T02, P2.2-T02
- acceptance: 失败也结清等待；迟到成功走原清理，通道合法性另验
- target_directory: `services/multisim/card/esim/channel`
- permitted_scope: services/multisim/card/esim/channel/, services/multisim/test/cases/target/migration/p5_1_t01_test.cpp
- legacy_source（9 函数，逐函数取证+迁移）:
  - `EsimFile::ObtainChannelSuccessExclusive` @ services/sim/src/esim_file.cpp:77
  - `EsimFile::ObtainChannelSuccessAllowSameAidReuse` @ services/sim/src/esim_file.cpp:107
  - `EsimFile::ProcessEsimOpenChannelDone` @ services/sim/src/esim_file.cpp:391
  - `EsimFile::SyncCloseChannel` @ services/sim/src/esim_file.cpp:134
  - `EsimFile::SendApduData` @ services/sim/src/esim_file.cpp:1608
  - `TelRilBase::CreateTelRilRequest` @ services/tel_ril/src/tel_ril_base.cpp:47
  - `EsimManager::OnInit` @ services/sim/src/esim_manager.cpp:35
  - `EsimManager::OnInit` @ services/sim/src/esim_manager.cpp:450
  - `EsimFile::ProcessListNotifications` @ services/sim/src/esim_file.cpp:2276

### P6.1-T01 — 启动发布、部分就绪与额外槽
- Owner: Infrastructure | depends_on: 无
- acceptance: Core→RIL→SIM→搜网的依赖，初始化中断和调用可见性
- target_directory: `services/multisim/infrastructure/assembly`
- permitted_scope: services/multisim/infrastructure/assembly/, services/multisim/test/cases/target/migration/p6_1_t01_test.cpp
- legacy_source（25 函数，逐函数取证+迁移）:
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

### P6.3-T01 — 调用方可见槽数及权限
- Owner: Infrastructure | depends_on: 无
- acceptance: 0/2/3/厂商原值、无 Manager、三槽授权交替；复用 ReadForCaller
- target_directory: `services/multisim/infrastructure/compatibility/api`
- permitted_scope: services/multisim/test/cases/target/migration/p6_3_t01_test.cpp
- legacy_source（9 函数，逐函数取证+迁移）:
  - `CoreServiceStub::OnGetRealSimCount` @ services/core/src/core_service_stub.cpp:2003
  - `CoreService::GetRealSimCount` @ services/core/src/core_service.cpp:1175
  - `CoreServiceSim::GetRealSimCount` @ services/core/src/core_service_sim.cpp:1656
  - `CoreServiceSim::GetSimState` @ services/core/src/core_service_sim.cpp:149
  - `MultiSimController::GetSimAccountInfo` @ services/sim/src/multi_sim_controller.cpp:1220
  - `SimManager::GetRealSimCount` @ services/sim/src/sim_manager.cpp:1735
  - `SimManager::IsValidSlotId` @ services/sim/src/sim_manager.cpp:1374
  - `SimManager::GetMaxSimCount` @ services/sim/src/sim_manager.cpp:1720
  - `SimManager::OnInit` @ services/sim/src/sim_manager.cpp:70

### P6.5-T01 — FFRT/Binder 原等待和效果收据
- Owner: Infrastructure | depends_on: 无
- acceptance: 投递拒绝、超时、早回、晚回、重复回包、Stop，区分客户端结束与设备完成
- target_directory: `services/multisim/infrastructure/request`
- permitted_scope: services/multisim/infrastructure/request/, services/multisim/test/cases/target/migration/p6_5_t01_test.cpp
- legacy_source（4 函数，逐函数取证+迁移）:
  - `SimStateHandle::ProcessEvent` @ services/sim/src/sim_state_handle.cpp:850
  - `SimStateManager::UnlockPin` @ services/sim/src/sim_state_manager.cpp:199
  - `RadioProtocolController::ProcessSetRadioProtocolTimeout` @ services/sim/src/radio_protocol_controller.cpp:251
  - `TelRilBase::CreateTelRilRequest` @ services/tel_ril/src/tel_ril_base.cpp:47

### P6.6-T01 — 纯身份类型及 ABI 消费者
- Owner: Infrastructure | depends_on: P1.1-T01
- acceptance: 稀疏 ID、负槽、内部身份不穿越兼容边界，验证 ABI 和包含方向
- target_directory: `services/multisim/infrastructure`
- permitted_scope: services/multisim/infrastructure/, services/multisim/test/cases/target/migration/p6_6_t01_test.cpp
- legacy_source（12 函数，逐函数取证+迁移）:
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

### P7.1 — 核对全配置能力和未装配源
- Owner: Infrastructure | depends_on: 无
- acceptance: 逐项双向签定来源；SIM-062 的支持态需负责人裁决。
- target_directory: `services/multisim/`
- permitted_scope: 当前仅收集证据；产品变更等明确授权。
- legacy_source（0 函数，逐函数取证+迁移）:

## 5. T3 前置依赖（4 项，缺一不可）

1. **本卡 T1 只读取证** 完成（legacy 行为刻画）；
2. **本卡 T2 回归** 完成（legacy Golden 钉死）；
3. **契约裁决** 完成（本卡的 DECISION_REQUIRED 全部按 CD-11~23 裁完；T1/T2 运行中动态产生的新矛盾也要先裁）；
4. **硬前置 depends_on** 的 T3 完成（前置任务的生产代码已落地）。

product_gate（真机/Provider/RIL/HDI/eUICC）是产品阶段 P7 的事，**不是 T3 门禁**，NOT_RUN 记缺口即可。

## 6. 兼容裁决 CD-11~23 摘要

| CD | 主题 | 结论要点 |
|---|---|---|
| CD-11 | 身份下标 | 稠密 simId-1 → 稀疏值对象，越界/负槽/缺席返回哨兵 |
| CD-12 | 迟到回包 | 补代次隔离，在 multisim 内用 SimRuntimeEpoch/SimResourceBarrier 闭环，不改 legacy |
| CD-13 | 错误码 | 对外逐字节一致，内部统一枚举 |
| CD-14 | 部分效果 | 单键原子；多 EF/分片写保留「已写可见、不回滚」 |
| CD-15 | 返回语义 | 恒 SUCCESS/吞错误/缺 RadioResponseInfo/空卡不分 逐字节保留 |
| CD-16 | 敏感脱敏 | PIN/PUK/authData/证书不进日志不持久化 |
| CD-17 | 并发锁 | static 全局锁不继承，按域 FFRT + 明确锁粒度 |
| CD-18 | 重试上限 | 重试次数/归属逐字节一致 |
| CD-19 | 幂等/首帧 | 首帧/重复 no-op/掉电不发布/幂等按 legacy |
| CD-20 | 通道契约 | eSIM 通道/ARA-M 资源键按 T1/T2 Oracle 冻结 |
| CD-21 | SIM-062 | 保留源、不列 GN、不编译、不激活，标注 |
| CD-22 | 产品门禁 | 后置 P7，不阻塞内部 T3 |
| CD-23 | 停排重建 | Stop 75s/排空/Shutdown 按 legacy，重建不泄漏旧实例 |

## 7. 派分任务模板（每个任务固定格式，不简化）

```
① subject："{任务号} {标题}（T3 实现）"
② description = 8 步提示词原文（X=任务号）+ 下面强调块：
   ⚠️ 本卡专属业务范围 = title + acceptance + legacy_entry
   ⚠️ legacy_source 函数清单逐条（缺一个不算完成）
   ⚠️ 完成标准 = 每函数迁到 target + 回归 + T4 审
   ⚠️ 硬前置 depends_on（未就绪先阻塞）
   ⚠️ 契约 = DECISION_REQUIRED（按 CD-11~23 裁完）
③ kind：T3 用 implementation；T4 用 review（独立成员审）
④ inScope/outOfScope/acceptance/verify 按任务 JSON + CD 契约填写
```

## 8. 关键文件索引

- 任务 JSON（唯一事实源）：`docs/SIM_Migration_Tasks.json`
- 8 步提示词原文：`docs/SIM_Migration_Overview.md` #ai-task-prompt
- 任务卡/阶段阶梯：`docs/SIM_Development_Guide.md`
- 编码规范：`docs/MultiSIM_CPP_Coding_Standard.md`（§2.2 + §10）
- 兼容裁决：`docs/reference_archive/architecture/AF2_Compatibility_Decisions_20261208.md`（CD-05~10）+ `AF2_Compatibility_Decisions_Batch2_20261210.md`（CD-11~23）
- T3 前置确认清单 + DR 回链：`docs/SIM_Migration_T3_Prerequisite_Checklist.md`
- 59 任务完整描述：`docs/SIM_Migration_Task_Full_Descriptions.md`
- 执行计划：`docs/SIM_Migration_Execution_Plan_Final.md`
- 归属映射：`docs/SIM_Migration_LegacySource_Ownership_Map.md`
- legacy 测试依赖：`.host-deps/openssl-root`、`.host-deps/runtime-root`、gtest `/home/wwz/sim-host-deps/googletest`

## 9. 验证命令

```
# legacy 后端（钉 Golden）
python3 -B telephony_core_service/services/multisim/test/scripts/test.py run --backend legacy --target sim_primary_slot_real_test --gtest-root /home/wwz/sim-host-deps/googletest --openssl-root .host-deps/openssl-root --runtime-root .host-deps/runtime-root --full-evidence
# target 后端（按任务 filter）
python3 -B telephony_core_service/services/multisim/test/scripts/test.py run --backend target --target sim_test_target_host --filter <MigrationXxx> --gtest-root /home/wwz/sim-host-deps/googletest
# 整树架构/迁移验证（最后串行一次）
python3 -B telephony_core_service/services/multisim/test/scripts/run_architecture.py --with-gn --migration
```
