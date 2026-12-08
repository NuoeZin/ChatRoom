package com.lanbox.chatroom.net;

import android.content.ContentResolver;
import android.database.Cursor;
import android.net.Uri;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.provider.OpenableColumns;

import com.lanbox.chatroom.model.ChatMessage;

import java.io.BufferedInputStream;
import java.io.BufferedOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.InetSocketAddress;
import java.net.Socket;
import java.security.MessageDigest;
import java.util.Locale;
import java.util.concurrent.atomic.AtomicBoolean;
import java.util.concurrent.ConcurrentLinkedQueue;
import java.util.concurrent.Executors;
import java.util.concurrent.ScheduledExecutorService;
import java.util.concurrent.TimeUnit;

public final class RoomClient implements AutoCloseable {
    public interface Listener {
        void onConnected(int initialPlayers);

        void onCountChanged(int online);

        void onMessage(ChatMessage message);

        void onDisconnected(String reason);

        default void onPasswordRequired() {
        }

        default void onPasswordRejected(String reason) {
        }

        default void onNameRejected(String reason) {
        }

        default void onFileEnabledChanged(boolean enabled) {
        }

        default void onFileProgress(String name, int percent) {
        }

        default void onFileOperationFinished(String message) {
        }

        default void onFileOperationFailed(String message) {
        }
    }

    private final String host;
    private final int port;
    private final String nickname;
    private final String roomName;
    private final String roomId;
    private final int initialPlayers;
    private final Handler mainHandler = new Handler(Looper.getMainLooper());
    private final ConcurrentLinkedQueue<String> pendingEchoes = new ConcurrentLinkedQueue<>();
    private final Object writeLock = new Object();
    private final ScheduledExecutorService heartbeat =
            Executors.newSingleThreadScheduledExecutor(r -> {
                Thread thread = new Thread(r, "chatroom-heartbeat");
                thread.setDaemon(true);
                return thread;
            });
    private final java.util.concurrent.ExecutorService sender =
            Executors.newSingleThreadExecutor(r -> {
                Thread thread = new Thread(r, "chatroom-sender");
                thread.setDaemon(true);
                return thread;
            });
    private final java.util.concurrent.ExecutorService fileExecutor =
            Executors.newCachedThreadPool(r -> {
                Thread thread = new Thread(r, "chatroom-file");
                thread.setDaemon(true);
                return thread;
            });
    private volatile boolean running;
    private volatile boolean connected;
    private volatile boolean registrationSent;
    private volatile boolean roomReady;
    private volatile boolean fileEnabled;
    private volatile Socket socket;
    private volatile OutputStream output;
    private volatile long lastResponse;
    private volatile Listener listener;
    private volatile int online = 1;
    private final AtomicBoolean fileBusy = new AtomicBoolean(false);
    private volatile Uri pendingUploadUri;
    private volatile ContentResolver pendingUploadResolver;
    private volatile String pendingUploadName;
    private volatile long pendingUploadSize;
    private volatile String pendingUploadHash;
    private volatile Socket uploadTransferSocket;

    public RoomClient(String host, int port, String nickname, String roomName,
                      String roomId, int initialPlayers, Listener listener) {
        this.host = host;
        this.port = port;
        this.nickname = Protocol.sanitizeName(nickname);
        this.roomName = Protocol.sanitizeRoomName(roomName);
        this.roomId = roomId;
        this.initialPlayers = Math.max(0, initialPlayers);
        this.online = Math.max(1, initialPlayers);
        this.listener = listener;
    }

    public void start() {
        if (running) {
            return;
        }
        running = true;
        Thread connector = new Thread(this::connectAndRead, "chatroom-client");
        connector.setDaemon(true);
        connector.start();
    }

    private void connectAndRead() {
        try {
            Socket value = new Socket();
            value.connect(new InetSocketAddress(host, port), 4000);
            value.setTcpNoDelay(true);
            socket = value;
            output = value.getOutputStream();
            lastResponse = SystemClock.elapsedRealtime();
            connected = true;
            // 先发送心跳，让服务端知道这是聊天连接；服务端随即回 hello
            Protocol.write(output, "&ping=boot", false);
            postConnected();
            startHeartbeat();
            heartbeat.schedule(() -> registerIfReady(true), 700, TimeUnit.MILLISECONDS);

            Protocol.MessageStream stream = new Protocol.MessageStream();
            byte[] buffer = new byte[8192];
            try (InputStream input = value.getInputStream()) {
                int read;
                while (running && (read = input.read(buffer)) >= 0) {
                    lastResponse = SystemClock.elapsedRealtime();
                    try {
                        for (String message : stream.feed(buffer, read)) {
                            process(message);
                        }
                    } catch (IllegalStateException error) {
                        postDisconnected("服务器消息过长，连接已关闭");
                        break;
                    }
                }
            }
            if (running) {
                postDisconnected("与服务器的连接已断开");
            }
        } catch (IOException error) {
            if (running) {
                postDisconnected("无法连接到服务器，请返回后重试");
            }
        } finally {
            connected = false;
            closeSocket();
        }
    }

    private void startHeartbeat() {
        heartbeat.scheduleAtFixedRate(() -> {
            if (!running) {
                return;
            }
            if (SystemClock.elapsedRealtime() - lastResponse > 15000) {
                postDisconnected("服务器无响应");
                close();
                return;
            }
            try {
                sendRaw("&ping=" + SystemClock.elapsedRealtime());
            } catch (IOException ignored) {
                postDisconnected("与服务器的连接已断开");
                close();
            }
        }, 3, 3, TimeUnit.SECONDS);
    }

    private void process(String message) {
        if (message == null || message.isEmpty() || message.startsWith("&pong=")) {
            return;
        }
        if (message.startsWith("&hello=")) {
            roomReady = true;
            return;
        }
        if (message.startsWith("&authreq=")) {
            roomReady = true;
            postPasswordRequired();
            return;
        }
        if (message.startsWith("&authok=")) {
            registerIfReady(true);
            return;
        }
        if (message.startsWith("&autherr=")) {
            postPasswordRejected(message.substring(9));
            return;
        }
        if (message.startsWith("&nameerr=")) {
            registrationSent = false;
            postNameRejected(message.substring(9));
            return;
        }
        if (message.startsWith("&roominfo=")) {
            parseRoomInfo(message.substring(10));
            return;
        }
        if (message.startsWith("&sern=")) {
            return;
        }
        if (message.startsWith("&count=")) {
            try {
                online = Math.max(1, Integer.parseInt(message.substring(7).trim()));
                postCount();
            } catch (NumberFormatException ignored) {
            }
            return;
        }
        if (message.startsWith("&coly=")) {
            postMessage(ChatMessage.system(message.substring(6)));
            return;
        }
        if (message.startsWith("&file=")) {
            processFile(message.substring(6));
            return;
        }
        if (message.startsWith("&fileok=")) {
            processFileOk(message.substring(8));
            return;
        }
        if (message.startsWith("&fileno=")) {
            closeUploadTransferSocket();
            fileBusy.set(false);
            postFileOperationFailed(message.substring(8));
            return;
        }
        if (message.startsWith("&fileupok=")) {
            closeUploadTransferSocket();
            fileBusy.set(false);
            postFileOperationFinished("文件上传完成");
            return;
        }
        if (message.startsWith("&filedel=")) {
            return;
        }
        if (message.startsWith("&roomclosed=")) {
            postDisconnected("房主已经关闭房间");
            return;
        }

        // 未知的 & 命令必须先于冒号解析丢弃，避免文件协议被显示成聊天气泡
        if (message.startsWith("&")) {
            return;
        }

        String match = pendingEchoes.peek();
        if (match != null && match.equals(message)) {
            pendingEchoes.poll();
            return;
        }

        int colon = message.indexOf(':');
        if (colon > 0) {
            String sender = message.substring(0, colon);
            String text = message.substring(colon + 1);
            // 自发消息已经在发送线程本地显示；无论回显格式是否与预期完全一致，
            // 昵称唯一的服务器回显都不应再次显示
            if (sender.equals(nickname)) {
                if (match != null) pendingEchoes.poll();
                return;
            }
            postMessage(ChatMessage.other(sender, text));
        } else {
            postMessage(ChatMessage.other("访客", message));
        }
    }

    private void registerIfReady(boolean authenticated) {
        if (!connected || registrationSent || (!authenticated && !roomReady)) {
            return;
        }
        registrationSent = true;
        sender.execute(() -> {
            try {
                sendRaw("&name=" + nickname);
            } catch (IOException error) {
                registrationSent = false;
                postDisconnected("与服务器的连接已断开");
                close();
            }
        });
    }

    public void submitPassword(String password) {
        if (!connected) {
            return;
        }
        sender.execute(() -> {
            try {
                sendRaw("&auth=" + (password == null ? "" : password));
            } catch (IOException error) {
                postDisconnected("与服务器的连接已断开");
                close();
            }
        });
    }

    private void parseRoomInfo(String value) {
        for (String item : value.split(",")) {
            if (item.startsWith("file=")) {
                fileEnabled = "1".equals(item.substring(5));
                Listener target = listener;
                if (target != null) {
                    boolean enabled = fileEnabled;
                    mainHandler.post(() -> target.onFileEnabledChanged(enabled));
                }
                if (fileEnabled) {
                    sender.execute(() -> {
                        try {
                            sendRaw("&cap=file1");
                        } catch (IOException ignored) {
                        }
                    });
                }
            }
        }
    }

    private void processFile(String value) {
        String[] fields = value.split("\\|", 5);
        if (fields.length < 3) {
            return;
        }
        try {
            String senderName = fields.length >= 4
                    ? Protocol.decodeFileName(fields[3]) : "访客";
            String hash = fields.length >= 5 ? fields[4] : "";
            ChatMessage.FileAttachment attachment = new ChatMessage.FileAttachment(
                    fields[0],
                    Protocol.decodeFileName(fields[1]),
                    Long.parseLong(fields[2]),
                    hash
            );
            postMessage(ChatMessage.file(senderName, attachment));
        } catch (NumberFormatException ignored) {
        }
    }

    private void processFileOk(String value) {
        String[] fields = value.split("\\|", 2);
        Uri uri = pendingUploadUri;
        String name = pendingUploadName;
        long size = pendingUploadSize;
        String hash = pendingUploadHash;
        ContentResolver resolver = pendingUploadResolver;
        if (fields.length < 2 || uri == null || resolver == null || name == null || size <= 0) {
            fileBusy.set(false);
            postFileOperationFailed("上传状态丢失，请重新选择文件");
            return;
        }
        String fileId = fields[0];
        String token = fields[1];
        fileExecutor.execute(() ->
                performUpload(uri, resolver, name, size, hash, fileId, token));
    }

    public boolean sendMessage(String text) {
        String value = text == null ? "" : text.trim();
        if (value.isEmpty() || !connected) {
            return false;
        }
        String payload = nickname + ":" + value;
        pendingEchoes.add(payload);
        sender.execute(() -> {
            try {
                sendRaw(payload);
                postMessage(ChatMessage.self(nickname, value));
            } catch (IOException error) {
                pendingEchoes.remove(payload);
                postDisconnected("与服务器的连接已断开");
                close();
            }
        });
        return true;
    }

    public boolean isFileEnabled() {
        return fileEnabled;
    }

    public void uploadFile(Uri uri, ContentResolver resolver) {
        if (!connected || !fileEnabled) {
            postFileOperationFailed("当前房间未开启文件分享");
            return;
        }
        if (uri == null || !fileBusy.compareAndSet(false, true)) {
            if (uri != null) {
                postFileOperationFailed("已有文件任务正在进行");
            }
            return;
        }
        fileExecutor.execute(() -> {
            try {
                FileInfo info = queryFileInfo(resolver, uri);
                if (info.name.isEmpty() || info.size <= 0) {
                    throw new IOException("无法读取文件");
                }
                String hash = sha256(resolver.openInputStream(uri));
                pendingUploadUri = uri;
                pendingUploadResolver = resolver;
                pendingUploadName = info.name;
                pendingUploadSize = info.size;
                pendingUploadHash = hash;
                sender.execute(() -> {
                    try {
                        sendRaw("&fileoffer="
                                + Protocol.encodeFileName(info.name)
                                + "|" + info.size + "|" + hash);
                        postFileProgress(info.name, 0);
                    } catch (IOException error) {
                        fileBusy.set(false);
                        postFileOperationFailed("与服务器的连接已断开");
                    }
                });
            } catch (Exception error) {
                fileBusy.set(false);
                postFileOperationFailed("无法读取所选文件");
            }
        });
    }

    private void performUpload(Uri uri, ContentResolver resolver, String name, long size,
                               String expectedHash, String fileId, String token) {
        Socket transfer = new Socket();
        boolean completed = false;
        try {
            transfer.connect(new InetSocketAddress(host, port), 5000);
            transfer.setSoTimeout(30000);
            transfer.setTcpNoDelay(true);
            uploadTransferSocket = transfer;
            OutputStream stream = new BufferedOutputStream(transfer.getOutputStream(), 64 * 1024);
            Protocol.write(stream, "&up=" + fileId + "|" + token, false);
            MessageDigest digest = MessageDigest.getInstance("SHA-256");
            long written = 0;
            int lastPercent = -1;
            try (InputStream input = new BufferedInputStream(
                    resolver.openInputStream(uri), 64 * 1024)) {
                byte[] chunk = new byte[64 * 1024];
                int read;
                while ((read = input.read(chunk)) >= 0) {
                    if (written + read > size) {
                        throw new IOException("文件大小发生变化");
                    }
                    stream.write(chunk, 0, read);
                    digest.update(chunk, 0, read);
                    written += read;
                    int percent = (int) (written * 100 / Math.max(1, size));
                    if (percent != lastPercent) {
                        lastPercent = percent;
                        postFileProgress(name, percent);
                    }
                }
            }
            stream.flush();
            if (written != size
                    || !expectedHash.equalsIgnoreCase(hex(digest.digest()))) {
                throw new IOException("文件读取失败");
            }
            transfer.shutdownOutput();
            completed = true;
            // GameMaker 房主通过异步网络事件读取数据保留传输连接直到主聊天
            // 通道返回 &fileupok=，避免断开事件先于最后一个数据事件
            heartbeat.schedule(this::closeUploadTransferSocket, 10, TimeUnit.SECONDS);
        } catch (Exception error) {
            fileBusy.set(false);
            postFileOperationFailed("文件上传失败：" + safeMessage(error));
        } finally {
            if (!completed) {
                try {
                    transfer.close();
                } catch (IOException ignored) {
                }
            }
        }
    }

    private void closeUploadTransferSocket() {
        Socket transfer = uploadTransferSocket;
        uploadTransferSocket = null;
        if (transfer != null) {
            try {
                transfer.close();
            } catch (IOException ignored) {
            }
        }
    }

    public void downloadFile(ChatMessage.FileAttachment attachment,
                             Uri destination, ContentResolver resolver) {
        if (!connected || attachment == null || destination == null) {
            return;
        }
        fileExecutor.execute(() -> {
            Socket transfer = new Socket();
            long total = 0;
            String actualHash = "";
            Exception readError = null;
            try {
                transfer.connect(new InetSocketAddress(host, port), 5000);
                transfer.setSoTimeout(30000);
                Protocol.write(transfer.getOutputStream(), "&down=" + attachment.id, false);
                MessageDigest digest = MessageDigest.getInstance("SHA-256");
                int lastPercent = -1;
                InputStream input = null;
                OutputStream output = null;
                try {
                    input = new BufferedInputStream(transfer.getInputStream(), 64 * 1024);
                    output = new BufferedOutputStream(
                            resolver.openOutputStream(destination), 64 * 1024);
                    if (output == null) {
                        throw new IOException("无法创建下载文件");
                    }
                    byte[] chunk = new byte[64 * 1024];
                    int read;
                    while ((read = input.read(chunk)) >= 0) {
                        output.write(chunk, 0, read);
                        digest.update(chunk, 0, read);
                        total += read;
                        int percent = (int) (total * 100 / Math.max(1, attachment.size));
                        if (percent != lastPercent) {
                            lastPercent = percent;
                            postFileProgress(attachment.name, percent);
                        }
                    }
                    actualHash = hex(digest.digest());
                } catch (Exception error) {
                    readError = error;
                } finally {
                    if (output != null) {
                        try {
                            output.flush();
                            output.close();
                        } catch (IOException ignored) {
                            // SAF providers occasionally report a close error after committing the file.
                        }
                    }
                    if (input != null) {
                        try {
                            input.close();
                        } catch (IOException ignored) {
                        }
                    }
                }
                if (total != attachment.size) {
                    throw readError != null ? readError : new IOException("文件长度不一致");
                }
                if (!attachment.sha256.isEmpty()
                        && !attachment.sha256.equalsIgnoreCase(actualHash)) {
                    throw new IOException("文件校验失败");
                }
                postFileOperationFinished("文件已保存：" + attachment.name);
            } catch (Exception error) {
                String reason = readError != null ? safeMessage(readError) : safeMessage(error);
                postFileOperationFailed("下载失败：" + reason);
            } finally {
                try {
                    transfer.close();
                } catch (IOException ignored) {
                }
            }
        });
    }

    private void sendRaw(String text) throws IOException {
        synchronized (writeLock) {
            OutputStream stream = output;
            if (stream == null || !connected) {
                throw new IOException("Not connected");
            }
            Protocol.write(stream, text, false);
        }
    }

    private void postConnected() {
        Listener target = listener;
        if (target == null) {
            return;
        }
        int players = initialPlayers;
        mainHandler.post(() -> target.onConnected(players));
    }

    private void postCount() {
        Listener target = listener;
        if (target != null) {
            int value = online;
            mainHandler.post(() -> target.onCountChanged(value));
        }
    }

    private void postMessage(ChatMessage message) {
        Listener target = listener;
        if (target != null) {
            mainHandler.post(() -> target.onMessage(message));
        }
    }

    private void postPasswordRequired() {
        Listener target = listener;
        if (target != null) {
            mainHandler.post(target::onPasswordRequired);
        }
    }

    private void postPasswordRejected(String reason) {
        Listener target = listener;
        if (target != null) {
            mainHandler.post(() -> target.onPasswordRejected(reason));
        }
    }

    private void postNameRejected(String reason) {
        Listener target = listener;
        if (target != null) {
            mainHandler.post(() -> target.onNameRejected(reason));
        }
    }

    private void postFileProgress(String name, int percent) {
        Listener target = listener;
        if (target != null) {
            int value = Math.max(0, Math.min(100, percent));
            mainHandler.post(() -> target.onFileProgress(name, value));
        }
    }

    private void postFileOperationFinished(String message) {
        Listener target = listener;
        if (target != null) {
            mainHandler.post(() -> target.onFileOperationFinished(message));
        }
    }

    private void postFileOperationFailed(String message) {
        Listener target = listener;
        if (target != null) {
            mainHandler.post(() -> target.onFileOperationFailed(message));
        }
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
            throw new IOException("无法获取文件名");
        }
        return new FileInfo(name.trim(), size);
    }

    private static String sha256(InputStream input) throws Exception {
        if (input == null) {
            throw new IOException("无法打开文件");
        }
        MessageDigest digest = MessageDigest.getInstance("SHA-256");
        try (InputStream source = new BufferedInputStream(input, 64 * 1024)) {
            byte[] chunk = new byte[64 * 1024];
            int read;
            while ((read = source.read(chunk)) >= 0) {
                digest.update(chunk, 0, read);
            }
        }
        return hex(digest.digest());
    }

    private static String hex(byte[] data) {
        StringBuilder result = new StringBuilder(data.length * 2);
        for (byte value : data) {
            result.append(String.format(Locale.US, "%02x", value & 0xff));
        }
        return result.toString();
    }

    private static String safeMessage(Exception error) {
        String value = error == null ? "" : error.getMessage();
        return value == null || value.isEmpty() ? "未知错误" : value;
    }

    private static final class FileInfo {
        final String name;
        final long size;

        FileInfo(String name, long size) {
            this.name = name;
            this.size = size;
        }
    }

    private void postDisconnected(String reason) {
        Listener target = listener;
        if (target != null && running) {
            mainHandler.post(() -> target.onDisconnected(reason));
        }
    }

    public String getRoomName() {
        return roomName;
    }

    public String getRoomId() {
        return roomId;
    }

    public int getOnline() {
        return online;
    }

    private void closeSocket() {
        Socket value = socket;
        socket = null;
        if (value != null) {
            try {
                value.close();
            } catch (IOException ignored) {
            }
        }
    }

    @Override
    public void close() {
        running = false;
        connected = false;
        heartbeat.shutdownNow();
        sender.shutdownNow();
        fileExecutor.shutdownNow();
        closeUploadTransferSocket();
        closeSocket();
        listener = null;
    }
}
