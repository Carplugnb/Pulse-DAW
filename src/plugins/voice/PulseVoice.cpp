#include "PulseVoice.h"
#include "../BlockLock.h"

namespace pd::voice
{
std::vector<own::Knob> PulseVoiceProcessor::table()
{
    using U = own::Knob::Unit;
    return {
        { "size", "굵게 ↔ 어리게", -8, 8, 0, U::semitones },
        { "breath", "숨", 0, 1, 0, U::percent },
        { "tension", "부드럽게 ↔ 힘주어", -1, 1, 0, U::percent },
        { "energy", "세기 차이", 0, 18, 6, U::db },
        { "glide", "음 잇기", 0.02f, 0.4f, 0.09f, U::seconds, 0.1f },
        { "turn", "꺾기", 0, 3, 0, U::semitones },
        { "scoop", "밀어 올리기", 0, 4, 0, U::semitones },
        { "sway", "사람처럼 흔들리기", 0, 0.4f, 0.06f, U::semitones },
        { "vibrato", "떨림", 0, 2, 0.35f, U::semitones },
        { "vibrato_rate", "떨림 빠르기", 3, 9, 5.6f, U::hertz },
        { "vibrato_from", "떨림 시작", 0, 1.5f, 0.35f, U::seconds, 0.4f },
        { "double", "겹쳐 부르기", 0, 1, 0, U::percent },
        { "volume", "음량", -36, 12, 0, U::db, -6.0f },
    };
}

std::vector<own::Preset> PulseVoiceProcessor::presets()
{
    return {
        { "꾸밈없이", {} },
        { "또렷한 팝", { { "glide", 0.06f }, { "tension", 0.25f }, { "vibrato", 0.3f }, { "scoop", 0.4f }, { "double", 0.35f } } },
        { "꺾어 부르기", { { "glide", 0.11f }, { "turn", 1.3f }, { "scoop", 1.2f }, { "vibrato", 0.75f }, { "vibrato_rate", 6.1f }, { "vibrato_from", 0.18f }, { "tension", 0.35f }, { "energy", 9 } } },
        { "발라드", { { "glide", 0.14f }, { "breath", 0.22f }, { "tension", -0.2f }, { "vibrato", 0.45f }, { "vibrato_rate", 5.2f }, { "vibrato_from", 0.5f }, { "scoop", 0.8f } } },
        { "보컬로이드처럼 곧게", { { "glide", 0.035f }, { "vibrato", 0.15f }, { "sway", 0.01f }, { "tension", 0.2f } } },
        { "딱딱한 로봇", { { "glide", 0.02f }, { "vibrato", 0 }, { "sway", 0 }, { "energy", 0 } } },
        { "속삭임", { { "breath", 0.95f }, { "tension", -0.4f }, { "vibrato", 0.1f }, { "volume", 4 } } },
        { "어린 목소리", { { "size", 4.5f }, { "vibrato", 0.2f }, { "glide", 0.07f } } },
        { "굵은 목소리", { { "size", -5 }, { "tension", 0.15f }, { "vibrato", 0.4f } } },
        { "합창처럼", { { "double", 1 }, { "breath", 0.25f }, { "sway", 0.18f }, { "vibrato", 0.4f }, { "tension", -0.15f } } },
        { "민요", { { "glide", 0.16f }, { "turn", 0.8f }, { "scoop", 1.8f }, { "vibrato", 0.9f }, { "vibrato_rate", 5.0f }, { "vibrato_from", 0.22f }, { "tension", 0.3f }, { "energy", 10 } } },
    };
}

PulseVoiceProcessor::PulseVoiceProcessor()
    : own::Processor ("pulse-voice", "Pulse Voice", true, table(), presets()), live_ (juce::String::fromUTF8 ("라"))
{
    worker_ = std::thread ([this] { work(); });
    ask();
}

PulseVoiceProcessor::~PulseVoiceProcessor()
{
    quit_ = true;
    wake_.signal();
    worker_.join();
}

Style PulseVoiceProcessor::style() const
{
    Style s;
    s.glide = get (glide);
    s.vibrato = get (vibrato);
    s.vibratoRate = get (vibratoRate);
    s.vibratoFrom = get (vibratoFrom);
    s.turn = get (turn);
    s.scoop = get (scoop);
    s.sway = get (sway);
    s.energy = get (energy);
    return s;
}

Character PulseVoiceProcessor::character() const
{
    Character c;
    c.size = std::exp2 (get (size) / 12.0f);
    c.breath = get (breath);
    c.tension = get (tension);
    c.gain = juce::Decibels::decibelsToGain (get (volume), -35.9f);
    return c;
}

//==============================================================================
// 준비 (메시지 스레드 → 일하는 스레드)
void PulseVoiceProcessor::ask()
{
    {
        const juce::ScopedLock sl (workLock_);
        ++asked_;
        busy_ = true;
        done_.reset();
    }
    wake_.signal();
}

void PulseVoiceProcessor::setScore (std::vector<Note> notes)
{
    const auto same = notes.size() == score_.size() && std::equal (notes.begin(), notes.end(), score_.begin(), [] (const Note& a, const Note& b)
    {
        return std::abs (a.start - b.start) < 1.0e-5 && std::abs (a.end - b.end) < 1.0e-5 && a.pitch == b.pitch && a.velocity == b.velocity && a.lyric == b.lyric;
    });
    if (same)
        return;
    {
        const juce::ScopedLock sl (workLock_);
        score_ = std::move (notes);
    }
    ask();
}

void PulseVoiceProcessor::setVoice (const juce::File& folder)
{
    if (folder == folder_)
        return;
    {
        const juce::ScopedLock sl (workLock_);
        folder_ = folder;
    }
    ask();
}

void PulseVoiceProcessor::setLiveLyric (const juce::String& text)
{
    if (text == live_)
        return;
    {
        const juce::ScopedLock sl (workLock_);
        live_ = text;
    }
    ask();
}

juce::String PulseVoiceProcessor::voiceName() const
{
    if (folder_ == juce::File())
        return juce::String::fromUTF8 ("로봇 목소리");
    const auto b = bank();
    return b != nullptr && b->folder() == folder_ ? b->name() : folder_.getFileName();
}

bool PulseVoiceProcessor::waitUntilReady (int timeoutMs) { return ! busy_.load() || done_.wait (timeoutMs); }

void PulseVoiceProcessor::work()
{
    RobotVoice robot;
    std::shared_ptr<Bank> bank;
    juce::File opened;
    while (! quit_.load())
    {
        std::vector<Note> notes;
        juce::File folder;
        juce::String lyric;
        juce::uint32 round = 0;
        {
            const juce::ScopedLock sl (workLock_);
            round = asked_;
            if (round != made_)
            {
                notes = score_;
                folder = folder_;
                lyric = live_;
            }
            else
            {
                // 같은 자물쇠 안에서 '다 됐다' 고 한다: 놓은 뒤에 하면 그 사이에 온 새 부탁을 덮어서, 내보내기가 앞 악보로(또는 조용히) 시작했다
                busy_ = false;
                done_.signal();
            }
        }
        if (round == made_)
        {
            wake_.wait (-1);
            continue;
        }
        juce::String error;
        if (folder != opened)
        {
            opened = folder;
            bank = folder == juce::File() ? nullptr : Bank::open (folder, error);
        }
        // 그 목소리가 이 기기에 없으면 로봇이 대신 부른다 (곡이 조용해지지 않게)
        Voice& voice = bank != nullptr ? static_cast<Voice&> (*bank) : static_cast<Voice&> (robot);
        auto next = std::make_shared<Ready>();
        auto lost = 0;
        next->plan = makePlan (std::move (notes), voice, &lost);
        for (const auto& s : lyrics::split (lyric.toStdString()))
            if (! s.silent() && ! s.hold)
                if (auto sound = voice.find (s, {}, 60.0f); sound != nullptr && ! sound->frames.empty())
                    next->live.push_back (std::move (sound));
        missing_ = lost;
        {
            const juce::ScopedLock sl (workLock_);
            bank_ = bank;
            made_ = round;
            problem_ = folder != juce::File() && bank == nullptr ? (error.isNotEmpty() ? error : juce::String::fromUTF8 ("목소리를 찾지 못했어요")) : juce::String();
        }
        std::shared_ptr<const Ready> old = next;
        {
            const juce::SpinLock::ScopedLockType sl (planLock_);
            shownPlan_ = next->plan;
            std::swap (ready_, old);
            fresh_ = true;
        }
        old.reset(); // 옛것은 소리 스레드가 아니라 여기서 지운다
        sendChangeMessage();
    }
}

//==============================================================================
// 소리 스레드
void PulseVoiceProcessor::prepareToPlay (double rate, int blockSize)
{
    rate_ = rate;
    synth_.prepare ((float) rate);
    second_.prepare ((float) rate);
    a_.assign ((size_t) juce::jmax (1, blockSize), 0.0f);
    b_.assign ((size_t) juce::jmax (1, blockSize), 0.0f);
    reset();
}

void PulseVoiceProcessor::reset()
{
    synth_.clear();
    second_.clear();
    reader_.seek();
    secondReader_.seek();
    now1_ = {};
    expected_ = -1.0;
}

void PulseVoiceProcessor::noteOn (int note, float velocity)
{
    if (playing_ == nullptr || playing_->live.empty())
        return;
    const auto joined = now1_.held;
    now1_.from = joined ? now1_.pitch : (float) note;
    now1_.pitch = (float) note;
    now1_.since = 0;
    now1_.note = note;
    now1_.held = true;
    now1_.gain = (velocity - 0.8f) * get (energy) * 0.2303f;
    now1_.sound = playing_->live[(size_t) (liveAt_++ % (int) playing_->live.size())];
    // 첫소리를 다 기다리면 늦게 들린다: 끝자락부터
    now1_.place = juce::jmax (0.0f, now1_.sound->before - 0.02f);
    if (! joined)
        now1_.level = 0.0f;
}

void PulseVoiceProcessor::noteOff (int note)
{
    if (now1_.note == note)
        now1_.held = false;
}

bool PulseVoiceProcessor::liveMoment (float seconds, Moment& out, float& hz)
{
    auto& l = now1_;
    if (l.sound == nullptr || (! l.held && l.level < 0.003f))
        return false;
    l.level += ((l.held ? 1.0f : 0.0f) - l.level) * juce::jmin (1.0f, seconds / (l.held ? 0.006f : 0.05f));
    l.since += seconds;
    // 늘이는 데는 앞뒤로 오간다
    l.place += seconds;
    const auto end = l.sound->length() - 2.0f * frameSeconds, from = juce::jmin (l.sound->fixed, end - 0.02f), span = juce::jmax (0.02f, end - from);
    auto at = (float) l.place;
    if (at > from)
    {
        const auto x = std::fmod ((at - from) / span, 2.0f);
        at = from + span * (x < 1.0f ? x : 2.0f - x);
    }
    const auto i = juce::jlimit (0, (int) l.sound->frames.size() - 1, (int) (at / frameSeconds));
    out.add (l.sound->frames[(size_t) i], 1.0f);
    out.shape[0] += std::log (0.12f) - l.sound->loudness + l.gain + std::log (juce::jmax (0.0005f, l.level));
    const auto s = style();
    auto p = l.from + (l.pitch - l.from) * robot::ease (l.since / juce::jmax (0.01f, s.glide));
    if (l.since > s.vibratoFrom)
        p += s.vibrato * juce::jmin (1.0f, (l.since - s.vibratoFrom) / 0.25f) * std::sin (dsp::twoPi * s.vibratoRate * (l.since - s.vibratoFrom));
    hz = 440.0f * std::exp2 ((p - 69.0f) / 12.0f);
    return true;
}

void PulseVoiceProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const auto n = buffer.getNumSamples();
    if (rate_ <= 0.0 || buffer.getNumChannels() < 2 || n == 0 || n > (int) a_.size())
    {
        buffer.clear();
        return;
    }
    if (isNonRealtime())
        waitUntilReady (120000); // 내보내기: 준비가 덜 된 채 조용히 지나가지 않게
    {
        const BlockLock lock (planLock_, isNonRealtime());
        if (lock.held() && fresh_)
        {
            std::swap (playing_, ready_);
            // 옛 계획은 일하는 스레드가 다음 것을 넣을 때 지운다 (여기서 지우면 소리 스레드가 메모리를 푼다)
            fresh_ = false;
            reader_.seek();
            secondReader_.seek();
        }
    }

    auto playing = false;
    auto at = 0.0;
    if (auto* head = getPlayHead())
        if (const auto p = head->getPosition())
        {
            playing = p->getIsPlaying();
            at = p->getTimeInSeconds().orFallback (0.0);
        }
    if (playing && std::abs (at - expected_) > 0.003)
    {
        reader_.seek();
        secondReader_.seek();
    }
    expected_ = at + n / rate_;

    const auto* plan = playing_ != nullptr ? playing_->plan.get() : nullptr;
    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        if (m.isNoteOn())
        {
            // 악보에 있는 음은 계획이 부른다: 여기 온 것은 같은 음의 MIDI 다
            const auto t = at + meta.samplePosition / rate_;
            const auto written = playing && plan != nullptr && std::any_of (plan->steps.begin(), plan->steps.end(), [&] (const Plan::Step& s)
                                 { return std::abs (s.at - t) < 0.06 && std::abs (s.pitch - (float) m.getNoteNumber()) < 0.01f; });
            if (! written)
                noteOn (m.getNoteNumber(), m.getFloatVelocity());
        }
        else if (m.isNoteOff())
            noteOff (m.getNoteNumber());
        else if (m.isAllNotesOff() || m.isAllSoundOff())
            now1_.held = false;
    }
    midi.clear();

    const auto s = style();
    const auto c = character();
    const auto both = get (doubling);
    auto pitch = 0.0f;
    const auto sing = [&] (Synth& synth, Reader& reader, float* out, double late, float cents, bool first)
    {
        auto last = 0;
        synth.render (out, n, [&] (int i, Moment& m, Character& ch, float& hz)
        {
            ch = c;
            const auto seconds = (float) ((i - last) / rate_) + 0.002f;
            last = i;
            auto on = playing && plan != nullptr && reader.at (*plan, at + (i + Synth::ahead) / rate_ - late, s, m, hz);
            if (! on && first)
                on = liveMoment (juce::jmin (0.02f, seconds), m, hz);
            if (on && first)
                pitch = hz;
            hz *= std::exp2 (cents / 1200.0f);
            return on;
        });
    };
    sing (synth_, reader_, a_.data(), 0.0, 0.0f, true);
    auto* l = buffer.getWritePointer (0);
    auto* r = buffer.getWritePointer (1);
    if (both > 0.001f)
    {
        // 겹쳐 부르기: 조금 늦고 조금 다른 음으로 한 번 더, 양쪽으로 벌린다
        sing (second_, secondReader_, b_.data(), 0.021, 11.0f, false);
        const auto wide = both * 0.55f, gain = 1.0f / (1.0f + both * 0.35f);
        for (int i = 0; i < n; ++i)
        {
            l[i] = (a_[(size_t) i] + b_[(size_t) i] * both * 0.35f + b_[(size_t) i] * wide) * gain;
            r[i] = (a_[(size_t) i] + b_[(size_t) i] * both * 0.35f - b_[(size_t) i] * wide) * gain;
        }
    }
    else
        for (int i = 0; i < n; ++i)
            l[i] = r[i] = a_[(size_t) i];
    now_ = pitch > 0.0f ? 69.0f + 12.0f * std::log2 (pitch / 440.0f) : 0.0f;
}

//==============================================================================
void PulseVoiceProcessor::saveMore (juce::XmlElement& xml)
{
    if (folder_ != juce::File())
    {
        const auto root = voicesFolder != nullptr ? voicesFolder() : juce::File();
        xml.setAttribute ("voice", root != juce::File() && folder_.isAChildOf (root) ? folder_.getRelativePathFrom (root) : folder_.getFullPathName());
    }
    xml.setAttribute ("live", live_);
    // 악보도 함께: 뒤에서 따로 도는 내보내기(곡의 사본)에서도 바로 부르게
    juce::MemoryOutputStream notes;
    for (const auto& n : score_)
        notes << juce::String (n.start, 5) << ' ' << juce::String (n.end, 5) << ' ' << juce::String (n.pitch, 2) << ' ' << juce::String (n.velocity, 3) << ' ' << juce::String::fromUTF8 (n.lyric.c_str()).replaceCharacters ("\n ", "  ").trim() << '\n';
    xml.createNewChildElement ("SCORE")->addTextElement (notes.toUTF8());
}

void PulseVoiceProcessor::loadMore (const juce::XmlElement& xml)
{
    const auto path = xml.getStringAttribute ("voice");
    const auto root = voicesFolder != nullptr ? voicesFolder() : juce::File();
    setVoice (path.isEmpty() ? juce::File() : juce::File::isAbsolutePath (path) ? juce::File (path) : root.getChildFile (path));
    setLiveLyric (xml.getStringAttribute ("live", live_));
    if (const auto* s = xml.getChildByName ("SCORE"))
    {
        std::vector<Note> notes;
        for (const auto& line : juce::StringArray::fromLines (s->getAllSubText()))
        {
            const auto cells = juce::StringArray::fromTokens (line, " ", {});
            if (cells.size() < 4)
                continue;
            Note n;
            n.start = cells[0].getDoubleValue();
            n.end = cells[1].getDoubleValue();
            n.pitch = cells[2].getFloatValue();
            n.velocity = cells[3].getFloatValue();
            n.lyric = cells.size() > 4 ? cells[4].toStdString() : std::string();
            notes.push_back (std::move (n));
        }
        setScore (std::move (notes));
    }
}
} // namespace pd::voice
