#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <deque>
#include <functional>

namespace pd::bridge
{

/** Wine 너머 플러그인의 자체 화면을 앱 안에 그림으로 보여 주고 손가락으로 만지게 한다.

    브리지 호스트가 Wine null 드라이버의 화면 밖 표면을 담아 바뀐 곳만 보낸다 (editorFrame).
    손가락은 마우스로 바꿔 보낸다 (editorInput):
      - 톡 = 클릭, 끌기 = 누른 채 움직이기 (손잡이 · 슬라이더)
      - 0.5초 꾹 = 오른쪽 클릭 (플러그인 메뉴)
      - 두 손가락 위아래 = 휠
    글자는 "글자 넣기" 단추로 (플러그인 안의 글자 칸을 먼저 톡). 요청은 모두 따로 도는 스레드에서 차례로 보낸다. */
class RemoteEditorView : public juce::AudioProcessorEditor, private juce::Thread, private juce::Timer
{
public:
    /** request: 브리지에 메시지 하나 보내고 답을 기다린다 (스레드에서 부른다). */
    using Request = std::function<juce::ValueTree (juce::ValueTree, int timeoutMs)>;

    RemoteEditorView (juce::AudioProcessor& p, Request request)
        : juce::AudioProcessorEditor (p), juce::Thread ("Pulse plug-in screen"), request_ (std::move (request))
    {
        setOpaque (true);
        setSize (720, 420);
        keys_.setButtonText (juce::String::fromUTF8 ("글자 넣기"));
        keys_.setTooltip (juce::String::fromUTF8 ("플러그인의 글자 칸을 먼저 톡 하고 눌러요"));
        keys_.setWantsKeyboardFocus (false);
        keys_.onClick = [this] { askText(); };
        addChildComponent (keys_);
        startThread();
        startTimerHz (30);
    }

    ~RemoteEditorView() override
    {
        stopTimer();
        signalThreadShouldExit();
        notify();
        stopThread (4000);
    }

    // 시험용
    bool isOpen() const { return opened_.load(); }
    juce::String errorText() const { const juce::ScopedLock sl (lock_); return error_; }
    int framesReceived() const { return frames_.load(); }
    juce::Image snapshot() const { const juce::ScopedLock sl (lock_); return image_.createCopy(); }
    /** 가운데 칸 크기 (원래 플러그인 크기를 줄였으면 그 크기). */
    juce::Rectangle<int> editorArea() const { const juce::ScopedLock sl (lock_); return { 0, 0, editorW_, editorH_ }; }
    juce::String windowsInfo() const { const juce::ScopedLock sl (lock_); return windows_; }
    /** 담는 방법 (-1 = 알아서: 손을 대는 동안 · 0.5초마다 다시 그리게 하고 담기, 0 표면만, 1 늘 다시 그리기, 2 WM_PRINTCLIENT). */
    void setMethod (int m) { method_ = m; }
    void sendText (const juce::String& text) { queue ({ "text", 0, 0, 0, text, 0 }); queue ({ "key", 0, 0, 0, {}, 0x0D }); }
    void sendTap (juce::Point<int> p) { queue ({ "down", p.x, p.y, 0, {}, 0 }); queue ({ "up", p.x, p.y, 0, {}, 0 }); }

    /** 그림이 계속 한 가지 색뿐이면 (플러그인이 이 기기에서 그리지 못함) 알림을 띄운다. */
    bool looksBlank() const { return blank_.load(); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff101010));
        const juce::ScopedLock sl (lock_);
        if (image_.isValid() && ! blank_.load())
            g.drawImageAt (image_, 0, 0);
        else if (blank_.load())
        {
            g.setColour (juce::Colours::white.withAlpha (0.85f));
            g.setFont (juce::FontOptions (16.0f));
            g.drawFittedText (juce::String::fromUTF8 ("이 플러그인은 화면을 GPU(Direct2D · Direct3D)로 그려서, 아직 이 기기의 Windows 환경에서는 보이지 않아요.\n"
                                                      "소리와 손잡이는 그대로 돼요: 위의 '간단히' · '파라미터' 보기에서 조작할 수 있어요."),
                              getLocalBounds().reduced (24), juce::Justification::centred, 6);
        }
        else
        {
            g.setColour (juce::Colours::white.withAlpha (0.7f));
            g.setFont (juce::FontOptions (15.0f));
            g.drawFittedText (error_.isNotEmpty() ? error_ : juce::String::fromUTF8 ("플러그인 화면을 여는 중…"), getLocalBounds().reduced (20), juce::Justification::centred, 3);
        }
    }

    void resized() override { keys_.setBounds (getWidth() - 96, 6, 90, 30); }

    void mouseDown (const juce::MouseEvent& e) override
    {
        pressAt_ = e.position.roundToInt();
        pressTime_ = juce::Time::getMillisecondCounter();
        pressState_ = Press::waiting;
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        const auto p = e.position.roundToInt();
        if (pressState_ == Press::waiting && p.getDistanceFrom (pressAt_) > 6)
        {
            // 끌기 시작: 처음 자리에서 누르고 따라간다
            pressState_ = Press::dragging;
            queue ({ "down", pressAt_.x, pressAt_.y, 0, {}, 0 });
        }
        if (pressState_ == Press::dragging)
            queue ({ "move", p.x, p.y, 0, {}, 0 }, true);
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        const auto p = e.position.roundToInt();
        if (pressState_ == Press::waiting)
            queue ({ "down", pressAt_.x, pressAt_.y, 0, {}, 0 });
        if (pressState_ == Press::waiting || pressState_ == Press::dragging)
            queue ({ "up", pressState_ == Press::dragging ? p.x : pressAt_.x, pressState_ == Press::dragging ? p.y : pressAt_.y, 0, {}, 0 });
        pressState_ = Press::none;
    }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        const auto p = e.position.roundToInt();
        queue ({ "wheel", p.x, p.y, juce::roundToInt (w.deltaY * 480.0f), {}, 0 });
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        // 마우스를 쓰는 경우 (덱스 · 블루투스 마우스): 올려 두기 효과
        if (e.source.isMouse())
            queue ({ "move", e.position.roundToInt().x, e.position.roundToInt().y, 0, {}, 0 }, true);
    }

private:
    struct Input
    {
        juce::String action;
        int x = 0, y = 0, delta = 0;
        juce::String text;
        int key = 0;
    };
    enum class Press { none, waiting, dragging, held };

    void timerCallback() override
    {
        // 꾹 누름 = 오른쪽 클릭
        if (pressState_ == Press::waiting && juce::Time::getMillisecondCounter() - pressTime_ > 500)
        {
            pressState_ = Press::held;
            queue ({ "rdown", pressAt_.x, pressAt_.y, 0, {}, 0 });
            queue ({ "rup", pressAt_.x, pressAt_.y, 0, {}, 0 });
        }
        if (sizeChanged_.exchange (false))
        {
            int w, h;
            {
                const juce::ScopedLock sl (lock_);
                w = frameW_;
                h = frameH_;
            }
            setSize (juce::jmax (100, w), juce::jmax (100, h));
        }
        if (repaintNeeded_.exchange (false))
            repaint();
        keys_.setVisible (opened_.load());
    }

    void queue (Input in, bool coalesce = false)
    {
        {
            const juce::ScopedLock sl (queueLock_);
            // 움직임은 마지막 것만 (밀리면 손가락보다 늦어진다)
            if (coalesce && ! inputs_.empty() && inputs_.back().action == in.action)
                inputs_.back() = in;
            else
                inputs_.push_back (std::move (in));
        }
        lastInput_ = juce::Time::getMillisecondCounter();
        notify();
    }

    void askText()
    {
        auto* w = new juce::AlertWindow (juce::String::fromUTF8 ("글자 넣기"), juce::String::fromUTF8 ("플러그인의 글자 칸에 넣고 Enter 를 눌러요."), juce::MessageBoxIconType::NoIcon);
        w->addTextEditor ("text", {}, {});
        w->addButton (juce::String::fromUTF8 ("넣기"), 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton (juce::String::fromUTF8 ("닫기"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
        w->enterModalState (true, juce::ModalCallbackFunction::create ([safe = juce::Component::SafePointer<RemoteEditorView> (this), w] (int r)
        {
            if (r == 1 && safe != nullptr)
                safe->sendText (w->getTextEditorContents ("text"));
        }), true);
    }

    void run() override
    {
        juce::ValueTree open (pdbridge_msg ("editorOpen"));
        const auto r = request_ (open, 90000);
        if (! r.isValid() || ! (bool) r["ok"])
        {
            const juce::ScopedLock sl (lock_);
            error_ = juce::String::fromUTF8 ("플러그인 화면을 열지 못했어요") + (r.isValid() ? " (" + r["error"].toString() + ")" : juce::String());
            repaintNeeded_ = true;
            return;
        }
        {
            const juce::ScopedLock sl (lock_);
            editorW_ = (int) r["width"];
            editorH_ = (int) r["height"];
            windows_ = r["windows"].toString();
        }
        opened_ = true;
        bool first = true;
        juce::uint32 lastFrame = 0, lastRedraw = 0;
        while (! threadShouldExit())
        {
            std::deque<Input> batch;
            {
                const juce::ScopedLock sl (queueLock_);
                batch.swap (inputs_);
            }
            for (auto& in : batch)
            {
                juce::ValueTree v (pdbridge_msg ("editorInput"));
                v.setProperty ("action", in.action, nullptr);
                v.setProperty ("x", in.x, nullptr);
                v.setProperty ("y", in.y, nullptr);
                v.setProperty ("delta", in.delta, nullptr);
                v.setProperty ("text", in.text, nullptr);
                v.setProperty ("key", in.key, nullptr);
                request_ (v, 3000);
            }
            // 손가락을 움직이는 동안은 자주 (약 20장/초), 가만히 있으면 덜 자주 (약 6장/초)
            const auto now = juce::Time::getMillisecondCounter();
            const auto busy = now - lastInput_ < 1500;
            if (first || now - lastFrame >= (busy ? 45u : 160u))
            {
                lastFrame = now;
                juce::ValueTree f (pdbridge_msg ("editorFrame"));
                f.setProperty ("full", first, nullptr);
                // JUCE 8 플러그인은 Wine null 화면에서 스스로 다시 그리지 않는다 (VBlank 없음): 만지는 동안 · 0.5초마다 다시 그리게
                auto method = method_.load();
                if (method < 0)
                {
                    method = first || busy || now - lastRedraw >= 500 ? 1 : 0;
                    if (method == 1)
                        lastRedraw = now;
                }
                f.setProperty ("method", method, nullptr);
                const auto reply = request_ (f, 8000);
                if (reply.isValid() && (bool) reply["ok"])
                {
                    first = false;
                    apply (reply);
                }
            }
            wait (busy ? 10 : 40);
        }
        juce::ValueTree close (pdbridge_msg ("editorClose"));
        request_ (close, 3000);
    }

    void apply (const juce::ValueTree& r)
    {
        const auto width = (int) r["width"], height = (int) r["height"];
        const auto x = (int) r["x"], y = (int) r["y"], w = (int) r["w"], h = (int) r["h"];
        const juce::ScopedLock sl (lock_);
        editorW_ = (int) r.getProperty ("editorWidth", editorW_);
        editorH_ = (int) r.getProperty ("editorHeight", editorH_);
        if (width <= 0 || height <= 0)
            return;
        if (! image_.isValid() || image_.getWidth() != width || image_.getHeight() != height)
        {
            image_ = juce::Image (juce::Image::RGB, width, height, true, juce::SoftwareImageType());
            frameW_ = width;
            frameH_ = height;
            sizeChanged_ = true;
        }
        if (w > 0 && h > 0)
            if (auto* block = r["data"].getBinaryData(); block != nullptr && block->getSize() >= (size_t) w * (size_t) h * 4
                                                        && x >= 0 && y >= 0 && x + w <= width && y + h <= height)
            {
                juce::Image::BitmapData dst (image_, x, y, w, h, juce::Image::BitmapData::writeOnly);
                const auto* src = static_cast<const juce::uint8*> (block->getData());
                for (int row = 0; row < h; ++row)
                {
                    auto* d = dst.getLinePointer (row);
                    const auto* s = src + (size_t) row * (size_t) w * 4;
                    for (int col = 0; col < w; ++col)
                    {
                        // BGRA → 이미지 픽셀 형식 (RGB)
                        auto* px = reinterpret_cast<juce::PixelRGB*> (d + col * dst.pixelStride);
                        px->setARGB (255, s[col * 4 + 2], s[col * 4 + 1], s[col * 4 + 0]);
                    }
                }
                ++frames_;
                repaintNeeded_ = true;
            }
        // 빈 화면 알아보기: 그림 전체가 한 가지 색인 채로 8초
        bool uniform = true;
        {
            const juce::Image::BitmapData data (image_, juce::Image::BitmapData::readOnly);
            const auto first = data.getPixelColour (0, 0);
            for (int yy = 0; uniform && yy < height; yy += 9)
                for (int xx = 0; xx < width; xx += 9)
                    if (data.getPixelColour (xx, yy) != first)
                    {
                        uniform = false;
                        break;
                    }
        }
        const auto now = juce::Time::getMillisecondCounter();
        if (! uniform)
        {
            firstUniform_ = 0;
            if (blank_.exchange (false))
                repaintNeeded_ = true;
        }
        else if (firstUniform_ == 0)
            firstUniform_ = now;
        else if (now - firstUniform_ > 8000 && ! blank_.exchange (true))
            repaintNeeded_ = true;
    }

    static juce::Identifier pdbridge_msg (const char* name) { return juce::Identifier (name); }

    Request request_;
    juce::CriticalSection lock_, queueLock_;
    juce::Image image_;
    int frameW_ = 0, frameH_ = 0, editorW_ = 0, editorH_ = 0;
    juce::String error_, windows_;
    std::atomic<int> method_ { -1 };
    std::deque<Input> inputs_;
    std::atomic<bool> opened_ { false }, sizeChanged_ { false }, repaintNeeded_ { false }, blank_ { false };
    juce::uint32 firstUniform_ = 0;
    std::atomic<int> frames_ { 0 };
    std::atomic<juce::uint32> lastInput_ { 0 };
    juce::Point<int> pressAt_;
    juce::uint32 pressTime_ = 0;
    Press pressState_ = Press::none;
    juce::TextButton keys_;
};

} // namespace pd::bridge
