# Windows VS Code + WSL SIM Host

## Target 按 GoogleTest ID 调试

从仓库根执行。已有 Verify 构建的依赖记录时，可把增量 Developer 输出放在与
VS Code 一致的 WSL 缓存目录。

```sh
TEST=telephony_core_service/services/multisim/test
SIM_HOST_DEBUG="$HOME/.cache/multisim/host"
PRIMARY=AF2Primary.LiveDualSimSetPrimaryThroughLegacyEntry
python3 -B "$TEST/scripts/test.py" build --backend target --debug-build \
  --out "$SIM_HOST_DEBUG" --dependency-config .host-out/replacement.json
python3 -B "$TEST/scripts/test.py" debug --backend target \
  --out "$SIM_HOST_DEBUG" --dependency-config .host-out/replacement.json --filter "$PRIMARY"
python3 -B "$TEST/scripts/test.py" debug --backend target --interactive \
  --out "$SIM_HOST_DEBUG" --dependency-config .host-out/replacement.json --filter "$PRIMARY"
```

省略 `--out` 时 CLI 使用 `.host-out/debug/build/sim_test_target_host`，依赖记录来自
默认 Verify 输出。统计、Oracle 和常规回归继续使用 Verify ELF。
批处理保存 `lldb.log`、`breakpoints.jsonl`、`case.xml` 和 `result.json`。
交互过程的实际命中栈也写入 `breakpoints.jsonl`，用 `quit` 结束后查看报告。

| 状态 | 读法 |
| --- | --- |
| `HIT` | 现场命中生产符号，JSON 包含实际函数、源码和栈 |
| `SYMBOL_UNRESOLVED` | LLDB 找不到该函数的可执行位置或函数条目 |
| `SYMBOL_WITHOUT_EXPECTED_SOURCE` | 符号有位置，DWARF 源文件与生产路径不符 |
| `SYMBOL_WITHOUT_EXECUTABLE_LOCATION` | 函数条目存在，但 LLDB 找不到可设断点的指令位置，检查优化/内联及 DWARF |
| `RESOLVED_NOT_EXECUTED` | ELF 中定位成功，本次完整测试未经过该位置 |
| `RUN_INCOMPLETE` | 调试进程未正常完成，查看 LLDB 日志及 XML |

已解析位置记录 DWARF 的 `optimized` 和 `inlined` 标识。无该信息时，符号缺失
不能单凭一次未命中归因给内联。可添加 `--boundary-breakpoint '完全限定符号'`
查看 Fake/记录型端口。它是辅助断点，生产命中与单例结果单独判定。
旧有 `--breakpoint` 仍可指定一个自定义断点。

在 VS Code 的 **Run and Debug** 选择 **SIM Target (step-through)**，输入完整
GoogleTest ID。前置任务编译 Developer ELF，`preRunCommands` 加载同一份映射。
Debug Console 显示符号解析、ELF 路径和 SHA256。Primary 正例先停在
`SimModule::SetPrimarySlotId`，继续可到 `SimTopologyService::ReadPrimaryTarget` 和
`SimAssignmentService::StartPrimarySwitch`。按 F10 单步，观察 `slot`、`caller`、`facts.binding`
及生成的 `request`。在 Testing 面板使用 **Debug Test** 时可手动设置源码断点。
演示及原始证据见[专项质量报告](evidence/test_engineering/README.md)。

## Testing 面板、源码定位和断点

1. 在 VS Code 用 **WSL: Reopen Folder in WSL** 打开仓库根目录。在 WSL 扩展端安装 TestMate C++、CodeLLDB 和 clangd。
2. 首次执行 **Tasks: Run Task → Prepare Testing Panel**。它先以 Verify
   输出准备 Legacy，再以 Developer 输出准备 Target，并分别检查 XML
   源码位置。Legacy 的固定依赖记录在 `.host-out/replacement.json`；
   Target Developer 只显式继承该已校验记录。
3. 打开测试 CPP，选中 Testing 面板中的用例。点击 **Run**，或设置源码断点后点击 **Debug Test**。即使同一文件显示在多个程序下，用例也使用所在行的可执行程序及后端。

Legacy C0 的真实断点必须设置在
`telephony_core_service/services/core/src/core_service_sim.cpp`。仓库中的
`test/framework/internal/host/g2a_reference/core_service_sim.cpp` 是仅供
`sim_g2a_query_test` 使用的只读 G2a 参考实现；它不属于
`sim_primary_slot_real_test`，在其中设置断点不会由 Legacy C0 命中。
Prepare 会自动过滤该重复源码的 clangd 索引，并用 LLDB 核对真实 ELF 的
CompileUnit 和生产源码行。首次 GUI 调试若仍显示旧源码，可关闭旧编辑器
标签后按真实路径重新打开并刷新 Testing。

该 Legacy C0 场景已有后续人工验收：
`RealSimPrimary.C0CoreToRealManagerAndController` 通过 Windows VS Code
Testing 面板 Debug Test，断点命中 Core → Manager → Controller 调用链。
`GUI_MANUAL_VALIDATION = PASS`，来源为
`ARCHITECTURE_OWNER_MANUAL_CONFIRMATION`。原始自动化采集记录仍保留
当时的 `GUI_NOT_RUN`。此确认仅覆盖指定 C0 场景，不是 Copilot GUI
自动化结果，也不证明其他 GUI、产品设备或 HIL。

日常 Target 开发优先把输出放在 WSL ext4，使用 `--debug-build`；它独立编译
`-O0 -g` 的产物，修改生产 CPP 后只重建该 Target ELF。VS Code
Target 目录固定为 `${HOME}/.cache/multisim/host/debug/build`；Run 与
**SIM Target (step-through)** 的 Debug 共用同一个 ELF、cwd、运行库路径及
profile 环境。正式回归和验收继续使用 `.host-out` Verify 配置，不能用
Developer 产物代替。未修改热路径的 TestMate 等价链路约 P50 1.01 秒、
P90 1.24 秒；普通生产 CPP 修改仍受 `/mnt/e` 读源及 Gold 链接影响。
详细分解见
[专项报告收尾章节](../../../../docs/reference_archive/test_engineering/SIM_Host_Development_Efficiency_Optimization_Report.md#收尾异步屏障与-developer-构建)。

TestMate 在 Run 和 Debug 前执行该程序的任务。任务退出非零时操作中止，构建日志位于任务输出所指向的报告目录。每例使用单独进程及 `%p` profile。Legacy 的真实 Primary 和 Bootstrap 日常使用双槽、single-active 模型。需要双激活 C0 时选择 **SIM Legacy C0 (dual active)** 启动配置。调试启动默认使用本机 DWARF，关闭 LLDB 外部符号查询以避开网络等待。Target 常规 Debug 使用 DWARF，遇到优化后不可见的变量或内联函数时选择 **SIM Target (step-through)**，使用独立的 `${HOME}/.cache/multisim/host/debug/build` 目录。

Legacy 全业务需要普通 Verify 构建。该配置的 ELF 保留 DWARF，可用 **SIM Legacy C0 (dual active)**
或 `test.py debug --backend legacy` 进入生产源码。Legacy 引用了 Host 未提供的产品函数，普通构建用中止桩代替，见
[Host 缺少的产品函数](../README.md#host-lto)。`-O0` 的 Developer 配置只支持 Target，早期的链接失败记录见
[基础阶段证据](evidence/af2_m9_foundation_20261126/legacy-developer-link-failure.log.gz)。


首次枚举及 ELF 变更后，TestMate 用 GoogleTest XML 获取源码位置。已验证的 ELF 未更新时，TestMate 按 ELF 修改时间与发现配置复用 XML。新增、删除或改名 TEST 后先运行对应的前置构建或
**Build Target Host (Developer)**，再刷新 Testing。新建 Target
测试 `cases/target/**/*.cpp` 自动更新源码清单；新建 production CPP 必须先登记
所属逻辑 GN Owner，Host 闭包会拒绝只有自动源清单、没有逻辑 Owner 的 CPP。
XML 检查记录在 Prepare 报告的 `editor/locations.json`。

## 随当前 CPP 文件筛选用例

测试树按“可执行程序 → 测试源码文件 → 用例”分组。先完成 Prepare Testing Panel 并刷新，再打开某个测试 CPP，在左侧 Testing 面板的筛选输入框输入 `@doc`，或点击该输入框右侧的漏斗并勾选“Show in Active File Only（仅显示当前文件）”。启用后，切换到另一个测试 CPP，面板会自动显示新文件中的用例，无需重新构建或逐次输入文件名；面板须保持打开。

例如打开 cases/developer_copy_test.cpp 时显示 SimTest.DualSimPinUnlockAfterWrongPin；切换到 cases/pin_failure_isolation_test.cpp 时显示 SimTest.WrongUsimPinDoesNotBlockSimPeer。用例继续支持源码跳转和 Debug Test。

`@doc` 是 VS Code 内置的测试视图筛选状态，不是 settings.json 配置项，仓库配置不能默认替用户打开该开关。需要在实际使用的 VS Code 窗口启用；若重开窗口后筛选清空，再输入 `@doc` 即可。删除 `@doc` 或取消勾选可恢复全部测试。打开不包含已发现用例的生产 CPP/头文件时列表为空是当前文件筛选的预期行为。若测试 CPP 也为空，先移除其他名称/状态筛选，再确认打开的是同一个 WSL 仓库、已构建发现用例，并刷新测试列表。

依据：[VS Code 测试筛选](https://code.visualstudio.com/docs/debugtest/testing)、[TestMate 分组配置](https://github.com/matepek/vscode-catch2-test-adapter/blob/master/documents/configuration/test.advancedExecutables.md#testgrouping)。本批仅核对配置和真实枚举映射，未声称已经在GUI中打开此筛选。

C0 主卡单例的旧实现析构/ICCID注销问题已修复，资源清理断言保持；修复前后、反向验证及当前其他失败见[本批证据](archive/c0_lifetime_fix_20261117/README.md)。查询切片只构造未初始化Manager，其Host链接边界被调用即报错，不能用这些切片证明完整对象图清理。

## 回归、差分与准入

| VS Code 任务 | 执行范围 |
| --- | --- |
| Run Legacy Regression | Legacy 全部业务目标，常规初始化模型 |
| Run Target Regression | Target Host 全部业务用例 |
| Run Both Backends | 输入冻结 Scenario ID，两边按原映射运行并与 Oracle 比对；ID 无实现时报告 BLOCKED |
| Verify / CI (Legacy admission) | Legacy 业务覆盖清单、完整依赖校验、架构与技术检查、真实执行审计、Mutation、Profile Safety 及 CI 准入 |
| Verify Target Host | Target 全量、完整依赖校验、架构与技术检查及 Target 真实执行审计 |

报告默认在 `.host-out/results`。完整架构检查要求仓外执行，入口会按需准备临时目录并将结果保存在本次报告的 `architecture/`。历史失败签名固定，五个已解决条目必须通过。CLI 的 `run --backend both` 默认执行全部已支持的冻结差分场景，`--filter <Scenario ID>` 选择其中一个。早期性能验收通过 CLI 核对默认构建目录的八个程序和源码位置。性能记录见 [专项报告](../../../../docs/reference_archive/test_engineering/SIM_Host_Development_Efficiency_Optimization_Report.md)。

`Run Selected Test` 只要求用例名，在命令行可用 `--backend` 与 `--target` 明确选择。批处理 **Debug Selected Test (LLDB evidence)** 也只需完整测试 ID，Target 按映射获取断点。
命中后记录调用栈并继续运行。交互单步可用 Target 启动配置或 Testing 面板的
**Debug Test**。CLI 默认每次执行增量检查，`--no-incremental-build` 显式选择已有 ELF。

人工复核记录应包含测试 ID、前置任务选择的 ELF、断点所在源码、生产栈、单步观察及
最终测试结果。将独立开发人员的发现与实施侧留存的 GUI 证据分别记入
[专项质量报告](evidence/test_engineering/README.md)。

### 为什么双端相同还要核对取值和变异

| 可能漏报的业务问题 | 门禁依据 | 缺证时的处理 |
| --- | --- | --- |
| 测试读了卡状态，却把固定的“在位”作为实际值返回。超时后写死映射未变，或者从成功码推断 modem 已交换，也能产生零差异 | 每行核对用例和操作。对在位、超时映射、成员路由与 COMPLETE 结果，额外检查驱动返回字段是否引用相应读取、回执或实际发送的载荷 | 取值脱离观测时记录 `OBSERVATION_VALUE_DISCONNECTED`，不得声明双端等价 |
| 在位查询和删卡写库位于同一个源文件。错挂删卡变异会让查询看起来已验证 | 从登记入口逐段检查调用和目标函数内唯一替换点。独立回执须登记驱动方法，Legacy 事件须能找到发出和对应处理函数 | 无法连接的变异不计入该场景 |
| 变异 ID 未变但断言已改，或者构建失败也被汇总成“检出” | 新报告携带执行时的变异定义摘要。读取同包的三份运行记录，核对后端、程序、用例、构建、XML、预期业务断言，以及恢复后的结果 | 缺少原始报告、旧定义、崩溃或未恢复均不能作为检出证据 |

移动变异报告时请保留与 `result.json` 同级的 `runs/` 目录。上述检查覆盖已登记的调用和简单返回表达式，无法证明任意 C++ 分支都执行过。设备实测、实际变异检出及独立复核仍须分别记录。Target 请求存储和 Legacy PIN 等待只做各自回归，不计入双端等价。

<a id="af2-m1-debug"></a>

## AF-2 M1 从真实对象图单步

从仓库根执行，首次构建按[测试入口](../README.md)指定固定依赖。M1 用例与既有 C0/B/C1 用例一起链接在 `sim_test_target_host`。

```sh
TEST=telephony_core_service/services/multisim/test
python3 -B "$TEST/scripts/test.py" run --backend target \
  --filter AF2Module.FactoryPublishesRealTopologyAndRunsC0 --out /tmp/af2-m1/host
lldb /tmp/af2-m1/host/build/sim_test_target_host
```

在 LLDB 中用 `settings set target.disable-aslr false` 及 `settings set target.env-vars LLVM_PROFILE_FILE=/tmp/af2-m1/lldb-%p.profraw`，设断点后执行 `run --gtest_filter=AF2Module.FactoryPublishesRealTopologyAndRunsC0`。在 VS Code Remote-WSL Testing 中可选中同一单例运行 Debug，再按下表设置源码断点。

| 文件与断点 | 现场观察 |
| --- | --- |
| `infrastructure/assembly/sim_module_factory.cpp` 的 `CreateCoreSimModule`、`SimModule::SeedAccount` | 工厂签发 `epoch_`、接纳只读 `catalog_`，构造唯一的 `resources_`、`sessions_`、`topology_` 和共享的 `assignment_`。看 `confirmed.application`、`generation`、两条账户证明和 `radio_` 借用的同一屏障。 |
| `account/topology_service.cpp` 的 `AcceptStoredDiscovery` | 核对 `observation.session.epoch` 与 H、`account.subscription`、原 Store 证明和实际 Binding。M1 的输入是启动时已确认的卡及账户。 |
| `role_assignment/assignment_service.cpp` 的 `StartPrimarySwitch` 与 `role_assignment/assignment_store_adapter.cpp` 的 `WriteTrackedParameter` | `command.expectedBinding` 固定原订阅、槽和版本，`request` 带实例 epoch。观察 C0 的 `simPrimaryProjectionReceipt_`、参数调用、Primary/Data 投影及原完成。平台观察来自 R，设备提交次数为零。 |
| `SimModule::StopAcceptingAndDrain` 与 `SimModuleDeleter::operator()` | `ReadCloseReceipt()` 可查看原执行帧、角色、卡传输、Radio 投递及 Store 原票。宿主在返回未排空时保留操作入口供核对和重读，Drain 成功后释放最后一个句柄。普通单例走匹配 deleter。 |

### 为什么按卡接纳主卡命令

单卡命令占用全部端口会挡住邻卡读取 ICCID。三阶段协议若只锁首个成员，其他参与卡可能在 UPDATE 前被并发改写。为此，原生替换工厂要求以 `SimCoreModulePorts::simCardPorts_` 提供本代 ESIMLSICFG 已确认的槽到卡端口映射。同一卡的 Radio 与卡文件操作使用一致的物理资源键，不同卡不可共用。SIMSLOT 对应的当前 modem 和成员能力由 Radio 观测提供，不能从槽序号、端口或配置卡数推算。

单卡操作只占目标卡，三阶段协议在 CHECK 前一次申请参与卡的全部资源，直至设备结束或按原恢复规则解除隔离。重复端口、非法槽、空键或缺少本代恢复证据会阻止装配，未配置端口的请求不会发给设备。映射按实例代次固定，若端口变更，应先排空再用新映射装配。保留的显式资源组只供模拟不可拆分命令的 Host 夹具使用。复现见 `AF2Primary.HostDomainsControlRadioAndCardContention` 和 `AF2Primary.FormalThreePhaseUsesTwoNativeMembersAndOriginalWait`。

持有同一物理域的另一个执行实例、未排空的旧命令和真实硬件复用仍按产品门禁取证。工厂在 M1 只开放观察及 C0，B/C1 的旧组件夹具继续单独回归。Store 效果未确认时，原请求和写权留在 A，图保留，后继写拒绝，M3 已接入原操作证据核对，见本页 M3。

M2 的实时卡观察、账户绑定和可运行单例见下节。

<a id="af2-m2-debug"></a>

## AF-2 M2 从实时卡观察单步

从仓库根执行。首次构建按[测试入口](../README.md)设置固定依赖。用例位于 `test/cases/target/infrastructure/sim_module_integration_test.cpp`，其 fixture 接入可控制原操作证据的 Host Store 端口，其他对象由正式工厂创建。

```sh
TEST=telephony_core_service/services/multisim/test
python3 -B "$TEST/scripts/test.py" run --backend target \
  --filter AF2Discovery.LiveCardDiscoveryCreatesAccountAndBinding --out /tmp/af2-m2/host
lldb /tmp/af2-m2/host/build/sim_test_target_host
```

在 LLDB 中设 `settings set target.disable-aslr false` 及 `settings set target.env-vars LLVM_PROFILE_FILE=/tmp/af2-m2/discovery-%p.profraw`，再运行 `run --gtest_filter=AF2Discovery.LiveCardDiscoveryCreatesAccountAndBinding`。VS Code 可用现有 Target Host 配置与同一过滤名。优化构建如果内联了 R 或 Registry 的函数，选择 **SIM Target (step-through)**。

```mermaid
sequenceDiagram
    participant H as SimModule
    participant R as SimCardObservationRuntime
    participant T as SimTopologyService
    participant I as SimAccountStore
    participant A as SimAssignmentService
    H->>R: ObserveVerifiedCard
    R->>R: PublishVerifiedSession
    R->>T: RegisterCardDiscoveryObservation
    R->>T: DiscoverAccount
    T->>T: BeginStore signs original call
    T->>I: MatchDiscoveryAccount
    T->>A: PrepareAccountRoleFragment
    T->>I: WriteDiscoveredAccount once
    I-->>T: Original call, identity, column evidence
    T->>A: AcceptDiscoveredRoleProjection
    T->>T: PublishDiscovery and PublishBinding
    T->>A: FinalizeInitialRoleReservation
    A-->>T: Exact receipt
    T->>A: ConfirmInitialRoleReceipt
    H->>T: ReadAccount and FindBinding
```

```mermaid
classDiagram
    SimModule *-- SimCardObservationRuntime
    SimModule *-- SimSessionRegistry
    SimModule *-- SimTopologyService
    SimModule --> SimAssignmentService
    SimCardObservationRuntime --> SimSessionRegistry
    SimCardObservationRuntime --> SimCardObservationSink
    SimTopologyService ..|> SimCardObservationSink
    SimTopologyService *-- SimDiscoveryStoreTicket
    SimTopologyService *-- SimAccountRegistry
    SimTopologyService *-- SimBindingIndex
    SimDiscoveryStoreTicket --> SimSessionRef
    SimDiscoveryStoreTicket --> SimDiscoveryCallRef
    SimDiscoveryCallRef --> SimAccountRoleFragment
    SimBindingIndex --> SimBindingRef
    SimAccountRegistry --> SimAccountRecord
    SimBindingRef --> SimAccountRecord : SimSubscriptionId
    SimAssignmentService --> SimAccountRoleFragment
```

| 源码断点 | 查看数据 |
| --- | --- |
| `infrastructure/assembly/sim_module_factory.cpp` 的 `CreateCoreSimModule` | 空 `accounts`、只读目录与本次 epoch，H 持卡观察、T 和 A。 |
| `card/runtime/card_observation_runtime.cpp` 的 `ObserveVerifiedCard` 及 `card/state/session_registry.cpp` 的 `PublishVerifiedSession` | slot 1、USIM、来源代次 1，R 发布 Session 后签观察序号。可信撤销经同一短域到 T，Store I/O 在 R 短域外。 |
| `account/topology_service.cpp` 的 `DiscoverAccount`、`account/discovery/discovery_observation_ledger.cpp` 的 `BeginStore` | 原 `admission`、epoch、ICCID 和预期绑定水位，初次 live 观察没有现存 Binding。 |
| `ControlledDiscoveryStore::MatchDiscoveryAccount`、`SimAssignmentService::PrepareAccountRoleFragment`、`ControlledDiscoveryStore::WriteDiscoveredAccount` | Match 为确定没有行，A 按原 call 保留 token，I 的原计划和列证据对应同一次写。 |
| `SimAccountRegistry::PublishDiscovery`、`SimBindingIndex::PublishBinding` | T 在同一提交域做准备和发布。新订阅为 Store 返回的 41，Current/Historical 各有投影，绑定版本从 0 到 1。 |
| `SimAssignmentService::FinalizeInitialRoleReservation`、`SimModule::FindBinding`、`SimModule::ReadAccount` | A 精确核对 call、token、结果身份和当前／历史处置，T 收回确认后未决项为零。外部读口可得到账户 41 和 slot 1 的绑定。 |

Unknown 同票从 `SimModule::ReconcileDiscovery(call)` 续行。只认可实际 Store 原调用证据，按列累计，同值普通查询不会提升归因。可信换卡撤掉原关系，原票仍可凭后继证明只结历史。用 `ReadDiscoveryReceipt` 观察原阶段、列和 token。`ReadConfirmedDiscoveryRoles` 读取确认过的存储角色结果。Stop 之后这些续行保留，新的发现写入封口。未接入的真实产品 Provider 仍需证明原操作及实际列。

M2 的 `AF2Discovery.LiveBindingsFeedExistingC0AndStaleTargetCannotAdvance` 继续验证内部命令使用的真实 Binding。兼容入口由框架取得原 Binding，业务开发直接使用下一节的入口。

<a id="af2-m3-debug"></a>

## AF-2 M3 从兼容主卡入口单步

在 WSL 中选择 `AF2Primary.LiveDualSimSetPrimaryThroughLegacyEntry` 调试。该用例先发现两张实体卡，再调用 `SimModule::SetPrimarySlotId(1, caller)`。沿 `SimLegacyFacade::SetPrimarySlotId`、`SimAssignmentService::RunTrackedPrimaryParameters`、`SimAssignmentStoreAdapter::WriteTrackedParameter`、`SimLegacyCompletion::CompleteLegacyInt` 观察兼容检查、目标资格、原步、逐键写入和同步取值。查看 `ReadAssignment()` 的 Primary/Data 投影及 `StopAcceptingAndDrain()`。[M3 主卡调试对照](../../../../docs/reference_archive/test_engineering/af2/M3_Primary_Debug.md)

正式 Host 专用 B 可用 `AF2Primary.FormalDedicatedSwitchHandlesReplyBeforeSubmitReturns` 进入生产代码。选择 Target 单步构建，在 `SimAssignmentService::SubmitRadioOutsideCommit` 设置断点，跟踪平台验证的成员和路由、原发令票、同步回包和原 Store 写。异步等待、并发 Voice、未决 Store 和关闭用例共用同一模块装配。[正式 B 入口和实测](evidence/af2_m9_d01_formal_b_20261127/README.md)

正式 Host C1 的关闭恢复可运行 `AF2Primary.FormalC1StopBeforeFirstUpdatePermitRecoversTheOriginalCheck`。
先在 `SimResourceRadioRuntime::RecoverProtocolRound` 设置断点，核对首条 CHECK 的原票、协议会话和完整成员。随后在
`SimAssignmentService::ForwardRadioProtocolRoundRecovery` 查看 Owner 对原预写的核对和 Completion。要复现原 Store 回执在
结束通知中的重入，运行 `AF2Primary.FormalC1RecoveryProtectsOriginalStoreReceiptUntilCompletion`。两个用例的整轮证据
由受控 Host 适配器提供，RIL/HDI 的真实整轮证明仍通过产品门禁验证。

独立默认数据卡的单例、写权和 LLDB 断点见 [M4 开发与调试](../../../../docs/reference_archive/test_engineering/af2/M4_Default_Data_Debug.md)。

默认 Voice、SMS 和四角色组合的单例、断点及 Provider 契约见 [M5 开发与调试](../../../../docs/reference_archive/test_engineering/af2/M5_Voice_SMS_Debug.md)。

账户名称、ICCID 标签、四角色组合的单例及正式调用路径见 [M6 账户资料开发与调试](../../../../docs/reference_archive/test_engineering/af2/M6_Account_Metadata_Debug.md)。

IMS Preference 的 Provider 直读、原码透传与换卡单步用例见 [M7A 开发与调试](../../../../docs/reference_archive/test_engineering/af2/M7A_Ims_Preference_Debug.md)。

SIM 号码的异步队列、卡会话、资源租约及账户回写单步见 [M7B 号码开发与调试](../../../../docs/reference_archive/test_engineering/af2/M7B_Show_Number_Debug.md)。

账户初次恢复、Current/Historical 刷新、字段保护及 A 的整组回执见 [M8 账户加载与 Reload 调试](../../../../docs/reference_archive/test_engineering/af2/M8_Account_Reload_Debug.md)。


<a id="host-card-security-iccid-ef"></a>
<a id="调试卡安全和-iccid-ef"></a>

## 调试卡安全、ICCID 和独立 EF

从仓库根目录运行。按本页前文配置固定依赖和仓外构建输出。

```sh
TEST=telephony_core_service/services/multisim/test
python3 -B "$TEST/scripts/test.py" run --backend legacy --filter SimAdvancedTest.PIN_001 --out "$SIM_VERIFY"
python3 -B "$TEST/scripts/test.py" run --backend target --debug-build --out "$SIM_DEV" \
  --filter AF2UnlockPin.WrongThenSuccessfulUsesOriginalApiContract
python3 -B "$TEST/scripts/test.py" run --backend target --debug-build --out "$SIM_DEV" \
  --filter AF2Iccid.PreIdentityApplicationReadsRawEfAndDiscoversOneAccount
python3 -B "$TEST/scripts/test.py" run --backend target --debug-build --out "$SIM_DEV" \
  --filter AF2EfRecords.RefreshIccidLeavesSameCardGid1AndNeighbourInFlight
```

在 `SimPinUnlockRuntime::Unlock` 看原卡应用和传输票；在 `SimLegacyCompletion::CompletePin` 核对 API 返回、
业务结果及剩余次数。成功的安全请求可将原应用从 LOCKED 推进到 NOT_READY。
在 `SimEfRecordsRuntime::Submit` 观察原路由、GET RESPONSE 和 READ BINARY。在
`SimEfRecordsRuntime::AcceptRead` 核对原字段作用域及回包，在 `SimTopologyService::DiscoverAccount`
核对 ICCID 可信身份和账户发现。GID1 保留原响应的十六进制值，按自身字段独立提交。
卡安全与透明 EF 复用 `SimCardCommandTransport` 传输和租约，支持尚未建立账户的应用。

将新生产 CPP 放入本模块五个既有目录中的所属业务目录，在本模块 `BUILD.gn` 登记逻辑归属。
运行上述 Host 入口会自动刷新 Target 生产源清单并重新生成所需构建图。新测试 CPP 由同一入口发现。
未增删源码时保留 GN 清单的时间戳。七个逻辑 GN 专属单元及其当前职责见
[归档检查](../scripts/host_build_contract.py)。

受控 Host 卡端口提供路由及版本、原回包、等待结束和资源复用证据。这里的
卡安全、ICCID 和独立 EF GUI 场景仍为 `GUI_NOT_RUN`，不受已确认的 Legacy C0
单场景人工验收影响。产品原生设备供证继续独立进行。
