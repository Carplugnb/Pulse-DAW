#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "AppSettings.h"
#include "../engine/Session.h"
#include "../input/PointerInput.h"
#include "Components.h"
#include "Haptics.h"
#include "Theme.h"

namespace pd
{

/** 오디오 리전 편집기: 고른 오디오 리전의 파형을 크게 보고,
    Flex 를 켜면 박(트랜지언트)을 손가락으로 옮겨 그 사이를 늘이고 줄인다 (음높이 그대로).
    - 파형을 톡 = 가까운 트랜지언트(없으면 그 자리)에 Flex 마커. 마커나 트랜지언트를 끌면 옮긴다 (마디 격자에 붙는다)
    - 마커를 길게 = 지우기 메뉴, 빈 곳을 길게 = Flex 켜고 끄기 · 트랜지언트마다 마커 · 마커 모두 지우기
    - 핀치 = 확대, 끌기(마커·트랜지언트가 아닌 곳) = 옆으로 넘기기 */
class AudioRegionEditor : public juce::Component, private PointerInput::Listener, private Session::Listener, private juce::Timer,
                          private juce::ChangeListener
{
public:
    explicit AudioRegionEditor (Session& s) : session_ (s)
    {
        formats_.registerBasicFormats();
        session_.addListener (this);
        ui::style (flex_, ui::Variant::secondary);
        flex_.setClickingTogglesState (false);
        flex_.setTooltip (ui::u8 ("TimeBend: 박을 옮겨 그 사이를 늘이고 줄여요 (음높이 그대로)"));
        flex_.onClick = [this]
        {
            if (auto* c = clip())
            {
                session_.setClipFlex (*c, ! session_.clipFlexOn (*c));
                haptics::tick();
                refreshButtons();
                repaint();
            }
        };
        addAndMakeVisible (flex_);
        ui::style (reset_, ui::Variant::ghost);
        reset_.onClick = [this] { if (auto* c = clip()) { session_.resetFlex (*c); repaint(); } };
        addAndMakeVisible (reset_);
        ui::style (fit_, ui::Variant::ghost);
        fit_.onClick = [this] { zoom_ = 1.0; scroll_ = 0.0; layoutBar(); repaint(); };
        addAndMakeVisible (fit_);
        // 음높이: 단선율 녹음의 음을 막대로 보고 위아래로 끌어 옮긴다 (원본은 그대로, 새 파일로)
        pitch_.setTooltip (ui::u8 ("음높이: 음(막대)을 위아래로 끌어 옮겨요. 두 번 톡 = 가장 가까운 반음에"));
        pitch_.onClick = [this]
        {
            pitchMode_ = ! pitchMode_;
            if (pitchMode_)
                takeMode_ = false;
            haptics::tick();
            if (pitchMode_)
                requestNotes();
            refreshButtons();
            repaint();
        };
        addAndMakeVisible (pitch_);
        ui::style (correct_, ui::Variant::ghost);
        correct_.setTooltip (ui::u8 ("모든 음을 가장 가까운 반음에 맞춰요 (되돌리기 한 번)"));
        correct_.onClick = [this]
        {
            if (auto* c = clip())
            {
                const auto fixedCount = session_.correctPitch (*c, 1.0f);
                if (session_.onAudioNotice)
                    session_.onAudioNotice (fixedCount > 0 ? ui::u8 ("음 ") + juce::String (fixedCount) + ui::u8 ("개를 반음에 맞췄어요")
                                                            : ui::u8 ("고칠 음이 없어요 (이미 반음에 맞아요)"));
                requestNotes();
                repaint();
            }
        };
        addAndMakeVisible (correct_);
        // 테이크: 루프 녹음의 바퀴들을 줄로 보고, 줄을 손가락으로 쓸어 그 구간에 그 테이크를 고른다 (컴핑)
        takes_.setTooltip (ui::u8 ("테이크: 줄을 쓸어 그 구간에 그 테이크를 골라요"));
        takes_.onClick = [this]
        {
            takeMode_ = ! takeMode_;
            if (takeMode_)
                pitchMode_ = false;
            zoom_ = 1.0;
            scroll_ = 0.0;
            haptics::tick();
            refreshButtons();
            repaint();
        };
        addChildComponent (takes_);
        startTimerHz (20);
    }

    ~AudioRegionEditor() override
    {
        session_.removeListener (this);
        if (thumb_ != nullptr)
            thumb_->removeChangeListener (this);
    }

    /** 지금 고른 오디오 리전 (편곡의 리전이나 Loop Grid 칸의 루프). */
    te::AudioClipBase* clip() const { return dynamic_cast<te::AudioClipBase*> (session_.selectedAnyClip()); }

    static constexpr float barH = 44.0f, rulerH = 26.0f;

    // ---- 배치 (시험에서도 쓴다): 리전 안의 박 ↔ x ----
    juce::Rectangle<float> waveArea() const { return getLocalBounds().toFloat().withTrimmedTop (barH + rulerH).reduced (8.0f, 6.0f); }
    double startBeat() const
    {
        auto* c = clip();
        if (c == nullptr)
            return 0.0;
        if (takeMode_)
            if (const auto g = group(); ! g.empty())
                return session_.clipStartBeat (*g.front());
        return session_.clipStartBeat (*c);
    }
    double lengthBeats() const
    {
        auto* c = clip();
        if (c == nullptr)
            return 1.0;
        if (takeMode_)
            if (const auto g = group(); ! g.empty())
                return juce::jmax (0.25, session_.clipStartBeat (*g.back()) + session_.clipLengthBeats (*g.back()) - session_.clipStartBeat (*g.front()));
        return juce::jmax (0.25, session_.clipLengthBeats (*c));
    }
    /** 테이크 고르기: 같은 녹음의 조각들. */
    std::vector<te::AudioClipBase*> group() const { auto* c = clip(); return c != nullptr ? session_.takeGroup (*c) : std::vector<te::AudioClipBase*>(); }
    int takeCount() const { auto* c = clip(); return c != nullptr ? session_.clipTakeCount (*c) : 0; }
    juce::Rectangle<float> laneBounds (int take) const
    {
        const auto a = waveArea();
        const auto n = juce::jmax (1, takeCount());
        const auto h = a.getHeight() / (float) n;
        return { a.getX(), a.getY() + h * (float) take, a.getWidth(), h };
    }
    bool takeMode() const { return takeMode_; }
    juce::TextButton& takesButton() { return takes_; }
    float beatToX (double beat) const
    {
        const auto a = waveArea();
        return a.getX() + (float) (((beat - startBeat()) / lengthBeats() * zoom_ - scroll_) * a.getWidth());
    }
    double xToBeat (float x) const
    {
        const auto a = waveArea();
        return startBeat() + (((double) (x - a.getX()) / a.getWidth() + scroll_) / zoom_) * lengthBeats();
    }
    /** 들리는 시각(리전 안의 초) ↔ x */
    float secondsToX (double warpSeconds) const { auto* c = clip(); return c != nullptr ? beatToX (session_.beatAtClipSeconds (*c, warpSeconds)) : 0.0f; }
    double xToSeconds (float x) const { auto* c = clip(); return c != nullptr ? session_.clipSecondsAtBeat (*c, xToBeat (x)) : 0.0; }
    juce::Point<float> markerHandle (int index) const
    {
        auto* c = clip();
        if (c == nullptr)
            return {};
        const auto m = session_.flexMarkers (*c);
        if (! juce::isPositiveAndBelow (index, (int) m.size()))
            return {};
        return { secondsToX (m[(size_t) index].warpSeconds), waveArea().getY() + 12.0f };
    }
    juce::Point<float> transientPoint (int index)
    {
        auto* c = clip();
        if (c == nullptr)
            return {};
        const auto t = session_.transientSeconds (*c);
        if (! juce::isPositiveAndBelow (index, (int) t.size()))
            return {};
        return { secondsToX (session_.flexWarpAt (*c, t[(size_t) index])), waveArea().getCentreY() };
    }
    PointerInput& pointer() { return pointer_; }
    juce::TextButton& flexButton() { return flex_; }
    juce::TextButton& pitchButton() { return pitch_; }
    juce::TextButton& correctButton() { return correct_; }
    bool pitchMode() const { return pitchMode_; }
    bool notesReady() const { return notesFile_ == currentFile() && ! notesPending_; }
    int numNotes() const { return (int) notes_.size(); }
    const pitch::Note& note (int i) const { return notes_[(size_t) i]; }

    /** 음 막대가 그려지는 자리 (음 · 화면 확대에 따라). */
    juce::Rectangle<float> noteBounds (int index) const
    {
        auto* c = clip();
        if (c == nullptr || ! juce::isPositiveAndBelow (index, (int) notes_.size()))
            return {};
        const auto& n = notes_[(size_t) index];
        const auto x0 = secondsToX (session_.flexWarpAt (*c, n.start)), x1 = secondsToX (session_.flexWarpAt (*c, n.end));
        const auto midi = n.midi + (index == dragNote_ ? dragShift_ : 0.0f);
        return { x0, midiToY (midi) - noteH * 0.5f, juce::jmax (4.0f, x1 - x0), noteH };
    }
    float midiToY (float midi) const
    {
        const auto a = waveArea().reduced (0.0f, noteH);
        const auto span = juce::jmax (6.0f, highMidi_ - lowMidi_);
        return a.getBottom() - (midi - lowMidi_) / span * a.getHeight();
    }
    float pixelsPerSemitone() const { return waveArea().reduced (0.0f, noteH).getHeight() / juce::jmax (6.0f, highMidi_ - lowMidi_); }
    static constexpr float noteH = 18.0f;

    void mouseDown (const juce::MouseEvent& e) override { pointer_.mouseDown (e); }
    void mouseDrag (const juce::MouseEvent& e) override { pointer_.mouseDrag (e); }
    void mouseUp (const juce::MouseEvent& e) override { pointer_.mouseUp (e); }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override { pointer_.mouseWheelMove (e, w); }
    void mouseMagnify (const juce::MouseEvent& e, float s) override { pointer_.mouseMagnify (e, s); }

    void resized() override { layoutBar(); }

    /** 도구 줄. 세워 든 휴대폰에서는 지금 쓸 일이 있는 단추에만 자리를 준다. */
    void layoutBar()
    {
        auto bar = getLocalBounds().removeFromTop ((int) barH).reduced (8, 6);
        const auto narrow = bar.getWidth() < 480;
        const auto gap = narrow ? 4 : 6;
        const auto put = [&] (juce::TextButton& b, int width)
        {
            b.setBounds (bar.removeFromLeft (width));
            bar.removeFromLeft (gap);
        };
        put (flex_, 86);
        put (pitch_, narrow ? 64 : 76);
        if (takes_.isVisible() || ! narrow)
            put (takes_, narrow ? 64 : 76);
        // 모드에 맞는 보조 단추 하나 (TimeBend: 마커 지우기, 음높이: 음 맞추기)
        auto& extra = pitchMode_ ? correct_ : reset_;
        reset_.setVisible (! pitchMode_ && ! takeMode_ && (! narrow || reset_.isEnabled()));
        correct_.setVisible (pitchMode_);
        if (extra.isVisible() || ! narrow)
            put (extra, narrow ? 104 : 120);
        // 확대한 것을 되돌리는 단추: 좁으면 확대했을 때만 (오므려도 된다)
        const auto fitWidth = narrow ? 76 : 84;
        fit_.setVisible (! narrow || (zoom_ > 1.01 && bar.getWidth() >= fitWidth));
        fit_.setBounds (bar.removeFromRight (fit_.isVisible() ? fitWidth : 0));
        titleArea_ = bar.reduced (narrow ? 4 : 8, 0);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (theme::background);
        auto* c = clip();
        const auto area = waveArea();
        g.setColour (theme::surface);
        g.fillRect (getLocalBounds().toFloat().removeFromTop (barH));
        if (c == nullptr)
        {
            g.setColour (theme::textDim);
            g.setFont (theme::font (theme::type::body));
            g.drawText (ui::u8 ("오디오 리전을 고르면 여기서 파형을 보고 TimeBend 로 박을 옮길 수 있어요."), getLocalBounds().withTrimmedTop ((int) barH),
                        juce::Justification::centred, true);
            return;
        }
        g.setColour (theme::textDim);
        g.setFont (theme::font (13.0f, true));
        g.drawText (c->getName(), titleArea_, juce::Justification::centredLeft, true);

        const auto flexOn = session_.clipFlexOn (*c);
        const auto map = session_.barMap();

        // 눈금자: 마디 · 박
        {
            const auto ruler = juce::Rectangle<float> (area.getX(), barH, area.getWidth(), rulerH);
            g.setColour (theme::surface.withAlpha (0.6f));
            g.fillRect (ruler);
            juce::Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (juce::Rectangle<float> (area.getX(), barH, area.getWidth(), (float) getHeight() - barH).toNearestInt());
            const auto from = xToBeat (area.getX()), to = xToBeat (area.getRight());
            const auto unit = juce::jmax (0.25, map.unitAt (from));
            const auto pxPerBeat = area.getWidth() * zoom_ / lengthBeats();
            const auto step = pxPerBeat * unit >= 24.0 ? unit : map.perBarAt (from);
            for (auto b = std::floor (from / step) * step; b <= to; b += step)
            {
                const auto x = beatToX (b);
                const auto isBar = std::abs (map.floorToBar (b + 1.0e-6) - b) < 1.0e-6;
                g.setColour (isBar ? theme::lineMid : theme::line);
                g.fillRect (x, barH + (isBar ? 0.0f : rulerH * 0.6f), 1.0f, (float) getHeight());
                if (isBar)
                {
                    g.setColour (theme::textDim);
                    g.setFont (theme::small (11.0f, true));
                    g.drawText (juce::String (map.barAt (b + 1.0e-6) + 1), juce::Rectangle<float> (x + 3.0f, barH + 2.0f, 40.0f, rulerH - 4.0f),
                                juce::Justification::centredLeft, false);
                }
            }
        }

        // 파형: 화면의 세로줄마다 들리는 시각 → (Flex 를 거쳐) 파일 시각 → 그 구간의 최소·최대
        auto* thumb = thumbnailFor (*c);
        {
            juce::Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (area.toNearestInt());
            g.setColour (theme::surface);
            g.fillRoundedRectangle (area, 6.0f);
            const auto colour = session_.clipColour (*c).isTransparent() ? theme::blue : session_.clipColour (*c);
            g.setColour (colour.withAlpha (0.85f));
            if (takeMode_ && takeCount() >= 2 && thumb != nullptr)
                paintTakes (g, *c, *thumb, area, colour);
            else if (thumb != nullptr && thumb->getTotalLength() > 0.0)
            {
                const auto mid = area.getCentreY(), half = area.getHeight() * 0.46f;
                for (float x = area.getX(); x < area.getRight(); x += 1.0f)
                {
                    const auto s0 = session_.flexSourceAt (*c, xToSeconds (x)), s1 = session_.flexSourceAt (*c, xToSeconds (x + 1.0f));
                    if (s1 <= 0.0 || s0 >= thumb->getTotalLength())
                        continue;
                    float lo = 0.0f, hi = 0.0f;
                    thumb->getApproximateMinMax (juce::jmax (0.0, s0), juce::jmax (s0 + 1.0e-4, s1), 0, lo, hi);
                    g.fillRect (x, mid - hi * half, 1.0f, juce::jmax (1.0f, (hi - lo) * half));
                }
            }
            // 트랜지언트: 아래쪽 짧은 눈금 (Flex 가 켜져 있으면 진하게)
            g.setColour (theme::text.withAlpha (takeMode_ ? 0.0f : flexOn ? 0.55f : 0.25f));
            for (auto t : session_.transientSeconds (*c))
            {
                const auto x = secondsToX (session_.flexWarpAt (*c, t));
                if (x >= area.getX() && x <= area.getRight())
                    g.fillRect (x - 0.5f, area.getBottom() - 14.0f, 1.0f, 14.0f);
            }
            // Flex 마커 (처음·끝 마커는 그리지 않는다)
            if (flexOn)
            {
                const auto markers = session_.flexMarkers (*c);
                for (int i = 1; i + 1 < (int) markers.size(); ++i)
                {
                    const auto x = secondsToX (markers[(size_t) i].warpSeconds);
                    const auto active = i == dragMarker_;
                    g.setColour (theme::orange.withAlpha (active ? 1.0f : 0.85f));
                    g.fillRect (x - (active ? 1.0f : 0.75f), area.getY(), active ? 2.0f : 1.5f, area.getHeight());
                    g.fillEllipse (juce::Rectangle<float> (14.0f, 14.0f).withCentre ({ x, area.getY() + 12.0f }));
                }
            }
            if (pitchMode_)
                paintNotes (g, *c, area);
        }

        // 재생 위치
        const auto px = beatToX (session_.positionBeats());
        if (px >= area.getX() && px <= area.getRight())
        {
            g.setColour (theme::playhead);
            g.fillRect (px - 0.5f, barH, 1.0f, (float) getHeight() - barH);
        }
        if (! flexOn && ! pitchMode_ && ! takeMode_)
        {
            // 파형 위에 겹쳐도 읽히게 바탕을 깐다
            const auto text = ui::u8 ("TimeBend를 켜면 박(아래 눈금)을 끌어 옮길 수 있어요");
            const auto font = theme::small (12.0f);
            const auto width = juce::GlyphArrangement::getStringWidth (font, text) + 16.0f;
            const auto box = area.reduced (8.0f).removeFromTop (24.0f).removeFromLeft (width);
            g.setColour (theme::surfaceHigh.withAlpha (0.92f));
            g.fillRoundedRectangle (box, 8.0f);
            g.setColour (theme::text);
            g.setFont (font);
            g.drawFittedText (text, box.reduced (8.0f, 0.0f).toNearestInt(), juce::Justification::centredLeft, 1);
        }
    }

private:
    juce::AudioThumbnail* thumbnailFor (te::AudioClipBase& c)
    {
        const auto file = c.getAudioFile().getFile();
        if (file != thumbFile_)
        {
            if (thumb_ != nullptr)
                thumb_->removeChangeListener (this);
            thumb_ = std::make_unique<juce::AudioThumbnail> (256, formats_, thumbCache_);
            thumb_->setSource (new juce::FileInputSource (file));
            thumb_->addChangeListener (this);
            thumbFile_ = file;
        }
        return thumb_.get();
    }

    void changeListenerCallback (juce::ChangeBroadcaster*) override { repaint(); }

    int markerAt (juce::Point<float> p, PointerKind kind) const
    {
        auto* c = clip();
        if (c == nullptr || ! session_.clipFlexOn (*c))
            return -1;
        const auto markers = session_.flexMarkers (*c);
        const auto reach = kind == PointerKind::touch ? 18.0f : 8.0f;
        int best = -1;
        float bestD = reach;
        for (int i = 1; i + 1 < (int) markers.size(); ++i)
        {
            const auto d = std::abs (secondsToX (markers[(size_t) i].warpSeconds) - p.x);
            if (d <= bestD)
            {
                best = i;
                bestD = d;
            }
        }
        return best;
    }

    /** 그 자리에서 가장 가까운 트랜지언트의 들리는 시각 (reach 안에 없으면 -1). */
    double transientNear (float x, float reach)
    {
        auto* c = clip();
        if (c == nullptr)
            return -1.0;
        double best = -1.0;
        float bestD = reach;
        for (auto t : session_.transientSeconds (*c))
        {
            const auto w = session_.flexWarpAt (*c, t);
            const auto d = std::abs (secondsToX (w) - x);
            if (d <= bestD)
            {
                best = w;
                bestD = d;
            }
        }
        return best;
    }

    juce::File currentFile() const { auto* c = clip(); return c != nullptr ? c->getAudioFile().getFile() : juce::File(); }

    void paintTakes (juce::Graphics& g, te::AudioClipBase& c, juce::AudioThumbnail& thumb, juce::Rectangle<float> area, juce::Colour colour)
    {
        const auto pieces = group();
        if (pieces.empty())
            return;
        auto& first = *pieces.front();
        const auto n = takeCount();
        for (int k = 0; k < n; ++k)
        {
            const auto lane = laneBounds (k);
            g.setColour (k % 2 == 0 ? theme::surface : theme::surface.brighter (0.04f));
            g.fillRect (lane);
            // 이 테이크가 골라진 구간 (밝게)
            for (auto* p : pieces)
                if (session_.clipTake (*p) == k)
                {
                    const auto x0 = beatToX (session_.clipStartBeat (*p)), x1 = beatToX (session_.clipStartBeat (*p) + session_.clipLengthBeats (*p));
                    g.setColour (colour.withAlpha (0.28f));
                    g.fillRect (juce::Rectangle<float> (x0, lane.getY(), x1 - x0, lane.getHeight()));
                }
            // 파형: 화면 세로줄마다 그 테이크의 파일 시각
            const auto mid = lane.getCentreY(), half = lane.getHeight() * 0.42f;
            for (float x = area.getX(); x < area.getRight(); x += 1.0f)
            {
                const auto b0 = xToBeat (x), b1 = xToBeat (x + 1.0f);
                const auto s0 = session_.takeSourceSeconds (first, k, b0), s1 = session_.takeSourceSeconds (first, k, b1);
                if (s1 <= 0.0 || s0 >= thumb.getTotalLength())
                    continue;
                bool chosen = false;
                for (auto* p : pieces)
                    if (session_.clipTake (*p) == k && b0 >= session_.clipStartBeat (*p) && b0 < session_.clipStartBeat (*p) + session_.clipLengthBeats (*p))
                        chosen = true;
                float lo = 0.0f, hi = 0.0f;
                thumb.getApproximateMinMax (juce::jmax (0.0, s0), juce::jmax (s0 + 1.0e-4, s1), 0, lo, hi);
                g.setColour (chosen ? colour : theme::textDim.withAlpha (0.55f));
                g.fillRect (x, mid - hi * half, 1.0f, juce::jmax (1.0f, (hi - lo) * half));
            }
            g.setColour (theme::text);
            g.setFont (theme::small (11.0f, true));
            g.drawText (ui::u8 ("테이크 ") + juce::String (k + 1), lane.reduced (6.0f, 2.0f), juce::Justification::topLeft, false);
            g.setColour (theme::separator);
            g.fillRect (lane.getX(), lane.getBottom() - 1.0f, lane.getWidth(), 1.0f);
        }
        // 쓸고 있는 구간
        if (sweepLane_ >= 0)
        {
            const auto lane = laneBounds (sweepLane_);
            const auto x0 = juce::jmin (sweepFrom_, sweepTo_), x1 = juce::jmax (sweepFrom_, sweepTo_);
            g.setColour (theme::text.withAlpha (0.25f));
            g.fillRect (juce::Rectangle<float> (x0, lane.getY(), juce::jmax (2.0f, x1 - x0), lane.getHeight()));
            g.setColour (theme::text);
            g.drawRect (juce::Rectangle<float> (x0, lane.getY(), juce::jmax (2.0f, x1 - x0), lane.getHeight()), 1.5f);
        }
        juce::ignoreUnused (c);
    }

    int laneAt (juce::Point<float> p) const
    {
        for (int k = 0; k < takeCount(); ++k)
            if (laneBounds (k).contains (p))
                return k;
        return -1;
    }

    /** 쓸어 고른 구간 (박, 1/16 박자에 붙인다). */
    void applySweep (int lane, float xa, float xb, bool tapped)
    {
        auto* c = clip();
        if (c == nullptr || lane < 0)
            return;
        double from = xToBeat (juce::jmin (xa, xb)), to = xToBeat (juce::jmax (xa, xb));
        if (tapped)
        {
            // 톡 = 그 조각 전체를 그 테이크로
            for (auto* p : group())
                if (from >= session_.clipStartBeat (*p) && from < session_.clipStartBeat (*p) + session_.clipLengthBeats (*p))
                {
                    from = session_.clipStartBeat (*p);
                    to = from + session_.clipLengthBeats (*p);
                }
        }
        else
        {
            from = std::round (from * 4.0) / 4.0;
            to = std::round (to * 4.0) / 4.0;
        }
        from = juce::jmax (from, startBeat());
        to = juce::jmin (to, startBeat() + lengthBeats());
        if (to - from < 0.05)
            return;
        auto* track = dynamic_cast<te::AudioTrack*> (c->getTrack());
        session_.compTake (*c, from, to, lane);
        // 고른 자리의 조각을 고른 채로 (합쳐지며 원래 조각이 없어졌을 수 있다)
        for (auto* p : session_.takeGroup (*c))
            if (from >= session_.clipStartBeat (*p) - 1.0e-4 && from < session_.clipStartBeat (*p) + session_.clipLengthBeats (*p))
                session_.select (track, p);
        haptics::tick();
    }

    /** 음 찾기는 뒤에서 (수십 초 녹음이면 1초 넘게 걸린다). 끝나면 그린다. */
    void requestNotes()
    {
        const auto file = currentFile();
        if (file == juce::File() || (file == notesFile_ && ! notesPending_) || (notesPending_ && pendingFile_ == file))
            return;
        notesPending_ = true;
        pendingFile_ = file;
        juce::Component::SafePointer<AudioRegionEditor> safe (this);
        juce::Thread::launch ([safe, file]
        {
            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
            auto found = reader != nullptr ? pitch::detectNotes (*reader) : std::vector<pitch::Note>();
            juce::MessageManager::callAsync ([safe, file, found = std::move (found)]
            {
                if (safe == nullptr || safe->pendingFile_ != file)
                    return;
                safe->notes_ = found;
                safe->notesFile_ = file;
                safe->notesPending_ = false;
                safe->updatePitchRange();
                safe->repaint();
            });
        });
    }

    void updatePitchRange()
    {
        if (notes_.empty())
        {
            lowMidi_ = 48.0f;
            highMidi_ = 72.0f;
            return;
        }
        lowMidi_ = 200.0f;
        highMidi_ = 0.0f;
        for (auto& n : notes_)
        {
            lowMidi_ = juce::jmin (lowMidi_, n.midi);
            highMidi_ = juce::jmax (highMidi_, n.midi);
        }
        // 위아래로 옮길 자리 (5 반음씩)
        lowMidi_ = std::floor (lowMidi_) - 5.0f;
        highMidi_ = std::ceil (highMidi_) + 5.0f;
    }

    void paintNotes (juce::Graphics& g, te::AudioClipBase& c, juce::Rectangle<float> area)
    {
        g.setColour (theme::background.withAlpha (0.55f));
        g.fillRect (area);
        if (! notesReady())
        {
            g.setColour (theme::text);
            g.setFont (theme::small (12.0f));
            g.drawText (ui::u8 ("음을 찾는 중…"), area.reduced (10.0f).removeFromTop (20.0f), juce::Justification::topLeft, false);
            return;
        }
        // 반음 격자: C 는 이름과 진하게
        for (int m = (int) std::ceil (lowMidi_); m <= (int) highMidi_; ++m)
        {
            const auto y = midiToY ((float) m);
            const auto isC = ((m % 12) + 12) % 12 == 0;
            g.setColour (isC ? theme::lineStrong : theme::line);
            g.fillRect (area.getX(), y, area.getWidth(), 1.0f);
            if (isC)
            {
                g.setColour (theme::textDim);
                g.setFont (theme::small (10.0f));
                g.drawText (pitch::noteName (m), juce::Rectangle<float> (area.getX() + 4.0f, y - 13.0f, 40.0f, 12.0f), juce::Justification::centredLeft, false);
            }
        }
        if (notes_.empty())
        {
            g.setColour (theme::text);
            g.setFont (theme::small (12.0f));
            g.drawText (ui::u8 ("음을 찾지 못했어요 (목소리 · 악기 하나만 녹음한 리전에서 돼요)"), area.reduced (10.0f).removeFromTop (20.0f),
                        juce::Justification::topLeft, false);
            return;
        }
        juce::ignoreUnused (c);
        const auto colour = theme::orange;
        for (int i = 0; i < (int) notes_.size(); ++i)
        {
            const auto r = noteBounds (i);
            if (r.getRight() < area.getX() || r.getX() > area.getRight())
                continue;
            const auto& n = notes_[(size_t) i];
            const auto dragging = i == dragNote_;
            if (dragging && std::abs (dragShift_) > 0.01f)
            {
                // 원래 자리는 흐리게
                auto from = r.withY (midiToY (n.midi) - noteH * 0.5f);
                g.setColour (colour.withAlpha (0.25f));
                g.fillRoundedRectangle (from, 4.0f);
            }
            g.setColour (colour.withAlpha (dragging ? 1.0f : 0.85f));
            g.fillRoundedRectangle (r, 4.0f);
            // 반음에서 벗어난 만큼 (가운데 선)
            const auto shown = n.midi + (dragging ? dragShift_ : 0.0f);
            const auto cents = (shown - std::round (shown)) * 100.0f;
            if (r.getWidth() > 34.0f)
            {
                g.setColour (theme::onOrange);
                g.setFont (theme::small (10.5f, true));
                auto text = pitch::noteName ((int) std::lround (shown));
                if (std::abs (cents) >= 5.0f)
                    text << " " << (cents > 0 ? "+" : "") << juce::roundToInt (cents);
                g.drawText (text, r.reduced (4.0f, 0.0f), juce::Justification::centredLeft, false);
            }
        }
    }

    int noteAt (juce::Point<float> p, PointerKind kind) const
    {
        const auto reach = kind == PointerKind::touch ? 12.0f : 4.0f;
        for (int i = 0; i < (int) notes_.size(); ++i)
            if (noteBounds (i).expanded (reach * 0.5f, reach).contains (p))
                return i;
        return -1;
    }

    void applyNoteShift (int index, float semis)
    {
        auto* c = clip();
        if (c == nullptr || ! juce::isPositiveAndBelow (index, (int) notes_.size()) || std::abs (semis) < 0.01f)
            return;
        const auto n = notes_[(size_t) index];
        if (session_.shiftPitchNotes (*c, { { n, semis } }))
        {
            // 새 파일이 생겼다: 음은 같은 자리 (옮긴 음만 높이가 바뀐다) → 바로 그리고, 뒤에서 다시 잰다
            notes_[(size_t) index].midi += semis;
            notesFile_ = currentFile();
            haptics::tick();
            requestNotes();
        }
    }

    // ---- 입력 ----
    void pointerDown (const PointerEvent& ev) override
    {
        downPos_ = lastPos_ = ev.pos;
        moved_ = false;
        dragMarker_ = -1;
        panning_ = false;
        firstMove_ = true;
        dragNote_ = -1;
        dragShift_ = 0.0f;
        auto* c = clip();
        if (c == nullptr || ! waveArea().expanded (0.0f, 30.0f).contains (ev.pos))
            return;
        if (pitchMode_)
        {
            if (notesReady())
                dragNote_ = noteAt (ev.pos, ev.kind);
            return;
        }
        if (takeMode_ && takeCount() >= 2)
        {
            sweepLane_ = laneAt (ev.pos);
            sweepFrom_ = sweepTo_ = ev.pos.x;
            return;
        }
        dragMarker_ = markerAt (ev.pos, ev.kind);
        pendingTransient_ = dragMarker_ < 0 && session_.clipFlexOn (*c) ? transientNear (ev.pos.x, ev.kind == PointerKind::touch ? 16.0f : 8.0f) : -1.0;
    }

    void pointerDrag (const PointerEvent& ev) override
    {
        if (! moved_ && ev.pos.getDistanceFrom (downPos_) > 6.0f)
            moved_ = true;
        auto* c = clip();
        if (c == nullptr || ! moved_)
            return;
        if (takeMode_ && sweepLane_ >= 0)
        {
            sweepTo_ = juce::jlimit (waveArea().getX(), waveArea().getRight(), ev.pos.x);
            repaint();
            return;
        }
        if (pitchMode_ && dragNote_ >= 0)
        {
            // 위아래로: 반음 단위로 붙는다 (끝 높이가 딱 반음이 되게)
            const auto& n = notes_[(size_t) dragNote_];
            const auto raw = (float) (downPos_.y - ev.pos.y) / pixelsPerSemitone();
            dragShift_ = std::round (n.midi + raw) - n.midi;
            if (std::abs (raw) < 0.35f)
                dragShift_ = 0.0f; // 손이 조금 흔들린 것은 그대로
            repaint();
            return;
        }
        // 트랜지언트를 잡고 끌기 시작하면 그 자리에 마커를 만들고 그 마커를 끈다
        if (dragMarker_ < 0 && pendingTransient_ >= 0.0)
        {
            dragMarker_ = session_.addFlexMarker (*c, pendingTransient_);
            firstMove_ = false; // 넣기와 옮기기를 한 단계로
            pendingTransient_ = -1.0;
        }
        if (dragMarker_ > 0)
        {
            auto target = xToSeconds (ev.pos.x);
            // 박 격자에 붙는다 (손가락 근처 8px)
            const auto beat = xToBeat (ev.pos.x);
            const auto grid = 0.25;
            const auto snapped = std::round (beat / grid) * grid;
            if (std::abs (beatToX (snapped) - ev.pos.x) < 8.0f)
                target = session_.clipSecondsAtBeat (*c, snapped);
            const juce::ScopedValueSetter<bool> svs (inDrag_, true);
            if (firstMove_)
                session_.moveFlexMarker (*c, dragMarker_, target, true);
            else
            {
                Session::ScopedSameTransaction same (session_);
                session_.moveFlexMarker (*c, dragMarker_, target, false);
            }
            firstMove_ = false;
            repaint();
            return;
        }
        // 그 밖: 옆으로 넘기기
        panning_ = true;
        scroll_ = juce::jlimit (0.0, juce::jmax (0.0, zoom_ - 1.0), scroll_ - (double) (ev.pos.x - lastPos_.x) / waveArea().getWidth());
        lastPos_ = ev.pos;
        repaint();
    }

    void pointerUp (const PointerEvent& ev) override
    {
        if (takeMode_)
        {
            const auto lane = sweepLane_;
            sweepLane_ = -1;
            if (lane >= 0)
                applySweep (lane, sweepFrom_, moved_ ? sweepTo_ : sweepFrom_, ! moved_);
            repaint();
            return;
        }
        if (pitchMode_)
        {
            const auto note = dragNote_;
            const auto shift = dragShift_;
            dragNote_ = -1;
            dragShift_ = 0.0f;
            if (note >= 0 && moved_)
                applyNoteShift (note, shift);
            else if (note >= 0 && ev.clicks >= 2)
                applyNoteShift (note, -notes_[(size_t) note].cents() / 100.0f); // 두 번 톡 = 가장 가까운 반음에
            repaint();
            return;
        }
        auto* c = clip();
        if (c != nullptr && ! moved_ && waveArea().contains (ev.pos) && session_.clipFlexOn (*c) && dragMarker_ < 0)
        {
            // 톡 = 가까운 트랜지언트(없으면 그 자리)에 마커
            const auto near = transientNear (ev.pos.x, ev.kind == PointerKind::touch ? 24.0f : 10.0f);
            if (session_.addFlexMarker (*c, near >= 0.0 ? near : xToSeconds (ev.pos.x)) > 0)
                haptics::tick();
        }
        dragMarker_ = -1;
        pendingTransient_ = -1.0;
        repaint();
    }

    void pointerCancel() override
    {
        sweepLane_ = -1;
        dragNote_ = -1;
        dragShift_ = 0.0f;
        dragMarker_ = -1;
        pendingTransient_ = -1.0;
        repaint();
    }

    void contextRequested (const PointerEvent& ev) override
    {
        auto* c = clip();
        if (c == nullptr)
            return;
        juce::PopupMenu m;
        const auto marker = markerAt (ev.pos, ev.kind);
        const auto id = c->itemID;
        const auto withClip = [this, id] (std::function<void (te::AudioClipBase&)> fn)
        {
            return [this, id, fn = std::move (fn)]
            {
                if (auto* clipNow = dynamic_cast<te::AudioClipBase*> (te::findClipForID (session_.edit(), id)))
                    fn (*clipNow);
                refreshButtons();
                repaint();
            };
        };
        if (marker > 0)
        {
            m.addSectionHeader (ui::u8 ("TimeBend 마커"));
            m.addItem (ui::u8 ("마커 지우기"), withClip ([this, marker] (te::AudioClipBase& clip) { session_.removeFlexMarker (clip, marker); }));
        }
        else
        {
            m.addSectionHeader (c->getName());
            m.addItem (session_.clipFlexOn (*c) ? ui::u8 ("TimeBend 끄기") : ui::u8 ("TimeBend 켜기"),
                       withClip ([this] (te::AudioClipBase& clip) { session_.setClipFlex (clip, ! session_.clipFlexOn (clip)); }));
            m.addItem (ui::u8 ("트랜지언트마다 마커 넣기"), withClip ([this] (te::AudioClipBase& clip)
            {
                session_.batch ("TimeBend markers", [&]
                {
                    for (auto t : session_.transientSeconds (clip))
                        session_.addFlexMarker (clip, session_.flexWarpAt (clip, t));
                });
            }));
            m.addItem (ui::u8 ("마커 모두 지우기 (원래대로)"), session_.flexMarkers (*c).size() > 2, false,
                       withClip ([this] (te::AudioClipBase& clip) { session_.resetFlex (clip); }));
        }
        haptics::tick();
        ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (this).withStandardItemHeight (44)
                             .withTargetScreenArea (localAreaToGlobal (juce::Rectangle<int> (1, 1).withPosition (ev.pos.toInt()))));
    }

    void panZoom (juce::Point<float> centre, juce::Point<float> delta, float scaleX, float) override
    {
        const auto a = waveArea();
        const auto anchor = ((double) (centre.x - a.getX()) / a.getWidth() + scroll_) / zoom_;
        zoom_ = juce::jlimit (1.0, 64.0, zoom_ * scaleX);
        scroll_ = juce::jlimit (0.0, juce::jmax (0.0, zoom_ - 1.0), anchor * zoom_ - (double) (centre.x - a.getX()) / a.getWidth()
                                                                      - (double) delta.x / a.getWidth());
        layoutBar();
        repaint();
    }

    void refreshButtons()
    {
        auto* c = clip();
        const auto on = c != nullptr && session_.clipFlexOn (*c);
        flex_.setButtonText (on ? ui::u8 ("TimeBend 켬") : ui::u8 ("TimeBend"));
        ui::style (flex_, on ? ui::Variant::primary : ui::Variant::secondary);
        flex_.setEnabled (c != nullptr && ! pitchMode_);
        reset_.setEnabled (c != nullptr && on && session_.flexMarkers (*c).size() > 2);
        ui::style (pitch_, pitchMode_ ? ui::Variant::primary : ui::Variant::secondary);
        pitch_.setEnabled (c != nullptr);
        correct_.setEnabled (c != nullptr && notesReady() && ! notes_.empty());
        if (pitchMode_ && c != nullptr && currentFile() != notesFile_)
            requestNotes();
        const auto hasTakes = c != nullptr && session_.clipTakeCount (*c) >= 2;
        takes_.setVisible (hasTakes);
        if (! hasTakes)
            takeMode_ = false;
        ui::style (takes_, takeMode_ ? ui::Variant::primary : ui::Variant::secondary);
        flex_.setEnabled (c != nullptr && ! pitchMode_ && ! takeMode_);
        layoutBar();
    }

    void selectionChanged() override
    {
        auto* c = clip();
        const auto id = c != nullptr ? c->itemID : te::EditItemID();
        if (id != shownId_)
        {
            shownId_ = id;
            zoom_ = 1.0;
            scroll_ = 0.0;
        }
        refreshButtons();
        repaint();
    }
    void editReplaced() override { selectionChanged(); }

    void timerCallback() override
    {
        if (! isShowing())
            return;
        const auto pos = session_.positionBeats();
        if (! juce::approximatelyEqual (pos, lastPlayhead_) || ++idle_ % 10 == 0)
        {
            lastPlayhead_ = pos;
            // 재생 위치 따라가기: 확대한 파형에서 재생 위치가 화면 밖으로 나가면 한 쪽 넘긴다
            if (session_.isPlaying() && settings::catchPlayhead() && ! inDrag_ && ! pointer_.held() && zoom_ > 1.0 + 1.0e-6
                && pos >= startBeat() && pos <= startBeat() + lengthBeats())
            {
                const auto a = waveArea();
                const auto x = beatToX (pos);
                if (x > (float) a.getRight() - 16.0f || x < (float) a.getX())
                {
                    const auto frac = (pos - startBeat()) / lengthBeats() * zoom_;
                    scroll_ = juce::jlimit (0.0, juce::jmax (0.0, zoom_ - 1.0), frac - 0.1);
                }
            }
            if (! inDrag_)
                refreshButtons();
            repaint();
        }
    }

    Session& session_;
    PointerInput pointer_ { *this };
    juce::AudioFormatManager formats_;
    juce::AudioThumbnailCache thumbCache_ { 8 };
    std::unique_ptr<juce::AudioThumbnail> thumb_;
    juce::File thumbFile_;
    juce::TextButton flex_ { "TimeBend" }, reset_ { ui::u8 ("마커 지우기") }, fit_ { ui::u8 ("전체 보기") },
        pitch_ { ui::u8 ("음높이") }, correct_ { ui::u8 ("반음에 맞추기") };
    juce::TextButton takes_ { ui::u8 ("테이크") };
    bool pitchMode_ = false, notesPending_ = false, takeMode_ = false;
    int sweepLane_ = -1;
    float sweepFrom_ = 0.0f, sweepTo_ = 0.0f;
    std::vector<pitch::Note> notes_;
    juce::File notesFile_, pendingFile_;
    float lowMidi_ = 48.0f, highMidi_ = 72.0f, dragShift_ = 0.0f;
    int dragNote_ = -1;
    juce::Rectangle<int> titleArea_;
    te::EditItemID shownId_;
    double zoom_ = 1.0, scroll_ = 0.0, lastPlayhead_ = -1.0, pendingTransient_ = -1.0;
    juce::Point<float> downPos_, lastPos_;
    bool moved_ = false, panning_ = false, firstMove_ = true, inDrag_ = false;
    int dragMarker_ = -1, idle_ = 0;
};

} // namespace pd
