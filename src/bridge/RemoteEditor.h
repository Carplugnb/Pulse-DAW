#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <deque>
#include <functional>
#include "WinScreen.h"

namespace pd::bridge
{
juce::StringArray takeOpenedLinks(); // Bridge.h

/** Wine 너머 플러그인의 자체 화면을 앱 안에 그림으로 보여 주고 손가락으로 만지게 한다.

    두 가지 길:
      - 앱 안 X 서버 (안드로이드, WinScreen): Wine 이 winex11 로 거기에 창을 띄우고 GPU(DXVK → Vortek)로 그린다.
        호스트가 "x11" 이라고 답하면 그 화면을 그대로 붙인다. 손가락은 Java 쪽에서 바로 X 마우스가 된다.
      - 그 밖: 브리지 호스트가 Wine null 드라이버의 화면 밖 표면을 담아 바뀐 곳만 보낸다 (editorFrame).
    손가락은 마우스로 바꿔 보낸다 (editorInput):
      - 톡 = 클릭, 끌기 = 누른 채 움직이기 (손잡이 · 슬라이더)
      - 0.5초 꾹 = 오른쪽 클릭 (플러그인 메뉴)
      - 두 손가락 위아래 = 휠
    글자는 "글자 넣기" 단추로 (플러그인 안의 글자 칸을 먼저 톡), 라이선스 같은 파일은 "파일 넣기" 단추로 (Windows 의 다운로드 폴더로 간다).
    플러그인이 여는 인터넷 주소는 기기의 브라우저로 연다. 요청은 모두 따로 도는 스레드에서 차례로 보낸다. */
class RemoteEditorView : public juce::AudioProcessorEditor, private juce::Thread, private juce::Timer
{
public:
    using Cancelled = std::function<bool()>;
    /** request: 브리지에 메시지 하나 보내고 답을 기다린다 (스레드에서 부른다). cancelled 가 참이 되면 그만 기다린다. */
    using Request = std::function<juce::ValueTree (juce::ValueTree, int timeoutMs, const Cancelled&)>;

    /** alive: 플러그인 프로세스가 살아 있나. */
    RemoteEditorView (juce::AudioProcessor& p, Request request, std::function<bool()> alive)
        : juce::AudioProcessorEditor (p), juce::Thread ("Pulse plug-in screen"), request_ (std::move (request)), alive_ (std::move (alive))
    {
        setOpaque (true);
        // X 서버 화면은 앱 화면과 따로인 안드로이드 화면이다: 여는 동안부터 앱이 자기 OpenGL 을 내려놓고 있게 한다
        if (winscreen::available())
            getProperties().set (winscreen::nativeSurface, true);
        setSize (720, 420);
        keys_.setButtonText (juce::String::fromUTF8 ("글자 넣기"));
        keys_.setTooltip (juce::String::fromUTF8 ("플러그인의 글자 칸을 먼저 톡 하고 눌러요"));
        keys_.setWantsKeyboardFocus (false);
        keys_.onClick = [this] { askText(); };
        addChildComponent (keys_);
        file_.setButtonText (juce::String::fromUTF8 ("파일 넣기"));
        file_.setTooltip (juce::String::fromUTF8 ("받은 라이선스 파일 등을 플러그인이 찾는 Downloads 폴더에 넣어요"));
        file_.setWantsKeyboardFocus (false);
        file_.onClick = [] { if (onAddFile) onAddFile(); };
        addChildComponent (file_);
        restart_.setButtonText (juce::String::fromUTF8 ("다시 켜기"));
        restart_.setTooltip (juce::String::fromUTF8 ("플러그인을 껐다 켜요. 설정은 마지막으로 저장된 대로예요"));
        restart_.setWantsKeyboardFocus (false);
        restart_.onClick = [this]
        {
            // 이 화면이 그 안에서 지워지므로 단추 처리가 끝난 뒤에
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<RemoteEditorView> (this)]
                                             { if (safe != nullptr && onRestart) onRestart (safe->processor); });
        };
        addChildComponent (restart_);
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

    /** "파일 넣기" 를 눌렀을 때 (앱 화면이 파일 고르기를 연다). 없으면 단추도 없다. */
    static inline std::function<void()> onAddFile;

    /** "다시 켜기" 를 눌렀을 때 (답이 없거나 끝난 플러그인). 이 화면은 그 안에서 지워진다. */
    static inline std::function<void (juce::AudioProcessor&)> onRestart;

    /** 플러그인이 부탁에 답하고 있나: 답이 없으면(멈췄거나 아주 바쁘면) 위 띠에 알리고 다시 켤 수 있게 한다. */
    enum class Health { fine, silent, ended };
    Health health() const { return health_.load(); }

    // 시험용
    bool isOpen() const { return opened_.load(); }
    juce::Button& restartButton() { return restart_; }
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

    /** 앱 안 X 서버 화면으로 보이는 중인가. */
    bool usesScreen() const { return x11_.load(); }
    /** 앱 안 X 서버 화면 (usesScreen 일 때). 키워 보기와 옮기기는 이 화면이 스스로 한다. */
    winscreen::View* screen() const { return screen_.get(); }
    /** X 화면 그림 (시험용). 그림을 담아 보내는 길이면 snapshot() 과 같다. */
    juce::Image screenSnapshot() { return screen_ != nullptr && screen_->attached() ? screen_->capture (3000) : snapshot(); }
    /** 화면에 손가락을 댄 것처럼 (시험용, winscreen::View::touchForTest). */
    std::vector<int> touchForTest (juce::Point<float> at, float spread = 1.0f) { return screen_ != nullptr ? screen_->touchForTest (at, spread) : std::vector<int>(); }
    /** 화면 상태를 글로 (시험 · 문제 찾기용). */
    juce::String describeScreen() { return screen_ != nullptr ? screen_->describe() : juce::String ("no screen"); }

    /** 그림이 계속 한 가지 색뿐이면 (플러그인이 이 기기에서 그리지 못함) 알림을 띄운다. */
    bool looksBlank() const { return blank_.load(); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff101010));
        if (screen_ != nullptr)
        {
            const auto note = healthNote().isNotEmpty() ? healthNote()
                            : blank_.load() ? juce::String::fromUTF8 ("이 플러그인은 아직 화면을 그리지 못해요. 소리는 그대로 나요.\n"
                                                                      "위의 '간단히' · '파라미터' 보기에서 조작할 수 있어요.")
                                            : note_;
            if (note.isNotEmpty())
            {
                g.setColour (juce::Colours::white.withAlpha (0.85f));
                g.setFont (juce::FontOptions (14.0f));
                auto line = getLocalBounds().removeFromTop (barHeight()).withTrimmedLeft (12);
                for (auto* b : { &keys_, &file_, &restart_ })
                    if (b->isVisible())
                        line.setRight (juce::jmin (line.getRight(), b->getX() - 6));
                g.drawFittedText (note, line, juce::Justification::centredLeft, 2);
            }
            return;
        }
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
        if (const auto note = healthNote(); note.isNotEmpty() && image_.isValid())
        {
            auto bar = getLocalBounds().removeFromTop (42);
            g.setColour (juce::Colour (0xe6101010));
            g.fillRect (bar);
            g.setColour (juce::Colours::white.withAlpha (0.85f));
            g.setFont (juce::FontOptions (14.0f));
            g.drawFittedText (note, bar.withTrimmedLeft (12).withRight (restart_.getX() - 6), juce::Justification::centredLeft, 2);
        }
    }

    void resized() override
    {
        if (screen_ != nullptr)
        {
            // X 화면은 안드로이드 뷰라 그 위에 JUCE 단추를 그릴 수 없다: 위 띠에 단추, 아래가 화면
            auto r = getLocalBounds();
            auto bar = r.removeFromTop (barHeight());
            keys_.setBounds (bar.removeFromRight (96).withHeight (normalBar).reduced (3));
            file_.setBounds (bar.removeFromRight (96).withHeight (normalBar).reduced (3));
            restart_.setBounds (bar.removeFromRight (96).withHeight (normalBar).reduced (3));
            screen_->setBounds (r);
            return;
        }
        keys_.setBounds (getWidth() - 96, 6, 90, 30);
        file_.setBounds (getWidth() - 192, 6, 90, 30);
        restart_.setBounds (getWidth() - 288, 6, 90, 30);
    }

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
        checkScreen();
        if (repaintNeeded_.exchange (false))
            repaint();
        if (const auto h = health_.load(); h != shownHealth_)
        {
            shownHealth_ = h;
            repaint();
        }
        keys_.setVisible (opened_.load());
        file_.setVisible (opened_.load() && onAddFile != nullptr);
        restart_.setVisible (shownHealth_ != Health::fine && onRestart != nullptr);
        if (++ticks_ % 10 == 0 && opened_.load())
            openLinks();
    }

    /** 플러그인이 연 인터넷 주소 (세럼의 인증 단추 등) 를 기기의 브라우저로. */
    void openLinks()
    {
        for (const auto& link : takeOpenedLinks())
        {
            note_ = winscreen::openLink (link) ? juce::String::fromUTF8 ("인터넷 창을 열었어요. 거기서 받은 라이선스 파일은 '파일 넣기' 로 넣어 주세요.")
                                               : juce::String::fromUTF8 ("이 주소를 열 앱이 없어요: ") + link;
            repaint();
        }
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

    juce::String healthNote() const
    {
        switch (health_.load())
        {
            case Health::silent: return juce::String::fromUTF8 ("플러그인이 답하지 않아요. 바쁜 중일 수 있어요. 계속 이러면 다시 켜 주세요.");
            case Health::ended:  return juce::String::fromUTF8 ("플러그인이 꺼졌어요.");
            case Health::fine:   break;
        }
        return {};
    }

    /** 부탁 하나 (화면 스레드가 아닌 이 스레드에서). 화면을 닫으면 기다리지 않고 돌아온다. */
    juce::ValueTree ask (juce::ValueTree v, int timeoutMs)
    {
        const auto r = request_ (std::move (v), timeoutMs, [this] { return threadShouldExit(); });
        lastAsked_ = juce::Time::getMillisecondCounter();
        if (! threadShouldExit())
            health_ = r.isValid() ? Health::fine : alive_ != nullptr && ! alive_() ? Health::ended : Health::silent;
        return r;
    }

    void run() override
    {
        auto open = pdbridge_msg ("editorOpen");
        const auto r = ask (open, 90000);
        if (threadShouldExit())
        {
            closeRemote(); // 여는 중에 닫았다
            return;
        }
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
        if ((bool) r["x11"] && winscreen::running())
        {
            x11_ = true;
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<RemoteEditorView> (this)]
                                             { if (safe != nullptr) safe->showScreen(); });
        }
        else
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<RemoteEditorView> (this)]
                                             { if (safe != nullptr) safe->getProperties().remove (winscreen::nativeSurface); });
        bool first = true;
        juce::uint32 lastFrame = 0, lastRedraw = 0;
        const auto openedAt = juce::Time::getMillisecondCounter();
        size_t redraws = 0;
        while (! threadShouldExit())
        {
            std::deque<Input> batch;
            {
                const juce::ScopedLock sl (queueLock_);
                batch.swap (inputs_);
            }
            for (auto& in : batch)
            {
                auto v = pdbridge_msg ("editorInput");
                v.setProperty ("action", in.action, nullptr);
                v.setProperty ("x", in.x, nullptr);
                v.setProperty ("y", in.y, nullptr);
                v.setProperty ("delta", in.delta, nullptr);
                v.setProperty ("text", in.text, nullptr);
                v.setProperty ("key", in.key, nullptr);
                ask (v, 3000);
            }
            if (x11_.load())
            {
                // 화면은 X 서버가 바로 보여 준다: 글자 넣기만 보낸다.
                // 바뀔 때만 그리는 플러그인은 창이 자리를 잡기 전에 나간 첫 그림이 사라지면 손댈 때까지 비어 있다:
                // 열고 나서 몇 번, 그리고 빈 화면을 알아챘을 때 창 전체를 다시 그리게 한다 (담아 온 그림은 버린다)
                static constexpr juce::uint32 redrawAfter[] = { 400, 1500, 4000 };
                const auto due = redraws < std::size (redrawAfter) && juce::Time::getMillisecondCounter() - openedAt >= redrawAfter[redraws];
                if (due)
                    ++redraws;
                if (due || redrawWanted_.exchange (false))
                {
                    auto f = pdbridge_msg ("editorFrame");
                    f.setProperty ("redrawOnly", true, nullptr);
                    f.setProperty ("full", false, nullptr);
                    f.setProperty ("method", 1, nullptr);
                    ask (f, 8000);
                }
                else if (juce::Time::getMillisecondCounter() - lastAsked_ > 2500)
                    ask (pdbridge_msg ("ping"), 6000); // 화면이 멈춘 것을 알아채게
                wait (50);
                continue;
            }
            // 손가락을 움직이는 동안은 자주 (약 20장/초), 가만히 있으면 덜 자주 (약 6장/초)
            const auto now = juce::Time::getMillisecondCounter();
            const auto busy = now - lastInput_ < 1500;
            if (first || now - lastFrame >= (busy ? 45u : 160u))
            {
                lastFrame = now;
                auto f = pdbridge_msg ("editorFrame");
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
                const auto reply = ask (f, 8000);
                if (reply.isValid() && (bool) reply["ok"])
                {
                    first = false;
                    apply (reply);
                }
            }
            wait (busy ? 10 : 40);
        }
        closeRemote();
    }

    /** 플러그인 창을 닫게 한다. 답하던 플러그인이면 닫힐 때까지 잠깐 기다린다 (화면을 떼기 전에 창이 먼저 없어지게). */
    void closeRemote()
    {
        const auto until = juce::Time::getMillisecondCounter() + 2000;
        request_ (pdbridge_msg ("editorClose"), 2000, [until, wait = health_.load() == Health::fine && opened_.load()]
                  { return ! wait || juce::Time::getMillisecondCounter() > until; });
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

    /** 앱 안 X 서버 화면을 붙인다 (메시지 스레드). */
    void showScreen()
    {
        int w, h;
        {
            const juce::ScopedLock sl (lock_);
            w = juce::jmax (100, editorW_);
            h = juce::jmax (100, editorH_);
        }
        screen_ = std::make_unique<winscreen::View>();
        addAndMakeVisible (*screen_);
        if (! screen_->attach())
        {
            removeChildComponent (screen_.get());
            screen_.reset();
            x11_ = false; // 그림을 담아 보내는 길로
            getProperties().remove (winscreen::nativeSurface);
            return;
        }
        screen_->setContentSize (w, h);
        keys_.toFront (false);
        file_.toFront (false);
        // 플러그인 크기로 한 번 알린 뒤 늘였다 줄였다 할 수 있게 (변환으로 줄이면 안드로이드 뷰가 따라 줄지 않는다)
        setSize (w, h + barHeight());
        nextScreenCheck_ = juce::Time::getMillisecondCounter() + 6000; // 큰 플러그인은 첫 그림까지 몇 초 걸린다
        screenChecks_ = 0;
        setResizable (true, false);
        resized();
        repaint();
    }

    /** 앱 안 X 서버 화면이 비어 있으면 (플러그인이 그리지 못함) 위 띠에 안내를 띄우고, 그려지면 거둔다.
        화면은 가리지 않는다: 늦게 그려지는 플러그인도 있다. 한 번 그려진 것을 보면 더 보지 않는다. */
    void checkScreen()
    {
        constexpr int maxChecks = 20;
        const auto now = juce::Time::getMillisecondCounter();
        if (screen_ == nullptr || screenChecks_ >= maxChecks || now < nextScreenCheck_ || ! isShowing())
            return;
        ++screenChecks_;
        nextScreenCheck_ = now + 3000;
        const auto blank = screen_->looksBlank();
        if (! blank)
            screenChecks_ = maxChecks;
        else
            redrawWanted_ = true;
        if (blank_.exchange (blank) != blank)
        {
            resized();
            repaint();
        }
    }

    static constexpr int normalBar = 36;
    int barHeight() const { return blank_.load() ? 48 : normalBar; }

    static juce::ValueTree pdbridge_msg (const char* name) { return juce::ValueTree (juce::Identifier (name)); }

    Request request_;
    std::function<bool()> alive_;
    std::atomic<Health> health_ { Health::fine };
    Health shownHealth_ = Health::fine;
    juce::uint32 lastAsked_ = 0; // 부탁하는 스레드만
    juce::CriticalSection lock_, queueLock_;
    juce::Image image_;
    int frameW_ = 0, frameH_ = 0, editorW_ = 0, editorH_ = 0;
    juce::String error_, windows_;
    std::atomic<int> method_ { -1 };
    std::deque<Input> inputs_;
    std::atomic<bool> opened_ { false }, sizeChanged_ { false }, repaintNeeded_ { false }, blank_ { false }, x11_ { false }, redrawWanted_ { false };
    std::unique_ptr<winscreen::View> screen_;
    juce::uint32 firstUniform_ = 0, nextScreenCheck_ = 0;
    int screenChecks_ = 0, ticks_ = 0;
    juce::String note_; // 위 띠에 보이는 한 줄
    std::atomic<int> frames_ { 0 };
    std::atomic<juce::uint32> lastInput_ { 0 };
    juce::Point<int> pressAt_;
    juce::uint32 pressTime_ = 0;
    Press pressState_ = Press::none;
    juce::TextButton keys_, file_, restart_;
};

} // namespace pd::bridge
