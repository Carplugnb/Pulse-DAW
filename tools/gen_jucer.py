#!/usr/bin/env python3
"""PocketDAW.jucer (안드로이드용 Projucer 프로젝트)를 src/ 와 resources/ 내용으로 다시 만든다.

    python3 tools/gen_jucer.py

만든 뒤 Projucer로 한 번 열어 저장하면(또는 --resave) Builds/Android 가 생긴다.
"""
import pathlib

root = pathlib.Path(__file__).resolve().parent.parent
src = root / "src"

juce_modules = ["juce_audio_basics", "juce_audio_devices", "juce_audio_formats", "juce_audio_processors",
                "juce_audio_processors_headless", "juce_audio_utils", "juce_core", "juce_data_structures", "juce_dsp",
                "juce_events", "juce_graphics", "juce_gui_basics", "juce_gui_extra", "juce_osc"]
tracktion_modules = ["tracktion_core", "tracktion_engine", "tracktion_graph"]
defines = ["JUCE_WEB_BROWSER=0", "JUCE_USE_CURL=0", "TRACKTION_AIR_WINDOWS=1", "JUCE_PLUGINHOST_VST3=0"]

counter = [0]
def fid():
    counter[0] += 1
    return "PkF%03d" % counter[0]

def group(path: pathlib.Path, depth: int, gid: str) -> str:
    pad = "  " * depth
    out = f'{pad}<GROUP id="{{6B0E7C1A-0001-4000-8000-{gid}}}" name="{path.name}">\n'
    for i, d in enumerate(sorted(p for p in path.iterdir() if p.is_dir())):
        out += group(d, depth + 1, f"{int(gid, 16) * 16 + i + 1:012X}"[-12:])
    for f in sorted(p for p in path.iterdir() if p.is_file() and p.suffix in (".cpp", ".h")):
        compile_flag = "1" if f.suffix == ".cpp" else "0"
        rel = f.relative_to(root).as_posix()
        out += f'{pad}  <FILE id="{fid()}" name="{f.name}" compile="{compile_flag}" resource="0" file="{rel}"/>\n'
    out += f"{pad}</GROUP>\n"
    return out

x = ('<?xml version="1.0" encoding="UTF-8"?>\n\n'
     '<JUCERPROJECT id="PkDaw1" name="PocketDAW" projectType="guiapp" version="0.4.0"\n'
     '              bundleIdentifier="com.pocketdaw.app" companyName="PocketDAW" cppLanguageStandard="20"\n'
     '              displaySplashScreen="0" jucerFormatVersion="1" binaryDataNamespace="BinaryData"\n'
     f'              defines="{"&#10;".join(defines)}">\n'
     '  <MAINGROUP id="PkMain" name="PocketDAW">\n')
x += group(src, 2, "000000000001")
x += '    <GROUP id="{6B0E7C1A-0001-4000-8000-0000000000F0}" name="resources">\n'
for f in sorted((root / "resources" / "fonts").glob("*.ttf")):
    x += f'      <FILE id="{fid()}" name="{f.name}" compile="0" resource="1" file="resources/fonts/{f.name}"/>\n'
x += '    </GROUP>\n  </MAINGROUP>\n  <MODULES>\n'
for m in juce_modules + tracktion_modules:
    x += f'    <MODULE id="{m}" showAllCode="1" useLocalCopy="0" useGlobalPath="0"/>\n'
x += ('  </MODULES>\n  <JUCEOPTIONS JUCE_STRICT_REFCOUNTEDPOINTER="1"/>\n  <EXPORTFORMATS>\n'
      '    <ANDROIDSTUDIO targetFolder="Builds/Android" androidMinimumSDK="26" androidTargetSDK="35"\n'
      '                   androidScreenOrientation="unspecified" androidInternetNeeded="0"\n'
      '                   androidBluetoothNeeded="1" microphonePermissionNeeded="0">\n'
      '      <CONFIGURATIONS>\n'
      '        <CONFIGURATION name="Debug" isDebug="1" optimisation="1" targetName="PocketDAW" androidArchitectures="arm64-v8a x86_64"/>\n'
      '        <CONFIGURATION name="Release" isDebug="0" optimisation="3" targetName="PocketDAW" androidArchitectures="arm64-v8a"/>\n'
      '      </CONFIGURATIONS>\n      <MODULEPATHS>\n')
for m in juce_modules:
    x += f'        <MODULEPATH id="{m}" path="../tracktion_engine/modules/juce/modules"/>\n'
for m in tracktion_modules:
    x += f'        <MODULEPATH id="{m}" path="../tracktion_engine/modules"/>\n'
x += '      </MODULEPATHS>\n    </ANDROIDSTUDIO>\n  </EXPORTFORMATS>\n</JUCERPROJECT>\n'

(root / "PocketDAW.jucer").write_text(x, encoding="utf-8")
print("wrote", root / "PocketDAW.jucer")
