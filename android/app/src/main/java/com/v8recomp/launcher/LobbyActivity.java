package com.v8recomp.launcher;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.content.SharedPreferences;
import android.net.wifi.WifiManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.text.InputFilter;
import android.text.InputType;
import android.view.KeyEvent;
import android.view.WindowManager;
import android.view.inputmethod.EditorInfo;
import android.widget.Button;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.TextView;

import java.io.File;
import java.util.ArrayList;
import java.util.List;

/**
 * Creates or joins a match of the local network. It runs in the process of the game, so that the connection
 * made here is the one that the game uses.
 */
public final class LobbyActivity extends Activity {
    private static final int REFRESH_MS = 250;
    // Values of State and Reason in v8_net.h
    private static final int SEARCHING = 1, JOINING = 2, WAITING = 3, READY = 4, FAILED = 5;
    private static final int NO_ANSWER = 1, FULL = 2, PLAYING = 3, OTHER_VERSION = 4, CLOSED = 5, RETURN = 6;

    private final Handler handler = new Handler(Looper.getMainLooper());
    private final Runnable update = this::update;
    private LauncherStyle style;
    private SharedPreferences prefs;
    private WifiManager.MulticastLock broadcasts;
    private String name;
    private String notice = "";
    private String shown = "";   // What the list has now, to touch it only when something changes
    private boolean inRoom, host, playing;
    private LinearLayout list;
    private TextView heading, message;
    private Button start;
    private int percent = 100, cars, refused; // Of what is shared before the match

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        getWindow().setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_ADJUST_PAN
                | WindowManager.LayoutParams.SOFT_INPUT_STATE_HIDDEN);
        style = new LauncherStyle(this, getIntent().getIntExtra(GameActivity.EXTRA_LANG, NativeBridge.LANG_ES)
                == NativeBridge.LANG_ES);
        prefs = getSharedPreferences("v8_recomp_net", MODE_PRIVATE);
        name = prefs.getString("name", Build.MODEL);
        File cars = getExternalFilesDir("cars");
        if (cars != null) NativeBridge.nativeSetCars(cars.getAbsolutePath()); // The room compares the ones of everybody
        WifiManager wifi = (WifiManager) getApplicationContext().getSystemService(WIFI_SERVICE);
        if (wifi != null) {
            // Without this, many phones ignore what is sent to the whole network.
            broadcasts = wifi.createMulticastLock("v8-rooms");
            broadcasts.setReferenceCounted(false);
            broadcasts.acquire();
        }
        showSearch();
    }

    @Override
    protected void onResume() {
        super.onResume();
        handler.post(update);
    }

    @Override
    protected void onPause() {
        handler.removeCallbacks(update);
        super.onPause();
    }

    @Override
    protected void onDestroy() {
        if (broadcasts != null) broadcasts.release();
        if (!playing) NativeBridge.nativeRoomLeave();
        super.onDestroy();
    }

    @Override
    public void onWindowFocusChanged(boolean focused) {
        super.onWindowFocusChanged(focused);
        if (focused) style.immersive();
    }

    @Override
    public void onBackPressed() {
        if (inRoom) showSearch();
        else super.onBackPressed();
    }

    private String label(String es, String en) {
        return style.label(es, en);
    }

    private EditText field(String value, int length, int type) {
        EditText field = new EditText(this);
        field.setSingleLine(true);
        field.setInputType(type);
        field.setFilters(new InputFilter[]{new InputFilter.LengthFilter(length)});
        field.setImeOptions(EditorInfo.IME_FLAG_NO_EXTRACT_UI | EditorInfo.IME_ACTION_DONE);
        field.setText(value);
        field.setSelection(field.length());
        return field;
    }

    // ---------- Rooms of the network ----------

    private void showSearch() {
        inRoom = false;
        shown = "";
        LinearLayout row = style.screen();
        LinearLayout left = style.column(row, 1.15f);
        style.title(left, label("MULTIJUGADOR", "MULTIPLAYER"), 34);
        TextView subtitle = style.text(14, LauncherStyle.AMBER);
        subtitle.setText(label("Red local o zona Wi-Fi", "Local network or hotspot"));
        left.addView(subtitle);
        Button nameButton = style.button(left, false, v -> askName());
        nameButton.setText(label("Tu nombre · ", "Your name · ") + name);
        Button create = style.button(left, true, v -> open(""));
        create.setText(label("Crear sala", "Create room"));
        Button address = style.button(left, false, v -> askAddress());
        address.setText(label("Unirse con dirección", "Join with an address"));
        Button back = style.button(left, false, v -> finish());
        back.setText(label("Volver", "Back"));
        for (Button button : new Button[]{nameButton, create, address, back}) {
            style.narrow(button);
            button.setMinWidth(style.dp(250));
        }
        LinearLayout right = style.column(row, 1);
        heading = style.text(18, LauncherStyle.AMBER);
        heading.setText(label("Salas en tu red", "Rooms in your network"));
        right.addView(heading);
        list = new LinearLayout(this);
        list.setOrientation(LinearLayout.VERTICAL);
        right.addView(list);
        message = style.text(13, LauncherStyle.GRAY);
        message.setPadding(0, style.dp(10), 0, 0);
        right.addView(message);
        create.requestFocus();
        if (!NativeBridge.nativeRoomSearch(name)) {
            notice = label("No se pudo usar la red.", "The network could not be used.");
        }
    }

    private void askName() {
        EditText field = field(name, 16, InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        ask(label("Tu nombre", "Your name"), field, () -> {
            String value = field.getText().toString().trim();
            name = value.isEmpty() ? Build.MODEL : value;
            prefs.edit().putString("name", name).apply();
            showSearch();
        });
    }

    private void askAddress() {
        EditText field = field(prefs.getString("address", ""), 15, InputType.TYPE_CLASS_PHONE);
        field.setHint("192.168.1.5");
        ask(label("Dirección que muestra la sala", "Address shown in the room"), field, () -> {
            String value = field.getText().toString().trim();
            if (!value.matches("\\d{1,3}(\\.\\d{1,3}){3}")) {
                notice = label("Esa dirección no es válida.", "That address isn't valid.");
                return;
            }
            prefs.edit().putString("address", value).apply();
            open(value);
        });
    }

    private void ask(String title, EditText field, Runnable accept) {
        AlertDialog dialog = new AlertDialog.Builder(this).setTitle(title).setView(field)
                .setPositiveButton(label("Aceptar", "OK"), (d, which) -> accept.run())
                .setNegativeButton(label("Cancelar", "Cancel"), null).create();
        dialog.getWindow().setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_STATE_VISIBLE);
        field.setOnEditorActionListener((view, action, event) -> {
            dialog.dismiss();
            accept.run();
            return true;
        });
        dialog.show();
        field.requestFocus();
    }

    // ---------- One room ----------

    private void open(String address) {
        notice = "";
        host = address.isEmpty();
        if (!NativeBridge.nativeRoomOpen(address, name)) {
            notice = host ? label("No se pudo crear la sala. ¿Hay otra abierta en este teléfono?",
                    "The room could not be created. Is there another one open on this phone?")
                    : label("No se pudo usar la red.", "The network could not be used.");
            showSearch();
            return;
        }
        inRoom = true;
        shown = "";
        LinearLayout row = style.screen();
        LinearLayout left = style.column(row, 1.15f);
        style.title(left, host ? label("TU SALA", "YOUR ROOM") : label("SALA", "ROOM"), 34);
        message = style.text(14, LauncherStyle.GRAY);
        message.setPadding(0, style.dp(6), 0, style.dp(6));
        left.addView(message);
        start = null;
        if (host) {
            start = style.button(left, true, v -> NativeBridge.nativeRoomBegin());
            start.setText(label("Empezar partida", "Start match"));
            start.setEnabled(false);
            style.narrow(start);
        }
        Button leave = style.button(left, false, v -> showSearch());
        leave.setText(host ? label("Cerrar sala", "Close room") : label("Salir de la sala", "Leave room"));
        style.narrow(leave);
        LinearLayout right = style.column(row, 1);
        heading = style.text(18, LauncherStyle.AMBER);
        right.addView(heading);
        list = new LinearLayout(this);
        list.setOrientation(LinearLayout.VERTICAL);
        right.addView(list);
        leave.requestFocus();
        update();
    }

    private String problem(int reason) {
        switch (reason) {
            case NO_ANSWER: return label("Nadie respondió en esa dirección.", "Nobody answered at that address.");
            case FULL: return label("La sala está llena.", "The room is full.");
            case PLAYING: return label("Esa sala ya está jugando.", "That room is already playing.");
            case OTHER_VERSION: return label("Las versiones del juego son distintas.", "You have different versions of the game.");
            case CLOSED: return label("La sala se cerró o se perdió la conexión.", "The room was closed or the connection was lost.");
            case RETURN: return label("Volver a la partida", "Go back to the match");
            default: return "";
        }
    }

    private void update() {
        handler.removeCallbacks(update);
        if (playing || isFinishing()) return;
        handler.postDelayed(update, REFRESH_MS);
        String text = NativeBridge.nativeRoomState();
        String[] lines = text.split("\n");
        String[] first = lines[0].split("\t");
        int state = Integer.parseInt(first[0]);
        if (state == READY) {
            play();
            return;
        }
        if (state == FAILED) {
            notice = problem(Integer.parseInt(first[1]));
            showSearch();
            return;
        }
        List<String[]> rows = new ArrayList<>();
        for (int i = 1; i < lines.length; i++) {
            String[] row = lines[i].split("\t", -1);
            if (!row[0].equals("S")) {
                rows.add(row);
            } else if (row.length == 4) {
                percent = Integer.parseInt(row[1]);
                cars = Integer.parseInt(row[2]);
                refused = Integer.parseInt(row[3]);
            }
        }
        if (inRoom) updateRoom(state, rows, !text.equals(shown));
        else updateSearch(rows, !text.equals(shown));
        shown = text;
    }

    private void updateSearch(List<String[]> rows, boolean changed) {
        message.setText(!notice.isEmpty() ? notice : !rows.isEmpty() ? "" : label(
                "Buscando… Todos tienen que estar en el mismo Wi-Fi. Sin router, activa la zona Wi-Fi de un teléfono y conecta los demás a ella.",
                "Searching… Everybody has to be in the same Wi-Fi. Without a router, turn on the hotspot of a phone and connect the others to it."));
        if (!changed) return;
        list.removeAllViews();
        for (String[] room : rows) {
            if (room.length < 6) continue;
            int reason = Integer.parseInt(room[4]);
            Button button = style.button(list, false, v -> open(room[1]));
            button.setText(room[5] + "  ·  " + room[2] + "/" + room[3] + (reason == 0 ? "" : "\n" + problem(reason)));
            button.setEnabled(reason == 0 || reason == RETURN);
        }
    }

    private void updateRoom(int state, List<String[]> rows, boolean changed) {
        if (!changed) return;
        heading.setText(label("Jugadores · ", "Players · ") + rows.size());
        list.removeAllViews();
        for (String[] player : rows) {
            if (player.length < 4) continue;
            boolean local = player[2].equals("1");
            TextView view = style.text(17, local ? LauncherStyle.AMBER : LauncherStyle.WHITE);
            view.setText((Integer.parseInt(player[1]) + 1) + "   " + player[3] + (local ? label("  (tú)", "  (you)") : ""));
            view.setBackground(style.surface(0xff292e34, 0xff292e34));
            view.setPadding(style.dp(14), style.dp(11), style.dp(14), style.dp(11));
            LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(-1, -2);
            params.topMargin = style.dp(8);
            list.addView(view, params);
        }
        String about = cars == 0 ? "" : label("Coches y pistas propios en esta sala · ", "Custom cars and tracks in this room · ") + cars;
        if (refused > 0) {
            about += (about.isEmpty() ? "" : "\n") + refused + label(" no se pueden usar: no son válidos o pesan demasiado.",
                    " can't be used: they aren't valid or are too big.");
        }
        if (!about.isEmpty()) {
            TextView view = style.text(14, LauncherStyle.GRAY);
            view.setText(about);
            view.setPadding(0, style.dp(10), 0, 0);
            list.addView(view);
        }
        boolean busy = percent < 100 && rows.size() > 1;
        String sharing = label("Compartiendo coches y pistas… ", "Sharing cars and tracks… ") + percent + " %";
        if (host) {
            boolean enough = rows.size() > 1 && !busy;
            if (enough && !start.isEnabled()) {
                start.setEnabled(true);
                start.requestFocus();
            }
            start.setEnabled(enough);
            message.setText((busy ? sharing : enough ? label("Empieza cuando estén todos.", "Start when everybody is here.")
                    : label("Esperando jugadores…", "Waiting for players…"))
                    + "\n" + label("Dirección: ", "Address: ") + NativeBridge.nativeRoomAddresses());
        } else {
            message.setText(busy ? sharing : state == WAITING ? label("Empieza el dueño de la sala.", "The owner of the room starts the match.")
                    : label("Conectando…", "Connecting…"));
        }
    }

    private void play() {
        playing = true;
        Intent intent = new Intent(this, GameActivity.class);
        intent.putExtras(getIntent());
        startActivity(intent);
        finish();
    }

    @Override
    public boolean onKeyDown(int keyCode, KeyEvent event) {
        if (keyCode == KeyEvent.KEYCODE_BUTTON_A && getCurrentFocus() instanceof Button) {
            if (event.getRepeatCount() == 0) getCurrentFocus().performClick();
            return true;
        }
        if (keyCode == KeyEvent.KEYCODE_BUTTON_B) {
            if (event.getRepeatCount() == 0) onBackPressed();
            return true;
        }
        return super.onKeyDown(keyCode, event);
    }
}
