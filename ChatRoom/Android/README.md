# ChatRoom Android

ChatRoom 的 Java 原生 Android 客户端，使用 Material Design 和 AndroidX。

## 环境

- JDK 17 或更高版本
- Android SDK Platform 36
- Android Gradle Plugin 8.8

## 构建

```bat
gradlew.bat clean assembleRelease
```

输出：

```text
app\build\outputs\apk\release\app-release.apk
```

包名与版本：

```text
com.lanbox.chatroom
versionName = 2.3.0
versionCode = 20300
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
