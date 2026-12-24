# MultiSIM 工作区指令入口

- 收到 MultiSIM 任务编号，或被要求领取下一张任务时，MUST 按[统一提示词](telephony_core_service/docs/SIM_Migration_Overview.md#ai-task-prompt)执行。先运行 `python3 -B telephony_core_service/services/multisim/test/scripts/deliver.py next` 查看可领取任务，再对选定任务运行 `task_board.py --task <任务编号> --prompt`。
- 向 main 推送前，MUST 经 `deliver.py submit` 取得独立 AI 会话的审核回执，由该命令完成推送。
- 开展 `telephony_core_service/` 任务前，MUST 读取并执行[部件开发约束](telephony_core_service/AGENTS.md)。
- 生成、修改或评审 `telephony_core_service/services/multisim/` 的 C++（含测试）前，MUST 读取并执行[统一 C++ 编码规范](telephony_core_service/docs/MultiSIM_CPP_Coding_Standard.md)的适用条款，包括[注释规则](telephony_core_service/docs/MultiSIM_CPP_Coding_Standard.md#functions)和适用的 [AI 注释围栏](telephony_core_service/docs/MultiSIM_CPP_Coding_Standard.md#ai-comments)。
