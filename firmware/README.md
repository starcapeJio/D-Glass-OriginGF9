# D-Glass OriginGF9 · LDR RC3.1 源码版

此目录为 DC-GF9 v1.2 项目的 SD 端 LDR 源码。包含 ARM/Thumb 入口、平台适配、LUT 合成与装载、按键、胶卷架、侧栏、预设和缓存。它依赖已有的兼容启动环境，不能作为整机升级文件使用。

## 来源及许可

本目录采用 GNU AGPL v3，全文见 [LICENSE](LICENSE)。上级目录独立解码器的 MIT 许可不适用于本目录。

- ZPITT 的 GF10 M4 项目提供了工作线程、平台层、按键、调色引擎及存储等基础代码。经作者许可发布本项目的 GF9 衍生版本。保留原有 ZPITT、GF10 符号及注释，旧注释中的机型与地址不可直接作为 GF9 依据。
- 感谢 [NOVA / xwx-maker](https://github.com/xwx-maker/nova) 和 [FuchaZ GX9 NOVA Lab](https://github.com/FuchaZ/gx9-nova-lab) 的界面、任务钩子及移植参考。许可参照 GX9 NOVA Lab v15.0.1 随附的 AGPL-3.0。感谢 Nova GX85 的交互设计启发。
- D-Glass OriginGF9 项目修改了 GF9 平台适配、侧栏、胶卷架、资源缓存与预设逻辑。2027-01-01 整理公开源码版，调整目录结构，改用本地字形与星标生成，移除未使用的桌面调色模拟代码。

## 离线构建

使用 Python 3.10+、Pillow 和 Zig 0.15.2。在本目录执行以下命令，字体路径替换为你有权使用的本地字体。拉丁字体可省略。字体会影响外观与体积，生成文件不入库。

    python -m pip install Pillow
    python fontgen.py path/to/cjk.ttf --latin path/to/latin.ttf
    python build.py --zig zig

生成 out/GF9LDR.BIN、ELF、符号表和 stats.json。检查 space 与实际布局。参考构建 46200 字节，栈边界前剩余 2432 字节。原有 RC3.1 使用不同字库，因此不保证二进制一致。源码树不包含原厂明文、完整刷机包、启动器、RAM、字体或 LUT 库。

## ARM 仿真

    python -m pip install unicorn
    python smoke.py path/to/extracted-library

传入未改动的默认资源目录，要求有 GF9LUTS.BIN 和 G9F 子目录，包含配套图块及初始预设。文件写入只发生在仿真内存中。测试选卷、13 帧转场、预设保存和重启恢复。不能据此推断真机时序、ISP 或存储卡行为。

## 源码导航

| 文件 | 功能 |
| --- | --- |
| main.c、keys.c | 任务、按键与菜单状态 |
| menu_ui.c、cache.inc、disp.c | 绘制、图块缓存和显示 |
| sdpack.c、journal.c | 资源、配置与运行状态 |
| lut_synth.c、lut_hook.c | 调色与 LUT 应用 |
| platform.c、ui_hook.c、tramp.S | 平台接口 |
| gf9_m1_map.h、m4_shared.h、gf10ldr.ld | 地址定义、共享结构及链接布局 |
