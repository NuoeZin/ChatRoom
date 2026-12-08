package com.lanbox.chatroom.ui;

import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.os.Bundle;
import android.view.View;
import android.view.ViewGroup;
import android.widget.TextView;
import android.widget.Toast;
import android.widget.CheckBox;

import com.google.android.material.dialog.MaterialAlertDialogBuilder;
import com.google.android.material.tabs.TabLayout;
import com.google.android.material.textfield.TextInputEditText;
import com.lanbox.chatroom.ChatRoomApp;
import com.lanbox.chatroom.R;
import com.lanbox.chatroom.net.AppSettings;
import com.lanbox.chatroom.net.RoomHost;

import java.io.File;
import java.util.Locale;

public final class SettingsActivity extends BaseActivity {
    private static final String REPOSITORY = "https://github.com/NuoeZin/ChatRoom";
    private TextView fontButton;
    private TextView fontValue;
    private TextView fileUsage;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        setContentView(R.layout.activity_settings);
        applyInsets(R.id.content, false);

        findViewById(R.id.backButton).setOnClickListener(view -> finish());
        View settingsTab = findViewById(R.id.settingsTab);
        View aboutTab = findViewById(R.id.aboutTab);
        TabLayout tabs = findViewById(R.id.settingsTabs);
        TabLayout.Tab settingsNav = tabs.newTab().setText(R.string.settings);
        TabLayout.Tab aboutNav = tabs.newTab().setText(R.string.about);
        tabs.addTab(settingsNav);
        tabs.addTab(aboutNav);
        setTabWidth(settingsNav);
        setTabWidth(aboutNav);
        tabs.addOnTabSelectedListener(new TabLayout.OnTabSelectedListener() {
            @Override
            public void onTabSelected(TabLayout.Tab tab) {
                boolean showAbout = tab.getPosition() == 1;
                settingsTab.setVisibility(showAbout ? View.GONE : View.VISIBLE);
                aboutTab.setVisibility(showAbout ? View.VISIBLE : View.GONE);
            }

            @Override
            public void onTabUnselected(TabLayout.Tab tab) {
            }

            @Override
            public void onTabReselected(TabLayout.Tab tab) {
            }
        });

        TextView aboutDescription = findViewById(R.id.aboutDescription);
        TextRules.setText(aboutDescription, getString(R.string.about_description));

        fontButton = findViewById(R.id.fontButton);
        fontValue = findViewById(R.id.fontValue);
        fontButton.setVisibility(View.GONE);
        fontValue.setVisibility(View.GONE);
        findViewById(R.id.fontHelp).setVisibility(View.GONE);

        CheckBox fileSwitch = findViewById(R.id.fileSwitch);
        fileSwitch.setChecked(AppSettings.fileEnabled(this));
        fileSwitch.setOnCheckedChangeListener((button, checked) ->
                AppSettings.setFileEnabled(this, checked));

        TextInputEditText password = findViewById(R.id.passwordInput);
        password.setText(AppSettings.roomPassword(this));
        password.setOnFocusChangeListener((view, focused) -> {
            if (!focused) {
                savePassword(password);
            }
        });

        fileUsage = findViewById(R.id.fileUsage);
        findViewById(R.id.clearFilesButton).setOnClickListener(view -> confirmClearFiles());
        findViewById(R.id.githubButton).setOnClickListener(view -> {
            ClipboardManager clipboard =
                    (ClipboardManager) getSystemService(Context.CLIPBOARD_SERVICE);
            clipboard.setPrimaryClip(ClipData.newPlainText("GitHub", REPOSITORY));
            Toast.makeText(this, R.string.link_copied, Toast.LENGTH_SHORT).show();
        });
        refreshFontLabel();
        refreshFileUsage();
    }

    private void setTabWidth(TabLayout.Tab tab) {
        int width = Math.round(112 * getResources().getDisplayMetrics().density);
        tab.view.setMinimumWidth(width);
        ViewGroup.LayoutParams params = tab.view.getLayoutParams();
        params.width = width;
        tab.view.setLayoutParams(params);
    }

    @Override
    protected void onPause() {
        TextInputEditText password = findViewById(R.id.passwordInput);
        savePassword(password);
        super.onPause();
    }

    private void savePassword(TextInputEditText password) {
        AppSettings.setRoomPassword(this, password.getText() == null
                ? "" : password.getText().toString());
    }

    private void showFontChooser() {
        String[] labels = getResources().getStringArray(R.array.font_names);
        String current = AppSettings.fontMode(this);
        int checked = AppSettings.FONT_SYSTEM.equals(current) ? 1 : 0;
        new MaterialAlertDialogBuilder(this)
                .setTitle(R.string.select_font)
                .setSingleChoiceItems(labels, checked, (dialog, which) -> {
                    AppSettings.setFontMode(
                            this,
                            which == 1 ? AppSettings.FONT_SYSTEM : AppSettings.FONT_MINECRAFT
                    );
                    dialog.dismiss();
                    recreate();
                })
                .setNegativeButton(R.string.cancel, null)
                .show();
    }

    private void refreshFontLabel() {
        TextRules.setText(fontValue, "系统字体");
    }

    private void confirmClearFiles() {
        new MaterialAlertDialogBuilder(this)
                .setTitle(R.string.clear_room_files)
                .setMessage(R.string.clear_room_files_confirm)
                .setNegativeButton(R.string.cancel, null)
                .setPositiveButton(R.string.clear, (dialog, which) -> clearFiles())
                .show();
    }

    private void clearFiles() {
        RoomHost host = ((ChatRoomApp) getApplication()).getRoomHost();
        if (host != null && host.isRunning()) {
            host.clearRoomFiles();
        } else {
            deleteChildren(new File(getCacheDir(), "chatroom_files"));
        }
        refreshFileUsage();
        Toast.makeText(this, R.string.room_files_cleared, Toast.LENGTH_SHORT).show();
    }

    private void refreshFileUsage() {
        long bytes = directorySize(new File(getCacheDir(), "chatroom_files"));
        fileUsage.setText(getString(R.string.file_usage, formatSize(bytes)));
    }

    private static long directorySize(File file) {
        if (file == null || !file.exists()) {
            return 0;
        }
        if (file.isFile()) {
            return file.length();
        }
        long size = 0;
        File[] children = file.listFiles();
        if (children != null) {
            for (File child : children) {
                size += directorySize(child);
            }
        }
        return size;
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

    private static String formatSize(long bytes) {
        if (bytes >= 1024L * 1024L) {
            return String.format(Locale.US, "%.1f MB", bytes / 1024.0 / 1024.0);
        }
        if (bytes >= 1024L) {
            return String.format(Locale.US, "%.1f KB", bytes / 1024.0);
        }
        return bytes + " B";
    }
}
