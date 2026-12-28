# P3.1-T01 第三次修订与人工复核材料

本次验证对应 P31T01-LD-32-07、P31T01-LD-33-07，适用 LD-32、LD-33 版本 2026-12-20.1。保留[首次验证](verification.md)、[第一次修订](revision.md)和[第二次修订](revision2.md)。修订轮次已用尽，交人工复核。本记录不作 T4 签收或合并授权。

## 问题与复现

- FinalInlineEnd 使用 ConfirmedApplied，前三次取样先复制未结束的值，再在原线程重复提交同一回执。第三次复制后先发布结束，再提交回执。上轮代码依赖线程身份，未识别第三次取样过期，未释放原租约，StopAndDrain 返回 false。修复后在任何额外回执之前已释放一次并可排空。再送原回执，写入、通知、原返回和释放仍各一次。
- ConcurrentEndEchoes 每次读取未结束快照后由另一线程提交同一回执，等待线程退出再返回旧快照。最多注入八次，防止回归时阻塞测试。上轮取样九次，修复后不超过三次。确认结束前保留租约，同槽 force 拒绝，排空失败。确认结束后仅释放一次，重复送达没有重复业务效果。

## 证据和同步

Account 本地观察函数现在返回取样值及原设备步骤的只读原子发布标记。观察源在报告结束前发布，保持原步骤和会话对应的标记存活至结算完成。测试替身使用同一个原子值保存设备事实，仍在回调前复制快照，在复制后注入重入。没有更改 Card、Assignment、结果结构或共享端口。

回执必须匹配原步骤、尝试和已发送会话。只有一条执行路径可以交付结果和结算租约。结束取样和外部端口调用均在锁外。重新持锁后以 acquire 读取发布标记，若未结束快照已过期则重新观察。标记只使旧快照失效，实际释放仍须取得原步骤的明确结束和确定效果，确知未发送直接按 NotSent 结算。

同一轮核对合并所有线程的重复回执。完成首次转交后复核一次，对被打断的复核再验证一次。相同效果的重复回执不能持续触发验证。未知效果只能推进一次，结束发布只能推进一次，均可使旧观察失效。若回执在最后检查之后到达，原工作副本已经在同一把锁下交还，回执可重新驱动核对。首次释放被拒时保留已确认的结束证据。

已核对函数契约、原子标记借用期、回执互斥、外部调用、线程回收和未决责任。测试替身每次只持有一个设备步骤。将来接线须按原步骤和会话隔离发布标记，不得用可复用的槽级状态代替。产品线程调度、设备观察源和关停期寿命仍须实机验证。

## 既有风险回归

- [LD-32/sparse] SparseIdentityAndHooks 验证槽 0 和 17 的订阅 101、102。只写订阅 102 一次，force 保持缓存版本且无额外写库、主卡复查。
- [LD-32/partial] ActivationEffects 保留真缺历史行和库失败之前已接纳的效果。MissingStoreAfterProjection、ProtectedHistoryDuringWrite 和 SecondPassStaleHistory 核对缺 Helper、受保护历史行及写后版本变化。
- [LD-32/retry] FinalInlineEnd、ConcurrentEndEchoes、ReentrantEndSampling、EndDuringSecondSettlement 和 EndWithUnchangedEffect 复验同线程与跨线程信号、效果推进和未结束隔离。RetainsEndProof、MalformedOwnedLease、UnsettledNotSentLease、ForeignLease 和 MissingRadioDomain 核对释放重试、原租约归属和缺域不申请。迟到、重复及换卡时不补写。
- [LD-33/absent-id] IneligibleCommands 验证公共和 CMI 普通非法槽返回 LOCAL_PTR_NULL，只有公共入口预写偏好。内部 force 返回 NO_SIM_CARD。SparseIdentityAndHooks 区分无卡与普通及 eSIM 身份未读，无发令。
- [LD-33/recovery] 身份恢复后只更新目标订阅，邻槽未变。ManagerNotificationPlan 复验成功通知顺序与开关。ReplacementBeforeWrite、LateAndForeignResults 核对原步骤和会话，异票不结算。

## 原始实测

报告根目录为 `/home/wwz/coreService/coreService20261228/.sim-flow-runtime/reports/sim-reports-p3-1-t01/`。在部件目录使用指定依赖和磁盘构建缓存，运行 `python3 -B services/multisim/test/scripts/test.py run --backend target --target sim_test_target_host --filter 'MigrationP31T01.*' --full-evidence --incremental-build --jobs 3`。TSan 加 `--sanitizer tsan`，使用独立输出目录及筛选条件 `MigrationP31T01.*:ActivationCapacity.*:ActivationCapacity/*:MultiCardEvolution.*`。

- 在基准 `0ce3c5a839643f519cad0b35f5b09029b5800eeb` 上只加用例、设计和流程目录，原有 22 项通过，新增两项失败，见 `r3-red/sim-svlr31ef/result.json`。
- 修复后 Target 24 项和 TSan 49 项通过，见 `r3-dev/sim-fkeqquf3/result.json`、`r3-pre-tsan/sim-70f7l628/result.json`。提交前暂存树为 `869daffb38c25e1ef36ef38343fa0c9dbf22513d`，不含本报告。上述开发验证与干净提交的正式报告分开登记，后者见变更记录。

范围限 Account Host。SimCardRuntime、产品 Provider 与系统通知未接线。真实 Assignment 仍拒绝冲突，激活与主卡切换策略待产品确认，未验证设备端到端。
