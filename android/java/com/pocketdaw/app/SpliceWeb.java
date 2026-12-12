package com.pocketdaw.app;

import android.annotation.SuppressLint;
import android.content.Context;
import android.content.Intent;
import android.net.Uri;
import android.util.Base64;
import android.webkit.CookieManager;
import android.webkit.JavascriptInterface;
import android.webkit.URLUtil;
import android.webkit.WebChromeClient;
import android.webkit.WebResourceRequest;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;

import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.util.concurrent.ConcurrentLinkedQueue;

/**
 * 샘플 브라우저 안의 Splice 탭: splice.com 웹을 그대로 띄운다.
 * - 로그인·결제·크레딧은 전부 Splice 화면에서 사용자가 직접 한다 (앱은 계정 정보를 보지도 저장하지도 않는다).
 * - Splice 웹의 다운로드 단추로 받은 샘플은 앱의 Samples/Splice 폴더에 저장되고, 네이티브 쪽이 poll()로 알아챈다.
 */
public final class SpliceWeb
{
    public static final String HOME = "https://splice.com/sounds";

    private static final ConcurrentLinkedQueue<String> events = new ConcurrentLinkedQueue<>();
    private static volatile File folder;

    private SpliceWeb() {}

    /** 다음 소식: "start:이름", "ok:경로", "err:메시지", 없으면 null. */
    public static String poll() { return events.poll(); }

    // 링크의 download 이름을 기억해 둔다 (blob: 주소로 받으면 이름이 사라지므로)
    private static final String HOOK_JS =
        "(function(){if(window.__pulseHook)return;window.__pulseHook=1;window.__pulseNames={};"
      + "var c=HTMLAnchorElement.prototype.click;HTMLAnchorElement.prototype.click=function(){"
      + "try{if(this.download&&this.href)window.__pulseNames[this.href]=this.download;}catch(e){}return c.apply(this,arguments);};"
      + "document.addEventListener('click',function(e){var a=e.target&&e.target.closest?e.target.closest('a[download]'):null;"
      + "if(a&&a.href)window.__pulseNames[a.href]=a.download;},true);})();";

    @SuppressLint({ "SetJavaScriptEnabled", "AddJavascriptInterface" })
    public static WebView create (Context context, String downloadFolder, boolean compact)
    {
        folder = new File (downloadFolder);
        folder.mkdirs();

        final WebView view = new WebView (context);
        final WebSettings s = view.getSettings();
        s.setJavaScriptEnabled (true);
        s.setDomStorageEnabled (true);
        s.setDatabaseEnabled (true);
        s.setMediaPlaybackRequiresUserGesture (false); // 미리듣기가 바로 나오게
        s.setLoadWithOverviewMode (true);
        s.setUseWideViewPort (true);
        s.setSupportMultipleWindows (false); // 새 창 링크도 이 화면 안에서
        s.setBuiltInZoomControls (true);
        s.setDisplayZoomControls (false);
        s.setTextZoom (compact ? 85 : 100);

        // 로그인 유지: 쿠키를 기기에 남긴다 (사용자가 Splice에서 로그아웃하면 지워진다)
        final CookieManager cookies = CookieManager.getInstance();
        cookies.setAcceptCookie (true);
        cookies.setAcceptThirdPartyCookies (view, true);

        view.setWebChromeClient (new WebChromeClient());
        view.setWebViewClient (new WebViewClient()
        {
            @Override
            public boolean shouldOverrideUrlLoading (WebView v, WebResourceRequest request)
            {
                final Uri uri = request.getUrl();
                final String scheme = uri.getScheme();
                if ("http".equals (scheme) || "https".equals (scheme))
                    return false;
                // mailto: 같은 것은 다른 앱으로
                try
                {
                    v.getContext().startActivity (new Intent (Intent.ACTION_VIEW, uri).addFlags (Intent.FLAG_ACTIVITY_NEW_TASK));
                }
                catch (Exception ignored) {}
                return true;
            }

            @Override
            public void onPageFinished (WebView v, String url)
            {
                v.evaluateJavascript (HOOK_JS, null);
                CookieManager.getInstance().flush();
            }
        });

        view.addJavascriptInterface (new Object()
        {
            @JavascriptInterface
            public void save (String name, String base64)
            {
                try
                {
                    final int comma = base64.indexOf (',');
                    writeFile (name, Base64.decode (comma >= 0 ? base64.substring (comma + 1) : base64, Base64.DEFAULT));
                }
                catch (Exception e)
                {
                    events.add ("err:" + e.getMessage());
                }
            }

            @JavascriptInterface
            public void fail (String message) { events.add ("err:" + message); }
        }, "PulseSplice");

        view.setDownloadListener ((url, userAgent, contentDisposition, mimeType, length) ->
        {
            final String guessed = URLUtil.guessFileName (url, contentDisposition, mimeType);
            if (url.startsWith ("blob:"))
            {
                events.add ("start:" + guessed);
                final String js = "(function(){var u=" + quote (url) + ";var n=(window.__pulseNames&&window.__pulseNames[u])||" + quote (guessed) + ";"
                                + "fetch(u).then(function(r){return r.blob();}).then(function(b){var f=new FileReader();"
                                + "f.onloadend=function(){PulseSplice.save(n,f.result);};f.readAsDataURL(b);})"
                                + ".catch(function(e){PulseSplice.fail(String(e));});})();";
                view.evaluateJavascript (js, null);
            }
            else if (url.startsWith ("data:"))
            {
                try
                {
                    writeFile (guessed, Base64.decode (url.substring (url.indexOf (',') + 1), Base64.DEFAULT));
                }
                catch (Exception e)
                {
                    events.add ("err:" + e.getMessage());
                }
            }
            else
            {
                events.add ("start:" + guessed);
                final String cookie = CookieManager.getInstance().getCookie (url);
                new Thread (() -> download (url, userAgent, cookie, guessed), "SpliceDownload").start();
            }
        });

        view.loadUrl (HOME);
        return view;
    }

    public static void setCompact (WebView view, boolean compact)
    {
        view.getSettings().setTextZoom (compact ? 85 : 100);
    }

    public static void goHome (WebView view) { view.loadUrl (HOME); }

    public static boolean goBack (WebView view)
    {
        if (! view.canGoBack())
            return false;
        view.goBack();
        return true;
    }

    public static void reload (WebView view) { view.reload(); }

    public static String currentUrl (WebView view)
    {
        final String u = view.getUrl();
        return u != null ? u : "";
    }

    private static String quote (String s)
    {
        return "'" + s.replace ("\\", "\\\\").replace ("'", "\\'") + "'";
    }

    private static void download (String address, String userAgent, String cookie, String name)
    {
        HttpURLConnection c = null;
        try
        {
            c = (HttpURLConnection) new URL (address).openConnection();
            if (cookie != null)
                c.setRequestProperty ("Cookie", cookie);
            if (userAgent != null)
                c.setRequestProperty ("User-Agent", userAgent);
            c.setInstanceFollowRedirects (true);
            c.setConnectTimeout (15000);
            c.setReadTimeout (30000);
            final int status = c.getResponseCode();
            if (status / 100 != 2)
            {
                events.add ("err:HTTP " + status);
                return;
            }
            final String disposition = c.getHeaderField ("Content-Disposition");
            final String finalName = disposition != null ? URLUtil.guessFileName (address, disposition, c.getContentType()) : name;
            try (InputStream in = c.getInputStream())
            {
                writeStream (finalName, in);
            }
        }
        catch (Exception e)
        {
            events.add ("err:" + e.getMessage());
        }
        finally
        {
            if (c != null)
                c.disconnect();
        }
    }

    private static void writeFile (String name, byte[] data) throws Exception
    {
        writeStream (name, new java.io.ByteArrayInputStream (data));
    }

    /** .part로 받아 다 받은 뒤 이름을 바꾼다 (받는 도중의 파일이 샘플 목록에 보이지 않게). */
    private static synchronized void writeStream (String name, InputStream in) throws Exception
    {
        String safe = name.replaceAll ("[\\\\/:*?\"<>|]", "_").trim();
        if (safe.isEmpty())
            safe = "splice_sample.wav";
        if (! safe.contains ("."))
            safe += ".wav";

        File target = new File (folder, safe);
        final String stem = safe.substring (0, safe.lastIndexOf ('.'));
        final String ext = safe.substring (safe.lastIndexOf ('.'));
        for (int i = 2; target.exists(); ++i)
            target = new File (folder, stem + " (" + i + ")" + ext);

        final File part = new File (folder, "." + target.getName() + ".part");
        try (OutputStream out = new FileOutputStream (part))
        {
            final byte[] buffer = new byte[64 * 1024];
            int n;
            while ((n = in.read (buffer)) > 0)
                out.write (buffer, 0, n);
        }
        if (! part.renameTo (target))
            throw new Exception ("could not save " + target.getName());

        // zip(팩)이면 네이티브 쪽이 풀어서 넣는다
        events.add ("ok:" + target.getAbsolutePath());
    }
}
