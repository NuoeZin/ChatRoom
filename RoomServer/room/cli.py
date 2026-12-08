"""命令行入口：从 config.json 读取配置，命令行参数可覆盖。"""

from __future__ import annotations

import argparse

from .config import load_config
from .server import ChatRoomServer


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="ChatRoom 局域网聊天室独立服务器（兼容 Windows 与 Android 客户端）"
    )
    parser.add_argument("--config", "-c", default=None,
                        help="配置文件路径（默认：RoomServer/config.json）")
    parser.add_argument("--name", "-n", default=None,
                        help="聊天室名称（覆盖配置）")
    parser.add_argument("--port", "-p", type=int, default=None,
                        help="TCP 监听端口（覆盖配置）")
    parser.add_argument("--broadcast-port", "-b", type=int, default=None,
                        help="UDP 广播端口（覆盖配置）")
    parser.add_argument("--interval", "-i", type=float, default=None,
                        help="发现广播间隔秒数（覆盖配置）")
    parser.add_argument("--max-users", "-m", type=int, default=None,
                        help="人数上限，0 表示不限制（覆盖配置）")
    parser.add_argument("--password", default=None,
                        help="加入房间所需密码（覆盖配置；空字符串表示无密码）")
    broadcast_group = parser.add_mutually_exclusive_group()
    broadcast_group.add_argument(
        "--broadcast", dest="broadcast_enabled", action="store_true",
        default=None, help="开启 UDP 局域网房间发现广播（覆盖配置）")
    broadcast_group.add_argument(
        "--no-broadcast", dest="broadcast_enabled", action="store_false",
        help="关闭 UDP 局域网房间发现广播（覆盖配置）")
    return parser


def main(argv=None):
    args = build_parser().parse_args(argv)
    cfg = load_config(args.config)

    if args.name is not None and args.name.strip():
        cfg.room_name = args.name.strip()
    if args.port is not None:
        cfg.port = args.port
    if args.broadcast_port is not None:
        cfg.broadcast_port = args.broadcast_port
    if args.interval is not None:
        cfg.interval = max(0.2, args.interval)
    if args.max_users is not None:
        cfg.max_users = max(0, args.max_users)
    if args.broadcast_enabled is not None:
        cfg.broadcast_enabled = args.broadcast_enabled
    if args.password is not None:
        cfg.room_password = args.password.strip()[:128]

    if not (1 <= cfg.port <= 65535):
        cfg.port = 6510
    if not (1 <= cfg.broadcast_port <= 65535):
        cfg.broadcast_port = 6511

    limit = "不限" if cfg.max_users <= 0 else str(cfg.max_users)
    broadcast = "开启" if cfg.broadcast_enabled else "关闭"
    files = "开启" if cfg.file_enabled else "关闭"
    print(
        "[配置] 房间名称={}  TCP={}  UDP={}  广播={}  文件={}  人数上限={}".format(
            cfg.room_name, cfg.port, cfg.broadcast_port, broadcast, files, limit
        )
    )

    server = ChatRoomServer(
        cfg.room_name,
        port=cfg.port,
        broadcast_port=cfg.broadcast_port,
        interval=cfg.interval,
        max_users=cfg.max_users,
        broadcast_enabled=cfg.broadcast_enabled,
        room_password=cfg.room_password,
        file_enabled=cfg.file_enabled,
        max_file_mb=cfg.max_file_mb,
        room_quota_mb=cfg.room_quota_mb,
        file_ttl_min=cfg.file_ttl_min,
        max_files=cfg.max_files,
        message_log_enabled=cfg.message_log_enabled,
    )
    server.start()
