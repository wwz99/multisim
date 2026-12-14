# SIM 迁移未完成任务完整描述（最新确认）

> 依据 stage_status 重读：**67 个任务全部未闭合**（46 从未开始 + 21 部分有缺口）。
> 每个任务的完成标准 = legacy_source 逐函数迁到 target + 回归 + T4 审查，缺一个不算完成。

## A. 从未开始（46 个）

| 任务 | 标题 | 域 | acceptance | legacy 函数数 |
|---|---|---|---|---|
| P2.5-T01 | 卡型/AID 与透明 EF | Card | 相同 EF 不同文件路径，保留状态字和长度请求顺序 | 31 |
| P2.5-T02 | 线性 EF 读写 | Card | 首尾记录、超界、分阶段失败、Stop 尚未结束；只给对应操作发送结果 | 31 |
| P2.6-T01 | READY、锁定加载和 Refresh | Card | 整轮/局部加载、serial等于边界/回绕/无 serial、同卡字段和邻槽隔离 | 10 |
| P2.6-T02 | RIL IMSI 重取与记录输出 | Card | 空 IMSI 延时重取、有值才按旧序通知，区分 EF IMSI 样板及 MSISDN 桥 | 11 |
| P2.6-T03 | 卡侧语音邮箱、计数和呼转 | Card | MBDN/CPHS 回退、MWI/CPHS MWI、CFIS/CFF 失败与部分写，分别断言 EF  | 9 |
| P2.6-T04 | CPHS/SPN/EONS 视图 | Card | 短名、长名和 OPL/PNN 顺序，复用 codec，搜网保留最终显示决策 | 7 |
| P2.7-T01 | 逐消费者移除废弃接缝 | Card | 按引用、GN、产物和运行验证依赖为零再删；保留仍承担消费的窄端口 | 24 |
| P3.1-T01 | 普通激活与 force | Account | 原返回、设备执行和 active 持久化分开；force 不增加写入 | 7 |
| P3.1-T02 | 卫星/厂商与失败恢复 | Account | 检查真实 Hook、设备未完、旧恢复入口只执行一次 | 7 |
| P3.2-T01 | 逐键写域与初始化角色字段 | Role Assignment | 建行、Reload 及独立 Voice/SMS/Data 并发，冲突拒绝顺序和 Provider 列 | 20 |
| P3.2-T02 | Core/eSIM 同偏好冲突 | Role Assignment | 原写票、迟到收据、角色投影在通知前可见 | 20 |
| P3.3-T01 | B/C1 阶段成功与恢复 | Role Assignment | 原返回和 CHECK/UPDATE/COMPLETE 偏序，旧相应结果不得完成新轮 | 10 |
| P3.3-T02 | DSDS/M0/M2 与厂商换槽 | Role Assignment | 区分产品拓扑、旧通知/参数恢复和真实设备稳定；沿旧策略验证是否重试 | 10 |
| P3.4-T01 | 原生成员和路由冻结 | Device | 逐成员记录请求、路由及会话，匹配协议成员数 | 12 |
| P3.5-T01 | Voice/SMS 清除及回退 | Role Assignment | 无选卡、条件变更、Provider 失败；断言清除值与查询结果 | 10 |
| P3.5-T02 | Data 初始化恢复与通知 | Role Assignment | 原系统参数、有效角色、恢复顺序和最终 Registry 广播 | 10 |
| P4.1-T01 | ADN/FDN 读取与写入 | Card | 记录号边界、PIN2 错误、容量、原返回编码 | 1 |
| P4.1-T02 | PBR/ANR/IAP 多 EF 部分写 | Card | 逐步错误、已写字段可见性、重复调用；不补造回滚 | 1 |
| P4.2-T01 | 短信读取与容量 | Card | 卡型、空记录、错误索引与实际可用容量 | 6 |
| P4.2-T02 | 短信增删改与满卡 | Card | 满容量、记录变更、异步失败与读回 | 6 |
| P4.3-T01 | Envelope、Terminal Response、Call Setup | Card | 槽位、卡态、失败返回与 RIL 顺序 | 6 |
| P4.3-T02 | 主动事件和 SessionEnd | Card | 订阅/注销、换卡和迟到事件，验证 STK/EXT 输出 | 6 |
| P4.4-T01 | 配置加载、APN 重试与重连 | Card | 当前用户、缓存缺失、Provider 断连/重连到真实重试责任 | 9 |
| P4.4-T02 | IMS 芯片能力观察 | Card | 区分芯片能力、用户偏好和账户写权，验证重启与重复触发 | 9 |
| P4.5-T01 | 规则解析与 OpKey 匹配 | Card | 缺字段、规则优先级、MCC/MNC/IMSI/SPN 组合和不匹配 | 13 |
| P4.5-T02 | 卡参数与账户观察 | Card | 观察带来源/代次；仅 Account 接纳落库，验证用户切换与旧观察 | 13 |
| P4.6-T01 | ARA-M 规则与证书匹配 | Card | 空/坏 TLV、规则顺序、身份和权限输出 | 2 |
| P4.6-T02 | ARA-M 通道与退订 | Card | 资源共享、失败关闭、重入与换卡，设备结束后复用 | 2 |
| P5.1-T01 | 开通道与同 AID 复用 | Card | 失败也结清等待；迟到成功走原清理，通道合法性另验 | 9 |
| P5.1-T02 | APDU 与关闭 | Card | 真实资源共享、分片、失败 Close、晚 Close、重复 Stop | 9 |
| P5.2-T01 | EID、库存、Port 及通知 | Card | 正常与低优先级对象、空库存、换端口和回读一致 | 19 |
| P5.2-T02 | Profile 变更及恢复键 | Card | Switch/Disable/Delete/Nickname、两槽恢复键、取消/地址/Reset；原 | 19 |
| P5.3-T01 | 认证与 Prepare | Card | 错误映射、结果关联、请求源；敏感载荷不落诊断 | 14 |
| P5.3-T02 | BPP 解析及分片安装 | Card | 中途失败、旧结果、完成回执；外部任务由现有任务 Owner 驱动 | 14 |
| P5.4-T01 | 本地双返回及 Profile 事件 | Card | 区分上层成功与卡侧效果，关闭回调和迟到通知 | 35 |
| P5.4-T02 | 外仓协作 | Card | 66250/vSIM/厂商 Hook 及通信共享触发时验证真实权属和外部回包 | 35 |
| P6.1-T01 | 启动发布、部分就绪与额外槽 | Infrastructure | Core→RIL→SIM→搜网的依赖，初始化中断和调用可见性 | 25 |
| P6.1-T02 | 生产 Stop/Drain/重建 | Infrastructure | 关闭新准入、已接纳工作与共享宿主资源，验证同进程重建及无旧回调写入 | 25 |
| P6.2-T01 | 条件源和库导出 | Infrastructure | 开闭 eSIM/vSIM、原构造/销毁 ABI、符号、CFI 及实际链接输入 | 5 |
| P6.3-T02 | 真实 SA/IPC/ANI/EXT 兼容桥 | Infrastructure | 检查 Stub/Proxy、App UID、ArkTS isSupported、错误映射与工厂重置仍 | 25 |
| P6.4-T02 | 用户切换、重连和诊断 | Infrastructure | 验证 DataShare ready、常用/非主用户、SIM/OPKEY URI、重连恢复及匿名化 | 11 |
| P6.6-T01 | 纯身份类型及 ABI 消费者 | Infrastructure | 稀疏 ID、负槽、内部身份不穿越兼容边界，验证 ABI 和包含方向 | 12 |
| P7.1 | 核对全配置能力和未装配源 | Infrastructure | 逐项双向签定来源；SIM-062 的支持态需负责人裁决。 | 0 |
| P7.2 | 分 WU 验收、写权切换与旧入口退出 | 跨 Owner | 按批准切换顺序关旧写、执行、后台、恢复与重试；证明启动、常态、失败、重启及回退期间始终单写。 | 0 |
| P7.3 | 真实产品组合回归 | 跨 Owner | 通过 OHOS/ABI/CFI、Provider、RIL/HDI、SA/IPC、HIL、外仓联验；提 | 0 |
| P7.4 | 整个替代闭环后的构建和文档清理 | Infrastructure | 重扫各配置与消费者，排除 Legacy 业务仍在生产链接，验证发布及升级回退。 | 0 |

## B. 部分进展有缺口（21 个）

### P1.1-T01 — GetSlotId/GetSimId/GetTargetSimId 与历史查询

- Owner: Account | **当前缺口: T4 审查 BLOCKED（未真正通过）**
- acceptance: 用 7/101 验证活动槽、首命中、历史无绑定、Reload 前后及原槽被占时的持久身份；比较 GetSimId 的卡/槽/ICCID 顺序、GetTargetSimId 的 ARGUMENT_INVALID/out=0、列表业务与传输返回、读路径副作用及 CD-04 批准差分
- 硬前置 depends_on: 无
- target_directory: `services/multisim/account`
- stage_status 原文: {'T1': 'ENTRY_EVIDENCE_AUDITED_20261207_WITH_GAPS', 'T2': 'PARTIAL_TARGET_CHARACTERIZATION_20261208', 'T3': 'PARTIAL_IMPLEMENTATION_T4_BLOCKED_20261207; COMPATIBILITY_DECIDED_20261208_CD06_CD07_CD08_CD09', 'T4': 'INDEPENDENT_REVIEW_BLOCKED_20261207'}
- legacy_source（38 函数）:
    - `CoreServiceStub::OnGetSlotId` @ services/core/src/core_service_stub.cpp:820
    - `CoreServiceSim::GetSlotId` @ services/core/src/core_service_sim.cpp:347
    - `SimManager::GetSlotId` @ services/sim/src/sim_manager.cpp:691
    - `MultiSimController::GetSlotId` @ services/sim/src/multi_sim_controller.cpp:897
    - `MultiSimController::GetSimId` @ services/sim/src/multi_sim_controller.cpp:915
    - `MultiSimController::GetTargetSimId` @ services/sim/src/multi_sim_controller.cpp:1270
    - `MultiSimController::GetSimAccountInfo` @ services/sim/src/multi_sim_controller.cpp:1220
    - `MultiSimController::GetListFromDataBase` @ services/sim/src/multi_sim_controller.cpp:742
    - `MultiSimController::GetAllListFromDataBase` @ services/sim/src/multi_sim_controller.cpp:768
    - `MultiSimController::SortCache` @ services/sim/src/multi_sim_controller.cpp:795
    - `MultiSimController::ForgetAllData` @ services/sim/src/multi_sim_controller.cpp:136
    - `MultiSimController::ForgetAllData` @ services/sim/src/multi_sim_controller.cpp:151
    - `MultiSimController::InitData` @ services/sim/src/multi_sim_controller.cpp:235
    - `MultiSimMonitor::RefreshData` @ services/sim/src/multi_sim_monitor.cpp:388
    - `MultiSimController::SortAllCache` @ services/sim/src/multi_sim_controller.cpp:826
    - `CoreServiceProxy::GetSlotId` @ frameworks/native/src/core_service_proxy.cpp:909
    - `CoreServiceProxy::GetSimId` @ frameworks/native/src/core_service_proxy.cpp:936
    - `CoreServiceStub::OnGetSimId` @ services/core/src/core_service_stub.cpp:832
    - `CoreService::GetSlotId` @ services/core/src/core_service.cpp:533
    - `CoreService::GetSimId` @ services/core/src/core_service.cpp:538
    - `CoreServiceSim::GetSimId` @ services/core/src/core_service_sim.cpp:356
    - `SimManager::GetSimAccountInfo` @ services/sim/src/sim_manager.cpp:405
    - `SimManager::GetSimId` @ services/sim/src/sim_manager.cpp:708
    - `MultiSimController::IsValidData` @ services/sim/src/multi_sim_controller.cpp:854
    - `CoreManagerInner::GetSimId` @ frameworks/native/src/core_manager_inner.cpp:2276
    - `MultiSimController::SetActiveSim` @ services/sim/src/multi_sim_controller.cpp:1037
    - `MultiSimController::SetActiveSimSatellite` @ services/sim/src/multi_sim_controller.cpp:1056
    - `MultiSimController::GetShowNumber` @ services/sim/src/multi_sim_controller.cpp:1731
    - `MultiSimController::SetShowNumberToDB` @ services/sim/src/multi_sim_controller.cpp:1785
    - `MultiSimController::SetShowName` @ services/sim/src/multi_sim_controller.cpp:1836
    - `CoreServiceStub::OnGetAllSimAccountInfoList` @ services/core/src/core_service_stub.cpp:1929
    - `CoreService::GetAllSimAccountInfoList` @ services/core/src/core_service.cpp:1140
    - `CoreServiceSim::GetAllSimAccountInfoList` @ services/core/src/core_service_sim.cpp:1604
    - `SimManager::GetAllSimAccountInfoList` @ services/sim/src/sim_manager.cpp:1623
    - `MultiSimController::GetAllSimAccountInfoList` @ services/sim/src/multi_sim_controller.cpp:2005
    - `MultiSimController::GetActiveSimAccountInfoList` @ services/sim/src/multi_sim_controller.cpp:1985
    - `SimRdbHelper::QueryAllData` @ services/sim/src/sim_rdb_helper.cpp:465
    - `SimRdbHelper::QueryAllValidData` @ services/sim/src/sim_rdb_helper.cpp:492

### P1.1-T02 — 单字段 Store CRUD

- Owner: Account | **当前缺口: T4 审查 BLOCKED（未真正通过）**
- acceptance: 分别观察 Provider 调用与实际提交、Current/Historical、业务回调和通知；验证前置零写、原始 -1/0/1、101@1 且 Historical 长度 2 的写后错误及重试、读/建行的 identity 和 Close/Release、不覆盖角色列；兼容差异等裁决
- 硬前置 depends_on: 无
- target_directory: `services/multisim/account`
- stage_status 原文: {'T1': 'ENTRY_EVIDENCE_AUDITED_20261208_WITH_GAPS', 'T2': 'TARGET_CHARACTERIZATION_AND_REGRESSION_20261208', 'T3': 'COMPATIBILITY_DECIDED_20261208_CD05_ATOMIC_WRITE; LEGACY_RERUN_PENDING', 'T4': 'INDEPENDENT_REVIEW_BLOCKED_20261207'}
- legacy_source（42 函数）:
    - `SimRdbHelper::InsertData` @ services/sim/src/sim_rdb_helper.cpp:350
    - `SimRdbHelper::QueryDataByIccId` @ services/sim/src/sim_rdb_helper.cpp:430
    - `SimRdbHelper::UpdateDataBySimId` @ services/sim/src/sim_rdb_helper.cpp:526
    - `SimRdbHelper::ForgetAllData` @ services/sim/src/sim_rdb_helper.cpp:557
    - `SimRdbHelper::ForgetAllData` @ services/sim/src/sim_rdb_helper.cpp:600
    - `SimRdbHelper::Insert` @ services/sim/src/sim_rdb_helper.cpp:97
    - `TelephonyDataHelper::CreateSimHelper` @ services/sim/src/telephony_data_helper.cpp:53
    - `TelephonyDataHelper::CreateSimHelper` @ services/sim/src/telephony_data_helper.cpp:63
    - `MultiSimController::GetShowNumber` @ services/sim/src/multi_sim_controller.cpp:1731
    - `MultiSimController::SetShowNumber` @ services/sim/src/multi_sim_controller.cpp:1768
    - `MultiSimController::SetShowNumberToDB` @ services/sim/src/multi_sim_controller.cpp:1785
    - `MultiSimController::SetShowName` @ services/sim/src/multi_sim_controller.cpp:1836
    - `MultiSimController::GetSimTelephoneNumber` @ services/sim/src/multi_sim_controller.cpp:1872
    - `SimFile::UpdateMsisdnNumber` @ services/sim/src/sim_file.cpp:149
    - `MultiSimController::SetSimLabelIndex` @ services/sim/src/multi_sim_controller.cpp:598
    - `MultiSimController::InsertEsimData` @ services/sim/src/multi_sim_controller.cpp:550
    - `MultiSimController::UpdateSimPresent` @ services/sim/src/multi_sim_controller.cpp:2191
    - `MultiSimController::IsEsim` @ services/sim/src/multi_sim_controller.cpp:2181
    - `SimManager::NotifySimSlotsMapping` @ services/sim/src/sim_manager.cpp:1608
    - `MultiSimController::InitData` @ services/sim/src/multi_sim_controller.cpp:235
    - `MultiSimController::GetSimAccountInfo` @ services/sim/src/multi_sim_controller.cpp:1220
    - `SimStateManager::NotifySimSlotsMapping` @ services/sim/src/sim_state_manager.cpp:632
    - `SimStateHandle::SetIccCardState` @ services/sim/src/sim_state_handle.cpp:1206
    - `CoreServiceProxy::SetShowName` @ frameworks/native/src/core_service_proxy.cpp:1380
    - `CoreServiceClient::SetShowName` @ frameworks/native/src/core_service_client.cpp:765
    - `CoreManagerInner::SetShowName` @ frameworks/native/src/core_manager_inner.cpp:2062
    - `CoreServiceStub::OnSetShowName` @ services/core/src/core_service_stub.cpp:1270
    - `CoreService::SetShowName` @ services/core/src/core_service.cpp:630
    - `CoreServiceSim::SetShowName` @ services/core/src/core_service_sim.cpp:633
    - `SimManager::SetShowName` @ services/sim/src/sim_manager.cpp:501
    - `MultiSimController::GetTargetSimId` @ services/sim/src/multi_sim_controller.cpp:1270
    - `MultiSimMonitor::NotifySimAccountChanged` @ services/sim/src/multi_sim_monitor.cpp:800
    - `MultiSimController::InitIccId` @ services/sim/src/multi_sim_controller.cpp:425
    - `MultiSimController::UpdateDataByIccId` @ services/sim/src/multi_sim_controller.cpp:474
    - `MultiSimController::InsertData` @ services/sim/src/multi_sim_controller.cpp:526
    - `SimRdbHelper::Update` @ services/sim/src/sim_rdb_helper.cpp:120
    - `SimRdbHelper::UpdateDataByIccId` @ services/sim/src/sim_rdb_helper.cpp:541
    - `SimRdbHelper::ClearData` @ services/sim/src/sim_rdb_helper.cpp:700
    - `SimManager::SetSimLabelIndexByIccId` @ services/sim/src/sim_manager.cpp:1589
    - `MultiSimController::SetSimLabelIndexByIccId` @ services/sim/src/multi_sim_controller.cpp:616
    - `MultiSimController::SortAllCache` @ services/sim/src/multi_sim_controller.cpp:826
    - `CardFileDetectManager::SaveCardFileDetectData` @ services/sim/src/card_file_detect_manager.cpp:127

### P1.1-T03 — 身份未知的原票恢复

- Owner: Account | **当前缺口: T3 待前置/待复跑**
- acceptance: 验证 Unknown 重复观察写数 1 且可查原票、正确证明后仍有效的原 Session 恰好发布一次 Binding、失效只结原票不覆盖新身份、读/汇合不伪造归因，以及 A 预留、CloseReceipt 和实际 Drain 状态
- 硬前置 depends_on: P1.1-T02
- target_directory: `services/multisim/account`
- stage_status 原文: {'T1': 'BASELINE_CAPTURED_WITH_GAPS', 'T2': 'READY_FOR_HOST_CHARACTERIZATION', 'T3': 'AWAIT_PREDECESSOR_AND_DISCOVERY_GAP_EVIDENCE', 'T4': 'NOT_RUN'}
- legacy_source（21 函数）:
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

- Owner: Account | **当前缺口: T3 待前置/待复跑**
- acceptance: 有行/无行/可信 ABSENT，区分占位展示与已接纳绑定
- 硬前置 depends_on: P1.1-T01, P2.1-T02
- target_directory: `services/multisim/account/discovery`
- stage_status 原文: {'T1': 'SOURCE_AUDIT_STARTED', 'T2': 'HOST_EXECUTED_WITH_OPEN_GAPS', 'T3': 'AWAIT_PREDECESSOR_AND_CHARACTERIZATION', 'T4': 'NOT_RUN'}
- legacy_source（30 函数）:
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

### P1.2-T02 — 当前/历史 Reload 原子接纳

- Owner: Account | **当前缺口: T3 待前置/待复跑**
- acceptance: 乱序读、源用户切换、探测写与快照竞争，保留合法新字段/角色
- 硬前置 depends_on: P1.1-T01, P2.1-T02, P1.2-T01
- target_directory: `services/multisim/account/discovery`
- stage_status 原文: {'T1': 'SOURCE_AUDIT_STARTED', 'T2': 'HOST_EXECUTED_WITH_OPEN_GAPS', 'T3': 'AWAIT_PREDECESSOR_AND_CHARACTERIZATION', 'T4': 'NOT_RUN'}
- legacy_source（30 函数）:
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

- Owner: Account | **当前缺口: T1/T2 部分，T3 未开始**
- acceptance: 已知历史 ICCID 无 Binding 可写标签；未知 ICCID 遵守 CD-01；资料字段不覆盖角色
- 硬前置 depends_on: P1.1-T02
- target_directory: `services/multisim/account`
- stage_status 原文: {'T1': 'SOURCE_AUDIT_STARTED', 'T2': 'HOST_EVIDENCE_CAPTURED'}
- legacy_source（20 函数）:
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

- Owner: Account | **当前缺口: T1/T2 部分，T3 未开始**
- acceptance: 无 Binding 返回 CD-02 双值且零 Provider；绑定切换后旧写只归原字段
- 硬前置 depends_on: P1.1-T02
- target_directory: `services/multisim/account`
- stage_status 原文: {'T1': 'SOURCE_AUDIT_STARTED', 'T2': 'HOST_EVIDENCE_CAPTURED'}
- legacy_source（20 函数）:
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

### P1.4-T01 — 初始化号码与顺序回退

- Owner: Account | **当前缺口: T3 待前置/待复跑**
- acceptance: EF/MSISDN/IMPU/库值用不同值，断言被读分支、优先级和空串行为
- 硬前置 depends_on: P2.6-T02
- target_directory: `services/multisim/account/number`
- stage_status 原文: {'T1': 'SOURCE_AUDIT_STARTED', 'T2': 'HOST_EXECUTED_WITH_OPEN_GAPS', 'T3': 'AWAIT_PREDECESSOR_AND_CHARACTERIZATION', 'T4': 'NOT_RUN'}
- legacy_source（7 函数）:
    - `MultiSimController::GetShowNumber` @ services/sim/src/multi_sim_controller.cpp:1731
    - `MultiSimController::SetShowNumber` @ services/sim/src/multi_sim_controller.cpp:1768
    - `MultiSimController::SetShowNumberToDB` @ services/sim/src/multi_sim_controller.cpp:1785
    - `MultiSimController::SetShowName` @ services/sim/src/multi_sim_controller.cpp:1836
    - `MultiSimController::GetSimTelephoneNumber` @ services/sim/src/multi_sim_controller.cpp:1872
    - `SimFile::UpdateMsisdnNumber` @ services/sim/src/sim_file.cpp:149
    - `SimRdbHelper::Insert` @ services/sim/src/sim_rdb_helper.cpp:97

### P1.4-T02 — 后台号码回写

- Owner: Account | **当前缺口: T3 待前置/待复跑**
- acceptance: 任务实际执行时冻结目标，卡写失败和原独立回写分别观察；按 CD-03 拒绝污染新 Binding
- 硬前置 depends_on: P2.6-T02
- target_directory: `services/multisim/account/number`
- stage_status 原文: {'T1': 'SOURCE_AUDIT_STARTED', 'T2': 'HOST_EXECUTED_WITH_OPEN_GAPS', 'T3': 'AWAIT_PREDECESSOR_AND_CHARACTERIZATION', 'T4': 'NOT_RUN'}
- legacy_source（7 函数）:
    - `MultiSimController::GetShowNumber` @ services/sim/src/multi_sim_controller.cpp:1731
    - `MultiSimController::SetShowNumber` @ services/sim/src/multi_sim_controller.cpp:1768
    - `MultiSimController::SetShowNumberToDB` @ services/sim/src/multi_sim_controller.cpp:1785
    - `MultiSimController::SetShowName` @ services/sim/src/multi_sim_controller.cpp:1836
    - `MultiSimController::GetSimTelephoneNumber` @ services/sim/src/multi_sim_controller.cpp:1872
    - `SimFile::UpdateMsisdnNumber` @ services/sim/src/sim_file.cpp:149
    - `SimRdbHelper::Insert` @ services/sim/src/sim_rdb_helper.cpp:97

### P2.1-T01 — 卡状态、锁因与卡型查询

- Owner: Card | **当前缺口: T4 已过组件级，产品验证 NOT_RUN**
- acceptance: 按源码矩阵验证物理卡/eSIM UNKNOWN、无卡/非法槽/未初始化的四项返回及 out、PIN/PUK/个性化锁因、同 raw 类型与换卡。分开断言真实 Registry/Observer、重复观察及邻槽。
- 硬前置 depends_on: 无
- target_directory: `services/multisim/card/state`
- stage_status 原文: {'T1': 'BASELINE_CAPTURED_WITH_GAPS', 'T2': 'HOST_EXECUTED_WITH_OPEN_GAPS', 'T3': 'CARD_OWNER_FIX_VERIFIED', 'T4': 'CARD_COMPONENT_PASS; PUBLIC_API_AND_PRODUCT_NOT_RUN'}
- legacy_source（51 函数）:
    - `SimManager::GetSimState` @ services/sim/src/sim_manager.cpp:208
    - `SimManager::GetSimIccStatus` @ services/sim/src/sim_manager.cpp:219
    - `SimManager::GetCardType` @ services/sim/src/sim_manager.cpp:230
    - `SimManager::HasSimCard` @ services/sim/src/sim_manager.cpp:186
    - `SimStateHandle::ProcessIccCardState` @ services/sim/src/sim_state_handle.cpp:404
    - `SimStateHandle::GetSimCardData` @ services/sim/src/sim_state_handle.cpp:640
    - `SimStateHandle::HandleSimAbsent` @ services/sim/src/sim_state_handle.cpp:453
    - `IccFile::NotifyRegistrySimState` @ services/sim/src/icc_file.cpp:777
    - `SimFileManager::InitSimFile` @ services/sim/src/sim_file_manager.cpp:113
    - `SimFileManager::InitIccFileController` @ services/sim/src/sim_file_manager.cpp:154
    - `SimFileManager::ChangeSimFileByCardType` @ services/sim/src/sim_file_manager.cpp:927
    - `SimFileManager::Init` @ services/sim/src/sim_file_manager.cpp:60
    - `IccFileController::ObtainBinaryFile` @ services/sim/src/icc_file_controller.cpp:338
    - `IccFileController::ObtainBinaryFile` @ services/sim/src/icc_file_controller.cpp:358
    - `MultiSimController::SetSimLabelIndex` @ services/sim/src/multi_sim_controller.cpp:598
    - `MultiSimController::InsertEsimData` @ services/sim/src/multi_sim_controller.cpp:550
    - `MultiSimController::UpdateSimPresent` @ services/sim/src/multi_sim_controller.cpp:2191
    - `MultiSimController::IsEsim` @ services/sim/src/multi_sim_controller.cpp:2181
    - `SimManager::NotifySimSlotsMapping` @ services/sim/src/sim_manager.cpp:1608
    - `MultiSimController::InitData` @ services/sim/src/multi_sim_controller.cpp:235
    - `MultiSimController::GetSimAccountInfo` @ services/sim/src/multi_sim_controller.cpp:1220
    - `SimStateManager::NotifySimSlotsMapping` @ services/sim/src/sim_state_manager.cpp:632
    - `SimStateHandle::SetIccCardState` @ services/sim/src/sim_state_handle.cpp:1206
    - `SimManager::HasSimCardInner` @ services/sim/src/sim_manager.cpp:201
    - `SimManager::IsEsim` @ services/sim/src/sim_manager.cpp:1633
    - `SimStateManager::HasSimCard` @ services/sim/src/sim_state_manager.cpp:82
    - `SimStateManager::UnlockPin` @ services/sim/src/sim_state_manager.cpp:199
    - `SimStateManager::UnlockPuk` @ services/sim/src/sim_state_manager.cpp:239
    - `SimStateHandle::HasSimCard` @ services/sim/src/sim_state_handle.cpp:165
    - `SimStateHandle::UpdateSimStateToStateRegistry` @ services/sim/src/sim_state_handle.cpp:483
    - `SimStateHandle::SimStateEscape` @ services/sim/src/sim_state_handle.cpp:923
    - `SimStateHandle::SimLockStateEscape` @ services/sim/src/sim_state_handle.cpp:961
    - `SimStateHandle::CardTypeEscape` @ services/sim/src/sim_state_handle.cpp:1009
    - `SimStateHandle::IsEsim` @ services/sim/src/sim_state_handle.cpp:1266
    - `IccState::IccState` @ services/sim/src/icc_state.cpp:20
    - `MultiSimHelper::IsEsim` @ services/sim/src/multi_sim_helper.cpp:302
    - `SimFileManager::GetIccTypeByCardType` @ services/sim/src/sim_file_manager.cpp:950
    - `CoreServiceStub::OnHasSimCard` @ services/core/src/core_service_stub.cpp:661
    - `CoreServiceStub::OnGetSimState` @ services/core/src/core_service_stub.cpp:673
    - `CoreServiceStub::OnGetCardType` @ services/core/src/core_service_stub.cpp:700
    - `CoreServiceSim::HasSimCard` @ services/core/src/core_service_sim.cpp:121
    - `CoreServiceSim::GetSimState` @ services/core/src/core_service_sim.cpp:149
    - `CoreServiceSim::GetCardType` @ services/core/src/core_service_sim.cpp:196
    - `CoreManagerInner::GetSimIccStatus` @ frameworks/native/src/core_manager_inner.cpp:2422
    - `CoreServiceProxy::GetSimState` @ frameworks/native/src/core_service_proxy.cpp:604
    - `CoreServiceProxy::GetCardType` @ frameworks/native/src/core_service_proxy.cpp:663
    - `CoreServiceClient::HasSimCard` @ frameworks/native/src/core_service_client.cpp:326
    - `CoreServiceClient::GetSimState` @ frameworks/native/src/core_service_client.cpp:364
    - `MultiSimsCapabilityMgr::IsMultiSimsCapabilitySupported` @ common/capability_mgr/src/multi_sims_capability_manager.cpp:28
    - `TelRilSim::GetSimCardStatusResponse` @ services/tel_ril/src/tel_ril_sim.cpp:159
    - `simIccStatusMap_` @ utils/common/include/enum_convert.h:350

### P2.1-T02 — 可信拔卡与映射代次

- Owner: Card | **当前缺口: T4 已过组件级，产品验证 NOT_RUN**
- acceptance: 用两槽 g1/g2 验证晚到旧 Session 保留 g2 完整 SimBindingRef 和邻槽、可信当前失效只撤对应 Binding。分别确认映射人工 ABSENT、过期设备回复、标志部分失败、UNKNOWN、过滤与重复状态的可观察副作用及通知偏序。
- 硬前置 depends_on: 无
- target_directory: `services/multisim/card/state`
- stage_status 原文: {'T1': 'BASELINE_CAPTURED_20261208_WITH_GAPS', 'T2': 'TWO_SLOT_TARGET_TIMELINE_ADDED_20261208; MAPPING_SOURCE_AND_FLAG_NOT_RUN', 'T3': 'HOST_COMPONENT_TIMELINE_EVIDENCE_ADDED_20261208; MAPPING_SOURCE_AND_FLAG_NOT_RUN; PRODUCT_GATED', 'T4': 'CARD_COMPONENT_PASS_20261208; MAPPING_NOTIFICATION_PRODUCT_BLOCKED; SUBMISSION_SCOPE_NEEDS_DECISION'}
- legacy_source（34 函数）:
    - `SimManager::GetSimState` @ services/sim/src/sim_manager.cpp:208
    - `SimManager::GetSimIccStatus` @ services/sim/src/sim_manager.cpp:219
    - `SimManager::GetCardType` @ services/sim/src/sim_manager.cpp:230
    - `SimManager::HasSimCard` @ services/sim/src/sim_manager.cpp:186
    - `SimStateHandle::ProcessIccCardState` @ services/sim/src/sim_state_handle.cpp:404
    - `SimStateHandle::GetSimCardData` @ services/sim/src/sim_state_handle.cpp:640
    - `SimStateHandle::HandleSimAbsent` @ services/sim/src/sim_state_handle.cpp:453
    - `IccFile::NotifyRegistrySimState` @ services/sim/src/icc_file.cpp:777
    - `SimFileManager::InitSimFile` @ services/sim/src/sim_file_manager.cpp:113
    - `SimFileManager::InitIccFileController` @ services/sim/src/sim_file_manager.cpp:154
    - `SimFileManager::ChangeSimFileByCardType` @ services/sim/src/sim_file_manager.cpp:927
    - `SimFileManager::Init` @ services/sim/src/sim_file_manager.cpp:60
    - `IccFileController::ObtainBinaryFile` @ services/sim/src/icc_file_controller.cpp:338
    - `IccFileController::ObtainBinaryFile` @ services/sim/src/icc_file_controller.cpp:358
    - `MultiSimController::SetSimLabelIndex` @ services/sim/src/multi_sim_controller.cpp:598
    - `MultiSimController::InsertEsimData` @ services/sim/src/multi_sim_controller.cpp:550
    - `MultiSimController::UpdateSimPresent` @ services/sim/src/multi_sim_controller.cpp:2191
    - `MultiSimController::IsEsim` @ services/sim/src/multi_sim_controller.cpp:2181
    - `SimManager::NotifySimSlotsMapping` @ services/sim/src/sim_manager.cpp:1608
    - `MultiSimController::InitData` @ services/sim/src/multi_sim_controller.cpp:235
    - `MultiSimController::GetSimAccountInfo` @ services/sim/src/multi_sim_controller.cpp:1220
    - `SimStateManager::NotifySimSlotsMapping` @ services/sim/src/sim_state_manager.cpp:632
    - `SimStateHandle::SetIccCardState` @ services/sim/src/sim_state_handle.cpp:1206
    - `CoreManagerInner::NotifySimSlotsMapping` @ frameworks/native/src/core_manager_inner.cpp:2760
    - `SimStateHandle::ObtainIccStatus` @ services/sim/src/sim_state_handle.cpp:537
    - `SimStateHandle::UpdateSimStateToStateRegistry` @ services/sim/src/sim_state_handle.cpp:483
    - `SimStateHandle::ProcessRadioStateUnavailable` @ services/sim/src/sim_state_handle.cpp:1161
    - `SimStateManager::Shutdown` @ services/sim/src/sim_state_manager.cpp:712
    - `MultiSimMonitor::RefreshData` @ services/sim/src/multi_sim_monitor.cpp:388
    - `MultiSimMonitor::NotifySimAccountChanged` @ services/sim/src/multi_sim_monitor.cpp:800
    - `MultiSimMonitor::ResetSimLoadAccount` @ services/sim/src/multi_sim_monitor.cpp:842
    - `MultiSimController::ForgetAllData` @ services/sim/src/multi_sim_controller.cpp:151
    - `SimRdbHelper::ForgetAllData` @ services/sim/src/sim_rdb_helper.cpp:600
    - `IccFile::ClearData` @ services/sim/src/icc_file.cpp:804

### P2.2-T01 — 硬件资源键与组申请

- Owner: Device | **当前缺口: T1/T2 部分，T3 未开始**
- acceptance: 四端点双栈、共物理资源和不同路由；无证据拒绝伪造独占
- 硬前置 depends_on: 无
- target_directory: `services/multisim/device/resource`
- stage_status 原文: {'T1': 'SOURCE_AUDIT_DONE_20261208', 'T2': 'HOST_EVIDENCE_CAPTURED; MIGRATION_P22T01_1_PASS_20261208; TARGET_6_RERUN_PASS_20261208; LEGACY_RERUN_BLOCKED_PINNED_DEPS_20261208'}
- legacy_source（11 函数）:
    - `RadioProtocolController::SetRadioProtocol` @ services/sim/src/radio_protocol_controller.cpp:104
    - `RadioProtocolController::Init` @ services/sim/src/radio_protocol_controller.cpp:32
    - `RadioProtocolController::ProcessSetRadioProtocolTimeout` @ services/sim/src/radio_protocol_controller.cpp:251
    - `TelRilBase::CreateTelRilRequest` @ services/tel_ril/src/tel_ril_base.cpp:47
    - `EsimFile::ObtainChannelSuccessExclusive` @ services/sim/src/esim_file.cpp:77
    - `EsimFile::ObtainChannelSuccessAllowSameAidReuse` @ services/sim/src/esim_file.cpp:107
    - `EsimFile::ProcessEsimOpenChannelDone` @ services/sim/src/esim_file.cpp:391
    - `EsimFile::SyncCloseChannel` @ services/sim/src/esim_file.cpp:134
    - `EsimFile::SendApduData` @ services/sim/src/esim_file.cpp:1608
    - `SimStateHandle::ProcessEvent` @ services/sim/src/sim_state_handle.cpp:850
    - `SimStateManager::UnlockPin` @ services/sim/src/sim_state_manager.cpp:199

### P2.2-T02 — 结束、隔离及资源复用

- Owner: Device | **当前缺口: T3 已做，T4 未落账/未审**
- acceptance: 等待超时、设备迟到结束、重复回包、Stop；在实际结束前拒绝复用
- 硬前置 depends_on: 无
- target_directory: `services/multisim/device/resource`
- stage_status 原文: {'T1': 'SOURCE_AUDIT_DONE_20261208_D2D07', 'T2': 'MIGRATION_P22T02_2_PASS_20261208', 'T3': 'T3_VERIFIED_20261208_NO_PROD_CHANGE'}
- legacy_source（11 函数）:
    - `RadioProtocolController::SetRadioProtocol` @ services/sim/src/radio_protocol_controller.cpp:104
    - `RadioProtocolController::Init` @ services/sim/src/radio_protocol_controller.cpp:32
    - `RadioProtocolController::ProcessSetRadioProtocolTimeout` @ services/sim/src/radio_protocol_controller.cpp:251
    - `TelRilBase::CreateTelRilRequest` @ services/tel_ril/src/tel_ril_base.cpp:47
    - `EsimFile::ObtainChannelSuccessExclusive` @ services/sim/src/esim_file.cpp:77
    - `EsimFile::ObtainChannelSuccessAllowSameAidReuse` @ services/sim/src/esim_file.cpp:107
    - `EsimFile::ProcessEsimOpenChannelDone` @ services/sim/src/esim_file.cpp:391
    - `EsimFile::SyncCloseChannel` @ services/sim/src/esim_file.cpp:134
    - `EsimFile::SendApduData` @ services/sim/src/esim_file.cpp:1608
    - `SimStateHandle::ProcessEvent` @ services/sim/src/sim_state_handle.cpp:850
    - `SimStateManager::UnlockPin` @ services/sim/src/sim_state_manager.cpp:199

### P2.3-T01 — PIN2/PUK2 与改 PIN/锁状态

- Owner: Card | **当前缺口: T3 待前置/待复跑**
- acceptance: 独立于 PIN1，校验剩余次数、错误顺序、乱序回包及无 simId
- 硬前置 depends_on: P2.1-T01, P2.2-T01
- target_directory: `services/multisim/card/security`
- stage_status 原文: {'T1': 'SOURCE_AUDIT_STARTED', 'T2': 'NOT_RUN', 'T3': 'AWAIT_PREDECESSOR_AND_CHARACTERIZATION', 'T4': 'NOT_RUN'}
- legacy_source（18 函数）:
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

- Owner: Card | **当前缺口: T3 待前置/待复跑**
- acceptance: 锁类型与 AID，保留 sw1/sw2 和包装返回，禁止诊断持久化认证数据
- 硬前置 depends_on: P2.1-T01, P2.2-T01
- target_directory: `services/multisim/card/security`
- stage_status 原文: {'T1': 'SOURCE_AUDIT_STARTED', 'T2': 'NOT_RUN', 'T3': 'AWAIT_PREDECESSOR_AND_CHARACTERIZATION', 'T4': 'NOT_RUN'}
- legacy_source（18 函数）:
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

### P2.4-T01 — GSM/CPHS/号码纯解码

- Owner: Card | **当前缺口: T3 已做，T4 未落账/未审**
- acceptance: 首 FF、扩展 ESC、连续 ESC、奇数半字节；保留字节级 Oracle
- 硬前置 depends_on: 无
- target_directory: `services/multisim/card/records/codec`
- stage_status 原文: {'T1': 'SOURCE_AUDIT_COMPLETED_20261208_WITH_GAPS', 'T2': 'CPHS_CHARACTERIZED_BY_EXISTING_SIMRECORDSCODEC_20261208; TARGET_CODEC_NOT_IMPLEMENTED_T3; GSM7_UCS_NUMBER_BLOCKED', 'T3': 'CPHS_GSM7_BCD_PARSESPN_IMPLEMENTED_T27_20261209; UCS_CHINESE_BLOCKED; RUNTIME_CODEC_REGISTERED_BY_MAINTAINER'}
- legacy_source（7 函数）:
    - `SIMUtils::Cphs7bitDecodeChar` @ services/sim/src/sim_utils.cpp:212
    - `SIMUtils::Cphs7bitConvertToString` @ services/sim/src/sim_utils.cpp:234
    - `SimFile::ProcessGetSpnCphsDone` @ services/sim/src/sim_file.cpp:1591
    - `SimFile::ProcessGetSpnShortCphsDone` @ services/sim/src/sim_file.cpp:1610
    - `SimFileParse::ParseSpn` @ services/sim/src/sim_file_parse.cpp:30
    - `EsimFile::ProcessAuthenticateServer` @ services/sim/src/esim_file.cpp:3036
    - `EsimFile::ProcessLoadBoundProfilePackage` @ services/sim/src/esim_file.cpp:2114

### P2.4-T02 — PLMN/TLV/ASN.1 纯解析

- Owner: Card | **当前缺口: T3 已做，T4 未落账/未审**
- acceptance: 截断、填充、长度边界与未知 tag；公共 utils 维持原链接归属
- 硬前置 depends_on: 无
- target_directory: `services/multisim/card/records/codec`
- stage_status 原文: {'T1': 'SOURCE_AUDIT_COMPLETED_20261210_WITH_GAPS', 'T2': 'PLMN_TLV_ASN1_CHARACTERIZED_BY_SOURCE_20261210; TARGET_CODEC_NOT_IMPLEMENTED_T3; ASN1_SHARED_UTILS_REUSE_NOT_MOVE', 'T3': 'PLMN_TLV_CODEC_IMPLEMENTED_20261210; ASN1_SHARED_UTILS_REUSE_NOT_MOVE; RUNTIME_CODEC_REGISTERED_BY_MAINTAINER'}
- legacy_source（7 函数）:
    - `SIMUtils::Cphs7bitDecodeChar` @ services/sim/src/sim_utils.cpp:212
    - `SIMUtils::Cphs7bitConvertToString` @ services/sim/src/sim_utils.cpp:234
    - `SimFile::ProcessGetSpnCphsDone` @ services/sim/src/sim_file.cpp:1591
    - `SimFile::ProcessGetSpnShortCphsDone` @ services/sim/src/sim_file.cpp:1610
    - `SimFileParse::ParseSpn` @ services/sim/src/sim_file_parse.cpp:30
    - `EsimFile::ProcessAuthenticateServer` @ services/sim/src/esim_file.cpp:3036
    - `EsimFile::ProcessLoadBoundProfilePackage` @ services/sim/src/esim_file.cpp:2114

### P3.4-T02 — Radio 交接与真设备结束

- Owner: Device | **当前缺口: T3 已做，T4 未落账/未审**
- acceptance: 锁外接交、早回/晚回、部分提交或终止，拒绝重复执行
- 硬前置 depends_on: P2.2-T01, P3.4-T01
- target_directory: `services/multisim/device/radio`
- stage_status 原文: {'T1': 'SOURCE_AUDIT_DONE_20261209', 'T2': 'MIGRATION_P34T02_1_PASS_20261209', 'T3': 'T3_VERIFIED_20261209_ZERO_PROD_CHANGE'}
- legacy_source（12 函数）:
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

### P6.3-T01 — 调用方可见槽数及权限

- Owner: Infrastructure | **当前缺口: T1/T2 部分，T3 未开始**
- acceptance: 0/2/3/厂商原值、无 Manager、三槽授权交替；复用 ReadForCaller
- 硬前置 depends_on: 无
- target_directory: `services/multisim/infrastructure/compatibility/api`
- stage_status 原文: {'T1': 'SOURCE_AUDIT_STARTED', 'T2': 'HOST_EVIDENCE_CAPTURED'}
- legacy_source（9 函数）:
    - `CoreServiceStub::OnGetRealSimCount` @ services/core/src/core_service_stub.cpp:2003
    - `CoreService::GetRealSimCount` @ services/core/src/core_service.cpp:1175
    - `CoreServiceSim::GetRealSimCount` @ services/core/src/core_service_sim.cpp:1656
    - `CoreServiceSim::GetSimState` @ services/core/src/core_service_sim.cpp:149
    - `MultiSimController::GetSimAccountInfo` @ services/sim/src/multi_sim_controller.cpp:1220
    - `SimManager::GetRealSimCount` @ services/sim/src/sim_manager.cpp:1735
    - `SimManager::IsValidSlotId` @ services/sim/src/sim_manager.cpp:1374
    - `SimManager::GetMaxSimCount` @ services/sim/src/sim_manager.cpp:1720
    - `SimManager::OnInit` @ services/sim/src/sim_manager.cpp:70

### P6.4-T01 — 通知与回调死亡

- Owner: Infrastructure | **当前缺口: T3 已做，T4 未落账/未审**
- acceptance: 原注册/反注册、重复通知、静默死亡、排队事件及原六类输出
- 硬前置 depends_on: 无
- target_directory: `services/multisim/infrastructure/compatibility/events`
- stage_status 原文: {'T1': 'SOURCE_AUDIT_COMPLETED_20261208_WITH_GAPS', 'T2': 'HOST_EVIDENCE_CAPTURED; TARGET_CALLBACK_DEATH_REGRESSION_ADDED_20261208; LEGACY_RERUN_BLOCKED_PINNED_DEPS_20261208', 'T3': 'SIX_OUTPUT_DOMAIN_EVENTS_IMPLEMENTED_20261208; ACCOUNT_CALLBACK_REGISTRY_IMPLEMENTED_20261209; LEGACY_RERUN_65_PASS_20261209; PRODUCT_BLOCKED'}
- legacy_source（14 函数）:
    - `SimManager::RegisterCoreNotify` @ services/sim/src/sim_manager.cpp:1306
    - `SimStateHandle::ProcessIccCardState` @ services/sim/src/sim_state_handle.cpp:404
    - `SimFileManager::Init` @ services/sim/src/sim_file_manager.cpp:60
    - `MultiSimMonitor::InitData` @ services/sim/src/multi_sim_monitor.cpp:324
    - `CoreManagerInner::OnInit` @ frameworks/native/src/core_manager_inner.cpp:40
    - `MultiSimMonitor::RegisterSimAccountCallback` @ services/sim/src/multi_sim_monitor.cpp:725
    - `MultiSimMonitor::UnregisterSimAccountCallback` @ services/sim/src/multi_sim_monitor.cpp:764
    - `MultiSimMonitor::NotifySimAccountChanged` @ services/sim/src/multi_sim_monitor.cpp:800
    - `StkController::ProcessEvent` @ services/sim/src/stk_controller.cpp:276
    - `StkController::OnSendRilSessionEnd` @ services/sim/src/stk_controller.cpp:373
    - `StkController::OnIccStateChanged` @ services/sim/src/stk_controller.cpp:344
    - `EsimManager::PublishEsimProfileChange` @ services/sim/src/esim_manager.cpp:419
    - `EsimManager::PublishEsimProfileChange` @ services/sim/src/esim_manager.cpp:634
    - `EsimController::ProcessCommandMessage` @ services/sim/src/esim_controller.cpp:68

### P6.5-T01 — FFRT/Binder 原等待和效果收据

- Owner: Infrastructure | **当前缺口: T1/T2 部分，T3 未开始**
- acceptance: 投递拒绝、超时、早回、晚回、重复回包、Stop，区分客户端结束与设备完成
- 硬前置 depends_on: 无
- target_directory: `services/multisim/infrastructure/request`
- stage_status 原文: {'T1': 'SOURCE_AUDIT_STARTED', 'T2': 'HOST_EVIDENCE_CAPTURED'}
- legacy_source（4 函数）:
    - `SimStateHandle::ProcessEvent` @ services/sim/src/sim_state_handle.cpp:850
    - `SimStateManager::UnlockPin` @ services/sim/src/sim_state_manager.cpp:199
    - `RadioProtocolController::ProcessSetRadioProtocolTimeout` @ services/sim/src/radio_protocol_controller.cpp:251
    - `TelRilBase::CreateTelRilRequest` @ services/tel_ril/src/tel_ril_base.cpp:47

