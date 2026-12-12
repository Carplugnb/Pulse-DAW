# PocketDAW에서 바꾼 점 (Dragonfly Reverb → 내장 이펙트)

원본: https://github.com/michaelwillis/dragonfly-reverb (커밋 faf0322, 2026-11-14), GPLv3 (`LICENSE`).
안에 든 freeverb3(Teru Kamogashira 외)는 GPLv2 이상(`common/freeverb/COPYING`, 각 파일 머리 주석의
"or (at your option) any later version")이라 GPLv3 앱과 함께 배포할 수 있다.

## 가져온 것
- `plugins/dragonfly-{hall-reverb,room-reverb,plate-reverb,early-reflections}/`: `DSP.cpp`, `DSP.hpp`,
  `DistrhoPluginInfo.h`(파라미터·프리셋 표), `Artwork.hpp`(크기 상수만 쓰임, 그림 데이터는 넣지 않음). 고치지 않음.
- `common/`: `AbstractDSP.hpp`, `Param.hpp`, `fv3_config.h`, `freeverb/`의 헤더 전부와 쓰는 .cpp 17개
  (원본 Makefile의 목록 그대로).

## 빼거나 바꾼 것
- DPF(플러그인 틀)와 DGL 화면, 그림 데이터, kiss_fft(화면의 스펙트로그램용)는 넣지 않았다.
  화면은 앱의 파라미터 보기로 만진다.
- `common/freeverb/*`: C++17부터 없어진 동적 예외 명세 `throw(std::bad_alloc)` 119곳을 지웠다 (동작 같음).

## 더한 것 (`pocketdaw/`)
- `shim/DistrhoPlugin.hpp`, `shim/extra/ScopedDenormalDisable.hpp`: DSP가 DPF에서 쓰는 `d_isNotEqual`과
  디노멀 가드만 대신 정의한다 (디노멀은 호스트의 `juce::ScopedNoDenormals`가 처리).
- `DragonflyProcessor.h`: DSP 하나를 `juce::AudioProcessor`로 감싼다. 원본 Param 표로 파라미터를 만들고
  (주파수는 가운데를 기하 평균으로), 원본 프리셋을 프로그램 목록으로, 상태는 파라미터 값 + 프리셋 번호를 XML로 저장한다.
- `Dragonfly{Hall,Room,Plate,Early}.cpp`: 네 리버브가 같은 클래스·열거형 이름을 써서, 원본 파일을
  `dragonfly_hall` 같은 네임스페이스 안에 포함한다 (`DragonflyPrelude.h`가 공통 헤더를 먼저 넣어 둠).
  - Hall·Room: 뱅크 5 × 프리셋 5를 "뱅크 / 프리셋" 이름 25개로.
  - Plate: 프리셋 8개, 알고리즘은 고르기 파라미터.
  - Early Reflections: 반사 패턴 8개를 고르기 파라미터와 같은 이름의 프리셋으로.
