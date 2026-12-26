#pragma once

#include <juce_core/juce_core.h>

/** 앱이 쓰는 폴더를 한 곳에서 정한다 (앱 전용 공간).

    PocketDAW/                  (userApplicationDataDirectory, 안드로이드는 앱 전용 저장소)
      Projects/                 프로젝트 (.tracktionedit 폴더들)
      Samples/                  샘플 브라우저에 가져온 소리
      Presets/<플러그인 이름>/   플러그인 프리셋 (.pdpreset, 가져온 .fxp·.vital·.syx 등)
      Plugins/Native|Windows/   가져온 플러그인
      Runtimes/                 Windows 런타임 묶음 (Wine·Box64)
      Exports/                  내보낸 파일의 기본 자리
      Recordings/               녹음 기본 자리
      Content/                  내려받은 악기 팩 (샘플 악기·사운드폰트)
      Cache/                    임시 파일 (지워도 되는 것)

    이름(PocketDAW)은 바꾸지 않는다: 덮어 설치한 사용자의 기존 프로젝트를 그대로 쓰려고. */
namespace pd::folders
{

namespace detail
{
    inline juce::File& rootOverride()
    {
        static juce::File f;
        return f;
    }
}

/** 시험용: 앱 실제 폴더 대신 쓸 곳. 빈 File을 주면 원래대로. */
inline void setRootForTesting (const juce::File& f) { detail::rootOverride() = f; }

inline juce::File root()
{
    if (detail::rootOverride() != juce::File())
        return detail::rootOverride();
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("PocketDAW");
}

inline juce::File projects()   { return root().getChildFile ("Projects"); }
inline juce::File samples()    { return root().getChildFile ("Samples"); }
inline juce::File presets()    { return root().getChildFile ("Presets"); }
inline juce::File voices()     { return root().getChildFile ("Voices"); } // 노래하는 목소리 (사용자가 가져온 UTAU 형식)
inline juce::File runtimes()   { return root().getChildFile ("Runtimes"); }
inline juce::File exports()    { return root().getChildFile ("Exports"); }
inline juce::File recordings() { return root().getChildFile ("Recordings"); }
inline juce::File content()    { return root().getChildFile ("Content"); }
inline juce::File cache()      { return root().getChildFile ("Cache"); }

/** 플러그인 하나의 프리셋 폴더. 이름은 파일 이름으로 쓸 수 있게 다듬는다. */
inline juce::File presets (const juce::String& pluginName)
{
    auto name = juce::File::createLegalFileName (pluginName.trim());
    return presets().getChildFile (name.isEmpty() ? juce::String ("Plugin") : name);
}

inline juce::File plugins (bool windows)
{
    return root().getChildFile ("Plugins").getChildFile (windows ? "Windows" : "Native");
}

inline juce::Array<juce::File> all()
{
    return { projects(), samples(), presets(), plugins (false), plugins (true), runtimes(),
             exports(), recordings(), content(), cache() };
}

/** 없는 폴더를 만든다. 다 있으면 true. */
inline bool ensureAll()
{
    bool ok = true;
    for (auto& f : all())
        ok = f.createDirectory().wasOk() && ok;
    return ok;
}

inline juce::File layoutMarker() { return root().getChildFile (".layout-v1"); }

/** 예전 자리의 파일을 새 자리로 한 번만 옮긴다. 옮긴 개수를 돌려준다 (이미 했으면 0).

    0.14까지는 프로젝트·샘플·플러그인·런타임이 이미 지금 자리였다. 바뀐 것은
    임시 폴더에 두던 업데이트 APK·설치 파일 뿐이라 (이제 Cache에 둔다) 남은 것을 지운다. */
/** 이름이 바뀐 내장 악기의 프리셋 폴더를 옮긴다 (Vial → VitaRM). 매번 불러도 된다. 옮긴 수. */
inline int renameLegacyFolders()
{
    int moved = 0;
    for (auto [from, to] : { std::pair<const char*, const char*> { "Vial", "VitaRM" } })
    {
        const auto old = presets().getChildFile (from), now = presets().getChildFile (to);
        if (old.isDirectory() && ! now.exists() && old.moveFileTo (now))
            ++moved;
    }
    return moved;
}

inline int migrateOnce()
{
    const auto marker = layoutMarker();
    if (marker.existsAsFile())
        return 0;

    ensureAll();
    int moved = 0;

    const auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory);
    for (auto* name : { "PocketDAW-update.apk", "PocketDAW-setup" })
        if (const auto old = tmp.getChildFile (name); old.exists() && old.deleteRecursively())
            ++moved;

    marker.replaceWithText ("1\n");
    return moved;
}

} // namespace pd::folders
