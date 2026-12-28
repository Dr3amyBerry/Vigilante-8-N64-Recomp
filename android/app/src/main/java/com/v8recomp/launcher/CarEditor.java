package com.v8recomp.launcher;

import java.nio.charset.StandardCharsets;

/** The editor of cars and of tracks, which is the same one as in Windows (src/v8_editor.cpp). Only one of them can be open. */
final class CarEditor {
    static {
        System.loadLibrary("v8recomp");
    }

    // What can be done with a row
    static final int PRESS = 1, STEP = 2, SLIDE = 4, TYPE = 8, OPEN = 16, HEAR = 32;
    static final int UNDO = 12; // Row of the tracks, kUndo in v8_editor.h
    /** The row that adds a model to a track. */
    static final int OBJECT = 60;

    static final class Row {
        int id, can;
        float at;
        String name, value;
    }

    private CarEditor() {}

    static byte[] bytes(String text) {
        return text.getBytes(StandardCharsets.UTF_8);
    }

    static String text(byte[] bytes) {
        return bytes == null ? "" : new String(bytes, StandardCharsets.UTF_8);
    }

    static Row row(String line) {
        String[] parts = line.split("\t", -1);
        Row row = new Row();
        row.id = Integer.parseInt(parts[0]);
        row.can = Integer.parseInt(parts[1]);
        row.at = Float.parseFloat(parts[2]);
        row.name = parts[3];
        row.value = parts[4];
        return row;
    }

    // The ones that return a text explain why it couldn't be done.
    static native byte[] nativeList(byte[] cars, boolean spanish);
    static native void nativeTracks(boolean yes); // What the other functions are for
    static native byte[] nativeCreate(byte[] tracks);
    static native byte[] nativeOpen(byte[] cars, byte[] id);
    static native byte[] nativeImport(byte[] cars, byte[] file);
    static native byte[] nativeSave();
    static native byte[] nativeRemove(byte[] cars, byte[] id);
    static native void nativeClose();
    static native byte[] nativeDescribe(int section);
    static native byte[] nativePress(int row);
    static native byte[] nativeStep(int row, int amount);
    static native byte[] nativeSlide(int row, float at);
    static native byte[] nativeType(int row, byte[] text);
    static native byte[] nativeFile(int row, byte[] file);
    static native short[] nativeSound(int row);
    static native void nativeDraw(int[] pixels, int width, int height, int section);
    static native void nativeTurn(float across, float down);
    static native void nativeZoom(float times);
    static native void nativePan(float across, float down);
    // False if that place isn't of the ground. moment: 0, the finger comes; 1, it moves; 2, it leaves.
    static native boolean nativePaint(float x, float y, float shape, int section, int moment);
}
