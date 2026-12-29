# AI 연결 (MCP)

Claude 같은 AI 앱에 말로 부탁하면 Pulse 에 열어 둔 곡을 읽고 고친다. [MCP](https://modelcontextprotocol.io)(Model Context Protocol)를 쓰므로
MCP 커넥터를 넣을 수 있는 앱이면 어느 것이든 붙는다. 처음에는 꺼져 있고, 켜기 전에는 밖으로 아무 연결도 하지 않는다.

```
 Claude 앱 · claude.ai ──MCP──▶ 중계 서버 ◀──WebSocket, 앱이 건다── Pulse
 Claude Code (같은 Wi-Fi) ──────────────MCP, 바로───────────────▶ Pulse
```

## 쓰는 법

설정 → AI → AI 연결에서 켠다. 처음에는 주소를 넣는 세 걸음이 보이고, AI 앱이 그 주소로 처음 말을 걸면 '이어져 있어요' 와 부탁해 볼 말로 바뀐다.
('준비됐어요' 는 중계 서버까지만 이어진 것이다. AI 앱이 왔는지는 중계 서버가 알려 준다: `seen`)

- **Claude 앱에서**: 주소를 복사 → 브라우저로 `claude.ai/customize/connectors` → 추가(Add) › 사용자 지정 커넥터(Add custom connector)에 붙여 넣는다. 로그인 방식은 'No sign-in'. 한 번 넣으면 휴대폰의 Claude 앱에서도 보인다. 무료 계정은 사용자 지정 커넥터를 하나만 넣을 수 있다.
  곡을 고치는 도구를 처음 쓸 때는 Claude 가 허락을 묻는다. 읽기만 하는 도구에는 그렇다고 적어 두었다 (`readOnlyHint`).
- **같은 Wi-Fi 의 컴퓨터에서**: '바로 잇기' 를 켜고 복사한 명령을 붙여 넣는다: `claude mcp add --transport http pulse http://…:8737/mcp/…`

'보기만' 이면 곡을 읽고 트는 것까지만 되고, 고치는 도구는 부를 때 거절한다.

## 할 수 있는 일

도구 26개 (`src/ai/ToolList.cpp` 가 전부다. AI 가 읽는 설명도 거기 있다).

| | 도구 |
|---|---|
| 읽기 | get_song · get_notes · list_sounds · list_effects · get_device · listen · look |
| 보여 주기 | show · play · open_song |
| 곡 | set_song · set_chords · arrange_bars · new_song |
| 트랙 · 소리 | add_tracks · change_tracks · add_effects · set_device · automate · master |
| 음 · 리전 | write_notes · edit_notes · edit_regions · add_band_part |
| 되돌리기 | undo · remove |

- 고치는 도구 하나가 되돌리기 한 번이다. 하다가 안 되면 아무것도 바꾸지 않은 것으로 돌려놓고 까닭을 말한다. AI 의 `undo` 는 사람이 한 일 앞에서 멈춘다.
- 음은 세 가지로 적는다: 드럼은 칸(`kick: x...x...`), 가락은 이어 쓰기(`A2/1.5 A2/0.5 C3/1 r/1 |`), 나머지는 목록(`5:1 C4 1 90`). 마디 선(`|`)이 어긋나면 적지 않고 몇 박이 모자란지 알려 준다.
- 자리는 화면처럼 마디:박 (`5:3.5`), 가운데 도는 C4 (화면의 건반은 C3 이라고 적는다: AI 에게 알려 둔다).
- `listen` 은 소리를 들려주지 않는다. 렌더해서 잰 값(크기 · 피크 · 대역의 균형 · 스테레오 · 구간마다의 크기 · 서로 가리는 트랙)과 그림(시간에 따른 주파수)을 준다.

## 안전

- **주소가 곧 열쇠다.** 앱이 만든 무작위 256비트 열쇠 K 는 기기에만 있고, 붙여 넣는 주소에는 `SHA-256("mcp:" + K)` 가 들어간다. 주소를 아는 사람은 도구를 부를 수 있지만 Pulse 행세를 할 수는 없다. '주소 새로 만들기' 를 누르면 예전 주소는 곧바로 끊긴다.
- **곡과 앱에 든 소리만 만진다.** 파일을 읽거나 지우는 도구, 무엇을 사거나 까는 도구는 없다.
- **밖으로 가는 것**: 열어 둔 곡의 트랙 · 음 · 코드 · 손잡이 값, 곡 이름들, AI 가 부탁할 때의 화면 그림과 잰 값. 소리와 다른 파일은 가지 않는다. 받은 AI 앱이 그것을 어떻게 다루는지는 그 앱의 약관을 따른다.
- **중계 서버**는 말을 전하기만 한다. 적어 두는 것은 도구 목록과 AI 앱의 이름뿐이고, 석 달 동안 오지 않은 앱은 잊는다. 요청 기록도 꺼 둔다 (주소에 비밀이 있다).
- **같은 Wi-Fi 로 바로 잇는 길**은 암호화하지 않는다. 믿는 네트워크에서만 켠다. 브라우저가 부른 것(`Origin` 이 있는 것)은 받지 않는다.
- 열쇠는 구글 백업에 넣지 않는다 (`android/res/xml/backup_rules.xml`): 다른 기기로 따라가면 두 기기가 한 주소를 두고 서로 밀어낸다.

## 팔거나 널리 나눌 때 챙길 것

중계 서버는 우리(Semanti Labs)가 여는 것이라, 쓰는 사람에게 무엇을 다루는지 알려야 한다. 개인정보 처리방침에 적을 내용:

- 다루는 것: 사용자가 AI 연결을 켜고 부탁했을 때 오가는 곡의 내용(트랙 · 음 · 가사 · 곡 이름 · 화면 그림)과 접속할 때의 IP 주소.
- 목적과 기간: 사용자가 고른 AI 앱에 전하는 것뿐이고, 전한 뒤 남기지 않는다. 서버에 남는 것은 도구 목록과 AI 앱의 이름, 길어야 90일.
- 맡긴 곳: Cloudflare (서버가 도는 곳, 해외 포함). 받는 곳: 사용자가 연결한 AI 앱의 회사.
- 그만두기: 앱에서 끄거나 주소를 새로 만들면 바로 끊긴다.

구글 플레이의 데이터 보안 양식에는 '사용자가 만든 콘텐츠 · 사용자가 부탁할 때 제3자에게 전송 · 전송 중 암호화' 로 적는다. 뒤에서 도는 서비스의 종류(데이터 동기화 · 미디어 재생)도 심사 때 설명해야 한다.
'Claude' 같은 남의 이름은 무엇과 함께 쓸 수 있는지 말할 때만 쓰고, 로고나 그 회사가 만든 것처럼 보이는 말은 쓰지 않는다.

## 뒤에 있을 때

Claude 앱을 보는 동안 Pulse 는 뒤에 있다. 안드로이드는 뒤의 앱을 곧 얼리므로, 연결을 켜 둔 채 나가면 서비스(`AiService.java`)를 띄우고 알림을 보인다. 알림에서 끌 수 있다.
부르는 일이 삼십 분 동안 없으면 스스로 쉬고, 앱으로 돌아오면 다시 잇는다. 도구를 돌리는 동안에만 기기를 깨워 둔다.

휴대폰의 연결은 자주 끊긴다. 그래도 도구는 꼭 한 번만 돈다: 부름마다 번호가 있고, 앱은 상대가 받았다고 할 때까지 답을 쥐고 있다가 다시 붙으면 또 보낸다 (`relay/src/room.ts`).

## 중계 서버

`relay/` 의 Cloudflare Worker 다. 앱 하나에 Durable Object 하나가 앱의 WebSocket 을 쥐고, MCP 로 온 부름을 넘긴다. 쉬는 동안은 잠들어 있어서 요금이 들지 않고, 무료 요금제로 된다.
앱이 아는 주소는 `src/ai/Link.h` 의 `relayHost` 이고 `relay/wrangler.jsonc` 의 `routes` 와 같아야 한다. 여는 법은 [relay/README.md](../relay/README.md).

## 코드

| 파일 | 하는 일 |
|---|---|
| `src/ai/Tools.h` `Tools.cpp` `Hands.h` | 도구를 차례대로 하나씩. 인자를 살피고 되돌리기 한 번으로 묶는다 |
| `src/ai/SongText.cpp` | 자리 · 음 이름 · 칸 · 이어 쓰기 (엔진을 모르는 순수한 함수) |
| `src/ai/Reading.cpp` `Notes.cpp` `Devices.cpp` `Arranging.cpp` `Listening.cpp` `Ear.cpp` `SoundBook.cpp` | 도구 하나하나 |
| `src/ai/Endpoint.cpp` | MCP 의 말. 2026-07-28 판과 2025-11-25 까지의 판을 함께 안다 |
| `src/ai/Relay.cpp` `src/net/WebSocketClient.cpp` `Wire.cpp` | 중계 서버에 붙어 있기 (TLS 는 안드로이드의 것: `PulseSocket.java`) |
| `src/ai/NearbyServer.cpp` | 같은 네트워크에서 바로 받는 작은 HTTP 서버 |
| `src/ai/Link.cpp` `src/ui/AiPage.h` | 켜고 끄기 · 주소 · 한 일의 기록, 그리고 화면 |

시험: `PD_SELFTEST_ONLY=ai` (글 · 도구 · 듣기 · MCP · 연결), `PD_SELFTEST_ONLY=undo PD_DEED="AI:"` (도구마다 되돌리기가 곡을 그대로 돌려놓는지),
`cd relay && npm test` (진짜 Workers 런타임에 공식 MCP 클라이언트 두 시대의 것을 붙여 본다).
