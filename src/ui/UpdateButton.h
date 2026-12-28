#pragma once

#include "Components.h"
#include "Updater.h"
#include "Version.h"

namespace pd
{

/** 새 판을 확인하고 받아 설치하는 단추. 글자가 지금 상태를 말한다.
    - 설정 → 정보 → 업데이트: 이 앱의 새 판 (누를 때마다 한 걸음: 확인 → 받기 → 설치)
    - 함께 쓰는 다른 앱 (updater::other): 새 Pulse 를 옛 Pulse 에서, Windows 플러그인을 돌려 줄 옛 Pulse 를 새 Pulse 에서 받는다.
      이때는 한 번 누르면 설치 창까지 이어 간다. */
class UpdateButton : public juce::TextButton, private juce::Timer
{
public:
    explicit UpdateButton (const updater::Channel& channel = updater::mine) : channel_ (channel)
    {
        ui::style (*this, isOther() ? ui::Variant::primary : ui::Variant::secondary);
        setButtonText (isOther() ? ui::u8 ("받기") : ui::u8 ("확인"));
        onClick = [this] { step(); };
    }

    ~UpdateButton() override { stop_->store (true); }

    /** 마지막 상태 한 줄 (설정의 도움말 자리에 쓰거나 알림으로) */
    std::function<void (const juce::String&)> onMessage;
    /** 다른 앱을 다 깔았을 때 */
    std::function<void()> onInstalled;

    enum class State { idle, checking, upToDate, available, downloading, ready, installing };
    State state() const { return state_; }

    void step()
    {
        switch (state_)
        {
            case State::idle: case State::upToDate: check(); break;
            case State::available:                  downloadNow(); break;
            case State::ready:                      installNow(); break;
            case State::checking: case State::downloading: case State::installing: break;
        }
    }

    void check()
    {
        set (State::checking, ui::u8 ("확인 중…"));
        juce::Thread::launch ([safe = juce::Component::SafePointer<UpdateButton> (this), channel = &channel_]
        {
            juce::String error;
            auto info = updater::fetch (error, *channel);
            juce::MessageManager::callAsync ([safe, info, error]
            {
                if (safe == nullptr)
                    return;
                if (! safe->isOther())
                    updater::markChecked();
                if (! info)
                {
                    safe->set (State::idle, ui::u8 ("다시 확인"));
                    safe->say (error);
                }
                else if (! safe->isOther() && ! updater::isNewer (*info))
                {
                    safe->set (State::upToDate, ui::u8 ("최신이에요"));
                    safe->say (ui::u8 ("최신 버전이에요 (") + info->version + ")");
                }
                else
                {
                    safe->info_ = *info;
                    safe->set (State::available, info->version + ui::u8 (" 받기"));
                    if (safe->isOther())
                        safe->downloadNow();
                    else
                        safe->say (ui::u8 ("새 버전 ") + info->version + ui::u8 ("이 있어요")
                                   + (info->toReceive() > 0 ? " (" + juce::File::descriptionOfSizeInBytes (info->toReceive()) + ")" : juce::String()) + (info->notes.isNotEmpty() ? " · " + info->notes.upToFirstOccurrenceOf ("\n", false, false) : juce::String()));
                }
            });
        });
    }

private:
    bool isOther() const { return &channel_ != &updater::mine; }

    void downloadNow()
    {
       #if ! JUCE_ANDROID
        updater::openReleasesPage (channel_);
        return;
       #endif
        set (State::downloading, ui::u8 ("받는 중…"));
        if (isOther())
            say (ui::u8 ("받고 있어요 (") + juce::File::descriptionOfSizeInBytes (info_.toReceive()) + ui::u8 (")"));
        progress_->store (0.0f);
        startTimerHz (4);
        juce::Thread::launch ([safe = juce::Component::SafePointer<UpdateButton> (this), info = info_, progress = progress_, stop = stop_, channel = &channel_]
        {
            juce::String error;
            const auto ok = updater::receive (info, updater::downloadFile (*channel), [progress] (float p) { progress->store (p); },
                                               [stop] { return stop->load(); }, error);
            juce::MessageManager::callAsync ([safe, ok, error]
            {
                if (safe == nullptr)
                    return;
                safe->stopTimer();
                if (! ok)
                {
                    safe->set (State::available, safe->info_.version + ui::u8 (" 다시 받기"));
                    safe->say (error);
                    return;
                }
                safe->set (State::ready, ui::u8 ("설치"));
                safe->installNow();
            });
        });
    }

    void installNow()
    {
        if (! updater::installAllowed())
        {
            // 안드로이드 8+: 이 앱이 설치를 요청하도록 한 번 허용해야 한다
            say (ui::u8 ("설정에서 'Pulse 앱 설치 허용'을 켠 뒤 다시 '설치'를 눌러 주세요"));
            updater::openInstallPermissionSettings();
            set (State::ready, ui::u8 ("설치"));
            return;
        }
        set (State::installing, ui::u8 ("설치 중…"));
        const auto error = updater::install (updater::downloadFile (channel_), channel_);
        if (error.isNotEmpty())
        {
            set (State::ready, ui::u8 ("다시 설치"));
            say (error);
            return;
        }
        say (ui::u8 (isOther() ? "안드로이드 설치 창에서 '설치'를 눌러 주세요" : "안드로이드 설치 창에서 '업데이트'를 눌러 주세요"));
        startTimerHz (2); // 결과(거절·실패)를 본다
    }

    void timerCallback() override
    {
        if (state_ == State::downloading)
        {
            setButtonText (ui::u8 ("받는 중 ") + juce::String (juce::roundToInt (progress_->load() * 100.0f)) + "%");
            return;
        }
        if (state_ == State::installing)
        {
            const auto s = updater::lastInstallStatus();
            if (s.startsWith ("error"))
            {
                stopTimer();
                set (State::ready, ui::u8 ("다시 설치"));
                say (ui::u8 ("설치하지 못했어요: ") + s);
            }
            else if (s == "ok" && isOther()) // 이 앱을 바꿨으면 앱이 새로 켜지므로 여기 오지 않는다
            {
                stopTimer();
                updater::downloadFile (channel_).deleteFile();
                set (State::upToDate, ui::u8 ("깔았어요"));
                if (onInstalled)
                    onInstalled();
            }
        }
    }

    void set (State s, const juce::String& text) { state_ = s; setButtonText (text); }
    void say (const juce::String& text) { if (onMessage) onMessage (text); }

    const updater::Channel& channel_;
    State state_ = State::idle;
    updater::Info info_;
    std::shared_ptr<std::atomic<float>> progress_ = std::make_shared<std::atomic<float>> (0.0f);
    std::shared_ptr<std::atomic<bool>> stop_ = std::make_shared<std::atomic<bool>> (false);
};

} // namespace pd
