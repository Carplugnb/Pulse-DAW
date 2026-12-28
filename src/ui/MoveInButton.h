#pragma once

#include "Components.h"
#include "AppSettings.h"
#include "../bridge/AddOn.h"
#include "../engine/MoveIn.h"

namespace pd
{

/** 옛 Pulse(공개판)에 있는 곡 · 소리를 이 앱으로 가져오는 단추 (engine/MoveIn.h). 첫 화면의 카드와 설정이 쓴다. */
class MoveInButton : public juce::TextButton, private juce::Timer
{
public:
    MoveInButton()
    {
        setButtonText (ui::u8 ("가져오기"));
        ui::style (*this, ui::Variant::primary);
        onClick = [this] { state_ == State::offered ? bring() : state_ == State::idle ? look (true) : void(); };
    }
    ~MoveInButton() override { job_->stop = true; }

    enum class State { idle, looking, offered, bringing };
    State state() const { return state_; }
    const movein::Offer& offer() const { return offer_; }

    /** 어디서 가져올지. 처음에는 같은 기기에 깔린 옛 앱 (시험에서는 폴더) */
    movein::Source source = fromOldApp();
    std::function<void (const juce::String&)> onMessage;
    /** 가져올 것이 생기거나 없어졌다 */
    std::function<void()> onChange;
    /** 곡이 늘었다 (목록을 새로 읽는다) */
    std::function<void()> onBrought;

    /** 옛 앱에 가져올 것이 있는지 뒤에서 찾아본다. thenBring: 있으면 바로 가져온다 */
    void look (bool thenBring = false)
    {
        if (state_ != State::idle && state_ != State::offered)
            return;
        state_ = State::looking;
        bridge::addon::status(); // 자바 쪽 이름은 이 스레드에서만 찾아진다: 뒤에서 부르기 전에 한 번
        juce::Thread::launch ([safe = juce::Component::SafePointer<MoveInButton> (this), from = source, root = folders::root(), thenBring]
        {
            auto offer = movein::look (from, root);
            juce::MessageManager::callAsync ([safe, offer = std::move (offer), thenBring]() mutable
            {
                if (safe != nullptr)
                    safe->found (std::move (offer), thenBring);
            });
        });
    }

    void bring()
    {
        if (state_ != State::offered)
            return;
        state_ = State::bringing;
        job_->progress = 0.0f;
        setButtonText (ui::u8 ("가져오는 중"));
        startTimerHz (5);
        juce::Thread::launch ([safe = juce::Component::SafePointer<MoveInButton> (this), from = source, root = folders::root(), offer = offer_, job = job_]
        {
            const auto result = movein::bring (from, offer, root, [job] (float p) { job->progress = p; }, [job] { return job->stop.load(); });
            juce::MessageManager::callAsync ([safe, result]
            {
                if (safe != nullptr)
                    safe->done (result);
            });
        });
    }

    /** 같은 기기에 깔린 옛 앱 (안드로이드의 닫힌 판에서만, 없으면 목록이 비어 있다) */
    static movein::Source fromOldApp()
    {
        return { [] (juce::StringArray& lines) { return bridge::addon::files (lines); },
                 [] (const juce::String& path, const juce::File& to) { return bridge::addon::copyFile (path, to); } };
    }

private:
    struct Job
    {
        std::atomic<float> progress { 0.0f };
        std::atomic<bool> stop { false };
    };

    void found (movein::Offer offer, bool thenBring)
    {
        offer_ = std::move (offer);
        state_ = offer_.items.empty() ? State::idle : State::offered;
        if (thenBring)
        {
            if (state_ == State::offered)
                bring();
            else
                say (ui::u8 ("새로 가져올 것이 없어요"));
        }
        if (onChange)
            onChange();
    }

    void done (const movein::Result& r)
    {
        stopTimer();
        offer_ = {};
        state_ = State::idle;
        setButtonText (ui::u8 ("가져오기"));
        const auto got = r.songs > 0 ? ui::u8 ("곡 ") + juce::String (r.songs) + ui::u8 ("개를 가져왔어요. 옛 앱의 것은 그대로 있어요") : r.files > 0 ? ui::u8 ("소리를 가져왔어요") : juce::String();
        say (r.error.isEmpty() ? got : got.isEmpty() ? r.error : got + ui::u8 (" · ") + r.error);
        if (onBrought)
            onBrought();
        if (onChange)
            onChange();
    }

    void timerCallback() override { setButtonText (juce::String (juce::roundToInt (job_->progress.load() * 100.0f)) + "%"); }
    void say (const juce::String& text) { if (onMessage && text.isNotEmpty()) onMessage (text); }

    State state_ = State::idle;
    movein::Offer offer_;
    std::shared_ptr<Job> job_ = std::make_shared<Job>();
};

} // namespace pd
