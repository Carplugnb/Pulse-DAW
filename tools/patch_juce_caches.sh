#!/usr/bin/env bash
# JUCE의 글자 캐시를 키운다 (기본 128개).
#  - 글리프 캐시: (글꼴·크기, 글리프)마다 윤곽을 한 번만 뽑는다. 한글 화면은 서로 다른 글자가 128개를 금방 넘어서
#    매 화면마다 윤곽을 다시 뽑게 되고, 기기에서는 글자 많은 화면 한 장이 수백 ms씩 걸린다.
#  - 문자열 배치 캐시(drawText)와 유니코드 분석 캐시도 같은 이유로.
# 쓰는 법: tools/patch_juce_caches.sh <JUCE modules 폴더>   (여러 번 돌려도 된다)
set -euo pipefail
J="$1"
sed -i 's|LruCache<Key, std::vector<GlyphLayer>> cache;|LruCache<Key, std::vector<GlyphLayer>, 8192> cache;|' "$J/juce_graphics/native/juce_RenderingHelpers.h"
sed -i 's|LruCache<ArrangementArgs, GlyphArrangement> cache;|LruCache<ArrangementArgs, GlyphArrangement, 2048> cache;|' "$J/juce_graphics/contexts/juce_GraphicsContext.cpp"
sed -i 's|thread_local LruCache<Key, Array<Unicode::Codepoint>> cache;|thread_local LruCache<Key, Array<Unicode::Codepoint>, 2048> cache;|' "$J/juce_graphics/unicode/juce_Unicode.cpp"
grep -q "GlyphLayer>, 8192> cache" "$J/juce_graphics/native/juce_RenderingHelpers.h"
grep -q "GlyphArrangement, 2048> cache" "$J/juce_graphics/contexts/juce_GraphicsContext.cpp"
grep -q "Codepoint>, 2048> cache" "$J/juce_graphics/unicode/juce_Unicode.cpp"
echo "JUCE 글자 캐시 패치 완료"

# 메모리에 올린 글꼴(Pretendard 등)을 이름으로 찾을 때마다 글꼴 전체(수 MB)를 복제해 새 서체를 만드는 것을 막는다.
# 한글이 섞인 문자열은 배치할 때마다 대체 글꼴("Pretendard")을 이름으로 찾는데, 원래 코드는 그때마다
# 복제 + FreeType/HarfBuzz 초기화를 해서, 기기에서는 새 화면(글자 많은 시트·목록)을 처음 그릴 때 0.2~1초씩 멈춘다.
# (이름, 스타일)별로 한 번 만든 서체를 TypefaceCache 에 넣어 두고 다시 쓴다.
python3 - "$J/juce_graphics/fonts/juce_Font.cpp" <<'PY'
import sys
p = sys.argv[1]
s = open(p).read()
if 'pulseStoredFaces' not in s:
    a = '''    void clear()
    {
        const ScopedWriteLock sl (lock);

        setSize (faces.size());
    }
'''
    assert a in s
    s = s.replace(a, '''    void clear()
    {
        const ScopedWriteLock sl (lock);

        setSize (faces.size());

        const ScopedLock stored (pulseStoredLock);
        pulseStoredFaces.clear();
    }

    // [Pulse] 이름으로 찾은 메모리 글꼴: 한 번 만든 것을 다시 쓴다
    std::map<std::pair<String, String>, Typeface::Ptr> pulseStoredFaces;
    CriticalSection pulseStoredLock;
''', 1)
    b = '''            if (typeface == nullptr)
                typeface = TypefaceUtils::StoredMemoryFonts::get().find (f.getTypefaceName(), f.getTypefaceStyle());
'''
    assert b in s
    s = s.replace(b, '''            if (typeface == nullptr)
            {
                auto& tc = *TypefaceCache::getInstance();
                const ScopedLock stored (tc.pulseStoredLock);
                const std::pair<String, String> key { f.getTypefaceName(), f.getTypefaceStyle() };

                if (const auto it = tc.pulseStoredFaces.find (key); it != tc.pulseStoredFaces.end())
                    typeface = it->second;
                else if ((typeface = TypefaceUtils::StoredMemoryFonts::get().find (key.first, key.second)) != nullptr)
                    tc.pulseStoredFaces[key] = typeface;
            }
''', 1)
    open(p, 'w').write(s)
PY
grep -q "pulseStoredFaces\[key\]" "$J/juce_graphics/fonts/juce_Font.cpp"
echo "JUCE 메모리 글꼴 재사용 패치 완료"

# 메뉴를 앱 화면 안의 부품으로 띄울 때(안드로이드): 메뉴가 뜨면 뒤 화면이 키보드 포커스를 잃는데,
# JUCE 는 이것을 "다른 앱으로 넘어갔다"로 보고 메뉴를 0.01초 만에 닫아 버린다 (메뉴가 아예 안 뜨는 것처럼 보임).
# 화면 안 메뉴에서는 그 검사를 하지 않는다.
python3 - "$J/juce_gui_basics/menus/juce_PopupMenu.cpp" <<'PY'
import sys
p = sys.argv[1]
s = open(p).read()
if 'pulseInWindowMenu' not in s:
    a = '''    bool doesAnyJuceCompHaveFocus()
    {
'''
    assert a in s
    s = s.replace(a, a + '''        // [Pulse] pulseInWindowMenu: 부모 부품 안에 뜬 메뉴는 앱이 앞에 있는 한 포커스와 상관없이 살아 있다
        if (options.getParentComponent() != nullptr)
            return true;

''', 1)
    open(p, 'w').write(s)
PY
grep -q "pulseInWindowMenu" "$J/juce_gui_basics/menus/juce_PopupMenu.cpp"
echo "JUCE 화면 안 메뉴 패치 완료"

# JUCE 가 tracktion_engine/modules/juce 안에 있으면 (안드로이드 빌드·TRACKTION_DIR) 엔진 패치도 같이
if [ -d "$J/../../tracktion_engine/playback" ]; then
    bash "$(dirname "$0")/patch_tracktion.sh" "$J/../.."
fi
