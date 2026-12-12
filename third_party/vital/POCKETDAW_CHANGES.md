# PocketDAW에서 바꾼 점 (Vital 소스 → 내장 악기 Vial)

원본: https://github.com/mtytel/vital (커밋 636ca0e, GPLv3). 원본 README의 조건에 따라
- "Vital" 이름은 쓰지 않고, 소스가 원래 빌드하는 이름인 **Vial**을 쓴다.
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
- 안드로이드: 화면을 vsync(`setSwapInterval(1)`)로 그린다 (프레임 제한 없이 그리면 발열로 클럭이 내려간다).
- 화면 배율 (#64): Vital의 JUCE 포크에는 `Component::getPixelScaling()`이 있어, `FullInterface`의 하위 부품 좌표가
  화소 단위(`getWidth() * display_scale_`)로 다뤄졌다. 기본 JUCE에는 없어서 배율이 1이 아니면(안드로이드는 늘 2~3배,
  칸에 맞춰 줄여 보일 때도) 누른 자리와 그려진 자리가 어긋나 터치가 엉뚱한 부품으로 갔다.
  `FullInterface`가 하위 부품마다 `1/display_scale_` 변환을 걸고(`applyPixelScalingToChildren`, `childrenChanged`),
  하위 좌표를 자기 좌표로 바꿔 팝업을 놓는 다섯 곳은 `toPixels(...)`로 화소로 되돌린다.
