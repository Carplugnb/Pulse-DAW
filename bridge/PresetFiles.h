#pragma once

// 플러그인 형식이 정한 프리셋 파일 (VST2 .fxp/.fxb, VST3 .vstpreset)을 읽고 쓴다.
// 앱과 브리지 실행 파일이 같이 쓴다 (브리지 너머 플러그인은 브리지 쪽에서 읽는다).

#include <juce_audio_processors/juce_audio_processors.h>

namespace pdbridge::presetfiles
{

inline juce::String extensionOf (const juce::String& fileName)
{
    return fileName.fromLastOccurrenceOf (".", false, false).toLowerCase();
}

/** 이 플러그인이 읽을 수 있는 프리셋 파일 확장자 (점 없이). */
inline juce::StringArray extensionsFor (juce::AudioPluginInstance& p)
{
    if (p.getVST3Client() != nullptr)
        return { "vstpreset" };
    if (p.getVSTClient() != nullptr)
        return { "fxp", "fxb" };
    return {};
}

/** 파일 내용으로 상태를 바꾼다. 형식이 안 맞으면 false. */
inline bool load (juce::AudioPluginInstance& p, const juce::String& fileName, const juce::MemoryBlock& data)
{
    const auto ext = extensionOf (fileName);

    if (auto* vst3 = p.getVST3Client(); vst3 != nullptr && ext == "vstpreset")
        return vst3->setPreset (data);

    if (auto* vst = p.getVSTClient(); vst != nullptr && (ext == "fxp" || ext == "fxb"))
        return vst->loadFromFXBFile ({ static_cast<const std::byte*> (data.getData()), data.getSize() });

    return false;
}

/** 형식 고유의 프리셋 파일로 저장. 쓸 수 있는 형식이 없으면 빈 확장자. */
inline juce::String save (juce::AudioPluginInstance& p, juce::MemoryBlock& out)
{
    if (auto* vst3 = p.getVST3Client())
    {
        out = vst3->getPreset();
        return out.isEmpty() ? juce::String() : juce::String ("vstpreset");
    }

    if (auto* vst = p.getVSTClient())
        return vst->saveToFXBFile (out, false) ? juce::String ("fxp") : juce::String();

    return {};
}

} // namespace pdbridge::presetfiles
