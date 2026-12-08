package com.lanbox.chatroom.ui;

import android.content.Intent;
import android.os.Bundle;

import androidx.appcompat.app.AlertDialog;
import com.google.android.material.button.MaterialButton;
import com.google.android.material.dialog.MaterialAlertDialogBuilder;
import com.lanbox.chatroom.ChatRoomApp;
import com.lanbox.chatroom.R;
import com.lanbox.chatroom.net.AppSettings;
import com.lanbox.chatroom.net.RoomHost;

public final class MainActivity extends BaseActivity {
    private MaterialButton createButton;
    private MaterialButton joinButton;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        setContentView(R.layout.activity_main);
        applyInsetsFixedBottom(R.id.content, true);

        createButton = findViewById(R.id.createButton);
        joinButton = findViewById(R.id.joinButton);
        createButton.setOnClickListener(view -> showCreateRoomDialog());
        joinButton.setOnClickListener(view -> startActivity(new Intent(this, JoinActivity.class)));
        android.widget.TextView about = findViewById(R.id.aboutLink);
        about.setOnClickListener(view ->
                startActivity(new Intent(this, SettingsActivity.class)));
    }

    private void showCreateRoomDialog() {
        DialogUtils.textInput(
                this,
                getString(R.string.create_room_title),
                getString(R.string.create_room_prompt),
                getString(R.string.room_name),
                30,
                false,
                this::createRoom
        ).show();
    }

    private void createRoom(String roomName) {
        AlertDialog progress = new MaterialAlertDialogBuilder(this)
                .setMessage(R.string.creating_room)
                .setCancelable(false)
                .create();
        progress.show();
        createButton.setEnabled(false);
        joinButton.setEnabled(false);

        new Thread(() -> {
            try {
                RoomHost host = new RoomHost(
                        this,
                        roomName,
                        AppSettings.fileEnabled(this),
                        AppSettings.roomPassword(this)
                );
                host.start();
                runOnUiThread(() -> {
                    progress.dismiss();
                    createButton.setEnabled(true);
                    joinButton.setEnabled(true);
                    if (isFinishing() || isDestroyed()) {
                        host.close();
                        return;
                    }
                    ((ChatRoomApp) getApplication()).setRoomHost(host);
                    startActivity(new Intent(this, HostActivity.class));
                });
            } catch (Exception error) {
                runOnUiThread(() -> {
                    progress.dismiss();
                    createButton.setEnabled(true);
                    joinButton.setEnabled(true);
                    new MaterialAlertDialogBuilder(this)
                            .setTitle(R.string.create_room_title)
                            .setMessage(R.string.create_failed)
                            .setPositiveButton(R.string.close, null)
                            .show();
                });
            }
        }, "chatroom-create-room").start();
    }

}
