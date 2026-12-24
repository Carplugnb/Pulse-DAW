#pragma once

#include <tracktion_engine/tracktion_engine.h>

namespace pd::own { class Processor; }

namespace pd
{

namespace te = tracktion;

/** 앱 안에 직접 컴파일해 넣은 오픈소스 악기/이펙트 하나.

    JUCE의 AudioProcessor로 만들어진 플러그인을 VST3로 따로 빌드하지 않고 앱 안에 넣은 것.
    Tracktion에는 "PocketDAW"라는 플러그인 형식(BuiltInFormat)으로 보이고, 프로젝트 파일에는
    보통 외부 플러그인처럼 "pocketdaw:<id>"라는 식별자로 저장된다. 나중에 Windows VST 브리지도
    같은 방식(별도 형식)으로 붙는다. */
struct BuiltInPlugin
{
    juce::String id;          // "dexed"
    juce::String name;        // "Dexed"
    juce::String description; // 브라우저에 보이는 한 줄 설명
    juce::String manufacturer;
    juce::String licence;     // "GPLv3"
    bool isInstrument = true;
    int numOutputs = 2;
    std::function<std::unique_ptr<juce::AudioProcessor>()> create;

    // 플러그인이 자기 프로그램 목록을 DAW에 내놓지 않을 때(패치 파일 브라우저 등) 대신 쓰는 연결
    std::function<juce::StringArray (juce::AudioProcessor&)> programNames;
    std::function<int (juce::AudioProcessor&)> currentProgram;
    std::function<void (juce::AudioProcessor&, int)> loadProgram;

    // 플러그인 고유의 프리셋 파일 (예: Vial .vital, Dexed .syx, OB-Xf .fxp). 확장자는 점 없이.
    juce::StringArray presetExtensions = {};
    std::function<bool (juce::AudioProcessor&, const juce::File&, juce::String& error)> loadPresetFile = {};

    // 이펙트일 때 브라우저 분류 (PluginCatalog.h의 분류와 같은 이름이면 그 아래에 함께 보인다)
    juce::String category = {};

    bool ours() const { return manufacturer == "Semanti Labs"; }
    /** 목록에 보이는 한 줄. 남이 만든 것에는 만든 이를 붙인다 (라이선스는 설정 → 정보에 하나하나 있다) */
    juce::String line() const { return ours() ? description : description + juce::String::fromUTF8 (" · ") + manufacturer; }
};

const std::vector<BuiltInPlugin>& builtInPlugins();
/** 우리가 만든 이펙트, 자주 쓰는 차례로 (목록과 메뉴의 맨 위) */
std::vector<const BuiltInPlugin*> ourEffects();
const BuiltInPlugin* findBuiltIn (const juce::String& id);

constexpr const char* builtInFormatName = "PocketDAW";
juce::String builtInIdentifier (const juce::String& id);  // "pocketdaw:dexed"
juce::PluginDescription describe (const BuiltInPlugin&);

/** 이 플러그인이 내장 플러그인이면 그 id, 아니면 빈 문자열. */
juce::String builtInIdOf (te::Plugin&);

/** PluginManager에 형식을 추가하고 내장 플러그인들을 목록에 올린다. Engine을 만든 직후 한 번. */
void registerBuiltIns (te::Engine&);

/** 플러그인 화면을 지울 때 플러그인에도 알린다 (JUCE 9부터는 호스트가 직접 알려야 한다). */
struct EditorDeleter
{
    void operator() (juce::AudioProcessorEditor* e) const
    {
        if (e != nullptr)
        {
            e->processor.editorBeingDeleted (e);
            delete e;
        }
    }
};
using EditorPtr = std::unique_ptr<juce::AudioProcessorEditor, EditorDeleter>;

//==============================================================================
/** AudioProcessor 하나를 AudioPluginInstance로 감싼다 (파라미터·버스·상태를 그대로 넘긴다). */
class WrappedProcessor : public juce::AudioPluginInstance
{
public:
    WrappedProcessor (std::unique_ptr<juce::AudioProcessor>, juce::PluginDescription, const BuiltInPlugin* info = nullptr);
    ~WrappedProcessor() override;

    juce::AudioProcessor& inner() { return *inner_; }
    const BuiltInPlugin* info() const { return info_; }
    /** 조용해서 셈을 쉬는 중인지 (시험용) */
    bool sleeping() const;

    /** 플러그인 자체 화면. 호출한 쪽이 소유하고, 지우면 플러그인에도 알려진다. 한 번에 하나만. */
    EditorPtr createInnerEditor();

    void fillInPluginDescription (juce::PluginDescription& d) const override { d = desc_; }

    const juce::String getName() const override { return desc_.name; }
    void prepareToPlay (double sampleRate, int blockSize) override;
    void releaseResources() override { inner_->releaseResources(); }
    void reset() override { quietFor_ = 0; inner_->reset(); }
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    double getTailLengthSeconds() const override { return inner_->getTailLengthSeconds(); }
    bool acceptsMidi() const override { return inner_->acceptsMidi(); }
    bool producesMidi() const override { return inner_->producesMidi(); }
    bool isMidiEffect() const override { return inner_->isMidiEffect(); }

    // 화면은 createInnerEditor()로 따로 연다 (에디터가 감싸진 쪽 프로세서를 가리키므로).
    bool hasEditor() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int i) override;
    const juce::String getProgramName (int i) override;
    void changeProgramName (int i, const juce::String& n) override { inner_->changeProgramName (i, n); }

    void getStateInformation (juce::MemoryBlock& b) override { inner_->getStateInformation (b); }
    void setStateInformation (const void* d, int n) override { inner_->setStateInformation (d, n); }
    void getCurrentProgramStateInformation (juce::MemoryBlock& b) override { inner_->getCurrentProgramStateInformation (b); }
    void setCurrentProgramStateInformation (const void* d, int n) override { inner_->setCurrentProgramStateInformation (d, n); }

protected:
    bool isBusesLayoutSupported (const BusesLayout& l) const override { return inner_->checkBusesLayoutSupported (l); }

private:
    struct Parameter;
    static BusesProperties busesOf (juce::AudioProcessor&);
    std::unique_ptr<juce::AudioProcessor> inner_;
    own::Processor* own_ = nullptr;  // 우리가 만든 것이면 그것
    double restsAfter() const;
    double restsAfter_ = 0.0;        // 남이 만든 것이 쉬기까지 (초, 0 = 쉬지 않는다)
    int quietFor_ = 0;               // 들어오고 나가는 것이 모두 조용한 지 (표본)
    double rate_ = 48000.0;
    juce::PluginDescription desc_;
    const BuiltInPlugin* info_ = nullptr;
    juce::StringArray programNames_; // info_->programNames가 있을 때 한 번 읽어 둔다

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WrappedProcessor)
};

/** 이 플러그인이 앱 안에 넣은 것이고 그 속이 Type 이면 그것 (아니면 nullptr) */
template <typename Type>
Type* innerOf (te::Plugin* plugin)
{
    if (auto* ext = dynamic_cast<te::ExternalPlugin*> (plugin))
        if (auto* wrapped = dynamic_cast<WrappedProcessor*> (ext->getAudioPluginInstance()))
            return dynamic_cast<Type*> (&wrapped->inner());
    return nullptr;
}

//==============================================================================
class BuiltInFormat : public juce::AudioPluginFormat
{
public:
    juce::String getName() const override { return builtInFormatName; }
    void findAllTypesForFile (juce::OwnedArray<juce::PluginDescription>&, const juce::String&) override;
    bool fileMightContainThisPluginType (const juce::String& id) override;
    juce::String getNameOfPluginFromIdentifier (const juce::String& id) override;
    bool pluginNeedsRescanning (const juce::PluginDescription&) override { return false; }
    bool doesPluginStillExist (const juce::PluginDescription&) override;
    bool canScanForPlugins() const override { return false; }
    bool isTrivialToScan() const override { return true; }
    juce::StringArray searchPathsForPlugins (const juce::FileSearchPath&, bool, bool) override;
    juce::FileSearchPath getDefaultLocationsToSearch() override { return {}; }
    bool requiresUnblockedMessageThreadDuringCreation (const juce::PluginDescription&) const override { return false; }

protected:
    void createPluginInstance (const juce::PluginDescription&, double sampleRate, int blockSize,
                               PluginCreationCallback) override;
};

} // namespace pd
