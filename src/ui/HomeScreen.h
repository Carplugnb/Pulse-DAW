#pragma once

#include "ProjectBrowser.h"
#include "Icons.h"
#include "Guide.h"
#include "MoveInButton.h"
#include "UpdateButton.h"

namespace pd
{

/** 첫 화면의 "새로 만들기" 칸 하나: 어떤 트랙이 들어 있는지 작은 줄로 보여 준다. */
class TemplateTile : public juce::Button
{
public:
    TemplateTile (const juce::String& title, const juce::String& caption, juce::Array<juce::Colour> rows)
        : juce::Button (title), caption_ (caption), rows_ (std::move (rows))
    {
        setWantsKeyboardFocus (false);
        setTooltip (title + " - " + caption);
    }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds().toFloat();
        theme::drawCard (g, r, down ? theme::raisedHi : over ? theme::raised.brighter (0.06f) : theme::raised, theme::corner::card);

        auto inner = r.reduced ((float) theme::space::m);
        // 트랙 미리보기: 색마다 한 줄, 리전처럼 둥근 막대 (빈 곡은 점선 한 줄)
        auto preview = inner.removeFromTop (inner.getHeight() * 0.42f);
        if (rows_.isEmpty())
        {
            g.setColour (theme::lineStrong);
            const auto y = preview.getCentreY();
            for (float x = preview.getX(); x < preview.getRight(); x += 10.0f)
                g.fillRoundedRectangle (x, y - 1.5f, 6.0f, 3.0f, 1.5f);
        }
        else
        {
            const auto rowH = juce::jmin (10.0f, preview.getHeight() / (float) rows_.size() - 3.0f);
            const auto total = (rowH + 3.0f) * (float) rows_.size() - 3.0f;
            auto y = preview.getCentreY() - total / 2.0f;
            for (int i = 0; i < rows_.size(); ++i, y += rowH + 3.0f)
            {
                // 줄마다 다른 리전 배치 (고정된 무늬: 그릴 때마다 같다)
                const float starts[] = { 0.0f, 0.0f, 0.25f, 0.5f };
                const float lengths[] = { 1.0f, 0.5f, 0.75f, 0.5f };
                const auto s = starts[i % 4], l = lengths[(i * 3 + 1) % 4];
                g.setColour (rows_[i]);
                g.fillRoundedRectangle (preview.getX() + preview.getWidth() * s, y,
                                        preview.getWidth() * juce::jmin (l, 1.0f - s), rowH, juce::jmin (3.0f, rowH / 2.0f));
            }
        }

        inner.removeFromTop ((float) theme::space::s);
        g.setColour (theme::text);
        g.setFont (theme::font (theme::type::body, true));
        g.drawText (getName(), inner.removeFromTop (20.0f), juce::Justification::centredLeft, true);
        g.setColour (theme::textDim);
        g.setFont (theme::small (theme::type::caption));
        g.drawFittedText (caption_, inner.toNearestInt(), juce::Justification::topLeft, 2, 1.0f);
    }

private:
    juce::String caption_;
    juce::Array<juce::Colour> rows_;
};

/** "이어서" 카드: 지금 열린 프로젝트를 크게. 톡 = 작업 화면으로. */
class ContinueCard : public juce::Component
{
public:
    ContinueCard()
    {
        ui::style (open_, ui::Variant::primary);
        ui::style (export_, ui::Variant::secondary);
        addAndMakeVisible (open_);
        addAndMakeVisible (export_);
        addAndMakeVisible (more_);
        open_.onClick = [this] { if (onOpen) onOpen(); };
        export_.onClick = [this] { if (onExport) onExport(); };
        more_.onClick = [this] { if (onMore) onMore(); };
        more_.setTooltip (ui::u8 ("이름 바꾸기 · 복제 · 삭제"));
    }

    std::function<void()> onOpen, onExport, onMore;
    juce::TextButton& openButton() { return open_; }
    juce::TextButton& exportButton() { return export_; }
    IconButton& moreButton() { return more_; }

    void setProject (const juce::File& f, const Session::ProjectInfo& info)
    {
        file_ = f;
        info_ = info;
        shot_ = thumbs::load (f);
        repaint();
    }

    bool isCompact() const { return getWidth() < 560; }
    bool hasPreview() const { return shot_.isValid(); }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        theme::drawCard (g, r, theme::raised, theme::corner::card);

        auto inner = getLocalBounds().reduced (theme::space::l);
        if (isCompact())
            inner.removeFromBottom (theme::size::control + theme::space::m);
        else
            inner.removeFromRight (buttonsWidth() + theme::space::l);

        // 미리 보기: 작업 화면 그림 (없으면 트랙 색 띠) + BPM
        auto strip = inner.removeFromLeft (juce::jmin (inner.getWidth() / 3, 240)).toFloat();
        thumbs::drawPreview (g, strip, shot_, info_, 10.0f);
        inner.removeFromLeft (theme::space::l);

        g.setColour (theme::textDim);
        g.setFont (theme::small (theme::type::label));
        auto text = inner;
        g.drawText (ui::u8 ("이어서 작업"), text.removeFromTop (18), juce::Justification::centredLeft, true);
        g.setColour (theme::text);
        g.setFont (theme::font (theme::type::headline, true));
        g.drawText (file_.getFileNameWithoutExtension(), text.removeFromTop (30), juce::Justification::centredLeft, true);
        text.removeFromTop (theme::space::xs);
        g.setColour (theme::textDim);
        g.setFont (theme::small (theme::type::label));
        juce::String meta;
        meta << ProjectCard::whenText (file_.getLastModificationTime()) << ui::u8 ("  ·  트랙 ") << info_.tracks;
        if (info_.bpm > 0.0)
            meta << ui::u8 ("  ·  ") << thumbs::bpmText (info_.bpm);
        g.drawText (meta, text.removeFromTop (18), juce::Justification::centredLeft, true);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (theme::space::l);
        if (isCompact())
        {
            auto row = r.removeFromBottom (theme::size::control);
            more_.setBounds (row.removeFromRight (theme::size::control));
            row.removeFromRight (theme::space::s);
            const auto w = (row.getWidth() - theme::space::s) / 2;
            open_.setBounds (row.removeFromLeft (w));
            row.removeFromLeft (theme::space::s);
            export_.setBounds (row);
            return;
        }
        auto col = r.removeFromRight (buttonsWidth()).withSizeKeepingCentre (buttonsWidth(), theme::size::control);
        more_.setBounds (col.removeFromRight (theme::size::control));
        col.removeFromRight (theme::space::s);
        export_.setBounds (col.removeFromRight (110));
        col.removeFromRight (theme::space::s);
        open_.setBounds (col);
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.mouseWasClicked() && onOpen)
            onOpen();
    }

private:
    static int buttonsWidth() { return 150 + theme::space::s + 110 + theme::space::s + theme::size::control; }

    juce::File file_;
    Session::ProjectInfo info_;
    juce::Image shot_;
    juce::TextButton open_ { ui::u8 ("이어서 하기") }, export_ { ui::u8 ("내보내기") };
    IconButton more_ { "More", icons::Kind::more };
};

/** 첫 화면 위쪽의 알림 카드: 한 가지 일과 그 단추. X 로 닫으면 다시 나오지 않는다. */
class NoticeCard : public juce::Component
{
public:
    /** closedFlag: 닫은 것을 적어 두는 설정의 이름 */
    NoticeCard (juce::Button& action, const char* closedFlag, bool accent) : action_ (action), closedFlag_ (closedFlag), accent_ (accent)
    {
        addAndMakeVisible (close_);
        close_.onClick = [this] { settings::setFlag (closedFlag_, true); if (onClose) onClose(); };
    }

    std::function<void()> onClose;
    juce::Button& closeButton() { return close_; }
    bool closed() const { return settings::flag (closedFlag_); }
    void setTexts (const juce::String& title, const juce::String& text) { title_ = title; text_ = text; repaint(); }

    /** 이 너비로 놓을 때의 높이. 글이 한 줄에 안 들어가면 줄을 바꾸고 단추를 아래로 내린다 (휴대폰에서 글이 잘리지 않게). */
    int heightFor (int width) const { return fitsInRow (width) ? rowHeight : words (width).bottom + theme::size::control + theme::space::l; }

    void paint (juce::Graphics& g) override
    {
        theme::drawCard (g, getLocalBounds().toFloat(), accent_ ? theme::primaryContainer : theme::raised, theme::corner::card);
        const auto w = words (getWidth());
        w.title.draw (g, w.titleArea);
        w.text.draw (g, w.textArea);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        close_.setBounds (r.reduced (theme::space::s, 0).removeFromRight (theme::size::touch).withSizeKeepingCentre (theme::size::touch, theme::size::touch));
        if (fitsInRow (getWidth()))
        {
            action_.setBounds (r.withTrimmedRight (theme::space::s + theme::size::touch).removeFromRight (actionWidth).withSizeKeepingCentre (actionWidth, theme::size::control));
            return;
        }
        close_.setTopRightPosition (getWidth() - theme::space::xs, theme::space::xs);
        action_.setBounds (r.reduced (theme::space::l).removeFromBottom (theme::size::control));
    }

private:
    static constexpr int rowHeight = 72, actionWidth = 104;

    struct Words
    {
        juce::TextLayout title, text;
        juce::Rectangle<float> titleArea, textArea;
        int bottom = 0;
    };

    juce::TextLayout laidOut (const juce::String& s, float size, bool bold, float width) const
    {
        juce::AttributedString a;
        a.append (s, theme::font (size, bold), accent_ ? theme::onPrimaryContainer : bold ? theme::text : theme::textDim);
        a.setLineSpacing (2.0f);
        juce::TextLayout l;
        l.createLayout (a, width);
        return l;
    }

    bool fitsInRow (int width) const
    {
        const auto room = (float) (width - theme::space::l - actionWidth - theme::size::touch - theme::space::s - theme::space::m);
        const auto one = [room] (const juce::TextLayout& l) { return l.getNumLines() <= 1 && l.getWidth() <= room; };
        return one (laidOut (title_, theme::type::title, true, room)) && one (laidOut (text_, theme::type::label, false, room));
    }

    Words words (int width) const
    {
        const auto row = fitsInRow (width);
        const auto left = (float) theme::space::l, gap = 4.0f;
        const auto titleWidth = (float) (width - theme::space::l - theme::size::touch - theme::space::xs - (row ? actionWidth : 0));
        const auto textWidth = row ? titleWidth : (float) (width - theme::space::l * 2);
        Words w;
        w.title = laidOut (title_, theme::type::title, true, titleWidth);
        w.text = laidOut (text_, theme::type::label, false, textWidth);
        const auto total = w.title.getHeight() + gap + w.text.getHeight();
        const auto top = row ? ((float) rowHeight - total) * 0.5f : (float) theme::space::l;
        w.titleArea = { left, top, titleWidth, w.title.getHeight() };
        w.textArea = { left, w.titleArea.getBottom() + gap, textWidth, w.text.getHeight() };
        w.bottom = juce::roundToInt (w.textArea.getBottom()) + theme::space::m;
        return w;
    }

    juce::Button& action_;
    const juce::String closedFlag_;
    const bool accent_;
    juce::String title_, text_;
    IconButton close_ { ui::u8 ("닫기"), icons::Kind::close };
};

/** 처음 켠 사람에게: 5분 만에 첫 곡을 만들어 보는 따라 하기로 이끈다. 한 번 해 보거나 닫으면 다시 나오지 않는다. */
class WelcomeCard : public NoticeCard
{
public:
    WelcomeCard() : NoticeCard (start_, "welcomeClosed", true)
    {
        ui::style (start_, ui::Variant::primary);
        addAndMakeVisible (start_);
        start_.onClick = [this] { if (onStart) onStart(); };
        setTexts (ui::u8 ("처음이세요?"), ui::u8 ("단추를 하나씩 따라 누르면 5분 만에 첫 곡이 나와요"));
    }

    std::function<void()> onStart;
    juce::Button& startButton() { return start_; }
    bool wanted() const { return ! closed() && ! guide::finished ("song"); }

private:
    juce::TextButton start_ { ui::u8 ("시작하기") };
};

/** 옛 Pulse 에 있는 곡을 가져온다: 가져올 곡이 있을 때만 나온다. */
class MoveInCard : public NoticeCard
{
public:
    MoveInCard() : NoticeCard (bring_, "moveInClosed", true)
    {
        addAndMakeVisible (bring_);
    }

    MoveInButton& button() { return bring_; }
    bool wanted() const { return ! closed() && (bring_.offer().songs > 0 || bring_.state() == MoveInButton::State::bringing); }
    void refresh()
    {
        if (const auto& o = bring_.offer(); o.songs > 0)
            setTexts (ui::u8 ("옛 Pulse 에 있던 곡 ") + juce::String (o.songs) + ui::u8 ("개를 가져올까요?"),
                      ui::u8 ("소리 · 프리셋 · 목소리도 함께 와요 (") + juce::File::descriptionOfSizeInBytes (o.bytes) + ")");
    }

private:
    MoveInButton bring_;
};

/** 옛 Pulse(공개판)에서: 새 Pulse 를 받아 옮겨 가게 한다. 새 앱이 올라와 있고 아직 안 깔았을 때만 나온다. */
class NewAppCard : public NoticeCard
{
public:
    NewAppCard() : NoticeCard (get_, "newAppClosed", true)
    {
        addAndMakeVisible (get_);
        setTexts (ui::u8 ("새 Pulse 가 나왔어요"), ui::u8 ("옆에 따로 깔려요. 곡은 새 앱이 그대로 가져가고, 깔아 둔 Windows 플러그인도 계속 써요"));
        get_.onInstalled = [this] { offered = false; if (onClose) onClose(); updater::open (updater::other); };
    }

    UpdateButton& button() { return get_; }
    bool offered = false;
    bool wanted() const { return offered && ! closed(); }

private:
    UpdateButton get_ { updater::other };
};

/** 첫 화면: 앱을 켜면 여기서 시작한다.
    위에서부터 이어서 작업 · 새로 만들기 (틀) · 모든 프로젝트 (찾기 · 정렬 · 카드). 프로젝트를 고르면 작업 화면으로 간다.
    작업 화면의 홈 단추(≡ 자리)나 뒤로 가기로 돌아온다 (돌아올 때 저장한다). */
class HomeScreen : public juce::Component
{
public:
    explicit HomeScreen (Session& s) : session_ (s)
    {
        setOpaque (true);

        title_.setText ("Pulse", juce::dontSendNotification);
        title_.setFont (theme::font (theme::type::headline, true));
        title_.setColour (juce::Label::textColourId, theme::text);
        addAndMakeVisible (title_);

        ui::style (guides_, ui::Variant::ghost);
        guides_.onClick = [this] { if (onGuides) onGuides(); };
        guides_.setTooltip (ui::u8 ("화면의 단추를 가리키며 한 걸음씩 알려 줘요"));
        addAndMakeVisible (guides_);
        welcome_.onStart = [this] { if (onFirstSong) onFirstSong(); };
        for (NoticeCard* card : { (NoticeCard*) &welcome_, (NoticeCard*) &moveIn_, (NoticeCard*) &newApp_ })
        {
            card->onClose = [this] { layoutBody(); };
            body_.addChildComponent (*card);
        }
        moveIn_.button().onChange = [this] { moveIn_.refresh(); layoutBody(); };
        moveIn_.button().onBrought = [this] { refresh(); };
        moveIn_.button().onMessage = newApp_.button().onMessage = [this] (const juce::String& text) { say (text); };
        ui::style (audio_, ui::Variant::ghost);
        audio_.onClick = [this] { if (onAudioSettings) onAudioSettings(); };
        settings_.onClick = [this] { if (onSettings) onSettings(); };
        settings_.setTooltip (ui::u8 ("설정"));
        addAndMakeVisible (audio_);
        addAndMakeVisible (settings_);

        view_.setViewedComponent (&body_, false);
        view_.setScrollBarsShown (true, false);
        view_.setScrollOnDragMode (juce::Viewport::ScrollOnDragMode::all);
        view_.setScrollBarThickness (6);
        addAndMakeVisible (view_);

        continue_.onOpen = [this] { enter(); };
        continue_.onExport = [this] { showExportMenu (continue_.exportButton()); };
        continue_.onMore = [this] { showCardMenu (session_.currentFile(), continue_.moreButton()); };
        body_.addAndMakeVisible (continue_);

        for (auto* l : { &newLabel_, &allLabel_ })
        {
            l->setFont (theme::font (theme::type::title, true));
            l->setColour (juce::Label::textColourId, theme::text);
            body_.addAndMakeVisible (*l);
        }
        newLabel_.setText (ui::u8 ("새로 만들기"), juce::dontSendNotification);

        const auto c = [] (int i) { return trackPaletteColour (i); };
        addTemplate (Session::ProjectTemplate::empty, ui::u8 ("빈 곡"), ui::u8 ("건반 트랙 하나로 시작"), {});
        addTemplate (Session::ProjectTemplate::beat, ui::u8 ("비트"), ui::u8 ("드럼 패드 · 베이스 · 건반"), { c (4), c (1), c (0) });
        addTemplate (Session::ProjectTemplate::band, ui::u8 ("밴드 반주"), ui::u8 ("Pulse Band 드러머 · 베이스 · 건반이 알아서 연주"), { c (4), c (1), c (2) });
        addTemplate (Session::ProjectTemplate::recording, ui::u8 ("녹음"), ui::u8 ("목소리·악기를 받을 오디오 트랙 + 건반"), { c (6), c (0) });
        addTemplate (Session::ProjectTemplate::demo, ui::u8 ("데모 곡"), ui::u8 ("바로 들어 보는 4트랙 예제"), { c (1), c (0), c (2), c (3) });
        addTemplate (Session::ProjectTemplate::canon, ui::u8 ("신스 데모 · 캐논"), ui::u8 ("파헬벨 캐논을 Pulse Wave 신스로 편곡한 5트랙 16마디"), { c (4), c (1), c (2), c (3), c (0) });
        {
            auto* t = tiles_.add (new TemplateTile (ui::u8 ("파일로 시작"), ui::u8 ("오디오 · 녹음 · 동영상 소리 · MIDI · DAWproject"), { c (5) }));
            t->onClick = [this] { startFromFile(); };
            body_.addAndMakeVisible (t);
        }

        search_.setTextToShowWhenEmpty (ui::u8 ("프로젝트 찾기"), theme::textDim);
        search_.setFont (theme::font (theme::type::body));
        search_.setIndents (theme::space::m, (theme::size::control - 18) / 2);
        search_.onTextChange = [this] { rebuild(); };
        search_.onFocus = [this] (bool f) { juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<HomeScreen> (this), f] { if (safe != nullptr) safe->searchFocusChanged (f); }); };
        body_.addAndMakeVisible (search_);
        sort_.onChange = [this] (int) { rebuild(); };
        body_.addAndMakeVisible (sort_);

        empty_.setText (ui::u8 ("찾는 프로젝트가 없어요"), juce::dontSendNotification);
        empty_.setFont (theme::small (theme::type::label));
        empty_.setColour (juce::Label::textColourId, theme::textDim);
        body_.addChildComponent (empty_);
    }

    /** 작업 화면으로 (프로젝트를 열었거나 만들었을 때). */
    std::function<void()> onEnter;
    std::function<void()> onSettings, onAudioSettings;
    /** 따라 하기 목록 · 첫 곡 따라 하기 시작 */
    std::function<void()> onGuides, onFirstSong;
    /** 이름 바꾸기 · 내보내기 같은 안쪽 화면 (MainComponent 가 겹침 화면으로 띄운다). */
    std::function<void (std::unique_ptr<ui::Sheet>)> showSheet;
    /** 다른 앱에서 공유한 파일로 새 곡을 연다 ('파일로 시작' 과 같은 길). after: 파일을 다 읽은 뒤 */
    void openFiles (std::vector<FileTransfer::Picked> files, std::function<void()> after)
    {
        if (! files.empty())
            startFromFile (std::move (files), std::move (after));
    }
    /** 짧은 알림. */
    std::function<void (const juce::String&)> notify;

    /** 목록을 다시 읽는다 (보일 때마다). */
    void refresh()
    {
        files_ = session_.listProjects();
        infos_.clear();
        for (auto& f : files_)
            infos_.push_back (Session::readProjectInfo (f));
        continue_.setProject (session_.currentFile(), Session::readProjectInfo (session_.currentFile()));
        allLabel_.setText (ui::u8 ("모든 프로젝트 (") + juce::String (files_.size()) + ")", juce::dontSendNotification);
        // 옛 Pulse 에 곡이 있는지: 앱을 켜고 한 번만 찾아본다 (그 뒤로는 설정에서)
        if (! edition::gplParts && ! std::exchange (lookedForOld_, true) && ! moveIn_.closed())
            moveIn_.button().look();
        rebuild();
    }

    /** 새 앱이 나와 있다 (공개판에서만): 카드를 보인다 */
    void offerNewApp()
    {
        newApp_.offered = true;
        if (getWidth() > 0)
            layoutBody();
    }

    // ---- 시험용 ----
    int numCards() const { return cards_.size(); }
    ProjectCard* card (int i) const { return cards_[i]; }
    int numTemplates() const { return tiles_.size(); }
    TemplateTile* templateTile (int i) const { return tiles_[i]; }
    ContinueCard& continueCard() { return continue_; }
    WelcomeCard& welcomeCard() { return welcome_; }
    MoveInCard& moveInCard() { return moveIn_; }
    NewAppCard& newAppCard() { return newApp_; }
    juce::Button& guidesButton() { return guides_; }
    juce::TextEditor& searchBox() { return search_; }
    ui::Segmented& sortControl() { return sort_; }
    juce::Viewport& viewport() { return view_; }

    void paint (juce::Graphics& g) override { g.fillAll (theme::background); }

    void resized() override
    {
        using namespace theme;
        auto r = getLocalBounds();
        const auto pad = narrow() ? space::l : space::xl;
        auto top = r.removeFromTop (size::header + space::s).reduced (pad, space::s);
        settings_.setBounds (top.removeFromRight (size::touch).withSizeKeepingCentre (size::touch, size::touch));
        top.removeFromRight (space::xs);
        audio_.setBounds (top.removeFromRight (80).withSizeKeepingCentre (80, size::control));
        guides_.setBounds (top.removeFromRight (104).withSizeKeepingCentre (104, size::control));
        title_.setBounds (top);
        view_.setBounds (r);
        layoutBody();
    }

private:
    bool narrow() const { return getWidth() < 600; }

    void addTemplate (Session::ProjectTemplate kind, const juce::String& title, const juce::String& caption, juce::Array<juce::Colour> rows)
    {
        auto* t = tiles_.add (new TemplateTile (title, caption, std::move (rows)));
        t->onClick = [this, kind] { create (kind); };
        body_.addAndMakeVisible (t);
    }

    void layoutBody()
    {
        using namespace theme;
        const auto pad = narrow() ? space::l : space::xl;
        const auto width = juce::jmax (1, view_.getWidth() - view_.getScrollBarThickness());
        const auto inner = width - pad * 2;
        int y = space::s;

        // 알림 카드는 한 번에 하나만: 옮길 곡이 있으면 그것부터
        const std::pair<NoticeCard*, bool> cards[] = { { &moveIn_, moveIn_.wanted() }, { &newApp_, newApp_.wanted() }, { &welcome_, welcome_.wanted() } };
        auto shown = false;
        for (const auto& [card, wanted] : cards)
        {
            card->setVisible (wanted && ! shown);
            if (! card->isVisible())
                continue;
            shown = true;
            const auto h = card->heightFor (inner);
            card->setBounds (pad, y, inner, h);
            card->resized(); // 글만 바뀌어도 단추의 자리가 달라진다
            y += h + space::m;
        }

        const auto continueH = narrow() ? 168 : 120;
        continue_.setBounds (pad, y, inner, continueH);
        y += continueH + space::xl;

        newLabel_.setBounds (pad, y, inner, 24);
        y += 24 + space::s;
        // 틀 칸: 들어가는 만큼 한 줄에, 여러 줄이면 줄마다 고르게 (일곱이면 4 + 3, 끝줄에 하나만 남지 않게)
        const auto maxCols = juce::jlimit (2, tiles_.size(), (inner + space::m) / (150 + space::m));
        const auto rows = (tiles_.size() + maxCols - 1) / maxCols;
        const auto cols = juce::jmax (2, (tiles_.size() + rows - 1) / rows);
        const auto tileW = (inner - space::m * (cols - 1)) / cols;
        const auto tileH = 128;
        for (int i = 0; i < tiles_.size(); ++i)
            tiles_[i]->setBounds (pad + (i % cols) * (tileW + space::m), y + (i / cols) * (tileH + space::m), tileW, tileH);
        y += ((tiles_.size() + cols - 1) / cols) * (tileH + space::m) + space::l;

        allLabel_.setBounds (pad, y, inner, 24);
        y += 24 + space::s;
        if (narrow())
        {
            search_.setBounds (pad, y, inner, size::control);
            y += size::control + space::s;
            sort_.setBounds (pad, y, juce::jmin (inner, 220), size::compact);
            y += size::compact + space::m;
        }
        else
        {
            sort_.setBounds (pad + inner - 160, y, 160, size::control);
            search_.setBounds (pad, y, juce::jmin (420, inner - 160 - space::m), size::control);
            y += size::control + space::m;
        }

        const auto cardCols = juce::jmax (1, (inner + space::m) / (200 + space::m));
        const auto cardW = (inner - space::m * (cardCols - 1)) / cardCols;
        const auto cardH = 140;
        for (int i = 0; i < cards_.size(); ++i)
            cards_[i]->setBounds (pad + (i % cardCols) * (cardW + space::m), y + (i / cardCols) * (cardH + space::m), cardW, cardH);
        empty_.setVisible (cards_.isEmpty());
        empty_.setBounds (pad, y, inner, size::row);
        y += cards_.isEmpty() ? size::row : ((cards_.size() + cardCols - 1) / cardCols) * (cardH + space::m);

        // 찾기 칸을 누른 동안은 아래에 화면 키보드만큼 자리를 둬 칸을 키보드 위로 올릴 수 있게
        const auto keyboardRoom = searchFocused_ ? view_.getHeight() : 0;
        body_.setSize (width, juce::jmax (view_.getHeight(), y + space::xl + keyboardRoom));
    }

public:
    /** 화면 키보드가 있는 기기: 찾기 칸을 누르면 칸을 화면 위쪽으로 올린다 (키보드가 아래 반을 덮어 칸이 가려졌다). */
    bool liftSearchForKeyboard =
       #if JUCE_ANDROID || JUCE_IOS
        true;
       #else
        false;
       #endif

    void searchFocusChanged (bool focused)
    {
        if (! liftSearchForKeyboard || focused == searchFocused_)
            return;
        searchFocused_ = focused;
        layoutBody();
        if (focused)
            view_.setViewPosition (0, juce::jmax (0, allLabel_.getY() - theme::space::s));
    }
private:

    void rebuild()
    {
        cards_.clear();
        const auto query = search_.getText().trim();
        juce::Array<int> order;
        for (int i = 0; i < files_.size(); ++i)
            if (query.isEmpty() || files_[i].getFileNameWithoutExtension().containsIgnoreCase (query))
                order.add (i);
        if (sort_.selected() == 1)
            std::sort (order.begin(), order.end(), [this] (int a, int b)
            {
                return files_[a].getFileNameWithoutExtension().compareNatural (files_[b].getFileNameWithoutExtension()) < 0;
            });

        for (auto i : order)
        {
            auto* c = cards_.add (new ProjectCard (files_[i], infos_[(size_t) i], files_[i] == session_.currentFile()));
            // 카드의 손가락 처리 도중에 목록을 다시 만들면 그 카드가 지워지므로, 처리가 끝난 다음에 한다
            c->onOpen = [this] (ProjectCard& card)
            {
                juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<HomeScreen> (this), f = card.file()]
                                                 { if (safe) safe->open (f); });
            };
            c->onMore = [this] (ProjectCard& card) { showCardMenu (card.file(), card.moreButton()); };
            body_.addAndMakeVisible (c);
        }
        if (getWidth() > 0)
            layoutBody();
    }

    void enter()
    {
        if (onEnter)
            onEnter();
    }

    void open (const juce::File& f)
    {
        if (f == session_.currentFile() || session_.open (f))
        {
            enter();
            say (session_.takeRecoveryMessage()); // 백업으로 되살렸거나, 이 앱에 없는 악기를 바꿨으면
        }
        else
            say (ui::u8 ("파일을 열지 못했어요."));
    }

    void create (Session::ProjectTemplate kind)
    {
        session_.newProject (kind);
        enter();
    }

    /** 파일로 시작: 오디오 · 휴대폰 녹음 · 동영상 소리 · MIDI · LMMS 는 새 곡에 넣고, 다른 DAW 의 곡(DAWproject)은 그대로 연다.
        종류는 파일을 보고 안다. 고르기를 취소하면 아무것도 바뀌지 않는다.
        given: 이미 정해진 파일 (다른 앱에서 공유). after 는 읽기를 마친 뒤 한 번 (임시 파일 치우기). */
    void startFromFile (std::vector<FileTransfer::Picked> given = {}, std::function<void()> after = {})
    {
        const auto previous = session_.currentFile();
        auto made = std::make_shared<juce::File>();
        // 파일을 고른 다음에 빈 곡을 만든다 (고르기를 취소하면 아무것도 바뀌지 않는다)
        transfer_.beforeUse = [this, made]
        {
            session_.newProject (Session::ProjectTemplate::empty);
            *made = session_.currentFile();
            for (auto* t : session_.tracks()) // 기본 건반 트랙은 지운다 (파일에서 트랙이 들어온다)
                session_.deleteTrack (*t);
            session_.undoManager().clearUndoHistory();
        };
        auto done = [this, previous, made, after] (bool ok, const juce::String& message)
        {
            if (after)
                after();
            if (ok)
            {
                session_.save();
                // 곡 이름은 첫 파일의 이름으로 ("Untitled 7" 이 쌓이지 않게). 같은 이름이 있으면 번호를 붙인다
                if (const auto name = transfer_.firstName(); name.isNotEmpty() && session_.currentFile() == *made)
                    for (int i = 1; i < 100; ++i)
                        if (session_.renameProject (session_.currentFile(), i == 1 ? name : name + " " + juce::String (i)))
                            break;
                enter();
                say (message);
                return;
            }
            // 못 넣었으면 원래 곡으로 돌아가고 만든 빈 곡을 지운다
            if (previous.existsAsFile() && *made != juce::File() && session_.open (previous))
                session_.deleteProject (*made);
            refresh();
            say (message);
        };
        if (given.empty())
            transfer_.importFiles (0.0, done);
        else
            transfer_.importPicked (std::move (given), 0.0, done);
    }

    void showCardMenu (const juce::File& f, juce::Component& target)
    {
        juce::PopupMenu m;
        m.addSectionHeader (f.getFileNameWithoutExtension());
        m.addItem (ui::u8 ("열기"), [this, f] { open (f); });
        m.addItem (ui::u8 ("이름 바꾸기…"), [this, f] { rename (f); });
        m.addItem (ui::u8 ("복제"), [this, f]
        {
            const auto copy = session_.duplicateProject (f);
            if (copy.existsAsFile())
                thumbs::copy (f, copy, false);
            refresh();
            say (copy.existsAsFile() ? copy.getFileNameWithoutExtension() + ui::u8 (" 을(를) 만들었어요.") : ui::u8 ("복제하지 못했어요."));
        });
        m.addSeparator();
        m.addItem (ui::u8 ("삭제…"), [this, f] { confirmDelete (f); });
        ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (&target).withStandardItemHeight (theme::size::row));
    }

    void rename (const juce::File& f)
    {
        auto page = std::make_unique<ProjectRenamePage> (f.getFileNameWithoutExtension());
        auto* p = page.get();
        auto sheet = std::make_unique<ui::Sheet> (ui::u8 ("이름 바꾸기"), std::move (page));
        auto* s = sheet.get();
        sheet->setAction (ui::u8 ("완료"), [this, f, p, s]
        {
            const auto target = f.getSiblingFile (juce::File::createLegalFileName (p->text().trim()) + f.getFileExtension());
            const auto ok = session_.renameProject (f, p->text());
            if (ok && target != f && target.existsAsFile())
                thumbs::copy (f, target, true);
            s->close();
            refresh();
            say (ok ? ui::u8 ("이름을 바꿨어요.") : ui::u8 ("같은 이름의 프로젝트가 이미 있어요."));
        });
        if (showSheet)
            showSheet (std::move (sheet));
    }

    void confirmDelete (const juce::File& f)
    {
        juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                          .withIconType (juce::MessageBoxIconType::WarningIcon)
                                          .withTitle (ui::u8 ("프로젝트 삭제"))
                                          .withMessage (f.getFileNameWithoutExtension() + ui::u8 (" 을(를) 지울까요? 되돌릴 수 없어요."))
                                          .withButton (ui::u8 ("삭제"), 1)
                                          .withButton (ui::u8 ("취소"), 0)
                                          .withAssociatedComponent (this),
                                      [safe = juce::Component::SafePointer<HomeScreen> (this), f] (int result)
                                      {
                                          if (safe != nullptr && result == 1)
                                              safe->deleteProject (f);
                                      });
    }

    void deleteProject (const juce::File& f)
    {
        // 열려 있는 곡이면 먼저 다른 곡을 연다 (가장 최근 것, 없으면 빈 곡을 만든다)
        if (f == session_.currentFile())
        {
            bool moved = false;
            for (auto& other : session_.listProjects())
                if (other != f && session_.open (other))
                {
                    moved = true;
                    break;
                }
            if (! moved)
                session_.newProject (Session::ProjectTemplate::empty);
        }
        const auto ok = session_.deleteProject (f);
        refresh();
        say (ok ? ui::u8 ("삭제했어요.") : ui::u8 ("지우지 못했어요."));
    }

    void showExportMenu (juce::Component& target)
    {
        juce::PopupMenu m;
        m.addItem (ui::u8 ("오디오 (WAV · FLAC · OGG · 스템)…"), [this] { showExportPage(); });
        m.addItem (ui::u8 ("MIDI 파일 (모든 트랙)…"), [this] { transfer_.exportMidi (nullptr, [this] (bool, const juce::String& msg) { say (msg); }); });
        juce::PopupMenu song;
        transfer_.addScoreItems (song, {}, [this] (bool, const juce::String& msg) { say (msg); });
        m.addSubMenu (ui::u8 ("노래 파일 (음과 가사)"), song);
        m.addSectionHeader (ui::u8 ("다른 DAW로"));
        m.addItem (ui::u8 ("DAWproject (Bitwig · Studio One · Cubase)…"), [this] { transfer_.exportForDaw (false, [this] (bool, const juce::String& msg) { say (msg); }); });
        m.addItem (ui::u8 ("Reaper 프로젝트 (.rpp + 오디오)…"), [this] { transfer_.exportForDaw (true, [this] (bool, const juce::String& msg) { say (msg); }); });
        ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (&target).withStandardItemHeight (theme::size::row));
    }

    void showExportPage()
    {
        auto page = std::make_unique<ExportPage> (notices::forSession (session_));
        auto* p = page.get();
        auto sheet = std::make_unique<ui::Sheet> (ui::u8 ("오디오 내보내기"), std::move (page));
        auto* s = sheet.get();
        p->onShowNotices = [s] (const std::vector<notices::Item>& items)
        {
            s->push (ui::u8 ("악기 라이선스 고지"), std::make_unique<notices::NoticePage> (items));
        };
        sheet->setAction (ui::u8 ("내보내기"), [this, p, s]
        {
            const auto o = p->chosen();
            const auto stems = p->stems();
            s->close();
            transfer_.exportAudio (o, stems, [this] (bool, const juce::String& msg) { say (msg); });
        });
        if (showSheet)
            showSheet (std::move (sheet));
    }

    void say (const juce::String& message)
    {
        if (notify && message.isNotEmpty())
            notify (message);
    }

    Session& session_;
    juce::Label title_;
    juce::TextButton audio_ { ui::u8 ("오디오") }, guides_ { ui::u8 ("따라 하기") };
    WelcomeCard welcome_;
    MoveInCard moveIn_;
    NewAppCard newApp_;
    bool lookedForOld_ = false;
    IconButton settings_ { "Settings", icons::Kind::settings };
    juce::Viewport view_;
    juce::Component body_;
    ContinueCard continue_;
    juce::Label newLabel_, allLabel_, empty_;
    juce::OwnedArray<TemplateTile> tiles_;
    struct SearchBox : juce::TextEditor
    {
        std::function<void (bool)> onFocus;
        void focusGained (FocusChangeType t) override { juce::TextEditor::focusGained (t); if (onFocus) onFocus (true); }
        void focusLost (FocusChangeType t) override { juce::TextEditor::focusLost (t); if (onFocus) onFocus (false); }
    };
    SearchBox search_;
    bool searchFocused_ = false;
    ui::Segmented sort_ { juce::StringArray { juce::String::fromUTF8 ("최근"), juce::String::fromUTF8 ("이름") } };
    juce::Array<juce::File> files_;
    std::vector<Session::ProjectInfo> infos_;
    juce::OwnedArray<ProjectCard> cards_;
    FileTransfer transfer_ { session_ };
};

} // namespace pd
