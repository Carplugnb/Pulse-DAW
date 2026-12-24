package com.pocketdaw.app;

import android.content.Context;
import android.graphics.Bitmap;
import android.os.Build;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.IBinder;
import android.util.Log;
import android.view.PixelCopy;
import android.view.SurfaceControlViewHost;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.View;

import com.pocketdaw.winhost.HostCalls;

/**
 * Windows 플러그인의 화면: 따로 까는 앱이 그린 것을 이 앱의 자리에 띄운다 (안드로이드 11 이상의 SurfaceControlViewHost).
 * 손가락은 그 화면이 바로 받는다. src/bridge/WinScreen.cpp 가 이름으로 찾아 부르므로, 이 앱이 스스로 돌리는 판의 같은 이름 클래스
 * (android/java-windows) 와 함수 모양이 같아야 한다.
 */
public final class WinScreen
{
    private static final String TAG = "PulseWinScreen";
    private static HostedView view;

    private WinScreen() {}

    private static float[] doThis (String name, float... values)
    {
        return WinHost.call (HostCalls.SCREEN_DO, p -> { p.writeString (name); p.writeFloatArray (values); }, android.os.Parcel::createFloatArray, null);
    }

    /** X 서버는 그 앱이 플러그인을 띄울 때 스스로 켠다: 묶여 있으면 된다. */
    public static boolean start (Context context, int displayNumber, int width, int height)
    {
        return Build.VERSION.SDK_INT >= 30 && WinHost.connected();
    }
    public static boolean running() { return Build.VERSION.SDK_INT >= 30 && WinHost.connected(); }
    public static boolean hasVulkan() { final float[] r = doThis ("hasVulkan"); return r != null && r.length > 0 && r[0] > 0; }
    public static int displayNumber() { return -1; }
    public static String lastError() { return WinHost.lastError(); }
    public static void stop() {}

    /** 플러그인이 여는 인터넷 주소를 기기의 브라우저로. */
    public static boolean openLink (Context context, String address)
    {
        try
        {
            final android.content.Intent i = new android.content.Intent (android.content.Intent.ACTION_VIEW, android.net.Uri.parse (address));
            i.addFlags (android.content.Intent.FLAG_ACTIVITY_NEW_TASK);
            context.startActivity (i);
            return true;
        }
        catch (Exception e) { Log.w (TAG, "openLink", e); return false; }
    }

    public static int mappedWindowCount() { final float[] r = doThis ("windows"); return r != null && r.length > 0 ? (int) r[0] : 0; }

    public static View view (Context context)
    {
        if (Build.VERSION.SDK_INT < 30 || ! WinHost.connected())
            return null;
        if (view == null)
            view = new HostedView (context);
        return view;
    }

    public static void setContentRegion (View v, int w, int h) { doThis ("region", w, h); }
    public static void setView (View v, float zoom, float x, float y) { doThis ("setView", zoom, x, y); }
    public static float[] view (View v)
    {
        final float[] r = doThis ("view");
        return r != null && r.length >= 3 ? r : new float[] { 1, 0.5f, 0.5f };
    }
    public static void setMoveTool (View v, boolean on) { doThis ("moveTool", on ? 1 : 0); }
    public static void setActive (View v, boolean active) { doThis ("active", active ? 1 : 0); }
    public static int[] touchForTest (View v, float fx, float fy, float spread)
    {
        final float[] r = doThis ("touch", fx, fy, spread);
        if (r == null)
            return null;
        final int[] out = new int[r.length];
        for (int i = 0; i < r.length; ++i)
            out[i] = Math.round (r[i]);
        return out;
    }
    public static String describe (View v)
    {
        return "hosted " + v.getWidth() + "x" + v.getHeight() + (v.isShown() ? " shown" : " hidden") + (v instanceof HostedView && ((HostedView) v).open ? " open" : " closed")
             + ", " + mappedWindowCount() + " windows";
    }

    /** 지금 기기 화면에 떠 있는 그림 [w, h, RGBA ...], 아래에서 위로. 다른 앱이 그린 화면은 앱 창을 통째로 베껴야 보인다. */
    public static int[] capture (View v, int timeoutMs)
    {
        if (! (v instanceof HostedView) || ! v.isAttachedToWindow() || v.getWidth() <= 0 || v.getHeight() <= 0)
            return null;
        final int w = v.getWidth(), h = v.getHeight();
        final Bitmap bitmap = Bitmap.createBitmap (w, h, Bitmap.Config.ARGB_8888);
        final java.util.concurrent.CountDownLatch done = new java.util.concurrent.CountDownLatch (1);
        final int[] status = { -1 };
        final HandlerThread thread = new HandlerThread ("Pulse screen copy");
        thread.start();
        try
        {
            PixelCopy.request ((SurfaceView) v, bitmap, r -> { status[0] = r; done.countDown(); }, new Handler (thread.getLooper()));
            done.await (timeoutMs, java.util.concurrent.TimeUnit.MILLISECONDS);
        }
        catch (Exception e) { Log.w (TAG, "capture", e); }
        thread.quitSafely();
        if (status[0] != PixelCopy.SUCCESS)
            return null;
        final int[] out = new int[2 + w * h];
        out[0] = w; out[1] = h;
        final int[] row = new int[w];
        for (int i = 0; i < h; ++i)
        {
            bitmap.getPixels (row, 0, w, 0, i, w, 1);
            final int at = 2 + (h - 1 - i) * w;
            for (int j = 0; j < w; ++j)
                out[at + j] = (row[j] & 0xff00ff00) | ((row[j] & 0xff) << 16) | ((row[j] >> 16) & 0xff);
        }
        bitmap.recycle();
        return out;
    }

    /** 다른 앱의 화면을 담는 칸 */
    private static final class HostedView extends SurfaceView implements SurfaceHolder.Callback
    {
        boolean open = false;

        HostedView (Context context)
        {
            super (context);
            setZOrderMediaOverlay (true); // 앱 화면의 OpenGL 보다 위에
            getHolder().addCallback (this);
        }

        @Override public void surfaceCreated (SurfaceHolder holder) {}
        @Override public void surfaceDestroyed (SurfaceHolder holder) { open = false; }
        @Override public void surfaceChanged (SurfaceHolder holder, int format, int w, int h)
        {
            if (Build.VERSION.SDK_INT < 30)
                return;
            if (open)
            {
                WinHost.call (HostCalls.SCREEN_SIZE, p -> { p.writeInt (w); p.writeInt (h); }, null, null);
                return;
            }
            final IBinder token = getHostToken();
            final int display = getDisplay() != null ? getDisplay().getDisplayId() : 0;
            final SurfaceControlViewHost.SurfacePackage got = WinHost.call (HostCalls.SCREEN_OPEN,
                p -> { p.writeStrongBinder (token); p.writeInt (display); p.writeInt (w); p.writeInt (h); },
                p -> p.readInt() != 0 ? SurfaceControlViewHost.SurfacePackage.CREATOR.createFromParcel (p) : null, null);
            if (got == null)
                return;
            setChildSurfacePackage (got);
            open = true;
        }
    }
}
