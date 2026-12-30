package com.v8recomp.launcher;

import android.content.Context;
import android.content.SharedPreferences;

public final class LauncherPrefs {
    private static final String PREFS_NAME = "v8_recomp_prefs";
    private static final String KEY_LANG = "lang_code";
    private static final String KEY_WIDESCREEN = "widescreen";
    private static final String KEY_HD2X = "hd2x"; // Only read, from versions without detail levels.
    private static final String KEY_DETAIL = "detail";
    private static final String KEY_CLASSIC = "classic_fps";
    private static final String KEY_TOUCH_MODE = "touch_mode";
    private static final String KEY_GAMEPAD = "gamepad_map";
    private static final String KEY_LAYOUT_WIDE = "layout_wide";
    private static final String KEY_LAYOUT_CLASSIC = "layout_classic";

    public static final int DETAIL_LOW = 0;    // 320 wide, like the console without Expansion Pak.
    public static final int DETAIL_HIGH = 1;   // 640 wide.
    public static final int DETAIL_HD = 2;     // 640 wide, drawn at twice the size.

    public static final int PROFILE_CUSTOM = -1;
    public static final int PROFILE_SMOOTH = 0;
    public static final int PROFILE_BALANCED = 1;
    public static final int PROFILE_QUALITY = 2;
    public static final int PROFILE_CONSOLE = 3;
    // Detail, widescreen (0/1) and original frame rate (0/1) of each profile.
    private static final int[][] PROFILES = {
            {DETAIL_LOW, 1, 0}, {DETAIL_HIGH, 1, 0}, {DETAIL_HD, 1, 0}, {DETAIL_LOW, 0, 1}};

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

    public int getDetail() {
        return prefs.getInt(KEY_DETAIL, prefs.getBoolean(KEY_HD2X, false) ? DETAIL_HD : DETAIL_HIGH);
    }

    public void setDetail(int detail) {
        prefs.edit().putInt(KEY_DETAIL, detail).apply();
    }

    /** The profile isn't stored: it's the one that matches the current settings, if there is any. */
    public int getProfile() {
        for (int i = 0; i < PROFILES.length; i++) {
            if (PROFILES[i][0] == getDetail() && (PROFILES[i][1] == 1) == isWidescreen()
                    && (PROFILES[i][2] == 1) == isClassic()) return i;
        }
        return PROFILE_CUSTOM;
    }

    public void nextProfile() {
        int[] profile = PROFILES[(getProfile() + 1) % PROFILES.length];
        setDetail(profile[0]);
        setWidescreen(profile[1] == 1);
        setClassic(profile[2] == 1);
    }

    public boolean isClassic() {
        return prefs.getBoolean(KEY_CLASSIC, false);
    }

    public void setClassic(boolean enabled) {
        prefs.edit().putBoolean(KEY_CLASSIC, enabled).apply();
    }

    /** Places of the HUD and the touch buttons. The 4:3 screen has its own, as the buttons go outside of the game. */
    public float[] getLayout(boolean widescreen) {
        float[] layout = new float[TouchControlsView.NUM_ITEMS * 2];
        java.util.Arrays.fill(layout, -1.0f);
        String[] saved = prefs.getString(widescreen ? KEY_LAYOUT_WIDE : KEY_LAYOUT_CLASSIC, "").split(",");
        if (saved.length != layout.length && saved.length != layout.length - 2) return layout; // It didn't have the third combo
        try {
            for (int i = 0; i < saved.length; i++) layout[i] = Float.parseFloat(saved[i]);
        } catch (NumberFormatException error) {
            java.util.Arrays.fill(layout, -1.0f);
        }
        return layout;
    }

    public void setLayout(boolean widescreen, float[] layout) {
        StringBuilder text = new StringBuilder();
        for (float value : layout) text.append(text.length() > 0 ? "," : "").append(value);
        prefs.edit().putString(widescreen ? KEY_LAYOUT_WIDE : KEY_LAYOUT_CLASSIC, text.toString()).apply();
    }

    // ---------- Controls, in percentages ----------

    public static final String TOUCH_SENSITIVITY = "touch_sensitivity";
    public static final String TOUCH_OPACITY = "touch_opacity";
    public static final String PAD_SENSITIVITY = "pad_sensitivity";
    public static final String PAD_DEADZONE = "pad_deadzone";

    public static int sliderMin(String key) {
        return key.equals(PAD_DEADZONE) ? 0 : key.equals(TOUCH_OPACITY) ? 20 : 50;
    }

    public static int sliderMax(String key) {
        return key.equals(PAD_DEADZONE) ? 50 : key.equals(TOUCH_OPACITY) ? 100 : 200;
    }

    public int getSlider(String key) {
        int value = prefs.getInt(key, key.equals(PAD_DEADZONE) ? 15 : 100);
        return Math.max(sliderMin(key), Math.min(sliderMax(key), value));
    }

    public void setSlider(String key, int value) {
        prefs.edit().putInt(key, value).apply();
    }

    public int[] getGamepadMap() {
        String[] saved = prefs.getString(KEY_GAMEPAD, "").split(",");
        int[] map = new int[saved.length];
        try {
            for (int i = 0; i < saved.length; i++) map[i] = Integer.parseInt(saved[i]);
        } catch (NumberFormatException error) {
            return GamepadMap.defaults();
        }
        return GamepadMap.isValid(map) ? map : GamepadMap.defaults();
    }

    public void setGamepadMap(int[] map) {
        StringBuilder text = new StringBuilder();
        for (int action : map) text.append(text.length() > 0 ? "," : "").append(action);
        prefs.edit().putString(KEY_GAMEPAD, text.toString()).apply();
    }

    public void resetControls() {
        prefs.edit().remove(KEY_GAMEPAD).remove(TOUCH_SENSITIVITY).remove(TOUCH_OPACITY)
                .remove(PAD_SENSITIVITY).remove(PAD_DEADZONE).apply();
    }

    public int getTouchMode() {
        return prefs.getInt(KEY_TOUCH_MODE, TOUCH_AUTO);
    }

    public void setTouchMode(int mode) {
        prefs.edit().putInt(KEY_TOUCH_MODE, mode).apply();
    }

    Game getGame() {
        return prefs.getInt("game", 0) == 1 ? Game.SECOND : Game.FIRST;
    }

    void setGame(Game game) {
        prefs.edit().putInt("game", game.ordinal()).apply();
    }
}
