package com.winlator.core;

import android.os.Handler;
import android.os.Looper;

/** Pulse: Winlator AppUtils 중 X 서버가 쓰는 것만. */
public final class AppUtils {
    private static final Handler handler = new Handler(Looper.getMainLooper());

    public static void runDelayed(Runnable r, long delayMillis) {
        handler.postDelayed(r, delayMillis);
    }
}
