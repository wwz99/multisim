# MultiSIM 架构裁决收口与 AI 决策权限治理验收报告

结论：治理状态 `MULTISIM_ARCHITECTURE_DECISION_GOVERNANCE_READY`；业务状态 `HUMAN_DECISIONS_PENDING`。裁决登记、AI 权限分级、可信基线检查和 CI 调用接口已经建成，两轮共六次独立审查和全量回归都已通过。LD-01、LD-32、LD-33、LD-34 等事项仍待架构负责人和业务负责人裁决，见第 16 节。远端还没有强制执行，见第 18 节。

本次建设的是裁决登记和权限检查。它不代表任何待裁决事项已经批准，也不代表任何业务任务完成或产品环境已验证。

## 1. 背景和目标

`new_branch_for_task` 上的开发分支自行写出 CD-05～CD-23 共 19 项“兼容裁决”，任务台账据此把 P1.1-T02 的 T3 记为“COMPATIBILITY_DECIDED…CD05”、T4 记为通过。这些文档写着“裁决人：架构/业务负责人”，但没有任何批准记录。当时的 `task_board.py --check` 对这份台账返回通过。

本次要解决三件事：

1. 把已经批准的、等待裁决的、历史提案和已废弃的结论分开登记，一项结论只登记一处。
2. 明确 AI 能自己决定什么、什么必须交给人，并让检查器拒绝自批准、扩大范围和把待裁决分支记为完成。
3. 对 LD-01、卡存在判断、生命周期分层、TLV/UCS 可达性和 CD-05～CD-23 逐项取证，把真正需要人决定的问题集中列出。

## 2. 代码基线

| 项目 | 提交 |
| --- | --- |
| 起始基线（main） | `39c6ce28d82955b57fa38292c470bc3eccf36479` |
| 验收候选 | `48eb02801cfd2465898afaddfdab66d70c934aa5`（审查修正后的最终候选）。全量构建和运行验证在 `619e8c1327cb87dc36c903252fc12b0622202414` 上完成；两者之间只改了台账、视图、治理脚本、自检和指南，没有 C++ 和 Oracle，见第 14 节 |
| 历史分支（只读，未合并） | `3fab214088babb591a1528a6a8b104fdecccb149`（`new_branch_for_task`） |

Legacy（`services/sim/`）和 Target（`services/multisim/` 的生产代码）零改动。本次改动只涉及任务台账、台账与准入脚本、自检、一组 Legacy 刻画用例和文档。

## 3. 基线审计

### 3.1 基线重新验证

上一专项报告中的数字不作为本次证据。在 39c6ce28 的干净克隆上重新运行：

| 项目 | 结果 |
| --- | --- |
| 完整性（integrity） | PASS |
| 技术检查（technical） | PASS |
| Legacy | PASS，197/197 |
| Target | PASS，355/355 |
| 已知缺陷回放（replay） | PASS，8/8 |
| Both | 第一次 FAIL：`LegacyAccountCompatibility.RemovalReplacementAndReload` 在 Legacy 侧以 SIGSEGV 退出；同一提交复跑 PASS，546/546，Legacy、Target、Oracle 均通过 |

Both 的失败不是本次改动引起的，也不是测试工程错误。gdb 堆栈显示崩溃在 Legacy 生产代码 `MultiSimMonitor::ResetSimLoadAccount(slotId=2)`：`SimManager::InitSingleSimObject` 先把监控器赋给 `multiSimMonitor_`，再调用 `Init()` 分配 `isSimAccountLoaded_`。卡槽 2 的拔卡事件若落在两步之间，就会写空数组越界。12 路并行重复 480 次复现 4 次，串行 200 次未复现。按规则不改 Legacy 生产代码，已登记为 LD-31（`TARGET_CONTRACT`，归 P6.1-T01，依据 AGENTS.md“禁止复制 Legacy 未定义行为”）。这个用例在高负载下会偶发失败，后续运行结果如实记录，不放宽断言、不跳过。

### 3.2 当前有效依据

| 类别 | 内容 | 检查器原来是否识别 |
| --- | --- | --- |
| 正式批准 | CD-01～CD-04（`AF2_Compatibility_Decisions_Approved_20261126.md`）、CD-ROLE-01～03（`Default_Role_Compatibility_Decision.md`）、AE-01～AE-05（`MultiSIM_Activation_Evolution_Decisions_20261214.md`，AE-05 是留给产品的事项，不是批准） | 只有 `approved_compatibility_contracts.json` 中的 CD-01～04 被 Both 比较使用；CD-ROLE 和 AE 没有机器可读索引 |
| 登记事项 | `decision_register.items` LD-01～LD-28，`resolution` 全部为空 | `task_board.py` 只检查事实和任务互相引用 |
| 历史提案 | CD-05～CD-23，只在历史分支 | 不识别；台账中出现 CD-05 等字样不会报错 |
| 已废弃 | 历史分支的 TelLifecycle 读租约方案（CD-09）、冻结 Oracle 方案（CD-20） | 不识别 |

正式批准的原文都没有写具名批准人。CD-01～03 写了批准日期和输入基线，CD-04 写“随 Architecture Ready 决策批准”，CD-ROLE 写“决策责任为 MultiSIM 项目架构”。本次在索引中如实记录，`approval.origin` 为 `LEGACY_RECORD`，没有补造批准人。

### 3.3 远端与规则

远端 main 没有分支保护和规则集，可以直接推送。本次的检查都在本地运行，远端强制属于后续专项（见第 16 节）。

## 4. 全仓裁决审计

### 4.1 统计

| 类别 | 数量 |
| --- | --- |
| 正式批准（索引） | 11 |
| 登记事项 | 34：等待裁决 25，保留 Legacy 5，已有契约覆盖 3，取证中 1 |
| 历史提案 | 19（按整体处置）：已有规则或契约覆盖 7，保留 Legacy，证据足够 5，与现行规则冲突 3，需架构裁决 2，由登记事项取代 1，纯工程事项 1。逐个业务子项的分类见第 9 节 |
| 本次新增登记 | LD-29（默认标签由谁计算）、LD-30（有卡判断沿用物理卡状态）、LD-31（启动时拔卡事件早于监控器初始化）、LD-32（号码与激活写入的同类越界）、LD-33（Current 占位行的 simId 未初始化）、LD-34（卡内编码字段的 Legacy 未定义输入） |

正式批准索引：

| 编号 | 内容 | 适用任务 | 原文 | 批准记录说明 |
| --- | --- | --- | --- | --- |
| CD-01 | 未知 ICCID 设置 SIM 标签返回参数错误 | 全部 | `AF2_Compatibility_Decisions_Approved_20261126.md#cd-01` | 原记录写明批准日期和输入基线，未写批准人。迁入本索引时不补写。 |
| CD-02 | 无当前 Binding 时保存与查询 IMS Preference | 全部 | `AF2_Compatibility_Decisions_Approved_20261126.md#cd-02` | 原记录写明批准日期和输入基线，未写批准人。迁入本索引时不补写。 |
| CD-03 | 号码设置与独立回写固定原目标 | 全部 | `AF2_Compatibility_Decisions_Approved_20261126.md#cd-03` | 原记录写明批准日期和输入基线，未写批准人。迁入本索引时不补写。 |
| CD-04 | 稀疏 simId 的账户加载与解析，仅纠正 Historical 丢行 | 全部 | `AF2_Compatibility_Decisions_Approved_20261126.md#cd-04` | 原记录写明“随 Architecture Ready 决策批准”，未写日期、基线和批准人。 |
| CD-ROLE-01 | 合法空槽可设置 Data，保持 Legacy 返回与通知 | P3.5-T01、P3.5-T02 | `Default_Role_Compatibility_Decision.md` | 原记录：项目任务授权是技术裁决依据，决策责任为 MultiSIM 项目架构。 |
| CD-ROLE-02 | 空槽占位行不发送 Data 订阅广播 | P3.5-T01、P3.5-T02 | `Default_Role_Compatibility_Decision.md` | 原记录同上。产品外部影响另由 LD-05 待裁决。 |
| CD-ROLE-03 | Voice 与 SMS 偏好缺省值 | P3.5-T01、P3.5-T02 | `Default_Role_Compatibility_Decision.md` | 原记录同上。 |
| AE-01 | 激活容量由 Device 的计数池表达 | P3.1-T01、P3.1-T02、P3.3-T01、P3.3-T02、P3.5-T01、P3.5-T02、P5.2-T01、P5.2-T02 | `MultiSIM_Activation_Evolution_Decisions_20261214.md#ae-01` | 原记录是阶段架构决策，写明日期和输入基线，未写批准人。 |
| AE-02 | 只读评估与原子准入分开，结算只依据设备证据 | P3.1-T01、P3.1-T02、P3.3-T01、P3.3-T02、P3.5-T01、P3.5-T02、P5.2-T01、P5.2-T02 | `MultiSIM_Activation_Evolution_Decisions_20261214.md#ae-02` | 原记录是阶段架构决策，写明日期和输入基线，未写批准人。 |
| AE-03 | 槽值合法性只看槽目录成员 | 全部 | `MultiSIM_Activation_Evolution_Decisions_20261214.md#ae-03` | 原记录是阶段架构决策，写明日期和输入基线，未写批准人。 |
| AE-04 | 计数和槽号门禁的范围 | 全部 | `MultiSIM_Activation_Evolution_Decisions_20261214.md#ae-04` | 原记录是阶段架构决策，写明日期和输入基线，未写批准人。 |

### 4.2 发现的问题

| 类型 | 发现 | 处理 |
| --- | --- | --- |
| 未批准却被当作依据 | 历史台账 P1.1-T01 的 T3 引用 CD-06～CD-09，P1.1-T02 引用 CD-05，P2.1-T01/T02 的 T4 引用 CD-22，P7.1 引用 CD-21 | 历史分支只读，不修改；新检查器回放时全部报出（G21） |
| 待裁决分支被记为完成 | 历史台账 P1.1-T02（LD-01）、P2.1-T01（LD-03）、P2.1-T02（LD-04）的 T3、T4。main 上 P2.1-T01 的 T3、T4 已记完成，而 LD-03 未裁决 | main 上 P2.1-T01 补写 `decision_exclusions.LD-03`，写明个性化锁 4～11 未实现，交架构负责人评审；任务状态不改 |
| 生产代码先于裁决 | Target 名称写入已经是 LD-01 方案 A（稀疏两视图都在时成功并通知），Target 会话登记对个性化锁 4～11 的原始状态返回空（LD-03） | 不改生产代码。LD-01、LD-03 维持待裁决；裁决结果与现状不同时由对应任务修改 |
| 生产代码偏离保留 Legacy 的行为 | Target `HasManagerSimCard` 和 `CardPresenceCheck` 以“身份已验证”判断有卡，Legacy 以物理卡状态判断 | 登记 LD-30（`PRESERVE_LEGACY`），由 P2.1-T01/T02 修正；Target 尚未接管生产写权 |
| 缺事实来源 | 默认账户标签（PSIM1/PSIM2/ESIM）在 Target 无人计算，eSIM 槽类型在 Target 没有生产事实 | 登记 LD-29；eSIM 类型列为 LD-30 的证据缺口 |
| Legacy 自身缺陷 | 启动时拔卡事件越界写，同时是数据竞争（3.1）；卡在位但身份未读时，Current 占位行的 simId 未初始化，名称、号码和激活写入随后用它写 Provider 和 Historical；四类卡内编码输入没有定义结果（第 8 节） | 登记 LD-31（`TARGET_CONTRACT`）、LD-33、LD-34（`DECISION_REQUIRED`，Target 的确定结果有多种合理选择） |
| 同源问题未登记 | 号码写入（`SetShowNumberToDB`）和三条激活写入路径有与 LD-01 相同的 Historical 越界 | 登记 LD-32 |
| 重复或矛盾 | CD-05 的“失败时回滚 Provider 与 Current”与 Legacy 已观测的部分效果和 CD-04 矛盾；CD-09 与 main 的 SimModule 生命周期契约重复；CD-14、CD-15 的一揽子规则与“默认保留 Legacy、偏离逐项裁决”的规则冲突 | 历史提案处置为 CONFLICTS 或 SUPERSEDED，不导入 |
| 无证据、无测试 | LD-01 的通知次数此前没有 Legacy 观测 | 本次新增两个 Legacy 用例（第 5 节）。起初还写了“卡在位但身份未读”的用例，审查 A 指出它观察的是未初始化的 simId，已删除，问题改登记为 LD-33 |

### 4.3 当前等待裁决的事项

只阻塞所列任务的所列阶段，其他任务和同一任务的其他分支照常开发。

| 编号 | 问题 | 任务 | 阻塞阶段 | 裁决人 |
| --- | --- | --- | --- | --- |
| LD-01 | 写入成功后因 Historical 越界报错 | P1.1-T02 | T3、T4 | 架构负责人与业务负责人 |
| LD-02 | 发现写入的证据互相矛盾 | P1.1-T03 | T3、T4 | 架构负责人 |
| LD-03 | 个性化锁原始值超出日志映射 | P2.1-T01、P2.3-T02 | T3、T4 | 架构负责人与业务负责人 |
| LD-04 | 映射合成缺卡之后旧回包再变就绪 | P2.1-T02 | T3、T4 | 架构负责人与业务负责人 |
| LD-05 | 空槽 Data 不发订阅广播的外部影响（CD-ROLE-02） | P3.5-T02 | PRODUCT | 架构负责人与业务负责人 |
| LD-06 | IsSimActive 对不支持的槽返回真 | P6.3-T02 | T3、T4 | 架构负责人与业务负责人 |
| LD-07 | eSIM Feature 关闭时 IsSupported 返回真 | P5.4-T01、P6.3-T02 | T3、T4 | 架构负责人与业务负责人 |
| LD-08 | 留言计数和呼转标志写卡内容未更新 | P2.6-T03 | T3、T4 | 架构负责人与业务负责人 |
| LD-09 | CPHS 邮箱镜像时名称与号码互换 | P2.6-T03 | T3、T4 | 架构负责人与业务负责人 |
| LD-10 | 海外运营商查询的空指针判断写反 | P4.5-T01 | T3、T4 | 架构负责人与业务负责人 |
| LD-11 | ISIM IMPI 写入错误的成员 | P2.5-T01 | T3、T4 | 架构负责人与业务负责人 |
| LD-12 | STK 重试队列不能再次启动 | P4.3-T02 | T3、T4 | 架构负责人与业务负责人 |
| LD-13 | 卡文件探测后缓存刷新不执行 | P1.2-T01 | T3、T4 | 架构负责人与业务负责人 |
| LD-14 | 公共事件服务移除后不再恢复监听 | P6.4-T02 | T3、T4 | 架构负责人与业务负责人 |
| LD-15 | eSIM 认证固定使用槽 1 的 IMEI | P5.3-T01 | T3、T4 | 架构负责人与业务负责人 |
| LD-17 | GetSimIst 对任意卡文件做类型转换 | P2.5-T01 | T3、T4 | 架构负责人 |
| LD-18 | CA 动态库重复关闭 | P5.4-T01 | T3、T4 | 架构负责人 |
| LD-21 | ADN 写入后电话簿缓存过期 | P4.1-T01、P4.1-T02 | T3、T4 | 架构负责人与业务负责人 |
| LD-23 | 卫星激活越界时进行中标志不清除 | P3.1-T02 | T3、T4 | 架构负责人与业务负责人 |
| LD-27 | P2.1-T01 能否作为已满足的前置 | P2.1-T01 | 不阻塞阶段 | 架构负责人 |
| LD-28 | Legacy 用例文件是否统一放开给业务任务 | 无 | 不阻塞阶段 | 架构负责人 |
| LD-29 | 发现账户时的默认标签由谁计算 | P1.1-T01 | T3、T4 | 架构负责人 |
| LD-32 | 号码与激活写入同样因 Historical 越界报错 | P1.1-T02、P3.1-T01、P3.1-T02 | T3、T4 | 架构负责人与业务负责人 |
| LD-33 | Current 占位行的 simId 未初始化 | P1.1-T01、P1.1-T02、P3.1-T01、P3.1-T02 | T3、T4 | 架构负责人与业务负责人 |
| LD-34 | 卡内编码字段的 Legacy 未定义输入 | P2.4-T01、P2.6-T04 | T3、T4 | 架构负责人 |

## 5. LD-01：名称写入的部分成功

### 5.1 两种情况必须分开

| 情况 | 含义 | Legacy 实测（Host，真实对象图） | Target 现状 |
| --- | --- | --- | --- |
| A1：两视图都有，simId 不大于 Historical 行数 | 连续或稀疏但仍落在 Legacy 数组内 | 返回成功，三处都是新值，通知 1 次；重复写同名同样通知 1 次；Provider 拒绝时返回 write-failed，视图不变，通知 0 次 | 相同，两端无差异 |
| A2：两视图都有，simId 大于 Legacy Historical 行数 | Legacy `SortAllCache` 按行数开数组、按 `simId - 1` 放置，这些行丢失（CD-04 纠正的就是这一点），所以 Legacy 表现为越界 | simId 101、102：返回越界错误；Provider、Current 为新值；Historical 不可见；通知 0 次；邻槽不变 | Target 的 Historical 保留该账户，返回成功并通知（方案 A） |
| B：Historical 真缺失 | 身份不在 Historical | 与 A2 相同（Legacy 无法区分 A2 与 B） | Current 接纳，返回同一越界错误码，不通知 |
| 卡在位但身份未读 | Current 只有占位行 | 占位行 simId 未初始化，结果没有定义，不作为证据 | 返回无卡；归 LD-33 |

用例：`LegacyAccountCompatibility.NameWriteNotifiesOnlyWholeSuccess`（A1）、`NameWriteBeyondHistoricalRowsDoesNotNotify`（A2），以及原有的 `ConfirmedNameWriteReachesEveryView`、`ConfirmedNameWriteWithoutHistoricalEntry`（B）。期望值都取自 Legacy 实际输出。运行：`python3 -B services/multisim/test/scripts/test.py run --backend legacy --target sim_primary_slot_real_test --filter "LegacyAccountCompatibility.*"`，在候选工作区 7/7 通过。还可以补一个 Legacy simId 为 {1,3,4} 的用例，验证“稀疏但仍在数组内”的分界，本次没有做。

未实测：Historical 缓存过期且 simId 不大于行数（源码推导为写入空占位行并返回成功）；写入期间换卡；Provider 结果未知（Legacy 是同步调用，没有这个分支）。

### 5.2 Target 现状

`SimTopologyService::UpdateMetadata` / `SettleMetadataWrite` / `AcceptMetadata`（`account/topology_metadata.cpp`）：Historical 有该身份时返回成功；缺失时 Current 接纳、返回 HistoricalMissing（入口映射为错误，不通知）；身份版本、ICCID 或 Binding 变化时返回 Conflict；结果未知时记为待对账。`SimLegacyFacade::SetShowName` 只在整体成功时通知。也就是说 Target 已经按推荐方案 A 实现，先于裁决存在。

Target 侧已有用例：写入期间字段和行隔离（`AF2AccountMetadata.FieldAndRowIsolationWhileOriginalWriteIsInFlight`）、换卡后不接收原槽写入（`ReplacementDoesNotReceiveTheOriginalSlotWrite`）、Stop 后结果未知须原证据对账（`UnknownRequiresExactOriginalEvidenceAfterStop`）、过期重载不覆盖已接纳的字段（`AF2Reload.LiveAccountsAndRolesSurviveStaleReload`）。

### 5.3 推荐方向与既有规则的对照

| 推荐方向 | 与既有规则的关系 |
| --- | --- |
| 不以 `simId - 1` 作为 Historical 下标 | CD-04 已批准纠正 Historical 丢行，一致 |
| 两视图都有时按身份更新 | 一致，Target 已实现 |
| 稀疏且两视图都有时返回成功并通知 | **超出 CD-04**。CD-04 原文“仅授权纠正 Historical 丢行”，没有授权改变返回值和通知。需要新裁决 |
| Historical 真缺失时保留 Legacy 的部分成功 | 与 Legacy 实测一致；Target 已返回错误且不通知，Provider 与 Current 保留新值 |
| 不创建 Historical 记录 | 一致 |
| 不采用 CD-05 的原子回滚 | 与 Legacy 实测的部分效果一致；CD-05 从未批准 |
| 结果未知复用待对账 | 与 Target 现有机制一致 |
| 版本冲突要有收敛 | Target 返回 Conflict；入口层对 Conflict 的对外错误码没有专门的双端用例，是缺口 |
| 不允许无记录、无收敛的状态 | 与 Target 现有机制一致 |

推荐方案与已批准规则没有冲突，但第三项超出现有批准范围，所以 LD-01 保持 `DECISION_REQUIRED`。反过来，方案 B（A2 也复刻越界错误）要求 Target 按 Legacy 的稠密行数判断成败，与 AGENTS.md 5.1（禁止按稠密数组推导身份）和 CD-04 冲突，也与 AE-04 门禁禁止的稠密身份运算相抵；选 B 须作为对 AGENTS.md 5.1 和 CD-04 的兼容例外明确批准。号码写入和激活写入有同样的越界，另登记为 LD-32。双端证据行 `SIM-023.NAME-WRITE-HISTORICAL-MISSING` 保持 `DECISION_OPEN`，Oracle 没有修改。

## 6. 卡存在判断

### 6.1 四类事实

| 事实 | Legacy 来源 | Target 来源 |
| --- | --- | --- |
| 卡在位 | `SimStateHandle::HasSimCard`：`ICC_CARD_ABSENT`，或 eSIM 槽的 `ICC_CONTENT_UNKNOWN`，判为无卡；初值为 `ICC_CARD_ABSENT` | `SimPhysicalCardStatus::Present()`（原始状态不为 Absent）；缺 eSIM 槽类型事实 |
| 身份已验证 | ICCID 读取完成 | `SimCardObservationRuntime::HasVerifiedCard`（会话已验证） |
| 账户已绑定 | `localCacheInfo_` 中有该槽账户 | Binding 与 Current 视图 |
| 软件已装配 | `simStateManager_[slot]` 非空 | 槽目录成员 |

### 6.2 接口矩阵

| 接口 | Legacy 前置与结果 | Target 现状 |
| --- | --- | --- |
| `HasSimCard` | 只看卡在位。卡在位但身份未读返回有卡（Host 实测 `PresenceFollowsThePhysicalCard`） | `HasManagerSimCard` 只在身份已验证时返回有卡，偏离 Legacy，登记 LD-30 |
| `SetShowName`、`GetShowName` | `IsValidData` = 装配 + 卡在位；之后按 Current 缓存找账户。卡在位但身份未读时，`SetShowName` 使用未初始化的 simId（LD-33）；`GetShowName` 只读占位行的名称，不用 simId | `CardPresenceCheck` = 身份已验证，偏离同上 |
| `SetShowNumber`、`GetShowNumber` | 同上；`SetShowNumber` 先写卡 MSISDN，身份未读时写库用未初始化的 simId（LD-33）；`GetShowNumber` 读到 simId 后丢弃 | `SimTopologyService::ReadNumberSession` 读会话，身份未验证时没有会话 |
| `GetSimTelephoneNumber`、`GetSimAccountInfo` | 同上 | 未迁移，Target 拒绝 |
| `SetActiveSim` | 卡在位，或该槽是 eSIM | 未接管 |
| `SetPrimarySlotId`、`GetTargetDefaultSimId` | 卡在位且账户激活（`IsSimActive`） | `RunPrimarySlotSwitch` 用身份已验证 |
| `IsSimActive` | 卡在位且 Current 缓存中该槽 `isActive` | `IsManagerSimActive` 读 Account 的激活投影 `simActiveProjection_` |
| 默认角色设置与查询 | 按 CD-ROLE-01～03；有卡判断同 `IsValidData` | 按 CD-ROLE-01～03；有卡判断同样用 `CardPresenceCheck` |

以下情况没有生产事实来源或没有用例，作为缺口列出，不在测试层伪造：

- eSIM 槽类型（Legacy `IsEsim`）：`SimEndpointKind::EuiccCapable` 已定义，但生产中没有来源填写它。
- 个性化锁和其他未建模原始值下的有卡判断：`ObservePhysicalCard` 把 PIN、PUK 映射为 Locked 并记录物理卡事实，其他原始值返回空（`card/state/session_registry.cpp:143`），这些状态下 `Present()` 没有来源；个性化锁的映射依赖 LD-03。
- 多端口 eSIM、四卡与扩展槽、迟到的卡状态回包。四卡和 eSIM MEP 只有 AE 系列的架构契约，业务没有实现。

LD-30 涉及的入口分属多个任务：P2.1-T01、P2.1-T02（`HasSimCard`）、P1.1-T02（名称、号码）、P3.5-T01、P3.5-T02（默认角色）、P3.3-T01（主卡）。`CardPresenceCheck` 在装配文件 `sim_module_factory.cpp` 中。按 `shared_file_ownership`，该文件由装配与 SO 接口维护人维护、架构负责人评审，可修改的任务是 P6.1-T01、P6.1-T02、P6.2-T01，其他任务只追加一处接线。有卡判断应由 Card 提供窄接口，Assembly 只转发（AGENTS.md 第 3 节）。

## 7. Stop、只读查询与生命周期分层

main 的 `sim_module.h` 已经规定了分层：公开方法先准入再委托；`const` 内部快照不取租约，由调用方持有模块强句柄；完成回执用 `EXISTING_OPERATION_COMPLETION` 准入；关闭分为 Stop、Drain 和最后句柄释放三步。`AdmitModuleCall` 和 `AdmitLegacyEntry`（`NEW_REQUEST`）实现这两类准入。推荐的分层已被现有契约满足，不需要改变已批准契约。

历史提案 CD-09 要在 Target 引入 Legacy 的 `TelLifecycle::Lease(Read)` 和 `SealDiscovery`，等于第二套生命周期机制，处置为 CONFLICTS，不采用。

验证情况：`grep -rhoE "TEST(_F|_P)?\(\w+, *\w*(Stop|Drain|Rebuild|Late|Completion)\w*\)" services/multisim/test/cases/target | wc -l` 得到 71 个用例，例如 `AF2Module.ConcurrentStopDuringCompletionSealsOldEntryAndKeepsOriginalFrame`、`AF2Discovery.StopBeforeSendGrantSealsNewWork`、`ImsReplacement.UnifiedHostLifecycleRebuild`、`TargetPrimary.C0OperationAdmissionRejectsOldEpochStepAndDuplicateCompletion`，都用受控同步点，cases/target 中没有 `sleep_for` 或 `usleep`。本次没有新增生命周期用例。“只读查询不产生写入通知”没有专门用例，归 P6.1-T02。

## 8. TLV 与 UCS 解码的可达性

| 分类 | 内容 | 证据 |
| --- | --- | --- |
| A：Legacy 有定义的行为，Target 照做 | FF 填充截断；UCS 内嵌 U+0000 | Legacy 用例 `LegacyCodecCompatibility.*` 固定 |
| B：本部件内不可达 | `DiallingNumberStringFieldConvertToString` 非零 offset。生产调用方只有 `SimFileParse::ParseSpn`（`sim_file_parse.cpp:47`）和 `IccDiallingNumbersHandler::FetchDiallingNumberContent`（`icc_dialling_numbers_handler.cpp:527`），都传 0。0x80 分支用 `data + 1` 忽略 offset 的缺陷只在 offset 非 0 时出现 | 只在本部件内证明；外部仓库没有核查，所以不是“已证明不可达” |
| C：可达性取决于外部 | `TagService(const std::string&)` 对非法十六进制字符得 0 或部分值（`std::from_chars`，是定义行为，不是 UB）。数据来自 `tel_ril_sim.cpp:505` 原样复制的 HDI 响应，没有校验，取决于厂商 HDI | 需要产品侧证据 |
| D：需要裁决 | E 类输入在 Target 中返回什么：名称空串、解码合法前缀，还是按读取失败沿用旧值。Legacy 没有定义结果，多种确定结果都说得通 | 登记 LD-34（`DECISION_REQUIRED`，阻塞 P2.4-T01、P2.6-T04 中这些输入的分支） |
| E：Legacy 未定义行为 | 共享场景头文件 `codec_compatibility_scenario.h:21-26` 已列出并从双端场景中排除四类输入：名称 0x80 且负载少于 2 字节时从空指针构造字符串（`sim_utils.cpp:281-286`）；名称 0x80 或 0x82 解出 UTF-16 代理项时 `Str16ToStr8` 抛异常，`-fno-exceptions` 下进程终止（`sim_utils.cpp:300`）；名称 0x82 在非零偏移且剩余不足 4 字节时读越界；号码 0x91 后只有一个 `*` 或 `#` 时解引用 end 迭代器（`sim_number_decode.cpp:226-228`）。第一、二类和号码类在偏移 0 即可由卡数据触发；第三类需要非零偏移，B 行显示本部件的生产调用方都传 0 | Target 尚无编解码实现（`card/records/codec/` 不存在）。不复刻越界和 UB，也不在测试中重现它们 |

初稿把 D、E 都写成“无”，审查 A 指出了上述已登记在场景头文件中的输入，已改正。

## 9. CD-05～CD-23 逐条处理

这些提案只登记在 `decision_register.historical_proposals`，`approval` 全部为 `NOT_APPROVED`，不能作为依据。

| 编号 | 提案 | 处置 | 业务子项（分类 → 对应事项；阻塞） | 建议 |
| --- | --- | --- | --- | --- |
| CD-05 | 名称写入写后错误原子化 | 由登记事项取代 | 稀疏且两视图都有时的返回与通知（架构与业务共同裁决 → LD-01；P1.1-T02；P1.1-T02 的该分支）<br>Historical 真缺失时的部分成功（架构与业务共同裁决 → LD-01；P1.1-T02；P1.1-T02 的该分支）<br>失败时回滚 Provider 与 Current（架构与业务共同裁决 → LD-01；P1.1-T02；由 LD-01 决定（对应方案 C）） | 废弃。由 LD-01 统一裁决，推荐方案见 LD-01。 |
| CD-06 | 有卡以物理卡状态为准 | 保留 Legacy，证据足够 | HasSimCard 以物理卡状态判断（保留 Legacy，证据足够 → LD-30；P2.1-T01、P2.1-T02；不阻塞；依据：LD-30（PRESERVE_LEGACY））<br>Target 改用物理卡事实，不用 Binding 或 HasVerifiedCard（纯工程事项 → LD-30；P2.1-T01、P2.1-T02；不阻塞）<br>eSIM 槽 ICC_CONTENT_UNKNOWN 判无卡所需的槽类型事实（先补证据 → LD-30；P2.1-T02；该 eSIM 分支） | 方向认可，按 Legacy 实现即可，不需要新裁决；否决用软件装配状态代替有卡。 |
| CD-07 | GetTargetSimId 的范围边界 | 保留 Legacy，证据足够 | 边界是已加载 Current 缓存的长度：缓存为空时一律参数错误，加载后为 maxCount_（保留 Legacy，证据足够；P1.1-T01；不阻塞；依据：AGENTS.md 默认保留 Legacy 已定义行为；multi_sim_controller.cpp:1270-1279、:795-823）<br>空缓存下各入口的实测返回（先补证据；P1.1-T01；P1.1-T01 的空缓存分支）<br>范围内占位行的 simId 未初始化（架构与业务共同裁决 → LD-33；P1.1-T01；由 LD-33 决定） | 否决“等同槽位目录 maxCount”的说法：SortCache 在空表时不补齐，两者不等价。按 Legacy 实现并补空缓存用例。 |
| CD-08 | 稀疏账户列表排序 | 已有批准规则覆盖 | 禁止用 simId 或 simId-1 作稠密下标，保留稀疏账户（已有批准规则覆盖 → CD-04；P1.1-T01；不阻塞；依据：CD-04；AGENTS.md 5.1）<br>全部账户列表的顺序及 Legacy 空占位行是否对外可见（先补证据；P1.1-T01；列表顺序分支） | 身份部分已由 CD-04 覆盖。列表顺序先取证，证明对外可见后再登记裁决。 |
| CD-09 | facade 读取使用 TelLifecycle 租约 | 与现行规则冲突，建议废弃 | 公开入口准入、内部快照读取持有模块句柄、完成回执用 EXISTING_OPERATION_COMPLETION（已有批准规则覆盖；P1.1-T01、P6.1-T01；不阻塞；依据：docs/SIM_Development_Guide.md 的 SimModule 生命周期契约）<br>在 Target 引入 Legacy 的 TelLifecycle 读租约（与现行规则冲突，建议废弃；P1.1-T01；无，建议废弃） | 废弃。main 的 SimModule 契约已分层，不引入第二套生命周期机制。 |
| CD-10 | emplace 分配异常的理论租约泄漏 | 纯工程事项 | -fno-exceptions 下分配失败即终止；用 RAII 保证正常失败出口释放（纯工程事项；P2.2-T02；不阻塞） | 转为工程风险说明，不需要裁决。 |
| CD-11 | 稠密下标改稀疏值对象 | 已有批准规则覆盖 | 禁止稠密身份下标（已有批准规则覆盖 → CD-04；ALL；不阻塞；依据：CD-04；AGENTS.md 5.1）<br>对外返回值保持 Legacy（架构与业务共同裁决 → LD-01、LD-32；ALL；稀疏账户的返回值由 LD-01、LD-32 决定（A2 选方案 A 还是 B））<br>越界时不继承部分效果（架构与业务共同裁决 → LD-01；P1.1-T02；由 LD-01 决定（对应方案 C）） | 第一项已由 CD-04 和 AGENTS.md 5.1 覆盖；稀疏账户的返回值和部分效果由 LD-01、LD-32 裁决，不作一揽子规定。 |
| CD-12 | 迟到回包按代次隔离 | 已有批准规则覆盖 | 异步回执关联原请求并核验会话代次（已有批准规则覆盖；ALL；不阻塞；依据：AGENTS.md 5.1）<br>隔离导致对外通知次数变化的情形（架构与业务共同裁决 → LD-04；P2.1-T02；由 LD-04 等单项决定） | AGENTS.md 5.1 已规定。改变对外可见结果的情形逐项登记。 |
| CD-13 | 错误码对外保持一致 | 保留 Legacy，证据足够 | 对外错误码保持 Legacy，内部可用统一枚举（保留 Legacy，证据足够；ALL；不阻塞；依据：AGENTS.md 默认保留 Legacy 已定义行为；CD-01、CD-02 为已批准例外；LD-01、LD-32 的 A2 若按方案 A 批准，也将成为例外） | 即默认的保留 Legacy 规则，不需要裁决。例外：CD-01、CD-02 已批准改变个别入口的结果。 |
| CD-14 | 单键原子、多文件保留部分效果 | 与现行规则冲突，建议废弃 | 单键写一律原子化（架构与业务共同裁决 → LD-01；P1.1-T02；由 LD-01 决定（对应方案 C））<br>多 EF 写保留 Legacy 已定义的部分效果（保留 Legacy，证据足够 → LD-08、LD-09、LD-21；P2.6-T03、P4.1-T01、P4.1-T02；不阻塞；已登记的部分效果缺陷由 LD-08、LD-09、LD-21 裁决；依据：AGENTS.md 默认保留 Legacy 已定义行为） | 否决一揽子规则；保留 Legacy 为默认，偏离逐项裁决。 |
| CD-15 | 恒成功或吞错误逐字节保留 | 与现行规则冲突，建议废弃 | 已定义的返回值保持 Legacy（保留 Legacy，证据足够；ALL；不阻塞；依据：AGENTS.md 默认保留 Legacy 已定义行为；CD-02 为已批准例外；LD-01、LD-32 的 A2 若按方案 A 批准，也将成为例外）<br>bool 返回错误码等 Legacy 缺陷（架构与业务共同裁决 → LD-06、LD-07；P6.3-T02、P5.4-T01；由各 LD 决定） | 否决一揽子规则；已登记的缺陷按各自 LD 裁决。“已定义的返回值一律保持 Legacy”与已批准的 CD-02（无 Binding 时 IMS 偏好的结果）冲突，不能作为一揽子规则。 |
| CD-16 | 敏感数据脱敏 | 已有批准规则覆盖 | PIN、PUK 等不进日志、不持久化（已有批准规则覆盖；ALL；不阻塞；依据：docs/MultiSIM_CPP_Coding_Standard.md 运行时安全） | 编码规范的运行时安全一节已规定。 |
| CD-17 | 不继承跨槽全局锁 | 已有批准规则覆盖 | 禁止无资源冲突依据的全局串行化（已有批准规则覆盖；ALL；不阻塞；依据：AGENTS.md 第 3 节）<br>并发顺序变化导致的对外结果差异（先补证据；ALL；逐任务取证） | AGENTS.md 第 3 节已规定。 |
| CD-18 | 重试次数保持 Legacy | 保留 Legacy，证据足够 | 重试次数与责任保持 Legacy（保留 Legacy，证据足够；ALL；不阻塞；依据：AGENTS.md 默认保留 Legacy 已定义行为） | 即默认规则。 |
| CD-19 | 幂等、首帧与换卡语义保持 Legacy | 保留 Legacy，证据足够 | 首帧、重复状态和换卡语义保持 Legacy（保留 Legacy，证据足够；ALL；不阻塞；依据：AGENTS.md 默认保留 Legacy 已定义行为）<br>缺卡后旧回包再变就绪（架构与业务共同裁决 → LD-04；P2.1-T02；由 LD-04 决定） | 即默认规则，已登记的例外按各自 LD。 |
| CD-20 | eSIM 通道与 ARA-M 契约按 T1/T2 结果冻结 | 架构负责人裁决 | 把 T1/T2 观察直接冻结为 Oracle（架构负责人裁决；P5.1-T01、P4.6-T01；不阻塞取证） | 不采用。T1/T2 结果作为 Legacy 证据，Oracle 改动仍走架构评审。 |
| CD-21 | 未编译的 sim_cache_sync_manager.cpp | 架构负责人裁决 | 接入还是删除这份不在 GN、无调用方的源码（架构负责人裁决；P6.6-T01；不阻塞其他任务） | 现状属实（main 上不在任何 GN、无调用方）。保持不编译，接入或删除由架构负责人决定。 |
| CD-22 | 产品门禁后置到 P7 | 已有批准规则覆盖 | 真实外部调用者与真机验证按 product_gate 独立验收（已有批准规则覆盖；ALL；不阻塞；依据：SIM_Migration_Tasks.json 各任务的 product_gate） | 任务 JSON 的 product_gate 已规定。 |
| CD-23 | Stop、排空与重建按 Legacy 逐字节 | 已有批准规则覆盖 | Stop 拒绝新请求、Drain 等已接纳工作、最后一个句柄释放（已有批准规则覆盖；P6.1-T01、P6.1-T02；不阻塞；依据：docs/SIM_Development_Guide.md 的 SimModule 生命周期契约）<br>Legacy 75 秒等待等时序在 Host 宿主中的保留（先补证据；P6.1-T02；P6.1-T02 的时序分支） | main 的 SimModule 契约已覆盖；历史分支的 MigrationP61T02 用例不在 main。 |

## 10. AI 决策权限

分级、禁止事项、状态与批准规则见[裁决与 AI 决策权限指南](../../SIM_Architecture_Decision_and_AI_Authority_Guide.md#authority)，数据在 `decision_register.governance`。四级为：AI 自主、按任务约束自主、维护人确认、人工裁决。它们只描述谁能拍板，与测试等级和 T1～T4 无关。

机器能判断的：编号是否存在、状态是否矛盾、批准是否来自可信基线、授权字段和受保护文件是否被改。机器不能判断的：提案在业务上是否正确、行为是否列全、断言是否充分。后者由 `--check-changes` 以退出码 2 交给具名评审人，不显示为通过。

## 11. 建设内容

| 内容 | 位置 |
| --- | --- |
| 裁决登记：正式批准索引、历史提案、治理规则、阻塞阶段、LD-29～LD-34 | `docs/SIM_Migration_Tasks.json` 的 `decision_register` |
| 检查器（19 条规则 GOV-01～12、AUTH-01～07，中文诊断和 JSON）；`check-changes` 运行可信基线中的检查器，也可由 CI 直接调用 | `services/multisim/test/scripts/decision_governance.py` |
| 命令：`--decision`、`--check-decisions [--replay]`、`--check-changes [--base]`、`--json`；`--check` 包含裁决一致性；任务卡新增“裁决与权限” | `task_board.py` |
| 准入：待裁决事项和未生效的批准进入 `admit`，`waiting_for` 标明由谁处理 | `behavior_evidence.py` |
| 自检 45 项（G01～G24 及审查发现的绕过），其中 7 项在临时 git 仓库中验证可信基线 | `cases/internal/infrastructure/test_decision_governance.py`；`target_trigger` 绕过在 `test_behavior_guardrail.py` 新增 1 项、加强 1 项 |
| LD-01 Legacy 刻画用例 2 个 | `cases/internal/account_compatibility_test.cpp` |
| 指南、统一提示词、开发人员指导、测试工程指导、索引、部件规则 | 见第 17 节 |

没有新建平行的裁决系统或测试体系：裁决数据仍在原有的 `decision_register`，命令挂在原有的 `task_board.py` 和 `behavior_evidence.py` 上，自检和原有自检一起由 `test.py technical`（`scripts/technical.py` 的 unittest discover）运行。

## 12. 反例验收 G01～G24

每项在内存中的台账副本或临时 git 仓库上修改，不写真实文件。每项检查规则编号、退出码或严重级别和诊断字段；45 项中 21 项在撤销修改后再调用 `assertRecovers`，确认台账恢复干净且没有授权变化，其余项在同一用例内撤销并断言发现消失，或只检查拒绝。脚本崩溃不算检出：格式错误的条目由 GOV-11、GOV-09 报出，有专门用例。用例都在 `test_decision_governance.py`，除非另行注明。

| 编号 | 反例 | 结果 | 用例 |
| --- | --- | --- | --- |
| G01 | 现有正式批准通过，CD-01～04、CD-ROLE、AE 生效 | 一致性 0 条，`check-changes` 0 | `test_g01_…` |
| G02 | 新增合法待裁决事项 | 一致性通过，不需要批准；改成 `TARGET_CONTRACT` 则报 AUTH-03 | `test_g02_…` |
| G03 | 用未批准的 CD-05 支撑 P1.1-T02 实现；CD-05 的各种写法 | GOV-02，退出码 1，期望值为“删除引用，或改引对应的 LD 事项”；`cd-05`、`CD 05`、`CD_05`、全角、U+2011/U+2013、`CD-5`、`CD-005` 都识别，`AE-1080p` 等不误报；任务的任何字段都扫描 | `test_g03_…`（2 项） |
| G04 | LD-01 未裁决时声明 T4 完成；未完成前缀伪装完成 | GOV-04 列出 LD-01、LD-32、LD-33；`READY_FOR_T4_DONE` 和“AWAIT_MERGE：…已实现，…全部通过”按已完成处理 | `test_g04_…`（2 项）、`test_g05_claims_on_a_waiting_task_go_to_a_person` |
| G05 | 待裁决事项不阻塞无关任务；任何位置声明“已裁决”；文字规则识别不了的说法 | P2.4-T02 不受影响；`claim_notes`、`admission`、小写英文、“裁决通过”“口头同意”“已获批”“评审确认”、建议文字中的“已批准”都报 GOV-05；“未批准”“NOT_APPROVED”“UNDECIDED”“征求同意”不误报。文字规则必然有漏网的说法，所以任务有阻塞 T3、T4 的待裁决事项时，其 T3、T4、`claim_notes`、`admission` 的任何修改都报 AUTH-04，交裁决人阅读 | `test_g05_…`（3 项） |
| G06 | 提交中自写 APPROVED；写 WITHDRAWN、REJECTED、SUPERSEDED 关闭待裁决事项 | 批准不生效，`check-changes` 报 AUTH-01，退出码 2；`admit` 仍按待裁决处理；`--decision` 显示“生效：否” | `test_g06_…`（2 项） |
| G07 | 虚构批准人、不存在或不写该编号的批准文件、非法基线 | GOV-06；AI、Claude、GPT、auto、机器人、助手、Agent 等都被拒绝；人名合法时仍因不在可信基线而不生效 | `test_g07_…` |
| G08 | 引用不存在的裁决 | GOV-01，AI 可修正 | `test_g08_…` |
| G09 | 引用已否决或废弃的裁决 | GOV-03、GOV-02 | `test_g09_…` |
| G10 | 扩大正式批准的任务范围；给已批准事项加任务；把批准用于范围外任务 | AUTH-01（正式批准被修改：scope_tasks），批准失效；AUTH-03（tasks）；GOV-10 | `test_g10_…`（2 项） |
| G11 | 保留编号、改写批准内容；删除 status；条目格式错误 | AUTH-01，退出码 2；缺 status 不算批准（GOV-11，批准差异清单同时报 GOV-09）；非对象 resolution、非列表 blocked_stages 报 GOV-11；批准差异清单缺失报 GOV-09；缺 blocks 或 decider_role、tasks 为 null、admission 或 stage_status 类型错误、正式或历史条目不是对象、证据行缺 task_id，都报 GOV-11、退出码 1，一致性、准入和变化检查都不崩溃 | `test_g11_…`（4 项） |
| G12 | 两项有效裁决覆盖同一行为 | GOV-07；写明 `supersedes` 后通过 | `test_g12_…` |
| G13 | 扩大 `permitted_scope`；删减开放缺口、待补证据、依赖；改 `trigger_changes`；新增任务；改 `shared_file_ownership` | AUTH-04，退出码 2 | `test_g13_…`（3 项） |
| G14 | 改规则文件、批准清单、检查器、门禁自测或治理规则让自己通过 | 受保护路径取自可信基线，候选中清空无效；AUTH-05、AUTH-06；`approval_rule`、`ai_may_not`、`ledger_fields` 被改报 AUTH-06；`handling_definitions` 被改报 AUTH-03；批准清单多出 CD-11 报 GOV-08。在临时仓库中，候选把自己检查器的规则改成空操作并自写批准：用候选规则不报 AUTH-01，实际命令运行基线检查器，报 AUTH-01 和 AUTH-06，退出码 2 | `test_g14_…`（2 项）、`TrustedBaseRepositoryTest.test_a_checker_edited_by_the_candidate_cannot_exempt_its_change` |
| G15 | 只有 Target 结果就宣称兼容 | 拒绝 | `test_behavior_guardrail.py` 的 `test_claim_without_legacy_execution_is_rejected` |
| G16 | Target 未实现却声明兼容；删除能匹配新文件的触发模式 | 拒绝；空白理由无效；被删除的模式仍匹配 Target 源码时任何理由都不能放行 | 同上文件 `test_missing_target_cannot_be_registered_as_pass`、`test_delivered_claim_cannot_become_weaker`、`test_an_explanation_cannot_remove_a_trigger_that_finds_a_source` |
| G17 | 证据提交与当前代码不符 | 拒绝 | 同上文件 `test_failed_execution_and_unrelated_commit_are_rejected`、`test_admission_needs_every_kind_of_evidence_for_the_current_source` |
| G18 | 批准已在可信基线中 | 生效，`check-changes` 0，admit 不再列出 LD-01；同任务的 LD-32、LD-33 仍挡住 T3 | `test_g18_…` |
| G19 | 保留已有正式裁决；改写可信基线中批准所依据的原文 | 11 项全部保留；删除 CD-04 报 AUTH-01 和 GOV-09；临时仓库中改写已生效批准的记录文件报 AUTH-01，退出码 2 | `test_g19_…`、`TrustedBaseRepositoryTest.test_rewriting_the_record_of_a_trusted_approval_needs_review` |
| G20 | 诊断准确 | 每条发现 15 个字段齐全；中文输出含任务、裁决、字段、人工角色、工作目录和复跑命令；JSON 为 `decision_governance/1` | `test_g20_…` |
| G21 | 回放历史分支真实台账 | 历史提交自带的 `task_board.py --check` 对该台账返回 0（2026-12-17 在该提交的临时 worktree 中手工运行，不在自测中）；通过命令行 `--check-decisions --replay` 运行，退出码 1，恰好 10 条 GOV-02、6 条 GOV-04，诊断指向回放文件 | `test_g21_…`；提交不在克隆中时明确跳过并说明 |
| G22 | 合法取证、补用例、补提案不误判 | 通过 | `test_g22_…` |
| G23 | 历史提案批量导入批准；先删提案再登记为正式批准 | GOV-08、AUTH-02（违规）；删后登记报 AUTH-01、AUTH-02，一致性报 GOV-07、GOV-09 | `test_g23_…` |
| G24 | 没有可信基线；`--base` 指向候选自身、更旧的提交或不存在；没有 `origin/main` | AUTH-07，退出码 2；`--base` 只能重复合并基点或 CI 用 `SIM_GOVERNANCE_TRUSTED_BASE` 指定的提交；没有 `origin/main` 且没有该变量时 `--base HEAD` 也被拒绝；`admit --base` 无效时为 BLOCKED，`waiting_for` 为 MAINTAINER_REVIEW | `test_g24_…`、`TrustedBaseRepositoryTest.test_the_candidate_cannot_name_itself_as_trusted` |

另有：排除说明必须对应真实的待裁决事项且须评审；生产代码（含 `.cc`、`.hpp`）引用未批准裁决由 GOV-12 拒绝；`waiting_for` 各类别的归属；命令行退出码（0、1、2，参数组合错误为 2，未知任务和编号为 1）；临时仓库中的干净候选返回 0、导入历史提案返回 1、改名和非 ASCII 文件名两端都被识别、`task_board.py --check-changes` 输出基线及来源。

### 12.1 本地检查与远端边界

| 层次 | 状态 |
| --- | --- |
| 本地检查 | 已实现，上述命令 |
| 本地反例 | 已实现，随 `test.py technical` 运行 |
| 远端强制 | 未实现。main 没有分支保护和必需检查，跳过本地检查直接推送无法阻止 |
| CI 接口 | 已提供并有用例：`BASE=$(git merge-base HEAD origin/<目标分支>)`，`git show $BASE:…/decision_governance.py > /tmp/gov.py`，`SIM_GOVERNANCE_REPO=<检出目录> SIM_GOVERNANCE_TRUSTED_BASE=$BASE python3 -I /tmp/gov.py check-changes --json`；退出码 1 映射为失败，2 映射为需要具名评审。本地 `task_board.py --check-changes` 也运行基线检查器，但候选可以改写本地脚本本身，所以只有 CI 运行基线检查器时，这一保证才成立 |

## 13. 其他审查项

### 13.1 业务行为审查清单

14 类清单见[指南第 9 节](../../SIM_Architecture_Decision_and_AI_Authority_Guide.md#review-checklist)，由独立审查人逐项确认，不适用的写理由。

### 13.2 Target 实现识别

`target_trigger` 按文件名和函数名识别，命名差得太远会漏掉。本次没有改识别算法：改成语义识别需要解析 C++ 调用图，超出本专项。审查 B 发现删除模式可以绕过识别（空白理由也算说明，删掉恰好能匹配新文件的模式后写一句理由即可），已修正：理由去空白后才算，被删除的模式若仍匹配到 Target 源码则一律拒绝，`trigger_changes` 的任何修改都由 `--check-changes` 报 AUTH-04。局限和兜底写入[指南第 10 节](../../SIM_Architecture_Decision_and_AI_Authority_Guide.md#target-detection)。

### 13.3 历史任务渐进迁移

迁移清单仍是 62 个任务，另外 5 个（P1.1-T01、P1.1-T02、P2.4-T01、P2.4-T02、P6.4-T01）已有逐行为证据。`behavior_evidence.py check` 通过，说明清单内没有任务在没有证据的情况下推进状态。本次没有改动清单。

### 13.4 默认账户标签

Legacy 在 `UpdateDataByIccId`、`InsertData` 和 `MultiSimHelper::GetPsimLabelIndex` 中按 `persist.ril.sim_switch`（`SIM_LABEL_STATE_PROP`：0 为 PSIM1+PSIM2，1 为 PSIM1+ESIM，2 为 PSIM2+ESIM）、槽号、是否 eSIM、`tstsMode` 和 `emptyiccid` 前缀计算默认标签并写库。Target 的 `SimCardDiscoveryObservation::simLegacyLabel_` 默认为空，生产代码没有填写它的地方。缺的是：事实来源（系统参数和 eSIM 类型）、策略组件（谁计算）、持久化时机和共享接口。这是 P1.1-T01 的前置问题，登记为 LD-29，由架构负责人决定标签策略放在哪里。本专项不实现。

### 13.5 上一专项遗留项复审

| 项 | 结论 |
| --- | --- |
| 39c6ce28 相对候选 3e2703c0 的差异 | 只有报告、变化报告、归档索引、测试工程指导、证据记录，以及台账中 10 行的 `evidence_commit` 和 `evidence_status`。代码、测试、配置和脚本相同，验证仍然有效 |
| 共享场景头文件检查放宽 | 引号形式的同目录头文件本身也在同一循环里检查，不能藏实现；新增的 `cstdlib`、`optional`、`utility` 是标准库。安全。另发现一个早已存在的小缺口：`#include_next` 不匹配 `#include\b`，不会被检查。目前没有文件使用它 |
| 最后一项（`trigger_changes`）未独立反审 | 本次交审查 B 复核，发现上述绕过，已修正并加用例 |

## 14. 回归验证

全量验证在干净克隆上运行，候选为 `619e8c132`，工作区改动 0 个文件。之后的两个审查修正提交只改了台账、视图、治理脚本、自检和指南，所以又在最终候选 `48eb02801` 的干净克隆上补跑了不需要构建的检查。

| 项目 | 起始基线 `39c6ce28` | 候选 `619e8c132` |
| --- | --- | --- |
| integrity | PASS | PASS（7 秒） |
| technical（含文档引用、基础设施自检） | PASS | PASS（64 秒） |
| Legacy 全量 | PASS，197 项 | PASS，199/199（新增 2 项 Legacy 刻画用例） |
| Target 全量 | PASS，355 项 | PASS，355/355 |
| 双端（Legacy、Target、Oracle） | 首次运行 FAIL：`RemovalReplacementAndReload` 在高负载下偶发崩溃，即 LD-31；同一提交复跑 PASS，546/546，Legacy、Target、Oracle 均通过 | PASS，548/548；差异门禁 27 项通过、1 项已批准差异，Oracle 无变化，开放差异 0 |
| 行为回放 | PASS | PASS |
| 变异（`mutation`、`behavior-mutate`） | 未在基线复跑 | PASS |
| ASan、TSan（Target 三个测试二进制） | 未在基线复跑 | 各 PASS，355/355 |
| UBSan | 未配置 | 未运行 |

用例状态与基线逐项对比：没有被删除的用例，没有状态变差的用例。

**最终候选 `48eb02801`**（干净克隆，工作区改动 0 个文件）：
- `test.py integrity` PASS；`test.py technical` PASS，含文档引用检查。
- 基础设施自检 290 项通过，其中治理自检 45 项。
- `task_board.py --check` PASS；`--check-decisions` PASS，0 条；`behavior_evidence.py` PASS，10 行。
- `--check-changes` 相对 `39c6ce28` 返回 2，各类数量见第 16 节。
- `admit --task P1.1-T02` 返回 2，结果为 BLOCKED。

从 `619e8c132` 到 `48eb02801` 没有改动 C++、构建文件或 Oracle，所以上表的构建与运行结果对最终候选仍然有效。

## 15. 独立审查

审查分两轮，每轮三位独立审查人，只读，在各自的克隆中复现。

**第一轮**（候选 `7c523d546`）

| 审查 | 结论 | 主要问题 | 处理 |
| --- | --- | --- | --- |
| A 架构与业务语义 | 无阻断，多项需修正 | Legacy 还有 LD-01 之外的未定义分支（号码与激活越界、占位行 simId 未初始化、卡内编码字段）；LD-01 应拆成 A1、A2；历史提案的分类依据不足；用例 `NameWriteWithoutCurrentAccount` 依赖未初始化值 | 登记 LD-32～LD-34，拆分 LD-01，补历史提案依据，删除该用例（`0b245532d`） |
| B 门禁与权限 | 不通过：5 项阻断、8 项重要 | 只改台账或检查器一行就能让三条命令都返回 0：撤回 resolution、删除正式批准的 status、改治理规则、改写检查器本身、改 `trigger_changes`；`--base HEAD` 自指 | 改为按可信基线判断、委托可信基线中的检查器、默认拒绝未登记的改动（`2be54a2d4`） |
| C 测试与开发体验 | 修改后合入：1 项必须改、9 项重要 | 自检断言过宽；文档命令路径错误；停止条件不清楚 | 补精确断言和恢复检查，修正命令，说明何时停下交人（`2be54a2d4`、`619e8c132`） |

**第二轮**（候选 `619e8c132`，由新的审查人复审最终增量）

| 审查 | 结论 | 主要问题 | 处理 |
| --- | --- | --- | --- |
| A 架构与业务语义 | PASS_WITH_NOTES | LD-33 方案 A 的前提对号码入口不成立；LD-32 漏写卡和 Modem 已生效的副作用；LD-30 的锁卡说法过宽、装配文件归属写错；若干措辞 | 按 Legacy 源码逐项修正（`a8ad8cdc0`） |
| B 门禁与权限 | PASS_WITH_NOTES，第一轮阻断全部复现为已修复 | 没有 `origin/main` 时 `--base HEAD` 仍可自指；已生效批准的原文可被改写；中文完成和同意说法识别不出；若干格式错误使检查器崩溃；新增任务和共享文件归属不报 | `--base` 只能重复合并基点或 CI 指定的提交；批准原文受保护；有待裁决事项的任务改完成声明一律交人；格式错误报 GOV-11（`48eb02801`） |
| C 测试与开发体验 | PASS_WITH_NOTES | 新增登记事项的 AUTH-03 提示不清；报告夸大了恢复检查的覆盖；回放坏文件时崩溃；部分提示是英文 | 修正提示和报告，坏文件返回 2，未知编号给中文提示（`48eb02801`） |

第二轮之后没有再请审查人复审。剩余的已知问题如实列在第 18 节：
- C-M4：适用全部任务的正式批准会在每张任务卡中重复出现，造成干扰。
- C-M7：Legacy 刻画用例的辅助函数用 EXPECT 而不是 ASSERT，并多调用了一次 `RejectWrites(false)`。没改，是为了避免再次构建 C++。
- 准入结果中的部分说明仍是英文。

## 16. 需要人工决策的事项

以下事项 AI 只做了取证和方案，没有选择。每项的问题、两端行为、方案、影响和推荐见本次交付的最终说明和 `task_board.py --decision <编号>`。

| 事项 | 由谁决定 | 不决定的影响 |
| --- | --- | --- |
| LD-01 稀疏账户名称写入的返回与通知 | 架构负责人与业务负责人 | P1.1-T02 的该分支不能进入 T3、T4；Target 现状（方案 A）无批准依据 |
| LD-32 号码与激活写入的同类越界 | 架构负责人与业务负责人 | P1.1-T02 号码分支、P3.1-T01/T02 稀疏账户激活分支不能进入 T3、T4 |
| LD-33 卡在位但身份未读时的查询与写入 | 架构负责人与业务负责人 | P1.1-T01、P1.1-T02、P3.1-T01、P3.1-T02 的该分支不能进入 T3、T4 |
| LD-34 卡内编码字段的未定义输入 | 架构负责人 | P2.4-T01、P2.6-T04 的这些输入不能实现 |
| LD-03 个性化锁 4～11 | 架构负责人与业务负责人（需产品确认） | P2.1-T01 的锁投影只覆盖 PIN、PUK 和就绪 |
| LD-29 默认账户标签的计算位置 | 架构负责人 | P1.1-T01 的标签分支不能实现 |
| LD-30 修改 `CardPresenceCheck` 的归属 | 装配与 SO 接口维护人、架构负责人 | 默认保留 Legacy，不阻塞；装配文件只能由 P6.1-T01、P6.1-T02、P6.2-T01 修改，各入口任务要协调由哪个任务接入 Card 的窄接口 |
| 本次台账治理数据和规则本身 | 架构负责人、业务负责人、测试工程维护人 | 相对起始基线，最终候选的 `--check-changes` 返回 2：AUTH-02 20 条（历史提案导入为未批准）、AUTH-03 12 条（登记事项的新增与改写）、AUTH-01 11 条（正式批准索引）、AUTH-06 6 条（基线中还没有检查器和治理规则）、AUTH-05 4 条（受保护的规则文件）、AUTH-04 1 条（任务字段）。这些需要具名评审人在合入评审中逐条确认。 合入 main 后它们成为可信基线，评审意见如需调整，按正常流程修改 |
| CD-20 是否冻结通道 Oracle | 架构负责人 | 不影响现有任务 |
| CD-21 `sim_cache_sync_manager.cpp` 接入还是删除 | 架构负责人 | 不影响现有任务 |
| 其余 LD-02、LD-04～LD-28 中等待裁决的事项 | 见 4.3 | 只阻塞所列任务的所列阶段 |

## 17. 文档更新

| 文档 | 改动 |
| --- | --- |
| `docs/SIM_Architecture_Decision_and_AI_Authority_Guide.md` | 新增：依据、权限、状态、可信基线与过渡期、命令与参数组合、诊断、何时停下、两个示例（LD-01 名称写入；CPHS FF 填充）、审查清单、Target 识别局限、CI 调用方式 |
| `docs/SIM_Migration_Overview.md` 统一提示词 | 第 2 步加入查看裁决、依据范围、不能引用历史提案；Target 与 Legacy 已定义行为不一致时修 Target，只有 Legacy 未定义、两种结果都说得通或需要改变已定义语义时才停下起草待裁决条目；第 7 步加入交付前运行两项检查 |
| `docs/SIM_Developer_Task_Onboarding_Guide.md` | 裁决判断改为看任务卡“裁决与权限”和 `--decision`；日常步骤加入两项检查 |
| `docs/SIM_Test_Engineering_Developer_Guide.md` 5.8.6 | `admit` 的待裁决事项和 `waiting_for` |
| `docs/README.md` | 指南入口 |
| `AGENTS.md`（部件） | 一条规则：涉及裁决的实现和验收只依据正式批准和已在可信基线中批准的 `resolution`，AI 不改批准记录、不选择待裁决分支 |
| 任务准入视图 | 重新生成 |

## 18. 限制

- 检查器只核对结构，不能判断提案在业务上是否正确，也不能识别手工伪造的报告。
- 远端没有强制，本地检查可以被跳过；在本地改写 `origin/main` 引用可以改变默认基线（`base_source` 会写明来源）。
- 完成和批准的文字识别只覆盖常见写法；有待裁决事项的任务，其完成声明的修改一律交人阅读，其他任务的文字声明仍可能漏网。
- 编号识别覆盖常见写法（大小写、全角、各种连字符、下划线、空格、省略或多写前导零），更隐蔽的写法（如拆成两段文字）需要人工审查。
- UBSan 没有配置，未运行。
- 本地 `task_board.py --check-changes` 也会运行可信基线中的检查器，但候选可以改写本地脚本本身。只有 CI 按第 12 节“CI 接口”的命令运行可信基线中的检查器时，“候选不能为自己批准”才成立。
- 第二轮审查留下的次要问题没有修改：适用全部任务的正式批准在每张任务卡中重复出现（C-M4）；Legacy 刻画用例的辅助函数用 EXPECT 而不是 ASSERT，并多调用了一次 `RejectWrites(false)`（C-M7，修改需要重建 C++）；`admit` 输出中的部分说明仍为英文；机器批准人的识别靠名称列表，列表之外的名称识别不出，但批准仍须先进入可信基线才生效。
- 正式批准原文没有具名批准人，本次没有补写。
- Target 已有的 LD-01 方案 A、LD-03 的处理和 LD-33 的“返回无卡”先于裁决存在，本次只登记，没有修改。
- `LegacyAccountCompatibility.RemovalReplacementAndReload` 在高负载下会因 Legacy 启动竞态偶发崩溃（LD-31）。
- 正式批准索引和治理规则由本次首次写入。合入前，每个任务的 `admit` 都把适用的 CD-01～CD-04 等列为“批准记录不在可信基线中”；合入后消失。
