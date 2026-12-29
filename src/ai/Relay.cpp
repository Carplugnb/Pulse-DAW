#include "Relay.h"
#include "../net/Secrets.h"
#include "../net/WebSocketClient.h"
#include "../ui/Version.h"

namespace pd::ai
{

static juce::int64 now() { return (juce::int64) juce::Time::getMillisecondCounterHiRes(); }

/** 두 스레드(읽는 것 · 쓰는 것)와 메시지 스레드가 함께 쓰는 것. 앱이 닫힐 때 잇는 중이면 기다리지 않고 두고 가도 되게 저 혼자 산다. */
struct Relay::Line : std::enable_shared_from_this<Relay::Line>
{
    Line (const juce::String& a, const juce::String& k) : address (a), key (k), run (net::randomSecret().substring (0, 16)) {}

    const juce::String address, key, run; // run: 연결이 바뀌어도 같은 앱이라는 표시
    std::atomic<State> state { State::connecting };
    std::atomic<bool> stopping { false };
    juce::WaitableEvent retry, outgoing;

    std::mutex lock;
    std::shared_ptr<net::WebSocketClient> opening, open; // open: 인사를 마친 것
    int connection = 0;                                  // 몇 번째 연결인지
    struct Call { juce::String answer; int sentOn = 0; juce::int64 finished = 0; };
    std::map<juce::String, Call> calls;                  // 부름의 id → 답 (빈 글자면 아직 하는 중)
    std::atomic<juce::int64> heard { 0 }, sendingSince { 0 };

    // 메시지 스레드에서만
    std::function<void()> onState;
    std::function<void (const juce::String& client)> onSeen;
    std::function<void (const juce::String& id, const juce::String& tool, const juce::var& arguments, const juce::String& client)> onCall;

    void set (State s)
    {
        if (state.exchange (s) != s)
            juce::MessageManager::callAsync ([self = shared_from_this()] { if (self->onState) self->onState(); });
    }

    void send (net::WebSocketClient& ws, const juce::String& text)
    {
        sendingSince = now();
        ws.send (text);
        sendingSince = 0;
    }

    void answer (const juce::String& id, const juce::var& result)
    {
        auto* message = new juce::DynamicObject();
        const juce::var holder (message);
        message->setProperty ("type", "result");
        message->setProperty ("id", id);
        message->setProperty ("result", result);
        const auto text = Endpoint::json (holder);
        {
            const std::scoped_lock sl (lock);
            if (const auto c = calls.find (id); c != calls.end())
            {
                c->second.answer = text;
                c->second.finished = now();
            }
        }
        outgoing.signal();
    }

    juce::String hello()
    {
        auto* m = new juce::DynamicObject();
        const juce::var holder (m);
        m->setProperty ("type", "hello");
        m->setProperty ("run", run);
        m->setProperty ("server", Endpoint::serverInfo());
        m->setProperty ("instructions", Tools::instructions());
        m->setProperty ("tools", Endpoint::tools());
        juce::Array<juce::var> known;
        {
            const std::scoped_lock sl (lock);
            for (const auto& c : calls)
                known.add (c.first);
        }
        m->setProperty ("calls", known);
        return Endpoint::json (holder);
    }

    void take (const juce::var& message, const std::shared_ptr<net::WebSocketClient>& ws, int& failures)
    {
        const auto type = message["type"].toString(), id = message["id"].toString();
        if (const auto client = message["client"].toString(); (type == "welcome" || type == "seen") && client.isNotEmpty())
            juce::MessageManager::callAsync ([self = shared_from_this(), client] { if (self->onSeen) self->onSeen (client); });
        if (type == "welcome")
        {
            failures = 0;
            {
                const std::scoped_lock sl (lock);
                open = ws;
                ++connection;
            }
            set (State::connected);
            outgoing.signal(); // 끊긴 동안 끝난 일의 답
        }
        else if (type == "call" && id.isNotEmpty())
        {
            auto* took = new juce::DynamicObject(); // 곧바로 받았다고 한다: 이 말이 없으면 저쪽은 연결이 죽은 줄 안다
            const juce::var holder (took);
            took->setProperty ("type", "took");
            took->setProperty ("id", id);
            send (*ws, Endpoint::json (holder));
            {
                const std::scoped_lock sl (lock);
                if (const auto had = calls.find (id); had != calls.end())
                {
                    had->second.sentOn = 0; // 두 번 하지 않는다: 끝났으면 답만 다시 보낸다
                    outgoing.signal();
                    return;
                }
                calls[id] = {};
            }
            juce::MessageManager::callAsync ([self = shared_from_this(), id, message]
            {
                if (self->onCall)
                    self->onCall (id, message["tool"].toString(), message["arguments"], message["client"].toString());
            });
        }
        else if (type == "got")
        {
            const std::scoped_lock sl (lock);
            calls.erase (id);
        }
    }

    void read()
    {
        juce::Random random;
        for (int failures = 0; ! stopping;)
        {
            set (State::connecting);
            auto ws = std::make_shared<net::WebSocketClient>();
            {
                const std::scoped_lock sl (lock);
                opening = ws;
            }
            if (ws->open (address, { "Authorization: Bearer " + key, "User-Agent: Pulse/" + juce::String (appVersion) }, 15000) && ! stopping)
            {
                heard = now();
                send (*ws, hello());
                while (const auto text = ws->receive())
                {
                    heard = now();
                    if (*text != "pong")
                        take (juce::JSON::parse (*text), ws, failures);
                }
            }
            {
                const std::scoped_lock sl (lock);
                opening = open = nullptr;
            }
            if (stopping)
                break;
            set (State::waiting);
            ++failures;
            // 4000: 같은 열쇠를 쓰는 다른 기기가 붙었다. 서로 밀어내기를 되풀이하지 않게 한참 쉰다
            const auto wait = ws->closeCode() == 4000 ? 60000 : juce::jmin (60000, 500 << juce::jmin (failures, 7));
            retry.wait ((double) wait * (0.7 + 0.6 * random.nextDouble()));
        }
        set (State::off);
    }

    void write()
    {
        juce::int64 asked = 0; // 살아 있냐고 물은 때 (0 = 묻지 않았다)
        while (! stopping)
        {
            outgoing.wait (1000.0);
            std::shared_ptr<net::WebSocketClient> ws;
            juce::StringArray answers;
            {
                const std::scoped_lock sl (lock);
                ws = open;
                for (auto i = calls.begin(); i != calls.end();)
                {
                    auto& c = i->second;
                    if (c.finished > 0 && now() - c.finished > 300000) // 상대도 이제 기다리지 않는다
                    {
                        i = calls.erase (i);
                        continue;
                    }
                    if (ws != nullptr && c.finished > 0 && c.sentOn != connection)
                    {
                        answers.add (c.answer);
                        c.sentOn = connection;
                    }
                    ++i;
                }
            }
            if (ws == nullptr)
            {
                asked = 0;
                continue;
            }
            for (const auto& a : answers)
                send (*ws, a);
            if (asked > 0 && heard >= asked)
                asked = 0;
            if (asked == 0 && now() - heard > 30000)
            {
                asked = now();
                send (*ws, "ping");
            }
            else if (asked > 0 && now() - asked > 12000)
            {
                ws->close(); // 길이 끊겼는데 아무도 알려 주지 않았다
                asked = 0;
            }
        }
        std::shared_ptr<net::WebSocketClient> last;
        {
            const std::scoped_lock sl (lock);
            last = opening;
        }
        if (last != nullptr)
            last->close();
    }
};

Relay::Relay (Endpoint& e) : endpoint_ (e) {}
Relay::~Relay() { stop(); }

void Relay::start (const juce::String& address, const juce::String& key)
{
    JUCE_ASSERT_MESSAGE_THREAD
    stop();
    net::Wire::prepare();
    line_ = std::make_shared<Line> (address, key);
    line_->onState = [this] { if (onChange) onChange(); };
    line_->onSeen = [this] (const juce::String& client) { if (onSeen) onSeen (client); };
    line_->onCall = [this, weak = std::weak_ptr<Line> (line_)] (const juce::String& id, const juce::String& tool, const juce::var& arguments, const juce::String& client)
    {
        endpoint_.call (tool, arguments, client, [weak, id] (juce::var result)
        {
            if (const auto line = weak.lock())
                line->answer (id, result);
        });
        if (onChange)
            onChange();
    };
    juce::Thread::launch ([line = line_] { line->read(); });
    juce::Thread::launch ([line = line_] { line->write(); });
}

void Relay::stop()
{
    if (line_ == nullptr)
        return;
    line_->onState = nullptr;
    line_->onSeen = nullptr;
    line_->onCall = nullptr;
    line_->stopping = true;
    line_->retry.signal();
    line_->outgoing.signal();
    line_ = nullptr;
}

void Relay::hurry()
{
    if (line_ != nullptr)
        line_->retry.signal();
}

Relay::State Relay::state() const { return line_ != nullptr ? line_->state.load() : State::off; }

bool Relay::isBusy() const
{
    if (line_ == nullptr)
        return false;
    // 막힌 길에 쓰느라 멈춰 있으면 끊어 준다 (쓰는 스레드는 제 힘으로 못 나온다)
    if (const auto since = line_->sendingSince.load(); since > 0 && now() - since > 20000)
    {
        line_->sendingSince = 0;
        const std::scoped_lock sl (line_->lock);
        if (auto ws = line_->opening)
            juce::Thread::launch ([ws] { ws->close(); });
    }
    const std::scoped_lock sl (line_->lock);
    return ! line_->calls.empty();
}

} // namespace pd::ai
