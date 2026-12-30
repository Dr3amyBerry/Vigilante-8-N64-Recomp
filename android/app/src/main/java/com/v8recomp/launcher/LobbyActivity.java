package com.v8recomp.launcher;

import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.net.wifi.WifiManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.text.InputType;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.View;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.TextView;

import java.io.File;
import java.util.ArrayList;
import java.util.List;

/**
 * Creates or joins a match of the local network. It runs in the process of the game, so that the connection
 * made here is the one that the game uses.
 */
public class LobbyActivity extends Activity {
    /** Address of a room to enter right away, which comes from the rooms of the other game. */
    private static final String EXTRA_ROOM = "room";
    private static final int REFRESH_MS = 250;
    private static final int SEATS = 4;
    // Values of State and Reason in v8_net.h
    private static final int SEARCHING = 1, JOINING = 2, WAITING = 3, READY = 4, FAILED = 5;
    private static final int NO_ANSWER = 1, FULL = 2, PLAYING = 3, OTHER_VERSION = 4, CLOSED = 5, RETURN = 6, OTHER_GAME = 7;

    private final Handler handler = new Handler(Looper.getMainLooper());
    private final Runnable update = this::update;
    private final Game game = this instanceof SecondLobbyActivity ? Game.SECOND : Game.FIRST;
    private LauncherStyle style;
    private SharedPreferences prefs;
    private WifiManager.MulticastLock broadcasts;
    private String name;
    private String notice = "", address = ""; // Of the room that is open
    private String shown = "";   // What the list has now, to touch it only when something changes
    private boolean inRoom, host, playing;
    private LinearLayout list;
    private TextView heading, message;
    private Button start;
    private LauncherStyle.Row nameRow;
    private ProgressBar sharing;
    private String listed = "";
    private int percent = 100, cars, refused; // Of what is shared before the match

    @Override
    protected void attachBaseContext(Context base) {
        super.attachBaseContext(LauncherStyle.fitted(base));
    }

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
        String room = getIntent().getStringExtra(EXTRA_ROOM);
        getIntent().removeExtra(EXTRA_ROOM);
        if (room == null) showSearch();
        else open(room);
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

    // ---------- Rooms of the network ----------

    private void showSearch() {
        inRoom = false;
        shown = listed = "";
        style.screen();
        style.title(style.left, label("MULTIJUGADOR", "MULTIPLAYER"), 32);
        style.text(style.left, shortName(game), 13, LauncherStyle.AMBER, 0)
                .setPadding(0, 0, 0, style.dp(4));
        Button create = style.button(style.left, true, v -> open(""));
        create.setText(label("Crear sala", "Create room"));
        nameRow = style.new Row(style.left, false, v -> askName());
        nameRow.set(name, label("Tu nombre", "Your name"), "");
        style.new Row(style.left, false, v -> askAddress()).set(label("Unirse con dirección", "Join with an address"), "", "");
        Button back = style.button(style.left, false, v -> finish());
        back.setText(label("Volver", "Back"));
        heading = style.heading(label("Salas en tu red", "Rooms in your network"));
        list = style.vertical();
        style.right.addView(list);
        message = style.text(style.right, "", 13, LauncherStyle.GRAY, 8);
        create.requestFocus();
        if (!NativeBridge.nativeRoomSearch(name)) {
            notice = label("No se pudo usar la red.", "The network could not be used.");
        }
    }

    private void askName() {
        EditText field = style.field(name, "", 16, InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        style.ask(label("Tu nombre", "Your name"), field, label("Aceptar", "OK"), () -> {
            String value = field.getText().toString().trim();
            name = value.isEmpty() ? Build.MODEL : value;
            prefs.edit().putString("name", name).apply();
            nameRow.set(name, label("Tu nombre", "Your name"), "");
            NativeBridge.nativeRoomSearch(name);
        });
    }

    private void askAddress() {
        EditText field = style.field(prefs.getString("address", ""), "192.168.1.5", 15, InputType.TYPE_CLASS_PHONE);
        style.ask(label("Dirección que muestra la sala", "Address shown in the room"), field, label("Aceptar", "OK"), () -> {
            String value = field.getText().toString().trim();
            if (!value.matches("\\d{1,3}(\\.\\d{1,3}){3}")) {
                notice = label("Esa dirección no es válida.", "That address isn't valid.");
                return;
            }
            prefs.edit().putString("address", value).apply();
            open(value);
        });
    }

    // ---------- One room ----------

    private void open(String address) {
        notice = "";
        this.address = address;
        host = address.isEmpty();
        if (!NativeBridge.nativeRoomOpen(address, name)) {
            notice = host ? label("No se pudo crear la sala. ¿Hay otra abierta en este teléfono?",
                    "The room could not be created. Is there another one open on this phone?")
                    : label("No se pudo usar la red.", "The network could not be used.");
            showSearch();
            return;
        }
        inRoom = true;
        shown = listed = "";
        style.screen();
        style.title(style.left, host ? label("TU SALA", "YOUR ROOM") : label("SALA", "ROOM"), 32);
        style.text(style.left, shortName(game), 13, LauncherStyle.AMBER, 0).setPadding(0, 0, 0, style.dp(4));
        start = null;
        if (host) {
            start = style.button(style.left, true, v -> NativeBridge.nativeRoomBegin());
            start.setText(label("Empezar partida", "Start match"));
            start.setEnabled(false);
        }
        Button leave = style.button(style.left, false, v -> showSearch());
        leave.setText(host ? label("Cerrar sala", "Close room") : label("Salir de la sala", "Leave room"));
        message = style.text(style.left, "", 13, LauncherStyle.WHITE, 12);
        if (host) style.text(style.left, label("Dirección: ", "Address: ") + NativeBridge.nativeRoomAddresses(), 13, LauncherStyle.GRAY, 4);
        sharing = style.progress(style.left);
        heading = style.heading("");
        list = style.vertical();
        style.right.addView(list);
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
            case OTHER_GAME: return label("En esa sala se juega al otro Vigilante 8, y falta su ROM.", "That room plays the other Vigilante 8, and its ROM is missing.");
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
            int reason = Integer.parseInt(first[1]);
            if (reason == OTHER_GAME && enter(other(), address)) return;
            notice = problem(reason);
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

    /** Only when it's another text: this is called several times each second. */
    private void say(String text) {
        if (!text.contentEquals(message.getText())) message.setText(text);
    }

    private void updateSearch(List<String[]> rows, boolean changed) {
        say(!notice.isEmpty() ? notice : !rows.isEmpty() ? "" : label(
                "Buscando… Todos tienen que estar en el mismo Wi-Fi. Sin router, activa la zona Wi-Fi de un teléfono y conecta los demás a ella.",
                "Searching… Everybody has to be in the same Wi-Fi. Without a router, turn on the hotspot of a phone and connect the others to it."));
        int color = notice.isEmpty() ? LauncherStyle.GRAY : LauncherStyle.AMBER;
        if (message.getCurrentTextColor() != color) message.setTextColor(color);
        if (!changed) return;
        View focus = list.getFocusedChild();
        String chosen = focus == null ? "" : (String) focus.getTag();
        list.removeAllViews();
        for (String[] room : rows) {
            if (room.length < 7) continue;
            int reason = Integer.parseInt(room[4]);
            Game its = room[5].equals("0") ? Game.FIRST : Game.SECOND;
            LauncherStyle.Row view = style.new Row(list, false, v -> {
                if (its == game) open(room[1]);
                else if (!enter(its, room[1])) notice = problem(OTHER_GAME);
            });
            view.set(room[6], shortName(its) + (reason == 0 ? "" : "  ·  " + problem(reason)), room[2] + " / " + room[3]);
            view.setEnabled(reason == 0 || reason == RETURN);
            view.setTag(room[1]);
            if (chosen.equals(room[1])) view.requestFocus();
        }
    }

    private void updateRoom(int state, List<String[]> rows, boolean changed) {
        if (!changed) return;
        heading.setText(label("Jugadores  ·  ", "Players  ·  ") + rows.size() + " / " + SEATS);
        StringBuilder now = new StringBuilder().append(cars).append(' ').append(refused);
        for (String[] player : rows) now.append('\n').append(String.join("\t", player));
        if (!now.toString().equals(listed)) {
            listed = now.toString();
            showPlayers(rows);
        }
        boolean busy = percent < 100 && rows.size() > 1;
        String progress = label("Compartiendo coches y pistas… ", "Sharing cars and tracks… ") + percent + " %";
        sharing.setVisibility(busy ? View.VISIBLE : View.INVISIBLE);
        sharing.setProgress(percent, true);
        if (host) {
            boolean enough = rows.size() > 1 && !busy;
            if (enough && !start.isEnabled()) {
                start.setEnabled(true);
                start.requestFocus();
            }
            start.setEnabled(enough);
            message.setText(busy ? progress : enough ? label("Empieza cuando estén todos.", "Start when everybody is here.")
                    : label("Esperando jugadores…", "Waiting for players…"));
        } else {
            message.setText(busy ? progress : state == WAITING ? label("Empieza el dueño de la sala.", "The owner of the room starts the match.")
                    : label("Conectando…", "Connecting…"));
        }
    }

    /** One place for each player, also for the ones that can still come. */
    private void showPlayers(List<String[]> rows) {
        list.removeAllViews();
        for (int i = 0; i < SEATS; i++) {
            String[] player = i < rows.size() && rows.get(i).length >= 4 ? rows.get(i) : null;
            LauncherStyle.Row view = style.new Row(list, false, null);
            if (player == null) {
                view.set(label("Sitio libre", "Free place"), "", "");
                view.name.setTextColor(LauncherStyle.DIM);
                view.setBackground(style.surface(0, LauncherStyle.SMALL));
                continue;
            }
            view.set(player[3], "", player[2].equals("1") ? label("Tú", "You") : "");
            TextView number = style.text(14, LauncherStyle.INK);
            number.setText(String.valueOf(Integer.parseInt(player[1]) + 1));
            number.setGravity(Gravity.CENTER);
            number.setBackground(style.surface(LauncherStyle.AMBER, LauncherStyle.AMBER));
            LinearLayout.LayoutParams place = new LinearLayout.LayoutParams(style.dp(28), style.dp(28));
            place.rightMargin = style.dp(12);
            view.addView(number, 0, place);
        }
        String about = cars == 0 ? "" : label("Coches y pistas propios en esta sala: ", "Custom cars and tracks in this room: ") + cars;
        if (refused > 0) {
            about += (about.isEmpty() ? "" : "\n") + refused + label(" no se pueden usar: no son válidos o pesan demasiado.",
                    " can't be used: they aren't valid or are too big.");
        }
        if (!about.isEmpty()) style.text(list, about, 13, LauncherStyle.GRAY, 10);
    }

    private static String shortName(Game game) {
        return game == Game.FIRST ? "Vigilante 8" : "2nd Offense";
    }

    private Game other() {
        return game == Game.FIRST ? Game.SECOND : Game.FIRST;
    }

    /** The room of the other game is in its own process. False without its ROM. */
    private boolean enter(Game its, String address) {
        if (!its.rom(this).isFile()) return false;
        NativeBridge.nativeRoomLeave();
        Intent intent = new Intent(this, its.lobby);
        intent.putExtras(getIntent());
        intent.putExtra(GameActivity.EXTRA_ROM_PATH, its.rom(this).getAbsolutePath());
        intent.putExtra(EXTRA_ROOM, address);
        startActivity(intent);
        finish();
        return true;
    }

    private void play() {
        playing = true;
        Intent intent = new Intent(this, game.screen);
        intent.putExtras(getIntent());
        startActivity(intent);
        finish();
    }

    @Override
    public boolean onKeyDown(int keyCode, KeyEvent event) {
        if (keyCode == KeyEvent.KEYCODE_BUTTON_A) {
            if (event.getRepeatCount() == 0) LauncherStyle.pressFocus(this);
            return true;
        }
        if (keyCode == KeyEvent.KEYCODE_BUTTON_B) {
            if (event.getRepeatCount() == 0) onBackPressed();
            return true;
        }
        return super.onKeyDown(keyCode, event);
    }
}
