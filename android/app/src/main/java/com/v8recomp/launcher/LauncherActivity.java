package com.v8recomp.launcher;

import android.app.Activity;
import android.content.Intent;
import android.content.res.ColorStateList;
import android.graphics.Typeface;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.StateListDrawable;
import android.hardware.input.InputManager;
import android.net.Uri;
import android.os.Bundle;
import android.view.Gravity;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.View;
import android.view.WindowManager;
import android.view.DisplayCutout;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;

public final class LauncherActivity extends Activity implements InputManager.InputDeviceListener {
    private static final int PICK_ROM = 1;
    private static final int ROM_SIZE = 8 * 1024 * 1024;
    private static final String ROM_SHA256 =
            "fd75b40f561049b70b7e0bc652584062061fd17cf23e518700f5dcc5d4938799";
    private static final int AMBER = 0xffffb547;
    private static final int INK = 0xff14171b;
    private static final int WHITE = 0xfffff6e8;

    private LauncherPrefs prefs;
    private InputManager inputManager;
    private File rom;
    private boolean busy;
    private boolean ready;
    private TextView status, controls, sequel;
    private Button play, select, language, profile, aspect, quality, touch, frameRate, layout, controlSettings;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        prefs = new LauncherPrefs(this);
        inputManager = getSystemService(InputManager.class);
        rom = new File(getFilesDir(), "roms/v8_us.z64");
        buildUi();
        refresh();
        if (rom.isFile()) verifyRom(null);
    }

    @Override
    protected void onResume() {
        super.onResume();
        inputManager.registerInputDeviceListener(this, null);
        updateControls();
    }

    @Override
    protected void onPause() {
        inputManager.unregisterInputDeviceListener(this);
        super.onPause();
    }

    private int dp(int value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }

    private String label(String es, String en) {
        return prefs.getLanguage() == NativeBridge.LANG_ES ? es : en;
    }

    private TextView text(int size, int color) {
        TextView view = new TextView(this);
        view.setTextColor(color);
        view.setTextSize(size);
        view.setTypeface(Typeface.DEFAULT_BOLD);
        return view;
    }

    private GradientDrawable surface(int fill, int border) {
        GradientDrawable shape = new GradientDrawable();
        shape.setColor(fill);
        shape.setStroke(dp(2), border);
        shape.setCornerRadius(dp(9));
        return shape;
    }

    private Button button(LinearLayout column, boolean primary, View.OnClickListener action) {
        Button button = new Button(this);
        button.setAllCaps(false);
        button.setTypeface(Typeface.DEFAULT_BOLD);
        button.setTextSize(primary ? 19 : 15);
        button.setMinHeight(dp(primary ? 56 : 48));
        button.setPadding(dp(14), dp(8), dp(14), dp(8));
        int fill = primary ? AMBER : 0xff292e34;
        int foreground = primary ? INK : WHITE;
        StateListDrawable background = new StateListDrawable();
        background.addState(new int[]{-android.R.attr.state_enabled}, surface(0xff494949, 0xff494949));
        background.addState(new int[]{android.R.attr.state_pressed}, surface(0xffdc8023, WHITE));
        background.addState(new int[]{android.R.attr.state_focused}, surface(fill, WHITE));
        background.addState(new int[]{}, surface(fill, fill));
        button.setBackgroundTintList(null);
        button.setBackground(background);
        button.setTextColor(new ColorStateList(
                new int[][]{{-android.R.attr.state_enabled}, {}}, new int[]{0xffcccccc, foreground}));
        button.setOnClickListener(action);
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        params.topMargin = dp(8);
        column.addView(button, params);
        return button;
    }

    private LinearLayout column(LinearLayout row, float weight) {
        LinearLayout column = new LinearLayout(this);
        column.setOrientation(LinearLayout.VERTICAL);
        column.setPadding(dp(14), dp(8), dp(14), dp(8));
        row.addView(column, new LinearLayout.LayoutParams(0, -2, weight));
        return column;
    }

    private void buildUi() {
        WindowManager.LayoutParams window = getWindow().getAttributes();
        window.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        getWindow().setAttributes(window);
        applyImmersiveMode();
        getWindow().setStatusBarColor(INK);
        getWindow().setNavigationBarColor(INK);
        ScrollView scroll = new ScrollView(this);
        scroll.setBackgroundColor(INK);
        scroll.setFillViewport(true);
        LinearLayout row = new LinearLayout(this) {
            private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
            private final Path stripe = new Path();

            @Override
            protected void dispatchDraw(Canvas canvas) {
                float width = getWidth();
                float height = getHeight();
                paint.setColor(0xff1e2329);
                stripe.reset();
                stripe.moveTo(width * 0.58f, 0);
                stripe.lineTo(width, 0);
                stripe.lineTo(width, height);
                stripe.lineTo(width * 0.46f, height);
                stripe.close();
                canvas.drawPath(stripe, paint);
                paint.setColor(AMBER);
                paint.setStrokeWidth(dp(3));
                canvas.drawLine(width * 0.58f, 0, width * 0.46f, height, paint);
                super.dispatchDraw(canvas);
            }
        };
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.setPadding(dp(14), dp(10), dp(14), dp(10));
        scroll.setOnApplyWindowInsetsListener((view, insets) -> {
            DisplayCutout cutout = insets.getDisplayCutout();
            int left = cutout == null ? 0 : cutout.getSafeInsetLeft();
            int right = cutout == null ? 0 : cutout.getSafeInsetRight();
            row.setPadding(Math.max(dp(14), left), dp(10), Math.max(dp(14), right), dp(10));
            return insets;
        });
        scroll.addView(row);
        LinearLayout game = column(row, 1.15f);
        TextView title = text(42, WHITE);
        title.setTypeface(Typeface.create("sans-serif-condensed", Typeface.BOLD_ITALIC));
        title.setText("VIGILANTE 8");
        game.addView(title);
        TextView subtitle = text(14, AMBER);
        subtitle.setText("N64 RECOMP");
        subtitle.setLetterSpacing(0.16f);
        game.addView(subtitle);
        status = text(14, WHITE);
        status.setPadding(0, dp(14), 0, dp(4));
        game.addView(status);
        play = button(game, true, v -> launch());
        select = button(game, false, v -> pickRom());
        for (Button action : new Button[]{play, select}) {
            action.getLayoutParams().width = LinearLayout.LayoutParams.WRAP_CONTENT;
            action.setMinWidth(dp(190));
        }
        sequel = text(14, 0xffc1c7cf);
        sequel.setPadding(0, dp(16), 0, 0);
        game.addView(sequel);
        LinearLayout settings = column(row, 1);
        controls = text(14, AMBER);
        controls.setGravity(Gravity.CENTER);
        settings.addView(controls);
        language = button(settings, false, v -> {
            prefs.setLanguage(prefs.getLanguage() == NativeBridge.LANG_ES
                    ? NativeBridge.LANG_EN : NativeBridge.LANG_ES);
            refresh();
            updateControls();
        });
        profile = button(settings, false, v -> {
            prefs.nextProfile();
            refresh();
        });
        aspect = button(settings, false, v -> {
            prefs.setWidescreen(!prefs.isWidescreen());
            refresh();
        });
        frameRate = button(settings, false, v -> {
            prefs.setClassic(!prefs.isClassic());
            refresh();
        });
        quality = button(settings, false, v -> {
            prefs.setDetail((prefs.getDetail() + 1) % 3);
            refresh();
        });
        touch = button(settings, false, v -> {
            prefs.setTouchMode((prefs.getTouchMode() + 1) % 3);
            refresh();
        });
        layout = button(settings, false, v -> startActivity(new Intent(this, LayoutActivity.class)));
        controlSettings = button(settings, false, v -> startActivity(new Intent(this, ControlsActivity.class)));
        setContentView(scroll);
        play.requestFocus();
    }

    private void applyImmersiveMode() {
        getWindow().getDecorView().setSystemUiVisibility(
                View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_FULLSCREEN);
    }

    @Override
    public void onWindowFocusChanged(boolean focused) {
        super.onWindowFocusChanged(focused);
        if (focused) applyImmersiveMode();
    }

    private void refresh() {
        status.setText(busy ? label("Verificando ROM…", "Checking ROM…")
                : ready ? label("Vigilante 8 (USA) · ROM verificada", "Vigilante 8 (USA) · ROM verified")
                : label("Elige tu ROM de Vigilante 8 (USA) en formato .z64.",
                        "Choose your Vigilante 8 (USA) ROM in .z64 format."));
        play.setEnabled(!busy);
        play.setText(ready ? label("Jugar", "Play") : label("Seleccionar ROM", "Select ROM"));
        select.setVisibility(ready ? View.VISIBLE : View.GONE);
        select.setEnabled(!busy);
        select.setText(label("Cambiar ROM", "Change ROM"));
        sequel.setText("Vigilante 8: 2nd Offense  ·  " + label("Próximamente", "Coming soon"));
        language.setText(label("Idioma · Español", "Language · English"));
        aspect.setText(prefs.isWidescreen() ? label("Pantalla · Completa", "Screen · Full")
                : label("Pantalla · 4:3", "Screen · 4:3"));
        frameRate.setText(prefs.isClassic() ? label("FPS · Clásico", "FPS · Classic") : "FPS · 60");
        String[] sizes = {"320 × 240", "640 × 480", "HD 2×"};
        quality.setText(label("Resolución · ", "Resolution · ") + sizes[prefs.getDetail()]);
        profile.setText(label("Gráficos · ", "Graphics · ") + profileName());
        String mode = label("Automático", "Auto");
        if (prefs.getTouchMode() == LauncherPrefs.TOUCH_ALWAYS) mode = label("Siempre", "Always");
        if (prefs.getTouchMode() == LauncherPrefs.TOUCH_HIDDEN) mode = label("Oculto", "Hidden");
        controlSettings.setText(label("Configurar controles", "Control settings"));
        layout.setText(prefs.isWidescreen() ? label("Mover HUD y botones", "Move HUD and buttons")
                : label("Mover botones", "Move buttons"));
        touch.setText(label("Táctil · ", "Touch · ") + mode);
    }

    private String profileName() {
        switch (prefs.getProfile()) {
            case LauncherPrefs.PROFILE_SMOOTH: return label("Fluido", "Smooth");
            case LauncherPrefs.PROFILE_BALANCED: return label("Equilibrado", "Balanced");
            case LauncherPrefs.PROFILE_QUALITY: return label("Calidad (móvil potente)", "Quality (powerful phone)");
            case LauncherPrefs.PROFILE_CONSOLE: return label("Consola original", "Original console");
            default: return label("Personalizado", "Custom");
        }
    }

    private void updateControls() {
        for (int id : inputManager.getInputDeviceIds()) {
            InputDevice device = inputManager.getInputDevice(id);
            if (device != null && (device.supportsSource(InputDevice.SOURCE_GAMEPAD)
                    || device.supportsSource(InputDevice.SOURCE_JOYSTICK))) {
                controls.setText(label("Mando conectado · START para jugar", "Gamepad connected · START to play"));
                return;
            }
        }
        controls.setText(label("Pulsa A al inicio y START en el menú", "Press A at the title and START in the menu"));
    }

    private void pickRom() {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("*/*");
        startActivityForResult(intent, PICK_ROM);
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (request == PICK_ROM && result == RESULT_OK && data != null && data.getData() != null) {
            verifyRom(data.getData());
        }
    }

    private void verifyRom(Uri source) {
        busy = true;
        refresh();
        new Thread(() -> {
            boolean valid = false;
            File candidate = new File(rom.getParentFile(), "import.tmp");
            try {
                if (source == null) {
                    try (InputStream input = new java.io.FileInputStream(rom)) {
                        valid = check(input, null);
                    }
                } else {
                    rom.getParentFile().mkdirs();
                    try (InputStream input = getContentResolver().openInputStream(source);
                         FileOutputStream output = new FileOutputStream(candidate)) {
                        valid = input != null && check(input, output);
                    }
                    valid = valid && candidate.renameTo(rom);
                }
            } catch (IOException | SecurityException | NoSuchAlgorithmException error) {
                valid = false;
            } finally {
                if (source != null) candidate.delete();
            }
            boolean success = valid;
            runOnUiThread(() -> {
                if (isDestroyed() || isFinishing()) return;
                busy = false;
                if (success) ready = true;
                refresh();
                play.requestFocus();
                if (!success) {
                    Toast.makeText(this, label("Archivo inválido. Elige Vigilante 8 (USA) en formato .z64.",
                            "Invalid file. Choose Vigilante 8 (USA) in .z64 format."), Toast.LENGTH_LONG).show();
                }
            });
        }, "ROM verification").start();
    }

    private boolean check(InputStream input, FileOutputStream output) throws IOException, NoSuchAlgorithmException {
        MessageDigest digest = MessageDigest.getInstance("SHA-256");
        byte[] buffer = new byte[65536];
        int size = 0;
        int count;
        while ((count = input.read(buffer)) != -1) {
            size += count;
            if (size > ROM_SIZE) return false;
            digest.update(buffer, 0, count);
            if (output != null) output.write(buffer, 0, count);
        }
        if (size != ROM_SIZE) return false;
        StringBuilder hash = new StringBuilder();
        for (byte value : digest.digest()) hash.append(String.format("%02x", value & 0xff));
        return ROM_SHA256.contentEquals(hash);
    }

    private void launch() {
        if (busy) return;
        if (!ready) {
            pickRom();
            return;
        }
        Intent intent = new Intent(this, GameActivity.class);
        intent.putExtra(GameActivity.EXTRA_ROM_PATH, rom.getAbsolutePath());
        intent.putExtra(GameActivity.EXTRA_USER_DIR, new File(getFilesDir(), "v8_userdata").getAbsolutePath());
        intent.putExtra(GameActivity.EXTRA_LANG, prefs.getLanguage());
        intent.putExtra(GameActivity.EXTRA_WIDESCREEN, prefs.isWidescreen());
        intent.putExtra(GameActivity.EXTRA_DETAIL, prefs.getDetail());
        intent.putExtra(GameActivity.EXTRA_CLASSIC, prefs.isClassic());
        intent.putExtra(GameActivity.EXTRA_TOUCH_MODE, prefs.getTouchMode());
        intent.putExtra(GameActivity.EXTRA_GAMEPAD, prefs.getGamepadMap());
        for (String key : new String[]{LauncherPrefs.TOUCH_SENSITIVITY, LauncherPrefs.TOUCH_OPACITY,
                LauncherPrefs.PAD_SENSITIVITY, LauncherPrefs.PAD_DEADZONE}) {
            intent.putExtra(key, prefs.getSlider(key));
        }
        intent.putExtra(GameActivity.EXTRA_LAYOUT, prefs.getLayout(prefs.isWidescreen()));
        startActivity(intent);
    }

    @Override
    public boolean onKeyDown(int keyCode, KeyEvent event) {
        if (keyCode == KeyEvent.KEYCODE_BUTTON_START || keyCode == KeyEvent.KEYCODE_BUTTON_A) {
            if (event.getRepeatCount() == 0) {
                View focus = getCurrentFocus();
                if (keyCode == KeyEvent.KEYCODE_BUTTON_A && focus instanceof Button) focus.performClick();
                else launch();
            }
            return true;
        }
        return super.onKeyDown(keyCode, event);
    }

    @Override public void onInputDeviceAdded(int id) { updateControls(); }
    @Override public void onInputDeviceRemoved(int id) { updateControls(); }
    @Override public void onInputDeviceChanged(int id) { updateControls(); }
}
