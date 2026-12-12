#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "Theme.h"
#include "Haptics.h"

/** 샘플 끌어다 놓기: 샘플 목록(내 샘플·Splice 받은 샘플)의 줄을 잡아 트랙 화면에 놓으면 그 트랙·그 박자에 들어간다.
    Splice 데스크톱 앱의 작은 창 → DAW 끌어 놓기와 같은 흐름을 앱 안에서. */
namespace pd::sampledrag
{
inline const juce::String prefix { "pulse-sample:" };

inline juce::var describe (const juce::File& f) { return prefix + f.getFullPathName(); }

/** 브라우저 목록의 줄(악기·이펙트·프리셋)을 끌 때: "pulse-row:<줄 번호>:<이름>" */
inline const juce::String rowPrefix { "pulse-row:" };
inline juce::var describeRow (int row, const juce::String& title) { return rowPrefix + juce::String (row) + ":" + title; }
inline bool isRow (const juce::var& d) { return d.toString().startsWith (rowPrefix); }
inline int rowIndexOf (const juce::var& d) { return d.toString().substring (rowPrefix.length()).upToFirstOccurrenceOf (":", false, false).getIntValue(); }
inline juce::String rowTitleOf (const juce::var& d) { return d.toString().substring (rowPrefix.length()).fromFirstOccurrenceOf (":", false, false); }

inline bool isSample (const juce::var& description) { return description.toString().startsWith (prefix); }

inline juce::File fileFrom (const juce::var& description)
{
    return isSample (description) ? juce::File (description.toString().substring (prefix.length())) : juce::File();
}

/** 끄는 동안 손가락 옆에 따라다니는 알약 (샘플 이름). */
inline juce::Image pill (const juce::String& name)
{
    const auto font = theme::font (theme::type::label, true);
    const auto w = juce::jlimit (120, 320, (int) juce::GlyphArrangement::getStringWidth (font, name) + 48);
    const auto h = 36;
    juce::Image img (juce::Image::ARGB, w, h, true);
    juce::Graphics g (img);
    auto r = juce::Rectangle<float> (0.0f, 0.0f, (float) w, (float) h).reduced (1.0f);
    g.setColour (theme::primaryContainer.withAlpha (0.95f));
    g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
    g.setColour (theme::onPrimaryContainer);
    // 파형 모양 작은 표시
    for (int i = 0; i < 4; ++i)
    {
        const auto bh = (float) (6 + (i % 2) * 8);
        g.fillRoundedRectangle (14.0f + (float) i * 4.0f, (float) h * 0.5f - bh * 0.5f, 2.0f, bh, 1.0f);
    }
    g.setFont (font);
    g.drawText (name, r.withTrimmedLeft (38.0f).withTrimmedRight (12.0f), juce::Justification::centredLeft, true);
    return img;
}

/** 목록의 줄을 끌기 시작하게 한다.
    - 마우스: 6px 넘게 움직이면 바로.
    - 손가락: 옆으로 밀거나(세로 스크롤과 구분), 0.3초 누른 뒤 움직이면. 끄는 동안은 목록이 스크롤되지 않는다. */
class ListDragStarter : private juce::MouseListener
{
public:
    ListDragStarter (juce::ListBox& list, std::function<juce::File (int row)> fileAt)
        : list_ (list), fileAt_ (std::move (fileAt))
    {
        list_.addMouseListener (this, true);
    }

    /** 파일이 아닌 줄을 끄는 목록 (브라우저의 악기·이펙트): 끌 수 없는 줄은 빈 이름을 돌려준다. */
    struct Item { juce::var description; juce::String name; };
    ListDragStarter (juce::ListBox& list, std::function<Item (int row)> itemAt)
        : list_ (list), itemAt_ (std::move (itemAt))
    {
        list_.addMouseListener (this, true);
    }

    ~ListDragStarter() override { list_.removeMouseListener (this); }

    bool dragging() const { return started_; }

    /** 줄 하나 끌기를 시작한다 (시험에서도 쓴다). 끌 수 있는 곳이 없으면 false. */
    bool start (int row)
    {
        const auto file = fileAt_ != nullptr ? fileAt_ (row) : juce::File();
        const auto item = itemAt_ != nullptr ? itemAt_ (row) : Item { describe (file), file.existsAsFile() ? file.getFileNameWithoutExtension() : juce::String() };
        auto* container = juce::DragAndDropContainer::findParentDragContainerFor (&list_);
        if (item.name.isEmpty() || container == nullptr)
            return false;
        started_ = true;
        if (auto* vp = list_.getViewport())
        {
            previousMode_ = vp->getScrollOnDragMode();
            vp->setScrollOnDragMode (juce::Viewport::ScrollOnDragMode::never);
        }
        haptics::click();
        const auto image = pill (item.name);
        container->startDragging (item.description, &list_, juce::ScaledImage (image), false,
                                  new juce::Point<int> (-image.getWidth() / 2, -image.getHeight() - 18));
        return true;
    }

private:
    void mouseDown (const juce::MouseEvent& e) override
    {
        started_ = decided_ = false;
        row_ = list_.getRowContainingPosition (e.getEventRelativeTo (&list_).x, e.getEventRelativeTo (&list_).y);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (started_ || decided_ || row_ < 0)
            return;
        const auto d = e.getOffsetFromDragStart();
        if (d.getDistanceFromOrigin() <= 8)
            return;
        // 처음 움직이기 시작한 순간에 한 번만 정한다: 끌기인지 목록 스크롤인지 (스크롤 도중에 끌기로 바뀌지 않게)
        decided_ = true;
        const auto touch = e.source.isTouch();
        const auto sideways = std::abs (d.x) > 2 * std::abs (d.y);
        const auto held = e.getLengthOfMousePress() >= 400;
        if (! touch || sideways || held)
            start (row_);
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        row_ = -1;
        if (started_)
            if (auto* vp = list_.getViewport())
                vp->setScrollOnDragMode (previousMode_);
        started_ = false;
    }

    juce::ListBox& list_;
    std::function<juce::File (int)> fileAt_;
    std::function<Item (int)> itemAt_;
    int row_ = -1;
    bool started_ = false, decided_ = false;
    juce::Viewport::ScrollOnDragMode previousMode_ = juce::Viewport::ScrollOnDragMode::nonHover;
};
}
