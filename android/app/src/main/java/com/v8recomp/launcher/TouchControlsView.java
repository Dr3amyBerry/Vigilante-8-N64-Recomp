package com.v8recomp.launcher;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Typeface;
import android.view.MotionEvent;
import android.view.View;

/**
 * Zero-allocation multi-touch N64 overlay for Vigilante 8.
 * STRICT MEMORY POLICY: No objects are allocated inside onDraw() or onTouchEvent()
 * to eliminate GC pauses and keep frame pacing locked at 60 FPS.
 */
public final class TouchControlsView extends View {

    public interface InputListener {
        void onTouchInputChanged(int buttons, float stickX, float stickY);
    }

    private static final int MAX_POINTERS = 16;
    private static final int ROLE_NONE = -1;
    private static final int ROLE_STICK = -2;

    // Button indices
    private static final int BTN_A = 0;
    private static final int BTN_B = 1;
    private static final int BTN_Z = 2;
    private static final int BTN_L = 3;
    private static final int BTN_R = 4;
    private static final int BTN_START = 5;
    private static final int BTN_C_UP = 6;
    private static final int BTN_C_DOWN = 7;
    private static final int BTN_C_LEFT = 8;
    private static final int BTN_C_RIGHT = 9;
    // Combos of the selected weapon: only shown when it has them
    private static final int BTN_COMBO_1 = 10;
    private static final int BTN_COMBO_2 = 11;
    private static final int BTN_COMBO_3 = 12;
    private static final int NUM_BUTTONS = 13;

    private static final int COMBO_POLL_MS = 100;

    // What the player can place: the stick, the buttons (the four C buttons go together) and the HUD of the game.
    private static final int ITEM_STICK = 0;
    private static final int ITEM_C = 7;
    private static final int ITEM_HUD = 10;
    private static final int ITEM_COMBO_3 = 14; // The last one, so that the places that were saved before are still good
    private static final int[] ITEM_BUTTON = {
            ROLE_NONE, BTN_A, BTN_B, BTN_Z, BTN_L, BTN_R, BTN_START, ROLE_NONE, BTN_COMBO_1, BTN_COMBO_2,
            ROLE_NONE, ROLE_NONE, ROLE_NONE, ROLE_NONE, BTN_COMBO_3};
    public static final int NUM_ITEMS = 15;

    // Radar, weapon, armor and target: left, top, right and bottom in a 640x480 screen, as in src/v8_hooks.cpp
    private static final int[][] HUD_BOUNDS = {{56, 38, 168, 152}, {208, 36, 356, 108}, {496, 38, 580, 142}, {56, 396, 150, 444}};

    // Pre-allocated Paints (zero per-frame allocations)
    private final Paint paintStickOuter = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint paintStickRing = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint paintStickKnob = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint paintBtnFill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint paintBtnPressed = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint paintAccentFill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint paintAccentPressed = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint paintBtnStroke = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint paintLabel = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint paintSmallLabel = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint paintComboLabel = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint paintComboLabelOff = new Paint(Paint.ANTI_ALIAS_FLAG);

    // Pre-allocated primitive arrays for buttons
    private final float[] btnX = new float[NUM_BUTTONS];
    private final float[] btnY = new float[NUM_BUTTONS];
    private final float[] btnR = new float[NUM_BUTTONS];
    private final int[] btnMask = new int[NUM_BUTTONS];
    private final boolean[] btnPressed = new boolean[NUM_BUTTONS];
    private final boolean[] btnAccent = new boolean[NUM_BUTTONS];
    private final boolean[] btnSmall = new boolean[NUM_BUTTONS];
    private final String[] btnLabel = new String[NUM_BUTTONS];

    // Pre-allocated pointer tracking (index = pointerId & 15)
    private final int[] pointerRole = new int[MAX_POINTERS];

    // Virtual analog stick primitives
    private float stickBaseX;
    private float stickBaseY;
    private float stickOuterR;
    private float stickKnobR;
    private float stickKnobX;
    private float stickKnobY;
    private float stickNormX;
    private float stickNormY;
    private int stickPointerId = -1;

    private int lastButtons;
    private float lastStickX;
    private float lastStickY;
    private InputListener listener;
    private boolean spanishLabels = true;
    private int comboState;

    // Centers of the items from 0 to 1 across the screen. A negative value means its usual place.
    private final float[] layout = new float[NUM_ITEMS * 2];
    private final float[] hudX = new float[HUD_BOUNDS.length];
    private final float[] hudY = new float[HUD_BOUNDS.length];
    private float cCenterX, cCenterY, cDist;
    private boolean editing;
    private int dragged = ROLE_NONE;
    private float dragX, dragY;

    private final Runnable comboPoll = new Runnable() {
        @Override
        public void run() {
            int state = NativeBridge.nativeGetComboState();
            if (state != comboState) {
                comboState = state;
                invalidate();
            }
            postDelayed(this, COMBO_POLL_MS);
        }
    };

    public TouchControlsView(Context context) {
        super(context);
        setFocusable(false);
        setFocusableInTouchMode(false);
        java.util.Arrays.fill(layout, -1.0f);

        paintStickOuter.setStyle(Paint.Style.FILL);
        paintStickOuter.setColor(0x38121216);

        paintStickRing.setStyle(Paint.Style.STROKE);
        paintStickRing.setColor(0x90FFA030);

        paintStickKnob.setStyle(Paint.Style.FILL);
        paintStickKnob.setColor(0xB8FF8C1A);

        paintBtnFill.setStyle(Paint.Style.FILL);
        paintBtnFill.setColor(0x4A181820);

        paintBtnPressed.setStyle(Paint.Style.FILL);
        paintBtnPressed.setColor(0xB0FFA030);

        paintAccentFill.setStyle(Paint.Style.FILL);
        paintAccentFill.setColor(0x58B83214);

        paintAccentPressed.setStyle(Paint.Style.FILL);
        paintAccentPressed.setColor(0xCCFF4518);

        paintBtnStroke.setStyle(Paint.Style.STROKE);
        paintBtnStroke.setColor(0xAAFFC46B);

        paintLabel.setColor(0xEEFFFFFF);
        paintLabel.setTextAlign(Paint.Align.CENTER);
        paintLabel.setTypeface(Typeface.DEFAULT_BOLD);

        paintSmallLabel.setColor(0xDDFFE0A8);
        paintSmallLabel.setTextAlign(Paint.Align.CENTER);
        paintSmallLabel.setTypeface(Typeface.DEFAULT_BOLD);

        paintComboLabel.set(paintSmallLabel);
        paintComboLabelOff.set(paintSmallLabel);
        paintComboLabelOff.setColor(0x66FFE0A8);

        btnMask[BTN_A]       = NativeBridge.N64_A;
        btnMask[BTN_B]       = NativeBridge.N64_B;
        btnMask[BTN_Z]       = NativeBridge.N64_Z;
        btnMask[BTN_L]       = NativeBridge.N64_L;
        btnMask[BTN_R]       = NativeBridge.N64_R;
        btnMask[BTN_START]   = NativeBridge.N64_START;
        btnMask[BTN_C_UP]    = NativeBridge.N64_C_UP;
        btnMask[BTN_C_DOWN]  = NativeBridge.N64_C_DOWN;
        btnMask[BTN_C_LEFT]  = NativeBridge.N64_C_LEFT;
        btnMask[BTN_C_RIGHT] = NativeBridge.N64_C_RIGHT;

        btnAccent[BTN_Z] = true;
        btnAccent[BTN_A] = true;

        btnSmall[BTN_L] = true;
        btnSmall[BTN_R] = true;
        btnSmall[BTN_START] = true;
        btnSmall[BTN_C_UP] = true;
        btnSmall[BTN_C_DOWN] = true;
        btnSmall[BTN_C_LEFT] = true;
        btnSmall[BTN_C_RIGHT] = true;

        applyLabels();

        for (int i = 0; i < MAX_POINTERS; i++) {
            pointerRole[i] = ROLE_NONE;
        }
    }

    public void setInputListener(InputListener listener) {
        this.listener = listener;
    }

    public void setSpanishLabels(boolean spanish) {
        this.spanishLabels = spanish;
        applyLabels();
        invalidate();
    }

    private void applyLabels() {
        btnLabel[BTN_A] = "A";
        btnLabel[BTN_B] = "B";
        btnLabel[BTN_Z] = spanishLabels ? "Z" : "Z";
        btnLabel[BTN_L] = "L";
        btnLabel[BTN_R] = "R";
        btnLabel[BTN_START] = "START";
        btnLabel[BTN_C_UP] = "C\u25B2";
        btnLabel[BTN_C_DOWN] = "C\u25BC";
        btnLabel[BTN_C_LEFT] = "C\u25C4";
        btnLabel[BTN_C_RIGHT] = "C\u25BA";
        btnLabel[BTN_COMBO_1] = "C1";
        btnLabel[BTN_COMBO_2] = "C2";
        btnLabel[BTN_COMBO_3] = "C3";
    }

    public void resetInput() {
        stickPointerId = -1;
        stickKnobX = stickBaseX;
        stickKnobY = stickBaseY;
        stickNormX = 0.0f;
        stickNormY = 0.0f;
        for (int i = 0; i < NUM_BUTTONS; i++) {
            btnPressed[i] = false;
        }
        for (int i = 0; i < MAX_POINTERS; i++) {
            pointerRole[i] = ROLE_NONE;
        }
        dispatchIfChanged(0, 0.0f, 0.0f);
        invalidate();
    }

    @Override
    protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        removeCallbacks(comboPoll);
        if (!editing) post(comboPoll);
    }

    @Override
    protected void onDetachedFromWindow() {
        removeCallbacks(comboPoll);
        super.onDetachedFromWindow();
    }

    private static boolean isCombo(int button) {
        return button >= BTN_COMBO_1;
    }

    private boolean isHidden(int button) {
        int count = editing ? (threeCombos ? 3 : 2) : comboState >> NativeBridge.COMBO_COUNT_SHIFT;
        return button - BTN_COMBO_1 >= count;
    }

    private static boolean isHud(int item) {
        return item >= ITEM_HUD && item < ITEM_COMBO_3;
    }

    // The HUD only moves in full screen, and the third combo is only in 2nd Offense.
    private boolean isMovable(int item) {
        return isHud(item) ? !useSideMargins : item != ITEM_COMBO_3 || threeCombos;
    }

    boolean useSideMargins;
    boolean threeCombos;

    @Override
    protected void onSizeChanged(int w, int h, int oldw, int oldh) {
        super.onSizeChanged(w, h, oldw, oldh);
        if (w <= 0 || h <= 0) return;
        placeAll(w, h);
        updateHud();
    }

    private void placeAll(int w, int h) {
        float unit = Math.min(w, h);
        float marginX = w * 0.055f;
        float marginY = h * 0.09f;

        paintStickRing.setStrokeWidth(Math.max(2.0f, unit * 0.006f));
        paintBtnStroke.setStrokeWidth(Math.max(2.0f, unit * 0.005f));
        paintLabel.setTextSize(unit * 0.068f);
        paintSmallLabel.setTextSize(unit * 0.032f);

        // Left virtual analog stick
        stickOuterR = unit * 0.175f;
        stickKnobR = stickOuterR * 0.44f;
        stickBaseX = marginX + stickOuterR * 1.15f;
        stickBaseY = h - marginY - stickOuterR * 1.05f;
        stickKnobX = stickBaseX;
        stickKnobY = stickBaseY;

        // Right primary action buttons (A = Gas/Accept, B = Brake/Back, Z = Fire Weapon)
        float bigR = unit * 0.088f;
        float medR = unit * 0.062f;
        float smallR = unit * 0.052f;
        float rightAnchorX = w - marginX - bigR * 1.1f;
        float bottomAnchorY = h - marginY - bigR * 1.05f;

        btnX[BTN_A] = rightAnchorX;
        btnY[BTN_A] = bottomAnchorY;
        btnR[BTN_A] = bigR;

        btnX[BTN_B] = rightAnchorX - bigR * 2.15f;
        btnY[BTN_B] = bottomAnchorY + bigR * 0.15f;
        btnR[BTN_B] = bigR * 0.92f;

        btnX[BTN_Z] = rightAnchorX - bigR * 1.1f;
        btnY[BTN_Z] = bottomAnchorY - bigR * 1.85f;
        btnR[BTN_Z] = bigR * 0.95f;

        // Shoulder buttons L / R at upper corners
        btnX[BTN_L] = marginX + medR * 1.15f;
        btnY[BTN_L] = marginY + medR * 1.05f;
        btnR[BTN_L] = medR;

        btnX[BTN_R] = w - marginX - medR * 1.15f;
        btnY[BTN_R] = marginY + medR * 1.05f;
        btnR[BTN_R] = medR;

        // START at the top, between the weapon panel and the armor bar, so it doesn't cover the car
        btnX[BTN_START] = w * 0.62f;
        btnY[BTN_START] = marginY + medR * 1.05f;
        btnR[BTN_START] = medR * 1.02f;

        // Compact C-button diamond above left-side of right cluster
        cCenterX = rightAnchorX - bigR * 3.55f;
        cCenterY = bottomAnchorY - bigR * 1.65f;
        cDist = smallR * 1.65f;

        btnX[BTN_C_UP] = cCenterX;
        btnY[BTN_C_UP] = cCenterY - cDist;
        btnR[BTN_C_UP] = smallR;

        btnX[BTN_C_DOWN] = cCenterX;
        btnY[BTN_C_DOWN] = cCenterY + cDist;
        btnR[BTN_C_DOWN] = smallR;

        btnX[BTN_C_LEFT] = cCenterX - cDist;
        btnY[BTN_C_LEFT] = cCenterY;
        btnR[BTN_C_LEFT] = smallR;

        btnX[BTN_C_RIGHT] = cCenterX + cDist;
        btnY[BTN_C_RIGHT] = cCenterY;
        btnR[BTN_C_RIGHT] = smallR;

        // Combo buttons: side by side above Z, and the third one over them
        paintComboLabel.setTextSize(unit * 0.045f);
        paintComboLabelOff.setTextSize(unit * 0.045f);
        btnR[BTN_COMBO_1] = btnR[BTN_COMBO_2] = btnR[BTN_COMBO_3] = medR;
        btnX[BTN_COMBO_1] = btnX[BTN_Z] - medR * 1.15f;
        btnX[BTN_COMBO_2] = btnX[BTN_Z] + medR * 1.15f;
        btnY[BTN_COMBO_1] = btnY[BTN_COMBO_2] = btnY[BTN_Z] - btnR[BTN_Z] - medR * 1.2f;
        btnX[BTN_COMBO_3] = btnX[BTN_Z];
        btnY[BTN_COMBO_3] = btnY[BTN_COMBO_1] - medR * 1.95f;

        // On wide phones, use the space outside the original 4:3 frame.
        float gutter = (w - h * 4f / 3f) / 2f;
        if (useSideMargins && gutter >= unit * 0.40f) {
            float center = gutter / 2f;
            stickBaseX = stickKnobX = center;
            btnX[BTN_L] = center;
            btnX[BTN_R] = w - center;
            btnX[BTN_START] = center;
            btnY[BTN_START] = h * 0.30f;
            btnX[BTN_A] = w - center + bigR;
            btnX[BTN_B] = w - center - bigR;
            btnY[BTN_B] = btnY[BTN_A];
            btnX[BTN_Z] = w - center;
            btnY[BTN_Z] = h * 0.62f;
            cCenterX = w - center;
            cCenterY = h * 0.37f;
            btnX[BTN_C_UP] = btnX[BTN_C_DOWN] = cCenterX;
            btnX[BTN_C_LEFT] = cCenterX - cDist;
            btnX[BTN_C_RIGHT] = cCenterX + cDist;
            btnY[BTN_C_LEFT] = btnY[BTN_C_RIGHT] = cCenterY;
            btnY[BTN_C_UP] = cCenterY - cDist;
            btnY[BTN_C_DOWN] = cCenterY + cDist;
            btnX[BTN_COMBO_1] = center - medR * 1.15f;
            btnX[BTN_COMBO_2] = center + medR * 1.15f;
            if (threeCombos) { // In a row, as there is no room over them
                btnR[BTN_COMBO_1] = btnR[BTN_COMBO_2] = btnR[BTN_COMBO_3] = medR * 0.85f;
                btnX[BTN_COMBO_1] = center - medR * 1.85f;
                btnX[BTN_COMBO_2] = center;
            }
            btnX[BTN_COMBO_3] = center + medR * 1.85f;
            btnY[BTN_COMBO_1] = btnY[BTN_COMBO_2] = btnY[BTN_COMBO_3] = (btnY[BTN_START] + btnR[BTN_START] + stickBaseY - stickOuterR) / 2f;
        }

        // The HUD goes to the sides of the screen, right next to the buttons of the corners.
        float pixel = h / 480f;
        float gap = 10f * pixel;
        for (int i = 0; i < HUD_BOUNDS.length; i++) {
            hudY[i] = (HUD_BOUNDS[i][1] + HUD_BOUNDS[i][3]) * 0.5f * pixel;
        }
        hudX[0] = btnX[BTN_L] + btnR[BTN_L] + gap + itemHalfWidth(ITEM_HUD);
        hudX[1] = hudX[0] + itemHalfWidth(ITEM_HUD) + 2f * gap + itemHalfWidth(ITEM_HUD + 1);
        hudX[2] = btnX[BTN_R] - btnR[BTN_R] - gap - itemHalfWidth(ITEM_HUD + 2);
        hudX[3] = stickBaseX + stickOuterR + gap + itemHalfWidth(ITEM_HUD + 3);

        for (int i = 0; i < NUM_ITEMS; i++) {
            if (layout[i * 2] >= 0f && layout[i * 2 + 1] >= 0f) {
                moveItem(i, layout[i * 2] * w, layout[i * 2 + 1] * h);
            }
        }
    }

    // ---------- Layout picked by the player ----------

    public void setLayout(float[] saved) {
        if (saved != null && saved.length <= layout.length) {
            System.arraycopy(saved, 0, layout, 0, saved.length);
        }
    }

    public float[] getLayout() {
        return layout.clone();
    }

    public void setEditing() {
        editing = true;
        removeCallbacks(comboPoll);
        comboState = NativeBridge.COMBO_READY * 7 | 1; // All of them ready
    }

    public void resetLayout() {
        java.util.Arrays.fill(layout, -1.0f);
        if (getWidth() > 0) placeAll(getWidth(), getHeight());
        invalidate();
    }

    /** Tells the game where to draw its HUD. Without touch buttons there is nothing to avoid, so it goes to the corners. */
    public void updateHud() {
        if (editing) return;
        boolean avoidButtons = getVisibility() == VISIBLE && getWidth() > 0;
        for (int i = 0; i < HUD_BOUNDS.length; i++) {
            int item = (ITEM_HUD + i) * 2;
            float x = layout[item];
            float y = layout[item + 1];
            if ((x < 0f || y < 0f) && avoidButtons) {
                x = hudX[i] / getWidth();
                y = hudY[i] / getHeight();
            }
            NativeBridge.nativeSetHudPosition(i, x, y);
        }
    }

    private float itemX(int item) {
        if (item == ITEM_STICK) return stickBaseX;
        if (item == ITEM_C) return cCenterX;
        return isHud(item) ? hudX[item - ITEM_HUD] : btnX[ITEM_BUTTON[item]];
    }

    private float itemY(int item) {
        if (item == ITEM_STICK) return stickBaseY;
        if (item == ITEM_C) return cCenterY;
        return isHud(item) ? hudY[item - ITEM_HUD] : btnY[ITEM_BUTTON[item]];
    }

    private float itemHalfWidth(int item) {
        if (item == ITEM_STICK) return stickOuterR;
        if (item == ITEM_C) return cDist + btnR[BTN_C_UP];
        if (!isHud(item)) return btnR[ITEM_BUTTON[item]];
        int[] bounds = HUD_BOUNDS[item - ITEM_HUD];
        return (bounds[2] - bounds[0]) * 0.5f * getHeight() / 480f;
    }

    private float itemHalfHeight(int item) {
        if (!isHud(item)) return itemHalfWidth(item);
        int[] bounds = HUD_BOUNDS[item - ITEM_HUD];
        return (bounds[3] - bounds[1]) * 0.5f * getHeight() / 480f;
    }

    private void moveItem(int item, float x, float y) {
        float halfW = itemHalfWidth(item);
        float halfH = itemHalfHeight(item);
        x = Math.max(halfW, Math.min(getWidth() - halfW, x));
        y = Math.max(halfH, Math.min(getHeight() - halfH, y));
        if (item == ITEM_STICK) {
            stickBaseX = stickKnobX = x;
            stickBaseY = stickKnobY = y;
        } else if (item == ITEM_C) {
            for (int i = BTN_C_UP; i <= BTN_C_RIGHT; i++) {
                btnX[i] += x - cCenterX;
                btnY[i] += y - cCenterY;
            }
            cCenterX = x;
            cCenterY = y;
        } else if (isHud(item)) {
            hudX[item - ITEM_HUD] = x;
            hudY[item - ITEM_HUD] = y;
        } else {
            btnX[ITEM_BUTTON[item]] = x;
            btnY[ITEM_BUTTON[item]] = y;
        }
    }

    // The closest item under the finger, so that a big one doesn't hide the small ones next to it.
    private int itemAt(float x, float y) {
        int best = ROLE_NONE;
        float bestDist = 1.2f;
        for (int i = 0; i < NUM_ITEMS; i++) {
            if (!isMovable(i)) continue;
            float dist = Math.max(Math.abs(x - itemX(i)) / itemHalfWidth(i), Math.abs(y - itemY(i)) / itemHalfHeight(i));
            if (dist < bestDist) {
                bestDist = dist;
                best = i;
            }
        }
        return best;
    }

    private boolean editTouch(MotionEvent event) {
        float x = event.getX();
        float y = event.getY();
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                dragged = itemAt(x, y);
                if (dragged != ROLE_NONE) {
                    dragX = itemX(dragged) - x;
                    dragY = itemY(dragged) - y;
                }
                break;
            case MotionEvent.ACTION_MOVE:
                if (dragged != ROLE_NONE) {
                    moveItem(dragged, x + dragX, y + dragY);
                    layout[dragged * 2] = itemX(dragged) / getWidth();
                    layout[dragged * 2 + 1] = itemY(dragged) / getHeight();
                }
                break;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_CANCEL:
                dragged = ROLE_NONE;
                break;
            default:
                break;
        }
        invalidate();
        return true;
    }

    private void drawHudPieces(Canvas canvas) {
        for (int item = ITEM_HUD; item < ITEM_COMBO_3 && isMovable(item); item++) {
            float x = itemX(item), y = itemY(item), halfW = itemHalfWidth(item), halfH = itemHalfHeight(item);
            float corner = Math.min(halfW, halfH) * 0.25f;
            canvas.drawRoundRect(x - halfW, y - halfH, x + halfW, y + halfH, corner, corner, item == dragged ? paintBtnPressed : paintAccentFill);
            canvas.drawRoundRect(x - halfW, y - halfH, x + halfW, y + halfH, corner, corner, paintBtnStroke);
            String name;
            switch (item - ITEM_HUD) {
                case 0: name = spanishLabels ? "RADAR" : "RADAR"; break;
                case 1: name = spanishLabels ? "ARMA" : "WEAPON"; break;
                case 2: name = spanishLabels ? "VIDA" : "ARMOR"; break;
                default: name = spanishLabels ? "RIVAL" : "TARGET"; break;
            }
            canvas.drawText(name, x, y - (paintSmallLabel.descent() + paintSmallLabel.ascent()) * 0.5f, paintSmallLabel);
        }
    }

    @Override
    protected void onDraw(Canvas canvas) {
        // ZERO object allocations in onDraw
        if (editing) drawHudPieces(canvas);
        canvas.drawCircle(stickBaseX, stickBaseY, stickOuterR, paintStickOuter);
        canvas.drawCircle(stickBaseX, stickBaseY, stickOuterR, paintStickRing);
        canvas.drawCircle(stickKnobX, stickKnobY, stickKnobR, paintStickKnob);

        for (int i = 0; i < NUM_BUTTONS; i++) {
            float cx = btnX[i];
            float cy = btnY[i];
            float r = btnR[i];
            boolean combo = isCombo(i);
            if (isHidden(i)) continue;
            boolean comboReady = combo && (comboState & NativeBridge.COMBO_READY << (i - BTN_COMBO_1)) != 0;
            Paint fill;
            if (btnAccent[i] || comboReady) {
                fill = btnPressed[i] ? paintAccentPressed : paintAccentFill;
            } else {
                fill = btnPressed[i] ? paintBtnPressed : paintBtnFill;
            }
            canvas.drawCircle(cx, cy, r, fill);
            canvas.drawCircle(cx, cy, r, paintBtnStroke);

            Paint txtPaint = combo ? (comboReady ? paintComboLabel : paintComboLabelOff) : btnSmall[i] ? paintSmallLabel : paintLabel;
            float textY = cy - (txtPaint.descent() + txtPaint.ascent()) * 0.5f;
            canvas.drawText(btnLabel[i], cx, textY, txtPaint);
        }
    }

    // The touch areas are larger than the drawings and overlap: the closest button wins.
    private int hitTestButton(float x, float y) {
        int best = ROLE_NONE;
        float bestDist = 1.22f * 1.22f;
        for (int i = 0; i < NUM_BUTTONS; i++) {
            float dist = relativeDistSq(i, x, y);
            if (dist <= bestDist) {
                bestDist = dist;
                best = i;
            }
        }
        return best;
    }

    private float relativeDistSq(int button, float x, float y) {
        float dx = x - btnX[button];
        float dy = y - btnY[button];
        if (isHidden(button)) return Float.MAX_VALUE;
        return (dx * dx + dy * dy) / (btnR[button] * btnR[button]);
    }

    // A finger can slide between A, B and Z. It never slides into the other buttons: C-Up looks
    // behind the car, and it used to trigger by accident while firing.
    private int slideButton(int current, float x, float y) {
        int hit = hitTestButton(x, y);
        if (hit == current || hit == BTN_A || hit == BTN_B || hit == BTN_Z) {
            return hit;
        }
        return relativeDistSq(current, x, y) <= 2.0f * 2.0f ? current : ROLE_NONE;
    }

    private boolean onStickSide(float x) {
        return stickBaseX < getWidth() * 0.5f ? x < getWidth() * 0.45f : x > getWidth() * 0.55f;
    }

    private void updateStick(float x, float y) {
        float dx = x - stickBaseX;
        float dy = y - stickBaseY;
        float distSq = dx * dx + dy * dy;
        float maxR = stickOuterR;
        if (distSq > maxR * maxR) {
            float inv = maxR / (float) Math.sqrt(distSq);
            dx *= inv;
            dy *= inv;
        }
        stickKnobX = stickBaseX + dx;
        stickKnobY = stickBaseY + dy;
        float nx = dx / maxR;
        float ny = -dy / maxR; // N64 Y+ is up
        if (Math.abs(nx) < 0.08f) nx = 0.0f;
        if (Math.abs(ny) < 0.08f) ny = 0.0f;
        stickNormX = nx;
        stickNormY = ny;
    }

    private void recomputeAndDispatch() {
        int mask = 0;
        for (int i = 0; i < NUM_BUTTONS; i++) {
            btnPressed[i] = false;
        }
        for (int p = 0; p < MAX_POINTERS; p++) {
            int role = pointerRole[p];
            if (role >= 0 && role < NUM_BUTTONS) {
                btnPressed[role] = true;
                mask |= btnMask[role];
            }
        }
        dispatchIfChanged(mask, stickNormX, stickNormY);
    }

    private void dispatchIfChanged(int mask, float sx, float sy) {
        if (mask != lastButtons || sx != lastStickX || sy != lastStickY) {
            lastButtons = mask;
            lastStickX = sx;
            lastStickY = sy;
            if (listener != null) {
                listener.onTouchInputChanged(mask, sx, sy);
            }
        }
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        // ZERO object allocations in onTouchEvent
        if (editing) return editTouch(event);
        int action = event.getActionMasked();
        int actionIndex = event.getActionIndex();
        int count = event.getPointerCount();

        // Otherwise the system holds the movements of the fingers until the next refresh of the display.
        if (action == MotionEvent.ACTION_DOWN) requestUnbufferedDispatch(event);

        switch (action) {
            case MotionEvent.ACTION_DOWN:
            case MotionEvent.ACTION_POINTER_DOWN: {
                int pid = event.getPointerId(actionIndex);
                int slot = pid & (MAX_POINTERS - 1);
                float x = event.getX(actionIndex);
                float y = event.getY(actionIndex);

                int btn = hitTestButton(x, y);
                if (btn != ROLE_NONE) {
                    pointerRole[slot] = btn;
                    if (isCombo(btn)) {
                        NativeBridge.nativeRequestCombo(btn - BTN_COMBO_1 + 1);
                    }
                } else if (stickPointerId == -1 && onStickSide(x)) {
                    stickPointerId = pid;
                    pointerRole[slot] = ROLE_STICK;
                    updateStick(x, y);
                }
                recomputeAndDispatch();
                invalidate();
                return true;
            }
            case MotionEvent.ACTION_MOVE: {
                boolean dirty = false;
                for (int i = 0; i < count; i++) {
                    int pid = event.getPointerId(i);
                    int slot = pid & (MAX_POINTERS - 1);
                    float x = event.getX(i);
                    float y = event.getY(i);
                    if (pid == stickPointerId) {
                        updateStick(x, y);
                        dirty = true;
                    } else if (pointerRole[slot] >= 0) {
                        int hit = slideButton(pointerRole[slot], x, y);
                        if (hit != pointerRole[slot]) {
                            pointerRole[slot] = hit;
                            dirty = true;
                        }
                    }
                }
                if (dirty) {
                    recomputeAndDispatch();
                    invalidate();
                }
                return true;
            }
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_POINTER_UP:
            case MotionEvent.ACTION_CANCEL: {
                if (action == MotionEvent.ACTION_CANCEL) {
                    resetInput();
                    return true;
                }
                int pid = event.getPointerId(actionIndex);
                int slot = pid & (MAX_POINTERS - 1);
                if (pid == stickPointerId) {
                    stickPointerId = -1;
                    stickKnobX = stickBaseX;
                    stickKnobY = stickBaseY;
                    stickNormX = 0.0f;
                    stickNormY = 0.0f;
                }
                pointerRole[slot] = ROLE_NONE;
                recomputeAndDispatch();
                invalidate();
                return true;
            }
            default:
                return super.onTouchEvent(event);
        }
    }
}
