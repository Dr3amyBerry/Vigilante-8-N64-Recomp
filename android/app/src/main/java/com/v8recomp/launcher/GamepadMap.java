package com.v8recomp.launcher;

import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;

/** What each button of a gamepad does. The directions of the right stick count as buttons, and the D-pad is fixed. */
public final class GamepadMap {
    public static final int NONE = 0;
    public static final int COMBO_1 = 11;
    public static final int COMBO_2 = 12;
    public static final int COMBO_3 = 13; // Only 2nd Offense has it
    public static final int NUM_ACTIONS = 14;
    private static final int[] MASKS = {
            0, NativeBridge.N64_A, NativeBridge.N64_B, NativeBridge.N64_Z, NativeBridge.N64_L, NativeBridge.N64_R,
            NativeBridge.N64_START, NativeBridge.N64_C_UP, NativeBridge.N64_C_DOWN, NativeBridge.N64_C_LEFT,
            NativeBridge.N64_C_RIGHT, 0, 0, 0};
    private static final String[] ACTIONS_ES = {
            "", "A · Acelerar", "B · Freno de mano", "Z · Disparar", "L", "R", "START · Pausa", "C▲ · Mirar atrás",
            "C▼ · Elegir rival", "C◄", "C►", "Combo C1", "Combo C2", "Combo C3 · Solo 2nd Offense"};
    private static final String[] ACTIONS_EN = {
            "", "A · Gas", "B · Hand-brake", "Z · Fire", "L", "R", "START · Pause", "C▲ · Look back",
            "C▼ · Select target", "C◄", "C►", "Combo C1", "Combo C2", "Combo C3 · Only 2nd Offense"};

    // Inputs: the ones below by position, and then the numbered buttons of the pads that Android doesn't recognize.
    private static final int INPUT_L2 = 6;
    private static final int INPUT_R2 = 7;
    private static final int INPUT_RIGHT_STICK = 14; // Left, right, up and down
    private static final int INPUT_NUMBERED = 18;
    public static final int NUM_INPUTS = INPUT_NUMBERED + 16;
    private static final int[] KEYS = {
            KeyEvent.KEYCODE_BUTTON_A, KeyEvent.KEYCODE_BUTTON_B, KeyEvent.KEYCODE_BUTTON_X, KeyEvent.KEYCODE_BUTTON_Y,
            KeyEvent.KEYCODE_BUTTON_L1, KeyEvent.KEYCODE_BUTTON_R1, KeyEvent.KEYCODE_BUTTON_L2, KeyEvent.KEYCODE_BUTTON_R2,
            KeyEvent.KEYCODE_BUTTON_THUMBL, KeyEvent.KEYCODE_BUTTON_THUMBR, KeyEvent.KEYCODE_BUTTON_START,
            KeyEvent.KEYCODE_BUTTON_SELECT, KeyEvent.KEYCODE_BUTTON_C, KeyEvent.KEYCODE_BUTTON_Z};
    private static final String[] INPUT_NAMES = {
            "A", "B", "X", "Y", "L1", "R1", "L2", "R2", "L3", "R3", "START", "SELECT", "C", "Z", "RS ◄", "RS ►", "RS ▲", "RS ▼"};
    private static final int[] DEFAULTS = {1, 2, 2, 3, 4, 5, 3, 3, COMBO_1, COMBO_2, 6, COMBO_3, 0, 0, 9, 10, 7, 8};

    private GamepadMap() {}

    public static int[] defaults() {
        return java.util.Arrays.copyOf(DEFAULTS, NUM_INPUTS);
    }

    public static boolean isValid(int[] map) {
        if (map == null || map.length != NUM_INPUTS) return false;
        for (int action : map) if (action < 0 || action >= NUM_ACTIONS) return false;
        return true;
    }

    public static int mask(int action) {
        return MASKS[action];
    }

    public static String actionName(int action, boolean spanish) {
        return (spanish ? ACTIONS_ES : ACTIONS_EN)[action];
    }

    /** Every input that does an action, or an empty text. */
    public static String inputNames(int[] map, int action) {
        StringBuilder names = new StringBuilder();
        for (int i = 0; i < map.length; i++) {
            if (map[i] != action) continue;
            if (names.length() > 0) names.append(", ");
            names.append(i < INPUT_NUMBERED ? INPUT_NAMES[i] : String.valueOf(i - INPUT_NUMBERED + 1));
        }
        return names.toString();
    }

    /** Input of a key, or -1 if it isn't a button of a gamepad. */
    public static int inputOfKey(int keyCode) {
        for (int i = 0; i < KEYS.length; i++) if (KEYS[i] == keyCode) return i;
        if (keyCode >= KeyEvent.KEYCODE_BUTTON_1 && keyCode <= KeyEvent.KEYCODE_BUTTON_16) {
            return INPUT_NUMBERED + keyCode - KeyEvent.KEYCODE_BUTTON_1;
        }
        return -1;
    }

    /** One bit for each input that comes from a trigger or the right stick. */
    public static int inputsOfAxes(MotionEvent event) {
        int inputs = 0;
        float left = Math.max(event.getAxisValue(MotionEvent.AXIS_LTRIGGER), event.getAxisValue(MotionEvent.AXIS_BRAKE));
        float right = Math.max(event.getAxisValue(MotionEvent.AXIS_RTRIGGER), event.getAxisValue(MotionEvent.AXIS_GAS));
        if (left > 0.35f) inputs |= 1 << INPUT_L2;
        if (right > 0.35f) inputs |= 1 << INPUT_R2;
        float x = event.getAxisValue(MotionEvent.AXIS_Z);
        float y = event.getAxisValue(MotionEvent.AXIS_RZ);
        if (x < -0.5f) inputs |= 1 << INPUT_RIGHT_STICK;
        if (x > 0.5f) inputs |= 1 << (INPUT_RIGHT_STICK + 1);
        if (y < -0.5f) inputs |= 1 << (INPUT_RIGHT_STICK + 2);
        if (y > 0.5f) inputs |= 1 << (INPUT_RIGHT_STICK + 3);
        return inputs;
    }

    public static boolean isGamepad(int source) {
        return (source & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD
                || (source & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK
                || (source & InputDevice.SOURCE_DPAD) == InputDevice.SOURCE_DPAD;
    }
}
