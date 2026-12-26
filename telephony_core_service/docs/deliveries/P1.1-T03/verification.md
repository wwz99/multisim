# P1.1-T03 原票恢复 Host 验证

记录 `P11T03-LD-02-01`，规则 LD-02，授权版本 `2026-12-20.1`，2026-12-26。T2 提交为 `8bd9cee710dd9dd61c42995ba3b162d65d9b0203`。本报告加入前的 T3 被测树为 `fedf04c83b72b1ef8eddd73567a159b6e0fcabd6`。下列路径相对于 `/home/wwz/coreService/coreService20261228/.sim-flow-runtime/reports/sim-reports-p1-1-t03/`。正式提交上的全量回归及双端结果另记在本任务变更报告。

## Legacy 与修复前对照

- `MultiSimMonitor::InitData` 过滤非法槽、已加载、无控制器和未在位。有效卡经写锁下的 ICCID 查询复用或插入。查询空结果也可能走新建，eSIM 旧行不能在物理槽直接重激活。首次写 -1 失败，扩展重置激活未再次判失败。Current 失败或为空、激活失败会使已写账户的初始化失败。Historical 和显示号码的失败不单独阻断。Monitor 按槽限次重试，成功置加载后有观察者才依次变化通知、加载事件和上报。
- RefreshData 在无卡或 Modem 已初始化且卡态未知时清卡、失效存储槽位、重载两视图并重置计数。主卡切换中的另一未知路径只清卡与加载标记。按槽清理是否写 active 和标签还取决于映射、MEP、vSIM 和 TSTS。查询按槽和卡态判错，denied 时不填敏感字段。沿用 SIM-021 稀疏身份与独立视图边界。
- `test.py run --backend legacy --target sim_primary_slot_real_test --full-evidence` 单跑 `AccountProviderHost.MigrationP11T03MatchingReadBackLacksOriginalColumns` 和 `AccountProviderHost.MigrationP11T03FailedInsertCanLeavePersistentIdentity` 分别通过，见 `t2-MatchingReadBackLacksOriginalColumns/sim-ss7kuq44/result.json` 和 `t2-FailedInsertCanLeavePersistentIdentity/sim-yxsgmb4h/result.json`。合跑 24 项通过，见 `t2/sim-f0cli2af/result.json`。旧桥返回 41、-1 时均无列证据。实际 SimRdbHelper 插入返回 -1 后 id 引用仍为 29，后续查询可见 101。测试使用受控 Provider，每次助手调用均检查释放。
- Target 调试构建用 `test.py run --backend target --debug-build --target sim_test_target_host --full-evidence`。以下用例省略 `MigrationP11T03.` 前缀。修复前 `red-confirm/sim-usci_hcg/result.json` 中新代、冲突与混合三个用例失败，新代首次返回 Session，原票结束后重报失败。补充的邻卡误归属反例在 `red-neighbor/sim-mkqufwf8/result.json` 失败。
- 修复后同一入口使用 `--filter 'MigrationP11T03.*:AF2Discovery.*:AF2Iccid.*:AF2Reload.*:TargetTopologyIntegration.*:MultiCardEvolution.*:MigrationP11T01.*'`。下列所有观察来自 `t3-green/sim-fbgm2l6s/result.json` 及同目录 GTest 日志，92 项通过。

## 原票、角色及关闭

- [LD-02/conflict] `ConflictNeedsOneCompleteOriginalDisposition` 检查交叠、越计划、异账户和相反效果。Stop 后保留原票、角色令牌与零发布。片段、未返回、错票均未解除隔离，原票完整确认才绑定 41 一次。`AssignedNeighborCannotCaptureOriginalReservation` 中邻卡 41 未变，新卡纠正为 42 后恢复。`FragmentConflictRequiresExplicitFinalNonApplication` 保留已知位置列，拒绝矛盾、未确认和异身份，最终全未写只结清一次。
- [LD-02/partial] `ExpiredOriginalNeverBinds` 将位置列已写、其余计划列未写的原票重复提交，关闭回执保留两组掩码与原令牌。另一张卡独立绑定 42，原调用经全计划更正后仅建立 41 的历史行和历史角色见证。两票共写两次，42 的完整绑定不变。持续混合时保留已证实的列和未结责任，禁止重写或凭同值行解除。
- [LD-02/drain] `ReloadAndStopRetainOriginalProofDuty` 中匹配未回时角色预留和写入均为零，写入未回时全未写掩码也无法排空。`RequireCausalStoreEvidenceForDiscoveryAdapter` 中正返回、确认位和 assigned 41 未携带证明，两个视图接纳读取轮次但未添行，Stop 返回 BusinessEffectsUnresolved。补齐原调用与身份后仅发布一次并 Drained。AF2Discovery 另验证在飞帧、角色收据丢失及重复交还。
- `PreservesCharacterizedBehavior` 原观察重复和错 epoch、错 admission 均未增加写数，成功后 Binding 修订为 1。`SameIccidNewGenerationResumesAfterOldReceipt` 在旧票持有 ICCID 时暂缓直接登记，旧代只入历史。释放后同一新代重报，第二次匹配得到 41，使用独立更新计划，两代各写一次。

## 证据边界

只有原调用的独立最终结果、结束事实及完整互斥计划列可以更正隔离结果。全写还要求有效归属及明确写入确认。没有这种证据的部分写入继续报告未结。上述故障由 Host 端口注入，无法证明真实 Provider 能返回更正。保留 audit_gaps[1] 为 SOURCE_CONFIRMED_PRODUCT_NOT_RUN。P7.1/P7.2 核实真实 DataShare Provider 与 Rdb 桥的原调用、逐列归属、权限和退出条件。P7.3 继续核实零行、约束、提交时序与资源释放。未改变生产写权、适配器、正式装配和产品通知。
