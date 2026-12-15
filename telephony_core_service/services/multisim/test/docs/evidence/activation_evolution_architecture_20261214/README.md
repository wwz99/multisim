# MultiSIM 多卡演进架构契约与持续看护阶段验收报告

日期 2026-12-14。输入基线为 `e6d353c842c54b81a03182c3a92a76af1c592c0f`。开始时 HEAD、本地 main、origin/main 均为该提交；此前专项评估的基线为 `1d8357054`，评估报告与实验资产保存在仓库外，未入库。

## A. 最终结论

| 项 | 结果 |
| --- | --- |
| 完整验收候选 | `d5883ac942815678a65bc0c016e64ddfd76ff8a5`。这是生产代码、构建清单、测试、门禁和权威文档内容的最后一次变更（最终提交只加入指向本报告的链接），F 节所列验收全部在该提交上运行 |
| 最终交付 | 见 [I. Git 交付](#git-delivery)。最终提交只新增本目录，并在 Execution State、变化报告和决策记录中加入指向本报告的链接，不改代码、构建、测试或门禁 |
| 里程碑 | **MULTISIM_ACTIVATION_EVOLUTION_ARCHITECTURE_READY**。只表示架构能力与持续看护到位，不代表四卡激活完成，也不代表产品就绪 |
| 架构维护者必须解决的问题 | 无。剩余事项属于业务迁移（P3.1、P5.x、角色）、产品输入或产品验证，见 G、H 节 |
| 未宣布的里程碑 | `MULTISIM_TEAM_DEVELOPMENT_READY`（仍为 `CONDITIONAL_READY`，H07 人员未指派）、`MULTISIM_LINUX_PRIMARY_REPLACEMENT_READY`、`MULTISIM_LINUX_INTEGRATION_REPLACEMENT_READY`、四卡完整业务 READY、原生产品替换 READY |

产品待裁决事项（29.1）中，以下各项都只是通用契约的输入，不影响契约本身是否成立，因此单列为产品待确认，不阻塞本里程碑：
- 实际四卡槽号编码
- VSIM 共存策略
- 真实 eUICC/Profile/Port 拓扑
- 实际合法激活组合
- 超限时的错误与交互
- 激活与主卡切换的并发策略
- 四卡公开 API 可见性
- 厂商闭源资源编排

本轮没有替产品决定其中任何一项。

| 编号 | 条件 | 结论 | 依据 |
| --- | --- | --- | --- |
| E01 | 激活能力及合法组合具有正式生产契约 | 满足 | B 节；`SimActivationCapability`、`SimActivationCapacityAdmission` |
| E02 | 能表达三、四及超过四个激活身份的设备能力 | 满足 | 容量表 3/4/5 单位行，`ConfiguredMeasureIsNotTheLimit` |
| E03 | 配置、激活、Port 及设备资源语义清晰分离 | 满足 | B.3；[目标架构 §12.3.1](../../../../../../docs/reference_archive/architecture/SIM_Target_Architecture_Design_v1.2.md#activation-capacity) |
| E04 | 原子资源接纳及原请求资源责任得到真实验证 | 满足（Device 级） | `SettlementKeepsOrReturnsUnitsOnlyByEvidence`；模块级用例要等 P3.1 提供生产准入入口 |
| E05 | 并发激活准入不突破已表达的资源约束 | 满足 | 并发用例（200 轮 × 7 个竞争者）；负控 D 被拦截，重复 30 次均拦截；TSan 通过 |
| E06 | 配置数量与合法槽位判断解耦 | 满足 | C 节 |
| E07 | 原公开及 Legacy 已定义兼容行为得到保护 | 满足 | Legacy 全量、Both/Oracle 未批准差异为 0、单槽及默认角色回归 |
| E08 | 七个既有多卡实验正式转化或合理归档 | 满足 | D.1：六个转为正式用例；eSIM 会话缺口作为证据归档，不进回归 |
| E09 | 四至六卡模型承载进入默认回归 | 满足 | D.1、D.2 |
| E10 | 超过两个 eSIM 端点受正式测试保护 | 满足 | `EuiccCapableEndpointsBeyondTwoAreRetainedAndPlaceable`；NC3 被拦截 |
| E11 | 多卡配置与激活分离受正式测试保护 | 满足 | `ConfiguredInactiveAccountsStayQueryableButTakeNoRoles`；NC5 被拦截 |
| E12 | NC2、NC3、NC9 已关闭，NC5 得到加强 | 满足 | E 节 |
| E13 | 既有及新增高价值负控全部具有真实拦截证据 | 满足 | E 节，15 项均由行为测试或门禁拦截，无编译失败冒充 |
| E14 | AGENTS.md 与多卡演进规则保持统一 | 满足 | 部件 AGENTS.md §5.1 增加两处指向，共 115 行 |
| E15 | 正常团队业务开发不受新增门禁错误限制 | 满足 | B.4；误报负控进入 `test_structure.py`，例外由架构维护 |
| E16 | P3.1、P5.x 等后续任务具有明确契约和前置 | 满足 | G 节；任务 JSON `multi_card_contract` |
| E17 | 全量回归、Oracle、Sanitizer 及工程门禁通过 | 满足 | F 节 |
| E18 | 定向反审无未解决的本阶段架构缺陷 | 满足 | B.5 |
| E19 | 权威文档、测试追溯及 Git 交付完成 | 满足 | 文档清单见 G 节；I 节 |

## B. A1 激活能力及准入

### B.1 公共契约与能力来源

主机通过 `SimCoreModulePorts::simActivationCapability_` 声明设备能力。声明内容是计数池、可激活端点和经验证的 eUICC Port：
- **计数池**：名称、类型、单位数。
- **可激活端点**：消耗哪些池，以及是否必须经 Port 激活（`simRequiresPortRoute_`）。
- **eUICC Port**：域、序号、路由修订、可服务的端点，以及额外消耗的池。

启动占用由 `simActivationOccupancy_` 提供，必须与运行时 epoch 相同。目前没有产品主机提供这两项，默认生产装配不变；未声明能力时一律不准入，也不请求占用。

组合的表达方式如下：
- 总上限：所有端点共享一个池。
- 互斥：两者共享一个单位为 1 的池。
- 总数相同但组合不同：池的布局不同。
- Profile 多于 Port：由 Port 池限制。

非计数约束（例如一个激活依赖另一个激活）不在本契约内。需要时属于架构变更，本轮不自行假定。

源码见[激活容量准入](../../../../device/resource/activation_capacity_admission.h)和[资源屏障](../../../../device/resource/resource_barrier.h)。

### B.2 原子准入与生命周期

`Evaluate` 只解释能否准入，不做预留。`Admit` 在 `SimResourceBarrier` 的同一把锁内完成校验、计数和预留，计数池与命令租约共用这把锁和同一个 fence 计数器。本轮没有新增屏障、激活资源管理器或全局激活锁，也不使用 `primary-shared` 键。

| 阶段 | 行为 |
| --- | --- |
| 已准入未发送 | 可经 `CancelCapacityNotSent` 归还 |
| 已发送待结果 | 不可撤销，单位继续计数 |
| 成功 | `ConfirmedApplied` 转为占用，以准入 fence 标识 |
| 失败 | `ConfirmedNotApplied`/`Rejected` 且命令已结束才归还 |
| 未知 | 保留为 unresolved，恢复证据到达后转为占用或归还 |
| 去激活或拔卡 | 需要设备确认的非激活证据和同一占用 fence；迟到或重复的报告不能结束新的占用 |
| 会话或 Binding 失效 | 不算设备证据，不释放 |
| Stop/Drain | 存在未结算准入时，`ReadCloseStatus` 报 `DeviceEffectsUnresolved` |
| 设备自发激活 | `ObserveActiveEndpoint` 记为占用，可超过单位数 |

### B.3 六类事实分离

以下六类事实互不推导：
- 配置数量：Legacy 度量，只用于判断单槽模式。
- 当前激活集合：Account 的 active 投影。
- 在途预留。
- 最大容量：池的单位数。
- 合法组合：池的布局。
- 实际 Port/Modem/Radio 资源：命令租约与 `SimVerifiedPortRoute`。

Account、Card、Role Assignment 本轮都没有改动（`account/` 只改了 `topology_service.cpp` 中单槽模式判定的一行）。

### B.4 生产修改范围

改动只涉及 `device/resource`（新增 `activation_capacity_admission.*`，在 `resource_barrier.*` 增加计数池），以及 `infrastructure/assembly`（端口字段、模块只读查询、装配与 Drain 接线）。另外更新了 `BUILD.gn`（`runtime_mechanisms`）和 `sim_target_sources.gni`。

本轮没有修改以下内容：
- Legacy `services/sim`、公开 IPC/IDL/SDK、广播。
- 外部仓库。
- 默认生产装配和写权。

### B.5 定向独立反审

由独立 Claude 子代理按任务 28 节的 16 项审查实际 Diff，不继承实施者结论。

首轮结论：16 项中 12 项通过；第 8、12、13 项有问题，第 16 项受 A1、A2 牵连。各项发现及处理如下：

| 发现 | 等级 | 处理 |
| --- | --- | --- |
| A1 释放只按 epoch 与槽：迟到的非激活报告会结束同一端点后来的占用 | 中 | 已修复：每个占用带 fence，释放须携带该 fence；新增迟到报告用例 |
| 是否需要 Port 路由由目录端点类型推断，会阻塞同一槽兼容可插拔卡与 eUICC 的 P5.x 实现 | 低中 | 已修复：改由能力声明 `simRequiresPortRoute_` 决定；新增 `RouteRequirementComesFromTheCapability` |
| 门禁误报：EID 长度、昵称长度、按槽键的 map 下标、重试计数 | 低中 | 已修复：只匹配名称明确表示数量的写法；误报样例进入 `test_structure.py` |
| 未读取的 `simCapabilityRevision_` 和注释中不存在的使用方 | 低 | 字段已删除，注释已改为如实描述 |
| 证据 README 尚不存在（引用检查失败） | 预期 | 本报告 |
| 模块级 Drain 分支无行为用例 | 低 | 当前没有生产准入入口，已在 §12.3.1 和 P3.1-T02 契约中登记为必补用例 |
| 超过 120 列的行、局部类型 `Layout` 命名、`std::map::at` | 规范 | 已修复 |

复核轮次确认以上修复到位，未发现新的正确性问题。复核另提出两项低等级问题，均已处理：
- 门禁漏掉 `ActiveSimCount() > 2` 这类 getter 写法，并把 `PortNumber` 误判为数量。已修复，并补充正反负控。
- 拔卡等非本地报告应使用占用建立时随 Session 保存的 fence。已在头文件注释、§12.3.1 和 P3.1-T02 中写明。

## C. A2 兼容层修正

原冲突：Manager 默认角色入口把配置数量 `simConfigured_` 当作槽值上界，与槽目录成员不一致。稀疏槽或超过配置数的合法槽会被拒绝，上界以内的空洞槽却可能被接受。

修正方式：槽是否合法只看 `SimSlotCatalog::Find` 的目录成员资格，不新增最大槽号字段。全部使用点见[槽合法性表](../../../../../../docs/reference_archive/architecture/SIM_Multisim_Source_Architecture_Detailed_Design.md#slot-legality)：
- `legacy_primary_entry.cpp`：把配置数界限改为目录成员判定。
- `topology_service.cpp`、`sim_module_factory.cpp`：改用命名谓词 `IsLegacySingleSlotConfiguration`，语义不变。
- `THREE_SLOT_COUNT`：保留。

稀疏槽实验已更新为正确的业务断言（`SparseSlotsAreLegalByCatalogMembershipNotConfiguredCount`），覆盖两种布局：
- 端点 {0..4}，配置数 3、4、5。
- 端点 {0,1,3,4,7,9}，配置数 6、10。

断言如下：
- 最高槽上的 SMS、Data 返回 0。
- 槽 5、6、8 等缺席槽对全部角色返回 `TELEPHONY_ERR_SLOTID_INVALID`。
- Data 传 -1、Voice 传 -2 返回 `TELEPHONY_ERR_SLOTID_INVALID`。
- simId 稀疏，不由槽号推导。

单槽、双槽、IMS、Data、Voice、SMS、Primary 回归和 Both/Oracle 结果见 F 节。CD-ROLE-02 保持既有批准，Oracle 豁免没有扩大。

## D. 多卡正式测试防护网

### D.1 七个既有实验的去向

| 实验 | 去向 |
| --- | --- |
| `FourEndpointsCarryFourConcurrentActiveAccountsAndRoles` | 正式用例，同名 |
| `EuiccEndpointsCannotPublishCardSessionsYet` | 不进回归，作为能力缺口证据归档：在 `1d8357054` 上，Card 拒绝为 `EuiccCapable` 端点发布 Card Session。本轮未改动 `card/`，缺口仍然存在。P5.x 接入真实 eSIM 端点后，应改为正向的会话发布与 Binding 测试；回归只保护目录、身份和容量不变量 |
| `MoreThanFourSparseEndpointsAndConfiguredMeasure` | 按 A2 改为正确断言，正式用例为 `SparseSlotsAreLegalByCatalogMembershipNotConfiguredCount` |
| `ThreePhaseRoundSizeFollowsModemMembersNotCards` | 正式用例，同名（四卡配置下，2 个协议成员对应 6 条命令，3 个对应 9 条） |
| `ReplacingOneOfFourCardsKeepsOthersAndRejectsStaleSession` | 正式用例，同名 |
| `CatalogPermutationAndUnrelatedCardKeepAccountsAndRoles` | 正式用例，同名 |
| `FourCardsDiscoverAndTakeRolesThroughSharedLibrary` | 正式用例 `FourEndpointServiceTestFixture.FourCardsDiscoverAndTakeRolesThroughSharedLibrary`，保留已纠正的路由断言（成员 200，`simTarget_ == simMember_->simRoute_`） |

### D.2 新增用例及其性质

| 用例 | 性质 |
| --- | --- |
| `EuiccCapableEndpointsBeyondTwoAreRetainedAndPlaceable`（2 个物理端点 + 4 个 eUICC 端点，稀疏槽 {0,2,3,5,6,9}，经 Factory 装配） | 模型承载与准入评估，不宣称 eSIM 已激活 |
| `ConfiguredInactiveAccountsStayQueryableButTakeNoRoles` | 账户激活投影与角色资格，不是完整激活业务 |
| `HostActivationCapabilityIsAssembledFailClosed` | 装配与 fail-closed |
| `ActivationCapacity` 表（14 行）、并发、结算、启动占用 | 准入机制验证（Device 级） |
| 四卡共享库路径 | 独立 SO 中的真实业务执行 |

还没有的测试是从业务入口发起的完整激活业务测试和 eSIM Profile 切换测试，分别属于 P3.1、P5.x。

### D.3 接入方式

全部用例都在默认的 `test.py all --backend target` 中运行：25 个在 `sim_test_target_host`，1 个在 `sim_test_target_shared_host`。
- 源码清单由 `update_case_sources.py` 生成。
- 每个用例都有 `SIM_TEST_FLOW` 元数据。Flow Trace 检查 `test_flow_catalog.py --check --binary` 通过：`sim_test_target_host` 的 316 个 GoogleTest ID 与 303 个带注解声明一致，目录共 340 个测试。
- 首个断点就是生产入口。
- 测试辅助类型都符合命名规范。

开发和调试方法见[多卡测试说明](../../../../../../docs/SIM_Test_Engineering_Developer_Guide.md#multi-card-tests)。

## E. 退化负控

负控在隔离的本地克隆中执行，克隆已删除远端。完整验收候选的生产代码、测试和门禁与克隆快照 `9c84960c4` 逐个 blob 相同；唯一的非文档差异是 `test/framework/internal/host/BUILD.gn` 中仅在 `host_tsan` 下生效的计数器设置（见 F.2），负控使用的非 sanitizer 调试构建不应用它。方法如下：
- 每项负控只在真实生产实现的一个锚点注入（NC8 为增加一条 include）。
- 注入后执行结构门禁，并用 `test.py run --backend target --debug-build` 运行全部 Target 测试二进制。
- 执行完用 `git checkout` 恢复，并确认克隆干净。
- 基线（不注入）：结构门禁通过，353 个 Target 测试全部通过。
- 恢复后的树与基线逐字节相同，因此恢复结果即基线结果。
- 构建失败不计为拦截，本轮没有出现构建失败。

逐项记录（注入、预期退化、失败用例全集）见 [negative_controls.json](negative_controls.json)。

| 负控 | 注入 | 结构门禁 | 失败的行为测试（数量与代表） |
| --- | --- | --- | --- |
| NC1 端点上限 3 | 目录创建拒绝超过 3 个端点；预期：四至六端点对象图无法装配 | 拒绝 | 24 个：`MultiCardEvolution.FourEndpointsCarryFourConcurrentActiveAccountsAndRoles`、`MultiCardEvolution.SparseSlotsAreLegalByCatalogMembershipNotConfiguredCount`、`MultiCardEvolution.ThreePhaseRoundSizeFollowsModemMembersNotCards`等 |
| NC2 端点上限 4 | 目录创建拒绝超过 4 个端点；预期：五、六端点布局无法装配 | 拒绝 | 2 个：`MultiCardEvolution.SparseSlotsAreLegalByCatalogMembershipNotConfiguredCount`、`MultiCardEvolution.EuiccCapableEndpointsBeyondTwoAreRetainedAndPlaceable` |
| NC3 eSIM 上限 2 | 目录创建拒绝第 3 个 EuiccCapable 端点；预期：六端点（4 个 eUICC）布局无法装配 | 通过（不覆盖） | 1 个：`MultiCardEvolution.EuiccCapableEndpointsBeyondTwoAreRetainedAndPlaceable` |
| NC4 Binding 只索引前 3 个 | Binding 索引只登记前 3 个目录端点；预期：第 4 个及之后端点的账户没有 Binding | 拒绝 | 8 个：`MultiCardEvolution.FourEndpointsCarryFourConcurrentActiveAccountsAndRoles`、`MultiCardEvolution.SparseSlotsAreLegalByCatalogMembershipNotConfiguredCount`、`MultiCardEvolution.ThreePhaseRoundSizeFollowsModemMembersNotCards`等 |
| NC5 存在即激活 | 角色资格用“账户存在”代替激活投影；预期：未激活账户成为角色候选 | 通过（不覆盖） | 2 个：`MultiCardEvolution.ConfiguredInactiveAccountsStayQueryableButTakeNoRoles`、`PrimaryReplacement.InactivePhysicalCardThroughCore` |
| NC6 simId=槽号+1 | simId 由槽号推导；预期：稀疏 simId 被稠密值取代 | 拒绝 | 6 个：`MultiCardEvolution.FourEndpointsCarryFourConcurrentActiveAccountsAndRoles`、`MultiCardEvolution.SparseSlotsAreLegalByCatalogMembershipNotConfiguredCount`、`DefaultRoleReplacement.AssignThroughCoreManagerInner`等 |
| NC7 去除旧会话检查 | 发布前不再校验 Session 代次；预期：换卡后旧 Session 发布成功 | 通过（不覆盖） | 2 个：`MultiCardEvolution.ReplacingOneOfFourCardsKeepsOthersAndRejectsStaleSession`、`AF2Discovery.ApplicationPrecedesIdentityAndStalePromotionCannotCreateBinding` |
| NC8 跨 Owner include（结构负控） | Card 运行时 include Account 私有头；预期：跨 Owner 依赖 | 拒绝（Forbidden include） | 0 个：—（结构负控，不计行为测试） |
| NC9 角色只看槽 0、1 | 角色解析跳过槽号大于 1 的端点；预期：第 3 张及之后的卡得不到角色 | 拒绝 | 7 个：`MultiCardEvolution.FourEndpointsCarryFourConcurrentActiveAccountsAndRoles`、`MultiCardEvolution.SparseSlotsAreLegalByCatalogMembershipNotConfiguredCount`、`MultiCardEvolution.ThreePhaseRoundSizeFollowsModemMembersNotCards`等 |
| 新负控 A 容量固定 3 | 容量检查把每个池截断为 3；预期：声明 4、5 单位的能力只准入 3 个 | 通过（不覆盖） | 5 个：`ActivationCapacity.ConcurrentRequestsForTheLastUnitAdmitExactlyOne`、`TwoPhysicalTwoEuiccLimitFour`、`TwoPhysicalThreeEuiccLimit4`等 |
| 新负控 B 容量固定 4 | 容量检查把每个池截断为 4；预期：声明 5 单位的能力只准入 4 个 | 通过（不覆盖） | 1 个：`TwoPhysicalThreeEuiccLimit5` |
| 新负控 C 忽略组合 | 准入需求丢弃 Port 池，只按端点池计数；预期：Port、共享接口、eSIM 份额约束被突破 | 通过（不覆盖） | 5 个：`ActivationCapacity.StartupOccupancyAndInvalidCapabilityFailClosed`、`ProfilesOutnumberPorts`、`SameLimitAtMost1Euicc`等 |
| 新负控 D 绕过原子准入 | AcquireCapacity 在检查与预留之间释放锁；预期：多个请求同时拿到最后一个单位 | 通过（不覆盖） | 1 个：`ActivationCapacity.ConcurrentRequestsForTheLastUnitAdmitExactlyOne` |
| 新负控 E 配置数作槽界 | Manager 入口恢复以 simConfigured_ 为槽上界；预期：超过配置数的合法稀疏槽被拒绝 | 拒绝 | 1 个：`MultiCardEvolution.SparseSlotsAreLegalByCatalogMembershipNotConfiguredCount` |
| 新负控 F 最大槽号范围 | 目录成员判定改为 0..最大槽号；预期：范围内缺席槽被接受 | 通过（不覆盖） | 1 个：`MultiCardEvolution.SparseSlotsAreLegalByCatalogMembershipNotConfiguredCount` |

与此前评估相比，本轮关闭或加强的防护如下：
- NC2：原来漏检，现在由门禁及稀疏槽、多 eUICC 用例拦截。
- NC3：原来漏检，现在由多 eUICC 用例拦截。
- NC9：原来漏检，现在由门禁及多卡角色用例拦截。
- NC5：原来只有一个主要用例，现在增加了多卡配置与激活分离用例。
- NC1、NC4、NC6、NC7、NC8 保持有效，其中 NC1、NC4、NC6 还新增了门禁拦截。

负控 D 的注入是在 `AcquireCapacity` 中释放锁、调用 `EvaluateCapacity` 后重新加锁，不增加 include。它是否被拦截取决于线程交错，因此在同一克隆中另做了重复验证：注入后并发用例运行 30 次，30 次失败；恢复后运行 30 次，30 次通过。TSan 不会报告这一退化，因为所有访问仍在锁内，丢失的是检查与预留之间的原子性，只有行为断言能发现。

此前在复审前的快照上做过一轮预跑，15 项同样全部拦截。那一轮的负控 D 多加了 `<thread>` include，被结构门禁以未验证 include 拒绝，属于附带命中，所以正式一轮去掉了该 include，只靠行为测试拦截。

本轮只证明上述高价值负控受到保护，不宣称能检出所有未来的架构退化。门禁的已知漏检写法见[决策 AE-04](../../../../../../docs/reference_archive/architecture/MultiSIM_Activation_Evolution_Decisions_20261214.md#ae-04)。

## F. 工程验收

命令都从仓库根目录执行，形式为 `python3 -B telephony_core_service/services/multisim/test/scripts/test.py`，结果是本轮实际运行所得。原始报告保存在本机 `.host-out` 和临时目录中，不入库。历史基线 187/327/26/36 不是本轮结果。

### F.1 验收结果

| 项目 | 命令 | 结果 | 范围 |
| --- | --- | --- | --- |
| Legacy 全量 | `all --backend legacy --ci` | PASS | 187/187 用例通过（sim_bootstrap_characterization 1、sim_component_test 1、sim_g2a_query_test 7、sim_primary_slot_entry_test 20、sim_primary_slot_real_test 66、sim_test_host 63、sim_test_replacement_legacy_host 22、sim_upstream_query_test 7）；27/27 步骤通过 |
| Target 全量 | `all --backend target` | PASS | 353/353 用例通过（sim_test_replacement_target_host 31、sim_test_target_host 316、sim_test_target_shared_host 6）；19/19 步骤通过 |
| Shared Host 完整证据 | `run --backend target --target sim_test_target_shared_host --full-evidence` | PASS | 6/6 用例通过（sim_test_target_shared_host 6）；3/3 步骤通过 |
| Both/Oracle | `all --backend both --compare-with-oracle` | PASS | 534/534 用例通过（sim_bootstrap_characterization 1、sim_component_test 1、sim_g2a_query_test 7、sim_primary_slot_entry_test 20、sim_primary_slot_real_test 66、sim_test_host 63、sim_test_replacement_legacy_host 22、sim_test_replacement_target_host 31、sim_test_target_host 316、sim_upstream_query_test 7）；38/38 步骤通过 |
| ASan/LSan（Shared + 替换） | `all --backend target --target sim_test_target_shared_host sim_test_replacement_target_host --sanitizer asan` | PASS | 37/37 用例通过（sim_test_replacement_target_host 31、sim_test_target_shared_host 6）；5/5 步骤通过 |
| TSan（Shared + 替换） | `all --backend target --target sim_test_target_shared_host sim_test_replacement_target_host --sanitizer tsan` | PASS | 37/37 用例通过（sim_test_replacement_target_host 31、sim_test_target_shared_host 6）；5/5 步骤通过 |
| ASan/LSan（新增多卡与容量用例） | `run --backend target --target sim_test_target_host --sanitizer asan --filter '*ActivationCapacity*:MultiCardEvolution.*'` | PASS | 25/25 用例通过（sim_test_target_host 25）；2/2 步骤通过 |
| TSan（新增多卡与容量用例） | `run --backend target --target sim_test_target_host --sanitizer tsan --filter '*ActivationCapacity*:MultiCardEvolution.*'` | PASS | 25/25 用例通过（sim_test_target_host 25）；2/2 步骤通过 |
| 变异测试 | `mutation` | PASS | 既有 ready、PUK 两个变异均被检出；生产源未改变，恢复后测试二进制 SHA-256 与变异前一致 |
| Oracle 差异明细 | 同上，`differential.json` | PASS | 26 个场景；未批准差异 0，Oracle 差异 0；已批准差异 1 项：CD-ROLE-02（SIM-CMI-DATA-EMPTY-SLOT），豁免未扩大 |
| 架构 / GN / 迁移 | `run_architecture.py --with-gn --migration`（Target 全量中的 architecture 步骤） | PASS | 结构与多卡计数/槽号门禁、语言规则、历史演进、门禁单元测试、开闭原则、GN |
| 完整性与 Flow Trace | `check_test_integrity.py`；`test_flow_catalog.py --check --binary` 分别针对 `sim_test_target_host` 和 `sim_test_target_shared_host` | PASS | 316 个 GoogleTest ID 对应 303 个带注解声明；目录 340 个测试 |
| Technical | `technical.py`（Legacy 与 Target 全量中的 technical 步骤） | PASS | 含导航文件清单、源码边界、上游修复溯源 |
| 文档引用 | `check_document_references.py`（Target 全量中的 document-references 步骤） | PASS | 证据提交后在最终提交上复跑，见 I 节 |
| 命名与任务台账 | `check_test_naming.py`、`check_cpp_naming.py`、`task_board.py --check` | PASS | 114 个生产 C++ 文件；可领取视图与任务 JSON 一致 |
| 负控 | 隔离克隆中的 15 项注入 | 15/15 拦截 | 见 E 节 |
| 构建一致性 | `d5883ac94` 前后比较 GN 生成的 ninja 文件 | 一致 | Verify、ASan 构建目录的 43 个 ninja 文件逐字节相同；只有 TSan 构建变化 |

### F.2 验收中发现并修复的问题

两项问题都在推送前于本地修复，修复后重新执行了 F.1 的全部验收。

| 发现 | 根因 | 处理 |
| --- | --- | --- |
| 首个候选 `ae51d5b46` 上 Legacy `all --ci` 的 technical 一步失败（187 个用例全部通过） | 导航测试 `test_navigation.py` 要求详细设计记录当前模块文件数；新增 `activation_capacity_admission.h/.cpp` 后实际为 108 个模块文件、106 个 C++ 单元，文档未刷新 | 在详细设计中补记新的统计（并入文档提交，形成 `7b38b7b62`），technical 复跑通过 |
| `7b38b7b62` 上对新增用例运行 TSan，并发用例报 5 处数据竞争（其余 24 个通过） | 竞争地址全部落在 `__llvm_prf_cnts`：执行证据配置用 `-fprofile-instr-generate` 编译生产源，计数器是普通写，两个线程执行同一函数即被 TSan 报告。此前的 TSan 目标没有在多线程中执行同一函数，所以一直没有暴露。生产数据没有竞争 | `d5883ac94` 仅在 `host_tsan` 时为该配置加 `-fprofile-update=atomic`，并在测试工程指导中说明；Verify、Debug、ASan 构建不变。修复后该用例在 TSan 下通过 |

测试分类如下（按本轮实际执行统计）：
- Target 对象图测试：`sim_test_target_host` 316 个。
- 真实 Core/CMI 替换测试：`sim_test_replacement_target_host` 31 个。
- Shared Host 测试：`sim_test_target_shared_host` 6 个。
- 多卡模型承载测试：`MultiCardEvolution.*` 8 个，加四卡共享库用例 1 个（已含在上面的计数中）。
- 能力准入测试：`ActivationCapacity*` 17 个（14 行容量表加 3 个机制用例，已含在上面的计数中）。
- 完整业务闭环测试：本轮没有新增，激活业务、eSIM Profile 切换和产品验证仍待开发或待验。

## G. 后续业务开发交接

契约见[目标架构 §12.3.1](../../../../../../docs/reference_archive/architecture/SIM_Target_Architecture_Design_v1.2.md#activation-capacity) 和任务 JSON 的 `multi_card_contract`，在[可领取视图](../../../../../../docs/SIM_Claimable_Tasks.md)中可见。

- **P3.1 可复用的能力**：`SimActivationCapacityAdmission::Admit`、`SimResourceBarrier` 的 MarkCapacitySent / CancelCapacityNotSent / SettleCapacity / ReadCapacityOccupant / ReleaseCapacityOccupancy、`SimActivationRuntimePort`、`AcceptActivationProjection`。
- **P3.1 必须补齐**：
  - 从真实入口发起的激活测试，覆盖成功、失败、未知、超限、并发、迟到报告和模块级 Drain。
  - 启动占用与 active 账户的对账规则。
- **P5.x 可复用的契约**：`SimVerifiedPortRoute`、Port 池、`simRequiresPortRoute_`、Card Session 代次。
- **P5.x 必须补齐**：
  - eUICC 端点的会话发布。
  - Profile 切换后的会话换代。
  - 多 Profile 共用有限 Port 的业务。
- **Role Assignment 的剩余业务**：
  - 激活集合变化后的角色重检。
  - 动态候选。
  - 厂商路由映射（P3.3-T02）。
- **可立即并行**：P3.1 与 P5.x 的 Owner 内部实现，按现有可领取视图和前置进行。修改共享路径时，仍由架构负责人临时兼任维护角色逐次评审（H07）。
- **仍需产品输入**：上限与组合、Port 拓扑、超限交互、激活与主卡并发策略、VSIM、四卡可见性。
- **不再需要架构师承担实施**：激活业务、eSIM 业务和角色复核都由对应 Owner 按契约实现。架构师只评审共享路径和例外表。

文档清单：
- [目标架构 §12.3.1](../../../../../../docs/reference_archive/architecture/SIM_Target_Architecture_Design_v1.2.md#activation-capacity)
- [详细设计槽合法性](../../../../../../docs/reference_archive/architecture/SIM_Multisim_Source_Architecture_Detailed_Design.md#slot-legality)
- [决策记录](../../../../../../docs/reference_archive/architecture/MultiSIM_Activation_Evolution_Decisions_20261214.md)
- [Execution State](../../../../../../docs/SIM_Refactor_Execution_State.md#activation-evolution)
- [开发指导](../../../../../../docs/SIM_Development_Guide.md)
- [测试工程指导](../../../../../../docs/SIM_Test_Engineering_Developer_Guide.md#multi-card-tests)
- [任务 JSON](../../../../../../docs/SIM_Migration_Tasks.json)
- [架构门禁说明](../../../cases/architecture/README.md)
- [部件 AGENTS.md](../../../../../../AGENTS.md)

## H. 剩余风险

| 类别 | 事项 |
| --- | --- |
| 架构能力缺口 | 无。已知边界：<br>- 非计数约束需要架构变更。<br>- 运行期能力变化需要新建模块实例。<br>- 模块级 Drain 分支要等 P3.1 接入后才有行为用例。<br>- 门禁是文本扫描，有已知漏检写法 |
| 正常业务迁移 | P3.1 激活、P5.x eSIM Profile/Port、角色复核、厂商路由 |
| 产品契约待确认 | 见 A 节列出的产品待裁决事项 |
| 原生产品待验 | 真实 RIL/eUICC、原生 SO ABI/CFI、Provider、真实设备的启动占用与能力上报 |
| 外部消费者改造 | 无；本轮不改公开契约 |
| H07 人员责任 | 维护人员仍未指派，团队开发准入保持 `CONDITIONAL_READY` |

<a id="git-delivery"></a>

## I. Git 交付

- 起点：HEAD、本地 main、`origin/main` 和 GitHub `refs/heads/main` 均为 `e6d353c842c54b81a03182c3a92a76af1c592c0f`，工作区干净。推送前再次 fetch，`origin/main` 未移动。
- 远端：`origin` = `zjuluowu/multisim`，分支 main，普通快进推送，不使用 force push。没有推送到 OpenHarmony 官方远端或外部 Telephony 仓库。
- 工作分支 `multisim-activation-evolution-architecture` 只用于在本地组织提交，所有成果快进合入 main 后推送，没有留在本地或独立远端分支。

| 提交 | 内容 |
| --- | --- |
| `02c19159fee0ca9830d5287e539970f1ba27c2c9` | A1 Device 激活能力与合法组合准入 |
| `dd79f37b4664c6881707b9c18a3132fa014f2fa2` | A2 槽合法性按目录成员判定 |
| `c670e310b99c138408d838ae4d36ceca206d4d5e` | B/C/D 计数/槽号门禁、正式多卡测试、负控所需的测试资产 |
| `7b38b7b629b22fe701d822965875d52ff8e75724` | E 架构契约、详细设计、决策记录、开发与测试指导、任务台账、可领取视图、AGENTS.md |
| `d5883ac942815678a65bc0c016e64ddfd76ff8a5` | TSan 构建的覆盖计数器原子更新（完整验收候选） |
| 本报告所在提交 | 验收报告、负控证据，以及 Execution State、变化报告、决策记录中指向本报告的链接（只改文档和证据） |

最终交付提交相对 `d5883ac94` 只新增本目录，并修改 `telephony_core_service/docs/SIM_Refactor_Execution_State.md`、`telephony_core_service/docs/reference_archive/execution/SIM_Migration_Change_Report.md` 和 `telephony_core_service/docs/reference_archive/architecture/MultiSIM_Activation_Evolution_Decisions_20261214.md` 三个文档。生产代码、BUILD/gni、测试、脚本和门禁与完整验收候选逐字节相同，可用 `git diff --stat d5883ac94 HEAD` 核对。

未提交的内容：`.host-out` 构建产物与原始日志、`default.profraw`、`opencode.json`、负控注入（只在临时克隆中进行），以及临时克隆本身。
