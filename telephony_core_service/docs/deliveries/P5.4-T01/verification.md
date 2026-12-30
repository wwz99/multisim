# P5.4-T01 本地 Profile 与 CA 验证

风险记录 P54T01-LD07 和 P54T01-LD18 适用 LD-07、LD-18，授权版本 2026-12-20.1。范围为 Linux Host Card 组件。源基线为 `a4391295367c2c3ec7d2cb4e74c33ffe2bcbdf90`。

## Legacy 关闭 eSIM 特性

先按下方 Host 配置构建 `sim_primary_slot_real_test` 以生成编译数据库。以下脚本只取对应翻译单元的头文件、语言和日志配置，独立编译真实 `esim_manager.cpp`。桩仅提供静态槽配置的缺省参数。复跑时把路径换成本机同一构建目录。

```bash
set -eu
export TMPDIR=/home/wwz/coreService/coreService20261228/.sim-flow-runtime/tmp/p5-4-t01
out=/home/wwz/coreService/coreService20261228/.sim-flow-runtime/build/out-p5-4-t01
cd "$out/build"
cat > ../off.cpp <<'CPP'
#include "esim_manager.h"
#include "telephony_errors.h"
#include <cstdio>
#include <cassert>
#ifdef CORE_SERVICE_SUPPORT_ESIM
#error Feature must be off
#endif
int GetParameter(const char *, const char *fallback, char *value, uint32_t size)
{
    return snprintf(value, size, "%s", fallback);
}
int main()
{
    using namespace OHOS::Telephony;
    EsimManager manager(nullptr);
    assert(!manager.OnInit(1));
    for (int slot : {-1, 0, 2, 99}) {
        int result = 77;
        bool verified = true;
        constexpr auto error = TELEPHONY_ERR_CORE_SERVICE_NOT_SUPPORTED_ESIM;
        assert(manager.IsSupported(slot));
        assert(manager.SwitchToProfile(slot, 4, u"1234", false, result) == error && result == 77);
        assert(manager.DisableProfile(slot, 4, u"1234", false, result) == error && result == 77);
        assert(manager.GetEsimCaVerifyResult(slot, verified) == error && verified);
        assert(manager.SetEsimCaVerifyResult(slot, true) == error);
        manager.PublishEsimProfileChange(slot, 1131, 4);
    }
    puts("PASS feature-off: init=false support=true switch/disable/CA=unsupported outputs unchanged");
}
CPP
python3 -B - <<'PY'
import json,shlex,subprocess
row=next(x for x in json.load(open("compile_commands.json")) if x["file"].endswith("/services/sim/src/esim_manager.cpp"))
args=shlex.split(row["command"])
flags=[x for x in args if x.startswith(("-I","-std=","-DLOG_DOMAIN="))]
subprocess.run(["clang++",*flags,"-include",args[args.index("-include")+1],row["file"],"../off.cpp","-o","../off"],check=True)
PY
../off
```

实际标准输出如下。

```text
PASS feature-off: init=false support=true switch/disable/CA=unsupported outputs unchanged
```

## Host 复跑

在部件目录执行。报告根为 `/home/wwz/coreService/coreService20261228/.sim-flow-runtime/reports/sim-reports-p5-4-t01`。

```bash
export TMPDIR=/home/wwz/coreService/coreService20261228/.sim-flow-runtime/tmp/p5-4-t01
out=/home/wwz/coreService/coreService20261228/.sim-flow-runtime/build/out-p5-4-t01
test_host() {
    env -u SIM_GOVERNANCE_TRUSTED_BASE python3 -B services/multisim/test/scripts/test.py "$@" \
        --out "$out" --jobs 3 --gtest-root /home/wwz/sim-host-deps/googletest \
        --openssl-root /home/wwz/coreService/multisim/.host-deps/openssl-root \
        --runtime-root /home/wwz/coreService/multisim/.host-deps/runtime-root
}
test_host run --backend legacy --target sim_primary_slot_real_test --filter LegacyEsimHost.LocalProfileEvents
```

`t2/sim-428r1xjg/result.json` 通过。开启特性时由真实管理器和两个 TelEventHandler 队列接收 33 步输入。每步用同队列标记收齐投递。文件仅在槽 0 建立，槽 2 可登记并接收数量。重复登记补发，实际发布去重。无效注销不删除关系，跨槽注销生效。开失败仍写一次偏好，写入拒绝时双结果为 0 和 10002。CA 槽 1 无卡时成功值被忽略，槽 0 有卡时可置位和清除。

## Card 实现定向验证

```bash
test_host run --backend target --target sim_test_target_host --filter 'MigrationP54T01.*:MigrationP52T02.*:MigrationP52T01.*'
git diff HEAD^ HEAD -- services/multisim/card/esim services/multisim/test/cases/target/migration/p5_4_t01_test.cpp | sha256sum
```

`focused/sim-9715mf5a/result.json` 通过 23 项，其中本卡 8 项。被测代码为本报告所在 T3 提交，父提交 `4fced4f2efd38addf7d889d0294bac78818923cc`。上述补丁摘要为
`a9b2b1bb7af5acc7f63c5326c628ffaa77187991eccd8bf1cff6ee03eb6cda06`。

- P54T01-LD07 对照 FeatureAndRecovery 与 PreservesCharacterizedBehavior。关闭时能力为真，操作返回 83886123，枚举 77 保留，零偏好、零事件。启用时按文件资格和 ATR 或 EID 观察值缓存，开失败外层 0，枚举 10002，Role 端口接收一次。禁用先输出槽键，后输出总键，原账户读写责任不变。
- P54T01-LD18 覆盖 IdleAndReopen、FailureAndRemoval、SwapAndStopInFlight 和 LateSessionInvalidation。跨槽等待和实际调用中均未卸载。最后一次回调结束后关闭一次，重新加载时重新解析。拒投、加载失败、缺符号、校验否定和旧会话结果均可区分。Stop 后仍观察换卡和移除，丢弃旧结果，邻槽任务可完成。
- StopDuringProfileCallback 与 ReplayAndReplacement 验证回调重入、关闭封口、旧订阅失效和补发顺序。检查过函数头、输出参数、锁外调用、借用、原票和排空说明。复核范围为本部件调用方和架构用例，未改 API、ABI 或写权。

## 接入与验证边界

`target_sources.py` 保留短请求编排为 logical-only。Host 运行真实普通文件、共享切换返回步骤和结果投影。完整短请求的登记与结束顺序仍由 assignment 架构用例覆盖。Card 接收已识别的绑定命令，实际 STK 入口、系统队列和专有 CA 库未接线。Host 提供符号加载与执行替身，单一使用者在调用外管理库的使用期。宿主仍须在销毁前取消定时器并排空调用帧。

加载边界审核覆盖八项。替身只加载、解析和转发，结果由 Card 单写。首次任务触发加载，未加载时无预发调用，失败后新任务可重新尝试。跨库单实例及真实符号 ABI 尚待产品验证。没有新增 GN 依赖或动态代理。每个宿主实例隔离票据和会话，队列、在途及回调清空后才允许卸载。真实 dlclose 和 DSO 级销毁顺序未验证。Profile 外部发布方、账户参数写入、角色持久化及 66250 和 OSU 流程留待外部联验。
