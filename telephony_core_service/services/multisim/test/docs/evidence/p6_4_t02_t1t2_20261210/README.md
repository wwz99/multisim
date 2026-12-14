# P6.4-T02 用户切换、重连和诊断 — T1/T2 取证

- 实际输入 SHA：`e171313a945cc386a5dba141de51bbd620348d47`
- 后端：Target Host（`sim_test_target_host`）；Legacy 无既有用例（existing_tests 空）
- 阶段结论：**组件（Host）范围 T1/T2 取证；T3/T4 不执行**。产品门禁 Registry/CES/Hub/SA NOT_RUN。

## 一、11 函数取证刻画（T1 只读）

| 函数 | 关键语义 |
| --- | --- |
| MultiSimMonitor::InitListener @ multi_sim_monitor.cpp:483 | Lease Registration；samgrProxy/statusChangeListener_ null return；SubscribeSystemAbility(COMMON_EVENT_SERVICE_ID / TELEPHONY_STATE_REGISTRY_SYS_ABILITY_ID)；CheckOpcNeedUpdata(false) |
| MultiSimMonitor::SubscribeDataShareReady @ multi_sim_monitor.cpp:548 | dataShareSubscriber_ 已订阅 return；注册 DATA_SHARE_READY CES；SendEvent(RETRY_RESET_OPKEY_CONFIG, RETRY_TIME) |
| MultiSimMonitor::OnDataShareReady @ multi_sim_monitor.cpp:573 | isDataShareReady_=true；`lastUserId_!=-1 或 userId!=-1` 才 CheckDataShareError/CheckSimNotifyRegister/CheckSimPresentWhenReboot |
| MultiSimMonitor::InitData @ multi_sim_monitor.cpp:324 | 无效槽/已加载/controller null/eSIM 停用 return；InitData 失败排重试；成功 NotifySimAccountChanged + NotifyObserver(ACCOUNT_LOADED) + ReportEventToChr |
| SimStateTracker::ProcessSimRecordLoad @ sim_state_tracker.cpp:53 | slotId 不符 return；置 SIM_RECORDS_LOADED；IS_BLOCK_LOAD_OPERATORCONFIG==true 置 BLOCKED return；SetMatchSimReason；按 IsNeedUpdateCarrierConfig 选 STATE_PARA_UPDATE/LOADED |
| TelephonyDataHelper::CreateSimHelper @ telephony_data_helper.cpp:53/63 | 两重载 CreateDataHelper(SIM_URI, "", [waitTime])；默认重载 ""，显式重载 waitTime |
| MultiSimMonitor::UpdateAllSimData @ multi_sim_monitor.cpp:635 | UpdateUserIdRecord；`(userId==NORMAL_USERID && isSimStateChange_) 或 (!isRecord && userId!=NORMAL_USERID)` → SendEvent(RESET_OPKEY_CONFIG) |
| MultiSimMonitor::OnUserSwitched @ multi_sim_monitor.cpp:645 | Lease Callback；`userId!=-1 && isDataShareReady_` → CheckDataShareError/CheckSimNotifyRegister；`userId!=0 && isDataShareReady_` → UpdateAllSimData；SetLastUserId |
| CoreServiceDumpHelper::Dump @ core_service_dump_helper.cpp:26 | result.clear()→ShowHelp/ShowCoreServiceTimeInfo/ShowCoreServiceInfo→return true（to_utf8 转码，脱敏/匿名化由 ShowCoreServiceInfo 处理） |
| SimStateHandle::ProcessEvent @ sim_state_handle.cpp:850 | 按 InnerEventId 分派 memberFuncMap_；NCFG 完成后 SyncSimMatchResponse；Stop 前 UnInit |

## 二、本卡新增 DECISION_REQUIRED 待裁决清单

| 编号 | 语义分歧/边界歧义 | Legacy 侧 | Target 侧 | 复现/裁决条件 |
| --- | --- | --- | --- | --- |
| D1 | DataShare ready 触发条件 | multi_sim_monitor.cpp:576 `lastUserId_!=-1 || userId!=-1` | 无等价（产品 DataShare 接线） | 首启动 lastUserId_=-1 且 userId=-1 不触发；条件边界需裁决 |
| D2 | 用户切换双条件不对称 | OnUserSwitched:647 `userId!=-1` 走 Check 但 :650 `userId!=0` 走 UpdateAllSimData（非主用户 0） | 无等价 | NORMAL_USERID/0 边界（常用 vs 非主用户）需裁决 |
| D3 | UpdateAllSimData RESET 触发 | :638 `(NORMAL_USERID && isSimStateChange_) 或 (!isRecord && userId!=NORMAL_USERID)` | 无等价 | isRecord/isSimStateChange_ 双门需裁决 |
| D4 | SIM/OPKEY URI | CreateSimHelper(SIM_URI) vs CreateOpKeyHelper(OPKEY_URI)（telephony_data_helper.cpp:48） | 无等价（DataShare 平台桥） | SIM/OPKEY 两 URI 归属需裁决 |
| D5 | 诊断匿名化 | CoreServiceDumpHelper::Dump 聚合 BindTime/EndTime/SpendTime + to_utf8 转码 | 无等价 | 脱敏/匿名化边界需裁决 |
| D6 | 重连恢复归属 | InitListener 订阅 CES/Registry SA 的 OnAdd/OnRemove 回调 → SubscribeDataShareReady/UpdateSimStateToStateRegistry | Target 无 SA 订阅端口 | SA 重连恢复归属（I/H vs 产品）需裁决 |

## 三、回归钉死（T2）

- 既有用例：**空**（existing_tests 空，commands.target/legacy/both 空）。
- 新增：`MigrationP64T02.PreservesCharacterizedBehavior`（test/cases/target/migration/p6_4_t02_test.cpp）刻画 Target 已有 SimAccountCallbackRegistry 的死亡清理→重连→通知快照（映射「重连恢复/静默死亡」），Target Host PASS。

## 四、剩余缺口

- 产品门禁 Registry/CES/Hub/SA：NOT_RUN（真实 DataShare ready、用户切换、重连恢复、诊断匿名化）。
- T3 实现：不执行；Target 无 DataShare/用户切换/诊断端口。
