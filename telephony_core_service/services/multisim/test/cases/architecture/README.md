# 多 SIM 架构边界与纯规则检查

## 团队开发模式（2026-12-13 起）

逐文件源码演进回放已在交接基线 `32b201672f3446cb267299365dc6c16c3d152b90` 收口，登记见 [handoff_baseline.json](handoff_baseline.json)。

| 保护对象 | 方式 | 普通业务修改是否需要改它 |
| --- | --- | --- |
| 历史演进证据（各 `*_source_evolution.json`、`source_migration.json`、回放脚本等 67 个文件） | `historical_baseline.py` 校验基线提交与树对象，要求这些文件与基线字节相同，再用基线自带的 `check_structure.py --migration`、`test_structure.py`、`test_comment_evolution.py` 对基线快照重放 | 否。修改即失败 |
| 当前模块边界 | `check_structure.py`：一级目录、GN 归属、`allowed_edge` 依赖方向、public 头、include/target 环、关键类型单一定义 | 新文件只需登记 GN（含 `sim_target_sources.gni`）；新文件归属取自所在 source_set |
| 交接前已有文件的归属和 target 集合 | `SOURCE_GROUPS` 固定已有文件所属 target；未登记的新 GN target 失败 | 否。调整归属或新增 target 属架构变更 |
| 多卡计数与槽号（2026-12-14） | `check_structure.py` 的 `MULTI_CARD_RULES`：Legacy 槽/卡数宏、以卡数命名的常量、字面量槽值、`simLegacySlotId_`/`simLegacySimId_` 稠密运算、目录外读取 Legacy 容量度量、卡数与字面量比较；只匹配名称明确表示数量的写法；负控在 `test_structure.py` | 否。例外 `MULTI_CARD_APPROVED` 按规则、文件、标识逐条登记，属架构变更。文本扫描不证明不存在隐藏的固定数量，行为由[多卡测试](../../../../../docs/SIM_Test_Engineering_Developer_Guide.md#multi-card-tests)覆盖 |
| 标准库和平台依赖 | `check_library_use.py`：C++17 标准头默认可用，平台和第三方头拒绝；线程、等待、时钟、进程、文件、标准流和平台函数由 Clang 报告实际引用，别名、宏和每个条件分支同样检出，注释、字符串和同名业务函数不受影响。规则见[标准库使用](../../../../../docs/MultiSIM_CPP_Coding_Standard.md#standard-library)，负控在 `test_library_use.py` | 否。例外 `APPROVED_USE` 只含 Primary 同步入口，扩展属架构变更 |
| 语言准入、开闭契约、纯规则、GN 编译 | `run_architecture.py` 其余阶段 | 否 |

`run_architecture.py --migration` 和 `test.py architecture` 的用法不变。交接后不得再为普通 Target 修改新增 `*_source_evolution.json` 或扩展回放链。修改 `handoff_baseline.json`、冻结证据、`SOURCE_GROUPS`、`allowed_edge` 或本目录负控须经架构评审（见部件 [AGENTS.md](../../../../../AGENTS.md#team-development)）。

以下为交接前的历史说明，保留原文。


当前物理组织为[五组目录](../../../../../docs/reference_archive/architecture/SIM重构代码目录结构设计方案.md)，本批迁移见[映射及验收](../../../../../docs/reference_archive/migration/SIM_Directory_Migration_20261112.md)。以下有日期的B+/G2a记录保留当时路径；当前运行由SOURCE_GROUPS、source_migration的live destinations及directory_migration_20261112.json精确约束。新增校验要求91个输入全部有Owner，88个C++单元和GN仅允许映射路径字节变化；历史输入摘要不重写。目录白名单拒绝重新引入common/support/integration/startup等顶层代码池。

2026-11-16文档归位及2026-11-30治理：`documentation_migration.json`单独记录模块内带空格旧副本→部件`docs/reference_archive/architecture/SIM重构代码目录结构设计方案.md`，历史清单及SHA保持原文。检查91项历史输入的去向为90项模块文件及1份权威文档，验证权威文档与登记提交字节相同，并拒绝恢复旧副本、权威文档缺失/漂移及未登记模块文档。测试工程冻结快照不改写，工具和本导航的后续摘要由`docs/Test_Architecture_Followups_20261116.json`显式记录；业务、JSON历史清单和证据资产仍保持原校验。

从仓库根目录运行：

```sh
python3 telephony_core_service/services/multisim/test/scripts/run_architecture.py
```

需要 Python 3.9+ 和支持 C++17 的 Clang（可用 `--compiler` 指定编译器）。默认先运行 include/GN 源表静态检查及护栏负控，再编译、链接并执行四套纯规则。编译产物默认放在临时目录并清理；没有测试框架或第三方依赖。

- topology：空位置绑定版本/ABA、装配与目录分离、current/historical投影、字段相关重载、发现/失效顺序、激活请求清理资格。
- runtime_protocol：会话期望生命周期、旧会话预检、窄结果sink、发布顺序与shared_ptr控制块身份；不创建真实生产Manager。
- resource：Checking、完整集合预留、发送前撤销、正常结束、Unknown隔离、查询丢载荷、错误Owner/epoch/fence及伪造租约负控。
- assignment：四种Primary模式及原分支优先级、参数前后位置、未知资源、请求命名空间、完成路由、激活冲突租约与角色资格收尾负控。

这些检查链接真实纯模型，包含关键交错和负控；不创建生产State/File/Controller，也不模拟卡效果成功。PASS只证明这些纯规则，不能替代生产链接、原接口差分、设备结束证据或OHOS测试。

默认入口还编译 `open_closed_contract_rules.cpp`：直接检查当前真实公共头中的SIM/eSIM事件、FileChangeType、PinOperationType、VSIM特殊值和关键厂商函数/文件回调类型。五个负控分别改变仓外公共头副本中的事件插值、PIN/文件枚举顺序、PIN Hook返回类型和Opkey回调签名，要求编译期断言检出。可单独运行 `python3 -B telephony_core_service/services/multisim/test/cases/architecture/check_open_closed_contracts.py`。平台头仅复用systemtest编译声明；这是L1声明护栏，不运行SIM业务，不证明虚表槽、真实厂商导出、CFI、目标ELF布局或跨SO对象唯一性。

需要进一步验证目录和源码边界时：

```sh
python3 telephony_core_service/services/multisim/test/cases/architecture/check_structure.py --migration
python3 telephony_core_service/services/multisim/test/scripts/run_architecture.py --with-gn --migration
```

`--migration` 依赖 source_migration.json 指定的已提交基线历史，核对全部 73 个原文件去向、类型定义及实现 token 顺序；普通边界/规则检查不需要该历史。清单还记录每个文件的职责、实现状态和目标 GN 范围。

`--with-gn` 另需 GN/Ninja，会检查所有头/源的独立语法及合并头 TU，并从 gn/.gn 独立入口执行 `gn gen --check` 与 Ninja 全骨架对象构建。可用 `--output <仓库外路径>` 保存产物。没有产品库链接或生产启动；所有骨架 target 均为 testonly；已合入 main 的 G2a 根产品源表另显式列入只读 query/binding 候选，未依赖骨架 target，产品链接仍待独立准入。

边界扫描覆盖纯值/协议/机制、types/contracts/domain/cases/adapters、跨 Owner 私有 include、GN public/deps 可达性、入口源集合覆盖、include/target 环和关键类型单一定义；无法解析的宏 include 或动态 GN 列表明确失败。test_structure.py 以临时副本实际注入违规依赖等反例，覆盖检查器自身。详细模块图、保留项和覆盖限制见[源码 README](../../../README.md)。

修订 B+ 迁移：物理目录改为 account/card_selection/card/device/integration/support，逻辑24个source_set及允许边保持。SOURCE_GROUPS 显式列出各逻辑集合，未知文件失败；不能因同父目录放松分层。source_migration.json 保留73文件原始溯源及layout_history，当前layout_revision覆盖输入HEAD的全部88文件（M路径移动86项、S构建/导航2项），记录Owner、target和测试影响。卡应用会话在card/state，资源在device/resource，catalog在support。

G2a B+ 增量保留上述24个source_set，另加无业务依赖的 `readonly_query` testonly 叶子（共25个）。Query/HostPort 只封装旧读源，不得 include T/A/SimCardRuntime 实现；负例实际注入 Account Service、SimCardRuntime 依赖验证拒绝。source_migration.json 的 `additions` 保留 integration/api 下两文件的历史 application/query 来源、固定提交及摘要，检查非预处理 token 等值；原73文件和88项 layout_revision 不重写。当前完整集合为90文件/88个C++单元。GN 对旧图保持精确比较，仅允许这一叶子及 skeleton 的对应依赖；此处不验证完整产品源闭包、Feature 或运行身份。
