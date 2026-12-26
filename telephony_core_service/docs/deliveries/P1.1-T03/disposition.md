# P1.1-T03 原票处置与角色移交测试记录

记录 `P11T03-LD-02-04`，规则 LD-02，授权版本 `2026-12-20.1`，Account，2026-12-26。

本报告归档修复前后 Host 测试的原始观察。测试基于 `0f4b6d9ad071a3066ddaee48e260405cc0ef5a64` 加本次源码与测试改动。加入本报告前，源文件、测试和目录已暂存，Git 树为 `01ab92cb90534c03bf961ded3fbe8066d3dd7a2f`。已比对测试报告与待提交文件的 SHA-256。原始运行在未提交的工作树上完成。正式准入使用本次修复提交上的独立复跑，提交号及报告由后续台账登记。

## 运行与结果

报告根目录为 `/home/wwz/coreService/coreService20261228/.sim-flow-runtime/reports/sim-reports-p1-1-t03`。用 `python3 -B services/multisim/test/scripts/test.py all --backend target` 运行，外部构建缓存、磁盘 TMPDIR、指定依赖和 `--jobs 6`。下列用例均属 `MigrationP11T03`，见 `r2-final-all/sim-1irueji5/result.json` 及同目录的 `target/sim_test_target_host` 日志。任务 21 项、Target 全量 448 项、8 项执行审计及 514 项技术自测通过。修复前三项新增用例的失败记录见 `r2-red/sim-awb6qh_o/result.json`。

- [LD-02/conflict] `DirectWriteEffectSurvivesMissingColumns` 验证未发、拒绝、确认未写与随后全写矛盾，以及确认已写与随后全未写矛盾。原写没有列掩码时不补造列或身份。四组原票均保留预留，独立更正后只结清一次。`ConflictNeedsOneCompleteOriginalDisposition` 在 Unknown、未确认时独立检出交叠，并隔离越计划列和异身份。
- [LD-02/partial] `PartialWriteStillDetectsContradictions` 中完整混合后，兼容片段维持 PartialWrite。相反效果、跨次列反转、确认位矛盾分别转入 ConflictingEvidence，保留可信掩码和令牌。`ExpiredOriginalNeverBinds` 证实旧代的完整更正只进入历史，邻卡绑定保持不变。
- [LD-02/drain] `SameIdentityCannotOvertakeRoleHandoff` 同步重入时拒绝第二票抢占 41，更正为 42 后双方待办为空。`OverlappingEvidenceReadsDrainAfterIdentityCorrection` 在模块关闭时依次观察到 CallbacksStillInFlight、BusinessEffectsUnresolved 和 Drained。`RequireCausalStoreEvidenceForDiscoveryAdapter` 证实原调用归因缺失时，同值回读及重载均不产生绑定。

单跑 `run --backend target --target sim_test_target_host --filter MigrationP11T03.SameIdentityCannotOvertakeRoleHandoff --full-evidence` 通过。单跑及全量 LLVM 记录均显示同 ID 拒绝执行一次，见 `r2-handoff-coverage.txt` 和 `r2-final-all-coverage.txt`。分别撤去原写效果约束、混合后检查、掩码交叠判断和同 ID 保护均被检出，见 `r2-control-direct`、`r2-control-partial`、`r2-control-overlap` 和 `r2-control-handoff`。故障注入均已撤销。

## 源码与边界

- `topology_service.cpp` 的 SHA-256 为 `ac0c5685d00678948e8281178449c73daf438b8a51aaae3f2d40be7139225239`。
- `topology_service.h` 的 SHA-256 为 `fcd32cbd4960bb09b460ebd7b9f6933091fd65125cc187ed2a724deb8e998c83`。
- `p1_1_t03_test.cpp` 的 SHA-256 为 `77ab531567f3b7a976821a38f73c260effdf9c1571aa6381a546a5e4099a164d`。

上述结果只覆盖 Account 与受控 Host 端口。真实 DataShare Provider 的原票归因、权限和逐列证据仍须在 P7.1/P7.2 核查。P7.3 保留真实提交时序与生命周期验证。
