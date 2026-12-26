# P1.2-T02 账户重载核验

## T1 旧端调用链

以基线 `421da59dfde0` 的任务卡 30 个定义为起点。下列文件名除 Core 入口外均在 `services/sim/src/`。

- `multi_sim_controller.cpp` 第 235、282、425、474、526 行和 `multi_sim_monitor.cpp` 第 324 行。非法槽、已加载或未在位不启动初始化。写库锁内查 ICCID，查询失败、eSIM 与槽不符或写返回 -1 时退出。原行按槽布局决定标签写集，单槽还写角色列。插入经 `sim_rdb_helper.cpp` 第 97 行，空 helper 返回 -1。扩展重置结果不改前次成功。Current 失败中止初始化，Historical 的结果不参与判断。随后按激活状态强制设置，号码失败不阻止主卡处理。Monitor 仅对失败限次重试，成功先置已加载，观察者存在时再通知和上报。
- `sim_rdb_helper.cpp` 第 465、492 行分别读全表与槽大于 -1 的行。Current 创建连接可回退一次。空游标为 -1，读取结束关闭游标并释放 helper。游标迭代结束与中途错误没有独立完整性标志。`multi_sim_controller.cpp` 第 742、768 行各自先查询再持锁换表。非零结果不换表，各自按开关和剩余次数安排保护重试，返回值只与 -1 比较。成功空表会清空。第 795、826 行按槽投影空位和按行数排历史，CD-04 仅纠正稀疏历史丢行。
- `multi_sim_monitor.cpp` 第 388 行在 ABSENT 或调制解调器初始化完成后的 UNKNOWN 路径依次清文件、忘记槽、读两表、重置加载和重试状态，再通知。切主卡中的另一 UNKNOWN 只清文件及加载态。`multi_sim_controller.cpp` 第 136、151 行区分全表和单槽清理，映射、MEP、布局、第三槽及历史标志分别决定标签与激活写集。
- `services/core/src/core_service_stub.cpp` 第 820 行写回失败报 ERR_FLATTEN_OBJECT。Core 缺 Manager 和 Manager 读租约失败返回 LOCAL_PTR_NULL，EXT 优先，缺 Controller 返回 TELEPHONY_ERROR。Controller 第 897、915、1220、1270 行分别核对首条激活反查、拒传隐私下仍可取 ID 的账户查询，以及先清输出再验无符号槽界的内部入口。空位未定义 ID 无兼容承诺。
- Controller 第 550、598、2181、2191 行区分 eSIM 插入成功后的全表读、按 ID 只匹配历史 eSIM、设备事实和占位展示。展示校验槽，查询失败提前退出，隐藏按前缀包含清标签，写失败也先重载历史再查键。Manager 第 1608 行经在位、Controller 和状态管理器检查后标记映射，`sim_state_manager.cpp` 第 632 行与 `sim_state_handle.cpp` 第 1206 行合成缺卡，不代表物理拔出。
- `card_file_detect_manager.cpp` 第 127、148 行拒空 ICCID，查询失败或未命中走插入。物理编码 0、1 对应标签 1、2，其他编码仅插入时置 -1。空文本和零 MNC 长度不写，写返回 -1 才报错。全查成功追加，失败保留输出。`sim_manager.cpp` 第 70 行先建探测对象再创建 Controller，因此正常装配下探测写不立即重读。后续独立重载才改变视图。
- `multi_sim_monitor.cpp` 第 645 行在回调租约内按用户及 DataShare 就绪状态检查注册、更新用户和记下最后 ID。该入口没有给 Controller 的两次查询附用户票。Host 测试在旧游标采样后同步触发用户事件，并验证记录确已更新。固定 URI 的替身仅模拟后续行内容变化。

## 保留缺口

按用户方案 2，**同一实例内切换源用户时让 Current 和 Historical 的在途旧读共同失效仍未实现**。交给 P6.4-T02（用户切换、重连和诊断）跟进。`services/multisim/account/account_types.h` 第 35–40 行只关联视图、尝试号和运行代次。`topology_service.cpp` 第 783–824 行按视图发票与验票。只重读一侧不会撤销另一侧在原代次下的合法票。Store 位置只能比较同一来源中的先后。后续需在真实用户切换入口与两视图发布点之间验证共同失效，覆盖只重读一侧、旧结果最后到达及角色交付。本卡不修改这两个文件，不把不同运行代次的拒收或 Legacy 事件刻画计为该分支完成。

## T2 刻画结果

基线加本卡 LD-28 追加，Linux Host 的 `sim_primary_slot_real_test` 通过。使用 `test.py run --backend legacy --target sim_primary_slot_real_test --full-evidence`，精确过滤器及依赖见任务命令和外部报告。三个已有 RealSimPrimary 重载测试通过。新增 `AccountProviderHost.MigrationP12T02PartialViews`、`AccountProviderHost.MigrationP12T02UserSwitchDuringQuery` 各自单跑和合跑均通过。五行按 Current 返回、Historical 返回、Current 标签、Historical 标签、反查槽号记录，实测依次为 `1/1/2/2/1`、`1/0/3/2/1`、`0/1/3/4/1`、`1/1/5/5/1`、`1/1/-/5/-1`。用户事件用例检查用户 101 已登记，Current 为 before，Historical 为 after。此用例独立于 Both，防止把旧端暴露旧数据的现象当成目标产品要求。

## T3 Host 验证

T2 为 `7f64c7105346c6c46da9dd3b4bb43bfbd6221727`，被测 T3 为 `26fa6a460346f7d1b606608485f0370de3fef5ed`。T3 复用基线实现，添加六项针对真实 Account 与 Role Assignment 的 Host 测试。没有生产代码改动，没有新增依赖或第二写者。现有 `SimModule::ReloadAccounts` 经调用租约转发，`SimTopologyService::ReloadAccounts` 锁外读 Store，`AcceptAccountReload` 在 Account 提交锁下核对尝试、成员和字段，再锁外交给角色服务按独立版本接纳。每次原子校验的单位是单个视图的输入快照。两次读可分别成功或失败，角色接纳也有独立结果。

| 断言 | 实测 |
| --- | --- |
| `PartialViews` | 同一绑定依次经历成功、Historical 失败、Current 失败、恢复、成功空 Current。两次返回、标签和反查与 T2 五行一致，10 次读、0 次重写。 |
| `LaterAttemptWinsInEachView` | 两个视图的票交错，后发先至。两个旧票与重复票即使带更高位置也不能回滚名称和四列角色。 |
| `IncompleteAndForeignImagesConsumeOnlyTheirTicket` | 两侧逐一注入不完整行集、尾行身份冲突、运行代次不符及采样视图错误。拒收后不能用原票补交，原首行与角色保持。 |
| `DiscoveryCompetesWithBothSnapshots` | 写前匹配订阅 41。写在 Store 等待回执时，两侧只保护该卡位置、激活和标签。名称可前进，邻卡 101 标签可更新，角色不提前发布。确认位置 5 后标签为 7。位置 4 的读仍可带来合法名称，不能回滚标签或重发角色。 |
| `FieldAndRoleCoverageAreIndependent` | 位置 4 的无效标签不置顶该列。位置 3 只更新标签。缺角色覆盖的读可推进账户，完整新图像再更新角色。 |
| `IncomparableStoreAndFailedSuccessor` | 同身份不同 Store 来源的较大位置无法覆盖已保护列和角色。后发读失败时即使 Legacy 布尔值为真，也不能让旧票重新发布。 |
| 既有回归 | AF2Reload 覆盖待决资料、删除与墓碑、角色回执、在途读与 Stop/Drain。MultiCardEvolution 覆盖稀疏槽、端点与容量、旧会话、角色及协议成员独立性。 |

并发测试仅用一次写入和两次受控读安排交错。写线程持有观察值并借用服务，主线程先解除阻塞再汇合，清除 Store 回调后才退出夹具。无持锁外调、延时猜测或测试专用生产接口。复核了新增辅助函数的 Doxygen、参数与结果、回调借用期、测试流程和共享文件追加范围。业务实现、公共签名、ABI、IDL、Golden、兼容批准及产品写权未改。

### 报告

报告根目录为 `/home/wwz/coreService/coreService20261228/.sim-flow-runtime/reports/sim-reports-p1-2-t02`，以下正式命令都退出 0，报告中 `uncommitted_files` 均为空。四个 Both 场景共 91 行，双端结果和 Oracle 均通过。变体在私有副本运行，核对了每个变体的基准、指定业务断言失败与恢复三次结果，均有有效 XML。沿用旧的历史缺陷证明，本轮没有执行 replay。

| 运行 | 结果 | 相对报告路径 |
| --- | --- | --- |
| `both-reload` | 部分失败与空表 5 行 | `both-reload/sim-4r1ccwul/result.json` |
| `both-discovery` | 占位 5 行，探测 4 行 | `both-discovery/sim-xmbbalgt/result.json` |
| `both-removal` | 拔插和恢复 77 行 | `both-removal/sim-bzxei0yn/result.json` |
| `target` | 65 例 | `target/sim-sdx9ri1z/result.json` |
| `legacy` | 5 例 | `legacy/sim-jk35wfsh/result.json` |
| `tsan` | 65 例，无竞态报告 | `tsan/sim-ixtyzip3/result.json` |
| `all-target` | 476 例，8 项执行审计 | `all-target/sim-qyy5q2dv/result.json` |
| `all-legacy` | 243 例，9 项执行审计 | `all-legacy/sim-plla57b_/result.json` |
| `integrity` | 文档与完整性通过 | `integrity/sim-9q3n2ssp/result.json` |
| `mutation-target` | 4 项命中并恢复 | `mutation-target/sim-hk54pn_f/behavior-mutate/result.json` |
| `mutation-legacy` | 2 项命中并恢复 | `mutation-legacy/sim-23ht3k6w/behavior-mutate/result.json` |

独立架构与 GN 检查通过，见 `architecture.log`。含结构、语言、冻结历史、负控、运行协议及 GN 的 47 步编译。八项静态检查见 `static-code.log`。原始构建和可执行文件身份在各报告的 `build`、`cases` 和配套日志中。

| 关键 ELF | SHA-256 |
| --- | --- |
| `build/sim_primary_slot_real_test` | `2fb57948c510ebc94e4cc3a8f1f2a25b2693a8c77504688099a0b63b552c8414` |
| `build/sim_test_target_host` | `a695c3f5fa196d85de68abbe9d854cea3642eece3a40d41f569a6ba9bd4d16b3` |
| `tsan/tsan/build/sim_test_target_host` | `28e1b3edc183241e1b31bac76881732fc78a7ed12f9fc911895d7bcc5c9a947b` |

### 复跑方式

从部件根在被测提交执行。每次报告目录中的 `sim-*` 由运行器生成。变体登记采用下层 `behavior-mutate/result.json`。测试只覆盖 Linux Host，未执行原生产品、真机、生产接线或写权切换，T4 由独立会话处理。风险边界和 T2 干净提交的重跑见[用户事件报告](user_event.md)。

```bash
R=/home/wwz/coreService/coreService20261228/.sim-flow-runtime
export TMPDIR="$R/tmp/p1-2-t02"
S=services/multisim/test/scripts
O="$R/build/out-p1-2-t02"
P="$R/reports/sim-reports-p1-2-t02"
deps=(--jobs 3 --gtest-root /home/wwz/sim-host-deps/googletest --openssl-root /home/wwz/coreService/multisim/.host-deps/openssl-root --runtime-root /home/wwz/coreService/multisim/.host-deps/runtime-root)
env -u SIM_GOVERNANCE_TRUSTED_BASE python3 -B "$S/test.py" run --backend both --target sim_primary_slot_real_test sim_test_target_host --filter SIM-ACCOUNT-RELOAD-PARTIAL-VIEWS --full-evidence "${deps[@]}" --out "$O" --output "$P/both-reload"
env -u SIM_GOVERNANCE_TRUSTED_BASE python3 -B "$S/test.py" run --backend both --target sim_primary_slot_real_test sim_test_target_host --filter SIM-DISCOVERY- --full-evidence "${deps[@]}" --out "$O" --output "$P/both-discovery"
env -u SIM_GOVERNANCE_TRUSTED_BASE python3 -B "$S/test.py" run --backend both --target sim_primary_slot_real_test sim_test_target_host --filter SIM-ACCOUNT-REMOVAL-REPLACEMENT --full-evidence "${deps[@]}" --out "$O" --output "$P/both-removal"
env -u SIM_GOVERNANCE_TRUSTED_BASE python3 -B "$S/test.py" run --backend target --target sim_test_target_host --filter 'MigrationP12T02.*:MigrationP12T01.*:AF2Discovery.*:AF2Reload.*:MigrationP11T03.*:MultiCardEvolution.*' --full-evidence "${deps[@]}" --out "$O" --output "$P/target"
env -u SIM_GOVERNANCE_TRUSTED_BASE python3 -B "$S/test.py" run --backend legacy --target sim_primary_slot_real_test --filter 'AccountProviderHost.MigrationP12T02*:RealSimPrimary.*Account*Reload*:RealSimPrimary.SparseAccountsKeepTheirIdentityAfterProviderSlotRebind' --full-evidence "${deps[@]}" --out "$O" --output "$P/legacy"
env -u SIM_GOVERNANCE_TRUSTED_BASE python3 -B "$S/test.py" all --backend target "${deps[@]}" --out "$O" --output "$P/all-target"
env -u SIM_GOVERNANCE_TRUSTED_BASE python3 -B "$S/test.py" all --backend legacy "${deps[@]}" --out "$O" --output "$P/all-legacy"
env -u SIM_GOVERNANCE_TRUSTED_BASE python3 -B "$S/test.py" integrity "${deps[@]}" --out "$O" --output "$P/integrity"
env -u SIM_GOVERNANCE_TRUSTED_BASE python3 -B "$S/test.py" mutation --filter BV-REMOVAL-KEEPS-CACHE:BV-REPLACEMENT-KEEPS-MAPPING "${deps[@]}" --out "$O/legacy" --output "$P/mutation-legacy"
env -u SIM_GOVERNANCE_TRUSTED_BASE python3 -B "$S/test.py" mutation --filter BV-TARGET-REMOVAL-SKIPS-STORE:BV-TARGET-DISPLAY-HIDE:BV-TARGET-DETECTION-LABEL:BV-TARGET-RELOAD-DROPS-EMPTY "${deps[@]}" --out "$O/target" --output "$P/mutation-target"
env -u SIM_GOVERNANCE_TRUSTED_BASE python3 -B "$S/test.py" run --backend target --target sim_test_target_host --filter 'MigrationP12T02.*:MigrationP12T01.*:AF2Discovery.*:AF2Reload.*:MigrationP11T03.*:MultiCardEvolution.*' --full-evidence --sanitizer tsan "${deps[@]}" --out "$O/tsan" --output "$P/tsan"
python3 -B "$S/run_architecture.py" --with-gn --migration --output "$R/arch/sim-arch-p1-2-t02"
python3 -B $S/check_cpp_naming.py
python3 -B $S/check_test_naming.py
python3 -B $S/test_flow_catalog.py --check
python3 -B $S/update_case_sources.py --check
python3 -B $S/target_sources.py
python3 -B $S/check_document_references.py
python3 -B $S/task_board.py --check
python3 -B $S/task_board.py --check-decisions

# After recording the reports and committing the ledger, verify the compatibility claim.
python3 -B "$S/behavior_evidence.py" check --task P1.2-T02
python3 -B "$S/behavior_evidence.py" admit --task P1.2-T02 --report "$P/both-reload/sim-4r1ccwul/result.json" --report "$P/both-discovery/sim-xmbbalgt/result.json" --report "$P/both-removal/sim-bzxei0yn/result.json" --report "$P/mutation-target/sim-hk54pn_f/behavior-mutate/result.json" --report "$P/mutation-legacy/sim-23ht3k6w/behavior-mutate/result.json"
```
