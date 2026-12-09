# ChatRoom Android

ChatRoom 的 Java 原生 Android 客户端，使用 Material Design 和 AndroidX。

## 功能

- 创建房间并同时运行 TCP `6510` 和 UDP `6511`
- UDP 自动发现；广播被路由器或模拟器隔离时，通过 TCP 端口探测兜底
- 手动输入 IP 或 `IP:端口` 加入
- 房间信息、成员列表、聊天消息和连接超时检测
- 房间文件分享、手动保存、SHA-256 校验和危险扩展名提醒
- 主界面版本号右侧的独立设置页，包含“设置 / 关于”两个选项卡、全局字体、文件开关、临时文件清理和关于图片
- 输入框禁止 Emoji，收到旧消息中的 Emoji 时自动移除
- 获取 Wi-Fi MulticastLock，改善与 Windows 房间广播的兼容性
- Android 模拟器自动把 `127.0.0.1` / `localhost` 映射到宿主机 `10.0.2.2`

## 环境

- JDK 17 或更高版本
- Android SDK Platform 36
- Android Gradle Plugin 8.8

## 构建输出：

```text
app\build\outputs\apk\release\app-release.apk
```

## Android Studio 编译

1. 使用 Android Studio 打开 `ChatRoom/Android` 目录。
2. 等待 Gradle Sync 完成；如提示 SDK 或 JDK，按“环境”章节安装对应版本。
3. 调试运行直接选择 `app` 配置并点击 Run。
4. 生成 APK 使用 `Build > Build APK(s)`。
5. 正式发行使用 `Build > Generate Signed Bundle / APK > APK`，按“签名”章节配置证书后选择 `release`。

Release APK 输出位于：

```text
app\build\outputs\apk\release\app-release.apk
```

包名与版本：

```text
com.lanbox.chatroom
versionName = 2.4.0
versionCode = 20400
```

## 签名

在项目根目录创建 `keystore.properties`：

```properties
storeFile=.signing/chatroom.jks
storePassword=你的密码
keyAlias=chatroom
keyPassword=你的密码
```

并将密钥文件放在 `.signing/`。`keystore.properties`、`.signing/`、`local.properties` 和构建产物均已加入 `.gitignore`。

未提供签名配置时，Release 构建会生成未签名 APK；正式发行包应使用固定密钥签名。

## 连接 Windows 房间

部分路由器会拦截 UDP 局域网广播，Android 模拟器也无法直接接收宿主机广播。客户端会自动探测当前网段和模拟器宿主机 `10.0.2.2` 的 TCP `6510`。

如果自动探测失败，请确认：

- Android 设备和 Windows 电脑处于同一局域网
- Windows 防火墙允许 `ChatRoom.exe` 接收入站 TCP `6510`
- Windows 房间仍保持开启
