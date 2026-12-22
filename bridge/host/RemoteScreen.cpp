#include "RemoteScreen.h"

#ifdef _WIN32
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
 #include <dxgi.h>
 #include <algorithm>
 #include <cstring>

namespace remotescreen
{
namespace
{
    struct Canvas
    {
        int width = 0, height = 0;
        HDC dc = nullptr;
        HBITMAP bitmap = nullptr;
        std::uint8_t* bits = nullptr;

        bool ensure (int w, int h)
        {
            if (w == width && h == height && dc != nullptr)
                return true;
            release();
            BITMAPINFO bi {};
            bi.bmiHeader.biSize = sizeof (bi.bmiHeader);
            bi.bmiHeader.biWidth = w;
            bi.bmiHeader.biHeight = -h; // 위에서 아래로
            bi.bmiHeader.biPlanes = 1;
            bi.bmiHeader.biBitCount = 32;
            bi.bmiHeader.biCompression = BI_RGB;
            void* p = nullptr;
            dc = CreateCompatibleDC (nullptr);
            bitmap = CreateDIBSection (dc, &bi, DIB_RGB_COLORS, &p, nullptr, 0);
            if (dc == nullptr || bitmap == nullptr || p == nullptr)
            {
                release();
                return false;
            }
            SelectObject (dc, bitmap);
            bits = static_cast<std::uint8_t*> (p);
            width = w;
            height = h;
            return true;
        }

        void release()
        {
            if (dc != nullptr)
                DeleteDC (dc);
            if (bitmap != nullptr)
                DeleteObject (bitmap);
            dc = nullptr;
            bitmap = nullptr;
            bits = nullptr;
            width = height = 0;
        }
    };

    Canvas canvas, scratch;
    std::vector<std::uint8_t> previous;
    int previousWidth = 0, previousHeight = 0;

    BOOL CALLBACK collect (HWND w, LPARAM user)
    {
        DWORD pid = 0;
        GetWindowThreadProcessId (w, &pid);
        if (pid == GetCurrentProcessId() && IsWindowVisible (w) && ! IsIconic (w))
            reinterpret_cast<std::vector<HWND>*> (user)->push_back (w);
        return TRUE;
    }
}

void screenSize (int& width, int& height)
{
    width = GetSystemMetrics (SM_CXSCREEN);
    height = GetSystemMetrics (SM_CYSCREEN);
}

namespace
{
    BOOL CALLBACK collectChildren (HWND w, LPARAM user)
    {
        reinterpret_cast<std::vector<HWND>*> (user)->push_back (w);
        return TRUE;
    }

    /** 창과 하위 창을 DC 에 직접 그리게 한다 (WM_PRINTCLIENT), 화면 기준 위치로. */
    void printInto (HWND top, HDC dc, int originX, int originY)
    {
        std::vector<HWND> all { top };
        EnumChildWindows (top, collectChildren, reinterpret_cast<LPARAM> (&all));
        for (auto w : all)
        {
            if (! IsWindowVisible (w))
                continue;
            RECT r {};
            GetWindowRect (w, &r);
            POINT client { 0, 0 };
            ClientToScreen (w, &client);
            const int saved = SaveDC (dc);
            SetViewportOrgEx (dc, client.x - originX, client.y - originY, nullptr);
            IntersectClipRect (dc, 0, 0, r.right - r.left, r.bottom - r.top);
            SendMessageW (w, WM_PRINTCLIENT, (WPARAM) dc, PRF_CLIENT | PRF_ERASEBKGND);
            RestoreDC (dc, saved);
        }
    }
}

namespace
{
    using WaitFn = HRESULT (STDMETHODCALLTYPE*) (IDXGIOutput*);
    WaitFn originalWait = nullptr;
    volatile long softCalls = 0;

    HRESULT STDMETHODCALLTYPE softWaitForVBlank (IDXGIOutput* self)
    {
        InterlockedIncrement (&softCalls);
        (void) self; // 원래 함수는 쓰지 않는다: null 드라이버에서는 실패하거나 기다리지 않고 바로 돌아온다
        // 다음 1/60초 경계까지
        static LARGE_INTEGER freq {};
        if (freq.QuadPart == 0)
            QueryPerformanceFrequency (&freq);
        LARGE_INTEGER now {};
        QueryPerformanceCounter (&now);
        const auto period = freq.QuadPart / 60;
        const auto next = (now.QuadPart / period + 1) * period;
        const auto ms = (DWORD) ((next - now.QuadPart) * 1000 / freq.QuadPart);
        Sleep (ms > 1 ? ms : 2);
        return S_OK;
    }
}

long softVBlankCalls() { return softCalls; }

bool enableSoftVBlank()
{
    static bool done = false;
    if (done)
        return true;
    using CreateFactory = HRESULT (WINAPI*) (REFIID, void**);
    auto dxgi = LoadLibraryW (L"dxgi.dll");
    auto create = dxgi != nullptr ? reinterpret_cast<CreateFactory> (GetProcAddress (dxgi, "CreateDXGIFactory1")) : nullptr;
    if (create == nullptr)
        return false;
    IDXGIFactory1* factory = nullptr;
    if (FAILED (create (__uuidof (IDXGIFactory1), reinterpret_cast<void**> (&factory))) || factory == nullptr)
        return false;
    bool patched = false;
    IDXGIAdapter1* adapter = nullptr;
    for (UINT a = 0; ! patched && factory->EnumAdapters1 (a, &adapter) == S_OK; ++a)
    {
        IDXGIOutput* output = nullptr;
        if (adapter->EnumOutputs (0, &output) == S_OK && output != nullptr)
        {
            // 함수표: IUnknown 3 + IDXGIObject 4 + GetDesc · GetDisplayModeList · FindClosestMatchingMode → WaitForVBlank 는 10번째
            auto** vtable = *reinterpret_cast<void***> (output);
            constexpr int slot = 10;
            DWORD old = 0;
            if (VirtualProtect (&vtable[slot], sizeof (void*), PAGE_READWRITE, &old))
            {
                if (vtable[slot] != reinterpret_cast<void*> (&softWaitForVBlank))
                {
                    originalWait = reinterpret_cast<WaitFn> (vtable[slot]);
                    vtable[slot] = reinterpret_cast<void*> (&softWaitForVBlank);
                }
                VirtualProtect (&vtable[slot], sizeof (void*), old, &old);
                patched = true;
            }
            output->Release();
        }
        adapter->Release();
    }
    factory->Release();
    done = patched;
    return patched;
}

void pinCurrentThread (unsigned long long mask)
{
    if (mask != 0)
        SetThreadAffinityMask (GetCurrentThread(), (DWORD_PTR) mask);
}

long long wineX11Window (void* window)
{
    // winex11 은 X 창 번호를 이 속성에 둔다 (null 드라이버면 없다)
    return (long long) (std::uintptr_t) GetPropA ((HWND) window, "__wine_x11_whole_window");
}

std::string describeWindows (void* editorWindow)
{
    auto top = static_cast<HWND> (editorWindow);
    if (top == nullptr)
        return {};
    std::vector<HWND> all { top };
    EnumChildWindows (top, collectChildren, reinterpret_cast<LPARAM> (&all));
    std::string out;
    for (auto w : all)
    {
        char name[128] = {};
        GetClassNameA (w, name, sizeof (name) - 1);
        RECT r {};
        GetWindowRect (w, &r);
        out += std::string (name) + " " + std::to_string (r.right - r.left) + "x" + std::to_string (r.bottom - r.top)
               + (IsWindowVisible (w) ? "" : " hidden") + "; ";
    }
    return out;
}

void redraw (void* editorWindow)
{
    if (auto editor = static_cast<HWND> (editorWindow); editor != nullptr && IsWindow (editor))
        RedrawWindow (editor, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_FRAME);
}

void shortSleep() { Sleep (1); }

bool capture (void* editorWindow, bool full, Method method, Frame& out)
{
    auto editor = static_cast<HWND> (editorWindow);
    if (editor == nullptr || ! IsWindow (editor))
        return false;
    if (method == Method::redraw)
        RedrawWindow (editor, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW | RDW_FRAME);
    int sw = 0, sh = 0;
    screenSize (sw, sh);

    // 겹친 순서: EnumWindows 는 위에서 아래로
    std::vector<HWND> windows;
    EnumWindows (collect, reinterpret_cast<LPARAM> (&windows));
    RECT er {};
    GetWindowRect (editor, &er);
    int right = er.right, bottom = er.bottom;
    for (auto w : windows)
    {
        RECT r {};
        GetWindowRect (w, &r);
        right = std::max (right, (int) r.right);
        bottom = std::max (bottom, (int) r.bottom);
    }
    right = std::min (right, sw);
    bottom = std::min (bottom, sh);
    if (right <= 0 || bottom <= 0 || ! canvas.ensure (right, bottom))
        return false;

    std::memset (canvas.bits, 0, (size_t) canvas.width * (size_t) canvas.height * 4);
    for (auto it = windows.rbegin(); it != windows.rend(); ++it)
    {
        RECT r {};
        GetWindowRect (*it, &r);
        const int w = r.right - r.left, h = r.bottom - r.top;
        if (w <= 0 || h <= 0 || r.left >= canvas.width || r.top >= canvas.height || r.right <= 0 || r.bottom <= 0)
            continue;
        if (! scratch.ensure (std::max (w, scratch.width), std::max (h, scratch.height)))
            continue;
        if (method == Method::print)
        {
            printInto (*it, canvas.dc, 0, 0);
            continue;
        }
        if (! PrintWindow (*it, scratch.dc, 2 /* PW_RENDERFULLCONTENT */))
        {
            // 예전 Wine: 창 DC 에서 바로
            HDC wdc = GetWindowDC (*it);
            BitBlt (scratch.dc, 0, 0, w, h, wdc, 0, 0, SRCCOPY);
            ReleaseDC (*it, wdc);
        }
        BitBlt (canvas.dc, r.left, r.top, w, h, scratch.dc, 0, 0, SRCCOPY);
    }
    GdiFlush();

    out.width = canvas.width;
    out.height = canvas.height;
    const auto stride = (size_t) canvas.width * 4;
    const auto sameSize = previousWidth == canvas.width && previousHeight == canvas.height;
    int minY = canvas.height, maxY = -1, minX = canvas.width, maxX = -1;
    if (full || ! sameSize)
    {
        minY = 0; maxY = canvas.height - 1; minX = 0; maxX = canvas.width - 1;
    }
    else
    {
        for (int y = 0; y < canvas.height; ++y)
        {
            const auto* a = canvas.bits + (size_t) y * stride;
            const auto* b = previous.data() + (size_t) y * stride;
            if (std::memcmp (a, b, stride) == 0)
                continue;
            minY = std::min (minY, y);
            maxY = y;
            int x0 = 0, x1 = canvas.width - 1;
            while (x0 < x1 && std::memcmp (a + x0 * 4, b + x0 * 4, 4) == 0)
                ++x0;
            while (x1 > x0 && std::memcmp (a + x1 * 4, b + x1 * 4, 4) == 0)
                --x1;
            minX = std::min (minX, x0);
            maxX = std::max (maxX, x1);
        }
    }
    previous.assign (canvas.bits, canvas.bits + stride * (size_t) canvas.height);
    previousWidth = canvas.width;
    previousHeight = canvas.height;
    if (maxY < 0)
    {
        out.w = out.h = 0;
        out.bgra.clear();
        return true;
    }
    out.x = minX;
    out.y = minY;
    out.w = maxX - minX + 1;
    out.h = maxY - minY + 1;
    out.bgra.resize ((size_t) out.w * (size_t) out.h * 4);
    for (int y = 0; y < out.h; ++y)
        std::memcpy (out.bgra.data() + (size_t) y * (size_t) out.w * 4, canvas.bits + (size_t) (out.y + y) * stride + (size_t) out.x * 4, (size_t) out.w * 4);
    return true;
}

bool input (const std::string& action, int x, int y, int delta, const std::u32string& text, int key)
{
    std::vector<INPUT> events;
    const auto mouse = [&events] (DWORD flags, DWORD data = 0)
    {
        INPUT in {};
        in.type = INPUT_MOUSE;
        in.mi.dwFlags = flags;
        in.mi.mouseData = data;
        events.push_back (in);
    };
    const auto keyEvent = [&events] (WORD vk, WORD scan, DWORD flags)
    {
        INPUT in {};
        in.type = INPUT_KEYBOARD;
        in.ki.wVk = vk;
        in.ki.wScan = scan;
        in.ki.dwFlags = flags;
        events.push_back (in);
    };
    if (action == "text")
    {
        for (auto c : text)
        {
            if (c > 0xffff)
                continue;
            keyEvent (0, (WORD) c, KEYEVENTF_UNICODE);
            keyEvent (0, (WORD) c, KEYEVENTF_UNICODE | KEYEVENTF_KEYUP);
        }
    }
    else if (action == "key")
    {
        keyEvent ((WORD) key, 0, 0);
        keyEvent ((WORD) key, 0, KEYEVENTF_KEYUP);
    }
    else
    {
        SetCursorPos (x, y);
        mouse (MOUSEEVENTF_MOVE); // 제자리 움직임: 커서 아래 창이 WM_MOUSEMOVE 를 받는다
        if (action == "down")
            mouse (MOUSEEVENTF_LEFTDOWN);
        else if (action == "up")
            mouse (MOUSEEVENTF_LEFTUP);
        else if (action == "rdown")
            mouse (MOUSEEVENTF_RIGHTDOWN);
        else if (action == "rup")
            mouse (MOUSEEVENTF_RIGHTUP);
        else if (action == "wheel")
            mouse (MOUSEEVENTF_WHEEL, (DWORD) delta);
    }
    if (events.empty())
        return true;
    return SendInput ((UINT) events.size(), events.data(), sizeof (INPUT)) == events.size();
}

} // namespace remotescreen

#else
#include <chrono>
#include <thread>

namespace remotescreen
{
void screenSize (int& width, int& height) { width = height = 0; }
void redraw (void*) {}
void shortSleep() { std::this_thread::sleep_for (std::chrono::milliseconds (1)); }
bool capture (void*, bool, Method, Frame&) { return false; }
bool enableSoftVBlank() { return false; }
long softVBlankCalls() { return 0; }
std::string describeWindows (void*) { return {}; }
long long wineX11Window (void*) { return 0; }
void pinCurrentThread (unsigned long long) {}
bool input (const std::string&, int, int, int, const std::u32string&, int) { return false; }
}

#endif
