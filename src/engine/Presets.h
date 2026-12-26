#pragma once

#include <tracktion_engine/tracktion_engine.h>
#include "AppFolders.h"
#include "../plugins/BuiltIns.h"
#include "../bridge/Bridge.h"
#include "../../bridge/PresetFiles.h"
#include "StandIns.h"

/** 플러그인 프리셋 (앱 전용 폴더 Presets/<플러그인 이름>/).

    - 저장: 어느 플러그인이든 Pulse 프리셋(.pdpreset)으로. 엔진이 프로젝트에 저장하는 플러그인 상태를 그대로 담는다.
    - 불러오기·가져오기: .pdpreset, 그리고 플러그인 고유 파일
        내장 악기: VitaRM .vital · Dexed .syx · OB-Xf .fxp
        VST2 .fxp/.fxb · VST3 .vstpreset (브리지 너머 플러그인도)
    - 가져온 파일은 프리셋 폴더에 복사해 두어 다음부터 목록에 바로 보인다. */
namespace pd::presets
{

namespace te = tracktion;

constexpr const char* pulseExtension = "pdpreset";

/** 불러온 프리셋 이름을 플러그인 상태에 적어 둔다 (프로그램을 바꾸면 지운다). 프로젝트와 같이 저장된다. */
inline const juce::Identifier loadedNameId { "pdPresetName" };

inline juce::String loadedName (te::Plugin& p) { return p.state[loadedNameId].toString(); }
inline void setLoadedName (te::Plugin& p, const juce::String& n) { p.state.setProperty (loadedNameId, n, nullptr); }

inline juce::AudioPluginInstance* instanceOf (te::Plugin& p)
{
    auto* ext = dynamic_cast<te::ExternalPlugin*> (&p);
    return ext != nullptr ? ext->getAudioPluginInstance() : nullptr;
}

/** 프리셋이 어느 플러그인 것인지 가리는 열쇠. 기기마다 바뀌는 경로 대신 형식·이름을 쓴다. */
inline juce::String keyOf (te::Plugin& p)
{
    if (auto* ext = dynamic_cast<te::ExternalPlugin*> (&p))
        return ext->desc.pluginFormatName + ":" + ext->desc.name;
    return "tracktion:" + p.getPluginType();
}

inline juce::File folderFor (te::Plugin& p) { return folders::presets (p.getName()); }

/** 이 플러그인에 불러올 수 있는 파일 확장자 (점 없이, 소문자). */
inline juce::StringArray extensionsFor (te::Plugin& p)
{
    juce::StringArray exts { pulseExtension };
    if (auto* inst = instanceOf (p))
    {
        if (auto* wrapped = dynamic_cast<WrappedProcessor*> (inst))
        {
            if (auto* info = wrapped->info(); info != nullptr && info->loadPresetFile != nullptr)
                exts.addArray (info->presetExtensions);
        }
        else if (auto* bridged = dynamic_cast<bridge::BridgedInstance*> (inst))
            exts.addArray (bridged->presetExtensions());
        else
            exts.addArray (pdbridge::presetfiles::extensionsFor (*inst));
    }
    exts.removeDuplicates (true);
    return exts;
}

/** 파일 고르기 창의 걸러보기 ("*.pdpreset;*.vital"). */
inline juce::String patternsFor (te::Plugin& p)
{
    juce::StringArray patterns;
    for (auto& e : extensionsFor (p))
        patterns.add ("*." + e);
    return patterns.joinIntoString (";");
}

inline bool canLoad (te::Plugin& p, const juce::File& f)
{
    return extensionsFor (p).contains (f.getFileExtension().trimCharactersAtStart (".").toLowerCase());
}

/** 프리셋 폴더의 파일 (하위 폴더 포함, 이름 순). 이 판에 없는 플러그인의 것(VitaRM 폴더의 .vital)은 대신하는 것(Pulse Wave) 아래에 보인다. */
inline juce::Array<juce::File> list (te::Plugin& p)
{
    juce::Array<juce::File> files, folders { folderFor (p) };
    for (const auto& name : standins::foldersFor (builtInIdOf (p)))
        folders.add (folders::presets (name));

    for (const auto& folder : folders)
        if (folder.isDirectory())
            for (auto& f : folder.findChildFiles (juce::File::findFiles, true))
                if (! f.getFileName().startsWithChar ('.') && canLoad (p, f))
                    files.add (f);

    struct ByPath { static int compareElements (const juce::File& a, const juce::File& b)
                    { return a.getFullPathName().compareNatural (b.getFullPathName()); } } order;
    files.sort (order);
    return files;
}

/** 지금 상태를 .pdpreset 내용으로. */
inline std::unique_ptr<juce::XmlElement> toXml (te::Plugin& p, const juce::String& name)
{
    p.flushPluginStateToValueTree();
    auto copy = p.state.createCopy();
    for (auto id : { te::IDs::id, te::IDs::enabled, te::IDs::windowX, te::IDs::windowY, loadedNameId })
        copy.removeProperty (id, nullptr);

    auto xml = std::make_unique<juce::XmlElement> ("PULSEPRESET");
    xml->setAttribute ("version", 1);
    xml->setAttribute ("plugin", keyOf (p));
    xml->setAttribute ("pluginName", p.getName());
    xml->setAttribute ("name", name);
    if (auto state = copy.createXml())
        xml->addChildElement (state.release());
    return xml;
}

inline bool applyXml (te::Plugin& p, const juce::XmlElement& xml, juce::String& error)
{
    if (! xml.hasTagName ("PULSEPRESET"))
    {
        error = juce::String::fromUTF8 ("Pulse 프리셋 파일이 아니에요");
        return false;
    }
    if (xml.getStringAttribute ("plugin") != keyOf (p))
    {
        // 다른 플러그인의 것이라도 이 플러그인이 대신하는 것(VitaRM → Pulse Wave)이면 옮겨서 쓴다
        if (const auto* saved = xml.getFirstChildElement())
            if (auto state = standins::converted (p.engine, juce::ValueTree::fromXml (*saved)); state.isValid() && state[te::IDs::filename].toString() == builtInIdentifier (builtInIdOf (p)))
            {
                p.restorePluginStateFromValueTree (state);
                return true;
            }
        error = juce::String::fromUTF8 ("다른 플러그인의 프리셋이에요 (") + xml.getStringAttribute ("pluginName") + ")";
        return false;
    }
    auto* state = xml.getFirstChildElement();
    if (state == nullptr)
    {
        error = juce::String::fromUTF8 ("프리셋에 내용이 없어요");
        return false;
    }
    p.restorePluginStateFromValueTree (juce::ValueTree::fromXml (*state));
    return true;
}

/** 프리셋 폴더에 .pdpreset으로 저장한다. 같은 이름이 있으면 덮어쓴다. */
inline juce::File save (te::Plugin& p, const juce::String& name, juce::String& error)
{
    const auto clean = juce::File::createLegalFileName (name.trim());
    if (clean.isEmpty())
    {
        error = juce::String::fromUTF8 ("이름을 적어 주세요");
        return {};
    }
    const auto folder = folderFor (p);
    folder.createDirectory();
    const auto file = folder.getChildFile (clean + "." + pulseExtension);
    if (! toXml (p, name.trim())->writeTo (file))
    {
        error = juce::String::fromUTF8 ("저장하지 못했어요");
        return {};
    }
    setLoadedName (p, name.trim());
    return file;
}

/** 파일 이름·내용으로 불러온다 (내용은 이미 읽어 둔 것). */
inline bool loadData (te::Plugin& p, const juce::String& fileName, const juce::MemoryBlock& data,
                      const juce::File& onDisk, juce::String& error)
{
    const auto ext = fileName.fromLastOccurrenceOf (".", false, false).toLowerCase();
    bool ok = false;

    if (ext == pulseExtension)
    {
        if (auto xml = juce::parseXML (data.toString()))
            ok = applyXml (p, *xml, error);
        else
            error = juce::String::fromUTF8 ("프리셋 파일을 읽지 못했어요");
    }
    else if (auto* inst = instanceOf (p))
    {
        if (auto* wrapped = dynamic_cast<WrappedProcessor*> (inst))
        {
            auto* info = wrapped->info();
            if (info != nullptr && info->loadPresetFile != nullptr && info->presetExtensions.contains (ext))
            {
                // 내장 악기의 로더는 파일 경로를 받으므로, 디스크에 없으면 캐시에 잠깐 쓴다
                auto file = onDisk;
                if (! file.existsAsFile())
                {
                    file = folders::cache().getChildFile ("preset-import").getChildFile (juce::File::createLegalFileName (fileName));
                    file.getParentDirectory().createDirectory();
                    file.replaceWithData (data.getData(), data.getSize());
                }
                ok = info->loadPresetFile (wrapped->inner(), file, error);
            }
        }
        else if (auto* bridged = dynamic_cast<bridge::BridgedInstance*> (inst))
            ok = bridged->presetExtensions().contains (ext) && bridged->loadPresetFile (fileName, data, error);
        else
            ok = pdbridge::presetfiles::load (*inst, fileName, data);
    }

    if (! ok && error.isEmpty())
        error = p.getName() + juce::String::fromUTF8 ("에 맞지 않는 프리셋 파일이에요");
    if (ok)
    {
        setLoadedName (p, fileName.upToLastOccurrenceOf (".", false, false));
        p.edit.markAsChanged();
    }
    return ok;
}

inline bool load (te::Plugin& p, const juce::File& file, juce::String& error)
{
    juce::MemoryBlock data;
    if (! file.loadFileAsData (data))
    {
        error = juce::String::fromUTF8 ("파일을 열지 못했어요");
        return false;
    }
    return loadData (p, file.getFileName(), data, file, error);
}

/** 바깥(파일 고르기·다른 앱)에서 받은 프리셋: 프리셋 폴더에 복사해 두고 불러온다. 복사한 파일을 돌려준다. */
inline juce::File importStream (te::Plugin& p, juce::InputStream& in, const juce::String& fileName, juce::String& error)
{
    juce::MemoryBlock data;
    in.readIntoMemoryBlock (data);
    if (data.isEmpty())
    {
        error = juce::String::fromUTF8 ("빈 파일이에요");
        return {};
    }

    const auto ext = fileName.fromLastOccurrenceOf (".", false, false).toLowerCase();
    if (! extensionsFor (p).contains (ext))
    {
        error = p.getName() + juce::String::fromUTF8 ("에서 읽을 수 없는 파일이에요 (") + patternsFor (p).replace ("*", "") + ")";
        return {};
    }

    const auto folder = folderFor (p);
    folder.createDirectory();
    auto dest = folder.getChildFile (juce::File::createLegalFileName (fileName));
    if (dest.existsAsFile())
    {
        juce::MemoryBlock existing;
        if (! (dest.loadFileAsData (existing) && existing == data))
            dest = dest.getNonexistentSibling (true);
    }

    if (! loadData (p, fileName, data, {}, error))
        return {};

    if (! dest.existsAsFile() && ! dest.replaceWithData (data.getData(), data.getSize()))
    {
        error = juce::String::fromUTF8 ("불러왔지만 프리셋 폴더에 남기지 못했어요");
        return {};
    }
    return dest;
}

/** 프리셋 묶음 zip을 풀어 넣는다: 이 플러그인이 읽는 파일만 프리셋 폴더/<묶음 이름>/ 아래로 (폴더 구조 유지).
    넣은 파일 수. (인터넷에서 받은 무료 프리셋 팩을 한 번에 넣을 때) */
struct PackTarget
{
    explicit PackTarget (te::Plugin& p) : name (p.getName()), patterns (patternsFor (p)), extensions (extensionsFor (p)), folder (folderFor (p)) {}
    juce::String name, patterns;
    juce::StringArray extensions;
    juce::File folder;
};

/** 넣을 곳(플러그인)을 미리 적어 두고 하는 것: 뒤에서 오래 받는 동안 플러그인을 붙들고 있지 않게. */
inline int importPack (const PackTarget& target, const juce::File& zipFile, juce::String& error,
                       std::function<bool (const juce::String& entryName)> skip = {}, const juce::String& packName = {})
{
    juce::ZipFile zip (zipFile);
    const auto& exts = target.extensions;
    const auto pack = target.folder.getChildFile (juce::File::createLegalFileName (packName.isNotEmpty() ? packName : zipFile.getFileNameWithoutExtension()));
    int n = 0;
    for (int i = 0; i < zip.getNumEntries(); ++i)
    {
        auto* e = zip.getEntry (i);
        if (e == nullptr || e->isSymbolicLink || e->filename.endsWithChar ('/') || e->filename.contains ("__MACOSX")
            || e->filename.contains ("..") || juce::File::isAbsolutePath (e->filename))
            continue;
        const auto ext = e->filename.fromLastOccurrenceOf (".", false, false).toLowerCase();
        if (! exts.contains (ext) || (skip != nullptr && skip (e->filename)))
            continue;
        const auto dest = pack.getChildFile (e->filename);
        dest.getParentDirectory().createDirectory();
        std::unique_ptr<juce::InputStream> in (zip.createStreamForEntry (i));
        juce::FileOutputStream out (dest);
        if (in != nullptr && out.openedOk())
        {
            out.setPosition (0);
            out.truncate();
            out.writeFromInputStream (*in, -1);
            ++n;
        }
    }
    if (n == 0)
        error = target.name + juce::String::fromUTF8 ("에서 읽을 수 있는 프리셋이 zip 안에 없어요 (") + target.patterns.replace ("*", "") + ")";
    return n;
}

inline int importPack (te::Plugin& p, const juce::File& zipFile, juce::String& error,
                       std::function<bool (const juce::String& entryName)> skip = {}, const juce::String& packName = {})
{
    return importPack (PackTarget (p), zipFile, error, std::move (skip), packName);
}

/** 내보내기: 지금 상태를 파일 하나로. 기본은 .pdpreset, preferNative면 플러그인 형식 고유 파일(가능할 때). */
inline juce::String write (te::Plugin& p, juce::MemoryBlock& out, bool preferNative)
{
    if (preferNative)
        if (auto* inst = instanceOf (p))
        {
            juce::String ext;
            if (auto* bridged = dynamic_cast<bridge::BridgedInstance*> (inst))
                ext = bridged->savePresetFile (out);
            else if (dynamic_cast<WrappedProcessor*> (inst) == nullptr)
                ext = pdbridge::presetfiles::save (*inst, out);
            if (ext.isNotEmpty())
                return ext;
        }

    const auto name = loadedName (p).isNotEmpty() ? loadedName (p) : p.getName();
    out.reset();
    juce::MemoryOutputStream mo (out, false);
    toXml (p, name)->writeTo (mo);
    return pulseExtension;
}

} // namespace pd::presets
