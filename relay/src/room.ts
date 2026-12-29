/**
 * 방 하나 = Pulse 하나. 앱의 WebSocket 을 쥐고 있다가, AI 앱이 도구를 부르면 앱에 넘기고 답을 돌려준다.
 *
 * 앱과 주고받는 말 (글자 한 덩이에 JSON 하나):
 *   앱 → 방   hello   { run, server, instructions, tools, calls }   붙자마자 한 번
 *   방 → 앱   welcome { client }                                    client: 이 주소를 마지막으로 쓴 AI 앱 (아직 없으면 빈 글자)
 *   방 → 앱   seen    { client }                                    AI 앱이 처음 말을 걸었다 (또는 다른 앱으로 바뀌었다)
 *   방 → 앱   call    { id, tool, arguments, client }
 *   앱 → 방   took    { id }                                        받았다 (일을 시작하기 전에 곧바로)
 *   앱 → 방   result  { id, result: { content, isError } }
 *   방 → 앱   got     { id }                                        이제 잊어도 된다
 *   앱 → 방   ping (글자 그대로)      방 → 앱   pong                  방을 깨우지 않고 답한다
 *
 * 휴대폰의 연결은 자주 끊긴다 (Wi-Fi 에서 이동통신으로, 앱을 오가며). 그래도 도구 하나는 꼭 한 번만 돌아야 한다:
 *   run    앱을 켤 때마다 다른 글자. 같으면 하던 일을 이어서 기다리고, 다르면 그 일들은 포기한다
 *   calls  앱이 이미 받은 부름들. 여기 없는 것은 가다가 사라진 것이라 다시 보낸다
 *   took   이것이 곧 오지 않으면 연결이 죽은 것이다 (휴대폰은 말없이 사라지고, 이쪽은 한참 뒤에야 안다): 끊고 다시 붙기를 기다린다
 * 앱은 got 이 올 때까지 답을 쥐고 있다가, 다시 붙으면 또 보낸다. 새 연결이 오면 앞의 연결은 4000 으로 닫는다.
 */
import { DurableObject } from "cloudflare:workers";
import type { Env } from "./index";
import { answer, type Fields, type Hello, type Json } from "./mcp";

const CALL_MS = 230_000; // AI 앱은 도구 하나를 240초까지 기다린다
const RETURN_MS = 8_000; // 앱을 오가느라 잠깐 끊긴 것이면 다시 붙기를 기다린다
const TAKE_MS = 10_000;
const PER_MINUTE = 120;
const AT_ONCE = 8;
const HELLO_BYTES = 256 * 1024;
const FORGET_MS = 90 * 24 * 3_600_000;

const failed = (text: string): Fields => ({ content: [{ type: "text", text }], isError: true });
const AWAY = "Pulse isn't connected right now. Ask the person to open Pulse on their device and check that the AI connection is on (Settings > AI). Then try again.";
const LOST = "The connection to Pulse was lost while it was working. Look at the song (get_song) to see how far it came.";

/** 인사를 마친 연결에 붙여 두는 것 (방이 잠들었다 깨도 남는다) */
interface App {
  run: string;
}
interface Waiting {
  run: string;
  call: string;
  silent: ReturnType<typeof setTimeout> | null; // 받았다는 말을 기다리는 중
  done: (result: Fields) => void;
}

export class Room extends DurableObject<Env> {
  #waiting = new Map<string, Waiting>();
  #arrivals = new Set<() => void>();
  #calls: number[] = [];

  constructor(ctx: DurableObjectState, env: Env) {
    super(ctx, env);
    ctx.setWebSocketAutoResponse(new WebSocketRequestResponsePair("ping", "pong"));
  }

  override async fetch(request: Request): Promise<Response> {
    if (new URL(request.url).pathname === "/app") {
      const { 0: theirs, 1: ours } = new WebSocketPair();
      this.ctx.acceptWebSocket(ours);
      return new Response(null, { status: 101, webSocket: theirs });
    }
    return answer(request, {
      hello: async () => (await this.ctx.storage.get<Hello>("hello")) ?? null,
      call: async (tool, args, client) => this.#call(tool, args, client || ((await this.ctx.storage.get<string>("client")) ?? "")),
      greeted: async (client) => {
        if ((await this.ctx.storage.get("client")) === client) return;
        await this.ctx.storage.put("client", client);
        this.#app()?.send(JSON.stringify({ type: "seen", client }));
      },
    });
  }

  /** 인사를 마친 앱의 연결 */
  #app(): WebSocket | undefined {
    return this.ctx.getWebSockets().find((ws) => ws.readyState === WebSocket.READY_STATE_OPEN && ws.deserializeAttachment() !== null);
  }

  /** 답이 오지 않을 일들을 포기한다 */
  #giveUp(which: (w: Waiting) => boolean): void {
    for (const w of [...this.#waiting.values()]) if (which(w)) w.done(failed(LOST));
  }

  async #appSoon(): Promise<WebSocket | undefined> {
    const now = this.#app();
    if (now !== undefined) return now;
    await new Promise<void>((resolve) => {
      const done = () => {
        clearTimeout(timer);
        this.#arrivals.delete(done);
        resolve();
      };
      const timer = setTimeout(done, RETURN_MS);
      this.#arrivals.add(done);
    });
    return this.#app();
  }

  async #call(tool: string, args: Json, client: string): Promise<Fields> {
    const now = Date.now();
    this.#calls = this.#calls.filter((t) => t > now - 60_000);
    if (this.#calls.length >= PER_MINUTE || this.#waiting.size >= AT_ONCE)
      return failed("Too many calls at once. Wait a moment and go on one step at a time.");
    this.#calls.push(now);

    const app = await this.#appSoon();
    if (app === undefined) return failed(AWAY);
    const id = crypto.randomUUID();
    const call = JSON.stringify({ type: "call", id, tool, arguments: args, client });
    return new Promise<Fields>((resolve) => {
      const done = (result: Fields) => {
        clearTimeout(timer);
        clearTimeout(w.silent);
        this.#waiting.delete(id);
        resolve(result);
      };
      const timer = setTimeout(() => done(failed("Pulse didn't answer in time. It may still be working on it: look at the song (get_song) before trying again.")), CALL_MS);
      const w: Waiting = { run: (app.deserializeAttachment() as App).run, call, silent: null, done };
      this.#waiting.set(id, w);
      this.#send(app, w);
    });
  }

  #send(app: WebSocket, w: Waiting): void {
    clearTimeout(w.silent);
    w.silent = setTimeout(async () => {
      this.#app()?.close(4001, "no answer");
      if ((await this.#appSoon()) === undefined) w.done(failed(AWAY)); // 다시 붙었으면 인사할 때 또 보냈다
    }, TAKE_MS);
    try {
      app.send(w.call);
    } catch {
      // 막 끊겼다: 다시 붙으면 그때 보낸다
    }
  }

  override async webSocketMessage(ws: WebSocket, data: string | ArrayBuffer): Promise<void> {
    if (typeof data !== "string") return ws.close(1003, "text only");
    let message: Fields;
    try {
      message = JSON.parse(data) as Fields;
    } catch {
      return ws.close(1007, "not JSON");
    }
    if (message.type === "hello") {
      if (data.length > HELLO_BYTES || !Array.isArray(message.tools) || typeof message.instructions !== "string") return ws.close(1008, "bad hello");
      for (const old of this.ctx.getWebSockets()) if (old !== ws) old.close(4000, "replaced");
      const hello = { server: message.server ?? {}, instructions: message.instructions, tools: message.tools } as Hello;
      if (JSON.stringify(await this.ctx.storage.get("hello")) !== JSON.stringify(hello)) await this.ctx.storage.put("hello", hello);
      await this.ctx.storage.setAlarm(Date.now() + FORGET_MS);
      const client = (await this.ctx.storage.get<string>("client")) ?? "";
      const run = typeof message.run === "string" ? message.run.slice(0, 64) : "";
      ws.serializeAttachment({ run } satisfies App);
      ws.send(JSON.stringify({ type: "welcome", client }));
      this.#giveUp((w) => w.run !== run); // 껐다 켠 앱은 하던 일을 모른다
      const known = Array.isArray(message.calls) ? message.calls : [];
      for (const [id, w] of this.#waiting)
        if (known.includes(id)) clearTimeout(w.silent);
        else this.#send(ws, w);
      for (const arrived of [...this.#arrivals]) arrived();
    } else if (message.type === "took") {
      clearTimeout(this.#waiting.get(String(message.id))?.silent ?? null);
    } else if (message.type === "result" && typeof message.id === "string") {
      ws.send(JSON.stringify({ type: "got", id: message.id }));
      const result = message.result;
      this.#waiting.get(message.id)?.done(typeof result === "object" && result !== null && !Array.isArray(result) ? result : failed("Pulse sent an answer that can't be read."));
    }
  }

  override async webSocketClose(ws: WebSocket, code: number): Promise<void> {
    // 앱이 하던 일이 있으면 잠깐 기다려 본다: 앱을 오가다 끊긴 것이면 곧 다시 붙어 답을 준다
    if (this.#waiting.size > 0)
      setTimeout(() => {
        if (this.#app() === undefined) this.#giveUp(() => true);
      }, RETURN_MS);
    try {
      ws.close(code === 1005 || code === 1006 ? 1000 : code);
    } catch {
      // 이미 닫혔다
    }
  }

  /** 석 달 동안 오지 않은 앱은 잊는다 */
  override async alarm(): Promise<void> {
    if (this.ctx.getWebSockets().length > 0) await this.ctx.storage.setAlarm(Date.now() + FORGET_MS);
    else await this.ctx.storage.deleteAll();
  }
}
