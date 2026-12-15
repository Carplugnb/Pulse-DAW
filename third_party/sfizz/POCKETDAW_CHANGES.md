# PocketDAW에서 바꾼 점

원본: https://github.com/sfztools/sfizz (커밋 93a3498, 2026-12-12), BSD 2-Clause.
Pulse Orchestra(`src/plugins/orchestra/`)의 SFZ 엔진으로 앱 안에 직접 컴파일하려고 아래만 바꿨어요.
다시 들여올 때는 `tools/vendor_sfizz.sh <sfizz 소스> <CPM 캐시>`를 돌린 뒤 아래 '고친 파일'을 다시 적용해요.

## 들여온 것

- `src/`: sfizz 라이브러리 소스 전부 (클라이언트·플러그인·테스트 제외)
- `external/`: atomic_queue(MIT), cephes(Netlib), cpuid(BSD-3), hiir(WTFPL), jsl(Boost 1.0), kiss_fft(BSD-3),
  spline(BSD-3), st_audiofile(BSD-2), ThreadPool(zlib)
- `libs/abseil`: Abseil 20260817.0(Apache-2.0)의 헤더와, sfizz가 실제로 링크하는 `.cc` 42개만
  (sfizz를 정적 링크한 시험 프로그램의 링크 맵에서 뽑음)
- `libs/pugixml`(MIT), `libs/dr_libs`(dr_wav·dr_flac·dr_mp3, 퍼블릭 도메인/MIT-0), `libs/libaiff`(MIT 계열)
- 컴파일할 파일 목록은 `pocketdaw/sources.txt` 하나 (CMakeLists.txt와 tools/gen_jucer.py가 같이 읽음)

## 빼거나 바꿔 낀 것

- **WavPack**: 디코더(C 25개 + x64 어셈블리)를 넣지 않고 `pocketdaw/wavpack.h`(빈 함수)를 대신 넣음.
  오케스트라 라이브러리는 WAV라서 .wv 파일은 '읽을 수 없는 파일'로 처리됨
- **tuning-library**: sfizz에 든 옛 판(`external/tunings`) 대신 Dexed가 가진 헤더 전용 새 판을 같이 씀
  (같은 `Tunings` 이름공간이 두 벌 링크되면 Dexed 쪽 함수가 옛 판으로 바뀔 수 있어서)
- **simde**: OB-Xf가 가진 같은 버전(0.8.2)을 같이 씀
- `pocketdaw/GitBuildId.c`: 원래 빌드할 때 만들어지는 파일을 고정 값으로
- `st_info.c`(명령줄 도구), hiir의 `PolyphaseIir2Designer.cpp`(쓰지 않음), `st_audiofile_sndfile.c`(libsndfile용) 뺌

## 고친 파일

- `src/sfizz/effects/impl/ResonantArrayAVX.{h,cpp}`, `ResonantStringAVX.{h,cpp}`: AVX판은 `__AVX__`(-mavx)로 빌드할 때만
  들어가게 함. 원래는 sfizz CMake가 이 파일들에만 -mavx를 주는데, 안드로이드(Projucer)는 파일별 옵션이 없어서.
  `src/sfizz/effects/Strings.cpp`: AVX판이 없으면 SSE판(x86)이나 스칼라판(ARM)을 씀. ('strings' 공명 이펙트에만 해당)
