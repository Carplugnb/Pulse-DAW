# PocketDAW에서 쓰는 방식 (Neural Amp Modeler Core → 내장 이펙트 NAM Amp)

원본: https://github.com/sdatkinson/NeuralAmpModelerCore (커밋 a17870c3, MIT, Steven Atkinson).
`NAM/` 폴더는 원본 그대로이고, 고친 곳은 없다.

## 함께 넣은 것
- `Dependencies/nlohmann/json.hpp` — nlohmann json (MIT). 안드로이드 빌드가 `-fno-char8_t`라서 `std::filesystem::path` 변환 두 곳의
  C++20 분기를 `__cpp_char8_t`가 있을 때만 쓰게 했다 (없으면 C++17 방식 `u8path`).
- `eigen/` — Eigen 3.4.0 헤더 (MPL-2.0). `EIGEN_MPL2_ONLY`로 빌드해 MPL2가 아닌 코드는 쓰지 않고,
  LGPL 전용 파일(`IterativeLinearSolvers/IncompleteLUT.h`)은 뺐다. `unsupported/Eigen/FFT`는 kissfft 경로만 쓴다.

## 더한 것
- `pocketdaw/NamAdapter.cpp` — JUCE 프로세서 "NAM Amp".
  - .nam 모델과 캐비닛 IR(.wav)을 프리셋처럼 불러온다 (`Presets/NAM Amp` 폴더, 파일 탐색기 가져오기).
  - 모델·IR을 상태 안에 통째로 압축해 넣어, 프로젝트를 다른 기기로 옮겨도 같은 소리가 난다.
  - 지연 0: 모델은 블록 단위로 바로 처리하고, IR은 JUCE Convolution 0 지연 모드.
  - 모델 교체는 메시지 스레드에서 준비하고, 오디오 스레드는 try-lock으로 막히지 않는다.
  - 입력·출력 게인, 노이즈 게이트, 캐비닛 켜고 끄기. 기타는 모노라 첫 입력 채널을 쓴다.
- 빌드 정의: `NAM_SAMPLE_FLOAT=1`(float로 계산), `NAM_ENABLE_A2_FAST=1`, `EIGEN_MPL2_ONLY=1`.
  arm64에서는 Eigen이 NEON으로 벡터화된다.
