// 중계 서버를 진짜로 띄워 놓고(wrangler dev) 양쪽에서 말을 걸어 본다: 가짜 Pulse 와, MCP 의 공식 클라이언트 두 시대의 것.
//   npm install && npm test
import assert from "node:assert/strict";
import { spawn } from "node:child_process";
import { createHash, randomBytes } from "node:crypto";
import { after, before, test } from "node:test";
import { fileURLToPath } from "node:url";
import WebSocket from "ws";

const PORT = 8791;
const BASE = `http://127.0.0.1:${PORT}`;
let server;

before(async () => {
  server = spawn("npx", ["wrangler", "dev", "--port", String(PORT), "--ip", "127.0.0.1", "--log-level", "warn"], {
    cwd: fileURLToPath(new URL("..", import.meta.url)),
    stdio: ["ignore", "inherit", "inherit"],
    detached: true,
    env: { ...process.env, CI: "1", WRANGLER_SEND_METRICS: "false" },
  });
  for (let i = 0; i < 240; ++i) {
    try {
      if ((await fetch(BASE)).ok) return;
    } catch {
      // 아직 뜨는 중
    }
    await new Promise((r) => setTimeout(r, 250));
  }
  throw new Error("wrangler dev didn't start");
});
after(() => {
  try {
    process.kill(-server.pid);
  } catch {
    // 이미 끝났다
  }
});

const newKey = () => randomBytes(32).toString("base64url");
const addressOf = (key) => `${BASE}/mcp/${createHash("sha256").update("mcp:" + key).digest("base64url")}`;
const TOOLS = [
  { name: "get_song", title: "곡 살펴보기", description: "Read the song.", inputSchema: { type: "object", properties: {} }, annotations: { readOnlyHint: true } },
  { name: "set_song", title: "곡 설정", description: "Set the tempo.", inputSchema: { type: "object", properties: { bpm: { type: "number" } } }, annotations: { readOnlyHint: false, destructiveHint: false } },
];

/** 가짜 Pulse. onCall 이 돌려준 글을 답으로 보낸다 (undefined 면 답하지 않는다). deaf: 받았다는 말도 하지 않는다 */
class App {
  constructor(key, { run = randomBytes(8).toString("hex"), calls = [], onCall = () => "ok", tools = TOOLS, deaf = false } = {}) {
    this.calls = [];
    this.got = [];
    this.seen = [];
    this.pongs = 0;
    this.closed = new Promise((r) => (this.onClosed = r));
    this.welcome = new Promise((resolve, reject) => {
      this.ws = new WebSocket(`${BASE.replace("http", "ws")}/app`, { headers: { authorization: `Bearer ${key}` } });
      this.ws.on("open", () => this.ws.send(JSON.stringify({ type: "hello", run, calls, server: { name: "pulse", title: "Pulse", version: "0.24.0" }, instructions: "Pulse is a music studio.", tools })));
      this.ws.on("message", async (data) => {
        const text = data.toString();
        if (text === "pong") return void ++this.pongs;
        const m = JSON.parse(text);
        if (m.type === "welcome") {
          this.client = m.client;
          resolve(this);
        }
        if (m.type === "seen") this.seen.push(m.client);
        if (m.type === "got") this.got.push(m.id);
        if (m.type === "call") {
          this.calls.push(m);
          if (deaf) return;
          this.ws.send(JSON.stringify({ type: "took", id: m.id }));
          const answer = await onCall(m);
          if (answer !== undefined) this.answer(m.id, answer);
        }
      });
      this.ws.on("close", (code) => this.onClosed(code));
      this.ws.on("error", reject);
    });
  }
  answer(id, text, isError = false) {
    this.ws.send(JSON.stringify({ type: "result", id, result: { content: [{ type: "text", text }], isError } }));
  }
  close() {
    this.ws.close();
    return this.closed;
  }
}

const VERSION = "2026-07-28";
const post = (url, body, headers = {}) =>
  fetch(url, { method: "POST", headers: { "content-type": "application/json", accept: "application/json, text/event-stream", ...headers }, body: typeof body === "string" ? body : JSON.stringify(body) });
const old = (method, params, id = 1) => ({ jsonrpc: "2.0", id, method, ...(params ? { params } : {}) });
const modern = (url, method, params = {}, { version = VERSION, headers = {}, meta = {} } = {}) =>
  post(
    url,
    old(method, { ...params, _meta: { "io.modelcontextprotocol/protocolVersion": version, "io.modelcontextprotocol/clientCapabilities": {}, "io.modelcontextprotocol/clientInfo": { name: "test", version: "1" }, ...meta } }),
    { "mcp-protocol-version": version, "mcp-method": method, ...(method === "tools/call" ? { "mcp-name": params.name } : {}), ...headers },
  );

test("주소를 모르면 아무것도 없다", async () => {
  assert.equal((await post(`${BASE}/mcp/${"a".repeat(43)}`, old("ping"))).status, 404); // 그런 Pulse 가 없다
  assert.equal((await post(`${BASE}/mcp/short`, old("ping"))).status, 404);
  assert.equal((await fetch(`${BASE}/.well-known/oauth-protected-resource`)).status, 404); // 로그인 없는 커넥터
  assert.equal((await fetch(`${BASE}/app`)).status, 401);
  assert.equal((await fetch(`${BASE}/app`, { headers: { authorization: `Bearer ${newKey()}` } })).status, 426);
  assert.equal((await fetch(`${BASE}/app`, { headers: { authorization: "Bearer guess" } })).status, 401);
});

test("첫 화면과 아이콘", async () => {
  const page = await fetch(BASE);
  assert.match(await page.text(), /<title>Pulse relay<\/title>/);
  for (const path of ["/icon.png", "/favicon.ico"]) {
    const r = await fetch(BASE + path);
    assert.equal(r.headers.get("content-type"), "image/png");
    assert.deepEqual([...new Uint8Array(await r.arrayBuffer()).slice(1, 4)], [0x50, 0x4e, 0x47]);
  }
});

test("연결 주소로는 Pulse 행세를 할 수 없다", async () => {
  const key = newKey();
  const app = await new App(key).welcome;
  const secret = addressOf(key).split("/").pop();
  const thief = await new App(secret).welcome; // 붙기는 하지만 다른 방이다
  const r = await (await post(addressOf(key), old("tools/call", { name: "get_song" }))).json();
  assert.equal(r.result.content[0].text, "ok");
  assert.equal(app.calls.length, 1);
  assert.equal(thief.calls.length, 0);
  await Promise.all([app.close(), thief.close()]);
});

test("예전 방식: initialize 로 시작한다", async () => {
  const key = newKey(), url = addressOf(key);
  const app = await new App(key, { onCall: (m) => `${m.tool} ${JSON.stringify(m.arguments)}` }).welcome;
  const hi = await (await post(url, old("initialize", { protocolVersion: "2025-06-18", capabilities: {}, clientInfo: { name: "claude-ai", version: "1" } }))).json();
  assert.equal(hi.result.protocolVersion, "2025-06-18");
  assert.equal(hi.result.serverInfo.name, "pulse");
  assert.equal(hi.result.instructions, "Pulse is a music studio.");
  const note = await post(url, { jsonrpc: "2.0", method: "notifications/initialized" });
  assert.equal(note.status, 202);
  assert.equal(await note.text(), "");
  assert.deepEqual((await (await post(url, old("ping"))).json()).result, {});
  const list = await (await post(url, old("tools/list"))).json();
  assert.deepEqual(list.result, { tools: TOOLS });
  const call = await (await post(url, old("tools/call", { name: "set_song", arguments: { bpm: 90 } }, "seven"))).json();
  assert.equal(call.id, "seven");
  assert.equal(app.calls[0].client, "claude-ai"); // 인사할 때 댄 이름
  assert.deepEqual(call.result, { content: [{ type: "text", text: 'set_song {"bpm":90}' }], isError: false });
  assert.equal((await (await post(url, old("tools/call", { name: "nope" }))).json()).error.code, -32602);
  assert.equal((await (await post(url, old("no/such"))).json()).error.code, -32601);
  assert.equal((await post(url, old("tools/list"), { "mcp-protocol-version": "1999-01-01" })).status, 400);
  assert.equal((await (await post(url, old("initialize", { protocolVersion: "1999-01-01" }))).json()).result.protocolVersion, "2025-11-25");
  await app.close();
});

test("지금 방식: 요청마다 판 번호를 적는다", async () => {
  const key = newKey(), url = addressOf(key);
  const app = await new App(key).welcome;
  const found = await (await modern(url, "server/discover")).json();
  assert.deepEqual(found.result.supportedVersions, [VERSION]);
  assert.equal(found.result.resultType, "complete");
  assert.equal(found.result._meta["io.modelcontextprotocol/serverInfo"].name, "pulse");
  const list = await (await modern(url, "tools/list")).json();
  assert.equal(list.result.tools.length, 2);
  assert.equal(list.result.cacheScope, "private");
  assert.ok(list.result.ttlMs > 0);
  const call = await (await modern(url, "tools/call", { name: "get_song", arguments: {} })).json();
  assert.equal(call.result.content[0].text, "ok");
  assert.equal(app.calls[0].client, "test");
  const wrapped = `=?base64?${Buffer.from("get_song").toString("base64")}?=`;
  assert.equal((await modern(url, "tools/call", { name: "get_song" }, { headers: { "mcp-name": wrapped } })).status, 200);

  const wrong = async (r, status, code) => {
    const got = await r;
    assert.equal(got.status, status);
    const body = await got.json();
    assert.equal(body.error.code, code);
    return body.error;
  };
  await wrong(modern(url, "tools/call", { name: "get_song" }, { headers: { "mcp-name": "set_song" } }), 400, -32020);
  await wrong(modern(url, "tools/list", {}, { headers: { "mcp-method": "tools/call" } }), 400, -32020);
  await wrong(modern(url, "tools/list", {}, { headers: { "mcp-protocol-version": "2025-06-18" } }), 400, -32020);
  const newer = await wrong(modern(url, "tools/list", {}, { version: "2027-05-01" }), 400, -32022);
  assert.equal(newer.data.requested, "2027-05-01");
  assert.ok(newer.data.supported.includes(VERSION));
  await wrong(modern(url, "tools/list", {}, { meta: { "io.modelcontextprotocol/clientCapabilities": undefined } }), 400, -32602);
  await wrong(modern(url, "tasks/get"), 404, -32601);
  await wrong(modern(url, "initialize"), 404, -32601);
  assert.equal(app.calls.length, 2); // 틀린 요청은 앱까지 가지 않는다
  await app.close();
});

test("AI 앱이 처음 말을 걸면 Pulse 에 알린다", async () => {
  const key = newKey(), url = addressOf(key);
  const app = await new App(key).welcome;
  assert.equal(app.client, "");
  const hello = (name) => post(url, old("initialize", { protocolVersion: "2025-11-25", capabilities: {}, clientInfo: { name, version: "1" } }));
  await hello("claude-ai");
  await hello("claude-ai");
  await modern(url, "tools/list");
  await modern(url, "tools/list");
  while (app.seen.length < 2) await new Promise((r) => setTimeout(r, 20));
  assert.deepEqual(app.seen, ["claude-ai", "test"], "바뀔 때만");
  await app.close();
  const back = await new App(key).welcome;
  assert.equal(back.client, "test", "다시 붙으면 인사에 들어 있다");
  await back.close();
});

test("HTTP 의 예의", async () => {
  const key = newKey(), url = addressOf(key);
  const app = await new App(key).welcome;
  assert.equal((await fetch(url)).status, 405);
  assert.equal((await fetch(url, { method: "DELETE" })).status, 405);
  assert.equal((await post(url, "not json")).status, 400);
  assert.equal((await post(url, [old("ping")])).status, 400);
  assert.equal((await post(url, old("ping"), { origin: "http://evil.example" })).status, 403);
  assert.equal((await post(url, old("ping"), { origin: "null" })).status, 403);
  assert.equal((await post(url, old("ping"), { origin: "https://claude.ai" })).status, 200);
  const big = "x".repeat(4 * 1024 * 1024 + 10);
  const pieces = await fetch(url, { method: "POST", duplex: "half", headers: { "content-type": "application/json" }, body: new Blob([big]).stream() }); // 길이를 적지 않고
  assert.equal(pieces.status, 413);
  // 길이를 보고 받기 전에 거절하면, 시험용 서버의 프록시는 그 답을 끊김이나 500 으로 바꾸기도 한다
  assert.ok([413, 500].includes(await post(url, big).then((r) => r.status, () => 413)));
  await app.close();
});

test("Pulse 가 없으면 목록은 보여 주고, 부르면 켜 달라고 한다", async () => {
  const key = newKey(), url = addressOf(key);
  const app = await new App(key).welcome;
  await app.close();
  assert.equal((await (await post(url, old("tools/list"))).json()).result.tools.length, 2);
  const start = Date.now();
  const r = await (await post(url, old("tools/call", { name: "get_song" }))).json();
  assert.equal(r.result.isError, true);
  assert.match(r.result.content[0].text, /open Pulse/);
  assert.ok(Date.now() - start > 7000, "잠깐은 기다려 본다");
});

test("잠깐 끊긴 동안 온 부름은 다시 붙으면 간다", async () => {
  const key = newKey(), url = addressOf(key);
  await (await new App(key, { run: "r1" }).welcome).close();
  const asked = post(url, old("tools/call", { name: "get_song" }));
  await new Promise((r) => setTimeout(r, 1500));
  const back = await new App(key, { run: "r1" }).welcome;
  assert.equal((await (await asked).json()).result.content[0].text, "ok");
  assert.equal(back.calls.length, 1);
  await back.close();
});

test("일하는 사이에 끊겨도 꼭 한 번만 돌고 답은 온다", async () => {
  const key = newKey(), url = addressOf(key);
  const first = await new App(key, { run: "r2", onCall: () => undefined }).welcome; // 받아 놓고 아직 답하지 않는다
  const asked = post(url, old("tools/call", { name: "set_song", arguments: { bpm: 80 } }));
  while (first.calls.length === 0) await new Promise((r) => setTimeout(r, 20));
  const { id } = first.calls[0];
  await first.close();
  const second = await new App(key, { run: "r2", calls: [id] }).welcome; // 이미 받은 부름이라고 알린다
  await new Promise((r) => setTimeout(r, 300));
  assert.equal(second.calls.length, 0, "다시 보내지 않는다");
  second.answer(id, "done after coming back");
  assert.equal((await (await asked).json()).result.content[0].text, "done after coming back");
  while (second.got.length === 0) await new Promise((r) => setTimeout(r, 20));
  assert.deepEqual(second.got, [id]);
  await second.close();
});

test("가다가 사라진 부름은 다시 보내고, 껐다 켠 앱의 일은 포기한다", async () => {
  const key = newKey(), url = addressOf(key);
  const first = await new App(key, { run: "r3", onCall: () => undefined }).welcome;
  const asked = post(url, old("tools/call", { name: "get_song" }));
  while (first.calls.length === 0) await new Promise((r) => setTimeout(r, 20));
  const second = await new App(key, { run: "r3", onCall: () => "second try" }).welcome; // 받은 적이 없다고 한다
  assert.equal((await (await asked).json()).result.content[0].text, "second try");
  assert.equal(await first.closed, 4000, "앞의 연결은 밀려난다");

  const lost = post(url, old("tools/call", { name: "get_song" }));
  second.calls.length = 0;
  await lost; // second 가 답한다
  const quiet = await new App(key, { run: "r3", onCall: () => undefined }).welcome;
  const dropped = post(url, old("tools/call", { name: "get_song" }));
  while (quiet.calls.length === 0) await new Promise((r) => setTimeout(r, 20));
  const restarted = await new App(key, { run: "r4" }).welcome;
  const r = await (await dropped).json();
  assert.equal(r.result.isError, true);
  assert.match(r.result.content[0].text, /was lost/);
  assert.equal(restarted.calls.length, 0);
  await restarted.close();
});

test("말없이 사라진 앱의 연결은 끊고, 다시 붙으면 그쪽에 보낸다", async () => {
  const key = newKey(), url = addressOf(key);
  const gone = await new App(key, { run: "r5", deaf: true }).welcome; // 연결은 열려 있는데 아무 말이 없다
  const start = Date.now();
  const asked = post(url, old("tools/call", { name: "get_song" }));
  assert.equal(await gone.closed, 4001);
  assert.ok(Date.now() - start < 14000);
  const back = await new App(key, { run: "r5" }).welcome;
  assert.equal((await (await asked).json()).result.content[0].text, "ok");
  assert.equal(back.calls.length, 1);
  await back.close();

  const deaf = await new App(key, { run: "r6", deaf: true }).welcome;
  const r = await (await post(url, old("tools/call", { name: "get_song" }))).json(); // 다시 붙지도 않는다
  assert.match(r.result.content[0].text, /open Pulse/);
  assert.equal(await deaf.closed, 4001);
});

test("살아 있는지 묻는 말에는 방을 깨우지 않고 답한다", async () => {
  const app = await new App(newKey()).welcome;
  app.ws.send("ping");
  while (app.pongs === 0) await new Promise((r) => setTimeout(r, 20));
  await app.close();
});

test("이상한 앱은 내보낸다", async () => {
  const key = newKey();
  const raw = new WebSocket(`${BASE.replace("http", "ws")}/app`, { headers: { authorization: `Bearer ${key}` } });
  await new Promise((r) => raw.on("open", r));
  const closed = new Promise((r) => raw.on("close", r));
  raw.send("not json");
  assert.equal(await closed, 1007);
  assert.equal((await post(addressOf(key), old("ping"))).status, 404); // 아무것도 남지 않았다
});

test("한꺼번에 여덟까지", async () => {
  const key = newKey(), url = addressOf(key);
  const app = await new App(key, { onCall: () => new Promise((r) => setTimeout(() => r("slow"), 1500)) }).welcome;
  const all = await Promise.all(Array.from({ length: 10 }, async () => (await (await post(url, old("tools/call", { name: "get_song" }))).json()).result));
  assert.equal(all.filter((r) => !r.isError).length, 8);
  assert.match(all.find((r) => r.isError).content[0].text, /Too many/);
  await app.close();
});

test("공식 클라이언트 (예전 SDK)", async () => {
  const { Client } = await import("@modelcontextprotocol/sdk/client/index.js");
  const { StreamableHTTPClientTransport } = await import("@modelcontextprotocol/sdk/client/streamableHttp.js");
  const key = newKey();
  const app = await new App(key, { onCall: (m) => `bpm ${m.arguments.bpm}` }).welcome;
  const client = new Client({ name: "old-client", version: "1.0.0" });
  await client.connect(new StreamableHTTPClientTransport(new URL(addressOf(key))));
  assert.equal(client.getServerVersion().name, "pulse");
  assert.equal((await client.listTools()).tools.length, 2);
  const r = await client.callTool({ name: "set_song", arguments: { bpm: 128 } });
  assert.equal(r.content[0].text, "bpm 128");
  await client.close();
  await app.close();
});

test("공식 클라이언트 (지금 SDK)", async () => {
  const { Client, StreamableHTTPClientTransport } = await import("@modelcontextprotocol/client");
  const key = newKey();
  const app = await new App(key, { onCall: (m) => `bpm ${m.arguments.bpm} for ${m.client}` }).welcome;
  const client = new Client({ name: "new-client", version: "1.0.0" }, { versionNegotiation: { mode: "auto" } });
  await client.connect(new StreamableHTTPClientTransport(new URL(addressOf(key))));
  assert.equal((await client.listTools()).tools.length, 2);
  const r = await client.callTool({ name: "set_song", arguments: { bpm: 99 } });
  assert.equal(r.content[0].text, "bpm 99 for new-client");
  assert.equal(client.getProtocolEra?.() ?? "modern", "modern");
  await client.close();
  await app.close();
});
