# 판 두 가지

같은 소스에서 두 가지 앱을 만든다. 무엇이 다른지는 `src/Edition.h` 한 곳에 있다. **본판은 닫힌 판이다** (0.22.0 부터): GPL 부품이 없어
팔 수 있고, 새 기능은 여기를 기준으로 만든다. 공개판은 본판 옆에 깔려 Windows 플러그인을 돌려 주는 앱이면서, 그 자체로도 온전한 DAW 다.

| | 공개판 (`open`) | 닫힌 판 (`closed`) = 본판 |
|---|---|---|
| 앱 이름 · 이름표 | Pulse 공개판 · `com.pocketdaw.app` | Pulse · `com.semantilabs.daw` |
| 받는 곳 (자체 업데이트) | 릴리스 `android-latest` | 릴리스 `pulse-latest` |
| 나누는 조건 | GPL-3.0-or-later, 소스를 함께 | 소스를 닫고 판다. JUCE · Tracktion 의 상용 등급에 가입하기 전까지는 소스를 연 채로만 나눌 수 있다 |
| JUCE | AGPLv3 | 상용 등급 (Starter: 한 해 매출 · 투자 2만 달러까지 무료) |
| Tracktion Engine | GPLv3 | 상용 등급 (Personal: 한 해 5만 달러까지 무료, "Powered by Tracktion Engine" 을 앱에 보여 준다) |
| VitaRM · Dexed · OB-Xf · Dragonfly | 있음 | **없음** (GPL) |
| Ableton Link | 있음 | **없음** (GPL. Ableton 과 따로 계약하면 넣을 수 있다: `PULSE_LINK=1`) |
| Windows 플러그인 | 앱 안에서 (Wine · Winlator X 서버) | 따로 까는 앱에서 |
| ChatGPT 요금제로 로그인 (AI 대화창) | 있음 | 소스를 열어 둔 동안 있음. 소스를 닫고 팔려면 OpenAI 의 승인을 먼저 받거나 끈다: `PULSE_CHATGPT_PLAN=0` (키로 쓰는 길은 남는다) |
| 그 밖의 모든 것 | 같다 | 같다 |

여기에 어디로 나가는지가 하나 더 있다: `direct`(직접 내려받는 APK) 와 `play`(구글 플레이). 구글 플레이판은 스스로 업데이트하지 않고,
실행할 코드를 내려받지 않고, 최신 targetSdk 로 만든다.

## 두 앱이 함께

- **Windows 플러그인**: 공개판의 `HostService` 가 묶인 서비스로 플러그인을 돌리고, 본판은 부탁만 한다 (`android/java-hostcalls/…/HostCalls.java`,
  `src/bridge/AddOn.*`). 소리는 함께 비춰 보는 메모리로 오간다. 본판의 플러그인 목록에서 'Windows 플러그인 쓰기…' 를 누르면 공개판을 받아 깐다
  (구글 플레이판은 다른 앱을 깔게 하지 않으므로 이 단추가 없다).
- **곡 옮기기**: 본판의 첫 화면이 공개판에 있는 곡 · 소리 · 프리셋 · 목소리를 한 번에 가져온다 (`src/engine/MoveIn.h`). 같은 열쇠로 서명한
  앱에게만 내준다 (구글 플레이에 올릴 때 열쇠가 달라지면 `HostService.signedAlike` 가 그 인증서도 알아보게 해야 한다). 베끼는 것이라 공개판의 것은 그대로 남고, 나중에 설정 → 정보에서 새로 바뀐 것만 또 가져올 수 있다.
- **옛 곡 열기**: 본판에 없는 부품이 든 곡은 `src/engine/StandIns.*` 가 가까운 것으로 바꿔 연다. VitaRM 의 설정은 이름이 붙은 값의 목록이라
  파형 · 필터 · 엔벨로프 · LFO · 모듈레이션을 Pulse Wave 로 옮긴다 (`src/plugins/wave/PresetImport.*`, `.vital` 파일도 같은 길). Dexed · OB-Xf 는
  소리 이름과 갈래, 트랙의 음역으로 고른다. 원래 설정은 곡 안에 남고, 무엇을 바꿨는지 알린다. 얼마나 가까운지는 두 신스가 다 있는 공개판의
  시험이 잰다 (`src/tests/StandInsTest.h`).
- **새 앱 알리기**: 공개판은 `pulse-latest` 에 본판이 올라오면 첫 화면에 카드를 보인다. 소리 묶음(300 MB)은 공개판 안에 이미 있으므로 받는 것은
  달라진 20 MB 쯤이다 (`src/net/ApkDelta`).

main 에 들어가면 두 판을 다 빌드해 올린다: `.github/workflows/android.yml` → `android-publish.yml` → `tools/publish_android.sh`.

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

**상용 등급에 가입하기 전**: JUCE 와 Tracktion 을 열린 라이선스(AGPL · GPL)로 쓰는 것이라, 닫힌 판도 소스를 함께 나눠야 한다. 그래서 지금은
앱의 라이선스 화면과 릴리스 글이 그렇게 말하고 소스 주소를 적는다. 두 곳에 가입하면 `tools/parts.json` 의 `signed` 에 적고 아래처럼 다시 만든다.
(그 뒤에 소스를 비공개 저장소로 옮긴다.)

```sh
python3 tools/parts.py notices --edition closed --like resources/licences/closed/licences.json --out resources/licences/closed/licences.json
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
| Dexed · OB-Xf (GPL) | Pulse Wave 의 FM · 아날로그 소리, 순정 악기, mda DX10 · JX10 (MIT) | `src/plugins/wave/`, `third_party/mda` |
| 엔진 속의 SoundTouch (LGPL) | 넣지 않는다 (빠르기 찾기는 앱의 것) | `tools/patch_tracktion.sh` |

공개판에는 옛 부품이 그대로 있고, 예전 곡은 예전 소리로 열린다.
