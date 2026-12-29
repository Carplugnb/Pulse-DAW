#include "Http.h"
#include "../ui/Version.h"

namespace pd::net
{

void Stopper::stop()
{
    std::shared_ptr<Wire> wire;
    {
        const juce::ScopedLock sl (lock_);
        stopped_ = true;
        wire = wire_;
    }
    // 닫을 때 상대에게 인사를 보내므로 화면 스레드에서 하지 않는다 (안드로이드는 화면 스레드의 네트워크를 막는다)
    if (wire != nullptr)
        juce::Thread::launch ([wire] { wire->close(); });
}

/** 이어진 동안 Stopper 에 알려 둔다 */
struct Open
{
    Open (Stopper& s, std::shared_ptr<Wire> w) : stopper (s), wire (std::move (w))
    {
        const juce::ScopedLock sl (stopper.lock_);
        stopper.wire_ = wire;
    }
    ~Open()
    {
        {
            const juce::ScopedLock sl (stopper.lock_);
            stopper.wire_ = nullptr;
        }
        wire->close();
    }
    Stopper& stopper;
    const std::shared_ptr<Wire> wire;
};

namespace
{
    /** 온 것을 줄로도, 정한 만큼으로도 읽는다 */
    struct Reader
    {
        explicit Reader (Wire& w) : wire (w) {}

        bool fill()
        {
            at = 0;
            have = wire.read (buffer, sizeof buffer);
            return have > 0;
        }
        /** 줄 하나 (줄바꿈은 뺀다). 끊겼으면 false */
        bool line (std::string& out)
        {
            out.clear();
            for (;;)
            {
                if (at >= have && ! fill())
                    return false;
                const auto c = buffer[at++];
                if (c == '\n')
                {
                    if (! out.empty() && out.back() == '\r')
                        out.pop_back();
                    return true;
                }
                out += c;
                if (out.size() > 65536)
                    return false;
            }
        }
        /** wanted 바이트까지 (음수: 끊길 때까지). 다 왔으면 true */
        bool take (juce::int64 wanted, const std::function<bool (const char*, int)>& give)
        {
            while (wanted != 0)
            {
                if (at >= have && ! fill())
                    return wanted < 0;
                const auto n = wanted < 0 ? have - at : (int) juce::jmin ((juce::int64) (have - at), wanted);
                if (! give (buffer + at, n))
                    return false;
                at += n;
                if (wanted > 0)
                    wanted -= n;
            }
            return true;
        }

        Wire& wire;
        char buffer[16384];
        int at = 0, have = 0;
    };

    struct Place { bool secure = false; juce::String host, path; int port = 0; };

    bool split (const juce::String& address, Place& p)
    {
        p.secure = address.startsWith ("https://");
        if (! p.secure && ! address.startsWith ("http://"))
            return false;
        const auto rest = address.fromFirstOccurrenceOf ("://", false, false);
        const auto end = rest.indexOfAnyOf ("/?");
        const auto server = end < 0 ? rest : rest.substring (0, end);
        p.path = end < 0 ? juce::String ("/") : rest.substring (end);
        if (p.path.startsWithChar ('?'))
            p.path = "/" + p.path;
        p.host = server.upToFirstOccurrenceOf (":", false, false);
        p.port = server.containsChar (':') ? server.fromFirstOccurrenceOf (":", false, false).getIntValue() : p.secure ? 443 : 80;
        // 평문은 이 기기 안에서만 (시험)
        return p.host.isNotEmpty() && p.port > 0 && (p.secure || p.host == "127.0.0.1");
    }
}

Reply exchange (const Exchange& x, Stopper& stopper, const std::function<void (const char*, int)>& onBytes)
{
    Reply r;
    Place place;
    if (! split (x.address, place) || stopper.stopped())
        return r;
    auto wire = Wire::open (place.host, place.port, place.secure, x.connectMs);
    if (wire == nullptr)
        return r;
    wire->setSilence (x.silenceMs);
    const Open open (stopper, std::move (wire));
    if (stopper.stopped())
        return r;

    const auto body = x.body.toStdString();
    juce::String head;
    head << x.method << " " << place.path << " HTTP/1.1\r\nHost: " << place.host << (place.port == (place.secure ? 443 : 80) ? juce::String() : ":" + juce::String (place.port))
         << "\r\nUser-Agent: Pulse/" << appVersion << "\r\nAccept-Encoding: identity\r\nConnection: close\r\n";
    for (const auto& h : x.headers)
        head << h.removeCharacters ("\r\n") << "\r\n";
    if (x.method != "GET" || ! body.empty())
        head << "Content-Length: " << (juce::int64) body.size() << "\r\n";
    head << "\r\n";
    const auto start = head.toStdString();
    // 다 보내기 전에 거절하고 닫는 서버도 있다: 못 보냈어도 답이 와 있는지 읽어 본다
    if (open.wire->write (start.data(), (int) start.size()) && ! body.empty())
        open.wire->write (body.data(), (int) body.size());

    const auto reader = std::make_unique<Reader> (*open.wire);
    std::string line;
    do // 100 Continue 같은 중간 답은 건너뛴다
    {
        if (! reader->line (line) || line.compare (0, 7, "HTTP/1.") != 0)
            return r;
        r.status = juce::String (line).fromFirstOccurrenceOf (" ", false, false).getIntValue();
        r.headers = juce::StringPairArray();
        while (reader->line (line) && ! line.empty())
        {
            const auto text = juce::String::fromUTF8 (line.data(), (int) line.size());
            const auto name = text.upToFirstOccurrenceOf (":", false, false).trim();
            const auto value = text.fromFirstOccurrenceOf (":", false, false).trim(), before = r.headers[name];
            r.headers.set (name, before.isEmpty() ? value : before + "," + value);
        }
    } while (r.status >= 100 && r.status < 200);

    juce::MemoryOutputStream kept;
    const auto live = onBytes != nullptr && r.ok();
    const auto give = [&] (const char* bytes, int n)
    {
        if (live)
            onBytes (bytes, n);
        else
            kept.write (bytes, (size_t) n);
        return ! stopper.stopped() && kept.getDataSize() < 8 * 1024 * 1024;
    };
    if (r.headers["Transfer-Encoding"].containsIgnoreCase ("chunked"))
    {
        while (reader->line (line))
        {
            const auto size = juce::String (line).upToFirstOccurrenceOf (";", false, false).trim().getHexValue64();
            if (size <= 0)
            {
                r.whole = ! line.empty() && line[0] == '0';
                break;
            }
            if (! reader->take (size, give) || ! reader->line (line))
                break;
        }
    }
    else if (r.status == 204 || r.status == 304)
        r.whole = true;
    else
        r.whole = reader->take (r.headers["Content-Length"].isNotEmpty() ? r.headers["Content-Length"].getLargeIntValue() : -1, give);
    r.body = kept.toUTF8();
    r.whole = r.whole && ! stopper.stopped();
    return r;
}

juce::String formBody (std::initializer_list<std::pair<const char*, juce::String>> fields)
{
    juce::StringArray out;
    for (const auto& [name, value] : fields)
        if (value.isNotEmpty())
            out.add (juce::String (name) + "=" + juce::URL::addEscapeChars (value, true));
    return out.joinIntoString ("&");
}

juce::String valueIn (const juce::String& address, const juce::String& name)
{
    for (const auto& part : juce::StringArray::fromTokens (address.fromFirstOccurrenceOf ("?", false, false).upToFirstOccurrenceOf ("#", false, false), "&", {}))
        if (part.upToFirstOccurrenceOf ("=", false, false) == name)
            return juce::URL::removeEscapeChars (part.fromFirstOccurrenceOf ("=", false, false).replaceCharacter ('+', ' '));
    return {};
}

} // namespace pd::net
