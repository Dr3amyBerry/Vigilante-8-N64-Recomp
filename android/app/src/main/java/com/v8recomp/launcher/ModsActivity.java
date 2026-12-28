package com.v8recomp.launcher;

import android.app.Activity;
import android.content.ClipData;
import android.content.Intent;
import android.database.Cursor;
import android.net.Uri;
import android.os.Bundle;
import android.provider.OpenableColumns;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/** The cars and the tracks of the user: chooses one for the editor, or brings a new one from a file. */
public final class ModsActivity extends Activity {
    private static final int PICK_MODEL = 1;
    private static final long BIGGEST = 192L * 1024 * 1024;

    private LauncherStyle style;
    private File cars;
    private boolean busy, tracks;
    private Button bring, create, showCars, showTracks;
    private TextView message, heading, advice;
    private LinearLayout list;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        style = new LauncherStyle(this, getIntent().getIntExtra(GameActivity.EXTRA_LANG, NativeBridge.LANG_ES)
                == NativeBridge.LANG_ES);
        LinearLayout row = style.screen();
        LinearLayout left = style.column(row, 1.1f);
        style.title(left, "MODS", 40);
        LinearLayout kinds = new LinearLayout(this);
        left.addView(kinds, new LinearLayout.LayoutParams(-2, -2));
        showCars = kind(kinds, style.label("Coches", "Cars"), false);
        showTracks = kind(kinds, style.label("Pistas", "Tracks"), true);
        create = style.button(left, true, v -> work("", () ->
                CarEditor.text(CarEditor.nativeCreate(CarEditor.bytes(cars.getAbsolutePath()))), null));
        create.setText(style.label("Pista nueva", "New track"));
        style.narrow(create);
        bring = style.button(left, true, v -> pick());
        style.narrow(bring);
        Button back = style.button(left, false, v -> finish());
        back.setText(style.label("Volver", "Back"));
        style.narrow(back);
        message = style.text(14, LauncherStyle.GRAY);
        message.setPadding(0, style.dp(14), style.dp(40), 0);
        left.addView(message);
        LinearLayout right = style.column(row, 1);
        heading = style.text(18, LauncherStyle.AMBER);
        right.addView(heading);
        list = new LinearLayout(this);
        list.setOrientation(LinearLayout.VERTICAL);
        right.addView(list);
        advice = style.text(13, LauncherStyle.GRAY);
        advice.setPadding(0, style.dp(12), 0, 0);
        right.addView(advice);
        show(state != null && state.getBoolean(CarActivity.EXTRA_TRACKS));
        bring.requestFocus();
    }

    @Override
    protected void onSaveInstanceState(Bundle state) {
        super.onSaveInstanceState(state);
        state.putBoolean(CarActivity.EXTRA_TRACKS, tracks);
    }

    private Button kind(LinearLayout line, String name, boolean isTracks) {
        Button button = style.button(line, false, v -> {
            if (busy) return;
            show(isTracks);
            showCars();
        });
        button.setText(name);
        LinearLayout.LayoutParams place = new LinearLayout.LayoutParams(style.dp(118), style.dp(44));
        place.setMargins(0, style.dp(6), style.dp(8), 0);
        button.setMinHeight(0);
        button.setLayoutParams(place);
        return button;
    }

    private void show(boolean isTracks) {
        tracks = isTracks;
        cars = getExternalFilesDir(tracks ? "tracks" : "cars"); // The game reads the same folder
        showCars.setTextColor(tracks ? LauncherStyle.WHITE : LauncherStyle.AMBER);
        showTracks.setTextColor(tracks ? LauncherStyle.AMBER : LauncherStyle.WHITE);
        create.setVisibility(tracks ? View.VISIBLE : View.GONE);
        bring.setText(tracks ? style.label("Importar un terreno", "Import a terrain") : style.label("Importar coche", "Import a car"));
        advice.setText(tracks ? style.label("En el juego salen en el menú de escenarios, después de las once arenas.",
                "In the game they are in the menu of arenas, after the eleven ones.")
                : style.label("En el juego salen en el selector, después del último piloto.\n"
                        + "Para modelar o arreglar una malla: Whisk3D en el teléfono, o Blender en un PC.",
                "In the game they are in the selection screen, after the last driver.\n"
                        + "To model or repair a mesh: Whisk3D on the phone, or Blender on a PC."));
        say("");
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (!busy) showCars();
    }

    @Override
    public void onWindowFocusChanged(boolean focused) {
        super.onWindowFocusChanged(focused);
        if (focused) style.immersive();
    }

    private void say(String text) {
        message.setTextColor(text.isEmpty() ? LauncherStyle.GRAY : LauncherStyle.AMBER);
        message.setText(!text.isEmpty() ? text : tracks ? style.label(
                "Vale un modelo .glb, .fbx, .obj o .zip, o un dibujo con las alturas en grises.",
                "A .glb, .fbx, .obj or .zip model, or an image with the heights in greys.") : style.label(
                "Vale un modelo .glb, .fbx o un .zip con todo. De un .obj, elige a la vez el .obj, el .mtl y sus imágenes.",
                "A .glb or .fbx model, or a .zip with everything. For an .obj, choose the .obj, the .mtl and its images together."));
    }

    private void showCars() {
        CarEditor.nativeTracks(tracks);
        String[] lines = cars == null ? new String[]{""}
                : CarEditor.text(CarEditor.nativeList(CarEditor.bytes(cars.getAbsolutePath()), style.label("1", "").equals("1"))).split("\n");
        heading.setText((tracks ? style.label("Tus pistas · ", "Your tracks · ") : style.label("Tus coches · ", "Your cars · ")) + (lines.length - 1));
        list.removeAllViews();
        for (int i = 1; i < lines.length; i++) {
            String[] parts = lines[i].split("\t", -1);
            Button car = style.button(list, false, v -> open(parts[0]));
            car.setText(parts[1]);
        }
    }

    private void open(String id) {
        work(style.label("Abriendo…", "Opening…"), () ->
                CarEditor.text(CarEditor.nativeOpen(CarEditor.bytes(cars.getAbsolutePath()), CarEditor.bytes(id))), id);
    }

    private void pick() {
        if (busy || cars == null) return;
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("*/*");
        intent.putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true);
        startActivityForResult(intent, PICK_MODEL);
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        List<Uri> files = request == PICK_MODEL && result == RESULT_OK ? chosen(data) : new ArrayList<>();
        if (files.isEmpty()) return;
        work(style.label("Importando…", "Importing…"), () -> {
            File model = copyModel(this, files);
            if (model == null) return style.label("No se puede leer el archivo.", "The file can't be read.");
            return CarEditor.text(CarEditor.nativeImport(CarEditor.bytes(cars.getAbsolutePath()), CarEditor.bytes(model.getAbsolutePath())));
        }, null);
    }

    static List<Uri> chosen(Intent data) {
        List<Uri> files = new ArrayList<>();
        ClipData several = data == null ? null : data.getClipData();
        if (several != null) for (int i = 0; i < several.getItemCount(); i++) files.add(several.getItemAt(i).getUri());
        else if (data != null && data.getData() != null) files.add(data.getData());
        return files;
    }

    /** Copies the files and returns the one of the model, or null. */
    static File copyModel(Activity activity, List<Uri> files) {
        File model = null;
        for (File file : copy(activity, files)) if (model == null || rank(file) > rank(model)) model = file;
        return model;
    }

    /** Which of the chosen files is the model, and not an image or its materials. */
    private static int rank(File file) {
        String name = file.getName().toLowerCase(Locale.ROOT);
        String[] kinds = {".gltf", ".obj", ".fbx", ".glb", ".zip"};
        for (int i = 0; i < kinds.length; i++) if (name.endsWith(kinds[i])) return i + 1;
        return 0;
    }

    /** Copies what the user has chosen to an empty folder of the app, with the names that they had. */
    static List<File> copy(Activity activity, List<Uri> files) {
        File folder = new File(activity.getCacheDir(), "import");
        File[] old = folder.listFiles();
        if (old != null) for (File file : old) file.delete();
        folder.mkdirs();
        List<File> copies = new ArrayList<>();
        long total = 0;
        for (Uri uri : files) {
            String name = "model.glb";
            try (Cursor cursor = activity.getContentResolver().query(uri, new String[]{OpenableColumns.DISPLAY_NAME}, null, null, null)) {
                if (cursor != null && cursor.moveToFirst() && cursor.getString(0) != null) name = cursor.getString(0);
            } catch (RuntimeException ignored) {
                // Without its name, its content tells what it is.
            }
            File copy = new File(folder, name.replaceAll("[\\\\/:*?\"<>|\\x00-\\x1f]", "_").replaceFirst("^\\.+", "_"));
            try (InputStream input = activity.getContentResolver().openInputStream(uri); FileOutputStream output = new FileOutputStream(copy)) {
                byte[] buffer = new byte[65536];
                for (int count; input != null && (count = input.read(buffer)) != -1; ) {
                    if ((total += count) > BIGGEST) return new ArrayList<>();
                    output.write(buffer, 0, count);
                }
                copies.add(copy);
            } catch (IOException | RuntimeException error) {
                copy.delete();
            }
        }
        return copies;
    }

    private interface Task { String run(); }

    /** id: folder of the car, or null for a new one. */
    private void work(String what, Task task, String id) {
        if (busy || cars == null) return;
        busy = true;
        bring.setEnabled(false);
        create.setEnabled(false);
        say(what);
        new Thread(() -> {
            String problem = task.run();
            runOnUiThread(() -> {
                busy = false;
                if (isDestroyed() || isFinishing()) return;
                bring.setEnabled(true);
                create.setEnabled(true);
                say(problem);
                if (!problem.isEmpty()) return;
                Intent intent = new Intent(this, CarActivity.class);
                intent.putExtras(getIntent());
                intent.putExtra(CarActivity.EXTRA_TRACKS, tracks);
                if (id != null) intent.putExtra(CarActivity.EXTRA_CAR, id);
                startActivity(intent);
            });
        }, "Cars").start();
    }
}
