package com.pocketdaw.app;

import android.app.ActivityManager;
import android.content.ComponentCallbacks2;
import android.content.Context;
import android.content.res.Configuration;
import android.content.Intent;
import android.net.Uri;
import android.os.Build;
import android.os.PowerManager;
import android.provider.Settings;

/** 기기 상태와 시스템 설정 (네이티브 src/ui/SystemInfo.cpp가 JNI로 부른다).
    - 배터리 최적화 제외 요청 (백그라운드에서 내보내기·렌더가 끊기지 않게)
    - 발열 상태, 남은 메모리, 칩 이름 (기기 부하 표시) */
public final class PocketSystem
{
    public static boolean isIgnoringBatteryOptimizations (Context context)
    {
        if (Build.VERSION.SDK_INT < 23)
            return true;
        PowerManager pm = (PowerManager) context.getSystemService (Context.POWER_SERVICE);
        return pm != null && pm.isIgnoringBatteryOptimizations (context.getPackageName());
    }

    /** 시스템의 "배터리 사용량 최적화 중지" 확인 창을 띄운다. */
    public static void requestIgnoreBatteryOptimizations (Context context)
    {
        try
        {
            Intent intent = new Intent (Settings.ACTION_REQUEST_IGNORE_BATTERY_OPTIMIZATIONS, Uri.parse ("package:" + context.getPackageName()));
            intent.addFlags (Intent.FLAG_ACTIVITY_NEW_TASK);
            context.startActivity (intent);
        }
        catch (Exception e)
        {
            openAppSettings (context);
        }
    }

    /** 앱 정보 화면 (삼성: 배터리 → 제한 없음, '절전 앱'에서 빼기). */
    public static void openAppSettings (Context context)
    {
        Intent intent = new Intent (Settings.ACTION_APPLICATION_DETAILS_SETTINGS, Uri.parse ("package:" + context.getPackageName()));
        intent.addFlags (Intent.FLAG_ACTIVITY_NEW_TASK);
        context.startActivity (intent);
    }

    /** 0 없음 · 1 가벼움 · 2 보통 · 3 심함 · 4 매우 심함 · 5 비상 · 6 꺼짐 직전 (안드로이드 10 미만은 -1). */
    public static int thermalStatus (Context context)
    {
        if (Build.VERSION.SDK_INT < 29)
            return -1;
        PowerManager pm = (PowerManager) context.getSystemService (Context.POWER_SERVICE);
        return pm != null ? pm.getCurrentThermalStatus() : -1;
    }

    /** 쓸 수 있는 메모리 (MB). 시스템이 메모리가 모자라다고 보면 음수. */
    public static long availableMemoryMB (Context context)
    {
        ActivityManager am = (ActivityManager) context.getSystemService (Context.ACTIVITY_SERVICE);
        if (am == null)
            return 0;
        ActivityManager.MemoryInfo info = new ActivityManager.MemoryInfo();
        am.getMemoryInfo (info);
        long mb = info.availMem / (1024 * 1024);
        return info.lowMemory ? -mb : mb;
    }

    /** "MediaTek MT6989" · "Qualcomm SM8750" 처럼 (안드로이드 12+), 아니면 하드웨어 이름. 제조사도 붙인다. */
    public static String chipName()
    {
        String soc = "";
        if (Build.VERSION.SDK_INT >= 31)
            soc = (Build.SOC_MANUFACTURER + " " + Build.SOC_MODEL).trim();
        if (soc.isEmpty() || soc.equalsIgnoreCase ("unknown unknown"))
            soc = Build.HARDWARE;
        return Build.MANUFACTURER + "|" + Build.MODEL + "|" + soc;
    }

    // 메모리: 시스템이 "앱 메모리를 줄여 달라"(onTrimMemory) 고 하면 가장 큰 수준을 모아 두고 네이티브가 가져간다
    private static volatile int trimLevel = 0;
    private static boolean watching = false;

    public static synchronized void watchMemory (Context context)
    {
        if (watching)
            return;
        watching = true;
        context.getApplicationContext().registerComponentCallbacks (new ComponentCallbacks2()
        {
            @Override public void onTrimMemory (int level) { trimLevel = Math.max (trimLevel, level); }
            @Override public void onLowMemory() { trimLevel = Math.max (trimLevel, ComponentCallbacks2.TRIM_MEMORY_COMPLETE); }
            @Override public void onConfigurationChanged (Configuration c) {}
        });
    }

    /** 모아 둔 수준 (0 없음, 5 이상 실행 중인데 모자람, 20 화면 뒤로, 40 이상 곧 정리될 수 있음) 을 가져가고 비운다. */
    public static int takeTrimLevel()
    {
        int l = trimLevel;
        trimLevel = 0;
        return l;
    }

    /** 기기 전체 메모리 (MB). */
    public static long totalMemoryMB (Context context)
    {
        ActivityManager am = (ActivityManager) context.getSystemService (Context.ACTIVITY_SERVICE);
        if (am == null)
            return 0;
        ActivityManager.MemoryInfo info = new ActivityManager.MemoryInfo();
        am.getMemoryInfo (info);
        return info.totalMem / (1024 * 1024);
    }

    /** 다른 앱(브라우저 다운로드 · 파일 앱)에서 'Pulse로 열기' · '공유' 로 넘어온 파일 주소들을 꺼낸다.
        한 번 꺼낸 인텐트는 표시해 두어 다시 꺼내지 않는다. 없으면 빈 배열. */
    @SuppressWarnings ("deprecation")
    public static String[] takeSharedUris (android.app.Activity activity)
    {
        if (activity == null)
            return new String[0];
        Intent intent = activity.getIntent();
        if (intent == null)
            return new String[0];
        String action = intent.getAction();
        java.util.ArrayList<String> out = new java.util.ArrayList<>();
        try
        {
            if (Intent.ACTION_VIEW.equals (action) && intent.getData() != null)
                out.add (labelled (activity, intent.getData(), intent.getType()));
            else if (Intent.ACTION_SEND.equals (action))
            {
                Object u = intent.getParcelableExtra (Intent.EXTRA_STREAM);
                if (u instanceof Uri)
                    out.add (labelled (activity, (Uri) u, intent.getType()));
            }
            else if (Intent.ACTION_SEND_MULTIPLE.equals (action))
            {
                java.util.ArrayList<?> list = intent.getParcelableArrayListExtra (Intent.EXTRA_STREAM);
                if (list != null)
                    for (Object u : list)
                        if (u instanceof Uri)
                            out.add (labelled (activity, (Uri) u, intent.getType()));
            }
        }
        catch (Exception ignored) {}
        if (Intent.ACTION_VIEW.equals (action) || Intent.ACTION_SEND.equals (action) || Intent.ACTION_SEND_MULTIPLE.equals (action))
            intent.setAction ("com.pocketdaw.app.HANDLED");
        return out.toArray (new String[0]);
    }

    /** 소리 파일이면 앞에 "sound:" 를 붙인다 (받는 쪽: SystemInfo.h 의 sharedSoundPrefix). */
    private static String labelled (Context context, Uri uri, String type)
    {
        try
        {
            final String own = "content".equals (uri.getScheme()) ? context.getContentResolver().getType (uri) : null;
            if (own != null)
                type = own;
        }
        catch (Exception ignored) {}
        return (type != null && type.startsWith ("audio/") ? "sound:" : "") + uri;
    }

    /** 시험: 다른 앱이 이 주소로 앱을 부른 것처럼. (시스템을 거치는 길은 tools/robo/return-from-browser.json 이 본다) */
    public static void pretendShared (android.app.Activity activity, String address)
    {
        if (activity != null)
            activity.setIntent (new Intent (Intent.ACTION_VIEW, Uri.parse (address)));
    }

    /** 시험: 파일 고르기 화면을 앱 위에 띄운다 / 닫는다 (브라우저에 다녀오거나 파일을 고를 때처럼 앱이 뒤로 갔다 온다). */
    public static boolean coverForTest (android.app.Activity activity, boolean cover)
    {
        if (activity == null)
            return false;
        try
        {
            final int code = 47111;
            if (cover)
                activity.startActivityForResult (new Intent (Intent.ACTION_OPEN_DOCUMENT).addCategory (Intent.CATEGORY_OPENABLE).setType ("*/*"), code);
            else
                activity.finishActivity (code);
            return true;
        }
        catch (Exception e) { return false; }
    }

    /** content:// 주소의 파일을 destDir 안으로 복사하고 만든 파일 경로를 돌려준다 (실패하면 null).
        이름은 제공자가 알려 주는 표시 이름. 문서 API 로 못 여는 주소(미디어 저장소 · 파일 앱의 FileProvider)도 연다. */
    public static String copyContentUri (Context context, String uriString, String destDir)
    {
        try
        {
            Uri uri = Uri.parse (uriString);
            android.content.ContentResolver cr = context.getContentResolver();
            String name = null;
            try (android.database.Cursor c = cr.query (uri, new String[] { android.provider.OpenableColumns.DISPLAY_NAME }, null, null, null))
            {
                if (c != null && c.moveToFirst())
                    name = c.getString (0);
            }
            catch (Exception ignored) {}
            if (name == null || name.isEmpty())
                name = uri.getLastPathSegment() != null ? uri.getLastPathSegment() : "shared-file";
            name = name.replace ('/', '_');
            java.io.File out = new java.io.File (destDir, name);
            try (java.io.InputStream in = cr.openInputStream (uri);
                 java.io.OutputStream os = new java.io.FileOutputStream (out))
            {
                if (in == null)
                    return null;
                byte[] buf = new byte[1 << 16];
                int n;
                while ((n = in.read (buf)) > 0)
                    os.write (buf, 0, n);
            }
            return out.length() > 0 ? out.getAbsolutePath() : null;
        }
        catch (Exception e)
        {
            return null;
        }
    }
}
