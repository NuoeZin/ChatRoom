package com.lanbox.chatroom.model;

import java.util.Objects;

public final class ChatMessage {
    public enum Type {
        SYSTEM,
        FILE,
        OTHER,
        SELF
    }

    public final Type type;
    public final String sender;
    public final String text;
    public final long timestamp;
    public final FileAttachment attachment;

    public ChatMessage(Type type, String sender, String text, long timestamp) {
        this(type, sender, text, timestamp, null);
    }

    public ChatMessage(Type type, String sender, String text, long timestamp,
                       FileAttachment attachment) {
        this.type = type;
        this.sender = sender == null ? "" : sender;
        this.text = text == null ? "" : text;
        this.timestamp = timestamp;
        this.attachment = attachment;
    }

    public static ChatMessage system(String text) {
        return new ChatMessage(Type.SYSTEM, "", text, System.currentTimeMillis());
    }

    public static ChatMessage other(String sender, String text) {
        return new ChatMessage(Type.OTHER, sender, text, System.currentTimeMillis());
    }

    public static ChatMessage self(String sender, String text) {
        return new ChatMessage(Type.SELF, sender, text, System.currentTimeMillis());
    }

    public static ChatMessage file(String sender, FileAttachment attachment) {
        return new ChatMessage(
                Type.FILE,
                sender,
                attachment.displayText(sender),
                System.currentTimeMillis(),
                attachment
        );
    }

    public boolean samePayload(ChatMessage other) {
        return other != null
                && Objects.equals(sender, other.sender)
                && Objects.equals(text, other.text);
    }

    public static final class FileAttachment {
        public final String id;
        public final String name;
        public final long size;
        public final String sha256;

        public FileAttachment(String id, String name, long size, String sha256) {
            this.id = id == null ? "" : id;
            this.name = name == null ? "" : name;
            this.size = Math.max(0, size);
            this.sha256 = sha256 == null ? "" : sha256;
        }

        public String displayText(String sender) {
            String who = sender == null || sender.isEmpty() ? "访客" : sender;
            return who + ":【文件分享】 " + name + " 点击可开始下载";
        }
    }
}
