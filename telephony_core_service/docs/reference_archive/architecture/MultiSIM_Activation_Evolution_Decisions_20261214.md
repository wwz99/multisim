# 多卡演进架构契约决策记录（2026-12-14）

本记录说明 `MULTISIM_ACTIVATION_EVOLUTION_ARCHITECTURE_READY` 阶段作出的架构决策，输入基线为 `e6d353c84`。这些决策只建立架构能力和测试防护，不实现激活业务或 eSIM Profile/Port 业务，不改变公开 IPC/IDL/SDK、广播或默认生产装配，也不决定实际产品的激活上限与组合规则。完整契约见[目标架构 §12.3.1](SIM_Target_Architecture_Design_v1.2.md#activation-capacity)，阶段证据见[验收报告](../../../services/multisim/test/docs/evidence/activation_evolution_architecture_20261214/README.md)。

<a id="ae-01"></a>

## AE-01 激活容量由 Device 的计数池表达

- **问题**。评估发现目标架构没有设备激活能力和合法组合模型，后续激活任务只能在 Account 中写死上限或另建资源管理。
- **决策**。主机声明 `SimActivationCapability`：计数池、可激活端点（所耗池，以及是否必须经 Port 激活）、经验证的 eUICC Port 及所耗池。是否需要 Port 路由由能力声明决定，不从端点类型推断，因此同一端点承载可插拔卡或 eUICC Profile 的产品也能表达。总上限、互斥、同容量不同组合、Profile 多于 Port，都表示为池布局。Device 的 `SimActivationCapacityAdmission` 解释能力，计数与预留放在现有 `SimResourceBarrier` 中。
- **放弃的方案**。只用 `maxActiveSimCount` 无法表达组合与 Port 约束。通用规则语言或插件会产生第二套调度语义。单独建一个激活资源管理器或全局激活锁，则会和命令租约分成两个准入点。
- **边界**。非计数约束（例如一个激活依赖另一个激活）不在本契约内。运行期能力变化要求新建模块实例。未声明能力时 fail-closed。

<a id="ae-02"></a>

## AE-02 只读评估与原子准入分开，结算只依据设备证据

- **决策**。`Evaluate` 只解释，不预留。`Admit` 在屏障同一把锁内完成检查和预留。预留只能由原步骤撤销（确知未发送），或依据设备效果结算：确认生效转为占用；确认未生效且命令已结束才归还；未知保留为 unresolved。每个占用以 fence 标识，释放须携带设备确认的非激活证据和同一 fence，所以关于旧占用的迟到或重复报告不能结束新占用。会话或 Binding 失效不是设备证据，不会释放占用。未结算的准入使 Stop/Drain 报告 `DeviceEffectsUnresolved`。
- **理由**。两个请求争抢最后一个单位时只能有一个成功；失败后，单位要能给后续请求使用；未知效果不能被当作空闲。

<a id="ae-03"></a>

## AE-03 槽值合法性只看槽目录成员

- **问题**。Manager 默认角色入口曾用配置数量 `simConfigured_` 作槽值上界：稀疏或超过配置数的合法槽会被拒绝，越界的空洞槽却可能被接受。
- **决策**。槽合法性只看主机目录是否包含该槽（`SimSlotCatalog::Find`）。主机目录须列出 Legacy 可寻址的全部槽，包括虚拟端点。配置数量只用于判断 Legacy 单槽模式，由 `IsLegacySingleSlotConfiguration` 统一表达。不新增最大槽号字段。
- **兼容性**。默认目录连续且与配置数相等时，接受集合不变。-1 仍只用于 Voice/SMS 清除，`InvalidSlot` 错误码和检查顺序保持不变，`THREE_SLOT_COUNT` 的可见性兼容保持不变。全部使用点见[槽合法性表](SIM_Multisim_Source_Architecture_Detailed_Design.md#slot-legality)。

<a id="ae-04"></a>

## AE-04 计数/槽号门禁的范围

- **决策**。结构检查增加六类针对性规则：Legacy 槽/卡数宏、以卡数命名的常量、以字面量写出的槽值、稠密身份运算（`simLegacySlotId_`/`simLegacySimId_` 的加减或下标）、在目录外读取 Legacy 容量度量、卡数与字面量比较。只匹配名称明确表示卡、槽或激活数量的写法（如 `activeSimCount`、`maxSlots`、`slots.size()`），其他长度、重试次数、Port 序号和按槽键的 map 访问不受限制。例外按“规则 + 文件 + 标识”逐条登记，由架构维护，开发人员不维护白名单。
- **不宣称的范围**。门禁只做文本扫描，不禁止数字 2/3/4 本身，也不能证明计算出的值不是隐藏的固定数量。已知漏检的写法包括：`std::min(units, 3)` 一类截断、`std::bitset<4>`、名称不含数量词的计数器、以 `[slotId]` 下标访问的 Legacy 式稠密数组，以及 `slotNum`、`portNumber` 一类名称（门禁把它们视为编号，不视为数量）。行为由参数化测试和负控保证。

<a id="ae-05"></a>

## AE-05 留给产品与后续任务的事项

- 实际产品的激活上限、合法组合、互斥关系，端点是否必须经 Port 激活，以及启动占用和能力上报的真实来源，由产品证据决定（OPEN-PRODUCT）。
- 启动占用证据与 Account 已接纳的 active 账户如何对账，由 P3.1 定义；在此之前两者不交叉校验。
- `AdmitActivationBeforeDevice` 是角色冲突准入的占位，在产品并发策略确定前保持不准入。
- P3.1、P5.x 与角色任务需遵守的约束写在任务 JSON 的 `multi_card_contract` 字段，在[可领取任务视图](../../SIM_Claimable_Tasks.md)中可见。
