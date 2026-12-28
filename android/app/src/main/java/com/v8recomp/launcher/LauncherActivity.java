package com.v8recomp.launcher;

import android.app.Activity;
import android.content.Intent;
import android.hardware.input.InputManager;
import android.net.Uri;
import android.os.Bundle;
import android.text.SpannableString;
import android.text.style.ForegroundColorSpan;
import android.text.style.RelativeSizeSpan;
import android.view.Gravity;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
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

    private LauncherPrefs prefs;
    private LauncherStyle style;
    private InputManager inputManager;
    private File rom;
    private boolean busy;
    private boolean ready;
    private TextView status, heading, controls, sequel;
    private Button play, multiplayer, mods, select, language, profile, aspect, quality, touch, frameRate, layout, controlSettings;
    private final Button[] headers = new Button[3];
    private final LinearLayout[] contents = new LinearLayout[3];
    private int open = -1; // Part of the settings that is open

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

    private String label(String es, String en) {
        return prefs.getLanguage() == NativeBridge.LANG_ES ? es : en;
    }

    private void buildUi() {
        style = new LauncherStyle(this, true);
        LinearLayout row = style.screen();
        LinearLayout game = style.column(row, 1.15f);
        style.title(game, "VIGILANTE 8", 42);
        TextView subtitle = style.text(14, LauncherStyle.AMBER);
        subtitle.setText("N64 RECOMP");
        subtitle.setLetterSpacing(0.16f);
        game.addView(subtitle);
        status = style.text(14, LauncherStyle.WHITE);
        status.setPadding(0, style.dp(14), 0, style.dp(4));
        game.addView(status);
        play = style.button(game, true, v -> launch(GameActivity.class));
        multiplayer = style.button(game, false, v -> launch(LobbyActivity.class));
        mods = style.button(game, false, v -> {
            Intent intent = new Intent(this, ModsActivity.class);
            intent.putExtra(GameActivity.EXTRA_LANG, prefs.getLanguage());
            startActivity(intent);
        });
        mods.setText("Mods");
        style.narrow(play);
        style.narrow(multiplayer);
        style.narrow(mods);
        sequel = style.text(14, LauncherStyle.GRAY);
        sequel.setPadding(0, style.dp(16), 0, 0);
        game.addView(sequel);

        LinearLayout settings = style.column(row, 1);
        heading = style.text(18, LauncherStyle.AMBER);
        settings.addView(heading);
        LinearLayout graphics = section(settings, 0);
        LinearLayout input = section(settings, 1);
        LinearLayout general = section(settings, 2);
        profile = style.button(graphics, false, v -> {
            prefs.nextProfile();
            refresh();
        });
        aspect = style.button(graphics, false, v -> {
            prefs.setWidescreen(!prefs.isWidescreen());
            refresh();
        });
        frameRate = style.button(graphics, false, v -> {
            prefs.setClassic(!prefs.isClassic());
            refresh();
        });
        quality = style.button(graphics, false, v -> {
            prefs.setDetail((prefs.getDetail() + 1) % 3);
            refresh();
        });
        touch = style.button(input, false, v -> {
            prefs.setTouchMode((prefs.getTouchMode() + 1) % 3);
            refresh();
        });
        layout = style.button(input, false, v -> startActivity(new Intent(this, LayoutActivity.class)));
        controlSettings = style.button(input, false, v -> startActivity(new Intent(this, ControlsActivity.class)));
        language = style.button(general, false, v -> {
            prefs.setLanguage(prefs.getLanguage() == NativeBridge.LANG_ES
                    ? NativeBridge.LANG_EN : NativeBridge.LANG_ES);
            refresh();
            updateControls();
        });
        select = style.button(general, false, v -> pickRom());
        controls = style.text(13, LauncherStyle.GRAY);
        controls.setPadding(0, style.dp(12), 0, 0);
        settings.addView(controls);
        play.requestFocus();
    }

    /** A part of the settings: its button opens it and closes the others. */
    private LinearLayout section(LinearLayout column, int index) {
        headers[index] = style.button(column, false, v -> {
            open = open == index ? -1 : index;
            refresh();
        });
        LinearLayout content = new LinearLayout(this);
        content.setOrientation(LinearLayout.VERTICAL);
        content.setPadding(style.dp(18), 0, 0, 0);
        column.addView(content);
        contents[index] = content;
        return content;
    }

    private void header(int index, String name, String summary) {
        SpannableString text = new SpannableString((open == index ? "▾  " : "▸  ") + name + "\n" + summary);
        int from = text.length() - summary.length();
        text.setSpan(new RelativeSizeSpan(0.8f), from, text.length(), 0);
        text.setSpan(new ForegroundColorSpan(LauncherStyle.GRAY), from, text.length(), 0);
        headers[index].setText(text);
        headers[index].setGravity(Gravity.CENTER_VERTICAL);
        contents[index].setVisibility(open == index ? View.VISIBLE : View.GONE);
    }

    @Override
    public void onWindowFocusChanged(boolean focused) {
        super.onWindowFocusChanged(focused);
        if (focused) style.immersive();
    }

    private void refresh() {
        status.setText(busy ? label("Verificando ROM…", "Checking ROM…")
                : ready ? label("Vigilante 8 (USA) · ROM verificada", "Vigilante 8 (USA) · ROM verified")
                : label("Elige tu ROM de Vigilante 8 (USA) en formato .z64.",
                        "Choose your Vigilante 8 (USA) ROM in .z64 format."));
        play.setEnabled(!busy);
        play.setText(ready ? label("Jugar", "Play") : label("Seleccionar ROM", "Select ROM"));
        multiplayer.setEnabled(!busy && ready);
        multiplayer.setText(label("Multijugador", "Multiplayer"));
        select.setEnabled(!busy);
        select.setText(ready ? label("Cambiar ROM", "Change ROM") : label("Seleccionar ROM", "Select ROM"));
        sequel.setText("Vigilante 8: 2nd Offense  ·  " + label("Próximamente", "Coming soon"));
        language.setText(label("Idioma · Español", "Language · English"));
        aspect.setText(prefs.isWidescreen() ? label("Pantalla · Completa", "Screen · Full")
                : label("Pantalla · 4:3", "Screen · 4:3"));
        frameRate.setText(prefs.isClassic() ? label("FPS · Clásico", "FPS · Classic") : "FPS · 60");
        String[] sizes = {"320 × 240", "640 × 480", "HD 2×"};
        quality.setText(label("Resolución · ", "Resolution · ") + sizes[prefs.getDetail()]);
        profile.setText(label("Perfil · ", "Profile · ") + profileName());
        String mode = label("Automático", "Auto");
        if (prefs.getTouchMode() == LauncherPrefs.TOUCH_ALWAYS) mode = label("Siempre", "Always");
        if (prefs.getTouchMode() == LauncherPrefs.TOUCH_HIDDEN) mode = label("Oculto", "Hidden");
        controlSettings.setText(label("Configurar controles", "Control settings"));
        layout.setText(prefs.isWidescreen() ? label("Mover HUD y botones", "Move HUD and buttons")
                : label("Mover botones", "Move buttons"));
        touch.setText(label("Botones táctiles · ", "Touch buttons · ") + mode);
        heading.setText(label("Configuración", "Settings"));
        header(0, label("Gráficos", "Graphics"), profileName() + "  ·  " + (prefs.isWidescreen()
                ? label("Pantalla completa", "Full screen") : "4:3") + "  ·  " + (prefs.isClassic()
                ? label("FPS clásico", "Classic FPS") : "60 FPS"));
        header(1, label("Controles", "Controls"), label("Pantalla táctil, mando y HUD", "Touch screen, gamepad and HUD"));
        header(2, "General", label("Idioma y ROM", "Language and ROM"));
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

    private void launch(Class<?> screen) {
        if (busy) return;
        if (!ready) {
            pickRom();
            return;
        }
        Intent intent = new Intent(this, screen);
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
                else launch(GameActivity.class);
            }
            return true;
        }
        return super.onKeyDown(keyCode, event);
    }

    @Override public void onInputDeviceAdded(int id) { updateControls(); }
    @Override public void onInputDeviceRemoved(int id) { updateControls(); }
    @Override public void onInputDeviceChanged(int id) { updateControls(); }
}
