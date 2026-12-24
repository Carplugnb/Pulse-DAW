#pragma once

#include "../engine/PerfLog.h"
#include "../engine/AppFolders.h"
#include "../engine/Session.h"
#include "AppSettings.h"
#include "AudioSettingsSheet.h"
#include "Components.h"
#include "MidiLearnUi.h"
#include "ControlBar.h"
#include "Haptics.h"
#include "Updater.h"
#include "Version.h"
#include "SystemInfo.h"
#include "SyncSheet.h"
#include "WhatsNew.h"
#include "../engine/DeviceTuning.h"
#include "../bridge/RuntimeSetup.h"

namespace pd
{

/** 설정 → 정보 → 업데이트: 확인 → (새 버전이면) 받기 → 설치. 단추 글자가 지금 상태를 말한다. */
class UpdateButton : public juce::TextButton, private juce::Timer
{
public:
    UpdateButton()
    {
        ui::style (*this, ui::Variant::secondary);
        setButtonText (ui::u8 ("확인"));
        onClick = [this] { step(); };
    }

    ~UpdateButton() override { stop_->store (true); }

    /** 마지막 상태 한 줄 (설정의 도움말 자리에 쓰거나 알림으로) */
    std::function<void (const juce::String&)> onMessage;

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
        juce::Thread::launch ([safe = juce::Component::SafePointer<UpdateButton> (this)]
        {
            juce::String error;
            auto info = updater::fetch (error);
            juce::MessageManager::callAsync ([safe, info, error]
            {
                if (safe == nullptr)
                    return;
                updater::markChecked();
                if (! info)
                {
                    safe->set (State::idle, ui::u8 ("다시 확인"));
                    safe->say (error);
                }
                else if (! updater::isNewer (*info))
                {
                    safe->set (State::upToDate, ui::u8 ("최신이에요"));
                    safe->say (ui::u8 ("최신 버전이에요 (") + info->version + ")");
                }
                else
                {
                    safe->info_ = *info;
                    safe->set (State::available, info->version + ui::u8 (" 받기"));
                    safe->say (ui::u8 ("새 버전 ") + info->version + ui::u8 ("이 있어요")
                               + (info->toReceive() > 0 ? " (" + juce::File::descriptionOfSizeInBytes (info->toReceive()) + ")" : juce::String()) + (info->notes.isNotEmpty() ? " · " + info->notes.upToFirstOccurrenceOf ("\n", false, false) : juce::String()));
                }
            });
        });
    }

private:
    void downloadNow()
    {
       #if ! JUCE_ANDROID
        updater::openReleasesPage();
        return;
       #endif
        set (State::downloading, ui::u8 ("받는 중…"));
        progress_->store (0.0f);
        startTimerHz (4);
        juce::Thread::launch ([safe = juce::Component::SafePointer<UpdateButton> (this), info = info_, progress = progress_, stop = stop_]
        {
            juce::String error;
            const auto ok = updater::receive (info, updater::downloadFile(), [progress] (float p) { progress->store (p); },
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
        const auto error = updater::install (updater::downloadFile());
        if (error.isNotEmpty())
        {
            set (State::ready, ui::u8 ("다시 설치"));
            say (error);
            return;
        }
        say (ui::u8 ("안드로이드 설치 창에서 '업데이트'를 눌러 주세요"));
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
        }
    }

    void set (State s, const juce::String& text) { state_ = s; setButtonText (text); }
    void say (const juce::String& text) { if (onMessage) onMessage (text); }

    State state_ = State::idle;
    updater::Info info_;
    std::shared_ptr<std::atomic<float>> progress_ = std::make_shared<std::atomic<float>> (0.0f);
    std::shared_ptr<std::atomic<bool>> stop_ = std::make_shared<std::atomic<bool>> (false);
};

/** 오픈소스 고지 페이지. */
class LicensesPage : public juce::Component, public ui::SheetContent
{
public:
    LicensesPage()
    {
        text_.setMultiLine (true);
        text_.setReadOnly (true);
        text_.setScrollbarsShown (true);
        text_.setCaretVisible (false);
        text_.setFont (theme::font (theme::type::label));
        text_.setColour (juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
        text_.setText (ui::u8 (
            "Pulse (PocketDAW) — GPL-3.0-or-later\n\n"
            "Tracktion Engine (GPLv3), JUCE (AGPLv3)\n"
            "Dexed (GPLv3), OB-Xf (GPLv3, Surge Synth Team), VitaRM — Vital 소스 기반 포크 (GPLv3, Matt Tytel)\n"
            "mda 플러그인 (MIT, Paul Kellett · M.I. Hollemans), Dragonfly 리버브 (GPLv3, Michael Willis) + freeverb3 (GPLv2+)\n"
            "Pulse Tune 음정 보정: x42 Fat1 (GPLv2+, Robin Gareus) · zita-AT1 (Fons Adriaensen)\n"
            "Neural Amp Modeler Core (MIT, Steven Atkinson) + Eigen (MPL-2.0) + nlohmann json (MIT)\n"
            "Pulse Orchestra 엔진 sfizz (BSD-2) + Abseil (Apache-2.0) · pugixml · dr_libs · stb_vorbis 등\n"
            "Airwindows 이펙트 (MIT, Chris Johnson), VST2 헤더 FST (GPLv3)\n"
            "다른 기기와 맞추기: Ableton Link (GPLv2+, Ableton AG) + asio (Boost, Christopher Kohlhoff)\n"
            "Stem Separator 모델: Spleeter 4stems (MIT, Deezer)\n"
            "드럼 소리: Naked Drums (CC BY 4.0, Wilkinson Audio, creativecommons.org/licenses/by/4.0 · 마이크를 섞고 다듬어 줄였어요), "
            "Big Rusty Drums (CC0, Karoryfer Samples), Virtuosity Drums (CC0, Versilian Studios · Karoryfer Samples), body_percussion (CC0)\n"
            "악기 소리: Salamander Grand Piano V3 (CC BY 3.0, Alexander Holm), Greg Sullivan's E-Pianos (CC BY 3.0, Greg Sullivan), "
            "MTG Solo Saxophones (CC BY 4.0, Music Technology Group UPF · kinwie), VSCO 2 CE · VCSL (CC0, Versilian Studios), "
            "Meatbass · Fashionbass · Growlybass · Swagbass · Emilyguitar · Black And Green Guitars · Aliexpress Erhu (CC0, Karoryfer Lecolds), "
            "Karoryfer x bigcat cello (CC0), jRhodes GM · GM Acoustic Guitar (CC0) · jSteelDrum (Unlicense, Jeff Learman), "
            "Spanish Classical Guitar · Ukulele · Button Accordion (CC0, FreePats project). 골라서 다듬고 이어지게 만들어 줄였어요 "
            "(creativecommons.org/licenses/by/3.0 · by/4.0)\n"
            "글꼴: Google Sans Flex, Pretendard (SIL OFL 1.1)\n\n"
            "샘플 라이브러리 (앱에 들어 있지 않고 받거나 가져와요): VSCO 2 CE (CC0, Versilian Studios), "
            "Virtual Playing Orchestra (무료, Paul Battersby · 원본 샘플 출처는 Pulse Orchestra 화면의 '고지'). "
            "쓰인 악기의 고지는 처음 불러올 때와 오디오 내보내기 화면에서도 보여 드려요.\n\n"
            "Vital은 Matt Tytel의 상표이며 VitaRM은 Vital 소스로 만든 별도 빌드예요. "
            "각 구성 요소의 라이선스 전문은 소스 저장소의 LICENSE 파일에 있어요."));
        addAndMakeVisible (text_);
    }

    int preferredHeight (int) override { return 460; }
    void setText (const juce::String& t) { text_.setText (t, false); }
    void resized() override { text_.setBounds (getLocalBounds().reduced (theme::space::l, theme::space::m)); }

private:
    juce::TextEditor text_;
};

/** 앱 설정 (톱니). 항목은 바로 반영된다. 아직 안 만든 기능의 설정은 넣지 않는다. */
class SettingsPage : public ui::FormList
{
public:
    SettingsPage (Session& s, ui::Sheet& sheet, std::function<void()> restyle)
        : session_ (s), sheet_ (sheet), restyle_ (std::move (restyle))
    {
        addSection (ui::u8 ("도움말"));
        ui::style (guides_, ui::Variant::secondary);
        guides_.onClick = [this] { if (onGuides) onGuides(); };
        addRow (ui::u8 ("따라 하기"), guides_, 100, ui::u8 ("화면의 단추를 가리키며 한 걸음씩 알려 줘요 (첫 곡 · 비트 · 녹음 · Windows 플러그인 · Splice)"));

        addSection (ui::u8 ("오디오"));
        ui::style (audio_, ui::Variant::secondary);
        audio_.onClick = [this] { sheet_.push (ui::u8 ("오디오"), std::make_unique<AudioSettingsPage> (session_)); };
        addRow (ui::u8 ("장치·버퍼·MIDI 입력"), audio_, 0, currentAudioText());

        addSection (ui::u8 ("재생"));
        metronome_.setToggleState (session_.metronomeEnabled(), juce::dontSendNotification);
        metronome_.onClick = [this] { session_.setMetronomeEnabled (metronome_.getToggleState()); };
        addRow (ui::u8 ("메트로놈"), metronome_, 60);
        countIn_.setSelected (session_.countInBars());
        countIn_.onChange = [this] (int i) { session_.setCountInBars (i); settings::setCountInBars (i); };
        addRow (ui::u8 ("카운트인"), countIn_, 220, ui::u8 ("멈춘 상태에서 녹음을 누르면 먼저 세고 시작해요"));
        punch_.setToggleState (session_.punchEnabled(), juce::dontSendNotification);
        punch_.onClick = [this]
        {
            session_.setPunchEnabled (punch_.getToggleState());
            if (onLayoutChanged)
                onLayoutChanged(); // 눈금자의 구간 색을 바로 바꾼다
        };
        addRow (ui::u8 ("펀치 녹음"), punch_, 60,
                ui::u8 ("사이클 구간에서만 녹음해요. 한 마디 앞에서 재생을 시작하고 구간 끝에서 저절로 멈춰요 (사이클 단추를 길게 눌러도 켜져요)"));
        clickVolume_.setValue (juce::roundToInt (session_.metronomeVolume() * 10.0f));
        clickVolume_.onChange = [this] (int v) { session_.setMetronomeVolume ((float) v / 10.0f); };
        merge_.setToggleState (settings::midiMerge(), juce::dontSendNotification);
        merge_.onClick = [this]
        {
            settings::setMidiMerge (merge_.getToggleState());
            session_.setMidiMergeRecording (merge_.getToggleState());
        };
        addRow (ui::u8 ("MIDI 겹쳐 녹음 = 합치기"), merge_, 60, ui::u8 ("이미 있는 리전 위에 녹음하면 새 리전 대신 그 리전에 음을 더해요"));
        addRow (ui::u8 ("메트로놈 음량"), clickVolume_, 160);
        accent_.setToggleState (session_.metronomeAccent(), juce::dontSendNotification);
        accent_.onClick = [this] { session_.setMetronomeAccent (accent_.getToggleState()); };
        addRow (ui::u8 ("첫 박 강조"), accent_, 60);
        recOnly_.setToggleState (session_.metronomeRecordingOnly(), juce::dontSendNotification);
        recOnly_.onClick = [this] { session_.setMetronomeRecordingOnly (recOnly_.getToggleState()); };
        addRow (ui::u8 ("녹음할 때만 울리기"), recOnly_, 60);
        pulse_.setToggleState (settings::metronomeHaptics(), juce::dontSendNotification);
        pulse_.onClick = [this] { settings::setMetronomeHaptics (pulse_.getToggleState()); };
        addRow (ui::u8 ("메트로놈 진동"), pulse_, 60, ui::u8 ("박마다 진동, 마디 첫 박은 세게 (이어폰 없이 박 맞추기)"));
        ui::style (signature_, ui::Variant::secondary);
        signature_.setButtonText (signatureText());
        signature_.onClick = [this] { showTimeSignatureMenu (session_, signature_, [this] { signature_.setButtonText (signatureText()); }); };
        addRow (ui::u8 ("박자표"), signature_, 80, ui::u8 ("이 프로젝트 전체"));
        ui::style (sync_, ui::Variant::secondary);
        sync_.onClick = [this] { sheet_.push (ui::u8 ("다른 기기와 맞추기"), std::make_unique<SyncPage> (session_)); };
        addRow (ui::u8 ("다른 기기와 맞추기"), sync_, 100, ui::u8 ("로직 · 라이브 · 다른 휴대폰의 앱과 빠르기와 박자를 맞춰요 (Ableton Link)"));
        const auto side = settings::thumbSide();
        thumb_.setSelected (side == "right" ? 1 : side == "off" ? 2 : 0);
        thumb_.onChange = [this] (int i)
        {
            settings::setThumbSide (i == 1 ? "right" : i == 2 ? "off" : "left");
            if (onLayoutChanged)
                onLayoutChanged();
        };
        addRow (ui::u8 ("엄지 버튼"), thumb_, 260, ui::u8 ("쥔 손 엄지로 재생·녹음 (태블릿·가로 화면)"));

        addSection (ui::u8 ("MIDI 컨트롤러"));
        ui::style (midiMap_, ui::Variant::secondary);
        midiMap_.onClick = [this]
        {
            sheet_.push (ui::u8 ("MIDI 컨트롤러 할당"), std::make_unique<MidiAssignmentsPage> (session_, [this] { sheet_.close(); }));
        };
        addRow (ui::u8 ("할당 · 배우기"), midiMap_, 0, ui::u8 ("컨트롤러의 손잡이·페이더를 볼륨·팬·악기 노브에 이어요"));

        addSection (ui::u8 ("성능"));
        autoFreeze_.setToggleState (settings::autoFreeze(), juce::dontSendNotification);
        autoFreeze_.onClick = [this] { settings::setAutoFreeze (autoFreeze_.getToggleState()); };
        addRow (ui::u8 ("자동 프리즈"), autoFreeze_, 60,
                ui::u8 ("재생을 멈추고 쉬는 동안 무거운 트랙을 오디오로 미리 렌더해 CPU를 아껴요. 트랙을 고르면 다시 녹아요"));
       #if JUCE_ANDROID
        ui::style (battery_, ui::Variant::secondary);
        battery_.setButtonText (systeminfo::batteryUnrestricted() ? ui::u8 ("풀려 있음") : ui::u8 ("풀기"));
        battery_.onClick = [] { systeminfo::requestBatteryUnrestricted(); };
        addRow (ui::u8 ("백그라운드 제한"), battery_, 110,
                ui::u8 ("다른 앱을 볼 때 녹음·내보내기·렌더가 끊기지 않게 배터리 최적화에서 빼요"));
        ui::style (appInfo_, ui::Variant::secondary);
        appInfo_.onClick = [] { systeminfo::openAppSettings(); };
        addRow (ui::u8 ("앱 정보 열기"), appInfo_, 110, ui::u8 ("삼성: 배터리 → '제한 없음'을 고르면 절전 앱 목록에서 빠져요"));
       #endif

        addSection (ui::u8 ("화면"));
        {
            const auto d = settings::density();
            density_.setSelected (d == "dense" ? 1 : d == "touch" ? 2 : 0);
        }
        density_.onChange = [this] (int i)
        {
            settings::setDensity (i == 1 ? "dense" : i == 2 ? "touch" : "auto");
            settings::applyDensity();
            if (onLayoutChanged)
                onLayoutChanged();
        };
        addRow (ui::u8 ("화면 밀도"), density_, 260, ui::u8 ("자동: 태블릿은 촘촘하게(접지 않아도 다 보이게), 폰은 손가락 크기로"));
        adapt_.setToggleState (settings::adaptToInput(), juce::dontSendNotification);
        adapt_.onClick = [this] { settings::setAdaptToInput (adapt_.getToggleState()); };
        addRow (ui::u8 ("입력 방식에 맞추기"), adapt_, 60,
                ui::u8 ("마우스만 1분 넘게 쓰면 촘촘하게, 키보드 단축키를 쓰면 퀵바를 접어요. 손가락으로 만지면 바로 돌아와요"));
        preview_.setToggleState (settings::browserPreview(), juce::dontSendNotification);
        preview_.onClick = [this] { settings::setBrowserPreview (preview_.getToggleState()); };
        addRow (ui::u8 ("브라우저 미리듣기"), preview_, 60, ui::u8 ("악기 · 프리셋을 고르면 도-미-솔-도로 짧게 들려줘요 (재생 중에는 조용히)"));
        immersive_.setToggleState (settings::immersive(), juce::dontSendNotification);
        immersive_.onClick = [this]
        {
            settings::setImmersive (immersive_.getToggleState());
            if (settings::onImmersiveChanged())
                settings::onImmersiveChanged()();
        };
        addRow (ui::u8 ("전체 화면"), immersive_, 60, ui::u8 ("상태 막대와 아래 작업 표시줄을 숨겨 작업 공간을 넓혀요. 가장자리에서 쓸면 잠깐 나와요"));
        catch_.setToggleState (settings::catchPlayhead(), juce::dontSendNotification);
        catch_.onClick = [this] { settings::setCatchPlayhead (catch_.getToggleState()); };
        addRow (ui::u8 ("재생 위치 따라가기"), catch_, 60, ui::u8 ("재생 중 재생 위치가 화면 밖으로 나가면 트랙 · 피아노 롤 · 오디오 편집기가 한 쪽 넘어가요"));
        haptic_.setToggleState (settings::haptics(), juce::dontSendNotification);
        haptic_.onClick = [this]
        {
            settings::setHaptics (haptic_.getToggleState());
            haptics::setEnabled (haptic_.getToggleState());
            haptics::click();
        };
        addRow (ui::u8 ("햅틱"), haptic_, 60, ui::u8 ("재생·녹음 단추, 칸에 맞춰 끌 때, 길게 누를 때 톡"));
       #if JUCE_ANDROID
        dynamic_.setToggleState (settings::dynamicColour(), juce::dontSendNotification);
        dynamic_.onClick = [this]
        {
            settings::setDynamicColour (dynamic_.getToggleState());
            theme::setUseDynamicColour (dynamic_.getToggleState());
            // 이 시트도 다시 만들어지므로 지금 콜백이 끝난 다음에 한다.
            if (restyle_)
                juce::MessageManager::callAsync ([fn = restyle_] { fn(); });
        };
        addRow (ui::u8 ("배경화면 색 쓰기"), dynamic_, 60, ui::u8 ("Material You: 안드로이드 12 이상"));
       #endif
       #if JUCE_ANDROID
        gpu_.setToggleState (settings::gpuRendering(), juce::dontSendNotification);
        gpu_.onClick = [this] { settings::setGpuRendering (gpu_.getToggleState()); if (onRendererChanged) onRendererChanged(); };
        addRow (ui::u8 ("빠른 화면 그리기 (GPU)"), gpu_, 60, ui::u8 ("끄면 소프트웨어로 그려요. 화면이 깨질 때만 끄세요."));
        // Windows 플러그인 런타임 (Wine · Box64, 약 300 MB): 켜 두면 Wi-Fi 에서 알아서 받아 깔고 준비해 둔다
        runtimeAuto_.setToggleState (bridge::setup::autoDownloadEnabled(), juce::dontSendNotification);
        runtimeAuto_.onClick = [this]
        {
            bridge::setup::setAutoDownloadEnabled (runtimeAuto_.getToggleState());
            if (runtimeAuto_.getToggleState())
                bridge::setup::start (false);
        };
        addRow (ui::u8 ("Windows 플러그인 미리 준비"), runtimeAuto_, 60,
                ui::u8 ("Wi-Fi 에서 런타임(약 300 MB)을 받아 깔고 Windows 를 미리 준비해 둬요. 지금: ") + bridge::setup::describe (bridge::setup::status()));
       #endif

        addSection (ui::u8 ("문제 찾기"));
        diag_.setToggleState (settings::touchDiagnostics(), juce::dontSendNotification);
        diag_.onClick = [this] { settings::setTouchDiagnostics (diag_.getToggleState()); if (onDiagnosticsChanged) onDiagnosticsChanged(); };
        addRow (ui::u8 ("터치 진단 표시"), diag_, 60, ui::u8 ("손가락이 어느 부품에 닿았는지 화면 위에 적어요"));

        addSection (ui::u8 ("정보"));
        version_.setText (juce::String ("Pulse ") + appVersion + juce::String::fromUTF8 (" · Semanti Labs"), juce::dontSendNotification);
        version_.setFont (theme::small (theme::type::label));
        version_.setColour (juce::Label::textColourId, theme::textDim);
        version_.setJustificationType (juce::Justification::centredRight);
        addRow (ui::u8 ("버전"), version_);
        {
            const auto info = tuning::deviceInfo();
            const auto chip = systeminfo::deviceAndChip();
            const auto family = systeminfo::chipFamily (chip[2]);
            device_.setText (chip[1] + (chip[2].isNotEmpty() ? juce::String (juce::String::fromUTF8 (" · ")) + chip[2] + (family.isNotEmpty() ? " (" + family + ")" : juce::String()) : juce::String())
                                 + juce::String (juce::String::fromUTF8 (" · ")) + tuning::className (info.klass) + juce::String::fromUTF8 (" · RAM ") + juce::String (info.ramMB / 1024.0, 1) + " GB"
                                 + (info.topFreqKHz > 0 ? juce::String (juce::String::fromUTF8 (" · ")) + juce::String (info.topFreqKHz / 1.0e6, 2) + " GHz" : juce::String())
                                 + juce::String (juce::String::fromUTF8 (" · ")) + juce::String (info.totalCores) + juce::String::fromUTF8 ("코어"),
                             juce::dontSendNotification);
            device_.setFont (theme::small (theme::type::label));
            device_.setColour (juce::Label::textColourId, theme::textDim);
            device_.setJustificationType (juce::Justification::centredRight);
            addRow (ui::u8 ("이 기기"), device_, 0, ui::u8 ("권장: 스냅드래곤 8 Elite급. 낮은 사양이면 버퍼를 넉넉하게 잡아요"));
        }
        ui::style (licenses_, ui::Variant::secondary);
        licenses_.onClick = [this] { sheet_.push (ui::u8 ("오픈소스 라이선스"), std::make_unique<LicensesPage>()); };
        update_.onMessage = [this] (const juce::String& m) { updateMessage_.setText (m, juce::dontSendNotification); };
        updateMessage_.setFont (theme::small (theme::type::caption));
        updateMessage_.setColour (juce::Label::textColourId, theme::textDim);
        updateMessage_.setJustificationType (juce::Justification::centredRight);
        addRow (ui::u8 ("업데이트"), update_, 150);
        addWide (updateMessage_);
        ui::style (news_, ui::Variant::secondary);
        news_.onClick = [this] { sheet_.push (ui::u8 ("새로워진 점"), std::make_unique<WhatsNewPage>()); };
        addRow (ui::u8 ("새로워진 점"), news_, 120, ui::u8 ("판마다 바뀐 것"));
        addRow (ui::u8 ("오픈소스 라이선스"), licenses_, 120);
        perf_.setButtonText (ui::u8 ("보기"));
        ui::style (perf_, ui::Variant::secondary);
        perf_.onClick = [this]
        {
            const auto text = perf::Log::get().report();
            juce::SystemClipboard::copyTextToClipboard (text);
            folders::exports().createDirectory();
            folders::exports().getChildFile ("pulse-perf.txt").replaceWithText (text);
            auto page = std::make_unique<LicensesPage>();
            page->setText (ui::u8 ("(클립보드에 복사했고 Exports/pulse-perf.txt로도 저장했어요)\n\n") + text);
            sheet_.push (ui::u8 ("성능 기록"), std::move (page));
        };
        addRow (ui::u8 ("성능 기록"), perf_, 120, ui::u8 ("느리거나 끊길 때 열어서 붙여넣어 보내 주세요"));
    }

    UpdateButton& updateButton() { return update_; }

    std::function<void()> onGuides;
    std::function<void()> onRendererChanged;
    std::function<void()> onLayoutChanged, onDiagnosticsChanged;
    juce::Button& guidesButton() { return guides_; }
    juce::Button& syncButton() { return sync_; }
    ui::Segmented& thumbControl() { return thumb_; }
    ui::Segmented& countInControl() { return countIn_; }
    ui::Stepper& clickVolumeControl() { return clickVolume_; }

    juce::TextButton& audioButton() { return audio_; }

private:
    juce::String currentAudioText() const
    {
        if (auto* d = session_.deviceManager().getCurrentAudioDevice())
        {
            const auto rate = d->getCurrentSampleRate();
            return juce::String (rate / 1000.0, 1) + " kHz  ·  " + juce::String (1000.0 * d->getCurrentBufferSizeSamples() / juce::jmax (1.0, rate), 1) + " ms";
        }
        return ui::u8 ("장치 없음");
    }

    Session& session_;
    ui::Sheet& sheet_;
    std::function<void()> restyle_;
    juce::TextButton guides_ { ui::u8 ("열기") }, audio_ { ui::u8 ("열기") }, licenses_ { ui::u8 ("보기") }, perf_, midiMap_ { ui::u8 ("열기") }, sync_ { ui::u8 ("열기") }, news_ { ui::u8 ("보기") };
    juce::String signatureText() const { return juce::String (session_.timeSigNumerator()) + "/" + juce::String (session_.timeSigDenominator()); }

    ui::Toggle metronome_, punch_, gpu_, diag_, accent_, recOnly_, pulse_, haptic_, dynamic_, autoFreeze_, adapt_, catch_, merge_, immersive_, preview_, runtimeAuto_;
    ui::Segmented countIn_ { juce::StringArray { juce::String::fromUTF8 ("없음"), juce::String::fromUTF8 ("1마디"), juce::String::fromUTF8 ("2마디") } };
    ui::Stepper clickVolume_ { 2, 10, [] (int v) { return juce::String (v * 10) + "%"; } };
    juce::TextButton signature_;
    ui::Segmented density_ { juce::StringArray { juce::String::fromUTF8 ("자동"), juce::String::fromUTF8 ("촘촘"), juce::String::fromUTF8 ("넉넉") } };
    ui::Segmented thumb_ { juce::StringArray { juce::String::fromUTF8 ("왼쪽"), juce::String::fromUTF8 ("오른쪽"), juce::String::fromUTF8 ("끄기") } };
    juce::TextButton battery_, appInfo_ { juce::String::fromUTF8 ("열기") };
    juce::Label device_, version_, updateMessage_;
    UpdateButton update_;
};

} // namespace pd
