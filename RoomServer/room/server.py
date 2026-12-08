"""聊天室服务器核心实现。"""

from __future__ import annotations

import hashlib
import queue
import secrets
import shutil
import socket
import tempfile
import threading
import time
from dataclasses import dataclass
from pathlib import Path

from .protocol import (
    BROADCAST_ADDR,
    ENCODING,
    MAX_BUFFER_BYTES,
    MAX_HANDSHAKE_BYTES,
    MAX_MESSAGE_BYTES,
    MessageBuffer,
    decode_file_name,
    encode_file_name,
    encode_frame,
    sanitize_name,
    sanitize_room_name,
)

_ID_CHARS = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"


class Client:
    """一个已连接的聊天客户端。"""

    __slots__ = (
        "sock",
        "addr",
        "name",
        "buf",
        "send_queue",
        "sender_thread",
        "authenticated",
        "file_capable",
        "auth_failures",
        "connected_at",
        "last_seen",
        "closed",
    )

    def __init__(self, sock, addr, authenticated=False):
        self.sock = sock
        self.addr = addr
        self.name = None
        self.buf = MessageBuffer()
        self.send_queue = queue.Queue(maxsize=64)
        self.sender_thread = None
        self.authenticated = authenticated
        self.file_capable = False
        self.auth_failures = 0
        self.connected_at = time.monotonic()
        self.last_seen = self.connected_at
        self.closed = False


@dataclass
class PendingUpload:
    file_id: str
    token: str
    client: Client
    name: str
    size: int
    sha256: str
    created_at: float


@dataclass
class SharedFile:
    file_id: str
    name: str
    size: int
    sha256: str
    sender: str
    path: Path
    created_at: float


class ChatRoomServer:
    """局域网聊天室服务器。"""

    def __init__(
        self,
        room_name,
        port=6510,
        broadcast_port=6511,
        interval=1.0,
        max_users=0,
        broadcast_enabled=True,
        room_password="",
        file_enabled=True,
        max_file_mb=10,
        room_quota_mb=100,
        file_ttl_min=30,
        max_files=20,
        message_log_enabled=True,
    ):
        self.room_name = sanitize_room_name(room_name)
        self.port = port
        self.broadcast_port = broadcast_port
        self.interval = max(0.2, float(interval))
        self.max_users = max(0, int(max_users))
        self.broadcast_enabled = bool(broadcast_enabled)
        self.room_password = str(room_password or "")[:128]
        self.file_enabled = bool(file_enabled) and max(0, int(max_file_mb)) > 0
        self.max_file_bytes = max(0, int(max_file_mb)) * 1024 * 1024
        self.room_quota_bytes = max(0, int(room_quota_mb)) * 1024 * 1024
        self.file_ttl_seconds = max(1, int(file_ttl_min)) * 60
        self.max_files = max(0, int(max_files))
        self.message_log_enabled = bool(message_log_enabled)
        self.room_id = "".join(secrets.choice(_ID_CHARS) for _ in range(20))

        self.clients = []
        self.lock = threading.RLock()
        self.running = True
        self._stopped = False

        self.tcp_socket = None
        self.udp_socket = None
        self._discovery_event = threading.Event()
        self._maintenance_event = threading.Event()
        self._print_lock = threading.Lock()

        self._pending_uploads = {}
        self._files = {}
        self._file_dir = (
            Path(tempfile.mkdtemp(prefix="chatroom-v24-"))
            if self.file_enabled
            else None
        )
        self._maintenance_thread = None

    # ==================== 启动 / 停止 ====================

    def start(self):
        """启动服务器并阻塞在 accept 循环中。"""
        self._start_tcp()
        if self.broadcast_enabled:
            self._start_udp()
            threading.Thread(
                target=self._broadcast_loop, daemon=True, name="discovery"
            ).start()
        if self.file_enabled:
            self._maintenance_thread = threading.Thread(
                target=self._maintenance_loop, daemon=True, name="file-maintenance"
            )
            self._maintenance_thread.start()

        self._print_banner()
        try:
            self._accept_loop()
        except KeyboardInterrupt:
            self._log("\n正在关闭服务器...")
        finally:
            self.stop()

    def stop(self):
        """关闭所有套接字、连接和临时文件。"""
        if self._stopped:
            return
        self._stopped = True
        self.running = False
        self._discovery_event.set()
        self._maintenance_event.set()

        with self.lock:
            clients = list(self.clients)
            self.clients.clear()
            pending = list(self._pending_uploads.values())
            self._pending_uploads.clear()
            self._files.clear()

        for item in pending:
            self._close_client(item.client, "待上传文件已取消")
        for client in clients:
            if client.name:
                try:
                    client.sock.sendall(b"&roomclosed=1\x00")
                except OSError:
                    pass
            self._close_client(client, "服务器关闭")

        for sock in (self.tcp_socket, self.udp_socket):
            if sock is not None:
                try:
                    sock.close()
                except OSError:
                    pass

        if self._file_dir is not None:
            shutil.rmtree(self._file_dir, ignore_errors=True)
        self._log("服务器已关闭。")

    def _start_tcp(self):
        self.tcp_socket = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        self.tcp_socket.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        try:
            self.tcp_socket.bind(("0.0.0.0", self.port))
        except OSError as exc:
            print("[错误] 无法绑定 TCP 端口 {}：{}".format(self.port, exc))
            print("提示：可能已有服务器（GameMaker 或另一个 server.py）占用该端口。")
            raise SystemExit(1)
        self.tcp_socket.listen(20)
        self.tcp_socket.settimeout(1.0)

    def _start_udp(self):
        self.udp_socket = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.udp_socket.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
        self.udp_socket.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)

    def _print_banner(self):
        limit = "不限" if self.max_users <= 0 else str(self.max_users)
        print()
        print("=" * 58)
        print("            ChatRoom 聊天室服务器 v2.4")
        print("  房间名称 : {}".format(self.room_name))
        print("  TCP 端口 : {}   (客户端连接)".format(self.port))
        if self.broadcast_enabled:
            print("  UDP 端口 : {}   (局域网广播)".format(self.broadcast_port))
        else:
            print("  UDP 广播 : 已关闭")
        print("  房间密码 : {}".format("已设置" if self.room_password else "无"))
        print(
            "  文件分享 : {}".format(
                "开启（单文件 {} MB）".format(self.max_file_bytes // 1024 // 1024)
                if self.file_enabled
                else "关闭"
            )
        )
        print("  人数上限 : {}".format(limit))
        for ip in _local_ipv4_addresses():
            print("  本机地址 : {}".format(ip))
        print("=" * 58)
        print("等待客户端连接... (Ctrl+C 退出)")
        print()

    # ==================== 连接处理 ====================

    def _registered_count(self):
        with self.lock:
            return sum(1 for client in self.clients if client.name)

    def _accept_loop(self):
        while self.running:
            try:
                conn, addr = self.tcp_socket.accept()
            except socket.timeout:
                continue
            except OSError:
                if self.running:
                    self._log("[警告] accept 暂时失败，继续监听")
                    time.sleep(0.1)
                    continue
                break

            with self.lock:
                registered = sum(1 for client in self.clients if client.name)
                too_many = self.max_users > 0 and registered >= self.max_users
                too_many_pending = (
                    self.max_users > 0
                    and len(self.clients) >= self.max_users + 10
                )

            if too_many or too_many_pending:
                self._log("[拒绝] {}:{}  人数已达上限 {}".format(
                    addr[0], addr[1], self.max_users))
                try:
                    conn.close()
                except OSError:
                    pass
                continue

            try:
                conn.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
                conn.settimeout(30.0)
            except OSError:
                try:
                    conn.close()
                except OSError:
                    pass
                continue

            client = Client(conn, addr, authenticated=not self.room_password)
            self._log("[连接] {}:{}".format(addr[0], addr[1]))
            threading.Thread(
                target=self._client_loop,
                args=(client,),
                daemon=True,
                name="client-{}".format(addr[1]),
            ).start()
            self._discovery_event.set()

    def _client_loop(self, client):
        first_data = bytearray()
        try:
            # 第一条完整消息决定这是聊天连接，还是文件上传/下载连接。
            while self.running and not client.closed:
                data = client.sock.recv(65536)
                if not data:
                    return
                client.last_seen = time.monotonic()
                first_data.extend(data)
                nul_at = first_data.find(b"\x00")
                if nul_at < 0:
                    if len(first_data) > MAX_BUFFER_BYTES:
                        self._drop_client(client, "接收缓冲超限")
                        return
                    continue

                first = first_data[:nul_at].decode(
                    ENCODING, errors="replace"
                ).strip("\r\n")
                remainder = bytes(first_data[nul_at + 1 :])
                if first == "&discover=1":
                    self._send_raw_transfer(client, self._discovery_message())
                    return
                if first.startswith("&up=") or first.startswith("&down="):
                    self._handle_transfer(client, first, remainder)
                    return

                # 聊天连接在完成类型识别后才进入广播和发送队列。
                with self.lock:
                    self.clients.append(client)
                sender = threading.Thread(
                    target=self._sender_loop,
                    args=(client,),
                    daemon=True,
                    name="sender-{}".format(client.addr[1]),
                )
                client.sender_thread = sender
                sender.start()
                self._send_to_client(client, "&hello=v24")
                if not client.authenticated:
                    self._send_to_client(client, "&authreq=1")
                client.buf.feed(bytes(first_data))
                break

            for text in client.buf.pop_messages():
                if not self._handle_message(client, text):
                    return

            while self.running and not client.closed:
                try:
                    data = client.sock.recv(65536)
                except socket.timeout:
                    self._drop_client(client, "30 秒无活动")
                    return
                except OSError:
                    return
                if not data:
                    return
                client.last_seen = time.monotonic()
                client.buf.feed(data)
                for text in client.buf.pop_messages():
                    if not self._handle_message(client, text):
                        return
        except ValueError:
            self._drop_client(client, "接收缓冲超限")
        except OSError:
            pass
        finally:
            self._drop_client(client, "连接结束")

    def _handle_message(self, client, text):
        """处理一条聊天消息；返回 False 表示应立即断开。"""
        if "\x00" in text or "\r" in text or "\n" in text:
            return True
        if len(text.encode(ENCODING, errors="replace")) > MAX_MESSAGE_BYTES:
            return True

        if text.startswith("&ping="):
            self._send_to_client(client, "&pong=" + text[6:])
            return True

        if not client.authenticated:
            if text.startswith("&auth="):
                password = text[6:]
                if secrets.compare_digest(password, self.room_password):
                    client.authenticated = True
                    client.auth_failures = 0
                    self._send_to_client(client, "&authok=1")
                else:
                    client.auth_failures += 1
                    self._send_to_client(client, "&autherr=房间密码错误")
                    if client.auth_failures >= 3:
                        return False
            elif text.startswith("&"):
                return True
            else:
                self._send_to_client(client, "&autherr=请先输入房间密码")
            return True

        if client.name is None:
            if text.startswith("&name="):
                name = sanitize_name(text[6:])
                if not name:
                    self._send_to_client(client, "&nameerr=昵称不能为空")
                    return True
                duplicate = False
                full = False
                with self.lock:
                    duplicate = any(
                        other.name and other.name.casefold() == name.casefold()
                        for other in self.clients
                        if other is not client
                    )
                    full = (
                        self.max_users > 0
                        and sum(1 for other in self.clients if other.name) >= self.max_users
                    )
                    if not duplicate and not full:
                        client.name = name
                        online = sum(1 for other in self.clients if other.name)
                if duplicate:
                    self._send_to_client(client, "&nameerr=昵称已被使用，请重填")
                    return True
                if full:
                    self._send_to_client(client, "&nameerr=房间人数已满")
                    return True

                self._log("[加入] {} ({})  在线 {} 人".format(
                    name, client.addr[0], online))
                self._print_members()
                self._broadcast("&coly={}已加入".format(name))
                self._broadcast_count()
                self._send_room_info(client)
                self._discovery_event.set()
                return True
            if text.startswith("&"):
                return True
            self._send_to_client(client, "&nameerr=请先设置昵称")
            return True

        if text.startswith("&"):
            if text.startswith("&cap=file1"):
                if self.file_enabled:
                    client.file_capable = True
                return True
            if text.startswith("&fileoffer="):
                self._handle_file_offer(client, text[11:])
                return True
            return True

        colon = text.find(":")
        content = text[colon + 1 :] if colon >= 0 else text
        if not content:
            return True
        payload = "{}:{}".format(client.name, content)
        self._broadcast(payload)
        if self.message_log_enabled:
            self._log("[消息] {}: {}".format(client.addr[0], payload))
        return True

    def _send_room_info(self, client):
        self._send_to_client(
            client,
            "&roominfo=file={},password={}".format(
                1 if self.file_enabled else 0,
                1 if self.room_password else 0,
            ),
        )

    def _broadcast_count(self):
        self._broadcast("&count={}".format(self._registered_count()))

    def _sender_loop(self, client):
        while not client.closed:
            try:
                text = client.send_queue.get(timeout=1.0)
            except queue.Empty:
                continue
            if text is None:
                return
            frame = encode_frame(text)
            try:
                client.sock.sendall(frame)
            except OSError:
                self._drop_client(client, "发送失败")
                return

    def _send_to_client(self, client, text):
        if client.closed:
            return
        try:
            client.send_queue.put_nowait(text)
        except queue.Full:
            self._drop_client(client, "发送队列已满")

    def _broadcast(self, text, file_capable_only=False):
        with self.lock:
            clients = [
                client
                for client in self.clients
                if client.name and (not file_capable_only or client.file_capable)
            ]
        for client in clients:
            self._send_to_client(client, text)

    def _close_client(self, client, reason):
        if client.closed:
            return
        client.closed = True
        try:
            client.sock.shutdown(socket.SHUT_RDWR)
        except OSError:
            pass
        try:
            client.sock.close()
        except OSError:
            pass
        try:
            client.send_queue.put_nowait(None)
        except queue.Full:
            pass
        self._log("[断开] {}:{} - {}".format(
            client.addr[0], client.addr[1], reason))

    def _drop_client(self, client, reason):
        with self.lock:
            was_present = client in self.clients
            if was_present:
                self.clients.remove(client)
            name = client.name
            for file_id, pending in list(self._pending_uploads.items()):
                if pending.client is client:
                    del self._pending_uploads[file_id]

        self._close_client(client, reason)
        if not was_present:
            return
        if name:
            self._log("[离开] {} ({})".format(name, client.addr[0]))
            self._print_members()
            self._broadcast("&coly={}已离开".format(name))
            self._broadcast_count()
        self._discovery_event.set()

    # ==================== 文件分享 ====================

    def _handle_file_offer(self, client, raw):
        if not self.file_enabled:
            self._send_to_client(client, "&fileno=房间未开启文件分享")
            return
        parts = raw.split("|", 2)
        if len(parts) < 2:
            self._send_to_client(client, "&fileno=文件信息不完整")
            return
        name = decode_file_name(parts[0])
        try:
            size = int(parts[1])
        except ValueError:
            size = -1
        supplied_hash = parts[2].strip().lower() if len(parts) >= 3 else ""
        if not name:
            self._send_to_client(client, "&fileno=文件名无效")
            return
        if size <= 0 or size > self.max_file_bytes:
            self._send_to_client(client, "&fileno=超过单文件大小限制")
            return
        if supplied_hash and (
            len(supplied_hash) != 64
            or any(ch not in "0123456789abcdef" for ch in supplied_hash)
        ):
            self._send_to_client(client, "&fileno=文件校验值无效")
            return

        self._cleanup_expired_files()
        with self.lock:
            if any(p.client is client for p in self._pending_uploads.values()):
                self._send_to_client(client, "&fileno=已有上传任务")
                return
            if len(self._files) + len(self._pending_uploads) >= self.max_files:
                self._send_to_client(client, "&fileno=房间文件数量已达上限")
                return
            used = (
                sum(item.size for item in self._files.values())
                + sum(item.size for item in self._pending_uploads.values())
            )
            if used + size > self.room_quota_bytes:
                self._send_to_client(client, "&fileno=房间文件空间不足")
                return
            file_id = secrets.token_hex(12)
            token = secrets.token_urlsafe(24)
            self._pending_uploads[file_id] = PendingUpload(
                file_id=file_id,
                token=token,
                client=client,
                name=name,
                size=size,
                sha256=supplied_hash,
                created_at=time.monotonic(),
            )
        self._send_to_client(client, "&fileok={}|{}".format(file_id, token))

    def _handle_transfer(self, client, handshake, remainder):
        if handshake.startswith("&down="):
            file_id = handshake[6:].strip()
            with self.lock:
                item = self._files.get(file_id)
            if item is None:
                return
            try:
                with item.path.open("rb") as source:
                    while True:
                        chunk = source.read(64 * 1024)
                        if not chunk:
                            break
                        client.sock.sendall(chunk)
            except OSError:
                pass
            return

        try:
            file_id, token = handshake[4:].split("|", 1)
        except ValueError:
            return
        with self.lock:
            pending = self._pending_uploads.get(file_id)
            if pending is None:
                return
            if not secrets.compare_digest(pending.token, token):
                return
            del self._pending_uploads[file_id]

        if self._file_dir is None:
            return
        target = self._file_dir / (pending.file_id + ".bin")
        digest = hashlib.sha256()
        received = 0
        try:
            with target.open("wb") as sink:
                if remainder:
                    chunk = remainder[: pending.size]
                    sink.write(chunk)
                    digest.update(chunk)
                    received += len(chunk)
                while received < pending.size:
                    chunk = client.sock.recv(
                        min(64 * 1024, pending.size - received)
                    )
                    if not chunk:
                        break
                    sink.write(chunk)
                    digest.update(chunk)
                    received += len(chunk)
        except OSError:
            received = -1

        actual_hash = digest.hexdigest()
        if received != pending.size or (
            pending.sha256
            and not secrets.compare_digest(actual_hash, pending.sha256)
        ):
            try:
                target.unlink()
            except OSError:
                pass
            self._send_to_client(
                pending.client, "&fileno=文件上传不完整或校验失败"
            )
            return

        item = SharedFile(
            file_id=pending.file_id,
            name=pending.name,
            size=pending.size,
            sha256=actual_hash,
            sender=pending.client.name or "访客",
            path=target,
            created_at=time.monotonic(),
        )
        with self.lock:
            self._files[item.file_id] = item
        self._broadcast(
            "&file={}|{}|{}|{}|{}".format(
                item.file_id,
                encode_file_name(item.name),
                item.size,
                encode_file_name(item.sender),
                item.sha256,
            ),
            file_capable_only=True,
        )
        self._send_to_client(pending.client, "&fileupok=" + item.file_id)
        if self.message_log_enabled:
            self._log("[文件] {} 上传 {} ({} bytes)".format(
                item.sender, item.name, item.size))

    def _send_raw_transfer(self, client, text):
        try:
            client.sock.sendall(text.encode(ENCODING) + b"\x00")
        except OSError:
            pass

    def _cleanup_expired_files(self):
        now = time.monotonic()
        with self.lock:
            expired = [
                item
                for item in self._files.values()
                if now - item.created_at > self.file_ttl_seconds
            ]
            for item in expired:
                del self._files[item.file_id]
        for item in expired:
            try:
                item.path.unlink()
            except OSError:
                pass
            self._broadcast("&filedel=" + item.file_id, file_capable_only=True)

    def _maintenance_loop(self):
        while self.running:
            self._maintenance_event.wait(30.0)
            self._maintenance_event.clear()
            if not self.running:
                break
            self._cleanup_expired_files()
            now = time.monotonic()
            with self.lock:
                for file_id, pending in list(self._pending_uploads.items()):
                    if now - pending.created_at > 120:
                        del self._pending_uploads[file_id]

    # ==================== 发现广播 ====================

    def _broadcast_loop(self):
        self._send_discovery()
        while self.running:
            self._discovery_event.wait(self.interval)
            self._discovery_event.clear()
            if not self.running:
                break
            self._send_discovery()

    def _send_discovery(self):
        if not self.broadcast_enabled or self.udp_socket is None:
            return
        data = self._discovery_message().encode(
            ENCODING, errors="replace"
        ) + b"\x00"
        try:
            self.udp_socket.sendto(data, (BROADCAST_ADDR, self.broadcast_port))
        except OSError as exc:
            self._log("[广播] 发送失败：{}".format(exc))

    def _discovery_message(self):
        return "&sern={}|{}|{}|{}|{}|{}".format(
            self.room_name,
            self._registered_count(),
            self.port,
            self.room_id,
            1 if self.room_password else 0,
            1 if self.file_enabled else 0,
        )

    # ==================== 控制台输出 ====================

    def _print_members(self):
        with self.lock:
            members = [(c.name, c.addr[0]) for c in self.clients if c.name]
        with self._print_lock:
            print("--- 在线成员 ({}) ---".format(len(members)))
            for index, (name, ip) in enumerate(members, 1):
                print("  {:2d}. {}  ({})".format(index, name, ip))
            print("-" * 30, flush=True)

    def _log(self, message):
        if self._stopped and message != "服务器已关闭。":
            return
        with self._print_lock:
            print(str(message).replace("\r", " ").replace("\n", " "), flush=True)


def _local_ipv4_addresses():
    """获取本机局域网 IPv4 地址，便于用户告知其他机器。"""
    addresses = set()
    try:
        host = socket.gethostname()
        for info in socket.getaddrinfo(host, None, socket.AF_INET):
            addresses.add(info[4][0])
    except OSError:
        pass
    addresses.discard("127.0.0.1")
    return sorted(addresses)
