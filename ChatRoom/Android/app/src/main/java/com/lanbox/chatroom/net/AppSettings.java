package com.lanbox.chatroom.net;

import android.content.Context;
import android.content.SharedPreferences;

public final class AppSettings {
    private static final String PREFS = "chatroom_settings";
    private static final String KEY_FONT = "font_mode";
    private static final String KEY_FILES = "file_enabled";

    public static final String FONT_MINECRAFT = "minecraft";
    public static final String FONT_SYSTEM = "system";

    private AppSettings() {
    }

    public static SharedPreferences preferences(Context context) {
        return context.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
    }

    public static String fontMode(Context context) {
        String value = preferences(context).getString(KEY_FONT, FONT_MINECRAFT);
        return FONT_SYSTEM.equals(value) ? FONT_SYSTEM : FONT_MINECRAFT;
    }

    public static void setFontMode(Context context, String value) {
        preferences(context).edit().putString(
                KEY_FONT,
                FONT_SYSTEM.equals(value) ? FONT_SYSTEM : FONT_MINECRAFT
        ).apply();
    }

    public static boolean fileEnabled(Context context) {
        return preferences(context).getBoolean(KEY_FILES, true);
    }

    public static void setFileEnabled(Context context, boolean enabled) {
        preferences(context).edit().putBoolean(KEY_FILES, enabled).apply();
    }

}
