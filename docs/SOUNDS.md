# 앱에 들어 있는 소리

앱에 넣거나 앱이 내려받는 녹음은 **CC0 와 CC BY 만** 쓴다. 조건이 있는 것(비상업 · 변경 금지 · 동일 조건)과 조건이 적히지 않은 것은 쓰지 않는다.
여기서 만든 곡은 어떤 조건도 붙지 않는다. CC BY 는 소리 묶음을 나눌 때 만든 이를 적으라는 조건이고, 앱의 '정보 → 오픈소스 라이선스'와 이 문서가 그 자리다.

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
