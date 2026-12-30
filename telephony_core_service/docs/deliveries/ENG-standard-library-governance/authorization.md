# C++ 标准库准入治理：架构负责人授权

架构负责人于 UTC 2026-12-30T02:45:10Z 在任务书《优化 MultiSIM 架构门禁中的 C++ 标准库准入规则》中给出下面的授权，任务编号为 `ENG-standard-library-governance`。
任务书由架构负责人直接发给编写会话。原始消息保存在执行交付的电脑上，是会话记录 `8c4886b6-7ca3-45c8-ae8d-ba07f436407c` 中提到该编号的第一条用户消息。

架构规则文件的批准登记为围栏异议 `FO-03`，只包含下面六个文件。`check_library_use.py` 和 `test_library_use.py` 是本专项要新增的检查器及其正反向测试。

- `telephony_core_service/services/multisim/test/cases/architecture/check_structure.py`
- `telephony_core_service/services/multisim/test/cases/architecture/test_structure.py`
- `telephony_core_service/services/multisim/test/cases/architecture/check_library_use.py`
- `telephony_core_service/services/multisim/test/cases/architecture/test_library_use.py`
- `telephony_core_service/services/multisim/test/cases/architecture/README.md`
- `telephony_core_service/docs/MultiSIM_CPP_Coding_Standard.md`

具体文件由编写会话按任务书第 2 节的范围列出，任务书只写了类别。其他文件的改动按现有规则交付，不使用这项批准。

## 授权原文（任务书第 2、3 节，未改动）

> 2. 架构负责人授权
> 本次任务定义为独立的架构治理专项，任务编号建议为：
>
> ENG-standard-library-governance
>
> 我明确批准本次专项在以下范围内调整受保护的架构规则：
> - C++ 标准库头文件准入规则。
> - 与标准库使用相关的架构行为检查。
> - 对应的架构门禁正向、反向测试。
> - 相关编码规范、架构设计和开发指导文档。
> - 为完成本次专项所必需的授权登记及任务状态记录。
> 请按照现有仓库治理机制，将本次授权登记到相应的架构裁决或围栏异议记录中，保留授权来源、具体文件范围、修改原因、风险分析及验证证据。若现有机制要求先在可信基线中登记批准，则先完成授权登记，再单独提交规则调整。
>
> 本次授权不包含：
> - 放宽模块依赖方向。
> - 修改现有业务职责归属。
> - 修改 Legacy、Oracle、Golden 和已批准的行为差异。
> - 降低现有测试验收标准。
> - 修改历史冻结证据。
> - 绕过交付工具、独立审核及权限治理机制。
> - 改变业务对外行为。
> 3. 核心治理原则
> 本次调整遵循以下原则：
> 允许开发人员充分使用 C++ 标准库提供的通用编程能力，架构围栏重点约束可能破坏架构职责、生命周期、并发模型、资源管理和平台独立性的实际行为。
>
> 具体要求：
> 1. 通用编程能力默认允许。
> 2. 具有架构影响的能力按职责和使用场景约束。
> 3. 平台相关依赖严格控制。
> 4. 优先检查实际违规行为，避免仅根据头文件名称判断架构违规。
> 5. 不要求业务开发人员为了引入普通标准库而申请架构裁决。
> 6. 不鼓励开发人员为了通过门禁自行重复实现标准库已有功能。
> 7. 不为每个业务任务、业务目录或业务文件增加独立的放行例外。
> 8. 保持规则简单、明确、可解释、可自动验证，适合 AI 辅助开发。

## 授权原文引用的设计要求（任务书 5.1 到 5.4、6.1、6.2，未改动）

> 5.1 通用标准库默认允许
> 在项目实际采用的 C++ 标准版本、工具链和 Host/OHOS 构建能力范围内，允许使用常规标准库能力。
>
> 包括但不限于：
> 分类    示例
> 基础类型    cstdint、cstddef、limits、type_traits
> 字符串    string、string_view、sstream
> 顺序容器    array、vector、deque、list、forward_list
> 关联容器    map、set、unordered_map、unordered_set
> 容器适配器    queue、stack
> 算法    algorithm、numeric、iterator
> 数学运算    cmath、cstdlib
> 内存管理    memory、utility
> 通用类型    optional、variant、tuple、any
> 函数对象    functional
> 时间表达    chrono
> 基础同步    mutex、atomic、shared_mutex
> 以上为分类示例，不得简单复制成另一份不完整的白名单。
>
> 应建立完整、可维护、与当前 C++ 标准版本匹配的标准库识别机制。
>
> 允许引入头文件不代表自动允许该头文件提供的所有行为。例如允许 <cstdlib>，仍应遵守项目对进程控制、资源管理及不安全调用的限制。
>
> 不得将任意尖括号头文件直接视为标准库。
> 5.2 时间相关能力
> 明确允许业务代码使用 <chrono>，包括：
> constexpr auto PIN_TIMEOUT = std::chrono::seconds(20);
>
> const auto timeout = std::chrono::milliseconds(500);
>
> const auto duration =
>     std::chrono::duration_cast<std::chrono::milliseconds>(value);
>
> 对于以下行为，根据现有架构设计进行分类管理：
> - 直接读取系统时钟。
> - 自行创建定时器。
> - 自行实现超时调度。
> - 在业务线程中阻塞等待。
> - 绕过已有的请求生命周期和超时管理机制。
> 不得因为需要限制上述行为而整体禁止 <chrono>。
>
> 保留现有 Primary 同步入口已经明确批准的时间及等待机制。
> 5.3 并发、线程与调度能力
> 重点分析并约束以下行为：
> std::thread
> std::jthread
> std::async
> std::this_thread::sleep_for
> std::this_thread::sleep_until
> std::condition_variable
> std::condition_variable_any
>
> 以及相关的阻塞等待、线程分离和异步执行行为。
>
> 治理目标包括：
> - 防止业务模块擅自创建独立线程。
> - 防止绕过现有事件调度机制。
> - 防止业务模块自行引入不可控的阻塞等待。
> - 防止破坏 Stop、排空、取消和资源释放机制。
> - 防止异步任务生命周期脱离原有模块管理。
> 对于正常的数据同步和互斥保护，遵循现有并发规范，不做无依据的全面禁止。
>
> 对于 wait()、get() 等普通业务代码中也可能存在的同名函数，禁止通过简单字符串匹配进行全局拦截。
> 5.4 平台及系统依赖
> 继续严格控制以下依赖：
> - POSIX 线程及系统调用。
> - Linux 专有接口。
> - OpenHarmony 平台专有接口。
> - 未授权的第三方库。
> - 文件系统、网络、进程及其他外部资源操作。
> - 可能破坏 Host 独立编译能力的接口。
> 即使某些能力属于标准库，也需要根据其实际架构影响判断是否需要限制。
>
> 不得因放开标准库而导致业务层可以绕过 Adapter、Port 或 Infrastructure 直接访问外部资源。

> 6.1 保留现有架构保护能力
> 以下检查必须继续有效：
> - 一级目录约束。
> - GN target 归属。
> - 模块间依赖方向。
> - 跨 Owner 私有头文件引用。
> - GN public 头文件可见性。
> - include 循环依赖。
> - GN target 循环依赖。
> - 关键类型唯一定义。
> - 多卡数量及槽位硬编码检查。
> - 历史基线和冻结证据检查。
> - 已有生命周期及并发约束。
> 本次修改不得影响上述检查的有效性。
> 6.2 合理选择技术实现
> 综合考虑现有 Python 检查器、Clang 能力、执行耗时和维护成本，自主选择实现方案。
>
> 要求：
> - 对能够准确识别的违规行为实施自动化检查。
> - 对需要 C++ 语义分析的规则，优先评估已有工具链能否可靠支持。
> - 避免使用大量脆弱的正则表达式模拟 C++ 语法分析。
> - 避免注释、字符串、命名空间和同名业务函数产生误报。
> - 考虑类型别名、命名空间别名、间接引用等情况。
> - 不得因为新增检查显著增加日常交付耗时。
> - 如果实际行为暂时无法可靠识别，保留必要的头文件限制或其他等效保护，并明确说明局限性。
> 禁止以降低检查能力为代价实现标准库放开。
