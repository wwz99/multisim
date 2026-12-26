# P2.1-T02 双卡映射家族 LD-04 现行版本验证

| 项目 | 内容 |
| --- | --- |
| 记录号 | `AI-P21T02-LD04-HOST-20261226` |
| 任务和规则 | `P2.1-T02` · `LD-04` |
| 授权版本 | `2026-12-20.1` |
| 被测提交 | `cbbfc00d674f807f3f17d915a7390e72cacec01e` |
| 环境 | Linux Host，工作区干净；真实 `services/sim` 生产代码与调用链，账户库、设备观察及产品通知端口由测试装配提供。 |

## 验证结果

- [LD-04/late] `SimAdvancedTest.DualSlotMappingsOnOneTrackResolveLateRepliesPerSlot`（场景 `SIM-STATE-LATE-READY-GUARD`，行 `SIM-006.LATE-READY-GUARD`）BEHAVIOR_MATCH。两槽在同一映射入口各持一份旧序号 READY 回包，较新设备 ABSENT 应用后旧 READY 回包被拒收：拒收只结清原请求责任，账户公共事件保持不变，不恢复 READY 也不多发广播。变异门禁 `BV-MAPPING-LATE-REPLY-UNGARDED` 摘除 `SimStateHandle::GetSimCardData` 守卫后，该用例按指定行 `BEHAVIOR_MISMATCH`，证明用例确实锚定此守卫。
- [LD-04/fresh] 同场景在旧序号回包被拒收并结清后，每槽持有旧序号 READY 回包后的恢复状态由新序号有效观察更新，就绪恢复不携带旧请求身份。映射入口次序由 `RealSimPrimary.MappingFlagAndCleanupExposePartialEffects`（场景 `SIM-MAPPING-FLAG-ORDER`、`SIM-MAPPING-CLEANUP-SCOPE`，行 `SIM-031.MAPPING-FLAG-ORDER`、`SIM-031.MAPPING-CLEANUP-SCOPE`）补齐：映射标志先置后合成 ABSENT，软件缺失槽重入映射入口返回值稳定；失败写入保留原槽身份行与标签，成功清理只移除映射槽行，其他槽行与标签保持不变。变异门禁 `BV-MAPPING-FLAG-NOT-SET`、`BV-MAPPING-CLEANUP-UNFILTERED` 同法验证锚定。

全量电池（host-build、legacy-sim_test_host、legacy-sim_primary_slot_real_test、行为变异门禁）通过：实测报告 `.host-out/results/sim-s2t7861y/result.json`（72 项，含三变体 DETECTED 的变异门禁）；早前单跑门禁报告 `.host-out/results/sim-9az22v8n/result.json`。

## 复跑命令

在 Linux 宿主的仓库根（被测提交处）运行：

```bash
bash ~/sim-setup/17_run_cases.sh && bash ~/sim-setup/18_mutation.sh
```

记录仅覆盖 P2.1-T02 的 Host 刻画路径。映射写权接入按 `LD-04` 裁决另行实施；真机与产品环境另行取证。本记录等待独立复核。
