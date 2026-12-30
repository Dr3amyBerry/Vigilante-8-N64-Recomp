package com.v8recomp.launcher;

import android.content.Context;

import java.io.File;

/** The two games. Each one has its own ROM, native library and process. */
enum Game {
    FIRST("VIGILANTE 8", "Vigilante 8", "v8_us.z64", "v8recomp", GameActivity.class, LobbyActivity.class,
            "fd75b40f561049b70b7e0bc652584062061fd17cf23e518700f5dcc5d4938799"),
    SECOND("2ND OFFENSE", "Vigilante 8: 2nd Offense", "v82_us.z64", "v82recomp", SecondGameActivity.class, SecondLobbyActivity.class,
            "46bc15e6fa247275c6c5683cbd4f32646247de9952da68078582eee43d30b4ce");

    final String title, name, library, sha256;
    final Class<?> screen, lobby;
    private final String file;

    Game(String title, String name, String file, String library, Class<?> screen, Class<?> lobby, String sha256) {
        this.title = title;
        this.name = name;
        this.file = file;
        this.library = library;
        this.screen = screen;
        this.lobby = lobby;
        this.sha256 = sha256;
    }

    File rom(Context context) {
        return new File(context.getFilesDir(), "roms/" + file);
    }
}
