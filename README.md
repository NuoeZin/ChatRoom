# ChatRoom

一个无需中心服务器的局域网聊天室。Windows 客户端使用 GameMaker 开发，Android 客户端使用 Java + Material Design 原生实现，两者与 `RoomServer` 共用同一套 TCP/UDP 协议。

本项目主要是在原项目的基础上重新制作了一层 UI，核心通信部分有进行大幅修改，因此现在**可能与原来的旧版本不再互通**

<p align="center">
  <img src="screenshots/win.png" alt="ChatRoom Windows 主界面" width="640">
</p>

## 下载

- [Windows 64 位](https://github.com/NuoeZin/ChatRoom/releases/latest/download/ChatRoom_Windows_64bit_v2.3.zip)
- [Android 64 位 APK](https://github.com/NuoeZin/ChatRoom/releases/latest/download/ChatRoom_Android_64bit_v2.3.apk)
- [全部发行版](https://github.com/NuoeZin/ChatRoom/releases)

Windows 版支持 Windows 10 及以上 64 位系统；Android 版最低支持 Android 6.0（API 23）。

## 功能

- 在同一局域网内自动发现聊天室
- 支持手动填写 IP 或 `IP:端口` 加入
- 支持创建房间、查看成员、发送消息和房主直接进入
- UDP 发现被路由器隔离时，可通过 TCP 端口探测房间
- Windows 客户端支持中文、拉丁字符、西里尔文字和韩文混合显示
- Server 支持关闭 UDP 广播，同时保留 TCP 聊天和手动连接

Android 版包名为 `com.lanbox.chatroom`。

- Android 输入框禁用 Emoji
- Android 房间主页包含“房间信息 / 房间成员”两个选项卡

<p align="center">
  <img src="screenshots/main.png" alt="Android 主界面" width="220">
  <img src="screenshots/host.png" alt="Android 房间信息" width="220">
  <img src="screenshots/chat.png" alt="Android 聊天界面" width="220">
</p>

## 目录结构

```text
ChatRoom/
  Windows/             GameMaker Windows 客户端工程
  Android/             Android Studio 原生客户端工程
RoomServer/            Python 独立服务器
  room/                服务器实现包
screenshots/           项目截图
```

## 使用

房主可以创建聊天室，其他设备在同一网络下通过房间列表发现后加入。

如果房主也想加入自己的房间，需要保留房主窗口，再打开一个新的客户端并手动连接：

```text
127.0.0.1
```

默认协议端口：

| 端口 | 协议 | 用途 |
|------|------|------|
| 6510 | TCP | 连接与消息收发 |
| 6511 | UDP | 局域网房间发现 |

## 构建

### Windows

使用 GameMaker 2024.14 或兼容版本打开 [`ChatRoom/Windows/ChatRoom.yyp`](ChatRoom/Windows/ChatRoom.yyp)，选择 Windows 目标构建。

Windows 字体规则：

- 中日韩汉字与界面符号使用 Minecraft
- 英文、其他拉丁字符、希腊文、西里尔文和韩文使用 Calibri
- Calibri 未覆盖的其他文字回退到黑体

### Android

```bat
cd ChatRoom\Android
gradlew.bat clean assembleRelease
```

输出位于 `ChatRoom/Android/app/build/outputs/apk/release/app-release.apk`。签名配置使用本地 `keystore.properties` 和 `.signing` 目录，它们不会提交到仓库。

### Server

```bat
cd RoomServer
StartRoom.bat
```

配置和命令行说明见 [RoomServer README](RoomServer/README.md)。

## 项目来源

- 原作：[WheatBox/GameMakerChatRoom](https://github.com/WheatBox/GameMakerChatRoom)
- 原作视频：[Bilibili](https://www.bilibili.com/video/BV1eL41157bP/)
- 文本框参考：[Bilibili](https://www.bilibili.com/video/BV1qP4y1s7jt)

感谢原作者及相关教程作者。

## 免责声明

**本项目仅供学习、交流和技术研究使用，请勿用于任何商业用途或非法用途。使用本项目所产生的任何直接或间接后果（包括但不限于数据丢失、通信故障、网络安全问题、法律责任等）均由使用者自行承担，项目作者及贡献者不承担任何责任。请在遵守当地法律法规及网络通信相关规定的前提下使用本项目。如你继续使用、修改或分发本项目，即视为你已阅读并同意本免责声明**
