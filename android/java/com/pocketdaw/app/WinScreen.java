package com.pocketdaw.app;

import android.content.Context;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.view.MotionEvent;
import android.view.View;

import com.winlator.XServerDisplayActivity;
import com.winlator.renderer.GLRenderer;
import com.winlator.renderer.ViewTransformation;
import com.winlator.widget.XServerView;
import com.winlator.xconnector.UnixSocketConfig;
import com.winlator.xenvironment.components.VortekRendererComponent;
import com.winlator.xenvironment.components.XServerComponent;
import com.winlator.xserver.Pointer;
import com.winlator.xserver.ScreenInfo;
import com.winlator.xserver.XServer;

/**
 * Wine 플러그인 화면을 앱 안에 띄우는 X 서버 (Winlator 의 X 서버 · Vortek, LGPL-2.1, third_party/winlator).
 *
 * Wine 은 winex11 로 이 X 서버에 창을 만들고, Direct3D(DXVK) → Vulkan 은 Vortek 을 거쳐 이 기기의 GPU 드라이버로 간다
 * (Adreno · Mali · Xclipse 상관없이 안드로이드 Vulkan 이면 된다). 소켓은 추상 이름이라 파일이 생기지 않는다.
 *
 * 메모리: 서버는 처음 플러그인 화면이 필요할 때 켜고, 화면(GL)은 플러그인 화면을 볼 때만 붙는다.
 * 창 그림은 창마다 한 장 (플러그인 창 크기) 뿐이고, 화면을 닫으면 Wine 이 창을 지워서 함께 사라진다.
 */
public final class WinScreen
{
    private static final String TAG = "PulseWinScreen";
    public static final String VORTEK_SOCKET = "@pulse.vortek";

    private static XServer xServer;
    private static XServerComponent xComponent;
    private static VortekRendererComponent vortek;
    private static XServerView view;
    private static String lastError = "";
    private static int display = -1;

    private WinScreen() {}

    /** X 서버(와 Vortek)를 켠다. 이미 켜져 있으면 그대로. 실패하면 false (lastError). */
    public static synchronized boolean start (Context context, int displayNumber, int width, int height)
    {
        if (xServer != null)
            return true;
        try
        {
            XServer server = new XServer (new XServerDisplayActivity (context.getApplicationContext()),
                                          new ScreenInfo (Math.max (ScreenInfo.MIN_WIDTH, width), Math.max (ScreenInfo.MIN_HEIGHT, height)));
            XServerComponent xc = new XServerComponent (server, UnixSocketConfig.createAbstract ("/tmp/.X11-unix/X" + displayNumber));
            xc.start();
            xServer = server;
            xComponent = xc;
            display = displayNumber;
        }
        catch (Throwable t)
        {
            lastError = "X: " + t;
            Log.w (TAG, "X server did not start", t);
            return false;
        }
        try
        {
            VortekRendererComponent v = new VortekRendererComponent (xServer, UnixSocketConfig.createAbstract (VORTEK_SOCKET.substring (1)),
                                                                     new VortekRendererComponent.Options());
            v.start();
            vortek = v;
        }
        catch (Throwable t)
        {
            // Vulkan 이 없는 기기: 창은 보이지만 GPU 로 그리는 플러그인은 비어 보인다 (앱은 알림을 띄운다)
            lastError = "Vortek: " + t;
            Log.w (TAG, "Vortek did not start", t);
        }
        return true;
    }

    public static synchronized boolean running() { return xServer != null; }
    public static synchronized boolean hasVulkan() { return vortek != null; }
    public static synchronized int displayNumber() { return display; }
    public static synchronized String lastError() { return lastError; }

    /** X 서버를 끈다 (Wine 프로세스가 모두 끝난 뒤). 다시 쓰면 start 부터. */
    public static synchronized void stop()
    {
        if (vortek != null) vortek.stop();
        if (xComponent != null) xComponent.stop();
        vortek = null;
        xComponent = null;
        xServer = null;
        view = null;
        display = -1;
    }

    /** 지금 X 서버에 보이는(매핑된) 창 수. 시험용. */
    public static synchronized int mappedWindowCount()
    {
        if (xServer == null)
            return 0;
        int n = 0;
        for (com.winlator.xserver.Window w : xServer.windowManager.rootWindow.getChildren())
            if (w.attributes.isMapped())
                ++n;
        return n;
    }

    /** 화면 하나 (모든 플러그인이 같이 쓴다). UI 스레드에서 부른다. */
    public static synchronized View view (Context context)
    {
        if (xServer == null)
            return null;
        if (view == null)
        {
            view = new TouchView (context, xServer);
            xServer.setRenderer (view.getRenderer());
        }
        return view;
    }

    /** 화면에 X 화면의 왼쪽 위 (w × h) 만 보이게 (플러그인 창 자리). */
    public static void setContentRegion (View v, int w, int h)
    {
        if (v instanceof XServerView)
            ((XServerView) v).getRenderer().setContentRegion (w, h);
    }

    /** 플러그인 화면을 보는 동안만 그린다 (그리지 않을 때는 GL 스레드가 쉰다). */
    public static void setActive (View v, boolean active)
    {
        if (! (v instanceof XServerView))
            return;
        XServerView xv = (XServerView) v;
        if (active) { xv.onResume(); xv.requestRender(); }
        else xv.onPause();
    }

    /** 시험용: 화면 그림 [w, h, RGBA(작은 끝: 0xAABBGGRR) ...], 아래에서 위로. 못 읽으면 null. */
    public static int[] capture (View v, int timeoutMs)
    {
        if (! (v instanceof XServerView))
            return null;
        final XServerView xv = (XServerView) v;
        final int[][] result = new int[1][];
        final java.util.concurrent.CountDownLatch done = new java.util.concurrent.CountDownLatch (1);
        xv.queueEvent (() -> {
            try { result[0] = xv.getRenderer().readFrame(); }
            catch (Throwable t) { Log.w (TAG, "capture", t); }
            finally { done.countDown(); }
        });
        try { done.await (timeoutMs, java.util.concurrent.TimeUnit.MILLISECONDS); }
        catch (InterruptedException ignored) {}
        return result[0];
    }

    /** 손가락 → X 마우스: 누름 = 왼쪽 누름, 끌기 = 누른 채 움직이기, 0.5 초 누르고 있기 = 오른쪽 누름, 두 손가락 위아래 = 휠. */
    private static final class TouchView extends XServerView
    {
        private final XServer server;
        private final Handler handler = new Handler (Looper.getMainLooper());
        private boolean leftDown = false, rightDone = false, scrolling = false, moved = false;
        private float downX, downY, lastScrollY;
        private final Runnable longPress = new Runnable()
        {
            @Override public void run()
            {
                if (moved || scrolling)
                    return;
                rightDone = true;
                server.injectPointerButtonPress (Pointer.Button.BUTTON_RIGHT);
                server.injectPointerButtonRelease (Pointer.Button.BUTTON_RIGHT);
            }
        };

        TouchView (Context context, XServer server)
        {
            super (context, server);
            this.server = server;
            setFocusable (true);
        }

        private int[] toX (float vx, float vy)
        {
            GLRenderer r = getRenderer();
            ViewTransformation t = r.viewTransformation;
            int cw = r.getContentWidth(), ch = r.getContentHeight();
            float fx = t.viewWidth > 0 ? (vx - t.viewOffsetX) / t.viewWidth : 0;
            float fy = t.viewHeight > 0 ? (vy - t.viewOffsetY) / t.viewHeight : 0;
            int x = Math.round (Math.max (0, Math.min (1, fx)) * (cw - 1));
            int y = Math.round (Math.max (0, Math.min (1, fy)) * (ch - 1));
            return new int[] { x, y };
        }

        @Override
        public boolean onTouchEvent (MotionEvent e)
        {
            final float slop = 12 * getResources().getDisplayMetrics().density;
            switch (e.getActionMasked())
            {
                case MotionEvent.ACTION_DOWN:
                {
                    int[] p = toX (e.getX(), e.getY());
                    server.injectPointerMove (p[0], p[1]);
                    downX = e.getX(); downY = e.getY();
                    moved = false; rightDone = false; scrolling = false; leftDown = false;
                    handler.postDelayed (longPress, 500);
                    return true;
                }
                case MotionEvent.ACTION_POINTER_DOWN:
                    if (e.getPointerCount() == 2 && ! leftDown)
                    {
                        handler.removeCallbacks (longPress);
                        scrolling = true;
                        lastScrollY = (e.getY (0) + e.getY (1)) * 0.5f;
                    }
                    return true;
                case MotionEvent.ACTION_MOVE:
                {
                    if (scrolling && e.getPointerCount() >= 2)
                    {
                        float y = (e.getY (0) + e.getY (1)) * 0.5f;
                        float step = 24 * getResources().getDisplayMetrics().density;
                        while (Math.abs (y - lastScrollY) >= step)
                        {
                            Pointer.Button b = y > lastScrollY ? Pointer.Button.BUTTON_SCROLL_UP : Pointer.Button.BUTTON_SCROLL_DOWN;
                            server.injectPointerButtonPress (b);
                            server.injectPointerButtonRelease (b);
                            lastScrollY += y > lastScrollY ? step : -step;
                        }
                        return true;
                    }
                    if (scrolling || rightDone)
                        return true;
                    if (! moved && Math.hypot (e.getX() - downX, e.getY() - downY) > slop)
                    {
                        moved = true;
                        handler.removeCallbacks (longPress);
                        server.injectPointerButtonPress (Pointer.Button.BUTTON_LEFT); // 누른 자리에서 끌기 시작
                        leftDown = true;
                    }
                    if (moved)
                    {
                        int[] p = toX (e.getX(), e.getY());
                        server.injectPointerMove (p[0], p[1]);
                    }
                    return true;
                }
                case MotionEvent.ACTION_UP:
                case MotionEvent.ACTION_CANCEL:
                {
                    handler.removeCallbacks (longPress);
                    if (leftDown)
                    {
                        int[] p = toX (e.getX(), e.getY());
                        server.injectPointerMove (p[0], p[1]);
                        server.injectPointerButtonRelease (Pointer.Button.BUTTON_LEFT);
                    }
                    else if (! rightDone && ! scrolling && e.getActionMasked() == MotionEvent.ACTION_UP)
                    {
                        server.injectPointerButtonPress (Pointer.Button.BUTTON_LEFT);
                        server.injectPointerButtonRelease (Pointer.Button.BUTTON_LEFT);
                    }
                    leftDown = false; scrolling = false;
                    return true;
                }
                default:
                    return true;
            }
        }
    }
}
