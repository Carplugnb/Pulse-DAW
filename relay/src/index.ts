/**
 * Pulse 중계 서버
 *
 *   Pulse (휴대폰 · 태블릿) ── WebSocket, 앱이 바깥으로 건다 ──▶ /app            ┐
 *                                                                              ├ 방(Room) 하나
 *   Claude 같은 AI 앱 ── MCP (Streamable HTTP) ──▶ /mcp/<연결 주소의 비밀>      ┘
 *
 * AI 앱은 휴대폰에 바로 말을 걸 수 없다 (집 공유기와 통신사 안쪽에 있다). 그래서 둘 다 여기로 온다.
 *
 * 비밀은 둘이고, 하나에서 다른 하나가 나온다:
 *   - 앱의 열쇠 K: 앱이 만든 무작위 256비트. 앱 밖으로는 이 서버에 붙을 때만 나간다.
 *   - 연결 주소의 비밀 M = SHA-256("mcp:" + K). 사람이 AI 앱에 붙여 넣는 주소에 들어간다.
 * M 을 아는 쪽은 도구를 부를 수 있지만 Pulse 행세를 할 수는 없고, 앱이 K 를 새로 만들면 예전 주소는 곧바로 못 쓰게 된다.
 *
 * 곡의 내용은 지나가기만 한다. 적어 두는 것은 앱이 붙을 때 알려 준 도구 목록뿐이다.
 */
import icon from "./icon.png";
import { Room } from "./room";
export { Room };

export interface Env {
  ROOMS: DurableObjectNamespace<Room>;
}

const text = (body: string, status = 200, headers: Record<string, string> = {}) =>
  new Response(body, { status, headers: { "content-type": "text/plain; charset=utf-8", "cache-control": "no-store", ...headers } });

const PAGE = `<!doctype html>
<html lang="ko">
<meta charset="utf-8">
<meta name="viewport" content="width=device-width">
<title>Pulse relay</title>
<link rel="icon" type="image/png" href="/icon.png">
<p>Pulse relay: 휴대폰의 Pulse 와 AI 앱을 이어 주는 서버입니다. 오가는 곡의 내용은 적어 두지 않습니다.</p>
<p><a href="https://github.com/Carplugnb/Pulse-DAW">github.com/Carplugnb/Pulse-DAW</a></p>
</html>
`;

/** 32바이트를 base64url 로 적은 것 */
const SECRET = /^[A-Za-z0-9_-]{43}$/;

export async function addressFor(key: string): Promise<string> {
  const digest = new Uint8Array(await crypto.subtle.digest("SHA-256", new TextEncoder().encode("mcp:" + key)));
  return btoa(String.fromCharCode(...digest)).replaceAll("+", "-").replaceAll("/", "_").replace(/=+$/, "");
}

export default {
  async fetch(request: Request, env: Env): Promise<Response> {
    const { pathname } = new URL(request.url);

    if (pathname === "/app") {
      const key = /^Bearer (.+)$/i.exec(request.headers.get("authorization") ?? "")?.[1]?.trim() ?? "";
      if (!SECRET.test(key)) return text("unauthorized", 401);
      if (request.headers.get("upgrade")?.toLowerCase() !== "websocket") return text("websocket only", 426, { upgrade: "websocket" });
      const room = env.ROOMS.get(env.ROOMS.idFromName(await addressFor(key)));
      return room.fetch("https://room/app", { headers: { upgrade: "websocket" } });
    }

    const address = /^\/mcp\/([^/]+)\/?$/.exec(pathname)?.[1];
    if (address !== undefined && SECRET.test(address)) {
      const room = env.ROOMS.get(env.ROOMS.idFromName(address));
      return room.fetch(new Request("https://room/mcp", request));
    }

    // 사람이 열어 볼 때와, AI 앱이 커넥터 옆에 그릴 아이콘을 찾을 때
    if (pathname === "/icon.png" || pathname === "/favicon.ico")
      return new Response(icon, { headers: { "content-type": "image/png", "cache-control": "public, max-age=86400" } });
    if (pathname === "/")
      return new Response(PAGE, { headers: { "content-type": "text/html; charset=utf-8", "cache-control": "public, max-age=3600" } });
    return text("not found", 404);
  },
} satisfies ExportedHandler<Env>;
