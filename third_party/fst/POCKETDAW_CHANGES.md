# FST (Free Studio Technology) — PocketDAW에서 바꾼 점

원본: https://git.iem.at/zmoelnig/FST (GitHub 사본 pierreguillot/FTS, 커밋 b16f9b7c, 2020-11-10). GPL-3.0-or-later.
역공학으로 만든 VST2 호환 헤더. PocketDAW 브리지 호스트(PocketDAWBridge)가 Windows·Linux VST2 플러그인(.dll/.so)을
JUCE의 VST2 호스트 코드(`JUCE_PLUGINHOST_VST=1`)로 열 수 있게 `pluginterfaces/vst2.x/` 자리에 둔다.
Steinberg VST2 SDK는 쓰지 않는다 (재배포 불가·GPL과 맞지 않음).

바꾼 것 (JUCE가 기대하는 모양에 맞추기):
1. `struct _fstEffect` → `struct AEffect`: JUCE가 `namespace Vst2 { struct AEffect; }`로 먼저 선언하므로 같은 이름이어야 한다.
2. `t_fstSpeakerArrangement::speakers[]` → `speakers[8]`: JUCE가 SDK처럼 8칸을 전제로 할당 크기를 계산한다
   (빈 배열이면 할당한 블록 뒤에 써서 힙이 깨진다 — valgrind로 확인).
3. MSVC에서 `FST_DEPRECATE_UNKNOWN`이 정의되지 않던 것을 보탰다 (Windows 브리지 빌드).
4. `aeffectx.h`에 FST 2020에 없는 다섯 이름을 보탰다 (VstSmpteFrameRate, kVstMaxNameLen, MidiKeyName,
   effGetMidiKeyName, kPlugCategMaxCount). effGetMidiKeyName은 일부러 쓰이지 않는 번호(0x7ff0)로 두어
   플러그인이 0을 돌려주면 JUCE는 "건반 이름 없음"으로 처리한다.

FST에서 값이 "UNKNOWN"(100000+줄 번호)인 상수는 실제 VST2 값과 다르다. 그런 opcode를 받은 플러그인은 모르는 명령으로
무시하므로 해당 기능(SMPTE 프레임레이트 등)만 빠진다. 시험: `--selftest`의 PDTestVst2 브리지 검사.
