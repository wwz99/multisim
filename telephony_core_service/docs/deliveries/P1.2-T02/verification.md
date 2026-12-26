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
