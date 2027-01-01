# GF9 函数列表与地址映射

本目录随 D-Glass-OriginGF9 仓库发布，收录 Panasonic **DC-GF9**（MC171，官方 v1.2）与 GF10 参考工程之间的符号地址对照和函数级映射，供互操作研究、移植与二次开发参考。

> **只含元数据。** 本目录仅包含纯文本的符号名、地址、偏移、匹配关系、置信度与说明，**不包含任何固件明文字节、原厂固件、解密分区、内存转储、可运行机器码 / hexdump、引导 / 恢复 / 更新包、密钥或令牌，也不包含第三方 LUT / 字库素材**，亦不提供刷机或安装步骤。这里不是刷机包或安装器。请勿在 Issue / PR 中上传上述受限制文件。

## 文件

| 文件 | 内容 | 规模 |
| --- | --- | ---: |
| [`GF10_GF9_ADDRESS_MAP.csv`](GF10_GF9_ADDRESS_MAP.csv) | 符号地址总表：函数、关键点位、全局数据、常量、RAM / flash 位置符号（UTF-8 with BOM） | 105 行 |
| [`function_map_program.csv`](function_map_program.csv) | `03_program` 分区函数级映射 | 12,376 对（10,930 唯一匹配 + 1,446 顺序候选） |
| [`function_map_postboot1.csv`](function_map_postboot1.csv) | `05_postboot1` 分区函数级映射 | 4,174 对（3,977 + 197） |
| [`function_map_postboot2.csv`](function_map_postboot2.csv) | `06_postboot2` 分区函数级映射 | 2,166 对（2,133 + 33） |
| [`function_map_postboot5.csv`](function_map_postboot5.csv) | `09_postboot5` 分区函数级映射 | 3,747 对（3,588 + 159） |
| [`function_maps_summary.json`](function_maps_summary.json) | 函数映射数量统计 | — |
| [`LICENSE`](LICENSE) | 本目录采用的 MIT 许可 | — |

CSV 为 UTF-8；地址总表带 BOM，可直接用 Excel 打开。

## 版本与基线（重要）

**本表混合了两个 GF9 版本，阅读时请先看这一节。**

- **静态列**（GF10 值、GF9 文件偏移、GF9 链接别名）以及 4 份函数映射表来自 **GF9 官方 v1.2** 明文与 GF10 参考工程的离线分析。
- `GF10_GF9_ADDRESS_MAP.csv` 中原来的 `gf9_runtime_low_alias`、`gf9_runtime_va`、`gf9_call_pointer` 三列来自早期 **v1.1 服务模式内存**的核验，**不是 v1.2 运行时地址**。为避免误用，本公开版已把这三列重命名为：
  - `gf9_v11_runtime_low_alias`
  - `gf9_v11_runtime_va`
  - `gf9_v11_call_pointer`

  它们只应作为 **v1.1 历史基线**参考；`evidence` / `notes` 中提到的 “runtime / RAM” 也可能沿用当时的混合口径。**本次公开版没有把这三列重新计算为 v1.2 值。**
- 对 **v1.2 的代码与关键点位**，可使用 `gf9_linked_alias`：`03_program` 为 `file + 0x20000`，`postboot1` 为 `file + 0x920000`。后续分析已确认 v1.2 的 `program` 采用平坦映射，因此这部分位置的 **v1.2 运行时低别名 = `gf9_linked_alias`**。
  - 示例：`LUT_HOOK_SITE` 的旧 v1.1 运行时值为 `0x2E179E`，v1.2 运行时低别名为 `0x2E1802`（等于表中 `gf9_linked_alias`）。
  - 全局数据与绝对地址字面量在 v1.2 另有漂移，`gf9_linked_alias` **不能直接当作全局数据地址**；需单独实测确认。
- 早期“`program` 分段映射”的结论来自 v1.1 与 v1.2 混用，已被后续“v1.2 平坦映射”的结论取代；本公开版保留旧列并改名，仅作历史证据，不应用作 v1.2 地址表。
- `confidence` 的评级反映原始混合基线下的分析，不等于 v1.2 已复核完成。

## 地址总表列说明

`GF10_GF9_ADDRESS_MAP.csv` 的主要列：

- `symbol` / `category`：符号名与类别（`required_function`、`key_site`、`global_data`、`new_ram_flash_position`、`memory_map_constant`、`structure_offset_or_constant`、`optional_function`、`include_guard` 等）。
- `used_by_m4_or_stub`：是否被原 GF10 M4 方案或引导桩引用（`yes` / `no`）。
- `gf10_macro_value` / `gf10_file_offset` / `gf10_ram_runtime_low_alias`：GF10 参考工程的宏值、文件偏移与 RAM 低别名。`gf10_macro_value` 很多是 linked alias，不等于实际加载地址。
- `gf9_file_offset`：GF9 v1.2 明文文件偏移（`program` / `postboot1`）。
- `gf9_linked_alias`：静态链接视图（`program`：`file + 0x20000`；`postboot1`：`file + 0x920000`）。对 v1.2 的代码 / 关键点位等于运行时低别名；不适用于全局数据。
- `gf9_v11_runtime_low_alias` / `gf9_v11_runtime_va` / `gf9_v11_call_pointer`：**v1.1 服务模式内存**的运行时低别名、VA 与调用指针（Thumb 为入口 `| 1`；ARM 不加 1）。**v1.2 请勿直接使用**，请改用文件偏移 / `gf9_linked_alias` 或自行实测。
- `gf9_mode`：ARM / Thumb。
- `confidence`：`confirmed`（文件 + RAM 直接核对）/ `high`（强证据或 RAM 实测）/ `medium`（推导候选）/ `pending`（未定位）/ `n/a`（非地址）。
- `evidence` / `notes`：文字依据、备注与更正。为严格满足“不含固件字节”，本公开版已把其中出现的短指令 / 数据字节序列替换为 `[指令数据字节已略]`，并把 `ram.bin` 字样改为“GF9 运行时内存”；原始分析日志与证据报告不在本目录中。

## 函数映射表列说明

4 份 `function_map_*.csv` 的列：

`gf10_file, gf9_file, gf10_linked_alias, gf9_linked_alias, delta_file, method`

- `gf10_file` / `gf9_file`：各自分区内的文件偏移（`program` 或对应 postboot 分区）。
- `gf10_linked_alias` / `gf9_linked_alias`：链接视图别名，**不是运行时地址**；v1.2 代码/点位的运行时换算请参考上文。
- `delta_file`：文件偏移差，**不是运行时地址差**。
- `method`：
  - `k16-unique` / `k64-unique` / `k128-unique`：按符号化指令前缀唯一匹配，置信较高，可视为函数入口级对应，但仍建议抽样复核。
  - `order-eq(sim=…, pref=…)`：按函数顺序与相似度补出的**候选**；部分 `sim` 很低（最低为 `0.0`），**不得当作 confirmed**。需要只保留唯一匹配时，可过滤 `method` 中不含 `order-eq` 的行。
- 已知 `function_map_program.csv` 中有 1 个 GF9 目标重复（`0x1ee83e` 同时被一条 `order-eq` 与一条 `k16-unique` 命中），再次说明应过滤候选。
- 函数映射只对齐被 `BL` 调用且入口为 `push` / `push.w` 特征的函数，不保证覆盖全部函数；函数入口级匹配也不代表函数体逐指令相同或行为等价。关键函数上线前仍需逐指令复核。本目录不含函数字节、反汇编正文或调用图数据。

## 来源、日期与公开版处理

- 对应分析日期：**2026-12-28**；目标为 GF9（MC171 / 官方 v1.2），对照基线为 GF10 参考工程。
- 原始分析同时使用了当时可得的 GF9 运行内存样本；如“版本与基线”所述，运行时列来自早期 v1.1，后续 2026-12-29 的更正确认了 v1.2 平坦映射与部分站点/全局地址漂移。本目录保留原始映射数据供追溯，并在公开版显式改名、加注版本警告。
- 为公开版做的清理：将 3 个运行时列改名为 `gf9_v11_*`；移除 `evidence` / `notes` 中 23 处短指令 / 数据字节序列（替换为占位符）；去掉 `ram.bin` 文件名；只保留去重后的 1 份地址表与 4 份函数表，不收录完整报告、脚本、运行时/RAM 布局、hook 操作说明或任何固件/内存输入。
- 本次开源**未重新进行设备侧验证**，也未新增任何原厂固件或内存转储。数据按“原样”提供，可能有错漏或版本不适用。

## 许可与免责声明

- 本目录资料采用 **MIT License**，见 [`LICENSE`](LICENSE)。与仓库根目录、`firmware/`、`manager/` 的既有许可互不改变。
- 资料按“现状”提供，不附带任何明示或默示担保；因使用地址或映射信息造成的任何直接或间接损失由使用者自行承担。
- 本项目与 Panasonic 无关联；Panasonic、LUMIX 等名称与标识归其各自权利人所有。
- 仅供互操作研究、教学与合法的二次开发；使用者应自行确认其行为符合当地法律与所持设备/固件的授权条件，并自行承担风险。请勿用于规避技术保护措施、侵犯知识产权或未经授权的设备修改。

## 相关链接

- [安装器 Releases](https://github.com/starcapeJio/D-Glass-OriginGF9/releases)（安装器二进制发布，不在本目录）
- [返回仓库主页](../../README.md)
