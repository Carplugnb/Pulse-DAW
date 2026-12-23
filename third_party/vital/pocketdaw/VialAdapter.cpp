// PocketDAW: Vial(Vital 소스로 만든 웨이브테이블 신스)을 내장 악기로 쓰기 위한 작은 연결 코드.
//
// Vital의 무료 공장 프리셋은 따로 된 라이선스라 다시 배포할 수 없다. 그래서
// - PocketDAW가 직접 만든 기본 프리셋 몇 개(아래 recipes)를 코드로 만들어 쓰고,
// - 사용자가 Vial 데이터 폴더(Presets)에 넣은 .vital 파일도 목록에 함께 보여 준다.

#include "synth_plugin.h"
#include "sound_engine.h"
#include "load_save.h"
#include "synth_gui_interface.h"
#include "wavetable_creator.h"
#include "wave_frame.h"

juce::AudioProcessor* JUCE_CALLTYPE pocketdaw_createVital();

namespace pocketdaw_vial
{
namespace
{
    // Vital의 엔벨로프 시간은 초의 네제곱근으로 저장된다(kQuartic).
    float secs (double s) { return (float) std::pow (s, 0.25); }

    // 기본 도형 웨이브테이블(사인·포화 사인·삼각·사각·펄스·톱니)에서 도형 하나를 고르는 프레임 값
    float shapeFrame (vital::PredefinedWaveFrames::Shape shape)
    {
        return (float) ((vital::kNumOscillatorWaveFrames * (int) shape) / vital::PredefinedWaveFrames::kNumShapes);
    }

    struct Modulation { const char* source; const char* destination; float amount; };

    struct Recipe
    {
        const char* folder;
        const char* name;
        bool basicShapes; // osc 1·2에 기본 도형 웨이브테이블을 쓸지 (아니면 기본 톱니)
        std::vector<std::pair<const char*, float>> settings;
        std::vector<Modulation> modulations;
    };

    const std::vector<Recipe>& recipes()
    {
        using S = vital::PredefinedWaveFrames;
        static const std::vector<Recipe> list {
            { "Pulse", "Init", false, {}, {} },

            { "Pulse", "Supersaw Lead", false,
              { { "osc_1_unison_voices", 7.0f }, { "osc_1_unison_detune", 3.2f }, { "osc_1_level", 0.6f },
                { "filter_1_on", 1.0f }, { "filter_1_osc1_input", 1.0f }, { "filter_1_cutoff", 104.0f }, { "filter_1_resonance", 0.25f },
                { "env_1_attack", secs (0.005) }, { "env_1_release", secs (0.25) },
                { "delay_on", 1.0f }, { "delay_dry_wet", 0.15f }, { "reverb_on", 1.0f }, { "reverb_dry_wet", 0.15f } },
              {} },

            { "Pulse", "Sub Bass", true,
              { { "osc_1_wave_frame", shapeFrame (S::kSin) }, { "osc_1_level", 0.8f },
                { "osc_2_on", 1.0f }, { "osc_2_wave_frame", shapeFrame (S::kSaw) }, { "osc_2_level", 0.25f },
                { "filter_1_on", 1.0f }, { "filter_1_osc1_input", 1.0f }, { "filter_1_osc2_input", 1.0f },
                { "filter_1_cutoff", 64.0f }, { "filter_1_resonance", 0.15f },
                { "polyphony", 1.0f }, { "legato", 1.0f },
                { "env_1_attack", secs (0.002) }, { "env_1_release", secs (0.08) } },
              {} },

            { "Pulse", "Warm Pad", false,
              { { "osc_1_unison_voices", 5.0f }, { "osc_1_unison_detune", 2.0f }, { "osc_1_level", 0.55f },
                { "filter_1_on", 1.0f }, { "filter_1_osc1_input", 1.0f }, { "filter_1_cutoff", 78.0f }, { "filter_1_resonance", 0.2f },
                { "env_1_attack", secs (0.6) }, { "env_1_release", secs (1.6) },
                { "chorus_on", 1.0f }, { "chorus_dry_wet", 0.4f },
                { "reverb_on", 1.0f }, { "reverb_dry_wet", 0.35f }, { "reverb_size", 0.8f } },
              { { "lfo_1", "filter_1_cutoff", 0.08f } } },

            { "Pulse", "Pluck", false,
              { { "osc_1_unison_voices", 3.0f }, { "osc_1_unison_detune", 1.5f },
                { "filter_1_on", 1.0f }, { "filter_1_osc1_input", 1.0f }, { "filter_1_cutoff", 52.0f }, { "filter_1_resonance", 0.3f },
                { "env_1_attack", secs (0.001) }, { "env_1_decay", secs (0.45) }, { "env_1_sustain", 0.0f }, { "env_1_release", secs (0.3) },
                { "env_2_attack", secs (0.001) }, { "env_2_decay", secs (0.22) }, { "env_2_sustain", 0.0f }, { "env_2_release", secs (0.2) },
                { "delay_on", 1.0f }, { "delay_dry_wet", 0.2f }, { "reverb_on", 1.0f }, { "reverb_dry_wet", 0.2f } },
              { { "env_2", "filter_1_cutoff", 0.45f } } },

            { "Pulse", "Square Keys", true,
              { { "osc_1_wave_frame", shapeFrame (S::kSquare) }, { "osc_1_level", 0.55f },
                { "filter_1_on", 1.0f }, { "filter_1_osc1_input", 1.0f }, { "filter_1_cutoff", 92.0f }, { "filter_1_resonance", 0.1f },
                { "env_1_attack", secs (0.003) }, { "env_1_decay", secs (0.9) }, { "env_1_sustain", 0.35f }, { "env_1_release", secs (0.35) },
                { "reverb_on", 1.0f }, { "reverb_dry_wet", 0.18f } },
              {} },
        };
        return list;
    }

    // Vial 데이터 폴더의 Presets 폴더들에 있는 .vital 파일 (이름 순)
    juce::Array<juce::File> userPresets()
    {
        juce::Array<juce::File> files;
        std::vector<juce::File> folders = LoadSave::getPresetDirectories();
        folders.push_back (LoadSave::getUserPresetDirectory());

        for (const auto& folder : folders)
            if (folder.isDirectory())
                for (const auto& f : folder.findChildFiles (juce::File::findFiles, true, "*.vital"))
                    files.addIfNotAlreadyThere (f);

        struct ByPath { static int compareElements (const juce::File& a, const juce::File& b)
                        { return a.getFullPathName().compareNatural (b.getFullPathName()); } } order;
        files.sort (order);
        return files;
    }

    juce::String labelFor (const juce::File& f)
    {
        return f.getParentDirectory().getFileName() + " / " + f.getFileNameWithoutExtension();
    }

    SynthPlugin& synthOf (juce::AudioProcessor& p) { return static_cast<SynthPlugin&> (p); }

    void refreshGui (SynthPlugin& synth)
    {
        if (auto* gui = synth.getGuiInterface())
            gui->updateFullGui();
    }

    void applyRecipe (SynthPlugin& synth, const Recipe& recipe)
    {
        synth.loadInitPreset();
        synth.clearActiveFile();

        if (recipe.basicShapes)
            for (int i = 0; i < 2; ++i)
                synth.getWavetableCreator (i)->initPredefinedWaves();

        json state = LoadSave::stateToJson (&synth, synth.getCriticalSection());
        json& settings = state["settings"];

        // Pulse 프리셋은 1배로 돈다 (기본 2배). 캐논을 렌더해 비교하니 소리는 거의 같고 (12 kHz 위 잡음은 오히려 6 dB 적음)
        // 신스 연산이 40 % 넘게 줄어, 태블릿에서 VitaRM 4대를 같이 켜도 버퍼가 덜 밀린다.
        settings["oversampling"] = 0.0f;
        for (const auto& [name, value] : recipe.settings)
            settings[name] = value;

        json modulations = json::array();
        for (size_t i = 0; i < recipe.modulations.size(); ++i)
        {
            const auto& m = recipe.modulations[i];
            json entry;
            entry["source"] = m.source;
            entry["destination"] = m.destination;
            modulations.push_back (entry);
            settings["modulation_" + std::to_string (i + 1) + "_amount"] = m.amount;
        }
        settings["modulations"] = modulations;

        state["preset_name"] = recipe.name;
        state["author"] = "Pulse";
        const auto text = state.dump();
        synth.setStateInformation (text.data(), (int) text.size());
    }
}

juce::StringArray programNames (juce::AudioProcessor&)
{
    juce::StringArray names;
    for (const auto& r : recipes())
        names.add (juce::String (r.folder) + " / " + r.name);
    for (const auto& f : userPresets())
        names.add (labelFor (f));
    return names;
}

int currentProgram (juce::AudioProcessor& p)
{
    auto& synth = synthOf (p);
    const auto active = synth.getActiveFile();
    const auto presetName = synth.getPresetName();
    const auto& rs = recipes();

    if (active.existsAsFile())
    {
        const auto files = userPresets();
        const int i = files.indexOf (active);
        if (i >= 0)
            return (int) rs.size() + i;
    }

    for (size_t i = 0; i < rs.size(); ++i)
        if (presetName == rs[i].name)
            return (int) i;

    return presetName.isEmpty() ? 0 : -1;
}

void loadProgram (juce::AudioProcessor& p, int index)
{
    auto& synth = synthOf (p);
    const auto& rs = recipes();

    if (index >= 0 && index < (int) rs.size())
    {
        applyRecipe (synth, rs[(size_t) index]);
    }
    else
    {
        const auto files = userPresets();
        const int i = index - (int) rs.size();
        if (i < 0 || i >= files.size())
            return;

        std::string error;
        synth.loadFromFile (files[i], error);
    }

    refreshGui (synth);
}

// 앱 프리셋 폴더(Presets/Vial)나 파일 고르기로 가져온 .vital 파일
bool loadPresetFile (juce::AudioProcessor& p, const juce::File& file, juce::String& error)
{
    auto& synth = synthOf (p);
    std::string message;
    if (! synth.loadFromFile (file, message))
    {
        error = message.empty() ? juce::String ("not a Vial preset") : juce::String (message);
        return false;
    }
    refreshGui (synth);
    return true;
}

// 시험에서 본다 (src/tests/SynthVoicesTest.h)
int readyVoices (juce::AudioProcessor& p) { return synthOf (p).getEngine()->getNumReadyVoices(); }
int playingVoices (juce::AudioProcessor& p) { return synthOf (p).getEngine()->getNumActiveVoices(); }

std::unique_ptr<juce::AudioProcessor> create()
{
    std::unique_ptr<juce::AudioProcessor> p (pocketdaw_createVital());
    return p;
}

} // namespace pocketdaw_vial
