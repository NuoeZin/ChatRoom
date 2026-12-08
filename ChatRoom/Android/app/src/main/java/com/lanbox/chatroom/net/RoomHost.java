package com.lanbox.chatroom.net;

import android.content.ContentResolver;
import android.content.Context;
import android.database.Cursor;
import android.net.Uri;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.provider.OpenableColumns;

import com.lanbox.chatroom.model.ChatMessage;
import com.lanbox.chatroom.model.Member;

import java.io.BufferedInputStream;
import java.io.BufferedOutputStream;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.DatagramPacket;
import java.net.DatagramSocket;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.ServerSocket;
import java.net.Socket;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;
import java.util.UUID;
import java.util.concurrent.ArrayBlockingQueue;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.CopyOnWriteArrayList;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.RejectedExecutionException;

public final class RoomHost implements AutoCloseable {
    public interface Listener {
        void onSnapshot(Snapshot snapshot);

        void onMessage(ChatMessage message);
    }

    public interface FileListener {
        void onProgress(String name, int percent);

        void onFinished(String message);

        void onFailed(String message);
    }

    public static final class Snapshot {
        public final String roomName;
        public final String roomId;
        public final List<Member> members;
        public final List<String> localAddresses;
        public final long uptimeMillis;
        public final boolean running;
        public final boolean fileEnabled;

        Snapshot(String roomName, String roomId, List<Member> members,
                 List<String> localAddresses, long uptimeMillis, boolean running,
                 boolean fileEnabled) {
            this.roomName = roomName;
            this.roomId = roomId;
            this.members = members;
            this.localAddresses = localAddresses;
            this.uptimeMillis = uptimeMillis;
            this.running = running;
            this.fileEnabled = fileEnabled;
        }

        public int onlineCount() {
            return members.size();
        }
    }

    private static final class ClientConnection {
        final Socket socket;
        final String address;
        final InputStream input;
        final OutputStream output;
        final ArrayBlockingQueue<String> sendQueue = new ArrayBlockingQueue<>(64);
        volatile String name;
        volatile boolean authenticated;
        volatile boolean fileCapable;
        volatile boolean closed;
        volatile long lastSeen = SystemClock.elapsedRealtime();

        ClientConnection(Socket socket, InputStream input, OutputStream output,
                         boolean authenticated) {
            this.socket = socket;
            this.address = socket.getInetAddress().getHostAddress();
            this.input = input;
            this.output = output;
            this.authenticated = authenticated;
        }

        boolean enqueue(String message) {
            if (closed) {
                return false;
            }
            if (!sendQueue.offer(message)) {
                close();
                return false;
            }
            return true;
        }

        void close() {
            closed = true;
            try {
                socket.close();
            } catch (IOException ignored) {
            }
        }
    }

    private static final class PendingUpload {
        final String id;
        final String token;
        final ClientConnection client;
        final String name;
        final long size;
        final String sha256;
        final long createdAt = SystemClock.elapsedRealtime();

        PendingUpload(String id, String token, ClientConnection client,
                      String name, long size, String sha256) {
            this.id = id;
            this.token = token;
            this.client = client;
            this.name = name;
            this.size = size;
            this.sha256 = sha256;
        }
    }

    private static final class SharedFile {
        final String id;
        final String name;
        final long size;
        final String sha256;
        final String sender;
        final File file;
        final long createdAt = SystemClock.elapsedRealtime();

        SharedFile(String id, String name, long size, String sha256,
                   String sender, File file) {
            this.id = id;
            this.name = name;
            this.size = size;
            this.sha256 = sha256;
            this.sender = sender;
            this.file = file;
        }
    }

    private static final long MAX_FILE_BYTES = 10L * 1024 * 1024;
    private static final long MAX_TOTAL_BYTES = 100L * 1024 * 1024;
    private static final int MAX_FILES = 20;

    private final String roomName;
    private final String roomId;
    private final boolean fileEnabled;
    private final String password;
    private final File fileDirectory;
    private final Handler mainHandler = new Handler(Looper.getMainLooper());
    private final Set<ClientConnection> clients = ConcurrentHashMap.newKeySet();
    private final CopyOnWriteArrayList<ChatMessage> history = new CopyOnWriteArrayList<>();
    private final CopyOnWriteArrayList<Listener> listeners = new CopyOnWriteArrayList<>();
    private final Map<String, PendingUpload> pendingUploads = new ConcurrentHashMap<>();
    private final Map<String, SharedFile> files = new ConcurrentHashMap<>();
    private final ExecutorService fileExecutor = Executors.newCachedThreadPool(r -> {
        Thread thread = new Thread(r, "chatroom-host-file");
        thread.setDaemon(true);
        return thread;
    });
    private final long startedAt = SystemClock.elapsedRealtime();
    private volatile boolean running;
    private volatile boolean hostPresent;
    private ServerSocket serverSocket;
    private DatagramSocket broadcastSocket;
    private Thread acceptThread;
    private Thread broadcastThread;
    private Thread maintenanceThread;

    public RoomHost(Context context, String roomName, boolean fileEnabled,
                    String password) {
        String value = roomName == null ? "" : roomName.trim();
        this.roomName = Protocol.sanitizeRoomName(value);
        this.roomId = Protocol.roomId();
        this.fileEnabled = fileEnabled;
        String secret = password == null ? "" : password.trim();
        this.password = secret.length() > 128 ? secret.substring(0, 128) : secret;
        this.fileDirectory = new File(context.getCacheDir(), "chatroom_files");
        if (fileEnabled) {
            fileDirectory.mkdirs();
        }
    }

    public void start() throws IOException {
        if (running) {
            return;
        }

        serverSocket = new ServerSocket();
        serverSocket.setReuseAddress(true);
        serverSocket.bind(new InetSocketAddress(Protocol.DEFAULT_PORT), 20);
        serverSocket.setSoTimeout(1000);

        broadcastSocket = new DatagramSocket();
        broadcastSocket.setBroadcast(true);
        running = true;

        acceptThread = new Thread(this::acceptLoop, "chatroom-host-accept");
        acceptThread.setDaemon(true);
        acceptThread.start();

        broadcastThread = new Thread(this::broadcastLoop, "chatroom-host-broadcast");
        broadcastThread.setDaemon(true);
        broadcastThread.start();

        maintenanceThread = new Thread(this::maintenanceLoop, "chatroom-host-files");
        maintenanceThread.setDaemon(true);
        maintenanceThread.start();
        notifySnapshot();
    }

    public void addListener(Listener listener) {
        if (listener == null) {
            return;
        }
        listeners.addIfAbsent(listener);
        Listener current = listener;
        mainHandler.post(() -> current.onSnapshot(snapshot()));
    }

    public void removeListener(Listener listener) {
        listeners.remove(listener);
    }

    public List<ChatMessage> getHistory() {
        return new ArrayList<>(history);
    }

    public Snapshot snapshot() {
        List<Member> members = new ArrayList<>();
        if (hostPresent) {
            members.add(new Member("房主（你）", NetworkUtils.primaryIpv4(), true));
        }
        List<ClientConnection> registered = new ArrayList<>();
        for (ClientConnection client : clients) {
            if (client.name != null && !client.name.isEmpty()) {
                registered.add(client);
            }
        }
        registered.sort((a, b) -> a.name.compareToIgnoreCase(b.name));
        for (ClientConnection client : registered) {
            members.add(new Member(client.name, client.address, false));
        }
        return new Snapshot(
                roomName,
                roomId,
                members,
                NetworkUtils.localIpv4Addresses(),
                Math.max(0, SystemClock.elapsedRealtime() - startedAt),
                running,
                fileEnabled
        );
    }

    public boolean isRunning() {
        return running;
    }

    public boolean isFileEnabled() {
        return fileEnabled;
    }

    public String getRoomName() {
        return roomName;
    }

    public String getRoomId() {
        return roomId;
    }

    public int registeredCount() {
        int count = hostPresent ? 1 : 0;
        for (ClientConnection client : clients) {
            if (client.name != null && !client.name.isEmpty()) {
                count++;
            }
        }
        return count;
    }

    public void sendAsHost(String nickname, String text) {
        String safeName = Protocol.sanitizeName(nickname);
        String safeText = text == null ? "" : text.trim();
        if (safeText.isEmpty()) {
            return;
        }
        String payload = safeName + ":" + safeText;
        broadcast(payload, false);
        appendMessage(ChatMessage.self(safeName, safeText));
    }

    public void setHostPresent(boolean present) {
        if (hostPresent == present) {
            return;
        }
        hostPresent = present;
        broadcastCount();
        notifySnapshot();
    }

    private void acceptLoop() {
        while (running) {
            try {
                Socket socket = serverSocket.accept();
                if (clients.size() >= 20) {
                    socket.close();
                    continue;
                }
                socket.setTcpNoDelay(true);
                Thread connection = new Thread(
                        () -> handleConnection(socket),
                        "chatroom-host-connection"
                );
                connection.setDaemon(true);
                connection.start();
            } catch (java.net.SocketTimeoutException ignored) {
            } catch (IOException error) {
                if (running) {
                    postError("房间监听暂时失败，正在重试");
                    try {
                        Thread.sleep(100);
                    } catch (InterruptedException interrupted) {
                        Thread.currentThread().interrupt();
                        return;
                    }
                } else {
                    return;
                }
            }
        }
    }

    private void handleConnection(Socket socket) {
        ClientConnection client = null;
        try {
            socket.setSoTimeout(10000);
            InputStream input = new BufferedInputStream(socket.getInputStream());
            OutputStream output = new BufferedOutputStream(socket.getOutputStream());
            String first = readFrame(input, 4096);
            if (first == null) {
                return;
            }
            if (first.startsWith("&up=") || first.startsWith("&down=")) {
                handleTransfer(socket, first);
                return;
            }

            client = new ClientConnection(socket, input, output, password.isEmpty());
            clients.add(client);
            ClientConnection active = client;
            Thread sender = new Thread(
                    () -> senderLoop(active),
                    "chatroom-host-sender"
            );
            sender.setDaemon(true);
            sender.start();

            client.enqueue("&hello=v24");
            if (!client.authenticated) {
                client.enqueue("&authreq=1");
            }
            handleClientMessage(client, first);
            socket.setSoTimeout(30000);

            Protocol.MessageStream stream = new Protocol.MessageStream();
            byte[] buffer = new byte[8192];
            int read;
            while (running && !client.closed
                    && (read = input.read(buffer)) >= 0) {
                client.lastSeen = SystemClock.elapsedRealtime();
                for (String message : stream.feed(buffer, read)) {
                    handleClientMessage(client, message);
                }
            }
        } catch (java.net.SocketTimeoutException error) {
            if (client != null && client.name != null) {
                disconnectClient(client);
            }
        } catch (IOException | IllegalStateException error) {
            // 连接关闭或消息缓冲超限，均按断开处理
        } finally {
            if (client != null) {
                disconnectClient(client);
            } else {
                try {
                    socket.close();
                } catch (IOException ignored) {
                }
            }
        }
    }

    private void senderLoop(ClientConnection client) {
        while (running && !client.closed) {
            try {
                String message = client.sendQueue.take();
                Protocol.write(client.output, message, false);
            } catch (InterruptedException error) {
                Thread.currentThread().interrupt();
                return;
            } catch (IOException error) {
                client.close();
                disconnectClient(client);
                return;
            }
        }
    }

    private void handleClientMessage(ClientConnection client, String message) {
        if (message == null || message.isEmpty()
                || message.indexOf('\r') >= 0 || message.indexOf('\n') >= 0
                || message.getBytes(StandardCharsets.UTF_8).length
                > Protocol.MAX_MESSAGE_BYTES) {
            return;
        }
        if (message.startsWith("&ping=")) {
            client.enqueue("&pong=" + message.substring(6));
            return;
        }

        if (!client.authenticated) {
            if (message.startsWith("&auth=")) {
                String provided = message.substring(6);
                if (constantTimeEquals(provided, password)) {
                    client.authenticated = true;
                    client.enqueue("&authok=1");
                } else {
                    client.enqueue("&autherr=房间密码错误");
                }
            }
            return;
        }

        if (client.name == null) {
            if (message.startsWith("&name=")) {
                String name = Protocol.sanitizeName(message.substring(6));
                if (name.isEmpty()) {
                    client.enqueue("&nameerr=昵称不能为空");
                    return;
                }
                for (ClientConnection other : clients) {
                    if (other != client && other.name != null
                            && other.name.equalsIgnoreCase(name)) {
                        client.enqueue("&nameerr=昵称已被使用，请重填");
                        return;
                    }
                }
                client.name = name;
                String notice = "&coly=" + name + "已加入";
                broadcast(notice, false);
                appendMessage(ChatMessage.system(name + "已加入"));
                broadcastCount();
                client.enqueue("&roominfo=file=" + (fileEnabled ? 1 : 0)
                        + ",password=" + (password.isEmpty() ? 0 : 1));
                notifySnapshot();
            }
            return;
        }

        if (message.startsWith("&")) {
            if (message.startsWith("&cap=file1")) {
                client.fileCapable = fileEnabled;
            } else if (message.startsWith("&fileoffer=")) {
                handleFileOffer(client, message.substring(11));
            }
            return;
        }

        int colon = message.indexOf(':');
        String content = colon < 0 ? message : message.substring(colon + 1);
        if (content.isEmpty()) {
            return;
        }
        String payload = client.name + ":" + content;
        broadcast(payload, false);
        appendMessage(ChatMessage.other(client.name, content));
    }

    private void disconnectClient(ClientConnection client) {
        if (!clients.remove(client)) {
            client.close();
            return;
        }
        client.close();
        pendingUploads.values().removeIf(item -> item.client == client);
        if (client.name != null && !client.name.isEmpty()) {
            String notice = "&coly=" + client.name + "已离开";
            broadcast(notice, false);
            appendMessage(ChatMessage.system(client.name + "已离开"));
            broadcastCount();
        }
        notifySnapshot();
    }

    private void broadcastLoop() {
        while (running) {
            broadcastDiscovery();
            try {
                Thread.sleep(1000);
            } catch (InterruptedException error) {
                Thread.currentThread().interrupt();
                return;
            }
        }
    }

    private void broadcastDiscovery() {
        DatagramSocket socket = broadcastSocket;
        if (socket == null || socket.isClosed()) {
            return;
        }
        String payload = "&sern=" + roomName + "|" + registeredCount() + "|"
                + Protocol.DEFAULT_PORT + "|" + roomId + "|"
                + (password.isEmpty() ? 0 : 1) + "|" + (fileEnabled ? 1 : 0);
        byte[] data = Protocol.smallFrame(payload);
        try {
            socket.send(new DatagramPacket(
                    data,
                    data.length,
                    InetAddress.getByName("255.255.255.255"),
                    Protocol.BROADCAST_PORT
            ));
        } catch (IOException ignored) {
        }
    }

    private void broadcastCount() {
        broadcast("&count=" + registeredCount(), false);
    }

    private void broadcast(String payload, boolean fileOnly) {
        if (!running) {
            return;
        }
        for (ClientConnection client : clients) {
            if (client.name != null && (!fileOnly || client.fileCapable)) {
                client.enqueue(payload);
            }
        }
    }

    private void handleFileOffer(ClientConnection client, String raw) {
        if (!fileEnabled) {
            client.enqueue("&fileno=房间未开启文件分享");
            return;
        }
        String[] fields = raw.split("\\|", 3);
        if (fields.length < 2) {
            client.enqueue("&fileno=文件信息不完整");
            return;
        }
        String name = Protocol.decodeFileName(fields[0]);
        long size;
        try {
            size = Long.parseLong(fields[1]);
        } catch (NumberFormatException error) {
            size = -1;
        }
        String hash = fields.length >= 3 ? fields[2].toLowerCase(Locale.ROOT) : "";
        if (name.isEmpty() || size <= 0 || size > MAX_FILE_BYTES) {
            client.enqueue("&fileno=超过单文件大小限制");
            return;
        }
        cleanupExpiredFiles();
        long used = 0;
        boolean busy = false;
        for (PendingUpload upload : pendingUploads.values()) {
            busy |= upload.client == client;
        }
        for (SharedFile file : files.values()) {
            used += file.size;
        }
        if (busy) {
            client.enqueue("&fileno=已有上传任务");
            return;
        }
        if (files.size() >= MAX_FILES) {
            client.enqueue("&fileno=房间文件数量已达上限");
            return;
        }
        if (used + size > MAX_TOTAL_BYTES) {
            client.enqueue("&fileno=房间文件空间不足");
            return;
        }
        String id = UUID.randomUUID().toString().replace("-", "");
        String token = UUID.randomUUID().toString().replace("-", "");
        pendingUploads.put(id, new PendingUpload(id, token, client, name, size, hash));
        client.enqueue("&fileok=" + id + "|" + token);
    }

    private void handleTransfer(Socket socket, String handshake) throws IOException {
        if (handshake.startsWith("&down=")) {
            SharedFile file = files.get(handshake.substring(6).trim());
            if (file == null) {
                return;
            }
            try (InputStream input = new FileInputStream(file.file)) {
                OutputStream output = socket.getOutputStream();
                byte[] chunk = new byte[64 * 1024];
                int read;
                while ((read = input.read(chunk)) >= 0) {
                    output.write(chunk, 0, read);
                }
                output.flush();
            }
            return;
        }

        String[] auth = handshake.substring(4).split("\\|", 2);
        if (auth.length < 2) {
            return;
        }
        PendingUpload pending = pendingUploads.remove(auth[0]);
        if (pending == null || !constantTimeEquals(pending.token, auth[1])
                || pending.client.closed) {
            return;
        }
        fileDirectory.mkdirs();
        File target = new File(fileDirectory, pending.id + ".bin");
        MessageDigest digest = sha256();
        long received = 0;
        try (OutputStream output = new BufferedOutputStream(
                new FileOutputStream(target), 64 * 1024)) {
            byte[] chunk = new byte[64 * 1024];
            while (received < pending.size) {
                int read = socket.getInputStream().read(
                        chunk,
                        0,
                        (int) Math.min(chunk.length, pending.size - received)
                );
                if (read < 0) {
                    break;
                }
                output.write(chunk, 0, read);
                digest.update(chunk, 0, read);
                received += read;
            }
        }
        String actualHash = hex(digest.digest());
        if (received != pending.size
                || (!pending.sha256.isEmpty()
                && !constantTimeEquals(pending.sha256, actualHash))) {
            target.delete();
            pending.client.enqueue("&fileno=文件上传不完整或校验失败");
            return;
        }
        SharedFile file = new SharedFile(
                pending.id,
                pending.name,
                pending.size,
                actualHash,
                pending.client.name,
                target
        );
        files.put(file.id, file);
        broadcast("&file=" + file.id + "|"
                + Protocol.encodeFileName(file.name) + "|"
                + file.size + "|"
                + Protocol.encodeFileName(file.sender) + "|"
                + file.sha256, true);
        appendMessage(ChatMessage.file(file.sender, new ChatMessage.FileAttachment(
                file.id, file.name, file.size, file.sha256
        )));
        pending.client.enqueue("&fileupok=" + file.id);
    }

    public void shareHostFile(Uri uri, ContentResolver resolver, FileListener listener) {
        if (!fileEnabled) {
            notifyFileFailed(listener, "当前房间未开启文件分享");
            return;
        }
        fileExecutor.execute(() -> {
            File target = null;
            try {
                FileInfo info = queryFileInfo(resolver, uri);
                if (info.size <= 0 || info.size > MAX_FILE_BYTES) {
                    throw new IOException("文件不能为空且不能超过 10 MB");
                }
                fileDirectory.mkdirs();
                String id = UUID.randomUUID().toString().replace("-", "");
                target = new File(fileDirectory, id + ".bin");
                MessageDigest digest = sha256();
                long copied = 0;
                try (InputStream input = new BufferedInputStream(
                        resolver.openInputStream(uri), 64 * 1024);
                     OutputStream output = new BufferedOutputStream(
                             new FileOutputStream(target), 64 * 1024)) {
                    byte[] chunk = new byte[64 * 1024];
                    int read;
                    while ((read = input.read(chunk)) >= 0) {
                        output.write(chunk, 0, read);
                        digest.update(chunk, 0, read);
                        copied += read;
                        notifyFileProgress(
                                listener,
                                info.name,
                                (int) (copied * 100 / Math.max(1, info.size))
                        );
                    }
                }
                if (copied != info.size) {
                    throw new IOException("文件大小发生变化");
                }
                SharedFile file = new SharedFile(
                        id,
                        info.name,
                        copied,
                        hex(digest.digest()),
                        "房主",
                        target
                );
                files.put(id, file);
                broadcast("&file=" + file.id + "|"
                        + Protocol.encodeFileName(file.name) + "|"
                        + file.size + "|"
                        + Protocol.encodeFileName(file.sender) + "|"
                        + file.sha256, true);
                appendMessage(ChatMessage.file("房主", new ChatMessage.FileAttachment(
                        file.id, file.name, file.size, file.sha256
                )));
                notifyFileFinished(listener, "文件分享完成");
                target = null;
            } catch (Exception error) {
                if (target != null) {
                    target.delete();
                }
                notifyFileFailed(listener, "文件分享失败：" + safeMessage(error));
            }
        });
    }

    public void downloadHostFile(ChatMessage.FileAttachment attachment, Uri destination,
                                 ContentResolver resolver, FileListener listener) {
        fileExecutor.execute(() -> {
            try {
                SharedFile file = files.get(attachment.id);
                if (file == null) {
                    throw new IOException("文件已过期或被清理");
                }
                MessageDigest digest = sha256();
                long copied = 0;
                try (InputStream input = new BufferedInputStream(
                        new FileInputStream(file.file), 64 * 1024);
                     OutputStream output = new BufferedOutputStream(
                             resolver.openOutputStream(destination), 64 * 1024)) {
                    if (output == null) {
                        throw new IOException("无法创建文件");
                    }
                    byte[] chunk = new byte[64 * 1024];
                    int read;
                    while ((read = input.read(chunk)) >= 0) {
                        output.write(chunk, 0, read);
                        digest.update(chunk, 0, read);
                        copied += read;
                        notifyFileProgress(
                                listener,
                                attachment.name,
                                (int) (copied * 100 / Math.max(1, file.size))
                        );
                    }
                }
                if (copied != file.size
                        || !constantTimeEquals(file.sha256, hex(digest.digest()))) {
                    throw new IOException("文件校验失败");
                }
                notifyFileFinished(listener, "文件已保存：" + file.name);
            } catch (Exception error) {
                notifyFileFailed(listener, "下载失败：" + safeMessage(error));
            }
        });
    }

    public void clearRoomFiles() {
        for (String id : files.keySet()) {
            files.remove(id);
            broadcast("&filedel=" + id, true);
        }
        deleteChildren(fileDirectory);
    }

    private void maintenanceLoop() {
        while (running) {
            try {
                Thread.sleep(30000);
                cleanupExpiredFiles();
            } catch (InterruptedException error) {
                Thread.currentThread().interrupt();
                return;
            }
        }
    }

    private void cleanupExpiredFiles() {
        long now = SystemClock.elapsedRealtime();
        for (Map.Entry<String, SharedFile> entry : files.entrySet()) {
            if (now - entry.getValue().createdAt > 30L * 60L * 1000L) {
                files.remove(entry.getKey());
                entry.getValue().file.delete();
                broadcast("&filedel=" + entry.getKey(), true);
            }
        }
        for (Map.Entry<String, PendingUpload> entry : pendingUploads.entrySet()) {
            if (now - entry.getValue().createdAt > 120000L) {
                pendingUploads.remove(entry.getKey());
            }
        }
    }

    private String readFrame(InputStream input, int limit) throws IOException {
        ByteArrayOutputStream frame = new ByteArrayOutputStream();
        while (frame.size() <= limit) {
            int value = input.read();
            if (value < 0) {
                return null;
            }
            if (value == 0) {
                if (frame.size() == 0) {
                    continue;
                }
                return frame.toString(StandardCharsets.UTF_8.name());
            }
            frame.write(value);
        }
        throw new IOException("handshake too large");
    }

    private void appendMessage(ChatMessage message) {
        history.add(message);
        while (history.size() > 500) {
            history.remove(0);
        }
        mainHandler.post(() -> {
            for (Listener listener : listeners) {
                listener.onMessage(message);
            }
        });
    }

    private void notifySnapshot() {
        Snapshot value = snapshot();
        mainHandler.post(() -> {
            for (Listener listener : listeners) {
                listener.onSnapshot(value);
            }
        });
    }

    private void postError(String text) {
        appendMessage(ChatMessage.system(text));
    }

    private static FileInfo queryFileInfo(ContentResolver resolver, Uri uri)
            throws IOException {
        String name = "";
        long size = -1;
        try (Cursor cursor = resolver.query(
                uri,
                new String[]{OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE},
                null,
                null,
                null
        )) {
            if (cursor != null && cursor.moveToFirst()) {
                int nameIndex = cursor.getColumnIndex(OpenableColumns.DISPLAY_NAME);
                int sizeIndex = cursor.getColumnIndex(OpenableColumns.SIZE);
                if (nameIndex >= 0) {
                    name = cursor.getString(nameIndex);
                }
                if (sizeIndex >= 0 && !cursor.isNull(sizeIndex)) {
                    size = cursor.getLong(sizeIndex);
                }
            }
        }
        if (name == null || name.trim().isEmpty()) {
            throw new IOException("无法读取文件名");
        }
        return new FileInfo(Protocol.decodeFileName(
                Protocol.encodeFileName(name.trim())
        ), size);
    }

    private static MessageDigest sha256() {
        try {
            return MessageDigest.getInstance("SHA-256");
        } catch (Exception error) {
            throw new IllegalStateException(error);
        }
    }

    private static String hex(byte[] data) {
        StringBuilder result = new StringBuilder(data.length * 2);
        for (byte value : data) {
            result.append(String.format(Locale.US, "%02x", value & 0xff));
        }
        return result.toString();
    }

    private static boolean constantTimeEquals(String left, String right) {
        byte[] a = (left == null ? "" : left).getBytes(StandardCharsets.UTF_8);
        byte[] b = (right == null ? "" : right).getBytes(StandardCharsets.UTF_8);
        return MessageDigest.isEqual(a, b);
    }

    private static String safeMessage(Exception error) {
        String message = error == null ? "" : error.getMessage();
        return message == null || message.isEmpty() ? "未知错误" : message;
    }

    private void notifyFileProgress(FileListener listener, String name, int percent) {
        if (listener != null) {
            int value = Math.max(0, Math.min(100, percent));
            mainHandler.post(() -> listener.onProgress(name, value));
        }
    }

    private void notifyFileFinished(FileListener listener, String message) {
        if (listener != null) {
            mainHandler.post(() -> listener.onFinished(message));
        }
    }

    private void notifyFileFailed(FileListener listener, String message) {
        if (listener != null) {
            mainHandler.post(() -> listener.onFailed(message));
        }
    }

    private static void deleteChildren(File directory) {
        File[] children = directory == null ? null : directory.listFiles();
        if (children == null) {
            return;
        }
        for (File child : children) {
            if (child.isDirectory()) {
                deleteChildren(child);
            }
            child.delete();
        }
    }

    private static final class FileInfo {
        final String name;
        final long size;

        FileInfo(String name, long size) {
            this.name = name;
            this.size = size;
        }
    }

    @Override
    public void close() {
        if (!running && serverSocket == null) {
            return;
        }
        running = false;
        hostPresent = false;
        try {
            if (serverSocket != null) {
                serverSocket.close();
            }
        } catch (IOException ignored) {
        }
        if (broadcastSocket != null) {
            broadcastSocket.close();
        }
        for (ClientConnection client : clients) {
            if (client.name != null && !client.closed) {
                try {
                    Protocol.write(client.output, "&roomclosed=1", false);
                    client.output.flush();
                } catch (IOException ignored) {
                }
            }
            client.close();
        }
        clients.clear();
        pendingUploads.clear();
        clearRoomFiles();
        fileExecutor.shutdownNow();
        notifySnapshot();
    }
}
