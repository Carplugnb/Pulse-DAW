#pragma once
#include "Components.h"
#include "Icons.h"
#include "MenuRoute.h"

namespace pd::ui
{

/** 길게 누르기 메뉴를 큰 줄로 보여 주는 세부 창의 한 페이지 (juce::PopupMenu 를 그대로 읽는다).
    줄 하나 = 손가락 크기(52dp). 하위 메뉴는 시트 안의 다음 페이지로, 지우기 같은 항목은 빨간 글자.
    항목을 누르면 창을 닫고 그 항목의 동작을 한다 (그 동작이 또 메뉴를 열면 그것도 세부 창으로). */
class MenuSheetPage : public juce::Component, public SheetContent
{
public:
    static constexpr int rowHeight = 48; // M3 목록 한 줄 (손가락 44dp 넘게)

    MenuSheetPage (Sheet& sheet, const juce::PopupMenu& menu) : sheet_ (sheet)
    {
        setName ("MenuSheetPage");
        addAndMakeVisible (viewport_);
        viewport_.setViewedComponent (&list_, false);
        viewport_.setScrollBarsShown (true, false);
        viewport_.setScrollBarThickness (6);
        viewport_.setScrollOnDragMode (juce::Viewport::ScrollOnDragMode::all);

        // 머리글이 하나뿐이면 그것이 창 제목 (리전 이름 등). 여럿이면 다 칸 머리글로 두고 제목은 부른 쪽이 정한 것
        int headerCount = 0;
        for (juce::PopupMenu::MenuItemIterator count (menu); count.next();)
            headerCount += count.getItem().isSectionHeader ? 1 : 0;
        for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
        {
            const auto& item = it.getItem();
            if (item.isSectionHeader)
            {
                if (headerCount == 1 && title_.isEmpty() && rows_.isEmpty() && headers_.isEmpty())
                    title_ = item.text; // 맨 위 머리글은 창 제목으로
                else
                    addHeader (item.text);
                continue;
            }
            if (item.isSeparator)
            {
                gaps_.add (contentHeight_);
                contentHeight_ += 13;
                continue;
            }
            auto* row = rows_.add (new Row (*this, item));
            row->setBounds (0, contentHeight_, 10, rowHeight);
            list_.addAndMakeVisible (row);
            contentHeight_ += rowHeight;
        }
        contentHeight_ += 8;
    }

    /** 창 제목으로 쓸 맨 위 머리글 (없으면 빈 문자열). */
    const juce::String& title() const { return title_; }
    int numRows() const { return rows_.size(); }
    juce::Button* row (int i) const { return rows_[i]; }

    int preferredHeight (int) override { return contentHeight_; }

    /** 가장 긴 항목 + 여백만큼만 (제목도 들어가게). 직접 그린 항목이 있으면 기본 너비. */
    int preferredWidth() override
    {
        const auto body = theme::font (theme::type::body, false);
        const auto titleW = juce::GlyphArrangement::getStringWidth (theme::font (theme::type::headline, false), title_.isNotEmpty() ? title_ : sheet_.title())
                            + (float) (theme::size::touch + theme::space::m + theme::space::l);
        float widest = 0.0f;
        for (auto* r : rows_)
        {
            if (r->hasCustom())
                return 0;
            widest = juce::jmax (widest, juce::GlyphArrangement::getStringWidth (body, r->getButtonText()) + (float) r->extraWidth());
        }
        for (auto* h : headers_)
            widest = juce::jmax (widest, juce::GlyphArrangement::getStringWidth (theme::font (theme::type::label, true), h->getName()));
        return juce::jmax (juce::roundToInt (titleW), juce::roundToInt (widest) + theme::space::l + theme::space::m + 8 /* 스크롤 막대 */ + 24 /* 숨 쉴 자리 */);
    }

    void resized() override
    {
        viewport_.setBounds (getLocalBounds());
        const auto w = getWidth() - (contentHeight_ > getHeight() ? viewport_.getScrollBarThickness() : 0);
        list_.setSize (w, contentHeight_);
        for (auto* r : rows_)
            r->setBounds (r->getBounds().withWidth (w));
        for (auto* h : headers_)
            h->setBounds (h->getBounds().withWidth (w));
    }

private:
    class List : public juce::Component
    {
    public:
        explicit List (MenuSheetPage& o) : owner_ (o) {}
        void paint (juce::Graphics& g) override
        {
            g.setColour (theme::lineStrong.withAlpha (0.5f));
            for (auto y : owner_.gaps_)
                g.fillRect (theme::space::l, y + 6, getWidth() - theme::space::l * 2, 1);
        }
    private:
        MenuSheetPage& owner_;
    };

    class Header : public juce::Component
    {
    public:
        explicit Header (const juce::String& t) : text_ (t) { setName (t); setInterceptsMouseClicks (false, false); }
        void paint (juce::Graphics& g) override
        {
            g.setColour (theme::textDim);
            g.setFont (theme::font (theme::type::label, true));
            g.drawText (text_, getLocalBounds().withTrimmedLeft (theme::space::l).withTrimmedBottom (4), juce::Justification::bottomLeft, true);
        }
    private:
        juce::String text_;
    };

    class Row : public juce::Button
    {
    public:
        Row (MenuSheetPage& owner, const juce::PopupMenu::Item& item)
            : juce::Button (item.text), owner_ (owner), item_ (item)
        {
            setButtonText (item.text);
            setEnabled (item.isEnabled);
            setTitle (item.text);
            destructive_ = item.text.contains (juce::String::fromUTF8 ("삭제")) || item.text.contains (juce::String::fromUTF8 ("지우기"))
                           || item.text.startsWith (juce::String::fromUTF8 ("빼기"));
            if (item.customComponent != nullptr)
            {
                custom_ = item.customComponent;
                addAndMakeVisible (custom_.get());
                custom_->setInterceptsMouseClicks (false, false);
            }
            onClick = [this] { owner_.activate (item_); };
        }

        void resized() override
        {
            if (custom_ != nullptr)
                custom_->setBounds (getLocalBounds().reduced (theme::space::m, 4).withTrimmedRight (item_.subMenu != nullptr ? 28 : 0));
        }

        void paintButton (juce::Graphics& g, bool over, bool down) override
        {
            auto r = getLocalBounds().reduced (theme::space::s, 2).toFloat();
            if (down || over)
            {
                g.setColour (theme::raisedHi.withAlpha (down ? 0.9f : 0.5f));
                g.fillRoundedRectangle (r, theme::corner::chip);
            }
            if (custom_ != nullptr)
                return;
            auto area = getLocalBounds().withTrimmedLeft (theme::space::l).withTrimmedRight (theme::space::m);
            const auto colour = ! isEnabled() ? theme::textDim.withAlpha (0.6f) : destructive_ ? theme::red : theme::text;
            if (item_.subMenu != nullptr)
                icons::draw (g, icons::Kind::chevronRight, area.removeFromRight (24).withSizeKeepingCentre (20, 20).toFloat(), theme::textDim);
            if (item_.isTicked)
            {
                auto box = area.removeFromRight (28).withSizeKeepingCentre (18, 18).toFloat();
                juce::Path tick;
                tick.startNewSubPath (box.getX() + 2.0f, box.getCentreY());
                tick.lineTo (box.getX() + 7.0f, box.getBottom() - 3.0f);
                tick.lineTo (box.getRight() - 1.0f, box.getY() + 3.0f);
                g.setColour (theme::primary);
                g.strokePath (tick, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }
            g.setColour (colour);
            g.setFont (theme::font (theme::type::body, false));
            g.drawFittedText (item_.text, area, juce::Justification::centredLeft, 2, 0.8f);
        }

        bool hasCustom() const { return custom_ != nullptr; }
        /** 글자 말고 오른쪽에 그리는 것 (하위 메뉴 화살표 · 체크) 몫. */
        int extraWidth() const { return (item_.subMenu != nullptr ? 24 : 0) + (item_.isTicked ? 28 : 0); }

    private:
        MenuSheetPage& owner_;
        juce::PopupMenu::Item item_;
        juce::ReferenceCountedObjectPtr<juce::PopupMenu::CustomComponent> custom_;
        bool destructive_ = false;
    };

    void addHeader (const juce::String& text)
    {
        auto* h = headers_.add (new Header (text));
        h->setBounds (0, contentHeight_, 10, 34);
        list_.addAndMakeVisible (h);
        contentHeight_ += 34;
    }

    void activate (const juce::PopupMenu::Item& item)
    {
        if (! item.isEnabled)
            return;
        if (item.subMenu != nullptr)
        {
            auto page = std::make_unique<MenuSheetPage> (sheet_, *item.subMenu);
            sheet_.push (item.text, std::move (page));
            return;
        }
        auto action = item.action;
        sheet_.close();
        if (action)
            juce::MessageManager::callAsync ([action]
            {
                const MenuRoute::ScopedTouch touch; // 이 동작이 또 메뉴를 열면 그것도 세부 창으로
                action();
            });
    }

    Sheet& sheet_;
    juce::Viewport viewport_;
    List list_ { *this };
    juce::OwnedArray<Row> rows_;
    juce::OwnedArray<Header> headers_;
    juce::Array<int> gaps_;
    juce::String title_;
    int contentHeight_ = 4;
};

/** 메뉴를 세부 창으로 만든다. 제목은 메뉴 맨 위 머리글, 없으면 fallbackTitle. */
inline std::unique_ptr<Sheet> makeMenuSheet (const juce::PopupMenu& menu, const juce::String& fallbackTitle)
{
    juce::String title = fallbackTitle;
    for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
    {
        if (it.getItem().isSectionHeader)
            title = it.getItem().text;
        break; // 맨 위 항목만 본다
    }
    auto sheet = std::make_unique<Sheet> (title, nullptr);
    sheet->setContent (std::make_unique<MenuSheetPage> (*sheet, menu));
    sheet->setName ("MenuSheet");
    return sheet;
}

} // namespace pd::ui
