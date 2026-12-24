package com.pocketdaw.app;

import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.ServiceConnection;
import android.content.pm.PackageManager;
import android.content.pm.ResolveInfo;
import android.os.IBinder;
import android.os.Parcel;
import android.os.ParcelFileDescriptor;
import android.os.RemoteException;
import android.util.Log;

import com.pocketdaw.winhost.HostCalls;

import java.util.List;

/**
 * Windows 플러그인을 돌리는 따로 까는 앱에 부탁하는 쪽. 그 앱이 없으면 모두 조용히 실패한다.
 * 부르는 곳: src/bridge/AddOn.cpp (JNI). 메시지 스레드가 아닌 곳에서 불러도 된다. 묶일 때까지 기다리는 것은 connect 만이다.
 */
public final class WinHost
{
    private static final String TAG = "PulseWinHost";

    private static IBinder host;
    private static boolean binding;
    private static String lastError = "";

    private WinHost() {}

    /** 플러그인 앱의 서비스가 깔려 있나 */
    public static boolean installed (Context context) { return service (context) != null; }

    private static ComponentName service (Context context)
    {
        try
        {
            final Intent i = new Intent (HostCalls.ACTION);
            final List<ResolveInfo> found = context.getPackageManager().queryIntentServices (i, 0);
            if (found != null)
                for (ResolveInfo r : found)
                    if (r.serviceInfo != null && ! r.serviceInfo.packageName.equals (context.getPackageName()))
                        return new ComponentName (r.serviceInfo.packageName, r.serviceInfo.name);
        }
        catch (Exception e) { Log.w (TAG, "service", e); }
        return null;
    }

    private static final ServiceConnection connection = new ServiceConnection()
    {
        @Override public void onServiceConnected (ComponentName name, IBinder service)
        {
            synchronized (WinHost.class) { host = service; WinHost.class.notifyAll(); }
        }
        @Override public void onServiceDisconnected (ComponentName name)
        {
            // 플러그인 앱이 죽었다: 띄워 둔 플러그인도 함께 끝났다. 다음에 부를 때 저절로 다시 묶인다
            synchronized (WinHost.class) { host = null; WinHost.class.notifyAll(); }
        }
        @Override public void onBindingDied (ComponentName name)
        {
            // 플러그인 앱이 새 판으로 바뀌었다: 처음부터 다시 묶는다
            synchronized (WinHost.class) { host = null; binding = false; WinHost.class.notifyAll(); }
        }
        @Override public void onNullBinding (ComponentName name)
        {
            synchronized (WinHost.class) { lastError = "refused"; WinHost.class.notifyAll(); }
        }
    };

    /** 묶는다. 이미 묶였으면 바로 true. 화면 스레드에서는 기다리지 않는다 (답이 그 스레드로 오므로): 묶기만 시작하고 지금 상태를 돌려준다. */
    public static boolean connect (Context context, int timeoutMs)
    {
        final Context app = context.getApplicationContext();
        synchronized (WinHost.class)
        {
            if (host != null && host.isBinderAlive())
                return true;
            if (! binding)
            {
                final ComponentName name = service (app);
                if (name == null)
                {
                    lastError = "not installed";
                    return false;
                }
                try
                {
                    // 소리를 만드는 프로세스라 화면 앞의 앱만큼 중요하게 다뤄 달라고 한다
                    binding = app.bindService (new Intent (HostCalls.ACTION).setComponent (name), connection,
                                               Context.BIND_AUTO_CREATE | Context.BIND_IMPORTANT | Context.BIND_ABOVE_CLIENT);
                }
                catch (SecurityException e) { lastError = e.toString(); }
                if (! binding)
                    return false;
            }
            if (android.os.Looper.myLooper() == android.os.Looper.getMainLooper())
                return host != null;
            final long until = android.os.SystemClock.uptimeMillis() + timeoutMs;
            while (host == null)
            {
                final long left = until - android.os.SystemClock.uptimeMillis();
                if (left <= 0)
                    break;
                try { WinHost.class.wait (left); } catch (InterruptedException e) { break; }
            }
            return host != null;
        }
    }

    public static synchronized boolean connected() { return host != null && host.isBinderAlive(); }
    public static synchronized String lastError() { return lastError; }

    /** 부탁 하나: 넣을 것을 적고, 부르고, 답을 읽는다 */
    interface Writer { void write (Parcel p); }
    interface Reader<T> { T read (Parcel p); }

    static <T> T call (int code, Writer in, Reader<T> out, T otherwise)
    {
        final IBinder h;
        synchronized (WinHost.class) { h = host; }
        if (h == null)
            return otherwise;
        final Parcel data = Parcel.obtain(), reply = Parcel.obtain();
        try
        {
            data.writeInterfaceToken (HostCalls.DESCRIPTOR);
            if (in != null)
                in.write (data);
            if (! h.transact (code, data, reply, 0))
                return otherwise;
            reply.readException();
            return out != null ? out.read (reply) : otherwise;
        }
        catch (RemoteException | RuntimeException e)
        {
            Log.w (TAG, "call " + code, e);
            synchronized (WinHost.class) { lastError = e.toString(); }
            return otherwise;
        }
        finally
        {
            data.recycle();
            reply.recycle();
        }
    }

    /** [약속의 판, 준비 단계, 한마디, 목록의 판] 을 줄바꿈으로. 묶이지 않았으면 빈 글 */
    public static String status()
    {
        return call (HostCalls.STATUS, null, p -> p.readInt() + "\n" + p.readInt() + "\n" + String.valueOf (p.readString()).replace ('\n', ' ') + "\n" + p.readString(), "");
    }

    public static String plugins() { return call (HostCalls.PLUGINS, null, Parcel::readString, ""); }

    /** 함께 비춰 볼 메모리. 돌려주는 것: 파일 번호 (부른 쪽이 닫는다). 못 만들면 -1. 플러그인 쪽 이름은 sharedName 에 */
    private static String sharedName = "";
    public static synchronized String sharedName() { return sharedName; }
    public static synchronized int shared (int size)
    {
        return call (HostCalls.SHARED, p -> p.writeInt (size), p ->
        {
            final ParcelFileDescriptor fd = p.readInt() != 0 ? ParcelFileDescriptor.CREATOR.createFromParcel (p) : null;
            sharedName = p.readString();
            return fd != null ? fd.detachFd() : -1;
        }, -1);
    }

    /** 플러그인 하나를 맡을 호스트를 띄운다. 번호 (0 = 못 띄웠다: lastError) */
    public static int start (String[] args)
    {
        return call (HostCalls.START, p -> p.writeStringArray (args), p ->
        {
            final int id = p.readInt();
            final String why = p.readString();
            if (id == 0)
                synchronized (WinHost.class) { lastError = why; }
            return id;
        }, 0);
    }
    /** 끝난 코드. 아직 돌고 있으면 -1000 */
    public static int exitCode (int id)
    {
        return call (HostCalls.RUNNING, p -> p.writeInt (id), p -> { final boolean on = p.readInt() != 0; final int code = p.readInt(); return on ? -1000 : code; }, 255);
    }
    public static void kill (int id) { call (HostCalls.KILL, p -> p.writeInt (id), null, null); }

    /** 플러그인이 열어 달라고 한 인터넷 주소들 */
    public static String[] links() { return call (HostCalls.LINKS, null, Parcel::createStringArray, new String[0]); }

    // ---- 예전 앱에 있는 곡 · 소리를 이 앱으로 (src/engine/MoveIn.h) ----

    /** from 째부터의 목록. 첫 줄은 모두 몇 개인지. 줄 수 없는 앱이면 (옛 판) 비어 있다 */
    public static String[] files (int from)
    {
        return call (HostCalls.FILES, p -> p.writeInt (from), p ->
        {
            final int total = p.readInt();
            final String[] some = p.createStringArray();
            final String[] out = new String[1 + (some != null ? some.length : 0)];
            out[0] = String.valueOf (total);
            if (some != null)
                System.arraycopy (some, 0, out, 1, some.length);
            return out;
        }, new String[0]);
    }

    /** 파일 하나를 to 로 베낀다. 돌려주는 것: 크기, 못 했으면 -1 */
    public static long copyFile (String path, String to)
    {
        final ParcelFileDescriptor fd = call (HostCalls.FILE, p -> p.writeString (path), p -> p.readInt() != 0 ? ParcelFileDescriptor.CREATOR.createFromParcel (p) : null, null);
        if (fd == null)
            return -1;
        try (java.io.InputStream in = new ParcelFileDescriptor.AutoCloseInputStream (fd); java.io.OutputStream out = new java.io.FileOutputStream (to))
        {
            final byte[] buffer = new byte[1 << 17];
            long total = 0;
            for (int n; (n = in.read (buffer)) > 0; total += n)
                out.write (buffer, 0, n);
            return total;
        }
        catch (java.io.IOException e)
        {
            Log.w (TAG, "copyFile " + path, e);
            return -1;
        }
    }

    /** 플러그인 앱을 연다 (설치 · 목록). 없으면 false */
    public static boolean openApp (Context context)
    {
        final ComponentName s = service (context);
        final Intent i = s != null ? context.getPackageManager().getLaunchIntentForPackage (s.getPackageName()) : null;
        if (i == null)
            return false;
        try
        {
            i.addFlags (Intent.FLAG_ACTIVITY_NEW_TASK);
            context.startActivity (i);
            return true;
        }
        catch (Exception e) { Log.w (TAG, "openApp", e); return false; }
    }
}
