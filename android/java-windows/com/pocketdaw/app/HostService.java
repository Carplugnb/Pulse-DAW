package com.pocketdaw.app;

import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.content.pm.Signature;
import android.graphics.Bitmap;
import android.hardware.display.DisplayManager;
import android.os.Binder;
import android.os.Build;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.os.Parcel;
import android.os.ParcelFileDescriptor;
import android.os.RemoteException;
import android.util.Log;
import android.view.Display;
import android.view.SurfaceControlViewHost;
import android.view.View;
import android.view.ViewGroup;
import android.widget.FrameLayout;

import com.pocketdaw.winhost.HostCalls;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.util.concurrent.Callable;
import java.util.concurrent.FutureTask;
import java.util.concurrent.TimeUnit;

/**
 * 다른 앱(소스를 닫은 판의 Pulse)이 부탁하면 Windows 플러그인을 대신 돌려 준다. 약속은 HostCalls.
 *
 * 누가 부탁할 수 있나: 이 앱과 같은 열쇠로 서명한 앱, 또는 사용자가 이 앱의 설정에서 허락한 앱. 플러그인은 사용자의 것이고
 * 띄우는 일은 무거우므로, 모르는 앱이 몰래 쓰지 못하게 한다.
 * 할 수 있는 일은 정해져 있다: 깔아 둔 플러그인의 목록, 플러그인 호스트 띄우기(인수는 연결할 번호뿐), 소리 메모리, 화면. 아무 프로그램이나 돌릴 수는 없다.
 */
public final class HostService extends Service
{
    private static final String TAG = "PulseHostService";
    private static final Handler ui = new Handler (Looper.getMainLooper());

    // src/bridge/HostSide.cpp
    private static native String nStatus();
    private static native String nPlugins();
    private static native String nShared (int size);
    private static native int nStart (int port);
    private static native String nWhy();
    private static native int nExitCode (int id);
    private static native void nKill (int id);
    private static native String[] nLinks();
    private static native boolean nAllowed (String packageName, String signature);

    private Object viewHost; // SurfaceControlViewHost (안드로이드 11 부터)
    private FrameLayout frame;

    @Override public IBinder onBind (Intent intent) { return binder; }

    @Override public boolean onUnbind (Intent intent)
    {
        ui.post (this::closeScreen);
        return false;
    }

    /** 부탁한 앱이 써도 되는 앱인가 */
    private boolean allowed()
    {
        final int uid = Binder.getCallingUid();
        if (uid == android.os.Process.myUid())
            return true;
        final PackageManager pm = getPackageManager();
        if (pm.checkSignatures (uid, android.os.Process.myUid()) == PackageManager.SIGNATURE_MATCH)
            return true;
        final String[] names = pm.getPackagesForUid (uid);
        if (names != null)
            for (String name : names)
                if (nAllowed (name, signature (pm, name)))
                    return true;
        return false;
    }

    /** 그 앱을 서명한 열쇠의 지문 (SHA-256): 이름만 같은 다른 앱을 가려낸다 */
    private static String signature (PackageManager pm, String name)
    {
        try
        {
            final Signature[] all;
            if (Build.VERSION.SDK_INT >= 28)
            {
                final PackageInfo info = pm.getPackageInfo (name, PackageManager.GET_SIGNING_CERTIFICATES);
                all = info.signingInfo.getApkContentsSigners();
            }
            else
                all = pm.getPackageInfo (name, PackageManager.GET_SIGNATURES).signatures;
            final byte[] d = java.security.MessageDigest.getInstance ("SHA-256").digest (all[0].toByteArray());
            final StringBuilder sb = new StringBuilder();
            for (byte b : d)
                sb.append (String.format ("%02x", b));
            return sb.toString();
        }
        catch (Exception e) { return ""; }
    }

    private final Binder binder = new Binder()
    {
        @Override protected boolean onTransact (int code, Parcel in, Parcel out, int flags) throws RemoteException
        {
            if (code == INTERFACE_TRANSACTION)
            {
                out.writeString (HostCalls.DESCRIPTOR);
                return true;
            }
            if (code < HostCalls.STATUS || code > HostCalls.SCREEN_COPY)
                return super.onTransact (code, in, out, flags);
            in.enforceInterface (HostCalls.DESCRIPTOR);
            final boolean ok = allowed();
            if (code == HostCalls.STATUS)
            {
                // 허락하기 전에도 '허락이 필요하다' 는 말은 해 준다
                final String[] s = ok ? nStatus().split ("\n", 3) : new String[] { "3", "", "" };
                out.writeNoException();
                out.writeInt (HostCalls.VERSION);
                out.writeInt (Integer.parseInt (s[0]));
                out.writeString (s.length > 1 ? s[1] : "");
                out.writeString (s.length > 2 ? s[2] : "");
                return true;
            }
            if (! ok)
                throw new SecurityException ("not allowed");
            final long id = Binder.clearCallingIdentity();
            try { return answer (code, in, out); }
            finally { Binder.restoreCallingIdentity (id); }
        }
    };

    private boolean answer (int code, Parcel in, Parcel out)
    {
        switch (code)
        {
            case HostCalls.PLUGINS:
            {
                final String xml = nPlugins();
                out.writeNoException();
                out.writeString (xml);
                return true;
            }
            case HostCalls.SHARED:
            {
                final int size = in.readInt();
                ParcelFileDescriptor fd = null;
                String hostName = "";
                final String[] made = nShared (size).split ("\n", 2); // 이 기기의 파일, 플러그인이 보는 이름
                if (made.length == 2)
                {
                    hostName = made[1];
                    try { fd = ParcelFileDescriptor.open (new File (made[0]), ParcelFileDescriptor.MODE_READ_WRITE); }
                    catch (Exception e) { Log.w (TAG, "shared", e); }
                }
                out.writeNoException();
                out.writeInt (fd != null ? 1 : 0);
                if (fd != null)
                {
                    fd.writeToParcel (out, 0);
                    try { fd.close(); } catch (Exception e) { /* 넘겨준 것은 따로 산다 */ }
                }
                out.writeString (hostName);
                return true;
            }
            case HostCalls.START:
            {
                final String[] args = in.createStringArray();
                int id = 0;
                String why = "bad arguments";
                if (args != null && args.length == 2 && args[0].equals ("--connect"))
                {
                    try
                    {
                        id = nStart (Integer.parseInt (args[1]));
                        why = id == 0 ? nWhy() : "";
                    }
                    catch (NumberFormatException e) { /* 번호가 아니다 */ }
                }
                out.writeNoException();
                out.writeInt (id);
                out.writeString (why);
                return true;
            }
            case HostCalls.RUNNING:
            {
                final int c = nExitCode (in.readInt());
                out.writeNoException();
                out.writeInt (c == -1000 ? 1 : 0);
                out.writeInt (c);
                return true;
            }
            case HostCalls.KILL:
                nKill (in.readInt());
                out.writeNoException();
                return true;
            case HostCalls.LINKS:
            {
                final String[] links = nLinks();
                out.writeNoException();
                out.writeStringArray (links);
                return true;
            }
            case HostCalls.SCREEN_OPEN:
            {
                final IBinder token = in.readStrongBinder();
                final int display = in.readInt(), w = in.readInt(), h = in.readInt();
                final Object pack = Build.VERSION.SDK_INT >= 30 ? onUi (() -> openScreen (token, display, w, h), null) : null;
                out.writeNoException();
                out.writeInt (pack != null ? 1 : 0);
                if (pack != null && Build.VERSION.SDK_INT >= 30)
                    ((SurfaceControlViewHost.SurfacePackage) pack).writeToParcel (out, 0);
                return true;
            }
            case HostCalls.SCREEN_SIZE:
            {
                final int w = in.readInt(), h = in.readInt();
                if (Build.VERSION.SDK_INT >= 30)
                    ui.post (() -> { if (viewHost != null) ((SurfaceControlViewHost) viewHost).relayout (w, h); });
                out.writeNoException();
                return true;
            }
            case HostCalls.SCREEN_COPY:
            {
                final byte[] png = copyScreen (in.readInt());
                out.writeNoException();
                out.writeByteArray (png);
                return true;
            }
            case HostCalls.SCREEN_DO:
            {
                final String name = in.readString();
                final float[] v = in.createFloatArray();
                final float[] r = onUi (() -> doOnScreen (name, v), null);
                out.writeNoException();
                out.writeFloatArray (r);
                return true;
            }
            default:
                return false;
        }
    }

    /** 화면 스레드에서 하고 답을 기다린다 (길어야 3초) */
    private static <T> T onUi (Callable<T> job, T otherwise)
    {
        final FutureTask<T> task = new FutureTask<> (job);
        ui.post (task);
        try { return task.get (3, TimeUnit.SECONDS); }
        catch (Exception e) { Log.w (TAG, "onUi", e); return otherwise; }
    }

    /** 지금 그려진 화면 (긴 쪽이 640 을 넘지 않게 듬성듬성 뽑은 PNG) */
    private byte[] copyScreen (int timeoutMs)
    {
        final View v = onUi (() -> WinScreen.view (this), null);
        final int[] px = v != null ? WinScreen.capture (v, Math.min (timeoutMs, 3000)) : null; // [너비, 높이, RGBA …], 아래에서 위로
        if (px == null || px.length < 3)
            return null;
        final int w = px[0], h = px[1], step = Math.max (1, (Math.max (w, h) + 639) / 640), sw = w / step, sh = h / step;
        if (sw < 1 || sh < 1)
            return null;
        final int[] small = new int[sw * sh];
        for (int y = 0; y < sh; ++y)
            for (int x = 0; x < sw; ++x)
            {
                final int c = px[2 + (h - 1 - y * step) * w + x * step];
                small[y * sw + x] = 0xff000000 | (c & 0xff00) | ((c & 0xff) << 16) | ((c >> 16) & 0xff);
            }
        final Bitmap bitmap = Bitmap.createBitmap (small, sw, sh, Bitmap.Config.ARGB_8888);
        final ByteArrayOutputStream out = new ByteArrayOutputStream();
        bitmap.compress (Bitmap.CompressFormat.PNG, 100, out);
        bitmap.recycle();
        return out.size() < 900000 ? out.toByteArray() : null;
    }

    private Object openScreen (IBinder token, int displayId, int w, int h)
    {
        if (Build.VERSION.SDK_INT < 30)
            return null;
        final View v = WinScreen.view (this);
        final Display display = ((DisplayManager) getSystemService (Context.DISPLAY_SERVICE)).getDisplay (displayId);
        if (v == null || display == null)
            return null;
        closeScreen();
        final Context context = createDisplayContext (display);
        final SurfaceControlViewHost host = new SurfaceControlViewHost (context, display, token);
        frame = new FrameLayout (context);
        if (v.getParent() instanceof ViewGroup)
            ((ViewGroup) v.getParent()).removeView (v);
        frame.addView (v, new FrameLayout.LayoutParams (FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT));
        host.setView (frame, w, h);
        viewHost = host;
        return host.getSurfacePackage();
    }

    private void closeScreen()
    {
        if (Build.VERSION.SDK_INT < 30 || viewHost == null)
            return;
        if (frame != null)
            frame.removeAllViews();
        ((SurfaceControlViewHost) viewHost).release();
        viewHost = null;
        frame = null;
    }

    private float[] doOnScreen (String name, float[] v)
    {
        final View s = WinScreen.view (this);
        switch (name)
        {
            case "hasVulkan": return new float[] { WinScreen.hasVulkan() ? 1 : 0 };
            case "windows":   return new float[] { WinScreen.mappedWindowCount() };
            case "region":    WinScreen.setContentRegion (s, (int) v[0], (int) v[1]); return null;
            case "setView":   WinScreen.setView (s, v[0], v[1], v[2]); return null;
            case "view":      return WinScreen.view (s);
            case "moveTool":  WinScreen.setMoveTool (s, v[0] > 0); return null;
            case "active":    WinScreen.setActive (s, v[0] > 0); return null;
            case "touch":
            {
                final int[] r = s != null ? WinScreen.touchForTest (s, v[0], v[1], v[2]) : null;
                if (r == null)
                    return null;
                final float[] out = new float[r.length];
                for (int i = 0; i < r.length; ++i)
                    out[i] = r[i];
                return out;
            }
            default: return null;
        }
    }

    @Override public void onDestroy()
    {
        closeScreen();
        super.onDestroy();
    }
}
