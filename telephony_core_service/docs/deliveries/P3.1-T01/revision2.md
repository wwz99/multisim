# P3.1-T01 第二次修订的组件验证

本次验证对应 P31T01-LD-32-05、P31T01-LD-33-05，适用 LD-32、LD-33 版本 2026-12-20.1。保留[首次验证](verification.md)和[上轮修订记录](revision.md)。

## 非法槽

`frameworks/native/src/core_manager_inner.cpp:1990` 将普通调用交给 Manager。`services/sim/src/sim_manager.cpp:368` 在调用 Controller 前拒绝非法槽。`services/sim/src/multi_sim_controller.cpp:293` 的内部 force 直接调用 Controller。IneligibleCommands 在目录只有 0、17 时请求槽 4，原实现给 CMI 返回 83886104，预期为 83886087。修复后，普通入口均返回 LOCAL_PTR_NULL，只有公共普通入口先写偏好。CMI 只有一次原返回，未发令、未写库、无进度、通知或租约变更。内部 force 仍返回 NO_SIM_CARD。

## 结束回执和隔离

- ReentrantEndSampling 让每次未结束取样内联重送相同回执，八次后停止注入以便失败时仍可退出。旧实现对未知、已确认效果均取样九次。修复后两种情形都在三次以内返回，原失败交付一次，不补写。同槽 force 被拒，真实结束前不能排空。后续原回执确认结束后释放一次，重复回执无效，排空成功。
- 原步骤只允许一个驱动者。锁内比较当前回调线程的只读标记，仅在回调帧有效时借用，不解引用。初次结算后核对可能过期的快照。核对期间有同效果回执时再验证一次，验证自身的同栈重复不再触发取样。效果从未知推进到确定可以重新核对。实际结束仍以独立设备观察或确知未发为准。
- EndDuringSecondSettlement 验证首轮效果从未知变为确定时，第二轮取样后的并发结束信号仍能释放原租约。EndWithUnchangedEffect 在效果不变时分别于第二和第三次取样后由另一线程提交结束回执，再内联重复，先等待线程退出才返回旧快照。两种交错均再次观察到真实结束，只写库、通知、返回、释放各一次。跨线程信号可能使快照失效，优先于同栈重复。取样上限只针对持续同栈重复，未假定其他线程在无限发信号时仍有固定取样次数。
- 复核注释、借用期和同步。标记是函数内静态线程局部空对象，无共享可变数据和析构依赖。退出时锁内清除借用或移除请求。外部端口在锁外运行，线程在测试替身销毁前回收。

## 既有风险回归

- [LD-32/sparse] SparseIdentityAndHooks 在槽 0 和 17 分别使用订阅 101、102，只给 102 写一次，force 保持缓存版本且不写库或复查主卡。
- [LD-32/partial] ActivationEffects 在缺少历史行和写库失败时保留已接受效果。MissingStoreAfterProjection、SecondPassStaleHistory 与 ProtectedHistoryDuringWrite 核对缺 Helper、写后版本变化和受保护的历史行。
- [LD-32/retry] RetainsEndProof、MissingRadioDomain、MalformedOwnedLease、UnsettledNotSentLease 与 ForeignLease 核对缺域不申请、异常原租约按未发结算和异票隔离。LateAndForeignResults、ReplacementBeforeWrite、DuplicateDelivery、StoreEndAndReentry 复验换卡、重复、晚回和库责任，未重复写入。
- [LD-33/absent-id] SparseIdentityAndHooks 验证无卡报 NO_SIM_CARD，普通及 eSIM 身份未读报 ARGUMENT_INVALID，均无发令。IneligibleCommands 区分非法槽和无卡。
- [LD-33/recovery] 身份恢复后仅更新目标订阅 102，邻槽未变。ManagerNotificationPlan 复验两种入口和通知开关，仅按计划在成功后先通知账户再通知激活状态。

## 验证来源

报告根目录为 `/home/wwz/coreService/coreService20261228/.sim-flow-runtime/reports/sim-reports-p3-1-t01/`。部件目录下使用任务指定依赖、磁盘临时目录和构建缓存，运行 `python3 -B services/multisim/test/scripts/test.py run --backend target --target sim_test_target_host --filter 'MigrationP31T01.*' --full-evidence --incremental-build --jobs 3`。线程检查使用独立输出目录，加 `--sanitizer tsan`，筛选条件扩大到 `MigrationP31T01.*:ActivationCapacity.*:ActivationCapacity/*:MultiCardEvolution.*`。

- 基准 `92fb3daa0e223bea5c943a4bcfcc0ce9d3565a3d` 加测试、设计和流程目录，见 `r2-red/sim-th861uae/result.json`。22 项中 20 项通过，IneligibleCommands、ReentrantEndSampling 失败。之后将原本通过的 EndWithUnchangedEffect 扩展到第三次取样和并发信号后的同栈重复。
- 修复后的提交前开发验证见 `r2-dev-resumed/sim-ofcnqwxf/result.json` 和 `r2-pre-tsan-resumed/sim-_971hrk3/result.json`，Target 22 项和 TSan 47 项均通过。提交前暂存树为 `5363722b622b4a3603d3793931c32b7a0561ccd9`，不含本报告。干净实现提交的正式报告登记在变更记录中。

范围仅限 Account Host。普通入口和结束事实以端口驱动，SimCardRuntime、产品 Provider 和系统通知未接入。真实 Assignment 维持拒绝，激活与主卡切换的冲突策略仍待产品确认。未验证设备端到端，未执行 T4。
