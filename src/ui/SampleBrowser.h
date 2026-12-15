#pragma once
#include <set>

#include "../engine/PerfLog.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include "../engine/Session.h"
#include "../engine/SampleLibrary.h"
#include "Components.h"
#include "Haptics.h"
#include "SampleDrag.h"

namespace pd
{

/** 샘플 미리듣기: 오디오 장치에 콜백을 하나 더 붙여 엔진 소리와 섞어 낸다.
    "템포 맞춤"이면 샘플 BPM을 곡 템포로 늘이고 줄인 소리(음높이 그대로)를 미리 만들어 들려준다. */
class SamplePreview : private juce::ChangeListener, private juce::Timer
{
public:
    explicit SamplePreview (Session& s) : session_ (s)
    {
        formats_.registerBasicFormats();
        transport_.addChangeListener (this);
    }

    ~SamplePreview() override
    {
        stop();
        transport_.removeChangeListener (this);
        if (attached_)
            session_.deviceManager().removeAudioCallback (&player_);
        player_.setSource (nullptr);
        transport_.setSource (nullptr);
    }

    /** 재생 (같은 파일이면 멈춤). 루프면 되풀이. */
    void toggle (const samples::SampleInfo& s, bool matchTempo)
    {
        if (playing_ == s.file && transport_.isPlaying())
        {
            stop();
            return;
        }
        play (s, matchTempo);
    }

    void play (const samples::SampleInfo& s, bool matchTempo)
    {
        stop();
        if (samples::isMidiFile (s.file))
        {
            playMidi (s.file);
            return;
        }
        attach();
        std::unique_ptr<juce::AudioFormatReader> reader (formats_.createReaderFor (s.file));
        if (reader == nullptr)
            return;
        const auto sr = reader->sampleRate;

        // 템포 맞춤: 짧은 루프(30초까지)는 미리 늘여 둔다 (Signalsmith Stretch, 엔진 기본 방식)
        const auto ratio = matchTempo && s.bpm > 0 ? (float) (s.bpm / session_.bpm()) : 1.0f;
        if (std::abs (ratio - 1.0f) > 0.01f && reader->lengthInSamples < (juce::int64) (sr * 30))
        {
            juce::AudioBuffer<float> in ((int) juce::jmin (2u, reader->numChannels), (int) reader->lengthInSamples);
            reader->read (&in, 0, in.getNumSamples(), 0, true, in.getNumChannels() > 1);
            stretched_ = stretch (in, sr, ratio);
            if (stretched_.getNumSamples() > 0)
            {
                auto src = std::make_unique<juce::MemoryAudioSource> (stretched_, false, s.isLoop);
                transport_.setSource (src.get(), 0, nullptr, sr);
                memory_ = std::move (src);
                start (s.file);
                return;
            }
        }

        auto src = std::make_unique<juce::AudioFormatReaderSource> (reader.release(), true);
        src->setLooping (s.isLoop);
        transport_.setSource (src.get(), 0, nullptr, sr);
        source_ = std::move (src);
        start (s.file);
    }

    void stop()
    {
        stopMidi();
        transport_.stop();
        transport_.setSource (nullptr);
        source_.reset();
        memory_.reset();
        playing_ = juce::File();
        if (onStateChanged)
            onStateChanged();
    }

    bool isPlaying (const juce::File& f) const { return playing_ == f && (transport_.isPlaying() || isTimerRunning()); }
    /** MIDI 미리듣기로 울린 노트 수 (시험용). */
    int midiNotesPlayed() const { return midiNotesPlayed_; }
    juce::File current() const { return playing_; }
    std::function<void()> onStateChanged;

    /** MIDI 파일: 처음 12초를 지금 템포로, 고른 트랙의 악기로 들려준다. */
    void playMidi (const juce::File& f)
    {
        juce::FileInputStream in (f);
        juce::MidiFile file;
        if (! in.openedOk() || ! file.readFrom (in) || file.getTimeFormat() <= 0)
            return;
        const auto tpq = (double) file.getTimeFormat();
        const auto secPerBeat = 60.0 / juce::jmax (20.0, session_.bpm());
        midiEvents_.clear();
        for (int t = 0; t < file.getNumTracks(); ++t)
            for (auto* e : *file.getTrack (t))
                if (e->message.isNoteOnOrOff())
                {
                    const auto sec = e->message.getTimeStamp() / tpq * secPerBeat;
                    if (sec <= 12.0)
                        midiEvents_.push_back ({ sec, e->message.getNoteNumber(), e->message.isNoteOn() ? (int) e->message.getVelocity() : 0 });
                }
        if (midiEvents_.empty())
            return;
        std::stable_sort (midiEvents_.begin(), midiEvents_.end(), [] (const MidiEvent& a, const MidiEvent& b) { return a.sec < b.sec; });
        // 첫 노트까지의 빈 시간은 건너뛴다
        const auto first = midiEvents_.front().sec;
        for (auto& e : midiEvents_)
            e.sec -= first;
        midiNext_ = 0;
        midiStart_ = juce::Time::getMillisecondCounterHiRes();
        playing_ = f;
        startTimer (5);
        timerCallback();
        if (onStateChanged)
            onStateChanged();
    }

    void stopMidi()
    {
        if (! isTimerRunning() && held_.empty())
            return;
        stopTimer();
        for (auto n : held_)
            session_.previewNoteOff (n);
        held_.clear();
        midiEvents_.clear();
    }

    void timerCallback() override
    {
        const auto now = (juce::Time::getMillisecondCounterHiRes() - midiStart_) / 1000.0;
        for (; midiNext_ < midiEvents_.size() && midiEvents_[midiNext_].sec <= now; ++midiNext_)
        {
            const auto& e = midiEvents_[midiNext_];
            if (e.velocity > 0)
            {
                session_.previewNoteOn (e.note, e.velocity);
                held_.insert (e.note);
                ++midiNotesPlayed_;
            }
            else if (held_.erase (e.note) > 0)
                session_.previewNoteOff (e.note);
        }
        if (midiNext_ >= midiEvents_.size() || now > 12.5)
        {
            stopMidi();
            playing_ = juce::File();
            if (onStateChanged)
                onStateChanged();
        }
    }

    struct MidiEvent { double sec; int note, velocity; };
    std::vector<MidiEvent> midiEvents_;
    size_t midiNext_ = 0;
    double midiStart_ = 0;
    std::set<int> held_;
    int midiNotesPlayed_ = 0;

    /** 오프라인 늘이기 (speed 1 = 그대로, 2 = 두 배 느리게). 시험에서도 쓴다. */
    static juce::AudioBuffer<float> stretch (const juce::AudioBuffer<float>& in, double sampleRate, float speed)
    {
        const auto mode = te::TimeStretcher::checkModeIsAvailable (te::TimeStretcher::defaultMode);
        if (mode == te::TimeStretcher::disabled || in.getNumSamples() == 0)
            return {};
        constexpr int block = 1024;
        const auto ch = in.getNumChannels();
        te::TimeStretcher ts;
        ts.initialise (sampleRate, block, ch, mode, {}, false);
        if (! ts.isInitialised() || ! ts.setSpeedAndPitch (speed, 0.0f))
            return {};

        juce::AudioBuffer<float> out (ch, (int) (in.getNumSamples() * speed) + block * 8);
        juce::AudioBuffer<float> pad (ch, ts.getMaxFramesNeeded() + block);
        // 끝에 지연만큼 무음을 더 넣어 꼬리까지 나오게 한 뒤, 앞쪽 지연을 덜어 낸다
        const auto tail = ts.getLatencySamples() * 2 + block;
        const auto inputLength = in.getNumSamples() + tail;
        int readPos = 0, writePos = 0;
        const auto ensure = [&]
        {
            if (writePos + block > out.getNumSamples())
                out.setSize (ch, writePos + block * 8, true, true);
        };
        std::vector<const float*> ins ((size_t) ch);
        std::vector<float*> outs ((size_t) ch);
        for (int guard = 0; readPos < inputLength && guard < 100000; ++guard)
        {
            const auto need = juce::jmax (1, ts.getFramesNeeded());
            const auto have = juce::jlimit (0, need, in.getNumSamples() - readPos);
            pad.clear();
            for (int c = 0; c < ch; ++c)
            {
                if (have > 0)
                    pad.copyFrom (c, 0, in, c, readPos, have);
                ins[(size_t) c] = pad.getReadPointer (c);
            }
            ensure();
            for (int c = 0; c < ch; ++c)
                outs[(size_t) c] = out.getWritePointer (c, writePos);
            writePos += juce::jmax (0, ts.processData (ins.data(), need, outs.data()));
            readPos += need;
        }
        for (int guard = 0; guard < 64; ++guard)
        {
            ensure();
            for (int c = 0; c < ch; ++c)
                outs[(size_t) c] = out.getWritePointer (c, writePos);
            const auto got = ts.flush (outs.data());
            if (got <= 0)
                break;
            writePos += got;
        }
        // 앞쪽 지연을 덜어 내고 원하는 길이로
        const auto latency = juce::jlimit (0, juce::jmax (0, writePos - 1), ts.getLatencySamples());
        const auto wanted = juce::jmin (writePos - latency, (int) std::round (in.getNumSamples() * speed));
        juce::AudioBuffer<float> result (ch, juce::jmax (0, wanted));
        for (int c = 0; c < ch; ++c)
            result.copyFrom (c, 0, out, c, latency, result.getNumSamples());
        return result;
    }

private:
    void attach()
    {
        if (attached_)
            return;
        player_.setSource (&transport_);
        session_.deviceManager().addAudioCallback (&player_);
        attached_ = true;
    }

    void start (const juce::File& f)
    {
        playing_ = f;
        transport_.setPosition (0.0);
        transport_.start();
        if (onStateChanged)
            onStateChanged();
    }

    void changeListenerCallback (juce::ChangeBroadcaster*) override
    {
        if (! transport_.isPlaying() && playing_ != juce::File())
        {
            playing_ = juce::File();
            if (onStateChanged)
                onStateChanged();
        }
    }

    Session& session_;
    juce::AudioFormatManager formats_;
    juce::AudioSourcePlayer player_;
    juce::AudioTransportSource transport_;
    std::unique_ptr<juce::AudioFormatReaderSource> source_;
    std::unique_ptr<juce::MemoryAudioSource> memory_;
    juce::AudioBuffer<float> stretched_;
    juce::File playing_;
    bool attached_ = false;
};

/** 샘플 브라우저 (Logic의 루프·샘플 브라우저): 찾기 · 종류 · 템포 맞춤 · 미리듣기 · 트랙에 넣기.
    줄을 톡 = 미리듣기(다시 톡 = 멈춤), 오른쪽 + = 재생 위치에 넣기 (고른 오디오 트랙, 없으면 새 오디오 트랙). */
class SampleBrowser : public juce::Component, private juce::ListBoxModel
{
public:
    explicit SampleBrowser (Session& s) : session_ (s), preview_ (s)
    {
        search_.setTextToShowWhenEmpty (juce::String::fromUTF8 ("샘플 찾기 (이름·키·폴더)"), theme::textDim);
        search_.setFont (theme::font (theme::type::label));
        search_.setIndents (theme::space::m, 8);
        search_.onTextChange = [this] { applyFilter(); };
        addAndMakeVisible (search_);

        ui::style (import_, ui::Variant::secondary);
        import_.onClick = [this] { chooseFiles(); };
        addAndMakeVisible (import_);

        category_.onClick = [this] { showCategoryMenu(); };
        addAndMakeVisible (category_);

        match_.setToggleState (true, juce::dontSendNotification);
        match_.setTooltip (juce::String::fromUTF8 ("BPM을 아는 루프를 곡 템포에 맞춰 듣고 넣기"));
        addAndMakeVisible (match_);

        list_.setModel (this);
        list_.setRowHeight (56);
        list_.setColour (juce::ListBox::backgroundColourId, theme::surface);
        list_.setOutlineThickness (0);
        addAndMakeVisible (list_);

        preview_.onStateChanged = [this] { list_.repaint(); };
        updateCategoryText();
        rescan();
    }

    /** 넣은 뒤·가져온 뒤 한마디 (화면 아래 알림). */
    std::function<void (const juce::String&)> onNotice;

    void rescan()
    {
    PD_PERF ("samples.rescan");
        all_ = samples::scan (session_.samplesFolder());
        applyFilter();
    }

    void setCategory (samples::Category c) { category_.getProperties().set ("cat", (int) c); updateCategoryText(); applyFilter(); }
    void setQuery (const juce::String& q) { search_.setText (q, true); applyFilter(); }
    int numShown() const { return (int) shown_.size(); }
    const samples::SampleInfo& shown (int i) const { return shown_[(size_t) i]; }
    SamplePreview& preview() { return preview_; }
    juce::Button& matchTempoButton() { return match_; }

    /** i번째 줄을 넣는다 (재생 위치, 고른 오디오 트랙 또는 새 트랙). */
    te::WaveAudioClip* insert (int i)
    {
        if (! juce::isPositiveAndBelow (i, (int) shown_.size()))
            return nullptr;
        const auto& s = shown_[(size_t) i];
        haptics::click();
        if (samples::isMidiFile (s.file))
        {
            const auto n = session_.importMidiFile (s.file, session_.positionBeats());
            if (onNotice)
                onNotice (n > 0 ? juce::String::fromUTF8 ("MIDI를 새 트랙에 넣었어요: ") + s.name : juce::String::fromUTF8 ("이 MIDI 파일을 읽지 못했어요"));
            return nullptr;
        }
        auto* clip = session_.addSample (s.file, session_.positionBeats(), s.bpm, match_.getToggleState());
        if (onNotice)
            onNotice (clip != nullptr ? juce::String::fromUTF8 ("샘플을 넣었어요: ") + s.name : session_.lastImportError());
        return clip;
    }

    /** i번째 샘플로 샘플러 트랙을 만든다 (건반·드럼 패드·피아노 롤로 연주). */
    te::AudioTrack* makeInstrument (int i)
    {
        if (! juce::isPositiveAndBelow (i, (int) shown_.size()))
            return nullptr;
        const auto& s = shown_[(size_t) i];
        preview_.stop();
        haptics::click();
        auto* track = session_.addSamplerTrack (s.file);
        if (onNotice)
            onNotice (track != nullptr ? juce::String::fromUTF8 ("샘플러 트랙을 만들었어요: ") + s.name + juce::String::fromUTF8 (" · 건반으로 연주해 보세요")
                                       : session_.lastImportError());
        return track;
    }

    /** 가져오기 (시험·끌어 놓기용): 파일·폴더·zip. 받은 수. */
    int importFiles (const juce::Array<juce::File>& files)
    {
        int n = 0;
        for (auto& f : files)
            n += samples::importInto (session_.samplesFolder(), f);
        rescan();
        if (onNotice)
            onNotice (n > 0 ? juce::String (n) + juce::String::fromUTF8 ("개 샘플을 가져왔어요") : juce::String::fromUTF8 ("가져올 오디오가 없어요 (WAV·AIFF·FLAC·OGG·MP3·zip)"));
        return n;
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (theme::surface);
        if (shown_.empty())
        {
            g.setColour (theme::textDim);
            g.setFont (theme::font (theme::type::label));
            g.drawFittedText (all_.empty() ? juce::String::fromUTF8 ("샘플이 아직 없어요.\n'가져오기'로 WAV·폴더·zip 샘플 팩을 넣어 보세요.")
                                           : juce::String::fromUTF8 ("맞는 샘플이 없어요."),
                              list_.getBounds().reduced (theme::space::l), juce::Justification::centredTop, 4);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds();
        auto top = r.removeFromTop (theme::size::control);
        import_.setBounds (top.removeFromRight (84));
        top.removeFromRight (theme::space::s);
        search_.setBounds (top);
        r.removeFromTop (theme::space::s);
        auto second = r.removeFromTop (theme::size::control);
        // 칩은 글자 길이만큼: [분류 ⌄] [✓ 템포 맞춤]
        const auto half = (second.getWidth() - theme::space::s) / 2;
        category_.setBounds (second.removeFromLeft (juce::jmin (130, half)));
        second.removeFromLeft (theme::space::s);
        match_.setBounds (second.removeFromLeft (juce::jmin (124, half)));
        r.removeFromTop (theme::space::s);
        list_.setBounds (r);
    }

private:
    samples::Category category() const { return (samples::Category) (int) category_.getProperties().getWithDefault ("cat", 0); }

    void updateCategoryText()
    {
        category_.setButtonText (samples::categoryName (category()));
        category_.setActive (category() != samples::Category::all);
        match_.setButtonText (juce::String::fromUTF8 ("템포 맞춤"));
    }

    void showCategoryMenu()
    {
        juce::PopupMenu m;
        for (int i = 0; i <= (int) samples::Category::other; ++i)
        {
            const auto c = (samples::Category) i;
            int count = 0;
            for (auto& s : all_)
                count += c == samples::Category::all || s.category == c ? 1 : 0;
            m.addItem (samples::categoryName (c) + "  (" + juce::String (count) + ")", true, c == category(), [this, c] { setCategory (c); });
        }
        ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (&category_));
    }

    void applyFilter()
    {
        shown_ = samples::filter (all_, category(), search_.getText());
        list_.updateContent();
        list_.repaint();
        repaint();
    }

    void chooseFiles()
    {
        chooser_ = std::make_unique<juce::FileChooser> (juce::String::fromUTF8 ("샘플 가져오기"), juce::File(),
                                                        "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3;*.zip");
        auto flags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                     | juce::FileBrowserComponent::canSelectMultipleItems;
       #if ! JUCE_ANDROID
        flags |= juce::FileBrowserComponent::canSelectDirectories;
       #endif
        chooser_->launchAsync (flags, [safe = juce::Component::SafePointer<SampleBrowser> (this)] (const juce::FileChooser& fc)
        {
            if (safe == nullptr)
                return;
            juce::Array<juce::File> files, temps;
            for (auto& url : fc.getURLResults())
            {
                if (url.isLocalFile())
                {
                    files.add (url.getLocalFile());
                    continue;
                }
                // 안드로이드 content:// 주소: 보이는 이름으로 임시 파일에 받아 둔다
                juce::String name = url.getFileName();
               #if JUCE_ANDROID
                if (auto doc = juce::AndroidDocument::fromDocument (url); doc.hasValue())
                    name = doc.getInfo().getName();
               #endif
                const auto temp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (juce::File::createLegalFileName (name));
                if (auto in = url.createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)))
                {
                    temp.deleteFile();
                    juce::FileOutputStream out (temp);
                    if (out.openedOk() && out.writeFromInputStream (*in, -1) > 0)
                    {
                        files.add (temp);
                        temps.add (temp);
                    }
                }
            }
            if (! files.isEmpty())
                safe->importFiles (files);
            for (auto& t : temps)
                t.deleteFile();
        });
    }

    int getNumRows() override { return (int) shown_.size(); }

    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool) override
    {
        if (! juce::isPositiveAndBelow (row, (int) shown_.size()))
            return;
        const auto& s = shown_[(size_t) row];
        const auto playing = preview_.isPlaying (s.file);
        auto area = juce::Rectangle<int> (w, h);
        if (playing)
        {
            g.setColour (theme::secondaryContainer);
            g.fillRoundedRectangle (area.reduced (2, 2).toFloat(), 12.0f);
        }

        // 왼쪽: 재생/멈춤 표시
        icons::draw (g, playing ? icons::Kind::stop : icons::Kind::play, area.removeFromLeft (40).toFloat().withSizeKeepingCentre (18.0f, 18.0f),
                     playing ? theme::onSecondaryContainer : theme::textDim);

        // 오른쪽: + (넣기)
        auto plus = area.removeFromRight (44).toFloat().withSizeKeepingCentre (26.0f, 26.0f);
        g.setColour (theme::textDim);
        g.drawEllipse (plus.reduced (0.75f), 1.5f);
        g.setColour (theme::text);
        g.fillRect (plus.withSizeKeepingCentre (10.0f, 1.5f));
        g.fillRect (plus.withSizeKeepingCentre (1.5f, 10.0f));

        auto text = area.reduced (0, 8);
        g.setColour (playing ? theme::onSecondaryContainer : theme::text);
        g.setFont (theme::font (14.0f, true));
        g.drawText (s.name, text.removeFromTop (text.getHeight() / 2 + 1), juce::Justification::bottomLeft, true);
        juce::StringArray detail { samples::categoryName (s.category) };
        if (s.bpm > 0)
            detail.add (juce::String ((int) std::round (s.bpm)) + " BPM");
        if (s.key.isNotEmpty())
            detail.add (s.key);
        if (s.seconds > 0)
            detail.add (juce::String (s.seconds, s.seconds < 10.0 ? 1 : 0) + juce::String::fromUTF8 ("초"));
        if (s.folder.isNotEmpty())
            detail.add (s.folder);
        g.setColour (playing ? theme::onSecondaryContainer.withAlpha (0.8f) : theme::textDim);
        g.setFont (theme::small (11.0f));
        g.drawText (detail.joinIntoString (juce::String::fromUTF8 (" · ")), text, juce::Justification::topLeft, true);
    }

    void listBoxItemClicked (int row, const juce::MouseEvent& e) override
    {
        if (! juce::isPositiveAndBelow (row, (int) shown_.size()))
            return;
        if (e.x > list_.getVisibleRowWidth() - 48)
        {
            // + : 리전으로 넣을지, 건반·패드로 연주할 악기로 만들지
            juce::PopupMenu m;
            m.addItem (juce::String::fromUTF8 ("트랙에 넣기 (오디오 리전)"), [this, row] { insert (row); });
            m.addItem (juce::String::fromUTF8 ("악기로 연주하기 (샘플러 트랙)"), [this, row] { makeInstrument (row); });
            ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (list_).withStandardItemHeight (44)
                                 .withTargetScreenArea (juce::Rectangle<int> (e.getScreenX() - 4, e.getScreenY() - 4, 8, 8)));
            return;
        }
        haptics::tick();
        preview_.toggle (shown_[(size_t) row], match_.getToggleState());
    }

    Session& session_;
    SamplePreview preview_;
    juce::TextEditor search_;
    juce::TextButton import_ { juce::String::fromUTF8 ("가져오기") };
    ui::Chip category_ { {}, ui::Chip::Kind::menu }, match_ { juce::String::fromUTF8 ("템포 맞춤") };
    juce::ListBox list_;
    std::vector<samples::SampleInfo> all_, shown_;
    // 줄을 잡아 트랙 화면에 놓기 (놓은 트랙·박자에 들어간다)
    sampledrag::ListDragStarter dragStarter_ { list_, [this] (int row)
    {
        return juce::isPositiveAndBelow (row, (int) shown_.size()) ? shown_[(size_t) row].file : juce::File();
    } };
public:
    sampledrag::ListDragStarter& dragStarter() { return dragStarter_; }
    std::unique_ptr<juce::FileChooser> chooser_;
};

} // namespace pd
