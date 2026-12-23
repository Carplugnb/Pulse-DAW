# PocketDAW에서 바꾼 점 (Vital 소스 → 내장 악기 VitaRM)

원본: https://github.com/mtytel/vital (커밋 636ca0e, GPLv3). 원본 README의 조건에 따라
- "Vital" 이름은 쓰지 않는다. 보이는 이름은 **VitaRM**(2026-12, 예전 이름 Vial). 저장된 프로젝트와 맞도록
  코드 안 id(`vial`)·파일 이름(`VialAdapter.cpp` 등)·데이터 폴더 이름(`Vial`)은 그대로 두고,
  앱 프리셋 폴더는 `Presets/Vial` → `Presets/VitaRM`으로 한 번 옮긴다(`folders::renameLegacyFolders`).
- vital.audio 계정·스토어·업데이트 서비스에 접속하는 기능은 켜지 않는다 (`NO_AUTH=1`, 다운로드·업데이트 창은 열리지 않음).
- 무료판에 들어 있는 공장 프리셋·웨이브테이블은 넣지 않았다. 대신 PocketDAW가 만든 기본 프리셋 6개를
  `pocketdaw/VialAdapter.cpp`에서 코드로 만든다.

## 빼거나 더한 파일
- 빠짐: Vital의 JUCE 포크, VST SDK, firebase, standalone/headless, 묶음 빌드의 standalone.cpp·effects.cpp,
  쓰지 않는 글꼴(OpenSans, Roboto).
- 더함: `pocketdaw/` — `VitalJuceHeader.h`(JuceHeader.h 대신, 플러그인 매크로·ProjectInfo),
  `VialModalShim.h`, `VialAdapter.cpp`, `android/VitalBinaryData.h`.

## 소스 수정 (JUCE 9 맞춤)
- `#include "JuceHeader.h"` → `"VitalJuceHeader.h"`, `BinaryData::` → `VitalBinaryData::`,
  `createPluginFilter` → `pocketdaw_createVital`.
- GL 함수·상수는 JUCE 7부터 `juce::gl` 안에 있어 `using namespace juce::gl`을 더하고,
  `...context.extensions.glXxx(...)` → `glXxx(...)`.
- JUCE 9의 OpenGL 텍스처는 2의 거듭제곱으로 늘리지 않으므로, 텍스처 좌표를 계산하던
  `vital::utils::nextPowerOfTwo(...)` 6곳을 `pocketdawTextureSize(...)`(크기 그대로)로 바꿨다.
  (바꾸지 않으면 글자 이미지가 최대 2배로 커져 잘려 보인다.)
- `PlainTextComponent`의 `drawFittedText` 줄 수 인자 `false`(0) → `1`.
- `Font::getStringWidth` → `GlyphArrangement::getStringWidthInt`, 글꼴 미리 불러오기용
  `getGlyphPositions` 호출 삭제.
- `FullInterface::getPixelScaling()`의 `override` 삭제 (Vital JUCE 포크에만 있던 가상 함수).
- 안드로이드: 데이터 폴더를 앱 데이터 폴더 안 `Vial`로 (`LoadSave::getDataDirectory`),
  OpenGL ES 3 셰이더 경로(`OPENGL_ES=1`, 원래 iOS용) 사용,
  모달 루프가 없어 Vital 안의 파일 열기·저장 창은 "쓸 수 없음" 안내로 대신함(`VialModalShim.h`).
- 안드로이드(Projucer) 빌드는 헤더 경로가 앱 전체에 걸리므로, libc 헤더와 이름이 같은 `memory.h`·`paths.h`를
  `vital_memory.h`·`vital_paths.h`로 바꿨다 (`<memory.h>`·`<paths.h>`를 찾던 다른 코드가 Vial 헤더를 집어 오던 문제).
- `OpenGlImage`·`OpenGlMultiImage`: OpenGL 컨텍스트가 새로 만들어지면(화면이 가려졌다 다시 보일 때, 안드로이드는
  화면 상태가 바뀔 때마다) 텍스처가 지워지는데 이미지를 다시 올리지 않아 글자·이름 칸이 검은 상자로 보였다.
  마지막 이미지를 기억해 두었다가 텍스처가 없으면 다시 올린다.
- `FullInterface::renderOpenGL`: 배율이 바뀌면 메시지 스레드에 맡기던 일이 화면이 닫힌 뒤에 불려 앱이 죽던 문제 (`self_`).
- 안드로이드: 화면을 vsync(`setSwapInterval(1)`)로 그린다 (프레임 제한 없이 그리면 발열로 클럭이 내려간다).
- 화면 배율 (#64): Vital의 JUCE 포크에는 `Component::getPixelScaling()`이 있어, `FullInterface`의 하위 부품 좌표가
  화소 단위(`getWidth() * display_scale_`)로 다뤄졌다. 기본 JUCE에는 없어서 배율이 1이 아니면(안드로이드는 늘 2~3배,
  칸에 맞춰 줄여 보일 때도) 누른 자리와 그려진 자리가 어긋나 터치가 엉뚱한 부품으로 갔다.
  `FullInterface`가 하위 부품마다 `1/display_scale_` 변환을 걸고(`applyPixelScalingToChildren`, `childrenChanged`),
  하위 좌표를 자기 좌표로 바꿔 팝업을 놓는 다섯 곳은 `toPixels(...)`로 화소로 되돌린다.

- 키워 보기: `pocketdaw/ContentArea.h`(`SynthEditor::setContentArea`). 전체 화면을 칸보다 크게 놓고 일부만 그린다.
  `FullInterface`가 배치 크기와 보이는 자리를 따로 지니고(`content_area_`, `view_scale_`, `view_offset_`),
  `OpenGlComponent::setViewPort`·`setScissorBounds`와 하위 부품의 변환이 그 자리를 따른다. 팝업은 보이는 곳 안에 뜬다.

## arm64(NEON)에서 x86(SSE)과 같은 소리 (2026-12)
원본 그대로 arm64로 빌드하면 x86과 소리가 달랐다(파형 상관 0.56~0.81). 원인과 수정:
- `producers/synth_oscillator.cpp` 무작위 시작 위상: 음수일 수 있는 float를 uint32_t에 바로 넣는 UB.
  x86은 한 바퀴 돌려 넣고 arm64는 0이 되어, 무작위 위상의 절반이 0이었다 → 64비트 정수를 거쳐 넣는다.
- NEON 함수를 SSE와 같은 의미로: `toInt`(짝수 반올림, 넘치거나 NaN이면 0x80000000), 정수 `min`(부호 있는 비교),
  실수 `max`·`min`(NaN이면 두 번째 값), `sum`(더하는 순서 (v0+v2)+(v1+v3)), `sqrt`는 `vsqrtq_f32` 한 번에.
- VitaRM 소스는 FMA로 합치지 않는다: unity_build 파일마다 `#pragma clang fp contract(off)`, 데스크톱 CMake는 `-ffp-contract=off`,
  안드로이드는 앱 전체가 `-ffp-contract=fast-honor-pragmas`라 이 지시가 먹는다.
- 확인: `tools/check_vital_neon.sh`가 SIMD 함수를 x86과 aarch64(qemu)로 돌려 비교한다 (데스크톱 CI에서도 돈다).
  별도 검증에서 시험 패치 렌더가 x86과 상관 0.99999 이상, 잔차 SNR 49.6~108 dB였다 (남은 차이는 libm 차이).

## 만들기 속도 (2026-12)
- `synthesis/framework/processor_router.{h,cpp}`·`processor.h`: 처리 순서를 정할 때 의존 관계를 이미 본 처리기 목록에서
  하나씩 찾던 것을, 처리기마다 둔 방문 표시로 바꿨다. 순서와 결과는 그대로다 (예전 방식과 76,392번 호출을 비교해 다른 것이 없었고,
  같은 곡을 렌더한 소리도 비트까지 같다).
