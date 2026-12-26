#pragma once

#include "../ui/MainComponent.h"
#include <cxxabi.h>
#include <typeinfo>

namespace pd::test
{

/** 화면을 그려 보면서 말줄임표(…)로 잘린 글자가 어디에 있는지 적는다. 그림 수백 장을 눈으로 훑지 않아도 된다. */
class CutTextFinder : public juce::LowLevelGraphicsSoftwareRenderer
{
    using Base = juce::LowLevelGraphicsSoftwareRenderer;

public:
    explicit CutTextFinder (const juce::Image& image) : Base (image) {}

    void setOrigin (juce::Point<int> o) override
    {
        now_ = juce::AffineTransform::translation (o.toFloat()).followedBy (now_);
        Base::setOrigin (o);
    }

    void addTransform (const juce::AffineTransform& t) override
    {
        now_ = t.followedBy (now_);
        Base::addTransform (t);
    }

    void saveState() override
    {
        stack_.push_back (now_);
        Base::saveState();
    }

    void restoreState() override
    {
        if (! stack_.empty())
        {
            now_ = stack_.back();
            stack_.pop_back();
        }
        Base::restoreState();
    }

    void drawGlyphs (juce::Span<const uint16_t> glyphs, juce::Span<const juce::Point<float>> positions, const juce::AffineTransform& t) override
    {
        if (const auto face = getFont().getTypefacePtr())
            if (const auto dots = face->getNominalGlyphForCodepoint (0x2026))
                for (size_t i = 0; i < glyphs.size(); ++i)
                    if (glyphs[i] == (uint16_t) *dots)
                        spots.push_back (positions[i].transformedBy (t).transformedBy (now_));
        Base::drawGlyphs (glyphs, positions, t);
    }

    std::vector<juce::Point<float>> spots;

private:
    juce::AffineTransform now_;
    std::vector<juce::AffineTransform> stack_;
};

inline juce::String typeName (const juce::Component& c)
{
    int status = 0;
    char* text = abi::__cxa_demangle (typeid (c).name(), nullptr, nullptr, &status);
    const juce::String name (status == 0 ? text : typeid (c).name());
    std::free (text);
    return name.replace ("pd::", "").replace ("juce::", "");
}

/** root 를 image 에 그리고, 잘린 글자마다 '어디의 무엇' 을 한 줄씩 돌려준다 */
inline juce::StringArray drawAndFindCutText (juce::Component& root, juce::Image& image)
{
    juce::StringArray out;
    CutTextFinder finder (image);
    {
        juce::Graphics g (finder);
        root.paintEntireComponent (g, true);
    }
    for (const auto& p : finder.spots)
    {
        const auto at = p.toInt();
        auto* c = root.getComponentAt (at);
        if (c == nullptr)
            continue;
        // 겹침 화면이 떠 있으면 그 아래에 어둡게 비치는 것은 세지 않는다
        if (auto* sheet = dynamic_cast<ui::Sheet*> (c); sheet != nullptr && ! sheet->panelBounds().contains (sheet->getLocalPoint (&root, at)))
            continue;
        // 위나 아래가 가려진 트랙 헤더 (스크롤하던 자리) 는 한 줄로 줄어 있다
        if (auto* header = c->findParentComponentOfClass<TrackHeader>(); dynamic_cast<TrackHeader*> (c) != nullptr || header != nullptr)
            if ((header != nullptr ? header : dynamic_cast<TrackHeader*> (c))->getHeight() < 56)
                continue;
        juce::String text = c->getName();
        if (auto* b = dynamic_cast<juce::Button*> (c))
            text = b->getButtonText().isNotEmpty() ? b->getButtonText() : b->getName();
        else if (auto* l = dynamic_cast<juce::Label*> (c))
            text = l->getText();
        if (text.containsChar ((juce::juce_wchar) 0x2026)) // '새 버스…' 처럼 원래 붙은 것
            continue;
        out.add (typeName (*c) + " '" + text.replaceCharacters ("\r\n", "  ").substring (0, 60) + "' " + at.toString());
    }
    return out;
}

/** 보이는 것이 부모 밖으로 삐져나갔는지 (스크롤하는 영역 안쪽과 플러그인 자체 화면은 뺀다) */
inline void outside (juce::Component& parent, juce::StringArray& bad)
{
    if (dynamic_cast<juce::Viewport*> (&parent) != nullptr || dynamic_cast<EmbeddedEditorHolder*> (&parent) != nullptr
        || dynamic_cast<ArrangeView*> (&parent) != nullptr) // 트랙 헤더는 스크롤로 위아래로 나간다
        return;
    for (auto* c : parent.getChildren())
    {
        if (! c->isVisible() || c->getWidth() <= 0 || dynamic_cast<ui::TouchMargin*> (c) != nullptr)
            continue;
        if (! parent.getLocalBounds().expanded (1).contains (c->getBounds()))
            bad.addIfNotAlreadyThere (typeName (*c).substring (0, 40) + "/" + c->getName() + " " + c->getBounds().toString());
        outside (*c, bad);
    }
}

/** 자리가 모자라 몇 픽셀로 눌린 단추 (누를 수도 알아볼 수도 없다) */
inline void squeezed (juce::Component& parent, juce::StringArray& bad)
{
    if (dynamic_cast<EmbeddedEditorHolder*> (&parent) != nullptr || parent.getLocalBounds().isEmpty() // 다 덮인 영역 (피아노 롤이 화면을 다 쓸 때의 트랙)
        || (dynamic_cast<TrackHeader*> (&parent) != nullptr && parent.getHeight() < 56)) // 스크롤로 반쯤 가려진 트랙 헤더
        return;
    for (auto* c : parent.getChildren())
    {
        if (! c->isVisible())
            continue;
        if (auto* b = dynamic_cast<juce::Button*> (c); b != nullptr && (b->getWidth() < 28 || b->getHeight() < 24))
            bad.addIfNotAlreadyThere ("squeezed " + (b->getName().isNotEmpty() ? b->getName() : b->getButtonText()) + " " + juce::String (b->getWidth()) + "x" + juce::String (b->getHeight()));
        squeezed (*c, bad);
    }
}

/** 글자가 줄임표로 잘린 고르기 칸 (세운 휴대폰에서 '오실레이터' 가 '오…' 로 보였다) */
inline void cutChoices (juce::Component& parent, juce::StringArray& bad)
{
    for (auto* c : parent.getChildren())
    {
        if (! c->isVisible() || c->getBounds().isEmpty())
            continue;
        if (auto* s = dynamic_cast<ui::Segmented*> (c); s != nullptr && s->cutText().isNotEmpty())
            bad.addIfNotAlreadyThere ("cut choice '" + s->cutText() + "' in " + juce::String (s->getWidth()) + "x" + juce::String (s->getHeight()));
        cutChoices (*c, bad);
    }
}

/** 몇 픽셀만 밀리는 방향이 있는 영역: 스크롤 막대가 자리를 먹은 만큼 내용이 넘쳐 다른 쪽 막대까지 뜨고, 밀 때 옆으로도 흔들린다 */
inline void barelyScrolls (juce::Component& parent, juce::StringArray& bad)
{
    if (dynamic_cast<EmbeddedEditorHolder*> (&parent) != nullptr || dynamic_cast<juce::TextEditor*> (&parent) != nullptr)
        return;
    for (auto* c : parent.getChildren())
    {
        if (! c->isVisible())
            continue;
        if (auto* v = dynamic_cast<juce::Viewport*> (c); v != nullptr && v->getViewedComponent() != nullptr && ! v->getBounds().isEmpty())
        {
            const auto x = v->getViewedComponent()->getWidth() - v->getMaximumVisibleWidth(), y = v->getViewedComponent()->getHeight() - v->getMaximumVisibleHeight();
            const auto hair = [] (int over) { return over > 0 && over <= 16; };
            if ((hair (x) && v->isVerticalScrollBarShown()) || (hair (y) && v->isHorizontalScrollBarShown()))
                bad.addIfNotAlreadyThere ("scrolls by a hair " + typeName (*v->getViewedComponent()).substring (0, 40) + " " + juce::String (x) + "," + juce::String (y));
        }
        barelyScrolls (*c, bad);
    }
}

} // namespace pd::test
