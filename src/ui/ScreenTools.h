#pragma once
#include "EditorHolder.h"

namespace pd
{

/** 플러그인 화면 옆의 도구 줄. 영상 편집 프로그램처럼 화면을 만지는 것과 옮기는 것을 따로 고른다.
    조작 = 손가락이 플러그인으로, 옮기기 = 화면만 움직인다. 아래는 키우기 · 줄이기.
    플러그인 화면(따로 그리는 Surface) 위에는 그릴 수 없어서 옆에 자리를 둔다. */
class ScreenTools : public juce::Component
{
public:
    static constexpr int width = 56;

    explicit ScreenTools (EmbeddedEditorHolder& holder, Session& session) : holder_ (holder), session_ (session)
    {
        play_.onClick = [this] { session_.togglePlay(); refresh(); };
        using Tool = EmbeddedEditorHolder::Tool;
        operate_.onClick = [this] { holder_.setTool (Tool::operate); };
        move_.onClick = [this] { holder_.setTool (Tool::move); };
        closer_.onClick = [this] { holder_.zoomStep (1); };
        further_.onClick = [this] { holder_.zoomStep (-1); };
        addChildComponent (play_);
        for (auto* b : buttons())
            addAndMakeVisible (b);
        holder_.onViewChanged = [this] { refresh(); };
        refresh();
    }

    ~ScreenTools() override { holder_.onViewChanged = nullptr; }

    /** 가끔 부른다: Windows 플러그인 화면은 두 손가락으로도 배율이 바뀐다. */
    void refresh()
    {
        const auto zoom = holder_.view().zoom;
        operate_.setToggleState (holder_.tool() == EmbeddedEditorHolder::Tool::operate, juce::dontSendNotification);
        move_.setToggleState (holder_.tool() == EmbeddedEditorHolder::Tool::move, juce::dontSendNotification);
        closer_.setEnabled (zoom < holder_.maxZoom() - 0.01f);
        further_.setEnabled (zoom > 1.01f);
        play_.setKind (session_.isPlaying() ? icons::Kind::stop : icons::Kind::play, session_.isPlaying() ? "정지" : "재생");
    }

    /** 위 막대가 없는 전체 화면에서는 재생 단추도 여기에: 들으면서 소리를 만진다. */
    void setPlayShown (bool shown)
    {
        play_.setVisible (shown);
        resized();
    }

    juce::Button& operateButton() { return operate_; }
    juce::Button& moveButton() { return move_; }
    juce::Button& closerButton() { return closer_; }
    juce::Button& furtherButton() { return further_; }
    juce::Button& playButton() { return play_; }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (theme::surface);
        g.setColour (theme::separator);
        g.fillRect (0, 0, 1, getHeight());
    }

    void resized() override
    {
        // 묶음 사이를 띄운다. 휴대폰처럼 낮으면 틈을 줄이고, 더 낮으면 이름을 뺀다 (Item 이 스스로)
        const auto playing = play_.isVisible() ? 1 : 0;
        const auto gap = getHeight() >= 280 + 60 * playing ? 16 : 2;
        const auto h = juce::jmin (60, (getHeight() - gap * (1 + playing) - 4) / (4 + playing));
        auto r = getLocalBounds().reduced (2, 2);
        if (playing > 0)
        {
            play_.setBounds (r.removeFromTop (h));
            r.removeFromTop (gap);
        }
        for (auto* b : buttons())
        {
            b->setBounds (r.removeFromTop (h));
            if (b == &move_)
                r.removeFromTop (gap);
        }
    }

private:
    /** M3 내비게이션 레일의 한 칸: 아이콘 뒤에 알약, 아래에 이름. */
    struct Item : public juce::Button
    {
        Item (icons::Kind k, const char* name, const char* tip) : juce::Button (juce::String::fromUTF8 (name)), kind (k)
        {
            setTooltip (juce::String::fromUTF8 (tip));
            setTitle (getName());
            setWantsKeyboardFocus (false); // 플러그인 안에 띄운 메뉴가 닫히지 않게
            setMouseClickGrabsKeyboardFocus (false);
        }

        void paintButton (juce::Graphics& g, bool highlighted, bool down) override
        {
            auto r = getLocalBounds().toFloat();
            const auto named = getHeight() >= 46;
            const auto on = getToggleState();
            const auto pill = (named ? r.removeFromTop (32.0f) : r).withSizeKeepingCentre (juce::jmin (48.0f, r.getWidth()), 30.0f);
            const auto ink = on ? theme::onSecondaryContainer : theme::text;
            if (on || down || highlighted)
            {
                g.setColour (on ? theme::secondaryContainer : ink.withAlpha (down ? 0.10f : 0.08f));
                g.fillRoundedRectangle (pill, 15.0f);
            }
            const auto alpha = isEnabled() ? 1.0f : 0.38f;
            icons::draw (g, kind, pill.withSizeKeepingCentre (24.0f, 24.0f), ink.withMultipliedAlpha (alpha));
            if (! named)
                return;
            g.setColour ((on ? theme::text : theme::textDim).withMultipliedAlpha (alpha));
            g.setFont (theme::font (theme::type::caption, on));
            g.drawText (getName(), r.removeFromTop (14.0f), juce::Justification::centred, false);
        }

        void setKind (icons::Kind k, const char* name)
        {
            if (k == kind)
                return;
            kind = k;
            setName (juce::String::fromUTF8 (name));
            setTitle (getName());
            repaint();
        }

        icons::Kind kind;
    };

    std::array<Item*, 4> buttons() { return { &operate_, &move_, &closer_, &further_ }; }

    EmbeddedEditorHolder& holder_;
    Session& session_;
    Item play_ { icons::Kind::play, "재생", "곡을 들으면서 만져요" },
         operate_ { icons::Kind::pointer, "조작", "손가락으로 플러그인의 노브와 단추를 만져요" },
         move_ { icons::Kind::hand, "옮기기", "손가락으로 화면만 움직여요. 두 손가락으로 벌리면 커져요" },
         closer_ { icons::Kind::zoomIn, "크게", "화면을 키워요" },
         further_ { icons::Kind::zoomOut, "작게", "화면을 줄여요. 끝까지 줄이면 한눈에 보여요" };
};

} // namespace pd
