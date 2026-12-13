// PocketDAW: OB-Xf를 내장 악기로 쓰기 위한 작은 연결 코드.
// - 처음 쓸 때 공장 패치(Patches.zip)를 OB-Xf 공장 폴더에 풀어 둔다.
// - 패치 목록을 DAW의 프로그램 목록으로 보여 주고, 고르면 그 패치를 불러온다.

#include "ObxfProcessor.h"
#include "ObxfBinaryData.h"

juce::AudioProcessor *JUCE_CALLTYPE pocketdaw_createObxf();

namespace pocketdaw_obxf
{

void installFactoryPatches()
{
    // 폴더를 정하지 못하는 기기에서도 (HOME 이 없는 등) 죽지 않게: 패치 없이 기본 소리로 연다
    try
    {
        const auto folder = Utils::getLocalFactoryFolder();
        if (folder.getChildFile("Patches").isDirectory())
            return;

        folder.createDirectory();
        juce::MemoryInputStream in(ObxfBinaryData::Patches_zip, (size_t)ObxfBinaryData::Patches_zipSize, false);
        juce::ZipFile zip(in);
        zip.uncompressTo(folder, false);
    }
    catch (const std::exception &)
    {
    }
}

void loadProgram(juce::AudioProcessor &p, int index);

std::unique_ptr<juce::AudioProcessor> create()
{
    installFactoryPatches();
    std::unique_ptr<juce::AudioProcessor> p(pocketdaw_createObxf());
    // 보이는 패치 이름과 실제 소리가 같도록 첫 공장 패치를 불러 둔다.
    loadProgram(*p, 0);
    return p;
}

static Utils &utilsOf(juce::AudioProcessor &p) { return static_cast<ObxfAudioProcessor &>(p).getUtils(); }

juce::StringArray programNames(juce::AudioProcessor &p)
{
    juce::StringArray names;
    for (const auto &node : utilsOf(p).patchesAsLinearList)
    {
        auto name = node->displayName;
        if (auto parent = node->parent.lock(); parent && parent->displayName != "root")
            name = parent->displayName + " / " + name;
        names.add(name);
    }
    return names;
}

int currentProgram(juce::AudioProcessor &p) { return static_cast<ObxfAudioProcessor &>(p).lastLoadedProgram; }

void loadProgram(juce::AudioProcessor &p, int index)
{
    auto &u = utilsOf(p);
    if (index >= 0 && index < (int)u.patchesAsLinearList.size())
    {
        u.loadPatch(u.patchesAsLinearList[(size_t)index]);
        static_cast<ObxfAudioProcessor &>(p).resetLastLoadedProgramTo(index);
    }
}

// 앱 프리셋 폴더나 파일 고르기로 가져온 OB-Xf 패치 (.fxp)
bool loadPresetFile(juce::AudioProcessor &p, const juce::File &file, juce::String &error)
{
    if (!utilsOf(p).loadPatch(file))
    {
        error = "not an OB-Xf patch";
        return false;
    }
    return true;
}

} // namespace pocketdaw_obxf
