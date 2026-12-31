# LD-10 海外运营商查询转发验证报告

记录 P45T01-LD10-02 · 任务 P4.5-T01 · 规则 LD-10 · 版本 2026-12-20.1

## 实测说明

SimManager::GetOverseasCarrierBySimInfo 在管理器在位时下传，缺失或为空元素时返回空键，不解引用。
RealOverseasCarrier.ForwardFollowsLegacyContract 两行：manager-present 经真实链下传（主机无 OpKey Provider，loader 返回默认空键），
manager-absent 构造未初始化的 SimManager。提交 b43048bdd 修正判断；去掉修正后 manager-absent 行以 SIGSEGV（exit -11）终止。
Target SimMatchingRuleView 只承接规则匹配决策，不承接管理器存在性判断；SIM-042.EF-MATCHING-RULE 覆盖边界不变。

## 验证命令

python3 -B "$TEST/scripts/test.py" run --backend legacy --filter "RealOverseasCarrier.*" --full-evidence
