# nRemote II 的快捷键和命令行

## 键盘和鼠标

在电脑上点一下计算器画面或虚拟键盘，就可以用键盘输入。`F1`、`F2`、`F3` 分别对应 Scratchpad、Doc 和 Menu，`Enter` 和 `Alt + Enter` 分别对应 Enter 和 Return。**`Ctrl + Home` 会让计算器关机。**

在虚拟键盘上右击 Ctrl 或 Shift 可以锁住这个键，再点一次右键即可松开。拖动触摸板相当于按方向键，轻点一下相当于按下中心键。`Tab` 和 `Shift + Tab` 用来选择按钮，空格或回车按下按钮。要给计算器输入 Tab，可直接点虚拟键盘上的 Tab。

“更多”菜单里可以调整画面的大小、开启平滑显示、释放全部输入或查看诊断日志。切换到其他窗口或隐藏键盘时，程序也会自动松开按键。

## 用命令行传文件

先断开遥控，关闭文件管理窗口，在 `bin` 目录打开 PowerShell。下面三条命令分别列出计算器里的文档、上传文件和下载文件。使用 TI 学生软件连接时，把 `usb` 换成 `navnet`。

```powershell
.\nRemoteII-cli.exe --backend usb --files list /
.\nRemoteII-cli.exe --backend usb --files put C:\Docs\demo.tns /demo.tns
.\nRemoteII-cli.exe --backend usb --files get /demo.tns C:\Docs\copy.tns
```

`/` 是计算器的文档目录。上传和下载时请用新文件名。上传中断后，刷新目录检查文件是否完整。

`--files` 还可以接 `mkdir 目录`、`rename 原路径 新路径`、`rm 文件` 或 `rmdir 空目录`。删除会立即执行，请先核对路径。

## 用脚本遥控计算器

先在计算器上打开 [Agent](../device/README.md)，在电脑上断开其他连接。在 `bin` 目录运行：

```powershell
.\nRemoteII-cli.exe --headlessmode --backend usb
```

`--headlessmode` 可以简写为 `--headless`。程序输出 `ready` 后，就可以从标准输入逐行发送 UTF-8 编码的 JSON。每发一行就刷新输入，读回一行结果。例如，先截一张图，按一次下方向键，再把新画面保存到 `after.png`：

```jsonl
{"id":1,"cmd":"connect"}
{"id":2,"cmd":"screen"}
{"id":3,"cmd":"key","key":"Down"}
{"id":4,"cmd":"screen","waitMs":500,"path":"after.png"}
{"id":5,"cmd":"quit"}
```

看 `connect` 的 `ok` 值就知道是否连上了 Agent。回复会带回传入的 `id`，出错时看 `message`。`help`、`keys` 和 `status` 分别列出用法、键名和连接状态。

| 命令 | 用法 |
| --- | --- |
| `screen` | 返回 320 × 240 的 PNG（`pngBase64`）。指定 `path` 时另存为新文件。`waitMs` 指定等待画面变化的毫秒数，超时仍返回画面，`changed` 为 `false`。 |
| `key` | `key` 填键名，忽略大小写，数字也用字符串。`action` 默认为 `tap`，按住 100 毫秒，可用 `ms` 调整。组合键用 `down` 按住、`up` 松开。`Ctrl` 和 `Control` 通用。 |
| `pointer` | `x`、`y` 是以画面左上角为原点的像素坐标。`action` 可选 `move`（默认）、`click`、`down` 或 `up`，`click` 可指定 `ms`。 |
| `wait`、`release` | 前者等待 `ms` 毫秒，后者松开全部按键和鼠标。 |
| `disconnect`、`quit` | 都会释放输入并断开连接。前者可再次 `connect`，后者退出程序。关闭输入管道也会退出。 |

要启动 Ndless 程序，在计算器上选 **Remote**，等到出现 **Ready for PC launch**，再发送 `{"cmd":"launch","path":"/nKits/nTexts.tns"}`。用 `{"cmd":"launch"}` 查询 `launchState`：`closed` 表示启动窗口已关闭，`ready` 表示可以启动，`queued` 表示已收到请求，`running` 表示程序正在运行。

读大文件时，计算器可能暂时无法应答。收到 `queued` 或 `running` 后，每次请求最多等待 60 秒；查到 `ready` 或 `closed` 后恢复为 5 秒。一张截图可能需要几次请求。超时后先查状态、看截图，再决定是否重发，以免重复启动或按键。

## 连接测试

把计算器停在文档列表中，选中一个下面还有其他文档的条目，断开电脑端的遥控。在安装目录运行 `Run-RemoteTest.cmd`，使用学生软件时加参数 `navnet`。对照按键前、下移和上移后的三张截图，看选中项是否移回原处。动画也能引起画面变化。`inputToFrameMs` 计到电脑收到变化后的完整画面为止。

`Run-CxIITests.cmd` 会依次检查 USB、握手、五种长度的数据回传、连续收发和重连，并保持连接 30 分钟后再重连。结果保存在 `%LOCALAPPDATA%\nRemoteII\test-results`。可用 `-Backend navnet` 改用学生软件，或用 `-SoakSeconds 60` 把连续通信时间缩短到一分钟。

单独检查连接时，在 `bin` 目录运行：

```powershell
.\nRemoteII-cli.exe --list
.\nRemoteII-cli.exe --device-info --backend navnet
.\nRemoteII-cli.exe --probe --backend usb
.\nRemoteII-cli.exe --soak-seconds 1800 --backend usb
```

`--list` 列出 USB 设备，`--device-info` 读取 TI 系统信息，`--probe` 和 `--soak-seconds` 需要 Agent。接有多台计算器时，USB 模式用 `--device` 指定接口路径。TI NavNet 要求学生软件只连一台，`--ti-dir` 和 `--bridge-jar` 可分别指定安装目录和桥接程序。

## 自行编译

Windows 版使用 Visual Studio 2022 的“使用 C++ 的桌面开发”、CMake 3.24 以上和 Qt 6.8.3（`msvc2022_64`，含 `qtbase` 和 `qtdeclarative`）。在源码根目录打开 PowerShell：

```powershell
$env:QT_ROOT = "$HOME/Qt/6.8.3/msvc2022_64"
cmake --preset msvc2022
cmake --build --preset release --parallel 2
ctest --preset release
cmake --install build/msvc2022 --config Release --prefix "$PWD/dist/nRemoteII-0.4.6"
```

安装后运行 `dist/nRemoteII-0.4.6/bin/nRemoteII.exe`。要加入 TI NavNet，先安装 TI 学生软件和 JDK 22 或更新版本，将上面的 `cmake --preset msvc2022` 换成：

```powershell
cmake --preset msvc2022 -DNREMOTE_ENABLE_NAVNET=ON "-DNREMOTE_TI_DIR=$env:ProgramFiles/TI Education/TI-Nspire CX CAS Student Software"
```

[编译 Agent](../device/README.md#自行编译) · [USB 和 TI NavNet](COMMUNICATION.md) · [NRP 协议](NRP.md) · [返回首页](../README.md)
