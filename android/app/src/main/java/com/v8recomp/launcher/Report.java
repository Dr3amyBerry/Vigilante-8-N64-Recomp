package com.v8recomp.launcher;

import android.app.ActivityManager;
import android.app.ApplicationExitInfo;
import android.content.Context;
import android.content.SharedPreferences;
import android.content.pm.FeatureInfo;
import android.content.pm.PackageManager;
import android.os.Build;
import android.util.DisplayMetrics;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.io.PrintWriter;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;
import java.text.SimpleDateFormat;
import java.util.Arrays;
import java.util.Collections;
import java.util.Date;
import java.util.List;
import java.util.Locale;

/**
 * What to know about a failure in a phone that isn't here: the device, how the application ended and what the game said.
 * Nothing leaves the phone until the user shares it. android_main.cpp writes the files of the game.
 */
final class Report {
    private static final String SEEN = "report_seen", PROBLEM = "problem.txt", LAST = "problem_last.txt", LAUNCHER = "launcher_crash";
    private static final int MOST_LOG = 24 * 1024;

    private Report() {}

    private static File folder(Context context) {
        return new File(context.getFilesDir(), "v8_userdata");
    }

    static void writeCrash(Context context, String process, Thread thread, Throwable error) {
        folder(context).mkdirs();
        try (PrintWriter out = new PrintWriter(new FileOutputStream(new File(folder(context), PROBLEM)))) {
            out.println("[JAVA] " + process + ", thread " + thread.getName());
            error.printStackTrace(out);
        } catch (IOException | RuntimeException ignored) {
            // There's nothing else to do: it's already closing.
        }
        if (process.equals(context.getPackageName())) {
            try {
                new File(folder(context), LAUNCHER).createNewFile();
            } catch (IOException ignored) {
            }
        }
    }

    /** Whether it was the launcher what failed. Only once: the next time it's tried again. */
    static boolean launcherFailed(Context context) {
        return new File(folder(context), LAUNCHER).delete();
    }

    /** Explains the last failure, once, or null if everything went well. */
    static String pending(Context context, boolean spanish) {
        File problem = new File(folder(context), PROBLEM);
        SharedPreferences prefs = context.getSharedPreferences("v8_report", Context.MODE_PRIVATE);
        long seen = prefs.getLong(SEEN, 0), newest = seen;
        int reason = 0;
        if (Build.VERSION.SDK_INT >= 30) {
            for (ApplicationExitInfo info : exits(context)) {
                newest = Math.max(newest, info.getTimestamp());
                if (info.getTimestamp() > seen && seen != 0 && reason == 0 && failed(info)) reason = info.getReason();
            }
        }
        prefs.edit().putLong(SEEN, Math.max(newest, 1)).apply();
        if (problem.isFile()) {
            String text = read(problem, 4096);
            problem.renameTo(new File(folder(context), LAST));
            if (text.contains("encountered on startup")) {
                return spanish ? "El juego no puede arrancar: la gráfica de este teléfono, o su controlador, no tiene algo que necesita."
                        : "The game can't start: the graphics of this phone, or their driver, don't have something that it needs.";
            }
            if (text.contains("ROM")) {
                return spanish ? "El juego no ha podido abrir la ROM. Prueba a elegirla otra vez en General." : "The game couldn't open the ROM. Try to choose it again in General.";
            }
            return spanish ? "La última vez se cerró por un fallo." : "Last time it closed because of a failure.";
        }
        if (reason == 0) return null;
        if (Build.VERSION.SDK_INT >= 30 && reason == ApplicationExitInfo.REASON_LOW_MEMORY) {
            return spanish ? "El teléfono cerró el juego porque se quedó sin memoria. Cierra otras aplicaciones." : "The phone closed the game because it ran out of memory. Close other applications.";
        }
        return spanish ? "La última vez se cerró por un fallo." : "Last time it closed because of a failure.";
    }

    private static List<ApplicationExitInfo> exits(Context context) {
        if (Build.VERSION.SDK_INT < 30) return Collections.emptyList();
        try {
            return context.getSystemService(ActivityManager.class).getHistoricalProcessExitReasons(null, 0, 8);
        } catch (RuntimeException error) {
            return Collections.emptyList();
        }
    }

    private static boolean failed(ApplicationExitInfo info) {
        if (Build.VERSION.SDK_INT < 30) return false;
        switch (info.getReason()) {
            case ApplicationExitInfo.REASON_CRASH:
            case ApplicationExitInfo.REASON_CRASH_NATIVE:
            case ApplicationExitInfo.REASON_ANR:
            case ApplicationExitInfo.REASON_INITIALIZATION_FAILURE:
                return true;
            case ApplicationExitInfo.REASON_LOW_MEMORY: // Only what was being used
                return info.getImportance() <= ActivityManager.RunningAppProcessInfo.IMPORTANCE_FOREGROUND_SERVICE;
            default:
                return false;
        }
    }

    private static String reason(int reason) {
        String[] names = {"unknown", "closed by itself", "signal", "low memory", "crash", "native crash", "not responding", "couldn't start",
                "permission change", "too many resources", "closed by the user", "user stopped", "dependency", "other", "frozen", "package state", "update"};
        return reason >= 0 && reason < names.length ? names[reason] : String.valueOf(reason);
    }

    static String text(Context context) {
        StringBuilder out = new StringBuilder("VIGILANTE 8 RECOMP\n");
        SimpleDateFormat date = new SimpleDateFormat("yyyy-MM-dd HH:mm:ss", Locale.US);
        PackageManager packages = context.getPackageManager();
        try {
            out.append("Installed: ").append(date.format(new Date(packages.getPackageInfo(context.getPackageName(), 0).lastUpdateTime))).append('\n');
        } catch (PackageManager.NameNotFoundException ignored) {
        }
        out.append("Phone: ").append(Build.MANUFACTURER).append(' ').append(Build.MODEL).append(" (").append(Build.HARDWARE);
        if (Build.VERSION.SDK_INT >= 31) out.append(", ").append(Build.SOC_MANUFACTURER).append(' ').append(Build.SOC_MODEL);
        out.append(")\nAndroid ").append(Build.VERSION.RELEASE).append(", API ").append(Build.VERSION.SDK_INT).append(", ")
                .append(Arrays.toString(Build.SUPPORTED_ABIS)).append(", ").append(Build.DISPLAY).append('\n');
        ActivityManager.MemoryInfo memory = new ActivityManager.MemoryInfo();
        context.getSystemService(ActivityManager.class).getMemoryInfo(memory);
        out.append("Memory: ").append(memory.totalMem >> 20).append(" MB, free ").append(memory.availMem >> 20).append(" MB\n");
        DisplayMetrics screen = context.getResources().getDisplayMetrics();
        out.append("Screen: ").append(screen.widthPixels).append(" x ").append(screen.heightPixels).append(", ").append(screen.densityDpi).append(" dpi\nVulkan:");
        for (FeatureInfo feature : packages.getSystemAvailableFeatures()) {
            if (feature.name != null && feature.name.startsWith("android.hardware.vulkan.")) {
                out.append(' ').append(feature.name.substring(24)).append(" 0x").append(Integer.toHexString(feature.version));
            }
        }
        LauncherPrefs prefs = new LauncherPrefs(context);
        out.append("\nSettings: resolution ").append(prefs.getDetail()).append(prefs.isWidescreen() ? ", full screen" : ", 4:3")
                .append(prefs.isClassic() ? ", classic FPS" : ", 60 FPS").append("\nROM: ")
                .append(Game.FIRST.rom(context).isFile() ? "yes" : "no").append(", 2nd Offense: ").append(Game.SECOND.rom(context).isFile() ? "yes" : "no")
                .append(", cars: ").append(count(context, "cars")).append(", tracks: ").append(count(context, "tracks")).append('\n');

        File problem = new File(folder(context), PROBLEM), last = new File(folder(context), LAST);
        for (File file : new File[]{problem, last}) {
            if (!file.isFile()) continue;
            out.append("\n--- Problem, ").append(date.format(new Date(file.lastModified()))).append(" ---\n").append(read(file, 6000));
            break;
        }
        if (Build.VERSION.SDK_INT >= 30) {
            out.append("\n--- How it ended ---\n");
            boolean traced = false;
            for (ApplicationExitInfo info : exits(context)) {
                String process = info.getProcessName();
                out.append(date.format(new Date(info.getTimestamp()))).append("  ").append(process.substring(process.lastIndexOf('.') + 1)).append(": ")
                        .append(reason(info.getReason())).append(' ').append(info.getStatus()).append(", ").append(info.getPss() >> 10).append(" MB");
                if (info.getDescription() != null) out.append(", ").append(info.getDescription());
                out.append('\n');
                if (!traced && info.getReason() == ApplicationExitInfo.REASON_ANR) {
                    traced = true;
                    out.append(trace(info));
                }
            }
        }
        for (String name : new String[]{"log.txt", "log_before.txt"}) {
            File file = new File(folder(context), name);
            if (!file.isFile()) continue;
            int most = name.equals("log.txt") ? MOST_LOG : MOST_LOG / 3;
            out.append("\n--- ").append(name).append(", ").append(date.format(new Date(file.lastModified()))).append(" ---\n").append(read(file, most));
        }
        // The addresses of the local network aren't needed.
        return out.toString().replaceAll("\\b\\d{1,3}\\.\\d{1,3}\\.\\d{1,3}\\.\\d{1,3}\\b", "x.x.x.x");
    }

    private static int count(Context context, String kind) {
        File folder = context.getExternalFilesDir(kind);
        String[] names = folder == null ? null : folder.list();
        return names == null ? 0 : names.length;
    }

    /** The main thread of a process that didn't respond. */
    private static String trace(ApplicationExitInfo info) {
        StringBuilder out = new StringBuilder();
        if (Build.VERSION.SDK_INT < 30) return "";
        try (InputStream input = info.getTraceInputStream()) {
            if (input == null) return "";
            BufferedReader reader = new BufferedReader(new InputStreamReader(input, StandardCharsets.UTF_8));
            int lines = 0;
            for (String line = reader.readLine(); line != null && lines < 40; line = reader.readLine()) {
                if (lines == 0 && !line.startsWith("\"main\"")) continue;
                if (lines > 0 && line.isEmpty()) break;
                out.append("    ").append(line).append('\n');
                lines++;
            }
        } catch (IOException | RuntimeException ignored) {
        }
        return out.toString();
    }

    /** The start of a file, which has the device, and its end, which has the failure. */
    private static String read(File file, int most) {
        try (RandomAccessFile input = new RandomAccessFile(file, "r")) {
            long size = input.length();
            if (size <= most) {
                byte[] all = new byte[(int) size];
                input.readFully(all);
                return new String(all, StandardCharsets.UTF_8);
            }
            byte[] first = new byte[most / 4], last = new byte[most - most / 4];
            input.readFully(first);
            input.seek(size - last.length);
            input.readFully(last);
            return new String(first, StandardCharsets.UTF_8) + "\n[...]\n" + new String(last, StandardCharsets.UTF_8);
        } catch (IOException error) {
            return error + "\n";
        }
    }
}
