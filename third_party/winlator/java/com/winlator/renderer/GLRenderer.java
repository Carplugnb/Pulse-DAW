package com.winlator.renderer;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.opengl.EGL14;
import android.opengl.GLES20;
import android.opengl.GLSurfaceView;

import androidx.core.graphics.ColorUtils;

import com.pocketdaw.app.R;
import com.winlator.core.Bitmask;
import com.winlator.core.Callback;
import com.winlator.core.GPUHelper;
import com.winlator.core.ImageUtils;
import com.winlator.math.Mathf;
import com.winlator.math.XForm;
import com.winlator.renderer.material.CursorMaterial;
import com.winlator.renderer.material.ScreenMaterial;
import com.winlator.renderer.material.WindowMaterial;
import com.winlator.widget.XServerView;
import com.winlator.xserver.Cursor;
import com.winlator.xserver.Decoration;
import com.winlator.xserver.Drawable;
import com.winlator.xserver.ChildDrawable;
import com.winlator.xserver.Pointer;
import com.winlator.xserver.ScreenInfo;
import com.winlator.xserver.Window;
import com.winlator.xserver.WindowAttributes;
import com.winlator.xserver.WindowManager;
import com.winlator.xserver.XLock;
import com.winlator.xserver.XServer;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.IntBuffer;
import java.util.ArrayList;

import javax.microedition.khronos.egl.EGLConfig;
import javax.microedition.khronos.opengles.GL10;

public class GLRenderer implements GLSurfaceView.Renderer, WindowManager.OnWindowModificationListener, Pointer.OnPointerMotionListener {
    public final XServerView xServerView;
    private final XServer xServer;
    protected final VertexAttribute quadVertices = new VertexAttribute("position", 2);
    private final float[] tmpXForm1 = XForm.getInstance();
    private final float[] tmpXForm2 = XForm.getInstance();
    private final CursorMaterial cursorMaterial = new CursorMaterial();
    private final WindowMaterial windowMaterial = new WindowMaterial();
    public final ViewTransformation viewTransformation = new ViewTransformation();
    private final Drawable rootCursorDrawable;
    private final ArrayList<RenderableWindow> renderableWindows = new ArrayList<>();
    private boolean forceWindowsFullscreen;
    private boolean fullscreen = false;
    private boolean toggleFullscreen = false;
    protected volatile boolean viewportNeedsUpdate = true; // Pulse: UI 스레드도 바꾼다 (키워 보기)
    private boolean cursorVisible = true;
    private float cursorScale = 1.0f;
    private int cursorBackColor = 0xffffff;
    private int cursorForeColor = 0x000000;
    private boolean screenOffsetYRelativeToCursor = false;
    private float magnifierZoom = 1.0f;
    protected short surfaceWidth;
    protected short surfaceHeight;
    public final EffectComposer effectComposer = new EffectComposer(this);

    public GLRenderer(XServerView xServerView, XServer xServer) {
        this.xServerView = xServerView;
        this.xServer = xServer;
        rootCursorDrawable = createRootCursorDrawable();

        quadVertices.put(new float[]{
            0.0f, 0.0f,
            0.0f, 1.0f,
            1.0f, 0.0f,
            1.0f, 1.0f
        });

        xServer.windowManager.addOnWindowModificationListener(this);
        xServer.pointer.addOnPointerMotionListener(this);
    }

    @Override
    public void onSurfaceCreated(GL10 gl, EGLConfig config) {
        // Pulse: 화면을 (다시) 붙였다. 예전 GL 번호는 버리고, 이미 떠 있는 창들로 그릴 목록을 만든다.
        // 목록은 창이 바뀔 때만 새로 만들어서, 플러그인 창이 먼저 뜨고 화면이 나중에 붙으면 끝까지 비어 있었다 (까만 화면)
        GLContextEpoch.next();
        GPUHelper.setGlobalEGLContext();
        updateScene();
        viewportNeedsUpdate = true;

        GLES20.glFrontFace(GLES20.GL_CCW);
        GLES20.glDisable(GLES20.GL_CULL_FACE);

        GLES20.glDisable(GLES20.GL_DEPTH_TEST);
        GLES20.glDepthMask(false);

        GLES20.glEnable(GLES20.GL_BLEND);
        GLES20.glBlendFunc(GLES20.GL_SRC_ALPHA, GLES20.GL_ONE_MINUS_SRC_ALPHA);
        GLES20.glClearColor(0.0f, 0.0f, 0.0f, 0.0f);

        EGL14.eglSwapInterval(EGL14.eglGetCurrentDisplay(), 0);
    }

    // Pulse: 화면 전체 대신 왼쪽 위의 한 칸(플러그인 창)만 보여 준다 (0 이면 화면 전체)
    private volatile int contentWidth = 0, contentHeight = 0;
    // 지금 보이는 칸: 플러그인이 띄운 대화 상자 · 메뉴가 칸 밖으로 나가면 그동안만 넓어진다 (안 보이는 대화 상자에 막히지 않게)
    private volatile int shownWidth = 0, shownHeight = 0;

    public void setContentRegion(int width, int height) {
        contentWidth = width;
        contentHeight = height;
        xServerView.queueEvent(() -> {
            try (XLock lock = xServer.lock(XServer.Lockable.WINDOW_MANAGER, XServer.Lockable.DRAWABLE_MANAGER)) {
                updateShownRegion();
            }
        });
        xServerView.requestRender();
    }

    /** 말풍선 도움말처럼 작은 창은 보이는 칸을 바꾸지 않는다. */
    private static boolean isBigEnoughToFollow(Window window) {
        return window.isRenderable() && window.getWidth() >= 80 && window.getHeight() >= 48;
    }

    private void updateShownRegion() {
        int width = contentWidth, height = contentHeight;
        if (width > 0 && height > 0) {
            // 플러그인 창은 늘 왼쪽 위에 있다: 떠 있으면 그 크기를 따른다 (플러그인이 제 화면을 줄여도 빈 자리가 남지 않게)
            for (Window window : xServer.windowManager.rootWindow.getChildren()) {
                if (isBigEnoughToFollow(window) && window.getX() == 0 && window.getY() == 0) {
                    width = height = 0;
                    break;
                }
            }
            for (Window window : xServer.windowManager.rootWindow.getChildren()) {
                if (!isBigEnoughToFollow(window)) continue;
                width = Math.max(width, Math.min(xServer.screenInfo.width, window.getX() + window.getWidth()));
                height = Math.max(height, Math.min(xServer.screenInfo.height, window.getY() + window.getHeight()));
            }
        }
        if (width == shownWidth && height == shownHeight) return;
        shownWidth = width;
        shownHeight = height;
        if (surfaceWidth > 0) updateViewTransformation();
        viewportNeedsUpdate = true;
    }

    /** Pulse: 지금 그림을 한 번 그려 읽는다 (GL 스레드에서, 시험용). [w, h, RGBA...] */
    public int[] readFrame() {
        if (surfaceWidth <= 0 || surfaceHeight <= 0) return null;
        viewportNeedsUpdate = true;
        drawFrame();
        int w = viewTransformation.viewWidth, h = viewTransformation.viewHeight;
        if (w <= 0 || h <= 0) return null;
        java.nio.ByteBuffer buf = java.nio.ByteBuffer.allocateDirect(w * h * 4).order(java.nio.ByteOrder.nativeOrder());
        GLES20.glReadPixels(viewTransformation.viewOffsetX, viewTransformation.viewOffsetY, w, h, GLES20.GL_RGBA, GLES20.GL_UNSIGNED_BYTE, buf);
        int[] out = new int[2 + w * h];
        out[0] = w; out[1] = h;
        buf.asIntBuffer().get(out, 2, w * h);
        return out;
    }

    // Pulse: 키워 보기. 배율(1 = 칸에 맞춤)과, 보기 칸의 가운데에 오는 자리 (플러그인 창 전체를 1 로). UI 스레드가 바꾼다
    private volatile float zoom = 1.0f, focusX = 0.5f, focusY = 0.5f;
    private static final float MAX_ZOOM = 5.0f;
    // 지금 그리는 자리 [x, y, 너비, 높이] (X 화면 좌표)
    private volatile float[] region = {0, 0, 1, 1};

    public float getZoom() { return zoom; }
    public float[] getView() { return new float[]{zoom, focusX, focusY}; }

    public void setView(float newZoom, float x, float y) {
        zoom = Mathf.clamp(newZoom, 1.0f, MAX_ZOOM);
        focusX = x;
        focusY = y;
        if (surfaceWidth > 0 && surfaceHeight > 0) {
            updateViewTransformation(); // 다음 손가락 움직임이 바로 이 자리를 기준으로 삼게
            viewportNeedsUpdate = true;
        }
        xServerView.requestRender();
    }

    /** 배율을 바꾼다. 보기 칸의 (vx, vy) 아래에 있던 것은 그 자리에 남는다. */
    public void zoomAt(float newZoom, float vx, float vy) {
        if (surfaceWidth <= 0 || surfaceHeight <= 0) return;
        final float[] p = contentAt(vx, vy);
        final float z = Mathf.clamp(newZoom, 1.0f, MAX_ZOOM), scale = fitScale() * z;
        setView(z, (p[0] + (surfaceWidth * 0.5f - vx) / scale) / getContentWidth(), (p[1] + (surfaceHeight * 0.5f - vy) / scale) / getContentHeight());
    }

    /** 키운 화면을 손가락을 따라 옮긴다 (보기 칸 화소). */
    public void panBy(float dx, float dy) {
        if (surfaceWidth <= 0 || surfaceHeight <= 0) return;
        final float[] r = region;
        final float scale = fitScale() * zoom;
        setView(zoom, (r[0] + r[2] * 0.5f - dx / scale) / getContentWidth(), (r[1] + r[3] * 0.5f - dy / scale) / getContentHeight());
    }

    private float[] contentAt(float vx, float vy) {
        final float[] r = region;
        final ViewTransformation t = viewTransformation;
        final float fx = t.viewWidth > 0 ? (vx - t.viewOffsetX) / t.viewWidth : 0, fy = t.viewHeight > 0 ? (vy - t.viewOffsetY) / t.viewHeight : 0;
        return new float[]{r[0] + fx * r[2], r[1] + fy * r[3]};
    }

    /** 보기 칸의 자리가 X 화면의 어디인가. 키운 채 노브를 끌다 칸 밖으로 나가도 이어지게, 보이는 자리가 아니라 창 전체로 막는다. */
    public float[] toScreen(float vx, float vy) {
        final float[] p = contentAt(vx, vy);
        return new float[]{Mathf.clamp(p[0], 0, getContentWidth() - 1), Mathf.clamp(p[1], 0, getContentHeight() - 1)};
    }

    private float fitScale() {
        return Math.min((float)surfaceWidth / getContentWidth(), (float)surfaceHeight / getContentHeight());
    }

    /** 한 방향에서, 보이는 길이의 가운데가 있을 수 있는 범위로 막는다. */
    private static float keepInside(float centre, float shown, float whole) {
        return Math.max(shown * 0.5f, Math.min(whole - shown * 0.5f, centre));
    }

    public int getContentWidth() { return shownWidth > 0 ? shownWidth : xServer.screenInfo.width; }
    public int getContentHeight() { return shownHeight > 0 ? shownHeight : xServer.screenInfo.height; }

    private void updateViewTransformation() {
        final float scale = fitScale() * zoom, whole = getContentWidth(), tall = getContentHeight();
        final float w = Math.min(whole, surfaceWidth / scale), h = Math.min(tall, surfaceHeight / scale);
        final float x = keepInside(focusX * whole, w, whole), y = keepInside(focusY * tall, h, tall);
        focusX = x / whole;
        focusY = y / tall;
        region = new float[]{x - w * 0.5f, y - h * 0.5f, w, h};
        viewTransformation.update(surfaceWidth, surfaceHeight, w, h);
    }

    @Override
    public void onSurfaceChanged(GL10 gl, int width, int height) {
        surfaceWidth = (short)width;
        surfaceHeight = (short)height;
        updateViewTransformation();
        viewportNeedsUpdate = true;
    }

    @Override
    public void onDrawFrame(GL10 gl) {
        if (toggleFullscreen) {
            fullscreen = !fullscreen;
            toggleFullscreen = false;
            viewportNeedsUpdate = true;
        }

        if (effectComposer.hasEffects()) {
            effectComposer.render();
        }
        else drawFrame();
    }

    protected void drawFrame() {
        if (viewportNeedsUpdate) {
            if (fullscreen) {
                GLES20.glViewport(0, 0, surfaceWidth, surfaceHeight);
            }
            else GLES20.glViewport(viewTransformation.viewOffsetX, viewTransformation.viewOffsetY, viewTransformation.viewWidth, viewTransformation.viewHeight);
            viewportNeedsUpdate = false;
        }

        GLES20.glClear(GLES20.GL_COLOR_BUFFER_BIT);

        float pointerX = 0;
        float pointerY = 0;
        float magnifierZoom = !screenOffsetYRelativeToCursor ? this.magnifierZoom : 1.0f;

        if (magnifierZoom != 1.0f) {
            pointerX = Mathf.clamp(xServer.pointer.getX() * magnifierZoom - xServer.screenInfo.width * 0.5f, 0, xServer.screenInfo.width * Math.abs(1.0f - magnifierZoom));
        }

        if (screenOffsetYRelativeToCursor || magnifierZoom != 1.0f) {
            float scaleY = magnifierZoom != 1.0f ? Math.abs(1.0f - magnifierZoom) : 0.5f;
            float offsetY = xServer.screenInfo.height * (screenOffsetYRelativeToCursor ? 0.25f : 0.5f);
            pointerY = Mathf.clamp(xServer.pointer.getY() * magnifierZoom - offsetY, 0, xServer.screenInfo.height * scaleY);
        }

        XForm.makeTransform(tmpXForm2, -pointerX, -pointerY, magnifierZoom, magnifierZoom, 0);
        if ((shownWidth > 0 && shownHeight > 0) || zoom > 1.0f) {
            // 지금 보이는 자리 (키웠으면 그 일부) 가 보기 칸 전체가 되게 늘린다
            final float[] r = region;
            final float sx = xServer.screenInfo.width / r[2], sy = xServer.screenInfo.height / r[3];
            XForm.makeTransform(tmpXForm2, -r[0] * sx, -r[1] * sy, sx, sy, 0);
        }

        renderWindows();
        if (cursorVisible) renderCursor();
    }

    @Override
    public void onMapWindow(Window window) {
        xServerView.queueEvent(this::updateScene);
        xServerView.requestRender();
    }

    @Override
    public void onUnmapWindow(Window window) {
        xServerView.queueEvent(this::updateScene);
        xServerView.requestRender();
    }

    @Override
    public void onChangeWindowZOrder(Window window) {
        xServerView.queueEvent(this::updateScene);
        xServerView.requestRender();
    }

    @Override
    public void onUpdateWindowContent(Window window) {
        xServerView.requestRender();
    }

    @Override
    public void onUpdateWindowGeometry(final Window window, boolean resized) {
        if (resized) {
            xServerView.queueEvent(this::updateScene);
        }
        else {
            xServerView.queueEvent(() -> {
                updateWindowPosition(window);
                if (window.getParent() != xServer.windowManager.rootWindow) return;
                try (XLock lock = xServer.lock(XServer.Lockable.WINDOW_MANAGER, XServer.Lockable.DRAWABLE_MANAGER)) {
                    updateShownRegion();
                }
            });
        }
        xServerView.requestRender();
    }

    @Override
    public void onUpdateWindowAttributes(Window window, Bitmask mask) {
        if (mask.isSet(WindowAttributes.FLAG_CURSOR)) xServerView.requestRender();
    }

    @Override
    public void onPointerMove(short x, short y) {
        xServerView.requestRender();
    }

    private void renderCursorDrawable(Drawable drawable, int x, int y) {
        synchronized (drawable.renderLock) {
            Texture texture = drawable.getTexture();
            texture.updateFromDrawable();

            XForm.set(tmpXForm1, x, y, drawable.width * cursorScale, drawable.height * cursorScale);
            XForm.multiply(tmpXForm1, tmpXForm1, tmpXForm2);

            cursorMaterial.setUniformColor(cursorMaterial.uniforms.backColor, cursorBackColor);
            cursorMaterial.setUniformColor(cursorMaterial.uniforms.foreColor, cursorForeColor);

            GLES20.glActiveTexture(GLES20.GL_TEXTURE0);
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, texture.getTextureId());
            cursorMaterial.setUniformInt(cursorMaterial.uniforms.texture, 0);
            cursorMaterial.setUniformFloatArray(cursorMaterial.uniforms.xform, tmpXForm1);
            GLES20.glDrawArrays(GLES20.GL_TRIANGLE_STRIP, 0, quadVertices.count());
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, 0);
        }
    }

    private void renderWindowDrawable(Drawable drawable, int x, int y, boolean transparent, FullscreenTransformation fullscreenTransformation) {
        synchronized (drawable.renderLock) {
            Texture texture = drawable.getTexture();
            texture.updateFromDrawable();

            if (fullscreenTransformation != null) {
                XForm.set(tmpXForm1, fullscreenTransformation.x, fullscreenTransformation.y, fullscreenTransformation.width, fullscreenTransformation.height);
            }
            else XForm.set(tmpXForm1, x, y, drawable.width, drawable.height);

            XForm.multiply(tmpXForm1, tmpXForm1, tmpXForm2);
            GLES20.glActiveTexture(GLES20.GL_TEXTURE0);
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, texture.getTextureId());
            windowMaterial.setUniformInt(windowMaterial.uniforms.texture, 0);
            windowMaterial.setUniformFloat(windowMaterial.uniforms.noAlpha, !transparent ? 1.0f : 0.0f);
            windowMaterial.setUniformFloatArray(windowMaterial.uniforms.xform, tmpXForm1);
            windowMaterial.setUniformBool(windowMaterial.uniforms.flipY, texture.isFlipY());

            GLES20.glDrawArrays(GLES20.GL_TRIANGLE_STRIP, 0, quadVertices.count());
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, 0);

            for (ChildDrawable child : drawable.getChildDrawables()) {
                Drawable content = child.resolve(xServer);
                if (content != null) renderWindowDrawable(content, x + child.x, y + child.y, transparent, fullscreenTransformation);
            }
        }
    }

    private void renderWindows() {
        windowMaterial.use();
        windowMaterial.setUniformVec2(windowMaterial.uniforms.viewSize, xServer.screenInfo.width, xServer.screenInfo.height);
        quadVertices.bind(windowMaterial.programId);

        try (XLock lock = xServer.lock(XServer.Lockable.DRAWABLE_MANAGER)) {
            for (RenderableWindow window : renderableWindows) {
                if (!window.content.isOffscreenStorage()) {
                    renderWindowDrawable(window.content, window.rootX, window.rootY, window.transparent, window.fullscreenTransformation);
                }
            }
        }

        quadVertices.disable();
    }

    private void renderCursor() {
        cursorMaterial.use();
        cursorMaterial.setUniformVec2(cursorMaterial.uniforms.viewSize, xServer.screenInfo.width, xServer.screenInfo.height);
        quadVertices.bind(cursorMaterial.programId);

        try (XLock lock = xServer.lock(XServer.Lockable.DRAWABLE_MANAGER)) {
            Window pointWindow = xServer.inputDeviceManager.getPointWindow();
            Cursor cursor = pointWindow != null ? pointWindow.attributes.getCursor() : null;
            short x = xServer.pointer.getClampedX();
            short y = xServer.pointer.getClampedY();

            if (cursor != null) {
                if (cursor.isVisible()) renderCursorDrawable(cursor.cursorImage, x - cursor.hotSpotX, y - cursor.hotSpotY);
            }
            else renderCursorDrawable(rootCursorDrawable, x, y);
        }

        quadVertices.disable();
    }

    public void toggleFullscreen() {
        toggleFullscreen = true;
        xServerView.requestRender();
    }

    private Drawable createRootCursorDrawable() {
        Context context = xServerView.getContext();
        BitmapFactory.Options options = new BitmapFactory.Options();
        options.inScaled = false;
        Bitmap bitmap = BitmapFactory.decodeResource(context.getResources(), R.drawable.cursor, options);
        return Drawable.fromBitmap(bitmap);
    }

    /** Pulse: 지금 그리는 창 목록 (시험용). */
    public String describeScene() {
        StringBuilder sb = new StringBuilder("scene");
        for (RenderableWindow w : renderableWindows) {
            sb.append(" [").append(w.content.width).append('x').append(w.content.height).append('+').append(w.rootX).append('+').append(w.rootY);
            if (w.content.isOffscreenStorage()) sb.append(" off");
            if (w.transparent) sb.append(" transparent");
            sb.append(']');
        }
        return sb.append(", showing ").append(getContentWidth()).append('x').append(getContentHeight()).append(" x").append(zoom).append(", surface ").append(surfaceWidth).append('x').append(surfaceHeight).append(", context ").append(GLContextEpoch.current()).toString();
    }

    private void updateScene() {
        try (XLock lock = xServer.lock(XServer.Lockable.WINDOW_MANAGER, XServer.Lockable.DRAWABLE_MANAGER)) {
            renderableWindows.clear();
            collectRenderableWindows(xServer.windowManager.rootWindow, xServer.windowManager.rootWindow.getX(), xServer.windowManager.rootWindow.getY());
            updateShownRegion();
        }
    }

    private void collectRenderableWindows(Window window, int x, int y) {
        if (!window.isRenderable()) return;
        if (window != xServer.windowManager.rootWindow && window.attributes.isViewable()) {
            Window parent = window.getParent();
            boolean transparent = window.attributes.isTransparent() || parent.attributes.isTransparent() || parent.isLayered() || window.isLayered();

            if (forceWindowsFullscreen) {
                short width = window.getWidth();
                short height = window.getHeight();
                FullscreenTransformation fullscreenTransformation = null;

                boolean inBounds = width >= ScreenInfo.MIN_WIDTH && height >= ScreenInfo.MIN_HEIGHT && width < xServer.screenInfo.width && height < xServer.screenInfo.height;
                if (window.getType() == Window.Type.NORMAL && inBounds && window.hasNoDecorations()) {
                    fullscreenTransformation = window.getFullscreenTransformation();
                    if (fullscreenTransformation == null) window.setFullscreenTransformation(fullscreenTransformation = new FullscreenTransformation(window));
                    fullscreenTransformation.update(xServer.screenInfo, window.getWidth(), window.getHeight());

                    if (parent != xServer.windowManager.rootWindow && parent.getChildCount() == 1 && parent.hasDecoration(Decoration.BORDER) && parent.hasDecoration(Decoration.TITLE)) {
                        FullscreenTransformation parentFullscreenTransformation = parent.getFullscreenTransformation();
                        if (parentFullscreenTransformation == null) parent.setFullscreenTransformation(parentFullscreenTransformation = new FullscreenTransformation(parent));
                        parentFullscreenTransformation.update(xServer.screenInfo, parent.getWidth(), parent.getHeight());

                        removeRenderableWindow(parent);
                    }
                    else parent.setFullscreenTransformation(null);
                }
                else window.setFullscreenTransformation(null);

                renderableWindows.add(new RenderableWindow(window.getContent(), x, y, transparent, fullscreenTransformation));
            }
            else renderableWindows.add(new RenderableWindow(window.getContent(), x, y, transparent, null));
        }

        for (Window child : window.getChildren()) {
            collectRenderableWindows(child, child.getX() + x, child.getY() + y);
        }
    }

    private void removeRenderableWindow(Window window) {
        for (int i = 0; i < renderableWindows.size(); i++) {
            if (renderableWindows.get(i).content == window.getContent()) {
                renderableWindows.remove(i);
                break;
            }
        }
    }

    private void updateWindowPosition(Window window) {
        for (RenderableWindow renderableWindow : renderableWindows) {
            if (renderableWindow.content == window.getContent()) {
                renderableWindow.rootX = window.getRootX();
                renderableWindow.rootY = window.getRootY();
                break;
            }
        }
    }

    public void setCursorVisible(boolean cursorVisible) {
        this.cursorVisible = cursorVisible;
        xServerView.requestRender();
    }

    public boolean isCursorVisible() {
        return cursorVisible;
    }

    public float getCursorScale() {
        return cursorScale;
    }

    public void setCursorScale(float cursorScale) {
        this.cursorScale = cursorScale;
    }

    public int getCursorColor() {
        return cursorBackColor;
    }

    public void setCursorColor(int cursorColor) {
        this.cursorBackColor = cursorColor;
        this.cursorForeColor = ColorUtils.calculateLuminance(cursorColor) < 0.5f ? 0xffffff : 0x000000;
    }

    public boolean isScreenOffsetYRelativeToCursor() {
        return screenOffsetYRelativeToCursor;
    }

    public void setScreenOffsetYRelativeToCursor(boolean screenOffsetYRelativeToCursor) {
        this.screenOffsetYRelativeToCursor = screenOffsetYRelativeToCursor;
        xServerView.requestRender();
    }

    public boolean isForceWindowsFullscreen() {
        return forceWindowsFullscreen;
    }

    public void setForceWindowsFullscreen(boolean forceWindowsFullscreen) {
        this.forceWindowsFullscreen = forceWindowsFullscreen;
    }

    public boolean isFullscreen() {
        return fullscreen;
    }

    public float getMagnifierZoom() {
        return magnifierZoom;
    }

    public void setMagnifierZoom(float magnifierZoom) {
        this.magnifierZoom = magnifierZoom;
        xServerView.requestRender();
    }

    public int[] getPixelsARGB(int x, int y, int width, int height, boolean flipY) {
        ByteBuffer pixelBuffer = ByteBuffer.allocateDirect(width * height * 4).order(ByteOrder.nativeOrder());
        GLES20.glReadPixels(x, y, width, height, GLES20.GL_RGBA, GLES20.GL_UNSIGNED_BYTE, pixelBuffer);

        IntBuffer colors = pixelBuffer.asIntBuffer();
        int[] result = new int[width * height];
        if (flipY) {
            for (int i = 0; i < height; i++) {
                colors.position((height - i - 1) * width);
                colors.get(result, i * width, width);
            }
        }
        else colors.get(result);

        for (int i = 0; i < result.length; i++) {
            result[i] = ((result[i] & 0xff00ff00)) | ((result[i] & 0x000000ff) << 16) | ((result[i] & 0x00ff0000) >> 16);
        }
        return result;
    }

    public void takeWindowScreenshot(final Drawable drawable, final Callback<Bitmap> callback) {
        xServerView.queueEvent(() -> {
            synchronized (drawable.renderLock) {
                Texture texture = drawable.getTexture();
                texture.updateFromDrawable();

                int[] framebufferSize = ImageUtils.getScaledSize(drawable.width, drawable.height, 0, 256);

                RenderTarget renderTarget = new RenderTarget();
                renderTarget.allocateFramebuffer(framebufferSize[0], framebufferSize[1]);

                GLES20.glBindFramebuffer(GLES20.GL_FRAMEBUFFER, renderTarget.getFramebuffer());
                GLES20.glViewport(0, 0, framebufferSize[0], framebufferSize[1]);
                viewportNeedsUpdate = true;
                GLES20.glClear(GLES20.GL_COLOR_BUFFER_BIT);

                ScreenMaterial material = new ScreenMaterial();
                material.use();
                material.setUniformBool(material.uniforms.flipY, texture.isFlipY());
                quadVertices.bind(material.programId);

                GLES20.glActiveTexture(GLES20.GL_TEXTURE0);
                GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, texture.getTextureId());
                material.setUniformInt(material.uniforms.screenTexture, 0);
                GLES20.glDrawArrays(GLES20.GL_TRIANGLE_STRIP, 0, quadVertices.count());
                GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, 0);
                quadVertices.disable();

                int[] colors = getPixelsARGB(0, 0, framebufferSize[0], framebufferSize[1], false);
                Bitmap bitmap = Bitmap.createBitmap(colors, framebufferSize[0], framebufferSize[1], Bitmap.Config.ARGB_8888);

                GLES20.glBindFramebuffer(GLES20.GL_FRAMEBUFFER, 0);
                renderTarget.destroy();
                material.destroy();

                callback.call(bitmap);
            }
        });
        xServerView.requestRender();
    }
}
