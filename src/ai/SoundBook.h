#pragma once

#include "../engine/Session.h"

/** 앱에 든 모든 소리를 한 목록으로: 순정 악기 · 신스 프리셋 · 드럼 킷 · 노래하는 목소리 · 그 밖의 신스.
    화면의 소리 고르기(SoundMenu.h)와 같은 id 를 쓰고, Pulse Wave 의 프리셋("wave:이름")과 다른 신스("synth:id")가 더 있다. */
namespace pd::ai::sounds_
{

struct Sound
{
    juce::String id, name, group, about, words; // words: 찾을 때 쓰는 말 (영어 · 한국어)
    enum class Kind { instrument, drums, voice } kind = Kind::instrument;
    int lowest = 0, highest = 127;              // 편한 음역 (모르면 0 … 127)
};

/** 가져온 목소리가 바뀔 수 있어서 부를 때마다 새로 모은다 */
std::vector<Sound> all();
/** 잘 맞는 차례로. 하나도 맞지 않으면 빈 목록 */
std::vector<Sound> search (const juce::String& words, std::optional<Sound::Kind> = {});
/** id 이거나 말로 적은 것에 가장 가까운 하나 */
std::optional<Sound> pick (const juce::String& idOrWords);

bool use (Session&, te::AudioTrack&, const Sound&);
te::AudioTrack* addTrack (Session&, const Sound&, const juce::String& name);
/** 트랙이 지금 쓰는 소리. 목록에 없는 것(가져온 플러그인 등)이면 id 가 빈 글자이고 name 만 있다 */
Sound of (Session&, te::AudioTrack&);

} // namespace pd::ai::sounds_
