package com.winlator;

import android.content.Context;
import android.content.pm.ApplicationInfo;

import com.winlator.contentdialog.DebugDialog;
import com.winlator.xserver.Window;

/** Pulse: Winlator 의 화면 액티비티 대신. X 서버가 쓰는 몇 가지만 (앱 정보 · 프레임 표시 끄기). */
public class XServerDisplayActivity {
    public int frameRatingWindowId = -1;
    private final Context context;

    public XServerDisplayActivity(Context context) {
        this.context = context;
    }

    public Context getContext() {
        return context;
    }

    public ApplicationInfo getApplicationInfo() {
        return context.getApplicationInfo();
    }

    public DebugDialog getDebugDialog() {
        return null;
    }

    public void changeFrameRatingVisibility(Window window, boolean visible) {}
}
