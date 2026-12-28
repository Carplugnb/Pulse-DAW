package com.pocketdaw.app;

import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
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

    public static PulseSocket open (String host, int port, int timeoutMs)
    {
        Socket plain = new Socket();
        try
        {
            plain.connect (new InetSocketAddress (host, port), timeoutMs);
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
