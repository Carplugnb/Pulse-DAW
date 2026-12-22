// 시험 신스의 OpenGL 그림 칸 (Windows 만): 세모 하나를 색을 섞어 그린다.
//
// OpenGL 로만 그리는 플러그인(Vital · Arturia · Kilohearts 등)은 Direct2D · Direct3D 와 다른 길로 간다:
// opengl32 → Wine 의 EGL → 런타임 묶음의 Mesa(CPU 로 그림) → 앱 안 X 서버. 그 길이 되는지 이 칸으로 본다.
#include "GlPanel.h"

#ifdef _WIN32
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <GL/gl.h>
 #pragma comment (lib, "opengl32.lib")
 #pragma comment (lib, "user32.lib")
 #pragma comment (lib, "gdi32.lib")

namespace
{
struct GlPanel
{
    HDC dc = nullptr;
    HGLRC context = nullptr;
    int taps = 0;

    /** 창마다 한 번. 못 만들면 false (까맣게 남는다). */
    bool prepare (HWND hwnd)
    {
        if (context != nullptr)
            return true;
        if (dc == nullptr)
            dc = GetDC (hwnd); // CS_OWNDC: 창과 함께 산다
        PIXELFORMATDESCRIPTOR format {};
        format.nSize = sizeof (format);
        format.nVersion = 1;
        format.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
        format.iPixelType = PFD_TYPE_RGBA;
        format.cColorBits = 32;
        const auto chosen = ChoosePixelFormat (dc, &format);
        if (chosen == 0 || ! SetPixelFormat (dc, chosen, &format))
            return false;
        context = wglCreateContext (dc);
        return context != nullptr;
    }

    void draw (HWND hwnd)
    {
        if (! prepare (hwnd) || ! wglMakeCurrent (dc, context))
            return;
        RECT rc {};
        GetClientRect (hwnd, &rc);
        glViewport (0, 0, rc.right - rc.left, rc.bottom - rc.top);
        glClearColor (0.12f, 0.12f, 0.14f, 1.0f);
        glClear (GL_COLOR_BUFFER_BIT);
        const auto odd = (taps % 2) != 0; // 톡 하면 색이 바뀐다
        glBegin (GL_TRIANGLES);
        glColor3f (1.0f, odd ? 0.8f : 0.1f, 0.1f);
        glVertex2f (-0.98f, -0.95f);
        glColor3f (0.1f, 1.0f, odd ? 0.9f : 0.1f);
        glVertex2f (0.98f, -0.95f);
        glColor3f (odd ? 0.9f : 0.1f, 0.2f, 1.0f);
        glVertex2f (0.0f, 0.95f);
        glEnd();
        SwapBuffers (dc);
        wglMakeCurrent (nullptr, nullptr);
    }

    ~GlPanel()
    {
        if (context != nullptr)
            wglDeleteContext (context);
    }
};

LRESULT CALLBACK glPanelProc (HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    auto* panel = reinterpret_cast<GlPanel*> (GetWindowLongPtrW (hwnd, GWLP_USERDATA));
    if (panel != nullptr)
    {
        switch (msg)
        {
            case WM_ERASEBKGND:
                return 1;
            case WM_LBUTTONDOWN:
                ++panel->taps;
                InvalidateRect (hwnd, nullptr, FALSE);
                return 0;
            case WM_PAINT:
                panel->draw (hwnd);
                ValidateRect (hwnd, nullptr);
                return 0;
            case WM_NCDESTROY:
                SetWindowLongPtrW (hwnd, GWLP_USERDATA, 0);
                delete panel;
                break;
            default:
                break;
        }
    }
    return DefWindowProcW (hwnd, msg, wp, lp);
}
} // namespace

void* pdCreateGlPanel()
{
    static const wchar_t* const className = L"PDTestGlPanel";
    HMODULE module = nullptr;
    GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR) &glPanelProc, &module);
    WNDCLASSW wc {};
    wc.style = CS_OWNDC | CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = glPanelProc;
    wc.hInstance = module;
    wc.hCursor = LoadCursor (nullptr, IDC_ARROW);
    wc.lpszClassName = className;
    RegisterClassW (&wc); // 이미 있으면 실패하지만 그대로 쓸 수 있다
    auto hwnd = CreateWindowExW (0, className, L"", WS_POPUP, 0, 0, 16, 16, nullptr, nullptr, module, nullptr);
    if (hwnd != nullptr)
        SetWindowLongPtrW (hwnd, GWLP_USERDATA, (LONG_PTR) new GlPanel());
    return hwnd;
}
#endif
