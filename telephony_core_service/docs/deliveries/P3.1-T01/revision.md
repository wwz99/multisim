# P3.1-T01 第一次修订的组件验证

记录 P31T01-LD-32-03、P31T01-LD-33-03 对应 LD-32、LD-33 版本 2026-12-20.1。原[首次验证](verification.md)保留历史观察。下述补测针对首次审核指出的四处偏差。

## 复现与修复

- `frameworks/native/src/core_manager_inner.cpp:1990` 直接经 Manager。按 `services/sim/src/sim_manager.cpp:373`，成功通知由完成计划独立控制。ManagerNotificationPlan 交叉验证公共入口标记和通知开关，内部普通请求成功时也按计划先报账户、再报激活状态。重复回执没有重复写库或交付。force 的完成钩子及零额外写入保持不变。
- `services/core/src/core_service_sim.cpp:1131` 的能力检查在公共入口，之后写偏好，Manager 再验槽。IneligibleCommands 观察到公共请求先写偏好再报槽错误，内部 force、误投卫星不写偏好。能力及权限检查仍在此组件上游。
- EndDuringSecondSettlement 首轮效果未知。取样后内联给出确定效果，第二轮读到未结束之后由另一线程送达真实结束信号，等待该线程退出才返回旧值。原实现丢掉第二次信号，释放次数为零且无法排空。修复后同一驱动者在每次观察后持锁消费并发信号，确知结束时只释放原租约一次，未补写、未再次通知。RetainsEndProof 验证首次释放被拒后即使结束快照不可再读，原结束事实依旧允许重新结算。
- MissingRadioDomain 实测无域或空域时不申请租约。MalformedOwnedLease 以原步骤收到错域、零令牌或错会话时均不发令，原样传回租约并按 NotSent 结算。UnsettledNotSentLease 验证首次释放和转交均被拒时，不能排空或同槽重入。异票无效，原票重试成功后仅释放一次。ForeignLease 验证不释放或转交其他尝试的租约。

## 风险复验

- [LD-32/sparse] SparseIdentityAndHooks 复验槽 0 与 17 的订阅 101 和 102。只给 102 写一次，force 不改变两视图版本，不写库、不复查主卡。
- [LD-32/partial] ActivationEffects 保留真缺行和 Provider 报错前已接受的效果。MissingStoreAfterProjection 与 SecondPassStaleHistory 复验 Helper 缺失和库后历史版本变化，均无成功通知。ProtectedHistoryDuringWrite 复验空重载不能删除受保护行。
- [LD-32/retry] StoreEndAndReentry、LateAndForeignResults、ReplacementBeforeWrite 和 DuplicateDelivery 验证重入、换卡、外来及重复回执不串写。上述二次结算和异常租约用例核对原返回、发令次数、释放凭据和排空。
- [LD-33/absent-id] SparseIdentityAndHooks 复验无卡返回 NO_SIM_CARD，普通及 eSIM 有卡未读返回 ARGUMENT_INVALID，均无发令。IneligibleCommands 另核对公共偏好在先。
- [LD-33/recovery] 身份恢复至 102 后只更新目标订阅，邻槽版本未变。ManagerNotificationPlan 复验入口和通知开关的四种组合，原等待者恰好收到一次结果。

## 原始证据与边界

报告根目录为 `/home/wwz/coreService/coreService20261228/.sim-flow-runtime/reports/sim-reports-p3-1-t01/`。在部件目录执行 `python3 -B services/multisim/test/scripts/test.py run --backend target --target sim_test_target_host --filter 'MigrationP31T01.*' --full-evidence --incremental-build`，并以独立目录加 `--sanitizer tsan` 复验，采用任务指定的 Host 依赖与 3 个作业。

- 以 `b038c82bdad1e75f7420a84204b64172fc432fe8` 为基准只加入测试、设计和流程目录，`r1-red/sim-okqcyr60/result.json` 记录 13 项通过、7 项失败。失败用例为 IneligibleCommands、ManagerNotificationPlan、MissingRadioDomain、MalformedOwnedLease、UnsettledNotSentLease、EndDuringSecondSettlement、RetainsEndProof。
- 修复后的暂存树（加入本报告前）为 `7f5fa2ff9d11cfac82e4e14309fcb894cf5fa564`。同一组 20 项均通过，见 `r1-dev/sim-6vkwykzj/result.json`。扩展到容量和多卡的 TSan 45 项通过，见 `r1-pre-tsan/sim-a2r7w7i4/result.json`。以上均为提交前开发验证，干净提交的正式结果另记入变更记录。

复核了锁外观察、原租约归属、线程捕获与回收、状态保留及函数契约。范围限 Account Host，测试驱动完成计划和设备替身。真实 Assignment 的激活冲突准入维持拒绝，冲突策略仍待产品决策。未接入 SimCardRuntime、产品 Provider 或真实系统通知，未作端到端验证、写权切换或 T4 签收。
