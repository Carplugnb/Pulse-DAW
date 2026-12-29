#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "Icons.h"
#include "A11y.h"
#include "Theme.h"
#include "ScrollGuard.h"

/** 공통 컴포넌트 (docs/DESIGN.md). 화면마다 따로 만들지 말고 여기 것을 쓴다. */
namespace pd::ui
{

inline juce::String u8 (const char* t) { return juce::String::fromUTF8 (t); }

/** 자신과 위의 부품이 모두 보이는 상태인지. 안 보이는 패널이 주기적으로 하는 일을 쉬게 하는 데 쓴다.
    (isShowing 과 달리 창에 붙어 있지 않아도 된다: 화면 없이 도는 시험에서도 같은 답) */
inline bool isVisibleInTree (const juce::Component& c)
{
    for (auto* p = &c; p != nullptr; p = p->getParentComponent())
        if (! p->isVisible())
            return false;
    return true;
}

} // namespace pd::ui

namespace pd
{
/** 화면 위에 덮는 것 (시트 등). 닫힐 때 onClose. */
class OverlayBase : public juce::Component
{
public:
    OverlayBase() { getProperties().set ("pdOverlay", true); }
    std::function<void()> onClose;
};
} // namespace pd

namespace pd::ui
{

// animationsEnabled() 와 Glide 는 Theme.h 에 있다 (아이콘 버튼도 쓴다)

//==============================================================================
enum class Variant { primary, secondary, ghost, destructive };

/** 버튼 변형. 한 화면에 primary는 하나만. */
inline void style (juce::TextButton& b, Variant v)
{
    b.getProperties().set ("variant", (int) v);
    // M3: filled(primary) · tonal(secondary container) · text(ghost) · 위험은 tonal 위 빨간 글자
    switch (v)
    {
        case Variant::primary:
            b.setColour (juce::TextButton::buttonColourId, theme::primary);
            b.setColour (juce::TextButton::textColourOffId, theme::onPrimary);
            break;
        case Variant::secondary:
            b.setColour (juce::TextButton::buttonColourId, theme::secondaryContainer);
            b.setColour (juce::TextButton::textColourOffId, theme::onSecondaryContainer);
            break;
        case Variant::ghost:
            b.setColour (juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
            b.setColour (juce::TextButton::textColourOffId, theme::primary);
            break;
        case Variant::destructive:
            b.setColour (juce::TextButton::buttonColourId, theme::surfaceHighest);
            b.setColour (juce::TextButton::textColourOffId, theme::red);
            break;
    }
    b.setWantsKeyboardFocus (false);
}

//==============================================================================
/** 켜고 끄는 스위치. */
class Toggle : public juce::Button
{
public:
    Toggle() : juce::Button ({}) { setClickingTogglesState (true); setWantsKeyboardFocus (false); }

    /** 검사용: 손잡이가 얼마나 켜짐 쪽에 가 있는지 (0..1). */
    float knobPositionForTest() const { return on_.get(); }

    void buttonStateChanged() override
    {
        // M3 스위치: 손잡이가 미끄러지며 커지고 트랙 색이 바뀐다
        on_.set (getToggleState() ? 1.0f : 0.0f, 200);
    }

    void paintButton (juce::Graphics& g, bool highlighted, bool down) override
    {
        const auto on = getToggleState();
        const auto k = on_.get();
        // M3 스위치: 트랙 52×32. 꺼짐 = 테두리 + 작은 손잡이 16, 켜짐 = primary 트랙 + 큰 손잡이 24, 누르면 28
        auto track = getLocalBounds().toFloat().withSizeKeepingCentre (52.0f, 32.0f);
        const auto alpha = isEnabled() ? 1.0f : 0.38f;
        g.setColour (theme::surfaceHighest.interpolatedWith (theme::primary, k).withMultipliedAlpha (alpha));
        g.fillRoundedRectangle (track, 16.0f);
        if (k < 1.0f)
        {
            g.setColour (theme::outline.withMultipliedAlpha (alpha * (1.0f - k)));
            g.drawRoundedRectangle (track.reduced (1.0f), 15.0f, 2.0f);
        }
        const auto d = down ? 28.0f : 16.0f + 8.0f * k;
        const auto cx = track.getX() + 16.0f + (track.getWidth() - 32.0f) * k;
        const auto knob = juce::Rectangle<float> (d, d).withCentre ({ cx, track.getCentreY() });
        if (highlighted || down)
        {
            g.setColour ((on ? theme::primary : theme::text).withAlpha (down ? 0.10f : 0.08f));
            g.fillEllipse (juce::Rectangle<float> (40.0f, 40.0f).withCentre (knob.getCentre()));
        }
        g.setColour (theme::outline.interpolatedWith (theme::onPrimary, k).withMultipliedAlpha (alpha));
        g.fillEllipse (knob);
        if (on && k > 0.6f)
        {
            // 켜짐 손잡이 안의 체크 (M3 아이콘 스위치)
            auto box = knob.withSizeKeepingCentre (12.0f, 12.0f);
            juce::Path tick;
            tick.startNewSubPath (box.getX(), box.getCentreY());
            tick.lineTo (box.getX() + 4.5f, box.getBottom() - 1.5f);
            tick.lineTo (box.getRight(), box.getY() + 1.5f);
            g.setColour (theme::onPrimaryContainer.interpolatedWith (theme::primaryContainer, 0.7f).withMultipliedAlpha ((k - 0.6f) / 0.4f));
            g.strokePath (tick, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    }

private:
    Glide on_ { *this };
};

//==============================================================================
/** 몇 개 중 하나 고르기. 칸은 고르게 나누고, 그래서 글자가 잘릴 만큼 좁으면 글자 길이에 맞춰 나눈다. */
class Segmented : public juce::Component
{
public:
    explicit Segmented (juce::StringArray options) : options_ (std::move (options))
    {
        // TalkBack: 칸마다 하나씩 짚고 두 번 톡으로 고른다 (라디오 단추처럼)
        for (int i = 0; i < options_.size(); ++i)
        {
            auto* p = proxies_.add (new a11y::Proxy (juce::AccessibilityRole::radioButton));
            p->setTitle (options_[i]);
            p->onPress = [this, i] { setSelected (i, juce::sendNotification); };
            p->isChecked = [this, i] { return selected_ == i; };
            addAndMakeVisible (p);
        }
        divide();
    }

    std::function<void (int)> onChange;
    a11y::Proxy* optionProxy (int i) { return proxies_[i]; }
    void resized() override
    {
        divide();
        for (int i = 0; i < proxies_.size(); ++i)
            proxies_[i]->setBounds (cellAt ((float) i).toNearestInt());
    }

    /** i 번째 칸의 자리. 사이 값이면 두 칸 사이 (고른 칸의 바탕이 미끄러지는 동안). */
    juce::Rectangle<float> cellAt (float i) const
    {
        const auto last = options_.size() - 1;
        if (last < 0)
            return {};
        const auto a = (size_t) juce::jlimit (0, last, (int) std::floor (i)), b = juce::jmin ((size_t) last, a + 1);
        const auto t = juce::jlimit (0.0f, 1.0f, i - (float) a);
        const auto left = edges_[a] + (edges_[b] - edges_[a]) * t, right = edges_[a + 1] + (edges_[b + 1] - edges_[a + 1]) * t;
        return { left, 0.0f, right - left, (float) getHeight() };
    }
    /** 검사용: 글자가 줄임표로 잘리는 칸 (없으면 빈 글) */
    juce::String cutText() const
    {
        for (int i = 0; i < options_.size(); ++i)
            if (textNeed (options_[i]) * squeeze > cellAt ((float) i).getWidth() - 2.0f * textMargin + 1.0f)
                return options_[i];
        return {};
    }

    void setSelected (int i, juce::NotificationType n = juce::dontSendNotification)
    {
        i = juce::jlimit (0, juce::jmax (0, options_.size() - 1), i);
        if (i == selected_)
            return;
        selected_ = i;
        slide_.set ((float) i, 220); // 고른 칸의 바탕이 새 칸으로 미끄러진다
        repaint();
        if (n != juce::dontSendNotification && onChange)
            onChange (i);
    }
    /** 검사용: 고른 칸 바탕이 지금 있는 자리 (칸 번호, 움직이는 중이면 사이 값). */
    float slidePositionForTest() const { return slide_.get(); }
    int selected() const { return selected_; }
    int numOptions() const { return options_.size(); }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        // M3 segmented button: 알약 테두리, 칸 사이 세로선, 고른 칸은 secondaryContainer + 체크
        const auto box = r.reduced (0.5f);
        const auto rad = box.getHeight() * 0.5f;
        const auto alpha = isEnabled() ? 1.0f : 0.38f;
        g.setFont (theme::font (theme::type::label, true));
        {
            // 고른 칸 바탕 (움직이는 중이면 두 칸 사이). 알약 테두리 안으로 잘라 양 끝 칸도 둥글게
            juce::Graphics::ScopedSaveState save (g);
            juce::Path outline;
            outline.addRoundedRectangle (box, rad);
            g.reduceClipRegion (outline);
            g.setColour (theme::secondaryContainer.withMultipliedAlpha (alpha));
            g.fillRect (cellAt (slide_.get()));
        }
        for (int i = 0; i < options_.size(); ++i)
        {
            const auto cell = cellAt ((float) i);
            // 글자색은 바탕이 그 칸에 얼마나 와 있는지에 따라
            const auto cover = juce::jlimit (0.0f, 1.0f, 1.0f - std::abs (slide_.get() - (float) i));
            g.setColour (theme::text.interpolatedWith (theme::onSecondaryContainer, cover).withMultipliedAlpha (alpha));
            auto label = cell.reduced (textMargin, 0.0f);
            const auto textW = textWidth (options_[i]);
            if (i == selected_ && ! slide_.running() && textW + 22.0f < label.getWidth())
            {
                // 체크 + 글자를 가운데로
                const auto total = textW + 22.0f;
                auto tickBox = juce::Rectangle<float> (label.getCentreX() - total * 0.5f, label.getCentreY() - 6.0f, 14.0f, 12.0f);
                juce::Path tick;
                tick.startNewSubPath (tickBox.getX(), tickBox.getCentreY());
                tick.lineTo (tickBox.getX() + 4.5f, tickBox.getBottom() - 1.0f);
                tick.lineTo (tickBox.getRight() - 1.0f, tickBox.getY() + 1.0f);
                g.strokePath (tick, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                label = juce::Rectangle<float> (tickBox.getRight() + 6.0f, cell.getY(), textW + 2.0f, cell.getHeight());
            }
            if (textW > label.getWidth() && mayTakeTwoLines (options_[i]))
            {
                // 좁으면 두 줄로, 띄어 쓴 자리에서 나눈다 ("1/16 / 셋잇단")
                auto two = label.withSizeKeepingCentre (label.getWidth(), 32.0f).toNearestInt();
                g.drawFittedText (options_[i].upToLastOccurrenceOf (" ", false, false), two.removeFromTop (16), juce::Justification::centred, 1, squeeze);
                g.drawFittedText (options_[i].fromLastOccurrenceOf (" ", false, false), two, juce::Justification::centred, 1, squeeze);
            }
            else
                g.drawFittedText (options_[i], label.toNearestInt(), juce::Justification::centred, 1, squeeze);
            if (i > 0)
            {
                g.setColour (theme::outline.withMultipliedAlpha (alpha));
                g.fillRect (cell.getX() - 0.5f, cell.getY(), 1.0f, cell.getHeight());
            }
        }
        g.setColour (theme::outline.withMultipliedAlpha (alpha));
        g.drawRoundedRectangle (box, rad, 1.0f);
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (options_.isEmpty() || ! getLocalBounds().contains (e.getPosition()) || ScrollGuard::scrolling (e))
            return;
        auto i = 0;
        while (i < options_.size() - 1 && (float) e.x >= edges_[(size_t) i + 1])
            ++i;
        setSelected (i, juce::sendNotification);
    }

private:
    static constexpr float textMargin = 6.0f, squeeze = 0.8f; // 글자는 여기까지 좁혀 적고, 더 좁으면 줄임표가 된다

    static float textWidth (const juce::String& s) { return juce::GlyphArrangement::getStringWidth (theme::font (theme::type::label, true), s); }
    bool mayTakeTwoLines (const juce::String& s) const { return getHeight() >= 36 && s.containsChar (' '); }
    float textNeed (const juce::String& s) const
    {
        return mayTakeTwoLines (s) ? juce::jmax (textWidth (s.upToLastOccurrenceOf (" ", false, false)), textWidth (s.fromLastOccurrenceOf (" ", false, false))) : textWidth (s);
    }

    /** 칸을 나눈다 (edges_: 칸마다 왼쪽 끝, 맨 뒤는 오른쪽 끝) */
    void divide()
    {
        const auto n = (size_t) options_.size();
        const auto all = (float) getWidth(), even = all / (float) juce::jmax ((size_t) 1, n);
        edges_.assign (n + 1, 0.0f);
        std::vector<float> widths (n, even);
        auto need = 0.0f;
        auto tight = false;
        for (size_t i = 0; i < n; ++i)
        {
            const auto text = textNeed (options_[(int) i]);
            tight = tight || text * 0.9f > even - 2.0f * textMargin;
            need += widths[i] = text + 2.0f * textMargin;
        }
        for (size_t i = 0; i < n; ++i)
            edges_[i + 1] = edges_[i] + (! tight ? even : need < all ? widths[i] + (all - need) / (float) n : widths[i] * all / need);
    }

    juce::StringArray options_;
    std::vector<float> edges_;
    int selected_ = 0;
    Glide slide_ { *this, 0.0f };
    juce::OwnedArray<a11y::Proxy> proxies_;
};

//==============================================================================
/** − 값 + (정수 값). */
class Stepper : public juce::Component
{
public:
    Stepper (int minValue, int maxValue, std::function<juce::String (int)> format = {})
        : min_ (minValue), max_ (maxValue), format_ (std::move (format))
    {
        for (auto* b : { &minus_, &plus_ })
        {
            style (*b, Variant::secondary);
            addAndMakeVisible (*b);
        }
        minus_.onClick = [this] { step (-1); };
        plus_.onClick = [this] { step (1); };
        minus_.setRepeatSpeed (400, 80);
        plus_.setRepeatSpeed (400, 80);
        updateTitles();
    }

    std::function<void (int)> onChange;

    void setValue (int v, juce::NotificationType n = juce::dontSendNotification)
    {
        v = juce::jlimit (min_, max_, v);
        if (v == value_)
            return;
        value_ = v;
        updateTitles();
        repaint();
        if (n != juce::dontSendNotification && onChange)
            onChange (v);
    }
    int value() const { return value_; }

    void paint (juce::Graphics& g) override
    {
        g.setColour (theme::text);
        g.setFont (theme::small (theme::type::body, true));
        g.drawText (format_ ? format_ (value_) : juce::String (value_),
                    getLocalBounds().reduced (theme::size::control + theme::space::xs, 0), juce::Justification::centred);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        minus_.setBounds (r.removeFromLeft (theme::size::control));
        plus_.setBounds (r.removeFromRight (theme::size::control));
    }

private:
    void step (int by)
    {
        if (! ScrollGuard::scrollingNow())
            setValue (value_ + by, juce::sendNotification);
    }

    /** TalkBack: − · + 단추가 지금 값을 함께 읽는다 ("줄이기, 지금 2초"). */
    void updateTitles()
    {
        const auto now = format_ ? format_ (value_) : juce::String (value_);
        minus_.setTitle (u8 ("줄이기, 지금 ") + now);
        plus_.setTitle (u8 ("늘리기, 지금 ") + now);
    }
    int min_, max_, value_ = 0;
    std::function<juce::String (int)> format_;
    juce::TextButton minus_ { juce::String::fromUTF8 ("−") }, plus_ { "+" };
};

//==============================================================================
/** 여러 줄의 작은 설명 (FormList::addText). 줄 수는 너비를 따라간다. */
class Paragraph : public juce::Component
{
public:
    explicit Paragraph (const juce::String& text)
    {
        text_.append (text, theme::small (theme::type::caption), theme::textDim);
        text_.setWordWrap (juce::AttributedString::byWord);
        text_.setLineSpacing (3.0f);
        setTitle (text);
        setInterceptsMouseClicks (false, false);
    }
    int heightFor (int width) const { return (int) std::ceil (lines (width).getHeight()) + 2 * theme::space::s; }
    void paint (juce::Graphics& g) override { lines (getWidth()).draw (g, getLocalBounds().toFloat().withTrimmedTop ((float) theme::space::s)); }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override { return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::staticText); }

private:
    juce::TextLayout lines (int width) const
    {
        juce::TextLayout layout;
        layout.createLayout (text_, (float) juce::jmax (40, width));
        return layout;
    }
    juce::AttributedString text_;
};

//==============================================================================
/** 설정 목록. 섹션 제목과 한 줄(라벨 + 오른쪽 컨트롤)을 쌓는다. 높이는 내용만큼. */
class FormList : public juce::Component
{
public:
    void addSection (const juce::String& title)
    {
        rows_.push_back ({ title, nullptr, true, {}, 0, rows_.empty() ? theme::space::xxl : 0 }); // 맨 위에서는 제목줄과 덜 띄운다
    }

    /** 라벨과 컨트롤 한 줄. controlWidth가 0이면 컨트롤이 남은 너비를 다 쓴다. */
    void addRow (const juce::String& label, juce::Component& control, int controlWidth = 0, const juce::String& hint = {})
    {
        addAndMakeVisible (control);
        // TalkBack: 줄 이름을 컨트롤 이름으로 (따로 붙인 이름이 없으면)
        if (control.getTitle().isEmpty())
            control.setTitle (label);
        if (control.getDescription().isEmpty() && hint.isNotEmpty())
            control.setDescription (hint);
        rows_.push_back ({ label, &control, false, hint, controlWidth });
    }

    /** 라벨 없이 컨트롤만 한 줄 (버튼 등). */
    void addWide (juce::Component& control)
    {
        addAndMakeVisible (control);
        rows_.push_back ({ {}, &control, false, {}, -1 });
    }

    /** 라벨 없이 정한 높이로 한 줄 (그래프 등). */
    void addTall (juce::Component& control, int height)
    {
        addAndMakeVisible (control);
        rows_.push_back ({ {}, &control, false, {}, -1, height });
    }

    /** 라벨 없이 한 줄. 높이는 너비에 따라 (여러 줄로 접히는 것) */
    void addTall (juce::Component& control, std::function<int (int width)> heightFor)
    {
        addAndMakeVisible (control);
        rows_.push_back ({ {}, &control, false, {}, -1, 0, std::move (heightFor) });
    }

    /** 여러 줄의 작은 설명 */
    void addText (const juce::String& text)
    {
        auto* p = texts_.emplace_back (std::make_unique<Paragraph> (text)).get();
        addTall (*p, [p] (int width) { return p->heightFor (width); });
    }

    int preferredHeight() const { return heightFor (getWidth()); }
    /** 이 너비로 놓을 때의 높이 (좁으면 설명이 두세 줄이 된다). 0 = 모름: 한 줄로 친다 */
    int heightFor (int width) const
    {
        int h = theme::space::s;
        for (auto& r : rows_)
            h += rowHeight (r, width);
        return h + theme::space::l;
    }

    void paint (juce::Graphics& g) override
    {
        int y = theme::space::s;
        for (auto& r : rows_)
        {
            const auto h = rowHeight (r, getWidth());
            auto area = juce::Rectangle<int> (0, y, getWidth(), h).reduced (theme::space::l, 0);
            if (r.section)
            {
                // 안드로이드 설정 앱처럼 섹션 제목은 primary 색
                g.setColour (theme::primary);
                g.setFont (theme::font (theme::type::label, true));
                g.drawText (r.label, area.removeFromBottom (theme::space::xl), juce::Justification::bottomLeft);
            }
            else if (r.controlWidth >= 0 && r.label.isNotEmpty())
            {
                auto text = area.withWidth (textWidth (r, getWidth()));
                g.setColour (theme::text);
                g.setFont (theme::font (theme::type::body));
                if (r.hint.isEmpty())
                    g.drawText (r.label, text, juce::Justification::centredLeft);
                else
                {
                    g.drawText (r.label, text.removeFromTop (hintRowHeight() / 2 + 2).withTrimmedTop (theme::space::xs), juce::Justification::bottomLeft);
                    g.setColour (theme::textDim);
                    g.setFont (theme::font (theme::type::caption));
                    g.drawFittedText (r.hint, text, juce::Justification::topLeft, hintLines (r, getWidth()), 1.0f);
                }
            }
            y += h;
        }
    }

    void resized() override
    {
        int y = theme::space::s;
        for (auto& r : rows_)
        {
            const auto h = rowHeight (r, getWidth());
            if (r.control != nullptr)
            {
                auto area = juce::Rectangle<int> (0, y, getWidth(), h).reduced (theme::space::l, 0);
                if (r.height > 0 || r.tall != nullptr)
                    r.control->setBounds (area);
                else if (r.controlWidth < 0)
                    r.control->setBounds (area.withSizeKeepingCentre (area.getWidth(), theme::size::control + theme::space::xs));
                else
                {
                    auto right = area.withTrimmedLeft (labelWidth() + theme::space::s);
                    if (r.controlWidth > 0)
                        right = right.removeFromRight (juce::jmin (right.getWidth(), r.controlWidth));
                    r.control->setBounds (right.withSizeKeepingCentre (right.getWidth(), theme::size::control));
                }
            }
            y += h;
        }
    }

private:
    struct Row
    {
        juce::String label;
        juce::Component* control;
        bool section;
        juce::String hint;
        int controlWidth = 0;
        int height = 0;
        std::function<int (int)> tall;
    };

    int labelWidth() const { return juce::jlimit (110, 220, getWidth() / 3); }
    /** 이름과 설명이 쓰는 너비: 컨트롤의 너비가 정해져 있으면 그 나머지를 다 쓴다 */
    static int textWidth (const Row& r, int width)
    {
        const auto area = width - 2 * theme::space::l;
        const auto least = juce::jlimit (110, 220, width / 3);
        return r.controlWidth > 0 ? juce::jmax (least, area - r.controlWidth - theme::space::m) : least;
    }
    /** 설명이 몇 줄인지 (많아야 셋) */
    static int hintLines (const Row& r, int width)
    {
        if (r.hint.isEmpty() || width <= 0)
            return 1;
        const auto needed = juce::GlyphArrangement::getStringWidth (theme::font (theme::type::caption), r.hint);
        const auto room = (float) textWidth (r, width);
        // 띄어쓴 자리에서만 줄을 바꾸므로 줄마다 끝이 조금 남는다
        return needed <= room ? 1 : juce::jlimit (2, 3, (int) std::ceil (needed / juce::jmax (40.0f, room - 24.0f)));
    }
    static int hintRowHeight() { return theme::density::pick (theme::size::row, 42) + theme::space::m; }
    static int rowHeight (const Row& r, int width)
    {
        if (r.height > 0)
            return r.height;
        if (r.tall != nullptr)
            return r.tall (juce::jmax (1, width - 2 * theme::space::l));
        if (r.section)
            return theme::space::xxl + theme::space::s;
        if (r.hint.isEmpty())
            return theme::density::pick (theme::size::row, 42) + theme::space::xs;
        return hintRowHeight() + (hintLines (r, width) - 1) * juce::roundToInt (theme::type::caption * 1.3f);
    }

    std::vector<Row> rows_;
    std::vector<std::unique_ptr<Paragraph>> texts_;
};

//==============================================================================
/** 잠깐 뜨는 알림 (M3 snackbar: 아래 가운데, 반대색 판, 3.5초). 누르면 바로 닫힌다. */
/** M3 칩. 거르기 칩은 눌러 켜고 끄고(켜짐 = secondary container + ✓), 메뉴 칩은 끝에 ⌄를 달고
    고른 값이 기본값이 아니면 켜진 모양으로 보인다. 단추(알약)와 달리 모서리 8. */
class Chip : public juce::Button
{
public:
    enum class Kind { filter, menu };
    explicit Chip (const juce::String& text, Kind kind = Kind::filter) : juce::Button (text), kind_ (kind)
    {
        setWantsKeyboardFocus (false);
        setClickingTogglesState (kind == Kind::filter);
    }

    /** 메뉴 칩: 기본값이 아닌 것을 골랐으면 켜진 모양 */
    void setActive (bool a) { active_ = a; repaint(); }
    bool looksOn() const { return kind_ == Kind::filter ? getToggleState() : active_; }

    void paintButton (juce::Graphics& g, bool highlighted, bool down) override
    {
        const auto on = looksOn();
        auto r = getLocalBounds().toFloat().withSizeKeepingCentre ((float) getWidth(), juce::jmin ((float) getHeight(), 32.0f));
        const auto alpha = isEnabled() ? 1.0f : 0.38f;
        if (on)
        {
            g.setColour (theme::secondaryContainer.withMultipliedAlpha (alpha));
            g.fillRoundedRectangle (r, theme::corner::chip);
        }
        else
        {
            g.setColour (theme::outline.withMultipliedAlpha (alpha));
            g.drawRoundedRectangle (r.reduced (0.5f), theme::corner::chip, 1.0f);
        }
        const auto fg = (on ? theme::onSecondaryContainer : theme::text).withMultipliedAlpha (alpha);
        if (highlighted || down)
        {
            g.setColour (fg.withAlpha (down ? 0.12f : 0.08f));
            g.fillRoundedRectangle (r, theme::corner::chip);
        }

        g.setFont (theme::font (theme::type::label, true));
        const auto tw = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), getButtonText());
        const auto lead = kind_ == Kind::filter && on;
        const auto trail = kind_ == Kind::menu;
        const auto iconW = 18.0f, gap = 6.0f;
        const auto total = tw + (lead ? iconW + gap : 0.0f) + (trail ? iconW + gap : 0.0f);
        auto x = juce::jmax (r.getX() + 8.0f, r.getCentreX() - total * 0.5f);
        const auto iconBox = [&] { return juce::Rectangle<float> (x, r.getCentreY() - iconW * 0.5f, iconW, iconW); };
        g.setColour (fg);
        if (lead)
        {
            // ✓
            const auto b = iconBox();
            juce::Path p;
            p.startNewSubPath (b.getX() + b.getWidth() * 0.18f, b.getY() + b.getHeight() * 0.52f);
            p.lineTo (b.getX() + b.getWidth() * 0.42f, b.getY() + b.getHeight() * 0.74f);
            p.lineTo (b.getX() + b.getWidth() * 0.84f, b.getY() + b.getHeight() * 0.28f);
            g.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            x += iconW + gap;
        }
        const auto textRight = juce::jmin (r.getRight() - 8.0f - (trail ? iconW + gap : 0.0f), x + tw + 1.0f);
        g.drawText (getButtonText(), juce::Rectangle<float> (x, r.getY(), juce::jmax (0.0f, textRight - x), r.getHeight()),
                    juce::Justification::centredLeft, true);
        x = textRight + gap;
        if (trail)
            icons::draw (g, icons::Kind::chevronDown, iconBox(), fg);
    }

private:
    Kind kind_;
    bool active_ = false;
};

class Snackbar : public juce::Component, private juce::Timer
{
public:
    // 옆 칸·아래 영역이 나중에 열려도 가려지지 않게 늘 위에
    Snackbar() { setInterceptsMouseClicks (true, false); setVisible (false); setAlwaysOnTop (true); }
    /** 이 높이(부모 좌표) 아래는 덮지 않는다 (0 = 없음). 아래 영역이나 아래 막대의 위쪽 끝을 준다. */
    std::function<int()> avoidBelow;
    /** 이 자리(부모 좌표)의 왼쪽도 덮지 않는다 (0 = 없음). 글을 적는 옆 칸의 오른쪽 끝을 준다. */
    std::function<int()> avoidLeftOf;

    /** 알림 + 오른쪽 동작 단추 (예: "되돌리기"). 동작이 있으면 조금 더 오래 보인다. */
    void show (const juce::String& text, const juce::String& actionLabel, std::function<void()> action)
    {
        show (text);
        actionLabel_ = actionLabel;
        action_ = std::move (action);
        place(); // 동작 단추 몫까지 넣어 너비를 다시
        startTimer (6000);
        repaint();
    }

    void show (const juce::String& text)
    {
        a11y::announce (text);
        shownAt_ = juce::Time::getMillisecondCounter();
        text_ = text;
        actionLabel_.clear();
        action_ = nullptr;
        setVisible (true);
        toFront (false);
        place();
        repaint();
        startTimer (3500);
    }

    /** 자리 다시 잡기: 시트가 새로 열리거나 닫히면 그 위를 덮지 않게 (MainComponent가 부른다).
        시트가 열리면 단순 알림은 치우고(시트 제목을 가리지 않게), 되돌리기 같은 단추가 있는 알림만 위로 옮긴다.
        휴대폰 가로처럼 낮으면 시트가 맨 위까지 차서 옮길 자리가 없다: 그때는 그것도 치운다. */
    void place (bool overlayJustChanged = false)
    {
        if (! isVisible())
            return;
        if (auto* p = getParentComponent(); overlayJustChanged && p != nullptr && (actionLabel_.isEmpty() || p->getHeight() < 520))
            for (auto* c : p->getChildren())
                if (c != this && c->isVisible() && c->getProperties()["pdOverlay"])
                {
                    setVisible (false);
                    stopTimer();
                    return;
                }
        if (auto* p = getParentComponent())
        {
            // 아래에서 올라온 시트 · 메뉴가 떠 있으면 그 위를 덮지 않게 화면 위쪽에
            bool overlayOpen = false;
            for (auto* c : p->getChildren())
                overlayOpen = overlayOpen || (c != this && c->isVisible() && c->getProperties()["pdOverlay"]);
            const auto room = p->getLocalBounds().withLeft (! overlayOpen && avoidLeftOf ? avoidLeftOf() : 0);
            // 글자 + 동작 단추만큼만 (짧은 알림이 화면 가운데 넓은 띠로 뜨지 않게). 길면 두 줄로 560 까지
            const auto most = juce::jmin (560, room.getWidth() - 32);
            const auto textW = juce::roundToInt (juce::GlyphArrangement::getStringWidth (theme::font (theme::type::label), text_));
            const auto actionW = actionLabel_.isEmpty() ? 0 : actionWidth() + 8;
            const auto w = juce::jlimit (juce::jmin (200, most), most, textW + 32 + actionW + 8);
            // 눕힌 휴대폰처럼 낮으면 맨 아래에: 88 을 띄우면 화면 한가운데, 피아노 롤의 음 위에 뜬다
            auto y = overlayOpen ? 12 : p->getHeight() - 48 - (p->getHeight() < 520 ? 12 : 88);
            // 아래 영역(건반 · 피아노 롤)이 열려 있으면 그 위로: 알림이 건반을 덮어 첫 음이 안 눌렸다
            if (! overlayOpen && avoidBelow)
                if (const auto limit = avoidBelow(); limit > 0)
                    y = juce::jmax (12, juce::jmin (y, limit - 48 - 8));
            setBounds (room.withSizeKeepingCentre (w, 48).withY (y));
            toFront (false);
        }
    }
    juce::String text() const { return text_; }

    /** 이 단추가 달린 알림이면 거둔다. "되돌리기" 는 지금 상태에만 맞다: 이미 되돌렸는데 남아 있으면 엉뚱한 것을 또 되돌린다. */
    void withdraw (const juce::String& actionLabel)
    {
        if (! isVisible() || actionLabel_ != actionLabel)
            return;
        setVisible (false);
        stopTimer();
    }

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        g.setColour (juce::Colour (0xffe3e3e3)); // inverse surface
        g.fillRoundedRectangle (r, 4.0f);
        auto area = getLocalBounds().reduced (16, 4);
        if (actionLabel_.isNotEmpty())
        {
            g.setColour (theme::primary.darker (0.4f));
            g.setFont (theme::font (theme::type::label, true));
            g.drawText (actionLabel_, actionArea(), juce::Justification::centred);
            area.setRight (actionArea().getX() - 8);
        }
        g.setColour (juce::Colour (0xff303030));
        g.setFont (theme::font (theme::type::label));
        g.drawFittedText (text_, area, juce::Justification::centredLeft, 2, 0.9f);
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        // 밑에 있던 리전이나 음을 누르려던 손가락 밑에 막 뜨기도 한다. 뜨자마자 누른 것과 길게 누른 것은 이 알림을 누른 것이 아니다
        // (리전을 길게 눌렀는데 '프로젝트를 맞추기' 가 눌려 곡의 빠르기가 바뀌었다)
        const auto held = e.getLengthOfMousePress();
        if (held > 500 || (int) (juce::Time::getMillisecondCounter() - shownAt_) - held < 350)
            return;
        auto action = actionArea().contains (e.getPosition()) ? action_ : nullptr;
        setVisible (false);
        if (action)
            action();
    }

    juce::String actionLabel() const { return actionLabel_; }
    /** 시험용: 동작 단추를 누른 것처럼 */
    void triggerAction() { auto a = action_; setVisible (false); if (a) a(); }

private:
    juce::Rectangle<int> actionArea() const
    {
        // 손가락이 닿게 높이 전체 · 폭 넉넉히
        return actionLabel_.isEmpty() ? juce::Rectangle<int>() : getLocalBounds().removeFromRight (actionWidth());
    }
    int actionWidth() const { return juce::jmax (96, (int) actionLabel_.length() * 14 + 32); }
    void timerCallback() override { stopTimer(); setVisible (false); }
    juce::uint32 shownAt_ = 0;
    juce::String text_, actionLabel_;
    std::function<void()> action_;
};

//==============================================================================
/** 접힌 것 자리에 남는 얇은 띠. 띠 어디를 톡 해도 펼친다 (접기 규칙: ⌃로 접고, 띠를 눌러 편다).
    가로 띠는 위 도구 줄, 세로 띠는 옆 막대에 쓴다. */
class FoldStrip : public juce::Component
{
public:
    static constexpr int thickness = 18;

    FoldStrip (const juce::String& label, icons::Kind chevron) : label_ (label), chevron_ (chevron)
    {
        setRepaintsOnMouseActivity (true);
        setTitle (label);
        setDescription (u8 ("눌러서 펼치기"));
    }

    std::function<void()> onOpen;
    void setLabel (const juce::String& l) { label_ = l; repaint(); }
    void setChevron (icons::Kind k) { chevron_ = k; repaint(); }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.fillAll (isMouseOverOrDragging() ? theme::stateLayer (theme::surface, theme::text, true, isMouseButtonDown()) : theme::surface);
        const auto vertical = getHeight() > getWidth();
        const auto icon = vertical ? r.withSizeKeepingCentre (r.getWidth(), r.getWidth()).withY (r.getY() + 6.0f)
                                   : r.withSizeKeepingCentre (r.getHeight(), r.getHeight());
        auto shownIcon = icon;
        g.setFont (theme::font (theme::type::caption, true));
        if (! vertical && label_.isNotEmpty())
        {
            // 꺾쇠 + 이름을 가운데에
            const auto tw = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), label_);
            shownIcon = icon.withX (r.getCentreX() - (tw + icon.getWidth()) * 0.5f);
            g.setColour (theme::textDim);
            g.drawText (label_, juce::Rectangle<float> (shownIcon.getRight(), r.getY(), tw + 4.0f, r.getHeight()), juce::Justification::centredLeft);
        }
        icons::draw (g, chevron_, shownIcon, theme::textDim);
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (getLocalBounds().contains (e.getPosition()) && onOpen)
            onOpen();
    }

private:
    juce::String label_;
    icons::Kind chevron_;
};

//==============================================================================
/** 시트 안에 들어가는 내용이 원하는 높이를 알려 줄 때 쓴다 (없으면 시트 최대 높이). */
struct SheetContent
{
    virtual ~SheetContent() = default;
    virtual int preferredHeight (int width) = 0;
    /** 스스로 줄거나 밀리지 않는 내용이 꼭 있어야 하는 높이. 시트가 이보다 낮으면 (눕힌 휴대폰) 시트가 대신 밀어 준다.
        0 = 안에서 알아서 한다 (목록이나 스크롤이 있다) */
    virtual int fixedHeight (int width) { juce::ignoreUnused (width); return 0; }
    /** 태블릿 대화상자일 때 원하는 너비 (0 이면 기본 너비). 짧은 메뉴가 큰 창에 덩그러니 뜨지 않게. */
    virtual int preferredWidth() { return 0; }
};

/** 줄이 늘거나 줄어 원하는 높이가 달라졌다: 담고 있는 시트를 다시 놓는다. */
inline void sheetContentChanged (juce::Component& content);

/** 모든 겹침 화면의 틀. 태블릿은 가운데 카드, 폰은 아래에서 올라오는 시트.
    페이지를 쌓을 수 있고, ×·바깥 톡·제목줄 아래로 끌기·뒤로 가기로 닫힌다. */
class Sheet : public OverlayBase, private juce::Timer
{
public:
    Sheet (const juce::String& title, std::unique_ptr<juce::Component> content)
    {
        addAndMakeVisible (close_);
        addAndMakeVisible (back_);
        addChildComponent (action_);
        style (action_, Variant::primary);
        close_.onClick = [this] { close(); };
        back_.onClick = [this] { back(); };
        action_.onClick = [this] { if (! pages_.empty() && pages_.back().action) pages_.back().action(); };
        addChildComponent (scroll_);
        scroll_.setScrollBarsShown (true, false);
        scroll_.setScrollBarThickness (6);
        scroll_.setScrollOnDragMode (juce::Viewport::ScrollOnDragMode::all);
        push (title, std::move (content));
        // 시트 자신이 포커스를 받는다. 받지 않으면 시트를 띄울 때 포커스가 안의 첫 글자 칸으로 넘어가
        // 안드로이드 화면 키보드가 저절로 올라와 화면을 가린다 (글자 칸은 직접 눌렀을 때만 키보드가 뜨게).
        setWantsKeyboardFocus (true);
        startOpening();
    }

    ~Sheet() override { stopTimer(); }

    /** 안쪽 페이지를 연다 (설정 → 오디오 같은). */
    void push (const juce::String& title, std::unique_ptr<juce::Component> content,
               const juce::String& actionText = {}, std::function<void()> action = {})
    {
        if (! pages_.empty() && pages_.back().content != nullptr)
            pages_.back().content->setVisible (false);
        pages_.push_back ({ title, std::move (content), actionText, std::move (action) });
        if (auto* c = pages_.back().content.get())
            addAndMakeVisible (*c);
        updateHeader();
        resized();
        repaint();
    }

    /** 지금 페이지의 내용을 바꾼다 (내용이 시트를 알아야 할 때: 빈 시트를 만든 뒤 넣는다). */
    void setContent (std::unique_ptr<juce::Component> c)
    {
        if (pages_.empty())
            return;
        if (auto* old = pages_.back().content.get(); old != nullptr && old->getParentComponent() != nullptr)
            old->getParentComponent()->removeChildComponent (old);
        pages_.back().content = std::move (c);
        if (auto* now = pages_.back().content.get())
            addAndMakeVisible (*now);
        resized();
        repaint();
    }

    /** 오른쪽 위 행동 버튼 (지금 페이지). */
    void setAction (const juce::String& text, std::function<void()> action)
    {
        if (pages_.empty())
            return;
        pages_.back().actionText = text;
        pages_.back().action = std::move (action);
        updateHeader();
        resized();
    }

    /** 한 페이지 뒤로. 첫 페이지면 닫는다. */
    void back()
    {
        if (pages_.size() <= 1)
        {
            close();
            return;
        }
        pages_.pop_back();
        if (auto* c = pages_.back().content.get())
            c->setVisible (true);
        updateHeader();
        resized();
        repaint();
    }

    /** 닫는다 (움직임이 끝나면 onClose). */
    void close()
    {
        if (closing_)
            return;
        closing_ = true;
        if (! animationsEnabled())
        {
            finishClose();
            return;
        }
        progressStart_ = progress_;
        startMs_ = juce::Time::getMillisecondCounterHiRes();
        startTimerHz (120);
    }

    /** 넓은 시트 (프로젝트 홈처럼 격자를 보여 줄 때). */
    void setWide (bool w) { wide_ = w; resized(); repaint(); }

    int depth() const { return (int) pages_.size(); }
    juce::String title() const { return pages_.empty() ? juce::String() : pages_.back().title; }
    juce::Component* content() const { return pages_.empty() ? nullptr : pages_.back().content.get(); }
    /** 오른쪽 위 행동 버튼 (시험·단축용). */
    juce::Button& actionButton() { return action_; }
    bool isCompact() const { return getWidth() < 600; }

    /** 시트 판 (화면 안 좌표, 움직임 반영 전). */
    juce::Rectangle<int> panelBounds() const
    {
        const auto maxH = getHeight() - (isCompact() ? theme::space::xl : theme::space::xxl * 2);
        auto wanted = maxH;
        if (auto* sc = dynamic_cast<SheetContent*> (content()))
            wanted = juce::jmin (maxH, sc->preferredHeight (panelWidth()) + theme::size::header);
        else if (auto* form = dynamic_cast<FormList*> (content()))
            wanted = juce::jmin (maxH, form->heightFor (panelWidth()) + theme::size::header);
        wanted = juce::jmax (juce::jmin (maxH, 220), wanted);

        if (isCompact())
            return { 0, getHeight() - wanted, getWidth(), wanted };
        return getLocalBounds().withSizeKeepingCentre (panelWidth(), wanted);
    }

    void paint (juce::Graphics& g) override
    {
        const auto shown = theme::motion::ease (progress_);
        g.fillAll (juce::Colours::black.withAlpha (0.5f * shown));

        auto panel = shownPanel().toFloat();
        // M3: 폰은 아래 시트 (surface container low, 위 모서리 28, 손잡이 32×4),
        // 태블릿은 대화상자 (surface container high, 모서리 28), 제목은 왼쪽 정렬 (Headline small 24 → 22)
        g.setColour (isCompact() ? theme::surfaceLow : theme::surfaceHigh);
        if (isCompact())
        {
            juce::Path p;
            p.addRoundedRectangle (panel.getX(), panel.getY(), panel.getWidth(), panel.getHeight() + theme::corner::sheet,
                                   theme::corner::sheet, theme::corner::sheet, true, true, false, false);
            g.fillPath (p);
            g.setColour (theme::textDim.withAlpha (0.4f));
            g.fillRoundedRectangle (juce::Rectangle<float> (32.0f, 4.0f).withCentre ({ panel.getCentreX(), panel.getY() + 8.0f }), 2.0f);
        }
        else
            g.fillRoundedRectangle (panel, theme::corner::sheet);

        auto header = panel.removeFromTop ((float) theme::size::header);
        g.setColour (theme::text);
        g.setFont (theme::font (theme::type::headline, false));
        auto titleArea = header.withTrimmedLeft ((float) (theme::size::touch + theme::space::m))
                               .withTrimmedRight (action_.isVisible() ? (float) action_.getWidth() + theme::space::m : (float) theme::space::l);
        g.drawText (title(), titleArea.toNearestInt(), juce::Justification::centredLeft, true);
    }

    void resized() override
    {
        auto panel = shownPanel();
        auto header = panel.removeFromTop (theme::size::header);
        const auto left = header.removeFromLeft (theme::size::touch + theme::space::s).withTrimmedLeft (theme::space::xs);
        close_.setBounds (left);
        back_.setBounds (left);
        if (action_.isVisible())
            action_.setBounds (header.removeFromRight (juce::jmax (76, action_.getBestWidthForHeight (theme::size::control) + theme::space::l))
                                   .reduced (theme::space::s, (theme::size::header - theme::size::control) / 2));
        if (auto* c = content())
            place (*c, panel);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        dragStartY_ = -1;
        const auto panel = shownPanel();
        if (! panel.contains (e.getPosition()))
        {
            close(); // 바깥 톡
            return;
        }
        if (e.y < panel.getY() + theme::size::header)
            dragStartY_ = e.y; // 제목줄을 잡으면 아래로 끌어 닫기
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragStartY_ < 0)
            return;
        dragOffset_ = juce::jmax (0, e.y - dragStartY_);
        resized();
        repaint();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (dragStartY_ < 0)
            return;
        dragStartY_ = -1;
        if (dragOffset_ > juce::jmin (120, panelBounds().getHeight() / 4))
            close();
        else
        {
            dragOffset_ = 0;
            resized();
            repaint();
        }
    }

    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k == juce::KeyPress::escapeKey)
        {
            back();
            return true;
        }
        return false;
    }

private:
    struct Page
    {
        juce::String title;
        std::unique_ptr<juce::Component> content;
        juce::String actionText;
        std::function<void()> action;
    };

    /** 내용을 시트 안에 놓는다. 다 안 들어가면 밀어서 보게: 전에는 눕힌 휴대폰에서 아래쪽 단추가 눌려 없어지거나 화면 밖에 있었다 */
    void place (juce::Component& c, juce::Rectangle<int> area)
    {
        const auto needs = [&c] (int width)
        {
            if (auto* form = dynamic_cast<FormList*> (&c))
                return form->heightFor (width);
            auto* sc = dynamic_cast<SheetContent*> (&c);
            return sc != nullptr ? sc->fixedHeight (width) : 0;
        };
        const auto scrolls = needs (area.getWidth()) > area.getHeight();
        scroll_.setVisible (scrolls);
        if (! scrolls)
        {
            if (scroll_.getViewedComponent() == &c)
            {
                scroll_.setViewedComponent (nullptr, false);
                addAndMakeVisible (c);
            }
            c.setBounds (area);
            return;
        }
        const auto width = area.getWidth() - scroll_.getScrollBarThickness();
        c.setSize (width, needs (width));
        if (scroll_.getViewedComponent() != &c)
        {
            keepDragsOfSliders (c);
            scroll_.setViewedComponent (&c, false);
        }
        scroll_.setBounds (area);
    }

    /** 슬라이더를 끄는 동안에는 밀리지 않게 */
    static void keepDragsOfSliders (juce::Component& c)
    {
        if (dynamic_cast<juce::Slider*> (&c) != nullptr)
            c.setViewportIgnoreDragFlag (true);
        for (auto* child : c.getChildren())
            keepDragsOfSliders (*child);
    }

    int panelWidth() const
    {
        if (isCompact())
            return getWidth();
        const auto most = juce::jmin (wide_ ? 1100 : 640, getWidth() - theme::space::xxl * 2);
        if (! wide_)
            if (auto* sc = dynamic_cast<SheetContent*> (content()))
                if (const auto w = sc->preferredWidth(); w > 0)
                    return juce::jlimit (juce::jmin (320, most), most, w);
        return most;
    }

    juce::Rectangle<int> shownPanel() const
    {
        auto p = panelBounds();
        // 열릴 때·닫힐 때 아래에서 올라오고 내려간다 (태블릿은 짧게)
        const auto travel = isCompact() ? p.getHeight() : theme::space::xxl * 2;
        const auto offset = (int) ((1.0f - theme::motion::ease (progress_)) * (float) travel) + dragOffset_;
        return p.translated (0, offset);
    }

    void updateHeader()
    {
        const auto nested = pages_.size() > 1;
        close_.setVisible (! nested);
        back_.setVisible (nested);
        const auto hasAction = ! pages_.empty() && pages_.back().actionText.isNotEmpty();
        action_.setVisible (hasAction);
        if (hasAction)
            action_.setButtonText (pages_.back().actionText);
    }

    void startOpening()
    {
        if (! animationsEnabled())
        {
            progress_ = 1.0f;
            return;
        }
        progress_ = 0.0f;
        progressStart_ = 0.0f;
        startMs_ = juce::Time::getMillisecondCounterHiRes();
        startTimerHz (120);
    }

    void timerCallback() override
    {
        const auto t = (float) ((juce::Time::getMillisecondCounterHiRes() - startMs_) / theme::motion::normal);
        if (closing_)
            progress_ = juce::jmax (0.0f, progressStart_ * (1.0f - t));
        else
            progress_ = juce::jmin (1.0f, t);

        resized();
        repaint();

        if (closing_ && progress_ <= 0.0f)
        {
            stopTimer();
            finishClose();
        }
        else if (! closing_ && progress_ >= 1.0f)
            stopTimer();
    }

    void finishClose()
    {
        if (onClose)
            onClose();
    }

    std::vector<Page> pages_;
    juce::Viewport scroll_; // 내용이 시트보다 길 때만
    IconButton close_ { u8 ("닫기"), icons::Kind::close }, back_ { u8 ("뒤로"), icons::Kind::back };
    juce::TextButton action_;
    float progress_ = 1.0f, progressStart_ = 1.0f;
    double startMs_ = 0.0;
    bool closing_ = false, wide_ = false;
    int dragStartY_ = -1, dragOffset_ = 0;
};

inline void sheetContentChanged (juce::Component& content)
{
    if (auto* sheet = content.findParentComponentOfClass<Sheet>())
    {
        sheet->resized();
        sheet->repaint();
    }
}

/** 내용을 위아래로 밀 수 있게 감싼다 (폼이 시트보다 길 때). */
class Scroller : public juce::Component, public SheetContent
{
public:
    explicit Scroller (std::unique_ptr<FormList> form) : form_ (std::move (form))
    {
        view_.setViewedComponent (form_.get(), false);
        view_.setScrollBarsShown (true, false);
        view_.setScrollOnDragMode (juce::Viewport::ScrollOnDragMode::all);
        view_.setScrollBarThickness (6);
        addAndMakeVisible (view_);
    }

    FormList& form() { return *form_; }
    int preferredHeight (int width) override { return form_->heightFor (width); }

    void resized() override
    {
        view_.setBounds (getLocalBounds());
        const auto w = getWidth() - (form_->heightFor (getWidth()) > getHeight() ? 6 : 0);
        form_->setBounds (0, 0, w, form_->heightFor (w));
    }

private:
    std::unique_ptr<FormList> form_;
    juce::Viewport view_;
};

} // namespace pd::ui
