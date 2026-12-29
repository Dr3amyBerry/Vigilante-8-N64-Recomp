package com.v8recomp.launcher;

import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.hardware.input.InputManager;
import android.net.Uri;
import android.os.Bundle;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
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
    private Button play, multiplayer;
    private ProgressBar working;
    private LauncherStyle.Row select, language, profile, aspect, quality, touch, frameRate, layout, controlSettings, report;
    private final LauncherStyle.Section[] sections = new LauncherStyle.Section[3];
    private int open = -1; // Part of the settings that is open

    @Override
    protected void attachBaseContext(Context base) {
        super.attachBaseContext(LauncherStyle.fitted(base));
    }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        if (Report.launcherFailed(this)) { // It may fail again, so first there's a way to say why.
            startActivity(new Intent(this, ReportActivity.class).putExtra(ReportActivity.EXTRA_FAILED, true));
            finish();
            return;
        }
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
        if (isFinishing()) return;
        inputManager.registerInputDeviceListener(this, null);
        updateControls();
        String problem = Report.pending(this, prefs.getLanguage() == NativeBridge.LANG_ES);
        if (problem != null) {
            style.ask(problem, null, label("Ver informe", "See report"), label("Cerrar", "Close"), () -> startActivity(new Intent(this, ReportActivity.class)));
        }
    }

    @Override
    protected void onPause() {
        if (inputManager != null) inputManager.unregisterInputDeviceListener(this);
        super.onPause();
    }

    private String label(String es, String en) {
        return prefs.getLanguage() == NativeBridge.LANG_ES ? es : en;
    }

    private void buildUi() {
        style = new LauncherStyle(this, true);
        style.screen();
        style.title(style.left, "VIGILANTE 8", 42);
        TextView subtitle = style.text(style.left, "N64 RECOMP", 13, LauncherStyle.AMBER, 0);
        subtitle.setLetterSpacing(0.16f);
        working = style.progress(style.left);
        play = style.button(style.left, true, v -> launch(GameActivity.class));
        ((LinearLayout.LayoutParams) play.getLayoutParams()).topMargin = 0;
        multiplayer = style.button(style.left, false, v -> launch(LobbyActivity.class));
        style.button(style.left, false, v -> {
            Intent intent = new Intent(this, ModsActivity.class);
            intent.putExtra(GameActivity.EXTRA_LANG, prefs.getLanguage());
            startActivity(intent);
        }).setText("Mods");
        status = style.text(style.left, "", 13, LauncherStyle.GRAY, 12);
        sequel = style.bottom("", LauncherStyle.DIM);

        heading = style.heading("");
        for (int i = 0; i < sections.length; i++) {
            int index = i;
            sections[i] = style.new Section(style.right, () -> {
                open = open == index ? -1 : index;
                for (int j = 0; j < sections.length; j++) sections[j].open(open == j);
            });
        }
        LinearLayout graphics = sections[0].rows, input = sections[1].rows, general = sections[2].rows;
        profile = row(graphics, prefs::nextProfile);
        aspect = row(graphics, () -> prefs.setWidescreen(!prefs.isWidescreen()));
        frameRate = row(graphics, () -> prefs.setClassic(!prefs.isClassic()));
        quality = row(graphics, () -> prefs.setDetail((prefs.getDetail() + 1) % 3));
        touch = row(input, () -> prefs.setTouchMode((prefs.getTouchMode() + 1) % 3));
        layout = row(input, () -> startActivity(new Intent(this, LayoutActivity.class))).arrow();
        controlSettings = row(input, () -> startActivity(new Intent(this, ControlsActivity.class))).arrow();
        language = row(general, () -> prefs.setLanguage(prefs.getLanguage() == NativeBridge.LANG_ES
                ? NativeBridge.LANG_EN : NativeBridge.LANG_ES));
        select = row(general, this::pickRom);
        report = row(general, () -> startActivity(new Intent(this, ReportActivity.class))).arrow();
        controls = style.text(style.right, "", 12, LauncherStyle.DIM, 12);
        play.requestFocus();
    }

    /** One of the settings, which changes when it's pressed. */
    private LauncherStyle.Row row(LinearLayout rows, Runnable change) {
        return style.new Row(rows, true, v -> {
            change.run();
            refresh();
            updateControls();
        });
    }

    @Override
    public void onWindowFocusChanged(boolean focused) {
        super.onWindowFocusChanged(focused);
        if (focused && style != null) style.immersive();
    }

    private void refresh() {
        status.setText(busy ? label("Verificando ROM…", "Checking ROM…")
                : ready ? label("Vigilante 8 (USA) · ROM verificada", "Vigilante 8 (USA) · ROM verified")
                : label("Elige tu ROM de Vigilante 8 (USA) en formato .z64.",
                        "Choose your Vigilante 8 (USA) ROM in .z64 format."));
        working.setIndeterminate(busy);
        working.setVisibility(busy ? View.VISIBLE : View.INVISIBLE);
        play.setEnabled(!busy);
        play.setText(ready ? label("Jugar", "Play") : label("Seleccionar ROM", "Select ROM"));
        multiplayer.setEnabled(!busy && ready);
        multiplayer.setText(label("Multijugador", "Multiplayer"));
        sequel.setText("Vigilante 8: 2nd Offense  ·  " + label("Próximamente", "Coming soon"));
        String screen = prefs.isWidescreen() ? label("Completa", "Full") : "4:3";
        String[] sizes = {"320 × 240", "640 × 480", "HD 2×"};
        profile.set(label("Perfil", "Profile"), "", profileName());
        aspect.set(label("Pantalla", "Screen"), "", screen);
        frameRate.set("FPS", "", prefs.isClassic() ? label("Clásico", "Classic") : "60");
        quality.set(label("Resolución", "Resolution"), "", sizes[prefs.getDetail()]);
        String mode = label("Automático", "Auto");
        if (prefs.getTouchMode() == LauncherPrefs.TOUCH_ALWAYS) mode = label("Siempre", "Always");
        if (prefs.getTouchMode() == LauncherPrefs.TOUCH_HIDDEN) mode = label("Oculto", "Hidden");
        touch.set(label("Botones táctiles", "Touch buttons"), "", mode);
        layout.set(prefs.isWidescreen() ? label("Mover HUD y botones", "Move HUD and buttons")
                : label("Mover botones", "Move buttons"), "", "");
        controlSettings.set(label("Configurar controles", "Control settings"), "", "");
        language.set(label("Idioma", "Language"), "", label("Español", "English"));
        select.setEnabled(!busy);
        select.set("ROM", "", ready ? label("Cambiar…", "Change…") : label("Seleccionar…", "Select…"));
        report.set(label("Informe de errores", "Error report"), "", "");
        heading.setText(label("Configuración", "Settings"));
        sections[0].header.set(label("Gráficos", "Graphics"), profileName() + "  ·  " + (prefs.isWidescreen()
                ? label("Pantalla completa", "Full screen") : "4:3") + "  ·  " + (prefs.isClassic()
                ? label("FPS clásico", "Classic FPS") : "60 FPS"), "");
        sections[1].header.set(label("Controles", "Controls"), label("Pantalla táctil, mando y HUD", "Touch screen, gamepad and HUD"), "");
        sections[2].header.set("General", label("Idioma, ROM e informe de errores", "Language, ROM and error report"), "");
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
                if (keyCode != KeyEvent.KEYCODE_BUTTON_A || !LauncherStyle.pressFocus(this)) launch(GameActivity.class);
            }
            return true;
        }
        return super.onKeyDown(keyCode, event);
    }

    @Override public void onInputDeviceAdded(int id) { updateControls(); }
    @Override public void onInputDeviceRemoved(int id) { updateControls(); }
    @Override public void onInputDeviceChanged(int id) { updateControls(); }
}
