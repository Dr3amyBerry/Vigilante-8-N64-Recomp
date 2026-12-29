package com.v8recomp.launcher;

import android.app.Application;

/** Leaves a note of what closes any of the processes of the application. */
public final class App extends Application {
    @Override
    public void onCreate() {
        super.onCreate();
        Thread.UncaughtExceptionHandler system = Thread.getDefaultUncaughtExceptionHandler();
        Thread.setDefaultUncaughtExceptionHandler((thread, error) -> {
            Report.writeCrash(this, getProcessName(this), thread, error);
            if (system != null) system.uncaughtException(thread, error);
        });
    }

    static String getProcessName(android.content.Context context) {
        if (android.os.Build.VERSION.SDK_INT >= 28) return Application.getProcessName();
        return context == null ? "" : context.getPackageName();
    }
}
