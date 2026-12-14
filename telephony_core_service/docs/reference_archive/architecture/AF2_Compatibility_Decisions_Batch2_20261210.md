# SIM 迁移兼容裁决·第二批（CD-11 ~ CD-23）

> 依据：46 个任务 T1/T2 取证批量产出的 ~260 条 DECISION_REQUIRED（去重归并后）
> 台账：docs/SIM_Migration_T3_Prerequisite_Checklist.md
> 裁决原则：目标 = 保持 Legacy 对外行为字节级一致；内部实现按 MultiSIM 架构规范；产品侧验证后置 P7。
> 前序裁决 CD-05~10 见 AF2_Compatibility_Decisions_20261208.md

## 跨卡共性裁决

### CD-11 身份下标：稠密 → 稀疏值对象
Legacy 的 `allLocalCacheInfo_[curSimId-1]`、`simId-1` 稠密下标在 target 一律改为稀疏值对象（SimSlotId/SimSubscriptionId + SimSlotCatalog::Find 缺席 nullptr）；越界/负槽/缺席返回哨兵（INVALID_VALUE / nullptr），不继承越界部分效果。对外返回值仍字节级一致（legacy 越界返回什么就返回什么）。

### CD-12 迟到回包：代次/epoch 隔离（在 multisim 目录内闭环）
所有异步 RIL/eSIM/STK 回包必须带代次隔离；旧代次/旧批次迟到回包一律丢弃、不得污染新状态。**实现范围限定 services/multisim/ 目录内**：用 target 已有的 `SimRuntimeEpoch` / `SimResourceBarrier`（fence/generation）机制实现，不改 services/sim、不改 services/tel_ril（先例：device/resource、assignment_service 已用 epoch；satellite_service_interaction 用 serial）。legacy 缺失代次的地方（recvCombineStr_、currentChannelId_、单一 appliedStatus_）必须在 target 补上代次隔离，否则 T3 判为缺陷。

### CD-13 错误码：对外字节级一致，内部统一枚举
对外返回值逐字节保留（legacy 返回 LOCAL_PTR_NULL/TELEPHONY_ERR_FAIL/INVALID_VALUE/SLOTID_INVALID 就照旧返回），不因"不一致"而改动对外契约；内部实现用统一枚举、映射时保持对外值不变。仅当 acceptance 明确要求区分（如 P4.2 空卡 vs 无 Controller）时才对内增加区分、对外保持。

### CD-14 部分效果：单键原子、多 EF 保留部分效果
承接 CD-05：可原子化的单键写沿用原子语义；多 EF/多文件/分片写（电话簿 ANR/IAP、短信、BPP 分片、eSIM 多写、语音邮箱 CFIS/CFF、STK）保持 legacy「已写字段可见、失败不回滚、无补偿」的部分效果语义，逐字节保留，不补造回滚。

### CD-15 返回语义：恒 SUCCESS / 吞错误逐字节保留
Legacy 恒 SUCCESS 或吞掉 RIL/EXT 错误的地方（QueryImsSwitch、eSIM Profile 操作外层、TR/Envelope 结果变量、EXT sendEvent_ 结果忽略、完成事件缺 RadioResponseInfo 视为成功）target 逐字节保留，不"改进"为传播错误。仅在 acceptance 明确要求时（如完成回执≠Profile 可用）才做行为区分。

### CD-16 敏感数据脱敏
PIN/PUK/password/authData/证书哈希/签名/载荷不进日志、不进诊断、不持久化；脱敏边界 = legacy 行为（不进日志）+ 明确禁止持久化认证数据。T3 实现与 T4 审查均按此红线。

### CD-17 并发与锁
Legacy 的 static 全局 mutex 跨槽串行不继承；target 按物理域/FFRT 并发，共享资源（requestMap_/nextSerialId_/通道互斥锁/规则集）用明确锁粒度与代次；并发正确性以 acceptance「邻槽隔离/同域串行」为准，不引入无锁假设。

### CD-18 重试上限
保持 legacy 重试次数与归属逐字节一致（RETRY_TIMES=1、APN 失败延迟 10s×5 + Lifecycle 守卫、IMSI 空结果 hasReloadImsi_ 只重取一次、STK 主动命令 10 次+3000ms、主卡 SetPrimarySlotId 失败 RetrySetPrimarySlotId），不自行增减；重试责任与 legacy 一致。

### CD-19 幂等/首帧/换卡语义
保持 legacy 首帧/重复态 no-op/掉电不发布/ABSENT→PRESENT SendStkIsReady 的换卡语义；SetPrimarySlotIdDone、RESET 双门、重复 Stop 幂等按 legacy 逐字节。

### CD-20 通道契约冻结（P5.1/P4.6）
eSIM 通道（独占/同 AID 复用/关闭/APDU 分片）与 ARA-M 资源键契约现按 T1/T2 取证的行为 Oracle 冻结；后续 T3 按冻结契约实现，不再改动通道互斥锁/复用判据/关闭哨兵。

### CD-23 停排重建（P6.1）
Stop 75s 谓词、排空四分类、Shutdown 顺序、共享宿主资源归属、同进程重建不泄漏旧实例（MigrationP61T02 已钉死）按 legacy 逐字节；额外槽能力裁剪/分布式增容后置产品。

## 产品/负责人裁决（暂缓，不阻塞 T3 组件实现）

### CD-21 SIM-062 未装配源（标注不编译）
sim_cache_sync_manager.cpp（SyncCacheOnUserSwitch）为旧代码里「声明了但从未列 GN、从未编译、无人调用」的孤立死代码（NOT_BUILT）。裁决：**保留源、不激活、不列 GN，并在任务 JSON + 架构文档中标注「不编译」**；待负责人确认后接入或删除（承接 claim_notes）。

### CD-22 产品门禁后置（不阻塞内部业务 T3）
66250 / vSIM / 厂商 Hook / CA 库 / 通信共享 / eUICC-ARA-M 真实外部调用者的**真实权属与真机验证**一律后置 P7 产品阶段；**这不影响内部业务逻辑（EsimFile/EsimManager 开通道/APDU/Profile）的 T3 迁移**——内部逻辑现在照常迁移 + Host 测试，仅「真实外部调用者是谁」留到产品树验证，NOT_RUN 记缺口。
