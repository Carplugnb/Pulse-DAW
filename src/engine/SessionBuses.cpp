// 버스와 센드 (리버브 · 딜레이 · 자유 버스)
#include "PerfLog.h"
#include "Session.h"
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

struct BusSpec { const char* key; const char* name; const char* plugin; const char* wetParam; float wetValue; juce::uint32 colour; };
static const BusSpec& busSpec (Session::Bus b)
{
    // 울림 · 메아리만 낸다 (섞기 100%)
    static const BusSpec specs[] = { { "reverb", "Reverb", "pulse-reverb", "섞기", 1.0f, 0xff8fa3b8 },
                                     { "delay", "Delay", "pulse-delay", "섞기", 1.0f, 0xffb89f8f } };
    return specs[(int) b];
}

static juce::String busKey (Session::Bus b)
{
    const auto n = (int) b;
    return n < Session::numBuses ? juce::String (busSpec (b).key) : "bus" + juce::String (n);
}

te::AudioTrack* Session::bus (Bus which) const
{
    const auto key = busKey (which);
    for (auto* t : te::getAudioTracks (*edit_))
        if (t->state[busId].toString() == key)
            return t;
    return nullptr;
}

std::optional<Session::Bus> Session::busOfTrack (te::AudioTrack& t) const
{
    if (! t.state.hasProperty (busId))
        return std::nullopt;
    const auto key = t.state[busId].toString();
    for (int n = 0; n < maxBuses; ++n)
        if (key == busKey ((Bus) n))
            return (Bus) n;
    return std::nullopt;
}

std::vector<std::pair<Session::Bus, te::AudioTrack*>> Session::busTracks() const
{
    // 트랙을 한 번만 훑는다 (전에는 버스 번호마다 다시 훑었고, 믹서가 1초에 30번 물었다)
    std::vector<std::pair<Bus, te::AudioTrack*>> out;
    for (auto* t : te::getAudioTracks (*edit_))
        if (const auto which = busOfTrack (*t))
            out.push_back ({ *which, t });
    std::stable_sort (out.begin(), out.end(), [] (const auto& a, const auto& b) { return (int) a.first < (int) b.first; });
    return out;
}

std::vector<Session::Bus> Session::buses() const
{
    std::vector<Bus> out;
    for (const auto& [which, track] : busTracks())
        if (out.empty() || out.back() != which)
            out.push_back (which);
    return out;
}

juce::String Session::busName (Bus which) const
{
    if (auto* t = bus (which))
        return t->getName();
    return (int) which < numBuses ? juce::String (busSpec (which).name) : "Bus " + juce::String ((int) which + 1);
}

void Session::setBusName (Bus which, const juce::String& name)
{
    if (auto* t = bus (which); t != nullptr && name.trim().isNotEmpty() && name.trim() != t->getName())
    {
        newTransaction ("Rename bus");
        t->setName (name.trim());
    }
}

std::optional<Session::Bus> Session::createBus (const juce::String& name)
{
    for (int n = numBuses; n < maxBuses; ++n)
    {
        if (bus ((Bus) n) != nullptr)
            continue;
        newTransaction ("New bus");
        if (ensureBus ((Bus) n) == nullptr)
            return std::nullopt;
        if (name.trim().isNotEmpty())
            bus ((Bus) n)->setName (name.trim());
        notifySelection();
        return (Bus) n;
    }
    return std::nullopt;
}

void Session::deleteBus (Bus which)
{
    auto* track = bus (which);
    if (track == nullptr)
        return;
    newTransaction ("Delete bus");
    for (auto* t : te::getAudioTracks (*edit_))
        if (auto* send = busSendPlugin (*t, which))
            send->deleteFromParent();
    edit_->deleteTrack (track);
    notifySelection();
}

te::Plugin* Session::busPlugin (Bus which) const
{
    if (auto* track = bus (which))
        for (auto* p : track->pluginList.getPlugins())
            if (dynamic_cast<te::ExternalPlugin*> (p) != nullptr)
                return p;
    return nullptr;
}

te::AudioTrack* Session::ensureBus (Bus which)
{
    if (auto* existing = bus (which))
        return existing;

    const auto user = (int) which >= numBuses;
    const auto& spec = busSpec (user ? Bus::reverb : which);
    auto track = edit_->insertNewAudioTrack (te::TrackInsertPoint (nullptr, te::getAudioTracks (*edit_).getLast()), nullptr);
    if (track == nullptr)
        return nullptr;

    track->state.setProperty (busId, busKey (which), nullptr);
    track->setName (user ? "Bus " + juce::String ((int) which + 1) : juce::String (spec.name));
    track->setColour (user ? juce::Colour (0xff8fb8a3) : juce::Colour (spec.colour)); // 버스는 차분한 색 (트랙 색 팔레트와 구분)
    track->setSoloIsolate (true); // 다른 트랙을 솔로해도 버스는 같이 들린다

    if (auto ret = edit_->getPluginCache().createNewPlugin (te::AuxReturnPlugin::xmlTypeName, {}))
    {
        if (auto* r = dynamic_cast<te::AuxReturnPlugin*> (ret.get()))
            r->busNumber = (int) which;
        track->pluginList.insertPlugin (ret, 0, nullptr);
    }

    // 효과음만 내게 한다 (원음은 각 트랙에서 이미 나간다). 자유 버스는 비워 둔다 (사람이 이펙트를 넣는다)
    if (auto* info = user ? nullptr : findBuiltIn (spec.plugin))
        if (auto effect = createExternal (describe (*info)))
        {
            track->pluginList.insertPlugin (effect, 1, nullptr);
            if (auto* ext = dynamic_cast<te::ExternalPlugin*> (effect.get()))
                if (auto* instance = ext->getAudioPluginInstance())
                    for (auto* param : instance->getParameters())
                        if (param->getName (64) == spec.wetParam)
                            param->setValueNotifyingHost (spec.wetValue);
        }
    return track.get();
}

te::AuxSendPlugin* Session::busSendPlugin (te::AudioTrack& t, Bus which) const
{
    for (auto* p : t.pluginList.getPlugins())
        if (auto* send = dynamic_cast<te::AuxSendPlugin*> (p); send != nullptr && send->getBusNumber() == (int) which)
            return send;
    return nullptr;
}

std::vector<std::pair<Session::Bus, te::AudioTrack*>> Session::usedBuses() const
{
    auto all = busTracks();
    const auto senders = tracks();
    std::erase_if (all, [&] (const auto& b)
    {
        return std::none_of (senders.begin(), senders.end(), [this, to = b.first] (te::AudioTrack* t) { return ! t->isMuted (true) && sendsTo (*t, to); });
    });
    return all;
}

bool Session::sendsTo (te::AudioTrack& t, Bus which) const
{
    auto* send = busSendPlugin (t, which);
    return send != nullptr && send->isEnabled() && (busSend (t, which) > 0.0f || send->gain->isAutomationActive());
}

float Session::busSend (te::AudioTrack& t, Bus which) const
{
    if (auto* send = busSendPlugin (t, which))
    {
        const auto db = send->getGainDb();
        return db <= -60.0f ? 0.0f : juce::jlimit (0.0f, 1.0f, juce::Decibels::decibelsToGain (db));
    }
    return 0.0f;
}

void Session::setBusSend (te::AudioTrack& t, Bus which, float amount01, bool startTransaction)
{
    if (busOfTrack (t) || (int) which < 0 || (int) which >= maxBuses)
        return; // 버스에서 버스로는 보내지 않는다 (되먹임)
    const auto amount = juce::jlimit (0.0f, 1.0f, amount01);
    auto* send = busSendPlugin (t, which);
    if (send == nullptr && amount <= 0.001f)
        return; // 안 보내던 트랙을 0으로: 할 일 없음

    if (startTransaction && ! isWritingAutomation (send != nullptr ? send->gain.get() : nullptr))
        newTransaction ("Send");

    if (send == nullptr)
    {
        if (ensureBus (which) == nullptr)
            return;
        auto created = edit_->getPluginCache().createNewPlugin (te::AuxSendPlugin::xmlTypeName, {});
        send = dynamic_cast<te::AuxSendPlugin*> (created.get());
        if (send == nullptr)
            return;
        send->busNumber = (int) which;

        // 페이더 뒤에 둔다 (페이더를 내리면 보내는 양도 같이 줄고, 트랙을 얼려도 센드는 살아 있다)
        const auto plugins = t.pluginList.getPlugins();
        int index = plugins.size();
        for (int i = 0; i < plugins.size(); ++i)
            if (dynamic_cast<te::VolumeAndPanPlugin*> (plugins[i].get()) != nullptr)
                index = i + 1;
        t.pluginList.insertPlugin (created, index, nullptr);
    }

    send->setGainDb (amount <= 0.001f ? -100.0f : juce::Decibels::gainToDecibels (amount));
    edit_->markAsChanged();
}

float Session::busReturnDb (Bus which) const
{
    if (auto* track = bus (which))
        if (auto* vp = track->getVolumePlugin())
            return vp->getVolumeDb();
    return 0.0f;
}

void Session::setBusReturnDb (Bus which, float db, bool startTransaction)
{
    if (auto* track = bus (which))
        if (auto* vp = track->getVolumePlugin())
        {
            if (startTransaction)
                newTransaction ("Bus return");
            vp->setVolumeDb (juce::jlimit (-60.0f, 6.0f, db));
            edit_->markAsChanged();
        }
}

// 리버브는 이름으로도 (먼저 만든 API)
te::AudioTrack* Session::reverbBus() const { return bus (Bus::reverb); }
te::Plugin* Session::reverbBusPlugin() const { return busPlugin (Bus::reverb); }
float Session::reverbSend (te::AudioTrack& t) const { return busSend (t, Bus::reverb); }
void Session::setReverbSend (te::AudioTrack& t, float amount01, bool startTransaction) { setBusSend (t, Bus::reverb, amount01, startTransaction); }
float Session::reverbReturnDb() const { return busReturnDb (Bus::reverb); }
void Session::setReverbReturnDb (float db, bool startTransaction) { setBusReturnDb (Bus::reverb, db, startTransaction); }

//==============================================================================
// 오토메이션 실시간 쓰기
te::AutomatableParameter* Session::busSendParam (te::AudioTrack& t, Bus which) const
{
    if (auto* send = busSendPlugin (t, which))
        return send->gain.get();
    return nullptr;
}

} // namespace pd
