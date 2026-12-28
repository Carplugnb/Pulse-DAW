#include "Session.h"
#include "Sounds.h"
#include "MidiLearnParts.h"

namespace pd
{

// MIDI 배우기: 프로젝트 안의 우리 목록(PDMIDIMAP)에 (채널, CC) → (플러그인, 파라미터) 로 적는다.
// 엔진의 ParameterControlMappings 는 쓰지 않는다 (저장이 되돌리기와 어긋나고, 화면 초점 개념에 묶여 있다).
static const juce::Identifier mapsId { "PDMIDIMAP" }, mapId { "MAP" }, mapChannelId { "channel" }, mapCcId { "cc" },
    mapPluginId { "plugin" }, mapParamId { "param" };

void Session::attachMidiTap()
{
    if (midiTap_ == nullptr)
        midiTap_ = std::make_unique<MidiTap> (*this);
    detachMidiTap();
    for (auto& device : engine_.getDeviceManager().getMidiInDevices())
        if (auto* physical = dynamic_cast<te::PhysicalMidiInputDevice*> (device.get()))
        {
            physical->addListener (midiTap_.get());
            midiTap_->attached.push_back (device);
        }
}

void Session::detachMidiTap()
{
    if (midiTap_ == nullptr)
        return;
    for (auto& weak : midiTap_->attached)
        if (auto device = weak.lock())
            if (auto* physical = dynamic_cast<te::PhysicalMidiInputDevice*> (device.get()))
                physical->removeListener (midiTap_.get());
    midiTap_->attached.clear();
}

juce::String Session::parameterDisplayName (te::AutomatableParameter& p) const
{
    juce::String owner;
    if (auto* plugin = p.getPlugin())
        if (auto* track = plugin->getOwnerTrack())
            owner = track->getName();
    auto name = parameterName (p);
    if (dynamic_cast<te::VolumeAndPanPlugin*> (p.getPlugin()) != nullptr)
        name = p.paramID == "pan" ? juce::String::fromUTF8 ("팬") : p.paramID == "volume" ? juce::String::fromUTF8 ("볼륨") : name;
    else if (auto* plugin = p.getPlugin())
        name = plugin->getName() + " " + name;
    return owner.isNotEmpty() ? owner + juce::String::fromUTF8 (" · ") + name : name;
}

std::vector<Session::MidiMapping> Session::midiMappings() const
{
    std::vector<MidiMapping> out;
    for (const auto& item : edit_->state.getChildWithName (mapsId))
    {
        if (! item.hasType (mapId))
            continue;
        MidiMapping m;
        m.channel = juce::jlimit (1, 16, (int) item[mapChannelId]);
        m.controller = (int) item[mapCcId];
        m.plugin = te::EditItemID::fromVar (item[mapPluginId]);
        m.param = item[mapParamId].toString();
        if (auto plugin = te::findPluginForID (*edit_, m.plugin))
            if (auto param = plugin->getAutomatableParameterByID (m.param))
                m.name = parameterDisplayName (*param);
        if (m.name.isEmpty())
            m.name = juce::String::fromUTF8 ("(없어진 조절기)");
        out.push_back (m);
    }
    return out;
}

void Session::setMidiLearn (bool on)
{
    midiLearn_ = on;
    learnTarget_ = nullptr;
}

juce::String Session::midiLearnTargetName() const
{
    return learnTarget_ != nullptr ? parameterDisplayName (*learnTarget_) : juce::String();
}

void Session::removeMidiMapping (int index)
{
    auto list = edit_->state.getChildWithName (mapsId);
    if (! juce::isPositiveAndBelow (index, list.getNumChildren()))
        return;
    newTransaction ("Remove MIDI assignment");
    list.removeChild (index, &undoManager());
    mappingCacheDirty_ = true;
}

void Session::clearMidiMappings()
{
    auto list = edit_->state.getChildWithName (mapsId);
    if (! list.isValid() || list.getNumChildren() == 0)
        return;
    newTransaction ("Clear MIDI assignments");
    list.removeAllChildren (&undoManager());
    mappingCacheDirty_ = true;
}

void Session::rebuildMappingCache()
{
    mappingCache_.clear();
    for (const auto& item : edit_->state.getChildWithName (mapsId))
        if (item.hasType (mapId))
            if (auto plugin = te::findPluginForID (*edit_, te::EditItemID::fromVar (item[mapPluginId])))
                if (auto param = plugin->getAutomatableParameterByID (item[mapParamId].toString()))
                    mappingCache_[{ juce::jlimit (1, 16, (int) item[mapChannelId]), (int) item[mapCcId] }].push_back (param.get());
    mappingCacheDirty_ = false;
}

bool Session::handleControllerMessage (const juce::MidiMessage& m)
{
    if (! m.isController() || edit_ == nullptr)
        return false;
    const auto channel = m.getChannel(), cc = m.getControllerNumber();
    const auto value = (float) m.getControllerValue() / 127.0f;

    if (midiLearn_)
    {
        auto target = learnTarget_;
        if (target == nullptr || target->getPlugin() == nullptr)
            return false; // 화면의 조절기를 먼저 움직여야 한다
        auto* plugin = target->getPlugin();
        newTransaction ("MIDI Learn");
        auto list = edit_->state.getOrCreateChildWithName (mapsId, &undoManager());
        // 같은 CC 나 같은 조절기에 이어져 있던 것은 떼어 낸다 (하나에 하나)
        for (int i = list.getNumChildren(); --i >= 0;)
        {
            const auto item = list.getChild (i);
            const auto sameControl = (int) item[mapChannelId] == channel && (int) item[mapCcId] == cc;
            const auto sameTarget = te::EditItemID::fromVar (item[mapPluginId]) == plugin->itemID && item[mapParamId].toString() == target->paramID;
            if (sameControl || sameTarget)
                list.removeChild (i, &undoManager());
        }
        juce::ValueTree item (mapId);
        item.setProperty (mapChannelId, channel, nullptr);
        item.setProperty (mapCcId, cc, nullptr);
        item.setProperty (mapPluginId, plugin->itemID.toVar(), nullptr);
        item.setProperty (mapParamId, target->paramID, nullptr);
        list.addChild (item, -1, &undoManager());
        mappingCacheDirty_ = true;
        learnTarget_ = nullptr; // 다음 것은 다른 조절기를 다시 움직여서
        if (onMidiLearnt)
            onMidiLearnt ("CC " + juce::String (cc) + (channel != 1 ? " (ch " + juce::String (channel) + ")" : juce::String()) + "  →  " + parameterDisplayName (*target));
        return true;
    }

    if (mappingCacheDirty_)
        rebuildMappingCache();
    const auto it = mappingCache_.find ({ channel, cc });
    if (it == mappingCache_.end())
        return false;
    // 손잡이를 한 번 돌리는 동안의 바뀜은 되돌리기 한 단계로 (잠깐 쉬거나 다른 손잡이로 가면 새 단계)
    const auto now = juce::Time::getMillisecondCounterHiRes();
    const auto key = channel * 1000 + cc;
    if (key != lastControllerKey_ || now - lastControllerMs_ > 800.0)
        newTransaction ("Controller");
    lastControllerKey_ = key;
    lastControllerMs_ = now;
    for (auto& param : it->second)
        param->setNormalisedParameter (value, juce::sendNotificationSync);
    return true;
}

} // namespace pd
