"""Drive the original-style 640x400 UI and test the embedded native server."""

from __future__ import annotations

import ctypes
import hashlib
import socket
import subprocess
import sys
import time
from ctypes import wintypes
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
EXE = ROOT / "ChatRoom-x86.exe"
USER32 = ctypes.WinDLL("user32", use_last_error=True)
ENUM_PROC = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
USER32.EnumWindows.argtypes = [ENUM_PROC, wintypes.LPARAM]
USER32.GetWindowThreadProcessId.argtypes = [
    wintypes.HWND,
    ctypes.POINTER(wintypes.DWORD),
]
USER32.GetClassNameW.argtypes = [wintypes.HWND, wintypes.LPWSTR, ctypes.c_int]
USER32.SendMessageW.argtypes = [
    wintypes.HWND,
    wintypes.UINT,
    wintypes.WPARAM,
    wintypes.LPARAM,
]
USER32.SendMessageW.restype = wintypes.LPARAM

WM_CLOSE = 0x0010
WM_LBUTTONDOWN = 0x0201
WM_KEYDOWN = 0x0100
WM_CHAR = 0x0102
MK_LBUTTON = 0x0001
VK_RETURN = 0x0D


def find_main_window(pid: int) -> int:
    found: list[int] = []

    @ENUM_PROC
    def callback(hwnd: int, _: int) -> bool:
        owner = wintypes.DWORD()
        USER32.GetWindowThreadProcessId(hwnd, ctypes.byref(owner))
        if owner.value == pid:
            name = ctypes.create_unicode_buffer(128)
            USER32.GetClassNameW(hwnd, name, len(name))
            if name.value == "ChatRoomNativeWindow":
                found.append(hwnd)
        return True

    USER32.EnumWindows(callback, 0)
    return found[0] if found else 0


def wait_for(predicate, timeout: float = 5.0, label: str = "condition"):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        value = predicate()
        if value:
            return value
        time.sleep(0.03)
    raise AssertionError(f"Timed out waiting for {label}")


def click(window: int, x: int, y: int) -> None:
    point = (y << 16) | (x & 0xFFFF)
    USER32.SendMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, point)


def press_enter(window: int) -> None:
    USER32.SendMessageW(window, WM_KEYDOWN, VK_RETURN, 0)


def type_text(window: int, text: str) -> None:
    data = text.encode("utf-16-le")
    for index in range(0, len(data), 2):
        code = int.from_bytes(data[index : index + 2], "little")
        USER32.SendMessageW(window, WM_CHAR, code, 0)


class ProtocolStream:
    def __init__(self, sock: socket.socket):
        self.sock = sock
        self.pending = bytearray()

    def receive(self, timeout: float = 4.0) -> str:
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            while self.pending[:1] == b"\0":
                del self.pending[:1]
            end = self.pending.find(b"\0")
            if end >= 0:
                value = bytes(self.pending[:end]).decode("utf-8")
                del self.pending[: end + 1]
                if value:
                    return value
            try:
                chunk = self.sock.recv(65536)
            except socket.timeout:
                continue
            if not chunk:
                raise ConnectionError("server closed connection")
            self.pending.extend(chunk)
        raise AssertionError("timed out waiting for protocol message")


def wait_message(stream: ProtocolStream, prefix: str, timeout: float = 4.0) -> str:
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        value = stream.receive(timeout=max(0.05, deadline - time.monotonic()))
        if value.startswith(prefix):
            return value
    raise AssertionError(f"did not receive prefix {prefix!r}")


def send(sock: socket.socket, text: str) -> None:
    sock.sendall(text.encode("utf-8") + b"\0")


def connect() -> tuple[socket.socket, ProtocolStream]:
    sock = socket.create_connection(("127.0.0.1", 6510), timeout=2)
    sock.settimeout(0.15)
    return sock, ProtocolStream(sock)


def main() -> int:
    startup = subprocess.STARTUPINFO()
    startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
    startup.wShowWindow = 0
    process = subprocess.Popen([str(EXE)], cwd=str(ROOT), startupinfo=startup)
    try:
        window = wait_for(lambda: find_main_window(process.pid), label="ChatRoom")
        click(window, 215, 272)  # 创建聊天室
        type_text(window, "自动测试房间")
        press_enter(window)
        wait_for(lambda: window and process.poll() is None, label="server screen")

        wait_for(
            lambda: socket.socket().connect_ex(("127.0.0.1", 6510)) == 0,
            label="TCP 6510",
        )
        probe, _ = connect()
        send(probe, "&discover=1")
        discovery = b""
        while b"\0" not in discovery:
            discovery += probe.recv(4096)
        probe.close()
        discovery_text = discovery.split(b"\0", 1)[0].decode("utf-8")
        assert discovery_text.startswith("&sern=自动测试房间|0|6510|")
        assert discovery_text.endswith("|1")

        chat, messages = connect()
        send(chat, "&ping=boot")
        assert wait_message(messages, "&hello=") == "&hello=v24"
        assert wait_message(messages, "&pong=boot") == "&pong=boot"
        send(chat, "&name=Tester")
        assert wait_message(messages, "&coly=") == "&coly=Tester已加入"
        assert wait_message(messages, "&count=") == "&count=1"
        assert wait_message(messages, "&roominfo=") == "&roominfo=file=1"
        send(chat, "&cap=file1")
        send(chat, "ignored:hello native room")
        assert wait_message(messages, "Tester:") == "Tester:hello native room"
        fixed_payload = "fixed-room-message".encode("utf-8") + b"\0"
        chat.sendall(fixed_payload + b"\0" * (10000 - len(fixed_payload)))
        assert wait_message(messages, "Tester:") == "Tester:fixed-room-message"

        payload = b"ChatRoom x86 cross-process file test\0" * 2048
        digest = hashlib.sha256(payload).hexdigest()
        send(chat, f"&fileoffer=smoke%20file.bin|{len(payload)}|{digest}")
        file_ok = wait_message(messages, "&fileok=")
        file_id, token = file_ok[len("&fileok=") :].split("|", 1)
        upload = socket.create_connection(("127.0.0.1", 6510), timeout=2)
        upload.sendall(f"&up={file_id}|{token}\0".encode("utf-8") + payload)
        upload.close()
        file_notice = wait_message(messages, "&file=")
        parts = file_notice[len("&file=") :].split("|")
        assert parts[0] == file_id and parts[1] == "smoke%20file.bin"
        assert parts[4] == digest
        assert wait_message(messages, "&fileupok=") == f"&fileupok={file_id}"

        download = socket.create_connection(("127.0.0.1", 6510), timeout=2)
        download.sendall(f"&down={file_id}\0".encode("utf-8"))
        received = bytearray()
        while len(received) < len(payload):
            chunk = download.recv(65536)
            if not chunk:
                break
            received.extend(chunk)
        download.close()
        assert bytes(received) == payload
        chat.close()
        print("PASS: original-style UI -> embedded server discovery/chat/files")
        return 0
    finally:
        try:
            window = find_main_window(process.pid)
            if window:
                USER32.SendMessageW(window, WM_CLOSE, 0, 0)
            process.wait(timeout=5)
        except Exception:
            process.kill()


if __name__ == "__main__":
    sys.exit(main())
