#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "../engine/Session.h"
#include "Components.h"
#include "FileTransfer.h"

namespace pd
{

/** 화면 위에 덮는 프로젝트 창: 목록, 새로 만들기, 열기, 이름 바꿔 저장, 삭제, 가져오기(MIDI·오디오), 내보내기(WAV·MIDI), 오디오 설정.
    안드로이드에서도 똑같이 보이도록 별도 창 대신 앱 안의 오버레이로 만든다. */
class ProjectBrowser : public juce::Component, public ui::SheetContent, private juce::ListBoxModel
{
public:
    /** 오디오 설정 시트를 띄운다 (MainComponent가 연결). */
    std::function<void()> onAudioSettings;

    explicit ProjectBrowser (Session& s) : session_ (s)
    {
        addAndMakeVisible (list_);
        list_.setModel (this);
        list_.setRowHeight (theme::size::row + theme::space::xs);
        list_.setColour (juce::ListBox::backgroundColourId, theme::surface);
        list_.setOutlineThickness (0);

        for (auto* b : { &newEmpty_, &newDemo_, &delete_, &saveAs_, &import_, &export_, &audio_ })
        {
            addAndMakeVisible (*b);
            ui::style (*b, ui::Variant::secondary);
        }
        addAndMakeVisible (open_);
        ui::style (open_, ui::Variant::primary); // 이 화면의 주 행동은 하나: 열기
        ui::style (delete_, ui::Variant::destructive);

        addAndMakeVisible (name_);
        name_.setFont (theme::font (theme::type::body));
        name_.setTextToShowWhenEmpty (u8 ("새 이름"), theme::textDim);
        name_.setIndents (10, 8);

        addAndMakeVisible (status_);
        status_.setFont (theme::font (theme::type::label));
        status_.setColour (juce::Label::textColourId, theme::textDim);

        newEmpty_.onClick = [this] { session_.newProject (false); done (u8 ("새 프로젝트를 만들었어요.")); };
        newDemo_.onClick = [this] { session_.newProject (true); done (u8 ("데모 프로젝트를 만들었어요.")); };
        open_.onClick = [this] { openSelected(); };
        delete_.onClick = [this] { deleteSelected(); };
        saveAs_.onClick = [this] { saveAs(); };
        import_.onClick = [this] { showImportMenu(); };
        export_.onClick = [this] { showExportMenu(); };
        audio_.onClick = [this] { showAudioSettings(); };
        name_.onReturnKey = [this] { saveAs(); };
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

    int preferredHeight (int) override { return 620; }

    void resized() override
    {
        using namespace theme;
        auto r = getLocalBounds().reduced (space::l, space::m);
        const auto gap = space::s;

        auto row1 = r.removeFromTop (size::control);
        newEmpty_.setBounds (row1.removeFromLeft (row1.getWidth() / 2 - gap / 2));
        row1.removeFromLeft (gap);
        newDemo_.setBounds (row1);
        r.removeFromTop (space::m);

        auto bottom = r.removeFromBottom (size::control);
        const auto third = (bottom.getWidth() - gap * 2) / 3;
        import_.setBounds (bottom.removeFromLeft (third));
        bottom.removeFromLeft (gap);
        export_.setBounds (bottom.removeFromLeft (third));
        bottom.removeFromLeft (gap);
        audio_.setBounds (bottom);
        r.removeFromBottom (space::m);

        status_.setBounds (r.removeFromBottom (space::xl));
        r.removeFromBottom (space::xs);

        auto saveRow = r.removeFromBottom (size::control);
        saveAs_.setBounds (saveRow.removeFromRight (juce::jmin (150, saveRow.getWidth() / 3)));
        saveRow.removeFromRight (gap);
        name_.setBounds (saveRow);
        r.removeFromBottom (space::m);

        auto openRow = r.removeFromBottom (size::control);
        delete_.setBounds (openRow.removeFromRight (juce::jmin (96, openRow.getWidth() / 4)));
        openRow.removeFromRight (gap);
        open_.setBounds (openRow);
        r.removeFromBottom (space::m);

        list_.setBounds (r);
    }

private:
    static juce::String u8 (const char* t) { return juce::String::fromUTF8 (t); }

    int getNumRows() override { return files_.size(); }

    void paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected) override
    {
        if (! juce::isPositiveAndBelow (row, files_.size()))
            return;

        const auto& f = files_.getReference (row);
        auto r = juce::Rectangle<int> (width, height).reduced (theme::space::xs, theme::space::xxs);

        // 선택 = 한 단계 밝은 판 + 왼쪽 띠 (색은 리전·상태에만 쓴다)
        if (selected)
        {
            theme::drawCard (g, r.toFloat(), theme::raisedHi, theme::corner::control);
            g.setColour (theme::text);
            g.fillRoundedRectangle (r.removeFromLeft (3).toFloat().reduced (0.0f, (float) theme::space::s), 1.5f);
        }
        else
        {
            g.setColour (theme::separator);
            g.fillRect (juce::Rectangle<int> (width, height).removeFromBottom (1).withTrimmedLeft (theme::space::l));
        }

        r = r.reduced (theme::space::m, theme::space::xs);
        g.setColour (theme::text);
        g.setFont (theme::font (theme::type::body, true));
        g.drawText (f.getFileNameWithoutExtension(), r.removeFromTop (r.getHeight() / 2 + 2), juce::Justification::bottomLeft, true);

        g.setColour (theme::textDim);
        g.setFont (theme::small (theme::type::caption));
        auto meta = f.getLastModificationTime().formatted ("%Y-%m-%d %H:%M");
        if (f == session_.currentFile())
            meta = u8 ("열려 있음  ·  ") + meta;
        g.drawText (meta, r, juce::Justification::topLeft, true);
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

    void showImportMenu()
    {
        juce::PopupMenu m;
        m.addItem (u8 ("MIDI 파일 (.mid)…"), [this] { transfer_.importMidi (0.0, [this] (bool, const juce::String& msg) { closeIfOk (msg); }); });
        m.addItem (u8 ("오디오 파일 (WAV·AIFF·FLAC·OGG·MP3)…"), [this]
        {
            transfer_.importAudio (session_.positionBeats(), [this] (bool, const juce::String& msg) { closeIfOk (msg); });
        });
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&import_).withStandardItemHeight (44));
    }

    void showExportMenu()
    {
        juce::PopupMenu m;
        m.addItem (u8 ("오디오 (WAV, 곡 전체)…"), [this] { transfer_.exportWav ([this] (bool, const juce::String& msg) { done (msg); }); });
        m.addItem (u8 ("MIDI 파일 (모든 트랙)…"), [this] { transfer_.exportMidi (nullptr, [this] (bool, const juce::String& msg) { done (msg); }); });
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&export_).withStandardItemHeight (44));
    }

    void closeIfOk (const juce::String& message)
    {
        done (message);
    }

    void showAudioSettings()
    {
        if (onAudioSettings)
            onAudioSettings();
    }

    Session& session_;
    juce::ListBox list_;
    juce::Array<juce::File> files_;
    juce::TextButton newEmpty_ { u8 ("새 프로젝트") }, newDemo_ { u8 ("데모로 시작") },
                     open_ { u8 ("열기") }, delete_ { u8 ("삭제") }, saveAs_ { u8 ("저장") },
                     import_ { u8 ("가져오기…") }, export_ { u8 ("내보내기…") }, audio_ { u8 ("오디오 설정") };
    juce::TextEditor name_;
    juce::Label status_;
    FileTransfer transfer_ { session_ };
};

} // namespace pd
