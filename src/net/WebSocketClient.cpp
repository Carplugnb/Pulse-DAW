#include "WebSocketClient.h"
#include <array>
#include <cstring>
#include <random>

namespace pd::net
{

namespace
{
    /** RFC 6455 의 악수에만 쓴다 (지키는 것이 아니라, 상대가 WebSocket 을 아는지 보는 것) */
    std::array<juce::uint8, 20> sha1 (const std::string& text)
    {
        const auto roll = [] (juce::uint32 v, int n) { return (v << n) | (v >> (32 - n)); };
        std::array<juce::uint32, 5> h { 0x67452301u, 0xefcdab89u, 0x98badcfeu, 0x10325476u, 0xc3d2e1f0u };
        auto data = text;
        data.push_back ((char) 0x80);
        while (data.size() % 64 != 56)
            data.push_back (0);
        for (int i = 7; i >= 0; --i)
            data.push_back ((char) (((juce::uint64) text.size() * 8) >> (i * 8)));
        for (size_t block = 0; block < data.size(); block += 64)
        {
            juce::uint32 w[80];
            for (size_t i = 0; i < 16; ++i)
                w[i] = juce::ByteOrder::bigEndianInt (data.data() + block + i * 4);
            for (int i = 16; i < 80; ++i)
                w[i] = roll (w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
            auto [a, b, c, d, e] = h;
            for (int i = 0; i < 80; ++i)
            {
                const auto f = i < 20 ? ((b & c) | (~b & d)) + 0x5a827999u : i < 40 ? (b ^ c ^ d) + 0x6ed9eba1u : i < 60 ? ((b & c) | (b & d) | (c & d)) + 0x8f1bbcdcu : (b ^ c ^ d) + 0xca62c1d6u;
                const auto t = roll (a, 5) + f + e + w[i];
                e = d;
                d = c;
                c = roll (b, 30);
                b = a;
                a = t;
            }
            h = { h[0] + a, h[1] + b, h[2] + c, h[3] + d, h[4] + e };
        }
        std::array<juce::uint8, 20> out {};
        for (size_t i = 0; i < 20; ++i)
            out[i] = (juce::uint8) (h[i / 4] >> (24 - 8 * (i % 4)));
        return out;
    }

    juce::uint32 unpredictable()
    {
        static thread_local std::random_device device;
        return device();
    }
}

juce::String WebSocketClient::acceptFor (const juce::String& key)
{
    const auto hash = sha1 (key.toStdString() + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11");
    return juce::Base64::toBase64 (hash.data(), hash.size());
}

std::optional<WebSocketClient::Address> WebSocketClient::Address::parse (const juce::String& url)
{
    Address a;
    a.secure = url.startsWithIgnoreCase ("wss://");
    if (! a.secure && ! url.startsWithIgnoreCase ("ws://"))
        return {};
    const auto rest = url.fromFirstOccurrenceOf ("://", false, false);
    const auto place = rest.upToFirstOccurrenceOf ("/", false, false);
    a.path = "/" + rest.fromFirstOccurrenceOf ("/", false, false);
    a.host = place.upToFirstOccurrenceOf (":", false, false);
    a.port = place.containsChar (':') ? place.fromFirstOccurrenceOf (":", false, false).getIntValue() : a.secure ? 443 : 80;
    if (a.host.isEmpty() || a.port <= 0 || a.port > 65535)
        return {};
    return a;
}

std::shared_ptr<Wire> WebSocketClient::wire() const
{
    const std::scoped_lock sl (lock_);
    return wire_;
}

bool WebSocketClient::open (const juce::String& url, const juce::StringArray& headers, int timeoutMs)
{
    const auto address = Address::parse (url);
    if (! address.has_value() || closing_)
        return false;
    auto fresh = Wire::open (address->host, address->port, address->secure, timeoutMs);
    if (fresh == nullptr)
        return false;
    {
        const std::scoped_lock sl (lock_);
        wire_ = fresh;
    }
    if (closing_) // 잇는 사이에 그만두기로 했다
    {
        fresh->close();
        return false;
    }

    juce::uint32 nonce[4] = { unpredictable(), unpredictable(), unpredictable(), unpredictable() };
    const auto key = juce::Base64::toBase64 (nonce, sizeof nonce);
    const auto usual = address->port == (address->secure ? 443 : 80);
    juce::String hello;
    hello << "GET " << address->path << " HTTP/1.1\r\nHost: " << address->host << (usual ? juce::String() : ":" + juce::String (address->port))
          << "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: " << key << "\r\nSec-WebSocket-Version: 13\r\n";
    for (const auto& h : headers)
        hello << h << "\r\n";
    hello << "\r\n";
    if (! fresh->write (hello.toRawUTF8(), (int) hello.getNumBytesAsUTF8()))
        return false;

    std::string answer;
    while (answer.size() < 16384 && (answer.size() < 4 || answer.compare (answer.size() - 4, 4, "\r\n\r\n") != 0))
    {
        char c = 0;
        if (! take (&c, 1))
            return false;
        answer.push_back (c);
    }
    const auto lines = juce::StringArray::fromLines (juce::String::fromUTF8 (answer.data(), (int) answer.size()));
    status_ = lines[0].fromFirstOccurrenceOf (" ", false, false).getIntValue();
    juce::String accept;
    for (const auto& l : lines)
        if (l.startsWithIgnoreCase ("sec-websocket-accept:"))
            accept = l.fromFirstOccurrenceOf (":", false, false).trim();
    if (status_ != 101 || accept != acceptFor (key))
    {
        fresh->close();
        return false;
    }
    return true;
}

bool WebSocketClient::take (void* to, int size)
{
    const auto w = wire();
    if (w == nullptr)
        return false;
    auto* out = static_cast<char*> (to);
    while (size > 0)
    {
        if (have_ == 0)
        {
            from_ = 0;
            have_ = w->read (buffer_, 16384);
            if (have_ <= 0)
            {
                have_ = 0;
                return false;
            }
        }
        const auto n = juce::jmin (size, have_);
        memcpy (out, buffer_ + from_, (size_t) n);
        out += n;
        size -= n;
        from_ += n;
        have_ -= n;
    }
    return true;
}

std::optional<juce::String> WebSocketClient::receive()
{
    juce::MemoryBlock whole;
    auto isText = false, started = false;
    for (;;)
    {
        juce::uint8 head[2];
        if (! take (head, 2))
            return {};
        const auto last = (head[0] & 0x80) != 0;
        const auto kind = (Kind) (head[0] & 0x0f);
        auto size = (juce::uint64) (head[1] & 0x7f);
        juce::uint8 more[8] = {};
        if (size == 126 || size == 127)
        {
            const auto bytes = size == 126 ? 2 : 8;
            if (! take (more, bytes))
                return {};
            size = 0;
            for (int i = 0; i < bytes; ++i)
                size = (size << 8) | more[i];
        }
        // 서버는 가리지 않고 보낸다. 가렸거나, 너무 크거나, 약속에 없는 칸을 쓰면 말이 어긋난 것이다
        const auto control = (int) kind >= 8;
        if ((head[1] & 0x80) != 0 || (head[0] & 0x70) != 0 || size > (juce::uint64) largest || whole.getSize() + size > (juce::uint64) largest || (control && (size > 125 || ! last)))
        {
            close (size > (juce::uint64) largest ? 1009 : 1002);
            return {};
        }
        juce::MemoryBlock body ((size_t) size);
        if (size > 0 && ! take (body.getData(), (int) size))
            return {};

        if (kind == Kind::ping)
            sendFrame (Kind::pong, body.getData(), body.getSize());
        else if (kind == Kind::close)
        {
            closeCode_ = body.getSize() >= 2 ? (int) juce::ByteOrder::bigEndianShort (body.getData()) : 1005;
            close (closeCode_ == 1005 ? 1000 : closeCode_.load());
            return {};
        }
        else if (kind == Kind::text || kind == Kind::binary || kind == Kind::more)
        {
            if ((kind == Kind::more) != started)
            {
                close (1002);
                return {};
            }
            if (! started)
                isText = kind == Kind::text;
            started = ! last;
            whole.append (body.getData(), body.getSize());
            if (last)
            {
                if (isText)
                    return juce::String::fromUTF8 (static_cast<const char*> (whole.getData()), (int) whole.getSize());
                whole.reset(); // 글자가 아닌 것은 쓰지 않는다
            }
        }
    }
}

bool WebSocketClient::sendFrame (Kind kind, const void* data, size_t size)
{
    const auto w = wire();
    if (w == nullptr)
        return false;
    juce::MemoryOutputStream out (size + 16);
    out.writeByte ((char) (0x80 | (int) kind));
    if (size < 126)
        out.writeByte ((char) (0x80 | (int) size));
    else if (size < 65536)
    {
        out.writeByte ((char) (0x80 | 126));
        out.writeShortBigEndian ((short) size);
    }
    else
    {
        out.writeByte ((char) (0x80 | 127));
        out.writeInt64BigEndian ((juce::int64) size);
    }
    const auto mask = unpredictable();
    juce::uint8 m[4];
    memcpy (m, &mask, 4);
    out.write (m, 4);
    juce::HeapBlock<juce::uint8> hidden (juce::jmax ((size_t) 1, size));
    for (size_t i = 0; i < size; ++i)
        hidden[i] = (juce::uint8) (static_cast<const juce::uint8*> (data)[i] ^ m[i % 4]);
    out.write (hidden, size);
    std::unique_lock l (sending_, std::defer_lock);
    if (kind != Kind::close)
        l.lock();
    else if (! l.try_lock())
        return false; // 다른 스레드가 막힌 길에 쓰고 있다: 인사하려고 기다리지 않는다
    return w->write (out.getData(), (int) out.getDataSize());
}

bool WebSocketClient::send (const juce::String& text) { return ! closing_ && sendFrame (Kind::text, text.toRawUTF8(), text.getNumBytesAsUTF8()); }

void WebSocketClient::close (int code)
{
    if (closing_.exchange (true))
        return;
    const auto w = wire();
    if (w == nullptr)
        return;
    const juce::uint8 body[2] = { (juce::uint8) (code >> 8), (juce::uint8) code };
    sendFrame (Kind::close, body, 2);
    w->close();
}

} // namespace pd::net
