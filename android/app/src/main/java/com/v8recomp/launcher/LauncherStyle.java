package com.v8recomp.launcher;

import android.animation.ObjectAnimator;
import android.animation.StateListAnimator;
import android.animation.ValueAnimator;
import android.app.Activity;
import android.app.AlertDialog;
import android.content.Context;
import android.content.res.ColorStateList;
import android.content.res.Configuration;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.Rect;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.InsetDrawable;
import android.graphics.drawable.RippleDrawable;
import android.graphics.drawable.StateListDrawable;
import android.text.InputFilter;
import android.util.TypedValue;
import android.view.DisplayCutout;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowManager;
import android.view.animation.DecelerateInterpolator;
import android.view.inputmethod.EditorInfo;
import android.widget.Button;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.TextView;

/** Look shared by the screens of the launcher: a side with the actions, the amber stripe in a gap of its own, and a side with a list. */
final class LauncherStyle {
    static final int AMBER = 0xffffb547;
    static final int INK = 0xff14171b;
    static final int SIDE = 0xff1e2329;
    static final int WHITE = 0xfffff6e8;
    static final int GRAY = 0xffc1c7cf;
    static final int DIM = 0xff8b939d;
    private static final int BUTTON = 0xff292e34, CHOSEN = 0xff38312a;
    static final int SMALL = 0xff3a424c;
    private static final int MOVE_MS = 200;

    private final Activity activity;
    private final boolean spanish;
    /** The two sides of the last screen. */
    LinearLayout left, right;

    LauncherStyle(Activity activity, boolean spanish) {
        this.activity = activity;
        this.spanish = spanish;
    }

    /** Everything is bigger on a tablet, instead of leaving most of the screen empty. */
    static Context fitted(Context base) {
        Configuration now = base.getResources().getConfiguration();
        float times = Math.min(1.7f, now.smallestScreenWidthDp / 480f);
        if (times <= 1.05f) return base;
        Configuration bigger = new Configuration();
        bigger.densityDpi = Math.round(now.densityDpi * times);
        return base.createConfigurationContext(bigger);
    }

    String label(String es, String en) {
        return spanish ? es : en;
    }

    int dp(float value) {
        return Math.round(value * activity.getResources().getDisplayMetrics().density);
    }

    void immersive() {
        activity.getWindow().getDecorView().setSystemUiVisibility(
                View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_FULLSCREEN);
    }

    /** Leaves room for the notch, and at least this margin at each side. At the right, the list already has a part of it. */
    void margins(View view, int across, int down) {
        view.setOnApplyWindowInsetsListener((v, insets) -> {
            DisplayCutout cutout = insets.getDisplayCutout();
            int from = cutout == null ? 0 : cutout.getSafeInsetLeft(), to = cutout == null ? 0 : cutout.getSafeInsetRight();
            v.setPadding(Math.max(dp(across), from + dp(6)), dp(down), Math.max(dp(across - 8), to), dp(down));
            return insets;
        });
    }

    /** Sets the screen of the activity, with its two sides empty. Each one moves by itself when it doesn't fit. */
    void screen() {
        immersive();
        Stage stage = new Stage(activity);
        margins(stage, 24, 0);
        left = side(stage, 0.56f);
        stage.gap = new View(activity);
        stage.addView(stage.gap, new LinearLayout.LayoutParams(dp(50), -1));
        right = side(stage, 1);
        activity.setContentView(stage);
        enter(left, 0);
        enter(right, 14);
    }

    /** The two backgrounds. The stripe never touches what is at its sides: it goes from corner to corner of the gap. */
    private final class Stage extends LinearLayout {
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Path shape = new Path();
        View gap;

        Stage(Activity activity) {
            super(activity);
            setWillNotDraw(false);
            setBackgroundColor(INK);
        }

        @Override
        protected void onDraw(Canvas canvas) {
            float from = gap.getLeft() + dp(5), to = gap.getRight() - dp(19), height = getHeight();
            shape.reset();
            shape.moveTo(to, 0);
            shape.lineTo(getWidth(), 0);
            shape.lineTo(getWidth(), height);
            shape.lineTo(from, height);
            shape.close();
            paint.setColor(SIDE);
            canvas.drawPath(shape, paint);
            paint.setColor(AMBER);
            paint.setStrokeWidth(dp(3));
            float beyond = (to - from) * 0.05f;
            canvas.drawLine(to + beyond, -height * 0.05f, from - beyond, height * 1.05f, paint);
        }
    }

    private LinearLayout side(LinearLayout stage, float weight) {
        ScrollView scroll = scroll();
        LinearLayout column = vertical();
        column.setPadding(0, dp(22), 0, dp(18));
        scroll.addView(column);
        stage.addView(scroll, new LinearLayout.LayoutParams(0, -1, weight));
        return column;
    }

    /** What is beyond its edges fades. */
    ScrollView scroll() {
        ScrollView scroll = new ScrollView(activity);
        scroll.setFillViewport(true);
        scroll.setVerticalFadingEdgeEnabled(true);
        scroll.setFadingEdgeLength(dp(22));
        scroll.setScrollBarStyle(View.SCROLLBARS_OUTSIDE_OVERLAY);
        scroll.setPadding(0, 0, dp(8), 0); // A lane for its bar
        return scroll;
    }

    LinearLayout vertical() {
        LinearLayout column = new LinearLayout(activity);
        column.setOrientation(LinearLayout.VERTICAL);
        return column;
    }

    /** What has just been put on the screen comes in softly. */
    void enter(View view, int from) {
        view.setAlpha(0);
        view.setTranslationX(dp(from));
        view.animate().alpha(1).translationX(0).setDuration(MOVE_MS + 40).setInterpolator(new DecelerateInterpolator());
    }

    TextView text(int size, int color) {
        TextView view = new TextView(activity);
        view.setTextColor(color);
        view.setTextSize(size);
        view.setTypeface(Typeface.DEFAULT_BOLD);
        return view;
    }

    TextView text(LinearLayout column, String content, int size, int color, int above) {
        TextView view = text(size, color);
        view.setText(content);
        view.setLineSpacing(dp(2), 1);
        LinearLayout.LayoutParams place = new LinearLayout.LayoutParams(-1, -2);
        place.topMargin = dp(above);
        column.addView(view, place);
        return view;
    }

    /** One line that gets smaller instead of being cut. */
    void fit(TextView view, int size) {
        view.setSingleLine(false);
        view.setMaxLines(1);
        view.setAutoSizeTextTypeUniformWithConfiguration(9, size, 1, TypedValue.COMPLEX_UNIT_SP);
    }

    TextView title(LinearLayout column, String content, int size) {
        TextView title = text(size, WHITE);
        title.setTypeface(Typeface.create("sans-serif-condensed", Typeface.BOLD_ITALIC));
        title.setGravity(Gravity.CENTER_VERTICAL);
        title.setIncludeFontPadding(false);
        title.setText(content);
        fit(title, size);
        column.addView(title, new LinearLayout.LayoutParams(-1, dp(size * 1.2f)));
        return title;
    }

    TextView heading(String content) {
        TextView view = text(right, content, 17, AMBER, 2);
        view.setPadding(0, 0, 0, dp(2));
        return view;
    }

    /** A text at the bottom of the left side, when there's room. */
    TextView bottom(String content, int color) {
        left.addView(new View(activity), new LinearLayout.LayoutParams(1, 0, 1));
        return text(left, content, 12, color, 14);
    }

    GradientDrawable surface(int fill, int border) {
        GradientDrawable shape = new GradientDrawable();
        shape.setColor(fill);
        shape.setStroke(dp(2), border);
        shape.setCornerRadius(dp(9));
        return shape;
    }

    /** Background of anything that can be pressed. */
    Drawable pressable(int fill) {
        StateListDrawable states = new StateListDrawable();
        states.addState(new int[]{android.R.attr.state_focused}, surface(fill, WHITE));
        states.addState(new int[]{}, surface(fill, fill));
        return new RippleDrawable(ColorStateList.valueOf(fill == AMBER ? 0x40000000 : 0x33ffffff), states, surface(WHITE, WHITE));
    }

    /** It gives way a little under the finger. */
    void springy(View view) {
        StateListAnimator states = new StateListAnimator();
        states.addState(new int[]{android.R.attr.state_pressed, android.R.attr.state_enabled}, scaled(0.975f, 80));
        states.addState(new int[]{}, scaled(1, 160));
        view.setStateListAnimator(states);
    }

    private ObjectAnimator scaled(float to, int time) {
        ObjectAnimator animator = ObjectAnimator.ofPropertyValuesHolder((Object) null,
                android.animation.PropertyValuesHolder.ofFloat(View.SCALE_X, to), android.animation.PropertyValuesHolder.ofFloat(View.SCALE_Y, to));
        animator.setDuration(time);
        return animator;
    }

    Button button(LinearLayout column, boolean primary, View.OnClickListener action) {
        Button button = new Button(activity) {
            @Override
            public void setEnabled(boolean enabled) {
                super.setEnabled(enabled);
                setAlpha(enabled ? 1 : 0.42f);
            }
        };
        button.setAllCaps(false);
        button.setTypeface(Typeface.DEFAULT_BOLD);
        button.setTextSize(primary ? 18 : 15);
        button.setMinHeight(dp(primary ? 52 : 44));
        button.setMinimumHeight(0);
        button.setPadding(dp(12), dp(6), dp(12), dp(6));
        button.setBackgroundTintList(null);
        button.setBackground(pressable(primary ? AMBER : BUTTON));
        springy(button);
        button.setTextColor(primary ? INK : WHITE);
        button.setOnClickListener(action);
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(-1, -2);
        params.topMargin = dp(8);
        column.addView(button, params);
        return button;
    }

    /** Buttons that share one line in equal parts, with texts that always fit. */
    Button shared(LinearLayout line, String name, int height, int size, View.OnClickListener action) {
        Button button = button(line, false, action);
        button.setText(name);
        button.setMinHeight(0);
        button.setMinWidth(0);
        button.setMinimumWidth(0);
        button.setPadding(dp(5), 0, dp(5), 0);
        fit(button, size);
        LinearLayout.LayoutParams place = new LinearLayout.LayoutParams(0, dp(height), 1);
        if (line.getChildCount() > 1) place.leftMargin = dp(6);
        button.setLayoutParams(place);
        return button;
    }

    /** One of several: only one of them is chosen. */
    void choose(Button button, boolean chosen) {
        button.setBackground(pressable(chosen ? CHOSEN : BUTTON));
        // Its layers don't know the state of the button until it changes again.
        ((RippleDrawable) button.getBackground()).getDrawable(0).setState(button.getDrawableState());
        button.setTextColor(chosen ? AMBER : WHITE);
    }

    /** Something with a name, what it's about under it and its value at the right. */
    final class Row extends LinearLayout {
        final TextView name, detail, value;
        private final Arrow arrow;

        Row(LinearLayout column, boolean inside, View.OnClickListener action) {
            super(activity);
            setGravity(Gravity.CENTER_VERTICAL);
            setMinimumHeight(dp(inside ? 40 : 46));
            setPadding(dp(14), dp(6), dp(14), dp(6));
            LinearLayout texts = vertical();
            texts.addView(name = text(15, WHITE));
            texts.addView(detail = text(12, GRAY));
            detail.setVisibility(GONE);
            addView(texts, new LinearLayout.LayoutParams(0, -2, 1));
            value = text(14, AMBER);
            value.setGravity(Gravity.END);
            value.setVisibility(GONE);
            LinearLayout.LayoutParams place = new LinearLayout.LayoutParams(-2, -2);
            place.leftMargin = dp(12);
            addView(value, place);
            arrow = new Arrow();
            arrow.setVisibility(GONE);
            place = new LinearLayout.LayoutParams(dp(16), dp(16));
            place.leftMargin = dp(10);
            addView(arrow, place);
            if (action != null) {
                setBackground(pressable(inside ? 0 : BUTTON));
                setFocusable(true);
                setOnClickListener(action);
                springy(this);
            } else if (!inside) setBackground(surface(BUTTON, BUTTON));
            place = new LinearLayout.LayoutParams(-1, -2);
            place.topMargin = dp(inside ? 0 : 7);
            column.addView(this, place);
        }

        @Override
        protected void onMeasure(int width, int height) {
            value.setMaxWidth(View.MeasureSpec.getSize(width) * 11 / 20); // The name always has room
            super.onMeasure(width, height);
        }

        Row set(String text, String about, String now) {
            name.setText(text);
            detail.setText(about);
            detail.setVisibility(about.isEmpty() ? GONE : VISIBLE);
            value.setText(now);
            value.setVisibility(now.isEmpty() ? GONE : VISIBLE);
            return this;
        }

        /** It goes to another screen. */
        Row arrow() {
            arrow.setVisibility(VISIBLE);
            arrow.setRotation(-90);
            return this;
        }

        @Override
        public void setEnabled(boolean enabled) {
            super.setEnabled(enabled);
            setAlpha(enabled ? 1 : 0.55f);
        }
    }

    private final class Arrow extends View {
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Path path = new Path();

        Arrow() {
            super(activity);
            paint.setColor(AMBER);
            paint.setStyle(Paint.Style.STROKE);
            paint.setStrokeWidth(dp(2.2f));
            paint.setStrokeCap(Paint.Cap.ROUND);
            paint.setStrokeJoin(Paint.Join.ROUND);
        }

        @Override
        protected void onDraw(Canvas canvas) {
            float w = getWidth(), h = getHeight();
            path.reset();
            path.moveTo(w * 0.2f, h * 0.36f);
            path.lineTo(w * 0.5f, h * 0.66f);
            path.lineTo(w * 0.8f, h * 0.36f);
            canvas.drawPath(path, paint);
        }
    }

    /** A part of the settings: its button unfolds its rows. */
    final class Section {
        final LinearLayout rows;
        final Row header;
        private boolean open;
        private ValueAnimator moving;

        Section(LinearLayout column, Runnable toggle) {
            LinearLayout box = vertical();
            box.setBackground(surface(0xff23282e, 0xff23282e));
            LinearLayout.LayoutParams place = new LinearLayout.LayoutParams(-1, -2);
            place.topMargin = dp(7);
            column.addView(box, place);
            header = new Row(box, false, v -> toggle.run());
            ((LinearLayout.LayoutParams) header.getLayoutParams()).topMargin = 0;
            header.setMinimumHeight(dp(54));
            header.arrow.setVisibility(View.VISIBLE);
            rows = vertical();
            rows.setPadding(dp(6), dp(4), dp(6), dp(6));
            rows.setVisibility(View.GONE);
            box.addView(rows, new LinearLayout.LayoutParams(-1, -2));
        }

        void open(boolean now) {
            if (now == open) return;
            open = now;
            header.arrow.animate().rotation(now ? 180 : 0).setDuration(MOVE_MS);
            if (moving != null) moving.cancel();
            ViewGroup.LayoutParams place = rows.getLayoutParams();
            int from = rows.getVisibility() == View.VISIBLE ? rows.getHeight() : 0, to = 0;
            if (now) {
                rows.measure(View.MeasureSpec.makeMeasureSpec(header.getWidth(), View.MeasureSpec.EXACTLY), View.MeasureSpec.UNSPECIFIED);
                to = rows.getMeasuredHeight();
            }
            rows.setVisibility(View.VISIBLE);
            place.height = from;
            rows.requestLayout();
            int end = to;
            ValueAnimator animator = moving = ValueAnimator.ofInt(from, to);
            animator.setDuration(MOVE_MS);
            animator.setInterpolator(new DecelerateInterpolator());
            animator.addUpdateListener(a -> {
                place.height = (int) a.getAnimatedValue();
                rows.setAlpha(end > 0 ? a.getAnimatedFraction() : 1 - a.getAnimatedFraction());
                rows.requestLayout();
            });
            animator.addListener(new android.animation.AnimatorListenerAdapter() {
                private boolean cancelled;
                @Override public void onAnimationCancel(android.animation.Animator a) { cancelled = true; }
                @Override public void onAnimationEnd(android.animation.Animator a) {
                    if (cancelled) return;
                    place.height = ViewGroup.LayoutParams.WRAP_CONTENT;
                    rows.setAlpha(1);
                    rows.setVisibility(end > 0 ? View.VISIBLE : View.GONE);
                    rows.requestLayout();
                    // What has been opened is seen whole.
                    if (end > 0) rows.post(() -> rows.requestRectangleOnScreen(new Rect(0, 0, rows.getWidth(), rows.getHeight() + dp(10))));
                }
            });
            animator.start();
        }
    }

    /** A thin bar for something that takes time. Hidden until it's needed. */
    ProgressBar progress(LinearLayout column) {
        ProgressBar bar = new ProgressBar(activity, null, android.R.attr.progressBarStyleHorizontal);
        bar.setProgressTintList(ColorStateList.valueOf(AMBER));
        bar.setIndeterminateTintList(ColorStateList.valueOf(AMBER));
        bar.setVisibility(View.INVISIBLE);
        column.addView(bar, new LinearLayout.LayoutParams(-1, dp(14)));
        return bar;
    }

    /** A text to write in a question. */
    EditText field(String value, String hint, int length, int type) {
        EditText field = new EditText(activity);
        field.setSingleLine(true);
        field.setInputType(type);
        field.setFilters(new InputFilter[]{new InputFilter.LengthFilter(length)});
        field.setImeOptions(EditorInfo.IME_FLAG_NO_EXTRACT_UI | EditorInfo.IME_ACTION_DONE);
        field.setHint(hint);
        field.setText(value);
        field.setSelection(field.length());
        return field;
    }

    /** A question over the screen. field: what has to be written, or null. */
    void ask(String title, EditText field, String yes, Runnable accept) {
        ask(title, field, yes, label("Cancelar", "Cancel"), accept);
    }

    void ask(String title, EditText field, String yes, String no, Runnable accept) {
        // In one line, because the keyboard takes most of the screen.
        LinearLayout box = new LinearLayout(activity);
        box.setGravity(Gravity.CENTER_VERTICAL);
        box.setPadding(dp(20), dp(field == null ? 18 : 8), dp(20), 0);
        TextView text = text(field == null ? 16 : 14, field == null ? WHITE : AMBER);
        text.setText(title);
        if (field != null) text.setMaxWidth(dp(150));
        box.addView(text);
        if (field != null) {
            LinearLayout.LayoutParams place = new LinearLayout.LayoutParams(0, dp(46), 1);
            place.leftMargin = dp(14);
            box.addView(field, place);
        }
        AlertDialog dialog = new AlertDialog.Builder(activity).setView(box).setPositiveButton(yes, (d, which) -> accept.run())
                .setNegativeButton(no, null).create();
        GradientDrawable back = surface(0xff262c33, SMALL);
        back.setCornerRadius(dp(14));
        dialog.getWindow().setBackgroundDrawable(new InsetDrawable(back, dp(16), dp(4), dp(16), dp(4)));
        if (field != null) {
            dialog.getWindow().setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_STATE_VISIBLE);
            field.setOnEditorActionListener((view, action, event) -> {
                dialog.dismiss();
                accept.run();
                return true;
            });
        }
        dialog.show();
        if (field != null) field.requestFocus();
    }

    /** The button A of a gamepad. False if nothing is chosen. */
    static boolean pressFocus(Activity activity) {
        View focus = activity.getCurrentFocus();
        return focus != null && focus.isClickable() && focus.performClick();
    }
}
