#include "Link.h"
#include "AiService.h"
#include "../net/Secrets.h"
#include "../net/Wire.h"

namespace pd::ai
{

static juce::int64 now() { return (juce::int64) juce::Time::getMillisecondCounterHiRes(); }

/** AI 앱이 스스로 대는 이름을 사람이 아는 이름으로 */
static juce::String nameOf (const juce::String& client)
{
    const auto c = client.toLowerCase();
    if (c.contains ("claude-code") || c.contains ("claude code"))
        return "Claude Code";
    if (c.contains ("claude") || c.contains ("anthropic"))
        return "Claude";
    if (c.contains ("codex"))
        return "Codex";
    if (c.contains ("openai") || c.contains ("chatgpt"))
        return "ChatGPT";
    if (c.contains ("gemini-cli"))
        return "Gemini CLI";
    if (c.contains ("gemini") || c.contains ("google"))
        return "Gemini";
    return client.isEmpty() ? juce::String ("AI") : client.substring (0, 24);
}

Link::Link (Session& session, juce::File store)
    : store_ (std::move (store)), tools_ (session), endpoint_ (tools_, [this] { return level_; }), relay_ (endpoint_)
{
    const auto saved = juce::JSON::parse (store_);
    on_ = saved.getProperty ("on", false);
    nearby_ = saved.getProperty ("nearby", false);
    level_ = saved.getProperty ("level", {}).toString() == "look" ? Level::look : Level::change;
    key_ = saved.getProperty ("key", {}).toString();
    clients_.addTokens (saved.getProperty ("client", {}).toString(), "\n", {}); // 한 줄에 하나
    relay_url_ = juce::SystemStats::getEnvironmentVariable ("PD_AI_RELAY", saved.getProperty ("relay", {}).toString());
    if (key_.length() != 43)
        key_ = {};

    relay_.onChange = [this]
    {
        keepAwake(); // 화면이 꺼져 있어도 막 온 일은 끝낸다
        changed();
    };
    relay_.onSeen = [this] (const juce::String& client) { seen (client); };
    endpoint_.onHello = [this] (const juce::String& client) { seen (client); };
    endpoint_.onCalled = [this] (const Tool& tool, const Answer& answer, const juce::String& client)
    {
        lastCall_ = now();
        seen (client);
        record (tool.title, tool.kind == Kind::changes || tool.kind == Kind::removes, answer, nameOf (client), false);
    };
    apply();
}

Link::~Link()
{
    stopTimer();
    service::enough (service::Why::link);
}

const Link::Did& Link::record (const juce::String& title, bool changes, const Answer& answer, const juce::String& who, bool talked)
{
    Did d;
    d.at = juce::Time::getCurrentTime();
    d.changed = changes && ! answer.failed;
    d.failed = answer.failed;
    d.what = answer.said.isNotEmpty() ? answer.said : title;
    d.client = who;
    d.talked = talked;
    history_.push_front (d);
    if (history_.size() > 100)
        history_.pop_back();
    if (onDid)
        onDid (d);
    changed();
    return history_.front();
}

void Link::call (const juce::String& name, const juce::var& arguments, const juce::String& who, std::function<void (const Answer&, const Did&)> done)
{
    tools_.call (name, arguments, level_ == Level::change, [this, name, who, done = std::move (done)] (Answer a)
    {
        const auto* tool = Tools::find (name);
        const auto d = record (tool != nullptr ? tool->title : name, tool != nullptr && (tool->kind == Kind::changes || tool->kind == Kind::removes), a, who, true);
        done (a, d);
    });
}

void Link::save() const
{
    auto* o = new juce::DynamicObject();
    const juce::var holder (o);
    o->setProperty ("on", on_);
    o->setProperty ("nearby", nearby_);
    o->setProperty ("level", level_ == Level::look ? "look" : "change");
    o->setProperty ("key", key_);
    if (! clients_.isEmpty())
        o->setProperty ("client", clients_.joinIntoString ("\n"));
    if (relay_url_.isNotEmpty() && juce::SystemStats::getEnvironmentVariable ("PD_AI_RELAY", {}).isEmpty())
        o->setProperty ("relay", relay_url_);
    store_.getParentDirectory().createDirectory();
    store_.replaceWithText (juce::JSON::toString (holder, true));
}

void Link::changed()
{
    if (onChange)
        onChange();
}

juce::String Link::relayUrl() const { return relay_url_.isNotEmpty() ? relay_url_ : "wss://" + juce::String (relayHost); }

bool Link::canReachRelay() const { return pretended_ || net::Wire::canBeSecure() || relayUrl().startsWith ("ws://"); }

juce::String Link::aiApp() const
{
    const auto client = pretended_ ? pretended_->client : clients_[0];
    return client.isEmpty() ? juce::String() : nameOf (client);
}

bool Link::hasApp (const juce::String& name) const
{
    if (pretended_)
        return pretended_->client.isNotEmpty() && nameOf (pretended_->client) == name;
    return std::any_of (clients_.begin(), clients_.end(), [&] (auto& c) { return nameOf (c) == name; });
}

void Link::seen (const juce::String& client)
{
    if (client.isEmpty() || client == clients_[0] || client == "mcp-test-client") // 끝의 것: Gemini CLI 가 이어지는지만 재 볼 때 대는 이름
        return;
    const auto first = std::none_of (clients_.begin(), clients_.end(), [&] (auto& c) { return nameOf (c) == nameOf (client); });
    clients_.removeString (client);
    clients_.insert (0, client.removeCharacters ("\r\n"));
    clients_.removeRange (8, clients_.size());
    save();
    if (first && onLinked)
        onLinked (nameOf (client));
    changed();
}

juce::String Link::address() const
{
    return key_.isEmpty() ? juce::String() : relayUrl().replace ("wss://", "https://").replace ("ws://", "http://") + "/mcp/" + net::hashed ("mcp:" + key_);
}

juce::String Link::nearbyAddress() const { return server_ != nullptr ? server_->address() : juce::String(); }

/** 설정대로 잇거나 끊는다 */
void Link::apply()
{
    if (on_ && key_.isEmpty())
    {
        key_ = net::randomSecret();
        save();
    }
    net::Wire::prepare();
    if (on_ && canReachRelay())
        relay_.start (relayUrl() + "/app", key_);
    else
        relay_.stop();
    server_ = nullptr;
    if (on_ && nearby_)
        server_ = std::make_unique<NearbyServer> (endpoint_, net::hashed ("nearby:" + key_).substring (0, 22)); // 손으로 옮겨 적기도 한다: 128비트면 넉넉하다
    resting_ = false;
    lastCall_ = now();
    if (on_)
    {
        startTimer (1000);
        service::want (service::Why::link, [this] { setOn (false); });
    }
    else
    {
        stopTimer();
        service::enough (service::Why::link);
        if (std::exchange (awake_, false))
            service::stayAwake (false);
    }
    changed();
}

void Link::setOn (bool on)
{
    if (std::exchange (on_, on) == on)
        return;
    if (on)
        service::prepare();
    save();
    apply();
}

void Link::setLevel (Level l)
{
    level_ = l;
    save();
    changed();
}

void Link::setNearby (bool nearby)
{
    if (std::exchange (nearby_, nearby) == nearby)
        return;
    save();
    apply();
}

void Link::renewAddress()
{
    key_ = net::randomSecret();
    clients_.clear(); // 새 주소에는 아직 아무도 오지 않았다
    save();
    apply();
}

void Link::setAway (bool away)
{
    if (std::exchange (away_, away) == away || ! on_)
        return;
    lastCall_ = now();
    if (! away)
    {
        if (std::exchange (awake_, false))
            service::stayAwake (false);
        if (resting_)
            apply();
        else
            relay_.hurry();
    }
}

/** 부른 일을 하는 동안만 기기를 깨워 둔다 */
void Link::keepAwake()
{
    const auto busy = relay_.isBusy() || tools_.isWorking();
    if (busy == awake_ && ! (busy && now() - awakeSince_ > 120000))
        return;
    awake_ = busy;
    awakeSince_ = now();
    service::stayAwake (busy);
}

void Link::timerCallback()
{
    keepAwake();
    // 뒤에 있는데 한참 부르지 않으면 연결도 서비스도 접는다. 앱으로 돌아오면 다시 잇는다
    if (away_ && ! resting_ && ! awake_ && now() - lastCall_ > 30 * 60 * 1000)
    {
        resting_ = true;
        relay_.stop();
        server_ = nullptr;
        service::enough (service::Why::link);
    }
    if (const auto here = nearbyAddress(); here != shownNearby_)
    {
        shownNearby_ = here;
        changed();
    }
}

} // namespace pd::ai
