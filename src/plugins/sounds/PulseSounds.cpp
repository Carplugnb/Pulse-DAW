#include "PulseSounds.h"
#include "../BlockLock.h"

namespace pd::sounds
{

static juce::String u8 (const char* t) { return juce::String::fromUTF8 (t); }

/** 이름과 값의 글자가 지금 소리를 따라 바뀌는 손잡이 */
struct PulseSoundsProcessor::MacroParameter : public juce::AudioParameterFloat
{
    MacroParameter (PulseSoundsProcessor& p, int i)
        : juce::AudioParameterFloat ({ "macro" + juce::String (i + 1), 1 }, u8 ("손잡이 ") + juce::String (i + 1), { 0.0f, 1.0f }, 0.5f,
                                     juce::AudioParameterFloatAttributes().withStringFromValueFunction ([&p, i] (float v, int)
                                     {
                                         const auto* patch = p.patch();
                                         return patch != nullptr && i < (int) patch->macros.size() ? patch->macros[(size_t) i].text (v)
                                                                                                   : juce::String (juce::roundToInt (v * 100.0f)) + "%";
                                     })),
          owner (p), index (i) {}

    juce::String getName (int maximumLength) const override
    {
        const auto now = owner.macroName (index);
        return (now.isNotEmpty() ? now : juce::AudioParameterFloat::getName (maximumLength)).substring (0, maximumLength);
    }

    PulseSoundsProcessor& owner;
    int index;
};

PulseSoundsProcessor::PulseSoundsProcessor()
    : juce::AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    // 차례와 id 는 바꾸지 않는다 (저장된 오토메이션이 가리킨다). 새 것은 끝에
    for (int i = 0; i < Patch::maxMacros; ++i)
    {
        auto p = std::make_unique<MacroParameter> (*this, i);
        macros_[(size_t) i] = p.get();
        addParameter (p.release());
    }
    addParameter (gain_ = new juce::AudioParameterFloat ({ "gain", 1 }, u8 ("크기"), { -24.0f, 12.0f, 0.1f }, 0.0f, juce::AudioParameterFloatAttributes().withLabel ("dB")));
    addParameter (articulation_ = new juce::AudioParameterInt ({ "articulation", 1 }, u8 ("주법"), 0, Rack::maxArticulations - 1, 0,
                                                               juce::AudioParameterIntAttributes().withStringFromValueFunction ([this] (int v, int)
                                                               {
                                                                   const auto names = articulationNames();
                                                                   return juce::isPositiveAndBelow (v, names.size()) ? names[v] : juce::String (v + 1);
                                                               })));
    choose (PatchBank::get().find (firstPatch));
}

/** 묶음 하나를 여는 일 */
struct PulseSoundsProcessor::Opening : public juce::ThreadPoolJob
{
    Opening (PulseSoundsProcessor& o, const Patch* p, int s) : juce::ThreadPoolJob ("Sound"), owner (o), patch (p), serial (s) {}
    JobStatus runJob() override
    {
        owner.finishOpening (patch, serial);
        return jobHasFinished;
    }

    struct OfOwner : public juce::ThreadPool::JobSelector
    {
        explicit OfOwner (PulseSoundsProcessor& o) : owner (o) {}
        bool isJobSuitable (juce::ThreadPoolJob* j) override
        {
            auto* o = dynamic_cast<Opening*> (j);
            return o != nullptr && &o->owner == &owner;
        }
        PulseSoundsProcessor& owner;
    };

    PulseSoundsProcessor& owner;
    const Patch* patch;
    int serial;
};

PulseSoundsProcessor::~PulseSoundsProcessor()
{
    ++serial_;
    Opening::OfOwner mine (*this);
    opener_->pool.removeAllJobs (true, 20000, &mine);
    cancelPendingUpdate();
}

juce::String PulseSoundsProcessor::patchId() const { const juce::ScopedLock sl (info_); return id_; }
juce::String PulseSoundsProcessor::lastError() const { const juce::ScopedLock sl (info_); return error_; }

float PulseSoundsProcessor::progress() const
{
    const juce::ScopedLock sl (info_);
    return pack_ != nullptr ? pack_->progress() : loading_.load() ? 0.0f : 1.0f;
}

juce::String PulseSoundsProcessor::macroName (int i) const
{
    const auto* p = patch();
    return p != nullptr && juce::isPositiveAndBelow (i, (int) p->macros.size()) ? p->macros[(size_t) i].name : juce::String();
}

bool PulseSoundsProcessor::waitUntilLoaded (int timeoutMs)
{
    const auto until = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;
    if (! opened_.wait (timeoutMs))
        return false;
    std::shared_ptr<SoundPack> pack;
    {
        const juce::ScopedLock sl (info_);
        pack = pack_;
    }
    return pack == nullptr || pack->waitUntilReady ((int) juce::jmax ((juce::int64) 0, (juce::int64) until - (juce::int64) juce::Time::getMillisecondCounter()));
}

//==============================================================================
void PulseSoundsProcessor::loadPatch (const juce::String& id)
{
    if (const auto* p = PatchBank::get().find (id))
    {
        choose (p);
        open (p);
    }
}

void PulseSoundsProcessor::choose (const Patch* p)
{
    if (p == nullptr)
        return;
    {
        const juce::ScopedLock sl (info_);
        id_ = p->id;
        error_.clear();
        unknown_.reset();
    }
    shown_ = p;
    for (size_t i = 0; i < macros_.size(); ++i)
        *macros_[i] = i < p->macros.size() ? p->macros[i].start : 0.0f;
    *articulation_ = 0;
    triggerAsyncUpdate();
}

void PulseSoundsProcessor::open (const Patch* p)
{
    opened_once_ = true;
    int serial = 0;
    {
        const juce::ScopedLock sl (info_);
        serial = ++serial_;
        loading_ = true;
        opened_.reset();
    }
    if (p->pack.isEmpty())
        finishOpening (p, serial); // 합성하는 소리는 읽을 것이 없다
    else
        opener_->pool.addJob (new Opening (*this, p, serial), true);
    triggerAsyncUpdate();
}

void PulseSoundsProcessor::finishOpening (const Patch* p, int serial)
{
    if (serial != serial_.load())
        return; // 그 사이 다른 소리를 골랐다
    std::shared_ptr<SoundPack> pack, old;
    if (p->pack.isNotEmpty())
    {
        juce::String error;
        pack = SoundPack::get (p->pack, error);
        if (serial != serial_.load())
            return;
        if (pack == nullptr)
        {
            const juce::ScopedLock sl (info_);
            error_ = error.isNotEmpty() ? error : u8 ("소리를 읽지 못했어요");
        }
    }
    {
        // 고른 것이 그대로인지 보고 넣고 '다 됐다' 고 하기까지 한 자물쇠로: 그 사이에 다른 소리를 고르면 앞의 것이 나중 것을 덮었다
        const juce::ScopedLock sl (info_);
        if (serial != serial_.load())
            return;
        pack_ = pack;
        {
            const juce::SpinLock::ScopedLockType spin (lock_);
            old = rack_.load (p, std::move (pack));
        }
        loading_ = false;
        opened_.signal();
    }
    triggerAsyncUpdate();
}

//==============================================================================
juce::StringArray PulseSoundsProcessor::articulationNames() const
{
    juce::StringArray names;
    if (const auto* p = patch(); p != nullptr && p->articulations.size() > 1)
        for (const auto& a : p->articulations)
            names.add (a.name);
    return names;
}

juce::StringArray PulseSoundsProcessor::articulationShortNames() const
{
    juce::StringArray names;
    if (const auto* p = patch(); p != nullptr && p->articulations.size() > 1)
        for (const auto& a : p->articulations)
            names.add (a.shortName);
    return names;
}

void PulseSoundsProcessor::setCurrentArticulation (int index)
{
    articulation_->beginChangeGesture();
    *articulation_ = juce::jlimit (0, Rack::maxArticulations - 1, index);
    articulation_->endChangeGesture();
    triggerAsyncUpdate();
}

//==============================================================================
void PulseSoundsProcessor::prepareToPlay (double sampleRate, int blockSize)
{
    {
        const juce::SpinLock::ScopedLockType sl (lock_);
        rack_.prepare (sampleRate, juce::jmax (blockSize, 512));
        scratch_.setSize (2, juce::jmax (blockSize, 512));
    }
    if (! opened_once_)
        open (patch());
}

void PulseSoundsProcessor::reset()
{
    const juce::SpinLock::ScopedLockType sl (lock_);
    rack_.restart();
}

void PulseSoundsProcessor::handle (const juce::MidiMessage& m, int articulation)
{
    if (m.isNoteOn())
        rack_.noteOn (m.getNoteNumber(), m.getFloatVelocity(), articulation);
    else if (m.isNoteOff())
        rack_.noteOff (m.getNoteNumber());
    else if (m.isPitchWheel())
        rack_.bend ((float) (m.getPitchWheelValue() - 8192) / 8192.0f);
    else if (m.isController())
    {
        const auto value = (float) m.getControllerValue() / 127.0f;
        switch (m.getControllerNumber())
        {
            case 1:   rack_.mod (value); break;
            case 11:  rack_.expression (value * value); break;
            case 64:  rack_.sustain (value >= 0.5f); break;
            case 120: rack_.stop(); break;
            case 123: rack_.releaseAll(); break;
            default:  break;
        }
    }
    else if (m.isAllNotesOff())
        rack_.releaseAll();
    else if (m.isAllSoundOff())
        rack_.stop();
}

void PulseSoundsProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const juce::ScopedNoDenormals noDenormals;
    buffer.clear();
    const auto total = buffer.getNumSamples();
    if (isNonRealtime())
        waitUntilLoaded (60000); // 파일로 뽑을 때는 녹음을 다 읽고 나서

    const BlockLock lock (lock_, isNonRealtime());
    if (! lock.held() || buffer.getNumChannels() < 1)
        return;
    rack_.setOffline (isNonRealtime());
    for (int i = 0; i < Patch::maxMacros; ++i)
        rack_.setMacro (i, macros_[(size_t) i]->get());
    rack_.setGain (juce::Decibels::decibelsToGain (gain_->get()));
    rack_.setArticulation (articulation_->get());

    auto bpm = 120.0f;
    if (auto* head = getPlayHead())
        if (const auto at = head->getPosition(); at.hasValue())
            bpm = (float) at->getBpm().orFallback (120.0);

    // 같은 자리에 온 폴리 애프터터치 = 그 음의 주법 (피아노 롤이 음마다 적어 준다)
    const auto articulationAt = [&midi] (int position, int note)
    {
        for (const auto e : midi)
            if (e.samplePosition == position)
                if (const auto m = e.getMessage(); m.isAftertouch() && m.getNoteNumber() == note && m.getAfterTouchValue() > 0)
                    return m.getAfterTouchValue() - 1;
        return -1;
    };

    const juce::ScopeGuard count { [this] { dropouts_ = rack_.dropouts(); } };
    auto event = midi.cbegin();
    for (int done = 0; done < total;)
    {
        for (; event != midi.cend() && (*event).samplePosition <= done; ++event)
        {
            const auto m = (*event).getMessage();
            handle (m, m.isNoteOn() ? articulationAt ((*event).samplePosition, m.getNoteNumber()) : -1);
        }
        auto n = juce::jmin (total - done, scratch_.getNumSamples());
        if (event != midi.cend())
            n = juce::jmin (n, juce::jmax (1, (*event).samplePosition - done));
        scratch_.clear (0, n);
        rack_.render (scratch_.getWritePointer (0), scratch_.getWritePointer (1), n, bpm);
        for (int c = 0; c < juce::jmin (2, buffer.getNumChannels()); ++c)
            buffer.addFrom (c, done, scratch_, c, 0, n);
        done += n;
    }
}

//==============================================================================
void PulseSoundsProcessor::setCurrentProgram (int index)
{
    const auto& list = PatchBank::get().patches();
    if (juce::isPositiveAndBelow (index, (int) list.size()) && list[(size_t) index].id != patchId())
        loadPatch (list[(size_t) index].id);
}

const juce::String PulseSoundsProcessor::getProgramName (int index)
{
    const auto& bank = PatchBank::get();
    if (! juce::isPositiveAndBelow (index, (int) bank.patches().size()))
        return {};
    const auto& p = bank.patches()[(size_t) index];
    for (const auto& c : bank.categories())
        if (c.id == p.category)
            return c.name + " / " + p.name;
    return p.name;
}

void PulseSoundsProcessor::getStateInformation (juce::MemoryBlock& block)
{
    if (const juce::ScopedLock sl (info_); ! unknown_.isEmpty())
    {
        block = unknown_;
        return;
    }
    juce::ValueTree state ("PulseSounds");
    state.setProperty ("patch", patchId(), nullptr);
    state.setProperty ("gain", gain_->get(), nullptr);
    state.setProperty ("articulation", articulation_->get(), nullptr);
    for (int i = 0; i < Patch::maxMacros; ++i)
    {
        juce::ValueTree k ("Knob");
        k.setProperty ("name", macroName (i), nullptr);
        k.setProperty ("value", macros_[(size_t) i]->get(), nullptr);
        state.appendChild (k, nullptr);
    }
    juce::MemoryOutputStream out (block, false);
    state.writeToStream (out);
}

void PulseSoundsProcessor::setStateInformation (const void* data, int size)
{
    const auto state = juce::ValueTree::readFromData (data, (size_t) size);
    if (! state.hasType ("PulseSounds"))
        return;
    const auto* p = PatchBank::get().find (state["patch"].toString());
    if (p == nullptr)
    {
        // 이 판에 없는 소리 (더 새 판에서 만든 프로젝트): 값을 그대로 지녔다가 다시 저장한다. 소리는 지금 것 그대로
        const juce::ScopedLock sl (info_);
        unknown_.replaceAll (data, (size_t) size);
        error_ = u8 ("이 소리는 앱을 새 판으로 바꾸면 나와요: ") + state["patch"].toString();
        triggerAsyncUpdate();
        return;
    }
    const auto same = p == patch() && opened_once_;
    choose (p);
    if (! same)
        open (p);
    *gain_ = (float) (double) state["gain"];
    *articulation_ = (int) state["articulation"];
    // 이름으로 되찾는다: 나중 판에서 차례가 바뀌거나 새 손잡이가 끼어도 맞는 것에 들어간다
    for (int i = 0; i < state.getNumChildren(); ++i)
    {
        const auto k = state.getChild (i);
        const auto name = k["name"].toString();
        for (size_t m = 0; m < p->macros.size(); ++m)
            if (name.isNotEmpty() && p->macros[m].name == name)
                *macros_[m] = (float) (double) k["value"];
    }
}

} // namespace pd::sounds
