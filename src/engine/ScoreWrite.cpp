#include "ScoreWrite.h"
#include "VoiceScore.h"
#include "../plugins/voice/Bank.h"

namespace pd::scorefile
{
namespace
{
constexpr int ppq = 480;
juce::String u8 (const char* t) { return juce::String::fromUTF8 (t); }
juce::int64 tick (double beats) { return (juce::int64) std::llround (beats * ppq); }

/** XML 에 넣을 글 */
juce::String safe (const juce::String& s)
{
    return s.replace ("&", "&amp;").replace ("<", "&lt;").replace (">", "&gt;").replace ("\"", "&quot;");
}
juce::String cdata (const juce::String& s) { return "<![CDATA[" + s.replace ("]]>", "]] >") + "]]>"; }
juce::String json (const juce::String& s) { return juce::JSON::toString (juce::var (s)); }
juce::String number (double v) { return juce::String (v, 3).trimCharactersAtEnd ("0").trimCharactersAtEnd ("."); }

bool holds (const juce::String& lyric) { return lyric == u8 ("ー"); }
/** 부를 글자: 비어 있으면 라, 짧게 끊는 것(っ)은 그대로 */
juce::String word (const Note& n, const char* hold)
{
    return n.lyric.isEmpty() ? u8 ("ら") : holds (n.lyric) ? u8 (hold) : n.lyric;
}

//==============================================================================
/** MusicXML: 마디마다 음 · 쉼표를 채우고, 마디를 넘는 음은 붙임줄로 잇는다 */
void writeMusicXml (const Song& s, const juce::String& title, juce::OutputStream& out)
{
    struct Bar { juce::int64 start, end; int top, bottom; bool shows; };
    std::vector<Bar> bars;
    juce::int64 last = 1;
    for (const auto& t : s.tracks)
        for (const auto& n : t.notes)
            last = juce::jmax (last, tick (n.beat + n.length));
    Meter now;
    if (! s.meters.empty())
        now = s.meters.front();
    size_t next = 1;
    for (juce::int64 at = 0; at < last || bars.empty();)
    {
        auto shows = bars.empty();
        while (next < s.meters.size() && tick (s.meters[next].beat) <= at)
        {
            now = s.meters[next++];
            shows = true;
        }
        const auto length = juce::jmax ((juce::int64) 1, (juce::int64) now.top * ppq * 4 / juce::jmax (1, now.bottom));
        bars.push_back ({ at, at + length, now.top, now.bottom, shows });
        at += length;
    }

    out << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<!DOCTYPE score-partwise PUBLIC \"-//Recordare//DTD MusicXML 3.1 Partwise//EN\" \"http://www.musicxml.org/dtds/partwise.dtd\">\n"
           "<score-partwise version=\"3.1\">\n<work><work-title>" << safe (title) << "</work-title></work>\n<identification><encoding><software>Pulse</software></encoding></identification>\n<part-list>";
    for (size_t p = 0; p < s.tracks.size(); ++p)
        out << "<score-part id=\"P" << (int) p + 1 << "\"><part-name>" << safe (s.tracks[p].name) << "</part-name></score-part>";
    out << "</part-list>\n";
    static const char* const steps[] = { "C", "C", "D", "D", "E", "F", "F", "G", "G", "A", "A", "B" };
    static const bool sharps[] = { false, true, false, true, false, false, true, false, true, false, true, false };
    for (size_t p = 0; p < s.tracks.size(); ++p)
    {
        const auto& notes = s.tracks[p].notes;
        size_t i = 0, t = 0;
        out << "<part id=\"P" << (int) p + 1 << "\">\n";
        for (size_t b = 0; b < bars.size(); ++b)
        {
            const auto& bar = bars[b];
            out << "<measure number=\"" << (int) b + 1 << "\">";
            if (bar.shows)
            {
                out << "<attributes>";
                if (b == 0)
                    out << "<divisions>" << ppq << "</divisions><key><fifths>0</fifths></key>";
                out << "<time><beats>" << bar.top << "</beats><beat-type>" << bar.bottom << "</beat-type></time>";
                if (b == 0)
                    out << "<clef><sign>G</sign><line>2</line></clef>";
                out << "</attributes>";
            }
            for (auto at = bar.start; at < bar.end;)
            {
                for (; t < s.tempos.size() && tick (s.tempos[t].beat) <= at; ++t)
                    out << "<direction placement=\"above\"><direction-type><metronome><beat-unit>quarter</beat-unit><per-minute>" << number (s.tempos[t].bpm)
                        << "</per-minute></metronome></direction-type><sound tempo=\"" << number (s.tempos[t].bpm) << "\"/></direction>";
                while (i < notes.size() && tick (notes[i].beat + notes[i].length) <= at)
                    ++i;
                const auto inside = i < notes.size() && tick (notes[i].beat) <= at;
                auto to = bar.end;
                if (i < notes.size())
                    to = juce::jmin (to, tick (inside ? notes[i].beat + notes[i].length : notes[i].beat));
                if (! inside && t < s.tempos.size()) // 쉬는 동안 빠르기가 바뀌면 거기서 나눈다. 음은 나누지 않는다 (다음 음 앞에 적힌다)
                    to = juce::jmin (to, tick (s.tempos[t].beat));
                out << "<note>";
                if (inside)
                {
                    const auto& n = notes[i];
                    const auto k = ((n.pitch % 12) + 12) % 12;
                    const auto from = at > tick (n.beat), on = to < tick (n.beat + n.length);
                    out << "<pitch><step>" << steps[k] << "</step>" << (sharps[k] ? "<alter>1</alter>" : "") << "<octave>" << n.pitch / 12 - 1 << "</octave></pitch><duration>" << (int) (to - at) << "</duration>"
                        << (from ? "<tie type=\"stop\"/>" : "") << (on ? "<tie type=\"start\"/>" : "") << "<voice>1</voice>";
                    if (from || on)
                        out << "<notations>" << (from ? "<tied type=\"stop\"/>" : "") << (on ? "<tied type=\"start\"/>" : "") << "</notations>";
                    if (! from)
                        out << "<lyric number=\"1\"><syllabic>single</syllabic><text>" << safe (word (n, "ー")) << "</text></lyric>";
                }
                else
                    out << "<rest/><duration>" << (int) (to - at) << "</duration><voice>1</voice>";
                out << "</note>";
                at = to;
            }
            out << "</measure>\n";
        }
        out << "</part>\n";
    }
    out << "</score-partwise>\n";
}

//==============================================================================
/** 박자표가 바뀌는 자리를 마디 번호로 */
std::vector<std::pair<int, Meter>> metersByBar (const Song& s)
{
    std::vector<std::pair<int, Meter>> out;
    auto bar = 0;
    for (size_t i = 0; i < s.meters.size(); ++i)
    {
        if (i > 0)
        {
            const auto& before = s.meters[i - 1];
            bar += juce::roundToInt ((s.meters[i].beat - before.beat) / (before.top * 4.0 / before.bottom));
        }
        out.push_back ({ bar, s.meters[i] });
    }
    if (out.empty())
        out.push_back ({ 0, Meter() });
    return out;
}

/** Synthesizer V: 한 박 = 705600000. 목소리는 비워 둔다 (그 프로그램에서 고른다) */
void writeSvp (const Song& s, juce::OutputStream& out)
{
    const auto blicks = [] (double beats) { return juce::String (tick (beats) * (juce::int64) (705600000 / ppq)); };
    out << "{\"version\":113,\"time\":{\"meter\":[";
    const auto meters = metersByBar (s);
    for (size_t i = 0; i < meters.size(); ++i)
        out << (i > 0 ? "," : "") << "{\"index\":" << meters[i].first << ",\"numerator\":" << meters[i].second.top << ",\"denominator\":" << meters[i].second.bottom << "}";
    out << "],\"tempo\":[";
    for (size_t i = 0; i < s.tempos.size(); ++i)
        out << (i > 0 ? "," : "") << "{\"position\":" << blicks (s.tempos[i].beat) << ",\"bpm\":" << juce::String (s.tempos[i].bpm, 3) << "}";
    out << "]},\"library\":[],\"tracks\":[";
    for (size_t p = 0; p < s.tracks.size(); ++p)
    {
        const auto& t = s.tracks[p];
        const auto id = juce::Uuid().toDashedString();
        out << (p > 0 ? "," : "") << "{\"name\":" << json (t.name) << ",\"dispColor\":\"ff7db235\",\"dispOrder\":" << (int) p << ",\"renderEnabled\":false,\"mixer\":{\"gainDecibel\":0.0,\"pan\":0.0,\"mute\":"
            << (t.muted ? "true" : "false") << ",\"solo\":false,\"display\":true},\"mainGroup\":{\"name\":\"main\",\"uuid\":\"" << id << "\",\"parameters\":{";
        const char* const curves[] = { "pitchDelta", "vibratoEnv", "loudness", "tension", "breathiness", "voicing", "gender" };
        for (const auto* c : curves)
            out << (c == curves[0] ? "" : ",") << "\"" << c << "\":{\"mode\":\"cubic\",\"points\":[]}";
        out << "},\"notes\":[";
        for (size_t i = 0; i < t.notes.size(); ++i)
        {
            const auto& n = t.notes[i];
            out << (i > 0 ? "," : "") << "{\"onset\":" << blicks (n.beat) << ",\"duration\":" << blicks (n.length) << ",\"lyrics\":" << json (word (n, "-")) << ",\"phonemes\":\"\",\"pitch\":" << n.pitch << ",\"attributes\":{}}";
        }
        out << "]},\"mainRef\":{\"groupID\":\"" << id << "\",\"blickOffset\":0,\"pitchOffset\":0,\"isInstrumental\":false,\"database\":{\"name\":\"\",\"language\":\"\",\"phoneset\":\"\"},"
               "\"audio\":{\"filename\":\"\",\"duration\":0.0},\"dictionary\":\"\",\"voice\":{}},\"groups\":[]}";
    }
    out << "],\"renderConfig\":{\"destination\":\"./\",\"filename\":\"untitled\",\"numChannels\":1,\"aspirationFormat\":\"noAspiration\",\"bitDepth\":16,\"sampleRate\":44100,\"exportMixDown\":true}}";
}

//==============================================================================
/** 가나 하나 → 보컬로이드의 일본어 발음 기호. 아는 소리가 아니면 빈 글 */
juce::String vocaloidSymbols (const juce::String& lyric)
{
    const auto all = voice::lyrics::split (lyric.toStdString());
    if (all.size() != 1 || all.front().kana.empty())
        return {};
    const auto& s = all.front();
    if (s.vowel == "N")
        return "N\\";
    if (s.vowel.empty() || s.coda.size() > 0)
        return {};
    const auto vowel = s.vowel == "u" ? juce::String ("M") : juce::String (s.vowel);
    const auto soft = s.glide || s.vowel == "i"; // い 단과 요음은 혀를 붙인 소리
    static const std::map<std::string, std::pair<const char*, const char*>> table {
        { "k", { "k", "k'" } }, { "g", { "g", "g'" } }, { "s", { "s", "S" } }, { "sh", { "S", "S" } }, { "z", { "dz", "dZ" } }, { "j", { "dZ", "dZ" } }, { "t", { "t", "t'" } }, { "ch", { "tS", "tS" } }, { "ts", { "ts", "ts" } },
        { "d", { "d", "d'" } }, { "n", { "n", "J" } }, { "h", { "h", "C" } }, { "f", { "p\\", "p\\'" } }, { "b", { "b", "b'" } }, { "v", { "b", "b'" } }, { "p", { "p", "p'" } }, { "m", { "m", "m'" } }, { "r", { "4", "4'" } }, { "y", { "j", "j" } }, { "w", { "w", "w" } } };
    if (s.onset.empty())
        return vowel;
    const auto it = table.find (s.onset);
    return it != table.end() ? juce::String (soft ? it->second.second : it->second.first) + " " + vowel : juce::String();
}

/** 보컬로이드 4 (3 · 5 · 6 도 연다). 곡 앞에 빈 마디 넷이 있다 */
void writeVsqx (const Song& s, const juce::String& title, juce::OutputStream& out)
{
    const auto meters = metersByBar (s);
    constexpr int pre = 4;
    const auto lead = (juce::int64) pre * ppq * 4 * meters.front().second.top / meters.front().second.bottom;
    out << "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"no\"?>\n<vsq4 xmlns=\"http://www.yamaha.co.jp/vocaloid/schema/vsq4/\" xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\" "
           "xsi:schemaLocation=\"http://www.yamaha.co.jp/vocaloid/schema/vsq4/ vsq4.xsd\">\n<vender>" << cdata ("Yamaha corporation") << "</vender><version>" << cdata ("4.0.0.3") << "</version>\n"
           "<vVoiceTable><vVoice><bs>0</bs><pc>0</pc><id>" << cdata ("BCXDC6CZLSZHZCB4") << "</id><name>" << cdata ("VY2V3") << "</name><vPrm><bre>0</bre><bri>0</bri><cle>0</cle><gen>0</gen><ope>0</ope></vPrm></vVoice></vVoiceTable>\n"
           "<mixer><masterUnit><oDev>0</oDev><rLvl>0</rLvl><vol>0</vol></masterUnit>";
    for (size_t p = 0; p < s.tracks.size(); ++p)
        out << "<vsUnit><tNo>" << (int) p << "</tNo><iGin>0</iGin><sLvl>-898</sLvl><sEnable>0</sEnable><m>" << (s.tracks[p].muted ? 1 : 0) << "</m><s>0</s><pan>64</pan><vol>0</vol></vsUnit>";
    out << "<monoUnit><iGin>0</iGin><sLvl>-898</sLvl><sEnable>0</sEnable><m>0</m><s>0</s><pan>64</pan><vol>0</vol></monoUnit><stUnit><iGin>0</iGin><m>0</m><s>0</s><vol>-129</vol></stUnit></mixer>\n"
           "<masterTrack><seqName>" << cdata (title) << "</seqName><comment>" << cdata ("Pulse") << "</comment><resolution>" << ppq << "</resolution><preMeasure>" << pre << "</preMeasure>";
    for (size_t i = 0; i < meters.size(); ++i)
        out << "<timeSig><m>" << (i == 0 ? 0 : meters[i].first + pre) << "</m><nu>" << meters[i].second.top << "</nu><de>" << meters[i].second.bottom << "</de></timeSig>";
    for (size_t i = 0; i < s.tempos.size(); ++i)
        out << "<tempo><t>" << (i == 0 ? (juce::int64) 0 : lead + tick (s.tempos[i].beat)) << "</t><v>" << juce::roundToInt (s.tempos[i].bpm * 100.0) << "</v></tempo>";
    out << "</masterTrack>\n";
    const juce::String part ("<pStyle><v id=\"accent\">50</v><v id=\"bendDep\">8</v><v id=\"bendLen\">0</v><v id=\"decay\">50</v><v id=\"fallPort\">0</v><v id=\"opening\">127</v><v id=\"risePort\">0</v></pStyle>");
    const juce::String style ("<nStyle><v id=\"accent\">50</v><v id=\"bendDep\">8</v><v id=\"bendLen\">0</v><v id=\"decay\">50</v><v id=\"fallPort\">0</v><v id=\"opening\">127</v><v id=\"risePort\">0</v><v id=\"vibLen\">0</v><v id=\"vibType\">0</v></nStyle>");
    for (size_t p = 0; p < s.tracks.size(); ++p)
    {
        const auto& t = s.tracks[p];
        juce::int64 end = ppq * 4;
        for (const auto& n : t.notes)
            end = juce::jmax (end, tick (n.beat + n.length));
        out << "<vsTrack><tNo>" << (int) p << "</tNo><name>" << cdata (t.name) << "</name><comment>" << cdata (t.name) << "</comment>\n<vsPart><t>" << lead << "</t><playTime>" << end << "</playTime><name>" << cdata (t.name)
            << "</name><comment>" << cdata ({}) << "</comment><sPlug><id>" << cdata ("ACA9C502-A04B-42b5-B2EB-5CEA36D16FCE") << "</id><name>" << cdata ("VOCALOID2 Compatible Style") << "</name><version>" << cdata ("3.0.0.1")
            << "</version></sPlug>" << part << "<singer><t>0</t><bs>0</bs><pc>0</pc></singer>\n";
        for (const auto& n : t.notes)
        {
            const auto lyric = word (n, "-");
            const auto symbols = lyric == "-" ? juce::String ("-") : vocaloidSymbols (lyric);
            out << "<note><t>" << tick (n.beat) << "</t><dur>" << tick (n.beat + n.length) - tick (n.beat) << "</dur><n>" << n.pitch << "</n><v>64</v><y>" << cdata (lyric) << "</y><p>" << cdata (symbols.isNotEmpty() ? symbols : juce::String ("a"))
                << "</p>" << style << "</note>\n";
        }
        out << "<plane>0</plane></vsPart></vsTrack>\n";
    }
    out << "<monoTrack></monoTrack><stTrack></stTrack>\n<aux><id>" << cdata ("AUX_VST_HOST_CHUNK_INFO") << "</id><content>" << cdata ("VlNDSwAAAAADAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA=") << "</content></aux>\n</vsq4>\n";
}

//==============================================================================
/** UTAU: 음과 쉼표를 차례로. 이어 가는 음은 앞 모음의 가나로 적는다 (목소리마다 있는 것은 그것뿐이다) */
void writeUst (const Song& s, const juce::String& title, juce::OutputStream& out)
{
    juce::String text;
    const auto line = [&text] (const juce::String& l) { text << l << "\r\n"; };
    auto tempo = s.tempos.begin();
    line ("[#VERSION]");
    line ("UST Version1.2");
    const auto where = text.length(); // 글자 집합은 다 적고 나서 정한다
    line ("[#SETTING]");
    line ("Tempo=" + juce::String (tempo != s.tempos.end() ? tempo->bpm : 120.0, 2));
    line ("Tracks=1");
    line ("ProjectName=" + title);
    line ("Mode2=True");
    if (tempo != s.tempos.end())
        ++tempo;
    auto number = 0;
    juce::int64 at = 0;
    juce::String vowel = u8 ("あ");
    const auto piece = [&] (juce::int64 length, const juce::String& lyric, int pitch)
    {
        if (length <= 0)
            return;
        line ("[#" + juce::String (number++).paddedLeft ('0', 4) + "]");
        line ("Length=" + juce::String (length));
        line ("Lyric=" + lyric);
        line ("NoteNum=" + juce::String (pitch));
        line ("PreUtterance=");
        if (tempo != s.tempos.end() && tick (tempo->beat) < at + length) // 음 안에서 바뀌는 빠르기는 그 음에 적는 수밖에 없다
            line ("Tempo=" + juce::String ((tempo++)->bpm, 2));
        at += length;
    };
    if (! s.tracks.empty())
        for (const auto& n : s.tracks.front().notes)
        {
            const auto from = tick (n.beat);
            while (at < from) // 쉬는 동안 빠르기가 바뀌면 거기서 나눈다
            {
                const auto change = tempo != s.tempos.end() ? tick (tempo->beat) : from;
                piece (change > at && change < from ? change - at : from - at, "R", 60);
            }
            if (! holds (n.lyric))
                if (const auto all = voice::lyrics::split (word (n, "ー").toStdString()); ! all.empty())
                {
                    const auto& v = all.back().vowel;
                    vowel = v == "i" ? u8 ("い") : v == "u" || v == "U" || v == "V" ? u8 ("う") : v == "e" ? u8 ("え") : v == "o" || v == "A" || v == "O" ? u8 ("お") : v == "N" ? u8 ("ん") : u8 ("あ");
                }
            piece (tick (n.beat + n.length) - from, holds (n.lyric) ? vowel : word (n, "ー"), n.pitch);
        }
    line ("[#TRACKEND]");

    // 원래의 UTAU 는 일본어 윈도의 글자만 읽는다. 거기 없는 글자(한글)가 있으면 UTF-8 로 (OpenUtau)
    juce::MemoryBlock old;
    if (voice::writeShiftJis (text, old))
        out.write (old.getData(), old.getSize());
    else
    {
        text = text.substring (0, where) + "Charset=UTF-8\r\n" + text.substring (where);
        out.write (text.toRawUTF8(), text.getNumBytesAsUTF8());
    }
}
} // namespace

//==============================================================================
const std::vector<Format>& writable()
{
    static const std::vector<Format> all {
        { ".musicxml", "VoiSona · CeVIO · 악보 프로그램", false },
        { ".svp", "Synthesizer V", false },
        { ".vsqx", "Vocaloid", false },
        { ".ust", "UTAU · OpenUtau", true },
    };
    return all;
}

bool write (const Song& song, const juce::String& extension, const juce::String& title, juce::OutputStream& out)
{
    if (song.tracks.empty())
        return false;
    auto s = song;
    if (s.tempos.empty())
        s.tempos.push_back ({});
    if (extension == ".musicxml") writeMusicXml (s, title, out);
    else if (extension == ".svp") writeSvp (s, out);
    else if (extension == ".vsqx") writeVsqx (s, title, out);
    else if (extension == ".ust") writeUst (s, title, out);
    else return false;
    return true;
}

Song scoreOf (Session& session, te::AudioTrack* only)
{
    Song s;
    s.kind = "Pulse";
    for (const auto& p : session.tempoPoints())
        s.tempos.push_back ({ p.beat, p.bpm });
    for (const auto& m : session.barMap().segments)
        s.meters.push_back ({ m.beat, m.numerator, m.denominator });
    for (auto* t : session.tracks())
    {
        const auto sings = voicescore::voiceOf (session, *t) != nullptr;
        if (only != nullptr ? t != only : ! sings)
            continue;
        Track track;
        track.name = t->getName();
        track.sings = sings;
        track.muted = t->isMuted (false);
        for (const auto& n : voicescore::collect (*t))
        {
            const auto from = session.secondsToBeats (n.start), to = session.secondsToBeats (n.end);
            track.notes.push_back ({ from, to - from, juce::roundToInt (n.pitch), juce::jlimit (1, 127, juce::roundToInt (n.velocity * 127.0f)), juce::String::fromUTF8 (n.lyric.c_str()) });
        }
        auto& notes = track.notes;
        std::stable_sort (notes.begin(), notes.end(), [] (const Note& a, const Note& b) { return a.beat < b.beat; });
        for (size_t i = 0; i + 1 < notes.size(); ++i)
            notes[i].length = juce::jmin (notes[i].length, notes[i + 1].beat - notes[i].beat);
        notes.erase (std::remove_if (notes.begin(), notes.end(), [] (const Note& n) { return tick (n.beat + n.length) <= tick (n.beat); }), notes.end());
        if (! notes.empty())
            s.tracks.push_back (std::move (track));
    }
    return s;
}
} // namespace pd::scorefile
