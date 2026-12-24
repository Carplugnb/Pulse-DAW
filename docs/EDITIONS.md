# 판 두 가지

같은 소스에서 두 가지 앱을 만든다. 무엇이 다른지는 `src/Edition.h` 한 곳에 있다.

| | 공개판 (`open`) | 닫힌 판 (`closed`) |
|---|---|---|
| 나누는 조건 | GPL-3.0-or-later, 소스를 함께 | 소스를 닫고 판다 |
| JUCE | AGPLv3 | 상용 등급 (Starter: 한 해 매출 · 투자 2만 달러까지 무료) |
| Tracktion Engine | GPLv3 | 상용 등급 (Personal: 한 해 5만 달러까지 무료, "Powered by Tracktion Engine" 을 앱에 보여 준다) |
| VitaRM · Dexed · OB-Xf · Dragonfly | 있음 | **없음** (GPL) |
| Ableton Link | 있음 | **없음** (GPL. Ableton 과 따로 계약하면 넣을 수 있다: `PULSE_LINK=1`) |
| Windows 플러그인 | 앱 안에서 (Wine · Winlator X 서버) | 따로 까는 앱에서 |
| 그 밖의 모든 것 | 같다 | 같다 |

여기에 어디로 나가는지가 하나 더 있다: `direct`(직접 내려받는 APK) 와 `play`(구글 플레이). 구글 플레이판은 스스로 업데이트하지 않고,
실행할 코드를 내려받지 않고, 최신 targetSdk 로 만든다.

## 만들기

```sh
# 데스크톱 (시험용)
cmake -S . -B build-closed -G Ninja -DPULSE_EDITION=closed …

# 안드로이드
tools/prepare_android.sh <Projucer> --edition closed --store play
```

## 섞이지 않는지 확인하기

`tools/parts.json` 에 앱에 드는 모든 부품과 라이선스가 있다. `tools/parts.py check` 는 컴파일러가 **실제로 읽은 파일** 전부를
(ninja 가 적어 둔 의존 목록) 그 표에 맞춰 보고, 하나라도 어느 부품인지 모르거나 그 판에 넣을 수 없는 것이면 실패한다.

```sh
python3 tools/parts.py check --edition closed --build build-closed --te <tracktion_engine/modules>
python3 tools/parts.py notices --edition closed --build build-closed --te … --out resources/licences/closed/licences.json
```

앱의 '오픈소스 라이선스' 화면은 이 도구가 만든 `licences.json` 을 그대로 보여 준다. 부품을 더하거나 뺐으면 다시 만든다 (CI 가 맞춰 본다).

닫힌 판에 새 부품을 넣을 때의 규칙:

1. `parts.json` 의 `allowed` 에 있는 라이선스만. GPL · LGPL · AGPL 은 안 된다 (LGPL 도: 안드로이드 앱에서는 사용자가 라이브러리를 바꿔 끼울 길을 주기 어렵다).
2. GPL 소스를 베끼지 않는다. 같은 일을 하는 것이 필요하면 논문 · 책 · 규격을 보고 새로 만든다.
3. 다른 회사의 기능 이름 · 프리셋 이름 · 글을 화면에 쓰지 않는다 (`tools/check_names.py`).

## 새로 만들어 바꾼 것

GPL 부품 때문에 닫힌 판에서 비는 자리를 채우려고 직접 만들었다. 공개판에도 들어 있다.

| 전 | 지금 | 소스 |
|---|---|---|
| 음정 보정: x42 Fat1 · zita-AT1 (GPL) | Pulse Tune | `src/plugins/tune/Retune.h` |
| 버스 리버브: Dragonfly (GPL) | Pulse Reverb | `src/plugins/reverb/Space.h` |
| 웨이브테이블 신스: VitaRM (GPL) | Pulse Wave | `src/plugins/wave/` |
| 엔진 속의 SoundTouch (LGPL) | 넣지 않는다 (빠르기 찾기는 앱의 것) | `tools/patch_tracktion.sh` |

VitaRM 은 공개판에 그대로 있고, 예전 곡은 예전 소리로 열린다. 닫힌 판에서 VitaRM 을 쓴 곡을 열면 그 트랙은 비슷한 소리로 바뀐다.
