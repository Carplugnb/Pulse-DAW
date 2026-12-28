#pragma once

#include "BinaryData.h"
#include "Components.h"

namespace pd
{

/** 글 하나를 그대로 보여 주는 페이지 (시트 안 내용): 라이선스 전문 · 성능 기록. */
class TextPage : public juce::Component, public ui::SheetContent
{
public:
    explicit TextPage (const juce::String& text)
    {
        text_.setMultiLine (true);
        text_.setReadOnly (true);
        text_.setScrollbarsShown (true);
        text_.setCaretVisible (false);
        text_.setFont (theme::font (theme::type::label));
        text_.setColour (juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
        text_.setText (text, false);
        addAndMakeVisible (text_);
    }

    int preferredHeight (int) override { return 460; }
    juce::String text() const { return text_.getText(); }
    void resized() override { text_.setBounds (getLocalBounds().reduced (theme::space::l, theme::space::m)); }

private:
    juce::TextEditor text_;
};

/** 앱에 든 다른 사람들의 작업. tools/parts.py 가 실제로 컴파일된 파일을 보고 만든 목록(resources/licences/<판>/licences.json)을 그대로 읽는다. */
namespace licences
{
    struct Part
    {
        juce::String name, by, licence, url, note, links;
        std::vector<int> texts;
    };
    struct Group
    {
        juce::String title, note;
        std::vector<Part> parts;
    };
    struct All
    {
        juce::String intro;
        std::vector<Group> groups;
        juce::StringArray texts;

        /** 이 부품의 자세한 글: 만든 이 · 주소 · 덧붙임 · 전문 */
        juce::String about (const Part& p) const
        {
            juce::String s;
            s << p.name << "\n" << p.licence << (p.by.isNotEmpty() ? juce::String::fromUTF8 (" · ") + p.by : juce::String()) << "\n";
            for (auto* more : { &p.url, &p.note, &p.links })
                if (more->isNotEmpty())
                    s << *more << "\n";
            for (auto t : p.texts)
                s << "\n" << texts[t] << "\n";
            return s;
        }
    };

    inline const All& all()
    {
        static const All loaded = []
        {
            All a;
            const auto json = juce::JSON::parse (juce::String::fromUTF8 (BinaryData::licences_json, BinaryData::licences_jsonSize));
            a.intro = json["intro"].toString();
            if (auto* texts = json["texts"].getArray())
                for (const auto& t : *texts)
                    a.texts.add (t.toString());
            if (auto* groups = json["groups"].getArray())
                for (const auto& g : *groups)
                {
                    Group group { g["title"].toString(), g["note"].toString(), {} };
                    if (auto* parts = g["parts"].getArray())
                        for (const auto& p : *parts)
                        {
                            Part part { p["name"].toString(), p["by"].toString(), p["licence"].toString(), p["url"].toString(), p["note"].toString(), {}, {} };
                            if (auto* links = p["links"].getArray())
                                for (const auto& l : *links)
                                    part.links << (part.links.isEmpty() ? "" : "\n") << l.toString();
                            if (auto* ids = p["texts"].getArray())
                                for (const auto& i : *ids)
                                    if (juce::isPositiveAndBelow ((int) i, a.texts.size()))
                                        part.texts.push_back ((int) i);
                            group.parts.push_back (std::move (part));
                        }
                    a.groups.push_back (std::move (group));
                }
            return a;
        }();
        return loaded;
    }
}

/** 오픈소스 라이선스 (시트 안 내용): 한 줄에 하나, 톡 → 전문. */
class LicensesPage : public juce::Component, public ui::SheetContent, private juce::ListBoxModel
{
public:
    explicit LicensesPage (ui::Sheet& sheet) : sheet_ (sheet)
    {
        const auto& all = licences::all();
        rows_.push_back ({ nullptr, all.intro, true });
        for (const auto& g : all.groups)
        {
            rows_.push_back ({ nullptr, g.title + (g.note.isNotEmpty() ? "\n" + g.note : juce::String()), false });
            for (const auto& p : g.parts)
                rows_.push_back ({ &p, {}, false });
        }
        list_.setModel (this);
        list_.setRowHeight (rowHeight);
        list_.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
        list_.getViewport()->setScrollBarThickness (6);
        list_.getViewport()->setScrollOnDragMode (juce::Viewport::ScrollOnDragMode::all);
        addAndMakeVisible (list_);
    }

    int preferredHeight (int) override { return 560; }
    void resized() override { list_.setBounds (getLocalBounds()); }
    int numParts() const { return (int) std::count_if (rows_.begin(), rows_.end(), [] (const Row& r) { return r.part != nullptr; }); }

private:
    static constexpr int rowHeight = 56;
    struct Row
    {
        const licences::Part* part;
        juce::String text;
        bool intro;
    };

    int getNumRows() override { return (int) rows_.size(); }
    juce::String getNameForRow (int row) override
    {
        const auto& r = rows_[(size_t) row];
        return r.part != nullptr ? r.part->name + ", " + r.part->licence : r.text;
    }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool) override
    {
        const auto& r = rows_[(size_t) row];
        auto area = juce::Rectangle<int> (0, 0, w, h).reduced (theme::space::l, 6);
        if (r.part == nullptr)
        {
            const auto title = r.text.upToFirstOccurrenceOf ("\n", false, false), rest = r.text.fromFirstOccurrenceOf ("\n", false, false);
            if (! r.intro)
            {
                g.setColour (theme::primary);
                g.setFont (theme::font (theme::type::label, true));
                g.drawText (title, rest.isEmpty() ? area.removeFromBottom (20) : area.removeFromTop (18), juce::Justification::centredLeft);
                if (rest.isEmpty())
                    return;
            }
            g.setColour (theme::textDim);
            g.setFont (theme::small (theme::type::caption));
            g.drawFittedText (r.intro ? r.text : rest, area, juce::Justification::centredLeft, 3, 0.8f);
            return;
        }
        g.setColour (theme::textDim);
        g.setFont (theme::small (theme::type::label));
        const auto licence = juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), r.part->licence);
        g.drawText (r.part->licence, area.removeFromRight (juce::jmin (licence + 4, area.getWidth() / 2)), juce::Justification::centredRight);
        area.removeFromRight (theme::space::m);
        g.setColour (theme::text);
        g.setFont (theme::font (theme::type::body));
        g.drawText (r.part->name, r.part->by.isNotEmpty() ? area.removeFromTop (24) : area, juce::Justification::centredLeft);
        if (r.part->by.isNotEmpty())
        {
            g.setColour (theme::textDim);
            g.setFont (theme::small (theme::type::caption));
            g.drawText (r.part->by, area, juce::Justification::centredLeft);
        }
    }
    void listBoxItemClicked (int row, const juce::MouseEvent&) override
    {
        if (const auto* p = rows_[(size_t) row].part)
            sheet_.push (p->name, std::make_unique<TextPage> (licences::all().about (*p)));
    }

    ui::Sheet& sheet_;
    std::vector<Row> rows_;
    juce::ListBox list_;
};

} // namespace pd
