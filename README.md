# nRemote II

[![Build](https://github.com/Ziyang-Bai/nRemoteII/actions/workflows/build.yml/badge.svg)](https://github.com/Ziyang-Bai/nRemoteII/actions/workflows/build.yml)

TI-Nspire CX II / CX II CAS 的 Windows 遥控软件，基于 Qt 6 和 Ndless SDK 构建。

## 使用

从 [Release](https://github.com/Ziyang-Bai/nRemoteII/releases) 下载 `nRemoteII-win64.zip` 和 `nremoteii_agent.tns`。
退出 TI 学生软件，用 USB 线连接计算器，解压后运行 `bin/nRemoteII.exe`。

用“文件管理”将 `nremoteii_agent.tns` 传入已安装 [Ndless](https://ndless.me/) 的计算器，关闭文件管理窗口。
在计算器上打开 Agent，选择 **OS only**，然后在电脑上点击“连接”。只传文件无需安装 Ndless 和 Agent。

遥控 Ndless 程序时，在 Agent 中选择 **Remote → Browse**，用 Tab 选择程序，按 Enter 打开。
断开连接后 Agent 仍在运行，再次打开 Agent 选择 **Stop** 即可停止。请只连接可信的电脑。

## 特性

- 实时显示计算器画面，支持整数缩放、平滑显示和全屏。
- 支持电脑键盘、虚拟键盘和触摸板，系统版本为 6.4 时可用鼠标点击和拖动。
- 支持上传、下载、重命名、删除文件和新建目录。
- 支持遥控部分 Ndless 程序。
- 支持[命令行](docs/ADVANCED.md)截图、按键、启动程序和传送文件。

## 按键

| 按键 | 功能 |
| --- | --- |
| F1 / F2 / F3 | Scratchpad / Doc / Menu |
| Home | 计算器主页 |
| Enter / Alt+Enter | Enter / Return |
| Tab / Shift+Tab | 选择下一个 / 上一个虚拟按键 |
| 右击 Ctrl 或 Shift | 锁定或松开修饰键 |
| F11 | 切换全屏 |
| Ctrl+Home | 计算器关机 |

## 构建

Windows 端需要 Visual Studio 2022、CMake 3.24 或更高版本和 Qt 6.8.3。

```powershell
$env:QT_ROOT = "$HOME/Qt/6.8.3/msvc2022_64"
cmake --preset msvc2022
cmake --build --preset release
ctest --preset release
```

[计算器端](device/README.md)需要 WSL/Linux、Ndless SDK 和 GNU Make。

```sh
make -C device
```

生成文件为 `build/device/nremoteii_agent.tns`。Windows 打包和 TI NavNet 的编译方法见[构建说明](docs/ADVANCED.md#自行编译)。

## 许可证

[GNU GPL v3.0](LICENSE) · [Agent 附加许可和第三方声明](THIRD_PARTY_NOTICES.md)
