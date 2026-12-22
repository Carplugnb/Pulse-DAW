// 시험 신스의 GPU 그림 칸 (Windows 만): Direct2D 창 렌더 타깃으로 그라데이션과 원을 그린다.
//
// 플러그인 화면은 그리는 길이 둘로 갈린다.
//   - 창에 바로 그리기 (VSTGUI 등): Direct2D/3D → DXVK → Vortek → 기기 GPU 드라이버. 칩마다 다를 수 있는 곳이다.
//   - JUCE 8 이후: 같은 Direct2D 를 DirectComposition 으로 붙인다. Wine 에 그 기능이 없으면 칩과 상관없이 까맣다.
// 둘을 한 화면에 두면 (위는 이 칸, 아래는 JUCE) 까만 화면이 칩 탓인지 아닌지 바로 가려진다.
#include "GpuPanel.h"

#ifdef _WIN32
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <d2d1.h>
 #pragma comment (lib, "d2d1.lib")
 #pragma comment (lib, "user32.lib")
 #pragma comment (lib, "gdi32.lib")

namespace
{
template <typename T>
void drop (T*& p)
{
    if (p != nullptr)
        p->Release();
    p = nullptr;
}

struct Panel
{
    ID2D1Factory* factory = nullptr;
    ID2D1HwndRenderTarget* target = nullptr;
    int taps = 0;

    ~Panel()
    {
        drop (target);
        drop (factory);
    }

    bool draw (HWND hwnd)
    {
        RECT rc {};
        GetClientRect (hwnd, &rc);
        const auto w = (float) (rc.right - rc.left), h = (float) (rc.bottom - rc.top);
        if (w < 1.0f || h < 1.0f)
            return true;
        if (factory == nullptr && FAILED (D2D1CreateFactory (D2D1_FACTORY_TYPE_SINGLE_THREADED, &factory)))
            return false;
        if (target == nullptr
            && FAILED (factory->CreateHwndRenderTarget (D2D1::RenderTargetProperties(),
                                                        D2D1::HwndRenderTargetProperties (hwnd, D2D1::SizeU ((UINT32) w, (UINT32) h)), &target)))
            return false;

        target->BeginDraw();
        target->SetDpi (96.0f, 96.0f);
        target->Clear (D2D1::ColorF (0x202020));

        // 톡 하면 색이 바뀐다 (손가락이 창까지 가는지 본다)
        const auto odd = (taps % 2) != 0;
        const D2D1_GRADIENT_STOP stops[] = { { 0.0f, D2D1::ColorF (odd ? 0xE5533D : 0x1E6FD9) },
                                             { 0.5f, D2D1::ColorF (odd ? 0xE8B63A : 0x2FBF71) },
                                             { 1.0f, D2D1::ColorF (odd ? 0x7A3FD1 : 0xE8B63A) } };
        ID2D1GradientStopCollection* collection = nullptr;
        ID2D1LinearGradientBrush* gradient = nullptr;
        ID2D1SolidColorBrush* white = nullptr;
        target->CreateGradientStopCollection (stops, 3, &collection);
        if (collection != nullptr)
            target->CreateLinearGradientBrush (D2D1::LinearGradientBrushProperties (D2D1::Point2F (0, 0), D2D1::Point2F (w, 0)), collection, &gradient);
        target->CreateSolidColorBrush (D2D1::ColorF (0xFFFFFF, 0.6f), &white);
        if (gradient != nullptr)
            target->FillRectangle (D2D1::RectF (8.0f, 8.0f, w - 8.0f, h - 8.0f), gradient);
        if (white != nullptr)
            for (int i = 0; i < 5; ++i)
                target->DrawEllipse (D2D1::Ellipse (D2D1::Point2F (w * ((float) i + 0.5f) / 5.0f, h * 0.5f), h * 0.25f, h * 0.25f), white, 3.0f);
        drop (white);
        drop (gradient);
        drop (collection);

        const auto hr = target->EndDraw();
        if (hr == D2DERR_RECREATE_TARGET)
        {
            drop (target);
            InvalidateRect (hwnd, nullptr, FALSE);
            return true;
        }
        return SUCCEEDED (hr);
    }
};

LRESULT CALLBACK panelProc (HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    auto* panel = reinterpret_cast<Panel*> (GetWindowLongPtrW (hwnd, GWLP_USERDATA));
    if (panel != nullptr)
    {
        switch (msg)
        {
            case WM_ERASEBKGND:
                return 1;
            case WM_SIZE:
                if (panel->target != nullptr)
                    panel->target->Resize (D2D1::SizeU (LOWORD (lp), HIWORD (lp)));
                InvalidateRect (hwnd, nullptr, FALSE);
                return 0;
            case WM_LBUTTONDOWN:
                ++panel->taps;
                InvalidateRect (hwnd, nullptr, FALSE);
                return 0;
            case WM_PAINT:
            {
                PAINTSTRUCT ps;
                auto dc = BeginPaint (hwnd, &ps);
                if (! panel->draw (hwnd))
                {
                    // Direct2D 를 못 쓴다: 한 가지 빨강으로 채워 "그렸지만 GPU 는 아님" 을 남긴다
                    auto red = CreateSolidBrush (RGB (180, 30, 30));
                    FillRect (dc, &ps.rcPaint, red);
                    DeleteObject (red);
                }
                EndPaint (hwnd, &ps);
                return 0;
            }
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

void* pdCreateGpuPanel()
{
    static const wchar_t* const className = L"PDTestGpuPanel";
    HMODULE module = nullptr;
    GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR) &panelProc, &module);
    WNDCLASSW wc {};
    wc.lpfnWndProc = panelProc;
    wc.hInstance = module;
    wc.hCursor = LoadCursor (nullptr, IDC_ARROW);
    wc.lpszClassName = className;
    RegisterClassW (&wc); // 이미 있으면 실패하지만 그대로 쓸 수 있다
    // JUCE 의 HWNDComponent 가 WS_CHILD 로 바꿔 편집 화면에 붙인다
    auto hwnd = CreateWindowExW (0, className, L"", WS_POPUP, 0, 0, 16, 16, nullptr, nullptr, module, nullptr);
    if (hwnd != nullptr)
        SetWindowLongPtrW (hwnd, GWLP_USERDATA, (LONG_PTR) new Panel());
    return hwnd;
}
#endif
