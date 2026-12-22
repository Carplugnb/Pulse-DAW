# PocketDAW에서 바꾼 점

원본: https://github.com/surge-synthesizer/OB-Xf (커밋 6c1d73f, 버전 1.1.0), GPLv3.
PocketDAW 앱 안에 내장 악기로 직접 컴파일하려고 아래만 고쳤어요.

- `src` → `source`. 테스트·파이썬 바인딩·CLAP 프리셋 검색 코드는 뺌
- `BinaryData` → `ObxfBinaryData` (앱 자체 BinaryData와 이름이 겹치지 않게),
  `createPluginFilter()` → `pocketdaw_createObxf()`
- 플러그인 빌드가 정해 주던 `JucePlugin_*`, `OBXF_VERSION_STR`는 `pocketdaw/ObxfConfig.h`에서 정함
- JUCE 9에서 없어진 `Drawable::createFromSVG(XmlElement)` → `createFromSVGString` (4곳)
- `"../src/..."` 꼴 포함 경로를 `source` 기준으로 정리 (5개 파일)
- 디버그용 melatonin inspector는 끔
- 공장 패치는 `assets/Patches.zip`으로 넣고, 처음 쓸 때 OB-Xf 공장 폴더에 풀어 둠
  (`pocketdaw/ObxfAdapter.cpp`, 패치 목록을 DAW 프로그램 목록으로 연결)
- 라이브러리는 쓰는 부분만: fmt(헤더), simde(헤더), sst-basic-blocks·sst-cpputils(헤더),
  sst-plugininfra(경로·CPU 기능·strnatcmp, 생성 파일은 `gen/`), MTS-ESP 클라이언트는 Dexed와 같은 것을 같이 씀
- 테마는 앱에 들어 있는 기본 벡터 테마만 (설치용 테마 묶음 35MB는 뺌)
- `libs/sst-plugininfra/src/misc_linux.cpp`: 안드로이드 33 미만에서는 backtrace를 쓰지 않음
- 화면(`Knob.h`·`ButtonList.h`)과 `MidiHandler.cpp`의 늦게 불리는 람다도 지워진 대상을 만지지 않게 확인한다.
- ObxfProcessor: 패치 적용을 미루는 `Timer::callAfterDelay`와 `callAsync` 람다가 프로세서가
  지워진 뒤에 실행되면 죽던 문제를 `pocketdawAlive` weak_ptr 확인으로 막음 (트랙 삭제 직후 충돌).
