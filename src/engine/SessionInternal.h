#pragma once
// Session*.cpp 여러 파일이 같이 쓰는 작은 도우미 (이 폴더의 Session 구현 파일에서만 부른다).
#include "Session.h"
#include "InputMonitor.h"
#include "Metronome.h"

namespace pd
{

/** 이미 있는 이름이면 뒤에 번호를 붙인다 ("피아노" → "피아노 2") */
inline juce::String uniqueName (const juce::String& base, const juce::StringArray& taken)
{
    if (! taken.contains (base))
        return base;
    for (int i = 2;; ++i)
        if (! taken.contains (base + " " + juce::String (i)))
            return base + " " + juce::String (i);
}

/** 플러그인의 지금 상태를 곡의 트리에 적는다 (되돌리기 기록에는 남기지 않는다) */
void flushQuietly (te::Plugin&);

//==============================================================================
inline const juce::Identifier busId { "pdBus" };

inline bool isChannelPlugin (te::Plugin* p)
{
    // 얼리기 지점(FreezePointPlugin)도 사용자에게 보이는 이펙트가 아니다
    return dynamic_cast<te::VolumeAndPanPlugin*> (p) != nullptr || dynamic_cast<te::LevelMeterPlugin*> (p) != nullptr
        || dynamic_cast<te::FreezePointPlugin*> (p) != nullptr || dynamic_cast<MetronomePlugin*> (p) != nullptr
        || dynamic_cast<te::AuxSendPlugin*> (p) != nullptr || dynamic_cast<te::AuxReturnPlugin*> (p) != nullptr // 센드·리턴은 믹서가 다룬다
        || dynamic_cast<InputMonitorPlugin*> (p) != nullptr; // 입력 모니터는 트랙 헤더의 단추로 켜고 끈다
}

//==============================================================================
// 입력 모니터링
inline juce::Array<te::Plugin*> monitorPluginsIn (te::Edit& edit)
{
    juce::Array<te::Plugin*> found;
    for (auto* t : te::getAudioTracks (edit))
        for (auto* p : t->pluginList.getPlugins())
            if (dynamic_cast<InputMonitorPlugin*> (p) != nullptr)
                found.add (p);
    return found;
}

// 아래 둘은 Session 이 지워질 때 모양을 알아야 해서 여기 둔다
struct Session::FreezeJob
{
    te::EditItemID trackId;
    bool automatic = false;
    int attempt = 0;
    juce::int64 fingerprint = 0;
    juce::File output;
    std::unique_ptr<te::Edit> renderEdit;
    std::shared_ptr<te::EditRenderer::Handle> handle;
    std::atomic<bool> finished { false }, ok { false };
    juce::String error;
    juce::CriticalSection lock;
};

/** 플러그인 하나의 모든 파라미터에 귀를 대고, 그 플러그인 화면에서 손잡이를 잡고 놓는 것을 Session 에 알린다. */
struct Session::GestureWatch : te::AutomatableParameter::Listener
{
    GestureWatch (Session& s, te::Plugin& p) : session (s), plugin (&p)
    {
        for (auto* param : p.getAutomatableParameters())
            if (param != nullptr)
            {
                params.add (param);
                param->addListener (this);
            }
    }
    ~GestureWatch() override
    {
        for (auto* param : params)
            param->removeListener (this);
    }
    void curveHasChanged (te::AutomatableParameter&) override {}
    void parameterChangeGestureBegin (te::AutomatableParameter& p) override { session.beginParamGesture (&p); }
    void parameterChangeGestureEnd (te::AutomatableParameter& p) override { session.endParamGesture (&p); }

    Session& session;
    te::Plugin::Ptr plugin;
    juce::ReferenceCountedArray<te::AutomatableParameter> params;
    int users = 1;
};

} // namespace pd
