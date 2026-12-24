package com.pocketdaw.app;

import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageInstaller;
import android.net.Uri;
import android.os.Build;
import android.provider.Settings;

import java.io.File;
import java.io.FileInputStream;
import java.io.InputStream;
import java.io.OutputStream;

/** 앱 자체 업데이트: 받은 APK를 PackageInstaller로 설치한다 (안드로이드가 확인 창을 한 번 띄운다).
    네이티브 쪽(src/ui/Updater.cpp)이 JNI로 부른다. */
public final class PocketUpdate
{
    /** 마지막 설치 결과 (네이티브가 읽는다). 비어 있으면 아직 없음. */
    public static volatile String lastStatus = "";

    /** 이 앱이 다른 앱 설치를 요청할 수 있는지 (설정의 '출처를 알 수 없는 앱' 허용). */
    public static boolean canInstall (Context context)
    {
        if (Build.VERSION.SDK_INT < 26)
            return true;
        return context.getPackageManager().canRequestPackageInstalls();
    }

    /** '출처를 알 수 없는 앱 설치' 설정 화면을 이 앱으로 연다. */
    public static void openInstallSettings (Context context)
    {
        Intent intent = new Intent (Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES, Uri.parse ("package:" + context.getPackageName()));
        intent.addFlags (Intent.FLAG_ACTIVITY_NEW_TASK);
        context.startActivity (intent);
    }

    /** 그 앱이 깔려 있나 (매니페스트의 queries 에 적은 것만 보인다) */
    public static boolean installed (Context context, String app)
    {
        try { return context.getPackageManager().getPackageInfo (app, 0) != null; }
        catch (android.content.pm.PackageManager.NameNotFoundException e) { return false; }
    }

    /** 그 앱을 연다 */
    public static boolean open (Context context, String app)
    {
        Intent intent = context.getPackageManager().getLaunchIntentForPackage (app);
        if (intent == null)
            return false;
        intent.addFlags (Intent.FLAG_ACTIVITY_NEW_TASK);
        context.startActivity (intent);
        return true;
    }

    /** APK 파일로 설치를 시작한다 (app: 그 APK 의 이름표). 성공하면 "" (확인 창은 곧 뜬다), 아니면 오류 문장. */
    public static String install (Context context, String apkPath, String app)
    {
        try
        {
            File apk = new File (apkPath);
            PackageInstaller installer = context.getPackageManager().getPackageInstaller();
            PackageInstaller.SessionParams params = new PackageInstaller.SessionParams (PackageInstaller.SessionParams.MODE_FULL_INSTALL);
            params.setAppPackageName (app);
            params.setSize (apk.length());
            int id = installer.createSession (params);

            try (PackageInstaller.Session session = installer.openSession (id))
            {
                try (InputStream in = new FileInputStream (apk);
                     OutputStream out = session.openWrite ("pocketdaw.apk", 0, apk.length()))
                {
                    byte[] buffer = new byte[1 << 16];
                    int n;
                    while ((n = in.read (buffer)) > 0)
                        out.write (buffer, 0, n);
                    session.fsync (out);
                }

                Intent result = new Intent (context, Receiver.class);
                int flags = PendingIntent.FLAG_UPDATE_CURRENT;
                if (Build.VERSION.SDK_INT >= 31)
                    flags |= PendingIntent.FLAG_MUTABLE; // 설치 프로그램이 결과를 채워 넣는다
                PendingIntent pending = PendingIntent.getBroadcast (context, id, result, flags);
                lastStatus = "";
                session.commit (pending.getIntentSender());
            }
            return "";
        }
        catch (Exception e)
        {
            return e.toString();
        }
    }

    /** 설치 결과를 받는다. 사용자 확인이 필요하면 안드로이드의 확인 창을 띄운다. */
    public static final class Receiver extends BroadcastReceiver
    {
        @Override
        public void onReceive (Context context, Intent intent)
        {
            int status = intent.getIntExtra (PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE);

            if (status == PackageInstaller.STATUS_PENDING_USER_ACTION)
            {
                Intent confirm = intent.getParcelableExtra (Intent.EXTRA_INTENT);
                if (confirm != null)
                {
                    confirm.addFlags (Intent.FLAG_ACTIVITY_NEW_TASK);
                    context.startActivity (confirm);
                }
                lastStatus = "pending";
                return;
            }

            String message = intent.getStringExtra (PackageInstaller.EXTRA_STATUS_MESSAGE);
            lastStatus = status == PackageInstaller.STATUS_SUCCESS ? "ok" : ("error " + status + (message != null ? ": " + message : ""));
        }
    }
}
