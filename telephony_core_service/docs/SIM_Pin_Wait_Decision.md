# PIN 等待设备应答的超时裁决

架构负责人在 2026-12-27 的会话中分三次裁决：

- UTC 2026-12-28T06:36:59Z，原话为“LD-35 按你的建议，由 Pin owner 提供超时”。当时的建议写的是 3 秒。
- UTC 2026-12-28T07:14:41Z，原话为“两个问题都同意”。其中第二个问题是：“`LD-35`：你是否同时代表业务负责人确认这项裁决，同意 `loop/ld35-decision` 分支在独立审核通过后合入 `main`，并同意把 P6.5-T01 的允许修改范围放宽到 `card/security/` 和模块装配处的接线，由我实现 3 秒超时？”
- UTC 2026-12-28T07:22:16Z，原话为“同意，按 Legacy 实际值定为 20 秒”。对应的问题是：“`UnlockPin` 和 `UnlockPuk` 的超时是否按 Legacy 的实际值定为 20 秒，并以此更正 `LD-35` 的裁决记录，在独立审核通过后合入 `main`？”

第三次更正了时限，其余不变，**以 20 秒为准**。依据版本为 `e6ac3724baa19f368d596080a14939a4ed4f8b78`。裁决限 P6.5-T01 的等待超时分支，进入可信基线后使用。本记录未授予 AI 新权限，未批准 Oracle 差异、生产切换或任务验收。

**范围。** P6.5-T01 的允许修改范围增加 `services/multisim/card/security/`，以及装配处的 `sim_module_factory.cpp` 和 `sim_module.h`，只用于接入本项等待。装配目录的其他文件不在内。P2.3-T01 和 P2.3-T02 的归属不变。2026-12-28 又为停止顺序增加两个文件，见[停止时仍在等待的调用者](#pin-stop-scope)。

## LD-35 PIN 等待设备应答的超时回执（P6.5-T01）

**裁决。** 采用登记的方案 B。PIN 业务 Owner 为 UnlockPin 和 UnlockPuk 提供与 Legacy 相同的 20 秒等待预算。到时仍无设备应答，向原调用者交付一次失败，只结清原调用者的等待。设备命令仍可由带原票据的晚回收据结清。不复制 Legacy 的共用应答标志。

**时限的依据。** [Legacy 源码](../services/sim/src/sim_state_manager.cpp)中 UnlockPin（第 210 行）和 UnlockPuk（第 251 行）等待 `WAIT_TIME_LONG_SECOND`，即 20 秒。UnlockPin2（第 419 行）等待 `WAIT_TIME_SECOND`，即 3 秒。三者超时都返回 `CORE_ERR_SIM_CARD_UPDATE_FAILED`。LD-35 登记时把 UnlockPin 也写成 3 秒，原因是双端用例的 Legacy 一侧用 UnlockPin2 观察超时。Target 还没有 PIN2 和 PUK2 入口，其时限不在本裁决内。

**差异的依据。** Target 的 [PIN 运行时](../services/multisim/card/security/pin_unlock_runtime.cpp)已能交付超时结果，但没有任何一方在到时后发出它，见[双端评审证据](../services/multisim/test/docs/evidence/p6_5_t01_ld35_review.md)。

**待验与回退。** 裁决不等于实现。实现前，`SIM-058.PIN-ENTRY-WAIT-RECEIPT` 的 `wait-timeout/outcome` 和 `wait-timeout/unit-seconds` 两行保持 DecisionOpen。实现后，Legacy 一侧改用 UnlockPin 观察超时，两行改为双端断言，并覆盖到时前应答、到时后晚回、重复应答、换卡和停止时仍有等待。若原调用者收到两次结果，或晚回收据影响了后续命令，停用 Target 接线，保留 Legacy。

<a id="pin-stop-scope"></a>

## 停止时仍在等待的调用者（P6.5-T01）

架构负责人在 UTC 2026-12-29T01:28:27Z（会话当地日期 2026-12-28）确认，原话为“同意，按建议方案做，直到停止顺序的修改合入 main”。对应的问题是：“是否同意按建议方案做：给 `P6.5-T01` 的允许范围加上 `primary_host_lifecycle.h` 和 `primary_host_lifecycle.cpp`，把第二件事的前两段分别记到 `P2.3-T01` 和 `P6.1-T01`，独立审核通过后合入 `main`，然后由我在 `P6.5-T01` 里实现停止顺序的修改，同样经独立审核后合入 `main`？”问题中的“第二件事”指超时后同一卡域一直拒绝新的 PIN 命令。依据版本为 `263bbb13faf9bc0beda8821c6d991c899dca212d`。

上面的问题没有写明停止顺序还要修改原先“只用于接入本项等待”的文件，因此又单独问了一次。架构负责人在 UTC 2026-12-29T03:55:44Z 确认，原话为“同意，修改这四个文件和那条测试，直到合入 main”。对应的问题是：“是否同意我在 `P6.5-T01` 中为修复这个缺陷修改上述四个文件，并把那条测试改为检查修复后的行为？”四个文件是 `pin_unlock_runtime.h`、`pin_unlock_runtime.cpp`、`sim_module_factory.cpp` 和 `sim_module.h`，测试是 `PinEntryStopCancelsTheWaitAndKeepsTheReply`，提问时都已逐一列出。

**范围。** P6.5-T01 的允许修改范围增加装配目录的 `primary_host_lifecycle.h` 和 `primary_host_lifecycle.cpp`，只用于本项停止顺序。上面四个文件也可用于本项，用途只限这两项。不改 LD-35 的裁决，不改 Legacy 和 Oracle，不涉及产品进程由谁触发停止。这些文件属于共享装配文件，P6.5-T01 只为本项修改，P6.1-T02 仍负责其余停止和重建，实施前合并最新 `main`。

**断言的例外。** 本卡的 `MigrationP65T01.PinEntryStopCancelsTheWaitAndKeepsTheReply` 断言停止时等待被取消、满 20 秒后没有结果，与本项要做到的结果相反。其中与等待被取消有关的断言随本项更新，原应答仍交付一次、之后报告 Drained 的断言保留，用例可以改名。其他已有停止用例的断言不变。依据是上面的第二次确认。

**要做到的结果。** 停止时，已经下发且调用者仍在等待应答的 UnlockPin 或 UnlockPuk，其调用者仍能得到原应答，或在满 20 秒时得到一次超时失败。停止仍立即拒绝新请求。依据是 [Legacy 停止流程](../services/sim/src/sim_manager.cpp)：`SimManager::Stop` 最多用 75 秒等已接纳的调用返回，之后才封闭。75 秒内没有等到时返回失败，不封闭。Legacy 目前没有这一情形的用例，先补用例，再改 Target。

**超时后的隔离由谁解除。** 分成三段，本次只登记归属，没有实现：

- 设备晚些时候应答了原命令：由 P2.3-T01 读取当前锁状态并提交已核实的收据。模块转发处的接线不在它的允许范围内，实施前另行申请。
- 把设备端口接到真实 RIL 的生产适配器：记入 P6.1-T01 的产品集成计划，仍受产品门禁约束。
- 设备一直不应答：Host 上无法证明原命令已经结束，凭据归 P7.3。
