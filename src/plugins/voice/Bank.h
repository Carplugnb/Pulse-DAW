#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include "Analysis.h"
#include "Singer.h"
#include <map>

namespace pd::voice
{

/** 받아 온 목소리 라이브러리 (UTAU 형식의 폴더: oto.ini 와 WAV). 앱에는 하나도 들어 있지 않다: 사용자가 가진 것을 쓴다.

    음절마다 어느 파일의 어디를 쓸지는 oto.ini 가 정한다. 앞 모음에서 이어지는 녹음(연속음 "a か")이 있으면 그것을, 없으면 하나짜리("か")를 쓴다.
    쓰는 음절만 그때그때 나누고(Analysis), 나눈 것은 디스크에 남겨 다음부터는 바로 쓴다. 뒤 스레드에서 부른다 (한 번에 하나). */
class Bank final : public Voice
{
public:
    /** 폴더를 읽는다 (소리는 아직 읽지 않는다). 목소리가 없으면 nullptr 과 까닭 */
    static std::shared_ptr<Bank> open (const juce::File& folder, juce::String& error);

    struct Entry
    {
        juce::String alias;
        juce::File file;
        double offset = 0, fixed = 0, cutoff = 0, before = 0, overlap = 0; // ms, oto.ini 그대로
    };

    const juce::String& name() const { return name_; }
    const juce::String& author() const { return author_; }
    const juce::String& note() const { return note_; }  // readme · 이용 규약의 처음 부분
    const juce::File& picture() const { return picture_; }
    const juce::File& folder() const { return folder_; }
    int size() const { return (int) entries_.size(); }
    /** 이 음절에 쓸 것 (시험 · 화면). 없으면 nullptr */
    const Entry* choose (const Syllable& s, const std::string& before, float pitch) const;

    std::shared_ptr<const Sound> find (const Syllable& s, const std::string& before, float pitch) override;
    std::shared_ptr<const Sound> ending (const std::string& vowel, const std::string& coda, float pitch) override;

    /** 이 수만큼 새로 나눴다 (진행 표시) */
    std::atomic<int> analysed { 0 };

private:
    Bank() = default;
    void readOto (const juce::File& oto);
    void readPrefixMap (const juce::File& map);
    void readCharacter();
    const Entry* lookUp (const juce::String& alias, float pitch) const;
    std::shared_ptr<const Sound> sound (const Entry&);
    juce::File cacheOf (const Entry&) const;

    juce::File folder_, picture_;
    juce::String name_, author_, note_;
    std::map<juce::String, Entry> entries_;
    std::map<int, std::pair<juce::String, juce::String>> affix_; // 음높이마다 앞뒤에 붙는 말 (prefix.map)
    std::map<const Entry*, std::shared_ptr<const Sound>> ready_;
    juce::AudioFormatManager formats_;
};

/** 일본어 윈도의 글(Shift_JIS)로 적는다. 거기 없는 글자가 있으면 false */
bool writeShiftJis (const juce::String&, juce::MemoryBlock&);
/** 일본어 윈도의 글(Shift_JIS)이거나 UTF-8 인 것을 읽는다 */
juce::String readText (const void* data, size_t size);

/** 목소리 라이브러리가 모이는 폴더 아래로 묶음(.zip · .uar)을 푼다. 이름이 일본어 윈도의 글이어도 제대로. 돌려주는 것: 풀린 폴더 (못 하면 없음과 까닭) */
juce::File unpackVoice (const juce::File& archive, const juce::File& into, juce::String& error);

/** 폴더 안의 목소리들 (oto.ini 가 든 폴더의 가장 위) */
juce::Array<juce::File> findVoices (const juce::File& root);

} // namespace pd::voice
