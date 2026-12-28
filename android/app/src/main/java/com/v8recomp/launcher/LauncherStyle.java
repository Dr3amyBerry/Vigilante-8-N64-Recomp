package com.v8recomp.launcher;

import android.app.Activity;
import android.content.res.ColorStateList;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.StateListDrawable;
import android.view.DisplayCutout;
import android.view.Gravity;
import android.view.View;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

/** Look shared by the screens of the launcher: a column on each side of the amber stripe. */
final class LauncherStyle {
    static final int AMBER = 0xffffb547;
    static final int INK = 0xff14171b;
    static final int WHITE = 0xfffff6e8;
    static final int GRAY = 0xffc1c7cf;

    private final Activity activity;
    private final boolean spanish;

    LauncherStyle(Activity activity, boolean spanish) {
        this.activity = activity;
        this.spanish = spanish;
    }

    String label(String es, String en) {
        return spanish ? es : en;
    }

    int dp(int value) {
        return Math.round(value * activity.getResources().getDisplayMetrics().density);
    }

    void immersive() {
        activity.getWindow().getDecorView().setSystemUiVisibility(
                View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_FULLSCREEN);
    }

    /** Sets the screen of the activity and returns the row for the two columns. */
    LinearLayout screen() {
        WindowManager.LayoutParams window = activity.getWindow().getAttributes();
        window.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        activity.getWindow().setAttributes(window);
        immersive();
        activity.getWindow().setStatusBarColor(INK);
        activity.getWindow().setNavigationBarColor(INK);
        ScrollView scroll = new ScrollView(activity);
        scroll.setBackgroundColor(INK);
        scroll.setFillViewport(true);
        LinearLayout row = new LinearLayout(activity) {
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
        activity.setContentView(scroll);
        return row;
    }

    LinearLayout column(LinearLayout row, float weight) {
        LinearLayout column = new LinearLayout(activity);
        column.setOrientation(LinearLayout.VERTICAL);
        column.setPadding(dp(14), dp(8), dp(14), dp(8));
        row.addView(column, new LinearLayout.LayoutParams(0, -2, weight));
        return column;
    }

    TextView text(int size, int color) {
        TextView view = new TextView(activity);
        view.setTextColor(color);
        view.setTextSize(size);
        view.setTypeface(Typeface.DEFAULT_BOLD);
        return view;
    }

    TextView title(LinearLayout column, String content, int size) {
        TextView title = text(size, WHITE);
        title.setTypeface(Typeface.create("sans-serif-condensed", Typeface.BOLD_ITALIC));
        title.setText(content);
        column.addView(title);
        return title;
    }

    GradientDrawable surface(int fill, int border) {
        GradientDrawable shape = new GradientDrawable();
        shape.setColor(fill);
        shape.setStroke(dp(2), border);
        shape.setCornerRadius(dp(9));
        return shape;
    }

    Button button(LinearLayout column, boolean primary, View.OnClickListener action) {
        Button button = new Button(activity);
        button.setAllCaps(false);
        button.setTypeface(Typeface.DEFAULT_BOLD);
        button.setTextSize(primary ? 19 : 15);
        button.setMinHeight(dp(primary ? 56 : 48));
        button.setPadding(dp(14), dp(8), dp(14), dp(8));
        int fill = primary ? AMBER : 0xff292e34;
        StateListDrawable background = new StateListDrawable();
        background.addState(new int[]{-android.R.attr.state_enabled}, surface(0xff494949, 0xff494949));
        background.addState(new int[]{android.R.attr.state_pressed}, surface(0xffdc8023, WHITE));
        background.addState(new int[]{android.R.attr.state_focused}, surface(fill, WHITE));
        background.addState(new int[]{}, surface(fill, fill));
        button.setBackgroundTintList(null);
        button.setBackground(background);
        button.setTextColor(new ColorStateList(new int[][]{{-android.R.attr.state_enabled}, {}},
                new int[]{0xffcccccc, primary ? INK : WHITE}));
        button.setOnClickListener(action);
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        params.topMargin = dp(8);
        column.addView(button, params);
        return button;
    }

    void narrow(Button button) {
        button.getLayoutParams().width = LinearLayout.LayoutParams.WRAP_CONTENT;
        button.setMinWidth(dp(190));
    }
}
