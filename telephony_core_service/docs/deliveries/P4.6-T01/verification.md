# P4.6-T01 规则解析与权限查询的 Host 定向验证

P46T01-LOCAL-01 和 P46T01-BOUNDARY-01 分别使用 LOCAL、BOUNDARY 规则，版本均为 2026-12-20.1。父提交为 `7af7d80b259752032f606feb8d368edeed472ad2`。本报告同一提交中的规则组件和 Target 用例补丁 SHA256 为 `0050b70531bc66c250480cbaaf27059f8ac3df39a0dea3c89259f233a2acb800`。

在该提交的部件目录复核，SIM_BUILD、SIM_REPORTS 和 TMPDIR 指向工作树外的磁盘目录，依赖根目录采用 Host 预置路径。

```bash
git diff HEAD^ HEAD -- services/multisim/card/carrier/privilege services/multisim/test/cases/target/migration/p4_6_t01_test.cpp | sha256sum
env -u SIM_GOVERNANCE_TRUSTED_BASE python3 -B services/multisim/test/scripts/test.py run \
    --backend target --target sim_test_target_host --filter 'MigrationP46T01.*' --full-evidence \
    --jobs 3 --out "$SIM_BUILD" --output "$SIM_REPORTS/resume-focused" \
    --gtest-root "$GTEST_ROOT" --openssl-root "$OPENSSL_ROOT" --runtime-root "$RUNTIME_ROOT"
```

2026-12-30 的 `resume-focused/sim-0cj2x8ow/result.json` 记录 5 项通过。此处是提交前定向结果。双端、变体与全量结果另在干净代码提交上取证。

- LOCAL 复核了 `IccOperatorRule::CreateFromTLV` 的同列表复用和 `Matche` 的逐项匹配。CarrierRules 保留缺 CA 时的上一包名、显式空 CA、坏尾前缀和卡片顺序。PreservesCharacterizedBehavior 检查可用性优先、两个重载及不同输出初值。PackageBytes 验证相同摘要的后续规则可命中，含零字节的包名按全长比较。IndependentSnapshots 在重用输入后并发读旧快照，新响应不继承旧包名。
- BOUNDARY 只对简单字段的值范围作防御性检查。FieldBoundaries 检查 255 字节值、全部较短视图、首条负长度与已完成规则后的负长度。越界或负长度停止当前规则，保留已完成前缀，后续规则不获授权。负长度不送入旧端。外层声明计数与实际消费长度独立，短 E2 计数仍能读到第二条。
- 已核对借用期、身份来源、输出契约与并发读条件的英文注释。生产翻译单元使用 C++17、关闭异常与 RTTI。真实通道加载、晚回与换代由 P4.6-T02 处理，公开入口、真实证书、真卡与产品未验证。
