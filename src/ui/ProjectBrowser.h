#pragma once

#include "MasteringPage.h"

#include <juce_audio_utils/juce_audio_utils.h>
#include "../engine/Session.h"
#include "AppSettings.h"
#include "Components.h"
#include "Haptics.h"
#include "FileTransfer.h"
#include "LicenceNotices.h"

namespace pd
{

/** 프로젝트 미리 보기: 첫 화면으로 나갈 때 작업 화면(트랙 · 리전)을 찍어 둔 그림. Cache/Thumbnails 에 프로젝트 경로별로. */
namespace thumbs
{
inline juce::File fileFor (const juce::File& project)
{
    return folders::cache().getChildFile ("Thumbnails").getChildFile (juce::String::toHexString (project.getFullPathName().hashCode64()) + ".jpg");
}

inline void save (const juce::File& project, const juce::Image& shot)
{
    if (! shot.isValid() || project == juce::File())
        return;
    // 카드 크기면 충분 (가로 560): 가볍게
    const auto w = juce::jmin (560, shot.getWidth());
    const auto small = shot.rescaled (w, juce::jmax (1, shot.getHeight() * w / shot.getWidth()), juce::Graphics::mediumResamplingQuality);
    const auto f = fileFor (project);
    f.getParentDirectory().createDirectory();
    juce::JPEGImageFormat jpeg;
    jpeg.setQuality (0.82f);
    const auto tmp = f.getSiblingFile (f.getFileName() + ".tmp");
    if (auto out = tmp.createOutputStream(); out != nullptr && out->openedOk())
    {
        const auto ok = jpeg.writeImageToStream (small, *out);
        out.reset();
        if (ok)
            tmp.moveFileTo (f);
    }
    tmp.deleteFile();
}

inline juce::Image load (const juce::File& project)
{
    const auto f = fileFor (project);
    return f.existsAsFile() ? juce::ImageFileFormat::loadFrom (f) : juce::Image();
}

/** 이름 바꾸기 · 복제: 그림도 따라간다. */
inline void copy (const juce::File& from, const juce::File& to, bool move)
{
    const auto a = fileFor (from), b = fileFor (to);
    if (a.existsAsFile())
        move ? (void) a.moveFileTo (b) : (void) a.copyFileTo (b);
}

inline juce::String bpmText (double bpm)
{
    const auto whole = std::abs (bpm - std::round (bpm)) < 0.05;
    return (whole ? juce::String (juce::roundToInt (bpm)) : juce::String (bpm, 1)) + " BPM";
}

/** 미리 보기 그림 (없으면 트랙 색 띠) + 왼쪽 위 BPM 딱지. */
inline void drawPreview (juce::Graphics& g, juce::Rectangle<float> r, const juce::Image& shot, const Session::ProjectInfo& info, float corner)
{
    if (shot.isValid())
    {
        juce::Graphics::ScopedSaveState state (g);
        juce::Path clip;
        clip.addRoundedRectangle (r, corner);
        g.reduceClipRegion (clip);
        g.setColour (theme::editorBack);
        g.fillRect (r);
        g.drawImage (shot, r, juce::RectanglePlacement::xLeft | juce::RectanglePlacement::yTop | juce::RectanglePlacement::fillDestination);
    }
    else
    {
        const auto n = juce::jmin (8, info.colours.size());
        if (n == 0)
        {
            g.setColour (theme::lineStrong);
            g.fillRoundedRectangle (r.withHeight (4.0f).withY (r.getBottom() - 4.0f), 2.0f);
        }
        for (int i = 0; i < n; ++i)
        {
            const auto w = r.getWidth() / (float) n;
            const auto h = r.getHeight() * (0.45f + 0.55f * (float) ((i * 37 + 11) % 10) / 10.0f);
            g.setColour (info.colours[i]);
            g.fillRoundedRectangle (r.getX() + w * (float) i + 1.0f, r.getBottom() - h, w - 2.0f, h, 2.0f);
        }
    }
    if (info.bpm > 0.0)
    {
        const auto text = bpmText (info.bpm);
        const auto font = theme::font (theme::type::caption, true);
        const auto tw = juce::GlyphArrangement::getStringWidth (font, text) + 14.0f;
        const auto chip = juce::Rectangle<float> (r.getRight() - 6.0f - tw, r.getBottom() - 26.0f, tw, 20.0f); // 오른쪽 아래 (트랙 이름을 가리지 않게)
        g.setColour (theme::surface.withAlpha (0.88f));
        g.fillRoundedRectangle (chip, 10.0f);
        g.setColour (theme::text);
        g.setFont (font);
        g.drawText (text, chip, juce::Justification::centred, false);
    }
}
} // namespace thumbs

/** 프로젝트 이름 바꾸기 페이지 (시트 안): 입력칸 하나. */
struct ProjectRenamePage : public juce::Component, public ui::SheetContent
{
    explicit ProjectRenamePage (const juce::String& name)
    {
        editor.setText (name, false);
        editor.setFont (theme::font (theme::type::body));
        editor.setIndents (theme::space::m, (theme::size::control - 18) / 2);
        editor.setSelectAllWhenFocused (true);
        addAndMakeVisible (editor);
    }
    juce::String text() const { return editor.getText(); }
    int preferredHeight (int) override { return theme::size::control + theme::space::xxl * 2; }
    int preferredWidth() override { return 440; } // 입력칸 하나: 큰 창 대신 이름 길이에 맞는 작은 창
    void resized() override { editor.setBounds (getLocalBounds().reduced (theme::space::l, theme::space::xl).withHeight (theme::size::control)); }
    void visibilityChanged() override { if (isShowing()) editor.grabKeyboardFocus(); }
    juce::TextEditor editor;
};

/** 프로젝트 카드 하나: 톡 = 바로 열기, 꾹 누르기·⋯ = 이름 바꾸기·복제·삭제. */
class ProjectCard : public juce::Component, private juce::Timer
{
public:
    ProjectCard (const juce::File& f, const Session::ProjectInfo& info, bool current)
        : file_ (f), info_ (info), current_ (current), shot_ (thumbs::load (f))
    {
        more_.setButtonText (juce::String::fromUTF8 ("⋯"));
        ui::style (more_, ui::Variant::ghost);
        more_.onClick = [this] { if (onMore) onMore (*this); };
        addAndMakeVisible (more_);
        setWantsKeyboardFocus (false);
    }

    std::function<void (ProjectCard&)> onOpen, onMore;
    const juce::File& file() const { return file_; }
    bool isCurrent() const { return current_; }
    juce::TextButton& moreButton() { return more_; }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        theme::drawCard (g, r, pressed_ ? theme::raisedHi : theme::raised, theme::corner::card,
                         current_ ? theme::text.withAlpha (0.7f) : juce::Colours::transparentBlack);

        // 미리 보기: 작업 화면 그림 (없으면 트랙 색 띠) + BPM
        auto strip = r.removeFromTop (r.getHeight() * 0.5f).reduced ((float) theme::space::s, (float) theme::space::s);
        thumbs::drawPreview (g, strip, shot_, info_, 8.0f);

        auto text = r.reduced ((float) theme::space::m, (float) theme::space::xs).toNearestInt();
        text.removeFromRight (theme::size::touch - theme::space::s); // ⋯ 자리
        g.setColour (theme::text);
        g.setFont (theme::font (theme::type::body, true));
        g.drawText (file_.getFileNameWithoutExtension(), text.removeFromTop (theme::space::xl), juce::Justification::centredLeft, true);

        g.setColour (theme::textDim);
        g.setFont (theme::small (theme::type::caption));
        juce::String meta;
        if (current_)
            meta << juce::String::fromUTF8 ("열려 있음  ·  ");
        meta << whenText (file_.getLastModificationTime());
        g.drawText (meta, text.removeFromTop (theme::space::l + theme::space::xxs), juce::Justification::centredLeft, true);
        juce::String detail;
        detail << juce::String::fromUTF8 ("트랙 ") << info_.tracks;
        g.drawText (detail, text.removeFromTop (theme::space::l + theme::space::xxs), juce::Justification::centredLeft, true);
    }

    void resized() override
    {
        more_.setBounds (getLocalBounds().removeFromBottom (theme::size::touch).removeFromRight (theme::size::touch));
    }

    void mouseDown (const juce::MouseEvent&) override
    {
        pressed_ = true;
        longPressed_ = false;
        repaint();
        startTimer (500);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (e.getDistanceFromDragStart() > 10) // 스크롤로 보고 취소
            cancelPress();
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        const auto wasPressed = pressed_;
        cancelPress();
        if (wasPressed && ! longPressed_ && getLocalBounds().contains (e.getPosition()) && onOpen)
            onOpen (*this);
    }

    static juce::String whenText (juce::Time t)
    {
        const auto now = juce::Time::getCurrentTime();
        const auto days = (int) ((now.toMilliseconds() - t.toMilliseconds()) / (24LL * 3600 * 1000));
        if (t.getYear() == now.getYear() && t.getDayOfYear() == now.getDayOfYear())
            return juce::String::fromUTF8 ("오늘 ") + t.formatted ("%H:%M");
        if (days < 2)
            return juce::String::fromUTF8 ("어제 ") + t.formatted ("%H:%M");
        return t.formatted ("%Y-%m-%d");
    }

private:
    void timerCallback() override
    {
        stopTimer();
        if (pressed_)
        {
            longPressed_ = true;
            pressed_ = false;
            haptics::heavy();
            repaint();
            if (onMore)
                onMore (*this);
        }
    }

    void cancelPress()
    {
        stopTimer();
        if (pressed_)
        {
            pressed_ = false;
            repaint();
        }
    }

    juce::File file_;
    Session::ProjectInfo info_;
    bool current_;
    juce::Image shot_;
    bool pressed_ = false, longPressed_ = false;
    juce::TextButton more_;
};

/** 프로젝트 홈 (시트 안). 안드로이드에는 PC 같은 파일 탐색기가 없으니 여기서 다 한다:
    카드 톡 = 바로 열기, 꾹 = 이름 바꾸기·복제·삭제, 위에서 새로 만들기·찾기·정렬,
    아래에서 지금 프로젝트 저장·가져오기·내보내기. */
/** 오디오 내보내기 설정 페이지 (시트 안). */
class ExportPage : public ui::FormList
{
public:
    /** used: 이 곡에 쓰인 악기 고지 (내보내기 화면 아래에 접어서, 샘플 라이브러리면 한 줄 안내). */
    explicit ExportPage (std::vector<notices::Item> used = {}, bool withVideo = false) : used_ (std::move (used)), withVideo_ (withVideo && Session::canExport (Session::ExportOptions::Format::mp4)), format_ (formatNames())
    {
        addSection (ui::u8 ("무엇을"));
        addRow (ui::u8 ("범위"), what_, 300);
        addSection (ui::u8 ("파일"));
        format_.onChange = [this] (int) { updateEnabled(); };
        addRow (ui::u8 ("형식"), format_, withVideo_ ? 420 : 340, withVideo_ ? ui::u8 ("영상 MP4 는 붙여 둔 영상의 그림은 그대로 두고 소리만 이 곡으로 바꿔요") : Session::canExport (Session::ExportOptions::Format::m4a)
                                                   ? ui::u8 ("M4A 메신저 · 휴대폰용 작은 파일 · WAV·AIFF 무손실 · FLAC 무손실 압축 · OGG")
                                                   : ui::u8 ("WAV·AIFF 무손실 · FLAC 무손실 압축 · OGG 작은 파일"));
        bits_.setSelected (1);
        addRow (ui::u8 ("비트"), bits_, 220);
        addRow (ui::u8 ("샘플레이트"), rate_, 300);
        addSection (ui::u8 ("소리"));
        addRow (ui::u8 ("노멀라이즈"), normalise_, 60, ui::u8 ("가장 큰 소리를 -0.3 dB에 맞춰요"));
        tail_.setValue (2);
        addRow (ui::u8 ("끝 여유"), tail_, 160, ui::u8 ("리버브·딜레이 꼬리 (초)"));

        if (! used_.empty())
        {
            addSection (ui::u8 ("이 곡에 쓰인 악기"));
            juce::StringArray names;
            for (auto& i : used_)
                names.add (i.title + " (" + i.licence + ")");
            const auto line = notices::sampleLine (used_);
            noticeButton_.setButtonText (line.isNotEmpty() ? line + ui::u8 (" · 고지 보기") : ui::u8 ("고지 보기"));
            ui::style (noticeButton_, line.isNotEmpty() ? ui::Variant::secondary : ui::Variant::ghost);
            noticeButton_.onClick = [this] { if (onShowNotices) onShowNotices (used_); };
            addRow (ui::u8 ("라이선스"), noticeButton_, 320, names.joinIntoString (juce::String::fromUTF8 (" · ")));
        }
        // 지난번에 내보낸 대로 시작한다 (같은 형식을 매번 다시 고르지 않게). 범위는 곡마다 다르니 늘 '곡 전체'
        if (const auto last = settings::lastExport(); last.size() == 4)
        {
            if (const auto f = formatNames().indexOf (last[0]); f >= 0 && ! withVideo_) // 영상을 붙인 곡은 영상부터 권한다
                format_.setSelected (f);
            bits_.setSelected (juce::jlimit (0, 2, last[1].getIntValue()));
            rate_.setSelected (juce::jlimit (0, 3, last[2].getIntValue()));
            normalise_.setToggleState (last[3].getIntValue() != 0, juce::dontSendNotification);
        }
        updateEnabled();
    }

    /** 이 설정으로 내보낸다: 다음에도 이대로 시작하게 적어 두고 돌려준다 */
    Session::ExportOptions chosen() const
    {
        settings::setLastExport ({ formatNames()[format_.selected()], juce::String (bits_.selected()), juce::String (rate_.selected()), normalise_.getToggleState() ? "1" : "0" });
        return options();
    }

    std::function<void (const std::vector<notices::Item>&)> onShowNotices;
    const std::vector<notices::Item>& usedInstruments() const { return used_; }
    juce::TextButton& noticeButton() { return noticeButton_; }

    Session::ExportOptions options() const
    {
        Session::ExportOptions o;
        o.format = formatAt (format_.selected());
        o.bitDepth = bits_.selected() == 0 ? 16 : bits_.selected() == 1 ? 24 : 32;
        o.sampleRate = rate_.selected() == 0 ? 0.0 : rate_.selected() == 1 ? 44100.0 : rate_.selected() == 2 ? 48000.0 : 96000.0;
        o.loopOnly = what_.selected() == 1;
        o.normalise = normalise_.getToggleState();
        o.tailSeconds = what_.selected() == 1 ? 0.0 : (double) tail_.value();
        return o;
    }
    bool stems() const { return what_.selected() == 2; }

    ui::Segmented& whatControl() { return what_; }
    ui::Segmented& formatControl() { return format_; }

private:
    void updateEnabled()
    {
        // 영상에 입힐 때는 영상이 놓인 만큼 통째로
        const auto film = formatAt (format_.selected()) == Session::ExportOptions::Format::mp4;
        what_.setEnabled (! film);
        tail_.setEnabled (! film);
        rate_.setEnabled (! film);
        if (film && what_.selected() != 0)
            what_.setSelected (0);
        // OGG · M4A 는 비트 깊이가 없고, FLAC은 24비트까지
        using F = Session::ExportOptions::Format;
        const auto f = formatAt (format_.selected());
        bits_.setEnabled (f != F::ogg && f != F::m4a && f != F::mp4);
        if (f == F::flac && bits_.selected() == 2)
            bits_.setSelected (1);
    }

    /** 고를 수 있는 형식. M4A 는 휴대폰의 코덱이 있을 때만 (메신저 · 휴대폰에서 바로 들리는 작은 파일) */
    juce::StringArray formatNames() const
    {
        juce::StringArray names { "WAV", "FLAC", "OGG", "AIFF" };
        if (Session::canExport (Session::ExportOptions::Format::m4a))
            names.insert (1, "M4A");
        if (withVideo_)
            names.insert (0, ui::u8 ("영상 MP4"));
        return names;
    }
    Session::ExportOptions::Format formatAt (int i) const
    {
        using F = Session::ExportOptions::Format;
        const auto name = formatNames()[i];
        return name.endsWith ("MP4") ? F::mp4 : name == "M4A" ? F::m4a : name == "FLAC" ? F::flac : name == "OGG" ? F::ogg : name == "AIFF" ? F::aiff : F::wav;
    }

    std::vector<notices::Item> used_;
    const bool withVideo_; // 영상을 붙인 곡: 그 영상에 입혀 내보낼 수 있다
    ui::Segmented what_ { juce::StringArray { juce::String::fromUTF8 ("곡 전체"), juce::String::fromUTF8 ("루프 구간"), juce::String::fromUTF8 ("트랙별") } };
    ui::Segmented format_;
    ui::Segmented bits_ { juce::StringArray { "16", "24", "32" } };
    ui::Segmented rate_ { juce::StringArray { juce::String::fromUTF8 ("장치"), "44.1k", "48k", "96k" } };
    ui::Toggle normalise_;
    ui::Stepper tail_ { 0, 10, [] (int v) { return juce::String (v) + juce::String::fromUTF8 ("초"); } };
    juce::TextButton noticeButton_;
};

class ProjectBrowser : public juce::Component, public ui::SheetContent
{
public:
    explicit ProjectBrowser (Session& s) : session_ (s)
    {
        search_.setTextToShowWhenEmpty (ui::u8 ("프로젝트 찾기"), theme::textDim);
        search_.setFont (theme::font (theme::type::body));
        search_.setIndents (theme::space::m, (theme::size::control - 18) / 2);
        search_.onTextChange = [this] { rebuild(); };
        addAndMakeVisible (search_);

        sort_.onChange = [this] (int) { rebuild(); };
        addAndMakeVisible (sort_);

        ui::style (new_, ui::Variant::primary);
        new_.onClick = [this] { session_.newProject (false); finish(); };
        ui::style (demo_, ui::Variant::secondary);
        demo_.onClick = [this] { session_.newProject (true); finish(); };
        addAndMakeVisible (new_);
        addAndMakeVisible (demo_);

        view_.setViewedComponent (&grid_, false);
        view_.setScrollBarsShown (true, false);
        view_.setScrollOnDragMode (juce::Viewport::ScrollOnDragMode::all);
        view_.setScrollBarThickness (6);
        addAndMakeVisible (view_);

        for (auto* b : { &save_, &import_, &export_, &audio_ })
        {
            ui::style (*b, ui::Variant::secondary);
            addAndMakeVisible (*b);
        }
        save_.onClick = [this] { done (session_.save() ? ui::u8 ("저장했어요.") : ui::u8 ("저장하지 못했어요.")); };
        import_.onClick = [this] { importFiles(); };
        export_.onClick = [this] { showExportMenu(); };
        audio_.onClick = [this] { if (onAudioSettings) onAudioSettings(); };

        status_.setFont (theme::font (theme::type::label));
        status_.setColour (juce::Label::textColourId, theme::textDim);
        addAndMakeVisible (status_);
    }

    /** 오디오 설정을 연다 (MainComponent가 시트 안쪽 페이지로 연결). */
    std::function<void()> onAudioSettings;
    /** 프로젝트를 열었거나 새로 만들었을 때 (시트를 닫는다). */
    std::function<void()> onClose;
    /** 이름 바꾸기처럼 안쪽 페이지가 필요할 때 시트에 쌓는다. */
    ui::Sheet* sheet = nullptr;

    int preferredHeight (int) override { return 2000; } // 넓은 시트: 화면 높이만큼

    void refresh()
    {
        files_ = session_.listProjects();
        infos_.clear();
        for (auto& f : files_)
            infos_.push_back (Session::readProjectInfo (f));
        status_.setText (ui::u8 ("지금 프로젝트: ") + session_.projectName(), juce::dontSendNotification);
        rebuild();
    }

    int numCards() const { return cards_.size(); }
    ProjectCard* card (int i) const { return cards_[i]; }
    ui::Segmented& sortControl() { return sort_; }
    juce::TextEditor& searchBox() { return search_; }
    juce::TextButton& newButton() { return new_; }

    void resized() override
    {
        using namespace theme;
        auto r = getLocalBounds().reduced (space::l, space::m);
        const auto narrow = r.getWidth() < 520;

        auto top = r.removeFromTop (size::control);
        new_.setBounds (top.removeFromRight (narrow ? 96 : 140));
        top.removeFromRight (space::s);
        demo_.setBounds (top.removeFromRight (narrow ? 64 : 96));
        top.removeFromRight (space::s);
        if (! narrow)
        {
            sort_.setBounds (top.removeFromRight (150));
            top.removeFromRight (space::s);
        }
        search_.setBounds (top);
        r.removeFromTop (space::m);
        if (narrow)
        {
            sort_.setBounds (r.removeFromTop (size::compact));
            r.removeFromTop (space::s);
        }

        auto bottom = r.removeFromBottom (size::control);
        const auto buttons = narrow ? bottom.getWidth() : juce::jmin (bottom.getWidth(), 460);
        auto right = bottom.removeFromRight (buttons);
        const auto w = (right.getWidth() - space::s * 3) / 4;
        for (auto* b : { &save_, &import_, &export_, &audio_ })
        {
            b->setBounds (right.removeFromLeft (w));
            right.removeFromLeft (space::s);
        }
        if (narrow)
        {
            r.removeFromBottom (space::xs);
            status_.setBounds (r.removeFromBottom (space::xl));
        }
        else
            status_.setBounds (bottom.withTrimmedRight (space::s));
        r.removeFromBottom (space::m);

        view_.setBounds (r);
        layoutGrid();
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
            // 카드의 손가락 처리 도중에 목록을 다시 만들면 그 카드가 지워지므로, 처리가 끝난 다음에 한다.
            c->onOpen = [this] (ProjectCard& card)
            {
                juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<ProjectBrowser> (this), f = card.file()]
                                                 { if (safe) safe->open (f); });
            };
            c->onMore = [this] (ProjectCard& card) { showCardMenu (card); };
            grid_.addAndMakeVisible (c);
        }
        layoutGrid();
    }

    void layoutGrid()
    {
        using namespace theme;
        const auto width = juce::jmax (1, view_.getWidth() - 8);
        const auto cols = juce::jmax (1, (width + space::m) / (200 + space::m));
        const auto cardW = (width - space::m * (cols - 1)) / cols;
        const auto cardH = 140;
        for (int i = 0; i < cards_.size(); ++i)
            cards_[i]->setBounds ((i % cols) * (cardW + space::m), (i / cols) * (cardH + space::m), cardW, cardH);
        const auto rows = (cards_.size() + cols - 1) / cols;
        grid_.setSize (width, juce::jmax (view_.getHeight(), rows * (cardH + space::m)));
    }

    void open (const juce::File& f)
    {
        if (f == session_.currentFile() || session_.open (f))
            finish();
        else
            done (ui::u8 ("파일을 열지 못했어요."));
    }

    void finish()
    {
        if (onClose)
            onClose();
    }

    /** 파일을 주고받는 일은 이 화면이 닫힌 뒤에 끝날 수 있다 (진행 카드가 이 시트 자리에 뜬다): 그때는 알림으로 */
    FileTransfer::Done reply()
    {
        return [safe = juce::Component::SafePointer<ProjectBrowser> (this)] (bool, const juce::String& message)
        {
            if (safe != nullptr)
                safe->done (message);
            else if (FileTransfer::tell && message.isNotEmpty())
                FileTransfer::tell (message);
        };
    }

    FileTransfer& transfer() { return shared != nullptr ? *shared : own_; }

    void done (const juce::String& message)
    {
        refresh();
        status_.setText (message, juce::dontSendNotification);
    }

    void showCardMenu (ProjectCard& card)
    {
        const auto f = card.file();
        juce::PopupMenu m;
        m.addSectionHeader (f.getFileNameWithoutExtension());
        m.addItem (ui::u8 ("열기"), [this, f] { open (f); });
        m.addItem (ui::u8 ("이름 바꾸기…"), [this, f] { rename (f); });
        m.addItem (ui::u8 ("복제"), [this, f]
        {
            const auto copy = session_.duplicateProject (f);
            done (copy.existsAsFile() ? copy.getFileNameWithoutExtension() + ui::u8 (" 을(를) 만들었어요.") : ui::u8 ("복제하지 못했어요."));
        });
        m.addSeparator();
        m.addItem (ui::u8 ("삭제…"), f != session_.currentFile(), false, [this, f] { confirmDelete (f); });
        ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (&card.moreButton()).withStandardItemHeight (theme::size::row));
    }

    void showExportPage()
    {
        if (sheet == nullptr)
        {
            transfer().exportAudio ({}, false, reply());
            return;
        }
        auto page = std::make_unique<ExportPage> (notices::forSession (session_));
        auto* p = page.get();
        p->onShowNotices = [this] (const std::vector<notices::Item>& items)
        {
            if (sheet != nullptr)
                sheet->push (ui::u8 ("악기 라이선스 고지"), std::make_unique<notices::NoticePage> (items));
        };
        sheet->push (ui::u8 ("내보내기"), std::move (page), ui::u8 ("내보내기"), [this, p]
        {
            const auto o = p->chosen();
            const auto stems = p->stems();
            sheet->back();
            transfer().exportAudio (o, stems, reply());
        });
    }

public:
    /** 이 화면보다 오래 사는 것(MainComponent 의 것)을 빌려 쓴다 */
    FileTransfer* shared = nullptr;
    /** 시험용: 내보내기 페이지를 연다. */
    void openExportPage() { showExportPage(); }

private:
    void rename (const juce::File& f)
    {
        if (sheet == nullptr)
            return;
        auto page = std::make_unique<ProjectRenamePage> (f.getFileNameWithoutExtension());
        auto* p = page.get();
        sheet->push (ui::u8 ("이름 바꾸기"), std::move (page), ui::u8 ("완료"), [this, f, p]
        {
            const auto ok = session_.renameProject (f, p->text());
            sheet->back();
            done (ok ? ui::u8 ("이름을 바꿨어요.") : ui::u8 ("같은 이름의 프로젝트가 이미 있어요."));
        });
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
                                      [this, f] (int result)
                                      {
                                          if (result == 1)
                                              done (session_.deleteProject (f) ? ui::u8 ("삭제했어요.") : ui::u8 ("열려 있는 프로젝트는 지울 수 없어요."));
                                      });
    }

    /** 오디오 · 휴대폰 녹음 · 동영상 소리 · MIDI · 다른 DAW 의 곡(DAWproject) · LMMS. 종류는 파일을 보고 안다. */
    void importFiles()
    {
        transfer().importFiles (session_.positionBeats(), reply());
    }

    void showExportMenu()
    {
        juce::PopupMenu m;
        if (sheet != nullptr)
            m.addItem (ui::u8 ("마스터링 도우미 (음량 · 톤 맞추기)…"), [this]
            {
                auto page = std::make_unique<MasteringPage> (session_);
                page->onMessage = [this] (const juce::String& msg) { done (msg); };
                sheet->push (ui::u8 ("마스터링 도우미"), std::make_unique<ui::Scroller> (std::move (page)));
            });
        m.addItem (ui::u8 ("오디오 (WAV·FLAC·OGG·스템)…"), [this] { showExportPage(); });
        m.addItem (ui::u8 ("MIDI 파일 (모든 트랙)…"), [this] { transfer().exportMidi (nullptr, reply()); });
        juce::PopupMenu song;
        transfer().addScoreItems (song, {}, reply());
        m.addSubMenu (ui::u8 ("노래 파일 (음과 가사)"), song);
        m.addSectionHeader (ui::u8 ("다른 DAW로"));
        m.addItem (ui::u8 ("DAWproject (Bitwig·Studio One·Cubase)…"), [this] { transfer().exportForDaw (false, reply()); });
        m.addItem (ui::u8 ("Reaper 프로젝트 (.rpp + 오디오)…"), [this] { transfer().exportForDaw (true, reply()); });
        m.addItem (ui::u8 ("트랙별 오디오…"), [this]
        {
            showExportPage();
        });
        ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (&export_).withStandardItemHeight (theme::size::row));
    }

    Session& session_;
    juce::Array<juce::File> files_;
    std::vector<Session::ProjectInfo> infos_;
    juce::OwnedArray<ProjectCard> cards_;
    juce::Component grid_;
    juce::Viewport view_;
    juce::TextEditor search_;
    ui::Segmented sort_ { juce::StringArray { juce::String::fromUTF8 ("최근"), juce::String::fromUTF8 ("이름") } };
    juce::TextButton new_ { juce::String::fromUTF8 ("+ 새 프로젝트") }, demo_ { juce::String::fromUTF8 ("데모") },
                     save_ { juce::String::fromUTF8 ("저장") }, import_ { juce::String::fromUTF8 ("가져오기") },
                     export_ { juce::String::fromUTF8 ("내보내기") }, audio_ { juce::String::fromUTF8 ("오디오") };
    juce::Label status_;
    FileTransfer own_ { session_ };
};

} // namespace pd
