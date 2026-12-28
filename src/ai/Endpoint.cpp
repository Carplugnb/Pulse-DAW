#include "Endpoint.h"
#include "../ui/Version.h"

namespace pd::ai
{

namespace
{
    /** {"a": 1, …} */
    juce::var object (std::initializer_list<std::pair<const char*, juce::var>> fields)
    {
        auto* o = new juce::DynamicObject();
        for (const auto& [name, value] : fields)
            o->setProperty (name, value);
        return o;
    }
    juce::var list (std::initializer_list<juce::var> items) { return juce::Array<juce::var> (items); }

    constexpr const char* versionKey = "io.modelcontextprotocol/protocolVersion";
    constexpr const char* clientKey = "io.modelcontextprotocol/clientInfo";
    constexpr const char* capabilitiesKey = "io.modelcontextprotocol/clientCapabilities";
    constexpr const char* serverKey = "io.modelcontextprotocol/serverInfo";

    enum Code { parseError = -32700, invalidRequest = -32600, noMethod = -32601, invalidParams = -32602, headerMismatch = -32020, unsupportedVersion = -32022 };

    /** "=?base64?…?=" 로 싸여 온 머리글 값을 푼다 */
    juce::String plain (const juce::String& value)
    {
        if (! value.startsWith ("=?base64?") || ! value.endsWith ("?="))
            return value;
        juce::MemoryOutputStream out;
        return juce::Base64::convertFromBase64 (out, value.substring (9, value.length() - 2)) ? out.toUTF8() : value;
    }

    juce::var property (const juce::var& v, const char* name) { return v.getProperty (name, {}); }
    bool given (const juce::var& v) { return ! v.isVoid() && ! v.isUndefined(); }
}

const juce::StringArray& Endpoint::legacy()
{
    static const juce::StringArray versions { "2025-11-25", "2025-06-18", "2025-03-26", "2024-11-05" };
    return versions;
}

juce::String Endpoint::json (const juce::var& v)
{
    return juce::JSON::toString (v, juce::JSON::FormatOptions().withSpacing (juce::JSON::Spacing::none).withEncoding (juce::JSON::Encoding::utf8));
}

juce::var Endpoint::serverInfo()
{
    return object ({ { "name", "pulse" }, { "title", "Pulse" }, { "version", appVersion }, { "description", "A music studio (DAW) on Android" }, { "websiteUrl", "https://github.com/Carplugnb/Pulse-DAW" },
                     { "icons", list ({ object ({ { "src", "https://pulse-relay.semanti-symptom.org/icon.png" }, { "mimeType", "image/png" }, { "sizes", list ({ juce::var ("96x96") }) } }) }) } });
}

juce::var Endpoint::tools()
{
    juce::Array<juce::var> out;
    for (const auto& t : Tools::list())
        // 지우는 도구만 '지운다' 고 알린다: AI 앱이 물어보고 부르게. 나머지는 되돌리기로 돌아오는 고침이다
        out.add (object ({ { "name", t.name }, { "title", t.title }, { "description", t.description }, { "inputSchema", t.schema },
                           { "annotations", object ({ { "title", t.title }, { "readOnlyHint", t.kind == Kind::reads }, { "destructiveHint", t.kind == Kind::removes },
                                                      { "idempotentHint", t.kind != Kind::changes }, { "openWorldHint", false } }) } }));
    return out;
}

Endpoint::Endpoint (Tools& t, std::function<Level()> level) : tools_ (t), level_ (std::move (level)) {}
Endpoint::~Endpoint() { *alive_ = false; }

void Endpoint::call (const juce::String& name, const juce::var& arguments, const juce::String& client, std::function<void (juce::var)> done)
{
    JUCE_ASSERT_MESSAGE_THREAD
    tools_.call (name, arguments, level_() == Level::change, [this, name, client, done = std::move (done), alive = alive_] (Answer a)
    {
        juce::Array<juce::var> content;
        content.add (object ({ { "type", "text" }, { "text", a.text } }));
        if (a.picture.getSize() > 0)
            content.add (object ({ { "type", "image" }, { "data", juce::Base64::toBase64 (a.picture.getData(), a.picture.getSize()) }, { "mimeType", a.pictureType } }));
        if (alive->load() && onCalled)
            if (const auto* tool = Tools::find (name))
                onCalled (*tool, a, client);
        done (object ({ { "content", content }, { "isError", a.failed } }));
    });
}

void Endpoint::handle (const HttpRequest& request, std::function<void (HttpReply)> reply)
{
    if (request.method != "POST")
        return reply ({ 405, {}, "POST" });

    juce::var message;
    if (juce::JSON::parse (request.body, message).failed() || ! message.isObject())
        return reply ({ 400, json (object ({ { "jsonrpc", "2.0" }, { "id", {} }, { "error", object ({ { "code", (int) (message.isArray() ? invalidRequest : parseError) },
                                                                                                    { "message", message.isArray() ? "Send one message at a time." : "The body is not JSON." } }) } })), {} });

    const auto id = property (message, "id"), params = property (message, "params"), meta = property (params, "_meta");
    const auto method = property (message, "method").toString();
    const auto fail = [&reply, id] (int status, int code, const juce::String& text, const juce::var& data = {})
    {
        auto error = object ({ { "code", code }, { "message", text } });
        if (given (data))
            error.getDynamicObject()->setProperty ("data", data);
        reply ({ status, json (object ({ { "jsonrpc", "2.0" }, { "id", id }, { "error", error } })), {} });
    };

    // 알림과, 우리가 묻지 않은 답은 받았다고만 한다
    if (! given (id))
        return reply ({ method.isNotEmpty() ? 202 : 400, {}, {} });
    if (method.isEmpty())
        return fail (400, invalidRequest, "The message has no method.");

    const auto headerVersion = request.header ("mcp-protocol-version");
    const auto isModern = given (property (meta, versionKey)) || headerVersion == modern;
    auto client = property (property (meta, clientKey), "name").toString();

    if (isModern)
    {
        const auto version = property (meta, versionKey).toString();
        if (version.isEmpty() || ! property (meta, capabilitiesKey).isObject())
            return fail (400, invalidParams, juce::String ("_meta needs ") + (version.isEmpty() ? versionKey : capabilitiesKey) + ".");
        if (headerVersion != version)
            return fail (400, headerMismatch, "Header mismatch: MCP-Protocol-Version is \"" + headerVersion + "\" but the body says \"" + version + "\".");
        if (version != modern)
        {
            juce::Array<juce::var> supported { juce::var (modern) };
            for (const auto& v : legacy())
                supported.add (v);
            return fail (400, unsupportedVersion, "Unsupported protocol version", object ({ { "supported", supported }, { "requested", version } }));
        }
        if (request.header ("mcp-method") != method)
            return fail (400, headerMismatch, "Header mismatch: Mcp-Method is \"" + request.header ("mcp-method") + "\" but the body says \"" + method + "\".");
        if (method == "tools/call" && plain (request.header ("mcp-name")) != property (params, "name").toString())
            return fail (400, headerMismatch, "Header mismatch: Mcp-Name is \"" + request.header ("mcp-name") + "\" but the body says \"" + property (params, "name").toString() + "\".");
    }
    else if (headerVersion.isNotEmpty() && method != "initialize" && ! legacy().contains (headerVersion))
        return fail (400, invalidRequest, "Unsupported protocol version " + headerVersion + ".");

    const auto answer = [&reply, id, isModern] (juce::var result, int fresh = 0)
    {
        if (isModern)
        {
            auto* o = result.getDynamicObject();
            o->setProperty ("resultType", "complete");
            if (fresh > 0)
            {
                o->setProperty ("ttlMs", fresh);
                o->setProperty ("cacheScope", "private");
            }
            o->setProperty ("_meta", object ({ { serverKey, serverInfo() } }));
        }
        reply ({ 200, json (object ({ { "jsonrpc", "2.0" }, { "id", id }, { "result", result } })), {} });
    };
    const auto capabilities = object ({ { "tools", isModern ? object ({}) : object ({ { "listChanged", false } }) } });

    if (isModern && method == "server/discover")
        return answer (object ({ { "supportedVersions", list ({ juce::var (modern) }) }, { "capabilities", capabilities }, { "instructions", Tools::instructions() } }), 3600000);
    if (! isModern && method == "initialize")
    {
        client = property (property (params, "clientInfo"), "name").toString();
        {
            const juce::ScopedLock sl (lock_);
            lastClient_ = client;
        }
        juce::MessageManager::callAsync ([this, client, alive = alive_] { if (alive->load() && onHello) onHello (client); });
        const auto wanted = property (params, "protocolVersion").toString();
        return answer (object ({ { "protocolVersion", legacy().contains (wanted) ? wanted : legacy()[0] }, { "capabilities", capabilities }, { "serverInfo", serverInfo() }, { "instructions", Tools::instructions() } }));
    }
    if (! isModern && method == "ping")
        return answer (object ({}));
    if (method == "tools/list")
        return answer (object ({ { "tools", tools() } }), 60000);
    if (method == "resources/list")
        return answer (object ({ { "resources", list ({}) } }), 3600000);
    if (method == "resources/templates/list")
        return answer (object ({ { "resourceTemplates", list ({}) } }), 3600000);
    if (method == "prompts/list")
        return answer (object ({ { "prompts", list ({}) } }), 3600000);
    if (method != "tools/call")
        return fail (isModern ? 404 : 200, noMethod, "Method not found: " + method);

    const auto name = property (params, "name").toString();
    if (Tools::find (name) == nullptr)
        return fail (200, invalidParams, "Unknown tool: " + name);
    if (client.isEmpty())
    {
        const juce::ScopedLock sl (lock_);
        client = lastClient_;
    }
    juce::MessageManager::callAsync ([this, name, arguments = property (params, "arguments"), client, id, isModern, reply, alive = alive_]
    {
        if (! alive->load())
            return reply ({ 503, {}, {} });
        call (name, given (arguments) ? arguments : object ({}), client, [reply, id, isModern] (juce::var result)
        {
            if (isModern)
            {
                result.getDynamicObject()->setProperty ("resultType", "complete");
                result.getDynamicObject()->setProperty ("_meta", object ({ { serverKey, serverInfo() } }));
            }
            reply ({ 200, json (object ({ { "jsonrpc", "2.0" }, { "id", id }, { "result", result } })), {} });
        });
    });
}

} // namespace pd::ai
