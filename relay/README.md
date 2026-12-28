# Pulse 중계 서버

AI 앱(Claude …)과 휴대폰의 Pulse 를 이어 주는 Cloudflare Worker 다. 무엇을 하는지는 [docs/AI.md](../docs/AI.md), 앱과 주고받는 말은 `src/room.ts` 의 머리글에 있다.

## 여는 법

한 번만 하면 된다. 비밀값을 넣을 것도, 데이터베이스를 만들 것도 없다.

**Cloudflare 화면에서** (컴퓨터에 아무것도 깔지 않아도 된다):

1. [Workers & Pages](https://dash.cloudflare.com/?to=/:account/workers-and-pages) → Create application → GitHub → 이 저장소를 고른다.
2. 프로젝트 이름은 `pulse-relay`, 경로(Path · Root directory)는 `relay`. 나머지는 그대로 두고 Save and Deploy.

그 뒤로는 main 이 바뀔 때마다 저절로 다시 배포된다.

**명령으로**:

```
cd relay
npm install
npx wrangler deploy
```

`wrangler.jsonc` 의 `routes` 가 앱이 아는 주소다. 그 도메인이 같은 Cloudflare 계정에 있으면 배포할 때 저절로 이어진다. 다른 주소를 쓰려면 거기와 `src/ai/Link.h` 의 `relayHost` 를 함께 고친다.

열렸는지는 `https://<주소>/` 를 브라우저로 열어 보면 안다 ("Pulse relay: …").

## 시험

```
npm install
npm run check   # 타입
npm test        # wrangler dev 로 띄워 놓고 가짜 Pulse 와 공식 MCP 클라이언트를 붙여 본다
```
