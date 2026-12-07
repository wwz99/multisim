# MultiSIM 双卡发现与角色配置

本例属于 **Target Host Object Graph Integration**。从空账户库启动两个 USIM 槽，通过公开的 `SimModule` 入口将原始 ICCID EF 转为 Account/Binding，完成一次 Radio 主卡切换，再分别配置 Data、Voice 和 SMS。整条链由一个 GoogleTest 驱动。

| 卡 | 槽位 | 合成 ICCID（十进制） | Subscription | 最终角色 |
| --- | ---: | --- | ---: | --- |
| ICCID-A | 0 | `8900000000000000000` | 40 | Data、SMS |
| ICCID-B | 1 | `8900000000000000001` | 41 | Primary、Voice |

Legacy 的 `MultiSimController::SetPrimarySlotIdWithoutModemReboot` 在设备执行成功后调用 `SavePrimarySlotIdInfo`，先请求主卡通知，再通过 `SetDefaultCellularDataSlotId` 将 Data 切到同槽。后续单独设置 Data 只更新 Data 参数和投影。Target 的专用无重启分支同样先发出 Primary(1)、Data(1)，再由公开 Data 入口发出 Data(0)。Voice、SMS 的公开入口各自通过当前 Binding 解析 Subscription，写入后请求通知。此例沿用该角色通知顺序。 [Legacy 控制器](../../../../../sim/src/multi_sim_controller.cpp) · [Target Assignment](../../../../role_assignment/assignment_service.cpp)

## 对象图和业务流程

```mermaid
sequenceDiagram
    participant T as GTest
    participant M as SimModule / Infrastructure
    participant C as Card
    participant A as Account
    participant R as Role Assignment
    participant D as Device
    participant H as Host Fakes
    loop 两个 USIM
        T->>M: ObserveCardApplication / LoadIccid
        M->>C: 应用 Session / 读 ICCID
        C->>H: EF GET RESPONSE
        T->>M: AcceptIccidIoEvidence（原票据 + 元数据）
        C->>H: EF READ BINARY
        T->>M: AcceptIccidIoEvidence（原票据 + ICCID 字节）
        C->>A: 发布卡身份后调用 DiscoverAccount
        A->>R: 预留发现角色
        A->>H: ICCID 匹配 / 写入账户 / 读取返回证据
        A->>A: 发布 Account / Binding
        A->>R: 确认发现角色
    end
    T->>M: worker 调用 SetPrimarySlotId(1)
    M->>A: 查询当前 Binding 与激活资格
    M->>R: 启动主卡请求
    R->>D: 提交已授权的 Radio 步骤
    D->>H: 原请求与 transport token
    M->>H: 等待原 Completion
    T->>M: AcceptRadioDeviceResult（匹配原请求）
    M->>D: 接纳设备结束与资源可用证据
    D-->>R: Owner 投递 Radio 结果
    R->>H: Primary / Data 参数与通知
    R-->>M: CompleteLegacyInt
    M-->>T: 唤醒 worker 并返回结果
    T->>M: SetDefaultCellularDataSlotId(0) / Voice(1) / SMS(0)
    M->>R: 按当前 Binding 配置角色
    R->>H: Data 参数 / Voice 与 SMS Provider / 通知
    T->>M: StopAcceptingAndDrain
```

1. **装配。** `CreateCoreSimModule` 接收空启动快照、两槽 Catalog 和本例端口。真实 `SimAssignmentStoreAdapter` 借用参数与 Provider。别名 `shared_ptr` 让两个借用对象随 Adapter 一起存活。提供 Wait 端口时，工厂选择可执行 Radio 的对象图。Host 启动证据只确认该 epoch 的共享资源可用。
2. **应用和 EF。** `ObserveCardApplication` 创建由 epoch、槽位、应用键、代次限定的 Session。两卡分别提交 `GET RESPONSE` 和 `READ BINARY`。回执携带原 Ticket，包含原 Session、Step、Fence。校验 `3F00`、EF `0x2FE2`、请求长度 15/10 及解码的 full/decimal ICCID。应用观察后、有效 ICCID 回执前 Binding 为空。
3. **账户发现。** Card Records 发布身份后，`SimTopologyService::DiscoverAccount` 查询 ICCID、向 Assignment 预留初始角色、提交 Store 写入。Store 返回生成的 40、41 和原调用的列掩码。生产代码发布 Account、提交 Binding 并确认角色。此成功路径在 EF 回执返回前完成。通过 `ReadAccount`、`FindBinding`、`ReadConfirmedDiscoveryRoles` 对照存储行及原调用，并检查发现责任清零。
4. **主卡切换。** worker 调用公开 `SetPrimarySlotId`。Wait 入口通过条件变量公布同步点。测试线程看到请求已经提交、资源为 `InFlight`、future 尚未就绪，随后使用捕获的 Step、Binding、Member、Protocol Session 和 token 返回设备证据。验证返回成功、原 waiter 唤醒一次、按原 Step 和 Domain 结束切换、重复回执被拒绝和资源恢复 `Available`。短路失败时 future 在作用域退出时汇合，Wait 看门狗限制故障等待时间。
5. **配置角色。** Data、Voice、SMS 依次走公开入口。参数写入依次为用户偏好、Primary 槽、主卡 ICCID 的 SHA-256、Data 槽 1 和 Data 槽 0。专用无重启路径无需读取参数回滚快照，因此断言没有参数读。Provider 按 Voice(41)/SMS(40) 顺序给出 `sim_id` 与 `card_type` 确认。通知记录与角色公开查询交叉核对，另检查兼容入口的权限与槽位检查。
6. **关闭。** 调用 `StopAcceptingAndDrain`，检查 `Drained`、模块帧、Card/Radio 未结请求和 Assignment 回执。确认 Radio 结果投递和 Assignment 封口各执行一个 Owner 任务，两个闭包都已返回。释放模块后检查弱引用失效。

## 外部端口

| 外部依赖 | 生产接口 | 测试替身 | 本例检查 |
| --- | --- | --- | --- |
| EF 传输 | `SimEfIoPort` | `FakeBlackBoxEfIoPort` | Card 发出四条 APDU 请求，按原票据回送两张卡的字节 |
| 账户库 | `SimAccountStore` | `FakeBlackBoxAccountStore` | 先匹配 ICCID，再保存两个外部数据行并返回应用证据 |
| 系统参数 | `SimAssignmentParameterPort` | `FakeBlackBoxParameterPort` | 真实 Adapter 的键、值和调用顺序 |
| Voice/SMS Provider | `SimAssignmentRoleProviderPort` | `FakeBlackBoxRoleProviderPort` | 真实 Adapter 的 URI、列值、角色、确认结果 |
| Radio 平台 | `SimRadioPlatformPort` | `FakeBlackBoxRadioPlatformPort` | 发送许可、物理路由、原票据回执、释放共享资源 |
| 调用者和权限 | `SimLegacyPrimaryHostPort` | `FakeBlackBoxLegacyHostPort` | 同一个调用者 token、权限和槽位检查顺序 |
| 兼容完成下游 | `SimLegacyIntCompletionPort` | `RecordingBlackBoxCompletionPort` | 模块内完成交付给原 waiter，外部 fallback 零调用 |
| 同步等待 | `SimLegacyPrimaryWaitPort` | `FakeBlackBoxWaitPort` | 先等待，再由原结果唤醒，原调用完成一次 |
| 通知输出 | `SimAssignmentOutputPort` | `RecordingBlackBoxOutputPort` | Primary、Data、Data、Voice、SMS 的载荷和顺序 |
| 调度器 | `SimRadioOwnerDispatchPort` / `SimRetrySchedulerPort` | `FakeBlackBoxScheduler` | 同步执行 Owner 投递，结束时无存留任务，无重试注册 |

## 单独运行和调试

在仓库根目录运行。首次配置 Host 依赖见[测试入口](../../../README.md)。下一次 CLI 构建会自动发现 Target 测试，并更新 `cases/sources.gni`。

```sh
TEST=telephony_core_service/services/multisim/test
CASE=MultiSimBlackBoxE2ETestFixture.TwoCardDiscoveryAndRoleAssignment
python3 -B "$TEST/scripts/test.py" --help
python3 -B "$TEST/scripts/test.py" build --backend target
python3 -B "$TEST/scripts/test.py" run --backend target --filter "$CASE"
.host-out/build/sim_test_target_host --gtest_filter="$CASE" --gtest_repeat=10
python3 -B "$TEST/scripts/test.py" debug --backend target --debug-build --filter "$CASE"
python3 -B "$TEST/scripts/check_test_naming.py"
python3 -B "$TEST/scripts/test_flow_catalog.py" --check --binary .host-out/build/sim_test_target_host
```

Debug 命令按 [Target 流程索引](../../../docs/Test_Flow_Traceability.md)加载断点，使用独立的 Developer ELF。加 `--interactive` 进入 LLDB，使用 `frame variable` 查看当时作用域内的变量，`thread backtrace` 查看调用链。

| 生产断点 | 观察内容 |
| --- | --- |
| `SimModule::ObserveCardApplication` | 同一个 epoch 中两条应用 Session |
| `SimEfRecordsRuntime::AcceptRead` | READ BINARY 的原始结果；如要观察 GET RESPONSE 触发转读，可另加 `SimEfRecordsRuntime::Submit` |
| `SimTopologyService::DiscoverAccount` | `observation` 的 ICCID 与 Session，后续 Store 列掩码 |
| `SimAssignmentService::StartPrimarySwitch` | worker 上的命令及预期 Binding |
| `SimResourceRadioRuntime::AcceptDeviceResult` | test 线程送回的 token、Step、Member 和 Protocol Session |
| `SimLegacyCompletion::CompleteLegacyInt` | 原 Completion Route 与结果 |
| `SimModule::SetDefaultCellularDataSlotId` | Data 入口指定槽 0，Primary 仍在槽 1 |
| `SimAssignmentStoreAdapter::WriteDefaultRole` | 关注带 Provider operation 的重载及 Voice/SMS 对应的 Subscription |
| `SimModule::StopAcceptingAndDrain` | 主卡调用退出后，模块封口及关闭证据 |

交互调试时优先在 `StartPrimarySwitch` 前检查请求。进入 Wait 后建议用自动继续的断点观察回执和完成路径，避免停留超过模拟等待端口的 15 秒看门狗。

## 验证边界

测试通过完整 Target Host 对象图验证生产协作和已提交到端口的效果。EF 字节、Radio 设备结束和资源可用事实来自受控的 Host 输入。真实 SIM、RIL/HDI、SA/IPC、DataShare、系统参数服务、CommonEvent 送达、真机和 OpenHarmony 产品集成需要独立验证。Legacy 源码用于核对业务契约。本例的执行证据来自 Target Host。

## 交付验证记录

| 2026-12-07 Host 验证 | 结果 |
| --- | --- |
| Target Host 普通构建与精确过滤 | 构建通过，单例 1/1 |
| 同一普通 Host ELF 重复运行 | 10/10 |
| Target Debug 构建与批处理 LLDB | 单例通过，9/9 个登记的生产断点命中 |
| 命名与流程追溯 | 命名通过，普通和 Debug ELF 均与 288 条登记匹配 |
| Target 全量回归 | 普通 ELF 288/288，Debug ELF 288/288 |
| 独立 Host sanitizer 构建 | ASan（含泄漏检测）与 TSan 各通过本单例 |
| Stop/Drain | `Drained`，无未结回执或调度任务，模块弱引用失效 |
