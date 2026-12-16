"""Interoperability test for the original-style native client UI."""

from __future__ import annotations

import ctypes
import hashlib
import os
import socket
import subprocess
import sys
import time
from ctypes import wintypes
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
REPO = ROOT.parent
EXE = ROOT / "ChatRoom-x86.exe"
SERVER = REPO / "RoomServer" / "server.py"
USER32 = ctypes.WinDLL("user32", use_last_error=True)
ENUM_PROC = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)

USER32.EnumWindows.argtypes = [ENUM_PROC, wintypes.LPARAM]
USER32.EnumChildWindows.argtypes = [wintypes.HWND, ENUM_PROC, wintypes.LPARAM]
USER32.GetWindowThreadProcessId.argtypes = [
    wintypes.HWND,
    ctypes.POINTER(wintypes.DWORD),
]
USER32.GetClassNameW.argtypes = [wintypes.HWND, wintypes.LPWSTR, ctypes.c_int]
USER32.GetDlgItem.argtypes = [wintypes.HWND, ctypes.c_int]
USER32.GetDlgItem.restype = wintypes.HWND
USER32.GetDlgCtrlID.argtypes = [wintypes.HWND]
USER32.GetDlgCtrlID.restype = ctypes.c_int
USER32.SendMessageW.argtypes = [
    wintypes.HWND,
    wintypes.UINT,
    wintypes.WPARAM,
    wintypes.LPARAM,
]
USER32.SendMessageW.restype = wintypes.LPARAM
USER32.PostMessageW.argtypes = [
    wintypes.HWND,
    wintypes.UINT,
    wintypes.WPARAM,
    wintypes.LPARAM,
]

WM_SETTEXT = 0x000C
WM_CLOSE = 0x0010
WM_LBUTTONDOWN = 0x0201
WM_KEYDOWN = 0x0100
WM_CHAR = 0x0102
MK_LBUTTON = 0x0001
VK_RETURN = 0x0D
BM_CLICK = 0x00F5


def find_window(pid: int, class_name: str) -> int:
    found: list[int] = []

    @ENUM_PROC
    def callback(hwnd: int, _: int) -> bool:
        owner = wintypes.DWORD()
        USER32.GetWindowThreadProcessId(hwnd, ctypes.byref(owner))
        if owner.value == pid:
            name = ctypes.create_unicode_buffer(128)
            USER32.GetClassNameW(hwnd, name, len(name))
            if name.value == class_name:
                found.append(hwnd)
        return True

    USER32.EnumWindows(callback, 0)
    return found[-1] if found else 0


def find_child(window: int, control_id: int, class_name: str) -> int:
    found: list[int] = []

    @ENUM_PROC
    def callback(hwnd: int, _: int) -> bool:
        name = ctypes.create_unicode_buffer(128)
        USER32.GetClassNameW(hwnd, name, len(name))
        if name.value == class_name and USER32.GetDlgCtrlID(hwnd) == control_id:
            found.append(hwnd)
        return True

    USER32.EnumChildWindows(window, callback, 0)
    return found[-1] if found else 0


def wait_for(predicate, timeout: float = 6.0, label: str = "condition"):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        value = predicate()
        if value:
            return value
        time.sleep(0.03)
    raise AssertionError(f"Timed out waiting for {label}")


def click(window: int, x: int, y: int, post: bool = False) -> None:
    method = USER32.PostMessageW if post else USER32.SendMessageW
    method(window, WM_LBUTTONDOWN, MK_LBUTTON, (y << 16) | (x & 0xFFFF))


def type_text(window: int, text: str) -> None:
    data = text.encode("utf-16-le")
    for index in range(0, len(data), 2):
        code = int.from_bytes(data[index : index + 2], "little")
        USER32.SendMessageW(window, WM_CHAR, code, 0)


def press_enter(window: int) -> None:
    USER32.SendMessageW(window, WM_KEYDOWN, VK_RETURN, 0)


def complete_open_dialog(pid: int, file_name: str) -> None:
    dialog = wait_for(lambda: find_window(pid, "#32770"), label="open dialog")
    edit = find_child(dialog, 0x47C, "Edit")
    if not edit:
        raise AssertionError("open dialog filename edit not found")
    buffer = ctypes.create_unicode_buffer(file_name)
    USER32.SendMessageW(edit, WM_SETTEXT, 0, ctypes.addressof(buffer))
    USER32.SendMessageW(USER32.GetDlgItem(dialog, 1), BM_CLICK, 0, 0)
    wait_for(
        lambda: find_window(pid, "#32770") == 0,
        timeout=4,
        label="open dialog to close",
    )


class ProtocolStream:
    def __init__(self, sock: socket.socket):
        self.sock = sock
        self.pending = bytearray()

    def receive(self, timeout: float = 4.0, skip_prefix: tuple[str, ...] = ()) -> str:
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            while self.pending[:1] == b"\0":
                del self.pending[:1]
            end = self.pending.find(b"\0")
            if end >= 0:
                value = bytes(self.pending[:end]).decode("utf-8")
                del self.pending[: end + 1]
                if value and not value.startswith(skip_prefix):
                    return value
            self.sock.settimeout(max(0.05, deadline - time.monotonic()))
            try:
                chunk = self.sock.recv(65536)
            except socket.timeout:
                continue
            if not chunk:
                raise ConnectionError("server closed connection")
            self.pending.extend(chunk)
        raise AssertionError("timed out waiting for protocol message")


def send(sock: socket.socket, text: str) -> None:
    sock.sendall(text.encode("utf-8") + b"\0")


def wait_prefix(stream: ProtocolStream, prefix: str, timeout: float = 5.0) -> str:
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        value = stream.receive(
            timeout=max(0.05, deadline - time.monotonic()),
            skip_prefix=("&pong=",),
        )
        if value.startswith(prefix):
            return value
    raise AssertionError(f"did not receive {prefix!r}")


def compile_download_harness() -> Path:
    toolchain = Path(os.environ.get("MINGW32_BIN", r"C:\msys64\mingw32\bin"))
    output = ROOT / "build" / "client_download_harness.exe"
    environment = os.environ.copy()
    environment["PATH"] = str(toolchain) + os.pathsep + environment["PATH"]
    subprocess.run(
        [
            str(toolchain / "gcc.exe"),
            "-m32",
            "-std=c11",
            "-O2",
            "-D_WIN32_WINNT=0x0601",
            "-DUNICODE",
            "-D_UNICODE",
            "-municode",
            str(ROOT / "tests" / "client_download_harness.c"),
            str(ROOT / "src" / "common.c"),
            "-o",
            str(output),
            "-municode",
            "-lws2_32",
            "-ladvapi32",
        ],
        check=True,
        env=environment,
    )
    return output


def main() -> int:
    server = subprocess.Popen(
        [
            sys.executable,
            str(SERVER),
            "--name",
            "Python互通房间",
            "--no-broadcast",
        ],
        cwd=str(SERVER.parent),
        stdout=subprocess.DEVNULL,
        stderr=subprocess.STDOUT,
    )
    native = None
    socket_handle = None
    upload_path = ROOT / f"smoke-native-upload-{os.getpid()}.bin"
    download_path = ROOT / f"smoke-native-download-{os.getpid()}.bin"
    upload_path.unlink(missing_ok=True)
    download_path.unlink(missing_ok=True)
    try:
        wait_for(
            lambda: socket.socket().connect_ex(("127.0.0.1", 6510)) == 0,
            label="Python RoomServer",
        )
        startup = subprocess.STARTUPINFO()
        startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
        startup.wShowWindow = 0
        native = subprocess.Popen([str(EXE)], cwd=str(ROOT), startupinfo=startup)
        window = wait_for(lambda: find_window(native.pid, "ChatRoomNativeWindow"))
        click(window, 420, 272)  # 加入聊天室
        click(window, 580, 17)  # 手动连接
        type_text(window, "127.0.0.1:6510")
        press_enter(window)
        type_text(window, "NativeUser")
        press_enter(window)
        time.sleep(0.5)

        socket_handle = socket.create_connection(("127.0.0.1", 6510), timeout=2)
        messages = ProtocolStream(socket_handle)
        send(socket_handle, "&name=Peer")
        send(socket_handle, "&cap=file1")
        notice = wait_prefix(messages, "&coly=Peer已加入")
        assert notice == "&coly=Peer已加入"

        send(socket_handle, "Peer:发给原生客户端")
        time.sleep(0.2)
        type_text(window, "客户端发送成功")
        press_enter(window)
        deadline = time.monotonic() + 4
        sent = False
        while time.monotonic() < deadline and not sent:
            try:
                value = messages.receive(
                    timeout=0.4,
                    skip_prefix=(
                        "&hello=",
                        "&pong=",
                        "&count=",
                        "&coly=",
                        "&roominfo=",
                    ),
                )
            except AssertionError:
                continue
            if value == "NativeUser:客户端发送成功":
                sent = True
        assert sent

        upload_path.write_bytes(
            b"native client upload over dedicated socket\0" * 1500
        )
        upload_digest = hashlib.sha256(upload_path.read_bytes()).hexdigest()
        click(window, 517, 369, post=True)
        complete_open_dialog(native.pid, upload_path.name)
        file_notice = wait_prefix(messages, "&file=")
        file_parts = file_notice[len("&file=") :].split("|")
        assert file_parts[1] == upload_path.name
        assert file_parts[4] == upload_digest

        payload = b"native client file metadata interoperability\0" * 1024
        digest = hashlib.sha256(payload).hexdigest()
        send(socket_handle, f"&fileoffer=peer.bin|{len(payload)}|{digest}")
        file_ok = wait_prefix(messages, "&fileok=")
        file_id, token = file_ok[len("&fileok=") :].split("|", 1)
        peer_upload = socket.create_connection(("127.0.0.1", 6510), timeout=2)
        peer_upload.sendall(f"&up={file_id}|{token}\0".encode("utf-8") + payload)
        peer_upload.close()
        peer_notice = wait_prefix(messages, "&file=")
        assert peer_notice.split("|", 1)[0] == f"&file={file_id}"

        harness = compile_download_harness()
        subprocess.run(
            [str(harness), file_id, str(len(payload)), digest, str(download_path)],
            check=True,
            timeout=12,
        )
        assert download_path.read_bytes() == payload
        print(
            "PASS: original-style client UI + Python server "
            "(chat/upload/download)"
        )
        return 0
    finally:
        if socket_handle is not None:
            socket_handle.close()
        if native is not None:
            try:
                window = find_window(native.pid, "ChatRoomNativeWindow")
                if window:
                    USER32.PostMessageW(window, WM_CLOSE, 0, 0)
                native.wait(timeout=4)
            except Exception:
                native.kill()
        upload_path.unlink(missing_ok=True)
        download_path.unlink(missing_ok=True)
        server.terminate()
        try:
            server.wait(timeout=4)
        except subprocess.TimeoutExpired:
            server.kill()


if __name__ == "__main__":
    sys.exit(main())
