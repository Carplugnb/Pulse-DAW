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

/** 지금 그림을 담는다. editorWindow: 플러그인 화면 창(HWND). full 이면 바뀐 곳을 전체로. */
bool capture (void* editorWindow, bool full, Frame& out);

/** 마우스 · 키 넣기. action: move · down · up · rdown · rup · wheel · text · key. x · y 는 화면 좌표. */
bool input (const std::string& action, int x, int y, int delta, const std::u32string& text, int key);

} // namespace remotescreen
