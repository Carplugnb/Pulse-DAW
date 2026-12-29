#pragma once

#include "Licences.h"
#include "../engine/PerfLog.h"
#include "../engine/AppFolders.h"
#include "../engine/Session.h"
#include "AppSettings.h"
#include "AudioSettingsSheet.h"
#include "Components.h"
#include "MidiLearnUi.h"
#include "ControlBar.h"
#include "Haptics.h"
#include "UpdateButton.h"
#include "MoveInButton.h"
#include "Version.h"
#include "../Edition.h"
#include "SystemInfo.h"
#include "SyncSheet.h"
#include "WhatsNew.h"
#include "../engine/DeviceTuning.h"
#include "../bridge/RuntimeSetup.h"
#include "../bridge/HostSide.h"

namespace pd
{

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
        addRow (ui::u8 ("따라 하기"), guides_, 100, ui::u8 (edition::windowsHere ? "화면의 단추를 가리키며 한 걸음씩 알려 줘요 (첫 곡 · 비트 · 녹음 · Windows 플러그인 · Splice)" : "화면의 단추를 가리키며 한 걸음씩 알려 줘요 (첫 곡 · 비트 · 녹음 · Splice)"));

        addSection ("AI");
        ui::style (ai_, ui::Variant::secondary);
        ai_.onClick = [this] { if (onAi) onAi(); };
        addRow (ui::u8 ("AI 와 만들기"), ai_, 100, ui::u8 ("ChatGPT · Gemini · Claude 에게 말로 부탁해서 열어 둔 곡을 함께 만들어요"));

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
        if (edition::link)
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
        turn_.setSelected (settings::turn() == "wide" ? 1 : settings::turn() == "tall" ? 2 : 0);
        turn_.onChange = [] (int i)
        {
            settings::setTurn (i == 1 ? "wide" : i == 2 ? "tall" : "auto");
            settings::applyTurn();
        };
        addRow (ui::u8 ("화면 방향"), turn_, 260, ui::u8 ("자동: 기기를 돌리는 대로. 기기의 자동 회전이 꺼져 있으면 기기가 정한 방향으로 떠요"));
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
        if (edition::windowsHere)
            addRow (ui::u8 ("Windows 플러그인 미리 준비"), runtimeAuto_, 60,
                    ui::u8 ("Wi-Fi 에서 런타임(약 300 MB)을 받아 깔고 Windows 를 미리 준비해 둬요. 지금: ") + bridge::setup::describe (bridge::setup::status()));
       #endif

        // 이 앱의 Windows 플러그인을 쓰겠다고 물어 온 다른 앱 (HostService). 허락은 여기서만 한다
        if (const auto askers = edition::windowsHere ? bridge::hostside::askers() : juce::Array<bridge::hostside::Asker>(); ! askers.isEmpty())
        {
            addSection (ui::u8 ("Windows 플러그인을 쓰는 다른 앱"));
            for (const auto& a : askers)
            {
                auto* on = askers_.add (new ui::Toggle());
                on->setToggleState (a.allowed, juce::dontSendNotification);
                on->onClick = [on, a] { bridge::hostside::setAllowed (a.package, a.signature, on->getToggleState()); };
                addRow (a.package, *on, 60, ui::u8 ("켜면 그 앱에서도 여기 깔린 플러그인을 쓸 수 있어요"));
            }
        }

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
        if (! edition::gplParts) // 재생 엔진을 만든 곳의 조건: 정보 화면에 적는다 (docs/EDITIONS.md)
        {
            engine_.setText ("Powered by Tracktion Engine", juce::dontSendNotification);
            engine_.setFont (theme::small (theme::type::label));
            engine_.setColour (juce::Label::textColourId, theme::textDim);
            engine_.setJustificationType (juce::Justification::centredRight);
            addRow (ui::u8 ("재생 엔진"), engine_);
        }
        ui::style (licenses_, ui::Variant::secondary);
        licenses_.onClick = [this] { sheet_.push (ui::u8 ("오픈소스 라이선스"), std::make_unique<LicensesPage> (sheet_)); };
        update_.onMessage = [this] (const juce::String& m) { updateMessage_.setText (m, juce::dontSendNotification); };
        updateMessage_.setFont (theme::small (theme::type::caption));
        updateMessage_.setColour (juce::Label::textColourId, theme::textDim);
        updateMessage_.setJustificationType (juce::Justification::centredRight);
        if (edition::selfUpdate) // 스토어에서 받은 앱은 스토어가 새로 한다
        {
            addRow (ui::u8 ("업데이트"), update_, 150);
            addWide (updateMessage_);
        }
        // 닫힌 판: 옛 앱(공개판)이 깔려 있으면 거기 있는 곡을 언제든 가져온다
        if (! edition::gplParts && bridge::addon::status().stage != bridge::addon::Stage::missing)
        {
            ui::style (moveIn_, ui::Variant::secondary);
            moveIn_.onMessage = [this] (const juce::String& m) { updateMessage_.setText (m, juce::dontSendNotification); };
            addRow (ui::u8 ("옛 Pulse 의 곡"), moveIn_, 120, ui::u8 ("새로 만들었거나 바뀐 것만 가져와요"));
        }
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
            sheet_.push (ui::u8 ("성능 기록"), std::make_unique<TextPage> (ui::u8 ("(클립보드에 복사했고 Exports/pulse-perf.txt로도 저장했어요)\n\n") + text));
        };
        addRow (ui::u8 ("성능 기록"), perf_, 120, ui::u8 ("느리거나 끊길 때 열어서 붙여넣어 보내 주세요"));
    }

    UpdateButton& updateButton() { return update_; }

    std::function<void()> onGuides, onAi;
    std::function<void()> onRendererChanged;
    std::function<void()> onLayoutChanged, onDiagnosticsChanged;
    juce::Button& guidesButton() { return guides_; }
    juce::Button& syncButton() { return sync_; }
    juce::Button& aiButton() { return ai_; }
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
    juce::TextButton guides_ { ui::u8 ("열기") }, audio_ { ui::u8 ("열기") }, licenses_ { ui::u8 ("보기") }, perf_, midiMap_ { ui::u8 ("열기") }, sync_ { ui::u8 ("열기") }, ai_ { ui::u8 ("열기") }, news_ { ui::u8 ("보기") };
    juce::String signatureText() const { return juce::String (session_.timeSigNumerator()) + "/" + juce::String (session_.timeSigDenominator()); }

    ui::Toggle metronome_, punch_, gpu_, diag_, accent_, recOnly_, pulse_, haptic_, dynamic_, autoFreeze_, adapt_, catch_, merge_, immersive_, preview_, runtimeAuto_;
    juce::OwnedArray<ui::Toggle> askers_;
    ui::Segmented countIn_ { juce::StringArray { juce::String::fromUTF8 ("없음"), juce::String::fromUTF8 ("1마디"), juce::String::fromUTF8 ("2마디") } };
    ui::Stepper clickVolume_ { 2, 10, [] (int v) { return juce::String (v * 10) + "%"; } };
    juce::TextButton signature_;
    ui::Segmented turn_ { juce::StringArray { juce::String::fromUTF8 ("자동"), juce::String::fromUTF8 ("가로"), juce::String::fromUTF8 ("세로") } };
    ui::Segmented density_ { juce::StringArray { juce::String::fromUTF8 ("자동"), juce::String::fromUTF8 ("촘촘"), juce::String::fromUTF8 ("넉넉") } };
    ui::Segmented thumb_ { juce::StringArray { juce::String::fromUTF8 ("왼쪽"), juce::String::fromUTF8 ("오른쪽"), juce::String::fromUTF8 ("끄기") } };
    juce::TextButton battery_, appInfo_ { juce::String::fromUTF8 ("열기") };
    juce::Label device_, version_, updateMessage_, engine_;
    UpdateButton update_;
    MoveInButton moveIn_;
};

} // namespace pd
