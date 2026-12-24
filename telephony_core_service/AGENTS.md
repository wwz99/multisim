# telephony_core_service 开发与架构约束

适用于 OpenHarmony telephony_core_service 部件的生产、测试、构建和文档。第 5～7 节中的 SIM 迁移专项要求仅适用于 SIM 重构及相关代码。

## 1. 开发任务入口

- 开始前读取适用的 `AGENTS.md`，确认分支、Git SHA、工作区及授权范围。从当前源码核对生产调用链、数据流、接口、构建和测试。
- 新特性先明确需求、对外行为、Owner、正常与失败场景及并发验证。改变架构时核对职责、依赖、写权和演进成本。构建与性能改动以实际链路和测量为依据。
- 缺陷先复现并区分生产、测试设施与环境问题，修复根因并增加可验证的回归。说明影响及未验证风险。

## 2. 通用开发约束

### 2.1 接口与依赖

- 优先局部修改并复用现有实现、架构和测试设施。依任务授权保持公共 API、ABI、IDL、数据格式和兼容行为，接口变更前须分析所有生产消费者。
- 保持 GN target、visibility、include 和对象构造关系一致，禁止循环依赖或扩大 `public_deps` 暴露私有实现。跨模块用稳定窄契约。
- 公共能力须有明确职责、使用场景、维护责任和复用依据。禁止通过总 Service、万能 Manager、公共池、重复业务逻辑或无效抽象掩盖职责。

### 2.2 并发、资源与验证红线

- 并发和异步改动须明确请求身份、唯一状态写者、结果与迟到回调处理、失败/取消/重试责任和资源真实结束条件。明确 Stop、Drain 与销毁顺序，分别验证返回、回调、真实设备结束及释放。
- 禁止用绕行或改断言掩盖缺陷，禁止为通过检查削弱输入、权限、边界、失败处理或同步保护。禁止随意修改 Golden、降低门禁和伪造结果。

<a id="multisim-cpp"></a>

### 2.3 MultiSIM C++ 编码规范与规则路由

`services/multisim/` 中新增和修改的 C++（含测试）MUST 遵守[编码规范](docs/MultiSIM_CPP_Coding_Standard.md)。名称 MUST 表达实际业务语义，策略布尔参数 MUST 让调用点可读。指针、资源或回调变更 MUST 核对 Ownership、Nullable、存活和最终释放，禁止机械判空或滥用 `shared_ptr` 掩盖根因。

| 触发条件 | 必读入口 |
| --- | --- |
| C++、命名、接口 | [命名](docs/MultiSIM_CPP_Coding_Standard.md#naming)、[C++ 接口](docs/MultiSIM_CPP_Coding_Standard.md#cpp)、[注释](docs/MultiSIM_CPP_Coding_Standard.md#functions) |
| 业务归属、GN、宏、服务拓扑 | [架构快速指南](docs/SIM_Architecture_Quick_Guide.md)、[依赖与宏](docs/MultiSIM_CPP_Coding_Standard.md#architecture)、[影响分析](docs/MultiSIM_CPP_Coding_Standard.md#compatibility) |
| Nullable、Ownership、资源、异步、关闭 | [生命周期](docs/MultiSIM_CPP_Coding_Standard.md#lifetime) |
| 并发、跨边界可变状态、Singleton | [并发与状态](docs/MultiSIM_CPP_Coding_Standard.md#concurrency)、[生命周期](docs/MultiSIM_CPP_Coding_Standard.md#lifetime)。跨边界状态并读依赖与影响分析 |
| 头文件、作用域、静态存储、注册、链接 | [头文件与链接](docs/MultiSIM_CPP_Coding_Standard.md#headers)。静态共享与工厂实例并读并发和生命周期，注册或变更链接并读依赖与影响分析 |
| 动态加载及符号代理 | [动态代理专项](docs/MultiSIM_CPP_Coding_Standard.md#dynamic-loading)，并读头文件、依赖、并发、生命周期和影响分析 |
| 输入、权限、Buffer、运行日志 | [运行时安全](docs/MultiSIM_CPP_Coding_Standard.md#security) |
| 契约、重构、IPC | [行为兼容](docs/MultiSIM_CPP_Coding_Standard.md#compatibility)。IPC 并读运行时安全，SA、IPC 拓扑变更并读依赖 |
| 缺陷修复、高风险变更、测试 | [测试质量](docs/MultiSIM_CPP_Coding_Standard.md#testing)、[测试工程指导](docs/SIM_Test_Engineering_Developer_Guide.md)。测试辅助类型 MUST 遵守[测试命名规范](services/multisim/test/docs/Test_Naming_Convention.md) |
| AI 工作、敏感资料或不可信内容 | [AI 围栏](docs/MultiSIM_CPP_Coding_Standard.md#ai)、[AI 注释要求](docs/MultiSIM_CPP_Coding_Standard.md#ai-comments)、[数据安全](docs/MultiSIM_CPP_Coding_Standard.md#ai-data) |
| MultiSIM 文档或锚点变更 | [文档引用一致性](docs/MultiSIM_CPP_Coding_Standard.md#document-references) |
| 新建、复制或拆分 C/C++、GN/GNI | [文件与版权](docs/MultiSIM_CPP_Coding_Standard.md#new-files) |

分析、评审和修改按实际命中取并集。首次检查相关源码后和最终修改前 MUST 复判并补读。高风险变更同时匹配验证，纯只读评审仅按其实际授权取证。

<a id="team-development"></a>

## 3. MultiSIM 团队并行开发约束

适用于 `services/multisim/` 的业务迁移和维护。操作方法见[开发指导 §业务入口](docs/SIM_Development_Guide.md#business-entry)和[测试工程指导 §跨 SO 调试](docs/SIM_Test_Engineering_Developer_Guide.md#cross-so-debug)。

- 业务条件、状态转换、角色选择、Binding 资格、持久化顺序、失败补偿和结果提交 MUST 归对应业务 Owner。Assembly（`SimModule`、Factory、SO 私有接口）只负责装配、注入、转发、调用租约、宿主生命周期、资源接纳协调和关闭排空，禁止新增业务判断。Adapter 禁止代行业务 Owner 的领域策略。
- 新业务 MUST 先复用已有入口、Owner 和 Request/Completion、ResourceBarrier、Stop/Drain 机制，禁止另建业务对象图或资源管理机制，禁止无实际资源冲突依据的全局串行化。只有确需跨 SO 的新入口才扩展 `SimServiceModule`。修改公开 API、IPC、IDL、广播或 `ISimManager` 虚表须单独授权。
- [共享文件清单](docs/SIM_Migration_Tasks.json)中的 Assembly、SO 私有接口、公共框架和门禁文件，修改时 MUST 在设计和提交说明中写明影响面，并由独立 AI 会话按[审核原则](docs/SIM_Architecture_Decision_and_AI_Authority_Guide.md#ai-review)逐项核对。证明不了没有放宽就 MUST 恢复原样，然后继续工作。核心多卡架构契约默认保持不变。
- 任务授权内的改动，符合有效架构围栏、仓库规范和行为契约，通过适用检查并经独立 AI 会话接受后，由开发人员直接推送 main，禁止因等待特定人员而停下。本仓文档和台账中由某角色评审或复审的要求，由独立 AI 会话按该角度核对。编写会话 MUST NOT 审核自己的改动。[保留事项](docs/SIM_Architecture_Decision_and_AI_Authority_Guide.md#ai-review)保持原样。普通业务任务禁止借机扩大公共框架职责或改变公共架构契约。
- 改生产代码前 MUST 先写短设计并通过 `task_board.py --task <任务编号> --check-design`。实现偏离设计时先更新设计再继续。
- 认为架构围栏不合理时 MUST 立即按[围栏异议](docs/SIM_Architecture_Decision_and_AI_Authority_Guide.md#fence-objection)提醒并登记，架构负责人确认具体方案前禁止修改或绕过，不受影响的工作继续进行。
- 交接基线之后，正常 Target 修改由结构规则、测试和评审保护，禁止为业务修改新增源码演进回放或哈希冻结清单。[历史证据、架构规则和负控](services/multisim/test/cases/architecture/README.md)、Legacy 基准和 Oracle 批准差异属于保留事项，默认不改，禁止通过修改门禁、放宽 Oracle 或修改 Legacy 掩盖违规。
- 业务开发中发现公共框架缺陷时，MUST 先给出最小复现、证据和归属判断，按[围栏异议](docs/SIM_Architecture_Decision_and_AI_Authority_Guide.md#fence-objection)登记，或由拥有该文件的任务修复，禁止在业务任务中自行重构公共机制。

## 4. 测试与质量

- 优先使用真实生产入口与实现。Fake/Mock 只隔离外部依赖。测试辅助代码放在测试工程，生产接口按业务职责设计。
- 涉及并发或生命周期时验证异常、在途任务和最终释放。执行与改动相称的构建、回归及可用的内存、泄漏、未定义行为或竞态检查。
- MultiSIM 修改涉及卡数量、拓扑、业务身份、激活容量、角色候选或设备资源时，MUST 执行适用的多卡参数化测试和工程门禁。按影响覆盖超过四个端点、超过两个 eSIM 端点、稀疏 `simId` 和槽号、配置与激活数量不同、动态角色候选集、Radio 协议成员与卡数量解耦、会话换代及旧回执隔离。现有用例与门禁见[多卡测试](docs/SIM_Test_Engineering_Developer_Guide.md#multi-card-tests)，缺失的专项测试由对应任务补齐。
- 区分 Host、原生平台、真机和产品环境。记录实际证据及未执行项。

## 5. SIM 多卡重构专项约束

MultiSIM 重构的工程边界是 `telephony_core_service`，核心生产修改范围是 `services/multisim/`。目标是用新的 MultiSIM 架构替换 `services/sim/`，保持 Legacy 已定义的对外业务行为，使职责、写权和依赖可核查。重构范围限于 SIM 替换及必要的部件内集成。分别确认 Legacy 生产实现、Target 设计及实现、Host 证据、产品接入和写权迁移。

演进目标是在设备能力和产品策略允许时支持 2pSIM + 2eSIM 全部激活，并可扩展到 2pSIM + NeSIM 的配置与激活，无需随卡数量或激活容量增加而重构通用架构。

### 5.1 业务职责和架构不变量

- 一级源码目录固定为 `account`、`role_assignment`、`card`、`device`、`infrastructure`，职责见[架构快速指南](docs/SIM_Architecture_Quick_Guide.md)。`test/` 和 `tools/` 为工程支撑。禁止按 Domain、Application 等理论层替换业务一级目录。
- Target 通用生产代码禁止固化 pSIM/eSIM 数量、激活数量及其上限或特定槽号。产品限制须有明确的产品配置、设备能力或已批准的兼容契约依据。
- 已配置身份集、当前激活身份集和设备资源 MUST 分别建模。禁止在配置数、激活数、合法 Slot/Port 集合、最大激活容量、Modem 数、Radio 资源数和设备协议成员数之间作隐式推导。槽位合法性按设备和产品定义的合法槽位集合判断，禁止用配置数判界。
- 每类业务事实只有一个 Owner。Account、Binding、Card Session、Role、Device Resource 各守其边界，禁止多处维护激活容量或设备资源事实。
- 激活资格、容量及合法组合 MUST 统一依据设备能力和产品策略确定。并发激活时，资源校验与接纳须保持原子性，禁止仅凭事先查询的剩余容量放行。设备侧 MUST 复用 `SimActivationCapacityAdmission` 与 `SimResourceBarrier` 的计数容量准入，禁止另建激活资源管理或全局激活锁。契约未明时按既有架构裁决流程处理，禁止自行假定。
- 区分 eSIM Profile、Port、Account、Binding、Slot、`simId` 和 Card Session，禁止按槽号或标签推断 eSIM 类型。`simId` 和合法槽号均可稀疏，禁止按稠密数组或下标推导身份。
- 跨业务只用窄契约。Store、Adapter、Request 和 Infrastructure 禁止成为第二写者。Request 提供关联和完成机制，Assembly 负责装配，业务调度和规则由对应 Owner 负责。
- 异步回执 MUST 关联原请求，由 Owner 核验原业务身份和会话代次。迟到结果及因换卡、Profile 切换或会话换代失效的回执只结清原责任，禁止污染新账户、新 Binding、新会话或后继请求。
- 确认真实设备结束前禁止释放资源或承诺安全重试。Core 持有共享 RIL，SIM 不复制或擅自停止宿主资源。

### 5.2 Legacy 与 Target

- 正式替代前 `services/sim/` 保持生产维护，包括特性、缺陷、安全、稳定性和必要的产品兼容性调整。
- 禁止修改 Legacy 生产代码来迁就 Target，禁止添加 Legacy 生产 Test Seam 或为测试归一改变历史行为。正常修复涉及 Target 已覆盖业务时须评估一致性和迁移影响。
- 确需修改部件内 `services/multisim/` 之外的生产代码时，MUST 说明必要性、最小范围，以及对既有业务行为、接口、ABI、性能、资源所有权和占用的影响，并提供实际验证证据。禁止将 Host 专用协调机制无条件引入默认生产路径。
- 已批准的兼容行为须保留，禁止复制 Legacy 未定义行为。对未初始化读取等历史缺陷做确定性修正时，MUST 记录原因、外部消费者影响及必要的架构裁决。SIM 内部测试只证明其覆盖范围，外部消费者兼容性须按实际证据确认。
- 生产写权迁移须有明确授权和完整验证，正常维护授权仅覆盖对应维护任务。
- AI MUST 按可信基线中 `decision_register.governance.delegation` 的范围应用 L0～L3 分级。优先保持已定义行为，禁止复制未定义行为。职责稳定、身份正确、最小影响、证据可复核。授权内的风险选择 MUST 在 `ai_decisions` 追加依据、误判风险、反例与回退，按[权限指南](docs/SIM_Architecture_Decision_and_AI_Authority_Guide.md#delegation)生成[风险记录](docs/SIM_AI_Decision_and_Risk_Record.md)。仅 LD-28 指定追加免逐次事前许可，交付时由独立审核核对。
- 人工裁决仅认可信基线中的 formal_decisions 和有效 APPROVED resolution。AI MUST NOT 改写批准、扩大权限或以自己的记录批准外部行为差异。仅暂停未授权的争议分支，继续无关工作。

### 5.3 外部消费者与 Linux Host

- `telephony_cellular_data`、`telephony_call_manager`、`telephony_cellular_call`、`telephony_ril_adapter`、`telephony_data` 等独立仓库作为外部消费者或依赖，只读分析。未经用户对相关变更明确授权，禁止修改其生产代码、测试、构建配置、分支及 Git 交付状态。
- 使用既有接口、广播、通知和回调契约完成替换。禁止以外部消费者修改业务逻辑作为 Target 正常工作的条件。兼容问题优先在 MultiSIM、现有兼容适配层或本部件合法宿主边界内处理。现有契约无法满足时登记待裁决事项。
- Linux Host 复用真实 SIM 生产代码及调用链，以可控替身模拟外部平台、设备和组件交互。禁止为验证 MultiSIM 而建设独立组件的完整 Host 编译环境或改造外部消费者生产逻辑。按第 4 节区分 Linux Host、原生产品和真实设备证据。
- AI MUST 遵循用户授权范围。范围外发现保留必要证据，按实际依赖判断是否阻塞当前任务。禁止自行扩大范围或将无必要依赖的工作设为硬前置。外部组件的 Host 编译问题不得阻塞无依赖关系的 SIM 业务。

## 6. SIM 重构开发和迁移

- 按第 3 节复用公共机制，优先复用 Account、Assignment 和 Session。新增能力明确唯一写者和实际写入位置。
- 生产迁移须覆盖初始化、重载、后台任务、恢复、厂商入口及查询回写。Legacy 与 Target 禁止同一业务事实双写、同一设备命令双发或同时负责重试。
- 分开记录架构设计、Host 实现、生产接入、写权切换和产品验收。仅以实际证据报告产品能力完成情况。
- eSIM、vSIM、通信共享和多端点按实际协议、资源与事实归属设计，禁止机械复制 SIM 状态机、为新增 eSIM 复制业务流程或为单张卡新增公共状态机。

## 7. 文档与 OpenHarmony 交付

- SIM 迁移从[开发入口](docs/README.md)领取。按任务编号查[任务 JSON](docs/SIM_Migration_Tasks.json)，使用[统一 AI 提示词](docs/SIM_Migration_Overview.md#ai-task-prompt)。领取、交接和推送统一使用 `deliver.py`，步骤见[领取说明](docs/SIM_Developer_Task_Onboarding_Guide.md#claim)。
- 维护模块导航、架构职责、开发与验证方法、对外契约。详细历史、证据及台账按需保存在工作仓。
- 向 `openharmony/telephony_core_service` 交付以官方代码、构建和评审为准。只迁移已审核且有持续维护价值的代码和文档，保留必要架构、接口及测试说明。核对路径与依赖，交付内容须可离开个人仓使用。官方构建、测试和审查独立完成，官方主线推送须有明确授权。

## 8. 交付与 Git 管理

- 复查完整 Diff、授权范围、Owner 与依赖、接口行为、异步并发及释放。确认验证范围与证据一致，更新必要文档并记录未完成项。
- MultiSIM 任务的提交说明 MUST 带任务编号和阶段，由 `deliver.py submit` 审核并推送。其他改动按根规则与本次授权提交和推送。只暂存本次文件，保护用户改动，禁止强推和绕过分支保护。
