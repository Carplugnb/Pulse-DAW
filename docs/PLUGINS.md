# 서드파티 가상악기 지원 검토 (2026-12)

목표: 안드로이드(arm64)에서 PC DAW처럼 Serum·Vital 같은 상용·무료 VST/VST3 악기를 쓰기.

## 결론 먼저

| 길 | 소리 | 플러그인 화면 | 라이선스 인증 | 지연·성능 | 판단 |
|---|---|---|---|---|---|
| **A. 내장 포팅** (오픈소스를 앱 안에 컴파일) | 네이티브 | 그대로 | 해당 없음 | 최고 | **주력.** Dexed·OB-Xf·Vial 완료. Surge XT·setBfree·mda ePiano·Sfizz 다음 |
| **B. Wine + Box64 브리지** (Windows VST3를 별도 프로세스) | 에뮬레이션(x86→arm) | 앱 안 X 서버가 있어야 함 (지금 없음) | 시리얼·오프라인 방식은 대체로 됨, iLok 안 됨 | 무거운 신스는 부담 | **실험 유지.** "되는 플러그인 목록"을 만들어 가며 넓힘 |
| **C. AAP** (Audio Plugins For Android) | 네이티브(다른 앱) | 따로 | 해당 없음 | 프로세스 사이 지연 | **호스트 지원 추가 검토.** 생태계가 아직 작음 |
| **D. PC 브리지** (PC에서 돌리고 네트워크로 소리) | PC | PC 화면 | PC 그대로 | 네트워크 지연 | **나중.** 인증이 까다로운 플러그인(iLok 등)의 유일한 길 |

"PC와 똑같이 아무 VST나"는 지금 기술로 약속할 수 없다. 현실적인 그림은 **A로 기본 악기를 PC급으로 채우고**,
**B로 인증이 단순한 x86 플러그인을 하나씩 검증**하고, 나머지는 **D**로 보내는 것이다.

## B. Wine + Box64 — 막히는 지점 네 가지

1. **화면(GUI)**: Wine은 X11(또는 Wayland) 화면 서버에 창을 그린다. 안드로이드에는 없다.
   Winlator는 앱 안에 자체 X 서버를 넣어 해결했다. PocketDAW도 같은 길이 필요하다:
   앱 안 작은 X 서버(또는 Wine의 화면을 메모리로 받아 우리 플러그인 영역에 그리는 방식)를 만들고 터치를 마우스로 넘긴다.
   → 이게 없으면 **인증 창·프리셋 화면을 못 띄운다**. 우선순위 1.
2. **JUCE 8 이후 플러그인의 Direct2D**: 최근 JUCE 8로 만든 플러그인은 Wine이 아직 지원하지 않는 Direct2D 1.3을 써서
   리눅스 yabridge에서도 화면이 안 나오는 사례가 보고됐다. 우리 문제가 아니라 Wine 쪽 문제라 따라가며 확인해야 한다.
3. **인증**: Serum(시리얼 파일 방식)은 yabridge에서 잘 돈다는 개발사 쪽 글이 있다. 반면 iLok은 소프트웨어 인증도
   Wine에서 깨진다는 버그가 열려 있고, USB 동글은 Wine이 USB를 넘기지 못해 안 된다.
   Native Access·Arturia·Waves 같은 전용 설치·인증 프로그램도 대부분 막힌다. → 플러그인마다 호환표를 만든다.
4. **성능**: Box64가 x86_64를 arm64로 번역한다(Winlator의 기반). 가벼운 이펙트는 충분하지만 Serum급 웨이브테이블
   신스 여러 대는 버퍼를 키워야 할 수 있다. 스냅드래곤 8 계열 큰 코어에 브리지 프로세스를 붙이고 측정해야 안다.

지금 상태: 브리지(프로토콜·공유 메모리·호스트)는 데스크톱에서 자동 테스트로 동작한다. 안드로이드용 런타임 묶음
(Box64 glibc + Wine amd64)은 만들어지고 qemu에서 실행까지 확인했지만 **실기기 검증 전**이고, 화면은 위 1번 때문에 안 뜬다.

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
| Studio Strings / Horns / Bass | Sfizz + 무료 라이선스 오케스트라 샘플(VSCO 2 CE: CC0) | 예정 |
| Drum Synth | 자체 드럼 신스 (단순 합성) | 예정 |

샘플 라이브러리는 라이선스가 깨끗한 것(CC0·CC BY)만 넣고, 앱과 별도로 내려받게 해 APK 크기를 지킨다.
