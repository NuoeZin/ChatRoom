# ChatRoom Server

与 Windows 和 Android 客户端兼容的局域网聊天室服务器。仅使用 Python 标准库，要求 Python 3.7 及以上。

## 启动

Windows 下双击 `StartRoom.bat`，或执行：

```bat
python server.py
```

命令行参数可以临时覆盖配置文件：

```bat
python server.py --name "我的房间" --port 6510 --no-broadcast
```

## 配置

配置位于 `config.json`：

```json
{
  "room_name": "RoomName",
  "port": 6510,
  "broadcast_port": 6511,
  "broadcast_enabled": true,
  "interval": 1.0,
  "max_users": 0,
  "room_password": "",
  "file_enabled": true,
  "max_file_mb": 10,
  "room_quota_mb": 100,
  "file_ttl_min": 30,
  "max_files": 20,
  "message_log_enabled": true
}
```

| 字段 | 说明 |
|------|------|
| `room_name` | 房间名称 |
| `port` | TCP 监听端口 |
| `broadcast_port` | UDP 发现广播端口 |
| `broadcast_enabled` | 是否开启 UDP 局域网广播 |
| `interval` | 自动广播间隔，最低 0.2 秒 |
| `max_users` | 人数上限，0 表示不限制 |
| `room_password` | 加入房间所需密码，空字符串表示无密码 |
| `file_enabled` | 是否允许房间内文件分享 |
| `max_file_mb` | 单文件上限（MB） |
| `room_quota_mb` | 房间临时文件总量上限（MB） |
| `file_ttl_min` | 临时文件保留时间（分钟） |
| `max_files` | 同时保留的文件数量上限 |
| `message_log_enabled` | 是否在控制台记录聊天消息；日志不包含房间密码 |

关闭 `broadcast_enabled` 后，服务器不会创建或使用 UDP 发现套接字。客户端仍可通过 TCP 和手动 IP 连接，但不会自动发现该房间。

也可以用 `--broadcast` 或 `--no-broadcast` 临时覆盖该设置。

Android 客户端在未收到 UDP 广播时会发送 TCP `&discover=1` 探测。服务器会返回与 UDP 广播相同的房间名称、人数、端口、房间 ID、密码和文件能力信息。

## Docker

```bat
docker compose up -d --build
```

默认开放 `6510/tcp` 和 `6511/udp`。关闭 UDP 广播时，`6511/udp` 映射可以省略。

## 自检

```bat
python selftest.py
```

自检覆盖连接、昵称注册、聊天、离开通知、UDP 广播、TCP 发现探测、关闭广播及人数上限。
自检同时覆盖密码认证、昵称重名、伪造系统消息、定长帧兼容、在线人数广播、文件上传/下载、SHA-256 校验、文件配额预留和服务器关闭通知。

## 协议

字符串使用 UTF-8 编码并以 `\0` 结尾。当前 Windows 与 Android 客户端使用小帧发送，服务器兼容小帧和旧的 10000 字节定长 TCP 帧。

| 类型 | 格式 |
|------|------|
| 昵称注册 | `&name=<昵称>` |
| 密码认证 | `&auth=<密码>` / `&authok=1` / `&autherr=<原因>` |
| 昵称错误 | `&nameerr=<原因>` |
| 房间能力 | `&roominfo=file=1,password=0` |
| 在线人数 | `&count=<人数>`，成员加入或离开时向所有已注册客户端广播 |
| 文件能力 | `&cap=file1` |
| 文件请求 | `&fileoffer=<文件名>\|<字节数>\|<sha256>` / `&fileok=<ID>\|<令牌>` |
| 文件广播 | `&file=<ID>\|<文件名>\|<字节数>\|<发送者>\|<sha256>` |
| 文件删除 | `&filedel=<ID>` |
| 文件传输 | 第二条 TCP 连接使用 `&up=` 或 `&down=` 握手 |
| 聊天消息 | `<昵称>:<消息内容>` |
| 加入通知 | `&coly=<昵称>已加入` |
| 离开通知 | `&coly=<昵称>已离开` |
| 发现广播 | `&sern=<房间名>\|<在线人数>\|<TCP端口>\|<房间ID>` |
| TCP 发现探测 | 发送 `&discover=1`，返回完整 `&sern=` 报文 |
| 房间关闭 | `&roomclosed=1` |

昵称超过 15 个字符时，截断为前 12 个字符加 `...`。

文件上传先保存在系统随机临时目录，服务器停止时清空。接收方必须手动下载；文件名只用于显示，磁盘始终使用随机 ID。
