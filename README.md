# ChatRoom x86 原生版

本分支是 ChatRoom v2.4 的 Windows 7 32 位原生实现，使用 C11、Win32 API 和
Winsock 2 开发。客户端与内置房间服务端位于同一个 PE32 可执行文件中，并与其他
ChatRoom 客户端及 RoomServer 共用同一套 TCP/UDP 协议。

本分支为独立分支，根目录直接是 x86 项目，不包含 64 位客户端、Android 工程、
Python 服务端或其他主分支文件。源码也不包含批处理脚本、预编译二进制、生成文件
或本机配置。

## 功能

- 还原原项目的 640×400 分页操作界面，包括主界面、设置/关于、房间列表、
  房间管理、聊天页以及各类模态弹窗
- UDP 6511 自动发现房间，TCP 6510 收发聊天消息
- 支持手动填写主机名、IPv4 地址或 `主机:端口`，可使用域名连接线上服务器
- 内置房间服务端，提供房间信息和成员列表
- 兼容小帧与旧的 10000 字节定长协议帧
- 通过独立 TCP 连接传输文件，并使用 SHA-256 校验文件内容
- 只依赖 Windows 7 自带的系统 DLL，GCC 运行库静态链接
- 包含 Win7 清单、原始应用图标和内嵌“关于”图片
- 已通过真实 Windows 7 32 位虚拟机的运行及多端互通测试

## 目录结构

```text
.
├── app.manifest           Windows 7 应用清单
├── resource.rc            图标、图片、清单和版本资源
├── assets/
│   ├── ChatRoom.ico       应用图标
│   └── my_drink.bmp       “关于”页面图片
├── src/
│   ├── app.h              事件、UTF-8、分帧和套接字公共接口
│   ├── common.c           分帧、UTF-8、SHA-256、随机令牌和套接字
│   ├── discovery.c/.h     UDP 房间发现
│   ├── host.c/.h          内置 TCP 房间服务端
│   ├── client.c/.h        聊天及文件传输客户端
│   ├── main.c             Win32 界面状态机和 GDI 绘制
│   └── resource.h         资源编号
└── tests/                 协议与界面冒烟测试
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
和 `windres`；在其他系统上交叉编译时，将 `CC` 和 `RC` 设置为带 `i686` 前缀的工具。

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

## 测试

以下测试要求 `ChatRoom-x86.exe` 位于 x86 分支根目录：

```sh
python tests/smoke_host.py
python tests/smoke_client.py
```

- `smoke_host.py` 通过原生界面创建房间，并验证发现、注册、文本、定长帧、
  文件上传和下载
- `smoke_client.py` 启动 Python RoomServer，通过原生界面加入房间，并验证
  文本和文件传输

测试需要 Python 3 和可用的 32 位 GCC。脚本会自动创建及清理临时文件，并关闭
自己启动的进程。

## 协议端口

| 端口 | 协议 | 用途 |
|---|---|---|
| 6510/TCP | TCP | 聊天、发现探测和文件传输 |
| 6511/UDP | UDP | 局域网房间发现广播 |

协议使用 UTF-8 和 NUL 结尾的文本消息。房间连接为明文局域网/互联网 TCP，
不提供 TLS、身份认证或传输加密。
