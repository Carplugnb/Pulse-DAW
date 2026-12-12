# PocketDAW에서 바꾼 점 (Dragonfly Reverb)

- 원본: https://github.com/michaelwillis/dragonfly-reverb (커밋 faf0322e8d3d44cdf998e19a037aacba25231dcc, GPLv3)
- DSP만 가져왔다: `plugins/*/DSP.cpp·DSP.hpp·DistrhoPluginInfo.h`, `common/` 의 freeverb3 일부(GPLv2+). DPF·화면·kiss_fft는 뺐다.
- freeverb3: 옛 C++ 예외 명세 `throw(std::bad_alloc)`를 지웠다 (C++17부터 안 됨). 동작은 같다.
- `pocketdaw/shim/`: DPF 대신 `d_isNotEqual`, 빈 `ScopedDenormalDisable`, 빈 `Artwork.hpp`.
- `pocketdaw/Dragonfly*.cpp`: 리버브마다 원본 DSP.cpp를 이름공간으로 감싸 포함하고(네 리버브가 같은 이름을 씀),
  `DragonflyAdapter.h`의 JUCE AudioProcessor로 감싼다. 원래 프리셋(뱅크)은 프로그램 목록이 된다.
