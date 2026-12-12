# 第三方声明

## Firebird

`qml/NRemote/UI/` 中的虚拟键盘改自 [Firebird](https://github.com/nspire-emus/firebird/tree/f75e590fd43365654ea2bbe6683f15b54e57abfb) 的 `qml/Keypad.qml`、`NButton.qml`、`NBigButton.qml`、`NNumButton.qml`、`NAlphaButton.qml`、`NDualButton.qml` 和 `Touchpad.qml`。版权归 Fabian Vogt、Adrien Bertrand 等 Firebird 贡献者所有。原文件未逐一列出作者，本项目在文件头和此处注明来源。

Firebird 的 README 授予 GPLv3 许可。上述改编文件和 nRemote II 均按 GPL-3.0-only 发布，许可全文见 [LICENSE](LICENSE)。

移植到 Qt 6 时保留了键盘比例和第二功能标记，用文字符号替换了图标，未包含 KDE 图标。按键和触摸板改用独立键码和按下、松开信号，按键状态由电脑端控制。移植时也调整了键盘焦点、辅助功能和取消输入的处理，去掉了模拟器的依赖和启动逻辑。

C++ 输入控制器和 `ScreenView` 由本项目编写，参考了 Firebird 的 `keymap.h`、`qtkeypadbridge.cpp` 和屏幕显示代码。

## Qt

Qt 的版权归 The Qt Company Ltd. 及其他贡献者所有。Windows 版动态链接 Qt 6.8.3 的开源模块。再发布时请保留随包提供的 SPDX 署名文件和 `licenses/Qt` 中的许可原文。

源码：[qtbase](https://github.com/qt/qtbase/tree/v6.8.3)、[qtdeclarative](https://github.com/qt/qtdeclarative/tree/v6.8.3)。另见 [Qt 许可说明](https://www.qt.io/licensing/)。

## libnspire

Windows 版的 NNSE 和 NavNet 封包、握手及校验和代码改自 Daniel Tang 等人编写的 [libnspire-sys 0.3.4](https://docs.rs/crate/libnspire-sys/0.3.4/source/libnspire/src/)。原代码采用 GPL-3.0-or-later，本项目选用 GPLv3。

改编版用 Qt 读写字节，为每个连接单独保存状态，按描述符选择端点，支持 WinUSB 超时和取消。等待确认时收到的数据会暂存起来。连接时沿用设备的 USB 配置，省去了原来的 USB 复位和配置步骤。

## Ndless SDK 和 NspireAI

计算器端的 Agent 使用 [Ndless SDK](https://github.com/ndless-nspire/Ndless/tree/37d61aa22762171ffc9b0abf2565f13d09aec70f)。SDK 的头文件和启动文件属于公有领域。libndls、libsyscalls 和 Zehn 加载器中的 Ndless 代码按 MPL-1.1 提供，另有声明的文件沿用各自的许可。对话框代码的作者包括 Olivier ARMAND 和 Delta。

`device/sdk_9484d8d.h` 中的四组数据来自 [Ndless 的 libndls](https://github.com/ndless-nspire/Ndless/tree/9484d8da7c7a4dde9766138c2e42e1d1e3acfcd4/ndless-sdk/libndls)。2026 年 12 月 12 日，nRemote II 将 `isKeyPressed.c`、`sleep.c`、`touchpad.c` 和 `lcd_blit.cpp` 中四个函数的编译结果列为常量，用于识别程序所用的 SDK。原作者包括 Ndless 贡献者、Olivier ARMAND、Goplat 和 Fabian Vogt。这四个源文件在上述两个 SDK 版本中相同。

**获取源码：** [Nightly](https://github.com/Ziyang-Bai/nRemoteII/releases/tag/nightly) 末尾的链接指向该版本的源码。Agent 位于 `device/` 和 `shared/`，采用 MPL-1.1 的 Ndless 源码见上面的 SDK 链接。Agent 使用的 [zlib 1.2.11](https://github.com/madler/zlib/tree/cacf7f1d4e3d44d871b605da3b647f07d718623f) 由 Jean-loup Gailly 和 Mark Adler 编写。

Windows 压缩包的 `licenses/agent` 目录收录了 MPL-1.1 原文、Newlib 版权声明和 GCC 运行库例外条款。

计算器端的通信和回调处理参考了 [NspireAI](https://github.com/TypeThe0ry/NspireAI/tree/9b73b4a318fd2eda516bd735132e21ddf6b6ffee) 的研究记录，未包含其应用代码、素材或私有系统地址。

## Agent 的 Ndless 附加许可

以下许可只适用于 `device/` 和 `shared/` 中标明此项许可的 nRemote II 代码。Windows 客户端仍采用 GPL-3.0-only，Ndless 的代码保留原许可。

**Additional permission under GNU GPL version 3 section 7**

For the nRemote II code in `device/` and `shared/` that refers to this permission, if you modify that code, or any covered work based on it, by linking or combining it with the Ndless SDK (or a modified version of that SDK), including its loader and routines covered by the Mozilla Public License version 1.1, the licensors of that nRemote II code grant you additional permission to convey the resulting work. Corresponding Source for a non-source form of such a combination shall include the source code for the parts of the Ndless SDK used as well as that of the covered work.

## TI NavNet

TI NavNet 使用用户已安装的 TI 学生软件及其 Java 运行环境。这些组件归 TI 所有，使用时须遵守 TI 的许可条款。安装包中只附本项目编写的桥接程序。

## nRemote 和 N-Link

设备查找、屏幕读取和按键发送参考了 [nRemote](https://github.com/adriweb/nRemote)（WTFPL）。libnspire 的版本取自 [N-Link](https://github.com/lights0123/n-link/tree/0472908ef4961e7eec92cc0b97376420a71e5bc7) 的依赖记录。
