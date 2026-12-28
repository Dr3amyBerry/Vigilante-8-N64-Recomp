package com.v8recomp.launcher;

import android.app.Activity;
import android.os.Bundle;
import android.view.Gravity;
import android.view.View;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;

/** Lets the player drag the HUD of the game and the touch buttons to any place of the screen. */
public final class LayoutActivity extends Activity {
    private LauncherPrefs prefs;
    private TouchControlsView view;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        WindowManager.LayoutParams window = getWindow().getAttributes();
        window.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        getWindow().setAttributes(window);
        applyImmersiveMode();

        prefs = new LauncherPrefs(this);
        boolean spanish = prefs.getLanguage() == NativeBridge.LANG_ES;
        boolean widescreen = prefs.isWidescreen();
        FrameLayout root = new FrameLayout(this);
        root.setBackgroundColor(0xff3a4652);

        view = new TouchControlsView(this);
        view.setEditing();
        view.useSideMargins = !widescreen;
        view.setSpanishLabels(spanish);
        view.setLayout(state != null ? state.getFloatArray("layout") : prefs.getLayout(widescreen));
        root.addView(view, new FrameLayout.LayoutParams(-1, -1));

        LinearLayout panel = new LinearLayout(this);
        panel.setOrientation(LinearLayout.VERTICAL);
        panel.setGravity(Gravity.CENTER_HORIZONTAL);
        TextView help = new TextView(this);
        help.setTextColor(0xfffff6e8);
        help.setText(spanish ? "Arrastra cada pieza a su sitio" : "Drag each piece to its place");
        panel.addView(help);
        LinearLayout row = new LinearLayout(this);
        addButton(row, spanish ? "Guardar" : "Save", v -> {
            prefs.setLayout(widescreen, view.getLayout());
            finish();
        });
        addButton(row, spanish ? "Restablecer" : "Reset", v -> view.resetLayout());
        addButton(row, spanish ? "Cancelar" : "Cancel", v -> finish());
        panel.addView(row);
        root.addView(panel, new FrameLayout.LayoutParams(-2, -2, Gravity.CENTER));
        setContentView(root);
    }

    private void addButton(LinearLayout row, String text, View.OnClickListener action) {
        Button button = new Button(this);
        button.setAllCaps(false);
        button.setText(text);
        button.setOnClickListener(action);
        row.addView(button);
    }

    @Override
    protected void onSaveInstanceState(Bundle state) {
        super.onSaveInstanceState(state);
        state.putFloatArray("layout", view.getLayout());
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
