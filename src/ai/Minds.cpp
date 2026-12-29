#include "Minds.h"
#include "Endpoint.h"
#include "Json.h"

namespace pd::ai
{

juce::String idOf (Who w) { return w == Who::chatgpt ? "chatgpt" : w == Who::gemini ? "gemini" : "claude"; }
juce::String nameOf (Who w) { return w == Who::chatgpt ? "ChatGPT" : w == Who::gemini ? "Gemini" : "Claude"; }

std::optional<Who> whoIs (const juce::String& id)
{
    for (const auto w : everyone)
        if (idOf (w) == id)
            return w;
    return {};
}

juce::String tell (const Trouble& t, Who w, bool plan)
{
    const auto u8 = [] (const char* s) { return juce::String::fromUTF8 (s); };
    const auto name = nameOf (w);
    switch (t.kind)
    {
        case Trouble::Kind::none: return {};
        case Trouble::Kind::offline: return name + u8 (" 에 닿지 못했어요. 인터넷을 확인하고 다시 해 주세요.");
        case Trouble::Kind::signIn: return plan ? u8 ("ChatGPT 에 다시 로그인해 주세요.") : name + u8 (" 가 이 키를 받아 주지 않아요. 키를 다시 확인해 주세요.");
        case Trouble::Kind::plan: return plan ? u8 ("이 계정으로는 ChatGPT 요금제를 쓸 수 없어요. Plus 나 Pro 같은 요금제인지 확인해 주세요.") : u8 ("이 계정이나 지역에서는 ") + name + u8 (" 를 쓸 수 없어요.");
        case Trouble::Kind::credit: return name + u8 (" API 에 채워 둔 크레딧이 없어요. ") + (w == Who::chatgpt ? "platform.openai.com" : "platform.claude.com") + u8 (" 에서 채우면 이어서 쓸 수 있어요.");
        case Trouble::Kind::limit:
            if (plan)
                return u8 ("ChatGPT 요금제에서 쓸 수 있는 양을 다 썼어요. 언제 다시 되는지는 ChatGPT 의 사용량에서 볼 수 있어요.");
            return t.waitSeconds > 0 ? name + u8 (" 에 너무 자주 물었어요. ") + juce::String (t.waitSeconds) + u8 ("초 뒤에 다시 해 주세요.")
                                     : name + u8 (" 에서 쓸 수 있는 양을 다 썼어요. 내일 다시 하거나 다른 모델을 골라 주세요.");
        case Trouble::Kind::busy: return name + u8 (" 가 지금 바빠요. 조금 뒤에 다시 해 주세요.");
        case Trouble::Kind::model: return u8 ("이 모델은 쓸 수 없어요. 다른 모델을 골라 주세요.");
        case Trouble::Kind::blocked: return name + u8 (" 의 안전 규칙에 걸려서 답하지 못했어요. 다르게 적어 보세요.");
        case Trouble::Kind::tooLong: return u8 ("대화가 너무 길어졌어요. 새 대화를 시작해 주세요.");
        case Trouble::Kind::other: break;
    }
    return name + u8 (" 가 받아 주지 않았어요") + (t.detail.isNotEmpty() ? ": " + t.detail.substring (0, 160) : juce::String (".")); 
}

namespace
{
    using Kind = Trouble::Kind;

    /** 목록의 첫 것 (목록이 아니거나 비었으면 빈 것) */
    juce::var first (const juce::var& v)
    {
        const auto* a = v.getArray();
        return a != nullptr ? a->getFirst() : juce::var();
    }

    /** 오류를 담은 답의 본문. 목록으로 싸여 오기도 한다 */
    juce::var errorIn (const net::Reply& r)
    {
        const auto v = r.json();
        return v.isArray() ? first (v) : v;
    }

    /** "1h2m3.5s" · "20ms" · "34s" 로 시작하는 글 → 초 (올림) */
    int secondsIn (const juce::String& text)
    {
        auto t = text.getCharPointer();
        for (double sum = 0.0;;)
        {
            juce::String digits, unit;
            while (t.isDigit() || *t == '.')
                digits += t.getAndAdvance();
            while (t.isLetter())
                unit += t.getAndAdvance();
            if (digits.isEmpty() || unit.isEmpty())
                return (int) std::ceil (sum);
            sum += digits.getDoubleValue() * (unit == "ms" ? 0.001 : unit == "m" ? 60.0 : unit == "h" ? 3600.0 : 1.0);
        }
    }

    /** "retry-after: 12" (초) */
    int secondsToWait (const net::Reply& r) { return juce::jlimit (0, 86400, (int) std::ceil (r.headers["retry-after"].getDoubleValue())); }

    Trouble troubleByStatus (int status)
    {
        if (status == 0)
            return { Kind::offline };
        if (status == 401)
            return { Kind::signIn };
        if (status == 403)
            return { Kind::plan };
        if (status == 404)
            return { Kind::model };
        if (status == 413)
            return { Kind::tooLong };
        if (status == 429)
            return { Kind::limit };
        return { status >= 500 ? Kind::busy : Kind::other };
    }

    /** 이름의 판 번호: "gpt-6.2-sol" → 6.2 */
    double versionIn (const juce::String& id)
    {
        const auto at = id.indexOfAnyOf ("0123456789");
        return at < 0 ? 0.0 : id.substring (at).getDoubleValue();
    }

    /** 나중 답에 섞이지 않게 null 인 칸을 뺀다 (어떤 칸은 null 을 받지 않는다) */
    juce::var withoutNulls (const juce::var& v)
    {
        if (const auto* a = v.getArray())
        {
            juce::Array<juce::var> out;
            for (const auto& x : *a)
                out.add (withoutNulls (x));
            return out;
        }
        if (const auto* o = v.getDynamicObject())
        {
            const auto out = object ({});
            for (const auto& [name, value] : o->getProperties())
                if (given (value))
                    out.getDynamicObject()->setProperty (name, withoutNulls (value));
            return out;
        }
        return v;
    }

    //==============================================================================
    /** OpenAI Responses. 키로도, 사용자의 ChatGPT 요금제로도 (그때는 보낼 수 있는 칸이 조금 적다) */
    struct OpenAi : Mind
    {
        explicit OpenAi (bool p) : plan (p) { base = "https://api.openai.com/v1"; }

        net::Exchange to (const char* path, const juce::String& key) const
        {
            net::Exchange x;
            x.address = base + path;
            x.headers = { "Authorization: Bearer " + key };
            return x;
        }

        static juce::var message (const char* role, const juce::var& content) { return object ({ { "type", "message" }, { "role", role }, { "content", content } }); }

        net::Exchange ask (const Ask& a) const override
        {
            juce::Array<juce::var> input, tools;
            // 안내는 instructions 칸이 아니라 맨 앞의 말로: 앞부분이 늘 같아야 기억해 둔 것을 싸게 다시 쓴다
            input.add (message ("developer", list ({ object ({ { "type", "input_text" }, { "text", a.instructions } }) })));
            for (const auto& s : *a.past)
            {
                if (s.kind == Step::Kind::person)
                    input.add (message ("user", list ({ object ({ { "type", "input_text" }, { "text", s.text } }) })));
                else if (s.kind == Step::Kind::results)
                    for (const auto& r : s.results)
                        input.add (object ({ { "type", "function_call_output" }, { "call_id", r.call.id }, { "output", output (r.content) } }));
                else if (const auto* items = s.kept.getArray())
                    for (const auto& item : *items)
                        input.add (item);
                else if (s.text.isNotEmpty())
                    input.add (message ("assistant", s.text));
            }
            for (const auto& t : a.tools)
                tools.add (object ({ { "type", "function" }, { "name", t.name }, { "description", t.description }, { "parameters", t.schema }, { "strict", false } }));

            auto x = to ("/responses", a.key);
            x.method = "POST";
            x.headers.addArray ({ "Content-Type: application/json", "Accept: text/event-stream" });
            x.silenceMs = 180000; // 오래 생각하는 동안에는 아무것도 오지 않는다
            const auto body = object ({ { "model", a.model.id }, { "input", input }, { "tools", tools }, { "store", false }, { "stream", true },
                                        { "include", list ({ "reasoning.encrypted_content" }) }, { "prompt_cache_key", a.talk } });
            x.body = Endpoint::json (body);
            return x;
        }

        static juce::var output (const juce::var& content)
        {
            juce::Array<juce::var> out;
            if (const auto* parts = content.getArray())
                for (const auto& p : *parts)
                    out.add (p["type"].toString() == "image" ? object ({ { "type", "input_image" }, { "image_url", "data:" + p["mimeType"].toString() + ";base64," + p["data"].toString() }, { "detail", "auto" } })
                                                             : object ({ { "type", "input_text" }, { "text", p["text"] } }));
            return out.size() == 1 && out[0]["type"].toString() == "input_text" ? out[0]["text"] : juce::var (out);
        }

        void read (const juce::String&, const juce::String& data, Turn& t) const override
        {
            const auto e = juce::JSON::parse (data);
            const auto type = e["type"].toString();
            if (! t.kept.isArray())
                t.kept = juce::Array<juce::var>();
            if (type == "response.output_text.delta" || type == "response.refusal.delta")
            {
                // 답이 여러 도막이면 (하는 중의 말 · 마지막 말) 줄을 띄운다
                const auto item = e["item_id"].toString();
                if (t.text.isNotEmpty() && given (t.work) && t.work.toString() != item)
                    t.text << "\n\n";
                t.work = item;
                t.text << e["delta"].toString();
            }
            else if (type == "response.output_item.added" && e["item"]["type"].toString() == "function_call")
                t.preparing = e["item"]["name"].toString();
            else if (type == "response.output_item.done")
                take (e["item"], t);
            else if (type == "response.completed" || type == "response.incomplete")
            {
                const auto r = e["response"];
                if (t.kept.size() == 0)
                    if (const auto* items = r["output"].getArray())
                        for (const auto& item : *items)
                            take (item, t);
                t.in = (juce::int64) r["usage"]["input_tokens"];
                t.cached = (juce::int64) r["usage"]["input_tokens_details"]["cached_tokens"];
                t.out = (juce::int64) r["usage"]["output_tokens"];
                t.whole = true;
                t.cut = type == "response.incomplete";
                if (r["incomplete_details"]["reason"].toString() == "content_filter")
                    t.trouble = { Kind::blocked };
            }
            else if (type == "response.failed")
                t.trouble = byCode (e["response"]["error"], 0);
            else if (type == "error")
                t.trouble = byCode (e["error"].isObject() ? e["error"] : e, 0);
        }

        static void take (const juce::var& item, Turn& t)
        {
            t.kept.append (withoutNulls (item));
            if (item["type"].toString() != "function_call")
                return;
            t.calls.push_back ({ item["call_id"].toString(), item["name"].toString(), item["arguments"].toString() });
            t.preparing = {};
        }

        static Trouble byCode (const juce::var& error, int status)
        {
            const auto code = error["code"].toString(), text = error["message"].toString();
            auto t = troubleByStatus (status == 0 ? 400 : status);
            if (code == "insufficient_quota" || code == "billing_not_active" || code == "billing_hard_limit_reached")
                t.kind = Kind::credit;
            else if (code == "subscription_sharing_user_not_eligible" || code == "unsupported_country_region_territory")
                t.kind = Kind::plan;
            else if (code == "subscription_sharing_usage_limit_exceeded" || code == "rate_limit_exceeded")
                t.kind = Kind::limit;
            else if (code == "model_not_found" || (code == "subscription_sharing_unsupported_capability" && error["param"].toString() == "model"))
                t.kind = Kind::model;
            else if (code == "context_length_exceeded")
                t.kind = Kind::tooLong;
            else if (code == "server_error" || code == "server_is_overloaded" || code == "slow_down" || code == "subscription_sharing_usage_unavailable" || code == "subscription_sharing_user_unavailable")
                t.kind = Kind::busy;
            else if (code == "invalid_prompt" || code.endsWith ("_policy") || code.endsWith ("_policy_violation"))
                t.kind = Kind::blocked;
            if (t.kind == Kind::limit)
                t.waitSeconds = secondsIn (text.fromFirstOccurrenceOf ("try again in ", false, true));
            t.detail = text;
            return t;
        }

        Trouble trouble (const net::Reply& r) const override
        {
            if (r.status == 0)
                return { Kind::offline };
            const auto v = errorIn (r);
            auto t = v["error"].isObject() ? byCode (v["error"], r.status) : troubleByStatus (r.status);
            if (t.detail.isEmpty())
                t.detail = v["detail"].isString() ? v["detail"].toString() : r.body.substring (0, 300);
            if (const auto wait = secondsToWait (r); wait > 0 && t.kind == Kind::limit)
                t.waitSeconds = wait;
            return t;
        }

        net::Exchange askModels (const juce::String& key) const override { return to ("/models", key); }

        std::vector<Model> readModels (const juce::var& answer) const override
        {
            std::vector<Model> out;
            // 요금제로 이은 계정에는 고를 수 있는 것만, 그쪽이 정한 차례로 온다
            if (const auto* items = answer["models"].getArray())
            {
                for (const auto& m : *items)
                    if (m["visibility"].toString() == "list" && (! given (m["supported_in_api"]) || (bool) m["supported_in_api"]))
                        out.push_back ({ m["slug"].toString(), m["display_name"].toString().isNotEmpty() ? m["display_name"].toString() : m["slug"].toString() });
                return out;
            }
            // 키로 이으면 온갖 것이 다 온다: 말을 나누는 GPT 만, 새것부터
            std::vector<std::pair<juce::int64, juce::String>> found;
            if (const auto* items = answer["data"].getArray())
                for (const auto& m : *items)
                {
                    const auto id = m["id"].toString();
                    auto fits = id.startsWith ("gpt-") && versionIn (id) >= 5.0 && ! id.containsAnyOf (":/");
                    for (const auto* no : { "audio", "realtime", "transcribe", "tts", "image", "search", "instruct", "codex", "chat", "-pro", "live", "translate", "oss" })
                        fits = fits && ! id.contains (no);
                    const auto tail = id.fromLastOccurrenceOf ("-", false, false);
                    fits = fits && ! (tail.length() == 2 && tail.containsOnly ("0123456789")); // 날짜를 박아 둔 같은 모델 (…-2026-11-17)
                    if (fits)
                        found.push_back ({ (juce::int64) m["created"], id });
                }
            std::sort (found.begin(), found.end(), [] (auto& a, auto& b) { return a.first != b.first ? a.first > b.first : a.second.compareNatural (b.second) > 0; });
            for (const auto& [when, id] : found)
            {
                juce::ignoreUnused (when);
                auto name = id.replaceSection (0, 3, "GPT");
                if (const auto dash = name.indexOfChar (4, '-'); dash > 0)
                    name = name.substring (0, dash) + " " + name.substring (dash + 1, dash + 2).toUpperCase() + name.substring (dash + 2);
                out.push_back ({ id, name });
            }
            // 처음 고르는 것: 값과 솜씨가 가운데인 sol, 그 가운데 가장 새것
            auto best = out.end();
            for (auto i = out.begin(); i != out.end(); ++i)
                if (i->id.endsWith ("-sol") && (best == out.end() || versionIn (i->id) > versionIn (best->id)))
                    best = i;
            if (best != out.end())
                std::rotate (out.begin(), best, best + 1);
            return out;
        }

        const bool plan;
    };

    //==============================================================================
    struct Gemini : Mind
    {
        Gemini() { base = "https://generativelanguage.googleapis.com/v1beta"; }

        /** 3 부터는 도구의 결과 안에 그림을 넣는다. 그 전의 것은 곁에 따로 */
        static bool picturesInside (const juce::String& model) { const auto v = versionIn (model); return v >= 3.0 || v == 0.0; }

        net::Exchange ask (const Ask& a) const override
        {
            juce::Array<juce::var> contents, tools;
            const auto said = [] (const char* role, const juce::var& parts) { return object ({ { "role", role }, { "parts", parts } }); };
            const auto words = [] (const juce::String& text) { return list ({ object ({ { "text", text } }) }); };
            for (const auto& s : *a.past)
            {
                if (s.kind == Step::Kind::person)
                    contents.add (said ("user", words (s.text)));
                else if (s.kind == Step::Kind::results)
                    contents.add (said ("user", results (s, picturesInside (a.model.id))));
                else if (s.kept.isObject())
                    contents.add (s.kept);
                else if (s.text.isNotEmpty())
                    contents.add (said ("model", words (s.text)));
            }
            for (const auto& t : a.tools)
                tools.add (object ({ { "name", t.name }, { "description", t.description }, { "parametersJsonSchema", t.schema } }));

            net::Exchange x;
            x.method = "POST";
            x.address = base + "/models/" + a.model.id + ":streamGenerateContent?alt=sse";
            x.headers = { "x-goog-api-key: " + a.key, "Content-Type: application/json", "Accept: text/event-stream" };
            x.silenceMs = 180000;
            x.body = Endpoint::json (object ({ { "systemInstruction", object ({ { "parts", words (a.instructions) } }) }, { "contents", contents },
                                               { "tools", list ({ object ({ { "functionDeclarations", tools } }) }) } }));
            return x;
        }

        static juce::var results (const Step& s, bool inside)
        {
            juce::Array<juce::var> parts, beside;
            for (const auto& r : s.results)
            {
                juce::StringArray texts;
                juce::Array<juce::var> pictures;
                if (const auto* content = r.content.getArray())
                    for (const auto& p : *content)
                        if (p["type"].toString() == "image")
                            pictures.add (object ({ { "inlineData", object ({ { "mimeType", p["mimeType"] }, { "data", p["data"] } }) } }));
                        else
                            texts.add (p["text"].toString());
                const auto one = object ({ { "name", r.call.name }, { "response", object ({ { r.failed ? "error" : "output", texts.joinIntoString ("\n") } }) } });
                if (! r.call.id.startsWith (ours))
                    put (one, "id", r.call.id);
                if (inside && ! pictures.isEmpty())
                    put (one, "parts", pictures);
                else
                    beside.addArray (pictures);
                parts.add (object ({ { "functionResponse", one } }));
            }
            parts.addArray (beside);
            return parts;
        }

        void read (const juce::String&, const juce::String& data, Turn& t) const override
        {
            auto e = juce::JSON::parse (data);
            if (e.isArray())
                e = first (e);
            if (e["error"].isObject())
            {
                t.trouble = byStatus (e["error"], (int) e["error"]["code"]);
                return;
            }
            if (e["promptFeedback"]["blockReason"].toString().isNotEmpty())
            {
                t.trouble = { Kind::blocked, e["promptFeedback"]["blockReason"].toString() };
                return;
            }
            if (! t.kept.isObject())
                t.kept = object ({ { "role", "model" }, { "parts", juce::Array<juce::var>() } });
            auto* kept = t.kept["parts"].getArray();
            const auto candidate = first (e["candidates"]);
            if (const auto* parts = candidate["content"]["parts"].getArray())
                for (const auto& p : *parts)
                {
                    if (const auto call = p["functionCall"]; call.isObject())
                    {
                        const auto id = call["id"].toString();
                        t.calls.push_back ({ id.isNotEmpty() ? id : ours + juce::String (t.calls.size() + 1), call["name"].toString(), Endpoint::json (call["args"].isObject() ? call["args"] : object ({})) });
                    }
                    else if (given (p["text"]) && ! (bool) p["thought"])
                        t.text << p["text"].toString();
                    // 그대로 돌려준다. thoughtSignature 가 붙은 조각은 합치면 안 되고, 평범한 글만 이어 붙인다
                    const auto plain = [] (const juce::var& x) { return x.getDynamicObject() != nullptr && x.getDynamicObject()->getProperties().size() == 1 && x.hasProperty ("text"); };
                    if (kept->size() > 0 && plain (p) && plain (kept->getLast()))
                        put (kept->getLast(), "text", kept->getLast()["text"].toString() + p["text"].toString());
                    else
                        kept->add (p);
                }
            if (const auto u = e["usageMetadata"]; u.isObject())
            {
                t.in = (juce::int64) u["promptTokenCount"];
                t.cached = (juce::int64) u["cachedContentTokenCount"];
                t.out = (juce::int64) u["candidatesTokenCount"] + (juce::int64) u["thoughtsTokenCount"];
            }
            const auto end = candidate["finishReason"].toString();
            if (end.isEmpty() || end == "FINISH_REASON_UNSPECIFIED")
                return;
            t.whole = true;
            t.cut = end == "MAX_TOKENS";
            if (end == "MALFORMED_FUNCTION_CALL" || end == "UNEXPECTED_TOOL_CALL" || end == "MALFORMED_RESPONSE" || end == "OTHER")
                t.trouble = { Kind::busy, end }; // 도구를 부르다 말이 꼬였다: 다시 시켜 보면 된다
            else if (end != "STOP" && end != "MAX_TOKENS")
                t.trouble = { Kind::blocked, end };
        }

        static Trouble byStatus (const juce::var& error, int status)
        {
            auto t = troubleByStatus (status);
            const auto text = error["message"].toString(), name = error["status"].toString();
            auto perDay = false;
            if (const auto* details = error["details"].getArray())
                for (const auto& d : *details)
                {
                    if (d["reason"].toString().startsWith ("API_KEY"))
                        t.kind = Kind::signIn;
                    if (const auto wait = d["retryDelay"].toString(); wait.isNotEmpty())
                        t.waitSeconds = juce::jmax (1, secondsIn (wait));
                    if (const auto* broken = d["violations"].getArray())
                        for (const auto& v : *broken)
                            perDay = perDay || v["quotaId"].toString().contains ("PerDay");
                }
            if (perDay)
                t.waitSeconds = 0; // 몇 초 쉰다고 풀리지 않는다
            if (status == 403)
                t.kind = Kind::signIn; // 막힌 키
            else if (text.containsIgnoreCase ("location is not supported"))
                t.kind = Kind::plan;
            else if (status == 400 && text.containsIgnoreCase ("maximum number of tokens"))
                t.kind = Kind::tooLong;
            t.detail = text.isNotEmpty() ? text : name;
            return t;
        }

        Trouble trouble (const net::Reply& r) const override
        {
            const auto v = errorIn (r);
            if (v["error"].isObject())
                return byStatus (v["error"], r.status);
            auto t = troubleByStatus (r.status);
            t.detail = r.body.substring (0, 300);
            return t;
        }

        net::Exchange askModels (const juce::String& key) const override
        {
            net::Exchange x;
            x.address = base + "/models?pageSize=1000";
            x.headers = { "x-goog-api-key: " + key };
            return x;
        }

        std::vector<Model> readModels (const juce::var& answer) const override
        {
            std::vector<Model> out;
            if (const auto* items = answer["models"].getArray())
                for (const auto& m : *items)
                {
                    const auto id = m["name"].toString().fromFirstOccurrenceOf ("models/", false, false);
                    const auto* can = m["supportedGenerationMethods"].getArray();
                    auto fits = id.startsWith ("gemini-") && can != nullptr && can->contains ("generateContent");
                    for (const auto* no : { "tts", "image", "audio", "live", "embedding", "robotics", "computer", "customtools", "transcri", "translat", "omni" })
                        fits = fits && ! id.contains (no);
                    if (fits)
                        out.push_back ({ id, m["displayName"].toString().isNotEmpty() ? m["displayName"].toString() : id });
                }
            // 처음 고르는 것: 무료로도 쓸 수 있고 도구를 잘 쓰는 것. 이름이 바뀌면 번호가 큰 flash
            const auto worth = [] (const Model& m)
            {
                if (m.id == "gemini-helium")
                    return 1000.0;
                if (m.id == "gemini-4-hydrogen")
                    return 900.0;
                return m.id.contains ("flash") && ! m.id.contains ("lite") && ! m.id.contains ("preview") ? 100.0 + versionIn (m.id) : 0.0;
            };
            auto best = std::max_element (out.begin(), out.end(), [&] (auto& a, auto& b) { return worth (a) < worth (b); });
            if (best != out.end())
                std::rotate (out.begin(), best, best + 1);
            return out;
        }

        static constexpr const char* ours = "pulse-call-"; // 그쪽이 번호를 주지 않은 부름
    };

    //==============================================================================
    struct Claude : Mind
    {
        Claude() { base = "https://api.anthropic.com/v1"; }

        net::Exchange to (const char* path, const juce::String& key) const
        {
            net::Exchange x;
            x.address = base + path;
            x.headers = { "x-api-key: " + key, "anthropic-version: 2023-06-01" };
            return x;
        }

        net::Exchange ask (const Ask& a) const override
        {
            juce::Array<juce::var> messages, tools;
            const auto said = [] (const char* role, const juce::var& content) { return object ({ { "role", role }, { "content", content } }); };
            const auto words = [] (const juce::String& text) { return list ({ object ({ { "type", "text" }, { "text", text } }) }); };
            for (const auto& s : *a.past)
            {
                if (s.kind == Step::Kind::person)
                    messages.add (said ("user", words (s.text)));
                else if (s.kind == Step::Kind::results)
                    messages.add (said ("user", results (s)));
                else if (s.kept.size() > 0)
                    messages.add (said ("assistant", s.kept));
                else if (s.text.isNotEmpty())
                    messages.add (said ("assistant", words (s.text)));
            }
            for (const auto& t : a.tools)
                tools.add (object ({ { "name", t.name }, { "description", t.description }, { "input_schema", t.schema } }));

            auto x = to ("/messages", a.key);
            x.method = "POST";
            x.headers.addArray ({ "Content-Type: application/json", "Accept: text/event-stream" });
            x.silenceMs = 180000;
            const auto remember = object ({ { "type", "ephemeral" } }); // 도구 목록과 안내까지를 한 번, 지금까지의 대화를 한 번
            x.body = Endpoint::json (object ({ { "model", a.model.id }, { "max_tokens", a.model.most > 0 ? juce::jmin (32000, a.model.most) : 8192 }, { "stream", true },
                                               { "system", list ({ object ({ { "type", "text" }, { "text", a.instructions }, { "cache_control", remember } }) }) },
                                               { "tools", tools }, { "messages", messages }, { "cache_control", remember } }));
            return x;
        }

        static juce::var results (const Step& s)
        {
            juce::Array<juce::var> out;
            for (const auto& r : s.results)
            {
                juce::Array<juce::var> content;
                if (const auto* parts = r.content.getArray())
                    for (const auto& p : *parts)
                        content.add (p["type"].toString() == "image" ? object ({ { "type", "image" }, { "source", object ({ { "type", "base64" }, { "media_type", p["mimeType"] }, { "data", p["data"] } }) } })
                                                                     : object ({ { "type", "text" }, { "text", p["text"].toString().isNotEmpty() ? p["text"].toString() : juce::String ("(nothing)") } }));
                out.add (object ({ { "type", "tool_result" }, { "tool_use_id", r.call.id }, { "content", content }, { "is_error", r.failed } }));
            }
            return out;
        }

        void read (const juce::String&, const juce::String& data, Turn& t) const override
        {
            const auto e = juce::JSON::parse (data);
            const auto type = e["type"].toString();
            if (! t.kept.isArray())
                t.kept = juce::Array<juce::var>();
            auto* blocks = t.kept.getArray();
            const auto usage = [&t] (const juce::var& u)
            {
                if (given (u["input_tokens"]))
                {
                    t.cached = (juce::int64) u["cache_read_input_tokens"];
                    t.in = (juce::int64) u["input_tokens"] + t.cached + (juce::int64) u["cache_creation_input_tokens"];
                }
                if (given (u["output_tokens"]))
                    t.out = (juce::int64) u["output_tokens"];
            };
            if (type == "message_start")
                usage (e["message"]["usage"]);
            else if (type == "content_block_start")
            {
                const auto block = withoutNulls (e["content_block"]);
                blocks->add (block);
                t.work = juce::String(); // 부름의 인자는 글로 조금씩 온다
                if (block["type"].toString() == "tool_use")
                    t.preparing = block["name"].toString();
                else if (block["type"].toString() == "text")
                {
                    if (t.text.isNotEmpty())
                        t.text << "\n\n";
                    t.text << block["text"].toString();
                }
            }
            else if (type == "content_block_delta" && ! blocks->isEmpty())
            {
                const auto block = blocks->getLast();
                const auto d = e["delta"];
                const auto grow = [&block, &d] (const char* name) { put (block, name, block[name].toString() + d[name].toString()); };
                const auto kind = d["type"].toString();
                if (kind == "text_delta")
                {
                    grow ("text");
                    t.text << d["text"].toString();
                }
                else if (kind == "input_json_delta")
                    t.work = t.work.toString() + d["partial_json"].toString();
                else if (kind == "thinking_delta")
                    grow ("thinking");
                else if (kind == "signature_delta")
                    grow ("signature");
            }
            else if (type == "content_block_stop" && ! blocks->isEmpty())
            {
                const auto block = blocks->getLast();
                if (block["type"].toString() == "tool_use")
                {
                    const auto arguments = t.work.toString().trim();
                    const auto parsed = juce::JSON::parse (arguments);
                    if (parsed.isObject())
                        put (block, "input", parsed);
                    else if (! block["input"].isObject())
                        put (block, "input", object ({}));
                    t.calls.push_back ({ block["id"].toString(), block["name"].toString(), arguments.isNotEmpty() ? arguments : Endpoint::json (block["input"]) });
                    t.preparing = {};
                }
                else if (block["type"].toString() == "text" && block["text"].toString().trim().isEmpty())
                    blocks->removeLast(); // 빈 글은 돌려보낼 수 없다
            }
            else if (type == "message_delta")
            {
                usage (e["usage"]);
                const auto end = e["delta"]["stop_reason"].toString();
                t.cut = end == "max_tokens";
                if (end == "refusal")
                    t.trouble = { Kind::blocked };
                else if (end == "model_context_window_exceeded")
                    t.trouble = { Kind::tooLong };
            }
            else if (type == "message_stop")
                t.whole = true;
            else if (type == "error")
                t.trouble = byType (e["error"], 0);
        }

        static Trouble byType (const juce::var& error, int status)
        {
            const auto type = error["type"].toString(), text = error["message"].toString();
            auto t = troubleByStatus (status == 0 ? 400 : status);
            if (type == "overloaded_error" || type == "api_error" || type == "timeout_error")
                t.kind = Kind::busy;
            else if (type == "rate_limit_error")
                t.kind = Kind::limit;
            else if (type == "billing_error" || text.containsIgnoreCase ("credit balance"))
                t.kind = Kind::credit;
            else if (text.containsIgnoreCase ("prompt is too long"))
                t.kind = Kind::tooLong;
            t.detail = text;
            return t;
        }

        Trouble trouble (const net::Reply& r) const override
        {
            if (r.status == 0)
                return { Kind::offline };
            const auto v = errorIn (r);
            auto t = v["error"].isObject() ? byType (v["error"], r.status) : troubleByStatus (r.status);
            if (t.detail.isEmpty())
                t.detail = r.body.substring (0, 300);
            if (t.kind == Kind::limit)
                t.waitSeconds = secondsToWait (r);
            return t;
        }

        net::Exchange askModels (const juce::String& key) const override { return to ("/models?limit=100", key); }

        std::vector<Model> readModels (const juce::var& answer) const override
        {
            std::vector<Model> out;
            if (const auto* items = answer["data"].getArray()) // 새것부터 온다
                for (const auto& m : *items)
                    if (m["lifecycle"].toString() != "retired" && m["id"].toString().startsWith ("claude-"))
                        out.push_back ({ m["id"].toString(), m["display_name"].toString(), (int) m["max_tokens"] });
            // 처음 고르는 것: 값과 솜씨가 가운데인 sonnet
            const auto best = std::find_if (out.begin(), out.end(), [] (auto& m) { return m.id.contains ("sonnet"); });
            if (best != out.end())
                std::rotate (out.begin(), best, best + 1);
            return out;
        }
    };
}

std::unique_ptr<Mind> Mind::of (Who w, bool plan)
{
    switch (w)
    {
        case Who::chatgpt: return std::make_unique<OpenAi> (plan);
        case Who::gemini: return std::make_unique<Gemini>();
        case Who::claude: return std::make_unique<Claude>();
    }
    return nullptr;
}

} // namespace pd::ai
