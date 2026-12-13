#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include <array>
#include <atomic>
#include <functional>
#include <memory>

namespace pd::stems
{

/** Stem Splitter (Logic 의 Stem Splitter 처럼): 노래 하나를 보컬 · 드럼 · 베이스 · 나머지로 나눈다.
    모델은 Deezer 의 Spleeter 4stems (MIT) 를 tools/convert_spleeter.py 로 바꾼 것. 기기 안에서만 돌고 인터넷은 쓰지 않는다.

    흐름 (Spleeter 와 같다): 44.1kHz 스테레오 → STFT (4096 Hann, 홉 1024) → 아래 1024칸의 크기를 512프레임씩
    U-Net 넷(악기마다 하나)에 넣는다 → 나온 크기의 제곱 비율이 마스크 → 원래 STFT 에 곱해 역STFT.
    Spleeter 는 11kHz 위를 버리지만(zeros) 여기서는 위쪽 띠의 평균 마스크로 나눠 넷을 더하면 원래 소리가 된다. */
enum Stem { vocals = 0, drums = 1, bass = 2, other = 3, numStems = 4 };
const char* stemName (int);
constexpr double modelSampleRate = 44100.0;

/** 읽어 둔 모델 (float32, 약 157MB). 여러 작업이 같이 써도 된다. */
struct Model;
std::shared_ptr<const Model> loadModel (const juce::File&, juce::String& error);

/** 모델 파일 위치: PULSE_STEM_MODEL 환경 변수 → 앱 데이터 폴더 → 실행 파일 근처.
    안드로이드는 처음 한 번 APK 에셋(stems/spleeter4.bin)을 앱 데이터 폴더로 꺼내 둔다 (약 80MB, 몇 초:
    메시지 스레드에서 부르지 말 것). 없으면 빈 File. */
juce::File findModelFile();
/** 모델이 있는지만 (꺼내거나 읽지 않아 빠르다. 화면에서 쓴다). */
bool modelAvailable();

struct Options
{
    /** 11kHz 위를 어떻게 나눌지: true = 위쪽 띠의 평균 마스크 (넷의 합 = 원래 소리), false = Spleeter 처럼 버린다 */
    bool extendHighs = true;
    int threads = 0; // 0 = 기기에 맞게
    /** 0..1 진행. false 를 돌려주면 멈춘다 */
    std::function<bool (float)> progress;
};

/** in(44.1kHz 가 아니면 먼저 바꾼다)을 나눠 outs 의 파일들에 쓴다 (wanted 가 false 인 넷은 쓰지 않는다).
    파일은 44.1kHz 32비트 float WAV. 성공하면 true, 멈추거나 실패하면 false (error 에 까닭). */
bool separate (const Model&, juce::AudioFormatReader& in, const std::array<juce::File, numStems>& outs, const std::array<bool, numStems>& wanted,
               const Options&, juce::String& error);

/** 시험용: 넷 하나(stem)를 한 조각에 돌린다. spec 은 [512][1024][2] 크기, out 도 같은 크기. */
void runNetForTest (const Model&, int stem, const float* spec, float* out);

} // namespace pd::stems
