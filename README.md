# PocketDAW (가칭)

안드로이드(aarch64)에서 PC DAW 수준의 작곡 환경을 목표로 하는 DAW.
아이패드 Logic Pro처럼 위에는 트랙, 아래에는 에디터·믹서·건반을 두고, 터치와 키보드·마우스를 같은 수준으로 지원한다.

- 엔진: [Tracktion Engine](https://github.com/Tracktion/tracktion_engine) (Waveform DAW의 엔진)
- UI·플랫폼: JUCE 9, C++20
- 글꼴: Pretendard (SIL OFL 1.1), 포인트 컬러 `#f1055a`
- 라이선스: GPL-3.0-or-later (아래 "라이선스" 참고)

## v0.3에 들어 있는 것

- **멀티 트랙**: 악기 트랙 추가·삭제, 이름 바꾸기, 뮤트·솔로·볼륨, 트랙마다 내장 신스(4OSC) 프리셋 5종(Bass, Lead, Pad, Keys, Pluck)
- **어레인지 화면**: 클립 만들기·이동(다른 트랙으로도)·길이 조절·복제·삭제, 눈금자로 재생 위치와 루프 구간 지정
- **아래 패널** (손잡이를 끌어 높이 조절)
  - 에디터: 선택한 클립의 피아노롤
  - 믹서: 트랙별 페이더·팬·뮤트·솔로·레벨 미터 + 마스터
  - 건반: 화면 건반 (멀티 터치, 옥타브 이동)
- **트랜스포트**: 재생·정지, 루프, 메트로놈, 템포(LCD에서 끌거나 두 번 눌러 입력)
- **프로젝트**: 앱 전용 폴더에 자동 저장(15초마다·앱이 백그라운드로 갈 때·종료할 때), 목록·열기·새 이름으로 저장·삭제, WAV 내보내기
- **외부 MIDI 건반**: USB·블루투스 MIDI 입력이 선택한 트랙으로 자동 연결 (꽂았다 빼도 다시 연결)
- **화면 크기 대응**: 폰 세로(상단 바 두 줄), 폰 가로(얇은 상단 바), 태블릿, 데스크톱
- **되돌리기**: 모든 편집이 되돌리기/다시 실행 대상

## 조작

| 동작 | 키보드·마우스 | 터치 |
|---|---|---|
| 클립 만들기 | 빈 레인 더블클릭 | 빈 레인 두 번 탭 |
| 클립 이동 / 길이 | 드래그 / 오른쪽 끝 드래그 | 같음 |
| 클립 메뉴 (열기·복제·삭제) | 우클릭 | 길게 누르기 |
| 에디터에서 열기 | 클립 더블클릭, E | 클립 두 번 탭 |
| 노트 추가 | 빈 곳 클릭 (끌면 길이) | 빈 곳 탭 |
| 노트 이동 / 길이 | 드래그 / 오른쪽 끝 드래그 | 같음 (잡는 범위가 더 넓음) |
| 노트 삭제 | 우클릭, Delete | 길게 누르기 |
| 화면 이동 | 휠, Shift+휠 | 빈 곳 드래그, 두 손가락 드래그 |
| 확대 | Ctrl+휠 (가로), Alt+휠 (세로) | 핀치 (가로·세로 따로) |
| 재생 / 처음으로 | Space / Enter | ▶ / ■ |
| 루프 구간 | 눈금자 드래그, C로 켜고 끄기 | 눈금자 드래그 |
| 메트로놈 | K | 메트로놈 버튼 |
| 에디터 / 믹서 / 건반 | E / X / P | 상단 바 오른쪽 버튼 |
| 되돌리기 / 다시 실행 | Ctrl+Z / Ctrl+Shift+Z | 상단 바 버튼 |
| 복제 / 전체 선택 | Ctrl+D / Ctrl+A | 클립은 메뉴에서 |
| 음·클립 옮기기 | 방향키, Shift+↑↓ (옥타브) | |
| 저장 / 프로젝트 창 | Ctrl+S / Ctrl+O | ☰ 버튼 |
| 뒤로 | Esc 대신 안드로이드 뒤로 가기: 프로젝트 창 → 아래 패널 순서로 닫음 | |

Delete·Ctrl+D·방향키는 마지막으로 만진 영역(트랙 화면 또는 에디터)에 적용된다.

## 빌드: PC (개발은 여기서 먼저)

CMake 3.22 이상과 C++20 컴파일러가 필요하다. Tracktion Engine과 JUCE는 자동으로 내려받는다.
엔진이 커서 첫 빌드는 오래 걸린다.

```
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

이미 받아 둔 엔진이 있으면 `-DTRACKTION_DIR=경로`를 붙인다 (`modules/juce`까지 들어 있어야 함).

## 자동 테스트

```
build/PocketDAW_artefacts/Release/PocketDAW --selftest   # 엔진·프로젝트 (53개 항목)
build/PocketDAW_artefacts/Release/PocketDAW --uitest     # 화면 조작 (45개 항목) + 화면 크기별 캡처
```

- `--selftest`: 데모 렌더링(길이·음량·박자마다 소리), 뮤트·솔로, 프리셋, 클립 편집과 되돌리기, 템포 변경,
  저장·불러오기(한글 이름 포함), 종료 시 자동 저장을 확인한다.
- `--uitest`: 마우스·터치(탭, 길게 누르기, 드래그, 핀치)·키보드 조작을 흉내 내서 결과를 확인하고,
  데스크톱·태블릿·폰 크기의 화면을 `uitest-output/` 에 PNG로 남긴다.
  상단 바 버튼이 겹치거나 화면 밖으로 나가는지도 검사한다.

둘 다 성공하면 종료 코드 0. 리눅스에서는 화면이 없으면 `xvfb-run` 으로 돌린다.

## 빌드: 안드로이드

JUCE의 CMake는 안드로이드를 지원하지 않아서 Projucer로 내보낸다.

1. 이 폴더 **옆에** tracktion_engine을 받는다. JUCE 서브모듈 주소가 SSH라서 https로 바꿔 받는다.
   ```
   git clone https://github.com/Tracktion/tracktion_engine.git
   cd tracktion_engine
   git checkout a0d03c5d7f2c6c24c7c25f6e8ead39e7cccf2d99
   git config submodule.modules/juce.url https://github.com/juce-framework/JUCE.git
   git submodule update --init modules/juce
   ```
2. `tracktion_engine/modules/juce/extras/Projucer`를 빌드해서 `PocketDAW.jucer`를 열고 저장한다. `Builds/Android`가 생긴다.
3. Android Studio로 `Builds/Android`를 열고 폰에 설치한다. (최소 Android 8.0, Release는 arm64-v8a, 오디오는 Oboe)

아직 실기기에서 빌드해 보지 않았다. Tracktion Engine은 안드로이드를 지원 플랫폼으로 적어 두었지만
주력 플랫폼은 아니라서 첫 빌드에서 손볼 곳이 나올 수 있다.

## 폴더 구조

```
src/
  Main.cpp                  앱 시작, --selftest / --uitest, 안드로이드 수명주기(백그라운드 시 저장, 뒤로 가기)
  engine/Session.*          Tracktion Engine(Engine + Edit)을 감싼 층: 트랙·클립·트랜스포트·저장·프리셋·미터
  input/Actions.h           Action 목록과 단축키 테이블 (Logic Pro 키 배치)
  input/PointerInput.h      마우스·터치·펜 → 공통 제스처 (길게 누르기, 핀치, 휠)
  ui/MainComponent.*        전체 배치: 상단 바 / 트랙 / 아래 패널, 단축키 분배
  ui/ControlBar.h           상단 바와 LCD
  ui/ArrangeView.*          트랙 헤더 + 클립 레인 + 눈금자
  ui/PianoRoll.*            피아노롤
  ui/MixerView.*            믹서
  ui/KeyboardPanel.h        화면 건반
  ui/ProjectBrowser.h       프로젝트 창
  ui/Theme.* / Icons.h      색·글꼴·버튼 모양, 아이콘
  tests/                    자동 테스트
resources/fonts/            Pretendard 글꼴과 라이선스
```

## 설계 메모

- 화면은 Edit 안의 객체 포인터를 오래 들고 있지 않는다. 되돌리기를 하면 객체가 새로 만들어질 수 있어서
  선택·드래그·트랙 헤더는 전부 `EditItemID`로 기억하고 쓸 때마다 다시 찾는다.
- 클립을 끄는 동안에는 모델을 바꾸지 않고 그림자만 그리다가, 손을 뗄 때 한 번에 반영한다
  (되돌리기 한 번으로 돌아가고, 재생 그래프를 매 프레임 다시 만들지 않음).
- 신스 파라미터는 저장값과 실제 파라미터를 함께 바꾼다. 저장값만 바꾸면 소리에 늦게 반영된다.
- 믹스 내보내기는 뮤트·솔로를 지키는 렌더 방식을 쓴다 (트랙을 지정하는 방식은 스템용이라 뮤트를 풀어 버림).

## 플러그인 계획

1. **내장 포팅**: 오픈소스 신스(Surge XT, Vital, Dexed 등)를 앱 안에 직접 컴파일해 넣는다. 에뮬레이션 없음.
2. **호환성 레이어**: Wine + FEX/Box64로 Windows VST3를 별도 프로세스에서 돌리고 공유 메모리로 오디오를 주고받는다 (yabridge 방식).
3. **PC 브리지**: 위 둘로 안 되는 플러그인은 PC에서 돌리고 네트워크로 연결한다.

## 로드맵

1. ~~아이패드 Logic Pro식 화면, 멀티 트랙, 프로젝트 저장~~ (v0.3)
2. 안드로이드 실기기 빌드와 레이턴시 튜닝
3. 오디오 트랙·녹음, 오토메이션, 이펙트 (엔진에 이미 있음, UI만 붙이면 됨)
4. 오픈소스 신스 내장
5. Wine 브리지
6. PC 브리지

## 라이선스

이 저장소의 코드는 GPL-3.0-or-later다 (`LICENSE`).
Tracktion Engine은 GPLv3, JUCE는 AGPLv3로 가져다 쓰므로, 빌드한 앱을 배포할 때는
전체 소스를 같은 조건으로 공개해야 한다. JUCE가 AGPL이라 네트워크로 서비스하는 경우에도
소스 공개 의무가 생긴다는 점이 일반 GPL과 다르다.
Pretendard 글꼴은 SIL Open Font License 1.1이다 (`resources/fonts/OFL-Pretendard.txt`).
