package com.v8recomp.launcher;

import android.app.Activity;
import android.os.Bundle;
import android.view.Gravity;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;

/** Lets the player drag the HUD of the game and the touch buttons to any place of the screen. */
public final class LayoutActivity extends Activity {
    private LauncherPrefs prefs;
    private TouchControlsView view;
    private LauncherStyle style;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        prefs = new LauncherPrefs(this);
        boolean spanish = prefs.getLanguage() == NativeBridge.LANG_ES;
        style = new LauncherStyle(this, spanish);
        style.immersive();
        boolean widescreen = prefs.isWidescreen();
        FrameLayout root = new FrameLayout(this);
        root.setBackgroundColor(0xff3a4652);

        view = new TouchControlsView(this);
        view.setEditing();
        view.useSideMargins = !widescreen;
        view.threeCombos = prefs.getGame() == Game.SECOND;
        view.setSpanishLabels(spanish);
        view.setLayout(state != null ? state.getFloatArray("layout") : prefs.getLayout(widescreen));
        root.addView(view, new FrameLayout.LayoutParams(-1, -1));

        LinearLayout panel = style.vertical();
        panel.setBackground(style.surface(0xe61e2329, 0xe61e2329));
        panel.setPadding(style.dp(12), style.dp(10), style.dp(12), style.dp(12));
        TextView help = style.text(14, LauncherStyle.WHITE);
        help.setGravity(Gravity.CENTER);
        help.setText(spanish ? "Arrastra cada pieza a su sitio" : "Drag each piece to its place");
        panel.addView(help, new LinearLayout.LayoutParams(-1, -2));
        LinearLayout row = new LinearLayout(this);
        LinearLayout.LayoutParams place = new LinearLayout.LayoutParams(style.dp(330), -2);
        place.topMargin = style.dp(8);
        panel.addView(row, place);
        Button save = style.shared(row, spanish ? "Guardar" : "Save", 42, 15, v -> {
            prefs.setLayout(widescreen, view.getLayout());
            finish();
        });
        save.setBackground(style.pressable(LauncherStyle.AMBER));
        save.setTextColor(LauncherStyle.INK);
        style.shared(row, spanish ? "Restablecer" : "Reset", 42, 15, v -> view.resetLayout());
        style.shared(row, spanish ? "Cancelar" : "Cancel", 42, 15, v -> finish());
        root.addView(panel, new FrameLayout.LayoutParams(-2, -2, Gravity.CENTER));
        setContentView(root);
        style.enter(panel, 0);
    }

    @Override
    protected void onSaveInstanceState(Bundle state) {
        super.onSaveInstanceState(state);
        state.putFloatArray("layout", view.getLayout());
    }

    @Override
    public void onWindowFocusChanged(boolean focused) {
        super.onWindowFocusChanged(focused);
        if (focused) style.immersive();
    }
}
