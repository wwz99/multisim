# SIM 重构测试工程开发指导书

> 版本：v1.0
> 适用范围：OpenHarmony `telephony_core_service` SIM 多卡重构及后续业务特性开发
> 目标读者：SIM 业务开发人员、测试开发人员、代码维护人员
> 测试工程：`telephony_core_service/services/multisim/test/`

领取任务并确认进入编写、执行或调试测试的阶段后，按本书选择测试入口和收集证据。 [开发人员指导书 · 测试阶段](SIM_Developer_Task_Onboarding_Guide.md#test-workflow)

---

# 1. 编写目的

## 1.1 为什么需要这套测试工程

SIM 多卡重构不是简单的代码搬迁，而是在保持原有业务行为的基础上，将原来集中在 `SimManager`、`MultiSimController` 等对象中的业务职责重新划分。

重构前后的代码组织、对象关系、数据结构和执行机制发生了变化。

因此，开发人员需要解决三个问题：

1. 如何验证重构前后的业务行为保持一致？
2. 如何验证重构后的业务代码和架构边界符合设计要求？
3. 如何在代码执行过程中设置断点，理解业务数据在各模块之间的流转？

传统的单元测试主要关注函数输入和输出，无法充分回答上述问题。

本测试工程通过 Legacy/Target 双后端、共同业务场景、差分比较和真实生产代码断点调试，形成一套可以持续使用的开发验证体系。

## 1.2 开发人员需要掌握什么

完成本指导书的学习后，开发人员应能够：

| 能力 | 要求 |
|---|---|
| 理解测试工程 | 知道测试代码、框架、构建和执行入口在哪里 |
| 选择测试方式 | 知道应该使用 Legacy、Target 还是 Both |
| 新增测试用例 | 能够基于现有 Fixture 和业务接口编写 TEST_F |
| 运行测试 | 能够独立构建、执行指定用例和查看结果 |
| 调试测试 | 能够通过 VS Code 和 LLDB 在真实生产代码中断点 |
| 分析重构差异 | 能够理解同一业务在重构前后的不同调用链 |
| 验证架构约束 | 能够区分业务功能测试和架构专项测试 |

**基本原则：开发人员编写业务测试时，应该关注业务准备、业务操作和业务断言，而不是测试框架内部如何模拟平台环境。**

---

# 2. 测试工程总体架构

## 2.1 测试工程在哪里

所有 SIM 重构相关测试统一放在：

`telephony_core_service/services/multisim/test/`

测试工程与生产业务代码分离。

整体目录可以理解为以下几个部分：

```text
services/multisim/
│
├── account/                 # 账户业务
├── role_assignment/         # 角色分配业务
├── card/                    # SIM 卡业务
├── device/                  # 设备资源及 Radio 执行
├── infrastructure/          # 兼容、请求、装配等基础设施
│
└── test/
    │
    ├── README.md
    │
    ├── cases/
    │   ├── primary_test.cpp
    │   ├── sim_card_test.cpp
    │   ├── query_test.cpp
    │   ├── lifecycle_test.cpp
    │   ├── response_test.cpp
    │   ├── primary_protocol_test.cpp
    │   │
    │   ├── shared/
    │   │   └── cellular_selection_scenario.h
    │   │
    │   ├── target/
    │   │   ├── account/discovery/
    │   │   ├── role_assignment/primary/
    │   │   ├── card/records/
    │   │   ├── card/runtime/
    │   │   └── infrastructure/sim_module_integration_test.cpp
    │   │
    │   ├── internal/
    │   ├── architecture/
    │   └── data/
    │
    ├── framework/
    │   ├── sim_test.h
    │   ├── sim_protocol_test.h
    │   └── internal/
    │       └── host/
    │
    ├── config/
    │   ├── test_backend.json
    │   └── backend_capabilities.json
    │
    ├── scripts/
    │   ├── test.py
    │   ├── build_replacement.py
    │   ├── run_gtest.py
    │   ├── debug.py
    │   └── compare_backends.py
    │
    └── docs/
        ├── Host_Usage.md
        ├── Backend_Architecture.md
        └── evidence/
```

不需要记住所有目录。普通业务开发人员主要关注：

- `cases/`：编写测试用例。
- `cases/shared/`：复用跨后端的共同业务场景。
- `framework/sim_test.h`：普通业务测试接口。
- `framework/sim_protocol_test.h`：需要精确控制协议过程时使用。
- `scripts/test.py`：统一测试入口。
- `config/`：后端和场景映射配置。

## 2.2 测试工程分为三个层次

| 层次 | 测试对象 | 主要目的 |
|---|---|---|
| 业务行为测试 | Legacy 和 Target 业务代码 | 验证同一业务行为是否一致 |
| Target 架构测试 | Target 正式对象及组件 | 验证 Account、Role Assignment、Device 等职责和协作关系 |
| 产品集成测试 | OpenHarmony 原生环境 | 验证 SA、IPC、Provider、RIL/HDI 和真实设备 |

这三个层次不能相互替代。

例如：

- Legacy Host 测试通过，不代表真实产品 IPC 已经通过。
- Target Host 测试通过，不代表真实 Provider 和 RIL 已经接入。
- Target 架构专项测试通过，不代表产品环境的生命周期已经验收。

<a id="test-backends"></a>

## 2.3 Legacy、Target 和 Both 的关系

测试工程保留两套独立的业务实现。

**Legacy：重构前的代码**

使用原有 `services/sim`、`services/core` 等生产代码，验证历史业务行为。

**Target：重构后的代码**

使用 `services/multisim` 中的正式生产代码，验证新架构下的业务行为。

**Both：同一业务场景的双后端差分**

使用同一个稳定 Scenario ID，分别执行 Legacy 和 Target 对应的 GTest，再通过共同 Oracle 检查业务结果。

```text
                  同一业务场景
                       |
                Scenario ID
                       |
             +---------+---------+
             |                   |
           Legacy               Target
             |                   |
       旧业务代码              新业务代码
             |                   |
       Legacy GTest          Target GTest
             |                   |
       实际业务观察           实际业务观察
             |                   |
             +---------+---------+
                       |
                  共同 Oracle
                       |
                 差分比较结果
```

两套代码独立构建、链接和运行，不允许 Target 测试通过调用 Legacy 生产实现来获得成功。

当 Target 不支持某个场景时，必须报告 BLOCKED 或 UNSUPPORTED，不能偷偷回退到 Legacy。

---

<a id="test-organization"></a>

# 3. 测试用例应该如何组织

## 3.1 普通业务测试

普通业务用例主要放在：

`cases/`

例如：

- `sim_card_test.cpp`
- `primary_test.cpp`
- `query_test.cpp`
- `lifecycle_test.cpp`

普通业务测试统一使用：

`framework/sim_test.h`

它向开发人员提供业务层接口，例如：

| 接口 | 用途 |
|---|---|
| `AddCard()` | 准备测试卡 |
| `Start()` | 启动测试环境 |
| `SelectPrimary()` | 设置主卡 |
| `ExpectPrimary()` | 检查主卡结果 |
| `ExpectPrimaryChanged()` | 检查主卡通知 |
| `ExpectPrimaryIdle()` | 检查主卡切换状态 |
| `UnlockPin()` | 执行 PIN 解锁 |
| `ExpectCardState()` | 检查卡状态 |

开发人员不需要自己创建 RIL Mock、Manager Mock、Provider Mock，也不需要了解内部 Host 运行环境。

## 3.2 共同业务场景

跨后端可以复用的业务场景放在：

`cases/shared/`

例如：

`cellular_selection_scenario.h`

该文件定义了 C0 主卡选择的共同业务流程：

```cpp
template<class Select, class CheckPrimary,
    class CheckIdle, class CheckNotification>
void ExerciseC0Selection(
    Select select,
    CheckPrimary primary,
    CheckIdle idle,
    CheckNotification notified)
{
    EXPECT_EQ(select(kRequestedCellularSlot),
        OHOS::Telephony::TELEPHONY_ERR_SUCCESS);

    idle();

    primary(kRequestedCellularSlot,
        kPrimarySlotOnePersistedIdentity);

    notified(kRequestedCellularSlot);
}
```

这里采用回调方式，是因为 Legacy 和 Target 的内部接口不同，但需要验证的业务行为相同。

共同场景负责定义：

- 执行什么操作；
- 检查什么结果；
- 检查什么业务状态；
- 检查什么通知。

不同后端分别提供实际操作和查询方法。

这样可以避免 Legacy 和 Target 各自维护一套相似但逐渐产生差异的业务测试。

## 3.3 Target 专项测试

Target 独有的测试放在：

`cases/target/`

例如：

`cases/target/infrastructure/sim_module_integration_test.cpp`

主要用于验证：

- 正式 SimModule 对象图；
- 真实 Account 和 Binding；
- Role Assignment 的业务执行；
- Store 和 Output Adapter；
- Request、Step 和完成结果；
- Stop/Drain 生命周期。

这类测试允许使用 Target 专项 Fixture，但不应将这些内部对象直接暴露给普通业务测试。

## 3.4 协议和架构专项测试

当测试需要精确控制 CHECK、UPDATE、NOTIFY、COMPLETE、超时、迟到回包等过程时，使用：

`framework/sim_protocol_test.h`

例如：

- `primary_protocol_test.cpp`
- `lifecycle_test.cpp`
- `response_test.cpp`

协议测试可以使用 `PrimaryProtocol`、`StateProtocol` 等明确的协议控制接口。

`internal/` 和 `architecture/` 主要用于：

- 平台及 ABI 边界；
- 对象图装配；
- 内部接口契约；
- 架构依赖和构建约束；
- 并发、生命周期等专项验证。

普通业务测试不应该依赖这些目录中的内部头文件。

---

# 4. 贯穿示例：SetPrimarySlotId 重构前后测试

下面使用同一个业务功能说明测试工程如何使用。

## 4.1 业务场景

选择一张 SIM 卡作为主卡：

```text
当前状态：

Slot 0：当前主卡
Slot 1：目标卡

设备映射：

目标 Slot 1 已经位于 Primary Modem 0

操作：

SetPrimarySlotId(1)
```

由于目标卡已经处于主 Modem 0，因此属于 C0 路径。

本场景主要验证：

1. 设置用户主卡偏好；
2. 更新主卡槽参数；
3. 更新主卡 ICCID 摘要；
4. 更新默认 Data 槽；
5. 发布主卡变化通知；
6. 发布默认 Data 变化通知；
7. 返回原同步调用结果；
8. 不发起 Radio 切换命令。

这里的重点是：虽然 Legacy 和 Target 的代码组织不同，但对外业务行为必须符合相同的契约。

## 4.2 重构前：Legacy 测试

测试文件：

`cases/primary_test.cpp`

测试用例：

`RealSimPrimary.C0CoreToRealManagerAndController`

实际代码：

```cpp
#include "sim_test.h"
#include "shared/cellular_selection_scenario.h"

using namespace SimGuard;

using RealSimPrimary = SimTest;

TEST_F(RealSimPrimary, C0CoreToRealManagerAndController)
{
    auto target = AddCard(
        "B",
        CardKind::Usim,
        State::Locked,
        Lock::Pin);

    Start();

    ExerciseC0Selection(
        [&](int) {
            return SelectPrimary(target);
        },
        [&](int, const char *identity) {
            ExpectPrimary(target, identity);
        },
        [&] {
            ExpectPrimaryIdle();
            ExpectCardState(target, State::Locked);
        },
        [&](int) {
            ExpectPrimaryChanged(target);
        });
}
```

注意：`RealSimPrimary` 是历史测试套件名称别名，实际 Fixture 仍然是 `SimTest`。

### Legacy 调用链

```text
RealSimPrimary.C0CoreToRealManagerAndController
                  |
             SelectPrimary
                  |
       PrimaryEnvironment
                  |
     CoreServiceSim::SetPrimarySlotId
                  |
       SimManager::SetPrimarySlotId
                  |
    MultiSimController::SetPrimarySlotId
                  |
          C0 业务分支
                  |
       SavePrimarySlotIdInfo
                  |
       SaveDefaultCellularData
                  |
       广播及结果返回
```

Legacy 重点关注：

| 对象 | 观察内容 |
|---|---|
| CoreServiceSim | 入口校验、目标 slot |
| SimManager | 原调用及结果交付 |
| MultiSimController | 主卡选择业务逻辑 |
| RadioProtocolController | 当前 Modem 映射 |
| 系统参数接口 | 主卡及 Data 参数 |
| 通知接口 | 主卡、Data 变化通知 |

### Legacy 断点

主要断点：

```text
services/core/src/core_service_sim.cpp
    CoreServiceSim::SetPrimarySlotId

services/sim/src/sim_manager.cpp
    SimManager::SetPrimarySlotId

services/sim/src/multi_sim_controller.cpp
    MultiSimController::SetPrimarySlotId
```

继续深入可以观察：

```text
GetRadioProtocolModemId
SavePrimarySlotIdInfo
SendMainCardBroadCast
SendDefaultCellularDataBroadCast
```

重点观察 `slotId=1`、`isUserSet=true` 以及主卡和默认 Data 的实际更新顺序。

## 4.3 重构后：Target 组件差分测试

测试文件：

`cases/target/role_assignment/primary/c0_assignment_service_test.cpp`

测试用例：

`TargetPrimary.C0AssignmentServiceAlreadyPrimary`

该用例复用 Legacy 使用的共同业务场景：

```cpp
TEST(TargetPrimary, C0AssignmentServiceAlreadyPrimary)
{
    PrimaryAssignmentTestFixture f;

    SimGuard::ExerciseC0Selection(
        [&](int target) {
            auto command = C0Command();
            command.target.slot = SimSlotId {target};

            const auto request =
                f.service.StartPrimarySwitch(command);

            EXPECT_EQ(request.epoch, SimRuntimeEpoch({8, 3}));
            EXPECT_EQ(request.owner, SimRequestOwner::Assignment);
            EXPECT_EQ(f.completion.results.size(), 1u);

            return f.completion.results.empty()
                ? -1
                : f.completion.results.front();
        },
        [&](int target, const char *identity) {
            const auto view =
                f.service.ReadLegacyAssignment();

            ASSERT_TRUE(view.lastPrimary.has_value());
            ASSERT_TRUE(view.lastData.has_value());

            EXPECT_EQ(view.lastPrimary->legacySlotId, target);
            EXPECT_EQ(view.lastData->legacySlotId, target);

            EXPECT_EQ(f.store.primaryIccid, identity);
        },
        [&] {
            EXPECT_FALSE(
                f.service.ReadLegacyAssignment()
                    .primarySwitchInProgress);
        },
        [&](int target) {
            EXPECT_EQ(f.output.notifications,
                (std::vector<std::string> {
                    "primary:" + std::to_string(target),
                    "data:" + std::to_string(target) + ":1"
                }));
        });

    EXPECT_EQ(f.radio.switches, 0u);

    RecordProperty(
        "scenario_id",
        "SIM028-LEGACY-C0-DUAL-PRIMARY0");
}
```

这里需要理解：

- `PrimaryAssignmentTestFixture` 提供受控的外部事实和效果记录。
- `SimAssignmentService` 执行真实 Target 业务逻辑。
- `SimAssignmentAggregate` 管理角色状态。
- `PlanPrimarySwitch` 负责 C0 路径决策。
- Recording Store、Output、Radio 等不负责业务决策，只记录实际调用及效果。

该用例是 Legacy/Target 共同 Scenario 的 Target 组件测试入口。

## 4.4 重构后：Target 正式模块入口测试

这是开发人员进行断点调试时更推荐使用的用例。

测试文件：

`cases/target/infrastructure/sim_module_integration_test.cpp`

测试用例：

`AF2Primary.LiveDualSimSetPrimaryThroughLegacyEntry`

关键代码：

```cpp
TEST(AF2Primary, LiveDualSimSetPrimaryThroughLegacyEntry)
{
    LivePrimaryTestFixture f;

    ASSERT_NO_FATAL_FAILURE(f.DiscoverBoth());

    ASSERT_TRUE(f.live.module->ReadAccount({40}));
    ASSERT_TRUE(f.live.module->ReadAccount({41}));

    const auto binding =
        f.live.module->FindBinding({1});

    ASSERT_TRUE(binding);
    EXPECT_EQ(binding->subscription.legacySimId, 41);

    EXPECT_EQ(
        f.live.module->SetPrimarySlotId(1, {7}),
        OHOS::Telephony::TELEPHONY_ERR_SUCCESS);

    EXPECT_EQ(
        f.live.module->ReadAssignment().lastPrimary,
        SimSlotId {1});

    EXPECT_EQ(
        f.live.module->ReadAssignment().lastData,
        SimSlotId {1});

    EXPECT_EQ(f.live.input.radio->commands, 0u);

    EXPECT_EQ(
        f.live.module->StopAcceptingAndDrain(),
        SimModule::DrainResult::Drained);
}
```

实际测试还会检查参数写入顺序、通知内容、账户变化通知以及对象销毁。

### Target 正式入口调用链

```text
AF2Primary.LiveDualSimSetPrimaryThroughLegacyEntry
                       |
                 DiscoverBoth
                       |
             SimModule::SetPrimarySlotId
                       |
             SimLegacyFacade
                       |
       SimAssignmentService::StartPrimarySwitch
                       |
             Account / Binding
                       |
            PlanPrimarySwitch
                       |
              C0 / AlreadyPrimary
                       |
       RunTrackedPrimaryParameters
                       |
        SimAssignmentStoreAdapter
                       |
          SimAssignmentAggregate
                       |
           SimAssignmentOutputPort
                       |
          SimLegacyCompletion
                       |
               返回结果
```

主要职责：

| 模块 | 职责 |
|---|---|
| infrastructure/assembly | 正式 SimModule 对象装配及入口接纳 |
| infrastructure/compatibility | 兼容原有 SetPrimarySlotId 调用契约 |
| account | 提供账户、Binding、激活状态和 ICCID |
| role_assignment | 进行主卡策略决策、角色准入及提交 |
| device | 提供 Radio 观察和设备执行能力 |
| infrastructure/request | 管理请求身份、执行步骤及完成责任 |

C0 不需要发起 Radio 切换，但仍需要读取可信的 Radio 观察事实。

### Target 断点

建议依次设置：

| 顺序 | 断点 |
|---|---|
| 1 | `SimModule::SetPrimarySlotId` |
| 2 | `SimLegacyFacade::SetPrimarySlotId` |
| 3 | `SimAssignmentService::StartPrimarySwitch` |
| 4 | `SimAssignmentService::RunTrackedPrimaryParameters` |
| 5 | `SimAssignmentStoreAdapter::WriteTrackedParameter` |
| 6 | `SimLegacyCompletion::CompleteLegacyInt` |

重点观察：

- `SimBindingRef`：目标卡与账户之间的当前绑定。
- `SimSubscriptionId`：目标账户身份。
- `SimPrimaryTargetFacts`：主卡操作所需要的账户事实。
- `SimRequestId`：当前业务请求身份。
- `SimStepRef`：当前请求执行步骤。
- `SimAssignmentView`：Primary/Data 最终角色投影。
- `SimPrimaryProjectionReceipt`：参数写入的原始操作及效果证据。

这些对象不是要求 Legacy 也拥有相同的数据结构，而是帮助开发人员理解新架构如何管理原来由 Controller 集中处理的业务事实。

## 4.5 三个测试的关系

这一点非常重要。

| 测试 | 用途 | 是否进入正式 Target SimModule |
|---|---|---|
| `RealSimPrimary.C0CoreToRealManagerAndController` | Legacy 真实业务路径 | 否 |
| `TargetPrimary.C0AssignmentServiceAlreadyPrimary` | Target 组件业务路径，参与 Both 差分 | 否 |
| `AF2Primary.LiveDualSimSetPrimaryThroughLegacyEntry` | Target 正式模块对象图和兼容入口 | 是 |

当前共同 Scenario：

`SIM028-LEGACY-C0-DUAL-PRIMARY0`

在 `config/backend_capabilities.json` 中映射为：

```text
Legacy:
RealSimPrimary.C0CoreToRealManagerAndController

Target:
TargetPrimary.C0AssignmentServiceAlreadyPrimary
```

因此：

**Both 执行的是共同业务契约的差分，而不是直接执行上述 Target 正式模块入口测试。**

正式模块入口测试需要另外运行，用于验证真实 Target 对象图和完整入口调用链。

这是测试工程有意区分的两个测试层次，不应该为了让 Both 运行而将两个 Target 用例重复建设成两套 Scenario。

---

<a id="test-authoring"></a>

# 5. 如何新增测试用例

## 5.1 新增用例之前先做什么

不要直接新建测试文件。

首先检查现有工程中是否已经存在：

1. 相同业务功能的 Legacy 测试；
2. 对应的 Target 测试；
3. 可复用的 shared Scenario；
4. 对应的稳定 Scenario ID；
5. 是否已经存在正式入口或架构专项测试。

重点查看：

```text
cases/
cases/shared/
cases/target/
config/backend_capabilities.json
```

如果现有测试已经覆盖目标行为，应优先补充原测试，而不是新建一套相同的 Fixture 和执行框架。

## 5.2 普通业务测试新增方法

例如新增一个普通 SIM 业务测试。

在已有业务测试文件中增加：

```cpp
#include "sim_test.h"

using namespace SimGuard;

TEST_F(SimTest, MyNewBusinessCase)
{
    auto card = AddCard(
        "A",
        CardKind::Usim,
        State::Ready);

    Start();

    EXPECT_EQ(ReadCardState(card), State::Ready);
}
```

开发人员主要完成三个步骤：

**第一步：准备测试环境**

使用 `AddCard()` 等接口准备需要的卡和业务状态。

**第二步：执行业务操作**

调用 `SelectPrimary()`、`UnlockPin()` 等公开测试接口。

**第三步：检查结果**

使用 `EXPECT_EQ()`、`EXPECT_TRUE()` 等 GTest 断言检查业务行为。

不要在普通业务用例中直接操作 Host 线程、内部队列、RIL Mock 或生产对象的私有成员。

## 5.3 新增跨后端业务用例

如果一个业务功能需要在 Legacy 和 Target 上验证，推荐按以下方式组织：

```text
cases/
    shared/
        my_business_scenario.h

    my_business_test.cpp

    target/
        my_business/
            my_business_integration_test.cpp
```

其中：

- shared：定义共同业务场景。
- Legacy 测试：调用原有生产实现。
- Target 测试：调用重构后的业务实现。
- Target Integration：验证正式模块入口和对象图。

共同场景应该使用通用参数和回调，不应该依赖 Legacy 或 Target 的内部类。

例如：

```cpp
template<class Execute, class Verify>
void ExerciseMyBusiness(
    Execute execute,
    Verify verify)
{
    EXPECT_EQ(execute(), ExpectedResult);
    verify();
}
```

Legacy 和 Target 分别传入自己的执行接口和检查接口。

## 5.4 新增 Target 专项用例

如果测试目标是验证正式 Target 模块，应放在：

`cases/target/`

例如：

- 正式 SimModule 入口；
- Account 和 Binding 的组合；
- Role Assignment 和 Data 写权冲突；
- Radio 异步回包；
- Stop/Drain；
- 请求晚到结果处理。

这类测试允许使用相应的 Target 专项 Fixture。

但要注意：Target 专项测试不能直接替代普通业务用例，也不能为了测试方便而改变生产对象的职责边界。

### 测试命名、入口和流程登记

按[命名规范](../services/multisim/test/docs/Test_Naming_Convention.md)编写新 Target
代码。比如 `TopologyDiscoveryTestFixture` 负责装配，`FakeDiscoveryAccountStore` 用
内存行和可控回执实现 `SimAccountStore`，`RecordingAssignmentOutputPort` 记录发布请求。
同一个测试里，`SimTopologyService`、`SimBindingIndex` 和 `SimAssignmentService` 都是生产类型。
保留现有 GoogleTest ID，因为脚本、Oracle 和历史证据以这些 ID 选择用例。

依据要检查的效果选择入口。对于回执处置，直接执行
`SimTopologyService::DiscoverAccount` 并检查写次数、接纳状态及 Binding。
需要检查卡会话如何触发账户发现时，使用 `CreateCoreSimModule` 装配后调用
`SimModule::ObserveVerifiedCard`，验证两种 Account 视图、Binding 和角色回执。
从[同一追溯索引](../services/multisim/test/docs/Test_Flow_Traceability.md)
查找 `TargetTopologyIntegration.T1ConfirmedNotAppliedDoesNotCreateBinding` 与
`AF2Discovery.LiveCardDiscoveryCreatesAccountAndBinding` 对照两例。

在每个新增 Target 用例的 `TEST`、`TEST_F` 或 `TEST_P` 前复制一段
`SIM_TEST_FLOW_BEGIN` 至 `SIM_TEST_FLOW_END`。填入真实前置条件、完整用例 ID、
入口类别、定义路径、实际生产调用、替身及端口、业务断言和覆盖边界。首个
`breakpoints` 项使用 `生产文件#类型::方法` 对应入口，其他确定会进入的生产函数按
执行顺序追加。参数化用例按声明登记，ELF 校验会匹配所有实例。测试基础设施
将入口、路径、调用链、断点填为 `N/A`。

```sh
TEST=telephony_core_service/services/multisim/test
python3 -B "$TEST/scripts/check_test_naming.py"
python3 -B "$TEST/scripts/test_flow_catalog.py"
python3 -B "$TEST/scripts/test_flow_catalog.py" --check --binary .host-out/build/sim_test_target_host
```

评审时先对照需求与输入，再沿首个断点检查真实入口和分支。把测试替身提供的
状态与生产最终状态分别核对。正常返回值应与业务状态、通知和副作用一起检查。
失败路径应检查拒绝发生的位置以及目标和邻槽的最终状态。若用例直接调用 Service，
再问需求是否涉及装配、跨模块调用或产品入口。这些边界各需对应的运行证据。

<a id="multi-card-tests"></a>

### 多卡参数化测试与计数/槽号门禁

修改卡数量、拓扑、业务身份、激活容量、角色候选或设备资源时，先运行并按需扩展以下正式用例，它们都在默认 Target 回归中：

| 关注点 | 用例 | 入口 |
| --- | --- | --- |
| 激活容量与合法组合 | `ActivationCapacity/ActivationCapacityTableTestFixture.CapabilityDecidesEveryAdmission/*`（表驱动：2p+2e 上限 3/4，2p+3e 上限 3/4/5，Profile 多于 Port，同容量不同组合，互斥接口，配置数非上限，未知能力，Port 路由） | `SimActivationCapacityAdmission::Admit` |
| 最后一个单位的并发争抢 | `ActivationCapacity.ConcurrentRequestsForTheLastUnitAdmitExactlyOne` | 同上；适用 TSan |
| 失败、未知、恢复、去激活、Stop/Drain | `ActivationCapacity.SettlementKeepsOrReturnsUnitsOnlyByEvidence`、`ActivationCapacity.StartupOccupancyAndInvalidCapabilityFailClosed` | `SimResourceBarrier::SettleCapacity` 等 |
| 四卡账户与角色、换卡与旧会话 | `MultiCardEvolution.FourEndpointsCarryFourConcurrentActiveAccountsAndRoles`、`...ReplacingOneOfFourCardsKeepsOthersAndRejectsStaleSession`、`...CatalogPermutationAndUnrelatedCardKeepAccountsAndRoles` | `CreateCoreSimModule` |
| 稀疏槽与配置数无关的槽合法性 | `MultiCardEvolution.SparseSlotsAreLegalByCatalogMembershipNotConfiguredCount` | 同上 |
| 超过两个 eUICC 端点 | `MultiCardEvolution.EuiccCapableEndpointsBeyondTwoAreRetainedAndPlaceable` | 同上 |
| 配置与激活分离 | `MultiCardEvolution.ConfiguredInactiveAccountsStayQueryableButTakeNoRoles` | 同上 |
| 主机能力装配 fail-closed | `MultiCardEvolution.HostActivationCapabilityIsAssembledFailClosed` | 同上 |
| Radio 成员与卡数量解耦 | `MultiCardEvolution.ThreePhaseRoundSizeFollowsModemMembersNotCards` | 同上 |
| 共享库四卡路径 | `FourEndpointServiceTestFixture.FourCardsDiscoverAndTakeRolesThroughSharedLibrary` | `CreateSimServiceModule` |

容量判断必须由生产准入作出：测试只用 `ActivationCapabilityTestDataBuilder` 声明主机能力，不用替身决定准入，也不直接写入 active 状态来代替激活流程。eUICC 端点的会话发布属于 P5.x，不写成“eSIM 端点被拒绝”的永久断言。

`test.py architecture` 的结构检查包含多卡计数/槽号门禁（`check_structure.py` 的 `MULTI_CARD_RULES`），扫描 Target 生产源码中的 Legacy 槽/卡数宏、以卡数命名的常量、以字面量写出的槽值、稠密身份运算、目录外读取 Legacy 容量度量，以及卡数与字面量的比较。规则只匹配名称明确表示卡、槽或激活数量的写法，其他长度、重试次数、Port 序号和按槽键的 map 访问不受影响。例外表 `MULTI_CARD_APPROVED` 只绑定单个文件与标识，由架构维护，日常开发不需要维护白名单。门禁是文本扫描，不能证明计算出来的值不是隐藏的固定数量，行为仍以上述参数化用例为准；门禁自身的负控在 `test_structure.py`。

## 5.5 需要精确控制协议过程时

例如 Primary B/C1 测试需要验证：

- 请求是否发出；
- 是否收到正确的响应；
- 旧 Session 是否被拒绝；
- 超时后迟到响应是否被拒绝；
- 重试次数是否正确。

此时使用：

`sim_protocol_test.h`

而不是在普通业务测试中自行编写线程、Future、Sleep 和 Mock RIL。

测试应该使用确定性的协议控制，避免依赖不稳定的时间等待。

## 5.6 新增测试文件是否需要修改 GN

普通业务测试源文件：

- 放入现有测试目录；
- 使用已有测试接口；
- 运行统一 Host 构建入口；
- 构建工具自动发现新增测试源文件并更新 Host 源清单。

通常不需要手动修改测试注册表或新增一套 GN 测试目标。

但是要区分两种情况：

| 修改内容 | 处理方式 |
|---|---|
| 新增测试 CPP | 使用现有统一构建入口自动发现 |
| 新增 Target 生产 CPP | 必须登记所属逻辑 GN Owner，并按生产 Host 接入要求维护 Target 生产源清单 |

不要把测试源自动发现机制理解为生产源码也不需要登记架构归属。

## 5.7 新增 Both 差分场景

当 Legacy 和 Target 两边都具有对应的真实测试，并且共同业务契约已经明确时，才考虑新增 Scenario ID。

需要维护：

| 文件 | 职责 |
|---|---|
| `config/backend_capabilities.json` | Scenario ID 与两个后端 GTest 的映射 |
| `cases/data/primary_inputs.json` | 冻结输入及前置条件 |
| `cases/data/primary_golden.json` | Legacy 历史行为 Golden |
| `cases/internal/primary_expectations.py` | Oracle 及业务结果归一化 |
| `scripts/compare_backends.py` | 实际结果差分 |

比较 Legacy 旧行为的新场景不再扩充上面的 Golden，改用逐行记录的共享场景，见 [5.8](#behavior-guardrail)。

不要为了让测试通过而直接修改 Golden。

如果 Target 的新行为与 Legacy 不同，首先判断是：

- Target 实现缺陷；
- Legacy 历史行为；
- 已批准的兼容行为差异；
- 尚未确认的业务决策。

已经批准的 CD-01/CD-02/CD-03 等兼容决策必须独立遵循，不允许通过修改共同 Oracle 隐藏差异。

---

<a id="behavior-guardrail"></a>

## 5.8 兼容测试：先固定 Legacy，再写 Target

只要任务要声明“与 Legacy 一致”，就按本节做。顺序是固定的：先让 Legacy 用例记录旧行为，再写 Target 用例，双端比较通过后登记证据。没有 Legacy 执行结果的声明会被检查器拒绝。

<a id="batch-01"></a>

### 第一批裁决涉及的测试边界

先查[七项依据与场景](SIM_Architecture_Decision_Record_Batch_01.md#index)及各项可信状态。T2 领取记录应能核对本人、业务任务、阶段、来源、拟改文件及用例名。LD-28 可信生效且[共享登记](SIM_Claimable_Tasks.md#shared-files)启用例外后，合法领取者才可免逐次事前许可，在登记的四个文件中仅追加独立 TEST 或 TEST_F。启用前先取得维护角色同意。保留旧内容和夹具，只在新增用例内使用局部数据与辅助逻辑。登记生产入口、目的、调用链及断言，变基后复核完整差异，重跑 Legacy、integrity 和适用双端场景。维护人和业务 Owner 复核身份、隔离、发现结果与断言有效性。

- 账户发现同时观测原票、预留、写次数、列位与通知。旧值回写和不写列各设负控，单独验证明确无效标签。注入缺证、矛盾和已确认部分效果，验证调查后的终态与 Drain。
- 文件查询按应用和代次换卡。动态库用可控任务与时钟交错双槽接纳、超时、失败、停止及释放。卡态组件样板只复用已审范围，保留同 raw 公开查询、真实通知及 LD-03。
- LD-34 四类危险输入只在 Target 做安全测试，保留合法代理对、其他字段和旧有效数据。双端继续覆盖 FF 有效前缀、U+0000 截断、GSM7、CPHS、PLMN 和合法 TLV。P2.4-T01 仍须补 NumberConvertToBCD 刻画。

### 5.8.1 最短路径

下面的命令从仓库根执行，`$TEST`、`$SIM_BUILD` 和三个依赖变量按 [6.1](#test-running) 准备。

| 要回答的问题 | 怎么做 |
|---|---|
| 1. 我的任务属于哪种测试 | 输入相同、输出就相同的解码或换算，用样例 A。结果取决于前面的操作，用样例 B。要控制线程、回调或 Stop 的先后，先看 [5.5](#test-authoring) 的受控协议，再按样例 B 记录可见结果 |
| 2. Legacy 入口在哪里 | 在 `telephony_core_service/` 下运行 `python3 -B services/multisim/test/scripts/task_board.py --task P2.4-T01`，看“兼容测试”和“Legacy 源码”两段 |
| 3. Target 入口在哪里 | 同一命令的“兼容测试”段。显示“Target 未实现”时，目标目录见任务 JSON 的 `target_directory` |
| 4. 怎样保证两端输入相同 | 输入、步骤和期望值只写一份，放在 `cases/shared/*_compatibility_scenario.h`。两端的测试文件只接各自的真实入口 |
| 5. 怎样新增用例 | 在共享场景的表里加一行，写清输入和 Legacy 实测输出。Legacy 测试放 `cases/internal/`，Target 测试放 `cases/target/` |
| 6. 怎样构建和运行 | 见 5.8.2 和 5.8.3 的命令。双端一起跑用 `run --backend both --filter <场景编号>` |
| 7. 怎样设断点 | `test.py debug`，见 [7.6](#test-debugging)。断点设在第 2、3 问查到的入口 |
| 8. 怎样看差异 | 打开本次输出目录的 `diagnosis.json`，字段见 5.8.5 |
| 9. 怎样修失败 | 按 `diagnosis.json` 的 `next_step` 改 Target。不改 Legacy、期望值和比较规则。把失败的输入加成共享场景的固定行 |
| 10. 怎样登记证据 | 见 5.8.6 |
| 11. 怎样算完成 | `behavior_evidence.py admit --task <任务编号>` 返回 0，再交独立审查 |

### 5.8.2 样例 A：号码解码（P2.4-T01）

卡里的号码字段经常用 FF 填满。输入 `81 80 61 08 82 85 53 93 01 FF` 时，Legacy 读到 FF 就停下，返回已经解出的 `0816802858353910`。`SimNumberDecode::BCDConvertToString` 这时的返回值是失败，但调用方仍使用已写入的文本。只看返回值，很容易写出“失败就返回空”的错误实现。

1. **看 Legacy。** 入口是 `services/sim/src/sim_number_decode.cpp` 的 `SimNumberDecode::BCDConvertToString`，调用方是 `SIMUtils` 和 `SimFile` 一类的读卡代码。把调用方怎样使用返回值一起看完。
2. **看输入表。** `cases/shared/codec_compatibility_scenario.h` 有正常、边界、截断、非法输入，另有固定种子生成的输入。`cases/internal/codec_compatibility_test.cpp` 把它们送进真实 Legacy 函数。
3. **运行 Legacy 基线。**

   ```bash
   python3 -B "$TEST/scripts/test.py" run --backend legacy \
       --target sim_primary_slot_real_test \
       --filter LegacyCodecCompatibility.NumberDecode --out "$SIM_BUILD"
   ```

4. **看错误实现怎样被发现。** 历史分支上有一份会返回空号码的 Target。下面的命令在隔离目录检出那份代码，用真实的两端比较，不改当前工作区。

   ```bash
   python3 -B "$TEST/scripts/test.py" replay --filter HD-NUMBER-FF-PADDING --out "$SIM_BUILD"
   ```

   终端显示 `behavior-replay: PASS` 表示差异被抓到，并给出报告目录。其中 `behavior-replay.log` 逐项写 `DETECTED`，`behavior-replay/result.json` 有完整差异。第一处是 `ff-padded-record`，Legacy 为 `0816802858353910`，Target 为空。
5. **接入 Target。** 先用 `task_board.py --task P2.4-T01` 确认号码解码的 T3 已开放。目前只开放了 CPHS 七位解码，它有单独的场景 `SIM-CODEC-CPHS-NAME-DECODE`，做法与本例相同，源文件名要含 `cphs`，否则会触发该目录下的全部行。当前 main 没有号码解码的 Target 实现，所以双端运行返回 `BLOCKED`，类型是 `TARGET_NOT_IMPLEMENTED`。实现放在 `card/records/codec/`，再新增 `cases/target/` 下的测试。它调用同一个共享场景，只把真实 Target 函数作为参数传入，写法参照 `cases/historical/codec_compatibility_binding_test.cpp`。
6. **打开双端比较。** 把能力表中 `SIM-CODEC-NUMBER-BCD-DECODE` 的 Target 用例填上，`host` 和 `differential` 改为 `SUPPORTED`，删除 `implementation`。新增源码后，即使忘了这一步，检查器也会报错。
7. **找到新差异时。** 把输入加进共享场景的固定表，期望值取 Legacy 的实际输出。

### 5.8.3 样例 B：拔卡和换卡后的账户查询（P1.1-T01）

拔卡后只检查 Binding 已清空是不够的。历史上的一份实现清掉了 Binding，但按账户、按槽位和激活列表仍能查到旧卡。

1. **固定步骤。** `cases/shared/account_compatibility_scenario.h` 的 `g_simAccountLifecycle` 依次插入两张卡、重载、拔卡、再重载、同槽换另一张卡、换回第一张卡。每一步都记录按账户查槽位、按槽位查账户、查询结果、激活列表、邻槽和数据库行。
2. **走真实入口。** `cases/internal/account_compatibility_test.cpp` 用 RIL 事件驱动真实的 `MultiSimMonitor` 和 `MultiSimController`。只有数据库是内存表，读写都落在同一份行上，所以“库已更新、缓存没更新”看得出来。
3. **运行 Legacy 基线。**

   ```bash
   python3 -B "$TEST/scripts/test.py" run --backend legacy \
       --target sim_primary_slot_real_test \
       --filter LegacyAccountCompatibility.RemovalReplacementAndReload --out "$SIM_BUILD"
   ```

4. **看错误实现怎样被发现。**

   ```bash
   python3 -B "$TEST/scripts/test.py" replay \
       --filter HD-ACCOUNT-REMOVAL:HD-ACCOUNT-REPLACEMENT --out "$SIM_BUILD"
   ```

   报告的 `first_difference` 出现在拔卡之后，Legacy 查不到第一张卡，Target 仍返回槽位 1。换卡后激活列表同时有两张卡。
5. **接入 Target。** 当前 main 没有解绑写库和公开账户查询的 Target 入口，这一步待 P1.1-T01 实现。可以直接复用 `cases/target/account/compatibility/account_test_driver.h` 装配真实账户服务，解绑和查询的接法参照 `cases/historical/account_compatibility_binding_test.cpp`。
6. **已有双端结果的同类场景。** 名称写入在 main 两端都有实现，可以完整跑一遍：

   ```bash
   python3 -B "$TEST/scripts/test.py" run --backend both \
       --filter SIM-ACCOUNT-METADATA-EFFECTS --out "$SIM_BUILD"
   ```

### 5.8.4 证明测试真的能抓住错误

测试通过只说明当前代码没问题，不说明测试有用。`config/behavior_mutations.json` 登记了小段错误改法，例如“拔卡后不刷新缓存”。下面的命令在隔离副本中逐个套用，要求指定用例在指定断言失败，恢复后再次通过：

```bash
python3 -B "$TEST/scripts/test.py" mutation --filter BV-NAME-STORED-ONLY --out "$SIM_BUILD"
```

不带 `--filter` 会跑完全部变体和原有的状态变异，原有变异需要 `$SIM_BUILD` 已构建过 Legacy。编译失败、崩溃或用例没有执行都不算抓住错误。为新行为写测试时，至少登记一个对应的错误改法。登记项要写明文件、原代码、错误代码、用例和预期失败的行，用例必须属于证据行的场景。

每个变体都要重新链接测试程序，Legacy 侧约 4 分钟一个。开发时只跑相关变体，提交证据前再跑本任务的全部变体。`replay` 和 `mutation` 沿用 `$SIM_BUILD` 上次构建时的依赖路径，所以先执行 [6.2](#test-running) 的构建。

编解码场景还会用固定种子生成 600 组输入，两次运行的输入和结果完全相同。想扩大范围时换种子和数量，报告里的行号和种子能重现同一组输入。这类报告只用来找问题，不能登记为证据：

```bash
SIM_BEHAVIOR_SEED=12345 SIM_BEHAVIOR_SAMPLES=2000 python3 -B "$TEST/scripts/test.py" run \
    --backend legacy --target sim_primary_slot_real_test \
    --filter 'LegacyCodecCompatibility.*' --out "$SIM_BUILD"
```

### 5.8.5 读懂失败结果

双端运行会在输出目录写 `diagnosis.json`，可以直接交给 AI。每条包含任务、行为、场景、代码 SHA、首个差异的输入和两端结果、两端入口、复现命令和下一步。

| `type` | 含义 | 该做什么 |
|---|---|---|
| `BEHAVIOR_MISMATCH` | 同一输入，两端结果不同 | 改 Target |
| `LEGACY_BASELINE_CHANGED` | Legacy 结果偏离已记录的值 | 先查 Legacy 或输入的改动 |
| `EVIDENCE_MISSING` | 某一端没有执行结果 | 补跑双端 |
| `ENTRY_INVALID` | 登记的入口或用例在源码中不存在 | 改登记 |
| `ENVIRONMENT_MISSING` | 缺依赖或工具 | 按 `reason` 准备环境 |
| `TARGET_NOT_IMPLEMENTED` | Target 还没实现 | 实现后接入同一场景 |
| `DECISION_OPEN` | 没有契约说明哪端正确 | 找裁决人，不声明兼容 |
| `TEST_ENGINEERING_ERROR` | 构建失败、崩溃或两端输入不同 | 先修测试工程 |

退出码统一为：0 通过，1 行为不一致或检查失败，2 缺实现、缺证据、缺环境或待裁决。

### 5.8.6 登记证据和任务准入

每个行为在任务 JSON 的 `behavior_facts[<SIM 编号>].compatibility_evidence` 占一行，写明任务、场景、两端入口、观测内容、证据 SHA 和没有覆盖的范围。任务卡的 `compatibility_testing` 列出必需行为、已知反例和待补证据。步骤如下：

1. 提交代码和测试，保证工作区干净。
2. 在该提交上运行双端场景，再运行本任务登记的变体和历史缺陷。双端报告是输出目录的 `result.json`，变体和缺陷的报告分别在 `behavior-mutate/` 和 `behavior-replay/` 下。
3. 记录结果。`record` 只接受当前历史中、工作区干净、使用默认输入集合的报告。台账仍在引用的旧记录会保留。

   ```bash
   python3 -B "$TEST/scripts/behavior_evidence.py" record --report <双端 result.json> --report <变体 result.json>
   ```

4. 更新 `evidence_commit` 和 `evidence_status`，运行 `behavior_evidence.py check`。
5. 提交台账和记录，再检查准入。报告之后只允许改文档和记录，源码或测试有改动就要重跑。

   ```bash
   python3 -B "$TEST/scripts/behavior_evidence.py" admit --task P1.1-T02 \
       --report <双端 result.json> --report <变体 result.json>
   ```

   返回 0 要求每个行为双端通过、变体被抓到、台账已登记，并且 `missing_evidence` 和挡住 T3 的 `open_items` 都已清空。本任务还有未裁决且阻塞 T3、T4 的事项时返回 2，本次改动新写入、尚未进入可信基线的批准也不生效。输出的 `waiting_for` 写明每一项由谁处理：`EVIDENCE_NEEDED` 由开发人员补证据，`CLEAN_CHECKOUT` 先提交或撤销工作区改动，`HUMAN_DECISION` 交所列角色，`MAINTAINER_REVIEW` 交测试工程维护人，`PRODUCT_DEVICE` 留给产品与真机。规则见[裁决与 AI 决策权限指南](SIM_Architecture_Decision_and_AI_Authority_Guide.md#commands)。

`evidence_status` 只有这几个值：`BOTH_PASS`、`TARGET_NOT_IMPLEMENTED`、`DECISION_OPEN`、`FAIL`、`NOT_RUN`。`TARGET_NOT_IMPLEMENTED` 不是永久豁免，`target_trigger` 指定的源码或入口一出现，检查就会失败，直到双端跑通。登记为 `NOT_RUN` 也一样。它按文件名和函数名匹配，新实现的命名差得太远时可能漏掉，所以领取任务后先核对这些模式。登记为 `FAIL`，或行为没有通过就推进任务状态，检查都会失败。

检查器能确认入口、场景、执行结果、提交和裁决是否对得上。它不能判断行为列得全不全、断言够不够，这两点由 `human_review` 指出并由独立审查人负责。它也无法识别手工伪造的报告，审查人应在同一提交上抽查重跑。

机制建立前已有的任务列在 `legacy_evidence_review.compatibility_evidence_migration`。这份清单只减不增，任务状态一有推进就必须先补证据。已交付的行为不能直接删除，也不能改弱声明类型、场景、触发条件和变体。确需取消时在 `retired_behaviors` 写明已批准的裁决编号。触发条件需要调整时，在 `trigger_changes` 按行为写明移除的模式和理由，由审查人核对。

已批准的差异（`APPROVED_DIFFERENCE`）目前不能用在逐行场景里，因为已定义的行在两端都按 Legacy 的值断言。第一次用到时，由测试框架维护人先补上单独的 Target 期望值。

### 5.8.7 常见环境问题

| 现象 | 处理 |
|---|---|
| `Commit is not available` | 回放需要历史提交，运行 `git fetch origin new_branch_for_task`。只读取，不合并 |
| `Set SIM_GTEST_ROOT`、`Real Primary requires` 或其他依赖路径报错 | 在 `$SIM_BUILD` 先按 6.2 构建一次，命令要带 `--gtest-root`、`--openssl-root` 和 `--runtime-root`，准备方法见 [6.1](#test-running) |
| 回放或变异很慢 | 首次要完整构建隔离副本，之后增量构建。副本在 `$SIM_BUILD/behavior-guardrail/`，可以删除 |
| `result.json` 被 `record` 拒绝 | 报告来自未提交的改动。先提交，再重新运行 |

---

<a id="test-running"></a>

# 6. 如何运行测试用例

## 6.1 环境准备

建议使用 Windows + WSL2 Ubuntu 环境。

从当前检出的任一子目录进入仓库根。

```bash
cd "$(git rev-parse --show-toplevel)"

TEST=telephony_core_service/services/multisim/test
python3 -B "$TEST/scripts/test.py" --help
```

命令和参数以当前 `test.py --help` 及脚本校验为准。`--ci` 只允许完整
Legacy admission，即 `all --backend legacy --ci`；Target 和 Both 不接受
`--ci`。

测试环境需要：

- Python 3；
- Clang/LLVM；
- GN/Ninja；
- GoogleTest；
- 固定版本的其他 Host 依赖。

首次构建前，按锁文件准备依赖。新机器上依次执行下面的命令，脚本会核对校验和与提交，
不一致就停止。锁文件中的 Ubuntu 下载地址会随新版本发布失效，所以 OpenSSL 头文件从
Launchpad 的固定版本下载，校验和不变。

```bash
SIM_DEPS=${SIM_DEPS:-$HOME/.cache/multisim/deps}
GTEST=b514bdc898e2951020cbdca1304b75f5950d1f59
DEB=libssl-dev_3.0.13-0ubuntu3.16_amd64.deb
mkdir -p "$SIM_DEPS/sources"
curl -fsSL -o "$SIM_DEPS/gtest.tar.gz" "https://codeload.github.com/google/googletest/tar.gz/$GTEST"
curl -fsSL -o "$SIM_DEPS/$DEB" "https://launchpad.net/ubuntu/+archive/primary/+files/$DEB"
python3 -B "$TEST/scripts/prepare_dependencies.py" --archive "$SIM_DEPS/gtest.tar.gz" --destination "$SIM_DEPS/gtest"
python3 -B "$TEST/scripts/prepare_openssl.py" --archive "$SIM_DEPS/$DEB" --destination "$SIM_DEPS/openssl"
while read -r name sha; do
    git init -q "$SIM_DEPS/sources/$name"
    git -C "$SIM_DEPS/sources/$name" remote add origin "https://github.com/openharmony/$name"
    git -C "$SIM_DEPS/sources/$name" fetch -q --depth 1 origin "$sha"
    git -C "$SIM_DEPS/sources/$name" checkout -q --detach FETCH_HEAD
done <<'LIST'
third_party_bounds_checking_function 61baa7a3eb9347efca58397d1d0504faa96d79f0
third_party_cJSON 28dba43de56de279d1b5b74565f4277c89c50f35
commonlibrary_c_utils 3bdc11e00e7bf6e577cee300ad51045ca9958efd
LIST
python3 -B "$TEST/scripts/prepare_runtime.py" --source-cache "$SIM_DEPS/sources" --output "$SIM_DEPS/runtime"

export SIM_GTEST_ROOT="$SIM_DEPS/gtest/googletest-$GTEST"
export SIM_OPENSSL_ROOT="$SIM_DEPS/openssl"
export SIM_RUNTIME_ROOT="$SIM_DEPS/runtime"
```

后面的命令用这三个变量表示 GoogleTest、OpenSSL 头文件和 Host Runtime 目录。有验证过的依赖记录时，也可直接传
`--dependency-config` 指向该构建目录的 `replacement.json`。 [测试入口](../services/multisim/test/README.md#在独立工作区开发) · [依赖锁文件](../services/multisim/test/framework/internal/host/configs/dependency_lock.json)

每个工作区选择独立的构建目录。WSL 下将输出放在 Linux 文件系统，减少 Windows 挂载目录的开销。

## 6.2 构建测试程序

首次使用或切换代码后：

```bash
SIM_BUILD=$(mktemp -d /tmp/sim-dev.XXXXXXXX)
python3 -B "$TEST/scripts/test.py" build \
    --backend both --out "$SIM_BUILD" \
    --gtest-root "$SIM_GTEST_ROOT" \
    --openssl-root "$SIM_OPENSSL_ROOT" \
    --runtime-root "$SIM_RUNTIME_ROOT"
```

分别准备 Legacy 和 Target 的 Host 测试程序。下面的命令复用本次构建目录。

注意：两套程序是独立的，不会将 Legacy 代码链接进 Target 生产测试库。

Target 生产翻译单元始终继承 `-fno-exceptions -fno-rtti`。Host 构建会读取实际
`compile_commands.json`，检查每个 Target 生产源码均已编译、禁用选项最终生效，并
拒绝后续 `-fexceptions` / `-frtti` 覆盖。测试 CPP 和 GoogleTest/GoogleMock
仍保持测试框架配置；Target 测试 CPP 使用 `-fno-rtti` 仅为避免与无 RTTI 生产基类
混合链接时生成不可解析的 typeinfo。测试专用断言或故障控制可继续使用框架异常，
但不能要求被测生产端口抛出异常。平台交接、调度和回调故障必须通过现有返回状态
表达，Unknown/无回执场景继续保留排空、恢复或重投责任。

```bash
python3 -B "$TEST/scripts/test.py" build --backend target --out "$SIM_BUILD"
python3 -B "$TEST/scripts/run_architecture.py" \
    --with-gn --migration --output /tmp/sim-architecture
```

首次失败时先检查 `host-build.log` 的最终编译参数，再处理生产源码的显式返回和
状态契约。`run_architecture.py` 同时执行源码负向控制；Verify 与
`--debug-build` 两种 Target 构建都继承相同的生产语言特性配置。

## 6.3 查询测试用例

查询 Legacy：

```bash
python3 -B "$TEST/scripts/test.py" list \
    --backend legacy --out "$SIM_BUILD" \
    --filter RealSimPrimary.C0CoreToRealManagerAndController
```

查询 Target：

```bash
python3 -B "$TEST/scripts/test.py" list \
    --backend target --out "$SIM_BUILD" \
    --filter AF2Primary.LiveDualSimSetPrimaryThroughLegacyEntry
```

开发人员应优先使用完整的 GTest 名称，避免一次执行大量无关用例。

## 6.4 运行 Legacy 用例

以重构前的 SetPrimarySlotId 为例：

```bash
python3 -B "$TEST/scripts/test.py" run \
    --backend legacy \
    --init-model dual-active-primary0 \
    --filter RealSimPrimary.C0CoreToRealManagerAndController \
    --out "$SIM_BUILD"
```

该用例进入 Legacy 的真实生产调用链。

## 6.5 运行 Target 正式入口用例

```bash
python3 -B "$TEST/scripts/test.py" run \
    --backend target \
    --filter AF2Primary.LiveDualSimSetPrimaryThroughLegacyEntry \
    --out "$SIM_BUILD"
```

该用例进入正式 Target SimModule 对象图。

它使用自己的 `LivePrimaryTestFixture` 完成双卡发现和账户绑定，不依赖 Legacy 初始化模型。

## 6.6 运行 Both 差分用例

```bash
python3 -B "$TEST/scripts/test.py" run \
    --backend both \
    --filter SIM028-LEGACY-C0-DUAL-PRIMARY0 \
    --out "$SIM_BUILD"
```

这个命令会：

1. 根据 Scenario ID 查找 Legacy GTest；
2. 查找 Target 对应 GTest；
3. 分别构建和运行两个后端；
4. 采集实际业务观察结果；
5. 执行共同 Oracle；
6. 比较两个后端的业务结果。

最终需要关注：

- Legacy 是否 PASS；
- Target 是否 PASS；
- Oracle 是否 PASS；
- Legacy/Target 是否存在差异；
- Overall 是否 PASS。

**两边都 PASS 不代表差分一定 PASS。**

<a id="shared-host"></a>

## 跨 SO Target Host

共享库和源码级 Target 使用同一份生产 CPP 清单。原源码级入口继续承载组件与
白盒断言。新增的跨 SO 用例放在 `cases/target/shared/`，由原测试源表生成器发现。
按现有流程块登记 `binary_target: sim_test_target_shared_host` 并执行流程目录生成器。
需要真实双卡输入时复用两张 USIM 的 EF 响应、Account Store 和 Radio/调度替身。
在测试 ELF 中创建替身并通过 startup ports 注入。Assignment Store adapter 在共享库中
创建，并向宿主的参数与角色 Provider 端口发起实际调用。其他原生 RIL/HDI、DataShare、
SA/IPC、参数服务和广播投递均走各自产品门禁。
[双卡样板](../services/multisim/test/cases/target/blackbox_learning/README.md) · [测试流程目录](../services/multisim/test/docs/Test_Flow_Traceability.md)

从仓库根执行。首次使用新输出目录时可传入已验证的 `--dependency-config`。

```sh
TEST=telephony_core_service/services/multisim/test
CASE=SimServiceSharedTestFixture.TwoCardDiscoveryAndRoleAssignment
python3 -B "$TEST/scripts/test.py" build --target sim_test_target_shared_host
python3 -B "$TEST/scripts/test.py" list --target sim_test_target_shared_host
python3 -B "$TEST/scripts/test.py" run --target sim_test_target_shared_host --filter "$CASE"
python3 -B "$TEST/scripts/test.py" all --backend target
python3 -B "$TEST/scripts/test.py" all --target sim_test_target_shared_host --sanitizer asan
python3 -B "$TEST/scripts/test.py" all --target sim_test_target_shared_host --sanitizer tsan
python3 -B "$TEST/scripts/check_shared_binary.py" .host-out/build
python3 -B "$TEST/scripts/test.py" debug --target sim_test_target_shared_host --filter "$CASE"
```

Verify、Debug、ASan 和 TSan 分别使用 `build/`、`debug/build/`、`asan/build/`、
`tsan/build/`。共享库和测试程序在同一构建目录内，Ninja 继续按源文件和配置增量更新。
每个 sanitizer profile 用同一个 Clang 动态运行库链接两侧，实际报告分别保留。
TSan 构建以 `-fprofile-update=atomic` 更新覆盖计数器，多线程用例（如激活容量并发争抢）只报告生产数据竞争，
不报告执行证据插桩本身。
从对应报告目录合并本次执行的 `.profraw` 后，可用
`llvm-cov report .host-out/build/libtel_sim_service_host.so -instr-profile=<merged.profdata>`
检查共享库中的生产覆盖。开发断点经流程映射定位 `CreateCoreSimModule` 和
`SimModule::SetPrimarySlotId`。在 VS Code 选择 **SIM Target Shared (step-through)**，
或用 Testing 面板的 Shared Host 套件。

新增生产 CPP 后先确认所属架构 source_set 和真实调用闭包，再运行
`target_sources.py --update` 更新提交的 GNI。逻辑专用源码必须登记具体准入条件。
`test.py integrity` 和 Host 构建拒绝陈旧源表。共享 ELF 门禁核对 Ninja 编译/链接输入、
实际生效的语言选项、地图文件、导出、依赖闭包、引用提供者及测试 ELF 的链接方向。

### OpenHarmony 原生构建取证

先在完整 OHOS 产品树执行该产品的预加载、依赖准备和 GN 配置生成。取同一产品的
`args.gn` 与其引用的预加载配置，把检验输出置于独立目录。确认所用 GN 支持
`--root-target`。下例从产品树根执行，`COMPONENT`、`PRODUCT_ARGS` 和 `OUT`
按该产品实际组件位置、已生成配置和独立输出选择。

```sh
COMPONENT=foundation/telephony/core_service
LABEL="//$COMPONENT/services/multisim/infrastructure/assembly/exports:tel_sim_service"
mkdir -p "$OUT"
cp "$PRODUCT_ARGS" "$OUT/args.gn"
gn gen "$OUT" --root-target="$LABEL" --export-compile-commands
gn desc "$OUT" "$LABEL" --format=json
gn desc "$OUT" "$LABEL" deps --tree
gn check "$OUT" "$LABEL"
ninja -C "$OUT" tel_sim_service
ninja -C "$OUT" -t commands tel_sim_service
```

以 GN 实际 outputs 确认共享库位置。检查 ELF 类型、架构、SONAME、DT_NEEDED、
符号版本和未定义引用提供者。结合实际 CXX、SOLINK 及产品工具链链接地图核对
准入输入、共享 RIL/宿主实现的唯一定义、最终异常/RTTI、CFI、Cross-DSO CFI、PAC、
LTO 和 Feature。正常默认 Legacy 产品另用原入口生成 graph 与安装清单作对照。
在匹配的产品镜像上单独验证跨 SO ABI/CFI 的实际互调及 G2b/G2c 的产品门禁。

<a id="linux-ims-replacement"></a>

## Linux CMI IMS 读取替换

两个 Host 可执行目标共用 `replacement_cmi` 的当前生产编译对象及相同 GTest 场景。
Legacy 侧复用原 SIM、Controller 和 DataShare 查询。Target 侧由 Core 适配进常驻
`libtel_sim_service_host.so`，经 Account Owner 和真实 Store adapter 到外部 Provider 端口。
本样板使用 eSIM-off、串行 CMI 与独立进程，覆盖 IMS Preference 读取。

从仓库根运行，下例使用已验证构建的依赖配置。首次使用时按 §6.1 准备该文件。

```bash
TEST=telephony_core_service/services/multisim/test
OUT=/tmp/multisim-ims-replacement
CASE=ImsReplacement.QueryThroughCoreManagerInner
DEPS=.host-out/replacement.json
python3 -B "$TEST/scripts/test.py" build --backend both --out "$OUT" --dependency-config "$DEPS" \
  --target sim_test_replacement_legacy_host sim_test_replacement_target_host
python3 -B "$TEST/scripts/test.py" run --backend legacy --out "$OUT" --filter "$CASE" --full-evidence
python3 -B "$TEST/scripts/test.py" run --backend target --out "$OUT" --filter "$CASE" --full-evidence
python3 -B "$TEST/scripts/test.py" run --backend both --out "$OUT" \
  --filter SIM024-CMI-IMS-REPLACEMENT --compare-with-oracle --full-evidence
python3 -B "$TEST/scripts/test.py" debug --backend target --out "$OUT" --filter "$CASE" \
  --boundary-breakpoint OHOS::Telephony::MultiSim::SimAccountStoreAdapter::QueryImsPreferenceByIccid
```

两个 ELF 都在测试体调用真实 `CoreManagerInner::QueryImsSwitch`。当前 Binding 的回包
逐次与 Oracle 比较，只有指定合法空槽的完整 CD-02 观测对可以不同。
SO 工厂准备账户所用的确定性 Host 输入单独记录。后续 Account 或 Card 功能仍进入原
Owner，通过同一 Factory 和 Control Block，以具名私有 SO 操作及薄 Manager 映射
增量接入，再分别联验 L1、L2 和真实 CMI/Core 消费者。 [实施证据](../services/multisim/test/docs/evidence/linux_first_real_replacement/README.md)

### 同进程 Host 生命周期操作

相同 Linux eSIM-off Host 现在可在一个进程中建立两代 SIM 实例。新增业务不建立
新的 Host；先扩展业务 Owner，再按需增加真实 SO 私有操作、Core 侧 Manager 薄映射，
最后复用 `SimReplacementHostLifecycle` 的 Publish、CloseAndWait、Revoke 顺序。
测试夹具只提供外部 Provider/RIL/Radio/参数与断言。

```bash
TEST=telephony_core_service/services/multisim/test

# 发现并执行两配置六项装配/生命周期场景
python3 -B "$TEST/scripts/test.py" list --backend both --platform host \
  --filter 'ImsReplacement.*'
python3 -B "$TEST/scripts/test.py" run --backend legacy --platform host \
  --filter 'ImsReplacement.*' --full-evidence
python3 -B "$TEST/scripts/test.py" run --backend target --platform host \
  --filter 'ImsReplacement.*' --full-evidence

# 真实 Target SO 的在途 Provider、并发 Stop、Drain 重试和重建
python3 -B "$TEST/scripts/test.py" run --backend target --platform host \
  --target sim_test_replacement_target_host --filter 'ImsReplacement.*' \
  --sanitizer asan --full-evidence
python3 -B "$TEST/scripts/test.py" run --backend target --platform host \
  --target sim_test_replacement_target_host --filter 'ImsReplacement.*' \
  --sanitizer tsan --full-evidence
```

关键断点位于 `CoreManagerInnerHostLifecycle::QueryImsSwitch`、
`CoreManagerInner::QueryImsSwitch`、`SimReplacementHostLifecycle::CloseAndWait` 和
`SimModule::StopAcceptingAndDrain`。固定验证三种可见性：未发布返回
`TELEPHONY_ERROR` 且保留 out；已发布但入口关闭返回
`TELEPHONY_ERR_LOCAL_PTR_NULL`；撤发后回到未发布结果。Drain 失败不应触发
`Release`，必须保留原回包端口并在完成后重试。

默认产品 CMI 兼容性与 Host 微基准使用独立目标，不链接 Target SO Host 业务图：

```bash
TEST=telephony_core_service/services/multisim/test
python3 -B "$TEST/scripts/build_replacement.py" --out .host-out \
  --target sim_core_manager_inner_benchmark
SIM_CMI_BENCH_ITERATIONS=2000000 \
  .host-out/build/sim_core_manager_inner_benchmark \
  --gtest_filter=CoreManagerInnerCompatibility.*
```

该测试直接执行原 `CoreManagerInner::OnInit` 和 `QueryImsSwitch`，验证空 Manager
仍保持全就绪、重复 OnInit 更新引用、错误/out 和直接委托不变；性能模式预热后
记录单线批量中位/P95、四线程吞吐和普通 C++ new/new[] 分配次数。它不包含
Provider、RIL、持久化或真实设备耗时，不作为产品性能指标。

<a id="linux-default-role-replacement"></a>

### Linux CMI 默认角色替换

两个替换 ELF 编译同一 `DefaultRoleReplacement` 测试体。测试体调用 CMI 的九个原始方法，
通过原 Host 准入帧进入 Legacy `SimManager` 或 Target Manager Adapter。Adapter 保留
唯一 Factory handle，SO 的 `SimModule::SetManagerDefaultRole` 把可信 CMI 请求交给
`SimAssignmentService::SetDefaultRole`。持久化和通知应在 Owner 与原端口取证。

```bash
TEST=telephony_core_service/services/multisim/test
OUT=.host-out
DEPS=.host-out/replacement.json
python3 -B "$TEST/scripts/test.py" build --backend both --out "$OUT" --dependency-config "$DEPS" \
  --target sim_test_replacement_legacy_host sim_test_replacement_target_host
python3 -B "$TEST/scripts/test.py" run --backend legacy --out "$OUT" \
  --filter 'DefaultRoleReplacement.*' --full-evidence
python3 -B "$TEST/scripts/test.py" run --backend target --out "$OUT" \
  --filter 'DefaultRoleReplacement.*' --full-evidence
python3 -B "$TEST/scripts/test.py" run --backend both --out "$OUT" \
  --filter '*' \
  --compare-with-oracle --full-evidence
python3 -B "$TEST/scripts/test.py" run --backend target --out "$OUT" \
  --filter AF2Data.ManagerRoleKeepsOriginalUnsettledParameterAcrossStop --full-evidence
python3 -B "$TEST/scripts/test.py" run --backend legacy --out "$OUT" \
  --target sim_primary_slot_real_test --filter RealSimPrimary.ClearedVoiceAndSmsReloadThroughProvider
python3 -B "$TEST/scripts/test.py" run --backend target --out "$OUT" \
  --target sim_test_target_host --filter AF2VoiceSms.ManagerReloadUsesCurrentProviderRoleColumns
ROLE_FILTER='DefaultRoleReplacement.*:ImsReplacement.*:AF2VoiceSms.ManagerReloadUsesCurrentProviderRoleColumns'
ASAN_OPTIONS=detect_leaks=1 python3 -B "$TEST/scripts/test.py" run --backend target --out "$OUT" \
  --filter "$ROLE_FILTER" --target sim_test_replacement_target_host sim_test_target_host --sanitizer asan
python3 -B "$TEST/scripts/test.py" run --backend target --out "$OUT" \
  --filter "$ROLE_FILTER" --target sim_test_replacement_target_host sim_test_target_host --sanitizer tsan
```

调试时在 `CoreManagerInner::SetDefaultCellularDataSlotId`、`SetDefaultVoiceSlotId`、
`SetDefaultSmsSlotId`、Target Manager 对应 override 及 SO 的
`SimAssignmentService::SetDefaultRole` 断下。参数写经 `SimAssignmentStoreAdapter::WriteTrackedParameter`，
Voice/SMS 使用同一 adapter 的 `WriteDefaultRole`。Target 平台端口记录业务选择的
广播、行为上报及账户通知调用。产品 Provider、参数服务和 Registry 交付继续由产品环境验收。

新角色规则先按原 CMI/Manager 调用点核对前置条件，再在原 Owner 扩展必要操作，最后加共同
Scenario。保持 Stop、Drain、撤发和旧票核对在已有路径。Data 选择空槽时，验证参数、槽、
SIM ID 出参及账户通知。只有 CD-ROLE-02 所列的两个 Legacy 旧广播外层允许与 Target 不同。
`DefaultRoleReplacement.ReloadsIndependentPersistedRoles` 复验相同 Provider 状态上的 CMI 重建。
原地重载分别运行 `RealSimPrimary.ClearedVoiceAndSmsReloadThroughProvider` 和
`AF2VoiceSms.ManagerReloadUsesCurrentProviderRoleColumns`。

Linux Host 使用真实 SIM 入口及实现，通过外部边界替身验证通知和调用契约。CellularData
等独立消费者的完整 Host 构建和跨仓私有接线不属于本测试路径。空槽订阅广播对数据许可和
APN 评估的影响按现行执行状态登记，外部消费者行为由对应产品证据验证。
[业务契约](reference_archive/architecture/SIM_Linux_Host_Integration_and_Replacement_Design.md#cmi-default-role-contract) ·
[流程追溯](../services/multisim/test/docs/Test_Flow_Traceability.md)

## 6.7 查看执行结果

每次执行会产生独立报告目录。

重点查看：

```text
result.json
```

以及对应的：

- GTest XML；
- 测试日志；
- 构建日志；
- ELF 身份；
- 退出码；
- 执行耗时；
- 差分结果。

常见结果：

| 状态 | 含义 |
|---|---|
| PASS | 测试实际执行并通过 |
| FAIL | 测试执行失败或断言不满足 |
| BLOCKED | 缺少执行条件或后端能力 |
| UNSUPPORTED | 当前场景不支持 |

不能将 BLOCKED 当成 PASS。

---

<a id="test-debugging"></a>

# 7. 如何调试测试用例

测试运行只能告诉开发人员结果是否正确，断点调试才能帮助开发人员理解代码执行过程。

本工程支持两种方式：

1. VS Code Remote-WSL 图形化断点调试；
2. LLDB 命令行断点调试。

## 7.1 VS Code 环境准备

在 VS Code 中使用：

`WSL: Reopen Folder in WSL`

在 WSL 扩展环境中安装：

- TestMate C++；
- CodeLLDB；
- clangd。

第一次使用时：

```text
Tasks: Run Task
    |
Prepare Testing Panel
```

该任务负责准备 Legacy 和 Target 的测试程序及源码定位。

## 7.2 在 Testing 面板中运行

1. 打开测试 CPP 文件。
2. 打开左侧 Testing 面板。
3. 找到对应的测试用例。
4. 点击 Run。

例如打开：

`cases/primary_test.cpp`

找到：

`RealSimPrimary.C0CoreToRealManagerAndController`

点击 Run 即可执行。

如果增加或修改了测试用例，先构建对应程序，再刷新 Testing 面板。

## 7.3 在 Testing 面板中断点调试

1. 打开测试用例对应的生产 CPP 文件。
2. 在目标函数入口设置断点。
3. 在 Testing 面板找到对应 GTest。
4. 点击 Debug Test。
5. 查看 Call Stack 和 Variables。
6. 使用 Step Into、Step Over、Continue 逐步执行。

注意：测试文件中的断点只能帮助理解测试准备和业务调用，真正理解业务实现，应将断点设置在生产代码中。

## 7.4 Legacy 断点调试

以：

`RealSimPrimary.C0CoreToRealManagerAndController`

为例。

推荐断点：

```text
CoreServiceSim::SetPrimarySlotId

SimManager::SetPrimarySlotId

MultiSimController::SetPrimarySlotId
```

Legacy 主卡测试使用原有生产调用链。

需要特别注意：

真实断点文件必须是：

`services/core/src/core_service_sim.cpp`

不能误将：

`test/framework/internal/host/g2a_reference/core_service_sim.cpp`

当作真实 Legacy 生产实现。

后者是独立 G2a 查询参考实现，不属于 Legacy C0 正式调用路径。

如果需要在 GUI 中复现双激活场景，应使用：

`SIM Legacy C0 (dual active)`

运行配置。

## 7.5 Target 断点调试

以：

`AF2Primary.LiveDualSimSetPrimaryThroughLegacyEntry`

为例。

第一个断点：

```cpp
int32_t SimModule::SetPrimarySlotId(
    int32_t slot,
    SimLegacyCallerRef caller)
```

源文件：

`infrastructure/assembly/sim_module_factory.cpp`

然后依次进入：

```text
SimLegacyFacade::SetPrimarySlotId

SimAssignmentService::StartPrimarySwitch

SimAssignmentService::RunTrackedPrimaryParameters

SimAssignmentStoreAdapter::WriteTrackedParameter

SimLegacyCompletion::CompleteLegacyInt
```

重点观察：

| 观察对象 | 关注内容 |
|---|---|
| SimModule | 原始入口参数、调用准入 |
| SimBindingRef | 当前账户与槽位绑定 |
| SimPrimaryTargetFacts | 当前账户和卡资格 |
| SimRequestId | 请求归属 |
| SimStepRef | 请求执行步骤 |
| SimPrimarySwitchPlan | C0 决策结果 |
| SimAssignmentAggregate | Primary/Data 业务状态 |
| SimPrimaryProjectionReceipt | 参数操作及证据 |
| SimLegacyCompletion | 原同步结果交付 |

## 7.6 LLDB 命令行断点调试

### Legacy

```bash
python3 -B "$TEST/scripts/test.py" debug \
    --backend legacy \
    --init-model dual-active-primary0 \
    --filter RealSimPrimary.C0CoreToRealManagerAndController \
    --out "$SIM_BUILD" \
    --breakpoint 'OHOS::Telephony::CoreServiceSim::SetPrimarySlotId'
```

### Target

```sh
TEST=telephony_core_service/services/multisim/test
python3 -B "$TEST/scripts/test.py" debug --backend target --out "$SIM_BUILD" \
  --filter AF2Primary.LiveDualSimSetPrimaryThroughLegacyEntry
python3 -B "$TEST/scripts/test.py" debug --backend target --out "$SIM_BUILD" --interactive \
  --filter TargetTopologyIntegration.T1ConfirmedNotAppliedDoesNotCreateBinding
```

Target 调试自动选择独立 Developer ELF，并按 ID 解析生产断点。默认批处理打印每个
断点状态，最终报告保留 ELF SHA256、实际源行、调用栈和 GoogleTest XML。
交互模式进入 LLDB，可执行 `thread backtrace`、`frame variable`、`next` 和
`continue`，用例运行结束后用 `quit` 写出报告。

使用 VS Code 的 **Run and Debug → SIM Target (step-through)** 后输入同一个 ID。
首停后打开调用堆栈，继续到 SimAssignmentService，使用 F10 或 F11 观察参数、绑定和请求步。
完整命令、诊断状态和 GUI 实测见[调试操作](../services/multisim/test/docs/Host_Usage.md#target-按-googletest-id-调试)。

<a id="cross-so-debug"></a>

## 7.7 真实入口跨 SO 调试

替换用例（`sim_test_replacement_target_host`）从真实 `CoreServiceSim`/`CoreManagerInner` 进入，再经 Host Manager 适配器跨进 `libtel_sim_service_host.so`。从 Git 根运行：

```sh
TEST=telephony_core_service/services/multisim/test
# 1. 找真实入口用例：流程目录中 binary_target 为 sim_test_replacement_target_host 的条目
grep -n "PrimaryReplacement\|DefaultRoleReplacement\|ImsReplacement" "$TEST/docs/Test_Flow_Traceability.md" | head
# 2. Target：自动使用独立 Debug ELF（.host-out/debug），按流程目录设断点；可追加边界断点
python3 -B "$TEST/scripts/test.py" debug --filter PrimaryReplacement.ProtocolThroughCore \
  --boundary-breakpoint 'TargetImsManager::SetPrimarySlotId' \
  --boundary-breakpoint 'OHOS::Telephony::MultiSim::SimResourceRadioRuntime::SwitchPrimaryRadio'
python3 -B "$TEST/scripts/test.py" debug --filter DefaultRoleReplacement.AssignThroughCoreManagerInner
# 3. Legacy：Verify ELF，单个断点，打印首停调用栈
python3 -B "$TEST/scripts/test.py" debug --backend legacy --filter RealSimPrimary.C0CoreToRealManagerAndController \
  --breakpoint 'OHOS::Telephony::MultiSimController::SetPrimarySlotId'
```

结果目录的 `result.json` 和 `breakpoints.jsonl` 记录每个断点的 `HIT`/未命中状态、实际源行、调用栈和 `actual_module`。Target 生产断点（源码在 `services/multisim/`）固定解析到 `libtel_sim_service_host.so`。命中模块不是该 SO 时判 FAIL，因此可排除历史副本或静态重复链接。Core/CMI 断点留在可执行文件中。

| 现象 | 原因与处理 |
| --- | --- |
| SO 内断点 `SYMBOL_UNRESOLVED` | 进程启动前 SO 尚未加载。`flow_lldb.py` 会对 `NEEDED` 含该 SO 的可执行文件预先注册调试镜像；仍失败时检查 `.host-out/debug/build/libtel_sim_service_host.so` 是否存在 |
| Core 断点 `SYMBOL_WITHOUT_EXPECTED_SOURCE` | 流程块 `breakpoints` 的源码路径与实际编译路径不一致。Core/CMI 用 `../../services/core/...` 形式，按 `services/multisim/` 规范化后比较 |
| `RESOLVED_NOT_EXECUTED` | 断点有效但用例未执行该函数，换用覆盖该路径的用例 |
| Legacy 首停不在预期路径 | Legacy 只取首次命中；选首个调用即为目标路径的用例，或把断点设在更深的函数并看调用栈 |

VS Code GUI 使用同一 `flow_lldb.py`。本轮只验证了 CLI/LLDB，GUI 未操作（GUI_NOT_RUN）。

---

<a id="test-evidence"></a>

# 8. 如何理解测试结果和证据

## 8.1 不要把测试通过等同于产品通过

以 SetPrimarySlotId 为例：

| 验证内容 | Legacy Host | Target Host 正式入口 | 产品环境 |
|---|---|---|---|
| 真实业务代码执行 | 是 | 是 | 是 |
| 原业务入口调用 | 是 | Target 兼容入口 | 需要原生接线 |
| Account/Binding | Legacy 对应实现 | 正式 Target 对象 | 产品真实环境 |
| 参数持久化 | 受控 Host 边界 | 受控 Host 边界 | 真实系统参数 |
| Provider | 受控边界 | 受控边界 | 真实 Provider |
| RIL/HDI | 受控边界 | 受控 Radio 端口 | 真实设备 |
| SA/IPC | 不等同完整产品 IPC | 不等同完整产品 IPC | 需要原生验证 |

## 8.2 哪些测试结果应该关注

普通业务开发：

- 指定用例 PASS；
- 必要的相关回归 PASS；
- 没有意外修改历史 Golden。

涉及 Legacy/Target 行为一致性：

- Both PASS；
- Oracle PASS；
- 差分 PASS。

涉及 Target 架构：

- 正式对象图测试 PASS；
- Account/Binding 等业务事实正确；
- 角色写权和模块职责符合架构约束；
- Stop/Drain 和异步请求责任正确；
- 必要的 ASan/TSan 和架构检查通过。

涉及产品接入：

- 原生 GN 构建；
- SA/IPC；
- Provider；
- RIL/HDI；
- 真实设备及产品系统测试。

各类证据应分别记录，不允许将某一级测试结果提升为另一级验收结论。

---

# 9. 开发人员日常工作流程

推荐所有普通业务开发按照以下流程开展。

```text
             领取业务开发任务
                    |
                    v
             查找现有测试用例
                    |
                    v
           确认 Legacy / Target
                    |
                    v
              编写测试用例
                    |
                    v
           复用 sim_test.h 接口
                    |
                    v
              构建测试程序
                    |
                    v
               运行单例
                    |
                    v
              生产代码断点
                    |
                    v
           分析数据流和业务结果
                    |
                    v
          Legacy / Target / Both
                    |
                    v
               回归验证
                    |
                    v
             提交代码和证据
```

## 9.1 普通缺陷修改

建议：

1. 先找到已有失败用例；
2. 如果没有，则增加对应业务测试；
3. 使用生产断点定位根因；
4. 修复生产代码；
5. 重新运行单例；
6. 运行相关回归；
7. 如果涉及共同业务行为，再执行 Both。

## 9.2 新业务特性开发

建议：

1. 确认新业务的架构 Owner；
2. 明确业务输入、输出和异常行为；
3. 先确认是否存在可复用的测试场景；
4. 设计必要的共同业务契约；
5. 编写 Legacy/Target 对应测试；
6. 增加 Target 正式对象图测试（需要时）；
7. 执行测试和调试；
8. 根据实际支持能力增加 Both 场景；
9. 完成架构和回归验证。

## 9.3 开发完成检查表

新增和修改的测试 C++ 必须遵守生产代码使用的同一套注释规范。注释聚焦测试意图、验证的业务契约和采用测试机制的原因。 [统一注释规范与函数头模板](MultiSIM_CPP_Coding_Standard.md#functions)

- [ ] 重要 Fixture、Scenario 和测试辅助类说明职责，复杂测试辅助函数有标准函数头。
- [ ] 复杂场景说明所验证的业务行为。Legacy/Target 对照说明相同输入、Oracle 依据及适用的已批准差异。
- [ ] 特殊测试替身、测试资源存活与清理、异步调度和竞态控制均有必要说明，并与实际实现一致。
- [ ] 优先复用了已有测试文件和 Fixture。
- [ ] 普通业务测试只使用公开测试接口。
- [ ] 没有重复创建测试框架或 Host 执行程序。
- [ ] 新增 Target 测试源能够被自动发现。
- [ ] 如果存在共同业务场景，Legacy 和 Target 使用一致的业务契约。
- [ ] Both 场景使用稳定 Scenario ID。
- [ ] 声明与 Legacy 一致的行为有真实 Legacy 执行结果，并已登记证据。 [5.8](#behavior-guardrail)
- [ ] 观测了返回值以外的效果：对外查询、存储、通知和失败后的状态。
- [ ] 至少一个登记的错误改法被该用例抓到。
- [ ] 没有未经批准修改历史 Golden。
- [ ] 单例运行通过。
- [ ] 相关回归通过。
- [ ] 必要的生产代码断点已经验证。
- [ ] 没有将 Host 结果误报为产品设备验收。

---

# 10. 参考资料和入口

以下文档是开发人员日常查阅测试工程的主要入口：

| 文档 | 主要内容 |
|---|---|
| `services/multisim/test/README.md` | 测试工程入口、命令及开发方法 |
| `services/multisim/test/cases/README.md` | 测试用例组织及新增规则 |
| `services/multisim/test/docs/Host_Usage.md` | WSL、VS Code、Testing 面板和断点调试 |
| `services/multisim/test/docs/Backend_Architecture.md` | Legacy/Target/Both 测试架构 |
| [SetPrimarySlotId 系统测试用例设计说明书 v6.0](reference_archive/test_engineering/SetPrimarySlotId_系统测试用例设计说明书_v6.0.md) | SetPrimarySlotId 业务测试设计、Scenario、Oracle 和产品门禁 |
| `docs/SIM_Architecture_Quick_Guide.md` | SIM 重构后的架构快速理解 |

代码入口：

- [SIM 测试工程](../services/multisim/test/)
- [Legacy 主卡测试](../services/multisim/test/cases/primary_test.cpp)
- [Target C0 组件测试](../services/multisim/test/cases/target/role_assignment/primary/c0_assignment_service_test.cpp)
- [Target 正式主卡入口测试](../services/multisim/test/cases/target/infrastructure/sim_module_integration_test.cpp)
- [双后端能力矩阵](../services/multisim/test/config/backend_capabilities.json)
- [统一测试入口](../services/multisim/test/scripts/test.py)

---

# 11. 总结

SIM 重构测试工程的核心价值，不是增加了多少测试代码，而是建立了一套能够伴随业务持续演进的验证机制。

开发人员应掌握三个基本方法：

**第一，使用统一测试接口开发业务用例。**

普通业务测试不需要了解 Host 内部实现，不需要重复搭建模拟平台。

**第二，使用 Legacy/Target/Both 理解和验证重构前后的业务行为。**

Legacy 保留历史业务基线，Target 验证新架构实现，Both 验证共同业务契约。

**第三，通过正式生产代码断点理解业务数据流转。**

测试不仅用于判断功能是否正确，还应该帮助开发人员理解业务职责、模块协作、数据归属和异步执行过程。

最终希望达到的效果是：

> 开发人员能够通过一套统一的测试工程，完成新业务开发、缺陷定位、重构验证和架构学习，而不需要每次开发都重新建设测试框架。

<a id="linux-primary-replacement"></a>

### Linux Core Primary 替换

真实 Core 入口、C0/B/C1 共同用例和断点见
[Linux Host Primary 替换](SIM_Linux_Primary_Replacement.md#primary-build-debug)。
沿用两个替换目标、同一 Factory、独立生产 SO 及 Both/Oracle。测试上报
Core 写入的用户偏好、原 Radio 命令及回执、Primary/Data/ICCID 持久化和通知时序。
使用 `SIM-CORE-PRIMARY` 发现共同场景。两端同时覆盖在位未激活、Core 校验后
Binding 失效及真实 B 请求在途排空。Target 在同一用例中覆盖同进程重建和原 Radio 票拒绝。
Legacy 自动 C1 与用户 B 的交错按 `SIM-LEGACY-PRIMARY-AUTOMATIC-USER-OVERLAP`
单独运行，输出为具名观察，保留在当前共同 Oracle 范围之外。

用 `--backend target --target sim_test_replacement_target_host --filter 'PrimaryReplacement.Manual*'`
运行手动专项。ManualAdmissionTimeoutThroughCore 实等 60 秒，仅该用例默认进程看门狗为 90 秒。
保持测试替身的自动 CHECK 等待窗口大于接纳预算。ManualDedicatedAfterProtocolThroughCore
在 SwitchPrimaryRadio 观察六次 ThreePhaseProtocol 后的独立 WithoutModemRestart。
ProtocolThroughCore 在 Core 返回后交付状态，断点依次选 RefreshProtocolCards、
PrepareStatusRead 返回的回调和 ObservePhysicalCard。用 ManualWaitsForAutomaticThroughCore
核对旧会话在进入注册表前被拒绝，并检查最后一份租约释放前无法排空。
ADN 与状态回包独立，现有 Legacy EF 错误回执不能证明成功装载。
