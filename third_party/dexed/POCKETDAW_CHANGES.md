# PocketDAW에서 바꾼 점

원본: https://github.com/asb2m10/dexed (커밋 c314161a), GPLv3.
PocketDAW 앱 안에 내장 악기로 직접 컴파일하려고 아래만 고쳤어요.

- `assets/ui/source`(원본 디자인 파일)와 쓰지 않는 이미지 삭제
- `BinaryData` → `DexedBinaryData` (앱 자체 BinaryData와 이름이 겹치지 않게)
- `JucePlugin_Name` → `"Dexed"`, `createPluginFilter()` → `pocketdaw_createDexed()`
- `JuceHeader.h` 포함을 전부 `DexedJuceHeader.h`로 바꿈 (`shim/inc`). 앱 쪽 Projucer JuceHeader와 섞이지 않게.
- `shim/`:, 쓰지 않는 CLAP 확장을 대신하는 빈 헤더
- `libs/surgesynthteam_tuningui`: JUCE 9에서 `Drawable`이 `Component`가 아니게 되어
  스케일 편집기의 구분선 표시 6줄을 주석 처리
- `source/CMakeLists.txt` 삭제 (PocketDAW의 CMakeLists.txt가 대신 빌드)
- `source/ui/PluginEditor.cpp`: `setDefaultLookAndFeel` 대신 `setLookAndFeel` — Dexed 화면을 열어도
  앱 전체 버튼 모양이 Dexed 모양으로 바뀌지 않게
- `source/ui/DXLookNFeel.cpp`: 앱 전체 작업 폴더(cwd)를 Dexed 폴더로 바꾸던 코드를 빼고,
  테마 이미지는 `dexedAppDir` 기준으로 찾게 함
- `source/PluginProcessor.cpp`: `MemoryLogger` 를 앱 전체 기록기로 앉히지 않음 — Dexed 를 한 번 넣으면 그 뒤로 앱의 기록이 모두 Dexed 안으로
  들어가, 기기 기록(logcat)에 아무것도 남지 않았다
