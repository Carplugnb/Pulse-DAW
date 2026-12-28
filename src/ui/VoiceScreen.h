#pragma once

#include "OwnScreens.h"
#include "FileTransfer.h"
#include "Licences.h"
#include "UrlStream.h"
#include "../engine/AppFolders.h"
#include "../engine/VoiceScore.h"
#include "../plugins/voice/PulseVoice.h"

namespace pd
{

/** Pulse Voice 의 화면: 지금 부르는 데의 음과 가사와 실제로 부르는 음높이의 선, 목소리 고르기, 손잡이. */
class VoiceScreen : public SectionScreen, private juce::Timer, private juce::ChangeListener
{
public:
    VoiceScreen (Session& session, te::Plugin& plugin, voice::PulseVoiceProcessor& p)
        : SectionScreen ({ ui::u8 ("노래"), ui::u8 ("버릇") }, page()), session_ (session), controls_ (plugin, p), voice_ (p)
    {
        using P = voice::PulseVoiceProcessor;
        using ui::u8;
        {
            auto s = std::make_unique<parts::Section> (u8 ("목소리"), 3);
            s->setMinWidth (340);
            for (auto i : { P::size, P::breath, P::tension, P::energy, P::doubling, P::volume })
                s->add (controls_.knob (i));
            ui::style (who_, ui::Variant::secondary);
            who_.onClick = [this] { showVoices(); };
            ui::style (words_, ui::Variant::secondary);
            words_.setButtonText (u8 ("건반으로 칠 때 가사"));
            words_.onClick = [this] { askLiveLyric(); };
            row_.addAndMakeVisible (who_);
            row_.addAndMakeVisible (words_);
            row_.onResize = [this]
            {
                auto r = row_.getLocalBounds();
                words_.setBounds (r.removeFromRight (juce::jmin (150, r.getWidth() / 2)));
                r.removeFromRight (6);
                who_.setBounds (r);
            };
            s->setControls (&row_, 40);
            s->setGraph (std::make_unique<parts::Graph> ([this] (juce::Graphics& g, juce::Rectangle<float> r) { drawSong (g, r); }));
            add (std::move (s), 0);
        }
        {
            auto s = std::make_unique<parts::Section> (u8 ("부르는 버릇"), 3);
            s->setMinWidth (260);
            for (auto i : { P::glide, P::turn, P::scoop, P::sway, P::vibrato, P::vibratoRate, P::vibratoFrom })
                s->add (controls_.knob (i));
            add (std::move (s), 1);
        }
        voice_.addChangeListener (this);
        changeListenerCallback (nullptr);
        startTimerHz (24);
    }
    ~VoiceScreen() override
    {
        if (innerOf<voice::PulseVoiceProcessor> (&controls_.plugin()) == &voice_)
            voice_.removeChangeListener (this);
    }

    juce::Button& voiceButton() { return who_; }

    /** 목소리 라이브러리(.zip)를 앱 안으로 풀고 바로 고른다 (뒤에서) */
    void importVoice (const juce::File& archive, bool deleteAfter)
    {
        who_.setButtonText (ui::u8 ("목소리 푸는 중…"));
        importing_ = true;
        juce::Thread::launch ([safe = juce::Component::SafePointer<VoiceScreen> (this), archive, deleteAfter]
        {
            juce::String error, note;
            const auto root = folders::voices();
            root.createDirectory();
            const auto folder = voice::unpackVoice (archive, root, error);
            if (deleteAfter)
                archive.deleteFile();
            auto found = folder != juce::File() ? voice::findVoices (folder) : juce::Array<juce::File>();
            if (folder != juce::File() && (folder.getChildFile ("oto.ini").existsAsFile() || folder.getChildFile ("character.txt").existsAsFile()))
                found.insert (0, folder);
            juce::File chosen;
            if (! found.isEmpty())
                if (auto b = voice::Bank::open (found[0], error))
                {
                    chosen = found[0];
                    note = b->note();
                }
            if (chosen == juce::File() && folder != juce::File())
                folder.deleteRecursively();
            juce::MessageManager::callAsync ([safe, chosen, error, note]
            {
                if (safe == nullptr)
                    return;
                safe->importing_ = false;
                if (chosen != juce::File())
                {
                    safe->pick (chosen);
                    showNote (chosen.getFileName(), note);
                }
                else if (safe->session_.onAudioNotice)
                    safe->session_.onAudioNotice (error.isNotEmpty() ? error : ui::u8 ("목소리를 찾지 못했어요"));
                safe->changeListenerCallback (nullptr);
            });
        });
    }

private:
    /** 받은 목소리에 든 안내(이용 규약)를 보여 준다 */
    static void showNote (const juce::String& name, const juce::String& note)
    {
        if (note.isNotEmpty() && FileTransfer::showOver)
            FileTransfer::showOver (std::make_unique<ui::Sheet> (name, std::make_unique<TextPage> (note)));
    }

    static int& page() { static int p = 0; return p; }

    void pick (const juce::File& folder)
    {
        session_.changePlugin (controls_.plugin(), "Choose a voice", [&] { voice_.setVoice (folder); });
        session_.edit().markAsChanged();
    }

    void showVoices()
    {
        using ui::u8;
        juce::PopupMenu m;
        const auto now = voice_.voiceFolder();
        m.addItem (u8 ("로봇 목소리 (앱에 들어 있어요)"), true, now == juce::File(), [this] { pick ({}); });
        const auto all = voice::findVoices (folders::voices());
        if (! all.isEmpty())
            m.addSectionHeader (u8 ("받은 목소리"));
        for (const auto& f : all)
            m.addItem (f.getFileName(), true, f == now, [this, f] { pick (f); });
        m.addSeparator();
        m.addItem (u8 ("목소리 가져오기 (.zip)…"), [this] { chooseArchive(); });
        if (const auto b = voice_.bank(); b != nullptr && b->note().isNotEmpty())
            m.addItem (u8 ("이 목소리의 안내 · 이용 규약"), [name = b->name(), note = b->note()] { showNote (name, note); });
        ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (&who_).withStandardItemHeight (44));
    }

    void chooseArchive()
    {
        chooser_ = std::make_unique<juce::FileChooser> (ui::u8 ("UTAU 형식의 목소리 라이브러리 (.zip)"), juce::File(), "*.zip;*.uar");
        chooser_->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                               [safe = juce::Component::SafePointer<VoiceScreen> (this)] (const juce::FileChooser& fc)
        {
            const auto url = fc.getURLResult();
            if (safe == nullptr || url.isEmpty())
                return;
            safe->who_.setButtonText (ui::u8 ("목소리 가져오는 중…"));
            safe->importing_ = true;
            const auto name = preset_ui::nameOf (url);
            // 안드로이드의 파일 주소는 그대로 열 수 없어서 옮겨 적는다 (수백 MB 일 수 있다: 뒤에서)
            const auto temp = folders::cache().getChildFile ("voices").getChildFile (juce::File::createLegalFileName (name.isNotEmpty() ? name : "voice.zip"));
            juce::Thread::launch ([safe, url, temp]
            {
                temp.getParentDirectory().createDirectory();
                auto ok = false;
                if (auto in = ui::openUrlStream (url))
                {
                    juce::FileOutputStream out (temp);
                    out.setPosition (0);
                    out.truncate();
                    ok = out.writeFromInputStream (*in, -1) > 0;
                }
                juce::MessageManager::callAsync ([safe, temp, ok]
                {
                    if (safe == nullptr)
                        return;
                    if (ok)
                        safe->importVoice (temp, true);
                    else
                    {
                        safe->importing_ = false;
                        safe->changeListenerCallback (nullptr);
                    }
                });
            });
        });
    }

    void askLiveLyric()
    {
        auto* w = new juce::AlertWindow (ui::u8 ("건반으로 칠 때 가사"), ui::u8 ("칠 때마다 차례로 돌아가며 불러요"), juce::MessageBoxIconType::NoIcon);
        w->addTextEditor ("lyric", voice_.liveLyric());
        w->addButton (ui::u8 ("확인"), 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton (ui::u8 ("취소"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
        w->enterModalState (true, juce::ModalCallbackFunction::create ([safe = juce::Component::SafePointer<VoiceScreen> (this), w] (int r)
        {
            if (r == 1 && safe != nullptr)
            {
                safe->session_.changePlugin (safe->controls_.plugin(), "Live lyric", [&] { safe->voice_.setLiveLyric (w->getTextEditorContents ("lyric").trim()); });
                safe->session_.edit().markAsChanged();
            }
        }), true);
    }

    void drawSong (juce::Graphics& g, juce::Rectangle<float> r)
    {
        const auto plan = voice_.plan();
        g.setFont (theme::small (11.0f));
        if (plan == nullptr || plan->steps.empty())
        {
            g.setColour (theme::textDim);
            g.drawFittedText (ui::u8 ("피아노 롤에 음을 놓고 '가사' 를 누르면 불러요"), r.toNearestInt(), juce::Justification::centred, 2);
            return;
        }
        // 재생 위치 언저리 6초. 멈춰 있으면 그 자리, 그 앞에 노래가 없으면 첫 소절
        const auto head = session_.edit().getTransport().getPosition().inSeconds();
        constexpr auto span = 6.0;
        auto from = juce::jmax (0.0, head - span * 0.3);
        if (from > plan->length)
            from = 0.0;
        if (plan->steps.front().at > from + span)
            from = plan->steps.front().at - 0.4;
        auto low = 200.0f, high = 0.0f;
        for (const auto& s : plan->steps)
            if (s.end > from && s.at < from + span)
            {
                low = juce::jmin (low, s.pitch);
                high = juce::jmax (high, s.pitch);
            }
        if (high < low)
        {
            low = 57;
            high = 69;
        }
        const auto middle = (low + high) * 0.5f, half = juce::jmax (4.0f, (high - low) * 0.5f + 2.0f);
        const auto x = [&] (double t) { return r.getX() + r.getWidth() * (float) ((t - from) / span); };
        const auto y = [&] (float p) { return r.getCentreY() - (p - middle) / half * r.getHeight() * 0.5f; };
        const auto rowHeight = juce::jlimit (6.0f, 22.0f, r.getHeight() / (2.0f * half));
        juce::Graphics::ScopedSaveState clip (g);
        g.reduceClipRegion (r.toNearestInt());
        const auto& score = voice_.score();
        for (const auto& n : score)
        {
            if (n.end <= from || n.start >= from + span)
                continue;
            const auto box = juce::Rectangle<float> (x (n.start), y (n.pitch) - rowHeight * 0.5f, juce::jmax (3.0f, x (n.end) - x (n.start) - 1.0f), rowHeight);
            const auto now = head >= n.start && head < n.end && session_.isPlaying();
            g.setColour (now ? theme::primary.withAlpha (0.55f) : theme::secondaryContainer.withAlpha (0.75f));
            g.fillRoundedRectangle (box, 3.0f);
        }
        // 실제로 부르는 음높이
        const auto style = voice_.style();
        voice::Reader reader;
        juce::Path line;
        auto open = false;
        const auto steps = juce::jmax (60, (int) r.getWidth() / 2);
        for (int i = 0; i <= steps; ++i)
        {
            const auto t = from + span * i / steps;
            const auto sung = std::any_of (plan->units.begin(), plan->units.end(), [t] (const voice::Unit& u) { return t >= u.start && t < u.end; });
            if (! sung)
            {
                open = false;
                continue;
            }
            const juce::Point<float> p (x (t), y (reader.pitch (*plan, t, style)));
            if (open) line.lineTo (p); else line.startNewSubPath (p);
            open = true;
        }
        g.setColour (theme::primary);
        g.strokePath (line, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        // 가사: 음 바로 위에 (선에 가리지 않게)
        g.setFont (theme::font (r.getHeight() > 90.0f ? 14.0f : 11.0f, true));
        const auto lineHeight = g.getCurrentFont().getHeight();
        g.setColour (theme::text);
        for (const auto& n : score)
            if (n.end > from && n.start < from + span)
            {
                const auto top = juce::jmax (r.getY(), y (n.pitch) - rowHeight * 0.5f - lineHeight - 1.0f);
                g.drawText (n.lyric.empty() ? juce::String::fromUTF8 (voice::defaultLyric().c_str()) : juce::String::fromUTF8 (n.lyric.c_str()), juce::Rectangle<float> (x (n.start) + 1.0f, top, 40.0f, lineHeight), juce::Justification::centredLeft, false);
            }
        if (head >= from && head <= from + span)
        {
            g.setColour (theme::text.withAlpha (0.8f));
            g.drawVerticalLine ((int) x (head), r.getY(), r.getBottom());
        }
    }

    void changeListenerCallback (juce::ChangeBroadcaster*) override
    {
        if (importing_)
            return;
        const auto lost = voice_.missing();
        who_.setButtonText (voice_.voiceName() + (voice_.problem().isNotEmpty() ? ui::u8 (" (이 기기에 없어요)") : lost > 0 ? ui::u8 (" · 못 부르는 음절 ") + juce::String (lost) : juce::String()) + ui::u8 ("  ▾"));
        if (auto* g = section (0).graph())
            g->repaint();
    }

    void timerCallback() override
    {
        refreshSections();
        if (auto* g = section (0).graph(); g != nullptr && g->isShowing())
            g->repaint();
        if (const auto busy = voice_.isPreparing(); busy != wasBusy_)
        {
            wasBusy_ = busy;
            changeListenerCallback (nullptr);
        }
    }

    Session& session_;
    OwnControls controls_;
    voice::PulseVoiceProcessor& voice_;
    ResizeRow row_;
    juce::TextButton who_, words_;
    std::unique_ptr<juce::FileChooser> chooser_;
    bool importing_ = false, wasBusy_ = false;
};

} // namespace pd
