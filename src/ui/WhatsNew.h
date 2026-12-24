#pragma once

#include "BinaryData.h"
#include "Components.h"
#include "Version.h"

namespace pd
{

/** 판마다 바뀐 점. docs/RELEASE_NOTES.md 를 앱에 그대로 넣어 두고 읽는다:
    "## 번호", 그 아래 첫 줄은 한 문장, "- " 줄들은 바뀐 것 하나씩 ("**첫머리.** 나머지"). */
namespace releasenotes
{
    struct Item { juce::String lead, text; };
    struct Version { juce::String number, headline; std::vector<Item> items; };

    inline std::vector<Version> parse (const juce::String& markdown)
    {
        std::vector<Version> all;
        for (auto line : juce::StringArray::fromLines (markdown))
        {
            line = line.trim();
            if (line.startsWith ("## "))
                all.push_back ({ line.substring (3).trim(), {}, {} });
            else if (all.empty() || line.isEmpty())
                continue; // 맨 위의 설명
            else if (line.startsWith ("- "))
            {
                line = line.substring (2).trim();
                Item item;
                if (line.startsWith ("**"))
                {
                    item.lead = line.substring (2).upToFirstOccurrenceOf ("**", false, false).trim();
                    line = line.substring (2).fromFirstOccurrenceOf ("**", false, false).trim();
                    // "**따라 하기**가 생겼어요": 첫머리가 문장이 아니면 한 문장으로 잇는다
                    if (! item.lead.endsWithChar ('.'))
                    {
                        line = item.lead + line;
                        item.lead.clear();
                    }
                }
                item.text = line.replace ("**", "");
                all.back().items.push_back (std::move (item));
            }
            else if (all.back().headline.isEmpty())
                all.back().headline = line;
        }
        return all;
    }

    inline const std::vector<Version>& all()
    {
        static const auto notes = parse (juce::String::fromUTF8 (BinaryData::RELEASE_NOTES_md, BinaryData::RELEASE_NOTES_mdSize));
        return notes;
    }
}

/** 새로워진 점 (시트 안 내용): 새 판부터 차례로. */
class WhatsNewPage : public juce::Component, public ui::SheetContent
{
public:
    WhatsNewPage()
    {
        view_.setViewedComponent (&list_, false);
        view_.setScrollBarsShown (true, false);
        view_.setScrollOnDragMode (juce::Viewport::ScrollOnDragMode::all);
        view_.setScrollBarThickness (6);
        addAndMakeVisible (view_);
    }

    int preferredHeight (int width) override { return list_.heightFor (width - 6); }

    void resized() override
    {
        view_.setBounds (getLocalBounds());
        const auto w = getWidth() - 6;
        list_.setSize (w, list_.heightFor (w));
    }

    juce::Viewport& viewport() { return view_; }

private:
    struct List : juce::Component
    {
        List() { setTitle (ui::u8 ("새로워진 점")); }

        int heightFor (int width)
        {
            if (width == width_)
                return height_;
            width_ = width;
            blocks_.clear();
            spoken_.clear();
            const auto left = (float) theme::space::l, right = (float) (width - theme::space::l);
            const auto indent = 14.0f;
            auto y = 0.0f;
            const auto add = [&] (juce::AttributedString text, float x, float gapAbove, bool dot)
            {
                text.setLineSpacing (3.0f);
                Block b;
                b.text.createLayout (text, juce::jmax (40.0f, right - x));
                y += gapAbove;
                b.area = { x, y, juce::jmax (40.0f, right - x), b.text.getHeight() };
                b.dot = dot;
                y += b.text.getHeight();
                spoken_ << text.getText() << "\n";
                blocks_.push_back (std::move (b));
            };
            const auto one = [] (const juce::String& s, juce::Font f, juce::Colour c)
            {
                juce::AttributedString a;
                a.append (s, f, c);
                return a;
            };
            for (const auto& v : releasenotes::all())
            {
                add (one (v.number, theme::font (theme::type::label, true), theme::primary), left, y > 0.0f ? (float) theme::space::xxl : 4.0f, false);
                add (one (v.headline, theme::font (theme::type::title, true), theme::text), left, (float) theme::space::xs, false);
                for (const auto& item : v.items)
                {
                    juce::AttributedString a;
                    if (item.lead.isNotEmpty())
                        a.append (item.lead + " ", theme::font (theme::type::body, true), theme::text);
                    a.append (item.text, theme::font (theme::type::body), theme::textDim);
                    add (std::move (a), left + indent, (float) theme::space::m, true);
                }
            }
            height_ = juce::roundToInt (y) + theme::space::xl;
            return height_;
        }

        void paint (juce::Graphics& g) override
        {
            const auto clip = g.getClipBounds().toFloat();
            for (const auto& b : blocks_)
            {
                if (! b.area.expanded (4.0f).intersects (clip))
                    continue;
                b.text.draw (g, b.area);
                if (b.dot)
                {
                    g.setColour (theme::textDim);
                    g.fillEllipse (juce::Rectangle<float> (4.0f, 4.0f).withCentre ({ b.area.getX() - 10.0f, b.area.getY() + theme::type::body * 0.62f }));
                }
            }
        }

        std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
        {
            setDescription (spoken_);
            return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::staticText);
        }

    private:
        struct Block { juce::TextLayout text; juce::Rectangle<float> area; bool dot = false; };
        std::vector<Block> blocks_;
        juce::String spoken_;
        int width_ = -1, height_ = 0;
    };

    List list_;
    juce::Viewport view_;
};

} // namespace pd
