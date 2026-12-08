package com.lanbox.chatroom.ui;

import android.graphics.Color;
import android.os.Bundle;
import android.view.View;

import androidx.annotation.Nullable;
import androidx.appcompat.app.AppCompatActivity;
import androidx.core.graphics.Insets;
import androidx.core.view.ViewCompat;
import androidx.core.view.WindowCompat;
import androidx.core.view.WindowInsetsCompat;
import androidx.core.view.WindowInsetsControllerCompat;
import com.lanbox.chatroom.net.AppSettings;

public abstract class BaseActivity extends AppCompatActivity {
    @Override
    protected void onCreate(@Nullable Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        WindowCompat.setDecorFitsSystemWindows(getWindow(), false);
        getWindow().setStatusBarColor(Color.TRANSPARENT);
        getWindow().setNavigationBarColor(Color.TRANSPARENT);
        TextRules.setFontMode(AppSettings.FONT_SYSTEM);
    }

    protected void applyInsets(int contentId, boolean lightStatusIcons) {
        applyInsetsInternal(contentId, lightStatusIcons, true);
    }

    protected void applyInsetsFixedBottom(int contentId, boolean lightStatusIcons) {
        applyInsetsInternal(contentId, lightStatusIcons, false);
    }

    private void applyInsetsInternal(int contentId, boolean lightStatusIcons,
                                     boolean handleIme) {
        View content = findViewById(contentId);
        if (content == null) {
            return;
        }
        WindowInsetsControllerCompat controller =
                WindowCompat.getInsetsController(getWindow(), getWindow().getDecorView());
        controller.setAppearanceLightStatusBars(lightStatusIcons);
        controller.setAppearanceLightNavigationBars(false);

        ViewCompat.setOnApplyWindowInsetsListener(content, (view, windowInsets) -> {
            Insets bars = windowInsets.getInsets(WindowInsetsCompat.Type.systemBars());
            Insets ime = windowInsets.getInsets(WindowInsetsCompat.Type.ime());
            int bottom = handleIme ? Math.max(bars.bottom, ime.bottom) : bars.bottom;
            view.setPadding(bars.left, bars.top, bars.right, bottom);
            return windowInsets;
        });
        ViewCompat.requestApplyInsets(content);
    }

    @Override
    public void onContentChanged() {
        super.onContentChanged();
        View content = findViewById(android.R.id.content);
        if (content != null) {
            TextRules.installTree(content);
        }
    }

    @Override
    protected void onResume() {
        TextRules.setFontMode(AppSettings.FONT_SYSTEM);
        View content = findViewById(android.R.id.content);
        if (content != null) {
            TextRules.refreshFontTree(content);
        }
        super.onResume();
    }
}
