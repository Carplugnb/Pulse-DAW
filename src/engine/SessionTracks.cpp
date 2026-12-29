// 트랙과 악기 · 이펙트: 만들기 · 지우기 · 프리셋 · 채널 스트립 · 음량 · 팬
#include "PerfLog.h"
#include "Session.h"
#include "SessionInternal.h"
#include "MidiLearnParts.h"
#include "DeviceTuning.h"
#include "Articulations.h"
#include "InputMonitor.h"
#include "Metronome.h"
#include "Sounds.h"
#include "../plugins/BuiltIns.h"
#include "../bridge/Bridge.h"

namespace pd
{

static const juce::Identifier presetProperty ("pdPreset");

juce::String presetName (InstrumentPreset p)
{
    switch (p)
    {
        case InstrumentPreset::bass:  return "Bass";
        case InstrumentPreset::lead:  return "Lead";
        case InstrumentPreset::pad:   return "Pad";
        case InstrumentPreset::keys:  return "Keys";
        case InstrumentPreset::pluck: return "Pluck";
    }
    return {};
}

//==============================================================================
/** 자동화 가능한 파라미터는 저장값과 실제 파라미터를 함께 바꾼다.
    저장값만 바꾸면 소리에 반영되는 게 한 박자 늦어서, 바로 렌더링하면 이전 소리가 나온다. */
static void setParam (te::AutomatableParameter::Ptr& param, juce::CachedValue<float>& value, float v)
{
    value = v;
    if (param != nullptr)
        param->setParameter (v, juce::dontSendNotification);
}

static void setOsc (te::FourOscPlugin& s, int index, int wave, float levelDb, float tune = 0.0f,
                    int voices = 1, float detune = 0.0f, float spread = 0.0f)
{
    auto& o = *s.oscParams[index];
    o.waveShapeValue = wave; // te::Oscillator::Waves: 0 없음, 1 사인, 2 사각, 3 톱니, 4 삼각, 5 노이즈
    o.voicesValue = voices;
    setParam (o.level, o.levelValue, levelDb);
    setParam (o.tune, o.tuneValue, tune);
    setParam (o.detune, o.detuneValue, detune);
    setParam (o.spread, o.spreadValue, spread);
}

static void setAmp (te::FourOscPlugin& s, float a, float d, float sustainPercent, float r)
{
    setParam (s.ampAttack, s.ampAttackValue, a);
    setParam (s.ampDecay, s.ampDecayValue, d);
    setParam (s.ampSustain, s.ampSustainValue, sustainPercent);
    setParam (s.ampRelease, s.ampReleaseValue, r);
}

static void setFilter (te::FourOscPlugin& s, float freqNote, float resonance, float envAmount,
                       float decay, float sustainPercent)
{
    s.filterTypeValue = 1; // 로우패스
    setParam (s.filterFreq, s.filterFreqValue, freqNote);
    setParam (s.filterResonance, s.filterResonanceValue, resonance);
    setParam (s.filterAmount, s.filterAmountValue, envAmount);
    setParam (s.filterAttack, s.filterAttackValue, 0.0f);
    setParam (s.filterDecay, s.filterDecayValue, decay);
    setParam (s.filterSustain, s.filterSustainValue, sustainPercent);
    setParam (s.filterRelease, s.filterReleaseValue, 0.1f);
}

static void setReverb (te::FourOscPlugin& s, float mix, float size)
{
    s.reverbOnValue = mix > 0.0f;
    setParam (s.reverbMix, s.reverbMixValue, mix);
    setParam (s.reverbSize, s.reverbSizeValue, size);
    setParam (s.reverbDamping, s.reverbDampingValue, 0.5f);
    setParam (s.reverbWidth, s.reverbWidthValue, 1.0f);
}

void Session::applyPreset (te::AudioTrack& track, InstrumentPreset preset)
{
    newTransaction ("Change instrument");
    auto* synth = synthOf (track);
    if (synth == nullptr)
    {
        removeInstruments (track);

        auto created = edit_->getPluginCache().createNewPlugin (te::FourOscPlugin::xmlTypeName, {});
        if (created == nullptr)
            return;

        track.pluginList.insertPlugin (created, 0, nullptr);
        synth = synthOf (track);
        if (synth == nullptr)
            return;
    }

    auto& s = *synth;
    for (int i = 0; i < 4; ++i)
        setOsc (s, i, 0, 0.0f);

    setReverb (s, 0.0f, 0.0f);
    setParam (s.masterLevel, s.masterLevelValue, 0.0f);

    switch (preset)
    {
        case InstrumentPreset::bass:
            setOsc (s, 0, 3, 0.0f);
            setOsc (s, 1, 2, -8.0f, -12.0f);
            setFilter (s, 66.0f, 20.0f, 0.35f, 0.25f, 10.0f);
            setAmp (s, 0.002f, 0.3f, 70.0f, 0.06f);
            setParam (s.masterLevel, s.masterLevelValue, -11.0f);
            break;

        case InstrumentPreset::lead:
            setOsc (s, 0, 3, 0.0f, 0.0f, 3, 0.12f, 50.0f);
            setOsc (s, 1, 2, -10.0f, 12.0f);
            setFilter (s, 100.0f, 15.0f, 0.1f, 0.3f, 70.0f);
            setAmp (s, 0.005f, 0.2f, 80.0f, 0.15f);
            setReverb (s, 0.15f, 0.5f);
            setParam (s.masterLevel, s.masterLevelValue, -13.0f);
            break;

        case InstrumentPreset::pad:
            setOsc (s, 0, 3, 0.0f, 0.0f, 4, 0.2f, 80.0f);
            setOsc (s, 1, 3, -12.0f, 12.0f, 2, 0.15f, 60.0f);
            setFilter (s, 88.0f, 10.0f, 0.0f, 0.5f, 80.0f);
            setAmp (s, 0.6f, 1.0f, 85.0f, 1.5f);
            setReverb (s, 0.35f, 0.8f);
            setParam (s.masterLevel, s.masterLevelValue, -16.0f);
            break;

        case InstrumentPreset::keys:
            setOsc (s, 0, 4, 0.0f);
            setOsc (s, 1, 1, -10.0f, 12.0f);
            setFilter (s, 105.0f, 5.0f, 0.2f, 0.4f, 40.0f);
            setAmp (s, 0.003f, 0.9f, 25.0f, 0.25f);
            setReverb (s, 0.12f, 0.4f);
            setParam (s.masterLevel, s.masterLevelValue, -15.0f);
            break;

        case InstrumentPreset::pluck:
            setOsc (s, 0, 2, 0.0f);
            setOsc (s, 1, 3, -6.0f, 0.0f, 2, 0.08f, 40.0f);
            setFilter (s, 60.0f, 25.0f, 0.6f, 0.18f, 0.0f);
            setAmp (s, 0.001f, 0.35f, 0.0f, 0.2f);
            setReverb (s, 0.2f, 0.5f);
            setParam (s.masterLevel, s.masterLevelValue, -11.0f);
            break;
    }

    track.state.setProperty (presetProperty, (int) preset, &undoManager());
}

std::optional<InstrumentPreset> Session::presetOf (const te::AudioTrack& track) const
{
    if (! track.state.hasProperty (presetProperty))
        return {};

    const auto v = (int) track.state[presetProperty];
    if (v < 0 || v >= numPresets)
        return {};

    return (InstrumentPreset) v;
}

void Session::removeInstruments (te::AudioTrack& track)
{
    for (auto* p : track.pluginList.getPlugins())
        if (p->isSynth())
            p->deleteFromParent();
}

/** 되돌리기 단계(newTransaction)를 먼저 연 다음에 부른다: 엔진은 플러그인을 만들면서도 되돌릴 것을 적는다. 거꾸로 하면 그것이
    이름 없는 단계로 따로 남아, 되돌리기를 한 번 더 눌러야 앞의 일로 간다 */
te::Plugin::Ptr Session::createExternal (const juce::PluginDescription& desc)
{
    lastPluginError_.clear();
    auto created = edit_->getPluginCache().createNewPlugin (te::ExternalPlugin::create (engine_, desc));
    auto* ext = dynamic_cast<te::ExternalPlugin*> (created.get());
    if (ext == nullptr)
    {
        lastPluginError_ = "plug-in could not be created";
        return {};
    }

    ext->initialiseFully();
    // 브리지 플러그인(Wine · PC)은 뒤에서 띄운다: 아직 인스턴스가 없어도 자리는 넣고, 다 뜨면 Tracktion 이 붙인다
    if (ext->getAudioPluginInstance() == nullptr && ! ext->isInitialisingAsync())
    {
        lastPluginError_ = ext->getLoadError();
        return {};
    }

    noteFreshPlugin (*ext);
    return created;
}

bool Session::setInstrumentPlugin (te::AudioTrack& track, const juce::PluginDescription& desc)
{
    if (! desc.isInstrument)
        return false;

    newTransaction ("Change instrument");
    auto created = createExternal (desc);
    if (created == nullptr)
        return false;

    removeInstruments (track);
    track.pluginList.insertPlugin (created, 0, nullptr);
    track.state.removeProperty (presetProperty, &undoManager());
    return true;
}

bool Session::setBuiltInInstrument (te::AudioTrack& track, const juce::String& id)
{
    auto* info = findBuiltIn (id);
    return info != nullptr && info->isInstrument && setInstrumentPlugin (track, describe (*info));
}

te::AudioTrack* Session::addPluginTrack (const juce::PluginDescription& desc)
{
    if (! desc.isInstrument)
        return nullptr;

    newTransaction ("Add track");

    const auto existing = tracks();
    auto track = edit_->insertNewAudioTrack (te::TrackInsertPoint (nullptr, existing.getLast()), nullptr);
    if (track == nullptr)
        return nullptr;

    track->setName (desc.name);
    track->setColour (trackPaletteColour (existing.size()));

    {
        const juce::ScopedValueSetter<int> svs (batchDepth_, batchDepth_ + 1); // 같은 되돌리기 단위로
        if (! setInstrumentPlugin (*track, desc))
        {
            edit_->deleteTrack (track.get());
            return nullptr;
        }
    }

    select (track.get(), nullptr);
    return track.get();
}

te::Plugin* Session::addEffectPlugin (te::AudioTrack& t, const juce::PluginDescription& desc)
{
    newTransaction ("Add effect");
    auto plugin = createExternal (desc);
    if (plugin == nullptr)
        return nullptr;

    const auto plugins = t.pluginList.getPlugins();
    int index = plugins.size();
    for (int i = 0; i < plugins.size(); ++i)
    {
        if (isChannelPlugin (plugins[i].get()))
        {
            index = i;
            break;
        }
    }

    t.pluginList.insertPlugin (plugin, index, nullptr);
    return plugin.get();
}

te::AudioTrack* Session::addSamplerTrack (const juce::File& sample)
{
    lastImportError_.clear();
    if (! sample.existsAsFile())
    {
        lastImportError_ = juce::String::fromUTF8 ("샘플 파일을 열지 못했어요.");
        return nullptr;
    }

    // 프로젝트와 함께 다니게 프로젝트의 오디오 폴더로 복사해 둔다
    auto copy = audioFolder().getChildFile (sample.getFileName());
    audioFolder().createDirectory();
    if (! copy.existsAsFile() && ! sample.copyFileTo (copy))
        copy = sample;

    newTransaction ("Add sampler track");
    const auto existing = tracks();
    auto track = edit_->insertNewAudioTrack (te::TrackInsertPoint (nullptr, existing.getLast()), nullptr);
    if (track == nullptr)
        return nullptr;

    auto created = edit_->getPluginCache().createNewPlugin (te::SamplerPlugin::xmlTypeName, {});
    auto* sampler = dynamic_cast<te::SamplerPlugin*> (created.get());
    if (sampler == nullptr)
    {
        edit_->deleteTrack (track.get());
        return nullptr;
    }
    track->pluginList.insertPlugin (created, 0, nullptr);

    const auto name = sample.getFileNameWithoutExtension();
    double seconds = 0.0;
    if (auto reader = std::unique_ptr<juce::AudioFormatReader> (engine_.getAudioFileFormatManager().readFormatManager.createReaderFor (copy)))
        seconds = reader->sampleRate > 0.0 ? (double) reader->lengthInSamples / reader->sampleRate : 0.0;
    // 길이를 주어야 소리가 난다 (0 이면 빈 구간)
    if (const auto error = seconds <= 0.0 ? juce::String::fromUTF8 ("읽을 수 없는 오디오 파일이에요.")
                                          : sampler->addSound (copy.getFullPathName(), name, 0.0, seconds, 0.0f);
        error.isNotEmpty())
    {
        lastImportError_ = error;
        edit_->deleteTrack (track.get());
        return nullptr;
    }
    sampler->setSoundParams (0, 60, 0, 127);
    // 짧은 소리(드럼·효과음)는 건반을 떼도 끝까지, 긴 소리는 누르는 동안만
    sampler->setSoundOpenEnded (0, seconds < 2.0);

    track->setName (name);
    track->setColour (trackPaletteColour (existing.size()));
    select (track.get(), nullptr);
    return track.get();
}

te::AudioTrack* Session::addAudioTrack (const juce::String& name)
{
    PD_PERF ("session.addAudioTrack");
    newTransaction ("Add audio track");
    const auto existing = tracks();
    auto track = edit_->insertNewAudioTrack (te::TrackInsertPoint (nullptr, existing.getLast()), nullptr);
    if (track == nullptr)
        return nullptr;

    track->setName (name.isNotEmpty() ? name : juce::String ("Audio"));
    track->setColour (trackPaletteColour (existing.size()));
    track->state.setProperty ("pocketdawAudio", true, &undoManager());
    select (track.get(), nullptr);
    return track.get();
}

te::AudioTrack* Session::addBuiltInTrack (const juce::String& id, const juce::String& name)
{
    PD_PERF ("session.addBuiltInTrack");
    auto* info = findBuiltIn (id);
    if (info == nullptr)
        return nullptr;

    auto* track = addPluginTrack (describe (*info));
    if (track != nullptr && name.isNotEmpty())
        track->setName (name);
    return track;
}

juce::StringArray Session::programNames (te::Plugin& p) const
{
    juce::StringArray names;
    if (auto* ext = dynamic_cast<te::ExternalPlugin*> (&p))
        for (int i = 0; i < ext->getNumPrograms(); ++i)
            names.add (ext->getProgramName (i));

    return names;
}

int Session::currentProgram (te::Plugin& p) const
{
    if (auto* ext = dynamic_cast<te::ExternalPlugin*> (&p))
        return ext->getCurrentProgram();

    return -1;
}

void Session::setProgram (te::Plugin& p, int index)
{
    auto* ext = dynamic_cast<te::ExternalPlugin*> (&p);
    if (ext == nullptr || ! juce::isPositiveAndBelow (index, ext->getNumPrograms()))
        return;
    if (soundsOf (ext) != nullptr)
    {
        changeSound (*ext, sounds::PatchBank::get().patches()[(size_t) index].id);
        return;
    }

    changePlugin (p, "Choose a preset", [&]
    {
        ext->setCurrentProgram (index, true);
        p.state.removeProperty ("pdPresetName", nullptr); // 불러왔던 프리셋 파일 이름 (presets::loadedName) 대신 프로그램을 보인다
    });
    edit_->markAsChanged();
}

juce::String Session::instrumentLabel (te::AudioTrack& track) const
{
    if (isStack (track))
        return "Stack";
    if (isAudioTrack (track))
        return "Audio";

    if (auto preset = presetOf (track); preset && synthOf (track) != nullptr)
        return presetName (*preset);

    if (auto* p = instrumentOf (track))
    {
        if (auto* s = soundsOf (p); s != nullptr && s->patch() != nullptr)
            return s->patch()->name;
        if (auto id = builtInIdOf (*p); id.isNotEmpty())
            return findBuiltIn (id)->name;

        return dynamic_cast<te::FourOscPlugin*> (p) != nullptr ? juce::String ("4OSC") : p->getName();
    }

    return "-";
}

te::FourOscPlugin* Session::synthOf (te::AudioTrack& track) const
{
    return track.pluginList.findFirstPluginOfType<te::FourOscPlugin>();
}

te::AudioTrack* Session::addInstrumentTrack (InstrumentPreset preset, const juce::String& name)
{
    PD_PERF ("session.addInstrumentTrack");
    newTransaction ("Add track");

    const auto existing = tracks();
    auto track = edit_->insertNewAudioTrack (te::TrackInsertPoint (nullptr, existing.getLast()), nullptr);
    if (track == nullptr)
        return nullptr;

    track->setName (name.isNotEmpty() ? name : presetName (preset));
    track->setColour (trackPaletteColour (existing.size()));
    {
        const juce::ScopedValueSetter<int> svs (batchDepth_, batchDepth_ + 1); // 같은 되돌리기 단위로
        applyPreset (*track, preset);
    }
    select (track.get(), nullptr);
    return track.get();
}

void Session::deleteTrack (te::AudioTrack& track)
{
    if (isStack (track))
    {
        // 묶음 트랙을 지우면 묶음만 풀린다 (안의 트랙과 리전은 남는다)
        allPreviewNotesOff();
        const auto members = stackMembers (track).size();
        if (onRemoved)
            onRemoved (track.getName() + (members > 0 ? juce::String::fromUTF8 (" 묶음을 풀었어요 (안의 트랙은 그대로 있어요)")
                                                      : juce::String::fromUTF8 (" 묶음을 지웠어요")));
        dissolveStack (track);
        return;
    }

    newTransaction ("Delete track");
    allPreviewNotesOff();
    if (onRemoved)
        onRemoved (track.getName() + juce::String::fromUTF8 (" 트랙을 지웠어요"));

    const auto wasSelected = track.itemID == selectedTrackId_;
    edit_->deleteTrack (&track);

    if (wasSelected)
    {
        const auto remaining = tracks();
        selectedTrackId_ = remaining.isEmpty() ? te::EditItemID() : remaining.getFirst()->itemID;
        selectedClipId_ = {};
        routeMidiInputsToSelectedTrack();
        notifySelection();
    }
}

void Session::setTrackName (te::AudioTrack& t, const juce::String& name)
{
    if (name.trim().isEmpty() || name == t.getName())
        return;

    newTransaction ("Rename track");
    t.setName (name.trim());
}

void Session::setMute (te::AudioTrack& t, bool m)
{
    newTransaction ("Mute");
    t.setMute (m);
}

void Session::setSolo (te::AudioTrack& t, bool s)
{
    newTransaction ("Solo");
    t.setSolo (s);
}

void Session::setVolumeDb (te::AudioTrack& t, float db, bool startTransaction)
{
    // 오토메이션을 쓰는 중이면 그 쓰기 전체가 되돌리기 한 번이 되도록 새로 끊지 않는다
    if (startTransaction && ! isWritingAutomation (autoParam (t, AutoParam::volume)))
        newTransaction ("Volume");

    if (auto* vp = t.getVolumePlugin())
        vp->setVolumeDb (db);
}

juce::Array<te::AudioTrack*> Session::tracks() const
{
    auto all = te::getAudioTracks (*edit_);
    for (int i = all.size(); --i >= 0;)
        if (all[i]->state.hasProperty (busId))
            all.remove (i);
    return all;
}

void Session::setPan (te::AudioTrack& t, float p, bool startTransaction)
{
    if (startTransaction && ! isWritingAutomation (autoParam (t, AutoParam::pan)))
        newTransaction ("Pan");

    if (auto* vp = t.getVolumePlugin())
        vp->setPan (p);
}

float Session::volumeDb (te::AudioTrack& t) const
{
    auto* vp = t.getVolumePlugin();
    return vp != nullptr ? vp->getVolumeDb() : 0.0f;
}

float Session::pan (te::AudioTrack& t) const
{
    auto* vp = t.getVolumePlugin();
    return vp != nullptr ? vp->getPan() : 0.0f;
}

//==============================================================================
te::Plugin* Session::instrumentOf (te::AudioTrack& t) const
{
    for (auto* p : t.pluginList.getPlugins())
        if (p->isSynth())
            return p;

    return nullptr;
}

juce::Array<te::Plugin*> Session::effectsOf (te::AudioTrack& t) const
{
    juce::Array<te::Plugin*> result;
    for (auto* p : t.pluginList.getPlugins())
        if (! p->isSynth() && ! isChannelPlugin (p))
            result.add (p);

    return result;
}

void Session::copyChannelStrip (te::AudioTrack& t)
{
    stripCopy_ = {};
    if (auto* inst = instrumentOf (t))
    {
        inst->flushPluginStateToValueTree();
        stripCopy_.instrument = inst->state.createCopy();
    }
    for (auto* p : effectsOf (t))
    {
        p->flushPluginStateToValueTree();
        stripCopy_.effects.push_back (p->state.createCopy());
    }
    stripCopy_.from = t.getName();
}

bool Session::pasteChannelStrip (te::AudioTrack& t, bool withInstrument)
{
    if (! hasChannelStripCopy() || edit_ == nullptr)
        return false;
    withInstrument = withInstrument && stripCopy_.instrument.isValid() && ! isAudioTrack (t);
    bool ok = true;
    batch ("Paste channel strip", [&]
    {
        for (auto* p : effectsOf (t))
            p->deleteFromParent();
        if (withInstrument)
        {
            if (auto* old = instrumentOf (t))
                old->deleteFromParent();
            auto v = stripCopy_.instrument.createCopy();
            te::EditItemID::remapIDs (v, nullptr, *edit_);
            ok = t.pluginList.insertPlugin (v, 0) != nullptr && ok;
        }
        for (const auto& source : stripCopy_.effects)
        {
            const auto plugins = t.pluginList.getPlugins();
            int index = plugins.size();
            for (int i = 0; i < plugins.size(); ++i)
                if (isChannelPlugin (plugins[i].get()))
                {
                    index = i;
                    break;
                }
            auto v = source.createCopy();
            te::EditItemID::remapIDs (v, nullptr, *edit_);
            ok = t.pluginList.insertPlugin (v, index) != nullptr && ok;
        }
    });
    edit_->restartPlayback();
    return ok;
}

te::Plugin* Session::addEffect (te::AudioTrack& t, const juce::String& type)
{
    newTransaction ("Add effect");
    auto plugin = edit_->getPluginCache().createNewPlugin (type, {});
    if (plugin == nullptr)
        return nullptr;

    // 볼륨·팬 플러그인 바로 앞에 넣는다.
    const auto plugins = t.pluginList.getPlugins();
    int index = plugins.size();
    for (int i = 0; i < plugins.size(); ++i)
    {
        if (isChannelPlugin (plugins[i].get()))
        {
            index = i;
            break;
        }
    }

    t.pluginList.insertPlugin (plugin, index, nullptr);
    return plugin.get();
}

void Session::removePlugin (te::Plugin& p)
{
    newTransaction ("Remove plug-in");
    const auto name = p.getName();
    flushQuietly (p); // 되돌리면 막 돌린 손잡이까지 그대로 돌아오게
    p.deleteFromParent();
    if (onRemoved)
        onRemoved (name + juce::String::fromUTF8 (" 플러그인을 뺐어요"));
}

void Session::movePlugin (te::Plugin& p, int delta)
{
    auto* track = dynamic_cast<te::AudioTrack*> (p.getOwnerTrack());
    if (track == nullptr || delta == 0)
        return;

    const auto effects = effectsOf (*track);
    const auto from = effects.indexOf (&p);
    const auto to = from + delta;
    if (from < 0 || ! juce::isPositiveAndBelow (to, effects.size()))
        return;

    newTransaction ("Move plug-in");

    // 이펙트들끼리만 자리를 바꾼다 (ValueTree에서 직접 옮겨 상태를 그대로 유지).
    auto parent = p.state.getParent();
    const auto targetIndex = parent.indexOf (effects[to]->state);
    parent.moveChild (parent.indexOf (p.state), targetIndex, &undoManager());
}

void Session::setPluginEnabled (te::Plugin& p, bool enabled)
{
    newTransaction ("Bypass");
    p.setEnabled (enabled);
}

void Session::setTrackColour (te::AudioTrack& track, juce::Colour colour)
{
    newTransaction ("Track colour");
    track.setColour (colour);
}

const juce::Array<juce::Colour>& Session::palette()
{
    static const juce::Array<juce::Colour> colours {
        juce::Colour (0xff4fc36b), juce::Colour (0xff3f9be0), juce::Colour (0xffe8b530), juce::Colour (0xff2fc4c0),
        juce::Colour (0xffe0605c), juce::Colour (0xffb07be8), juce::Colour (0xffef8b3a), juce::Colour (0xffe36fa8),
        juce::Colour (0xff8fc94a), juce::Colour (0xff6f7ff0), juce::Colour (0xff9aa3ad), juce::Colour (0xffc9a26b)
    };
    return colours;
}

} // namespace pd
