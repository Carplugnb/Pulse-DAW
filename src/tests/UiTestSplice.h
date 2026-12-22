#pragma once
#include "SpliceTest.h"
#include "../ui/MainComponent.h"
#include "../ui/SystemInfo.h"

namespace pd
{

/** Splice 에서 찾기 화면: 연결 → 찾기 → 어울리는 소리 → 받기 → 넣기 (흉내 서버로). */
template <typename Snapshot, typename Pump>
void uiTestSpliceSearch (Session& session, MainComponent& main, test::Checker& check, const Snapshot& snapshot, const Pump& pump)
{
    auto& pane = main.browser().splicePane();
    pane.setWebMode (false);
    auto& s = pane.search();
    test::FakeSplice server;
    const auto accountFile = test::freshFolder ("ui-splice-account").getChildFile ("splice.account");
    s.useCatalog (std::make_unique<splice::Catalog> (accountFile, server.mcp()));
    juce::StringArray opened;
    s.openAddress = [&opened] (const juce::String& a) { opened.add (a); };
    settings::setFlag ("spliceCreditOk", true);
    settings::setFlag ("spliceListenSeen", false);
    const auto until = [] (const std::function<bool()>& f) { return test::pumpUntil (f, 6000); };
    main.resized();
    pump (50);

    check (pane.search().isVisible() && ! pane.web().isVisible() && s.connectButton().isVisible() && ! s.list().isVisible(), "the Splice tab starts with connecting an account, not with a web page");
    snapshot ("44a-splice-connect");
    s.connectButton().triggerClick();
    check (until ([&] { return opened.size() == 1; }) && opened[0].startsWith (server.base()), "connecting opens the sign-in page in the browser");
    snapshot ("44b-splice-waiting");
    systeminfo::pretendShared (server.approve (opened[0])); // 브라우저가 앱을 다시 부른 것처럼
    check (until ([&] { return s.isConnected(); }) && ! s.connectButton().isVisible() && s.tempoChip().isVisible() && main.overlay() == nullptr,
           "coming back from the browser shows the search, not the plug-in import");

    session.setBpm (128.0);
    s.refresh();
    s.searchFor (juce::String::fromUTF8 ("따뜻한 코드"));
    check (until ([&] { return ! s.isBusy() && s.sounds().size() == 3; }) && s.list().isVisible() && s.list().getListBoxModel()->getNumRows() == 4,
           "a search lists the sounds and offers more (" + s.message() + ")");
    check ((int) server.lastArguments()["bpm_min"] == 122 && ! server.lastArguments().hasProperty ("key") && s.tempoChip().getButtonText().endsWith ("128"),
           "it looks near the song's tempo by default");
    main.resized();
    pump (80);
    snapshot ("44c-splice-results");
    s.tapped (3, 10);
    check (until ([&] { return ! s.isBusy() && s.sounds().size() == 4; }), "'more' adds the next page below");
    s.loopChip().triggerClick();
    check (until ([&] { return ! s.isBusy() && server.lastArguments()["type"] == juce::var ("loop"); }) && s.sounds().size() == 3, "a chip searches again with the new condition");

    {
        const auto itemOn = [&] (int row)
        {
            const auto menu = s.menuFor (row);
            juce::PopupMenu::MenuItemIterator it (menu);
            return it.next() && it.getItem().isEnabled;
        };
        check (itemOn (0) && ! itemOn (1), "sounds that fit can be looked for from a melody, not from a drum");
    }
    s.searchFrom (s.sounds()[0], true);
    check (until ([&] { return ! s.isBusy() && s.sounds().size() == 3 && s.sounds()[1].semitones == -3; }) && s.leaveButton().isVisible(), "sounds that fit open on top of the search");
    pump (50);
    snapshot ("44d-splice-fits");
    s.leaveButton().triggerClick();
    check (until ([&] { return s.sounds().size() == 3 && s.sounds()[0].name.contains ("keys_warm"); }) && ! s.leaveButton().isVisible(), "and back leads to the first results");

    const auto right = s.list().getVisibleRowWidth() - 10;
    s.tapped (0, 60);
    check (opened.size() == 2 && opened[1] == s.sounds()[0].link, "a sound we do not have yet plays on its Splice page");
    s.tapped (0, right);
    check (until ([&] { return pane.numReceived() == 1; }) && server.downloads == 1 && main.snackbar().isVisible() && main.snackbar().actionLabel() == juce::String::fromUTF8 ("넣기"),
           "one tap receives the sound and offers to put it in");
    const auto before = session.tracks().size();
    session.select (nullptr, nullptr);
    s.tapped (0, right);
    pump (50);
    check (session.tracks().size() == before + 1 && server.downloads == 1, "after that the same place puts it on a track");
    s.tapped (0, 60);
    check (opened.size() == 2 && main.browser().sampleBrowser().preview().isPlaying (splice::Catalog::existing (s.sounds()[0], pane.folder())), "and it plays here");
    main.browser().sampleBrowser().preview().stop();
    while (session.tracks().size() > before)
        session.deleteTrack (*session.tracks().getLast());
    main.snackbar().setVisible (false);

    s.searchFor ("nothing");
    check (until ([&] { return ! s.isBusy(); }) && s.sounds().empty() && s.message().isNotEmpty(), "no result says what to try");

    // 다른 앱에서 '공유' 한 소리
    const auto shared = test::freshFolder ("ui-splice-shared").getChildFile ("Shared_Loop_100_Em.wav");
    test::writeSineWav (shared, 0.5, 330.0);
    systeminfo::pretendShared (systeminfo::sharedSoundPrefix + shared.getFullPathName());
    check (until ([&] { return main.snackbar().isVisible(); }) && main.snackbar().actionLabel() == juce::String::fromUTF8 ("넣기") && main.overlay() == nullptr,
           "a sound shared from another app is offered for the song");
    main.snackbar().setVisible (false);

    // 폰
    main.setSize (780, 360);
    pump (80);
    s.searchFor ("warm");
    until ([&] { return ! s.isBusy() && s.sounds().size() == 3; });
    check (s.list().getHeight() >= SpliceSearch::rowHeight, "on a phone at least one result is visible (" + juce::String (s.list().getHeight()) + " px)");
    check (s.loopChip().getWidth() >= 60 && s.loopChip().getWidth() == s.loopChip().getParentComponent()->getLocalArea (&s.loopChip(), s.loopChip().getLocalBounds()).getWidth(),
           "the condition chips keep their size and scroll sideways");
    snapshot ("44e-splice-phone");
    main.setSize (1280, 800);
    pump (80);

    // 뒤 시험에 남지 않게
    pane.folder().deleteRecursively();
    pane.refreshReceived();
    shared.getParentDirectory().deleteRecursively();
    s.useCatalog (std::make_unique<splice::Catalog> (accountFile.getSiblingFile ("none.account"), server.mcp()));
    settings::setFlag ("spliceCreditOk", false);
}

} // namespace pd
