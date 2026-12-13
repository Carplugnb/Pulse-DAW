#include "Session.h"

namespace pd
{

// 사이드체인 (Logic 의 Side Chain): 다른 트랙의 소리로 이 플러그인(컴프레서 등)을 움직인다.
// 킥이 칠 때 베이스·패드가 눌리는 "펌핑" 이 대표적. 엔진의 사이드체인 배선을 쓴다.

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
    }
    else
    {
        p.setSidechainSourceID (source->itemID);
        if (p.getNumWires() == 0)
            p.guessSidechainRouting();
        if (auto* comp = dynamic_cast<te::CompressorPlugin*> (&p))
            comp->useSidechainTrigger = true;
    }
    for (auto* l : listeners_.getListeners()) l->selectionChanged();
}

} // namespace pd
