#include "OrchestraEditor.h"

namespace pd::orchestra
{

static juce::String u8 (const char* t) { return juce::String::fromUTF8 (t); }

OrchestraEditor::OrchestraEditor (OrchestraProcessor& p) : juce::AudioProcessorEditor (p), proc_ (p)
{
    title_.setFont (theme::font (theme::type::headline, true));
    title_.setColour (juce::Label::textColourId, theme::text);
    subtitle_.setFont (theme::font (theme::type::label));
    subtitle_.setColour (juce::Label::textColourId, theme::textDim);
    librariesHeading_.setText (u8 ("라이브러리"), juce::dontSendNotification);
    librariesHeading_.setFont (theme::font (theme::type::title, true));
    librariesHeading_.setColour (juce::Label::textColourId, theme::text);
    status_.setFont (theme::font (theme::type::label));
    status_.setColour (juce::Label::textColourId, theme::textDim);
    for (auto* c : { &title_, &subtitle_, &librariesHeading_, &status_ })
        addAndMakeVisible (*c);

    addAndMakeVisible (pick_);
    pick_.onClick = [this] { showInstrumentMenu(); };

    for (auto& pack : knownPacks())
    {
        auto row = std::make_unique<PackRow>();
        row->packId = pack.id;
        row->name.setText (pack.name + u8 ("  ·  ") + pack.licence, juce::dontSendNotification);
        row->name.setFont (theme::font (theme::type::label, true));
        row->name.setColour (juce::Label::textColourId, theme::text);
        row->state.setFont (theme::font (theme::type::caption));
        row->state.setColour (juce::Label::textColourId, theme::textDim);
        row->get.setButtonText (u8 ("받기"));
        row->import.setButtonText (u8 ("zip 가져오기"));
        row->page.setButtonText (u8 ("배포 페이지"));
        row->notice.setButtonText (u8 ("고지"));
        const auto id = pack.id;
        row->get.onClick = [id] { Installer::get().download (id); };
        row->import.onClick = [this, id] { chooseZip (id); };
        row->page.onClick = [url = pack.homepage] { juce::URL (url).launchInDefaultBrowser(); };
        row->notice.onClick = [this, id] { showNotice (id); };
        for (auto* c : { (juce::Component*) &row->name, (juce::Component*) &row->state, (juce::Component*) &row->import, (juce::Component*) &row->notice })
            addAndMakeVisible (*c);
        addChildComponent (row->get);
        addChildComponent (row->page);
        row->get.setVisible (pack.downloadUrl.isNotEmpty());
        row->page.setVisible (pack.homepage.isNotEmpty());
        packs_.push_back (std::move (row));
    }

    notice_.setMultiLine (true, true);
    notice_.setReadOnly (true);
    notice_.setScrollbarsShown (true);
    notice_.setFont (theme::font (theme::type::label));
    notice_.setColour (juce::TextEditor::backgroundColourId, theme::surfaceHigh);
    notice_.setColour (juce::TextEditor::textColourId, theme::text);
    notice_.setColour (juce::TextEditor::outlineColourId, theme::outlineVariant);
    addChildComponent (notice_);
    addChildComponent (closeNotice_);
    closeNotice_.onClick = [this] { notice_.setVisible (false); closeNotice_.setVisible (false); };

    proc_.addChangeListener (this);
    Installer::get().addChangeListener (this);

    setResizable (true, false);
    setResizeLimits (360, 320, 2400, 1600);
    setSize (720, 440);
    refresh();
    startTimerHz (4);
}

OrchestraEditor::~OrchestraEditor()
{
    proc_.removeChangeListener (this);
    Installer::get().removeChangeListener (this);
}

void OrchestraEditor::showNotice (const juce::String& packId)
{
    juce::String text;
    if (auto* p = findPack (packId))
        text << p->notice << "\n\n";
    text << engineNotice();
    notice_.setText (text, false);
    notice_.setVisible (true);
    closeNotice_.setVisible (true);
    notice_.toFront (false);
    closeNotice_.toFront (false);
    resized();
}

void OrchestraEditor::chooseZip (const juce::String& packId)
{
    chooser_ = std::make_unique<juce::FileChooser> (u8 ("라이브러리 zip 고르기"), juce::File(), "*.zip");
    chooser_->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                           [packId] (const juce::FileChooser& fc)
                           {
                               const auto url = fc.getURLResult();
                               if (! url.isEmpty())
                                   Installer::get().importUrl (packId, url);
                           });
}

void OrchestraEditor::showInstrumentMenu()
{
    const auto& list = Library::get().instruments();
    juce::PopupMenu menu;
    if (list.empty())
    {
        menu.addItem (u8 ("설치된 라이브러리가 없어요. 아래에서 받거나 가져와 주세요."), false, false, nullptr);
    }
    else
    {
        static const char* families[] = { "현악기", "목관악기", "금관악기", "타악기", "건반·하프" };
        int lastFamily = -2;
        const auto current = proc_.instrumentKey();
        for (size_t i = 0; i < list.size(); ++i)
        {
            const auto& inst = list[i];
            if (inst.family != lastFamily)
            {
                lastFamily = inst.family;
                menu.addSectionHeader (juce::isPositiveAndBelow (inst.family, 5) ? u8 (families[inst.family]) : u8 ("그 밖에"));
            }
            menu.addItem (inst.displayName(), true, inst.key == current, [this, key = inst.key] { proc_.loadInstrument (key); });
        }
    }
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&pick_));
}

void OrchestraEditor::refresh()
{
    const auto inst = proc_.instrument();
    title_.setText (inst.name.isNotEmpty() ? inst.displayName() : u8 ("악기를 골라 주세요"), juce::dontSendNotification);

    // 주법 칩
    const auto names = proc_.articulationNames();
    if (names != shownArticulations_)
    {
        shownArticulations_ = names;
        articulations_.clear();
        for (int i = 0; i < names.size(); ++i)
        {
            auto* chip = articulations_.add (new ui::Chip (names[i]));
            chip->setRadioGroupId (4101);
            chip->onClick = [this, i] { proc_.setCurrentArticulation (i); };
            addAndMakeVisible (chip);
        }
        resized();
    }
    for (int i = 0; i < articulations_.size(); ++i)
        articulations_[i]->setToggleState (i == proc_.currentArticulation(), juce::dontSendNotification);

    for (auto& row : packs_)
        row->state.setText (isPackInstalled (row->packId) ? u8 ("설치됨") : u8 ("없음"), juce::dontSendNotification);

    shownGeneration_ = Library::get().generation();
    refreshStatus();
}

void OrchestraEditor::refreshStatus()
{
    juce::String text;
    const auto s = Installer::get().status();
    if (s.busy || s.failed || s.message.isNotEmpty())
        if (auto* p = findPack (s.packId))
            text = p->shortName + ": " + s.message;
    if (text.isEmpty())
    {
        if (proc_.isLoading())
            text = u8 ("악기를 읽는 중…");
        else if (proc_.lastError().isNotEmpty())
            text = proc_.lastError();
        else
        {
            const auto inst = proc_.instrument();
            text = inst.articulations.empty() ? u8 ("주법은 피아노롤에서 노트를 고르고 '주법' 단추로 노트마다 정할 수 있어요.")
                                              : juce::String (inst.articulations.size()) + u8 ("가지 주법 · 피아노롤에서 노트를 고르고 '주법' 단추로 바꿔요");
        }
    }
    subtitle_.setText (text, juce::dontSendNotification);
    status_.setText (s.busy ? s.message : juce::String(), juce::dontSendNotification);
    if (Library::get().generation() != shownGeneration_)
        refresh();
}

void OrchestraEditor::paint (juce::Graphics& g)
{
    g.fillAll (theme::surfaceLow);
    auto r = getLocalBounds().reduced (theme::space::l);
    const auto libTop = librariesHeading_.getY() - theme::space::s;
    if (libTop > 0)
    {
        g.setColour (theme::outlineVariant);
        g.fillRect (r.getX(), libTop, r.getWidth(), 1);
    }
}

void OrchestraEditor::resized()
{
    auto r = getLocalBounds().reduced (theme::space::l);
    auto top = r.removeFromTop (36);
    pick_.setBounds (top.removeFromRight (140));
    title_.setBounds (top);
    subtitle_.setBounds (r.removeFromTop (22));
    r.removeFromTop (theme::space::s);

    // 주법 칩: 줄바꿈하며 채운다
    {
        auto x = r.getX(), y = r.getY();
        const auto h = theme::size::compact + 4;
        for (auto* chip : articulations_)
        {
            const auto w = juce::jlimit (72, 220, juce::GlyphArrangement::getStringWidthInt (theme::font (theme::type::label, true), chip->getButtonText()) + 44);
            if (x + w > r.getRight() && x > r.getX())
            {
                x = r.getX();
                y += h + 6;
            }
            chip->setBounds (x, y, w, h);
            x += w + 6;
        }
        const auto used = articulations_.isEmpty() ? 0 : (y - r.getY()) + h;
        r.removeFromTop (used + theme::space::l);
    }

    librariesHeading_.setBounds (r.removeFromTop (28));
    for (auto& row : packs_)
    {
        auto line = r.removeFromTop (40);
        // 칸 자리는 단추가 없어도 비워 둔다 (줄마다 상태 글자가 같은 자리에 오게)
        const auto place = [&] (juce::Button& b, int w) { b.setBounds (line.removeFromRight (w).reduced (2, 4)); line.removeFromRight (4); };
        place (row->notice, 56);
        place (row->page, 96);
        place (row->import, 110);
        place (row->get, 64);
        row->state.setBounds (line.removeFromRight (60));
        row->name.setBounds (line);
    }
    status_.setBounds (r.removeFromTop (24));

    if (notice_.isVisible())
    {
        auto n = getLocalBounds().reduced (theme::space::l);
        closeNotice_.setBounds (n.removeFromBottom (40).removeFromRight (96).reduced (2, 4));
        notice_.setBounds (n.withTrimmedBottom (4));
    }
}

} // namespace pd::orchestra
