# P1.1-T03 原票处置复验

2026-12-26，Account，LD-02，授权版本 `2026-12-20.1`。独立反例使 `P11T03-LD-02-01` 的处置结论失效。`P11T03-LD-02-02` 重新打开该项，`P11T03-LD-02-03` 登记复验计划与本地证据。`P11T03-LD-02-04` 关联实际修复提交及其[原始处置报告](disposition.md)。T4 尚未签收。

第一、第二轮均基于 `0f4b6d9ad071a3066ddaee48e260405cc0ef5a64` 的未提交改动运行。第三轮在文末另列干净提交的复跑结果。报告保存在 `/home/wwz/coreService/coreService20261228/.sim-flow-runtime/reports/sim-reports-p1-1-t03/`。以下各目录中的 `result.json` 为原始记录。两轮复验按各自的 C++ 源码散列区分，第一轮结果不覆盖第二轮新增反例。原 [Host 验证](verification.md) 及其提交号仅对应上轮实现。

## 第一轮反例与修复

下列用例均属 `MigrationP11T03`，使用 `sim_test_target_host` 的真实 SimModule、Account、角色服务和存储适配器。故障由受控 Provider 端口注入。修复前 `r1-red/sim-r4o15wy7` 中原有八项通过，新增四项效果用例和前两项动态身份用例失败。

- [LD-02/conflict] `UnsentAndRejectedWritesCannotProveApplied` 分别给出 NotSent 和 Rejected 与全写掩码。`EmptyDenialCannotCompleteEarlierAppliedColumns` 在已有全写掩码后仅返回身份和空掩码的 ConfirmedNotApplied。`ConfirmationCannotSettleUnwrittenColumns` 交叉验证写入确认位与同次、前次全未写。`EarlierEffectConstrainsLaterColumns` 先给效果或确认位，后给相反列。修复前原票被提前结清。修复后保留原令牌和可信列，禁止发布或清票。独立完整更正后 41 仅绑定一次，每个原票只写一次。
- [LD-02/conflict] `ConflictNeedsOneCompleteOriginalDisposition` 用 Unknown 和未确认位单独验证掩码交叠，另验越界、异账户和相反效果。仅撤去交叠判定时，`r1-control-overlap/sim-4143zalh` 把冲突误判成部分写入，用例失败。`FragmentConflictRequiresExplicitFinalNonApplication` 验证跨次掩码冲突不替换前次位置列，完整、明确的全未写更正只释放一次。
- [LD-02/partial] `ExpiredOriginalNeverBinds` 的已写和未写列不交叠且覆盖计划。持续混合时保留两个掩码和原预留，旧票更正只入历史，替换卡的绑定不变。`NeighborClaimInvalidatesTentativeIdentity` 验证邻卡先后占用 41 的两种顺序。原票即使补齐所有列也不能沿用已归邻卡的 41。缺列的 42 或未确认的全写仍不足以解除隔离。
- [LD-02/drain] `OnlyProvenAliasAllowsIdentityCorrection` 验证邻卡发布后直接更正、重复旧 ID 后更正及未证实别名的反例。`RoleRetryRechecksCachedIdentity` 让邻卡先预留 41，原票暂缓角色投影。邻卡绑定后，Stop 报 BusinessEffectsUnresolved，原票重新取证并使用 42，两个绑定均保持，合计两次写入，最终 Drained。单独撤去角色重试前的归属复查后，`r1-control-cached/sim-n8qrcgxe` 中 42 无法恢复。两处故障注入均已撤销。
- [LD-02/drain] `ReloadAndStopRetainOriginalProofDuty`、`RequireCausalStoreEvidenceForDiscoveryAdapter` 验证匹配未回、写入未回以及回读同值但无原票逐列归属时保持未结。`PreservesCharacterizedBehavior`、`SameIccidNewGenerationResumesAfterOldReceipt` 和 `AssignedNeighborCannotCaptureOriginalReservation` 分别验证重复观察、换代重报和已知邻卡归属。

## 第一轮运行记录

使用 `python3 -B services/multisim/test/scripts/test.py`，所有调用均使用磁盘 TMPDIR、指定的依赖根、外部构建缓存和 `--jobs 6`。筛选运行使用 `--full-evidence`。调试和 Sanitizer 均指定 `run --backend target --target sim_test_target_host`。

| 运行 | 观察 | 报告目录 |
| --- | --- | --- |
| `--debug-build` | 99 项通过，包含本任务 15 项 | `r1-debug/sim-ja6fvjbq` |
| `run --backend both --filter SIM-ACCOUNT-REMOVAL-REPLACEMENT` | 两端 77 行一致 | `r1-both/sim-2nzu5x4s` |
| `all --backend target` | 442 项通过，含 8 个执行审计命令及 514 项技术自测 | `r1-target-all/sim-g6nullrs` |
| `--sanitizer tsan` | 79 项通过 | `r1-tsan/sim-9snke3yt` |
| `--sanitizer asan` | 79 项通过 | `r1-asan/sim-9vb912hw` |
| `integrity` | 通过 | `r1-integrity/sim-uxch7160` |

调试筛选为 `MigrationP11T03.*:AF2Discovery.*:AF2Iccid.*:AF2Reload.*:TargetTopologyIntegration.*:MultiCardEvolution.*:MigrationP11T01.*`。Sanitizer 筛选为 `MigrationP11T03.*:AF2Discovery.*:AF2Reload.*:AF2Iccid.*:TargetTopologyIntegration.*`。独立 `run_architecture.py --with-gn --migration` 和八项静态检查通过，日志为 `r1-architecture.log` 和 `r1-static-checks.log`。

| 文件或构建 | SHA-256 |
| --- | --- |
| `topology_service.cpp` | `52dab11ab83f049f08180ebcca5dccb5a78db0a261453d39e45b9898f56d9c2b` |
| `topology_service.h` | `edd17fd727e857ad7b828421ecbcdb68699afe21d49677dd23b7f856881ce4f6` |
| `p1_1_t03_test.cpp` | `211110c4dc22cda1471da9dc406c0c657cab1fefab76cd034524310f6ac1fcd4` |
| 全量及 Both 的 Target ELF | `d385a95af87d1051711bdace9db503a5ada43571388010cf7ac1865957baf7c8` |
| 调试 ELF | `bf61da3d2b6bc9fdbf38dad0bba62bf8bb291538a5d958559f93355af7508fcb` |
| TSan ELF | `280a55f46329cdc7ef5b9129f3039959471ad905cf168a21ca84082473acd558` |
| ASan ELF | `3b9c4e4818d941c17322c993024e91fb667ce4394b04a9abb4e30c87e154df92` |

## 第一轮证据边界

复核了新增函数的参数与返回值、提交锁释放和重获、角色预留、重报及证据归属。确认位和效果仅用于排除矛盾，不能补齐缺少的列。仅在注册表已证明新建票的暂存 ID 归属别卡时才允许独立完整更正替换该 ID，原有行的身份仍由计划固定。未新增写权、跨层接口或依赖。

本轮的两项反向验证只针对退回缺口。旧版三个登记变体及历史回放证明保持原样，不用未提交报告替换。正式 VERIFIED 和准入仍需新的提交及对应报告。产品门禁保持开放，audit_gaps[1] 仍为 SOURCE_CONFIRMED_PRODUCT_NOT_RUN。P7.1/P7.2 核实真实 DataShare Provider 的回执、权限与逐列归因。P7.3 继续核验零行、约束、提交和生命周期。

## 第二轮反例与修复

独立复审发现原写无列时效果约束丢失，混合全列后忽略新矛盾，同 ID 角色移交拒绝分支执行零次。第一轮本地结果未覆盖这些情形。原 REOPENED 和 PLANNED 记录保留。本轮仍使用未提交工作树，以下结果不作为提交准入记录。

在修改生产代码前，`r2-red/sim-awb6qh_o` 的 15 项原有测试通过，以下三项新增测试失败。各组通过独立模块和原票注入，报告中的 GTest trace 标出出错分组。

- [LD-02/conflict] `DirectWriteEffectSurvivesMissingColumns` 让原写直接返回 NotSent、Rejected 或 ConfirmedNotApplied，随后给出同票 Unknown 全写和 41。第四组原写已确认且为 ConfirmedApplied，随后给出 Unknown 全未写。修复前四组均提前结清。现在原写只保留效果约束，两个掩码为零。相反列到达时隔离，保持令牌和关闭责任，独立更正后发布一次。
- [LD-02/conflict] `DirectConfirmationAndEffectEachConstrainEvidence` 将确认位和 ConfirmedApplied 分开。无列回读及错票不充当原写证据，返回的 99 不成为绑定。修复前仅确认位和仅效果两组均漏检随后全未写。修复后两组均隔离。另测无列的原写同时报告 Rejected 与确认位，回读前即隔离。
- [LD-02/partial] `PartialWriteStillDetectsContradictions` 以位置列已写、其余未写形成 PartialWrite。兼容片段不改变该状态。分别注入空掩码否认、将位置列反转为未写、仅置确认位，修复前三组均停留在 PartialWrite。修复后三组均转入 ConflictingEvidence，保留两组可信掩码及原令牌。重复混合不能解除隔离，Stop 报 BusinessEffectsUnresolved，独立更正后仅结清一次并实际 Drained。
- [LD-02/drain] `SameIdentityCannotOvertakeRoleHandoff` 直接装配真实 Account 与角色服务。委托端口在外票 41 已交出提交锁、角色尚未接纳时，同步核对另一张也声明 41 的原票。内票保留全写列和原令牌，未执行第二次角色接纳。封口后仅以独立更正 42 结清，角色收据分别对应原调用，两边待办为空，只有两次写入。
- [LD-02/drain] `OverlappingEvidenceReadsDrainAfterIdentityCorrection` 在真实 SimModule 的受控存储端口内重入。原票读取期间 Stop 报 CallbacksStillInFlight，邻卡先占 41，原票返回后报 BusinessEffectsUnresolved。缺列或未确认的 42 仍不发布，完整更正后保留邻卡绑定并实际 Drained。模块用例验证关闭全过程，角色端口用例定位同 ID 拒绝分支。
- [LD-02/drain] `IndependentIdentityCanFinishDuringRoleHandoff` 将嵌套调用改为独立的 42，确认其能在 41 移交途中先完成。外层返回后两槽分别绑定，角色及发现责任均已结清。

### 第二轮定向负控

以调试构建逐次移除一项保护，以下均为预期失败，每次恢复原文件。恢复后生产源码 SHA-256 与最终运行报告一致。负控仅用于检验新增断言，正式登记变体仍需在获准提交后复验。

| 临时改变 | 检出的错误 | 报告目录 |
| --- | --- | --- |
| 跳过无列直接返回的效果合并 | 两个直接返回用例均提前结清 | `r2-control-direct/sim-qlhejysw` |
| 混合全列后跳过非最终片段 | 三组诊断均未升级 | `r2-control-partial/sim-x0kt1a1n` |
| 略过累计掩码交叠 | 单次交叠和跨次列反转均漏检 | `r2-control-overlap/sim-k0ka460v` |
| 略过同 ID 角色移交检查 | 内票抢先绑定，角色端口收到两次 41，外票失败 | `r2-control-handoff/sim-s03l06w6` |

### 第二轮运行记录

沿用第一轮的依赖、构建目录、`--jobs 6` 和调试、Sanitizer 筛选条件。定向运行均带 `--full-evidence`。下列目录相对于本报告开头的报告目录。各次 `result.json` 标明工作树未提交。每项 Target 运行均已核对三个源码文件以及对应 ELF 的 SHA-256。

| 运行 | 观察 | 报告目录 |
| --- | --- | --- |
| 调试构建 | 105 项通过，含本任务 21 项 | `r2-final-debug/sim-9ljtc5i3` |
| 单跑 `MigrationP11T03.SameIdentityCannotOvertakeRoleHandoff` | 通过，同 ID 拒绝一次 | `r2-handoff/sim-ngq_72x6` |
| `all --backend target` | 无筛选、无 Sanitizer，448 项通过，8 项执行审计和 514 项技术自测通过 | `r2-final-all/sim-1irueji5` |
| `--sanitizer tsan` | 85 项通过 | `r2-final-tsan/sim-venuyfy2` |
| `--sanitizer asan` | 85 项通过 | `r2-asan/sim-6ks9m0ne` |
| `run --backend legacy --target sim_primary_slot_real_test` | 账户定向 24 项通过 | `r2-legacy/sim-5z1vwy96` |
| `run --backend both --filter SIM-ACCOUNT-REMOVAL-REPLACEMENT` | Legacy 与 Target 两端 77 行逐行相同 | `r2-both/sim-eujyxcym` |

Legacy 筛选为 `AccountProviderHost.*:LegacyAccountCompatibility.RemovalReplacementAndReload:LegacyAccountCompatibility.InternalSubscriptionsKeepRoutingAndFirstReplay:RealSimPrimary.*Account*`。Both 只验证既有顺序重插场景。新增故障与重入用例由 Target 验证。独立 `run_architecture.py --with-gn --migration`、完整性和八项静态检查通过。详见 `r2-final-architecture.log`、全量运行的 `integrity.log` 和 `r2-final-static-checks.log`。

以 `llvm-profdata merge -sparse` 分别合并全量及单跑的 `sim_test_target_host` 原始剖面，通过同一 ELF 的 `llvm-cov show -show-branches=count` 核对 `topology_service.cpp`。全量 `r2-final-all-coverage.txt` 的第 498 行身份比较为真和假各 1 次，第 499 行拒绝 1 次。单跑 `r2-handoff-coverage.txt` 第 499 行也执行 1 次。全量第 459 行无列原写自身矛盾进入隔离 1 次。

| 文件或构建 | SHA-256 |
| --- | --- |
| `topology_service.cpp` | `ac0c5685d00678948e8281178449c73daf438b8a51aaae3f2d40be7139225239` |
| `topology_service.h` | `fcd32cbd4960bb09b460ebd7b9f6933091fd65125cc187ed2a724deb8e998c83` |
| `p1_1_t03_test.cpp` | `77ab531567f3b7a976821a38f73c260effdf9c1571aa6381a546a5e4099a164d` |
| 全量、单跑及 Both 的 Target ELF | `671d23a7a00bf13dc6e890edb827fb0e06cfa2beb61a08cf5c8fd2d0d522e550` |
| 调试 ELF | `0c8f8140130a99c5b21b12e823d741df17d559fcb4950c657833a62c74849788` |
| TSan ELF | `28c1b145691da4c35b4a23e055968161fa458ac9133833703ee0801db98157c8` |
| ASan ELF | `3a2ed971e40563be45a4da85e3901b1bd9642f1d130845d15ba97014031195b7` |

### 第二轮结束时的待办

LD-02 保持重新打开。获准提交后，在实际修复提交上重新采集 Both、登记变体及准入所需证据，再按决策链追加 VERIFIED。现有 `record.json`、历史回放及审核记录保持原状。SIM-020 测试缺口关闭和 LD-28 追加用例仍需独立复核。产品桥逐列归因仍为 SOURCE_CONFIRMED_PRODUCT_NOT_RUN，沿用 P7.1/P7.2 真实 DataShare Provider 门禁。

## 第三轮正式 Host 复跑

`P11T03-LD-02-04` 的修复提交为 `188bf15c25d00d33ba81657eabb1e96b1e5c5565`。原 T2 仍为 `8bd9cee710dd9dd61c42995ba3b162d65d9b0203`。未再修改生产代码或测试。已核对下表各份报告中的 `head` 均为修复提交且 `uncommitted_files` 均为空。三份 C++ 源码、各构建的 Target ELF 散列与第二轮表中对应值一致。各报告相对于本报告开头所列目录。

沿用磁盘 TMPDIR、原构建缓存、依赖根和 `--jobs 6`。入口为 `python3 -B services/multisim/test/scripts/test.py`。定向 `run` 均带 `--full-evidence`。调试、Legacy、Sanitizer 使用前述筛选。全量命令无筛选或 Sanitizer。

| 验证 | 结果 | 原始报告 |
| --- | --- | --- |
| `run --backend both --filter SIM-ACCOUNT-REMOVAL-REPLACEMENT` | 77 行逐行相同，Oracle 通过 | `r3-both/sim-yj57jymi/result.json` |
| `mutation` 指定下列三个登记变体 | 三项均检出并恢复 | `r3-mutation/sim-wtfx3m26/result.json` |
| `run --backend target --target sim_test_target_host --filter MigrationP11T03.*` | 21 项通过 | `r3-target/sim-u49q9eor/result.json` |
| `all --backend target` | 448 项、8 项执行审计、514 项技术自测通过，退出码 0 | `r3-target-all/sim-sq6_mehi/result.json` |
| Legacy 定向 | 24 项通过 | `r3-legacy/sim-5qxtskru/result.json` |
| Target 调试 | 105 项通过 | `r3-debug/sim-cfxon683/result.json` |
| TSan | 85 项通过 | `r3-tsan/sim-jovfmaza/result.json` |
| ASan | 85 项通过 | `r3-asan/sim-k_e5mt32/result.json` |
| `integrity` | 通过 | `r3-integrity/sim-7vtpudeh/result.json` |

登记变体使用 `--filter BV-REMOVAL-KEEPS-CACHE:BV-REPLACEMENT-KEEPS-MAPPING:BV-TARGET-REMOVAL-SKIPS-STORE`。正式证据读取 `r3-mutation/sim-wtfx3m26/behavior-mutate/result.json`。在隔离副本中依次验证原用例通过、单一变体命中指定断言、恢复后同一用例通过。

| 变体 | 触发的观察行 | 结果 |
| --- | --- | --- |
| `BV-REMOVAL-KEEPS-CACHE` | `first-removed/slot-of-identity` | DETECTED，已恢复 |
| `BV-REPLACEMENT-KEEPS-MAPPING` | `second-in-same-slot/stored-rows` | DETECTED，已恢复 |
| `BV-TARGET-REMOVAL-SKIPS-STORE` | `first-removed/stored-rows` | DETECTED，已恢复 |

- [LD-02/conflict] 专项 `DirectWriteEffectSurvivesMissingColumns` 和 `DirectConfirmationAndEffectEachConstrainEvidence` 通过。无列原写的效果与后续反向列冲突时保留原票，确认位与拒绝同时出现时在第一次回读前隔离。
- [LD-02/partial] 专项 `PartialWriteStillDetectsContradictions` 通过。混合后效果否认、列反转和确认位矛盾均保留可信掩码与预留，完整更正前不结清。
- [LD-02/drain] 专项 `SameIdentityCannotOvertakeRoleHandoff`、`IndependentIdentityCanFinishDuringRoleHandoff` 和 `OverlappingEvidenceReadsDrainAfterIdentityCorrection` 通过。专项及全量的 LLVM 记录均在第 498 行观察到同 ID 和不同 ID 各一次，第 499 行拒绝同 ID 一次。另一原票更正为 42 后模块实际排空。见 `r3-target-coverage.txt` 和 `r3-target-all-coverage.txt`。

独立 `run_architecture.py --with-gn --migration` 和八项静态检查通过，见 `r3-architecture.log` 与 `r3-static.log`。源码、ELF 和各报告的核对结果见 `r3-validation.json`。正式准入以 Both 报告和内层变体报告作为 `behavior_evidence.py admit --task P1.1-T03` 的两个 `--report` 参数。修复提交上的准入结果为 PASS，违规与未决项均为零，详见 `r3-code-admit.json`。台账提交后使用同一对报告再次核查。保留 `HD-ACCOUNT-REMOVAL` 和 `HD-ACCOUNT-REPLACEMENT` 的历史回放证明。

Host 验证覆盖受控原票恢复和顺序换卡。真实 DataShare Provider 与 Rdb 桥逐列归因仍为 SOURCE_CONFIRMED_PRODUCT_NOT_RUN，P7.1/P7.2 继续核验。P7.3 的提交时序、权限和生命周期门禁保持开放。T4 保持 NOT_RUN。
