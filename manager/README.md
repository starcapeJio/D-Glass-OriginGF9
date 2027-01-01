# GF9 Film Library · 2.0 源码版

为 D-Glass RC2 / RC3 系列制作配套的 LUT 库和 G9F 胶卷架资源。Windows 10/11、64 位 Python 3.11 或 3.12，需安装 Tk、微软雅黑和 Georgia 字体。

![管理器压缩预览](../media/custom.png)

## 启动

在本目录执行以下命令。

    python -m pip install -r requirements.txt
    python Library.py

首次启动为空库。导入有权使用的 .cube、.gx3 或 GF9LUTS.BIN，双击左侧胶卷加入相机清单。右侧顺序决定导出顺序，最多 64 卷。名称、品牌、场景与罐体配色修改后点「应用修改」。选择照片可以对比处理前后，效果以相机为准。

保存的 .gf9lib 项目包含实际 LUT 数据。请勿把它或他人 LUT 提交到公共仓库。旧项目可以读取，原罐资源缺失时会重新生成罐体。

## 导出本地 ZIP

- 换库会重建 GF9LUTS.BIN、G9F 图块、动画和默认预设。先备份原有配置和预设。
- 仅外观会先核对现有库的内容及顺序，只输出 G9F 图块。保留原预设。
- 完整包仅在本地 data/GF9LDR.BIN 存在时显示。请自行确认该文件的来源和适用版本。程序只打包，不刷机、不自动写卡。

## 开发与测试

    python Library.py --test
    python test_manager.py

前者测试空库、加入清单和七种配色，后者生成临时测试数据，验证项目往返、图块解码、ZIP 导出和错序拒绝。不要以 -O 禁用校验。

本版以 NumPy 和 Pillow 在本地投影罐体，无需原版 DLL。可选 bridge.c 和 make_renderer.py 是旧版 GX9 渲染器适配层，需要另备兼容的 NOVA GX9 C 源码目录和 Zig。用 python make_renderer.py zig 路径 构建。只使用可信源码，生成的 data/GX9Render.dll 会在下次启动时加载。默认渲染与原版光影有差异。

## 来源与许可

本目录使用 GNU AGPL v3，见 [LICENSE](LICENSE)。基于 ZPITT 的 GF10 LUT 转换及封装代码，感谢 [NOVA](https://github.com/xwx-maker/nova) 和 [GX9 NOVA Lab](https://github.com/FuchaZ/gx9-nova-lab)。D-Glass 的管理器负责清单、压缩图块、预设与动画导出。开源版移除了第三方预装库、原罐图库和预编译组件，增加了内置渲染和空库测试。照片与演示图的使用许可不随代码授予。
