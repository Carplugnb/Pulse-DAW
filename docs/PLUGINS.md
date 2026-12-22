# 서드파티 가상악기 지원 검토 (2026-12)

목표: 안드로이드(arm64)에서 PC DAW처럼 Serum·Vital 같은 상용·무료 VST/VST3 악기를 쓰기.

## 결론 먼저

| 길 | 소리 | 플러그인 화면 | 라이선스 인증 | 지연·성능 | 판단 |
|---|---|---|---|---|---|
| **A. 내장 포팅** (오픈소스를 앱 안에 컴파일) | 네이티브 | 그대로 | 해당 없음 | 최고 | **주력.** Dexed·OB-Xf·Vial 완료. Surge XT·setBfree·mda ePiano·Sfizz 다음 |
| **B. Wine + Box64 브리지** (Windows VST3를 별도 프로세스) | 에뮬레이션(x86→arm) | 앱 안 X 서버에 그대로 (Direct2D·Direct3D는 기기 GPU, OpenGL은 CPU) | 시리얼·오프라인 방식은 대체로 됨, iLok 안 됨 | 무거운 신스는 부담 | **동작.** "되는 플러그인 목록"을 만들어 가며 넓힘 |
| **C. AAP** (Audio Plugins For Android) | 네이티브(다른 앱) | 따로 | 해당 없음 | 프로세스 사이 지연 | **호스트 지원 추가 검토.** 생태계가 아직 작음 |
| **D. PC 브리지** (PC에서 돌리고 네트워크로 소리) | PC | PC 화면 | PC 그대로 | 네트워크 지연 | **나중.** 인증이 까다로운 플러그인(iLok 등)의 유일한 길 |

"PC와 똑같이 아무 VST나"는 지금 기술로 약속할 수 없다. 현실적인 그림은 **A로 기본 악기를 PC급으로 채우고**,
**B로 인증이 단순한 x86 플러그인을 하나씩 검증**하고, 나머지는 **D**로 보내는 것이다.

## B. Wine + Box64 — 막히는 지점 네 가지

1. **화면(GUI)** — 풀림: Wine은 X11(또는 Wayland) 화면 서버에 창을 그리는데 안드로이드에는 없다.
   Winlator의 X 서버를 앱 안에 넣어(`third_party/winlator`) 플러그인 영역에 붙이고, 손가락을 마우스로 넘긴다.
2. **JUCE 8 이후 플러그인의 Direct2D** — 풀림: 묶음의 Wine은 12.0-rc2라 Direct2D 1.3이 되고, 그 아래 Direct3D 11은
   DXVK → Vortek → 기기 Vulkan으로 간다. 드라이버마다 맞는 DXVK가 달라 두 판을 넣고 앱이 고른다 (`src/bridge/GpuInfo.h`).
   **OpenGL로만 그리는 플러그인**(Vital 등)은 묶음 안 Mesa가 CPU로 그린다 (`bridge/gl/pulse_egl.c`).
   남은 것: WebView2(Edge)로 화면을 만드는 플러그인. 묶음에 그 구성 요소가 없다.
3. **인증**: Serum(시리얼 파일 방식)은 yabridge에서 잘 돈다는 개발사 쪽 글이 있다. 반면 iLok은 소프트웨어 인증도
   Wine에서 깨진다는 버그가 열려 있고, USB 동글은 Wine이 USB를 넘기지 못해 안 된다.
   Native Access·Arturia·Waves 같은 전용 설치·인증 프로그램도 대부분 막힌다. → 플러그인마다 호환표를 만든다.
4. **성능**: Box64가 x86_64를 arm64로 번역한다(Winlator의 기반). 가벼운 이펙트는 충분하지만 Serum급 웨이브테이블
   신스 여러 대는 버퍼를 키워야 할 수 있다. 스냅드래곤 8 계열 큰 코어에 브리지 프로세스를 붙이고 측정해야 안다.

지금 상태: 브리지(프로토콜·공유 메모리·호스트)는 데스크톱에서 자동 테스트로 동작한다. 안드로이드용 런타임 묶음
(Box64 glibc + Wine amd64)도 실기기에서 돈다 (Firebase Test Lab의 게임 루프 시나리오 2가 깔기·검사·소리·화면을 확인한다).
화면은 앱 안의 X 서버와 기기 GPU로 그린다 (README의 '플러그인 화면').

## C. AAP (Audio Plugins For Android)

안드로이드에는 표준 오디오 플러그인 형식이 없어서 atsushieno가 만든 MIT 라이선스 형식이다. JUCE·LV2 플러그인을
옮겨 올 수 있다. 다만 프로세스 사이 호출에 잠금이 끼어 있고 다른 앱 상황에 따라 잡음·지연이 생길 수 있다고
스스로 밝히고 있고, 쓸 만한 플러그인 수가 아직 적다. 호스트 쪽 지원은 비용이 크지 않으니 M6 이후에 붙여 둘 가치가 있다.

## A. 내장 악기 — Logic for iPad 기본 악기와 짝 맞추기

Logic의 기본 악기는 "열면 바로 쓸 수 있는 큰 화면 + 몇 개의 핵심 노브(Smart Controls)"가 강점이다.
PocketDAW는 **모든 악기에 같은 틀의 '간단히' 화면**(프리셋 + 핵심 노브 8개 + 건반/패드)을 두고,
깊게 만질 때만 원래 화면(Vial·Dexed 등)으로 들어가게 한다. 서드파티(브리지) 악기도 같은 틀을 쓴다.

| Logic 기본 악기 | PocketDAW 짝 (라이선스) | 상태 |
|---|---|---|
| Alchemy / ES2 / Retro Synth | Vial (GPLv3), Surge XT (GPLv3), OB-Xf (GPLv3) | Vial·OB-Xf 있음, Surge XT 다음 |
| EFM1 / DX 계열 | Dexed (GPLv3) | 있음 |
| Studio Piano / Steinway | 샘플 피아노: Sfizz(BSD-2) + Salamander Grand(CC BY 3.0) | 예정 |
| Vintage Electric Piano | mda ePiano (MIT 또는 GPLv2+), mda Piano | 예정 |
| Vintage B3 Organ | setBfree (GPLv2+) | 예정 |
| Sampler / Quick Sampler | 자체 샘플러 (#31), SFZ는 Sfizz | 예정 |
| Drum Machine Designer / Drum Kit Designer | 자체 드럼 머신 (#32) + CC0 킷 | 예정 |
| Studio Strings / Horns / Bass | **Pulse Orchestra**: Sfizz(BSD-2) + VSCO 2 CE(CC0, 앱이 GitHub에서 받음) · VPO(가져오기). 노트마다 주법(피아노롤 '주법' 단추) | 있음 |
| Drum Synth | 자체 드럼 신스 (단순 합성) | 예정 |

샘플 라이브러리는 라이선스가 깨끗한 것(CC0·CC BY)만 넣고, 앱과 별도로 내려받게 해 APK 크기를 지킨다.

### 오케스트라 라이브러리 (Pulse Orchestra)

| 라이브러리 | 라이선스 | 들어오는 길 |
|---|---|---|
| VSCO 2 Community Edition | CC0 1.0 | 앱의 '받기' (GitHub 1.1.0 zip) 또는 zip 가져오기 |
| Virtual Playing Orchestra 3 | 무료·재배포는 무료로만 + 원본 샘플별 CC 라이선스 (Philharmonia 샘플은 그대로 재배포 금지) | 사용자가 virtualplaying.com에서 받은 zip 가져오기 (앱이 대신 받거나 넣어 배포하지 않음) |
| No Budget Orchestra 등 다른 SFZ | 라이브러리마다 다름 | '가져온 SFZ'로 zip 가져오기 |

No Budget Orchestra의 LV2 플러그인(GPLv3, X11 화면, 리눅스 전용)은 포팅하지 않는다. 그 샘플은 이미 VPO에 들어 있고,
SFZ판은 같은 sfizz 엔진으로 그대로 열린다. 라이선스 고지는 `docs/INSTRUMENT_NOTICES.md`.


## 바이너리 종류별 길 (2026-12 갱신)

플러그인을 받으면 앱이 바이너리 머리(PE·ELF·Mach-O)를 읽어 종류를 알아낸다 (`src/bridge/BinaryArch.h`).
VST3 묶음에 여러 종류가 들어 있으면 이 기기에 가장 빠른 것(ARM64 → ARM64EC → x64 → x86)을 고른다.
런타임 묶음의 `runtime.json`에 `"archs": ["windows-x64", "windows-arm64", …]`로 돌릴 수 있는 종류를 적고,
앱은 종류에 맞는 설치된 런타임을 고른다 (`bridge::runtimeForArch`).

| 바이너리 | 길 | 에뮬레이션 | 상태 |
|---|---|---|---|
| Windows ARM64 (.dll/.vst3) | Wine ARM64 빌드에서 그대로 | 없음 | 런타임 묶음 필요 (다음 단계) |
| Windows ARM64EC / ARM64X | Wine ARM64 + x64 부분만 FEX/Box64 (Hangover 방식) | 일부 | 다음 단계 |
| Windows x64 | 지금: Wine x64 + Box64 / 목표: Wine ARM64EC + `libarm64ecfex.dll` | 플러그인 코드만 | 지금 길은 동작, 목표 길은 조사 완료 |
| Windows x86 (32비트) | Wine WoW64 + `wowbox64.dll` 또는 `libwow64fex.dll` | 있음 | 다음 단계 |
| Linux aarch64 (.so/.vst3) | glibc 실행기(ld-linux-aarch64.so.1 + glibc)로 리눅스용 브리지 호스트 | 없음 | 다음 단계 |
| Linux x86_64 | Box64 + x86_64 glibc로 리눅스용 브리지 호스트 | 있음 | 다음 단계 |
| macOS (Mach-O) | 없음 | - | 지원 안 함 (받을 때 알려 줌) |

### 설치 프로그램(.exe · .msi)으로 나오는 플러그인

대부분의 Windows 플러그인은 .vst3·.dll이 아니라 설치 프로그램으로 나온다. 플러그인 추가 화면에서 .exe·.msi
(또는 설치 프로그램만 든 .zip)를 고르면 (`src/bridge/Installer.h`):

1. 머리를 읽어 종류를 알아낸다: Inno Setup, NSIS, MSI, InstallShield, WiX Burn, 7-Zip SFX, zip SFX.
2. zip SFX처럼 **실행하지 않고 풀 수 있는 것은 푼다** (앱 안 `Plugins/Windows/Installers`).
3. 나머지는 **Windows 런타임(Wine) 안에서 창 없이 설치한다**. 종류별 조용한 설치 인자:
   Inno `/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /SP-`, NSIS `/S`, MSI `msiexec /i … /qn`, InstallShield `/s /v/qn`,
   WiX Burn `/quiet /norestart`. 모르는 것은 `/S` → `/VERYSILENT` → `/quiet` 차례로.
4. 설치 앞뒤로 Wine의 C: 드라이브를 비교해 새로 생기거나 바뀐 플러그인(.vst3, .lv2, `VSTPluginMain`을 내보내는 .dll)만 고른다
   (플러그인이 아닌 .dll은 빠진다). 설치 프로그램이 자기를 다시 띄우고 먼저 끝나도(Inno의 setup.tmp) C: 드라이브가
   조용해질 때까지 기다린다.
5. 플러그인은 **설치된 자리에서 그대로 연다** (옆의 자료 파일·레지스트리를 쓰게). 자리는 `installed-locations.txt`에
   기억하고 Windows 런타임이 늘 검사한다. 목록에서 '빼기'는 기억만 지운다.

32비트 설치 프로그램(Inno·NSIS의 기본)은 Wine의 WoW64가 필요하다 (런타임 묶음의 x86 길). 계정 로그인·온라인 인증이
필요한 설치 관리자(iLok, Native Access 등)는 끝까지 갈 수 없다.
`--selftest`가 `tests/installers`의 NSIS·MSI·zip SFX 시험 파일(`tools/make_installer_fixtures.sh`로 만듦)로
판별·풀기·Wine에서 실제 설치·찾기·기억까지 확인한다.

### LV2

브리지 호스트가 LV2 묶음(.lv2)도 연다 (`JUCE_PLUGINHOST_LV2=1`, JUCE에 든 lilv). 앱은 묶음 경로를 넘기고 호스트가
묶음을 읽은 뒤 이름으로 고른다. 리눅스 기본 폴더(`~/.lv2`, `/usr/lib/lv2`)와 Wine의 `Common Files/LV2`를 검사한다.
CLAP은 JUCE에 호스팅이 없어 아직 못 연다.

### PC 브리지 (iLok·Native Access·Waves 같은 복사 방지 플러그인)

PACE/iLok, NI·Waves의 인증은 폰이나 Wine 안에서 돌지 않게 만들어져 있고, 그것을 우회하는 것은 크랙이라 하지 않는다.
대신 **그 플러그인이 정상으로 도는 PC에서 돌리고 폰은 소리만 받는다** (`bridge/NetFrames.h`):

- PC: `PocketDAWBridge`(Windows는 `.exe`를 두 번 눌러)를 켜면 서버 창에 주소와 **6자리 짝짓기 코드**가 나온다.
  서버는 PC의 VST3·VST2 폴더를 (플러그인마다 따로 띄워) 검사해 목록을 만든다.
- 폰: 브라우저 → `PC 브리지 연결…`에서 `찾기`(UDP 47801) → 코드 → `연결`. PC 플러그인이 브라우저의 브리지 목록에 들어온다.
- 플러그인을 넣으면 서버가 그 플러그인만 맡는 호스트 프로세스를 띄우고(죽어도 서버·DAW는 산다), 폰이 그 호스트에 직접 붙는다:
  제어는 기존 브리지 메시지 그대로(TCP), 오디오는 블록마다 요청/응답 프레임(TCP).
- **지연 버퍼**: 폰은 응답을 정해진 만큼(기본 40ms, 20~300ms) 늦게 꺼내 쓰고, 그만큼을 플러그인 지연으로 알려 DAW가 재생을 맞춘다.
  늦게 온 블록은 그 트랙만 잠깐 조용해진다. 내보내기는 응답을 기다려서 빠짐없이 받는다. 손으로 칠 때는 그만큼 늦게 들린다.
- 플러그인 화면은 PC 화면에 뜬다. 폰에서는 간단히·파라미터 보기로 만진다.
- 보안: 코드가 맞는 연결만 받고, 호스트는 서버가 검사한 목록에 있는 플러그인만 연다(폰이 아무 파일이나 열게 하지 못한다).
  같은 Wi-Fi 안에서 쓰는 것을 전제로 한다 (암호화 없음).
- `--selftest`가 같은 기계에 서버를 띄워 짝짓기(틀린 코드 거절)·목록·로딩·소리·목록 밖 파일 거절까지 확인한다.

### VST2

브리지 호스트(PocketDAWBridge)가 VST2도 연다 (`JUCE_PLUGINHOST_VST=1`). Steinberg VST2 SDK는 재배포할 수 없고
GPL과 맞지 않으므로, 역공학으로 만든 **FST** 헤더(GPL-3, 우리와 같은 라이선스)를 `third_party/fst`에 넣었다.
JUCE에 맞추려고 바꾼 점은 `third_party/fst/POCKETDAW_CHANGES.md`. `--selftest`가 FST로 만든 시험 신스(PDTestVst2.so)를
브리지로 검사·로딩·렌더링까지 확인한다 (valgrind 깨끗). Windows용 브리지(.exe)도 같은 설정으로 빌드되므로,
런타임 묶음을 새로 받으면 Windows VST2 .dll이 Wine 안에서 열린다.
대안 헤더: Xaymar/vst2sdk(BSD-3, 이름 체계가 달라 JUCE에 바로 맞지 않음), VeSTige(GPL-2+).

### 조사한 오픈소스와 쓸 곳

| 프로젝트 | 라이선스 | 무엇 | PocketDAW에 쓸 곳 |
|---|---|---|---|
| Wine 10/11 | LGPL | ARM64EC·x86-64 에뮬레이션 인터페이스 (Wine 코드는 네이티브, 플러그인의 x64 코드만 에뮬레이션) | Windows x64 플러그인을 Box64로 Wine 전체를 돌리는 지금 방식보다 빠르게 |
| Hangover 11 | LGPL | Wine + FEX/Box64 묶음 (`libarm64ecfex.dll` x64, `wowbox64.dll`·`libwow64fex.dll` x86) | 런타임 묶음의 기반 (안드로이드용은 glibc 층 위에 올려야 함) |
| FEX-Emu | MIT | x86/x86-64 → arm64 번역 (ARM64EC 모듈) | x64 플러그인 코드 번역 |
| Box64 | MIT | x86-64 리눅스 → arm64 (지금 런타임) | Linux x64 플러그인, Wine x64 |
| yabridge | GPL-3 | 리눅스 DAW용 Windows VST2/VST3/CLAP 브리지 | 설계 참고: 플러그인 그룹(한 Wine 프로세스에 여러 플러그인 → 메모리·시작 시간 절약), 공유 메모리 오디오, 편집기 창 처리 |
| FST | GPL-3 | VST2 호환 헤더 | **넣음** (브리지 호스트 VST2) |
| Termux glibc / glibc-runner | LGPL(glibc) | 안드로이드에서 glibc 바이너리를 proot 없이 실행 (ld.so 직접 실행·patchelf) | Linux aarch64 플러그인용 런타임, Hangover 층 |
| Winlator | GPL-3 | 안드로이드용 Wine+Box64 앱 (자체 X 서버) | X 서버·입력 처리 참고 (플러그인 화면) |

### 모바일에서 빠르게

- 브리지 프로세스를 큰 코어에 붙이고(오디오 스레드와 같은 방식), 블록은 공유 메모리로 주고받는다 (지금 구조).
- 에뮬레이션 플러그인이 여러 개면 한 Wine 프로세스에 묶는다 (yabridge의 플러그인 그룹처럼) — 다음 단계.
- 무거운 에뮬레이션 신스는 오디오로 굳히기(freeze/bounce)를 권한다.
- 플러그인 화면이 없어도 파라미터 보기·간단히 보기로 쓸 수 있게 한다 (지금 구조).
