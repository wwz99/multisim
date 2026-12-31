# 海外查询、写卡结果与隔离行三项裁决

架构负责人在 2026-12-31 的会话中裁决三项，原话与对应问题如下。依据版本为 `cf1953b57`（合入 `main` 时的基线）。本记录授予的是下文写明的修改范围；未授予生产切换、产品接线或任务验收。

## LD-10 海外运营商查询的空指针判断写反（P4.5-T01）

**裁决。** 采用登记的方案：修正判断，Target 不承接该入口。原话为“LD-10 →②”，对应的问题是“修正判断（`== nullptr` 时返空串并打错误日志，非空时下传到 `simAccountManager_[0]->GetOverseasCarrierBySimInfo`），即恢复调用方的本意”。

**依据。** [SimManager 源码](../services/sim/src/sim_manager.cpp)在 `GetOverseasCarrierBySimInfo` 中，管理器存在时返回空串，不存在时解引用空指针；`CoreManagerInner` 是真实调用方，正常配置下永远拿不到规则匹配结果。`simAccountManager_` 是按槽数 resize 的向量，元素可为空，因此修正同时判空向量与空元素。

**落地。** 提交 `b43048bdd`。`RealOverseasCarrier.ForwardFollowsLegacyContract` 冻结两行：管理器在位时经真实链下传（主机无 OpKey Provider，loader 返回默认空键），管理器缺失时返回空键；去掉修正后同一行以 SIGSEGV（exit -11）终止。Target `SimMatchingRuleView` 仍只承接规则匹配决策，管理器存在性判断不进 Target，`SIM-042.EF-MATCHING-RULE` 的覆盖边界不变。

## LD-16 写本机号码的结果类型可能不匹配（P1.4-T01、P1.4-T02）

**裁决。** 采用登记的方案：修正 `ProcessSetMsisdnDone` 改取 `DiallingNumbersHandlerResult`。原话为“随便你改，但是你必须保证跟原业务一致。不能破坏功能”。

**原业务的依据。** 上游同步（`9a9d4f9e2`，对齐 OpenHarmony `26ab42bff`）之前，`IccFileData` 没有 `serialId`，`ControllerToFileMsg` 与 `DiallingNumbersHandlerResult` 同为 72 字节，`exception` 同在偏移 56；`InnerEvent::GetUniqueObject<T>` 在非 RTTI 构建下只比较 `sizeof(T)`，读取被放行且字段恰好对齐，写卡成功返回成功、失败返回失败。同步之后两者变为 80 与 72 字节，读取被拒，写卡成功也返回失败。这是同步引入的回归，不是原有行为。

**落地。** 提交 `9f826b8dd`。`RealSimPrimary.NumberWritebackSetSuccessFollowsLegacyResult` 驱动真实写链经成功的 GET RESPONSE 与 UPDATE（0xdc）：修正后调用者得到成功；去掉修正后同一行在 UPDATE 已上线的情况下返回 `TELEPHONY_ERR_FAIL`（83886080）。既有 `set-fail` 行保持 `ERR_FAIL`，失败路径不变。此前台账把 83886080 写成“假成功”，实为失败码，一并更正。

**读取链不受影响。** `LoadSimOtherFile → GetDiallingNumbers → MSG_SIM_OBTAIN_MSISDN_DONE → ProcessGetMsisdnDone` 取的就是 `DiallingNumbersHandlerResult`，类型精确匹配。

## LD-35 PIN 等待设备应答的超时回执（P6.5-T01）的隔离行

**裁决。** 原话为“LD-35→③”，对应的问题是“该隔离行是③按批准差异登记”。`SIM-058.REQUEST-WAIT-RECEIPT-ISOLATION` 按批准差异登记：两侧驱动不同入口，Legacy 一侧经 `SimStateManager::UnlockPin`，Target 一侧观察请求存储，同一业务的双端结果不作为兼容证据；跨 cardEpoch / RuntimeEpoch 的旧代次应答拒绝由 Target 的 LD-20 契约验收。

**不改的部分。** LD-35 已批准的方案 B（20 秒等待预算）与其行为范围 `SIM-058.PIN-ENTRY-WAIT-RECEIPT` 不变；`SIM-058.PIN-UNLOCK-WAIT-TIME` 与 `SIM-058.PIN-UNLOCK-STOP` 的双端断言不变。产品环境的 FFRT、Binder 与设备结束先后仍归 P7.3 联验。
