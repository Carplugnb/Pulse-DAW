package com.winlator.widget;

import android.annotation.SuppressLint;
import android.content.Context;
import android.opengl.GLSurfaceView;
import android.view.ViewGroup;
import android.widget.FrameLayout;

import com.winlator.renderer.GLContextEpoch;
import com.winlator.renderer.GLRenderer;
import com.winlator.xserver.XServer;

import java.util.concurrent.ConcurrentLinkedQueue;

@SuppressLint("ViewConstructor")
public class XServerView extends GLSurfaceView {
    private final GLRenderer renderer;
    private final ConcurrentLinkedQueue<Runnable> cleanUps = new ConcurrentLinkedQueue<>();
    private volatile boolean glThreadAlive = true;

    public XServerView(Context context, XServer xServer) {
        super(context);
        setLayoutParams(new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        setEGLContextClientVersion(3);
        setEGLConfigChooser(8, 8, 8, 8, 0, 0);
        setPreserveEGLContextOnPause(true);
        // Pulse: 앱 화면도 GPU(SurfaceView)로 그린다. 두 화면이 함께 붙어 있어도 플러그인 화면이 위에 보이게 (창에 붙기 전에만 정할 수 있다)
        setZOrderMediaOverlay(true);
        renderer = new GLRenderer(this, xServer);
        setRenderer(renderer);
        setRenderMode(RENDERMODE_WHEN_DIRTY);
    }

    public GLRenderer getRenderer() {
        return renderer;
    }

    /**
     * Pulse: GL 자원 정리는 그리는 스레드에서. 화면을 떼면 그 스레드가 끝나 맡긴 일이 버려지므로 (창 그림이 메모리에 남았다)
     * 그때는 그 자리에서 정리한다. GL 쪽 번호는 컨텍스트와 함께 이미 사라졌다.
     */
    public void cleanUp(Runnable r) {
        cleanUps.add(r);
        if (glThreadAlive) queueEvent(this::runCleanUps);
        else runCleanUps();
    }

    private void runCleanUps() {
        for (Runnable r; (r = cleanUps.poll()) != null; ) r.run();
    }

    @Override
    protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        glThreadAlive = true;
    }

    @Override
    protected void onDetachedFromWindow() {
        super.onDetachedFromWindow(); // 그리는 스레드가 끝나길 기다린다
        glThreadAlive = false;
        GLContextEpoch.next();
        runCleanUps();
    }
}
