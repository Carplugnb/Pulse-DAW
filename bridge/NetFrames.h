#pragma once

/*  PC 브리지 (네트워크) 규약. Protocol.h의 공유 메모리 대신 TCP로 블록을 주고받는다.

    폰(PocketDAW)과 PC(PocketDAWBridge --serve)가 같은 Wi-Fi에 있을 때:

    1) 찾기: 폰이 UDP 47801로 "POCKETDAW?"를 뿌리면 서버가 "POCKETDAW!|<이름>|<포트>"로 답한다.
    2) 서버 연결 (TCP, 기본 47800, InterprocessConnection + ValueTree):
         pcHello { code }          → 짝짓기 코드(서버 창에 보이는 6자리)가 맞아야 다음 명령을 받는다
         pcList                    → PLUGINS (PC에 있는 플러그인 설명들, xml)
         pcRescan                  → 다시 검사
         pcSpawn                   → { port, token } 플러그인 하나를 띄울 호스트 프로세스 (--listen)
    3) 호스트 연결 (제어: 기존 Protocol.h 메시지 그대로). load에 net=true, token을 붙이면
       공유 메모리 대신 오디오 연결 포트(audioPort)를 답한다.
    4) 오디오 연결 (TCP, InterprocessConnection): 첫 메시지 = token, 그 뒤로 요청/응답 프레임.
       폰은 응답을 몇 블록 늦게 쓰고(지연 버퍼, 기본 30ms) 그만큼을 플러그인 지연으로 알려
       DAW가 맞춰 준다 (Wi-Fi 흔들림을 견디려고).

    보안: 서버는 짝짓기 코드가 맞는 연결만 받고, 호스트는 서버가 검사한 목록에 있는 플러그인만 연다. */

#include <juce_core/juce_core.h>
#include "Protocol.h"

namespace pdbridge::net
{

constexpr int defaultPort = 47800;
constexpr int discoveryPort = 47801;
constexpr const char* discoveryQuery = "POCKETDAW?";
constexpr const char* discoveryAnswer = "POCKETDAW!";

constexpr std::uint32_t requestMagic = 0x504e5251;  // "PNRQ"
constexpr std::uint32_t responseMagic = 0x504e5253; // "PNRS"

namespace msg
{
    constexpr const char* hello = "pcHello";
    constexpr const char* list = "pcList";
    constexpr const char* rescan = "pcRescan";
    constexpr const char* spawn = "pcSpawn";
}

/** 요청 프레임 = SharedBlock의 요청 부분 + 입력 오디오 */
inline void writeRequest (juce::MemoryOutputStream& out, std::uint32_t seq, const SharedBlock& s)
{
    out.writeInt ((int) requestMagic);
    out.writeInt ((int) seq);
    out.writeInt (s.numSamples);
    out.writeInt (s.numInputChannels);
    out.writeInt (s.numOutputChannels);
    out.writeInt (s.nonRealtime);
    out.writeInt (s.hasPosition);
    out.writeInt (s.isPlaying);
    out.writeInt (s.isLooping);
    out.writeInt (s.timeSigNumerator);
    out.writeInt (s.timeSigDenominator);
    out.writeDouble (s.bpm);
    out.writeDouble (s.ppqPosition);
    out.writeDouble (s.ppqLastBarStart);
    out.writeDouble (s.timeInSeconds);
    out.writeInt64 (s.timeInSamples);

    const auto numMidi = juce::jlimit (0, maxMidiEvents, s.numMidiIn);
    out.writeInt (numMidi);
    for (int i = 0; i < numMidi; ++i)
    {
        out.writeInt (s.midiIn[i].sampleOffset);
        out.writeByte ((char) s.midiIn[i].size);
        out.write (s.midiIn[i].data, 3);
    }

    const auto numParams = juce::jlimit (0, maxParamChanges, s.numParamChanges);
    out.writeInt (numParams);
    for (int i = 0; i < numParams; ++i)
    {
        out.writeInt (s.paramChanges[i].index);
        out.writeFloat (s.paramChanges[i].value);
    }

    const auto n = juce::jlimit (0, maxBlockSize, s.numSamples);
    for (int c = 0; c < juce::jlimit (0, maxChannels, s.numInputChannels); ++c)
        out.write (s.audio[c], sizeof (float) * (size_t) n);
}

/** 요청 프레임을 읽어 블록에 채운다. 잘못된 프레임이면 false. */
inline bool readRequest (const juce::MemoryBlock& data, std::uint32_t& seq, SharedBlock& s)
{
    juce::MemoryInputStream in (data, false);
    if ((std::uint32_t) in.readInt() != requestMagic)
        return false;
    seq = (std::uint32_t) in.readInt();
    s.numSamples = juce::jlimit (0, maxBlockSize, in.readInt());
    s.numInputChannels = juce::jlimit (0, maxChannels, in.readInt());
    s.numOutputChannels = juce::jlimit (0, maxChannels, in.readInt());
    s.nonRealtime = in.readInt();
    s.hasPosition = in.readInt();
    s.isPlaying = in.readInt();
    s.isLooping = in.readInt();
    s.timeSigNumerator = in.readInt();
    s.timeSigDenominator = in.readInt();
    s.bpm = in.readDouble();
    s.ppqPosition = in.readDouble();
    s.ppqLastBarStart = in.readDouble();
    s.timeInSeconds = in.readDouble();
    s.timeInSamples = in.readInt64();

    s.numMidiIn = juce::jlimit (0, maxMidiEvents, in.readInt());
    for (int i = 0; i < s.numMidiIn; ++i)
    {
        s.midiIn[i].sampleOffset = in.readInt();
        s.midiIn[i].size = (std::uint8_t) in.readByte();
        in.read (s.midiIn[i].data, 3);
    }

    s.numParamChanges = juce::jlimit (0, maxParamChanges, in.readInt());
    for (int i = 0; i < s.numParamChanges; ++i)
    {
        s.paramChanges[i].index = in.readInt();
        s.paramChanges[i].value = in.readFloat();
    }

    for (int c = 0; c < s.numInputChannels; ++c)
        if (in.read (s.audio[c], (int) (sizeof (float) * (size_t) s.numSamples)) != (int) (sizeof (float) * (size_t) s.numSamples))
            return false;
    return true;
}

/** 응답 프레임 = 출력 오디오 + MIDI 출력 */
inline void writeResponse (juce::MemoryOutputStream& out, std::uint32_t seq, const SharedBlock& s, int numOutputs)
{
    const auto n = juce::jlimit (0, maxBlockSize, s.numSamples);
    const auto outs = juce::jlimit (0, maxChannels, numOutputs);
    out.writeInt ((int) responseMagic);
    out.writeInt ((int) seq);
    out.writeInt (s.processed);
    out.writeInt (n);
    out.writeInt (outs);
    const auto numMidi = juce::jlimit (0, maxMidiEvents, s.numMidiOut);
    out.writeInt (numMidi);
    for (int i = 0; i < numMidi; ++i)
    {
        out.writeInt (s.midiOut[i].sampleOffset);
        out.writeByte ((char) s.midiOut[i].size);
        out.write (s.midiOut[i].data, 3);
    }
    for (int c = 0; c < outs; ++c)
        out.write (s.audio[c], sizeof (float) * (size_t) n);
}

/** 응답 프레임 머리 */
struct ResponseHeader
{
    std::uint32_t seq = 0;
    int processed = 0, numSamples = 0, numOutputs = 0, numMidi = 0;
};

/** 응답 프레임을 읽는다. audio는 [채널][표본] 순서로 이어진 float (numOutputs × numSamples). */
inline bool readResponse (const juce::MemoryBlock& data, ResponseHeader& h, std::vector<MidiEvent>& midi, const float*& audio)
{
    juce::MemoryInputStream in (data, false);
    if ((std::uint32_t) in.readInt() != responseMagic)
        return false;
    h.seq = (std::uint32_t) in.readInt();
    h.processed = in.readInt();
    h.numSamples = juce::jlimit (0, maxBlockSize, in.readInt());
    h.numOutputs = juce::jlimit (0, maxChannels, in.readInt());
    h.numMidi = juce::jlimit (0, maxMidiEvents, in.readInt());
    midi.resize ((size_t) h.numMidi);
    for (auto& e : midi)
    {
        e.sampleOffset = in.readInt();
        e.size = (std::uint8_t) in.readByte();
        in.read (e.data, 3);
    }
    const auto bytes = sizeof (float) * (size_t) h.numSamples * (size_t) h.numOutputs;
    if ((size_t) (in.getTotalLength() - in.getPosition()) < bytes)
        return false;
    audio = reinterpret_cast<const float*> (static_cast<const char*> (data.getData()) + in.getPosition());
    return true;
}

/** 짝짓기 코드 6자리 */
inline juce::String newPairingCode()
{
    return juce::String (100000 + juce::Random::getSystemRandom().nextInt (900000));
}

/** 호스트 토큰 (서버가 띄운 호스트에 붙을 때) */
inline juce::String newToken()
{
    return juce::String::toHexString (juce::Random::getSystemRandom().nextInt64()) + juce::String::toHexString (juce::Random::getSystemRandom().nextInt64());
}

} // namespace pdbridge::net
