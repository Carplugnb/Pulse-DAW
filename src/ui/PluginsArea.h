#pragma once

#include "../engine/PerfLog.h"
#include "../engine/TrackSets.h"
#include "PluginDetailView.h"
#include "SetMenu.h"

namespace pd
{

/** 플러그인 타일 하나: 이름 · 켜기/끄기 · 노브 몇 개 · 순서 · 빼기 · 전체 편집. */
class PluginTile : public juce::Component, private juce::Timer
{
public:
    PluginTile (Session& s, te::AudioTrack& track, te::Plugin& p, bool isInstrument)
        : session_ (s), trackId_ (track.itemID), pluginId_ (p.itemID), instrument_ (isInstrument)
    {
        name_ = p.getName();
        if (const auto* info = findEffect (p.getPluginType()))
            source_ = info->source;
        else if (dynamic_cast<te::FourOscPlugin*> (&p) != nullptr)
            source_ = "Tracktion 4OSC";
        else if (auto id = builtInIdOf (p); id.isNotEmpty())
            source_ = findBuiltIn (id)->manufacturer;
        else if (auto* ext = dynamic_cast<te::ExternalPlugin*> (&p))
            source_ = (ext->desc.pluginFormatName == bridge::formatName ? juce::String::fromUTF8 ("VST3 브리지") : ext->desc.pluginFormatName)
                      + juce::String::fromUTF8 (" · ") + ext->desc.manufacturerName;

        // 프리셋 버튼은 늘 둔다 (저장·가져오기·내보내기·자체 프로그램)
        hasPrograms_ = ! session_.programNames (p).isEmpty();
        addAndMakeVisible (program_);
        program_.onClick = [this] { showProgramMenu(); };
        updateProgramText();
        startTimerHz (2);

        native_.onClick = [this] { if (onOpenNativeEditor) onOpenNativeEditor (pluginId_); };
        if (hasNativeEditor (p) || hasPulseScreen (p))
            addAndMakeVisible (native_);

        makeKnobs (p);

        addAndMakeVisible (power_);
        power_.setClickingTogglesState (true);
        power_.setToggleState (p.isEnabled(), juce::dontSendNotification);
        power_.onClick = [this]
        {
            if (auto* pl = plugin())
                session_.setPluginEnabled (*pl, power_.getToggleState());
            repaint();
        };

        for (auto* b : { &left_, &right_, &remove_ })
        {
            addAndMakeVisible (*b);
            b->setVisible (! instrument_);
        }
        left_.onClick = [this] { if (auto* pl = plugin()) session_.movePlugin (*pl, -1); if (onChanged) onChanged(); };
        right_.onClick = [this] { if (auto* pl = plugin()) session_.movePlugin (*pl, 1); if (onChanged) onChanged(); };
        remove_.setIconColour (theme::red.withAlpha (0.85f));
        remove_.onClick = [this] { if (auto* pl = plugin()) session_.removePlugin (*pl); if (onChanged) onChanged(); };

        addAndMakeVisible (edit_);
        edit_.onClick = [this] { if (onOpenEditor) onOpenEditor (pluginId_); };

        // 바꾸기 · 옮기기 · 빼기를 한곳에 (길게 누르지 않아도 보이게)
        addAndMakeVisible (more_);
        more_.setTitle (instrument_ ? juce::String::fromUTF8 ("악기 메뉴 - 바꾸기") : juce::String::fromUTF8 ("이펙트 메뉴 - 바꾸기 · 옮기기 · 빼기"));
        more_.onClick = [this] { haptics::tick(); showTileMenu(); };
    }

    std::function<void()> onChanged;
    /** 바꾸기: 이펙트는 같은 자리에 다른 이펙트, 악기는 브라우저의 악기 목록 */
    std::function<void (te::EditItemID)> onReplace;
    std::function<void (te::EditItemID)> onOpenEditor, onOpenNativeEditor;
    juce::Button& programButton() { return program_; }
    juce::Button& moreButton() { return more_; }
    juce::Button& nativeButton() { return native_; }
    te::EditItemID pluginId() const { return pluginId_; }

    te::Plugin* plugin() const
    {
        if (auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), trackId_)))
            return findPlugin (*t, pluginId_);
        return nullptr;
    }

    void paint (juce::Graphics& g) override
    {
        auto* p = plugin();
        auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), trackId_));
        const auto enabled = p != nullptr && p->isEnabled();
        auto card = getLocalBounds().toFloat().reduced (2.0f).withTrimmedRight (5.0f).withTrimmedBottom (5.0f);

        // 타일: 짙은 판 + 머리줄, 맨 위에 가는 색 띠 (악기는 트랙 색, 꺼지면 회색)
        theme::drawCard (g, card, theme::surface, 6.0f, theme::raised);
        {
            juce::Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (card.toNearestInt());
            g.setColour (theme::raised);
            g.fillRect (card.withHeight (headerHeight));
            g.setColour (! enabled ? theme::textDim : (instrument_ && t != nullptr ? t->getColour() : theme::blue));
            g.fillRect (card.withHeight (3.0f));
        }

        g.setColour (enabled ? theme::text : theme::textDim);
        g.setFont (theme::font (14.0f, true));
        g.drawFittedText (name_, card.toNearestInt().withHeight ((int) headerHeight).reduced (10, 0).withTrimmedRight (82),
                          juce::Justification::centredLeft, 1, 0.7f);
        if (isLow())
            return;
        g.setColour (theme::textDim);
        g.setFont (theme::small (10.5f));
        g.drawText (juce::String::fromUTF8 (instrument_ ? "악기 · " : "이펙트 · ") + source_,
                    card.toNearestInt().withTop ((int) card.getY() + (int) headerHeight + 4).withHeight (14).reduced (10, 0),
                    juce::Justification::centredLeft, true);
    }

    void resized() override
    {
        auto card = getLocalBounds().reduced (2).withTrimmedRight (5).withTrimmedBottom (5);
        power_.setBounds (card.getRight() - 42, card.getY() + 4, 38, (int) headerHeight - 6);
        more_.setBounds (power_.getX() - 40, card.getY() + 4, 38, (int) headerHeight - 6);

        auto body = card.withTrimmedTop ((int) headerHeight + (isLow() ? 2 : 20)).reduced (8, isLow() ? 1 : 4);
        auto footer = body.removeFromBottom (isLow() ? 36 : 40);
        edit_.setBounds (footer.removeFromRight (native_.isVisible() ? 52 : 64));
        if (native_.isVisible())
        {
            footer.removeFromRight (4);
            native_.setBounds (footer.removeFromRight (52));
        }
        if (! instrument_)
        {
            // 자리가 모자라면 눌린 단추 대신 아예 숨긴다: 옮기기와 빼기는 위의 ⋯ 에도 있다
            const auto movable = footer.getWidth() >= 36 + 3 + 36;
            left_.setVisible (movable);
            right_.setVisible (movable);
            if (movable)
            {
                left_.setBounds (footer.removeFromLeft (36));
                footer.removeFromLeft (3);
                right_.setBounds (footer.removeFromLeft (36));
            }
            const auto removable = movable && footer.getWidth() >= 3 + 36;
            remove_.setVisible (removable);
            if (removable)
            {
                // 빼기는 옮기기와 떼어 둔다 (잘못 누르지 않게). 눌러도 알림의 "되돌리기"로 바로 살린다
                footer.removeFromLeft (juce::jmin (14, juce::jmax (3, footer.getWidth() - 36 - 64)));
                remove_.setBounds (footer.removeFromLeft (36));
            }
        }
        // 자체 프로그램이 있으면 이름을 보이는 넓은 줄, 없으면 아래 줄 빈자리에 작은 "프리셋" 버튼 (노브 자리를 줄이지 않게)
        if (hasPrograms_ || footer.getWidth() < 64)
        {
            body.removeFromBottom (isLow() ? 2 : 0);
            auto row = body.removeFromBottom (isLow() ? 34 : 38);
            body.removeFromBottom (4);
            program_.setBounds (row);
        }
        else
        {
            footer.removeFromRight (4);
            footer.removeFromLeft (4);
            program_.setBounds (footer.removeFromRight (juce::jmin (96, footer.getWidth())));
        }

        // 낮은 칸에서는 노브가 점처럼 줄어들었다: 한 칸이 64px 아래로 줄면 옆으로 칸을 늘리고, 그래도 모자라면 앞쪽 노브만.
        // 한 줄도 못 들어가면 노브를 숨긴다 (누를 것은 '화면' · '편집' 에 있다)
        constexpr int minCell = 64;
        const auto maxRows = body.getHeight() < 54 ? 0 : juce::jmax (1, body.getHeight() / minCell);
        const auto columns = juce::jlimit (2, 3, (knobs_.size() + maxRows - 1) / juce::jmax (1, maxRows));
        const auto shown = juce::jmin (knobs_.size(), maxRows * columns);
        for (int i = 0; i < knobs_.size(); ++i)
            knobs_[i]->setVisible (i < shown);
        const auto rows = (shown + columns - 1) / columns;
        if (rows == 0)
            return;

        const auto cellW = body.getWidth() / columns;
        const auto cellH = juce::jmin (96, body.getHeight() / rows);
        for (int i = 0; i < shown; ++i)
            knobs_[i]->setBounds (body.getX() + (i % columns) * cellW, body.getY() + (i / columns) * cellH, cellW, cellH);
    }

    static constexpr float headerHeight = 42.0f;
    /** 가장 낮은 타일: 머리줄 · 프리셋 · 아래 단추만 (작은 휴대폰을 눕혔을 때). 그 위로는 만든 곳과 손잡이도 */
    static constexpr int lowest = 127;
    bool isLow() const { return getHeight() < 150; }

private:
    void updateProgramText()
    {
        if (auto* p = plugin())
        {
            const auto text = programLabel (session_, *p);
            if (program_.getButtonText() != text)
                program_.setButtonText (text);
        }
    }

    void makeKnobs (te::Plugin& p)
    {
        knobs_.clear();
        if (auto* s = soundsOf (&p))
            patch_ = s->patch();
        // 간단히 보기와 같은 한국어 이름을 쓴다 (밝기 · 울림 …)
        const auto smart = smartParameters (p, 32);
        for (auto* param : mainParameters (p, instrument_ ? 6 : 4))
        {
            auto* knob = knobs_.add (new ParamKnob (*param, false));
            for (auto& sp : smart)
                if (sp.param == param && sp.label != parameterName (*param))
                    knob->setDisplayName (sp.label);
            addAndMakeVisible (knob);
        }
    }

    void timerCallback() override
    {
        updateProgramText();
        // 순정 소리를 바꾸면 손잡이도 그 소리의 것으로
        if (auto* p = plugin(); soundsOf (p) != nullptr && soundsOf (p)->patch() != patch_)
        {
            makeKnobs (*p);
            resized();
        }
        // Wine 너머 플러그인(Serum 등)은 앱을 켜고 몇 초 뒤에야 떠서, 타일을 만들 때는 자체 화면이 있는지 모른다:
        // 뜨고 나면 '화면' 단추를 붙인다 (전에는 다시 고를 때까지 안 보여 타일을 눌러도 파라미터만 나왔다)
        if (! native_.isVisible())
            if (auto* p = plugin(); p != nullptr && hasNativeEditor (*p))
            {
                addAndMakeVisible (native_);
                resized();
            }
    }

    void showProgramMenu()
    {
        if (auto* p = plugin())
            pd::showProgramMenu (session_, *p, program_, [this] (int i)
            {
                if (auto* pl = plugin())
                    session_.setProgram (*pl, i);
                updateProgramText();
            }, [safe = juce::Component::SafePointer<juce::Component> (this), this] { if (safe != nullptr) updateProgramText(); });
    }

    // 타일(머리·빈 곳)을 길게 누르면 메뉴(빼기 등), 길게 누른 채 옆으로 끌면 순서 바꾸기. 마우스는 바로 끌어도 된다.
    void showTileMenu()
    {
        juce::PopupMenu m;
        m.addItem (juce::String::fromUTF8 ("열기"), [this] { if (onOpenEditor) onOpenEditor (pluginId_); });
        m.addItem (power_.getToggleState() ? juce::String::fromUTF8 ("끄기 (바이패스)") : juce::String::fromUTF8 ("켜기"), [this] { power_.triggerClick(); });
        if (! instrument_)
        {
            m.addItem (juce::String::fromUTF8 ("다른 이펙트로 바꾸기 (같은 자리에)"), [this, id = pluginId_]
            {
                if (onReplace)
                    onReplace (id);
            });
            m.addItem (juce::String::fromUTF8 ("왼쪽으로 옮기기"), [this] { left_.triggerClick(); });
            m.addItem (juce::String::fromUTF8 ("오른쪽으로 옮기기"), [this] { right_.triggerClick(); });
            m.addSeparator();
            m.addItem (juce::String::fromUTF8 ("빼기"), [this] { remove_.triggerClick(); });
        }
        else if (onReplace)
            m.addItem (juce::String::fromUTF8 ("다른 악기로 바꾸기"), [this, id = pluginId_] { onReplace (id); });
        ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (this).withStandardItemHeight (44));
    }

    void setLifted (bool on)
    {
        lifted_ = on;
        setAlpha (on ? 0.75f : 1.0f);
        if (! on)
            setTransform ({});
        // 든 동안에는 옆으로 밀어도 목록이 스크롤되지 않게
        if (auto* vp = findParentComponentOfClass<juce::Viewport>())
            vp->setScrollOnDragMode (on ? juce::Viewport::ScrollOnDragMode::never : juce::Viewport::ScrollOnDragMode::nonHover);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        holdFired_ = movedWhileLifted_ = false;
        if (e.mods.isPopupMenu())
        {
            holdFired_ = true;
            showTileMenu();
            return;
        }
        hold_.onFire = [this]
        {
            holdFired_ = true;
            haptics::heavy();
            setLifted (true);
        };
        hold_.startTimer (450);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        const auto dx = e.getDistanceFromDragStartX();
        if (! lifted_)
        {
            if (std::abs (dx) > 8 || std::abs (e.getDistanceFromDragStartY()) > 8)
            {
                hold_.stopTimer();
                // 마우스는 길게 누르지 않아도 바로 든다 (손가락은 스크롤과 구분하려고 길게 눌러야 한다)
                if (! e.source.isTouch() && ! instrument_ && std::abs (dx) > 8)
                    setLifted (true);
            }
            if (! lifted_)
                return;
        }
        if (instrument_)
            return;
        movedWhileLifted_ = movedWhileLifted_ || std::abs (dx) > 10;
        setTransform (juce::AffineTransform::translation ((float) dx, 0.0f));
        toFront (false);
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        hold_.stopTimer();
        if (lifted_)
        {
            const auto steps = instrument_ ? 0 : juce::roundToInt ((float) e.getDistanceFromDragStartX() / (float) juce::jmax (1, getWidth()));
            const auto wasMoved = movedWhileLifted_;
            setLifted (false);
            if (steps != 0)
            {
                haptics::click();
                if (auto* pl = plugin())
                    for (int i = 0; i < std::abs (steps); ++i)
                        session_.movePlugin (*pl, steps > 0 ? 1 : -1);
                if (onChanged)
                    onChanged();
            }
            else if (! wasMoved && holdFired_)
                showTileMenu(); // 길게 누르고 그대로 뗐다
            return;
        }
        if (holdFired_)
            return;
        // 타일 머리(이름)를 톡 누르면 플러그인 화면을 연다
        if (e.mouseWasClicked() && e.getPosition().y < (int) headerHeight + 6 && onOpenNativeEditor != nullptr && onOpenEditor != nullptr)
        {
            if (native_.isVisible())
                onOpenNativeEditor (pluginId_);
            else
                onOpenEditor (pluginId_);
        }
    }

    Session& session_;
    const te::EditItemID trackId_, pluginId_;
    const bool instrument_;
    juce::String name_, source_;
    struct HoldTimer : juce::Timer
    {
        std::function<void()> onFire;
        void timerCallback() override { stopTimer(); if (onFire) onFire(); }
    } hold_;
    bool lifted_ = false, holdFired_ = false, movedWhileLifted_ = false;
public:
    bool lifted() const { return lifted_; }
    /** 시험용: 길게 누른 것처럼 */
    void fireHoldForTesting() { hold_.stopTimer(); if (hold_.onFire) hold_.onFire(); }
private:
    juce::OwnedArray<ParamKnob> knobs_;
    const sounds::Patch* patch_ = nullptr;
    IconButton power_ { "Bypass", icons::Kind::power, true };
    IconButton more_ { "More", icons::Kind::more };
    IconButton left_ { "Move left", icons::Kind::left }, right_ { "Move right", icons::Kind::right },
               remove_ { "Remove", icons::Kind::close };
    juce::TextButton edit_ { juce::String::fromUTF8 ("편집") };
    juce::TextButton native_ { juce::String::fromUTF8 ("화면") };
    juce::TextButton program_;
    bool hasPrograms_ = false;
};

/** Plug-ins 영역: 선택한 트랙의 악기 + 이펙트 타일을 가로로 늘어놓고, 끝에 '이펙트 추가'.
    타일에서 플러그인을 열면 이 영역 안에 그 플러그인 화면이 붙어서 뜬다.
    위의 트랙·재생은 그대로 쓸 수 있고, 크게 보기를 누르면 아래 영역이 커진다. */
class PluginsArea : public juce::Component, public juce::DragAndDropTarget, private Session::Listener, private juce::Timer
{
public:
    /** 플러그인 자리는 그대로인데 속(인스턴스 · 노브)이 바뀌었을 때 (브리지 플러그인이 뒤에서 다 떴을 때) */
    void refreshTiles() { rebuild(); }
    // 브라우저의 이펙트·악기 줄을 여기에 놓으면 고른 트랙에 들어간다
    std::function<void (const juce::var&)> onRowDropped;
    bool isInterestedInDragSource (const SourceDetails& d) override { return d.description.toString().startsWith ("pulse-row:"); }
    void itemDragEnter (const SourceDetails&) override { dropHover_ = true; repaint(); }
    void itemDragExit (const SourceDetails&) override { dropHover_ = false; repaint(); }
    void itemDropped (const SourceDetails& d) override
    {
        dropHover_ = false;
        repaint();
        if (onRowDropped)
            onRowDropped (d.description);
    }
    void paintOverChildren (juce::Graphics& g) override
    {
        if (dropHover_)
        {
            g.setColour (theme::primary.withAlpha (0.12f));
            g.fillRect (getLocalBounds());
            g.setColour (theme::primary);
            g.drawRect (getLocalBounds(), 2);
        }
    }
    bool dropHover_ = false;
    explicit PluginsArea (Session& s) : session_ (s)
    {
        setOpaque (true);
        addAndMakeVisible (viewport_);
        viewport_.setViewedComponent (&content_, false);
        viewport_.setScrollBarsShown (false, true);
        viewport_.setScrollOnDragMode (juce::Viewport::ScrollOnDragMode::nonHover);
        content_.addAndMakeVisible (add_);
        add_.onClick = [this] { showAddMenu(); };
        content_.addAndMakeVisible (sets_);
        ui::style (sets_, ui::Variant::secondary);
        sets_.setTooltip (juce::String::fromUTF8 ("쓰임새를 고르면 이펙트 몇 개와 울림이 한 번에 맞춰져요 (보컬 · 킥 · 통기타 …)"));
        sets_.onClick = [this] { showSets(); };
        session_.addListener (this);
        rebuild();
        startTimerHz (4);
    }

    ~PluginsArea() override
    {
        closeDetail();
        session_.removeListener (this);
    }

    /** 플러그인 화면을 열거나 닫았을 때 (MainComponent가 아래 영역 크기·화면 그리기 방식을 맞춘다). */
    std::function<void (bool opened)> onDetailChanged;
    /** '+ 이펙트' 메뉴의 '쓰임새·이름으로 찾기' (브라우저 이펙트 탭을 연다). */
    std::function<void()> onBrowseEffects;
    /** 자체 화면을 만들기 직전 (MainComponent가 OpenGL 그리기를 잠깐 내려놓는다). */
    std::function<void()> onBeforeNativeEditor;
    /** 크게 보기 단추. */
    std::function<void()> onToggleMaximize;
    /** 악기 바꾸기: 브라우저의 악기 목록을 연다 (MainComponent) */
    std::function<void()> onPickInstrument;

    /** 이펙트 고르기 메뉴. replacing 이 있으면 그 이펙트를 같은 자리에서 바꾼다 (되돌리기 한 번). */
    void showAddMenu (te::EditItemID replacing = {})
    {
        auto* track = session_.selectedTrack();
        if (track == nullptr)
            return;

        // : 분류별 하위 메뉴 + 맨 위에 최근 쓴 것과 '쓰임새로 찾기'
        juce::PopupMenu menu;
        if (replacing.isValid())
            if (auto old = te::findPluginForID (session_.edit(), replacing))
                menu.addSectionHeader (old->getName() + juce::String::fromUTF8 (" 바꾸기"));
        // 넣은 뒤: 바꾸는 중이면 옛 자리로 옮기고 옛 것은 뺀다
        const auto placed = [this, replacing] (te::Plugin* made)
        {
            if (made == nullptr || ! replacing.isValid())
                return;
            auto* t = session_.selectedTrack();
            auto old = te::findPluginForID (session_.edit(), replacing);
            if (t == nullptr || old == nullptr)
                return;
            const auto fx = session_.effectsOf (*t);
            const auto from = fx.indexOf (made), to = fx.indexOf (old.get());
            for (int i = from; i > to && i >= 0; --i)
                session_.movePlugin (*made, -1);
            session_.removePlugin (*old);
        };
        const auto addType = [this, placed, replacing] (const juce::String& type)
        {
            if (auto* t = session_.selectedTrack())
                session_.batch (replacing.isValid() ? "Replace effect" : "Add effect", [&]
                {
                    if (auto* made = session_.addEffect (*t, type))
                    {
                        settings::noteRecentEffect ("type:" + type);
                        placed (made);
                    }
                });
            rebuild();
        };
        const auto addBuiltIn = [this, placed, replacing] (const juce::String& id)
        {
            if (auto* t = session_.selectedTrack())
                if (auto* b = findBuiltIn (id))
                    session_.batch (replacing.isValid() ? "Replace effect" : "Add effect", [&]
                    {
                        if (auto* made = session_.addEffectPlugin (*t, describe (*b)))
                        {
                            settings::noteRecentEffect ("builtin:" + id);
                            placed (made);
                        }
                    });
            rebuild();
        };

        if (onBrowseEffects)
            menu.addItem (juce::String::fromUTF8 ("쓰임새·이름으로 찾기…"), [this] { onBrowseEffects(); });

        const auto recent = settings::recentEffects();
        if (! recent.isEmpty())
        {
            menu.addSectionHeader (juce::String::fromUTF8 ("최근"));
            for (const auto& key : recent)
            {
                const auto value = key.fromFirstOccurrenceOf (":", false, false);
                if (key.startsWith ("type:"))
                {
                    if (auto* e = findEffect (value))
                        menu.addItem (juce::String (e->name) + "  (" + e->source + ")", [addType, value] { addType (value); });
                }
                else if (auto* b = findBuiltIn (value))
                {
                    menu.addItem (b->name, [addBuiltIn, value] { addBuiltIn (value); });
                }
            }
            menu.addSeparator();
        }

        std::map<juce::String, juce::PopupMenu> byCategory;
        menu.addSectionHeader (juce::String::fromUTF8 ("Pulse 이펙트"));
        for (const auto* b : ourEffects())
            menu.addItem (b->name + juce::String::fromUTF8 (" · ") + b->description.upToFirstOccurrenceOf (juce::String::fromUTF8 (" · "), false, false), [addBuiltIn, id = b->id] { addBuiltIn (id); });
        menu.addSectionHeader (juce::String::fromUTF8 ("더 많은 이펙트"));
        juce::StringArray order;
        for (const auto& e : builtInEffects())
        {
            const auto cat = juce::String::fromUTF8 (e.category);
            order.addIfNotAlreadyThere (cat);
            byCategory[cat].addItem (juce::String (e.name), [addType, type = juce::String (e.type)] { addType (type); });
        }
        for (const auto& b : builtInPlugins())
        {
            if (b.isInstrument || b.ours())
                continue;
            const auto cat = b.category.isNotEmpty() ? b.category : juce::String::fromUTF8 ("기타");
            order.addIfNotAlreadyThere (cat);
            byCategory[cat].addItem (b.name, [addBuiltIn, id = b.id] { addBuiltIn (id); });
        }
        for (const auto& cat : order)
            menu.addSubMenu (cat, byCategory[cat]);

        ui::showMenu (menu, juce::PopupMenu::Options().withTargetComponent (&add_).withStandardItemHeight (40));
    }

    /** 세트: 쓰임새를 고르면 이펙트를 한 번에 바꾼다 */
    void showSets()
    {
        juce::PopupMenu menu;
        fillSetMenu (menu, [this] (const sets::Set& s) { applySet (s); });
        ui::showMenu (menu, juce::PopupMenu::Options().withTargetComponent (&sets_).withStandardItemHeight (44));
    }
    void applySet (const sets::Set& s)
    {
        auto* t = session_.selectedTrack();
        if (t == nullptr)
            return;
        closeDetail();
        const auto had = ! session_.effectsOf (*t).isEmpty();
        sets::apply (session_, *t, s);
        rebuild();
        if (session_.onRemoved) // '되돌리기' 가 붙은 알림
            session_.onRemoved (juce::String::fromUTF8 ("‘") + juce::String::fromUTF8 (s.name) + juce::String::fromUTF8 (had ? "’ 세트로 바꿨어요" : "’ 세트를 넣었어요"));
    }
    juce::TextButton& setsButton() { return sets_; }

    int numTiles() const { return tiles_.size(); }
    PluginTile* tile (int i) { return tiles_[i]; }
    PluginDetailView* detail() const { return detail_.get(); }

    /** 붙여 띄운 플러그인 자체 화면이 OpenGL로 그리는지 (보이든 안 보이든). */
    bool hasOpenGLEditor() { return detail_ != nullptr && detail_->editorUsesOpenGL(); }

    /** 그 화면이 지금 보이고 있는지 (덮인 것도 아니고). */
    bool showsOpenGLEditor()
    {
        if (! hasOpenGLEditor() || covered_)
            return false;
        for (juce::Component* c = detail_->nativeHolder(); c != nullptr; c = c->getParentComponent())
            if (! c->isVisible())
                return false;
        return true;
    }

    void setMaximized (bool m)
    {
        maximized_ = m;
        if (detail_ != nullptr)
            detail_->setMaximized (m);
    }

    /** 다른 창이 이 영역을 덮을 때 자체 화면을 숨긴다. */
    void setNativeEditorCovered (bool covered)
    {
        covered_ = covered;
        if (detail_ != nullptr)
            detail_->setBodyHidden (covered);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (theme::background);
        if (detail_ == nullptr && session_.selectedTrack() == nullptr)
        {
            g.setColour (theme::textDim);
            g.setFont (theme::font (15.0f));
            g.drawText (juce::String::fromUTF8 ("트랙을 고르면 악기와 이펙트가 여기 보여요."), getLocalBounds(), juce::Justification::centred);
        }
    }

    void resized() override
    {
        viewport_.setBounds (getLocalBounds().reduced (8, 8));
        layoutTiles();
        if (detail_ != nullptr)
            detail_->setBounds (getLocalBounds());
    }

    /** 플러그인 화면을 이 영역 안에 연다. native면 플러그인 자체 화면, 없거나 false면 파라미터 목록. */
    void openEditor (te::EditItemID trackId, te::EditItemID pluginId, bool native)
    {
        openView (trackId, pluginId, native ? PluginDetailView::View::native : PluginDetailView::View::params);
    }

    /** 이 트랙의 악기 화면을 연다. 이미 열려 있으면 false (부르는 쪽이 닫는다) */
    bool openInstrument (te::AudioTrack& t)
    {
        auto* inst = session_.instrumentOf (t);
        if (inst == nullptr || (detail_ != nullptr && detail_->pluginId() == inst->itemID))
            return false;
        openDefault (t.itemID, inst->itemID);
        return true;
    }

    /** 시험용: 타일의 이름 · 편집 단추를 누른 것과 같다 */
    void openDefaultForTest (te::EditItemID trackId, te::EditItemID pluginId) { openDefault (trackId, pluginId); }

    /** 악기면 '간단히', 이펙트면 파라미터로 연다 (타일 이름·편집 단추). */
    void openDefault (te::EditItemID trackId, te::EditItemID pluginId)
    {
        auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), trackId));
        auto* p = t != nullptr ? findPlugin (*t, pluginId) : nullptr;
        const auto instrument = p != nullptr && session_.instrumentOf (*t) == p;
        // Windows 플러그인(Serum 등)은 자기 화면이 곧 그 플러그인이다: 자체 화면으로 연다 (아직 뜨는 중이면 뜨는 대로 바꾼다)
        if (p != nullptr && isWindowsPlugin (*p))
        {
            openView (trackId, pluginId, hasNativeEditor (*p) ? PluginDetailView::View::native : PluginDetailView::View::params);
            if (detail_ != nullptr && ! hasNativeEditor (*p))
                detail_->switchToScreenWhenReady();
            return;
        }
        openView (trackId, pluginId, instrument ? PluginDetailView::View::quick : PluginDetailView::View::params);
    }

    /** Windows · PC 플러그인을 껐다 켠다. 그 플러그인의 화면이 열려 있으면 먼저 닫고, 다시 뜨면 보던 화면으로 돌아온다. */
    void restartBridged (te::Plugin& p)
    {
        const te::Plugin::Ptr keep (&p);
        const auto shown = detail_ != nullptr && detail_->pluginId() == p.itemID;
        const auto trackId = shown ? detail_->trackId() : te::EditItemID();
        const auto wasNative = shown && detail_->isNative();
        if (shown)
            detail_.reset(); // 자체 화면 · 파라미터 화면은 지워질 인스턴스를 가리킨다
        session_.restartBridged (p);
        if (shown)
        {
            openView (trackId, p.itemID, PluginDetailView::View::params);
            if (wasNative && detail_ != nullptr)
                detail_->switchToScreenWhenReady();
        }
    }

    static bool isWindowsPlugin (te::Plugin& p)
    {
        auto* ext = dynamic_cast<te::ExternalPlugin*> (&p);
        return ext != nullptr && ext->desc.pluginFormatName == bridge::formatName;
    }

    void openView (te::EditItemID trackId, te::EditItemID pluginId, PluginDetailView::View view)
    {
        const auto native = view == PluginDetailView::View::native;
        auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), trackId));
        auto* p = t != nullptr ? findPlugin (*t, pluginId) : nullptr;
        if (p == nullptr)
            return;

        if (native)
        {
            // PC 브리지 너머의 플러그인은 PC 쪽 창으로 띄운다. Wine 너머(이 기기)는 앱 안에 그림으로 (아래 자체 화면 길).
            if (auto* ext = dynamic_cast<te::ExternalPlugin*> (p))
                if (auto* bridged = dynamic_cast<bridge::BridgedInstance*> (ext->getAudioPluginInstance()))
                    if (! bridged->hasEditor() && bridged->showRemoteEditor())
                        return;
        }

        // 자체 화면은 하나만 만들 수 있는 플러그인이 있으므로 먼저 닫는다.
        closeDetail (false);

        EditorPtr editor;
        if (native && hasNativeEditor (*p))
        {
            if (onBeforeNativeEditor != nullptr)
                onBeforeNativeEditor();
            editor = createNativeEditor (*p);
        }

        detail_ = std::make_unique<PluginDetailView> (session_, *t, *p, std::move (editor), view);
        detail_->onBack = [this] { closeDetailAsync(); };
        detail_->onToggleMaximize = [this] { if (onToggleMaximize) onToggleMaximize(); };
        detail_->onSwitchView = [this, trackId, pluginId] (PluginDetailView::View v)
        {
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<PluginsArea> (this), trackId, pluginId, v]
                                             { if (safe) safe->openView (trackId, pluginId, v); });
        };
        detail_->setMaximized (maximized_);
        if (auto* holder = detail_->nativeHolder())
            if (const auto last = lastViews_.find (pluginId); last != lastViews_.end())
                holder->restore (last->second);
        addAndMakeVisible (*detail_);
        detail_->setBounds (getLocalBounds());
        detail_->setBodyHidden (covered_);
        viewport_.setVisible (false);

        if (onDetailChanged != nullptr)
            onDetailChanged (true);
    }

    void closeDetail (bool notify = true)
    {
        if (detail_ == nullptr)
            return;

        if (auto* holder = detail_->nativeHolder())
            lastViews_[detail_->pluginId()] = holder->view();
        detail_.reset();
        viewport_.setVisible (true);
        rebuildIfNeeded();
        repaint();

        if (notify && onDetailChanged != nullptr)
            onDetailChanged (false);
    }

private:
    void closeDetailAsync()
    {
        // 단추 콜백 안에서 그 단추를 가진 화면을 지우지 않도록 한 박자 늦춘다
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<PluginsArea> (this)] { if (safe) safe->closeDetail(); });
    }

    void layoutTiles()
    {
        const auto h = juce::jmax (PluginTile::lowest, viewport_.getHeight() - viewport_.getScrollBarThickness());
        const auto w = tileWidth (h);
        int x = 0;
        for (auto* t : tiles_)
        {
            t->setBounds (x, 0, w, h);
            x += w + 6;
        }
        // 알약 단추 (예전 큰 동그라미는 자리만 차지했다)
        add_.setBounds (x + 4, 8, 112, theme::density::pick (48, 40));
        sets_.setBounds (add_.getBounds().translated (0, add_.getHeight() + 8));
        if (sets_.getBottom() > h) // 낮은 화면: 옆에
            sets_.setBounds (add_.getBounds().translated (add_.getWidth() + 8, 0));
        content_.setSize (juce::jmax (viewport_.getWidth(), sets_.getRight() + 8), h);
    }

    static int tileWidth (int height) { return juce::jlimit (190, 250, height); }

    void selectionChanged() override { rebuildIfNeeded(); }
    void editReplaced() override
    {
        closeDetail();
        lastViews_.clear();
        dropTiles(); // 옛 프로젝트의 플러그인을 가리키는 손잡이를 남기지 않는다
        rebuildIfNeeded();
    }
    void visibilityChanged() override { rebuildIfNeeded(); }
    void dropTiles()
    {
        tiles_.clear();
        shownIds_.clear();
    }

    void timerCallback() override
    {
        // 열린 화면의 플러그인이 지워졌거나(되돌리기 등) 다른 트랙을 골랐으면 목록으로 돌아간다
        if (detail_ != nullptr)
        {
            auto* sel = session_.selectedTrack();
            if (! detail_->pluginStillExists() || sel == nullptr || sel->itemID != detail_->trackId())
                closeDetail();
        }
        rebuildIfNeeded();
    }

    juce::Array<te::EditItemID> currentIds() const
    {
        juce::Array<te::EditItemID> ids;
        if (auto* t = session_.selectedTrack())
        {
            ids.add (t->itemID);
            if (auto* inst = session_.instrumentOf (*t))
                ids.add (inst->itemID);
            for (auto* p : session_.effectsOf (*t))
                ids.add (p->itemID);
        }
        return ids;
    }

    void rebuildIfNeeded()
    {
        if (detail_ != nullptr)
        {
            auto* sel = session_.selectedTrack();
            if (sel == nullptr || sel->itemID != detail_->trackId())
                closeDetail();
        }

        if (currentIds() == shownIds_)
            return;
        // 안 보이는 동안에는 만들지 않는다 (전에는 트랙을 고를 때마다 숨은 패널이 손잡이를 모두 새로 만들었다). 보이게 되면 만든다
        if (ui::isVisibleInTree (*this))
            rebuild();
        else
            dropTiles();
    }

    void rebuild()
    {
    PD_PERF ("plugins.rebuild");
        tiles_.clear();
        shownIds_ = currentIds();

        if (auto* t = session_.selectedTrack())
        {
            const auto addTile = [&] (te::Plugin& p, bool instrument)
            {
                auto* tile = tiles_.add (new PluginTile (session_, *t, p, instrument));
                tile->onChanged = [this] { juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<PluginsArea> (this)]
                                                                            { if (safe) safe->rebuild(); }); };
                tile->onOpenEditor = [this, trackId = t->itemID] (te::EditItemID id) { openDefault (trackId, id); };
                tile->onOpenNativeEditor = [this, trackId = t->itemID] (te::EditItemID id) { openEditor (trackId, id, true); };
                tile->onReplace = [this, instrument] (te::EditItemID id)
                {
                    if (instrument)
                    {
                        if (onPickInstrument)
                            onPickInstrument();
                    }
                    else
                        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<PluginsArea> (this), id] { if (safe) safe->showAddMenu (id); });
                };
                content_.addAndMakeVisible (tile);
            };

            if (auto* inst = session_.instrumentOf (*t))
                addTile (*inst, true);
            for (auto* p : session_.effectsOf (*t))
                addTile (*p, false);
        }

        add_.setVisible (session_.selectedTrack() != nullptr);
        sets_.setVisible (add_.isVisible());
        layoutTiles();
        repaint();
    }

    Session& session_;
    juce::Viewport viewport_;
    juce::Component content_;
    juce::OwnedArray<PluginTile> tiles_;
    juce::TextButton add_ { juce::String::fromUTF8 ("+ 이펙트") }, sets_ { juce::String::fromUTF8 ("세트") };
    juce::Array<te::EditItemID> shownIds_;
    std::unique_ptr<PluginDetailView> detail_;
    std::map<te::EditItemID, EmbeddedEditorHolder::View> lastViews_; // 플러그인마다 마지막으로 키워 보던 자리
    bool maximized_ = false, covered_ = false;
};

} // namespace pd
