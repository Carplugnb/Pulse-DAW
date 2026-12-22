#include "Motion.h"
#include "../engine/PerfLog.h"
#include "ArrangeView.h"
#include "Haptics.h"
#include "AppSettings.h"
#include "../plugins/BuiltIns.h"
#include "SampleDrag.h"
#include "../engine/SampleLibrary.h"

namespace pd
{

static juce::String u8 (const char* text) { return juce::String::fromUTF8 (text); }

//==============================================================================
juce::PopupMenu colourMenu (juce::Colour current, bool allowFollow, std::function<void (juce::Colour)> pick);

TrackHeader::TrackHeader (Session& s, te::AudioTrack& t) : session_ (s), id_ (t.itemID)
{
    addChildComponent (a11y_, 0); // 맨 뒤: 단추들은 그 위에서 따로 짚힌다
    a11y_.setVisible (true);
    a11y_.onPress = [this] { if (auto* tr = track()) session_.select (tr, nullptr); };
    a11y_.onMenu = [this] { showMenu(); };
    addAndMakeVisible (name_);
    name_.setFont (theme::font (15.0f, true));
    name_.setColour (juce::Label::textColourId, theme::text);
    name_.setInterceptsMouseClicks (false, false);
    name_.setMinimumHorizontalScale (0.7f);
    name_.getProperties().set ("singleLine", true); // "Scenario Song" 이 "Scena / rio S…" 로 갈리지 않게
    name_.onTextChange = [this]
    {
        if (auto* tr = track())
            session_.setTrackName (*tr, name_.getText());
    };

    for (auto* b : { &mute_, &solo_ })
    {
        addAndMakeVisible (*b);
        b->setClickingTogglesState (false);
        b->setWantsKeyboardFocus (false);
    }

    mute_.setColour (juce::TextButton::buttonOnColourId, theme::muteOn);
    mute_.setColour (juce::TextButton::textColourOnId, theme::onMute);
    solo_.setColour (juce::TextButton::buttonOnColourId, theme::soloOn);
    solo_.setColour (juce::TextButton::textColourOnId, theme::onSelected);
    mute_.setTooltip ("Mute");
    solo_.setTooltip ("Solo");
    mute_.onClick = [this]
    {
        if (auto* tr = track())
            session_.setMute (*tr, ! tr->isMuted (false));
        refresh();
    };
    solo_.onClick = [this]
    {
        if (auto* tr = track())
            session_.setSolo (*tr, ! tr->isSolo (false));
        refresh();
    };

    addChildComponent (monitor_);
    monitor_.onClick = [this] { toggleInputMonitor(); };

    addChildComponent (fold_);
    fold_.setTooltip (u8 ("묶음 접기 · 펴기"));
    fold_.onClick = [this]
    {
        if (auto* tr = track(); tr != nullptr && session_.isStack (*tr))
        {
            haptics::tick();
            session_.setStackFolded (*tr, ! session_.stackFolded (*tr));
        }
    };

    addAndMakeVisible (volume_);
    volume_.setSliderStyle (juce::Slider::LinearHorizontal);
    volume_.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    volume_.setRange (-60.0, 6.0, 0.1);
    volume_.setSkewFactorFromMidPoint (-12.0);
    volume_.setDoubleClickReturnValue (true, 0.0);
    volume_.setWantsKeyboardFocus (false);
    volume_.setSliderSnapsToMousePosition (false); // 손가락이 스쳐도 볼륨이 튀지 않게 (끄는 만큼만 바뀐다)
    volume_.setTextValueSuffix (" dB");
    volume_.setPopupDisplayEnabled (true, true, nullptr);

    auto firstChange = std::make_shared<bool> (true);
    volume_.onDragStart = [this, firstChange]
    {
        *firstChange = true;
        if (auto* tr = track())
            session_.beginParamGesture (session_.volumeOrPanParam (*tr, Session::AutoParam::volume));
    };
    volume_.onValueChange = [this, firstChange]
    {
        if (auto* tr = track())
            session_.setVolumeDb (*tr, (float) volume_.getValue(), std::exchange (*firstChange, false));
    };
    volume_.onDragEnd = [this, firstChange]
    {
        *firstChange = true;
        if (auto* tr = track())
            session_.endParamGesture (session_.volumeOrPanParam (*tr, Session::AutoParam::volume));
    };

    refresh();
}

te::AudioTrack* TrackHeader::track() const
{
    return dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), id_));
}

void TrackHeader::toggleInputMonitor()
{
    auto* tr = track();
    if (tr == nullptr || ! session_.isAudioTrack (*tr))
        return;
    haptics::tick();
    const auto turnOn = ! session_.isInputMonitoring (*tr);
    // 권한을 먼저 물어야 하면 false 가 오고, 허용하면 저절로 이어서 켜진다. 못 열면 까닭이 알림으로 뜬다
    if (session_.setInputMonitor (turnOn ? tr : nullptr) && turnOn && session_.onAudioNotice)
        session_.onAudioNotice (u8 ("입력 듣기 켬 — 스피커로 들으면 소리가 돌 수 있으니 이어폰으로 들어 주세요"));
    refresh();
}

void TrackHeader::refresh (te::AudioTrack* known, te::AudioTrack* selected)
{
    auto* tr = known != nullptr && known->itemID == id_ ? known : track();
    if (tr == nullptr)
        return;
    if (selected == nullptr)
        selected = session_.selectedTrack();
    const auto chosen = selected == tr;

    if (! name_.isBeingEdited() && name_.getText() != tr->getName())
        name_.setText (tr->getName(), juce::dontSendNotification);
    lastName_ = tr->getName();
    lastColour_ = tr->getColour();

    mute_.setToggleState (tr->isMuted (false), juce::dontSendNotification);
    solo_.setToggleState (tr->isSolo (false), juce::dontSendNotification);
    {
        // TalkBack 이 읽는 이름
        const auto name = tr->getName();
        auto title = juce::String::fromUTF8 ("트랙 ") + name;
        if (chosen)
            title << juce::String::fromUTF8 (", 선택됨");
        if (tr->isMuted (false))
            title << juce::String::fromUTF8 (", 음소거");
        if (tr->isSolo (false))
            title << juce::String::fromUTF8 (", 솔로");
        if (a11y_.getTitle() != title)
        {
            a11y_.setTitle (title);
            mute_.setTitle (name + juce::String::fromUTF8 (" 음소거"));
            solo_.setTitle (name + juce::String::fromUTF8 (" 솔로"));
            volume_.setTitle (name + juce::String::fromUTF8 (" 볼륨"));
        }
    }
    if (volume_.findColour (juce::Slider::trackColourId) != tr->getColour())
        volume_.setColour (juce::Slider::trackColourId, tr->getColour());

    const auto db = session_.volumeDb (*tr);
    if (! volume_.isMouseButtonDown() && std::abs (volume_.getValue() - db) > 1.0e-3)
        volume_.setValue (db, juce::dontSendNotification);

    const auto stack = session_.isStack (*tr);
    auto* owner = session_.stackOf (*tr);
    const auto member = owner != nullptr;
    const auto stackFolded = stack && session_.stackFolded (*tr);
    fold_.setIcon (stackFolded ? icons::Kind::chevronRight : icons::Kind::chevronDown);
    if (stack != stack_ || member != member_)
    {
        stack_ = stack;
        member_ = member;
        resized();
        return; // resized 가 다시 refresh 를 부른다
    }

    const auto monitoring = session_.isInputMonitoring (*tr);
    monitor_.setToggleState (monitoring, juce::dontSendNotification);
    monitor_.setLevel (monitoring ? session_.inputMonitorLevel() : 0.0f);
    // 얼리는 중·얼린 트랙은 그 자리에 상태 글자를 보여 준다 (입력 듣기는 메뉴에서)
    const auto wantMonitor = monitorSlot_ && ! stack && session_.isAudioTrack (*tr) && ! session_.isTrackFrozen (*tr) && session_.freezeProgress (*tr) < 0.0f;
    if (monitor_.isVisible() != wantMonitor)
    {
        monitor_.setVisible (wantMonitor);
        repaint();
    }

    // 주기적으로 불리므로, 보이는 것이 바뀐 때만 다시 그린다.
    const auto state = tr->getColour().toString() + juce::String ((int) chosen) + juce::String ((int) monitoring)
                       + session_.instrumentLabel (*tr) + (stack ? juce::String (session_.stackMembers (*tr).size()) + (stackFolded ? "f" : "o") : juce::String())
                       + (owner != nullptr ? owner->getColour().toString() : juce::String());
    if (state != lastState_)
    {
        lastState_ = state;
        // 선택된 헤더는 바탕이 버튼 색(raised)과 같아지므로 M·S 버튼을 한 단계 밝게 해 보이게 한다.
        const auto buttonFill = chosen ? theme::raisedHi : theme::raised;
        for (auto* b : { &mute_, &solo_ })
            b->setColour (juce::TextButton::buttonColourId, buttonFill);
        repaint();
    }
}

void TrackHeader::setFolded (bool f)
{
    if (f != folded_)
    {
        folded_ = f;
        resized();
        repaint();
    }
}

void TrackHeader::setCompact (bool c)
{
    if (c != compact_)
    {
        compact_ = c;
        resized();
    }
}

void TrackHeader::paint (juce::Graphics& g)
{
    auto* tr = track();
    const auto selected = tr != nullptr && session_.selectedTrack() == tr;
    g.fillAll (selected ? theme::raised : theme::surface);
    if (tr == nullptr)
        return;

    // Logic: 왼쪽 가장자리에 트랙 색 띠. 묶음에 든 트랙은 묶음 색 띠가 이어져 내려오고, 제 색 띠는 한 칸 안쪽에 있다
    if (auto* owner = session_.stackOf (*tr))
    {
        g.setColour (owner->getColour());
        g.fillRect (0, 0, 4, getHeight());
        g.setColour (tr->getColour());
        g.fillRect (5, 0, 4, getHeight() - 1);
    }
    else
    {
        g.setColour (tr->getColour());
        g.fillRect (0, 0, 4, getHeight());
    }

    g.setColour (theme::separator);
    g.fillRect (0, getHeight() - 1, getWidth(), 1);

    // 트랙 종류 표시: 오디오 = 파형, 드럼 = 패드, 악기(MIDI) = 건반. 이름 앞에서 한눈에 구분된다
    if (! typeIcon_.isEmpty())
    {
        const auto b = typeIcon_.toFloat();
        const auto audio = session_.isAudioTrack (*tr);
        // 입력을 듣고 있는 트랙은 파형 아이콘이 주황색 ("입력" 단추가 안 보이는 좁은 헤더에서도 알 수 있게)
        g.setColour ((audio ? (session_.isInputMonitoring (*tr) ? theme::orange : theme::accent) : tr->getColour()).withAlpha (0.95f));
        if (audio)
        {
            static constexpr float heights[] = { 0.35f, 0.8f, 0.5f, 1.0f, 0.45f };
            const auto w = b.getWidth() / 5.0f;
            for (int i = 0; i < 5; ++i)
            {
                const auto h = b.getHeight() * heights[i];
                g.fillRoundedRectangle (b.getX() + w * (float) i + 0.75f, b.getCentreY() - h * 0.5f, w - 1.5f, h, 1.0f);
            }
        }
        else if (session_.instrumentLabel (*tr).containsIgnoreCase ("drum"))
        {
            const auto c = (b.getWidth() - 2.0f) * 0.5f;
            for (int i = 0; i < 4; ++i)
                g.fillRoundedRectangle (b.getX() + (float) (i % 2) * (c + 2.0f), b.getY() + (float) (i / 2) * (c + 2.0f), c, c, 2.0f);
        }
        else
        {
            g.drawRoundedRectangle (b.reduced (0.75f, 2.0f), 2.0f, 1.5f);
            const auto w = b.getWidth() / 3.0f;
            for (int i = 1; i < 3; ++i)
            {
                g.fillRect (b.getX() + w * (float) i - 0.5f, b.getY() + 2.0f, 1.0f, b.getHeight() - 4.0f);
                g.fillRect (b.getX() + w * (float) i - 2.0f, b.getY() + 2.0f, 4.0f, (b.getHeight() - 4.0f) * 0.55f);
            }
        }
    }

    // 녹음 대기: 종류 아이콘 오른쪽 위 빨간 점
    if (session_.isRecordArmed (*tr) && ! typeIcon_.isEmpty())
    {
        g.setColour (theme::red);
        g.fillEllipse (juce::Rectangle<float> (8.0f, 8.0f).withCentre (typeIcon_.toFloat().getTopRight()));
    }

    const auto frozen = session_.isTrackFrozen (*tr);
    const auto freezing = session_.freezeProgress (*tr);
    if (! compact_ && ! folded_ && getHeight() >= 56 && ! monitor_.isVisible() && ! sideLayout_)
    {
        g.setColour (frozen || freezing >= 0.0f ? theme::primary : theme::textDim);
        g.setFont (theme::small (11.0f, frozen));
        const auto label = freezing >= 0.0f ? u8 ("얼리는 중 ") + juce::String (juce::roundToInt (freezing * 100.0f)) + "%"
                         : frozen ? (session_.isAutoFrozen (*tr) ? u8 ("자동 얼림") : u8 ("얼림"))
                         : session_.isStack (*tr) ? u8 ("묶음 ") + juce::String (session_.stackMembers (*tr).size())
                         : session_.instrumentLabel (*tr).toUpperCase();
        g.drawFittedText (label, 16 + (member_ ? memberIndent : 0), getHeight() - 30, 48, 20, juce::Justification::centredLeft, 1, 0.7f);
    }
    if (freezing >= 0.0f)
    {
        // 뒤에서 얼리는 중: 왼쪽 띠가 아래에서 위로 차오른다
        const auto h = (float) getHeight() * juce::jlimit (0.0f, 1.0f, freezing);
        g.setColour (theme::primary.withAlpha (0.6f));
        g.fillRect (4.0f, (float) getHeight() - h, 2.0f, h);
    }
    else if (frozen)
    {
        // 얼린 트랙: 왼쪽 띠 위에 눈송이 대신 얇은 서리 띠 (악기·이펙트가 쉬고 있다는 표시)
        g.setColour (theme::primary.withAlpha (0.5f));
        g.fillRect (4, 0, 2, getHeight());
    }
}

void TrackHeader::resized()
{
    a11y_.setBounds (getLocalBounds());
    typeIcon_ = {};
    monitorSlot_ = false;
    if (folded_)
    {
        // 접힌 헤더: 이름만 (두 줄까지), 누르면 고르기·길게 누르면 메뉴는 그대로
        mute_.setVisible (false);
        solo_.setVisible (false);
        volume_.setVisible (false);
        monitor_.setVisible (false);
        fold_.setVisible (false);
        name_.setBounds (getLocalBounds().withTrimmedLeft (8).reduced (2, 4));
        name_.setMinimumHorizontalScale (0.6f);
        return;
    }
    mute_.setVisible (true);
    solo_.setVisible (true);
    const auto dense = theme::density::dense();
    const auto indent = member_ ? memberIndent : 0;
    auto r = getLocalBounds().withTrimmedLeft (16 + indent).withTrimmedBottom (2).reduced (0, dense ? 4 : 6).withTrimmedRight (8);
    const auto twoRows = getHeight() >= 56;
    // 촘촘한 화면: 줄은 낮추되 M·S는 손가락으로 누를 수 있는 34px을 지킨다
    const auto buttonSize = dense ? juce::jlimit (26, 34, getHeight() - 30) : juce::jlimit (26, 36, getHeight() / 2 - 4);

    // 낮은 줄(60 안팎, 터치 화면): M·S를 오른쪽에 세로 가운데로 크게 두고, 이름·볼륨은 그 왼쪽에 두 줄로
    const auto sideButtons = twoRows && ! dense && getHeight() < 72;
    sideLayout_ = sideButtons;
    if (sideButtons)
    {
        const auto size = juce::jmin (36, r.getHeight());
        auto right = r.removeFromRight (size * 2 + 8).withSizeKeepingCentre (size * 2 + 8, size);
        solo_.setBounds (right.removeFromRight (size));
        right.removeFromRight (8);
        mute_.setBounds (right.removeFromRight (size));
        r.removeFromRight (6);
    }
    if (twoRows)
    {
        auto top = r.removeFromTop (sideButtons ? juce::jmin (26, r.getHeight() / 2) : buttonSize);
        if (! sideButtons)
        {
            solo_.setBounds (top.removeFromRight (buttonSize));
            top.removeFromRight (8); // M·S 사이를 띄워 옆 단추를 잘못 누르지 않게
            mute_.setBounds (top.removeFromRight (buttonSize));
            top.removeFromRight (4);
        }
        placeTypeIcon (top);
        name_.setBounds (top);

        auto bottom = r.removeFromBottom (juce::jmin (24, r.getHeight()));
        volume_.setVisible (! compact_);
        if (! compact_ && sideButtons)
        {
            // 왼쪽 칸이 좁다: 볼륨이 칸을 다 쓴다 (입력 듣기는 트랙 메뉴에)
            volume_.setBounds (bottom);
            monitorSlot_ = false;
            monitor_.setVisible (false);
        }
        else if (! compact_)
        {
            volume_.setBounds (bottom.withTrimmedLeft (56));
            // 볼륨 왼쪽 자리(악기 이름이 적히던 곳): 오디오 트랙은 "입력" 단추. 손가락이 닿게 위아래로 조금 넉넉히
            monitorSlot_ = true;
            monitor_.setBounds (juce::Rectangle<int> (12 + indent, bottom.getCentreY() - 15, 54, 30).getIntersection (getLocalBounds()));
        }
        else
            monitor_.setVisible (false);
    }
    else
    {
        monitor_.setVisible (false);
        auto row = r.withSizeKeepingCentre (r.getWidth(), buttonSize);
        solo_.setBounds (row.removeFromRight (buttonSize));
        row.removeFromRight (4);
        mute_.setBounds (row.removeFromRight (buttonSize));
        row.removeFromRight (4);
        placeTypeIcon (row);
        name_.setBounds (row);
        volume_.setVisible (false);
    }
    refresh(); // "입력" 단추를 보일지는 트랙 상태에 달렸다
}

void TrackHeader::placeTypeIcon (juce::Rectangle<int>& row)
{
    if (stack_)
    {
        // 묶음 트랙: 종류 아이콘 자리에 접기 단추. 이름 자리를 줄이지 않게 왼쪽 여백까지 써서 손가락이 닿는 크기로 만든다
        typeIcon_ = {};
        fold_.setVisible (true);
        const auto slot = row.removeFromLeft (22);
        row.removeFromLeft (4);
        fold_.setBounds (juce::Rectangle<int>::leftTopRightBottom (4, slot.getY() - 2, slot.getRight() + 4, slot.getBottom() + 2));
        return;
    }
    fold_.setVisible (false);
    typeIcon_ = row.removeFromLeft (22).withSizeKeepingCentre (18, 18);
    row.removeFromLeft (4);
}

void TrackHeader::pointerDown (const PointerEvent& ev)
{
    downPos_ = lastPos_ = ev.pos;
    scrolled_ = false;
}

bool TrackHeader::longPressBegan (const PointerEvent&)
{
    // 길게 누르면 헤더를 집어 든다: 그대로 끌면 순서 바꾸기, 움직이지 않고 떼면 메뉴
    if (onReorder == nullptr || track() == nullptr)
        return false;
    lifted_ = true;
    liftMoved_ = false;
    haptics::tick();
    onReorder (*this, 0.0f, 0);
    return true;
}

void TrackHeader::pointerDrag (const PointerEvent& ev)
{    if (lifted_)
    {
        liftMoved_ = liftMoved_ || std::abs (ev.pos.y - downPos_.y) > 6.0f;
        if (onReorder != nullptr)
            onReorder (*this, ev.pos.y - downPos_.y, 1);
        return;
    }


    // 손가락으로 헤더를 위아래로 밀면 트랙 목록을 스크롤한다 (Logic for iPad와 같음)
    if (! scrolled_ && std::abs (ev.pos.y - downPos_.y) > 8.0f)
        scrolled_ = true;

    if (scrolled_ && onScroll != nullptr)
        onScroll (ev.pos.y - lastPos_.y);

    lastPos_ = ev.pos;
}

void TrackHeader::pointerUp (const PointerEvent& ev)
{    if (lifted_)
    {
        lifted_ = false;
        if (onReorder != nullptr)
            onReorder (*this, ev.pos.y - downPos_.y, 2);
        return;
    }

    auto* tr = track();
    if (tr == nullptr || scrolled_)
        return;

    auto* clip = session_.selectedAnyClip();
    session_.select (tr, clip != nullptr && clip->getTrack() == tr ? clip : nullptr);

    if (ev.clicks >= 2)
        name_.showEditor();
}

void TrackHeader::showMenu (juce::Component* target)
{
    auto* tr = track();
    if (tr == nullptr)
        return;

    juce::PopupMenu presets;
    const auto current = session_.presetOf (*tr);
    for (int i = 0; i < numPresets; ++i)
    {
        const auto p = (InstrumentPreset) i;
        presets.addItem (presetName (p), true, current && *current == p, [this, p]
        {
            if (auto* t = track())
            {
                session_.undoManager().beginNewTransaction ("Change instrument");
                session_.applyPreset (*t, p);
                refresh();
            }
        });
    }

    auto* instrument = session_.instrumentOf (*tr);
    const auto currentBuiltIn = instrument != nullptr ? builtInIdOf (*instrument) : juce::String();
    presets.addSeparator();
    for (auto& b : builtInPlugins())
    {
        if (! b.isInstrument)
            continue;

        presets.addItem (b.name + " - " + b.description, true, currentBuiltIn == b.id, [this, id = b.id]
        {
            if (auto* t = track())
            {
                session_.setBuiltInInstrument (*t, id);
                refresh();
            }
        });
    }

    juce::PopupMenu m;
    m.addSectionHeader (tr->getName());
    m.addItem (u8 ("이름 바꾸기"), [this] { name_.showEditor(); });
    if (auto* tr = track(); tr != nullptr && session_.isAudioTrack (*tr))
    {
        m.addItem (u8 ("입력 듣기 (이펙트를 거쳐 바로 듣기)"), true, session_.isInputMonitoring (*tr), [this] { toggleInputMonitor(); });
        m.addItem (u8 ("튜너…"), [this]
        {
            if (auto* av = findParentComponentOfClass<ArrangeView>(); av != nullptr && av->onShowTuner)
                av->onShowTuner();
        });
    }
    if (auto* tr = track())
        m.addSubMenu (u8 ("색"), colourMenu (tr->getColour(), false, [&session = session_, id = id_] (juce::Colour colour)
        {
            if (auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session.edit(), id)))
                session.setTrackColour (*t, colour);
        }));
    const auto isStack = session_.isStack (*tr);
    auto* owner = session_.stackOf (*tr);
    if (! session_.isAudioTrack (*tr) && ! isStack)
        m.addSubMenu (u8 ("악기"), presets);
    m.addItem (isStack ? u8 ("묶음 복제 (안의 트랙까지)") : u8 ("트랙 복제"), [&session = session_, id = id_]
    {
        if (auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session.edit(), id)))
            session.duplicateTrack (*t);
    });
    // 삭제는 메뉴 첫 화면에 보이게 위쪽에 (지워도 알림의 '되돌리기'로 살린다)
    // 삭제하면 이 헤더도 곧 없어지므로 필요한 것만 복사해서 넘긴다.
    m.addItem (isStack ? u8 ("묶음 트랙 삭제 (안의 트랙은 남겨요)") : u8 ("트랙 삭제"), [&session = session_, id = id_]
    {
        if (auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session.edit(), id)))
            session.deleteTrack (*t);
    });
    m.addSeparator();

    // 묶음 (트랙 스택): 여러 트랙을 한 트랙으로 모아 볼륨·이펙트를 한꺼번에 건다
    const auto withTrack = [&session = session_, id = id_] (std::function<void (te::AudioTrack&)> fn)
    {
        return [&session, id, fn = std::move (fn)]
        {
            if (auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session.edit(), id)))
                fn (*t);
        };
    };
    if (isStack)
    {
        const auto folded = session_.stackFolded (*tr);
        m.addItem (folded ? u8 ("묶음 펴기") : u8 ("묶음 접기"), withTrack ([&session = session_, folded] (te::AudioTrack& t) { session.setStackFolded (t, ! folded); }));
        m.addItem (u8 ("묶음 풀기 (안의 트랙은 남겨요)"), withTrack ([&session = session_] (te::AudioTrack& t) { session.dissolveStack (t); }));
    }
    else if (owner != nullptr)
    {
        m.addItem (u8 ("묶음에서 빼기"), withTrack ([&session = session_] (te::AudioTrack& t) { session.removeFromStack (t); }));
    }
    else
    {
        juce::PopupMenu stacks;
        stacks.addItem (u8 ("새 묶음 만들기"), withTrack ([&session = session_] (te::AudioTrack& t) { session.createStack ({ &t }); }));
        bool any = false;
        for (auto* other : session_.tracks())
        {
            if (! session_.isStack (*other))
                continue;
            if (! any)
                stacks.addSeparator();
            any = true;
            stacks.addItem (other->getName() + u8 (" 에 넣기"), [&session = session_, id = id_, stackId = other->itemID]
            {
                auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session.edit(), id));
                auto* st = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session.edit(), stackId));
                if (t != nullptr && st != nullptr)
                    session.addToStack (*t, *st);
            });
        }
        m.addSubMenu (u8 ("묶음 (트랙 스택)"), stacks);
    }

    // 순서: 묶음에 든 트랙은 그 묶음 안에서, 그 밖의 트랙은 묶음을 한 덩어리로 넘어 다닌다
    juce::Array<te::AudioTrack*> peers;
    if (owner != nullptr)
        peers = session_.stackMembers (*owner);
    else
        for (auto* t : session_.tracks())
            if (session_.stackOf (*t) == nullptr)
                peers.add (t);
    const auto index = peers.indexOf (tr);
    m.addItem (u8 ("위로 옮기기"), index > 0, false, [&session = session_, id = id_]
    {
        if (auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session.edit(), id)))
            session.moveTrack (*t, -1);
    });
    m.addItem (u8 ("아래로 옮기기"), index < peers.size() - 1, false, [&session = session_, id = id_]
    {
        if (auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session.edit(), id)))
            session.moveTrack (*t, 1);
    });
    if (! isStack && session_.isAudioTrack (*tr))
    {
        // 여러 트랙 같이 녹음: 대기한 오디오 트랙들에 녹음 단추 한 번으로, 트랙마다 고른 입력만
        m.addItem (u8 ("녹음 대기 (대기한 트랙에 같이 녹음)"), true, session_.isRecordArmed (*tr), [&session = session_, id = id_]
        {
            if (auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session.edit(), id)))
                session.setRecordArmed (*t, ! session.isRecordArmed (*t));
        });
        juce::PopupMenu input;
        const auto now = session_.inputChannelOf (*tr);
        const char* names[] = { "입력 1+2 (스테레오)", "입력 1", "입력 2" };
        for (int ch = 0; ch < 3; ++ch)
            input.addItem (u8 (names[ch]), true, now == ch, [&session = session_, id = id_, ch]
            {
                if (auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session.edit(), id)))
                    session.setInputChannel (*t, ch);
            });
        m.addSubMenu (u8 ("녹음 입력 - ") + u8 (names[now]), input);
    }
    if (! isStack && session_.instrumentOf (*tr) != nullptr && onShowTrackParams)
        m.addItem (u8 ("트랙 설정 - 조옮김 · 세기 · 건반 범위"), [id = id_, &session = session_]
        {
            if (auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session.edit(), id)))
                if (onShowTrackParams)
                    onShowTrackParams (*t);
        });
    if (! isStack)
    {
        // 채널 스트립: 악기와 이펙트 체인을 설정 그대로 다른 트랙으로
        m.addItem (u8 ("채널 스트립 복사"), [&session = session_, id = id_]
        {
            if (auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session.edit(), id)))
                session.copyChannelStrip (*t);
        });
        if (session_.hasChannelStripCopy())
        {
            const auto from = session_.channelStripCopySource();
            if (session_.channelStripCopyHasInstrument() && ! session_.isAudioTrack (*tr))
                m.addItem (u8 ("채널 스트립 붙여넣기 - ") + from + u8 (" (악기·이펙트)"), [&session = session_, id = id_]
                {
                    if (auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session.edit(), id)))
                        session.pasteChannelStrip (*t, true);
                });
            m.addItem (u8 ("이펙트만 붙여넣기 - ") + from, [&session = session_, id = id_]
            {
                if (auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session.edit(), id)))
                    session.pasteChannelStrip (*t, false);
            });
        }
    }
    // 얼리기: 미리 오디오로 렌더해 두고 악기·이펙트를 쉬게 한다 (폰에서 CPU·배터리 아끼기). 묶음 트랙은 리전이 없어 얼릴 것이 없다
    const auto frozen = session_.isTrackFrozen (*tr);
    const auto freezing = session_.isFreezing (*tr);
    if (! isStack)
        m.addItem (freezing ? u8 ("얼리기 그만두기") : frozen ? u8 ("녹이기 (다시 실시간으로)") : u8 ("얼리기 (뒤에서 오디오로 미리 렌더)"),
                   [&session = session_, id = id_, frozen, freezing]
    {
        if (auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session.edit(), id)))
        {
            if (freezing)
                return session.cancelFreeze (*t);
            // 얼리기는 뒤에서 (재생·편집을 멈추지 않는다), 녹이기는 바로
            const auto r = frozen ? session.setTrackFrozen (*t, false) : session.startFreeze (*t);
            if (r.failed() && session.onAudioNotice)
                session.onAudioNotice (r.getErrorMessage());
        }
    });
    ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (target != nullptr ? target : this).withStandardItemHeight (44));
}

//==============================================================================
ArrangeView::ArrangeView (Session& s) : session_ (s)
{
    setOpaque (true);
    // 오토메이션 보기의 그리기 도구 (오른쪽 위): 점 · 붓 · 곡선, 붓을 계단으로
    addChildComponent (autoTools_);
    autoTools_.onChange = [this] (int i) { haptics::tick(); autoTool_ = (AutoTool) i; autoSelection_.clear(); repaint(); };
    addChildComponent (autoStepped_);
    autoStepped_.setClickingTogglesState (true);
    autoStepped_.setTooltip (u8 ("붓으로 그린 곡선을 격자마다 계단으로 (고른 점이 있으면 그 점들 사이를 계단으로)"));
    autoStepped_.onClick = [this]
    {
        haptics::tick();
        // 고른 점이 있으면 그 구간을 바로 계단으로 바꾼다
        if (autoStepped_.getToggleState() && autoSelection_.size() >= 2)
            if (auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), autoTrackId_)))
            {
                auto* param = autoParamFor (*t);
                const auto points = session_.automationFor (param);
                double lo = 1.0e12, hi = -1.0;
                for (auto i : autoSelection_)
                    if (juce::isPositiveAndBelow (i, (int) points.size()))
                        lo = std::min (lo, points[(size_t) i].beat), hi = std::max (hi, points[(size_t) i].beat);
                session_.makeAutomationSteppedFor (param, lo, hi);
                autoSelection_.clear();
                ++editCount_;
                repaint();
            }
    };
    headersFolded_ = settings::folded ("trackHeaders");

    session_.addListener (this);
    rebuildHeaders();
    motion_.tick = [this] { motionTick(); };
    startTimerHz (30);
}

ArrangeView::~ArrangeView()
{
    session_.removeListener (this);
}

void ArrangeView::editReplaced()
{
    scrollBeats_ = 0.0;
    scrollY_ = 0.0;
    drag_ = Drag::none;
    // 다른 프로젝트: 옛 프로젝트의 리전·트랙이 사라지는 움직임은 보이지 않는다
    drawnClips_.clear();
    clipGhosts_.clear();
    headerGhosts_.clear();
    selectFlash_.clear();
    lastSelectedIds_.clear();
    lastClipCount_ = -1;
    rowRemain_ = 0.0f;
    rebuildHeaders();
    repaint();
}

void ArrangeView::rebuildHeaders (bool animate)
{
    PD_PERF ("arrange.rebuildHeaders");
    const auto before = headerIds_;

    // 움직임: 줄마다 지금 보이는 자리를 기억해 두었다가 새 자리로 미끄러지게 하고, 없어지는 헤더는 그 자리에서 사라지게 한다
    std::map<te::EditItemID, float> oldTops;
    if (animate && ui::animationsEnabled())
    {
        for (int i = 0; i < headers_.size(); ++i)
            oldTops[headerIds_[i]] = trackTop (i);
        const auto now = juce::Time::getMillisecondCounterHiRes();
        juce::Array<te::EditItemID> remaining;
        for (auto* t : rows())
            remaining.add (t->itemID);
        for (int i = 0; i < headers_.size(); ++i)
            if (! remaining.contains (headerIds_[i]) && headers_[i]->isVisible())
                headerGhosts_.push_back ({ headers_[i]->getBounds().toFloat(), headers_[i]->lastName(), headers_[i]->lastColour(), now });
    }

    headers_.clear();
    headerIds_.clear();

    for (auto* t : rows())
    {
        auto* h = headers_.add (new TrackHeader (session_, *t));
        h->onScroll = [this] (float dy) { panZoom ({}, { 0.0f, dy }, 1.0f, 1.0f); };
        h->onReorder = [this] (TrackHeader& header, float dy, int phase) { reorderDrag (header, dy, phase); };
        addAndMakeVisible (h);
        headerIds_.add (t->itemID);
    }

    // 남은 줄들은 옛 자리에서 새 자리로 미끄러진다
    rowFrom_.assign ((size_t) headerIds_.size(), 0.0f);
    rowRemain_ = 0.0f;
    bool anyMoved = false;
    for (int i = 0; i < headerIds_.size(); ++i)
        if (const auto old = oldTops.find (headerIds_[i]); old != oldTops.end())
        {
            rowFrom_[(size_t) i] = old->second - (rulerHeight + (float) (i * trackHeight_ - scrollY_));
            anyMoved = anyMoved || std::abs (rowFrom_[(size_t) i]) > 0.5f;
        }
    if (anyMoved)
    {
        rowRemain_ = 1.0f;
        rowStartMs_ = juce::Time::getMillisecondCounterHiRes();
    }
    if (anyMoved || ! headerGhosts_.empty())
        startMotion();

    layoutHeaders();
    // 새로 생긴 트랙의 헤더는 살짝 커지며 나타난다 (처음 화면을 만들 때는 빼고)
    if (! before.isEmpty() && animate)
        for (int i = 0; i < headers_.size(); ++i)
            if (! before.contains (headerIds_[i]))
                ui::popIn (*headers_[i], 240);
}

//==============================================================================
// 움직임
void ArrangeView::startMotion()
{
    if (ui::animationsEnabled() && ! motion_.isTimerRunning())
        motion_.startTimer (7);
}

void ArrangeView::motionTick()
{
    const auto now = juce::Time::getMillisecondCounterHiRes();
    bool busy = false;

    if (rowRemain_ > 0.0f)
    {
        const auto t = (float) ((now - rowStartMs_) / 240.0);
        rowRemain_ = 1.0f - theme::motion::ease (t);
        if (t >= 1.0f)
            rowRemain_ = 0.0f;
        layoutHeaders();
        busy = busy || rowRemain_ > 0.0f;
    }

    const auto expired = [now] (double start, double ms) { return now - start > ms; };
    headerGhosts_.erase (std::remove_if (headerGhosts_.begin(), headerGhosts_.end(), [&] (const HeaderGhost& g) { return expired (g.startMs, 200.0); }), headerGhosts_.end());
    clipGhosts_.erase (std::remove_if (clipGhosts_.begin(), clipGhosts_.end(), [&] (const ClipGhost& g) { return expired (g.startMs, 180.0); }), clipGhosts_.end());
    selectFlash_.erase (std::remove_if (selectFlash_.begin(), selectFlash_.end(), [&] (const auto& f) { return expired (f.second, 260.0); }), selectFlash_.end());
    busy = busy || ! headerGhosts_.empty() || ! clipGhosts_.empty() || ! selectFlash_.empty();

    repaint();
    if (! busy)
        motion_.stopTimer();
}

void ArrangeView::detectRemovedClips()
{
    // 리전 수가 줄었을 때만 따져 본다 (지운 리전은 그 자리에서 살짝 줄며 사라진다)
    int count = 0;
    for (auto* t : session_.tracks())
        count += t->getClips().size();
    const auto shrank = lastClipCount_ >= 0 && count < lastClipCount_;
    lastClipCount_ = count;
    if (! shrank || ! ui::animationsEnabled())
        return;

    std::set<juce::uint64> existing;
    for (auto* t : session_.tracks())
        for (auto* c : t->getClips())
            existing.insert (c->itemID.getRawID());
    const auto now = juce::Time::getMillisecondCounterHiRes();
    for (const auto& d : drawnClips_)
        if (existing.count (d.id.getRawID()) == 0)
            clipGhosts_.push_back ({ d.bounds, d.colour, now });
    if (! clipGhosts_.empty())
        startMotion();
}

void ArrangeView::noteSelection()
{
    std::vector<te::EditItemID> now;
    for (auto* c : selectedClips())
        now.push_back (c->itemID);
    if (now == lastSelectedIds_)
        return;
    if (ui::animationsEnabled())
    {
        const auto ms = juce::Time::getMillisecondCounterHiRes();
        for (const auto& id : now)
            if (std::find (lastSelectedIds_.begin(), lastSelectedIds_.end(), id) == lastSelectedIds_.end())
                selectFlash_.push_back ({ id, ms });
        if (! selectFlash_.empty())
            startMotion();
    }
    lastSelectedIds_ = std::move (now);
}

void ArrangeView::paintMotion (juce::Graphics& g)
{
    const auto now = juce::Time::getMillisecondCounterHiRes();

    // 지운 리전: 그 자리에서 살짝 줄며 흐려진다
    for (const auto& ghost : clipGhosts_)
    {
        const auto t = juce::jlimit (0.0f, 1.0f, (float) ((now - ghost.startMs) / 180.0));
        const auto k = theme::motion::ease (t);
        const auto b = ghost.bounds.withSizeKeepingCentre (ghost.bounds.getWidth() * (1.0f - 0.08f * k), ghost.bounds.getHeight() * (1.0f - 0.3f * k));
        g.setColour (ghost.colour.withMultipliedAlpha (0.85f * (1.0f - k)));
        g.fillRoundedRectangle (b, 4.0f);
    }

    // 새로 고른 리전: 테두리가 한 번 밖으로 퍼지며 사라진다
    if (! selectFlash_.empty())
    {
        const auto list = rows();
        for (const auto& [id, start] : selectFlash_)
        {
            auto* c = te::findClipForID (session_.edit(), id);
            if (c == nullptr || c->getClipSlot() != nullptr) // Loop Grid 칸의 루프는 트랙 화면에 없다
                continue;
            const auto row = list.indexOf (dynamic_cast<te::AudioTrack*> (c->getTrack()));
            if (row < 0)
                continue;
            const auto t = juce::jlimit (0.0f, 1.0f, (float) ((now - start) / 260.0));
            const auto k = theme::motion::ease (t);
            const auto b = clipBounds (*c, row).expanded (1.0f + 5.0f * k);
            g.setColour (theme::text.withAlpha (0.55f * (1.0f - t)));
            g.drawRoundedRectangle (b, 5.0f + 3.0f * k, 2.0f);
        }
    }
}

void ArrangeView::reorderDrag (TrackHeader& header, float dy, int phase)
{
    const auto from = headers_.indexOf (&header);
    if (from < 0)
        return;

    // 놓일 자리: 집은 헤더의 가운데가 지나간 줄 수만큼
    const auto steps = juce::roundToInt (dy / (float) trackHeight_);
    auto to = juce::jlimit (0, headers_.size() - 1, from + steps);

    // 묶음(트랙 스택)은 한 덩어리다: 묶음에 든 트랙은 제 묶음 안에서만 움직이고,
    // 그 밖의 트랙은 남의 묶음 한가운데에 놓이지 않고 그 묶음의 위나 아래 끝으로 간다
    int unitDelta = 0;
    const auto list = rows();
    if (list.size() == headers_.size() && juce::isPositiveAndBelow (from, list.size()))
    {
        const auto unitOf = [&] (int row)
        {
            auto* owner = session_.stackOf (*list[row]);
            return owner != nullptr ? owner : list[row];
        };
        auto* dragged = list[from];
        if (auto* owner = session_.stackOf (*dragged))
        {
            int first = from, last = from;
            while (first > 0 && session_.stackOf (*list[first - 1]) == owner)
                --first;
            while (last < list.size() - 1 && session_.stackOf (*list[last + 1]) == owner)
                ++last;
            to = juce::jlimit (first, last, to);
            unitDelta = to - from;
        }
        else
        {
            if (unitOf (to) == dragged)
                to = from; // 제 묶음 안에서는 움직인 것이 아니다
            else if (to > from)
                while (to < list.size() - 1 && unitOf (to + 1) == unitOf (to))
                    ++to;
            else
                while (to > 0 && unitOf (to - 1) == unitOf (to))
                    --to;

            te::AudioTrack* previous = nullptr;
            for (int row = juce::jmin (from, to); row <= juce::jmax (from, to); ++row)
                if (auto* unit = unitOf (row); unit != dragged && unit != previous)
                {
                    ++unitDelta;
                    previous = unit;
                }
            if (to < from)
                unitDelta = -unitDelta;
        }
    }

    if (phase == 2)
    {
        reorderFrom_ = reorderTo_ = -1;
        header.setTransform ({});
        header.setAlpha (1.0f);
        const auto id = headerIds_[from];
        if (unitDelta != 0)
            if (auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), id)))
            {
                session_.moveTrack (*t, unitDelta);
                haptics::tick();
                ++editCount_;
            }
        layoutHeaders();
        repaint();
        return;
    }

    if (to != reorderTo_ && phase == 1)
        haptics::tick(); // 한 줄 넘어갈 때마다 톡
    reorderFrom_ = from;
    reorderTo_ = to;
    header.toFront (false);
    header.setAlpha (0.86f);
    // 집어 든 헤더는 손가락을 따라가고 살짝 커진다
    const auto c = header.getBounds().toFloat().getCentre();
    header.setTransform (juce::AffineTransform::scale (1.03f, 1.03f, c.x, c.y).translated (0.0f, dy));
    repaint();
}

void ArrangeView::layoutHeaders()
{
    const auto compact = getWidth() < 640;
    headerWidth_ = headersFolded_ ? 64 : (compact ? 132 : theme::density::pick (190, 168));

    for (int i = 0; i < headers_.size(); ++i)
    {
        auto* h = headers_[i];
        h->setCompact (compact);
        h->setFolded (headersFolded_);
        const auto top = (int) std::round (trackTop (i));
        h->setBounds (0, top, headerWidth_, (int) trackHeight_);
        h->setVisible (top + (int) trackHeight_ > (int) rulerHeight && top < getHeight());
    }

    // 헤더가 눈금자 위로 올라가지 않게 잘라 낸다.
    for (auto* h : headers_)
        if (h->getY() < (int) rulerHeight)
            h->setBounds (h->getBounds().withTrimmedTop ((int) rulerHeight - h->getY()));

}

void ArrangeView::setHeadersFolded (bool f)
{
    if (f == headersFolded_)
        return;
    haptics::tick();
    headersFolded_ = f;
    settings::setFolded ("trackHeaders", f);
    layoutHeaders();
    repaint();
}

void ArrangeView::updateAutoTools()
{
    const auto on = mode_ == Mode::automation;
    autoTools_.setVisible (on);
    autoStepped_.setVisible (on);
    if (! on)
        autoSelection_.clear();
    const auto w = 186, h = 36;
    autoTools_.setBounds (getWidth() - w - 72, (int) rulerHeight + 6, w, h);
    autoStepped_.setBounds (getWidth() - 64, (int) rulerHeight + 6, 56, h);
}

void ArrangeView::resized()
{
    // 사용자가 핀치로 바꾸기 전에는 화면 밀도에 맞춘 기본 높이 (큰 화면은 트랙이 더 많이 보이게)
    if (! trackHeightChosen_)
        {
        // 8인치 태블릿 가로처럼 낮은 화면은 트랙이 한 줄이라도 더 보이게 (M·S 단추는 그대로 손가락 크기)
        auto* top = getTopLevelComponent();
        const auto screenH = top != nullptr && top != this ? top->getHeight() : 800;
        trackHeight_ = screenH < 700 ? 60.0 : theme::density::pick (76.0, 64.0);
    }
    rulerBand_ = theme::density::pick (44.0f, 36.0f);
    rulerHeight = rulerBand_ + chordLaneHeightNow();
    clampView();
    layoutHeaders();
    updateAutoTools();
}

void ArrangeView::syncChordLane()
{
    const auto wanted = rulerBand_ + chordLaneHeightNow();
    if (std::abs (wanted - rulerHeight) < 0.5f)
        return;
    rulerHeight = wanted;
    clampView();
    layoutHeaders();
    repaint();
}

void ArrangeView::clampView()
{
    pixelsPerBeat_ = juce::jlimit (3.0, 200.0, pixelsPerBeat_);
    trackHeight_ = juce::jlimit (40.0, 160.0, trackHeight_);

    const auto visibleBeats = (getWidth() - headerWidth_) / pixelsPerBeat_;
    scrollBeats_ = juce::jlimit (0.0, juce::jmax (0.0, session_.songLengthBeats() + 32.0 - visibleBeats), scrollBeats_);

    const auto contentHeight = headers_.size() * trackHeight_ + 70.0;
    scrollY_ = juce::jlimit (0.0, juce::jmax (0.0, contentHeight - (getHeight() - rulerHeight)), scrollY_);
}

void ArrangeView::revealRows (int first, int last)
{
    if (first < 0 || last < first)
        return;
    const auto view = (double) (getHeight() - rulerHeight);
    const auto top = first * trackHeight_, bottom = (last + 1) * trackHeight_;
    if (top >= scrollY_ && bottom <= scrollY_ + view)
        return;
    // 다 들어가면 아래 끝을 맞추고(위 줄도 같이 보이게), 안 들어가면 첫 줄을 맨 위에
    scrollY_ = bottom - top <= view ? juce::jmin (top, juce::jmax (0.0, bottom - view)) : top;
    if (bottom - top <= view && top < scrollY_)
        scrollY_ = top;
    clampView();
    layoutHeaders();
    repaint();
}

juce::Point<float> ArrangeView::pointFor (double beat, int trackIndex) const
{
    return { beatToX (beat), trackTop (trackIndex) + (float) trackHeight_ * 0.5f };
}

juce::Rectangle<float> ArrangeView::clipBounds (const te::Clip& c, int trackIndex) const
{
    const auto start = session_.clipStartBeat (c);
    const auto len = session_.clipLengthBeats (c);
    return { beatToX (start), trackTop (trackIndex) + 5.0f, (float) (len * pixelsPerBeat_), (float) trackHeight_ - 13.0f };
}

ArrangeView::Hit ArrangeView::hitTest (juce::Point<float> p, PointerKind kind) const
{
    Hit hit;
    if (p.x < lanesLeft() || p.y < rulerHeight)
        return hit;

    const auto allTracks = rows();
    const auto index = trackIndexAt (p.y);
    if (! juce::isPositiveAndBelow (index, allTracks.size()))
        return hit;

    hit.trackIndex = index;
    hit.track = allTracks[index];

    const auto& clips = hit.track->getClips();
    for (int i = clips.size(); --i >= 0;)
    {
        const auto b = clipBounds (*clips[i], index);
        if (b.contains (p))
        {
            hit.clip = clips[i];
            const auto edge = juce::jmin (PointerInput::grabMargin (kind) + 4.0f, b.getWidth() * 0.3f);
            hit.onRightEdge = p.x > b.getRight() - edge;
            break;
        }
    }

    return hit;
}

//==============================================================================
std::vector<te::Clip*> ArrangeView::selectedClips() const
{
    std::vector<te::Clip*> result;
    if (auto* primary = session_.selectedAnyClip(); primary != nullptr && primary->getClipSlot() == nullptr) // Loop Grid 칸의 루프는 트랙 화면에 없다
        result.push_back (primary);

    for (const auto& id : extraSelection_)
        if (auto* c = te::findClipForID (session_.edit(), id))
            if (std::find (result.begin(), result.end(), c) == result.end())
                result.push_back (c);

    return result;
}

bool ArrangeView::isSelected (const te::Clip* c) const
{
    return c != nullptr && (c == session_.selectedAnyClip() || extraSelection_.count (c->itemID) > 0);
}

bool ArrangeView::perform (Action action)
{
    const auto clips = selectedClips();
    auto* clip = session_.selectedAnyClip();
    const auto allTracks = rows();

    switch (action)
    {
        case Action::deleteSelection:
            if (clips.empty())
                return false;
            session_.batch ("Delete clips", [&]
            {
                std::vector<te::EditItemID> ids;
                for (auto* c : clips)
                    ids.push_back (c->itemID);
                for (const auto& id : ids)
                    if (auto* c = te::findClipForID (session_.edit(), id))
                        session_.deleteClip (*c);
            });
            extraSelection_.clear();
            ++editCount_;
            return true;

        case Action::duplicateSelection:
            if (clip != nullptr)
                session_.duplicateClip (*clip);
            extraSelection_.clear();
            ++editCount_;
            return clip != nullptr;

        case Action::copy:
        case Action::cut:
            if (clips.empty())
                return false;
            session_.copyClips (clips);
            if (action == Action::cut)
                perform (Action::deleteSelection);
            return true;

        case Action::paste:
        {
            auto* target = session_.selectedTrack();
            if (! session_.hasClipboard() || target == nullptr)
                return false;
            // Logic처럼 재생 위치(스냅)에 붙인다
            const auto at = std::round (session_.positionBeats() / snapGrid()) * snapGrid();
            const auto pasted = session_.pasteClips (*target, at);
            extraSelection_.clear();
            for (auto* c : pasted)
                extraSelection_.insert (c->itemID);
            ++editCount_;
            repaint();
            return ! pasted.empty();
        }

        case Action::selectAll:
            extraSelection_.clear();
            for (auto* t : allTracks)
                for (auto* c : t->getClips())
                    extraSelection_.insert (c->itemID);
            repaint();
            return true;

        case Action::nudgeLeft:
        case Action::nudgeRight:
            if (clip != nullptr)
                session_.moveClip (*clip, session_.clipStartBeat (*clip) + (action == Action::nudgeLeft ? -1.0 : 1.0), nullptr);
            return clip != nullptr;

        case Action::nudgeUp:
        case Action::nudgeDown:
        {
            if (clip == nullptr)
                return false;

            const auto index = allTracks.indexOf (dynamic_cast<te::AudioTrack*> (clip->getTrack()));
            const auto target = index + (action == Action::nudgeUp ? -1 : 1);
            if (juce::isPositiveAndBelow (target, allTracks.size()))
                session_.moveClip (*clip, session_.clipStartBeat (*clip), allTracks[target]);
            return true;
        }

        case Action::zoomIn:
        case Action::zoomOut:
            panZoom ({ lanesLeft() + 40.0f, rulerHeight }, {}, action == Action::zoomIn ? 1.25f : 0.8f, 1.0f);
            return true;

        default:
            return false;
    }
}

//==============================================================================
void ArrangeView::pointerDown (const PointerEvent& ev)
{
    downEvent_ = lastEvent_ = ev;
    moved_ = false;
    drag_ = Drag::none;
    dragClipId_ = {};
    originals_.clear();

    if (ev.pos.x < lanesLeft())
    {
        // 왼쪽 위 칸을 톡 = 트랙 헤더 접기 ↔ 펴기, 코드 트랙 머리 칸 = 코드 트랙 메뉴
        if (cornerArea().contains (ev.pos))
            setHeadersFolded (! headersFolded_);
        else if (chordLaneVisible() && chordHeaderArea().contains (ev.pos))
        {
            drag_ = Drag::done;
            showChordLaneMenu (-1, session_.floorToBar (juce::jmax (0.0, session_.positionBeats())), ev.pos);
        }
        return;
    }

    // 코드 트랙 줄: 코드를 끌면 옮기고, 톡 = 고치기 (빈 곳 = 새 코드)
    if (chordLaneVisible() && ev.pos.y >= rulerBand_ && ev.pos.y < rulerHeight)
    {
        chordLaneDown (ev);
        return;
    }

    // 눈금자 (Logic iPad처럼): 아래쪽 줄·재생헤드 근처 = 재생헤드 잡고 끌기, 위쪽 노란 띠 줄 = 사이클 구간 끌기,
    //   톡 = 거기로 이동(뗄 때), 두 번 톡 = 거기서 재생 / 정지
    if (ev.pos.y < rulerBand_)
    {
        // 마커 깃발을 톡 = 그 자리로
        if (const auto marker = markerAt (ev.pos, ev.kind); marker >= 0 && ev.clicks < 2)
        {
            session_.seek (session_.markers()[(size_t) marker].beat);
            haptics::tick();
            drag_ = Drag::done;
            repaint();
            return;
        }
        const auto headX = beatToX (session_.positionBeats());
        const auto nearHead = std::abs (ev.pos.x - headX) <= playheadGrab (ev.kind);
        if (ev.clicks >= 2)
        {
            if (session_.isPlaying())
                session_.togglePlay();
            else
            {
                session_.seek (juce::jmax (0.0, std::floor (xToBeat (ev.pos.x))));
                session_.togglePlay();
            }
            drag_ = Drag::done;
            return;
        }

        const auto loopRow = ev.pos.y < rulerBand_ * 0.42f;
        if (nearHead || ! loopRow)
        {
            drag_ = Drag::playhead;
            scrubGrabbedHead_ = nearHead;
            scrubOffset_ = nearHead ? headX - ev.pos.x : 0.0f;
            scrubLastBar_ = session_.barIndexAt (session_.positionBeats());
            if (nearHead)
                haptics::tick(); // 잡혔다는 느낌
            repaint();
            return;
        }

        drag_ = Drag::ruler;
        return;
    }

    if (mode_ == Mode::automation && autoPointerDown (ev))
        return;

    const auto hit = hitTest (ev.pos, ev.kind);
    const auto selectMode = selectMod_ || ev.mods.isShiftDown();

    if (hit.clip != nullptr)
    {
        // Select: 여러 클립 골랐다 풀기
        if (selectMode)
        {
            if (isSelected (hit.clip) && session_.selectedAnyClip() != hit.clip)
                extraSelection_.erase (hit.clip->itemID);
            else if (! isSelected (hit.clip))
            {
                if (auto* primary = session_.selectedAnyClip())
                    extraSelection_.insert (primary->itemID);
                session_.select (hit.track, hit.clip);
            }
            drag_ = Drag::done;
            repaint();
            return;
        }

        // Split: 누른 자리(스냅)에서 자르기
        if (mode_ == Mode::split)
        {
            const auto beat = std::round (xToBeat (ev.pos.x) / snapGrid()) * snapGrid();
            if (session_.splitClip (*hit.clip, beat) != nullptr)
                ++editCount_;
            drag_ = Drag::done;
            repaint();
            return;
        }

        if (! isSelected (hit.clip))
            extraSelection_.clear();
        session_.select (hit.track, hit.clip);

        if (ev.clicks >= 2 && dynamic_cast<te::MidiClip*> (hit.clip) != nullptr)
        {
            drag_ = Drag::done; // 떼는 순간 선택이 풀리지 않게
            if (onOpenEditor != nullptr)
                onOpenEditor();
            return;
        }

        // 고른 오디오 리전의 위쪽 모서리 손잡이 = 페이드 (Logic 의 페이드 도구처럼 안쪽으로 끈다)
        if (const auto handle = fadeHandleAt (*hit.clip, hit.trackIndex, ev.pos, ev.kind); handle != 0 && mode_ == Mode::trim)
        {
            drag_ = handle == 1 ? Drag::fadeIn : Drag::fadeOut;
            dragClipId_ = hit.clip->itemID;
            fadeMovedOnce_ = false;
            fadeStartBeats_ = handle == 1 ? session_.clipFadeInBeats (*hit.clip) : session_.clipFadeOutBeats (*hit.clip);
            haptics::tick();
            return;
        }

        drag_ = hit.onRightEdge ? Drag::resize : Drag::move;
        dragClipId_ = hit.clip->itemID;

        const auto allTracks = rows();
        for (auto* c : selectedClips())
            originals_.push_back ({ c->itemID, session_.clipStartBeat (*c), session_.clipLengthBeats (*c),
                                    allTracks.indexOf (dynamic_cast<te::AudioTrack*> (c->getTrack())) });

        ghostDeltaBeats_ = 0.0;
        ghostDeltaTracks_ = 0;
        ghostLength_ = session_.clipLengthBeats (*hit.clip);
        return;
    }

    if (hit.track != nullptr && ev.clicks >= 2)
    {
        const auto start = session_.floorToBar (xToBeat (ev.pos.x));
        if (session_.createClip (*hit.track, start, session_.beatsPerBarAt (start)) == nullptr)
            session_.select (hit.track, nullptr); // 묶음 트랙에는 리전이 생기지 않는다: 트랙만 고른다
        extraSelection_.clear();
        ++editCount_;
        drag_ = Drag::done;
        return;
    }

    // 빈 레인에서 재생헤드 선을 잡으면 끌기 (손가락으로 헤드까지 올라가지 않아도 되게)
    if (hit.clip == nullptr && ev.pos.x >= lanesLeft())
    {
        const auto headX = beatToX (session_.positionBeats());
        if (std::abs (ev.pos.x - headX) <= playheadGrab (ev.kind) * 0.6f)
        {
            drag_ = Drag::playhead;
            scrubGrabbedHead_ = true;
            scrubOffset_ = headX - ev.pos.x;
            scrubLastBar_ = session_.barIndexAt (session_.positionBeats());
            haptics::tick();
            repaint();
            return;
        }
    }

    if (ev.kind == PointerKind::touch)
        drag_ = Drag::touchPending;
}

void ArrangeView::scrubTo (float x)
{
    // 가장자리로 끌면 화면이 따라간다
    const auto edge = 32.0f;
    if (x > (float) getWidth() - edge)
        scrollBeats_ += (x - ((float) getWidth() - edge)) / pixelsPerBeat_ * 0.5;
    else if (x < lanesLeft() + edge && scrollBeats_ > 0.0)
        scrollBeats_ = juce::jmax (0.0, scrollBeats_ - (lanesLeft() + edge - x) / pixelsPerBeat_ * 0.5);
    clampView();

    const auto beat = juce::jmax (0.0, xToBeat (x + scrubOffset_));
    session_.seek (beat);
    const auto bar = session_.barIndexAt (beat);
    if (bar != scrubLastBar_)
    {
        scrubLastBar_ = bar;
        haptics::tick(); // 마디를 지날 때마다 톡
    }
    repaint();
}

void ArrangeView::pointerDrag (const PointerEvent& ev)
{
    if (ev.pos.getDistanceFrom (downEvent_.pos) > 6.0f)
        moved_ = true;

    const auto dxBeats = (ev.pos.x - downEvent_.pos.x) / pixelsPerBeat_;
    const auto grid = snapGrid();

    switch (drag_)
    {
        case Drag::ruler:
            repaint();
            break;

        case Drag::chord:
            if (moved_)
            {
                // 격자에 맞춰 옮긴다 (잡은 자리와 코드 처음 사이를 지킨다)
                const auto wanted = juce::jmax (0.0, xToBeat (ev.pos.x) - chordGrabOffset_);
                const auto snapped = juce::jmax (0.0, std::round (wanted / grid) * grid);
                if (std::abs (snapped - chordDragBeat_) > 1.0e-9)
                {
                    chordDragBeat_ = snapped;
                    haptics::tick();
                }
                repaint();
            }
            break;

        case Drag::marquee:
            marquee_ = juce::Rectangle<float> (downEvent_.pos, ev.pos);
            selectInMarquee();
            repaint();
            break;

        case Drag::playhead:
            // 헤드를 잡았으면 바로 따라오고, 다른 곳에서 시작했으면 조금 움직인 뒤부터 (톡과 구분)
            if (scrubGrabbedHead_ || moved_)
                scrubTo (ev.pos.x);
            break;

        case Drag::fadeIn:
        case Drag::fadeOut:
            if (auto* clip = te::findClipForID (session_.edit(), dragClipId_); clip != nullptr && moved_)
            {
                // 잡은 자리에서 움직인 만큼만 바꾼다 (손잡이를 잡는 순간 값이 튀지 않게), 격자의 절반 단위로
                const auto step = grid * 0.5;
                const auto length = session_.clipLengthBeats (*clip);
                const auto wanted = fadeStartBeats_ + (drag_ == Drag::fadeIn ? dxBeats : -dxBeats);
                const auto fade = juce::jlimit (0.0, length, std::round (wanted / step) * step);
                if (drag_ == Drag::fadeIn)
                    session_.setClipFades (*clip, fade, -1.0, ! fadeMovedOnce_);
                else
                    session_.setClipFades (*clip, -1.0, fade, ! fadeMovedOnce_);
                fadeMovedOnce_ = true;
                repaint();
            }
            break;

        case Drag::autoBrush:
        {
            const auto tracks = rows();
            for (int i = 0; i < tracks.size(); ++i)
                if (tracks[i]->itemID == autoTrackId_)
                {
                    brushPoints_.push_back ({ xToBeat (ev.pos.x), autoYToValue (i, ev.pos.y) });
                    autoReadout_ = session_.automationTextFor (autoParamFor (*tracks[i]), brushPoints_.back().value);
                    autoReadoutAt_ = ev.pos;
                }
            repaint();
            break;
        }

        case Drag::autoCurve:
        {
            const auto tracks = rows();
            for (int i = 0; i < tracks.size(); ++i)
                if (tracks[i]->itemID == autoTrackId_ && moved_)
                {
                    const auto c = juce::jlimit (-1.0f, 1.0f, curveStart_ + (autoDownPos_.y - ev.pos.y) / juce::jmax (30.0f, (float) trackHeight_ * 0.8f));
                    session_.setAutomationCurveFor (autoParamFor (*tracks[i]), autoIndex_, c, ! autoMovedOnce_);
                    autoMovedOnce_ = true;
                    repaint();
                }
            break;
        }

        case Drag::autoPoint:
        {
            const auto tracks = rows();
            // 고른 점이 여럿이고 잡은 점이 그중 하나면 함께 움직인다
            if (autoSelection_.size() >= 2 && autoSelection_.count (autoIndex_) != 0 && moved_)
            {
                for (int i = 0; i < tracks.size(); ++i)
                    if (tracks[i]->itemID == autoTrackId_)
                    {
                        auto* param = autoParamFor (*tracks[i]);
                        const auto points = session_.automationFor (param);
                        if (! juce::isPositiveAndBelow (autoIndex_, (int) points.size()))
                            break;
                        const auto& held = points[(size_t) autoIndex_];
                        const auto beat = juce::jmax (0.0, std::round (xToBeat (ev.pos.x) / grid) * grid);
                        const auto value = autoYToValue (i, ev.pos.y);
                        const std::vector<int> chosen (autoSelection_.begin(), autoSelection_.end());
                        const auto heldValue = held.value;
                        const auto now = session_.moveAutomationPointsFor (param, chosen, beat - held.beat, value - heldValue, ! autoMovedOnce_);
                        autoMovedOnce_ = true;
                        autoSelection_ = std::set<int> (now.begin(), now.end());
                        // 잡은 점의 새 번호
                        const auto after = session_.automationFor (param);
                        for (auto n : now)
                            if (std::abs (after[(size_t) n].beat - beat) < 1.0e-6)
                                autoIndex_ = n;
                        autoReadout_ = session_.automationTextFor (param, value);
                        autoReadoutAt_ = { beatToX (beat), autoValueToY (i, value) };
                        repaint();
                    }
                break;
            }
            for (int i = 0; i < tracks.size(); ++i)
            {
                if (tracks[i]->itemID != autoTrackId_ || ! moved_)
                    continue;
                // 박은 격자에 붙이고, 값은 손가락 높이 그대로
                const auto beat = juce::jmax (0.0, std::round (xToBeat (ev.pos.x) / grid) * grid);
                const auto value = autoYToValue (i, ev.pos.y);
                autoIndex_ = session_.moveAutomationPointFor (autoParamFor (*tracks[i]), autoIndex_, beat, value, ! autoMovedOnce_);
                autoMovedOnce_ = true;
                autoReadout_ = session_.automationTextFor (autoParamFor (*tracks[i]), value);
                autoReadoutAt_ = { beatToX (beat), autoValueToY (i, value) };
                repaint();
            }
            break;
        }

        case Drag::autoPending:
            // 빈 곳을 끌면: 손가락은 화면 이동, 마우스는 아무 일도 안 한다 (톡해야 점이 찍힌다)
            if (! moved_ || ev.kind != PointerKind::touch)
                break;
            drag_ = Drag::touchPan;
            panZoom (ev.pos, ev.pos - lastEvent_.pos, 1.0f, 1.0f);
            break;

        case Drag::touchPending:
            if (! moved_)
                break;
            drag_ = Drag::touchPan;
            [[fallthrough]];

        case Drag::touchPan:
            panZoom (ev.pos, ev.pos - lastEvent_.pos, 1.0f, 1.0f);
            break;

        case Drag::move:
            if (moved_ && ! originals_.empty())
            {
                auto delta = std::round (dxBeats / grid) * grid;
                auto dTracks = trackIndexAt (ev.pos.y) - trackIndexAt (downEvent_.pos.y);
                const auto numTracks = rows().size();
                for (const auto& o : originals_)
                {
                    delta = juce::jmax (delta, -o.start);
                    dTracks = juce::jlimit (-o.track, numTracks - 1 - o.track, dTracks);
                }
                if (snapOn_ && (delta != ghostDeltaBeats_ || dTracks != ghostDeltaTracks_))
                    haptics::tick(); // 칸에 걸릴 때마다 톡
                ghostDeltaBeats_ = delta;
                ghostDeltaTracks_ = dTracks;
                repaint();
            }
            break;

        case Drag::resize:
            if (moved_)
            {
                if (auto* c = te::findClipForID (session_.edit(), dragClipId_))
                {
                    const auto length = juce::jmax (1.0, std::round ((session_.clipLengthBeats (*c) + dxBeats) / grid) * grid);
                    if (snapOn_ && length != ghostLength_)
                        haptics::tick();
                    ghostLength_ = length;
                }
                repaint();
            }
            break;

        case Drag::none:
        case Drag::done:
            break;
    }

    lastEvent_ = ev;
}

void ArrangeView::pointerUp (const PointerEvent& ev)
{
    const auto allTracks = rows();
    auto* clip = te::findClipForID (session_.edit(), dragClipId_);

    switch (drag_)
    {
        case Drag::chord:
        {
            const auto index = chordDragIndex_;
            chordDragIndex_ = -1;
            if (moved_ && index >= 0)
                session_.moveChord (index, chordDragBeat_);
            else if (! moved_ && onEditChord)
            {
                const auto events = session_.chordEvents();
                const auto beat = index >= 0 && index < (int) events.size() ? events[(size_t) index].beat
                                                                             : juce::jmax (0.0, std::floor (xToBeat (ev.pos.x) / snapGrid()) * snapGrid());
                onEditChord (beat, index);
            }
            break;
        }

        case Drag::ruler:
        {
            const auto a = xToBeat (downEvent_.pos.x);
            const auto b = xToBeat (ev.pos.x);
            if (moved_)
            {
                const auto start = session_.floorToBar (juce::jmin (a, b));
                const auto end = juce::jmax (start + session_.beatsPerBarAt (start), session_.ceilToBar (juce::jmax (a, b)));
                session_.setLoopRange (start, end);
                session_.setLoopEnabled (true);
            }
            else
            {
                session_.seek (juce::jmax (0.0, std::round (b)));
            }
            break;
        }

        case Drag::playhead:
            if (! moved_ && ! scrubGrabbedHead_)
                session_.seek (juce::jmax (0.0, std::round (xToBeat (ev.pos.x)))); // 톡 = 가까운 박으로
            break;

        case Drag::move:
            if (moved_ && (ghostDeltaBeats_ != 0.0 || ghostDeltaTracks_ != 0))
            {
                const auto copy = copyMod_ || ev.mods.isAltDown();
                session_.batch (copy ? "Copy clips" : "Move clips", [&]
                {
                    for (const auto& o : originals_)
                    {
                        auto* c = te::findClipForID (session_.edit(), o.id);
                        if (c == nullptr)
                            continue;

                        if (copy)
                            c = session_.duplicateClip (*c);

                        if (c != nullptr)
                            session_.moveClip (*c, o.start + ghostDeltaBeats_, allTracks[o.track + ghostDeltaTracks_]);
                    }
                });
                ++editCount_;
            }
            break;

        case Drag::resize:
            if (clip != nullptr && moved_ && ghostLength_ != session_.clipLengthBeats (*clip))
            {
                session_.resizeClip (*clip, ghostLength_);
                ++editCount_;
            }
            break;

        case Drag::touchPending:
        case Drag::none:
        {
            const auto index = trackIndexAt (ev.pos.y);
            if (! moved_ && ev.pos.x >= lanesLeft() && ev.pos.y >= rulerHeight && juce::isPositiveAndBelow (index, allTracks.size()))
            {
                extraSelection_.clear();
                session_.select (allTracks[index], nullptr);
            }
            break;
        }

        case Drag::autoPending:
        {
            // 톡 = 그 자리에 점 찍기
            const auto index = trackIndexAt (ev.pos.y);
            if (! moved_ && juce::isPositiveAndBelow (index, allTracks.size()))
            {
                const auto g = snapGrid();
                const auto beat = juce::jmax (0.0, std::round (xToBeat (ev.pos.x) / g) * g);
                session_.addAutomationPointFor (autoParamFor (*allTracks[index]), beat, autoYToValue (index, ev.pos.y));
                session_.select (allTracks[index], nullptr);
                haptics::tick();
                ++editCount_;
            }
            break;
        }

        case Drag::autoPoint:
            if (autoMovedOnce_)
                ++editCount_;
            break;

        case Drag::autoBrush:
            finishBrush();
            break;

        case Drag::autoCurve:
            if (autoMovedOnce_)
                ++editCount_;
            break;

        case Drag::fadeIn:
        case Drag::fadeOut:
            if (fadeMovedOnce_)
                ++editCount_;
            break;

        case Drag::marquee:
        case Drag::touchPan:
        case Drag::done:
            break;
    }
    marquee_ = {};
    autoReadout_.clear();
    autoIndex_ = -1;

    drag_ = Drag::none;
    dragClipId_ = {};
    originals_.clear();
    repaint();
}

void ArrangeView::pointerCancel()
{
    chordDragIndex_ = -1;
    drag_ = Drag::none;
    dragClipId_ = {};
    originals_.clear();
    repaint();
}

void ArrangeView::pointerHover (const PointerEvent& ev)
{
    const auto hit = hitTest (ev.pos, ev.kind);
    if (mode_ == Mode::split)
    {
        setMouseCursor (hit.clip != nullptr ? juce::MouseCursor::IBeamCursor : juce::MouseCursor::NormalCursor);
        return;
    }

    setMouseCursor (hit.clip == nullptr ? juce::MouseCursor::NormalCursor
                    : hit.onRightEdge   ? juce::MouseCursor::LeftRightResizeCursor
                                        : juce::MouseCursor::DraggingHandCursor);
}

bool ArrangeView::longPressBegan (const PointerEvent& ev)
{
    // 오토메이션: 점을 길게 누르면 지운다. 빈 곳을 길게 누르면 메뉴 (범위 선택은 리전용이라 여기서는 안 쓴다)
    if (mode_ == Mode::automation && ev.pos.x >= lanesLeft() && ev.pos.y >= rulerHeight)
    {
        const auto tracks = rows();
        const auto index = trackIndexAt (ev.pos.y);
        // 붓 · 곡선은 천천히 그려도 끊지 않는다
        if (drag_ == Drag::autoBrush || drag_ == Drag::autoCurve)
            return true;
        // 고른 점을 길게 = 고른 점들의 메뉴
        if (! autoSelection_.empty() && autoSelection_.count (autoIndex_) != 0)
            return false;
        if (drag_ == Drag::autoPoint && ! moved_ && juce::isPositiveAndBelow (index, tracks.size()) && autoIndex_ >= 0)
        {
            session_.removeAutomationPointFor (autoParamFor (*tracks[index]), autoIndex_);
            haptics::tick();
            ++editCount_;
            drag_ = Drag::done;
            autoIndex_ = -1;
            repaint();
            return true;
        }
        return false;
    }

    // 빈 레인을 길게 누르면 범위 선택: 그대로 끌어 네모 안의 리전을 고른다 (움직이지 않고 떼면 메뉴)
    if (ev.pos.x < lanesLeft() || ev.pos.y < rulerHeight || hitTest (ev.pos, ev.kind).clip != nullptr)
        return false;
    drag_ = Drag::marquee;
    marquee_ = { ev.pos.x, ev.pos.y, 0.0f, 0.0f };
    repaint();
    return true;
}

void ArrangeView::syncRegionProxies()
{
    // 화면 읽기가 켜졌는지는 JUCE 가 알려 주지 않는다: 늘 둔다 (보이는 리전만, 바뀔 때만 다시 만든다. 그리지 않고 손가락도 받지 않는다)
    // 보이는 리전들 (자리 · 이름 · 고름이 바뀌었을 때만 다시 만든다)
    struct Item { te::Clip* clip; te::AudioTrack* track; juce::Rectangle<int> bounds; juce::String title; };
    std::vector<Item> items;
    const auto lanes = juce::Rectangle<float> ((float) lanesLeft(), (float) rulerHeight, (float) getWidth() - (float) lanesLeft(), (float) getHeight() - (float) rulerHeight);
    const auto tracks = rows();
    // 0.5초마다 불리지만 대개 그대로다: 글자를 만들지 않고 숫자 열쇠로 먼저 견준다
    juce::uint64 key = 1469598103934665603ull;
    const auto mix = [&key] (juce::uint64 v) { key = (key ^ v) * 1099511628211ull; };
    const auto bars = session_.barMap(); // 이름에 마디 번호가 들어간다
    for (const auto& seg : bars.segments)
        mix (((juce::uint64) seg.bar << 16) ^ (juce::uint64) (seg.numerator * 32 + seg.denominator));
    std::set<const te::Clip*> chosen;
    for (auto* c : selectedClips())
        chosen.insert (c);
    for (int i = 0; i < tracks.size(); ++i)
    {
        const auto top = trackTop (i);
        if (top > (float) getHeight() || top + (float) trackHeight_ < (float) rulerHeight)
            continue;
        mix ((juce::uint64) tracks[i]->getName().hashCode64());
        for (auto* c : tracks[i]->getClips())
        {
            const auto visible = clipBounds (*c, i).getIntersection (lanes);
            if (visible.getWidth() < 2.0f || visible.getHeight() < 2.0f)
                continue;
            const auto b = visible.toNearestInt();
            mix (c->itemID.getRawID());
            mix (((juce::uint64) (juce::uint32) b.getX() << 32) ^ (juce::uint64) (juce::uint32) b.getY());
            mix (((juce::uint64) (juce::uint32) b.getWidth() << 32) ^ (juce::uint64) (juce::uint32) b.getHeight());
            mix ((juce::uint64) juce::roundToInt (session_.clipStartBeat (*c) * 960.0));
            mix ((juce::uint64) juce::roundToInt (session_.clipLengthBeats (*c) * 960.0));
            mix ((juce::uint64) c->getName().hashCode64() + (chosen.count (c) > 0 ? 1u : 0u));
        }
    }
    if (key == regionProxyKey_)
        return;
    regionProxyKey_ = key;

    for (int i = 0; i < tracks.size(); ++i)
        for (auto* c : tracks[i]->getClips())
        {
            const auto b = clipBounds (*c, i).getIntersection (lanes);
            if (b.getWidth() < 2.0f || b.getHeight() < 2.0f)
                continue;
            const auto start = session_.clipStartBeat (*c);
            const auto len = session_.clipLengthBeats (*c);
            const auto firstBar = bars.barAt (start) + 1;
            const auto barsLong = juce::jmax (1, bars.barAt (start + len - 1.0e-6) + 1 - firstBar + 1);
            auto title = tracks[i]->getName() + juce::String::fromUTF8 (" 트랙 ")
                       + (dynamic_cast<te::MidiClip*> (c) != nullptr ? juce::String::fromUTF8 ("MIDI 리전 ") : juce::String::fromUTF8 ("오디오 리전 "))
                       + c->getName() + ", " + juce::String (firstBar) + juce::String::fromUTF8 ("마디부터 ") + juce::String (barsLong) + juce::String::fromUTF8 ("마디");
            if (chosen.count (c) > 0)
                title << juce::String::fromUTF8 (", 선택됨");
            items.push_back ({ c, tracks[i], b.toNearestInt(), title });
        }
    regionProxies_.clear();
    for (auto& it : items)
    {
        auto* p = regionProxies_.add (new a11y::Proxy());
        p->setTitle (it.title);
        p->setDescription (juce::String::fromUTF8 ("두 번 톡하면 고르기, 메뉴 동작으로 리전 메뉴"));
        const auto clipId = it.clip->itemID;
        const auto trackId = it.track->itemID;
        p->onPress = [this, clipId, trackId]
        {
            auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), trackId));
            auto* c = te::findClipForID (session_.edit(), clipId);
            if (t != nullptr && c != nullptr)
            {
                session_.select (t, c);
                repaint();
            }
        };
        p->onMenu = [this, clipId, trackId]
        {
            const auto tracks2 = rows();
            for (int i = 0; i < tracks2.size(); ++i)
                if (tracks2[i]->itemID == trackId)
                    if (auto* c = te::findClipForID (session_.edit(), clipId))
                    {
                        PointerEvent ev;
                        ev.pos = clipBounds (*c, i).getIntersection ({ (float) lanesLeft(), (float) rulerHeight, (float) getWidth(), (float) getHeight() }).getCentre();
                        ev.kind = PointerKind::touch;
                        contextRequested (ev);
                        return;
                    }
        };
        p->setBounds (it.bounds);
        addChildComponent (p, 0); // 맨 뒤 (헤더 · 단추들 밑)
        p->setVisible (true);
    }
}

void ArrangeView::selectInMarquee()
{
    extraSelection_.clear();
    te::Clip* first = nullptr;
    te::AudioTrack* firstTrack = nullptr;
    const auto tracks = rows();
    for (int i = 0; i < tracks.size(); ++i)
        for (auto* c : tracks[i]->getClips())
            if (clipBounds (*c, i).intersects (marquee_))
            {
                if (first == nullptr)
                {
                    first = c;
                    firstTrack = tracks[i];
                }
                else
                    extraSelection_.insert (c->itemID);
            }
    if (first != nullptr ? session_.selectedAnyClip() != first : session_.selectedAnyClip() != nullptr)
        session_.select (first != nullptr ? firstTrack : session_.selectedTrack(), first);
}

juce::PopupMenu colourMenu (juce::Colour current, bool allowFollow, std::function<void (juce::Colour)> pick)
{
    struct Swatch : juce::PopupMenu::CustomComponent
    {
        Swatch (juce::Colour c, juce::String n, bool on) : colour (c), name (std::move (n)), ticked (on) {}
        void getIdealSize (int& w, int& h) override { w = 180; h = 40; }
        void paint (juce::Graphics& g) override
        {
            if (isItemHighlighted())
                g.fillAll (theme::text.withAlpha (0.08f));
            auto r = getLocalBounds().reduced (12, 8);
            const auto dot = r.removeFromLeft (24).toFloat();
            if (colour.isTransparent())
            {
                g.setColour (theme::textDim);
                g.drawEllipse (dot.reduced (1.0f), 1.5f);
            }
            else
            {
                g.setColour (colour);
                g.fillEllipse (dot);
            }
            g.setColour (theme::text);
            g.setFont (theme::font (14.0f, ticked));
            g.drawText (name, r.withTrimmedLeft (10), juce::Justification::centredLeft, true);
        }
        juce::Colour colour;
        juce::String name;
        bool ticked;
    };

    static const char* const names[] = { "초록", "파랑", "노랑", "청록", "빨강", "보라", "주황", "분홍", "연두", "남색", "회색", "모래" };
    juce::PopupMenu m;
    if (allowFollow)
    {
        juce::PopupMenu::Item item;
        item.itemID = 999;
        item.customComponent = new Swatch (juce::Colour(), u8 ("트랙 색 따르기"), current.isTransparent());
        item.action = [pick] { pick (juce::Colour()); };
        m.addItem (std::move (item));
        m.addSeparator();
    }
    int i = 0;
    for (const auto c : Session::palette())
    {
        juce::PopupMenu::Item item;
        item.itemID = 1000 + i;
        item.customComponent = new Swatch (c, juce::String::fromUTF8 (names[i]), c == current);
        item.action = [pick, c] { pick (c); };
        m.addItem (std::move (item));
        ++i;
    }
    return m;
}

void ArrangeView::contextRequested (const PointerEvent& ev)
{
    // 오토메이션: 고른 점이 있으면 그 점들의 메뉴
    if (mode_ == Mode::automation && ! autoSelection_.empty() && ev.pos.y >= rulerHeight)
        if (auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), autoTrackId_)))
        {
            ++menusRequested_;
            juce::PopupMenu m;
            m.addSectionHeader (u8 ("고른 점 ") + juce::String ((int) autoSelection_.size()) + u8 ("개"));
            m.addItem (u8 ("계단으로"), autoSelection_.size() >= 2, false, [this, id = t->itemID]
            {
                if (auto* tr = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), id)))
                {
                    auto* param = autoParamFor (*tr);
                    const auto points = session_.automationFor (param);
                    double lo = 1.0e12, hi = -1.0;
                    for (auto i : autoSelection_)
                        if (juce::isPositiveAndBelow (i, (int) points.size()))
                            lo = std::min (lo, points[(size_t) i].beat), hi = std::max (hi, points[(size_t) i].beat);
                    session_.makeAutomationSteppedFor (param, lo, hi);
                }
                autoSelection_.clear();
                ++editCount_;
                repaint();
            });
            m.addItem (u8 ("고르기 풀기"), [this] { autoSelection_.clear(); repaint(); });
            m.addSeparator();
            m.addItem (u8 ("고른 점 지우기"), [this, id = t->itemID]
            {
                if (auto* tr = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), id)))
                    session_.removeAutomationPointsFor (autoParamFor (*tr), std::vector<int> (autoSelection_.begin(), autoSelection_.end()));
                autoSelection_.clear();
                ++editCount_;
                repaint();
            });
            ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (this)
                                 .withTargetScreenArea (localAreaToGlobal (juce::Rectangle<int> (1, 1).withPosition (ev.pos.toInt()))));
            return;
        }

    // 코드 트랙 줄을 길게: 코드 메뉴
    if (chordLaneVisible() && ev.pos.y >= rulerBand_ && ev.pos.y < rulerHeight)
    {
        ++menusRequested_;
        chordDragIndex_ = -1;
        drag_ = Drag::done;
        const auto index = ev.pos.x >= lanesLeft() ? chordAt (ev.pos) : -1;
        const auto events = session_.chordEvents();
        const auto beat = index >= 0 ? events[(size_t) index].beat : juce::jmax (0.0, std::floor (xToBeat (ev.pos.x) / snapGrid()) * snapGrid());
        showChordLaneMenu (index, ev.pos.x >= lanesLeft() ? beat : session_.floorToBar (juce::jmax (0.0, session_.positionBeats())), ev.pos);
        return;
    }

    // 눈금자를 길게: 마커 (있는 마커 위면 그 마커의 메뉴, 빈 곳이면 새 마커)
    if (ev.pos.y < rulerBand_ && ev.pos.x >= lanesLeft())
    {
        ++menusRequested_;
        showMarkerMenu (markerAt (ev.pos, ev.kind), ev.pos);
        return;
    }

    const auto hit = hitTest (ev.pos, ev.kind);
    juce::PopupMenu m;
    ++menusRequested_;

    if (hit.clip != nullptr)
    {
        const auto isMidi = dynamic_cast<te::MidiClip*> (hit.clip) != nullptr;
        // 합치기 후보: 여러 개를 골라 둔 채 그중 하나를 길게 누르면 그 트랙의 고른 리전 전부, 아니면 바로 오른쪽 리전
        std::vector<te::EditItemID> joinIds;
        {
            const auto selected = selectedClips();
            const auto inSelection = std::find (selected.begin(), selected.end(), hit.clip) != selected.end();
            if (inSelection && selected.size() >= 2)
            {
                for (auto* c : selected)
                    if (c->getTrack() == hit.clip->getTrack())
                        joinIds.push_back (c->itemID);
            }
            else
            {
                te::Clip* next = nullptr;
                const auto start = session_.clipStartBeat (*hit.clip);
                for (auto* c : hit.track->getClips())
                    if (c != hit.clip && session_.clipStartBeat (*c) > start
                        && (next == nullptr || session_.clipStartBeat (*c) < session_.clipStartBeat (*next)))
                        next = c;
                if (next != nullptr)
                    joinIds = { hit.clip->itemID, next->itemID };
            }
            if (joinIds.size() < 2)
                joinIds.clear();
        }
        session_.select (hit.track, hit.clip);
        const auto id = hit.clip->itemID;
        m.addSectionHeader (hit.clip->getName().isNotEmpty() ? hit.clip->getName() : u8 ("리전"));

        if (isMidi && session_.isSessionPlayer (*hit.clip))
            m.addItem (u8 ("플레이어 설정 - 스타일 · 복잡도 · 세기"), [this, id]
            {
                if (auto* c = dynamic_cast<te::MidiClip*> (te::findClipForID (session_.edit(), id)))
                    if (onShowPlayer)
                        onShowPlayer (*c);
            });
        if (isMidi)
            m.addItem (u8 ("에디터에서 열기"), [this] { if (onOpenEditor) onOpenEditor(); });
        m.addItem (u8 ("복제"), [this, id]
        {
            if (auto* c = te::findClipForID (session_.edit(), id))
                session_.duplicateClip (*c);
        });
        m.addItem (u8 ("복사"), [this] { perform (Action::copy); });
        // 삭제는 메뉴 첫 화면에 (긴 메뉴 맨 아래에 있으면 스크롤해야 보였다)
        m.addItem (u8 ("삭제"), [this, id]
        {
            if (auto* c = te::findClipForID (session_.edit(), id))
                session_.deleteClip (*c);
        });
        {
            // 누른 자리에서 자르기 (격자에 맞춘다)
            const auto grid = snapGrid();
            const auto at = grid > 0.0 ? std::round (xToBeat (ev.pos.x) / grid) * grid : xToBeat (ev.pos.x);
            const auto start = session_.clipStartBeat (*hit.clip), end = start + session_.clipLengthBeats (*hit.clip);
            m.addItem (u8 ("누른 자리에서 자르기"), at > start + 1.0e-6 && at < end - 1.0e-6, false, [this, id, at]
            {
                if (auto* c = te::findClipForID (session_.edit(), id))
                    if (session_.splitClip (*c, at) != nullptr)
                        ++editCount_;
                repaint();
            });
        }
        if (! joinIds.empty())
        {
            std::vector<te::Clip*> clips;
            for (const auto& j : joinIds)
                if (auto* c = te::findClipForID (session_.edit(), j))
                    clips.push_back (c);
            const auto reason = session_.canJoinClips (clips);
            const auto label = joinIds.size() > 2 || std::find (joinIds.begin(), joinIds.end(), id) == joinIds.end() || selectedClips().size() >= 2
                                   ? u8 ("고른 리전 합치기 (") + juce::String ((int) joinIds.size()) + u8 ("개)")
                                   : u8 ("오른쪽 리전과 합치기");
            m.addItem (reason.isEmpty() ? label : label + " - " + reason, reason.isEmpty(), false, [this, joinIds]
            {
                std::vector<te::Clip*> list;
                for (const auto& j : joinIds)
                    if (auto* c = te::findClipForID (session_.edit(), j))
                        list.push_back (c);
                extraSelection_.clear();
                if (session_.joinClips (list) != nullptr)
                {
                    ++editCount_;
                    if (session_.onAudioNotice)
                        session_.onAudioNotice (u8 ("리전 ") + juce::String ((int) list.size()) + u8 ("개를 하나로 합쳤어요"));
                }
                else if (session_.onAudioNotice)
                    session_.onAudioNotice (session_.lastImportError());
                repaint();
            });
        }
        if (! (isMidi && session_.isSessionPlayer (*hit.clip)))
            m.addItem (isMidi ? u8 ("리전 설정 - 세기 · 조옮김 · 딜레이 · 퀀타이즈") : u8 ("리전 설정 - 미세 조정 (센트)"), [this, id]
            {
                if (auto* c = te::findClipForID (session_.edit(), id))
                    if (onShowRegionParams)
                        onShowRegionParams (*c);
            });
        // 오디오 리전: Stem Separator 는 위쪽에 (폰 · 탭에서 메뉴를 밀지 않고 보이게)
        if (dynamic_cast<te::AudioClipBase*> (hit.clip) != nullptr)
        {
            const auto busy = session_.stemSplitProgress() >= 0.0f;
            m.addItem (busy ? u8 ("Stem Separator - 다른 리전을 나누는 중") : u8 ("Stem Separator - 보컬 · 드럼 · 베이스 · 나머지로 나누기"),
                       ! busy && dynamic_cast<te::WaveAudioClip*> (hit.clip) != nullptr, false, [this, id]
            {
                if (auto* c = dynamic_cast<te::AudioClipBase*> (te::findClipForID (session_.edit(), id)))
                    if (onSplitStems)
                        onSplitStems (*c);
            });
            m.addItem (u8 ("빠르기(BPM) 찾기 · 맞추기"), [this, id]
            {
                if (auto* c = dynamic_cast<te::AudioClipBase*> (te::findClipForID (session_.edit(), id)))
                    if (onDetectTempo)
                        onDetectTempo (*c);
            });
        }
        m.addItem (u8 ("이 트랙의 빈틈 없애기 (뒤 리전을 당기기)"), [this, trackId = hit.track->itemID, from = session_.clipStartBeat (*hit.clip)]
        {
            if (auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), trackId)))
                if (session_.removeGaps (*t, from) > 0)
                    ++editCount_;
            repaint();
        });
        if (isMidi && ! session_.isSessionPlayer (*hit.clip))
            m.addItem (u8 ("음높이별로 나누기"), [this, id]
            {
                if (auto* c = dynamic_cast<te::MidiClip*> (te::findClipForID (session_.edit(), id)))
                {
                    const auto made = session_.separateByPitch (*c);
                    if (! made.empty())
                    {
                        ++editCount_;
                        if (session_.onAudioNotice)
                            session_.onAudioNotice (u8 ("음높이별로 리전 ") + juce::String ((int) made.size()) + u8 ("개로 나눴어요"));
                    }
                }
                repaint();
            });
        m.addItem (u8 ("이름 바꾸기…"), [this, id] { renameClip (id); });
        m.addItem (session_.isClipMuted (*hit.clip) ? u8 ("음소거 풀기") : u8 ("음소거"), [this, id]
        {
            if (auto* c = te::findClipForID (session_.edit(), id))
                session_.setClipMuted (*c, ! session_.isClipMuted (*c));
            repaint();
        });
        if (const auto takes = session_.clipTakeCount (*hit.clip); takes >= 2)
        {
            juce::PopupMenu menu;
            const auto current = session_.clipTake (*hit.clip);
            for (int i = 0; i < takes; ++i)
                menu.addItem (u8 ("테이크 ") + juce::String (i + 1), true, i == current, [this, id, i]
                {
                    if (auto* c = te::findClipForID (session_.edit(), id))
                        session_.setClipTake (*c, i);
                    repaint();
                });
            m.addSubMenu (u8 ("테이크 (") + juce::String (current + 1) + "/" + juce::String (takes) + ")", menu);
        }
        {
            juce::PopupMenu repeat;
            for (const auto n : { 1, 2, 3, 4, 8, 16 })
                repeat.addItem (juce::String (n) + u8 ("번"), [this, id, n]
                {
                    if (auto* c = te::findClipForID (session_.edit(), id))
                        session_.repeatClip (*c, n);
                });
            m.addSubMenu (u8 ("반복"), repeat);
        }
        m.addSubMenu (u8 ("색"), colourMenu (session_.clipColour (*hit.clip), true, [this, id] (juce::Colour colour)
        {
            if (auto* c = te::findClipForID (session_.edit(), id))
                session_.setClipColour (*c, colour);
            repaint();
        }));
        // 오디오 리전: 노멀라이즈 · 뒤집기 · 음높이 · 속도 · 템포 따라가기 · 게인 (원본 파일은 그대로)
        if (auto* audio = dynamic_cast<te::AudioClipBase*> (hit.clip))
        {
            const auto withAudio = [this, id] (std::function<void (te::AudioClipBase&)> fn)
            {
                return [this, id, fn = std::move (fn)]
                {
                    if (auto* c = dynamic_cast<te::AudioClipBase*> (te::findClipForID (session_.edit(), id)))
                        fn (*c);
                    ++editCount_;
                    repaint();
                };
            };
            juce::PopupMenu edit;
            edit.addItem (u8 ("노멀라이즈 (가장 큰 소리를 -0.3 dB 로)"), withAudio ([this] (te::AudioClipBase& c)
            {
                if (! session_.normaliseClip (c) && session_.onAudioNotice)
                    session_.onAudioNotice (u8 ("소리가 없거나 파일을 읽지 못해서 노멀라이즈하지 못했어요"));
            }));
            edit.addItem (u8 ("뒤집기 (거꾸로 재생)"), true, audio->getIsReversed(),
                          withAudio ([this] (te::AudioClipBase& c) { session_.setClipReversed (c, ! c.getIsReversed()); }));
            edit.addItem (u8 ("템포 따라가기"), true, session_.clipFollowsTempo (*audio),
                          withAudio ([this] (te::AudioClipBase& c) { session_.setClipFollowsTempo (c, ! session_.clipFollowsTempo (c)); }));

            juce::PopupMenu pitch;
            const auto semis = juce::roundToInt (audio->getPitchChange());
            for (const auto step : { -12, -1, 1, 12 })
                pitch.addItem ((step > 0 ? "+" : "") + juce::String (step) + u8 (step == 12 || step == -12 ? " (옥타브)" : ""),
                               withAudio ([this, step] (te::AudioClipBase& c) { session_.setClipPitch (c, c.getPitchChange() + (float) step); }));
            pitch.addItem (u8 ("원래 음높이"), semis != 0, false, withAudio ([this] (te::AudioClipBase& c) { session_.setClipPitch (c, 0.0f); }));
            edit.addSubMenu (u8 ("음높이 (") + (semis > 0 ? "+" : "") + juce::String (semis) + ")", pitch);

            juce::PopupMenu speed;
            const auto now = session_.clipSpeed (*audio);
            const std::pair<double, const char*> speeds[] = { { 0.5, "반 속도 (길이 두 배)" }, { 0.75, "3/4 속도" }, { 1.0, "원래 속도" },
                                                               { 1.5, "1.5배 속도" }, { 2.0, "두 배 속도 (길이 절반)" } };
            for (auto [ratio, label] : speeds)
                speed.addItem (u8 (label), true, std::abs (now - ratio) < 1.0e-3,
                               withAudio ([this, ratio = ratio] (te::AudioClipBase& c) { session_.setClipSpeed (c, ratio); }));
            edit.addSubMenu (u8 ("속도 (음높이는 그대로)"), speed);

            juce::PopupMenu gain;
            const auto db = juce::roundToInt (audio->getGainDB());
            for (const auto g : { -12, -6, -3, 0, 3, 6, 12 })
                gain.addItem ((g > 0 ? "+" : "") + juce::String (g) + " dB", true, db == g,
                              withAudio ([this, g] (te::AudioClipBase& c)
                              {
                                  session_.undoManager().beginNewTransaction ("Region gain");
                                  c.setGainDB ((float) g);
                              }));
            edit.addSubMenu (u8 ("게인 (") + (db > 0 ? "+" : "") + juce::String (db) + " dB)", gain);
            m.addSubMenu (u8 ("오디오 편집"), edit);
        }
        // Loop Grid: 이 리전을 그 트랙의 칸(장면)에 넣는다
        {
            juce::PopupMenu cells;
            const auto columns = session_.liveLoopColumns();
            for (int scene = 0; scene < columns; ++scene)
            {
                const auto taken = session_.cellClip (*hit.track, scene) != nullptr;
                cells.addItem (juce::String::fromUTF8 ("장면 ") + juce::String (scene + 1) + (taken ? juce::String::fromUTF8 (" (바꾸기)") : juce::String()),
                               [this, id, scene]
                {
                    if (auto* c = te::findClipForID (session_.edit(), id))
                        if (auto* t = dynamic_cast<te::AudioTrack*> (c->getTrack()))
                            if (session_.copyToCell (*c, *t, scene) != nullptr && session_.onAudioNotice)
                                session_.onAudioNotice (u8 ("Loop Grid 장면 ") + juce::String (scene + 1) + u8 (" 칸에 넣었어요"));
                });
            }
            if (! session_.isStack (*hit.track))
                m.addSubMenu (u8 ("Loop Grid 칸에 넣기"), cells);
        }
        // Chord Finder: 리전의 코드를 찾아 코드 트랙에 적는다
        if (! session_.isStack (*hit.track))
            m.addItem (u8 ("코드 찾기 (코드 트랙에 적기)"), [this, id]
            {
                if (auto* c = te::findClipForID (session_.edit(), id))
                {
                    const auto found = session_.detectChords (*c);
                    if (session_.onAudioNotice)
                        session_.onAudioNotice (found > 0 ? u8 ("코드 ") + juce::String (found) + u8 ("개를 코드 트랙에 적었어요")
                                                          : u8 ("이 리전에서는 코드를 찾지 못했어요"));
                }
                repaint();
            });
        // 그 자리에서 오디오로: 악기·이펙트까지 소리 그대로 오디오 리전으로 (CPU 를 아끼거나 오디오로 더 다듬을 때)
        if (! session_.isStack (*hit.track))
            m.addItem (u8 ("그 자리에서 오디오로 (바운스)"), [this, id]
            {
                if (auto* c = te::findClipForID (session_.edit(), id))
                {
                    if (session_.bounceInPlace (*c) != nullptr)
                    {
                        ++editCount_;
                        if (session_.onAudioNotice)
                            session_.onAudioNotice (u8 ("오디오로 만들어 아래 새 트랙에 놓았어요 (원래 리전은 음소거)"));
                    }
                    else if (session_.onAudioNotice)
                        session_.onAudioNotice (session_.lastImportError());
                }
                repaint();
            });
        if (isMidi)
            m.addItem (u8 ("MIDI 파일로 내보내기…"), [this] { if (onExportClipMidi) onExportClipMidi(); });
    }
    else if (hit.track != nullptr)
    {
        const auto trackId = hit.track->itemID;
        const auto start = session_.floorToBar (xToBeat (ev.pos.x));
        session_.select (hit.track, nullptr);

        if (! session_.isStack (*hit.track))
            m.addItem (u8 ("여기에 새 클립"), [this, trackId, start]
            {
                if (auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), trackId)))
                    session_.createClip (*t, start, session_.beatsPerBarAt (start));
            });
        m.addItem (u8 ("트랙 메뉴…"), [this, index = hit.trackIndex]
        {
            if (auto* h = headers_[index])
                h->showMenu();
        });
    }
    else
    {
        showAddTrackMenu();
        return;
    }

    ui::showMenu (m, juce::PopupMenu::Options()
                         .withTargetComponent (this)
                         .withTargetScreenArea (localAreaToGlobal (juce::Rectangle<int> (1, 1).withPosition (ev.pos.toInt()))));
}

void ArrangeView::trackAdded()
{
    rebuildHeaders();
    scrollY_ = 1.0e9; // 새 트랙이 보이게 맨 아래로
    clampView();
    layoutHeaders();
    repaint();
}

//==============================================================================
juce::Rectangle<float> ArrangeView::markerBounds (const std::vector<Session::Marker>& all, int index) const
{
    if (! juce::isPositiveAndBelow (index, (int) all.size()))
        return {};
    const auto& m = all[(size_t) index];
    const auto w = juce::jlimit (34.0f, 120.0f, juce::GlyphArrangement::getStringWidth (theme::small (10.5f, true), m.name) + 14.0f);
    // 눈금자의 위쪽 줄 (사이클 띠 자리) 에 깃발처럼 붙는다
    return { beatToX (m.beat), 1.0f, w, juce::jmax (12.0f, rulerBand_ * 0.42f - 2.0f) };
}

int ArrangeView::markerAt (juce::Point<float> p, PointerKind kind) const
{
    const auto grow = kind == PointerKind::touch ? 8.0f : 2.0f;
    const auto all = session_.markers();
    for (int i = (int) all.size(); --i >= 0;)
        if (markerBounds (all, i).expanded (grow, grow).contains (p))
            return i;
    return -1;
}

void ArrangeView::promptMarkerName (int index)
{
    const auto all = session_.markers();
    if (! juce::isPositiveAndBelow (index, (int) all.size()))
        return;
    auto* w = new juce::AlertWindow (u8 ("마커 이름"), {}, juce::MessageBoxIconType::NoIcon);
    w->addTextEditor ("name", all[(size_t) index].name);
    w->addButton (u8 ("확인"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton (u8 ("취소"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
    w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, index] (int result)
    {
        if (result == 1)
        {
            session_.renameMarker (index, w->getTextEditorContents ("name"));
            repaint();
        }
    }), true);
}

//==============================================================================
// 코드 트랙 줄

juce::Rectangle<float> ArrangeView::chordBounds (const std::vector<Session::ChordEvent>& events, int index) const
{
    if (! chordLaneVisible() || ! juce::isPositiveAndBelow (index, (int) events.size()))
        return {};
    const auto x0 = beatToX (events[(size_t) index].beat), x1 = beatToX (session_.chordEndBeat (events, index));
    return { x0, rulerBand_ + 3.0f, juce::jmax (22.0f, x1 - x0), rulerHeight - rulerBand_ - 7.0f };
}

int ArrangeView::chordAt (juce::Point<float> p) const
{
    const auto events = session_.chordEvents();
    for (int i = (int) events.size(); --i >= 0;)
        if (chordBounds (events, i).withY (rulerBand_).withHeight (rulerHeight - rulerBand_).contains (p))
            return i;
    return -1;
}

void ArrangeView::chordLaneDown (const PointerEvent& ev)
{
    drag_ = Drag::chord;
    chordDragIndex_ = chordAt (ev.pos);
    if (chordDragIndex_ >= 0)
    {
        const auto beat = session_.chordEvents()[(size_t) chordDragIndex_].beat;
        chordGrabOffset_ = xToBeat (ev.pos.x) - beat;
        chordDragBeat_ = beat;
    }
}

void ArrangeView::paintChordLane (juce::Graphics& g)
{
    const auto left = lanesLeft(), w = (float) getWidth();
    const auto lane = juce::Rectangle<float> (left, rulerBand_, w - left, rulerHeight - rulerBand_);
    g.setColour (theme::background.interpolatedWith (theme::surface, 0.55f));
    g.fillRect (lane);

    juce::Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (lane.toNearestInt());
    const auto dirty = g.getClipBounds().toFloat();
    if (dirty.isEmpty())
        return;
    const auto events = session_.chordEvents();
    const auto playing = session_.chordIndexAt (session_.positionBeats());
    const auto font = theme::font (13.0f, true);
    const auto draw = [&] (juce::Rectangle<float> b, const juce::String& name, bool current, float alpha)
    {
        g.setColour ((current ? theme::primary : theme::raisedHi).withAlpha (alpha));
        g.fillRoundedRectangle (b.reduced (1.0f, 0.0f), 6.0f);
        g.setColour ((current ? theme::onPrimary : theme::text).withAlpha (alpha));
        g.setFont (font);
        g.drawText (name, b.reduced (8.0f, 0.0f), juce::Justification::centredLeft, true);
    };
    const auto dragging = drag_ == Drag::chord && moved_ && juce::isPositiveAndBelow (chordDragIndex_, (int) events.size());
    for (int i = 0; i < (int) events.size(); ++i)
    {
        const auto b = chordBounds (events, i);
        if (b.getRight() < left || b.getX() > w || ! b.intersects (dirty))
            continue;
        draw (b, session_.chordName (events[(size_t) i].chord), i == playing, dragging && i == chordDragIndex_ ? 0.3f : 1.0f);
    }
    if (dragging)
    {
        // 끄는 동안: 놓일 자리에 같은 너비로
        const auto b = chordBounds (events, chordDragIndex_);
        draw (b.withX (beatToX (chordDragBeat_)), session_.chordName (events[(size_t) chordDragIndex_].chord), true, 0.95f);
    }
    if (events.empty())
    {
        g.setColour (theme::textDim);
        g.setFont (theme::small (12.0f));
        g.drawText (u8 ("톡 해서 코드를 넣어요 · 리전을 길게 눌러 \"코드 찾기\"로 리전의 코드를 적어요"), lane.withTrimmedLeft (12.0f),
                    juce::Justification::centredLeft, true);
    }
}

void ArrangeView::showChordLaneMenu (int index, double beat, juce::Point<float> at)
{
    juce::PopupMenu m;
    const auto events = session_.chordEvents();
    if (juce::isPositiveAndBelow (index, (int) events.size()))
    {
        m.addSectionHeader (session_.chordName (events[(size_t) index].chord));
        m.addItem (u8 ("바꾸기…"), [this, beat, index] { if (onEditChord) onEditChord (beat, index); });
        m.addItem (u8 ("다음 마디에 복제"), [this, index]
        {
            const auto all = session_.chordEvents();
            if (juce::isPositiveAndBelow (index, (int) all.size()))
            {
                const auto next = session_.barStartBeat (session_.barIndexAt (all[(size_t) index].beat) + 1);
                session_.setChord (next, all[(size_t) index].chord);
            }
        });
        m.addItem (u8 ("지우기"), [this, index] { session_.removeChord (index); });
        m.addSeparator();
    }
    else
        m.addItem (u8 ("여기에 코드 넣기…"), [this, beat] { if (onEditChord) onEditChord (beat, -1); });

    // 자주 쓰는 코드 진행 (프로젝트 조로, 이 마디부터 마디마다)
    {
        juce::PopupMenu progressions;
        const auto minor = session_.keyIsMinor();
        const auto& all = chords::progressions (minor);
        for (size_t i = 0; i < all.size(); ++i)
        {
            const auto list = chords::chordsOf (all[i], session_.keyRoot());
            juce::StringArray names;
            for (const auto& c : list)
                names.add (session_.chordName (c));
            if (names.size() > 6)
                names.removeRange (6, names.size()), names.add (u8 ("…"));
            progressions.addItem (juce::String (all[i].name) + "   (" + names.joinIntoString (" ") + ")", [this, list, beat]
            {
                session_.addChordsPerBar (beat, list);
            });
        }
        m.addSubMenu (u8 ("코드 진행 넣기 (") + session_.keyName() + u8 (", 이 마디부터)"), progressions);
    }

    // 코드를 따라 연주하는 새 트랙 (Pulse Band 처럼 단순하게)
    juce::PopupMenu players;
    const std::tuple<Session::ChordStyle, InstrumentPreset, const char*, const char*> styles[] = {
        { Session::ChordStyle::pad, InstrumentPreset::pad, "패드 - 코드를 길게", "코드 패드" },
        { Session::ChordStyle::rhythm, InstrumentPreset::keys, "리듬 - 8분음표로 코드를", "코드 리듬" },
        { Session::ChordStyle::arpeggio, InstrumentPreset::pluck, "아르페지오 - 16분음표로 한 음씩", "코드 아르페지오" },
        { Session::ChordStyle::bass, InstrumentPreset::bass, "베이스 - 박마다 근음", "코드 베이스" },
        { Session::ChordStyle::bassFifth, InstrumentPreset::bass, "베이스 - 근음 · 5도 · 옥타브", "코드 베이스 2" } };
    for (const auto& [style, preset, label, trackName] : styles)
        players.addItem (u8 (label), ! events.empty(), false, [this, style = style, preset = preset, trackName = trackName]
        {
            addTrackSoon (u8 (trackName), [this, style, preset, trackName]
            {
                session_.batch ("Chord player", [&]
                {
                    if (auto* t = session_.addInstrumentTrack (preset))
                    {
                        t->setName (u8 (trackName));
                        session_.createClipFromChords (*t, style);
                    }
                });
            });
        });
    m.addSubMenu (u8 ("코드를 따라 연주하는 트랙 만들기"), players, ! events.empty());
    m.addItem (u8 ("코드 모두 지우기"), ! events.empty(), false, [this] { session_.clearChords (0.0, 1.0e9); });
    m.addSeparator();
    m.addItem (u8 ("코드 트랙 숨기기"), [this] { session_.setChordTrackShown (false); });
    haptics::tick();
    ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (this).withStandardItemHeight (40)
                         .withTargetScreenArea (localAreaToGlobal (juce::Rectangle<int> (1, 1).withPosition (at.toInt()))));
}

void ArrangeView::showMarkerMenu (int index, juce::Point<float> at)
{
    juce::PopupMenu m;
    if (index >= 0)
    {
        m.addSectionHeader (session_.markers()[(size_t) index].name);
        m.addItem (u8 ("이름 바꾸기"), [this, index] { promptMarkerName (index); });
        m.addItem (u8 ("재생 위치로 옮기기"), [this, index] { session_.moveMarker (index, session_.positionBeats()); repaint(); });
        m.addItem (u8 ("지우기"), [this, index] { session_.removeMarker (index); ++editCount_; repaint(); });
    }
    else
    {
        const auto beat = juce::jmax (0.0, session_.floorToBar (xToBeat (at.x)));
        m.addItem (u8 ("여기에 마커 추가"), [this, beat] { session_.addMarker (beat); ++editCount_; repaint(); });
        m.addItem (u8 ("재생 위치에 마커 추가"), [this] { session_.addMarker (session_.positionBeats()); ++editCount_; repaint(); });
        const auto has = ! session_.markers().empty();
        m.addItem (u8 ("이전 마커로"), has, false, [this] { session_.seekToMarker (-1); repaint(); });
        m.addItem (u8 ("다음 마커로"), has, false, [this] { session_.seekToMarker (1); repaint(); });
    }
    ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (this).withStandardItemHeight (40)
                         .withTargetScreenArea (localAreaToGlobal (juce::Rectangle<int> ((int) at.x, (int) at.y, 2, 2))));
}

//==============================================================================
juce::Point<float> ArrangeView::fadeHandlePosition (te::Clip& c, int trackIndex, int which) const
{
    const auto b = clipBounds (c, trackIndex);
    const auto y = b.getY() + juce::jmin (22.0f, b.getHeight() * 0.35f);
    if (which == 1)
        return { juce::jmin (b.getRight() - 4.0f, b.getX() + juce::jmax (9.0f, (float) (session_.clipFadeInBeats (c) * pixelsPerBeat_))), y };
    return { juce::jmax (b.getX() + 4.0f, b.getRight() - juce::jmax (9.0f, (float) (session_.clipFadeOutBeats (c) * pixelsPerBeat_))), y };
}

int ArrangeView::fadeHandleAt (te::Clip& c, int trackIndex, juce::Point<float> pos, PointerKind kind) const
{
    // 고른 오디오 리전에만, 그리고 손잡이 둘이 겹치지 않을 만큼 넓을 때만
    if (dynamic_cast<te::AudioClipBase*> (&c) == nullptr || session_.selectedAnyClip() != &c || clipBounds (c, trackIndex).getWidth() < 56.0f)
        return 0;
    const auto reach = kind == PointerKind::touch ? 22.0f : 10.0f;
    const auto dIn = pos.getDistanceFrom (fadeHandlePosition (c, trackIndex, 1));
    const auto dOut = pos.getDistanceFrom (fadeHandlePosition (c, trackIndex, 2));
    if (juce::jmin (dIn, dOut) > reach)
        return 0;
    return dIn <= dOut ? 1 : 2;
}

//==============================================================================
te::AutomatableParameter* ArrangeView::autoParamFor (te::AudioTrack& t) const
{
    // 이 트랙에 따로 고른 대상(악기·이펙트 파라미터)이 아직 살아 있으면 그것, 아니면 칩의 음량/팬
    if (const auto it = autoTargets_.find (t.itemID); it != autoTargets_.end() && it->second != nullptr)
        for (auto& target : session_.automationTargets (t))
            if (target.param == it->second.get())
                return target.param;
    return session_.volumeOrPanParam (t, autoParam_);
}

void ArrangeView::setAutomationTarget (te::AudioTrack& t, te::AutomatableParameter* param)
{
    if (param == nullptr)
        autoTargets_.erase (t.itemID);
    else
        autoTargets_[t.itemID] = param;
    repaint();
}

juce::String ArrangeView::automationTargetName (te::AudioTrack& t) const
{
    auto* p = autoParamFor (t);
    for (auto& target : session_.automationTargets (t))
        if (target.param == p)
            return target.plugin.isNotEmpty() ? target.plugin + juce::String::fromUTF8 (" · ") + target.name : target.name;
    return {};
}

//==============================================================================
juce::Rectangle<float> ArrangeView::autoLane (int trackIndex) const
{
    // 곡선이 움직이는 범위: 레인 위아래를 조금 남긴다 (맨 위·맨 아래 점도 잡을 수 있게)
    return juce::Rectangle<float> (lanesLeft(), trackTop (trackIndex), (float) getWidth() - lanesLeft(), (float) trackHeight_).reduced (0.0f, 7.0f);
}

float ArrangeView::autoValueToY (int trackIndex, float value01) const
{
    const auto lane = autoLane (trackIndex);
    return lane.getBottom() - juce::jlimit (0.0f, 1.0f, value01) * lane.getHeight();
}

float ArrangeView::autoYToValue (int trackIndex, float y) const
{
    const auto lane = autoLane (trackIndex);
    return juce::jlimit (0.0f, 1.0f, (lane.getBottom() - y) / juce::jmax (1.0f, lane.getHeight()));
}

juce::Point<float> ArrangeView::automationPointPosition (int trackIndex, int pointIndex) const
{
    const auto tracks = rows();
    if (! juce::isPositiveAndBelow (trackIndex, tracks.size()))
        return {};
    const auto points = session_.automationFor (autoParamFor (*tracks[trackIndex]));
    if (! juce::isPositiveAndBelow (pointIndex, (int) points.size()))
        return {};
    return { beatToX (points[(size_t) pointIndex].beat), autoValueToY (trackIndex, points[(size_t) pointIndex].value) };
}

int ArrangeView::autoPointAt (int trackIndex, juce::Point<float> pos, PointerKind kind) const
{
    const auto tracks = rows();
    if (! juce::isPositiveAndBelow (trackIndex, tracks.size()))
        return -1;
    const auto reach = kind == PointerKind::touch ? 24.0f : 10.0f;
    const auto points = session_.automationFor (autoParamFor (*tracks[trackIndex]));
    int best = -1;
    auto bestDistance = reach;
    for (int i = 0; i < (int) points.size(); ++i)
    {
        const auto d = pos.getDistanceFrom ({ beatToX (points[(size_t) i].beat), autoValueToY (trackIndex, points[(size_t) i].value) });
        if (d <= bestDistance)
        {
            bestDistance = d;
            best = i;
        }
    }
    return best;
}

bool ArrangeView::autoPointerDown (const PointerEvent& ev)
{
    const auto tracks = rows();
    const auto index = trackIndexAt (ev.pos.y);
    if (! juce::isPositiveAndBelow (index, tracks.size()))
        return false;

    // 재생헤드 선은 오토메이션 중에도 잡힌다 (아래 일반 처리로 넘긴다)
    if (std::abs (ev.pos.x - beatToX (session_.positionBeats())) <= playheadGrab (ev.kind) * 0.6f
        && autoPointAt (index, ev.pos, ev.kind) < 0)
        return false;

    if (tracks[index]->itemID != autoTrackId_)
        autoSelection_.clear();
    autoTrackId_ = tracks[index]->itemID;
    autoMovedOnce_ = false;
    autoDownPos_ = ev.pos;
    autoIndex_ = autoPointAt (index, ev.pos, ev.kind);

    // 붓: 손가락이 지나간 자리에 곡선을 그린다 (점 위에서 시작해도)
    if (autoTool_ == AutoTool::brush)
    {
        brushPoints_.clear();
        brushPoints_.push_back ({ xToBeat (ev.pos.x), autoYToValue (index, ev.pos.y) });
        drag_ = Drag::autoBrush;
        haptics::tick();
        return true;
    }
    // 곡선: 점 사이 선을 위아래로 끌어 휜다
    if (autoTool_ == AutoTool::curve && autoIndex_ < 0)
    {
        const auto points = session_.automationFor (autoParamFor (*tracks[index]));
        const auto beat = xToBeat (ev.pos.x);
        for (int i = 0; i + 1 < (int) points.size(); ++i)
            if (beat >= points[(size_t) i].beat && beat < points[(size_t) (i + 1)].beat)
            {
                autoIndex_ = i;
                curveStart_ = points[(size_t) i].curve;
                drag_ = Drag::autoCurve;
                haptics::tick();
                return true;
            }
        drag_ = Drag::autoPending;
        return true;
    }
    // Select 보조 단추: 점을 톡 = 고르기에 넣고 빼기 (고른 점을 끌면 함께 움직인다)
    if (selectMod_ && autoIndex_ >= 0 && ev.clicks < 2)
    {
        if (autoSelection_.count (autoIndex_) != 0)
            autoSelection_.erase (autoIndex_);
        else
            autoSelection_.insert (autoIndex_);
        haptics::tick();
    }
    if (autoIndex_ >= 0)
    {
        if (ev.clicks >= 2)
        {
            // 두 번 톡 = 점 지우기
            session_.removeAutomationPointFor (autoParamFor (*tracks[index]), autoIndex_);
            ++editCount_;
            drag_ = Drag::done;
            repaint();
            return true;
        }
        drag_ = Drag::autoPoint;
        const auto p = session_.automationFor (autoParamFor (*tracks[index]))[(size_t) autoIndex_];
        autoReadout_ = session_.automationTextFor (autoParamFor (*tracks[index]), p.value);
        autoReadoutAt_ = { beatToX (p.beat), autoValueToY (index, p.value) };
        haptics::tick();
        repaint();
        return true;
    }

    drag_ = Drag::autoPending;
    return true;
}

void ArrangeView::finishBrush()
{
    const auto points = brushPoints_;
    brushPoints_.clear();
    auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), autoTrackId_));
    if (t == nullptr || points.empty())
        return;
    // 칸(격자의 1/4, 최소 1/32박)마다 마지막으로 지나간 값 하나
    const auto cell = juce::jmax (1.0 / 32.0, snapGrid() / 4.0);
    std::map<long, float> byCell;
    double lo = 1.0e12, hi = -1.0;
    for (const auto& p : points)
    {
        const auto b = juce::jmax (0.0, p.beat);
        byCell[(long) std::floor (b / cell)] = p.value;
        lo = std::min (lo, b);
        hi = std::max (hi, b);
    }
    std::vector<Session::AutoPoint> out;
    const auto stepped = autoStepped_.getToggleState();
    float previous = -1.0f;
    for (const auto& [index, value] : byCell)
    {
        const auto b = (double) index * cell;
        if (stepped && previous >= 0.0f && std::abs (previous - value) > 1.0e-4f)
            out.push_back ({ b - 1.0e-3, previous, 0.0f });
        out.push_back ({ b, value, 0.0f });
        previous = value;
    }
    if (out.size() == 1)
        out.push_back ({ out.front().beat + cell, out.front().value, 0.0f }); // 톡 한 번 = 한 칸
    session_.writeAutomationRangeFor (autoParamFor (*t), std::floor (lo / cell) * cell - 1.0e-3, std::floor (hi / cell) * cell + cell, out, true);
    ++editCount_;
    repaint();
}

void ArrangeView::paintAutomation (juce::Graphics& g)
{
    const auto tracks = rows();
    const auto w = (float) getWidth();
    const auto left = lanesLeft();
    g.saveState();
    g.reduceClipRegion (juce::Rectangle<float> (left, rulerHeight, w - left, (float) getHeight() - rulerHeight).toNearestInt());

    for (int i = 0; i < tracks.size(); ++i)
    {
        const auto top = trackTop (i);
        if (top > (float) getHeight() || top + (float) trackHeight_ < rulerHeight)
            continue;

        // 리전은 흐리게 (곡선이 주인공)
        g.setColour (theme::background.withAlpha (0.55f));
        g.fillRect (left, top, w - left, (float) trackHeight_ - 1.0f);

        const auto colour = tracks[i]->getColour().isTransparent() ? theme::accent : tracks[i]->getColour();
        const auto points = session_.automationFor (autoParamFor (*tracks[i]));
        // 음량·팬이 아닌 것을 그리는 트랙은 무엇인지 적어 둔다
        if (autoTargets_.count (tracks[i]->itemID) != 0)
        {
            g.setColour (theme::text.withAlpha (0.75f));
            g.setFont (theme::small (11.0f, true));
            g.drawText (automationTargetName (*tracks[i]), juce::Rectangle<float> (left + 8.0f, top + 2.0f, 260.0f, 14.0f), juce::Justification::centredLeft, true);
        }
        juce::Path line;
        if (points.empty())
        {
            // 점이 없으면 지금 값의 가로줄 (점선 느낌으로 흐리게)
            const auto y = autoValueToY (i, session_.automationValueAtFor (autoParamFor (*tracks[i]), 0.0));
            g.setColour (colour.withAlpha (0.55f));
            g.fillRect (left, y - 0.75f, w - left, 1.5f);
            continue;
        }

        line.startNewSubPath (left, autoValueToY (i, points.front().value));
        for (size_t n = 0; n < points.size(); ++n)
        {
            const juce::Point<float> to (beatToX (points[n].beat), autoValueToY (i, points[n].value));
            if (n > 0 && std::abs (points[n - 1].curve) > 1.0e-3f)
            {
                // 휜 선: 앞 점의 curve 만큼 아래·위로 부푼 곡선
                const juce::Point<float> from (beatToX (points[n - 1].beat), autoValueToY (i, points[n - 1].value));
                const auto c = points[n - 1].curve;
                const juce::Point<float> control (c > 0 ? from.x : to.x, c > 0 ? to.y : from.y);
                const auto mid = from + (to - from) * 0.5f;
                line.quadraticTo (mid + (control - mid) * std::abs (c), to);
            }
            else
                line.lineTo (to);
        }
        line.lineTo (w, autoValueToY (i, points.back().value));

        // 곡선 아래를 옅게 채운다
        auto fill = line;
        const auto bottom = autoLane (i).getBottom();
        fill.lineTo (w, bottom);
        fill.lineTo (left, bottom);
        fill.closeSubPath();
        g.setColour (colour.withAlpha (0.14f));
        g.fillPath (fill);
        g.setColour (colour.brighter (0.25f));
        g.strokePath (line, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        for (int n = 0; n < (int) points.size(); ++n)
        {
            const juce::Point<float> c (beatToX (points[(size_t) n].beat), autoValueToY (i, points[(size_t) n].value));
            if (c.x < left - 8.0f || c.x > w + 8.0f)
                continue;
            const auto chosen = tracks[i]->itemID == autoTrackId_ && autoSelection_.count (n) != 0;
            const auto held = (drag_ == Drag::autoPoint && tracks[i]->itemID == autoTrackId_ && n == autoIndex_) || chosen;
            const auto r = held ? 8.0f : 5.5f;
            g.setColour (theme::background);
            g.fillEllipse (juce::Rectangle<float> (r * 2.0f + 3.0f, r * 2.0f + 3.0f).withCentre (c));
            g.setColour (held ? theme::text : colour.brighter (0.4f));
            g.fillEllipse (juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c));
        }
    }

    // 붓으로 그리는 중인 자취
    if (drag_ == Drag::autoBrush && brushPoints_.size() >= 2)
    {
        juce::Path trail;
        trail.startNewSubPath (beatToX (brushPoints_.front().beat), 0.0f);
        for (int i = 0; i < tracks.size(); ++i)
            if (tracks[i]->itemID == autoTrackId_)
            {
                trail.clear();
                trail.startNewSubPath (beatToX (brushPoints_.front().beat), autoValueToY (i, brushPoints_.front().value));
                for (const auto& p : brushPoints_)
                    trail.lineTo (beatToX (p.beat), autoValueToY (i, p.value));
            }
        g.setColour (theme::text);
        g.strokePath (trail, juce::PathStrokeType (2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // 잡은 점의 값 (손가락에 가리지 않게 위쪽에)
    if (autoReadout_.isNotEmpty())
    {
        g.setFont (theme::font (13.0f, true));
        const auto tw = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), autoReadout_) + 20.0f;
        auto box = juce::Rectangle<float> (tw, 26.0f).withCentre ({ autoReadoutAt_.x, autoReadoutAt_.y - 34.0f });
        box.setX (juce::jlimit (left + 4.0f, juce::jmax (left + 4.0f, w - tw - 4.0f), box.getX()));
        box.setY (juce::jmax (rulerHeight + 2.0f, box.getY()));
        g.setColour (theme::surfaceHigh);
        g.fillRoundedRectangle (box, 13.0f);
        g.setColour (theme::text);
        g.drawText (autoReadout_, box, juce::Justification::centred, false);
    }
    g.restoreState();
}

void ArrangeView::addTrackSoon (const juce::String& name, std::function<void()> add)
{
    if (pendingAdd_.isNotEmpty())
        return; // 이미 하나 추가하는 중 (연타 방지)

    pendingAdd_ = name.isNotEmpty() ? name : u8 ("트랙");
    scrollY_ = 1.0e9; // 새 줄이 생길 자리(맨 아래)가 보이게
    clampView();
    layoutHeaders();
    repaint();

    juce::Timer::callAfterDelay (40, [safe = juce::Component::SafePointer<ArrangeView> (this), add = std::move (add)]
    {
        if (safe == nullptr)
            return;
        add();
        safe->pendingAdd_.clear();
        safe->trackAdded();
    });
}

void ArrangeView::paintOverChildren (juce::Graphics& g)
{
    // 트랙 순서 바꾸는 중: 놓일 자리에 굵은 선
    if (reorderFrom_ >= 0 && reorderTo_ >= 0 && reorderTo_ != reorderFrom_)
    {
        const auto y = trackTop (reorderTo_ > reorderFrom_ ? reorderTo_ + 1 : reorderTo_);
        g.setColour (theme::accent);
        g.fillRoundedRectangle (4.0f, y - 2.0f, (float) getWidth() - 8.0f, 4.0f, 2.0f);
    }

    if (pendingAdd_.isEmpty())
        return;

    // 새 트랙이 들어올 자리에 흐린 줄
    const auto n = rows().size();
    auto row = juce::Rectangle<float> (0.0f, trackTop (n), (float) getWidth(), (float) trackHeight_);
    if (row.getBottom() > (float) getHeight())
        row.setY ((float) getHeight() - row.getHeight());
    row = row.reduced (6.0f, 4.0f);
    g.setColour (theme::surface.withAlpha (0.92f));
    g.fillRoundedRectangle (row, 12.0f);
    g.setColour (theme::accent.withAlpha (0.55f));
    g.drawRoundedRectangle (row, 12.0f, 1.5f);
    g.setColour (theme::text);
    g.setFont (theme::font (14.0f, true));
    g.drawText (pendingAdd_ + u8 (" 추가하는 중…"), row.reduced (14.0f, 0.0f), juce::Justification::centredLeft, true);
}

void ArrangeView::showAddTrackMenu()
{
    // 먼저 무엇을 만들지 (빈 MIDI 트랙 · 오디오 트랙 · 드럼), 고르는 것들은 그 아래 칸에.
    // 머리글은 하나만 둔다: 손가락으로 열면 아래쪽 세부 창이 되고 그 머리글이 창 제목이 된다
    juce::PopupMenu m;
    m.addSectionHeader (u8 ("트랙 추가"));
    m.addItem (u8 ("MIDI 트랙 - 빈 소프트웨어 악기 (건반으로 시작, 브라우저에서 바꾸기)"), [this]
    {
        addTrackSoon ("MIDI", [this]
        {
            if (auto* t = session_.addInstrumentTrack (InstrumentPreset::keys))
            {
                t->setName ("MIDI");
                if (onPickInstrument)
                    onPickInstrument();
            }
        });
    });
    m.addItem (u8 ("오디오 트랙 - 마이크 · 인터페이스 녹음, 오디오 파일"), [this]
    {
        addTrackSoon ("Audio", [this] { session_.addAudioTrack(); });
    });
    m.addItem (u8 ("드럼 트랙 - Pulse Drums 패드 16개"), [this]
    {
        addTrackSoon ("Drums", [this] { session_.addBuiltInTrack ("drums"); });
    });
    m.addSeparator();

    // Pulse Band: 사람처럼 연주하는 드러머 · 베이스 · 건반 (코드 트랙을 따른다). 찾기 쉽게 맨 위 단계에 바로 둔다
    {
        const std::tuple<Session::PlayerKind, const char*, const char*> players[] = {
            { Session::PlayerKind::drums, "Pulse Band 드러머 - 스타일 · 복잡도 · 필인으로 알아서 연주", "Drums" },
            { Session::PlayerKind::bass, "Pulse Band 베이스 - 코드 트랙을 따라 연주", "Bass" },
            { Session::PlayerKind::keys, "Pulse Band 건반 - 컴핑 · 패드 · 아르페지오", "Keys" } }; // 트랙 이름은 짧게 (좁은 트랙 머리에서 "Ban…"으로만 보였다. 리전 이름에 Band 가 남는다)
        for (const auto& [kind, label, trackName] : players)
            m.addItem (u8 (label), [this, kind = kind, trackName = trackName]
            {
                addTrackSoon (trackName, [this, kind, trackName]
                {
                    te::MidiClip* made = nullptr;
                    session_.batch ("Pulse Band", [&]
                    {
                        auto* t = kind == Session::PlayerKind::drums ? session_.addBuiltInTrack ("drums")
                                : session_.addInstrumentTrack (kind == Session::PlayerKind::bass ? InstrumentPreset::bass : InstrumentPreset::keys);
                        if (t == nullptr)
                            return;
                        t->setName (trackName);
                        Session::PlayerSettings settings;
                        settings.kind = kind;
                        made = session_.createSessionPlayer (*t, settings);
                    });
                    if (made != nullptr && onShowPlayer)
                    {
                        const auto id = made->itemID;
                        // 트랙이 들어온 뒤 설정 화면을 연다
                        juce::Timer::callAfterDelay (60, [safe = juce::Component::SafePointer<ArrangeView> (this), id]
                        {
                            if (safe != nullptr && safe->onShowPlayer)
                                if (auto* c = dynamic_cast<te::MidiClip*> (te::findClipForID (safe->session_.edit(), id)))
                                    safe->onShowPlayer (*c);
                        });
                    }
                });
            });
        m.addSeparator();
    }

    // 악기를 골라서 만들기
    {
        juce::PopupMenu instruments;
        for (int i = 0; i < numPresets; ++i)
        {
            const auto p = (InstrumentPreset) i;
            instruments.addItem (presetName (p) + u8 (" - 내장 신스 (4OSC)"), [this, p]
            {
                addTrackSoon (presetName (p), [this, p] { session_.addInstrumentTrack (p); });
            });
        }
        instruments.addSeparator();
        for (auto& b : builtInPlugins())
            if (b.isInstrument)
                instruments.addItem (b.name + " - " + b.description, [this, id = b.id, name = b.name]
                {
                    addTrackSoon (name, [this, id] { session_.addBuiltInTrack (id); });
                });
        m.addSubMenu (u8 ("악기를 골라서 만들기"), instruments);
    }


    // 파일에서
    {
        juce::PopupMenu files;
        files.addItem (u8 ("오디오 파일 가져오기…"), [this] { if (onImportAudio) onImportAudio(); });
        files.addItem (u8 ("MIDI 파일 가져오기…"), [this] { if (onImportMidi) onImportMidi(); });
        m.addSubMenu (u8 ("파일에서 가져오기"), files);
    }
    m.addSeparator();

    // 묶음 (트랙 스택): 고른 트랙을 새 묶음에 넣는다. 다른 트랙은 그 트랙 메뉴의 "묶음"에서 넣는다
    {
        auto* selected = session_.selectedTrack();
        const auto can = selected != nullptr && ! session_.isStack (*selected) && session_.stackOf (*selected) == nullptr;
        m.addItem (can ? u8 ("\"") + selected->getName() + u8 ("\" 트랙으로 새 묶음 - 여러 트랙을 한꺼번에 조절") : u8 ("고른 트랙으로 새 묶음"), can, false,
                   [this, id = selected != nullptr ? selected->itemID : te::EditItemID()]
        {
            if (auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), id)))
                if (session_.createStack ({ t }) != nullptr)
                    ++editCount_;
        });
    }
    m.addItem (session_.chordTrackShown() ? u8 ("코드 트랙 숨기기") : u8 ("코드 트랙 보기 - 코드 진행을 적고 따라 연주"), [this]
    {
        session_.setChordTrackShown (! session_.chordTrackShown());
    });
    ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (this).withStandardItemHeight (40)
                         .withTargetScreenArea (localAreaToGlobal (juce::Rectangle<int> (8, 4, 40, 1))));
}

void ArrangeView::panZoom (juce::Point<float> centre, juce::Point<float> deltaPx, float scaleX, float scaleY)
{
    if (! juce::approximatelyEqual (scaleX, 1.0f))
    {
        const auto anchor = xToBeat (centre.x);
        pixelsPerBeat_ = juce::jlimit (3.0, 200.0, pixelsPerBeat_ * scaleX);
        scrollBeats_ = anchor - (centre.x - lanesLeft()) / pixelsPerBeat_;
    }

    if (! juce::approximatelyEqual (scaleY, 1.0f))
    {
        const auto anchor = (centre.y - rulerHeight + scrollY_) / trackHeight_;
        trackHeight_ = juce::jlimit (40.0, 160.0, trackHeight_ * scaleY);
        trackHeightChosen_ = true;
        scrollY_ = anchor * trackHeight_ - (centre.y - rulerHeight);
    }

    scrollBeats_ -= deltaPx.x / pixelsPerBeat_;
    scrollY_ -= deltaPx.y;
    clampView();
    layoutHeaders();
    repaint();
}

void ArrangeView::refreshHeaders()
{
    const auto tracks = rows();
    auto* selected = session_.selectedTrack();
    for (int i = 0; i < headers_.size(); ++i)
        headers_[i]->refresh (tracks[i], selected);
}

void ArrangeView::timerCallback()
{
    juce::Array<te::EditItemID> ids;
    for (auto* t : rows())
        ids.add (t->itemID);

    if (ids != headerIds_)
    {
        rebuildHeaders (true);
        clampView();
        repaint();
    }
    detectRemovedClips();

    static int tick = 0;
    if (++tick % 4 == 0)
        refreshHeaders();
    if (tick % 15 == 0)
        syncRegionProxies();

    const auto pos = session_.positionBeats();
    if (! juce::approximatelyEqual (pos, lastPlayhead_))
    {
        const auto oldX = beatToX (lastPlayhead_);
        lastPlayhead_ = pos;
        bool scrolled = false;

        // 재생 중에 재생 위치가 화면 밖으로 나가면 한 페이지 넘긴다.
        if (session_.isPlaying() && drag_ == Drag::none && settings::catchPlayhead())
        {
            const auto x = beatToX (pos);
            if (x > getWidth() - 24.0f || x < lanesLeft())
            {
                scrollBeats_ = juce::jmax (0.0, pos - 2.0);
                clampView();
                scrolled = true;
            }
        }

        // 안드로이드는 화면을 소프트웨어로 그리므로, 재생 위치만 움직일 땐 그 줄만 다시 그린다.
        if (scrolled)
            repaint();
        else
            repaintPlayheadStrip (oldX, beatToX (pos));

        // 코드 트랙: 지금 울리는 코드가 바뀌면 그 줄만 다시 (울리는 코드를 칠한다)
        if (chordLaneVisible())
        {
            const auto current = session_.chordIndexAt (pos);
            if (current != lastChordIndex_)
            {
                lastChordIndex_ = current;
                repaint (juce::Rectangle<float> (0.0f, rulerBand_, (float) getWidth(), rulerHeight - rulerBand_).toNearestInt());
            }
        }
    }

    // 오토메이션을 쓰는 중이면 곡선이 자라는 것이 보이게 다시 그린다 (오토메이션 보기일 때만)
    if (session_.isWritingAnyAutomation())
    {
        if (mode_ == Mode::automation && tick % 2 == 0)
            repaint();
        wasWritingAutomation_ = true;
    }
    else if (wasWritingAutomation_)
    {
        wasWritingAutomation_ = false;
        repaint();
    }

    // 녹음 중이면 녹음하는 트랙 줄만 다시 그린다 (빨간 리전이 자란다)
    if (session_.isRecording())
    {
        if (auto* rt = session_.recordingTrack())
        {
            const auto index = rows().indexOf (rt);
            // 녹음이 막 시작됐는데 그 트랙이 화면 밖이면 보이게 (어디에 녹음되는지 바로 보이게)
            if (! wasRecording_ && index >= 0)
                revealRows (index, index);
            if (index >= 0)
                repaint (juce::Rectangle<float> (lanesLeft(), trackTop (index), (float) getWidth() - lanesLeft(), (float) trackHeight_).toNearestInt());
        }
        wasRecording_ = true;
    }
    else if (wasRecording_)
    {
        wasRecording_ = false;
        repaint();
    }
}

void ArrangeView::repaintPlayheadStrip (float oldX, float newX)
{
    const auto strip = [this] (float x)
    {
        return juce::Rectangle<float> (x - 9.0f, 0.0f, 18.0f, (float) getHeight()).getSmallestIntegerContainer();
    };
    const auto a = strip (oldX), b = strip (newX);
    if (a.intersects (b) || a.getUnion (b).getWidth() < 80)
        repaint (a.getUnion (b));
    else
    {
        repaint (a);
        repaint (b);
    }
}

void ArrangeView::renameClip (te::EditItemID id)
{
    auto* clip = te::findClipForID (session_.edit(), id);
    if (clip == nullptr)
        return;

    auto* w = new juce::AlertWindow (u8 ("클립 이름"), {}, juce::MessageBoxIconType::NoIcon, this);
    w->addTextEditor ("name", clip->getName());
    w->addButton (u8 ("바꾸기"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton (u8 ("취소"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
    w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, id] (int result)
    {
        if (result == 1)
            if (auto* c = te::findClipForID (session_.edit(), id))
                session_.setClipName (*c, w->getTextEditorContents ("name"));
        repaint();
    }), true);
}

juce::AudioThumbnail* ArrangeView::thumbnailFor (const juce::File& file) const
{
    // 그릴 때마다 불리므로, 이미 만든 파형이면 파일이 있는지 다시 묻지 않는다 (안드로이드의 공용 저장소는 묻는 것도 느리다)
    const auto path = file.getFullPathName();
    if (const auto found = thumbs_.find (path); found != thumbs_.end() && found->second != nullptr)
        return found->second.get();
    if (! file.existsAsFile())
        return nullptr;

    auto& t = thumbs_[path];
    {
        if (thumbFormats_.getNumKnownFormats() == 0)
            thumbFormats_.registerBasicFormats();
        t = std::make_unique<juce::AudioThumbnail> (512, thumbFormats_, thumbCache_);
        t->addChangeListener (const_cast<ArrangeView*> (this));
        t->setSource (new juce::FileInputSource (file));
    }
    return t.get();
}

//==============================================================================
void ArrangeView::drawClip (juce::Graphics& g, const te::Clip& c, juce::Rectangle<float> b, juce::Colour colour, bool selected) const
{
    if (b.getRight() < lanesLeft() || b.getX() > (float) getWidth())
        return;
    // 다시 그릴 칸에 안 걸치면 아무것도 하지 않는다 (재생 중에는 초마다 30번, 재생 위치의 좁은 줄만 다시 그린다)
    const auto dirty = g.getClipBounds().toFloat();
    if (! dirty.intersects (b.expanded (2.0f)))
        return;

    // 리전에 따로 정한 색이 있으면 그 색, 음소거한 리전은 빛바랜 색
    if (const auto own = session_.clipColour (c); ! own.isTransparent())
        colour = own.withAlpha (colour.getAlpha());
    const auto muted = session_.isClipMuted (c);
    if (muted)
        colour = colour.withMultipliedSaturation (0.12f).withMultipliedBrightness (0.7f).withMultipliedAlpha (0.6f);

    // Logic 리전: 트랙 색 몸통 + 조금 진한 머리띠, 노트는 어두운 선. 선택되면 밝아지고 흰 테두리.
    const auto corner = 4.0f;
    const auto body = selected ? colour.brighter (0.15f) : colour.withMultipliedBrightness (0.78f);
    theme::drawCard (g, b, body.withMultipliedSaturation (0.85f), corner);

    const auto titleHeight = juce::jmin (16.0f, b.getHeight() * 0.32f);
    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (b.toNearestInt());

        g.setColour (selected ? colour.brighter (0.3f) : colour);
        g.fillRect (b.withHeight (titleHeight));

        // 이름은 리전 앞이 화면 왼쪽으로 밀려 나가도 보이는 왼쪽 끝에 붙어 있게 (확대해 스크롤하면 이름이 사라졌다)
        auto title = b.withHeight (titleHeight + 2.0f);
        if (title.getX() < lanesLeft())
            title.setLeft (juce::jmin (lanesLeft(), title.getRight() - 30.0f));
        if (title.getWidth() > 30.0f && title.intersects (dirty))
        {
            g.setColour (juce::Colours::black.withAlpha (0.85f));
            g.setFont (theme::font (juce::jmin (12.5f, titleHeight - 3.0f), true));
            g.drawText (c.getName(), title.reduced (7.0f, 0.0f).toNearestInt(), juce::Justification::centredLeft, true);
        }

        // 오디오 리전: 파형 (Logic처럼 리전 색 위에 어두운 파형)
        if (auto* wave = dynamic_cast<const te::WaveAudioClip*> (&c))
        {
            const auto file = const_cast<te::WaveAudioClip*> (wave)->getAudioFile().getFile();
            if (auto* thumb = thumbnailFor (file))
            {
                const auto area = b.withTrimmedTop (titleHeight + 2.0f).reduced (1.0f, 2.0f);
                const auto pos = c.getPosition();
                const auto offset = pos.getOffset().inSeconds();
                const auto length = pos.getLength().inSeconds();
                g.setColour (juce::Colours::black.withAlpha (0.6f));
                if (thumb->getTotalLength() > 0.0)
                    thumb->drawChannels (g, area.toNearestInt(), offset, offset + length, 1.0f);
                else
                {
                    g.setFont (theme::small (11.0f));
                    g.drawText (u8 ("파형 읽는 중…"), area.toNearestInt(), juce::Justification::centred);
                }
            }
        }

        // 페이드: 줄어드는 만큼 어둡게 덮고, 고른 리전에는 손잡이를 보인다
        if (dynamic_cast<const te::AudioClipBase*> (&c) != nullptr)
        {
            auto& clip = const_cast<te::Clip&> (c);
            const auto body = b.withTrimmedTop (titleHeight);
            const auto inW = (float) (session_.clipFadeInBeats (clip) * pixelsPerBeat_);
            const auto outW = (float) (session_.clipFadeOutBeats (clip) * pixelsPerBeat_);
            g.setColour (theme::background.withAlpha (0.6f));
            if (inW > 1.0f)
            {
                juce::Path p;
                p.addTriangle (body.getX(), body.getY(), body.getX() + inW, body.getY(), body.getX(), body.getBottom());
                g.fillPath (p);
            }
            if (outW > 1.0f)
            {
                juce::Path p;
                p.addTriangle (body.getRight(), body.getY(), body.getRight() - outW, body.getY(), body.getRight(), body.getBottom());
                g.fillPath (p);
            }
            if (selected && mode_ == Mode::trim && b.getWidth() >= 56.0f)
                for (int which : { 1, 2 })
                {
                    const auto hy = b.getY() + juce::jmin (22.0f, b.getHeight() * 0.35f);
                    const auto centre = which == 1 ? juce::Point<float> (juce::jmin (b.getRight() - 4.0f, b.getX() + juce::jmax (9.0f, inW)), hy)
                                                   : juce::Point<float> (juce::jmax (b.getX() + 4.0f, b.getRight() - juce::jmax (9.0f, outW)), hy);
                    const auto held = (drag_ == Drag::fadeIn && which == 1) || (drag_ == Drag::fadeOut && which == 2);
                    const auto r = held ? 8.0f : 6.0f;
                    g.setColour (juce::Colours::black.withAlpha (0.75f));
                    g.fillEllipse (juce::Rectangle<float> (r * 2.0f + 3.0f, r * 2.0f + 3.0f).withCentre (centre));
                    g.setColour (juce::Colours::white);
                    g.fillEllipse (juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (centre));
                }
        }

        // 노트 미리보기
        if (auto* midi = dynamic_cast<const te::MidiClip*> (&c))
        {
            const auto& notes = const_cast<te::MidiClip*> (midi)->getSequence().getNotes();
            if (! notes.isEmpty())
            {
                int lo = 127, hi = 0;
                for (auto* n : notes)
                {
                    lo = juce::jmin (lo, n->getNoteNumber());
                    hi = juce::jmax (hi, n->getNoteNumber());
                }

                const auto area = b.withTrimmedTop (titleHeight + 4.0f).reduced (3.0f, 4.0f);
                const auto range = (float) juce::jmax (8, hi - lo + 1);
                const auto rowH = juce::jmax (2.0f, area.getHeight() / range);
                const auto ppb = (float) pixelsPerBeat_;
                g.setColour (juce::Colours::black.withAlpha (0.7f));

                for (auto* n : notes)
                {
                    const auto x = b.getX() + (float) n->getStartBeat().inBeats() * ppb;
                    const auto w = juce::jmax (2.0f, (float) n->getLengthBeats().inBeats() * ppb - 1.0f);
                    if (x > dirty.getRight() || x + w < dirty.getX())
                        continue;
                    const auto y = area.getBottom() - ((float) (n->getNoteNumber() - lo) + 1.0f) * (area.getHeight() / range);
                    g.fillRect (x, y, w, juce::jmin (rowH, 3.0f));
                }
            }
        }
    }

    // Stem Separator 로 나누는 중: 다 된 만큼 밝은 띠가 차오르고 몇 % 인지
    if (const auto progress = session_.stemSplitProgress(); progress >= 0.0f && session_.stemSplitClipId() == c.itemID)
    {
        const auto band = b.withTrimmedTop (titleHeight).reduced (1.0f);
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillRect (band);
        g.setColour (theme::primary.withAlpha (0.35f));
        g.fillRect (band.withWidth (band.getWidth() * progress));
        g.setColour (theme::primary);
        g.fillRect (band.withTop (band.getBottom() - 3.0f).withWidth (band.getWidth() * progress));
        if (band.getWidth() > 90.0f)
        {
            g.setColour (theme::text);
            g.setFont (theme::font (12.0f, true));
            g.drawText (u8 ("나누는 중 ") + juce::String (juce::roundToInt (progress * 100.0f)) + "%", band.reduced (8.0f, 0.0f).toNearestInt(),
                        juce::Justification::centredLeft, true);
        }
    }

    if (selected)
    {
        g.setColour (juce::Colours::white);
        g.drawRoundedRectangle (b.reduced (0.75f), corner, 1.5f);
    }
}

void ArrangeView::paint (juce::Graphics& g)
{
    PD_PERF ("arrange.paint");
    g.fillAll (theme::background);
    noteSelection(); // 새로 고른 리전이 있으면 반짝이게

    // 지운 트랙의 헤더: 그 자리에서 납작해지며 사라진다 (아래 줄들이 미끄러져 올라와 덮는다)
    if (! headerGhosts_.empty())
    {
        const auto now = juce::Time::getMillisecondCounterHiRes();
        for (const auto& ghost : headerGhosts_)
        {
            const auto t = juce::jlimit (0.0f, 1.0f, (float) ((now - ghost.startMs) / 200.0));
            const auto k = theme::motion::ease (t);
            const auto b = ghost.bounds.withHeight (ghost.bounds.getHeight() * (1.0f - 0.6f * k));
            juce::Graphics::ScopedSaveState save (g);
            g.setOpacity (1.0f - k);
            g.setColour (theme::surface);
            g.fillRect (b);
            g.setColour (ghost.colour);
            g.fillRect (b.withWidth (4.0f));
            g.setColour (theme::text);
            g.setFont (theme::font (15.0f, true));
            g.drawFittedText (ghost.name, b.withTrimmedLeft (44.0f).withTrimmedRight (8.0f).toNearestInt(), juce::Justification::centredLeft, 1, 0.7f);
        }
    }

    const auto w = (float) getWidth();
    const auto h = (float) getHeight();
    const auto left = lanesLeft();
    const auto allTracks = rows();
    auto* selTrack = session_.selectedTrack();
    // 다시 그릴 칸 (재생 중에는 재생 위치의 좁은 줄뿐): 여기에 안 걸리는 줄 · 격자 · 리전은 건너뛴다
    const auto dirty = g.getClipBounds().toFloat();

    // 레인
    for (int i = 0; i < allTracks.size(); ++i)
    {
        const auto top = trackTop (i);
        if (top > h || top + trackHeight_ < rulerHeight || top > dirty.getBottom() || top + (float) trackHeight_ < dirty.getY())
            continue;

        g.setColour (allTracks[i] == selTrack ? theme::laneSelected : theme::background);
        g.fillRect (left, top, w - left, (float) trackHeight_);
        g.setColour (theme::separator);
        g.fillRect (left, top + (float) trackHeight_ - 1.0f, w - left, 1.0f);
    }

    // 격자
    // (박자 변화가 있으면 마디 길이가 구간마다 다르다: 마디 지도를 따라 그린다)
    const auto bars = session_.barMap();
    const auto viewEndBeat = xToBeat (w);
    const auto beatsVisible = pixelsPerBeat_ >= 10.0;
    const auto perBar = bars.perBarAt (scrollBeats_);
    const auto barStep = pixelsPerBeat_ * perBar >= 40.0 ? 1 : (pixelsPerBeat_ * perBar >= 20.0 ? 2 : 4);
    bars.forEachLine (scrollBeats_, viewEndBeat, beatsVisible, [&] (double beat, bool isBar, int)
    {
        const auto x = beatToX (beat);
        if (x >= left && x >= dirty.getX() - 2.0f && x <= dirty.getRight() + 2.0f)
            theme::gridLine (g, x, (float) rulerHeight, (float) h, isBar ? theme::lineMid : theme::line);
    });

    // 루프 구간 (레인 위로 은은하게)
    const auto loopX1 = beatToX (session_.loopStartBeat());
    const auto loopX2 = beatToX (session_.loopEndBeat());
    if (session_.loopEnabled() || session_.punchEnabled())
    {
        // 펀치를 켜 두면 그 구간이 녹음될 자리라는 뜻으로 붉게
        g.setColour ((session_.punchEnabled() ? theme::red : theme::yellow).withAlpha (0.06f));
        g.fillRect (juce::jmax (left, loopX1), rulerHeight, juce::jmax (0.0f, loopX2 - juce::jmax (left, loopX1)), h - rulerHeight);
    }

    // 클립
    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (juce::Rectangle<float> (left, rulerHeight, w - left, h - rulerHeight).toNearestInt());
        drawnClips_.clear();

        for (int i = 0; i < allTracks.size(); ++i)
        {
            const auto top = trackTop (i);
            if (top > h || top + trackHeight_ < rulerHeight)
                continue;

            // 묶음 트랙의 줄: 안에 든 트랙들의 리전을 얇은 띠로 겹쳐 보여 준다 (접어 두어도 어디에 무엇이 있는지 보이게)
            if (session_.isStack (*allTracks[i]))
            {
                const auto members = session_.stackMembers (*allTracks[i]);
                const auto area = juce::Rectangle<float> (left, top + 6.0f, w - left, (float) trackHeight_ - 15.0f);
                const auto each = juce::jlimit (3.0f, 12.0f, area.getHeight() / (float) juce::jmax (1, members.size()));
                for (int m = 0; m < members.size(); ++m)
                {
                    const auto y = area.getY() + (float) m * juce::jmin (each + 2.0f, area.getHeight() / (float) members.size());
                    for (auto* c : members[m]->getClips())
                    {
                        const auto x1 = beatToX (session_.clipStartBeat (*c));
                        const auto x2 = beatToX (session_.clipStartBeat (*c) + session_.clipLengthBeats (*c));
                        if (x2 < juce::jmax (left, dirty.getX() - 2.0f) || x1 > juce::jmin (w, dirty.getRight() + 2.0f))
                            continue;
                        auto colour = session_.clipColour (*c);
                        if (colour.isTransparent())
                            colour = members[m]->getColour();
                        g.setColour (colour.withAlpha (session_.isClipMuted (*c) ? 0.25f : 0.7f));
                        g.fillRoundedRectangle (x1 + 0.5f, y, juce::jmax (2.0f, x2 - x1 - 1.0f), each, 2.0f);
                    }
                }
                continue;
            }

            for (auto* c : allTracks[i]->getClips())
            {
                bool dragging = false;
                if (moved_ && (drag_ == Drag::move || drag_ == Drag::resize))
                    for (const auto& o : originals_)
                        dragging = dragging || (o.id == c->itemID && (drag_ == Drag::move || o.id == dragClipId_));

                const auto copying = drag_ == Drag::move && (copyMod_ || lastEvent_.mods.isAltDown());
                auto b = clipBounds (*c, i);
                drawClip (g, *c, b, allTracks[i]->getColour().withMultipliedAlpha (dragging && ! copying ? 0.3f : 1.0f),
                          isSelected (c) && ! dragging);
                if (b.getRight() >= left && b.getX() <= w && b.getBottom() >= rulerHeight && b.getY() <= h)
                {
                    auto own = session_.clipColour (*c);
                    drawnClips_.push_back ({ c->itemID, b, own.isTransparent() ? allTracks[i]->getColour() : own });
                }
            }
        }
        paintMotion (g);

        // 녹음 중: 녹음하는 트랙에 빨간 리전과 지금까지 친 노트 (Logic처럼)
        if (session_.isRecording())
            if (auto* rt = session_.recordingTrack())
            {
                const auto index = allTracks.indexOf (rt);
                const auto notes = session_.recordedSoFar();
                const auto start = session_.recordingStartBeat();
                auto end = session_.recordingNowBeat();
                auto from = start;
                if (session_.loopEnabled() && end < start) // 루프를 한 바퀴 돌았으면 루프 전체
                {
                    from = juce::jmin (start, session_.loopStartBeat());
                    end = session_.loopEndBeat();
                }
                if (index >= 0)
                {
                    const auto top = trackTop (index);
                    const juce::Rectangle<float> b (beatToX (from), top + 5.0f, juce::jmax (4.0f, (float) ((end - from) * pixelsPerBeat_)),
                                                    (float) trackHeight_ - 13.0f);
                    g.setColour (theme::red.withAlpha (0.35f));
                    g.fillRoundedRectangle (b, 4.0f);
                    g.setColour (theme::red);
                    g.drawRoundedRectangle (b.reduced (0.5f), 4.0f, 1.0f);

                    if (! notes.empty())
                    {
                        int lo = 127, hi = 0;
                        for (const auto& n : notes) { lo = juce::jmin (lo, n.pitch); hi = juce::jmax (hi, n.pitch); }
                        const auto range = (float) juce::jmax (12, hi - lo + 1);
                        const auto body = b.reduced (2.0f, 6.0f);
                        g.setColour (juce::Colours::white.withAlpha (0.85f));
                        for (const auto& n : notes)
                        {
                            const auto y = body.getBottom() - ((float) (n.pitch - lo) + 0.5f) / range * body.getHeight();
                            g.fillRect (beatToX (n.startBeat), y - 1.0f, juce::jmax (2.0f, (float) (n.lengthBeats * pixelsPerBeat_)), 2.0f);
                        }
                    }
                }
            }

        // 끌고 있는 클립들의 새 자리
        if (moved_ && (drag_ == Drag::move || drag_ == Drag::resize))
        {
            for (const auto& o : originals_)
            {
                auto* c = te::findClipForID (session_.edit(), o.id);
                if (c == nullptr)
                    continue;

                const auto isResized = drag_ == Drag::resize && o.id == dragClipId_;
                const auto trackIndex = drag_ == Drag::move ? o.track + ghostDeltaTracks_ : o.track;
                const auto start = drag_ == Drag::move ? o.start + ghostDeltaBeats_ : o.start;
                const auto len = isResized ? ghostLength_ : o.length;
                if (drag_ == Drag::resize && ! isResized)
                    continue;

                const juce::Rectangle<float> b (beatToX (start), trackTop (trackIndex) + 5.0f, (float) (len * pixelsPerBeat_), (float) trackHeight_ - 13.0f);
                auto* t = allTracks[trackIndex];
                drawClip (g, *c, b, t != nullptr ? t->getColour() : theme::accent, true);
            }

            if (drag_ == Drag::move && (copyMod_ || lastEvent_.mods.isAltDown()))
            {
                g.setColour (theme::text);
                g.setFont (theme::small (12.0f, true));
                g.drawText ("+COPY", juce::Rectangle<float> (lastEvent_.pos.x + 12.0f, lastEvent_.pos.y - 24.0f, 60.0f, 16.0f), juce::Justification::centredLeft);
            }
        }
    }

    // 오토메이션 보기: 리전 위에 곡선과 점 (눈금자·재생헤드보다는 아래)
    if (mode_ == Mode::automation)
        paintAutomation (g);

    // 눈금자
    g.setColour (theme::surface);
    g.fillRect (0.0f, 0.0f, w, rulerBand_);

    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (juce::Rectangle<float> (left, 0.0f, w - left, rulerBand_).toNearestInt());

        auto loopA = loopX1, loopB = loopX2;
        if (drag_ == Drag::ruler && moved_)
        {
            const auto a = xToBeat (downEvent_.pos.x), b = xToBeat (lastEvent_.pos.x);
            const auto start = session_.floorToBar (juce::jmin (a, b));
            loopA = beatToX (start);
            loopB = beatToX (juce::jmax (bars.barStart (bars.barAt (start) + 1), bars.ceilToBar (juce::jmax (a, b))));
        }

        // 사이클 구간: Logic처럼 눈금자 위쪽의 노란 띠 (꺼져 있으면 회색)
        // 펀치 녹음을 켜 두면 아래쪽 절반이 빨간 띠 (Logic 의 오토펀치 구간처럼): 녹음은 이 구간에서만 된다
        const auto loopRect = juce::Rectangle<float> (loopA, 2.0f, loopB - loopA, 10.0f);
        g.setColour (session_.loopEnabled() || drag_ == Drag::ruler ? theme::yellow : theme::raisedHi);
        g.fillRoundedRectangle (loopRect, 2.5f);
        if (session_.punchEnabled())
        {
            g.setColour (theme::red);
            g.fillRoundedRectangle (loopRect.withTrimmedTop (5.0f), 2.5f);
        }

        g.setFont (theme::small (11.0f, true));
        bars.forEachLine (scrollBeats_, viewEndBeat, false, [&] (double beat, bool, int bar)
        {
            if (bar % barStep != 0)
                return;
            const auto x = beatToX (beat);
            if (x > dirty.getRight() || x + 46.0f < dirty.getX())
                return;
            g.setColour (theme::textDim);
            g.fillRect (x, rulerBand_ - 8.0f, 1.0f, 8.0f);
            g.drawText (juce::String (bar + 1), juce::Rectangle<float> (x + 4.0f, 13.0f, 40.0f, rulerBand_ - 15.0f), juce::Justification::centredLeft);
        });

        // 박자 변화: 그 마디 선에 박자표 꼬리표. 마디 번호를 가리지 않게 번호 오른쪽에 붙인다 (템포 꼬리표는 아래 줄)
        for (size_t i = 1; i < bars.segments.size(); ++i)
        {
            const auto& segment = bars.segments[i];
            const auto x = beatToX (segment.beat);
            if (x < left - 80.0f || x > w)
                continue;
            const auto numberWidth = juce::GlyphArrangement::getStringWidth (theme::small (11.0f, true), juce::String (segment.bar + 1));
            const auto tag = juce::Rectangle<float> (x + 4.0f + numberWidth + 4.0f, 14.0f, 30.0f, 13.0f);
            g.setColour (theme::primary.withAlpha (0.95f));
            g.fillRoundedRectangle (tag, 3.0f);
            g.fillRect (x, 2.0f, 1.5f, rulerBand_ - 2.0f); // 마디 선을 눈금자 위까지 진하게
            g.setColour (theme::onPrimary);
            g.setFont (theme::small (9.5f, true));
            g.drawText (juce::String (segment.numerator) + "/" + juce::String (segment.denominator), tag, juce::Justification::centred, false);
        }
        g.setFont (theme::small (11.0f, true));

        // 템포 변화: 눈금자 아래쪽에 작은 숫자 꼬리표
        {
            const auto tempos = session_.tempoPoints();
            // 서서히 바뀌는 구간: 두 꼬리표 사이를 잇는 선
            for (size_t i = 0; i + 1 < tempos.size(); ++i)
                if (std::abs (tempos[i].curve) < 0.999f)
                {
                    const auto x0 = juce::jmax (left, beatToX (tempos[i].beat)), x1 = juce::jmin ((float) w, beatToX (tempos[i + 1].beat));
                    if (x1 > x0)
                    {
                        g.setColour (theme::accent.withAlpha (0.9f));
                        const auto lo = rulerBand_ - 3.0f, hi = rulerBand_ - 13.0f;
                        const auto up = tempos[i + 1].bpm > tempos[i].bpm;
                        g.drawLine (x0, up ? lo : hi, x1, up ? hi : lo, 1.5f);
                    }
                }
            for (size_t i = 1; i < tempos.size(); ++i)
            {
                const auto x = beatToX (tempos[i].beat);
                if (x < left - 60.0f || x > w)
                    continue;
                const auto tag = juce::Rectangle<float> (x, rulerBand_ - 15.0f, 44.0f, 13.0f);
                g.setColour (theme::accent.withAlpha (0.9f));
                g.fillRoundedRectangle (tag, 3.0f);
                g.fillRect (x, rulerBand_ - 15.0f, 1.5f, 15.0f);
                g.setColour (theme::background);
                g.setFont (theme::small (9.5f, true));
                g.drawText (juce::String (juce::roundToInt (tempos[i].bpm)), tag, juce::Justification::centred, false);
            }
        }

        // 마커: 눈금자 위쪽 줄의 깃발 + 레인을 가로지르는 옅은 선
        {
            const juce::Colour markerColour (0xffe8b84a); // 리전·재생헤드와 겹치지 않는 호박색
            const auto all = session_.markers();
            for (int i = 0; i < (int) all.size(); ++i)
            {
                const auto flag = markerBounds (all, i);
                if (flag.getRight() < left || flag.getX() > w)
                    continue;
                g.setColour (markerColour.withAlpha (0.28f));
                g.fillRect (flag.getX(), rulerBand_, 1.0f, h - rulerBand_);
                g.setColour (markerColour);
                g.fillRoundedRectangle (flag, 3.0f);
                g.fillRect (flag.getX(), flag.getY(), 1.5f, rulerBand_ - 2.0f);
                g.setColour (theme::background);
                g.setFont (theme::small (10.5f, true));
                g.drawText (all[(size_t) i].name, flag.reduced (5.0f, 0.0f), juce::Justification::centredLeft, true);
            }
        }

        // 재생 위치: 손가락 화면은 머리를 크게 (잡는 범위는 더 넓다)
        const auto px = beatToX (session_.positionBeats());
        const auto headW = theme::density::pick (20.0f, 14.0f), headH = theme::density::pick (16.0f, 11.0f);
        juce::Path head;
        head.startNewSubPath (px - headW * 0.5f, rulerBand_ - headH - 1.0f);
        head.lineTo (px + headW * 0.5f, rulerBand_ - headH - 1.0f);
        head.lineTo (px + headW * 0.5f, rulerBand_ - headH * 0.55f);
        head.lineTo (px, rulerBand_ - 1.0f);
        head.lineTo (px - headW * 0.5f, rulerBand_ - headH * 0.55f);
        head.closeSubPath();
        g.setColour (drag_ == Drag::playhead ? theme::primary : theme::playhead);
        g.fillPath (head);
    }

    g.setColour (theme::separator);
    g.fillRect (0.0f, rulerBand_ - 1.0f, w, 1.0f);
    if (chordLaneVisible())
    {
        paintChordLane (g);
        g.setColour (theme::separator);
        g.fillRect (0.0f, rulerHeight - 1.0f, w, 1.0f);
    }

    const auto px = beatToX (session_.positionBeats());
    if (px >= left)
    {
        const auto scrub = drag_ == Drag::playhead;
        g.setColour (scrub ? theme::primary : theme::playhead);
        g.fillRect (px - (scrub ? 1.0f : 0.5f), rulerBand_, scrub ? 2.0f : 1.0f, h - rulerBand_);
        if (scrub)
        {
            // 끄는 동안 위치 (마디.박) 이름표: 손가락에 가리지 않게 헤드 옆 레인 위쪽에
            const auto label = session_.positionText (session_.positionBeats()).upToLastOccurrenceOf (".", false, false);
            const auto font = theme::font (theme::type::label, true);
            const auto tw = juce::GlyphArrangement::getStringWidth (font, label) + 20.0f;
            auto tag = juce::Rectangle<float> (px + 8.0f, rulerHeight + 6.0f, tw, 26.0f);
            if (tag.getRight() > w - 4.0f)
                tag.setX (px - 8.0f - tw);
            g.setColour (theme::primary);
            g.fillRoundedRectangle (tag, 13.0f);
            g.setColour (theme::onPrimary);
            g.setFont (font);
            g.drawText (label, tag, juce::Justification::centred);
        }
    }

    // 헤더 칸 바탕 (트랙 아래 빈 곳)
    const auto headersBottom = juce::jmax (rulerHeight, trackTop (allTracks.size()));
    g.setColour (theme::surface);
    g.fillRect (0.0f, headersBottom, left, h - headersBottom);
    g.setColour (theme::surface);
    g.fillRect (0.0f, 0.0f, left, rulerHeight - 1.0f);
    g.setColour (theme::separator);
    g.fillRect (left - 1.0f, 0.0f, 1.0f, h);

    // 왼쪽 위 칸: 프로젝트 이름 + 헤더 접기 꺾쇠 (‹ 접기 / › 펴기)
    icons::draw (g, headersFolded_ ? icons::Kind::chevronRight : icons::Kind::chevronLeft,
                 juce::Rectangle<float> (left - 28.0f, 0.0f, 24.0f, rulerBand_).withSizeKeepingCentre (20.0f, 20.0f), theme::textDim);
    if (! headersFolded_)
    {
        g.setColour (theme::text);
        g.setFont (theme::font (13.0f, true));
        g.drawText (session_.projectName(), juce::Rectangle<float> (12.0f, 0.0f, left - 44.0f, rulerBand_), juce::Justification::centredLeft, true);
    }
    if (chordLaneVisible())
    {
        // 코드 트랙 머리 칸: 이름과 메뉴 표시 (톡 = 코드 트랙 메뉴)
        const auto head = chordHeaderArea();
        g.setColour (theme::separator);
        g.fillRect (0.0f, head.getY() - 1.0f, left, 1.0f);
        g.setColour (theme::primary);
        g.fillRect (head.withWidth (4.0f).reduced (0.0f, 3.0f));
        g.setColour (theme::textDim);
        g.setFont (theme::small (12.0f, true));
        g.drawText (headersFolded_ ? u8 ("코드") : u8 ("코드 트랙"), head.withTrimmedLeft (12.0f).withTrimmedRight (30.0f), juce::Justification::centredLeft, true);
        icons::draw (g, icons::Kind::more, head.withLeft (head.getRight() - 30.0f).withSizeKeepingCentre (18.0f, 18.0f), theme::textDim);
    }

    // 범위 선택 네모
    if (drag_ == Drag::marquee && ! marquee_.isEmpty())
    {
        g.setColour (theme::primary.withAlpha (0.16f));
        g.fillRect (marquee_);
        g.setColour (theme::primary);
        g.drawRect (marquee_, 1.5f);
    }

    // 샘플을 끌고 있으면: 놓일 트랙을 칠하고, 놓일 박자에 세로선 + 이름표
    if (drop_.track > -2)
    {
        const auto x = beatToX (drop_.beat);
        const auto lane = drop_.track >= 0 ? juce::Rectangle<float> (left, trackTop (drop_.track), w - left, (float) trackHeight_)
                                           : juce::Rectangle<float> (left, trackTop (allTracks.size()), w - left, (float) trackHeight_);
        g.setColour (theme::primary.withAlpha (0.14f));
        g.fillRect (lane);
        g.setColour (theme::primary);
        g.drawRect (lane, 1.5f);
        g.fillRect (x - 1.0f, rulerHeight, 2.0f, h - rulerHeight);
        const auto label = drop_.track >= 0 ? drop_.name : juce::String::fromUTF8 ("새 트랙 · ") + drop_.name;
        const auto font = theme::font (theme::type::caption, true);
        const auto tw = juce::jmin (lane.getWidth() - 8.0f, juce::GlyphArrangement::getStringWidth (font, label) + 16.0f);
        // 새 트랙 자리가 화면 아래로 벗어나 있어도 이름표는 보이게
        auto tag = juce::Rectangle<float> (x + 4.0f, juce::jlimit (rulerHeight + 4.0f, h - 24.0f, lane.getY() + 4.0f), tw, 20.0f);
        if (tag.getRight() > w - 4.0f)
            tag.setX (x - 4.0f - tw);
        g.setColour (theme::primary);
        g.fillRoundedRectangle (tag, 10.0f);
        g.setColour (theme::onPrimary);
        g.setFont (font);
        g.drawText (label, tag.reduced (8.0f, 0.0f), juce::Justification::centredLeft, true);
    }
}


//==============================================================================
// 샘플 끌어 놓기

bool ArrangeView::isInterestedInDragSource (const SourceDetails& d)
{
    return sampledrag::isSample (d.description) || sampledrag::isRow (d.description);
}

ArrangeView::DropTarget ArrangeView::dropFor (const SourceDetails& d) const
{
    if (sampledrag::isRow (d.description))
    {
        // 악기·이펙트: 트랙 머리든 레인이든 그 트랙에 (빈 곳이면 새 트랙). 박자는 상관없다.
        DropTarget t;
        const auto p = d.localPosition.toFloat();
        if (p.y < rulerHeight)
            return t;
        const auto index = trackIndexAt (p.y);
        t.track = juce::isPositiveAndBelow (index, rows().size()) ? index : -1;
        t.beat = scrollBeats_;
        t.name = sampledrag::rowTitleOf (d.description);
        return t;
    }
    return dropTargetAt (d.localPosition.toFloat(), sampledrag::fileFrom (d.description).getFileNameWithoutExtension());
}

ArrangeView::DropTarget ArrangeView::dropTargetAt (juce::Point<float> p, const juce::String& name) const
{
    DropTarget t;
    if (p.x < lanesLeft() || p.y < rulerHeight || ! getLocalBounds().toFloat().contains (p))
        return t; // 헤더·눈금자 위·화면 밖은 놓을 곳이 아니다
    t.name = name;
    const auto grid = snapGrid();
    t.beat = juce::jmax (0.0, std::round (xToBeat (p.x) / grid) * grid);
    const auto tracks = rows();
    const auto index = trackIndexAt (p.y);
    // 오디오 트랙 위면 그 트랙, 악기 트랙이나 빈 곳이면 새 오디오 트랙
    t.track = juce::isPositiveAndBelow (index, tracks.size()) && session_.isAudioTrack (*tracks[index]) ? index : -1;
    return t;
}

void ArrangeView::itemDragMove (const SourceDetails& d)
{
    const auto t = dropFor (d);
    if (t.track != drop_.track || t.beat != drop_.beat)
    {
        if (t.track != drop_.track && t.track > -2)
            haptics::tick();
        drop_ = t;
        repaint();
    }
}

void ArrangeView::itemDragExit (const SourceDetails&)
{
    drop_ = {};
    repaint();
}

void ArrangeView::itemDropped (const SourceDetails& d)
{
    const auto t = dropFor (d);
    drop_ = {};
    repaint();
    if (t.track < -1)
        return;
    if (sampledrag::isRow (d.description))
    {
        if (onRowDropped)
            onRowDropped (d.description, t.track);
        haptics::click();
        return;
    }
    const auto file = sampledrag::fileFrom (d.description);
    if (samples::isMidiFile (file))
    {
        // MIDI 파일은 놓은 박 자리에 새 MIDI 트랙으로 (악기는 기본 건반, 브라우저에서 바꾸기)
        if (session_.importMidiFile (file, t.beat) > 0)
        {
            haptics::click();
            trackAdded();
        }
        return;
    }
    const auto info = samples::describe (file, file.getParentDirectory());
    const auto tracks = rows();
    auto* into = t.track >= 0 ? tracks[t.track] : nullptr;
    // 새 트랙으로 갈 때는 고른 트랙에 들어가지 않게 고른 것을 비운다
    if (into == nullptr)
        session_.select (nullptr, nullptr);
    if (session_.addSample (file, t.beat, info.bpm, true, into) != nullptr)
    {
        haptics::click();
        if (into == nullptr)
            trackAdded(); // 새 트랙이 보이게
    }
}
} // namespace pd
