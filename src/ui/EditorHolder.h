#pragma once
#include "PluginControls.h"
#include "../bridge/RemoteEditor.h"
#include "../../third_party/vital/pocketdaw/ContentArea.h"
#include <map>

namespace pd
{

/** 플러그인 자체 화면을 주어진 칸에 맞춰 넣고, 키우고, 옮긴다.
    - 크기를 바꿀 수 있는 화면(OB-Xf 등)은 그 크기로 다시 그리게 하고 (선명하다), 못 바꾸는 화면(Dexed 등)은 늘이거나 줄인다.
    - 자기 OpenGL 로 그리는 화면(VitaRM)은 부모가 자를 수 없어서, 칸만큼만 차지하고 그 안에서 스스로 일부를 그린다 (ContentAreaEditor).
    - 앱 안의 Windows 플러그인 화면은 X 화면이 스스로 키우고 옮긴다 (winscreen::View).
    칸의 크기나 배율이 바뀌는 동안은 있던 그림을 늘여 보여 주고, 멈추면 한 번만 다시 맞춘다. */
class EmbeddedEditorHolder : public juce::Component, private juce::Timer, private juce::ComponentListener
{
public:
    /** 영상 편집 프로그램처럼: 조작은 손가락이 플러그인으로 가고, 옮기기는 화면만 움직인다. */
    enum class Tool { operate, move };

    /** 보이는 자리: 배율(1 = 칸에 맞춤)과 칸의 가운데에 오는 곳 (화면 전체를 1 로). */
    struct View
    {
        float zoom = 1.0f;
        juce::Point<float> centre { 0.5f, 0.5f };
    };

    explicit EmbeddedEditorHolder (EditorPtr editor) : editor_ (std::move (editor))
    {
        naturalW_ = juce::jmax (1, editor_->getWidth());
        naturalH_ = juce::jmax (1, editor_->getHeight());
        addAndMakeVisible (*editor_);
        addChildComponent (mover_);
        editor_->addComponentListener (this);
        setOpaque (true);
        touchLog_ = std::make_unique<touchdiag::Logger> (*this, *editor_); // 안드로이드: adb logcat -s PocketDAW_Touch
    }

    ~EmbeddedEditorHolder() override
    {
        touchLog_.reset();
        editor_->removeComponentListener (this);
        editor_.reset(); // 플러그인보다 먼저 지운다
    }

    juce::AudioProcessorEditor& editor() { return *editor_; }
    /** 원래 크기에 견준 보이는 배율. */
    float scale() const { return shownScale_; }

    // ---- 키워 보기 ----

    std::function<void()> onViewChanged;

    /** 키워 볼 수 있는 화면인지: 자기 OpenGL 로 그리면서 일부만 그릴 줄 모르는 화면만 빼고 모두. */
    bool canZoom() const
    {
        return contentAreaEditor() != nullptr || dynamic_cast<bridge::RemoteEditorView*> (editor_.get()) != nullptr || ! usesOwnOpenGL (*editor_);
    }

    View view() const
    {
        if (auto* s = screen())
            return { s->zoom(), s->centre() };
        return view_;
    }

    void setView (View v)
    {
        v.zoom = juce::jlimit (1.0f, maxZoom(), v.zoom);
        if (auto* s = screen())
            s->setView (v.zoom, v.centre);
        else
        {
            view_ = v;
            place (false);
            startTimer (160); // 손을 멈추면 새 크기로 또렷하게
        }
        if (onViewChanged != nullptr)
            onViewChanged();
    }

    /** 배율을 바꾼다. at (칸의 좌표) 아래에 있던 것은 그 자리에 남는다. */
    void zoomAt (juce::Point<float> at, float zoom)
    {
        const auto before = contentArea (view());
        zoom = juce::jlimit (1.0f, maxZoom(), zoom);
        const auto grow = zoom / view().zoom;
        setView (viewOf (before.withPosition (at + (before.getPosition() - at) * grow).withSize (before.getWidth() * grow, before.getHeight() * grow), zoom));
    }

    void moveBy (juce::Point<float> by)
    {
        const auto v = view();
        setView (viewOf (contentArea (v) + by, v.zoom));
    }

    /** 한 단계 키우거나 (dir > 0) 줄인다. 처음에는 노브가 손가락에 잡히는 크기로 바로 간다. */
    void zoomStep (int dir)
    {
        auto v = view();
        v.zoom = dir > 0 ? (v.zoom < 1.05f ? comfortableZoom() : v.zoom * 1.35f) : v.zoom / 1.35f;
        if (v.zoom < 1.12f)
            v.zoom = 1.0f;
        setView (v);
    }

    float maxZoom() const
    {
        // 스스로 그리는 화면은 바탕 그림을 통째로 만든다: 화소가 너무 많아지지 않게
        if (contentAreaEditor() != nullptr && screen() == nullptr)
            if (const auto* d = juce::Desktop::getInstance().getDisplays().getDisplayForRect (getScreenBounds()))
                return juce::jlimit (1.2f, 5.0f, 4096.0f / juce::jmax (1.0f, fit_.x * (float) d->scale));
        return 5.0f;
    }

    Tool tool() const { return tool_; }
    void setTool (Tool t)
    {
        tool_ = t;
        mover_.setVisible (t == Tool::move);
        mover_.toFront (false);
        if (auto* s = screen())
            s->setMoveTool (t == Tool::move);
        // 다 보이는데 옮길 것은 없다: 키우고 시작한다
        if (t == Tool::move && view().zoom < 1.05f)
            zoomStep (1);
        if (onViewChanged != nullptr)
            onViewChanged();
    }

    /** 지난번에 보던 자리로 연다 (칸에 놓기 전에 부른다). */
    void restore (View v) { view_ = v; }

    /** 가끔 부른다. Windows 플러그인 화면은 늦게 뜬다: 뜨면 고른 도구와 자리를 그 화면에도 알린다. */
    void refresh()
    {
        auto* s = screen();
        if (std::exchange (hadScreen_, s != nullptr) || s == nullptr)
            return;
        s->setView (view_.zoom, view_.centre);
        s->setMoveTool (tool_ == Tool::move);
    }

    /** 앱 안에 떠 있는 Windows 플러그인 화면이면 그것. */
    winscreen::View* screen() const
    {
        auto* r = dynamic_cast<bridge::RemoteEditorView*> (editor_.get());
        return r != nullptr && r->usesScreen() ? r->screen() : nullptr;
    }

    // ---- 놓기 ----

    void paint (juce::Graphics& g) override { g.fillAll (theme::editorBack); }

    void resized() override
    {
        mover_.setBounds (getLocalBounds());
        if (! fittedOnce_)
            fitNow();
        else
            startTimer (140);
    }

    void fitNow()
    {
        stopTimer();
        if (getWidth() < 20 || getHeight() < 20)
            return;
        fittedOnce_ = true;
        const auto fit = juce::jlimit (0.1f, 2.5f, juce::jmin ((float) getWidth() / (float) naturalW_, (float) getHeight() / (float) naturalH_));
        fit_ = { (float) naturalW_ * fit, (float) naturalH_ * fit };
        place (true);
        if (touchLog_ != nullptr)
            touchLog_->noteLayout();
    }

private:
    /** 옮기기 도구일 때 플러그인 위를 덮고 손가락을 받는다: 하나면 끌고, 둘이면 벌려서 키운다. 두 번 톡 하면 그 자리를 키우거나 되돌린다. */
    struct Mover : public juce::Component
    {
        explicit Mover (EmbeddedEditorHolder& h) : holder (h)
        {
            setMouseCursor (juce::MouseCursor::DraggingHandCursor);
            setTitle (juce::String::fromUTF8 ("화면 옮기기"));
        }

        void mouseDown (const juce::MouseEvent& e) override { fingers[e.source.getIndex()] = e.position; }
        void mouseUp (const juce::MouseEvent& e) override { fingers.erase (e.source.getIndex()); }
        void mouseDrag (const juce::MouseEvent& e) override
        {
            const auto before = measure();
            fingers[e.source.getIndex()] = e.position;
            const auto now = measure();
            if (before.second > 1.0f && now.second > 1.0f)
                holder.zoomAt (now.first, holder.view().zoom * now.second / before.second);
            holder.moveBy (now.first - before.first);
        }
        void mouseDoubleClick (const juce::MouseEvent& e) override
        {
            holder.zoomAt (e.position, holder.view().zoom > 1.05f ? 1.0f : holder.comfortableZoom());
        }
        void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
        {
            holder.zoomAt (e.position, holder.view().zoom * std::pow (1.15f, w.deltaY * 4.0f));
        }

        /** 손가락들의 가운데와 벌어진 거리 (하나면 0). */
        std::pair<juce::Point<float>, float> measure() const
        {
            if (fingers.empty())
                return {};
            const auto a = fingers.begin()->second, b = fingers.rbegin()->second;
            return { (a + b) * 0.5f, a.getDistanceFrom (b) };
        }

        EmbeddedEditorHolder& holder;
        std::map<int, juce::Point<float>> fingers;
    };

    ContentAreaEditor* contentAreaEditor() const { return dynamic_cast<ContentAreaEditor*> (editor_.get()); }

    /** 처음 키울 때: 작은 노브들이 손가락에 잡히는 크기로. 노브를 알 수 없으면 플러그인이 원래 생각한 크기보다 조금 크게. */
    float comfortableZoom() const
    {
        std::vector<int> knobs;
        const std::function<void (juce::Component&)> collect = [&] (juce::Component& c)
        {
            for (auto* child : c.getChildren())
                if (! child->isVisible())
                    continue;
                else if (dynamic_cast<juce::Slider*> (child) != nullptr)
                {
                    const auto size = getLocalArea (child, child->getLocalBounds());
                    if (const auto s = juce::jmin (size.getWidth(), size.getHeight()); s >= 5)
                        knobs.push_back (s);
                }
                else
                    collect (*child);
        };
        collect (*editor_);
        if (knobs.size() >= 4)
        {
            const auto small = knobs.begin() + (long) knobs.size() / 5; // 가장 작은 다섯에 하나는 장식일 수 있다
            std::nth_element (knobs.begin(), small, knobs.end());
            return juce::jlimit (1.6f, 4.5f, theme::density::pick (36.0f, 28.0f) * view().zoom / (float) *small);
        }
        const auto* remote = dynamic_cast<bridge::RemoteEditorView*> (editor_.get());
        const auto natural = screen() != nullptr ? remote->editorArea() : juce::Rectangle<int> (naturalW_, naturalH_);
        const auto fit = juce::jmin ((float) getWidth() / (float) juce::jmax (1, natural.getWidth()), (float) getHeight() / (float) juce::jmax (1, natural.getHeight()));
        return juce::jlimit (1.6f, 4.5f, theme::density::pick (1.3f, 1.0f) / juce::jmax (0.05f, fit));
    }

    /** 화면 전체가 놓일 자리 (이 칸의 좌표). 칸보다 작은 쪽은 가운데, 큰 쪽은 가장자리까지만. */
    juce::Rectangle<float> contentArea (const View& v) const
    {
        const auto from = [] (float whole, float seen, float centre)
        { return whole <= seen ? (seen - whole) * 0.5f : juce::jlimit (seen - whole, 0.0f, seen * 0.5f - centre * whole); };
        const auto w = fit_.x * v.zoom, h = fit_.y * v.zoom;
        return { from (w, (float) getWidth(), v.centre.x), from (h, (float) getHeight(), v.centre.y), w, h };
    }

    View viewOf (juce::Rectangle<float> content, float zoom) const
    {
        const auto middle = [] (float at, float whole, float seen) { return whole <= seen ? 0.5f : (juce::jlimit (seen - whole, 0.0f, at) - seen * 0.5f) / -whole; };
        return { zoom, { middle (content.getX(), content.getWidth(), (float) getWidth()), middle (content.getY(), content.getHeight(), (float) getHeight()) } };
    }

    /** settled: 손을 뗐다. 그 전에는 있던 그림을 늘이기만 한다. */
    void place (bool settled)
    {
        const juce::ScopedValueSetter<bool> guard (fitting_, true);
        const auto zoomed = view_.zoom > 1.001f;
        const auto area = contentArea (view_);
        auto* own = contentAreaEditor();
        if (own != nullptr && zoomed)
        {
            own->setContentArea (area, settled); // 칸의 크기보다 먼저: 옛 자리로 한 번 더 놓지 않게
            editor_->setTransform ({});
            editor_->setBounds (getLocalBounds());
            drawsPart_ = true;
            shownScale_ = area.getWidth() / (float) naturalW_;
            return;
        }

        if (editor_->isResizable() && (settled || drawsPart_))
        {
            editor_->setTransform ({});
            editor_->setBoundsConstrained ({ 0, 0, juce::roundToInt (area.getWidth()), juce::roundToInt (area.getHeight()) });
        }
        const auto w = (float) juce::jmax (1, editor_->getWidth()), h = (float) juce::jmax (1, editor_->getHeight());
        auto drawn = juce::jmin (area.getWidth() / w, area.getHeight() / h);
        if (editor_->isResizable() && ! zoomed)
            drawn = juce::jmin (1.0f, drawn); // 스스로 그 크기로 그린다. 최소 크기 때문에 아직 크면 그만큼만 줄인다
        const auto transform = juce::AffineTransform::scale (drawn).translated (std::round (area.getCentreX() - w * drawn * 0.5f), std::round (area.getCentreY() - h * drawn * 0.5f));
        const auto changed = editor_->getTransform() != transform;
        editor_->setTopLeftPosition (0, 0);
        editor_->setTransform (transform);
        shownScale_ = w * drawn / (float) naturalW_;
        if (own != nullptr && std::exchange (drawsPart_, false))
            own->setContentArea ({}, true);

        // 배율뿐 아니라 자리만 바뀌어도 OpenGL 화면(안드로이드 Surface)은 옛 자리에 남는다: JUCE 가 변환이 바뀔 때 '옮겨짐'을
        // 알리지 않는다. 한 화소 밀었다 되돌려 새 자리를 다시 재게 하고, 하위 부품(화소 단위로 놓인다)도 바로 다시 놓게 한다.
        if (changed)
            if (auto* gl = touchdiag::glComponentIn (*editor_))
            {
                editor_->setTopLeftPosition (1, 0);
                editor_->setTopLeftPosition (0, 0);
                gl->resized();
            }
    }

    void timerCallback() override { fitNow(); }

    void componentMovedOrResized (juce::Component&, bool, bool wasResized) override
    {
        // 플러그인이 스스로 크기를 바꾸면 (탭 전환 등) 그 크기를 새 기준으로 삼는다
        if (wasResized && ! fitting_ && ! editor_->isResizable())
        {
            naturalW_ = juce::jmax (1, editor_->getWidth());
            naturalH_ = juce::jmax (1, editor_->getHeight());
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<EmbeddedEditorHolder> (this)]
                                             { if (safe) safe->fitNow(); });
        }
    }

    EditorPtr editor_;
    std::unique_ptr<touchdiag::Logger> touchLog_;
    int naturalW_ = 1, naturalH_ = 1;
    float shownScale_ = 1.0f;
    juce::Point<float> fit_ { 1.0f, 1.0f }; // 칸에 맞춘 크기
    View view_;
    Tool tool_ = Tool::operate;
    bool fitting_ = false, fittedOnce_ = false, hadScreen_ = false;
    bool drawsPart_ = false; // 스스로 일부를 그리는 화면(VitaRM)을 키워 보는 중
    Mover mover_ { *this };
};

} // namespace pd
