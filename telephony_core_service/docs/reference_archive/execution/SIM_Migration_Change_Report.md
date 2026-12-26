# 2026-12-20　自主决策与交付验证

比较基线 [6617af3b5](https://github.com/zjuluowu/multisim/tree/6617af3b5aed68f70c57d43125e0cb40c662c92b/telephony_core_service)。[上次上下文测量与复核](https://github.com/zjuluowu/multisim/blob/6617af3b5aed68f70c57d43125e0cb40c662c92b/telephony_core_service/docs/reference_archive/execution/SIM_Migration_Change_Report.md)按原版本留存。开发时使用[任务板](../../SIM_Claimable_Tasks.md#decisions)和[自主决策与风险记录](../../SIM_AI_Decision_and_Risk_Record.md)。

## 本次范围

授权版本 2026-12-20.1 将九项分流到 L2，保留三项人工判断。LD-05 只保留 CellularData 产品联验，LD-11 涉及 IMS 身份信息，LD-15 涉及 eUICC 与设备标识关系。LD-16 先补写本机号码的回调测试。历史状态、正式批准、生产写权、业务断言及 Oracle 均不变。

| 规则 | 依据和可能的误判 | 验证重点 |
| --- | --- | --- |
| LD-01、32、33 | MultiSimController 的名称、号码、激活写入顺序不同。把稀疏 ID 误当缺行，或把占位行误当有效账户，可能引起误写和重复通知 | 分入口验证身份、部分效果、拒写、重试与通知。实际差异保留原报告和独立审查 |
| LD-02、23 | TopologyService 的逐列归因与卫星激活的进行中标志都涉及未结责任。提前释放会放行并发操作 | 原票、真实终止、晚回、预留和 Drain |
| LD-03、04 | SimStateHandle 的日志映射、状态投影与状态查询序号承担不同职责。缺卡后旧回包可能重新发布就绪 | 核实枚举、代次和广播次数，旧组件复审不证明个性化锁已经通过 |
| LD-08、09 | SimFileVoiceMail 修改临时字节却提交旧字符串，SimFile::ProcessSetMbdn 的镜像字段对调。仅看内存结果可能漏报 | 比对实际写卡载荷、回读、旧记录和失败路径，不授权存量修复或产品切换 |

实际选择在相应任务的 ai_decisions 追加。未实施上述业务修正。规则若被反例推翻，按[追溯流程](../../SIM_Architecture_Decision_and_AI_Authority_Guide.md#delegation)追加 REOPENED、撤回完成声明并核查同版本使用方。已写卡或已发布的效果需逐项对账，不能仅靠回退代码撤销。

## 实测边界

- 对照两版任务板，67 张卡的阶段准入、依赖、允许路径及组件复用范围相同。12 张可领取卡均无上述三项人工争议。P2.1-T01 原组件 T3、T4 保存到 admission.component_review，整卡状态仅为部分完成。迁移检查还原原记录与冻结台账逐字段核对，伪造进度仍会失败。
- 七组工程自测 193 项通过。完整性、文档引用和裁决一致性通过。历史分支 3fab21408 回放仍检出 10 条 GOV-02、6 条 GOV-04。未引入新批准，候选授权在基线更新前不能生成本次风险模板。
- 九项规则有 22 个验证标记。门禁验证当前版本、报告来源和标记覆盖，无法判定文字陈述是否属实。原行为证据仍为 1 条 BOTH_PASS、1 条 DECISION_OPEN、8 条 TARGET_NOT_IMPLEMENTED。仅核验工程规则，未重跑 C++ 业务、真机和产品测试。
- 相对原基线的变更检查返回 2，涉及任务准入描述、共享测试工具、配置和自主权限。需架构、业务及测试维护角色复核。本记录没有代签。复核本提交时在部件目录运行以下命令，日常检查勿固定历史基线。

```bash
S=services/multisim/test/scripts
T=services/multisim/test/cases/internal/infrastructure
python3 -B -m unittest "$T"/test_{task_board,flow_metadata,decision_governance,behavior_guardrail,ai_delegation,backend_selector,document_references}.py
python3 -B "$S/task_board.py" --check-decisions
python3 -B "$S/test.py" integrity
BASE=6617af3b5aed68f70c57d43125e0cb40c662c92b
SIM_GOVERNANCE_TRUSTED_BASE="$BASE" python3 -B "$S/task_board.py" --check-changes --base "$BASE"
```

## 2026-12-22 合并检视整改

- 账户查询按 Legacy 的卡在位、槽范围和身份加载顺序返回。活动列表使用 Account 的当前投影。解绑经宿主 Store 转发并验证拒写后保持绑定、重试后更新读视图。LD-33 的 Host 查询、拔出未识别卡和身份恢复已登记。 [LD-33 Host 报告](../../../services/multisim/test/docs/evidence/p1_1_t01_ld33_review.md)
- Radio 超时对照使用 Device 的原会话收据。成员与路由对照通过生产 Assignment 和 Device 取得 COMPLETE 的双向交换载荷。三项登记变体在 `eb962d5c4` 上均检出并复原，纯台账提交 `1e616a39f` 的 P3.4-T01 Host 准入通过。D2D-07 外部租约检查分别验证错误身份和原持有者取消。真机回读、厂商端口和下游启用仍待产品与架构确认。
- PIN 补测真实模块入口的旧代应答隔离及 Stop。早回包、超时、重复和迟到应答的跨后端比较仍须覆盖同一业务操作，现有 P6.5-T01 兼容声明保持收窄。
- LD-34 安全边界和特殊 BCD 号码完成 Host 取证。GSM 和 CPHS 使用同一份默认字母表和 UTF-8 编码。补正源码清单和定义行号。空名称的消费端处理与 C-04 完整压缩头的差异仍列为待确认。 [LD-34 Host 报告](../../../services/multisim/test/docs/evidence/p2_4_t01_ld34_review.md)
- 提交 `ea06062bea` 通过 391 项 Target Host 测试，报告 `.host-out/results/sim-sjprd9kl/result.json`。四个编解码、三个 Radio、三个账户场景的双端回归和 Oracle 通过，编解码报告 `.host-out/results/sim-wi37_9tj/result.json`。架构对 43 个 GN 骨架对象的编译通过，报告 `.host-out/results/sim-j7cn_eh2/result.json`。 [双端证据登记](../../../services/multisim/test/docs/evidence/behavior_compatibility/record.json)
- 真实 DataShare 按槽写入、默认标签事实、真实 RIL/HDI、独立 T4 以及共享配置、门禁和任务范围需要相应维护人或架构负责人复核。当前 GN 格式检查在可信基线上也会改写两条产品依赖标签。上游一致性核验需要固定的 Git 对象 `26ab42bff524`。 [任务与待确认事项](../../SIM_Claimable_Tasks.md)

## 2026-12-22 兼容行为确认后的跟进

- Account 发现未提供标签时保留已有标签，Provider 写掩码省略该列。设备参数、卡类型和厂商标签结果仍需接入 Target 产品装配。拔卡沿用按槽清理及原标签、激活列规则，实际 Provider 承接范围继续联验。
- 两类压缩名称头在非零偏移处声明有负载而实际没有负载时，Target 恢复 Legacy 的 `U+FF00`。使用 Legacy 原解码及平台转码源码对照 108 组输入，目标输出逐字节一致，ASan 与 UBSan 通过。
- 三阶段改主卡的 UPDATE 向 RIL 下发各槽拟采用的 Modem 编号和制式能力。Legacy 在每个成功通知到达时更新对应槽的缓存，再在全部成员回齐后发 COMPLETE。当前产品按每张活动卡对应独立 Modem 理解。一次切换仍同时涉及两台 Modem，按整轮互斥处理。实际硬件何时应用和如何确认恢复由设备联验证实。
- 干净提交 `0af7224f21` 的 Target Host 全量 392 项通过。四个编解码和两个账户场景双端零差异，Oracle 通过。更新双端证据并保留真实 Provider、设备和独立评审边界。

## 2026-12-22 无需人工裁决的补充整改

- 修复账户重插时历史缓存的未知标签覆盖 Provider 已有标签的问题。失败用例中 Current 读到空值，修复后读到 `5`，持久化计划继续省略标签列。Target 同时覆盖拔卡标签列及激活列的四种组合，并核对邻槽。
- 复跑三条 Legacy 账户刻画，覆盖历史稀疏身份、查询失败、查询成功但返回空结果和列表隐私裁剪。Target 回归另外验证有足够覆盖证据的空账户快照可清除对应视图，过期快照应保留缓存。公开 IPC 与真实 Provider 仍待产品验收。
- Legacy `SimAdvancedTest.PIN_001` 与 Target `AF2UnlockPin.WrongThenSuccessfulUsesOriginalApiContract` 通过同一业务断言，分别使用各自的真实业务入口。Target 的旧卡错误回执和同卡重复回执专项也通过。完整等待语义的双端登记仍沿用原范围限制。
- 在独立 ASan/UBSan 构建中，单字符国际号码、截断 UCS 头和 TLV 结束标记的原实现通过，三项行为负对照均命中预期失败。受保护的变体配置留待维护人复核。
- 隔离缺陷注入检出了稀疏槽按槽号生成标签、拔卡漏重置激活、活动列表重新过滤有卡、Radio 恢复重复交付、跨阶段忽略能力变化五个反例。对照源码基于 `302f45402`，报告标识 `sim-gvfffaqb`。正式变体登记待维护人复核。
- 被测提交 `e6bd36ca59` 的全量 Target Host 394 项通过，报告标识 `sim-vvg00rj3`。账户有卡查询和拔卡换卡两项双端场景零差异，Oracle 通过。
- 复跑无历史条目写名称、Registry 更新失败重试和账户回调三条 Legacy 用例，报告标识 `sim-3cywharh`。SIM-023 保留待决状态，SIM-032 与 SIM-033 保留 Target 尚未实现状态。

## 2026-12-22 检视意见第二轮修改

- B-09 将目标 Radio 协议的缺回执、漏回包和完成收据检查改为必检。B-02 新增 UPDATE 完成、COMPLETE 尚未发出的 Stop 回归，验证仍隔离原资源，拒绝已应用或缺成员的凭据，设备确认原整轮撤销后只结清原请求。已应用但未确认回退的资源仍须保持隔离。
- E-04 在 Legacy 驱动中分别采集迟到与重复回包后的命令数量和状态。E-01 继续采用原报告允许的收窄声明，历史组合场景用于各端刻画。
- MUT-ACC、B-03、C-05、D-04 和 E-02 共登记九项 Target 变体，隔离执行全部命中对应断言并恢复通过，变体基线 `7ddb51430b`。编解码变体保留长度保护，用错误回退模拟错误行为。 本地报告为 `.host-out/results/review-round2-mutations-7ddb51430/result.json`。
- G-ENG-02/04 让检查器读取可信共享文件归属，补登共享测试场景。G-ENG-03 将其他任务的违规移出当前任务准入，并单列全局违规。G-ENG-05 对本次指出的两条 Radio 观测登记来源并核对报告。G-DOC-01 修正开通道和 CPHS 合约归属。
- 提交 `ca391d1295` 的全量 Target Host 395 项通过，报告 `sim-1qd6nys0`。`3656ff1ad1` 上三个 Radio 场景及 TLV 解析双端和 Oracle 零差异，Legacy 回执专项和账户查询通过。
- A-12 删除没有观测来源的计数，业务约束由真实 Provider 调用次数和账户通知检查，诊断观察器作用域退出时释放。
- 工程技术门禁通过。完整性检查仍报 GN 格式差异，可信基线和候选版本都只改写两个相同的 libxml2 依赖标签。
- A-01/A-03 沿用原检视允许的台账修正方案，保留真实生产输入和按槽写入缺项。B-02 的已应用状态恢复规则继续等待真实回退契约。与历史阶段签收相关的结构规则保持待办。

## 2026-12-22 新阶段的提交和复审门禁

- C-07 / F-PROC-02 在可信基线检查器增加阶段证据校验。新 T3 完成声明需引用先记录刻画的 T2 提交。T2 快照不能包含相对可信基线的新生产实现，候选的任务源码和测试应与 T3 被测版本一致。
- C-08/C-09 / F-PROC-04 对新 T4 完成声明核对复审报告、被测 T3 提交和独立的复审提交人。已有可信 T3 记录的任务仍可补做 T4，历史阶段不重新登记。工程自测覆盖同一提交声称 T2/T3、提前修改生产文件、作者自审、复审之后改源码及补审历史 T3。
- 更新测试 GN 文件中的依赖表达方式，保留 OHOS 所需的 `libxml2:libxml2` 原值，避免格式化器将其改成单段名称。

## 2026-12-23 换槽收尾、电话簿和账户整改

- B-02 在 UPDATE 放行后保留原协议会话、成员和资源租约。Stop 封住新请求，原轮继续发送剩余 UPDATE 和 COMPLETE。调用者等待超时只返回一次超时结果，原轮继续由实际设备回执收尾。确认未发、回执不完整或结果未知仍走原有隔离和对账路径。
- LD-34 将名称和号码解码接入 Target 卡电话簿的定长 ADN 读取。在同一记录中先读名称，再解析 BCD 号码。首次坏名称返回空名称，重读时保留该会话下同一记录的已有有效名称，并接受本次有效号码。合法空名称保留原接口语义。C-11 的内部错误通道区分格式错误和合法空名称，原字符串入口继续沿用既有返回约定。
- A-01/A-02 由 Account 根据 Host 提供的 SIM 布局、卡能力和厂商标签计算新账户默认标签。A-03/A-05/A-06 计算解绑列并要求 Provider 按槽更新，即使当前没有 Binding，也清理该槽的陈旧记录。Legacy Provider 桥复用 `SimRdbHelper::ForgetAllData`。A-11 在 Legacy Host 补充失败时的输出保留验证，正式 Target Stub/Proxy 的临界路径仍需实际产品装配。
- B-10 在发令许可的临界区直接检查原子 Stop 标志。B-11 说明队列状态未知时返回 false，并保留回执供排空后核对。
- B-04、D-02/D-03 的原生 Radio 路由和厂商端口排除在本轮交付之外。Target 账户事实与卡文件操作经 Host 端口装配，产品运行范围以实际接线为准。

## 2026-12-23 撤销账户适配对 Legacy 的修改

- 恢复旧控制器头文件和实现、默认 Core 构建、上游公共 Mock 与单测构建。Core 数据库桥默认直接读 PROP，允许设备端口覆盖。外部换槽通知从现有 Manager 接口进入私有服务，按原会话失效并在首次写库前消费该槽的标签保护。旧控制器和默认写权不变。
- 原生 IPC 用例移到独立的 MultiSIM 测试目标，复用已有 Stub 测试类。旧版涉及控制器和默认构建的结论已失效。详见[原生账户验证边界](../../../services/multisim/test/docs/evidence/p1_1_t01_native_account_review.md)。

## 2026-12-23 单卡资源与测试门禁补充

- B-04 按 ESIMLSICFG 确认的槽到端口映射区分每张卡的资源。单卡切换避免挡住邻卡，协议切换在 CHECK 前锁住全部参与卡。SIMSLOT 对应的 modem 仍由 Radio 观测提供。设备 AT 收发与厂商换槽分支不在本次 Host 证据内。
- G-ENG-05 的反例是测试返回固定值却登记正确的读取方法，以及把同文件删卡写库变异挂在在位查询上。比较器核查关键返回字段的取值来源，证据脚本逐段核查同步调用或事件分发。为防止旧的同名变异报告误记为本次检出，准入同时核对运行时变异定义、原用例、失败断言和恢复记录。影响面和边界见[Host 使用说明](../../../services/multisim/test/docs/Host_Usage.md)。共享装配、Device、账户投影与测试工程改动待相应维护角色复核。

## 2026-12-23 原生账户装配和 IPC 补测（历史方案，已由上节替代）

- A-01/A-02 在 Core 的 `CreateNativeSimServiceModule` 入口绑定真实控制器和数据库。控制器只读入口复用 `persist.ril.sim_switch`、MEP 和 TSTS 配置、`MultiSimHelper` 的卡类型及厂商标签读取，以及已有换槽状态。Account 继续负责标签和清理列的业务选择。
- A-03/A-05/A-06 把原 Host Provider 桥移入 `services/core/src/sim_account_platform_adapter.cpp`，Core 生产 GN 和 Host 引用同一份实现。原生适配器在写库前消费原槽的换槽标记，保持旧清理顺序。数据库所有者与适配器一起存活，控制器释放后事实读取和清理准备拒绝继续使用。
- 本次对 `services/sim/` 的修改仅增加原生装配所需的事实读取和清理准备入口。Legacy 的既有查询、写库和设备命令入口沿用原行为。Core GN 增加适配器所需的生产源和私有头路径，实际选择替换图时使用原生创建入口。
- A-11 为真实 `CoreServiceProxy` 与 `CoreServiceStub` 增加四个原生循环传输测试，覆盖 7/101 稀疏账户、成功空列表、Stub 业务错误到 Proxy 连接错误的映射，以及传输失败时保留输出。测试已登记到 `tel_core_service_gtest`，原生执行证据需要 OpenHarmony 平台。
- 私有 `GetTargetSimId` 经实际 `SetShowName` 调用链的 GDB 返回断点直接取证。四次无效输入的输出均为 0，两次已加载输入分别为 7 和未激活的 101。正常 Host 的六项账户专项和十项 Target 账户专项通过，全量 Target Host 361 项通过。架构和 GN 骨架通过。证据见 [原生账户与私有输出验证](../../../services/multisim/test/docs/evidence/p1_1_t01_native_account_review.md)。

## 开发分支的历史执行记录

2026-12-21，完成 P3.4-T01（原生成员和路由冻结，Device，分支 `feat/p3-4-t01`）的 T2 Legacy 刻画（关闭 `SIM-029` 晚到激活应答阻塞项）、共享 Both 兼容场景与 5 组 `MigrationP34T01.*` Target 专项测试、3 项双端变异守卫、TSan 并发验证及干净提交证据登记（代码/测试提交 `9a22f097484d`）。未修改任何 `services/sim/`、`utils/codec/` Legacy 生产代码、冻结 Golden 或 `services/multisim/device/resource/` Target 生产代码。

- 架构门禁范围外缺口登记：核实 `services/multisim/test/cases/architecture/check_structure.py` 中 `directory_targets("device/radio/...")` 返回空集（因 `SOURCE_GROUPS` 仅登记了 `device/resource/`），经用户确认本轮不改动白名单外架构门禁、不在 `device/radio/` 新增生产文件，沿用 P2.2-T01 模式只读复用既有 `SimResourceRadioRuntime` 完成原生成员/路由冻结 Host 证据闭环；厂商函数指针私有端口（`SIM-OC-003/004/012～016`）保持 `VENDOR_PORT_NOT_STARTED` 待架构门禁放开及 `P7.1`/`P7.3` 承接。
- T2 Legacy 刻画与双端共享场景：新建共享观测场景 [radio_protocol_member_route_freeze_compatibility_scenario.h](../../../services/multisim/test/cases/shared/radio_protocol_member_route_freeze_compatibility_scenario.h)，在 [primary_initialization_test.cpp](../../../services/multisim/test/cases/internal/primary_initialization_test.cpp) 末尾仅追加 `RealSimPrimary.MemberRoutesAndCountFreezeAcrossThreePhases` 与 `RealSimPrimary.LateActivationReplyPollutesNextActivation`（实证 Legacy `RadioProtocolController::SetActiveSimToRil` 共用 `activeResponse_`/条件变量导致激活超时后晚到的 `NONE`/`ERR_GENERIC_FAILURE` 应答污染下一次激活，关闭 `SIM-029` T3 阻塞项）；新建 [p3_4_t01_test.cpp](../../../services/multisim/test/cases/target/migration/p3_4_t01_test.cpp)（5 组 `MigrationP34T01.*` 覆盖双端成员路由/计数冻结对照、矛盾路由拒收与稀疏五端点去重、稀疏五成员三阶段冻结与不完整恢复拒收、逐成员 token/serial/binding 隔离及 LD-20 晚到激活/命令应答并发隔离），同步登记 [backend_capabilities.json](../../../services/multisim/test/config/backend_capabilities.json)（`SIM-RADIO-PROTOCOL-MEMBER-ROUTE-FREEZE`）、[behavior_mutations.json](../../../services/multisim/test/config/behavior_mutations.json)（`BV-RADIO-PROTOCOL-CHECK-MEMBER-COUNT-LEGACY`、`BV-RADIO-RUNTIME-PHASE-MEMBER-COUNT-TARGET`、`BV-RADIO-RUNTIME-FROZEN-MEMBERS-TARGET`）并自动重生成 `sources.gni` 与流程目录（369 条用例校验 `PASS`）。
- 干净提交实测与证据登记：在干净提交 `9a22f097484d`（`uncommitted_files=[]`）上完成 `SIM-RADIO-PROTOCOL-MEMBER-ROUTE-FREEZE` Both 差分（13/13 行零差异 `BOTH_PASS`）、Legacy 刻画与 P2.2 回归（3/3 `PASS`）、Target `MigrationP34T01.*` + `MigrationP22T01.*` + `MigrationP22T02.*` + `TargetPrimaryB.*` + `TargetRadioReceipt.*`（117/117 `PASS`）、3 项双端变异守卫（3/3 `DETECTED` 且 `recovered=true`）、ThreadSanitizer（5/5 零数据竞争 `PASS`）、`run_architecture.py --with-gn`（43/43 GN 骨架对象 `PASS`）及全部 8 项静态检查 `PASS`；已通过 `behavior_evidence.py record` 更新 [record.json](../../../services/multisim/test/docs/evidence/behavior_compatibility/record.json)，更新 [SIM_Migration_Tasks.json](../../SIM_Migration_Tasks.json)（保持 `status = T1_T2_READY` 待独立 T4 审查）并重生成 [SIM_Claimable_Tasks.md](../../SIM_Claimable_Tasks.md)。
- T4 独立审查签收与后续边界（2026-12-21）：独立 T4 审查确认 `c6dfff7c52a3..9a22f097484d` 零修改任何 Legacy 生产源码、冻结 Golden、`check_structure.py` 与 Target 生产源码（未在 `device/radio/` 新增越权生产文件），[primary_initialization_test.cpp](../../../services/multisim/test/cases/internal/primary_initialization_test.cpp) 满足 LD-28（仅 `#include` 与末尾追加，零删除行），且 `9a22f097484d..HEAD` 严格为纯台账提交（`only_bookkeeping_since("9a22f097484d") == True`）；独立复跑 `SIM-RADIO-PROTOCOL-MEMBER-ROUTE-FREEZE` Both `--compare-with-oracle`（13/13 行 0 差异、`outputs_sha256` 与 [record.json](../../../services/multisim/test/docs/evidence/behavior_compatibility/record.json) 一致）、Target 专项及关联基线（17/17 `PASS`）、Legacy 刻画（2/2 `PASS`）、`run_architecture.py --with-gn`（122 单元语法与 43/43 GN 骨架对象 `PASS`）及 8 项静态检查全部 `PASS`；核验 T3 原始变异（`head=9a22f097484d`、`uncommitted_files=[]`、3/3 `DETECTED` 且 `recovered=true`）与 TSan（5/5 零竞态 `PASS`）报告，并在内存中以 `c6dfff7c52a3` 为基线核验 `behavior_evidence.py admit("P3.4-T01") == PASS`。无阻塞项，已将 [SIM_Migration_Tasks.json](../../SIM_Migration_Tasks.json) 中 P3.4-T01 的 `status` 推进为 `REUSE_HOST_SAMPLE_PRODUCT_OPEN`、`stage_status.T4` 更新为 `DEVICE_RADIO_HOST_PASS; VENDOR_PORT_NOT_STARTED; PRODUCT_NOT_RUN`，重生成 [SIM_Claimable_Tasks.md](../../SIM_Claimable_Tasks.md)；保留 `VENDOR_PORT_NOT_STARTED`（厂商私有端口 `SIM-OC-003/004/012～016`）、`check_structure.py` 对 `device/radio/` 的白名单缺口登记、共享测试/配置合入前维护人确认以及产品门禁（`RIL/HDI 真实路由和复用`，`PRODUCT_NOT_RUN`，归 `P7.1`/`P7.3`）。

2026-12-21（分支 `feat/p6-5-t01`，候选代码/测试提交 `b4d8008bf13f`，纯台账提交 `0c694c2ed593`），完成 P6.5-T01（FFRT/Binder 原等待和效果收据，Owner: Infrastructure，SIM-058）的独立 T4 审查与签收。未修改任何 `services/multisim/infrastructure/request/` 生产代码、Legacy 生产源码（`services/sim/` 等）或冻结 Golden。

- 边界与双向审计：核验 `c6dfff7c52a3..b4d8008bf13f` 仅新增 [request_wait_receipt_compatibility_scenario.h](../../../services/multisim/test/cases/shared/request_wait_receipt_compatibility_scenario.h) 与 [p6_5_t01_test.cpp](../../../services/multisim/test/cases/target/migration/p6_5_t01_test.cpp)、仅末尾追加（零删除行，满足 LD-28）的 [primary_initialization_test.cpp](../../../services/multisim/test/cases/internal/primary_initialization_test.cpp)（追加 `RealSimPrimary.RequestWaitAndReceiptIsolation` 与 `RealSimPrimary.MigrationP65T01LegacyWaitUnitLateWakeupAndDuplicateReply`）、共享测试配置（[backend_capabilities.json](../../../services/multisim/test/config/backend_capabilities.json)、[behavior_mutations.json](../../../services/multisim/test/config/behavior_mutations.json)）及脚本生成文件（`sources.gni`、`test_flow_catalog.json`、`Test_Flow_Traceability.md`）；核验 `b4d8008bf13f..0c694c2ed593` 严格为纯台账提交（`only_bookkeeping_since(b4d8008bf13f) == True`）。
- 独立 T4 复跑实证与原始报告核验：复用热缓存 `--out .host-out --jobs 4` 独立复跑 `SIM-REQUEST-WAIT-RECEIPT-ISOLATION` 双端 `--compare-with-oracle`（10/10 行 0 差异 `BOTH_PASS`，`outputs_sha256` 与 [record.json](../../../services/multisim/test/docs/evidence/behavior_compatibility/record.json) 一致）；Target `MigrationP65T01.*`（5 条）+ 既有 3 条基线共 8/8 `PASS`；Legacy 新增 2 条刻画用例 + 既有 3 条基线共 5/5 `PASS`；`run_architecture.py --with-gn`（不加 `--migration`，122 文件结构/语言/语法、纯规则与 43/43 GN 骨架对象）`PASS`；8 项静态检查（`check_cpp_naming.py`、`check_test_naming.py`、`test_flow_catalog.py --check` 369 用例、`target_sources.py`、`update_case_sources.py --check`、`check_structure.py`、`task_board.py --check`、`check_document_references.py`）全部 `PASS`；核验干净提交 `b4d8008bf13f` 原始变异报告（5/5 变异守卫 `DETECTED` 且 `recovered=true`）与 ThreadSanitizer 报告（5/5 `MigrationP65T01.*` 零数据竞争 `PASS`）均有效（未在窗口 1 P3.4-T01 变异编译期间重复触发变异）；在内存中以 `c6dfff7c52a3` 为 `reference_ledger` 核验 `behavior_evidence.py admit("P6.5-T01") == PASS`。
- T4 签收结论与外部跟进项：
  - Host 组件范围：`PASS`（已将 [SIM_Migration_Tasks.json](../../SIM_Migration_Tasks.json) 中 P6.5-T01 的 `stage_status.T4` 推进为 `INFRASTRUCTURE_REQUEST_HOST_PASS; PRODUCT_NOT_RUN`、`status` 推进为 `REUSE_HOST_SAMPLE_PRODUCT_OPEN`，并同步重生成 [SIM_Claimable_Tasks.md](../../SIM_Claimable_Tasks.md)）。
  - 产品范围：`PRODUCT_BLOCKED` / `PRODUCT_NOT_RUN`（真实 FFRT/Binder 与设备结束先后留给 `P7.3`）。
  - 共享测试配置跟进：共享场景、Legacy 刻画追加用例及 `backend_capabilities.json` / `behavior_mutations.json` 等共享测试配置条目待测试工程维护人确认。

2026-12-20（合并 `feat/p1-1-t01`，候选实现提交 `42126cf35b5a`，纯台账提交 `ce95cbcf1cce`，T4 签收提交 `a392b8b6414b`），完成 P1.1-T01（`GetSlotId/GetSimId/GetTargetSimId` 与历史查询，Owner: Account，SIM-022 / SIM-021）的独立 T4 审查与签收。未修改任何 `services/sim/` Legacy 生产代码与冻结 Golden，保留 CD-04 批准差异。

- 边界与双向审计：核验 `109960b3a..42126cf35b5a` 仅触及允许的 `account/` 生产文件（[legacy_entry.h](../../../services/multisim/account/legacy_entry.h)、[topology_service.cpp](../../../services/multisim/account/topology_service.cpp) 补齐 `SimLegacyAccountQuery`、`DefaultLegacyPhysicalSlotLabel` 与 `ForgetAllData`）、新增 [p1_1_t01_test.cpp](../../../services/multisim/test/cases/target/migration/p1_1_t01_test.cpp)、仅末尾追加（LD-28）的 [primary_initialization_test.cpp](../../../services/multisim/test/cases/internal/primary_initialization_test.cpp)（追加 3 条 `RealSimPrimary.MigrationP11T01*` 刻画用例）、共享测试配置（[backend_capabilities.json](../../../services/multisim/test/config/backend_capabilities.json)、[behavior_mutations.json](../../../services/multisim/test/config/behavior_mutations.json)）、脚本生成文件（`sources.gni`、`test_flow_catalog.json`、`Test_Flow_Traceability.md`）以及经用户授权的 Host 测试桩最小修复（[linux_platform_types.h](../../../services/multisim/test/framework/internal/host/stubs/include/linux_platform_types.h) `GetInt` 支持 `bool -> 0/1`）；核验 `42126cf35b5a..ce95cbcf1cce` 严格为纯台账提交（`only_bookkeeping_since(42126cf35b5a) == True`）。
- 独立 T4 复跑实证（独立 `--out` 与 `--jobs 4`）：`SIM-ACCOUNT-REMOVAL-REPLACEMENT`（77 行）与 `SIM-ACCOUNT-CARD-PRESENCE`（15 行）双端 `--compare-with-oracle` 均 0 差异 `PASS`；5 项 Legacy/Target 变异守卫（`BV-REMOVAL-KEEPS-CACHE`、`BV-REPLACEMENT-KEEPS-MAPPING`、`BV-PRESENCE-FROM-ASSEMBLY`、`BV-TARGET-REMOVAL-SKIPS-STORE`、`BV-TARGET-PRESENCE-FROM-CATALOG`）5/5 `DETECTED` 且恢复 `PASS`；Legacy `RealSimPrimary.MigrationP11T01*` 与既有 Account 回归 12/12 `PASS`；Target `MigrationP11T01.*` + `AF2Reload.*` + `AF2Discovery.*` 24/24 `PASS`，Target 全量回归 335/335 `PASS`；`run_architecture.py --with-gn`（不加 `--migration`，122 文件结构/语言/语法检查与 43/43 GN 骨架对象）`PASS`；命名、流程目录（359 用例）、源表、台账、公开 API 与文档引用检查全部 `PASS`；在内存中以 `109960b3a` 为 `reference_ledger` 核验 `behavior_evidence.py admit("P1.1-T01") == PASS`。
- T4 签收结论与外部跟进项：
  - Host 组件范围：`PASS`（已将 [SIM_Migration_Tasks.json](../../SIM_Migration_Tasks.json) 中 P1.1-T01 的 `stage_status.T4` 推进为 `ACCOUNT_COMPONENT_HOST_PASS; PRODUCT_NOT_RUN`、`status` 推进为 `REUSE_HOST_SAMPLE_PRODUCT_OPEN`，并同步重生成 [SIM_Claimable_Tasks.md](../../SIM_Claimable_Tasks.md)）。
  - 产品范围：`PRODUCT_BLOCKED` / `PRODUCT_NOT_RUN`（产品原生编译、真实 DataShare Provider 读写归因、SA/IPC、调用者权限与 EXT 留给 `P6.3-T02` 与 `P7.3`）。
  - 共享测试桩与配置跟进：经用户授权的 [linux_platform_types.h](../../../services/multisim/test/framework/internal/host/stubs/include/linux_platform_types.h) 共享桩改动及共享测试/配置条目待测试工程维护人确认后再合入 `main_261218`。

2026-12-20，完成 P2.2-T02（结束、隔离及资源复用，Device，分支 `feat/p2-2-t02`）的 T1 源码审计、T2 D2D-07/超时隔离/重复回包/Stop-Drain 专项与共享 Both 兼容场景落地、T3 边界缺陷定点修复、双端变异证明、干净提交证据登记及独立 T4 签收（代码/测试提交 `e81318269dbd`）。未修改任何 `services/sim/`、`utils/codec/` Legacy 生产代码或冻结 Golden。

- T1 源码审计与 D2D-07 收口：核对 `RadioProtocolController::ProcessSetRadioProtocolTimeout`、`EsimFile`、`TelRilBase` 与 `device/resource/` 现有实现，更新 `SIM-029` 的 `confirmed_behavior` 并通过 `MigrationP22T02.UnregisteredLeaseRepliesAndUnsentHandoffCloseCleanly` 闭合阻塞 T3 的 `D2D-07`（未登记租约设备回包收口与未发令租约回收）缺口。
- T2/Both 共享场景与 Target 专项测试：新建共享观测场景 [radio_protocol_timeout_isolation_compatibility_scenario.h](../../../services/multisim/test/cases/shared/radio_protocol_timeout_isolation_compatibility_scenario.h)，在 [primary_initialization_test.cpp](../../../services/multisim/test/cases/internal/primary_initialization_test.cpp) 末尾追加 `RealSimPrimary.TimeoutIsolatesLateAndStaleProtocolReplies`，新建 [p2_2_t02_test.cpp](../../../services/multisim/test/cases/target/migration/p2_2_t02_test.cpp)（5 组 `MigrationP22T02.*` 覆盖双端超时与错会话/迟到回包隔离、D2D-07 未登记租约与未发令回收、等待超时/迟到结束凭据恢复与实际结束前拒绝物理域及计数容量复用、全生命周期重复/冲突回包、Stop 区分 Device/Owner Drain 及多线程并发），同步登记 [backend_capabilities.json](../../../services/multisim/test/config/backend_capabilities.json)（`SIM-RADIO-PROTOCOL-TIMEOUT-ISOLATION`）、[behavior_mutations.json](../../../services/multisim/test/config/behavior_mutations.json)（`BV-RADIO-PROTOCOL-TIMEOUT-STALE-SESSION-LEGACY`、`BV-RESOURCE-RECOVERY-PREMATURE-REUSE-TARGET`）并自动重生成 `sources.gni` 与流程目录（361 条用例校验 `PASS`）。
- T3 边界缺陷定点修复：T2 用例暴露 [resource_radio_runtime.h](../../../services/multisim/device/resource/resource_radio_runtime.h) / [resource_radio_runtime.cpp](../../../services/multisim/device/resource/resource_radio_runtime.cpp) 中 `SimResourceRadioRuntime::AcceptRecoveredResult` 在多成员三阶段 CHECK 隔离后通过 `ProvesCheckChangedNothing` 自动整组回收时重复遍历 `simRecovered_` 导致前序已交付成员被二次投递给 Owner；新增 `simDeliveredRecovered_` 计数定点去重，不改变资源键、隔离或排空契约。
- 干净提交实测与证据登记：在干净提交 `e81318269dbd`（`uncommitted_files=[]`）上完成 `MigrationP22T02.*`（5/5 `PASS`）+ 既有 6 条 Target（6/6 `PASS`）、`SIM-RADIO-PROTOCOL-TIMEOUT-ISOLATION` Both（13/13 行零差异 `BOTH_PASS`）、`SIM-RADIO-PROTOCOL-SHARED-MUTEX` Both 复验（12/12 行零差异 `BOTH_PASS`）、`SIM028-LEGACY-B-TIMEOUT-DUAL-PRIMARY0` Both + Oracle（含 45s 真实 Legacy 超时 `RealSimPrimary.BRealTimeoutKeepsPreviousPrimary`，0 差异 `PASS`）、2 项变异守卫（2/2 `DETECTED` 且 `recovered=true`）、ThreadSanitizer（11/11 零数据竞争 `PASS`）、`run_architecture.py --with-gn`（43/43 GN 骨架对象 `PASS`）及逐项静态检查全部 `PASS`；已通过 `behavior_evidence.py record` 更新 [record.json](../../../services/multisim/test/docs/evidence/behavior_compatibility/record.json)，登记 `SIM-029.RADIO-PROTOCOL-TIMEOUT-ISOLATION` 为 `BOTH_PASS`（并刷新 `SIM-029.DUAL-SLOT-RADIO-PROTOCOL-MUTEX` 的 `evidence_commit`），同步更新 [SIM_Migration_Tasks.json](../../SIM_Migration_Tasks.json) 与 [SIM_Claimable_Tasks.md](../../SIM_Claimable_Tasks.md)。
- T4 独立审查签收与后续边界（2026-12-20）：已通过独立 T4 审查签收（PASS，无阻塞项），推进至 `REUSE_HOST_SAMPLE_PRODUCT_OPEN` / `stage_status.T4 = DEVICE_RESOURCE_HOST_PASS; PRODUCT_NOT_RUN`，并同步重生成 [SIM_Claimable_Tasks.md](../../SIM_Claimable_Tasks.md)；合入 `main_261218` 前按 `shared_file_ownership` 由 Device 资源维护人 / 测试工程维护人 / 架构负责人确认共享文件；真实 RIL/HDI 物理共享域、硬件结束凭据与 FFRT/Binder 关闭先后继续保留为 `PRODUCT_BLOCKED`，归 RIL/HDI 提供方与 `P7.3`。

2026-12-20（合并 `feat/p2-2-t01`），完成 P2.2-T01（硬件资源键与组申请，Device）的 T1 源码审计、T2 Legacy/Target 测试与共享 Both 兼容场景落地、双端变异证明、干净提交证据登记及独立 T4 签收（测试与场景提交 `2d17c3c03f8b`）。未修改任何 `services/sim/` Legacy 生产代码、冻结 Golden 或 `services/multisim/device/resource/` Target 生产代码（既有生产机制已满足 Host 验收要求）。

- T1 源码审计与缺口收口：沿 `MultiSimController::SetPrimarySlotId` → `RadioProtocolController::SetRadioProtocol` 核实两槽协议互斥、错误回包未核对 `sessionId_` 及 `ProcessSetRadioProtocolTimeout` 先清空向量导致未发 COMPLETE 等实证，更新 `SIM-029` 的 `confirmed_behavior` 并消除其阻塞 T3 的 Legacy 互斥对照用例缺口。
- T2/Both 共享场景与 Target 专项测试：新建共享观测场景 [radio_protocol_mutex_compatibility_scenario.h](../../../services/multisim/test/cases/shared/radio_protocol_mutex_compatibility_scenario.h)，在 [primary_initialization_test.cpp](../../../services/multisim/test/cases/internal/primary_initialization_test.cpp) 末尾追加 `RealSimPrimary.ConcurrentDualSlotRadioProtocolIsMutuallyExclusive`，新建 [p2_2_t01_test.cpp](../../../services/multisim/test/cases/target/migration/p2_2_t01_test.cpp)（5 组 `MigrationP22T01.*` 覆盖纯双卡互斥对照、多键原子组申请与防死锁、四端点双栈稀疏路由共物理域互斥与独立路由并行、无证据拒绝伪造独占及隔离/Stop-Drain），同步登记 [backend_capabilities.json](../../../services/multisim/test/config/backend_capabilities.json)（`SIM-RADIO-PROTOCOL-SHARED-MUTEX`）、[behavior_mutations.json](../../../services/multisim/test/config/behavior_mutations.json)（`BV-RADIO-PROTOCOL-MUTEX-LEGACY`、`BV-RESOURCE-BARRIER-MUTEX-TARGET`）并自动重生成 `sources.gni` 与流程目录。
- 干净提交实测与基线区分：
  - 干净提交实测：在提交 `2d17c3c03f8b` 上执行 `SIM-RADIO-PROTOCOL-SHARED-MUTEX` Both 差分（12/12 行零差异 `BOTH_PASS`，双端 `outputs_sha256` 一致）、2 项变异（2/2 `DETECTED` 且 `recovered=true`）、Target 迁移专项 `MigrationP22T01.*`（5/5 `PASS`）、`run_architecture.py --with-gn`（42/42 GN 骨架对象 `PASS`）及命名/公开 API/文档引用/流程目录检查全部 `PASS`；在纯台账提交 `3a9eff84674b`（代码与 `2d17c3c03f8b` 一致、`uncommitted_files=[]`）补跑 Target ThreadSanitizer 并发检查（8/8 零数据竞争 `PASS`）；已通过 `behavior_evidence.py record` 更新 [record.json](../../../services/multisim/test/docs/evidence/behavior_compatibility/record.json) 并将 `SIM-029.DUAL-SLOT-RADIO-PROTOCOL-MUTEX` 登记为 `BOTH_PASS`。
  - 预提交基线回归（同份未改动生产代码，Commit #1 前执行）：Legacy 专项 5/5 `PASS`、Target P2.2-T01 与关联多卡专项 33/33 `PASS`、Target 全量回归 329/329 `PASS`（初版预提交 TSan 8/8 已由上述干净提交 TSan 8/8 实测替代）。
- T4 独立审查签收与后续边界（2026-12-20）：独立 T4 审查无阻塞项通过，顺带清理 P22-F1（明确区分干净提交实测与预提交基线回归并补跑干净提交 TSan 8/8）与 P22-F2（移除 [SIM_Migration_Tasks.json](../../SIM_Migration_Tasks.json) 中 `SIM-029.existing_tests` 的 `.host-out/` 临时路径引用）；已将 `stage_status.T4` 推进为 `DEVICE_RESOURCE_HOST_PASS; PRODUCT_NOT_RUN`、`status` 推进为 `REUSE_HOST_SAMPLE_PRODUCT_OPEN`，并同步重生成 [SIM_Claimable_Tasks.md](../../SIM_Claimable_Tasks.md)。合入 `main_261218` 前由测试工程维护人与架构负责人按 `shared_file_ownership` 确认共享测试/配置条目；真实产品 RIL/HDI 共享物理域、端口路由与硬件结束信号继续保留为 `PRODUCT_BLOCKED`，由 RIL/HDI 提供方与 `P7.3` 联验闭环。

2026-12-18（P2.4-T02 T4 复审前修复轮），按独立 T4 审查意见完成 `T02-F1/F3/F4` 修复（修复提交 `a09b4ceb7216`）：

- 阻塞项 `T02-F1` 修复：在 [test/BUILD.gn](../../../services/multisim/test/BUILD.gn) 的 `config("component_headers")` 补齐 `"utils/codec/include"`，确保共享 `component_sources.gni` 的设备/组件测试目标可与 Host 一致解析 ASN.1 头文件。
- `T02-F3/F4` 修复：在 [plmn_tlv_codec.h](../../../services/multisim/card/records/codec/plmn_tlv_codec.h) 将 `SimTlvCursor` 标记为 `final`；在 [plmn_tlv_codec.cpp](../../../services/multisim/card/records/codec/plmn_tlv_codec.cpp) 将超长行折行至 ≤120 字符并补充 `ParseHexDigit`/`ParseHexBytePrefix` Doxygen 注释；在修复提交正文完整列明全部共享测试/构建文件影响面。
- 干净提交重跑与 T4 复审签收：在干净提交 `a09b4ceb7216` 上重跑 `SIM-CODEC-PLMN-TLV-DECODE` Both 场景（0 差异 `PASS`）、`BV-TLV-END-TAG-ACCEPTED` 变异（`DETECTED` 且恢复 `PASS`）、Target/Legacy 精确用例、全量 Target 回归、`run_architecture.py --with-gn`（43/43 GN 骨架对象）与全部静态门禁均 `PASS`，已通过 `behavior_evidence.py record` 刷新 [record.json](../../../services/multisim/test/docs/evidence/behavior_compatibility/record.json) 并校准 [SIM_Migration_Tasks.json](../../SIM_Migration_Tasks.json) 行号与 `evidence_commit`。经独立 T4 复审确认无剩余阻塞项，已将 `stage_status.T4` 推进为 `CARD_CODEC_HOST_PASS; PRODUCT_NOT_RUN`、`status` 推进为 `REUSE_HOST_SAMPLE_PRODUCT_OPEN`，并同步重生成 [SIM_Claimable_Tasks.md](../../SIM_Claimable_Tasks.md)；合入主线时由测试工程维护人确认共享测试文件改动并跟进 `T02-F2` Target 侧变异补充，产品原生门禁由 `P7.3` 承接。

2026-12-18，完成 P2.4-T02（PLMN/TLV 纯解析与共享 ASN.1 契约补测，分支 `feat/p2-4-t02`，实现提交 `319316cbcc48`）的 Linux Host T2 缺口补齐、Target T3 实现与干净提交兼容证据登记。未修改 `services/sim/`、`utils/codec/` Legacy 生产代码与冻结 Golden（公共 `utils/codec` 维持原链接归属）。

- T2 缺口收口：在宿主测试配置（[component_sources.gni](../../../services/multisim/test/framework/component_sources.gni) 与 [BUILD.gn](../../../services/multisim/test/framework/internal/host/BUILD.gn)）挂入原版 `utils/codec/src/asn1_*.cpp` 与头文件，在 [codec_compatibility_test.cpp](../../../services/multisim/test/cases/internal/codec_compatibility_test.cpp) 追加 `LegacyCodecCompatibility.Asn1MalformedAndPartialData`（覆盖长标签/4 字节长度、坏子节点停止并保留已解析部分且返回成功、`Asn1AsInteger` 失败返回 `-1`、超 255 子节点与超 10240 字节构建返回空），并关闭台账对应 T2 `open_items`。
- T3 Target 实现：在 `services/multisim/card/records/codec/` 新增 [plmn_tlv_codec.h](../../../services/multisim/card/records/codec/plmn_tlv_codec.h) / [plmn_tlv_codec.cpp](../../../services/multisim/card/records/codec/plmn_tlv_codec.cpp)（实现无溢出 `DecodeBcdPlmn` 与 `SimTlvCursor`，满足 `-fno-exceptions -fno-rtti`、命名与 Doxygen 规范及结构白名单）；在 [p2_4_t02_test.cpp](../../../services/multisim/test/cases/target/migration/p2_4_t02_test.cpp) 新增 3 条 Target 测试，并在 [backend_capabilities.json](../../../services/multisim/test/config/backend_capabilities.json) 开启 `SIM-CODEC-PLMN-TLV-DECODE` 的 Target/Both 映射。
- 干净提交实测与证据登记：在干净提交 `319316cbcc48` 上运行 `SIM-CODEC-PLMN-TLV-DECODE` Both 场景（26 条固定行 + 600 组固定种子输入）`PASS` 且 0 差异；登记变异 `BV-TLV-END-TAG-ACCEPTED` 为 `DETECTED` 且恢复 `PASS`；已通过 `behavior_evidence.py record` 写入 [record.json](../../../services/multisim/test/docs/evidence/behavior_compatibility/record.json) 并将 `SIM-014.PLMN-TLV-DECODE` 更新为 `BOTH_PASS`。Target 全量回归（3 个可执行目标 + 边界检查）、`run_architecture.py --with-gn`（43/43 GN 骨架对象）、命名（122 文件）、追踪目录（351 用例）与文档引用检查全部 `PASS`。
- 剩余未闭合项：保持 `stage_status.T4 = NOT_RUN` 与 `status = T1_T2_READY`，待测试工程维护人确认共享测试文件改动并由独立审查人完成 T4 审查，原生编译/平台差异继续由 `P7.3` 承接。

2026-12-18（T4 复审前修复轮），按独立 T4 审查意见对 P2.4-T01 完成阻塞项与元数据修复（修复提交 `df536d9d1df9`）：

- 阻塞项 F1/F2 修复：在 [gsm_ucs_name_codec.cpp](../../../services/multisim/card/records/codec/gsm_ucs_name_codec.cpp) 中将 UTF-16 未配对高/低代理码元确定性替换为 `U+FFFD` 并同步 [gsm_ucs_name_codec.h](../../../services/multisim/card/records/codec/gsm_ucs_name_codec.h) Doxygen 契约；将长度、偏移与 septet 计数计算改为无溢出 `size_t` 实现（`totalBytes + totalBytes / 7`）消除全部有符号 `int` 加法/乘法溢出。
- F4 边界单测补齐：在 [p2_4_t01_test.cpp](../../../services/multisim/test/cases/target/migration/p2_4_t01_test.cpp) 新增 `MigrationP24T01.HandlesSurrogatesOverflowAndEdgeBounds`（覆盖孤立代理码元、大长度/极端 `INT_MAX` 与负偏移边界、短 `0x80`、BCD 越界/溢出及 CPHS 内嵌 NUL，并补充 `0x91 + '#'` 断言），同步刷新 `test_flow_catalog.json` 与 `Test_Flow_Traceability.md`（348 条用例校验 `PASS`）。
- 干净提交重跑与证据更新：在干净提交 `df536d9d1df9` 上重跑全部 3 项 Both 差分场景（0 差异 `PASS`）、Target/Legacy 精确用例、全量 Target 回归（3 个可执行目标 `PASS`）、4 项登记变异（4/4 `DETECTED` 且 `recovered=true`）、`run_architecture.py --with-gn`（42/42 GN 骨架目标 `PASS`）、C++/测试命名与文档引用检查全部 `PASS`，并通过 `behavior_evidence.py record` 更新 [record.json](../../../services/multisim/test/docs/evidence/behavior_compatibility/record.json)。
- F5 元数据修正与 T4 复审签收：在 [SIM_Migration_Tasks.json](../../SIM_Migration_Tasks.json) 修正 `SIM-014` 全部源码与测试行号并将 `target_inventory_status` 更新为 `HOST_SLICE`，将三条 `P2.4-T01` 兼容证据的 `evidence_commit` 更新为 `df536d9d1df9`。经独立 T4 复审确认无剩余阻塞项，已将 `stage_status.T4` 推进为 `CARD_CODEC_HOST_PASS; PRODUCT_NOT_RUN`、`status` 推进为 `REUSE_HOST_SAMPLE_PRODUCT_OPEN`，并同步重生成 [SIM_Claimable_Tasks.md](../../SIM_Claimable_Tasks.md)；产品原生编译/链接与平台差异继续留给 `P7.3`，测试工程维护人后续确认 `codec_compatibility_test.cpp` 共享改动并按计划补齐 Target 侧变异项（F3）。

2026-12-18，完成 P2.4-T01（GSM/CPHS/号码纯解码与号码 BCD 编码）的 Linux Host T2 缺口补齐、Target T3 实现与干净提交兼容证据登记（实现提交 `7f7fa52a3a37`）。未修改 Legacy 生产代码与冻结 Golden；共享文件仅在 `backend_capabilities.json` 开启 P2.4-T01 三个场景的 Target/Both 映射，在 `codec_compatibility_test.cpp` 追加 `LegacyCodecCompatibility.NumberEncode`，并在 `BUILD.gn` 已有 `runtime_core` 中登记新增源码。

- T2 缺口收口：在 [codec_compatibility_test.cpp](../../../services/multisim/test/cases/internal/codec_compatibility_test.cpp) 新增 `LegacyCodecCompatibility.NumberEncode`，以真实 `SimNumberDecode::NumberConvertToBCD` 固定偶/奇位、`+` 国际标志、`includeLen`、ADN/Caller 扩展表及非法输入失败保留前缀行为，并在台账删除对应 `open_items`。
- T3 Target 实现：在 `services/multisim/card/records/codec/` 新增 [cphs_codec.h](../../../services/multisim/card/records/codec/cphs_codec.h)/[cphs_codec.cpp](../../../services/multisim/card/records/codec/cphs_codec.cpp)、[number_bcd_codec.h](../../../services/multisim/card/records/codec/number_bcd_codec.h)/[number_bcd_codec.cpp](../../../services/multisim/card/records/codec/number_bcd_codec.cpp) 和 [gsm_ucs_name_codec.h](../../../services/multisim/card/records/codec/gsm_ucs_name_codec.h)/[gsm_ucs_name_codec.cpp](../../../services/multisim/card/records/codec/gsm_ucs_name_codec.cpp)，全部满足 `-fno-exceptions -fno-rtti`、命名规范与英文 Doxygen 注释；在 [p2_4_t01_test.cpp](../../../services/multisim/test/cases/target/migration/p2_4_t01_test.cpp) 新增 5 条 Target 测试。
- 干净提交实测与证据登记：在提交 `7f7fa52a3a37` 上运行 `SIM-CODEC-NUMBER-BCD-DECODE`、`SIM-CODEC-CPHS-NAME-DECODE` 和 `SIM-CODEC-NAME-DECODE` 三个 Both 场景（63 条固定行 + 1800 组固定种子输入）全部 `PASS` 且 0 差异；4 项登记变异（`BV-NUMBER-FF-EMPTY`、`BV-CPHS-FF-SKIPPED`、`BV-NAME-NUL-KEPT`、`BV-NAME-OFFSET-IGNORED`）全部 `DETECTED` 且恢复 `PASS`；已通过 `behavior_evidence.py record` 写入 [record.json](../../../services/multisim/test/docs/evidence/behavior_compatibility/record.json) 并将 `SIM-014` 三条行为更新为 `BOTH_PASS`。Target 全量回归（3 个可执行目标）、`run_architecture.py --with-gn`（42/42 GN 骨架对象）、命名与文档引用检查全部 `PASS`。
- 剩余未闭合项：整卡状态保持 `T1_T2_READY`，待非实现人的独立审查人完成 T4 审查，并由 `P7.3` 补齐原生 OpenHarmony 编译与平台差异证据。

2026-12-17，建立增量业务兼容性测试防护网。只改测试工程、任务台账和指导，未改 Legacy 和 Target 生产代码，没有放宽已有断言和 Oracle。共享场景的头文件检查多允许了同目录受检头文件和三个标准库头文件（`cstdlib`、`optional`、`utility`），并有反例自检。

## 2026-12-25 P1.1-T01 Host T2/T3

T2 在 `5b2a9cd795e6519865da71c4d01f48dd302840b1` 复跑基线 Legacy 查询刻画。T3 候选 `d25ddd47714b192d5f4ff914a13a6886e63d89d1` 增加 Account 历史列表快照和读路径脱敏，验证失败读保留、完整空图像清空和并发改标时的写掩码。两项双端 Oracle 对照、五项变体、两端全量、Target 执行审计、架构与完整性检查均通过。真实 Provider、权限、第三槽裁剪、原生 IPC、PROP 和厂商联验继续由产品门禁承接。详见 [Host 账户查询验证](../../../services/multisim/test/docs/evidence/p1_1_t01_host_queries_20261225.md)。
