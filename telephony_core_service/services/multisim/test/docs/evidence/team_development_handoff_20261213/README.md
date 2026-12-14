# MultiSIM 团队并行开发准入与架构交接验收报告

日期 2026-12-13。输入基线为 `32b201672f3446cb267299365dc6c16c3d152b90`。开始时 HEAD、本地 main、origin/main 和 GitHub `refs/heads/main` 均为该提交，工作区干净。

## A. 最终结论

| 项 | 结果 |
| --- | --- |
| 完整验收候选 | `491d7c8294c223610b9d496c79e74cfa012efcda`（生产代码、构建、测试、调试工具和门禁的最后一次变更；G 节列出每项验收实际运行的提交） |
| 最终交付 | 见 [I. Git 交付](#i-git-交付)。之后的提交只新增本报告、证据文件和 Execution State 记录，不改代码、构建、测试或门禁 |
| 里程碑 | **CONDITIONAL_READY**，未宣布 `MULTISIM_TEAM_DEVELOPMENT_READY` |
| 未满足条件 | 只有 H07：共享文件的维护角色、评审人角色和审批边界已经登记，但没有经确认的具体人员（`shared_file_governance.assignment_status = PENDING_PERSON_ASSIGNMENT`）。本轮不虚构人员 |
| T1/T2 开放 | 按 `status_definitions`：`T1_T2_READY` 可直接领取；`T1_T2_AFTER_PREDECESSOR`、`PLANNED` 只做任务卡允许的窄取证；`PRODUCT_GATED` 只准备允许的证据 |
| T3 立即开放 | 在 Owner 内部、不改共享路径的任务。首批是[可领取视图](../../../../../../docs/SIM_Claimable_Tasks.md)中“可领取”分组的 10 个任务，各自仍按 `stage_status` 推进 |
| T3 有条件开放 | 修改共享路径的 T3：维护人确认前，由架构负责人临时兼任全部维护角色，逐次评审 |
| T3 全面开放的最小条件 | 项目负责人为 `shared_file_ownership` 中的每个 `maintainer_role` 指定人员（可一人兼多角色），写入 `assignee` |
| 集中式基础架构建设 | 建议结束。本轮没有发现需要新建的基础架构；剩余工作都是业务迁移、产品集成，或者只需指定人员 |

未宣布的其他里程碑：`MULTISIM_LINUX_PRIMARY_REPLACEMENT_READY`、`MULTISIM_LINUX_INTEGRATION_REPLACEMENT_READY`、原生产品替换 READY 和生产写权切换 READY。团队开发准入不等于产品商用 READY。

| 编号 | 条件 | 结论 | 依据 |
| --- | --- | --- | --- |
| H01 | 固定历史演进证据完整且可验证 | 满足 | B.1；67 个冻结文件，基线快照回放 PASS |
| H02 | 正常 Target 生产源码修改不需回放登记 | 满足 | B.4 实验 A～D，F 演练 |
| H03 | 合法业务提交及非线性合入通过门禁 | 满足 | B.4、F |
| H04 | 原有架构保护及关键负控有效 | 满足 | B.5；演练和负控发现的两处保护缺口已修复（`check_shared_binary` 静态重复、调试 ABI 标签） |
| H05 | 三类入口模板发布 | 满足 | C.1 |
| H06 | 装配职责及 Owner 边界明确 | 满足 | C.2；新增“新文件不得进入他人目录目标”规则 |
| H07 | 公共代码维护、评审及审批责任明确并具备执行条件 | **未满足** | 角色已登记，人员未确认（C.4） |
| H08 | 任务台账与实际实现一致 | 满足 | D |
| H09 | 首批可领取任务及真实前置明确 | 满足 | D.4 |
| H10 | Legacy 生产断点经标准调试链路命中 | 满足 | E.3 |
| H11 | Target 独立 SO 生产断点经标准调试链路命中 | 满足 | E.3 |
| H12 | Legacy 本地差异及行为基准完整登记 | 满足 | E.4 |
| H13 | 两个业务模块并行开发综合演练 | 满足 | F |
| H14 | 原有回归、Oracle、Sanitizer 及工程门禁 | 满足 | G |
| H15 | 开发指导、AGENTS.md 和权威文档已更新 | 满足 | 见下文文档清单 |
| H16 | 定向反审没有未解决的交接阻塞 | 满足 | B.6 |
| H17 | Git 提交及远端交付 | 满足 | I |

## B. H1 门禁转换

### B.1 原问题与修改

原门禁把 `SOURCE_GROUPS` 和逐文件源码演进清单（`*_source_evolution.json`、`AUTHORIZED_NEW_FILES`、命名治理映射）用于实时检查。普通 Target 修改必须追加回放登记，否则 `test_structure.py` 失败；本轮复现时为 7 项失败，另有 `test_comment_evolution` 2 项失败。流程目录记录了生产源码行号，任何改动都会使流程目录失效。

修改（`fafc6e378`）：

- 新增 `historical_baseline.py` 和 `handoff_baseline.json`。核对固定提交 `32b2016` 及其 multisim/docs 树 ID，并要求它是 HEAD 的祖先。要求 67 个历史证据与基线逐字节相同。在 `git archive` 快照上运行基线自带的 `check_structure.py --migration`、`test_structure.py` 和 `test_comment_evolution.py`。
- 实时 `check_structure.py`：交接时已登记的文件必须留在原 GN 目标。新文件取 GN 中列出它的目标。新增 GN 目标必须先补架构规则。include、GN 依赖、单一目标归属和环检查不变。
- 流程目录不再记录生产行号，仍校验符号存在。

### B.2 历史保护分界

交接基线 `32b201672f34` 及以前的演进证据只读，`test.py architecture`（`run_architecture.py --migration`）每次都回放。交接后的正常演进，包括纯注释和纯命名修改，不再新增逐文件回放。编码规范第 9 章已同步修改。

### B.3 当前持续开发保护

见[门禁说明](../../../cases/architecture/README.md)。复审和演练后的加固：

- 新文件只能进入在同一目录（新目录取最近的已登记祖先目录）已有登记文件的目标，不能把业务源码放进 `assembly_core` 或其他 Owner 的目标。
- 回放命令固定为三条。冻结清单必须覆盖基线树中全部 `*_source_evolution.json` 以及另外 10 个基线记录。只改 manifest 来缩小保护会失败。
- 任务视图的前置判断改为传递式（`ce8b8f514`）。
- `check_shared_binary` 按编译源码识别测试可执行文件中的 Target 生产对象（`491d7c829`）。此前只按对象路径比对，而 GN 按目标命名对象，静态重复链接不会被发现（见 B.5 E1b）。
- `flow_lldb` 能为返回 `std::string` 等带 `[abi:cxx11]` 标签的函数设置断点（`98c18f51c`），否则演练任务 A 的生产断点报 `SYMBOL_UNRESOLVED`。

### B.4 正向与非线性实验

实验在 `/tmp` 下的仓库克隆中进行，没有进入正式 main。

| 实验 | 内容 | 结果 |
| --- | --- | --- |
| A Card 修改 | 在 `ef_records_runtime.h` 增加枚举值，新增 `card/records/linear_ef_geometry.h/.cpp`（登记到 `runtime_core` 和 gni） | structure、test_structure、integrity 均为 0 |
| B Assignment 修改 | `assignment_service.cpp` 增加常量 | 同上 |
| C 两种合入顺序 | `--no-ff` 合并，两个父提交 | 同上；两者的 `run_architecture --with-gn --migration` 均为 0 |
| D 线性变基 | B 变基到 A | 同上；历史回放 0 |
| 综合演练（F） | 最终规则下的两种合入顺序及变基 | 见 F |

### B.5 负控

静态负控在 `ce8b8f514` 的克隆上执行，ELF 负控 E1b、E2c 用 `491d7c829` 的检查脚本，Oracle 负控在 `49f292cf1` 上执行（此后比较逻辑和合同没有修改）。每项都从干净树开始，执行后恢复。明细见 [negative_controls.json](negative_controls.json)。

| 编号 | 变更 | 拦截门禁 | 结果 |
| --- | --- | --- | --- |
| N1 | Card 源码 include Assembly | structure | FAIL `Forbidden include` |
| N2 | `runtime_core` 依赖 `:assembly_core` | structure | FAIL `Forbidden GN dependency` |
| N3 | 新 .cpp 未登记 GN | structure | FAIL `exactly one GN target` |
| N3b | 已登记 BUILD.gn 但未登记 `sim_target_sources.gni` | integrity（`check_shared_binary` 的源表检查） | FAIL `Stale SIM production source list`；structure 不负责此项 |
| N4 | 新 GN 目标无架构规则 | structure | FAIL（未加入 skeleton 时为 `GN skeleton group must cover`；加入后为 `Unregistered GN target needs an architecture rule`） |
| N12 | role_assignment 源码登记到 `assembly_core` | structure | FAIL `New source must join a target that already owns its directory` |
| N5 | 修改 Legacy `sim_manager.cpp` | upstream sync / integrity | FAIL `Local repair provenance differs` |
| N6 | 修改公开头 `core_service_proxy.h` | upstream sync / integrity | FAIL `Upstream file differs` |
| N7a | 改写冻结的源码演进清单 | 历史回放 | FAIL `Historical evidence changed after the handoff baseline` |
| N7b | 把交接锚点改到其他完整提交 | 历史回放 | FAIL `Handoff baseline tree differs` |
| N7c | 从冻结清单删一项或缩短回放 | 历史回放（单元测试） | FAIL `omits baseline records` / `replay must run the fixed baseline guards` |
| N8a | 改写归档 Golden `primary_golden.json` | integrity | FAIL `Immutable expectation/reference changed` |
| N8b | 删除 `SIM-CORE-PRIMARY-PROTOCOL` Oracle 的最后一步 | Both/Oracle 运行 | FAIL：Legacy、Target 用例均通过，`oracle: FAIL`，两个后端均报告 trace 差异；未篡改的对照组差异为 0 |
| N9 | 把 `allowed_edge` 改为全部放行 | test_structure | FAIL（边界负控用例） |
| N10 | 改任务状态但不重新生成视图 | integrity（`task_board.py --check`） | FAIL `stale` |
| N11 | 本地修复未归入行为基准分组 | upstream sync | FAIL `exactly one behavior baseline group` |
| E1 | 把 `card/records/load_session.cpp` 加入共享测试可执行文件（测试编译选项） | Host 构建合同 | FAIL `Target production compile flag is not finally disabled`，未进入链接 |
| E1b | 同上，并给可执行文件加生产编译选项，使对象真正静态链入 | `check_shared_binary` | 修复前 **PASS（保护缺口）**；`491d7c829` 后 `test.py build` 的 `shared-binary-boundary` 和独立检查均 FAIL `Shared test compiles Target production sources` |
| E2 | 版本脚本加入 `CreateCoreSimModule*` | — | 无效负控：该函数在 SO 中被内联、不可见，没有符号可导出，改用 E2c |
| E2c | SO 新增默认可见的第二个工厂函数并写入版本脚本 | `test.py build` / `check_shared_binary` | FAIL `Host SIM versioned exports: … unexpected ['CreateSecondSimModuleProbe@@SIM_SERVICE_PRIVATE']` |

`primary_replacement_contract.json` 等较晚的 Oracle 合同不在字节冻结范围内（N8 的文档引用检查为 0）。它们由 Both/Oracle 运行保护：Legacy 真实行为必须与合同一致，见 N8b。

门禁规则是否弱化：没有，并有两处加强（新文件目录归属、manifest 不可缩小）。被删除的是 `test_structure.py` 中的历史漂移测试，这些测试现在在基线快照上原样运行。另外 `test_unregistered_document_is_not_excluded` 不再作为实时检查。非 C++ 文件（.md/.py/.gni）新增时，由文档引用检查、生成文件一致性检查和评审覆盖，不再有实时的文件清单约束。门禁脚本和 `handoff_baseline.json` 本身仍可被修改；它们登记为“架构门禁规则与历史证据”共享路径，按架构评审管理，这是有意保留的信任边界。

### B.6 定向反审

由一个不继承本会话上下文的独立审查代理，对 `32b2016..49f292cf1` 做只读审查：执行 structure、test_structure、upstream sync、task board 和单元测试，直接调用历史核对函数，在副本上构造反例。结论是没有阻塞项。4 个应修项和 3 个说明项已在 `ce8b8f514` 处理：

- 新文件可进入任意目标
- 任务台账引用了 amend 前的提交
- 任务视图措辞和非传递判断
- 文档仍引用已删除的 `AssignManagerRole`
- manifest 可被缩小
- 一行超过 120 列
- SO 缺失时 flow_lldb 不报错

之后的两人演练和 ELF 负控又发现两处缺口（B.3 后两项），已修复并补充测试或负控。另有一处 `test_structure` 新用例在真实新增 `card/records/files` 目录时冲突，已在 `20a36cbee` 修正。

审查确认的事项：

- H2 迁移逐行等价：检查顺序、错误码、Data 绑定条件、waiter 和 ingress 一致，lambda 的生命周期安全。
- Legacy、`interfaces/` 和 `frameworks/` 零改动。
- 状态值都在定义词表内，依赖图无环，没有删除依赖边。

## C. H2 业务入口及共享代码治理

### C.1 三类入口模板

[业务入口开发模板](../../../../../../docs/SIM_Development_Guide.md#business-entry)以三个已实现的入口为样板，覆盖 Legacy 入口、Owner、SO 接口、SimModule、Factory、Request/Completion、测试、Oracle 和需要评审的公共文件：

- 查询：IMS `QueryImsSwitch`
- 同步写入：CMI 默认角色
- 异步操作：手动 Primary

模板先按改动类型区分：内部能力、扩展已有入口、新增跨 SO 入口、公开 API。避免每项业务都去改 `SimServiceModule`、`SimModule`、Factory 和 Manager 适配器四处。

### C.2 装配职责整改

- `sim_module_factory.cpp` 约 739 行的 `SimModule::AssignManagerRole` 包含 Data/Voice/SMS 角色资格（已验证卡、有效绑定、清除需要账户、Data 绑定条件）和错误映射，属于业务判断。现已原样移到 `SimLegacyFacade::SetManagerDefaultRole`。新增的 `SetLegacyManagerRole` 保持 `CORE_MANAGER` ingress。`SimModule` 只保留准入和端口检查，把 Card/Topology 查询作为谓词传入。
- 约 555 行的 `AdmitPrimaryCall` 是调用准入、单帧租约、Stop/Drain 和已裁决的手动优先顺序，不修改业务状态，属于装配职责，保留不变。
- 验证：SIM-CMI-DEFAULT-ROLE-REPLACEMENT 的 Both/Oracle 差异为 0；两个 Target 二进制的 `*Role*` 用例通过；调试命中 `SimLegacyFacade::SetManagerDefaultRole`（SO）。

### C.3 AGENTS.md

部件 [AGENTS.md](../../../../../../AGENTS.md#team-development) 第 3 节新增 5 条长期规则，全文约 107 行：

- Owner 实现业务，Assembly 只接线
- 复用已有入口
- 共享文件须说明影响面并交维护角色评审
- 交接后不再新增回放或哈希清单
- 框架缺陷先做最小复现

具体操作放在开发指导中。

### C.4 共享文件维护责任

`SIM_Migration_Tasks.json` 的 `shared_file_ownership` 共 12 行，每行包含：

- `paths`（实际路径）
- `maintainer_role`、`reviewer_role`、`approval`、`rule`
- `assignee: null`

原 `integrator` 改名为 `integration_task`，并注明它不是维护人。新增三行：架构门禁规则与历史证据、Legacy 行为基准、公共框架。

`shared_file_governance` 记录人员状态为 `PENDING_PERSON_ASSIGNMENT`，并写明待确认的最小事项。需要指定人员的角色：

- 装配与 SO 接口维护人
- Card 运行时维护人
- Card Records 维护人
- Device 资源维护人
- Role Assignment 维护人
- 测试工程维护人
- 构建维护人
- 公共框架维护人
- 架构负责人
- 架构与业务负责人（软件教练为门禁规则的评审角色）

### C.5 两个入口演练与热点文件

见 F。热点文件：

- `exports/sim_service_module.h`、`sim_module_factory.cpp`、`legacy_sim_facade.h`
- `role_assignment/legacy_entry.h`
- 生成文件 `cases/sources.gni`、`sim_target_sources.gni` 和流程目录

前三类按维护角色评审。生成文件按开发指导第 7 步重新生成，不手工合并。

## D. H3 迁移任务台账

### D.1 核对范围与结论

按源码符号和流程目录中真实的 GTest ID 核对。逐任务结论写在 `stage_status.T3` 和 `claim_notes`，汇总见[实现核对](../../../../../../docs/SIM_Development_Guide.md#implementation-audit-20261213)。

| 结论 | 任务 |
| --- | --- |
| Host 已实现，产品证据待补（改为 `REUSE_HOST_SAMPLE_PRODUCT_OPEN`） | P3.2-T01 写集与角色字段、P3.3-T01 Primary B/C1、P3.4-T02 Radio 交接、P3.5-T01 Voice/SMS 清除回退、P3.5-T02 Data 恢复 |
| 部分实现 | P3.1-T01 激活（仅 Owner 状态）、P3.2-T02（Core 侧已实现，eSIM 侧无）、P3.3-T02（仅厂商路由决策）、P3.4-T01（Host 成员/路由已实现，厂商端口无）、P2.5-T01（ICCID/GID1/IMSI 透明 EF）、P2.6-T01（单字段 Refresh）、P2.6-T02（EF IMSI） |
| 未实现 | P2.5-T02 线性 EF、P4.1-T01 ADN/FDN、P4.1-T02 PBR/ANR/IAP |
| 原登记已一致，未改 | P1.1（Account）、P1.3-T02（IMS）、P2.1-T01（卡状态） |

### D.2 前置

没有删除或新增依赖边。这些 Host 实现来自 AF-2 样板和 Linux 替换专项，早于前置任务收口，标为 `HOST_IMPLEMENTED_AHEAD_OF_PREDECESSOR`；前置补齐后须复核。依赖图无环，successors 对称。WU-01～WU-09 和产品门禁不变。

### D.3 ADN 与产品门禁

ADN 归 Card，链路为 P2.5-T02 → P2.6-T01 → P4.1-T01/T02，本轮未实施。Primary C1 后电话簿缓存预热的差距归 P4.1-T01。`IccDiallingNumbersManager` 只是借用的 Legacy Owner。CD-ROLE-02 和 Core/Binding 槽位合同保持原状。

正式 `ISimManager` 生产适配器、原生 SO 和 ABI/CFI 已写入 P6.3-T02、P6.2-T01 的计划；Quick Guide 不再把 Host Manager 适配器描述为产品路径。

### D.4 首批可领取任务

[可领取任务视图](../../../../../../docs/SIM_Claimable_Tasks.md)由 `task_board.py` 从 JSON 生成，integrity 检查是否过期。前置不阻塞的 10 个任务：

- Account：P1.1-T01、P1.1-T02
- Card：P2.1-T01、P2.1-T02、P2.4-T01、P2.4-T02
- Device：P2.2-T01、P2.2-T02
- Infrastructure：P6.4-T01、P6.5-T01

视图同时列出各任务涉及的共享维护角色。等待前置 41 个，Host 已实现 8 个，产品门禁 8 个。

### D.5 三任务领取模拟

按领取指导书对 P2.5-T01（Card）、P1.1-T01（Account）、P3.5-T01（Role）走领取流程：

| 任务 | 视图分组 | 已实现与剩余（claim_notes） | 前置 | 结论 |
| --- | --- | --- | --- | --- |
| P2.5-T01 | 等待前置（P2.1-T01、P2.2-T01） | ICCID/GID1/IMSI 已实现；卡型/AID 和其他 EF 剩余 | 前置为 `T1_T2_READY`，未收口 | 可做 T1/T2 取证，T3 等前置。F 中的演练只是实验 |
| P1.1-T01 | 可领取 | 查询基线 10 个用例；精确入口缺口 | 无 | 可领取 T2；T3 记录为 `AWAIT_T2_AND_CONTRACT_EVIDENCE` |
| P3.5-T01 | Host 已实现 | 清除、回退已实现；真实 Provider 失败待补 | — | 不重复开发；只补产品证据 |

三项都能只靠仓内文档得出结论，不需要依赖历史会话。

## E. H4 调试和 Legacy 基准

### E.1 根因与修复

真实 Core 替换用例的 `test.py debug` 用例通过，但所有 SO 断点为 `SYMBOL_UNRESOLVED`，Core 入口为 `SYMBOL_WITHOUT_EXPECTED_SOURCE`。根因有两个：

- `flow_lldb.py` 只为 `sim_test_target_shared_host` 注册 SO 调试镜像。
- 流程目录的源码路径用 `'/services/multisim/' + source` 比较，`../../services/core/...` 永远匹配不上。

修复后：

- 对 `DT_NEEDED` 含该 SO 的任意可执行文件注册镜像。
- Target 生产符号固定解析到该 SO，规范化路径后再比较。
- 可执行文件需要该 SO 但旁边没有副本时报错（复审后补充）。
- 带 ABI 标签的函数（如返回 `std::string`）先按名查找，找不到时用锚定的正则匹配同一限定名（演练发现，`98c18f51c`）。

### E.2 命令

从仓库根目录执行，`T=telephony_core_service/services/multisim/test/scripts`：

```sh
python3 -B $T/test.py debug --filter PrimaryReplacement.ProtocolThroughCore \
  --boundary-breakpoint 'TargetImsManager::SetPrimarySlotId' \
  --boundary-breakpoint 'OHOS::Telephony::MultiSim::SimResourceRadioRuntime::SwitchPrimaryRadio'
python3 -B $T/test.py debug --filter DefaultRoleReplacement.AssignThroughCoreManagerInner \
  --boundary-breakpoint 'OHOS::Telephony::MultiSim::SimLegacyFacade::SetManagerDefaultRole'
python3 -B $T/test.py debug --backend legacy --filter RealSimPrimary.C0CoreToRealManagerAndController \
  --breakpoint 'OHOS::Telephony::MultiSimController::SetPrimarySlotId'
python3 -B $T/test.py debug --target sim_test_target_shared_host \
  --filter SimServiceSharedTestFixture.TwoCardDiscoveryAndRoleAssignment
```

### E.3 断点与调用栈

在 HEAD `491d7c829` 上执行，四个场景 rc=0。镜像列中的 `libtel_sim_service_host.so` 表示断点解析到独立 SO，可执行文件名表示断点在 Core/CMI 或测试宿主中。

| 场景 | 结果 | 命中断点 · 镜像 · 源文件 |
| --- | --- | --- |
| Legacy Primary | PASS | `MultiSimController::SetPrimarySlotId (inlined into SimManager::SetPrimarySlotId)` · sim_primary_slot_real_test · `multi_sim_controller.cpp` |
| Target Primary（Core → Manager 适配器 → SO） | PASS | `TargetImsManager::SetPrimarySlotId` · sim_test_replacement_target_host · `target_ims_replacement_host.cpp:70`<br>`MultiSim::SimAssignmentService::StartPrimarySwitch` · libtel_sim_service_host.so · `assignment_service.cpp:322`<br>`CoreServiceSim::SetPrimarySlotId` · sim_test_replacement_target_host · `core_service_sim.cpp:517`<br>`MultiSim::SimModule::SetManualManagerPrimarySlotId` · libtel_sim_service_host.so · `sim_module_factory.cpp:631`<br>`MultiSim::SimResourceRadioRuntime::SwitchPrimaryRadio` · libtel_sim_service_host.so · `resource_radio_runtime.cpp:260`<br>`MultiSim::SimModule::RefreshProtocolCards` · libtel_sim_service_host.so · `sim_module_factory.cpp:435`<br>`MultiSim::SimCardObservationRuntime::PrepareStatusRead` · libtel_sim_service_host.so · `card_observation_runtime.cpp:152` |
| Target CMI 默认角色（另一 Target 场景） | PASS | `CoreManagerInner::SetDefaultCellularDataSlotId` · sim_test_replacement_target_host · `core_manager_inner.cpp:2036`<br>`MultiSim::SimLegacyFacade::SetManagerDefaultRole` · libtel_sim_service_host.so · `legacy_primary_entry.cpp:151`<br>`MultiSim::SimAssignmentService::SetDefaultRole` · libtel_sim_service_host.so · `assignment_service.cpp:1280` |
| 共享 SO 宿主 | PASS | `MultiSim::CreateSimServiceModule` · libtel_sim_service_host.so · `sim_service_module.cpp:259`<br>`MultiSim::CreateCoreSimModule` · libtel_sim_service_host.so · `sim_module_factory.cpp:1114`<br>`MultiSim::SimModule::SetPrimarySlotId` · libtel_sim_service_host.so · `sim_module_factory.cpp:619` |

调用栈（自内向外）：

- Legacy：MultiSimController::SetPrimarySlotId @ multi_sim_controller.cpp:1495 ← SimManager::SetPrimarySlotId @ sim_manager.cpp:480 ← CoreServiceSim::SetPrimarySlotId @ core_service_sim.cpp:547 ← Sim028Host::PrimaryEnvironment::SetPrimarySlotId @ primary_environment.h:195
- Target Primary：SimResourceRadioRuntime::SwitchPrimaryRadio @ resource_radio_runtime.cpp:260 ← SimAssignmentService::SubmitRadioOutsideCommit @ assignment_service.cpp:1950 ← SimAssignmentService::SubmitProtocolRound @ assignment_service.cpp:2007 ← SimAssignmentService::SubmitProtocolCheck @ assignment_service.cpp:2042 ← SimAssignmentService::ExecuteThreePhasePrimarySwitch @ assignment_service.cpp:644 ← SimAssignmentService::ExecutePreparedPrimarySwitch @ assignment_service.cpp:453 ← SimAssignmentService::StartPrimarySwitch @ assignment_service.cpp:357 ← StartLegacyPrimarySwitch @ assignment_service.cpp:53 ← SimModule::RunPrimarySlotSwitch @ sim_module_factory.cpp:692
- Target 角色：SimLegacyFacade::SetManagerDefaultRole @ legacy_primary_entry.cpp:151 ← SimModule::SetManagerDefaultRole @ sim_module_factory.cpp:728 ← （SO 入口 lambda）@ sim_service_module.cpp:237 ← （Manager 适配器）@ target_ims_replacement_host.cpp:76 ← CoreManagerInner::SetDefaultCellularDataSlotId @ core_manager_inner.cpp:2041 ← _ZZN4OHOS9Telephony8MultiSim4Test12_GLOBAL__N_17SetRoleERNS2_22ImsReplacementTestHostERKNS3_21DefaultRoleTestRecordEiENK3$_0clINS0_16CoreManagerInnerEEEDaRT_ @ default_role_replacement_test.cpp:42

完整记录见 [debug_records.json](debug_records.json)。VS Code GUI 未操作，记为 GUI_NOT_RUN。

### E.4 Legacy 本地差异与行为基准

- 对固定上游 `26ab42bff`（2026-12-02 同步）：1031 个文件逐字节相同。43 个本地修复按上游、修复后和 patch 的 SHA-256 登记，3 个本地新增单独登记。另有 49 个文件只有权限位差异（100755→100644），字节相同。
- 更正上一轮评估：此前说只登记了 13/30 个 Legacy 文件，这是错误的。全部 30 个内容不同的 `services/sim` 文件都已有指纹。真正的缺口是 `check_upstream_sync.py` 只有单元测试，没有在实际树上运行。现已接入 `test.py integrity`。另外 `core_service_sim.cpp` 相对上游的差异为 +139/−45，不是此前所说的 +184。
- [Legacy_Behavior_Baseline.json](../../Legacy_Behavior_Baseline.json) 把 46 项分为 6 组，门禁要求每项恰好属于一组：

  | 分组 | 项数 |
  | --- | --- |
  | lifecycle-stop-repair | 32 |
  | core-admission-drain | 2 |
  | upstream-sync-retained-lifetime | 7 |
  | build-manifest | 2 |
  | work-repository-entry-docs | 2 |
  | native-entry-regression-test | 1 |

  每组记录类别、目的、外部行为、对 Oracle 的影响、证据和待确认事项。受保护的同步记录 `Upstream_Sync_Test_Adaptation.json` 保持冻结字节。本轮曾修改该文件，文档引用门禁发现后已撤回修改，这一过程没有进入任何提交。
- Oracle 参照是“上游 + 登记的本地修复”，不是纯上游。
- CoreServiceSim 准入（`be63ae124`）的结论：
  - Admission 包住异步/PIN 执行和 `SetPrimarySlotId`。
  - `StopAccepting` 没有生产调用方。
  - `PostTask` 失败时返回 `TELEPHONY_ERR_LOCAL_PTR_NULL`/false；上游在这种情况下静默丢弃回调。
  - `GetSimManager` 在锁内复制指针。
- 待确认的差异：
  - `PostTask` 失败返回码的业务确认
  - 交付官方前，Stop/Drain 准入作为上游修复提交，还是只保留在工作仓
  - lifecycle 修复在失败路径上的响应变化

## F. 团队并行开发综合演练

在克隆中进行，没有进入 main。分支先基于 `49f292cf1` 完成构建和测试，再把两次提交重放到 `ce8b8f514` 上，重跑合入、静态门禁和调试；之后的 `98c18f51c`、`491d7c829` 只改调试工具和 ELF 检查，演练调试使用了 `98c18f51c` 的工具。明细见 [drill_results.json](drill_results.json)。

| 项目 | 任务 A | 任务 B |
| --- | --- | --- |
| 实际任务编号 | P2.5-T01 卡型/AID 与透明 EF | P1.1-T01 账户查询（GetTargetSimId） |
| Legacy 入口 | `SimFileController::ObtainElementFilePath`、`IccFileController::ObtainElementFileForPublic` | `MultiSimController::GetTargetSimId`（out 先置 0，越界返回 `ARGUMENT_INVALID`） |
| 业务 Owner | Card（`card/records/files/`，`runtime_core`） | Account 查询，经兼容层 `SimLegacyFacade`；Owner 复用 `SimTopologyService::FindBinding` |
| 已有实现 | Target 路径由端口提供，没有路径表 | 无 GetTargetSimId；`FindBinding` 已存在 |
| 实施范围 | 新增 `ef_path.h/.cpp`，按 Legacy 表实现 `FindSimElementFilePath`；登记 BUILD.gn 和 gni | 新增 `SimLegacyFacade::GetTargetSimId`。初稿把 `TELEPHONY_ERR_*` 写进 Account Owner，按模板改到兼容层 |
| 公共文件修改 | 无（新文件进入 Card 已有目标；生成文件重新生成） | `legacy_sim_facade.h`（兼容契约共享路径，需维护角色评审） |
| 测试 | `MigrationP25T01.SimPathsFollowLegacyControllerTables` PASS（单独构建及与 B 合并后均通过） | `MigrationP11T01.TargetSimIdResetsOutputAndRejectsUnknownSlot` PASS（单独构建及与 A 合并后均通过） |
| 调试 | 修复前 `SYMBOL_UNRESOLVED`（ABI 标签）；`98c18f51c` 后 HIT `FindSimElementFilePath[abi:cxx11]` @ `ef_path.cpp:41` ← `p2_5_t01_test.cpp:27` | HIT `SimLegacyFacade::GetTargetSimId` @ `legacy_account_entry.cpp:103`，HIT `SimTopologyService::FindBinding` @ `topology_service.cpp:509` |
| 门禁 | structure/test_structure/integrity/docrefs PASS | integrity 第一次 FAIL：测试替身命名须带 Stub/Fake 等前缀；改名后 PASS |

| 合入 | 结果 |
| --- | --- |
| A 先 B 后（`--no-ff`） | 只有 `cases/sources.gni` 冲突。按开发指导第 7 步重新生成后：两个父提交，structure、test_structure、integrity、docrefs 均 0，`run_architecture --with-gn --migration` 0 |
| B 先 A 后 | 同上，同上，`run_architecture` 0 |
| B 变基到 A（线性） | 一步重新生成，structure、test_structure、integrity、docrefs 均 0 |
| 三种结果的树 | 三者树 ID 相同：`62100d5bc313` |
| 合并结果构建与测试 | 在 `49f292cf1` 基线上的 A 先 B 后合并结果：`sim_test_target_host` 构建通过，两个新用例同时通过；最终候选上的合并结果完成调试，两个任务的断点均命中 |

发现并已处理的开发问题有四个：

1. 两人在同一有序列表中追加，生成文件必然冲突。开发指导新增第 7 步：不要手工合并，重新生成即可。
2. 测试替身命名规则由门禁强制执行。
3. 错误码映射属于兼容层。这一点模板已有说明，演练证明它确实能引导开发者改正。
4. 返回 `std::string` 的生产函数无法设置调试断点。已在 `flow_lldb` 修复，不需要开发者处理。

## G. 工程验收

命令都从仓库根目录用 `python3 -B telephony_core_service/services/multisim/test/scripts/test.py` 执行，结果为本轮实际运行。原始报告在本机 `.host-out` 和临时目录中，不入库，本表和同目录的 JSON 是摘要。`491d7c829` 之后只提交本报告、证据文件和 Execution State 记录。

| 项目 | 命令 | 运行的提交 | 结果 | 范围 |
| --- | --- | --- | --- | --- |
| Legacy 全量 | `all --backend legacy --ci` | `491d7c829`（另在 `ce8b8f514` 运行一次，也通过） | PASS，27 步 | 187 个业务用例；另 2 个能力负控探针按设计报告 UNSUPPORTED/BLOCKED，其步骤为 PASS。含文档引用、integrity、architecture、technical、device-static、migration-equivalence、mutation |
| Target 全量 | `all --backend target` | `491d7c829`（另在 `20a36cbee` 运行一次，也通过） | PASS，19 步 | 327/327 用例，含共享和替换二进制边界、5 项业务执行 |
| Shared | `run --target sim_test_target_shared_host --full-evidence` | `491d7c829` | PASS | 5/5 |
| Both/Oracle | `all --backend both --compare-with-oracle` | `98c18f51c`（之后只改 ELF 检查脚本） | PASS | 26 个场景，Legacy/Target 差异 0，Oracle 差异 0；已批准差异 1 项（`SIM-CMI-DATA-EMPTY-SLOT`，CD-ROLE-02，原有） |
| ASan | `all --backend target --target sim_test_target_shared_host sim_test_replacement_target_host --sanitizer asan` | `491d7c829` | PASS | 36/36，两个边界检查通过 |
| TSan | 同上，`--sanitizer tsan` | `491d7c829` | PASS | 36/36，两个边界检查通过 |
| 架构 | `run_architecture.py --with-gn --migration` | `491d7c829` | PASS | structure、test_structure、历史基线回放（67 个冻结文件和基线快照）、GN 骨架 |
| GN/ELF | `check_shared_binary.py`（随 build/all 运行） | `491d7c829` | PASS | 默认、替换、ASan、TSan、调试构建 |
| technical | `technical` | `491d7c829` | PASS | — |
| mutation | `mutation` | `491d7c829` | PASS | PUK、ready 两个变异体均被检出，恢复构建后恢复用例通过 |
| integrity / naming / 任务视图 / 上游同步 | `check_test_integrity.py`（随 all 运行） | `491d7c829` | PASS | 含命名、任务视图、`check_upstream_sync`（1031 个字节一致、43 项修复、3 项新增，全部分组） |
| 文档引用 | `check_document_references.py` | `491d7c829`；报告提交后再执行一次 | PASS | — |
| 调试 | `debug`（E.2 的四条命令） | `491d7c829` | PASS | Legacy、Target Primary、Target 角色、共享宿主断点均命中；GUI_NOT_RUN |
| 负控 | 见 B.5 | `ce8b8f514` / `491d7c829` | 全部按预期 FAIL | 静态 20 项、ELF 6 项、Oracle 2 项 |
| 两人演练 | 见 F | `ce8b8f514` 基线 | PASS | 两种合入顺序、线性变基、合并后构建测试和调试 |


## H. 剩余问题及工作归属

- 架构师：确认共享门禁规则的维护方式；裁决 Legacy 准入修复的上游提交方式（E.4）；在维护人确认前临时评审共享路径。
- 软件教练：组织维护人指定；按可领取视图安排首批 T1/T2；推广生成文件冲突处理方式。
- 开发人员：剩余业务迁移按任务台账进行。重点是 ADN 链路（P2.5-T02 → P2.6-T01 → P4.1）、激活（P3.1）、eSIM 偏好（P3.2-T02）、厂商路由（P3.3-T02、P3.4-T01），以及各部分实现任务的剩余范围。
- 产品集成团队：正式 `ISimManager` 适配器（P6.3-T02）；原生 SO、导出、ABI/CFI 和装载（P6.2-T01）；SA/IPC、Provider、RIL/HDI 和真实设备（P6.x、P7.3）；CD-ROLE-02 的外部兼容证据。
- 需要人工裁决或人员确认：H07 维护人员；CD-ROLE-02；Legacy 准入修复的返回码变化。

没有基础架构交接阻塞，不新增架构建设任务。

## I. Git 交付

- 起点：HEAD、本地 main、`origin/main` 和 GitHub `refs/heads/main` 均为 `32b201672f3446cb267299365dc6c16c3d152b90`，工作区干净。
- 远端：`origin` = `zjuluowu/multisim`，分支 main，普通快进推送，不使用 force push。没有向 OpenHarmony 官方远端或外部 Telephony 仓库推送。

| 提交 | 内容 |
| --- | --- |
| `fafc6e378ca3799bfbe8c59c0489cf94fbf79cb0` | H1 历史回放冻结与持续门禁 |
| `c5a4f7683d7517454bacd6f84ed6412a2ea62dea` | H2 装配职责整改、入口模板、AGENTS.md、共享文件治理 |
| `89f463198a350c08a1f16266f83d631682b9f7b8` | H4 跨 SO 调试与 Legacy 行为基准门禁 |
| `49f292cf1d3cbbd78952e66d4f07ec76a3f5e05b` | H3 任务台账与可领取视图 |
| `ce8b8f5142f2733ccd467b8e028c7ccb2937a810` | 定向反审修复 |
| `20a36cbee3a42daf262987a47e907baebf46975e` | 目录归属负控用例防冲突 |
| `98c18f51cfe7b840f1366cfc7129d908f273d18e` | 调试支持 ABI 标签函数 |
| `491d7c8294c223610b9d496c79e74cfa012efcda` | 共享测试可执行文件不得重复编译 Target 生产源码（完整验收候选） |
| 本报告所在提交 | 验收报告、证据摘要、Execution State 记录（只改文档和证据） |

最终交付提交相对 `491d7c829` 只增改 `telephony_core_service/docs/SIM_Refactor_Execution_State.md` 和本目录文件；生产代码、BUILD/gni、测试、脚本和门禁与完整验收候选逐字节相同（可用 `git diff --stat 491d7c829 HEAD` 核对）。推送后的 HEAD、本地 main、`origin/main`、GitHub `refs/heads/main` 完整 SHA 由 `git rev-parse` 和 `git ls-remote origin refs/heads/main` 核对，结果见本轮交付答复。

未提交：`.host-out` 构建产物、`default.profraw`、`opencode.json`、两人演练分支和负控改动（只在临时克隆中）。
