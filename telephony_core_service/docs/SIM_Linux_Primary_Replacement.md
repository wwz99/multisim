# Linux Host Primary 替换

真实入口实施基线为 `783f35a1aadf148605375e72f528c8ef52a21c15`。
收口轮开始时，本地 HEAD、main、origin/main 和 GitHub 的 `refs/heads/main`
均为 `f4bc7109122d2de95eb86a6f8a5d7cb3438e328e`。两个替换可执行文件各自装配一个 SIM 图。
里程碑 `MULTISIM_LINUX_PRIMARY_REPLACEMENT_READY` 以双端真实入口、顺序 Oracle、工程门禁和最终 SHA 为准。

## 调用链与职责

两端都执行 [CoreServiceSim::SetPrimarySlotId](../services/core/src/core_service_sim.cpp#L516)。
Core 依次检查系统应用、权限、Manager、能力、卡在位和激活，然后写用户偏好并调用 Manager。
Legacy 进入 [SimManager](../services/sim/src/sim_manager.cpp#L469) 和
[MultiSimController](../services/sim/src/multi_sim_controller.cpp#L1494)。
Target Host 分别将 Core 和 CMI 的 Manager 入口适配到同一个 SO 对象图，
不改 Core、CMI 或 `ISimManager`。两条来源通过
[SO 的私有接口](../services/multisim/infrastructure/assembly/exports/sim_service_module.h)，
经唯一的 `CreateSimServiceModule → CreateCoreSimModule` 创建同一个 `SimModule`。
系统入口经实际 `CoreManagerInner::SetPrimarySlotId` 传递原来的 `isUserSet` 值。

| Legacy 业务责任 | Target 对应位置 | 基线及本轮变化 |
| --- | --- | --- |
| 权限、能力和用户偏好 | 原 Core | 复用现有生产对象和相同的前置校验 |
| 卡在位和激活 | Card Observation、Topology 和 Account 视图 | Manager 在 SO 内分别查询 Card 会话和当前 Account 激活；槽目录只界定合法位置 |
| 当前 Primary 目标 | `SimPrimaryTopologyPort` | 继续携带当前 Binding 修订与 ICCID，提交时由 Owner 复核 |
| 分支计划和角色写集 | `PlanPrimarySwitch`、Assignment Service 和 Aggregate | 复用 C0、B、C1 分支与 Primary/Data 写集 |
| RIL 请求与回执 | `SimResourceRadioRuntime`、ResourceBarrier、RuntimeOperationStore | 复用原票、阶段、成员、Owner 调度和排空责任 |
| 参数与广播 | Assignment Store 和输出端口、Legacy Completion | Manager 路径传递原偏好写权，Primary 联动 Data 后继续发原 Data 行为事件及成功后的账户通知 |
| 扩展卡槽和厂商调度 | 既有设备和产品边界 | 产品待验，Linux 成功场景使用双物理槽 |

| 写入 | Legacy | Target |
| --- | --- | --- |
| `persist.telephony.userPreferPrimarySlot` | Core 在所有校验通过后写一次 `true`，已返回的参数错误不阻止 Manager 调用；Manager 入口本身不写 | 同一个 Core 持有写权。可信 Manager 路径为 `CALLER_OWNED`，系统操作不写该参数；已有独立权限门面仍持有原偏好写入契约 |
| Primary 槽和 ICCID | C0 立即保存；B 成功回执后保存；C1 CHECK 前保存，失败按旧值恢复 | 原 Assignment Owner 经 Store adapter 投影槽和 ICCID；继续使用 Legacy SHA-256 大写十六进制 |
| 默认 Data | Primary 成功路径中主卡广播后写入，随后发送 Data 广播及行为事件 | 同一 Assignment 写集和输出端口；原成功条件下账户变化通知先于 API 返回 |

C0 已在主 modem 的路径没有切换命令。相同 Primary 身份和槽的重复请求抑制主卡广播，
仍执行参数、Data 广播、行为上报和 Manager 账户通知。B 的设备失败返回旧错误，
不提交 Primary/Data；B 状态广播携带用户标志。C1 的 CHECK 使用旧能力，UPDATE
通过通知回执关联，COMPLETE 携带原协议轮标识。C1 状态广播的用户标志是 `false`。
C1 同步返回前 Legacy 还发起卡状态回取和缓存刷新。实际驱动这段刷新和后续账户变化，
以及厂商 `SendSimChgTypeInfo`，需要分别验证。Legacy 共同用例观察到三个
`GetSimStatus` 请求及双卡的电话簿 EF 查询。Target 的现有 `EndLegacySenseSwitch`
端口完成了 Radio 收尾，Linux 共同用例尚未证明等价的 Card/Account 刷新。

## 真实入口实施轮证据

共同用例位于 [PrimaryReplacement](../services/multisim/test/cases/target/replacement/primary_replacement_test.cpp)，
通过现有替换工程编译至两个独立进程。C0 校验重复调用、Preference 写失败及非法位置。
B 比较失败与成功回执的持久化和通知顺序。C1 记录六条有序命令及回执。独立空槽场景
检验已配置但没有卡的物理槽。共同顺序契约取自 Legacy 真实入口的 XML，见
[Primary Oracle](../services/multisim/test/cases/data/primary_replacement_contract.json)。
冻结的 SIM028 用例、断言和 Golden 继续保留。

四个共同场景各自在 Legacy 和 Target 通过，Oracle 对写参数、主卡/默认 Data
投影、六条 C1 切换命令及回执、业务通知和返回值的有序比较为零差异。
C1 对照还确认，旧参数快照必须先读 ICCID 再读槽位。对照范围包括 Primary 切换，
Legacy C1 收尾发出的 Card/Account 刷新单独保留为待验证项。
全量回归还复现了既有 `HostLifecycleConcurrentStopCannotDrainBeforeSeals` 测试的不确定性。
用例现在保持 Owner 队列关闭直至第一次 Stop 返回，原 GTest ID、观察值和断言均保留。
全量模式把 Legacy 子报告交给历史迁移比较器，Both/Oracle 继续使用两个后端的报告。
两个进程可使用相同 GTest ID，历史迁移比较器仍检查 Legacy 子报告中的重复 ID。

<a id="primary-concurrent-admission"></a>

## 自动 C1 与用户 B 的并发裁决

Legacy 自动校正由 `CheckIfNeedSwitchMainSlotId` 启动。在测试覆盖的
未就绪卡和非主 modem 条件下，校正任务经 CMI 传递 `isUserSet=false`。
专用能力存在且卡已就绪时，Legacy 也能让自动入口传递 `true`。以下 Legacy 交错证据
限定在自动流程已经发出 CHECK 的普通协议。用户仍走真实 Core 入口，校验通过后立即写偏好。
[自动校正分支](../services/sim/src/multi_sim_controller.cpp#L1118) ·
[Core 写偏好](../services/core/src/core_service_sim.cpp#L516)

Legacy B 不检查普通协议的 `isCommunicating_`。B 等待
`setPrimarySlotToRilCv_`，C1 等待 `radioProtocolCv_`。
两条路径共用 Primary、Data、ICCID 和阶段完成状态。C1 在 CHECK 前保存旧参数并预写新值，
失败时恢复快照；成功时发主卡通知和写 Data。B 成功后写入自己的 Primary、ICCID 和 Data。
两条路径各自发布完成事件。C1 回执有协议轮标识；B 的 Legacy 回调只向当前专用等待状态
交付布尔结果。源码给出了各自的分支和写入顺序，缺少针对这两次请求的共同提交顺序或失败回滚归属。
[Legacy 接纳及回滚](../services/sim/src/multi_sim_controller.cpp#L1494) ·
[专用等待与回执](../services/sim/src/multi_sim_controller.cpp#L2106) ·
[普通协议等待](../services/sim/src/radio_protocol_controller.cpp#L104)

Legacy 追溯用例 `LegacyPrimaryOverlap.DeviceReplyOrderThroughActualManagers` 从真实
CMI 发起 `isUserSet=false` 请求，并从另一个调用线程通过真实 Core 发起用户 B。
RIL 替身扣留两个 CHECK 成员和原 B 回执，测试按明确顺序投递，记录具名 XML 观察。
使用 `RadioProtocolController::SetRadioProtocol`、`MultiSimController::SetPrimarySlotToRil`
及 `SetPrimarySlotIdDone` 断点可以检查交错。

在观察中，自动 C1 请求槽 1，用户 B 请求槽 0。两条路径均发出实际 RIL 命令，
偏好只由 Core 写一次。

| 原设备回执顺序 | Legacy 观察 |
| --- | --- |
| C1 完成后 B 成功 | 两个调用返回成功，最后 Primary、ICCID 对应槽和 Data 都是 0。 |
| B 成功后 C1 完成 | 两个调用返回成功，Primary 和 ICCID 对应槽 0，C1 随后把 Data 改到 1。原 B 结果在两次调用结束后重投，无新增业务效果。 |
| C1 完成后 B 失败 | C1 成功，B 返回 `TELEPHONY_ERR_LOCAL_PTR_NULL`，Primary、ICCID 对应槽和 Data 都是 1。 |
| B 成功后 C1 UPDATE 失败 | C1 用原快照恢复 Primary 和 ICCID，返回 `TELEPHONY_ERR_LOCAL_PTR_NULL`。Legacy 原定时重试再次运行 C1，成功后把 Primary 和 Data 都设为 1。 |

两个回执顺序产生了不同投影。设备回执和回滚资格必须分别定义，尤其是 C1 失败后的原快照
是否还能覆盖 B。观察只用于确定裁决边界，保留在 Legacy 追溯结果中。

**裁决（2026-12-13）：手动切换优先，已发令的无线操作不抢占。**
采用有限等待后执行的方案：同一资源域内，自动请求尚未发令时先执行已就绪的手动请求；
自动 C1 已发出 CHECK 时，不以冲突为由立即拒绝有效的手动请求，也不并发发送两套无线命令。

- **接纳与等待**：用户仍通过真实 Core 入口，按现有规则记录偏好，重试接纳不得重复写偏好。
  区分真实手动入口与后台发起者；Legacy 的部分自动路径也会传入 `isUserSet=true`，
  不能仅凭该值判断调度优先级。
- **资源与写权**：自动 C1 保留原票和本轮提交或回滚责任，确认设备结束并释放资源后，
  在新的自动请求或旧自动重试之前优先处理待处理手动请求。重新校验卡在位、激活状态和
  原请求对应的 Binding；校验通过且获得新票后，才执行手动切换并处理本轮提交或回滚。
  手动切换提交后，旧自动请求的迟到／重复回执、回滚及重试不得覆盖它。
- **失败与终态**：等待必须有上限。超时、卡移除、Binding 换代或服务停止时，
  原待处理手动请求不得再发令，并且只返回一次明确的非成功结果。
  具体等待上限及公开返回码映射在实现前按接口契约确认，本裁决不修改公共接口或错误码定义。

**验收要求**：由真实 Core 入口发起手动切换，用可控无线替身覆盖发令前排序、
自动 CHECK 在途后成功或失败、晚到／重复回执和旧重试，以及等待超时、拔卡、Binding 换代
和 Stop/Drain。分别核对偏好只写一次、无线命令顺序、终态返回值、Primary/Data/ICCID
与通知顺序；验证不并发发令、不误发给新绑定，也不在设备确认结束前释放资源。
Legacy 的交错观察继续保留为历史证据，不改现有 Golden，不追加 Oracle 豁免。

**Target Host 实现**：Core 手动入口与 CMI 自动入口连接同一对象图，但各自显式传递来源。
等待上限沿用普通协议的 60 秒预算，范围仅为接纳，不包含被接纳后的设备执行；
到期或停止映射现有 unavailable 返回值。一次只保留一个待处理手动调用。
Assignment 在首次 Radio 许可处检查手动保留位；首个成员已获准后续成员与阶段继续归原请求，
同轮结束后尚未发起的自动重试须让位。库和调用端须同构建，不声称已通过原生产品 ABI 验证。
默认生产装配和写权未改变，C1 卡状态和缓存收尾仍独立待验。
[Target 独占接纳](../services/multisim/infrastructure/assembly/sim_module_factory.cpp#L520) ·
[Legacy 交错测试](../services/multisim/test/cases/internal/replacement/legacy_ims_replacement_host.cpp)

## Linux 收口验证范围

| 工作项 | 验证路径与边界 |
| --- | --- |
| C1 卡状态与缓存 | Legacy 在 FINISHED 通知后从状态管理器调用异步 `GetSimStatus`，状态结果由 `SimStateHandle::GetSimCardData` 接收。随后 `SimManager::RefreshCache` 另行调度 ADN 缓存查询。既有 L3 保持三个状态请求和电话簿边界断言，状态回包仍由替身扣留。Target 的阶段收尾尚缺卡状态命令和缓存接收的双端证据。 |
| 在位未激活 | 使用实际已在位卡和两端持久账户初态。负向请求走真实 Core，区分在位与激活，检查错误码、偏好和业务投影。 |
| Binding 校验后失效 | 通过原参数写入边界投递真实 Legacy 拔卡事件和 Target 的 Card 会话换代。旧 Binding 失效后进入实际 Manager，继续保留已经写入的用户偏好。同一槽新 Binding 已完整建立后才继续的情形仍需独立判定。 |
| Core 请求在途 Stop/Drain | B 原始回执扣留时，关闭真实 Core 和 CMI。Target 同时从模块边界尝试 SO 排空。验证拒绝新入口，资源保留，原回执完成，重试排空和释放。 |
| 同进程重建隔离 | 第二次经同 Factory 启动 B，复用原 Host Radio 边界。在相同 transport token 上向新 SO 投递原结果两次。原请求代次与新请求不同，生产 Runtime 拒绝旧结果，然后处理新请求的合法回执。 |

卡状态回取的成功与失败回执均不能用 C1 COMPLETE 代替。Legacy 的状态请求和 ADN 缓存查询
各有自己的接收者，Primary 的完成无需等候它们成功。
[C1 收尾](../services/sim/src/multi_sim_controller.cpp#L1429) ·
[卡状态接收](../services/sim/src/sim_state_handle.cpp#L640) ·
[ADN 缓存刷新](../services/sim/src/sim_manager.cpp#L1271)

**Target 收尾缺口。** 现有 SO 的 Card 入口可以接受应用会话和已发 EF 的设备证据，
`EndLegacySenseSwitch` 负责收尾 Radio 所有权。两者之间尚无已装配的状态查询及回包路径。
物理状态有 Card 内部真值模型。ADN 缓存有单独的 Legacy 读链，Target 的
`SimCardRuntime::ReadPhonebook` 仍是接口声明。收口需要明确 ADN 维持现有缓存入口的
装配方式，并将实际状态回包送入 Card Owner，带上原查询和会话身份。
[SO Card 入口](../services/multisim/infrastructure/assembly/exports/sim_service_module.h) ·
[Card 状态注册表](../services/multisim/card/state/session_registry.h) ·
[电话簿入口声明](../services/multisim/card/runtime/card_runtime.h)

收口候选的 Legacy 和 Target 各通过 7 个共同 Primary 场景，Legacy 交错用例独立连续通过
三次。两个 Host 全量分别通过 187 和 312 个用例。Target Flow Trace 的 317 个登记包括
全量 Both 中的 291 个对象图用例、21 个真实替换用例，以及独立运行的 5 个 shared Host
用例。ASan/LSan 和 TSan 都执行了后两组共 26 个用例。原有 4 条 Primary Oracle 保留，
另登记 3 条共同观察。共 26 个 Both 场景，未批准差异为 0，CD-ROLE-02 保留原批准范围。

<a id="primary-build-debug"></a>

## 构建与诊断

```bash
TEST=telephony_core_service/services/multisim/test
OUT=.host-out
python3 -B "$TEST/scripts/test.py" build --backend both --out "$OUT" \
  --target sim_test_replacement_legacy_host sim_test_replacement_target_host
python3 -B "$TEST/scripts/test.py" run --backend both --out "$OUT" \
  --target sim_test_replacement_legacy_host sim_test_replacement_target_host \
  --filter SIM-CORE-PRIMARY --compare-with-oracle --full-evidence
python3 -B "$TEST/scripts/test.py" run --backend legacy --out "$OUT" \
  --target sim_test_replacement_legacy_host --filter SIM-LEGACY-PRIMARY-AUTOMATIC-USER-OVERLAP
python3 -B "$TEST/scripts/test.py" run --backend target --out "$OUT" \
  --target sim_test_replacement_target_host --filter 'PrimaryReplacement.Manual*' --full-evidence
python3 -B "$TEST/scripts/test_flow_catalog.py" --check \
  --binary "$OUT/build/sim_test_replacement_target_host"
```

Legacy 断点为 `CoreServiceSim::SetPrimarySlotId`、`SimManager::SetPrimarySlotId`
及 `MultiSimController::SetPrimarySlotId`。Target 从相同 Core 方法进入 Manager
转发，经 `SimModule::SetManagerPrimarySlotId` 到 `SimAssignmentService::StartPrimarySwitch`。
在 GDB 用 `bt` 和 `info symbol $pc` 确认实际源码路径与 ELF 归属。优化构建可能折叠
转发帧，在 `StartPrimarySwitch` 停住能观察 SO 中的实际实现。端口参数与重复/晚到反馈
可从 `SimResourceRadioRuntime::SwitchPrimaryRadio` 和 `AcceptDeviceResult` 观察。

真实入口实施轮 GDB 在 Legacy 的 `MultiSimController::SetPrimarySlotId` 命中时，上两帧是
`SimManager::SetPrimarySlotId` 和 `CoreServiceSim::SetPrimarySlotId`，代码位于
`sim_test_replacement_legacy_host`。Target 在 `SimAssignmentService::StartPrimarySwitch`
命中时，`bt` 显示 `SimLegacyFacade::SetPrimarySlotId`、`SimModule::RunPrimarySlotSwitch`
和原 Core 入口，`info symbol $pc` 和 `info sharedlibrary` 将 Assignment 实现定位到
`libtel_sim_service_host.so`。两端使用带符号的普通 Host 构建。

收口轮在 Target 的 `SimLegacyFacade::SetPrimarySlotId`、`SimModule::StopAcceptingAndDrain`
和 `SimResourceRadioRuntime::SameCommand` 各自命中断点。第一个调用栈可追溯到原
Core 入口；第二个由真实 B 请求等待回执时的 Host 调用触发；第三个在新图的在途请求中
关联旧票。三个执行地址均属于 `libtel_sim_service_host.so`。本轮 GDB 进程内负控中，
放过未激活卡、跳过 Binding 失效、提前报告排空和放过旧票均使对应测试失败。

OpenHarmony 产品侧的 Core 发布、共享库 ABI/CFI、真实 SA/IPC、通信栈和厂商设备验证继续待验。
现有 CD-ROLE-02 记录仍适用。
