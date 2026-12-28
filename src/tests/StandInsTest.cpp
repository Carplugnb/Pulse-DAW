// 다른 판에서 만든 곡의 시험 (StandInsTest.h)
#include "StandInsTest.h"
#include "TestUtils.h"
#include "OwnSoundsTest.h"
#include "../engine/MoveIn.h"
#include "../engine/Presets.h"
#include "../engine/Session.h"
#include "../engine/StandIns.h"
#include "../plugins/wave/PresetImport.h"

namespace pd
{

namespace standinstest
{
    using juce::String;

    /** 한 음의 소리를 잰 것: 크기 · 밝기 · 켜지고 꺼지는 시간 · 옥타브마다의 크기 */
    struct Heard
    {
        float level = -120.0f, bright = 0.0f, attack = 0.0f, fall = 0.0f;
        std::array<float, 10> bands {};
    };

    inline juce::AudioBuffer<float> note (juce::AudioProcessor& p, int pitch, double held, double seconds)
    {
        p.setPlayConfigDetails (0, 2, ownsounds::rate, ownsounds::block);
        p.prepareToPlay (ownsounds::rate, ownsounds::block);
        const auto offAt = (int) (held * ownsounds::rate / ownsounds::block);
        auto out = ownsounds::run (p, seconds, [&] (int i, juce::AudioBuffer<float>&, juce::MidiBuffer& m)
        {
            if (i == 2)
                m.addEvent (juce::MidiMessage::noteOn (1, pitch, 0.8f), 0);
            if (i == offAt)
                m.addEvent (juce::MidiMessage::noteOff (1, pitch), 0);
        });
        p.releaseResources();
        return out;
    }

    inline Heard hear (const juce::AudioBuffer<float>& b, double held)
    {
        Heard h;
        constexpr int hop = 480;
        std::vector<float> env;
        for (int at = 0; at + hop <= b.getNumSamples(); at += hop)
            env.push_back (juce::Decibels::gainToDecibels (juce::jmax (b.getRMSLevel (0, at, hop), b.getRMSLevel (1, at, hop)), -120.0f));
        const auto top = *std::max_element (env.begin(), env.end());
        const auto on = std::find_if (env.begin(), env.end(), [&] (float v) { return v > top - 60.0f; }) - env.begin();
        const auto up = std::find_if (env.begin(), env.end(), [&] (float v) { return v > top - 3.0f; }) - env.begin();
        const auto off = (int) (held * 100.0);
        auto down = off;
        while (down < (int) env.size() && env[(size_t) down] > env[(size_t) off] - 20.0f)
            ++down;
        h.attack = (float) (up - on) * 0.01f;
        h.fall = (float) (down - off) * 0.01f;
        h.level = juce::Decibels::gainToDecibels (b.getRMSLevel (0, 4800, (int) (held * ownsounds::rate) - 4800), -120.0f);

        constexpr int order = 15, size = 1 << order;
        juce::dsp::FFT fft (order);
        juce::dsp::WindowingFunction<float> window (size, juce::dsp::WindowingFunction<float>::hann);
        std::vector<float> data (size * 2, 0.0f);
        const auto from = juce::jlimit (0, juce::jmax (0, b.getNumSamples() - size), (int) (up * hop));
        for (int i = 0; i < size && from + i < b.getNumSamples(); ++i)
            data[(size_t) i] = 0.5f * (b.getSample (0, from + i) + b.getSample (1, from + i));
        window.multiplyWithWindowingTable (data.data(), size);
        fft.performFrequencyOnlyForwardTransform (data.data(), true);
        double sum = 0, weighted = 0;
        std::array<double, 10> power {};
        for (int i = 1; i < size / 2; ++i)
        {
            const auto hz = i * ownsounds::rate / size, e = (double) data[(size_t) i] * data[(size_t) i];
            sum += e;
            weighted += e * std::log2 (hz);
            const auto band = (int) std::floor (std::log2 (hz / 22.0));
            if (band >= 0 && band < 10)
                power[(size_t) band] += e;
        }
        h.bright = sum > 0 ? (float) std::exp2 (weighted / sum) : 0.0f;
        for (size_t i = 0; i < 10; ++i)
            h.bands[i] = (float) (10.0 * std::log10 (power[i] / juce::jmax (1.0e-20, sum) + 1.0e-9));
        return h;
    }

    /** 크기를 맞춘 뒤 옥타브마다 얼마나 다른가 (dB, 가장 큰 대역보다 45 dB 넘게 작은 곳은 빼고) */
    inline float apart (const Heard& a, const Heard& b)
    {
        auto total = 0.0f;
        auto count = 0;
        for (size_t i = 0; i < 10; ++i)
            if (juce::jmax (a.bands[i], b.bands[i]) > -45.0f)
            {
                total += std::abs (juce::jmax (-50.0f, a.bands[i]) - juce::jmax (-50.0f, b.bands[i]));
                ++count;
            }
        return count > 0 ? total / (float) count : 0.0f;
    }

    inline String both (const Heard& a, const Heard& b)
    {
        const auto n = [] (float v, int d) { return String (v, d); };
        return "level " + n (a.level, 1) + " / " + n (b.level, 1) + " dB, centre " + n (a.bright, 0) + " / " + n (b.bright, 0) + " Hz, attack " + n (a.attack, 2) + " / " + n (b.attack, 2)
             + " s, fall " + n (a.fall, 2) + " / " + n (b.fall, 2) + " s, bands " + n (apart (a, b), 1) + " dB apart";
    }

}

//==============================================================================
/** VitaRM 의 소리를 옮긴 것이 얼마나 가까운지 재어 본다 (두 신스가 다 있는 공개판에서만) */
static void selfTestVitalSounds (test::Checker& check)
{
    using namespace standinstest;
    const auto* vita = findBuiltIn ("vial");
    if (vita == nullptr)
        return;
    const auto measure = [&] (const String& name, int pitch, juce::AudioProcessor& synth, float bandsWithin)
    {
        const auto before = hear (note (synth, pitch, 1.2, 3.2), 1.2);
        juce::MemoryBlock state;
        synth.getStateInformation (state);
        const auto made = standins::make ("vial", state);
        auto wave = findBuiltIn ("pulse-wave")->create();
        wave->setStateInformation (made.state.getData(), (int) made.state.getSize());
        const auto after = hear (note (*wave, pitch, 1.2, 3.2), 1.2);
        juce::String one, two;
        for (size_t b = 0; b < 10; ++b)
        {
            one << " " << String (before.bands[b], 0);
            two << " " << String (after.bands[b], 0);
        }
        check.note (name + ": " + both (before, after) + " |" + one + " |" + two);
        check (std::abs (before.level - after.level) < 6.0f && apart (before, after) < bandsWithin, "'" + name + "' keeps its loudness and colour (" + both (before, after) + ")");
    };
    const auto names = vita->programNames (*vita->create());
    for (int i = 0; i < juce::jmin (6, names.size()); ++i)
    {
        const auto synth = vita->create();
        vita->loadProgram (*synth, i);
        measure (names[i], names[i].contains ("Bass") ? 36 : 57, *synth, 8.0f);
    }

    // 두 배로 셈하는 (oversampling) 소리는 곡을 다시 열어도 제 높이로 나는지
    {
        const auto folder = test::freshFolder ("vita-again");
        Session session (folder, false);
        session.newProject (Session::ProjectTemplate::empty);
        for (auto* t : session.tracks())
            session.deleteTrack (*t);
        auto* t = session.addBuiltInTrack ("vial", "Vita");
        auto* inst = t != nullptr ? session.instrumentOf (*t) : nullptr;
        auto* wrapped = inst != nullptr ? dynamic_cast<WrappedProcessor*> (presets::instanceOf (*inst)) : nullptr;
        if (check (wrapped != nullptr, "a VitaRM track to open again"))
        {
            juce::MemoryBlock state;
            wrapped->getStateInformation (state);
            const auto preset = juce::JSON::parse (String::fromUTF8 ((const char*) state.getData(), (int) state.getSize()));
            preset["settings"].getDynamicObject()->setProperty ("oversampling", 1.0);
            const auto changed = text (preset);
            wrapped->setStateInformation (changed.getData(), (int) changed.getSize());
            auto* clip = session.createClip (*t, 0.0, 4.0);
            clip->getSequence().addNote (57, te::BeatPosition::fromBeats (0.0), te::BeatDuration::fromBeats (4.0), 100, 0, nullptr);
            session.setLoopRange (0.0, 4.0);
            double sr = 48000.0;
            const auto first = hear (test::renderToBuffer (session, sr, true), 1.0).bright;
            session.save();
            const auto file = session.currentFile();
            session.newProject (Session::ProjectTemplate::empty);
            const auto opened = session.open (file);
            const auto again = hear (test::renderToBuffer (session, sr, true), 1.0).bright;
            check (opened && first > 0.0f && std::abs (std::log2 (again / first)) < 0.1f, "a VitaRM sound made with oversampling keeps its pitch when the song is opened again (centre " + String (first, 0) + " / " + String (again, 0) + " Hz)");
        }
        folder.deleteRecursively();
    }

    // Dexed · OB-Xf 가 정말로 남기는 상태에서 이름을 읽는지
    for (const auto* id : { "dexed", "obxf" })
    {
        const auto* info = findBuiltIn (id);
        const auto synth = info->create();
        synth->prepareToPlay (ownsounds::rate, ownsounds::block);
        juce::StringArray seen;
        for (int i = 0; i < 40; i += 5)
        {
            if (info->loadProgram != nullptr)
                info->loadProgram (*synth, i);
            else
                synth->setCurrentProgram (i % juce::jmax (1, synth->getNumPrograms()));
            juce::MemoryBlock state;
            synth->getStateInformation (state);
            const auto name = info->programNames != nullptr ? info->programNames (*synth)[i] : synth->getProgramName (i % juce::jmax (1, synth->getNumPrograms()));
            seen.add (name.trim() + " → " + standins::make (id, state, 60.0f).sound);
        }
        auto kinds = juce::StringArray();
        for (const auto& s : seen)
            kinds.addIfNotAlreadyThere (s.fromLastOccurrenceOf ("→", false, false));
        check (kinds.size() >= 3, juce::String (id) + " sounds go to different ones by their names (" + seen.joinIntoString (", ") + ")");
    }

    // 공간: 울림이 사라지는 시간과 크기
    for (const auto* id : { "dragonfly-hall", "dragonfly-room", "dragonfly-plate", "dragonfly-early" })
    {
        const auto old = findBuiltIn (id)->create();
        juce::MemoryBlock state;
        old->getStateInformation (state);
        const auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
        const auto made = standins::make (id, state);
        const auto now = findBuiltIn ("pulse-reverb")->create();
        now->setStateInformation (made.state.getData(), (int) made.state.getSize());
        const auto ring = [] (juce::AudioProcessor& p)
        {
            p.setPlayConfigDetails (2, 2, ownsounds::rate, ownsounds::block);
            p.prepareToPlay (ownsounds::rate, ownsounds::block);
            juce::Random dice (3);
            const auto out = ownsounds::run (p, 8.0, [&] (int i, juce::AudioBuffer<float>& b, juce::MidiBuffer&)
            {
                if (i < 40)
                    for (int c = 0; c < 2; ++c)
                        for (int n = 0; n < b.getNumSamples(); ++n)
                            b.setSample (c, n, 0.2f * (dice.nextFloat() * 2.0f - 1.0f));
            });
            const auto level = [&] (double at) { return juce::Decibels::gainToDecibels (out.getRMSLevel (0, (int) (at * ownsounds::rate), 2400), -120.0f); };
            // 소리가 멎은 (0.21초) 바로 뒤의 크기와, 거기서 25 dB 떨어지기까지
            const auto start = level (0.24);
            auto t = 0.24;
            while (t < 7.9 && level (t) > start - 25.0f)
                t += 0.02;
            return std::pair<float, float> { start, (float) t - 0.24f };
        };
        const auto [wasLevel, wasFall] = ring (*old);
        const auto [isLevel, isFall] = ring (*now);
        juce::StringArray values;
        if (xml != nullptr)
            for (int i = 0; i < xml->getNumAttributes(); ++i)
                values.add (xml->getAttributeName (i) + "=" + xml->getAttributeValue (i));
        check (std::abs (wasLevel - isLevel) < 8.0f && isFall > wasFall * 0.4f && isFall < wasFall * 2.5f,
               juce::String (id) + " rings on alike (" + juce::String (wasLevel, 1) + " / " + juce::String (isLevel, 1) + " dB, " + juce::String (wasFall, 2) + " / " + juce::String (isFall, 2) + " s; " + values.joinIntoString (" ") + ")");
    }
    if (juce::SystemStats::getEnvironmentVariable ("PD_MEASURE", {}).isEmpty())
        return;

    // 눈금 재기: 값을 바꿔 가며 두 신스를 나란히 (고칠 때만)
    const auto with = [&] (const String& name, std::initializer_list<std::pair<const char*, double>> values, int pitch = 57)
    {
        const auto synth = vita->create();
        juce::MemoryBlock state;
        synth->getStateInformation (state);
        const auto preset = juce::JSON::parse (String::fromUTF8 ((const char*) state.getData(), (int) state.getSize()));
        auto* settings = preset["settings"].getDynamicObject();
        settings->setProperty ("oversampling", 0.0);
        for (const auto& [id, v] : values)
            settings->setProperty (id, v);
        const auto changed = text (preset);
        synth->setStateInformation (changed.getData(), (int) changed.getSize());
        measure (name, pitch, *synth, 60.0f);
    };
    with ("plain", {});
    // 오버샘플링이 켜진 상태를 어느 차례로 넣어도 음높이가 같은지
    for (double over : { 0.0, 1.0, 2.0 })
        for (int order = 0; order < 5; ++order)
        {
            const auto synth = vita->create();
            juce::MemoryBlock state;
            synth->getStateInformation (state);
            const auto preset = juce::JSON::parse (String::fromUTF8 ((const char*) state.getData(), (int) state.getSize()));
            preset["settings"].getDynamicObject()->setProperty ("oversampling", over);
            const auto changed = text (preset);
            const auto prepare = [&] { synth->setPlayConfigDetails (0, 2, ownsounds::rate, ownsounds::block); synth->prepareToPlay (ownsounds::rate, ownsounds::block); };
            if (order >= 1 && order <= 3)
                prepare();
            if (order == 2)
                ownsounds::run (*synth, 0.2, {});
            synth->setStateInformation (changed.getData(), (int) changed.getSize());
            if (order == 3)
                ownsounds::run (*synth, 0.2, {});
            if (order == 4)
                prepare();
            check.note ("oversampling " + String (over) + ", order " + String (order) + ": centre " + String (hear (note (*synth, 57, 1.2, 3.2), 1.2).bright, 0) + " Hz");
        }
    for (double r : { 0.0, 0.25, 0.5, 0.75, 0.9 })
        for (double cut : { 60.0, 84.0 })
            with ("12 dB cut " + String (cut) + " res " + String (r), { { "filter_1_on", 1 }, { "filter_1_cutoff", cut }, { "filter_1_resonance", r }, { "filter_1_style", 0 } }, 45);
    for (double r : { 0.0, 0.5, 0.9 })
        with ("24 dB res " + String (r), { { "filter_1_on", 1 }, { "filter_1_cutoff", 84.0 }, { "filter_1_resonance", r }, { "filter_1_style", 1 } }, 45);
    for (double blend : { 1.0, 2.0 })
        with ("blend " + String (blend), { { "filter_1_on", 1 }, { "filter_1_cutoff", 84.0 }, { "filter_1_resonance", 0.3 }, { "filter_1_blend", blend } }, 45);
    for (double level : { 0.3, 0.5, 1.0 })
        with ("level " + String (level), { { "osc_1_level", level } });
    for (double v : { 2.0, 7.0, 16.0 })
        with ("unison " + String (v), { { "osc_1_unison_voices", v } });
    for (double a : { 0.3, 0.6, 0.9 })
        with ("attack " + String (a), { { "env_1_attack", a } });
    for (double d : { 0.5, 0.8, 1.0 })
        with ("decay " + String (d), { { "env_1_decay", d }, { "env_1_sustain", 0.0 } });
    for (double d : { 0.4, 0.7, 1.0 })
        with ("release " + String (d), { { "env_1_release", d } });
    with ("reverb", { { "reverb_on", 1 }, { "reverb_dry_wet", 0.5 } });
    with ("delay", { { "delay_on", 1 }, { "delay_dry_wet", 0.5 } });
    with ("chorus", { { "chorus_on", 1 }, { "chorus_dry_wet", 0.5 } });
    for (double d : { 0.0, 12.0, 24.0 })
        with ("drive " + String (d), { { "distortion_on", 1 }, { "distortion_drive", d } });
    with ("noise", { { "osc_1_on", 0 }, { "sample_on", 1 } });

    // 겹친 음이 벌어지는 정도: 두 겹의 높이 차이를 직접 잰다
    for (double d : { 2.0, 4.4721, 7.0 })
    {
        const auto synth = vita->create();
        juce::MemoryBlock state;
        synth->getStateInformation (state);
        const auto preset = juce::JSON::parse (String::fromUTF8 ((const char*) state.getData(), (int) state.getSize()));
        auto* settings = preset["settings"].getDynamicObject();
        settings->setProperty ("oversampling", 0.0);
        settings->setProperty ("osc_1_unison_voices", 2.0);
        settings->setProperty ("osc_1_unison_detune", d);
        const auto changed = text (preset);
        synth->setStateInformation (changed.getData(), (int) changed.getSize());
        const auto b = note (*synth, 81, 10.0, 10.5);
        constexpr int order = 18, size = 1 << order;
        juce::dsp::FFT fft (order);
        juce::dsp::WindowingFunction<float> window (size, juce::dsp::WindowingFunction<float>::hann);
        std::vector<float> data (size * 2, 0.0f);
        for (int i = 0; i < size; ++i)
            data[(size_t) i] = b.getSample (0, 48000 + i) + 0.3f * b.getSample (1, 48000 + i);
        window.multiplyWithWindowingTable (data.data(), size);
        fft.performFrequencyOnlyForwardTransform (data.data(), true);
        String peaks;
        const auto top = *std::max_element (data.begin() + size / 128, data.begin() + size / 32);
        for (int i = size / 128; i < size / 32; ++i)
            if (data[(size_t) i] > top * 0.15f && data[(size_t) i] > data[(size_t) i - 1] && data[(size_t) i] >= data[(size_t) i + 1])
                peaks << " " << String (1200.0 * std::log2 (i * ownsounds::rate / size / 880.0), 1);
        check.note ("two voices at detune " + String (d) + ": cents" + peaks);
    }
}

void selfTestStandIns (test::Checker& check)
{
    using namespace standinstest;
    check.note ("");
    check.note ("-- songs from the other edition --");

    // ---- .vital 읽기 ----
    {
        check (wave::fromVital (juce::var()) == nullptr && wave::fromVital (juce::JSON::parse ("{\"settings\":{\"a\":1}}")) == nullptr, "something else is not taken for a .vital preset");
        juce::StringArray left;
        const auto xml = wave::fromVital (vital ({ { "polyphony", 1 }, { "legato", 1 }, { "filter_1_on", 1 }, { "filter_1_cutoff", 69 }, { "filter_1_style", 1 }, { "env_1_release", 1.0 }, { "osc_1_transpose", -12 }, { "pitch_bend_range", 12 } }), &left);
        check (xml != nullptr && xml->getDoubleAttribute ("mode") == 2.0 && std::abs (xml->getDoubleAttribute ("f1_cut") - 440.0) < 1.0 && std::abs (xml->getDoubleAttribute ("e1_r") - 1.0) < 0.01
               && xml->getDoubleAttribute ("a_semi") == -12.0 && xml->getDoubleAttribute ("bend") == 12.0 && left.isEmpty(), "a .vital preset's own values come over (mode, filter, envelope, pitch, bend)");

        auto swinging = vital ({ { "filter_1_on", 1 }, { "filter_1_cutoff", 60 }, { "modulation_1_amount", 0.5 }, { "modulation_2_amount", -0.25 }, { "lfo_1_sync", 1 }, { "lfo_1_tempo", 9 } });
        auto* s = swinging["settings"].getDynamicObject();
        const auto wire = [] (const char* from, const char* to) { auto* o = new juce::DynamicObject(); o->setProperty ("source", from); o->setProperty ("destination", to); return juce::var (o); };
        s->setProperty ("modulations", juce::Array<juce::var> { wire ("lfo_1", "filter_1_cutoff"), wire ("env_2", "osc_1_wave_frame"), wire ("env_5", "nothing_we_know") });
        s->setProperty ("modulation_3_amount", 0.4);
        const auto moving = wave::fromVital (swinging, &left);
        auto links = 0;
        if (moving != nullptr)
            for (const auto* e : moving->getChildWithTagNameIterator ("Link"))
                links += e->getStringAttribute ("to") == "f1_cut" ? 1 : e->getStringAttribute ("to") == "a_pos" ? 10 : 100;
        check (links == 11 && left.size() == 1 && moving->getDoubleAttribute ("l1_sync") == 10.0, "its modulations too, in time with the song, and what has no place is told (" + left.joinIntoString (", ") + ")");
        // LFO 는 우리 쪽에서 -1…1 이므로 절반의 양과 옮겨진 가운데가 된다
        check (moving != nullptr && moving->getDoubleAttribute ("f1_cut") > 900.0, "a one-way LFO moves up from where the knob stood (" + String (moving != nullptr ? moving->getDoubleAttribute ("f1_cut") : 0.0, 0) + " Hz in the middle)");

        // 파일로 열기
        const auto file = juce::File::createTempFile (".vital");
        const auto data = text (vital ({}));
        file.replaceWithData (data.getData(), data.getSize());
        const auto synth = findBuiltIn ("pulse-wave")->create();
        String error;
        check (wave::loadVitalFile (*synth, file, error) && hear (note (*synth, 57, 0.5, 1.0), 0.5).level > -30.0f, "a .vital file opens in Pulse Wave and sounds");
        file.replaceWithText ("not a preset");
        check (! wave::loadVitalFile (*synth, file, error) && error.isNotEmpty(), "a broken one is turned down with a word");
        file.deleteFile();
    }

    // ---- 이름만 보고 고르는 것 ----
    {
        juce::XmlElement dexed ("root");
        dexed.createNewChildElement ("cartridge")->setAttribute ("voiceName", "MARIMBA   ");
        juce::MemoryBlock block;
        juce::AudioProcessor::copyXmlToBinary (dexed, block);
        const auto mallet = standins::make ("dexed", block);
        juce::XmlElement ob ("OB-Xf");
        auto* program = ob.createNewChildElement ("program");
        program->setAttribute ("programName", "Aboard The Arp Train");
        program->setAttribute ("category", "Atmospheres");
        juce::AudioProcessor::copyXmlToBinary (ob, block);
        const auto air = standins::make ("obxf", block);
        const auto low = standins::make ("obxf", {}, 36.0f);
        check (mallet.sound == String::fromUTF8 ("마림바 닮은") && air.state.getSize() > 0 && low.sound == String::fromUTF8 ("신스웨이브 베이스"),
               "sounds known only by name find a near one (" + mallet.sound + ", " + air.sound + ", " + low.sound + ")");
    }

    // ---- 곡 하나 ----
    {
        te::Engine engine { "PocketDAWSelfTest", nullptr, nullptr };
        const auto folder = juce::File::createTempFile ("standins");
        folder.createDirectory();
        juce::ValueTree song (te::IDs::EDIT), track (te::IDs::TRACK), master ("MASTERPLUGINS");
        track.setProperty (te::IDs::name, String::fromUTF8 ("베이스"), nullptr);
        const auto plugin = [] (const char* id, const juce::MemoryBlock& state)
        {
            juce::ValueTree p (te::IDs::PLUGIN);
            p.setProperty (te::IDs::type, "vst", nullptr);
            p.setProperty (te::IDs::filename, "pocketdaw:" + String (id), nullptr);
            p.setProperty (te::IDs::name, id, nullptr);
            p.setProperty (te::IDs::id, 1024, nullptr);
            p.setProperty (te::IDs::enabled, 1, nullptr);
            p.setProperty (te::IDs::state, state.toBase64Encoding(), nullptr);
            juce::ValueTree curve (te::IDs::AUTOMATIONCURVE);
            curve.setProperty (te::IDs::paramID, "12", nullptr);
            p.appendChild (curve, nullptr);
            return p;
        };
        juce::XmlElement hall ("DRAGONFLY");
        for (const auto& [id, v] : std::initializer_list<std::pair<const char*, double>> { { "dry_level", 0 }, { "late_level", 40 }, { "early_level", 10 }, { "decay", 3.5 }, { "low_cut", 120 } })
            hall.setAttribute (id, v);
        juce::MemoryBlock hallState;
        juce::AudioProcessor::copyXmlToBinary (hall, hallState);
        track.appendChild (plugin ("vial", text (vital ({ { "polyphony", 1 } }, "My Bass"))), nullptr);
        track.appendChild (plugin ("sounds", {}), nullptr);
        master.appendChild (plugin ("dragonfly-hall", hallState), nullptr);
        song.appendChild (track, nullptr);
        song.appendChild (master, nullptr);

        const auto none = standins::apply (engine, song.createCopy(), [] (const String&) { return false; });
        auto moved = song.createCopy();
        const auto swaps = standins::apply (engine, moved, [] (const String&) { return true; });
        const auto synth = moved.getChild (0).getChild (0), other = moved.getChild (0).getChild (1), room = moved.getChild (1).getChild (0);
        check (none.empty() && swaps.size() == 2 && swaps[0].track == String::fromUTF8 ("베이스") && swaps[0].was == "VitaRM" && swaps[0].now.contains ("My Bass"), "the parts this edition lacks are swapped and named (" + (swaps.empty() ? String() : swaps[0].now) + ")");
        check (synth[te::IDs::filename].toString() == "pocketdaw:pulse-wave" && (int) synth[te::IDs::id] == 1024 && (int) synth[te::IDs::enabled] == 1 && other[te::IDs::filename].toString() == "pocketdaw:sounds"
               && room[te::IDs::filename].toString() == "pocketdaw:pulse-reverb", "in their places, and nothing else is touched");
        const auto kept = synth.getChildWithName ("PULSEORIGINAL").getChild (0);
        check (! synth.getChildWithName (te::IDs::AUTOMATIONCURVE).isValid() && kept.isEquivalentTo (song.getChild (0).getChild (0)), "the original with its automation stays inside the song");
        check (standins::apply (engine, moved, [] (const String&) { return true; }).empty() && standins::sentence (swaps).contains ("VitaRM"), "doing it again changes nothing, and there is a sentence to tell");

        juce::MemoryBlock state;
        state.fromBase64Encoding (room[te::IDs::state].toString());
        const auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
        check (xml != nullptr && std::abs (xml->getDoubleAttribute ("decay") - 3.5) < 0.05 && xml->getDoubleAttribute ("mix") > 0.99 && std::abs (xml->getDoubleAttribute ("lowcut") - 120.0) < 1.0, "a hall keeps its length and its share");
        const auto back = standins::converted (engine, song.getChild (0).getChild (0));
        check (back.isValid() && back[te::IDs::filename].toString() == "pocketdaw:pulse-wave" && ! standins::converted (engine, other).isValid(), "a saved preset of a missing synth can be turned over too");
        folder.deleteRecursively();
    }

    // ---- 옛 앱에서 곡 가져오기 ----
    {
        const auto base = juce::File::createTempFile ("movein"), old = base.getChildFile ("old/PocketDAW"), app = base.getChildFile ("com.semantilabs.daw"), root = app.getChildFile ("PocketDAW");
        const auto write = [] (const juce::File& f, const String& s) { f.getParentDirectory().createDirectory(); f.replaceWithText (s); };
        const String song = "<EDIT><AUDIOCLIP source=\"/data/user/0/com.pocketdaw.app/PocketDAW/Recordings/a.wav\"/><X at=\"/data/data/com.pocketdaw.app/PocketDAW/Samples/b.wav\"/><Y at=\"/sdcard/com.pocketdaw.app/keep\"/></EDIT>";
        write (old.getChildFile (String::fromUTF8 ("Projects/노래.tracktionedit")), song);
        write (old.getChildFile ("Projects/Demo.tracktionedit"), song);
        write (old.getChildFile (String::fromUTF8 ("Projects/노래_Audio/take 1.wav")), "wave");
        write (old.getChildFile ("Samples/kick.wav"), "kick");
        write (old.getChildFile ("Presets/VitaRM/mine.vital"), "{}");
        write (root.getChildFile ("Projects/Demo.tracktionedit"), "<EDIT mine=\"1\"/>");
        const auto when = juce::Time (2026, 5, 3, 12, 0);
        old.getChildFile (String::fromUTF8 ("Projects/노래.tracktionedit")).setLastModificationTime (when);
        auto asked = 0;
        movein::Source source;
        source.list = [&] (juce::StringArray& lines)
        {
            for (const auto& f : old.findChildFiles (juce::File::findFiles, true))
                lines.add (f.getRelativePathFrom (old) + "\t" + String (f.getSize()) + "\t" + String (f.getLastModificationTime().toMilliseconds()));
            lines.add ("../secret\t10\t0");
            lines.add ("Projects/../../secret\t10\t0");
            lines.add ("Settings.xml\t10\t0");
            return true;
        };
        source.copy = [&] (const String& path, const juce::File& to) { ++asked; return old.getChildFile (path).copyFileTo (to); };

        const auto offer = movein::look (source, root);
        check (offer.songs == 2 && offer.items.size() == 5 && offer.items.back().isSong() && ! offer.items.front().isSong(), "the old app's songs are found, and nothing from outside its folders (" + String ((int) offer.items.size()) + ")");
        auto last = 0.0f;
        const auto result = movein::bring (source, offer, root, [&] (float p) { last = p; });
        const auto here = root.getChildFile (String::fromUTF8 ("Projects/노래.tracktionedit"));
        const auto now = here.loadFileAsString();
        check (result.songs == 2 && result.files == 5 && result.failed == 0 && result.error.isEmpty() && last > 0.99f, "and brought over, sounds first (" + result.error + ")");
        check (now.contains ("\"" + app.getFullPathName() + "/PocketDAW/Recordings/a.wav\"") && now.contains ("\"" + app.getFullPathName() + "/PocketDAW/Samples/b.wav\"") && now.contains ("/sdcard/com.pocketdaw.app/keep"),
               "places inside the songs point into this app");
        check (std::abs ((here.getLastModificationTime() - when).inSeconds()) < 2.0, "they keep their dates");
        check (root.getChildFile ("Projects/Demo.tracktionedit").loadFileAsString().contains ("mine") && root.getChildFile (String::fromUTF8 ("Projects/Demo (예전).tracktionedit")).existsAsFile(), "a song of the same name made here is not written over");
        check (movein::look (source, root).items.empty(), "a second look finds nothing new");
        asked = 0;
        write (old.getChildFile (String::fromUTF8 ("Projects/노래.tracktionedit")), song + " ");
        const auto again = movein::look (source, root);
        const auto more = movein::bring (source, again, root);
        check (again.songs == 1 && asked == 1 && more.songs == 1, "only a song changed since is brought again");
        const auto stopped = movein::bring (source, offer, base.getChildFile ("else/PocketDAW"), {}, [] { return true; });
        check (stopped.files == 0 && stopped.error.isNotEmpty(), "it can be stopped");
        base.deleteRecursively();
    }

    selfTestVitalSounds (check);
}

} // namespace pd
