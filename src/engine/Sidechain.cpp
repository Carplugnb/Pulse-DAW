#include "Session.h"
#include "../plugins/BuiltIns.h"
#include "../plugins/OwnProcessor.h"

namespace pd
{

// 사이드체인: 다른 트랙의 소리로 이 플러그인(컴프레서 등)을 움직인다.
// 킥이 칠 때 베이스·패드가 눌리는 "펌핑" 이 대표적. 엔진의 사이드체인 배선을 쓴다.

/** 우리 이펙트(EQ · 컴프 · Shape)는 '다른 트랙에 맞춰' 가 켜져 있을 때 받은 소리를 듣는다 */
static void listen (Session& session, te::Plugin& p, bool on)
{
    if (auto* own = innerOf<own::Processor> (&p))
        if (const auto i = own->indexOf ("key"); i >= 0)
            for (auto* param : p.getAutomatableParameters())
                if (param->getParameterName() == juce::String::fromUTF8 (own->knobs()[(size_t) i].name) && (param->getCurrentNormalisedValue() > 0.5f) != on)
                    session.turnKnob (*param, on ? 1.0f : 0.0f); // 되돌리면 함께 돌아온다
}

bool Session::canSidechain (te::Plugin& p) const { return p.canSidechain(); }

te::AudioTrack* Session::sidechainSource (te::Plugin& p) const
{
    const auto id = p.getSidechainSourceID();
    return id.isValid() ? dynamic_cast<te::AudioTrack*> (te::findTrackForID (*edit_, id)) : nullptr;
}

void Session::setSidechainSource (te::Plugin& p, te::AudioTrack* source)
{
    if (! p.canSidechain() || source == p.getOwnerTrack() || source == sidechainSource (p))
        return;
    newTransaction ("Sidechain");
    if (source == nullptr)
    {
        p.setSidechainSourceID ({});
        if (auto* comp = dynamic_cast<te::CompressorPlugin*> (&p))
            comp->useSidechainTrigger = false;
        listen (*this, p, false);
    }
    else
    {
        p.setSidechainSourceID (source->itemID);
        if (p.getNumWires() == 0)
            p.guessSidechainRouting();
        if (auto* comp = dynamic_cast<te::CompressorPlugin*> (&p))
            comp->useSidechainTrigger = true;
        listen (*this, p, true);
    }
    notifySelection();
}

} // namespace pd
