package com.v8recomp.launcher;

import android.view.Surface;

public final class NativeBridge {
    static {
        System.loadLibrary("v8recomp");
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
            boolean hd2x,
            boolean classic);

    public static native void nativeStopGame();

    /** The game stays frozen between these two calls. */
    public static native void nativeSurfaceDestroyed();
    public static native void nativeSurfaceCreated(Surface surface);

    public static native void nativeSetInput(int buttons, float stickX, float stickY);

    public static native void nativeSetLanguage(int langCode);
}
