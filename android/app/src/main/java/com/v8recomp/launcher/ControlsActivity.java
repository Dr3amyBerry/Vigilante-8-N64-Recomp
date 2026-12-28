package com.v8recomp.launcher;

import android.app.Activity;
import android.content.Context;
import android.content.res.ColorStateList;
import android.os.Bundle;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.widget.LinearLayout;
import android.widget.SeekBar;

/** Sensitivity of the sticks and what each button of the gamepad does. Every change is saved right away. */
public final class ControlsActivity extends Activity {
    private LauncherPrefs prefs;
    private LauncherStyle style;
    private boolean spanish;
    private int[] map;
    private int waiting = GamepadMap.NONE; // Action that takes the next button
    private int usedKey = KeyEvent.KEYCODE_UNKNOWN;
    private int heldAxes;
    private final LauncherStyle.Row[] actions = new LauncherStyle.Row[GamepadMap.NUM_ACTIONS];

    @Override
    protected void attachBaseContext(Context base) {
        super.attachBaseContext(LauncherStyle.fitted(base));
    }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        prefs = new LauncherPrefs(this);
        spanish = prefs.getLanguage() == NativeBridge.LANG_ES;
        style = new LauncherStyle(this, spanish);
        map = prefs.getGamepadMap();
        buildUi();
    }

    private String label(String es, String en) {
        return spanish ? es : en;
    }

    private void addSlider(String name, String key) {
        int min = LauncherPrefs.sliderMin(key);
        LinearLayout box = style.vertical();
        box.setBackground(style.surface(0xff292e34, 0xff292e34));
        box.setPadding(0, style.dp(4), 0, style.dp(4));
        LinearLayout.LayoutParams place = new LinearLayout.LayoutParams(-1, -2);
        place.topMargin = style.dp(7);
        style.right.addView(box, place);
        LauncherStyle.Row title = style.new Row(box, true, null);
        title.setMinimumHeight(style.dp(30));
        SeekBar bar = new SeekBar(this);
        bar.setProgressTintList(ColorStateList.valueOf(LauncherStyle.AMBER));
        bar.setThumbTintList(ColorStateList.valueOf(LauncherStyle.AMBER));
        bar.setMax((LauncherPrefs.sliderMax(key) - min) / 5);
        bar.setProgress((prefs.getSlider(key) - min) / 5);
        title.set(name, "", (bar.getProgress() * 5 + min) + " %");
        bar.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            @Override
            public void onProgressChanged(SeekBar view, int progress, boolean fromUser) {
                title.set(name, "", (progress * 5 + min) + " %");
                if (fromUser) prefs.setSlider(key, progress * 5 + min);
            }

            @Override public void onStartTrackingTouch(SeekBar view) {}
            @Override public void onStopTrackingTouch(SeekBar view) {}
        });
        box.addView(bar, new LinearLayout.LayoutParams(-1, style.dp(34)));
    }

    private void addHeading(String content) {
        if (style.right.getChildCount() > 0) style.right.addView(new View(this), new LinearLayout.LayoutParams(1, style.dp(16)));
        style.heading(content);
    }

    private void buildUi() {
        style.screen();
        style.title(style.left, label("CONTROLES", "CONTROLS"), 32);
        style.text(style.left, label("Los cambios se guardan solos", "Changes are saved by themselves"), 13, LauncherStyle.AMBER, 0)
                .setPadding(0, 0, 0, style.dp(4));
        style.button(style.left, false, v -> finish()).setText(label("Volver", "Back"));
        style.button(style.left, false, v -> {
            prefs.resetControls();
            map = prefs.getGamepadMap();
            waiting = GamepadMap.NONE;
            buildUi();
        }).setText(label("Restablecer todo", "Reset everything"));
        style.bottom(label("Sube la zona muerta si el coche gira solo.", "Raise the dead zone if the car turns by itself."), LauncherStyle.DIM);

        addHeading(label("Pantalla táctil", "Touch screen"));
        addSlider(label("Sensibilidad de la palanca", "Stick sensitivity"), LauncherPrefs.TOUCH_SENSITIVITY);
        addSlider(label("Visibilidad de los botones", "Button visibility"), LauncherPrefs.TOUCH_OPACITY);
        addHeading(label("Mando", "Gamepad"));
        addSlider(label("Sensibilidad de la palanca", "Stick sensitivity"), LauncherPrefs.PAD_SENSITIVITY);
        addSlider(label("Zona muerta", "Dead zone"), LauncherPrefs.PAD_DEADZONE);
        addHeading(label("Botones del mando", "Gamepad buttons"));
        style.text(style.right, label("Toca una acción y pulsa el botón que quieras para ella.", "Tap an action and press the button you want for it."), 13, LauncherStyle.GRAY, 0);
        for (int i = 1; i < actions.length; i++) {
            int action = i;
            actions[i] = style.new Row(style.right, false, v -> {
                waiting = (waiting == action) ? GamepadMap.NONE : action;
                refresh();
            });
        }
        refresh();
    }

    private void refresh() {
        for (int i = 1; i < actions.length; i++) {
            String inputs = GamepadMap.inputNames(map, i);
            if (inputs.isEmpty()) inputs = label("sin asignar", "not set");
            if (i == waiting) inputs = label("pulsa un botón del mando…", "press a gamepad button…");
            actions[i].set(GamepadMap.actionName(i, spanish), "", inputs);
            actions[i].name.setTextColor(i == waiting ? LauncherStyle.AMBER : LauncherStyle.WHITE);
        }
    }

    private void assign(int input) {
        // The new button replaces the ones the action had, and stops doing whatever it did.
        for (int i = 0; i < map.length; i++) if (map[i] == waiting) map[i] = GamepadMap.NONE;
        map[input] = waiting;
        waiting = GamepadMap.NONE;
        prefs.setGamepadMap(map);
        refresh();
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        int input = GamepadMap.inputOfKey(event.getKeyCode());
        if (waiting != GamepadMap.NONE && input >= 0) {
            if (event.getAction() == KeyEvent.ACTION_DOWN && event.getRepeatCount() == 0) {
                usedKey = event.getKeyCode();
                assign(input);
            }
            return true;
        }
        // Releasing the button that was just assigned must not press anything on the screen.
        if (event.getKeyCode() == usedKey) {
            if (event.getAction() == KeyEvent.ACTION_UP) usedKey = KeyEvent.KEYCODE_UNKNOWN;
            return true;
        }
        if (waiting != GamepadMap.NONE && event.getKeyCode() == KeyEvent.KEYCODE_BACK) {
            if (event.getAction() == KeyEvent.ACTION_UP) {
                waiting = GamepadMap.NONE;
                refresh();
            }
            return true;
        }
        return super.dispatchKeyEvent(event);
    }

    @Override
    public boolean dispatchGenericMotionEvent(MotionEvent event) {
        if ((event.getSource() & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK) {
            int axes = GamepadMap.inputsOfAxes(event);
            int pressed = axes & ~heldAxes;
            heldAxes = axes;
            if (waiting != GamepadMap.NONE) {
                if (pressed != 0) assign(Integer.numberOfTrailingZeros(pressed));
                return true;
            }
        }
        return super.dispatchGenericMotionEvent(event);
    }

    @Override
    public void onWindowFocusChanged(boolean focused) {
        super.onWindowFocusChanged(focused);
        if (focused) style.immersive();
    }
}
