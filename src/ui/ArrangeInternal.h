#pragma once
// 트랙 화면 구현 파일들(Arrange*.cpp · TrackHeader.cpp)이 같이 쓰는 도우미.
#include <juce_gui_basics/juce_gui_basics.h>

namespace pd
{

inline juce::String u8 (const char* text) { return juce::String::fromUTF8 (text); }

/** 트랙 · 리전 색 고르기 메뉴 (ArrangeMenus.cpp). */
juce::PopupMenu colourMenu (juce::Colour current, bool allowFollow, std::function<void (juce::Colour)> pick);

} // namespace pd
