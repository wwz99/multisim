# 原生账户装配与私有输出参数验证

2026-12-23，对应 A-01/A-02、A-03/A-05/A-06 与 A-11。

Core 原生入口 `CreateNativeSimServiceModule` 先绑定现有 `SimRdbHelper`、控制器事实读取和清理准备，再调用原 SIM 工厂。原 Provider 桥已移入生产源码，Core 和 Host 编译同一份实现。

## Host 验证

- `sim-hyil7bib` 的六项 `RealSimPrimary.MigrationP11T01*` 全部通过。新增用例执行实际控制器、参数读取和原生装配函数，覆盖布局切换、MEP/TSTS、厂商标签读取的默认分支、无效槽、重复绑定拒绝、按槽更新、换槽标记消费与控制器释放。
- `sim-w0gduabx` 的十项 `MigrationP11T01.*` 全部通过，覆盖默认标签、清理列组合、同槽陈旧行与原绑定保护。
- `sim-0ra20e6v` 的全量 Target Host 361 项通过。`sim-6qd4svs1` 的账户移除和换卡、`sim-q67fv8z1` 的卡在位判断均完成 Legacy/Target 双端与 Oracle 比较，差异为零。
- 架构、语言和 43 个 GN 骨架对象检查通过。Host 不验证实际厂商库和设备状态。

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

`SimAccountIpcTest` 已登记到 `tel_core_service_gtest`，使用真实 `CoreServiceProxy`、真实 `CoreServiceStub` 和本进程传输。Mock 仅提供 Stub 后的服务结果。

四项覆盖稀疏账户字段、成功空列表、Stub 业务失败的传输错误映射，以及传输拒绝时保留原输出。这四项尚未在 OpenHarmony 平台构建和执行，不登记原生运行通过。
