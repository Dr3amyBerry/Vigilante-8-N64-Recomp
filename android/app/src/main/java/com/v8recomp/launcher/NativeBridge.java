package com.v8recomp.launcher;

import android.view.Surface;

public final class NativeBridge {
    static {
        String process = App.getProcessName(null);
        System.loadLibrary((process.endsWith(":game2") ? Game.SECOND : Game.FIRST).library);
    }

    // N64 Controller bitmasks (matching ultramodern / src/main.cpp)
    public static final int N64_C_RIGHT = 0x0001;
    public static final int N64_C_LEFT  = 0x0002;
    public static final int N64_C_DOWN  = 0x0004;
    public static final int N64_C_UP    = 0x0008;
    public static final int N64_R       = 0x0010;
    public static final int N64_L       = 0x0020;
    public static final int N64_D_RIGHT = 0x0100;
    public static final int N64_D_LEFT  = 0x0200;
    public static final int N64_D_DOWN  = 0x0400;
    public static final int N64_D_UP    = 0x0800;
    public static final int N64_START   = 0x1000;
    public static final int N64_Z       = 0x2000;
    public static final int N64_B       = 0x4000;
    public static final int N64_A       = 0x8000;

    public static final int LANG_EN = 0;
    public static final int LANG_ES = 1;

    private NativeBridge() {}

    public static native boolean nativeStartGame(
            Surface surface,
            String romPath,
            String userDataDir,
            int langCode,
            boolean widescreen,
            int detail,
            boolean classic);

    public static native void nativeStopGame();

    /** The game stays frozen between these two calls. */
    public static native void nativeSurfaceDestroyed();
    public static native void nativeSurfaceCreated(Surface surface);

    public static native void nativeSetInput(int buttons, float stickX, float stickY);

    public static native void nativeSetLanguage(int langCode);

    /** Folder with the cars of the user. Has to be called before the game starts. */
    public static native void nativeSetCars(String folder);

    /** 0 without combos; otherwise the selected weapon, COMBO_READY moved one bit for each one that can fire, and how many there are. */
    public static final int COMBO_READY = 0x100;
    public static final int COMBO_COUNT_SHIFT = 12;
    public static native int nativeGetComboState();

    /** Center of the radar, weapon, armor or target (0 to 3), from 0 to 1 across the screen. Negative: next to the border. */
    public static native void nativeSetHudPosition(int piece, float x, float y);

    // ---------- Rooms of the local network ----------

    /** Looks for rooms until another of these functions is called. */
    public static native boolean nativeRoomSearch(String name);
    /** Joins the room of that address, or creates one if it's empty. */
    public static native boolean nativeRoomOpen(String address, String name);
    /** Text of v8::net::describe: a line for the state, and then one for each player or room. */
    public static native String nativeRoomState();
    public static native String nativeRoomAddresses();
    /** Only for the one that created the room. */
    public static native boolean nativeRoomBegin();
    public static native void nativeRoomLeave();

    /** Text of v8::net::describe_match: the trouble of the connection (-1 without a match), and then the messages from that number on. */
    public static native String nativeMatchState(int from);
    public static native void nativeMatchSay(String text);

    /** Fires a combo of the selected weapon, from 1. */
    public static native void nativeRequestCombo(int combo);
}
