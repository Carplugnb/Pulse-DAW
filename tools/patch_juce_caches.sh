#!/usr/bin/env bash
# JUCE의 글자 캐시를 키운다 (기본 128개).
#  - 글리프 캐시: (글꼴·크기, 글리프)마다 윤곽을 한 번만 뽑는다. 한글 화면은 서로 다른 글자가 128개를 금방 넘어서
#    매 화면마다 윤곽을 다시 뽑게 되고, 기기에서는 글자 많은 화면 한 장이 수백 ms씩 걸린다.
#  - 문자열 배치 캐시(drawText)와 유니코드 분석 캐시도 같은 이유로.
# 쓰는 법: tools/patch_juce_caches.sh <JUCE modules 폴더>   (여러 번 돌려도 된다)
set -euo pipefail
J="$1"
# 고칠 것이 있을 때만 쓴다: 파일의 시각이 바뀌면 빌드할 때마다 juce_graphics 를 다시 컴파일하게 된다
swap() { if grep -qF "$2" "$1"; then sed -i "s|$2|$3|" "$1"; fi; }
swap "$J/juce_graphics/native/juce_RenderingHelpers.h" 'LruCache<Key, std::vector<GlyphLayer>> cache;' 'LruCache<Key, std::vector<GlyphLayer>, 8192> cache;'
swap "$J/juce_graphics/contexts/juce_GraphicsContext.cpp" 'LruCache<ArrangementArgs, GlyphArrangement> cache;' 'LruCache<ArrangementArgs, GlyphArrangement, 2048> cache;'
swap "$J/juce_graphics/unicode/juce_Unicode.cpp" 'thread_local LruCache<Key, Array<Unicode::Codepoint>> cache;' 'thread_local LruCache<Key, Array<Unicode::Codepoint>, 2048> cache;'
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

# 메모리 글꼴을 없는 스타일로 찾을 때 (예: JUCE 가 메뉴 제목을 굵게 하려고 "Pretendard Bold" 를 찾는다):
# 원래 코드는 기기의 글꼴 파일을 모두 뒤져(수십 MB 를 읽는다) 1~1.5초 멈추고 결국 못 찾는다.
# 같은 이름으로 넣어 둔 글꼴 중 가까운 스타일(굵게 → SemiBold, 아니면 Regular)을 쓴다.
python3 - "$J/juce_graphics/fonts/juce_Font.cpp" <<'PY'
import sys
p = sys.argv[1]
s = open(p).read()
if 'pulseStyleFallback' not in s:
    a = """                else if ((typeface = TypefaceUtils::StoredMemoryFonts::get().find (key.first, key.second)) != nullptr)
                    tc.pulseStoredFaces[key] = typeface;
"""
    assert a in s
    s = s.replace(a, """                else if ((typeface = TypefaceUtils::StoredMemoryFonts::get().find (key.first, key.second)) != nullptr)
                    tc.pulseStoredFaces[key] = typeface;
                else
                {
                    // pulseStyleFallback: 같은 이름의 다른 스타일
                    auto& stored = TypefaceUtils::StoredMemoryFonts::get();
                    const auto bold = key.second.containsIgnoreCase ("bold") || key.second.containsIgnoreCase ("black") || key.second.containsIgnoreCase ("heavy");
                    for (auto* style : { bold ? "SemiBold" : "Regular", bold ? "Semibold" : "Book", bold ? "Bold" : "Medium", "Regular" })
                        if ((typeface = stored.find (key.first, style)) != nullptr)
                            break;
                    if (typeface != nullptr)
                        tc.pulseStoredFaces[key] = typeface;
                }
""", 1)
    open(p, 'w').write(s)
PY
grep -q "pulseStyleFallback" "$J/juce_graphics/fonts/juce_Font.cpp"
echo "JUCE 글꼴 스타일 대체 패치 완료"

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

# 부품에 따로 정한 색이 없으면 (거의 모든 부품) 색 이름을 만들지 않는다. 원래 코드는 색을 묻거나 지울 때마다 "jcclr_..." 이름을
# 만들어 앱 전체의 이름 목록에서 (잠그고) 찾는다: 그림을 그릴 때마다 하는 일이고, VitaRM 화면은 열 때 4만 번쯤 해서 여는 시간의
# 1/5 이 거기 들었다.
python3 - "$J/juce_gui_basics/components/juce_Component.cpp" <<'PY'
import sys
p = sys.argv[1]
s = open(p).read()
if 'pulseNoColours' not in s:
    for a, b in [
        ("""    if (auto* v = properties.getVarPointer (detail::ComponentHelpers::getColourPropertyID (colourID)))
        return Colour ((uint32) static_cast<int> (*v));

    if (inheritFromParent""",
         """    // [Pulse] pulseNoColours: a component without properties has no colours of its own, so there is no name to look up
    if (! properties.isEmpty())
        if (auto* v = properties.getVarPointer (detail::ComponentHelpers::getColourPropertyID (colourID)))
            return Colour ((uint32) static_cast<int> (*v));

    if (inheritFromParent"""),
        ("""    return properties.contains (detail::ComponentHelpers::getColourPropertyID (colourID));
""",
         """    return ! properties.isEmpty() && properties.contains (detail::ComponentHelpers::getColourPropertyID (colourID));
"""),
        ("""    if (properties.remove (detail::ComponentHelpers::getColourPropertyID (colourID)))
        colourChanged();
""",
         """    if (! properties.isEmpty() && properties.remove (detail::ComponentHelpers::getColourPropertyID (colourID)))
        colourChanged();
""")]:
        assert s.count(a) == 1, a
        s = s.replace(a, b)
    open(p, 'w').write(s)
PY
grep -q "pulseNoColours" "$J/juce_gui_basics/components/juce_Component.cpp"
echo "JUCE 부품 색 패치 완료"

# Thread::launch 로 띄운 스레드는 일이 끝나면 저를 지운다. 일이 금방 끝나면 띄운 쪽이 아직 startThread() 의 잠금을 놓는 중이라, 지워진
# 잠금을 만질 수 있었다 (스레드 검사기가 찾았다). 잠금을 한 번 잡아 보고 지운다.
python3 - "$J/juce_core/threads/juce_Thread.cpp" <<'PY'
import sys
p = sys.argv[1]
s = open(p).read()
if 'pulseThreadEnd' not in s:
    a = """    if (shouldDeleteThis)
        delete this;
"""
    assert s.count(a) == 1, 'threadEntryPoint'
    s = s.replace(a, """    if (shouldDeleteThis)
    {
        // [Pulse] pulseThreadEnd: the thread that called startThread() may still be letting go of this lock
        {
            const ScopedLock sl (startStopLock);
        }

        delete this;
    }
""")
    open(p, 'w').write(s)
PY
grep -q "pulseThreadEnd" "$J/juce_core/threads/juce_Thread.cpp"
echo "JUCE 스레드 끝내기 패치 완료"

# SpinLock 을 기다리는 스레드가 쥔 스레드를 굶기지 않게 한다 (까닭은 tools/patch_tracktion.sh 의 15). 표시: pulseSpinRest
#   쥔 스레드가 다른 코어에서 돌고 있으면 스무 번 안에 놓는다. 그래도 안 놓으면 밀려나 있는 것이다: 오디오 콜백(실시간)이 sched_yield 로 돌면
#   그 코어의 보통 스레드는 다시 돌 차례가 오지 않는다. 잔다.
python3 - "$J/juce_core/threads/juce_Thread.cpp" <<'PY'
import sys
p = sys.argv[1]
s = open(p).read()
if 'pulseSpinRest' not in s:
    a = """        while (! tryEnter())
            Thread::yield();
    }
}
"""
    assert s.count(a) == 1, 'SpinLock::enter'
    s = s.replace(a, """        // [Pulse] pulseSpinRest: yielding never lets the owner run if we're real-time and it was running on this core
        for (int attempt = 0; ! tryEnter(); ++attempt)
        {
            if (attempt < 10)
                Thread::yield();
            else
                std::this_thread::sleep_for (std::chrono::microseconds (50));
        }
    }
}
""")
    open(p, 'w').write(s)
PY
grep -q "pulseSpinRest" "$J/juce_core/threads/juce_Thread.cpp"
echo "JUCE 자물쇠 기다리기 패치 완료"

# OpenGL 을 닫는 일은 그리던 스레드에서 (까닭은 그 파일에). 표시: pulseClosing
python3 "$(dirname "$0")/patch_juce_opengl.py" "$J"
grep -q "pulseClosing" "$J/juce_opengl/opengl/juce_OpenGLContext.cpp" && grep -q "pulseClosing" "$J/juce_opengl/native/juce_OpenGL_android.h"
echo "JUCE OpenGL 닫기 패치 완료"

# JUCE 가 tracktion_engine/modules/juce 안에 있으면 (안드로이드 빌드·TRACKTION_DIR) 엔진 패치도 같이
if [ -d "$J/../../tracktion_engine/playback" ]; then
    bash "$(dirname "$0")/patch_tracktion.sh" "$J/../.."
fi
