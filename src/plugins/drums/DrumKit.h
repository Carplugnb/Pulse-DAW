#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <array>
#include <atomic>
#include <memory>
#include <vector>

namespace pd::drums
{

/** 녹음한 드럼 킷 하나 (resources/sounds/drums/<id>, 만드는 법은 tools/sounds/build_drums.py).

    소리는 세 갈래로 나뉘어 있다: 가까운 마이크(모노) · 위 마이크(스테레오) · 방(스테레오).
    갈래마다 긴 Ogg 하나이고, 타격 하나는 그 안의 한 토막이다. 뒤 스레드가 앞에서부터 풀며
    ready 를 올린다: 킥 · 스네어 · 하이햇이 앞에 있어서 다 풀리기 전에도 먼저 소리가 난다. */
struct DrumKit
{
    static constexpr int numParts = 3; // close · over · room
    static constexpr int channels[numParts] = { 1, 2, 2 };

    struct Slice { int start = 0, length = 0; float gain = 0.0f; };
    struct Hit { std::array<Slice, numParts> part; };
    struct Layer { int upTo = 127, first = 0, count = 0; }; // 세기 upTo 까지, hits[first … first + count)
    struct Pad
    {
        int note = 0, choke = 0;
        bool ring = false;   // 심벌: 다시 쳐도 앞 소리가 남는다
        float pan = 0.0f;    // 가까운 마이크의 자리 (-1 왼쪽 … 1 오른쪽)
        juce::String name;
        std::vector<Layer> layers;
    };

    juce::String id, name, credit;
    double rate = 48000.0;
    std::vector<Pad> pads;
    std::vector<Hit> hits;
    std::array<juce::int16, 128> padOf {}; // 음 → pads 번호 (-1 = 없음)

    std::array<juce::HeapBlock<juce::int16>, numParts> pcm;
    std::array<int, numParts> frames {};
    std::array<std::atomic<int>, numParts> ready {};

    bool available (const Hit& h) const
    {
        for (int p = 0; p < numParts; ++p)
            if (h.part[(size_t) p].length > 0 && h.part[(size_t) p].start + h.part[(size_t) p].length > ready[(size_t) p].load (std::memory_order_acquire))
                return false;
        return true;
    }
    bool complete() const
    {
        for (int p = 0; p < numParts; ++p)
            if (ready[(size_t) p].load (std::memory_order_acquire) < frames[(size_t) p])
                return false;
        return true;
    }

    /** 색인(kit.json)만 읽는다: 소리는 비어 있다. 못 읽으면 nullptr. */
    static std::shared_ptr<DrumKit> readIndex (const juce::String& id);
    /** 한 갈래의 소리를 끝까지 푼다 (뒤 스레드). keep 이 false 를 주면 멈춘다. */
    bool decodePart (int part, const std::function<bool()>& keep);

    /** 앱에 들어 있는 킷을 함께 쓴다: 같은 킷을 쓰는 트랙이 여럿이어도 메모리는 하나.
        바로 돌아오고, 소리는 뒤에서 채워진다. 킷이 없으면 nullptr. */
    static std::shared_ptr<const DrumKit> get (const juce::String& id);
    /** 다 풀릴 때까지 기다린다 (파일로 뽑을 때 · 시험). */
    bool waitUntilComplete (int timeoutMs) const;
};

} // namespace pd::drums
