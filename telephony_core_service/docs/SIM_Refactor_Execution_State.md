# MultiSIM 当前状态与证据边界

<a id="current-status"></a>

## 当前能交付什么

本页解释范围。任务进展、缺项和共享维护角色由[任务板](SIM_Claimable_Tasks.md#statistics)从[台账](SIM_Migration_Tasks.json)生成。运行 `task_board.py --task <任务编号> --brief` 看当前检出的授权。下列历史候选只证明当时执行的范围。

| 维度 | 状态 | 开发边界 |
| --- | --- | --- |
| 基础架构 | AF2_M9_ARCHITECTURE_READY | 已有 Host 对象图和回归样板，按[职责与机制](SIM_Architecture_Quick_Guide.md)复用 |
| 激活演进 | MULTISIM_ACTIVATION_EVOLUTION_ARCHITECTURE_READY | 已有容量契约，四卡激活业务未实现 |
| 业务迁移 | IN_PROGRESS | 看[整卡、Host、前置与 T3](SIM_Claimable_Tasks.md#statistics)各自证据。禁止用函数数或测试数推算完成率 |
| 团队开发 | CONDITIONAL_READY | 维护角色只表示检查角度，不再等待具名指派（H07）。改动由[独立 AI 会话](SIM_Architecture_Decision_and_AI_Authority_Guide.md#ai-review)审核，接受后直接推送 main |
| 生产写权 | LEGACY_ACTIVE | WU-01～WU-09 仍由 Legacy 执行。Provider、RIL/HDI、SA/IPC、原生 SO、ABI/CFI 和设备分别验收 |

<a id="team-development"></a>

## 开发与决策

- 按[领取步骤](SIM_Developer_Task_Onboarding_Guide.md#claim)查当前任务。LD-27 只复用已签收的 Card 组件，LD-28 只开放有领取依据的 T2 独立追加。P2.1-T01 的 T3、T4 仅有组件结果，原记录在 `admission.component_review`。LD-03 个性化锁未验收。其他共享路径按[责任表](SIM_Claimable_Tasks.md#shared-files)由独立审核核对。
- [风险与分流表](SIM_AI_Decision_and_Risk_Record.md)说明自主范围。以可信授权和正式裁决为准。原始待决数量包含已分流条目。规则变更和人工结论不能在同一候选中自我授权。
- [历史保护](../services/multisim/test/cases/architecture/README.md)按原候选追溯。Legacy 对照以[上游适配记录](../services/multisim/test/docs/Upstream_Sync_Test_Adaptation.json)和[行为基线](../services/multisim/test/docs/Legacy_Behavior_Baseline.json)为准。

<a id="delivery-path"></a>

## AI 交付流程的建设进度

流程建设的检查点和剩余事项保存在 `docs/deliveries/ENG-ai-delivery/`，按编号排列，[迁移说明](deliveries/ENG-ai-delivery/migration.md)列出旧规则的冲突条目。继续建设前先运行 `deliver.py audit` 核对远端 main，再读最新一份记录。各业务任务的交付记录在 `docs/deliveries/<任务编号>/`。

<a id="activation-evolution"></a>

## 多卡激活演进

[阶段验收报告](../services/multisim/test/docs/evidence/activation_evolution_architecture_20261214/README.md) · [决策记录](reference_archive/architecture/MultiSIM_Activation_Evolution_Decisions_20261214.md)

| 事项 | 现行规则 |
| --- | --- |
| 激活容量 | 由 Device 的 `SimActivationCapacityAdmission` 按主机声明的计数池原子准入；Account 不保存上限，不另建资源表。[契约](reference_archive/architecture/SIM_Target_Architecture_Design_v1.2.md#activation-capacity) |
| 槽合法性 | 只看槽目录成员；配置数量仅用于判断 Legacy 单槽模式。[使用点表](reference_archive/architecture/SIM_Multisim_Source_Architecture_Detailed_Design.md#slot-legality) |
| 门禁与测试 | 多卡计数/槽号门禁，以及参数化容量表、四卡、稀疏槽、多 eUICC 端点和配置与激活分离的用例。[测试说明](SIM_Test_Engineering_Developer_Guide.md#multi-card-tests) |
| 后续任务 | P3.1、P5.2、P3.3、P3.5 任务卡写有 `multi_card_contract`；激活业务（T3）未完成 |
| 产品开放项 | 实际产品的上限与组合、启动占用与能力上报的来源、激活并发策略 |

## Host 能力与未完成的产品责任

- 独立库 `tel_sim_service` 的 Host 产物为 `libtel_sim_service_host.so`。原生版本仍待验收。[专项矩阵](../services/multisim/test/docs/evidence/p6_2_t01_a_shared_library/README.md)
- Linux 双配置覆盖 [CMI IMS](SIM_Test_Engineering_Developer_Guide.md#linux-ims-replacement)、[默认角色](SIM_Test_Engineering_Developer_Guide.md#linux-default-role-replacement)和[Primary](SIM_Linux_Primary_Replacement.md#primary-concurrent-admission)的已登记场景。手动优先不抢占已发令操作。电话簿缓存预热仍归 P4.1-T01，空槽 Data 广播对外部消费者的影响留给产品联验。
- [CD-01](reference_archive/architecture/AF2_Compatibility_Decisions_Approved_20261126.md#cd-01)、[CD-02](reference_archive/architecture/AF2_Compatibility_Decisions_Approved_20261126.md#cd-02)、[CD-03](reference_archive/architecture/AF2_Compatibility_Decisions_Approved_20261126.md#cd-03)、[CD-04](reference_archive/architecture/AF2_Compatibility_Decisions_Approved_20261126.md#cd-04)仅覆盖各自行为。默认角色与激活另查[正式依据](SIM_Architecture_Decision_and_AI_Authority_Guide.md#sources)。

<a id="code-maintainability-handover"></a>

## 交接证据

Host 候选 `a81a2391a` 的 MULTISIM_CODE_MAINTAINABILITY_HANDOVER_READY 对应[源码反查](SIM_Development_Guide.md#target-reverse)。变更后按当前调用链和用例重验。

<a id="code-maintainability"></a>

[可读性优化](../services/multisim/test/docs/evidence/code_maintainability_20261215/README.md)与[新增入口准入](SIM_Development_Guide.md#module-admission)分别说明历史结果和现行规则。各次构建输入、测试数字、人工 GUI 验证与交接时间线保留在[精简前的固定版本](https://github.com/zjuluowu/multisim/blob/6e1bc4936c08f2f7a35d70cdd03e300218673b48/telephony_core_service/docs/SIM_Refactor_Execution_State.md)，不得将不同轮次拼为最新结果。

## I. 历史 G2a 恢复检查点

<!-- sim-refactor-recovery-v1 -->
```json
{
  "schema_version": 1,
  "main_baseline": "5eed2181628e9e74f618231007d927ebd5cb92cd",
  "g2a_base": "9f58c9727c7455d01cae6b739e75db7b294a6358",
  "g2a_branch": "work/g2a-readonly-checkpoint-20261030",
  "g2a_commit": "cc787945792527eeb94bc20a5e955315d6269e83",
  "evidence_path": "telephony_core_service/test/systemtest/configs/g2a_checkpoint_evidence.json",
  "required_code_paths": [
    "telephony_core_service/services/core/src/legacy_sim_query_binding.cpp",
    "telephony_core_service/services/multisim/application/query/real_sim_count_query.cpp",
    "telephony_core_service/test/systemtest/scripts/run_g2a_query.py",
    "telephony_core_service/test/systemtest/scripts/audit_initialization.py",
    "telephony_core_service/test/systemtest/scripts/prepare_dependencies.py",
    "telephony_core_service/test/systemtest/scripts/prepare_openssl.py"
  ]
}
```

该块仅固定历史祖先和 G2a 只读证据，不是当前 HEAD，也不循环记录本文
自身提交 SHA。历史路径可以从检查点恢复；当前源码路径以五组目录和迁移
记录为准。恢复工具验证 Git 可达性与已保存证据，不能替代当前业务测试。
