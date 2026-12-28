# P3.1-T01 普通激活与 force 组件验证

## T1 源码边界

基线 015c6f892a80b091f4175c09e9c2fc51924b37be。沿当前部件源码核对 SIM-024 及 SIM-057 的两个激活钩子。

- `services/core/src/core_service_sim.cpp:1115` 在生命周期、系统应用、权限、Manager 和能力检查后写用户主卡偏好。内部初始化 `services/sim/src/multi_sim_controller.cpp:282` 按原 active 向 Controller 提交 force，跳过公共偏好和 Manager 通知。
- `services/sim/src/sim_manager.cpp:365` 在关闭、非法槽、空 Controller 时返回 LOCAL_PTR_NULL，成功且有 Monitor 才先通知账户再通知激活状态。见 `services/sim/src/multi_sim_monitor.cpp:800,907`。本 Host 链接没有 TelephonyStateRegistryClient::UpdateSimActiveState 实现，Legacy 测试直接调用 Controller。公共入口、Manager 通知和实际权限仅核对源码。
- Controller 第 1037 行先判断卡在位或 eSIM，再检查 Current 中的正 simId。eSIM 由 `services/sim/src/multi_sim_helper.cpp:302` 的 Feature、设备支持与 ATR 判断。第 991 行先设进度，等待主卡切换，每轮最多 4 秒，可被第 1429 行唤醒，超时也继续。第 1494 行主卡的特殊槽、直接 RIL、VSIM 拒绝、无卡和已在目标 modem 分支与协议切换分开。协议失败恢复参数并重试，成功才发主卡广播、设置数据槽，二者均结束切换。
- `services/sim/src/radio_protocol_controller.cpp:32,125,472,493` 注册协议及激活响应，弱 RIL 或事件缺失拒绝。按 ErrType 优先于 RadioResponseInfo 取值，缺载荷和超时不构成成功。Controller 第 1201 行等待后只接受 NONE，失败写故障事件，清进度并返回 RIL_CMD_FAIL。共享响应量可能被晚回唤醒，LD-20 要求 Target 只接受原请求。
- 普通路径写 Current 再写 Historical。第 971 行检查失败时停止，保留此前效果。第一次子状态钩子后清进度，第 952 行按 simId 写一次 IS_ACTIVE，空 Helper 返回 LOCAL_PTR_NULL，返回 -1 映射 DATABASE_WRITE_FAIL。成功后再改两视图，二次缺行保留写库效果。第二次子状态钩子后再复查主卡，最终调用 SetActiveSimFunc。force 成功只调用一次子状态钩子并清进度，随后仍有完成钩子。两处可选符号缺失均无操作。
- 卫星第 1056 行无 RIL、先库后缓存，越界进度另见 LD-23。STK 用户确认 `services/sim/src/stk_manager.cpp:63` 和映射 `services/sim/src/sim_manager.cpp:1608` 同属 EXT 资料索引，未进入普通激活链路。卫星、其他厂商行为和失败恢复由 P3.1-T02 跟进。

## 接入及产品门禁

按用户方案 2 限于 Account 组件。实际 `SimAssignmentService::AdmitActivationBeforeDevice` 仍拒绝，等待结束或超时都不赋予发令资格。成功测例使用受控租约，产品冲突策略、超限错误和交互仍开放。未接 `SimCardRuntime::SetOrdinarySimActive`、产品 Provider 的 `SimAccountStoreAdapter::WriteActiveProjection`、真实 EXT 或系统通知，未切写权，未做真机、端到端及产品验收。

启动占用必须由 Device 提供已确认且同代的设备身份、会话、组合和占用凭据，逐一与 Account 的已接纳活动订阅、绑定和版本核对。缺证、设备与缓存不一致或 force 改变设备未改缓存时保留隔离，凭原操作证据对账，禁止从缓存、槽数推容量或自动补写。接线时 Card 发令前按原步骤及会话持有命令租约和激活准入，提交前标记发送，确知未发取消，按效果结算。停用只在原占用凭据及非激活结论匹配时释放。未知、超时与 Stop 均不证明设备结束。实际容量、合法组合、跨槽串行与模块排空由 Card/Device 及产品集成验证。

## 可复查的 Host 记录

本节只记实现提交前的实测。T2 提交为 `a80c4d5a8774013d83fa4b1d051b3a7851bf33f7`。在基线工作树加入本次 Legacy 刻画后，运行 `test.py run --backend legacy --target sim_primary_slot_real_test --filter "AccountProviderHost.MigrationP31T01Activation*" --full-evidence`。两项单跑和合跑均通过，原始报告分别是 `t2/sim-ml8ptes9/result.json`、`t2/sim-saz52qh5/result.json` 和 `t2/sim-nzf3thqa/result.json`。持有 CHECK 回执期间已见激活进度，尚未发激活命令，解除后才发出。未以等待到期推断设备准入。

报告根目录为 `/home/wwz/coreService/coreService20261228/.sim-flow-runtime/reports/sim-reports-p3-1-t01/`。T3 在 T2 上增加本次实现和测试。原委托仍在逻辑专用文件，Host 直接驱动同一目录的 `ordinary_activation.cpp`。只在现有 topology_cases 追加该源文件并生成清单，无新依赖边。普通命令与 force 共享原始 Request、Step、Attempt 和发送时的 Card Session。设备端口必须跨槽串行，结束凭据须指向原步骤。Account 锁外调用外部端口，发令栈、在途回调和未结清写入均参加排空。

### 五行兼容性取样

使用槽 0 和订阅 1。R 记录设备请求的开关，W 记录 active 补丁值，二者之后紧接 Current、Historical 和进行中标志。E 后是结束时的这三项以及库值，横线表示历史行不存在。依次执行，沿用前一行产生的状态。两端均在被调用的端口采样，Legacy 不加载厂商库。

| 输入 | 原返回 | 轨迹 |
| --- | --- | --- |
| 无历史行时停用 | ARRAY_OUT_OF_BOUNDS | R01-1E0-01 |
| 恢复历史行后停用 | SUCCESS | R0011W0000E0000 |
| force 开启 | SUCCESS | R1001E0000 |
| 开启时 Provider 返回 -1 | DATABASE_WRITE_FAIL | R1001W1110E1100 |
| 停用时 RIL 失败 | RIL_CMD_FAIL | R0111E1100 |

### LD-32 与 LD-33 组件实测

P31T01-LD-32-01、P31T01-LD-33-01 采用版本 2026-12-20.1。下列拓展用例为 Target 组件断言。稀疏身份及未初始化占位值按既有裁决处理，不用未定义的旧端值作 Oracle。

- [LD-32/sparse] SparseIdentityAndHooks 在槽 0、17 对应的订阅 101、102 中只写 102 一次。Current 版本增加两次。force 后两视图版本、落库次数不变，只有一次子状态和完成钩子，无主卡复查与 Manager 通知。
- [LD-32/partial] ActivationEffects 实测首次缺行保留 Current，写库失败保留两视图。MissingStoreAfterProjection 实测空 Helper 在第一次钩子后报 LOCAL_PTR_NULL。SecondPassStaleHistory 实测写中历史版本变化时保留库和第二次 Current，拒绝覆盖后来值，未复查或通知。ProtectedHistoryDuringWrite 另证空重载无覆盖凭据时被保护，不能用它模拟历史行已消失。第二次真缺行仅据源码保留，未用越权删行构造。
- [LD-32/retry] StoreEndAndReentry 在进行中标志已清时重入，未重复发令或写库，错误步骤和订阅不能结清。LateAndForeignResults 与 DuplicateDelivery 实测未知、过期及并发回执不重复交付，原设备证据只释放原责任。ReplacementBeforeWrite 在发令后和第一次钩子中换卡，均未写入新卡。
- [LD-33/absent-id] SparseIdentityAndHooks 实测无卡返回 NO_SIM_CARD，有卡未读及 eSIM 未读均返回 ARGUMENT_INVALID，三次均无设备命令。IneligibleCommands 覆盖非法槽、误投卫星和设备确知未发。
- [LD-33/recovery] 同一槽恢复为正订阅 102 后可停用，先通知账户再通知 active，邻槽 101 的 Current 版本不变，Historical 保持激活。恢复前的请求不会自动重放。

RejectsConflict 逐次检查等待期间仍忙、超时后拒绝、真实 Assignment 拒绝和受控租约。InlineFailureAndDrain 证明原调用失败不能被设备已应用覆盖，发令栈退出前不可排空。RuntimeCapacityContract 在受控运行时端口用真实 SimActivationCapacityAdmission 和 SimResourceBarrier 观察未知占用转为已持有，force 无缓存或库补写。该测试只覆盖端口契约。

### 本次实现的原始验证

在部件目录运行 `python3 -B services/multisim/test/scripts/test.py run --backend target --sanitizer tsan --target sim_test_target_host --filter "MigrationP31T01.*" --incremental-build --full-evidence`，使用任务指定的磁盘构建目录、Host 依赖与 3 个作业。报告 `dev-tsan/sim-ztg5k_j3/result.json` 中 13 项全部通过，包含上述用例。被测源码以 T2 为基准，加入本报告前的暂存树为 `5bad06555360aab7a3e554abf22617915e41d9f5`，其中普通激活实现的 Git 对象为 `3a121b4c53dd96f2fdda613daafb1d6b76831d41`，Target 用例对象为 `b96e68a11f43ed08b75d807c5aedc65a77e03ace`。此轮为提交前开发验证。正式双端、变体、TSan、双后端全量和执行审计在干净的实现提交上重新运行，结果另登记到迁移变更记录。

T4 与验收由独立流程完成。共享变更只追加本任务 Legacy 用例、双端场景、两个负控及既有目标内的源码登记，复核时应逐项检查原断言及保护文件未被削弱。
