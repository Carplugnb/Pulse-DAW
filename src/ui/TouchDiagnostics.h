#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_opengl/juce_opengl.h>
#include <typeinfo>
#if __has_include(<cxxabi.h>)
 #include <cxxabi.h>
 #include <cstdlib>
#endif
#if JUCE_ANDROID
 #include <android/log.h>
#endif

namespace pd
{

/** 플러그인 자체 화면 터치 진단 (#64).

    안드로이드에서는 플러그인 자체 화면이 열려 있는 동안 모든 손가락 이벤트를 logcat에 남긴다:

        adb logcat -s PocketDAW_Touch

    한 줄에 담는 것: 입력 종류·번호·보조키, 화면/칸/에디터 좌표, JUCE가 고른 부품(hit)과
    OpenGL 화면이 실제로 그 자리에 그린 부품(drawn), 변환 행렬, OpenGL 배율.
    hit과 drawn이 다르면 좌표가 어긋난 것이고, 줄이 아예 안 나오면 입력이 앱까지 오지 않는 것이다. */
namespace touchdiag
{
    inline constexpr const char* logTag = "PocketDAW_Touch";
   #if JUCE_ANDROID
    inline constexpr bool onByDefault = true;
   #else
    inline constexpr bool onByDefault = false;
   #endif

    inline juce::String className (const juce::Component* c)
    {
        if (c == nullptr)
            return "null";
        juce::String name = typeid (*c).name();
       #if __has_include(<cxxabi.h>)
        int status = 0;
        if (char* d = abi::__cxa_demangle (typeid (*c).name(), nullptr, nullptr, &status))
        {
            if (status == 0)
                name = d;
            std::free (d);
        }
       #endif
        return name;
    }

    inline juce::String describe (const juce::Component* c)
    {
        if (c == nullptr)
            return "null";
        bool self = false, children = false;
        c->getInterceptsMouseClicks (self, children);
        juce::String s;
        s << className (c);
        if (c->getName().isNotEmpty())
            s << " '" << c->getName() << "'";
        s << " b=" << c->getBounds().toString() << " sb=" << c->getScreenBounds().toString()
          << (c->isTransformed() ? " T" : "") << " clicks=" << (int) self << (int) children;
        return s;
    }

    inline juce::String describe (const juce::AffineTransform& t)
    {
        return "[" + juce::String (t.mat00, 3) + " " + juce::String (t.mat01, 3) + " " + juce::String (t.mat02, 1) + "; "
             + juce::String (t.mat10, 3) + " " + juce::String (t.mat11, 3) + " " + juce::String (t.mat12, 1) + "]";
    }

    /** Vital(Vial)이 쓰는 화면 배율과 같은 식 (SynthSection::getDisplayScale):
        디스플레이 배율 × (맨 위 부품에서 본 너비 ÷ 자기 너비). Vial은 하위 부품을 이 배율의 화소 단위로 놓는다. */
    inline float pixelScaleLikeVial (juce::Component& c)
    {
        if (c.getWidth() <= 0)
            return 1.0f;
        auto* top = c.getTopLevelComponent();
        const auto global = top->getLocalArea (&c, c.getLocalBounds());
        const auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect (top->getScreenBounds());
        const auto displayScale = display != nullptr ? (float) display->scale : 1.0f;
        return displayScale * (float) global.getWidth() / (float) c.getWidth();
    }

    /** 변환을 무시하고 위치만 더해 (OpenGL 화면이 그리는 방식) p에 그려진 부품을 JUCE의 getComponentAt과 같은 규칙
        (보임 · 범위 · hitTest, 위에 있는 자식 먼저)으로 고른다. p는 c의 하위 부품이 놓인 좌표. */
    inline juce::Component* drawnComponentAt (juce::Component& c, juce::Point<int> p)
    {
        for (int i = c.getNumChildComponents(); --i >= 0;)
        {
            auto* ch = c.getChildComponent (i);
            const auto q = p - ch->getPosition();
            if (! ch->isVisible() || ! ch->getLocalBounds().contains (q) || ! ch->hitTest (q.x, q.y))
                continue;
            if (auto* deeper = drawnComponentAt (*ch, q))
                return deeper;
            return ch;
        }
        return nullptr;
    }

    /** 자기 OpenGL 화면을 붙인 첫 부품 */
    inline juce::Component* glComponentIn (juce::Component& c)
    {
        if (juce::OpenGLContext::getContextAttachedTo (c) != nullptr)
            return &c;
        for (auto* child : c.getChildren())
            if (auto* found = glComponentIn (*child))
                return found;
        return nullptr;
    }

    inline juce::String describeGL (juce::Component& editor)
    {
        auto* gl = glComponentIn (editor);
        if (gl == nullptr)
            return "gl=none";
        auto* ctx = juce::OpenGLContext::getContextAttachedTo (*gl);
        juce::Rectangle<int> childArea;
        for (auto* ch : gl->getChildren())
            childArea = childArea.getUnion (ch->getBounds());
        juce::String s;
        s << "gl=" << className (gl) << " attached=" << (int) (ctx != nullptr && ctx->isAttached())
          << " active=" << (int) (ctx != nullptr && ctx->isActive())
          << " renderScale=" << juce::String (ctx != nullptr ? ctx->getRenderingScale() : 0.0, 3)
          << " vialScale=" << juce::String (pixelScaleLikeVial (*gl), 3)
          << " size=" << gl->getWidth() << "x" << gl->getHeight()
          << " children=" << childArea.toString();
        if (gl->getNumChildComponents() > 0)
            s << " child0T=" << describe (gl->getChildComponent (0)->getTransform());
        return s;
    }

    /** 이벤트 한 건을 한 줄로 */
    inline juce::String describeEvent (const char* what, const juce::MouseEvent& e, juce::Component& holder, juce::Component& editor)
    {
        const auto screen = e.getScreenPosition();
        const auto inHolder = holder.getLocalPoint (nullptr, screen);
        const auto inEditor = editor.getLocalPoint (nullptr, screen);
        const auto type = e.source.getType();

        juce::String s;
        s << what << " "
          << (type == juce::MouseInputSource::InputSourceType::touch ? "touch" : type == juce::MouseInputSource::InputSourceType::pen ? "pen" : "mouse")
          << "#" << e.source.getIndex() << " mods=" << juce::String::toHexString (e.mods.getRawFlags())
          << " screen=" << screen.toString() << " holder=" << inHolder.toString() << " editor=" << inEditor.toString()
          << " | orig=" << describe (e.originalComponent) << " | event=" << describe (e.eventComponent)
          << " | hit=" << describe (editor.getComponentAt (inEditor.roundToInt()));

        if (auto* gl = glComponentIn (editor))
        {
            // 그려진 쪽: GL 부품 안 논리 좌표 × Vial 배율 = 하위 부품이 놓인 화소 좌표
            const auto inGl = gl->getLocalPoint (nullptr, screen);
            const auto px = (inGl * pixelScaleLikeVial (*gl)).roundToInt();
            s << " | drawn@" << px.toString() << "=" << describe (drawnComponentAt (*gl, px));
        }
        s << " | editorT=" << describe (editor.getTransform()) << " " << describeGL (editor);
        return s;
    }

    /** 플러그인 자체 화면이 떠 있는 동안 모든 마우스·터치 이벤트를 적는다.
        안드로이드에서만 기본으로 켜진다 (데스크톱 빌드·테스트에는 영향 없음). */
    class Logger : private juce::MouseListener
    {
    public:
        Logger (juce::Component& holder, juce::Component& editor, bool listen = onByDefault)
            : holder_ (holder), editor_ (editor), listening_ (listen)
        {
            if (listening_)
            {
                juce::Desktop::getInstance().addGlobalMouseListener (this);
                write ("open " + describe (&editor_) + " editorT=" + describe (editor_.getTransform()) + " " + describeGL (editor_));
            }
        }

        ~Logger() override
        {
            if (listening_)
                juce::Desktop::getInstance().removeGlobalMouseListener (this);
        }

        /** 맞춰 넣기가 끝난 뒤 상태 한 줄 */
        void noteLayout()
        {
            if (listening_)
                write ("fit holder=" + holder_.getBounds().toString() + " editor=" + describe (&editor_)
                       + " editorT=" + describe (editor_.getTransform()) + " " + describeGL (editor_));
        }

        const juce::String& lastLine() const { return last_; }
        int lineCount() const { return count_; }

    private:
        void mouseDown (const juce::MouseEvent& e) override { drags_ = 0; write (describeEvent ("down", e, holder_, editor_)); }
        void mouseUp (const juce::MouseEvent& e) override { write (describeEvent ("up", e, holder_, editor_)); }
        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (++drags_ % 10 == 0)
                write (describeEvent ("drag", e, holder_, editor_));
        }

        void write (const juce::String& line)
        {
            last_ = line;
            ++count_;
           #if JUCE_ANDROID
            __android_log_print (ANDROID_LOG_INFO, logTag, "%s", line.toRawUTF8());
           #endif
        }

        juce::Component& holder_;
        juce::Component& editor_;
        bool listening_;
        int drags_ = 0, count_ = 0;
        juce::String last_;
    };
}

} // namespace pd
