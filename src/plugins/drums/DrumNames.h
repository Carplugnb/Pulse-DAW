#pragma once

#include <juce_core/juce_core.h>

namespace pd::drums
{

/** 드럼 음의 이름 (제너럴 미디 자리, 35 … 84). 그 밖의 음은 빈 글자.
    패드 · 스텝 · 건반 어디서나 같은 이름으로 보이게 여기 한 곳에서 정한다. */
inline juce::String noteName (int note)
{
    static const char* const names[] = {
        "킥 2", "킥", "림", "스네어", "손뼉", "스네어 2", "낮은 탐", "하이햇",            // 35 …
        "낮은 탐 2", "발 하이햇", "가운데 탐", "열린 하이햇", "가운데 탐 2", "높은 탐", "크래시",
        "높은 탐 2", "라이드", "차이나", "라이드 벨", "탬버린", "스플래시", "카우벨", "크래시 2",
        "비브라슬랩", "라이드 2", "높은 봉고", "낮은 봉고", "막은 콩가", "높은 콩가", "낮은 콩가",
        "높은 팀발레", "낮은 팀발레", "높은 아고고", "낮은 아고고", "카바사", "셰이커", "짧은 호루라기",
        "긴 호루라기", "짧은 귀로", "긴 귀로", "클라베", "높은 우드블록", "낮은 우드블록", "막은 쿠이카",
        "열린 쿠이카", "막은 트라이앵글", "트라이앵글", "셰이커 2", "징글벨", "윈드 차임" };      // … 84
    const auto i = note - 35;
    return juce::isPositiveAndBelow (i, (int) std::size (names)) ? juce::String::fromUTF8 (names[i]) : juce::String();
}

} // namespace pd::drums
