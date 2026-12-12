#include "Articulations.h"
#include "../plugins/BuiltIns.h"

namespace pd::articulations
{

int get (const te::MidiNote& n) { return juce::jmax (0, (int) n.state.getProperty (noteProperty, 0)); }

void set (te::MidiNote& n, int articulation, juce::UndoManager* um)
{
    if (articulation <= 0)
        n.state.removeProperty (noteProperty, um);
    else
        n.state.setProperty (noteProperty, juce::jlimit (1, 127, articulation), um);
}

ArticulationSource* sourceFor (te::Plugin* plugin)
{
    if (auto* ext = dynamic_cast<te::ExternalPlugin*> (plugin))
        if (auto* wrapped = dynamic_cast<WrappedProcessor*> (ext->getAudioPluginInstance()))
            return dynamic_cast<ArticulationSource*> (&wrapped->inner());
    return nullptr;
}

ArticulationSource* sourceFor (Session& session, te::AudioTrack& track) { return sourceFor (session.instrumentOf (track)); }

void rebuild (juce::ValueTree sequence)
{
    // 지난번에 만든 것을 지운다
    for (int i = sequence.getNumChildren(); --i >= 0;)
    {
        const auto child = sequence.getChild (i);
        if (child.hasType (te::IDs::CONTROL) && (bool) child.getProperty (generatedProperty, false))
            sequence.removeChild (i, nullptr);
    }

    // 번호가 있는 노트마다 시작 자리에 폴리 애프터터치 하나 (되돌리기에 넣지 않는다: 노트에서 다시 만들 수 있으므로)
    juce::Array<juce::ValueTree> toAdd;
    for (const auto& child : sequence)
    {
        if (! child.hasType (te::IDs::NOTE))
            continue;
        const auto art = (int) child.getProperty (noteProperty, 0);
        if (art <= 0)
            continue;
        auto ev = te::MidiControllerEvent::createControllerEvent (te::BeatPosition::fromBeats ((double) child.getProperty (te::IDs::b)),
                                                                  te::MidiControllerEvent::aftertouchType,
                                                                  juce::jlimit (1, 127, art) << 7,
                                                                  (int) child.getProperty (te::IDs::p));
        ev.setProperty (generatedProperty, true, nullptr);
        toAdd.add (ev);
    }
    for (auto& ev : toAdd)
        sequence.appendChild (ev, nullptr);
}

//==============================================================================
Sync::Sync (Session& s) : session_ (s)
{
    session_.addListener (this);
    attach();
}

Sync::~Sync()
{
    cancelPendingUpdate();
    watched_.removeListener (this);
    session_.removeListener (this);
}

void Sync::attach()
{
    watched_.removeListener (this);
    dirty_.clear();
    watched_ = session_.edit().state;
    watched_.addListener (this);
}

void Sync::markDirty (const juce::ValueTree& sequence)
{
    if (rebuilding_ || ! sequence.isValid())
        return;
    dirty_.addIfNotAlreadyThere (sequence);
    triggerAsyncUpdate();
}

static bool needsWork (const juce::ValueTree& sequence)
{
    for (const auto& child : sequence)
        if ((child.hasType (te::IDs::NOTE) && child.hasProperty (noteProperty))
            || (child.hasType (te::IDs::CONTROL) && (bool) child.getProperty (generatedProperty, false)))
            return true;
    return false;
}

void Sync::handleAsyncUpdate()
{
    const juce::ScopedValueSetter<bool> svs (rebuilding_, true);
    for (auto& seq : dirty_)
        if (seq.getParent().isValid() && needsWork (seq))
            rebuild (seq);
    dirty_.clear();
}

void Sync::valueTreePropertyChanged (juce::ValueTree& tree, const juce::Identifier& property)
{
    if (tree.hasType (te::IDs::NOTE) && (property == noteProperty || property == te::IDs::b || property == te::IDs::p))
        markDirty (tree.getParent());
}

void Sync::valueTreeChildAdded (juce::ValueTree& parent, juce::ValueTree& child)
{
    if (child.hasType (te::IDs::NOTE))
        markDirty (parent);
}

void Sync::valueTreeChildRemoved (juce::ValueTree& parent, juce::ValueTree& child, int)
{
    if (child.hasType (te::IDs::NOTE))
        markDirty (parent);
}

} // namespace pd::articulations
