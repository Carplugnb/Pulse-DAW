// LMMS 프로젝트 (.mmp · .mmpz) 가져오기: 음표 · 비트 패턴 · 트랙 음량 · 팬 · 음소거를 Pulse 트랙으로.
// 신스 트랙은 Pulse Wave (이름으로 프리셋을 고른다), 샘플 드럼 트랙은 Pulse Drums 하나로 모은다 (샘플을 쓰지 않는다).
// LMMS 의 이펙트 · 믹서 경로 · 악기 손잡이 오토메이션은 아직 옮기지 않고 보고에 센다.
#include "Session.h"
#include "../plugins/wave/PulseWave.h"
#include <map>

namespace pd
{
namespace
{
    constexpr double ticksPerBeat = 48.0; // LMMS: 한 마디 192 틱 (4/4)

    struct Note { double tick = 0, length = 0; int key = 60, velocity = 100; };
    struct Part
    {
        juce::String name, instrument, sample;
        float gain = 1.0f, pan = 0.0f;
        bool muted = false;
        int baseNote = 57;
        std::vector<Note> notes;
    };

    /** .mmpz 는 Qt qCompress (앞 4바이트 길이 + zlib). */
    juce::String readProjectText (juce::InputStream& in)
    {
        juce::MemoryBlock data;
        in.readIntoMemoryBlock (data);
        if (data.getSize() > 4 && static_cast<const char*> (data.getData())[0] != '<')
        {
            juce::MemoryInputStream raw (static_cast<const char*> (data.getData()) + 4, data.getSize() - 4, false);
            juce::GZIPDecompressorInputStream unzip (&raw, false, juce::GZIPDecompressorInputStream::zlibFormat);
            juce::MemoryBlock out;
            unzip.readIntoMemoryBlock (out);
            return out.toString();
        }
        return data.toString();
    }

    /** 드럼 샘플 이름 → Pulse Drums 패드 (GM 자리, 36..51). */
    int drumPadFor (const juce::String& sample)
    {
        const auto s = sample.toLowerCase();
        if (s.contains ("kick") || s.contains ("bassdrum") || s.contains ("bd")) return 36;
        if (s.contains ("rim") || s.contains ("sidestick")) return 37;
        if (s.contains ("clap")) return 39;
        if (s.contains ("snare") || s.contains ("sd")) return 38;
        if (s.contains ("hat_o") || s.contains ("hihat_open") || s.contains ("open")) return 46;
        if (s.contains ("hat") || s.contains ("hh")) return 42;
        if (s.contains ("shaker") || s.contains ("pedal")) return 44;
        if (s.contains ("crash") || s.contains ("cymbal")) return 49;
        if (s.contains ("ride") || s.contains ("bell")) return 51;
        if (s.contains ("tom"))
        {
            const auto n = s.retainCharacters ("0123456789").getIntValue();
            return n <= 3 ? 41 : n == 4 ? 45 : 48;
        }
        return 37;
    }

    /** 이름에 어울리는 Pulse Wave 프리셋 */
    const char* presetFor (const juce::String& name, const juce::String& instrument)
    {
        const auto n = name.toLowerCase();
        if (instrument == "lb302") return "애시드";
        if (n.contains ("bass")) return "퓨처 베이스 저음";
        if (n.contains ("pad") || n.contains ("chord") || n.contains ("string")) return "넓은 소우 패드";
        if (n.contains ("bell")) return "맑은 종";
        if (n.contains ("arp") || n.contains ("pluck")) return "슈퍼소우 플럭";
        if (n.contains ("lead") || n.contains ("saw") || n.contains ("hit")) return "슈퍼소우 리드";
        return "네모 리드";
    }

    float gainFromPercent (const juce::XmlElement& e, const char* attr, float fallback)
    {
        if (e.hasAttribute (attr))
            return (float) e.getDoubleAttribute (attr) / 100.0f;
        if (auto* child = e.getChildByName (attr)) // 오토메이션이 걸린 손잡이는 자식 요소로 저장된다
            return (float) child->getDoubleAttribute ("value", fallback * 100.0) / 100.0f;
        return fallback;
    }

    /** 트랙 하나 (song 또는 비트 패턴 안의 instrument 트랙) 를 읽는다. */
    Part readPart (const juce::XmlElement& track, const std::map<int, float>& fxGain)
    {
        Part p;
        p.name = track.getStringAttribute ("name");
        p.muted = track.getIntAttribute ("muted") != 0;
        if (auto* it = track.getChildByName ("instrumenttrack"))
        {
            p.gain = gainFromPercent (*it, "vol", 1.0f);
            p.pan = juce::jlimit (-1.0f, 1.0f, gainFromPercent (*it, "pan", 0.0f));
            p.baseNote = it->getIntAttribute ("basenote", 57);
            if (const auto f = fxGain.find (it->getIntAttribute ("fxch", 0)); f != fxGain.end())
                p.gain *= f->second;
            if (auto* inst = it->getChildByName ("instrument"))
            {
                p.instrument = inst->getStringAttribute ("name");
                if (auto* afp = inst->getChildByName ("audiofileprocessor"))
                    p.sample = afp->getStringAttribute ("src").fromLastOccurrenceOf ("/", false, false);
            }
        }
        return p;
    }

    void readNotes (const juce::XmlElement& pattern, double offsetTicks, std::vector<Note>& out, double repeatUntil = -1.0, double period = 0.0)
    {
        if (pattern.getIntAttribute ("muted") != 0)
            return;
        for (auto* n : pattern.getChildWithTagNameIterator ("note"))
        {
            Note note;
            note.tick = n->getDoubleAttribute ("pos");
            note.length = n->getDoubleAttribute ("len");
            note.key = n->getIntAttribute ("key", 57);
            note.velocity = juce::jlimit (1, 127, juce::roundToInt (n->getDoubleAttribute ("vol", 100.0)));
            if (period > 0.0)
            {
                for (double at = 0.0; offsetTicks + at < repeatUntil; at += period)
                    if (offsetTicks + at + note.tick < repeatUntil)
                    {
                        auto copy = note;
                        copy.tick += offsetTicks + at;
                        out.push_back (copy);
                    }
            }
            else
            {
                note.tick += offsetTicks;
                out.push_back (note);
            }
        }
    }
}

int Session::importLmms (juce::InputStream& in, const juce::String& fileName, juce::String& report)
{
    const ScopedNotifyOnce once (*this); // 트랙이 여럿이어도 화면은 끝에 한 번만 고친다
    const auto text = readProjectText (in);
    auto xml = juce::parseXML (text);
    if (xml == nullptr || ! xml->hasTagName ("lmms-project"))
    {
        report = juce::String::fromUTF8 ("LMMS 프로젝트로 읽을 수 없어요");
        return 0;
    }
    auto* song = xml->getChildByName ("song");
    auto* container = song != nullptr ? song->getChildByName ("trackcontainer") : nullptr;
    if (container == nullptr)
    {
        report = juce::String::fromUTF8 ("LMMS 프로젝트에 곡이 없어요");
        return 0;
    }

    if (auto* head = xml->getChildByName ("head"))
    {
        setBpm (juce::jlimit (20.0, 400.0, head->getDoubleAttribute ("bpm", 120.0)));
        setTimeSignature (head->getIntAttribute ("timesig_numerator", 4), head->getIntAttribute ("timesig_denominator", 4));
    }

    // 믹서 채널 음량 (트랙 음량에 곱한다)
    std::map<int, float> fxGain;
    int skippedEffects = 0;
    if (auto* mixer = song->getChildByName ("fxmixer"))
        for (auto* ch : mixer->getChildWithTagNameIterator ("fxchannel"))
        {
            const auto num = ch->getIntAttribute ("num");
            fxGain[num] = (float) ch->getDoubleAttribute ("volume", 1.0) * (ch->getIntAttribute ("muted") != 0 ? 0.0f : 1.0f);
            if (auto* chain = ch->getChildByName ("fxchain"))
                skippedEffects += chain->getNumChildElements();
        }
    const auto masterGain = fxGain.count (0) ? fxGain[0] : 1.0f;

    std::vector<Part> parts;
    int skippedAutomation = 0;
    double endTick = 0.0;
    for (auto* track : container->getChildWithTagNameIterator ("track"))
    {
        const auto type = track->getIntAttribute ("type");
        if (type == 0)
        {
            auto p = readPart (*track, fxGain);
            for (auto* pattern : track->getChildWithTagNameIterator ("pattern"))
                readNotes (*pattern, pattern->getDoubleAttribute ("pos"), p.notes);
            parts.push_back (std::move (p));
        }
        else if (type == 1) // 비트 · 베이스라인: 노래 위의 칸(bbtco)마다 안의 패턴을 되풀이
        {
            auto* bb = track->getChildByName ("bbtrack");
            auto* inner = bb != nullptr ? bb->getChildByName ("trackcontainer") : nullptr;
            if (inner == nullptr)
                continue;
            for (auto* sub : inner->getChildWithTagNameIterator ("track"))
            {
                if (sub->getIntAttribute ("type") != 0)
                    continue;
                auto p = readPart (*sub, fxGain);
                p.muted = p.muted || track->getIntAttribute ("muted") != 0;
                for (auto* tco : track->getChildWithTagNameIterator ("bbtco"))
                {
                    const auto pos = tco->getDoubleAttribute ("pos"), len = tco->getDoubleAttribute ("len");
                    for (auto* pattern : sub->getChildWithTagNameIterator ("pattern"))
                    {
                        const auto steps = juce::jmax (1, pattern->getIntAttribute ("steps", 16));
                        readNotes (*pattern, pos, p.notes, pos + len, steps * 12.0); // 한 칸 = 16분음 = 12 틱
                    }
                }
                parts.push_back (std::move (p));
            }
        }
        else if (type == 5)
            for (auto* ap : track->getChildWithTagNameIterator ("automationpattern"))
                skippedAutomation += ap->getNumChildElements() > 0 ? 1 : 0;
    }

    // 드럼 샘플 트랙은 Pulse Drums 하나로, 나머지는 Pulse Wave 하나씩
    std::vector<Note> drumNotes;
    int added = 0;
    for (auto& p : parts)
    {
        for (const auto& n : p.notes)
            endTick = juce::jmax (endTick, n.tick + juce::jmax (12.0, n.length));
        if (p.notes.empty() || p.name.containsIgnoreCase ("sidechain")) // 덕킹용 신호 트랙은 소리 내지 않는다
            continue;
        if (p.instrument == "audiofileprocessor")
        {
            const auto pad = drumPadFor (p.sample.isNotEmpty() ? p.sample : p.name);
            const auto scale = p.muted ? 0.0f : juce::jlimit (0.0f, 1.6f, p.gain * masterGain);
            for (auto n : p.notes)
            {
                n.key = pad;
                n.length = 12.0;
                n.velocity = juce::jlimit (0, 127, juce::roundToInt (n.velocity * scale));
                if (n.velocity > 0)
                    drumNotes.push_back (n);
            }
        }
    }

    const auto beats = juce::jmax (4.0, std::ceil (endTick / 192.0) * 4.0);
    const auto fill = [&] (te::AudioTrack& t, const std::vector<Note>& notes, int transpose)
    {
        if (auto* clip = createClip (t, 0.0, beats))
            for (const auto& n : notes)
                clip->getSequence().addNote (juce::jlimit (0, 127, n.key + transpose), beatPos (n.tick / ticksPerBeat),
                                             beatLen (juce::jmax (0.05, (n.length > 0 ? n.length : 12.0) / ticksPerBeat)),
                                             n.velocity, 0, nullptr);
    };

    if (! drumNotes.empty())
        if (auto* drums = addBuiltInTrack ("drums", "Drums"))
        {
            fill (*drums, drumNotes, 0);
            ++added;
        }

    for (auto& p : parts)
    {
        if (p.notes.empty() || p.instrument == "audiofileprocessor" || p.name.containsIgnoreCase ("sidechain"))
            continue;
        auto* t = addBuiltInTrack ("pulse-wave", p.name.isNotEmpty() ? p.name : p.instrument);
        if (t == nullptr)
            continue;
        if (auto* inst = instrumentOf (*t))
            setProgram (*inst, wave::presetNamed (presetFor (p.name, p.instrument)));
        // LMMS 음 번호 57 = A4 (MIDI 69). 악기 기준음을 옮겼으면 그만큼 (기본 57).
        fill (*t, p.notes, 12 + (57 - p.baseNote));
        const auto gain = p.gain * masterGain;
        setVolumeDb (*t, juce::jlimit (-60.0f, 6.0f, juce::Decibels::gainToDecibels (gain, -60.0f)), false);
        setPan (*t, p.pan, false);
        if (p.muted)
            setMute (*t, true);
        ++added;
    }

    setLoopRange (0.0, beats);
    report = juce::String (added) + juce::String::fromUTF8 ("개 트랙을 가져왔어요 (") + fileName + ")";
    if (skippedEffects > 0 || skippedAutomation > 0)
        report << juce::String::fromUTF8 (" · 아직 옮기지 않은 것: 이펙트 ") << skippedEffects
               << juce::String::fromUTF8 ("개, 오토메이션 ") << skippedAutomation << juce::String::fromUTF8 ("개");
    return added;
}
} // namespace pd
