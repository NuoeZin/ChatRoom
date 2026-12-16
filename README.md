# ChatRoom x86 原生版

这个分支是 ChatRoom 的 Windows7 32位原生项，使用 C11、Win32 API 和
Winsock 2 开发。客户端与内置房间服务端位于同一个 PE32 可执行文件中，并与其他
ChatRoom 客户端及 RoomServer 共用同一套 TCP/UDP 协议

## 功能

- 和 main 的 md 文件一样（）

## 目录结构

```text
.
├── app.manifest           Windows7 清单
├── resource.rc            图标，图片，清单和版本资源
├── assets/
│   ├── ChatRoom.ico       程序图标
│   └── my_drink.bmp       “关于”页面图片
└── src/
    ├── app.h              事件，UTF-8，分帧和套接字公共接口
    ├── common.c           分帧，UTF-8，SHA-256，随机令牌和套接字
    ├── discovery.c/.h     UDP 房间发现
    ├── host.c/.h          内置 TCP 房间服务端
    ├── client.c/.h        聊天及文件传输客户端
    ├── main.c             Win32 界面状态机和 GDI 绘制
    └── resource.h         资源编号
```

## 构建要求

- 目标为 `i686-w64-mingw32` 的 MinGW-w64 GCC，建议使用 MSVCRT 工具链
- MinGW `windres` 和 `objdump`
- 不需要额外安装 Windows 7 SDK，MinGW 已包含所需的 Win32 头文件

在 MSYS2 中安装 32 位工具链：

```sh
pacman -S mingw-w64-i686-gcc
```

## 通用构建方法

在 x86 分支根目录执行以下命令。在 MSYS2 的 `mingw32` 环境中可直接使用 `gcc`
和 `windres`；在其他系统上交叉编译时，将 `CC` 和 `RC` 设置为带 `i686` 前缀的工具

```sh
CC=gcc
RC=windres

mkdir -p build

"$RC" -F pe-i386 -O coff -I . resource.rc -o build/resource.o

"$CC" -m32 -std=c11 -O2 -Wall -Wextra -Wpedantic \
  -D_WIN32_WINNT=0x0601 -DWINVER=0x0601 -DNTDDI_VERSION=0x06010000 \
  -DUNICODE -D_UNICODE \
  src/common.c src/discovery.c src/host.c src/client.c src/main.c \
  build/resource.o -o ChatRoom-x86.exe \
  -mwindows -municode -static-libgcc \
  -Wl,--major-subsystem-version,6,--minor-subsystem-version,1 \
  -lws2_32 -lcomctl32 -lcomdlg32 -ladvapi32 -lshell32 -lmsimg32
```

`-dumpmachine` 的输出中应包含 `i686` 或 `mingw32`：

```sh
"$CC" -dumpmachine
```

链接参数将 PE 子系统明确设置为 Windows 7（6.1），并静态链接 GCC 支持库。
可使用 MinGW binutils 检查生成结果：

```sh
objdump -f ChatRoom-x86.exe
objdump -p ChatRoom-x86.exe | grep -E 'Magic|MajorSubsystemVersion|DLL Name'
```

预期包含：

```text
file format pei-i386
Magic                   010b (PE32)
MajorSubsystemVersion   6
MinorSubsystemVersion   1
```

## 协议端口

| 端口 | 协议 | 用途 |
|---|---|---|
| 6510/TCP | TCP | 聊天、发现探测和文件传输 |
| 6511/UDP | UDP | 局域网房间发现广播 |

协议使用 UTF-8 和 NUL 结尾的文本消息。房间连接为明文局域网/互联网 TCP，
不提供 TLS、身份认证或传输加密
