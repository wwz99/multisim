# P5.2-T01 低优先级通知结果

P52T01-list-verified 沿用 LOCAL 2026-12-20.1。证据限于同一卡应用会话的 Host 行为。

LegacyEsimHost.ProfileReads 通过真实管理器在低优先级文件列举后批量取回。成功的批量取回写入列举缓存，本次调用交付独立的空结果。随后列举解析失败时仍能读到前次序号。直接交付批量解析结果或清空缓存都会改变回读。开通失败与超时不会把旧序号交付给调用方，换代后旧票无法写入后继。

在部件根使用 verification.md 的依赖、输出目录和环境执行。以下为开发期定向验证，干净提交的最终报告另记于 verification.md。

- 1cd956dfb540f7954a544e1a7a4599869e565461 加 T2 用例，LegacyEsimHost.Profile* 通过。报告位于 t2/sim-2bccs242/result.json。ProfileReadTimeouts 等待两个真实文件超时。
- dc3180289ae7df3fa8ae9781658cc1e93dedbfb6 加 T3 实现，MigrationP52T01.* 八项通过。报告位于 focus/sim-bgdb13dq/result.json。PreservesCharacterizedBehavior 比对同一组输入和输出，BothFileDeadlines、CacheAndFailedReadbacks 和 EarlyAndReplacedSession 分别覆盖超时、失败和跨代回执。

复现时对 test.py run 分别传入 `--backend legacy --target sim_primary_slot_real_test --filter 'LegacyEsimHost.Profile*'` 与 `--backend target --target sim_test_target_host --filter 'MigrationP52T01.*'`。若后续产品证据改变该观察，保留 Legacy 写权和原始断言，按决策链重新审查。
