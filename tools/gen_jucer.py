#!/usr/bin/env python3
"""PocketDAW.jucer (안드로이드용 Projucer 프로젝트)를 src/ 와 resources/ 내용으로 다시 만든다.

    python3 tools/gen_jucer.py [--edition open|closed] [--store direct|play]

  --edition closed   소스를 닫고 파는 판: GPL · LGPL 부품(VitaRM · Dexed · OB-Xf · Dragonfly · Link · Winlator)을 하나도 넣지 않는다
  --store play       구글 플레이에 올리는 빌드: 앱이 스스로를 바꾸지 않고, 실행할 코드를 내려받지 않는다 (targetSdk 도 최신)
  (두 가지의 뜻은 src/Edition.h, 만드는 법은 docs/EDITIONS.md)

만든 뒤 Projucer로 한 번 열어 저장하면(또는 --resave) Builds/Android 가 생긴다.
"""
import argparse
import pathlib
import re

args = argparse.ArgumentParser()
args.add_argument("--edition", choices=["open", "closed"], default="open")
args.add_argument("--store", choices=["direct", "play"], default="direct")
args = args.parse_args()
gpl_parts = args.edition == "open"
store = args.store == "play"
windows_here = gpl_parts and not store  # src/Edition.h 의 PULSE_WIN_LOCAL 과 같은 식

root = pathlib.Path(__file__).resolve().parent.parent
src = root / "src"
# 버전은 CMakeLists.txt 하나에서 (안드로이드 versionName도 같게)
version = re.search(r"project\(PocketDAW VERSION ([0-9.]+)", (root / "CMakeLists.txt").read_text()).group(1)
# 안드로이드 versionCode: 0.14.2 → 1402 (덮어 설치·자체 업데이트는 같거나 큰 값이어야 한다. src/ui/Updater.h와 같은 식)
_v = [int(x) for x in version.split(".")] + [0, 0]
version_code = _v[0] * 10000 + _v[1] * 100 + _v[2]
# 자체 업데이트: 설치 결과를 받는 PocketUpdate$Receiver (android/java-update). 속성 안에 들어가므로 XML 이스케이프.
from xml.sax.saxutils import quoteattr
# 앱의 이름표(applicationId): 판마다 다르다 (src/Edition.h 에 적는다). 자바 꾸러미 이름은 어느 판이든 com.pocketdaw.app 이라
# applicationId 는 tools/prepare_android.sh 가 바꾼다.
_ids = re.search(r'#if PULSE_GPL_PARTS\n #define PULSE_APP_ID "([^"]+)"\n#else\n #define PULSE_APP_ID "([^"]+)"', (root / "src/Edition.h").read_text(encoding="utf-8"))
app_id, other_id = _ids.group(1 if gpl_parts else 2), _ids.group(2 if gpl_parts else 1)
# 화면에 보이는 이름은 Pulse, 아이콘은 android/res의 적응형 아이콘. (패키지 이름·데이터 폴더는 PocketDAW 그대로: 덮어 설치와 기존 프로젝트를 지키려고)
# 액티비티: 실행 아이콘(MAIN) + Firebase Test Lab 게임 루프(TEST_LOOP, 실기기 시나리오 src/tests/DeviceScenario).
# Projucer 는 첫 intent-filter 에 MAIN 을 채우므로 MAIN 을 먼저 적는다.
# 'Pulse로 열기' · '공유' 로 받는 것: 어디서나 소리 · MIDI, Windows 플러그인을 이 앱이 돌리는 판에서는 그 설치 파일도
_types = (["application/x-msdownload", "application/x-msi", "application/x-ms-installer", "application/vnd.microsoft.portable-executable", "application/x-dosexec"] if windows_here else [])
_types = ["application/zip", "application/x-zip-compressed"] + _types + ["application/octet-stream", "application/x-midi", "application/midi", "audio/*"]
open_types = "".join(f'<data android:mimeType="{t}"/>' for t in _types)
manifest_xml = quoteattr(f'<manifest><application android:label="{"Pulse 공개판" if gpl_parts else "Pulse"}" android:icon="@mipmap/ic_launcher" android:fullBackupContent="@xml/backup_rules"'
                         # targetSdk 36 부터는 새 뒤로 가기가 기본이라 JUCE 가 받는 뒤로 키가 오지 않는다: 예전 방식으로
                         + (' android:enableOnBackInvokedCallback="false"' if store else '') + '>'
                         + ('' if store else '<receiver android:name="com.pocketdaw.app.PocketUpdate$Receiver" android:exported="false"/>')
                         # 다른 앱의 부탁으로 Windows 플러그인을 돌려 주는 서비스 (HostService.java: 허락한 앱만)
                         + ('<service android:name="com.pocketdaw.app.HostService" android:exported="true"><intent-filter><action android:name="com.pocketdaw.winhost.HOST"/></intent-filter></service>' if windows_here else '') +
                         # AI 연결을 켜 둔 채 다른 앱(Claude …)으로 갔을 때 얼지 않게 (AiService.java)
                         '<service android:name="com.pocketdaw.app.AiService" android:exported="false" android:foregroundServiceType="dataSync|mediaPlayback"/>'
                         # 게임 루프 시나리오 수: 1 조작성 · 2 Windows 플러그인(Wine+Box64) · 3 곡 하나 끝까지 만들기 · 4 한계 재기 · 5 노래와 직접 만든 악기 · 6 다른 앱에 플러그인 빌려주기 · 7 빌려 쓰기 · 8 뒤로 갔다 오기 · 10~99 켜고 닫기 · 100 AI 연결
                         '<meta-data android:name="com.google.test.loops" android:value="101"/>'
                         # 여기 적지 않은 것이 바뀌면 안드로이드가 액티비티를 새로 만들고, JUCE 앱은 그대로 끝난다: 폴드를 펴거나 외부 화면(DeX)에 꽂아
                         # 화소 밀도가 바뀔 때, 글자 크기 · 언어를 바꿨을 때, 배경화면이 바뀌어 시스템 색이 달라졌을 때(assetsPaths: 안드로이드 16 부터 듣는다)도
                         # 곡이 닫히지 않게 모두 받는다 (화면은 src/Main.cpp 가 다시 놓는다)
                         '<activity android:configChanges="keyboard|keyboardHidden|orientation|screenSize|navigation|smallestScreenSize|screenLayout|uiMode'
                         '|density|fontScale|fontWeightAdjustment|locale|layoutDirection|grammaticalGender|colorMode|assetsPaths|touchscreen|mcc|mnc">'
                         '<intent-filter><action android:name="android.intent.action.MAIN"/>'
                         '<category android:name="android.intent.category.LAUNCHER"/></intent-filter>'
                         '<intent-filter><action android:name="com.google.intent.action.TEST_LOOP"/>'
                         '<category android:name="android.intent.category.DEFAULT"/>'
                         '<data android:mimeType="application/javascript"/></intent-filter>'
                         # 다른 앱(브라우저 다운로드 · 파일 앱 · 메신저 · 음성 녹음)에서 플러그인 · 소리 · MIDI · 곡 파일을 'Pulse로 열기' · '공유' (src/ui/SystemInfo.cpp takeSharedFiles).
                         # 동영상(소리만 쓴다)은 '공유' 에만: 영상을 열 때마다 목록에 끼면 거슬린다
                         '<intent-filter><action android:name="android.intent.action.VIEW"/><category android:name="android.intent.category.DEFAULT"/>'
                         + open_types + '</intent-filter>'
                         '<intent-filter><action android:name="android.intent.action.SEND"/><action android:name="android.intent.action.SEND_MULTIPLE"/>'
                         '<category android:name="android.intent.category.DEFAULT"/>'
                         + open_types + '<data android:mimeType="video/*"/></intent-filter>'
                         # 브라우저에서 Splice 로그인을 마치고 돌아올 주소 (src/net/SpliceCatalog.h 의 appRedirect)
                         '<intent-filter><action android:name="android.intent.action.VIEW"/><category android:name="android.intent.category.DEFAULT"/>'
                         '<category android:name="android.intent.category.BROWSABLE"/><data android:scheme="' + app_id + '"/></intent-filter></activity>'
                         '</application>'
                         # 함께 쓰는 다른 앱(공개판 ↔ 닫힌 판, 플러그인을 돌려 주는 앱)을 찾아볼 수 있게 (안드로이드 11 부터는 적어 둔 것만 보인다)
                         + (f'<queries><package android:name="{other_id}"/>' + ('' if windows_here else '<intent><action android:name="com.pocketdaw.winhost.HOST"/></intent>') + '</queries>')
                         + '</manifest>')

juce_modules = ["juce_audio_basics", "juce_audio_devices", "juce_audio_formats", "juce_audio_processors",
                "juce_audio_processors_headless", "juce_audio_utils", "juce_core", "juce_cryptography", "juce_data_structures", "juce_dsp",
                "juce_events", "juce_graphics", "juce_gui_basics", "juce_gui_extra", "juce_opengl", "juce_osc"]
tracktion_modules = ["tracktion_core", "tracktion_engine", "tracktion_graph"]
defines = ["JUCE_WEB_BROWSER=0", "JUCE_USE_CURL=0", "JUCE_USE_MP3AUDIOFORMAT=1",
           # JUCE 는 안드로이드에서만 배포판에도 jassert 를 남긴다 (로그로 알리려고). 오디오 안쪽 고리의 검사까지 매번 돌고,
           # 걸리면 오디오 스레드가 로그를 쓴다. 데스크톱 배포판처럼 뺀다
           "JUCE_LOG_ASSERTIONS=0", "TRACKTION_AIR_WINDOWS=1", "TRACKTION_ENABLE_TIMESTRETCH_SIGNALSMITH=1", "JUCE_PLUGINHOST_VST3=0",
           # OB-Xf가 쓰는 라이브러리 설정 (OB-Xf 자체 설정은 third_party/obxf/pocketdaw/ObxfConfig.h)
           "LIBFV3_FLOAT=1", "NAM_SAMPLE_FLOAT=1", "NAM_ENABLE_A2_FAST=1", "EIGEN_MPL2_ONLY=1", "FMT_HEADER_ONLY=1", "SST_COMMAND_CTRL_SAME_KEY=1", "SST_PLUGININFRA_HAS_VERSION_INFORMATION=1", "LINUX=1",
           f"PULSE_GPL_PARTS={int(gpl_parts)}", f"PULSE_STORE={int(store)}"]

paths = []
if gpl_parts:
    paths += ["third_party/dexed/shim/android", "third_party/dexed/shim/inc", "third_party/dexed/source",
              "third_party/dexed/libs/MTS-ESP/Client", "third_party/tuning-library/include", "third_party/dexed/libs",
              "third_party/obxf/pocketdaw/android", "third_party/obxf/pocketdaw", "third_party/obxf/source",
              "third_party/obxf/source/components", "third_party/obxf/source/editor", "third_party/obxf/source/engine",
              "third_party/obxf/source/gui", "third_party/obxf/source/interface", "third_party/obxf/source/core",
              "third_party/obxf/source/midi", "third_party/obxf/source/utilities", "third_party/obxf/source/parameter",
              "third_party/obxf/source/state", "third_party/obxf/gen", "third_party/obxf/libs/fmt/include",
              "third_party/simde", "third_party/obxf/libs/sst-basic-blocks/include",
              "third_party/obxf/libs/sst-cpputils/include", "third_party/obxf/libs/sst-plugininfra/include",
              "third_party/obxf/libs/sst-plugininfra/libs/strnatcmp",
              # Vial (Vital 소스): 묶음 빌드 파일(unity_build)만 컴파일하고 나머지는 이 경로들로 포함된다
              "third_party/vital/pocketdaw/android", "third_party/vital/pocketdaw", "third_party/vital/third_party",
              # Dragonfly 리버브 DSP + freeverb3, DPF 대신 쓰는 작은 헤더
              "third_party/dragonfly/common", "third_party/dragonfly/pocketdaw", "third_party/dragonfly/pocketdaw/shim",
              # Ableton Link + asio (헤더만)
              "third_party/link/include", "third_party/link/asio"]
# Neural Amp Modeler 코어 + Eigen + nlohmann json
paths += ["third_party/nam", "third_party/nam/NAM", "third_party/nam/Dependencies/nlohmann", "third_party/nam/eigen"]
# WORLD (노래하는 트랙이 받아 온 목소리를 나눌 때)
paths += ["third_party/world/src"]
# sfizz (Pulse Orchestra의 SFZ 엔진, BSD-2): 이름이 겹치는 헤더(Voice.h·Tuning.h·Tunings.h)가 있어서 다른 악기 경로보다 뒤에 둔다.
# simde 와 tuning-library 는 (공개판에서는 OB-Xf · Dexed 와) 같이 쓴다.
paths += [p for p in ("third_party/simde", "third_party/tuning-library/include") if p not in paths]
paths += ["third_party/sfizz/" + d for d in [
    "pocketdaw", "src", "src/sfizz", "src/sfizz/utility/spin_mutex", "src/sfizz/utility/bit_array",
    "external/st_audiofile/src", "external/st_audiofile/thirdparty/stb_vorbis", "libs/dr_libs", "libs/libaiff",
    "libs/pugixml", "libs/abseil", "external/spline", "external/kiss_fft", "external/cpuid/src", "external/cpuid/platform/src",
    "external/atomic_queue/include", "external/hiir", "external/jsl/include"]]
if gpl_parts:
    paths += ["third_party/vital/source/" + d for d in [
        "common", "common/wavetable", "interface/editor_components", "interface/editor_sections",
        "interface/look_and_feel", "interface/wavetable", "interface/wavetable/editors", "interface/wavetable/overlays",
        "plugin", "synthesis/synth_engine", "synthesis/effects", "synthesis/filters", "synthesis/framework",
        "synthesis/lookups", "synthesis/modulators", "synthesis/modules", "synthesis/producers", "synthesis/utilities"]]
header_paths = ";".join("../../" + p for p in paths)  # Builds/Android 기준 (Projucer가 app 폴더 기준으로 다시 맞춘다)

counter = [0]
def fid():
    counter[0] += 1
    return "PkF%03d" % counter[0]

def group(path: pathlib.Path, depth: int, gid: str, name: str = "") -> str:
    pad = "  " * depth
    out = f'{pad}<GROUP id="{{6B0E7C1A-0001-4000-8000-{gid}}}" name="{name or path.name}">\n'
    for i, d in enumerate(sorted(p for p in path.iterdir() if p.is_dir())):
        out += group(d, depth + 1, f"{int(gid, 16) * 16 + i + 1:012X}"[-12:])
    for f in sorted(p for p in path.iterdir() if p.is_file() and p.suffix in (".cpp", ".cc", ".h")):
        compile_flag = "1" if f.suffix in (".cpp", ".cc") else "0"
        rel = f.relative_to(root).as_posix()
        out += f'{pad}  <FILE id="{fid()}" name="{f.name}" compile="{compile_flag}" resource="0" file="{rel}"/>\n'
    out += f"{pad}</GROUP>\n"
    return out

x = ('<?xml version="1.0" encoding="UTF-8"?>\n\n'
     '<JUCERPROJECT id="PkDaw1" name="PocketDAW" projectType="guiapp" version="' + version + '"\n'
     '              bundleIdentifier="com.pocketdaw.app" companyName="PocketDAW" cppLanguageStandard="20"\n'
     '              displaySplashScreen="0" jucerFormatVersion="1" binaryDataNamespace="BinaryData"\n'
     f'              defines="{"&#10;".join(defines)}">\n'
     '  <MAINGROUP id="PkMain" name="PocketDAW">\n')
x += group(src, 2, "000000000001")

dexed = root / "third_party" / "dexed"
obxf = root / "third_party" / "obxf"
vital = root / "third_party" / "vital"
if gpl_parts:
    # 내장 악기 Dexed (GPLv3): 소스 + 쓰는 라이브러리. 자원은 앱 BinaryData에 함께 넣고
    # shim/android/DexedBinaryData.h가 DexedBinaryData 이름을 BinaryData로 이어 준다.
    x += '    <GROUP id="{6B0E7C1A-0001-4000-8000-0000000000D0}" name="dexed">\n'
    x += group(dexed / "source", 3, "0000000000D1")
    x += group(dexed / "libs" / "MTS-ESP" / "Client", 3, "0000000000D2", "MTS-ESP")
    x += group(dexed / "libs" / "surgesynthteam_tuningui", 3, "0000000000D3")
    x += group(dexed / "pocketdaw", 3, "0000000000D4")
    x += '    </GROUP>\n'

    # 내장 악기 OB-Xf (GPLv3)
    x += '    <GROUP id="{6B0E7C1A-0001-4000-8000-0000000000E0}" name="obxf">\n'
    x += group(obxf / "source", 3, "0000000000E1")
    x += group(obxf / "pocketdaw", 3, "0000000000E2")
    x += group(obxf / "gen", 3, "0000000000E3")
    x += '      <GROUP id="{6B0E7C1A-0001-4000-8000-0000000000E4}" name="sst-plugininfra">\n'
    for f in ["src/cpufeatures.cpp", "src/paths_linux.cpp", "src/misc_linux.cpp", "libs/strnatcmp/strnatcmp.cpp"]:
        x += f'        <FILE id="{fid()}" name="{pathlib.Path(f).name}" compile="1" resource="0" file="third_party/obxf/libs/sst-plugininfra/{f}"/>\n'
    x += '      </GROUP>\n    </GROUP>\n'

    # 내장 악기 Vial (Vital 소스, GPLv3): 묶음 빌드 파일 + 연결 코드만 컴파일한다.
    x += '    <GROUP id="{6B0E7C1A-0001-4000-8000-0000000000C0}" name="vial">\n'
    for f in sorted((vital / "source" / "unity_build").glob("*.cpp")) + [vital / "pocketdaw" / "VialAdapter.cpp"]:
        x += f'      <FILE id="{fid()}" name="{f.name}" compile="1" resource="0" file="{f.relative_to(root).as_posix()}"/>\n'
    x += '    </GROUP>\n'

# 내장 악기·이펙트 mda (MIT): 플러그인마다 묶음 파일 하나 (소스는 상대 경로로 포함된다)
x += '    <GROUP id="{6B0E7C1A-0001-4000-8000-0000000000B0}" name="mda">\n'
for f in sorted((root / "third_party" / "mda" / "pocketdaw").glob("*.cpp")):
    x += f'      <FILE id="{fid()}" name="{f.name}" compile="1" resource="0" file="{f.relative_to(root).as_posix()}"/>\n'
x += '    </GROUP>\n'

# 내장 앰프 Neural Amp Modeler (MIT)
x += '    <GROUP id="{6B0E7C1A-0001-4000-8000-0000000000A8}" name="nam">\n'
for f in sorted((root / "third_party" / "nam" / "NAM").rglob("*.cpp")) + [root / "third_party" / "nam" / "pocketdaw" / "NamAdapter.cpp"]:
    x += f'      <FILE id="{fid()}" name="{f.name}" compile="1" resource="0" file="{f.relative_to(root).as_posix()}"/>\n'
x += '    </GROUP>\n'

# WORLD (수정 BSD): 노래하는 트랙이 받아 온 목소리의 녹음을 나눈다
x += '    <GROUP id="{6B0E7C1A-0001-4000-8000-0000000000A9}" name="world">\n'
for f in sorted((root / "third_party" / "world" / "src").glob("*.cpp")):
    x += f'      <FILE id="{fid()}" name="{f.name}" compile="1" resource="0" file="{f.relative_to(root).as_posix()}"/>\n'
x += '    </GROUP>\n'

# 내장 리버브 Dragonfly (GPLv3) + freeverb3 일부
if gpl_parts:
    x += '    <GROUP id="{6B0E7C1A-0001-4000-8000-0000000000A0}" name="dragonfly">\n'
    for f in sorted((root / "third_party" / "dragonfly" / "pocketdaw").glob("*.cpp")) + sorted((root / "third_party" / "dragonfly" / "common" / "freeverb").glob("*.cpp")):
        x += f'      <FILE id="{fid()}" name="{f.name}" compile="1" resource="0" file="{f.relative_to(root).as_posix()}"/>\n'
    x += '    </GROUP>\n'

# sfizz (BSD-2): 컴파일할 파일은 third_party/sfizz/pocketdaw/sources.txt 하나에 적는다 (CMakeLists.txt와 같은 목록)
sfizz = root / "third_party" / "sfizz"
x += '    <GROUP id="{6B0E7C1A-0001-4000-8000-0000000000B1}" name="sfizz">\n'
for line in (sfizz / "pocketdaw" / "sources.txt").read_text(encoding="utf-8").splitlines():
    line = line.strip()
    if line and not line.startswith("#"):
        f = sfizz / line
        x += f'      <FILE id="{fid()}" name="{f.name}" compile="1" resource="0" file="{f.relative_to(root).as_posix()}"/>\n'
x += '    </GROUP>\n'

x += '    <GROUP id="{6B0E7C1A-0001-4000-8000-0000000000F0}" name="resources">\n'
x += f'      <FILE id="{fid()}" name="RELEASE_NOTES.md" compile="0" resource="1" file="docs/RELEASE_NOTES.md"/>\n'  # 앱의 '새로워진 점'
x += f'      <FILE id="{fid()}" name="licences.json" compile="0" resource="1" file="resources/licences/{args.edition}/licences.json"/>\n'  # 앱의 '오픈소스 라이선스'
for f in sorted((root / "resources" / "fonts").glob("*.ttf")):
    x += f'      <FILE id="{fid()}" name="{f.name}" compile="0" resource="1" file="resources/fonts/{f.name}"/>\n'
if gpl_parts:
    obxf_assets = [f for f in sorted((obxf / "assets" / "binary").iterdir()) if f.is_file()]
    obxf_assets += sorted((obxf / "assets" / "binary" / "VectorTheme").iterdir()) + [obxf / "assets" / "Patches.zip"]
    vital_assets = [vital / "assets" / "default.vitalskin"]
    vital_assets += [f for f in sorted((vital / "assets" / "fonts").iterdir()) if f.suffix in (".ttf", ".otf")]
    vital_assets += sorted((vital / "assets" / "icons").glob("*.svg")) + sorted((vital / "assets" / "tunings").glob("*.scl"))
    for f in sorted((dexed / "assets" / "ui").iterdir()) + [dexed / "assets" / "builtin_pgm.zip"] + obxf_assets + vital_assets:
        rel = f.relative_to(root).as_posix()
        x += f'      <FILE id="{fid()}" name="{f.name}" compile="0" resource="1" file="{rel}"/>\n'
x += '    </GROUP>\n  </MAINGROUP>\n  <MODULES>\n'
for m in juce_modules + tracktion_modules:
    x += f'    <MODULE id="{m}" showAllCode="1" useLocalCopy="0" useGlobalPath="0"/>\n'
# -ffp-contract=fast-honor-pragmas: arm64 NEON의 FMA를 문장 사이에서도 쓰게 한다 (신스 DSP가 빨라짐, 결과 차이는 반올림 수준).
# 다만 소스의 `#pragma clang fp contract(off)`는 지킨다 (VitaRM은 x86과 같은 소리를 내려고 FMA를 끈다).
# -fno-math-errno: sqrt·exp 같은 수학 함수가 errno를 안 쓰므로 인라인된다.
# targetSdk 28: 안드로이드 10+ 규칙(앱 데이터 폴더의 파일 실행 금지)은 targetSdk 29부터 걸린다.
# Wine 브리지는 런타임 묶음 안의 Box64·Wine이 서로를 실행해야 해서 Termux·Winlator처럼 28로 둔다.
# 외부 저장소 읽기: 다운로드 폴더의 런타임 묶음 · 샘플을 경로로 바로 연다 (실기기 시나리오도 이 길로 받는다).
# 구글 플레이판은 Windows 플러그인을 이 앱에서 돌리지 않으므로 targetSdk 를 최신으로 두고, 앱을 까는 권한과 저장소 권한을 뺀다.
permissions = [] if store else ["android.permission.REQUEST_INSTALL_PACKAGES", "android.permission.REQUEST_IGNORE_BATTERY_OPTIMIZATIONS"]
permissions += ["android.permission.ACCESS_NETWORK_STATE"]
# AI 연결 (AiService.java): 뒤에 있는 동안의 알림과, 부른 일을 하는 동안 깨어 있기
permissions += ["android.permission.FOREGROUND_SERVICE", "android.permission.FOREGROUND_SERVICE_DATA_SYNC", "android.permission.FOREGROUND_SERVICE_MEDIA_PLAYBACK",
                "android.permission.POST_NOTIFICATIONS", "android.permission.WAKE_LOCK"]
if gpl_parts:
    permissions += ["android.permission.CHANGE_WIFI_MULTICAST_STATE"]  # Ableton Link 가 같은 와이파이에서 서로를 찾을 때
java_folders = ["android/java", "android/java-hostcalls"] + ([] if store else ["android/java-update"])
java_folders += ["android/java-windows", "third_party/winlator/java"] if windows_here else ["android/java-addon"]
target_sdk = 36 if store else 28
x += ('  </MODULES>\n  <JUCEOPTIONS JUCE_STRICT_REFCOUNTEDPOINTER="1"/>\n  <EXPORTFORMATS>\n'
      '    <ANDROIDSTUDIO targetFolder="Builds/Android" androidMinimumSDK="26" androidTargetSDK="' + str(target_sdk) + '"\n'
      '                   extraCompilerFlags="-fno-char8_t -include AppConfig.h -fno-math-errno -ffp-contract=fast-honor-pragmas"\n'
      '                   androidScreenOrientation="unspecified" androidInternetNeeded="1"\n'
      '                   androidBluetoothNeeded="1" microphonePermissionNeeded="1"\n'
      '                   androidVibratePermissionNeeded="1" androidExternalReadNeeded="' + ("0" if store else "1") + '"\n'
      f'                   androidOtherPermissions="{" ".join(permissions)}"\n'
      f'                   androidAdditionalJavaFolders="{"&#10;".join(java_folders)}"\n'
      '                   androidAdditionalResourceFolders="android/res"\n'
      # Stem Separator 모델 (CI 가 tools/fetch_stem_model.sh 로 만든다. 없으면 빈 폴더)
      # 구글 플레이판은 에셋 팩에 따로 담는다 (tools/prepare_android.sh)
      f'                   androidExtraAssetsFolder="{"" if store else "Builds/android-assets"}"\n'
      # 휴대폰에 든 코덱으로 m4a · 동영상의 소리를 풀고 m4a 를 만든다 (src/engine/PhoneMedia.cpp)
      '                   externalLibraries="mediandk"\n'
      f'                   androidVersionCode="{version_code}"\n'
      f'                   androidManifestCustomXmlElements={manifest_xml}>\n'
      '      <CONFIGURATIONS>\n'
      '        <CONFIGURATION name="Debug" isDebug="1" optimisation="1" targetName="PocketDAW" androidArchitectures="arm64-v8a x86_64"\n'
      f'                       headerPath="{header_paths}"/>\n'
      '        <CONFIGURATION name="Release" isDebug="0" optimisation="3" targetName="PocketDAW" androidArchitectures="arm64-v8a"\n'
      f'                       headerPath="{header_paths}"/>\n'
      '      </CONFIGURATIONS>\n      <MODULEPATHS>\n')
for m in juce_modules:
    x += f'        <MODULEPATH id="{m}" path="../tracktion_engine/modules/juce/modules"/>\n'
for m in tracktion_modules:
    x += f'        <MODULEPATH id="{m}" path="../tracktion_engine/modules"/>\n'
x += '      </MODULEPATHS>\n    </ANDROIDSTUDIO>\n  </EXPORTFORMATS>\n</JUCERPROJECT>\n'

(root / "PocketDAW.jucer").write_text(x, encoding="utf-8")
print("wrote", root / "PocketDAW.jucer", f"({args.edition}, {args.store})")
