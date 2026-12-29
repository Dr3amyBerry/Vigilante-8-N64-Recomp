package com.v8recomp.launcher;

import android.app.Activity;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Intent;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.content.res.ColorStateList;
import android.os.Bundle;
import android.view.DisplayCutout;
import android.view.Gravity;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

/** Shows the report and lets the user share it. It draws itself without the rest of the launcher, because that may be what fails. */
public final class ReportActivity extends Activity {
    static final String EXTRA_FAILED = "failed"; // The launcher couldn't start
    private boolean spanish = true, failed;
    private String report;

    private String label(String es, String en) {
        return spanish ? es : en;
    }

    private int dp(float value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        failed = getIntent().getBooleanExtra(EXTRA_FAILED, false);
        try {
            spanish = new LauncherPrefs(this).getLanguage() == 1;
            report = Report.text(this);
            if (failed) Report.pending(this, spanish); // It has already been said.
        } catch (RuntimeException error) {
            report = String.valueOf(error);
        }
        LinearLayout screen = new LinearLayout(this);
        screen.setOrientation(LinearLayout.VERTICAL);
        screen.setBackgroundColor(0xff1e2329);
        screen.setOnApplyWindowInsetsListener((view, insets) -> {
            DisplayCutout cutout = insets.getDisplayCutout();
            int from = cutout == null ? 0 : cutout.getSafeInsetLeft(), to = cutout == null ? 0 : cutout.getSafeInsetRight();
            view.setPadding(Math.max(dp(24), from + dp(6)), dp(12), Math.max(dp(24), to + dp(6)), dp(12));
            return insets;
        });
        TextView title = new TextView(this);
        title.setText(label("Informe de errores", "Error report"));
        title.setTextColor(0xfffff6e8);
        title.setTextSize(20);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        screen.addView(title);
        TextView why = new TextView(this);
        why.setText((failed ? label("El launcher se cerró por un fallo. ", "The launcher closed because of a failure. ") : "")
                + label("Lleva el modelo del teléfono y lo que dijo el juego, sin datos personales. No sale de aquí si no lo compartes.",
                "It has the model of the phone and what the game said, without personal data. It stays here unless you share it."));
        why.setTextColor(0xffc1c7cf);
        why.setTextSize(13);
        why.setPadding(0, dp(2), 0, dp(8));
        screen.addView(why);

        TextView text = new TextView(this);
        text.setText(report);
        text.setTextColor(0xffc1c7cf);
        text.setTextSize(11);
        text.setTypeface(Typeface.MONOSPACE);
        text.setPadding(dp(12), dp(8), dp(12), dp(8));
        ScrollView scroll = new ScrollView(this);
        scroll.setBackground(shape(0xff14171b));
        scroll.setClipToOutline(true);
        scroll.addView(text);
        screen.addView(scroll, new LinearLayout.LayoutParams(-1, 0, 1));

        LinearLayout buttons = new LinearLayout(this);
        buttons.setPadding(0, dp(10), 0, 0);
        button(buttons, label("Compartir", "Share"), true, v -> share());
        button(buttons, label("Copiar", "Copy"), false, v -> {
            getSystemService(ClipboardManager.class).setPrimaryClip(ClipData.newPlainText("Vigilante 8", report));
            Toast.makeText(this, label("Copiado", "Copied"), Toast.LENGTH_SHORT).show();
        });
        button(buttons, label("Volver", "Back"), false, v -> onBackPressed());
        screen.addView(buttons);
        setContentView(screen);
    }

    private GradientDrawable shape(int color) {
        GradientDrawable shape = new GradientDrawable();
        shape.setColor(color);
        shape.setCornerRadius(dp(8));
        return shape;
    }

    private void button(LinearLayout row, String label, boolean main, View.OnClickListener action) {
        Button button = new Button(this);
        button.setText(label);
        button.setAllCaps(false);
        button.setTextSize(15);
        button.setGravity(Gravity.CENTER);
        button.setTextColor(main ? 0xff14171b : 0xfffff6e8);
        button.setBackground(new RippleDrawable(ColorStateList.valueOf(0x40ffffff), shape(main ? 0xffffb547 : 0xff292e34), null));
        button.setStateListAnimator(null);
        button.setOnClickListener(action);
        LinearLayout.LayoutParams place = new LinearLayout.LayoutParams(0, dp(44), 1);
        if (row.getChildCount() > 0) place.leftMargin = dp(8);
        row.addView(button, place);
    }

    private void share() {
        Intent intent = new Intent(Intent.ACTION_SEND);
        intent.setType("text/plain");
        intent.putExtra(Intent.EXTRA_SUBJECT, "Vigilante 8 Recomp");
        intent.putExtra(Intent.EXTRA_TEXT, report);
        startActivity(Intent.createChooser(intent, label("Compartir el informe", "Share the report")));
    }

    @Override
    public void onBackPressed() {
        if (failed) startActivity(new Intent(this, LauncherActivity.class));
        finish();
    }

    @Override
    public void onWindowFocusChanged(boolean focused) {
        super.onWindowFocusChanged(focused);
        if (focused) {
            getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                    | View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_STABLE | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                    | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN);
        }
    }
}
