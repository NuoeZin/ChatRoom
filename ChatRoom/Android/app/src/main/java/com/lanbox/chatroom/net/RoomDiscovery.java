package com.lanbox.chatroom.net;

import android.content.Context;
import android.net.wifi.WifiManager;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.util.Log;

import com.lanbox.chatroom.R;
import com.lanbox.chatroom.model.RoomInfo;

import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.DatagramPacket;
import java.net.DatagramSocket;
import java.net.InetSocketAddress;
import java.net.Socket;
import java.net.SocketTimeoutException;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Comparator;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.ScheduledExecutorService;
import java.util.concurrent.TimeUnit;

public final class RoomDiscovery implements AutoCloseable {
    public interface Listener {
        void onRoomsChanged(List<RoomInfo> rooms);
    }

    private final Map<String, RoomInfo> rooms = new ConcurrentHashMap<>();
    private final Map<String, RoomInfo> fallbackRooms = new ConcurrentHashMap<>();
    private final Context appContext;
    private final Handler mainHandler = new Handler(Looper.getMainLooper());
    private final ScheduledExecutorService cleaner =
            Executors.newSingleThreadScheduledExecutor(r -> {
                Thread thread = new Thread(r, "chatroom-discovery-cleaner");
                thread.setDaemon(true);
                return thread;
            });
    private final ScheduledExecutorService scanner =
            Executors.newSingleThreadScheduledExecutor(r -> {
                Thread thread = new Thread(r, "chatroom-discovery-scan");
                thread.setDaemon(true);
                return thread;
            });
    private volatile boolean running;
    private volatile DatagramSocket socket;
    private volatile Listener listener;
    private WifiManager.MulticastLock multicastLock;

    public RoomDiscovery(Context context, Listener listener) {
        this.appContext = context.getApplicationContext();
        this.listener = listener;
    }

    public void start() {
        if (running) {
            return;
        }
        running = true;
        acquireMulticastLock();
        Thread thread = new Thread(this::receiveLoop, "chatroom-discovery");
        thread.setDaemon(true);
        thread.start();
        cleaner.scheduleAtFixedRate(this::cleanStale, 1, 1, TimeUnit.SECONDS);
        scanner.scheduleWithFixedDelay(this::scanFallback, 2, 6, TimeUnit.SECONDS);
    }

    private void receiveLoop() {
        try {
            DatagramSocket value = new DatagramSocket(null);
            value.setReuseAddress(true);
            value.setBroadcast(true);
            value.setReceiveBufferSize(65536);
            value.bind(new InetSocketAddress(Protocol.BROADCAST_PORT));
            socket = value;
            Log.i("RoomDiscovery", "Listening on UDP " + Protocol.BROADCAST_PORT);
            byte[] buffer = new byte[2048];
            while (running) {
                DatagramPacket packet = new DatagramPacket(buffer, buffer.length);
                value.receive(packet);
                String payload = new String(
                        packet.getData(), 0, packet.getLength(), StandardCharsets.UTF_8
                ).trim();
                parse(payload, packet.getAddress().getHostAddress());
            }
        } catch (IOException error) {
            Log.w("RoomDiscovery", "Discovery listener failed", error);
            if (running) {
                postRooms(new ArrayList<>());
            }
        }
    }

    private void parse(String payload, String address) {
        if (!payload.startsWith("&sern=")) {
            return;
        }
        String[] parts = payload.substring(6).split("\\|", 6);
        if (parts.length < 4) {
            return;
        }
        try {
            String name = Protocol.sanitizeRoomName(parts[0]);
            int players = Math.max(0, Math.min(999, Integer.parseInt(parts[1])));
            int port = Integer.parseInt(parts[2]);
            String id = parts[3];
            if (port <= 0 || port > 65535) {
                port = Protocol.DEFAULT_PORT;
            }
            if (id.length() != 20) {
                id = "";
            }
            RoomInfo info = new RoomInfo(
                    name,
                    address,
                    port,
                    players,
                    id,
                    SystemClock.elapsedRealtime(),
                    parts.length >= 5 && "1".equals(parts[4]),
                    parts.length >= 6 && "1".equals(parts[5])
            );
            rooms.put(info.key(), info);
            Log.i("RoomDiscovery", "Found " + info.name + " at " + address + ":" + port);
            postRooms(snapshot());
        } catch (NumberFormatException ignored) {
        }
    }

    private void cleanStale() {
        if (!running) {
            return;
        }
        long now = SystemClock.elapsedRealtime();
        boolean changed = rooms.entrySet().removeIf(entry -> now - entry.getValue().lastSeen > 6500);
        changed |= fallbackRooms.entrySet().removeIf(
                entry -> now - entry.getValue().lastSeen > 14000
        );
        if (changed) {
            postRooms(snapshot());
        }
    }

    /**
     * 部分路由器会拦截 UDP 广播，Android 模拟器的 NAT 也不会把宿主机广播送进虚拟机
     * 在没有收到任何广播时，用 TCP 探测本网段与模拟器宿主机地址作为兜底
     */
    private void scanFallback() {
        if (!running) {
            return;
        }
        if (!rooms.isEmpty()) {
            if (!fallbackRooms.isEmpty()) {
                fallbackRooms.clear();
                postRooms(snapshot());
            }
            return;
        }

        List<String> candidates = NetworkUtils.scanHostCandidates();
        if (candidates.isEmpty()) {
            return;
        }

        Map<String, RoomInfo> found = new ConcurrentHashMap<>();
        String fallbackLabel = appContext.getString(R.string.lan_discovered_room);
        ExecutorService probe = Executors.newFixedThreadPool(32, r -> {
            Thread thread = new Thread(r, "chatroom-discovery-probe");
            thread.setDaemon(true);
            return thread;
        });
        for (String address : candidates) {
            probe.execute(() -> {
                RoomInfo room = probeRoom(address, Protocol.DEFAULT_PORT, fallbackLabel);
                if (room != null) {
                    found.put(room.key(), room);
                }
            });
        }
        probe.shutdown();
        try {
            probe.awaitTermination(8, TimeUnit.SECONDS);
        } catch (InterruptedException error) {
            Thread.currentThread().interrupt();
            probe.shutdownNow();
            return;
        }

        if (!running || !rooms.isEmpty()) {
            return;
        }
        for (Map.Entry<String, RoomInfo> entry : found.entrySet()) {
            RoomInfo room = entry.getValue();
            fallbackRooms.put(entry.getKey(), room);
            Log.i("RoomDiscovery", "TCP fallback found " + entry.getKey());
        }
        if (!found.isEmpty()) {
            postRooms(snapshot());
        }
    }

    private RoomInfo probeRoom(String address, int port, String fallbackLabel) {
        try (Socket socket = new Socket()) {
            socket.connect(new InetSocketAddress(address, port), 600);
            socket.setSoTimeout(800);
            OutputStream output = socket.getOutputStream();
            output.write("&discover=1\0".getBytes(StandardCharsets.UTF_8));
            output.flush();

            InputStream input = socket.getInputStream();
            byte[] buffer = new byte[2048];
            StringBuilder received = new StringBuilder();
            long deadline = SystemClock.elapsedRealtime() + 900;
            while (SystemClock.elapsedRealtime() < deadline) {
                int read;
                try {
                    read = input.read(buffer);
                } catch (SocketTimeoutException timeout) {
                    break;
                }
                if (read < 0) break;
                received.append(new String(buffer, 0, read, StandardCharsets.UTF_8));
                String text = received.toString();
                int start = text.indexOf("&sern=");
                if (start >= 0) {
                    int end = text.indexOf('\0', start);
                    String payload = end >= 0
                            ? text.substring(start, end)
                            : text.substring(start);
                    RoomInfo parsed = parseFallbackPayload(payload, address, fallbackLabel);
                    if (parsed != null) return parsed;
                }
            }
            return new RoomInfo(
                    fallbackLabel, address, port, 0, "",
                    SystemClock.elapsedRealtime()
            );
        } catch (IOException ignored) {
            return null;
        }
    }

    private RoomInfo parseFallbackPayload(String payload, String address, String fallbackLabel) {
        if (!payload.startsWith("&sern=")) return null;
        String[] parts = payload.substring(6).split("\\|", 6);
        if (parts.length < 4) return null;
        try {
            String name = Protocol.sanitizeRoomName(parts[0]);
            int players = Math.max(0, Math.min(999, Integer.parseInt(parts[1])));
            int port = Integer.parseInt(parts[2]);
            String id = parts[3];
            if (port <= 0 || port > 65535) port = Protocol.DEFAULT_PORT;
            if (id.length() != 20) id = "";
            return new RoomInfo(
                    name.isEmpty() ? fallbackLabel : name,
                    address,
                    port,
                    players,
                    id,
                    SystemClock.elapsedRealtime()
            );
        } catch (NumberFormatException ignored) {
            return null;
        }
    }

    public List<RoomInfo> snapshot() {
        List<RoomInfo> result = new ArrayList<>(rooms.values());
        Set<String> exact = new HashSet<>();
        for (RoomInfo room : result) {
            exact.add(room.address + ":" + room.port);
        }
        for (RoomInfo room : fallbackRooms.values()) {
            if (!exact.contains(room.address + ":" + room.port)) {
                result.add(room);
            }
        }
        result.sort(Comparator.comparing(room -> room.name.toLowerCase()));
        return result;
    }

    private void postRooms(List<RoomInfo> value) {
        Listener target = listener;
        if (target != null) {
            mainHandler.post(() -> target.onRoomsChanged(value));
        }
    }

    @Override
    public void close() {
        running = false;
        cleaner.shutdownNow();
        scanner.shutdownNow();
        fallbackRooms.clear();
        releaseMulticastLock();
        DatagramSocket value = socket;
        socket = null;
        if (value != null) {
            value.close();
        }
        listener = null;
    }

    private void acquireMulticastLock() {
        try {
            WifiManager wifi = (WifiManager) appContext.getSystemService(Context.WIFI_SERVICE);
            if (wifi == null) {
                return;
            }
            multicastLock = wifi.createMulticastLock("chatroom-discovery");
            multicastLock.setReferenceCounted(false);
            multicastLock.acquire();
        } catch (Exception error) {
            Log.w("RoomDiscovery", "Unable to acquire multicast lock", error);
        }
    }

    private void releaseMulticastLock() {
        if (multicastLock != null) {
            try {
                if (multicastLock.isHeld()) {
                    multicastLock.release();
                }
            } finally {
                multicastLock = null;
            }
        }
    }
}
