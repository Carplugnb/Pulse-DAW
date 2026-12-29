#pragma once

#include "../engine/BarMap.h"
#include <juce_core/juce_core.h>
#include <optional>
#include <vector>

/** AI 가 곡을 읽고 쓰는 글: 자리("마디:박"), 음 이름, 음 목록 · 이어 쓰기 · 칸.
    엔진을 모르는 순수한 함수들이다. 틀린 곳은 AI 가 스스로 고칠 수 있게 어디가 왜 틀렸는지 영어로 돌려준다. */
namespace pd::ai::text
{

/** 음 하나. 자리는 곡의 박(4분음표, 0부터), 길이도 4분음표. */
struct Note
{
    double beat = 0.0, length = 1.0;
    int pitch = 60, velocity = 100;
    juce::String lyric;
};

/** 읽은 결과. error 가 비어 있지 않으면 하나도 쓰지 않는다. end 는 적은 것이 끝나는 박 (쉼표까지). */
struct Parsed
{
    std::vector<Note> notes;
    double from = 0.0, end = 0.0;
    juce::String error;
    bool ok() const { return error.isEmpty(); }
};

/** 1.5 · 0.333 · 4: 쓸데없는 0 은 뺀다 */
juce::String number (double, int places = 3);

/** "5:3.5" = 다섯째 마디 셋째 박의 가운데. 박은 화면의 표시처럼 박자표의 한 칸이다 (6/8 이면 8분음표). */
juce::String position (const BarMap&, double beat);
/** "5" · "5:1" · "5:3.5" · "5.3.2" (화면 표기) · "start" · "end" (songEnd). 못 읽으면 nullopt. */
std::optional<double> readPosition (const BarMap&, const juce::String&, double songEnd = -1.0);
/** 자리를 못 읽었을 때 돌려줄 말 */
juce::String positionHelp (const juce::String& given);

/** 60 → "C4" (가운데 도 = C4. 화면의 건반은 같은 음을 C3 으로 적는다: 부르는 쪽의 안내에 적어 둔다) */
juce::String pitchName (int pitch, bool flats = false);
/** 드럼 자리의 이름 ("kick" …). 없으면 빈 글자 */
juce::String drumName (int pitch);
/** "C4" · "f#3" · "Bb2" · "60" · "kick" */
std::optional<int> readPitch (const juce::String&);
/** 쓸 수 있는 드럼 이름을 늘어놓은 것 (안내에 넣는다) */
juce::String drumNames();

/** 한 줄에 하나: `자리 음[+음…] 길이 [세기] ["가사"]` */
Parsed readEvents (const BarMap&, const juce::String&);
/** 이어 쓰기: `C4/1 E4/0.5 r/0.5 C4+E4+G4/2@90 |`. 길이와 세기는 앞의 것을 이어받는다. `|` 는 마디 선이어야 한다. */
Parsed readPhrase (const BarMap&, double from, const juce::String&);
/** 칸: 줄마다 `kick: x...x...x...x...`. 한 칸은 step 박. X 세게 · x 보통 · o 약하게 · , 아주 약하게 · 1–9 세기 · - 이어지기 · . 쉼 */
Parsed readGrid (const BarMap&, double from, double step, const juce::String&);

juce::String writeEvents (const BarMap&, const std::vector<Note>&, bool drums, bool flats);
/** 드럼을 칸으로. 16분음 칸에 딱 맞지 않는 음이 있으면 빈 글자 (그때는 writeEvents 로). 같은 마디는 묶는다. */
juce::String writeGrid (const BarMap&, const std::vector<Note>&, double from, double to);

/** 가사를 음절로 나눠 음마다 하나씩 붙일 때, 같은 자리에 겹친 음(화음)은 맨 위 음에만 */
std::vector<size_t> singableOrder (const std::vector<Note>&);

} // namespace pd::ai::text
