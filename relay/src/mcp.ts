/**
 * MCP(Model Context Protocol)의 말. 앱 안의 src/ai/Endpoint.cpp 와 같은 규칙이다:
 *   - 2026-07-28 부터: 요청마다 _meta 에 판 번호와 할 수 있는 것을 적어 온다. 인사도 세션도 없다.
 *   - 2025-11-25 까지: initialize 로 시작한다. 세션 번호는 주지 않는다 (줄 의무가 없다).
 * https://modelcontextprotocol.io/specification/2026-07-28
 */

export type Json = null | boolean | number | string | Json[] | { [key: string]: Json | undefined };
export type Fields = { [key: string]: Json | undefined };

/** 앱이 붙을 때 알려 준 것 */
export interface Hello {
  server: Fields;
  instructions: string;
  tools: Fields[];
}
export interface Host {
  /** 이 주소의 앱이 한 번이라도 붙은 적이 있으면 그때 알려 준 것 */
  hello(): Promise<Hello | null>;
  /** client: AI 앱의 이름. 예전 방식의 앱은 인사할 때만 이름을 대므로 빈 글자로 온다 */
  call(tool: string, args: Json, client: string): Promise<Fields>;
  /** AI 앱이 댄 이름 (예전 방식은 인사할 때만, 지금 방식은 요청마다) */
  greeted(client: string): Promise<void>;
}

export const MODERN = "2026-07-28";
export const LEGACY = ["2025-11-25", "2025-06-18", "2025-03-26", "2024-11-05"];
const VERSION = "io.modelcontextprotocol/protocolVersion";
const CLIENT = "io.modelcontextprotocol/clientInfo";
const CAPABILITIES = "io.modelcontextprotocol/clientCapabilities";
const SERVER = "io.modelcontextprotocol/serverInfo";
const LONGEST = 4 * 1024 * 1024;

const isFields = (v: unknown): v is Fields => typeof v === "object" && v !== null && !Array.isArray(v);
const fieldsOf = (v: Json | undefined): Fields => (isFields(v) ? v : {});
const wordOf = (v: Json | undefined): string => (typeof v === "string" ? v : "");

const reply = (status: number, body?: Fields, headers: Record<string, string> = {}) =>
  new Response(body === undefined ? null : JSON.stringify(body), {
    status,
    headers: { "cache-control": "no-store", ...(body === undefined ? {} : { "content-type": "application/json" }), ...headers },
  });

/** "=?base64?…?=" 로 싸여 온 머리글 값 */
function plain(value: string): string {
  const wrapped = /^=\?base64\?(.*)\?=$/.exec(value)?.[1];
  if (wrapped === undefined) return value;
  try {
    return new TextDecoder().decode(Uint8Array.from(atob(wrapped), (c) => c.charCodeAt(0)));
  } catch {
    return value;
  }
}

/** 브라우저 안의 다른 사이트가 부르는 것이면 거절한다 (AI 앱의 서버는 Origin 을 보내지 않거나 https 로 보낸다) */
function originIsFine(origin: string | null): boolean {
  if (origin === null) return true;
  try {
    return new URL(origin).protocol === "https:";
  } catch {
    return false;
  }
}

export async function answer(request: Request, host: Host): Promise<Response> {
  if (!originIsFine(request.headers.get("origin"))) return reply(403);
  if (request.method !== "POST") return reply(405, undefined, { allow: "POST" });
  if (Number(request.headers.get("content-length") ?? 0) > LONGEST) return reply(413);
  const raw = await request.text();
  if (raw.length > LONGEST) return reply(413);

  const hello = await host.hello();
  if (hello === null) return reply(404); // 이 주소를 쓰는 Pulse 가 없다

  let message: Json;
  try {
    message = JSON.parse(raw) as Json;
  } catch {
    return reply(400, { jsonrpc: "2.0", id: null, error: { code: -32700, message: "The body is not JSON." } });
  }
  if (!isFields(message)) return reply(400, { jsonrpc: "2.0", id: null, error: { code: -32600, message: "Send one message at a time." } });

  const id = message.id ?? null;
  const method = wordOf(message.method);
  const params = fieldsOf(message.params);
  const meta = fieldsOf(params._meta);
  const fail = (status: number, code: number, text: string, data?: Fields) =>
    reply(status, { jsonrpc: "2.0", id, error: { code, message: text, ...(data ? { data } : {}) } });

  if (id === null) return reply(method === "" ? 400 : 202); // 알림
  if (method === "") return fail(400, -32600, "The message has no method.");

  const header = (name: string) => request.headers.get(name) ?? "";
  const version = header("mcp-protocol-version");
  const modern = meta[VERSION] !== undefined || version === MODERN;

  if (modern) {
    const wanted = wordOf(meta[VERSION]);
    if (wanted === "" || !isFields(meta[CAPABILITIES])) return fail(400, -32602, `_meta needs ${wanted === "" ? VERSION : CAPABILITIES}.`);
    if (version !== wanted) return fail(400, -32020, `Header mismatch: MCP-Protocol-Version is "${version}" but the body says "${wanted}".`);
    if (wanted !== MODERN) return fail(400, -32022, "Unsupported protocol version", { supported: [MODERN, ...LEGACY], requested: wanted });
    if (header("mcp-method") !== method) return fail(400, -32020, `Header mismatch: Mcp-Method is "${header("mcp-method")}" but the body says "${method}".`);
    if (method === "tools/call" && plain(header("mcp-name")) !== wordOf(params.name))
      return fail(400, -32020, `Header mismatch: Mcp-Name is "${header("mcp-name")}" but the body says "${wordOf(params.name)}".`);
  } else if (version !== "" && method !== "initialize" && !LEGACY.includes(version)) {
    return fail(400, -32600, `Unsupported protocol version ${version}.`);
  }

  // AI 앱이 이 주소를 쓰기 시작했다는 것을 Pulse 의 화면이 알게 한다
  const client = wordOf(fieldsOf(modern ? meta[CLIENT] : params.clientInfo).name).slice(0, 80);
  if (client !== "") await host.greeted(client);

  const answered = (result: Fields, fresh = 0) =>
    reply(200, {
      jsonrpc: "2.0",
      id,
      result: modern
        ? { ...result, resultType: "complete", ...(fresh > 0 ? { ttlMs: fresh, cacheScope: "private" } : {}), _meta: { [SERVER]: hello.server } }
        : result,
    });
  const hour = 3_600_000;

  switch (method) {
    case "server/discover":
      if (modern) return answered({ supportedVersions: [MODERN], capabilities: { tools: {} }, instructions: hello.instructions }, hour);
      break;
    case "initialize":
      if (!modern) {
        const wanted = wordOf(params.protocolVersion);
        return answered({
          protocolVersion: LEGACY.includes(wanted) ? wanted : LEGACY[0],
          capabilities: { tools: { listChanged: false } },
          serverInfo: hello.server,
          instructions: hello.instructions,
        });
      }
      break;
    case "ping":
      if (!modern) return answered({});
      break;
    case "tools/list":
      return answered({ tools: hello.tools }, 60_000);
    case "resources/list":
      return answered({ resources: [] }, hour);
    case "resources/templates/list":
      return answered({ resourceTemplates: [] }, hour);
    case "prompts/list":
      return answered({ prompts: [] }, hour);
    case "tools/call": {
      const name = wordOf(params.name);
      if (!hello.tools.some((t) => t.name === name)) return fail(200, -32602, `Unknown tool: ${name}`);
      return answered(await host.call(name, isFields(params.arguments) ? params.arguments : {}, client));
    }
  }
  return fail(modern ? 404 : 200, -32601, `Method not found: ${method}`);
}
