// 다른 프로세스에서 도는 플러그인 (Windows · PC): 꺼지면 다시 켜기, 저장하기 전에 설정 받아 오기
#include "PerfLog.h"
#include "Session.h"
#include "SessionInternal.h"
#include "../bridge/Bridge.h"

namespace pd
{

static bridge::BridgedInstance* bridgedInstanceOf (te::Plugin& p)
{
    auto* ext = dynamic_cast<te::ExternalPlugin*> (&p);
    return ext != nullptr ? dynamic_cast<bridge::BridgedInstance*> (ext->getAudioPluginInstance()) : nullptr;
}

/** 플러그인의 "처리 켜기" 값. setProcessingEnabled 는 되돌리기 기록에 남아서 (다시 켠 것이 사용자가 한 일이 되어 버린다) 바로 바꾼다. */
struct PluginProcessing : te::Plugin
{
    using te::Plugin::processing;
    static void set (te::Plugin& p, bool on) { (p.*(&PluginProcessing::processing)).setValue (on, nullptr); }
};

void Session::restartBridged (te::Plugin& plugin)
{
    auto* instance = bridgedInstanceOf (plugin);
    if (instance == nullptr)
        return;

    PD_PERF ("session.restartBridged");
    const te::Plugin::Ptr keep (&plugin);
    instance->killHost(); // 답이 없던 것도 여기서 끝난다. 이제 상태는 마지막으로 받아 둔 것이다
    plugin.flushPluginStateToValueTree();
    PluginProcessing::set (plugin, false); // 인스턴스를 지운다
    PluginProcessing::set (plugin, true);  // 저장된 상태로 새로 띄운다
}

void Session::pollBridged()
{
    if (edit_ == nullptr || recording_ || edit_->isSaveInhibited())
        return; // 녹음 · 렌더가 끝난 뒤에

    for (auto* plugin : te::getAllPlugins (*edit_, false))
    {
        auto* instance = bridgedInstanceOf (*plugin);
        if (instance == nullptr || instance->isAlive())
            continue;

        // 켜자마자 또 꺼지는 플러그인을 끝없이 다시 켜지 않게: 5분에 두 번까지
        auto& times = bridgeRestarts_[plugin->itemID];
        const auto now = juce::Time::getMillisecondCounterHiRes();
        while (! times.empty() && times.front() < now - 5.0 * 60.0 * 1000.0)
            times.erase (times.begin());
        if (times.size() > 2)
            continue;
        times.push_back (now);
        const auto again = times.size() <= 2;

        const te::Plugin::Ptr keep (plugin);
        if (onBridgedPluginEnded != nullptr)
            onBridgedPluginEnded (*plugin, again);
        else if (again)
            restartBridged (*plugin);
        return; // 하나씩: 다시 켜면 플러그인 목록이 바뀐다
    }
}

/** 15초마다(재생 중에는 1분마다) 저장한다. Windows 플러그인의 설정은 Wine 너머에서 받아 오느라 수백 ms 가 걸리므로,
    먼저 부탁해 두고 온 다음 초에 쓴다 (길어야 4초 뒤, 그때까지 안 오면 지난번에 받은 것으로). 화면은 기다리지 않는다. */
void Session::pollAutoSave (int ticks)
{
    if (! hasUnsavedChanges() || recording_)
    {
        autoSaveWaits_ = 0;
        return;
    }
    const auto sinceSave = (juce::Time::getMillisecondCounterHiRes() - lastSaveMs_) / 1000.0;
    const auto due = (! isPlaying() && ticks % 15 == 0) || (isPlaying() && sinceSave >= 60.0);
    if (due && autoSaveWaits_ == 0)
    {
        bridge::refreshStates (*edit_);
        autoSaveWaits_ = 1;
    }
    if (autoSaveWaits_ > 0 && (! bridge::statesPending (*edit_) || ++autoSaveWaits_ > 5))
    {
        autoSaveWaits_ = 0;
        autoSave();
    }
}

} // namespace pd
