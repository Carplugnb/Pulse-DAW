#pragma once
#include "FakeSplice.h"

namespace pd::test
{

/** 조건이 맞을 때까지 메시지를 돌리며 기다린다. */
inline bool pumpUntil (const std::function<bool()>& done, int ms = 8000)
{
    const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) ms;
    while (! done())
    {
        if (juce::Time::getMillisecondCounter() > end)
            return false;
        pumpMessages (10);
    }
    return true;
}

/** Splice 공식 연결: 글 읽기 · 로그인 · 토큰 갱신 · 찾기 · 받기 (흉내 서버로). */
inline void selfTestSplice (Checker& check)
{
    using namespace splice;

    // 1. 서버가 준 글
    {
        const auto r = parseResults (FakeSplice::page (1));
        const auto fine = r.sounds.size() == 3 && r.total == 11 && r.more;
        check (fine && r.sounds[0].name == "PULSE_128_keys_warm_Am.wav" && r.sounds[0].bpm == 128.0 && r.sounds[0].key == "Am" && r.sounds[0].seconds == 7.5
                   && r.sounds[0].loop && r.sounds[0].tags == juce::StringArray { "keys", "chords", "warm" } && r.sounds[0].uuid.endsWith ("01"),
               "Splice results are read: name, tempo, key, length, tags");
        check (fine && ! r.sounds[1].loop && r.sounds[1].key.isEmpty() && r.sounds[1].bpm == 0.0 && r.sounds[2].key == "C#" && r.sounds[2].pack == "Other. Pack",
               "one-shots without a key and packs with a dot in the name are read too");
        const auto fits = parseResults (FakeSplice::compatible());
        check (fits.sounds.size() == 3 && fits.sounds[0].semitones == 0 && fits.sounds[1].semitones == -3 && fits.sounds[2].semitones == 2 && ! fits.more,
               "sounds that fit say how far to pitch them");
        check (parseResults ("Nothing here").sounds.empty() && parseResults ({}).sounds.empty(), "an answer without sounds gives an empty list");
        check (keyFromServer ("a# minor") == "A#m" && keyFromServer ("eb major") == "Eb" && keyFromServer ("g") == "G" && keyFromServer ("unknown").isEmpty(), "keys are written our way");
        check (findDownloadUrl ("Get it: [here](https://files.example.com/a.wav?sig=1%2F2&x=3), page https://splice.com/sounds/sample/a", {}) == "https://files.example.com/a.wav?sig=1%2F2&x=3"
                   && findDownloadUrl ("See https://splice.com/plans.", {}).isEmpty(),
               "the file's address is told apart from the page about it");
        check (findDownloadUrl ("{\"page\":\"https://splice.com/x\",\"asset\":{\"download_url\":\"https://files.example.com/a.wav?A=1\\u0026B=%2F\"}}", {}) == "https://files.example.com/a.wav?A=1&B=%2F",
               "also when the answer is JSON");
        const auto ko = [] (const char* t) { return juce::String::fromUTF8 (t); };
        check (searchWords (ko ("따뜻한 로즈 코드")) == ko ("따뜻한 rhodes chords") && searchWords ("dark reese 808") == "dark reese 808" && searchWords (ko ("코드")) == "chords",
               "Korean instrument names become the words the service knows, the rest stays");
        check (net::findAnswer ("event: message\ndata: {\"id\":4,\"result\":1}\n\nevent: message\ndata: {\"id\":5,\r\ndata: \"result\":{\"a\":7}}\n\n", 5)["result"]["a"] == juce::var (7)
                   && net::findAnswer ("data: {\"id\":5,\"resu", 5).isVoid(),
               "an answer split over lines is put together, half an answer is not taken");
    }

    const auto folder = freshFolder ("splice");
    const auto accountFile = folder.getChildFile ("splice.account");
    FakeSplice server;

    // 2. 로그인
    {
        net::Account account (server.mcp(), accountFile);
        juce::String error;
        const auto address = account.begin ({ "com.pocketdaw.app:/splice" }, error);
        check (address.startsWith (server.base() + "/oauth/authorize?") && error.isEmpty() && account.redirect() == "com.pocketdaw.app:/splice" && ! account.isConnected(),
               "signing in starts at the service's own page");
        const auto back = server.approve (address);
        check (! account.finish (back.upToFirstOccurrenceOf ("&state=", false, false) + "&state=someone-else", error) && error.isNotEmpty() && ! account.isConnected(),
               "an answer to a sign-in we did not start is refused");
        check (account.finish (back, error) && account.isConnected(), "while the real answer still counts");
        check (! account.finish (back, error), "but only once");
        account.forget();
        check (! account.isConnected() && account.finish (server.approve (account.begin ({ "com.pocketdaw.app:/splice" }, error)), error) && account.isConnected() && server.registrations == 1,
               "signing in again works without registering the app twice (" + error + ")");
        check (net::Account (server.mcp(), accountFile).isConnected() && ! net::Account ("https://other.example/mcp", accountFile).isConnected(),
               "the sign-in is kept for next time, for that service only");
        const auto pending = server.approve (account.begin ({ "com.pocketdaw.app:/splice" }, error));
        net::Account reopened (server.mcp(), accountFile);
        check (reopened.finish (pending, error) && reopened.isConnected() && ! net::Account (server.mcp(), accountFile).finish (pending, error),
               "a sign-in is finished even if the app was closed while the browser was open (" + error + ")");
        account.begin ({ "com.pocketdaw.app:/splice" }, error, true);
        check (server.registrations == 2 && account.finish (server.approve (account.begin ({ "com.pocketdaw.app:/splice" }, error)), error) && server.registrations == 2,
               "a fresh start registers the app again, once");
        server.forgetClients();
        check (account.token (true).isEmpty() && ! account.isConnected() && account.finish (server.approve (account.begin ({ "com.pocketdaw.app:/splice" }, error)), error)
                   && server.registrations == 3,
               "if the service forgot the app, the next sign-in registers it again (" + error + ")");
        check (! account.finish ("com.pocketdaw.app:/splice?error=access_denied&state=" + FakeSplice::query (account.begin ({ "com.pocketdaw.app:/splice" }, error), "state"), error)
                   && error == juce::String::fromUTF8 ("연결을 취소했어요"),
               "cancelling in the browser says so");
    }
    {
        // 앱 주소를 받아 주지 않는 서버: 기기 안의 작은 문으로 돌아온다 (진짜 HTTP 로)
        server.refuseAppScheme = true;
        const auto file = folder.getChildFile ("loopback.account");
        net::LoopbackListener listener;
        net::Account account (server.mcp(), file);
        juce::String error, seen;
        juce::WaitableEvent arrived;
        listener.onRedirect = [&] (const juce::String& a) { seen = a; arrived.signal(); };
        const auto address = account.begin ({ "com.pocketdaw.app:/splice", listener.address() }, error);
        const auto page = net::request ("GET", server.approve (address), {});
        check (listener.address().startsWith ("http://127.0.0.1:") && account.redirect() == listener.address() && page.status == 200 && page.body.contains ("Pulse")
                   && arrived.wait (3000) && account.finish (seen, error) && account.isConnected(),
               "without the app's own address the browser comes back through a door on the device (" + error + ")");
        check (net::request ("GET", listener.address().upToLastOccurrenceOf ("/", false, false) + "/other", {}).status == 404, "that door opens for nothing else");
        server.refuseAppScheme = false;
    }

    // 3. 도구 부르기, 토큰과 연결이 끊겼을 때
    {
        juce::String error;
        net::Account account (server.mcp(), accountFile);
        account.finish (server.approve (account.begin ({ "com.pocketdaw.app:/splice" }, error)), error);
        net::McpClient client (server.mcp(), account);
        auto* o = new juce::DynamicObject();
        o->setProperty ("query", "warm");
        const juce::var arguments (o);
        const auto first = client.call ("describe_a_sound", arguments);
        check (first.ok() && first.text.contains ("PULSE_128_keys_warm_Am.wav") && server.initialises == 1, "a search goes through (" + first.error + ")");
        server.plainJson = true;
        check (client.call ("describe_a_sound", arguments).ok() && server.initialises == 1, "answers come as a stream or as plain JSON");
        server.plainJson = false;
        const auto refreshed = server.refreshes.load();
        server.expireToken();
        check (client.call ("describe_a_sound", arguments).ok() && server.refreshes == refreshed + 1, "when the pass runs out it is renewed without asking");
        server.forgetSessions();
        check (client.call ("describe_a_sound", arguments).ok() && server.initialises == 2, "when the server forgets us we introduce ourselves again");
        server.expireToken();
        server.refuseRefresh = true;
        const auto out = client.call ("describe_a_sound", arguments);
        check (! out.ok() && out.signInAgain && ! account.isConnected(), "when it cannot be renewed the app asks to sign in again");
        server.refuseRefresh = false;
        check (server.badRequests == 0, "every request followed the service's rules (" + juce::String (server.badRequests.load()) + " did not)");
    }

    // 4. 찾기와 받기 (화면이 쓰는 길)
    {
        Catalog catalog (folder.getChildFile ("catalog.account"), server.mcp());
        juce::String opened, said;
        int changes = 0;
        catalog.onUrl = [&] (const juce::String& a) { opened = a; };
        catalog.onChanged = [&] (const juce::String& m) { said = m; ++changes; };
        catalog.connect();
        check (pumpUntil ([&] { return opened.isNotEmpty(); }), "connecting gives the address to open in the browser");
        check (! catalog.handleRedirect ("content://media/external/1") && catalog.handleRedirect (server.approve (opened)) && pumpUntil ([&] { return changes > 0; }) && catalog.isConnected(),
               "coming back from the browser finishes the sign-in (" + said + ")");

        Results got;
        int answers = 0;
        const auto take = [&] (Results r) { got = std::move (r); ++answers; };
        Query q;
        q.text = juce::String::fromUTF8 ("따뜻한 코드");
        q.bpm = 128.0;
        q.key = "A";
        q.minor = true;
        q.type = Query::Type::loop;
        catalog.search (q, take);
        pumpUntil ([&] { return answers == 1; });
        auto a = server.lastArguments();
        check (got.sounds.size() == 3 && server.lastTool() == "describe_a_sound" && a["query"].toString() == juce::String::fromUTF8 ("따뜻한 chords") && (int) a["bpm_min"] == 122 && (int) a["bpm_max"] == 134
                   && a["key"] == juce::var ("A") && a["scale"] == juce::var ("minor") && a["type"] == juce::var ("loop") && ! a.hasProperty ("page"),
               "a search carries the song's tempo and key");
        q.page = 2;
        catalog.search (q, take);
        pumpUntil ([&] { return answers == 2; });
        check (got.sounds.size() == 1 && ! got.more && (int) server.lastArguments()["page"] == 2, "the next page comes when asked");
        catalog.search ({ .text = "one" }, take);
        catalog.search ({ .text = "two" }, take);
        pumpUntil ([&] { return answers == 3; });
        pumpMessages (100);
        check (answers == 3 && server.lastArguments()["query"] == juce::var ("two") && ! server.lastArguments().hasProperty ("bpm_min"), "only the last of two quick searches answers");
        const auto search = [&] (const Query& what)
        {
            const auto before = answers;
            catalog.search (what, take);
            pumpUntil ([&] { return answers > before; });
        };
        q.type = Query::Type::oneShot;
        search (q);
        check (! server.lastArguments().hasProperty ("bpm_min") && server.lastArguments()["type"] == juce::var ("oneshot"), "one-shots are looked for without a tempo, they have none");
        const auto uuid = [] (int n) { return "00000000-0000-0000-0000-0000000000" + juce::String (n).paddedLeft ('0', 2); };
        Query fits;
        fits.fitsWith = { uuid (1) };
        search (fits);
        check (server.lastTool() == "find_compatible_sounds" && server.lastArguments()["seed_asset_uuids"][0].toString() == uuid (1) && got.sounds[1].semitones == -3
                   && ! server.lastArguments().hasProperty ("seed_pitch_offsets"),
               "sounds that fit a sound are found");
        fits.fitsWith = { uuid (99), uuid (5) };
        fits.fitsPitch = { 0, 2 };
        search (fits);
        check (got.error.isEmpty() && got.sounds.size() == 3 && server.lastArguments()["seed_asset_uuids"].size() == 1 && server.lastArguments()["seed_asset_uuids"][0].toString() == uuid (5)
                   && (int) server.lastArguments()["seed_pitch_offsets"][0] == 2,
               "one sound the service knows nothing about does not spoil the others");
        fits.fitsWith = { uuid (99) };
        search (fits);
        check (got.sounds.empty() && got.error.contains (juce::String::fromUTF8 ("어울림 정보가 아직 없어요")), "and alone it is explained");
        fits.fitsWith = { uuid (2) };
        search (fits);
        check (got.sounds.empty() && got.error.contains (juce::String::fromUTF8 ("드럼에는 음이 없어서")), "a refusal is explained in our words");

        const auto sounds = parseResults (FakeSplice::page (1)).sounds;
        const auto into = folder.getChildFile ("Splice");
        juce::File file;
        juce::String error;
        int done = 0;
        const auto keep = [&] (juce::File f, juce::String e) { file = f; error = e; ++done; };
        catalog.download (sounds[0], into, keep);
        check (catalog.isDownloading (sounds[0].uuid), "a sound says it is on its way");
        catalog.download (sounds[0], into, keep); // 두 번 눌러도 한 번만
        pumpUntil ([&] { return done == 1; });
        pumpMessages (100);
        const auto info = samples::describe (file, into);
        check (done == 1 && error.isEmpty() && file == into.getChildFile ("PULSE_128_keys_warm_Am.wav") && file.getSize() > 1000 && info.bpm == 128.0 && info.key == "Am" && server.downloads == 1,
               "a sound is downloaded once, with its tempo and key in the name (" + error + ")");
        catalog.download (sounds[0], into, keep);
        check (done == 2 && file.existsAsFile() && server.downloads == 1, "a sound we already have is not asked for again");
        catalog.download (sounds[2], into, keep);
        pumpUntil ([&] { return done == 3; });
        check (error == juce::String::fromUTF8 ("Splice 크레딧이 모자라요") && file == juce::File() && into.getNumberOfChildFiles (juce::File::findFiles, "*.wav;*.part") == 1,
               "without credits it says so and leaves no broken file");

        // 이름이 똑같은 다른 소리 (진짜 팩에 있다)
        const auto get = [&] (const Sound& s)
        {
            const auto before = done;
            catalog.download (s, into, keep);
            pumpUntil ([&] { return done > before; });
            return file;
        };
        auto twin = sounds[0];
        twin.uuid = uuid (31);
        check (catalog.existing (twin, into) == juce::File() && catalog.existing (sounds[0], into).existsAsFile(), "another sound with the same name does not count as received");
        const auto first = catalog.existing (sounds[0], into), second = get (twin);
        check (second != first && second.existsAsFile() && first.existsAsFile() && catalog.existing (twin, into) == second && catalog.existing (sounds[0], into) == first
                   && Received (into).find (twin) == second && samples::describe (second, into).key == "Am",
               "both are kept apart, also next time (" + second.getFileName() + ")");
        auto sharp = sounds[2];
        sharp.uuid = uuid (33);
        const auto named = get (sharp);
        check (named.getFileName() == "PULSE_126_lead_C#.wav" && Received (into).entryFor (named.getFileName()) != nullptr && Received (into).entryFor (named.getFileName())->key == "C#",
               "a sharp in the name stays (" + named.getFileName() + ")");
        auto kick = sounds[1];
        kick.uuid = uuid (34);
        kick.name = "PULSE_kick_90.wav";
        const auto kickName = get (kick).getFileName();
        const Received book (into);
        check (book.entryFor (kickName) != nullptr && book.entryFor (kickName)->bpm == 0.0, "a number in a one-shot's name is not taken for its tempo");

        catalog.disconnect();
        pumpUntil ([&] { return ! catalog.isConnected(); });
        check (! Catalog (folder.getChildFile ("catalog.account"), server.mcp()).isConnected(), "disconnecting forgets the sign-in");
    }
    {
        // 답을 기다리는 중에 화면이 닫혀도 바로 끝난다
        juce::StreamingSocket silent;
        silent.createListener (48300, "127.0.0.1");
        const auto start = juce::Time::getMillisecondCounter();
        {
            Catalog catalog (folder.getChildFile ("silent.account"), "http://127.0.0.1:48300/mcp");
            catalog.connect();
            juce::Thread::sleep (200);
            const auto asked = juce::Time::getMillisecondCounter();
            const auto connected = catalog.isConnected();
            check (! connected && juce::Time::getMillisecondCounter() - asked < 50, "the screen never waits for the network to know whether we are connected");
        }
        const auto took = (int) (juce::Time::getMillisecondCounter() - start);
        check (took < 3000, "closing the app does not wait for an answer (" + juce::String (took) + " ms)");
    }
    folder.deleteRecursively();
}

} // namespace pd::test
