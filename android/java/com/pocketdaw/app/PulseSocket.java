package com.pocketdaw.app;

import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.Socket;
import javax.net.ssl.SSLParameters;
import javax.net.ssl.SSLSocket;
import javax.net.ssl.SSLSocketFactory;

/** TLS 로 이어진 길 하나 (네이티브 src/net/Wire.cpp 가 쓴다). 인증서와, 그것이 이 주소의 것인지를 시스템이 확인한다.
    읽기는 한 스레드, 쓰기는 다른 한 스레드에서. 닫으면 읽던 것이 곧 -1 로 돌아온다. */
public final class PulseSocket
{
    private final SSLSocket socket;
    private final InputStream in;
    private final OutputStream out;

    private PulseSocket (SSLSocket s) throws IOException
    {
        socket = s;
        in = s.getInputStream();
        out = s.getOutputStream();
    }

    /** 이름에 주소가 여럿이면 차례로 (IPv6 만 막힌 망이 있다). 모두 합쳐 timeoutMs 쯤 */
    public static PulseSocket open (String host, int port, int timeoutMs)
    {
        InetAddress[] places;
        try { places = InetAddress.getAllByName (host); }
        catch (IOException | RuntimeException e) { return null; }
        // 갈래마다 하나씩은 써 보게: 첫 주소와, 다른 갈래(IPv4 ↔ IPv6)의 첫 주소
        InetAddress other = null;
        for (InetAddress a : places)
            if (other == null && a.getAddress().length != places[0].getAddress().length)
                other = a;
        PulseSocket s = open (places[0], host, port, other != null ? timeoutMs / 2 : timeoutMs);
        return s != null || other == null ? s : open (other, host, port, timeoutMs / 2);
    }

    private static PulseSocket open (InetAddress place, String host, int port, int timeoutMs)
    {
        Socket plain = new Socket();
        try
        {
            plain.connect (new InetSocketAddress (place, port), timeoutMs);
            plain.setTcpNoDelay (true);
            plain.setSoTimeout (timeoutMs);
            SSLSocket s = (SSLSocket) ((SSLSocketFactory) SSLSocketFactory.getDefault()).createSocket (plain, host, port, true);
            SSLParameters p = s.getSSLParameters();
            p.setEndpointIdentificationAlgorithm ("HTTPS");
            s.setSSLParameters (p);
            s.startHandshake();
            s.setSoTimeout (0);
            return new PulseSocket (s);
        }
        catch (IOException | RuntimeException e)
        {
            android.util.Log.i ("Pulse", "PulseSocket: " + host + ": " + e);
            try { plain.close(); } catch (IOException ignored) { }
            return null;
        }
    }

    /** 이만큼 아무것도 오지 않으면 read 가 -1 을 준다 (0: 언제까지나) */
    public void silence (int ms)
    {
        try { socket.setSoTimeout (ms); }
        catch (IOException | RuntimeException ignored) { }
    }

    public int read (byte[] to, int most)
    {
        try { return in.read (to, 0, most); }
        catch (IOException | RuntimeException e) { return -1; }
    }

    public boolean write (byte[] data, int size)
    {
        try
        {
            out.write (data, 0, size);
            out.flush();
            return true;
        }
        catch (IOException | RuntimeException e) { return false; }
    }

    public void close()
    {
        try { socket.close(); }
        catch (IOException | RuntimeException ignored) { }
    }
}
