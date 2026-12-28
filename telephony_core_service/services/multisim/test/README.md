# SIM 业务测试入口

从本页开始可以找到测试代码、Fixture、Mock、共享 Scenario、Legacy/Target
后端、Both/Oracle 和调试入口。完整使用方法见
[测试工程开发指导](../../../docs/SIM_Test_Engineering_Developer_Guide.md)，
CLI/GUI 与 LLDB 操作见 [Host 使用说明](docs/Host_Usage.md)。
从仓库根用 `python3 -B telephony_core_service/services/multisim/test/scripts/test_flow_catalog.py --case AF2Primary.LiveDualSimSetPrimaryThroughLegacyEntry` 查询一条 Target 源码流程，替换为本卡 ID。该命令不运行用例。全量审计再用 [Target 流程索引](docs/Test_Flow_Traceability.md)按 GoogleTest ID 查询生产入口、
替身和断点。查看[命名规范](docs/Test_Naming_Convention.md)和
[测试工程审计](docs/Test_Engineering_Audit.md)了解各测试层级和覆盖边界。

## 五条基本命令

从仓库根执行。先读帮助并以当前脚本参数为准：

```sh
TEST=telephony_core_service/services/multisim/test

python3 -B "$TEST/scripts/test.py" --help
python3 -B "$TEST/scripts/test.py" list --backend target
python3 -B "$TEST/scripts/test.py" run \
  --backend target \
  --filter 'AF2Primary.LiveDualSimSetPrimaryThroughLegacyEntry'
python3 -B "$TEST/scripts/test.py" all --backend legacy
python3 -B "$TEST/scripts/test.py" all --backend target
```

`--ci` 只允许完整 Legacy admission：

```sh
python3 -B "$TEST/scripts/test.py" all --backend legacy --ci
```

脚本会拒绝 `all --backend target --ci`、Both、过滤后的 `--ci` 或其他
action。Target 的 `--debug-build` 仅用于本地构建、编辑器、运行、列表和调试；
Legacy 调试使用普通 Verify 构建保留的 DWARF。

用例各用一个进程和一个工作目录，默认有几个处理器就同时跑几个，最多 8 个。`--workers 1` 改为逐个运行，用来排查只在并行时
出现的失败。长时间等待的用例列在 `run_gtest.py` 的 `SLOW` 中，先开始。对时间敏感、与其他用例同时运行就不稳定的用例写入
`ALONE`，在其余用例结束后逐个运行。

<a id="gate-inputs"></a>
## 交付时的检查怎样拆分和复用

`test.py all` 手工运行时仍是一个后端的全部检查。`deliver.py submit` 把同样的内容拆成独立检查，一次交付中各跑一次：

| 检查 | 内容 |
| --- | --- |
| `target`、`legacy` | `test.py all --backend <后端> --own-checks`：构建、用例、执行审计和本端的二进制检查 |
| `legacy_mutation` | `test.py legacy-mutation`：改坏固定的 Legacy 代码，确认状态用例能发现 |
| `architecture` | `test.py architecture --own-checks`：结构、语法、GN 和负控，以及冻结文件的核对 |
| `baseline` | `run_architecture.py --replay-only`：在固定提交上回放已结束的迁移历史 |
| `technical` | `technical.py`：检查脚本和交付工具的自测 |
| `integrity` | 台账、清单、设备端静态检查和文档引用 |
| `both`、`mutation`、`admit` | 双端比较、本卡的错误改法和证据准入 |

每项检查读哪些文件写在 `scripts/gate_inputs.py`。这些文件、命令、工具版本和清单本身都没有变化时，沿用上次通过的结果，并打印
它是在哪个提交上、什么时候得到的。`target`、`legacy` 和 `legacy_mutation` 的 C++ 输入取自上次构建的 Ninja 依赖，间接包含的
头文件和仓库外的库也在内。失败、中断和手工运行的结果不会沿用。`both`、`mutation` 只在除记录之外的内容完全相同时沿用。

新增脚本、配置或目录时，把它加入 `gate_inputs.py` 中对应的 `AREAS`。没有归类的文件算作所有检查的输入。检查运行时会记录 Python
进程实际读取的文件，读到清单之外的文件时交付停止，并列出要补充的文件。

除 `changes` 外，检查运行候选中的脚本。候选改了脚本、规则、自测、配置、期望数据或测试框架时，送审事实列出这些文件，审核会话须用基线的
脚本或反例确认检查没有被改弱。只向源文件列表、`behavior_mutations.json` 或 `backend_capabilities.json` 追加内容不算。

`submit` 结束时打印各阶段的耗时：排队、编译、链接、用例、架构检查各部分、自测文件、每个变异、审核和重做轮数。同样的数据写入
回执的 `timings` 和 `checks`。

## 代码在哪里

| 位置 | 内容 |
| --- | --- |
| `cases/` | 普通 Legacy/跨后端业务测试 |
| `cases/shared/` | Legacy/Target 共用业务 Scenario |
| `cases/target/` | Target 对象图、机制和独有入口测试 |
| `cases/architecture/` | 架构与构建边界测试 |
| `cases/internal/` | 内部平台、协议、入口和生命周期专项 |
| `framework/sim_test.h` | 普通业务 Fixture |
| `framework/sim_protocol_test.h` | 可控请求、回包和状态协议 |
| `framework/internal/host/` | Host Fixture、Mock、Stub 和后端装配 |
| `config/backend_capabilities.json` | Scenario 与 Legacy/Target GTest 映射 |
| `cases/historical/` | 历史错误实现的接线，只供隔离回放，不进当前构建 |
| `config/historical_defects.json`、`config/behavior_mutations.json` | 已知缺陷和错误改法，证明测试能抓错 |
| `docs/evidence/` | 按阶段、SHA 和输入保留的证据摘要 |

新建 Target 专属测试 CPP 可放在 `cases/target/`。下一次 Host 构建自动更新
Target 测试源表。可移植业务序列从 `cases/shared/` 复用，两个后端保持独立
装配。参见 [M9 架构基础记录](../../../docs/reference_archive/milestones/AF2_M9_Developer_Handoff_Acceptance_Report.md)。

声明与 Legacy 一致前，先按[兼容测试的最短路径](../../../docs/SIM_Test_Engineering_Developer_Guide.md#behavior-guardrail)固定旧行为。

## Legacy / Target 双后端

统一入口的全量操作默认使用 Legacy。传入精确用例名时，CLI 尝试根据当前测试源码和 GN 目标识别后端，可用 `--backend` 或 `--target` 明确选择。Target 不支持的场景返回 BLOCKED。

```sh
TEST=telephony_core_service/services/multisim/test
python3 -B "$TEST/scripts/test.py" run --backend legacy
python3 -B "$TEST/scripts/test.py" run --backend target \
  --filter SIM028-LEGACY-C0-DUAL-PRIMARY0
python3 -B "$TEST/scripts/test.py" run --backend both \
  --filter SIM028-LEGACY-C0-DUAL-PRIMARY0
```

配置见 `config/test_backend.json`，支持矩阵见 `config/backend_capabilities.json`。两套实现独立构建/链接/进程：Legacy 完整业务使用 `sim_legacy_production_host`，Target 使用 `sim_target_production_host`。Target C0 已真实执行 `SimAssignmentService`、`SimAssignmentAggregate` 和 `PlanPrimarySwitch`；仍是 Host 组件闭环，不代表产品持久化、SA/IPC 或设备验收。详细审计、边界和迁移顺序见 [双后端架构](docs/Backend_Architecture.md)。

从 cases/sim_card_test.cpp 复制一条 `TEST_F`，只改准备、操作和断言：

```cpp
#include "sim_test.h"
using namespace SimGuard;
TEST_F(SimTest, MyPinCase)
{
    auto a = AddCard("A", CardKind::Usim, State::Ready);
    auto b = AddCard("B", CardKind::Usim, State::Locked, Lock::Pin);
    Start();
    EXPECT_EQ(UnlockPin(b, "1234").result, Unlock::Ok);
    ExpectCardState(a, State::Ready);
    ExpectCardState(b, State::Ready);
    ExpectStateNotification(b, State::Ready);
}
```

在既有文件追加测试只改一个函数。也可新建 cases/*.cpp；构建工具自动维护显式源表，并按业务 API 选择已有真实链接闭包，不需要改 GN、注册表或历史 Golden。

从仓库根运行（已准备的 Linux x86_64 / glibc / WSL 测试环境）：

```sh
TEST=telephony_core_service/services/multisim/test
python3 -B "$TEST/scripts/test.py" build
python3 -B "$TEST/scripts/test.py" list --backend target
python3 -B "$TEST/scripts/test.py" run --backend target \
  --filter AF2Primary.LiveDualSimSetPrimaryThroughLegacyEntry
python3 -B "$TEST/scripts/test.py" debug --backend target --debug-build \
  --filter AF2Primary.LiveDualSimSetPrimaryThroughLegacyEntry
python3 -B "$TEST/scripts/test.py" all --backend legacy --ci
```

构建需要 Clang/LLVM、GN/Ninja 和固定依赖。首次 `editor --backend both` 可接收 `--gtest-root`（也可用 `SIM_GTEST_ROOT`）、`--openssl-root` 和 `--runtime-root`。依赖要求见 [锁文件](framework/internal/host/configs/dependency_lock.json)。验证后的路径记录在构建输出的 `replacement.json`。默认输出为 `.host-out`，`--out` 和 `--output` 分别控制构建与报告目录。

在 VS Code Remote-WSL 打开仓库，首次运行 **Prepare Testing Panel**。打开测试 CPP，在 Testing 面板找到对应程序的用例，点击 Run 或 Debug Test。每个程序绑定自己的增量任务。添加用例后构建所属程序，再刷新 Testing 面板。使用 `@doc` 按当前 CPP 筛选。参见 [Host 使用说明](docs/Host_Usage.md#testing-面板源码定位和断点)。


常规 Primary 参考 cases/primary_test.cpp，同样只用 sim_test.h。精确阶段、迟到回包或错误恢复参考 cases/primary_protocol_test.cpp，额外用 sim_protocol_test.h 的 PrimaryProtocol；它只暴露请求事实与应答控制。TC-01～TC-16、入口证据边界和产品门禁见 [SetPrimarySlotId 系统测试设计](../../../docs/reference_archive/test_engineering/SetPrimarySlotId_系统测试用例设计说明书_v6.0.md)，本轮结果见 [专项证据](docs/evidence/set_primary_special_20261130/README.md)。卡状态竞态和生命周期参考 cases/lifecycle_test.cpp、cases/response_test.cpp，同样只用公开协议头的 StateProtocol。其他 internal 是平台、ABI/入口或对象图专项，普通业务测试不依赖其中头文件。cases/architecture 保留既有生产 testonly 可见性标签，不参与普通用例编写。

只读业务参考 cases/query_test.cpp，不要求双卡或 HIL。设备变更才按需检查资源、权限与安全恢复；缺能力是 BLOCKED/UNSUPPORTED。Host 与原生组件目标共用同一源清单，运行中服务的 SA/IPC 目标单独验证。原生调度使用 `test.py device --ohos-root <完整产品树>`，已有原生程序用 `--device-binary`；控制资源用私有 --resource-file。当前产品树/工具链/设备阻塞见验收记录。

每个运行目录保存 `result.json`、单例 XML、日志、退出码和计时。精确单例的默认开发报告保存 ELF 文件身份；`--full-evidence` 额外计算 ELF 和源码内容哈希。完整回归、双后端对比及 CI 保留完整内容证据。

已发布的业务结果对应固定候选 SHA
`c2480eb29b18ec8a214096f9ad120f80e2715a4d`：Legacy 152/152、Target
281/281、Both 24/24、12 个冻结 Scenario、Oracle 差异为 0。它们不自动证明
当前 HEAD 已重跑。参见
[唯一执行状态](../../../docs/SIM_Refactor_Execution_State.md)和
[正式证据](docs/evidence/af2_m9_architecture_ready_20261130/README.md)。

[完整依赖审计、前后对比、原始证据与设备限制](../../../docs/reference_archive/test_engineering/Full_Replacement.md)。

Testing 面板首次准备使用 `test.py editor`（VS Code 任务 `Prepare Testing Panel`）；源码定位及断点操作见[Host 使用说明](docs/Host_Usage.md#testing-面板源码定位和断点)。

CLI `debug` 默认批量验证断点。Target 按用例映射断点时可用 `--interactive` 进入 LLDB。VS Code 的
**SIM Target (step-through)** 按同一份用例索引加载生产断点。已执行的 CLI/GUI
验收及边界见[专项质量报告](docs/evidence/test_engineering/README.md)。

## 独立 Host SO

`sim_test_target_shared_host` 通过 `libtel_sim_service_host.so` 的私有工厂运行真实
Target 图。开发入口沿用 `test.py`，源码级 Target 和 Both/Oracle 可继续按原方式运行。

```sh
TEST=telephony_core_service/services/multisim/test
python3 -B "$TEST/scripts/test.py" list --target sim_test_target_shared_host
python3 -B "$TEST/scripts/test.py" run --target sim_test_target_shared_host
python3 -B "$TEST/scripts/test.py" debug --target sim_test_target_shared_host \
    --filter SimServiceSharedTestFixture.TwoCardDiscoveryAndRoleAssignment
```

选择 sanitizer profile、检查 ELF、增加用例及原生产品取证见
[跨 SO 开发指导](../../../docs/SIM_Test_Engineering_Developer_Guide.md#shared-host)。

默认角色空槽与占位账户的观察用例复用两个 CMI 替换 ELF。相关的初始化审计、
复跑命令和三项已授权规则见 [默认角色兼容性裁决](docs/Default_Role_Compatibility_Decision.md)。

## 在独立工作区开发

给每个工作区配置独立的 `--out`。在首次 build 时指定固定依赖，或用现有构建目录的 `replacement.json` 作为依赖配置。切换到 `--debug-build` 后在同一构建根的 `debug/` 使用 `-O0` 的 Developer 输出。 [固定依赖](framework/internal/host/configs/dependency_lock.json) · [首次构建配置](../../../docs/SIM_Test_Engineering_Developer_Guide.md#test-running)

以下命令假定 `SIM_HOST_DEPENDENCY_CONFIG` 已指向验证过的 `replacement.json`。

```sh
TEST=telephony_core_service/services/multisim/test
SIM_BUILD=$(mktemp -d /tmp/sim-feature-build.XXXXXXXX)
python3 -B "$TEST/scripts/test.py" build --backend both --out "$SIM_BUILD" \
  --dependency-config "$SIM_HOST_DEPENDENCY_CONFIG"
python3 -B "$TEST/scripts/test.py" run --backend both --out "$SIM_BUILD" --filter SIM028-LEGACY-C0-DUAL-PRIMARY0
python3 -B "$TEST/scripts/test.py" debug --backend target --debug-build --out "$SIM_BUILD"   --filter AF2ImsPreference.LegacyProviderContract --breakpoint 'OHOS::Telephony::MultiSim::SimModule::SaveImsSwitch'
python3 -B "$TEST/scripts/test.py" debug --backend legacy --out "$SIM_BUILD"   --filter RealSimPrimary.DefaultVoiceProviderAndNotificationContract   --breakpoint 'OHOS::Telephony::MultiSimController::SetDefaultVoiceSlotId'
python3 -B "$TEST/scripts/run_architecture.py" --with-gn --migration --output /tmp/sim-feature-arch
```

普通共用场景体放在 `cases/shared/`。只通过参数接收两端适配，保持一致的操作、输入和
业务断言。Target 专属测试直接放在 `cases/target/`，增量构建自动发现新 CPP。
新增 Target 生产 CPP 时更新所属逻辑 GN 目标，且在真实 Host 路径启用后更新
`sim_target_sources.gni`。逻辑预留源需在 Host 源图检查中说明用途。运行失败时先打开
该次 `result.json` 的单例记录，用其中的 GTest ID、XML 和日志定位具体断言。

VS Code Remote WSL 的人工验证顺序为打开当前 worktree，执行 Prepare Testing Panel，
用 `@doc` 定位测试，分别 Run 与 Debug 并确认生产断点命中。增加或修改用例后运行相应
增量任务，刷新 Testing 面板，核对新用例源码位置。Legacy C0 的人工确认和
Target Primary 的 GUI 实测记录见[Host 使用说明](docs/Host_Usage.md)。

Legacy 的全业务 Host 调试使用 Verify ELF 携带的 DWARF，入口使用普通构建配置；Target 可使用独立的 `--debug-build`。

<a id="host-lto"></a>
### 链接方式和 Host 缺少的产品函数

验收构建使用 `-O1 -g`，不带 LTO，改一个源文件只需重编该文件并链接一次。里程碑或发布前加 `--lto`，在构建根的 `lto/`
下用 full LTO 另建一份并跑两端全量，再与默认构建逐条比对：

```sh
python3 -B "$TEST/scripts/test.py" run --backend legacy --out "$SIM_BUILD"
python3 -B "$TEST/scripts/test.py" run --backend legacy --out "$SIM_BUILD" --lto
python3 -B "$TEST/scripts/compare_runs.py" --old <LTO 的 result.json> --new <默认构建的 result.json>
```

Legacy 源码引用了一些只有真实产品才实现的函数，如 Parcel、OS Account、TelProfileUtil 和 Registry。full LTO 会删掉这些没人
调用的引用，默认构建会保留，因此每个 Legacy 程序链接 `stubs/absent_product_functions.cpp` 中自己缺少的几组。用例一旦调用
其中的函数，程序立即中止，日志写出 `ABSENT_PRODUCT_FUNCTION` 和函数名。遇到时先确认用例是否走错了路径；确需该行为时，在 Host
中实现受控替身并删去对应条目，不要让条目返回默认值。链接报 `undefined reference` 时，用 `-Wl,--no-demangle` 取得链接名，
加入所属的组。Target 程序不允许链接这个文件。

<a id="document-references"></a>

## 文档引用检查

从仓库根运行：

```sh
python3 -B telephony_core_service/services/multisim/test/scripts/check_document_references.py
```

`test.py integrity`、`test.py technical` 和 `test.py all` 也运行此检查，并保存 `document-references.json`。
检查读取 Git 跟踪路径和工作区内容，无需访问网络。移动或新建文档时将路径加入 Git 索引后重新检查。
Markdown 链接相对于文档解析，以 `/` 开头时相对于仓库根解析。源码及配置中的明确路径按其目录约定解析。
检查涵盖常用标题锚点和显式 HTML 锚点，代码示例、外部网址及自然语言候选按实际上下文审阅。
固定 SHA 链接按历史引用记录。冻结豁免限于登记的历史基线文件和有依据的旧路径原文。
现行主设计、开发指导和新文件仍参与检查。
