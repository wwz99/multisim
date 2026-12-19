# SIM 多卡重构架构快速指南

## 1. 为什么重构

原实现把账户、默认角色、主卡、卡运行、设备操作和生命周期集中在
`SimManager`、`MultiSimController` 等对象中。`slotId` 同时承担逻辑位置、
路由、权限和账户数组下标，增加卡形态或并发恢复时容易跨模块耦合。

重构目标是：让开发人员按业务对象定位代码；让每类业务事实只有一个
Owner；将业务准入、卡协议、设备执行和对外兼容分开；同时保持旧 API、
错误顺序、存储格式、通知行为和已批准兼容契约。最终目标仍是
`services/multisim/` 完整替代 `services/sim/`，不是长期维护两套生产实现。

<a id="owners"></a>

## 2. 整体架构

```mermaid
flowchart LR
    Client[旧 API / Core / CMI / 回调]
    C[Compatibility<br/>旧入口与输出]
    H[Assembly<br/>创建、发布、生命周期]
    O[Request<br/>关联与完成机制]
    T[account<br/>账户、绑定、资料、激活]
    A[role_assignment<br/>Primary、Data、Voice、SMS]
    R[card<br/>卡应用、Session、Records、安全]
    D[device<br/>Radio、物理资源、执行资格]
    Store[Provider / 参数 / 其他外部存储]
    HW[RIL / HDI / 卡硬件]

    Client --> C --> H
    H --> T
    H --> A
    H --> R
    H --> D
    C --> O
    O --> T
    O --> A
    O --> R
    T <--> A
    A --> D
    R --> D
    T <--> Store
    D --> HW
```

一级源码目录固定为五组：

| 目录 | 负责 | 不负责 | 主要调用关系 |
| --- | --- | --- | --- |
| `account` | 订阅账户、绑定、资料、active 与账户发现/激活事实 | 卡应用会话、设备资源、角色策略 | 接受 Card 观察，向 Role Assignment 提供合法绑定/资格；使用所属 Store Adapter |
| `role_assignment` | Primary、Data、Voice、SMS 角色，写集、冲突准入和业务重试 | 账户身份、卡协议、物理资源所有权 | 从 Account 验证目标；通过窄端口请求 Device/Radio |
| `card` | 卡应用、Session、PIN/PUK、EF/Records、Profile 卡侧操作 | 账户身份、默认角色、共享设备域所有权 | 使用 Device 资源资格；向 Owner 返回卡结果和效果证据 |
| `device` | Radio、资源键、资源屏障、执行资格、设备结果接纳 | 账户绑定、角色选择 | 执行 Card/Role Assignment 的合格请求；RIL/HDI 适配归此边界 |
| `infrastructure` | 旧接口兼容、公共请求机制、模块装配、导出与生命周期 | 业务事实、业务重试、业务专属 Adapter | `compatibility` 接外部；`request` 为 Owner 服务；`assembly` 创建唯一对象图 |

前四组以业务责任命名；`infrastructure` 只承载真正跨业务的技术机制，
不得把业务专属 Adapter、状态或重试搬进公共池。

<a id="identity"></a>

## 3. 核心业务对象

| 对象 | 含义 | 关键关系 |
| --- | --- | --- |
| Slot / Port | 兼容入口或产品可用的接入位置 | Slot/Port 不是账户的永久身份；同一逻辑位置可空、换卡或重新连接 |
| Account / Subscription | 系统持久识别的通信账户及其资料 | Account 可能有 Current 或 Historical 视图；未绑定时仍可查询历史资料 |
| CardApplication | 当前卡或 Profile 上可执行操作的应用实例 | 安全、EF、Records 和 APDU 使用独立 Session |
| Binding | Account 与当前 Slot/Card Application/来源之间的有效关系 | 由 `account` 唯一写入；卡、位置变化会使旧关系失效 |
| Role | Primary、Data、Voice、SMS 等业务职责 | 由 `role_assignment` 根据合法 Account/Binding 接纳，不等同物理卡 |
| Owner | 某类业务事实的唯一写者 | 兼容层、Store 和请求机制只执行计划，不获得事实写权 |

### 业务身份与内部实现身份

`slotId`、`simId`、`cardId`、ICCID、`SimSubscriptionId` 和内部请求 ID
不能随意互换：

- 旧 API 仍可以使用 `slotId`；内部业务围绕 Account、Binding、Session 或
  SimResourceKey 表达目标。
- **稀疏 `simId` 是合法输入**，不能用 `simId - 1` 假定稠密数组，也不能从
  行顺序重建身份。
- `SimSubscriptionId` 表示业务账户；Card Session 表示一次当前卡应用访问；
  `epoch/request/step/attempt` 表示内部请求和代次。
- `cardId` 只在其提供者语义明确时使用；ICCID 是可缺失的匹配/协议属性，
  不自动等于跨删除、跨设备永久身份。

Primary 的 Core/Manager 接线、偏好写权和三条 Radio 分支见
[Linux Host Primary 替换](SIM_Linux_Primary_Replacement.md)。

<a id="mechanisms"></a>

## 4. 必须理解的机制

### 唯一写权

每个字段组、参数键、绑定或角色都有明确 Owner。初始化、重载、后台回写、
恢复、厂商入口、查询派生写入也必须进入同一写权闭包。Store、Repository、
Adapter 和 Infrastructure 不因为执行持久化就拥有业务决策权。

### Binding 与 Owner

Binding 是 Account 对当前有效关系的受控投影。操作发起时保存原 Owner、
Binding、epoch、request、step、attempt、Session 和传输关联；执行时由原域
重新核对。迟到结果只可结清原责任，不能污染新卡、新账户或新请求。

### 请求与业务责任

`infrastructure/request` 只保存请求过程、步骤和完成技术状态。真正的业务
进度、重试资格和事实接纳分别属于 Account 或 Role Assignment；卡操作归
Card；设备结束归 Device。不要把 Request 变成中央业务控制器。

### Session、Store 与晚到结果

Session 管卡应用的有效代次，SimLoadSession 管 EF/Records 的加载轮次。换卡
或受影响 Refresh 使对应旧关联失效；不受影响的成员可继续完成。Store
结果必须按目标行、字段和原票接纳，Unknown 或部分效果不能因返回值相同而
伪装为成功。

### Radio、设备命令与资源

调用返回、等待结束、业务效果、通道关闭和真实设备结束是五件不同的事。
Device 的 `SimResourceBarrier` 只约束接入同一模块实例的发令路径；未取得
设备结束证据时不得释放资源、安全重试或宣称硬件静止。Core 继续拥有共享
RIL，SIM 不复制或停止宿主 RIL。

激活容量也由 Device 准入：主机声明计数池和合法组合，`SimActivationCapacityAdmission`
在同一屏障内原子预留，只读评估不授予资格。配置数量、激活集合、在途预留、
最大容量和实际 Port/Modem/Radio 资源分开，槽值合法性只看槽目录成员。
[激活容量契约](reference_archive/architecture/SIM_Target_Architecture_Design_v1.2.md#activation-capacity)

### Stop / Drain

Stop 先阻止新接纳，再排空 Owner、Store、请求和设备责任。`Drained` 不能仅
由本地队列清空、ChannelId/AID 清零或等待线程结束证明；仍有 Unknown
设备效果时必须保持核对/隔离状态。资源创建者与业务 Owner 共同参与关闭，
销毁顺序不能绕过共享 Core/RIL 生命周期。

Linux Host 装配开发固定复用 `CreateSimServiceModule` → `CreateCoreSimModule`
这一唯一 Target 图；Manager 只在 Core 侧做薄映射。Host 先发布到
`CoreServiceSim` 和 CMI，再允许当前支持入口；关闭顺序是封口、等待已接纳
消费者、真实 Module/Manager Drain、撤发、释放图，最后才建立下一代。
CMI 发布令牌绑定 Manager 对象和控制块，旧实例不得撤销后继发布。Drain 失败
或设备/Provider 效果未决时保活旧图及端口，不得重新发布。

<a id="primary-flow"></a>

## 5. 代表性流程：发现账户并执行 Primary

```mermaid
sequenceDiagram
    participant R as card/Device observation
    participant T as account
    participant A as role_assignment
    participant D as device/resource
    participant C as compatibility
    C->>R: SetPrimarySlotId(slotId)
    R-->>T: 当前卡与 Session 观察
    T-->>C: 解析 Subscription/Binding
    C->>A: Primary 请求 + 原 Binding
    A->>A: 固定写集、冲突准入、计划
    A->>D: 已授权 Radio 步骤
    D->>D: SimResourceBarrier + 设备票
    D-->>A: 设备结束/Unknown 证据
    A->>A: 按原效果和版本接纳
    A-->>C: 原回调、错误和通知
```

这条链路不能由 Compatibility 直接改设备，也不能让 Card 或 Device 写
Account/Role 状态。号码修改、EF、Records 和 eSIM 同样先确定原 Owner 和
Session，再执行窄适配。

<a id="cross-feature"></a>

## 6. 跨能力边界

- 普通/低优先级 eSIM File、ARA-M 通道和 Radio 共享资源域时必须按真实域验证。
- eSIM Profile 协议与库存归 Card；已接纳绑定归 Account；偏好归 Role
  Assignment；高层 66250 任务不在 Core 中复制。
- vSIM、通信共享和多端点使用相同分类关系，但相同对象模型不证明相同产品
  能力。端点可达、端点实例、Account Binding 和角色资格分别接纳。
- SIM 不拥有通信共享、IMS、网络或数据服务的全局状态机。

<a id="contracts"></a>

## 7. 开发者必须遵守的架构约束

1. 对外接口只在兼容边界解释 `slotId`、错误和 DTO；内部业务不暴露
   “位置等于身份”。
2. 稀疏 `simId` 合法；不得假定连续数组或用行号重建账户身份。
3. 状态只由明确 Owner 修改；技术 Store、缓存或公共请求不成为第二写者。
4. 业务模块只依赖对方窄契约，不穿透到具体 Service、Adapter 或聚合。
5. 不在 `infrastructure` 新建中央编排、全局身份映射或业务状态池。
6. 晚到结果不得复活已完成请求、写新对象或重复通知。
7. 未证明资源静止时不释放、重试或重建资源；停止与等待返回分开验证。
8. 保持 Legacy/Target 独立构建和业务写权边界，Host PASS 不证明产品接入。

下表仅摘录已生效的行为边界。按任务运行 `task_board.py --decision <编号>` 核实范围。LD 分流另见[风险记录](SIM_AI_Decision_and_Risk_Record.md)。

| 决策 | Target 合约 |
| --- | --- |
| CD-01 | 未知 ICCID 设置标签返回参数错误，不对 Provider 做无意义成功写入 |
| CD-02 | 无当前 Binding 时 IMS Preference 读写拒绝，不访问 Provider |
| CD-03 | 号码设置与独立回写在执行时固定原账户/Binding/Session；迟到结果不写后继账户 |
| CD-04 | Current/Historical 允许稀疏 simId；合法 Historical 不因行号丢失。稀疏存在、真缺行和身份未读的写后效果按 LD-01、LD-32、LD-33 分开验证 |
| CD-ROLE-01～03 | 合法空槽允许设 Data，占位行不发订阅广播，Voice 与 SMS 默认值分开。产品外部影响另查 LD-05 |
| AE-01～04 | Device 计数池负责原子准入，槽值按目录成员判定，查询容量不预留资源 |

<a id="host-boundary"></a>

## 8. 当前实现与目标设计

| 能力 | 当前结论 |
| --- | --- |
| AF-1 / AF-2 M1～M9 架构框架 | `AF2_M9_ARCHITECTURE_READY`，已有 Host 组件、样板和静态护栏证据 |
| 多卡激活演进契约 | `MULTISIM_ACTIVATION_EVOLUTION_ARCHITECTURE_READY`，容量准入和槽合法性规则已有门禁。四卡激活业务未实现 |
| 剩余 SIM 业务 | [任务和行为事实](SIM_Claimable_Tasks.md#statistics)按不同维度统计，不能相除推算完成率 |
| 生产写权 | WU-01～WU-09 仍为 `LEGACY_ACTIVE` |
| 产品装配 | Provider、RIL/HDI、Core/SA/IPC、OHOS 构建、SO/ABI/CFI、设备和卸载仍分别验收 |
| 设计状态 | 经 AF-1 签收的核心约束直接适用；跨形态、外仓和产品缺口仍分别标注 |

### 独立 SIM 共享库

`tel_sim_service` 是独立产品构建入口。默认 Legacy 产品继续由原 CoreService
装配。私有 `CreateSimServiceModule` 返回同一构建版本使用的模块操作句柄，导出表仅
允许工厂和适用工具链符号。后续依赖方向为 Core → SIM → 公共运行库。SIM 从宿主
注入端口，Core 持有共享 RIL。关闭方保留原完成路径，排空后释放原工厂控制块。
Host 已支持实库编译和跨 SO 测试，原生 OpenHarmony SO、产品 ABI/CFI 和正式装配各自验收。
[私有接口](../services/multisim/infrastructure/assembly/exports/sim_service_module.h) · [执行状态](SIM_Refactor_Execution_State.md#current-status)

Linux 替换设计采用同一份真实 CoreServiceSim/CMI 消费源码和两个独立 GN 配置。
Legacy 复用生产源码闭包，Target 经测试树中的 Linux Host Manager 适配器（`TargetImsManager`）进入常驻 SO。
该适配器和 Host 端口只用于 Linux 验证，不是产品适配；正式 `ISimManager` 生产适配器、原生 SO 装载和 ABI/CFI 归 P6.2-T01、P6.3-T02。
业务增量继续按原 Owner 实现。
[生产宿主集成设计](reference_archive/architecture/SIM_Linux_Host_Integration_and_Replacement_Design.md) ·
[CMI IMS 读取替换入口](SIM_Test_Engineering_Developer_Guide.md#linux-ims-replacement)

默认角色的内部 CMI 入口经同一 Manager、Factory 和 SO 接入 Assignment。Data 保存逻辑槽，
合法空槽也可设置，参数调用完成后按兼容契约更新槽。订阅广播需要有效账户身份。
Voice 与 SMS 各自保存可选订阅偏好。Voice 未设置时无默认槽，SMS 未设置时回退到首个
激活槽，回退只发生在查询时。查询 SIM ID 经过当前 Account/Binding，稀疏 ID 保持原值。
既有权限入口仍由原兼容层处理。
[默认角色契约](reference_archive/architecture/SIM_Linux_Host_Integration_and_Replacement_Design.md#cmi-default-role-contract) ·
[默认角色开发与验证](SIM_Test_Engineering_Developer_Guide.md#linux-default-role-replacement)

详细推导、完整逐文件映射、SIM/WU 清单和兼容批准记录统一在
[参考资料入口](reference_archive/README.md)，日常开发不需要先通读。
