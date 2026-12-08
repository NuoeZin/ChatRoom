package com.lanbox.chatroom.net;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.OutputStream;
import java.io.UnsupportedEncodingException;
import java.nio.charset.StandardCharsets;
import java.net.URLDecoder;
import java.net.URLEncoder;

public final class Protocol {
    public static final int FRAME_SIZE = 10000;
    public static final int DEFAULT_PORT = 6510;
    public static final int BROADCAST_PORT = 6511;
    public static final int MAX_MESSAGE_BYTES = 2000;
    public static final int MAX_BUFFER_BYTES = 20000;

    private Protocol() {
    }

    public static byte[] frame(String text, int size) {
        byte[] raw = text.getBytes(StandardCharsets.UTF_8);
        int length = Math.min(Math.max(1, size), FRAME_SIZE);
        byte[] result = new byte[length];
        int copy = Math.min(raw.length, length - 1);
        System.arraycopy(raw, 0, result, 0, copy);
        return result;
    }

    public static byte[] smallFrame(String text) {
        byte[] raw = text.getBytes(StandardCharsets.UTF_8);
        byte[] result = new byte[Math.min(raw.length, FRAME_SIZE - 1) + 1];
        System.arraycopy(raw, 0, result, 0, result.length - 1);
        return result;
    }

    public static void write(OutputStream stream, String text, boolean fixedFrame)
            throws IOException {
        synchronized (stream) {
            stream.write(fixedFrame ? frame(text, FRAME_SIZE) : smallFrame(text));
            stream.flush();
        }
    }

    public static String sanitizeName(String name) {
        String value = name == null ? "" : name;
        StringBuilder cleaned = new StringBuilder(value.length());
        for (int i = 0; i < value.length(); i++) {
            char ch = value.charAt(i);
            if (Character.isISOControl(ch) || ch == ':' || ch == '|') {
                continue;
            }
            cleaned.append(ch);
        }
        value = cleaned.toString().trim();
        while (value.startsWith("&")) {
            value = value.substring(1).trim();
        }
        if (value.length() > 15) {
            return value.substring(0, 12) + "...";
        }
        return value;
    }

    public static String sanitizeRoomName(String name) {
        String value = name == null ? "" : name.trim()
                .replace("|", "")
                .replace("\r", "")
                .replace("\n", "")
                .replace("\u0000", "");
        return value.length() > 30 ? value.substring(0, 30) : value;
    }

    public static String encodeFileName(String name) {
        try {
            return URLEncoder.encode(
                    name == null ? "" : name,
                    StandardCharsets.UTF_8.name()
            );
        } catch (UnsupportedEncodingException error) {
            return "";
        }
    }

    public static String decodeFileName(String value) {
        try {
            String name = URLDecoder.decode(value == null ? "" : value,
                    StandardCharsets.UTF_8.name())
                    .replace('/', '_')
                    .replace('\\', '_')
                    .trim();
            while (name.endsWith(".") || name.endsWith(" ")) {
                name = name.substring(0, name.length() - 1);
            }
            return name;
        } catch (Exception error) {
            return "";
        }
    }

    public static String roomId() {
        String chars = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
        StringBuilder id = new StringBuilder(20);
        java.util.Random random = new java.util.Random();
        for (int i = 0; i < 20; i++) {
            id.append(chars.charAt(random.nextInt(chars.length())));
        }
        return id.toString();
    }

    public static final class MessageStream {
        private final ByteArrayOutputStream pending = new ByteArrayOutputStream();

        public java.util.List<String> feed(byte[] data, int length) {
            pending.write(data, 0, length);
            if (pending.size() > MAX_BUFFER_BYTES
                    && !containsZero(pending.toByteArray())) {
                throw new IllegalStateException("receive buffer exceeded limit");
            }
            byte[] bytes = pending.toByteArray();
            int consumed = 0;
            java.util.List<String> messages = new java.util.ArrayList<>();

            for (int i = 0; i < bytes.length; i++) {
                if (bytes[i] != 0) {
                    continue;
                }
                if (i > consumed) {
                    messages.add(new String(bytes, consumed, i - consumed, StandardCharsets.UTF_8));
                }
                consumed = i + 1;
            }

            while (consumed < bytes.length && bytes[consumed] == 0) {
                consumed++;
            }

            pending.reset();
            if (consumed < bytes.length) {
                pending.write(bytes, consumed, bytes.length - consumed);
            }
            return messages;
        }

        private static boolean containsZero(byte[] data) {
            for (byte value : data) {
                if (value == 0) {
                    return true;
                }
            }
            return false;
        }
    }
}
