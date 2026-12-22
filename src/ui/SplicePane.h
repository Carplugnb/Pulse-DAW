#pragma once
#include "SampleBrowser.h"
#include "SpliceSearch.h"
#include "SpliceWeb.h"
#include "SampleDrag.h"
#include "AppSettings.h"
#include "Icons.h"
#include "Components.h"
#include "../engine/SampleLibrary.h"

namespace pd
{

/** 샘플 브라우저의 Splice: 공식 연결로 찾거나(SpliceSearch, 기본) Splice 웹을 그대로 띄운다(로그인은 사용자가 Splice 화면에서).
    어느 쪽이든 받은 샘플은 Samples/Splice로 들어와 아래 '받은 샘플' 줄에서 바로 듣고 넣는다.
    '작게 띄우기'를 누르면 화면 위 작은 창으로 옮겨 가 타임라인을 보며 고를 수 있다. */
class SplicePane : public juce::Component, private juce::ListBoxModel, private juce::Timer
{
public:
    SplicePane (Session& s, SamplePreview& preview) : session_ (s), preview_ (preview)
    {
        for (auto* b : { &back_, &home_, &reload_, &popOut_ })
            addAndMakeVisible (*b);
        back_.onClick = [this] { haptics::tick(); web_.goBack(); };
        home_.onClick = [this] { haptics::tick(); web_.goHome(); };
        reload_.onClick = [this] { haptics::tick(); web_.reload(); };
        popOut_.onClick = [this] { haptics::click(); if (floating_ ? onDock != nullptr : onPopOut != nullptr) (floating_ ? onDock : onPopOut)(); };

        addChildComponent (web_);
        addChildComponent (search_);
        search_.onNotice = [this] (const juce::String& t) { notice (t); };
        search_.onReceived = [this] (const juce::File& f) { arrived (f); };
        search_.onInsert = [this] (const juce::File& f) { insertFile (f); };
        ui::style (mode_, ui::Variant::ghost);
        mode_.onClick = [this] { haptics::tick(); setWebMode (! webMode_); };
        addAndMakeVisible (mode_);
        account_.onClick = [this] { showAccountMenu(); };
        addChildComponent (account_);
        popOut_.toFront (false); // 낮은 화면에서는 찾는 칸 위에 선다
        webMode_ = settings::flag ("spliceWeb");

        // 데스크톱: 웹 화면 대신 안내 + 기본 브라우저로 열기
        openInBrowser_.setButtonText (ui::u8 ("브라우저에서 Splice 열기"));
        ui::style (openInBrowser_, ui::Variant::secondary);
        openInBrowser_.onClick = [] { juce::URL ("https://splice.com/sounds").launchInDefaultBrowser(); };
        addChildComponent (openInBrowser_);

        hint_.setText (ui::u8 ("로그인은 Splice 화면에서 직접 해 주세요. 받은 샘플은 아래에 바로 나와요."), juce::dontSendNotification);
        hint_.setFont (theme::font (theme::type::caption));
        hint_.setColour (juce::Label::textColourId, theme::textDim);
        addChildComponent (hint_);
        closeHint_.onClick = [this] { settings::setFlag ("spliceHintSeen", true); resized(); };
        addChildComponent (closeHint_);

        received_.setModel (this);
        received_.setColour (juce::ListBox::backgroundColourId, theme::surface);
        received_.setOutlineThickness (0);
        addAndMakeVisible (received_);
        receivedHeader_.onClick = [this] { haptics::tick(); receivedFolded_ = ! receivedFolded_; resized(); repaint(); };
        addAndMakeVisible (receivedHeader_);

        preview_.onStateChanged = [this, prev = preview_.onStateChanged]
        {
            if (prev)
                prev();
            received_.repaint();
            search_.list().repaint();
        };
        resized();
        applyMode();
        startTimer (300);
    }

    /** 공식 연결로 찾기 ↔ Splice 웹 화면. */
    void setWebMode (bool web)
    {
        if (web == webMode_)
            return;
        webMode_ = web;
        settings::setFlag ("spliceWeb", web);
        applyMode();
        if (isVisible())
            activate();
        if (onModeChanged)
            onModeChanged();
    }
    bool isWebMode() const { return webMode_; }
    /** 찾는 화면인데 높이가 모자라 한 줄이라도 아껴야 하는지. */
    bool isLow() const { return ! webMode_ && getHeight() < 300; }
    SpliceSearch& search() { return search_; }
    juce::Button& modeButton() { return mode_; }
    std::function<void()> onModeChanged;

    /** 받은 샘플 하나가 들어왔을 때 (트랙에 넣기 단추가 달린 알림용). */
    std::function<void (const juce::File&)> onDownloaded;
    std::function<void (const juce::String&)> onNotice;
    /** Splice 웹 화면의 샘플 줄을 끌 때 (손가락 위치는 화면 좌표). MainComponent가 트랙 화면에 놓는다. */
    enum class WebDrag { start, move, drop, cancel };
    std::function<void (WebDrag, juce::Point<int> screen, const juce::String& name)> onWebDrag;
    /** 끌기로 시작한 다운로드가 끝났을 때 (보통 받기 알림 대신). */
    std::function<void (const juce::File&)> onDragFileReady;
    bool webDragActive() const { return webDragActive_; }

    /** WebView 안 화소 → 화면(논리) 좌표. */
    static juce::Point<int> webPixelsToScreen (juce::Point<float> px, juce::Rectangle<int> webScreenBounds, float scale)
    {
        return webScreenBounds.getPosition() + (px / juce::jmax (0.01f, scale)).roundToInt();
    }

    /** '작게 띄우기' / '다시 붙이기' (MainComponent가 창을 옮긴다). */
    std::function<void()> onPopOut, onDock;

    juce::File folder() const { return splice::folderIn (session_.samplesFolder()); }
    splice::WebView& web() { return web_; }
    juce::ListBox& receivedList() { return received_; }
    juce::Button& popOutButton() { return popOut_; }
    int numReceived() const { return (int) items_.size(); }
    const samples::SampleInfo& receivedAt (int i) const { return items_[(size_t) i]; }
    bool isFloating() const { return floating_; }

    /** 작은 창에 들어갔는지 (단추 모양·글자 크기가 바뀐다). */
    void setFloating (bool f)
    {
        floating_ = f;
        popOut_.setIcon (f ? icons::Kind::dock : icons::Kind::popOut);
        popOut_.setTooltip (f ? ui::u8 ("브라우저에 다시 붙이기") : ui::u8 ("작게 띄우기 (타임라인을 보며 고르기)"));
        popOut_.setVisible (! f); // 작은 창에는 제목 막대에 붙이기 단추가 따로 있다
        web_.setCompact (f);
        resized();
    }

    /** 처음 보일 때 웹 화면을 만들고 받은 목록을 읽는다. */
    void activate()
    {
        folder().createDirectory();
        if (webMode_)
            web_.ensureCreated (folder()); // 무거우니 웹으로 볼 때만
        else
            search_.refresh();
        refreshReceived();
    }

    void refreshReceived()
    {
        items_ = samples::scan (folder());
        for (auto& s : items_)
            search_.complete (s);
        // 최근에 받은 것이 위로
        std::sort (items_.begin(), items_.end(), [] (const samples::SampleInfo& a, const samples::SampleInfo& b)
        {
            return a.file.getLastModificationTime() > b.file.getLastModificationTime();
        });
        if (items_.size() > 200)
            items_.resize (200);
        received_.updateContent();
        receivedHeader_.setButtonText (ui::u8 ("받은 샘플 ") + juce::String ((int) items_.size()));
        repaint();
    }

    /** 받은 소식 처리 (타이머가 부른다. 시험에서도 바로 부른다). */
    void handleEvents()
    {
        for (int guard = 0; guard < 16; ++guard)
        {
            const auto e = splice::poll();
            if (e.isEmpty())
                break;
            const auto kind = e.upToFirstOccurrenceOf (":", false, false);
            const auto value = e.fromFirstOccurrenceOf (":", false, false);
            if (kind == "move" || kind == "drop")
            {
                const auto x = value.upToFirstOccurrenceOf (",", false, false).getFloatValue();
                const auto y = value.fromFirstOccurrenceOf (",", false, false).getFloatValue();
                const auto screen = webPixelsToScreen ({ x, y }, web_.getScreenBounds(), webScale());
                if (kind == "drop")
                {
                    webDragActive_ = false;
                    startTimer (300);
                }
                if (onWebDrag)
                    onWebDrag (kind == "drop" ? WebDrag::drop : WebDrag::move, screen, dragName_);
            }
            else if (kind == "dragstart")
            {
                webDragActive_ = true;
                awaitingDragFile_ = true;
                dragName_ = value;
                haptics::click();
                startTimer (16); // 끄는 동안은 손가락을 바로바로 따라가게
                if (onWebDrag)
                    onWebDrag (WebDrag::start, juce::Desktop::getInstance().getMainMouseSource().getScreenPosition().roundToInt(), value);
            }
            else if (kind == "dragcancel")
            {
                webDragActive_ = false;
                startTimer (300);
                if (onWebDrag)
                    onWebDrag (WebDrag::cancel, {}, dragName_);
            }
            else if (kind == "start")
            {
                if (! awaitingDragFile_)
                    notice (ui::u8 ("Splice에서 받는 중: ") + value);
            }
            else if (kind == "err")
            {
                awaitingDragFile_ = false;
                notice (ui::u8 ("Splice에서 받지 못했어요: ") + value);
            }
            else if (kind == "ok")
                arrived (juce::File (value));
            else if (kind == "google")
                notice (ui::u8 ("Google 계정 로그인은 앱 속 웹 화면에서 Google이 막아 두었어요. Splice 로그인 화면에서 이메일과 비밀번호로 들어와 주세요"));
        }
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (theme::surface);
        g.setColour (theme::text);
        g.setFont (theme::font (theme::type::label, true));
        if (! floating_ && ! isLow()) // 작은 창은 제목 막대에 이름이 있다
            g.drawText ("Splice", titleArea_, juce::Justification::centredLeft);

        if (webMode_ && ! splice::available())
        {
            g.setColour (theme::surfaceLow);
            g.fillRoundedRectangle (webArea_.toFloat(), theme::corner::chip);
            g.setColour (theme::textDim);
            g.setFont (theme::font (theme::type::label));
            g.drawFittedText (ui::u8 ("Splice 화면은 안드로이드 앱에서 열려요.\n이 기기에서는 브라우저로 받은 뒤 'Splice' 폴더에 넣으면 아래에 보여요."),
                              webArea_.reduced (theme::space::l).withTrimmedBottom (56), juce::Justification::centred, 4);
        }
        if (received_.isVisible())
        {
            g.setColour (theme::outlineVariant);
            g.fillRect (receivedHeader_.getBounds().withHeight (1).translated (0, -1));
        }
        if (items_.empty() && received_.isVisible() && received_.getHeight() > 30)
        {
            g.setColour (theme::textDim);
            g.setFont (theme::font (theme::type::caption));
            g.drawFittedText (webMode_ ? ui::u8 ("Splice에서 + 를 눌러 라이브러리에 담고 ↓ 로 받으면 여기에 나와요") : ui::u8 ("↓ 로 받은 소리가 여기에 모여요"),
                              received_.getBounds().reduced (theme::space::m), juce::Justification::centred, 2);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds();
        // 낮은 화면(폰 가로)에서 찾을 때: 단추를 찾는 칸 옆에 두고 받은 샘플 줄은 접어 결과가 보이게 (받은 것은 '내 샘플' 에도 있다)
        const auto low = isLow();
        // 웹 화면도 낮으면 받은 샘플 줄과 안내를 접는다 (폰에서는 웹 화면에 남는 높이가 없었다). 받으면 '넣기' 알림이 뜬다
        const auto shortWeb = webMode_ && ! floating_ && getHeight() < 300;
        mode_.setVisible (! low);
        receivedHeader_.setVisible (! low && ! shortWeb);
        const auto hint = webMode_ && ! shortWeb && ! settings::flag ("spliceHintSeen") && splice::available();
        hint_.setVisible (hint);
        closeHint_.setVisible (hint);
        if (low)
        {
            received_.setVisible (false);
            openInBrowser_.setVisible (false);
            titleArea_ = {};
            auto buttons = r.withHeight (theme::size::control);
            if (popOut_.isVisible())
                popOut_.setBounds (buttons.removeFromRight (theme::size::control).reduced (3));
            account_.setBounds (buttons.removeFromRight (theme::size::control).reduced (3));
            search_.setFirstRowInset (r.getWidth() - buttons.getWidth());
            webArea_ = r;
            search_.setBounds (r);
            return;
        }
        search_.setFirstRowInset (0);
        const auto barH = theme::density::pick (44, 36);
        auto bar = r.removeFromTop (floating_ ? theme::density::pick (40, 32) : barH);
        const auto b = bar.getHeight();
        if (webMode_)
            for (auto* button : { &back_, &home_, &reload_ })
                button->setBounds (bar.removeFromLeft (b).reduced (3));
        if (popOut_.isVisible())
            popOut_.setBounds (bar.removeFromRight (b).reduced (3));
        if (account_.isVisible())
            account_.setBounds (bar.removeFromRight (b).reduced (3));
        mode_.setBounds (bar.removeFromRight (juce::jmin (84, bar.getWidth())));
        titleArea_ = bar.withTrimmedLeft (theme::space::s);

        if (hint)
        {
            auto h = r.removeFromTop (28);
            closeHint_.setBounds (h.removeFromRight (28).reduced (4));
            hint_.setBounds (h.withTrimmedLeft (theme::space::xs));
        }

        // 받은 샘플: 접으면 머리줄만, 펼치면 작은 창 2줄·패널 3줄 높이
        const auto rowH = theme::density::pick (48, 40);
        received_.setRowHeight (rowH);
        const auto rows = floating_ ? 2 : 3;
        auto bottom = r.removeFromBottom (shortWeb ? 0 : receivedFolded_ ? theme::density::pick (40, 32) : theme::density::pick (40, 32) + rowH * rows);
        receivedHeader_.setBounds (bottom.removeFromTop (theme::density::pick (40, 32)));
        received_.setVisible (! receivedFolded_ && ! shortWeb);
        received_.setBounds (bottom);

        webArea_ = r.reduced (0, 2);
        web_.setBounds (webArea_);
        search_.setBounds (webArea_);
        openInBrowser_.setVisible (webMode_ && ! splice::available());
        openInBrowser_.setBounds (juce::Rectangle<int> (juce::jmin (webArea_.getWidth() - 24, 260), 40)
                                      .withCentre ({ webArea_.getCentreX(), webArea_.getBottom() - 44 }));
    }

    // ListBoxModel: 받은 샘플 (톡 = 미리 듣기, 오른쪽 + = 넣기)
    int getNumRows() override { return (int) items_.size(); }

    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool) override
    {
        if (! juce::isPositiveAndBelow (row, (int) items_.size()))
            return;
        const auto& s = items_[(size_t) row];
        const auto playing = preview_.isPlaying (s.file);
        if (playing)
            g.fillAll (theme::secondaryContainer.withAlpha (0.5f));
        auto r = juce::Rectangle<int> (0, 0, w, h).reduced (theme::space::s, 0);
        icons::draw (g, playing ? icons::Kind::pause : icons::Kind::play,
                     r.removeFromLeft (h - 16).withSizeKeepingCentre (18, 18).toFloat(), playing ? theme::primary : theme::textDim);
        auto plus = r.removeFromRight (h).withSizeKeepingCentre (28, 28).toFloat();
        icons::draw (g, icons::Kind::plus, plus.reduced (4.0f), theme::primary);
        r.removeFromLeft (theme::space::s);
        g.setColour (theme::text);
        g.setFont (theme::font (theme::type::label));
        g.drawText (s.name, r.removeFromTop (h / 2 + 2).withTrimmedTop (4), juce::Justification::bottomLeft);
        juce::StringArray meta;
        meta.add (samples::categoryName (s.category));
        if (s.bpm > 0)
            meta.add (juce::String (juce::roundToInt (s.bpm)) + " BPM");
        if (s.key.isNotEmpty())
            meta.add (s.key);
        if (s.folder.isNotEmpty())
            meta.add (s.folder);
        g.setColour (theme::textDim);
        g.setFont (theme::font (theme::type::caption));
        g.drawText (meta.joinIntoString (juce::String::fromUTF8 (" · ")), r, juce::Justification::topLeft);
    }

    void listBoxItemClicked (int row, const juce::MouseEvent& e) override
    {
        if (! juce::isPositiveAndBelow (row, (int) items_.size()))
            return;
        if (e.x > received_.getVisibleRowWidth() - received_.getRowHeight())
            insert (row);
        else
        {
            haptics::tick();
            preview_.toggle (items_[(size_t) row], true);
        }
        received_.repaint();
    }

    /** row번째 받은 샘플을 재생 위치에 넣는다. */
    te::WaveAudioClip* insert (int row)
    {
        if (! juce::isPositiveAndBelow (row, (int) items_.size()))
            return nullptr;
        haptics::click();
        return insertFile (items_[(size_t) row].file);
    }

    /** 템포와 키는 Splice 가 알려 준 것이 있으면 그것으로 (이름으로 짐작하지 않는다). */
    samples::SampleInfo describe (const juce::File& f)
    {
        auto s = samples::describe (f, f.isAChildOf (folder()) ? folder() : f.getParentDirectory());
        search_.complete (s);
        return s;
    }

    te::WaveAudioClip* insertFile (const juce::File& f)
    {
        const auto s = describe (f);
        if (samples::isMidiFile (s.file))
        {
            const auto n = session_.importMidiFile (s.file, session_.positionBeats());
            notice (n > 0 ? ui::u8 ("MIDI를 새 트랙에 넣었어요: ") + s.name : ui::u8 ("이 MIDI 파일을 읽지 못했어요"));
            return nullptr;
        }
        auto* clip = session_.addSample (s.file, session_.positionBeats(), s.bpm, true, nullptr, s.semitones);
        notice (clip == nullptr ? session_.lastImportError()
                : s.semitones == 0 ? ui::u8 ("샘플을 넣었어요: ") + s.name
                                   : ui::u8 ("곡에 맞게 ") + (s.semitones > 0 ? "+" : "") + juce::String (s.semitones) + ui::u8 ("반음 옮겨 넣었어요: ") + s.name);
        return clip;
    }

    /** 받은 파일 하나를 넣을 준비 (zip 팩은 풀어서). 받은 오디오 파일을 돌려준다. */
    juce::File arrived (const juce::File& f)
    {
        juce::File audio = f;
        if (f.hasFileExtension ("zip"))
        {
            const auto n = samples::importInto (folder(), f);
            audio = folder().getChildFile (juce::File::createLegalFileName (f.getFileNameWithoutExtension()));
            f.deleteFile();
            awaitingDragFile_ = false;
            notice (juce::String (n) + ui::u8 ("개 샘플을 Splice 팩에서 꺼냈어요"));
        }
        refreshReceived();
        if (audio.existsAsFile())
        {
            if (std::exchange (awaitingDragFile_, false) && onDragFileReady)
                onDragFileReady (audio);
            else if (onDownloaded)
                onDownloaded (audio);
        }
        return audio;
    }

private:
    void notice (const juce::String& t) { if (onNotice) onNotice (t); }

    void applyMode()
    {
        for (auto* b : { &back_, &home_, &reload_ })
            b->setVisible (webMode_);
        web_.setVisible (webMode_);
        search_.setVisible (! webMode_);
        account_.setVisible (! webMode_);
        mode_.setButtonText (webMode_ ? ui::u8 ("앱에서 찾기") : ui::u8 ("웹 화면"));
        resized();
        repaint();
    }

    void showAccountMenu()
    {
        haptics::tick();
        juce::PopupMenu m;
        const juce::Component::SafePointer<SplicePane> safe (this);
        if (isLow())
            m.addItem (ui::u8 ("웹 화면으로 보기"), [safe] { if (safe != nullptr) safe->setWebMode (true); });
        m.addItem (ui::u8 ("Splice 연결 끊기"), search_.isConnected(), false, [safe] { if (safe != nullptr) safe->search_.catalog().disconnect(); });
        m.addItem (ui::u8 ("받기 전에 크레딧 묻기"), true, ! settings::flag ("spliceCreditOk"),
                   [] { settings::setFlag ("spliceCreditOk", ! settings::flag ("spliceCreditOk")); });
        ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (&account_).withStandardItemHeight (theme::size::row));
    }

    float webScale() const
    {
        const auto& displays = juce::Desktop::getInstance().getDisplays();
        if (auto* d = displays.getDisplayForRect (web_.getScreenBounds()))
            return (float) d->scale;
        return 1.0f;
    }

    bool webDragActive_ = false, awaitingDragFile_ = false;
    juce::String dragName_;
    void timerCallback() override { handleEvents(); }

    Session& session_;
    SamplePreview& preview_;
    IconButton back_ { ui::u8 ("뒤로"), icons::Kind::back }, home_ { ui::u8 ("Splice 처음 화면"), icons::Kind::home },
               reload_ { ui::u8 ("새로 고침"), icons::Kind::refresh }, popOut_ { ui::u8 ("작게 띄우기 (타임라인을 보며 고르기)"), icons::Kind::popOut },
               closeHint_ { ui::u8 ("안내 닫기"), icons::Kind::close };
    splice::WebView web_;
    SpliceSearch search_ { session_, preview_, [this] { return folder(); } };
    juce::TextButton mode_;
    IconButton account_ { ui::u8 ("Splice 계정"), icons::Kind::more };
    bool webMode_ = false;
    juce::TextButton openInBrowser_;
    juce::Label hint_;
    juce::TextButton receivedHeader_ { ui::u8 ("받은 샘플") };
    juce::ListBox received_;
    std::vector<samples::SampleInfo> items_;
    // 받은 샘플을 잡아 트랙 화면에 놓기 (작은 창에서도)
    sampledrag::ListDragStarter dragStarter_ { received_, [this] (int row)
    {
        return juce::isPositiveAndBelow (row, (int) items_.size()) ? items_[(size_t) row].file : juce::File();
    } };
public:
    sampledrag::ListDragStarter& dragStarter() { return dragStarter_; }
private:
    juce::Rectangle<int> titleArea_, webArea_;
    bool floating_ = false, receivedFolded_ = false;
};

} // namespace pd
