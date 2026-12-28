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

    /** 키워 보기: 배율(1 = 칸에 맞춤)과 보기 칸의 가운데에 오는 자리 (창 전체를 1 로). */
    public static void setView (View v, float zoom, float x, float y)
    {
        if (v instanceof XServerView)
            ((XServerView) v).getRenderer().setView (zoom, x, y);
    }

    public static float[] view (View v)
    {
        return v instanceof XServerView ? ((XServerView) v).getRenderer().getView() : new float[] { 1, 0.5f, 0.5f };
    }

    /** 옮기기 도구: 손가락이 플러그인을 만지지 않고 화면만 움직인다. */
    public static void setMoveTool (View v, boolean on)
    {
        if (v instanceof TouchView)
            ((TouchView) v).setMoveTool (on);
    }

    /** 시험용: 손가락처럼 보기 칸의 (fx, fy) 자리를 톡 하거나 (spread = 1), 두 손가락을 그만큼 벌린다.
        [포인터 x, y, 보기 칸 너비, 높이, 창 너비, 높이, 배율 × 1000] */
    public static int[] touchForTest (View v, float fx, float fy, float spread)
    {
        if (! (v instanceof XServerView))
            return null;
        final float x = v.getWidth() * fx, y = v.getHeight() * fy, half = 60 * v.getResources().getDisplayMetrics().density;
        final long t = android.os.SystemClock.uptimeMillis();
        if (spread == 1.0f)
        {
            sendForTest (v, t, 0, MotionEvent.ACTION_DOWN, x, y, 1, 0);
            sendForTest (v, t, 60, MotionEvent.ACTION_UP, x, y, 1, 0);
        }
        else
        {
            final int second = MotionEvent.ACTION_POINTER_DOWN | (1 << MotionEvent.ACTION_POINTER_INDEX_SHIFT);
            sendForTest (v, t, 0, MotionEvent.ACTION_DOWN, x - half, y, 1, 0);
            sendForTest (v, t, 10, second, x, y, 2, half);
            for (int i = 1; i <= 20; ++i)
                sendForTest (v, t, 10 + i * 10, MotionEvent.ACTION_MOVE, x, y, 2, half * (1 + (spread - 1) * i / 20.0f));
            sendForTest (v, t, 220, MotionEvent.ACTION_POINTER_UP | (1 << MotionEvent.ACTION_POINTER_INDEX_SHIFT), x, y, 2, half * spread);
            sendForTest (v, t, 230, MotionEvent.ACTION_UP, x - half * spread, y, 1, 0);
        }
        final XServer server;
        synchronized (WinScreen.class) { server = xServer; }
        final GLRenderer r = ((XServerView) v).getRenderer();
        return new int[] { server != null ? server.pointer.getX() : -1, server != null ? server.pointer.getY() : -1, v.getWidth(), v.getHeight(),
                           r.getContentWidth(), r.getContentHeight(), Math.round (r.getZoom() * 1000) };
    }

    /** 손가락 하나면 (x, y), 둘이면 그 양옆 half 만큼. */
    private static void sendForTest (View v, long start, long after, int action, float x, float y, int fingers, float half)
    {
        final MotionEvent.PointerProperties[] ids = new MotionEvent.PointerProperties[fingers];
        final MotionEvent.PointerCoords[] at = new MotionEvent.PointerCoords[fingers];
        for (int i = 0; i < fingers; ++i)
        {
            ids[i] = new MotionEvent.PointerProperties();
            ids[i].id = i;
            ids[i].toolType = MotionEvent.TOOL_TYPE_FINGER;
            at[i] = new MotionEvent.PointerCoords();
            at[i].x = fingers == 1 ? x : x + (i == 0 ? -half : half);
            at[i].y = y;
            at[i].pressure = at[i].size = 1;
        }
        final MotionEvent e = MotionEvent.obtain (start, start + after, action, fingers, ids, at, 0, 0, 1, 1, 0, 0, android.view.InputDevice.SOURCE_TOUCHSCREEN, 0);
        v.dispatchTouchEvent (e);
        e.recycle();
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

    /** 손가락 → X 마우스: 누름 = 왼쪽 누름, 끌기 = 누른 채 움직이기, 0.5 초 누르고 있기 = 오른쪽 누름.
        두 손가락: 벌리고 오므리기 = 키우고 줄이기, 키운 동안 끌기 = 화면 옮기기, 키우지 않았으면 위아래 = 휠. */
    private static final class TouchView extends XServerView
    {
        private final XServer server;
        private final Handler handler = new Handler (Looper.getMainLooper());
        private boolean leftDown = false, rightDone = false, scrolling = false, moved = false;
        private float downX, downY, lastScrollY;
        // 두 손가락: 처음 거리 · 처음 배율 · 가운데
        private float startSpread, startZoom, startMidX, startMidY, lastMidX, lastMidY;
        private boolean pinching = false, panning = false;
        // 옮기기 도구
        volatile boolean moveTool = false;
        private float lastSpread = 0, lastTapX, lastTapY;
        private long lastTapAt = 0;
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
            final float[] p = getRenderer().toScreen (vx, vy);
            return new int[] { Math.round (p[0]), Math.round (p[1]) };
        }

        private static float spread (MotionEvent e) { return (float) Math.hypot (e.getX (0) - e.getX (1), e.getY (0) - e.getY (1)); }
        private static float midX (MotionEvent e) { return (e.getX (0) + e.getX (1)) * 0.5f; }
        private static float midY (MotionEvent e) { return (e.getY (0) + e.getY (1)) * 0.5f; }

        /** 두 손가락이 움직였다. 키우기나 옮기기였으면 true (아니면 휠). */
        private boolean zoomOrPan (MotionEvent e)
        {
            final GLRenderer r = getRenderer();
            final float dp = getResources().getDisplayMetrics().density, d = spread (e), x = midX (e), y = midY (e);
            if (! pinching && Math.abs (d - startSpread) > 18 * dp)
            {
                pinching = true;
                startSpread = d; // 알아챈 자리부터: 갑자기 튀지 않게
                startZoom = r.getZoom();
            }
            if (! pinching && ! panning && r.getZoom() > 1.01f && Math.hypot (x - startMidX, y - startMidY) > 8 * dp)
                panning = true;
            if (pinching)
                r.zoomAt (startZoom * d / Math.max (1, startSpread), x, y);
            if (pinching || panning)
                r.panBy (x - lastMidX, y - lastMidY);
            lastMidX = x;
            lastMidY = y;
            return pinching || panning;
        }

        void setMoveTool (boolean on)
        {
            moveTool = on;
            // 노브를 잡은 채 도구를 바꾸면 놓는다
            handler.removeCallbacks (longPress);
            if (leftDown)
                server.injectPointerButtonRelease (Pointer.Button.BUTTON_LEFT);
            leftDown = false;
            lastSpread = 0;
        }

        /** 옮기기 도구: 하나면 화면을 끌고, 둘이면 벌려서 키운다. 두 번 톡 하면 그 자리를 키우거나 한눈에 보기로 돌아간다. */
        private boolean moveScreen (MotionEvent e)
        {
            final GLRenderer r = getRenderer();
            final float dp = getResources().getDisplayMetrics().density;
            final boolean two = e.getPointerCount() >= 2;
            float x = two ? midX (e) : e.getX(), y = two ? midY (e) : e.getY();
            switch (e.getActionMasked())
            {
                case MotionEvent.ACTION_DOWN:
                    downX = x;
                    downY = y;
                    moved = false;
                    break;
                case MotionEvent.ACTION_MOVE:
                    if (two && lastSpread > 0)
                        r.zoomAt (r.getZoom() * spread (e) / lastSpread, x, y);
                    moved |= two || Math.hypot (x - downX, y - downY) > 12 * dp;
                    if (moved)
                        r.panBy (x - lastMidX, y - lastMidY);
                    break;
                case MotionEvent.ACTION_UP:
                {
                    final boolean again = e.getEventTime() - lastTapAt < 350 && Math.hypot (x - lastTapX, y - lastTapY) < 40 * dp;
                    if (! moved && again)
                        r.zoomAt (r.getZoom() > 1.05f ? 1.0f : 2.2f, x, y);
                    lastTapAt = moved || again ? 0 : e.getEventTime();
                    lastTapX = x;
                    lastTapY = y;
                    break;
                }
                default: break;
            }
            // 손가락 하나를 떼면 남은 손가락에서부터 다시 잰다 (화면이 튀지 않게)
            if (two && e.getActionMasked() == MotionEvent.ACTION_POINTER_UP)
            {
                final int left = e.getActionIndex() == 0 ? 1 : 0;
                x = e.getX (left);
                y = e.getY (left);
                lastSpread = 0;
            }
            else
                lastSpread = two ? Math.max (1, spread (e)) : 0;
            lastMidX = x;
            lastMidY = y;
            return true;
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
                if (moveTool)
                    getRenderer().zoomAt (getRenderer().getZoom() * (float) Math.pow (1.15, v), e.getX(), e.getY());
                else if (v != 0)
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
            if (moveTool)
                return moveScreen (e);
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
                        pinching = panning = false;
                        startSpread = spread (e);
                        startMidX = lastMidX = midX (e);
                        startMidY = lastMidY = lastScrollY = midY (e);
                    }
                    return true;
                case MotionEvent.ACTION_MOVE:
                {
                    if (scrolling && e.getPointerCount() >= 2)
                    {
                        if (zoomOrPan (e) || getRenderer().getZoom() > 1.01f)
                            return true;
                        float y = midY (e);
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
