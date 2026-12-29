# P5.2-T01 Host 验证

## SIM-047 编译关闭

在部件根执行以下脚本。第一步生成 Host 头和编译数据库，第二步只复用其中的包含目录与强制预包含头。独立二进制直接链接原版 esim_manager.cpp 和测试 main，外部系统参数服务返回不可用。若定义了 eSIM 宏，编译会失败。断言检查初始化、槽 0、保留槽 2 和非法槽的八个入口及输出哨兵。

```bash
export TMPDIR=/home/wwz/coreService/coreService20261228/.sim-flow-runtime/tmp/p5-2-t01
O=/home/wwz/coreService/coreService20261228/.sim-flow-runtime/build/out-p5-2-t01
mkdir -p "$TMPDIR" "$O"
env -u SIM_GOVERNANCE_TRUSTED_BASE python3 -B services/multisim/test/scripts/test.py run \
    --backend legacy --target sim_primary_slot_real_test --filter LegacyEsimHost.SwitchToProfileReportsChannelOpenFailure \
    --jobs 3 --out "$O" --output "$O/off-prerequisite" --gtest-root /home/wwz/sim-host-deps/googletest \
    --openssl-root /home/wwz/coreService/multisim/.host-deps/openssl-root \
    --runtime-root /home/wwz/coreService/multisim/.host-deps/runtime-root
set -eu
export TMPDIR=/home/wwz/coreService/coreService20261228/.sim-flow-runtime/tmp/p5-2-t01
cd /home/wwz/coreService/coreService20261228/.sim-flow-runtime/build/out-p5-2-t01/build
cat > off.cpp <<'CPP'
#include "esim_manager.h"
#include "telephony_errors.h"
#include <cassert>
#include <cstdio>
#ifdef CORE_SERVICE_SUPPORT_ESIM
#error Feature must be disabled
#endif
using namespace OHOS::Telephony;
// External parameter service is unavailable at bootstrap.
extern "C" int GetParameter(const char *, const char *, char *, unsigned int) { return -1; }
int main()
{
    EsimManager manager(nullptr);
    assert(!manager.OnInit(1));
    const int code = TELEPHONY_ERR_CORE_SERVICE_NOT_SUPPORTED_ESIM;
    for (int slot : {0, 2, -1}) {
        int port = 47;
        std::u16string eid = u"seed";
        GetEuiccProfileInfoListInnerResult inventory;
        inventory.result_ = 17;
        EuiccInfo2 info;
        info.resultCode_ = 19;
        EuiccNotificationList list;
        list.euiccNotification_.push_back({});
        EuiccNotification entry;
        entry.seq_ = 52;
        assert(manager.GetEid(slot, eid) == code && eid == u"seed");
        assert(manager.GetEuiccProfileInfoList(slot, inventory) == code && inventory.result_ == 17);
        assert(manager.GetEuiccInfo2(slot, 3, info) == code && info.resultCode_ == 19);
        assert(manager.GetEsimPortIndex(slot, port) == code && port == 47);
        assert(manager.ListNotifications(slot, 4, EsimEvent::EVENT_ALL, list) == code);
        assert(manager.RetrieveNotificationList(slot, 4, EsimEvent::EVENT_ALL, list) == code);
        assert(list.euiccNotification_.size() == 1);
        assert(manager.RetrieveNotification(slot, 4, 37, entry) == code && entry.seq_ == 52);
        assert(manager.RemoveNotificationFromList(slot, 4, 37, port) == code && port == 47);
        std::printf("PASS Feature-off slot=%d code=%d outputs unchanged\n", slot, code);
    }
}
CPP
python3 -B - <<'PY'
import json, shlex, subprocess
row = next(r for r in json.load(open('compile_commands.json')) if r['file'].endswith('/esim_manager.cpp'))
args = shlex.split(row['command'])
includes = [a for a in args if a.startswith('-I')]
prelude = args[args.index('-include') + 1]
subprocess.run(['clang++','-std=c++17','-DLOG_DOMAIN=0xD001F04',*includes,'-include',prelude,
                row['file'],'off.cpp','-o','esim_off'],check=True)
PY
./esim_off
```

实际输出

```text
PASS Feature-off slot=0 code=83886123 outputs unchanged
PASS Feature-off slot=2 code=83886123 outputs unchanged
PASS Feature-off slot=-1 code=83886123 outputs unchanged
```

## SIM-047 与 SIM-052 开启特性

T1 追踪 CoreManagerInner 转发至 EsimManager，后者在 OnInit 依据服务能力创建两组 EsimFile 并跳过保留槽。GetEid 命中非空缓存即返回。普通请求端口先写，库存 Port 字段与设备开通的 MEP 命令端口各自独立。低优先级四个入口保留外层成功和各自卡侧错误。批量回包写列举缓存，原批量调用仍返回空，后续列举解析失败取到更新后的缓存。

同组源码中的禁用先写分槽参数、后写总参数并忽略 refresh。切换卡命令失败也写偏好。删除和改名保留默认错误。CancelSession 与卡内重置、地址、偏好归 P5.2-T02。注册及注销依相同槽边界和非空对象检查，按事件注册，数量事件回送数量，其他范围内事件投递槽号。CA 无卡忽略成功，异步转交后未在当前 ProcessCommandByCa 看到定时关闭。CA、服务事件及产品接入不由本卡实现。

T2 在基线 `1cd956dfb540f7954a544e1a7a4599869e565461` 加本次测试后，沿用上方运行命令，过滤器改为 `LegacyEsimHost.Profile*`，加 `--full-evidence`，输出目录为 `/home/wwz/coreService/coreService20261228/.sim-flow-runtime/reports/sim-reports-p5-2-t01/t2`。报告 `sim-2bccs242/result.json` 中 ProfileAvailability、ProfileReads、ProfileReadTimeouts 全通过。13 行真实读回含库存由一条变为空、端口 3 切 9 后开通失败、批量返回空而列举错误读回序号 38、移除返回卡错误 7。无应答库存返回 10007 且为空，列举超时为空，两次各至少 20 秒并各关一次。

## T3 干净提交验证

T2 为 `dc3180289ae7df3fa8ae9781658cc1e93dedbfb6`，T3 为 `e86c09e2ffa05f6c21a2d7df58f364c313b9cfa7`。下表 test.py 报告的 head 均指向 T3，uncommitted_files 均为空。报告根目录为 `/home/wwz/coreService/coreService20261228/.sim-flow-runtime/reports/sim-reports-p5-2-t01`。在该提交的部件根执行，独立关闭特性的脚本在上文。用 Bash 子 Shell 执行独立脚本可避免改变当前目录。

```bash
export TMPDIR=/home/wwz/coreService/coreService20261228/.sim-flow-runtime/tmp/p5-2-t01
P=/home/wwz/coreService/coreService20261228/.sim-flow-runtime/reports/sim-reports-p5-2-t01
O=/home/wwz/coreService/coreService20261228/.sim-flow-runtime/build/out-p5-2-t01
S=services/multisim/test/scripts
mkdir -p "$P" "$O" "$TMPDIR"
run_host() {
    local label="$1"
    shift
    env -u SIM_GOVERNANCE_TRUSTED_BASE python3 -B "$S/test.py" "$@" --jobs 3 --out "$O" --output "$P/$label" \
        --gtest-root /home/wwz/sim-host-deps/googletest \
        --openssl-root /home/wwz/coreService/multisim/.host-deps/openssl-root \
        --runtime-root /home/wwz/coreService/multisim/.host-deps/runtime-root
}
run_host both run --backend both --filter SIM-EUICC-PROFILE-READS --full-evidence
run_host mutation mutation --filter BV-EUICC-PORT-RESET:BV-EUICC-BULK-OUTPUT:BV-TARGET-EUICC-PORT:BV-TARGET-EUICC-INVENTORY:BV-TARGET-EUICC-SEQUENCE:BV-TARGET-EUICC-REMOVAL
run_host tsan run --backend target --target sim_test_target_host --sanitizer tsan --filter 'MigrationP52T01.*' --full-evidence
run_host asan run --backend target --target sim_test_target_host --sanitizer asan --filter 'MigrationP52T01.*' --full-evidence
run_host legacy all --backend legacy
run_host target all --backend target
run_host integrity integrity
python3 -B "$S/run_architecture.py" --with-gn --migration --output /home/wwz/coreService/coreService20261228/.sim-flow-runtime/arch/sim-arch-p5-2-t01
```

| 验证 | 实测 | 相对报告路径 |
| --- | --- | --- |
| Both | 13 行一致，Oracle 通过，批准差异和待决差异均为零 | `both/sim-paridh7e/result.json` |
| 变体 | Legacy 两项、Target 四项均命中预期断言，恢复后通过 | `mutation/sim-n7wtdj6h/behavior-mutate/result.json` |
| Legacy 全量 | 264 项，9 项执行审计，587 项技术自测，退出码 0 | `legacy/sim-ag60oes6/result.json` |
| Target 全量 | 560 项，8 项执行审计，587 项技术自测，退出码 0 | `target/sim-lez8e7ld/result.json` |
| Target TSan | 8 项通过 | `tsan/sim-aqogli16/result.json` |
| Target ASan | 8 项通过 | `asan/sim-oqiqi832/result.json` |
| 完整性 | 通过 | `integrity/sim-sak2rx4u/result.json` |
| GN、迁移架构与静态检查 | 通过 | `arch.log`、`static-code.log` |
| Legacy 独立关闭特性 | 原版管理器，三个槽的输出与上方实测逐字一致 | `off-clean.log` |

端口负控丢弃最后一次请求，库存负控丢弃卡侧 Port。通知负控分别错误返回批量清单、丢弃序号或吞掉移除错误。恢复后再次检查原始调用。历史缺陷回放记录原样保留。Target 使用显式能力快照，未引入 eSIM 宏。普通与低优先级文件独立等待，设备域由传入的端口负责。超时、重复及迟到回执、回调内完成、Stop 与换代均有定向覆盖。

静态检查包含命名、文档引用、测试和产品源码清单、流程目录、任务板、结构、共享二进制、上游同步、替换接缝及决策一致性。共享场景仅接受白名单头文件，初版完整性检查发现的函数包装器依赖已在 T3 换成模板，13 行输入、断言和摘要保持不变。

## 兼容准入复查

在只补证据的后续提交上，沿用上方的 P 和 S。使用本次原始报告时运行以下命令。若重新取证，请将两个报告路径换为对应的新会话目录。

```bash
python3 -B "$S/task_board.py" --check
python3 -B "$S/task_board.py" --check-decisions
python3 -B "$S/behavior_evidence.py" check --task P5.2-T01
python3 -B "$S/behavior_evidence.py" admit --task P5.2-T01 \
    --report "$P/both/sim-paridh7e/result.json" \
    --report "$P/mutation/sim-n7wtdj6h/behavior-mutate/result.json"
```

## 交付边界

只登记既有 runtime_contracts 的四个 Card 文件和生成清单，未改 Host BUILD.gn 或 host_build_contract.py。Info2 验证原始回包、结果码及普通请求端口。未宣称覆盖全部能力和合约字段。缓存不写账户绑定。未启用产品入口，未改变 Legacy 写权。上层投影、Profile 变更、真卡、物理通道共享与原生构建仍需接续验证。独立 T4 待执行。

本次 sim-task 明确要求追加变更报告，并将原来缺省的 T4 显式记为 NOT_RUN。单独调用通用 delivery_rules 的文件和台账检查时，前者会提示 DLV-SCOPE，后者会提示 DLV-RECEIPT。任务仍是 PLANNED，没有提交审核回执，没有修改允许范围、检查器或历史审核。
