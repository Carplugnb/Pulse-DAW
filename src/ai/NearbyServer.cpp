#include "NearbyServer.h"
#include "../net/Secrets.h"

namespace pd::ai
{

namespace
{
    constexpr size_t longestHead = 32 * 1024, longestBody = 4 * 1024 * 1024;
    constexpr int mostAtOnce = 12;

    double now() { return juce::Time::getMillisecondCounterHiRes(); }

    const char* reason (int status)
    {
        switch (status)
        {
            case 200: return "OK";
            case 202: return "Accepted";
            case 400: return "Bad Request";
            case 403: return "Forbidden";
            case 404: return "Not Found";
            case 405: return "Method Not Allowed";
            case 408: return "Request Timeout";
            case 413: return "Content Too Large";
            case 431: return "Request Header Fields Too Large";
            case 503: return "Service Unavailable";
            default: return "Error";
        }
    }

    bool write (juce::StreamingSocket& s, const juce::String& text)
    {
        const auto* data = text.toRawUTF8();
        for (int left = (int) text.getNumBytesAsUTF8(); left > 0;)
        {
            if (s.waitUntilReady (false, 15000) != 1)
                return false;
            const auto n = s.write (data, left);
            if (n <= 0)
                return false;
            data += n;
            left -= n;
        }
        return true;
    }

    void respond (juce::StreamingSocket& s, const HttpReply& r)
    {
        juce::String out;
        out << "HTTP/1.1 " << r.status << " " << reason (r.status) << "\r\n";
        if (r.body.isNotEmpty())
            out << "Content-Type: application/json\r\n";
        if (r.allow.isNotEmpty())
            out << "Allow: " << r.allow << "\r\n";
        out << "Content-Length: " << (int) r.body.getNumBytesAsUTF8() << "\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n" << r.body;
        write (s, out);
    }

    /** 들어오는 바이트를 모은다. 끝낼 때까지 정해진 시간이 있다 */
    struct Incoming
    {
        explicit Incoming (juce::StreamingSocket& s) : socket (s) {}
        juce::StreamingSocket& socket;
        const double until = now() + 20000.0;
        std::string bytes;

        bool more()
        {
            const auto left = (int) (until - now());
            char part[8192];
            if (left <= 0 || socket.waitUntilReady (true, left) != 1)
                return false;
            const auto n = socket.read (part, (int) sizeof part, false);
            if (n <= 0)
                return false;
            bytes.append (part, (size_t) n);
            return true;
        }
        /** 앞에서 size 만큼 떼어 낸다 */
        bool take (size_t size, std::string& to)
        {
            while (bytes.size() < size)
                if (! more())
                    return false;
            to.append (bytes, 0, size);
            bytes.erase (0, size);
            return true;
        }
        /** 줄 하나 (CRLF 는 빼고) */
        bool line (std::string& to)
        {
            size_t end;
            while ((end = bytes.find ("\r\n")) == std::string::npos)
                if (bytes.size() > longestHead || ! more())
                    return false;
            to = bytes.substr (0, end);
            bytes.erase (0, end + 2);
            return true;
        }
    };
}

NearbyServer::NearbyServer (Endpoint& endpoint, juce::String secret, int firstPort) : juce::Thread ("ai nearby")
{
    gate_->endpoint = &endpoint;
    gate_->path = "/mcp/" + secret;
    for (int p = firstPort; p < firstPort + 10 && port_ == 0; ++p)
        if (socket_.createListener (p))
            port_ = p;
    if (port_ > 0)
        startThread (Priority::background);
}

NearbyServer::~NearbyServer()
{
    signalThreadShouldExit();
    {
        const std::unique_lock l (gate_->lock);
        gate_->endpoint = nullptr;
    }
    // 연결을 기다리는 스레드를 깨운다: 어떤 시스템에서는 닫기만 해서는 돌아오지 않는다
    if (port_ > 0)
    {
        juce::StreamingSocket knock;
        knock.connect ("127.0.0.1", port_, 300);
    }
    socket_.close();
    stopThread (2000);
}

juce::String NearbyServer::thisDevice()
{
    juce::String best;
    for (const auto& a : juce::IPAddress::getAllAddresses (false))
    {
        const auto s = a.toString();
        const auto home = s.startsWith ("192.168.") || s.startsWith ("10.") || (s.startsWith ("172.") && juce::isPositiveAndBelow (s.fromFirstOccurrenceOf (".", false, false).getIntValue() - 16, 16));
        if (home && (best.isEmpty() || s.startsWith ("192.168.")))
            best = s;
    }
    return best;
}

juce::String NearbyServer::address() const
{
    const auto here = port_ > 0 ? thisDevice() : juce::String();
    return here.isNotEmpty() ? "http://" + here + ":" + juce::String (port_) + gate_->path : juce::String();
}

void NearbyServer::run()
{
    while (! threadShouldExit())
    {
        std::shared_ptr<juce::StreamingSocket> visitor (socket_.waitForNextConnection());
        if (threadShouldExit())
            return;
        if (visitor == nullptr)
        {
            wait (200);
            continue;
        }
        if (gate_->busy >= mostAtOnce)
        {
            respond (*visitor, { 503, {}, {} });
            continue;
        }
        ++gate_->busy;
        juce::Thread::launch ([gate = gate_, visitor]
        {
            serve (gate, *visitor);
            --gate->busy;
        });
    }
}

void NearbyServer::serve (const std::shared_ptr<Gate>& gate, juce::StreamingSocket& socket)
{
    Incoming in (socket);
    std::string line;
    if (! in.line (line))
        return;
    const auto first = juce::StringArray::fromTokens (juce::String (line), " ", {});
    if (first.size() != 3 || ! first[2].startsWith ("HTTP/1."))
        return respond (socket, { 400, {}, {} });

    HttpRequest request;
    request.method = first[0];
    size_t head = line.size();
    for (;;)
    {
        if (! in.line (line))
            return respond (socket, { 408, {}, {} });
        if (line.empty())
            break;
        if ((head += line.size()) > longestHead)
            return respond (socket, { 431, {}, {} });
        const auto l = juce::String::fromUTF8 (line.data(), (int) line.size());
        request.headers[l.upToFirstOccurrenceOf (":", false, false).trim().toLowerCase()] = l.fromFirstOccurrenceOf (":", false, false).trim();
    }

    // 주소를 모르면 여기 무엇이 있는지도 알려 주지 않는다. 브라우저가 연 다른 사이트에서 온 것도 받지 않는다
    if (! net::sameSecret (first[1].upToFirstOccurrenceOf ("?", false, false), gate->path))
        return respond (socket, { 404, {}, {} });
    if (request.header ("origin").isNotEmpty())
        return respond (socket, { 403, {}, {} });

    if (request.header ("expect").containsIgnoreCase ("100-continue") && ! write (socket, "HTTP/1.1 100 Continue\r\n\r\n"))
        return;
    std::string body;
    if (request.header ("transfer-encoding").containsIgnoreCase ("chunked"))
    {
        for (;;)
        {
            if (! in.line (line))
                return respond (socket, { 408, {}, {} });
            const auto size = (size_t) juce::String (line).upToFirstOccurrenceOf (";", false, false).trim().getHexValue32();
            if (body.size() + size > longestBody)
                return respond (socket, { 413, {}, {} });
            if (size == 0)
                break;
            if (! in.take (size, body) || ! in.line (line))
                return respond (socket, { 408, {}, {} });
        }
    }
    else if (const auto size = request.header ("content-length").getLargeIntValue(); size > 0)
    {
        if (size > (juce::int64) longestBody)
            return respond (socket, { 413, {}, {} });
        if (! in.take ((size_t) size, body))
            return respond (socket, { 408, {}, {} });
    }
    request.body = juce::String::fromUTF8 (body.data(), (int) body.size());

    struct Waiting { juce::WaitableEvent done; HttpReply reply; };
    auto waiting = std::make_shared<Waiting>();
    {
        const std::shared_lock l (gate->lock);
        if (gate->endpoint == nullptr)
            return;
        gate->endpoint->handle (request, [waiting] (HttpReply r)
        {
            waiting->reply = std::move (r);
            waiting->done.signal();
        });
    }
    // 도구가 끝날 때까지. 그사이 서버를 껐으면 그만 기다린다
    for (const auto until = now() + 240000.0; ! waiting->done.wait (250.0);)
    {
        const std::shared_lock l (gate->lock);
        if (gate->endpoint == nullptr || now() > until)
            return;
    }
    respond (socket, waiting->reply);
}

} // namespace pd::ai
