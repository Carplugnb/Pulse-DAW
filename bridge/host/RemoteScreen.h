#pragma once

#include <cstdint>
#include <string>
#include <vector>

/*  플러그인 자체 화면을 브리지 밖(태블릿 앱)으로 보여 주기 위한 화면 담기 · 입력 넣기.

    Wine 을 그래픽 드라이버 없이(Graphics=null) 돌리면 창마다 화면 밖 메모리(표면)에 그려진다.
    그 표면을 PrintWindow 로 읽고, 우리 프로세스의 보이는 최상위 창(플러그인 창 · 팝업 메뉴)을 겹친 순서대로 합친다.
    입력은 SetCursorPos + SendInput: wineserver 가 커서 아래 창으로 보내 준다 (드라이버가 없어도 된다).

    Wine 의 null 드라이버 화면은 1024 x 768 로 고정이라 그 밖은 그려지지 않고 커서도 못 간다:
    호스트가 플러그인 화면을 그 안에 들어오게 줄인다. 윈도우가 아닌 곳에서는 모두 false. */
namespace remotescreen
{

struct Frame
{
    int width = 0, height = 0;     // 전체 그림 크기 (화면 왼쪽 위부터)
    int x = 0, y = 0, w = 0, h = 0; // 바뀐 곳 (w == 0 이면 바뀐 것 없음)
    std::vector<std::uint8_t> bgra; // 바뀐 곳의 픽셀, 위에서 아래로, 한 줄 w * 4
};

/** 화면(가상 화면) 크기. */
void screenSize (int& width, int& height);

/** 창 전체를 다시 그리게 한다. 그리는 것은 창이 제 차례에 한다 (여기서 끝나기를 기다리지 않는다). */
void redraw (void* editorWindow);

/** 1 ms 쯤 잔다. Wine 에서 JUCE 의 짧은 잠(이벤트 기다리기)은 매번 wineserver 를 거쳐서, 플러그인마다 1초에 천 번씩 서버를 깨웠다. */
void shortSleep();

/** 담는 방법.
    surface: 창 표면을 그대로 (PrintWindow)
    redraw: 먼저 창 전체를 다시 그리게 한다 (RedrawWindow UPDATENOW). JUCE 8 은 다시 그리기를 모니터 VBlank 에
            맞추는데 Wine null 드라이버에는 모니터 출력(DXGI)이 없어 스스로 그리지 않는다.
    print: 창마다 WM_PRINTCLIENT 로 DC 에 직접 그리게 한다 */
enum class Method { surface = 0, redraw = 1, print = 2 };

/** 지금 그림을 담는다. editorWindow: 플러그인 화면 창(HWND). full 이면 바뀐 곳을 전체로. */
bool capture (void* editorWindow, bool full, Method method, Frame& out);

/** Wine null 화면에서 JUCE 플러그인이 그리게 한다.
    JUCE 8 은 다시 그리기를 DXGI 출력의 WaitForVBlank 에 맞추는데, Wine 의 null 드라이버에서는 그것이 늘 실패해
    (D3D renderer=gdi 로 출력은 생긴다) 플러그인이 한 번도 그리지 않았다. 이 프로세스의 IDXGIOutput 함수표에서
    WaitForVBlank 를 약 60 Hz 로 자는 것으로 바꾼다 (플러그인의 JUCE 도 같은 dxgi 를 쓴다). 플러그인을 띄우기 전에 한 번. */
bool enableSoftVBlank();
long softVBlankCalls();

/** 지금 스레드를 이 CPU 묶음에서만 돌게 (Wine 에서는 리눅스 sched_setaffinity). 0 이면 그대로. */
void pinCurrentThread (unsigned long long mask);

/** Wine 이 앱 안 X 서버(winex11)에 창을 띄웠으면 그 X 창 번호, 아니면 0. */
long long wineX11Window (void* window);

/** 창 안의 하위 창들 (클래스 이름 · 크기), 문제 찾기용. */
std::string describeWindows (void* editorWindow);

/** 마우스 · 키 넣기. action: move · down · up · rdown · rup · wheel · text · key. x · y 는 화면 좌표. */
bool input (const std::string& action, int x, int y, int delta, const std::u32string& text, int key);

} // namespace remotescreen
