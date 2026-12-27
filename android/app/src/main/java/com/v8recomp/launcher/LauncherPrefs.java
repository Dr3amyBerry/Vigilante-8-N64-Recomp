package com.v8recomp.launcher;

import android.content.Context;
import android.content.SharedPreferences;

public final class LauncherPrefs {
    private static final String PREFS_NAME = "v8_recomp_prefs";
    private static final String KEY_LANG = "lang_code";
    private static final String KEY_WIDESCREEN = "widescreen";
    private static final String KEY_HD2X = "hd2x";
    private static final String KEY_CLASSIC = "classic_fps";
    private static final String KEY_TOUCH_MODE = "touch_mode";

    public static final int TOUCH_AUTO = 0;
    public static final int TOUCH_ALWAYS = 1;
    public static final int TOUCH_HIDDEN = 2;

    private final SharedPreferences prefs;

    public LauncherPrefs(Context ctx) {
        this.prefs = ctx.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE);
    }

    public int getLanguage() {
        return prefs.getInt(KEY_LANG, NativeBridge.LANG_ES);
    }

    public void setLanguage(int langCode) {
        prefs.edit().putInt(KEY_LANG, langCode).apply();
    }

    public boolean isWidescreen() {
        return prefs.getBoolean(KEY_WIDESCREEN, true);
    }

    public void setWidescreen(boolean enabled) {
        prefs.edit().putBoolean(KEY_WIDESCREEN, enabled).apply();
    }

    public boolean isHd2x() {
        return prefs.getBoolean(KEY_HD2X, false);
    }

    public boolean isClassic() {
        return prefs.getBoolean(KEY_CLASSIC, false);
    }

    public void setClassic(boolean enabled) {
        prefs.edit().putBoolean(KEY_CLASSIC, enabled).apply();
    }

    public void setHd2x(boolean enabled) {
        prefs.edit().putBoolean(KEY_HD2X, enabled).apply();
    }

    public int getTouchMode() {
        return prefs.getInt(KEY_TOUCH_MODE, TOUCH_AUTO);
    }

    public void setTouchMode(int mode) {
        prefs.edit().putInt(KEY_TOUCH_MODE, mode).apply();
    }
}
