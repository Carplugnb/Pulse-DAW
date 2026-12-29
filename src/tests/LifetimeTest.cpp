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

namespace
{
    /** 뒤에서 하는 일 (엔진이 박자에 맞춘 사본을 만들 때와 같은 길). hold 를 놓을 때까지 끝나지 않는다 */
    struct Work : te::RenderManager::Job
    {
        struct Counts
        {
            std::atomic<int> alive { 0 }, ran { 0 };
            std::atomic<bool> hold { true };
        };
        Work (te::Engine& e, const juce::File& f, Counts& n) : Job (e, te::AudioFile (e, f)), counts (n) { ++counts.alive; }
        ~Work() override { --counts.alive; }
        bool setUpRender() override { ++counts.ran; return true; }
        bool renderNextBlock() override
        {
            while (counts.hold) // 느린 휴대폰의 무거운 한 토막
                juce::Thread::sleep (2);
            return true;
        }
        bool completeRender() override { return false; }
        Counts& counts;
    };
}

void selfTestWaitingJobs (test::Checker& check)
{
    const auto folder = test::freshFolder ("jobs");
    Work::Counts counts;
    {
        Session session (folder, false);
        session.newProject (Session::ProjectTemplate::empty);
        auto& engine = session.engine();
        auto& pool = engine.getBackgroundJobs().getPool();
        const auto threads = pool.getNumThreads();
        const auto waitFor = [] (const std::function<bool()>& done)
        {
            for (int i = 0; i < 500 && ! done(); ++i)
                test::pumpMessages (10);
            return done();
        };
        using Jobs = juce::ReferenceCountedArray<te::RenderManager::Job>;
        const auto start = [&] (Jobs& to, int n)
        {
            for (int i = 0; i < n; ++i)
                to.add (new Work (engine, folder.getChildFile (juce::Uuid().toString() + ".wav"), counts));
        };
        Jobs busy, waiting;
        start (busy, threads);
        check (waitFor ([&] { return counts.ran == threads; }), "(every background thread is busy: " + juce::String (threads) + ")");
        start (waiting, 6);
        check (waitFor ([&] { return pool.getNumJobs() == threads + 6; }), "(and six more jobs wait for their turn)");

        waiting.clear(); // 리전을 지우거나 템포를 또 바꾸면 차례를 기다리던 일이 필요 없어진다
        test::pumpMessages (300);
        check (counts.alive >= pool.getNumJobs(), "a job that is called off while it waits is not deleted under the queue ("
                                                      + juce::String (counts.alive.load()) + " alive, " + juce::String (pool.getNumJobs()) + " in the queue)");
        counts.hold = false;
        busy.clear();
        check (waitFor ([&] { return counts.alive == 0 && pool.getNumJobs() == 0; }), "it goes away once the queue has let go of it");
        check (counts.ran == threads, "without ever starting");
    }
    folder.deleteRecursively();
}

} // namespace pd
