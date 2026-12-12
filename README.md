# nRemote II

nRemote II 是一款在 Windows 10 和 11 上遥控 TI-Nspire CX II 和 CX II CAS 的软件。用 USB 线将计算器接到电脑上，就可以在电脑上看到计算器的画面，用键盘和鼠标操作这台计算器。

在 GitHub 的 Releases 中打开 **Nightly**，下载并解压 `nRemoteII-win64.zip`。要遥控计算器，还需下载 `nremoteii_agent.tns`。

## 传送文件

退出 TI 学生软件，打开 `bin/nRemoteII.exe`，点击“文件管理”，就可以在电脑和计算器之间传送文件。这个功能用的是计算器自带的文档服务，单独传文件无需安装 [Ndless](https://ndless.me/)。

Nightly 版直接使用 USB。若自行编译时加入了 TI NavNet，也可以在“连接设置”中选择“TI NavNet”，沿用 TI 学生软件的连接。

## 遥控计算器

遥控需要用到一个在计算器上运行的小程序，叫做 Agent。装好 Ndless 后，用“文件管理”把 `nremoteii_agent.tns` 传到计算器上，关掉文件管理窗口。

在计算器上打开这个文件，选 **OS only** 返回系统。此时在电脑上点击“连接”，就能看到计算器的画面。除了用电脑键盘和窗口右侧的虚拟键盘输入，在 6.4 版系统上还可以直接用鼠标点击、拖动。按 `F11` 可以切换全屏。

点击“断开”后，Agent 仍在运行，下次直接连接即可。要停止或更换 Agent，先断开连接，再在计算器上打开原来的文件，选 **Stop**。请只连接可信的电脑。

## 运行 Ndless 程序

有些 Ndless 程序会直接读键盘、往屏幕上画图。这时，即使能遥控计算器的系统，打开程序后画面也可能停住。

可以先保存文档，打开 Agent，选 **Remote → Browse**，用 `Tab` 选中程序，按 `Enter` 打开。这种方法只适用于部分程序，遇到画面停住的情况，请用计算器上的按键退出。

[快捷键、命令行和编译方法](docs/ADVANCED.md) · [计算器端程序](device/README.md) · [GPL-3.0-only](LICENSE) · [Agent 附加许可和第三方声明](THIRD_PARTY_NOTICES.md)
