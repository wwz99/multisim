# SIM 多卡业务任务卡

第一批涉及的任务在下表末列链接到各自验收场景。先查 [可信授权范围](SIM_Architecture_Decision_and_AI_Authority_Guide.md#delegation)，只对生效范围实施。T2 共享文件规则见[测试指导](SIM_Test_Engineering_Developer_Guide.md#batch-01)。

<a id="business-tasks"></a>

首次领取任务，先看操作步骤。 [开发人员任务领取与 AI 开发指导书](SIM_Developer_Task_Onboarding_Guide.md#claim)

从总览的领域表进入负责的业务。每行列出任务定义和已有证据，不授予实施权限。现在能做哪个阶段、不能做什么、由什么条件解锁，以[任务准入视图](SIM_Claimable_Tasks.md)为准。在 `telephony_core_service/` 下运行 `python3 -B services/multisim/test/scripts/task_board.py --task <任务编号>`，可以看到该任务的准入结论、Legacy 源码、行为事实、许可范围和测试命令。模块路径相对于 `services/multisim/`，包括尚待实现的位置。“未登记”表示本卡没有阶段交付记录。 [领域表](SIM_Migration_Overview.md#domains)

先用 `--brief` 查看准入，按需取 `--focus source`、`facts`、`contract`、`deps` 或 `tests`。完整任务定义以 `tasks[任务号]` 为准，包括源码位置、前置、阶段证据、许可路径、精确命令和验收断言。旧行为有哪些已由源码证实、哪些还没有，写在 `behavior_facts`。旧问题写在 `decision_register`，当前等待范围看可信分流。 [任务 JSON](SIM_Migration_Tasks.json) · [统一 AI 提示词](SIM_Migration_Overview.md#ai-task-prompt)

<a id="target-reverse"></a>

### 从业务入口找到当前实现

在任务 JSON 中先读本卡的 `target_existing_files`，按相对部件的路径查 `target_reverse`。例如 `services/multisim/account/topology_metadata.cpp` 的 `definitions` 列出函数名和行号，`gn` 指向 MultiSIM 的 `BUILD.gn`。同名重载按行号核对签名。新增或移动函数后，按当前检出复查调用点、源码登记和下列路径。文件关联只用于导航，编辑范围以 `permitted_scope` 为准。只有声明的入口和未装入 Host 的源码仍需单独核实。

| 业务入口 | 当前实现与核对点 |
| --- | --- |
| 账户重载 | `SimTopologyService::AcceptAccountReload` 调用 [SimAccountRegistry::AcceptReload](../services/multisim/account/account_registry.cpp)。先核对完整快照，再经 `MergeLoadedRow` 合并字段，最后由 `RemoveUnloadedAccounts` 处理缺行。角色列经 `SimAccountRoleProtocol::AcceptReloadSet` 接纳。 |
| IMS 偏好 | [SaveImsSwitch](../services/multisim/infrastructure/compatibility/api/legacy_account_entry.cpp) 进入 [SaveImsPreference](../services/multisim/account/topology_metadata.cpp)。`UpdateMetadata` 经 `BeginMetadataWrite`、`StoreMetadata`、`SettleMetadataWrite` 结算。写确认只推进版本，查询仍走 Provider。 |
| Primary | [StartPrimarySwitch](../services/multisim/role_assignment/assignment_service.cpp) 复核目标、观察与计划。手动优先检查通过后，统一走 `AdmitTransitionWithRoleWriteSet`。由 `ExecutePreparedPrimarySwitch` 分发参数、专用命令或三阶段协议。模块有等待端口时选 `TrackedHost`，否则选 `DirectPrimaryUpdateOnly`。仅组件测试显式选 `ExistingBranches`。 |
| Card 与 Radio 回执 | [卡传输](../services/multisim/card/runtime/card_command_transport.cpp) 的 `Submit` 先登记再交接，由 `SettleHandoff` 处理早回。[Radio](../services/multisim/device/resource/resource_radio_runtime.cpp) 的 `AcceptDeviceResultLocked` 汇集普通与恢复投递，锁外统一走 `DeliverOwnerResults`。整轮恢复由 `SimAssignmentService::ForwardRadioProtocolRoundRecovery` 核对。 |
| 关闭 | [ObserveClose](../services/multisim/infrastructure/assembly/primary_host_lifecycle.cpp) 分开处理 `SealGates`、`PostOwnerSeal` 与 `ObserveRemainingWork`。先封新入口，原责任继续收尾。 |

<a id="account-tasks"></a>

## 账户、绑定、资料与 IMS 偏好

旧流程由 SimManager、MultiSimController 和 MultiSimMonitor 查询、建行、更新资料并重载。Target 由 Account 接纳 Binding、账户资料和逐字段持久化，通过 Card 观察识别卡和通过 Role Assignment 取得角色投影。重点覆盖稀疏身份、读写次序、原票恢复和换卡。

主要依据见[源码设计](reference_archive/architecture/SIM_Multisim_Source_Architecture_Detailed_Design.md#topology)和[测试入口](../services/multisim/test/README.md)。

| 任务与目标模块 | 业务功能 | 已有证据 | 剩余工作／验收结果 |
| --- | --- | --- | --- |
| <a id="p11-t01"></a>**P1.1-T01**<br>account | 按卡槽找账户，按账户找当前或历史位置 | 原分支已签收查询、拔卡换卡和在位判断的 Host 实现，两项[兼容场景](SIM_Test_Engineering_Developer_Guide.md#behavior-guardrail)通过双端对照。 | 按 LD-29 和 LD-33 复核默认标签、身份未读及恢复，补充验证记录。<br>验收时，换槽、重载或只剩历史记录时仍识别原账户，返回值和输出参数与约定一致。 [LD-29 验收场景](SIM_Architecture_Decision_Record_Batch_01.md#ld-29) |
| <a id="p11-t02"></a>**P1.1-T02**<br>account | 单独更新账户的一项资料 | 13 个不同 Host 用例通过，已登记 Both 对照。名称写入的存储和两份视图已逐步比较。 | 核对一次写入从数据库、缓存到回调的完整结果。<br>验收时，包括稀疏账户号在内，成功、失败和已产生的部分写入均与旧行为或批准裁决一致。 |
| <a id="p11-t03"></a>**P1.1-T03**<br>account | 发现卡后写库结果未知时，接续原来的开户请求 | 原请求恢复已有 15 个 Host 用例通过。 | 补测重复发现及同卡重新出现的情形。<br>验收时，原写入能被追溯，仅有效卡会话可建立一次绑定。 [LD-02 验收场景](SIM_Architecture_Decision_Record_Batch_01.md#ld-02) |
| <a id="p12-t01"></a>**P1.2-T01**<br>account/discovery | 插卡时识别账户，拔卡时显示空槽 | 已有 AF2 发现、旧来源拒绝和稀疏重绑样板。 | 刻画探测匹配、占位与可信失效。<br>验收时，同一时轨核对 Provider 行、持久身份、Binding 和空槽投影。 |
| <a id="p12-t02"></a>**P1.2-T02**<br>account/discovery | 重载当前及历史账户清单 | 已有 Current/Historical 和旧 Reload 样板。 | 固定两次读的部分效果和实时更新保护。<br>验收时，乱序读、切用户及并发更新保留正确成员、字段版本及角色。 |
| <a id="p13-t01"></a>**P1.3-T01**<br>account | 管理在位卡、历史账户及 eSIM 的标签资料 | 历史标签、CD-01、SIM023 Oracle 已有 Host 证据。 | 补占位、eSIM 库存与标签键。<br>验收时，历史和未知身份按 CD-01，产品资料写入及角色列均符合旧入口。 |
| <a id="p13-t02"></a>**P1.3-T02**<br>account | 为当前账户保存和读取 IMS 开关 | 无绑定与原账户写已有 Host 证据，SIM024 Oracle 通过。 | 联验真实 Provider 部分效果与调用者。Account 的 IMS 负责人决定是否接入或删除尚无生产调用的观测接口 `SimAccountRegistry::AcceptImsPreference`，现有写确认用 `ConfirmImsPreferenceWrite`。<br>验收时，无 Binding 按 CD-02 阻止访问，换卡前后的原写和返回归原请求。 |
| <a id="p14-t01"></a>**P1.4-T01**<br>account/number | 在初始化时选出要显示的本机号码 | 公开查询回退有 Host 与 Oracle 样板。 | 分别接续只读卡的初始化和公开查询三来源。<br>验收时，冲突、空值与读失败遵循各自入口规则。 |
| <a id="p14-t02"></a>**P1.4-T02**<br>account/number | 在后台把卡上号码写回账户资料 | 原目标、字段版本与 CD-03 已有 Host 样板。 | 补加载与并行写的交错及真实落库。<br>验收时，旧任务无后继账户写入，原卡和 Provider 部分效果可追溯。 |

<a id="card-tasks"></a>

## 卡状态、安全、EF 与 Records

旧 SimStateManager、SimStateHandle、FileController 和 Records 处理卡态、锁止、命令及卡文件回包。Target 复用 Card Session、SimLoadSession 和 Device 资格，将卡态观察交 Account。验证真实命令顺序、输出哨兵、原会话和相邻槽隔离。

主要依据见[源码设计](reference_archive/architecture/SIM_Multisim_Source_Architecture_Detailed_Design.md#runtime)和[测试入口](../services/multisim/test/README.md)。

| 任务与目标模块 | 业务功能 | 已有证据 | 剩余工作／验收结果 |
| --- | --- | --- | --- |
| <a id="p21-t01"></a>**P2.1-T01**<br>card/state | 告诉调用者卡是否在位、卡型及锁定原因 | 同 raw 换代、原请求凭据、输出去重和首步邻槽均通过独立复跑。 [最终独立复审](../services/multisim/test/docs/evidence/p2_1_t01_physical_card_state/T4-review.md#t4-rereview) 整卡未验收。 | 可信观察、公开查询和通知分别由 P2.1-T02、P6.3-T02、P6.4-T01 接续。<br>验收时，原生调用方、真实 eSIM/ATR 和产品载荷均有证据。 [LD-27 验收场景](SIM_Architecture_Decision_Record_Batch_01.md#ld-27) |
| <a id="p21-t02"></a>**P2.1-T02**<br>card/state | 拔卡或重新映射槽位时撤销正确的绑定 | 可复用双槽、同 raw 换代、来源序号及原 Session 负控。 | 合成 D3+D4 的双槽快照、映射失效、原位清理和晚回。接线须验证可信设备与映射来源。<br>验收时，通知序列、两槽全量字段、载荷和可信失效效果能逐步核对。 |
| <a id="p23-t01"></a>**P2.3-T01**<br>card/security | 保留 PIN2、PUK2 解锁、改码与锁状态查询 | 已有 PIN2/PUK2 和锁查询的旧调用链。 | 刻画 PIN2/PUK2、改码及 PIN/FDN 响应。<br>验收时，错误、剩余次数、无账户和公开态零变更符合旧入口。 |
| <a id="p23-t02"></a>**P2.3-T02**<br>card/security | 处理网络个性化锁、卡认证及卡输入输出 | 已有个性化锁、认证和 SIM IO 旧调用链。 | 固定 raw 枚举、AID、请求关联与包装。<br>验收时，状态字、载荷和返回独立且与原协议相符。 |
| <a id="p24-t01"></a>**P2.4-T01**<br>card/records/codec | 把卡上的名称和电话号码字节还原成文字或号码 | CPHS、GSM7、UCS、号码 BCD 解码与号码编码在原分支已完成 Target Host 实现，三项 Both [兼容场景](SIM_Test_Engineering_Developer_Guide.md#behavior-guardrail)零差异与四项变异检验通过并完成独立 T4 复审（`CARD_CODEC_HOST_PASS; PRODUCT_NOT_RUN`）；整卡未验收。 | 按 LD-34 复核短 0x80 和非法 UTF-16 的返回值。产品原生编译/链接与平台差异由 P7.3 承接；后续自审 `codec_compatibility_test.cpp` 共享改动并按计划补齐 Target 侧变异项。<br>验收时，对已定义输入逐字节比较，四类危险输入仅在 Target 做安全测试。保留填充、转义和半字节行为。 [LD-34 验收场景](SIM_Architecture_Decision_Record_Batch_01.md#ld-34) |
| <a id="p24-t02"></a>**P2.4-T02**<br>card/records/codec | 解析卡内的网络标识和带长度的结构化数据 | PLMN/TLV 已完成 Target Host 实现并通过 `SIM-CODEC-PLMN-TLV-DECODE` Both 零差异与变异检验；ASN.1 坏节点/部分可读/构建上限已补 Legacy 刻画用例（公共 `utils/codec` 维持原归属），已完成独立 T4 复审（`CARD_CODEC_HOST_PASS; PRODUCT_NOT_RUN`）；整卡未验收。 | 合入主线时自审共享测试文件改动并跟进 Target 侧变异补充，产品原生编译/平台差异由 P7.3 承接。<br>验收时，解析输出和部分结果符合旧行为，共用解析库保持原归属。 |
| <a id="p25-t01"></a>**P2.5-T01**<br>card/records/files | 按卡类型和应用选择文件，读取透明卡文件 | ICCID、GID1、IMSI 透明 EF 读取已实现；卡型/AID 选择未实现。 可用固定卡型/AID 准备路径和状态字用例。 [核对](#implementation-audit-20261213) | 接入文件路径、读取长度和响应。<br>验收时，同一文件编号在不同卡应用中定位正确，状态字及顺序一致。 [LD-17 验收场景](SIM_Architecture_Decision_Record_Batch_01.md#ld-17) <br>[LD-11](SIM_Identity_and_Data_Decisions.md) 对外 IMPI 保持空串，IMPI 不覆盖 IMSI，外部差异另审。 |
| <a id="p25-t02"></a>**P2.5-T02**<br>card/records/files | 按记录号读写卡上的定长记录 | 无线性 EF 实现，是 ADN 链路（P2.5-T02 → P2.6-T01 → P4.1）的起点。 可准备记录边界、阶段失败及原请求负控。 [核对](#implementation-audit-20261213) | 接入逐阶段读写和结果交付。<br>验收时，首尾记录、越界和中途停止均只影响原操作。 |
| <a id="p26-t01"></a>**P2.6-T01**<br>card/records | 在卡就绪、锁定或刷新时重新加载卡资料 | 加载轮次与单字段 Refresh 隔离已实现；READY/锁定整轮加载未实现。 [核对](#implementation-audit-20261213) | 区分整卡和局部加载，按请求序号筛选晚回包。<br>验收时，序号边界、回绕及邻卡并发时，只更新本轮对应字段。 |
| <a id="p26-t02"></a>**P2.6-T02**<br>card/records | 从无线设备读取用户身份码 IMSI | EF IMSI 读取与刷新隔离已实现；RIL 重取未实现。 [核对](#implementation-audit-20261213) | 接入空结果的延迟重取和成功后的发布。<br>验收时，收到有效身份后才按原顺序更新和通知。 |
| <a id="p26-t03"></a>**P2.6-T03**<br>card/records | 读写语音邮箱、未读留言和呼叫转移标志 | 未登记。 | 接入不同卡文件的回退与分段写入。<br>验收时，部分写失败后，卡上数据和缓存分别反映原有结果。 |
| <a id="p26-t04"></a>**P2.6-T04**<br>card/records | 提供运营商的长名、短名和网络名称记录 | 未登记。 | 让卡资料读取流程消费已有名称解码结果。<br>验收时，名称选择及网络记录次序正确，最终展示仍交搜网侧决定。 [LD-34 验收场景](SIM_Architecture_Decision_Record_Batch_01.md#ld-34) |
| <a id="p27-t01"></a>**P2.7-T01**<br>card/runtime | 让原卡运行入口的调用方逐个改用所属模块 | [SimCardRuntime](../services/multisim/card/runtime/card_runtime.h) 同时持有会话注册表、加载代次存储和 Radio 引用。Card 迁移时复核职责及借用期。 | 迁走仍在使用旧接口的消费者。<br>验收时，源码、构建、产物和实际调用均证明无引用后才移除旧接口。 |

<a id="device-tasks"></a>

## 设备资源与 Radio

旧 RadioProtocolController 等执行两槽协议，也各自等待回包。Target Device 通过 SimResourceBarrier 按真实物理域和成员组发令并确认结束。验证原路由、组原子准入、早晚回、隔离及复用；业务层负责其原业务重试。

主要依据见[源码设计](reference_archive/architecture/SIM_Multisim_Source_Architecture_Detailed_Design.md#af1-barrier)和[测试入口](../services/multisim/test/README.md)。

| 任务与目标模块 | 业务功能 | 已有证据 | 剩余工作／验收结果 |
| --- | --- | --- | --- |
| <a id="p22-t01"></a>**P2.2-T01**<br>device/resource | 让多个槽安全申请同一组硬件资源 | 共享域与组准入有 Host 证据。 | 确认真实共享物理域和设备路由。<br>验收时，同组准入以实际 RIL/HDI 拓扑为依据。 |
| <a id="p22-t02"></a>**P2.2-T02**<br>device/resource | 判断一次设备操作何时可以让出资源 | 隔离、超时与 Drain 有 Host 证据。 | 最终复用结论依赖 T01 真实物理域。<br>验收时，等待退出、回包与真实硬件结束各有同一原请求的凭据。 |
| <a id="p34-t01"></a>**P3.4-T01**<br>device/radio | 为一次无线协议切换固定真正参与的设备成员 | Host 已按成员记录请求、路由和会话；厂商私有端口未开始。 [核对](#implementation-audit-20261213) | 按原生协议保存各成员、路由和会话。<br>验收时，记录的成员数与协议一致，后续回包能找到原成员。 |
| <a id="p34-t02"></a>**P3.4-T02**<br>device/radio | 把换卡命令交给无线设备并接回应答 | 锁外交接、早回/晚回、部分提交和排空已有 Host 实现。 [核对](#implementation-audit-20261213) | 用真实 RIL/HDI 核对交接、设备结束和资源复用。<br>验收时，完成和终止均归原请求，设备命令只执行一次。 |

<a id="primary-tasks"></a>

## 账户激活与主卡

旧 MultiSimController 协调激活、角色字段、Primary 和厂商协议。Target Account 接纳激活事实，Role Assignment 管理写集和主卡步骤，Device 按请求执行。验证部分成功、外部通知顺序、恢复与唯一重试。另见[主卡源码路径](#primary-source)。

主要依据见[源码设计](reference_archive/architecture/SIM_Multisim_Source_Architecture_Detailed_Design.md#primary)和[测试入口](../services/multisim/test/README.md)。

| 任务与目标模块 | 业务功能 | 已有证据 | 剩余工作／验收结果 |
| --- | --- | --- | --- |
| <a id="p31-t01"></a>**P3.1-T01**<br>account/activation | 允许普通或强制激活账户 | Topology 已接纳激活进度与投影，Device 已有容量准入和资源屏障。SetActiveSim 业务入口仍缺失。 [核对](#implementation-audit-20261213) | 接入激活资格、设备操作和账户状态更新。<br>验收时，旧返回值、设备效果和持久化分别可验，强制激活不产生额外写入。 |
| <a id="p31-t02"></a>**P3.1-T02**<br>account/activation | 在卫星或厂商路径上激活卡并处理失败 | 未登记。 | 接续真实扩展入口和失败恢复。<br>验收时，设备尚未结束时保持原责任，恢复只执行一次。 |
| <a id="p32-t01"></a>**P3.2-T01**<br>role_assignment | 在账户建档、重载和改默认卡时写对角色字段 | 逐键写集、Reload 角色列及并发冲突顺序已有 Host 实现与用例。 [核对](#implementation-audit-20261213) | 在真实 Provider 上复核初始角色值与写入顺序。<br>验收时，并发设置语音、短信和数据角色时，更新正确列并保持原冲突顺序。 |
| <a id="p32-t02"></a>**P3.2-T02**<br>role_assignment | 协调 Core 和 eSIM 对同一偏好的修改 | Core/CMI 偏好写入已实现；eSIM 偏好入口尚无 Target 实现。 [核对](#implementation-audit-20261213) | 关联原写入和晚到的回执。<br>验收时，旧回执不覆盖新意图，消费者在通知前能读到对应角色。 |
| <a id="p33-t01"></a>**P3.3-T01**<br>role_assignment/primary | 在多阶段换主卡时交付正确的结果 | C0/B/C1 分支、恢复与旧轮隔离已实现，真实 Core 入口 Both/Oracle 0 差异。 [核对](#implementation-audit-20261213) | 在真实设备上验证 B/C1 部分成功及恢复。<br>验收时，阶段顺序和返回值一致，旧回包不能完成新一轮切换。 |
| <a id="p33-t02"></a>**P3.3-T02**<br>role_assignment/primary | 按双卡模式和厂商策略切换主卡 | 仅有厂商路由与免重启分支的纯决策；路由执行未实现。 [核对](#implementation-audit-20261213) | 接入产品实际槽位拓扑、失败恢复及重试条件。<br>验收时，设备稳定、参数恢复和通知分别核实。 |

<a id="role-tasks"></a>

## 默认语音、短信与数据角色

旧 MultiSimController 解析默认角色并写 Provider 或参数，再刷新缓存和通知。Target 由 Role Assignment 决定分配，按 Account 提供的身份资格写入。验证清除值、恢复、通知及写后失败。

主要依据见[源码设计](reference_archive/architecture/SIM_Multisim_Source_Architecture_Detailed_Design.md#assignment)和[测试入口](../services/multisim/test/README.md)。

| 任务与目标模块 | 业务功能 | 已有证据 | 剩余工作／验收结果 |
| --- | --- | --- | --- |
| <a id="p35-t01"></a>**P3.5-T01**<br>role_assignment | 清除默认语音卡、短信卡并按条件回退 | 清除、回退和 Provider 前置拒绝已实现，CMI 默认角色 Oracle 仅保留 CD-ROLE-02。 [核对](#implementation-audit-20261213) | 联验产品无选卡及 Provider 写失败分支。<br>验收时，清除后读回的角色、旧返回和可见效果一致。 |
| <a id="p35-t02"></a>**P3.5-T02**<br>role_assignment | 在启动或恢复时还原默认移动数据卡 | Data 参数初始化、Primary 联动和回切广播已实现。 [核对](#implementation-audit-20261213) | 衔接系统参数、有效账户和角色通知。<br>验收时，按原顺序恢复，最终数据角色与广播相符。 <br>[LD-05](SIM_Identity_and_Data_Decisions.md) Host 空槽不发订阅广播，产品联验通过前禁止切写权。 |

<a id="card-app-tasks"></a>

## 卡内电话簿、短信与 STK

旧电话簿、卡内短信和 STK 管理器各自转交卡文件或设备操作。Target 由 Card 承接，复用已核实的 PIN2、EF、加载轮次及事件边界。测试类型、索引、容量、部分写与换卡。

主要依据见[源码设计](reference_archive/architecture/SIM_Multisim_Source_Architecture_Detailed_Design.md#runtime)和[测试入口](../services/multisim/test/README.md)。

| 任务与目标模块 | 业务功能 | 已有证据 | 剩余工作／验收结果 |
| --- | --- | --- | --- |
| <a id="p41-t01"></a>**P4.1-T01**<br>card/phonebook | 读取和修改卡内普通及固定拨号电话簿 | 未实现。Primary C1 后的电话簿缓存预热差距归此任务。 [核对](#implementation-audit-20261213) | 接入按索引操作、容量检查和 PIN2 权限。<br>验收时，首尾记录、错误密码和满卡时返回正确。 |
| <a id="p41-t02"></a>**P4.1-T02**<br>card/phonebook | 把联系人附加号码等资料写入多个卡文件 | 未实现。 [核对](#implementation-audit-20261213) | 关联各步读取、合并和写入。<br>验收时，中途失败、再次调用时已写字段仍按原语义可见。 |
| <a id="p42-t01"></a>**P4.2-T01**<br>card/sms_storage | 读取卡内短信并报告剩余容量 | 未登记。 | 接入不同卡型的记录读取和空记录处理。<br>验收时，空卡、错误索引及可用容量均与旧读数相符。 |
| <a id="p42-t02"></a>**P4.2-T02**<br>card/sms_storage | 在卡上新增、修改和删除短信 | 未登记。 | 接入记录变更、满卡和异步失败处理。<br>验收时，操作返回值与随后从卡上读回的内容一致。 |
| <a id="p43-t01"></a>**P4.3-T01**<br>card/stk | 把工具包命令、用户响应和呼叫确认发给卡 | 可取证 STK/EXT 参数、返回与设备顺序。 | 接入 STK 与厂商转发的既有分支。<br>验收时，目标卡、失败返回和设备收发顺序正确。 |
| <a id="p43-t02"></a>**P4.3-T02**<br>card/stk | 交付卡主动发起的工具包事件及会话结束通知 | 可准备事件对应会话、注销和晚回用例。 | 接续订阅、注销及事件输出。<br>验收时，换卡或事件迟到时，STK 和厂商收到原约定的输出。 |

<a id="carrier-tasks"></a>

## 运营商配置、IMS 能力与权限

旧配置缓存、OpKey 匹配、卡观察和 ARA-M 分散在配置、Records 和权限入口。Target Card 管卡侧观察和协议，Account 接纳账户资料，外部 Provider 和数据连接保持原责任。验证规则顺序、权限来源、重连与写权。

主要依据见[源码设计](reference_archive/architecture/SIM_Multisim_Source_Architecture_Detailed_Design.md#migration)和[测试入口](../services/multisim/test/README.md)。

| 任务与目标模块 | 业务功能 | 已有证据 | 剩余工作／验收结果 |
| --- | --- | --- | --- |
| <a id="p44-t01"></a>**P4.4-T01**<br>card/carrier/config | 加载运营商配置并在数据服务恢复后重试 APN 初始化 | 未登记。 | 接入缓存缺失、断连及重试流程。<br>验收时，对应用户的配置正确，由原责任方重试。 |
| <a id="p44-t02"></a>**P4.4-T02**<br>card/carrier/config | 把芯片支持的 IMS 能力提供给运营商配置 | 未登记。 | 接入芯片能力观察。<br>验收时，重启和重复触发时能力与用户 IMS 偏好各自正确。 |
| <a id="p45-t01"></a>**P4.5-T01**<br>card/carrier/matching | 根据卡和网络资料选出运营商配置键 | 未登记。 | 接入规则优先级、缺字段和未匹配分支。<br>验收时，不同身份与网络标识组合返回原配置键或默认值。 |
| <a id="p45-t02"></a>**P4.5-T02**<br>card/carrier/matching | 把卡上读到的运营商信息送到账户模块 | 未登记。 | 为观察保留来源与代次，由账户模块接纳落库。<br>验收时，切用户或换卡后，旧观察不会覆盖新账户。 |
| <a id="p46-t01"></a>**P4.6-T01**<br>card/carrier/privilege | 判断调用应用是否具备卡授予的运营商权限 | 未登记。 | 解析卡上授权规则并匹配调用者证书。<br>验收时，规则损坏、为空或证书不匹配时，权限输出符合旧入口。 |
| <a id="p46-t02"></a>**P4.6-T02**<br>card/carrier/privilege | 管理读取卡上授权规则的通道及订阅 | 未登记。 | 接入换卡、失败关闭和重复进入。<br>验收时，真实设备结束后方可复用通道，旧订阅得到清理。 |

<a id="esim-tasks"></a>

## eSIM 卡侧与 vSIM/外仓协作

旧 EsimManager 和 EsimFile 承接卡操作，客户端连接既有 eSIM SA。Target Card 负责卡协议、通道、Profile 和库存，Account 接纳 Binding，Role Assignment 管偏好。高层 66250、vSIM、厂商和通信共享按原外仓契约接续。验证资源结束、双返回和外部回包。

主要依据见[源码设计](reference_archive/architecture/SIM_Multisim_Source_Architecture_Detailed_Design.md#runtime)和[测试入口](../services/multisim/test/README.md)。

| 任务与目标模块 | 业务功能 | 已有证据 | 剩余工作／验收结果 |
| --- | --- | --- | --- |
| <a id="p51-t01"></a>**P5.1-T01**<br>card/esim/channel | 为 eSIM 应用打开逻辑通道或复用同一应用的通道 | 未登记。 | 处理开通失败、超时后成功及原清理。<br>验收时，失败能结束等待，返回的通道可用性单独核实。 |
| <a id="p51-t02"></a>**P5.1-T02**<br>card/esim/channel | 通过 eSIM 通道分片发送命令并关闭通道 | 未登记。 | 接入分片、共享资源和迟到关闭。<br>验收时，失败、重复停止和晚关闭都只结清原通道。 |
| <a id="p52-t01"></a>**P5.2-T01**<br>card/esim/profile | 读取 eSIM 卡号、配置清单、端口及通知 | 未登记。 | 接入普通和低优先级查询。<br>验收时，空清单或切换端口时，查询与实际读回相符。 |
| <a id="p52-t02"></a>**P5.2-T02**<br>card/esim/profile | 切换、停用、删除或重命名 eSIM 配置 | 未登记。 | 接入配置变更、取消、地址和重置后的恢复。<br>验收时，两槽恢复键、外层返回及卡侧结果各自正确。 |
| <a id="p53-t01"></a>**P5.3-T01**<br>card/esim/provisioning | 让 eSIM 完成服务端认证及下载前的卡侧准备 | 未登记。 | 接入卡侧请求和错误映射。<br>验收时，结果归原下载请求，敏感载荷不进入诊断。 <br>[LD-15](SIM_Identity_and_Data_Decisions.md) 产品显式映射 eUICC 与 IMEI，缺失或歧义时禁止猜槽发起认证。 |
| <a id="p53-t02"></a>**P5.3-T02**<br>card/esim/provisioning | 把已绑定的配置包分片送入卡内安装 | 未登记。 | 接入包解析和安装步骤。<br>验收时，中断、过期结果和完成回执可追踪，高层任务由原服务驱动。 |
| <a id="p54-t01"></a>**P5.4-T01**<br>card/esim | 向上层报告 eSIM 卡操作结果及配置变更 | 未登记。 | 接入本地双返回和配置事件。<br>验收时，上层返回与实际卡侧效果各自可查，关闭后迟到通知按约定处理。 [LD-18 验收场景](SIM_Architecture_Decision_Record_Batch_01.md#ld-18) |
| <a id="p54-t02"></a>**P5.4-T02**<br>card/esim | 让本地卡操作与外部 eSIM、虚拟卡及厂商服务配合 | 未登记。 | 联验外部触发、通信共享和回包。<br>验收时，真实服务仍负责原任务，外部返回得到对应处理。 |

<a id="integration-tasks"></a>

## 生命周期、异步机制与公开兼容

旧 Core 装配共享 RIL 和 SIM，Manager、Stub、Monitor 继续承担权限、旧输出和关闭。Target Infrastructure 提供兼容、装配及请求技术机制，各事实仍由对应 Owner 接纳。Host 先校验正式对象图，产品另验启动、IPC、ABI、重连、Stop/Drain。

主要依据见[源码设计](reference_archive/architecture/SIM_Multisim_Source_Architecture_Detailed_Design.md#assembly)和[测试入口](../services/multisim/test/README.md)。

| 任务与目标模块 | 业务功能 | 已有证据 | 剩余工作／验收结果 |
| --- | --- | --- | --- |
| <a id="p61-t01"></a>**P6.1-T01**<br>infrastructure/assembly | 在服务启动时按原顺序发布 SIM 能力和额外卡槽 | 未登记。 | 在产品环境接入部分就绪和启动中断路径。<br>验收时，无线、SIM、搜网的发布次序和调用方可见性符合原入口。 |
| <a id="p61-t02"></a>**P6.1-T02**<br>infrastructure/assembly | 安全停止 SIM 服务并在同一进程中重建 | 未登记。 | 验证已接纳工作、回调和共享设备资源的排空。<br>验收时，重建后旧回调不能写入新对象，共享宿主资源按归属释放。 |
| <a id="p62-t01"></a>**P6.2-T01**<br>infrastructure/assembly/exports | 让不同产品配置正确构建和加载 SIM 库 | P6.2-T01-A 已建立独立 GN、Host SO 和跨 SO 门禁。 [专项证据](../services/multisim/test/docs/evidence/p6_2_t01_a_shared_library/README.md) | 核对条件源文件、导出符号及实际链接。<br>验收时，开关 eSIM/vSIM 后原生构造、销毁和 ABI/CFI 均通过验证。 |
| <a id="p63-t01"></a>**P6.3-T01**<br>infrastructure/compatibility/api（许可改动限测试） | 按调用者权限报告可见卡槽数量 | 可见槽数已有双后端对照。 | 沿用只读样板，补默认值、厂商输入和真实调用者验证。<br>验收时，三槽授权切换正确，其余原始槽数按约定返回。 |
| <a id="p63-t02"></a>**P6.3-T02**<br>infrastructure/compatibility/api | 从真实跨进程、应用和厂商入口访问迁移后的能力 | 可先固定 Legacy 四项查询的返回/out、权限和入口行为。 | 接续 Card 到公开返回/out 的适配，实测同 raw 换卡时 Legacy 槽缓存 NOT_READY 与 Target 新代 LOCKED 的公开表现，按既有兼容流程处理差异。<br>验收时，各真实入口输出符合原接口，恢复网络设置仍由原业务负责。 |
| <a id="p64-t01"></a>**P6.4-T01**<br>infrastructure/compatibility/events | 向已订阅的调用方发通知并清理失联回调 | Watcher、注销、晚回及已验证的 Card 换代输出意图可作 Host 样板。状态补发、账户回调和 Stop 后不通知已有 Legacy 基线。 | 共用双槽时轨，验证真实通知接线与产品死亡、重连。<br>验收时，六类输出逐次对齐次数、载荷、偏序及卡态快照。 |
| <a id="p64-t02"></a>**P6.4-T02**<br>infrastructure/compatibility/events | 在切换用户或数据服务重连时恢复 SIM 资料 | 未登记。 | 接续真实用户、数据地址和诊断路径。<br>验收时，用户、地址、恢复结果与脱敏诊断可核验。 |
| <a id="p65-t01"></a>**P6.5-T01**<br>infrastructure/request | 在异步调用中区分调用者等待结束与设备真正结束 | 队列拒绝、已接纳请求与原回执已有 Host 证据。 | 补原生等待时间单位、消息交付和设备结束的证据。<br>验收时，超时、重复回包或停止时效果只归原请求。 |
| <a id="p66-t01"></a>**P6.6-T01**<br>infrastructure | 使内部账户和槽位标识安全经过旧接口 | 未登记。 | 核对身份类型及库的实际使用方。<br>验收时，稀疏账户号和负槽位按原约定处理，内部类型不泄露到外部 ABI。 |

<a id="product-tasks"></a>

## 产品验收与生产切换

Legacy 按 WU 保留现行写入、执行及重试。由各业务 Owner 和 Infra 按既有产品门禁联验。先取得 P7.3 的预切换证据，再按授权由 P7.2 逐 WU 试切、复验并记录回退，最后才进入 P7.4。

主要依据见[源码设计](reference_archive/architecture/SIM_Multisim_Source_Architecture_Detailed_Design.md#migration)和[测试入口](../services/multisim/test/README.md)。

| 任务与目标模块 | 业务功能 | 已有证据 | 剩余工作／验收结果 |
| --- | --- | --- | --- |
| <a id="p71"></a>**P7.1**<br>基础设施／产品装配 | 查清每种产品配置实际启用哪些 SIM 能力 | 未登记。 | 双向核对源文件、产物和入口，确认 SIM-062 支持态。<br>验收时，每项有配置依据，待定能力取得负责人裁决。 |
| <a id="p72"></a>**P7.2**<br>各业务模块 | 逐项把生产状态的写入、执行及重试交给新实现 | 未登记。 | 按授权试切每个写权单元并演练回退。<br>验收时，启动、常态、失败、重启及回退期间均只有一个写者。 |
| <a id="p73"></a>**P7.3**<br>各业务模块 | 用真实产品组合验收待切换的候选版本 | 未登记。 | 对照原生接口、数据服务、无线设备及外仓行为。<br>验收时，配置、设备联验结果与每个写权单元的证据齐备。 |
| <a id="p74"></a>**P7.4**<br>基础设施／产品装配 | 在替代完成后退出旧生产入口并清理构建和文档 | 未登记。 | 复核所有配置和消费者，再验证发布及升级回退。<br>验收时，各产品的生产链接中已无应退出的旧业务，回退验证通过。 |

<a id="implementation-audit-20261213"></a>

## 实现核对（2026-12-13）

本节按代码提交 `89f463198` 的源码符号和真实 GTest ID，把任务登记与已有实现对齐。JSON 的 `implementation_audit` 记录范围，逐任务结论写在 `stage_status.T3` 和 `claim_notes`。

| 结论 | 任务 | 依据 |
| --- | --- | --- |
| Host 已实现，产品证据待补 | P3.2-T01、P3.3-T01、P3.4-T02、P3.5-T01、P3.5-T02 | `SimAssignmentService` 写集、Primary C0/B/C1、`SimResourceRadioRuntime` 交接；`TargetPrimaryB.*`、`AF2Primary.*`、`AF2VoiceSms.*`、`AF2Data.*`、`DefaultRoleReplacement.*`、`PrimaryReplacement.*`；Both/Oracle `SIM-CORE-PRIMARY-*`、`SIM-CMI-*` |
| 部分实现 | P3.1-T01、P3.2-T02、P3.3-T02、P3.4-T01、P2.5-T01、P2.6-T01、P2.6-T02 | 已实现与剩余范围见各任务 `claim_notes` |
| 未实现 | P2.5-T02、P4.1-T01、P4.1-T02 | Target 无线性 EF 和电话簿；`IccDiallingNumbersManager` 只是借用的 Legacy Owner |
| 已有登记，未改 | P1.1、P1.3-T02（IMS）、P2.1-T01（卡状态） | 现有阶段记录与代码一致 |

这些 Host 实现来自 AF-2 样板及 Linux 替换专项，早于部分前置任务的收口，标为 `HOST_IMPLEMENTED_AHEAD_OF_PREDECESSOR`。依赖边未删除：前置补齐 Store、Reload 或设备事实后，须复核本任务用例。ADN 仍归 Card，链路为 P2.5-T02 → P2.6-T01 → P4.1；Primary C1 后电话簿缓存预热的差距归 P4.1-T01。CD-ROLE-02 和 WU-01～WU-09 写权不变。

<a id="business-entry"></a>

## 业务入口开发模板

先判断改动属于哪一类，再只改该类需要的文件。不是每个业务增量都要改 `SimServiceModule`、`SimModule`、Factory 和 Manager 适配器四处。

| 改动类型 | 典型场景 | 需要修改 | 不应修改 |
| --- | --- | --- | --- |
| 新增内部业务能力 | Card 增加一类 EF、Records 字段或解码；Account 增加一项资料字段 | Owner 目录下的源码、头文件、`BUILD.gn` 所在 source_set、`sim_target_sources.gni`（`target_sources.py --update` 生成）、对应测试 | 任何 Assembly 和 SO 文件 |
| 扩展已有业务接口 | 已有入口新增一个分支、错误码映射或参数取值 | Owner 实现；兼容映射在 `infrastructure/compatibility/api/` 的 `SimLegacyFacade` | `SimServiceModule` 签名 |
| 新增跨 SO 私有入口 | Core/CMI 新调用一项尚未迁移的 `ISimManager` 方法 | `exports/sim_service_module.h` 增纯虚方法，`sim_service_module.cpp` 的 `SimServiceModuleBoundary` 转发，`sim_module.h`/`sim_module_factory.cpp` 增一个准入后委托的 `SimModule` 方法，Host Manager 适配器转发 | 不在 Factory/`SimModule` 写业务判断；不改 `CreateSimServiceModule` 及导出符号 |
| 修改公开 API | `ISimManager` 虚表、IPC/IDL、广播、`interfaces/` | 本轮及普通任务均不允许，须单独授权 | — |

### 文件职责

| 位置 | 允许 | 禁止 |
| --- | --- | --- |
| `exports/sim_service_module.h`、`sim_service_module.cpp` | 私有接口声明及一行转发 | 业务判断、缓存、第二对象图 |
| `SimModule`（`sim_module.h`、`sim_module_factory.cpp`） | 创建与注入 Owner；调用准入（见[准入方式](#module-admission)）、调用租约、Stop/Drain；把 Card/Topology 查询以谓词或端口传给兼容层 | 资格判断、状态转换、角色选择、持久化顺序、失败补偿 |
| `SimLegacyFacade`（`infrastructure/compatibility/api/`） | 按 Legacy 顺序做权限、参数、卡/Binding 前置检查及错误码映射，经 `role_assignment/legacy_entry.h`、`account/legacy_entry.h` 的转发函数交给 Owner | 保存业务状态、重试或调度 |
| 业务 Owner（`account/`、`role_assignment/`、`card/`、`device/`） | 业务规则、唯一写权、Request/Completion、设备提交和回执 | 依赖 Assembly 或其他 Owner 的具体实现 |
| Manager 适配器 | 当前只有 Linux Host 版本 `test/cases/internal/replacement/target_ims_replacement_host.cpp` 的 `TargetImsManager`，逐方法转发到 `SimServiceModule` | 业务判断；正式生产适配器尚未建设，归产品集成任务 |

### 三类入口样板

| 项目 | 查询类：IMS 开关 | 同步写入类：CMI 默认角色 | 异步操作类：手动 Primary |
| --- | --- | --- | --- |
| 适用场景 | 只读一个 Owner 的事实并返回 out 参数 | 一次调用内完成准入、Owner 写入、持久化和通知 | 需要请求身份、设备执行、回执、超时和 Stop/Drain |
| Legacy 入口 | `frameworks/native/src/core_manager_inner.cpp` 的 `CoreManagerInner::QueryImsSwitch` → `SimManager::QueryImsSwitch` | `CoreManagerInner::SetDefaultVoiceSlotId` 等 → `SimManager` → `MultiSimController` | `CoreServiceSim::SetPrimarySlotId` → `SimManager::SetPrimarySlotId` → `MultiSimController::SetPrimarySlotId` |
| Target Owner | Account：`SimTopologyService` | Role Assignment：`SimAssignmentService::SetDefaultRole` | Role Assignment：`SimAssignmentService::StartPrimarySwitch`；Device：`SimResourceRadioRuntime::SwitchPrimaryRadio` |
| SO 私有接口 | `SimServiceModule::QueryImsSwitch` | `SimServiceModule::SetManagerDefaultRole` | `SimServiceModule::SetManualManagerPrimarySlotId` |
| `SimModule` | `QueryImsSwitch`：`AdmitLegacyEntry` 后委托 `SimLegacyFacade::QueryImsSwitch` | `SetManagerDefaultRole`：准入和端口可用性检查后委托 `SimLegacyFacade::SetManagerDefaultRole` | `SetManualManagerPrimarySlotId` → `RunPrimarySlotSwitch`：`AdmitPrimaryCall`（单帧、手动优先、Stop）后委托 `SimLegacyFacade::SetPrimarySlotId` |
| Factory | 不改 | 不改 | 只有新增 Owner 或端口时在 `CreateCoreSimModule` 注入 |
| Request/Completion | 不需要 | `SimLegacyCompletion::RetainRoleWaiter` + `SimSynchronousCompletionRoute` | `SimRuntimeOperationStore` 的 request/step/attempt；`SimResourceBarrier` 资源准入；结果经 `AcceptRadioStep` 回到原请求 |
| 测试 | Target：`AF2ImsPreference.*`；真实入口：`ImsReplacement.QueryThroughCoreManagerInner` | `DefaultRoleReplacement.*` | `PrimaryReplacement.*ThroughCore`；对象图：`sim_module_integration_test.cpp` 的 `AF2Primary.*` |
| Oracle | `SIM024-CMI-IMS-REPLACEMENT` | `SIM-CMI-DEFAULT-ROLE-REPLACEMENT` 等 `SIM-CMI-*` | `SIM-CORE-PRIMARY-*` |
| 需定向评审的公共文件 | 新增 SO 方法时的 `exports/sim_service_module.h` | 同左；`role_assignment/legacy_entry.h` 新转发函数 | 同左；`AdmitPrimaryCall` 准入顺序 |

Card/EF 等内部异步能力（如 `SimEfRecordsRuntime::Load`/`Refresh`）复用 `SimLoadSession` 和 `SimCardCommandTransport`，不新增 SO 入口，按“新增内部业务能力”处理。

<a id="module-admission"></a>

### `SimModule` 方法的准入方式

公有方法先取得调用租约，再委托 Owner 或兼容层。取不到租约就返回拒绝结果，不再做别的事。不取租约的只有两类：`const` 方法（复制绑定、账户、回执、资源状态和容量，如 `FindBinding`、`ReadAccount`、`ReadCloseReceipt`），由调用方持有模块句柄保证存活；以及 `StopAcceptingAndDrain`。按调用的性质选择准入函数，不要在方法里重写端口判断：

| 调用性质 | 准入函数 | 未准入时的结果 |
| --- | --- | --- |
| 带错误码的 Legacy/Manager 入口 | `AdmitLegacyEntry` | `LegacyEntryUnavailable()` |
| 新的 EF 加载、刷新和读取 | `AdmitEfEntry` | 空值或 `false` |
| 其他新请求和观察 | `AdmitModuleCall(NEW_REQUEST)` | 空值或 `false` |
| 卡命令的回执 | `AcceptCardEvidence`（同时核对请求 Owner） | `false` |
| 等待 Modem 的 Primary 回执、超时和投递 | `AdmitRadioCompletion` | `false` |
| 其他原操作的回执和对账，以及拔卡通知 `InvalidateVerifiedCard`，Stop 之后仍须能进入 | `AdmitModuleCall(EXISTING_OPERATION_COMPLETION)` | `false` |
| 启动 Primary 切换或对账其参数 | `AdmitPrimaryCall`，同一时刻只有一个 | 带错误码的入口用 `LegacyEntryUnavailable()`，其余为空值或 `false` |

调用者、权限和宿主支持的槽位范围在 `SimLegacyFacade` 检查：先 `CheckCaller`，有回调的入口用 `CheckCallbackEntry`。槽目录成员检查通常也在兼容层，`SimModule` 只保留三处：号码任务（执行时）、PIN 入口（排队前）和 `HasManagerSimCard`。

### 实施步骤

1. 确认该任务的 T3 是“可以开始”或“部分可以开始”（[准入条件](SIM_Claimable_Tasks.md#stages)）。其他状态不改 Target 生产代码。再读 `claim_notes` 的“已实现／剩余”，只做剩余范围，不重复开发。
2. 从 Legacy 入口读到真实写入点，确定唯一 Owner，再按上表选择改动类型。
3. 在 Owner 中实现。新增文件登记到对应 source_set 和 `sim_target_sources.gni`，不改 `SOURCE_GROUPS`；新文件只能放进已有 source_set。
4. 补 Target 用例和流程块（`SIM_TEST_FLOW_BEGIN`），重新生成 `test_flow_catalog.py`；有 Legacy 对照时登记 Both/Oracle。
5. 运行精确用例、`test.py debug` 断点（见[跨 SO 调试](SIM_Test_Engineering_Developer_Guide.md#cross-so-debug)）、`test.py architecture` 和 `test.py integrity`。
6. 修改了共享文件时，在提交说明中写明影响面，并请维护角色和跨 Owner 评审角色评审。责任表见[共享文件责任](SIM_Claimable_Tasks.md#shared-files)。
7. 合并或变基时，生成文件常因多人在同一有序列表中追加而冲突：`services/multisim/test/cases/sources.gni`、`sim_target_sources.gni`、`services/multisim/test/docs/Test_Flow_Traceability.md`、`test_flow_catalog.json` 和 `SIM_Claimable_Tasks.md`。不要手工合并这些文件。先解决 `BUILD.gn`、源码和任务 JSON 的真实冲突，生成文件可先取任一侧，再从 `telephony_core_service/` 依次运行 `services/multisim/test/scripts/` 下的 `target_sources.py --update`、`update_case_sources.py`、`test_flow_catalog.py` 和 `task_board.py`，之后提交。`test.py integrity` 会检查生成结果是否一致。

<a id="source-navigation"></a>

## 源码阅读路径

<a id="primary-source"></a>

### Primary

| 节点 | 路径、类和关键方法 | 主要职责 |
| --- | --- | --- |
| Legacy 对外入口 | `interfaces/innerkits/include/i_core_service.h`；`frameworks/native/src/core_service_proxy.cpp`；`services/core/src/core_service_stub.cpp`；`services/core/src/core_service.cpp` 的 `CoreService::SetPrimarySlotId`；`services/core/src/core_service_sim.cpp` 的 `CoreServiceSim::SetPrimarySlotId` | 公开/IPC 入口保持旧签名，Stub/Proxy 进入 Core SIM 后转交 Legacy Manager |
| Legacy 业务入口 | `services/sim/src/sim_manager.cpp` 的 `SimManager::SetPrimarySlotId`；`services/sim/src/multi_sim_controller.cpp` 的 `MultiSimController::SetPrimarySlotId` | 保持现生产输入、错误、计划、重试和通知行为 |
| Target 兼容入口 | `SimLegacyFacade::SetPrimarySlotId` 在 `services/multisim/infrastructure/compatibility/api/legacy_sim_facade.h` 声明、`legacy_primary_entry.cpp` 实现；`SimModule::SetPrimarySlotId` 在 `infrastructure/assembly/sim_module.h` 声明、`sim_module_factory.cpp` 实现并调用前者 | 兼容层解释旧槽位、调用者、结果和等待；装配层接纳模块调用并转交，不拥有角色事实 |
| Target 角色服务 | `role_assignment/assignment_service.*` 的 `SimAssignmentService::StartPrimarySwitch`、`AcceptRadioStep`、`AcceptPrimarySwitchTimeout` | 固定原请求，组织 Primary 业务步骤、参数、重试和完成 |
| 计划和状态 | `role_assignment/primary/primary_switch_plan.*` 的 `PlanPrimarySwitch`；`assignment_aggregate.*` 的 `AdmitTransitionWithRoleWriteSet`、`AcceptTransitionPhase` | 选择 C0/B/C1 路径并维护唯一角色转换状态 |
| Store 与 Port | `assignment_store.h`、`assignment_store_adapter.*`、`primary/primary_topology_port.h`、`primary/radio_execution_port.h` | Account/持久化/Radio 通过窄端口进入业务，不直接暴露具体实现 |
| 测试 | `test/cases/primary_test.cpp`；`test/cases/target/infrastructure/sim_module_integration_test.cpp`；`test/cases/target/replacement/primary_replacement_test.cpp` | 历史 Legacy 契约、Target 对象图与两端真实 Core 替换分别由对应套件验证。运行和断点见 [Linux Primary 替换](SIM_Linux_Primary_Replacement.md#primary-build-debug) |

C1 的 FINISHED 由 Assignment 发起异步物理槽读取。状态仅写 Card 注册表，
账户失效沿用原观察路径。参见[手动接纳、回包与电话簿依赖](SIM_Linux_Primary_Replacement.md)。
电话簿缓存仍归 SIM-037、SIM-038，保持原迁移顺序和生产写权。

### Account

| 节点 | 路径、类和关键方法 | 主要职责 |
| --- | --- | --- |
| 兼容入口 | `account/legacy_entry.h`；`infrastructure/compatibility/api/legacy_account_entry.cpp` 的 `SimLegacyFacade::SetShowName`、`SaveImsSwitch`、`QueryImsSwitch` 等 | 转换旧调用参数、权限、错误和同步完成 |
| 业务编排入口 | `account/topology_service.*` 的 `SimTopologyService::DiscoverAccount`、`ReadAccount`、`ReloadAccounts` | 接纳账户发现、Binding、资料、激活和 Reload 的业务流程 |
| 账户事实 | `account/account_registry.*` 的 `Read`、`PublishDiscovery`、`AcceptReload`、`ReadProjection` | 保存账户 Current/Historical 投影和字段版本 |
| Binding 事实 | `account/binding_index.*` 的 `Find`、`StillMatches`、`PublishBinding`、`RemoveBinding` | 保存槽位到当前账户绑定及代次，拒绝旧绑定 |
| Store 契约 | `account/account_store.h` 的 `SimAccountStore::LoadAccounts`、`MatchAccountByIccid`、`WriteDiscoveredAccount` | Account Owner 的持久化、查询和回执窄端口 |
| Store 适配 | `account/account_store_adapter.*` 的 `SimAccountStoreAdapter` | 将 Store 契约连接到 Legacy Store/受控 Provider，不成为第二业务 Owner |
| 对象图入口 | `SimModule::ReadAccount`、`SimModule::ReloadAccounts` 在 `infrastructure/assembly/sim_module.h` 声明，两个实现均位于 `infrastructure/assembly/sim_module_factory.cpp` | 提供正式 Target Host 对象图上的账户读取和 Reload 入口，实际委托给 `SimTopologyService` |
| 测试 | `test/cases/target/infrastructure/sim_module_integration_test.cpp`，含 `AF2Discovery`、账户资料/Reload 用例；直接服务用例见 `test/cases/target/account/discovery/topology_service_test.cpp` | 覆盖现有账户发现、Binding、稀疏 ID、资料、号码和 Reload 行为 |

这两条路径只描述当前代码，不表示其中每项能力都已完成产品接入。
从新的业务需求开始时，先确定旧入口和 Owner，再进入对应测试。

### 公共机制

| 机制 | 源码入口 | 使用边界 |
| --- | --- | --- |
| 请求关联与完成 | `infrastructure/request/runtime_operation_store.*` | 保存 request/step/attempt 和完成技术状态；不调度业务 |
| 资源准入 | `device/resource/resource_barrier.h` | 按验证后的物理资源键 Acquire/MarkSent/Complete/Quarantine |
| 激活容量准入 | `device/resource/activation_capacity_admission.h`、`device/resource/resource_barrier.h` | 按主机能力声明的计数池原子准入激活；`Evaluate` 只读不预留；预留经 MarkCapacitySent/SettleCapacity/CancelCapacityNotSent 结算。见[目标架构 §12.3.1](reference_archive/architecture/SIM_Target_Architecture_Design_v1.2.md#activation-capacity) |
| 槽合法性 | `infrastructure/assembly/slot_catalog.h` 的 `Find` | 槽值合法只看目录成员；配置度量只用 `IsLegacySingleSlotConfiguration` 表达单槽模式，不给槽值划界 |
| 设备运行与回执 | `device/resource/resource_radio_runtime.*` | 接纳设备结果和排空责任，不持有角色或账户事实 |
| 存储镜像保护 | `infrastructure/sim_identity.h` 的 `SimStoreImageFloor` | 异步读回的存储镜像可能早于内存中已写入的值。写入后 `AcceptWrite`，读回前用 `CoveredBy` 判断能否覆盖。账户字段和角色投影共用这一规则 |
| 卡应用会话 | `card/state/session_registry.*` | 管理有效 Card Session 代次 |
| EF/Records 加载 | `card/records/load_session.*` | 管理一次卡文件加载轮次 |
| Store 访问 | `account/account_store.h`、`role_assignment/assignment_store.h` | 只暴露各 Owner 的持久化端口 |
| 设备访问 | `role_assignment/primary/radio_execution_port.h` | Role Assignment 到 Device 的窄执行契约 |
| Stop/Drain | `infrastructure/assembly/sim_module.h` 的 `StopAcceptingAndDrain`；`infrastructure/assembly/primary_host_lifecycle.*` | 先封口再排空回调、业务效果和设备责任 |

<a id="delivery-checks"></a>

## 交付检查

- 从真实生产入口和正式对象图验收，回查每个修改方法的旧行为或批准依据。核对各 Owner 的写权、执行及重试责任、窄接口和 GN 依赖。
- 按任务验证旧输入、错误、输出参数、持久化、通知、部分效果、资源释放、迟到和 Stop/Drain。涉及共享装配、源表或共同 Scenario 时和指定维护者联验。
- 新增和修改的函数按统一规范检查所需函数头。核对核心业务流程、状态及生命周期约束的说明与实现一致，将注释质量纳入代码评审。 [统一注释规范](MultiSIM_CPP_Coding_Standard.md#functions)
- 从[测试入口](../services/multisim/test/README.md)执行精确用例、适用的 Legacy Admission、Target 回归、Both/Oracle、架构/GN/迁移及完整性检查。并发改动执行适用的 ASan/TSan。原生产品构建、SO/ABI/CFI、Provider、RIL/HDI、SA/IPC 和 HIL 按任务的环境门禁记录。
- 检查链接、任务依赖和 `git diff --check`。把阶段进展、证据和缺项登记至[任务 JSON](SIM_Migration_Tasks.json)，本轮增量登记至[变化报告](reference_archive/execution/SIM_Migration_Change_Report.md)。
