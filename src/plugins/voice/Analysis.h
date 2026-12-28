#pragma once

#include "Robot.h"

namespace pd::voice
{

/** 녹음에서 쓸 자리 (초). 목소리 라이브러리의 oto.ini 가 정한 그대로 */
struct Cut
{
    double from = 0;     // 쓰기 시작하는 자리
    double length = 0;   // 쓰는 길이 (0 이하면 끝까지)
    double fixed = 0;    // 늘이지 않는 앞부분
    double before = 0;   // 박에 맞출 자리까지
    double overlap = 0;  // 앞 소리와 겹치는 길이
};

/** 녹음의 한 자리를 '굵기 · 숨 · 음높이' 로 나눈다 (WORLD). 1초 소리에 수십 ms 걸린다: 뒤 스레드에서. 못 하면 nullptr */
std::shared_ptr<Sound> analyse (const float* samples, int count, double rate, const Cut& cut);

} // namespace pd::voice
