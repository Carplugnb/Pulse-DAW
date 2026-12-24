#pragma once
#include "SampleBrowser.h"
#include "SampleDrag.h"
#include "AppSettings.h"
#include "Components.h"
#include "Haptics.h"
#include "Icons.h"
#include "MenuRoute.h"
#include "../net/SpliceCatalog.h"

namespace pd
{

/** Splice 에서 찾기 (공식 연결): 악기 이름을 톡 누르거나 한국어로 적어 찾고, 곡의 템포와 키에 맞추고, 눌러서 받는다.
    줄을 톡 = 듣기 (받은 소리는 여기서, 아직 안 받은 소리는 Splice 페이지에서), ↓ = 받기 (크레딧), 받은 뒤에는 + = 넣기,
    ⋯ = 어울리는 소리 · 비슷한 소리. 로그인은 브라우저에서 하고 앱은 비밀번호를 보지 않는다. */
class SpliceSearch : public juce::Component, private juce::ListBoxModel
{
public:
    SpliceSearch (Session& s, SamplePreview& preview, std::function<juce::File()> folder)
        : session_ (s), preview_ (preview), folder_ (std::move (folder))
    {
        ui::style (connect_, ui::Variant::primary);
        connect_.onClick = [this] { haptics::click(); startConnecting(); };
        addChildComponent (connect_);

        field_.setTextToShowWhenEmpty (ui::u8 ("어떤 소리를 찾나요? (예: 따뜻한 로즈 코드)"), theme::textDim);
        field_.setFont (theme::font (theme::type::label));
        field_.setJustification (juce::Justification::centredLeft);
        field_.setIndents (theme::space::m, 0);
        field_.onReturnKey = [this] { field_.giveAwayKeyboardFocus(); searchText(); };
        field_.onEscapeKey = [this] { field_.clear(); startOver(); };
        field_.onTextChange = [this] { if (field_.isEmpty()) startOver(); };
        addChildComponent (field_);

        // 처음 화면: 적지 않고 누르기만 해도 되게
        using Type = splice::Query::Type;
        fitsSong_.setClickingTogglesState (false);
        fitsSong_.setTooltip (ui::u8 ("곡에 넣은 Splice 소리와 어울리는 것을 찾아요"));
        fitsSong_.onClick = [this] { haptics::click(); searchForSong(); };
        addChildComponent (fitsSong_);
        for (const auto& [name, type] : std::initializer_list<std::pair<const char*, Type>> {
                 { "드럼 루프", Type::loop }, { "퍼커션", Type::loop }, { "베이스", Type::loop }, { "코드", Type::loop }, { "피아노", Type::loop }, { "기타", Type::loop },
                 { "신스", Type::loop }, { "패드", Type::loop }, { "스트링", Type::loop }, { "보컬", Type::loop }, { "킥", Type::oneShot }, { "스네어", Type::oneShot },
                 { "클랩", Type::oneShot }, { "하이햇", Type::oneShot }, { "808", Type::oneShot }, { "효과음", Type::oneShot } })
        {
            auto* chip = starters_.add (new ui::Chip (ui::u8 (name)));
            chip->setClickingTogglesState (false);
            chip->onClick = [this, text = ui::u8 (name), type]
            {
                haptics::click();
                loops_.setToggleState (type == Type::loop, juce::dontSendNotification);
                shots_.setToggleState (type == Type::oneShot, juce::dontSendNotification);
                searchFor (text);
            };
            addChildComponent (chip);
        }

        // 좁으면 옆으로 밀어서 본다
        chipsView_.setViewedComponent (&chips_, false);
        chipsView_.setScrollBarsShown (false, false, false, true);
        chipsView_.setScrollOnDragMode (juce::Viewport::ScrollOnDragMode::all);
        addChildComponent (chipsView_);
        for (auto* c : { &tempo_, &key_, &loops_, &shots_ })
            chips_.addAndMakeVisible (*c);
        tempo_.setToggleState (true, juce::dontSendNotification);
        tempo_.setTooltip (ui::u8 ("이 곡의 템포와 비슷한 소리만 (±4%)"));
        key_.setTooltip (ui::u8 ("이 곡의 키와 같은 소리만"));
        tempo_.onClick = key_.onClick = [this] { haptics::tick(); again(); };
        loops_.onClick = [this] { haptics::tick(); shots_.setToggleState (false, juce::dontSendNotification); again(); };
        shots_.onClick = [this] { haptics::tick(); loops_.setToggleState (false, juce::dontSendNotification); again(); };
        leave_.onClick = [this] { haptics::tick(); goBack(); };
        addChildComponent (leave_);

        list_.setModel (this);
        list_.setRowHeight (rowHeight);
        list_.setColour (juce::ListBox::backgroundColourId, theme::surface);
        list_.setOutlineThickness (0);
        addChildComponent (list_);
        useCatalog (std::make_unique<splice::Catalog> (accountFile()));
    }

    static constexpr int rowHeight = 56;
    static juce::File accountFile()
    {
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("PocketDAW/splice.account");
    }

    /** 받은 파일 (이미 받아 둔 것을 다시 누른 때도). */
    std::function<void (const juce::File&)> onReceived;
    std::function<void (const juce::String&)> onNotice;
    /** 받은 소리를 재생 위치에 넣는다. */
    std::function<void (const juce::File&)> onInsert;
    /** 웹 주소 열기 (시험에서 바꾼다). */
    std::function<void (const juce::String&)> openAddress = [] (const juce::String& a) { juce::URL::createWithoutParsing (a).launchInDefaultBrowser(); };

    splice::Catalog& catalog() { return *catalog_; }
    /** 다른 서버로 (시험). */
    void useCatalog (std::unique_ptr<splice::Catalog> c)
    {
        catalog_ = std::move (c);
        catalog_->onUrl = [this] (const juce::String& address)
        {
            loginAddress_ = address;
            loginSince_ = juce::Time::getMillisecondCounter();
            reopened_ = false;
            state_ = State::waiting;
            openAddress (address);
            refresh();
        };
        catalog_->onChanged = [this] (const juce::String& message)
        {
            state_ = catalog_->isConnected() ? State::ready : State::signedOut;
            loginAddress_ = {};
            if (message.isNotEmpty() && onNotice)
                onNotice (message);
            refresh();
        };
        state_ = catalog_->isConnected() ? State::ready : State::signedOut;
        views_.clear();
        refresh();
    }
    bool isConnected() const { return catalog_->isConnected(); }
    /** 첫 줄 오른쪽에 비워 둘 폭 (낮은 화면에서는 바깥의 단추들이 찾는 칸과 한 줄에 선다). */
    void setFirstRowInset (int w) { firstRowInset_ = w; }

    /** 보이게 될 때: 곡의 템포와 키가 바뀌었을 수 있다. */
    void refresh()
    {
        static const char* const names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        keyName_ = names[(size_t) juce::jlimit (0, 11, session_.keyRoot())];
        tempo_.setButtonText (ui::u8 ("템포 ") + juce::String (juce::roundToInt (session_.bpm())));
        key_.setButtonText (ui::u8 ("키 ") + keyName_ + (session_.keyIsMinor() ? "m" : ""));

        const auto ready = state_ == State::ready;
        connect_.setVisible (! ready);
        connect_.setEnabled (state_ != State::starting);
        connect_.setButtonText (state_ == State::waiting ? ui::u8 ("로그인 창 다시 열기") : ui::u8 ("Splice 연결"));
        field_.setVisible (ready);
        chipsView_.setVisible (ready);
        tempo_.setEnabled (! shots_.getToggleState()); // 원샷에는 템포가 없다
        leave_.setVisible (ready && ! views_.empty());
        list_.setVisible (ready && ! sounds().empty());
        list_.updateContent();
        showsStart_ = ready && views_.empty();
        songHasSeeds_ = showsStart_ && ! songSeeds().fitsWith.isEmpty();
        if (! showsStart_)
        {
            fitsSong_.setVisible (false);
            for (auto* c : starters_)
                c->setVisible (false);
        }
        resized();
        repaint();
    }

    // 찾기 ------------------------------------------------------------------
    void searchText()
    {
        const auto text = field_.getText().trim();
        if (text.isEmpty())
            return;
        splice::Query q;
        q.text = text;
        views_.clear();
        open (q);
    }
    void searchFor (const juce::String& text) { field_.setText (text, false); searchText(); }

    /** 이 소리에 어울리는(fits) 또는 비슷한 소리. */
    void searchFrom (const splice::Sound& s, bool fits)
    {
        splice::Query q;
        if (fits)
            q.fitsWith = juce::StringArray (s.uuid);
        else
            q.similarTo = s.uuid;
        open (q, ui::u8 (fits ? "어울리는 소리: " : "비슷한 소리: ") + s.name.upToLastOccurrenceOf (".", false, false));
    }

    /** 곡에 넣은 Splice 소리들에 어울리는 소리. */
    void searchForSong()
    {
        field_.clear();
        views_.clear();
        open (songSeeds(), ui::u8 ("이 곡에 어울리는 소리"));
    }

    /** 처음 화면으로. */
    void startOver()
    {
        ++runs_; // 아직 안 온 답은 버린다
        busy_ = false;
        views_.clear();
        message_ = {};
        refresh();
    }

    /** 받아 둔 소리면 Splice 가 알려 준 템포와 키로, 어울리게 찾은 소리면 옮길 음까지 채운다. */
    void complete (samples::SampleInfo& s)
    {
        const auto folder = folder_();
        if (s.file.getParentDirectory() != folder)
            return;
        if (const auto* e = catalog_->received (folder).entryFor (s.file.getFileName()))
        {
            s.bpm = e->bpm;
            s.isLoop = e->bpm > 0;
            if (e->key.isNotEmpty())
                s.key = e->key;
            for (const auto& found : sounds())
                if (found.uuid == e->uuid)
                    s.semitones = found.semitones;
        }
    }

    void more()
    {
        if (views_.empty() || busy_ || ! views_.back().results.more)
            return;
        auto q = views_.back().query;
        ++q.page;
        run (q, true);
    }

    const std::vector<splice::Sound>& sounds() const
    {
        static const std::vector<splice::Sound> none;
        return views_.empty() ? none : views_.back().results.sounds;
    }
    bool isBusy() const { return busy_; }
    juce::String message() const { return message_; }
    juce::ListBox& list() { return list_; }
    juce::Button& connectButton() { return connect_; }
    juce::Button& tempoChip() { return tempo_; }
    juce::Button& keyChip() { return key_; }
    juce::Button& loopChip() { return loops_; }
    juce::Button& oneShotChip() { return shots_; }
    juce::Button& leaveButton() { return leave_; }
    juce::Button& songButton() { return fitsSong_; }
    juce::Button& starter (int i) { return *starters_[i]; }

    /** 받기. 처음에는 크레딧을 쓴다고 묻는다. */
    void receive (int row)
    {
        if (! juce::isPositiveAndBelow (row, (int) sounds().size()))
            return;
        const auto s = sounds()[(size_t) row];
        if (catalog_->existing (s, folder_()) != juce::File() || settings::flag ("spliceCreditOk"))
            return receiveNow (s);
        juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                          .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                          .withTitle (ui::u8 ("Splice에서 받기"))
                                          .withMessage (ui::u8 ("새 소리를 받으면 Splice 크레딧을 하나 써요. 전에 받은 소리는 들지 않아요."))
                                          .withButton (ui::u8 ("받기"), 1)
                                          .withButton (ui::u8 ("받고 다시 묻지 않기"), 2)
                                          .withButton (ui::u8 ("취소"), 0)
                                          .withAssociatedComponent (this),
                                      [safe = juce::Component::SafePointer<SpliceSearch> (this), s] (int answer)
                                      {
                                          if (safe == nullptr || answer == 0)
                                              return;
                                          if (answer == 2)
                                              settings::setFlag ("spliceCreditOk", true);
                                          safe->receiveNow (s);
                                      });
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (theme::surface);
        g.setFont (theme::font (theme::type::label));
        g.setColour (theme::textDim);
        if (state_ != State::ready)
        {
            const auto text = state_ == State::waiting ? ui::u8 ("브라우저에서 Splice에 로그인하면 여기로 돌아와요.")
                              : state_ == State::starting ? ui::u8 ("로그인 창을 여는 중…")
                                                          : ui::u8 ("내 Splice 계정을 연결하면 여기서 바로 찾고 받을 수 있어요.\n찾는 것은 무료이고, 새 소리를 받을 때 크레딧을 하나 써요.");
            g.drawFittedText (text, textArea_, juce::Justification::centredBottom, 5);
            return;
        }
        if (hasTitle())
        {
            g.setColour (theme::text);
            g.drawText (views_.back().title, titleArea_, juce::Justification::centredLeft, true);
        }
        if (sounds().empty() && ! views_.empty())
        {
            g.setColour (theme::textDim);
            g.drawFittedText (busy_ ? ui::u8 ("찾는 중…") : message_, list_.getBounds().reduced (theme::space::l), juce::Justification::centredTop, 5);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds();
        if (state_ != State::ready)
        {
            auto box = r.withSizeKeepingCentre (juce::jmin (r.getWidth() - 24, 360), juce::jmin (r.getHeight(), 190));
            connect_.setBounds (box.removeFromBottom (theme::size::control).withSizeKeepingCentre (juce::jmin (220, box.getWidth()), theme::size::control));
            box.removeFromBottom (theme::space::m);
            textArea_ = box;
            return;
        }
        field_.setBounds (r.removeFromTop (theme::size::control).withTrimmedRight (firstRowInset_));
        r.removeFromTop (theme::space::xs);
        auto chipsRow = r.removeFromTop (theme::size::control);
        if (leave_.isVisible())
            leave_.setBounds (chipsRow.removeFromLeft (theme::size::control));
        chipsView_.setBounds (chipsRow);
        int x = 0;
        for (auto* c : { &tempo_, &key_, &loops_, &shots_ })
        {
            c->setBounds (x, 0, chipWidth (*c, 48), theme::size::control);
            x = c->getRight() + theme::space::xs;
        }
        chips_.setSize (juce::jmax (x - theme::space::xs, chipsView_.getWidth()), theme::size::control);
        titleArea_ = hasTitle() ? r.removeFromTop (28).withTrimmedLeft (theme::space::s) : juce::Rectangle<int>();
        r.removeFromTop (theme::space::xs);
        list_.setBounds (r);

        // 처음 화면의 이름들: 칸에 맞게 줄을 바꾸고, 들어가지 않는 줄은 감춘다
        r.removeFromTop (theme::space::s); // 위의 조건 칩과 갈라 보이게
        auto at = r.getPosition();
        const auto put = [&] (ui::Chip& c, bool wanted)
        {
            const auto w = juce::jmin (chipWidth (c, 28), r.getWidth());
            if (wanted && at.x > r.getX() && at.x + w > r.getRight())
                at = { r.getX(), at.y + theme::size::control };
            c.setBounds (at.x, at.y, w, theme::size::control);
            c.setVisible (wanted && c.getBottom() <= r.getBottom());
            if (wanted)
                at.x += w + theme::space::xs;
        };
        put (fitsSong_, songHasSeeds_);
        for (auto* c : starters_)
            put (*c, showsStart_);
    }

    // ListBoxModel ------------------------------------------------------------
    int getNumRows() override { return (int) sounds().size() + (hasMoreRow() ? 1 : 0); }

    juce::String getNameForRow (int row) override
    {
        if (! juce::isPositiveAndBelow (row, (int) sounds().size()))
            return ui::u8 ("더 보기");
        const auto& s = sounds()[(size_t) row];
        return s.name + ", " + describe (s);
    }

    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool) override
    {
        auto r = juce::Rectangle<int> (0, 0, w, h);
        if (! juce::isPositiveAndBelow (row, (int) sounds().size()))
        {
            g.setColour (theme::primary);
            g.setFont (theme::font (theme::type::label, true));
            g.drawText (busy_ ? ui::u8 ("찾는 중…") : ui::u8 ("더 보기"), r, juce::Justification::centred);
            return;
        }
        const auto& s = sounds()[(size_t) row];
        const auto file = catalog_->existing (s, folder_());
        const auto here = file != juce::File();
        const auto playing = here && preview_.isPlaying (file);
        if (playing)
            g.fillAll (theme::secondaryContainer.withAlpha (0.5f));
        icons::draw (g, playing ? icons::Kind::pause : here ? icons::Kind::play : icons::Kind::popOut,
                     r.removeFromLeft (iconWidth).withSizeKeepingCentre (18, 18).toFloat(), playing ? theme::primary : theme::textDim);
        const auto get = r.removeFromRight (buttonWidth);
        if (catalog_->isDownloading (s.uuid))
        {
            g.setColour (theme::textDim);
            g.setFont (theme::font (theme::type::caption));
            g.drawText (ui::u8 ("받는 중"), get, juce::Justification::centred);
        }
        else
            icons::draw (g, here ? icons::Kind::plus : icons::Kind::download, get.withSizeKeepingCentre (20, 20).toFloat(), theme::primary);
        icons::draw (g, icons::Kind::more, r.removeFromRight (moreWidth).withSizeKeepingCentre (20, 20).toFloat(), theme::textDim);

        g.setColour (theme::text);
        g.setFont (theme::font (theme::type::label));
        g.drawText (s.name.upToLastOccurrenceOf (".", false, false), r.removeFromTop (h / 2 + 2).withTrimmedTop (6), juce::Justification::bottomLeft);
        g.setColour (theme::textDim);
        g.setFont (theme::font (theme::type::caption));
        g.drawText (describe (s), r, juce::Justification::topLeft);
    }

    void listBoxItemClicked (int row, const juce::MouseEvent& e) override { tapped (row, e.x); }

    /** 줄의 x 자리를 톡 (시험에서도 쓴다). */
    void tapped (int row, int x)
    {
        if (! juce::isPositiveAndBelow (row, (int) sounds().size()))
            return more();
        const auto s = sounds()[(size_t) row];
        const auto file = catalog_->existing (s, folder_());
        const auto right = list_.getVisibleRowWidth();
        if (x >= right - buttonWidth)
        {
            haptics::click();
            if (file == juce::File())
                receive (row);
            else if (onInsert)
                onInsert (file);
        }
        else if (x >= right - buttonWidth - moreWidth)
            showMenu (row);
        else if (file != juce::File())
        {
            haptics::tick();
            preview_.toggle (samples::describe (file, folder_()), true);
        }
        else if (s.link.isNotEmpty())
        {
            haptics::tick();
            if (! settings::flag ("spliceListenSeen"))
            {
                settings::setFlag ("spliceListenSeen", true);
                if (onNotice)
                    onNotice (ui::u8 ("아직 받지 않은 소리는 Splice 페이지에서 들어요"));
            }
            openAddress (s.link);
        }
        list_.repaint();
    }

    void listBoxItemDoubleClicked (int, const juce::MouseEvent&) override {}

    juce::PopupMenu menuFor (int row)
    {
        juce::PopupMenu m;
        if (! juce::isPositiveAndBelow (row, (int) sounds().size()))
            return m;
        const auto s = sounds()[(size_t) row];
        const juce::Component::SafePointer<SpliceSearch> safe (this);
        // 드럼에는 음이 없어서 서버가 거절한다
        m.addItem (ui::u8 ("어울리는 소리 찾기"), ! s.tags.contains ("drums") && ! s.tags.contains ("percussion"), false,
                   [safe, s] { if (safe != nullptr) safe->searchFrom (s, true); });
        m.addItem (ui::u8 ("비슷한 소리 찾기"), [safe, s] { if (safe != nullptr) safe->searchFrom (s, false); });
        m.addItem (ui::u8 ("Splice에서 보기"), s.link.isNotEmpty(), false, [safe, s] { if (safe != nullptr) safe->openAddress (s.link); });
        return m;
    }

    /** "128 BPM · Am · 7.5초 · 루프 · Capsun ProAudio" */
    static juce::String describe (const splice::Sound& s)
    {
        juce::StringArray meta;
        if (s.bpm > 0)
            meta.add (juce::String (juce::roundToInt (s.bpm)) + " BPM");
        if (s.key.isNotEmpty())
            meta.add (s.semitones == 0 ? s.key : s.key + " (" + (s.semitones > 0 ? "+" : "") + juce::String (s.semitones) + ui::u8 (" 반음이면 맞음)"));
        if (s.seconds > 0)
            meta.add (juce::String (s.seconds, 1) + ui::u8 ("초"));
        meta.add (ui::u8 (s.loop ? "루프" : "원샷"));
        if (s.pack.isNotEmpty())
            meta.add (s.pack);
        return meta.joinIntoString (juce::String::fromUTF8 (" · "));
    }

private:
    enum class State { signedOut, starting, waiting, ready };
    struct View
    {
        splice::Query query;
        splice::Results results;
        juce::String title;
        int scroll = 0;
    };
    static constexpr int iconWidth = 40, buttonWidth = 48, moreWidth = 40;

    static int chipWidth (const juce::Button& c, int margins)
    {
        return (int) std::ceil (juce::GlyphArrangement::getStringWidth (theme::font (theme::type::label, true), c.getButtonText())) + margins;
    }
    bool hasTitle() const { return ! views_.empty() && views_.back().title.isNotEmpty(); }
    bool hasMoreRow() const { return ! views_.empty() && views_.back().results.more && ! sounds().empty(); }

    void startConnecting()
    {
        // 창을 닫았을 뿐이면 같은 주소를 한 번 더, 그래도 안 되거나 오래됐으면 등록부터 새로
        const auto again = state_ == State::waiting;
        if (again && ! reopened_ && juce::Time::getMillisecondCounter() - loginSince_ < 5 * 60 * 1000)
        {
            reopened_ = true;
            return openAddress (loginAddress_);
        }
        state_ = State::starting;
        refresh();
        catalog_->connect (again);
    }

    /** 곡에 넣은 Splice 소리 가운데 음이 있는 것 (옮겨 쓰고 있으면 옮긴 만큼도). */
    splice::Query songSeeds()
    {
        splice::Query q;
        const auto& book = catalog_->received (folder_());
        for (auto* t : session_.tracks())
            for (auto* c : t->getClips())
                if (auto* w = dynamic_cast<te::WaveAudioClip*> (c))
                    if (const auto* e = book.entryFor (w->getOriginalFile().getFileName()); e != nullptr && e->key.isNotEmpty() && ! q.fitsWith.contains (e->uuid))
                    {
                        q.fitsWith.add (e->uuid);
                        q.fitsPitch.add (juce::roundToInt (w->getPitchChange()));
                    }
        return q;
    }

    /** 칩을 바꿨을 때: 지금 찾던 것을 새 조건으로. */
    void again()
    {
        if (views_.empty())
            refresh();
        else
            run (views_.back().query, false);
    }

    void goBack()
    {
        if (views_.size() < 2)
        {
            field_.clear();
            return startOver();
        }
        ++runs_; // 아직 안 온 답은 앞의 결과에 섞이지 않게 버린다
        busy_ = false;
        views_.pop_back();
        message_ = {};
        refresh();
        list_.getVerticalScrollBar().setCurrentRangeStart (views_.back().scroll);
    }

    void open (const splice::Query& q, const juce::String& title = {})
    {
        if (! views_.empty())
            views_.back().scroll = (int) list_.getVerticalScrollBar().getCurrentRangeStart();
        View v;
        v.query = q;
        v.title = title;
        views_.push_back (v);
        run (q, false);
    }

    void run (splice::Query q, bool append)
    {
        if (! append)
        {
            q.page = 1;
            q.bpm = tempo_.getToggleState() ? session_.bpm() : 0.0;
            q.key = key_.getToggleState() ? keyName_ : juce::String();
            q.minor = session_.keyIsMinor();
            q.type = loops_.getToggleState() ? splice::Query::Type::loop : shots_.getToggleState() ? splice::Query::Type::oneShot : splice::Query::Type::any;
            views_.back().results = {};
        }
        views_.back().query = q;
        busy_ = true;
        message_ = {};
        refresh();
        catalog_->search (q, [this, append, number = ++runs_] (splice::Results r)
        {
            if (number != runs_ || views_.empty())
                return;
            busy_ = false;
            auto& view = views_.back();
            if (r.error.isNotEmpty())
                message_ = r.error;
            else if (append)
            {
                for (auto& s : r.sounds)
                    if (std::find (view.results.sounds.begin(), view.results.sounds.end(), s) == view.results.sounds.end())
                        view.results.sounds.push_back (s);
                view.results.more = r.more;
            }
            else
            {
                view.results = r;
                if (r.sounds.empty())
                    message_ = ui::u8 ("맞는 소리가 없어요. 다른 말로 찾거나 위의 조건을 풀어 보세요.");
            }
            if (append && message_.isNotEmpty() && onNotice)
                onNotice (message_);
            refresh();
            if (! append)
                list_.getVerticalScrollBar().setCurrentRangeStart (0.0);
        });
    }

    void receiveNow (const splice::Sound& s)
    {
        catalog_->download (s, folder_(), [this, s] (juce::File f, juce::String error)
        {
            if (error.isNotEmpty())
            {
                if (onNotice)
                    onNotice (error);
            }
            else if (onReceived)
                onReceived (f);
            list_.repaint();
        });
        list_.repaint();
    }

    void showMenu (int row)
    {
        haptics::tick();
        auto area = list_.getRowPosition (row, true);
        ui::showMenu (menuFor (row), juce::PopupMenu::Options().withTargetScreenArea (list_.localAreaToGlobal (area.removeFromRight (buttonWidth + moreWidth)))
                                         .withStandardItemHeight (theme::size::row));
    }

    Session& session_;
    SamplePreview& preview_;
    const std::function<juce::File()> folder_;
    State state_ = State::signedOut;
    juce::String keyName_, message_, loginAddress_;
    std::vector<View> views_; // 맨 뒤가 지금 보는 것
    bool busy_ = false, reopened_ = false, showsStart_ = false, songHasSeeds_ = false;
    juce::uint32 loginSince_ = 0;
    int firstRowInset_ = 0, runs_ = 0;
    juce::TextButton connect_;
    juce::TextEditor field_;
    juce::Component chips_;
    ui::Chip tempo_ { {} }, key_ { {} }, loops_ { ui::u8 ("루프") }, shots_ { ui::u8 ("원샷") };
    juce::Viewport chipsView_; // 안의 칩보다 먼저 없어진다
    IconButton leave_ { ui::u8 ("앞의 화면으로"), icons::Kind::back };
    ui::Chip fitsSong_ { ui::u8 ("이 곡에 어울리는 소리") };
    juce::OwnedArray<ui::Chip> starters_;
    juce::ListBox list_;
    juce::Rectangle<int> textArea_, titleArea_;
    // 받은 소리는 잡아서 트랙에 놓을 수 있다
    sampledrag::ListDragStarter drag_ { list_, [this] (int row)
    {
        return juce::isPositiveAndBelow (row, (int) sounds().size()) ? catalog_->existing (sounds()[(size_t) row], folder_()) : juce::File();
    } };
    std::unique_ptr<splice::Catalog> catalog_; // 맨 먼저 없어진다: 늦게 온 답이 없는 화면을 찾지 않게
};

} // namespace pd
