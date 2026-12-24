#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <atomic>
#include <memory>
#include <vector>

namespace pd::sounds
{

/** 녹음한 악기의 소리 묶음 하나 (<id>.psnd, 만드는 법은 tools/sounds/build_instruments.py · docs/SOUNDS.md).

    표본마다 앞부분만 미리 풀어 두고, 치는 순간 나머지를 뒤 스레드가 앞질러 가며 푼다 (Stream).
    그래서 큰 피아노도 켜자마자 치고, 메모리는 실제로 친 음만큼만 쓴다. 같은 묶음을 쓰는 트랙끼리 함께 쓴다. */
class SoundPack
{
public:
    enum class Trigger { attack, release, pedalDown, pedalUp };

    struct Group
    {
        juce::String name;
        Trigger trigger = Trigger::attack;
    };

    struct Zone
    {
        int group = 0, sample = 0;
        int lo = 0, hi = 127, vlo = 0, vhi = 127, vel = 64; // vel: 이 층을 대표하는 세기
        float root = 60.0f, gain = 0.0f, pan = 0.0f;       // root: 녹음의 실제 음높이 (소수까지), gain: dB
        int turn = 0, turns = 1;                            // 번갈아 치기
    };

    /** 표본 하나. 소리를 내는 동안 hold() / release() 로 잡아 둔다. */
    struct Sample
    {
        juce::int64 at = 0;
        int bytes = 0, frames = 0, channels = 1;
        int loopStart = 0, loopEnd = 0;   // loopEnd == 0: 고리 없음
        float fall = 0.0f;                // 고리에 든 뒤 1초마다 줄어드는 dB
        int headFrames = 0;

        juce::HeapBlock<juce::int16> head;
        std::atomic<int> headReady { 0 };

        // 나머지: 뒤 스레드가 잡고 푼다. 아무도 안 쓰고 메모리가 모자라면 지운다
        std::atomic<juce::int16*> body { nullptr };
        std::atomic<int> bodyReady { 0 };
        std::atomic<int> users { 0 };     // 음수: 지우는 중
        mutable std::atomic<int> want { 0 };      // 소리가 읽고 있는 가장 먼 자리
        std::atomic<bool> asked { false };
        juce::uint32 lastUse = 0;         // 뒤 스레드만

        ~Sample() { std::free (body.load()); }
    };

    ~SoundPack();

    juce::String id, name, licence, credit, url;
    double rate = 48000.0;
    std::vector<Group> groups;
    std::vector<Zone> zones;

    int numSamples() const { return (int) samples_.size(); }
    Sample& sample (int i) const { return *samples_[(size_t) i]; }
    int groupIndex (const juce::String& groupName) const;

    /** 앞부분이 다 풀렸는지 (0 … 1) */
    float progress() const { return samples_.empty() ? 1.0f : (float) headsDone_.load() / (float) samples_.size(); }
    bool ready() const { return headsDone_.load() >= (int) samples_.size(); }
    bool waitUntilReady (int timeoutMs) const;
    /** 이 표본을 끝까지 푼다 (파일로 뽑을 때: 뒤 스레드를 기다리지 않는다) */
    void decodeAll (Sample&) const;
    /** 압축을 푼 소리가 차지하는 메모리 (바이트) */
    juce::int64 memoryUsed() const;

    //==============================================================================
    // 오디오 스레드
    void hold (Sample&) const;
    static void letGo (Sample&);
    /** pos 부터 n 표본을 실수로 꺼낸다 (고리는 이어서). 아직 안 풀린 곳은 0 이고 false 를 준다. */
    static bool read (const Sample&, juce::int64 pos, int n, float* left, float* right);

    //==============================================================================
    /** 앱에 든 묶음을 함께 쓴다 (sounds/packs/<id>.psnd): 같은 묶음을 쓰는 트랙이 여럿이어도 메모리는 하나.
        바로 돌아오고 소리는 뒤에서 채워진다. 못 읽으면 nullptr 와 까닭. */
    static std::shared_ptr<SoundPack> get (const juce::String& id, juce::String& error);
    /** 이미 메모리에 비춰 둔 것을 연다. owner 는 묶음이 사는 동안 붙들고 있는다. */
    static std::shared_ptr<SoundPack> open (std::shared_ptr<void> owner, const char* data, size_t size, juce::String& error);
    static std::shared_ptr<SoundPack> open (const juce::File&, juce::String& error);

    /** 뒤 스레드가 쓸 수 있는 메모리 (바이트). 기기 RAM 에 맞춰 정한다. */
    static void setMemoryBudget (juce::int64 bytes);
    static juce::int64 memoryBudget();

private:
    friend class SoundStreamer;
    SoundPack() = default;
    bool parse (juce::String& error);
    static void startLoading (const std::shared_ptr<SoundPack>&);
    std::unique_ptr<juce::AudioFormatReader> reader (const Sample&) const;
    bool decodeHead (Sample&) const;

    std::shared_ptr<void> owner_;
    const char* data_ = nullptr;
    size_t size_ = 0;
    std::vector<std::unique_ptr<Sample>> samples_;
    std::atomic<int> headsDone_ { 0 };
};

} // namespace pd::sounds
