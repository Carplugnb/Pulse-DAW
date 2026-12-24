#pragma once

#include "Engine.h"
#include <map>

namespace pd::wave
{

/** 표를 만들어 나눠 쓴다: 한 번 만든 것은 쓰는 악기가 있는 동안 남는다. 어느 스레드에서 불러도 된다. */
class TableStore
{
public:
    static TableStore& get();
    /** 앱의 표 (recipe::all 의 id). 모르는 id 면 nullptr */
    std::shared_ptr<const Table> find (const std::string& id);
    /** 가져온 파형으로 만든다: 한 장(한 주기)이거나 2048 표본씩 이어 붙인 것. id 는 내용에서 만든다 */
    std::shared_ptr<const Table> make (const juce::String& name, const std::vector<float>& samples, int cycle);

private:
    juce::CriticalSection lock_;
    std::map<std::string, std::weak_ptr<const Table>> known_;
    std::vector<std::shared_ptr<const Table>> recent_; // 프리셋을 넘겨 볼 때 바로 다시 쓰게 몇 개는 붙들어 둔다
};

/** 가져온 웨이브테이블 (프로젝트에 함께 담는다) */
struct Imported
{
    juce::String name;
    int cycle = 2048;
    std::vector<float> samples;
};

/** 가져온 파형을 저장할 글로 (16비트 · 압축 · base64) */
juce::String packed (const std::vector<float>&);

/** 한 소리의 손잡이가 아닌 부분: 표 둘 · 모듈레이션 · 그린 LFO · 매크로 이름 */
struct Design
{
    std::array<juce::String, 2> table { "basic", "basic" };       // 앱의 표 id, 가져온 것이면 "own"
    std::array<std::shared_ptr<const Imported>, 2> own {};
    std::vector<Link> links;
    std::array<std::vector<juce::Point<float>>, 4> points;         // 그린 LFO 의 꼭짓점 (x 0…1, y -1…1). 비어 있으면 세모
    std::array<juce::String, 4> macros;
};

struct WavePreset
{
    juce::String name, category;
    std::vector<std::pair<juce::String, float>> values;
    Design design;
};

/** 공장 프리셋 (resources/sounds/wave.json, 만드는 곳은 tools/sounds/wave.py) */
const std::vector<WavePreset>& factoryPresets();
/** 이름으로 찾은 번호 (없으면 0) */
int presetNamed (const char* utf8Name);

class PulseWaveProcessor final : public own::Processor, public juce::ChangeBroadcaster
{
public:
    PulseWaveProcessor();

    void prepareToPlay (double rate, int blockSize) override;
    void reset() override { engine_.reset(); }
    double getTailLengthSeconds() const override { return get (reverbMix) > 0.001f ? 1.5 + (double) get (reverbDecay) : 2.5; }
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    //==============================================================================
    // 화면에서 고친다 (메시지 스레드)
    const Design& design() const { return design_; }
    void setTable (int osc, const juce::String& id);
    bool importTable (int osc, const juce::File&, juce::String& error);
    std::shared_ptr<const Table> table (int osc) const { return tables_[(size_t) osc]; }
    juce::String tableName (int osc) const;
    /** 같은 짝이 있으면 양만 바꾸고, 양이 0 이면 뺀다 */
    void setLink (int source, int target, float amount);
    float linkAmount (int source, int target) const;
    void clearLinksOf (int target);
    void setPoints (int lfo, std::vector<juce::Point<float>>);
    /** 그린 LFO 의 곡선 값 (화면 · 소리가 같은 것을 쓴다) */
    static float curve (const std::vector<juce::Point<float>>&, float x);
    juce::String macroName (int i) const { return design_.macros[(size_t) i]; }

    const Engine::Shown& shown() const { return engine_.shown; }
    /** 소리도 꼬리도 없어서 쉬는 중인지 (시험용) */
    bool resting() const { return engine_.resting(); }

private:
    /** 소리 스레드가 쓰는 묶음. 메시지 스레드가 새로 만들어 갈아 끼운다 */
    struct Live
    {
        std::array<std::shared_ptr<const Table>, 2> table;
        std::shared_ptr<const Table> basic;
        std::array<Link, maxLinks> links {};
        int numLinks = 0;
        std::array<std::array<float, 257>, 4> drawn {};
        std::array<bool, 4> hasDrawn {};
    };

    bool keepsOnPreset (const own::Knob&) const override { return false; }
    void presetChosen (int) override;
    void saveMore (juce::XmlElement&) override;
    void loadMore (const juce::XmlElement&) override;
    void apply (Design);
    void publish();
    void handle (const juce::MidiMessage&);

    Engine engine_;
    Patch patch_;
    Design design_;
    std::array<std::shared_ptr<const Table>, 2> tables_;
    juce::SpinLock lock_;
    std::shared_ptr<Live> next_, live_;
    bool pending_ = false;
    double rate_ = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PulseWaveProcessor)
};

} // namespace pd::wave
