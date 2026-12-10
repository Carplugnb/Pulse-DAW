#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "../engine/Session.h"
#include "Theme.h"

namespace pd
{

/** 화면 위에 덮는 프로젝트 창: 목록, 새로 만들기, 열기, 이름 바꿔 저장, 삭제, WAV 내보내기, 오디오 설정.
    안드로이드에서도 똑같이 보이도록 별도 창 대신 앱 안의 오버레이로 만든다. */
class ProjectBrowser : public juce::Component, private juce::ListBoxModel
{
public:
    explicit ProjectBrowser (Session& s) : session_ (s)
    {
        addAndMakeVisible (list_);
        list_.setModel (this);
        list_.setRowHeight (52);
        list_.setColour (juce::ListBox::backgroundColourId, theme::surface);
        list_.setOutlineThickness (0);

        for (auto* b : { &close_, &newEmpty_, &newDemo_, &open_, &delete_, &saveAs_, &export_, &audio_ })
        {
            addAndMakeVisible (*b);
            b->setWantsKeyboardFocus (false);
        }

        addAndMakeVisible (name_);
        name_.setFont (theme::font (16.0f));
        name_.setTextToShowWhenEmpty (u8 ("새 이름"), theme::textDim);
        name_.setIndents (10, 8);

        addAndMakeVisible (status_);
        status_.setFont (theme::font (13.0f));
        status_.setColour (juce::Label::textColourId, theme::textDim);

        close_.onClick = [this] { if (onClose) onClose(); };
        newEmpty_.onClick = [this] { session_.newProject (false); done (u8 ("새 프로젝트를 만들었어요.")); };
        newDemo_.onClick = [this] { session_.newProject (true); done (u8 ("데모 프로젝트를 만들었어요.")); };
        open_.onClick = [this] { openSelected(); };
        delete_.onClick = [this] { deleteSelected(); };
        saveAs_.onClick = [this] { saveAs(); };
        export_.onClick = [this] { exportWav(); };
        audio_.onClick = [this] { showAudioSettings(); };
        name_.onReturnKey = [this] { saveAs(); };

        // iOS처럼 주 버튼은 파란색
        open_.setColour (juce::TextButton::buttonColourId, theme::blue);
        open_.setColour (juce::TextButton::textColourOffId, juce::Colours::white);
        saveAs_.setColour (juce::TextButton::buttonColourId, theme::raisedHi);
    }

    std::function<void()> onClose;

    void refresh()
    {
        files_ = session_.listProjects();
        list_.updateContent();
        list_.selectRow (files_.indexOf (session_.currentFile()));
        name_.setText (session_.projectName(), false);
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colours::black.withAlpha (0.6f));
        theme::drawCard (g, card_.toFloat(), theme::surface, 12.0f, theme::raisedHi);
        g.setColour (theme::text);
        g.setFont (theme::font (22.0f, true));
        g.drawText (u8 ("프로젝트"), card_.reduced (20, 14).removeFromTop (34), juce::Justification::centredLeft);
    }

    void resized() override
    {
        card_ = getLocalBounds().withSizeKeepingCentre (juce::jmin (560, getWidth() - 34), juce::jmin (680, getHeight() - 34)).translated (-5, -5);
        auto r = card_.reduced (20, 14);

        auto title = r.removeFromTop (34);
        close_.setBounds (title.removeFromRight (64));
        r.removeFromTop (10);

        auto row1 = r.removeFromTop (44);
        newEmpty_.setBounds (row1.removeFromLeft (row1.getWidth() / 2 - 4));
        row1.removeFromLeft (8);
        newDemo_.setBounds (row1);
        r.removeFromTop (10);

        auto bottom = r.removeFromBottom (44);
        export_.setBounds (bottom.removeFromLeft (bottom.getWidth() / 2 - 4));
        bottom.removeFromLeft (8);
        audio_.setBounds (bottom);
        r.removeFromBottom (8);

        status_.setBounds (r.removeFromBottom (22));
        r.removeFromBottom (6);

        auto saveRow = r.removeFromBottom (44);
        saveAs_.setBounds (saveRow.removeFromRight (150));
        saveRow.removeFromRight (8);
        name_.setBounds (saveRow);
        r.removeFromBottom (10);

        auto openRow = r.removeFromBottom (44);
        delete_.setBounds (openRow.removeFromRight (90));
        openRow.removeFromRight (8);
        open_.setBounds (openRow);
        r.removeFromBottom (10);

        list_.setBounds (r);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        // 카드 바깥을 누르면 닫는다.
        if (! card_.contains (e.getPosition()) && onClose)
            onClose();
    }

private:
    static juce::String u8 (const char* t) { return juce::String::fromUTF8 (t); }

    int getNumRows() override { return files_.size(); }

    void paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected) override
    {
        if (! juce::isPositiveAndBelow (row, files_.size()))
            return;

        const auto& f = files_.getReference (row);
        auto r = juce::Rectangle<int> (width, height).reduced (4, 3);

        if (selected)
            theme::drawCard (g, r.toFloat(), theme::blue, 8.0f);
        g.setColour (theme::separator);
        g.fillRect (juce::Rectangle<int> (width, height).removeFromBottom (1).withTrimmedLeft (14));

        r = r.reduced (12, 4);
        g.setColour (selected ? juce::Colours::white : theme::text);
        g.setFont (theme::font (16.0f, true));
        auto name = f.getFileNameWithoutExtension();
        if (f == session_.currentFile())
            name << u8 ("  · 열려 있음");
        g.drawText (name, r.removeFromTop (r.getHeight() / 2 + 2), juce::Justification::bottomLeft, true);

        g.setColour (selected ? juce::Colours::white.withAlpha (0.75f) : theme::textDim);
        g.setFont (theme::small (11.5f));
        g.drawText (f.getLastModificationTime().formatted ("%Y-%m-%d %H:%M"), r, juce::Justification::topLeft, true);
    }

    void listBoxItemDoubleClicked (int, const juce::MouseEvent&) override { openSelected(); }

    void selectedRowsChanged (int row) override
    {
        if (juce::isPositiveAndBelow (row, files_.size()))
            delete_.setEnabled (files_[row] != session_.currentFile());
    }

    void done (const juce::String& message)
    {
        refresh();
        status_.setText (message, juce::dontSendNotification);
    }

    void openSelected()
    {
        const auto row = list_.getSelectedRow();
        if (! juce::isPositiveAndBelow (row, files_.size()))
            return;

        if (files_[row] == session_.currentFile() || session_.open (files_[row]))
        {
            if (onClose)
                onClose();
        }
        else
        {
            done (u8 ("파일을 열지 못했어요."));
        }
    }

    void deleteSelected()
    {
        const auto row = list_.getSelectedRow();
        if (! juce::isPositiveAndBelow (row, files_.size()))
            return;

        const auto f = files_[row];
        juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                          .withIconType (juce::MessageBoxIconType::WarningIcon)
                                          .withTitle (u8 ("프로젝트 삭제"))
                                          .withMessage (f.getFileNameWithoutExtension() + u8 (" 을(를) 지울까요? 되돌릴 수 없어요."))
                                          .withButton (u8 ("삭제"), 1)
                                          .withButton (u8 ("취소"), 0)
                                          .withAssociatedComponent (this),
                                      [this, f] (int result)
                                      {
                                          if (result == 1)
                                              done (session_.deleteProject (f) ? u8 ("삭제했어요.") : u8 ("열려 있는 프로젝트는 지울 수 없어요."));
                                      });
    }

    void saveAs()
    {
        const auto name = name_.getText().trim();
        if (name.isEmpty() || name == session_.projectName())
        {
            done (session_.save() ? u8 ("저장했어요.") : u8 ("저장하지 못했어요."));
            return;
        }

        done (session_.saveAs (name) ? u8 ("새 이름으로 저장했어요.") : u8 ("같은 이름의 프로젝트가 이미 있어요."));
    }

    void exportWav()
    {
        const auto suggested = juce::File::getSpecialLocation (juce::File::userMusicDirectory)
                                   .getChildFile (session_.projectName() + ".wav");
        chooser_ = std::make_unique<juce::FileChooser> (u8 ("WAV로 내보내기"), suggested, "*.wav");

        chooser_->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                   | juce::FileBrowserComponent::warnAboutOverwriting,
                               [this] (const juce::FileChooser& fc)
                               {
                                   const auto url = fc.getURLResult();
                                   if (url.isEmpty())
                                       return;

                                   // 안드로이드는 content:// 주소를 돌려주므로 임시 파일에 만든 뒤 스트림으로 복사한다.
                                   const auto temp = juce::File::createTempFile (".wav");
                                   bool ok = session_.exportWav (temp);

                                   if (ok)
                                   {
                                       if (url.isLocalFile())
                                       {
                                           ok = temp.copyFileTo (url.getLocalFile());
                                       }
                                       else if (auto out = url.createOutputStream())
                                       {
                                           juce::FileInputStream in (temp);
                                           ok = in.openedOk() && out->writeFromInputStream (in, -1) > 0;
                                       }
                                       else
                                       {
                                           ok = false;
                                       }
                                   }

                                   temp.deleteFile();
                                   done (ok ? u8 ("WAV로 내보냈어요.") : u8 ("내보내지 못했어요."));
                               });
    }

    void showAudioSettings()
    {
        auto* selector = new juce::AudioDeviceSelectorComponent (session_.deviceManager(), 0, 2, 2, 2,
                                                                 true, false, true, false);
        selector->setSize (480, 420);

        juce::DialogWindow::LaunchOptions options;
        options.content.setOwned (selector);
        options.dialogTitle = u8 ("오디오 설정");
        options.dialogBackgroundColour = theme::surface;
        options.useNativeTitleBar = true;
        options.resizable = false;
        options.launchAsync();
    }

    Session& session_;
    juce::ListBox list_;
    juce::Array<juce::File> files_;
    juce::Rectangle<int> card_;
    juce::TextButton close_ { u8 ("닫기") }, newEmpty_ { u8 ("새 프로젝트") }, newDemo_ { u8 ("데모로 시작") },
                     open_ { u8 ("열기") }, delete_ { u8 ("삭제") }, saveAs_ { u8 ("저장") },
                     export_ { u8 ("WAV 내보내기") }, audio_ { u8 ("오디오 설정") };
    juce::TextEditor name_;
    juce::Label status_;
    std::unique_ptr<juce::FileChooser> chooser_;
};

} // namespace pd
