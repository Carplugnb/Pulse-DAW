#include "RemoteScreen.h"

#ifdef _WIN32
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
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

bool capture (void* editorWindow, bool full, Frame& out)
{
    auto editor = static_cast<HWND> (editorWindow);
    if (editor == nullptr || ! IsWindow (editor))
        return false;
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

namespace remotescreen
{
void screenSize (int& width, int& height) { width = height = 0; }
bool capture (void*, bool, Frame&) { return false; }
bool input (const std::string&, int, int, int, const std::u32string&, int) { return false; }
}

#endif
