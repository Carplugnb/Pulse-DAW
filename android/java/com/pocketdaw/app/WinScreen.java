package com.pocketdaw.app;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Rect;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.Looper;
import android.util.Log;
import android.view.MotionEvent;
import android.view.PixelCopy;
import android.view.SurfaceView;
import android.view.View;
import android.view.ViewGroup;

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
            VortekRendererComponent.Options options = new VortekRendererComponent.Options();
            // 셰이더가 준비될 때까지 그리기를 건너뛰는 방식은 끈다: 게임은 다음 장면에서 메워지지만,
            // 바뀔 때만 그리는 플러그인 화면은 첫 그림이 통째로 비어 버린다
            options.asyncPipelineCreation = false;
            VortekRendererComponent v = new VortekRendererComponent (xServer, UnixSocketConfig.createAbstract (VORTEK_SOCKET.substring (1)), options);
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

    /** 플러그인이 여는 인터넷 주소를 기기의 브라우저로. 주소는 그대로 넘긴다 (다시 인코딩하면 인증 주소가 깨질 수 있다). */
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
            view.getRenderer().setCursorVisible (false); // 손가락으로 쓰는 화면에 화살표가 남아 있지 않게 (마우스를 쓰면 안드로이드가 제 화살표를 그린다)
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

    /** 지금 기기 화면에 떠 있는 그림 [w, h, RGBA(작은 끝: 0xAABBGGRR) ...], 아래에서 위로. 못 읽으면 null.
        새로 그리게 하지 않는다: 그려 놓고도 화면에 내보내지 않은 것을 "보인다" 고 잘못 알지 않게. */
    public static int[] capture (View v, int timeoutMs)
    {
        if (! (v instanceof XServerView))
            return null;
        final XServerView xv = (XServerView) v;
        final ViewTransformation t = xv.getRenderer().viewTransformation;
        final int x = Math.max (0, t.viewOffsetX), y = Math.max (0, t.viewOffsetY);
        final int w = Math.min (t.viewWidth, xv.getWidth() - x), h = Math.min (t.viewHeight, xv.getHeight() - y);
        if (w <= 0 || h <= 0 || ! xv.isAttachedToWindow() || ! xv.getHolder().getSurface().isValid())
            return null;

        final Bitmap bitmap = Bitmap.createBitmap (w, h, Bitmap.Config.ARGB_8888);
        final java.util.concurrent.CountDownLatch done = new java.util.concurrent.CountDownLatch (1);
        final int[] status = { -1 };
        try
        {
            // 답은 다른 스레드로 받는다 (부르는 쪽은 메시지 스레드라 거기서 기다린다)
            PixelCopy.request (xv, new Rect (x, y, x + w, y + h), bitmap, r -> { status[0] = r; done.countDown(); }, copyHandler());
            done.await (timeoutMs, java.util.concurrent.TimeUnit.MILLISECONDS);
        }
        catch (Exception e) { Log.w (TAG, "capture", e); }
        if (status[0] != PixelCopy.SUCCESS)
            return null; // 늦게 끝날 수도 있으니 그림은 지우지 않고 둔다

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

    private static Handler copyHandler;
    private static synchronized Handler copyHandler()
    {
        if (copyHandler == null)
        {
            HandlerThread thread = new HandlerThread ("Pulse screen copy");
            thread.start();
            copyHandler = new Handler (thread.getLooper());
        }
        return copyHandler;
    }

    /** X 창 · 그리는 목록 · 화면 상태를 글로 (시험 · 문제 찾기용). */
    public static String describe (View v)
    {
        final StringBuilder sb = new StringBuilder();
        if (v instanceof XServerView)
        {
            final XServerView xv = (XServerView) v;
            sb.append ("view ").append (xv.getWidth()).append ('x').append (xv.getHeight()).append ('+').append (xv.getLeft()).append ('+').append (xv.getTop())
              .append (xv.isShown() ? " shown" : " hidden").append (xv.isAttachedToWindow() ? "" : " detached")
              .append (xv.getHolder().getSurface().isValid() ? "" : " no-surface").append (", ").append (xv.getRenderer().describeScene());
            if (xv.getParent() instanceof ViewGroup)
            {
                final ViewGroup parent = (ViewGroup) xv.getParent();
                for (int i = 0; i < parent.getChildCount(); ++i)
                    if (parent.getChildAt (i) instanceof SurfaceView && parent.getChildAt (i) != xv)
                        sb.append (", other surface ").append (parent.getChildAt (i).getClass().getSimpleName()).append (parent.getChildAt (i).isShown() ? " shown" : " hidden");
            }
        }
        final XServer server;
        synchronized (WinScreen.class) { server = xServer; }
        if (server == null)
            return sb.append (", no X server").toString();
        try (com.winlator.xserver.XLock lock = server.lock (XServer.Lockable.WINDOW_MANAGER, XServer.Lockable.DRAWABLE_MANAGER))
        {
            describe (server.windowManager.rootWindow, sb, 0);
        }
        return sb.toString();
    }

    private static void describe (com.winlator.xserver.Window w, StringBuilder sb, int depth)
    {
        for (com.winlator.xserver.Window c : w.getChildren())
        {
            final com.winlator.xserver.Drawable d = c.getContent();
            if (c.attributes.isMapped() && c.getWidth() > 1 && c.getHeight() > 1)
            {
                sb.append (" | ").append (depth > 0 ? "- " : "").append (c.getWidth()).append ('x').append (c.getHeight())
                  .append ('+').append (c.getX()).append ('+').append (c.getY());
                if (d != null)
                {
                    if (d.isOffscreenStorage()) sb.append (" offscreen");
                    if (d.getTexture() instanceof com.winlator.renderer.GPUImage) sb.append (" gpu");
                    sb.append (d.isDrawn() ? " drawn" : " not-drawn");
                    if (d.getChildDrawables().length > 0) sb.append (" children=").append (d.getChildDrawables().length);
                }
            }
            if (c.attributes.isMapped())
                describe (c, sb, depth + 1);
        }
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

        /** 마우스(블루투스 · 덱스): 누른 단추 그대로. 손가락처럼 12dp 여유나 꾹 누름을 두면 손잡이를 조금씩 돌릴 수 없고, 멈춰 있으면 메뉴가 떴다. */
        private int mouseButtons = 0;
        private boolean mouse (MotionEvent e)
        {
            final int[] p = toX (e.getX(), e.getY());
            server.injectPointerMove (p[0], p[1]);
            final int now = e.getActionMasked() == MotionEvent.ACTION_UP || e.getActionMasked() == MotionEvent.ACTION_CANCEL ? 0 : e.getButtonState();
            final int[] masks = { MotionEvent.BUTTON_PRIMARY, MotionEvent.BUTTON_SECONDARY, MotionEvent.BUTTON_TERTIARY };
            final Pointer.Button[] buttons = { Pointer.Button.BUTTON_LEFT, Pointer.Button.BUTTON_RIGHT, Pointer.Button.BUTTON_MIDDLE };
            for (int i = 0; i < masks.length; ++i)
            {
                if ((now & masks[i]) != 0 && (mouseButtons & masks[i]) == 0) server.injectPointerButtonPress (buttons[i]);
                if ((now & masks[i]) == 0 && (mouseButtons & masks[i]) != 0) server.injectPointerButtonRelease (buttons[i]);
            }
            mouseButtons = now;
            return true;
        }

        @Override
        public boolean onGenericMotionEvent (MotionEvent e)
        {
            if (! e.isFromSource (android.view.InputDevice.SOURCE_CLASS_POINTER))
                return super.onGenericMotionEvent (e);
            if (e.getActionMasked() == MotionEvent.ACTION_SCROLL)
            {
                final float v = e.getAxisValue (MotionEvent.AXIS_VSCROLL);
                if (v != 0)
                {
                    final int[] p = toX (e.getX(), e.getY());
                    server.injectPointerMove (p[0], p[1]);
                    final Pointer.Button b = v > 0 ? Pointer.Button.BUTTON_SCROLL_UP : Pointer.Button.BUTTON_SCROLL_DOWN;
                    server.injectPointerButtonPress (b);
                    server.injectPointerButtonRelease (b);
                }
                return true;
            }
            return super.onGenericMotionEvent (e);
        }

        @Override
        public boolean onHoverEvent (MotionEvent e)
        {
            if (e.getToolType (0) != MotionEvent.TOOL_TYPE_MOUSE)
                return super.onHoverEvent (e);
            return mouse (e); // 올려 두기 효과 · 도움말
        }

        @Override
        public boolean onTouchEvent (MotionEvent e)
        {
            if (e.getToolType (0) == MotionEvent.TOOL_TYPE_MOUSE)
                return mouse (e);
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
