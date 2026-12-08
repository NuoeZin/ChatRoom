"""配置文件加载与校验。"""

from __future__ import annotations

import json
from dataclasses import dataclass
from pathlib import Path
from typing import Optional

DEFAULT_ROOM_NAME = "ChatRoom 聊天室"
DEFAULT_PORT = 6510
DEFAULT_BROADCAST_PORT = 6511
DEFAULT_INTERVAL = 1.0
DEFAULT_MAX_USERS = 0
DEFAULT_BROADCAST_ENABLED = True
DEFAULT_ROOM_PASSWORD = ""
DEFAULT_FILE_ENABLED = True
DEFAULT_MAX_FILE_MB = 10
DEFAULT_ROOM_QUOTA_MB = 100
DEFAULT_FILE_TTL_MIN = 30
DEFAULT_MAX_FILES = 20
DEFAULT_MESSAGE_LOG_ENABLED = True


@dataclass
class ServerConfig:
    room_name: str = DEFAULT_ROOM_NAME
    port: int = DEFAULT_PORT
    broadcast_port: int = DEFAULT_BROADCAST_PORT
    interval: float = DEFAULT_INTERVAL
    max_users: int = DEFAULT_MAX_USERS
    broadcast_enabled: bool = DEFAULT_BROADCAST_ENABLED
    room_password: str = DEFAULT_ROOM_PASSWORD
    file_enabled: bool = DEFAULT_FILE_ENABLED
    max_file_mb: int = DEFAULT_MAX_FILE_MB
    room_quota_mb: int = DEFAULT_ROOM_QUOTA_MB
    file_ttl_min: int = DEFAULT_FILE_TTL_MIN
    max_files: int = DEFAULT_MAX_FILES
    message_log_enabled: bool = DEFAULT_MESSAGE_LOG_ENABLED


def default_config_path() -> Path:
    # room/config.py -> RoomServer/config.json
    return Path(__file__).resolve().parent.parent / "config.json"


def _as_int(value, default: int) -> int:
    try:
        return int(value)
    except (TypeError, ValueError):
        return default


def _as_float(value, default: float) -> float:
    try:
        return float(value)
    except (TypeError, ValueError):
        return default


def _as_bool(value, default: bool) -> bool:
    if isinstance(value, bool):
        return value
    if isinstance(value, (int, float)):
        return value != 0
    if isinstance(value, str):
        normalized = value.strip().lower()
        if normalized in ("1", "true", "yes", "on", "enable", "enabled"):
            return True
        if normalized in ("0", "false", "no", "off", "disable", "disabled"):
            return False
    return default


def load_config(path: Optional[str] = None) -> ServerConfig:
    """读取 config.json；字段缺失或非法时回退到默认值。"""
    cfg_path = Path(path) if path else default_config_path()

    if not cfg_path.exists():
        if path:
            print("[配置] 找不到 {}，使用默认配置".format(cfg_path))
        return ServerConfig()

    try:
        data = json.loads(cfg_path.read_text(encoding="utf-8"))
        if not isinstance(data, dict):
            raise ValueError("配置根节点必须是 JSON 对象")
    except (OSError, ValueError) as exc:
        print("[配置] 读取 {} 失败：{}；使用默认配置".format(cfg_path, exc))
        return ServerConfig()

    room_name = str(data.get("room_name", DEFAULT_ROOM_NAME)).strip()
    if not room_name:
        room_name = DEFAULT_ROOM_NAME

    port = _as_int(data.get("port", DEFAULT_PORT), DEFAULT_PORT)
    broadcast_port = _as_int(
        data.get("broadcast_port", DEFAULT_BROADCAST_PORT), DEFAULT_BROADCAST_PORT
    )
    interval = _as_float(data.get("interval", DEFAULT_INTERVAL), DEFAULT_INTERVAL)
    max_users = _as_int(data.get("max_users", DEFAULT_MAX_USERS), DEFAULT_MAX_USERS)
    broadcast_enabled = _as_bool(
        data.get("broadcast_enabled", DEFAULT_BROADCAST_ENABLED),
        DEFAULT_BROADCAST_ENABLED,
    )
    room_password = str(data.get("room_password", DEFAULT_ROOM_PASSWORD)).strip()
    file_enabled = _as_bool(
        data.get("file_enabled", DEFAULT_FILE_ENABLED), DEFAULT_FILE_ENABLED
    )
    max_file_mb = _as_int(
        data.get("max_file_mb", DEFAULT_MAX_FILE_MB), DEFAULT_MAX_FILE_MB
    )
    room_quota_mb = _as_int(
        data.get("room_quota_mb", DEFAULT_ROOM_QUOTA_MB),
        DEFAULT_ROOM_QUOTA_MB,
    )
    file_ttl_min = _as_int(
        data.get("file_ttl_min", DEFAULT_FILE_TTL_MIN), DEFAULT_FILE_TTL_MIN
    )
    max_files = _as_int(data.get("max_files", DEFAULT_MAX_FILES), DEFAULT_MAX_FILES)
    message_log_enabled = _as_bool(
        data.get("message_log_enabled", DEFAULT_MESSAGE_LOG_ENABLED),
        DEFAULT_MESSAGE_LOG_ENABLED,
    )

    if not (1 <= port <= 65535):
        port = DEFAULT_PORT
    if not (1 <= broadcast_port <= 65535):
        broadcast_port = DEFAULT_BROADCAST_PORT
    if interval < 0.2:
        interval = 0.2
    if max_users < 0:
        max_users = 0
    if len(room_password) > 128:
        room_password = room_password[:128]
    if max_file_mb < 0:
        max_file_mb = 0
    if room_quota_mb < 0:
        room_quota_mb = 0
    if file_ttl_min < 1:
        file_ttl_min = DEFAULT_FILE_TTL_MIN
    if max_files < 0:
        max_files = 0

    return ServerConfig(
        room_name,
        port,
        broadcast_port,
        interval,
        max_users,
        broadcast_enabled,
        room_password,
        file_enabled,
        max_file_mb,
        room_quota_mb,
        file_ttl_min,
        max_files,
        message_log_enabled,
    )
