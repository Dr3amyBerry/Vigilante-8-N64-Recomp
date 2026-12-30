package com.v8recomp.launcher;

import android.app.Activity;
import android.graphics.Color;
import android.graphics.drawable.GradientDrawable;
import android.os.Build;
import android.os.Bundle;
import android.view.Gravity;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.View;
import android.view.WindowManager;
import android.widget.FrameLayout;
import android.widget.TextView;

import java.io.File;

/**
 * Fullscreen Vulkan gameplay activity hosting the native Vigilante 8 engine,
 * zero-GC touch controls, and full hardware gamepad input.
 */
public class GameActivity extends Activity
        implements SurfaceHolder.Callback, TouchControlsView.InputListener {

    public static final String EXTRA_ROM_PATH = "rom_path";
    public static final String EXTRA_USER_DIR = "user_dir";
    public static final String EXTRA_LANG = "lang_code";
    public static final String EXTRA_WIDESCREEN = "widescreen";
    public static final String EXTRA_DETAIL = "detail";
    public static final String EXTRA_CLASSIC = "classic_fps";
    public static final String EXTRA_TOUCH_MODE = "touch_mode";
    public static final String EXTRA_LAYOUT = "layout";
    public static final String EXTRA_GAMEPAD = "gamepad";

    private SurfaceView surfaceView;
    private TouchControlsView touchControls;
    private TextView exitPill;
    private MatchView matchView;

    private String romPath;
    private String userDir;
    private int langCode;
    private boolean widescreen;
    private int detail;
    private boolean classic;
    private int touchMode;
    private boolean gameStarted;

    // Primitive input state (ZERO allocations per input event)
    private int touchButtons;
    private float touchX;
    private float touchY;
    private int padButtons;
    private float padX;
    private float padY;
    private int padHatMask;
    private int padFixedMask;
    private long heldKeys; // One bit for each input of GamepadMap
    private int heldAxes;
    private int[] gamepadMap;
    private float touchSensitivity;
    private float padSensitivity;
    private float padDeadzone;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);

        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        getWindow().setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_ADJUST_NOTHING);
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
            WindowManager.LayoutParams lp = getWindow().getAttributes();
            lp.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
            getWindow().setAttributes(lp);
        }
        applyImmersiveMode();

        romPath = getIntent().getStringExtra(EXTRA_ROM_PATH);
        userDir = getIntent().getStringExtra(EXTRA_USER_DIR);
        langCode = getIntent().getIntExtra(EXTRA_LANG, NativeBridge.LANG_ES);
        widescreen = getIntent().getBooleanExtra(EXTRA_WIDESCREEN, true);
        detail = getIntent().getIntExtra(EXTRA_DETAIL, LauncherPrefs.DETAIL_HIGH);
        classic = getIntent().getBooleanExtra(EXTRA_CLASSIC, false);
        touchMode = getIntent().getIntExtra(EXTRA_TOUCH_MODE, LauncherPrefs.TOUCH_AUTO);
        gamepadMap = getIntent().getIntArrayExtra(EXTRA_GAMEPAD);
        if (!GamepadMap.isValid(gamepadMap)) gamepadMap = GamepadMap.defaults();
        touchSensitivity = getIntent().getIntExtra(LauncherPrefs.TOUCH_SENSITIVITY, 100) / 100.0f;
        padSensitivity = getIntent().getIntExtra(LauncherPrefs.PAD_SENSITIVITY, 100) / 100.0f;
        padDeadzone = getIntent().getIntExtra(LauncherPrefs.PAD_DEADZONE, 15) / 100.0f;

        FrameLayout root = new FrameLayout(this);
        root.setBackgroundColor(Color.BLACK);

        surfaceView = new SurfaceView(this);
        FrameLayout.LayoutParams video = new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT, Gravity.CENTER);
        android.util.DisplayMetrics screen = new android.util.DisplayMetrics();
        getWindowManager().getDefaultDisplay().getRealMetrics(screen);
        int videoWidth = screen.widthPixels;
        int videoHeight = screen.heightPixels;
        if (detail != LauncherPrefs.DETAIL_HD) {
            // Keep the game at native internal resolution. Let the compositor scale
            // the output separately from the full-resolution touch controls.
            if (videoHeight > 480) {
                int width = Math.round(480f * videoWidth / videoHeight);
                surfaceView.getHolder().setFixedSize(width, 480);
            }
        }
        surfaceView.getHolder().addCallback(this);
        root.addView(surfaceView, video);

        touchControls = new TouchControlsView(this);
        touchControls.useSideMargins = !widescreen;
        touchControls.threeCombos = this instanceof SecondGameActivity;
        touchControls.setSpanishLabels(langCode == NativeBridge.LANG_ES);
        touchControls.setLayout(getIntent().getFloatArrayExtra(EXTRA_LAYOUT));
        touchControls.setAlpha(getIntent().getIntExtra(LauncherPrefs.TOUCH_OPACITY, 100) / 100.0f);
        touchControls.setInputListener(this);
        if (touchMode == LauncherPrefs.TOUCH_HIDDEN) {
            showTouchControls(false);
        }
        root.addView(touchControls, new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT,
                FrameLayout.LayoutParams.MATCH_PARENT));

        // Subtle top-center exit button to return to Launcher
        exitPill = new TextView(this);
        exitPill.setText(langCode == NativeBridge.LANG_ES ? "MENU" : "MENU");
        exitPill.setTextColor(0xDDFFE8B5);
        exitPill.setTextSize(11.0f);
        exitPill.setPadding(24, 8, 24, 8);
        GradientDrawable pillBg = new GradientDrawable();
        pillBg.setColor(0x66121216);
        pillBg.setCornerRadius(24.0f);
        pillBg.setStroke(2, 0x88FFA030);
        exitPill.setBackground(pillBg);
        exitPill.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                stopAndExit();
            }
        });
        FrameLayout.LayoutParams pillLp = new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.WRAP_CONTENT,
                FrameLayout.LayoutParams.WRAP_CONTENT);
        pillLp.gravity = Gravity.TOP | Gravity.CENTER_HORIZONTAL;
        pillLp.topMargin = 14;
        root.addView(exitPill, pillLp);

        matchView = new MatchView(this, langCode == NativeBridge.LANG_ES);
        root.addView(matchView, new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT));

        setContentView(root);
        // The movements of the sticks reach the game right away, and not on the next refresh of the display.
        if (Build.VERSION.SDK_INT >= 30) root.requestUnbufferedDispatch(InputDevice.SOURCE_CLASS_JOYSTICK);
    }

    private void showTouchControls(boolean visible) {
        touchControls.setVisibility(visible ? View.VISIBLE : View.GONE);
        touchControls.updateHud();
    }

    private void applyImmersiveMode() {
        View decor = getWindow().getDecorView();
        decor.setSystemUiVisibility(
                View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                        | View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                        | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                        | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                        | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                        | View.SYSTEM_UI_FLAG_FULLSCREEN);
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) {
            applyImmersiveMode();
        }
    }

    @Override
    public void surfaceCreated(SurfaceHolder holder) {
        if (gameStarted) {
            NativeBridge.nativeSurfaceCreated(holder.getSurface());
        } else if (romPath != null && userDir != null) {
            File cars = getExternalFilesDir("cars"); // A place that can be reached with a USB cable
            if (cars != null) NativeBridge.nativeSetCars(cars.getAbsolutePath());
            gameStarted = NativeBridge.nativeStartGame(
                    holder.getSurface(), romPath, userDir, langCode, widescreen, detail, classic);
        }
    }

    @Override
    public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {
        // RT64 handles Vulkan swapchain resize automatically on present/acquire
    }

    @Override
    public void surfaceDestroyed(SurfaceHolder holder) {
        // Keep engine alive briefly or stop cleanly if finishing
        if (isFinishing()) {
            NativeBridge.nativeStopGame();
            gameStarted = false;
        } else if (gameStarted) {
            // The buttons held when leaving would never be released.
            touchButtons = 0;
            touchX = 0.0f;
            touchY = 0.0f;
            updateHeld(0, 0);
            padFixedMask = 0;
            padHatMask = 0;
            padX = 0.0f;
            padY = 0.0f;
            NativeBridge.nativeSetInput(0, 0.0f, 0.0f);
            NativeBridge.nativeSurfaceDestroyed();
        }
    }

    private void stopAndExit() {
        NativeBridge.nativeSetInput(0, 0.0f, 0.0f);
        NativeBridge.nativeStopGame();
        gameStarted = false;
        finish();
    }

    @Override
    protected void onDestroy() {
        if (gameStarted) {
            NativeBridge.nativeSetInput(0, 0.0f, 0.0f);
            NativeBridge.nativeStopGame();
            gameStarted = false;
        }
        super.onDestroy();
        // Dedicated :game process ensures a completely fresh N64 runtime on every relaunch
        android.os.Process.killProcess(android.os.Process.myPid());
    }

    // ---------- Zero-GC Input Merging (Touch + Hardware Gamepad) ----------

    private void pushCombinedInput() {
        int combinedButtons = touchButtons | padButtons | padHatMask | padFixedMask;
        float outX = (Math.abs(padX) >= Math.abs(touchX)) ? padX : touchX;
        float outY = (Math.abs(padY) >= Math.abs(touchY)) ? padY : touchY;
        NativeBridge.nativeSetInput(combinedButtons, outX, outY);
    }

    @Override
    public void onTouchInputChanged(int buttons, float stickX, float stickY) {
        touchButtons = buttons;
        touchX = limit(stickX * touchSensitivity);
        touchY = limit(stickY * touchSensitivity);
        pushCombinedInput();
    }

    private static int fixedMask(int keyCode) {
        switch (keyCode) {
            case KeyEvent.KEYCODE_DPAD_CENTER: return NativeBridge.N64_A;
            case KeyEvent.KEYCODE_DPAD_UP: return NativeBridge.N64_D_UP;
            case KeyEvent.KEYCODE_DPAD_DOWN: return NativeBridge.N64_D_DOWN;
            case KeyEvent.KEYCODE_DPAD_LEFT: return NativeBridge.N64_D_LEFT;
            case KeyEvent.KEYCODE_DPAD_RIGHT: return NativeBridge.N64_D_RIGHT;
            default: return 0;
        }
    }

    /** Several buttons can do the same, so the state is worked out again from the ones that are held. */
    private void updateHeld(long keys, int axes) {
        long pressed = (keys | axes) & ~(heldKeys | heldAxes);
        heldKeys = keys;
        heldAxes = axes;
        long held = keys | axes;
        int buttons = 0;
        for (int i = 0; i < gamepadMap.length; i++) {
            if ((held >> i & 1) == 0) continue;
            int action = gamepadMap[i];
            buttons |= GamepadMap.mask(action);
            if ((pressed >> i & 1) != 0 && action >= GamepadMap.COMBO_1) {
                NativeBridge.nativeRequestCombo(action - GamepadMap.COMBO_1 + 1);
            }
        }
        padButtons = buttons;
    }

    private void hideTouchControls() {
        if (touchMode == LauncherPrefs.TOUCH_AUTO && touchControls.getVisibility() == View.VISIBLE) {
            touchControls.resetInput();
            showTouchControls(false);
        }
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        int keyCode = event.getKeyCode();
        if (matchView.isWriting()) {
            if (keyCode != KeyEvent.KEYCODE_BACK) return super.dispatchKeyEvent(event);
            if (event.getAction() == KeyEvent.ACTION_UP) matchView.write(false);
            return true;
        }
        if (keyCode == KeyEvent.KEYCODE_BACK && !GamepadMap.isGamepad(event.getSource())) {
            if (event.getAction() == KeyEvent.ACTION_UP) {
                stopAndExit();
            }
            return true;
        }
        int input = GamepadMap.inputOfKey(keyCode);
        int mask = fixedMask(keyCode);
        if (mask != 0 || input >= 0) {
            hideTouchControls();
            boolean down = event.getAction() == KeyEvent.ACTION_DOWN;
            if (input >= 0) {
                updateHeld(down ? heldKeys | 1L << input : heldKeys & ~(1L << input), heldAxes);
            } else {
                padFixedMask = down ? padFixedMask | mask : padFixedMask & ~mask;
            }
            pushCombinedInput();
            return true;
        }
        return super.dispatchKeyEvent(event);
    }

    // It starts from zero right after the dead zone, so that small turns are possible.
    private float stick(float value) {
        float size = (Math.abs(value) - padDeadzone) / (1.0f - padDeadzone);
        return size <= 0.0f ? 0.0f : limit(Math.signum(value) * size * padSensitivity);
    }

    private static float limit(float value) {
        return Math.max(-1.0f, Math.min(1.0f, value));
    }

    @Override
    public boolean dispatchGenericMotionEvent(MotionEvent event) {
        if ((event.getSource() & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK
                && event.getAction() == MotionEvent.ACTION_MOVE) {
            hideTouchControls();

            padX = stick(event.getAxisValue(MotionEvent.AXIS_X));
            padY = -stick(event.getAxisValue(MotionEvent.AXIS_Y));

            float hatX = event.getAxisValue(MotionEvent.AXIS_HAT_X);
            float hatY = event.getAxisValue(MotionEvent.AXIS_HAT_Y);
            int hat = 0;
            if (hatX < -0.5f) hat |= NativeBridge.N64_D_LEFT;
            if (hatX >  0.5f) hat |= NativeBridge.N64_D_RIGHT;
            if (hatY < -0.5f) hat |= NativeBridge.N64_D_UP;
            if (hatY >  0.5f) hat |= NativeBridge.N64_D_DOWN;
            padHatMask = hat;

            updateHeld(heldKeys, GamepadMap.inputsOfAxes(event));

            pushCombinedInput();
            return true;
        }
        return super.dispatchGenericMotionEvent(event);
    }

    @Override
    public boolean dispatchTouchEvent(MotionEvent ev) {
        if (touchMode == LauncherPrefs.TOUCH_AUTO
                && ev.getActionMasked() == MotionEvent.ACTION_DOWN
                && touchControls.getVisibility() != View.VISIBLE) {
            showTouchControls(true);
        }
        return super.dispatchTouchEvent(ev);
    }
}
