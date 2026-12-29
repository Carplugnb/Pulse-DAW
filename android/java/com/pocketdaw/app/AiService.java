package com.pocketdaw.app;

import android.Manifest;
import android.app.Activity;
import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.content.pm.ServiceInfo;
import android.os.Build;
import android.os.IBinder;
import android.os.PowerManager;

/** AI 와 이어 둔 채, 또는 AI 가 일하는 중이거나 로그인하러 다른 앱(Claude · 브라우저 …)으로 갔을 때 안드로이드가 Pulse 를 얼리지 않게 하는 서비스
    (네이티브 src/ai/AiService.cpp). 켜져 있는 동안 알림이 보이고, 거기서 끌 수 있다. */
public final class AiService extends Service
{
    private static final String CHANNEL = "ai", OFF = "com.pocketdaw.app.AI_OFF";
    private static final int NOTIFICATION = 41;
    private static volatile boolean offAsked = false;
    // 시작을 부탁하고 알림을 띄우기 전에 멈추라고 하면 시스템이 앱을 닫는다: 알림을 띄운 뒤에 스스로 멈춘다
    private static volatile boolean shown = false, stopWanted = false;
    private static volatile String title = "", offLabel = ""; // 알림에 적을 말
    private static PowerManager.WakeLock awake;

    /** 켰을 때 한 번: 알림 통로를 만들어 둔다. 안드로이드 13+ 는 이때 알림을 허락할지 묻는다 (거절해도 연결은 된다. 알림만 안 보인다) */
    public static boolean prepare (Activity activity)
    {
        openChannel (activity);
        if (Build.VERSION.SDK_INT >= 33 && activity.getApplicationInfo().targetSdkVersion >= 33
            && activity.checkSelfPermission (Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED)
            activity.requestPermissions (new String[] { Manifest.permission.POST_NOTIFICATIONS }, 0x4149);
        return true;
    }

    private static void openChannel (Context context)
    {
        NotificationManager manager = (NotificationManager) context.getSystemService (NOTIFICATION_SERVICE);
        if (manager.getNotificationChannel (CHANNEL) != null)
            return;
        NotificationChannel channel = new NotificationChannel (CHANNEL, "AI 와 만들기", NotificationManager.IMPORTANCE_LOW);
        channel.setShowBadge (false);
        manager.createNotificationChannel (channel);
    }

    /** 뒤에 오래 있던 앱은 서비스를 시작할 수 없다 (안드로이드 12+): 그때는 false. 이미 돌고 있으면 알림의 글만 바뀐다 */
    public static boolean start (Context context, String heading, String off)
    {
        title = heading;
        offLabel = off;
        stopWanted = false;
        try
        {
            context.startForegroundService (new Intent (context, AiService.class));
            return true;
        }
        catch (RuntimeException e)
        {
            android.util.Log.i ("Pulse", "AiService: " + e);
            return false;
        }
    }

    public static boolean stop (Context context)
    {
        letSleep (context);
        stopWanted = true;
        return shown && context.stopService (new Intent (context, AiService.class));
    }

    public static boolean takeOffAsked (Context context)
    {
        boolean asked = offAsked;
        offAsked = false;
        return asked;
    }

    /** 부른 일을 하는 동안만. 놓아 주는 것을 잊어도 5분이면 풀린다 */
    public static synchronized boolean holdAwake (Context context)
    {
        if (awake == null)
        {
            PowerManager power = (PowerManager) context.getApplicationContext().getSystemService (Context.POWER_SERVICE);
            awake = power.newWakeLock (PowerManager.PARTIAL_WAKE_LOCK, "pulse:ai");
            awake.setReferenceCounted (false);
        }
        awake.acquire (5 * 60 * 1000L);
        return true;
    }

    public static synchronized boolean letSleep (Context context)
    {
        if (awake != null && awake.isHeld())
            awake.release();
        return true;
    }

    @Override public int onStartCommand (Intent intent, int flags, int startId)
    {
        if (intent != null && OFF.equals (intent.getAction()))
        {
            offAsked = true;
            stopSelf();
            return START_NOT_STICKY;
        }
        openChannel (this);
        int same = PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE;
        Intent open = getPackageManager().getLaunchIntentForPackage (getPackageName());
        int icon = getResources().getIdentifier ("ic_pulse_status", "drawable", getPackageName());
        Notification.Builder n = new Notification.Builder (this, CHANNEL)
            .setSmallIcon (icon != 0 ? icon : android.R.drawable.stat_notify_sync)
            .setContentTitle (title)
            .setContentText ("누르면 Pulse 로 돌아가요")
            .setOngoing (true)
            .setShowWhen (false)
            .addAction (new Notification.Action.Builder (null, offLabel, PendingIntent.getService (this, 1, new Intent (this, AiService.class).setAction (OFF), same)).build());
        if (open != null)
            n.setContentIntent (PendingIntent.getActivity (this, 0, open, same));
        show (n.build());
        shown = true;
        if (stopWanted)
            stopSelf();
        return START_NOT_STICKY;
    }

    private void show (Notification n)
    {
        if (Build.VERSION.SDK_INT < 29)
        {
            startForeground (NOTIFICATION, n);
            return;
        }
        try
        {
            startForeground (NOTIFICATION, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_DATA_SYNC | ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK);
        }
        catch (RuntimeException e) // 데이터를 주고받는 데 쓸 수 있는 하루치 시간을 다 썼다 (안드로이드 15+)
        {
            android.util.Log.i ("Pulse", "AiService: " + e);
            startForeground (NOTIFICATION, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK);
        }
    }

    /** 안드로이드 15+: 정해진 시간을 다 썼다. 곧 그만두지 않으면 시스템이 앱을 닫는다 */
    @Override public void onTimeout (int startId, int type) { stopSelf(); }

    /** 최근 앱에서 밀어 지웠다 */
    @Override public void onTaskRemoved (Intent rootIntent) { stopSelf(); }

    @Override public void onDestroy()
    {
        shown = false;
        letSleep (this);
        super.onDestroy();
    }

    @Override public IBinder onBind (Intent intent) { return null; }
}
