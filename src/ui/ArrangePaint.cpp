// 트랙 화면 그리기: 레인 · 격자 · 리전 · 파형 · 눈금자 · 코드 줄 · 움직임
#include "Motion.h"
#include "../engine/PerfLog.h"
#include "ArrangeView.h"
#include "Haptics.h"
#include "AppSettings.h"
#include "../plugins/BuiltIns.h"
#include "SampleDrag.h"
#include "../engine/SampleLibrary.h"
#include "ArrangeInternal.h"

namespace pd
{

void ArrangeView::paintMotion (juce::Graphics& g)
{
    const auto now = juce::Time::getMillisecondCounterHiRes();

    // 지운 리전: 그 자리에서 살짝 줄며 흐려진다
    for (const auto& ghost : clipGhosts_)
    {
        const auto t = juce::jlimit (0.0f, 1.0f, (float) ((now - ghost.startMs) / 180.0));
        const auto k = theme::motion::ease (t);
        const auto b = ghost.bounds.withSizeKeepingCentre (ghost.bounds.getWidth() * (1.0f - 0.08f * k), ghost.bounds.getHeight() * (1.0f - 0.3f * k));
        g.setColour (ghost.colour.withMultipliedAlpha (0.85f * (1.0f - k)));
        g.fillRoundedRectangle (b, 4.0f);
    }

    // 새로 고른 리전: 테두리가 한 번 밖으로 퍼지며 사라진다
    if (! selectFlash_.empty())
    {
        const auto list = rows();
        for (const auto& [id, start] : selectFlash_)
        {
            auto* c = te::findClipForID (session_.edit(), id);
            if (c == nullptr || c->getClipSlot() != nullptr) // Loop Grid 칸의 루프는 트랙 화면에 없다
                continue;
            const auto row = list.indexOf (dynamic_cast<te::AudioTrack*> (c->getTrack()));
            if (row < 0)
                continue;
            const auto t = juce::jlimit (0.0f, 1.0f, (float) ((now - start) / 260.0));
            const auto k = theme::motion::ease (t);
            const auto b = clipBounds (*c, row).expanded (1.0f + 5.0f * k);
            g.setColour (theme::text.withAlpha (0.55f * (1.0f - t)));
            g.drawRoundedRectangle (b, 5.0f + 3.0f * k, 2.0f);
        }
    }
}

/** 고른 리전의 양 끝에 "잡고 당기는" 손잡이. 끄는 동안에는 잡은 쪽만 강조색으로, 새 길이와 함께. */
void ArrangeView::paintTrimHandles (juce::Graphics& g)
{
    auto* clip = session_.selectedAnyClip();
    if (clip == nullptr || ! trimHandlesShown() || (drag_ == Drag::move && moved_))
        return;
    const auto index = rows().indexOf (dynamic_cast<te::AudioTrack*> (clip->getTrack()));
    if (index < 0)
        return;

    const auto pulling = moved_ && dragClipId_ == clip->itemID && (drag_ == Drag::resize || drag_ == Drag::trimStart);
    for (const auto end : { trimhandle::End::start, trimhandle::End::end })
    {
        const auto held = dragClipId_ == clip->itemID && drag_ == (end == trimhandle::End::start ? Drag::trimStart : Drag::resize);
        if (! pulling)
        {
            if (const auto r = trimHandleBounds (*clip, index, end); ! r.isEmpty())
                trimhandle::draw (g, r, held);
            continue;
        }
        if (! held)
            continue;
        const auto start = drag_ == Drag::trimStart ? ghostStart_ : session_.clipStartBeat (*clip);
        const auto b = clipBounds (*clip, index).withX (beatToX (start)).withWidth ((float) (ghostLength_ * pixelsPerBeat_));
        const auto r = trimHandleIn (b, dynamic_cast<te::AudioClipBase*> (clip) != nullptr, end);
        trimhandle::draw (g, r, true);
        trimhandle::drawReadout (g, r, trimhandle::lengthText (ghostLength_, session_.beatsPerBarAt (start)),
                                 { lanesLeft(), rulerHeight + 2.0f, (float) getWidth() - lanesLeft(), (float) getHeight() - rulerHeight - 4.0f });
    }
}

void ArrangeView::paintChordLane (juce::Graphics& g)
{
    const auto left = lanesLeft(), w = (float) getWidth();
    const auto lane = juce::Rectangle<float> (left, rulerBand_, w - left, rulerHeight - rulerBand_);
    g.setColour (theme::background.interpolatedWith (theme::surface, 0.55f));
    g.fillRect (lane);

    juce::Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (lane.toNearestInt());
    const auto dirty = g.getClipBounds().toFloat();
    if (dirty.isEmpty())
        return;
    const auto events = session_.chordEvents();
    const auto playing = session_.chordIndexAt (session_.positionBeats());
    const auto font = theme::font (13.0f, true);
    const auto draw = [&] (juce::Rectangle<float> b, const juce::String& name, bool current, float alpha)
    {
        g.setColour ((current ? theme::primary : theme::raisedHi).withAlpha (alpha));
        g.fillRoundedRectangle (b.reduced (1.0f, 0.0f), 6.0f);
        g.setColour ((current ? theme::onPrimary : theme::text).withAlpha (alpha));
        g.setFont (font);
        g.drawText (name, b.reduced (8.0f, 0.0f), juce::Justification::centredLeft, true);
    };
    const auto dragging = drag_ == Drag::chord && moved_ && juce::isPositiveAndBelow (chordDragIndex_, (int) events.size());
    for (int i = 0; i < (int) events.size(); ++i)
    {
        const auto b = chordBounds (events, i);
        if (b.getRight() < left || b.getX() > w || ! b.intersects (dirty))
            continue;
        draw (b, session_.chordName (events[(size_t) i].chord), i == playing, dragging && i == chordDragIndex_ ? 0.3f : 1.0f);
    }
    if (dragging)
    {
        // 끄는 동안: 놓일 자리에 같은 너비로
        const auto b = chordBounds (events, chordDragIndex_);
        draw (b.withX (beatToX (chordDragBeat_)), session_.chordName (events[(size_t) chordDragIndex_].chord), true, 0.95f);
    }
    if (events.empty())
    {
        g.setColour (theme::textDim);
        g.setFont (theme::small (12.0f));
        g.drawText (u8 ("톡 해서 코드를 넣어요 · 리전을 길게 눌러 \"코드 찾기\"로 리전의 코드를 적어요"), lane.withTrimmedLeft (12.0f),
                    juce::Justification::centredLeft, true);
    }
}

void ArrangeView::paintOverChildren (juce::Graphics& g)
{
    // 트랙 순서 바꾸는 중: 놓일 자리에 굵은 선
    if (reorderFrom_ >= 0 && reorderTo_ >= 0 && reorderTo_ != reorderFrom_)
    {
        const auto y = trackTop (reorderTo_ > reorderFrom_ ? reorderTo_ + 1 : reorderTo_);
        g.setColour (theme::accent);
        g.fillRoundedRectangle (4.0f, y - 2.0f, (float) getWidth() - 8.0f, 4.0f, 2.0f);
    }

    if (pendingAdd_.isEmpty())
        return;

    // 새 트랙이 들어올 자리에 흐린 줄
    const auto n = rows().size();
    auto row = juce::Rectangle<float> (0.0f, trackTop (n), (float) getWidth(), (float) trackHeight_);
    if (row.getBottom() > (float) getHeight())
        row.setY ((float) getHeight() - row.getHeight());
    row = row.reduced (6.0f, 4.0f);
    g.setColour (theme::surface.withAlpha (0.92f));
    g.fillRoundedRectangle (row, 12.0f);
    g.setColour (theme::accent.withAlpha (0.55f));
    g.drawRoundedRectangle (row, 12.0f, 1.5f);
    g.setColour (theme::text);
    g.setFont (theme::font (14.0f, true));
    g.drawText (pendingAdd_ + u8 (" 추가하는 중…"), row.reduced (14.0f, 0.0f), juce::Justification::centredLeft, true);
}

/** 재생 위치 머리의 너비: 손가락 화면은 크게 (잡는 범위는 더 넓다). */
static float playheadHeadWidth() { return theme::density::pick (20.0f, 14.0f); }

juce::RectangleList<int> ArrangeView::playheadStrips (float oldX, float newX) const
{
    // 머리보다 좁으면 그 가장자리가 지워지지 않고 지나간 자리마다 남는다 (휴대폰에서 눈금자에 빗금이 남던 것)
    const auto half = playheadHeadWidth() * 0.5f + 2.0f;
    const auto strip = [this, half] (float x)
    {
        return juce::Rectangle<float> (x - half, 0.0f, half * 2.0f, (float) getHeight()).getSmallestIntegerContainer();
    };
    const auto a = strip (oldX), b = strip (newX);
    juce::RectangleList<int> strips;
    if (a.intersects (b) || a.getUnion (b).getWidth() < 80)
        strips.add (a.getUnion (b));
    else
    {
        strips.add (a);
        strips.add (b);
    }
    return strips;
}

void ArrangeView::repaintPlayheadStrip (float oldX, float newX)
{
    for (const auto& r : playheadStrips (oldX, newX))
        repaint (r);
}

juce::AudioThumbnail* ArrangeView::thumbnailFor (const juce::File& file) const
{
    // 그릴 때마다 불리므로, 이미 만든 파형이면 파일이 있는지 다시 묻지 않는다 (안드로이드의 공용 저장소는 묻는 것도 느리다)
    const auto path = file.getFullPathName();
    if (const auto found = thumbs_.find (path); found != thumbs_.end() && found->second != nullptr)
        return found->second.get();
    if (! file.existsAsFile())
        return nullptr;

    auto& t = thumbs_[path];
    {
        if (thumbFormats_.getNumKnownFormats() == 0)
            thumbFormats_.registerBasicFormats();
        t = std::make_unique<juce::AudioThumbnail> (512, thumbFormats_, thumbCache_);
        t->addChangeListener (const_cast<ArrangeView*> (this));
        t->setSource (new juce::FileInputSource (file));
    }
    return t.get();
}

//==============================================================================
void ArrangeView::drawClip (juce::Graphics& g, const te::Clip& c, juce::Rectangle<float> b, juce::Colour colour, bool selected,
                            double trimmedStart, double length) const
{
    if (b.getRight() < lanesLeft() || b.getX() > (float) getWidth())
        return;
    // 다시 그릴 칸에 안 걸치면 아무것도 하지 않는다 (재생 중에는 초마다 30번, 재생 위치의 좁은 줄만 다시 그린다)
    const auto dirty = g.getClipBounds().toFloat();
    if (! dirty.intersects (b.expanded (2.0f)))
        return;

    // 리전에 따로 정한 색이 있으면 그 색, 음소거한 리전은 빛바랜 색
    if (const auto own = session_.clipColour (c); ! own.isTransparent())
        colour = own.withAlpha (colour.getAlpha());
    const auto muted = session_.isClipMuted (c);
    if (muted)
        colour = colour.withMultipliedSaturation (0.12f).withMultipliedBrightness (0.7f).withMultipliedAlpha (0.6f);

    // 리전: 트랙 색 몸통 + 조금 진한 머리띠, 노트는 어두운 선. 선택되면 밝아지고 흰 테두리.
    const auto corner = 4.0f;
    const auto body = selected ? colour.brighter (0.15f) : colour.withMultipliedBrightness (0.78f);
    theme::drawCard (g, b, body.withMultipliedSaturation (0.85f), corner);

    const auto titleHeight = juce::jmin (16.0f, b.getHeight() * 0.32f);
    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (b.toNearestInt());

        g.setColour (selected ? colour.brighter (0.3f) : colour);
        g.fillRect (b.withHeight (titleHeight));

        // 이름은 리전 앞이 화면 왼쪽으로 밀려 나가도 보이는 왼쪽 끝에 붙어 있게 (확대해 스크롤하면 이름이 사라졌다)
        auto title = b.withHeight (titleHeight + 2.0f);
        if (title.getX() < lanesLeft())
            title.setLeft (juce::jmin (lanesLeft(), title.getRight() - 30.0f));
        // 앞 손잡이가 이름의 첫 글자를 가리지 않게 (낮은 줄에서는 손잡이가 머리띠까지 올라온다)
        if (selected && trimHandlesShown() && session_.selectedAnyClip() == &c)
            if (const auto grip = trimHandleIn (b, dynamic_cast<const te::AudioClipBase*> (&c) != nullptr, trimhandle::End::start);
                grip.getY() < title.getBottom() && grip.getRight() > title.getX())
                title.setLeft (juce::jmin (grip.getRight(), title.getRight() - 30.0f));
        if (title.getWidth() > 30.0f && title.intersects (dirty))
        {
            g.setColour (juce::Colours::black.withAlpha (0.85f));
            g.setFont (theme::font (juce::jmin (12.5f, titleHeight - 3.0f), true));
            g.drawText (c.getName(), title.reduced (7.0f, 0.0f).toNearestInt(), juce::Justification::centredLeft, true);
        }

        // 오디오 리전: 파형
        if (auto* wave = dynamic_cast<const te::WaveAudioClip*> (&c))
        {
            const auto file = const_cast<te::WaveAudioClip*> (wave)->getAudioFile().getFile();
            if (auto* thumb = thumbnailFor (file))
            {
                const auto area = b.withTrimmedTop (titleHeight + 2.0f).reduced (1.0f, 2.0f);
                const auto pos = c.getPosition();
                auto offset = pos.getOffset().inSeconds();
                auto seconds = pos.getLength().inSeconds();
                if (length >= 0.0)
                {
                    // 끝을 끄는 중: 파형은 제자리에 두고 보이는 데만 늘거나 준다 (전에는 고무줄처럼 늘어나 보였다)
                    const auto start = session_.clipStartBeat (c), from = session_.beatsToSeconds (start + trimmedStart);
                    offset += from - session_.beatsToSeconds (start);
                    seconds = session_.beatsToSeconds (start + trimmedStart + length) - from;
                }
                g.setColour (juce::Colours::black.withAlpha (0.6f));
                if (thumb->getTotalLength() > 0.0)
                    thumb->drawChannels (g, area.toNearestInt(), offset, offset + seconds, 1.0f);
                else
                {
                    g.setFont (theme::small (11.0f));
                    g.drawText (u8 ("파형 읽는 중…"), area.toNearestInt(), juce::Justification::centred);
                }
            }
        }

        // 페이드: 줄어드는 만큼 어둡게 덮고, 고른 리전에는 손잡이를 보인다
        if (dynamic_cast<const te::AudioClipBase*> (&c) != nullptr)
        {
            auto& clip = const_cast<te::Clip&> (c);
            const auto body = b.withTrimmedTop (titleHeight);
            const auto inW = (float) (session_.clipFadeInBeats (clip) * pixelsPerBeat_);
            const auto outW = (float) (session_.clipFadeOutBeats (clip) * pixelsPerBeat_);
            g.setColour (theme::background.withAlpha (0.6f));
            if (inW > 1.0f)
            {
                juce::Path p;
                p.addTriangle (body.getX(), body.getY(), body.getX() + inW, body.getY(), body.getX(), body.getBottom());
                g.fillPath (p);
            }
            if (outW > 1.0f)
            {
                juce::Path p;
                p.addTriangle (body.getRight(), body.getY(), body.getRight() - outW, body.getY(), body.getRight(), body.getBottom());
                g.fillPath (p);
            }
            if (selected && mode_ == Mode::trim && b.getWidth() >= 56.0f)
                for (int which : { 1, 2 })
                {
                    const auto hy = b.getY() + juce::jmin (22.0f, b.getHeight() * 0.35f);
                    const auto centre = which == 1 ? juce::Point<float> (juce::jmin (b.getRight() - 4.0f, b.getX() + juce::jmax (9.0f, inW)), hy)
                                                   : juce::Point<float> (juce::jmax (b.getX() + 4.0f, b.getRight() - juce::jmax (9.0f, outW)), hy);
                    const auto held = (drag_ == Drag::fadeIn && which == 1) || (drag_ == Drag::fadeOut && which == 2);
                    const auto r = held ? 8.0f : 6.0f;
                    g.setColour (juce::Colours::black.withAlpha (0.75f));
                    g.fillEllipse (juce::Rectangle<float> (r * 2.0f + 3.0f, r * 2.0f + 3.0f).withCentre (centre));
                    g.setColour (juce::Colours::white);
                    g.fillEllipse (juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (centre));
                }
        }

        // 노트 미리보기
        if (auto* midi = dynamic_cast<const te::MidiClip*> (&c))
        {
            const auto& notes = const_cast<te::MidiClip*> (midi)->getSequence().getNotes();
            if (! notes.isEmpty())
            {
                int lo = 127, hi = 0;
                for (auto* n : notes)
                {
                    lo = juce::jmin (lo, n->getNoteNumber());
                    hi = juce::jmax (hi, n->getNoteNumber());
                }

                const auto area = b.withTrimmedTop (titleHeight + 4.0f).reduced (3.0f, 4.0f);
                const auto range = (float) juce::jmax (8, hi - lo + 1);
                const auto rowH = juce::jmax (2.0f, area.getHeight() / range);
                const auto ppb = (float) pixelsPerBeat_;
                // 앞을 잘라 낸 리전(나누기의 뒤쪽 조각 등)은 안에 든 것이 리전보다 앞에서 시작한다
                const auto contentX = b.getX() - (float) ((session_.clipStartBeat (c) - session_.clipContentStart (c) + trimmedStart) * pixelsPerBeat_);
                g.setColour (juce::Colours::black.withAlpha (0.7f));

                for (auto* n : notes)
                {
                    const auto x = contentX + (float) n->getStartBeat().inBeats() * ppb;
                    const auto w = juce::jmax (2.0f, (float) n->getLengthBeats().inBeats() * ppb - 1.0f);
                    if (x > juce::jmin (dirty.getRight(), b.getRight()) || x + w < juce::jmax (dirty.getX(), b.getX()))
                        continue;
                    const auto y = area.getBottom() - ((float) (n->getNoteNumber() - lo) + 1.0f) * (area.getHeight() / range);
                    g.fillRect (x, y, w, juce::jmin (rowH, 3.0f));
                }
            }
        }
    }

    // Stem Separator 로 나누는 중: 다 된 만큼 밝은 띠가 차오르고 몇 % 인지
    if (const auto progress = session_.stemSplitProgress(); progress >= 0.0f && session_.stemSplitClipId() == c.itemID)
    {
        const auto band = b.withTrimmedTop (titleHeight).reduced (1.0f);
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillRect (band);
        g.setColour (theme::primary.withAlpha (0.35f));
        g.fillRect (band.withWidth (band.getWidth() * progress));
        g.setColour (theme::primary);
        g.fillRect (band.withTop (band.getBottom() - 3.0f).withWidth (band.getWidth() * progress));
        if (band.getWidth() > 90.0f)
        {
            g.setColour (theme::text);
            g.setFont (theme::font (12.0f, true));
            g.drawText (u8 ("나누는 중 ") + juce::String (juce::roundToInt (progress * 100.0f)) + "%", band.reduced (8.0f, 0.0f).toNearestInt(),
                        juce::Justification::centredLeft, true);
        }
    }

    if (selected)
    {
        g.setColour (juce::Colours::white);
        g.drawRoundedRectangle (b.reduced (0.75f), corner, 1.5f);
    }
}

void ArrangeView::paint (juce::Graphics& g)
{
    PD_PERF ("arrange.paint");
    g.fillAll (theme::background);
    noteSelection(); // 새로 고른 리전이 있으면 반짝이게

    // 지운 트랙의 헤더: 그 자리에서 납작해지며 사라진다 (아래 줄들이 미끄러져 올라와 덮는다)
    if (! headerGhosts_.empty())
    {
        const auto now = juce::Time::getMillisecondCounterHiRes();
        for (const auto& ghost : headerGhosts_)
        {
            const auto t = juce::jlimit (0.0f, 1.0f, (float) ((now - ghost.startMs) / 200.0));
            const auto k = theme::motion::ease (t);
            const auto b = ghost.bounds.withHeight (ghost.bounds.getHeight() * (1.0f - 0.6f * k));
            juce::Graphics::ScopedSaveState save (g);
            g.setOpacity (1.0f - k);
            g.setColour (theme::surface);
            g.fillRect (b);
            g.setColour (ghost.colour);
            g.fillRect (b.withWidth (4.0f));
            g.setColour (theme::text);
            g.setFont (theme::font (15.0f, true));
            g.drawFittedText (ghost.name, b.withTrimmedLeft (44.0f).withTrimmedRight (8.0f).toNearestInt(), juce::Justification::centredLeft, 1, 0.7f);
        }
    }

    const auto w = (float) getWidth();
    const auto h = (float) getHeight();
    const auto left = lanesLeft();
    const auto allTracks = rows();
    auto* selTrack = session_.selectedTrack();
    // 다시 그릴 칸 (재생 중에는 재생 위치의 좁은 줄뿐): 여기에 안 걸리는 줄 · 격자 · 리전은 건너뛴다
    const auto dirty = g.getClipBounds().toFloat();

    // 레인
    for (int i = 0; i < allTracks.size(); ++i)
    {
        const auto top = trackTop (i);
        if (top > h || top + trackHeight_ < rulerHeight || top > dirty.getBottom() || top + (float) trackHeight_ < dirty.getY())
            continue;

        g.setColour (allTracks[i] == selTrack ? theme::laneSelected : theme::background);
        g.fillRect (left, top, w - left, (float) trackHeight_);
        g.setColour (theme::separator);
        g.fillRect (left, top + (float) trackHeight_ - 1.0f, w - left, 1.0f);
    }

    // 격자
    // (박자 변화가 있으면 마디 길이가 구간마다 다르다: 마디 지도를 따라 그린다)
    const auto bars = session_.barMap();
    const auto viewEndBeat = xToBeat (w);
    const auto beatsVisible = pixelsPerBeat_ >= 10.0;
    const auto perBar = bars.perBarAt (scrollBeats_);
    const auto barStep = pixelsPerBeat_ * perBar >= 40.0 ? 1 : (pixelsPerBeat_ * perBar >= 20.0 ? 2 : 4);
    bars.forEachLine (scrollBeats_, viewEndBeat, beatsVisible, [&] (double beat, bool isBar, int)
    {
        const auto x = beatToX (beat);
        if (x >= left && x >= dirty.getX() - 2.0f && x <= dirty.getRight() + 2.0f)
            theme::gridLine (g, x, (float) rulerHeight, (float) h, isBar ? theme::lineMid : theme::line);
    });

    // 루프 구간 (레인 위로 은은하게)
    const auto loopX1 = beatToX (session_.loopStartBeat());
    const auto loopX2 = beatToX (session_.loopEndBeat());
    if (session_.loopEnabled() || session_.punchEnabled())
    {
        // 펀치를 켜 두면 그 구간이 녹음될 자리라는 뜻으로 붉게
        g.setColour ((session_.punchEnabled() ? theme::red : theme::yellow).withAlpha (0.06f));
        g.fillRect (juce::jmax (left, loopX1), rulerHeight, juce::jmax (0.0f, loopX2 - juce::jmax (left, loopX1)), h - rulerHeight);
    }

    // 클립
    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (juce::Rectangle<float> (left, rulerHeight, w - left, h - rulerHeight).toNearestInt());
        drawnClips_.clear();

        for (int i = 0; i < allTracks.size(); ++i)
        {
            const auto top = trackTop (i);
            if (top > h || top + trackHeight_ < rulerHeight)
                continue;

            // 묶음 트랙의 줄: 안에 든 트랙들의 리전을 얇은 띠로 겹쳐 보여 준다 (접어 두어도 어디에 무엇이 있는지 보이게)
            if (session_.isStack (*allTracks[i]))
            {
                const auto members = session_.stackMembers (*allTracks[i]);
                const auto area = juce::Rectangle<float> (left, top + 6.0f, w - left, (float) trackHeight_ - 15.0f);
                const auto each = juce::jlimit (3.0f, 12.0f, area.getHeight() / (float) juce::jmax (1, members.size()));
                for (int m = 0; m < members.size(); ++m)
                {
                    const auto y = area.getY() + (float) m * juce::jmin (each + 2.0f, area.getHeight() / (float) members.size());
                    for (auto* c : members[m]->getClips())
                    {
                        const auto x1 = beatToX (session_.clipStartBeat (*c));
                        const auto x2 = beatToX (session_.clipStartBeat (*c) + session_.clipLengthBeats (*c));
                        if (x2 < juce::jmax (left, dirty.getX() - 2.0f) || x1 > juce::jmin (w, dirty.getRight() + 2.0f))
                            continue;
                        auto colour = session_.clipColour (*c);
                        if (colour.isTransparent())
                            colour = members[m]->getColour();
                        g.setColour (colour.withAlpha (session_.isClipMuted (*c) ? 0.25f : 0.7f));
                        g.fillRoundedRectangle (x1 + 0.5f, y, juce::jmax (2.0f, x2 - x1 - 1.0f), each, 2.0f);
                    }
                }
                continue;
            }

            for (auto* c : allTracks[i]->getClips())
            {
                bool dragging = false;
                if (moved_ && (drag_ == Drag::move || drag_ == Drag::resize || drag_ == Drag::trimStart))
                    for (const auto& o : originals_)
                        dragging = dragging || (o.id == c->itemID && (drag_ == Drag::move || o.id == dragClipId_));

                const auto copying = drag_ == Drag::move && (copyMod_ || lastEvent_.mods.isAltDown());
                auto b = clipBounds (*c, i);
                drawClip (g, *c, b, allTracks[i]->getColour().withMultipliedAlpha (dragging && ! copying ? 0.3f : 1.0f),
                          isSelected (c) && ! dragging);
                if (b.getRight() >= left && b.getX() <= w && b.getBottom() >= rulerHeight && b.getY() <= h)
                {
                    auto own = session_.clipColour (*c);
                    drawnClips_.push_back ({ c->itemID, b, own.isTransparent() ? allTracks[i]->getColour() : own });
                }
            }
        }
        paintMotion (g);

        // 녹음 중: 녹음하는 트랙에 빨간 리전과 지금까지 친 노트
        if (session_.isRecording())
            if (auto* rt = session_.recordingTrack())
            {
                const auto index = allTracks.indexOf (rt);
                const auto notes = session_.recordedSoFar();
                const auto start = session_.recordingStartBeat();
                auto end = session_.recordingNowBeat();
                auto from = start;
                if (session_.loopEnabled() && end < start) // 루프를 한 바퀴 돌았으면 루프 전체
                {
                    from = juce::jmin (start, session_.loopStartBeat());
                    end = session_.loopEndBeat();
                }
                if (index >= 0)
                {
                    const auto top = trackTop (index);
                    const juce::Rectangle<float> b (beatToX (from), top + 5.0f, juce::jmax (4.0f, (float) ((end - from) * pixelsPerBeat_)),
                                                    (float) trackHeight_ - 13.0f);
                    g.setColour (theme::red.withAlpha (0.35f));
                    g.fillRoundedRectangle (b, 4.0f);
                    g.setColour (theme::red);
                    g.drawRoundedRectangle (b.reduced (0.5f), 4.0f, 1.0f);

                    if (! notes.empty())
                    {
                        int lo = 127, hi = 0;
                        for (const auto& n : notes) { lo = juce::jmin (lo, n.pitch); hi = juce::jmax (hi, n.pitch); }
                        const auto range = (float) juce::jmax (12, hi - lo + 1);
                        const auto body = b.reduced (2.0f, 6.0f);
                        g.setColour (juce::Colours::white.withAlpha (0.85f));
                        for (const auto& n : notes)
                        {
                            const auto y = body.getBottom() - ((float) (n.pitch - lo) + 0.5f) / range * body.getHeight();
                            g.fillRect (beatToX (n.startBeat), y - 1.0f, juce::jmax (2.0f, (float) (n.lengthBeats * pixelsPerBeat_)), 2.0f);
                        }
                    }
                }
            }

        // 끌고 있는 클립들의 새 자리
        if (moved_ && (drag_ == Drag::move || drag_ == Drag::resize || drag_ == Drag::trimStart))
        {
            for (const auto& o : originals_)
            {
                auto* c = te::findClipForID (session_.edit(), o.id);
                if (c == nullptr || (drag_ != Drag::move && o.id != dragClipId_))
                    continue;

                const auto trackIndex = drag_ == Drag::move ? o.track + ghostDeltaTracks_ : o.track;
                const auto start = drag_ == Drag::move ? o.start + ghostDeltaBeats_ : drag_ == Drag::trimStart ? ghostStart_ : o.start;
                const auto len = drag_ == Drag::move ? o.length : ghostLength_;

                const juce::Rectangle<float> b (beatToX (start), trackTop (trackIndex) + 5.0f, (float) (len * pixelsPerBeat_), (float) trackHeight_ - 13.0f);
                auto* t = allTracks[trackIndex];
                drawClip (g, *c, b, t != nullptr ? t->getColour() : theme::accent, true, drag_ == Drag::trimStart ? start - o.start : 0.0, len);
            }

            if (drag_ == Drag::move && (copyMod_ || lastEvent_.mods.isAltDown()))
            {
                g.setColour (theme::text);
                g.setFont (theme::small (12.0f, true));
                g.drawText ("+COPY", juce::Rectangle<float> (lastEvent_.pos.x + 12.0f, lastEvent_.pos.y - 24.0f, 60.0f, 16.0f), juce::Justification::centredLeft);
            }
        }
        paintTrimHandles (g);
    }

    // 오토메이션 보기: 리전 위에 곡선과 점 (눈금자·재생헤드보다는 아래)
    if (mode_ == Mode::automation)
        paintAutomation (g);

    // 눈금자
    g.setColour (theme::surface);
    g.fillRect (0.0f, 0.0f, w, rulerBand_);

    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (juce::Rectangle<float> (left, 0.0f, w - left, rulerBand_).toNearestInt());

        auto loopA = loopX1, loopB = loopX2;
        if (drag_ == Drag::ruler && moved_)
        {
            const auto a = xToBeat (downEvent_.pos.x), b = xToBeat (lastEvent_.pos.x);
            const auto start = session_.floorToBar (juce::jmin (a, b));
            loopA = beatToX (start);
            loopB = beatToX (juce::jmax (bars.barStart (bars.barAt (start) + 1), bars.ceilToBar (juce::jmax (a, b))));
        }

        // 사이클 구간: 눈금자 위쪽의 노란 띠 (꺼져 있으면 회색)
        // 펀치 녹음을 켜 두면 아래쪽 절반이 빨간 띠: 녹음은 이 구간에서만 된다
        const auto loopRect = juce::Rectangle<float> (loopA, 2.0f, loopB - loopA, 10.0f);
        g.setColour (session_.loopEnabled() || drag_ == Drag::ruler ? theme::yellow : theme::raisedHi);
        g.fillRoundedRectangle (loopRect, 2.5f);
        if (session_.punchEnabled())
        {
            g.setColour (theme::red);
            g.fillRoundedRectangle (loopRect.withTrimmedTop (5.0f), 2.5f);
        }

        g.setFont (theme::small (11.0f, true));
        bars.forEachLine (scrollBeats_, viewEndBeat, false, [&] (double beat, bool, int bar)
        {
            if (bar % barStep != 0)
                return;
            const auto x = beatToX (beat);
            if (x > dirty.getRight() || x + 46.0f < dirty.getX())
                return;
            g.setColour (theme::textDim);
            g.fillRect (x, rulerBand_ - 8.0f, 1.0f, 8.0f);
            g.drawText (juce::String (bar + 1), juce::Rectangle<float> (x + 4.0f, 13.0f, 40.0f, rulerBand_ - 15.0f), juce::Justification::centredLeft);
        });

        // 박자 변화: 그 마디 선에 박자표 꼬리표. 마디 번호를 가리지 않게 번호 오른쪽에 붙인다 (템포 꼬리표는 아래 줄)
        for (size_t i = 1; i < bars.segments.size(); ++i)
        {
            const auto& segment = bars.segments[i];
            const auto x = beatToX (segment.beat);
            if (x < left - 80.0f || x > w)
                continue;
            const auto numberWidth = juce::GlyphArrangement::getStringWidth (theme::small (11.0f, true), juce::String (segment.bar + 1));
            const auto tag = juce::Rectangle<float> (x + 4.0f + numberWidth + 4.0f, 14.0f, 30.0f, 13.0f);
            g.setColour (theme::primary.withAlpha (0.95f));
            g.fillRoundedRectangle (tag, 3.0f);
            g.fillRect (x, 2.0f, 1.5f, rulerBand_ - 2.0f); // 마디 선을 눈금자 위까지 진하게
            g.setColour (theme::onPrimary);
            g.setFont (theme::small (9.5f, true));
            g.drawText (juce::String (segment.numerator) + "/" + juce::String (segment.denominator), tag, juce::Justification::centred, false);
        }
        g.setFont (theme::small (11.0f, true));

        // 템포 변화: 눈금자 아래쪽에 작은 숫자 꼬리표
        {
            const auto tempos = session_.tempoPoints();
            // 서서히 바뀌는 구간: 두 꼬리표 사이를 잇는 선
            for (size_t i = 0; i + 1 < tempos.size(); ++i)
                if (std::abs (tempos[i].curve) < 0.999f)
                {
                    const auto x0 = juce::jmax (left, beatToX (tempos[i].beat)), x1 = juce::jmin ((float) w, beatToX (tempos[i + 1].beat));
                    if (x1 > x0)
                    {
                        g.setColour (theme::accent.withAlpha (0.9f));
                        const auto lo = rulerBand_ - 3.0f, hi = rulerBand_ - 13.0f;
                        const auto up = tempos[i + 1].bpm > tempos[i].bpm;
                        g.drawLine (x0, up ? lo : hi, x1, up ? hi : lo, 1.5f);
                    }
                }
            for (size_t i = 1; i < tempos.size(); ++i)
            {
                const auto x = beatToX (tempos[i].beat);
                if (x < left - 60.0f || x > w)
                    continue;
                const auto tag = juce::Rectangle<float> (x, rulerBand_ - 15.0f, 44.0f, 13.0f);
                g.setColour (theme::accent.withAlpha (0.9f));
                g.fillRoundedRectangle (tag, 3.0f);
                g.fillRect (x, rulerBand_ - 15.0f, 1.5f, 15.0f);
                g.setColour (theme::background);
                g.setFont (theme::small (9.5f, true));
                g.drawText (juce::String (juce::roundToInt (tempos[i].bpm)), tag, juce::Justification::centred, false);
            }
        }

        // 마커: 눈금자 위쪽 줄의 깃발 + 레인을 가로지르는 옅은 선
        {
            const juce::Colour markerColour (0xffe8b84a); // 리전·재생헤드와 겹치지 않는 호박색
            const auto all = session_.markers();
            for (int i = 0; i < (int) all.size(); ++i)
            {
                const auto flag = markerBounds (all, i);
                if (flag.getRight() < left || flag.getX() > w)
                    continue;
                g.setColour (markerColour.withAlpha (0.28f));
                g.fillRect (flag.getX(), rulerBand_, 1.0f, h - rulerBand_);
                g.setColour (markerColour);
                g.fillRoundedRectangle (flag, 3.0f);
                g.fillRect (flag.getX(), flag.getY(), 1.5f, rulerBand_ - 2.0f);
                g.setColour (theme::background);
                g.setFont (theme::small (10.5f, true));
                g.drawText (all[(size_t) i].name, flag.reduced (5.0f, 0.0f), juce::Justification::centredLeft, true);
            }
        }

        // 재생 위치
        const auto px = beatToX (session_.positionBeats());
        const auto headW = playheadHeadWidth(), headH = theme::density::pick (16.0f, 11.0f);
        juce::Path head;
        head.startNewSubPath (px - headW * 0.5f, rulerBand_ - headH - 1.0f);
        head.lineTo (px + headW * 0.5f, rulerBand_ - headH - 1.0f);
        head.lineTo (px + headW * 0.5f, rulerBand_ - headH * 0.55f);
        head.lineTo (px, rulerBand_ - 1.0f);
        head.lineTo (px - headW * 0.5f, rulerBand_ - headH * 0.55f);
        head.closeSubPath();
        g.setColour (drag_ == Drag::playhead ? theme::primary : theme::playhead);
        g.fillPath (head);
    }

    g.setColour (theme::separator);
    g.fillRect (0.0f, rulerBand_ - 1.0f, w, 1.0f);
    if (chordLaneVisible())
    {
        paintChordLane (g);
        g.setColour (theme::separator);
        g.fillRect (0.0f, rulerHeight - 1.0f, w, 1.0f);
    }

    const auto px = beatToX (session_.positionBeats());
    if (px >= left)
    {
        const auto scrub = drag_ == Drag::playhead;
        g.setColour (scrub ? theme::primary : theme::playhead);
        g.fillRect (px - (scrub ? 1.0f : 0.5f), rulerBand_, scrub ? 2.0f : 1.0f, h - rulerBand_);
        if (scrub)
        {
            // 끄는 동안 위치 (마디.박) 이름표: 손가락에 가리지 않게 헤드 옆 레인 위쪽에
            const auto label = session_.positionText (session_.positionBeats()).upToLastOccurrenceOf (".", false, false);
            const auto font = theme::font (theme::type::label, true);
            const auto tw = juce::GlyphArrangement::getStringWidth (font, label) + 20.0f;
            auto tag = juce::Rectangle<float> (px + 8.0f, rulerHeight + 6.0f, tw, 26.0f);
            if (tag.getRight() > w - 4.0f)
                tag.setX (px - 8.0f - tw);
            g.setColour (theme::primary);
            g.fillRoundedRectangle (tag, 13.0f);
            g.setColour (theme::onPrimary);
            g.setFont (font);
            g.drawText (label, tag, juce::Justification::centred);
        }
    }

    // 헤더 칸 바탕 (트랙 아래 빈 곳)
    const auto headersBottom = juce::jmax (rulerHeight, trackTop (allTracks.size()));
    g.setColour (theme::surface);
    g.fillRect (0.0f, headersBottom, left, h - headersBottom);
    g.setColour (theme::surface);
    g.fillRect (0.0f, 0.0f, left, rulerHeight - 1.0f);
    g.setColour (theme::separator);
    g.fillRect (left - 1.0f, 0.0f, 1.0f, h);

    // 왼쪽 위 칸: 프로젝트 이름 + 헤더 접기 꺾쇠 (‹ 접기 / › 펴기)
    icons::draw (g, headersFolded_ ? icons::Kind::chevronRight : icons::Kind::chevronLeft,
                 juce::Rectangle<float> (left - 28.0f, 0.0f, 24.0f, rulerBand_).withSizeKeepingCentre (20.0f, 20.0f), theme::textDim);
    if (! headersFolded_)
    {
        g.setColour (theme::text);
        g.setFont (theme::font (13.0f, true));
        g.drawText (session_.projectName(), juce::Rectangle<float> (12.0f, 0.0f, left - 44.0f, rulerBand_), juce::Justification::centredLeft, true);
    }
    if (chordLaneVisible())
    {
        // 코드 트랙 머리 칸: 이름과 메뉴 표시 (톡 = 코드 트랙 메뉴)
        const auto head = chordHeaderArea();
        g.setColour (theme::separator);
        g.fillRect (0.0f, head.getY() - 1.0f, left, 1.0f);
        g.setColour (theme::primary);
        g.fillRect (head.withWidth (4.0f).reduced (0.0f, 3.0f));
        g.setColour (theme::textDim);
        g.setFont (theme::small (12.0f, true));
        g.drawText (headersFolded_ ? u8 ("코드") : u8 ("코드 트랙"), head.withTrimmedLeft (12.0f).withTrimmedRight (30.0f), juce::Justification::centredLeft, true);
        icons::draw (g, icons::Kind::more, head.withLeft (head.getRight() - 30.0f).withSizeKeepingCentre (18.0f, 18.0f), theme::textDim);
    }

    // 범위 선택 네모
    if (drag_ == Drag::marquee && ! marquee_.isEmpty())
    {
        g.setColour (theme::primary.withAlpha (0.16f));
        g.fillRect (marquee_);
        g.setColour (theme::primary);
        g.drawRect (marquee_, 1.5f);
    }

    // 샘플을 끌고 있으면: 놓일 트랙을 칠하고, 놓일 박자에 세로선 + 이름표
    if (drop_.track > -2)
    {
        const auto x = beatToX (drop_.beat);
        const auto lane = drop_.track >= 0 ? juce::Rectangle<float> (left, trackTop (drop_.track), w - left, (float) trackHeight_)
                                           : juce::Rectangle<float> (left, trackTop (allTracks.size()), w - left, (float) trackHeight_);
        g.setColour (theme::primary.withAlpha (0.14f));
        g.fillRect (lane);
        g.setColour (theme::primary);
        g.drawRect (lane, 1.5f);
        g.fillRect (x - 1.0f, rulerHeight, 2.0f, h - rulerHeight);
        const auto label = drop_.track >= 0 ? drop_.name : juce::String::fromUTF8 ("새 트랙 · ") + drop_.name;
        const auto font = theme::font (theme::type::caption, true);
        const auto tw = juce::jmin (lane.getWidth() - 8.0f, juce::GlyphArrangement::getStringWidth (font, label) + 16.0f);
        // 새 트랙 자리가 화면 아래로 벗어나 있어도 이름표는 보이게
        auto tag = juce::Rectangle<float> (x + 4.0f, juce::jlimit (rulerHeight + 4.0f, h - 24.0f, lane.getY() + 4.0f), tw, 20.0f);
        if (tag.getRight() > w - 4.0f)
            tag.setX (x - 4.0f - tw);
        g.setColour (theme::primary);
        g.fillRoundedRectangle (tag, 10.0f);
        g.setColour (theme::onPrimary);
        g.setFont (font);
        g.drawText (label, tag.reduced (8.0f, 0.0f), juce::Justification::centredLeft, true);
    }
}

} // namespace pd
