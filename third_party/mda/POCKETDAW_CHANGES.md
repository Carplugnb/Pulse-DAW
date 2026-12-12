# PocketDAW에서 바꾼 점 (mda)

- 원본: https://github.com/hollance/mda-plugins-juce (커밋 552702479a9eac534f3abbf6e878a5eab473e0cb, MIT)
- 고른 플러그인의 `Source/` 폴더만 그대로 복사했다. 소스는 고치지 않았다.
- `pocketdaw/Mda<이름>.cpp`: 플러그인마다 원본 `PluginProcessor.cpp`를 이름공간 `pocketdaw_mda_<이름>`으로 감싸 포함한다
  (여러 플러그인이 `Voice` 같은 같은 이름을 쓰기 때문). `JucePlugin_Name`도 여기서 정한다.
- `pocketdaw/cmake/JuceHeader.h`: CMake 빌드용 `<JuceHeader.h>` (안드로이드는 Projucer가 만든 것을 쓴다).
