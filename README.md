<div align="center">

# D-Glass OriginGF9

**Panasonic LUMIX DC-GF9　/　胶卷架 · LUT 直出 · Film Library**

[**安装器 v1.0.12**](https://github.com/starcapeJio/D-Glass-OriginGF9/releases/tag/v1.0.12)　·　[固件源码](firmware/)　·　[Windows 管理器](manager/)　·　[实机记录](#实机记录)　·　[开发与测试](#开发与测试)

<img src="media/fuji.jpg" width="760" alt="手持 GF9 实拍，胶卷架正在浏览 FUJI 分类">

*GF9 实拍 · FUJI 分类，当前选中 CC*

</div>

> **安装前请读**　仅适用于 Panasonic DC-GF9。Windows [v1.0.12 发布页](https://github.com/starcapeJio/D-Glass-OriginGF9/releases/tag/v1.0.12)提供安装器、手册、校验值和离线界面仿真。安装器会写入 key、loader6 等底层组件，**该版本尚未在真实 GF9 上复测**。请先读发布说明和手册。安装器源码不在本仓库中。

## 选一卷，按下 SET

长按 **MENU/SET** 打开胶卷架。左右选卷，Fn1 切分类，Fn3 收藏。上键切换原始配方与 C1、C2、C3，下键直接编辑当前预设。选好按一次 SET，胶卷落入卡槽，画面随即回到取景。

<p align="center"><img src="media/load.gif" width="720" alt="ARM 仿真，装载 5207E 后回到企鹅与圣诞树的取景画面"></p>

| 胶卷架 · 选卷 | DISP · 取景侧栏 |
| --- | --- |
| ![五卷轮转与色卡](media/shelf.png) | ![半透明选卷列表](media/list.png) |
| **影调 · 观察暗部和高光** | **混色 · 调整两卷的比例** |
| ![影调参数](media/tone.png) | ![混色菜单](media/mix.png) |

以上界面与动画来自 ARM 仿真，取景背景使用同一张照片。实际色彩和播放速度以相机为准。

## 设计理念

**挑胶卷时，给胶卷整块屏幕。调色时，把屏幕还给照片。**

胶卷架把当前这一卷放在中间，两侧留出前后几卷。色卡、适用场景和预设围着罐体排布，方向提示贴在对应区域的边缘。认包装、看颜色、选配方，在同一页就能完成。

拍摄时按 **DISP**，列表收在左侧，转动滚轮调整强度。半透明渐变保留画面里的明暗关系，橙黄色只用来标记选择和操作位置。Q.MENU 退一级，半按快门回到拍摄。装载动画只在确认时播放，浏览时不用等。

## 实机记录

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
