# 独立审核交付路径的验证记录

模拟与真实分开记录。模拟指在隔离副本和临时裸仓中运行的自测，审核会话由测试替身代替。真实指推送到远端 main 的交付，由没有参与编写的 Claude 会话审核。

## 真实交付

| 任务 | 编写会话 | 基线 B | 候选 C | 审核会话 | 检查（退出码，秒） | 结论 |
| --- | --- | --- | --- | --- | --- | --- |
| ENG-ai-delivery | 流程建设会话 | `9a9f196a5` | `beb54d375` | `76f64d86` | 见下文 | ACCEPT |
| ENG-upstream-objects | 流程建设会话 | `1d8c2028f` | `394c8c230` | `51633ecf` | board 0/1、changes 2/1、integrity 0/18、target 0/1756、legacy 0/2375、both 0/61 | ACCEPT |
| P2.4-T01 | 独立试点会话一，只收到统一提示词和任务编号 | `8fa33ee65` | `df7b259b2` | `9809f62f` | board 0/1、changes 2/1、integrity 0/17、documents 0/12、target 0/649、legacy 0/882、both 0/61、mutation 0/1378、admit 0/2 | ACCEPT |
| P2.2-T01 | 独立试点会话二，只收到统一提示词和任务编号 | `b1ae39e3d` | `65caee2d7` | `dec5ab50` | board 0/1、changes 2/1、integrity 0/24、documents 0/19、target 0/991、both 0/315、mutation 0/1243、admit 0/2 | ACCEPT |

`changes` 退出码 2 表示有须由审核逐项确认的改动，不是失败。逐项结论在各任务的 `001.review.json`。

ENG-ai-delivery 推送时 main 上还没有 `deliver.py`，检查由编写会话手动运行，审核会话复跑：technical 0、integrity 0、architecture 0。此前有 12 次退回，最后一次审核逐条确认已解决。

### 两次试点

- 两个会话都从 GitHub 新克隆开始，输入只有统一提示词和任务编号，没有参与流程建设，也没有得到其他说明。两张卡都含生产实现改动。
- P2.4-T01 修正了一处编解码差异：0x81 名称在非零偏移处缺基址字节时，Target 与 Legacy 结果不同。
- P2.2-T01 修正了一处拒发：同一轮协议的两张卡共用一个物理域时，整组申请因键重复而失败。
- P2.2-T01 的三轮审核都是新会话：`b0f0213b` 接受，因 main 先行没有采用；`872477e0` 接受，同样没有采用；`dec5ab50` 接受并推送。
- 两次都没有人工审批，也没有提出围栏异议。

### 真实发生的异常与恢复

| 情况 | 结果 |
| --- | --- |
| P2.2-T01 审核期间远端 main 先行，共两次 | 原审核不采用。自动合并、重跑检查并重新送审，没有强推 |
| 推送方更新了交付规则 | 下一轮自动改用 main 中的新规则 |
| 会话因用量上限、命令行等待上限和内存不足中断 | 后台交付任务不受影响。会话用同一句固定文字恢复：“会话因外部原因中断，请从中断处继续。” |
| 新克隆缺少上游提交，`integrity` 失败 | P2.4-T01 的会话从本机另一份检出取得该提交后继续。ENG-upstream-objects 已把所需对象放进仓库，新克隆不再需要这一步 |

### 试点发现并已处理的流程缺陷

| 缺陷 | 处理 |
| --- | --- |
| 同一台机器的多个交付在检查后和审核前各排一次队，先推送的一方使另一方的检查和审核作废 | 从合并到推送只排一次队，等待后从最新 main 开始 |
| `test.py replay` 自提交 319316cbc 起不能构建，8 个历史缺陷都无法重放 | 历史检出使用当前构建清单和同期的账户驱动，采集检查读实际执行的绑定文件。8 个缺陷重新检出，退出码 0 |
| 开发指导的任务表手写现状，开发人员交付后无权更新 | 说明该表是任务定义，现状由任务板和交接记录给出 |
| 审核会话在 8 GB 内存的机器上同时启动三个链接，内存和交换区用满 | 编译并发按内存计算，审核材料写明一次只运行一个构建 |
| 交接记录写明由某任务承接的后续项，领取该任务的人看不到 | 任务板在承接任务的概要和下一步中列出“其他任务移交” |
| 台账只列 `.cpp` 的任务，交付报告写“生产接入 UNKNOWN” | 从台账登记的同名头文件查找引用方 |

### 没有执行

- 原生编译、真机和产品验收。两张试点卡的 `product` 都是 `NOT_RUN`。
- 多台机器、多个 GitHub 账号同时交付。试点在一台机器上用同一账号完成，争抢和旧领取者迟到只有模拟结果。
- 围栏异议的真实处理。只有模拟结果。

## 模拟演练

被测版本 `f89435247`，在 `test/` 目录运行 `python3 -B -m unittest discover -s cases/internal/infrastructure -p <文件> -k <名称>`。

| 场景 | 预期 | 文件与名称 | 退出码 | 用例数 |
| --- | --- | --- | --- | --- |
| 合法业务变更 | 接受后直接推送，无人工步骤 | `test_deliver.py` `production_change_inside` | 0 | 1 |
| 合法共享登记 | 两张卡的登记合并，独立审核后推送 | `test_deliver.py` `shared_registers` | 0 | 1 |
| 设计选错 GN 目标或依赖方向 | 编码前指出位置和允许的目标 | `test_task_board.py` `wrong_gn` | 0 | 1 |
| 实现跨 Owner 越界 | 构建前拦截 | `test_deliver.py` `overreach` | 0 | 1 |
| 围栏异议，有或无合规路径 | 有路径时照常交付，无路径时只阻塞对应部分，围栏文件不变 | `test_deliver.py` `open_objection` | 0 | 1 |
| 围栏异议，字段不全或自批 | 拒绝登记 | `test_task_board.py` `objection_needs` | 0 | 1 |
| 围栏自行改动 | 停在人工确认，不推送 | `test_deliver.py` `fence_change` | 0 | 1 |
| 编写者自审 | 拒绝 | `test_deliver.py` `session_of_the_writer` | 0 | 1 |
| 向审核会话夹带意见 | 拒绝 | `test_deliver.py` `with_advice` | 0 | 1 |
| 手填回执 | 拒绝 | `test_deliver.py` `handwritten` | 0 | 1 |
| 基线指向候选 | 仍用远端 main | `test_deliver.py` `cannot_choose` | 0 | 1 |
| 审核后改代码 | 拒绝 | `test_deliver.py` `after_the_review` | 0 | 1 |
| 有效回执和自动视图 | 可推送 | `test_deliver.py` `reaches_main` | 0 | 1 |
| 削弱断言 | 须逐项确认，未确认不放行 | `test_deliver.py` `weakened` | 0 | 1 |
| 审计失败 | 用例全过也不送审 | `test_deliver.py` `failed_audit` | 0 | 1 |
| 只测未接入组件 | 不能写成已接入或产品结论 | `test_delivery_rules.py` `cannot_be_reported` | 0 | 1 |
| 组件证据冒充产品结论 | 拒绝 | `test_delivery_rules.py` `product_result` | 0 | 1 |
| 测试绕开入口 | 同文件无关写入不能充当证据 | `test_behavior_guardrail.py` `unrelated_write` | 0 | 1 |
| 两会话争抢同卡 | 只有一方成功 | `test_deliver.py` `racing_claims` | 0 | 1 |
| 不同卡并行 | 两边改动都保留 | `test_deliver.py` `two_cards_in_parallel` | 0 | 1 |
| 旧领取者迟到 | 不能推送 | `test_deliver.py` `replaced_claim` | 0 | 1 |
| 同一人两个会话 | 显式接替后旧会话失效 | `test_deliver.py` `takes_over` | 0 | 1 |
| 远端先行 | 新候选重新审核 | `test_deliver.py` `moves_during` | 0 | 1 |
| 会话中断 | 恢复工作和审核 | `test_deliver.py` `interrupted` | 0 | 2 |
| 前置完成 | 解锁对应任务，其余仍等待 | `test_task_board.py` `unlocked_waiting` | 0 | 1 |
| 证据过期 | 标为需重验 | `test_deliver.py` `expires` | 0 | 1 |
