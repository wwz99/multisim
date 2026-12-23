# 原生账户装配与私有输出参数验证

2026-12-23，对应 A-01/A-02、A-03/A-05/A-06 与 A-11。

## 当前装配边界

已撤销 `162677c1c` 对旧控制器、默认 Core 构建、公共 Mock 和上游单测构建的五处修改。默认 Core 沿用原有实现。账户适配器仅编入 MultiSIM 的 Host 和原生测试目标，产品未选用替换图。

账户适配器的[声明](../../framework/internal/host/primary/sim_account_platform_adapter.h)与[实现](../../framework/internal/host/primary/legacy_account_store_provider.cpp)位于 MultiSIM 测试工程。Host 与原生测试复用同一份实现，默认 Core 构建无新增依赖。

`BindNativeSimAccountStore` 在未注入设备读取器时安装原生实现。每次读取 `persist.ril.sim_switch`、`const.ril.sim.esim_support_mep`、`persist.telephony.tsts_mode` 和 `persist.telephony.is_simslots_mapping`，复用 `MultiSimHelper::IsEsim` 的 ATR 与 LSI 判定和厂商标签读取。显式设备端口仍优先。缺失数据库或重复绑定会失败。遇到不支持的布局或已经失效的外部读取器，Account 不生成默认写计划。

## 外部换槽与账户清理

旧链路为 `CoreManagerInner::NotifySimSlotsMapping` → `SimManager::NotifySimSlotsMapping` → `SimStateManager` → `SimStateHandle`。旧 Manager 对有卡槽设一次性标记再通知缺卡。监视器触发 `MultiSimController::ForgetAllData`，控制器在调用数据库前清标记。系统换槽进行中的 PROP 另行控制是否更新激活列。

Target 私有服务入口复用现有 Manager 方法。Card 在原会话上发布缺卡并撤销绑定，Account 保存该槽此次通知的序号。模块在释放 Card 锁后转发清理，调用返回值表示通知是否被接纳。清理只匹配原序号，新卡绑定使旧清理失效。写库失败不恢复已使用的标记。MEP 从 Current 视图读取拔卡前的 eSIM 属性，避免 ATR 已消失时误清标签。普通清理允许更新激活列时，沿用原数据库把该列写为 ACTIVE 的行为。

- `RealSimPrimary.MigrationP11T01NativeAccountReadsLiveProperties` 用变化的 PROP 验证同一实例可读到新值，拒绝不支持的布局。
- `RealSimPrimary.MigrationP11T01NativeStorePreservesHostDeviceFacts` 验证显式读取器、稀疏槽 9、依赖存活和 Provider 谓词。
- `AF2Module.RemapRetiresOnlyTheNotifiedCard` 覆盖模块入口、重复通知、无效槽和邻槽保护。`MigrationP11T01.DeviceFactsDriveLabelsAndSlotWideRemoval` 覆盖失败重试、换卡后迟到清理和 MEP 缓存。

本次 Legacy Host 全量 216 项通过（`sim-t0256fev`），Target Host 全量 401 项通过（`sim-_khvn94l`）。双端 36 个可比场景均通过 Oracle（`sim-e5o71r7g`）。这三份本机工作树报告只验证 Host，默认 Core 没有启用替换图。

## 上一轮验证（本次补充前）

- 以 `c2f617b0e` 为参照，整个 `services/sim/` 目录没有差异。对上述五个文件逐个比较原始字节，结果一致。原生账户适配器两个 Host 编译对象的符号表中均没有 `MultiSimController`。
- 重建后的 Legacy 测试程序中 6 项 `RealSimPrimary.MigrationP11T01*`、Target 中 10 项 `MigrationP11T01.*` 均通过。双端报告 `sim-vq_iiwyf` 覆盖 `SIM-ACCOUNT-CARD-PRESENCE` 和 `SIM-ACCOUNT-REMOVAL-REPLACEMENT`，两项均通过 Oracle 比较。
- `sim-fs0n0mk7` 完整性门禁通过，`sim-q0h49grh` 工程自测 329 项通过。同步检查使用从上游取得的原始 Git 对象，未更新受保护记录。结果仅适用于本地工作树。

## 私有输出参数

以正常用例 `RealSimPrimary.MigrationP11T01InternalTargetResolution` 驱动 `SetShowName`。使用 GDB 的入口及返回断点观察真实 `MultiSimController::GetTargetSimId`，未增加生产测试接缝或更改访问权限。

仅将原 `multi_sim_controller.cpp` 以 `-O0 -g -fno-inline` 编译，并在隔离的调试归档中替换该对象。其他对象与测试入口来自正常 Host 构建。原用例和调试断言均通过。

| 调用顺序 | 输入槽 | 返回值 | 输出 simId |
| --- | --- | --- | --- |
| 1 | -1 | ARGUMENT_INVALID，83886082 | 0 |
| 2 | 0，缓存尚空 | ARGUMENT_INVALID，83886082 | 0 |
| 3 | -1，加载后 | ARGUMENT_INVALID，83886082 | 0 |
| 4 | 3，加载后越界 | ARGUMENT_INVALID，83886082 | 0 |
| 5 | 0，已加载 | SUCCESS，0 | 7 |
| 6 | 1，已加载且未激活 | SUCCESS，0 | 101 |

## 原生 IPC 用例

[SimAccountIpcTest](../../cases/internal/sim_account_ipc_test.cpp) 已登记到 MultiSIM 独立目标 `sim_test_device_account_ipc`，使用真实 `CoreServiceProxy`、真实 `CoreServiceStub` 和本进程传输。用例继承现有的 `MockCoreServiceStub`，只替换账户列表的服务返回。

四项覆盖稀疏账户字段、成功空列表、Stub 业务失败的传输错误映射，以及传输拒绝时保留原输出。这四项尚未在 OpenHarmony 平台构建和执行，不登记原生运行通过。
