# 电脑怎样和 CX II 通信？

早期的 [nRemote](https://github.com/adriweb/nRemote/tree/9e856f289c02a6e3d2e313e1fe9ad99c50b00425) 借用了 TI 软件的 NavNet 接口。它用 `NavNetCommProxy.init` 初始化连接，用 `getConnectedNodes()` 找到计算器，再调用 `getScreen(node, true)` 取得画面。每次按键时，程序都会打开 `0x4042` 服务，写入 `VIRTUAL_KEY_STROKE_EVENT_COMMAND` 和 26 字节的按键数据，随后断开。

nRemote II 把取图和按键交给了计算器上的 [Agent](../device/README.md)。电脑通过 `0x5014` 服务分块读取画面，读下一块之前就能发送按键。无论是直接使用 USB，还是借用 TI 学生软件的连接，双方交换的都是 [NRP 消息](NRP.md)。

## 直接连接 USB

在“连接设置”里选 **Agent**，nRemote II 就会通过 Windows 自带的 WinUSB 驱动直接和计算器通信。查看设备信息时可以同时运行学生软件。真正打开连接时，nRemote II 需要独占 USB 接口，所以要先退出学生软件。

`UsbDiscovery` 用 SetupAPI 查找 TI 的设备（`VID_0451`），从注册表取得接口 GUID，再向上一级 USB 集线器读取描述符。`NativeUsbTransport` 从当前接口设置中找到批量传输用的 IN 和 OUT 端点，沿用原来的驱动和配置。

### 建立连接

CX II 发出的 USB 数据包外层是 NNSE，里面是 NavNet。电脑先发一条 Force Release（服务 `01`，内容 `01`），结束原有连接。接着处理计算器发来的地址请求、数据流控制（`08`）和校时请求（`02`）。电脑会把 UTC 时间、标准时区偏移和夏令时标记发给计算器，因此连接时计算器的时钟可能会改变。

刚开始查找设备时，源地址和广播地址都可以是 `FF`，通常电脑的地址是 `FE`。电脑根据设备身份和重新绑定的情况用 `80`、`82` 或 `83` 回复地址请求，按当前状态回复数据流的启动、查询和停止请求。

随后电脑发送一条 8 字节的 NI 地址分配消息（`0x4003`），里面有地址、掩码和每包能发的字节数。双方取较小值，最多 1440 字节。计算器没有提出要求时使用 254 字节。

### 收发数据

NNSE 和 NI 各有一套序号。分析 USB 记录时，还会看到 NRP 用来配对请求和回复的序号。

| 层次 | 序号和确认方式 |
| --- | --- |
| NNSE | Force Release 用 0，之后地址、控制、时间和 NI 数据包共用从 1 开始的序号。确认包沿用收到的序号。 |
| NI | 分配地址后从 1 数到 255，再回到 1。各服务共用这个序号。CX II 的回复也可能用 0，此时核对地址、服务和校验和后，由 NRP 配对。非零序号按顺序接收并去重。 |
| NRP | 每次连接从 1 开始，一条消息拆成几包也只用一个序号。 |

等了 1200 毫秒还没收到确认，电脑就给原 NNSE 包加上 `08` 标志重发，直到本次操作超时。等待期间收到的服务数据先排队。重复的 `04` 数据包仍要确认，但只交给上层一次。

NNSE 声明的长度恰好是 64 的倍数时，USB 传输末尾多一个填充字节。接收时先按声明长度校验，再跳过这个字节。[Firebird 的 CX II USB 实现](https://github.com/nspire-emus/firebird/blob/f75e590fd43365654ea2bbe6683f15b54e57abfb/core/usblink_cx2.cpp)也处理了这种情况。

NI 控制包的源端口 `0x00FF`、`0x00FE` 和 `0x00D3` 分别表示确认、拒绝和服务不可用，`0x40DE` 表示结束通道。关闭时，电脑先结束 NI 通道，停止读取，再连续三次发送 NNSE 地址释放命令，每次递增序号。

WinUSB 读取超时后，下一次读取会接着等原来的请求。关闭连接或发生严重错误时，程序取消读写，等驱动用完缓冲区和句柄后再释放它们。

## 借用 TI 学生软件的连接

选 **TI NavNet** 时，USB 通信由学生软件负责。nRemote II 运行一个 Java 小程序，连接本机 `127.0.0.1:1099` 上的 `RemoteNavnetServer`，登记设备通知并打开服务通道。退出时只关掉自己打开的通道，撤销自己的通知。使用这种方法时，学生软件只宜连接一台计算器。

TI 的读取操作有时要等很久，所以 Java 程序另开一个线程读取数据，主线程仍能写入和关闭连接。它和电脑端用 `NNB1`、命令编号、长度及 Base64 数据通信，TI 的日志写到标准错误流。运行时使用学生软件自带的 Java 和 NavNet。

## 传送文件

文件管理使用 TI 系统自带的 `0x4060` 服务，跟 Agent 分开。上传时按双方商定的大小分包。即使电脑每包只能发 254 字节，CX II 也可能回送更大的包，因此下载时按 1440 字节接收。NRP 的 240 字节限制只用于遥控。切换到文件管理前，请先断开遥控。

## 参考资料

- [N-Link](https://github.com/lights0123/n-link/tree/0472908ef4961e7eec92cc0b97376420a71e5bc7) 使用的 [libnspire-sys 0.3.4](https://docs.rs/crate/libnspire-sys/0.3.4/source/libnspire/src/)：封包、地址分配和校验和。
- [Firebird](https://github.com/nspire-emus/firebird/blob/f75e590fd43365654ea2bbe6683f15b54e57abfb/core/usblink.c)：NI 序号和 NNSE 确认。
- [NspireAI](https://github.com/TypeThe0ry/NspireAI/tree/9b73b4a318fd2eda516bd735132e21ddf6b6ffee) 和 [Ndless](https://github.com/ndless-nspire/Ndless/tree/37d61aa22762171ffc9b0abf2565f13d09aec70f)：计算器端的通信和系统调用。
