"""网络协议常量、消息校验与兼容定长帧编解码。"""

from __future__ import annotations

import re
import unicodedata
from urllib.parse import quote, unquote

FRAME_SIZE = 10000
ENCODING = "utf-8"
BROADCAST_ADDR = "255.255.255.255"
MAX_NAME_CHARS = 15
MAX_MESSAGE_BYTES = 2000
MAX_BUFFER_BYTES = 20000
MAX_HANDSHAKE_BYTES = 4096
MAX_ROOM_NAME_CHARS = 30

_CONTROL_RE = re.compile(r"[\x00-\x1f\x7f]")
_INVALID_NAME_RE = re.compile(r"[|:]")


def sanitize_name(value: str) -> str:
    """按 R4 规范化昵称；调用方负责把空结果视为无效。"""
    name = _CONTROL_RE.sub("", str(value or "")).strip()
    name = _INVALID_NAME_RE.sub("", name)
    if name.startswith("&"):
        name = name.lstrip("&").lstrip()
    if len(name) > MAX_NAME_CHARS:
        name = name[:12] + "..."
    return name


def sanitize_room_name(value: str) -> str:
    """房间名会进入竖线分隔的发现报文，不能包含分隔符或控制字符。"""
    name = _CONTROL_RE.sub("", str(value or "")).strip().replace("|", "")
    if not name:
        name = "ChatRoom 聊天室"
    if len(name) > MAX_ROOM_NAME_CHARS:
        name = name[:MAX_ROOM_NAME_CHARS]
    return name


def encode_file_name(value: str) -> str:
    """文件名只在协议里使用百分号编码，磁盘路径永远使用随机 ID。"""
    return quote(str(value or ""), safe="")


def decode_file_name(value: str) -> str:
    try:
        # Android 的 URLEncoder 用 + 表示空格；GameMaker 使用 %20。
        name = unquote(str(value or "").replace("+", "%20"),
                       encoding=ENCODING, errors="strict")
    except (UnicodeDecodeError, ValueError):
        return ""
    name = unicodedata.normalize("NFC", name)
    name = _CONTROL_RE.sub("", name)
    name = name.replace("/", "_").replace("\\", "_").strip(" .")
    if name in ("", ".", ".."):
        return ""
    stem = name.split(".", 1)[0].upper()
    if stem in {
        "CON", "PRN", "AUX", "NUL",
        *(f"COM{i}" for i in range(1, 10)),
        *(f"LPT{i}" for i in range(1, 10)),
    }:
        name = "_" + name
    if len(name) > 120:
        root, dot, ext = name.rpartition(".")
        if dot and len(ext) <= 12:
            name = root[: 120 - len(ext) - 1] + "." + ext
        else:
            name = name[:120]
    return name.rstrip(" .")


def encode_frame(text: str) -> bytes:
    """把文本编码为 GameMaker 兼容的 10000 字节定长帧。"""
    payload = text.encode(ENCODING, errors="replace")
    if len(payload) > FRAME_SIZE - 1:
        payload = payload[:FRAME_SIZE - 1]

    frame = payload + b"\x00"
    if len(frame) < FRAME_SIZE:
        frame += b"\x00" * (FRAME_SIZE - len(frame))
    return frame


class MessageBuffer:
    """把 TCP 字节流按 \\x00 切分成消息，并忽略定长帧中的零填充。

    GameMaker 客户端每次发送 10000 字节（字符串 + 空终止符 + 零填充），
    TCP 也可能把一次发送拆成多个分片，因此这里做累积与切分。
    """

    __slots__ = ("_buf",)

    def __init__(self) -> None:
        self._buf = bytearray()

    def feed(self, data: bytes) -> None:
        self._buf.extend(data)
        # 一个 TCP 分片里可能包含多条完整帧。只有“尚未出现结束符”的
        # 半条消息才需要受缓冲上限约束，完整帧会在 pop_messages 中立即取走。
        if len(self._buf) > MAX_BUFFER_BYTES and b"\x00" not in self._buf:
            raise ValueError("receive buffer exceeded limit")

    def pop_messages(self):
        """逐个产出已完整到达的 UTF-8 消息。"""
        while True:
            end = self._buf.find(b"\x00")
            if end < 0:
                return

            raw = bytes(self._buf[:end])
            del self._buf[:end + 1]

            # 跳过定长帧里的连续 0 填充
            while self._buf[:1] == b"\x00":
                del self._buf[:1]

            if not raw:
                continue

            text = raw.decode(ENCODING, errors="replace").strip("\r\n")
            if text:
                yield text
