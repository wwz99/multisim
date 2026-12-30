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
