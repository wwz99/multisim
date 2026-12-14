# SIM 迁移 T3 前置确认清单

> 本清单的依赖与阶段状态是 2026-12-10 快照。生成或派分当前 T3 任务时，须先从当前检出的任务 JSON 重读 `depends_on` 与 `stage_status`；以下待裁决记录按其证据基线追溯，不可替代最新状态。
> 每项 T3 开工前核对四项：
> ① depends_on 硬前置状态；② DECISION_REQUIRED 契约（含 T1/T2 运行中动态新增）；③ T1/T2 证据（本批产出）；④ product_gate（产品阶段，非 T3 门禁）。

| 任务 | 标题 | depends_on 当前状态 | 契约待确认（claim_notes/product_gate 依据） |
|---|---|---|---|
| P2.5-T01 | 卡型/AID 与透明 EF | P2.1-T01(✅T4组件过), P2.2-T01(⚠️部分:['T1', 'T2']) | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |
| P2.5-T02 | 线性 EF 读写 | P2.1-T01(✅T4组件过), P2.2-T01(⚠️部分:['T1', 'T2']), P2.5-T01(❌未开工) | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |
| P2.6-T01 | READY、锁定加载和 Refresh | P2.5-T01(❌未开工) | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |
| P2.6-T02 | RIL IMSI 重取与记录输出 | P2.5-T01(❌未开工) | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |
| P2.6-T03 | 卡侧语音邮箱、计数和呼转 | P2.5-T01(❌未开工), P2.5-T02(❌未开工) | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |
| P2.6-T04 | CPHS/SPN/EONS 视图 | P2.5-T01(❌未开工), P2.4-T01(⚠️部分:['T1', 'T2', 'T3']) | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |
| P2.7-T01 | 逐消费者移除废弃接缝 | P1.4-T01(⚠️部分:['T1', 'T2', 'T3', 'T4']), P1.4-T02(⚠️部分:['T1', 'T2', 'T3', 'T4']), P2.3-T01(⚠️部分:['T1', 'T2', 'T3', 'T4']), P2.3-T02(⚠️部分:['T1', 'T2', 'T3', 'T4']), P2.6-T01(❌未开工), P2.6-T02(❌未开工), P2.6-T03(❌未开工), P2.6-T04(❌未开工), P5.1-T01(❌未开工), P5.1-T02(❌未开工), P5.2-T01(❌未开工), P5.2-T02(❌未开工) | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |
| P3.1-T01 | 普通激活与 force | P2.1-T02(✅T4组件过), P2.2-T02(⚠️部分:['T1', 'T2', 'T3']), P3.4-T01(❌未开工) | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |
| P3.1-T02 | 卫星/厂商与失败恢复 | P2.1-T02(✅T4组件过), P2.2-T02(⚠️部分:['T1', 'T2', 'T3']), P3.4-T01(❌未开工) | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |
| P3.2-T01 | 逐键写域与初始化角色字段 | P1.1-T02(⚠️部分:['T1', 'T2', 'T3', 'T4']), P1.2-T02(⚠️部分:['T1', 'T2', 'T3', 'T4']) | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |
| P3.2-T02 | Core/eSIM 同偏好冲突 | P1.1-T02(⚠️部分:['T1', 'T2', 'T3', 'T4']), P1.2-T02(⚠️部分:['T1', 'T2', 'T3', 'T4']) | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |
| P3.3-T01 | B/C1 阶段成功与恢复 | P2.2-T02(⚠️部分:['T1', 'T2', 'T3']), P3.2-T01(❌未开工), P3.2-T02(❌未开工), P3.4-T01(❌未开工), P3.4-T02(⚠️部分:['T1', 'T2', 'T3']) | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |
| P3.3-T02 | DSDS/M0/M2 与厂商换槽 | P2.2-T02(⚠️部分:['T1', 'T2', 'T3']), P3.2-T01(❌未开工), P3.2-T02(❌未开工), P3.4-T01(❌未开工), P3.4-T02(⚠️部分:['T1', 'T2', 'T3']) | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |
| P3.4-T01 | 原生成员和路由冻结 | P2.2-T01(⚠️部分:['T1', 'T2']) | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |
| P3.5-T01 | Voice/SMS 清除及回退 | P3.2-T01(❌未开工), P3.2-T02(❌未开工) | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |
| P3.5-T02 | Data 初始化恢复与通知 | P3.2-T01(❌未开工), P3.2-T02(❌未开工) | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |
| P4.1-T01 | ADN/FDN 读取与写入 | P2.3-T01(⚠️部分:['T1', 'T2', 'T3', 'T4']), P2.5-T02(❌未开工), P2.6-T01(❌未开工) | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |
| P4.1-T02 | PBR/ANR/IAP 多 EF 部分写 | P2.3-T01(⚠️部分:['T1', 'T2', 'T3', 'T4']), P2.5-T02(❌未开工), P2.6-T01(❌未开工) | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |
| P4.2-T01 | 短信读取与容量 | P2.5-T02(❌未开工), P2.6-T01(❌未开工) | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |
| P4.2-T02 | 短信增删改与满卡 | P2.5-T02(❌未开工), P2.6-T01(❌未开工) | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |
| P4.3-T01 | Envelope、Terminal Response、Call Setup | P2.1-T01(✅T4组件过) | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |
| P4.3-T02 | 主动事件和 SessionEnd | P2.1-T01(✅T4组件过) | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |
| P4.4-T01 | 配置加载、APN 重试与重连 | P2.6-T01(❌未开工) | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |
| P4.4-T02 | IMS 芯片能力观察 | P2.6-T01(❌未开工) | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |
| P4.5-T01 | 规则解析与 OpKey 匹配 | P2.4-T02(⚠️部分:['T1', 'T2', 'T3']), P2.6-T04(❌未开工) | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |
| P4.5-T02 | 卡参数与账户观察 | P2.4-T02(⚠️部分:['T1', 'T2', 'T3']), P2.6-T04(❌未开工) | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |
| P4.6-T01 | ARA-M 规则与证书匹配 | P2.4-T02(⚠️部分:['T1', 'T2', 'T3']), P5.1-T02(❌未开工) | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |
| P4.6-T02 | ARA-M 通道与退订 | P2.4-T02(⚠️部分:['T1', 'T2', 'T3']), P5.1-T02(❌未开工) | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |
| P5.1-T01 | 开通道与同 AID 复用 | P2.1-T02(✅T4组件过), P2.2-T02(⚠️部分:['T1', 'T2', 'T3']) | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |
| P5.1-T02 | APDU 与关闭 | P2.1-T02(✅T4组件过), P2.2-T02(⚠️部分:['T1', 'T2', 'T3']), P5.1-T01(❌未开工) | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |
| P5.2-T01 | EID、库存、Port 及通知 | P5.1-T01(❌未开工), P5.1-T02(❌未开工) | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |
| P5.2-T02 | Profile 变更及恢复键 | P5.1-T01(❌未开工), P5.1-T02(❌未开工) | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |
| P5.3-T01 | 认证与 Prepare | P2.4-T02(⚠️部分:['T1', 'T2', 'T3']), P5.1-T01(❌未开工), P5.1-T02(❌未开工) | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |
| P5.3-T02 | BPP 解析及分片安装 | P2.4-T02(⚠️部分:['T1', 'T2', 'T3']), P5.1-T01(❌未开工), P5.1-T02(❌未开工) | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |
| P5.4-T01 | 本地双返回及 Profile 事件 | P5.2-T01(❌未开工), P5.2-T02(❌未开工), P5.3-T01(❌未开工), P5.3-T02(❌未开工) | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |
| P5.4-T02 | 外仓协作 | P5.2-T01(❌未开工), P5.2-T02(❌未开工), P5.3-T01(❌未开工), P5.3-T02(❌未开工) | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |
| P6.1-T01 | 启动发布、部分就绪与额外槽 | 无 | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |
| P6.1-T02 | 生产 Stop/Drain/重建 | P6.1-T01(❌未开工) | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |
| P6.2-T01 | 条件源和库导出 | P6.1-T01(❌未开工), P6.1-T02(❌未开工) | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |
| P6.3-T02 | 真实 SA/IPC/ANI/EXT 兼容桥 | P6.1-T01(❌未开工) | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |
| P6.4-T02 | 用户切换、重连和诊断 | P1.2-T02(⚠️部分:['T1', 'T2', 'T3', 'T4']) | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |
| P6.6-T01 | 纯身份类型及 ABI 消费者 | P1.1-T01(⚠️部分:['T1', 'T2', 'T3', 'T4']) | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |
| P7.1 | 核对全配置能力和未装配源 | 无 | claim_notes 含待裁决：先核对条件源、能力矩阵和 SIM-062，记录全配置启用证据及负责人裁决。 |
| P7.2 | 分 WU 验收、写权切换与旧入口退出 | P7.1(❌未开工), P7.3(❌未开工) | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |
| P7.3 | 真实产品组合回归 | P7.1(❌未开工), P1.1-T01(⚠️部分:['T1', 'T2', 'T3', 'T4']), P1.1-T02(⚠️部分:['T1', 'T2', 'T3', 'T4']), P1.1-T03(⚠️部分:['T1', 'T2', 'T3', 'T4']), P1.2-T01(⚠️部分:['T1', 'T2', 'T3', 'T4']), P1.2-T02(⚠️部分:['T1', 'T2', 'T3', 'T4']), P1.3-T01(⚠️部分:['T1', 'T2']), P1.3-T02(⚠️部分:['T1', 'T2']), P1.4-T01(⚠️部分:['T1', 'T2', 'T3', 'T4']), P1.4-T02(⚠️部分:['T1', 'T2', 'T3', 'T4']), P2.1-T01(✅T4组件过), P2.1-T02(✅T4组件过), P2.2-T01(⚠️部分:['T1', 'T2']), P2.2-T02(⚠️部分:['T1', 'T2', 'T3']), P2.3-T01(⚠️部分:['T1', 'T2', 'T3', 'T4']), P2.3-T02(⚠️部分:['T1', 'T2', 'T3', 'T4']), P2.4-T01(⚠️部分:['T1', 'T2', 'T3']), P2.4-T02(⚠️部分:['T1', 'T2', 'T3']), P2.5-T01(❌未开工), P2.5-T02(❌未开工), P2.6-T01(❌未开工), P2.6-T02(❌未开工), P2.6-T03(❌未开工), P2.6-T04(❌未开工), P2.7-T01(❌未开工), P3.1-T01(❌未开工), P3.1-T02(❌未开工), P3.2-T01(❌未开工), P3.2-T02(❌未开工), P3.3-T01(❌未开工), P3.3-T02(❌未开工), P3.4-T01(❌未开工), P3.4-T02(⚠️部分:['T1', 'T2', 'T3']), P3.5-T01(❌未开工), P3.5-T02(❌未开工), P4.1-T01(❌未开工), P4.1-T02(❌未开工), P4.2-T01(❌未开工), P4.2-T02(❌未开工), P4.3-T01(❌未开工), P4.3-T02(❌未开工), P4.4-T01(❌未开工), P4.4-T02(❌未开工), P4.5-T01(❌未开工), P4.5-T02(❌未开工), P4.6-T01(❌未开工), P4.6-T02(❌未开工), P5.1-T01(❌未开工), P5.1-T02(❌未开工), P5.2-T01(❌未开工), P5.2-T02(❌未开工), P5.3-T01(❌未开工), P5.3-T02(❌未开工), P5.4-T01(❌未开工), P5.4-T02(❌未开工), P6.1-T01(❌未开工), P6.1-T02(❌未开工), P6.2-T01(❌未开工), P6.3-T01(⚠️部分:['T1', 'T2']), P6.3-T02(❌未开工), P6.4-T01(⚠️部分:['T1', 'T2', 'T3']), P6.4-T02(❌未开工), P6.5-T01(⚠️部分:['T1', 'T2']), P6.6-T01(❌未开工) | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |
| P7.4 | 整个替代闭环后的构建和文档清理 | P7.2(❌未开工) | 暂无已知待裁决；T1/T2 运行时动态新增的矛盾记待裁决 |

## 新增 DECISION_REQUIRED（T1/T2 运行中动态产出，2026-12-10）

### P2.5-T01（t55，收口于 2026-12-10）
- DR-1 ISIM 认证 AID：GetAidByCardType 无 ISIM 分支（落 USIM_AID）vs GetIccTypeByCardType 有 ISIM→ICC_TYPE_IMS（sim_state_handle.cpp:617 vs sim_file_manager.cpp:950，SHA e171313a）
- DR-2 串号丢弃区间 INT32_MAX/HALF_NUMBER 硬编码 + GetNextSerialId 回绕后差值负→不丢弃（sim_file.cpp:198 vs tel_ril_base.cpp:63）
- DR-3 SPN/EONS/PLMN 显示优先级是否本卡范围（contracts #7 明示未验证）
- DR-4 MBDN vs CPHS 邮箱隐式优先序（sim_file_voicemail.cpp:78）
- DR-5 SetVoiceMailCount 部分写语义（MWIS 或 CPHS MWI 任一可写即 true）
- DR-6 ProcessIccReady 仅 USIM/SIM 触发加载，RUIM/ISIM/双模落 invalid 分支
- DR-7 GetSimState HasSimCardInner 语义边界

### P3.4-T01（t90，收口于 2026-12-10）
- DR-8 全局 isCommunicating_ vs 按物理域 barrier 串行化
- DR-9 SIM_SLOT_2 特殊槽跳过
- DR-10 slotCount_ 上限 DUAL_SLOT_COUNT
- DR-11 主/非主 technology+modemId 交换职责
- DR-12 超时后 COMPLETE-FAIL 的 communicationFailed_ 双重置位
- DR-13 SetActiveCommonSim 部分写入偏序
- DR-14 force 旁路准入
- DR-15 NotifySimSlotsMapping 置位先于委托
- DR-16 STK user-confirm 吞失败（范围外记录）

### P3.1-T01（t88，收口于 2026-12-10）
- D1 卫星无 RIL vs 普通有 RIL（multi_sim_controller.cpp:1056 vs :991）
- D2 force 语义不一致（:1008 仍发 RIL vs :1069 连 DB 不写）
- D3 eSIM 校验豁免不一致（SetActiveSim 豁免 vs Satellite 不豁免）
- D4 写后 allLocalCacheInfo_[curSimId-1] 越界部分效果（是否按 CD-05 原子化）
- D5 SetPrimarySlotId already-main 分支 phase 状态残留
- D6 RadioProtocolController::Init 单卡边界（slotCount_=min(real,2)）
- D7 StkManager USER_CONFIRM 短路吞响应
- D8 NotifySimSlotsMapping null 返回 INVALID_VALUE vs LOCAL_PTR_NULL 分歧

### P3.2-T01（t82，收口于 2026-12-10）
- 稠密下标（simId-1 直接下标）
- predicates 空
- 主卡部分效果回滚
- 超时未分离
- 数据卡无校验
- 级联默认数据
- Init 静默
- 纯内存赋值
- 异步 Submit
- 无独立回归（5 边界函数 gap）

### P2.5-T02（t56，收口于 2026-12-10）
- DR 首尾记录索引无本地 bounds 校验
- DR 超界错误码未映射
- DR GET_RESPONSE vs READ/UPDATE 分阶段失败映射位置
- DR Stop 尚未结束写语义
- DR UpdateLinearFixedFile 双重载 path 差异（CheckRightPath vs ObtainElementFilePath）

### P4.1-T01（t62，收口于 2026-12-10）
- DR scope：title/acceptance 含写路径（记录号/PIN2/容量），legacy_source 仅 Query——T3 是否纳入 Add/Del/Update 写路径
- DR Target 落点：card/phonebook（不存在）vs card/runtime skeleton——迁移落点与目标入口
- DR result 出参只 append 不清空（manager.cpp:339-343）——append vs 覆盖
- DR ADN→PBR 替换 IsUiccCard() 含 IMS，注释只写 usim——IMS 卡是否走 PBR
- DR 超时返回部分数据+迟到回包无请求身份隔离（vs AGENTS.md §5.1）——Target 是否引入 Request/Generation 隔离
- DR ClearRecords 早于 simFM null 检查，该失败路径清缓存而其它失败路径不清——部分效果次序是否逐字节保留

### P3.1-T02（t89，收口于 2026-12-10）
- D9 Hook null-safe 语义
- D10 设备完成判据（同步 Poll/Result==NONE）如何映射 Target 异步 AcceptDeviceResult + effect knowledge
- D11 恢复 Resume 只执行一次与迟到回包不污染新 primary
- D12 SetPrimarySlotIdDone 幂等（重复刷新副作用）

### P3.2-T02（t83，收口于 2026-12-10）
- Core/eSIM 同写唯一写者
- SetDsdsMode 无持久化
- sessionId 迟到回包
- 原写票重试
- 超时未分离
- 投影通知前可见
- 广播失败部分效果

### P2.6-T01（t57，收口于 2026-12-10）
- DR serial 等于边界语义（< vs <=）
- DR 回绕后旧批次回包是否误接收（需 epoch/generation 隔离？）
- DR 局部加载 fileToGet_++ 与实际 Obtain 调用对应
- DR 局部 Refresh 具体 msgId 入口（HandleIccRefresh 用 MSG_ID_DEFAULT 必走整轮）

### P3.3-T01（t84，收口于 2026-12-10）
- B/C1 设备效果拆分
- 偏序映射
- 旧迟到回包不完成新轮
- B 路径回滚部分效果
- 重试责任
- 边界无独立回归

### P2.6-T02（t58，收口于 2026-12-10）
- DR 重取次数上限（hasReloadImsi_ 只重取一次，无 RELOAD_ICCID_COUNT 式上限）
- DR SaveCountryCode 在 empty 判断前执行（空 IMSI 也保存国家码）
- DR MNC 长度校验失败是否仍通知
- DR MSISDN 桥具体通知/写回路径不在本卡 11 函数内，需 T3 联验

### P4.6-T02（t73，收口于 2026-12-10）
- D1 IsOneTlvCompleted from_chars off-by-one 只读长度高半字节（与 readOneByte 读 2 字符矛盾）
- D2 证书大小写敏感
- D3 重试单次
- D4 空规则 SUCCESS+false
- D5 LOCKED 不清规则
- D6 退订缺失（Init 注册持强引用且无 UnRegisterCoreNotify）
- D7 失败分支未结束等待
- D8 迟到回包无请求代次
- D9 部分解析不校验
- D10 rules_ 无锁并发

### P3.3-T02（t85，收口于 2026-12-10）
- DSDS 持久化
- M0/M2 交换实际语义
- 厂商换槽映射归属
- 旧通知恢复原子性
- 设备稳定判定
- 重试上限

### P6.1-T01（t91，收口于 2026-12-10）
- eSIM 停用阈值
- GetSimCardData 序号/SenseSwitch 映射
- 槽3可见性裁剪
- GetSimAccountInfo 敏感字段裁剪
- 分布式增容
- OnDataShareReady 触发条件
- Stop 75s 谓词
- CreateSimHelper waitTime

### P2.6-T03（t59，收口于 2026-12-10）
- DR MBDN/CPHS 回退优先序
- DR SetVoiceMailCount 部分写语义
- DR SetVoiceCallForwarding 部分写语义
- DR FillNumber 用容器 at 需迁移时替换
- DR 分别断言 EF/读缓存为 T3 测试设计（本卡 existing_tests=[]）

### P3.5-T01（t86，收口于 2026-12-10）
- 清除值 0 语义
- 空 cache 清除报错
- SMS 回退条件
- 数据卡无校验
- predicates 空
- 广播失败部分效果

### P2.6-T04（t60，收口于 2026-12-10）
- DR OPL/PNN 排序归属（PlmnFile/SimFileManager 层 vs P2.4-T02）
- DR 短名 vs 长名回退归属
- DR 搜网最终显示决策边界（T3 需断言"不决定显示顺序"）

### P3.5-T02（t87，收口于 2026-12-10）
- 数据卡无校验
- SetParameter 失败未检查
- 恢复顺序
- 恒 SUCCESS
- predicates 空

### P4.2-T01（t64，收口于 2026-12-10）
- DR CDMA 分支丢弃 smsc（AddCdmaSimMessage/CdmaSimMessageParam 无 smsc 字段）
- DR 分层错误码不一致：Manager 空 Controller→LOCAL_PTR_NULL，Controller 空 RIL→CORE_ERR_SIM_CARD_UPDATE_FAILED
- DR 读取超时/错误返回陈旧 smsList_（只在 null 分支清列表）
- DR 空卡 vs 无 Controller 对外不可区分（behavior_contracts 要求区分）
- DR SimSmsController::mtx_ 为 static 全局锁，跨槽串行（设计 e40 已注 std::mutex 非 FFRT）
- DR IsCdmaCardType 仅 SINGLE_MODE_RUIM_CARD(30)→CDMA，双模含 RUIM 走 GSM
- DR 完成事件缺 RadioResponseInfo 视为成功（先 responseReady_=true，仅 error!=NONE 才 false；已有测试 TEST_CONFIRMED）
- DR status/index 不校验直接透传 RIL（对比 P4.1 电话簿 CheckValueAndOperation）

### P2.7-T01（t61，收口于 2026-12-10）
- DR PIN1/PIN2 等待时间不一致（UnlockPin WAIT_TIME_LONG_SECOND vs UnlockPin2 WAIT_TIME_SECOND）
- DR 两种串号机制并存（sequence/appliedStatus_ vs serialId）
- DR UnlockPin 成功副作用（LOCKED→NOT_READY + cacheAssetPinForUpgrade）
- DR 12 硬前置（P1.4/P2.3/P2.6/P5.1/P5.2）均 PLANNED，T3 移除接缝无法启动

### P4.1-T02（t63，收口于 2026-12-10）
- DR 已写字段可见性（ADN 成功 ANR 失败无回滚）
- DR 重试仅一次
- DR PBR 类型 TYPE1/TYPE2/TYPE3 分支语义
- DR 空 PBR 是否算失败

### P5.1-T01（t74，收口于 2026-12-10）
- D1 resultPtr-null 开通道失败不唤醒（与 channelId<=0 唤醒矛盾）
- D2 occupyChannelMutex_.try_lock() 迟到判据
- D3 单一 currentChannelId_ 无请求代次
- D4 迟到 close 无条件清零
- D5 两把通道互斥锁不一致（ListNotifications 不持 currentChannelIdOccupiedMutex_）
- D6 复用判据窗口
- D7 关闭哨兵 0/-1 不一致
- D8 OnInit 编译期/运行时双特性门+SIM_SLOT_2
- D9 通知子节点缺失静默
- D10 serial wrap 非原子
- D11 全局请求票归属（与 P2.3-T02 卡请求票同源）

### P4.2-T02（t65，收口于 2026-12-10；与 P4.2-T01 重叠 3 条已记，新增 4 条）
- DR 满卡无本地容量检查（依赖 RIL 错误）
- DR 异步失败效果未知，无重试/补偿/读回
- DR 写后缓存不回填，读回一致性靠重读
- DR 写成功/满卡/读回无既有覆盖（无 dedicated 用例）

### P6.1-T02（t92，收口于 2026-12-10）
- Stop 75s 谓词
- 排空四分类粒度
- 共享宿主资源归属
- Shutdown 顺序

### P5.1-T02（t75，收口于 2026-12-10；D1-D11 随 P5.1-T01 结转，新增 4 条）
- D12 单片超时部分效果不回滚不关闭
- D13 CommBuildOneApduReqInfo 只取首片丢其余
- D14 接收错误 SW 不追加数据与空结果合并
- D15 失败 Close 本地清零与真实未关不一致

### P4.3-T01（t66，收口于 2026-12-10）
- DR TR/Envelope 吞掉 RIL 错误（结果变量从不读，仅按 responseFinished_ 返回），CallSetup 传播错误
- DR 三命令空指针错误码不一致（LOCAL_PTR_NULL vs TELEPHONY_ERR_FAIL）
- DR CallSetup 超时返回初值 FAIL，TR/Envelope 超时→RIL_CMD_FAIL
- DR SimManager 槽位校验错误码不一致（LOCAL_PTR_NULL vs SLOTID_INVALID）
- DR 用户确认前缀 "00" 短路忽略 EXT 返回值
- DR CallSetup 结果变量初值 FAIL vs TR/Envelope 初值 0
- DR 首帧/重复语义 + 卡态转换（PRESENT→ABSENT 发布，ABSENT→PRESENT SendStkIsReady；Radio 掉电不发布）
- DR ProcessEvent 中 CALL_SETUP/IS_READY 为 no-op 分支

### P6.2-T01（t93，收口于 2026-12-10）
- eSIM 开关粒度
- EXT 归属
- 共享 RIL 生命周期
- 构造/销毁 ABI
- 额外槽硬编码 vs 运行时加入

### P4.3-T02（t67，收口于 2026-12-10；与 P4.3-T01 重叠 1 条已记，新增 6 条）
- DR 订阅/注销生命周期不对称（RegisterEvents 有 Lifecycle 守卫，UnRegisterEvents 无；~StkManager 只 UnRegister 不 StopEvents）
- DR 换卡首帧/重复语义（ABSENT→PRESENT SendStkIsReady，重复态 no-op，掉电置 ABSENT 不发布）
- DR 迟到事件无会话关联/去重
- DR 主动命令重试队列（入队+10 次+3000ms，耗尽不 pop 队头）
- DR PublishStkEvent 权限前置（bundle 空/非系统 App/SAM 不可用→不发布）
- DR OnIccRefresh 发布载荷（cardStatus 固定 PRESENT，refreshResult 默认 0）

### P5.2-T01（t76，收口于 2026-12-10）
- D1 双结果
- D2 refresh 丢弃
- D3 失败也写参数部分效果
- D4 LAST_DEACTIVE_PROFILE 双写
- D5 Port 缓存漂移
- D6 普通/低优先级双对象图资源共享
- D7 错误码粒度不一致
- D8 CA guard 不对称
- D9 CA 异步+失败静默
- D10 通知未知 what
- D11 通知子节点缺失结转 P5.1
- D12 空库存 vs 错误信号

### P5.2-T02（t77，收口于 2026-12-10；D1-D12 随 P5.2-T01 结转，新增 5 条）
- D13 外层返回语义不一致（CancelSession 失败 FAIL vs Profile 操作恒 SUCCESS）
- D14 恢复键归属三分
- D15 恢复键读侧 simId-1 稠密下标与稀疏 simId 矛盾
- D16 恢复键取值时点不一致
- D17 66250 边界

### P6.3-T02（t94，收口于 2026-12-10）
- GetTargetSimId 稠密下标
- INVALID_VALUE 哨兵
- 槽3能力裁剪
- eSIM SA 回调不对称
- 槽3厂商换路归属
- EXT getSlotIdExt_ 优先级

### P4.4-T01（t68，收口于 2026-12-10）
- DR QueryImsSwitch 恒成功，忽略 QueryDataByIccId 返回
- DR 两个 UNKNOWN 常量同名同值(-1)
- DR AnnounceOperatorConfigChanged 不发布却返回 true
- DR PdpProfileRdbHelper 槽位上界 SIM_SLOTS=3
- DR APN 重试责任（延迟 10s×5+Lifecycle 守卫）
- DR SimAccountManager::Init 校验/创建次序
- DR SimRdbHelper::Insert 空 helper 返回 INVALID_VALUE
- DR LoadOperatorConfig 失败不 Announce
- DR UpdateImsCapFromChip 芯片能力归属 Card

### P5.3-T01（t78，收口于 2026-12-10）
- D1 OnLoadSystemAbilityFail 不 notify+非原子（与 P6.3-T02 eSIM SA 回调不对称同源）
- D2 全局 g_loadMutex/g_cv 共享
- D3 认证/Prepare 外层恒 SUCCESS 与 CancelSession FAIL 不一致
- D4 敏感载荷脱敏边界
- D5 结果关联无请求代次
- D6 BPP 错误统一 false 不可分
- D7 RealProcessLoadBoundProfilePackageDone 先写 response_ 原始 hex
- D8 死亡接收 promote() 已死对象不清理

### P4.4-T02（t69，收口于 2026-12-10；与 P4.4-T01 重叠 2 条已记，新增 6 条）
- DR 三权分离边界（芯片能力 vs 用户偏好 vs 账户写权）
- DR UpdateImsCapFromChip 无条件置 done 标志（加载失败也置）
- DR 换卡/重启重置条件
- DR 条件 CHR 上报
- DR isLoadingConfig_ 防重入
- DR iccidCache_ 空时更新 + 入口错误码差异

### P5.3-T02（t79，收口于 2026-12-10；D1-D8 随 P5.3-T01 结转，新增 4 条）
- D9 中途失败部分效果（单片超时 return 不回滚不关闭）
- D10 旧结果污染（recvCombineStr_ 无代次）
- D11 完成回执≠Profile 可用（resultCode_=0）
- D12 BPP 解码只取根节点边界

### P6.4-T02（t95，收口于 2026-12-10）
- DataShare ready 触发条件
- 用户切换双条件不对称
- UpdateAllSimData RESET 双门
- SIM/OPKEY URI
- 诊断匿名化
- SA 重连恢复归属

### P5.4-T01（t80，收口于 2026-12-10；32 复用锚点随来源卡结转，新增 6 条）
- D1 上层成功≠卡侧效果
- D2 回滚与通知偏序
- D3 SetRadioProtocol 失败返回 LOCAL_PTR_NULL
- D4 EXT sendEvent_ 结果忽略
- D5 通知标志双写+INVALID_VALUE
- D6 迟到通知无代次隔离

### P4.5-T01（t70，收口于 2026-12-10）
- DR InsertOpkeyToSimDb 只改不插
- DR 规则 last-match-wins（GetOpKey 无 break）
- DR AND 语义+空字段跳过
- DR SpnRegexMatch "null" 特例
- DR roaming broker 改写时机
- DR CPHS/SPN 与 P2.4-T01 重叠（复用不迁移）
- DR GetSimEons vs ObtainSpnCondition 错误码差异
- DR SimFileManager::Init 默认 USIM
- DR OnInit 装配 weak_ptr 时点 R-05
- DR 保存探测数据后跨 Owner 刷新账户

### P6.6-T01（t96，收口于 2026-12-10）
- 稠密下标越界 vs 稀疏缺项
- 负槽
- INVALID_VALUE 哨兵
- ABI 包含方向
- EXT 覆盖

### P5.4-T02（t81，收口于 2026-12-10；35 锚点随来源卡结转，新增 3 条）
- D7 vSIM 权属与编译门（IsHandleVSim_/IsVSimInDisableProcess_ + VSIM_MODEM_COUNT）
- D8 厂商 Hook sendEvent_ 结果吞与「不吞失败分支」矛盾
- D9 66250/通信共享真实权属与外部回包边界

### P4.5-T02（t71，收口于 2026-12-10；与 P4.5-T01 重叠 3 条已记，新增 5 条）
- DR 探测事实与账户存取边界
- DR 观察带来源/代次缺失
- DR 用户切换与旧观察无隔离
- DR phyCard→label/esim 映射
- DR GetAllSimCardInfo 字段映射

### P7.1（t97，收口于 2026-12-10）
- SIM-062 支持态负责人裁决（sim_cache_sync_manager.cpp 源存在但未列 GN 源表→NOT_BUILT，契约「保留但不激活」）
- 条件源完整性
- 全配置启用证据缺口（BLOCKED，无产品配置输入）
- 逐 WU 双向签定

### P4.6-T01（t72，收口于 2026-12-10；部分与 P4.6-T02 重叠，入账 T01 专项）
- DR RETRY_TIMES=1 名义重试实际一次
- DR 空规则返回 SUCCESS
- DR 规则顺序 first-match-wins
- DR Matche 空包名通配
- DR 默认重载硬编码身份（certHash/packageName）
- DR 空/坏 TLV 语义
- DR 卡态门
- DR 会话通道契约未冻结（依赖 P5.1-T02）

### P2.4-T01 UCS 中文（t98，收口于 2026-12-10）
- DR CHINESE 分支 length==2 时 legacy std::u16string(nullptr,0) 为 UB，Target 安全回退 CPHS（已按 CD-15 逐字节保留可定义行为，UB 处安全化）
- DR UcsConvertToString 的 length-START_POS 在 length<3 时 int 语义为负，Target 用 int 对齐，边界一致需确认
