# 2026-12-19 单任务开发与文档一致性复核

本轮比较 [6e1bc4936](https://github.com/zjuluowu/multisim/tree/6e1bc4936c08f2f7a35d70cdd03e300218673b48/telephony_core_service) 和[文档与工具提交 c71b2d6f4](https://github.com/zjuluowu/multisim/commit/c71b2d6f4abb0b3f4d2a67bf80cdbe31eeb59cfd)。[上一轮记录](https://github.com/zjuluowu/multisim/blob/6e1bc4936c08f2f7a35d70cdd03e300218673b48/telephony_core_service/docs/reference_archive/execution/SIM_Migration_Change_Report.md)可按原提交追溯。当前任务从[单任务入口](../../README.md)查询，以下数字仅描述复核时的快照。

## 修订和证据

- 移除 67 张卡中 268 段重复的阶段提示词，保留原键并指向统一提示词。任务板生成准入和统计，架构快速指南解释职责，执行状态只说明里程碑、生产写权和证据边界。更早的时间线和长篇教学示例在原文位置保留固定版本入口。
- 对比台账 JSON，排除日期、任务 prompts、统一提示词说明和 DECISION_REQUIRED 分类说明后结构和值相同。原始 25 项按可信规则分为 L1 七项、L2 四项、工程权限两项、可分步取证四项、L3 八项。没有新批准。12 张可领取卡中仅 P2.4-T01 有部分 T3 开放，领取前仍须核对具体范围。整卡验收为零，九个写权单元仍由 Legacy 承担。
- 按文件、行号与短符号核对去重后的任务 Legacy 定位 276 处、行为定义 302 处、Target 反向映射 906 处。另核 47 个裁决定位，8 个指向函数体内相关分支。核实 148 个登记测试名可在测试声明或流程索引中找到。182 条去重后的 test.py 命令经参数解析器检查。静态定位和参数检查不能证明断言正确、用例可在指定产品执行或业务兼容。
- 共享工具只增加查询、参数校验和展示，新增回归检查，未改生产代码、Oracle、断言、正式批准、任务权限和准入算法。变更检查相对上述基线返回 2，涉及分类说明、开发指南、共享工具和门禁自测，须由架构与测试维护角色复核。此记录不代替评审。

## 150K 窗口实测

用 gpt-tokenizer 的 o200k_base 编码估算，按 UTF-8 原文计数。不同模型会有差异。每张卡只拼接一次提示词，各段用一个换行连接。

| 读取范围 | 67 张卡中位数 | 最大值 |
| --- | ---: | ---: |
| 原统一提示词与完整卡 | 3,910 | 6,780 |
| 新统一提示词与完整卡 | 2,579 | 5,449 |
| 新统一提示词与简卡 | 859 | 1,108 |
| 简卡启动后加 contract、deps | 2,321 | 4,382 |
| 简卡启动后加 contract、deps、source、facts、tests | 4,742 | 11,904 |

两级 AGENTS 另计 4,316。五个主题全取时加上这两份约束，最大约占 150K 的 10.8%。超过八项事实时仍只列索引。没有计入后续按需展开的规则与事实、源码、工具封装、对话、日志和输出。上下文缩减不证明模型误判率下降，仍需跟踪真实交付的遗漏、返工和人工介入。

领取指南从 6,095 降到 1,609，执行状态从 6,760 降到 1,858。全台账从 802,330 降到 399,054，仍超出窗口。流程索引约 101,500，改用 test_flow_catalog.py --case 查询单个 Target 声明。

## 复核方法

分别在两个版本的 telephony_core_service 目录执行下列代码。计数依赖只用于离线复测，不进入工程依赖。可用相同编码的 tiktoken 交叉核验。

```python
import json, statistics, sys, tiktoken
sys.path.insert(0, 'services/multisim/test/scripts')
import task_board as b
data = json.loads(b.TASKS.read_text(encoding='utf-8'))
enc = tiktoken.get_encoding('o200k_base')
def measure(card, topics=()):
    totals = []
    for key in data['tasks']:
        parts = [b.prompt(key), card(key, data)]
        parts.extend(b.focus(key, data, field) for field in topics)
        totals.append(len(enc.encode('\n'.join(parts))))
    print(statistics.median(totals), max(totals))
measure(b.task_card)
if hasattr(b, 'brief'):
    measure(b.brief)
    measure(b.brief, ['contract', 'deps'])
    measure(b.brief, ['contract', 'deps', 'source', 'facts', 'tests'])
```

本次任务板、流程元数据、决策治理、行为护栏、AI 授权、后端选择和文档引用共 187 项自测通过。完整性、任务板、裁决一致性与 G2a 历史检查点核验通过。未重跑 C++ 业务、原生产品或实机测试。恢复检查需要本地存在对应的历史远端跟踪引用。

```bash
S=services/multisim/test/scripts
T=services/multisim/test/cases/internal/infrastructure
python3 -B -m unittest "$T"/test_{task_board,flow_metadata,decision_governance,behavior_guardrail,ai_delegation,backend_selector,document_references}.py
python3 -B "$S/task_board.py" --check
python3 -B "$S/task_board.py" --check-decisions
python3 -B "$S/test.py" integrity
python3 -B services/multisim/tools/check_sim_refactor_recovery.py
```

交付后 origin/main 已移动。仅在历史复核时，确认检出上述文档与工具提交，核对其父提交与原始基线一致，再对本次命令固定当时的可信版本。预期返回 2 和七条评审提示。日常检查使用实时可信基线。

```bash
BASE=6e1bc4936c08f2f7a35d70cdd03e300218673b48
SIM_GOVERNANCE_TRUSTED_BASE="$BASE" python3 -B services/multisim/test/scripts/task_board.py --check-changes --base "$BASE"
```
