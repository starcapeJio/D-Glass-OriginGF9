# D-Glass OriginGF9

Panasonic LUMIX DC-GF9 · 胶卷架与 LUT 直出项目

**[进入 LDR 固件源码与构建说明](firmware/README.md)** · [AGPLv3](firmware/LICENSE) · 包含 ARM 仿真与本地字形生成工具。

## 安装器 Release

**[GF9 D-Glass 完整安装器 v1.0.12](https://github.com/starcapeJio/D-Glass-OriginGF9/releases/tag/v1.0.12)**：Windows 完整安装器（发布 zip 内含 EXE、手册与校验值；另附离线界面仿真）。**安装器源码不在本仓库中。** 安装器会写入 key / loader6 等底层组件；1.0.12 未在真实 GF9 上复测，操作前请阅读发布说明与用户手册。

## 函数列表与地址映射

[analysis/function-maps](analysis/function-maps/README.md)：GF10 → GF9 函数对照、GF9 必需地址与运行时映射。**仅公开函数 / 符号 / 地址等分析元数据；不含固件明文字节、原厂固件、解密分区、RAM 转储或密钥。**

根目录是可单独使用的组件。当前提供可移植的 C99 胶卷架解码器、卷位计算和离线资源校验工具，按 RC3.1 资源格式独立编写。它不能单独编译成完整 LDR 或用于刷机。

## 快速测试

无需相机、SD 卡或原厂固件。用 CMake 和 C99 编译器运行合成数据测试。

    cmake -S . -B build
    cmake --build build
    ctest --test-dir build -C Debug --output-on-failure

也可直接编译。

    cc -std=c99 -Wall -Wextra test_shelf.c -o test_shelf
    ./test_shelf

## 接入固件

包含 dg_shelf.h 即可。dg_position 接收筛选后的总数、从 0 开始的当前位置及 -2 到 +2 的相对位置。返回 -1 时该位置不绘制。原厂模式计入列表时最多 65 项。

dg_init 接收已验证的图块数据区，跳过文件头后传入。dg_pixels 支持按行或按条带增量解码，跨行保留游程。调用方持有源缓冲区，返回 0 时丢弃未完成的画面。解码器不分配堆内存，也不访问硬件。

| 图块 | 数据区字节数 | 画面尺寸 |
| --- | ---: | --- |
| R 主图 | 39936 | 720 × 432，顶部 48 行由界面单独绘制 |
| T 近侧 | 8192 | 112 × 192 |
| T 远侧 | 6400 | 112 × 192，紧接近侧数据 |

每段以 64 个小端 32 位颜色开始。控制字节低 6 位为颜色索引，高 2 位分别表示重复 1、2、3 次或取下一字节作为非零长度。

## 离线检查与安装器接口

Python 3.10+，无需第三方依赖。传入本地解压目录，其中应有 GF9LUTS.BIN 和 G9F/。

    python verify_library.py /path/to/library

只读检查库长度、R/T 图块数量要求、编号、库绑定及图块 CRC。通过返回 0，异常返回非零。此检查不覆盖动画、预设、固件真实性或设备兼容性。安装器可在独立的 installer/ 目录接入此命令；当前未包含安装器源码，安装器成品见上方的 Release。

test_shelf 也可接收多个 R/T 文件路径进行实际解码。本地验证覆盖 25 卷和 64 卷库，共 182 个图块文件。测试数据不随仓库分发。

## 边界与致谢

仅适用于 GF9 项目的资源格式。未包含 Panasonic 原厂固件、解密分区、RAM 转储、原厂加载器、第三方字库或 LUT 素材。请勿在 Issue 或 PR 中上传这些文件。

感谢 ZPITT 的 GF10 项目、Nova GX85 和 GX9 项目，以及各位 LUT 作者。根目录与 analysis/ 的 MIT 许可仅覆盖独立实现与分析资料。firmware/、manager/ 目录分别采用 AGPLv3，详见其来源说明。
