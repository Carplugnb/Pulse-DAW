#pragma once

/*  PocketDAW 플러그인 브리지 규약.

    DAW(PocketDAW)와 브리지 호스트(PocketDAWBridge, 플러그인을 대신 띄우는 별도 프로세스)가 같이 쓰는 헤더.
    Windows용 호스트는 Wine(안드로이드에서는 Wine + Box64/FEX) 위에서 돈다.

    - 제어: TCP 루프백 위의 juce::InterprocessConnection. 메시지 하나 = juce::ValueTree 하나.
      Wine 안팎 모두에서 똑같이 동작한다.
    - 오디오: 양쪽이 같은 파일을 메모리에 매핑한 공유 블록. Wine에서는 리눅스 경로 /dev/shm/x 를
      Z:\dev\shm\x 로 열면 같은 메모리를 보게 된다. 블록마다 requestSeq / responseSeq 로 주고받는다.

    프로세스가 따로라서 플러그인이 죽어도 DAW는 살아 있고, 그 트랙만 조용해진다. */

#include <atomic>
#include <cstdint>

namespace pdbridge
{

constexpr std::uint32_t sharedMagic = 0x50444252; // "PDBR"
constexpr std::int32_t protocolVersion = 1;
constexpr std::uint32_t connectionMagic = 0x50444243; // InterprocessConnection 머리표

constexpr int maxChannels = 16;
constexpr int maxBlockSize = 4096;
constexpr int maxMidiEvents = 1024;
constexpr int maxParamChanges = 1024;

struct MidiEvent
{
    std::int32_t sampleOffset;
    std::uint8_t size;
    std::uint8_t data[3];
};

struct ParamChange
{
    std::int32_t index;
    float value;
};

/** 블록마다 주고받는 공유 메모리. DAW가 채우고 requestSeq를 올리면, 호스트가 처리하고 responseSeq를 같은 값으로 맞춘다. */
struct SharedBlock
{
    std::uint32_t magic;
    std::int32_t version;

    alignas (64) std::atomic<std::uint32_t> requestSeq;
    alignas (64) std::atomic<std::uint32_t> responseSeq;
    alignas (64) std::atomic<std::uint32_t> hostHeartbeat;

    // 요청 (DAW → 호스트)
    std::int32_t numSamples;
    std::int32_t numInputChannels;
    std::int32_t numOutputChannels;
    std::int32_t nonRealtime;
    std::int32_t numMidiIn;
    std::int32_t numParamChanges;

    std::int32_t hasPosition;
    std::int32_t isPlaying;
    std::int32_t isLooping;
    std::int32_t timeSigNumerator;
    std::int32_t timeSigDenominator;
    double bpm;
    double ppqPosition;
    double ppqLastBarStart;
    double timeInSeconds;
    std::int64_t timeInSamples;

    // 응답 (호스트 → DAW)
    std::int32_t numMidiOut;
    std::int32_t processed; // 0이면 플러그인이 아직 준비되지 않아 출력이 비어 있음

    ParamChange paramChanges[maxParamChanges];
    MidiEvent midiIn[maxMidiEvents];
    MidiEvent midiOut[maxMidiEvents];
    float audio[maxChannels][maxBlockSize];
};

static_assert (std::atomic<std::uint32_t>::is_always_lock_free, "공유 메모리 신호는 lock-free 여야 한다");

/** 제어 메시지 이름 (ValueTree 타입). */
namespace msg
{
    // 호스트 → DAW
    constexpr const char* hello = "hello";               // version
    constexpr const char* reply = "reply";               // id, ok, error, (명령별 내용)
    constexpr const char* paramChanged = "paramChanged"; // index, value   (플러그인 화면에서 바꿈)
    constexpr const char* gesture = "gesture";           // index, begin
    constexpr const char* infoChanged = "infoChanged";   // latency, program
    constexpr const char* editorClosed = "editorClosed";

    // DAW → 호스트 (모두 id를 붙이고 reply로 답을 받는다)
    constexpr const char* load = "load";           // shm, description(xml), sampleRate, blockSize
    constexpr const char* prepare = "prepare";     // sampleRate, blockSize
    constexpr const char* release = "release";
    constexpr const char* getState = "getState";   // → data
    constexpr const char* setState = "setState";   // data
    constexpr const char* setProgram = "setProgram"; // index → program
    constexpr const char* loadPreset = "loadPreset"; // name, data → program  (.fxp·.fxb·.vstpreset)
    constexpr const char* savePreset = "savePreset"; // → data, ext
    constexpr const char* paramText = "paramText"; // index, value → text
    constexpr const char* textToValue = "textToValue"; // index, text → value
    constexpr const char* showEditor = "showEditor";
    constexpr const char* hideEditor = "hideEditor";
    // 플러그인 화면을 DAW 안에 그림으로 (Wine null 드라이버: 화면 밖 표면을 담아 보낸다)
    constexpr const char* editorOpen = "editorOpen";   // → width, height (화면 크기 안으로 줄였으면 scale)
    constexpr const char* editorFrame = "editorFrame"; // full → width, height, x, y, w, h, data (BGRA, 바뀐 곳만). redrawOnly: 다시 그리게만 (그림 없이)
    constexpr const char* editorInput = "editorInput"; // action(move·down·up·rdown·rup·wheel·text·key), x, y, delta, text, key
    constexpr const char* editorClose = "editorClose";
    constexpr const char* ping = "ping"; // 답하는지 본다 (예전 호스트는 ok=false 로 답한다: 그것도 답이다). hold: 시험용, 이만큼(ms) 붙잡고 있다가
    // 같은 Wine 프로세스에 플러그인 하나를 더 (메모리 아끼기): 호스트가 port 로 새 연결을 만들어 따로 하나를 맡는다
    constexpr const char* spawnSession = "spawnSession"; // port → ok
    constexpr const char* quit = "quit";                 // 이 연결(플러그인)만 끝낸다. 마지막이면 프로세스도
}

} // namespace pdbridge
