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

Agent 使用 [Ndless SDK](https://github.com/ndless-nspire/Ndless/tree/37d61aa22762171ffc9b0abf2565f13d09aec70f)。头文件属于公有领域，链接进程序的代码保留各自的许可。其中系统对话框代码采用 MPL-1.1，版权归 Olivier ARMAND 及其他贡献者所有。Agent 目前用于本地试验，发布同时含有 GPLv3 和 MPL-1.1 代码的二进制文件前，须另行核查许可。

计算器端的通信和回调处理参考了 [NspireAI](https://github.com/TypeThe0ry/NspireAI/tree/9b73b4a318fd2eda516bd735132e21ddf6b6ffee) 的研究记录，未包含其应用代码、素材或私有系统地址。

## TI NavNet

TI NavNet 使用用户已安装的 TI 学生软件及其 Java 运行环境。这些组件归 TI 所有，使用时须遵守 TI 的许可条款。安装包中只附本项目编写的桥接程序。

## nRemote 和 N-Link

设备查找、屏幕读取和按键发送参考了 [nRemote](https://github.com/adriweb/nRemote)（WTFPL）。libnspire 的版本取自 [N-Link](https://github.com/lights0123/n-link/tree/0472908ef4961e7eec92cc0b97376420a71e5bc7) 的依赖记录。
