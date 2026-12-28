#pragma once

#include <juce_core/juce_core.h>

namespace pd
{

// 자동 시험들 (Main.cpp 의 --selftest · --uitest · --paintbench · --perfbench). 저마다 따로 컴파일해서, 시험 하나를 고칠 때 나머지를 기다리지 않는다
int selfTestMain();
int uiTestMain (const juce::File& pictures);
int benchMain (bool painting);

} // namespace pd
