# P2.4-T02 T1/T2 只读取证与行为刻画（PLMN/TLV/ASN.1 纯解析）

- HEAD（实际输入 SHA）：`e171313a945cc386a5dba141de51bbd620348d47`
- 分支：`main`；工作区含他人未提交改动（见「共享与边界」）
- 阶段：T1 定向只读取证 + T2 行为刻画（status=T1_T2_READY；T3 实现受「硬前置/契约/测试证据齐备」门禁，见末尾）
- Owner：Card；Target `services/multisim/card/records/codec/`（当前仅有 P2.4-T01 的 `cphs_codec.{h,cpp}`，无 PLMN/TLV 解析，target_existing_files 为空）

## 零、任务范围校正（SOURCE_CONFIRMED，只读）

任务 `legacy_source` 的 7 个锚点中，5 个 CPHS/SPN 锚点属 **P2.4-T01（GSM/CPHS/号码纯解码）**，非本卡可执行入口：

- `SIMUtils::Cphs7bitDecodeChar`（sim_utils.cpp:212）、`SIMUtils::Cphs7bitConvertToString`（sim_utils.cpp:234）、`SimFile::ProcessGetSpnCphsDone`（sim_file.cpp:1591）、`SimFile::ProcessGetSpnShortCphsDone`（sim_file.cpp:1610）、`SimFileParse::ParseSpn`（sim_file_parse.cpp:30）—— 均由 P2.4-T01 覆盖（`cphs_codec.cpp` 已实现 `DecodeCphsName/Gsm7bitDecode/NumberDecode/ParseSpn`）。

本卡真实可执行入口（PLMN/TLV/ASN.1 纯解析）：

| 域 | 生产入口 | 源码 |
| --- | --- | --- |
| PLMN（网络标识） | `SIMUtils::BcdPlmnConvertToString`；`SimFileParse::ParseOpl/ParseOpl5g/ParseEhplmn/ParseSpdi/ParsePnn` | services/sim/src/sim_utils.cpp:152；sim_file_parse.cpp:59/103/142/180/195 |
| TLV（带长度结构化数据） | `TagService`（Next/GetTagCode/GetValue/GetLength） | services/sim/src/tag_service.cpp |
| ASN.1（eSIM 结构化数据） | `EsimFile::Asn1ParseResponse/ProcessAuthenticateServer/ProcessLoadBoundProfilePackage` → 共享 `utils/codec/asn1_{decoder,node,utils,builder}` | services/sim/src/esim_file.cpp:514/3036/2114；utils/codec/ |

## 一、Legacy 调用链（SOURCE_CONFIRMED，只读）

### 1. PLMN 纯解析 `SIMUtils::BcdPlmnConvertToString`（sim_utils.cpp:152）

```cpp
std::string BcdPlmnConvertToString(const std::string &data, int offset) {
    std::string plmn = "";
    if (data.size() >= offset + MCCMNC_LEN(6) && data[offset] != 'F') {
        plmn += data[offset+1]; plmn += data[offset+0]; plmn += data[offset+3];  // MCC 三数字
        plmn += data[offset+5]; plmn += data[offset+4];                          // MNC 前两数字
        if (data[offset+2] != 'F') plmn += data[offset+2];                       // MNC 第三数字（非 F 才追加）
    }
    return plmn;
}
```

- 输入是 hex 字符串（非原始字节），取 `offset..offset+5` 共 6 个 hex 字符（3 字节 BCD PLMN）。
- 输出是 6 字符的**定序置换**：`data[o+1] data[o+0] data[o+3] data[o+5] data[o+4]`，可选追加 `data[o+2]`（当 `!= 'F'`）。
- 这是字节级行为（含 MNC 数字置换序），迁移必须逐字节保留，不判对错。
- 边界（对应 acceptance「截断/填充/长度边界」）：
  - 截断：`data.size() < offset+6` → 返回 `""`。
  - 填充（前导 F）：`data[offset]=='F'` → 返回 `""`。
  - 填充（MNC 第三位 F）：`data[offset+2]=='F'` → 跳过（2 位 MNC）。
  - 长度边界：恰好 `size == offset+6` 才进入解码；`data.at(offset)` 在满足长度前提下安全。
- 字节级 Oracle 样本（本机复算）：`"64F001"→"46010"`、`"641000"→"460001"`、`"64F0"→""`、`"F64001"→""`、`""→""`、`"46000F"→"640F00"`。

### 2. PLMN 消费者（sim_file_parse.cpp）

- `ParseOpl`（:103）：`records` 空→clear 返回；逐条 `dataOpl.size()!=16` 跳过；`regex [0-9a-fA-F]+` 不匹配跳过；`BcdPlmnConvertToString(dataOpl,0)` 空跳过；`lacStart/lacEnd` 取 `substr(6,4)`/`substr(10,4)`（strtol base16），`pnnRecordId` 取 `substr(14,2)`。写入 `simFile.oplFiles_`。
- `ParseOpl5g`（:142）：同构，`size!=20` 跳过；`lacStart/lacEnd` 取 `substr(6,4)`/`substr(10,4)`，`pnnRecordId` 取 `substr(14,2)`。写入 `simFile.opl5gFiles_`。
- `ParseEhplmn`（:180）：`data.size()<6 || >65535`→返回；每 6 字符 `BcdPlmnConvertToString(data,i)`，非空 `insert` 进 `ehplmns_`（set 去重）。
- `ParseSpdi`（:195）：空返回；用 `TagService` 找到 `TAG_SPDI(0xA3)` 取其 value 再解一层 TLV，找到 `TAG_SPDI_PLMN_LIST(0x80)` 取其 value；`HexVecToHexStr` 后按 6 字符 `BcdPlmnConvertToString` 进 `spdiPlmns_`。
- `ParsePnn`（:59）：PNN 记录用内联 TLV（非 TagService）：`tlv[NETWORK_NAME_IEI]==0x43`（长名）且长度满足才 `Gsm7bitConvertToString(tlv+3, len-1, scheme)`；短名同理 `0x45`。`Gsm7bitConvertToString` 已由 P2.4-T01 迁移（`cphs_codec.cpp`）。

### 3. TLV 纯解析 `TagService`（tag_service.cpp）

- 构造（string）：`data.empty() || size%2` → 直接 return（`data_` 空）；否则每 2 hex 用 `std::from_chars(...,16)` 解一个字节（非法 hex 时 `res` 保持 0，等价 `HexCharConvertToInt` 回退）。
- 构造（vector）：复制。
- `Next()`：
  1. `!hasNext_ || offset_>=size` → false。
  2. 解析 tag：`TagFunc` 单字节，`0x00`/`0xFF` → ERROR（`hasNext_=false`，返回 false）；否则 hex 串 2 字符，FINISH，`offset_++`。
  3. 解析 length：`LengthFunc` 单字节 `<0x80`→直值 FINISH；`==0x81`→len=0 CONTINUE（下一字节为 length）；其余（`0x80`、`0x82..0xFF`）→ ERROR。
  4. 解析 value：`dataOffset_=offset_`，`offset_+=length_`，`offset_>size` → `hasNext_=false`。
  5. 返回 `hasNext_`。
- `GetTagCode()`：`tag_` 非法 hex → `ERR(-1)`；否则 `stoi(tag_,16)`。
- `GetValue(result)`：读 `length_` 字节（`data_.at()`，越界会 throw —— 调用方须先遵守 `Next()` 返回值）。
- `GetLength()`：返回 `length_`。
- 边界（对应「未知 tag / 长度边界」）：
  - 未知 tag：`0x00`/`0xFF` → `Next()` false（停止）。
  - 长度边界：length 形式 `0x80`/`0x82..0xFF` → ERROR；`length` 超过剩余数据 → `hasNext_=false`。
  - 截断：value 长度越过 `data_.size()` → `Next()` 返回 false，但 `dataOffset_` 已指向 value 起点（部分可读由调用方决定是否消费）。

### 4. ASN.1 纯解析（共享 `utils/codec/asn1_*`）

- `EsimFile::Asn1ParseResponse`（esim_file.cpp:514）：`Asn1Decoder(response,0,respLength)`；`!Asn1HasNextNode()` 返回 null；`Asn1NextNode()` 得根节点。`ProcessAuthenticateServer`（:3036）、`ProcessLoadBoundProfilePackage`（:2114）经 `Asn1ParseResponse` 与 `Asn1Node::Asn1GetChild/Asn1GetChildren/Asn1AsBytes/Asn1AsInteger/Asn1AsString/Asn1AsBits` 消费。
- `Asn1Decoder`（asn1_decoder.cpp）：构造做边界校验（`offset+decodeLen > src.size()` 或溢出 → 不装数据）；`Asn1NextNode` 解析 tag（低 5 位 `0x1F` 时为多字节 tag）+ length（短形 `<0x80`，长形 `0x80|lenLen`）+ value；任何不完整/越界 → 返回 `nullptr`。
- `Asn1Node`（asn1_node.cpp）：`Asn1GetChild`（非构造/构建失败/未找到 → null）、`Asn1AsBytes`（构造节点/空数据/越界 → 0）、`Asn1AsInteger`（构造/空 → -1）、`Asn1AsString/Asn1AsBits`（同 → 0/空）。
- **契约**：错误分支的业务返回统一为 `nullptr/0/-1/空`；各错误分支的 `TELEPHONY_LOGE` 诊断字符串彼此不同，**不能从日志值派生业务返回**（对应 behavior_contracts「共享 ASN.1 的本次差异为错误分支诊断值」）。

## 二、Target 对应与证据矛盾

- Target 目录 `services/multisim/card/records/codec/` 当前仅有 P2.4-T01 的 `cphs_codec.{h,cpp}`（CPHS/GSM7/BCD/ParseSpn），**无 PLMN/TLV 解析实现**（T3 待，本卡不提前实现）。
- ASN.1 为**共享公共 utils**（`utils/codec/asn1_*`，不在 Card 的 `target_reverse`，非 Card 所有者）：对应 acceptance「公共 utils 维持原链接归属」，本卡只**复用/链接**，**不迁移、不复制**进 `card/records/codec/`。
- 证据矛盾：无（Legacy 源码只读一致；Target PLMN/TLV 尚未实现，ASN.1 为共享 utils 且 git 干净）。
- MNC 数字置换序（`data[o+5] data[o+4]` 后补 `data[o+2]`）与 3GPP 常见「MNC1 MNC2 MNC3」序不同 —— **已裁决（2026-12-10）**：逐字节照抄旧顺序，保留 Legacy 字节级行为，T3 逐字节复刻，不修正语义。

## 三、T2 行为刻画与回归 Oracle

- 无已注册的统一 Host PLMN/TLV/ASN.1 用例（`list --backend target` 无 plmn/tlv/asn/codec 命中；`list --backend legacy` 仅 `SimRecordsCodec.CphsNameTerminatesAtFirstPaddingByte` 属 P2.4-T01）。
- 既有 Legacy HWTEST（OpenHarmony unittest 树，非 multisim `test.py` 框架，本轮 NOT_RUN）：
  - `Telephony_TagService_001`（test/unittest/core_service_gtest/zero_branch_test.cpp:969）：空串/奇数长（`"12345"`）→ `data_` 空；偶数长（`"123456"`）→ 3 字节；`GetTagCode()!=1`；`Next()` 全 false（含 length 52 越界截断）。
  - `Telephony_TagService`（zero_branch_test_sim_ril.cpp:1143）：`TagService("")`→`data_.size()==0`；`TagService("1234")`→`data_.size()==2`。
  - `utils_codec_gtest/asn1_{decoder,node,utils,builder}_test.cpp`：共享 ASN.1 解码单测。
- 本卡 T2 回归 Oracle（字节级，供 T3 实现后固化 Golden）：

| 域 | 输入 | 期望 |
| --- | --- | --- |
| PLMN 正常 2 位 MNC | `BcdPlmnConvertToString("64F001",0)` | `"46010"` |
| PLMN 正常 3 位 MNC | `BcdPlmnConvertToString("641000",0)` | `"460001"` |
| PLMN 截断 | `BcdPlmnConvertToString("64F0",0)` | `""` |
| PLMN 前导 F 填充 | `BcdPlmnConvertToString("F64001",0)` | `""` |
| PLMN 空串 | `BcdPlmnConvertToString("",0)` | `""` |
| TLV 未知 tag 0x00/0xFF | `TagService({0x00,...}).Next()` / `TagService({0xFF,...}).Next()` | `false` |
| TLV length 越界截断 | `TagService({0x12,0x34,0x56}).Next()` | `false` |
| TLV length 形式 0x80/0x82 | `TagService({0x01,0x80,...}).Next()` | `false` |
| TLV 正常 1 字节 tag+短 length | `TagService({0x01,0x02,0x41,0x42})` → Next()/GetTagCode()/GetLength()/GetValue() | true / 1 / 2 / `{0x41,0x42}` |
| ASN.1 错误分支 | 不完整/越界 `Asn1Decoder` → `Asn1NextNode()` | `nullptr`（业务返回，不派生日志值） |

- 副作用断言（T3 测试须覆盖）：PLMN/TLV/ASN.1 为纯解析，**不写库、不发卡命令、不发通知**（无 Owner 业务事实写入）。

## 四、T3 实现与验证（2026-12-10）

授权：用户 2026-12-10 明确授权推进 T3；MNC 数字置换序裁决为「逐字节照抄旧顺序」。

### 新增/修改文件

| 文件 | 性质 |
| --- | --- |
| `card/records/codec/plmn_tlv_codec.h` | 新增：`DecodePlmn`（PLMN 纯解析）+ `SimTlvCursor`（BER-TLV 游标），无异常/RTTI |
| `card/records/codec/plmn_tlv_codec.cpp` | 新增：实现，逐字节复现 Legacy `BcdPlmnConvertToString` + `TagService` |
| `test/cases/target/migration/p2_4_t02_test.cpp` | 新增：`MigrationP24T02.PreservesCharacterizedBehavior` + `TlvCursorMatchesLegacy` |
| `services/multisim/BUILD.gn` | `runtime_codec` source_set 登记 plmn_tlv_codec |
| `sim_target_sources.gni` / `test/cases/sources.gni` | 源表登记（P6.2-T01 维护人统一注册） |
| `test/cases/architecture/check_structure.py` | `runtime_codec` group 登记（跨 Owner，P6.2-T01 复核） |

ASN.1 复用共享 `utils/codec/asn1_*`，未新增/迁移（公共 utils 维持原链接归属）。

### 验证结果

| 项 | 结果 | 证据 |
| --- | --- | --- |
| 精确测试 `MigrationP24T02.*`（2 例） | PASS full_pass | `.host-out/results/sim-8sk35xf7/result.json` |
| Target 全量回归（309 例） | PASS 309/309 | `.host-out/results/sim-jmhni_8z/result.json` |
| language compliance | PASS | — |
| flow metadata（2 block） | PASS | — |
| structure | FAIL（非本卡） | `device/radio/routing_freezer.h`（P3.4-T01 他人未提交） |
| migration | FAIL（本卡登记） | BUILD.gn differs，台账待 P6.2-T01 更新 |
| technical | FAIL（非本卡） | `p1_1_t01_test.cpp:226` 无效 production symbol（P1.1-T01 他人） |
| integrity | FAIL（环境） | `gn format --dry-run test/BUILD.gn`（非本卡 BUILD.gn） |
| 产品门禁「原生编译/平台差异」 | NOT_RUN | 无产品树/真机 |

### 注释一致性自检

对照实现逐项检查 plmn_tlv_codec.h/cpp 的 Doxygen 函数头、参数/返回值、关键流程与常量注释：均以 Legacy 源码为依据，无空泛/凑数/失真说明。修正两处模糊注释（`kLengthShortFormLimit` 长度形式、DecodePlmn 的 MCC/MNC 字节级置换序表述）。无异常/RTTI/`stoi`/容器 `at` 依赖（`ReadTagCode()` 用 int 直接存、`ReadValue()` 显式边界检查）。待确认问题：无。

## 五、跨 Owner 登记与剩余

### 1. 共享文件登记（本卡侧已完成，待 P6.2-T01 复核）

本卡 T3 引入的生产/测试源已在以下共享文件登记完毕（自检一致，无遗漏）：

| 共享文件 | 登记内容 | 归口 |
| --- | --- | --- |
| `services/multisim/BUILD.gn` | `runtime_codec` source_set 加 `plmn_tlv_codec.{h,cpp}` | P6.2-T01 |
| `sim_target_sources.gni` | `sim_target_core_sources` 加 `plmn_tlv_codec.cpp` | P6.2-T01 |
| `test/cases/sources.gni` | `sim_target_case_sources` 加 `p2_4_t02_test.cpp` | P6.2-T01 |
| `check_structure.py` | `SOURCE_GROUPS.runtime_codec` + `AUTHORIZED_NEW_FILES` 加 plmn_tlv_codec | P6.2-T01 |
| `check_directory_migration.py` | 授权新增文件集合加 `plmn_tlv_codec.{h,cpp}` | P6.2-T01 |

**migration 台账（待 P6.2-T01）**：`check_migration` / `check_directory_migration` 的 `AF2 M9 WP-05 ... BUILD.gn` 报错为 **pre-existing drift**——`runtime_codec` source_set 由 P2.4-T01 引入（未提交），本卡在其上追加 `plmn_tlv_codec`，使 BUILD.gn 偏离 `af2_m9_wp05` 历史 hash。需 P6.2-T01 在 `source_evolution` 台账登记该演进（非本卡代码缺陷，本卡不自行改台账）。

### 2. P7.3 Scenario/Oracle 边界（结论：无需 Both）

本卡为纯解析：`DecodePlmn`（纯函数）与 `SimTlvCursor`（无状态游标）均不写库、不发卡命令、不通知，Target 逐字节复现 Legacy。字节级 Oracle 已在 T2 固定、并由精确测试 `MigrationP24T02.*` 直接断言，**不存在 Legacy/Target 双后端行为差异需要 Oracle 对照**，故：

- 无需 Both 双后端 Scenario；`config/backend_capabilities.json` 无需登记本卡场景。
- 无需共同 Scenario 注册（P7.3 无本卡待办）。

### 3. 剩余

- **T4 独立审查**：待交独立审查人（本卡当前交付到 T3）。
- 产品门禁「原生编译/平台差异」NOT_RUN（无产品树/真机）；Host 结论不代表产品 PASS。
