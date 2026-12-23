package com.pocketdaw.returntest;

import android.app.Activity;
import android.app.Instrumentation;
import android.app.UiAutomation;
import android.graphics.Bitmap;
import android.os.Bundle;
import android.os.ParcelFileDescriptor;
import android.os.SystemClock;
import android.util.Log;
import android.view.accessibility.AccessibilityNodeInfo;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.util.ArrayList;
import java.util.List;

/** 브라우저에서 Splice 로그인을 마치고 앱으로 돌아오는 길을 진짜 순서로 본다 (게임 루프 안에서는 시험 도구의 작업에 얹혀 켜져서 볼 수 없다).
    켜기 → 홈으로 나가기 → 브라우저가 부르듯 com.pocketdaw.app:/splice 열기 → 같은 앱이 그대로 앞으로 나오고, 모르는 연결이라 알려 준다.
    앱이 꺼진 사이에 돌아온 경우도 본다. AndroidX 없이 `am instrument -r` 의 약속만 따른다. */
public final class ReturnTest extends Instrumentation
{
    private static final String APP = "com.pocketdaw.app", TAG = "PulseReturn";
    private static final String BACK = APP + ":/splice?code=test&state=none"; // executeShellCommand 는 셸을 거치지 않아 & 를 그대로 둔다
    private static final String NOTICE = "이 앱에서 시작한 연결이 아니에요";

    private interface Check { void run() throws Exception; }

    private final List<String> names = new ArrayList<>();
    private final List<Check> checks = new ArrayList<>();
    private String activity = "", pid = "";
    private int failed = 0;

    @Override public void onCreate (Bundle arguments)
    {
        super.onCreate (arguments);
        start();
    }

    @Override public void onStart()
    {
        super.onStart();
        add ("appStarts", () ->
        {
            shell ("pm grant " + APP + " android.permission.RECORD_AUDIO");
            shell ("pm grant " + APP + " android.permission.POST_NOTIFICATIONS");
            activity = lastLine (shell ("cmd package resolve-activity --brief -c android.intent.category.LAUNCHER " + APP));
            expect (activity.startsWith (APP + "/"), "launcher activity: " + activity);
            shell ("am start -W -a android.intent.action.MAIN -c android.intent.category.LAUNCHER -n " + activity);
            SystemClock.sleep (15000);
            pid = shell ("pidof " + APP).trim();
            expect (! pid.isEmpty() && inFront(), "Pulse is running in front, pid " + pid);
            picture ("1-started");
        });
        add ("comesBackFromTheBrowser", () ->
        {
            shell ("input keyevent KEYCODE_HOME");
            SystemClock.sleep (2500);
            expect (! inFront(), "Pulse is behind the home screen");
            back();
            SystemClock.sleep (2500);
            picture ("2-back");
            final String now = shell ("pidof " + APP).trim();
            expect (inFront(), "Pulse is in front again");
            expect (now.equals (pid), "it is the same running app (pid " + pid + " -> " + now + ")");
            expect (activities() == 1, "there is one Pulse screen, not two (" + activities() + ")");
            Log.i (TAG, "notice in the accessibility tree: " + sees (NOTICE));
        });
        add ("comesBackAfterBeingClosed", () ->
        {
            shell ("am force-stop " + APP);
            SystemClock.sleep (1500);
            back();
            for (int i = 0; i < 12 && ! sees (NOTICE); ++i)
            {
                SystemClock.sleep (1000);
                if (i % 3 == 2)
                    picture ("3-cold-" + (i + 1) + "s");
            }
            picture ("3-cold");
            expect (inFront() && activities() == 1, "Pulse opens from the address alone (" + activities() + " screen)");
            Log.i (TAG, "notice in the accessibility tree: " + sees (NOTICE));
        });

        final long started = SystemClock.uptimeMillis();
        for (int i = 0; i < checks.size(); ++i)
            run (i);
        final Bundle result = new Bundle();
        final String time = "\nTime: " + (SystemClock.uptimeMillis() - started) / 1000.0 + "\n\n";
        result.putString (REPORT_KEY_STREAMRESULT, failed == 0 ? time + "OK (" + checks.size() + " tests)\n"
                                                               : time + "FAILURES!!!\nTests run: " + checks.size() + ",  Failures: " + failed + "\n");
        finish (Activity.RESULT_OK, result);
    }

    private void add (String name, Check c) { names.add (name); checks.add (c); }

    private void run (int i)
    {
        final Bundle b = new Bundle();
        b.putString (REPORT_KEY_IDENTIFIER, "AndroidJUnitRunner");
        b.putInt ("numtests", checks.size());
        b.putInt ("current", i + 1);
        b.putString ("class", getClass().getName());
        b.putString ("test", names.get (i));
        b.putString (REPORT_KEY_STREAMRESULT, i == 0 ? "\n" + getClass().getName() + ":" : "");
        sendStatus (1, b);
        final Bundle after = new Bundle (b);
        int code = 0;
        try
        {
            checks.get (i).run();
            after.putString (REPORT_KEY_STREAMRESULT, ".");
        }
        catch (Throwable t)
        {
            ++failed;
            code = -2;
            Log.e (TAG, "[FAIL] " + names.get (i), t);
            after.putString ("stack", Log.getStackTraceString (t));
            after.putString (REPORT_KEY_STREAMRESULT, "F");
            picture ("failed-" + names.get (i));
        }
        sendStatus (code, after);
    }

    private static void expect (boolean ok, String what)
    {
        Log.i (TAG, (ok ? "[ok]   " : "[FAIL] ") + what);
        if (! ok)
            throw new AssertionError (what);
    }

    /** 브라우저가 하듯 주소를 연다. */
    private void back() throws Exception
    {
        shell ("am start -W -a android.intent.action.VIEW -c android.intent.category.DEFAULT -c android.intent.category.BROWSABLE -d " + BACK);
    }

    private boolean inFront() throws Exception
    {
        for (String line : shell ("dumpsys activity activities").split ("\n"))
            if (line.contains ("ResumedActivity") && line.contains (APP + "/"))
                return true;
        return false;
    }

    /** 살아 있는 Pulse 화면(액티비티) 수. */
    private int activities() throws Exception
    {
        final java.util.Set<String> records = new java.util.HashSet<>();
        final java.util.regex.Matcher m = java.util.regex.Pattern.compile ("Hist +#\\d+: ActivityRecord\\{(\\w+) \\S+ " + java.util.regex.Pattern.quote (APP) + "/").matcher (shell ("dumpsys activity activities"));
        while (m.find())
            records.add (m.group (1));
        return records.size();
    }

    private boolean sees (String text)
    {
        return sees (getUiAutomation().getRootInActiveWindow(), text);
    }

    private static boolean sees (AccessibilityNodeInfo n, String text)
    {
        if (n == null)
            return false;
        if ((n.getText() != null && n.getText().toString().contains (text)) || (n.getContentDescription() != null && n.getContentDescription().toString().contains (text)))
            return true;
        for (int i = 0; i < n.getChildCount(); ++i)
            if (sees (n.getChild (i), text))
                return true;
        return false;
    }

    private void picture (String name)
    {
        try
        {
            final UiAutomation ui = getUiAutomation();
            final Bitmap b = ui.takeScreenshot();
            final File dir = new File (getContext().getExternalFilesDir (null), "return");
            dir.mkdirs();
            if (b != null)
                try (FileOutputStream out = new FileOutputStream (new File (dir, name + ".png")))
                {
                    b.compress (Bitmap.CompressFormat.PNG, 90, out);
                }
        }
        catch (Exception e) { Log.w (TAG, "picture " + name, e); }
    }

    private String shell (String command) throws Exception
    {
        final ParcelFileDescriptor fd = getUiAutomation().executeShellCommand (command);
        final ByteArrayOutputStream out = new ByteArrayOutputStream();
        try (FileInputStream in = new ParcelFileDescriptor.AutoCloseInputStream (fd))
        {
            final byte[] buffer = new byte[8192];
            for (int n; (n = in.read (buffer)) > 0;)
                out.write (buffer, 0, n);
        }
        final String text = out.toString ("UTF-8");
        if (! command.startsWith ("dumpsys"))
            Log.i (TAG, "$ " + command + "\n" + text.trim());
        return text;
    }

    private static String lastLine (String s)
    {
        final String[] lines = s.trim().split ("\n");
        return lines[lines.length - 1].trim();
    }
}
