package com.v8recomp.launcher;

import android.content.Context;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.text.InputFilter;
import android.text.InputType;
import android.text.SpannableString;
import android.text.style.ForegroundColorSpan;
import android.view.Gravity;
import android.view.View;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputMethodManager;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;

/**
 * Notices and chat of a match of the local network, over the picture of the game: they also have to be seen
 * when the game can't go on because the signal was lost. Without a match, it shows nothing.
 */
final class MatchView extends FrameLayout {
    private static final int POLL_MS = 250, SHOWN_MS = 8000, MAX_LINES = 4;
    private static final int AMBER = 0xffffb547, WHITE = 0xfffff6e8;
    // Values of Message::Kind in v8_net.h
    private static final int TEXT = 0, LEFT = 1, LOST = 2, SUSPENDED = 3, BACK = 4, DIFFERENT = 5, PAUSED = 6;

    private final Handler handler = new Handler(Looper.getMainLooper());
    private final Runnable poll = this::poll;
    private final boolean spanish;
    private final LinearLayout lines;
    private final TextView trouble, chat;
    private final EditText entry;
    private int received;

    MatchView(Context context, boolean spanish) {
        super(context);
        this.spanish = spanish;
        lines = new LinearLayout(context);
        lines.setOrientation(LinearLayout.VERTICAL);
        LayoutParams place = new LayoutParams(dp(330), LayoutParams.WRAP_CONTENT, Gravity.START | Gravity.TOP);
        place.leftMargin = dp(20);
        place.topMargin = dp(160); // Below the radar
        addView(lines, place);

        trouble = line(AMBER, 15);
        trouble.setVisibility(GONE);
        place = new LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT, Gravity.CENTER);
        addView(trouble, place);

        chat = line(0xDDFFE8B5, 11);
        chat.setText("CHAT");
        chat.setBackground(box(0x66121216, 0x88FFA030));
        chat.setVisibility(GONE);
        chat.setOnClickListener(v -> write(true));
        place = new LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT, Gravity.TOP | Gravity.CENTER_HORIZONTAL);
        place.topMargin = 14;
        place.leftMargin = dp(140);
        addView(chat, place);

        entry = new EditText(context);
        entry.setSingleLine(true);
        entry.setTextColor(WHITE);
        entry.setHintTextColor(0xffc1c7cf);
        entry.setHint(label("Mensaje para todos", "Message for everybody"));
        entry.setBackground(box(0xf014171b, AMBER));
        entry.setPadding(dp(14), dp(10), dp(14), dp(10));
        entry.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_CAP_SENTENCES);
        entry.setFilters(new InputFilter[]{new InputFilter.LengthFilter(60)});
        entry.setImeOptions(EditorInfo.IME_FLAG_NO_EXTRACT_UI | EditorInfo.IME_ACTION_SEND);
        entry.setVisibility(GONE);
        entry.setOnEditorActionListener((view, action, event) -> {
            String text = entry.getText().toString().trim();
            if (!text.isEmpty()) NativeBridge.nativeMatchSay(text);
            write(false);
            return true;
        });
        place = new LayoutParams(dp(420), LayoutParams.WRAP_CONTENT, Gravity.TOP | Gravity.CENTER_HORIZONTAL);
        place.topMargin = dp(8);
        addView(entry, place);
    }

    private String label(String es, String en) {
        return spanish ? es : en;
    }

    private int dp(int value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }

    private GradientDrawable box(int fill, int border) {
        GradientDrawable shape = new GradientDrawable();
        shape.setColor(fill);
        shape.setCornerRadius(dp(9));
        shape.setStroke(2, border);
        return shape;
    }

    private TextView line(int color, int size) {
        TextView view = new TextView(getContext());
        view.setTextColor(color);
        view.setTextSize(size);
        view.setTypeface(Typeface.DEFAULT_BOLD);
        view.setPadding(24, 8, 24, 8);
        view.setBackground(box(0xb314171b, 0x00000000));
        return view;
    }

    boolean isWriting() {
        return entry.getVisibility() == VISIBLE;
    }

    void write(boolean writing) {
        InputMethodManager keyboard = (InputMethodManager) getContext().getSystemService(Context.INPUT_METHOD_SERVICE);
        entry.setText("");
        entry.setVisibility(writing ? VISIBLE : GONE);
        if (writing) {
            entry.requestFocus();
            keyboard.showSoftInput(entry, 0);
        } else {
            keyboard.hideSoftInputFromWindow(getWindowToken(), 0);
        }
    }

    @Override
    protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        handler.postDelayed(poll, POLL_MS);
    }

    @Override
    protected void onDetachedFromWindow() {
        handler.removeCallbacks(poll);
        super.onDetachedFromWindow();
    }

    private void poll() {
        handler.postDelayed(poll, POLL_MS);
        String[] state = NativeBridge.nativeMatchState(received).split("\n");
        int problem = Integer.parseInt(state[0].split("\t")[0]);
        chat.setVisibility(problem >= 0 ? VISIBLE : GONE);
        trouble.setVisibility(problem > 0 ? VISIBLE : GONE);
        if (problem == 1) trouble.setText(label("Sin conexión con la sala. Reintentando…", "No connection with the room. Retrying…"));
        if (problem == 2) trouble.setText(label("El dueño de la sala está ausente. Esperando…", "The owner of the room is away. Waiting…"));
        if (problem == 3) trouble.setText(label("Poniéndote al día…", "Catching up…"));
        for (int i = 1; i < state.length; i++) {
            received++;
            String[] message = state[i].split("\t", 4);
            if (message.length == 4) add(Integer.parseInt(message[0]), message[1].equals("1"), message[2], message[3]);
        }
        long now = SystemClock.uptimeMillis();
        for (int i = lines.getChildCount() - 1; i >= 0; i--) {
            View line = lines.getChildAt(i);
            long age = now - (Long) line.getTag();
            if (age > SHOWN_MS || lines.getChildCount() - i > MAX_LINES) lines.removeViewAt(i);
            else line.setAlpha(Math.min(1.0f, (SHOWN_MS - age) / 1000.0f));
        }
    }

    private void add(int kind, boolean own, String name, String text) {
        TextView view = line(kind == TEXT ? WHITE : AMBER, 13);
        if (kind == TEXT) {
            SpannableString content = new SpannableString(name + ": " + text);
            content.setSpan(new ForegroundColorSpan(AMBER), 0, name.length() + 1, 0);
            view.setText(content);
        } else {
            view.setText(notice(kind, own, name));
        }
        view.setTag(SystemClock.uptimeMillis());
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(-2, -2);
        params.bottomMargin = dp(4);
        lines.addView(view, params);
    }

    private String notice(int kind, boolean own, String name) {
        switch (kind) {
            case LEFT: return name + label(" salió de la partida", " left the match");
            case LOST: return own ? label("Perdiste la conexión", "You lost the connection")
                    : name + label(" se desconectó. Reintentando…", " lost the connection. Retrying…");
            case SUSPENDED: return own ? label("La partida siguió sin ti", "The match went on without you")
                    : name + label(" está ausente", " is away");
            case BACK: return own ? label("Volviste a la partida", "You are back in the match")
                    : name + label(" volvió a la partida", " is back in the match");
            case DIFFERENT: return label("La partida ya no es igual en el aparato de ", "The match is no longer the same for ") + name;
            case PAUSED: return own ? label("Pausaste la partida", "You paused the match")
                    : name + label(" pausó la partida", " paused the match");
            default: return "";
        }
    }
}
