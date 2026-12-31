# P3.1-T02 组件验证记录

规则版本为 2026-12-20.1。风险记录为 P31T02-LD-23-01、P31T02-LD-32-01、P31T02-LD-33-01。以下为提交前 Linux Host 聚焦实测，完整提交的重跑结果另记入迁移变更记录。

## 入口和责任

旧端从 CoreServiceSim 的系统应用、权限和 Manager 检查进入 SimManager::SetActiveSimSatellite，再到 MultiSimController::SetActiveSimSatellite。对照普通入口、InitActive 的强制调用、主卡复查及 TelephonyExtWrapper 的两个可空符号。Radio 初始化、主卡设置、STK 用户确认、槽映射各有独立入口，不在卫星激活中调用。原公开入口、载入厂商库及其存活期均由原宿主负责。

Account 在 SimActivateUseCase::StartSatelliteActivation 复用原步骤、会话、拓扑提交、进度与等待者。卫星只更新账户，不能据此制造设备效果或释放设备容量。普通激活和启动强制恢复仍经原设备端口。Host 使用真实 SimActivationHookAdapter 和两个可控同步调用目标，未载入产品库。

## 聚焦实测

- [LD-23/terminal] AccountProviderHost.MigrationP31T02SatelliteEffects 覆盖拒写、缺行、强制及重载。越界时写库及 Current 已生效，Legacy 进度为 1。MigrationP31T02.PreservesCharacterizedBehavior 验证同样返回及已写效果，Target 只清原进度至 0。两端各自断言该位，双端共同输出不包含此处的终态位。四次卫星调用均未发送 RIL 激活。真实搜网看到的 Radio 开关次数仍需产品联验。
- [LD-23/inflight] DeviceRecovery 实测一次普通强制发令、一次未知结果交接及一次释放。未结束时卫星重试被拒，迟到重复结果不清新请求进度。CapacityDrain 用原步骤驱动真实资源屏障，未知阻止排空，确认应用后转占用，确认未应用后归还，旧 fence 不能释放新占用。Account 和 Device 在 Host 分别核对，SimModule 只公开容量查询，未从产品模块注入未结算激活，DeviceEffectsUnresolved 集成复验留给接线阶段。
- [LD-32/sparse] SparseRecovery 在槽 17、订阅 102 上按键更新双视图，邻槽 0 的订阅 101 不变。确认写入且返回 0 时成功，只有账户通知。
- [LD-32/partial] PreservesCharacterizedBehavior 观测到拒写未改缓存，真缺行保留库与 Current 且无成功钩子、通知。MissingStore 区分空端口和强制路径。ReplacementDuringWrite 在写入期间换卡，旧库效果保留，新卡两视图未变。
- [LD-32/retry] UnfinishedWrite 的写库重入及未决重试只产生一次原始写入，错误步骤或订阅不能解除隔离。两个线程同时确认只有一个成功，停止后无新接纳。VendorHooks 实测普通成功两次子状态、一次最终钩子，强制各一次，普通拒写保留首次子状态。OptionalPorts 验证缺符号仍完成原通知计划。
- [LD-33/absent-id] SparseRecovery 分别验证非法 Manager 槽、直接强制非法槽、无卡 eSIM 和在位身份未读。未读时两种卫星模式均报参数无效，不写库、不发令、不通知。
- [LD-33/recovery] SparseRecovery 在身份读取后仅写恢复的订阅一次。PreservesCharacterizedBehavior 重载 Historical 后显式调用成功，未自动补写。没有将旧端未初始化占位值当作测试预期。

## 复核与边界

对照函数头、同步借用、写入顺序、锁外重验和未决释放条件。Legacy 用例在恢复后等待主卡复查线程结束再销毁对象。未改变厂商 ABI、公共 API、GN 依赖、产品装配或写权。真实设备上限、组合、搜网、真实主卡冲突策略和厂商库留待独立 T4 与 P7.1、P7.3 核验。
