# MultiSIM 重构代码可读性与基础机制优化报告

日期 2026-12-15。输入基线为 `94f9d5f4b15225b7653022a43f04878899305b59`，开始时 HEAD、本地 main 和 origin/main 均为该提交，工作区干净。

## A. 最终结论

| 项 | 结果 |
| --- | --- |
| 里程碑 | **MULTISIM_CODE_MAINTAINABILITY_REFINEMENT_COMPLETE**（Linux Host 范围） |
| 完整验收候选 | `34e388a95a9869150f2fd1aedc554c69f6acc877`，是生产代码、测试、构建和门禁的最后一次变更。G 节全部项目在该提交上运行 |
| 最终交付 | 见 [H 节](#h-git-交付)。候选之后的提交只新增本报告和执行状态中的链接 |
| 范围 | 五组目录的 114 个生产 C++ 文件全部逐个审视，其中 96 个有改动。Legacy、Core、RIL、GN 构建文件、Golden、历史冻结证据和导出接口的声明均未修改 |
| 行为 | 生产行为保持不变。仅有的差异见 [A.1](#a1-已知的内部差异)，都不影响对外结果 |

本结论只覆盖 Linux Host。产品 SO、真实 Provider、RIL/HDI 和真机仍按原有产品门禁单独取证。

### A.1 已知的内部差异

以下差异在提交说明中写明，独立审查确认不影响生产结果：

- 发现匹配失败时，收尾动作移到释放提交锁之后执行。待处理条目在此期间仍标记为执行中，其他路径不会介入。
- 没有宿主端口时，三个 Manager 查询不再先取租约，直接返回 -1。
- 调用者检查返回错误类别而不是数值。宿主即使把"拒绝"映射成 0，请求也不会继续执行。
- Primary 的失败路径会清除已经结清的内部请求记录，原来部分路径会留下它。
- 只供组件测试使用的 `ExistingBranches` 范围里，拒绝和设备步骤失败的回调改为不持锁投递，与生产范围一致。

## B. Legacy 与 Target 的代码风格差异

对照范围为 `services/sim`、`services/core`、`services/tel_ril`、`frameworks/native`（只读）。

| 项目 | Legacy `services/sim` | Target 优化前 | Target 优化后 |
| --- | --- | --- | --- |
| 函数体最长行数（非空非注释） | 51 | 190 | 49 |
| 超过 50 行的函数 | 1 | 18 | 0 |
| 超过 120 列的行 | 64 | 465 | 0 |
| 写成一行的 `if`/`for`/`while` 体 | 7 | 491 | 0 |
| 中文源码注释行 | 10 | 125 | 0 |

已经消除的差异：

- 单行条件体、超长行、一行写完的函数体和不规则空行。
- 与类同名的成员，例如类 `SimResourceBarrier` 里的成员 `simResourceBarrier_`，实际存的是资源记录表。
- 一个函数承担准入、提交、回执、恢复四件事。Legacy 只有一个函数超过 50 行。
- 同一种检查在不同入口各写一遍，包括权限检查、租约申请和绑定逐字段比较。

保留的差异及原因：

| 差异 | 为什么保留 |
| --- | --- |
| 大量使用 `std::optional` | 区分"没有事实"与"值为 0 或 -1"。Legacy 用 -1 表示多种含义，这是重构要解决的问题 |
| 强类型身份（`SimSlotId`、`SimSubscriptionId`、`SimBindingRef`）而不是 `int32_t slotId` | 稀疏槽号和稀疏 simId 合法，槽号与账户号不能混用。编译器能挡住这种错误 |
| 请求、步骤、尝试三级票据 | Legacy 同步等待 Modem。Target 异步执行，同一请求还会自动重试，迟到回执必须能对上原来那一次 |
| 锁外调用 Provider、RIL 和通知，再重新核对 | Legacy 用 ffrt 锁加事件循环串行化。Target 不依赖宿主线程模型 |
| 不打印 `TELEPHONY_LOG` | Target 不依赖平台日志库，日志由宿主适配层输出 |
| `sim` 前缀和 `SCREAMING_CASE` 常量 | 现行编码规范的强制要求 |

## C. 四项优化成果

### C.1 总体数据

| 指标 | 优化前 | 仅拆行和折行后 | 优化后 |
| --- | --- | --- | --- |
| 生产文件 | 114 | 114 | 114 |
| 代码行 | 12837 | 14488 | 14189 |
| 有效注释行 | 4553 | 4484 | 4803 |
| 函数 | 772 | 772 | 911 |
| 类、结构体和枚举 | 390 | 390 | 391 |
| 超过 50 行的函数 | 18 | 26 | 0 |
| 最长函数 | 190 | 223 | 49 |
| 缩进四层及以上的控制语句 | 37 | 44 | 1 |

代码行增加来自拆开单行语句。扣除这一项后，实现部分净减约 300 行。函数增加 139 个，主要是把长流程拆成有名字的步骤，这是为可读性付出的代价。

### C.2 源码注释

- 为主要机制补写"为什么存在、谁调用、何时结束"的说明：绑定与会话身份、请求票据、资源屏障、容量准入、角色协议、账户重载、Stop/Drain、独立 SO 边界。
- 复杂函数内写明步骤顺序的原因，删除复述函数名、内部代号和历史过程的注释。
- 纯注释提交 `da9331a61` 涉及 69 个文件，C++ Token 序列全部相等。
- 独立审查对照代码核对注释，指出的错误陈述全部更正，其中最重要的是 `MarkSent` 的调用时机和 `Rejected` 的含义。只有一条建议没有采纳：在源码注释里引用决策编号，因为编码规范不允许用内部编号代替说明。

### C.3 命名

- 17 个文件的成员按所存内容改名，纯重命名经符号映射验证（`8d3579697`）。
- 没有改公开 API、SO 接口和 GTest ID，也没有统计重命名数量作为成果。

### C.4 代码风格与实现

- 绑定、会话、卡应用和资源键改为按值比较，删除约 20 处手写的逐字段比较。
- 主要流程改为"入口函数只列步骤，步骤各有名字"。账户重载、Primary 切换、Radio 回执、参数写入、默认角色和创建模块都按此整理。
- 重载结果中七个并列布尔值改为身份标志加一个列掩码，账户字段的合并规则只写一次。

### C.5 基础机制

见 [F 节](#f-基础机制审视结论)。

## D. 五组模块

| 模块 | 主要问题 | 处理结果 | 最长函数 |
| --- | --- | --- | --- |
| Account | `AcceptReload` 190 行，六个字段各写一套比较、保护和计数 | 一个列掩码贯穿比较、保护、合并和计数。发现、元数据和重载拆成命名步骤。4 万组随机调用前后结果一致 | 190 → 44 |
| Role Assignment | Primary 切换的查找和释放逻辑重复；参数写入、默认角色和超时各有长函数 | 一次查找、一次释放；写入、公布、恢复、对账分开。角色协议 8 万组随机调用前后一致 | 94 → 47 |
| Card | 命令的登记、发送、结算、投递交织；PIN、EF、号码各有一份会话比较 | 统一为登记、发送、结算、投递四步，删除一个三值枚举。审查者用 5500 组随机序列比对，轨迹逐字节一致 | 55 → 49 |
| Device | `AcceptDeviceResultLocked` 187 行，普通回执和迟到回执各写一遍；资源记录存有重复和只写不读的字段 | 两类回执共用一个投递列表；资源记录只保留状态、租约和是否已发送。屏障 6 万组随机调用前后一致 | 187 → 43 |
| Infrastructure | 多个模块入口重复准入和错误映射；请求存储用四张同键表；关闭观察函数 91 行 | 四个具名准入函数；四张表合为一条记录；关闭流程分为封口、Owner 封口、观察三步 | 91 → 45 |

三类业务入口经审查者以新开发人员视角复核：查询类和同步写入类可以直接照着写，异步操作类在更正路由顺序的说明后也可以。[开发指导的准入方式一节](../../../../../../docs/SIM_Development_Guide.md#module-admission)列出每类方法用哪个准入函数。

## E. 典型案例

### E.1 注释：资源屏障为什么存在

优化前只说明它拥有什么：

```cpp
 * Device owns the physical lease facts; Card and Radio execution adapters
 * borrow this barrier and acquire the complete key set before external submission.
```

优化后先说明原因和使用顺序：

```cpp
 * The return of a RIL submission only says that the request was queued, and a caller can stop waiting while the modem
 * still executes the command. Handing the channel or radio domain to the next command at that moment would run two
 * commands on the same hardware. The barrier therefore frees a resource only on evidence about the device itself.
 *
 * One command uses it in this order:
 * 1. Acquire reserves every resource of the command, or none of them.
 * 2. MarkSent is called when the platform call has returned without proof that nothing was sent. ...
```

- **帮助**：开发人员知道为什么"调用返回"不等于"可以释放"，以及四个方法的调用顺序。
- **语义未变**：只改注释，Token 序列相等。初稿把第 2 步写成"发送之前调用"，独立审查对照两处调用点后更正。

### E.2 命名：成员不再与类同名

| 位置 | 优化前 | 优化后 | 实际内容 |
| --- | --- | --- | --- |
| `SimResourceBarrier` | `simResourceBarrier_` | `simRecordsByResource_` | 资源键到记录的表 |
| `SimResourceRadioRuntime` | `simResourceBarrier_` | `simPrimaryResources_` | 一组资源键 |
| `SimResourceRadioRuntime` | `simRadioResourceBarrier_` | `simResourceBarrier_` | 真正的屏障引用 |
| `SimSessionRegistry` | `simSessionRegistry_` | `simSessionsByApplication_` | 卡应用到会话的表 |

- **帮助**：同一个名字 `simResourceBarrier_` 原来在两个类里指两种东西，都不是屏障。
- **验证**：除标识符外 Token 相同，且新旧名字一一对应；全量用例通过。

### E.3 代码表达：入口只剩准入和委托

优化前，八个入口各写一遍：

```cpp
if (!simModulePorts_.simPrimaryHost_) {
    return -1;
}
const auto call = AdmitModuleCall(SimModuleCallAdmission::NEW_REQUEST);
if (!call) {
    return simModulePorts_.simPrimaryHost_->PrimaryError(SimLegacyPrimaryError::Unavailable);
}
return SimLegacyFacade::QueryImsSwitch(...);
```

优化后：

```cpp
const auto call = AdmitLegacyEntry();
if (!call) {
    return LegacyEntryUnavailable();
}
return SimLegacyFacade::QueryImsSwitch(...);
```

- **帮助**：新增入口时不必记住先判端口再取租约，也不会漏掉 -1 的特殊返回。
- **验证**：Both/Oracle 比对 Legacy 与 Target 的返回值和错误顺序，模块用例和替换用例从真实入口调用。

### E.4 基础机制：请求存储的四张表合为一条记录

优化前，一次认领要查三处：

```cpp
std::map<uint64_t, SimRuntimeOperation> simRuntimeOperationStore_;
std::map<uint64_t, bool> simStepConsumed_;
std::map<uint64_t, bool> simCompletionClaimed_;
std::map<uint64_t, SimEffectKnowledge> simLateEffects_;

if (request.simEpoch_ != simRuntimeEpoch_ || request.simOwner_ != simRuntimeOwner_) { return false; }
const auto found = simRuntimeOperationStore_.find(request.simValue_);
if (found == simRuntimeOperationStore_.end() || found->second.simTerminal_ == SimTerminalState::Open ||
    simCompletionClaimed_[request.simValue_]) { return false; }
simCompletionClaimed_[request.simValue_] = true;
return true;
```

优化后：

```cpp
auto *record = FindRecord(request);
return record && record->simOperation_.simTerminal_ != SimTerminalState::Open &&
    !std::exchange(record->simCompletionClaimed_, true);
```

- **帮助**：一个请求的全部事实在一处，删除请求时不会漏删某张表。身份检查集中在 `FindRecord`。
- **验证**：审查者用 500 万次随机调用比对新旧实现，结果一致。

### E.5 基础机制：资源记录去掉重复状态

```cpp
// 优化前                                           // 优化后
SimResourceState simState_;                         SimResourceState simState_;
uint64_t simFence_;             // 与租约重复       std::shared_ptr<const SimResourceLease> simLease_;
std::shared_ptr<const SimResourceLease> simLease_;  bool simSent_;
SimEffectKnowledge simEffect_;  // 只写不读
bool simSent_;
```

- **帮助**：不必再弄清两个 fence 哪个有效，`Quarantine` 和 `Release` 也少一个没有作用的参数。
- **语义未变**：先查明 `simEffect_` 没有任何读取点，再删除。释放条件、隔离和容量规则不变。
- **验证**：6 万组、每组 150 步的随机比对完全一致；故意注入的 5 个错误全部被检出。

### E.6 反例：一次被审查拦下的简化

整理入口时，排队任务里看似多余的一行 `const auto executing = std::move(lifetime);` 被删除。捕获是 `const`，所以这行实际是拷贝，它让运行中的任务自己持有调用租约。删掉后，如果宿主在任务执行期间清空队列，租约会提前归还，Drain 可能在任务仍使用模块时报告完成。

- **发现**：现有假宿主都先把闭包移出队列再执行，所以全部用例通过。独立审查用真实模块复现了问题。
- **处理**：`f283c0af1` 恢复这份拷贝，写明原因，并新增 `AF2ShowNumber.RunningTaskKeepsItsCallWhenTheHostDropsTheClosure`。该用例在修复前失败，修复后通过。
- **启示**：原代码没有解释这一行，才会被误删。现在注释说明了它保护什么。

## F. 基础机制审视结论

消费者、所有权、线程和错误顺序逐个核对后才动公共机制。仓库内没有可替代的公共库：Legacy 的 `TelLifecycle` 管理调用租约和停止顺序，不处理请求身份、效果未知和设备结束；Target 生产代码只依赖标准库。

### F.1 已简化

| 机制 | 解决的问题 | 简化内容 |
| --- | --- | --- |
| Request/Completion 存储 | 迟到或重复回执只能结清原请求，一个请求只回答一次 | 四张表合为一条记录，身份检查只写一处 |
| Account Registry 重载 | 慢速读回不能覆盖加载期间的新写入 | 一个列掩码替代逐字段布尔值和六套分支 |
| 存储镜像保护 | 异步读回的镜像可能早于内存值 | 账户表和角色投影各有一个 `Protection`，合为 `SimStoreImageFloor` |
| 角色写集准入 | 同一角色同时只有一个请求写入 | 删除只有测试使用的第二个准入入口和重复的重载方法 |
| ResourceBarrier | 设备结束前不把硬件交给下一个命令 | 删除重复的 fence 和只写不读的效果字段 |
| Radio Runtime | 一次切换对应多个 Modem 回执 | 普通与迟到回执共用一条投递路径 |
| 卡命令传输 | 回执可能早于提交返回 | 登记、发送、结算、投递四步，删除一个三值枚举 |
| Compatibility | 保持 Legacy 的检查顺序和错误码 | 各入口重复的调用者检查合为 `CheckCaller` 和 `CheckCallbackEntry` |
| Module 准入与关闭 | Stop 后旧回执仍要能进入 | 四个具名准入函数；`ObserveClose` 拆为封口和观察 |

### F.2 审查后保留

| 机制 | 为什么不能再简化 |
| --- | --- |
| Binding Index 与 Session Registry 分开 | 绑定说明槽上是哪个账户，会话说明是哪一次插卡。换卡时两者变化的时刻不同，合并会让旧回执写入新账户 |
| 请求、步骤、尝试三级身份 | Primary 重试会复用同一请求。少一级就无法区分上一轮的迟到回执 |
| 写入回执（receipt） | 参数写入结果未知时，角色不能释放。回执是唯一能结清它的依据 |
| 容量准入与资源屏障共用一个 Owner | 容量检查和占用必须在同一把锁内完成，否则并发激活会超限 |
| 独立 SO 的逐方法转发 | 只有一行，没有业务。它隔离两侧的类型和析构，合并会让 Core 依赖内部对象 |
| `role_assignment/legacy_entry.h` 的三个转发函数 | 让兼容层不依赖 Owner 的完整类定义 |
| Store Adapter 与 Owner 分开 | Provider 格式和业务规则各自变化，测试也靠它替换存储 |
| 为激活迁移预留的端口 | 任务卡已登记消费者。注释已注明"尚未实现" |

### F.3 业务开发的使用成本

新增查询或同步写入只需要：在 Owner 加方法，在 `SimLegacyFacade` 加检查，在 `SimModule` 加一次准入和委托。不需要改请求存储、屏障或关闭流程。异步设备操作还需要选择资源键并处理回执，步骤见[业务入口模板](../../../../../../docs/SIM_Development_Guide.md#business-entry)。

## G. 工程验收

全部在 `34e388a95a9869150f2fd1aedc554c69f6acc877` 上执行，从 Git 根运行。`TEST` 表示 `telephony_core_service/services/multisim/test/scripts/test.py`。

| 项目 | 命令（省略 `python3 -B TEST` 和 `--output`） | 结果 |
| --- | --- | --- |
| Legacy Admission | `all --backend legacy --ci` | PASS，187/187 |
| Target 全量 | `all --backend target` | PASS，354/354（Host 317、独立 SO 6、真实 Core/CMI 替换 31） |
| 独立 SO 完整证据 | `run --backend target --target sim_test_target_shared_host --full-evidence` | PASS，6/6 |
| Both/Oracle | `all --backend both --compare-with-oracle` | PASS，535/535，`oracle_differences` 为空 |
| ASan/LSan，SO 与替换 | `all --backend target --target sim_test_target_shared_host sim_test_replacement_target_host --sanitizer asan` | PASS，37/37，无报告 |
| ASan/LSan，Host | `run --backend target --target sim_test_target_host --sanitizer asan` | PASS，317/317，无报告 |
| TSan，SO 与替换 | 同上，`--sanitizer tsan` | PASS，37/37，无报告 |
| TSan，Host | 同上，`--sanitizer tsan` | PASS，317/317，无报告 |
| Mutation | `mutation` | PASS |
| 架构、GN、ELF、编码规范与命名 | `architecture` | PASS |
| 完整性与文档引用 | `integrity` | PASS |
| Technical | `technical` | PASS |

与基线 `94f9d5f4b` 上的同一组命令相比，没有用例减少；Target 和 Both 各多出 1 个，是新增的租约回归用例。多卡演进、稀疏槽、会话换代、迟到回执、容量准入和跨 SO 所有权的用例包含在 Target 全量和 sanitizer 运行中。

能力自检目录里有两个子用例标为 `BLOCKED` 和 `UNSUPPORTED`。它们验证测试框架能识别缺少的服务，属于预期结果，基线中相同。

另外完成的核对：

- **纯注释与纯格式提交**：`da9331a61`、`4ea1e8575`、`00e107d10`、`3f0cf9368`、`34e388a95` 的 C++ Token 序列与各自父提交相等。
- **随机差分比对**：新旧实现在相同随机序列下结果一致。

  | 对象 | 规模 | 注入错误的检出 |
  | --- | --- | --- |
  | 账户表 | 4 万组 × 120 步；审查者另跑 10 万组 | 5/5；审查者 4/4 |
  | 资源屏障 | 6 万组 × 150 步 | 5/5 |
  | 角色协议 | 8 万组 × 200 步 | 5/5 |
  | 请求存储 | 500 万次调用（审查者） | 未单独注入 |
  | 卡模块 | 5500 组 × 150 步（审查者，ASan/UBSan） | 4/5，未检出的一处经阅读判定与原实现等价 |

  卡模块的少数拒绝分支没有被随机序列触及，只做了逐行比对。
- **测试强度**：断言没有删除或放宽。一个用例因测试专用入口被删除，改走生产入口，期望值由 -1 变为 `StoreFailed`，并多核对了回答顺序。新增 1 个用例。

没有验证的范围：

- 原生 OpenHarmony SO、产品 ABI/CFI、真实 Provider、RIL/HDI 和真机。
- VS Code 图形界面的测试面板和调试。
- 中间提交单独检出时的完整验收。其中 `bfa6d5877` 到 `705b81e33` 这五个提交含有一个缺少 `inline` 的头文件常量，单独运行架构门禁会失败（在 `f993b582d` 上实测），由 `c09e9d0a2` 修复。

## H. Git 交付

推送目标为 `origin/main`，快进推送，未改写远端历史。

| 提交 | 内容 |
| --- | --- |
| `da9331a61b873f9598c37c77e41a0be199120ee3` | docs(multisim): explain the mechanisms in the production C++ comments |
| `4ea1e85753a8017bbeb8503c22dbe34ebf5c64e9` | style(multisim): split one-line conditions and wrap lines over 120 columns |
| `00e107d10e4e1b73522b397910a767d5ab698755` | style(multisim): put the bodies of wrapped conditions on their own lines |
| `8d357969718792706f8c84612d7b64aa37aeeba3` | refactor(multisim): name members after what they hold |
| `3a5d70051adca85c6c4dff708c640bfc13b17484` | refactor(multisim): keep one record per original request |
| `1fe1e4c0be473c05f2fc31f7fc5717508f020e5f` | refactor(multisim): compare bindings and card applications as values |
| `818e578d8b5ef4f30e25bd25f6b1036a5f3115a9` | refactor(multisim): give the Primary switch one lookup, one release and named steps |
| `a5df901748bc6698a37ffa7517a1f7c1c4c497f0` | refactor(multisim): split the parameter and default role sequences into steps |
| `77be8ff6e5b02a442d82b70b1df546a0041aee2d` | refactor(multisim): follow one Radio command from admission to its last result |
| `bfa6d5877c1a2bce7b5b228d9fd7f049812754da` | refactor(multisim): merge account fields through one column mask |
| `a9d1e46a8dc3c7d3548b07da07047b123cb615e6` | refactor(multisim): name the steps of discovery, metadata writes and reloads |
| `bfba42c370d532bce5b5acf3b486ca3cd8910b69` | refactor(multisim): let a card command read as register, send, settle, deliver |
| `f993b582de9437a7c508f2674895af79b57f43e7` | refactor(multisim): keep one lease record and no unread state in the barrier |
| `705b81e33a3c8e26302279002173f03cce318196` | refactor(multisim): share one store image rule and one transition admission |
| `c09e9d0a26fe45b09e24bfd3674b15fceedcf725` | fix(multisim): define the reload column count as an inline constant |
| `255a879b3afdda49dd7642750759abfa8f6c0c8b` | refactor(multisim): admit and refuse legacy calls in one place |
| `cd77622e1193a7aa659e54c321acac8ef598b34a` | refactor(multisim): close the Primary gates and create the module in named steps |
| `3f0cf93680401ec7ce77fa6d0fca8e98f7e6bb5f` | style(multisim): separate function definitions by exactly one blank line |
| `764e52529b571862020c60181de3649b174236fa` | refactor(multisim): delete functions that nothing calls, describe call admission |
| `f283c0af13b6e6d36f04ae8610187aed8a87e288` | fix(multisim): keep a queued call open while its task runs |
| `021c1398f04a5e38c36f611412046ac95710f47d` | refactor(multisim): split the last long functions after independent review |
| `34e388a95a9869150f2fd1aedc554c69f6acc877` | docs(multisim): correct the comments that independent review found wrong |

以下提交说明写得不够完整，以本节为准：

- `1fe1e4c0b` 只提到一处比较原来漏了槽位，实际有多处。
- `77be8ff6e` 写删除两个不可达分支，实际是三个。
- `818e578d8` 没有写明 `ExistingBranches` 的加锁差异，`021c1398f` 的说明已补记。
- `cd77622e1` 称已没有超过 50 行的函数，当时的统计漏计了单独成行的花括号。剩余四个在 `021c1398f` 拆分。

## I. 遗留问题

只列需要架构负责人或业务负责人决定的事项，都不阻塞本专项。

| 事项 | 现状 | 建议 |
| --- | --- | --- |
| `SimCardRuntime` 职责拆分 | 仍同时持有会话、加载和 Radio 引用。结构门禁和任务 JSON 固定了它 | 随 Card 迁移任务处理 |
| `SimPrimarySwitchScope::ExistingBranches` | 只有组件测试使用，却是构造函数默认值 | 确认组件测试是否可以改用生产范围，之后删除 |
| `SimAccountRegistry::AcceptImsPreference` | 没有生产调用方，任务 JSON 仍引用 | 由 IMS 任务负责人决定接入或删除 |
| 任务 JSON 的 `target_reverse` 清单 | 是固定在旧提交的静态快照，仍列出本次删除或改名的函数 | 下次重新生成任务分析时刷新 |
