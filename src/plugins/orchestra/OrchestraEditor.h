#pragma once

#include "OrchestraProcessor.h"
#include "OrchestraInstaller.h"
#include "../../ui/Components.h"

namespace pd::orchestra
{

/** Pulse Orchestra 화면: 악기 고르기 · 주법 칩 · 라이브러리 받기/가져오기 · 라이선스 고지. */
class OrchestraEditor : public juce::AudioProcessorEditor,
                        private juce::ChangeListener,
                        private juce::Timer
{
public:
    explicit OrchestraEditor (OrchestraProcessor&);
    ~OrchestraEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    /** 시험용: 고지문 겹침 화면이 떠 있는지 */
    bool isShowingNotice() const { return notice_.isVisible(); }
    void showNotice (const juce::String& packId);

private:
    struct PackRow
    {
        juce::String packId;
        juce::Label name, state;
        juce::TextButton get, import, page, notice;
    };

    void changeListenerCallback (juce::ChangeBroadcaster*) override { refresh(); }
    void timerCallback() override { refreshStatus(); }
    void refresh();
    void refreshStatus();
    void showInstrumentMenu();
    void chooseZip (const juce::String& packId);

    OrchestraProcessor& proc_;
    juce::Label title_, subtitle_, librariesHeading_, status_;
    ui::Chip pick_ { juce::String::fromUTF8 ("악기 바꾸기"), ui::Chip::Kind::menu };
    juce::OwnedArray<ui::Chip> articulations_;
    std::vector<std::unique_ptr<PackRow>> packs_;
    juce::TextEditor notice_;
    juce::TextButton closeNotice_ { juce::String::fromUTF8 ("닫기") };
    std::unique_ptr<juce::FileChooser> chooser_;
    int shownGeneration_ = -1;
    juce::StringArray shownArticulations_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (OrchestraEditor)
};

} // namespace pd::orchestra
