#include "LifetimeTest.h"
#include "TestUtils.h"
#include "../engine/ParamRef.h"
#include "../engine/Session.h"
#include "../plugins/BuiltIns.h"

namespace pd
{

void selfTestParamLifetime (test::Checker& check)
{
    const auto folder = test::freshFolder ("lifetime");
    {
        Session session (folder, false);
        session.newProject (Session::ProjectTemplate::empty);
        auto* track = session.addBuiltInTrack ("sounds");
        auto* effect = track != nullptr ? session.addEffectPlugin (*track, describe (*findBuiltIn ("pulse-comp"))) : nullptr;
        if (check (effect != nullptr && effect->getNumAutomatableParameters() > 0, "(an effect with parameters)"))
        {
            const auto gone = te::makeSafeRef (*effect);
            ParamRef held (effect->getAutomatableParameter (0).get());
            const auto name = held->getParameterName();
            session.removePlugin (*effect);
            session.undoManager().clearUndoHistory(); // 되돌리기 기록도 놓게
            test::pumpMessages (2500);                // 엔진은 1초마다 아무도 붙잡지 않은 플러그인을 치운다
            check (gone != nullptr && held->getParameterName() == name && held->getPlugin() == gone.get(), "a knob keeps the effect it belongs to, even after the effect is removed (" + name + ")");
            held = nullptr;
            test::pumpMessages (2500);
            check (gone == nullptr, "and the effect goes away once the knob lets go");
        }
    }
    folder.deleteRecursively();
}

} // namespace pd
