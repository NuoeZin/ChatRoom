# ChatRoom

一个简单的局域网聊天室，不需要复杂设置，在同一个局域网内就能发现房间、聊天和分享文件

Windows 客户端使用 GameMaker 开发，Android 客户端使用 Java + Material Design 原生开发，两端与 Python 服务端共用同一套 TCP/UDP 协议

本项目是在原版聊天室的基础上重新制作的，除了界面重新设计之外，通信部分也做了不少调整。目前的新版本已经与旧版不兼容，**旧版客户端无法与 v2.4 版本互通**

## 图示

### Windows

<p align="center">
  <img src="screenshots/win.png" alt="ChatRoom Windows 主界面" width="640">
</p>

### Android

<p align="center">
  <img src="screenshots/android-main.png" alt="Android 主界面" width="220">
  <img src="screenshots/android-host.png" alt="Android 房间信息" width="220">
  <img src="screenshots/android-chat.png" alt="Android 聊天界面" width="220">
</p>

## 下载

目前提供 Windows 和 Android 两个版本，可以直接下载使用

- [Windows 64 位](https://github.com/NuoeZin/ChatRoom/releases/latest/download/ChatRoom_Windows_64bit_v2.4.zip)
- [Android 64 位 APK](https://github.com/NuoeZin/ChatRoom/releases/latest/download/ChatRoom_Android_64bit_v2.4.apk)
- [查看全部发行版](https://github.com/NuoeZin/ChatRoom/releases)

Windows 版支持 Windows 10 及以上的 64 位系统，Android 版最低支持 Android 6.0（API 23）

## 功能介绍

### 聊天与房间

- 同一局域网内自动发现聊天室，不用每次都手动输入地址
- 支持手动填写 IP 或 "IP:端口" 加入房间
- 支持创建房间、查看成员和发送消息
- 房主可以直接创建房间，也可以通过另一个客户端进入自己创建的房间

### 文件分享

- 支持在房间内分享文件
- 文件内容通过独立 TCP 连接传输，不占用聊天消息通道
- 接收方需要手动选择文件保存位置

### 网络与服务端

- 服务端增加了昵称唯一性、消息长度和缓冲区大小等限制
- 如果路由器隔离了 UDP 广播，也可以通过 TCP 端口探测房间
- Server 可以关闭 UDP 广播，同时保留 TCP 聊天和手动连接

### 界面与设置

- Windows 端支持滚轮查看聊天历史，长文本自动换行
- 设置界面分为「设置」和「关于」两个页面
- 支持全局字体调整、文件分享开关、房间临时文件清理 **(清理临时文件功能目前是滚木功能，因为文件都是先选择好位置才下载的)** 等功能

## Android 与 Windows

目前两个客户端的主要功能基本一致，界面和操作方式会根据平台有所调整

两个端的输入框都禁用了 Emoji，主要是因为 Windows 端显示不了，适配又占文件大小了，干脆就禁用了

## 使用说明

房主启动程序并创建房间后，其他设备就可以在同一局域网内搜索并加入

如果房主也想进入自己创建的房间，需要保留房主窗口，再另外打开一个客户端，手动连接：

```text
127.0.0.1
```

### 默认端口

| 端口 | 协议 | 用途 |
| --- | --- | --- |
| 6510 | TCP | 连接与消息收发 |
| 6511 | UDP | 局域网房间发现 |

## 项目结构

```text
ChatRoom/
  Windows/             GameMaker Windows 客户端工程
  Android/              Android Studio 客户端工程
RoomServer/
  room/                 房间服务器
screenshots/            项目截图
```

## 构建与开发

如果你想自己编译，或者准备修改代码（比如改掉那个清理滚木缓存的功能），可以参考下面的步骤

### Windows

使用 GameMaker 2024.14 或兼容版本打开 [ChatRoom/Windows/ChatRoom.yyp](ChatRoom/Windows/ChatRoom.yyp)，选择 Windows 目标进行构建

字体方面：

- Windows 端已经将 Noto Sans CJK SC 字体内嵌到 "data.win"
- Android 端的界面和聊天内容统一使用系统 "sans-serif" 字体

开启文件分享后，聊天中会出现类似链接的提示，例如：

```text
Yee:【文件分享】 demo.py 点击可开始下载
```

房间开启文件分享时，输入框和发送按钮之间会出现一个 "+" 按钮。接收方需要手动选择文件保存位置，不会直接写入本地文件

### Android

使用 Android Studio 打开 "ChatRoom/Android" 目录，等待 Gradle Sync 完成后：

1. 选择 "Build > Build APK(s)" 生成 APK。
2. 如果要正式发布，可以选择 "Build > Generate Signed Bundle / APK > APK" 生成签名 APK。
3. 签名配置可以参考 "ChatRoom/Android/README.md"
4. Release APK 默认输出在 "ChatRoom/Android/app/build/outputs/apk/release/app-release.apk"

### Python Server

进入 "RoomServer" 目录，运行：

```bash
cd RoomServer
python server.py
```

更多配置和命令行说明可以参考 [RoomServer README](RoomServer/README.md)。

## v2.4 协议说明

v2.4 对通信部分做了一些调整，主要包括：

- 客户端通过 "&ping=" 或 "&name=" 建立聊天连接，服务端返回 "&hello=v24"
- 昵称重复时会返回 "&nameerr="，普通聊天消息中的发送者昵称由服务端统一处理
- 文件分享通过 "&roominfo=file=1" 和 "&cap=file1" 进行能力协商
- 文件上传使用 "&fileoffer="、"&fileok="，并通过第二条 TCP 连接传输实际文件
- 文件下载同样使用独立 TCP 连接，聊天频道只广播 "&file=" 文件信息

## 项目来源

这个项目是在原作的基础上继续开发的，也参考了一些相关教程

- 原作：[WheatBox/GameMakerChatRoom](https://github.com/WheatBox/GameMakerChatRoom)
- 原作视频：[Bilibili](https://www.bilibili.com/video/BV1eL41157bP/)
- 文本框参考：[Bilibili](https://www.bilibili.com/video/BV1qP4y1s7jt)

感谢原作者和相关教程作者

## 免责声明

这个项目主要用于学习、交流和技术研究，不建议用于商业用途或其他不合适的场景

使用过程中可能遇到数据丢失、通信异常或其他问题，请根据自己的实际情况使用，并自行承担使用、修改和分发带来的相关风险

如果你决定使用或修改本项目，希望你能先了解它的功能和限制
