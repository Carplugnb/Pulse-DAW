#pragma once
#include "Session.h"

namespace tracktion::inline engine
{
bool pulseMakeProxyNow (AudioClipBase&); // tools/patch_tracktion.sh 의 6)
}

namespace pd
{

/** 늘인 오디오(템포를 따라가는 · 음높이를 바꾼 리전)의 사본을 지금 만든다. 화면 스레드에서 렌더하기 바로 전에 부른다:
    평소에는 타이머와 뒤의 작업이 만드는데, 렌더가 그 스레드를 잡고 기다리면 영영 생기지 않는다. 이미 있으면 바로 끝난다. */
inline void makeStretchedCopy (te::Clip& clip)
{
    if (auto* audio = dynamic_cast<te::AudioClipBase*> (&clip))
        te::pulseMakeProxyNow (*audio);
}

inline void makeStretchedCopies (te::Edit& edit)
{
    for (auto* track : te::getClipTracks (edit))
        for (auto* clip : track->getClips())
            makeStretchedCopy (*clip);
}

} // namespace pd
