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

    private static android.net.wifi.WifiManager.MulticastLock multicast;

    /** 휴대폰은 배터리를 아끼려고 Wi-Fi 의 멀티캐스트를 거른다. Ableton Link 는 그것으로 서로를 찾으므로, 켜 둔 동안만 받게 한다. */
    public static synchronized void holdMulticast (Context context, boolean hold)
    {
        try
        {
            if (multicast == null)
            {
                android.net.wifi.WifiManager wifi = (android.net.wifi.WifiManager) context.getApplicationContext().getSystemService (Context.WIFI_SERVICE);
                if (wifi == null)
                    return;
                multicast = wifi.createMulticastLock ("pulse-link");
                multicast.setReferenceCounted (false);
            }
            if (hold)
                multicast.acquire();
            else if (multicast.isHeld())
                multicast.release();
        }
        catch (RuntimeException ignored) { }
    }

    /** 화면 스레드가 지금 어디에 있는지 (기기 시험의 기록용, StallTrace.h): 안쪽부터 열네 자리 */
    public static String mainStack()
    {
        StringBuilder text = new StringBuilder();
        StackTraceElement[] frames = android.os.Looper.getMainLooper().getThread().getStackTrace();
        for (int i = 0; i < frames.length && i < 14; ++i)
            text.append (i > 0 ? " < " : "").append (frames[i].getClassName()).append ('.').append (frames[i].getMethodName());
        return text.toString();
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
    // ---- 완성한 곡을 휴대폰에 저장하고 다른 앱으로 보내기 ----
    /** 파일을 모두가 보는 폴더에 넣고 그 content:// 주소를 준다: 소리는 음악 폴더(Music/Pulse), 나머지는 다운로드(Download/Pulse).
        Android 10 부터 권한 없이 된다. 그 전이거나 실패하면 빈 글자 (부르는 쪽이 저장할 곳을 묻는다). 뒤의 스레드에서 불러도 된다. */
    public static String saveToShared (Context context, String path, String name, String mime)
    {
        if (Build.VERSION.SDK_INT < 29)
            return "";
        android.content.ContentResolver resolver = context.getContentResolver();
        // 시스템이 아는 이름을 쓴다 (다르면 ".wav.x" 처럼 확장자를 하나 더 붙인다)
        String known = android.webkit.MimeTypeMap.getSingleton().getMimeTypeFromExtension (name.substring (name.lastIndexOf ('.') + 1).toLowerCase (java.util.Locale.ROOT));
        if (known != null && known.startsWith ("audio/") == mime.startsWith ("audio/"))
            mime = known;
        boolean audio = mime.startsWith ("audio/");
        Uri collection = audio ? android.provider.MediaStore.Audio.Media.getContentUri (android.provider.MediaStore.VOLUME_EXTERNAL_PRIMARY)
                               : android.provider.MediaStore.Downloads.getContentUri (android.provider.MediaStore.VOLUME_EXTERNAL_PRIMARY);
        android.content.ContentValues values = new android.content.ContentValues();
        values.put (android.provider.MediaStore.MediaColumns.DISPLAY_NAME, name);
        values.put (android.provider.MediaStore.MediaColumns.MIME_TYPE, mime);
        values.put (android.provider.MediaStore.MediaColumns.RELATIVE_PATH, audio ? "Music/Pulse" : "Download/Pulse");
        values.put (android.provider.MediaStore.MediaColumns.IS_PENDING, 1);
        Uri uri = null;
        try
        {
            uri = resolver.insert (collection, values);
            if (uri == null)
                return "";
            try (java.io.InputStream in = new java.io.FileInputStream (path); java.io.OutputStream out = resolver.openOutputStream (uri))
            {
                byte[] buffer = new byte[1 << 17];
                for (int n; (n = in.read (buffer)) > 0;)
                    out.write (buffer, 0, n);
            }
            values.clear();
            values.put (android.provider.MediaStore.MediaColumns.IS_PENDING, 0);
            resolver.update (uri, values, null, null);
            return uri.toString();
        }
        catch (Exception e)
        {
            android.util.Log.w ("Pulse", "saveToShared", e);
            if (uri != null)
                resolver.delete (uri, null, null);
            return "";
        }
    }

    /** 시스템의 공유 창으로 보낸다 (카카오톡 · 드라이브 · 메일 …) */
    public static boolean share (android.app.Activity activity, String uri, String mime, String title)
    {
        try
        {
            Uri address = Uri.parse (uri);
            Intent send = new Intent (Intent.ACTION_SEND);
            send.setType (mime);
            send.putExtra (Intent.EXTRA_STREAM, address);
            send.putExtra (Intent.EXTRA_TITLE, title);
            send.setClipData (android.content.ClipData.newRawUri (title, address));
            send.addFlags (Intent.FLAG_GRANT_READ_URI_PERMISSION);
            activity.startActivity (Intent.createChooser (send, title));
            return true;
        }
        catch (Exception e)
        {
            android.util.Log.w ("Pulse", "share", e);
            return false;
        }
    }

    // ---- 소리 장치를 꽂거나 뺄 때 (오디오 인터페이스 · 헤드셋 …): 바뀐 횟수만 센다. C++ 가 1초마다 물어본다 ----
    private static volatile int audioDeviceChanges = 0;
    private static android.media.AudioDeviceCallback audioDeviceCallback = null;

    public static synchronized int audioDeviceChanges (Context context)
    {
        if (audioDeviceCallback == null)
        {
            android.media.AudioManager audio = (android.media.AudioManager) context.getApplicationContext().getSystemService (Context.AUDIO_SERVICE);
            if (audio != null)
            {
                audioDeviceCallback = new android.media.AudioDeviceCallback()
                {
                    @Override public void onAudioDevicesAdded (android.media.AudioDeviceInfo[] added) { ++audioDeviceChanges; }
                    @Override public void onAudioDevicesRemoved (android.media.AudioDeviceInfo[] removed) { ++audioDeviceChanges; }
                };
                audio.registerAudioDeviceCallback (audioDeviceCallback, new android.os.Handler (android.os.Looper.getMainLooper()));
            }
        }
        return audioDeviceChanges;
    }

    public static int takeTrimLevel()
    {
        int l = trimLevel;
        trimLevel = 0;
        return l;
    }

    /** 글자를 치는 키보드가 달려 있고 펼쳐져 있는지 */
    public static boolean hasKeyboard (Context context)
    {
        Configuration c = context.getResources().getConfiguration();
        return c.keyboard == Configuration.KEYBOARD_QWERTY && c.hardKeyboardHidden != Configuration.HARDKEYBOARDHIDDEN_YES;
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

    /** 이름만 보고: 소리 · 동영상 · MIDI · 다른 DAW 의 곡인지. 메신저나 파일 앱은 종류를 "application/octet-stream" 으로만 알려 주기도 한다. */
    private static final java.util.Set<String> songNames = new java.util.HashSet<> (java.util.Arrays.asList (
        "wav", "wave", "aif", "aiff", "flac", "ogg", "oga", "opus", "mp3", "m4a", "aac", "amr", "3ga", "3gp", "mp4", "m4v", "mov", "mkv", "webm",
        "mid", "midi", "smf", "dawproject", "mmp", "mmpz",
        "ust", "ustx", "vsqx", "vpr", "svp", "tssln", "ccs", "musicxml", "mxl"));

    private static boolean namedLikeSong (Context context, Uri uri)
    {
        String name = uri.getLastPathSegment();
        try (android.database.Cursor c = context.getContentResolver().query (uri, new String[] { android.provider.OpenableColumns.DISPLAY_NAME }, null, null, null))
        {
            if (c != null && c.moveToFirst() && c.getString (0) != null)
                name = c.getString (0);
        }
        catch (Exception ignored) {}
        final int dot = name != null ? name.lastIndexOf ('.') : -1;
        return dot >= 0 && songNames.contains (name.substring (dot + 1).toLowerCase (java.util.Locale.ROOT));
    }

    /** 소리 · 동영상 · 곡 파일이면 앞에 "sound:" 를 붙인다 (받는 쪽: SystemInfo.h 의 sharedSoundPrefix). */
    private static String labelled (Context context, Uri uri, String type)
    {
        try
        {
            final String own = "content".equals (uri.getScheme()) ? context.getContentResolver().getType (uri) : null;
            if (own != null)
                type = own;
        }
        catch (Exception ignored) {}
        final boolean song = (type != null && (type.startsWith ("audio/") || type.startsWith ("video/"))) || namedLikeSong (context, uri);
        return (song ? "sound:" : "") + uri;
    }

    /** 시험: 다른 앱이 이 주소로 앱을 부른 것처럼. */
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
