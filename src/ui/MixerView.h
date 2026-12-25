#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "../engine/Session.h"
#include "Theme.h"
#include "Icons.h"

namespace pd
{

/** 세로 레벨 미터. dB 값을 받아 그린다 (피크는 천천히 떨어진다). */
class LevelMeter : public juce::Component
{
public:
    /** 가로 미터 (폰 세로의 가로 채널 줄에서): 왼쪽에서 오른쪽으로 찬다. */
    void setHorizontal (bool h) { if (horizontal_ != h) { horizontal_ = h; repaint(); } }

    void setLevel (float db)
    {
        const auto decayed = shown_ - 1.2f; // 프레임당 dB 감소
        const auto before = shown_;
        shown_ = juce::jmax (db, decayed, -60.0f);

        // 보이는 막대 높이가 바뀔 때만 다시 그린다 (조용할 땐 그리지 않는다)
        const auto px = [this] (float v) { return juce::roundToInt (juce::jlimit (0.0f, 1.0f, (v + 60.0f) / 66.0f) * (float) (horizontal_ ? getWidth() : getHeight())); };
        if (px (before) != px (shown_) || (before > -0.1f) != (shown_ > -0.1f))
            repaint();
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (theme::meterBack);
        g.fillRoundedRectangle (r, 2.0f);

        const auto norm = juce::jlimit (0.0f, 1.0f, (shown_ + 60.0f) / 66.0f);
        if (horizontal_)
        {
            g.setGradientFill (juce::ColourGradient (theme::meterLow, r.getX(), r.getY(), theme::meterHigh, r.getRight() - r.getWidth() * 0.1f, r.getY(), false));
            g.fillRoundedRectangle (r.withWidth (r.getWidth() * norm), 2.0f);
            if (shown_ > -0.1f)
            {
                g.setColour (theme::red);
                g.fillRect (r.withLeft (r.getRight() - 4.0f));
            }
            return;
        }
        auto bar = r.withTop (r.getBottom() - r.getHeight() * norm);
        g.setGradientFill (juce::ColourGradient (theme::meterHigh, r.getX(), r.getY() + r.getHeight() * 0.1f,
                                                 theme::meterLow, r.getX(), r.getBottom(), false));
        g.fillRoundedRectangle (bar, 2.0f);

        if (shown_ > -0.1f)
        {
            g.setColour (theme::red);
            g.fillRect (r.withHeight (4.0f));
        }
    }

private:
    float shown_ = -60.0f;
    bool horizontal_ = false;
};

/** 채널의 EQ 곡선을 작게 보여 준다 (Pulse EQ 가 있으면). 톡 = 그 화면 (없으면 넣고 연다), 길게 = 이 채널의 이펙트들 */
class EqTile : public juce::Component, private juce::Timer
{
public:
    EqTile() { setTitle ("EQ"); }
    std::function<void()> onTap, onHold;
    /** 트랙의 EQ 를 읽는다. 달라졌을 때만 다시 그린다 */
    void refresh (te::AudioTrack*);
    bool hasCurve() const { return has_; }

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    void timerCallback() override;
    static constexpr int points = 28;
    std::array<float, points> curve_ {};
    std::vector<float> seen_;
    bool has_ = false, on_ = false, held_ = false;
    int others_ = 0;
};

/** 채널의 페이더. 양옆을 비워 두고 (setGutters) 그 자리에 단추와 미터를 놓을 수 있다: 값은 폭을 다 써서 아래에 적는다. */
class ChannelFader final : public juce::Slider
{
public:
    void setGutters (int left, int right)
    {
        if (left == left_ && right == right_)
            return;
        left_ = left;
        right_ = right;
        getProperties().set ("gutterLeft", left);
        getProperties().set ("gutterRight", right);
        resized();
    }
    bool hitTest (int x, int y) override { return x >= left_ || y >= getHeight() - getTextBoxHeight(); }
    /** 손잡이가 손가락을 따라간다 (끄는 길이 = 움직이는 길이). 아주 짧은 페이더에서는 더 천천히: 조금만 끌어도 크게 바뀌지 않게 */
    void resized() override
    {
        juce::Slider::resized();
        const auto t = travel();
        setMouseDragSensitivity (juce::jlimit (140, 600, isVertical() ? t.getHeight() : t.getWidth()));
    }
    /** 손잡이가 다니는 자리 (이 컴포넌트 기준) */
    juce::Rectangle<int> travel() { return getLookAndFeel().getSliderLayout (*this).sliderBounds; }

private:
    int left_ = 0, right_ = 0;
};

/** 채널 스트립 하나. track이 없으면 마스터. */
class ChannelStrip : public juce::Component, private juce::Timer
{
public:
    /** 이보다 낮으면 (폰 가로) 팬 · M · S 를 페이더 왼쪽에 쌓는다: 위에서부터 한 줄씩 놓으면 페이더가 움직일 자리가 8px 밖에 남지 않는다 */
    static constexpr int lowBelow = 240;
    static int lowWidth (bool narrow) { return narrow ? 96 : 116; }
    bool isLow() const { return ! horizontal_ && getHeight() < lowBelow; }
    ChannelStrip (Session&, te::AudioTrack* track);
    /** 이름 칸을 길게 누르거나 오른쪽 클릭: 트랙 메뉴 (이름·색·악기·복제·삭제…, 트랙 화면 헤더와 같은 메뉴). */
    std::function<void (te::AudioTrack&, juce::Component& target)> onTrackMenu;
    juce::Rectangle<int> nameArea() const { return nameArea_; }
    /** 마스터 스트립의 "마스터링" 단추 (마스터링 도우미). */
    std::function<void()> onMastering;
    juce::TextButton& masteringButton() { return mastering_; }
    /** 이 채널의 이펙트 하나를 연다 (없으면 넣고). id = 내장 이펙트의 id */
    std::function<void (te::AudioTrack&, const juce::String& id)> onOpenEffect;
    /** 이 채널의 이펙트 목록을 이 자리에 띄운다 */
    std::function<void (te::AudioTrack&, juce::Component& target)> onEffectMenu;
    EqTile& eqTile() { return eq_; }
    /** 컴프가 지금 줄이는 양 (dB, 0 이하) */
    float reductionDb() const { return reduced_; }

    te::AudioTrack* track() const;
    juce::TextButton& muteButton() { return mute_; }
    /** 이 스트립의 음량·팬 파라미터 (마스터면 마스터의 것). */
    te::AutomatableParameter* volumeParam() const;
    te::AutomatableParameter* panParam() const;
    bool isMaster() const { return master_; }
    void refresh();
    /** known: 이미 찾아 둔 이 채널의 트랙 (없거나 다르면 ID 로 찾는다). */
    void updateMeter (te::AudioTrack* known = nullptr);

    ChannelFader& fader() { return fader_; }
    juce::Slider& panKnob() { return pan_; }
    /** 센드 슬라이더 (0 = 리버브, 1 = 딜레이). 버스·마스터 스트립에는 없다. */
    juce::Slider& sendSlider (int bus) { return sends_[bus]; }
    bool hasSends() const { return hasSends_; }
    /** 가로 줄 모양 (폰 세로): 이름 · M S · 팬 · 가로 페이더 · 가로 미터. */
    void setHorizontal (bool);
    bool isHorizontal() const { return horizontal_; }
    static int rowHeight() { return 82; }

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;

private:
    void timerCallback() override;
    void layOutLow();
    bool menuShown_ = false;
    juce::Point<float> downAt_;
    juce::String lastState_;
    Session& session_;
    const te::EditItemID id_;
    const bool master_;
    ChannelFader fader_;
    juce::Slider pan_;
    juce::TextButton mastering_ { juce::String::fromUTF8 ("마스터링") };
    // 센드: 리버브·딜레이 버스로 보내는 양 (트랙 스트립만). 스트립이 충분히 높을 때 팬 아래에 보인다
    juce::Slider sends_[2];
    std::shared_ptr<bool> sendFirst_[2] { std::make_shared<bool> (true), std::make_shared<bool> (true) };
    bool hasSends_ = false;
    juce::TextButton mute_ { "M" }, solo_ { "S" };
    LevelMeter meter_;
    EqTile eq_;
    float reduced_ = 0.0f;
    juce::Rectangle<int> reductionArea_;
    bool horizontal_ = false;
    juce::Rectangle<int> nameArea_;
    std::shared_ptr<bool> faderFirst_ = std::make_shared<bool> (true);
    std::shared_ptr<bool> panFirst_ = std::make_shared<bool> (true);
};

/** 믹서: 트랙마다 스트립 하나 + 오른쪽 끝 마스터. 가로로 스크롤된다. */
class MixerView : public juce::Component, private Session::Listener, private juce::Timer
{
public:
    explicit MixerView (Session&);
    ~MixerView() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    int numStrips() const { return strips_.size(); }
    ChannelStrip* strip (int i) { return strips_[i]; }
    ChannelStrip& masterStrip() { return *master_; }
    /** 스트립의 트랙 메뉴 (MainComponent 가 트랙 화면 헤더의 메뉴를 이 스트립 자리에 띄운다). */
    std::function<void (te::AudioTrack&, juce::Component& target)> onTrackMenu;
    /** 마스터 스트립의 "마스터링" 단추. */
    std::function<void()> onMastering;
    std::function<void (te::AudioTrack&, const juce::String& id)> onOpenEffect;
    std::function<void (te::AudioTrack&, juce::Component& target)> onEffectMenu;
    /** 리버브 버스 스트립 (센드를 한 번이라도 쓰면 마스터 옆에 생긴다). 없으면 nullptr. */
    ChannelStrip* busStrip() { return buses_.getFirst(); }
    int numBusStrips() const { return buses_.size(); }
    ChannelStrip* busStrip (int i) { return buses_[i]; }
    /** 좁은 채널 (M·S를 세로로, 폭 64): 채널이 많을 때 공간 아끼기. 기기에 기억한다. */
    void setNarrow (bool);
    bool isNarrow() const { return narrow_; }
    IconButton& narrowButton() { return narrowButton_; }
    /** 폰 세로처럼 좁고 길면 채널을 가로 줄로 위아래에 쌓는다 (세로 공간을 쓰려고). */
    bool isRows() const { return rows_; }

private:
    void editReplaced() override
    {
        strips_.clear();
        buses_.clear();
        ids_.clear();
        busIds_.clear();
        syncStrips();
    }
    void visibilityChanged() override { syncStrips(); refreshStrips(); }
    /** 트랙 · 버스가 바뀌었으면 채널을 다시 만든다 (보일 때만: 숨은 믹서는 보이게 될 때 만든다). */
    void syncStrips();
    void selectionChanged() override { refreshStrips(); }
    /** 채널 값을 지금 맞춘다 (바뀐 채널만 다시 그린다). 숨어 있으면 보이게 될 때 맞춘다. */
    void refreshStrips();
    void timerCallback() override;
    void rebuild();

    Session& session_;
    juce::Viewport viewport_;
    juce::Component content_;
    juce::OwnedArray<ChannelStrip> strips_;
    std::unique_ptr<ChannelStrip> master_;
    juce::OwnedArray<ChannelStrip> buses_;
    juce::Array<te::EditItemID> busIds_;
    juce::Array<te::EditItemID> currentBusIds() const;
    juce::Array<te::EditItemID> ids_;
    int tick_ = 0;

    static constexpr int narrowWidth = 64, gapWidth = 38;
    static int stripWidth() { return theme::density::pick (100, 96); } // 큰 화면은 한 화면에 채널을 더 많이
    bool narrow_ = false, rows_ = false;
    IconButton narrowButton_ { "Narrow channels", icons::Kind::chevronLeft };
    int channelWidth() const { return narrow_ ? narrowWidth : stripWidth(); }
};

} // namespace pd
