package com.v8recomp.launcher;

import android.app.Activity;
import android.os.Bundle;
import android.view.Gravity;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.TextView;

/** Sensitivity of the sticks and what each button of the gamepad does. Every change is saved right away. */
public final class ControlsActivity extends Activity {
    private static final int AMBER = 0xffffb547;
    private static final int WHITE = 0xfffff6e8;

    private LauncherPrefs prefs;
    private boolean spanish;
    private int[] map;
    private int waiting = GamepadMap.NONE; // Action that takes the next button
    private int usedKey = KeyEvent.KEYCODE_UNKNOWN;
    private int heldAxes;
    private final Button[] actions = new Button[GamepadMap.NUM_ACTIONS];

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        WindowManager.LayoutParams window = getWindow().getAttributes();
        window.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        getWindow().setAttributes(window);
        applyImmersiveMode();
        prefs = new LauncherPrefs(this);
        spanish = prefs.getLanguage() == NativeBridge.LANG_ES;
        map = prefs.getGamepadMap();
        buildUi();
    }

    private String label(String es, String en) {
        return spanish ? es : en;
    }

    private int dp(int value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }

    private LinearLayout column(LinearLayout row) {
        LinearLayout column = new LinearLayout(this);
        column.setOrientation(LinearLayout.VERTICAL);
        column.setPadding(dp(16), dp(12), dp(16), dp(12));
        row.addView(column, new LinearLayout.LayoutParams(0, -2, 1));
        return column;
    }

    private void addText(LinearLayout column, String content, int size, int color) {
        TextView view = new TextView(this);
        view.setText(content);
        view.setTextSize(size);
        view.setTextColor(color);
        view.setPadding(0, dp(6), 0, dp(6));
        column.addView(view);
    }

    private Button addButton(LinearLayout column, String content, View.OnClickListener action) {
        Button button = new Button(this);
        button.setAllCaps(false);
        button.setText(content);
        button.setTextColor(WHITE);
        button.setOnClickListener(action);
        column.addView(button, new LinearLayout.LayoutParams(-1, -2));
        return button;
    }

    private void addSlider(LinearLayout column, String name, String key) {
        int min = LauncherPrefs.sliderMin(key);
        TextView title = new TextView(this);
        title.setTextColor(WHITE);
        title.setPadding(0, dp(10), 0, 0);
        SeekBar bar = new SeekBar(this);
        bar.setMax((LauncherPrefs.sliderMax(key) - min) / 5);
        bar.setProgress((prefs.getSlider(key) - min) / 5);
        title.setText(name + " · " + (bar.getProgress() * 5 + min) + " %");
        bar.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            @Override
            public void onProgressChanged(SeekBar view, int progress, boolean fromUser) {
                title.setText(name + " · " + (progress * 5 + min) + " %");
                if (fromUser) prefs.setSlider(key, progress * 5 + min);
            }

            @Override public void onStartTrackingTouch(SeekBar view) {}
            @Override public void onStopTrackingTouch(SeekBar view) {}
        });
        column.addView(title);
        column.addView(bar, new LinearLayout.LayoutParams(-1, dp(36)));
    }

    private void buildUi() {
        LinearLayout row = new LinearLayout(this);
        row.setPadding(dp(24), 0, dp(24), 0);
        LinearLayout left = column(row);
        addText(left, label("Palanca y pantalla táctil", "Stick and touch screen"), 18, AMBER);
        addSlider(left, label("Sensibilidad de la palanca táctil", "Touch stick sensitivity"), LauncherPrefs.TOUCH_SENSITIVITY);
        addSlider(left, label("Visibilidad de los botones táctiles", "Touch button visibility"), LauncherPrefs.TOUCH_OPACITY);
        addText(left, label("Mando", "Gamepad"), 18, AMBER);
        addSlider(left, label("Sensibilidad de la palanca del mando", "Gamepad stick sensitivity"), LauncherPrefs.PAD_SENSITIVITY);
        addSlider(left, label("Zona muerta", "Dead zone"), LauncherPrefs.PAD_DEADZONE);
        addText(left, label("Sube la zona muerta si el coche gira solo.", "Raise the dead zone if the car turns by itself."), 13, 0xffc1c7cf);
        addButton(left, label("Restablecer todo", "Reset everything"), v -> {
            prefs.resetControls();
            map = prefs.getGamepadMap();
            waiting = GamepadMap.NONE;
            buildUi();
        });
        addButton(left, label("Volver", "Back"), v -> finish());

        LinearLayout right = column(row);
        addText(right, label("Botones del mando", "Gamepad buttons"), 18, AMBER);
        addText(right, label("Toca una acción y pulsa el botón que quieras para ella.", "Tap an action and press the button you want for it."), 13, 0xffc1c7cf);
        for (int i = 1; i < actions.length; i++) {
            int action = i;
            actions[i] = addButton(right, "", v -> {
                waiting = (waiting == action) ? GamepadMap.NONE : action;
                refresh();
            });
            actions[i].setGravity(Gravity.CENTER_VERTICAL);
        }
        refresh();

        ScrollView scroll = new ScrollView(this);
        scroll.setBackgroundColor(0xff14171b);
        scroll.addView(row);
        setContentView(scroll);
    }

    private void refresh() {
        for (int i = 1; i < actions.length; i++) {
            String inputs = GamepadMap.inputNames(map, i);
            if (inputs.isEmpty()) inputs = label("sin asignar", "not set");
            if (i == waiting) inputs = label("pulsa un botón del mando…", "press a gamepad button…");
            actions[i].setText(GamepadMap.actionName(i, spanish) + "   →   " + inputs);
            actions[i].setTextColor(i == waiting ? AMBER : WHITE);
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
        if (focused) applyImmersiveMode();
    }

    private void applyImmersiveMode() {
        getWindow().getDecorView().setSystemUiVisibility(
                View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_FULLSCREEN);
    }
}
