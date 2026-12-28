package com.v8recomp.launcher;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.content.res.ColorStateList;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Rect;
import android.media.AudioAttributes;
import android.media.AudioFormat;
import android.media.AudioTrack;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.text.InputFilter;
import android.text.InputType;
import android.text.SpannableString;
import android.text.style.ForegroundColorSpan;
import android.text.style.RelativeSizeSpan;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.ScaleGestureDetector;
import android.view.View;
import android.view.WindowManager;
import android.view.inputmethod.EditorInfo;
import android.widget.Button;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.TextView;

import java.io.File;
import java.util.Collections;
import java.util.List;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/** Editor of the car or the track that ModsActivity has opened. It shows the rows that the native part describes. */
public final class CarActivity extends Activity {
    static final String EXTRA_CAR = "car", EXTRA_TRACKS = "tracks";
    private static final int DATA = 6, WEAPONS = 2; // Sections of a car
    private static final int PICK_FILE = 1;

    private final Handler handler = new Handler(Looper.getMainLooper());
    private final ExecutorService worker = Executors.newSingleThreadExecutor();
    private LauncherStyle style;
    private CarView view;
    private LinearLayout rows;
    private TextView title, note;
    private Button[] tabs;
    private Button save;
    private int section, picking;
    private boolean busy, changed, tracks;
    private String notice = "", shape = "";
    private AudioTrack track;

    private interface Task { byte[] run(); }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        style = new LauncherStyle(this, getIntent().getIntExtra(GameActivity.EXTRA_LANG, NativeBridge.LANG_ES)
                == NativeBridge.LANG_ES);
        tracks = getIntent().getBooleanExtra(EXTRA_TRACKS, false);
        File cars = getExternalFilesDir(tracks ? "tracks" : "cars");
        CarEditor.nativeTracks(tracks);
        String first = CarEditor.text(CarEditor.nativeDescribe(0));
        if (cars == null || first.startsWith("\t\t")) { // The system closed the app and the car is gone
            finish();
            return;
        }
        getWindow().setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_ADJUST_PAN | WindowManager.LayoutParams.SOFT_INPUT_STATE_HIDDEN);
        String[] names = CarEditor.text(CarEditor.nativeList(CarEditor.bytes(cars.getAbsolutePath()), style.label("1", "").equals("1"))).split("\n")[0].split("\t");
        build(names);
        refresh();
    }

    private void build(String[] names) {
        WindowManager.LayoutParams window = getWindow().getAttributes();
        window.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        getWindow().setAttributes(window);
        style.immersive();
        LinearLayout screen = new LinearLayout(this);
        screen.setBackgroundColor(LauncherStyle.INK);
        screen.setOnApplyWindowInsetsListener((v, insets) -> {
            int left = insets.getDisplayCutout() == null ? 0 : insets.getDisplayCutout().getSafeInsetLeft();
            int right = insets.getDisplayCutout() == null ? 0 : insets.getDisplayCutout().getSafeInsetRight();
            v.setPadding(Math.max(style.dp(10), left), style.dp(8), Math.max(style.dp(10), right), style.dp(8));
            return insets;
        });

        LinearLayout left = new LinearLayout(this);
        left.setOrientation(LinearLayout.VERTICAL);
        view = new CarView();
        left.addView(view, new LinearLayout.LayoutParams(-1, 0, 1));
        note = style.text(12, LauncherStyle.GRAY);
        note.setGravity(Gravity.CENTER);
        note.setPadding(0, style.dp(4), 0, 0);
        left.addView(note);
        LinearLayout buttons = new LinearLayout(this);
        save = style.button(buttons, true, v -> work(CarEditor::nativeSave, tracks ? style.label("Guardada. Ya está en el menú de escenarios.",
                "Saved. It's already in the menu of arenas.") : style.label("Guardado. Ya está en el selector del juego.",
                "Saved. It's already in the selection screen of the game.")));
        save.setText(style.label("Guardar", "Save"));
        Button back = style.button(buttons, false, v -> onBackPressed());
        back.setText(style.label("Volver", "Back"));
        String id = getIntent().getStringExtra(EXTRA_CAR);
        Button remove = style.button(buttons, false, v -> ask(style.label("Se borrará del teléfono.", "It will be deleted from the phone."), style.label("Borrar", "Delete"), () -> {
            CarEditor.nativeRemove(CarEditor.bytes(getExternalFilesDir(tracks ? "tracks" : "cars").getAbsolutePath()), CarEditor.bytes(id));
            finish();
        }));
        remove.setText(style.label("Borrar", "Delete"));
        remove.setVisibility(id == null ? View.GONE : View.VISIBLE);
        Button undo = style.button(buttons, false, v -> work(() -> CarEditor.nativePress(CarEditor.UNDO), ""));
        undo.setText(style.label("Deshacer", "Undo"));
        undo.setVisibility(tracks ? View.VISIBLE : View.GONE);
        for (Button button : new Button[]{save, back, remove, undo}) {
            LinearLayout.LayoutParams place = new LinearLayout.LayoutParams(0, style.dp(44), 1);
            place.setMargins(0, style.dp(4), style.dp(6), 0);
            button.setMinHeight(0);
            button.setTextSize(15);
            button.setPadding(style.dp(4), 0, style.dp(4), 0);
            button.setLayoutParams(place);
        }
        left.addView(buttons);
        LinearLayout.LayoutParams wide = new LinearLayout.LayoutParams(0, -1, 1.2f);
        wide.rightMargin = style.dp(10);
        screen.addView(left, wide);

        LinearLayout right = new LinearLayout(this);
        right.setOrientation(LinearLayout.VERTICAL);
        title = style.title(right, "", 22);
        title.setSingleLine();
        tabs = new Button[names.length];
        LinearLayout line = null;
        for (int i = 0; i < names.length; i++) {
            if (i == 0 || (i == 4 && names.length > 5)) right.addView(line = new LinearLayout(this));
            int index = i;
            tabs[i] = style.button(line, false, v -> {
                section = index;
                notice = "";
                refresh();
            });
            tabs[i].setText(names[i]);
            tabs[i].setTextSize(12);
            tabs[i].setSingleLine();
            tabs[i].setMinHeight(0);
            tabs[i].setMinWidth(0);
            tabs[i].setMinimumWidth(0);
            tabs[i].setPadding(style.dp(2), 0, style.dp(2), 0);
            LinearLayout.LayoutParams place = new LinearLayout.LayoutParams(0, style.dp(34), 1);
            place.setMargins(0, style.dp(4), style.dp(4), 0);
            tabs[i].setLayoutParams(place);
        }
        ScrollView scroll = new ScrollView(this);
        rows = new LinearLayout(this);
        rows.setOrientation(LinearLayout.VERTICAL);
        scroll.addView(rows);
        right.addView(scroll, new LinearLayout.LayoutParams(-1, 0, 1));
        screen.addView(right, new LinearLayout.LayoutParams(0, -1, 1));
        setContentView(screen);
    }

    @Override
    public void onWindowFocusChanged(boolean focused) {
        super.onWindowFocusChanged(focused);
        if (focused) style.immersive();
    }

    @Override
    protected void onPause() {
        silence();
        super.onPause();
    }

    @Override
    protected void onDestroy() {
        if (isFinishing()) worker.execute(CarEditor::nativeClose);
        worker.shutdown();
        super.onDestroy();
    }

    @Override
    public void onBackPressed() {
        if (busy) return;
        if (!changed) finish();
        else ask(style.label("Hay cambios sin guardar.", "There are changes that aren't saved."), style.label("Perderlos", "Lose them"), this::finish);
    }

    private void ask(String question, String yes, Runnable action) {
        if (busy) return;
        new AlertDialog.Builder(this).setMessage(question).setPositiveButton(yes, (d, w) -> action.run())
                .setNegativeButton(style.label("Cancelar", "Cancel"), null).show();
    }

    /** Does something in another thread. done: what to say when it goes well. */
    private void work(Task task, String done) {
        if (busy) return;
        busy = true;
        notice = "";
        Runnable wait = () -> note.setText(style.label("Preparando…", "Working…"));
        handler.postDelayed(wait, 200);
        worker.execute(() -> {
            String problem = CarEditor.text(task.run());
            handler.post(() -> {
                handler.removeCallbacks(wait);
                busy = false;
                notice = problem.isEmpty() ? done : problem;
                if (!isDestroyed()) refresh();
            });
        });
    }

    private void refresh() {
        String[] lines = CarEditor.text(CarEditor.nativeDescribe(section)).split("\n");
        String[] head = lines[0].split("\t", -1);
        title.setText(head[0]);
        note.setText(notice.isEmpty() ? head[1] : notice);
        note.setTextColor(notice.isEmpty() ? LauncherStyle.GRAY : LauncherStyle.AMBER);
        changed = head[2].equals("1");
        for (int i = 0; i < tabs.length; i++) tabs[i].setTextColor(i == section ? LauncherStyle.AMBER : LauncherStyle.WHITE);
        // The same rows only change their texts, so that the button that is being pressed stays there.
        StringBuilder now = new StringBuilder().append(section);
        for (int i = 1; i < lines.length; i++) {
            CarEditor.Row row = CarEditor.row(lines[i]);
            now.append(' ').append(row.id).append(',').append(row.can);
        }
        if (!now.toString().equals(shape)) {
            shape = now.toString();
            rows.removeAllViews();
            for (int i = 1; i < lines.length; i++) addRow(CarEditor.row(lines[i]));
        }
        for (int i = 1; i < lines.length; i++) showRow(rows.getChildAt(i - 1), CarEditor.row(lines[i]));
        view.invalidate();
    }

    private void addRow(CarEditor.Row row) {
        LinearLayout box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setBackground(style.surface(0xff292e34, 0xff292e34));
        LinearLayout.LayoutParams place = new LinearLayout.LayoutParams(-1, -2);
        place.setMargins(0, style.dp(5), style.dp(4), 0);
        rows.addView(box, place);
        LinearLayout line = new LinearLayout(this);
        line.setGravity(Gravity.CENTER_VERTICAL);
        box.addView(line);
        Button name = style.button(line, false, v -> main(row));
        name.setGravity(Gravity.CENTER_VERTICAL);
        name.setStateListAnimator(null); // Without a shadow over its box
        name.setTextSize(14);
        name.setMinHeight(style.dp(44));
        name.setPadding(style.dp(12), 0, style.dp(4), 0);
        name.setLayoutParams(new LinearLayout.LayoutParams(0, -2, 1));
        if ((row.can & CarEditor.STEP) != 0) {
            small(line, "−", 40, v -> work(() -> CarEditor.nativeStep(row.id, -1), ""), true);
            small(line, "+", 40, v -> work(() -> CarEditor.nativeStep(row.id, 1), ""), true);
        }
        if ((row.can & CarEditor.OPEN) != 0) small(line, style.label("Archivo", "File"), 68, v -> pick(row.id), false);
        if ((row.can & CarEditor.HEAR) != 0) small(line, "▶", 40, v -> listen(row.id), false);
        if ((row.can & CarEditor.SLIDE) == 0) return;
        SeekBar bar = new SeekBar(this);
        bar.setMax(1000);
        bar.setProgressTintList(ColorStateList.valueOf(LauncherStyle.AMBER));
        bar.setThumbTintList(ColorStateList.valueOf(LauncherStyle.AMBER));
        bar.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            private boolean held;
            @Override public void onProgressChanged(SeekBar b, int value, boolean user) {
                if (user && !held) work(() -> CarEditor.nativeSlide(row.id, value / 1000f), ""); // With a gamepad
            }
            @Override public void onStartTrackingTouch(SeekBar b) { held = true; }
            @Override public void onStopTrackingTouch(SeekBar b) {
                held = false;
                float at = b.getProgress() / 1000f;
                work(() -> CarEditor.nativeSlide(row.id, at), "");
            }
        });
        box.addView(bar, new LinearLayout.LayoutParams(-1, style.dp(34)));
    }

    private void showRow(View box, CarEditor.Row row) {
        LinearLayout line = (LinearLayout) ((LinearLayout) box).getChildAt(0);
        SpannableString text = new SpannableString(row.value.isEmpty() ? row.name : row.name + "\n" + row.value);
        if (!row.value.isEmpty()) {
            text.setSpan(new RelativeSizeSpan(0.82f), row.name.length() + 1, text.length(), 0);
            text.setSpan(new ForegroundColorSpan(LauncherStyle.GRAY), row.name.length() + 1, text.length(), 0);
        }
        ((Button) line.getChildAt(0)).setText(text);
        if ((row.can & CarEditor.SLIDE) != 0) ((SeekBar) ((LinearLayout) box).getChildAt(1)).setProgress(Math.round(row.at * 1000));
    }

    private void small(LinearLayout line, String text, int width, View.OnClickListener action, boolean repeat) {
        Button button = style.button(line, false, action);
        button.setText(text);
        if (text.length() > 1) button.setTextSize(13);
        button.setMinWidth(0);
        button.setMinimumWidth(0);
        button.setMinHeight(0);
        button.setPadding(0, 0, 0, 0);
        button.setBackground(style.surface(0xff3a424c, 0xff3a424c));
        LinearLayout.LayoutParams place = new LinearLayout.LayoutParams(style.dp(width), style.dp(36));
        place.setMargins(0, 0, style.dp(5), 0);
        button.setLayoutParams(place);
        if (!repeat) return;
        button.setOnLongClickListener(v -> {
            handler.post(new Runnable() {
                @Override public void run() {
                    if (!button.isPressed() || isDestroyed()) return;
                    if (!busy) action.onClick(button);
                    handler.postDelayed(this, 60);
                }
            });
            return true;
        });
    }

    private void main(CarEditor.Row row) {
        if ((row.can & CarEditor.TYPE) != 0) type(row);
        else if ((row.can & CarEditor.PRESS) != 0) work(() -> CarEditor.nativePress(row.id), "");
        else if ((row.can & CarEditor.OPEN) != 0) pick(row.id);
        else if ((row.can & CarEditor.STEP) != 0) work(() -> CarEditor.nativeStep(row.id, 1), "");
    }

    private void type(CarEditor.Row row) {
        EditText input = new EditText(this);
        input.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_CAP_WORDS);
        input.setFilters(new InputFilter[]{new InputFilter.LengthFilter(24)});
        input.setSingleLine();
        input.setHint(row.name);
        input.setImeOptions(EditorInfo.IME_ACTION_DONE | EditorInfo.IME_FLAG_NO_EXTRACT_UI);
        AlertDialog dialog = new AlertDialog.Builder(this).setTitle(row.name).setView(input)
                .setPositiveButton(style.label("Aceptar", "OK"), (d, w) -> {
                    byte[] text = CarEditor.bytes(input.getText().toString());
                    work(() -> CarEditor.nativeType(row.id, text), "");
                }).setNegativeButton(style.label("Cancelar", "Cancel"), null).show();
        input.setOnEditorActionListener((v, action, event) -> dialog.getButton(AlertDialog.BUTTON_POSITIVE).performClick());
        input.requestFocus();
    }

    private void pick(int row) {
        if (busy) return;
        picking = row;
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        // A script has no type of its own.
        intent.setType(tracks && row == CarEditor.OBJECT ? "*/*" : tracks || section == DATA ? "image/*" : section == WEAPONS ? "*/*" : "audio/*");
        // A model can have its images apart.
        intent.putExtra(Intent.EXTRA_ALLOW_MULTIPLE, tracks && row == CarEditor.OBJECT);
        startActivityForResult(intent, PICK_FILE);
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        List<Uri> files = request == PICK_FILE && result == RESULT_OK ? ModsActivity.chosen(data) : Collections.emptyList();
        if (files.isEmpty()) return;
        work(() -> {
            File file = ModsActivity.copyModel(this, files);
            return file == null ? CarEditor.bytes(style.label("No se puede leer el archivo.", "The file can't be read."))
                    : CarEditor.nativeFile(picking, CarEditor.bytes(file.getAbsolutePath()));
        }, "");
    }

    private void silence() {
        if (track != null) track.release();
        track = null;
    }

    private void listen(int row) {
        short[] sound = busy ? null : CarEditor.nativeSound(row);
        silence();
        if (sound == null || sound.length < 2) return;
        track = new AudioTrack.Builder()
                .setAudioAttributes(new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_GAME).build())
                .setAudioFormat(new AudioFormat.Builder().setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                        .setSampleRate(sound[0]).setChannelMask(AudioFormat.CHANNEL_OUT_MONO).build())
                .setBufferSizeInBytes((sound.length - 1) * 2).setTransferMode(AudioTrack.MODE_STATIC).build();
        track.write(sound, 1, sound.length - 1);
        track.play();
    }

    /** The car, or the track. One finger turns it, or paints the ground. Two bring it closer, move the track and turn it. */
    private final class CarView extends View {
        private final Paint smooth = new Paint(Paint.FILTER_BITMAP_FLAG);
        private final ScaleGestureDetector pinch;
        private Bitmap picture;
        private int[] pixels;
        private float x, y, angle, apart;
        private boolean waiting, painting, several, known; // A finger isn't painting until it moves: another one can be coming
        private final float slop = style.dp(6);

        CarView() {
            super(CarActivity.this);
            pinch = new ScaleGestureDetector(CarActivity.this, new ScaleGestureDetector.SimpleOnScaleGestureListener() {
                @Override
                public boolean onScale(ScaleGestureDetector detector) {
                    if (!busy) CarEditor.nativeZoom(detector.getScaleFactor());
                    invalidate();
                    return true;
                }
            });
        }

        @Override
        protected void onDraw(Canvas canvas) {
            // It's drawn by the processor, with half of the pixels of the screen at most.
            float part = Math.min(1f, 640f / Math.max(1, getWidth()));
            int width = Math.max(1, Math.round(getWidth() * part)), height = Math.max(1, Math.round(getHeight() * part));
            if (picture == null || picture.getWidth() != width || picture.getHeight() != height) {
                if (busy && picture == null) return;
                picture = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888);
                pixels = new int[width * height];
            }
            if (!busy) { // While it's changing, the last picture stays
                CarEditor.nativeDraw(pixels, width, height, section);
                picture.setPixels(pixels, 0, width, 0, 0, width, height);
            }
            canvas.drawBitmap(picture, null, new Rect(0, 0, getWidth(), getHeight()), smooth);
        }

        private boolean paint(float px, float py, int moment) {
            if (busy) return false;
            boolean done = CarEditor.nativePaint(px / getWidth(), py / getHeight(), (float) getWidth() / getHeight(), section, moment);
            invalidate();
            return done;
        }

        private void leave() {
            if (painting) {
                paint(x, y, 2);
                refresh();
            }
            painting = waiting = false;
        }

        private boolean touchTrack(MotionEvent event) {
            int action = event.getActionMasked();
            if (event.getPointerCount() > 1) {
                leave();
                float cx = (event.getX(0) + event.getX(1)) / 2, cy = (event.getY(0) + event.getY(1)) / 2;
                float dx = event.getX(1) - event.getX(0), dy = event.getY(1) - event.getY(0);
                float now = (float) Math.toDegrees(Math.atan2(dy, dx)), far = Math.max(style.dp(30), (float) Math.hypot(dx, dy));
                if (known && action == MotionEvent.ACTION_MOVE && !busy) {
                    CarEditor.nativeZoom(far / apart);
                    CarEditor.nativePan((cx - x) / getWidth(), (cy - y) / getHeight());
                    float turned = now - angle;
                    if (Math.abs(turned) < 40) CarEditor.nativeTurn(-turned / 220f, 0);
                    invalidate();
                }
                several = true; // Until all of them leave
                known = action != MotionEvent.ACTION_POINTER_UP; // The fingers that are left could be others
                x = cx;
                y = cy;
                angle = now;
                apart = far;
                return true;
            }
            float px = event.getX(), py = event.getY();
            if (action == MotionEvent.ACTION_DOWN) {
                several = known = false;
                waiting = true;
                x = px;
                y = py;
                return true;
            }
            if (several) return true;
            if (waiting && (action == MotionEvent.ACTION_UP || Math.hypot(px - x, py - y) > slop)) {
                waiting = false;
                painting = paint(x, y, 0);
            }
            if (waiting) return true;
            if (action == MotionEvent.ACTION_MOVE) {
                if (painting) paint(px, py, 1);
                else if (!busy) CarEditor.nativeTurn((px - x) / getWidth(), (py - y) / getHeight());
                invalidate();
            }
            x = px;
            y = py;
            if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL) leave();
            return true;
        }

        @Override
        public boolean onTouchEvent(MotionEvent event) {
            if (tracks) return touchTrack(event);
            pinch.onTouchEvent(event);
            if (event.getActionMasked() == MotionEvent.ACTION_MOVE && event.getPointerCount() == 1 && !pinch.isInProgress() && !busy) {
                CarEditor.nativeTurn((event.getX() - x) / getWidth(), (event.getY() - y) / getHeight());
                invalidate();
            }
            // When a finger leaves, the other one goes on from where it is.
            int index = event.getActionMasked() == MotionEvent.ACTION_POINTER_UP && event.getActionIndex() == 0 ? 1 : 0;
            x = event.getX(index);
            y = event.getY(index);
            return true;
        }
    }
}
