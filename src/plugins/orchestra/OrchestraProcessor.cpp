#include "OrchestraProcessor.h"
#include "OrchestraEditor.h"
#include "../BlockLock.h"
#include <sfizz.hpp>

namespace pd::orchestra
{

/** 주법별 sfizz 인스턴스 묶음. 읽기 스레드에서 만들어지고, 다 읽힌 뒤 오디오 쪽으로 넘어간다. */
struct OrchestraProcessor::Engine
{
    Instrument instrument;
    std::vector<std::unique_ptr<sfz::Sfizz>> synths; // instrument.articulations와 같은 순서 (못 읽은 것은 nullptr)
};

static juce::String u8 (const char* t) { return juce::String::fromUTF8 (t); }

OrchestraProcessor::OrchestraProcessor()
    : juce::AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    auto art = std::make_unique<juce::AudioParameterInt> (
        juce::ParameterID ("articulation", 1), u8 ("주법"), 0, maxArticulations - 1, 0,
        juce::AudioParameterIntAttributes().withStringFromValueFunction ([this] (int v, int)
        {
            const auto names = articulationNames();
            return juce::isPositiveAndBelow (v, names.size()) ? names[v] : juce::String (v + 1);
        }));
    articulationParam_ = art.get();
    addParameter (art.release());

    auto gain = std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("gain", 1), u8 ("볼륨"), juce::NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel ("dB"));
    gainParam_ = gain.get();
    addParameter (gain.release());

    noteArt_.fill (0);
}

OrchestraProcessor::~OrchestraProcessor()
{
    loadSerial_ += 1; // 읽는 중이면 다음 파일에서 멈춘다
    loader_.removeAllJobs (true, 10000);
    cancelPendingUpdate();
}

//==============================================================================
void OrchestraProcessor::configure (Engine& e) const
{
    for (auto& s : e.synths)
        if (s != nullptr)
        {
            s->setSampleRate ((float) sampleRate_);
            s->setSamplesPerBlock (juce::jmax (64, blockSize_));
        }
}

void OrchestraProcessor::startLoad (Instrument inst)
{
    int serial = 0;
    {
        const juce::ScopedLock sl (infoLock_);
        serial = ++loadSerial_;
        loading_ = true;
        loaded_.reset();
        key_ = inst.key;
        instrument_ = inst;
        error_.clear();
    }
    triggerAsyncUpdate();

    loader_.addJob ([this, inst = std::move (inst), serial]
    {
        auto engine = std::make_unique<Engine>();
        engine->instrument = inst;
        juce::StringArray failed;
        for (auto& a : inst.articulations)
        {
            if (serial != loadSerial_.load())
                return; // 그 사이 다른 악기를 골랐다
            auto s = std::make_unique<sfz::Sfizz>();
            if (s->loadSfzFile (a.sfz.getFullPathName().toStdString()) && s->getNumRegions() > 0)
                engine->synths.push_back (std::move (s));
            else
            {
                engine->synths.push_back (nullptr);
                failed.add (a.sfz.getFileName());
            }
        }
        configure (*engine);

        {
            // 고른 것이 그대로인지 보고 넣고 '다 됐다' 고 하기까지 한 자물쇠로 (그 사이에 다른 악기를 고르면 앞의 것이 '다 됐다' 고 하지 않게)
            const juce::ScopedLock sl (infoLock_);
            if (serial != loadSerial_.load())
                return;
            {
                const juce::SpinLock::ScopedLockType spin (engineLock_);
                std::swap (engine_, engine);
                noteArt_.fill (0);
                freeWheeling_ = false; // 새 악기는 실시간 방식으로 시작한다: 렌더링이면 다음 블록에서 다시 켠다
            }
            error_ = failed.isEmpty() ? juce::String() : u8 ("읽지 못한 파일: ") + failed.joinIntoString (", ");
            loading_ = false;
            loaded_.signal();
        }
        engine.reset(); // 옛 인스턴스는 여기(읽기 스레드)에서 지운다
        triggerAsyncUpdate();
    });
}

void OrchestraProcessor::loadInstrument (const juce::String& key)
{
    if (auto* inst = Library::get().find (key))
    {
        startLoad (*inst);
        return;
    }
    // 라이브러리가 지워졌거나 아직 설치 전: 이름만 기억해 두고 소리는 비운다
    std::unique_ptr<Engine> old;
    {
        const juce::ScopedLock sl (infoLock_);
        ++loadSerial_; // 읽던 악기가 있으면 나중에 끼어들지 않게
        {
            const juce::SpinLock::ScopedLockType spin (engineLock_);
            std::swap (old, engine_);
        }
        key_ = key;
        instrument_ = {};
        instrument_.key = key;
        error_ = key.isEmpty() ? juce::String() : u8 ("악기를 찾지 못했어요. 라이브러리를 설치했는지 확인해 주세요: ") + key;
        loading_ = false;
        loaded_.signal();
    }
    triggerAsyncUpdate();
}

void OrchestraProcessor::loadInstrumentDirect (const Instrument& inst) { startLoad (inst); }

bool OrchestraProcessor::waitUntilLoaded (int timeoutMs) { return loaded_.wait (timeoutMs); }

juce::String OrchestraProcessor::instrumentKey() const { const juce::ScopedLock sl (infoLock_); return key_; }
Instrument OrchestraProcessor::instrument() const { const juce::ScopedLock sl (infoLock_); return instrument_; }
juce::String OrchestraProcessor::lastError() const { const juce::ScopedLock sl (infoLock_); return error_; }

//==============================================================================
juce::StringArray OrchestraProcessor::articulationNames() const
{
    const juce::ScopedLock sl (infoLock_);
    juce::StringArray names;
    for (auto& a : instrument_.articulations)
        names.add (a.name);
    return names;
}

juce::StringArray OrchestraProcessor::articulationShortNames() const
{
    const juce::ScopedLock sl (infoLock_);
    juce::StringArray names;
    for (auto& a : instrument_.articulations)
        names.add (a.shortName);
    return names;
}

int OrchestraProcessor::currentArticulation() const { return articulationParam_->get(); }

void OrchestraProcessor::setCurrentArticulation (int index)
{
    index = juce::jlimit (0, maxArticulations - 1, index);
    articulationParam_->beginChangeGesture();
    *articulationParam_ = index;
    articulationParam_->endChangeGesture();
    triggerAsyncUpdate();
}

//==============================================================================
void OrchestraProcessor::prepareToPlay (double sampleRate, int blockSize)
{
    sampleRate_ = sampleRate;
    blockSize_ = blockSize;
    scratch_.setSize (2, juce::jmax (blockSize, 4096));
    const juce::SpinLock::ScopedLockType sl (engineLock_);
    if (engine_ != nullptr)
        configure (*engine_);
}

void OrchestraProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    buffer.clear();
    const auto numSamples = buffer.getNumSamples();

    // 렌더링(오프라인)에서는 읽는 중인 악기를 기다린다. 실시간 재생에서는 기다리지 않고 조용히 지나간다.
    const auto offline = isNonRealtime();
    if (offline && loading_.load())
        loaded_.wait (60000);

    const BlockLock lock (engineLock_, offline);
    if (! lock.held() || engine_ == nullptr || engine_->synths.empty())
        return;

    auto& synths = engine_->synths;
    const auto count = (int) synths.size();

    if (isNonRealtime() != freeWheeling_)
    {
        freeWheeling_ = isNonRealtime();
        for (auto& s : synths)
            if (s != nullptr)
                freeWheeling_ ? s->enableFreeWheeling() : s->disableFreeWheeling();
    }

    const auto firstValid = [&]
    {
        for (int i = 0; i < count; ++i)
            if (synths[(size_t) i] != nullptr)
                return i;
        return -1;
    }();
    if (firstValid < 0)
        return;

    const auto pick = [&] (int art)
    {
        art = juce::jlimit (0, count - 1, art);
        return synths[(size_t) art] != nullptr ? art : firstValid;
    };
    const auto current = pick (articulationParam_->get());

    // 같은 자리에 온 폴리 애프터터치 = 그 노트의 주법 (메시지 순서는 상관없다)
    const auto articulationAt = [&] (int pos, int note) -> int
    {
        for (const auto m : midi)
            if (m.samplePosition == pos)
            {
                const auto msg = m.getMessage();
                if (msg.isAftertouch() && msg.getNoteNumber() == note && msg.getAfterTouchValue() > 0)
                    return msg.getAfterTouchValue() - 1;
            }
        return -1;
    };

    const auto toAll = [&] (auto&& fn) { for (auto& s : synths) if (s != nullptr) fn (*s); };

    for (const auto m : midi)
    {
        const auto msg = m.getMessage();
        const auto pos = juce::jlimit (0, numSamples - 1, m.samplePosition);
        if (msg.isNoteOn())
        {
            const auto explicitArt = articulationAt (m.samplePosition, msg.getNoteNumber());
            const auto art = explicitArt >= 0 ? pick (explicitArt) : current;
            noteArt_[(size_t) msg.getNoteNumber()] = (int8_t) art;
            synths[(size_t) art]->noteOn (pos, msg.getNoteNumber(), msg.getVelocity());
        }
        else if (msg.isNoteOff())
        {
            const auto art = pick (noteArt_[(size_t) msg.getNoteNumber()]);
            synths[(size_t) art]->noteOff (pos, msg.getNoteNumber(), msg.getVelocity());
        }
        else if (msg.isAftertouch())
        {
            // 주법 표시로만 쓴다 (악기에는 보내지 않음)
        }
        else if (msg.isController())
        {
            const auto cc = msg.getControllerNumber(), value = msg.getControllerValue();
            if (cc == 120 || cc == 123)
                toAll ([] (sfz::Sfizz& s) { s.allSoundOff(); });
            else
                toAll ([&] (sfz::Sfizz& s) { s.cc (pos, cc, value); });
        }
        else if (msg.isPitchWheel())
            toAll ([&] (sfz::Sfizz& s) { s.pitchWheel (pos, msg.getPitchWheelValue() - 8192); });
        else if (msg.isChannelPressure())
            toAll ([&] (sfz::Sfizz& s) { s.channelAftertouch (pos, msg.getChannelPressureValue()); });
        else if (msg.isAllNotesOff() || msg.isAllSoundOff())
            toAll ([] (sfz::Sfizz& s) { s.allSoundOff(); });
    }

    // 주법별로 렌더링해서 더한다
    const auto outChannels = juce::jmin (2, buffer.getNumChannels());
    for (int done = 0; done < numSamples;)
    {
        const auto n = juce::jmin (numSamples - done, scratch_.getNumSamples());
        for (auto& s : synths)
        {
            if (s == nullptr)
                continue;
            scratch_.clear (0, n);
            float* outs[2] = { scratch_.getWritePointer (0), scratch_.getWritePointer (1) };
            s->renderBlock (outs, (size_t) n, 1);
            for (int ch = 0; ch < outChannels; ++ch)
                buffer.addFrom (ch, done, scratch_, ch, 0, n);
        }
        done += n;
    }

    buffer.applyGain (juce::Decibels::decibelsToGain (gainParam_->get()));
}

//==============================================================================
juce::AudioProcessorEditor* OrchestraProcessor::createEditor() { return new OrchestraEditor (*this); }

int OrchestraProcessor::getNumPrograms() { return juce::jmax (1, (int) Library::get().instruments().size()); }

int OrchestraProcessor::getCurrentProgram()
{
    const auto key = instrumentKey();
    const auto& list = Library::get().instruments();
    for (size_t i = 0; i < list.size(); ++i)
        if (list[i].key == key)
            return (int) i;
    return 0;
}

void OrchestraProcessor::setCurrentProgram (int index)
{
    const auto& list = Library::get().instruments();
    if (juce::isPositiveAndBelow (index, (int) list.size()) && list[(size_t) index].key != instrumentKey())
        startLoad (list[(size_t) index]);
}

const juce::String OrchestraProcessor::getProgramName (int index)
{
    const auto& list = Library::get().instruments();
    if (juce::isPositiveAndBelow (index, (int) list.size()))
        return list[(size_t) index].displayName();
    return u8 ("라이브러리 없음");
}

void OrchestraProcessor::getStateInformation (juce::MemoryBlock& block)
{
    juce::ValueTree state ("PULSE_ORCHESTRA");
    state.setProperty ("instrument", instrumentKey(), nullptr);
    state.setProperty ("articulation", articulationParam_->get(), nullptr);
    state.setProperty ("gain", gainParam_->get(), nullptr);
    juce::MemoryOutputStream out (block, false);
    state.writeToStream (out);
}

void OrchestraProcessor::setStateInformation (const void* data, int size)
{
    const auto state = juce::ValueTree::readFromData (data, (size_t) size);
    if (! state.hasType ("PULSE_ORCHESTRA"))
        return;
    *articulationParam_ = (int) state.getProperty ("articulation", 0);
    *gainParam_ = (float) state.getProperty ("gain", 0.0f);
    const auto key = state.getProperty ("instrument").toString();
    bool hasEngine = false;
    {
        const juce::SpinLock::ScopedLockType sl (engineLock_);
        hasEngine = engine_ != nullptr;
    }
    if (key != instrumentKey() || ! hasEngine)
        loadInstrument (key);
}

} // namespace pd::orchestra
