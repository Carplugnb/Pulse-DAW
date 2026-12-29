# AI 와 만들기

말로 부탁하면 AI 가 Pulse 에 열어 둔 곡을 읽고 고친다. 길이 둘이고, 둘 다 같은 도구 26개를 쓴다.

```
 ① Pulse 안의 대화창 ───HTTPS, 앱이 바로──▶ ChatGPT · Gemini · Claude
 ② 쓰던 AI 앱 ──MCP──▶ 중계 서버 ◀──WebSocket, 앱이 건다── Pulse
    같은 Wi-Fi 의 Claude Code · Codex · Gemini CLI ──MCP, 바로──▶ Pulse
```

처음에는 둘 다 꺼져 있다. AI 를 잇거나 스위치를 켜기 전에는 이 일로 밖에 아무 연결도 하지 않는다.

## ① Pulse 안에서 대화하기

설정 → AI 와 만들기에서 하나를 이으면 아래 막대에 말풍선 단추가 생긴다 (키보드 `T`). 넓은 화면에서는 곡 왼쪽에, 휴대폰을 세우면 아래에서 올라온다.

| | 잇는 법 | 내는 돈 |
|---|---|---|
| ChatGPT | 'ChatGPT 로 계속하기' → 브라우저에서 로그인하고 허락 | 쓰고 있는 요금제의 사용량 안에서 |
| ChatGPT (다른 방법) | OpenAI API 키 | 쓴 만큼 OpenAI 에. ChatGPT 요금제와는 따로다 |
| Gemini | Google AI Studio 에서 만든 키 | 무료로 쓸 수 있는 양이 있다. 무료로 나눈 말은 Google 이 제품을 고치는 데 쓴다 |
| Claude | Claude API 키 | 쓴 만큼 Anthropic 에. Claude 요금제와는 따로다 |

- 키는 붙여 넣는 즉시 그 회사에 물어봐서 맞는지 보고, 맞으면 안드로이드 키스토어의 열쇠로 잠가 둔다 (`ai.accounts`). 그 회사로 가는 요청에만 쓰고, 화면 · 기록 · 버그 신고 · 구글 백업 어디에도 나가지 않는다.
- 한 번 부탁한 일에서 바뀐 것은 'N가지 모두 되돌리기' 단추 하나로 돌아간다. 그 뒤에 사람이 손댔으면 단추가 사라진다 (사람이 한 일을 되돌리지 않게).
- 하는 중에 멈추면 돌던 도구는 끝까지 하고 (반쯤 고친 채로 두지 않는다) 나머지는 하지 않는다.
- 서버가 바쁘거나 말이 끊기면 스스로 다시 묻고, 1분 안에 풀리는 제한이면 기다렸다 이어 간다. 오래 걸릴 것이면 까닭과 할 수 있는 일(다른 모델 · 사용량 보기)을 적는다.
- 대화는 앱이 켜져 있는 동안만 남는다. 이야기가 길어지면 오래된 도구의 답부터 줄여서 보낸다.
- 다른 앱을 보는 동안에도 답을 마저 받는다 (서비스와 알림이 그동안만 뜬다).

**ChatGPT 로그인**은 OpenAI 의 'Sign in with ChatGPT' 다. 이 기기에서 도는 오픈소스 앱에 열려 있는 길이라 앱에 심어 둔 비밀이 없고, 처음 로그인할 때 그 사람 앞으로 앱이 하나 등록된다.
소스를 닫고 파는 판에서 쓰려면 OpenAI 에 따로 신청해야 한다: `src/Edition.h` 의 `PULSE_CHATGPT_PLAN` 을 끄면 키만 남는다 ([EDITIONS.md](EDITIONS.md)).

## ② 다른 AI 앱에서 부탁하기

[MCP](https://modelcontextprotocol.io)(Model Context Protocol)를 쓰므로 MCP 커넥터를 넣을 수 있는 앱이면 어느 것이든 붙는다.
설정 → AI 와 만들기 → 다른 AI 앱에서 부탁하기에서 켠다. 고른 앱에 주소를 넣는 세 걸음이 보이고, AI 앱이 그 주소로 처음 말을 걸면 '이어져 있어요' 와 부탁해 볼 말로 바뀐다.
('준비됐어요' 는 중계 서버까지만 이어진 것이다. AI 앱이 왔는지는 중계 서버가 알려 준다: `seen`)

- **Claude**: 주소를 복사 → 브라우저로 `claude.ai/customize/connectors` → 추가(Add) › 사용자 지정 커넥터(Add custom connector)에 붙여 넣는다. 로그인 방식은 'No sign-in'. 한 번 넣으면 휴대폰의 Claude 앱에서도 보인다. 무료 계정은 사용자 지정 커넥터를 하나만 넣을 수 있다.
  곡을 고치는 도구를 처음 쓸 때는 Claude 가 허락을 묻는다. 읽기만 하는 도구에는 그렇다고 적어 두었다 (`readOnlyHint`).
- **ChatGPT**: 웹(chatgpt.com)에서만 넣고 쓴다. OpenAI 의 안내(2026년 12월)로는 Business · Enterprise · Edu 요금제에서 되고 Pro 는 읽기만 된다.
- **Gemini**: Google 의 안내(2026년 12월)로는 미국의 18세 이상 개인 계정에서 영어로만 된다. 로그인 없는 서버를 받는지는 확인하지 못했다.
- **같은 Wi-Fi 의 컴퓨터에서**: '바로 잇기' 를 켜고 복사한 명령을 붙여 넣는다. 중계 서버를 지나지 않아서 요금제나 나라의 조건도 없다 (그 도구를 쓸 수 있으면 된다)
  - Claude Code: `claude mcp add --scope user --transport http pulse http://…:8737/mcp/…`
  - Codex (ChatGPT): `codex mcp add pulse --url http://…:8737/mcp/…`
  - Gemini CLI: `gemini mcp add --scope user --transport http pulse http://…:8737/mcp/…` (믿는 폴더에서 켠다: 처음 여는 폴더면 Gemini CLI 가 먼저 묻는다)

ChatGPT 와 Gemini 의 앱에서는 이 길이 좁아서, 휴대폰 하나로 하려면 ① 이 쉽다.

'보기만' 이면 두 길 모두 곡을 읽고 트는 것까지만 되고, 고치는 도구는 부를 때 거절한다.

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

- **키와 로그인은 이 기기에만 있다.** 중계 서버도 우리도 보지 못한다. 대화창은 고른 회사의 서버에 바로 묻는다 (TLS 는 안드로이드의 것, 인증서가 틀리면 붙지 않는다).
- **주소가 곧 열쇠다.** (②) 앱이 만든 무작위 256비트 열쇠 K 는 기기에만 있고, 붙여 넣는 주소에는 `SHA-256("mcp:" + K)` 가 들어간다. 주소를 아는 사람은 도구를 부를 수 있지만 Pulse 행세를 할 수는 없다. '주소 새로 만들기' 를 누르면 예전 주소는 곧바로 끊긴다.
- **곡과 앱에 든 소리만 만진다.** 파일을 읽거나 지우는 도구, 무엇을 사거나 까는 도구는 없다.
- **밖으로 가는 것**: 적은 말, 열어 둔 곡의 트랙 · 음 · 코드 · 손잡이 값, 곡 이름들, AI 가 부탁할 때의 화면 그림과 잰 값. 소리와 다른 파일은 가지 않는다. 받은 회사가 그것을 어떻게 다루는지는 그 회사의 약관을 따른다. ChatGPT 에는 저장하지 말라고 적어 보낸다 (`store: false`).
- **중계 서버**는 말을 전하기만 한다. 적어 두는 것은 도구 목록과 AI 앱의 이름뿐이고, 석 달 동안 오지 않은 앱은 잊는다. 요청 기록도 꺼 둔다 (주소에 비밀이 있다).
- **같은 Wi-Fi 로 바로 잇는 길**은 암호화하지 않는다. 믿는 네트워크에서만 켠다. 브라우저가 부른 것(`Origin` 이 있는 것)은 받지 않는다.
- 열쇠는 구글 백업에 넣지 않는다 (`android/res/xml/backup_rules.xml`): 다른 기기로 따라가면 두 기기가 한 주소를 두고 서로 밀어낸다.

## 팔거나 널리 나눌 때 챙길 것

대화창(①)의 말은 우리를 지나지 않는다. 중계 서버(②)는 우리(Semanti Labs)가 여는 것이라, 쓰는 사람에게 무엇을 다루는지 알려야 한다. 개인정보 처리방침에 적을 내용:

- 다루는 것: 사용자가 AI 연결을 켜고 부탁했을 때 오가는 곡의 내용(트랙 · 음 · 가사 · 곡 이름 · 화면 그림)과 접속할 때의 IP 주소.
- 목적과 기간: 사용자가 고른 AI 앱에 전하는 것뿐이고, 전한 뒤 남기지 않는다. 서버에 남는 것은 도구 목록과 AI 앱의 이름, 길어야 90일.
- 맡긴 곳: Cloudflare (서버가 도는 곳, 해외 포함). 받는 곳: 사용자가 연결한 AI 앱의 회사.
- 그만두기: 앱에서 끄거나 주소를 새로 만들면 바로 끊긴다.

ChatGPT 로그인은 앱을 나눠 주는 쪽이 OpenAI 의 약관(openai.com/policies/sign-in-with-chatgpt-terms, 2026년 9월 29일판)을 지켜야 한다. 지금 이렇게 되어 있고, 바꿀 때도 지킨다:

- 사용자가 자기 요금제를 쓰는 데 우리가 돈을 받지 않는다. 후원을 받더라도 후원한 사람에게만 이 기능을 열어 주면 안 된다.
- 토큰은 이 기기에만 잠가 두고, 이 앱의 일에만 쓴다. 다른 도구에 내주거나 여러 계정을 돌려 가며 한도를 피하게 하지 않는다.
- 무엇이 그 회사로 가는지 잇기 전에 화면에 보인다 (`whatGoesToTheAi`). 로그인할 때 쓰는 이름은 우리 앱의 이름(Pulse)이고, OpenAI 가 만들었거나 보증하는 것처럼 보이는 말 · 로고를 쓰지 않는다.

구글 플레이의 데이터 보안 양식에는 '사용자가 만든 콘텐츠 · 사용자가 부탁할 때 제3자에게 전송 · 전송 중 암호화' 로 적는다. 뒤에서 도는 서비스의 종류(데이터 동기화 · 미디어 재생)도 심사 때 설명해야 한다.
'ChatGPT' · 'Gemini' · 'Claude' 같은 남의 이름은 무엇과 함께 쓸 수 있는지 말할 때만 쓰고, 로고나 그 회사가 만든 것처럼 보이는 말은 쓰지 않는다.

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
| `src/ai/Link.cpp` | 켜고 끄기 · 주소 · 한 일의 기록 |
| `src/ai/Chat.cpp` | 대화: 묻고, 부른 도구를 해 주고, 할 일이 없을 때까지 되풀이한다 |
| `src/ai/Minds.cpp` | 세 서비스의 말 (OpenAI Responses · Gemini generateContent · Claude Messages): 보내는 글, 조금씩 오는 답, 거절하는 까닭 |
| `src/ai/Accounts.cpp` `ChatGptPlan.cpp` | 키와 ChatGPT 로그인 (PKCE · 신원 토큰의 서명 확인 · 토큰 새로 받기) |
| `src/net/Http.cpp` `EventStream.h` `Vault.cpp` `IdToken.cpp` | 멈출 수 있는 HTTP, 조금씩 오는 사건, 잠가 두기, 서명 |
| `src/ui/ChatView.h` `AiPage.h` `AiAppsPage.h` `AiParts.h` | 대화창 · 설정의 AI · 다른 앱과 잇기 |

시험: `PD_SELFTEST_ONLY=ai` (글 · 도구 · 듣기 · MCP · 연결 · 대화), `PD_SELFTEST_ONLY=chat` (대화만), `PD_SELFTEST_ONLY=undo PD_DEED="AI:"` (도구마다 되돌리기가 곡을 그대로 돌려놓는지),
`cd relay && npm test` (진짜 Workers 런타임에 공식 MCP 클라이언트 두 시대의 것을 붙여 본다).
대화창의 시험은 이 기기 안의 흉내 서버와 한다 (`src/tests/FakeMinds.h`). 보내는 글이 회사들의 규격에 맞는지는 공식 SDK 의 타입으로 본다: `tools/check_ai_requests.py`.
기기에서는 시나리오 100(다른 앱과 잇기) · 101(대화창). 101 은 진짜 세 서비스에 틀린 키를 한 번씩 보내 그 서버까지 닿는지도 본다.
