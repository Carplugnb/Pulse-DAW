#pragma once
#include "../engine/PerfLog.h"

#include "Haptics.h"

#include "../engine/Session.h"
#include "../input/Actions.h"
#include "Icons.h"
#include "Theme.h"

namespace pd
{

/** 엄지 막대: 왼손으로 기기를 쥔 채 엄지로 누르는 퀵 버튼 줄. 오른손은 화면을 자유롭게 편집한다.
    - 재생·녹음 (스페이스바 대신, 누르는 순간 반응)
    - ◀ ▶ 재생 위치를 한 마디씩 (누르고 있으면 계속), 자석 = 박에 맞추기 켜고 끄기
    - Select·Copy 보조 버튼: 톡 = 켜고 끄기, 누른 채 오른손으로 편집 = 그동안만 (Logic의 modifier)
    버튼 무리는 쥔 손 엄지가 닿는 높이(가운데보다 조금 아래)에 모은다. */
class ThumbBar : public juce::Component, private juce::Timer
{
public:
    ThumbBar (Session& s, ActionTarget& target) : session_ (s), target_ (target)
    {
        for (auto* b : all())
            addAndMakeVisible (*b);

        play_.setTriggeredOnMouseDown (true);
        record_.setTriggeredOnMouseDown (true);
        play_.onClick = [this] { haptics::click(); target_.perform (Action::togglePlay); refresh(); };
        record_.onClick = [this]
        {
            if (expressionMode_)
                return; // 표현 덧입히기: 누르고 있는 동안만 (아래 mouseDown · mouseUp)
            haptics::click();
            target_.perform (Action::toggleRecord);
            refresh();
        };
        record_.addMouseListener (this, false);
        expr_.setClickingTogglesState (true);
        expr_.setTooltip (juce::String::fromUTF8 ("표현 덧입히기: 녹음 단추를 누르고 있는 동안 오른쪽 슬라이더로 CC 를 다시 써요"));
        expr_.setOnColours (theme::red, theme::onRed);
        expr_.onClick = [this]
        {
            haptics::tick();
            setExpressionMode (expr_.getToggleState());
            if (onExpressionMode)
                onExpressionMode (expressionMode_);
        };
        undo_.onClick = [this] { haptics::tick(); target_.perform (Action::undo); };

        for (auto* b : { &back_, &forward_ })
        {
            b->setRepeatSpeed (350, 120); // 누르고 있으면 계속 넘긴다
            b->onClick = [this, b] { haptics::tick(); step (b == &forward_ ? 1 : -1); };
        }

        // 맨 위 꺾쇠: 막대를 가장자리 띠로 접는다
        addAndMakeVisible (fold_);
        fold_.setTooltip (juce::String::fromUTF8 ("엄지 막대 접기"));
        fold_.onClick = [this] { if (onFold) onFold(); };

        magnet_.setClickingTogglesState (true);
        magnet_.setToggleState (true, juce::dontSendNotification);
        magnet_.onClick = [this] { haptics::tick(); if (onMagnet) onMagnet (magnet_.getToggleState()); };

        record_.setIconColour (theme::red);
        record_.setOnColours (theme::red, theme::onRed);
        for (auto* m : { &select_, &copy_ })
            m->setOnColours (theme::blue, theme::onBlue); // Logic: 보조 버튼은 켜지면 파랑
        select_.onState = [this] (bool on) { haptics::tick(); if (onSelectModifier) onSelectModifier (on); };
        copy_.onState = [this] (bool on) { haptics::tick(); if (onCopyModifier) onCopyModifier (on); };

        play_.setTooltip (juce::String::fromUTF8 ("재생 / 정지 (스페이스)"));
        record_.setTooltip (juce::String::fromUTF8 ("녹음 (R)"));
        back_.setTooltip (juce::String::fromUTF8 ("앞 마디로 (누르고 있으면 계속)"));
        forward_.setTooltip (juce::String::fromUTF8 ("다음 마디로 (누르고 있으면 계속)"));
        magnet_.setTooltip (juce::String::fromUTF8 ("박에 맞추기 (스냅) 켜고 끄기"));
        select_.setTooltip (juce::String::fromUTF8 ("Select: 누른 채 다른 손으로 여러 개 고르기, 톡 = 고정"));
        copy_.setTooltip (juce::String::fromUTF8 ("Copy: 누른 채 끌면 복사, 톡 = 고정"));
        undo_.setTooltip (juce::String::fromUTF8 ("실행 취소"));
        startTimerHz (10);
        refresh();
    }

    /** 자석(스냅) 켜고 끄기. */
    std::function<void (bool)> onMagnet;
    /** 보조 버튼 상태가 바뀔 때 (Select, Copy). */
    std::function<void (bool)> onSelectModifier, onCopyModifier;
    /** 보조 버튼을 누르고 있는 동안 편집이 있었는지 알기 위한 편집 횟수. */
    std::function<int()> editCounter;
    /** 다른 곳(편집 막대)의 보조 버튼 상태를 보여 주기 위해. */
    std::function<bool()> selectModifierOn, copyModifierOn;

    void setOnRight (bool r)
    {
        onRight_ = r;
        fold_.setIcon (r ? icons::Kind::chevronRight : icons::Kind::chevronLeft);
        repaint();
    }
    /** 표현 덧입히기 모드를 켜고 끌 때 · 그 모드에서 녹음 단추를 누르고(true) 뗄 때(false). */
    std::function<void (bool)> onExpressionMode, onExpressionHold;
    void setExpressionMode (bool on)
    {
        expressionMode_ = on;
        expr_.setToggleState (on, juce::dontSendNotification);
        record_.setTooltip (on ? juce::String::fromUTF8 ("누르고 있는 동안 재생하며 표현을 덧입혀요") : juce::String::fromUTF8 ("녹음 (R)"));
        refresh();
    }
    bool expressionMode() const { return expressionMode_; }
    juce::Button& expressionButton() { return expr_; }

    /** 접기 꺾쇠를 눌렀을 때. */
    std::function<void()> onFold;
    IconButton& foldButton() { return fold_; }
    void setMagnet (bool on) { magnet_.setToggleState (on, juce::dontSendNotification); }
    bool magnetOn() const { return magnet_.getToggleState(); }

    static int widthFor (int screenHeight) { return screenHeight < 520 ? 64 : theme::density::pick (80, 60); }

    juce::Button& playButton() { return play_; }
    juce::Button& recordButton() { return record_; }
    juce::Button& backButton() { return back_; }
    juce::Button& forwardButton() { return forward_; }
    juce::Button& magnetButton() { return magnet_; }
    juce::Button& selectButton() { return select_; }
    juce::Button& copyButton() { return copy_; }

    void paint (juce::Graphics& g) override
    {
        PD_PERF ("thumb.paint");
        g.fillAll (theme::surface);
        g.setColour (theme::separator);
        g.fillRect (onRight_ ? 0 : getWidth() - 1, 0, 1, getHeight());

        // 무리 사이 얇은 구분선 (보조 · 이동 · 재생)
        g.setColour (theme::outlineVariant.withAlpha (0.6f));
        for (auto y : dividers_)
            g.fillRect (theme::space::m, y, getWidth() - theme::space::m * 2, 1);
    }

    void resized() override
    {
        const auto w = getWidth();
        auto big = w - theme::space::m;
        auto mid = w - theme::space::xl;
        const auto small = juce::jmin (theme::size::touch + theme::space::xs, w - theme::space::l);
        const auto gap = theme::space::s;
        const auto groupGap = theme::space::m;
        // 맨 위: 접기 꺾쇠 (작게, 가운데 무리와 떨어뜨려 잘못 누르지 않게)
        const auto foldSize = juce::jmin (theme::size::control, w - theme::space::s);
        fold_.setBounds ((w - foldSize) / 2, theme::space::s, foldSize, foldSize);
        const auto top = theme::space::s * 2 + foldSize;
        const auto available = getHeight() - top - theme::space::s;

        // 위에서 아래로: [Select, Copy] [자석, ◀, ▶, 실행 취소] [녹음, 재생]
        // 낮은 화면에서는 덜 쓰는 것부터 뺀다: 실행 취소 → 자석 → Copy → ◀ ▶ → Select
        juce::Array<juce::Component*> mods { &expr_, &copy_, &select_ }; // Select 가 녹음 바로 위 (가장 자주 누른 채로 쓴다)
        juce::Array<juce::Component*> moves { &magnet_, &back_, &forward_, &undo_ };
        for (auto* c : all())
            if (c != &play_ && c != &record_)
                c->setVisible (true); // 아래에서 자리에 맞춰 덜 쓰는 것부터 다시 뺀다
        if (big + mid + 2 * gap > available)
        {
            const auto k = (float) juce::jmax (0, available - 2 * gap) / (float) (big + mid);
            big = (int) ((float) big * k);
            mid = (int) ((float) mid * k);
        }

        // 왼손으로 쥐었을 때 엄지가 닿는 곳: 재생을 높이의 절반 바로 위(48%)에 고정한다. 바로 위에 녹음.
        // 다른 무리는 위에 자리가 있으면 위에, 모자라면 재생 아래로 (아래로 쌓아 내려가지 않게 - Y700 에서 재생이 85% 까지 내려갔었다)
        // 위에서 아래로: [◀ ▶ 자석 실행 취소] [Select Copy 표현] [녹음] [재생] (넘치면 [재생] 아래에 [Select …] [◀ …])
        dividers_.clear();
        const auto playY = juce::jlimit (top + mid + 2 * gap, juce::jmax (top + mid + 2 * gap, getHeight() - big - theme::space::s),
                                         (int) ((float) getHeight() * 0.48f) - big / 2);
        const auto recordY = playY - 2 * gap - mid;
        const auto aboveSpace = recordY - top;
        const auto belowStart = playY + big + gap + groupGap;
        const auto belowSpace = getHeight() - theme::space::s - belowStart;

        // 단추 줄 (위에서 아래 차례): 옮기기 무리 다음 편집 무리. 위 칸에 녹음 가까운 것부터 넣고, 넘치는 앞쪽은 재생 아래로
        struct Item { juce::Component* c; int group; };
        std::vector<Item> items;
        const auto collect = [&]
        {
            items.clear();
            for (auto* c : moves) items.push_back ({ c, 0 });
            for (auto* c : mods) items.push_back ({ c, 1 });
        };
        const auto span = [&] (size_t from, size_t to) // 단추들이 차지하는 높이 (사이 간격 포함)
        {
            int h = 0;
            for (auto i = from; i < to; ++i)
                h += small + (i > from ? (items[i].group != items[i - 1].group ? gap + groupGap : gap) : 0);
            return h;
        };
        size_t split = 0; // [0, split) 은 아래, [split, n) 은 위
        const auto arrange = [&]
        {
            collect();
            split = items.size();
            while (split > 0 && span (split - 1, items.size()) + gap + groupGap <= aboveSpace)
                --split;
            return span (0, split) <= belowSpace;
        };
        // 다 안 들어가면 덜 쓰는 것부터 뺀다 (◀ ▶ 는 같이)
        const std::vector<std::vector<juce::Component*>> dropOrder { { &undo_ }, { &magnet_ }, { &copy_ }, { &back_, &forward_ }, { &expr_ }, { &select_ } };
        for (const auto& drop : dropOrder)
        {
            if (arrange())
                break;
            for (auto* c : drop)
            {
                mods.removeAllInstancesOf (c);
                moves.removeAllInstancesOf (c);
                c->setVisible (false);
            }
        }
        arrange();

        const auto placeRun = [&] (size_t from, size_t to, int y)
        {
            for (auto i = from; i < to; ++i)
            {
                if (i > from && items[i].group != items[i - 1].group)
                {
                    dividers_.add (y - gap + (gap + groupGap) / 2);
                    y += groupGap;
                }
                items[i].c->setBounds ((w - small) / 2, y, small, small);
                y += small + gap;
            }
        };
        if (split < items.size())
        {
            placeRun (split, items.size(), recordY - groupGap - gap - span (split, items.size()));
            dividers_.add (recordY - groupGap / 2 - gap / 2);
        }
        record_.setBounds ((w - mid) / 2, recordY, mid, mid);
        play_.setBounds ((w - big) / 2, playY, big, big);
        if (split > 0)
        {
            dividers_.add (playY + big + gap / 2 + groupGap / 2);
            placeRun (0, split, belowStart);
        }
    }

private:
    /** 톡 = 켜고 끄기, 누른 채 편집 = 그동안만 켜짐. */
    class ThumbModifier : public IconButton
    {
    public:
        ThumbModifier (const juce::String& name, icons::Kind kind, ThumbBar& owner) : IconButton (name, kind), owner_ (owner) {}
        std::function<void (bool)> onState;

        void mouseDown (const juce::MouseEvent&) override
        {
            wasOn_ = getToggleState();
            editsAtPress_ = owner_.editCounter ? owner_.editCounter() : 0;
            set (true);
        }

        void mouseUp (const juce::MouseEvent&) override
        {
            const auto edited = owner_.editCounter && owner_.editCounter() != editsAtPress_;
            set (edited ? wasOn_ : ! wasOn_);
        }

        void set (bool on)
        {
            if (getToggleState() != on)
            {
                setToggleState (on, juce::dontSendNotification);
                if (onState)
                    onState (on);
            }
            repaint();
        }

    private:
        ThumbBar& owner_;
        bool wasOn_ = false;
        int editsAtPress_ = 0;
    };

    /** 원형 큰 버튼 (재생·녹음). */
    struct BigButton : public IconButton
    {
        using IconButton::IconButton;
        void paintButton (juce::Graphics& g, bool, bool down) override
        {
            const auto on = getToggleState();
            auto circle = getLocalBounds().toFloat().reduced (1.0f);
            // M3 FAB: 둥근 사각형 (모서리 = 폭의 30%), 켜지면 원으로 바뀐다 (Expressive 모양 바꿈).
            // 재생은 primary container, 녹음은 surface 위 빨간 점.
            const auto isPlay = kind() == icons::Kind::play || kind() == icons::Kind::pause;
            auto fill = on ? onFill() : (isPlay ? theme::primaryContainer : theme::surfaceHighest);
            if (on && isPlay)
                fill = theme::primary;
            fill = theme::stateLayer (fill, theme::text, false, down);
            const auto box = down ? circle.reduced (1.5f) : circle;
            g.setColour (fill);
            g.fillRoundedRectangle (box, on ? box.getWidth() * 0.5f : box.getWidth() * 0.3f);
            const auto size = circle.getWidth() * 0.4f;
            const auto area = circle.withSizeKeepingCentre (size, size);
            auto path = icons::make (kind());
            path.applyTransform (juce::AffineTransform::scale (size, size).translated (area.getX(), area.getY()));
            g.setColour (on ? (isPlay ? theme::onPrimary : onIcon()) : (isPlay ? theme::onPrimaryContainer : offIcon()));
            g.fillPath (path);
        }
    };

    juce::Array<juce::Component*> all()
    {
        return { &select_, &copy_, &expr_, &magnet_, &back_, &forward_, &undo_, &record_, &play_ };
    }

    void step (int direction)
    {
        // 자석이 켜져 있으면 마디 경계로, 꺼져 있으면 한 박씩
        const auto pos = session_.positionBeats();
        double target;
        if (magnet_.getToggleState())
        {
            // 다음·앞 마디 선으로 (박자 변화를 따라)
            const auto bars = session_.barMap();
            target = direction > 0 ? bars.barStart (bars.barAt (pos + 1.0e-6) + 1) : bars.barStart (bars.barAt (pos - 1.0e-6));
            if (direction < 0 && pos - bars.floorToBar (pos) < 1.0e-6)
                target = bars.barStart (bars.barAt (pos + 1.0e-6) - 1);
        }
        else
            target = pos + direction;
        session_.seek (juce::jmax (0.0, target));
    }

    void timerCallback() override { refresh(); }

    // 표현 덧입히기 모드의 녹음 단추: 누르는 동안만
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.eventComponent == &record_ && expressionMode_ && ! holding_)
        {
            holding_ = true;
            haptics::click();
            if (onExpressionHold)
                onExpressionHold (true);
            refresh();
        }
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.eventComponent == &record_ && holding_)
        {
            holding_ = false;
            haptics::tick();
            if (onExpressionHold)
                onExpressionHold (false);
            refresh();
        }
    }

    void refresh()
    {
        const auto playing = session_.isPlaying();
        play_.setIcon (playing ? icons::Kind::pause : icons::Kind::play);
        play_.setToggleState (playing, juce::dontSendNotification);
        record_.setToggleState (expressionMode_ ? session_.isWritingExpression()
                                                : session_.isRecording() || session_.isPreparingRecording(), juce::dontSendNotification);
        // 편집 막대에서 바꾼 보조 버튼 상태도 보여 준다 (누르고 있는 동안은 손대지 않음)
        if (! select_.isMouseButtonDown() && selectModifierOn)
            select_.setToggleState (selectModifierOn(), juce::dontSendNotification);
        if (! copy_.isMouseButtonDown() && copyModifierOn)
            copy_.setToggleState (copyModifierOn(), juce::dontSendNotification);
    }

    Session& session_;
    ActionTarget& target_;
    BigButton play_ { "Play", icons::Kind::play }, record_ { "Record", icons::Kind::record };
    IconButton fold_ { "Fold thumb bar", icons::Kind::chevronLeft };
    IconButton back_ { "Back", icons::Kind::left }, forward_ { "Forward", icons::Kind::right },
               magnet_ { "Snap", icons::Kind::magnet }, undo_ { "Undo", icons::Kind::undo };
    ThumbModifier select_ { "Select", icons::Kind::selectMod, *this }, copy_ { "Copy", icons::Kind::copyMod, *this };
    IconButton expr_ { "Expression", icons::Kind::automationTool };
    bool expressionMode_ = false, holding_ = false;
    juce::Array<int> dividers_;
    bool onRight_ = false;
};

} // namespace pd
