# nRemote II Agent

在计算器上打开 Agent，选择 **OS only** 后，画面就回到了 TI 系统。此时 Agent 仍留在内存里，电脑随时可以通过 USB 连接它，读取屏幕画面、发送按键。Agent 不验证连接者的身份，请只接入可信的电脑。

## 启动和停止

装好 [Ndless](https://ndless.me/) 后，把 Agent 的 `.tns` 文件传到计算器上，打开一次即可。希望每次启动 Ndless 时自动运行，可以把文件移到 `ndless/startup` 目录，移出就能取消。

断开连接后，Agent 会松开按键。再次连接时，电脑重新读取整幅画面。要停止服务，先断开连接，再打开同一个文件，选 **Stop**。更新时用原来的文件停掉旧版，再打开新版。重启计算器后，Ndless 才会收回驻留程序占用的内存。

Agent 把自己在内存中的位置记在 `/documents/ndless/nremoteii.dat`。再次打开时，它会核对地址范围、标记、版本和程序自身的地址。停止服务时会删除这个文件。

## 为什么有些程序要从 Agent 打开？

在 TI 系统中，Agent 可以直接调用系统的按键和鼠标功能。不过，许多 Ndless 程序会自己读取键盘和更新屏幕，系统收到的按键也就传不到这些程序里了。

从 Agent 打开这类程序时，Agent 会把程序读入内存，找到其中负责读键、休眠和显示画面的 Ndless SDK 函数。这样，程序在读键时也能收到电脑发来的按键，休眠时还能处理 USB 请求。原来的 `.tns` 文件保持不变。

在 6.4 版系统上，Agent 还会暂时停掉系统定时复制画面的功能，让计算器和电脑显示同一幅图。退出程序后，Agent 恢复原来的设置，释放这份副本，回到程序选择窗口。

先保存文档，选 **Remote**。出现 **Ready for PC launch** 后，可以[从电脑启动程序](../docs/ADVANCED.md#用脚本遥控计算器)，也可以选 **Browse**。用 `Tab` 选择目录或文件，`Enter` 打开，`Esc` 返回上一级。选 **Close** 回到 TI 系统。

程序仍有完整的 Ndless 权限，请只运行可信的程序。直接操作硬件、自行绘图或长时间关闭中断的程序可能无法遥控，这时请用计算器上的按键退出。

## 画面和按键

Agent 交替使用两块 320 × 240 的缓冲区，分别保存当前和上一次的画面。每次截图都重新读取显示模式和显存地址。电脑分几次取回一张图，两次读取之间就能发送按键。

系统按键用 `send_key_event` 发送，虚拟触摸板对应方向键和中心键。CX II OS 6.4 上的鼠标移动和左键分别用 `send_pad_event` 和 `send_click_event` 发送。`Ctrl + Home` 是系统的关机快捷键。

## USB 通信

Agent 向系统注册服务 `0x5014`。电脑发来第一条 [NRP](../docs/NRP.md) 消息时，系统才调用 Agent。一次只处理一个连接，回调返回时由系统关闭连接。读取失败或读到空包也会结束回调。通常传给 NI 的读取超时值为 `10000`，前台程序读文件时改为 `60000`，实际等待可能更长。

计算器上的 NI 函数返回有符号的 16 位数，零和正数都表示成功。这个约定与电脑上的 TI Java 接口不同。由于前台程序也会使用 Ndless 的全局中断返回状态，Agent 在注册前用 `_nl_hassyscall` 检查系统调用，再用 `__SYSCALLS_ISVAR` 取得函数地址，供回调直接调用。

## 自行编译

使用 [Ndless SDK](https://github.com/ndless-nspire/Ndless/tree/37d61aa22762171ffc9b0abf2565f13d09aec70f) 和 ARM GCC 14.2.0。先编好 SDK 的启动文件、Zehn 加载器、libndls、libsyscalls 和 zlib，把 SDK 的 `bin` 和 ARM 编译器目录加入 `PATH`。在 WSL 中进入源码根目录，运行：

```sh
make -C device
```

编译结果是 `build/device/nremoteii_agent.tns`。默认由 `nspire-tools path` 查找 SDK，也可指定 `NDLESS_SDK` 和 `OUT_DIR`。

启动器能识别上述 SDK 和 Fedora 版 `9484d8d`（GCC 15.2）生成的函数。比较时只略过 ELF 重定位字段。程序若调用 `nl_set_resident` 或保存了它的函数指针，启动器会拒绝运行；仅链接了这个函数则不受影响。

## 参考资料

- [NspireAI 的通信试验](https://github.com/TypeThe0ry/NspireAI/blob/9b73b4a318fd2eda516bd735132e21ddf6b6ffee/docs/test-status.md#L3500-L3550)：首次写入、回调和读取返回值。
- Ndless：[系统调用](https://github.com/ndless-nspire/Ndless/tree/37d61aa22762171ffc9b0abf2565f13d09aec70f/ndless-sdk/include)、[中断处理](https://github.com/ndless-nspire/Ndless/blob/37d61aa22762171ffc9b0abf2565f13d09aec70f/ndless/src/resources/ints.c)、[对话框](https://github.com/ndless-nspire/Ndless/blob/37d61aa22762171ffc9b0abf2565f13d09aec70f/ndless-sdk/libndls/_show_msgbox.c)和[时钟](https://github.com/ndless-nspire/Ndless/blob/37d61aa22762171ffc9b0abf2565f13d09aec70f/ndless-sdk/libsyscalls/stdlib.cpp)。
- [GPL-3.0-only](../LICENSE) · [Ndless 附加许可和第三方声明](../THIRD_PARTY_NOTICES.md) · [MPL-1.1](../third_party/agent/Mozilla-Public-License-v1.1.html)
