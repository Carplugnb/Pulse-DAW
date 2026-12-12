#pragma once

#include <juce_core/juce_core.h>

namespace pd
{

/** 주법(아티큘레이션)을 고를 수 있는 악기가 DAW에 내놓는 것 (Logic의 Articulation Set과 같은 역할).

    노트마다 주법 번호를 붙이고(1부터, 0은 '정하지 않음'), 재생할 때는 노트가 시작하는 바로 그 자리에
    폴리 애프터터치(노트 번호 = 그 노트, 값 = 주법 번호)를 함께 보낸다. 악기는 같은 블록·같은 위치의
    폴리 애프터터치를 보고 그 노트를 어느 주법으로 낼지 정한다. 번호가 없는 노트는 악기의 '현재 주법'을 쓴다. */
struct ArticulationSource
{
    virtual ~ArticulationSource() = default;

    /** 주법 목록 (0부터). 노트에 저장되는 번호는 여기 index + 1. */
    virtual juce::StringArray articulationNames() const = 0;
    /** 피아노롤 노트 안에 쓰는 짧은 이름 ("Stac"). */
    virtual juce::StringArray articulationShortNames() const = 0;

    /** 번호 없는 노트와 건반 연주에 쓰는 현재 주법 (0부터). */
    virtual int currentArticulation() const = 0;
    virtual void setCurrentArticulation (int index) = 0;
};

} // namespace pd
