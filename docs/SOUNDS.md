# 앱에 들어 있는 소리

앱에 넣거나 앱이 내려받는 녹음은 **CC0 와 CC BY 만** 쓴다. 조건이 있는 것(비상업 · 변경 금지 · 동일 조건)과 조건이 적히지 않은 것은 쓰지 않는다.
CC0 소리로 만든 곡에는 어떤 조건도 붙지 않는다. CC BY 는 소리 묶음을 나눌 때 만든 이를 적으라는 조건이고, 앱의 '정보 → 오픈소스 라이선스'와 이 문서가 그 자리다.

CC BY 소리로 만든 **곡**에도 적어야 하는지는 보는 이마다 다르다. 악기 라이브러리를 만드는 Versilian Studios 는 곡에는 필요 없다고 밝혔고, Freesound 의 도움말 게시판은 공개하는
곡이면 적으라고 답한다. 그래서 앱은 CC BY 소리(드럼의 스튜디오 킷 · 콘서트 그랜드 · Greg Sullivan 의 일렉 피아노 셋 · 색소폰)를 쓴 곡에는 소개 글에 적어 둘 말을 알려 준다
(내보내기 화면의 '고지 보기', `src/ui/LicenceNotices.h` 의 `songTerms`).

## 드럼 (resources/sounds/drums)

| 킷 | 원래 녹음 | 만든 이 | 라이선스 |
|---|---|---|---|
| 스튜디오 | [Naked Drums](https://github.com/sfzinstruments/WilkinsonAudio.NakedDrums) | Wilkinson Audio | CC BY 4.0 |
| 빈티지 | [Big Rusty Drums](https://github.com/sfzinstruments/karoryfer.big-rusty-drums) | Karoryfer Samples | CC0 1.0 |
| 재즈 · 타악기 | [Virtuosity Drums](https://github.com/sfzinstruments/virtuosity_drums) | Versilian Studios · Karoryfer Samples | CC0 1.0 |
| 손뼉 (모든 녹음 킷) · 트랩의 핑거 스냅 | [body_percussion](https://github.com/sfzinstruments/body_percussion) | sfzinstruments | CC0 1.0 |
| 808 | 직접 합성 | Semanti Labs | — |
| 트랩 · 하우스 · 로파이 | 직접 합성 + Big Rusty Drums 의 스네어 · 하이햇 · 심벌 | Semanti Labs · Karoryfer Samples | CC0 1.0 |

원래 녹음을 바꾼 것: 여러 마이크를 섞고, 이퀄라이저 · 컴프레서 · 포화로 다듬고, 세기 층과 번갈아 치는 소리를 골라 줄이고, 48 kHz Ogg Vorbis 로 줄였다.

### 다시 만들기

```
pip install numpy scipy soundfile
python3 tools/sounds/build_drums.py   --src ~/sfz    # 스튜디오 · 빈티지 · 재즈 · 타악기
python3 tools/sounds/build_electro.py --src ~/sfz    # 808 · 트랩 · 하우스 · 로파이
```

`--src` 폴더에 저장소를 받아 두고(필요한 파일만), 결과를 `resources/sounds/drums/<킷>` 에 적는다. 같은 입력이면 같은 결과가 나온다.

### 킷 하나의 모양

- `kit.json`: 음 → 세기 층 → 타격. 타격마다 세 갈래(`c` 가까운 마이크, `o` 위 마이크, `r` 방)의 `[시작, 길이, 크기]`
- `close.ogg`(모노) · `over.ogg` · `room.ogg`(스테레오): 타격을 이어 붙인 긴 소리. 자주 쓰는 음이 앞에 있어 다 풀리기 전에도 먼저 난다

안드로이드에서는 APK 에셋 `sounds/` 로, 데스크톱에서는 `resources/` 에서 읽는다 (`src/engine/AppAssets.h`).

## 악기 (Pulse Sounds, `src/plugins/sounds`)

녹음한 악기 묶음(`.psnd`) 27개와 소리 목록 `resources/sounds/patches.json`. 묶음은 커서(약 210 MB) 저장소에 넣지 않고 CI 가 만들어 APK 에 넣는다.
새로 만들면 소리는 같아도 파일이 달라지므로 (Ogg 의 흐름 번호는 제비뽑기), 소리가 같은 묶음은 올라가 있는 판의 파일을 그대로 쓴다
(`tools/sounds/keep_released.py`): 업데이트를 받는 사람이 같은 소리를 다시 받지 않는다.

| 묶음 | 원래 녹음 | 만든 이 | 라이선스 |
|---|---|---|---|
| 콘서트 그랜드 | [Salamander Grand Piano V3](https://archive.org/details/SalamanderGrandPianoV3) | Alexander Holm | CC BY 3.0 |
| 업라이트 피아노 · 하프시코드 · 파이프 오르간 · FM 건반 · 말렛과 벨 · 하프 · 단짜인 · 리코더 · 오카리나 · 하모니카 | [VCSL](https://github.com/sgossner/VCSL) | Versilian Studios | CC0 1.0 |
| 일렉 피아노 | [jRhodes GM version](https://github.com/sfzinstruments/Discord-SFZ-GM-Bank) | Jeff Learman | CC0 1.0 |
| 소울 · 레트로 일렉 피아노 · 80년대 일렉 그랜드 | [Greg Sullivan's E-Pianos](https://github.com/sfzinstruments/GregSullivan.E-Pianos) | Greg Sullivan | CC BY 3.0 |
| 핑거 · 피크 · 빈티지 · 업라이트 베이스 | [Fashionbass](https://github.com/sfzinstruments/karoryfer.fashionbass) · [Growlybass](https://github.com/sfzinstruments/karoryfer.growlybass) · [Swagbass](https://github.com/sfzinstruments/karoryfer.swagbass) · [Meatbass](https://github.com/sfzinstruments/karoryfer.meatbass) | Karoryfer Lecolds | CC0 1.0 |
| 나일론 기타 · 우쿨렐레 · 아코디언 | [FreePats](https://freepats.zenvoid.org) | FreePats project | CC0 1.0 |
| 통기타 | [GM Acoustic Guitar](https://github.com/sfzinstruments/Discord-SFZ-GM-Bank) | Jeff Learman | CC0 1.0 |
| 일렉 기타 · 할로우 바디 기타 | [Emilyguitar](https://github.com/sfzinstruments/karoryfer.emilyguitar) · [Black And Green Guitars](https://github.com/sfzinstruments/karoryfer.black-and-green-guitars) | Karoryfer Lecolds | CC0 1.0 |
| 현악 · 솔로 바이올린 · 금관 · 목관 · 팀파니 | [VSCO 2 Community Edition](https://github.com/sgossner/VSCO-2-CE) | Versilian Studios | CC0 1.0 |
| 솔로 첼로 | [Karoryfer x bigcat cello](https://github.com/sfzinstruments/karoryfer-bigcat.cello) | Karoryfer Lecolds · bigcat instruments | CC0 1.0 |
| 색소폰 | [MTG Solo Saxophones](https://github.com/sfzinstruments/MTG.SoloSax) | Music Technology Group (UPF) · kinwie | CC BY 4.0 |
| 스틸 드럼 | [jSteelDrum](https://github.com/sfzinstruments/jlearman.SteelDrum) | Jeff Learman | Unlicense |
| 얼후 | [Aliexpress Erhu](https://github.com/sfzinstruments/aliexpress-erhu) | Karoryfer Lecolds | CC0 1.0 |
| 오르간 넷 · 신스 스물여덟 | 앱이 그 자리에서 만든다 (`Organ.h` · `Synth.h`) | Semanti Labs | — |

원래 녹음을 바꾼 것: 앞뒤 침묵을 자르고, 음높이와 크기를 고르게 맞추고, 길게 누를 수 있게 이어지는 고리를 만들고, 세기 층과 번갈아 치는 소리를 골라 줄이고, 48 kHz Ogg Vorbis 로 줄였다.

### 다시 만들기

```
python3 tools/sounds/build_instruments.py --src ~/sfz --out resources/sounds/packs --clone --jobs 4   # 묶음 (처음이면 약 5 GB 를 받는다)
python3 tools/sounds/patches.py                                                                        # 소리 목록
```

소리마다 크기를 맞추려면 `tools/sounds/render/build.sh` 로 소리만 뽑는 프로그램을 만들고 `levels.py` → `patches.py` 차례로 돌린다.
만드는 법이 그대로인 묶음은 건너뛴다 (`<이름>.stamp`). `resources/sounds/packs` 는 git 에 넣지 않는다.

### 묶음 하나의 모양 (`.psnd`)

`PULSESND` · 판 번호(4바이트) · JSON 길이(4바이트) · JSON · 16바이트로 맞춘 뒤 Ogg Vorbis 들을 이어 붙인 것.

- `groups`: 녹음 묶음 이름과 언제 나는지 (`release` 건반을 놓을 때, `pedaldown` · `pedalup`)
- `samples`: `[자리, 바이트, 표본 수, 채널, (고리 시작, 고리 끝, 고리에서 1초마다 줄어드는 dB)]`
- `zones`: `[묶음, 표본, 건반 처음, 끝, 세기 처음, 끝, 녹음의 실제 음높이(소수), 크기 dB, 대표 세기, 번갈아 치기 번호, 개수, 좌우]`

앱은 표본마다 앞 0.26초만 미리 풀어 두고, 치면 나머지를 뒤 스레드가 앞질러 푼다. 안드로이드에서는 APK 안에 압축하지 않고 넣어 그 자리에서 비춰 읽으므로 따로 풀어 놓지 않는다.

### 소리 하나의 모양 (`patches.json`)

어느 묶음 · 엔진(`sampler` · `synth` · `organ`)을 쓰는지, 값(`play.*` · `synth.*` · `organ.*` · `fx.*`), 손잡이 여덟 개까지(이름과 움직이는 값들), 주법. 만드는 곳은 `tools/sounds/patches.py`.
프로젝트에는 소리 id 와 손잡이 이름 · 값이 저장된다. **id 와 손잡이 이름을 바꾸면 예전 프로젝트의 소리가 달라지므로 바꾸지 않는다.**
