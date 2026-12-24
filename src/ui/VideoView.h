#pragma once

#include "Components.h"
#include "Haptics.h"
#include "Icons.h"
#include "../engine/VideoTrack.h"

namespace pd
{

/** 영상 창의 속: 재생 위치의 그림. 톡 = 재생 · 멈춤, 끌기 = 앞뒤로 훑기. 아래 줄: 지금 시각 · 영상이 시작하는 자리 · 더 보기. */
class VideoView : public juce::Component, private juce::Timer, private juce::ChangeListener
{
public:
    explicit VideoView (Session& s) : session_ (s), video_ (s.video())
    {
        setOpaque (true);
        ui::style (start_, ui::Variant::secondary);
        start_.onClick = [this] { showStartMenu(); };
        addAndMakeVisible (start_);
        more_.onClick = [this] { showMenu(); };
        addAndMakeVisible (more_);
        video_.addChangeListener (this);
        changeListenerCallback (nullptr);
        startTimerHz (30);
    }
    ~VideoView() override
    {
        video_.removeChangeListener (this);
        video_.rest();
    }

    /** "영상과 함께 내보내기" */
    std::function<void()> onExport;
    juce::Button& startButton() { return start_; }
    const juce::Image& shown() const { return image_; }
    static int barHeight() { return 44; }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colours::black);
        const auto r = pictureArea();
        if (image_.isValid())
            g.drawImage (image_, juce::RectanglePlacement (juce::RectanglePlacement::centred).appliedTo (image_.getBounds().toFloat(), r.toFloat()));
        else
        {
            const auto problem = video_.problem();
            const auto t = now() - video_.start();
            g.setColour (juce::Colours::white.withAlpha (0.7f));
            g.setFont (theme::font (theme::type::label));
            g.drawFittedText (problem.isNotEmpty() ? problem : t < 0.0 ? ui::u8 ("영상은 ") + clock (video_.start()) + ui::u8 (" 에 시작해요") : video_.info().seconds > 0.0 && t > video_.info().seconds ? ui::u8 ("영상이 끝났어요") : ui::u8 ("여는 중…"),
                              r.reduced (12), juce::Justification::centred, 3);
        }
        auto bar = getLocalBounds().removeFromBottom (barHeight());
        g.setColour (theme::surfaceHigh);
        g.fillRect (bar);
        g.setColour (theme::textDim);
        g.setFont (theme::small (theme::type::label));
        g.drawText (clock (juce::jmax (0.0, now() - video_.start())), bar.withTrimmedLeft (12).withWidth (64), juce::Justification::centredLeft);
    }
    void resized() override
    {
        auto bar = getLocalBounds().removeFromBottom (barHeight()).reduced (6, 4);
        more_.setBounds (bar.removeFromRight (44));
        bar.removeFromLeft (70);
        start_.setBounds (bar.withTrimmedRight (4));
        const auto side = juce::jmax (pictureArea().getWidth(), pictureArea().getHeight());
        const auto scale = juce::Component::getApproximateScaleFactorForComponent (this) * (getPeer() != nullptr ? (float) getPeer()->getPlatformScaleFactor() : 1.0f);
        video_.setMaxSide (juce::roundToInt ((float) side * scale));
    }

    void mouseDown (const juce::MouseEvent& e) override { scrubFrom_ = pictureArea().contains (e.getPosition()) ? now() : -1.0; }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (scrubFrom_ < 0.0 || std::abs (e.getDistanceFromDragStartX()) < 8)
            return;
        // 창 너비만큼 끌면 10초
        const auto to = juce::jmax (0.0, scrubFrom_ + 10.0 * e.getDistanceFromDragStartX() / juce::jmax (1, getWidth()));
        session_.seek (session_.secondsToBeats (to));
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (scrubFrom_ >= 0.0 && std::abs (e.getDistanceFromDragStartX()) < 8 && e.getDistanceFromDragStart() < 12)
        {
            haptics::tick();
            session_.togglePlay();
        }
        scrubFrom_ = -1.0;
    }

private:
    double now() const { return session_.beatsToSeconds (session_.positionBeats()); }
    juce::Rectangle<int> pictureArea() const { return getLocalBounds().withTrimmedBottom (barHeight()); }
    static juce::String clock (double seconds)
    {
        const auto tenths = (int) std::floor (seconds * 10.0 + 0.0001);
        return juce::String (tenths / 600) + ":" + juce::String (tenths / 10 % 60).paddedLeft ('0', 2) + "." + juce::String (tenths % 10);
    }

    void showStartMenu()
    {
        juce::PopupMenu m;
        m.addSectionHeader (ui::u8 ("영상의 처음을 곡의 어디에 둘까요"));
        m.addItem (ui::u8 ("곡의 처음"), true, video_.start() < 0.001, [this] { video_.setStart (0.0); });
        m.addItem (ui::u8 ("지금 재생 위치 (") + clock (now()) + ")", [this] { video_.setStart (now()); });
        m.addSeparator();
        m.addItem (ui::u8 ("0.1초 앞으로"), video_.start() > 0.0, false, [this] { video_.setStart (video_.start() - 0.1); });
        m.addItem (ui::u8 ("0.1초 뒤로"), [this] { video_.setStart (video_.start() + 0.1); });
        ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (&start_).withStandardItemHeight (44));
    }
    void showMenu()
    {
        juce::PopupMenu m;
        m.addItem (ui::u8 ("이 영상과 함께 내보내기 (mp4)"), Session::canExport (Session::ExportOptions::Format::mp4), false, [this] { if (onExport) onExport(); });
        m.addSeparator();
        m.addItem (ui::u8 ("영상 떼기 (소리 트랙은 그대로)"), [this] { video_.remove(); });
        ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (&more_).withStandardItemHeight (44));
    }

    void changeListenerCallback (juce::ChangeBroadcaster*) override
    {
        start_.setButtonText (video_.start() < 0.001 ? ui::u8 ("곡의 처음부터") : clock (video_.start()) + ui::u8 (" 부터"));
        repaint();
    }
    void timerCallback() override
    {
        if (auto* window = getParentComponent(); window == nullptr || ! window->isVisible())
            return; // 첫 화면이 덮고 있다
        const auto t = now();
        const auto image = video_.at (t);
        const auto tenth = (int) (t * 10.0);
        if (image != image_ || tenth != tenth_)
        {
            const auto same = image == image_;
            image_ = image;
            tenth_ = tenth;
            repaint (same && image.isValid() ? getLocalBounds().removeFromBottom (barHeight()).removeFromLeft (80) : getLocalBounds());
        }
    }

    Session& session_;
    VideoTrack& video_;
    juce::TextButton start_;
    IconButton more_ { ui::u8 ("영상 더 보기"), icons::Kind::more };
    juce::Image image_;
    int tenth_ = -1;
    double scrubFrom_ = -1.0;
};

} // namespace pd
