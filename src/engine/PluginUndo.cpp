// 플러그인의 손잡이와 프리셋 되돌리기.
//
// 엔진은 제 이펙트(4OSC · 볼륨 …)의 값만 곡의 트리에 적어서 되돌린다. 플러그인 형식의 것(우리 악기와 이펙트)은 값이 플러그인 안에
// 있어서 되돌리기가 모르고 지나갔다: 손잡이를 잘못 돌리고 되돌리기를 누르면 그 앞에 한 일이 되돌아갔다.
// 그래서 잡았다 놓은 손잡이는 앞뒤 값을, 프리셋처럼 소리를 통째로 바꾸는 것은 앞뒤 상태를 되돌리기 기록에 따로 적는다.
// 밖에서 온 플러그인은 제 화면에 되돌리기가 있고 상태를 읽는 데 오래 걸리기도 해서 적지 않는다.
#include "Session.h"
#include "SessionInternal.h"
#include "Presets.h"
#include "../plugins/BuiltIns.h"

namespace tracktion::inline engine
{
extern std::atomic<int> pulseFlushNoUndoDepth; // tools/patch_tracktion.sh 의 pulseFlushNoUndo
}

namespace pd
{

void flushQuietly (te::Plugin& p)
{
    ++te::pulseFlushNoUndoDepth;
    p.flushPluginStateToValueTree();
    --te::pulseFlushNoUndoDepth;
}

/** 플러그인의 소리 하나: 곡에 적히는 그대로 */
struct Session::PluginMoment
{
    explicit PluginMoment (te::Plugin& p) : plugin (p.itemID)
    {
        flushQuietly (p);
        for (const auto& name : { te::IDs::state, te::IDs::programNum, presets::loadedNameId })
            if (p.state.hasProperty (name))
                properties.set (name, p.state[name]);
    }
    bool sameSound (const PluginMoment& other) const { return properties == other.properties; }
    int size() const { return properties[te::IDs::state].toString().length(); }

    void bringBack (te::ExternalPlugin& p) const
    {
        juce::ValueTree v (te::IDs::PLUGIN);
        for (const auto& property : properties)
            v.setProperty (property.name, property.value, nullptr);
        p.restorePluginStateFromValueTree (v);
        if (const auto* name = properties.getVarPointer (presets::loadedNameId))
            p.state.setProperty (presets::loadedNameId, *name, nullptr);
        else
            p.state.removeProperty (presets::loadedNameId, nullptr);
        flushQuietly (p);
        p.changed();
        p.edit.markAsChanged();
    }

    te::EditItemID plugin;
    juce::NamedValueSet properties;
};

namespace
{
    te::ExternalPlugin* pluginFor (te::Edit& edit, te::EditItemID id)
    {
        for (auto* p : te::getAllPlugins (edit, true))
            if (p->itemID == id)
                return dynamic_cast<te::ExternalPlugin*> (p);
        return nullptr;
    }

    // KnobChange 와 SoundChange 는 언제나 true 를 돌려준다: false 면 JUCE 가 되돌리기 기록을 모두 지운다
    struct KnobChange : juce::UndoableAction
    {
        KnobChange (te::Edit& e, te::EditItemID p, juce::String i, float b, float a) : edit (e), plugin (p), id (std::move (i)), before (b), after (a) {}

        bool perform() override { return turn (after); }
        bool undo() override { return turn (before); }
        int getSizeInUnits() override { return 4; }

        bool turn (float value) const
        {
            if (auto* p = pluginFor (edit, plugin))
                if (auto param = p->getAutomatableParameterByID (id))
                {
                    param->setNormalisedParameter (value, juce::sendNotificationSync);
                    flushQuietly (*p); // 이 앞의 '이펙트 넣기' 까지 되돌렸다가 다시 할 때 이 값으로 살아나게
                }
            return true;
        }

        te::Edit& edit;
        const te::EditItemID plugin;
        const juce::String id;
        const float before, after;
    };

} // namespace

struct Session::SoundChange : juce::UndoableAction
{
    SoundChange (te::Edit& e, PluginMoment b, PluginMoment a) : edit (e), before (std::move (b)), after (std::move (a)) {}

    bool perform() override
    {
        if (std::exchange (first, false))
            return true; // 이미 바꾼 것을 적는 중
        return go (after);
    }
    bool undo() override { return go (before); }
    int getSizeInUnits() override { return 4 + (before.size() + after.size()) / 1024; }

    bool go (const PluginMoment& to) const
    {
        if (auto* p = pluginFor (edit, to.plugin))
            to.bringBack (*p);
        return true;
    }

    te::Edit& edit;
    const PluginMoment before, after;
    bool first = true;
};

//==============================================================================
bool Session::knobsCanBeUndone (te::Plugin* p) const
{
    return dynamic_cast<te::ExternalPlugin*> (p) != nullptr && builtInIdOf (*p).isNotEmpty();
}

void Session::beginPluginChange (te::Plugin& plugin)
{
    if (! knobsCanBeUndone (&plugin))
        return;
    recordTurnedKnobs();
    pluginBefore_ = std::make_shared<PluginMoment> (plugin);
}

void Session::endPluginChange (te::Plugin& plugin, const char* name)
{
    const auto before = std::exchange (pluginBefore_, nullptr);
    if (before == nullptr || before->plugin != plugin.itemID)
        return;
    PluginMoment after (plugin);
    if (before->sameSound (after))
        return;
    if (plugin.itemID != freshPlugin_)
        newTransaction (name);
    undoManager().perform (new SoundChange (*edit_, *before, std::move (after)));
}

void Session::noteFreshPlugin (const te::Plugin& plugin)
{
    if (! freshPlugin_.isValid())
        juce::MessageManager::callAsync ([this, alive = alive_] { if (*alive) freshPlugin_ = {}; });
    freshPlugin_ = plugin.itemID;
}

void Session::changePlugin (te::Plugin& plugin, const char* name, const std::function<void()>& change)
{
    if (pluginBefore_ != nullptr && pluginBefore_->plugin == plugin.itemID)
        return change(); // 더 큰 바꾸기의 한 부분
    beginPluginChange (plugin);
    change();
    endPluginChange (plugin, name);
}

void Session::knobTurned (te::AutomatableParameter& param, float before)
{
    if (! knobsCanBeUndone (param.getPlugin()) || (pluginBefore_ != nullptr && pluginBefore_->plugin == param.getOwnerID())
        || std::any_of (heldKnobs_.begin(), heldKnobs_.end(), [&param] (const HeldKnob& k) { return k.plugin == param.getOwnerID() && k.id == param.paramID; }))
        return; // 더 큰 것의 한 부분: 놓거나 끝낼 때 적는다
    const auto after = param.getCurrentNormalisedValue();
    for (auto& k : turnedKnobs_)
        if (k.plugin == param.getOwnerID() && k.id == param.paramID)
        {
            k.after = after;
            return;
        }
    if (std::abs (after - before) < 1.0e-5f)
        return;
    // 한꺼번에 돌린 것(그림의 점처럼 여러 손잡이를 함께 잡은 것)은 되돌리기 한 번으로: 이번 메시지가 끝나면 모아서 적는다
    if (turnedKnobs_.empty())
        juce::MessageManager::callAsync ([this, alive = alive_] { if (*alive) recordTurnedKnobs(); });
    turnedKnobs_.push_back ({ param.getOwnerID(), param.paramID, before, after });
}

void Session::turnKnob (te::AutomatableParameter& param, float value01)
{
    const auto before = param.getCurrentNormalisedValue();
    if (knobsCanBeUndone (param.getPlugin()))
        undoManager().perform (new KnobChange (*edit_, param.getOwnerID(), param.paramID, before, value01));
    else
        param.setNormalisedParameter (value01, juce::sendNotificationSync);
}

void Session::holdKnob (te::AutomatableParameter& param)
{
    if (! knobsCanBeUndone (param.getPlugin()))
        return;
    if (pluginBefore_ != nullptr && pluginBefore_->plugin == param.getOwnerID())
        pluginBefore_.reset(); // 끌던 화면이 닫혀서 끝났다는 말이 오지 않았다
    const auto now = juce::Time::getMillisecondCounter();
    // 잡은 채로 화면이 닫히면 놓았다는 말이 오지 않는다
    if (! juce::Component::isMouseButtonDownAnywhere())
        std::erase_if (heldKnobs_, [now] (const HeldKnob& k) { return now - k.since > 2000; });
    for (auto& k : heldKnobs_)
        if (k.plugin == param.getOwnerID() && k.id == param.paramID)
        {
            ++k.hands;
            return;
        }
    heldKnobs_.push_back ({ param.getOwnerID(), param.paramID, param.getCurrentNormalisedValue(), 1, now });
}

void Session::releaseKnob (te::AutomatableParameter& param, bool written)
{
    const auto k = std::find_if (heldKnobs_.begin(), heldKnobs_.end(), [&param] (const HeldKnob& h) { return h.plugin == param.getOwnerID() && h.id == param.paramID; });
    if (k == heldKnobs_.end() || --k->hands > 0)
        return;
    const auto before = k->before;
    heldKnobs_.erase (k);
    if (! written)
        knobTurned (param, before);
}

void Session::recordTurnedKnobs()
{
    if (turnedKnobs_.empty())
        return;
    const auto knobs = std::exchange (turnedKnobs_, {});
    newTransaction ("Turn a knob");
    for (const auto& k : knobs)
        undoManager().perform (new KnobChange (*edit_, k.plugin, k.id, k.before, k.after));
}

} // namespace pd
