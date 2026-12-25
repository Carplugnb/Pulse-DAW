#include "Guide.h"
#include "AppSettings.h"
#include "MainComponent.h"
#include "PluginImport.h"
#include "../Edition.h"
#include "SessionPlayerSheet.h"
#include "../plugins/BuiltIns.h"
#include "../engine/VoiceScore.h"

namespace pd
{

namespace guide
{
namespace
{
/** 걸음 사이에 기억해 둘 것 (시작할 때의 값과 견줘 했는지 안다) */
struct Memory
{
    int style = 0, count = 0, clips = 0;
    float volume = 0.0f;
    juce::String kit;
    te::EditItemID track;
};
Memory memory;

juce::Rectangle<int> rectOf (MainComponent& m, juce::Component* c)
{
    if (c == nullptr)
        return {};
    for (auto* p = c; p != &m; p = p->getParentComponent())
        if (p == nullptr || ! p->isVisible())
            return {};
    return m.getLocalArea (c, c->getLocalBounds()).getIntersection (m.getLocalBounds());
}

Session& sessionOf (MainComponent& m) { return m.arrange().session(); }

juce::Rectangle<int> playButton (MainComponent& m)
{
    const auto thumb = rectOf (m, &m.thumbBar().playButton());
    return thumb.isEmpty() ? rectOf (m, &m.controlBar().playButton()) : thumb;
}
juce::Rectangle<int> recordButton (MainComponent& m)
{
    const auto thumb = rectOf (m, &m.thumbBar().recordButton());
    return thumb.isEmpty() ? rectOf (m, &m.controlBar().recordButton()) : thumb;
}

te::AudioTrack* trackNamed (MainComponent& m, const juce::String& name)
{
    for (auto* t : sessionOf (m).tracks())
        if (t->getName() == name)
            return t;
    return nullptr;
}
te::AudioTrack* drumTrack (MainComponent& m)
{
    for (auto* t : sessionOf (m).tracks())
        if (sessionOf (m).drumKit (*t).isNotEmpty())
            return t;
    return nullptr;
}
te::MidiClip* firstMidi (te::AudioTrack* t)
{
    if (t != nullptr)
        for (auto* c : t->getClips())
            if (auto* midi = dynamic_cast<te::MidiClip*> (c))
                return midi;
    return nullptr;
}
int notesAt (MainComponent& m, std::initializer_list<int> pitches)
{
    int n = 0;
    if (auto* c = firstMidi (drumTrack (m)))
        for (auto* note : c->getSequence().getNotes())
            n += std::find (pitches.begin(), pitches.end(), note->getNoteNumber()) != pitches.end() ? 1 : 0;
    return n;
}
void addNotes (MainComponent& m, int pitch, std::initializer_list<double> beats, int velocity)
{
    auto& s = sessionOf (m);
    if (auto* c = firstMidi (drumTrack (m)))
        s.batch ("Guide", [&]
        {
            for (int bar = 0; bar < 4; ++bar)
                for (auto b : beats)
                    c->getSequence().addNote (pitch, te::BeatPosition::fromBeats (bar * 4 + b), te::BeatDuration::fromBeats (0.25), velocity, 0, &s.undoManager());
        });
    m.editorPanel().repaint();
}
int audioClips (MainComponent& m)
{
    int n = 0;
    for (auto* t : sessionOf (m).tracks())
        for (auto* c : t->getClips())
            n += dynamic_cast<te::WaveAudioClip*> (c) != nullptr ? 1 : 0;
    return n;
}
/** 스텝 화면에서 그 음의 첫 마디 줄 */
juce::Rectangle<int> stepRow (MainComponent& m, int pitch)
{
    auto& grid = m.editorPanel().stepGrid();
    const auto row = pitch - grid.basePitch();
    if (rectOf (m, &grid).isEmpty() || row < 0 || row >= grid.visibleRows())
        return {};
    juce::Rectangle<float> r; // 지금 보이는 쪽에서 첫 마디의 칸들
    for (int step = 0; step < 16; ++step)
        r = r.getUnion (grid.cellBounds (row, step));
    return m.getLocalArea (&grid, r.getSmallestIntegerContainer()).getIntersection (rectOf (m, &grid));
}
void showRow (MainComponent& m, int pitch)
{
    auto& grid = m.editorPanel().stepGrid();
    if (pitch < grid.basePitch() || pitch >= grid.basePitch() + grid.visibleRows())
        grid.setBasePitch (juce::jmax (36, pitch - grid.visibleRows() / 2));
}
PluginImportPage* importPage (MainComponent& m)
{
    auto* sheet = dynamic_cast<ui::Sheet*> (m.overlay());
    return sheet != nullptr ? dynamic_cast<PluginImportPage*> (sheet->content()) : nullptr;
}
SessionPlayerPage* playerPage (MainComponent& m)
{
    auto* sheet = dynamic_cast<ui::Sheet*> (m.overlay());
    return sheet != nullptr ? dynamic_cast<SessionPlayerPage*> (sheet->content()) : nullptr;
}
/** Splice 칸 안의 한 자리. 아직 계정을 잇지 않아 안 보이면 칸 전체 */
juce::Rectangle<int> inSplice (MainComponent& m, juce::Component& c)
{
    const auto r = rectOf (m, &c);
    return r.isEmpty() ? rectOf (m, &m.browser().splicePane()) : r;
}
void work (MainComponent& m) // 작업 화면이 보이게
{
    m.showOverlay (nullptr);
    if (m.homeShown())
        m.closeHome();
}
void playNow (MainComponent& m)
{
    if (! sessionOf (m).isPlaying())
        sessionOf (m).togglePlay();
}
void stopNow (MainComponent& m)
{
    if (sessionOf (m).isPlaying())
        sessionOf (m).togglePlay();
}

/** 멜로디 예시 (C G Am F 위) */
void writeMelody (MainComponent& m)
{
    auto& s = sessionOf (m);
    auto* t = trackNamed (m, "Melody");
    if (t == nullptr || ! t->getClips().isEmpty())
        return;
    if (auto* c = s.createClip (*t, 0.0, 32.0))
    {
        static const int line[] = { 76, 74, 72, 74,  71, 74, 79, 74,  72, 71, 69, 72,  69, 72, 77, 76 };
        s.batch ("Guide", [&]
        {
            for (int half = 0; half < 2; ++half)
                for (int i = 0; i < 16; ++i)
                    c->getSequence().addNote (line[i], te::BeatPosition::fromBeats (half * 16 + i), te::BeatDuration::fromBeats (i % 4 == 3 ? 0.9 : 0.75), i % 4 == 0 ? 104 : 88, 0, &s.undoManager());
        });
    }
}

const Step listen { "들어 보세요", "재생 단추를 누르세요. 다시 누르면 멈춰요.",
                    [] (MainComponent& m) { work (m); }, playButton, [] (MainComponent& m) { return sessionOf (m).isPlaying(); }, playNow };

const Step exportSong { "파일로 만들어요", "WAV · FLAC · OGG 파일이나 트랙별 파일로 내보내서 어디로든 보낼 수 있어요. 곡은 저절로 저장되니 나중에 여기를 눌러 언제든 다시 내보내면 돼요.",
                        [] (MainComponent& m)
                        {
                            work (m);
                            if (rectOf (m, &m.controlBar().projectsButton()).isEmpty())
                                m.showPanel (MainComponent::Panel::none); // 폰에서 플러그인이 화면을 다 쓰고 있었으면
                        }, [] (MainComponent& m) { return rectOf (m, &m.controlBar().projectsButton()); }, {},
                        [] (MainComponent& m) { m.showExport(); }, "지금 내보내기" };

std::vector<Lesson> make()
{
    std::vector<Lesson> list;

    // ---- 첫 곡 ----
    list.push_back ({ "song", "첫 곡 만들기", "반주를 틀고, 드러머를 바꾸고, 멜로디를 얹어요 · 5분", icons::Kind::play,
        [] (MainComponent& m)
        {
            auto& s = sessionOf (m);
            stopNow (m);
            s.newProject (Session::ProjectTemplate::band);
            work (m);
            s.setBpm (100.0);
            s.undoManager().clearUndoHistory();
            m.showPanel (MainComponent::Panel::none);
        },
        { { "들어 보세요", "드러머 · 베이스 · 건반이 코드 네 개를 따라 연주할 준비를 마쳤어요. 재생 단추를 눌러 보세요.",
            {}, playButton, [] (MainComponent& m) { return sessionOf (m).isPlaying(); }, playNow },
          { "드러머를 바꿔 보세요", "스타일을 누르면 드러머가 그 자리에서 다시 연주하고, 어울리는 드럼 킷으로 바뀌어요. House 를 눌러 보세요.",
            [] (MainComponent& m)
            {
                if (auto* c = firstMidi (drumTrack (m)))
                {
                    if (const auto p = sessionOf (m).playerSettings (*c))
                        memory.style = p->style;
                    m.showSessionPlayer (*c);
                }
            },
            [] (MainComponent& m) { auto* p = playerPage (m); return p != nullptr ? rectOf (m, &p->styleControl()) : juce::Rectangle<int>(); },
            [] (MainComponent& m)
            {
                auto* c = firstMidi (drumTrack (m));
                const auto p = c != nullptr ? sessionOf (m).playerSettings (*c) : std::nullopt;
                return p && p->style != memory.style;
            },
            [] (MainComponent& m)
            {
                if (auto* p = playerPage (m))
                    p->styleControl().setSelected (4, juce::sendNotification);
            } },
          { "멜로디를 쳐 보세요", "새 트랙에 신스를 넣어 뒀어요. 지금 곡은 다장조라 흰 건반만 눌러도 어울려요. 아무 음이나 여덟 번쯤 쳐 보세요.",
            [] (MainComponent& m)
            {
                auto& s = sessionOf (m);
                work (m);
                auto* t = trackNamed (m, "Melody");
                if (t == nullptr)
                    t = s.addSoundTrack ("pluck", "Melody");
                if (t != nullptr)
                    s.select (t, nullptr);
                m.showPanel (MainComponent::Panel::keyboard);
                m.keyboardPanel().setSurface (KeyboardPanel::Surface::keys);
                s.clearFlashback();
            },
            [] (MainComponent& m) { return rectOf (m, &m.keyboardPanel()); },
            [] (MainComponent& m)
            {
                auto* t = trackNamed (m, "Melody");
                return sessionOf (m).flashbackNoteCount() >= 8 || (t != nullptr && ! t->getClips().isEmpty());
            },
            writeMelody, "예시 멜로디 넣기" },
          { "방금 친 걸 담아요", "녹음을 안 눌렀어도 괜찮아요. 방금 친 것을 앱이 기억하고 있어서, 이 단추를 누르면 리전이 돼요.",
            {}, [] (MainComponent& m) { return rectOf (m, &m.keyboardPanel().captureButton()); },
            [] (MainComponent& m) { auto* t = trackNamed (m, "Melody"); return t != nullptr && ! t->getClips().isEmpty(); },
            [] (MainComponent& m)
            {
                m.perform (Action::captureFlashback);
                writeMelody (m); // 담을 것이 없었으면 예시로
            } },
          { "크기를 맞춰요", "믹서예요. 첫 줄 드럼의 페이더를 끌어, 멜로디가 잘 들릴 만큼 줄여 보세요.",
            [] (MainComponent& m)
            {
                m.showPanel (MainComponent::Panel::mixer);
                if (auto* t = drumTrack (m))
                    memory.volume = sessionOf (m).volumeDb (*t);
            },
            [] (MainComponent& m) { return m.mixer().numStrips() > 0 ? rectOf (m, &m.mixer().strip (0)->fader()) : juce::Rectangle<int>(); },
            [] (MainComponent& m) { auto* t = drumTrack (m); return t != nullptr && std::abs (sessionOf (m).volumeDb (*t) - memory.volume) > 0.5f; },
            [] (MainComponent& m) { if (auto* t = drumTrack (m)) sessionOf (m).setVolumeDb (*t, memory.volume - 3.0f, true); } },
          exportSong } });

    // ---- 비트 ----
    list.push_back ({ "beat", "비트 찍기", "칸을 눌러 드럼을 찍고 킷을 바꿔요 · 3분", icons::Kind::liveLoops,
        [] (MainComponent& m)
        {
            auto& s = sessionOf (m);
            stopNow (m);
            s.newProject (Session::ProjectTemplate::beat);
            work (m);
            s.setBpm (100.0);
            s.setLoopRange (0.0, 16.0);
            s.setLoopEnabled (true);
            if (auto* t = drumTrack (m))
                s.select (t, firstMidi (t));
            m.showPanel (MainComponent::Panel::editor);
            m.editorPanel().setStepMode (true);
        },
        { { "킥을 놓아요", "칸 하나가 16분음 하나예요. 맨 아래 '킥' 줄에서 1 · 5 · 9 · 13번째 칸을 누르면 쿵 · 쿵 · 쿵 · 쿵이 돼요.",
            [] (MainComponent& m) { showRow (m, 36); }, [] (MainComponent& m) { return stepRow (m, 36); },
            [] (MainComponent& m) { return notesAt (m, { 36 }) >= 4; }, [] (MainComponent& m) { addNotes (m, 36, { 0.0, 1.0, 2.0, 3.0 }, 112); }, "대신 해 줘",
            "칸 하나가 16분음 하나예요. 맨 아래 '킥' 줄에서 1 · 5번째 칸을 누르고, 오른쪽 > 로 넘겨 또 1 · 5번째 칸을 누르면 쿵 · 쿵 · 쿵 · 쿵이 돼요." },
          { "스네어를 놓아요", "'스네어' 줄의 5번째와 13번째 칸을 누르세요. 둘째와 넷째 박에 짝 하고 들어가요.",
            [] (MainComponent& m) { showRow (m, 38); }, [] (MainComponent& m) { return stepRow (m, 38); },
            [] (MainComponent& m) { return notesAt (m, { 38, 39, 40 }) >= 2; }, [] (MainComponent& m) { addNotes (m, 38, { 1.0, 3.0 }, 112); }, "대신 해 줘",
            "'스네어' 줄의 5번째 칸을 누르고, 쪽을 넘겨 또 5번째 칸을 누르세요. 둘째와 넷째 박에 짝 하고 들어가요." },
          { "하이햇은 그어 보세요", "'하이햇' 줄은 하나씩 누르지 말고 왼쪽에서 오른쪽으로 죽 그으면 한 번에 채워져요.",
            [] (MainComponent& m) { showRow (m, 42); }, [] (MainComponent& m) { return stepRow (m, 42); },
            [] (MainComponent& m) { return notesAt (m, { 42 }) >= 6; }, [] (MainComponent& m) { addNotes (m, 42, { 0.0, 0.5, 1.0, 1.5, 2.0, 2.5, 3.0, 3.5 }, 88); } },
          { "들어 보세요", "재생을 누르세요. 재생하면서 칸을 더 눌러도 바로 들려요. 켠 칸을 두 번 누르면 세기가 바뀌어요.",
            {}, playButton, [] (MainComponent& m) { return sessionOf (m).isPlaying(); }, playNow },
          { "킷을 바꿔 보세요", "이름 옆의 화살표로 킷을 넘겨요. 스튜디오 · 빈티지 · 재즈는 진짜 드럼이고, 808 · 트랩 · 하우스 · 로파이는 전자 드럼이에요.",
            [] (MainComponent& m)
            {
                if (auto* t = drumTrack (m))
                {
                    memory.kit = sessionOf (m).drumKit (*t);
                    m.showPanel (MainComponent::Panel::plugins);
                    if (auto* inst = sessionOf (m).instrumentOf (*t))
                        m.pluginsArea().openDefault (t->itemID, inst->itemID);
                }
            },
            [] (MainComponent& m)
            {
                auto* d = m.pluginsArea().detail();
                return d != nullptr ? rectOf (m, &d->programButton()).expanded (36, 0) : juce::Rectangle<int>();
            },
            [] (MainComponent& m) { auto* t = drumTrack (m); return t != nullptr && sessionOf (m).drumKit (*t) != memory.kit; },
            [] (MainComponent& m) { if (auto* t = drumTrack (m)) sessionOf (m).setDrumKit (*t, memory.kit == "house" ? "trap" : "house"); } },
          exportSong } });

    // ---- 목소리 ----
    list.push_back ({ "voice", "목소리 녹음", "이어폰만 있으면 돼요 · 3분", icons::Kind::record,
        [] (MainComponent& m)
        {
            stopNow (m);
            sessionOf (m).newProject (Session::ProjectTemplate::recording);
            work (m);
            m.showPanel (MainComponent::Panel::none);
        },
        { { "녹음을 시작해요", "이어폰을 끼고 빨간 녹음 단추를 누르세요. 처음에는 마이크를 써도 되는지 물어봐요. 딱 딱 딱 딱 네 번 센 다음부터 담겨요.",
            [] (MainComponent& m) { memory.clips = audioClips (m); }, recordButton,
            [] (MainComponent& m) { return sessionOf (m).isRecording() || sessionOf (m).isPreparingRecording() || audioClips (m) > memory.clips; },
            [] (MainComponent& m) { m.perform (Action::toggleRecord); } },
          { "노래하거나 말해 보세요", "다 했으면 녹음 단추를 다시 누르세요.",
            {}, recordButton,
            [] (MainComponent& m) { return ! sessionOf (m).isRecording() && ! sessionOf (m).isPreparingRecording(); },
            [] (MainComponent& m) { if (sessionOf (m).isRecording()) m.perform (Action::toggleRecord); }, "녹음 끝내기" },
          listen,
          { "음정을 다듬어요", "Pulse Tune 은 흔들린 음을 가까운 음으로 당겨 줘요. 단추를 누르면 이 트랙에 넣을게요. 세기는 화면의 손잡이로 바꿔요.",
            [] (MainComponent& m) { m.showPanel (MainComponent::Panel::plugins); }, [] (MainComponent& m) { return rectOf (m, &m.pluginsArea()); },
            [] (MainComponent& m)
            {
                if (auto* t = sessionOf (m).selectedTrack())
                    for (auto* p : t->pluginList)
                        if (builtInIdOf (*p) == "pulse-tune")
                            return true;
                return false;
            },
            [] (MainComponent& m)
            {
                if (auto* t = sessionOf (m).selectedTrack())
                    if (auto* info = findBuiltIn ("pulse-tune"))
                        sessionOf (m).addEffectPlugin (*t, describe (*info));
            }, "Pulse Tune 넣기" },
          exportSong } });

    // ---- 노래시키기 ----
    list.push_back ({ "sing", "가사로 노래시키기", "음에 가사를 적으면 목소리가 불러요 · 3분", icons::Kind::piano,
        [] (MainComponent& m)
        {
            auto& s = sessionOf (m);
            stopNow (m);
            s.newProject (Session::ProjectTemplate::empty);
            work (m);
            s.setBpm (96.0);
            if (auto* t = s.addBuiltInTrack ("pulse-voice", ui::u8 ("노래")))
                if (auto* c = s.createClip (*t, 0.0, 16.0))
                {
                    static const struct { double beat, length; int pitch; } tune[] = { { 0, 1, 64 }, { 1, 1, 67 }, { 2, 1, 69 }, { 3, 1, 67 }, { 4, 1, 64 }, { 5, 1, 62 }, { 6, 2, 60 },
                                                                                       { 8, 1, 62 }, { 9, 1, 64 }, { 10, 1, 67 }, { 11, 1, 64 }, { 12, 2, 62 }, { 14, 2, 60 } };
                    for (const auto& n : tune)
                        c->getSequence().addNote (n.pitch, te::BeatPosition::fromBeats (n.beat), te::BeatDuration::fromBeats (n.length), 100, 0, nullptr);
                    s.select (t, c);
                }
            s.setLoopRange (0.0, 16.0);
            s.setLoopEnabled (true);
            s.undoManager().clearUndoHistory();
            m.showPanel (MainComponent::Panel::editor);
            m.editorPanel().setStepMode (false);
        },
        { { "들어 보세요", "가락만 적어 뒀고 가사는 아직 없어요. 재생하면 '라' 로 불러요.",
            {}, playButton, [] (MainComponent& m) { return sessionOf (m).isPlaying(); }, playNow },
          { "가사를 적어요", "'가사' 를 누르고 적으면 음마다 한 글자씩 들어가요. 한글 · 가나 · 로마자를 섞어도 되고, 틀어 둔 채로 고쳐도 바로 불러요.",
            [] (MainComponent& m)
            {
                m.showPanel (MainComponent::Panel::editor);
                m.editorPanel().setToolsFolded (false); // 단추가 있는 도구 줄이 보이게
            },
            [] (MainComponent& m) { return rectOf (m, &m.editorPanel().articulationButton()); },
            [] (MainComponent& m)
            {
                auto* c = sessionOf (m).selectedClip();
                if (c == nullptr)
                    return false;
                int words = 0;
                for (auto* n : c->getSequence().getNotes())
                    words += voicescore::get (*n).isNotEmpty() ? 1 : 0;
                return words >= 4 && dynamic_cast<ui::Sheet*> (m.overlay()) == nullptr; // 다 적고 창을 닫으면
            },
            [] (MainComponent& m)
            {
                m.showOverlay (nullptr);
                if (auto* c = sessionOf (m).selectedClip())
                    sessionOf (m).batch ("Lyrics", [&]
                    {
                        const auto& all = c->getSequence().getNotes();
                        const std::vector<te::MidiNote*> notes (all.begin(), all.end());
                        voicescore::spread (notes, ui::u8 ("오늘 밤은 노래해 우리 둘이 여기"), &sessionOf (m).undoManager());
                    });
                m.editorPanel().repaint();
            } },
          { "부르는 법을 바꿔요", "목소리의 화면이에요. 위의 이름을 눌러 '트로트 꺾기' 나 '속삭임' 같은 부르는 법을 고르고, 손잡이로 꺾기 · 떨림 · 숨을 다듬어요.",
            [] (MainComponent& m)
            {
                if (auto* t = sessionOf (m).selectedTrack())
                    if (auto* inst = sessionOf (m).instrumentOf (*t))
                    {
                        memory.count = sessionOf (m).currentProgram (*inst);
                        m.showPanel (MainComponent::Panel::plugins);
                        m.pluginsArea().openEditor (t->itemID, inst->itemID, true);
                    }
            },
            [] (MainComponent& m) { auto* d = m.pluginsArea().detail(); return d != nullptr ? rectOf (m, &d->programButton()) : juce::Rectangle<int>(); },
            [] (MainComponent& m)
            {
                auto* t = sessionOf (m).selectedTrack();
                auto* inst = t != nullptr ? sessionOf (m).instrumentOf (*t) : nullptr;
                return inst != nullptr && sessionOf (m).currentProgram (*inst) != memory.count;
            },
            [] (MainComponent& m)
            {
                if (auto* t = sessionOf (m).selectedTrack())
                    if (auto* inst = sessionOf (m).instrumentOf (*t))
                        sessionOf (m).setProgram (*inst, juce::jmax (0, sessionOf (m).programNames (*inst).indexOf (ui::u8 ("트로트 꺾기"))));
                playNow (m);
            } },
          { "다른 목소리도 돼요", "앱에 든 것은 로봇 목소리예요. UTAU 형식의 목소리 묶음(.zip)을 가지고 있으면 여기서 가져와 그 목소리로 부르게 할 수 있어요. 목소리마다 만든 이의 이용 규약이 있으니 읽어 보세요.",
            {}, [] (MainComponent& m) { auto* d = m.pluginsArea().detail(); return d != nullptr && d->voiceScreen() != nullptr ? rectOf (m, &d->voiceScreen()->voiceButton()) : juce::Rectangle<int>(); } },
          exportSong } });

    // ---- Windows 플러그인 ---- (이 앱이 스스로 돌리는 판에서만)
    if (edition::windowsHere)
        list.push_back ({ "windows", "Windows 플러그인 쓰기", "Serum 같은 PC용 VST 를 파일 하나로 깔아요", icons::Kind::plus,
        [] (MainComponent& m) { work (m); },
        { { "설치 파일을 골라요", "플러그인을 산 사이트에서 Windows용 설치 파일을 받아 두고, 여기서 그 파일만 고르세요. 처음 한 번은 준비에 몇 분 걸려요.",
            [] (MainComponent& m) { m.showPluginImport(); },
            [] (MainComponent& m) { auto* p = importPage (m); return p != nullptr ? rectOf (m, &p->pickButton()) : juce::Rectangle<int>(); },
            [] (MainComponent& m) { return m.pluginInstaller().isBusy() || m.pluginInstaller().stage() == PluginInstaller::Stage::done; }, {} },
          { "설치는 앱이 해요", "기다리는 동안 이 창을 닫고 다른 걸 해도 돼요. 아래 막대에 어디까지 됐는지 보이고, 끝나면 새 트랙에 저절로 들어가요.",
            {}, [] (MainComponent& m) { auto* p = importPage (m); return rectOf (m, p); },
            [] (MainComponent& m)
            {
                return ! m.pluginInstaller().isBusy() && m.pluginInstaller().stage() == PluginInstaller::Stage::done && importPage (m) == nullptr;
            }, {} },
          { "화면이 작으면 키워요", "플러그인 화면 옆 도구예요. '크게' 로 키우고 '옮기기' 로 보고 싶은 데로 옮긴 다음, '조작' 으로 돌아와 노브를 돌려요. 두 손가락으로 벌려도 커져요.",
            [] (MainComponent& m)
            {
                m.showPanel (MainComponent::Panel::plugins);
                if (m.isMaximized())
                    m.toggleMaximized(); // 설명 카드가 놓일 자리 (플러그인 화면 위에는 그릴 수 없다)
            },
            [] (MainComponent& m) { auto* d = m.pluginsArea().detail(); return d != nullptr ? rectOf (m, d->screenTools()) : juce::Rectangle<int>(); }, {}, {} },
          { "인증은 플러그인 화면에서", "시리얼이나 로그인은 PC 에서처럼 플러그인 화면에 직접 넣어요. 인증 페이지는 기기의 브라우저로 열리고, 받은 라이선스 파일은 화면 위 '파일 넣기' 로 넣으면 돼요.", {}, {}, {}, {} } } });

    // ---- Splice ----
    list.push_back ({ "splice", "Splice 소리 넣기", "계정을 잇고, 곡에 맞는 소리를 찾아 넣어요", icons::Kind::browser,
        [] (MainComponent& m)
        {
            work (m);
            m.showSide (MainComponent::Side::browser);
            m.browser().showSplice();
        },
        { { "계정을 이어요", "단추를 누르면 브라우저가 열려요. 로그인하고 허락하면 저절로 여기로 돌아와요. 비밀번호는 Splice 만 알아요.",
            {}, [] (MainComponent& m) { return rectOf (m, &m.browser().splicePane().search().connectButton()); },
            [] (MainComponent& m) { return m.browser().splicePane().search().isConnected(); }, {} },
          { "소리를 찾아요", "악기 이름을 누르면 지금 곡의 빠르기에 맞는 것부터 나와요. 한국어로 적어 찾아도 돼요.",
            [] (MainComponent& m) { memory.count = m.browser().splicePane().numReceived(); },
            [] (MainComponent& m) { return inSplice (m, m.browser().splicePane().search().starter (0)); },
            [] (MainComponent& m) { return ! m.browser().splicePane().search().sounds().empty(); },
            [] (MainComponent& m) { m.browser().splicePane().search().starter (0).triggerClick(); } },
          { "듣고 받아요", "줄을 누르면 들리고, 오른쪽 ↓ 를 누르면 받아요. 새 소리를 받을 때는 Splice 크레딧을 하나 써요.",
            {}, [] (MainComponent& m) { return inSplice (m, m.browser().splicePane().search().list()); },
            [] (MainComponent& m) { return m.browser().splicePane().numReceived() > memory.count; }, {} },
          { "트랙에 넣어요", "받은 소리의 + 를 누르거나, 줄을 길게 눌러 트랙으로 끌어다 놓으세요. 곡의 빠르기와 조에 맞춰 들어가요.",
            [] (MainComponent& m) { memory.clips = audioClips (m); }, [] (MainComponent& m) { return inSplice (m, m.browser().splicePane().receivedList()); },
            [] (MainComponent& m) { return audioClips (m) > memory.clips; },
            [] (MainComponent& m) { m.browser().splicePane().insert (0); } } } });

    // ---- 다듬기 ----
    list.push_back ({ "finish", "다듬어서 내보내기", "지금 곡의 크기를 맞추고 마스터링까지 · 3분", icons::Kind::mixer,
        [] (MainComponent& m)
        {
            work (m);
            m.showSide (MainComponent::Side::none);
        },
        { { "크기를 맞춰요", "틀어 놓고, 묻히는 트랙은 올리고 튀는 트랙은 내려요. 빨간색까지 차지 않게요. 페이더 하나를 움직여 보세요.",
            [] (MainComponent& m)
            {
                m.showPanel (MainComponent::Panel::mixer);
                auto& s = sessionOf (m);
                memory.volume = 0.0f;
                for (auto* t : s.tracks())
                    memory.volume += s.volumeDb (*t);
            },
            [] (MainComponent& m) { return m.mixer().numStrips() > 0 ? rectOf (m, &m.mixer().strip (0)->fader()) : juce::Rectangle<int>(); },
            [] (MainComponent& m)
            {
                float sum = 0.0f;
                for (auto* t : sessionOf (m).tracks())
                    sum += sessionOf (m).volumeDb (*t);
                return std::abs (sum - memory.volume) > 0.3f;
            }, {} },
          { "마스터링은 도우미가", "마스터 줄의 '마스터링' 을 누르고 들려주기를 누르면, 앱이 곡을 듣고 밝기 · 넓이 · 크기를 맞춰요.",
            {}, [] (MainComponent& m)
            {
                auto r = rectOf (m, &m.mixer().masterStrip().masteringButton());
                return r.isEmpty() ? rectOf (m, m.overlay()) : r;
            },
            [] (MainComponent& m) { return sessionOf (m).masterChainPlugin() != nullptr; }, [] (MainComponent& m) { m.showMastering(); }, "도우미 열기" },
          exportSong } });
    return list;
}
} // namespace

const std::vector<Lesson>& lessons()
{
    static const auto list = make();
    return list;
}

const Lesson* find (const juce::String& id)
{
    for (const auto& l : lessons())
        if (id == l.id)
            return &l;
    return nullptr;
}

bool finished (const juce::String& id) { return settings::flag ("guide." + id); }
void markFinished (const juce::String& id) { settings::setFlag ("guide." + id, true); }
} // namespace guide

//==============================================================================
GuideOverlay::GuideOverlay (MainComponent& m, const guide::Lesson& l) : main_ (m), lesson_ (l)
{
    setAlwaysOnTop (true);
    setInterceptsMouseClicks (true, true);
    ui::style (doIt_, ui::Variant::secondary);
    ui::style (next_, ui::Variant::primary);
    ui::style (end_, ui::Variant::ghost);
    end_.setButtonText (ui::u8 ("그만하기"));
    doIt_.onClick = [this]
    {
        haptics::click();
        if (const auto& f = lesson_.steps[(size_t) step_].doIt)
            f (main_);
        const auto last = step_ + 1 >= (int) lesson_.steps.size();
        if (last)
            advance();
        else
            check();
    };
    next_.onClick = [this] { haptics::tick(); advance(); };
    end_.onClick = [this]
    {
        haptics::tick();
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<GuideOverlay> (this)] { if (safe != nullptr && safe->onEnd) safe->onEnd (false); });
    };
    for (auto* b : { &doIt_, &next_, &end_ })
        addAndMakeVisible (*b);
    if (lesson_.prepare)
        lesson_.prepare (main_);
    go (0);
}

void GuideOverlay::go (int step)
{
    if (step >= (int) lesson_.steps.size())
    {
        stopTimer();
        guide::markFinished (lesson_.id);
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<GuideOverlay> (this)] { if (safe != nullptr && safe->onEnd) safe->onEnd (true); });
        return;
    }
    step_ = step;
    doneSince_ = 0.0;
    const auto& s = lesson_.steps[(size_t) step];
    if (s.enter)
        s.enter (main_);
    // 이미 되어 있는 걸음은 보여 주지 않고 지나간다 (이미 틀어 놓았거나 계정이 이어져 있을 때)
    if (s.done && s.done (main_))
    {
        go (step + 1);
        return;
    }
    const auto last = step + 1 == (int) lesson_.steps.size();
    doIt_.setVisible (s.doIt != nullptr);
    doIt_.setButtonText (ui::u8 (s.doItText));
    next_.setButtonText (last ? ui::u8 ("끝내기") : ui::u8 (s.done ? "건너뛰기" : "다음"));
    ui::style (next_, s.done ? ui::Variant::ghost : ui::Variant::primary);
    end_.setVisible (! last);
    target_ = {};
    ticks_ = 0;
    startTimer (50);
    layoutCard();
    check();
    toFront (false);
}

void GuideOverlay::advance() { go (step_ + 1); }

void GuideOverlay::check()
{
    if (! juce::isPositiveAndBelow (step_, (int) lesson_.steps.size()))
        return;
    const auto& s = lesson_.steps[(size_t) step_];
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (doneSince_ > 0.0)
    {
        if (now - doneSince_ > (ui::animationsEnabled() ? 900.0 : 0.0))
            advance();
        return;
    }
    if (s.done && s.done (main_))
    {
        doneSince_ = now;
        haptics::tick();
        repaint();
        if (! ui::animationsEnabled())
            advance();
        return;
    }
    const auto target = s.where ? s.where (main_) : juce::Rectangle<int>();
    if (target != target_)
    {
        target_ = target;
        layoutCard();
        repaint();
    }
    // 시트가 뒤늦게 뜨면 그 위로
    if (auto* p = getParentComponent(); p != nullptr && p->getIndexOfChildComponent (this) != p->getNumChildComponents() - 1)
        toFront (false);
}

juce::String GuideOverlay::stepText() const
{
    const auto& s = lesson_.steps[(size_t) step_];
    return ui::u8 (s.textIfNarrow != nullptr && main_.editorPanel().stepGrid().stepsPerPage() < 16 ? s.textIfNarrow : s.text);
}

void GuideOverlay::layoutCard()
{
    using namespace theme;
    if (getWidth() < 50 || step_ < 0)
        return;
    const auto low = getHeight() < 420;
    const auto w = juce::jmin (getWidth() - space::l * 2, low ? juce::jmin (440, getWidth() / 2) : 420);
    juce::AttributedString text (stepText());
    text.setFont (font (type::body));
    juce::TextLayout layout;
    layout.createLayout (text, (float) (w - space::l * 2));
    cardTextHeight_ = juce::roundToInt (std::ceil (layout.getHeight())) + 6;
    const auto h = space::l + 18 + 26 + cardTextHeight_ + space::m + size::control + space::m;

    // 가리킨 자리를 덮지 않는 쪽: 아래 → 위 → 옆 → 그나마 덜 덮는 곳
    const auto area = getLocalBounds().reduced (space::l);
    const juce::Rectangle<int> spots[] = {
        { area.getCentreX() - w / 2, area.getBottom() - h, w, h },
        { area.getCentreX() - w / 2, area.getY(), w, h },
        { area.getRight() - w, area.getCentreY() - h / 2, w, h },
        { area.getX(), area.getCentreY() - h / 2, w, h },
        { area.getX(), area.getBottom() - h, w, h },
        { area.getRight() - w, area.getBottom() - h, w, h },
        { area.getX(), area.getY(), w, h },
        { area.getRight() - w, area.getY(), w, h },
    };
    const auto keep = target_.expanded (12);
    // 따로 그리는 플러그인 화면(OpenGL · Windows) 위에는 카드가 보이지 않는다
    juce::Rectangle<int> screen;
    if (auto* d = main_.pluginsArea().detail(); d != nullptr && d->nativeHolder() != nullptr && main_.pluginsArea().showsOpenGLEditor() && d->nativeHolder()->isShowing())
        screen = getLocalArea (d->nativeHolder(), d->nativeHolder()->getLocalBounds());
    const auto covers = [] (juce::Rectangle<int> a, juce::Rectangle<int> b)
    {
        const auto i = a.getIntersection (b);
        return i.isEmpty() ? 0 : i.getWidth() * i.getHeight();
    };
    auto best = spots[0];
    auto least = std::numeric_limits<int>::max();
    for (const auto& r : spots)
    {
        const auto over = covers (r, keep) + covers (r, screen) * 4;
        if (over < least)
        {
            least = over;
            best = r;
        }
    }
    card_ = best.constrainedWithin (getLocalBounds());

    auto r = card_.reduced (space::l, space::m);
    titleArea_ = r.removeFromTop (18 + 26 + space::xs);
    textArea_ = r.removeFromTop (cardTextHeight_);
    auto buttons = r.removeFromBottom (size::control);
    const auto width = [] (juce::TextButton& b) { return juce::jmax (72, b.getBestWidthForHeight (theme::size::control) + space::m); };
    if (end_.isVisible())
        end_.setBounds (buttons.removeFromLeft (width (end_)));
    next_.setBounds (buttons.removeFromRight (width (next_)));
    buttons.removeFromRight (space::s);
    if (doIt_.isVisible())
        doIt_.setBounds (buttons.removeFromRight (juce::jmin (buttons.getWidth(), width (doIt_))));
}

void GuideOverlay::resized()
{
    target_ = {};
    layoutCard();
}

void GuideOverlay::paint (juce::Graphics& g)
{
    if (! juce::isPositiveAndBelow (step_, (int) lesson_.steps.size()))
        return;
    const auto& s = lesson_.steps[(size_t) step_];
    const auto done = doneSince_ > 0.0;

    // 누를 자리만 밝게 남기고 살짝 어둡게
    if (! target_.isEmpty())
    {
        const auto hole = target_.toFloat().expanded (6.0f);
        juce::Path shade;
        shade.addRectangle (getLocalBounds().toFloat());
        shade.addRoundedRectangle (hole, 12.0f);
        shade.setUsingNonZeroWinding (false);
        g.setColour (juce::Colours::black.withAlpha (0.38f));
        g.fillPath (shade);
        g.setColour (done ? theme::green : theme::primary);
        g.drawRoundedRectangle (hole, 12.0f, 3.0f);
    }

    g.setColour (theme::surfaceHigh);
    g.fillRoundedRectangle (card_.toFloat(), theme::corner::card);
    g.setColour (theme::outlineVariant);
    g.drawRoundedRectangle (card_.toFloat().reduced (0.5f), theme::corner::card, 1.0f);

    auto head = titleArea_;
    g.setColour (theme::primary);
    g.setFont (theme::small (theme::type::caption, true));
    g.drawText (ui::u8 (lesson_.title) + "  " + juce::String (step_ + 1) + " / " + juce::String ((int) lesson_.steps.size()), head.removeFromTop (18), juce::Justification::centredLeft, true);
    g.setColour (theme::text);
    g.setFont (theme::font (theme::type::title, true));
    g.drawText (done ? ui::u8 ("잘했어요") : ui::u8 (s.title), head.removeFromTop (26), juce::Justification::centredLeft, true);

    juce::AttributedString text (stepText());
    text.setFont (theme::font (theme::type::body));
    text.setColour (theme::textDim);
    text.draw (g, textArea_.toFloat());
}

//==============================================================================
class GuideListPage::Row : public juce::Button
{
public:
    explicit Row (const guide::Lesson& l) : juce::Button (ui::u8 (l.title)), lesson_ (l) { setWantsKeyboardFocus (false); }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds();
        if (over || down)
        {
            g.setColour (theme::text.withAlpha (down ? 0.10f : 0.06f));
            g.fillRoundedRectangle (r.toFloat().reduced (theme::space::xs, 0.0f), theme::corner::card);
        }
        r = r.reduced (theme::space::l, 0);
        auto badge = r.removeFromLeft (40).toFloat().withSizeKeepingCentre (40.0f, 40.0f);
        const auto done = guide::finished (lesson_.id);
        g.setColour (done ? theme::primary : theme::secondaryContainer);
        g.fillEllipse (badge);
        if (done)
        {
            juce::Path tick;
            tick.startNewSubPath (badge.getX() + 12.0f, badge.getCentreY() + 0.5f);
            tick.lineTo (badge.getX() + 18.0f, badge.getBottom() - 13.0f);
            tick.lineTo (badge.getRight() - 11.0f, badge.getY() + 13.5f);
            g.setColour (theme::onPrimary);
            g.strokePath (tick, juce::PathStrokeType (2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        else
            icons::draw (g, lesson_.icon, badge.reduced (9.0f), theme::text);
        r.removeFromLeft (theme::space::m);
        auto text = r.withSizeKeepingCentre (r.getWidth(), 42);
        g.setColour (theme::text);
        g.setFont (theme::font (theme::type::body, true));
        g.drawText (ui::u8 (lesson_.title), text.removeFromTop (22), juce::Justification::centredLeft, true);
        g.setColour (theme::textDim);
        g.setFont (theme::small (theme::type::label));
        g.drawText (ui::u8 (lesson_.caption), text, juce::Justification::centredLeft, true);
    }

private:
    const guide::Lesson& lesson_;
};

GuideListPage::GuideListPage()
{
    view_.setViewedComponent (&body_, false);
    view_.setScrollBarsShown (true, false);
    view_.setScrollOnDragMode (juce::Viewport::ScrollOnDragMode::all);
    view_.setScrollBarThickness (6);
    addAndMakeVisible (view_);
    for (const auto& l : guide::lessons())
    {
        auto* row = rows_.add (new Row (l));
        row->onClick = [this, id = juce::String (l.id)]
        {
            haptics::click();
            if (onStart)
                onStart (id);
        };
        body_.addAndMakeVisible (row);
    }
}

int GuideListPage::preferredHeight (int) { return rows_.size() * 64 + theme::space::l; }

void GuideListPage::resized()
{
    view_.setBounds (getLocalBounds());
    const auto h = rows_.size() * 64;
    body_.setSize (getWidth() - (h > getHeight() ? 6 : 0), h);
    for (int i = 0; i < rows_.size(); ++i)
        rows_[i]->setBounds (0, i * 64, body_.getWidth(), 64);
}

} // namespace pd
