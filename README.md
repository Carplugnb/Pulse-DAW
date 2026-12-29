# Pulse (코드 이름 PocketDAW)

<img src="resources/icon/pulse-512.png" width="96" alt="Pulse 아이콘">

by Semanti Labs. 화면에 보이는 이름은 Pulse이고, 저장소·패키지·데이터 폴더 이름은 PocketDAW를 그대로 쓴다.

안드로이드(aarch64)에서 PC DAW 수준의 작곡 환경을 목표로 하는 DAW.
위에는 트랙, 아래에는 에디터·믹서·건반을 두고, 터치와 키보드·마우스를 같은 수준으로 지원한다.

- 엔진: [Tracktion Engine](https://github.com/Tracktion/tracktion_engine) (Waveform DAW의 엔진)
- UI·플랫폼: JUCE 9, C++20
- 글꼴: Google Sans Flex, Pretendard(한글) (모두 SIL OFL 1.1)
- 라이선스: GPL-3.0-or-later (아래 "라이선스" 참고)
- 앱 두 가지: **Pulse** (GPL 부품이 없는 본판, 릴리스 `pulse-latest`) 와 **Pulse 공개판** (VitaRM · Dexed · OB-Xf 와 Windows 플러그인까지, 릴리스 `android-latest`).
  둘은 함께 깔린다: [docs/EDITIONS.md](docs/EDITIONS.md)

## 화면 구성

```
┌ 컨트롤 막대: 프로젝트 · 되돌리기 | 처음으로 · 정지 · 재생 · LCD(위치·템포) · 루프 · 메트로놈 | 설정 ┐
│ [브라우저/인스펙터] │ Tracks 영역: 메뉴 막대(+ · Trim/Split · Select/Copy · Snap) + 트랙       │
│                     ├─ 손잡이: 끌어서 높이, 톡 = 최대화, 끝까지 내리면 닫기 ─────────────────┤
│                     │ 아래 영역: 에디터 · 플러그인 · 믹서 · 건반 중 하나                        │
└ 보기 막대: 브라우저 · 인스펙터 | 에디터 · 플러그인 · 믹서 · 건반 (두 번 탭 = 다 닫기, 위로 끌기 = 건반) ┘
```

화면 모양: 어두운 회색 바탕, 트랙 색 리전(머리줄 + 어두운 노트 선),
노란 사이클, 흰 재생선, 파란 뮤트·노란 솔로, 세기에 따라 색이 바뀌는 피아노롤 노트(보라→초록→노랑→빨강),
켜진 버튼은 밝은 회색. 글꼴은 Pretendard.

기본 화면은 **Material 3**(구글 기본 앱과 같은 디자인 언어)이고, 안드로이드 12 이상에서는 배경화면 색(Material You)을 따른다.


## 들어 있는 기능 (v0.13)

- **Tracks 영역**: 악기 트랙 추가·삭제·이름·색, 뮤트·솔로·볼륨, 클립 만들기·이동(다른 트랙으로도)·길이·복제·삭제
  - 편집 모드 **Trim**(기본)·**Split**(누른 자리에서 자르기), 보조 버튼 **Select**(여러 개 고르기)·**Copy**(끌면 복사)
  - 보조 버튼: 톡 = 켜고 끄기, 누른 채 다른 손가락으로 편집 = 그동안만 켜짐
  - Snap(자동·마디·박·1/8·1/16), 눈금자 톡 = 이동, 끌기 = 루프 구간, **두 번 톡 = 거기서 재생/정지**
- **피아노롤** (에디터): 모드 **Trim·Pencil·Brush·Velocity**, 보조 버튼 Select·Copy, Snap(1/4~1/32, 셋잇단), Q(퀀타이즈)
  - Trim: 노트 이동·길이(앞·뒤 끝), 꾹 누르면 소리 듣기, 선택된 노트를 다시 톡 = 바로가기 메뉴
  - Pencil: 톡 = 추가(끌면 길이), 노트 톡 = 삭제 / Brush: 문질러서 칠하기, 꾹 = 삭제 / Velocity: 위아래로 끌기
  - 마우스: 빈 곳 끌기 = 사각형 선택, 더블클릭·Ctrl+클릭 = 추가, 우클릭 = 메뉴, Shift = Select, Alt = Copy
  - 클립을 열면 클립 길이에 맞게 자동 확대, 자체 눈금자·루프·재생 위치
- **플러그인 영역**: 트랙의 악기와 이펙트를 타일로(켜기/끄기, 주요 노브, 순서 바꾸기, 빼기, 프리셋)
  - 타일 이름을 톡 하거나 '화면'·'편집'을 누르면 **아래 영역 안에** 플러그인 화면이 붙어서 뜬다.
    위의 트랙·재생은 그대로 쓰고, 머리줄에서 뒤로 · 프리셋(◀ ▶) · 켜기/끄기 · 자체 화면↔파라미터 · 크게 보기
  - 크기를 바꿀 수 있는 화면(VitaRM·OB-Xf)은 그 크기로 다시 그리고, 아닌 것(Dexed)은 비율을 지켜 맞춘다
- **터치·속도**: 재생 위치가 움직일 때는 그 줄만 다시 그리고, 미터·헤더·스트립은 바뀐 때만 그린다.
  안드로이드는 앱 화면을 GPU(OpenGL)로 그린다 (설정 ⚙에서 끌 수 있음). OpenGL로 그리는 플러그인 화면(VitaRM)이
  보이는 동안만 소프트웨어로 돌아간다 (두 OpenGL 화면이 겹치지 않게). 트랙 헤더를 위아래로 밀면 스크롤,
  피아노롤 빈 곳 두 번 톡 = 음 넣기, 슬라이더는 손가락이 스쳐도 값이 튀지 않음, 재생 단추는 누르는 순간 반응
- **브라우저**: 악기(4OSC 프리셋 5종 + 오픈소스 신스, 탭 = 지금 트랙에 / + = 새 트랙) · 이펙트 35종(분야별)
- **플러그인 받기**: .vst3 · VST2 .dll · LV2 · .zip, 그리고 **설치 프로그램(.exe · .msi)**. 설치 프로그램은 종류(Inno·NSIS·MSI·
  InstallShield·WiX)를 알아내 풀 수 있으면 풀고, 아니면 Wine 런타임 안에서 창 없이 설치한 뒤 새 플러그인을 찾아 그 자리에서 연다.
- **PC 브리지**: iLok·Native Access·Waves처럼 폰에서 못 도는 플러그인은 PC에서 돌린다. PC에서 PocketDAWBridge를 켜고
  폰에서 찾기 → 6자리 코드 → 연결하면 PC 플러그인이 브라우저에 들어오고, 같은 Wi-Fi로 건반·노브를 보내고 소리를 받는다.
- **샘플**: 브라우저의 샘플 탭. 기기 파일·zip 팩을 앱의 `Samples/`로 가져오고, 이름에서 카테고리·BPM·키를 읽어
  찾기·분류한다. 톡 = 미리 듣기(템포 맞춤 켜면 곡 템포로 늘여 들려줌), + = 재생 헤드 위치에 넣기(루프는 자동 템포)
- **VST3 브리지**: 플러그인을 별도 프로세스(PocketDAWBridge)에서 띄우고 공유 메모리로 오디오를 주고받는다.
  브라우저에서 폴더를 검사하면 찾은 VST3로 트랙·악기·이펙트를 넣을 수 있고, 파라미터·프로그램·상태 저장·
  플러그인 자체 창이 된다. 플러그인이 죽어도 DAW는 살아 있고 그 트랙만 조용해진다. 아래 "플러그인 브리지" 참고
- **내장 오픈소스 신스** (VST3로 따로 빌드하지 않고 앱 안에 컴파일해서 arm64에서 바로 돈다, 자체 화면 그대로)
  - **Dexed** (DX7 FM 신스, GPLv3) — 프리셋 32개, 파라미터 184개 전부 엔진에 연결
  - **OB-Xf** (OB-X 계열 가상 아날로그, Surge Synth Team, GPLv3) — 공장 패치 621개를 폴더별 메뉴로
  - **VitaRM** (Vital 소스로 만든 스펙트럼 웨이브테이블 신스, GPLv3) — OpenGL 화면 그대로, PocketDAW 기본 프리셋 6개 +
    VitaRM 데이터 폴더의 `.vital` 프리셋. Vital 무료판 공장 프리셋은 재배포가 안 돼서 들어 있지 않다.
    안드로이드에서는 VitaRM 화면 안의 파일 열기·저장 창은 아직 쓸 수 없다 (모달 창이 없어서)
  - **mda** (Paul Kellett, JUCE 이식 M.I. Hollemans, MIT) — EPiano(로즈), Piano, JX10(아날로그 폴리), DX10(FM).
    가볍고 프리셋이 들어 있다 (8·8·52·32개)
- **Pulse Wave** (내장 악기, 직접 만든 웨이브테이블 신스): 표 43가지(또는 가져온 파형), 겹 16개, 비틀기 9가지, 필터 11가지, 엔벨로프 셋, 그리는 LFO 넷,
  매크로 넷, 이펙트 줄. 위에서 LFO 를 고르면 모든 노브가 '그것이 흔드는 양' 이 되고, 필터 · 엔벨로프 · LFO 그림은 손가락으로 만진다.
  프리셋 97개 (`src/plugins/wave/`, 프리셋은 `tools/sounds/wave.py`)
- **Pulse Sounds** (내장 악기): 피아노 · 일렉 피아노 · 오르간 · 베이스 · 기타 · 현악 · 금관 · 목관 · 말렛 · 세계 악기 · 신스 98가지. 녹음한 악기 묶음 27개와
  직접 만든 톤휠 오르간 · 신스 엔진. 소리마다 필요한 손잡이만, 주법(스타카토 · 피치카토 …)은 노트마다 고를 수 있다. 출처와 다시 만드는 법은 [docs/SOUNDS.md](docs/SOUNDS.md)
- **Pulse Drums** (내장 악기): 녹음한 드럼 킷 셋(스튜디오 · 빈티지 · 재즈)과 전자 킷 넷(808 · 트랩 · 하우스 · 로파이), 모든 킷이 함께 쓰는
  타악기 27가지. 세기 층 · 번갈아 치기 · 하이햇 끊기 · 방 마이크('방 울림'). 소리는 CC0 · CC BY 녹음을 다듬은 것과 직접 합성한 것이고
  (`docs/SOUNDS.md`, `tools/sounds/`), 앱에 들어 있다(약 18MB). 드럼 트랙에서는 피아노 롤 · 스텝 · 패드에 드럼 이름이 보인다
- **AI 와 만들기** (`src/ai/`): 곡 옆의 대화창에서 ChatGPT(요금제로 로그인) · Gemini · Claude 에게 말로 부탁하면 열어 둔 곡을 읽고 고친다. 도구 26개, 부탁한 일은 한 번에 되돌린다.
  Claude 앱 같은 다른 AI 앱에서 MCP 로 부를 수도 있다. 잇기 전에는 꺼져 있다. 쓰는 법 · 안전 · 중계 서버는 [docs/AI.md](docs/AI.md)
- **따라 하기** (`src/ui/Guide.cpp`): 첫 화면이나 설정에서 고르면 화면의 진짜 단추를 가리키며 한 걸음씩. 사용자가 하면 저절로 넘어가고 '대신 해 줘' 도 있다
- **Pulse Orchestra** (내장 악기, sfizz BSD-2): VSCO 2 CE(CC0)·Virtual Playing Orchestra 같은 SFZ 오케스트라 라이브러리로
  현악·목관·금관을 연주한다. 라이브러리는 앱에 넣지 않고 악기 화면에서 받거나(VSCO, GitHub) zip을 가져온다(VPO·기타 SFZ).
  주법별 SFZ 파일을 한 악기로 묶어 **노트마다 주법**을 고른다: 피아노롤에서 노트를 고르고
  메뉴 막대의 **주법** 단추나 노트 메뉴 → 주법. 새로 찍는 노트와 건반 연주는 지금 고른 주법을 쓰고, 노트 안에 짧은 이름(Stac·Pizz)이 보인다.
  라이선스 고지는 악기 화면의 '고지'와 `docs/INSTRUMENT_NOTICES.md`
- **Stem Separator** (오디오 리전을 길게 → Stem Separator): 노래를 보컬 · 드럼 · 베이스 · 나머지로 나눠 원래 트랙 아래 새 트랙들에
  놓는다 (리전 설정은 원래와 같게, 원래 리전은 음소거, 되돌리기 한 번). 기기 안에서만 도는 AI 모델 Spleeter 4stems(MIT, Deezer)를
  C++ 로 직접 돌린다 (추론 라이브러리 없음). 모델(약 80MB)은 저장소에 넣지 않고 CI 가 `tools/fetch_stem_model.sh` 로 받아
  APK 에셋에 넣는다. Spleeter 와 달리 11kHz 위도 나눠서 넷을 더하면 원래 소리가 된다
- **MIDI 녹음** (녹음 단추 · R): 선택한 트랙에 화면 건반·외부 MIDI 건반으로 친 것을 녹음. 녹음 중엔 빨간 리전이 자라며
  노트가 보이고, 멈추면 마디 단위 클립이 된다. 루프를 켜면 돌 때마다 같은 구간에 겹쳐 쌓인다(오버더브). 되돌리기 한 번
- **가져오기** (트랙 + → 파일, 첫 화면의 '파일로 시작', 프로젝트 창): 무엇이든 한 번에, 여러 개도 고른다. 오디오(WAV·AIFF·FLAC·OGG·MP3),
  휴대폰 음성 녹음·동영상의 소리(M4A·AAC·MP4·AMR…, 휴대폰의 코덱으로 푼다), MIDI(트랙·채널마다 악기 트랙, 빈 프로젝트면 템포도),
  다른 DAW의 곡(DAWproject)과 LMMS. 오디오는 프로젝트의 `<이름>_Audio` 폴더에 WAV로 두고 저마다 새 트랙에 파형 리전으로 놓는다
- **다른 DAW와 주고받기 (DAWproject)**: 트랙 순서·폴더(묶음)·색·볼륨·팬·뮤트, 템포·박자 변화와 마커, 볼륨·팬 오토메이션, 되풀이와 리전 속의 리전,
  박자에 맞춰 늘인 오디오(맞춤점마다 나눠서)·페이드까지 읽고 쓴다. Vital·Dexed·OB-Xf로 만든 트랙은 앱 안의 같은 신스에 저장된 소리 그대로 옮기고,
  없는 악기는 비슷한 순정 소리로 바꾼 뒤 무엇을 바꿨는지 알려 준다 (`src/engine/DawProject.*`, `DawProjectImport.cpp`)
- **내보내기**: 곡 전체·루프 구간·트랙별을 WAV·M4A·FLAC·OGG·AIFF로, 클립 하나나 곡을 MIDI로, 다른 DAW용(DAWproject·Reaper)으로.
  뒤에서 만들고(진행 카드, 취소), 안드로이드 10+ 는 음악 폴더에 저장한 다음 메신저 등으로 바로 공유한다
- **트랙 추가** (+): 녹음·드럼·파일·밴드 큰 칸과 갈래별 소리. 최근에 쓴 소리가 먼저 나온다. '밴드 → 모두 한꺼번에' 는 드러머·베이스·건반을 코드와 함께 넣는다
- **믹스**: 직접 만든 이펙트 여섯(Pulse EQ · Comp · Shape · Delay · Motion · Drive)과, 쓰임새를 고르면 한 번에 들어가는 세트 35가지. 셈과 화면은 [docs/MIX.md](docs/MIX.md)
- **오디오 장치**: 버퍼를 때에 맞게 저절로 고르고, 꽂고 빼는 것을 바로 알아차린다 ([docs/AUDIO.md](docs/AUDIO.md))
- **새로워진 점**: 새 판으로 바꾸고 처음 켜면 한 번 권하고, 설정 → 정보에서 언제든 본다. `docs/RELEASE_NOTES.md` 를 그대로 보여 준다
- **빠르기**: LCD 의 빠르기를 좌우로 끌거나, 톡 해서 적고(소수도), 하나씩 올리고 내리고, 절반·두 배로, 박자에 맞춰 두드려 잰다 (`src/ui/TempoPad.h`).
  곡 중간에 빠르기가 바뀌는 곡에서는 재생 위치에 걸린 것이 바뀐다
- **다른 기기와 맞추기**: Ableton Link 로 같은 Wi-Fi 의 로직·라이브·다른 앱과 빠르기·박자·재생을 맞춘다 (박자표 메뉴나 설정 → 재생).
  시작은 다음 마디의 그 오디오 블록에서 놓고, 재생 중에는 실제로 들리는 때를 견주어 0.4% 안에서 붙어 간다 (`src/engine/LinkSync.h`)
- **편집**: 클립 복사·잘라내기·붙여넣기(Ctrl+C/X/V, 재생 위치에), 클립 이름 바꾸기, 트랙 복제·위아래로 옮기기
- **인스펙터**: 트랙 이름·색·볼륨·팬, 클립 정보·음 옮기기(±1, ±12)·길이 조절, 오디오 클립은 게인(±1, ±6 dB)
- **화면 비율**: 폰(20:9·좁은 폰·접는 폰 바깥), 접는 폰 안쪽, 4:3·3:2·16:10 태블릿, 화면 분할, 작은 창, 16:9, 21:9를
  자동 시험으로 확인한다. 폰 가로처럼 낮고 넓은 화면에서는 보기 막대가 왼쪽 세로 레일로 옮겨 위아래 공간을 넓힌다
- **믹서**: 트랙별 페이더·팬·뮤트·솔로·레벨 미터 + 마스터 / **건반**: 화면 건반(멀티 터치)
- **내장 이펙트 53종** (전부 앱 안에 컴파일, arm64에서 에뮬레이션 없음)
  - Tracktion: EQ, Low/High Pass, Compressor, Reverb, Delay, Chorus, Phaser, Pitch Shift
  - Airwindows(MIT): EQ, Highpass 2, Air, Bass Kit, Pressure 4, ButterComp 2, VariMu, DeEss, PocketVerbs,
    Nonlinear Space, Tape Delay, StarChild, Chorus Ensemble, Tremolo, Vibrato, Wider, Density, Purest Drive,
    Drive, Mojo, Spiral 2, DeRez 2, ToTape 5, IronOxide 5, Console 5 Channel/Buss, Focus
  - mda(MIT): Ambience, Delay, Detune, RingMod, Stereo, Image, Dynamics, Limiter, Overdrive, Bandisto, Degrade,
    RezFilter, SubSynth, Dither
  - Dragonfly(GPLv3): Hall, Room, Plate, Early Reflections 리버브 (원래 프리셋 25·25·8·8개)
  - **Pulse Reverb** (직접 만든 것): 방 · 챔버 · 홀 · 대성당 · 플레이트 · 앞선 반사 · 끊기는 울림 · 용수철. 붙잡기 · 비키기 · 반짝임, 프리셋 30개.
    리버브 버스가 이것을 쓴다 (`src/plugins/reverb/Space.h`: 16줄 되먹임 지연망)
  - **Pulse Tune** (직접 만든 것): 노래의 음정을 키 · 스케일 · 직접 고른 음으로. 목소리의 굵기는 그대로 두고 음만 옮기고, 비브라토를 살릴지 고르고,
    한 옥타브까지 옮기거나 굵기만 바꾼다. 들은 음과 고친 음이 화면에 그려진다. 연주용은 3 ms (`src/plugins/tune/Retune.h`)
  - NAM Amp(MIT, Neural Amp Modeler): 기타·베이스 앰프 캡처(.nam)와 캐비닛 IR(.wav), arm64 네이티브·지연 0
- 화면 방향: 안드로이드는 가로 전용(양쪽 가로, `userLandscape`). 한 손으로 기기를 잡고(엄지 막대) 다른 손으로 작업하는 것을 기본으로 한다.
  폴더블 안쪽 화면(약 20:18)과 바깥 화면(약 21:9 가로)도 시험 화면에 넣었다.
- 위 막대에 프로젝트 이름 (누르면 프로젝트 화면). 자리가 없으면 LCD 아래 글자로 보인다.
- 샘플 브라우저의 Splice: 샘플 탭에서 '내 샘플 | Splice'로 바꾸고 Splice 계정을 연결하면 (로그인은 브라우저에서) 악기 이름을 누르거나 한국어로 적어 찾는다.
  곡의 템포와 키에 맞춰 거르고, 고른 소리나 곡 전체에 어울리는 소리를 이어서 찾고, 눌러서 받아 바로 넣는다 (Splice 의 공식 연결, 새 소리는 크레딧을 하나 쓴다).
  Splice 사이트는 앱 안에 띄우지 않는다: '⋯' 에서 기기의 브라우저로 열고, 거기서 내려받은 샘플·팩은 같은 메뉴의 '가져오기'로 들인다. 모두 Samples/Splice 로 모여
  '받은 샘플' 줄과 알림의 '넣기'로 바로 쓴다. '작게 띄우기'로 타임라인 위 작은 창에서 고를 수 있다.
  Splice 앱이나 파일 앱에서 Pulse 로 공유한 소리도 여기로 들어온다.
- **프리셋**: 어느 플러그인이든 지금 소리를 프리셋으로 저장·불러오기, 파일에서 가져오기(.vital·.syx·.fxp·.fxb·.vstpreset),
  내보내기. 앱 전용 폴더 `Presets/<플러그인>`에 모인다
- **프로젝트**: 자동 저장(15초마다·앱이 백그라운드로 갈 때·종료할 때), 목록·열기·새 이름 저장·삭제, WAV 내보내기
- **외부 MIDI 건반**: USB·블루투스 MIDI 입력이 선택한 트랙으로 자동 연결
- **엄지 막대**: 태블릿·가로 화면 가장자리에 큰 재생(원형)·녹음·처음으로·사이클·실행 취소. 쥔 손 엄지가 쉬는 높이에 모아
  키보드 스페이스바 없이 한 손으로 재생·정지. 설정에서 왼쪽/오른쪽/끄기, 폰 세로에서는 숨김
- **시트 하나로 통일된 겹침 화면**: 설정(톱니)·프로젝트·오디오 설정이 같은 틀. 태블릿은 가운데 카드, 폰은 아래에서
  올라오는 시트. × · 바깥 톡 · 제목줄 아래로 끌기 · 뒤로 가기로 닫히고, 안쪽 페이지(설정 → 오디오)는 뒤로 가기로 한 단계씩
- **디자인 시스템**: `docs/DESIGN.md` (원칙·색 역할·간격·글자·모서리·크기·움직임 토큰, 공통 컴포넌트 `src/ui/Components.h`)
- **화면 안전 영역**: 상태 막대·내비게이션 막대·카메라 구멍 밑으로 버튼이 들어가지 않게 그만큼 안쪽으로 그린다
- **오디오 설정**: 앱 안 시트(완료·뒤로 가기·바깥 톡으로 닫기), 현재 kHz·버퍼 지연 표시, "저지연 값으로 맞추기"
- **스냅드래곤(모바일 SoC) 최적화**
  - 처음 켤 때 48kHz(안드로이드 기본 경로)로 열어 시스템 리샘플링 없이 저지연 경로를 탄다.
    버퍼는 기기 버스트의 배수 중 10ms 이상인 가장 작은 값 (JUCE 기본 약 40ms). 오디오 설정에서 바꾸면 그 값이 저장된다
  - 오디오 그래프는 큰 코어 수만큼만 나눠 돌린다 (작은 코어 A510/A520 등이 블록마다 늦게 끝나 전체를 붙잡지 않게,
    `cpu_capacity`로 판별, 없으면 최대 주파수로)
  - Oboe 스트림에 ADPF 성능 힌트 (Android 13+, 부하가 갑자기 늘 때 클럭을 미리 올린다)
  - VitaRM 화면은 화면 주사율에 맞춰(vsync) 그린다 (프레임 제한 없이 그리면 발열로 클럭이 내려가 오디오까지 끊긴다)
  - 안드로이드 빌드는 `-O3`, `-ffp-contract=fast-honor-pragmas`(NEON FMA, VitaRM은 x86과 같은 소리를 내려고 끔), `-fno-math-errno`, 내장 악기는 디노멀 끔

## 단축키

| 키 | 동작 | 키 | 동작 |
|---|---|---|---|
| Space | 재생/정지 | Enter | 정지·처음으로 |
| C | 루프 | K | 메트로놈 |
| E | 에디터 | X | 믹서 |
| B | 플러그인 영역 | P | 건반 |
| Y | 브라우저 | I | 인스펙터 |
| Q | 퀀타이즈 | Delete | 지우기 |
| Ctrl+Z / Ctrl+Shift+Z | 되돌리기 / 다시 | Ctrl+D | 복제 |
| Ctrl+A | 모두 선택 | 방향키, Shift+↑↓ | 옮기기, 옥타브 |
| Ctrl+S / Ctrl+O | 저장 / 프로젝트 창 | Shift / Alt (누른 채) | Select / Copy |

Delete·Ctrl+D·방향키는 마지막으로 만진 영역(트랙 또는 에디터)에 적용된다.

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
build/PocketDAW_artefacts/Release/PocketDAW --selftest   # 엔진·프로젝트·이펙트·내장 신스·브리지 (100개 항목)
build/PocketDAW_artefacts/Release/PocketDAW --uitest     # 화면 조작 (84개 항목) + 화면 크기별 캡처
```

- `--selftest`: 데모 렌더링(길이·음량·박자마다 소리), 뮤트·솔로, 프리셋, 내장 이펙트 35종 각각 렌더링,
  이펙트 체인 순서·우회, Dexed(소리·프로그램·자체 화면·악기 바꾸기와 되돌리기),
  브리지(폴더 검사·소리·파라미터·프로그램·플러그인 창·저장/불러오기·브리지 프로세스가 죽었을 때), 클립 편집·자르기와 되돌리기, 템포 변경, 저장·불러오기(한글 이름·이펙트 포함),
  종료 시 자동 저장을 확인한다.
- `--uitest`: 마우스·터치(탭, 길게 누르기, 드래그, 핀치)·키보드 조작을 흉내 내서 결과를 확인하고,
  데스크톱·태블릿·폰 크기의 화면을 `uitest-output/` 에 PNG로 남긴다.
  상단 바 버튼이 겹치거나 화면 밖으로 나가는지도 검사한다.

둘 다 성공하면 종료 코드 0. 리눅스에서는 화면이 없으면 `xvfb-run` 으로 돌린다.

## 빌드: 안드로이드

JUCE의 CMake는 안드로이드를 지원하지 않아서 Projucer로 내보낸다.

GitHub Actions(`.github/workflows/android.yml`)가 같은 과정으로 APK(arm64-v8a)를 빌드한다.

1. 이 폴더 **옆에** tracktion_engine을 받는다. JUCE 서브모듈 주소가 SSH라서 https로 바꿔 받는다.
   ```
   git clone https://github.com/Tracktion/tracktion_engine.git
   cd tracktion_engine
   git checkout a0d03c5d7f2c6c24c7c25f6e8ead39e7cccf2d99
   git config submodule.modules/juce.url https://github.com/juce-framework/JUCE.git
   git submodule update --init modules/juce
   ```
2. `tracktion_engine/modules/juce/extras/Projucer`를 빌드하고 `tools/prepare_android.sh <Projucer>`를 돌린다.
   `.jucer`를 다시 만들고 `Builds/Android`를 만든다.
   이때 `tools/patch_juce_android.py`가 JUCE의 Oboe 코드를 고친다: 버퍼를 닫지 않고 바꾸기, 꽂은 장치 찾기 등 (여러 번 돌려도 한 번만.
   까닭은 그 파일 맨 위와 [docs/AUDIO.md](docs/AUDIO.md)). 엔진은 `tools/patch_tracktion.sh`가 고친다.
3. Android Studio로 `Builds/Android`를 열고 폰에 설치한다. (최소 Android 8.0, Release는 arm64-v8a, 오디오는 Oboe)

GitHub Actions에서 APK(arm64-v8a) 빌드가 된다 (Actions의 `PocketDAW-android` 결과물). 아직 실기기에서 실행해 보지는 않았다.
targetSdk가 28이라 플레이 스토어에는 올릴 수 없고 직접 설치한다 (위 "플러그인 브리지" 참고).
NDK는 JUCE가 맞춘 28.1을 쓴다 (최신 NDK의 AAudio 헤더는 JUCE에 든 Oboe와 부딪힌다).

## 폴더 구조

```
src/
  Main.cpp                  앱 시작, --selftest / --uitest, 안드로이드 수명주기(백그라운드 시 저장, 뒤로 가기)
  engine/Session.*          Tracktion Engine(Engine + Edit)을 감싼 층: 트랙·클립·트랜스포트·저장·프리셋·미터
  input/Actions.h           Action 목록과 단축키 테이블
  input/PointerInput.h      마우스·터치·펜 → 공통 제스처 (길게 누르기, 핀치, 휠)
  engine/PluginCatalog.h    내장 이펙트 목록
  plugins/BuiltIns.*        앱 안에 넣은 오픈소스 플러그인 목록 + 'PocketDAW' 플러그인 형식 (Tracktion에 외부 플러그인처럼 보임)
  bridge/Bridge.*           플러그인 브리지 DAW 쪽: 런타임, 폴더 검사, 'Bridge' 형식, 브리지 너머의 플러그인
  ui/MainComponent.*        전체 배치, 단축키 분배
  ui/ControlBar.h           컨트롤 막대와 LCD
  ui/ViewBar.h              보기 막대
  ui/TracksArea.h           Tracks 메뉴 막대 + ArrangeView
  ui/ArrangeView.*          트랙 헤더 + 클립 레인 + 눈금자
  ui/EditorPanel.h          에디터 메뉴 막대 + 피아노롤
  ui/PianoRoll.*            피아노롤 (편집 모드)
  ui/PluginControls.h       파라미터 노브, 플러그인 화면 담기, 파라미터 목록
  ui/PluginDetailView.h     플러그인 하나 크게 보기 (+ 소리 잡기 막대)
  ui/PluginsArea.h          플러그인 타일과 플러그인 영역
  ui/BrowserPanel.h         브라우저 (악기·이펙트·샘플 탭)
  ui/SampleBrowser.h        샘플 목록, 미리 듣기
  ui/InspectorPanel.h       인스펙터
  ui/Widgets.h              모드·보조·스냅 버튼
  ui/MixerView.*            믹서
  ui/KeyboardPanel.h        화면 건반
  ui/ProjectBrowser.h       프로젝트 창
  ui/Theme.* / Icons.h      색·글꼴·버튼 모양, 아이콘
  tests/                    자동 테스트
resources/fonts/            Google Sans Flex·Pretendard 글꼴과 라이선스
third_party/dexed/          Dexed 소스 (바꾼 점은 POCKETDAW_CHANGES.md)
third_party/obxf/           OB-Xf 소스와 쓰는 라이브러리 (바꾼 점은 POCKETDAW_CHANGES.md)
third_party/vital/          VitaRM(Vital 소스)과 쓰는 라이브러리 (바꾼 점은 POCKETDAW_CHANGES.md)
third_party/mda/            mda 악기·이펙트 (MIT, 원본 그대로 + pocketdaw/ 묶음 파일)
third_party/dragonfly/      Dragonfly 리버브 DSP와 freeverb3 일부 (바꾼 점은 POCKETDAW_CHANGES.md)
third_party/simde/ · tuning-library/   sfizz · OB-Xf · Dexed 가 함께 쓰는 헤더 (MIT)
third_party/nam/            Neural Amp Modeler Core (MIT) + Eigen 3.4 헤더 (MPL2) + nlohmann json (MIT)
third_party/link/           Ableton Link (GPLv2+) + asio (Boost) 헤더
bridge/                     브리지 규약(Protocol.h)과 호스트 프로그램 PocketDAWBridge
tests/plugin/               브리지 검사용 VST3 신스 PDTestSynth
tools/gen_jucer.py          안드로이드용 PocketDAW.jucer 생성기
```

## 설계 메모

- 화면은 Edit 안의 객체 포인터를 오래 들고 있지 않는다. 되돌리기를 하면 객체가 새로 만들어질 수 있어서
  선택·드래그·트랙 헤더는 전부 `EditItemID`로 기억하고 쓸 때마다 다시 찾는다.
- 클립을 끄는 동안에는 모델을 바꾸지 않고 그림자만 그리다가, 손을 뗄 때 한 번에 반영한다
  (되돌리기 한 번으로 돌아가고, 재생 그래프를 매 프레임 다시 만들지 않음).
- 신스 파라미터는 저장값과 실제 파라미터를 함께 바꾼다. 저장값만 바꾸면 소리에 늦게 반영된다.
- 믹스 내보내기는 뮤트·솔로를 지키는 렌더 방식을 쓴다 (트랙을 지정하는 방식은 스템용이라 뮤트를 풀어 버림).
- 내장 신스는 `PocketDAW`라는 자체 플러그인 형식으로 등록한다. 프로젝트에는 `pocketdaw:dexed` 같은 식별자로
  저장되고, 엔진 입장에서는 VST3와 똑같은 외부 플러그인이라 저장·되돌리기·오토메이션이 그대로 된다.
  Windows VST 브리지도 같은 자리(새 플러그인 형식)에 붙인다.
- 내장 신스 소스는 앱과 같은 JUCE로 함께 컴파일한다 (JUCE가 두 벌 들어가지 않게). 자원 이름이 겹치지 않도록
  Dexed 자원은 `DexedBinaryData`로 따로 묶고, 안드로이드(Projucer)에서는 앱 BinaryData에 넣은 뒤 이름만 잇는다.

## 플러그인 브리지

```
PocketDAW ──TCP(제어: 불러오기·파라미터·상태·창)──▶ PocketDAWBridge ──▶ VST3 플러그인
          ◀──공유 메모리(블록마다 오디오·MIDI·파라미터)──
```

- 제어는 루프백 TCP 위의 메시지(ValueTree), 오디오는 두 프로세스가 같은 파일을 메모리에 매핑해서 주고받는다.
  Wine 안의 Windows 프로그램도 리눅스 파일을 `Z:\...` 로 매핑하면 같은 메모리를 본다 (`bridge/Protocol.h`).
- 블록마다 DAW가 요청 번호를 올리고 호스트가 처리한 뒤 같은 번호로 답한다. 실시간 재생 중에는 블록 길이 안에서만
  기다리고, 늦으면 그 블록만 비운다 (다른 트랙은 끊기지 않음). 렌더링 때는 끝까지 기다린다.
- 프로젝트에는 `bridge:<런타임>|<플러그인 경로>`로 저장된다. 다시 열면 새 브리지 프로세스가 상태를 되살린다.

런타임 (어떻게 호스트를 띄우는가):

| 런타임 | 플랫폼 | 호스트 | 상태 |
|---|---|---|---|
| `native` | 리눅스·맥·윈도우 | 앱 옆의 `PocketDAWBridge` | 동작 (자동 테스트) |
| `wine` | 리눅스 | `wine PocketDAWBridge.exe` | Windows VST3용 |
| `wine-box64` | 안드로이드 | 런타임 묶음의 Box64(arm64 glibc) + Wine(amd64) | 스냅드래곤 · 엑시노스 · 미디어텍 실기기에서 소리와 화면 확인 |
| (묶음) | 어디서나 | zip 안 `runtime.json`이 정한 실행기 | 동작 (자동 테스트) |

- `PocketDAWBridge.exe`는 JUCE 9가 MinGW를 지원하지 않아 Windows(MSVC)에서 빌드한다.
  GitHub Actions(`.github/workflows/bridge-windows.yml`)가 `bridge/`나 `tests/plugin/`이 바뀔 때마다 빌드해서
  `pocketdaw-bridge-windows` 아티팩트(브리지 exe + 검사용 PDTestSynth.vst3)로 올린다. 이 exe를 앱 실행 파일 옆에 둔다.
- **런타임 묶음**: 브라우저의 '런타임 묶음 설치…'로 zip을 고르면 앱 데이터의 `Runtimes/`에 푼다. 묶음 맨 위의
  `runtime.json`이 실행기(`launcher`), 환경 변수(`env`), 호스트, VST3 폴더를 정한다 (`{root}` `{nativeLibs}` 치환).
  안드로이드용 묶음(`pocketdaw-wine-runtime.zip`)은 `tools/make_wine_runtime.sh`가 Windows 브리지 + Box64(arm64 glibc) +
  arm64 glibc + Wine(amd64) + x86_64 라이브러리로 만들고, GitHub Actions가 Windows 브리지를 빌드한 뒤 같이 만든다.
  Box64의 안드로이드(bionic) 빌드는 리눅스 프로그램을 돌리지 못해서 glibc 빌드를 쓰고, ELF 인터프리터 경로는
  128자 자리표시로 박아 두었다가 설치할 때 실제 경로로 바꾼다 (`runtime.json`의 `patchRoot`).
  이 방식은 qemu-aarch64 위에서 확인했다: 자리표시를 바꾼 Box64가 x86_64 리눅스 프로그램을 실행함.
  묶음 안의 Box64·Wine이 서로를 실행해야 해서 앱의 targetSdk는 Termux·Winlator처럼 28이다
  (안드로이드 10+의 '앱 데이터 파일 실행 금지'는 targetSdk 29부터 걸린다. 플레이 스토어에는 올릴 수 없고 직접 설치용).
- **런타임 받기**: 앱을 켜고 잠시 뒤 Wi-Fi에서 GitHub 릴리스 `windows-runtime`의 묶음(약 300 MB, 풀면 약 1.1 GB)을 받아 깔고
  Windows를 미리 준비해 둔다 (`src/bridge/RuntimeSetup.cpp`, 설정에서 끌 수 있다). main의 Windows 브리지 빌드가 그 릴리스를 바꾼다.
  새 판은 옆 폴더에 풀어 두고 Windows 플러그인이 닫혀 있을 때(아니면 다음에 켤 때) 폴더 이름만 바꿔 갈아 끼운다.
  깔아 둔 플러그인·프리셋·인증이 든 접두(`prefix`)는 그대로 옮긴다.
- **플러그인 화면**: Wine이 앱 안의 X 서버(Winlator, `third_party/winlator`)에 winex11로 창을 띄운다. Direct2D·Direct3D 11은
  DXVK → Vortek → 기기의 Vulkan 드라이버로 그린다. 묶음에 DXVK가 두 판(2.4.1·1.10.3) 있고 앱이 GPU를 보고 고른다
  (`src/bridge/GpuInfo.h`: Mali 드라이버에는 2.4.1이 꼭 찾는 `VK_EXT_robustness2`가 없다). OpenGL은 묶음 안 Mesa(llvmpipe)가
  CPU로 그린다 (`bridge/gl/pulse_egl.c`: Wine의 EGL → Box64 → arm64 Mesa → 앱 안 X 서버. 1초에 30장까지). 플러그인이 여는 인터넷
  주소(인증 단추)는 기기 브라우저로 열고, 받은 라이선스 파일은 플러그인 화면 위의 '파일 넣기'로 Windows의 Downloads 폴더에 넣는다.
  화면이 비면 `adb logcat -s PulseVortek`에 드라이버가 거절한 것이 남는다.
- 환경 변수: `POCKETDAW_BRIDGE_HOST`(native 호스트 경로), `POCKETDAW_BRIDGE_EXE`(Windows 호스트 경로),
  `POCKETDAW_WINE`(wine 경로), `POCKETDAW_BRIDGE_LOG`(호스트가 받은 명령·충돌을 적을 파일)
- 컨테이너처럼 `/run/user/<uid>` 가 없는 환경에서는 Ubuntu의 Wine 9.0이 시작하자마자 죽는다. 그 폴더를 만들어 주면 된다.

## 플러그인 계획

서드파티 가상악기 지원 검토와 내장 악기 짝 맞추기 표는 `docs/PLUGINS.md`.


1. **내장 포팅**: 오픈소스 신스를 앱 안에 직접 컴파일해 넣는다. 에뮬레이션 없음. Dexed·OB-Xf·VitaRM 완료, 다음 후보는 Surge XT.
2. **호환성 레이어**: Wine + Box64로 Windows VST3를 별도 프로세스에서 돌리고 공유 메모리로 오디오를 주고받는다 (yabridge 방식).
   브리지, 안드로이드용 Wine 런타임, 앱 안 플러그인 화면까지 완료. 다음은 ARM64EC(더 가볍게).
3. **PC 브리지**: 위 둘로 안 되는 플러그인은 PC에서 돌리고 네트워크로 연결한다.

## 로드맵

할 일은 GitHub 이슈로 관리한다 (빠진 기능 48개, 마일스톤 M1~M7).


1. ~~태블릿 화면 배치, 멀티 트랙, 프로젝트 저장~~ (v0.3)
1. ~~조작법(편집 모드·보조 버튼·보기 막대), 내장 이펙트 35종~~ (v0.4)
1. ~~오픈소스 신스 내장 첫 단계: Dexed, 플러그인 자체 화면, 프로그램 선택~~ (v0.5)
2. 안드로이드 실기기 빌드와 레이턴시 튜닝
3. ~~MIDI 녹음, 오디오 파일 가져오기, MIDI 파일 입출력~~ (v0.8) / 남은 것: 마이크 녹음, 오토메이션, 센드·버스, 카운트인
4. 오픈소스 신스 더 넣기 (Surge XT)
5. ~~안드로이드에서 Wine + Box64 런타임으로 브리지 띄우기~~ (v0.14), ~~플러그인 자체 화면~~ (v0.15)
6. PC 브리지

## 라이선스

이 저장소의 코드는 GPL-3.0-or-later다 (`LICENSE`). 앱에 드는 부품과 라이선스의 전체 목록은 `tools/parts.json` 이고, 앱 안에서는
설정 → 정보 → 오픈소스 라이선스에서 전문까지 볼 수 있다. GPL 부품을 뺀 빌드를 만드는 법은 [docs/EDITIONS.md](docs/EDITIONS.md).
Tracktion Engine은 GPLv3, JUCE는 AGPLv3로 가져다 쓰므로, 빌드한 앱을 배포할 때는
전체 소스를 같은 조건으로 공개해야 한다. JUCE가 AGPL이라 네트워크로 서비스하는 경우에도
소스 공개 의무가 생긴다는 점이 일반 GPL과 다르다.
Airwindows 이펙트는 MIT 라이선스다 (Chris Johnson, Tracktion Engine에 포함).
Dexed는 GPLv3다 (Pascal Gauthier 외, `third_party/dexed/LICENSE`).
OB-Xf는 GPLv3다 (Surge Synth Team, 원작 OB-Xd는 2DaT·discoDSP, `third_party/obxf/LICENSE`).
OB-Xf가 쓰는 fmt(MIT), simde(MIT, `third_party/simde`), sst 라이브러리(MIT/GPLv3)는 각 폴더의 라이선스를 따른다. Dexed가 쓰는 tuning-library와
surgesynthteam_tuningui는 MIT, MTS-ESP 클라이언트는 ODDSound의 0BSD식 허가 라이선스다 (각 폴더의 LICENSE).
VitaRM은 Vital 소스(GPLv3, Matt Tytel, `third_party/vital/LICENSE`)로 만들었다. 원작자의 요청에 따라 "Vital" 이름으로
배포하지 않고, vital.audio 서비스에 접속하지 않는다. VitaRM이 쓰는 concurrentqueue(BSD), nlohmann json(MIT),
kissfft(BSD), Lato·Montserrat·Droid Sans Mono 글꼴(OFL/Apache)은 각 라이선스를 따른다.
타임 스트레치는 Tracktion Engine에 들어 있는 Signalsmith Stretch(MIT)를 쓴다.
다른 기기와 맞추기는 Ableton Link(GPL-2.0-or-later, `third_party/link/LICENSE.md`)와 asio(Boost Software License 1.0)를 쓴다.
Stem Separator 모델은 Deezer의 Spleeter 4stems다 (MIT, https://github.com/deezer/spleeter). 저장소에는 변환 도구만 있고 모델은 빌드할 때 받는다.
Pulse Orchestra의 SFZ 엔진은 sfizz(BSD-2, `third_party/sfizz`)이고, 같이 들어 있는 Abseil(Apache-2.0), pugixml(MIT),
dr_libs·stb_vorbis(퍼블릭 도메인/MIT) 등은 각 폴더의 라이선스를 따른다. 오케스트라 샘플 라이브러리는 앱에 들어 있지 않다
(VSCO 2 CE는 CC0, VPO는 virtualplaying.com의 조건, `docs/INSTRUMENT_NOTICES.md`).
글꼴 Google Sans Flex와 Pretendard는 SIL Open Font License 1.1이다 (`resources/fonts/OFL-*.txt`).
Google Sans Flex는 가변 글꼴에서 고정 굵기(Regular·Medium·Display)로 뽑은 것이다.
