package com.lanbox.chatroom.ui;

import android.graphics.Color;
import android.text.SpannableStringBuilder;
import android.text.method.LinkMovementMethod;
import android.text.style.ClickableSpan;
import android.text.style.ForegroundColorSpan;
import android.text.style.LeadingMarginSpan;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.widget.TextView;

import androidx.annotation.NonNull;
import androidx.recyclerview.widget.RecyclerView;

import com.lanbox.chatroom.R;
import com.lanbox.chatroom.model.ChatMessage;

import java.util.ArrayList;
import java.util.List;

public final class MessageAdapter extends RecyclerView.Adapter<RecyclerView.ViewHolder> {
    public interface Listener {
        void onFileClicked(ChatMessage.FileAttachment attachment);
    }

    private static final int TYPE_SYSTEM = 0;
    private static final int TYPE_CHAT = 1;
    private final List<ChatMessage> items = new ArrayList<>();
    private final Listener listener;

    public MessageAdapter(Listener listener) {
        this.listener = listener;
    }

    public void clear() {
        items.clear();
        notifyDataSetChanged();
    }

    public void add(ChatMessage message) {
        items.add(message);
        if (items.size() > 200) {
            items.remove(0);
            notifyItemRemoved(0);
        }
        notifyItemInserted(items.size() - 1);
    }

    @Override
    public int getItemViewType(int position) {
        switch (items.get(position).type) {
            case SYSTEM:
                return TYPE_SYSTEM;
            default:
                return TYPE_CHAT;
        }
    }

    @NonNull
    @Override
    public RecyclerView.ViewHolder onCreateViewHolder(@NonNull ViewGroup parent, int viewType) {
        LayoutInflater inflater = LayoutInflater.from(parent.getContext());
        if (viewType == TYPE_SYSTEM) {
            return new SystemHolder(inflater.inflate(R.layout.item_message_system, parent, false));
        }
        return new ChatHolder(inflater.inflate(R.layout.item_message_text, parent, false));
    }

    @Override
    public void onBindViewHolder(@NonNull RecyclerView.ViewHolder holder, int position) {
        ChatMessage message = items.get(position);
        if (holder instanceof SystemHolder) {
            TextView view = ((SystemHolder) holder).text;
            SpannableStringBuilder line =
                    new SpannableStringBuilder(TextRules.display(message.text));
            applyContinuationIndent(view, line);
            view.setText(line, TextView.BufferType.SPANNABLE);
        } else if (holder instanceof ChatHolder) {
            ChatHolder chat = (ChatHolder) holder;
            if (message.type == ChatMessage.Type.FILE && message.attachment != null) {
                bindFile(chat.text, message);
                return;
            }
            String sender = TextRules.stripEmoji(
                    message.sender.isEmpty() ? "访客" : message.sender
            );
            String prefix = sender + ": ";
            SpannableStringBuilder line = new SpannableStringBuilder(prefix);
            line.setSpan(
                    new ForegroundColorSpan(Color.rgb(97, 101, 122)),
                    0,
                    prefix.length(),
                    SpannableStringBuilder.SPAN_EXCLUSIVE_EXCLUSIVE
            );
            line.append(TextRules.stripEmoji(message.text));
            applyContinuationIndent(chat.text, line);
            TextRules.applySystemFonts(line);
            chat.text.setText(line, TextView.BufferType.SPANNABLE);
            chat.text.setMovementMethod(null);
        }
    }

    private void bindFile(TextView view, ChatMessage message) {
        String sender = TextRules.stripEmoji(
                message.sender.isEmpty() ? "访客" : message.sender
        );
        String fileName = TextRules.stripEmoji(message.attachment.name);
        SpannableStringBuilder line = new SpannableStringBuilder(
                sender + ":【文件分享】 " + fileName + " 点击可开始下载"
        );
        line.setSpan(
                new ForegroundColorSpan(Color.rgb(61, 86, 160)),
                0,
                line.length(),
                SpannableStringBuilder.SPAN_EXCLUSIVE_EXCLUSIVE
        );
        line.setSpan(
                new ClickableSpan() {
                    @Override
                    public void onClick(@NonNull View widget) {
                        if (listener != null) {
                            listener.onFileClicked(message.attachment);
                        }
                    }
                },
                0,
                line.length(),
                SpannableStringBuilder.SPAN_EXCLUSIVE_EXCLUSIVE
        );
        applyContinuationIndent(view, line);
        TextRules.applySystemFonts(line);
        view.setText(line, TextView.BufferType.SPANNABLE);
        view.setMovementMethod(LinkMovementMethod.getInstance());
    }

    private static void applyContinuationIndent(TextView view, SpannableStringBuilder text) {
        if (text.length() == 0) {
            return;
        }
        float characterWidth = view.getPaint().measureText("中中");
        int indent = Math.max(1, Math.round(characterWidth));
        text.setSpan(
                new LeadingMarginSpan.Standard(0, indent),
                0,
                text.length(),
                SpannableStringBuilder.SPAN_EXCLUSIVE_EXCLUSIVE
        );
    }

    @Override
    public int getItemCount() {
        return items.size();
    }

    static final class SystemHolder extends RecyclerView.ViewHolder {
        final TextView text;

        SystemHolder(View itemView) {
            super(itemView);
            text = itemView.findViewById(R.id.messageText);
        }
    }

    static final class ChatHolder extends RecyclerView.ViewHolder {
        final TextView text;

        ChatHolder(View itemView) {
            super(itemView);
            text = itemView.findViewById(R.id.messageText);
        }
    }
}
