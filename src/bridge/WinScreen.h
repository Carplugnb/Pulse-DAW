#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <cstdint>

/** Wine 플러그인 화면을 앱 안에 띄우는 X 서버 (안드로이드: WinScreen.java, Winlator 의 X 서버 · Vortek).

    Wine 은 winex11 로 여기에 창을 만들고, Direct3D(DXVK) → Vulkan 은 Vortek 을 거쳐 기기 GPU 드라이버로 그린다.
    GPU 종류(Adreno · Mali · Xclipse)와 상관없이 안드로이드 Vulkan 이면 된다. 켜지 못하면 Wine 은 화면 없는(null)
    드라이버로 돌고, 플러그인 화면은 예전처럼 담아 보내는 그림(editorFrame)으로 보인다. 데스크톱에는 없다. */
namespace pd::winscreen
{
/** X 서버 번호 (DISPLAY=:37). 다른 앱의 X 서버(:0)와 겹치지 않게. */
constexpr int displayNumber = 37;

/** 이 이름표(속성)가 있는 컴포넌트는 앱 화면과 따로인 안드로이드 화면(Surface)을 띄우고 있다. 그동안 앱은 자기 OpenGL 을
    내려놓아야 한다 (MainComponent::wantsGpu): 나중에 붙은 앱 화면이 플러그인 화면을 통째로 덮어 까맣게 보였다. */
inline const juce::Identifier nativeSurface { "pdNativeSurface" };

/** 이 기기에서 쓸 수 있나 (안드로이드). */
bool available();
/** 켠다 (이미 켜져 있으면 그대로). 실패하면 false 와 까닭. */
bool start (juce::String& error);
bool running();
/** Vortek(Vulkan) 도 켜졌나. 아니면 GPU 로 그리는 플러그인은 비어 보인다. */
bool hasVulkan();
/** 지금 보이는 X 창 수 (시험용). */
int mappedWindows();

/** 인터넷 주소를 기기의 브라우저로 연다. 열 앱이 없으면 false. */
bool openLink (const juce::String& address);

/** 그림이 거의 한 가지 색뿐인가 (플러그인이 아무것도 그리지 못했다). 마우스 포인터만 떠 있는 것도 빈 화면으로 본다. */
bool mostlyOneColour (const std::uint32_t* pixels, int width, int height);

/** X 화면을 보여 주는 칸. 플러그인 창은 X 화면 왼쪽 위 (w × h) 에 있다.
    손가락은 Java 쪽에서 바로 X 마우스로 바뀐다 (톡 = 클릭, 끌기, 0.5초 꾹 = 오른쪽 클릭, 두 손가락 = 휠).
    화면은 하나라 가장 나중에 붙은 칸이 가져간다. */
class View : public juce::Component
{
public:
    View();
    ~View() override;

    /** 화면을 붙인다 (메시지 스레드). false 면 서버가 꺼져 있다. */
    bool attach();
    bool attached() const;
    void setContentSize (int w, int h);
    /** 키워 보기: 배율(1 = 칸에 맞춤)과 칸의 가운데에 오는 자리 (창 전체를 1 로).
        두 손가락으로도 바뀌므로 지금 값은 늘 물어본다. */
    void setView (float zoom, juce::Point<float> centre);
    float zoom() const;
    juce::Point<float> centre() const;
    /** 옮기기 도구: 손가락이 플러그인을 만지지 않고 화면만 움직인다. */
    void setMoveTool (bool);
    /** 지금 기기 화면에 떠 있는 그림을 읽는다 (새로 그리게 하지 않는다: 보이는 그대로). 실패하면 빈 그림. */
    juce::Image capture (int timeoutMs = 2000);
    /** 시험용: 손가락처럼 보기 칸의 자리(0–1)를 톡 하거나 두 손가락을 벌린다 (spread 배).
        [포인터 x, y, 보기 칸 너비, 높이, 창 너비, 높이, 배율 × 1000], 화면이 없으면 비어 있다. */
    std::vector<int> touchForTest (juce::Point<float> at, float spread = 1.0f);
    /** X 창 · 그리는 목록 · 화면 상태 (시험 · 문제 찾기용). */
    juce::String describe();
    /** 지금 화면이 비어 있나. 읽지 못했으면 false (모르면 비었다고 하지 않는다). */
    bool looksBlank();

    void resized() override;
    void visibilityChanged() override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace pd::winscreen
