#pragma once
#include "StandInsTest.h"
#include "TestUtils.h"
#include "../ui/MainComponent.h"
#include "../ui/PluginAppPage.h"

namespace pd
{

/** 옛 앱에서 새 앱으로: 첫 화면의 카드로 곡을 가져오고, 새 앱을 알리고, 이 앱에 없는 악기가 든 곡을 열면 알려 준다. */
template <typename Snapshot, typename Pump>
void uiTestMoving (Session& session, MainComponent& main, test::Checker& check, const Snapshot& snapshot, const Pump& pump)
{
    const auto until = [] (const std::function<bool()>& f) { return test::pumpUntil (f, 6000); };
    for (const auto* flag : { "moveInClosed", "newAppClosed", "welcomeClosed" })
        settings::setFlag (flag, false);

    main.setSize (1280, 800);
    main.showHome();
    pump (80);
    auto* home = main.home();
    check (! home->moveInCard().isVisible() && ! home->newAppCard().isVisible(), "with nothing to bring over there is no card about it");

    const auto old = test::freshFolder ("moving-old"), mine = test::freshFolder ("moving-new");
    const auto put = [] (const juce::File& f, const juce::String& text) { f.getParentDirectory().createDirectory(); f.replaceWithText (text); };
    for (int i = 0; i < 12; ++i)
        put (old.getChildFile ("Projects/" + juce::String::fromUTF8 ("옛 노래 ") + juce::String (i + 1) + ".tracktionedit"), "<EDIT/>");
    put (old.getChildFile ("Samples/kick.wav"), juce::String::repeatedString ("k", 90000));
    auto& button = home->moveInCard().button();
    button.source.list = [old] (juce::StringArray& lines)
    {
        for (const auto& f : old.findChildFiles (juce::File::findFiles, true))
            lines.add (f.getRelativePathFrom (old) + "\t" + juce::String (f.getSize()) + "\t" + juce::String (f.getLastModificationTime().toMilliseconds()));
        return true;
    };
    button.source.copy = [old] (const juce::String& path, const juce::File& to) { juce::Thread::sleep (20); return old.getChildFile (path).copyFileTo (to); };
    folders::setRootForTesting (mine);
    button.look();
    until ([&] { return home->moveInCard().isVisible(); });
    check (home->moveInCard().isVisible() && ! home->welcomeCard().isVisible() && home->moveInCard().getBottom() < home->continueCard().getY() && button.offer().songs == 12,
           "songs in the old app are offered at the top, alone");
    snapshot ("96-moving-card");
    main.setSize (400, 820);
    main.showHome();
    pump (60);
    snapshot ("96b-moving-card-phone");
    check (button.getWidth() >= 80 && home->moveInCard().getLocalBounds().contains (button.getBounds()) && home->moveInCard().getHeight() == home->moveInCard().heightFor (home->moveInCard().getWidth())
               && home->moveInCard().getBottom() < home->continueCard().getY(),
           "the card fits a phone too");
    main.setSize (1280, 800);
    main.showHome();
    button.triggerClick();
    until ([&] { return button.state() == MoveInButton::State::bringing && button.getButtonText().endsWithChar ('%'); });
    check (button.getButtonText().endsWithChar ('%'), "while they come over it tells how far (" + button.getButtonText() + ")");
    until ([&] { return button.state() == MoveInButton::State::idle; });
    pump (40);
    check (mine.getChildFile ("Projects").getNumberOfChildFiles (juce::File::findFiles, "*.tracktionedit") == 12 && mine.getChildFile ("Samples/kick.wav").getSize() == 90000 && ! home->moveInCard().isVisible(),
           "twelve songs and their sounds are here now, and the card is gone");
    folders::setRootForTesting ({});

    // 새 앱이 나왔다는 카드 (공개판에서만 나온다)
    if (edition::gplParts)
    {
        home->offerNewApp();
        pump (40);
        check (home->newAppCard().isVisible(), "the old app tells that the new one is out");
        snapshot ("97-new-app-card");
        home->newAppCard().closeButton().triggerClick();
        until ([&] { return ! home->newAppCard().isVisible(); });
        home->offerNewApp();
        check (! home->newAppCard().isVisible(), "and does not nag once it is closed");
    }
    else
    {
        // 이 앱에 없는 악기가 든 곡: 바꿔서 열고 무엇을 했는지 말한다
        session.newProject (Session::ProjectTemplate::empty);
        auto* t = session.addBuiltInTrack ("pulse-wave", "Lead");
        session.save();
        const auto file = session.currentFile();
        auto song = juce::ValueTree::fromXml (file.loadFileAsString());
        auto turned = false;
        const std::function<void (juce::ValueTree)> turn = [&] (juce::ValueTree v)
        {
            if (v[te::IDs::filename].toString() == "pocketdaw:pulse-wave")
            {
                v.setProperty (te::IDs::filename, "pocketdaw:vial", nullptr);
                v.setProperty (te::IDs::state, standinstest::text (standinstest::vital ({}, "Old Lead")).toBase64Encoding(), nullptr);
                turned = true;
            }
            for (auto child : v)
                turn (child);
        };
        turn (song);
        session.newProject (Session::ProjectTemplate::empty);
        if (const auto xml = song.createXml())
            xml->writeTo (file);
        main.showHome();
        pump (80);
        ProjectCard* card = nullptr;
        for (int i = 0; i < home->numCards(); ++i)
            if (home->card (i)->file() == file)
                card = home->card (i);
        if (card != nullptr && card->onOpen)
            card->onOpen (*card);
        until ([&] { return session.currentFile() == file && ! main.homeShown(); });
        pump (60);
        te::Plugin* inst = nullptr;
        for (auto* track : session.tracks())
            if (track->getName() == "Lead")
                inst = session.instrumentOf (*track);
        check (t != nullptr && turned && inst != nullptr && builtInIdOf (*inst) == "pulse-wave" && presets::loadedName (*inst) == "Old Lead", "a song made with a synth this app lacks opens with ours in its place, under the sound's name");
        snapshot ("97-stand-in-told");

        auto page = PluginAppPage ([] {});
        page.setSize (420, page.heightFor (420));
        check (page.button().getButtonText() == juce::String::fromUTF8 ("받기"), "the app that runs Windows plug-ins can be fetched from here");
    }
    old.deleteRecursively();
    mine.deleteRecursively();
    for (const auto* flag : { "moveInClosed", "newAppClosed", "welcomeClosed" })
        settings::setFlag (flag, true);
    if (main.homeShown())
        main.closeHome();
}

} // namespace pd
