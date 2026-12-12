/* WavPack(.wv) 대신 넣는 빈 헤더.

   sfizz의 st_audiofile은 WAV·FLAC·MP3·OGG·AIFF·WavPack을 읽는다. PocketDAW가 쓰는 오케스트라 라이브러리
   (VSCO 2 CE, VPO 등)는 WAV라서 WavPack 디코더(C 파일 25개와 x64 어셈블리)는 넣지 않는다.
   열기 함수가 늘 NULL을 돌려주므로 .wv 파일은 "읽을 수 없는 파일"로 처리되고, 나머지 함수는 불리지 않는다. */
#pragma once
#include <stdint.h>
#include <stddef.h>

typedef struct WavpackContext WavpackContext;
#define OPEN_FILE_UTF8 0x80000000
#define MODE_FLOAT 0x8

static inline WavpackContext* WavpackOpenFileInput (const char* n, char* e, int f, int o) { (void) n; (void) e; (void) f; (void) o; return NULL; }
static inline WavpackContext* WavpackOpenRawDecoder (void* a, int32_t b, void* c, int32_t d, int16_t v, char* e, int f, int o)
{ (void) a; (void) b; (void) c; (void) d; (void) v; (void) e; (void) f; (void) o; return NULL; }
static inline WavpackContext* WavpackCloseFile (WavpackContext* w) { (void) w; return NULL; }
static inline int WavpackGetNumChannels (WavpackContext* w) { (void) w; return 0; }
static inline uint32_t WavpackGetSampleRate (WavpackContext* w) { (void) w; return 0; }
static inline int64_t WavpackGetNumSamples64 (WavpackContext* w) { (void) w; return 0; }
static inline int WavpackGetBitsPerSample (WavpackContext* w) { (void) w; return 0; }
static inline int WavpackGetMode (WavpackContext* w) { (void) w; return 0; }
static inline int WavpackSeekSample64 (WavpackContext* w, int64_t s) { (void) w; (void) s; return 0; }
static inline uint32_t WavpackUnpackSamples (WavpackContext* w, int32_t* b, uint32_t n) { (void) w; (void) b; (void) n; return 0; }
