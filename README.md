<div align="center">

<img src="media/cover.svg" width="100%" alt="D-Glass OriginGF9 · Film Library / LUT">

<h3>松下 GF9 的胶卷架与实时 LUT 直出</h3>

<kbd>DC-GF9</kbd>　<kbd>源码 RC3.1</kbd>　<kbd>Film Library 2.0</kbd>

[**安装器与手册**](https://github.com/starcapeJio/D-Glass-OriginGF9/releases/tag/v1.0.12)　·　[三种拍法](#三种拍法)　·　[自定义预设](#自定义预设)　·　[胶卷管理器](#胶卷管理器)　·　[实机记录](#实机记录)　·　[开发与测试](#开发与测试)

</div>

---

长按 **DISP**，边取景边调色。长按 **MENU/SET**，在胶卷架上挑一卷。两处用的是同一套 LUT，选中就能看到效果。

> [!WARNING]
> **仅适用于 Panasonic DC-GF9。** [Windows 安装器 v1.0.12](https://github.com/starcapeJio/D-Glass-OriginGF9/releases/tag/v1.0.12) 会写入 key、loader6 等底层组件，尚未在真机上复测。请先阅读发布说明和手册，或先查看安装流程仿真。

## 界面一览

<table>
<tr>
<td width="33%" valign="top"><img src="media/shelf.png" width="100%" alt="胶卷架"><br><sub><b>胶卷架</b>　按分类选卷</sub></td>
<td width="33%" valign="top"><img src="media/list.png" width="100%" alt="取景侧栏"><br><sub><b>取景侧栏</b>　滚轮调强度</sub></td>
<td width="33%" valign="top"><img src="media/quick.png" width="100%" alt="极简预览"><br><sub><b>极简预览</b>　只留底栏</sub></td>
</tr>
<tr>
<td width="33%" valign="top"><img src="media/tone.png" width="100%" alt="影调"><br><sub><b>影调</b>　高光与阴影</sub></td>
<td width="33%" valign="top"><img src="media/adjust.png" width="100%" alt="调色"><br><sub><b>调色</b>　饱和度与色温</sub></td>
<td width="33%" valign="top"><img src="media/mix.png" width="100%" alt="混色"><br><sub><b>混色</b>　两卷的比例</sub></td>
</tr>
</table>

<sub>界面与动画来自 ARM 仿真。灰底图展示菜单图层，实际色彩与速度以相机为准。</sub>

## 三种拍法

### 01　直接按快门

试色时，想拍的表情突然出现了。**直接按快门，当前 LUT 依然生效。** 菜单会让开，无需先确认，也不用等动画。想让相机下次开机还记得这套设置，再用 SET 保存。

### 02　边看边调

长按 **DISP** 打开侧栏，转动滚轮调整强度。按 **Fn1** 切换影调、调色和混色，按回放键可收起列表，只在底部留一行信息。

侧栏靠左，底色从深到浅，橙黄色只标出手上正在调的那一项。你可以一直看着人脸上的光，决定这次调多少。

### 03　郑重地按下 SET

长按 **MENU/SET** 打开胶卷架。左右翻卷，**Fn1** 切分类，**Fn3** 收藏。熟悉的包装放在中央，色卡和场景提示排在下方。选好后按一次 **SET**，保存选择，胶卷落入卡槽，随即回到取景。

<p align="center"><img src="media/load.gif" width="720" alt="装载 5207E 后回到取景"><br><sub>5207E　/　从选卷到取景</sub></p>

## 自定义预设

同一卷黑白，拍街景时想保留硬朗的阴影，拍人时又想让反差柔和一点。每卷都能存 **C1、C2、C3** 三套配方，原始配方也随时可以切回来。

<table>
<tr>
<td width="50%" valign="top"><img src="media/back.png" width="100%" alt="01　↑ 切换"><br><sub><b>01　↑ 切换</b>　在胶卷架选中 C2</sub></td>
<td width="50%" valign="top"><img src="media/mid.png" width="100%" alt="02　↓ 编辑"><br><sub><b>02　↓ 编辑</b>　当前胶卷移到中央</sub></td>
</tr>
<tr>
<td width="50%" valign="top"><img src="media/adjust.png" width="100%" alt="03　实时调整"><br><sub><b>03　实时调整</b>　Fn1 切换调色与影调</sub></td>
<td width="50%" valign="top"><img src="media/save.png" width="100%" alt="04　保存"><br><sub><b>04　保存</b>　Fn3 选槽，SET 确认</sub></td>
</tr>
</table>

按 **Q.MENU** 从编辑页回到胶卷架，仍停在刚才那一卷。

## 胶卷管理器

<p align="center"><img src="media/custom.png" width="720" alt="管理器生成的五款自定义罐体，中心为 Amber 400"></p>

[下载项目源码](https://github.com/starcapeJio/D-Glass-OriginGF9/archive/refs/heads/main.zip) · [管理器启动与导出说明](manager/README.md)

从空库开始，导入自己的 .cube，给它取名、选罐体颜色，再双击加入相机清单。管理器会生成罐体、色卡、场景建议和动画，最多管理 64 卷。示意图使用程序生成的测试数据，仓库不提供第三方 LUT 或照片中的胶卷包。

## 实机记录

<img src="media/fuji.jpg" width="760" alt="手持 GF9 实拍，胶卷架正在浏览 FUJI 分类">

*GF9 实拍 · FUJI 分类，当前选中 CC*

| 黑银机身 · GR 胶卷架 | 橙色机身 · Leica CINE 取景侧栏 |
| --- | --- |
| ![GF9 实机选中 Cinema Yellow L](media/gr.jpg) | ![橙色 GF9 拍摄玩偶，显示侧栏与强度](media/orange.jpg) |

实拍记录了已有版本在 GF9 上运行的胶卷架与侧栏。照片不代表 v1.0.12 安装器或公开源码重编译版已完成真机验证。


## 常见问题

<details>
<summary><b>切换 LUT 必须播放装载动画吗？</b></summary>

不用。侧栏切换直接预览，按快门即可回到拍摄。想看装载动画，在胶卷架选好后按 SET。

</details>

<details>
<summary><b>为什么管理器打开后是空的？</b></summary>

开源版从空库启动。请导入自己有权使用的 .cube 文件。截图里的第三方 LUT 不随源码分发。

</details>

<details>
<summary><b>第一次使用该下载什么？</b></summary>

[发布页](https://github.com/starcapeJio/D-Glass-OriginGF9/releases/tag/v1.0.12)提供 Windows 安装器、手册、校验值及离线仿真。安装器源码不在本仓库中。安装器默认使用 OriginGF9 A4.1。单独的 LDR 包仅供已完成首次安装的用户更新。想先了解安装流程，可查看离线仿真。

</details>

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

感谢 **ZPITT** 的 GF10 项目、[NOVA GX85](https://github.com/frxncyyy/nova)、[NOVA GX9](https://github.com/xwx-maker/nova)、[GX9 NOVA Lab](https://github.com/FuchaZ/gx9-nova-lab)，以及分享作品的 LUT 作者和提供实机反馈的朋友。ChatGPT、Codex 和 DSH 参与了开发与测试。
