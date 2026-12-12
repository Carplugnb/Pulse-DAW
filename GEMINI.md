# Pulse-DAW: AI 작업자용 안내 (Gemini · Claude 공통)

**Pulse** by Semanti Labs는 안드로이드(arm64)용 DAW다.
- 엔진: JUCE 9 + Tracktion Engine (GPL-3.0-or-later). 코드 안 이름은 PocketDAW.
- 기준: 기능·UI는 Logic Pro for iPad, 디자인은 Material 3(`docs/DESIGN.md`).
- 대상 기기: 8~11인치 태블릿 우선, 폰도 지원.
- 먼저 읽을 것: `README.md`, `docs/DESIGN.md`, `docs/PLUGINS.md`.

## 빌드와 테스트

- 리눅스에서 빌드한다.
  - `cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build`
  - Tracktion·JUCE는 `CMakeLists.txt`에 고정된 커밋(a0d03c5 / 7ff644f)을 자동으로 받는다.
  - 첫 빌드는 오래 걸린다.
- 테스트는 두 가지다. 모두 화면이 필요하므로 `xvfb-run -a`로 돌린다.
  - `build/PocketDAW_artefacts/Release/PocketDAW --selftest` (엔진)
  - `build/PocketDAW_artefacts/Release/PocketDAW --uitest` (화면)
- PR을 올리면 GitHub Actions가 자동으로 확인한다.
  - "Desktop tests": 빌드와 두 테스트를 돌리고, 결과 숫자를 Summary에 적는다.
  - "Android": APK를 빌드한다.
- 새 기능에는 `src/tests/SelfTest.h`(엔진·로직) 또는 `src/tests/UiTest.h`(화면)에 시험을 같이 넣는다.
- 소스 파일을 더하거나 빼면 `python3 tools/gen_jucer.py`로 `PocketDAW.jucer`를 다시 만든다. 이 파일이 안드로이드 빌드에 쓰인다.

## 규칙

1. **main에 직접 푸시하지 않는다.** 브랜치를 만들고 PR로 올린다. PR 하나에는 한 주제만 담는다.
2. **라이선스는 GPL-3과 함께 배포할 수 있는 것만 넣는다.**
   - 가능: GPL-2.0-or-later, GPL-3, LGPL, MIT, BSD, ISC, zlib, OFL.
   - 넣은 것마다 `third_party/<이름>/LICENSE`와 `POCKETDAW_CHANGES.md`(바꾼 점)를 남긴다.
3. **넣지 않는 것**
   - Steinberg VST2 SDK. VST2는 `third_party/fst` 헤더로만 다룬다.
   - "Vital" 이름. 반드시 "Vial"로만 쓴다. vital.audio 서비스 연결과 공장 프리셋도 넣지 않는다.
   - 상용 제품의 이름·로고·디자인 흉내, 그리고 복사 방지(iLok 등) 우회.
4. **바꾸지 않는 것**
   - 패키지 이름 `com.pocketdaw.app`과 앱 데이터 폴더 이름 `PocketDAW` (덮어 설치와 기존 프로젝트를 지키려고).
   - CI의 서명·업로드 단계와 비밀값 이름(`ANDROID_KEYSTORE_B64`, `R2_*`).
5. **코드 스타일**
   - 주석은 한국어 평서문("~한다")으로 쓴다.
   - 화면 문구는 `juce::String::fromUTF8("…")`, 말투는 "~해요".
   - 색·글자·간격·모서리는 `theme::` 토큰을, 컴포넌트는 `src/ui/Components.h`의 것을 쓴다.
6. **필요한 만큼만 고친다.** 코드 근거를 확인한 뒤 최소 범위로 고치고, 결정이 필요하면 PR 설명에 질문으로 남긴다.

## 파일 위치 (지금 상태)

앱 데이터 폴더는 `userApplicationDataDirectory/PocketDAW/`이고, 그 아래에 둔다.

| 폴더 | 정하는 곳 |
|---|---|
| `Projects/` | `Session::defaultProjectsFolder()` (`src/engine/Session.cpp`) |
| `Samples/` | `Session::samplesFolder()` (`src/engine/Session.h`) |
| `Plugins/Windows`, `Plugins/Native` | `bridge::userPluginsFolder()` (`src/bridge/Bridge.cpp`) |
| `Runtimes/` | `bridge::runtimesFolder()` |

프로젝트별 오디오는 `Session::audioFolder()`에 둔다.
그 밖의 파일:
- `installed-locations.txt`, `pc-bridge.json`: `Plugins/` 폴더 옆.
- 내보내기: 사용자 음악 폴더나 임시 폴더 (`src/ui/FileTransfer.h`).
- 화면 설정: `AppSettings.h`의 PropertiesFile.
