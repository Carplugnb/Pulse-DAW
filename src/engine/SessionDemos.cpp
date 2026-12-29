// 들어 볼 수 있는 데모 곡
#include "PerfLog.h"
#include "Session.h"
#include "../plugins/wave/PulseWave.h"
#include "SessionInternal.h"
#include "MidiLearnParts.h"
#include "DeviceTuning.h"
#include "Articulations.h"
#include "InputMonitor.h"
#include "Metronome.h"
#include "../plugins/BuiltIns.h"
#include "../bridge/Bridge.h"

namespace pd
{

//==============================================================================
void Session::seedDemo()
{
    // 4마디, Am - Am - F - G. 8분음으로 미는 베이스 + 엇박을 섞은 일렉 피아노 + 패드 + 리드.
    // 베이스는 마디의 마지막 두 음으로 다음 마디의 근음에 다가간다.
    const int bassline[4][8] = { { 45, 45, 45, 45, 45, 45, 43, 44 }, { 45, 45, 45, 45, 45, 45, 45, 43 },
                                 { 41, 41, 41, 41, 41, 41, 41, 42 }, { 43, 43, 43, 43, 43, 43, 43, 44 } };
    const int chords[4][3] = { { 57, 60, 64 }, { 57, 60, 64 }, { 53, 57, 60 }, { 55, 59, 62 } };

    auto* bass = addSoundTrack ("finger", "Bass");
    auto* keys = addSoundTrack ("tine", "Keys");
    auto* pad = addSoundTrack ("stringmachine", "Pad");
    auto* lead = addSoundTrack ("softlead", "Lead");
    setVolumeDb (*pad, -4.0f, false);

    auto* bassClip = createClip (*bass, 0.0, 16.0);
    auto* keysClip = createClip (*keys, 0.0, 16.0);
    auto* padClip = createClip (*pad, 0.0, 16.0);
    auto* leadClip = createClip (*lead, 0.0, 16.0);

    for (int bar = 0; bar < 4; ++bar)
    {
        for (int i = 0; i < 8; ++i)
            bassClip->getSequence().addNote (bassline[bar][i], beatPos (bar * 4.0 + i * 0.5), beatLen (i % 2 == 0 ? 0.45 : 0.35),
                                             i % 4 == 0 ? 112 : i % 2 == 0 ? 100 : 88, 0, nullptr);

        const double comping[4][3] = { { 0.0, 1.25, 86 }, { 1.5, 0.9, 78 }, { 2.5, 0.5, 72 }, { 3.5, 0.4, 80 } }; // 박, 길이, 세기
        for (const auto& hit : comping)
            for (auto pitch : chords[bar])
                keysClip->getSequence().addNote (pitch, beatPos (bar * 4.0 + hit[0]), beatLen (hit[1]), (int) hit[2], 0, nullptr);

        for (auto pitch : chords[bar])
            padClip->getSequence().addNote (pitch, beatPos (bar * 4.0), beatLen (4.0), 70, 0, nullptr);
    }

    // A단조 펜타토닉 리드 (박, 길이, 음)
    const double melody[][3] = { { 0, 1.5, 76 }, { 1.5, 0.5, 74 }, { 2, 1, 72 }, { 3, 1, 69 },
                                 { 4, 1.5, 72 }, { 5.5, 0.5, 74 }, { 6, 2, 76 },
                                 { 8, 1, 77 }, { 9, 1, 76 }, { 10, 1, 74 }, { 11, 1, 72 },
                                 { 12, 1.5, 74 }, { 13.5, 0.5, 72 }, { 14, 2, 71 } };
    for (const auto& m : melody)
        leadClip->getSequence().addNote ((int) m[2], beatPos (m[0]), beatLen (m[1]), 100, 0, nullptr);

    select (bass, bassClip);
}

void Session::seedCanonDemo()
{
    // 파헬벨 캐논 D장조 (퍼블릭 도메인) 의 8화음 진행 · 베이스 · 첫 선율을 Pulse Wave 로. 90 BPM 하프타임, 16마디.
    // 앞 8마디: 패드 · 서브 베이스 · 긴 선율 (하이햇과 킥만), 뒤 8마디: 플럭 아르페지오 · 8분음 선율 · 드럼 전부.
    setBpm (90.0);
    setKey (2, false);

    const int bassLine[8] = { 50, 45, 47, 42, 43, 38, 43, 45 }; // D A B F# G D G A
    const int chords[8][3] = { { 62, 66, 69 }, { 61, 64, 69 }, { 62, 66, 71 }, { 61, 66, 69 },
                               { 62, 67, 71 }, { 62, 66, 69 }, { 62, 67, 71 }, { 61, 64, 69 } };
    const auto synth = [this] (const char* name, const char* preset) -> te::AudioTrack*
    {
        auto* t = addBuiltInTrack ("pulse-wave", name);
        if (t != nullptr)
            if (auto* inst = instrumentOf (*t))
                setProgram (*inst, wave::presetNamed (preset));
        return t;
    };

    auto* drums = addBuiltInTrack ("drums", "Drums");
    auto* bass = synth ("Bass", "퓨처 베이스 저음");
    auto* pad = synth ("Pad", "넓은 소우 패드");
    auto* pluck = synth ("Pluck", "퓨처 플럭");
    auto* lead = synth ("Lead", "슈퍼소우 리드");
    // 다 합쳐 꼭대기가 0 dBFS 에 붙지 않게 여유를 둔다 (전에는 -0.4 dB: 기기에서 소리마다 위상이 달라 넘치면 깨진다)
    if (drums != nullptr) setVolumeDb (*drums, -4.0f, false);
    if (bass != nullptr) setVolumeDb (*bass, -2.0f, false);
    if (pad != nullptr) setVolumeDb (*pad, -6.0f, false);
    if (pluck != nullptr) setVolumeDb (*pluck, -7.0f, false);
    if (lead != nullptr) setVolumeDb (*lead, -6.0f, false);

    const double bars = 16.0, len = bars * 4.0;
    auto* drumClip = drums != nullptr ? createClip (*drums, 0.0, len) : nullptr;
    auto* bassClip = bass != nullptr ? createClip (*bass, 0.0, len) : nullptr;
    auto* padClip = pad != nullptr ? createClip (*pad, 0.0, len) : nullptr;
    auto* pluckClip = pluck != nullptr ? createClip (*pluck, 32.0, 32.0) : nullptr;
    auto* leadClip = lead != nullptr ? createClip (*lead, 0.0, len) : nullptr;
    const auto note = [] (te::MidiClip* c, int pitch, double start, double length, int velocity)
    {
        if (c != nullptr)
            c->getSequence().addNote (pitch, beatPos (start - c->getStartBeat().inBeats()), beatLen (length), velocity, 0, nullptr);
    };

    for (int bar = 0; bar < 16; ++bar)
    {
        const int i = bar % 8;
        const double at = bar * 4.0;
        const bool full = bar >= 8;

        // 베이스: 마디 첫 박에 길게, 뒤 8마디는 셋째 박에 옥타브 위를 한 번 더
        note (bassClip, bassLine[i], at, full ? 2.0 : 3.5, 110);
        if (full)
            note (bassClip, bassLine[i] + 12, at + 2.5, 1.0, 96);

        for (auto pitch : chords[i])
            note (padClip, pitch, at, 4.0, 72);

        // 드럼 (36 킥 · 39 클랩 · 42 닫힌 하이햇 · 46 열린 하이햇 · 49 크래시)
        for (int e = 0; e < 8; ++e)
            note (drumClip, e == 7 && full ? 46 : 42, at + e * 0.5, 0.25, e % 2 == 0 ? 92 : 70);
        note (drumClip, 36, at, 0.5, 120);
        if (full || bar >= 4)
            note (drumClip, 39, at + 2.0, 0.5, 112);
        if (full)
            note (drumClip, 36, at + 1.5, 0.5, 100), note (drumClip, 36, at + 2.75, 0.25, 96);
        if (bar == 8)
            note (drumClip, 49, at, 1.0, 110);

        // 플럭: 화음음을 16분음으로 오르내린다 (뒤 8마디)
        if (full)
        {
            const int arp[8] = { chords[i][0] + 12, chords[i][1] + 12, chords[i][2] + 12, chords[i][1] + 24,
                                 chords[i][2] + 12, chords[i][1] + 12, chords[i][0] + 12, chords[i][1] + 12 };
            for (int s = 0; s < 16; ++s)
                note (pluckClip, arp[s % 8], at + s * 0.25, 0.22, s % 4 == 0 ? 100 : 78);
        }
    }

    // 선율: 앞 8마디는 캐논 첫 선율 (F# E D C# B A B C#, 마디마다 한 음), 뒤 8마디는 8분음으로 움직인다
    const int slow[8] = { 78, 76, 74, 73, 71, 69, 71, 73 };
    for (int bar = 0; bar < 8; ++bar)
        note (leadClip, slow[bar], bar * 4.0, 3.75, 96);
    const int fast[8][8] = { { 74, 78, 81, 79, 78, 74, 78, 76 }, { 74, 71, 74, 69, 67, 71, 69, 67 },
                             { 71, 74, 78, 74, 76, 74, 73, 71 }, { 73, 69, 73, 78, 76, 73, 69, 73 },
                             { 71, 74, 79, 78, 76, 74, 71, 74 }, { 74, 78, 81, 78, 76, 74, 73, 74 },
                             { 71, 74, 76, 79, 78, 76, 74, 71 }, { 73, 76, 81, 79, 76, 73, 69, 73 } };
    for (int bar = 0; bar < 8; ++bar)
        for (int e = 0; e < 8; ++e)
            note (leadClip, fast[bar][e], (8 + bar) * 4.0 + e * 0.5, 0.45, e % 2 == 0 ? 104 : 88);

    setLoopRange (0.0, len);
    if (lead != nullptr)
        select (lead, leadClip);
}

} // namespace pd
