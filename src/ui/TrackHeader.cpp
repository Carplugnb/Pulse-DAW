// 트랙 머리: 이름 · M · S · 볼륨 · 접기 · 트랙 메뉴
#include "Motion.h"
#include "../engine/PerfLog.h"
#include "ArrangeView.h"
#include "Haptics.h"
#include "AppSettings.h"
#include "../plugins/BuiltIns.h"
#include "SampleDrag.h"
#include "SetMenu.h"
#include "SoundMenu.h"
#include "../engine/SampleLibrary.h"
#include "ArrangeInternal.h"

namespace pd
{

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
    name_.setBorderSize (juce::BorderSize<int> (1, 1, 1, 0)); // 좁은 칸이라 여백을 두지 않는다 ("Dexed" 가 "Dex…" 로 잘렸다)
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

    // 왼쪽 가장자리에 트랙 색 띠. 묶음에 든 트랙은 묶음 색 띠가 이어져 내려오고, 제 색 띠는 한 칸 안쪽에 있다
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
        icons::drawTrack (g, b, audio ? icons::Track::audio : session_.instrumentLabel (*tr).containsIgnoreCase ("drum") ? icons::Track::drums : icons::Track::keys,
                          (audio ? (session_.isInputMonitoring (*tr) ? theme::orange : theme::accent) : tr->getColour()).withAlpha (0.95f));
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

    // 좁은 헤더 (세워 든 휴대폰): 단추 옆에는 이름이 들어갈 자리가 없다. 볼륨이 없으니 이름을 아랫줄에 온전히 적는다
    const auto nameBelow = compact_ && twoRows;
    name_.setFont (theme::font (nameBelow ? 13.0f : 15.0f, true));
    if (nameBelow)
    {
        sideLayout_ = false;
        volume_.setVisible (false);
        monitor_.setVisible (false);
        name_.setBounds (r.removeFromBottom (juce::jlimit (16, 22, r.getHeight() - 34)).withTrimmedLeft (2));
        r.removeFromBottom (2);
        const auto w = juce::jmin (36, r.getHeight() + 6), h = juce::jmin (36, r.getHeight());
        solo_.setBounds (r.removeFromRight (w).withSizeKeepingCentre (w, h));
        r.removeFromRight (8);
        mute_.setBounds (r.removeFromRight (w).withSizeKeepingCentre (w, h));
        r.removeFromRight (4);
        placeTypeIcon (r);
        refresh();
        return;
    }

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


    // 손가락으로 헤더를 위아래로 밀면 트랙 목록을 스크롤한다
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

    // 이미 고른 트랙의 아이콘을 톡 = 그 악기 화면 (첫 톡은 고르기만 한다)
    const auto wasSelected = session_.selectedTrack() == tr;
    auto* clip = session_.selectedAnyClip();
    session_.select (tr, clip != nullptr && clip->getTrack() == tr ? clip : nullptr);
    const auto reach = ev.kind == PointerKind::touch ? 13.0f : 3.0f;
    if (onOpenInstrument != nullptr && ! typeIcon_.isEmpty() && typeIcon_.toFloat().expanded (reach).contains (ev.pos) && ! name_.getBounds().toFloat().contains (ev.pos))
    {
        if (wasSelected || ev.clicks >= 2)
        {
            haptics::tick();
            onOpenInstrument (*tr);
        }
        return;
    }

    if (ev.clicks >= 2)
        name_.showEditor();
}

void TrackHeader::showMenu (juce::Component* target)
{
    auto* tr = track();
    if (tr == nullptr)
        return;

    juce::PopupMenu presets;
    addSoundItems (presets, currentSound (session_, *tr), [this] (const juce::String& id, const juce::String&)
    {
        if (auto* t = track())
        {
            applySound (session_, *t, id);
            refresh();
        }
    });
    presets.addSeparator();
    const auto current = session_.presetOf (*tr);
    for (int i = 0; i < numPresets; ++i)
    {
        const auto p = (InstrumentPreset) i;
        presets.addItem (presetName (p), true, current && *current == p, [this, p]
        {
            if (auto* t = track())
            {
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
        if (! b.isInstrument || b.id == "sounds" || b.id == "drums")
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
        // 세트: 쓰임새를 고르면 이펙트 몇 개와 울림이 한 번에
        {
            juce::PopupMenu picks;
            fillSetMenu (picks, [&session = session_, id = id_] (const sets::Set& s)
            {
                if (auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session.edit(), id)))
                {
                    sets::apply (session, *t, s);
                    if (session.onRemoved)
                        session.onRemoved (u8 ("‘") + u8 (s.name) + u8 ("’ 세트를 넣었어요"));
                }
            });
            m.addSubMenu (u8 ("세트 넣기 (이펙트 한 번에)"), picks);
        }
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

} // namespace pd
