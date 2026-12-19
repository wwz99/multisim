# MultiSIM 软件架构重构决策记录——第一批架构裁决及判决依据

## 1. 编写目的

当用户换卡、启用另一份电子卡配置或重新启动服务时，账户、号码和卡能力应当属于此刻的卡。旧实现常用一个槽号贯穿数据库、卡文件和异步回调。拆分这些职责之后，开发人员需要知道哪些结果应保持，谁有权确认结果，以及哪些证据足以让下一项工作开始。本文记录架构负责人给出的七项设计输入及其适用边界。

**生效条件**见[第 15 节](#approval)。本文可用于设计评审、取证和准备测试。先查[可信分流](SIM_AI_Decision_and_Risk_Record.md)。LD-02、17、18、29、34 仅在 L2 列出的范围自主处理，LD-27、28 属于工程权限。超出范围另核实人工裁决。章节中的“采用”指设计选择，不能据此推断审批、业务实现或产品验收状态。

## 2. 重构背景及业务兼容原则

Legacy 是仍在承担生产业务的旧实现，Target 是分阶段替换它的新实现。槽位表示设备位置，端口表示卡上可路由的连接，卡应用会话标识某一代应用，账户以持久身份存在。账户与当前应用的有效关联称为绑定（Binding）。换卡后槽号可能不变，旧账户仍可进入历史查询，旧会话的成功结果却不能归给新卡。

兼容性覆盖返回值、输出参数、列写集、缓存、通知次数与顺序、失败前已发生的效果。已有定义的输入用相同动作分别运行新旧后端，并与冻结的预期结果（Oracle）核对。未定义访问不能提供可信预期。对这类输入只在 Target 上验证安全结果，保留相邻合法输入的双端回归。

<a id="index"></a>

## 3. 七项决策总览

| 定位 | 业务问题 | 设计选择 | 交付责任 |
| --- | --- | --- | --- |
| [LD-02](#ld-02) | 账户发现写入证据互相矛盾 | 按原请求对账 | P1.1-T03 |
| [LD-17](#ld-17) | 非 ISIM 应用查询服务表 | 仅返回当前应用的有效数据 | P2.5-T01 |
| [LD-18](#ld-18) | 多卡校验与动态库卸载竞争 | 单一所有者按需加载、空闲延迟释放 | P5.4-T01 |
| [LD-27](#ld-27) | 组件复审后如何并行开发 | 限定 Host 前置能力 | P2.1-T01 |
| [LD-28](#ld-28) | 共享旧端测试如何增量开发 | 已领取任务仅追加独立用例 | 已登记业务任务的 T2 |
| [LD-29](#ld-29) | 默认账户标签计算与保存 | Account 决定列操作 | P1.1-T01 |
| [LD-34](#ld-34) | 异常卡内名称和号码解码 | 方案 A，按字段安全处置 | P2.4-T01、P2.6-T04 |

## 4. 判断原则与证据读法

一项业务事实只有一个负责写入的组件。技术适配层提供事实，业务组件判断能否接纳。停止接纳（Stop）、排空已接纳工作（Drain）和销毁是三个时点。一次超时、一次查询或一份缓存均不能单独证明先前的异步效果已经结束。

以下各节“旧行为”和代码链接属于 **SOURCE_VERIFIED**（源码确认）。方案、理由和约束属于 **DESIGN_DECISION**（设计输入）。**HOST_VERIFIED** 仅指明确列出的主机测试，**PRODUCT_VERIFIED** 需要原生构建与实际设备证据，本批没有新增此类结论。**IMPLEMENTATION_PENDING** 表示仍有实现工作，**VALIDATION_PENDING** 表示指定场景仍待验证。T1 分析旧端，T2 刻画行为，T3 实现新端，T4 由独立人员复审。

<a id="ld-02"></a>

## 5. LD-02 账户发现出现矛盾写入证据时如何处理

### 背景与旧行为

卡文件就绪后，系统按卡标识（ICCID）找到账户，并让其他组件看见当前绑定。若数据库已经建行但调用方只收到失败，直接重试可能重复写入，直接通知又可能把未确认的默认角色暴露给应用。

`MultiSimMonitor::InitData` 排除非法槽、已加载、控制器缺失和状态不高于未在位的情况。控制器校验数据，在写锁内按非空 ICCID 查询。查到旧行则更新，已有账户标记为电子卡而当前识别为物理卡时拒绝更新。未命中则插入。`SimRdbHelper::InsertData` 在创建数据助手失败时再尝试创建，执行插入后释放助手，返回操作结果。该处没有按字段记录请求归属。

`InitIccId` 在查询或首次插入、更新返回 INVALID_VALUE 时失败。扩展触发的激活标志重置结果没有再次判失败，槽号小于上限时还会缓存最近卡号。随后当前列表重载失败、缓存为空或激活初始化失败均可令初始化失败。历史列表刷新返回值未在此判失败，显示号码初始化失败只记录，主卡初始化成功后检查切换。监控器失败时按槽限次延迟重试。成功先置加载标记，有观察者处理器才发送账户变化、加载完成和上报。账户变化受回调租约约束，依次调用已登记的非空回调和状态注册服务。由此可见，“初始化失败”也可能发生在写库之后。

### 问题、选择与比较

新端按请求、代次、账户、计划列和角色预留跟踪写入。比如位置列已写而角色列未写，即使两列都有证据，账户也无法整体发布。

| 选择 | 对外行为和一致性 | 并发、扩展、验证与成本 |
| --- | --- | --- |
| 读当前行后按最终值归因 | 能快速恢复可见性，但相同值可能来自另一请求 | 代码少，换卡或并发同值写无法验证归属 |
| 保留原票（原始请求标识），按原计划对账 | 未证实前延后绑定和通知，能解释逐列效果 | 需维护证据、恢复入口和预留，能隔离并发账户，也能按列注入故障 |

### 裁决、理由与取舍

采用受控对账。缺失证据可等待补证。相同列既写又未写、同票异账户、越计划或其他无法可靠归因的证据须调查。证据完整且一致但有写有未写是已确认部分写入，须按实际效果处置。三类必须分别可诊断。普通超时不证明失败，不能自动重发可能生效的写入，也不能把任一异常直接归为整体成功或失败。当前值推断和无条件重试都不能保证原票归属，永久挂起也没有恢复能力。

```mermaid
flowchart TD
    A[按原票核对计划与证据] --> B{证据有冲突吗}
    B -->|有| C[隔离冲突并调查来源]
    B -->|无| D{证据与结束条件是否齐备}
    D -->|否| E[保留责任并补证]
    D -->|是| F{逐列结果}
    F -->|全写| G[复核身份与当前会话]
    F -->|全未写| H[按未生效结清原票]
    F -->|部分写| I[核实实际影响并决定恢复]
    C --> J[由账户组件组织对账]
    E --> J
    I --> J
```

### 对外行为、职责与约束

未确认时不发布当前绑定或发现成功通知。Account 保存原票、必要预留并组织调查和最终处置。Store 提供可归因的持久化证据。Role Assignment 保有角色预留及最终确认权。Stop 后仍能结清原责任，Drain 列出每个未收敛请求。恢复须能证明原效果、核对会话与处置范围，完成业务处置和角色确认后才释放相关责任。旧代不能发布新绑定。除真实共享资源冲突外不得挡住无关账户。详细诊断、恢复入口、释放条件和接口由任务设计。

### 验收、证据与追溯

按列注入缺证、交叠、越界掩码、异身份和互斥混合结果。检查写次数仍为一、通知与绑定增量为零、另一独立账户可前进、关闭回执保留原票。再给出有效调查结果，分别验证结清、重复恢复、换卡晚回和预留只释放一次。当前 `MergeEvidence` 会锁存歧义，`ReconcileDiscovery` 拒绝歧义票，混合结果两种证明均不成立。关闭回执有阶段、执行状态、列掩码、角色预留令牌及发布的绑定，未直接导出歧义标记。已有挂起和回执机制，完整恢复仍属 IMPLEMENTATION_PENDING、VALIDATION_PENDING。

P1.1-T03 · [异身份拒绝用例](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/multisim/test/cases/target/account/discovery/topology_service_test.cpp#L580-L588) · [独立预留用例](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/multisim/test/cases/target/account/discovery/topology_service_test.cpp#L848-L870) · [监控重试](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/sim/src/multi_sim_monitor.cpp#L324-L362) · [初始化](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/sim/src/multi_sim_controller.cpp#L235-L270) · [查找与更新](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/sim/src/multi_sim_controller.cpp#L425-L504) · [插入](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/sim/src/sim_rdb_helper.cpp#L350-L365) · [按卡更新](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/sim/src/sim_rdb_helper.cpp#L541-L555) · [证明与提交](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/multisim/account/topology_service.cpp#L299-L464) · [对账与待办](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/multisim/account/topology_service.cpp#L469-L562) · [关闭回执](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/multisim/infrastructure/assembly/sim_module_factory.cpp#L1105-L1119)

<a id="ld-17"></a>

## 6. LD-17 非 ISIM 应用查询 IST 的安全处理

### 背景与旧行为

ISIM 是面向 IP 多媒体业务的卡应用，IST 是该应用的服务表。调用方按槽查询字符串。`SimManager::GetSimIst` 在读租约失败、槽非法或文件管理器缺失时返回空串。文件管理器缺文件时也返回空串。其余情况直接将文件指针向下转换成 `IsimFile`，取缓存并转为 UTF-16。

`GetIccTypeByCardType` 只把单模 ISIM 映射到 IMS 类型，`InitSimFile` 按类型创建或使用缓存对象。普通 SIM、其他卡型的实际对象可能不同。`IsimFile::LoadIsimFiles` 发起身份文件和 IST 二进制读取，成功回执把结果写入 `ist_`，全部加载有独立通知路径。`ObtainIsimIst` 只读缓存，查询本身不发起读卡、写库或通知。

### 问题、选择与比较

非空指针无法证明动态类型。错误向下转换没有可信返回值，必须消除。对外可用现有空串约定，或扩展接口细分“不支持”“未就绪”和“已失效”。后者便于调用方诊断，但需要改造消费者并增加跨进程验证，且两者都得解决换卡并发。按应用与会话守护缓存可独立测试，适用于同一卡多应用，维护成本集中在 Card。

### 裁决、理由与取舍

仅在当前有效 ISIM 应用已加载有效 IST 时返回本代真实内容。不支持、没有有效应用、当前应用非 ISIM、尚未加载且无有效数据、文件对象不可用或会话失效均返回空串。这样沿用旧接口已有的缺值表达，同时消除未定义访问。无依据增加错误码和按槽猜测能力都不采用。

### 对外行为、职责与约束

这是对未定义行为的确定性修正。Card 核实应用身份、文件能力、代次和缓存有效性。加载回执及查询时均核对来源，切换后旧值不可见。保持外部签名，不使用不安全转换、运行时类型识别（RTTI）或异常。不得把一个槽的能力当成该槽所有应用的能力。

### 验收、证据与追溯

用同槽两个应用、不同代同应用、非法槽、空对象、未加载、加载失败无数据、已加载非空表和撤销后的迟到回执覆盖上述矩阵。断言空串或真实内容，核实查询没有额外读卡和通知。现有会话机制可复用，Target 查询和真实卡文件加载闭环仍属 IMPLEMENTATION_PENDING、VALIDATION_PENDING。

P2.5-T01 · [管理入口](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/sim/src/sim_manager.cpp#L1398-L1406) · [文件选择](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/sim/src/sim_file_manager.cpp#L113-L145) · [类型映射与转换](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/sim/src/sim_file_manager.cpp#L950-L1015) · [读取](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/sim/src/isim_file.cpp#L103-L137) · [缓存和读出](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/sim/src/isim_file.cpp#L223-L259)

<a id="ld-18"></a>

## 7. LD-18 eSIM 绑定校验动态库的生命周期

### 背景与旧行为

支持电子卡的配置下，卡工具箱（STK）收到主动命令，处理通道命令后识别绑定校验起止请求。匹配时若卡在位，`OnSendRilProactiveCommand` 交给单例控制器，移除并重新投递约 25 秒后的关闭事件。匹配分支随后返回，不走普通主动命令广播。异步运行时 FFRT 排队执行 `ProcessCommandByCa`，该函数持锁用 `dlopen` 加载 `libesim_ca.z.so`，用 `dlsym` 解析 `CAEsimStartEuiccCheckBinding`，传槽、命令和长度。加载或解析失败未写新结果。

动态库校验函数返回布尔结果。`SetVerifyResult` 校验槽并加锁，成功但卡已不在时忽略，否则写槽缓存。拔卡路径清为假。查询有效槽返回成功并填布尔输出，非法槽报错，未支持构建返回不支持。`ProcessEventExt` 处理关闭事件时调用 `CloseCaEsim`，非空即关闭，未复位句柄。

### 问题、选择与比较

加载锁未覆盖关闭，每次命令重新打开，计时事件与打开次数不配对。排队时间也消耗这 25 秒，一个槽的旧事件可与另一槽的调用重叠。只检查仍有卡不能排除已经换卡。

| 选择 | 兼容性与资源 | 并发、维护和验证 |
| --- | --- | --- |
| 首用后一直驻留到模块销毁 | 减少反复加载，但长期占用且失去空闲释放策略 | 状态较少，仍需证明销毁时调用全部结束 |
| 统一按需复用，空闲后延迟回收 | 保留初始时间配置，按实际使用回收 | 需要跨槽同步和过期事件校验，可用受控时钟和阻塞调用验证 |

### 裁决、理由与取舍

采用第二种方案。单一资源所有者按需加载并复用有效库。约 25 秒只触发空闲检查。接纳至实际完成期间（含排队）禁止卸载依赖库。即使定时器已触发，也须复核当前使用、回调、函数引用及其他槽的任务。每槽各自关闭无法维护共享资源的唯一释放责任，常驻方案也不能满足空闲释放目标。

### 对外行为、职责与约束

算法和外部接口保持原契约。Card/eSIM 按请求和会话接纳结果，旧代只结清原责任。Infrastructure 统一管理句柄、符号、失败清理和底层适配。Runtime 复用现有排队与在途机制。SimModule 协调 Stop 封口、Drain 与最终销毁。接纳与卸载互斥，调用期间保持引用，禁止持业务锁调用外部代码。投递拒绝、加载失败、符号缺失和校验失败各自完成原请求、归还占用并保留可区分的诊断。关闭幂等，释放后清除句柄和失效符号。不再建全局调度或生命周期框架。

### 验收、证据与追溯

控制两个槽先后接纳，分别在排队、调用中和最后一次返回后触发旧计时器。检查有效加载复用、忙时零卸载、空闲只关一次、重开重新解析、Stop 拒新且已接纳可完成。注入三类失败及换卡晚回，核实缓存、查询输出与资源计数。运行地址和线程检测，再用真实库核对符号与产品配置。Target 的统一校验资源管理和上述验证为 IMPLEMENTATION_PENDING、VALIDATION_PENDING。

P5.4-T01 · [定时配置](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/sim/src/stk_controller.cpp#L57) · [触发](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/sim/src/stk_controller.cpp#L427-L450) · [关闭分发](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/sim/src/stk_controller.cpp#L327-L340) · [识别、加载与结果](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/sim/src/esim_controller.cpp#L43-L126) · [查询](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/sim/src/esim_manager.cpp#L366-L385) · [不支持配置](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/sim/src/esim_manager.cpp#L607-L611) · [拔卡](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/sim/src/sim_state_handle.cpp#L451-L460)

<a id="ld-27"></a>

## 8. LD-27 组件完成后如何支持下游业务并行开发

### 背景与旧行为

这是工程治理决策。卡状态是安全命令、文件读写和卡工具箱的共同输入。旧端 `SimStateHandle::ProcessIccCardState` 接收原始状态（raw）、卡型和卡标识。卡标识或缺卡边界变化会推进代次，卡型变化单独处理。常规状态转换、锁因、观察者通知和状态注册服务更新主要按 raw 变化触发，补发标记还有独立路径。`SimStateManager` 对外提供状态读取和解锁处理。因此换卡即使已换代，若 raw 恰好相同，槽缓存仍可能保留上一轮解锁后的 NOT_READY。

Target 的 Card 用 `SimSessionRegistry` 按槽检查序号和来源，维护本代锁状态，返回需要发布什么的意图。实际送达仍依赖公开入口与通知接线。初审发现新代继承旧解锁状态和首步邻槽观测缺失，修复后独立复审覆盖了这两点。

### 问题、选择与比较

把所有下游任务都等到整卡产品验收，追踪简单，却让只需要内存状态的主机测试依赖设备与跨进程接线。按能力开放可并行开发且保持接线责任，但需要维护可复用范围、未决分支和依赖检查。直接删除依赖会丢失组件回退时的阻断关系。

### 裁决、理由与取舍

允许已通过独立 T4 的 Host 组件作为硬前置，按 `REUSE_HOST_SAMPLE_PRODUCT_OPEN` 的组件复用语义处理。包括物理状态、已定义卡型和 PIN/PUK 锁因、会话代次、旧源拒绝、双槽隔离、组件输出意图及已验证夹具。可验证范围足以驱动下游输入，尚不足以声称整卡 ACCEPTED。

### 对外行为、职责与约束

不改变运行时。保留所有依赖边与验收责任。LD-03 个性化锁 4～11 已分流至 L2，须单独实现和取证，不在历史组件验收内。可信设备来源归 P2.1-T02，公开查询、输出参数和同 raw 换卡兼容归 P6.3-T02，注册服务（Registry）、观察者（Observer）、公共事件服务（CES）的真实发布归 P6.4-T01。无线接口与硬件驱动、权限、跨进程通信、产品构建和设备验证继续进入产品门禁。

### 验收、证据与追溯

HOST_VERIFIED 限于既有独立复审的两槽 18 步、同 raw 换代及旧回执隔离等范围。新代 PIN/PUK 应从 LOCKED 开始，同代重复保持合法中间态，邻槽不变。不得由状态输出去重推定公开查询相同。可信生效时，P4.3-T01/T02 满足此项前置，自己的 T2 仍须完成，P4.3-T02 的 LD-12 仍受保护。另一个直接后继 P7.3 仍须汇合整卡证据。P2.3-T01/T02 和 P2.5-T01/T02 仍等 P2.2-T01，P2.5-T02 还等 P2.5-T01。缺可信记录或组件证据应保持阻塞。公开及产品验证为 VALIDATION_PENDING。

P2.1-T01 · [旧端转换与发布](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/sim/src/sim_state_handle.cpp#L404-L450) · [管理器](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/sim/src/sim_state_manager.cpp#L92-L103) · [解锁](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/sim/src/sim_state_manager.cpp#L199-L231) · [组件投影](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/multisim/card/state/session_registry.cpp#L100-L178) · [同 raw 回归](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/multisim/test/cases/target/card/runtime/physical_card_state_test.cpp#L127) · [独立复审及责任矩阵](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/multisim/test/docs/evidence/p2_1_t01_physical_card_state/T4-review.md#L103-L170) · [原前置算法](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/multisim/test/scripts/task_board.py#L58-L72)

<a id="ld-28"></a>

## 9. LD-28 如何允许开发人员自主补充 Legacy 测试

### 背景与旧行为

这是工程治理决策。T2 要从真实旧端入口固定行为。原登记要求逐次取得测试工程维护角色同意，任务的普通可改范围往往只列自己的新端测试。即使只是增加一个输入，也需要等待维护人。共享文件中同时存在夹具、辅助数据和其他任务已验证的断言，简单开放整份文件会让开发人员在实现和验证两侧同时改变预期。

### 问题、选择与比较

| 机制 | 协作和维护 | 可信度和验证 |
| --- | --- | --- |
| 逐次事前许可 | 责任明确，但增加每次刻画的排队和沟通 | 批准文件名仍无法保证旧断言不变 |
| 按领取范围追加，事后审查 | 一处维护共享登记，并行冲突只需对齐新增块 | 核对基线、领取材料、变更结构和实跑结果，仍需人审身份和业务关联 |

### 裁决、理由与取舍

已合法领取登记业务任务的开发人员可以在指定公共文件中追加本任务独立的 `TEST` 或 `TEST_F`，无须逐次事前许可。数据及辅助逻辑局限于新增用例，按规范记录生产入口、测试目的、调用链和断言。这样把检查点放在是否污染原有测试上，避免给每张任务卡永久增加整份共享文件的写权。

### 对外行为、职责与约束

不改变业务行为。保留测试工程维护人、业务负责人评审和自动化验证。禁止借此修改已有行为、断言、输入、期望、数据、公共夹具、全局初始化，删除或禁用测试，引入影响其他用例的宏或静态初始化。Oracle、门禁、旧端生产和未登记共享文件均不在授权内。维护人按原流程处理例外。合法领取须有能对应到人、任务、阶段、文件和用例的来源，任务号本身不能证明身份。自动检查只能识别结构候选，不能证明领取真实性、业务相关性及无跨用例副作用。

### 验收、证据与追溯

正例在原文件的用例区插入一个独立块，旧内容逐字节保留。负例覆盖无领取材料、夹带改断言、修改夹具、静态对象、预处理指令、在原用例内部插入、混入其他路径。复跑旧端及完整性检查，核实名单保留、新用例被发现、单跑和合跑一致。冲突变基后重新检查。源码确认原登记，授权是否可用须核对生效记录、共享规则和领取证据。真实人员身份仍需人工核实。

T2 · [共享登记](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/docs/SIM_Migration_Tasks.json#L31441-L31455) · [初始化](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/multisim/test/cases/internal/primary_initialization_test.cpp#L58) · [响应](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/multisim/test/cases/response_test.cpp#L427) · [卡业务](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/multisim/test/cases/sim_card_test.cpp#L4) · [关闭](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/multisim/test/cases/internal/shutdown_test.cpp#L68) · [原范围计算](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/multisim/test/scripts/task_board.py#L38-L56)

<a id="ld-29"></a>

## 10. LD-29 默认账户标签的计算与列写权

### 背景与旧行为

标签用于区分用户看到的账户。账户身份、当前端口和标签是三种事实。插卡发现、重新插入、重载和独立创建电子卡账户使用不同入口。下表的槽号仅还原历史产品分支，不能据此设计通用槽位规则。

| 场景 | 旧端实际处理和可观察结果 |
| --- | --- |
| 新建普通行 | `InitIccId` 查无行走 `InsertData`。未启用多配置同时使能（MEP）时，读 SIM_LABEL_STATE_PROP，即 persist.ril.sim_switch，默认 PSIM1_PSIM2。槽 0 配 PSIM2_ESIM 或槽 1 配 PSIM1_PSIM2 选 PSIM2，其余选 PSIM1。建行器写标签、卡标识、位置、激活、电子卡标记和角色列。 |
| MEP 新建 | `GetPsimLabelIndex` 对识别为电子卡的输入返回 PSIM1。物理卡在三卡三待（TSTS）模式以 PSIM1 初始化结果，调用厂商逻辑槽配置（LSI）查询，失败记日志后返回结果变量。其余按 PSIM1_PSIM2 区分槽 0 和其他槽，或按 PSIM1_ESIM 选 PSIM1、否则选 PSIM2。 |
| 电子卡判断 | 受编译特性、设备支持、复位应答（ATR）读取和解析约束。支持嵌入卡的应答还结合 MEP、TSTS、硬件映射或三选二配置判断。不能反向从 PSIM1 标签推出是物理卡。 |
| 已有行重插 | `UpdateDataByIccId` 写槽位，按普通参数分支算标签，不走 MEP 新建算法。**槽 1 且配置不是 PSIM1_PSIM2 时省略标签列**，其他情况才写。单槽配置还写角色列。查询失败或既有电子卡与当前非电子卡冲突时初始化失败。 |
| 占位标识 | 空字符串在发现入口被拒。以 emptyiccid 开头的非空标识使候选标签变成 INVALID_VALUE。新建明确写无效值，重插仍先服从是否写列的条件。这里限于 InitIccId，不外推到 UpdateSimPresent 单独建占位行的路径。 |
| 重新加载 | 当前和历史查询分别读取有效行与全量行，成功替换并排序缓存，从数据库读取标签。只重载不会重新执行发现建行策略。 |
| 独立电子卡建行 | `InsertEsimData` 接受调用者指定的标签及运营商名，以无效槽、电子卡标志建行。插入结果大于 SIMID_INDEX0 才刷新全量缓存并返回成功，否则返回 INVALID_VALUE。管理入口读租约失败返回 TELEPHONY_ERR_LOCAL_PTR_NULL，控制器缺失返回 INVALID_VALUE。成功且监控器存在时触发账户变化通知。 |

### 问题、选择与比较

若旧值为甲，读后另一次操作写为乙，省略标签列会保留乙，写回甲却会覆盖乙。即使没有竞争，写掩码和所需回执也不同。把策略放在 Store 容易读取旧值，却使数据库适配层依赖产品配置，无法独立验证计划。Card 知道应用，但不掌握账户新旧及列写权。Account 消费有来源的事实并生成明确计划，需补齐输入，却能用相同策略覆盖多个端口和后续三卡、四卡机型。

### 裁决、理由与取舍

Account 判断何时生成、选取和修改标签。持久化操作分为**写指定标签、明确写无效标签、不更新标签列**。前两者在计划中包含标签位并核对值，第三种不带标签位，不能要求该列回执。已有标签可供查询投影使用，不得仅为了投影将旧值加入更新计划。

### 对外行为、职责与约束

保持旧端已定义的列操作。Device 提供设备能力、拓扑、槽与端口关系及 MEP/TSTS 事实，Card 提供本代卡身份与应用事实，Infrastructure 适配参数、设备和厂商扩展，Store 仅执行确认的计划。Account 不读系统参数或直接调用扩展。禁止固定槽推断类型、硬编码卡数或引入反向依赖。允许建设必要事实输入，先复用现有机制。不足时按共享接口流程评审窄接口，具体签名和实现未获概括授权。

### 验收、证据与追溯

按上表组合三种参数、真实与占位标识、电子卡判定、LSI 成败、稀疏槽号和多端口。捕获写入桶、计划位、返回值、重载结果、独立建行通知和并发改标，单独断言未写列。Target 观察的标签可缺省，卡运行时构造时未填。`SimTopologyService` 在已有行时可能回填旧标签，`Columns()` 据是否有值计入标签位，适配器转发计划。新建缺列及更新误写的风险均需处理，生产策略和列级验证属 IMPLEMENTATION_PENDING、VALIDATION_PENDING。

P1.1-T01 · [独立入口](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/sim/src/sim_manager.cpp#L1557-L1569) · [账户通知](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/sim/src/multi_sim_monitor.cpp#L800-L811) · [其他占位路径](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/sim/src/multi_sim_controller.cpp#L2191-L2225) · [参数](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/sim/src/multi_sim_controller.cpp#L83) · [查找与重插](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/sim/src/multi_sim_controller.cpp#L425-L504) · [两种插入与建行](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/sim/src/multi_sim_controller.cpp#L526-L598) · [重载](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/sim/src/multi_sim_controller.cpp#L742-L793) · [读标签](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/sim/src/sim_rdb_helper.cpp#L403-L406) · [标签与电子卡判断](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/sim/src/multi_sim_helper.cpp#L228-L340) · [观察](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/multisim/account/topology_requests.h#L156-L166) · [卡侧构造](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/multisim/card/runtime/card_observation_runtime.cpp#L58-L123) · [写计划](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/multisim/account/topology_service.cpp#L247-L260) · [列位](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/multisim/account/account_store.h#L106-L121) · [转发](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/multisim/account/account_store_adapter.cpp#L118-L122)

<a id="ld-34"></a>

## 11. LD-34 异常卡内编码字段如何安全处理

### 背景与旧行为

运营商名称和卡内电话簿共用名称解码。`ParseSpn` 对普通服务商名称跳过控制字节再从偏移零解析，其他指定名称分支走 CPHS 七位编码。`FetchDiallingNumberContent` 先取名称填入对象，再按长度解析号码并保留扩展记录信息。字段失败可能使同一条记录的其他有效内容无法交付。

### 问题、选择与比较

| 输入 | 旧端风险 | 方案 A 的结果 |
| --- | --- | --- |
| 名称 0x80 后仅零或一个有效字节 | 按两字节取整后长度为零，转换返回空指针，随后构造字符串 | 名称空串 |
| 0x80 或 0x82 产生无法安全转换的非法 UTF-16 | 转码可能触发异常并终止进程 | 名称空串，合法高低代理对正常转换 |
| 0x82 非零偏移且剩余不足四字节 | 总长度判断不能保证偏移后的基址两字节可读 | 不读越界，名称空串 |
| 0x91 国际号码只解出一个星号或井号 | 跳过首字符后解引用结束迭代器 | 保留该字符，不补加号 |

名称的 0x81 和 0x82 分别走 `UcsConvertToString`、`UcsWideConvertToString`。这里核实的两个名称入口都传偏移零，非零偏移属于防御性边界。保留可解前缀可能让残缺名称看似完整。把整条记录交给上层判失败会丢失其他字段，还要求每个消费者实现恢复逻辑。按字段返回确定值容易验证且保持接口，代价是内部须尽量保留错误与合法空值的区别。

### 裁决、理由与取舍

只对表中四类采用方案 A。先验证剩余长度与序列完整性，只有确实存在下一个字符时才检查它。孤立高代理、孤立低代理和错误配对要与合法代理对分开测试。单字符号码已有可保留的信息，无需抹掉它。危险访问本身没有可复制的结果。

### 对外行为、职责与约束

Card 的解码逻辑保证字段安全，记录消费者负责已有值的更新判断。禁用空指针构串、越界读取、解引用结束位置和依赖异常恢复。异常卡数据不能终止进程，单次失败不能直接覆盖已有有效数据，也不应无故影响同记录的其他字段。日志不得包含完整号码、卡标识或原始敏感内容。

### 验收、证据与追溯

Target 单端覆盖四类输入、临界长度、有效代理对、坏名称配好号码、旧值保护和脱敏诊断，配合地址及未定义行为检测。不执行旧端危险分支。共享场景已排除危险样本，保留双端验证的 FF 填充号码有效前缀、内嵌 U+0000 截断、正常 GSM7、CPHS、移动网络标识（PLMN）、合法标签长度值（TLV）及其他既有契约。不得把所有代理项都当成非法。生产解码及消费端验证为 IMPLEMENTATION_PENDING、VALIDATION_PENDING。

P2.4-T01、P2.6-T04 · [短负载](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/sim/src/sim_utils.cpp#L115-L136) · [名称与两种压缩编码](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/sim/src/sim_utils.cpp#L273-L382) · [号码](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/sim/src/sim_number_decode.cpp#L201-L240) · [服务商名称](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/sim/src/sim_file_parse.cpp#L30-L56) · [电话簿](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/sim/src/icc_dialling_numbers_handler.cpp#L510-L544) · [共享样本边界](https://github.com/zjuluowu/multisim/blob/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service/services/multisim/test/cases/shared/codec_compatibility_scenario.h#L16-L26)

## 12. 对现有架构的影响

账户发现的标签位决定需要哪些写入证据。若计划本应排除标签列却收到该列回执，须按越计划调查，不能通过放宽证据检查掩盖策略错误。卡文件和校验共享同一个会话有效性原则。旧代结果即使不可见，其资源责任仍须完成。以上变化沿用现有组件、请求关联和关闭机制，不改变产品写权。

## 13. 对开发和测试的影响

领取时先确认任务依赖，再核对涉及的业务分支。能复用卡态不代表可直接发布系统通知。能追加旧端测试不代表能修改预期。每个用例记录生产入口、初始状态、动作、返回、可见副作用和清理条件。并发测试应能控制回包和关闭的先后，分别断言业务结果和资源归还。

## 14. 未完成的实施与验证

账户组件还要提交对账终态与列写集的设计和测试。卡组件还要建设应用文件查询、异常解码及消费端保护。电子卡校验需要真实库及跨槽在途验证。工程治理要复核组件证据、依赖和共享文件差异。产品构建、设备、权限、真实发布和跨进程验证均保留原责任。

<a id="approval"></a>

## 15. 来源、批准与变更历史

2026-12-18 首次整理。设计来源为架构负责人提供的第一批七项专项设计输入。代码及工程依据固定在 [main 源码快照](https://github.com/zjuluowu/multisim/tree/a0c6431d687fb96ff2e09f57b39950075040cbc9/telephony_core_service)，各节链接指向该提交的实际行号。历史开发分支的提案不构成批准依据。

人工结论登记处是[任务台账](SIM_Migration_Tasks.json)中每个编号的 `decision_register.items`。初版为待人工登记稿。预授权另由同一台账的 `decision_register.governance.delegation` 控制，原问题与确认区不决定预授权是否生效。负责人亲自填写对应 `resolution` 及真实批准来源，评审合入后由可信主线核对内容与范围。可在部件目录执行 `python3 -B services/multisim/test/scripts/task_board.py --decision LD-02`，替换编号逐项核对。原始处理分类不随批准改写。后续变更保留旧版与评审来源。

<a id="confirmation"></a>

### 架构负责人确认区

仅供架构负责人亲笔补入批准的编号与章节、真实姓名与岗位、实际日期、审阅的完整提交号及评审依据。此处留空时只提供技术依据，不能作为批准证明。
