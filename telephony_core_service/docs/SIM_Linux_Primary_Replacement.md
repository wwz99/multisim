# Linux Host Primary 替换

真实入口实施基线为 `783f35a1aadf148605375e72f528c8ef52a21c15`。
前序收口轮开始时，本地 HEAD、main、origin/main 和 GitHub 的 `refs/heads/main`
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
`GetSimStatus` 请求及双卡的电话簿 EF 查询。Target 在 `EndLegacySenseSwitch`
之后独立提交物理槽查询。电话簿缓存与厂商能力仍需分别验证。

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
当时尚未验证 C1 状态回包，最新证据见下文。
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
  接纳上限及返回码映射见下文实测结果，本裁决不修改公共接口或错误码定义。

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
默认生产装配和写权未改变，状态回取与 ADN 的不同完成范围见下文。
[Target 独占接纳](../services/multisim/infrastructure/assembly/sim_module_factory.cpp#L555) ·
[Legacy 交错测试](../services/multisim/test/cases/internal/replacement/legacy_ims_replacement_host.cpp)

## Linux 收口验证范围

| 工作项 | 验证路径与边界 |
| --- | --- |
| C1 卡状态与缓存 | 共同 ProtocolThroughCore 在 Core 返回后才交付状态。两端对物理槽 0 回 PIN、槽 1 回错误。Legacy 还查询槽 2 和电话簿，Target 槽 2 是 Virtual，未向它写物理事实。 |
| 在位未激活 | 使用实际已在位卡和两端持久账户初态。负向请求走真实 Core，区分在位与激活，检查错误码、偏好和业务投影。 |
| Binding 校验后失效 | 通过原参数写入边界投递真实 Legacy 拔卡事件和 Target 的 Card 会话换代。旧 Binding 失效后进入实际 Manager，继续保留已经写入的用户偏好。同一槽新 Binding 已完整建立后才继续的情形仍需独立判定。 |
| Core 请求在途 Stop/Drain | B 原始回执扣留时，关闭真实 Core 和 CMI。Target 同时从模块边界尝试 SO 排空。验证拒绝新入口，资源保留，原回执完成，重试排空和释放。 |
| 同进程重建隔离 | 第二次经同 Factory 启动 B，复用原 Host Radio 边界。在相同 transport token 上向新 SO 投递原结果两次。原请求代次与新请求不同，生产 Runtime 拒绝旧结果，然后处理新请求的合法回执。 |

卡状态回取的成功与失败回执均不能用 C1 COMPLETE 代替。Legacy 的状态请求和 ADN 缓存查询
各有自己的接收者，Primary 的完成无需等候它们成功。
[C1 收尾](../services/sim/src/multi_sim_controller.cpp#L1429) ·
[卡状态接收](../services/sim/src/sim_state_handle.cpp#L640) ·
[ADN 缓存刷新](../services/sim/src/sim_manager.cpp#L1271)

### 2026-12-14 手动接纳与 C1 收尾

输入为 `670c4b802c52c1f069c4eed48836e78d255e493d`。下表列出新增的
`PrimaryReplacement` 用例，均从真实 Core 进入同一 SO。自动入口仍通过 CMI。
手动来源由 Manager 转发入口区分，`isUserSet` 另用于分支和通知。

| 用例 | 观察与边界 |
| --- | --- |
| ManualAdmissionTimeoutThroughCore | 自动两条 CHECK 保留 60 秒。接纳等待使用 steady_clock，返回 unavailable，即 TELEPHONY_ERR_LOCAL_PTR_NULL（83886087）。原票随后完成，独立新请求成功。 |
| ManualRejectsReplacementThroughCore | 测试将 EF 路由到独立 UICC 资源，避免占用 C1 已持有的 primary-shared。槽 0 的 USIM g2 取代 g1，经两次 ICCID EF 回执、Store 插入和 DiscoverAccount 建立激活账户。旧请求返回 TELEPHONY_ERR_FAIL（83886080），后续调用保存新卡含填充位的完整 ICCID 摘要。 |
| ManualReplacementBeforeAdmissionThroughCore | 在 Core 写偏好时完成同槽换代。Core 的 HasSimCard、IsSimActive 不返回 Binding，SimManager 和 MultiSimController 按收到的槽位读取当前账户。Target 在 Manager 接纳前首次读取身份，此窗口选择新账户。若要求从 Core 最初校验起锁定身份，需另裁决跨入口传递身份的契约。 |
| ManualDedicatedAfterProtocolThroughCore、ManualDedicatedFailureAfterProtocolThroughCore | 设备全程支持专用切换。自动请求 isUserSet=false，按普通协议执行六条命令。切换后主 modem 在槽 1，手动 isUserSet=true 进入 WithoutModemRestart。第七条命令请求号和票均独立。应答前仍为槽 1，成功后按参数、主卡广播、Data、行为事件、FINISHED、账户通知顺序提交。失败保持槽 1，旧 COMPLETE 重放被拒绝。 |

**状态回取。** Legacy 的 SetPrimarySlotIdDone(false) 在成功和回滚路径均发布 FINISHED，
退出 sense switch，并对已装配状态管理器调用 ObtainIccStatus。GetSimCardData 检查原事件序号、
切换阶段和载荷。当前 Legacy 模型查询 0、1、2，第三槽返回缺卡。次数随装配和重试变化。
Target 的 FinishProtocolPhase 在锁外结束 sense switch，调用 RefreshProtocolCards。
每个物理槽通过 simGetSimStatus_ 向外部设备端口提交原步骤、槽和独立回调。
宿主不能安全并发读取时须拒绝交接。已接收的请求持有普通模块调用租约，
设备终态首次到达才释放。同步拒绝和错误均不写 Card，也不改变 Primary 结果。

Card 在 PrepareStatusRead 内保存原应用会话及发起顺序。返回时在观察锁下复核来源，
再交给 SimSessionRegistry::ObservePhysicalCard。ReadPhysicalState 直接读该注册表。
重复回调不能再写。当前卡确认缺席时沿原 Account 失效路径撤销 Binding，
新会话不会沿用旧缺卡读数。ManualWaitsForAutomaticThroughCore 在换代后交付旧 READY，
再扣住邻槽回执，验证 Drain 未完成，交付后才可释放。共同场景的状态断言在两个后端
分别执行，原顺序 Oracle 未添加差异豁免。

**ADN 仍阻塞完整替换。** Legacy 的 RefreshCache 在线程任务内调用 QueryIccDiallingNumbers，
经 IccDiallingNumbersManager 和 IccDiallingNumbersCache::ObtainAllDiallingNumberFiles
预热后续查询使用的列表。现有双卡替身对 PBR/ADN 元数据请求返回错误，只证明发起及失败处理。
Target 的 ReadPhonebook 只有声明，现有 ICCID/EF 读链没有电话簿文件选择、列表装载及缓存消费者。
Target 未发 ADN 请求，未收 ADN 回包，也未刷新缓存。缺少预热会改变后续查询的缓存命中和设备访问。
按 SIM-037、SIM-038 恢复单一电话簿 Owner 的列表加载与缓存，接入 C1，补上同输入下成功回读、
失败和换代验证后再评估 READY。沿用已分配职责无需新裁决。该依赖不延长 Primary 返回等待。

[SO Card 入口](../services/multisim/infrastructure/assembly/exports/sim_service_module.h) ·
[Card 状态注册表](../services/multisim/card/state/session_registry.h) ·
[电话簿入口声明](../services/multisim/card/runtime/card_runtime.h)

前序候选的 Legacy 和 Target 各通过 7 个共同 Primary 场景，Legacy 交错用例独立连续通过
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
转发，经 `SimModule::SetManualManagerPrimarySlotId` 到 `SimAssignmentService::StartPrimarySwitch`。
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

## 2026-12-14 验收记录

生产提交 `1bd93b9a56587da9c38b7732f46caa4590d80880`，代码、门禁和测试候选
`40b476686dd7009b28314926cf463d38bc81f041`。状态为 **BLOCKED**，保留上述 ADN 预热缺口。
本轮没有变更 WU-01～WU-09、DAG、CD-ROLE-02 或默认产品装配。

| 口径 | 候选实测 |
| --- | --- |
| Legacy | 187/187，其中替换 ELF 22 个。使用 Both 全量的 Legacy 子报告和命令集执行 ci_gate.evaluate |
| Target | 322/322，其中对象图 291、真实替换 31。独立 Shared Host 另跑 5/5，Flow Trace 登记 327 |
| ASan/LSan、TSan | 各 36/36，覆盖替换 31 与 Shared Host 5。未覆盖其余对象图用例 |
| 原五项及新增五项 | 10/10，超时用例 XML 计时 60.016 秒 |
| Both/Oracle | 26 个共同场景，未批准差异 0。仅保留 CD-ROLE-02 原有差异 |
| 工程 | GN、独立 SO/ELF、Architecture、Technical、Integrity、Flow Trace、命名、文档引用、迁移比较及 Mutation 见下方重跑记录 |

用 test.py 的 `all --backend both --compare-with-oracle` 运行全量。另以
`run --backend target --target sim_test_target_shared_host --full-evidence` 检查独立共享库场景。
两种插桩均使用 `all --backend target --target sim_test_target_shared_host sim_test_replacement_target_host`
并分别指定 `--sanitizer asan` 和 `--sanitizer tsan`。早期插桩发现发令前取消也进入收尾，
测试端口曾访问空命令列表，修正后两组全量重跑。首次 Mutation 检出两处变异，恢复用例通过，
但缓存基线 ELF 与重链接结果摘要不同，该轮作失败保留。未更改校验逻辑，独立重跑恢复前后均为
`923bbdd50228f370bb27c5868eac96985cedadc16610082ad2ebf7de3a65763e`。

GDB 使用 `--debug-build` 生成的替换 ELF，单进程每次执行一个完整 GTest ID。
在 libtel_sim_service_host.so 的 sim_module_factory.cpp 第 590、579 行观察等待及接纳，
上层为真实 CoreServiceSim。在 resource_radio_runtime.cpp 第 268 行记录自动请求 2 的
六次 ThreePhaseProtocol 与手动请求 3 的一次 WithoutModemRestart。第 434 行的
SimModule::RefreshProtocolCards 触发查询。卡回包在 card_observation_runtime.cpp 第 162 行
核对来源，正常 PIN 进入 session_registry.cpp 第 105 行，旧 READY 在前者返回，没有进入后者。

独立反审核对了换代、回执前状态和端口保活契约。新增函数及异步捕获注释已按实现核对。
GDB 进程内负控分别保留超时保留位、放过 Binding 比较、允许旧重试、提前结束接纳等待、
撤去专用能力、重复记录偏好、跳过状态提交或 Card 接收、改写响应来源代次、
阻塞状态提交和放过旧票，均触发对应失败。未用负控代替正常运行。ADN 尚无 Target 完成路径，
缺少该缓存的成功验证与遗漏负控。

第二轮完整 Both 全量及上述工程门禁均通过，Mutation 两个变异均检出，恢复摘要与独立复跑相同。
本机 `.host-out/results` 下的报告目录为 `sim-b0eus66b`（全量）、`sim-t24xd2m6`（Shared）、
`sim-fbou99vv`（ASan/LSan）和 `sim-cvv64jn9`（TSan）。失败轮为 `sim-8voen_b2`。
构建产物、调试命令文件及运行目录均不入库。
