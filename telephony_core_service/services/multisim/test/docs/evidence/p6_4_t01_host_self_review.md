# P6.4-T01 T3 Host self-review

Verified source commit `500cdc1a75637c20dafc6f06c08d40c08e884fa6`.
All full regressions ran with the trusted-base variable unset. Direct governance checks use the pinned base.

Raw reports are under `/tmp/sim-reports-p6-4-t01/verified-500cdc1a7/`. Run evidence includes 407 Target cases, 221 Legacy cases, two Both comparisons, three detected and recovered mutations, six TSan cases, the architecture check, integrity, and the static checks.

The isolated fixture and path checks are recorded in `technical-precheck/result.json`, `fixture-assertions.log` and `protected-paths.log`. The targeted negative controls are under `/tmp/sim-reports-p6-4-t01/self-review-controls/`. The compared production and Target test files are byte-identical between those controls and the verified source commit.

These reviews cover T3 Host delivery. The independent T4 review and the Registry/CES/Hub/SA product gate are open.

## P6.4-T01-T3-01

Review: P6.4-T01-T3-01
Target: telephony_core_service/services/multisim/test/cases/internal/infrastructure/test_behavior_guardrail.py
Principle: TIGHTEN_ONLY
Digest: 9b9f1c6fb9f046ebc22f8d7e64c042f4d369efd2b6ca26016bd02925b1089e15
Result: ACCEPT

[weakening] => The AST comparison preserved all 151 original assertion expressions. Only the private unimplemented fixture is substituted. The ordinary live-ledger consistency check still reads the real state-publication registration.
[replay] => The guardrail module passed 44 tests. Full Target and Legacy technical runs passed their 355-test infrastructure discovery, including both missing-Target detection and live comparison.
[removed] MISSING_SCENARIO = 'SIM-OUTPUT-STATE-PUBLICATION' => The unsupported state now comes from the synthetic fixture. The real scenario is implemented and is exercised independently by Both.

## P6.4-T01-T3-02

Review: P6.4-T01-T3-02
Target: telephony_core_service/services/multisim/test/cases/internal/infrastructure/test_navigation.py
Principle: TIGHTEN_ONLY
Digest: 14427f133b15ffa00a92e35f764f134b91041fe034f883d42f55f6d0e4b734ed
Result: ACCEPT

[weakening] => All 38 original assertion expressions are preserved. Each of the four approved notification paths must exist. Only those four paths are excluded from the archived count comparison.
[replay] => All four navigation tests passed. In isolated counterexamples, a missing approved source failed the original existence assertion and an unexpected source failed the original archive count assertion.

## P6.4-T01-T3-03

Review: P6.4-T01-T3-03
Target: telephony_core_service/services/multisim/test/config/backend_capabilities.json
Principle: TIGHTEN_ONLY
Digest: 01c13e6de8ab6163ece3dfef81f7f36e4171df7b30f2f1ccb2c632441afea7e1
Result: ACCEPT

[weakening] => Comparing scenarios against the trusted base showed exactly two changed rows. Legacy bindings, row sources, Legacy mutation sites, approved differences, Golden and Oracle remained byte-identical.
[replay] => MigrationP64T01.StatePublication and MigrationP64T01.AccountCallbacks passed their two original Both comparisons on the tested commit. All three original Legacy mutations were detected and their unmodified baselines recovered.
[removed] "test": null, => Each entry now requires its registered Target test and its executed Target behavior trace.
[removed] "host": "NOT_APPLICABLE", => Host is now SUPPORTED and participates in the required comparison for each row.
[removed] "device": "NOT_APPLICABLE", => Device is explicitly BLOCKED pending the existing Registry/CES/Hub/SA product gate.
[removed] "reason": "No Target production entry. The evidence register requires this scenario on both backends as soon as one exists." => The reasons now name the Target production adapter and test boundary exercised by each row.
[removed] "differential": "NOT_APPLICABLE", => Each scenario now requires both backends and a matching differential.
[removed] "implementation": "TARGET_NOT_IMPLEMENTED" => The unimplemented sentinel is removed so the evidence verifier derives the verdict from Both.

## P6.4-T01-T3-04

Review: P6.4-T01-T3-04
Target: tasks.P6.4-T01.compatibility_testing.missing_evidence
Principle: GAPS_CLOSED_BY_EVIDENCE
Digest: d1ad42bd89357fbedce8eeebe32b00067637c34223d654f445cebbc5e722301e
Result: ACCEPT

[closed] 内部订阅的路由、首次补发、重复登记和非法槽位的 Legacy 用例 => LegacyAccountCompatibility.InternalSubscriptionsKeepRoutingAndFirstReplay and MigrationP64T01.RoutesReplaysAndOrdersStateOutputs passed in the full Legacy and Target runs. Cases verify the real subscription routing, replay, duplicate delivery count and invalid slot rejection.
[mutation] 内部订阅的路由、首次补发、重复登记和非法槽位的 Legacy 用例 => Removing first-frame delivery made MigrationP64T01.RoutesReplaysAndOrdersStateOutputs fail its frame list assertion. The isolated counterexample left the certified production files unchanged.
[closed] 登记失败和通知过程中注销的 Legacy 用例 => LegacyAccountCompatibility.FailedDeathSubscriptionStillRegistersCallback, LegacyAccountCompatibility.UnregisterDuringNotificationKeepsCurrentSnapshot and MigrationP64T01.RegistrationFailureAndSnapshot passed. They cover failed attachment with successful registration and removal before the notification snapshot finishes.
[mutation] 登记失败和通知过程中注销的 Legacy 用例 => Rechecking live membership instead of preserving the snapshot made MigrationP64T01.RegistrationFailureAndSnapshot fail its second callback count assertion. The official duplicate-registration mutation also failed LegacyAccountCompatibility.AccountCallbacksFollowRegistrationAndStop on its named row.
[closed] 重连排队、注册期间与 Stop 交错的确定性用例 => LegacyAccountCompatibility.DataShareReconnectReplacesQueuedRegistrationRetry, LegacyAccountCompatibility.StopRejectsNewRegistrationWhileNotificationDrains, MigrationP64T01.RoutesReplaysAndOrdersStateOutputs and MigrationP64T01.StopDuringRegistration passed. TSan also passed the Target registration and Stop interleaving.
[mutation] 重连排队、注册期间与 Stop 交错的确定性用例 => Disabling reconnect coalescing failed MigrationP64T01.RoutesReplaysAndOrdersStateOutputs on the Registry count. Allowing registration to finish after Stop failed MigrationP64T01.StopDuringRegistration on the stopped result.
[closed] Target 的状态发布和账户回调实现及双端运行 => MigrationP64T01.StatePublication and MigrationP64T01.AccountCallbacks passed Both on the tested commit, matching the recorded Legacy observations.
[mutation] Target 的状态发布和账户回调实现及双端运行 => SimTest.StatePublicationRetriesOnlyAFailedRegistryUpdate and LegacyAccountCompatibility.AccountCallbacksFollowRegistrationAndStop detected all three official variants at their expected Registry, duplicate-callback and post-Stop assertion rows.

## P6.4-T01-T3-05

Review: P6.4-T01-T3-05
Target: behavior_facts.SIM-032.open_items
Principle: GAPS_CLOSED_BY_EVIDENCE
Digest: b3ccf16006c50e22283e1ed4c14e76d00734bbf31b49cf7783db5064de035aca
Result: ACCEPT

[closed] 订阅路由、首次补发、重复注册和非法槽登记没有完整 Legacy 用例。 => LegacyAccountCompatibility.InternalSubscriptionsKeepRoutingAndFirstReplay and MigrationP64T01.RoutesReplaysAndOrdersStateOutputs passed in the full Legacy and Target runs. Cases verify the real subscription routing, replay, duplicate delivery count and invalid slot rejection.
[mutation] 订阅路由、首次补发、重复注册和非法槽登记没有完整 Legacy 用例。 => Removing first-frame delivery made MigrationP64T01.RoutesReplaysAndOrdersStateOutputs fail its frame list assertion. The isolated counterexample left the certified production files unchanged.

## P6.4-T01-T3-06

Review: P6.4-T01-T3-06
Target: behavior_facts.SIM-033.open_items
Principle: GAPS_CLOSED_BY_EVIDENCE
Digest: 3c1982a6ea02b080325fb0e4d65a92bb65b5f676905213c5e66c16c374eed88c
Result: ACCEPT

[closed] 登记失败和通知中注销没有 Legacy 用例。 => LegacyAccountCompatibility.FailedDeathSubscriptionStillRegistersCallback, LegacyAccountCompatibility.UnregisterDuringNotificationKeepsCurrentSnapshot and MigrationP64T01.RegistrationFailureAndSnapshot passed. They cover failed attachment with successful registration and removal before the notification snapshot finishes.
[mutation] 登记失败和通知中注销没有 Legacy 用例。 => Rechecking live membership instead of preserving the snapshot made MigrationP64T01.RegistrationFailureAndSnapshot fail its second callback count assertion. The official duplicate-registration mutation also failed LegacyAccountCompatibility.AccountCallbacksFollowRegistrationAndStop on its named row.
