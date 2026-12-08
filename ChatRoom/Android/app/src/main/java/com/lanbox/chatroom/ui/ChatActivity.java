package com.lanbox.chatroom.ui;

import android.content.Intent;
import android.database.Cursor;
import android.net.Uri;
import android.os.Bundle;
import android.os.SystemClock;
import android.provider.OpenableColumns;
import android.view.KeyEvent;
import android.view.View;
import android.view.inputmethod.EditorInfo;
import android.widget.EditText;
import android.widget.TextView;
import android.widget.Toast;

import androidx.activity.OnBackPressedCallback;
import androidx.activity.result.ActivityResultLauncher;
import androidx.activity.result.contract.ActivityResultContracts;
import androidx.appcompat.app.AlertDialog;
import androidx.recyclerview.widget.LinearLayoutManager;
import androidx.recyclerview.widget.RecyclerView;

import com.google.android.material.dialog.MaterialAlertDialogBuilder;
import com.lanbox.chatroom.ChatRoomApp;
import com.lanbox.chatroom.R;
import com.lanbox.chatroom.model.ChatMessage;
import com.lanbox.chatroom.net.RoomClient;
import com.lanbox.chatroom.net.RoomHost;

import java.util.List;
import java.util.Locale;

public final class ChatActivity extends BaseActivity
        implements RoomHost.Listener, RoomClient.Listener, MessageAdapter.Listener {
    public static final String EXTRA_HOST = "host";
    public static final String EXTRA_PORT = "port";
    public static final String EXTRA_NICKNAME = "nickname";
    public static final String EXTRA_ROOM_NAME = "room_name";
    public static final String EXTRA_ROOM_ID = "room_id";
    public static final String EXTRA_PLAYERS = "players";
    public static final String EXTRA_DIRECT_HOST = "direct_host";

    private final long connectedAt = SystemClock.elapsedRealtime();
    private String hostAddress;
    private int hostPort;
    private String nickname;
    private String roomName;
    private String roomId;
    private int online;
    private boolean directHost;
    private boolean connected;
    private boolean disconnectShown;

    private RoomHost roomHost;
    private RoomClient roomClient;
    private MessageAdapter adapter;
    private RecyclerView messageList;
    private LinearLayoutManager layoutManager;
    private EditText input;
    private TextView emptyChat;
    private View progressOverlay;
    private TextView progressText;
    private View fileButton;
    private View transferButton;
    private View transferBadge;
    private RoomHost.FileListener fileTransferListener;
    private ChatMessage.FileAttachment pendingDownload;
    private AlertDialog transferDialog;
    private TextView transferDirectionText;
    private TextView transferNameText;
    private TextView transferPercentText;
    private TextView transferHintText;
    private boolean transferVisible;
    private boolean transferActive;
    private boolean transferUploading;
    private boolean transferCompleted;
    private boolean transferFailed;
    private int transferPercent;
    private String transferName = "";
    private String transferHint = "";

    private final ActivityResultLauncher<String[]> openFile =
            registerForActivityResult(new ActivityResultContracts.OpenDocument(), uri -> {
                if (uri == null || !connected) {
                    return;
                }
                try {
                    getContentResolver().takePersistableUriPermission(
                            uri,
                            Intent.FLAG_GRANT_READ_URI_PERMISSION
                    );
                } catch (SecurityException ignored) {
                }
                beginTransfer(queryDisplayName(uri), true);
                if (directHost) {
                    roomHost.shareHostFile(uri, getContentResolver(), fileTransferListener);
                } else if (roomClient != null) {
                    roomClient.uploadFile(uri, getContentResolver());
                }
            });

    private final ActivityResultLauncher<String> saveFile =
            registerForActivityResult(new ActivityResultContracts.CreateDocument("*/*"), uri -> {
                if (pendingDownload == null) {
                    return;
                }
                if (uri == null) {
                    transferActive = false;
                    transferFailed = true;
                    transferHint = getString(R.string.cancel);
                    refreshTransferDialog();
                    pendingDownload = null;
                    return;
                }
                ChatMessage.FileAttachment attachment = pendingDownload;
                pendingDownload = null;
                beginTransfer(attachment.name, false);
                if (directHost) {
                    roomHost.downloadHostFile(
                            attachment, uri, getContentResolver(), fileTransferListener
                    );
                } else if (roomClient != null) {
                    roomClient.downloadFile(
                            attachment, uri, getContentResolver()
                    );
                }
            });

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        setContentView(R.layout.activity_chat);
        applyInsets(R.id.content, false);

        Intent intent = getIntent();
        hostAddress = intent.getStringExtra(EXTRA_HOST);
        hostPort = intent.getIntExtra(EXTRA_PORT, 6510);
        nickname = TextRules.stripEmoji(intent.getStringExtra(EXTRA_NICKNAME));
        roomName = TextRules.stripEmoji(intent.getStringExtra(EXTRA_ROOM_NAME));
        roomId = intent.getStringExtra(EXTRA_ROOM_ID);
        online = Math.max(1, intent.getIntExtra(EXTRA_PLAYERS, 1));
        directHost = intent.getBooleanExtra(EXTRA_DIRECT_HOST, false);
        if (nickname == null || nickname.isEmpty()) {
            nickname = getString(R.string.host_nickname);
        }
        if (roomName == null || roomName.isEmpty()) {
            roomName = getString(R.string.app_name);
        }

        TextRules.setText(
                (TextView) findViewById(R.id.roomTitle),
                roomName + "（" + nickname + "）"
        );
        emptyChat = findViewById(R.id.emptyChat);
        input = findViewById(R.id.messageInput);
        progressOverlay = findViewById(R.id.progressOverlay);
        progressText = findViewById(R.id.progressText);

        messageList = findViewById(R.id.messageList);
        layoutManager = new LinearLayoutManager(this);
        layoutManager.setStackFromEnd(true);
        messageList.setLayoutManager(layoutManager);
        adapter = new MessageAdapter(this);
        messageList.setAdapter(adapter);

        findViewById(R.id.backButton).setOnClickListener(view -> confirmLeave());
        findViewById(R.id.infoButton).setOnClickListener(view -> showRoomInfo());
        findViewById(R.id.sendButton).setOnClickListener(view -> sendMessage());
        transferButton = findViewById(R.id.transferButton);
        transferBadge = findViewById(R.id.transferBadge);
        transferButton.setOnClickListener(view -> showTransferStatus());
        fileButton = findViewById(R.id.fileButton);
        fileButton.setOnClickListener(view -> openFile.launch(new String[]{"*/*"}));
        fileTransferListener = new RoomHost.FileListener() {
            @Override
            public void onProgress(String name, int percent) {
                onFileProgress(name, percent);
            }

            @Override
            public void onFinished(String message) {
                onFileOperationFinished(message);
            }

            @Override
            public void onFailed(String message) {
                onFileOperationFailed(message);
            }
        };
        input.setOnEditorActionListener((view, actionId, event) -> {
            boolean enter = event != null
                    && event.getKeyCode() == KeyEvent.KEYCODE_ENTER
                    && event.getAction() == KeyEvent.ACTION_DOWN;
            if (actionId == EditorInfo.IME_ACTION_SEND || enter) {
                sendMessage();
                return true;
            }
            return false;
        });

        getOnBackPressedDispatcher().addCallback(this, new OnBackPressedCallback(true) {
            @Override
            public void handleOnBackPressed() {
                confirmLeave();
            }
        });

        if (directHost) {
            startDirectHostChat();
        } else {
            startNetworkChat();
        }
    }

    private void startDirectHostChat() {
        roomHost = ((ChatRoomApp) getApplication()).getRoomHost();
        if (roomHost == null || !roomHost.isRunning()) {
            showDisconnected(getString(R.string.room_closed_by_host));
            return;
        }
        roomHost.setHostPresent(true);
        connected = true;
        progressOverlay.setVisibility(View.GONE);
        online = roomHost.registeredCount();
        fileButton.setVisibility(roomHost.isFileEnabled() ? View.VISIBLE : View.GONE);

        roomHost.addListener(this);
        List<ChatMessage> history = roomHost.getHistory();
        for (ChatMessage message : history) {
            appendMessage(message);
        }
    }

    private void startNetworkChat() {
        progressOverlay.setVisibility(View.VISIBLE);
        progressText.setText(getString(R.string.connecting) + "\n" + hostAddress + ":" + hostPort);
        roomClient = new RoomClient(
                hostAddress,
                hostPort,
                nickname,
                roomName,
                roomId,
                online,
                this
        );
        roomClient.start();
    }

    private void sendMessage() {
        String text = input.getText() == null ? "" : input.getText().toString().trim();
        text = TextRules.stripEmoji(text).trim();
        if (text.isEmpty()) {
            return;
        }
        if (!connected) {
            return;
        }
        if (directHost) {
            if (roomHost != null && roomHost.isRunning()) {
                roomHost.sendAsHost(nickname, text);
                input.setText("");
            } else {
                showDisconnected(getString(R.string.room_closed_by_host));
            }
        } else if (roomClient != null) {
            if (roomClient.sendMessage(text)) {
                input.setText("");
            }
        }
    }

    private void appendMessage(ChatMessage message) {
        adapter.add(message);
        emptyChat.setVisibility(View.GONE);
        messageList.post(() -> {
            if (adapter.getItemCount() > 0) {
                messageList.scrollToPosition(adapter.getItemCount() - 1);
            }
        });
    }

    @Override
    public void onSnapshot(RoomHost.Snapshot snapshot) {
        if (!directHost) {
            return;
        }
        online = snapshot.onlineCount();
    }

    @Override
    public void onMessage(ChatMessage message) {
        appendMessage(message);
    }

    @Override
    public void onConnected(int initialPlayers) {
        connected = true;
        online = Math.max(initialPlayers, 1);
        progressOverlay.setVisibility(View.GONE);
    }

    @Override
    public void onCountChanged(int online) {
        this.online = Math.max(1, online);
    }

    @Override
    public void onDisconnected(String reason) {
        if (!directHost) {
            showDisconnected(reason);
        }
    }

    @Override
    public void onPasswordRequired() {
        DialogUtils.passwordInput(
                this,
                getString(R.string.room_password_prompt),
                password -> {
                    if (roomClient != null) {
                        roomClient.submitPassword(password);
                    }
                }
        ).show();
    }

    @Override
    public void onPasswordRejected(String reason) {
        Toast.makeText(this, reason, Toast.LENGTH_LONG).show();
        onPasswordRequired();
    }

    @Override
    public void onNameRejected(String reason) {
        showDisconnected(reason);
    }

    @Override
    public void onFileEnabledChanged(boolean enabled) {
        fileButton.setVisibility(enabled ? View.VISIBLE : View.GONE);
    }

    @Override
    public void onFileClicked(ChatMessage.FileAttachment attachment) {
        if (!connected || attachment == null) {
            return;
        }
        if (isDangerousFile(attachment.name)) {
            new MaterialAlertDialogBuilder(this)
                    .setTitle(R.string.file_warning_title)
                    .setMessage(getString(R.string.file_warning_message, attachment.name))
                    .setNegativeButton(R.string.cancel, null)
                    .setPositiveButton(R.string.continue_download, (dialog, which) ->
                            requestSaveLocation(attachment))
                    .show();
        } else {
            requestSaveLocation(attachment);
        }
    }

    private void requestSaveLocation(ChatMessage.FileAttachment attachment) {
        pendingDownload = attachment;
        saveFile.launch(attachment.name);
    }

    private void beginTransfer(String name, boolean uploading) {
        transferName = name == null || name.isEmpty()
                ? getString(R.string.file_transfer_preparing) : name;
        transferUploading = uploading;
        transferVisible = true;
        transferActive = true;
        transferCompleted = false;
        transferFailed = false;
        transferPercent = 0;
        transferHint = getString(R.string.file_transfer_preparing);
        transferButton.setVisibility(View.VISIBLE);
        updateTransferBadge();
        refreshTransferDialog();
    }

    private void showTransferStatus() {
        if (!transferVisible) {
            return;
        }
        transferBadge.setVisibility(View.GONE);
        View content = getLayoutInflater().inflate(R.layout.dialog_file_transfer, null);
        transferDirectionText = content.findViewById(R.id.transferDirection);
        transferNameText = content.findViewById(R.id.transferName);
        transferPercentText = content.findViewById(R.id.transferPercent);
        transferHintText = content.findViewById(R.id.transferHint);

        transferDialog = new MaterialAlertDialogBuilder(this)
                .setTitle(R.string.file_transfer)
                .setView(content)
                .setPositiveButton(R.string.close, null)
                .create();
        transferDialog.setOnDismissListener(dialog -> {
            transferDialog = null;
            transferDirectionText = null;
            transferNameText = null;
            transferPercentText = null;
            transferHintText = null;
        });
        transferDialog.show();
        DialogUtils.applyWindow(transferDialog);
        refreshTransferDialog();
    }

    private void refreshTransferDialog() {
        if (transferDialog == null || transferDirectionText == null) {
            return;
        }
        transferDirectionText.setText(transferUploading
                ? R.string.file_transfer_upload : R.string.file_transfer_download);
        transferNameText.setText(transferName);
        transferPercentText.setText(getString(R.string.file_percent, transferPercent));
        transferHintText.setText(transferHint);
    }

    private void updateTransferBadge() {
        if (transferBadge == null) {
            return;
        }
        boolean show = transferVisible && transferDialog == null;
        transferBadge.setVisibility(show ? View.VISIBLE : View.GONE);
    }

    @Override
    public void onFileProgress(String name, int percent) {
        if (!transferVisible) {
            beginTransfer(name, transferUploading);
        }
        if (name != null && !name.isEmpty()) {
            transferName = name;
        }
        transferActive = true;
        transferCompleted = false;
        transferFailed = false;
        transferPercent = Math.max(0, Math.min(100, percent));
        transferHint = getString(R.string.file_transfer_progress);
        transferButton.setVisibility(View.VISIBLE);
        updateTransferBadge();
        refreshTransferDialog();
    }

    @Override
    public void onFileOperationFinished(String message) {
        transferActive = false;
        transferCompleted = true;
        transferFailed = false;
        transferPercent = 100;
        transferHint = message == null || message.isEmpty()
                ? getString(R.string.file_transfer_complete) : message;
        transferVisible = true;
        transferButton.setVisibility(View.VISIBLE);
        updateTransferBadge();
        refreshTransferDialog();
        Toast.makeText(this, transferHint, Toast.LENGTH_LONG).show();
    }

    @Override
    public void onFileOperationFailed(String message) {
        transferActive = false;
        transferCompleted = false;
        transferFailed = true;
        transferHint = message == null || message.isEmpty()
                ? getString(R.string.file_transfer_failed) : message;
        transferVisible = true;
        transferButton.setVisibility(View.VISIBLE);
        updateTransferBadge();
        refreshTransferDialog();
        Toast.makeText(this, transferHint, Toast.LENGTH_LONG).show();
    }

    private String queryDisplayName(Uri uri) {
        if (uri == null) {
            return "";
        }
        try (Cursor cursor = getContentResolver().query(
                uri,
                new String[]{OpenableColumns.DISPLAY_NAME},
                null,
                null,
                null
        )) {
            if (cursor != null && cursor.moveToFirst()) {
                int index = cursor.getColumnIndex(OpenableColumns.DISPLAY_NAME);
                if (index >= 0) {
                    String value = cursor.getString(index);
                    if (value != null && !value.isEmpty()) {
                        return value;
                    }
                }
            }
        } catch (RuntimeException ignored) {
        }
        String fallback = uri.getLastPathSegment();
        return fallback == null ? "" : fallback;
    }

    private static boolean isDangerousFile(String name) {
        int dot = name.lastIndexOf('.');
        if (dot < 0) {
            return false;
        }
        String ext = name.substring(dot + 1).toLowerCase(java.util.Locale.ROOT);
        switch (ext) {
            case "exe":
            case "bat":
            case "cmd":
            case "scr":
            case "msi":
            case "apk":
            case "js":
            case "vbs":
            case "lnk":
                return true;
            default:
                return false;
        }
    }

    private void showDisconnected(String reason) {
        if (disconnectShown || isFinishing()) {
            return;
        }
        disconnectShown = true;
        connected = false;
        progressOverlay.setVisibility(View.GONE);
        new MaterialAlertDialogBuilder(this)
                .setTitle(R.string.connection_lost)
                .setMessage(reason == null ? getString(R.string.connection_lost_message) : reason)
                .setCancelable(false)
                .setPositiveButton(R.string.action_return, (dialog, which) -> finish())
                .show();
    }

    private void confirmLeave() {
        new MaterialAlertDialogBuilder(this)
                .setTitle(R.string.leave_chat_title)
                .setMessage(R.string.leave_chat_message)
                .setNegativeButton(R.string.keep_chatting, null)
                .setPositiveButton(R.string.leave, (dialog, which) -> finish())
                .show();
    }

    private void showRoomInfo() {
        View content = getLayoutInflater().inflate(R.layout.dialog_room_info, null);
        String displayId = directHost && roomHost != null ? roomHost.getRoomId() : roomId;
        if (displayId == null || displayId.isEmpty()) {
            displayId = hostAddress + ":" + hostPort;
        }
        String server = directHost
                ? "127.0.0.1:6510"
                : hostAddress + ":" + hostPort;
        long seconds = Math.max(0, (SystemClock.elapsedRealtime() - connectedAt) / 1000);
        String duration = String.format(
                Locale.US,
                "%02d:%02d:%02d",
                seconds / 3600,
                (seconds % 3600) / 60,
                seconds % 60
        );

        TextRules.setText((TextView) content.findViewById(R.id.infoName), roomName);
        TextRules.setText((TextView) content.findViewById(R.id.infoRoomId), displayId);
        TextRules.setText((TextView) content.findViewById(R.id.infoServer), server);
        TextRules.setText(
                (TextView) content.findViewById(R.id.infoOnline),
                getString(R.string.people_count, online)
        );
        TextRules.setText((TextView) content.findViewById(R.id.infoNickname), nickname);
        TextRules.setText(
                (TextView) content.findViewById(R.id.infoStatus),
                getString(connected ? R.string.connected : R.string.unresponsive)
        );
        TextRules.setText((TextView) content.findViewById(R.id.infoDuration), duration);

        AlertDialog dialog = new MaterialAlertDialogBuilder(this)
                .setTitle(R.string.room_info)
                .setView(content)
                .setPositiveButton(R.string.close, null)
                .show();
        DialogUtils.applyWindow(dialog);
    }

    @Override
    protected void onDestroy() {
        if (roomHost != null) {
            if (directHost) {
                roomHost.setHostPresent(false);
            }
            roomHost.removeListener(this);
        }
        if (roomClient != null) {
            roomClient.close();
            roomClient = null;
        }
        super.onDestroy();
    }
}
