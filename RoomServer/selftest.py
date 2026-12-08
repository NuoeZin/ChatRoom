#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""ChatRoom v2.4 服务端自检，不依赖 GameMaker 或 Android。"""

import hashlib
import socket
import sys
import threading
import time
from urllib.parse import quote

from room.config import load_config
from room.protocol import FRAME_SIZE
from room.server import ChatRoomServer


ROOM_NAME = "自检房间"
_READERS = {}


def pick_free_port(kind=socket.SOCK_STREAM):
    sock = socket.socket(socket.AF_INET, kind)
    sock.bind(("127.0.0.1", 0))
    port = sock.getsockname()[1]
    sock.close()
    return port


def send_frame(sock, text):
    payload = text.encode("utf-8") + b"\x00"
    assert len(payload) <= FRAME_SIZE
    sock.sendall(payload + b"\x00" * (FRAME_SIZE - len(payload)))


def send_text(sock, text):
    sock.sendall(text.encode("utf-8") + b"\x00")


class MessageReader:
    def __init__(self, sock):
        self.sock = sock
        self.buf = b""

    def receive(self, timeout=3.0):
        self.sock.settimeout(timeout)
        while True:
            end = self.buf.find(b"\x00")
            if end >= 0:
                raw = self.buf[:end]
                self.buf = self.buf[end + 1 :].lstrip(b"\x00")
                if raw:
                    return raw.decode("utf-8", errors="replace")
                continue
            chunk = self.sock.recv(65536)
            if not chunk:
                return None
            self.buf += chunk


def receive(sock, timeout=3.0):
    reader = _READERS.get(sock)
    if reader is None:
        reader = MessageReader(sock)
        _READERS[sock] = reader
    return reader.receive(timeout)


def connect_retry(port, timeout=5.0):
    deadline = time.time() + timeout
    while time.time() < deadline:
        try:
            sock = socket.create_connection(("127.0.0.1", port), timeout=1.0)
            sock.settimeout(3.0)
            _READERS[sock] = MessageReader(sock)
            return sock
        except OSError:
            time.sleep(0.05)
    raise RuntimeError("服务器未在预期时间内开始监听")


def check(condition, label):
    print("  [{}] {}".format("通过" if condition else "失败", label))
    return bool(condition)


def register(sock, name, expect_hello=True):
    send_text(sock, "&name=" + name)
    hello = receive(sock) if expect_hello else "&hello=v24"
    joined = receive(sock)
    count = receive(sock)
    info = receive(sock)
    return hello, joined, count, info


def test_main_protocol():
    tcp_port = pick_free_port(socket.SOCK_STREAM)
    udp_port = pick_free_port(socket.SOCK_DGRAM)
    udp_listener = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    udp_listener.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    udp_listener.bind(("", udp_port))
    udp_listener.settimeout(4.0)

    server = ChatRoomServer(
        ROOM_NAME,
        port=tcp_port,
        broadcast_port=udp_port,
        interval=0.5,
        room_password="",
        file_enabled=True,
    )
    threading.Thread(target=server.start, daemon=True).start()

    ok = True
    clients = []
    try:
        probe = connect_retry(tcp_port)
        send_text(probe, "&discover=1")
        discovered = receive(probe)
        probe.close()
        ok &= check(
            discovered == "&sern={}|0|{}|{}|0|1".format(
                ROOM_NAME, tcp_port, server.room_id
            ),
            "TCP 发现探测返回完整房间信息",
        )

        alice = connect_retry(tcp_port)
        clients.append(alice)
        send_text(alice, "&name=   ")
        ok &= check(receive(alice) == "&hello=v24", "新连接收到 hello")
        ok &= check(receive(alice).startswith("&nameerr="), "空昵称被拒绝")

        hello, joined, count, info = register(alice, "Alice", expect_hello=False)
        ok &= check(hello == "&hello=v24", "Alice 收到 hello")
        ok &= check(joined == "&coly=Alice已加入", "Alice 收到加入通知")
        ok &= check(count == "&count=1", "Alice 收到准确在线人数")
        ok &= check(info.startswith("&roominfo=file=1"), "Alice 收到房间能力")

        send_text(alice, "&ping=selftest")
        ok &= check(receive(alice) == "&pong=selftest", "心跳应答正常")

        bob = connect_retry(tcp_port)
        clients.append(bob)
        _, joined_bob, count_bob, info_bob = register(bob, "Bob")
        ok &= check(receive(alice) == "&coly=Bob已加入", "Alice 收到 Bob 加入")
        ok &= check(receive(alice) == "&count=2", "成员加入后广播最新人数")
        ok &= check(joined_bob == "&coly=Bob已加入", "Bob 收到自己加入")
        ok &= check(count_bob == "&count=2", "Bob 收到准确人数")
        ok &= check(info_bob.startswith("&roominfo=file=1"), "Bob 收到文件能力")

        # 服务端重写发送者，客户端伪造系统消息只能成为普通聊天文本。
        send_text(alice, "Fake:&coly=管理员已加入")
        expected = "Alice:&coly=管理员已加入"
        ok &= check(receive(alice) == expected, "伪造发送者被服务器纠正")
        ok &= check(receive(bob) == expected, "其他客户端收到纠正后的发送者")
        send_text(alice, "&coly=管理员已加入")
        try:
            unexpected = receive(bob, 0.5)
            ok &= check(False, "伪造系统命令被丢弃：{}".format(unexpected))
        except socket.timeout:
            ok &= check(True, "伪造系统命令被丢弃")

        duplicate = connect_retry(tcp_port)
        clients.append(duplicate)
        send_text(duplicate, "&name=Alice")
        ok &= check(receive(duplicate) == "&hello=v24", "重名连接收到 hello")
        ok &= check(receive(duplicate).startswith("&nameerr="), "重名昵称被明确拒绝")

        send_text(alice, "&cap=file1")
        send_text(bob, "&cap=file1")
        content = b"ChatRoom v2.4 file payload\nsecond line\n"
        digest = hashlib.sha256(content).hexdigest()
        file_name = quote("演示 文件.txt", safe="")
        send_text(
            alice,
            "&fileoffer={}|{}|{}".format(file_name, len(content), digest),
        )
        offer = receive(alice)
        ok &= check(offer.startswith("&fileok="), "服务器接受文件上传请求")
        file_id, token = offer[8:].split("|", 1)

        upload = socket.create_connection(("127.0.0.1", tcp_port), timeout=3.0)
        upload.sendall(
            ("&up={}|{}".format(file_id, token)).encode("utf-8") + b"\x00"
        )
        upload.sendall(content)
        upload.close()

        file_event = receive(bob)
        alice_file_event = receive(alice)
        file_up_ok = receive(alice)
        ok &= check(
            file_event.startswith("&file={}|".format(file_id)),
            "文件广播包含随机文件 ID",
        )
        ok &= check(
            alice_file_event.startswith("&file={}|".format(file_id)),
            "上传方也收到文件广播",
        )
        ok &= check(file_up_ok == "&fileupok=" + file_id, "上传方收到完成通知")

        download = socket.create_connection(("127.0.0.1", tcp_port), timeout=3.0)
        download.sendall(("&down=" + file_id).encode("utf-8") + b"\x00")
        chunks = []
        while True:
            chunk = download.recv(65536)
            if not chunk:
                break
            chunks.append(chunk)
        download.close()
        downloaded = b"".join(chunks)
        ok &= check(downloaded == content, "下载文件内容与上传完全一致")
        ok &= check(
            hashlib.sha256(downloaded).hexdigest() == digest,
            "下载文件 SHA-256 校验一致",
        )

        bob.close()
        clients.remove(bob)
        ok &= check(receive(alice) == "&coly=Bob已离开", "Alice 收到 Bob 离开")
        ok &= check(receive(alice) == "&count=1", "成员离开后广播最新人数")

        try:
            packet, _ = udp_listener.recvfrom(4096)
            text = packet.split(b"\x00", 1)[0].decode("utf-8", errors="replace")
            ok &= check(
                text.startswith("&sern={}|".format(ROOM_NAME)),
                "UDP 发现报文格式正确",
            )
            ok &= check(text.endswith("|0|1"), "发现报文包含密码与文件能力")
        except socket.timeout:
            print("  [警告] 未收到 UDP 广播（可能被防火墙拦截）")
    finally:
        for client in clients:
            try:
                client.close()
            except OSError:
                pass
        udp_listener.close()
        server.stop()
    return ok


def test_password():
    tcp_port = pick_free_port(socket.SOCK_STREAM)
    server = ChatRoomServer(
        "密码房间",
        port=tcp_port,
        broadcast_enabled=False,
        room_password="secret",
        file_enabled=False,
    )
    threading.Thread(target=server.start, daemon=True).start()
    client = None
    ok = True
    try:
        client = connect_retry(tcp_port)
        send_text(client, "&ping=boot")
        ok &= check(receive(client) == "&hello=v24", "密码房间发送 hello")
        ok &= check(receive(client) == "&authreq=1", "密码房间发送认证请求")
        ok &= check(receive(client) == "&pong=boot", "匿名心跳仍可用")
        send_text(client, "&name=Early")
        try:
            message = receive(client, 0.5)
            ok &= check(False, "认证前不能注册昵称：{}".format(message))
        except socket.timeout:
            ok &= check(True, "认证前不能注册昵称")
        send_text(client, "&auth=wrong")
        ok &= check(receive(client).startswith("&autherr="), "错误密码被拒绝")
        send_text(client, "&auth=secret")
        ok &= check(receive(client) == "&authok=1", "正确密码通过认证")
        send_text(client, "&name=Secure")
        ok &= check(receive(client) == "&coly=Secure已加入", "认证后可以进入房间")
    finally:
        if client is not None:
            client.close()
        server.stop()
    return ok


def test_max_users():
    tcp_port = pick_free_port(socket.SOCK_STREAM)
    server = ChatRoomServer(
        "限流房间",
        port=tcp_port,
        broadcast_enabled=False,
        max_users=1,
        file_enabled=False,
    )
    threading.Thread(target=server.start, daemon=True).start()
    first = second = None
    ok = True
    try:
        first = connect_retry(tcp_port)
        register(first, "A")
        try:
            second = connect_retry(tcp_port)
            send_text(second, "&name=B")
            try:
                response = receive(second, 1.0)
                ok &= check(response is None, "人数上限外的连接被关闭")
            except OSError:
                ok &= check(True, "人数上限外的连接被关闭")
        except RuntimeError:
            ok &= check(True, "人数上限外的连接被拒绝")
    finally:
        if first is not None:
            first.close()
        if second is not None:
            second.close()
        server.stop()
    return ok


def test_fixed_frame_compatibility():
    tcp_port = pick_free_port(socket.SOCK_STREAM)
    server = ChatRoomServer(
        "定长帧房间",
        port=tcp_port,
        broadcast_enabled=False,
        file_enabled=False,
    )
    threading.Thread(target=server.start, daemon=True).start()
    client = None
    ok = True
    try:
        client = connect_retry(tcp_port)
        send_frame(client, "&ping=windows")
        ok &= check(receive(client) == "&hello=v24", "定长帧连接收到 hello")
        ok &= check(receive(client) == "&pong=windows", "定长帧心跳正常")
        send_frame(client, "&name=Frame")
        ok &= check(receive(client) == "&coly=Frame已加入", "定长帧昵称注册成功")
        ok &= check(receive(client) == "&count=1", "定长帧连接收到人数")
        ok &= check(
            receive(client).startswith("&roominfo="),
            "定长帧连接收到房间能力",
        )
        send_frame(client, "Frame:hello")
        ok &= check(receive(client) == "Frame:hello", "定长帧聊天消息正常")
    finally:
        if client is not None:
            client.close()
        server.stop()
    return ok


def test_file_quota_reservation():
    tcp_port = pick_free_port(socket.SOCK_STREAM)
    server = ChatRoomServer(
        "文件配额房间",
        port=tcp_port,
        broadcast_enabled=False,
        file_enabled=True,
        max_file_mb=10,
        room_quota_mb=1,
    )
    threading.Thread(target=server.start, daemon=True).start()
    first = second = None
    ok = True
    digest = "0" * 64
    try:
        first = connect_retry(tcp_port)
        register(first, "QuotaA")
        second = connect_retry(tcp_port)
        register(second, "QuotaB")
        receive(first)
        receive(first)
        send_text(first, "&fileoffer=first.bin|700000|" + digest)
        ok &= check(
            receive(first).startswith("&fileok="),
            "首个上传任务预留文件空间",
        )
        send_text(
            second, "&fileoffer=second.bin|700000|" + digest
        )
        ok &= check(
            receive(second).startswith("&fileno="),
            "待上传文件计入房间空间配额",
        )
        send_text(first, "&fileoffer=third.bin|1|" + digest)
        ok &= check(
            receive(first).startswith("&fileno="),
            "同一连接不能并行提交上传任务",
        )
    finally:
        if first is not None:
            first.close()
        if second is not None:
            second.close()
        server.stop()
    return ok


def test_room_closed_notification():
    tcp_port = pick_free_port(socket.SOCK_STREAM)
    server = ChatRoomServer(
        "关闭通知房间",
        port=tcp_port,
        broadcast_enabled=False,
        file_enabled=False,
    )
    threading.Thread(target=server.start, daemon=True).start()
    client = None
    ok = True
    try:
        client = connect_retry(tcp_port)
        register(client, "CloseTest")
        server.stop()
        ok &= check(
            receive(client) == "&roomclosed=1",
            "服务器关闭时通知在线客户端",
        )
    finally:
        if client is not None:
            client.close()
        server.stop()
    return ok


def main():
    print("[配置] 当前 config.json:")
    cfg = load_config()
    print(
        "  房间名称={}  TCP={}  UDP={}  广播={}  文件={}  人数上限={}".format(
            cfg.room_name,
            cfg.port,
            cfg.broadcast_port,
            "开启" if cfg.broadcast_enabled else "关闭",
            "开启" if cfg.file_enabled else "关闭",
            "不限" if cfg.max_users <= 0 else cfg.max_users,
        )
    )
    ok = True
    ok &= test_main_protocol()
    ok &= test_password()
    ok &= test_max_users()
    ok &= test_fixed_frame_compatibility()
    ok &= test_file_quota_reservation()
    ok &= test_room_closed_notification()
    print()
    print("自检全部通过。" if ok else "自检存在失败项。")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
