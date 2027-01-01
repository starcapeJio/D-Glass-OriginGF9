<div align="center">

<img src="media/cover.svg" width="100%" alt="D-Glass OriginGF9 · Film Library / LUT">

**D-Glass OriginGF9　/　松下 DC-GF9 胶卷架与 LUT 直出**

[**安装器 v1.0.12**](https://github.com/starcapeJio/D-Glass-OriginGF9/releases/tag/v1.0.12)　·　[固件源码](firmware/)　·　[Windows 管理器](manager/)　·　[实机记录](#实机记录)　·　[开发与测试](#开发与测试)

</div>

> **安装前请读**　仅适用于 Panasonic DC-GF9。Windows [v1.0.12 发布页](https://github.com/starcapeJio/D-Glass-OriginGF9/releases/tag/v1.0.12)提供安装器、手册、校验值和离线界面仿真。安装器会写入 key、loader6 等底层组件，**该版本尚未在真实 GF9 上复测**。请先读发布说明和手册。安装器源码不在本仓库中。

## 三种拍法

**可以直接按快门，可以在侧边栏里慢慢调，也可以挑好一卷，郑重地按下 SET。**

### 01　直接按快门

**选中 LUT，颜色就已经生效。** 碰到想抓拍的瞬间，直接按快门。菜单随即让开，当前效果继续保留，无需先按 SET，也不用等动画。SET 用来保存设置，方便下次开机沿用。

<p align="center"><img src="media/quick.png" width="640" alt="极简预览中的 FUJI CC"></p>

### 02　边看边调

长按 **DISP** 调出侧边栏。换一支 LUT，转动滚轮调强度，看着肤色、阴影和窗外的高光一点点变化。想再细调，可以切到影调、调色或混色，满意后按 **SET** 保存。

列表贴在左边，底色向画面渐隐，只用一抹橙黄标出当前选项。调色时，屏幕上最值得看的还是眼前这张照片。

| 取景侧栏 | 影调 | 混色 |
| --- | --- | --- |
| ![半透明选卷列表](media/list.png) | ![影调参数](media/tone.png) | ![混色菜单](media/mix.png) |

### 03　郑重地按下 SET

有时候，出门前就想好了今天要拍什么颜色。长按 **MENU/SET** 打开胶卷架，左右翻一翻，凭熟悉的包装找到那一卷。中间是罐体，下方是色卡和适合的场景。按上键切换原始配方与 C1、C2、C3，按下键编辑当前预设。

<p align="center"><img src="media/shelf.png" width="720" alt="胶卷架、色卡与预设"></p>

按下 **SET**，保存选择。胶卷落入卡槽，画面回到取景。我们把这段小小的仪式留给了选卷的这一刻。

<p align="center"><img src="media/load.gif" width="720" alt="ARM 仿真，装载 5207E 后回到取景"></p>

### 给同一卷留三套配方

比如同一卷黑白，街拍时想保留硬朗的阴影，拍人时又想让反差柔和一点。每卷都有自己的 **C1 / C2 / C3**，原始配方也随时可以切回来。

| ① ↑ 切换预设，选中 C2 | ② ↓ 编辑 C2，当前胶卷移到中央 |
| --- | --- |
| ![ACROS 选中 C2](media/back.png) | ![单罐转场](media/mid.png) |
| **③ 看着取景调色，Fn1 切换影调** | **④ Fn3 选保存位置，SET 确认** |
| ![预设调色界面](media/adjust.png) | ![保存到 C2](media/save.png) |

按 **Q.MENU** 返回胶卷架，仍停在刚才那一卷。灰底图展示仿真器中的菜单图层。

*以上界面与动画来自 ARM 仿真，实际色彩和播放速度以相机为准。*

## 实机记录

<img src="media/fuji.jpg" width="760" alt="手持 GF9 实拍，胶卷架正在浏览 FUJI 分类">

*GF9 实拍 · FUJI 分类，当前选中 CC*

| 黑银机身 · GR 胶卷架 | 橙色机身 · Leica CINE 取景侧栏 |
| --- | --- |
| ![GF9 实机选中 Cinema Yellow L](media/gr.jpg) | ![橙色 GF9 拍摄玩偶，显示侧栏与强度](media/orange.jpg) |

实拍记录了已有版本在 GF9 上运行的胶卷架与侧栏。照片不代表 v1.0.12 安装器或公开源码重编译版已完成真机验证。

## Film Library · 自己做一卷

<p align="center"><img src="media/custom.png" width="720" alt="管理器生成的五款自定义罐体，中心为 Amber 400"></p>

[下载项目源码](https://github.com/starcapeJio/D-Glass-OriginGF9/archive/refs/heads/main.zip) · [管理器启动与导出说明](manager/README.md)

从空库开始，导入自己的 .cube，给它取名、选罐体颜色，再双击加入相机清单。管理器会生成罐体、色卡、场景建议和动画，最多管理 64 卷。示意图使用程序生成的测试数据，仓库不提供第三方 LUT 或照片中的胶卷包。

## 开发与测试

只适用于 **DC-GF9**。这是非官方项目。LDR 依赖已有的兼容启动环境，不能当作整机升级包使用。

| 目录 | 内容 | 许可 |
| --- | --- | --- |
| [firmware](firmware/README.md) | RC3.1 LDR、ARM 仿真、字形生成与构建 | [AGPLv3](firmware/LICENSE) |
| [manager](manager/README.md) | Windows 胶卷库、照片预览、资源导出 | [AGPLv3](manager/LICENSE) |
| [函数列表与地址映射](analysis/function-maps/README.md) | GF10 → GF9 函数对照、GF9 必需地址与运行时映射，仅含分析元数据 | [MIT](analysis/function-maps/LICENSE) |
| [根目录工具](DEVELOPMENT.md) | 独立 C99 解码器和离线校验 | [MIT](LICENSE) |

图片与动画用于项目展示，代码许可不涵盖这些素材。请勿上传原厂固件、解密分区、RAM 转储、私人项目文件或第三方 LUT。

## 致谢

感谢 **ZPITT** 的 GF10 项目、[NOVA](https://github.com/xwx-maker/nova) GX85 与 GX9、[GX9 NOVA Lab](https://github.com/FuchaZ/gx9-nova-lab)，以及分享作品的 LUT 作者和提供实机反馈的朋友。ChatGPT、Codex 和 DSH 参与了开发与测试。
