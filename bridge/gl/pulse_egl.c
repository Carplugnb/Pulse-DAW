/*  libEGL.so.1 (arm64 glibc): Windows 플러그인의 OpenGL 화면을 묶음 안 Mesa 로 잇는다. GPL-3.0-or-later (Pulse).

    플러그인 → opengl32.dll → Wine(win32u, 접두 설정 "UseEGL") → libEGL.so.1 → Box64 가 arm64 판(이 파일)으로 잇는다 → gl/ 의
    glvnd + Mesa(llvmpipe). 그림은 CPU 로 그려서 앱 안 X 서버에 보낸다: GLX 도 GPU 드라이버도 필요 없어서 어느 칩에서나 같다.

    Mesa 의 libEGL 을 바로 쓰지 않는 까닭:
      - Wine 이 넘기는 X11 연결(Display*)은 에뮬레이션 쪽(x86_64) libX11 의 것이라 arm64 Mesa 가 읽을 수 없다.
        여기서 같은 X 서버에 따로 연결하고, 창은 번호(XID)만 받아 쓴다 (번호는 연결이 달라도 같다).
      - 묶음의 libxcb 는 Termux 것이라 소켓을 다른 자리에서 찾는다. 앱의 X 서버(추상 소켓)에 직접 잇는다.
      - CPU 로 그리므로 1초에 30장까지만 내보낸다 (소리를 만드는 스레드의 자리를 남긴다).
    나머지 함수는 이 라이브러리가 기대는(NEEDED) libEGL_glvnd.so.1 의 것이 그대로 쓰인다. tools/make_wine_runtime.sh 가 빌드한다. */
#define _GNU_SOURCE
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <dlfcn.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#define EXPORT __attribute__((visibility("default")))
#define FRAME_NS 33000000LL

/** 진짜 libEGL (glvnd) 의 함수. */
static void* glvnd(const char* name)
{
    static void* lib;
    if (!lib)
        lib = dlopen("libEGL_glvnd.so.1", RTLD_NOW | RTLD_GLOBAL);
    return lib ? dlsym(lib, name) : NULL;
}
#define REAL(name) \
    static __typeof__(&name) real; \
    if (!real) \
        real = (__typeof__(&name))glvnd(#name)

/** DISPLAY=:N 의 앱 X 서버에 새로 연결한다 (xcb_connection_t*). 못 하면 NULL. */
static void* connectToAppScreen(void)
{
    const char* display = getenv("DISPLAY");
    int number = 0;
    if (!display || sscanf(display, ":%d", &number) != 1)
        return NULL;
    struct sockaddr_un address = { .sun_family = AF_UNIX };
    const int length = snprintf(address.sun_path + 1, sizeof(address.sun_path) - 1, "/tmp/.X11-unix/X%d", number);
    const int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0)
        return NULL;
    if (connect(fd, (struct sockaddr*)&address, offsetof(struct sockaddr_un, sun_path) + 1 + (socklen_t)length) != 0) {
        close(fd);
        return NULL;
    }
    void* xcb = dlopen("libxcb.so.1", RTLD_NOW);
    void* (*connectToFd)(int, void*) = xcb ? (void* (*)(int, void*))dlsym(xcb, "xcb_connect_to_fd") : NULL;
    int (*hasError)(void*) = xcb ? (int (*)(void*))dlsym(xcb, "xcb_connection_has_error") : NULL;
    if (!connectToFd || !hasError) {
        close(fd);
        return NULL;
    }
    void* connection = connectToFd(fd, NULL); /* fd 는 이제 xcb 의 것 */
    return connection && !hasError(connection) ? connection : NULL;
}

static EGLDisplay appDisplay(void)
{
    static EGLDisplay display = EGL_NO_DISPLAY;
    if (display == EGL_NO_DISPLAY) {
        PFNEGLGETPLATFORMDISPLAYPROC get = (PFNEGLGETPLATFORMDISPLAYPROC)glvnd("eglGetPlatformDisplay");
        void* connection = get ? connectToAppScreen() : NULL;
        if (connection)
            display = get(EGL_PLATFORM_XCB_EXT, connection, NULL);
    }
    return display;
}

EXPORT EGLDisplay EGLAPIENTRY eglGetDisplay(EGLNativeDisplayType display)
{
    (void)display;
    return appDisplay();
}

EXPORT EGLDisplay EGLAPIENTRY eglGetPlatformDisplay(EGLenum platform, void* display, const EGLAttrib* attributes)
{
    REAL(eglGetPlatformDisplay);
    if (platform == EGL_PLATFORM_X11_KHR)
        return appDisplay();
    return real ? real(platform, display, attributes) : EGL_NO_DISPLAY;
}

EXPORT EGLDisplay EGLAPIENTRY eglGetPlatformDisplayEXT(EGLenum platform, void* display, const EGLint* attributes)
{
    (void)attributes;
    return eglGetPlatformDisplay(platform, display, NULL);
}

EXPORT EGLSurface EGLAPIENTRY eglCreateWindowSurface(EGLDisplay display, EGLConfig config, EGLNativeWindowType window, const EGLint* attributes)
{
    REAL(eglCreateWindowSurface);
    if (!real)
        return EGL_NO_SURFACE;
    /* 창을 만든 연결이 우리 것이 아니라서, X 서버가 아직 그 창을 모를 수 있다: 잠깐 (0.2초까지) 기다린다 */
    for (int i = 0;; ++i) {
        const EGLSurface surface = real(display, config, window, attributes);
        if (surface != EGL_NO_SURFACE || i >= 40)
            return surface;
        nanosleep(&(struct timespec) { 0, 5000000 }, NULL);
    }
}

EXPORT EGLSurface EGLAPIENTRY eglCreatePlatformWindowSurface(EGLDisplay display, EGLConfig config, void* window, const EGLAttrib* attributes)
{
    /* X11 에서는 창 번호를 가리키는 포인터 (Xlib 은 unsigned long) */
    (void)attributes;
    return eglCreateWindowSurface(display, config, window ? (EGLNativeWindowType)*(unsigned long*)window : 0, NULL);
}

EXPORT EGLSurface EGLAPIENTRY eglCreatePlatformWindowSurfaceEXT(EGLDisplay display, EGLConfig config, void* window, const EGLint* attributes)
{
    (void)attributes;
    return eglCreatePlatformWindowSurface(display, config, window, NULL);
}

EXPORT EGLBoolean EGLAPIENTRY eglSwapBuffers(EGLDisplay display, EGLSurface surface)
{
    REAL(eglSwapBuffers);
    static __thread struct timespec last; /* 스레드마다: JUCE 는 화면마다 그리는 스레드가 따로다 */
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    if (last.tv_sec != 0) {
        const long long rest = FRAME_NS - ((now.tv_sec - last.tv_sec) * 1000000000LL + (now.tv_nsec - last.tv_nsec));
        if (rest > 0)
            nanosleep(&(struct timespec) { 0, (long)rest }, NULL);
    }
    clock_gettime(CLOCK_MONOTONIC, &last);
    return real ? real(display, surface) : EGL_FALSE;
}

EXPORT __eglMustCastToProperFunctionPointerType EGLAPIENTRY eglGetProcAddress(const char* name)
{
    REAL(eglGetProcAddress);
#define OURS(f) \
    if (strcmp(name, #f) == 0) \
        return (__eglMustCastToProperFunctionPointerType)f
    OURS(eglGetDisplay);
    OURS(eglGetPlatformDisplay);
    OURS(eglGetPlatformDisplayEXT);
    OURS(eglCreateWindowSurface);
    OURS(eglCreatePlatformWindowSurface);
    OURS(eglCreatePlatformWindowSurfaceEXT);
    OURS(eglSwapBuffers);
    OURS(eglGetProcAddress);
#undef OURS
    return real ? real(name) : NULL;
}
