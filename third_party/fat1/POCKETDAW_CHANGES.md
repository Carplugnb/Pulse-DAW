# Pulse 에서 바꾼 점

원본: https://github.com/x42/fat1.lv2 (`src/` 의 retuner · resampler, 커밋은 UPSTREAM_COMMIT). 라이선스 GPLv2 이상 (COPYING).

- `retuner.h` / `retuner.cc`: FFTW3 대신 `juce::dsp::FFT` 를 쓴다.
  - `_fftFdata` 는 re/im 이 번갈아 놓인 float 버퍼 (`_fftFdata[i][0]` → `_fftFdata[2 * i]`, `[i][1]` → `[2 * i + 1]`).
  - `r2c` / `c2r` 도우미를 더했다. 역변환 결과는 FFTW 처럼 정규화하지 않은 값(N 배)이 되게 맞춘다.
- 나머지 (resampler 등) 는 그대로.
- LV2 껍데기(fat1.cc)는 쓰지 않는다. Pulse 쪽 껍데기는 `src/plugins/tune/PulseTune.h`.
