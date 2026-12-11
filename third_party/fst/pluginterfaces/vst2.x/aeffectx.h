#pragma once
#define FST2VST 1
#include "fst.h"

/* PocketDAW 추가분 (FST 2020 판에 없는 이름 다섯 개. JUCE의 VST2 호스트 코드가 쓰지만 우리 호스트에서는 기능에 영향이 없다):
   - VstSmpteFrameRate: JUCE가 기본값을 만들 때만 쓰는 정수형 (우리 재생 위치에는 프레임레이트가 없다)
   - kVstMaxNameLen / MidiKeyName: 건반 이름 질의용 구조체 (이름 길이 64)
   - effGetMidiKeyName: 일부러 쓰이지 않는 번호로 둔다 → 플러그인은 0을 돌려주고 JUCE는 "이름 없음"으로 처리한다
   - kPlugCategMaxCount: 카테고리 끝 표시 (마지막 카테고리 다음 값, 12)
   자세한 이유는 third_party/fst/POCKETDAW_CHANGES.md */
#ifndef POCKETDAW_FST_EXTRA
#define POCKETDAW_FST_EXTRA
typedef t_fstInt32 VstSmpteFrameRate;
enum
{
    kVstMaxNameLen = 64,
    kPlugCategMaxCount = 12,
    effGetMidiKeyName = 0x7ff0
};
typedef struct MidiKeyName
{
    t_fstInt32 thisProgramIndex;
    t_fstInt32 thisKeyNumber;
    char keyName[kVstMaxNameLen];
    t_fstInt32 reserved;
    t_fstInt32 flags;
} MidiKeyName;
#endif
